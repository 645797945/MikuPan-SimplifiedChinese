#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace MikuPan::Xbox {

inline constexpr int GalleryPictureCount = 20;

struct XboxP8Texture
{
    std::size_t width;
    std::size_t height;
    std::vector<std::uint8_t> rgba;
};

std::optional<std::vector<XboxP8Texture>> DecodeXboxP8Textures(
    std::span<const std::uint8_t> source, std::size_t expected_texture_count);

// Native Xbox Just Kill label crop from the Japanese finder sheet.
inline constexpr int JustKillSpriteWidth = 179;
inline constexpr int JustKillSpriteHeight = 15;

std::optional<std::vector<std::uint8_t>> ConvertGalleryPicture(std::span<const std::uint8_t> source);

struct GalleryMenuImages
{
    std::vector<std::uint8_t> frame;
    std::vector<std::vector<std::uint8_t>> thumbnails;
    std::vector<std::vector<std::uint8_t>> selected_thumbnails;
};

std::optional<GalleryMenuImages> ConvertGalleryMenu(
    std::span<const std::uint8_t> menu_source, std::span<const std::uint8_t> thumbnail_source);
std::optional<std::vector<std::uint8_t>> ConvertGalleryScroll(std::span<const std::uint8_t> source);

// Decodes texture 36 (normal) or 37 (highlight) of Media/tim/xb_finder_j.xp2
// and returns its verified native 179x15 RGBA crop. Empty if the source is
// incomplete, malformed, or does not match the prepared Japanese asset.
std::optional<std::vector<std::uint8_t>> ConvertJustKillSprite(
    std::span<const std::uint8_t> source, bool highlight);

// Decodes and publishes both Just Kill rows. All-or-nothing: on any failure both
// rows are cleared so the HUD never mixes verified and missing data.
bool SetJustKillSpriteSource(std::span<const std::uint8_t> source);
void ClearJustKillSprites();

// Returns 179*15 RGBA bytes for the requested row, or an empty span when the
// verified Japanese source has not been imported.
std::span<const std::uint8_t> JustKillSpriteRgba(bool highlight);

} // namespace MikuPan::Xbox
