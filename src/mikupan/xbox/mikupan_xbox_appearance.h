#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "mikupan_xbox_save.h"

namespace MikuPan::Xbox
{
struct AppearanceResources
{
    std::uint8_t save_value;
    std::uint8_t native_row;
    std::uint16_t texture_resource_id;
    std::uint16_t model_resource_id;
    std::uint16_t accessory_resource_id;
    std::uint16_t animation_resource_id;
    std::string_view texture_source;
    std::string_view model_source;
    std::string_view accessory_source;
    std::string_view animation_source;
};

// Miku's native Xbox rows were cross-referenced against the loader table and
// selector. Save value zero remains the separate PS2 costume selection.
inline constexpr std::array XboxAppearances{
    AppearanceResources{
        1, 0, 1214, 1215, 1212, 1300,
        "Media/3ddata/man/mdl/m000_miku.xpr",
        "Media/3ddata/man/mdl/m000_miku.mpx",
        "Media/3ddata/man/mdl/m000_miku.acs",
        "Media/3ddata/man/anm/m000_miku.anm"},
    AppearanceResources{
        2, 1, 1224, 1225, 1212, 1300,
        "Media/3ddata/man/mdl/m000_miku5.xpr",
        "Media/3ddata/man/mdl/m000_miku5.mpx",
        "Media/3ddata/man/mdl/m000_miku.acs",
        "Media/3ddata/man/anm/m000_miku.anm"},
    AppearanceResources{
        3, 2, 1216, 1219, 1212, 1300,
        "Media/3ddata/man/mdl/m000_spe1.xpr",
        "Media/3ddata/man/mdl/m000_miku2.mpx",
        "Media/3ddata/man/mdl/m000_miku.acs",
        "Media/3ddata/man/anm/m000_miku.anm"},
    AppearanceResources{
        4, 3, 1217, 1219, 1212, 1300,
        "Media/3ddata/man/mdl/m000_spe2.xpr",
        "Media/3ddata/man/mdl/m000_miku2.mpx",
        "Media/3ddata/man/mdl/m000_miku.acs",
        "Media/3ddata/man/anm/m000_miku.anm"},
    AppearanceResources{
        5, 4, 1218, 1219, 1212, 1300,
        "Media/3ddata/man/mdl/m000_spe3.xpr",
        "Media/3ddata/man/mdl/m000_miku2.mpx",
        "Media/3ddata/man/mdl/m000_miku.acs",
        "Media/3ddata/man/anm/m000_miku.anm"},
    AppearanceResources{
        6, 5, 1220, 1223, 1213, 1300,
        "Media/3ddata/man/mdl/m000_miku4.xpr",
        "Media/3ddata/man/mdl/m000_miku4.mpx",
        "Media/3ddata/man/mdl/m000_miku2.acs",
        "Media/3ddata/man/anm/m000_miku.anm"},
    AppearanceResources{
        7, 6, 1221, 1223, 1213, 1300,
        "Media/3ddata/man/mdl/m000_spe5.xpr",
        "Media/3ddata/man/mdl/m000_miku4.mpx",
        "Media/3ddata/man/mdl/m000_miku2.acs",
        "Media/3ddata/man/anm/m000_miku.anm"},
    AppearanceResources{
        8, 7, 1222, 1223, 1213, 1300,
        "Media/3ddata/man/mdl/m000_spe6.xpr",
        "Media/3ddata/man/mdl/m000_miku4.mpx",
        "Media/3ddata/man/mdl/m000_miku2.acs",
        "Media/3ddata/man/anm/m000_miku.anm"},
    AppearanceResources{
        9, 8, 1226, 1227, 1212, 1300,
        "Media/3ddata/man/mdl/m000_mikuj.xpr",
        "Media/3ddata/man/mdl/m000_mikuj.mpx",
        "Media/3ddata/man/mdl/m000_miku.acs",
        "Media/3ddata/man/anm/m000_miku.anm"},
};

constexpr const AppearanceResources* FindXboxAppearance(std::uint8_t save_value)
{
    if (save_value == 0 || save_value > XboxAppearances.size())
        return nullptr;
    return &XboxAppearances[save_value - 1];
}

// The JP Xbox story menu (XBE 0x21ac0) and Battle menu (0x21b20) both store an
// inclusive native row cap in [0x1c89a1]: 2 by default, 4 after the Nightmare
// clear bit 0x01, 6 after the FATAL clear bit 0x08, and 8 only when the
// qualifying FATAL bit 0x10 is present. The menu selection value is used
// directly as the row index into the native loadout table at 0x1aa628.
inline constexpr std::uint8_t BaseNativeCostumeCap = 2;
inline constexpr std::uint8_t NightmareNativeCostumeCap = 4;
inline constexpr std::uint8_t FatalNativeCostumeCap = 6;
inline constexpr std::uint8_t FatalBestNativeCostumeCap = 8;

inline std::uint8_t NativeCostumeCap()
{
    if (MikuPanXbox::GalleryUnlocked())
    {
        return MikuPanXbox::FatalBestRankUnlocked()
            ? FatalBestNativeCostumeCap
            : FatalNativeCostumeCap;
    }
    if (MikuPanXbox::SavedNightmareClear())
        return NightmareNativeCostumeCap;
    return BaseNativeCostumeCap;
}

// This is the JP row cap only. The port's separate entry rule (Xbox rows are
// offered after the first FATAL clear) is applied by the caller. A saved value
// maps to native row save_value - 1; values above the cap are not offered by
// the menu, but an already saved value is preserved by the caller when the
// player does not change the selection.
inline bool IsAppearanceUnlocked(std::uint8_t save_value)
{
    const AppearanceResources* appearance = FindXboxAppearance(save_value);
    return appearance != nullptr && appearance->native_row <= NativeCostumeCap();
}
} // namespace MikuPan::Xbox
