#ifndef MIKUPAN_RMLUI_H
#define MIKUPAN_RMLUI_H

#include "SDL3/SDL_events.h"
#include "SDL3/SDL_video.h"

#ifdef __cplusplus
#include <string>
#include "SDL3/SDL_gamepad.h"

struct MikuPan_RmlNavigationHints
{
    std::string move;
    std::string confirm;
    std::string cancel;
};
std::string MikuPan_RmlKeyGlyph(const char* label);
std::string MikuPan_RmlMouseGlyph(const char* label);
std::string MikuPan_RmlGamepadGlyph(SDL_GamepadButton button);
std::string MikuPan_RmlGamepadAxisGlyph(SDL_GamepadAxis axis);
MikuPan_RmlNavigationHints MikuPan_RmlUiNavigationHints();
bool MikuPan_RmlUiShowStoryClearNotice(const char* message, const char* extra,
                                      int x, int y, int width, int height);

extern "C" {
#endif

void MikuPan_RmlUiInit(SDL_Window* window);
void MikuPan_RmlUiRequestItemIcons(void);
int MikuPan_RmlUiItemIconsReady(void);
void MikuPan_RmlUiStartFrame(void);
void MikuPan_RmlUiRender(void);
void MikuPan_RmlUiProcessEvent(SDL_Event* event);
void MikuPan_RmlUiToggleHiWindow(void);
void MikuPan_RmlUiShutdown(void);

#ifdef __cplusplus
}
#endif

#endif // MIKUPAN_RMLUI_H
