#include "typedefs.h"
#include "mikupan/mikupan_i18n.h"
#include "mikupan_ui_cheats.h"

#define CIMGUI_DEFINE_ENUMS_AND_STRUCTS
#include "cimgui.h"
#include "enums.h"
#include "ingame/camera/camera.h"
#include "ingame/menu/item.h"
#include "main/glob.h"
#include "mikupan/mikupan_config.h"
#include "mikupan/mikupan_screenshot.h"
#include "mikupan/mikupan_utils.h"
#include "outgame/mode_slct.h"
#include "outgame/title.h"

static bool cheat_photo_mode = false;
static int cheat_photo_mode_previous_cam_mode = 0;
static int cheat_photo_mode_previous_debug_mode = 0;
static bool cheat_tofu_mode = false;
static float cheat_tofu_color[3] = {0.86f, 0.81f, 0.63f};
static int pending_clear_count = -1;
static int pending_costume = -1;
static unsigned cheat_xbox_appearance;
static bool cheat_xbox_modes_unlocked;
static bool costume_unlock_save_failed = false;

void MikuPan_CheatSetInventoryItem(int item_no, int value)
{
    if (item_no < 0 || item_no >= 200)
    {
        return;
    }

    poss_item[item_no] =
        (u_char) MikuPan_ClampInt(value, 0, item_no == 9 ? 1 : 99);

    if (item_no == 9)
    {
        // The story's photo lock is separate from camera ownership.
        if (poss_item[item_no] != 0)
            plyr_wrk.sta &= ~0x2u;
        else
            plyr_wrk.sta |= 0x2u;
    }
    else if (item_no >= 1 && item_no <= 4 && poss_item[item_no] != 0)
    {
        FilmPossessionExp();
    }
}

const char* MikuPan_CheatInventoryItemName(int item_no)
{
    switch (item_no)
    {
    case 1:
        return "Type-14 Film";
    case 2:
        return "Type-37 Film";
    case 3:
        return "Type-74 Film";
    case 4:
        return "Type-90 Film";
    case 5:
        return "Spirit Stone";
    case 6:
        return "Manyogan";
    case 7:
        return "Sacred Water";
    case 8:
        return "Stone Mirror";
    case 9:
        return "Camera";
    default:
        return NULL;
    }
}

void MikuPan_UiInventoryItemSlider(int item_no)
{
    char label[64];
    int value;
    const char* name = MikuPan_CheatInventoryItemName(item_no);

    if (name != NULL)
    {
        snprintf(label, sizeof(label), "%s##cheat_item_%02d", name, item_no);
    }
    else
    {
        snprintf(label, sizeof(label), "Item %02d##cheat_item_%02d", item_no,
                 item_no);
    }

    value = poss_item[item_no];
    if (igSliderInt(label, &value, 0, item_no == 9 ? 1 : 99, "%d", 0))
    {
        MikuPan_CheatSetInventoryItem(item_no, value);
    }
}

void MikuPan_CheatSetAllMenuItems(int value)
{
    const int count = (int) (sizeof(item_sort) / sizeof(item_sort[0]));

    for (int i = 0; i < count; i++)
    {
        MikuPan_CheatSetInventoryItem(item_sort[i], value);
    }
}

void MikuPan_CheatSetPhotoMode(int enabled)
{
    if (enabled)
    {
        if (!cheat_photo_mode)
        {
            cheat_photo_mode_previous_cam_mode = dbg_wrk.cam_mode;
            cheat_photo_mode_previous_debug_mode = dbg_wrk.mode_on;
            dbg_wrk.mode_on = 0;
        }

        cheat_photo_mode = true;
        camera_photo_mode_enabled = 1;
        dbg_wrk.cam_mode = 1;
        return;
    }

    if (cheat_photo_mode)
    {
        if (dbg_wrk.cam_mode == 1)
            dbg_wrk.cam_mode = cheat_photo_mode_previous_cam_mode;
        if (dbg_wrk.mode_on == 0)
            dbg_wrk.mode_on = cheat_photo_mode_previous_debug_mode;
    }

    cheat_photo_mode = false;
    camera_photo_mode_enabled = 0;
}

void MikuPan_CheatSyncPhotoMode(void)
{
    if (!cheat_photo_mode)
    {
        camera_photo_mode_enabled = 0;
        return;
    }

    if (dbg_wrk.cam_mode != 1 || dbg_wrk.mode_on != 0)
    {
        MikuPan_CheatSetPhotoMode(0);
        return;
    }

    camera_photo_mode_enabled = 1;
}

void MikuPan_CheatMaxCoreInventory(void)
{
    MikuPan_CheatSetInventoryItem(1, 99);
    MikuPan_CheatSetInventoryItem(2, 99);
    MikuPan_CheatSetInventoryItem(3, 99);
    MikuPan_CheatSetInventoryItem(4, 99);
    MikuPan_CheatSetInventoryItem(5, 99);
    MikuPan_CheatSetInventoryItem(6, 99);
    MikuPan_CheatSetInventoryItem(7, 99);
    MikuPan_CheatSetInventoryItem(8, 99);
    MikuPan_CheatSetInventoryItem(9, 1);

    if (plyr_wrk.film_no < 1 || plyr_wrk.film_no > 4)
    {
        plyr_wrk.film_no = 1;
    }
}

static void MikuPan_CheatSetCostumeUnlock(bool enabled)
{
    mikupan_configuration.cheat_unlock_all_costumes = enabled;
    if (!enabled)
        MikuPan_CheatSetXboxAppearance(0);
    costume_unlock_save_failed = MikuPan_SaveConfiguration(nullptr) == 0;
}

void MikuPan_CheatUnlockAllCostumes(void)
{
    MikuPan_CheatSetCostumeUnlock(true);
}

int MikuPan_CheatCostumeLimit(void)
{
    if (mikupan_configuration.cheat_unlock_all_costumes)
        return 3;
    if (cribo.clear_info & 1)
        return ingame_wrk.clear_count >= 3 ? 3 : 2;
    return 1;
}

static bool MikuPan_CheatHasActiveRun(void)
{
    return sys_wrk.game_mode == GAME_MODE_INGAME
        || (sys_wrk.game_mode == GAME_MODE_OUTGAME
            && (outgame_wrk.mode == OUTGAME_MODE_MODESEL
                || outgame_wrk.mode == OUTGAME_MODE_BATTLE));
}

void MikuPan_CheatSetClearCount(int clear_count)
{
    clear_count = MikuPan_ClampInt(clear_count, 0, 108);
    if (MikuPan_CheatHasActiveRun())
        ingame_wrk.clear_count = static_cast<u_char>(clear_count);
    else
        pending_clear_count = clear_count;
}

bool MikuPan_CheatAllowsXboxCostumes(void)
{
    return mikupan_configuration.cheat_unlock_all_costumes != 0;
}

bool MikuPan_CheatXboxModesUnlocked(void)
{
    return cheat_xbox_modes_unlocked;
}

unsigned MikuPan_CheatXboxAppearance(void)
{
    return MikuPan_CheatAllowsXboxCostumes() ? cheat_xbox_appearance : 0;
}

void MikuPan_CheatSetXboxAppearance(unsigned appearance)
{
    cheat_xbox_appearance = appearance;
}

void MikuPan_CheatSetCostume(int costume)
{
    if (!ModeSlctIsCostumeSelectable(costume))
        return;
    if (MikuPan_CheatHasActiveRun())
        ModeSlctSetCostume(costume);
    else
        pending_costume = costume;
}

void MikuPan_CheatApplyPendingRunEdits(void)
{
    MikuPan_CheatSetXboxAppearance(0);
    if (pending_clear_count >= 0)
    {
        ingame_wrk.clear_count = static_cast<u_char>(pending_clear_count);
        pending_clear_count = -1;
    }
    if (pending_costume >= 0)
    {
        ModeSlctSetCostume(pending_costume);
        pending_costume = -1;
    }
}

void MikuPan_CheatUnlockCameraMenu(void)
{
    MikuPan_CheatSetInventoryItem(9, 1);
    cribo.clear_info |= 0x4;
}

void MikuPan_CheatUnlockCameraAbilities(void)
{
    for (int i = 0; i < 5; i++)
    {
        cam_custom_wrk.func_sub[i] = 2;
        cam_custom_wrk.func_spe[i] = 2;
    }

    if (cam_custom_wrk.set_sub < 5)
    {
        cam_custom_wrk.func_sub[cam_custom_wrk.set_sub] = 3;
    }
    else
    {
        cam_custom_wrk.set_sub = 0xff;
    }

    if (cam_custom_wrk.set_spe < 5)
    {
        cam_custom_wrk.func_spe[cam_custom_wrk.set_spe] = 3;
    }
    else
    {
        cam_custom_wrk.set_spe = 0xff;
    }
}

void MikuPan_CheatMaxCameraUpgrades(void)
{
    cam_custom_wrk.charge_range = 3;
    cam_custom_wrk.charge_speed = 3;
    cam_custom_wrk.charge_max = 3;
    cam_custom_wrk.point = 9999999;
}

void MikuPan_CheatUnlockAll(void)
{
    cheat_xbox_modes_unlocked = true;
    MikuPan_CheatUnlockAllCostumes();
    MikuPan_CheatUnlockCameraMenu();
    MikuPan_CheatUnlockCameraAbilities();
    MikuPan_CheatMaxCameraUpgrades();
}

void MikuPan_UiInventoryCheatsMenu(void)
{
    static int all_menu_item_value = 1;
    int selected_film = plyr_wrk.film_no;

    if (igMenuItem_Bool(MikuPan_Translate("Max Core Inventory"), NULL, false, true))
    {
        MikuPan_CheatMaxCoreInventory();
    }

    igSeparatorText(MikuPan_Translate("Film"));
    if (igSliderInt(MikuPan_Translate("Equipped Film"), &selected_film, 1, 4, "Type index %d", 0))
    {
        plyr_wrk.film_no = (u_char) selected_film;
    }

    MikuPan_UiInventoryItemSlider(1);
    MikuPan_UiInventoryItemSlider(2);
    MikuPan_UiInventoryItemSlider(3);
    MikuPan_UiInventoryItemSlider(4);

    igSeparatorText(MikuPan_Translate("Supplies"));
    MikuPan_UiInventoryItemSlider(5);
    MikuPan_UiInventoryItemSlider(6);
    MikuPan_UiInventoryItemSlider(7);
    MikuPan_UiInventoryItemSlider(8);
    MikuPan_UiInventoryItemSlider(9);

    if (igBeginMenu(MikuPan_Translate("All Menu Items"), 1))
    {
        const int count = (int) (sizeof(item_sort) / sizeof(item_sort[0]));

        igSliderInt(MikuPan_Translate("Value"), &all_menu_item_value, 0, 99, "%d", 0);
        if (igButton(MikuPan_Translate("Apply to Listed Items"), ImVec2{0.0f, 0.0f}))
        {
            MikuPan_CheatSetAllMenuItems(all_menu_item_value);
        }

        igSeparator();

        for (int i = 0; i < count; i++)
        {
            MikuPan_UiInventoryItemSlider(item_sort[i]);
        }

        igEndMenu();
    }
}

static const char* CheatCostumeLabel(int number, char (&label)[64])
{
    if (number == 0)
        return MikuPan_Translate("Normal");
    snprintf(label, sizeof(label), MikuPan_Translate("Special Costume %d"), number);
    return label;
}

void MikuPan_UiUnlockCheatsMenu(void)
{
    bool camera_menu_flag = (cribo.clear_info & 0x4) != 0;
    int clear_count = pending_clear_count >= 0
        ? pending_clear_count : ingame_wrk.clear_count;
    int points = (int) cam_custom_wrk.point;

    if (igMenuItem_Bool(MikuPan_Translate("All Unlocks"), NULL, false, true))
    {
        MikuPan_CheatUnlockAll();
    }

    if (igMenuItem_Bool(MikuPan_Translate("Open New Game Plus Menu"), NULL, false,
                       TitleCanOpenNewGamePlus()))
    {
        TitleRequestNewGamePlus();
    }

    if (igMenuItem_Bool(MikuPan_Translate("Unlock All Costumes"), NULL, false, true))
    {
        MikuPan_CheatUnlockAllCostumes();
    }

    bool costume_flag = mikupan_configuration.cheat_unlock_all_costumes != 0;
    if (igCheckbox(MikuPan_Translate("Costume Unlock Flag"), &costume_flag))
    {
        MikuPan_CheatSetCostumeUnlock(costume_flag);
    }
    if (costume_unlock_save_failed)
        igTextDisabled("%s", MikuPan_Translate("Costume unlock could not be saved to configuration."));

    if (igSliderInt(MikuPan_Translate("Clear Count"), &clear_count, 0, 108, "%d",
                    ImGuiSliderFlags_AlwaysClamp))
    {
        MikuPan_CheatSetClearCount(clear_count);
    }
    if (pending_clear_count >= 0)
        igTextDisabled("%s", MikuPan_Translate("Clear count applies on the next new game or load."));

    const int costume = pending_costume >= 0 ? pending_costume : ModeSlctGetCostume();
    char label[64];
    if (igBeginCombo(MikuPan_Translate("Selected Costume"), CheatCostumeLabel(costume, label), 0))
    {
        for (int number = 0; number <= ModeSlctLastCostumeNumber; ++number)
        {
            if (ModeSlctIsCostumeSelectable(number)
                && igSelectable_Bool(CheatCostumeLabel(number, label), number == costume, 0,
                                     ImVec2{0, 0}))
            {
                MikuPan_CheatSetCostume(number);
            }
        }
        igEndCombo();
    }
    igTextDisabled("%s", MikuPan_Translate("Costume applies when Miku's model next loads."));

    igSeparatorText(MikuPan_Translate("Camera"));

    if (igMenuItem_Bool(MikuPan_Translate("Unlock Camera Menu"), NULL, false, true))
    {
        MikuPan_CheatUnlockCameraMenu();
        camera_menu_flag = true;
    }

    if (igCheckbox(MikuPan_Translate("Camera Menu Unlock Flag"), &camera_menu_flag))
    {
        if (camera_menu_flag)
        {
            MikuPan_CheatUnlockCameraMenu();
        }
        else
        {
            cribo.clear_info &= (u_char) ~0x4;
        }
    }

    if (igMenuItem_Bool(MikuPan_Translate("Unlock Camera Abilities"), NULL, false, true))
    {
        MikuPan_CheatUnlockCameraAbilities();
    }

    if (igMenuItem_Bool(MikuPan_Translate("Max Camera Upgrades"), NULL, false, true))
    {
        MikuPan_CheatMaxCameraUpgrades();
        points = (int) cam_custom_wrk.point;
    }

    if (igInputInt(MikuPan_Translate("Camera Points"), &points, 1000, 10000, 0))
    {
        cam_custom_wrk.point = (u_long) MikuPan_ClampInt(points, 0, 9999999);
    }
}

void MikuPan_UiCheatsRender(void)
{
    if (igBeginMenu(MikuPan_Translate("Cheats"), 1))
    {
        if (igMenuItem_Bool(MikuPan_Translate("Take Screenshot"), "F12", false, true))
        {
            MikuPan_ScreenshotRequest();
        }

        {
            bool photo_mode = cheat_photo_mode;
            if (igCheckbox(MikuPan_Translate("Photo Mode"), &photo_mode))
            {
                MikuPan_CheatSetPhotoMode(photo_mode);
            }
        }

        igSeparator();

        if (igBeginMenu(MikuPan_Translate("Inventory"), 1))
        {
            MikuPan_UiInventoryCheatsMenu();
            igEndMenu();
        }

        if (igBeginMenu(MikuPan_Translate("Unlocks"), 1))
        {
            MikuPan_UiUnlockCheatsMenu();
            igEndMenu();
        }

        igSeparator();

        igCheckbox(MikuPan_Translate("Tofu Mode"), &cheat_tofu_mode);
        igColorEdit3("Tofu Color", cheat_tofu_color, 0);

        igEndMenu();
    }
}

int MikuPan_IsTofuModeEnabled(void)
{
    return cheat_tofu_mode;
}

const float* MikuPan_GetTofuColor(void)
{
    return cheat_tofu_color;
}
