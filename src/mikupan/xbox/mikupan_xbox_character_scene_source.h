#pragma once

#include "mikupan_xbox_component_import.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace MikuPan::Xbox
{
// The pinned Japanese Xbox resource table has 53 Miku scenes. Scene 1340 has
// no actor MIME group in either revision, so miku-all-scene-contracts binds 52
// m000 groups (49 unique byte sequences) to the remaining scenes.
inline constexpr std::size_t MikuSceneMimeSourceCount = 52;

// Complete verified SCN files are retained below the game binary folder.
// Extracted actor groups live in memory. No Xbox payload is compiled in.
inline constexpr std::string_view MikuSceneMimeSourceCacheRelativePath =
    ".mikupan-xbox/character-scene-source-v1";

struct MikuSceneMimeSource
{
    std::uint32_t scene = 0;
    std::uint32_t xbox_resource_id = 0;
    std::uint32_t ps2_logical_index = 0;
    std::uint32_t ps2_physical_index = 0;
    // Actual XDVDFS entry length. This is the complete SCN file, not the
    // reconstructed PS2 container length recorded by the contract.
    std::uint32_t xbox_scene_bytes = 0;
    // Index of m000 in the actor motion table; the same value is verified
    // against the actor MIME table's matching name.
    std::uint32_t actor_slot = 0;
    std::uint32_t mime_count = 0;
    std::uint32_t group_bytes = 0;
    // Actual XDVDFS entry path. The contract's leading slash is omitted
    // because Xdvdfs and ComponentSourceFile use disc-relative paths.
    std::string_view xbox_path;
    std::string_view classic_scene_sha256;
    std::string_view classic_group_sha256;
    std::string_view xbox_scene_sha256;
    std::string_view group_sha256;
};

// Exact 52-binding manifest copied from miku-all-scene-contracts.json plus the
// prepared resource map's actual XDVDFS entry lengths. Sorted by scene number.
std::span<const MikuSceneMimeSource> MikuSceneMimeSources();
inline std::span<const MikuSceneMimeSource> MikuSceneMimeSourceManifest()
{
    return MikuSceneMimeSources();
}

// nullptr for scene 1340 and any scene outside the 52 prepared bindings.
const MikuSceneMimeSource* FindMikuSceneMimeSource(std::uint32_t scene);

// Extracts the nested m000 MIME actor PAK from one complete Xbox SCN image.
// The whole-scene length and SHA-256, both actor tables, the group length and
// SHA-256, and the MIME leaf envelopes are checked before returning bytes.
// On success `group` is the exact raw actor PAK, including its leaf headers and
// FF tail, ready for the existing writable-PS2-memory replacement path.
bool ExtractMikuSceneMimeGroup(std::span<const std::uint8_t> scene,
                               const MikuSceneMimeSource& source,
                               std::vector<std::uint8_t>& group,
                               std::string* error = nullptr);

// Imports the 52 complete SCN files from the player's loose source tree or a
// matching Japanese XISO with PrepareVerifiedComponentFiles(), then extracts
// and authenticates all 52 m000 groups. Both calls clear any previous prepared
// view first. `cache_directory` must stay below `binary`; the existing import
// rejects escaping paths and reparse points. No source is embedded.
ComponentImportResult PrepareMikuSceneMimeSources(
    const std::filesystem::path& binary,
    const std::filesystem::path& cache_directory,
    std::string* error = nullptr);

ComponentImportResult PrepareMikuSceneMimeSources(
    const std::filesystem::path& binary,
    std::string* error = nullptr);

// True only after PrepareMikuSceneMimeSources() verified all 52 bindings.
bool MikuSceneMimeSourcesPrepared();

// Empty before a successful prepare. Returned spans remain valid until the next
// prepare call. A lookup by hash returns one of the 49 unique group images.
std::span<const std::uint8_t> PreparedMikuSceneMimeGroup(std::uint32_t scene);
std::span<const std::uint8_t> PreparedMikuSceneMimeGroupByHash(
    std::string_view group_sha256);
std::size_t PreparedMikuSceneMimeGroupCount();

// Prepare and the accessors assume the single startup/loading thread used by
// the existing component caches; they do not add cross-thread synchronization.
} // namespace MikuPan::Xbox
