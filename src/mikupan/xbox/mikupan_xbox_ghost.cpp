#include "mikupan_xbox_ghost.h"

#include "mikupan_xbox_component_import.h"
#include "mikupan_xbox_gallery_assets.h"
#include "enums.h"

#include <SDL3/SDL.h>
#include <bit>
#include <utility>

namespace MikuPanXbox
{
namespace
{
using MikuPan::Xbox::ComponentSourceFile;
using Bytes = std::vector<std::uint8_t>;
using ByteView = std::span<const std::uint8_t>;

// ISO and loose imports produce the same checked source set.
constexpr std::array<ComponentSourceFile, 26> Sources{{
    {"default.xbe", 1851392,
     "54cff7979d5b77a86c68ba09f9efd90335b465e38d39865a2a3a941b2c405def"},
    {"Media/tim/glist/m062_list.xp2", 36864,
     "c69286fa35f7ade0dc35a9e59cfd37d80cebede3daa808490c902ecd7eca41d9"},
    {"Media/tim/glist/rea25_list.xp2", 36864,
     "80882663dc8cb0be7812ae0e4cae77be617c84171955fa5762b8fce5d2017500"},
    {"Media/tim/glist/rea26_list.xp2", 36864,
     "5e128437b4121ea8dc6ab482dbf822293fffc8f5b04f81f67f4706e726ee516f"},
    {"Media/tim/glist/rea27_list.xp2", 36864,
     "6a9a6f2575e16f0a3d23831c67d297c7c4ee9e5760ecfe667fb333100909928b"},
    {"Media/tim/glist/rea28_list.xp2", 36864,
     "ffba8fa7b1ede05626776f7ffb3294163675a86a43d6a1ce74d0b2e0e35f57bc"},
    {"Media/tim/glist/rea29_list.xp2", 36864,
     "3e8022cb1dd36bcf44aef1cc0d89e0e03cb8a747670000fecd7386179b06a973"},
    {"Media/tim/glist/rea30_list.xp2", 36864,
     "02caa1038b96af33381ea0995ee6c1b50d610f86dec731c3760dacf43fdddb34"},
    {"Media/tim/glist/rea31_list.xp2", 36864,
     "cf3ab2e74cf56698065ab68e190e51cc32aec943dba288b9032589a8f740993d"},
    {"Media/tim/glist/rea32_list.xp2", 36864,
     "c581c5902788689a7a465685039cd8846a38d79d0fd2a45f2b9d9c6508dbb2d0"},
    {"Media/tim/glist/rea33_list.xp2", 36864,
     "ae1e7de2cea484d59344f3df711c5c216f95876ab6da0c1fbbc6187ee355564a"},
    {"Media/tim/glist/rea34_list.xp2", 36864,
     "7c0d336b1c591f9f91d5b12f2537a8956b9c44343a265fa9b811da1d98ccf886"},
    {"Media/tim/hint/rea_25.xp2", 69632,
     "7087f4268e64a2260819fb71d813d1eef5255d37fbf12fce26d094dcb4bb06a6"},
    {"Media/tim/hint/rea_26.xp2", 69632,
     "2b2e7dd96b27bb73443b06352539bdd7d7fd347df002027d9a1deeeb1c9f3cfa"},
    {"Media/tim/hint/rea_27.xp2", 69632,
     "79d8f52a85795895648b0b24b28e5f0299f0c0488ea454836a79a795703f4e83"},
    {"Media/tim/hint/rea_28.xp2", 69632,
     "c0316168dce96575eac859541524c11d8c91c6312b1b7e1fc5eb05fc9b112bbf"},
    {"Media/tim/hint/rea_29.xp2", 69632,
     "621dff15935295b3f11b4401d86a92239ae6898f3b53275b2438ffa0cb29bbcd"},
    {"Media/tim/hint/rea_30.xp2", 69632,
     "0a186261387999c9bdca2a1642aff061104c314eeeaccdb71a96a9f80f5560eb"},
    {"Media/tim/hint/rea_31.xp2", 69632,
     "2095429acb689378a3af72767fcec40a7b6b231ae03826c7e914114ddc861d65"},
    {"Media/tim/hint/rea_32.xp2", 69632,
     "0cba1ceb3ae47d72e9780cb8a8898999418954fdf571c4baf65350f9c1c3f78d"},
    {"Media/tim/hint/rea_33.xp2", 69632,
     "9b669e65910cf918ec6857f774dbd8e0b623cedd8ff9f73019f9a6e643a44df7"},
    {"Media/tim/hint/rea_34.xp2", 69632,
     "a518a91a16a73dc6c5aef275cda7fe6359a4aa59ca38f53c5bbb6953e65a0bf8"},
    {"Media/map_data/msn01map.obj", 266128,
     "bc76f27ecf403b06ad79e11ada7b8bde6cbae6f8703b44f98e36dc8e4b44fe37"},
    {"Media/map_data/msn02map.obj", 300360,
     "d6dbeb006687845aebbaa4d7834693cd5df0f666e1e8bca3b257188d7a806047"},
    {"Media/map_data/msn03map.obj", 316986,
     "6fdf00171f3ecc488f5c530a1cd70c9d5f8f9815fd3f55b72e3d21b1c80ea100"},
    {"Media/map_data/msn04map.obj", 329942,
     "f4aa18422da8a118573a9c9756d5fa00a257ca5d46af3e27348a1bb40ba6c7b5"},
}};

constexpr unsigned FirstThumbnailFile = 1;
constexpr unsigned FirstCaptureFile = FirstThumbnailFile + ExtraGhostCount;
constexpr unsigned FirstMapFile = FirstCaptureFile + ExtraGhostCount - 1;
constexpr unsigned FirstCaptureMarker = 175;
constexpr std::size_t FirstDescriptorOffset = 0x17bf2a;
constexpr std::size_t FirstPhotoCenterOffset = 0x17c948;
constexpr std::size_t PlacementSize = 28;

struct PlacementIndex
{
    std::uint8_t chapter;
    std::uint8_t room;
    unsigned file_offset;
};

constexpr std::array<PlacementIndex, ExtraGhostCount - 1> PlacementIndices{{
    {3, 22, 231704}, {1, 22, 196972}, {1, 7, 187976}, {1, 3, 186804},
    {2, 8, 290176}, {2, 2, 215068}, {3, 28, 25888}, {3, 25, 232072},
    {4, 31, 54720}, {2, 23, 227492},
}};

struct GhostSources
{
    std::array<Bytes, ExtraGhostCount> thumbnails;
    std::array<Bytes, ExtraGhostCount - 1> captures;
    std::array<HiddenGhostPlacement, ExtraGhostCount - 1> placements{};
    std::array<int, 8> sando_room_extension{};
    std::array<Bytes, 4> actions70;
    std::array<Bytes, 4> actions91;
};

GhostSources prepared;
bool ready = false;

std::uint16_t Read16(ByteView data, std::size_t at)
{
    return std::uint16_t(data[at]) | std::uint16_t(data[at + 1]) << 8;
}

std::uint32_t Read32(ByteView data, std::size_t at)
{
    return std::uint32_t(Read16(data, at)) | std::uint32_t(Read16(data, at + 2)) << 16;
}

float ReadFloat(ByteView data, std::size_t at)
{
    return std::bit_cast<float>(Read32(data, at));
}

bool LoadTexture(std::span<const std::uint8_t> data, std::size_t height, Bytes& result)
{
    auto textures = MikuPan::Xbox::DecodeXboxP8Textures(data, 1);
    if (!textures || textures->front().width != 256 || textures->front().height != height)
        return false;
    result = std::move(textures->front().rgba);
    return true;
}

bool LoadActions(ByteView map, Bytes& action70, Bytes& action91,
                 std::uint8_t& action91_clear_count)
{
    const auto table = Read32(map, 16);
    if (table > map.size() || map.size() - table < 92 * 4
        || Read32(map, table) != table + 92 * 4)
        return false;
    const auto first = Read32(map, table + 70 * 4);
    const auto second = Read32(map, table + 91 * 4);
    constexpr auto Action70Size = 28;
    constexpr auto Action91Size = 30;
    if (first > map.size() || second > map.size() || map.size() - first < Action70Size
        || map.size() - second < Action91Size)
        return false;

    // Action 91 starts with two two-byte occurrence checks following its
    // header. The second is CHK_CLEAR_COUNT and its operand comes from the disc.
    constexpr std::size_t ClearCountCheck = 6;
    if (Read16(map, second + 2) != 0x60 || map[second + 4] != CHK_EVENT
        || map[second + ClearCountCheck] != CHK_CLEAR_COUNT)
        return false;
    action91_clear_count = map[second + ClearCountCheck + 1];

    action70.assign(map.begin() + first, map.begin() + first + Action70Size);
    action91.assign(map.begin() + second, map.begin() + second + Action91Size);
    return true;
}

bool LoadPlacements(const Bytes& xbe, const std::array<Bytes, 4>& maps,
                    const std::array<std::uint8_t, 4>& action91_clear_counts,
                    std::array<HiddenGhostPlacement, ExtraGhostCount - 1>& placements)
{
    for (unsigned i = 0; i < placements.size(); ++i)
    {
        const auto& index = PlacementIndices[i];
        const ByteView location = ByteView(maps[index.chapter - 1]).subspan(index.file_offset,
                                                                           PlacementSize);
        const ByteView descriptor = ByteView(xbe).subspan(FirstDescriptorOffset + i * 18, 18);
        const ByteView center = ByteView(xbe).subspan(FirstPhotoCenterOffset + i * 16, 16);
        if (Read16(location, 18) != FirstXboxHiddenGhost + i || Read16(location, 16) != 0
            || Read16(descriptor, 0) != 6 || Read16(descriptor, 6) != 1000
            || (Read16(descriptor, 8) != 70 && Read16(descriptor, 8) != 91)
            || descriptor[10] != 1 || descriptor[11] != 103 + i
            || descriptor[13] != FirstCaptureMarker + i)
            return false;
        auto& entry = placements[i];
        entry.chapter = index.chapter;
        entry.room = index.room;
        entry.required_clear_count = Read16(descriptor, 8) == 91
            ? action91_clear_counts[index.chapter - 1] : 0;
        entry.placement = {
            ReadFloat(location, 0), ReadFloat(location, 4),
            Read16(location, 8), std::bit_cast<std::int16_t>(Read16(location, 10)),
            Read16(location, 12), Read16(location, 14), Read16(location, 16),
            Read16(location, 18), std::bit_cast<std::int16_t>(Read16(location, 20)),
            std::bit_cast<std::int16_t>(Read16(location, 22)), location[24]
        };
        entry.descriptor = {
            Read16(descriptor, 0), Read16(descriptor, 2), Read16(descriptor, 4),
            Read16(descriptor, 6), Read16(descriptor, 8), descriptor[10], descriptor[11],
            descriptor[12], descriptor[13], descriptor[14], descriptor[15], descriptor[16]
        };
        for (unsigned c = 0; c < 4; ++c)
            entry.photo_center[c] = ReadFloat(center, c * 4);
    }
    return true;
}
} // namespace

void PrepareGhostSources(const std::filesystem::path& binary)
{
    using namespace MikuPan::Xbox;
    ready = false;
    prepared = {};
    const auto cache = binary / ".mikupan-xbox" / "ghost-source-v1";
    std::string error;
    const auto result = PrepareVerifiedComponentFiles(binary, cache, Sources, Sources[0].size,
                                                      Sources[0].sha256, &error);
    if (result == ComponentImportResult::NoSource)
        return;
    if (result != ComponentImportResult::Imported && result != ComponentImportResult::Cached)
    {
        SDL_Log("Japanese Xbox ghost resources are unavailable: %s", error.c_str());
        return;
    }

    const auto read = [&](unsigned source) {
        return ReadVerifiedComponentSource(binary, cache, Sources, Sources[source].relative_path);
    };
    GhostSources candidate;
    std::array<Bytes, 4> maps;
    std::array<std::uint8_t, 4> action91_clear_counts{};
    for (unsigned i = 0; i < maps.size(); ++i)
    {
        auto map = read(FirstMapFile + i);
        if (!map || !LoadActions(*map, candidate.actions70[i], candidate.actions91[i],
                                 action91_clear_counts[i]))
        {
            SDL_Log("Japanese Xbox ghost actions could not be decoded for chapter %u.", i + 1);
            return;
        }
        maps[i] = std::move(*map);
    }
    const auto xbe = read(0);
    if (!xbe || !LoadPlacements(*xbe, maps, action91_clear_counts, candidate.placements))
    {
        SDL_Log("Japanese Xbox ghost placements could not be decoded.");
        return;
    }

    // The verified third-night map appends a type-2 boundary record to
    // room 25 on floor 1, covering the Xbox ghost's location.
    constexpr std::size_t SandoAreaTypeOffset = 31832;
    constexpr std::size_t SandoAreaOffset = 32060;
    const ByteView third_night = maps[2];
    if (third_night.size() < SandoAreaOffset + candidate.sando_room_extension.size() * 4
        || third_night[SandoAreaTypeOffset] != 2)
        return;
    for (std::size_t i = 0; i < candidate.sando_room_extension.size(); ++i)
        candidate.sando_room_extension[i] = std::bit_cast<std::int32_t>(
            Read32(third_night, SandoAreaOffset + i * 4));
    for (unsigned i = 0; i < candidate.thumbnails.size(); ++i)
    {
        auto source = read(FirstThumbnailFile + i);
        if (!source || !LoadTexture(*source, 128, candidate.thumbnails[i]))
        {
            SDL_Log("Japanese Xbox ghost thumbnail %u could not be decoded.", i);
            return;
        }
    }
    for (unsigned i = 0; i < candidate.captures.size(); ++i)
    {
        auto source = read(FirstCaptureFile + i);
        if (!source || !LoadTexture(*source, 256, candidate.captures[i]))
        {
            SDL_Log("Japanese Xbox ghost capture %u could not be decoded.", i);
            return;
        }
    }
    prepared = std::move(candidate);
    ready = true;
}

bool GhostSourcesReady()
{
    return ready;
}

std::span<HiddenGhostPlacement> HiddenGhostPlacements()
{
    return ready ? std::span<HiddenGhostPlacement>(prepared.placements) : std::span<HiddenGhostPlacement>();
}

std::span<const int> SandoRoomExtension()
{
    if (!UsesXboxGhostList())
        return {};
    return prepared.sando_room_extension;
}

std::span<const std::uint8_t> HiddenGhostCaptureRgba(unsigned marker)
{
    const unsigned i = marker - FirstCaptureMarker;
    if (!ready || i >= prepared.captures.size())
        return {};
    return prepared.captures[i];
}

std::span<const std::uint8_t> GhostListThumbnailRgba(unsigned extra)
{
    if (!ready || extra >= prepared.thumbnails.size())
        return {};
    return prepared.thumbnails[extra];
}

std::uint8_t* HiddenGhostAction(unsigned chapter, unsigned action)
{
    if (!ready || chapter == 0 || chapter > 4)
        return nullptr;
    if (action == 70)
        return prepared.actions70[chapter - 1].data();
    if (action == 91)
        return prepared.actions91[chapter - 1].data();
    return nullptr;
}
} // namespace MikuPanXbox
