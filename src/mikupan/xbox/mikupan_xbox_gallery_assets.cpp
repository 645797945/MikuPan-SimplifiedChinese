#include "mikupan_xbox_gallery_assets.h"

#include <algorithm>
#include <array>
#include <memory>
#include <string_view>
#include <utility>

extern "C"
{
#include <libavutil/mem.h>
#include <libavutil/sha.h>
}

#include <zlib.h>

namespace MikuPan::Xbox {
namespace {

using Bytes = std::vector<std::uint8_t>;
using ByteView = std::span<const std::uint8_t>;

constexpr std::size_t kPictureWidth = 640;
constexpr std::size_t kPictureHeight = 480;
constexpr std::size_t kPictureStorageHeight = 512;
constexpr std::size_t kPixelBytes = 4;
constexpr std::size_t kPaletteSize = 256 * kPixelBytes;
constexpr std::size_t kTextureRecordSize = 20;
constexpr std::size_t kPaletteRecordSize = 12;
constexpr std::uint32_t kEndRecord = 0xffffffff;
constexpr std::size_t kMaximumXprResources = 4096;

constexpr std::size_t kJustKillSheetSize = 256;
constexpr std::size_t kJustKillSheetIndexNormal = 36;
constexpr std::size_t kJustKillSheetIndexHighlight = 37;
constexpr std::size_t kJustKillU = 1;
constexpr std::size_t kJustKillV = 171;
constexpr std::array<std::string_view, 2> kJustKillHashes{
    "bdbd8ada791937539972e276311421b6d0a3ec81a413a3d009c819b19feb6985",
    "d78781f19e98c18d1a138e872c9cb190949ddfcb836e213c95f6e4f8cc655f82",
};

using Tile = XboxP8Texture;

struct XprResource
{
    std::uint32_t kind;
    std::uint32_t data_offset;
    std::uint32_t size_word;
    std::uint32_t format_word;
};

struct Rectangle
{
    std::size_t x;
    std::size_t y;
    std::size_t width;
    std::size_t height;
};

constexpr std::array kPictureTiles = {
    Rectangle{0, 0, 512, 256}, Rectangle{512, 0, 128, 128}, Rectangle{512, 128, 128, 128},
    Rectangle{0, 256, 256, 128}, Rectangle{256, 256, 256, 128}, Rectangle{512, 256, 128, 128},
    Rectangle{0, 384, 128, 128}, Rectangle{128, 384, 128, 128}, Rectangle{256, 384, 128, 128},
    Rectangle{384, 384, 128, 128}, Rectangle{512, 384, 128, 128},
};

constexpr std::size_t kGalleryColumns = 5;
constexpr std::size_t kGalleryColumnStep = 105;
constexpr std::size_t kGalleryRowStep = 71;
constexpr std::size_t kGalleryFrameWidth = 544;
constexpr std::size_t kGalleryFrameHeight = 304;
constexpr Rectangle kGallerySlot{1, 1, 106, 71};
constexpr Rectangle kGalleryHighlight{1, 1, 90, 60};
constexpr Rectangle kGalleryThumbnail{0, 0, 87, 57};

struct GalleryFramePiece
{
    Rectangle source;
    std::size_t x;
    std::size_t y;
    bool flip_vertical = false;
};

// Japanese Xbox sprite table 0x1768a0, rows 11-24, relative to (50, 105).
constexpr std::array kGalleryFramePieces = {
    GalleryFramePiece{{1, 1, 254, 10}, 0, 0},
    GalleryFramePiece{{1, 13, 254, 10}, 254, 0},
    GalleryFramePiece{{1, 25, 36, 10}, 508, 0},
    GalleryFramePiece{{1, 37, 11, 76}, 0, 10},
    GalleryFramePiece{{14, 37, 11, 71}, 0, 86},
    GalleryFramePiece{{27, 37, 11, 76}, 533, 10},
    GalleryFramePiece{{40, 37, 11, 71}, 533, 86},
    GalleryFramePiece{{1, 1, 254, 10}, 0, 294, true},
    GalleryFramePiece{{1, 13, 254, 10}, 254, 294, true},
    GalleryFramePiece{{1, 25, 36, 10}, 508, 294, true},
    GalleryFramePiece{{14, 37, 11, 71}, 0, 151, true},
    GalleryFramePiece{{1, 37, 11, 76}, 0, 222, true},
    GalleryFramePiece{{40, 37, 11, 71}, 533, 151, true},
    GalleryFramePiece{{27, 37, 11, 76}, 533, 222, true},
};

void CopyRectangle(const Tile& source, Rectangle rectangle, Tile& destination,
                   std::size_t x, std::size_t y, bool flip_vertical = false)
{
    for (std::size_t row = 0; row < rectangle.height; ++row)
    {
        const std::size_t source_row = rectangle.y +
            (flip_vertical ? rectangle.height - 1 - row : row);
        const auto* input = source.rgba.data() +
            (source_row * source.width + rectangle.x) * kPixelBytes;
        auto* output = destination.rgba.data() + ((y + row) * destination.width + x) * kPixelBytes;
        std::copy_n(input, rectangle.width * kPixelBytes, output);
    }
}

Tile EmptyTile(std::size_t width, std::size_t height)
{
    return Tile{width, height, Bytes(width * height * kPixelBytes)};
}

void BlendPixel(std::uint8_t* destination, const std::uint8_t* source)
{
    const unsigned source_weight = source[3] * 255;
    const unsigned destination_weight = destination[3] * (255 - source[3]);
    const unsigned total_weight = source_weight + destination_weight;
    if (total_weight == 0)
        return;

    for (std::size_t channel = 0; channel < 3; ++channel)
    {
        destination[channel] = static_cast<std::uint8_t>(
            (source[channel] * source_weight + destination[channel] * destination_weight
             + total_weight / 2) / total_weight);
    }
    destination[3] = static_cast<std::uint8_t>((total_weight + 127) / 255);
}

std::uint32_t ReadLe32(ByteView input, std::size_t offset)
{
    return std::uint32_t(input[offset]) |
           (std::uint32_t(input[offset + 1]) << 8) |
           (std::uint32_t(input[offset + 2]) << 16) |
           (std::uint32_t(input[offset + 3]) << 24);
}

bool Contains(ByteView input, std::size_t offset, std::size_t size)
{
    return offset <= input.size() && size <= input.size() - offset;
}

std::vector<std::size_t> SwizzleAxis(std::size_t width, std::size_t height, bool horizontal)
{
    std::vector<std::size_t> map(horizontal ? width : height);
    for (std::size_t coordinate = 0; coordinate < map.size(); ++coordinate)
    {
        std::size_t destination_bit = 1;
        for (std::size_t coordinate_bit = 1; coordinate_bit < width || coordinate_bit < height;
             coordinate_bit <<= 1)
        {
            // Rectangular Xbox textures stop interleaving an axis once its bits run out.
            if (coordinate_bit < width)
            {
                if (horizontal && (coordinate & coordinate_bit) != 0)
                    map[coordinate] |= destination_bit;
                destination_bit <<= 1;
            }
            if (coordinate_bit < height)
            {
                if (!horizontal && (coordinate & coordinate_bit) != 0)
                    map[coordinate] |= destination_bit;
                destination_bit <<= 1;
            }
        }
    }
    return map;
}

Tile ExpandP8(ByteView indices, ByteView stored_palette, std::size_t width, std::size_t height)
{
    std::array<std::array<std::uint8_t, kPixelBytes>, 256> palette;
    for (std::size_t i = 0; i < palette.size(); ++i)
    {
        const std::size_t offset = i * kPixelBytes;
        palette[i] = {stored_palette[offset + 2], stored_palette[offset + 1],
                      stored_palette[offset], stored_palette[offset + 3]};
    }

    const auto columns = SwizzleAxis(width, height, true);
    const auto rows = SwizzleAxis(width, height, false);
    Tile tile{width, height, Bytes(width * height * kPixelBytes)};
    auto destination = tile.rgba.begin();
    for (const auto row : rows)
    {
        for (const auto column : columns)
        {
            const auto& color = palette[indices[row | column]];
            destination = std::copy(color.begin(), color.end(), destination);
        }
    }
    return tile;
}

std::optional<std::vector<Tile>> DecodeGalleryXpr(ByteView source, std::size_t expected_tile_count)
{
    constexpr std::array<std::uint8_t, 4> magic{'X', 'P', 'R', '0'};
    if (source.size() < 12 || !std::equal(magic.begin(), magic.end(), source.begin()) ||
        ReadLe32(source, 4) != source.size() || expected_tile_count == 0 ||
        expected_tile_count > GalleryPictureCount)
        return std::nullopt;

    const std::size_t header_size = ReadLe32(source, 8);
    if (header_size < 12 || header_size > source.size())
        return std::nullopt;

    const ByteView header = source.first(header_size);
    const ByteView data = source.subspan(header_size);
    std::vector<Tile> tiles;
    tiles.reserve(expected_tile_count);
    std::size_t offset = 12;

    for (std::size_t i = 0; i < expected_tile_count; ++i)
    {
        if (!Contains(header, offset, kTextureRecordSize + kPaletteRecordSize))
            return std::nullopt;

        const std::size_t palette_record = offset + kTextureRecordSize;
        const std::uint32_t format = ReadLe32(header, offset + 12);
        const unsigned width_bits = (format >> 20) & 15;
        const unsigned height_bits = (format >> 24) & 15;
        const std::uint32_t texture_kind = (ReadLe32(header, offset) >> 16) & 7;
        const std::uint32_t palette_kind = (ReadLe32(header, palette_record) >> 16) & 7;
        if (texture_kind != 4 || palette_kind != 3 || ((format >> 4) & 15) != 2 ||
            ((format >> 8) & 255) != 0x0b || ((format >> 16) & 15) != 1 ||
            width_bits > 9 || height_bits > 9 || ReadLe32(header, offset + 16) != 0)
            return std::nullopt;

        const std::size_t width = std::size_t{1} << width_bits;
        const std::size_t height = std::size_t{1} << height_bits;
        const std::size_t image_offset = ReadLe32(header, offset + 4);
        const std::size_t palette_offset = ReadLe32(header, palette_record + 4);
        if (!Contains(data, image_offset, width * height) || !Contains(data, palette_offset, kPaletteSize))
            return std::nullopt;

        tiles.push_back(ExpandP8(data.subspan(image_offset, width * height),
                                 data.subspan(palette_offset, kPaletteSize), width, height));
        offset = palette_record + kPaletteRecordSize;
    }

    if (!Contains(header, offset, 4) || ReadLe32(header, offset) != kEndRecord)
        return std::nullopt;
    return tiles;
}

std::optional<std::vector<XprResource>> ReadXprResources(ByteView source)
{
    constexpr std::array<std::uint8_t, 4> magic{'X', 'P', 'R', '0'};
    if (source.size() < 12 || !std::equal(magic.begin(), magic.end(), source.begin()) ||
        ReadLe32(source, 4) != source.size())
        return std::nullopt;

    const std::size_t header_size = ReadLe32(source, 8);
    if (header_size < 12 || header_size > source.size())
        return std::nullopt;

    const ByteView header = source.first(header_size);
    std::vector<XprResource> resources;
    std::size_t offset = 12;
    while (offset < header.size())
    {
        if (!Contains(header, offset, 4))
            return std::nullopt;

        const std::uint32_t common = ReadLe32(header, offset);
        if (common == kEndRecord)
            return resources;

        const std::uint32_t kind = (common >> 16) & 7;
        if (kind != 3 && kind != 4)
            return std::nullopt;

        const std::size_t record_size = kind == 4 ? kTextureRecordSize : kPaletteRecordSize;
        if (!Contains(header, offset, record_size) ||
            resources.size() >= kMaximumXprResources)
            return std::nullopt;

        XprResource resource{};
        resource.kind = kind;
        resource.data_offset = ReadLe32(header, offset + 4);
        if (kind == 4)
        {
            resource.size_word = ReadLe32(header, offset + 8);
            resource.format_word = ReadLe32(header, offset + 12);
        }
        resources.push_back(resource);
        offset += record_size;
    }
    return std::nullopt;
}

std::optional<Tile> DecodeJustKillSheet(ByteView source, std::size_t sheet_index)
{
    const auto resources = ReadXprResources(source);
    if (!resources)
        return std::nullopt;

    std::size_t texture_index = 0;
    for (std::size_t i = 0; i < resources->size(); ++i)
    {
        if ((*resources)[i].kind != 4)
            continue;
        if (texture_index++ != sheet_index)
            continue;

        // P8 textures carry their palette in the immediately following resource.
        if (i + 1 >= resources->size() || (*resources)[i + 1].kind != 3)
            return std::nullopt;

        const XprResource& texture = (*resources)[i];
        const XprResource& palette = (*resources)[i + 1];
        const std::uint32_t format = texture.format_word;
        const unsigned width_bits = (format >> 20) & 15;
        const unsigned height_bits = (format >> 24) & 15;
        if (((format >> 4) & 15) != 2 || ((format >> 8) & 255) != 0x0b ||
            ((format >> 16) & 15) != 1 || width_bits > 9 || height_bits > 9 ||
            texture.size_word != 0)
            return std::nullopt;

        const std::size_t width = std::size_t{1} << width_bits;
        const std::size_t height = std::size_t{1} << height_bits;
        if (width != kJustKillSheetSize || height != kJustKillSheetSize)
            return std::nullopt;

        const ByteView data = source.subspan(ReadLe32(source, 8));
        if (!Contains(data, texture.data_offset, width * height) ||
            !Contains(data, palette.data_offset, kPaletteSize))
            return std::nullopt;

        return ExpandP8(data.subspan(texture.data_offset, width * height),
                        data.subspan(palette.data_offset, kPaletteSize), width, height);
    }
    return std::nullopt;
}

std::optional<Bytes> DecodeJustKillCrop(ByteView source, bool highlight)
{
    const auto tile = DecodeJustKillSheet(
        source, highlight ? kJustKillSheetIndexHighlight : kJustKillSheetIndexNormal);
    if (!tile)
        return std::nullopt;

    const std::size_t width = static_cast<std::size_t>(JustKillSpriteWidth);
    const std::size_t height = static_cast<std::size_t>(JustKillSpriteHeight);
    const std::size_t source_stride = tile->width * kPixelBytes;
    Bytes rgba(width * height * kPixelBytes);
    for (std::size_t row = 0; row < height; ++row)
    {
        const auto* source_row = tile->rgba.data() +
                                 (kJustKillV + row) * source_stride +
                                 kJustKillU * kPixelBytes;
        std::copy_n(source_row, width * kPixelBytes,
                    rgba.data() + row * width * kPixelBytes);
    }
    return rgba;
}

bool MatchesSha256(ByteView bytes, std::string_view expected)
{
    const std::unique_ptr<AVSHA, decltype(&av_free)> hash(av_sha_alloc(), av_free);
    if (!hash || av_sha_init(hash.get(), 256) != 0)
        return false;

    std::array<std::uint8_t, 32> digest{};
    av_sha_update(hash.get(), bytes.data(), bytes.size());
    av_sha_final(hash.get(), digest.data());

    constexpr std::string_view Hex = "0123456789abcdef";
    std::array<char, 64> encoded{};
    for (std::size_t i = 0; i < digest.size(); ++i)
    {
        encoded[2 * i] = Hex[digest[i] >> 4];
        encoded[2 * i + 1] = Hex[digest[i] & 15];
    }
    return std::string_view(encoded.data(), encoded.size()) == expected;
}

struct JustKillSpriteState
{
    std::array<std::uint8_t,
               static_cast<std::size_t>(JustKillSpriteWidth) *
                   static_cast<std::size_t>(JustKillSpriteHeight) * kPixelBytes>
        normal{};
    std::array<std::uint8_t,
               static_cast<std::size_t>(JustKillSpriteWidth) *
                   static_cast<std::size_t>(JustKillSpriteHeight) * kPixelBytes>
        highlight{};
    bool ready = false;
};

JustKillSpriteState& GetJustKillSpriteState()
{
    static JustKillSpriteState state;
    return state;
}

void AppendBe32(Bytes& bytes, std::uint32_t value)
{
    bytes.push_back(static_cast<std::uint8_t>(value >> 24));
    bytes.push_back(static_cast<std::uint8_t>(value >> 16));
    bytes.push_back(static_cast<std::uint8_t>(value >> 8));
    bytes.push_back(static_cast<std::uint8_t>(value));
}

void AppendPngChunk(Bytes& png, std::string_view type, ByteView data)
{
    AppendBe32(png, static_cast<std::uint32_t>(data.size()));
    const std::size_t crc_start = png.size();
    png.insert(png.end(), type.begin(), type.end());
    png.insert(png.end(), data.begin(), data.end());
    const auto crc = crc32(0, png.data() + crc_start, static_cast<uInt>(png.size() - crc_start));
    AppendBe32(png, static_cast<std::uint32_t>(crc));
}

std::optional<Bytes> EncodePng(std::size_t width, std::size_t height, ByteView rgba)
{
    const std::size_t row_bytes = width * kPixelBytes;
    Bytes scanlines(height * (row_bytes + 1));
    for (std::size_t row = 0; row < height; ++row)
        std::copy_n(rgba.data() + row * row_bytes, row_bytes, scanlines.data() + row * (row_bytes + 1) + 1);

    const auto source_size = static_cast<uLong>(scanlines.size());
    uLongf compressed_size = compressBound(source_size);
    Bytes compressed(compressed_size);
    if (compress2(compressed.data(), &compressed_size, scanlines.data(), source_size, Z_BEST_COMPRESSION) != Z_OK)
        return std::nullopt;
    compressed.resize(compressed_size);

    Bytes header;
    AppendBe32(header, static_cast<std::uint32_t>(width));
    AppendBe32(header, static_cast<std::uint32_t>(height));
    header.insert(header.end(), {8, 6, 0, 0, 0}); // 8-bit RGBA, no interlace.
    Bytes png{137, 'P', 'N', 'G', 13, 10, 26, 10};
    AppendPngChunk(png, "IHDR", header);
    AppendPngChunk(png, "IDAT", compressed);
    AppendPngChunk(png, "IEND", {});
    return png;
}

} // namespace

std::optional<std::vector<XboxP8Texture>> DecodeXboxP8Textures(
    ByteView source, std::size_t expected_texture_count)
{
    return DecodeGalleryXpr(source, expected_texture_count);
}

std::optional<Bytes> ConvertGalleryPicture(ByteView source)
{
    const auto tiles = DecodeGalleryXpr(source, kPictureTiles.size());
    if (!tiles)
        return std::nullopt;

    const std::size_t stride = kPictureWidth * kPixelBytes;
    Bytes rgba(stride * kPictureStorageHeight);
    for (std::size_t i = 0; i < kPictureTiles.size(); ++i)
    {
        const auto& bounds = kPictureTiles[i];
        const auto& tile = (*tiles)[i];
        if (tile.width != bounds.width || tile.height != bounds.height)
            return std::nullopt;

        const std::size_t tile_row_bytes = tile.width * kPixelBytes;
        for (std::size_t row = 0; row < tile.height; ++row)
            std::copy_n(tile.rgba.data() + row * tile_row_bytes, tile_row_bytes,
                        rgba.data() + (bounds.y + row) * stride + bounds.x * kPixelBytes);
    }

    const std::size_t visible_size = stride * kPictureHeight;
    // Discard the stored bottom rows only when their alpha is entirely transparent.
    for (std::size_t alpha = visible_size + 3; alpha < rgba.size(); alpha += kPixelBytes)
    {
        if (rgba[alpha] != 0)
            return std::nullopt;
    }
    return EncodePng(kPictureWidth, kPictureHeight, ByteView(rgba).first(visible_size));
}

std::optional<GalleryMenuImages> ConvertGalleryMenu(ByteView menu_source, ByteView thumbnail_source)
{
    const auto menu_tiles = DecodeGalleryXpr(menu_source, 3);
    const auto thumbnails = DecodeGalleryXpr(thumbnail_source, GalleryPictureCount);
    if (!menu_tiles || !thumbnails)
        return std::nullopt;

    const auto& outer_frame = (*menu_tiles)[0];
    const auto& slot_frame = (*menu_tiles)[1];
    const auto& yellow_highlight = (*menu_tiles)[2];
    if (outer_frame.width != 256 || outer_frame.height != 128 ||
        slot_frame.width != 128 || slot_frame.height != 128 ||
        yellow_highlight.width != 128 || yellow_highlight.height != 64)
        return std::nullopt;

    auto frame = EmptyTile(kGalleryFrameWidth, kGalleryFrameHeight);
    for (const auto& piece : kGalleryFramePieces)
        CopyRectangle(outer_frame, piece.source, frame, piece.x, piece.y, piece.flip_vertical);

    GalleryMenuImages result;
    result.thumbnails.reserve(thumbnails->size());
    result.selected_thumbnails.reserve(thumbnails->size());
    for (std::size_t index = 0; index < thumbnails->size(); ++index)
    {
        const auto& original = (*thumbnails)[index];
        if (original.width != 128 || original.height != 64)
            return std::nullopt;
        CopyRectangle(slot_frame, kGallerySlot, frame,
                      10 + (index % kGalleryColumns) * kGalleryColumnStep,
                      10 + (index / kGalleryColumns) * kGalleryRowStep);

        auto thumbnail = EmptyTile(kGalleryThumbnail.width, kGalleryThumbnail.height);
        CopyRectangle(original, kGalleryThumbnail, thumbnail, 0, 0);
        auto selected = EmptyTile(kGalleryHighlight.width, kGalleryHighlight.height);
        CopyRectangle(yellow_highlight, kGalleryHighlight, selected, 0, 0);

        // The Xbox cursor pulses over the full-bright selected picture. Bake
        // its midpoint alpha for the menu texture, including the 3px overhang.
        constexpr unsigned kHighlightAlpha = 96;
        for (std::size_t y = 0; y < selected.height; ++y)
        {
            for (std::size_t x = 0; x < selected.width; ++x)
            {
                auto* dst = selected.rgba.data() + (y * selected.width + x) * kPixelBytes;
                const unsigned alpha = (dst[3] * kHighlightAlpha + 127) / 255;
                dst[3] = static_cast<std::uint8_t>(alpha);
                if (x >= thumbnail.width || y >= thumbnail.height)
                    continue;

                const auto* picture = thumbnail.rgba.data() + (y * thumbnail.width + x) * kPixelBytes;
                for (std::size_t channel = 0; channel < 3; ++channel)
                {
                    dst[channel] = static_cast<std::uint8_t>(
                        (dst[channel] * alpha + picture[channel] * (255 - alpha) + 127) / 255);
                }
                dst[3] = 255;
            }
        }

        // Unselected pictures use the native 0x30 gray modulation (0x80 = full).
        for (std::size_t pixel = 0; pixel < thumbnail.rgba.size(); pixel += kPixelBytes)
        {
            for (std::size_t channel = 0; channel < 3; ++channel)
                thumbnail.rgba[pixel + channel] = thumbnail.rgba[pixel + channel] * 0x30 / 0x80;
        }
        auto thumbnail_png = EncodePng(thumbnail.width, thumbnail.height, thumbnail.rgba);
        auto selected_png = EncodePng(selected.width, selected.height, selected.rgba);
        if (!thumbnail_png || !selected_png)
            return std::nullopt;
        result.thumbnails.push_back(std::move(*thumbnail_png));
        result.selected_thumbnails.push_back(std::move(*selected_png));
    }

    auto frame_png = EncodePng(frame.width, frame.height, frame.rgba);
    if (!frame_png)
        return std::nullopt;
    result.frame = std::move(*frame_png);
    return result;
}

std::optional<Bytes> ConvertGalleryScroll(ByteView source)
{
    const auto tiles = DecodeGalleryXpr(source, 13);
    if (!tiles)
        return std::nullopt;

    const auto& texture = (*tiles)[8];
    if (texture.width != 256 || texture.height != 256)
        return std::nullopt;

    // Japanese shared menu sprites 0xa7/0xa8 and 0xb5. The localized
    // title is drawn separately, over the trim at (9, 5) in the 640x480 UI.
    constexpr Rectangle rail{7, 219, 168, 8};
    constexpr Rectangle cap{159, 128, 26, 33};
    auto scroll = EmptyTile(rail.width, 2 * cap.height);
    CopyRectangle(texture, rail, scroll, 0, 12);
    CopyRectangle(texture, rail, scroll, 0, 50);

    auto cap_pair = EmptyTile(cap.width, 2 * cap.height);
    CopyRectangle(texture, cap, cap_pair, 0, 0, true);
    CopyRectangle(texture, cap, cap_pair, 0, cap.height);
    for (const std::size_t cap_x : {23, 137})
    {
        for (std::size_t row = 0; row < cap_pair.height; ++row)
        {
            for (std::size_t x = 0; x < cap_pair.width; ++x)
            {
                BlendPixel(scroll.rgba.data() + (row * scroll.width + cap_x + x) * kPixelBytes,
                           cap_pair.rgba.data() + (row * cap_pair.width + x) * kPixelBytes);
            }
        }
    }
    return EncodePng(scroll.width, scroll.height, scroll.rgba);
}

std::optional<Bytes> ConvertJustKillSprite(ByteView source, bool highlight)
{
    auto rgba = DecodeJustKillCrop(source, highlight);
    if (!rgba ||
        !MatchesSha256(*rgba, kJustKillHashes[highlight ? 1 : 0]))
        return std::nullopt;
    return rgba;
}

bool SetJustKillSpriteSource(ByteView source)
{
    auto normal = ConvertJustKillSprite(source, false);
    auto highlight = ConvertJustKillSprite(source, true);
    auto& state = GetJustKillSpriteState();
    state.ready = false;
    if (!normal || !highlight ||
        normal->size() != state.normal.size() ||
        highlight->size() != state.highlight.size())
        return false;

    std::copy(normal->begin(), normal->end(), state.normal.begin());
    std::copy(highlight->begin(), highlight->end(), state.highlight.begin());
    state.ready = true;
    return true;
}

void ClearJustKillSprites()
{
    auto& state = GetJustKillSpriteState();
    state.ready = false;
    state.normal.fill(0);
    state.highlight.fill(0);
}

std::span<const std::uint8_t> JustKillSpriteRgba(bool highlight)
{
    const auto& state = GetJustKillSpriteState();
    if (!state.ready)
        return {};
    return highlight ? std::span<const std::uint8_t>(state.highlight)
                     : std::span<const std::uint8_t>(state.normal);
}

} // namespace MikuPan::Xbox
