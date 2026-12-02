#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace MikuPan::Xbox::CharacterTextureBanks
{
// Native bank texture indices resolved against the verified XBTEX01 catalog.
// Zero marks indices that no converted textured mesh uses.
// costume/0
inline constexpr std::uint16_t Bank0[] = {
    82, 90, 172, 7, 0, 63, 9, 141, 41, 50, 58, 174, 160, 36,
    108, 37, 15, 76, 11, 120, 16, 61, 59, 137, 101, 74, 59, 0,
    146, 97, 118,
};
// costume/1
inline constexpr std::uint16_t Bank1[] = {
    60, 90, 172, 7, 63, 59, 119, 19, 4, 98, 57, 2, 106, 14,
    130, 25, 15, 76, 5, 152, 16, 61, 137, 101, 74, 0, 68, 38,
    158, 96,
};
// costume/2
inline constexpr std::uint16_t Bank2[] = {
    35, 168, 55, 44, 47, 13, 102, 77, 142, 21, 170, 105, 126, 113,
    23, 70, 156, 31, 0, 95, 39, 143, 27, 124, 114, 100, 8, 110,
    131, 79,
};
// costume/3
inline constexpr std::uint16_t Bank3[] = {
    35, 159, 55, 12, 92, 54, 162, 30, 109, 51, 52, 93, 46, 103,
    176, 10, 76, 144, 0, 107, 39, 143, 169, 116, 40, 65, 173, 56,
    42, 34,
};
// costume/4
inline constexpr std::uint16_t Bank4[] = {
    66, 84, 55, 71, 47, 13, 151, 49, 132, 32, 115, 128, 112, 33,
    145, 70, 76, 144, 0, 69, 39, 143, 139, 164, 114, 18, 138, 26,
    89, 72,
};
// costume/5
inline constexpr std::uint16_t Bank5[] = {
    149, 125, 28, 86, 85, 17, 62, 99, 133, 163, 73, 43, 81, 88,
    1, 7, 41, 50, 87, 174, 160, 36, 108, 37, 15, 76, 157, 104,
    16, 61, 74,
};
// costume/6
inline constexpr std::uint16_t Bank6[] = {
    6, 135, 117, 48, 175, 22, 62, 99, 133, 163, 134, 43, 81, 111,
    1, 7, 20, 50, 87, 24, 165, 36, 80, 53, 15, 76, 157, 104,
    16, 61, 74,
};
// costume/7
inline constexpr std::uint16_t Bank7[] = {
    140, 75, 3, 94, 127, 29, 62, 99, 133, 163, 134, 43, 81, 111,
    1, 7, 41, 50, 87, 174, 160, 36, 108, 37, 15, 76, 157, 104,
    16, 61, 74,
};
// costume/8
inline constexpr std::uint16_t Bank8[] = {
    35, 168, 55, 44, 47, 13, 67, 49, 132, 32, 24, 147, 36, 78,
    121, 70, 76, 144, 0, 69, 39, 143, 91, 124, 114, 167, 161, 166,
    89, 154,
};
// m000_miku.acs/part/0
inline constexpr std::uint16_t Bank9[] = {
    129, 64,
};
// m000_miku.acs/part/2
inline constexpr std::uint16_t Bank10[] = {
    45, 150,
};
// m000_miku2.acs/part/0
inline constexpr std::uint16_t Bank11[] = {
    129, 64,
};
// m000_miku2.acs/part/2
inline constexpr std::uint16_t Bank12[] = {
    122, 171, 155,
};
// m062_musya.mdl/part/0
inline constexpr std::uint16_t Bank13[] = {
    153, 83, 136,
};

inline constexpr std::array<std::span<const std::uint16_t>, 14> Banks{
    Bank0, Bank1, Bank2, Bank3, Bank4, Bank5, Bank6, Bank7, Bank8,
    Bank9, Bank10, Bank11, Bank12, Bank13,
};
} // namespace MikuPan::Xbox::CharacterTextureBanks
