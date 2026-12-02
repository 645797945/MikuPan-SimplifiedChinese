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
#else
inline bool FatalStoryAssetsReady() { return false; }
#endif

bool GalleryAssetsReady();
bool GalleryScrollReady();
std::string GalleryAssetFileName(std::size_t index);
bool IsGalleryAssetFileName(std::string_view name);

} // namespace MikuPan::Xbox
