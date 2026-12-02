#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace MikuPan::Xbox
{
enum class CharacterAssetType : std::uint32_t { Bytes = 1, Table = 4 };

struct CharacterAssetInfo
{
    CharacterAssetType type;
    std::uint32_t width;
    std::uint32_t height;
    std::uint32_t count;
};

bool CharacterCacheAvailable();
bool ReadCharacterAsset(const std::string& key, std::vector<std::uint8_t>& bytes,
                        CharacterAssetInfo* info, std::string& error);
} // namespace MikuPan::Xbox
