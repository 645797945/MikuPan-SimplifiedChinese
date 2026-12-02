#pragma once

#include <cstdint>
#include <string>

namespace MikuPan::Xbox
{
#ifdef _WIN32
enum class PreparedMikuLoadResult { UseClassic, Loaded, WaitForUsers };

bool PreparedMikuModelsAvailable();
PreparedMikuLoadResult TryLoadPreparedMiku(std::uint8_t chapter, std::string& error);
std::uint8_t LoadedMikuAppearance();
std::uint64_t LoadedMikuGeneration();
std::int64_t LoadedMikuPackageTail();
void ReleasePreparedMiku();
#else
inline bool PreparedMikuModelsAvailable() { return false; }
#endif
} // namespace MikuPan::Xbox
