#include "mikupan_ui_saves.h"
#include "mikupan/mikupan_i18n.h"
#include "typedefs.h"

#define CIMGUI_DEFINE_ENUMS_AND_STRUCTS
#include "cimgui.h"
#include "main/glob.h"
#include "mikupan/io/mikupan_controller.h"
#include "mikupan/io/mikupan_file_c.h"
#include "mikupan/mikupan_screenshot.h"
#include "mikupan/rendering/mikupan_baked_texture.h"
#include "mikupan/rendering/mikupan_gpu.h"
#include "mikupan/ui/mikupan_rmlui.h"
#include "mikupan/ui/mikupan_ui.h"
#include "mikupan_ui_cheats.h"
#include "mikupan_ui_debug.h"
#include "mikupan_ui_settings.h"
#include "mikupan_ui_theme.h"
#include "mikupan_version.h"
#include <stdio.h>
#include <string.h>

// -- Backend wrappers (defined in mikupan_ui.cpp) ----------------------------
#ifdef __cplusplus
extern "C" {
#endif
void MikuPan_ImGui_ImplInit(SDL_Window* window);
void MikuPan_ImGui_ImplShutdown(void);
void MikuPan_ImGui_ImplNewFrame(void);
void MikuPan_ImGui_ImplProcessEvent(SDL_Event* event);
void MikuPan_ImGui_ImplRenderDrawData(void);
void MikuPan_ImPlot_CreateContext(void);
void MikuPan_ImPlot_DestroyContext(void);
#ifdef __cplusplus
}
#endif

int show_menu_bar = 0;
static SDL_Window* ui_window = NULL;

const int no_navigation_window =
    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDecoration
    | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_AlwaysAutoResize
    | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;

SDL_Window* MikuPan_GetUiWindow(void)
{
    return ui_window;
}

int MikuPan_UiIsMenuOpen(void)
{
    return show_menu_bar != 0 || MikuPanUiSaves::IsOpen();
}

void MikuPan_InitUi(SDL_Window* window)
{
    ui_window = window;
    igCreateContext(NULL);
    MikuPan_ImPlot_CreateContext();
    ImGuiIO* io = igGetIO_Nil();
    io->ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    io->ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;

    MikuPan_UiThemeInit(window);
    MikuPan_UiSettingsInit();

    MikuPan_ImGui_ImplInit(window);
    MikuPan_RmlUiInit(window);
}

void MikuPan_RenderUi(void)
{
    igRender();
    ImGuiIO* io = igGetIO_Nil();
    MikuPan_GPUSetViewport(0, 0, (int) io->DisplaySize.x,
                           (int) io->DisplaySize.y);
    MikuPan_RmlUiRender();
    MikuPan_GPUSetViewport(0, 0, (int) io->DisplaySize.x,
                           (int) io->DisplaySize.y);
    MikuPan_ImGui_ImplRenderDrawData();
}

void MikuPan_StartFrameUi(void)
{
    MikuPan_ImGui_ImplNewFrame();
    MikuPan_UiThemeUpdateScale(ui_window);
    igNewFrame();
    MikuPan_RmlUiStartFrame();
}

void MikuPan_DrawUi(void)
{
    MikuPan_UiHandleShortcuts();
    MikuPan_UiMenuBar();

    MikuPan_UiDebugWindowsRender();
    MikuPanUiSaves::Draw(ui_window);
}

void MikuPan_DrawMissingDataUi(const char *missing_file)
{
    ImGuiIO* io = igGetIO_Nil();
    const float ui_scale = MikuPan_UiThemeGetDisplayScale();
    const float scale = ui_scale > 0.0f ? ui_scale : 1.0f;
    const float width = 520.0f * scale;
    const float height = 0.0f;
    const char *file = (missing_file != NULL && missing_file[0] != '\0')
                           ? missing_file
                           : "IMG_HD.BIN";

    igSetNextWindowPos(
        ImVec2{io->DisplaySize.x * 0.5f, io->DisplaySize.y * 0.5f},
        ImGuiCond_Always,
        ImVec2{0.5f, 0.5f});
    igSetNextWindowSize(ImVec2{width, height}, ImGuiCond_Always);
    if (!igBegin(MikuPan_Translate("Game Data Required"), NULL,
                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize
                 | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings))
    {
        igEnd();
        return;
    }

    igTextWrapped("%s", MikuPan_Translate("MikuPan needs the Fatal Frame disc data before it can start."));
    igSpacing();
    igText(MikuPan_Translate("Missing: %s"), file);
    igSpacing();
#ifdef _WIN32
    igTextWrapped("%s", MikuPan_Translate(
        "Place the extracted Japanese SLPS-25074 game files in the binary folder next to MikuPan.exe."));
#else
    igTextWrapped("%s", MikuPan_Translate("Select the folder that contains IMG_HD.BIN and IMG_BD.BIN."));
    const char *choose_data = MikuPan_Translate("Select Folder");
    igSpacing();

    if (igButton(choose_data, ImVec2{160.0f * scale, 0.0f}))
    {
        MikuPan_RequestDataFolderSelection(file);
    }
#endif

    igEnd();
}

static int MikuPan_BeginCenteredUiWindow(const char *title, float scale)
{
    ImGuiIO* io = igGetIO_Nil();
    const float available_width = io->DisplaySize.x - 16.0f * scale;
    const float width = available_width > 0.0f && available_width < 520.0f * scale
        ? available_width : 520.0f * scale;
    igSetNextWindowPos(
        ImVec2{io->DisplaySize.x * 0.5f, io->DisplaySize.y * 0.5f},
        ImGuiCond_Always,
        ImVec2{0.5f, 0.5f});
    igSetNextWindowSize(ImVec2{width, 0.0f}, ImGuiCond_Always);
    return igBegin(title, NULL,
                   ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize
                   | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
}

void MikuPan_DrawTextureBakeUi(void)
{
    const float ui_scale = MikuPan_UiThemeGetDisplayScale();
    const float scale = ui_scale > 0.0f ? ui_scale : 1.0f;
    const int failed = MikuPan_BakedTexture_GetState() == MIKUPAN_BAKE_FAILED;
    const char *stage = "";
    const float progress = MikuPan_BakedTexture_GetProgress(&stage);

    if (!MikuPan_BeginCenteredUiWindow(
            MikuPan_Translate(failed ? "Texture Preparation Failed" : "Preparing Textures"),
            scale))
    {
        igEnd();
        return;
    }

    if (failed)
    {
        igTextWrapped("%s", MikuPan_Translate("MikuPan could not prepare the textures from the game data."));
        igSpacing();
        igTextWrapped("%s", MikuPan_BakedTexture_GetError());
        igSpacing();

        if (igButton(MikuPan_Translate("Retry"), ImVec2{160.0f * scale, 0.0f}))
        {
            MikuPan_BakedTexture_Retry();
        }
    }
    else
    {
        igTextWrapped("%s", MikuPan_Translate("MikuPan is preparing textures for the first launch."));
        igSpacing();
        igText("%s", MikuPan_Translate(strcmp(stage, "verify") == 0 ? "Checking" : "Converting"));
        igProgressBar(progress, ImVec2{-1.0f, 0.0f}, NULL);
    }

    igEnd();
}

void MikuPan_DrawXboxPreparationUi(const char *stage, float progress)
{
    const float ui_scale = MikuPan_UiThemeGetDisplayScale();
    const float scale = ui_scale > 0.0f ? ui_scale : 1.0f;

    if (!MikuPan_BeginCenteredUiWindow(
            MikuPan_Translate("Preparing Xbox Game Data"), scale))
    {
        igEnd();
        return;
    }

    igTextWrapped("%s", MikuPan_Translate("MikuPan is preparing the Japanese Xbox game files."));
    igSpacing();
    igText("%s", MikuPan_Translate(stage));
    igProgressBar(progress, ImVec2{-1.0f, 0.0f}, NULL);

    igEnd();
}

void MikuPan_DrawGameDataProgressUi(const char *title, const char *message)
{
    const float ui_scale = MikuPan_UiThemeGetDisplayScale();
    const float scale = ui_scale > 0.0f ? ui_scale : 1.0f;
    if (MikuPan_BeginCenteredUiWindow(MikuPan_Translate(title), scale))
    {
        igTextWrapped("%s", MikuPan_Translate(message));
        igSpacing();
        igProgressBar(-static_cast<float>(igGetTime()), ImVec2{-1.0f, 0.0f}, " ");
    }
    igEnd();
}

int MikuPan_DrawGameDataStatusUi(const char *title, const char *message,
                                 const char *detail, int retry)
{
    const float ui_scale = MikuPan_UiThemeGetDisplayScale();
    const float scale = ui_scale > 0.0f ? ui_scale : 1.0f;
    int retry_requested = 0;
    if (MikuPan_BeginCenteredUiWindow(MikuPan_Translate(title), scale))
    {
        igTextWrapped("%s", MikuPan_Translate(message));
        if (detail != nullptr && detail[0] != '\0')
        {
            igSpacing();
            igTextWrapped("%s", detail);
        }
        if (retry)
        {
            igSpacing();
            retry_requested = igButton(MikuPan_Translate("Retry"), ImVec2{160.0f * scale, 0.0f});
        }
    }
    igEnd();
    return retry_requested;
}

void MikuPan_ShutDownUi(void)
{
    MikuPan_RmlUiShutdown();
    MikuPan_ImGui_ImplShutdown();
    MikuPan_ImPlot_DestroyContext();
    igDestroyContext(NULL);
}

void MikuPan_ProcessEventUi(SDL_Event* event)
{
    MikuPan_ImGui_ImplProcessEvent(event);
    MikuPan_RmlUiProcessEvent(event);
}

void MikuPan_RequestQuit(void)
{
    SDL_Event quit_event;
    SDL_zero(quit_event);
    quit_event.type = SDL_EVENT_QUIT;
    SDL_PushEvent(&quit_event);
}

static int MikuPan_UiGamepadMenuShortcutPressed(void)
{
    static int was_down = 0;
    int down = 0;

    SDL_Gamepad *gamepad = MikuPan_GetController();
    if (gamepad != NULL)
    {
        down = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_LEFT_STICK)
            && SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_START);
    }
    else
    {
        int gamepad_count = 0;
        SDL_JoystickID *gamepad_ids = SDL_GetGamepads(&gamepad_count);
        if (gamepad_ids != NULL)
        {
            for (int i = 0; i < gamepad_count && !down; i++)
            {
                SDL_Gamepad *opened_gamepad =
                    SDL_GetGamepadFromID(gamepad_ids[i]);
                if (opened_gamepad != NULL)
                {
                    down = SDL_GetGamepadButton(
                               opened_gamepad,
                               SDL_GAMEPAD_BUTTON_LEFT_STICK)
                        && SDL_GetGamepadButton(
                               opened_gamepad,
                               SDL_GAMEPAD_BUTTON_START);
                }
            }
            SDL_free(gamepad_ids);
        }
    }

    const int pressed = down && !was_down;
    was_down = down;
    return pressed;
}

void MikuPan_UiHandleShortcuts(void)
{
    if (igIsKeyPressed_Bool(ImGuiKey_F1, 0)
        || MikuPan_UiGamepadMenuShortcutPressed())
    {
        show_menu_bar = !show_menu_bar;
        MikuPan_ClearGameplayInput();
    }

    if (igIsKeyPressed_Bool(ImGuiKey_F2, 0))
    {
        dbg_wrk.mode_on = !dbg_wrk.mode_on;
    }

    if (igIsKeyPressed_Bool(ImGuiKey_F3, 0))
    {
        MikuPan_RmlUiToggleHiWindow();
    }

    MikuPan_UiDebugHandleShortcuts();

    if (igIsKeyPressed_Bool(ImGuiKey_F12, 0))
    {
        MikuPan_ScreenshotRequest();
    }
}

void MikuPan_UiMenuBar(void)
{
    MikuPan_CheatSyncPhotoMode();

    if (!show_menu_bar || !igBeginMainMenuBar())
    {
        return;
    }

    MikuPan_UiSettingsRender();
    MikuPan_UiDebugMenuRender();
    MikuPan_UiCheatsRender();

    if (igBeginMenu(MikuPan_Translate("Info"), 1))
    {
        igTextUnformatted(MIKUPAN_PROJECT_NAME, NULL);
        igSeparator();
        igText(MikuPan_Translate("Version: %s"), MIKUPAN_DISPLAY_VERSION);
        igText(MikuPan_Translate("Author: %s"), MIKUPAN_AUTHOR);
        igTextLinkOpenURL(MikuPan_Translate("GitHub repository"), MIKUPAN_REPOSITORY_URL);
        if (igButton(MikuPan_Translate("Copy version to clipboard"), ImVec2{0.0f, 0.0f}))
        {
            igSetClipboardText(MIKUPAN_DISPLAY_VERSION);
        }

        igEndMenu();
    }

    igEndMainMenuBar();
}
