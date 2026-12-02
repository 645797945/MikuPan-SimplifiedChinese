#pragma once

#include "mikupan_xbox_character_mesh_source.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace MikuPan::Xbox
{
// The PC-1050 material record produced from one 144-byte Japanese Xbox record.
inline constexpr std::uint32_t CharacterMeshLayoutMaterialBytes = 176;
// The committed PHEAD slot. Only the first 52 bytes hold the 13 vector words.
inline constexpr std::uint32_t CharacterMeshLayoutPheadBytes = 64;

struct CharacterMeshLayoutPrefix
{
    // The first packet unit may be appended at this offset. The prefix itself
    // ends on a 16-byte boundary.
    std::uint32_t byte_size = 0;

    // Reserved root table (24 + block_count * 4 bytes, zero filled) in the
    // output header. Packet units are appended after the prefix and their
    // relative offsets belong in this table.
    std::uint32_t root_table_offset = 0;
    std::uint32_t block_count = 0;
    std::uint32_t native_kind = 0;

    // Output-relative offsets. coordinate_offset and vector_offset are zero
    // when that section is absent. phead_offset is always present.
    std::uint32_t coordinate_offset = 0;
    std::uint32_t coordinate_count = 0;
    std::uint32_t material_offset = 0;
    std::uint32_t material_count = 0;
    std::uint32_t phead_offset = 0;
    std::uint32_t vector_offset = 0;
    std::uint32_t vector_size = 0;

    // Source-relative start of the copied vector block. This is the minimum
    // non-zero PHEAD vector pointer.
    std::uint32_t source_vector_offset = 0;
    // Number of weighted rows whose cumulative vOff was rewritten. The writer
    // does this because pUniqList stays zero and the mapper is skipped.
    std::uint32_t normalized_weighted_offsets = 0;
    bool synthetic_phead = false;

    // The 13 words written at phead_offset, after vector-bank relocation.
    std::array<std::uint32_t, 13> phead_words{};
};

// Appends exactly one converted 176-byte material. The input must be one
// native 144-byte material record. This mirrors write_material in
// prepare_model_candidates.py: a texture-present flag, the 12 source-name
// bytes, Ambient RGB * 0.5, Specular RGB * 0.2 (the pinned JP XBE value),
// Emission RGB * 0.25, Diffuse alpha * 128, and cache_on = -1. All other
// fields are zero. Non-finite source or scaled values are rejected.
bool AppendCharacterMeshLayoutMaterial(std::span<const std::uint8_t> source_material,
                                       std::vector<std::uint8_t>& output,
                                       std::string& error);

// Replaces output_part with the deterministic PC-1050 part prefix through the
// normalized weighted-vector block. It writes:
//   * the 24-byte 0x1050 header plus the zero-filled root-table reservation,
//   * optional coordinates,
//   * converted 176-byte materials,
//   * the 64-byte PHEAD slot with relocated vector-bank pointers,
//   * the copied vector block with weighted vOff fields normalized offline.
// It intentionally writes no packet units and no roots: the packet producer
// appends units at prefix.byte_size and fills layout.root_table_offset.
// source_part must be the exact part bytes inspected by
// ParseCharacterMeshSource (that is, part.bytes.size bytes starting at
// part.bytes.offset). On failure both outputs are cleared.
bool WriteCharacterMeshLayoutPrefix(std::span<const std::uint8_t> source_part,
                                    const CharacterMeshSourcePart& part,
                                    std::vector<std::uint8_t>& output_part,
                                    CharacterMeshLayoutPrefix& prefix,
                                    std::string& error);
} // namespace MikuPan::Xbox
