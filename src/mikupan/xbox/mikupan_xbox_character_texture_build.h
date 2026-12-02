#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace MikuPan::Xbox
{
// The existing component import retains the 19 verified character sources
// below the game binary folder. This build step consumes only the twelve files
// that carry XPR0 texture banks.
inline constexpr std::string_view CharacterTextureSourceCacheRelativePath =
    ".mikupan-xbox/character-model-source-v1";

// Texture-only MPSXBOX v1 companion pack. It contains the canonical XBTEX01
// catalog plus one uncompressed RGBA mip chain per catalog entry. The existing
// character-runtime-preview-v1.mpxb remains the model/preview source until a
// later integration change connects this cache to the texture registry.
inline constexpr std::string_view CharacterTextureRuntimeCacheRelativePath =
    ".mikupan-xbox/character-texture-runtime-v1.mpxb";

// Prepared candidate contract. The source manifest is pinned, so these values
// are a deterministic identity check rather than tunable build options.
inline constexpr std::string_view CharacterTextureCatalogSha256 =
    "98840a835f5b06e358c4af06b64c8d96936ed87de224f08e0b9ac180d8d5c640";
inline constexpr std::uint32_t CharacterTextureRuntimeCatalogStamp = 2198504600u;
inline constexpr std::uint32_t CharacterTextureRuntimeTextureCount = 176u;
inline constexpr std::uint32_t CharacterTextureRuntimeMipLevelCount = 528u;
inline constexpr std::uint32_t CharacterTextureRuntimeNativeBytes = 3246384u;
inline constexpr std::uint32_t CharacterTextureRuntimeRgbaBytes = 12985140u;
inline constexpr std::uint64_t CharacterTextureRuntimeCacheBytes = 13041900u;

enum class CharacterTextureBuildResult
{
    NoSource,
    Cached,
    Built,
    InvalidSource,
    WriteFailed,
};

struct CharacterTextureBuildStats
{
    std::uint32_t texture_count = 0;
    std::uint32_t mip_levels = 0;
    std::uint32_t native_bytes = 0;
    std::uint32_t rgba_bytes = 0;
    std::uint32_t catalog_bytes = 0;
    std::uint32_t catalog_stamp = 0;
    std::uint64_t cache_bytes = 0;
};

std::filesystem::path CharacterTextureRuntimeCachePath(
    const std::filesystem::path& binary);

// Imports the verified model sources when needed, decodes every BC2/BC3 XPR0
// texture chain, and installs the deterministic texture-only runtime pack.
// A valid existing pack is accepted without touching the sources. On failure,
// `stats` is cleared and no partially written cache is left in place.
CharacterTextureBuildResult PrepareCharacterTextureRuntimeCache(
    const std::filesystem::path& binary,
    CharacterTextureBuildStats* stats = nullptr,
    std::string* error = nullptr);

// Re-reads and fully validates the installed texture-only pack, including the
// catalog hash/stamp contract. Does not access the source cache or the XISO.
bool ValidateCharacterTextureRuntimeCache(
    const std::filesystem::path& binary,
    CharacterTextureBuildStats* stats = nullptr,
    std::string* error = nullptr);
} // namespace MikuPan::Xbox
