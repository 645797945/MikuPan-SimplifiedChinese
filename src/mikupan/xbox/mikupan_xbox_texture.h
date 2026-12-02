#ifndef MIKUPAN_XBOX_TEXTURE_H
#define MIKUPAN_XBOX_TEXTURE_H
#include <cstdint>
#include <string>

namespace MikuPan::Xbox
{
// Separate from the Classic 0x7f pack-local texture namespace. The fourth
// slot word identifies the exact prepared character catalog, not a GPU id.
constexpr uint32_t CharacterTextureSlotMarker = 0x58425458u;
constexpr uint32_t CharacterTextureBlackWhite = 1u;
constexpr uint32_t CharacterTexturePlayerClut = 2u;

bool ValidateCharacterTextureBinding(uint32_t id, uint32_t flags, uint32_t catalog_stamp,
                                     std::string& error);

// All APIs are render-thread only. Registry loading does not allocate GPU data.
bool LoadCharacterTextureRegistry(std::string& error);
void BindCharacterTexture(uint32_t id, uint32_t flags, uint32_t catalog_stamp,
                          bool player_black_white, bool map_black_white);
// Call before device shutdown.
void ReleaseCharacterTextures();
} // namespace MikuPan::Xbox
#endif
