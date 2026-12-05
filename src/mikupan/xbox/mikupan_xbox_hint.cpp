#include "mikupan_xbox_hint.h"

#ifdef _WIN32

#include "mikupan_xbox_component_import.h"
#include "mikupan_xbox_gallery_assets.h"
#include "mikupan/rendering/mikupan_font_identity.h"
#include "mikupan/rendering/mikupan_gpu.h"

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace MikuPanXbox
{
namespace
{
using Bytes = std::vector<std::uint8_t>;
using MikuPan::Xbox::ComponentImportResult;
using MikuPan::Xbox::ComponentSourceFile;

constexpr std::size_t HintWidth = 512;
constexpr std::size_t HintHeight = 256;
constexpr std::size_t HintBytes = HintWidth * HintHeight * 4;
constexpr std::size_t XboxExecutableSize = 1851392;
constexpr std::string_view XboxExecutableSha256 =
    "54cff7979d5b77a86c68ba09f9efd90335b465e38d39865a2a3a941b2c405def";
constexpr std::array<ComponentSourceFile, 1> Sources{{
    {"Media/tim/hint/hint_fndr_19.xp2", 135168,
     "fa0a31445d232b64056c33a51b29ea3e0429252bb990a7f464ddf52567d068f5"},
}};

Bytes hint_rgba;
MikuPan_TextureInfo hint_texture{};

void ReleaseTexture()
{
    if (hint_texture.id != 0)
        MikuPan_GPUReleaseTexture(hint_texture.id);
    hint_texture = {};
}
} // namespace

void PrepareFatalCandleHintSource(const std::filesystem::path& binary)
{
    hint_rgba.clear();
    ReleaseTexture();

    const auto cache = binary / ".mikupan-xbox" / "candle-hint-source-v1";
    std::string error;
    const auto result = MikuPan::Xbox::PrepareVerifiedComponentFiles(
        binary, cache, Sources, XboxExecutableSize, XboxExecutableSha256, &error);
    if (result != ComponentImportResult::Imported &&
        result != ComponentImportResult::Cached)
        return;

    const auto source = MikuPan::Xbox::ReadVerifiedComponentSource(
        binary, cache, Sources, Sources[0].relative_path);
    if (!source)
        return;

    const auto textures = MikuPan::Xbox::DecodeXboxP8Textures(*source, 1);
    if (!textures || textures->size() != 1)
        return;
    const auto& texture = textures->front();
    if (texture.width != HintWidth || texture.height != HintHeight ||
        texture.rgba.size() != HintBytes ||
        MikuPanFonts::HashBytes(texture.rgba.data(), texture.rgba.size()) !=
            "02719413a969e3c58d5c8004f7fb2f0be0449eebfec1d57d9db773977c383add")
        return;

    hint_rgba = texture.rgba;
}

bool FatalCandleHintReady()
{
    return hint_rgba.size() == HintBytes;
}

std::span<const std::uint8_t> FatalCandleHintRgba()
{
    return hint_rgba;
}

MikuPan_TextureInfo* FatalCandleHintTexture()
{
    if (!FatalCandleHintReady())
        return nullptr;
    if (hint_texture.id != 0)
        return &hint_texture;

    const auto id = MikuPan_GPUCreateTextureRGBA8(
        static_cast<int>(HintWidth), static_cast<int>(HintHeight), hint_rgba.data(),
        static_cast<int>(HintWidth * 4), 0, 0);
    if (!id)
        return nullptr;
    hint_texture = {
        static_cast<int>(HintWidth), static_cast<int>(HintHeight), id, 0, 0};
    return &hint_texture;
}

void ReleaseFatalCandleHintTexture()
{
    ReleaseTexture();
    hint_rgba.clear();
}
} // namespace MikuPanXbox

#endif
