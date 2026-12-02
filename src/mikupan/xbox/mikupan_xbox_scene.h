#ifndef MIKUPAN_XBOX_SCENE_H
#define MIKUPAN_XBOX_SCENE_H
#include "graphics/scene/scene.h"
#include <cstdint>

namespace MikuPan::Xbox
{
// Render/loading thread only. Capture precedes SceneDataAnalyze/FOD mapping;
// selection happens immediately before actor initialization, after player load.
void TrackPreparedMikuScene(SCENE_CTRL* scene, u_int* start, int64_t allocation_end);
void CapturePreparedMikuScene(SCENE_CTRL* scene);
bool InitSceneModelsWithPreparedMiku(SCENE_CTRL* scene);
void FinishPreparedMikuScene(SCENE_CTRL* scene);
void ResetPreparedMikuScenes();
} // namespace MikuPan::Xbox
#endif
