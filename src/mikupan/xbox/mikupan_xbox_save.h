#ifndef MIKUPAN_XBOX_SAVE_H
#define MIKUPAN_XBOX_SAVE_H

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>

namespace MikuPanXbox
{
inline constexpr size_t SaveExtensionSize = 256;
using SaveExtension = std::array<uint8_t, SaveExtensionSize>;

namespace SaveFields
{
inline constexpr size_t Profile = 12;
inline constexpr size_t Unlocks = 13;
inline constexpr size_t ExtraGhosts = 16;
inline constexpr size_t BestScore = 44;
inline constexpr size_t ArmoredSpawned = 48;
inline constexpr size_t ArmoredPhase = 49;
inline constexpr size_t ClearCount = 80;
inline constexpr size_t XboxAppearance = 84;
inline constexpr uint8_t MaximumXboxAppearance = 9;
inline constexpr uint8_t NightmareClearUnlock = 0x01;
inline constexpr uint32_t CurrentVersion = 4;
inline constexpr uint8_t Magic[8] = {'M', 'P', 'S', 'X', 'B', 'S', '1', 0};
}

inline uint32_t ReadSaveU32(const uint8_t* p)
{
    return uint32_t(p[0]) | uint32_t(p[1]) << 8
         | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}

inline void WriteSaveU32(uint8_t* p, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        p[i] = static_cast<uint8_t>(value >> (i * 8));
}

inline SaveExtension DefaultSaveExtension()
{
    SaveExtension result{};
    std::copy(std::begin(SaveFields::Magic), std::end(SaveFields::Magic), result.begin());
    WriteSaveU32(result.data() + 8, SaveFields::CurrentVersion);
    for (unsigned i = 0; i < 11; ++i)
        result[SaveFields::ExtraGhosts + i * 2 + 1] = 1;
    return result;
}

inline SaveExtension save_extension = DefaultSaveExtension();

inline bool ValidateSaveExtension(const uint8_t* bytes, size_t size, std::string& error)
{
    if (bytes == nullptr || size != SaveExtensionSize)
    {
        error = "Invalid Xbox save extension size.";
        return false;
    }

    const uint32_t version = ReadSaveU32(bytes + 8);
    uint8_t allowed_unlocks = version == 1 ? 0x08 : 0x18;
    if (version >= 4)
        allowed_unlocks |= SaveFields::NightmareClearUnlock;
    if (std::memcmp(bytes, SaveFields::Magic, sizeof(SaveFields::Magic)) != 0
        || version < 1 || version > SaveFields::CurrentVersion
        || bytes[SaveFields::Profile] > 1
        || (bytes[SaveFields::Unlocks] & ~allowed_unlocks) != 0
        || bytes[14] > 1 || bytes[15] > 1
        || ReadSaveU32(bytes + SaveFields::BestScore) > 99999)
    {
        error = "Invalid Xbox save extension or unsupported version.";
        return false;
    }

    for (size_t i = SaveFields::ExtraGhosts; i < SaveFields::BestScore; ++i)
    {
        if (bytes[i] > 1)
        {
            error = "Invalid Xbox collection state.";
            return false;
        }
    }

    for (size_t i = SaveFields::ArmoredSpawned; i < SaveFields::ClearCount; ++i)
    {
        const uint8_t maximum =
            (version >= 2 && i == SaveFields::ArmoredPhase) ? 3 : 1;
        if (bytes[i] > maximum)
        {
            error = "Invalid Xbox event state.";
            return false;
        }
    }

    for (size_t i = SaveFields::XboxAppearance; i < size; ++i)
    {
        if (version >= 3 && i == SaveFields::XboxAppearance)
        {
            if (bytes[i] > SaveFields::MaximumXboxAppearance ||
                (bytes[i] != 0 && (bytes[SaveFields::Unlocks] & 0x08) == 0))
            {
                error = "Invalid saved Xbox appearance or missing unlock.";
                return false;
            }
            continue;
        }
        if (bytes[i] != 0)
        {
            error = "Unsupported Xbox save extension fields.";
            return false;
        }
    }

    error.clear();
    return true;
}

inline bool HasXboxSaveProgress(const uint8_t* bytes, size_t size)
{
    std::string error;
    if (!ValidateSaveExtension(bytes, size, error))
        return true;

    const auto empty = DefaultSaveExtension();
    // An empty older extension has the same fields apart from its version.
    return !std::equal(empty.begin(), empty.begin() + 8, bytes)
        || !std::equal(empty.begin() + 12, empty.end(), bytes + 12);
}

inline void ResetSaveExtension()
{
    save_extension = DefaultSaveExtension();
}

inline void PrepareSaveExtension()
{
    const uint32_t version = ReadSaveU32(save_extension.data() + 8);
    if (version >= 1 && version < SaveFields::CurrentVersion)
        WriteSaveU32(save_extension.data() + 8, SaveFields::CurrentVersion);
}

inline bool SavedFatalProfile()
{
    return save_extension[SaveFields::Profile] == 1;
}

inline void SetSavedFatalProfile(bool fatal)
{
    save_extension[SaveFields::Profile] = fatal ? 1 : 0;
}

inline bool SavedNightmareClear()
{
    return (save_extension[SaveFields::Unlocks] & SaveFields::NightmareClearUnlock) != 0;
}

inline void RecordNightmareClear()
{
    PrepareSaveExtension();
    save_extension[SaveFields::Unlocks] |= SaveFields::NightmareClearUnlock;
}

inline bool GalleryUnlocked()
{
    return (save_extension[SaveFields::Unlocks] & 0x08) != 0;
}

inline bool XboxCostumesUnlocked()
{
    return GalleryUnlocked();
}

inline uint8_t SavedXboxAppearance()
{
    return save_extension[SaveFields::XboxAppearance];
}

inline bool SetSavedXboxAppearance(uint8_t appearance)
{
    if (appearance > SaveFields::MaximumXboxAppearance ||
        (appearance != 0 && !XboxCostumesUnlocked()))
        return false;

    PrepareSaveExtension();
    save_extension[SaveFields::XboxAppearance] = appearance;
    return true;
}

inline bool FatalBestRankUnlocked()
{
    return (save_extension[SaveFields::Unlocks] & 0x10) != 0;
}

inline void RecordFatalClear(bool best_rank = false)
{
    if (!SavedFatalProfile())
        return;

    PrepareSaveExtension();
    save_extension[SaveFields::Unlocks] |= 0x08;
    if (best_rank)
        save_extension[SaveFields::Unlocks] |= 0x10;

    uint32_t count = ReadSaveU32(save_extension.data() + SaveFields::ClearCount);
    if (count != UINT32_MAX)
        WriteSaveU32(save_extension.data() + SaveFields::ClearCount, count + 1);
}
} // namespace MikuPanXbox

#endif // MIKUPAN_XBOX_SAVE_H
