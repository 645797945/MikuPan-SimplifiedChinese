#include "mikupan_xbox_character_decode.h"

#include <algorithm>
#include <array>
#include <limits>
#include <utility>

namespace MikuPan::Xbox
{
namespace
{
constexpr std::uint32_t kMaximumDimension = 4096;
constexpr std::uint32_t kMaximumMipLevels = 16;
constexpr std::size_t kPaletteBytes = 256 * 4;

std::uint32_t ReadLe16(const std::uint8_t* bytes)
{
    return std::uint32_t(bytes[0]) | std::uint32_t(bytes[1]) << 8;
}

std::uint32_t ReadLe32(const std::uint8_t* bytes)
{
    return std::uint32_t(bytes[0]) | std::uint32_t(bytes[1]) << 8 |
           std::uint32_t(bytes[2]) << 16 | std::uint32_t(bytes[3]) << 24;
}

std::uint64_t ReadLe64(const std::uint8_t* bytes)
{
    return ReadLe32(bytes) | std::uint64_t(ReadLe32(bytes + 4)) << 32;
}

bool IsPowerOfTwo(std::uint32_t value)
{
    return value != 0 && (value & (value - 1)) == 0;
}

std::uint32_t LevelWidth(std::uint32_t width, std::uint32_t level)
{
    return std::max(width >> level, 1u);
}

std::uint32_t LevelHeight(std::uint32_t height, std::uint32_t level)
{
    return std::max(height >> level, 1u);
}

std::uint32_t Expand5(std::uint32_t value)
{
    return (value << 3) | (value >> 2);
}

std::uint32_t Expand6(std::uint32_t value)
{
    return (value << 2) | (value >> 4);
}

std::uint32_t Expand565(std::uint16_t value)
{
    const std::uint32_t red = Expand5((value >> 11) & 31);
    const std::uint32_t green = Expand6((value >> 5) & 63);
    const std::uint32_t blue = Expand5(value & 31);
    return red | green << 8 | blue << 16 | 0xff000000u;
}

std::uint32_t MixRgba(std::uint32_t first, std::uint32_t second,
                      std::uint32_t first_weight, std::uint32_t second_weight,
                      std::uint32_t denominator)
{
    const auto channel = [&](std::uint32_t shift)
    {
        const std::uint32_t a = (first >> shift) & 0xffu;
        const std::uint32_t b = (second >> shift) & 0xffu;
        return ((a * first_weight + b * second_weight) / denominator) << shift;
    };
    return channel(0) | channel(8) | channel(16) | 0xff000000u;
}

void DecodeColorBlock(const std::uint8_t* block, bool bc1,
                      std::array<std::uint32_t, 4>& colors, bool& transparent_index)
{
    const std::uint32_t first = ReadLe16(block);
    const std::uint32_t second = ReadLe16(block + 2);
    colors[0] = Expand565(static_cast<std::uint16_t>(first));
    colors[1] = Expand565(static_cast<std::uint16_t>(second));
    transparent_index = false;
    if (!bc1 || first > second)
    {
        colors[2] = MixRgba(colors[0], colors[1], 2, 1, 3);
        colors[3] = MixRgba(colors[0], colors[1], 1, 2, 3);
    }
    else
    {
        colors[2] = MixRgba(colors[0], colors[1], 1, 1, 2);
        colors[3] = 0;
        transparent_index = true;
    }
}

void DecodeBc2Alpha(const std::uint8_t* block, std::array<std::uint8_t, 16>& alpha)
{
    for (std::uint32_t i = 0; i < alpha.size(); ++i)
        alpha[i] = static_cast<std::uint8_t>(
            ((block[i / 2] >> ((i & 1) * 4)) & 15) * 17);
}

void DecodeBc3Alpha(const std::uint8_t* block, std::array<std::uint8_t, 16>& alpha)
{
    const std::uint32_t first = block[0];
    const std::uint32_t second = block[1];
    std::array<std::uint8_t, 8> table{};
    table[0] = static_cast<std::uint8_t>(first);
    table[1] = static_cast<std::uint8_t>(second);
    if (first > second)
    {
        for (std::uint32_t i = 1; i <= 6; ++i)
            table[i + 1] = static_cast<std::uint8_t>(
                ((7 - i) * first + i * second) / 7);
    }
    else
    {
        for (std::uint32_t i = 1; i <= 4; ++i)
            table[i + 1] = static_cast<std::uint8_t>(
                ((5 - i) * first + i * second) / 5);
        table[6] = 0;
        table[7] = 255;
    }

    const std::uint64_t bits = ReadLe64(block + 2) & 0x0000ffffffffffffull;
    for (std::uint32_t i = 0; i < alpha.size(); ++i)
        alpha[i] = table[(bits >> (3 * i)) & 7];
}

// The Xbox stores P8 indices in Morton order. This is the same mapping used by
// ExpandP8 in mikupan_xbox_gallery_assets.cpp; rectangular axes stop
// interleaving as soon as that axis runs out of bits.
std::vector<std::uint32_t> SwizzleAxis(std::uint32_t width, std::uint32_t height,
                                       bool horizontal)
{
    std::vector<std::uint32_t> map(horizontal ? width : height);
    for (std::uint32_t coordinate = 0; coordinate < map.size(); ++coordinate)
    {
        std::uint32_t destination_bit = 1;
        for (std::uint32_t coordinate_bit = 1;
             coordinate_bit < width || coordinate_bit < height;
             coordinate_bit <<= 1)
        {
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

void DecodeP8Level(std::span<const std::uint8_t> indices,
                   std::span<const std::uint8_t> stored_palette,
                   std::uint32_t width, std::uint32_t height,
                   std::vector<std::uint8_t>& rgba)
{
    std::array<std::uint32_t, 256> palette{};
    for (std::size_t i = 0; i < palette.size(); ++i)
    {
        const std::size_t offset = i * 4;
        palette[i] = std::uint32_t(stored_palette[offset + 2]) |
                     std::uint32_t(stored_palette[offset + 1]) << 8 |
                     std::uint32_t(stored_palette[offset]) << 16 |
                     std::uint32_t(stored_palette[offset + 3]) << 24;
    }

    const auto columns = SwizzleAxis(width, height, true);
    const auto rows = SwizzleAxis(width, height, false);
    rgba.resize(std::size_t(width) * height * 4);
    std::size_t output = 0;
    for (const std::uint32_t row : rows)
    {
        for (const std::uint32_t column : columns)
        {
            const std::uint32_t color = palette[indices[row | column]];
            rgba[output++] = static_cast<std::uint8_t>(color);
            rgba[output++] = static_cast<std::uint8_t>(color >> 8);
            rgba[output++] = static_cast<std::uint8_t>(color >> 16);
            rgba[output++] = static_cast<std::uint8_t>(color >> 24);
        }
    }
}

// Xbox DXT blocks are linear 4x4 blocks, not Morton-swizzled. The block
// arithmetic and endpoint interpolation mirror decode_dxt in
// tools/xbox_se/formats.py.
void DecodeCompressedLevel(std::span<const std::uint8_t> data,
                           std::uint32_t format, std::uint32_t width,
                           std::uint32_t height,
                           std::vector<std::uint8_t>& rgba)
{
    const bool bc1 = format == CharacterTextureFormatBC1;
    const std::uint32_t block_bytes = bc1 ? 8 : 16;
    const std::uint32_t blocks_x = (width + 3) / 4;
    const std::uint32_t blocks_y = (height + 3) / 4;
    rgba.resize(std::size_t(width) * height * 4);

    const std::uint8_t* block = data.data();
    for (std::uint32_t block_y = 0; block_y < blocks_y; ++block_y)
    {
        for (std::uint32_t block_x = 0; block_x < blocks_x; ++block_x)
        {
            const std::uint8_t* color_block = block + (bc1 ? 0 : 8);
            std::array<std::uint32_t, 4> colors{};
            bool transparent_index = false;
            DecodeColorBlock(color_block, bc1, colors, transparent_index);

            std::array<std::uint8_t, 16> alpha{};
            if (format == CharacterTextureFormatBC2)
                DecodeBc2Alpha(block, alpha);
            else if (format == CharacterTextureFormatBC3)
                DecodeBc3Alpha(block, alpha);
            else
                alpha.fill(255);

            const std::uint32_t bits = ReadLe32(color_block + 4);
            for (std::uint32_t i = 0; i < 16; ++i)
            {
                const std::uint32_t x = block_x * 4 + (i & 3);
                const std::uint32_t y = block_y * 4 + (i >> 2);
                if (x >= width || y >= height)
                    continue;

                const std::uint32_t index = (bits >> (2 * i)) & 3;
                std::uint32_t color = colors[index];
                if (bc1)
                {
                    if (transparent_index && index == 3)
                        color = 0;
                }
                else
                {
                    color = (color & 0x00ffffffu) |
                            std::uint32_t(alpha[i]) << 24;
                }

                const std::size_t output = (std::size_t(y) * width + x) * 4;
                rgba[output] = static_cast<std::uint8_t>(color);
                rgba[output + 1] = static_cast<std::uint8_t>(color >> 8);
                rgba[output + 2] = static_cast<std::uint8_t>(color >> 16);
                rgba[output + 3] = static_cast<std::uint8_t>(color >> 24);
            }
            block += block_bytes;
        }
    }
}

bool Fail(CharacterTexture& texture, std::string& error, const char* message)
{
    texture = {};
    error = message;
    return false;
}
} // namespace

std::uint32_t CharacterTextureLevelBytes(std::uint32_t format,
                                         std::uint32_t width,
                                         std::uint32_t height) noexcept
{
    if (!IsSupportedCharacterTextureFormat(format) || width == 0 || height == 0)
        return 0;

    constexpr std::uint64_t maximum = std::numeric_limits<std::uint32_t>::max();
    const std::uint64_t w = width;
    const std::uint64_t h = height;
    if (format == CharacterTextureFormatP8)
    {
        if (w > maximum / h)
            return 0;
        return static_cast<std::uint32_t>(w * h);
    }

    const std::uint64_t blocks_x = (w + 3) / 4;
    const std::uint64_t blocks_y = (h + 3) / 4;
    if (blocks_x > maximum / blocks_y)
        return 0;
    const std::uint64_t blocks = blocks_x * blocks_y;
    const std::uint64_t block_bytes = format == CharacterTextureFormatBC1 ? 8 : 16;
    if (blocks > maximum / block_bytes)
        return 0;
    return static_cast<std::uint32_t>(blocks * block_bytes);
}

std::uint32_t CharacterTextureFullMipCount(std::uint32_t width,
                                          std::uint32_t height) noexcept
{
    if (width == 0 || height == 0)
        return 0;
    std::uint32_t value = std::max(width, height);
    std::uint32_t count = 0;
    while (value != 0)
    {
        ++count;
        value >>= 1;
    }
    return count;
}

bool DecodeCharacterTexture(const CharacterTextureSource& source,
                            bool keep_native_compressed,
                            CharacterTexture& texture, std::string& error)
{
    if (!IsSupportedCharacterTextureFormat(source.format))
        return Fail(texture, error, "The Xbox character texture format is not supported.");
    if (source.width == 0 || source.height == 0 ||
        source.width > kMaximumDimension || source.height > kMaximumDimension)
        return Fail(texture, error, "The Xbox character texture dimensions are invalid.");
    if (source.format == CharacterTextureFormatP8 &&
        (!IsPowerOfTwo(source.width) || !IsPowerOfTwo(source.height)))
        return Fail(texture, error,
                    "Xbox P8 character texture dimensions must be powers of two.");
    if (source.mip_levels == 0 || source.mip_levels > kMaximumMipLevels ||
        source.mip_levels > CharacterTextureFullMipCount(source.width, source.height))
        return Fail(texture, error, "The Xbox character texture mip count is invalid.");
    if (source.format == CharacterTextureFormatP8 && source.palette.size() != kPaletteBytes)
        return Fail(texture, error, "The Xbox P8 character texture palette is invalid.");

    CharacterTexture decoded;
    decoded.width = source.width;
    decoded.height = source.height;
    decoded.format = source.format;
    decoded.levels.reserve(source.mip_levels);

    std::uint64_t native_size = 0;
    std::uint64_t rgba_size = 0;
    for (std::uint32_t level = 0; level < source.mip_levels; ++level)
    {
        const std::uint32_t width = LevelWidth(source.width, level);
        const std::uint32_t height = LevelHeight(source.height, level);
        const std::uint32_t level_bytes =
            CharacterTextureLevelBytes(source.format, width, height);
        if (level_bytes == 0)
            return Fail(texture, error, "The Xbox character texture level size is invalid.");

        if (native_size > std::numeric_limits<std::uint32_t>::max() - level_bytes)
            return Fail(texture, error, "The Xbox character texture mip chain is too large.");
        const std::uint64_t level_rgba =
            std::uint64_t(width) * height * 4;
        if (level_rgba > std::numeric_limits<std::uint32_t>::max() ||
            rgba_size > std::numeric_limits<std::uint32_t>::max() - level_rgba)
            return Fail(texture, error, "The Xbox character texture RGBA chain is too large.");

        CharacterTextureMipLevel mip;
        mip.width = width;
        mip.height = height;
        mip.native_offset = static_cast<std::uint32_t>(native_size);
        mip.native_bytes = level_bytes;
        mip.rgba_bytes = static_cast<std::uint32_t>(level_rgba);
        decoded.levels.push_back(std::move(mip));
        native_size += level_bytes;
        rgba_size += level_rgba;
    }

    if (source.data.size() != native_size)
        return Fail(texture, error,
                    "The Xbox character texture data size does not match its mip chain.");

    std::size_t native_offset = 0;
    for (CharacterTextureMipLevel& level : decoded.levels)
    {
        const auto level_data = source.data.subspan(native_offset, level.native_bytes);
        if (source.format == CharacterTextureFormatP8)
            DecodeP8Level(level_data, source.palette, level.width, level.height, level.rgba);
        else
            DecodeCompressedLevel(level_data, source.format, level.width, level.height,
                                  level.rgba);

        if (keep_native_compressed &&
            (source.format == CharacterTextureFormatBC2 ||
             source.format == CharacterTextureFormatBC3))
            level.native_compressed.assign(level_data.begin(), level_data.end());
        native_offset += level.native_bytes;
    }

    decoded.native_bytes = static_cast<std::uint32_t>(native_size);
    decoded.rgba_bytes = static_cast<std::uint32_t>(rgba_size);
    texture = std::move(decoded);
    error.clear();
    return true;
}
} // namespace MikuPan::Xbox
