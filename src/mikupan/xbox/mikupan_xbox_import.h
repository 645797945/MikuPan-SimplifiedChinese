#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>

namespace MikuPan::Xbox {

enum class GalleryImportResult {
    NoSource,
    Cached,
    Imported,
    InvalidSource,
    WriteFailed,
};

inline constexpr std::string_view GalleryCacheRelativePath = ".mikupan-xbox/gallery-v2";

GalleryImportResult PrepareGalleryAssets(const std::filesystem::path& binary,
                                          const std::filesystem::path& cache_directory);
#ifdef _WIN32
bool FatalStoryAssetsReady();
bool GalleryAssetsReady();
bool GalleryScrollReady();
bool IsGalleryAssetFileName(std::string_view name);
#else
inline bool FatalStoryAssetsReady() { return false; }
inline bool GalleryAssetsReady() { return false; }
inline bool GalleryScrollReady() { return false; }
inline bool IsGalleryAssetFileName(std::string_view) { return false; }
#endif

std::string GalleryAssetFileName(std::size_t index);

} // namespace MikuPan::Xbox
