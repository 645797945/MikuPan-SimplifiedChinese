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
#include "mikupan/debug/mikupan_automation.h"
#include "mikupan/io/mikupan_controller.h"
#include "mikupan/io/mikupan_finder_gyro.h"
#include "mikupan/io/mikupan_file_c.h"
#include "mikupan/ui/mikupan_ui.h"
#ifdef _WIN32
#include "mikupan/xbox/mikupan_xbox_armored_action.h"
#include "mikupan/xbox/mikupan_xbox_armored_assets.h"
#include "mikupan/xbox/mikupan_xbox_character_texture_build.h"
#include "mikupan/xbox/mikupan_xbox_character_runtime_models.h"
#include "mikupan/xbox/mikupan_xbox_character_scene_source.h"
#include "mikupan/xbox/mikupan_xbox_component_import.h"
#include "mikupan/xbox/mikupan_xbox_ending.h"
#include "mikupan/xbox/mikupan_xbox_gallery_assets.h"
#include "mikupan/xbox/mikupan_xbox_ghost.h"
#include "mikupan/xbox/mikupan_xbox_hint.h"
#include "mikupan/xbox/mikupan_xbox_import.h"
#include "mikupan/xbox/mikupan_xbox_items.h"
#include "mikupan/xbox/mikupan_xbox_player.h"
#include "mikupan/xbox/mikupan_xbox_scene.h"
#include "mikupan/xbox/mikupan_xbox_texture.h"
#include "mikupan/xbox/mikupan_xdvdfs.h"
#endif
#include "os/eeiop/se_cmd.h"
#ifdef _WIN32
#include "mikupan/io/mikupan_disc_import.h"

/* Private C export from the Xbox file backend. Declared here so this
   translation unit does not need the C++ file wrapper header. */
extern "C" const char *MikuPan_GetBaseDirectory(void);
#endif

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <filesystem>
#include <string>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#undef WIN32_LEAN_AND_MEAN
#endif
#if defined(_WIN32) && !defined(BUILD_EU_VERSION)
#include <algorithm>
#include <atomic>
#include <exception>
#include <iterator>
#include <thread>
#include <utility>
#include <vector>
#endif
#include <mikupan/mikupan_memory.h>
#include <sce/libpad.h>
#include <mikupan/mikupan_framelimiter.h>

static int mikupan_game_initialized = 0;
#ifdef _WIN32
static HANDLE mikupan_instance_handle = nullptr;
static bool mikupan_duplicate_instance = false;
static bool mikupan_instance_guard_failed = false;

static bool MikuPan_AcquireInstanceHandle()
{
    SetLastError(ERROR_SUCCESS);
    mikupan_instance_handle = CreateMutexW(
        nullptr, FALSE,
        L"Local\\io.github.kasumi-ko.mikupan-simplifiedchinese.game-instance");
    if (mikupan_instance_handle == nullptr)
    {
        mikupan_instance_guard_failed = true;
        return false;
    }

    if (GetLastError() == ERROR_ALREADY_EXISTS)
    {
        CloseHandle(mikupan_instance_handle);
        mikupan_instance_handle = nullptr;
        mikupan_duplicate_instance = true;
        return false;
    }

    return true;
}
#endif
#ifndef _WIN32
static int mikupan_missing_data_prompted = 0;
#endif
static char mikupan_missing_data_file[256] = "";
#ifdef _WIN32
static bool mikupan_import_only = false;
#endif
MikuPan_FrameLimiter frame_limiter;


#if defined(_WIN32) && !defined(BUILD_EU_VERSION)
namespace
{
namespace fs = std::filesystem;
using MikuPan::Xbox::ComponentImportResult;
using MikuPan::Xbox::GalleryImportResult;

enum class StartupStage
{
    Checking,
    ImportingPs2,
    XboxFiles,
    XboxTextures,
    XboxModels,
    XboxScenes,
    XboxGallery,
    XboxFinish,
};

struct StartupMedia
{
    std::thread worker;
    std::atomic<StartupStage> stage{StartupStage::Checking};
    std::atomic<bool> finished{false};
    std::atomic<bool> show_preparation{false};

    // The main thread only reads the worker's results after joining it.
    bool scanned = false;
    bool xbox_candidate = false;
    bool xbox_started = false;
    std::string ps2_error;
    Uint64 ready_at = 0;
    const char* last_screen = nullptr;
};

StartupMedia startup_media;

template <typename Work>
void StartMediaWork(StartupStage first_stage, Work work)
{
    startup_media.stage = first_stage;
    startup_media.finished = false;
    try
    {
        startup_media.worker = std::thread([work = std::move(work)] {
            try
            {
                work();
            }
            catch (const std::exception& error)
            {
                SDL_Log("Could not prepare game data: %s", error.what());
            }
            startup_media.finished = true;
        });
    }
    catch (const std::exception& error)
    {
        startup_media.finished = true;
        SDL_Log("Could not start game data preparation: %s", error.what());
    }
}

fs::path StartupBinaryPath()
{
    return fs::u8path(MikuPan_GetBaseDirectory()) / "binary";
}

bool HasXboxLooseFilesOrCache(const fs::path& binary)
{
    std::error_code error;
    if (fs::is_regular_file(binary / "default.xbe", error) ||
        fs::is_directory(binary / "Media", error))
        return true;

    // A failed or interrupted import may leave empty cache directories.
    const auto cache = binary / ".mikupan-xbox";
    for (fs::recursive_directory_iterator it(
             cache, fs::directory_options::skip_permission_denied, error), end;
         !error && it != end; it.increment(error))
    {
        std::error_code file_error;
        if (it->is_regular_file(file_error))
            return true;
    }
    return false;
}

void ScanStartupMedia(const fs::path& binary, bool ps2_ready)
{
    startup_media.xbox_candidate = HasXboxLooseFilesOrCache(binary);

    std::vector<fs::path> images;
    std::error_code error;
    for (fs::directory_iterator it(binary, error), end; !error && it != end;
         it.increment(error))
    {
        std::error_code file_error;
        if (!it->is_regular_file(file_error))
            continue;
        const auto extension = it->path().extension().u8string();
        const auto* suffix = reinterpret_cast<const char*>(extension.c_str());
        if (SDL_strcasecmp(suffix, ".xiso") == 0)
            startup_media.xbox_candidate = true;
        else if (SDL_strcasecmp(suffix, ".iso") == 0)
            images.push_back(it->path());
    }

    std::sort(images.begin(), images.end());
    fs::path ps2_image;
    for (const auto& image : images)
    {
        if (startup_media.xbox_candidate && (ps2_ready || !ps2_image.empty()))
            break;
        if (MikuPan::Xbox::Xdvdfs(image).valid())
            startup_media.xbox_candidate = true;
        else if (!ps2_ready && ps2_image.empty() && MikuPan_IsSupportedPs2Iso(image))
            ps2_image = image;
    }

    if (!ps2_image.empty())
    {
        startup_media.stage = StartupStage::ImportingPs2;
        if (!MikuPan_ImportDiscIso(ps2_image, binary, startup_media.ps2_error))
            SDL_Log("Could not import Japanese PS2 game data: %s",
                    startup_media.ps2_error.c_str());
    }
}

void PrepareXboxStartupMedia(const fs::path& binary)
{
    using namespace MikuPan::Xbox;

    SetCachePreparationCallback([] { startup_media.show_preparation = true; });
    ClearJustKillSprites();
    PrepareEndingAssets(binary);
    if (ThirdEndingMoviePath() == nullptr)
    {
        SDL_Log("Xbox import stopped: no valid third ending and credits were found.");
        return;
    }

    PrepareArmoredDamageSource(binary);
    std::string armored_action_error;
    const auto armored_action = PrepareArmoredActionSource(binary, &armored_action_error);
    if (armored_action == ComponentImportResult::InvalidSource ||
        armored_action == ComponentImportResult::WriteFailed)
        SDL_Log("Japanese Xbox armored action data is unavailable: %s",
                armored_action_error.c_str());
    MikuPanXbox::PrepareGhostSources(binary);
    MikuPanXbox::PrepareFatalCandleHintSource(binary);
    MikuPanXbox::PrepareXboxMapItems(binary);
    const auto character_sources = PrepareCharacterModelSources(
        binary, binary / ".mikupan-xbox" / "character-model-source-v1");
    if (character_sources == ComponentImportResult::Imported)
        SDL_Log("Imported Japanese Xbox character model source files.");
    else if (character_sources == ComponentImportResult::InvalidSource)
        SDL_Log("Japanese Xbox character model files are incomplete or invalid. "
                "The PlayStation 2 game can still run.");
    else if (character_sources == ComponentImportResult::WriteFailed)
        SDL_Log("Could not prepare Japanese Xbox character model files. "
                "The PlayStation 2 game can still run.");

    startup_media.stage = StartupStage::XboxTextures;
    std::string texture_error;
    const auto texture_result =
        PrepareCharacterTextureRuntimeCache(binary, nullptr, &texture_error);

    startup_media.stage = StartupStage::XboxModels;
    if ((character_sources == ComponentImportResult::Imported ||
         character_sources == ComponentImportResult::Cached) &&
        (texture_result == CharacterTextureBuildResult::Built ||
         texture_result == CharacterTextureBuildResult::Cached))
    {
        std::string model_error;
        if (PrepareRuntimeCharacterModels(binary, model_error))
        {
            SDL_Log("Prepared Japanese Xbox character and armored warrior models from local sources.");
            startup_media.stage = StartupStage::XboxScenes;
            std::string scene_error;
            const auto scenes = PrepareMikuSceneMimeSources(binary, &scene_error);
            if (MikuSceneMimeSourcesPrepared())
                SDL_Log("Prepared %zu Japanese Xbox character scene groups from local sources.",
                        PreparedMikuSceneMimeGroupCount());
            else if (scenes == ComponentImportResult::InvalidSource ||
                     scenes == ComponentImportResult::WriteFailed)
                SDL_Log("Japanese Xbox character scene data is unavailable: %s", scene_error.c_str());
        }
        else
            SDL_Log("Japanese Xbox model conversion failed: %s", model_error.c_str());
    }

    startup_media.stage = StartupStage::XboxGallery;
    const auto gallery = PrepareGalleryAssets(binary, binary / fs::path(GalleryCacheRelativePath));
    switch (gallery)
    {
        case GalleryImportResult::Imported:
            SDL_Log("Imported Japanese Xbox gallery assets.");
            break;
        case GalleryImportResult::InvalidSource:
            SDL_Log("Japanese Xbox data is invalid. The PlayStation 2 game can still run.");
            break;
        case GalleryImportResult::WriteFailed:
            SDL_Log("Could not prepare Japanese Xbox gallery assets. The PlayStation 2 game can still run.");
            break;
        case GalleryImportResult::NoSource:
        case GalleryImportResult::Cached:
            break;
    }

    startup_media.stage = StartupStage::XboxFinish;
    const auto just_kill_cache = binary / fs::path(JustKillSourceCacheRelativePath);
    const auto just_kill_import = PrepareJustKillSpriteSource(binary, just_kill_cache);
    if (just_kill_import == ComponentImportResult::Imported ||
        just_kill_import == ComponentImportResult::Cached)
    {
        const auto source = ReadJustKillSpriteSource(binary, just_kill_cache);
        if (!source || !SetJustKillSpriteSource(*source))
            SDL_Log("Japanese Xbox Just Kill sprite source is not decodable.");
    }
}

bool PollStartupMedia()
{
    if (!startup_media.worker.joinable())
        return true;
    if (!startup_media.finished)
        return false;
    startup_media.worker.join();
    return true;
}

bool StartXboxPreparation()
{
    if (!startup_media.xbox_candidate || startup_media.xbox_started)
        return false;

    startup_media.xbox_started = true;
    StartMediaWork(StartupStage::XboxFiles, [binary = StartupBinaryPath()] {
        PrepareXboxStartupMedia(binary);
    });
    return true;
}

void LogStartupScreen(const char* screen)
{
    if (startup_media.last_screen != nullptr &&
        strcmp(startup_media.last_screen, screen) == 0)
        return;
    startup_media.last_screen = screen;
    SDL_Log("Startup screen: %s", screen);
}

void DrawStartupMediaUi()
{
    if (startup_media.worker.joinable())
    {
        if (!startup_media.show_preparation)
            return;

        const auto stage = startup_media.stage.load();
        switch (stage)
        {
        case StartupStage::Checking:
            LogStartupScreen("Checking Game Data");
            MikuPan_DrawGameDataProgressUi("Checking Game Data",
                 "Looking for Japanese PS2 and Xbox game files.");
            return;
        case StartupStage::ImportingPs2:
            LogStartupScreen("Importing PS2 Game Data");
            MikuPan_DrawGameDataProgressUi("Importing PS2 Game Data",
                 "Extracting the Japanese PS2 disc to the binary folder.");
            return;
        default:
            break;
        }

        constexpr const char* stages[] = {
            "Checking Xbox game files",
            "Preparing Xbox textures",
            "Converting Xbox models",
            "Preparing Xbox cutscenes",
            "Preparing the Xbox gallery",
            "Finishing Xbox preparation",
        };
        const int phase = static_cast<int>(stage) - static_cast<int>(StartupStage::XboxFiles);
        LogStartupScreen(stages[phase]);
        MikuPan_DrawXboxPreparationUi(stages[phase], static_cast<float>(phase + 1)
            / (std::size(stages) + 1));
        return;
    }

    if (mikupan_missing_data_file[0] == '\0' && startup_media.ready_at == 0)
        return;

    const bool xbox_ready = MikuPan::Xbox::FatalStoryAssetsReady()
        && MikuPan::Xbox::GalleryAssetsReady();
    if (mikupan_missing_data_file[0] != '\0')
    {
        const auto& error = startup_media.ps2_error;
        const char* title = error.empty() ? "Game Data Required" : "PS2 Disc Import Failed";
        const char* message = xbox_ready
            ? "Xbox data is ready. Add the Japanese PS2 disc or extracted game files to binary, then retry."
            : startup_media.xbox_candidate
                ? "Xbox files were detected. Add the Japanese PS2 disc or extracted game files to binary, then retry."
                : "Add the Japanese PS2 disc or extracted game files to binary, then retry.";
        LogStartupScreen(message);
        if (MikuPan_DrawGameDataStatusUi(title, message, error.c_str(), 1))
        {
            startup_media.scanned = false;
            startup_media.ps2_error.clear();
            if (!xbox_ready)
                startup_media.xbox_started = false;
        }
        return;
    }

    const char* title = "Game Data Ready";
    const char* message = "Japanese PS2 data is ready. You can add the Xbox disc or game files later.";
    if (startup_media.xbox_candidate && MikuPan::Xbox::ThirdEndingMoviePath() == nullptr)
    {
        title = "Xbox Data Import Failed";
        message = "Check the Japanese Xbox game files and restart the game. You can still play the PS2 version.";
    }
    else if (xbox_ready)
        message = "Japanese PS2 and Xbox game data are ready.";
    else if (MikuPan::Xbox::GalleryAssetsReady() || MikuPan::Xbox::FatalStoryAssetsReady())
        message = "The PS2 game is ready. Available Xbox features can be used.";
    else if (startup_media.xbox_candidate)
        message = "Could not prepare the Japanese Xbox data. The PS2 game can still start.";
    LogStartupScreen(message);
    MikuPan_DrawGameDataStatusUi(title, message, nullptr, 0);
}
} // namespace
#endif

static int MikuPan_TryInitializeGame(void)
{
    char missing_file[sizeof(mikupan_missing_data_file)] = "";

    if (mikupan_game_initialized)
    {
        return 1;
    }

#if defined(_WIN32) && !defined(BUILD_EU_VERSION)
    if (!PollStartupMedia())
        return 0;
#endif
    const bool ps2_ready = MikuPan_HasRequiredDataFiles(missing_file, sizeof(missing_file));
#if defined(_WIN32) && !defined(BUILD_EU_VERSION)
    if (ps2_ready)
        startup_media.ps2_error.clear();
    if (!startup_media.scanned)
    {
        startup_media.scanned = true;
        if (!ps2_ready)
            startup_media.show_preparation = true;
        StartMediaWork(StartupStage::Checking, [binary = StartupBinaryPath(), ps2_ready] {
            ScanStartupMedia(binary, ps2_ready);
        });
        return 0;
    }
#endif

    if (!ps2_ready)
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

#if defined(_WIN32) && !defined(BUILD_EU_VERSION)
        StartXboxPreparation();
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

#if defined(_WIN32) && !defined(BUILD_EU_VERSION)
    if (StartXboxPreparation())
        return 0;
    if (startup_media.ready_at == 0 &&
        (startup_media.show_preparation ||
         (startup_media.xbox_candidate && !MikuPan::Xbox::GalleryAssetsReady()
          && !MikuPan::Xbox::FatalStoryAssetsReady())))
        startup_media.ready_at = SDL_GetTicks() + 1500;
    if (SDL_GetTicks() < startup_media.ready_at)
        return 0;
#endif

    MikuPanFonts::Prepare();
    if (MikuPan_IsJapaneseGameData())
    {
        MikuPan_ApplyJapaneseMenuSpriteLayout();
    }

    /// GAME LOGIC ///
    InitSystem();
    InitGameFirst();
    mikupan_game_initialized = 1;
#if defined(_WIN32) && !defined(BUILD_EU_VERSION)
    SDL_Log("Startup game initialization completed.");
#endif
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
#ifdef _WIN32
    if (!MikuPan_AcquireInstanceHandle())
    {
        if (mikupan_duplicate_instance)
        {
            SDL_Log("MikuPan-SC is already running. The second launch will close.");
            return SDL_APP_SUCCESS;
        }
        return SDL_APP_FAILURE;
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
    if (!MikuPan_AutomationStep())
    {
        return SDL_APP_SUCCESS;
    }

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
#if defined(_WIN32) && !defined(BUILD_EU_VERSION)
                startup_media.show_preparation = true;
                LogStartupScreen("Preparing Textures");
#endif
                MikuPan_DrawTextureBakeUi();
            }
            else
            {
#if defined(_WIN32) && !defined(BUILD_EU_VERSION)
                DrawStartupMediaUi();
#else
                MikuPan_DrawMissingDataUi(mikupan_missing_data_file);
#endif
            }

            MikuPan_ExpireGamepadTaps();
            MikuPan_EndFrame();
            MikuPan_FrameLimiter_Wait(&frame_limiter);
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

    // Some frames skip the native pad read entirely, including during soft reset.
    MikuPan_ExpireGamepadTaps();
    MikuPan_EndFrame(wait_for_swapchain);

    MikuPan_FrameLimiter_Wait(&frame_limiter);

    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void *appstate, SDL_AppResult result)
{
#ifdef _WIN32
    if (mikupan_duplicate_instance || mikupan_instance_guard_failed)
    {
        return;
    }
#endif
#ifdef _WIN32
    if (mikupan_import_only)
        return;
#endif
#if defined(_WIN32) && !defined(BUILD_EU_VERSION)
    if (startup_media.worker.joinable())
        startup_media.worker.join();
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
    MikuPanXbox::ReleaseFatalCandleHintTexture();
    MikuPan::Xbox::ReleaseThirdEndingCredits();
    MikuPan::Xbox::ReleaseFatalResultTextures();
    MikuPan::Xbox::ResetPreparedMikuScenes();
    MikuPan::Xbox::ReleasePreparedMiku();
    MikuPan::Xbox::ReleaseCharacterTextures();
#endif
    MikuPan_BakedTexture_Shutdown();
    MikuPan_AutomationShutdown();
    MikuPan_Shutdown();
#ifdef _WIN32
    if (mikupan_instance_handle != nullptr)
    {
        CloseHandle(mikupan_instance_handle);
        mikupan_instance_handle = nullptr;
    }
#endif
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
