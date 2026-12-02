#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace MikuPan::Xbox
{
inline constexpr std::size_t ArmoredModelBytes = 169168;
inline constexpr int ArmoredDamageWidth = 256;
inline constexpr int ArmoredDamageHeight = 256;

#ifdef _WIN32
bool ReadArmoredModel(std::vector<std::uint8_t>& bytes, std::string& error);
bool PrepareArmoredDamageSource(const std::filesystem::path& binary);

// The view is stable until the next preparation call and retains Xbox alpha 0..128.
std::span<const std::uint8_t> ArmoredDamageRgba();
#else
inline bool ReadArmoredModel(std::vector<std::uint8_t>& bytes, std::string& error)
{
    bytes.clear();
    error = "The prepared Japanese Xbox Armored Warrior model is unavailable.";
    return false;
}
inline std::span<const std::uint8_t> ArmoredDamageRgba() { return {}; }
#endif
} // namespace MikuPan::Xbox
