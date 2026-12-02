#include "mikupan_xbox_armored_assets.h"

#include "mikupan_xbox_character_cache.h"
#include "mikupan_xbox_component_import.h"
#include "mikupan_xbox_gallery_assets.h"
#include "mikupan/rendering/mikupan_font_identity.h"

#include <array>
#include <string_view>
#include <utility>

namespace MikuPan::Xbox
{
namespace
{
constexpr char kModelKey[] = "characters/model/armored.bin";
constexpr std::string_view kModelSha256 =
    "45861911ff869a2d6a5c57d09cf518e3f3d131820ef7f6f4ab0b19cade3fc59d";
constexpr std::array<ComponentSourceFile, 1> kDamageSource{{
    {"Media/tim/enedmg/m062_e.xp2", 69632,
     "3bb488f8d97ca3c61101f1ea8153806c9c177f104d3014c120498c9485b619dd"},
}};
constexpr std::string_view kDamageRgbaSha256 =
    "831ba9bb1fa7abaf54fb85f1e0608adc2e772d23139ed5acba83c09e0955ff77";
constexpr std::size_t kDamageRgbaBytes = ArmoredDamageWidth * ArmoredDamageHeight * 4;

std::vector<std::uint8_t> damage_rgba;
} // namespace

bool ReadArmoredModel(std::vector<std::uint8_t>& bytes, std::string& error)
{
    bytes.clear();
    CharacterAssetInfo info{};
    if (!ReadCharacterAsset(kModelKey, bytes, &info, error))
        return false;

    if (info.type != CharacterAssetType::Bytes || info.count != 7 ||
        bytes.size() != ArmoredModelBytes ||
        MikuPanFonts::HashBytes(bytes.data(), bytes.size()) != kModelSha256)
    {
        bytes.clear();
        error = "The prepared Japanese Xbox Armored Warrior model is invalid.";
        return false;
    }
    return true;
}

bool PrepareArmoredDamageSource(const std::filesystem::path& binary)
{
    damage_rgba.clear();

    const auto cache = binary / ".mikupan-xbox" / "armored-damage-source-v1";
    const auto result = PrepareVerifiedComponentFiles(
        binary, cache, kDamageSource, 1851392,
        "54cff7979d5b77a86c68ba09f9efd90335b465e38d39865a2a3a941b2c405def");
    if (result != ComponentImportResult::Imported && result != ComponentImportResult::Cached)
        return false;

    const auto source = ReadVerifiedComponentSource(binary, cache, kDamageSource,
                                                     kDamageSource[0].relative_path);
    if (!source)
        return false;
    auto textures = DecodeXboxP8Textures(*source, 1);
    if (!textures)
        return false;

    auto& texture = textures->front();
    if (texture.width != ArmoredDamageWidth || texture.height != ArmoredDamageHeight ||
        texture.rgba.size() != kDamageRgbaBytes ||
        MikuPanFonts::HashBytes(texture.rgba.data(), texture.rgba.size()) != kDamageRgbaSha256)
        return false;

    damage_rgba = std::move(texture.rgba);
    return true;
}

std::span<const std::uint8_t> ArmoredDamageRgba()
{
    return damage_rgba;
}
} // namespace MikuPan::Xbox
