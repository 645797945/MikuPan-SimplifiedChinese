#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace MikuPan::Xbox
{
enum class CharacterMeshSourceKind { Costume, Accessory, Armored };

struct CharacterMeshSection
{
    std::uint32_t offset = 0;
    std::uint32_t size = 0;
};

struct CharacterMeshSourceTexture
{
    unsigned source_slot = 0;
    CharacterMeshSection bytes;
};

struct CharacterMeshPrimitive
{
    unsigned root = 0;
    std::uint32_t category = 0;
    CharacterMeshSection bytes;
};

struct CharacterSourceMesh
{
    unsigned root = 0;
    std::uint32_t category = 0;
    std::uint32_t flags = 0;
    std::uint32_t material = 0;
    std::int32_t source_texture = -1;
    std::uint32_t vertex_count = 0;
    std::uint32_t vertex_stride = 0;
    std::uint32_t index_count = 0;
    CharacterMeshSection unit;
    CharacterMeshSection vertices;
    CharacterMeshSection indices;
    CharacterMeshSection reference_pairs;
};

struct CharacterMeshSourcePart
{
    unsigned source_slot = 0;
    std::uint32_t native_kind = 0;
    // The part starts at this absolute file offset. The ranges below are
    // relative to the start of this part, as are its native PHEAD pointers.
    CharacterMeshSection bytes;
    CharacterMeshSection coordinates;
    CharacterMeshSection materials;
    CharacterMeshSection phead;
    CharacterMeshSection vector_data;
    CharacterMeshSection vertex_stream;
    std::array<std::uint32_t, 13> phead_words{};
    std::vector<std::uint32_t> primitive_roots;
    std::vector<CharacterMeshPrimitive> primitives;
    std::vector<CharacterSourceMesh> meshes;
};

struct CharacterMeshSource
{
    std::vector<CharacterMeshSourcePart> parts;
    std::vector<CharacterMeshSourceTexture> embedded_textures;
};

// Inspects raw Japanese Xbox 1060 sources. Returned offsets are valid against
// these same bytes. Parsing does not copy model or texture payloads.
bool ParseCharacterMeshSource(std::span<const std::uint8_t> bytes, CharacterMeshSourceKind kind,
                              CharacterMeshSource& model, std::string& error);
} // namespace MikuPan::Xbox
