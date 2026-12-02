#pragma once

#include "mikupan_xbox_character_mesh_source.h"

namespace MikuPan::Xbox
{
struct CharacterMeshPacket
{
    std::uint32_t source_corner_start = 0;
    std::uint32_t corner_count = 0;
    std::uint32_t vuvn_offset = 0;
    std::uint32_t mesh_offset = 0;
    std::uint32_t texture_slot_offset = 0;
    std::uint8_t mesh_type = 0;
    std::uint8_t vtype = 0;
};

// Appends 16-byte-aligned PC 1050 VUVN and mesh units. All output offsets
// are relative to output_part and are valid for texture binding in place.
bool AppendCharacterMeshPackets(std::span<const std::uint8_t> source_part,
                                const CharacterSourceMesh& mesh,
                                std::vector<std::uint8_t>& output_part,
                                std::vector<CharacterMeshPacket>& packets,
                                std::string& error);
} // namespace MikuPan::Xbox
