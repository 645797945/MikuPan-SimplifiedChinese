#pragma once

#include <cstdint>
#include <filesystem>
#include <span>

#include "mikupan/mikupan_basictypes.h"

namespace MikuPanXbox
{
#ifdef _WIN32
void PrepareFatalCandleHintSource(const std::filesystem::path& binary);
bool FatalCandleHintReady();
std::span<const std::uint8_t> FatalCandleHintRgba();
MikuPan_TextureInfo* FatalCandleHintTexture();
void ReleaseFatalCandleHintTexture();
#else
inline void PrepareFatalCandleHintSource(const std::filesystem::path&) {}
inline bool FatalCandleHintReady() { return false; }
inline std::span<const std::uint8_t> FatalCandleHintRgba() { return {}; }
inline MikuPan_TextureInfo* FatalCandleHintTexture() { return nullptr; }
inline void ReleaseFatalCandleHintTexture() {}
#endif
} // namespace MikuPanXbox
