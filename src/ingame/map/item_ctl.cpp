#include "common.h"
#include "typedefs.h"
#include "enums.h"
#include "item_ctl.h"

#include "graphics/graph2d/effect.h"
#include "ingame/event/ev_main.h"
#include "ingame/ig_glob.h"
#include "ingame/map/find_ctl.h"
#include "ingame/map/item_ctl.h"
#include "ingame/menu/item.h"
#include "ingame/menu/item_get.h"
#include "ingame/plyr/unit_ctl.h"
#include "main/glob.h"
#include "mikupan/io/mikupan_file_c.h"
#include "mikupan/rendering/mikupan_font_textures.h"
#include "mikupan/xbox/mikupan_xbox_documents.h"
#include "mikupan/xbox/mikupan_xbox_items.h"
#include "mikupan/xbox/mikupan_xbox_save.h"

#include <algorithm>
#include <array>

#ifdef _WIN32
#include "mikupan/xbox/mikupan_xbox_component_import.h"
#include <SDL3/SDL.h>
#include <bit>
#endif

#include "data/map_item_dat.h"// MAP_ITEM_DAT map_item_dat[162];
u_char map_item_ap_type[][2] = {
    {1, 0},
    {2, 0},
    {2, 3}
};
#include "data/map_file_dat0.h"// MAP_FILE_DAT map_file_dat0[50];
#include "data/map_file_dat1.h"// MAP_FILE_DAT map_file_dat1[50];
#include "data/map_file_dat2.h"// MAP_FILE_DAT map_file_dat2[50];
#include "data/map_file_dat3.h"// MAP_FILE_DAT map_file_dat3[50];
MAP_FILE_DAT* map_file_dat[4] = {
    map_file_dat0,
    map_file_dat1,
    map_file_dat2,
    map_file_dat3,
};

namespace
{
struct FatalDocument
{
    int slot;
    MAP_FILE_DAT descriptor;
};

// Japanese Xbox document descriptors. The priest's source chapter remains 3.
constexpr std::array kFatalDocuments{
    FatalDocument{6, {0, 16, 5525, -400, 350, {255, 39}, 36, 4, 1}},
    FatalDocument{18, {0, 20, 11700, 875, 4400, {255, 43}, 36, 3, 1}},
    FatalDocument{28, {0, 16, 2425, -500, 6150, {255, 39}, 36, 4, 1}},
};

const FatalDocument* FindFatalDocument(int category, int slot)
{
    if (category == 0)
    {
        for (const auto& document : kFatalDocuments)
        {
            if (document.slot == slot)
                return &document;
        }
    }
    return nullptr;
}

bool ActivateDocument(int slot)
{
    auto& state = poss_file[0][slot];
    if (state != 0)
        return false;
    state = 1;
    return true;
}
} // namespace

bool MikuPan::Xbox::FatalDocumentsActive()
{
    return ingame_wrk.game == 0 && ingame_wrk.difficult == 2 &&
        MikuPanXbox::SavedFatalProfile() && MikuPan_IsJapaneseGameData();
}

bool MikuPan::Xbox::IsFatalDocument(int category, int slot)
{
    return FindFatalDocument(category, slot) != nullptr;
}

void MikuPan::Xbox::ActivateNightFourDocuments()
{
    if (!FatalDocumentsActive() || ingame_wrk.msn_no != 4 || !XboxDocumentTextAvailable())
        return;

    const bool diary_activated = ActivateDocument(6);
    const bool research_activated = ActivateDocument(18);
    if (diary_activated || research_activated)
        ItemDispDataRenew();
}

void MikuPan::Xbox::ActivatePostWarriorDocument()
{
    if (FatalDocumentsActive() && ingame_wrk.msn_no == 4 && XboxDocumentTextAvailable() && ActivateDocument(28))
        ItemDispDataRenew();
}

const MAP_FILE_DAT& GetMapFileData(int category, int slot)
{
    if (const auto* document = FindFatalDocument(category, slot);
        document && MikuPan::Xbox::FatalDocumentsActive())
        return document->descriptor;
    return map_file_dat[category][slot];
}

u_short item_ap[300][2] = {0};

#define PI 3.1415927f

namespace
{
constexpr unsigned ClassicPortItemCount = std::size(map_item_dat);
constexpr unsigned JapanesePs2ItemCount = 159;
constexpr unsigned XboxItemCount = 166;
constexpr std::array<unsigned, MikuPanXbox::ExtraMapItemCount> XboxExtraRows{
    19, 20, 21, 162, 163, 164, 165,
};
static_assert(ClassicPortItemCount == 162);
static_assert(MikuPanXbox::MapItemPlacementsSaveOffset > MikuPanXbox::SaveFields::ArmoredPhase);
static_assert(MikuPanXbox::MapItemPlacementsSaveOffset + XboxExtraRows.size()
              <= MikuPanXbox::SaveFields::ClearCount);

std::array<MAP_ITEM_DAT, XboxExtraRows.size()> xbox_items{};
bool xbox_items_ready = false;

bool XboxItemPlacementsActive()
{
    return xbox_items_ready && MikuPan_IsJapaneseGameData() && ingame_wrk.game == 0
        && ingame_wrk.difficult == 2 && MikuPanXbox::SavedFatalProfile();
}

int XboxExtraRow(unsigned index)
{
    const auto match = std::find(XboxExtraRows.begin(), XboxExtraRows.end(), index);
    return match == XboxExtraRows.end() ? -1 : static_cast<int>(match - XboxExtraRows.begin());
}

const MAP_ITEM_DAT* MapItemPlacement(unsigned index)
{
    if (MikuPan_IsJapaneseGameData())
    {
        const int extra = XboxExtraRow(index);
        if (extra >= 0)
        {
            const auto& item = xbox_items[extra];
            return XboxItemPlacementsActive() && (item.msn_no & 0x7f) == ingame_wrk.msn_no
                ? &item : nullptr;
        }
    }
    return index < ClassicPortItemCount ? &map_item_dat[index] : nullptr;
}

bool IsExtraMapItemPresent(unsigned extra)
{
    // All-zero v1–v4 saves carry each placement's native chapter default.
    const bool default_present = (xbox_items[extra].stts & 1) == 0;
    return default_present != bool(MikuPanXbox::save_extension[
        MikuPanXbox::MapItemPlacementsSaveOffset + extra]);
}

void SetExtraMapItemPresent(unsigned extra, bool present)
{
    const bool default_present = (xbox_items[extra].stts & 1) == 0;
    MikuPanXbox::PrepareSaveExtension();
    MikuPanXbox::save_extension[MikuPanXbox::MapItemPlacementsSaveOffset + extra]
        = present != default_present;
}

void ResetXboxMapItems()
{
    if (XboxItemPlacementsActive())
        std::fill_n(MikuPanXbox::save_extension.begin() + MikuPanXbox::MapItemPlacementsSaveOffset,
                    XboxExtraRows.size(), 0);
}

bool IsMapItemPresent(unsigned index)
{
    const auto* item = MapItemPlacement(index);
    if (!item)
        return false;
    const int extra = MikuPan_IsJapaneseGameData() ? XboxExtraRow(index) : -1;
    if (extra >= 0)
        return IsExtraMapItemPresent(extra);
    return item_ap[index][0] == 0 && item_ap[index][1] == 0;
}

void MarkMapItemCollected(unsigned index)
{
    const int extra = MikuPan_IsJapaneseGameData() ? XboxExtraRow(index) : -1;
    if (extra >= 0)
        SetExtraMapItemPresent(extra, false);
    else
        item_ap[index][0] = item_ap[index][1] = 1;
}
} // namespace

#ifdef _WIN32
void MikuPanXbox::PrepareXboxMapItems(const std::filesystem::path& binary)
{
    using namespace MikuPan::Xbox;
    static constexpr std::array<ComponentSourceFile, 1> files{{
        {"default.xbe", 1851392,
         "54cff7979d5b77a86c68ba09f9efd90335b465e38d39865a2a3a941b2c405def"},
    }};
    constexpr std::size_t table_offset = 0x17cde8;
    constexpr std::size_t record_size = 14;
    xbox_items_ready = false;

    const auto cache = binary / ".mikupan-xbox";
    auto xbe = ReadVerifiedComponentSource(binary, cache / "ghost-source-v1", files, "default.xbe");
    if (!xbe)
    {
        const auto item_cache = cache / "map-items-source-v1";
        std::string error;
        const auto result = PrepareVerifiedComponentFiles(
            binary, item_cache, files, files.front().size, files.front().sha256, &error);
        if (result == ComponentImportResult::NoSource)
            return;
        if (result != ComponentImportResult::Imported && result != ComponentImportResult::Cached)
        {
            SDL_Log("Japanese Xbox map items are unavailable: %s", error.c_str());
            return;
        }
        xbe = ReadVerifiedComponentSource(binary, item_cache, files, "default.xbe");
    }
    if (!xbe || xbe->size() < table_offset + XboxItemCount * record_size)
        return;

    for (unsigned i = 0; i < XboxExtraRows.size(); ++i)
    {
        const auto* record = xbe->data() + table_offset + XboxExtraRows[i] * record_size;
        const auto little16 = [&](unsigned offset) {
            return std::uint16_t(record[offset] | std::uint16_t(record[offset + 1]) << 8);
        };
        xbox_items[i] = {
            record[0], record[1], record[2], record[3],
            std::bit_cast<std::int16_t>(little16(4)),
            std::bit_cast<std::int16_t>(little16(6)),
            std::bit_cast<std::int16_t>(little16(8)), {little16(10), little16(12)},
        };
    }
    xbox_items_ready = true;
}

bool MikuPanXbox::XboxMapItemsReady()
{
    return xbox_items_ready;
}
#endif

bool MikuPanXbox::ApplyMapItemEvent(unsigned index, bool present, bool xbox_origin)
{
    if (xbox_origin)
    {
        if (!XboxItemPlacementsActive() || index >= XboxItemCount)
            return false;
        if (const int extra = XboxExtraRow(index); extra >= 0)
        {
            if (!MapItemPlacement(index))
                return false;
            SetExtraMapItemPresent(extra, present);
            return true;
        }
    }
    else if (MikuPan_IsJapaneseGameData())
    {
        if (index >= JapanesePs2ItemCount)
            return false;
        if (index >= 19)
            index += 3;
    }

    if (index >= ClassicPortItemCount)
        return false;
    item_ap[index][0] = item_ap[index][1] = present ? 0 : 0xffff;
    return true;
}

const unsigned char* MikuPanXbox::XboxMapItemMessage(unsigned group, unsigned index)
{
    if (group != 4 || index != 141 || !XboxItemPlacementsActive()
        || !MikuPanFonts::UsesChineseGlyphGrid())
        return nullptr;

    // JP Xbox: 人形の間に、何か置いてあるようだ。
    // PS2 localization uses 放日式人偶的房间 for both room 10 and room 40.
    static constexpr unsigned char text[] = {
        0x83, 0x95, 0x70, 0x66, 0xdb, 0x54, 0x75, 0x7d, 0x5c,
        0x52, 0xaf, 0x79, 0x83, 0x5b, 0x6e, 0x69, 0x53, 0xff,
    };
    return text;
}

void MapItemInit()
{
    int i;

    for (i = 0; i < ClassicPortItemCount; i++)
    {
        if (ingame_wrk.game == 1)
        {
            item_ap[i][0] = 1;
            item_ap[i][1] = 1;
        }
        else if ((map_item_dat[i].stts & 0x1) == 0)
        {
            item_ap[i][0] = 0;
            item_ap[i][1] = 0;
        }
        else
        {
            item_ap[i][0] = 1;
            item_ap[i][1] = 1;
        }
    }
    ResetXboxMapItems();
}

void MissionStartMapItemInit(int msn_no)
{
    int i;
    ResetXboxMapItems();

    for (i = 0; i < ClassicPortItemCount; i++)
    {
        if ((map_item_dat[i].msn_no & 0x80) != 0)
        {
            if (msn_no == (map_item_dat[i].msn_no & 0x7f))
            {
                if ((map_item_dat[i].stts & 1) == 0)
                {
                    item_ap[i][0] = 0;
                    item_ap[i][1] = 0;
                }
                else
                {
                    item_ap[i][0] = 1;
                    item_ap[i][1] = 1;
                }
            }
            else
            {
                item_ap[i][0] = 1;
                item_ap[i][1] = 1;
            }
        }
        else if (msn_no == map_item_dat[i].msn_no)
        {
            item_ap[i][0] = 0;
            item_ap[i][1] = 0;
        }
    }

    for (i = 0; i < 50; i++)
    {
        if (map_file_dat0[i].msn_no == msn_no)
        {
            if (ingame_wrk.clear_count == 0)
            {
                poss_file[0][i] = map_file_dat0[i].stts;
            }
            else if (poss_file[0][i] < 2)
            {
                poss_file[0][i] = map_file_dat0[i].stts;
            }
        }
        else
        {
            if (poss_file[0][i] == 1)
            {
                poss_file[0][i] = 0;
            }
        }
    }

    for (i = 0; i < 50; i++)
    {
        if (map_file_dat1[i].msn_no == msn_no)
        {
            if (ingame_wrk.clear_count == 0)
            {
                poss_file[1][i] = map_file_dat1[i].stts;
            }
        }
        else
        {
            if (poss_file[1][i] == 1)
            {
                poss_file[1][i] = 0;
            }
        }
    }

    for (i = 0; i < 50; i++)
    {
        if (map_file_dat2[i].msn_no == msn_no)
        {
            if (ingame_wrk.clear_count == 0x0)
            {
                poss_file[2][i]  = map_file_dat2[i].stts;
            }
            else if (poss_file[2][i] < 2)
            {
                poss_file[2][i]  = map_file_dat2[i].stts;
            }
        }
        else
        {
            if (poss_file[2][i] == 1)
            {
                poss_file[2][i] = 0;
            }
        }
    }

    for (i = 0; i < 50; i++)
    {
        if (map_file_dat3[i].msn_no == msn_no)
        {
            if (ingame_wrk.clear_count == 0)
            {
                poss_file[3][i] = map_file_dat3[i].stts;
            }
        }
        else
        {
            if (poss_file[3][i] == 1)
            {
                poss_file[3][i] = 0;
            }
            else if (poss_file[3][i] < 2)
            {
                poss_file[3][i] = map_file_dat3[i].stts;
            }
        }
    }
}

void FileDateInit()
{
    int i;

    for (i = 0; i < 50; i++)
    {
        poss_file[0][i] = map_file_dat0[i].stts;
    }

    for (i = 0; i < 50; i++)
    {
        poss_file[1][i] = map_file_dat1[i].stts;
    }

    for (i = 0; i < 50; i++)
    {
        poss_file[2][i] = map_file_dat2[i].stts;
    }

    for (i = 0; i < 50; i++)
    {
        poss_file[3][i] = map_file_dat3[i].stts;
    }
}

int ItemGetMain()
{
    int get_item;

    get_item = 0xffff;

    if (
        ingame_wrk.mode == INGAME_MODE_NOMAL && plyr_wrk.mode == PMODE_NORMAL &&
        (ingame_wrk.stts & 0x80) == 0 && (plyr_wrk.sta & 0x8) == 0 &&
        find_wrk.mode == 0 && CROSS_PRESSED() == 1
    )
    {
        get_item = GetMapItemJudge();
    }

    if (get_item != 0xffff)
    {
        GetMapItem(get_item);

        return 1;
    }

    return 0;
}

void ItemCtrl()
{
    if (ev_wrk.get_item == 0)
    {
        ItemDispCtrl();
        FilmPossessionExp();
    }
    else
    {
        plyr_wrk.mode = PMODE_MSG_DISP;

        eff_blur_off = 1;
    }
}

void ItemDispCtrl()
{
    int i;

    for (i = 0; i < 2; i++)
    {
        if (room_wrk.disp_no[i] != room_wrk.disp_bak[i])
        {
            SetItemDispData(i);
        }
    }
}

void SetItemDispData(u_char id)
{
    int i;
    int j;
    int dsp_no;
    int item_no;

    if (id >= 2)
    {
        return;
    }

    for (i = 0; i < 16; i++)
    {
        item_dsp_wrk[id][i].item_no = 0xffff;
        item_dsp_wrk[id][i].room_id = 0xff;
    }

    if (room_wrk.disp_no[id] == 0xff)
    {
        return;
    }

    const int placement_count = XboxItemPlacementsActive() ? XboxItemCount : ClassicPortItemCount;
    for (i = 0, dsp_no = 0; i < placement_count; i++)
    {
        const auto* placement = MapItemPlacement(i);
        if (!placement || placement->room != room_wrk.disp_no[id] || !IsMapItemPresent(i))
            continue;

        auto& marker = item_dsp_wrk[id][dsp_no++];
        marker.disp = (placement->stts & 2) == 0;
        marker.item_no = i;
        marker.room_id = room_wrk.disp_no[id];
        marker.pos[0] = placement->pos_x + room_wrk.pos[id][0];
        marker.pos[1] = placement->pos_y + room_wrk.pos[id][1];
        marker.pos[2] = placement->pos_z + room_wrk.pos[id][2];
        if (dsp_no == 16)
            return;
    }

    for (i = 0; i < 4; i++)
    {
        item_no = i * 0x2000 - 0x8000;

        for (j = 0; j < 50; item_no++, j++)
        {
            if (poss_file[i][j] == 1)
            {
                if (MikuPan::Xbox::IsFatalDocument(i, j) &&
                    (!MikuPan::Xbox::FatalDocumentsActive() || !MikuPan::Xbox::XboxDocumentTextAvailable()))
                    continue;

                const auto& file = GetMapFileData(i, j);
                if (file.room == room_wrk.disp_no[id])
                {
                    item_dsp_wrk[id][dsp_no].disp = file.map_dsp;

                    item_dsp_wrk[id][dsp_no].item_no = item_no;
                    item_dsp_wrk[id][dsp_no].room_id = room_wrk.disp_no[id];

                    item_dsp_wrk[id][dsp_no].pos[0] = file.pos_x + room_wrk.pos[id][0];
                    item_dsp_wrk[id][dsp_no].pos[1] = file.pos_y + room_wrk.pos[id][1];
                    item_dsp_wrk[id][dsp_no].pos[2] = file.pos_z + room_wrk.pos[id][2];

                    dsp_no++;

                    if (dsp_no > 15)
                    {
                        return;
                    }
                }
            }
        }
    }
}

void ItemDispDataRenew()
{
    int i;

    for (i = 0; i < 2; i++)
    {
        SetItemDispData(i);
    }
}

int GetMapItemJudge()
{
    int i;
    int j;

    for (i = 0; i < 2; i++)
    {
        if (room_wrk.disp_no[i] != 0xff)
        {
            for (j = 0; j < 16; j++) {
                const auto index = item_dsp_wrk[i][j].item_no;
                if (index == 0xffff ||
                    item_dsp_wrk[i][j].room_id != room_wrk.disp_no[i])
                {
                    continue;
                }
                if (index < 0x8000)
                {
                    const auto* placement = MapItemPlacement(index);
                    if (!placement || (placement->stts & 0x80) || !IsMapItemPresent(index))
                        continue;
                }

                if (
                    item_dsp_wrk[i][j].pos[1] < (int)(plyr_wrk.move_box.pos[1] + 500.0f) &&
                    item_dsp_wrk[i][j].pos[1] > (int)(plyr_wrk.move_box.pos[1] - 1000.0f)
                )
                {
                    if (OutSightChk(item_dsp_wrk[i][j].pos, plyr_wrk.move_box.pos, plyr_wrk.move_box.rot[1], PI / 2, 300.0f) == 0)
                    {
                        return item_dsp_wrk[i][j].item_no;
                    }

                    if (OutSightChk(item_dsp_wrk[i][j].pos, plyr_wrk.move_box.pos, plyr_wrk.move_box.rot[1], PI, 100.0f) == 0)
                    {
                        return item_dsp_wrk[i][j].item_no;
                    }
                }
            }
        }
    }

    return 0xffff;
}

void GetMapItem(u_short get_no)
{
    int tmp;
    u_char i;
    u_char j;

    const auto* placement = (get_no & 0x8000) != 0 ? nullptr : MapItemPlacement(get_no);
    if ((get_no & 0x8000) == 0 && (!placement || !IsMapItemPresent(get_no)))
        return;

    plyr_wrk.mode = PMODE_MSG_DISP;

    eff_blur_off = 1;

    ingame_wrk.mode = INGAME_MODE_GET_ITEM;

    if (get_no & 0x8000)
    {
        tmp = get_no - ((get_no - 0x8000 < 0) ? 0x6001 : 0x8000);

        i = (tmp >> 13) & 0xff;
        j = get_no & 0xff;

        const auto& file = GetMapFileData(i, j);
        ItemGet(i, get_no, file.get_msg[0], file.get_msg[1]);

        poss_file[i][j] = 2;
    }
    else
    {
        const auto item = placement->item_no;
        const auto message = get_no == 163 && !MikuPanFonts::UsesChineseGlyphGrid()
            ? 32 : placement->get_msg[0];
        ItemGet(4, item, message, placement->get_msg[1]);

        if (item == 8)
        {
            if (poss_item[item] == 0)
            {
                poss_item[item] = 1;

                MarkMapItemCollected(get_no);
            }
        }
        else
        {
            if (poss_item[item] != 0x63)
            {
                if (item < 5)
                {
                    poss_item[item] += 12;

                    if (poss_item[item] > 99)
                    {
                        poss_item[item] = 99;
                    }
                }
                else
                {
                    poss_item[item]++;
                }

                MarkMapItemCollected(get_no);
            }
        }
    }

    ItemDispDataRenew();
}

void ItemAppearCtrl()
{
    return;
}

int ItemGetContinueJudge()
{
    int get_item;

    get_item = GetMapItemJudge();

    if (get_item != 0xFFFF)
    {
        GetMapItem(get_item);

        return 1;
    }

    return 0;
}
