#include "mikupan_xbox_character_mesh_layout.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>

namespace MikuPan::Xbox
{
namespace
{
using ByteView = std::span<const std::uint8_t>;
using ByteBuffer = std::span<std::uint8_t>;

constexpr std::uint32_t kPartHeaderBytes = 40;
constexpr std::uint32_t kCoordinateBytes = 224;
constexpr std::uint32_t kSourceMaterialBytes = 144;
constexpr std::uint32_t kOutputMaterialBytes = 176;
constexpr std::uint32_t kPheadSourceBytes = 52;
constexpr std::uint32_t kPheadOutputBytes = 64;
constexpr std::uint32_t kMaxBlocks = 256;
constexpr std::uint32_t kMaxMaterialCount = 65535;
constexpr std::uint32_t kMaxWeightedRows = 256;
constexpr std::uint32_t kWeightedOffsetLimit = 2000;
constexpr std::uint32_t kTextureSlotOffset = 72;
constexpr std::uint32_t kSourceNameOffset = 76;
constexpr std::uint32_t kSourceNameBytes = 12;
constexpr std::uint32_t kCacheOnOffset = 80;
constexpr float kSpecularScale = 0.2f; // 0x3e4ccccd, pinned JP XBE 0x15c18c.
constexpr std::array<std::uint32_t, 9> kPheadPointerWords{2, 3, 4, 6, 7, 8, 10, 11, 12};
constexpr std::array<std::uint32_t, 13> kSyntheticPheadWords{3, 4, 0, 0, 0, 4,
                                                             0, 0, 0, 4, 0, 0, 0};

struct MaterialColour
{
    std::uint32_t output_offset;
    std::uint32_t source_offset;
    float rgb_scale;
    bool scale_alpha;
};

// Match write_material's output order and the native-load conversion in
// verify_render_contracts.py.
constexpr std::array<MaterialColour, 4> kMaterialColours{{
    {16, 16, 0.5f, false}, // ambient
    {32, 0, 1.0f, true},   // diffuse, alpha * 128
    {48, 32, kSpecularScale, false},
    {64, 48, 0.25f, false}, // emission
}};

std::uint32_t Read16(ByteView bytes, std::size_t at)
{
    return std::uint32_t(bytes[at]) | std::uint32_t(bytes[at + 1]) << 8;
}

std::uint32_t Read32(ByteView bytes, std::size_t at)
{
    return Read16(bytes, at) | Read16(bytes, at + 2) << 16;
}

float ReadFloat(ByteView bytes, std::size_t at)
{
    return std::bit_cast<float>(Read32(bytes, at));
}

void Write16(ByteBuffer bytes, std::size_t at, std::uint32_t value)
{
    bytes[at] = static_cast<std::uint8_t>(value);
    bytes[at + 1] = static_cast<std::uint8_t>(value >> 8);
}

void Write32(ByteBuffer bytes, std::size_t at, std::uint32_t value)
{
    Write16(bytes, at, value);
    Write16(bytes, at + 2, value >> 16);
}

void WriteFloat(ByteBuffer bytes, std::size_t at, float value)
{
    Write32(bytes, at, std::bit_cast<std::uint32_t>(value));
}

bool Contains(std::size_t total, CharacterMeshSection range)
{
    return range.offset <= total && range.size <= total - range.offset;
}

std::uint32_t Align16(std::uint32_t size)
{
    return (size + 15u) & ~15u;
}

bool PadTo16(std::vector<std::uint8_t>& output, std::string& error)
{
    const auto aligned = (output.size() + 15u) & ~std::size_t(15);
    if (aligned > std::numeric_limits<std::uint32_t>::max())
    {
        error = "PC character mesh layout exceeds the 32-bit offset range.";
        return false;
    }
    output.resize(aligned, 0);
    return true;
}

bool AppendSection(std::vector<std::uint8_t>& output, ByteView bytes,
                   std::uint32_t& offset, std::string& error)
{
    if (output.size() % 16 != 0)
    {
        error = "PC character mesh layout section is not 16-byte aligned.";
        return false;
    }
    if (output.size() > std::numeric_limits<std::uint32_t>::max() ||
        bytes.size() > std::numeric_limits<std::uint32_t>::max() - output.size())
    {
        error = "PC character mesh layout section exceeds the 32-bit offset range.";
        return false;
    }
    offset = static_cast<std::uint32_t>(output.size());
    output.insert(output.end(), bytes.begin(), bytes.end());
    return PadTo16(output, error);
}

bool IsValidPhead(const std::array<std::uint32_t, 13>& words)
{
    return words[0] == 3 && words[1] == 4 && words[5] == 4 && words[9] == 4 &&
           words[4] == 0 && words[6] == 0 && words[7] == 0 && words[8] == 0;
}

// pUniqList remains zero, so the palette mapper does not normalize these rows
// at runtime. Rewrite each cumulative vOff in place, for the position bank and
// then the normal bank.
bool NormalizeWeightedBank(ByteBuffer output, std::uint32_t block_end, std::uint32_t& at,
                           std::uint32_t& normalized, std::string& error)
{
    if (at > block_end || block_end - at < 4)
    {
        error = "Weighted vector bank is outside the copied vector block.";
        return false;
    }
    const auto rows = Read32(output, at);
    if (rows > kMaxWeightedRows || rows > (block_end - at - 4) / 8)
    {
        error = "Invalid weighted vector row count.";
        return false;
    }
    const auto end = at + 4 + rows * 8;
    std::uint32_t total = 0;
    for (std::uint32_t row = 0; row < rows; ++row)
    {
        const auto record = at + 4 + row * 8;
        const auto count = Read16(output, record + 4);
        const auto original = Read16(output, record + 6);
        if (original != 0)
        {
            error = "Weighted vector row already has a non-zero vOff.";
            return false;
        }
        if (total != original)
            ++normalized;
        if (total > std::numeric_limits<std::uint16_t>::max())
        {
            error = "Weighted vector vOff exceeds 16 bits.";
            return false;
        }
        Write16(output, record + 6, total);
        total += count;
        if (total > kWeightedOffsetLimit)
        {
            error = "Weighted vector vOff total exceeds the PC limit.";
            return false;
        }
    }
    at = end;
    return true;
}
} // namespace

bool AppendCharacterMeshLayoutMaterial(std::span<const std::uint8_t> source_material,
                                       std::vector<std::uint8_t>& output,
                                       std::string& error)
{
    error.clear();
    if (source_material.size() != kSourceMaterialBytes)
    {
        error = "Xbox character material must be 144 bytes.";
        return false;
    }

    std::array<std::uint8_t, kOutputMaterialBytes> material{};
    const auto texture =
        std::bit_cast<std::int32_t>(Read32(source_material, kTextureSlotOffset));
    Write32(material, 0, texture >= 0 ? 1u : 0u);
    std::ranges::copy(source_material.subspan(kSourceNameOffset, kSourceNameBytes),
                      material.begin() + 4);

    for (const auto& colour : kMaterialColours)
    {
        for (std::uint32_t component = 0; component < 4; ++component)
        {
            auto value = ReadFloat(source_material, colour.source_offset + component * 4);
            if (!std::isfinite(value))
            {
                error = "Xbox character material has a non-finite component.";
                return false;
            }
            if (component < 3)
                value *= colour.rgb_scale;
            else if (colour.scale_alpha)
                value *= 128.0f;
            if (!std::isfinite(value))
            {
                error = "Xbox character material component overflows the PC layout.";
                return false;
            }
            WriteFloat(material, colour.output_offset + component * 4, value);
        }
    }
    Write32(material, kCacheOnOffset, std::numeric_limits<std::uint32_t>::max());
    output.insert(output.end(), material.begin(), material.end());
    return true;
}

bool WriteCharacterMeshLayoutPrefix(std::span<const std::uint8_t> source_part,
                                    const CharacterMeshSourcePart& part,
                                    std::vector<std::uint8_t>& output_part,
                                    CharacterMeshLayoutPrefix& prefix,
                                    std::string& error)
{
    error.clear();
    output_part.clear();
    prefix = {};

    auto fail = [&](std::string message) {
        output_part.clear();
        prefix = {};
        error = std::move(message);
        return false;
    };

    if (source_part.size() > std::numeric_limits<std::uint32_t>::max() ||
        part.bytes.size != source_part.size())
        return fail("Character mesh part bytes do not match the inspected part.");
    if (source_part.size() < kPartHeaderBytes || Read32(source_part, 0) != 0x1060 ||
        Read32(source_part, 4) != 0 || Read32(source_part, 8) > 1)
        return fail("Unsupported Xbox character mesh part header.");
    if (Read32(source_part, 8) != part.native_kind)
        return fail("Character mesh native kind does not match the source part.");

    const auto block_count = static_cast<std::uint32_t>(part.primitive_roots.size());
    if (block_count == 0 || block_count > kMaxBlocks ||
        Read32(source_part, 36) != block_count)
        return fail("Invalid character mesh root table.");
    for (std::uint32_t root = 0; root < block_count; ++root)
    {
        if (Read32(source_part, kPartHeaderBytes + root * 4) != part.primitive_roots[root])
            return fail("Character mesh root table does not match the source part.");
    }

    if (part.materials.size == 0 || part.materials.size % kSourceMaterialBytes != 0 ||
        !Contains(source_part.size(), part.materials))
        return fail("Invalid character mesh material section.");
    const auto material_count = part.materials.size / kSourceMaterialBytes;
    if (material_count == 0 || material_count > kMaxMaterialCount ||
        Read32(source_part, 12) != material_count)
        return fail("Invalid character mesh material count.");

    if (part.coordinates.size % kCoordinateBytes != 0)
        return fail("Invalid character mesh coordinate section.");
    if (part.coordinates.size != 0)
    {
        if (part.coordinates.offset == 0 || !Contains(source_part.size(), part.coordinates) ||
            Read32(source_part, 24) != part.coordinates.offset)
            return fail("Character mesh coordinates do not match the source part.");
    }
    else if (Read32(source_part, 24) != 0)
    {
        return fail("Character mesh coordinate header disagrees with the inspected part.");
    }

    std::array<std::uint32_t, 13> phead_words{};
    bool synthetic_phead = false;
    if (part.phead.size == 0)
    {
        if (Read32(source_part, 32) != 0)
            return fail("Character mesh PHEAD header disagrees with the inspected part.");
        phead_words = kSyntheticPheadWords;
        synthetic_phead = true;
    }
    else
    {
        if (part.phead.size != kPheadSourceBytes || !Contains(source_part.size(), part.phead) ||
            Read32(source_part, 32) != part.phead.offset)
            return fail("Invalid character mesh PHEAD section.");
        for (std::uint32_t word = 0; word < phead_words.size(); ++word)
            phead_words[word] = Read32(source_part, part.phead.offset + word * 4);
        if (!std::ranges::equal(phead_words, part.phead_words))
            return fail("Character mesh PHEAD words do not match the inspected part.");
    }
    if (!IsValidPhead(phead_words))
        return fail("Unsupported character mesh PHEAD vector layout.");

    bool has_vectors = false;
    std::uint32_t vector_start = 0;
    std::uint32_t vector_last = 0;
    for (const auto word : kPheadPointerWords)
    {
        if (phead_words[word] == 0)
            continue;
        if (!has_vectors)
        {
            vector_start = phead_words[word];
            vector_last = phead_words[word];
            has_vectors = true;
        }
        else
        {
            vector_start = std::min(vector_start, phead_words[word]);
            vector_last = std::max(vector_last, phead_words[word]);
        }
    }

    std::uint32_t vector_end = 0;
    if (has_vectors)
    {
        std::uint32_t first_root = std::numeric_limits<std::uint32_t>::max();
        for (const auto root : part.primitive_roots)
        {
            if (root != 0)
                first_root = std::min(first_root, root);
        }
        if (first_root == std::numeric_limits<std::uint32_t>::max() ||
            vector_start < part.phead.offset + kPheadSourceBytes ||
            vector_start >= first_root || vector_last >= first_root ||
            !Contains(source_part.size(), {vector_start, first_root - vector_start}))
            return fail("Invalid character mesh vector block.");
        if (part.vector_data.offset != vector_start ||
            part.vector_data.size != first_root - vector_start)
            return fail("Character mesh vector block does not match the inspected part.");
        vector_end = first_root;
    }
    else if (part.vector_data.offset != 0 || part.vector_data.size != 0)
    {
        return fail("Character mesh vector header disagrees with the inspected part.");
    }

    std::vector<std::uint8_t> result;
    result.assign(Align16(24u + block_count * 4u), 0);

    std::uint32_t coordinate_offset = 0;
    std::string reason;
    if (part.coordinates.size != 0)
    {
        const auto coordinates =
            source_part.subspan(part.coordinates.offset, part.coordinates.size);
        if (!AppendSection(result, coordinates, coordinate_offset, reason))
            return fail(std::move(reason));
    }

    if (!PadTo16(result, reason))
        return fail(std::move(reason));
    const auto material_offset = static_cast<std::uint32_t>(result.size());
    for (std::uint32_t index = 0; index < material_count; ++index)
    {
        const auto source_material = source_part.subspan(
            static_cast<std::size_t>(part.materials.offset) +
                static_cast<std::size_t>(index) * kSourceMaterialBytes,
            kSourceMaterialBytes);
        if (!AppendCharacterMeshLayoutMaterial(source_material, result, reason))
            return fail(std::move(reason));
        if (!PadTo16(result, reason))
            return fail(std::move(reason));
    }

    const std::array<std::uint8_t, kPheadOutputBytes> empty_phead{};
    std::uint32_t phead_offset = 0;
    if (!AppendSection(result, empty_phead, phead_offset, reason))
        return fail(std::move(reason));

    std::uint32_t vector_offset = 0;
    if (has_vectors)
    {
        const auto vector_bytes =
            source_part.subspan(vector_start, vector_end - vector_start);
        if (!AppendSection(result, vector_bytes, vector_offset, reason))
            return fail(std::move(reason));
        for (const auto word : kPheadPointerWords)
        {
            if (phead_words[word] == 0)
                continue;
            const auto relative = phead_words[word] - vector_start;
            const auto relocated = std::uint64_t(vector_offset) + relative;
            if (relocated >= std::uint64_t(vector_offset) + (vector_end - vector_start) ||
                relocated > std::numeric_limits<std::uint32_t>::max())
                return fail("Relocated character mesh vector pointer is out of range.");
            phead_words[word] = static_cast<std::uint32_t>(relocated);
        }
    }

    std::uint32_t normalized = 0;
    if (phead_words[12] != 0)
    {
        const auto block_end64 = std::uint64_t(vector_offset) + (vector_end - vector_start);
        if (!has_vectors || block_end64 > std::numeric_limits<std::uint32_t>::max() ||
            phead_words[12] < vector_offset || phead_words[12] >= block_end64)
            return fail("Relocated weighted-vector bank is out of range.");
        auto at = phead_words[12];
        const auto block_end = static_cast<std::uint32_t>(block_end64);
        if (!NormalizeWeightedBank(result, block_end, at, normalized, reason) ||
            !NormalizeWeightedBank(result, block_end, at, normalized, reason))
            return fail(std::move(reason));
    }

    for (std::uint32_t word = 0; word < phead_words.size(); ++word)
        Write32(result, phead_offset + word * 4, phead_words[word]);

    Write32(result, 0, 0x1050);
    result[4] = 0;
    result[5] = 0;
    Write16(result, 6, material_count);
    Write32(result, 8, coordinate_offset);
    Write32(result, 12, material_offset);
    Write32(result, 16, phead_offset);
    Write32(result, 20, block_count);

    if (result.size() > std::numeric_limits<std::uint32_t>::max())
        return fail("PC character mesh layout exceeds the 32-bit offset range.");

    prefix.byte_size = static_cast<std::uint32_t>(result.size());
    prefix.root_table_offset = 24;
    prefix.block_count = block_count;
    prefix.native_kind = part.native_kind;
    prefix.coordinate_offset = coordinate_offset;
    prefix.coordinate_count = part.coordinates.size / kCoordinateBytes;
    prefix.material_offset = material_offset;
    prefix.material_count = material_count;
    prefix.phead_offset = phead_offset;
    prefix.vector_offset = vector_offset;
    prefix.vector_size = has_vectors ? vector_end - vector_start : 0;
    prefix.source_vector_offset = has_vectors ? vector_start : 0;
    prefix.normalized_weighted_offsets = normalized;
    prefix.synthetic_phead = synthetic_phead;
    prefix.phead_words = phead_words;
    output_part = std::move(result);
    return true;
}
} // namespace MikuPan::Xbox
