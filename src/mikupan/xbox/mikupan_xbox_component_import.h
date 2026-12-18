#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace MikuPan::Xbox
{
struct ComponentSourceFile
{
    std::string_view relative_path;
    std::size_t size;
    std::string_view sha256;
};

enum class ComponentImportResult
{
    NoSource,
    Cached,
    Imported,
    InvalidSource,
    WriteFailed,
};

using ComponentFileContents = std::vector<std::vector<std::uint8_t>>;

// The callback applies to the calling thread and is invoked on cache rebuilds.
void SetCachePreparationCallback(void (*callback)());
void NotifyCachePreparationStarted();

using CacheFileValidator = bool (*)(const std::filesystem::path&);

bool WritePreparedComponentCacheFile(const std::filesystem::path& binary,
                                     const std::filesystem::path& destination,
                                     std::span<const std::uint8_t> bytes,
                                     std::string* error = nullptr,
                                     CacheFileValidator validate = nullptr);

// Relative to the game binary folder. The Just Kill sheet cache is kept
// separate from the character model and Gallery caches.
inline constexpr std::string_view JustKillSourceCacheRelativePath =
    ".mikupan-xbox/finder-source-v1";

// Generated cache content must remain below binary. When requested, return
// verified bytes in manifest order even if writing them to the cache fails.
ComponentImportResult PrepareVerifiedComponentFiles(
    const std::filesystem::path& binary,
    const std::filesystem::path& cache_directory,
    std::span<const ComponentSourceFile> files,
    std::size_t executable_size,
    std::string_view executable_sha256,
    std::string* error = nullptr,
    ComponentFileContents* verified_contents = nullptr);

ComponentImportResult PrepareCharacterModelSources(
    const std::filesystem::path& binary,
    const std::filesystem::path& cache_directory,
    std::string* error = nullptr);

std::optional<std::vector<std::uint8_t>> ReadVerifiedComponentSource(
    const std::filesystem::path& binary,
    const std::filesystem::path& cache_directory,
    std::span<const ComponentSourceFile> files,
    std::string_view relative_path);

std::optional<std::vector<std::uint8_t>> ReadCharacterModelSource(
    const std::filesystem::path& binary,
    const std::filesystem::path& cache_directory,
    std::string_view relative_path);

// Media/tim/xb_finder_j.xp2, verified against the Japanese Xbox executable.
// The loose file or a matching XISO is imported read-only into cache_directory.
ComponentImportResult PrepareJustKillSpriteSource(
    const std::filesystem::path& binary,
    const std::filesystem::path& cache_directory,
    std::string* error = nullptr);

// Returns the verified raw XPR source from the cache, or empty if the cache
// entry is missing or does not match its recorded size/SHA-256.
std::optional<std::vector<std::uint8_t>> ReadJustKillSpriteSource(
    const std::filesystem::path& binary,
    const std::filesystem::path& cache_directory);
} // namespace MikuPan::Xbox
