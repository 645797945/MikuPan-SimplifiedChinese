#pragma once

#include "mikupan/mikupan_basictypes.h"

#include <cstdint>
#include <filesystem>
#include <vector>

struct SDL_AudioStream;

namespace MikuPan::Xbox
{
inline constexpr int ThirdEndingScene = 100;

void PrepareEndingAssets(const std::filesystem::path& binary);
const char* ThirdEndingMoviePath();
void DrawThirdEndingCaption(unsigned int frame);
SDL_AudioStream* OpenEndingAudio(const char* path);
inline constexpr int EndingAudioRate = 48000;
inline constexpr int EndingAudioChannels = 2;

// Start after the ending movie has released the GPU and the movie audio device.
bool BeginThirdEndingCredits();
bool StepThirdEndingCredits(bool skip_requested);
void ReleaseThirdEndingCredits();

bool DrawFatalResultBackground();
bool FatalResultOverlayReady();
void DrawFatalResultOverlay(int rank);
void ReleaseFatalResultTextures();
std::vector<std::uint8_t> BuildFatalResultPreview(int width, int height);
const MikuPan_TextureInfo* FatalResultSaveTexture();
bool IsFatalClearSave(const std::filesystem::path& path);
} // namespace MikuPan::Xbox
