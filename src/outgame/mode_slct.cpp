#include "common.h"
#include "typedefs.h"
#include "structs.h"
#include "enums.h"
#include "mode_slct.h"

#include "mikupan/mikupan_memory.h"
#include "mikupan/io/mikupan_controller.h"
#include "mikupan/io/mikupan_file_c.h"
#include "mikupan/ui/mikupan_rml_mode_select.h"
#include "mikupan/ui/mikupan_rml_options.h"
#include "mikupan/ui/mikupan_ui_cheats.h"
#include "mikupan/xbox/mikupan_xbox_import.h"
#include "mikupan/xbox/mikupan_xbox_appearance.h"
#include "mikupan/xbox/mikupan_xbox_player.h"
#include "mikupan/xbox/mikupan_xbox_save.h"

#include <algorithm>
#include <iterator>
#include <string.h>

#include "main/glob.h"
#include "main/gamemain.h"
#include "outgame/title.h"
#include "mikupan/gameplay/mikupan_title_scene.h"
#include "mc/mc_main.h"
#include "outgame/btl_mode/btl_mode.h"
#include "outgame/btl_mode/btl_dat.h"
#include "ingame/menu/ig_option.h"
#include "ingame/menu/sp_menu.h"
#include "ingame/menu/ig_camra.h"
#include "ingame/menu/ig_album.h"
#include "ingame/menu/item.h"
#include "ingame/menu/ig_file.h"
#include "ingame/menu/ig_glst.h"
#include "ingame/menu/ig_menu.h"
#include "ingame/info/inf_disp.h"
#include "outgame/sound_test.h"
#include "outgame/outgame.h"
#include "outgame/btl_mode/btl_menu.h"
#include "outgame/btl_mode/btl_mode.h"
#include "graphics/graph2d/sprt.h"
#include "graphics/graph2d/tim2.h"
#include "graphics/graph2d/effect_sub.h"
#include "graphics/motion/mdlwork.h"
#include "graphics/graph2d/message.h"
#include "graphics/graph3d/sglib.h"
#include "os/eeiop/cdvd/eecdvd.h"
#include "os/eeiop/adpcm/ea_ctrl.h"
#include "os/eeiop/adpcm/ea_dat.h"
#include "os/eeiop/adpcm/ea_cmd.h"
#include "os/eeiop/eese.h"

#include "data/msl_bg_btl.h" // SPRT_DAT msl_bg_btl[11] = {...};
#include "data/msl_bg_fsm.h" // SPRT_DAT msl_bg_fsm[11] = {...};
#include "data/msl_bg_opt.h" // SPRT_DAT msl_bg_opt[11] = {...};
#include "data/msl_bg_snd.h" // SPRT_DAT msl_bg_snd[11] = {...};
#include "data/msl_bg_sty.h" // SPRT_DAT msl_bg_sty[11] = {...};
#include "data/msel_sprt.h"  // SPRT_DAT msel_sprt[148] = {...};

static u_char sm_csr_info[2] = {0, 0};
int cmn_tex_load = 0;
int title_bgm_no = -1;
static DSP_M_SLCT_WRK dsp_ms;
static int ms_load_id;
static bool mode_slct_cheat_new_game_plus;
static bool mode_slct_has_continue = true;
static u_char story_xbox_appearance = 0;
static u_char battle_xbox_appearance = 0;
static bool battle_costume_initialized;

static bool ModeSlctFatalUnlocked(void)
{
    if (MikuPanXbox::SavedNightmareClear())
        return true;

    if (!mode_slct_has_continue || ingame_wrk.game != 0
        || ingame_wrk.clear_count == 0 || mc_header.game.map_flg != 1)
        return false;

    // Chapter 5 is reserved for ending saves. The header's clear flag
    // alone also appears on in-progress saves after a previous clear.
    const bool nightmare_ending = mc_header.game.msn_no == 5
        && mc_header.game.clear_flg == 1
        && mc_header.game.difficult == 1 && ingame_wrk.difficult == 1;
    if ((cribo.clear_info & 0x01) == 0 && !nightmare_ending)
        return false;

    MikuPanXbox::RecordNightmareClear();
    return true;
}

static bool ModeSlctSavedFatalProfile(void)
{
    // A genuine FATAL save carries difficulty ID 2 in both the archive
    // header and the loaded runtime work, plus the Xbox profile bit. The
    // PS2 clear bit is masked by LoadGameInit() for in-progress saves, so
    // it must not be used to validate an already saved FATAL run.
    return mode_slct_has_continue
        && MikuPanXbox::SavedFatalProfile()
        && mc_header.game.difficult == 2
        && ingame_wrk.difficult == 2;
}

static bool ModeSlctCompletedStoryClear(void)
{
    return mode_slct_has_continue
        && ingame_wrk.game == 0
        && ingame_wrk.clear_count != 0
        && mc_header.game.map_flg == 1
        && mc_header.game.msn_no == 5
        && mc_header.game.clear_flg == 1;
}

static bool ModeSlctFatalChoiceUnlocked(void)
{
    return ModeSlctFatalUnlocked() || ModeSlctSavedFatalProfile()
        || MikuPan_CheatXboxModesUnlocked();
}

static bool ModeSlctFatalOptionAvailable(void)
{
    return ModeSlctFatalChoiceUnlocked()
        && MikuPan::Xbox::FatalStoryAssetsReady();
}

static bool ModeSlctFatalRmlSelectable(void)
{
    // The legacy fallback has no FATAL glyph. Only RmlUi may offer a new
    // FATAL selection; an already saved FATAL run may keep its value in
    // either renderer.
    return ModeSlctFatalOptionAvailable()
        && MikuPan_RmlModeSelectIsAvailable() != 0;
}

static bool ModeSlctFatalSelectionReachable(void)
{
    // In the legacy fallback a saved FATAL value may be retained, but once
    // the player navigates away it must not be selectable again.
    return ModeSlctFatalRmlSelectable()
        || (dsp_ms.sm_slct[1] == 2 && ModeSlctSavedFatalProfile()
            && MikuPan::Xbox::FatalStoryAssetsReady());
}

static u_char ModeSlctStoryDifficultyFromIngame(void)
{
    if (ModeSlctSavedFatalProfile() && MikuPan::Xbox::FatalStoryAssetsReady())
    {
        return 2;
    }

    // Raw ID 2 is FATAL only when the saved profile above validates it.
    // Any other non-zero legacy value remains the PS2 Nightmare choice.
    return ingame_wrk.difficult != 0 ? 1 : 0;
}

static bool ModeSlctGalleryUnlocked(void)
{
    return MikuPanXbox::GalleryUnlocked()
        || (MikuPan_CheatXboxModesUnlocked() && MikuPan::Xbox::GalleryAssetsReady());
}

static bool ModeSlctXboxCostumesAvailable(void)
{
    // Query only. Old PS2 completion records are migrated by mcSetLoadFile;
    // opening this menu (including from the cheat NG+ entry) must not create
    // a real clear bit.
    return (MikuPanXbox::StoryCostumesUnlocked()
            || MikuPan_CheatAllowsXboxCostumes())
        && MikuPan::Xbox::PreparedMikuModelsAvailable();
}

// Indexed by the Xbox save value. The first four menu entries are rotated as
// requested: old 1 -> 2, old 2 -> 3, old 3 -> 4, and old 4 -> 1. Special 5
// remains the blue-JK row, while FATAL adds 6/7 and FATAL-S adds 8. Existing
// alias values 3/4/5/9 reuse classic menu slots 2/3/4/0; 9 is retained only
// for an already saved value.
static constexpr u_char xbox_costume_numbers[] = {0, 1, 5, 2, 3, 4, 6, 7, 8, 0};
static_assert(std::size(xbox_costume_numbers) == MikuPanXbox::SaveFields::MaximumXboxAppearance + 1);
static_assert(xbox_costume_numbers[1] == 1 && xbox_costume_numbers[2] == 5
              && xbox_costume_numbers[3] == 2 && xbox_costume_numbers[4] == 3
              && xbox_costume_numbers[5] == 4 && xbox_costume_numbers[6] == 6
              && xbox_costume_numbers[7] == 7 && xbox_costume_numbers[8] == 8);
static_assert(*std::max_element(std::begin(xbox_costume_numbers), std::end(xbox_costume_numbers))
              == ModeSlctLastCostumeNumber);

static bool ModeSlctCostumeUsesXbox(int number)
{
    return number == 1 || number >= 5;
}

static int ModeSlctClassicSlotForCostumeNumber(int number)
{
    return number >= 2 && number <= 4 ? number - 1 : 0;
}

static u_char ModeSlctInitialXboxAppearance(void)
{
    // Keep an already persisted value even when it is above the current JP
    // stage cap; the commit path preserves it until the player changes it.
    if (!ModeSlctXboxCostumesAvailable())
        return 0;
    const auto cheat_appearance = MikuPan_CheatXboxAppearance();
    return cheat_appearance != 0
        ? static_cast<u_char>(cheat_appearance) : MikuPanXbox::SavedXboxAppearance();
}

static int ModeSlctCostumeNumber(u_char classic, u_char xbox)
{
    if (xbox != 0 && xbox <= MikuPanXbox::SaveFields::MaximumXboxAppearance)
        return xbox_costume_numbers[xbox];
    return classic == 0 ? 0 : static_cast<int>(classic) + 1;
}

static u_char ModeSlctXboxValueForCostumeNumber(int number)
{
    // Only IDs 1-8 are offered; never reverse-map menu 0 to the ID 9 alias.
    for (u_char value = 1;
         value < MikuPanXbox::SaveFields::MaximumXboxAppearance; ++value)
    {
        if (xbox_costume_numbers[value] == number)
            return value;
    }
    return 0;
}

static bool ModeSlctCostumeNumberAvailable(int number, int classic_limit)
{
    if (ModeSlctCostumeUsesXbox(number))
    {
        const u_char value = ModeSlctXboxValueForCostumeNumber(number);
        return value != 0
            && ModeSlctXboxCostumesAvailable()
            && (MikuPan_CheatAllowsXboxCostumes()
                || MikuPan::Xbox::IsAppearanceUnlocked(value));
    }

    return ModeSlctClassicSlotForCostumeNumber(number) <= classic_limit;
}

bool ModeSlctIsCostumeSelectable(int number)
{
    return number >= 0 && number <= ModeSlctLastCostumeNumber
        && ModeSlctCostumeNumberAvailable(number, MikuPan_CheatCostumeLimit());
}

static void ModeSlctCycleCostume(u_char& classic, u_char& xbox, int direction)
{
    const int classic_limit = sm_csr_info[1];

    constexpr int count = ModeSlctLastCostumeNumber + 1;
    int next = ModeSlctCostumeNumber(classic, xbox);
    do
    {
        next = (next + direction + count) % count;
    } while (!ModeSlctCostumeNumberAvailable(next, classic_limit));

    if (!ModeSlctCostumeUsesXbox(next))
    {
        classic = static_cast<u_char>(ModeSlctClassicSlotForCostumeNumber(next));
        xbox = 0;
        return;
    }

    classic = 0;
    xbox = ModeSlctXboxValueForCostumeNumber(next);
}

static void ModeSlctCommitCostume(u_char classic, u_char xbox, bool preserve_unavailable)
{
    cribo.costume = classic;
    MikuPan_CheatSetXboxAppearance(0);
    if (xbox == 0)
    {
        if (ModeSlctXboxCostumesAvailable() || !preserve_unavailable)
            MikuPanXbox::SetSavedXboxAppearance(0);
        return;
    }

    if (!ModeSlctXboxCostumesAvailable()
        || xbox == MikuPanXbox::SavedXboxAppearance())
        return;

    // The persistent setter applies the central gate; if it declines an
    // explicit cheat choice, keep that choice for this session only.
    if (!MikuPanXbox::SetSavedXboxAppearance(xbox)
        && MikuPan_CheatAllowsXboxCostumes())
        MikuPan_CheatSetXboxAppearance(xbox);
}

u_char ModeSlctGetCostume(void)
{
    if (sys_wrk.game_mode == GAME_MODE_OUTGAME && outgame_wrk.mode == OUTGAME_MODE_MODESEL)
    {
        if (dsp_ms.now_mode == MS_STORY_MODE)
            return static_cast<u_char>(ModeSlctCostumeNumber(dsp_ms.sm_slct[2], story_xbox_appearance));
        if (dsp_ms.now_mode == MS_BATTLE_MODE)
            return static_cast<u_char>(ModeSlctCostumeNumber(dsp_ms.bm_slct[0], battle_xbox_appearance));
    }
    return static_cast<u_char>(ModeSlctCostumeNumber(cribo.costume, ModeSlctInitialXboxAppearance()));
}

void ModeSlctSetCostume(int number)
{
    if (!ModeSlctIsCostumeSelectable(number))
        return;

    const bool is_xbox = ModeSlctCostumeUsesXbox(number);
    const u_char costume = is_xbox
        ? 0 : static_cast<u_char>(ModeSlctClassicSlotForCostumeNumber(number));
    const u_char xbox = is_xbox ? ModeSlctXboxValueForCostumeNumber(number) : 0;
    ModeSlctCommitCostume(costume, xbox, true);
    if (sys_wrk.game_mode == GAME_MODE_OUTGAME && outgame_wrk.mode == OUTGAME_MODE_MODESEL)
    {
        if (dsp_ms.now_mode == MS_STORY_MODE)
        {
            dsp_ms.sm_slct[2] = costume;
            story_xbox_appearance = xbox;
        }
        if (dsp_ms.now_mode == MS_BATTLE_MODE)
        {
            dsp_ms.bm_slct[0] = costume;
            battle_xbox_appearance = xbox;
        }
    }
}

void ModeSlctInit(u_char top, u_char end)
{
    mode_slct_cheat_new_game_plus = false;
    mode_slct_has_continue = true;
    battle_costume_initialized = false;
#ifdef BUILD_EU_VERSION
    ms_load_id = LoadReqLanguage(M_SLCT_CMN_E_PK2, 0xc80000);
#else
    ms_load_id = LoadReq(M_SLCT_CMN_PK2, M_SLCT_CMN_PK2_ADDRESS);
#endif
    memset(&dsp_ms, 0, sizeof(DSP_M_SLCT_WRK));
    dsp_ms.now_mode = top;
    dsp_ms.end_mode = end;
    cmn_tex_load = 1;
    dsp_ms.unsel_col[0] = 20;
    dsp_ms.unsel_col[1] = 15;
    dsp_ms.unsel_col[2] = 10;
    dsp_ms.unsel_col[3] = 128;
}

void ModeSlctInitNewGamePlus(bool has_continue)
{
    ModeSlctInit(MS_MODE_SLCT, MS_MODE_SLCT);
    mode_slct_cheat_new_game_plus = true;
    mode_slct_has_continue = has_continue;
}

void ModeSlctLoop()
{
  ModeSlctCtrl(dsp_ms.now_mode);
  dsp_ms.mode_tmr++;
}

void ModeSlctCtrl(u_char mode)
{
    int adpcm_no;

    if (ms_load_id != -1 && IsLoadEnd(ms_load_id))
    {
        ms_load_id = -1;
    }
    
    switch (dsp_ms.main_step)
    {
    case MS_MODE_START:
        if (cmn_tex_load == 0)
        {
#ifdef BUILD_EU_VERSION
            ms_load_id = LoadReqLanguage(M_SLCT_CMN_E_PK2, 0xc80000);
#else
            ms_load_id = LoadReq(M_SLCT_CMN_PK2, M_SLCT_CMN_PK2_ADDRESS);
#endif
        }
        adpcm_no = -1;
        MsLoadCtrl(mode);
        dsp_ms.main_step = MS_MODE_INIT;
        
        if (dsp_ms.now_mode == MS_BATTLE_MODE || dsp_ms.now_mode == MS_MISSION_SELECT)
        {
            adpcm_no = AB000_STR;
            SeStopAll();
        }
        else if (dsp_ms.now_mode == MS_MODE_SLCT)
        {
            adpcm_no = AB027_STR;
        }
        else if (dsp_ms.now_mode == MS_STORY_MODE)
        {
            adpcm_no = AB027_STR;
        }
        else if (dsp_ms.now_mode == MS_SOUND_TEST)
        {
            title_bgm_no = -1;
        }
        else if (dsp_ms.now_mode == MS_OPTION)
        {
            title_bgm_no = -1;
        }
        
        if (adpcm_no != -1)
        {
            if (title_bgm_no != adpcm_no)
            {
                EAdpcmCmdPlay(0, 1, adpcm_no, 0, GetAdpcmVol(adpcm_no), 0x280, 0xfff, 0);
                title_bgm_no = adpcm_no;
            }
        }
        break;
    case MS_MODE_INIT:
        if (ms_load_id == -1)
        {
            if (cmn_tex_load == 0)
            {
                cmn_tex_load = 1;
            }
            dsp_ms.bak_alp = 0;
            dsp_ms.chr_alp = 0;
            dsp_ms.csr[1] = 0;
            if (mode == MS_OPTION)
            {
                StartOptionModeInit(1);
                dsp_ms.csr[2] = 0;
                dsp_ms.opt_mode = MS_MISSION_SELECT;
                MikuPan_RmlOptionsOpen();
            }
            else if (mode == MS_STORY_MODE)
            {
                dsp_ms.sm_slct[2] = cribo.costume;
                story_xbox_appearance = ModeSlctInitialXboxAppearance();
                dsp_ms.sm_slct[1] = ModeSlctStoryDifficultyFromIngame();
                dsp_ms.sm_slct[0] = mode_slct_has_continue ? 0 : 1;
                SetCsrInfoStoryMode();
            }
            else if (mode == MS_BATTLE_MODE)
            {
                if (!battle_costume_initialized)
                {
                    dsp_ms.bm_slct[0] = cribo.costume;
                    battle_xbox_appearance = ModeSlctInitialXboxAppearance();
                    battle_costume_initialized = true;
                }
#ifdef BUILD_EU_VERSION
                SetCsrInfoBattleMode();
#endif
            }
            dsp_ms.main_step = MS_MODE_FADE_INN;
            SeSetMVol(opt_wrk.bgm_vol);
            SeSetSteMono(opt_wrk.sound_mode);
        }
    break;
    case MS_MODE_FADE_INN:
        if (dsp_ms.bak_alp + 8 < 128)
        {
            dsp_ms.bak_alp += 8;
            dsp_ms.chr_alp = dsp_ms.bak_alp;
            if (dsp_ms.flm_alp != 128)
            {
                dsp_ms.flm_alp = dsp_ms.chr_alp;
            }
            
            if (dsp_ms.win_alp != 128)
            {
                dsp_ms.win_alp = dsp_ms.bak_alp;
            }
        }
        else
        {
            dsp_ms.flm_alp = 128;
            dsp_ms.win_alp = 128;
            dsp_ms.bak_alp = 128;
            dsp_ms.chr_alp = 128;
            dsp_ms.flm_lng = 0;
            dsp_ms.main_step = MS_MODE_FILM_INN;
        }
    break;
    case MS_MODE_FILM_INN:
        if (dsp_ms.flm_lng + 20 < 100)
        {
            dsp_ms.flm_lng += 20;
        }
        else if (dsp_ms.now_mode == MS_OPTION)
        {
            if (IsEndAdpcmFadeOut())
            {
            EAdpcmCmdPlay(0, 1, AB018_STR, 0, GetAdpcmVol(AB018_STR), 0x280, 0xfff, 0);
                dsp_ms.flm_lng = 100;
                dsp_ms.main_step = MS_MODE_LOOP;
            }
        }
        else
        {
            dsp_ms.flm_lng = 100;
            dsp_ms.main_step = MS_MODE_LOOP;
        }
    break;
    case MS_MODE_LOOP:
        if (ModeSlctPad(mode))
        {
            dsp_ms.main_step = MS_MODE_FILM_OUT;
        }
    break;
    case MS_MODE_FILM_OUT:
        if (dsp_ms.flm_lng - 20 >= 1)
        {
            dsp_ms.flm_lng = dsp_ms.flm_lng - 20;
        }
        else
        {
            dsp_ms.flm_lng = 0;
            dsp_ms.main_step = MS_MODE_FADE_OUT;
        }
    break;
    case MS_MODE_FADE_OUT:
        if (dsp_ms.chr_alp - 8 >= 1)
        {
            dsp_ms.chr_alp -= 8;
            dsp_ms.win_alp = dsp_ms.chr_alp;
            dsp_ms.bak_alp = dsp_ms.chr_alp;
            
            if (
                dsp_ms.next_mode == MS_EXIT || dsp_ms.next_mode == MS_BREAK ||
                dsp_ms.next_mode == MS_CAMERA || dsp_ms.next_mode == MS_PHOT ||
                dsp_ms.next_mode == MS_SAVE || dsp_ms.next_mode == MS_STORY_EXIT
            )
            {
                dsp_ms.flm_alp = dsp_ms.chr_alp;
            }
        }
        else
        {
            dsp_ms.chr_alp = 0;
            dsp_ms.win_alp = 0;
            dsp_ms.bak_alp = 0;
            if (dsp_ms.next_mode == MS_EXIT || dsp_ms.next_mode == MS_BREAK || dsp_ms.next_mode == MS_STORY_EXIT)
            {
                dsp_ms.flm_alp = 0;
            }
            dsp_ms.main_step = MS_MODE_END;
        }
    break;
    case MS_MODE_END:
        dsp_ms.main_step = MS_MODE_START;
        if (dsp_ms.now_mode == MS_SOUND_TEST)
        {
            SeSetMVol(opt_wrk.bgm_vol);
        }
        
        if (dsp_ms.next_mode == MS_EXIT)
        {
            outgame_wrk.mode = OUTGAME_MODE_TITLE;
            EAdpcmFadeOut(0x3c);
            if (title_wrk.mode != TITLE_MODE_SEL_BGMREQ)
            {
                title_wrk.mode = TITLE_INIT_FROM_IN_BGMREQ;
            }
            title_bgm_no = -1;
        }
        else if (dsp_ms.next_mode == MS_BREAK)
        {
            outgame_wrk.mode = OUTGAME_MODE_TITLE;
        }
        else if (dsp_ms.next_mode == MS_STORY_EXIT)
        {
            ingame_wrk.game = 0;
            GameModeChange(GMC_OUT_MENU_IN);
            title_bgm_no = -1;
        }
        else
        {
            int now_mode_4 = MS_SOUND_TEST;
            dsp_ms.now_mode = dsp_ms.next_mode;
            if (dsp_ms.now_mode == now_mode_4)
            {
                SoundTestForModeSlectInit();
            }
        }
    break;
    }
    
    {
        static int calibration_preview_active = 0;
        int calibration_open =
            (dsp_ms.now_mode == 3 && MikuPan_RmlOptionsIsCalibrationOpen());

        if (calibration_open != 0)
        {
            if (calibration_preview_active == 0)
            {
                MikuPan_TitleCalibrationPreviewOpen();
            }

            calibration_preview_active = 1;
            MikuPan_TitleCalibrationPreviewDraw();
        }
        else
        {
            calibration_preview_active = 0;

            if (dsp_ms.now_mode != MS_CAMERA
                && dsp_ms.now_mode != MS_PHOT
                && dsp_ms.now_mode != MS_SAVE
                && cmn_tex_load != 0)
            {
                const bool rml_mode_select =
                    (mode == 0 || mode == 1)
                    && MikuPan_RmlModeSelectIsAvailable() != 0;
                const bool rml_gallery = rml_mode_select && mode == 0 && dsp_ms.side == 2;
                const bool rml_options =
                    mode == 3 && MikuPan_RmlOptionsIsOpen() != 0;

                ModeSlctDspBak(dsp_ms.bak_alp, mode);
                /* The RmlUi options screen draws this film itself, so it is
                 * the same from the title and in game and stays under its
                 * own windows. */
                if (!rml_options && !rml_gallery)
                {
                    ModeSlctDspFlm(
                        dsp_ms.flm_lng,
                        dsp_ms.flm_alp,
                        mode,
                        rml_mode_select ? 1 : 0);
                }

                if (rml_mode_select)
                {
                    float opacity =
                        static_cast<float>(dsp_ms.chr_alp) / 128.0f;
                    if (dsp_ms.main_step == 5 || dsp_ms.main_step == 6)
                    {
                        const float film_opacity =
                            static_cast<float>(dsp_ms.flm_lng) / 100.0f;
                        if (film_opacity < opacity)
                        {
                            opacity = film_opacity;
                        }
                    }
                    if (mode == 0)
                    {
                        if (rml_gallery)
                        {
                            MikuPan_RmlModeSelectShowGallery(opacity);
                        }
                        else
                        {
                            MikuPan_RmlModeSelectShowMain(
                                dsp_ms.csr[0],
                                ModeSlctGalleryUnlocked(),
                                MikuPan::Xbox::GalleryAssetsReady(),
                                opacity);
                        }
                    }
                    else
                    {
                        MikuPan_RmlModeSelectShowStory(
                            dsp_ms.csr[1],
                            dsp_ms.side,
                            sm_csr_info[0],
                            dsp_ms.sm_slct[0],
                            dsp_ms.sm_slct[1],
                            ModeSlctCostumeNumber(dsp_ms.sm_slct[2], story_xbox_appearance),
                            ModeSlctFatalChoiceUnlocked(),
                            opacity);
                    }

                    if (!rml_gallery)
                    {
                        SetSprFile(MikuPan_GetHostAddress(PL_STTS_PK2_ADDRESS));
                        DispCaption(3, dsp_ms.chr_alp);
                    }
                }
                else
                {
                    ModeSlctDspChr(dsp_ms.chr_alp, mode);
                }

                if (dsp_ms.now_mode != 3 && !rml_mode_select)
                {
                    ModeSlctDspWin(dsp_ms.win_alp);
                }
                if (!rml_mode_select)
                {
                    ModeSlctDspMsg(dsp_ms.win_alp, mode);
                }
            }
        }
    }
}

static bool ModeSelectSpriteHit(int id, int x, int y, int margin = 0)
{
    const auto& sprite = msel_sprt[id];
    return MikuPan_LegacyMouseHit(sprite.x + x - margin, sprite.y + y - margin,
                                 sprite.w + 2 * margin, sprite.h + 2 * margin);
}

static SPRT_DAT BattleSavePointLabel(int row)
{
    const bool album = row == 2;
    const auto& slot = msel_sprt[album ? TM_BM_PHOT : TM_BM_SAVE];
    SPRT_DAT label = spr_dat[album ? PSP_FNT_ALBUM : PSP_FNT_SAVE];
    if (album)
        label.w = 139; // Include the final glyph's full glow and one transparent column.
    label.x = slot.x;
    label.y = slot.y + (album ? -15 : -10) + (slot.h - label.h) / 2;
    label.pri = slot.pri;
    return label;
}

enum class BattleMouseAction { None, Confirm, Back, Left, Right };

static BattleMouseAction BattleMenuMouseInput(u_char mode)
{
    MikuPan_LegacyMouseState mouse{};
    if (!MikuPan_LegacyMouseGetState(&mouse))
        return BattleMouseAction::None;
    if (mouse.right_pressed)
        return BattleMouseAction::Back;

    if (mouse.left_pressed)
    {
        const auto& caption = caption_list[mode == MS_BATTLE_MODE ? 3 : 4];
        const auto& buttons = caption_data[caption.no];
        for (int i = 0; i < 2; ++i)
        {
            const auto& button = buttons.cds[i];
            if (MikuPan_LegacyMouseHit(caption.x + button.x, caption.y + button.y,
                                       buttons.w / 2, buttons.h - button.y))
                return i == 0 ? BattleMouseAction::Confirm : BattleMouseAction::Back;
        }
    }

    if (mode == MS_BATTLE_MODE)
    {
        if (mouse.left_pressed)
        {
            const bool left = ModeSelectSpriteHit(TM_BM_PLAY_S, 0x13a, 99, 8);
            if (left || ModeSelectSpriteHit(TM_BM_PLAY_S, 0x248, 99, 8))
            {
                dsp_ms.csr[1] = 0;
                dsp_ms.side = 1;
                return left ? BattleMouseAction::Left : BattleMouseAction::Right;
            }
            if (MikuPan_LegacyMouseHit(352, 99, 232, 35))
            {
                dsp_ms.csr[1] = 0;
                return BattleMouseAction::Confirm;
            }
        }
        constexpr int rows[] = {TM_BM_COSTUME, TM_BM_CAMERA, TM_BM_PHOT, TM_BM_SAVE,
                                TM_BM_MISSION_SELECT, TM_BM_EXIT};
        constexpr int offsets[] = {-25, -20, -15, -10, -5, 0};
        if (!mouse.moved && !mouse.left_pressed)
            return BattleMouseAction::None;
        for (int i = 0; i < 6; ++i)
        {
            bool hit;
            if (MikuPan_IsJapaneseGameData() && (i == 2 || i == 3))
            {
                const auto label = BattleSavePointLabel(i);
                hit = MikuPan_LegacyMouseHit(label.x - 6, label.y - 3, label.w + 12, label.h + 6);
            }
            else
            {
                hit = ModeSelectSpriteHit(rows[i], 0, offsets[i])
                    || (i == 1 && ModeSelectSpriteHit(TM_BM_SETTING, 0, offsets[i]));
            }
            if (!hit)
                continue;
            if (dsp_ms.csr[1] != i)
            {
                dsp_ms.csr[1] = i;
                dsp_ms.side = 0;
                SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
            }
            return mouse.left_pressed ? BattleMouseAction::Confirm : BattleMouseAction::None;
        }
        return BattleMouseAction::None;
    }

    const int page = btl_wrk.stage_no / 5;
    const bool over_list = MikuPan_LegacyMouseHit(80, 130, 436, 5 * 40);
    if (page > 0 && ((mouse.left_pressed && ModeSelectSpriteHit(TM_NS_NEXT_TRI, 0x17, 0xcb, 8))
                     || (over_list && mouse.wheel_y > 0)))
        return BattleMouseAction::Left;
    if (page < 3 && page < CheckClearStage()
        && ((mouse.left_pressed && ModeSelectSpriteHit(TM_NS_NEXT_TRI, 0x24b, 0xcb, 8))
            || (over_list && mouse.wheel_y < 0)))
        return BattleMouseAction::Right;
    if (!over_list || (!mouse.moved && !mouse.left_pressed))
        return BattleMouseAction::None;
    const int selected = page * 5 + static_cast<int>(mouse.y - 130) / 40;
    if (btl_wrk.stage_no != selected)
    {
        btl_wrk.stage_no = selected;
        SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
    }
    return mouse.left_pressed ? BattleMouseAction::Confirm : BattleMouseAction::None;
}

char ModeSlctPad(u_char mode)
{
    u_char rtrn;
    const bool fatal_saved = ModeSlctSavedFatalProfile();
    const bool fatal_rml_selectable = ModeSlctFatalRmlSelectable();
    const bool fatal_keep = fatal_saved && dsp_ms.sm_slct[1] == 2
        && MikuPan::Xbox::FatalStoryAssetsReady();
    u_char sm_slct_num[3] = {6,
        static_cast<u_char>((fatal_rml_selectable || fatal_keep) ? 3 : 2), 4};
    u_char bm_slct_num[1] = {4};
    int level;
    int rml_command = MIKUPAN_RML_MODE_SELECT_COMMAND_NONE;
    int rml_selection = -1;

    if (mode == MS_STORY_MODE && dsp_ms.sm_slct[1] >= sm_slct_num[1])
    {
        dsp_ms.sm_slct[1] = sm_slct_num[1] - 1;
    }

    if (mode == MS_STORY_MODE || mode == MS_BATTLE_MODE)
    {
        const auto limit = static_cast<u_char>(MikuPan_CheatCostumeLimit());
        auto& selected_costume = mode == MS_STORY_MODE ? dsp_ms.sm_slct[2] : dsp_ms.bm_slct[0];
        sm_csr_info[1] = limit;
        if (selected_costume > limit)
            selected_costume = 0;
    }

    const BattleMouseAction battle_mouse = (mode == MS_BATTLE_MODE || mode == MS_MISSION_SELECT)
        ? BattleMenuMouseInput(mode) : BattleMouseAction::None;
    const bool gallery_unlocked = ModeSlctGalleryUnlocked();
    const bool gallery_assets_ready = MikuPan::Xbox::GalleryAssetsReady();
    const int main_last_row = gallery_unlocked ? 5 : 4;
    constexpr int story_last_row = 4;

    if ((mode == 0 || mode == 1) && MikuPan_RmlModeSelectIsAvailable() != 0)
    {
        rml_selection = MikuPan_RmlModeSelectConsumeSelection();
        rml_command = MikuPan_RmlModeSelectConsumeCommand();

        if (mode == 0 && rml_selection >= 0
            && rml_selection < (gallery_unlocked ? 6 : 5))
        {
            if (dsp_ms.csr[0] != rml_selection)
            {
                dsp_ms.csr[0] = static_cast<u_char>(rml_selection);
                SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
            }
        }
        else if (mode == MS_STORY_MODE)
        {
            if (rml_selection >= sm_csr_info[0] && rml_selection < 5)
            {
                if (dsp_ms.csr[1] != rml_selection)
                {
                    dsp_ms.csr[1] = static_cast<u_char>(rml_selection);
                    dsp_ms.side = 0;
                    SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
                }
            }
            else if (rml_selection >= 0)
            {
                rml_command = MIKUPAN_RML_MODE_SELECT_COMMAND_NONE;
            }

            if ((rml_command == MIKUPAN_RML_MODE_SELECT_COMMAND_LEFT
                 || rml_command == MIKUPAN_RML_MODE_SELECT_COMMAND_RIGHT)
                && dsp_ms.csr[1] < 3)
            {
                if (dsp_ms.csr[1] != 1
                    || dsp_ms.sm_slct[0] != 0
                    || (ingame_wrk.msn_no == 0 && mc_msn_flg == 1))
                {
                    dsp_ms.side = 1;
                }
                else
                {
                    rml_command = MIKUPAN_RML_MODE_SELECT_COMMAND_NONE;
                }
            }
        }
    }

    rtrn = 0;
    switch (mode)
    {
    case 0:
        if (dsp_ms.side == 2)
        {
            if (MikuPan_GamepadPromptsActive())
            {
                MikuPan_LegacyMouseState gallery_mouse{};
                MikuPan_LegacyMouseGetState(&gallery_mouse);
                const bool mouse_confirm = gallery_mouse.left_pressed
                    || gallery_mouse.left_down || gallery_mouse.left_released;
                if (TRIANGLE_PRESSED() == 1)
                {
                    MikuPan_RmlModeSelectGalleryBack();
                }
                else if (DPAD_UP_PRESSED() == 1 || Ana2PadDirCnt(0) == 1)
                {
                    MikuPan_RmlModeSelectGalleryNavigate(-5);
                }
                else if (DPAD_DOWN_PRESSED() == 1 || Ana2PadDirCnt(2) == 1)
                {
                    MikuPan_RmlModeSelectGalleryNavigate(5);
                }
                else if (DPAD_LEFT_PRESSED() == 1 || Ana2PadDirCnt(3) == 1)
                {
                    MikuPan_RmlModeSelectGalleryNavigate(-1);
                }
                else if (DPAD_RIGHT_PRESSED() == 1 || Ana2PadDirCnt(1) == 1)
                {
                    MikuPan_RmlModeSelectGalleryNavigate(1);
                }
                else if (CROSS_PRESSED() == 1 && !mouse_confirm)
                {
                    MikuPan_RmlModeSelectGalleryConfirm();
                }
            }

            if (MikuPan_RmlModeSelectConsumeGalleryReturn())
            {
                SeStartFix(SE_CANCEL, 0, 0x1000, 0x1000, 0);
                dsp_ms.side = 0;
                dsp_ms.csr[0] = 4;
            }
        }
        else if (TRIANGLE_PRESSED() == 1)
        {
            SeStartFix(SE_CANCEL, 0, 0x1000, 0x1000, 0);
            dsp_ms.next_mode = MS_EXIT;
            rtrn = 1;
        }
        else if (CROSS_PRESSED() == 1
                 || rml_command == MIKUPAN_RML_MODE_SELECT_COMMAND_CONFIRM)
        {
            SeStartFix(SE_CLIC, 0, 0x1000, 0x1000, 0);
            if (dsp_ms.csr[0] == 4 && gallery_unlocked)
            {
                if (gallery_assets_ready
                    && MikuPan_RmlModeSelectIsAvailable() != 0)
                {
                    dsp_ms.side = 2;
                }
            }
            else if (dsp_ms.csr[0] == 4 || dsp_ms.csr[0] == 5)
            {
                dsp_ms.next_mode = MS_EXIT;
                rtrn = 1;
            }
            else
            {
                dsp_ms.next_mode = dsp_ms.csr[0] + 1;
                if (dsp_ms.next_mode == MS_BATTLE_MODE)
                    battle_costume_initialized = false;
                rtrn = 1;
            }
            if (rtrn != 0 &&
                (dsp_ms.next_mode == MS_OPTION || dsp_ms.next_mode == MS_SOUND_TEST))
            {
                EAdpcmFadeOut(0x3c);
            }
        }
        else if (dsp_ms.side != 2)
        {
            if (
                DPAD_UP_PRESSED() == 1 ||
                (DPAD_UP_PRESSED() > 0x19 && (DPAD_UP_PRESSED() % 5) == 1) ||
                Ana2PadDirCnt(0) == 1 ||
                (Ana2PadDirCnt(0) > 0x19 && (Ana2PadDirCnt(0) % 5) == 1)
            )
            {
                SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
                if (dsp_ms.csr[0])
                {
                    dsp_ms.csr[0]--;
                }
                else
                {
                    dsp_ms.csr[0] = static_cast<u_char>(main_last_row);
                }
            }
            else if (
                DPAD_DOWN_PRESSED() == 1 ||
                (DPAD_DOWN_PRESSED() > 0x19 && (DPAD_DOWN_PRESSED() % 5) == 1) ||
                Ana2PadDirCnt(2) == 1 ||
                (Ana2PadDirCnt(2) > 0x19 && Ana2PadDirCnt(2) % 5 == 1)
            )
            {
                SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
                if (dsp_ms.csr[0] < main_last_row)
                {
                    dsp_ms.csr[0]++;
                }
                else
                {
                    dsp_ms.csr[0] = 0;
                }
            }
        }
    break;
    case 1:
    {
        const int first_chapter = mode_slct_has_continue ? 0 : 1;
        if (TRIANGLE_PRESSED() == 1)
        {
            SeStartFix(SE_CANCEL, 0, 0x1000, 0x1000, 0);
            if (dsp_ms.side == 0)
            {
                dsp_ms.next_mode = dsp_ms.end_mode;
                rtrn = 1;
            }
            else
            {
                dsp_ms.side = 0;
                if (
                    dsp_ms.csr[1] == 0 &&
                    dsp_ms.sm_slct[0] == 0 &&
                    (ingame_wrk.msn_no != 0 || mc_msn_flg != 1)
                )
                {
                    dsp_ms.sm_slct[1] = ModeSlctStoryDifficultyFromIngame();
                }
            }
        }
        else if (CROSS_PRESSED() == 1
                 || rml_command == MIKUPAN_RML_MODE_SELECT_COMMAND_CONFIRM)
        {
            SeStartFix(SE_CLIC, 0, 0x1000, 0x1000, 0);
            switch (dsp_ms.csr[1])
            {
            case 0:
                dsp_ms.side = 1 - dsp_ms.side;
                if (
                    dsp_ms.side == 0 &&
                    dsp_ms.sm_slct[0] == 0 &&
                    (ingame_wrk.msn_no != 0 || mc_msn_flg != 1)
                )
                {
                    dsp_ms.sm_slct[1] = ModeSlctStoryDifficultyFromIngame();
                }
            break;
            case 1:
                if (
                    dsp_ms.sm_slct[0] != 0 ||
                    (ingame_wrk.msn_no == 0 && mc_msn_flg == 1)
                )
                dsp_ms.side = 1 - dsp_ms.side;
            break;
            case 2:
                dsp_ms.side = 1 - dsp_ms.side;
            break;
            case 3:
                EAdpcmFadeOut(0x3c);
                dsp_ms.next_mode = MS_STORY_EXIT;
                if (mode_slct_has_continue && dsp_ms.sm_slct[0] == 0)
                {
                    sys_wrk.load = 1;
                    title_wrk.csr = 0;
                    ingame_wrk.mode = INGAME_MODE_NOMAL;
                }
                else
                {
                    ingame_wrk.msn_no = dsp_ms.sm_slct[0] > 0 ? dsp_ms.sm_slct[0] - 1 : 0;
                    sys_wrk.load = 0;
                    mc_msn_flg = 0;
                    title_wrk.csr = 0;
                    if (ingame_wrk.msn_no != 0)
                    {
                        cribo.clear_info = cribo.clear_info & 0xfd;
                    }
                }
                ingame_wrk.difficult = dsp_ms.sm_slct[1];
                // Only a confirmed start commits the Fatal profile, so hovering
                // or backing out of the story menu leaves it untouched.
                MikuPanXbox::SetSavedFatalProfile(ingame_wrk.difficult == 2);
                ModeSlctCommitCostume(dsp_ms.sm_slct[2], story_xbox_appearance, sys_wrk.load != 0);
                if (ingame_wrk.msn_no == 0)
                {
                    cribo.clear_info = cribo.clear_info | 2;
                }
                rtrn = 1;
            break;
            case 4:
                dsp_ms.next_mode = MS_MODE_SLCT;
                rtrn = 1;
            break;
            case 5:
                dsp_ms.next_mode = MS_MODE_SLCT;
                rtrn = 1;
            break;
            }
        }
        else
        {
            switch (dsp_ms.side)
            {
            case 0:
                if (
                    DPAD_UP_PRESSED() == 1 ||
                    (DPAD_UP_PRESSED() > 0x19 && (DPAD_UP_PRESSED() % 5) == 1) ||
                    Ana2PadDirCnt(0) == 1 ||
                    (Ana2PadDirCnt(0) > 0x19 && (Ana2PadDirCnt(0) % 5) == 1)
                )
                {
                    SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
                    if (dsp_ms.csr[1] > sm_csr_info[0])
                    {
                        dsp_ms.csr[1]--;
                    }
                    else
                    {
                        dsp_ms.csr[1] = static_cast<u_char>(story_last_row);
                    }
                }
                else if (
                    DPAD_DOWN_PRESSED() == 1 ||
                    (DPAD_DOWN_PRESSED() > 0x19 && (DPAD_DOWN_PRESSED() % 5) == 1) ||
                    Ana2PadDirCnt(2) == 1 ||
                    (Ana2PadDirCnt(2) > 0x19 && (Ana2PadDirCnt(2) % 5) == 1)
                )
                {
                    SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
                    if (dsp_ms.csr[1] < story_last_row)
                    {
                        dsp_ms.csr[1]++;
                    }
                    else
                    {
                        dsp_ms.csr[1] = sm_csr_info[0];
                    }
                }
            break;
            case 1:
                if (
                    rml_command == MIKUPAN_RML_MODE_SELECT_COMMAND_LEFT ||
                    DPAD_LEFT_PRESSED() == 1 ||
                     (DPAD_LEFT_PRESSED() > 0x19 && (DPAD_LEFT_PRESSED() % 5) == 1) ||
                    Ana2PadDirCnt(3) == 1 ||
                    (Ana2PadDirCnt(3) > 0x19 && (Ana2PadDirCnt(3) % 5) == 1)
                )
                {
                    SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
                    if (dsp_ms.csr[1] == 2)
                    {
                        ModeSlctCycleCostume(dsp_ms.sm_slct[2], story_xbox_appearance, -1);
                    }
                    else
                    {
                        const int minimum = dsp_ms.csr[1] == 0 ? first_chapter : 0;
                        int maximum = sm_slct_num[dsp_ms.csr[1]] - 1;
                        if (dsp_ms.csr[1] == 1)
                        {
                            maximum = ModeSlctFatalSelectionReachable() ? 2 : 1;
                        }
                        if (dsp_ms.sm_slct[dsp_ms.csr[1]] <= minimum)
                        {
                            dsp_ms.sm_slct[dsp_ms.csr[1]] =
                                static_cast<u_char>(maximum);
                        }
                        else
                        {
                            dsp_ms.sm_slct[dsp_ms.csr[1]]--;
                        }
                    }
                }
                else if (
                    rml_command == MIKUPAN_RML_MODE_SELECT_COMMAND_RIGHT ||
                    DPAD_RIGHT_PRESSED() == 1 ||
                    (DPAD_RIGHT_PRESSED() > 0x19 && (DPAD_RIGHT_PRESSED() % 5) == 1) ||
                    Ana2PadDirCnt(1) == 1 ||
                    (Ana2PadDirCnt(1) > 0x19 && (Ana2PadDirCnt(1) % 5) == 1)
                )
                {
                    SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
                    if (dsp_ms.csr[1] == 2)
                    {
                        ModeSlctCycleCostume(dsp_ms.sm_slct[2], story_xbox_appearance, 1);
                    }
                    else
                    {
                        int maximum = sm_slct_num[dsp_ms.csr[1]] - 1;
                        if (dsp_ms.csr[1] == 1)
                        {
                            maximum = ModeSlctFatalSelectionReachable() ? 2 : 1;
                        }
                        if (maximum > dsp_ms.sm_slct[dsp_ms.csr[1]])
                        {
                            dsp_ms.sm_slct[dsp_ms.csr[1]]++;
                        }
                        else
                        {
                            dsp_ms.sm_slct[dsp_ms.csr[1]] =
                                dsp_ms.csr[1] == 0 ? first_chapter : 0;
                        }
                    }
                }
            break;
            }
        }
        break;
    }
    case MS_BATTLE_MODE:
        if (battle_mouse == BattleMouseAction::Back || TRIANGLE_PRESSED() == 1)
        {
            SeStartFix(SE_CANCEL, 0, 0x1000, 0x1000, 0);
            if (dsp_ms.side == 0)
            {
                dsp_ms.next_mode = dsp_ms.end_mode;
                rtrn = 1;
            }
            else
            {
                dsp_ms.side = 0;
            }
        }
        else if (battle_mouse == BattleMouseAction::Confirm || CROSS_PRESSED() == 1)
        {
            SeStartFix(SE_CLIC, 0, 0x1000, 0x1000, 0);
            switch (dsp_ms.csr[1])
            {
            case 0:
                dsp_ms.side = 1 - dsp_ms.side;
            break;
            case 1:
                dsp_ms.next_mode = MS_CAMERA;
                rtrn = 1;
            break;
            case 2:
                dsp_ms.next_mode = MS_PHOT;
                rtrn = 1;
            break;
            case 3:
                dsp_ms.next_mode = MS_SAVE;
                rtrn = 1;
            break;
            case 4:
                dsp_ms.next_mode = MS_MISSION_SELECT;
                btl_wrk.stage_no = 0;
                rtrn = 1;
            break;
            case MS_MODE_FILM_OUT:
                dsp_ms.next_mode = MS_MODE_SLCT;
                rtrn = 1;
            break;
            }
        }
        else
        {
            switch (dsp_ms.side)
            {
            case 0:
                if (
                    DPAD_UP_PRESSED() == 1 ||
                     (DPAD_UP_PRESSED() > 0x19 && (DPAD_UP_PRESSED() % 5) == 1) ||
                    Ana2PadDirCnt(0) == 1 ||
                    (Ana2PadDirCnt(0) > 0x19 && (Ana2PadDirCnt(0) % 5) == 1)
                )
                {
                    SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
                    if (dsp_ms.csr[1] != 0)
                    {
                        dsp_ms.csr[1]--;
                    }
                    else
                    {
                        dsp_ms.csr[1] = 5;
                    }
                }
                else if (
                    DPAD_DOWN_PRESSED() == 1 ||
                    (DPAD_DOWN_PRESSED() > 0x19 && (DPAD_DOWN_PRESSED() % 5) == 1) ||
                    Ana2PadDirCnt(2) == 1 ||
                    (Ana2PadDirCnt(2) > 0x19 && (Ana2PadDirCnt(2) % 5) == 1)
                )
                {
                    SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
                    if (dsp_ms.csr[1] < 5)
                    {
                        dsp_ms.csr[1]++;
                    }
                    else
                    {
                        dsp_ms.csr[1] = 0;
                    }
                }
            break;
            case 1:
                if (
                    battle_mouse == BattleMouseAction::Left || DPAD_LEFT_PRESSED() == 1 ||
                    (DPAD_LEFT_PRESSED() > 0x19 && (DPAD_LEFT_PRESSED() % 5) == 1) ||
                    Ana2PadDirCnt(3) == 1 ||
                    (Ana2PadDirCnt(3) > 0x19 && (Ana2PadDirCnt(3) % 5) == 1)
                )
                {
                    SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
                    if (dsp_ms.csr[1] == 0)
                    {
                        ModeSlctCycleCostume(dsp_ms.bm_slct[0], battle_xbox_appearance, -1);
                    }
                    else
                    {
                        if (dsp_ms.bm_slct[dsp_ms.csr[1]] == 0)
                        {
                            dsp_ms.bm_slct[dsp_ms.csr[1]] = bm_slct_num[dsp_ms.csr[1]] - 1;
                        }
                        else
                        {
                            dsp_ms.bm_slct[dsp_ms.csr[1]]--;
                        }
                    }
                    
                }
                else if (
                    battle_mouse == BattleMouseAction::Right || DPAD_RIGHT_PRESSED() == 1 ||
                    (DPAD_RIGHT_PRESSED() > 0x19 && (DPAD_RIGHT_PRESSED() % 5) == 1) ||
                    Ana2PadDirCnt(1) == 1 ||
                    (Ana2PadDirCnt(1) > 0x19 && Ana2PadDirCnt(1) % 5 == 1)
                )
                {
                    SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
                    if (dsp_ms.csr[1] == 0)
                    {
                        ModeSlctCycleCostume(dsp_ms.bm_slct[0], battle_xbox_appearance, 1);
                    }
                    else
                    {
                        if (dsp_ms.bm_slct[dsp_ms.csr[1]] < bm_slct_num[dsp_ms.csr[1]] - 1)
                        {
                            dsp_ms.bm_slct[dsp_ms.csr[1]]++;
                        }
                        else
                        {
                            dsp_ms.bm_slct[dsp_ms.csr[1]] = 0;
                        }
                    }
                }
            }
        }
    break;
    case MS_OPTION:
        if (MikuPan_RmlOptionsConsumeExitRequest())
        {
            MikuPan_RmlOptionsClose();
            SeStartFix(SE_CANCEL, 0, 0x1000, 0x1000, 0);
            EAdpcmFadeOut(0x3c);
            dsp_ms.next_mode = dsp_ms.end_mode;
            rtrn = 1;
        }
    break;
    case MS_SOUND_TEST:
        if (SoundTestForModeSlect())
        {
            SeStartFix(SE_CANCEL, 0, 0x1000, 0x1000, 0);
            dsp_ms.next_mode = dsp_ms.end_mode;
            rtrn = 1;
        }
    break;
    case MS_MISSION_SELECT:
        level = CheckClearStage();
        if (battle_mouse == BattleMouseAction::Back || TRIANGLE_PRESSED() == 1)
        {
            SeStartFix(SE_CANCEL, 0, 0x1000, 0x1000, 0);
            dsp_ms.next_mode = MS_BATTLE_MODE;
            OutGameModeChange(OUTGAME_MODE_MODESEL);
            rtrn = 1;
        }
        else if (battle_mouse == BattleMouseAction::Confirm || CROSS_PRESSED() == 1)
        {
            SeStartFix(SE_CLIC, 0, 0x1000, 0x1000, 0);
            ModeSlctCommitCostume(dsp_ms.bm_slct[0], battle_xbox_appearance, true);
            ingame_wrk.game = 1;
            TitleModeEnd();
            sys_wrk.load = 0;
            SaveStoryWrk();
            GameModeChange(GMC_OUT_MENU_IN);
            title_bgm_no = -1;
            if (R1_PRESSED() != 0)
            {
                battle_scr_effct[btl_wrk.stage_no] = 6;
            }
            else if (R2_PRESSED() != 0)
            {
                battle_scr_effct[btl_wrk.stage_no] = 4;
            }
            else if (L1_PRESSED() != 0)
            {
                battle_scr_effct[btl_wrk.stage_no] = 2;
            }
            else if (L2_PRESSED() != 0)
            {
                battle_scr_effct[btl_wrk.stage_no] = 3;
            }
            else
            {
                battle_scr_effct[btl_wrk.stage_no] = 1;
            }
            if (btl_wrk.stage_no == 19)
            {
                battle_scr_effct[btl_wrk.stage_no] = 0;
            }
        }
        else
        {
            if (
                DPAD_UP_PRESSED() == 1 ||
                (DPAD_UP_PRESSED() > 0x19 && (DPAD_UP_PRESSED() % 5) == 1) ||
                Ana2PadDirCnt(0) == 1 ||
                (Ana2PadDirCnt(0) > 0x19 && (Ana2PadDirCnt(0) % 5) == 1)
            )
            {
                if (btl_wrk.stage_no % 5 != 0)
                {
                    SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
                    btl_wrk.stage_no--;
                }
                else
                {
                    btl_wrk.stage_no += 4;
                    SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
                }
            }
            else
            {
                if (
                    DPAD_DOWN_PRESSED() == 1 ||
                    (DPAD_DOWN_PRESSED() > 0x19 && (DPAD_DOWN_PRESSED() % 5) == 1) ||
                    Ana2PadDirCnt(2) == 1 ||
                    (Ana2PadDirCnt(2) > 0x19 && (Ana2PadDirCnt(2) % 5) == 1)
                )
                {
                    if ((btl_wrk.stage_no + 1) % 5 != 0)
                    {
                        SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
                        btl_wrk.stage_no++;
                    }
                    else
                    {
                        btl_wrk.stage_no -= 4;
                        SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
                    }
                }
                else
                {
                    if (
                        battle_mouse == BattleMouseAction::Left || DPAD_LEFT_PRESSED() == 1 ||
                        (DPAD_LEFT_PRESSED() > 0x19 && (DPAD_LEFT_PRESSED() % 5) == 1) ||
                        Ana2PadDirCnt(3) == 1 ||
                        (Ana2PadDirCnt(3) > 0x19 && (Ana2PadDirCnt(3) % 5) == 1)
                    )
                    {
                        if (btl_wrk.stage_no >= 5)
                        {
                            SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
                            btl_wrk.stage_no -= 5;
                        }
                    }
                    else if (
                        battle_mouse == BattleMouseAction::Right || DPAD_RIGHT_PRESSED() == 1 ||
                        (DPAD_RIGHT_PRESSED() > 0x19 && (DPAD_RIGHT_PRESSED() % 5) == 1) ||
                        Ana2PadDirCnt(1) == 1 ||
                        (Ana2PadDirCnt(1) > 0x19 && (Ana2PadDirCnt(1) % 5) == 1)
                    )
                    {
                        if (btl_wrk.stage_no <= 0xe && btl_wrk.stage_no / 5 < level)
                        {
                            SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
                            btl_wrk.stage_no += 5;
                        }
                    }
                }
            }
        }
    break;
    case MS_CAMERA:
        if (!isCameraEnd())
        {
            BgFusumaYW(0x606060, 0.0f, GetCamDispAlpha(), 0x7d000);
#ifdef BUILD_EU_VERSION
            SetSprFile(MikuPan_GetHostAddress(EVENT_ADDRESS));
            SetSprFile(MikuPan_GetHostAddress(PL_STTS_PK2_ADDRESS));
            SetSprFile(MikuPan_GetHostAddress(MODE_SELECT_ADDRESS));
#else
            SetSprFile(MikuPan_GetHostAddress(MISSION_TITLE_CARD_ADDRESS));
            SetSprFile(MikuPan_GetHostAddress(PL_STTS_PK2_ADDRESS));
            SetSprFile(MikuPan_GetHostAddress(PL_MTOP_PK2_ADDRESS));
#endif
            CameraCustomMain();
        }
        else
        {
            dsp_ms.next_mode = 2;
            OutGameModeChange(OUTGAME_MODE_MODESEL);
            rtrn = 1;
        }
    break;
    case MS_PHOT:
        if (!isPhotoEnd())
        {
            BgFusumaYW(0x606060, 0.0f, GetPhtDispAlpha(), 0x7d000);
#ifdef BUILD_EU_VERSION
            SetSprFile(MikuPan_GetHostAddress(MODE_SELECT2_ADDRESS));
            SetSprFile(MikuPan_GetHostAddress(PL_STTS_PK2_ADDRESS));
            SetSprFile(MikuPan_GetHostAddress(MODE_SELECT_ADDRESS));
#else
            SetSprFile(MikuPan_GetHostAddress(PL_PHOT_PK2_ADDRESS));
            SetSprFile(MikuPan_GetHostAddress(PL_STTS_PK2_ADDRESS));
            SetSprFile(MikuPan_GetHostAddress(PL_MTOP_PK2_ADDRESS));
#endif
            IngameMenuAlbum(1);
        }
        else
        {
            dsp_ms.next_mode = 2;
            OutGameModeChange(OUTGAME_MODE_MODESEL);
            rtrn = 1;
        }
    break;
    case MS_SAVE:
        if (SavePointMenuMain(3))
        {
            dsp_ms.next_mode = MS_BATTLE_MODE;
            OutGameModeChange(OUTGAME_MODE_MODESEL);
            rtrn = 1;
        }
    break;
    }
    return rtrn;
}

void ModeSlctDspBak(u_char alp, u_char mode)
{
    int i;
    DISP_SPRT ds;

    if (alp == 0x0)
    {
        return;
    }
    
    SetSprFile(MikuPan_GetHostAddress(M_SLCT_CMN_PK2_ADDRESS));
    SetSprFile(MikuPan_GetHostAddress(M_SLCT_STY_PK2_ADDRESS));
    
    for (i = 0; i < 11; i++)
    {
        switch (mode)
        {
        case MS_MODE_START:
            CopySprDToSpr(&ds, &msl_bg_fsm[i]);
            break;
        case MS_MODE_INIT:
            CopySprDToSpr(&ds, &msl_bg_sty[i]);
            ds.r = 0x64;
            ds.g = 0x64;
            ds.b = 0x64;
            break;
        case MS_MODE_FADE_INN:
            CopySprDToSpr(&ds, &msl_bg_btl[i]);
            ds.r = 0x64;
            ds.g = 0x64;
            ds.b = 0x64;
            break;
        case MS_MODE_FILM_INN:
            CopySprDToSpr(&ds, &msl_bg_opt[i]);
            break;
        case MS_MODE_LOOP:
            CopySprDToSpr(&ds, &msl_bg_snd[i]);
            break;
        case MS_MODE_END:
            CopySprDToSpr(&ds, &msl_bg_btl[i]);
            if (0x50 < alp)
            {
                alp = 0x50;
            }
        }
        ds.alpha = alp;
        DispSprD(&ds);
    }
}

void ModeSlctDspChr(u_char alp, u_char mode)
{
    u_char dsp_rgb[11];
    u_char dsp_alp[11];
    float flsh;

    if (alp != 0x0)
    {
        flsh = SgSinf(((dsp_ms.mode_tmr % 0x3c) * 6.2831855f) / 60.0f);
        flsh = ((flsh + 1.0f) * 0.5f + 1.0f) * 0.5f;

        switch (mode)
        {
        case MS_MODE_SLCT:
            DspModeSlect(alp);
        break;
        case MS_STORY_MODE:
            DspStoryMode(alp, flsh);
        break;
        case MS_BATTLE_MODE:
            DspBattleMode(alp, flsh);
        break;
        case MS_OPTION:
            /* RmlUi owns the PC options menu. Keep the mode-select
             * background/frame, but do not draw the original PS2 option page.
             */
            //SetSprFile(MikuPan_GetHostAddress(PL_STTS_PK2_ADDRESS));
            //SetSprFile(MikuPan_GetHostAddress(PL_OPTI_PK2_ADDRESS));
            //DspOptCtrl(dsp_ms.csr[2], dsp_ms.opt_mode, alp, 0x0);
        break;
        case MS_SOUND_TEST:
            SoundTestForModeSlectDisp(alp, flsh);
        break;
        case MS_MISSION_SELECT:
            SetSprFile(MikuPan_GetHostAddress(M_SLCT_BTL_MSN_PK2_ADDRESS));
            DspMissionSelect(alp);
        }
    }
}

void DspModeSlect(u_char alp)
{
    int i;
    u_char dsp_rgb[5];
    u_char dsp_alp[5];
    
    for (i = 0; i < 5; i++)
    {
        if (i == dsp_ms.csr[0])
        {
            dsp_alp[i] = alp;
            dsp_rgb[i] = 0x80;
        }
        else
        {
            dsp_alp[i] = alp / 2;
            dsp_rgb[i] = 0x40;
        }
    };
    
    PutChrOne(TM_MS_STORY_MODE, 0, 0, dsp_rgb[0], dsp_alp[0], 0x0);
    PutChrOne(TM_MS_BATTLE_MODE, 0, 0, dsp_rgb[1], dsp_alp[1], 0x0);
    PutChrOne(TM_MS_OPTION, 0, 0, dsp_rgb[2], dsp_alp[2], 0x0);
    PutChrOne(TM_MS_SOUND_TEST, 0, 0, dsp_rgb[3], dsp_alp[3], 0x0);
    PutChrOne(TM_MS_EXIT, 0, 0, dsp_rgb[4], dsp_alp[4], 0x0);
    
    SetSprFile(MikuPan_GetHostAddress(PL_STTS_PK2_ADDRESS));
    DispCaption(3, alp);
}

void DspStoryMode(u_char alp, float flsh)
{
    int i;
    u_int dsp_rgb[11];
    u_char dsp_alp[11];

    for (i = 0; i < 5; i++)
    {
        if (i == dsp_ms.csr[1])
        {
            if (dsp_ms.side)
            {
                dsp_alp[i] = (alp * 7) / 10;
                dsp_rgb[i] = 0x595959;
            }
            else
            {
                dsp_alp[i] = alp;
                dsp_rgb[i] = 0x808080;
            }
        }
        else
        {
            if (sm_csr_info[0] <= i)
            {
                dsp_alp[i] = alp / 2;
                dsp_rgb[i] = 0x404040;
            }
            else
            {
                dsp_alp[i] = dsp_ms.unsel_col[3];
                dsp_rgb[i] =
                    dsp_ms.unsel_col[0] |
                    dsp_ms.unsel_col[1] << 8 |
                    dsp_ms.unsel_col[2] << 16;
            }
        }
    }
    
    for (i = 0; i < 3; i++)
    {
        if ((dsp_ms.side) && (i == dsp_ms.csr[1] ))
        {
            dsp_alp[(i+8)-3] = alp;
            dsp_rgb[(i+8)-3] = 0x808080;
            dsp_alp[i+8] = alp * flsh;
            dsp_rgb[i+8] = 0x808080;
            
        }
        else
        {
            if (i >= sm_csr_info[0])
            {
                dsp_alp[(i+8)-3] = alp / 2;
                dsp_rgb[(i+8)-3] = 0x404040;
                dsp_alp[i+8] = alp / 2;
                dsp_rgb[i+8] = 0x808080;
            }
            else
            {
                dsp_alp[(i+8)-3] = dsp_ms.unsel_col[3];
                dsp_rgb[(i+8)-3] = 
                    dsp_ms.unsel_col[0] |
                    dsp_ms.unsel_col[1] << 8 |
                    dsp_ms.unsel_col[2] << 16;
                dsp_alp[i+8] = dsp_ms.unsel_col[3];
                dsp_rgb[i+8] =
                    dsp_ms.unsel_col[0] |
                    dsp_ms.unsel_col[1] << 8 |
                    dsp_ms.unsel_col[2] << 16;
            }
        }
    }
    
    PutChrOneRGB(TM_SM_CHAPTER, 0, 0, dsp_rgb[0], dsp_alp[0], 0x0);
    PutChrOneRGB(TM_SM_DIFFICULTY, 0, 0, dsp_rgb[1], dsp_alp[1], 0x0);
    PutChrOneRGB(TM_SM_COSTUME, 0, 0, dsp_rgb[2], dsp_alp[2], 0x0);
    PutChrOneRGB(TM_SM_GAME_START, 0, 0, dsp_rgb[3], dsp_alp[3], 0x0);
    PutChrOneRGB(TM_SM_EXIT, 0, 0, dsp_rgb[4], dsp_alp[4], 0x0);
    PutChrOneRGB(TM_SM_PLAY_S, 0x148, 0x65, dsp_rgb[8], dsp_alp[8], 0x2);
    PutChrOneRGB(TM_SM_PLAY_S, 0x23a, 0x65, dsp_rgb[8], dsp_alp[8], 0x0);
    PutChrOneRGB(TM_SM_KAKKO_L, 0x15c, 100, dsp_rgb[8], dsp_alp[8], 0x0);
    PutChrOneRGB(TM_SM_KAKKO_R, 0x225, 100, dsp_rgb[8], dsp_alp[8], 0x0);
    
    switch (dsp_ms.sm_slct[0])
    {
    case 0:
        PutChrOneRGB(TM_SM_CONT, 0, 0, dsp_rgb[5], dsp_alp[5], 0x0);
    break;
    case 1:
        PutChrOneRGB(TM_SM_SHW0, 0, 0, dsp_rgb[5], dsp_alp[5], 0x0);
    break;
    case 2:
        PutChrOneRGB(TM_SM_SHW1, 0, 0, dsp_rgb[5], dsp_alp[5], 0x0);
    break;
    case 3:
        PutChrOneRGB(TM_SM_SHW2, 0, 0, dsp_rgb[5], dsp_alp[5], 0x0);
    break;
    case 4:
        PutChrOneRGB(TM_SM_SHW3, 0, 0, dsp_rgb[5], dsp_alp[5], 0x0);
    break;
    case MS_MODE_FILM_OUT:
        PutChrOneRGB(TM_SM_SHW4, 0, 0, dsp_rgb[5], dsp_alp[5], 0x0);
    break;
    }
    
    PutChrOneRGB(TM_SM_PLAY_S, 0x148, 0x91, dsp_rgb[9], dsp_alp[9], 0x2);
    PutChrOneRGB(TM_SM_PLAY_S, 0x23a, 0x91, dsp_rgb[9], dsp_alp[9], 0x0);
    PutChrOneRGB(TM_SM_KAKKO_L, 0x15c, 0x90, dsp_rgb[9], dsp_alp[9], 0x0);
    PutChrOneRGB(TM_SM_KAKKO_R, 0x225, 0x90, dsp_rgb[9], dsp_alp[9], 0x0);
    
    // The legacy sprite set has no FATAL glyph. A saved FATAL value stays
    // intentionally blank here; ModeSlctPad retains it for an already saved
    // profile but only RmlUi can select a new FATAL value.
    switch (dsp_ms.sm_slct[1])
    {
    case 0:
        PutChrOneRGB(TM_SM_NORMAL, 0x17e, 0x8d, dsp_rgb[6], dsp_alp[6], 0x0);
    break;
    case 1:
        PutChrOneRGB(TM_SM_NIGHTMARE, 0xfffb, 0, dsp_rgb[6], dsp_alp[6], 0x0);
    break;
    }
    
    PutChrOneRGB(TM_SM_PLAY_S, 0x148, 0xc0, dsp_rgb[10], dsp_alp[10], 0x2);
    PutChrOneRGB(TM_SM_PLAY_S, 0x23a, 0xc0, dsp_rgb[10], dsp_alp[10], 0x0);
    PutChrOneRGB(TM_SM_KAKKO_L, 0x15c, 0xbf, dsp_rgb[10], dsp_alp[10], 0x0);
    PutChrOneRGB(TM_SM_KAKKO_R, 0x225, 0xbf, dsp_rgb[10], dsp_alp[10], 0x0);

    const int costume_number = ModeSlctCostumeNumber(dsp_ms.sm_slct[2], story_xbox_appearance);
    switch (costume_number)
    {
    case 0:
        PutChrOneRGB(TM_SM_NORMAL, 0x17e, 0xbb, dsp_rgb[7], dsp_alp[7], 0x0);
    break;
    case 1:
        PutChrOneRGB(TM_SM_SPECIAL, 0xfff5, 0, dsp_rgb[7], dsp_alp[7], 0x0);
        PutChrOneRGB(TM_SM_1, 0x20f, 0xbb, dsp_rgb[7], dsp_alp[7], 0x0);
    break;
    case 2:
        PutChrOneRGB(TM_SM_SPECIAL, 0xfff5, 0, dsp_rgb[7], dsp_alp[7], 0x0);
        PutChrOneRGB(TM_SM_2, 0x20f, 0xbb, dsp_rgb[7], dsp_alp[7], 0x0);
    break;
    case 3:
        PutChrOneRGB(TM_SM_SPECIAL, 0xfff5, 0, dsp_rgb[7], dsp_alp[7], 0x0);
        PutChrOneRGB(TM_SM_3, 0x20f, 0xbb, dsp_rgb[7], dsp_alp[7], 0x0);
    break;
    default:
        PutChrOneRGB(TM_SM_SPECIAL, 0xfff5, 0, dsp_rgb[7], dsp_alp[7], 0x0);
        SetInteger3(0x23000, 0x215, 0xbf, 3, dsp_rgb[7] >> 16,
                    dsp_rgb[7] >> 8, dsp_rgb[7], dsp_alp[7], costume_number);
    break;
    }
    
    SetSprFile(MikuPan_GetHostAddress(PL_STTS_PK2_ADDRESS));
    DispCaption(3, alp);
}

void DspBattleMode(u_char alp, float flsh)
{
    int i;
    u_char dsp_rgb[9];
    u_char dsp_alp[9];

    for (i = 0; i < 6; i++)
    {
        if (i == dsp_ms.csr[1])
        {
            if (dsp_ms.side)
            {
                dsp_alp[i] = (alp * 7) / 10;
                dsp_rgb[i] = 0x59;
            }
            else
            {
                dsp_alp[i] = alp;
                dsp_rgb[i] = 0x80;
            }
        }
        else
        {
            dsp_alp[i] = alp / 2;
            dsp_rgb[i] = 0x40;
        }
    }
    
    for (i = 0; i < 1; i++)
    {
        if (dsp_ms.side && i == dsp_ms.csr[1])
        {
            dsp_alp[i+6] = alp;
            dsp_rgb[i+6] = 0x80;
            dsp_rgb[i+7] = 0x80;
            dsp_alp[i+7] = alp * flsh;
        }
        else
        {
            dsp_alp[i+6] = alp / 2;
            dsp_rgb[i+6] = 0x40;
            dsp_rgb[i+7] = 0x80;
            dsp_alp[i+7] = alp / 2;
        }
    }
    
    PutChrOne(TM_BM_COSTUME, 0, 0xffe7, dsp_rgb[0], dsp_alp[0], 0x0);
#ifdef BUILD_EU_VERSION
    // nothing to do
#else
    PutChrOne(TM_BM_CAMERA, 0, 0xffec, dsp_rgb[1], dsp_alp[1], 0x0);
#endif
    PutChrOne(TM_BM_SETTING, 0, 0xffec, dsp_rgb[1], dsp_alp[1], 0x0);
    if (MikuPan_IsJapaneseGameData())
    {
        // The Japanese Battle Mode atlas omits Album and Save.
        SetSprFile(MikuPan_GetHostAddress(PL_PSVP_PK2_ADDRESS));
        for (int row = 2; row <= 3; ++row)
        {
            auto label = BattleSavePointLabel(row);
            DISP_SPRT sprite;
            CopySprDToSpr(&sprite, &label);
            sprite.alpha = dsp_alp[row];
            sprite.r = sprite.g = sprite.b = dsp_rgb[row];
            sprite.tex1 = 0x161;
            DispSprD(&sprite);
        }
        SetSprFile(MikuPan_GetHostAddress(M_SLCT_STY_PK2_ADDRESS));
    }
    else
    {
        PutChrOne(TM_BM_PHOT, 0, 0xfff1, dsp_rgb[2], dsp_alp[2], 0x0);
        PutChrOne(TM_BM_SAVE, 0, 0xfff6, dsp_rgb[3], dsp_alp[3], 0x0);
    }
    
    PutChrOne(TM_BM_MISSION_SELECT, 0, 0xfffb, dsp_rgb[4], dsp_alp[4], 0x0);
    PutChrOne(TM_BM_EXIT, 0, 0, dsp_rgb[5], dsp_alp[5], 0x0);
    PutChrOne(TM_BM_PLAY_S, 0x13a, 99, dsp_rgb[7], dsp_alp[7], 0x2);
    PutChrOne(TM_BM_PLAY_S, 0x248, 99, dsp_rgb[7], dsp_alp[7], 0x0);
    PutChrOne(TM_BM_KAKKO_L, 0x150, 0x62, dsp_rgb[7], dsp_alp[7], 0x0);
    PutChrOne(TM_BM_KAKKO_R, 0x230, 0x62, dsp_rgb[7], dsp_alp[7], 0x0);

    const int costume_number = ModeSlctCostumeNumber(dsp_ms.bm_slct[0], battle_xbox_appearance);
    const float opacity = (dsp_rgb[6] * dsp_alp[6]) / (128.0f * 128.0f);
    if (!MikuPan_RmlModeSelectShowBattleCostume(costume_number, opacity))
    {
        if (costume_number == 0)
        {
            PutChrOne(TM_BM_NORMAL, 0x17b, 0x5f, dsp_rgb[6], dsp_alp[6], 0x0);
        }
        else
        {
            PutChrOne(TM_BM_SPECIAL, 0xfff2, 0xffd2, dsp_rgb[6], dsp_alp[6], 0x0);
            if (costume_number <= 3)
            {
                PutChrOne(TM_BM_1 + costume_number - 1, 0x20c, 0x5f, dsp_rgb[6], dsp_alp[6], 0x0);
            }
            else
            {
                SetInteger3(0x23000, 0x212, 0x62, 3, dsp_rgb[6], dsp_rgb[6],
                            dsp_rgb[6], dsp_alp[6], costume_number);
            }
        }
    }
    
    SetSprFile(MikuPan_GetHostAddress(PL_STTS_PK2_ADDRESS));
    DispCaption(3, alp);
}

// static u_char csr_alpha = 0;
// static u_char csr_brink = 1;
void DspMissionSelect(u_char alp)
{
    int i;
    int ene_no;
    int msn_no;
    int rank;
    int no;
    int page_base_no;
    static u_char csr_alpha = 0;
    static u_char csr_brink = 1;
    int level;
    
    page_base_no = btl_wrk.stage_no;
    no = (page_base_no / 5) * 5;
    
    level = CheckClearStage();
    
    PutChrOne(TM_NS_MN_BT_BS, 0, 0, 0x80, alp, 0x0);
    PutChrOne(TM_NS_RANK, 0, 0, 0x80, alp, 0x0);

    for (i = 0; i <= 4; i++)
    {
        PutChrOne(TM_NS_CHK_BOX, 0, i * 0x28, 0x80, alp, 0);
    }
    
    for (i = 0; i <= 4; i++)
    {
        if (stage_wrk[no + i].rank)
        {
            PutChrOne(TM_NS_CHK_RED, 0, i * 0x28, 0x80, alp, 0x0);
        }
    }
    
    if (csr_brink)
    {
        csr_alpha++;
        if (csr_alpha > 100)
        {
            csr_brink = 0;
        }
    }
    else
    {
        csr_alpha--;
        if (csr_alpha < 0x14)
        {
            csr_brink = 1;
        }
    }
    // iVar8 = (btl_wrk.stage_no % 5) * 0x28;
    SetSquareS(0x25000, -240.0f, (page_base_no % 5) * 0x28 -0x5e, 196.0f, (page_base_no % 5) * 0x28 - 0x40, 0x8c, 0x80, 0x3c, csr_alpha);

    if (page_base_no > 4)
    {
        PutChrOne(TM_NS_NEXT_TRI, 0x17, 0xcb, 0x80, alp, 0x0);
    }
    
    if ((page_base_no < 0xf) && (no / 5 < level))
    {
        PutChrOne(TM_NS_NEXT_TRI, 0x24b, 0xcb, 0x80, alp, 0x2);
    }
    
    for (i = 0; i < 5; i++)
    {
        PutStringYW(0x2e, 0xa, 0x55, i * 0x28 + 0x85, 0x808080, alp, 0x23000, 0x0);
        PutNumberYW(0x3, no + i + 1, 0xcc, i * 0x28 + 0x85, 1.0, 1.0, 0x808080, alp, 0x23000, 2, 1);
        PutNumberYW(0x3, stage_wrk[no + i].best_time / 0xe10, 0x104, i * 0x28 + 0x85, 1.0, 1.0, 0x808080, alp, 0x23000, 1, 1);
        PutStringYW(0x2e, 0xb, 0x111, i * 0x28 + 0x85, 0x808080, alp, 0x23000, 0x0);
        PutNumberYW(0x3, (stage_wrk[no + i].best_time / 0x3c) % 0x3c, 0x11f, i * 0x28 + 0x85, 1.0, 1.0, 0x808080, alp, 0x23000, 2, 1);
        PutStringYW(0x2e, 0xb, 0x13e, i * 0x28 + 0x85, 0x808080, alp, 0x23000, 0x0);
        PutNumberYW(0x3, ((stage_wrk[no + i].best_time * 100) / 0x3c) % 100, 0x14a, i * 0x28 + 0x85, 1.0, 1.0, 0x808080, alp, 0x23000, 2, 1);
        PutNumberYW(0x3, stage_wrk[no + i].best_shot, 0x193, i * 0x28 + 0x85, 1.0, 1.0, 0x808080, alp, 0x23000, 4, 0);
        PutStringYW(0x2e, 0xc, 0x1d4, i * 0x28 + 0x85, 0x808080, alp, 0x23000, 0x0);

        rank = stage_wrk[no + i].rank;
        if ((rank ^ 1) == 0)
        {
            rank = 2;
        }
        
        switch (rank)
        {
        case 0:
        break;
        case 1:
            PutChrOne(TM_NS_E, 0, i * 0x28, 0x80, alp, 0x0);
        break;
        case 2:
            PutChrOne(TM_NS_D, 0, i * 0x28, 0x80, alp, 0x0);
        break;
        case 3:
            PutChrOne(TM_NS_C, 0, i * 0x28, 0x80, alp, 0x0);
        break;
        case 4:
            PutChrOne(TM_NS_B, 0, i * 0x28, 0x80, alp, 0x0);
        break;
        case MS_MODE_FILM_OUT:
            PutChrOne(TM_NS_A, 0, i * 0x28, 0x80, alp, 0x0);
        break;
        case MS_MODE_FADE_OUT:
            PutChrOne(TM_NS_S, 0, i * 0x28, 0x80, alp, 0x0);
        break;
        }
    }

    for (i = 0; i <= 2; i++)
    {
         ene_no = stage_dat[btl_wrk.stage_no].ene_no[i];
         msn_no = stage_dat[btl_wrk.stage_no].map_no;

        if (ene_no == 0xff)
        {
            break;
        }
                
        if (ene_no == 7 && msn_no == 3)
        {
            PutRayName(2, 1, 3, 0x50, i * 0x18 + 0x165, 0x808080, alp);
        }
        else
        {
            PutRayName(1, ene_no, msn_no, 0x50, i * 0x18 + 0x165, 0x808080, alp);
        }
    }

    SetSprFile(MikuPan_GetHostAddress(PL_STTS_PK2_ADDRESS));
    DispCaption(4, alp);
}

CLEAR_BONUS cribo = {0, 0};

void PutChrOne(u_short chr, short int px, short int py, u_char rgb, u_char alp, u_char flp)
{
    DISP_SPRT ds;

    CopySprDToSpr(&ds, &msel_sprt[chr]);

    ds.x += px;
    ds.y += py;
    ds.alpha = alp;
    ds.r = rgb;
    ds.g = rgb;
    ds.b = rgb;
    ds.tex1 = 0x161;

    switch(flp)
    {
    case 1:
        ds.att |= 1;
    break;
    case 2:
        ds.att |= 2;
    break;
    case 3:
        ds.att |= 3;
    break;
    }
    
    DispSprD(&ds);
}

void PutChrOneRGB(u_short chr, short int px, short int py, u_int rgb, u_char alp, u_char flp)
{
    DISP_SPRT ds;

    u_char r = rgb;
    u_char g = rgb >> 8;
    u_char b = rgb >> 16;
    
    CopySprDToSpr(&ds, &msel_sprt[chr]);

    ds.x += px;
    ds.y += py;
    ds.alpha = alp;
    ds.r = r;
    ds.g = g;
    ds.b = b;
    ds.tex1 = 0x161;
    
    switch(flp)
    {
    case 1:
        ds.att |= 1;
    break;
    case 2:
        ds.att |= 2;
    break;
    case 3:
        ds.att |= 3;
    break;
    }

    DispSprD(&ds);
}

void ModeSlctDspFlm(u_char per, u_char alp, u_char mode, u_char hide_title)
{
    short int mx;
    DISP_SPRT ds;

    if (alp == 0)
    {
        return;
    }

    mx = ((100 - per) * 0x1f9) / 100.0f;

    FilmCutter(TM_FLM_OBI, -mx, 0, 0x59, 0x80, alp);

    if (hide_title == 0)
    {
        switch (mode)
        {
        case 0:
            FilmCutter(TM_FLM_M_SLCT, -mx, 0, 0x59, 0x80, alp);
        break;
        case 1:
            FilmCutter(TM_FLM_S_MODE, -mx, 0, 0x59, 0x80, alp);
        break;
        case MS_MODE_FADE_INN:
            FilmCutter(TM_FLM_B_MODE, -mx, 0, 0x59, 0x80, alp);
        break;
        case MS_MODE_FILM_INN:
            FilmCutter(TM_FLM_OPTION, -mx, 0, 0x59, 0x80, alp);
        break;
        case MS_MODE_LOOP:
            FilmCutter(TM_FLM_S_TEST, -mx, 0, 0x59, 0x80, alp);
        break;
        case MS_MODE_END:
            FilmCutter(TM_FLM_MSN_SL, -mx, 0, 0x59, 0x80, alp);
        break;
        }
    }

    PutChrOne(7, 0, 0, 0x80, alp, 0x0);
}

void FilmCutter(u_short chr, short int px, short int py, short int ex, u_char rgb, u_char alp)
{
    short int cut;
    DISP_SPRT ds;
    
    CopySprDToSpr(&ds, &msel_sprt[chr]);
    
    cut = 0;
    
    if (ds.x + px < ex)
    {
        cut = ex - (ds.x + px);
        px = ex - ds.x;
        if (ds.w < cut)
        {
            cut = ds.w;
        }
    }
    
    ds.x += px;
    ds.y += py;
    ds.u += cut;
    ds.w -= cut;
    ds.alpha = alp;
    ds.r = rgb;
    ds.g = rgb;
    ds.b = rgb;
    ds.tex1 = 0x161;
    
    DispSprD(&ds);
}

void ModeSlctDspWin(u_char alp)
{
    DISP_SPRT ds;
    
    if (alp != 0x0)
    {
        DrawMessageBox(0x19000, 24.0f, 340.0f, 593.0f, 84.0f, alp);
    }
}

void MsLoadCtrl(u_char mode)
{    
    switch(mode)
    {
    case MS_MODE_SLCT:
        ms_load_id = LoadReq(EFF001_PK2, EFFECT_ADDRESS);
#ifdef BUILD_EU_VERSION
        ms_load_id = LoadReqLanguage(M_SLCT_FSM_E_PK2,0xcc0470);
#else
        ms_load_id = LoadReq(M_SLCT_FSM_PK2,M_SLCT_STY_PK2_ADDRESS);
#endif
    break;
    case MS_STORY_MODE:
        ingame_wrk.game = 0;
#ifdef BUILD_EU_VERSION
        ms_load_id = LoadReqLanguage(M_SLCT_STY_E_PK2, 0xcc0470);
#else
        ms_load_id = LoadReq(M_SLCT_STY_PK2, M_SLCT_STY_PK2_ADDRESS);
#endif
        if (ingame_wrk.difficult != 0x0)
        {
            dsp_ms.sm_slct[1] = ModeSlctStoryDifficultyFromIngame();
        }
        
    break;
    case MS_BATTLE_MODE:
        ingame_wrk.game = 1;
#ifdef BUILD_EU_VERSION
        ms_load_id = LoadReqLanguage(M_SLCT_BTL_E_PK2, 0xcc0470);
        ms_load_id = LoadReqLanguage(M_SLCT_BTL_CHR_E_PK2, 0xd4a850);
#else
        ms_load_id = LoadReq(M_SLCT_BTL_PK2, M_SLCT_STY_PK2_ADDRESS);
        ms_load_id = LoadReq(M_SLCT_BTL_CHR_PK2, M_SLCT_BTL_CHR_PK2_ADDRESS);
        if (MikuPan_IsJapaneseGameData())
            ms_load_id = LoadReq(PL_PSVP_PK2, PL_PSVP_PK2_ADDRESS);
#endif
        
    break;
    case MS_OPTION:
#ifdef BUILD_EU_VERSION
        ms_load_id = LoadReqLanguage(M_SLCT_OPT_E_PK2, 0xcc0470);
        ms_load_id = LoadReqLanguage(PL_OPTI_E_PK2, 0xddc430);
        ms_load_id = LoadReqLanguage(PL_STTS_E_PK2, 0x1ce0000);
#else
        ms_load_id = LoadReq(M_SLCT_OPT_PK2, M_SLCT_STY_PK2_ADDRESS);
        ms_load_id = LoadReq(PL_OPTI_PK2, PL_OPTI_PK2_ADDRESS);
        ms_load_id = LoadReq(PL_STTS_PK2, PL_STTS_PK2_ADDRESS);
#endif
        break;
    case MS_SOUND_TEST:
#ifdef BUILD_EU_VERSION
        ms_load_id = LoadReqLanguage(M_SLCT_SND_E_PK2, 0xcc0470);
#else
        ms_load_id = LoadReq(M_SLCT_SND_PK2, M_SLCT_STY_PK2_ADDRESS);
#endif
    break;
    case MS_MISSION_SELECT:
#ifdef BUILD_EU_VERSION
        if (cmn_tex_load == 0)
        {
            ms_load_id = LoadReqLanguage(M_SLCT_BTL_E_PK2, 0xcc0470);
        }        
        ms_load_id = LoadReqLanguage(M_SLCT_BTL_MSN_E_PK2, 0xdcb100);
#else
        if (cmn_tex_load == 0)
        {
            ms_load_id = LoadReq(M_SLCT_BTL_PK2, M_SLCT_STY_PK2_ADDRESS);
        }        
        ms_load_id = LoadReq(M_SLCT_BTL_MSN_PK2, M_SLCT_BTL_MSN_PK2_ADDRESS);
#endif
    break;
    case MS_CAMERA:
        CameraCustomInit();
        OutGameInitCamera();
#ifdef BUILD_EU_VERSION
        ms_load_id = LoadReq(PL_BGBG_PK2, 0x1cfefc0);
        ms_load_id = LoadReqLanguage(PL_MTOP_E_PK2, 0x1d10000);
        ms_load_id = LoadReqLanguage(PL_STTS_E_PK2, 0x1ce0000);
        ms_load_id = LoadReqLanguage(PL_CAME_E_PK2, 0x1e90000);
#else
        ms_load_id = LoadReq(PL_BGBG_PK2, PL_BGBG_PK2_ADDRESS);
        ms_load_id = LoadReq(PL_MTOP_PK2, PL_MTOP_PK2_ADDRESS);
        ms_load_id = LoadReq(PL_STTS_PK2, PL_STTS_PK2_ADDRESS);
        ms_load_id = LoadReq(PL_CAME_PK2, MISSION_TITLE_CARD_ADDRESS);
#endif
    break;
    case MS_PHOT:
#ifdef BUILD_EU_VERSION
        ms_load_id = LoadReq(PL_BGBG_PK2, 0x1cfefc0);
        ms_load_id = LoadReqLanguage(PL_MTOP_E_PK2, 0x1d10000);
        ms_load_id = LoadReqLanguage(PL_STTS_E_PK2, 0x1ce0000);
        ms_load_id = LoadReqLanguage(PL_PHOT_E_PK2, 0x1d51db0);
#else
        ms_load_id = LoadReq(PL_BGBG_PK2, PL_BGBG_PK2_ADDRESS);
        ms_load_id = LoadReq(PL_MTOP_PK2, PL_MTOP_PK2_ADDRESS);
        ms_load_id = LoadReq(PL_STTS_PK2, PL_STTS_PK2_ADDRESS);
        ms_load_id = LoadReq(PL_PHOT_PK2, PL_PHOT_PK2_ADDRESS);
#endif
        StartAlbumModeInit();
        OutGameInitPhoto();
    break;
    case MS_SAVE:
        motInitMsn();
#ifdef BUILD_EU_VERSION
        ms_load_id = LoadReq(PL_BGBG_PK2, 0x1cfefc0);
#else
        ms_load_id = LoadReq(PL_BGBG_PK2, PL_BGBG_PK2_ADDRESS);
#endif
        BtlModSaveInit();
    break;
    }
}

void TitleModeEnd()
{
    dsp_ms.main_step = MS_MODE_START;
    dsp_ms.flm_alp = 0;
    dsp_ms.win_alp = 0;
    dsp_ms.bak_alp = 0;
    dsp_ms.chr_alp = 0;
    dsp_ms.flm_lng = 0;
    
    if (dsp_ms.next_mode == MS_EXIT)
    {
        title_wrk.mode = TITLE_INIT_FROM_IN_BGMREQ;
    }
    else if (dsp_ms.next_mode == MS_BREAK)
    {
        outgame_wrk.mode = OUTGAME_MODE_TITLE;
    }
    else
    {
        dsp_ms.now_mode = dsp_ms.next_mode;
    }
    
    cmn_tex_load = 0;
}

void ChangeModeSel(int mode)
{
    dsp_ms.next_mode = mode;
    dsp_ms.now_mode = dsp_ms.next_mode;
    OutGameModeChange(OUTGAME_MODE_MODESEL);
}

void BattleModeExit()
{
    ChangeModeSel(MS_BATTLE_MODE);
}

void BattleModeNext()
{
    ChangeModeSel(MS_MISSION_SELECT);
}

int CheckClearStage()
{
    int i;
    int j;
    
    for (i = 0; i < 4; i++)
    {
        for (j = 0; j < 5; j++)
        {
            if (stage_wrk[i*5+j].rank == 0)
            {
                break;
            }
        }
        
        if (j != 5)
        {
            break;
        }
    }
    
    return i;
}

void ModeSlctDspMsg(u_char alp, u_char mode)
{
    switch (mode)
    {
    case MS_MODE_START:
        PutStringYW(IGMSG_MODE_SLCT, dsp_ms.csr[0], 0x50, 0x165, 0x808080, alp, 0x1000, 0x0);
    break;
    case MS_MODE_INIT:
        PutStringYW(IGMSG_MODE_SLCT, dsp_ms.csr[1] + 0x5, 0x50, 0x165, 0x808080, alp, 0x1000, 0x0);
    break;
    case MS_MODE_FADE_INN:
        if (MikuPan_IsJapaneseGameData())
        {
            constexpr u_char messages[][2] = {
                {IGMSG_MODE_SLCT, 10},   // Costume
                {IGMSG_MODE_SLCT, 11},   // Camera
                {IGMSG_MENU_MSG, 11},    // Album
                {IGMSG_PRE_SV_MSG, 8},   // Save
                {IGMSG_MODE_SLCT, 12},   // Mission Select
                {IGMSG_MODE_SLCT, 13},   // Exit
            };
            const auto& message = messages[dsp_ms.csr[1]];
            PutStringYW(message[0], message[1], 0x50, 0x165, 0x808080, alp, 0x1000, 0);
        }
        else
        {
            PutStringYW(IGMSG_MODE_SLCT, dsp_ms.csr[1] + 0xa, 0x50, 0x165, 0x808080, alp, 0x1000, 0);
        }
    break;
    }
}

void SetCsrInfoStoryMode()
{
    sm_csr_info[0] = 2;
    sm_csr_info[1] = static_cast<u_char>(MikuPan_CheatCostumeLimit());
    dsp_ms.csr[1] = 2;
    
    if ((cribo.clear_info & 1) || mode_slct_cheat_new_game_plus
        || ModeSlctCompletedStoryClear())
    {
        dsp_ms.csr[1] = 0;
        sm_csr_info[0] = 0;
    }
    else
    {
        if (CheckClearAll() != 0)
        {
            dsp_ms.csr[1] = 1;
            sm_csr_info[0] = 1;
        }
    }
}

#ifdef BUILD_EU_VERSION
void SetCsrInfoBattleMode()
{
    sm_csr_info[1] = static_cast<u_char>(MikuPan_CheatCostumeLimit());
}
#endif
