#include "mikupan_xbox_character_model_build.h"

#include "mikupan_xbox_character_mesh_packets.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace MikuPan::Xbox
{
namespace
{
using ByteView = std::span<const std::uint8_t>;
using ByteBuffer = std::vector<std::uint8_t>;

constexpr std::uint32_t kPartRootTableOffset = 24;
constexpr std::uint32_t kAlignment = 16;
constexpr std::uint32_t kMpkHeaderSize = 16;

bool CanAppend(const ByteBuffer& bytes, std::size_t size)
{
    constexpr auto limit = std::numeric_limits<std::uint32_t>::max();
    return bytes.size() <= limit && size <= limit - bytes.size();
}

std::uint32_t Read32(ByteView bytes, std::size_t offset)
{
    return std::uint32_t(bytes[offset]) | std::uint32_t(bytes[offset + 1]) << 8 |
        std::uint32_t(bytes[offset + 2]) << 16 | std::uint32_t(bytes[offset + 3]) << 24;
}

void Write32(ByteBuffer& bytes, std::size_t offset, std::uint32_t word)
{
    for (unsigned byte = 0; byte < 4; ++byte)
        bytes[offset + byte] = static_cast<std::uint8_t>(word >> (byte * 8));
}

bool AppendModelPart(ByteView source, const CharacterMeshSourcePart& part,
                     const CharacterModelPartPrefixWriter& write_prefix,
                     CharacterModelBuild& model, std::string& error)
{
    ByteBuffer bytes;
    if (!write_prefix(source, part, bytes, error))
        return false;

    const auto root_count = part.primitive_roots.size();
    if (bytes.size() < kPartRootTableOffset + root_count * 4 || bytes.size() % kAlignment != 0 ||
        !CanAppend(bytes, 0) || Read32(bytes, 0) != 0x1050 || bytes[4] != 0 || bytes[5] != 0 ||
        Read32(bytes, 20) != root_count)
    {
        error = "Invalid PC character model prefix.";
        return false;
    }

    const auto first_relocation = model.texture_relocations.size();
    auto primitive = part.primitives.begin();
    auto mesh = part.meshes.begin();
    std::vector<CharacterMeshPacket> packets;
    for (std::size_t root = 0; root < root_count; ++root)
    {
        const auto output_root = part.primitive_roots[root] == 0 ? 0 : static_cast<std::uint32_t>(bytes.size());
        Write32(bytes, kPartRootTableOffset + root * 4, output_root);
        if (output_root == 0)
            continue;

        while (primitive != part.primitives.end() && primitive->root == root)
        {
            const auto unit = primitive->bytes;
            if (primitive->category <= 1)
            {
                if (mesh == part.meshes.end() || mesh->unit.offset != unit.offset)
                {
                    error = "Xbox character primitive has no matching mesh.";
                    return false;
                }
                packets.clear();
                if (!AppendCharacterMeshPackets(source, *mesh, bytes, packets, error))
                    return false;
                for (const auto& packet : packets)
                    model.texture_relocations.push_back({packet.texture_slot_offset, part.source_slot,
                        mesh->material, mesh->source_texture, (mesh->flags & 1u) == 0});
                ++mesh;
            }
            else
            {
                const auto output_size = primitive->category == 2 ? kAlignment : unit.size;
                if (!CanAppend(bytes, output_size))
                {
                    error = "PC character part exceeds its address range.";
                    return false;
                }
                const auto start = bytes.size();
                const auto data = source.subspan(unit.offset, unit.size);
                bytes.resize(start + output_size);
                std::ranges::copy(data, bytes.begin() + start);
                if (primitive->category == 2)
                    Write32(bytes, start, output_size);
            }
            ++primitive;
        }
        if (!CanAppend(bytes, kAlignment))
        {
            error = "PC character part exceeds its address range.";
            return false;
        }
        bytes.resize(bytes.size() + kAlignment);
    }

    if (primitive != part.primitives.end() || mesh != part.meshes.end())
    {
        error = "Xbox character part has primitives outside its root table.";
        return false;
    }
    if (!CanAppend(model.bytes, kMpkHeaderSize) ||
        !CanAppend(model.bytes, bytes.size()) ||
        std::uint64_t(model.bytes.size()) + kMpkHeaderSize + bytes.size() >
            std::numeric_limits<std::uint32_t>::max())
    {
        error = "PC character model exceeds its address range.";
        return false;
    }
    const auto header = model.bytes.size();
    const auto output_offset = static_cast<std::uint32_t>(header + kMpkHeaderSize);
    const auto part_size = static_cast<std::uint32_t>(bytes.size());
    model.bytes.resize(output_offset);
    Write32(model.bytes, header, part_size);
    model.bytes.insert(model.bytes.end(), bytes.begin(), bytes.end());
    model.parts.push_back({part.source_slot, {output_offset, part_size}});
    for (auto& relocation : std::span(model.texture_relocations).subspan(first_relocation))
        relocation.slot_offset += output_offset;
    return true;
}
} // namespace

bool BuildCharacterModel(std::span<const std::uint8_t> source, CharacterMeshSourceKind kind,
                         const CharacterModelPartPrefixWriter& write_prefix,
                         CharacterModelBuild& model, std::string& error)
{
    model = {};
    error.clear();
    if (!write_prefix)
    {
        error = "Missing PC character model prefix writer.";
        return false;
    }

    CharacterMeshSource parsed;
    if (!ParseCharacterMeshSource(source, kind, parsed, error))
        return false;

    // The PC armored actor uses the opposite order for the final pair.
    if (kind == CharacterMeshSourceKind::Armored)
        std::swap(parsed.parts[5], parsed.parts[6]);

    CharacterModelBuild candidate;
    candidate.bytes.resize(kMpkHeaderSize);
    Write32(candidate.bytes, 0, static_cast<std::uint32_t>(parsed.parts.size()));
    for (const auto& part : parsed.parts)
    {
        if (!AppendModelPart(source.subspan(part.bytes.offset, part.bytes.size), part, write_prefix,
                             candidate, error))
        {
            if (error.empty())
                error = "Could not write the part prefix.";
            error.insert(0, "Xbox model slot " + std::to_string(part.source_slot) + ": ");
            return false;
        }
    }
    if (!CanAppend(candidate.bytes, kMpkHeaderSize))
    {
        error = "PC character model exceeds its address range.";
        return false;
    }
    candidate.bytes.resize(candidate.bytes.size() + kMpkHeaderSize, 0xff);
    model = std::move(candidate);
    return true;
}
} // namespace MikuPan::Xbox
