#pragma once

#include <filesystem>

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
void DrawThirdEndingBackground();
void ReleaseThirdEndingCredits();
} // namespace MikuPan::Xbox
