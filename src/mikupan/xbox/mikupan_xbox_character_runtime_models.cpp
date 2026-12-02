#include "mikupan_xbox_character_runtime_models.h"

#include "mikupan_xbox_character_mesh_layout.h"
#include "mikupan_xbox_character_model_build.h"
#include "mikupan_xbox_character_texture_banks.h"
#include "mikupan_xbox_character_texture_build.h"
#include "mikupan_xbox_component_import.h"
#include "mikupan_xbox_player_assets.h"
#include "mikupan_xbox_texture.h"
#include "mikupan/rendering/mikupan_font_identity.h"

#include <array>
#include <map>
#include <utility>

namespace MikuPan::Xbox
{
namespace
{
struct ModelAsset
{
    std::vector<std::uint8_t> bytes;
    unsigned parts;
};
using Models = std::map<std::string, ModelAsset, std::less<>>;
Models models;

constexpr std::array<std::string_view, 9> BodyFiles{
    "m000_miku.mpx", "m000_miku5.mpx", "m000_miku2.mpx",
    "m000_miku2.mpx", "m000_miku2.mpx", "m000_miku4.mpx",
    "m000_miku4.mpx", "m000_miku4.mpx", "m000_mikuj.mpx",
};
constexpr std::array<std::string_view, 2> AccessoryFiles{"m000_miku.acs", "m000_miku2.acs"};
constexpr PlayerAssets::Asset ArmoredModel{
    "characters/model/armored.bin", 169168,
    "45861911ff869a2d6a5c57d09cf518e3f3d131820ef7f6f4ab0b19cade3fc59d",
};

void StoreLittleEndian(std::uint8_t* dest, std::uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        dest[i] = static_cast<std::uint8_t>(value >> (8 * i));
}

bool BindTextures(CharacterModelBuild& model, CharacterMeshSourceKind kind,
                  unsigned variant)
{
    for (const auto& relocation : model.texture_relocations)
    {
        unsigned texture = 0;
        if (!relocation.white)
        {
            unsigned bank = variant;
            if (kind == CharacterMeshSourceKind::Accessory)
            {
                if (relocation.source_slot != 1 && relocation.source_slot != 3)
                    return false;
                bank = 9 + 2 * variant + (relocation.source_slot == 3);
            }
            else if (kind == CharacterMeshSourceKind::Armored)
                bank = 13;
            const auto entries = CharacterTextureBanks::Banks[bank];
            const auto index = static_cast<std::size_t>(relocation.source_texture_index);
            if (index >= entries.size() || entries[index] == 0)
                return false;
            texture = entries[index];
        }
        const auto flags = CharacterTextureBlackWhite |
            (kind == CharacterMeshSourceKind::Armored ? 0u : CharacterTexturePlayerClut);
        auto* slot = model.bytes.data() + relocation.slot_offset;
        StoreLittleEndian(slot, texture);
        StoreLittleEndian(slot + 4, flags);
        StoreLittleEndian(slot + 8, CharacterTextureSlotMarker);
        StoreLittleEndian(slot + 12, CharacterTextureRuntimeCatalogStamp);
    }
    return true;
}

bool ConvertModel(const std::filesystem::path& binary, const std::filesystem::path& source_cache,
                  std::string_view filename, CharacterMeshSourceKind kind, unsigned variant,
                  const PlayerAssets::Asset& asset, Models& output, std::string& error)
{
    const auto path = std::string("Media/3ddata/man/mdl/") + std::string(filename);
    auto source = ReadCharacterModelSource(binary, source_cache, path);
    if (!source)
    {
        error = "The verified source is unavailable: " + path;
        return false;
    }

    CharacterModelBuild model;
    if (!BuildCharacterModel(*source, kind,
            [](auto bytes, const auto& part, auto& prefix_bytes, auto& prefix_error) {
                CharacterMeshLayoutPrefix prefix;
                return WriteCharacterMeshLayoutPrefix(bytes, part, prefix_bytes, prefix, prefix_error);
            }, model, error))
        return false;
    if (!BindTextures(model, kind, variant) || model.bytes.size() != asset.bytes ||
        MikuPanFonts::HashBytes(model.bytes.data(), model.bytes.size()) != asset.sha256)
    {
        error = std::string("The generated model did not match its verified layout: ") + asset.key;
        return false;
    }
    output.emplace(asset.key, ModelAsset{std::move(model.bytes), static_cast<unsigned>(model.parts.size())});
    return true;
}
} // namespace

bool PrepareRuntimeCharacterModels(const std::filesystem::path& binary, std::string& error)
{
    models.clear();
    const auto cache = binary / CharacterTextureSourceCacheRelativePath;
    Models prepared;
    for (unsigned i = 0; i < BodyFiles.size(); ++i)
        if (!ConvertModel(binary, cache, BodyFiles[i], CharacterMeshSourceKind::Costume, i,
                          PlayerAssets::Bodies[i].asset, prepared, error))
            return false;

    for (unsigned i = 0; i < AccessoryFiles.size(); ++i)
        if (!ConvertModel(binary, cache, AccessoryFiles[i], CharacterMeshSourceKind::Accessory,
                          i, PlayerAssets::Accessories[i], prepared, error))
            return false;

    if (!ConvertModel(binary, cache, "m062_musya.mdl", CharacterMeshSourceKind::Armored, 0,
                      ArmoredModel, prepared, error))
        return false;

    auto animation = ReadCharacterModelSource(binary, cache, "Media/3ddata/man/anm/m000_miku.anm");
    if (!animation)
    {
        error = "The verified Japanese Xbox character animation is unavailable.";
        return false;
    }
    prepared.emplace(PlayerAssets::Animation.key, ModelAsset{std::move(*animation), 3});
    models = std::move(prepared);
    error.clear();
    return true;
}

bool RuntimeCharacterModelsAvailable()
{
    return !models.empty();
}

bool ReadRuntimeCharacterModel(std::string_view key, std::vector<std::uint8_t>& bytes,
                               CharacterAssetInfo* info)
{
    const auto found = models.find(key);
    if (found == models.end())
        return false;

    bytes = found->second.bytes;
    if (info)
        *info = {CharacterAssetType::Bytes, 0, 0, found->second.parts};
    return true;
}
} // namespace MikuPan::Xbox
