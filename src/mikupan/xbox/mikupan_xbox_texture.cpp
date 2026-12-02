#include "mikupan_xbox_texture.h"
#include "mikupan_xbox_character_cache.h"
#include "mikupan/rendering/mikupan_gpu.h"
#include "mikupan/rendering/mikupan_gl_compat.h"
#include "mikupan/rendering/mikupan_pipeline.h"
#include "mikupan/rendering/mikupan_renderer.h"
#include "mikupan/rendering/mikupan_font_identity.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <utility>
#include <vector>

namespace MikuPan::Xbox
{
namespace
{
struct Texture
{
    uint32_t width = 0, height = 0, format = 0, native_size = 0, rgba_size = 0;
    std::string key;
    unsigned int gpu = 0;
    bool failed = false;
};
std::vector<Texture> textures;
std::string registry_error;
uint32_t registry_stamp = 0;
bool registry_attempted = false;

uint32_t Le32(const uint8_t* p)
{
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
uint32_t Le16(const uint8_t* p)
{
    return uint32_t(p[0]) | uint32_t(p[1]) << 8;
}
std::string Hex(const uint8_t* p, size_t n)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(n * 2);
    for (size_t i = 0; i < n; ++i)
    {
        result += digits[p[i] >> 4];
        result += digits[p[i] & 15];
    }
    return result;
}
void BindHandle(unsigned int texture, bool black_white)
{
    MikuPan_ActiveTextureCached(GL_TEXTURE0);
    MikuPan_BindTexture2DCached(texture); // 0 selects the existing opaque white fallback.
    MikuPan_GPUSetBlackWhiteTexel(black_white);
}
bool Fail(std::string& error, const char* text)
{
    registry_error = text;
    error = registry_error;
    return false;
}
uint32_t LevelBytes(uint32_t width, uint32_t height, bool compressed)
{
    return compressed ? ((width + 3) / 4) * ((height + 3) / 4) * 16 : width * height * 4;
}
unsigned int Upload(Texture& texture, const char* suffix, bool compressed)
{
    std::vector<uint8_t> bytes;
    std::string error;
    CharacterAssetInfo info;
    if (!ReadCharacterAsset(texture.key + suffix, bytes, &info, error)
        || info.type != CharacterAssetType::Bytes
        || info.width != texture.width || info.height != texture.height || info.count != 3
        || bytes.size() != (compressed ? texture.native_size : texture.rgba_size))
        return 0;
    std::array<MikuPan_GPUTextureMipData, 3> levels{};
    uint32_t w = texture.width, h = texture.height;
    size_t offset = 0;
    for (auto& level : levels)
    {
        const uint32_t size = LevelBytes(w, h, compressed);
        if (size > bytes.size() - offset)
            return 0;
        level = {bytes.data() + offset, size};
        offset += size;
        w = std::max(w / 2, 1u);
        h = std::max(h / 2, 1u);
    }
    if (offset != bytes.size())
        return 0;
    const auto format = compressed
        ? (texture.format == 2 ? MIKUPAN_GPU_TEXTURE_DATA_BC2 : MIKUPAN_GPU_TEXTURE_DATA_BC3)
        : MIKUPAN_GPU_TEXTURE_DATA_RGBA8;
    // Xbox RGBA is already decoded: do not apply PS2 palette/alpha expansion.
    return MikuPan_GPUCreateTextureMipChain(texture.width, texture.height, format,
                                           levels.data(), unsigned(levels.size()), 1);
}
} // namespace

void ReleaseCharacterTextures()
{
    const bool has_gpu_textures = std::any_of(textures.begin(), textures.end(),
        [](const Texture& texture) { return texture.gpu != 0; });
    if (has_gpu_textures && MikuPan_GPUGetDevice() != nullptr)
    {
        MikuPan_FlushTexturedSpriteBatch();
        BindHandle(0, false);
        for (const auto& texture : textures)
            if (texture.gpu) MikuPan_GPUReleaseTexture(texture.gpu);
    }
    textures.clear();
    registry_error.clear();
    registry_stamp = 0;
    registry_attempted = false;
}

bool LoadCharacterTextureRegistry(std::string& error)
{
    if (registry_attempted)
    {
        error = registry_error;
        return registry_error.empty();
    }
    registry_attempted = true;
    std::vector<uint8_t> bytes;
    CharacterAssetInfo info;
    if (!ReadCharacterAsset("characters/textures.bin", bytes, &info, error))
    {
        registry_error = error;
        return false;
    }
    if (info.type != CharacterAssetType::Table
        || bytes.size() < 24 || std::memcmp(bytes.data(), "XBTEX01\0", 8)
        || Le32(bytes.data() + 8) != 1 || Le32(bytes.data() + 16) != 64
        || Le32(bytes.data() + 20) != 0)
        return Fail(error, "The character texture catalog header is invalid.");
    const uint32_t count = Le32(bytes.data() + 12);
    if (count == 0 || count > 512 || info.count != count || bytes.size() != 24 + size_t(count) * 64)
        return Fail(error, "The character texture catalog size is invalid.");
    std::vector<Texture> parsed(count + 1);
    std::string previous_key;
    for (uint32_t i = 0; i < count; ++i)
    {
        const uint8_t* record = bytes.data() + 24 + size_t(i) * 64;
        Texture texture;
        texture.width = Le16(record + 4);
        texture.height = Le16(record + 6);
        texture.format = Le32(record + 8);
        texture.native_size = Le32(record + 16);
        texture.rgba_size = Le32(record + 20);
        const auto content_id = Hex(record + 24, 32);
        if (Le32(record) != i + 1 || texture.width < 4 || texture.height < 4
            || texture.width > 4096 || texture.height > 4096
            || (texture.width & (texture.width - 1)) || (texture.height & (texture.height - 1))
            || (texture.format != 2 && texture.format != 3) || Le32(record + 12) != 3
            || (i && content_id <= previous_key)
            || std::any_of(record + 56, record + 64, [](uint8_t b) { return b != 0; }))
            return Fail(error, "A character texture catalog record is invalid.");
        uint32_t w = texture.width, h = texture.height, native_size = 0, rgba_size = 0;
        for (unsigned level = 0; level < 3; ++level)
        {
            native_size += LevelBytes(w, h, true);
            rgba_size += LevelBytes(w, h, false);
            w = std::max(w / 2, 1u);
            h = std::max(h / 2, 1u);
        }
        if (texture.native_size != native_size || texture.rgba_size != rgba_size)
            return Fail(error, "A character texture mip-chain size is invalid.");
        previous_key = content_id;
        texture.key = "characters/texture/" + content_id;
        parsed[i + 1] = std::move(texture);
    }
    const auto digest = MikuPanFonts::HashBytes(bytes.data(), bytes.size());
    if (digest.size() != 64)
        return Fail(error, "The character texture catalog digest is invalid.");
    constexpr char digits[] = "0123456789abcdef";
    uint8_t prefix[4]{};
    for (size_t i = 0; i < 4; ++i)
    {
        const auto hi = std::strchr(digits, digest[i * 2]);
        const auto lo = std::strchr(digits, digest[i * 2 + 1]);
        if (!hi || !lo)
            return Fail(error, "The character texture catalog digest is invalid.");
        prefix[i] = uint8_t((hi - digits) * 16 + (lo - digits));
    }
    registry_stamp = Le32(prefix);
    textures = std::move(parsed);
    error.clear();
    return true;
}

bool ValidateCharacterTextureBinding(uint32_t id, uint32_t flags, uint32_t catalog_stamp,
                                     std::string& error)
{
    if (!LoadCharacterTextureRegistry(error)) return false;
    if ((flags & ~(CharacterTextureBlackWhite | CharacterTexturePlayerClut)) != 0
        || catalog_stamp != registry_stamp || id >= textures.size())
    {
        error = "A character texture binding does not match the active catalog.";
        return false;
    }
    error.clear();
    return true;
}

void BindCharacterTexture(uint32_t id, uint32_t flags, uint32_t catalog_stamp,
                          bool player_black_white, bool map_black_white)
{
    if (MikuPan_GPUGetDevice() == nullptr || MikuPan_GPUGetCommandBuffer() == nullptr)
        return;
    std::string error;
    if ((flags & ~(CharacterTextureBlackWhite | CharacterTexturePlayerClut)) != 0
        || !LoadCharacterTextureRegistry(error) || catalog_stamp != registry_stamp || id >= textures.size())
    {
        BindHandle(0, false);
        return;
    }
    const bool black_white = (flags & CharacterTextureBlackWhite) != 0
        && ((flags & CharacterTexturePlayerClut) ? player_black_white : map_black_white);
    if (id == 0)
    {
        BindHandle(0, black_white);
        return;
    }
    auto& texture = textures[id];
    if (!texture.gpu && !texture.failed)
    {
        MikuPan_FlushTexturedSpriteBatch();
        texture.gpu = Upload(texture, "/native.bin", true);
        if (!texture.gpu) texture.gpu = Upload(texture, "/rgba.bin", false);
        texture.failed = !texture.gpu;
    }
    BindHandle(texture.gpu, texture.gpu ? black_white : false);
}
} // namespace MikuPan::Xbox
