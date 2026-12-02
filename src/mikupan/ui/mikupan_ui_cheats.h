#ifndef MIKUPAN_MIKUPAN_UI_CHEATS_H
#define MIKUPAN_MIKUPAN_UI_CHEATS_H

void MikuPan_CheatSetInventoryItem(int item_no, int value);
const char* MikuPan_CheatInventoryItemName(int item_no);
void MikuPan_UiInventoryItemSlider(int item_no);
void MikuPan_CheatSetAllMenuItems(int value);
void MikuPan_CheatSetPhotoMode(int enabled);
void MikuPan_CheatSyncPhotoMode(void);
void MikuPan_CheatMaxCoreInventory(void);
void MikuPan_CheatUnlockAllCostumes(void);
int MikuPan_CheatCostumeLimit(void);
void MikuPan_CheatSetClearCount(int clear_count);
bool MikuPan_CheatAllowsXboxCostumes(void);
bool MikuPan_CheatXboxModesUnlocked(void);
unsigned MikuPan_CheatXboxAppearance(void);
void MikuPan_CheatSetXboxAppearance(unsigned appearance);
void MikuPan_CheatSetCostume(int costume);
void MikuPan_CheatApplyPendingRunEdits(void);
void MikuPan_CheatUnlockCameraMenu(void);
void MikuPan_CheatUnlockCameraAbilities(void);
void MikuPan_CheatMaxCameraUpgrades(void);
void MikuPan_CheatUnlockAll(void);
void MikuPan_UiInventoryCheatsMenu(void);
void MikuPan_UiUnlockCheatsMenu(void);
void MikuPan_UiCheatsRender(void);
int MikuPan_IsTofuModeEnabled(void);
const float* MikuPan_GetTofuColor(void);

#endif// MIKUPAN_MIKUPAN_UI_CHEATS_H
