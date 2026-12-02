#include "mikupan_xbox_player.h"
#include "mikupan_xbox_player_assets.h"
#include "mikupan_xbox_character_cache.h"
#include "mikupan_xbox_save.h"
#include "mikupan_xbox_texture.h"
#include "common.h"
#include "graphics/graph3d/gra3d.h"
#include "graphics/motion/mdldat.h"
#include "graphics/motion/mdlwork.h"
#include "graphics/motion/motion.h"
#include "graphics/scene/scene.h"
#include "mikupan/debug/mikupan_logging_c.h"
#include "mikupan/mikupan_memory.h"
#include "mikupan/rendering/mikupan_font_identity.h"
#include "mikupan/rendering/mikupan_meshcache.h"
#include "mikupan/rendering/mikupan_renderer.h"
#include "mikupan/ui/mikupan_ui_cheats.h"
#include <array>
#include <cstring>
#include <limits>
#include <vector>

extern int loadbw_flg;

namespace MikuPan::Xbox
{
namespace
{
constexpr uint32_t ModelBegin = PLYR_FILE_ADDRESS, ModelEnd = 0xa30000;
constexpr uint32_t AnimationBegin = PLAYER_ANM_ADDRESS, AnimationEnd = PLYR_FILE_ADDRESS;
struct Part { size_t at, size; uint32_t kind; };
struct Binding
{
    uint8_t appearance = 0;
    uint64_t generation = 0;
    std::array<void*, 13> sgd{};
    u_int* body = nullptr;
    u_int* acs = nullptr;
    int64_t tail = 0;
} binding;
uint64_t next_generation = 0;

uint32_t Le32(const uint8_t* p)
{
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
bool Span(size_t offset, size_t length, size_t total)
{
    return offset <= total && length <= total - offset;
}
size_t Align16(size_t size) { return (size + 15) & ~size_t(15); }
bool InArena(const void* pointer, uint32_t begin, uint32_t end)
{
    const auto p = reinterpret_cast<uintptr_t>(pointer);
    const auto base = reinterpret_cast<uintptr_t>(MikuPan_GetHostPointer(begin));
    return pointer != nullptr && p >= base && p - base < end - begin;
}
bool PlayerMemory(const void* pointer)
{
    return InArena(pointer, ModelBegin, ModelEnd) || InArena(pointer, AnimationBegin, AnimationEnd);
}
bool Pak(const uint8_t* data, size_t size, unsigned expected, bool sentinel,
         std::vector<Part>& parts)
{
    if (size < 16) return false;
    const unsigned count = Le32(data);
    if (count == 0 || count > 128 || (expected && count != expected)) return false;
    size_t at = 16;
    parts.clear();
    for (unsigned i = 0; i < count; ++i)
    {
        if (!Span(at, 16, size)) return false;
        const uint32_t length = Le32(data + at);
        if (!length || (length & 3) || !Span(at + 16, length, size)) return false;
        parts.push_back({at + 16, length, Le32(data + at + 4)});
        at += 16 + length;
    }
    if (!sentinel) return true;
    if (size != at + 16) return false;
    for (unsigned i = 0; i < 16; ++i) if (data[at + i] != 255) return false;
    return true;
}
bool ReadAsset(const PlayerAssets::Asset& asset, unsigned count,
               std::vector<uint8_t>& bytes, std::string& error)
{
    CharacterAssetInfo info;
    if (!ReadCharacterAsset(asset.key, bytes, &info, error)) return false;
    if (info.type != CharacterAssetType::Bytes
        || info.count != count || bytes.size() != asset.bytes
        || MikuPanFonts::HashBytes(bytes.data(), bytes.size()) != asset.sha256)
    {
        error = "Prepared Miku asset does not match this loader's data contract.";
        return false;
    }
    return true;
}
bool Model(const std::vector<uint8_t>& bytes, unsigned count,
           std::vector<Part>& parts, std::string& error)
{
    if (!Pak(bytes.data(), bytes.size(), count, true, parts)) return false;
    for (const auto& part : parts)
    {
        const auto* data = bytes.data() + part.at;
        if (part.size < 24 || (part.size & 15) || Le32(data) != 0x1050
            || data[4] || data[5]) return false;
        const uint32_t coordinates = Le32(data + 8), materials = Le32(data + 12);
        const uint32_t vectors = Le32(data + 16), blocks = Le32(data + 20);
        const unsigned material_count = unsigned(data[6]) | unsigned(data[7]) << 8;
        if ((blocks != 3 && blocks != 29) || !Span(24, blocks * 4, part.size)
            || !coordinates || (coordinates & 15) || (materials & 15) || (vectors & 15)
            || !Span(coordinates, (blocks - 1) * 224, part.size)
            || materials != coordinates + (blocks - 1) * 224
            || !Span(materials, size_t(material_count) * 176, part.size)
            || vectors != materials + size_t(material_count) * 176 || !Span(vectors, 52, part.size))
            return false;
        if (Le32(data + vectors) != 3 || Le32(data + vectors + 4) != 4
            || Le32(data + vectors + 20) != 4 || Le32(data + vectors + 36) != 4
            || Le32(data + vectors + 16) != 0) return false;
        for (uint32_t root = 0; root < blocks; ++root)
        {
            size_t at = Le32(data + 24 + root * 4);
            if (!at) continue;
            while (true)
            {
                if (!Span(at, 16, part.size) || (at & 15)) return false;
                const uint32_t length = Le32(data + at), category = Le32(data + at + 4);
                if (!length) break;
                if ((length & 15) || length < 16 || !Span(at, length, part.size) || category > 4)
                    return false;
                if (category == 1)
                {
                    if (length < 88 || data[at + 14] != 1
                        || (data[at + 13] != 2 && data[at + 13] != 0xA && data[at + 13] != 0x82)
                        || Le32(data + at + 48) != CharacterTextureSlotMarker
                        || !ValidateCharacterTextureBinding(Le32(data + at + 40), Le32(data + at + 44),
                                                             Le32(data + at + 52), error))
                        return false;
                }
                at += length;
            }
        }
    }
    return true;
}
bool AnimationBudget(const std::vector<uint8_t>& animation,
                     const std::vector<uint8_t>& model, const std::vector<Part>& model_parts,
                     size_t& end)
{
    std::vector<Part> outer, meta, motions, mimes;
    if (!Pak(animation.data(), animation.size(), 3, true, outer)
        || outer[0].kind != 3 || outer[1].kind != 0 || outer[2].kind != 1
        || !Pak(animation.data() + outer[0].at, outer[0].size, 118, false, meta)
        || !Pak(animation.data() + outer[1].at, outer[1].size, 118, false, motions)
        || !Pak(animation.data() + outer[2].at, outer[2].size, 8, false, mimes)
        || manmdl_dat[0].cdat != nullptr) return false;
    for (const auto& motion : motions)
    {
        const auto* p = animation.data() + outer[1].at + motion.at;
        if (motion.size < 32 || Le32(p) != 0x4e544f4d || Le32(p + 4) || Le32(p + 8) != 27)
            return false;
    }
    // motAlign128 in this port aligns to 16 BYTES. GetPakTaleAddr starts
    // scratch AFTER the 16-byte FF tail, not at PlayerModelInit's sentinel.
    end = Align16(animation.size()) + 27 * sizeof(RST_DATA) * 2;
    end = Align16(end);
    end = Align16(end + sizeof(MIME_CTRL) * 20);
    end = Align16(end + sizeof(WMIM_CTRL) * 10);
    end = Align16(end + sizeof(MIME_DAT) * 20);
    std::array<bool, 10> seen{};
    for (const auto& mime : mimes)
    {
        const auto* p = animation.data() + outer[2].at + mime.at;
        if (mime.size < 32 || Le32(p) != 0x454d494d || Le32(p + 4)) return false;
        const uint32_t part = Le32(p + 16);
        if (part >= model_parts.size()) return false;
        const auto* sgd = model.data() + model_parts[part].at;
        const uint32_t ph = Le32(sgd + 16);
        const uint32_t positions = Le32(sgd + ph + 8), normals = Le32(sgd + ph + 12);
        if (!positions || normals < positions || ((normals - positions) & 15)
            || !Span(positions, normals - positions, model_parts[part].size)) return false;
        if (!seen[part]) end += normals - positions;
        seen[part] = true;
    }
    return end <= AnimationEnd - AnimationBegin;
}
bool LivePlayerUsers()
{
    for (unsigned scene_index = 0; scene_index < 2; ++scene_index)
    {
        const auto& scene = scene_ctrl[scene_index];
        if (scene.init_flg)
            for (const auto& actor : scene.man_mdl)
                if (PlayerMemory(actor.mdl_addr) || PlayerMemory(actor.mdl_anm.mpk_p)
                    || PlayerMemory(actor.mdl_anm.base_p) || PlayerMemory(actor.mdl_anm.anm_p))
                    return true;
    }
    for (unsigned i = 1; i < 20; ++i)
        if (ani_mdl_ctrl[i].anm_no != 0xffff
            && (PlayerMemory(ani_mdl[i].mpk_p) || PlayerMemory(ani_mdl[i].base_p)
                || PlayerMemory(ani_mdl[i].anm_p))) return true;
    return false;
}
void InvalidateCurrentMeshes()
{
    auto* body = pmanmpk[0];
    if (InArena(body, ModelBegin, ModelEnd))
    {
        const auto size = uintptr_t(MikuPan_GetHostPointer(ModelEnd)) - uintptr_t(body);
        std::vector<Part> parts;
        if (Pak(reinterpret_cast<const uint8_t*>(body), size, 0, false, parts))
            for (const auto& part : parts)
                MikuPan_MeshCache_InvalidateSgd(reinterpret_cast<uint8_t*>(body) + part.at);
    }
    for (auto* sgd : {pgirlbase, pgirlacs[0], pgirlacs[1], pgirlshadow})
        if (InArena(sgd, ModelBegin, ModelEnd)) MikuPan_MeshCache_InvalidateSgd(sgd);
}
void ClearPlayerAliases()
{
    pmanmodel[0] = pmanmpk[0] = pmanpk2[0] = nullptr;
    pgirlbase = pgirlshadow = pgirlacs[0] = pgirlacs[1] = nullptr;
    item_addr_tbl[1] = nullptr;
    plyr_bwc_addr = plyr_clut_addr = nullptr;
    ani_mdl[0] = {};
}
} // namespace

bool PreparedMikuModelsAvailable()
{
    return CharacterCacheAvailable();
}
uint8_t LoadedMikuAppearance() { return binding.body && pmanmpk[0] == binding.body ? binding.appearance : 0; }
uint64_t LoadedMikuGeneration() { return LoadedMikuAppearance() ? binding.generation : 0; }
int64_t LoadedMikuPackageTail() { return LoadedMikuAppearance() ? binding.tail : 0; }
void ReleasePreparedMiku()
{
    if (!binding.appearance) return;
    MikuPan_FlushTexturedSpriteBatch();
    for (auto* sgd : binding.sgd) if (sgd) MikuPan_MeshCache_InvalidateSgd(sgd);
    if (pmanmpk[0] == binding.body) ClearPlayerAliases();
    binding = {};
}

PreparedMikuLoadResult TryLoadPreparedMiku(uint8_t chapter, std::string& error)
{
    error.clear();
    const auto cheat_appearance = MikuPan_CheatXboxAppearance();
    const uint8_t appearance = cheat_appearance != 0
        ? static_cast<uint8_t>(cheat_appearance) : MikuPanXbox::SavedXboxAppearance();
    const bool requested = chapter != 0 && appearance != 0;
    const bool selected = requested && PreparedMikuModelsAvailable();
    if (!selected)
    {
        if (binding.appearance && LivePlayerUsers()) return PreparedMikuLoadResult::WaitForUsers;
        ReleasePreparedMiku();
        if (requested)
            error = "The prepared Japanese Xbox Miku character cache is unavailable.";
        return PreparedMikuLoadResult::UseClassic;
    }
    if (LivePlayerUsers())
    {
        error = "Player resources still have scene or animation users.";
        return PreparedMikuLoadResult::WaitForUsers;
    }
    const unsigned slot = appearance - 1;
    if (slot >= PlayerAssets::Bodies.size())
    {
        error = "Saved Miku appearance is outside the supported slots.";
        ReleasePreparedMiku();
        return PreparedMikuLoadResult::UseClassic;
    }
    const auto& spec = PlayerAssets::Bodies[slot];
    std::vector<uint8_t> model, acs, animation;
    std::vector<Part> model_parts, acs_parts;
    size_t scratch_end = 0;
    const bool valid = LoadCharacterTextureRegistry(error)
        && ReadAsset(spec.asset, 10, model, error)
        && ReadAsset(PlayerAssets::Accessories[spec.accessory], 3, acs, error)
        && ReadAsset(PlayerAssets::Animation, 3, animation, error)
        && Model(model, 10, model_parts, error) && Model(acs, 3, acs_parts, error)
        && AnimationBudget(animation, model, model_parts, scratch_end)
        && model.size() + acs.size() + 8192 <= ModelEnd - ModelBegin;
    if (!valid)
    {
        if (error.empty()) error = "Prepared Miku resource layout or allocation is invalid.";
        ReleasePreparedMiku(); // No target bytes have been written.
        return PreparedMikuLoadResult::UseClassic;
    }
    auto* model_target = static_cast<uint8_t*>(MikuPan_GetHostPointer(ModelBegin));
    auto* anm_target = static_cast<uint8_t*>(MikuPan_GetHostPointer(AnimationBegin));
    if ((uintptr_t(model_target) & 15) || (uintptr_t(anm_target) & 15)
        || !MikuPan_IsPs2MemorySpan(model_target, ModelEnd - ModelBegin)
        || !MikuPan_IsPs2MemorySpan(anm_target, scratch_end))
    {
        error = "Prepared Miku targets are not aligned writable virtual-memory spans.";
        ReleasePreparedMiku();
        return PreparedMikuLoadResult::UseClassic;
    }
    // All reads, identities, capacities and active-user checks precede writes.
    // Retain BOTH complete FF tails: ACS starts after the full body file.
    MikuPan_FlushTexturedSpriteBatch();
    InvalidateCurrentMeshes();
    ReleasePreparedMiku();
    ClearPlayerAliases();
    std::memcpy(model_target, model.data(), model.size());
    auto* acs_target = model_target + model.size();
    std::memcpy(acs_target, acs.data(), acs.size());
    std::memcpy(anm_target, animation.data(), animation.size());
    std::memset(anm_target + animation.size(), 0, scratch_end - animation.size());
    const auto model_tail = PlayerModelInit();
    const auto acs_tail = PlayerAccessoryInit(int64_t(uintptr_t(acs_target)));
    if (model_tail != int64_t(uintptr_t(model_target + model.size() - 16))
        || acs_tail != int64_t(uintptr_t(acs_target + acs.size() - 16)))
    {
        InvalidateCurrentMeshes();
        ClearPlayerAliases();
        error = "Prepared Miku initializer returned an unexpected package boundary.";
        return PreparedMikuLoadResult::UseClassic;
    }
    binding.appearance = appearance;
    binding.generation = ++next_generation;
    binding.body = reinterpret_cast<u_int*>(model_target);
    binding.acs = reinterpret_cast<u_int*>(acs_target);
    binding.tail = acs_tail;
    for (size_t i = 0; i < model_parts.size(); ++i) binding.sgd[i] = model_target + model_parts[i].at;
    for (size_t i = 0; i < acs_parts.size(); ++i) binding.sgd[10 + i] = acs_target + acs_parts[i].at;
    motInitPlayerAnm(0);
    motInitMsn();
    SetPlyrClut(loadbw_flg);
    info_log("Loaded Japanese Xbox Miku appearance %u.",
             static_cast<unsigned>(appearance));
    return PreparedMikuLoadResult::Loaded;
}
} // namespace MikuPan::Xbox
