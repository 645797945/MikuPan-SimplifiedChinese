#include "mikupan_xbox_scene.h"
#include "mikupan_xbox_scene_assets.h"
#include "mikupan_xbox_player.h"
#include "mikupan_xbox_character_cache.h"
#include "mikupan_xbox_character_scene_source.h"
#include "graphics/graph3d/gra3d.h"
#include "graphics/motion/mdldat.h"
#include "mikupan/mikupan_memory.h"
#include "mikupan/debug/mikupan_logging_c.h"
#include "mikupan/rendering/mikupan_font_identity.h"
#include <array>
#include <cstring>
#include <string>
#include <vector>

namespace MikuPan::Xbox
{
namespace
{
struct State
{
    uint8_t* data = nullptr;
    size_t allocation = 0;
    int scene_no = -1;
    const SceneAssets::Spec* spec = nullptr;
    std::vector<uint8_t> original;
    bool capture_attempted = false, verified = false, no_miku = false;
    bool xbox = false, initialized = false;
    uint64_t model_generation = 0;
    std::string error, logged_error;
};
std::array<State, 2> states{};

State* FindState(SCENE_CTRL* scene)
{
    for (unsigned i = 0; i < 2; ++i) if (scene == &scene_ctrl[i]) return &states[i];
    return nullptr;
}
uint32_t Le32(const uint8_t* p)
{
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
bool Span(size_t offset, size_t length, size_t total)
{
    return offset <= total && length <= total - offset;
}
size_t Align16(size_t n) { return (n + 15) & ~size_t(15); }
bool NoMikuHeader(const uint8_t* data, size_t size)
{
    if (size < 52 || Le32(data) != 9) return false;
    const size_t header = Le32(data + 16), end = Le32(data + 20);
    if (header < 52 || end < header || !Span(header, end - header, size) || end - header < 16)
        return false;
    const unsigned count = unsigned(data[header + 8]) | unsigned(data[header + 9]) << 8;
    if (count > 4 || !Span(header + 16, count * 4, end)) return false;
    for (unsigned i = 0; i < count; ++i)
        if (std::memcmp(data + header + 16 + i * 4, "m000", 4) == 0) return false;
    return true;
}
bool Fail(std::string& error, const char* text)
{
    error = text;
    return false;
}
bool NoOtherSceneOverlap(SCENE_CTRL* scene, const State& state)
{
    const uintptr_t begin = uintptr_t(state.data), end = begin + state.allocation;
    for (unsigned i = 0; i < 2; ++i)
    {
        const auto& other = states[i];
        if (&scene_ctrl[i] == scene || !scene_ctrl[i].init_flg || !other.data || !other.allocation) continue;
        const uintptr_t other_begin = uintptr_t(other.data), other_end = other_begin + other.allocation;
        if (begin < other_end && other_begin < end) return false;
    }
    return true;
}
bool ValidateMimeGroup(const std::vector<uint8_t>& group, const SceneAssets::Spec& spec,
                       std::string& error)
{
    if (group.size() < 16 || Le32(group.data()) != spec.mime_count || !spec.mime_count
        || spec.mime_count > 20 || manmdl_dat[0].cdat != nullptr
        || !MikuPan_IsPs2MemorySpan(pmanmpk[0], 16) || pmanmpk[0][0] != 10)
        return Fail(error, "Prepared scene MIME or loaded player contract is invalid.");
    std::array<bool, 10> seen{};
    size_t scratch = Align16(sizeof(MIME_CTRL) * 20);
    scratch = Align16(scratch + sizeof(WMIM_CTRL) * 10);
    scratch = Align16(scratch + sizeof(MIME_DAT) * 20);
    size_t at = 16;
    for (unsigned i = 0; i < spec.mime_count; ++i)
    {
        if (!Span(at, 16, group.size())) return Fail(error, "Truncated prepared scene MIME PAK.");
        const size_t length = Le32(group.data() + at);
        at += 16;
        if (length < 32 || (length & 3) || !Span(at, length, group.size()))
            return Fail(error, "Invalid prepared scene MIME leaf size.");
        const auto* mime = group.data() + at;
        const uint32_t keys = Le32(mime + 8), frames = Le32(mime + 12);
        const uint32_t part = Le32(mime + 16), flags = Le32(mime + 20);
        if (Le32(mime) != 0x454d494d || Le32(mime + 4) || part >= 10 || !keys
            || !Span(32, size_t(keys) * 8, length))
            return Fail(error, "Prepared scene MIME is mapped or has an invalid header.");
        auto* sgd = static_cast<HeaderSection*>(GetFileInPak(pmanmpk[0], int(part)));
        if (!MikuPan_IsPs2MemorySpan(sgd, sizeof(HeaderSection)) || sgd->VersionID != 0x1050 || !sgd->MAPFLAG)
            return Fail(error, "Prepared scene MIME target model is not mapped.");
        const auto* ph = reinterpret_cast<const PHEAD*>(GetPHead(sgd));
        if (!MikuPan_IsPs2MemorySpan(ph, sizeof(PHEAD)) || !ph->pUniqVertex || ph->pUniqNormal <= ph->pUniqVertex)
            return Fail(error, "Prepared scene MIME target position region is invalid.");
        const size_t bytes = uint32_t(ph->pUniqNormal - ph->pUniqVertex);
        if ((bytes & 15) || !MikuPan_IsPs2MemorySpan(MikuPan_GetHostPointer(ph->pUniqVertex), bytes))
            return Fail(error, "Prepared scene MIME target position span is invalid.");
        if (!seen[part]) scratch += bytes;
        seen[part] = true;
        for (unsigned key = 0; key < keys; ++key)
        {
            const size_t wave = Le32(mime + 32 + size_t(key) * 8);
            const size_t key_offset = Le32(mime + 36 + size_t(key) * 8);
            if ((!(flags & 1) && !Span(wave, size_t(frames) * 4, length)) || !Span(key_offset, 16, length))
                return Fail(error, "Prepared scene MIME wave/key offset is invalid.");
            const unsigned blocks = Le32(mime + key_offset);
            if (blocks > length / 16) return Fail(error, "Prepared scene MIME block count is invalid.");
            size_t block = key_offset + 16;
            for (unsigned n = 0; n < blocks; ++n)
            {
                if (!Span(block, 16, length)) return Fail(error, "Truncated prepared scene MIME key block.");
                const size_t count = Le32(mime + block), target = Le32(mime + block + 4);
                if (!count || target > bytes / 16 || count > bytes / 16 - target
                    || !Span(block + 16, count * 16, length))
                    return Fail(error, "Prepared scene MIME exceeds the selected model positions.");
                block += 16 + count * 16;
            }
        }
        at += length;
    }
    if (group.size() - at > 32) return Fail(error, "Invalid prepared scene MIME tail size.");
    for (; at < group.size(); ++at) if (group[at] != 255) return Fail(error, "Invalid prepared scene MIME tail.");
    const uint32_t scratch_address = MIM_BUF_BASE_ADDRESS + spec.actor_slot * 0x10000;
    if (spec.actor_slot >= 4 || scratch > 0x10000
        || !MikuPan_IsPs2MemorySpan(MikuPan_GetHostPointer(scratch_address), scratch))
        return Fail(error, "Prepared scene MIME exceeds the actor scratch stride.");
    return true;
}
bool SelectMimes(SCENE_CTRL* scene, State& state, std::string& error)
{
    const bool xbox = LoadedMikuAppearance() != 0;
    if (!xbox && !state.xbox) return true; // Classic bytes and behavior stay on the original path.
    if (state.data != reinterpret_cast<uint8_t*>(scene->scn_data_addr) || state.scene_no != scene->scene_no)
        return Fail(error, "Prepared scene allocation identity changed.");
    if (xbox && state.no_miku) return true;
    if (!state.verified || !state.spec) return Fail(error, state.error.empty()
        ? "Prepared Miku scene has no verified source capture." : state.error.c_str());
    const auto& spec = *state.spec;
    if (!spec.mime_count) return true; // Verified scene1340 has no MIME in either version.
    const uint64_t generation = xbox ? LoadedMikuGeneration() : 0;
    if (state.xbox == xbox && (!xbox || state.model_generation == generation)) return true;
    if (state.initialized && scene->init_flg)
        return Fail(error, "A live scene must finish before changing its model/MIME binding.");
    if (!NoOtherSceneOverlap(scene, state)) return Fail(error, "Prepared scene overlaps another initialized scene allocation.");
    if (!Span(spec.group_offset, spec.group_capacity, state.allocation)
        || state.original.size() != spec.group_capacity)
        return Fail(error, "Prepared scene MIME destination span changed.");
    auto* target = state.data + spec.group_offset;
    if (xbox)
    {
        std::vector<uint8_t> group;
        CharacterAssetInfo info;
        const auto imported = PreparedMikuSceneMimeGroup(spec.scene);
        if (!imported.empty())
        {
            group.assign(imported.begin(), imported.end());
            info = {CharacterAssetType::Bytes, 0, 0, spec.mime_count};
        }
        else if (!ReadCharacterAsset(spec.group_key, group, &info, error))
        {
            return false;
        }
        if (info.type != CharacterAssetType::Bytes
            || info.count != spec.mime_count || group.size() > spec.group_capacity
            || MikuPanFonts::HashBytes(group.data(), group.size()) != spec.group_sha256
            || !ValidateMimeGroup(group, spec, error))
        {
            if (error.empty()) error = "Prepared scene MIME content identity is invalid.";
            return false;
        }
        // Keep both ADR tables and the original allocation end. Existing PAK
        // readers use leaf count/sizes; the unused actor-span tail is FF fill.
        std::memcpy(target, group.data(), group.size());
        std::memset(target + group.size(), 255, spec.group_capacity - group.size());
    }
    else
    {
        // This immutable host backup was captured before any MIME mapping.
        // It is copied back to guest RAM; it is never passed to the mapper.
        std::memcpy(target, state.original.data(), state.original.size());
    }
    state.xbox = xbox;
    state.model_generation = generation;
    return true;
}
} // namespace

void TrackPreparedMikuScene(SCENE_CTRL* scene, u_int* start, int64_t allocation_end)
{
    auto* state = FindState(scene);
    if (!state) return;
    *state = {};
    state->scene_no = scene->scene_no;
    state->data = reinterpret_cast<uint8_t*>(start);
    const auto begin = uintptr_t(start), end = uintptr_t(allocation_end);
    if (end > begin && MikuPan_IsPs2MemorySpan(start, end - begin)) state->allocation = end - begin;
}
void CapturePreparedMikuScene(SCENE_CTRL* scene)
{
    if (!PreparedMikuModelsAvailable() && !LoadedMikuAppearance()) return;
    auto* state = FindState(scene);
    if (!state || state->capture_attempted) return;
    state->capture_attempted = true;
    if (!state->data || !state->allocation || state->data != reinterpret_cast<uint8_t*>(scene->scn_data_addr))
    {
        state->error = "Prepared scene source allocation is invalid.";
        return;
    }
    for (const auto& spec : SceneAssets::Scenes)
        if (spec.runtime_scene == scene->scene_no) { state->spec = &spec; break; }
    if (!state->spec)
    {
        state->no_miku = NoMikuHeader(state->data, state->allocation);
        if (!state->no_miku) state->error = "The Miku scene is outside the prepared scene table.";
        return;
    }
    const auto& spec = *state->spec;
    if (state->allocation != Align16(spec.scene_bytes)
        || MikuPanFonts::HashBytes(state->data, spec.scene_bytes) != spec.scene_sha256)
    {
        state->error = "The Miku scene does not match the prepared PS2 revision.";
        return;
    }
    if (spec.mime_count)
    {
        if (!Span(spec.group_offset, spec.group_capacity, spec.scene_bytes)
            || MikuPanFonts::HashBytes(state->data + spec.group_offset, spec.group_capacity) != spec.original_sha256)
        {
            state->error = "The original Miku MIME group does not match the prepared scene.";
            return;
        }
        state->original.assign(state->data + spec.group_offset, state->data + spec.group_offset + spec.group_capacity);
    }
    state->verified = true;
}
bool InitSceneModelsWithPreparedMiku(SCENE_CTRL* scene)
{
    auto* state = FindState(scene);
    std::string error;
    if ((!state && LoadedMikuAppearance()) || (state && !SelectMimes(scene, *state, error)))
    {
        if (state && state->logged_error != error)
        {
            info_log("Prepared Miku scene %d initialization blocked: %s", scene->scene_no, error.c_str());
            state->logged_error = error;
        }
        return false;
    }
    SceneAllMdlInit(scene);
    if (state) state->initialized = true;
    return true;
}
void FinishPreparedMikuScene(SCENE_CTRL* scene)
{
    if (auto* state = FindState(scene)) state->initialized = false;
}
void ResetPreparedMikuScenes()
{
    for (auto& state : states) state = {};
}
} // namespace MikuPan::Xbox
