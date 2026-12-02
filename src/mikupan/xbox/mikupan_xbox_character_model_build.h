#pragma once

#include "mikupan_xbox_character_mesh_source.h"

#include <functional>

namespace MikuPan::Xbox
{
using CharacterModelPartPrefixWriter = std::function<bool(
    std::span<const std::uint8_t> source_part, const CharacterMeshSourcePart& part,
    std::vector<std::uint8_t>& output_part, std::string& error)>;

struct CharacterModelPart
{
    unsigned source_slot = 0;
    CharacterMeshSection bytes;
};

struct CharacterModelTextureRelocation
{
    std::uint32_t slot_offset = 0;
    unsigned source_slot = 0;
    std::uint32_t material_index = 0;
    std::int32_t source_texture_index = -1;
    bool white = false;
};

struct CharacterModelBuild
{
    std::vector<std::uint8_t> bytes;
    std::vector<CharacterModelPart> parts;
    std::vector<CharacterModelTextureRelocation> texture_relocations;
};

// The prefix writer supplies an aligned PC 0x1050 part header, root table,
// coordinates, materials and vector data. This function fills the root table,
// appends primitive units and wraps parts in an MPK. Returned locations are
// relative to the start of the complete MPK.
bool BuildCharacterModel(std::span<const std::uint8_t> source, CharacterMeshSourceKind kind,
                         const CharacterModelPartPrefixWriter& write_prefix,
                         CharacterModelBuild& model, std::string& error);
} // namespace MikuPan::Xbox
