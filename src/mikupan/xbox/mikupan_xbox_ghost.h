#pragma once

#include "mikupan_xbox_save.h"
#include "ingame/map/furn_types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>

namespace MikuPanXbox
{
inline constexpr unsigned ClassicGhostCount = 108;
inline constexpr unsigned ExtraGhostCount = 11;
inline constexpr unsigned FirstXboxHiddenGhost = 409;

// Japanese XBE list order. Negative values address the independent save slots
// in extra-ghost order, starting with the Armored Warrior at -1.
inline constexpr std::array<int, ClassicGhostCount + ExtraGhostCount> XboxGhostOrder{
      0,   1,   2,   3,   4,   5,   6,   7,   8,   9,  10,  11,
     12,  13,  14,  15,  16,  17,  18,  19,  20,  21,  22,  23,
     24,  25,  26,  27,  28,  -1,  29,  30,  31,  32,  33,  34,
     35,  36,  37,  38,  39,  40,  41,  42,  43,  44,  45,  46,
     47,  48,  49,  50,  51,  52,  53,  54,  55,  56,  57,  58,
     59,  60,  61,  62,  63,  64,  65,  66,  67,  68,  69,  70,
     71,  72,  73,  74,  75,  76,  77,  78,  79,  80,  81,  82,
     83,  84,  85,  86,  87,  88,  89,  90,  91,  92,  93,  94,
     95,  96,  97,  98,  99, 100,  -2,  -3,  -4,  -5,  -6,  -7,
     -8,  -9, -10, -11, 101, 102, 103, 104, 105, 106, 107,
};

inline unsigned ExtraHiddenGhostIndex(unsigned subject)
{
    return subject >= FirstXboxHiddenGhost && subject < FirstXboxHiddenGhost + ExtraGhostCount - 1
        ? subject - FirstXboxHiddenGhost + 1 : ExtraGhostCount;
}

inline std::size_t ExtraGhostStateOffset(unsigned extra)
{
    return SaveFields::ExtraGhosts + extra * 2;
}

bool UsesXboxGhostList();
void RecordArmoredGhostPhotographed();
const char* XboxGhostSubjectName(unsigned kind, unsigned subject, unsigned chapter);

struct HiddenGhostPlacement
{
    std::uint8_t chapter;
    std::uint8_t room;
    std::uint8_t required_clear_count;
    FURN_DATA_POP placement;
    FURN_DAT descriptor;
    sceVu0FVECTOR photo_center;
};

#ifdef _WIN32
void PrepareGhostSources(const std::filesystem::path& binary);
bool GhostSourcesReady();
std::span<HiddenGhostPlacement> HiddenGhostPlacements();
std::span<const int> SandoRoomExtension();
std::span<const std::uint8_t> HiddenGhostCaptureRgba(unsigned marker);
std::span<const std::uint8_t> GhostListThumbnailRgba(unsigned extra);
std::uint8_t* HiddenGhostAction(unsigned chapter, unsigned action);
#else
inline bool GhostSourcesReady() { return false; }
inline std::span<HiddenGhostPlacement> HiddenGhostPlacements() { return {}; }
inline std::span<const int> SandoRoomExtension() { return {}; }
inline std::span<const std::uint8_t> HiddenGhostCaptureRgba(unsigned) { return {}; }
inline std::span<const std::uint8_t> GhostListThumbnailRgba(unsigned) { return {}; }
inline std::uint8_t* HiddenGhostAction(unsigned, unsigned) { return nullptr; }
#endif
} // namespace MikuPanXbox
