#include "typedefs.h"
#include "common.h"
#include "enums.h"
#include "main.h"
#include <string.h>
#include "main/glob.h"
#include "main/gamemain.h"
#include "outgame/title.h"
#include "os/system.h"
#include "os/eeiop/eeiop.h"
#include "os/eeiop/eese.h"
#include "graphics/mov/movie.h"
#include "graphics/graph2d/tim2_new.h"
#include "graphics/graph2d/g2d_main.h"
#include "graphics/graph2d/effect_ene.h"
#include "graphics/graph3d/sgdma.h"
#include "graphics/graph3d/gra3d.h"
#include "ingame/info/inf_disp.h"
#include "os/eeiop/adpcm/ea_cmd.h"
#include "mikupan/rendering/mikupan_baked_texture.h"
#include "mikupan/rendering/mikupan_renderer.h"
#include "mikupan/rendering/mikupan_font_textures.h"

#define SDL_MAIN_USE_CALLBACKS 1  /* use the callbacks instead of main() */
#include "iop/adpcm/iopadpcm.h"
#include "iop/iopmain.h"
#include "mikupan/io/mikupan_controller.h"
#include "mikupan/io/mikupan_finder_gyro.h"
#include "mikupan/io/mikupan_file_c.h"
#include "mikupan/ui/mikupan_ui.h"
#ifdef _WIN32
#include "mikupan/mikupan_i18n.h"
#include "mikupan/xbox/mikupan_xbox_armored_action.h"
#include "mikupan/xbox/mikupan_xbox_armored_assets.h"
#include "mikupan/xbox/mikupan_xbox_character_texture_build.h"
#include "mikupan/xbox/mikupan_xbox_character_runtime_models.h"
#include "mikupan/xbox/mikupan_xbox_character_scene_source.h"
#include "mikupan/xbox/mikupan_xbox_component_import.h"
#include "mikupan/xbox/mikupan_xbox_ending.h"
#include "mikupan/xbox/mikupan_xbox_gallery_assets.h"
#include "mikupan/xbox/mikupan_xbox_ghost.h"
#include "mikupan/xbox/mikupan_xbox_import.h"
#include "mikupan/xbox/mikupan_xbox_items.h"
#include "mikupan/xbox/mikupan_xbox_player.h"
#include "mikupan/xbox/mikupan_xbox_scene.h"
#include "mikupan/xbox/mikupan_xbox_texture.h"
#endif
#include "os/eeiop/se_cmd.h"
#ifdef _WIN32
#include "mikupan/io/mikupan_disc_import.h"
#endif

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <filesystem>
#include <string>
#include <mikupan/mikupan_memory.h>
#include <sce/libpad.h>
#include <mikupan/mikupan_framelimiter.h>

static int mikupan_game_initialized = 0;
#ifndef _WIN32
static int mikupan_missing_data_prompted = 0;
#endif
static char mikupan_missing_data_file[256] = "";
#ifdef _WIN32
static bool mikupan_import_only = false;
#endif
MikuPan_FrameLimiter frame_limiter;

static int MikuPan_TryInitializeGame(void)
{
    char missing_file[sizeof(mikupan_missing_data_file)] = "";

    if (mikupan_game_initialized)
    {
        return 1;
    }

    if (!MikuPan_HasRequiredDataFiles(missing_file, sizeof(missing_file)))
    {
        if (strcmp(mikupan_missing_data_file, missing_file) != 0)
        {
            strncpy(mikupan_missing_data_file, missing_file,
                    sizeof(mikupan_missing_data_file) - 1);
            mikupan_missing_data_file[sizeof(mikupan_missing_data_file) - 1] =
                '\0';
#ifndef _WIN32
            mikupan_missing_data_prompted = 0;
#endif
        }

#ifndef _WIN32
        if (!mikupan_missing_data_prompted)
        {
            MikuPan_RequestDataFolderSelection(mikupan_missing_data_file);
            mikupan_missing_data_prompted = 1;
        }
#endif

        return 0;
    }

    mikupan_missing_data_file[0] = '\0';
#ifndef _WIN32
    mikupan_missing_data_prompted = 0;
#endif

    /// Model and 2D textures come from the texture pack, baked from the
    /// user's data on first launch.
    if (!MikuPan_BakedTexture_Prepare())
    {
        return 0;
    }

    MikuPanFonts::Prepare();
    if (MikuPan_IsJapaneseGameData())
    {
        MikuPan_ApplyJapaneseMenuSpriteLayout();
    }

#ifdef _WIN32
    // Xbox data is optional. Discover it only for the verified Japanese PS2 build.
    if (MikuPan_IsJapaneseGameData())
    {
        MikuPan::Xbox::GalleryImportResult gallery_import =
            MikuPan::Xbox::GalleryImportResult::WriteFailed;
        MikuPan::Xbox::ClearJustKillSprites();
        const char* base = SDL_GetBasePath();
        if (base != nullptr)
        {
            const std::filesystem::path base_path = std::u8string(
                reinterpret_cast<const char8_t*>(base));
            const std::filesystem::path binary = base_path / "binary";
            MikuPan::Xbox::PrepareEndingAssets(binary);
            MikuPan::Xbox::PrepareArmoredDamageSource(binary);
            std::string armored_action_error;
            const auto armored_action =
                MikuPan::Xbox::PrepareArmoredActionSource(binary, &armored_action_error);
            if (armored_action == MikuPan::Xbox::ComponentImportResult::InvalidSource ||
                armored_action == MikuPan::Xbox::ComponentImportResult::WriteFailed)
                SDL_Log("Japanese Xbox armored action data is unavailable: %s",
                        armored_action_error.c_str());
            MikuPanXbox::PrepareGhostSources(binary);
            MikuPanXbox::PrepareXboxMapItems(binary);
            const auto character_sources = MikuPan::Xbox::PrepareCharacterModelSources(
                binary, binary / ".mikupan-xbox" / "character-model-source-v1");
            if (character_sources == MikuPan::Xbox::ComponentImportResult::Imported)
            {
                SDL_Log("%s", MikuPan_Translate(
                                  "Imported Japanese Xbox character model source files."));
            }
            else if (character_sources == MikuPan::Xbox::ComponentImportResult::InvalidSource)
            {
                SDL_Log("%s", MikuPan_Translate(
                                  "Japanese Xbox character model files are incomplete or invalid. The PlayStation 2 game can still run."));
            }
            else if (character_sources == MikuPan::Xbox::ComponentImportResult::WriteFailed)
            {
                SDL_Log("%s", MikuPan_Translate(
                                  "Could not prepare Japanese Xbox character model files. The PlayStation 2 game can still run."));
            }
            std::string texture_error;
            const auto texture_result = MikuPan::Xbox::PrepareCharacterTextureRuntimeCache(
                binary, nullptr, &texture_error);
            if (texture_result == MikuPan::Xbox::CharacterTextureBuildResult::InvalidSource ||
                texture_result == MikuPan::Xbox::CharacterTextureBuildResult::WriteFailed)
                SDL_Log("Japanese Xbox character textures are unavailable: %s", texture_error.c_str());
            if ((character_sources == MikuPan::Xbox::ComponentImportResult::Imported ||
                 character_sources == MikuPan::Xbox::ComponentImportResult::Cached) &&
                (texture_result == MikuPan::Xbox::CharacterTextureBuildResult::Built ||
                 texture_result == MikuPan::Xbox::CharacterTextureBuildResult::Cached))
            {
                std::string model_error;
                if (MikuPan::Xbox::PrepareRuntimeCharacterModels(binary, model_error))
                {
                    SDL_Log("Prepared Japanese Xbox character and armored warrior models from local sources.");
                    std::string scene_error;
                    const auto scenes = MikuPan::Xbox::PrepareMikuSceneMimeSources(binary, &scene_error);
                    if (MikuPan::Xbox::MikuSceneMimeSourcesPrepared())
                        SDL_Log("Prepared %zu Japanese Xbox character scene groups from local sources.",
                                MikuPan::Xbox::PreparedMikuSceneMimeGroupCount());
                    else if (scenes == MikuPan::Xbox::ComponentImportResult::InvalidSource ||
                             scenes == MikuPan::Xbox::ComponentImportResult::WriteFailed)
                        SDL_Log("Japanese Xbox character scene data is unavailable: %s", scene_error.c_str());
                }
                else
                    SDL_Log("Japanese Xbox model conversion failed: %s", model_error.c_str());
            }
            gallery_import = MikuPan::Xbox::PrepareGalleryAssets(
                binary, binary / std::filesystem::path(MikuPan::Xbox::GalleryCacheRelativePath));

            const std::filesystem::path just_kill_cache =
                binary / std::filesystem::path(
                             MikuPan::Xbox::JustKillSourceCacheRelativePath);
            const auto just_kill_import =
                MikuPan::Xbox::PrepareJustKillSpriteSource(binary, just_kill_cache);
            if (just_kill_import == MikuPan::Xbox::ComponentImportResult::Imported ||
                just_kill_import == MikuPan::Xbox::ComponentImportResult::Cached)
            {
                const auto just_kill_source =
                    MikuPan::Xbox::ReadJustKillSpriteSource(binary, just_kill_cache);
                if (!just_kill_source ||
                    !MikuPan::Xbox::SetJustKillSpriteSource(*just_kill_source))
                {
                    SDL_Log("Japanese Xbox Just Kill sprite source is not decodable.");
                }
            }
        }

        switch (gallery_import)
        {
            case MikuPan::Xbox::GalleryImportResult::Imported:
                SDL_Log("%s", MikuPan_Translate("Imported Japanese Xbox gallery assets."));
                break;
            case MikuPan::Xbox::GalleryImportResult::InvalidSource:
                SDL_Log("%s", MikuPan_Translate(
                                  "Japanese Xbox data is invalid. The PlayStation 2 game can still run."));
                break;
            case MikuPan::Xbox::GalleryImportResult::WriteFailed:
                SDL_Log("%s", MikuPan_Translate(
                                  "Could not prepare Japanese Xbox gallery assets. The PlayStation 2 game can still run."));
                break;
            case MikuPan::Xbox::GalleryImportResult::NoSource:
            case MikuPan::Xbox::GalleryImportResult::Cached:
                break;
        }
    }
#endif

    /// GAME LOGIC ///
    InitSystem();
    InitGameFirst();
    mikupan_game_initialized = 1;
    return 1;
}

SDL_AppResult SDL_AppInit(void **appstate, int argc, char *argv[])
{
#ifdef _WIN32
    if (argc > 1 && SDL_strcmp(argv[1], "--import-iso") == 0)
    {
        mikupan_import_only = true;
        const char *base = SDL_GetBasePath();
        if (argc != 3 || !base)
            return SDL_APP_FAILURE;
        std::string error;
        if (!MikuPan_ImportDiscIso(std::filesystem::u8path(argv[2]),
                                   std::filesystem::u8path(base) / "binary", error))
        {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "%s", error.c_str());
            return SDL_APP_FAILURE;
        }
        return SDL_APP_SUCCESS;
    }
#endif
    SDL_AppResult result = MikuPan_Init();
    if (result != SDL_APP_CONTINUE)
    {
        return result;
    }

    MikuPan_InitPs2Memory();

    MikuPan_TryInitializeGame();

    MikuPan_FrameLimiter_Init(&frame_limiter, 60.0f);

    return result;
}

SDL_AppResult SDL_AppEvent(void *appstate, SDL_Event *event)
{
    if (event->type == SDL_EVENT_QUIT)
    {
        return SDL_APP_SUCCESS;  /* end the program, reporting success to the OS. */
    }

    if (event->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED)
    {
        MikuPan_UpdateWindowSize(event->window.data1, event->window.data2);
    }

    if ((event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat)
        || event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)
    {
        TitleHandlePressInput();
    }

    if (event->type == SDL_EVENT_GAMEPAD_REMOVED)
    {
        scePadPortOpen(0, 0 ,0);
    }

    if (event->type == SDL_EVENT_GAMEPAD_ADDED)
    {
        scePadPortOpen(0, 0 ,0);
    }

    MikuPan_ControllerProcessEvent(event);
    MikuPan_ProcessEventUi(event);

    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void *appstate)
{
#ifndef _WIN32
    MikuPan_ServiceMissingDataFolderDialog();
#endif

    MikuPan_Clear();
    MikuPan_StartFrameUi();
    MikuPan_LegacyMouseBeginFrame();
    MikuPan_FinderGyroBeginFrame();

    if (!mikupan_game_initialized)
    {
        MikuPan_TryInitializeGame();
        if (!mikupan_game_initialized)
        {
            if (MikuPan_BakedTexture_GetState() == MIKUPAN_BAKE_RUNNING
                || MikuPan_BakedTexture_GetState() == MIKUPAN_BAKE_FAILED)
            {
                MikuPan_DrawTextureBakeUi();
            }
            else
            {
                MikuPan_DrawMissingDataUi(mikupan_missing_data_file);
            }

            MikuPan_EndFrame();
            return SDL_APP_CONTINUE;
        }
    }
    
    bool wait_for_swapchain = true;
    if (!SoftResetChk())
    {
        if (!PlayMpegEvent())
        {
            EiMain();
            const bool active_gameplay = sys_wrk.game_mode == GAME_MODE_INGAME
                && ingame_wrk.mode == INGAME_MODE_NOMAL
                && !(ingame_wrk.stts & INGAME_STTS_GAMEPLAY_LOCK);
            GameMain();
            if (active_gameplay && sys_wrk.game_mode == GAME_MODE_INGAME
                && ingame_wrk.mode == INGAME_MODE_NOMAL
                && !(ingame_wrk.stts & INGAME_STTS_GAMEPLAY_LOCK))
            {
                wait_for_swapchain = false;
            }
            CheckDMATrans();
            sceGsSyncPath(0, 0);
            vfunc();
            DrawAll2DMes_P2();
            FlushModel(1);
            ClearTextureCache();
            SeCtrlMain();
        }
        else
        {
            /// Empty the packets for 2D stuff otherwise it crashes
            DrawAll2DMes_P2();
        }
    }
    else
    {
        InitGameFirst();
    }

    /* Resolve finder mouse-look capture once per frame. Runs unconditionally so
     * the cursor is released whenever this frame did not request aiming (movie,
     * menu, soft reset, etc.). */
    MikuPan_FinderMouseUpdate();

    MikuPan_EndFrame(wait_for_swapchain);

    MikuPan_FrameLimiter_Wait(&frame_limiter);

    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void *appstate, SDL_AppResult result)
{
#ifdef _WIN32
    if (mikupan_import_only)
        return;
#endif
    if (mikupan_game_initialized)
    {
        IopShutDown();
    }

    if (result == SDL_APP_SUCCESS)
    {
        MikuPan_ShutDownUi();
    }

    MikuPan_ReleaseJustKillHudTextures();
    EneDmgReleaseArmoredTexture();
#ifdef _WIN32
    MikuPan::Xbox::ResetPreparedMikuScenes();
    MikuPan::Xbox::ReleasePreparedMiku();
    MikuPan::Xbox::ReleaseCharacterTextures();
#endif
    MikuPan_BakedTexture_Shutdown();
    MikuPan_Shutdown();
}

void InitGameFirst()
{
    sys_wrk.reset = 0;
    gra3dInitFirst();
    gra2dInitBG();
    MovieInitWrk();
    realtime_scene_flg = 0;
    sys_wrk.game_mode = GAME_MODE_INIT;
    outgame_wrk.mode = OUTGAME_MODE_INIT;
    outgame_wrk.mode_next = OUTGAME_MODE_TITLE;
    memset(&ingame_wrk, 0, sizeof(INGAME_WRK));
    sys_wrk.sreset_ng = 0;
    opening_movie_type = 0;
}

void CallSoftReset()
{
    int lcount = 0;

    SeStopAll();
    InitSe();
    SetIopCmdSm(IC_SE_INIT, 0, 0, 0);
    EAdpcmCmdStop(0, 0, 0);

    sys_wrk.reset = 0;

    SetSysBackColor(0, 0, 0);

    scene_bg_color = 0;

    while (1)
    {
        EiMain();

        if (EAGetRetStat() == ADPCM_STAT_FULL_STOP || EAGetRetStat() == ADPCM_STAT_LOOPEND_STOP)
        {
            EAdpcmCmdInit(1);
            break;
        }

        lcount++;

        if (lcount > 30)
        {
            EAdpcmCmdStop(0, 0, 0);
            lcount = 0;
        }

        vfunc();
    }
}

int SoftResetChk()
{
    if (
        L1_PRESSED() && L2_PRESSED() && R1_PRESSED() &&
        R2_PRESSED() && START_PRESSED() && SELECT_PRESSED()
    )
    {
        sys_wrk.sreset_count += 1;
    }
    else
    {
        sys_wrk.sreset_count = 0;
    }
    
    if (sys_wrk.sreset_ng != 0)
    {
        sys_wrk.sreset_count = 0;
    }

    if (sys_wrk.sreset_count >= 60)
    {
        sys_wrk.reset = 1;
    }
    
    if (sys_wrk.reset == 1)
    {
        sys_wrk.sreset_count = 0;
        CallSoftReset();
        return 1;
    }
    
    return 0;
}
