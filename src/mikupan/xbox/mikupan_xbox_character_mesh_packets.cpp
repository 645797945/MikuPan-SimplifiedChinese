#include "mikupan_xbox_character_mesh_packets.h"

#include <algorithm>
#include <initializer_list>
#include <limits>

namespace MikuPan::Xbox
{
namespace
{
using ByteView = std::span<const std::uint8_t>;
using ByteBuffer = std::span<std::uint8_t>;

constexpr std::uint32_t kPositionAndNormalBytes = 24;
constexpr std::uint32_t kUvBytes = 8;
constexpr std::uint32_t kTextureSlotOffset = 40;
constexpr std::uint32_t kUnboundTexture = 0xffffffff;
constexpr std::uint32_t kReferenceCornerLimit = 126;
constexpr std::uint32_t kInlineCornerLimit = 128;

std::uint32_t Align16(std::uint32_t size)
{
    return (size + 15) & ~15u;
}

std::uint32_t VuvnSize(std::uint32_t count, bool references)
{
    return references ? Align16(48 + count * 8) : Align16(56 + count * kPositionAndNormalBytes);
}

std::uint32_t MeshSize(std::uint32_t count)
{
    return Align16(88 + count * kUvBytes);
}

bool Contains(ByteView bytes, CharacterMeshSection range)
{
    return range.offset <= bytes.size() && range.size <= bytes.size() - range.offset;
}

std::uint32_t Read16(ByteView source, std::size_t offset)
{
    return std::uint32_t(source[offset]) | std::uint32_t(source[offset + 1]) << 8;
}

void WriteWords(ByteBuffer buffer, std::uint32_t offset, std::initializer_list<std::uint32_t> words)
{
    for (const auto word : words)
    {
        for (unsigned byte = 0; byte < 4; ++byte)
            buffer[offset++] = static_cast<std::uint8_t>(word >> (byte * 8));
    }
}

void WritePacketHeaders(ByteBuffer vuvn, ByteBuffer mesh, const CharacterMeshPacket& packet,
                        bool references, bool textured)
{
    const auto count = packet.corner_count;
    const auto vuvn_qwc = references ? 2 * count + 3 : (vuvn.size() - 16) / 16;
    WriteWords(vuvn, 0, {static_cast<std::uint32_t>(vuvn.size()), 0, count | (count << 16)});
    vuvn[12] = static_cast<std::uint8_t>(vuvn_qwc);
    vuvn[13] = packet.vtype;
    vuvn[14] = references ? 6 : 5;
    if (references)
    {
        WriteWords(vuvn, 16, {0, 0, 0x01000404, 0x6c008000 | ((2 * count + 1) << 16),
                              1, 2 * count + 3, 2 * count + 1, 1});
    }
    else
    {
        // VIF UNPACK NUM = 0 encodes 256 vectors for a full 128-corner packet.
        WriteWords(vuvn, 16, {0x01000404, 0x6c018000,
                              0x12, 2 * count + 3, 2 * count + 1, 1,
                              0x01000404, 0x20000000, 0x40404040,
                              0x78008001 | (((2 * count) & 255) << 16)});
    }

    const auto mesh_size = static_cast<std::uint32_t>(mesh.size());
    WriteWords(mesh, 0, {mesh_size, 1, (mesh_size - 16) / 16});
    mesh[13] = packet.mesh_type;
    mesh[14] = 1;
    WriteWords(mesh, 16, {0x01000404, 0x6c028000 | (2 * count + 1), 1, 0x10000000, 0x0e, 0,
                          textured ? kUnboundTexture : 0, 0, 0x7f, 0, 0x20000000, 0xfcfcfcfc});
    WriteWords(mesh, 64, {0x70018000 | (2 * count + 3), count, 0x20000000, 0xd0d0d0d0,
                          0x01000103, 0x74008000 | (count << 16) | (2 * count + 4)});
}
} // namespace

bool AppendCharacterMeshPackets(std::span<const std::uint8_t> source_part,
                                const CharacterSourceMesh& mesh,
                                std::vector<std::uint8_t>& output_part,
                                std::vector<CharacterMeshPacket>& packets,
                                std::string& error)
{
    error.clear();
    const bool references = mesh.category == 0;
    const bool textured = (mesh.flags & 1) != 0;
    const bool weighted = (mesh.flags & 4) != 0;
    const std::uint32_t stride = kPositionAndNormalBytes + (textured ? kUvBytes : 0) +
        ((mesh.flags & 2) != 0 ? 4 : 0);
    if (mesh.category > 1 || (mesh.flags & ~7u) != 0 || (mesh.flags & 3) == 2 ||
        mesh.vertex_count == 0 || mesh.vertex_count > 65536 || mesh.vertex_stride != stride ||
        mesh.vertices.size != std::uint64_t(mesh.vertex_count) * stride ||
        mesh.index_count < 3 || mesh.indices.size != std::uint64_t(mesh.index_count) * 2 ||
        mesh.reference_pairs.size != (references ? std::uint64_t(mesh.vertex_count) * 4 : 0) ||
        !Contains(source_part, mesh.vertices) || !Contains(source_part, mesh.indices) ||
        !Contains(source_part, mesh.reference_pairs))
    {
        error = "Invalid Xbox mesh packet source ranges or layout.";
        return false;
    }
    const auto indices = source_part.subspan(mesh.indices.offset, mesh.indices.size);
    for (std::size_t offset = 0; offset < indices.size(); offset += 2)
    {
        if (Read16(indices, offset) >= mesh.vertex_count)
        {
            error = "Xbox mesh packet index exceeds its vertex count.";
            return false;
        }
    }

    const auto capacity = references ? kReferenceCornerLimit : kInlineCornerLimit;
    const auto step = capacity - 2;
    const auto full_packets = (mesh.index_count - 3) / step;
    const auto last_count = mesh.index_count - full_packets * step;
    const auto added_size = std::uint64_t(full_packets) * (VuvnSize(capacity, references) + MeshSize(capacity)) +
        VuvnSize(last_count, references) + MeshSize(last_count);
    constexpr auto max_part_size = std::numeric_limits<std::uint32_t>::max();
    if (output_part.size() % 16 != 0 || added_size > max_part_size ||
        output_part.size() > max_part_size - added_size)
    {
        error = "Invalid PC mesh packet output bounds or alignment.";
        return false;
    }

    const auto vertices = source_part.subspan(mesh.vertices.offset, mesh.vertices.size);
    const auto pairs = source_part.subspan(mesh.reference_pairs.offset, mesh.reference_pairs.size);
    // Two overlapping corners bridge consecutive chunks. The even step keeps
    // each chunk's first triangle at the original strip parity.
    for (std::uint32_t start = 0; start < mesh.index_count - 2; start += step)
    {
        CharacterMeshPacket packet;
        packet.source_corner_start = start;
        packet.corner_count = std::min(capacity, mesh.index_count - start);
        packet.vuvn_offset = static_cast<std::uint32_t>(output_part.size());
        packet.mesh_offset = packet.vuvn_offset + VuvnSize(packet.corner_count, references);
        packet.texture_slot_offset = packet.mesh_offset + kTextureSlotOffset;
        packet.mesh_type = references ? (weighted ? 0x0a : 0x02) : 0x82;
        packet.vtype = references && weighted ? 4 : 0;

        output_part.resize(packet.mesh_offset + MeshSize(packet.corner_count));
        auto vuvn = ByteBuffer(output_part).subspan(packet.vuvn_offset, packet.mesh_offset - packet.vuvn_offset);
        auto draw = ByteBuffer(output_part).subspan(packet.mesh_offset);
        WritePacketHeaders(vuvn, draw, packet, references, textured);
        for (std::uint32_t corner = 0; corner < packet.corner_count; ++corner)
        {
            const auto vertex = Read16(indices, (start + corner) * 2);
            const auto vertex_offset = vertex * stride;
            if (references)
                WriteWords(vuvn, 48 + corner * 8, {Read16(pairs, vertex * 4), Read16(pairs, vertex * 4 + 2)});
            else
                std::ranges::copy(vertices.subspan(vertex_offset, kPositionAndNormalBytes),
                                  vuvn.begin() + 56 + corner * kPositionAndNormalBytes);
            if (textured)
                std::ranges::copy(vertices.subspan(vertex_offset + stride - kUvBytes, kUvBytes),
                                  draw.begin() + 88 + corner * kUvBytes);
        }
        packets.push_back(packet);
    }
    return true;
}
} // namespace MikuPan::Xbox
