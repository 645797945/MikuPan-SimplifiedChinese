#include "mikupan_xbox_character_mesh_source.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <utility>

namespace MikuPan::Xbox
{
namespace
{
using ByteView = std::span<const std::uint8_t>;

constexpr std::uint32_t kEnvelopeHeaderSize = 16;
constexpr std::uint32_t kPartHeaderSize = 40;
constexpr std::uint32_t kCoordinateSize = 224;
constexpr std::uint32_t kMaterialSize = 144;
constexpr std::uint32_t kPheadSize = 52;
constexpr std::uint32_t kMeshHeaderSize = 56;
constexpr std::uint32_t kXprMagic = 0x30525058;

std::uint32_t Read16(ByteView source, std::uint32_t offset)
{
    return std::uint32_t(source[offset]) | std::uint32_t(source[offset + 1]) << 8;
}

std::uint32_t Read32(ByteView source, std::uint32_t offset)
{
    return Read16(source, offset) | Read16(source, offset + 2) << 16;
}

bool Contains(std::uint32_t end, CharacterMeshSection range)
{
    return range.offset <= end && range.size <= end - range.offset;
}

bool ParseEnvelope(ByteView file, CharacterMeshSection envelope, unsigned count,
                   std::vector<CharacterMeshSection>& chunks)
{
    const auto input = file.subspan(envelope.offset, envelope.size);
    if (input.size() < kEnvelopeHeaderSize || Read32(input, 0) != count ||
        Read32(input, 4) != 0 || Read32(input, 8) != 0 || Read32(input, 12) != 0)
        return false;

    std::uint32_t at = kEnvelopeHeaderSize;
    for (unsigned index = 0; index < count; ++index)
    {
        if (!Contains(envelope.size, {at, kEnvelopeHeaderSize}))
            return false;
        const auto size = Read32(input, at);
        at += kEnvelopeHeaderSize;
        if (size == 0 || size % 16 != 0 || !Contains(envelope.size, {at, size}))
            return false;
        chunks.push_back({envelope.offset + at, size});
        at += size;
    }
    const auto tail = input.subspan(at);
    return tail.empty() ||
        (tail.size() == 16 && std::ranges::all_of(tail, [](auto byte) { return byte == 0xff; }));
}

bool ReadEmbeddedTexture(ByteView file, CharacterMeshSection range)
{
    if (range.size < 12)
        return false;
    const auto bytes = file.subspan(range.offset, range.size);
    const auto header_size = Read32(bytes, 8);
    return Read32(bytes, 0) == kXprMagic && Read32(bytes, 4) == range.size &&
        header_size >= 12 && header_size <= range.size;
}

struct ReferenceCounts
{
    std::uint32_t rigid_positions = 0;
    std::uint32_t rigid_normals = 0;
    std::uint32_t weighted_positions = 0;
    std::uint32_t weighted_normals = 0;
};

bool ReadWeightedGroups(ByteView source, std::uint32_t end, std::uint32_t bones,
                        std::uint32_t& offset, std::uint32_t& vertex_count)
{
    if (!Contains(end, {offset, 4}))
        return false;
    const auto rows = Read32(source, offset);
    offset += 4;
    if (rows > 256 || !Contains(end, {offset, rows * 8}))
        return false;
    for (std::uint32_t i = 0; i < rows; ++i, offset += 8)
    {
        if (Read16(source, offset) >= bones || Read16(source, offset + 2) >= bones)
            return false;
        vertex_count += Read16(source, offset + 4);
    }
    return true;
}

const char* ParseVectorData(ByteView source, std::uint32_t materials_end,
                            std::uint32_t first_root, std::uint32_t bones,
                            CharacterMeshSourcePart& part, ReferenceCounts& counts)
{
    const auto phead_offset = Read32(source, 32);
    if (phead_offset == 0)
        return materials_end == first_root ? nullptr : "Unexpected data after materials.";
    if (phead_offset != materials_end || !Contains(first_root, {phead_offset, kPheadSize}))
        return "Invalid PHEAD section.";
    part.phead = {phead_offset, kPheadSize};
    auto& h = part.phead_words;
    for (unsigned i = 0; i < h.size(); ++i)
        h[i] = Read32(source, phead_offset + i * 4);
    if (h[0] != 3 || h[1] != 4 || h[5] != 4 || h[9] != 4 ||
        h[4] != 0 || h[6] != 0 || h[7] != 0 || h[8] != 0)
        return "Unsupported PHEAD vector layout.";

    std::uint32_t first_vector = first_root;
    for (unsigned index : {2u, 3u, 10u, 11u, 12u})
    {
        if (h[index] == 0)
            continue;
        if (h[index] < phead_offset + kPheadSize || h[index] >= first_root ||
            h[index] % 4 != 0)
            return "Invalid PHEAD vector offset.";
        first_vector = std::min(first_vector, h[index]);
    }
    if (first_vector != first_root)
        part.vector_data = {first_vector, first_root - first_vector};

    if ((h[2] == 0) != (h[3] == 0) || (h[10] == 0) != (h[11] == 0) ||
        (h[10] == 0) != (h[12] == 0))
        return "Incomplete PHEAD vector banks.";
    if (h[2] != 0)
    {
        const auto position_end = h[10] != 0 ? h[10] : h[3];
        const auto normal_end = h[11] != 0 ? h[11] : first_root;
        if (h[2] > position_end || h[3] > normal_end)
            return "Reversed PHEAD vector range.";
        counts.rigid_positions = (position_end - h[2]) / 16;
        counts.rigid_normals = (normal_end - h[3]) / 16;
    }
    if (h[12] != 0)
    {
        auto groups = h[12];
        if (h[10] >= h[11] || h[11] >= h[12] ||
            !ReadWeightedGroups(source, first_root, bones, groups, counts.weighted_positions) ||
            !ReadWeightedGroups(source, first_root, bones, groups, counts.weighted_normals) ||
            !Contains(h[11], {h[10], counts.weighted_positions * 32}) ||
            !Contains(h[12], {h[11], counts.weighted_normals * 32}))
            return "Invalid PHEAD weighted vectors.";
    }
    return nullptr;
}

const char* ParseSourceMesh(ByteView source, CharacterMeshSection unit,
                             std::uint32_t category, std::uint32_t material,
                             unsigned root, CharacterMeshSourcePart& part,
                             const ReferenceCounts& counts)
{
    if (unit.size < kMeshHeaderSize || material >= part.materials.size / kMaterialSize)
        return "Mesh has an incomplete header or no material.";
    const auto flags = Read32(source, unit.offset + 44);
    const auto vertex_count = Read32(source, unit.offset + 20);
    const auto index_count = Read32(source, unit.offset + 36);
    const auto stream_offset = Read32(source, unit.offset + 12);
    constexpr std::array vertex_strides{24u, 32u, 0u, 36u};
    const auto stride = vertex_strides[flags & 3];
    if ((flags & ~7u) != 0 || stride == 0 || vertex_count == 0 || vertex_count > 65536 ||
        index_count < 3 || index_count > (unit.size - kMeshHeaderSize) / 2 ||
        Read32(source, unit.offset + 28) != unit.offset + kMeshHeaderSize ||
        !Contains(part.vertex_stream.size, {stream_offset, vertex_count * stride}))
        return "Invalid mesh stream or index range.";

    CharacterSourceMesh mesh{};
    mesh.root = root;
    mesh.category = category;
    mesh.flags = flags;
    mesh.material = material;
    mesh.source_texture = std::bit_cast<std::int32_t>(
        Read32(source, part.materials.offset + material * kMaterialSize + 72));
    mesh.vertex_count = vertex_count;
    mesh.vertex_stride = stride;
    mesh.index_count = index_count;
    mesh.unit = unit;
    mesh.vertices = {part.vertex_stream.offset + stream_offset, vertex_count * stride};
    mesh.indices = {unit.offset + kMeshHeaderSize, index_count * 2};
    for (std::uint32_t i = 0; i < mesh.indices.size; i += 2)
        if (Read16(source, mesh.indices.offset + i) >= vertex_count)
            return "Mesh index exceeds its vertex count.";

    std::uint32_t used = kMeshHeaderSize + mesh.indices.size;
    if (category == 0)
    {
        const auto pair_size = vertex_count * 4;
        if (!Contains(unit.size, {used, pair_size}))
            return "Mesh reference pairs exceed the unit.";
        const auto positions = (flags & 4) != 0 ? counts.weighted_positions : counts.rigid_positions;
        const auto normals = (flags & 4) != 0 ? counts.weighted_normals : counts.rigid_normals;
        mesh.reference_pairs = {unit.offset + used, pair_size};
        for (std::uint32_t i = 0; i < pair_size; i += 4)
        {
            const auto pair = mesh.reference_pairs.offset + i;
            if (Read16(source, pair) >= positions || Read16(source, pair + 2) >= normals)
                return "Mesh references an out-of-range position or normal.";
        }
        used += pair_size;
    }
    if (unit.size - used > 2)
        return "Unexpected mesh tail.";
    for (std::uint32_t vertex = mesh.vertices.offset;
         vertex < mesh.vertices.offset + mesh.vertices.size; vertex += stride)
    {
        for (std::uint32_t field = 0; field < stride; field += 4)
        {
            if ((flags & 2) != 0 && field == 24)
                continue;
            if (!std::isfinite(std::bit_cast<float>(Read32(source, vertex + field))))
                return "Mesh has a nonfinite vertex value.";
        }
    }
    part.meshes.push_back(mesh);
    return nullptr;
}

const char* ParsePart(ByteView source, std::uint32_t shared_bones, CharacterMeshSourcePart& part)
{
    const auto end = static_cast<std::uint32_t>(source.size());
    if (end < kPartHeaderSize || Read32(source, 0) != 0x1060 ||
        Read32(source, 4) != 0 || Read32(source, 8) > 1)
        return "Unsupported SGD model part.";

    part.native_kind = Read32(source, 8);
    const auto material_count = Read32(source, 12);
    part.vertex_stream = {Read32(source, 16), Read32(source, 20)};
    const auto coordinate = Read32(source, 24);
    const auto material = Read32(source, 28);
    const auto blocks = Read32(source, 36);
    if (blocks == 0 || blocks > 256 || material_count == 0 || material_count > 65535 ||
        !Contains(end, {kPartHeaderSize, blocks * 4}) ||
        !Contains(end, part.vertex_stream) || part.vertex_stream.size == 0)
        return "Invalid SGD header ranges.";

    std::uint32_t first_root = 0;
    std::uint32_t last_root = 0;
    for (unsigned index = 0; index < blocks; ++index)
    {
        const auto root = Read32(source, kPartHeaderSize + index * 4);
        part.primitive_roots.push_back(root);
        if (root == 0)
            continue;
        if (root <= last_root || root % 4 != 0 ||
            !Contains(part.vertex_stream.offset, {root, 4}))
            return "Invalid SGD primitive root.";
        if (first_root == 0)
            first_root = root;
        last_root = root;
    }
    part.materials = {material, material_count * kMaterialSize};
    if (first_root == 0 || material < kPartHeaderSize + blocks * 4 ||
        !Contains(first_root, part.materials))
        return "Invalid SGD material section.";

    auto bones = shared_bones;
    if (coordinate != 0)
    {
        if (coordinate < kPartHeaderSize + blocks * 4 || coordinate >= material ||
            (material - coordinate) % kCoordinateSize != 0)
            return "Invalid SGD coordinate section.";
        part.coordinates = {coordinate, material - coordinate};
        bones = part.coordinates.size / kCoordinateSize;
        if (bones != blocks - 1)
            return "Coordinate count does not match the SGD root table.";
        for (std::uint32_t i = 0; i < bones; ++i)
        {
            const auto at = coordinate + i * kCoordinateSize;
            const auto parent = std::bit_cast<std::int32_t>(Read32(source, at + 208));
            if (parent >= static_cast<std::int32_t>(bones))
                return "SGD coordinate parent is out of range.";
            for (std::uint32_t value = 0; value < 208; value += 4)
                if (!std::isfinite(std::bit_cast<float>(Read32(source, at + value))))
                    return "SGD coordinate matrix is nonfinite.";
        }
    }
    if (bones == 0)
        return "SGD part has no local or shared coordinates.";

    ReferenceCounts references;
    if (const char* reason = ParseVectorData(source, material + part.materials.size,
                                             first_root, bones, part, references))
        return reason;

    std::uint32_t material_index = std::numeric_limits<std::uint32_t>::max();
    for (unsigned root = 0; root < blocks; ++root)
    {
        auto at = part.primitive_roots[root];
        if (at == 0)
            continue;
        const auto next = std::find_if(part.primitive_roots.begin() + root + 1,
                                       part.primitive_roots.end(), [](auto value) { return value != 0; });
        const auto root_end = next == part.primitive_roots.end() ? part.vertex_stream.offset : *next;
        for (;;)
        {
            if (!Contains(root_end, {at, 4}))
                return "SGD primitive list has no terminator.";
            const auto unit_size = Read32(source, at);
            if (unit_size == 0)
                break;
            const CharacterMeshSection unit{at, unit_size};
            if (unit_size < 12 || unit_size % 4 != 0 || !Contains(root_end, unit))
                return "Invalid SGD primitive unit size.";
            const auto category = Read32(source, at + 4);
            switch (category)
            {
            case 0:
            case 1:
                if (const char* reason = ParseSourceMesh(source, unit, category, material_index,
                                                          root, part, references))
                    return reason;
                break;
            case 2:
                if (unit_size != 12)
                    return "Invalid SGD material primitive.";
                material_index = Read32(source, at + 8);
                if (material_index >= material_count)
                    return "SGD material index is out of range.";
                break;
            case 3:
                if (unit_size != 16 || Read32(source, at + 8) >= bones ||
                    Read32(source, at + 12) >= bones)
                    return "Invalid SGD coordinate primitive.";
                break;
            case 4:
                if (unit_size != 144)
                    return "Invalid SGD bounds primitive.";
                break;
            default:
                return "Unsupported SGD primitive category.";
            }
            part.primitives.push_back({root, category, unit});
            at += unit_size;
        }
    }

    // The game packet order and the source stream order are separate. Validate
    // the full stream without reordering the mesh descriptors used by the writer.
    std::vector<CharacterMeshSection> vertex_ranges;
    vertex_ranges.reserve(part.meshes.size());
    for (const auto& mesh : part.meshes)
        vertex_ranges.push_back(mesh.vertices);
    std::ranges::sort(vertex_ranges, {}, &CharacterMeshSection::offset);
    auto cursor = part.vertex_stream.offset;
    for (const auto range : vertex_ranges)
    {
        if (range.offset != cursor)
            return "SGD mesh vertex ranges overlap or leave a gap.";
        cursor += range.size;
    }
    if (cursor != part.vertex_stream.offset + part.vertex_stream.size)
        return "SGD mesh ranges do not cover the vertex stream.";
    return nullptr;
}
} // namespace

bool ParseCharacterMeshSource(std::span<const std::uint8_t> bytes, CharacterMeshSourceKind kind,
                              CharacterMeshSource& model, std::string& error)
{
    model = {};
    error.clear();
    if (bytes.size() > std::numeric_limits<std::uint32_t>::max())
    {
        error = "Xbox character source file is too large.";
        return false;
    }

    unsigned expected = 0;
    switch (kind)
    {
    case CharacterMeshSourceKind::Costume: expected = 10; break;
    case CharacterMeshSourceKind::Accessory: expected = 5; break;
    case CharacterMeshSourceKind::Armored: expected = 2; break;
    default:
        error = "Unsupported Xbox character source kind.";
        return false;
    }
    std::vector<CharacterMeshSection> chunks;
    if (!ParseEnvelope(bytes, {0, static_cast<std::uint32_t>(bytes.size())}, expected, chunks))
    {
        error = "Invalid Xbox character source envelope.";
        return false;
    }

    CharacterMeshSource candidate;
    if (kind == CharacterMeshSourceKind::Armored)
    {
        const auto texture = chunks[0];
        const auto meshes = chunks[1];
        chunks.clear();
        if (!ReadEmbeddedTexture(bytes, texture) || !ParseEnvelope(bytes, meshes, 7, chunks))
        {
            error = "Invalid Xbox armored model texture or mesh envelope.";
            return false;
        }
        candidate.embedded_textures.push_back({0, texture});
    }

    std::uint32_t shared_bones = 0;
    for (unsigned slot = 0; slot < chunks.size(); ++slot)
    {
        const auto range = chunks[slot];
        if (kind == CharacterMeshSourceKind::Accessory && (slot == 0 || slot == 2))
        {
            if (!ReadEmbeddedTexture(bytes, range))
            {
                error = "Invalid Xbox accessory texture envelope at slot " + std::to_string(slot) + '.';
                return false;
            }
            candidate.embedded_textures.push_back({slot, range});
            continue;
        }
        CharacterMeshSourcePart part{};
        part.source_slot = slot;
        part.bytes = range;
        if (const char* reason = ParsePart(bytes.subspan(range.offset, range.size), shared_bones, part))
        {
            error = "Xbox model slot " + std::to_string(slot) + ": " + reason;
            return false;
        }
        if (candidate.parts.empty())
            shared_bones = part.coordinates.size / kCoordinateSize;
        candidate.parts.push_back(std::move(part));
    }
    model = std::move(candidate);
    return true;
}
} // namespace MikuPan::Xbox
