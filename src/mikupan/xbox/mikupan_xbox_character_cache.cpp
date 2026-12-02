#include "mikupan_xbox_character_cache.h"
#include "mikupan_xbox_character_runtime_models.h"
#include "mikupan_xbox_character_texture_build.h"

#include "mikupan/io/mikupan_file.h"
#include "mikupan/rendering/mikupan_font_identity.h"

#include <SDL3/SDL_filesystem.h>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string_view>
#include <zlib.h>

namespace MikuPan::Xbox
{
namespace
{
constexpr std::size_t PackSize = 40205508;
constexpr std::size_t PackEntries = 509;
constexpr std::size_t HeaderSize = 160;
constexpr std::size_t EntrySize = 256;
constexpr std::uint32_t CharacterComponent = 4;
constexpr std::string_view PackSha256 =
    "53520953c406797406559d618c810db105fc908a1e0f84e664be91e83320bcd0";
constexpr std::string_view TexturePackSha256 =
    "463481aafc53fd65d008151920cccc3d7be5f941688c7f577fa7184d9133f401";

struct Cache
{
    std::vector<std::uint8_t> bytes;
    std::map<std::string, std::size_t> characters;
};

std::uint32_t Le32(const std::uint8_t* p)
{
    return std::uint32_t(p[0]) | std::uint32_t(p[1]) << 8 |
           std::uint32_t(p[2]) << 16 | std::uint32_t(p[3]) << 24;
}

std::uint64_t Le64(const std::uint8_t* p)
{
    return Le32(p) | std::uint64_t(Le32(p + 4)) << 32;
}

Cache LoadCache(const std::filesystem::path& relative, std::size_t pack_size,
                std::size_t entry_count, std::string_view digest)
{
    const char* base = SDL_GetBasePath();
    if (!base || !MikuPan_IsJapaneseGameData())
        return {};

    const auto path = std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(base))) /
        "binary" / relative;
    std::error_code error;
    if (std::filesystem::file_size(path, error) != pack_size || error)
        return {};

    Cache cache;
    cache.bytes.resize(pack_size);
    std::ifstream file(path, std::ios::binary);
    if (!file.read(reinterpret_cast<char*>(cache.bytes.data()), pack_size) ||
        MikuPanFonts::HashBytes(cache.bytes.data(), cache.bytes.size()) != digest)
        return {};

    const auto* header = cache.bytes.data();
    if (std::memcmp(header, "MPSXBOX\0", 8) != 0 || Le32(header + 8) != 1 ||
        Le32(header + 12) != EntrySize || Le64(header + 16) != pack_size ||
        Le64(header + 24) != HeaderSize || Le64(header + 32) != entry_count)
        return {};

    // The whole-file fingerprint authenticates the index and payload.
    for (std::size_t i = 0; i < entry_count; ++i)
    {
        const std::size_t entry_offset = HeaderSize + i * EntrySize;
        const auto* entry = header + entry_offset;
        if (Le32(entry + 160) != CharacterComponent)
            continue;

        const auto* key = reinterpret_cast<const char*>(entry);
        const auto* end = std::find(key, key + 160, '\0');
        const auto offset = Le64(entry + 176);
        const auto stored = Le64(entry + 184);
        const auto decoded = Le64(entry + 192);
        const auto compression = Le32(entry + 168);
        if (end == key || end == key + 160 || offset > pack_size ||
            stored > pack_size - offset || decoded == 0 || decoded > pack_size ||
            compression > 1 || (!compression && stored != decoded) ||
            !cache.characters.emplace(std::string(key, end), entry_offset).second)
            return {};
    }
    if (!cache.characters.contains("characters/textures.bin"))
        return {};
    return cache;
}

const Cache& GetCache()
{
    // Called from the game/render thread after the PS2 data revision is known.
    static const Cache cache = LoadCache(".mikupan-xbox/character-runtime-preview-v1.mpxb",
                                         PackSize, PackEntries, PackSha256);
    return cache;
}

const Cache& GetTextureCache()
{
    static const Cache cache = LoadCache(CharacterTextureRuntimeCacheRelativePath,
        CharacterTextureRuntimeCacheBytes, CharacterTextureRuntimeTextureCount + 1, TexturePackSha256);
    return cache;
}

const Cache& CacheContainingAsset(const std::string& key)
{
    if (key == "characters/textures.bin" ||
        (key.starts_with("characters/texture/") && key.ends_with("/rgba.bin")))
    {
        const auto& generated = GetTextureCache();
        if (generated.characters.contains(key))
            return generated;
    }
    return GetCache();
}
} // namespace

bool CharacterCacheAvailable()
{
    return RuntimeCharacterModelsAvailable() || !GetCache().characters.empty();
}

bool ReadCharacterAsset(const std::string& key, std::vector<std::uint8_t>& bytes,
                        CharacterAssetInfo* info, std::string& error)
{
    if (ReadRuntimeCharacterModel(key, bytes, info))
    {
        error.clear();
        return true;
    }
    const auto& cache = CacheContainingAsset(key);
    const auto found = cache.characters.find(key);
    if (found == cache.characters.end())
    {
        error = "The prepared Japanese Xbox character asset is unavailable.";
        return false;
    }
    const auto* entry = cache.bytes.data() + found->second;
    const auto* data = cache.bytes.data() + Le64(entry + 176);
    const auto stored = static_cast<uLong>(Le64(entry + 184));
    auto decoded = static_cast<uLongf>(Le64(entry + 192));
    if (Le32(entry + 168))
    {
        bytes.resize(decoded);
        if (uncompress(bytes.data(), &decoded, data, stored) != Z_OK ||
            decoded != bytes.size())
        {
            bytes.clear();
            error = "Could not expand the prepared Japanese Xbox character asset.";
            return false;
        }
    }
    else
    {
        bytes.assign(data, data + stored);
    }
    if (info)
        *info = {static_cast<CharacterAssetType>(Le32(entry + 164)),
                 Le32(entry + 232), Le32(entry + 236), Le32(entry + 240)};
    error.clear();
    return true;
}
} // namespace MikuPan::Xbox
