#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace MikuPan::Xbox
{
// Raw Xbox XPR texture format codes. The prepared character texture index uses
// 14 (BC2) for six unique chains and 15 (BC3) for the other 170; the same
// format word also carries P8 (11) and BC1 (12) for other Xbox textures.
inline constexpr std::uint32_t CharacterTextureFormatP8 = 0x0B;
inline constexpr std::uint32_t CharacterTextureFormatBC1 = 0x0C;
inline constexpr std::uint32_t CharacterTextureFormatBC2 = 0x0E;
inline constexpr std::uint32_t CharacterTextureFormatBC3 = 0x0F;

// The runtime character catalog remaps the two prepared compressed formats to
// these ids (see mikupan_xbox_texture.cpp). Do not confuse them with XPR codes.
inline constexpr std::uint32_t CharacterTextureCatalogBC2 = 2;
inline constexpr std::uint32_t CharacterTextureCatalogBC3 = 3;

constexpr bool IsSupportedCharacterTextureFormat(std::uint32_t format) noexcept
{
    return format == CharacterTextureFormatP8 || format == CharacterTextureFormatBC1 ||
           format == CharacterTextureFormatBC2 || format == CharacterTextureFormatBC3;
}

constexpr std::uint32_t CharacterTextureFormatFromCatalogCode(
    std::uint32_t catalog_format) noexcept
{
    return catalog_format == CharacterTextureCatalogBC2
               ? CharacterTextureFormatBC2
               : catalog_format == CharacterTextureCatalogBC3 ? CharacterTextureFormatBC3 : 0;
}

// One raw texture's tight mip chain, as stored after the XPR resource header.
// Lower levels are decoded from their own bytes and are never regenerated from
// level zero. P8 additionally needs its separate 1024-byte BGRA palette
// resource (256 entries), passed through `palette`.
struct CharacterTextureSource
{
    std::uint32_t format = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t mip_levels = 0;
    std::span<const std::uint8_t> data;
    std::span<const std::uint8_t> palette;
};

struct CharacterTextureMipLevel
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t native_offset = 0;
    std::uint32_t native_bytes = 0;
    std::uint32_t rgba_bytes = 0;
    std::vector<std::uint8_t> rgba;

    // Only populated when requested for BC2/BC3. BC1 and P8 have no native
    // compressed copy here.
    std::vector<std::uint8_t> native_compressed;
};

struct CharacterTexture
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t format = 0;
    std::uint32_t native_bytes = 0;
    std::uint32_t rgba_bytes = 0;
    std::vector<CharacterTextureMipLevel> levels;
};

// Size of one tight, unaligned raw level. Returns zero for an unsupported
// format or zero dimensions. Mip levels are concatenated without padding.
std::uint32_t CharacterTextureLevelBytes(std::uint32_t format, std::uint32_t width,
                                         std::uint32_t height) noexcept;

// Number of levels in a full chain down to 1x1. Returns zero when either
// dimension is zero.
std::uint32_t CharacterTextureFullMipCount(std::uint32_t width,
                                          std::uint32_t height) noexcept;

// Decode exactly one raw Xbox character texture. `source.data` must contain
// exactly the tight concatenated levels in Xbox order; `source.palette` must
// contain 1024 bytes for P8 and is ignored for compressed formats. When
// `keep_native_compressed` is true, BC2/BC3 levels retain their exact input
// blocks in `native_compressed`. Returns false and clears `texture` on any
// malformed or unsupported input.
bool DecodeCharacterTexture(const CharacterTextureSource& source,
                            bool keep_native_compressed, CharacterTexture& texture,
                            std::string& error);
} // namespace MikuPan::Xbox
