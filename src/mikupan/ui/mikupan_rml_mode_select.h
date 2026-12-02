#ifndef MIKUPAN_RML_MODE_SELECT_H
#define MIKUPAN_RML_MODE_SELECT_H

#ifdef __cplusplus
namespace Rml
{
class Context;
}

bool MikuPan_RmlModeSelectInit(Rml::Context* context);
void MikuPan_RmlModeSelectStartFrame(void);
void MikuPan_RmlModeSelectPrepareShutdown(void);
void MikuPan_RmlModeSelectShutdown(void);
bool MikuPan_RmlModeSelectHandleGalleryKey(int scancode, bool repeat);
extern "C" {
#endif

#define MIKUPAN_RML_MODE_SELECT_COMMAND_NONE 0
#define MIKUPAN_RML_MODE_SELECT_COMMAND_CONFIRM 1
#define MIKUPAN_RML_MODE_SELECT_COMMAND_LEFT 2
#define MIKUPAN_RML_MODE_SELECT_COMMAND_RIGHT 3

int MikuPan_RmlModeSelectIsAvailable(void);
void MikuPan_RmlModeSelectShowMain(int selected_index,
                                   int gallery_unlocked,
                                   int gallery_assets_ready,
                                   float opacity);
void MikuPan_RmlModeSelectShowStory(int selected_index,
                                    int editing,
                                    int first_enabled_index,
                                    int chapter,
                                    int difficulty,
                                    int costume_number,
                                    int fatal_unlocked,
                                    float opacity);
void MikuPan_RmlModeSelectShowGallery(float opacity);
int MikuPan_RmlModeSelectShowBattleCostume(int costume_number, float opacity);
void MikuPan_RmlModeSelectGalleryBack(void);
int MikuPan_RmlModeSelectConsumeGalleryReturn(void);
void MikuPan_RmlModeSelectGalleryNavigate(int direction);
void MikuPan_RmlModeSelectGalleryConfirm(void);
int MikuPan_RmlModeSelectConsumeSelection(void);
int MikuPan_RmlModeSelectConsumeCommand(void);
void MikuPan_RmlModeSelectApplyLanguage(int language);

#ifdef __cplusplus
}
#endif

#endif
