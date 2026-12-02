#pragma once

#include <cstddef>
#include <filesystem>

namespace MikuPanXbox
{
inline constexpr std::size_t MapItemPlacementsSaveOffset = 50;
inline constexpr std::size_t ExtraMapItemCount = 7;

#ifdef _WIN32
void PrepareXboxMapItems(const std::filesystem::path& binary);
bool XboxMapItemsReady();
#endif

// Xbox event operands address the native 166-row list. Japanese PS2 event
// operands address its compact 159-row list; the Port ledger has 162 rows.
bool ApplyMapItemEvent(unsigned index, bool present, bool xbox_origin);

// Chapter four event 100 inserts three ITEM_SET operations after ITEM_SET(18).
// Event 105 inserts their ITEM_DEL operations after OTHR_END(102).
inline bool ApplyFatalMirrorPiecePlacements(unsigned chapter, unsigned event_id,
                                           unsigned anchor_operand, bool present)
{
    if (chapter != 4 ||
        (present ? (event_id != 100 || anchor_operand != 18)
                 : (event_id != 105 || anchor_operand != 102)))
        return false;

    bool applied = false;
    for (unsigned index = 19; index <= 21; ++index)
        applied |= ApplyMapItemEvent(index, present, true);
    return applied;
}

const unsigned char* XboxMapItemMessage(unsigned group, unsigned index);
} // namespace MikuPanXbox
