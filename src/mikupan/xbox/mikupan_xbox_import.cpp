#include "mikupan_xbox_import.h"
#include "mikupan_xbox_armored_action.h"
#include "mikupan_xbox_armored_assets.h"
#include "mikupan_xbox_character_runtime_models.h"
#include "mikupan_xbox_component_import.h"
#include "mikupan_xbox_documents.h"
#include "mikupan_xbox_ending.h"
#include "mikupan_xbox_gallery_assets.h"
#include "mikupan_xbox_ghost.h"
#include "mikupan_xbox_hint.h"
#include "mikupan_xbox_items.h"
#include "mikupan_xdvdfs.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

extern "C" {
#include <libavutil/mem.h>
#include <libavutil/sha.h>
}
#include <zlib.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>

namespace MikuPan::Xbox {
namespace {

using Bytes = std::vector<std::uint8_t>;
namespace fs = std::filesystem;

constexpr std::string_view MediaDirectory = "Media/tim/";
constexpr std::string_view GameExecutableHash =
    "54cff7979d5b77a86c68ba09f9efd90335b465e38d39865a2a3a941b2c405def";
constexpr std::size_t GameExecutableSize = 1851392;
constexpr std::size_t MenuFrameCount = 1;
constexpr std::size_t ThumbnailCount = GalleryPictureCount;
constexpr std::size_t CachedImageCount = MenuFrameCount + 2 * ThumbnailCount + GalleryPictureCount;
constexpr std::size_t MaxPngSize = 2 * 1024 * 1024;
constexpr std::array<std::uint8_t, 8> CacheMagic{'M', 'P', 'X', 'G', 2, 0, 0, 0};
constexpr std::size_t CacheIndexSize = CacheMagic.size() + CachedImageCount * 8;
constexpr std::array<std::uint8_t, 8> PngSignature{137, 80, 78, 71, 13, 10, 26, 10};
constexpr std::string_view ScrollImageName = "menu-scroll.png";
constexpr std::string_view ScrollCacheIndex = "scroll.mpxg";
constexpr std::array<std::uint8_t, 8> ScrollCacheMagic{'M', 'P', 'X', 'S', 1, 0, 0, 0};
bool gallery_assets_ready = false;
bool gallery_scroll_ready = false;

struct SourceFile {
    std::string_view name;
    std::size_t size;
    std::string_view sha256;
};

constexpr SourceFile GalleryScrollSource{
    "pl_stts_j.xp2", 258048, "09abd63c0161c412b95b9e3c88ff6eff9048bca659e0ba934b27b7a92e86eff3",
};

// Japanese Title 54430004, Region 2, Version 2. The loose files can be
// identified by their digests without the executable.
constexpr std::array<SourceFile, 2 + GalleryPictureCount> GalleryFiles{{
    {"xb_gallery_j.xp2", 63488, "1fe2b774c19dc7ca9fdc13aea873334ffea56141bf22bc36c0b45c8fd4f5027d"},
    {"xb_gallery_icon.xp2", 186368, "2144425d430e9688d208efbec70b49e874c3daec4e7b9dae10f9f836ec645f27"},
    {"xb_gallery_pic01.xp2", 342016, "aa4234d0f6ebb098de4db26d8e73122acd0c1156b74553120ca819b05d936d40"},
    {"xb_gallery_pic02.xp2", 342016, "f699580f5f0bff8d617ed20603f5ee28dd91d87bac226d4386c7eb933799b2f0"},
    {"xb_gallery_pic03.xp2", 342016, "27af2b23179269ecbd9f04fe8c47ae61025b03bf077879e391a83efc890c7432"},
    {"xb_gallery_pic04.xp2", 342016, "4a7a31016f0343ec8640db2e1f11b7c4000bbebff06331791ee36b493e884fa3"},
    {"xb_gallery_pic05.xp2", 342016, "d2d23b00f9679ef8aa2bd720025b28707e96c847d314db0a7c7a787f527cbe4b"},
    {"xb_gallery_pic06.xp2", 342016, "f387aed27a3542a4e33249465af47b76607b4aa962157e0bc5de6cae18ebd0f5"},
    {"xb_gallery_pic07.xp2", 342016, "0bece410c23b9980a5aba5e1c54f9d4d519c3378002400449bd986b1f37aacb2"},
    {"xb_gallery_pic08.xp2", 342016, "eb2dc439b687e368fad7f8d14198ed00efcfbbf825955633b987cfd9a5c30962"},
    {"xb_gallery_pic09.xp2", 342016, "5971b5b9d2164ee6fd3d767d9401b70972321410683f8a7ed81f1b9909eda901"},
    {"xb_gallery_pic10.xp2", 342016, "de4008dc194177edfc5d3ca4faf494360da4dc03f01c87481101b19eb910447b"},
    {"xb_gallery_pic11.xp2", 342016, "90643eee8ebd28ab7875f3652534d8fd39a7f743455c83072c373877408f5f5f"},
    {"xb_gallery_pic12.xp2", 342016, "e577d903a2a67606d3203303bd9a0af82da5ddc1dd20ce79d3a2f95d87b23384"},
    {"xb_gallery_pic13.xp2", 342016, "62081a71ea7acb12aff637b903ff1ec384c3a96ef0f5ee91b61c5f5d2752fbb9"},
    {"xb_gallery_pic14.xp2", 342016, "edb8e8312bf35b9d4c31537aa5abf23d15876aedea856eb2e91799687e3c886e"},
    {"xb_gallery_pic15.xp2", 342016, "831d88a5b06d4d105f7b761d0ec790db486a1479725c7a2f3ffe5e7d54df8b22"},
    {"xb_gallery_pic16.xp2", 342016, "73373ef436499f31ee71f75e2e47fc6f8cf142e9dbbdcb20c3c1011c62e29d2d"},
    {"xb_gallery_pic17.xp2", 342016, "422e4f6c4c8c04ec1bfa50a85f4f4d3e35f530810e34623e1af4219aa34bf6d1"},
    {"xb_gallery_pic18.xp2", 342016, "d9346bdb418a95785e664634e86466f7edadc699040475682035cc0b7f406bc8"},
    {"xb_gallery_pic19.xp2", 342016, "8ae70df55769e5cd48c11a2e00455f3709e0949a818344fea94f4794f40230ef"},
    {"xb_gallery_pic20.xp2", 342016, "9aa977a80103e359e44afdbd4ccc1bdfcbc966f87df62b616f608ce18545886b"},
}};

std::optional<Bytes> ReadFile(const fs::path& path, std::size_t limit)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto length = static_cast<std::streamoff>(file.tellg());
    if (length < 0 || static_cast<std::uintmax_t>(length) > limit) {
        return std::nullopt;
    }
    Bytes bytes(static_cast<std::size_t>(length));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), length) ||
        file.peek() != std::char_traits<char>::eof()) {
        return std::nullopt;
    }
    return bytes;
}

bool MatchesSource(const std::optional<Bytes>& bytes, std::size_t size, std::string_view expected)
{
    if (!bytes || bytes->size() != size) {
        return false;
    }
    const std::unique_ptr<AVSHA, decltype(&av_free)> hash(av_sha_alloc(), av_free);
    if (!hash || av_sha_init(hash.get(), 256) != 0) {
        return false;
    }
    std::array<std::uint8_t, 32> digest{};
    av_sha_update(hash.get(), bytes->data(), bytes->size());
    av_sha_final(hash.get(), digest.data());

    constexpr std::string_view Hex = "0123456789abcdef";
    std::array<char, 64> hex{};
    for (std::size_t i = 0; i < digest.size(); ++i) {
        hex[2 * i] = Hex[digest[i] >> 4];
        hex[2 * i + 1] = Hex[digest[i] & 15];
    }
    return std::string_view(hex.data(), hex.size()) == expected;
}

void AppendU32(Bytes& output, std::uint32_t value)
{
    for (int shift = 0; shift < 32; shift += 8) {
        output.push_back(static_cast<std::uint8_t>(value >> shift));
    }
}

std::uint32_t ReadU32(std::span<const std::uint8_t> input)
{
    return std::uint32_t{input[0]} | std::uint32_t{input[1]} << 8 |
           std::uint32_t{input[2]} << 16 | std::uint32_t{input[3]} << 24;
}

std::string NumberedPngName(std::string prefix, std::size_t number)
{
    if (number < 10)
        prefix += '0';
    return prefix + std::to_string(number) + ".png";
}

std::string AssetFileName(std::size_t index)
{
    if (index < MenuFrameCount)
        return "menu-frame.png";

    const std::size_t image_index = index - MenuFrameCount;
    if (image_index < ThumbnailCount)
        return NumberedPngName("thumbnail-", image_index);
    if (image_index < 2 * ThumbnailCount)
        return NumberedPngName("thumbnail-selected-", image_index - ThumbnailCount);
    return NumberedPngName("picture-", image_index - 2 * ThumbnailCount + 1);
}

void AppendCacheIndexEntry(Bytes& output, std::span<const std::uint8_t> png)
{
    AppendU32(output, static_cast<std::uint32_t>(png.size()));
    AppendU32(output, crc32_z(0, png.data(), png.size()));
}

bool WriteCache(const fs::path& destination, std::span<const std::uint8_t> bytes);

bool ValidCachedImage(const fs::path& path, std::uint32_t size, std::uint32_t checksum)
{
    if (size < PngSignature.size() || size > MaxPngSize)
        return false;
    const auto png = ReadFile(path, size);
    return png && png->size() == size &&
           std::ranges::equal(std::span<const std::uint8_t>(*png).first(PngSignature.size()),
                              PngSignature) &&
           crc32_z(0, png->data(), png->size()) == checksum;
}

bool ValidCache(const fs::path& directory)
{
    const auto index = ReadFile(directory / "index.mpxg", CacheIndexSize);
    if (!index || index->size() != CacheIndexSize ||
        !std::ranges::equal(std::span<const std::uint8_t>(*index).first(CacheMagic.size()),
                            CacheMagic)) {
        return false;
    }
    std::span<const std::uint8_t> entries(*index);
    entries = entries.subspan(CacheMagic.size());
    for (std::size_t i = 0; i < CachedImageCount; ++i) {
        if (!ValidCachedImage(directory / AssetFileName(i), ReadU32(entries),
                              ReadU32(entries.subspan(4))))
            return false;
        entries = entries.subspan(8);
    }
    return entries.empty();
}

bool ValidScrollCache(const fs::path& directory)
{
    const auto index = ReadFile(directory / ScrollCacheIndex, ScrollCacheMagic.size() + 8);
    if (!index || index->size() != ScrollCacheMagic.size() + 8 ||
        !std::ranges::equal(std::span(*index).first(ScrollCacheMagic.size()), ScrollCacheMagic))
        return false;

    const auto entry = std::span(*index).subspan(ScrollCacheMagic.size());
    return ValidCachedImage(directory / ScrollImageName, ReadU32(entry), ReadU32(entry.subspan(4)));
}

template<class ReadSource>
std::optional<Bytes> ReadVerifiedSource(ReadSource& read, const SourceFile& file)
{
    auto source = read(std::string(MediaDirectory) + std::string(file.name), file.size);
    if (!MatchesSource(source, file.size, file.sha256))
        return std::nullopt;
    return source;
}

template<class ReadSource>
bool PrepareGalleryScroll(ReadSource read, const fs::path& directory)
{
    const auto source = ReadVerifiedSource(read, GalleryScrollSource);
    if (!source)
        return false;
    NotifyCachePreparationStarted();
    const auto scroll = ConvertGalleryScroll(*source);
    if (!scroll || !WriteCache(directory / ScrollImageName, *scroll))
        return false;

    Bytes index(ScrollCacheMagic.begin(), ScrollCacheMagic.end());
    AppendCacheIndexEntry(index, *scroll);
    return WriteCache(directory / ScrollCacheIndex, index);
}

template<class ReadSource>
bool ConvertGallery(ReadSource read, const fs::path& cache_directory)
{
    // The index is installed last so a partial conversion is never a cache hit.
    Bytes cache_index(CacheMagic.begin(), CacheMagic.end());
    std::size_t output_index = 0;
    const auto write_image = [&](std::span<const std::uint8_t> png) {
        if (png.size() > MaxPngSize ||
            !WriteCache(cache_directory / AssetFileName(output_index), png))
            return false;
        AppendCacheIndexEntry(cache_index, png);
        ++output_index;
        return true;
    };

    const auto menu_source = ReadVerifiedSource(read, GalleryFiles[0]);
    const auto thumbnail_source = ReadVerifiedSource(read, GalleryFiles[1]);
    if (!menu_source || !thumbnail_source)
        return false;
    NotifyCachePreparationStarted();
    const auto menu = ConvertGalleryMenu(*menu_source, *thumbnail_source);
    if (!menu || !write_image(menu->frame))
        return false;
    for (const auto& thumbnail : menu->thumbnails) {
        if (!write_image(thumbnail))
            return false;
    }
    for (const auto& selected_thumbnail : menu->selected_thumbnails) {
        if (!write_image(selected_thumbnail))
            return false;
    }

    for (const auto& file : std::span(GalleryFiles).subspan(2)) {
        const auto source = ReadVerifiedSource(read, file);
        if (!source)
            return false;
        const auto picture = ConvertGalleryPicture(*source);
        if (!picture || !write_image(*picture))
            return false;
    }
    return output_index == CachedImageCount &&
           WriteCache(cache_directory / "index.mpxg", cache_index);
}

bool IsIso(const fs::path& path)
{
    const auto extension = path.extension().native();
    const bool is_iso = extension.size() == 4 && extension[0] == L'.' &&
           (extension[1] == L'i' || extension[1] == L'I') &&
           (extension[2] == L's' || extension[2] == L'S') &&
           (extension[3] == L'o' || extension[3] == L'O');
    const bool is_xiso = extension.size() == 5 && extension[0] == L'.' &&
           (extension[1] == L'x' || extension[1] == L'X') &&
           (extension[2] == L'i' || extension[2] == L'I') &&
           (extension[3] == L's' || extension[3] == L'S') &&
           (extension[4] == L'o' || extension[4] == L'O');
    return is_iso || is_xiso;
}

bool WriteCache(const fs::path& destination, std::span<const std::uint8_t> bytes)
{
    std::error_code error;
    fs::create_directories(destination.parent_path(), error);
    if (error) {
        return false;
    }
    auto temporary = destination;
    temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";

    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    file.close();
    if (file && MoveFileExW(temporary.c_str(), destination.c_str(),
                           MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return true;
    }
    fs::remove(temporary, error);
    return false;
}

} // namespace

GalleryImportResult PrepareGalleryAssets(const fs::path& binary,
                                          const fs::path& cache_directory)
{
    const bool cached = ValidCache(cache_directory);
    gallery_assets_ready = cached;
    gallery_scroll_ready = ValidScrollCache(cache_directory);
    if (cached && gallery_scroll_ready)
        return GalleryImportResult::Cached;

    std::error_code error;
    if (!cached)
        fs::remove(cache_directory / "index.mpxg", error);

    bool found_source = false;
    const auto read_loose = [&binary](const std::string& path, std::size_t size) {
        return ReadFile(binary / path, size);
    };
    if (!gallery_assets_ready) {
        for (const auto& asset : GalleryFiles) {
            error.clear();
            if (fs::exists(binary / MediaDirectory / std::string(asset.name), error)) {
                found_source = true;
                break;
            }
        }
        if (found_source)
            gallery_assets_ready = ConvertGallery(read_loose, cache_directory);
    }
    if (!gallery_scroll_ready)
        gallery_scroll_ready = PrepareGalleryScroll(read_loose, cache_directory);

    for (fs::directory_iterator it(binary, error), end; !error && it != end &&
         (!gallery_assets_ready || !gallery_scroll_ready); it.increment(error)) {
        std::error_code file_error;
        if (!IsIso(it->path()) || !it->is_regular_file(file_error)) {
            continue;
        }
        found_source = true;
        Xdvdfs disc(it->path());
        if (!disc.valid()) {
            continue;
        }
        if (!MatchesSource(disc.read("default.xbe", GameExecutableSize), GameExecutableSize, GameExecutableHash)) {
            continue;
        }
        const auto read_disc = [&disc](const std::string& path, std::size_t size) {
            return disc.read(path, size);
        };
        if (!gallery_assets_ready)
            gallery_assets_ready = ConvertGallery(read_disc, cache_directory);
        if (!gallery_scroll_ready)
            gallery_scroll_ready = PrepareGalleryScroll(read_disc, cache_directory);
    }
    if (gallery_assets_ready)
        return cached ? GalleryImportResult::Cached : GalleryImportResult::Imported;
    return found_source ? GalleryImportResult::InvalidSource : GalleryImportResult::NoSource;
}

bool FatalStoryAssetsReady()
{
    return ThirdEndingMoviePath() != nullptr
        && RuntimeCharacterModelsAvailable()
        && !ArmoredActionSourceBytes().empty()
        && !ArmoredDamageRgba().empty()
        && MikuPanXbox::GhostSourcesReady()
        && MikuPanXbox::FatalCandleHintReady()
        && MikuPanXbox::XboxMapItemsReady()
        && !JustKillSpriteRgba(false).empty()
        && XboxDocumentTextAvailable();
}

bool GalleryAssetsReady()
{
    return gallery_assets_ready;
}

bool GalleryScrollReady()
{
    return gallery_scroll_ready;
}

std::string GalleryAssetFileName(std::size_t index)
{
    return index < CachedImageCount ? AssetFileName(index) : std::string();
}

bool IsGalleryAssetFileName(std::string_view name)
{
    if (name == ScrollImageName)
        return GalleryScrollReady();
    for (std::size_t index = 0; index < CachedImageCount; ++index) {
        if (GalleryAssetFileName(index) == name)
            return true;
    }
    return false;
}

} // namespace MikuPan::Xbox
