#pragma once

#include "mikupan_xbox_character_cache.h"

#include <filesystem>
#include <string_view>

namespace MikuPan::Xbox
{
bool PrepareRuntimeCharacterModels(const std::filesystem::path& binary, std::string& error);
bool RuntimeCharacterModelsAvailable();
bool ReadRuntimeCharacterModel(std::string_view key, std::vector<std::uint8_t>& bytes,
                               CharacterAssetInfo* info);
}
