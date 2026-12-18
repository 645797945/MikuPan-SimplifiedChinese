#include "common.h"
#include "enums.h"
#include "typedefs.h"
#include "ev_main.h"

#include "mikupan/io/mikupan_file.h"
#include "mikupan/mikupan_config.h"
#include "mikupan/mikupan_textoverride.h"
#include "mikupan/mikupan_memory.h"
#include "mikupan/xbox/mikupan_xbox_event_display.h"
#include "mikupan/xbox/mikupan_xbox_items.h"
#include "mikupan/xbox/mikupan_xbox_ghost.h"
#include "mikupan/xbox/mikupan_xbox_save.h"
#ifdef _WIN32
#include "mikupan/mikupan_i18n.h"
#include "mikupan/xbox/mikupan_xbox_ending.h"
#include <SDL3/SDL_messagebox.h>
#endif

#include <cstdint>
#include <cstdio>
#include <string.h>

namespace EventDisplay = MikuPanXbox::EventDisplay;

#include "main/glob.h"
#include "mikupan/rendering/mikupan_renderer.h"
#include "os/system.h"
#include "os/eeiop/eese.h"
#include "os/eeiop/se_ev.h"
#include "os/eeiop/cdvd/eecdvd.h"
#include "os/eeiop/adpcm/ea_ctrl.h" // `AdpcmMapNoUse` needs to be implicitly declared
#include "os/eeiop/adpcm/ea_scene.h"
#include "os/eeiop/adpcm/ea_event.h"
#include "common/ul_math.h"
#include "ingame/ingame.h"
#include "ingame/ig_init.h"
#include "ingame/camera/camera.h"
#include "ingame/enemy/ene_ctl.h"
#include "ingame/entry/entry.h"
#include "ingame/entry/ap_fgost.h"
#include "ingame/entry/ap_pgost.h"
#include "ingame/entry/ap_sgost.h"
#include "ingame/event/ev_load.h" // `DelDataLoadWrk` needs to be implicitly declared
#include "ingame/event/ev_spcl.h"
#include "ingame/map/door_ctl.h" // `DoorKeyUnlockOnly` and `DoorSttsChange` need to be implicitly declared
#include "ingame/map/find_ctl.h"
#include "ingame/map/furn_ctl.h"
#include "ingame/map/item_ctl.h"
#include "ingame/map/rotd_ctl.h"
#include "ingame/map/furn_spe/furn_spe.h" // `FurnActOffEve` ans `FurnActOnEve` need to be implicitly declared
#include "ingame/menu/item.h"
#include "ingame/menu/item_get.h"
#include "ingame/menu/ig_menu.h"
#include "ingame/menu/sp_menu.h"
#include "ingame/plyr/plyr_ctl.h"
#include "ingame/plyr/unit_ctl.h" // `ReqEneStop` needs to be implicitly declared
#include "outgame/mode_slct.h"
#include "graphics/mov/movie.h"
#include "graphics/scene/scene.h"
#include "graphics/graph2d/message.h"
#include "graphics/graph2d/effect.h"
#include "graphics/graph2d/g2d_main.h"
#include "graphics/graph2d/effect_scr.h"
#include "graphics/graph2d/effect_sub2.h"
#include "graphics/graph3d/gra3d.h"
#include "graphics/graph3d/load3d.h"
#include "ingame/map/map_ctrl.h"

u_char event_stts[256] = {0};
EVENT_WRK ev_wrk = {0};

#define PI 3.1415927f

namespace
{
// The Japanese Xbox event files add records to existing chapter records:
// chapter 1 events 78/141/145 add FURN_ACT(109), chapter 1 event 92 inserts
// FILE_GET(0,49) before FILE_GET(2,31), chapter 2 event 52 adds
// FURN_ACT(180) between FURN_ACT(219,on) and DOOR_LOCK, and chapter 2 event 19
// begins with MSG_DISP(28).  The PS2 event files remain the authored source:
// this code never writes the guest action table or action records.  In the
// FATAL profile, EventMain executes a persistent local copy of the verified
// PS2 record with the Xbox insertion added in the authored position.  Non-FATAL
// play and every validation failure keep using the guest record.
//
// Chapter 2 event 52's inserted furniture operand is the PS2 furniture id 180
// (attr 8, shared action 89), so the unchanged FurnActOnEve handler applies it
// to the same furniture slot without a remap.  Event 19's inserted MSG_DISP(28)
// uses the existing event message handler and the existing localized PS2
// m2_event message entry 28; no Xbox message text is needed.
//
// The guest chapter event file is loaded at MSN_TITLE_DAT_ADDRESS
// (0x007F0000) and runs up to MSN_TITLE_DAT_ADDRESS_2 (0x007F8000), where map
// data begins.  The Japanese chapter event files are 15,514 bytes (chapter 1)
// and 12,222 bytes (chapter 2), so the action records are bounded by the
// actual IMG_HD entry rather than by an assumed overlay tail.
constexpr int EventDataBufferSize = MSN_TITLE_DAT_ADDRESS_2 - MSN_TITLE_DAT_ADDRESS;
// The six small display/furniture records fit in 64 bytes.  The
// chapter-start event-0 records are the original PS2 records (46..974
// bytes) plus up to 18 generated FURN_ACT bytes, so the shared scratch
// bound must cover 992 bytes.
constexpr int MaxFatalEventRecordSize = 1024;

struct FatalEventActionPatch
{
    int chapter;
    int event_no;
    int insert_offset;
    int ps2_size;
    int insert_size;
    const u_char* ps2_record;
    const u_char* action;
};

constexpr u_char Ps2Event78[] = {
    0x3d, 0x00, 0x92, 0x01, 0x08, 0x00, 0x01, 0x00,
    0x3d, 0x00, 0x93, 0x01, 0x08, 0x00, 0x00, 0x00,
    0x3d, 0x00, 0x6d, 0x00, 0x08, 0x00, 0x01, 0x00,
    0xff, 0xff,
};

constexpr u_char Ps2Event141[] = {
    0x0b, 0x00, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x14, 0x00, 0x01, 0x00,
    0xf0, 0x00, 0x8e, 0x00,
    0xf0, 0x00, 0x8f, 0x00,
    0xf0, 0x00, 0xd3, 0x00,
    0x3d, 0x00, 0x6d, 0x00, 0x08, 0x00, 0x01, 0x00,
    0x1e, 0x00, 0x35, 0x89, 0xb4, 0xfb, 0xe5, 0xa6,
    0x1f, 0x00, 0x6e, 0x00,
    0x28, 0x00, 0x19, 0x01,
    0x2f, 0x19, 0x60, 0x00, 0x61, 0x00, 0xff, 0xff,
};

constexpr u_char Ps2Event145[] = {
    0x3d, 0x00, 0x92, 0x01, 0x00, 0x40, 0x01, 0x00,
    0x3d, 0x00, 0x93, 0x01, 0x00, 0x40, 0x00, 0x00,
    0x3d, 0x00, 0x6d, 0x00, 0x00, 0x40, 0x01, 0x00,
    0x37, 0x00, 0x33, 0x00,
    0x37, 0x00, 0x34, 0x00,
    0x32, 0x00, 0x33, 0x00,
    0x32, 0x00, 0x34, 0x00,
    0xff, 0xff,
};

constexpr u_char XboxFurn109On[] = {0x3c, 0x00, 0x6d, 0x00, 0x01, 0x00};
constexpr u_char XboxFurn109Off[] = {0x3c, 0x00, 0x6d, 0x00, 0x00, 0x00};

// PS2 chapter 2 event 52, 44 bytes, verified against the Japanese IMG_HD
// M2_EVENT_OBJ entry.  The Xbox record inserts FURN_ACT(180,on) at offset 28,
// immediately after FURN_ACT(219,on) and before DOOR_LOCK(45).
constexpr u_char Ps2Event52[] = {
    0xf0, 0x00, 0x8b, 0x00,                         // OTHR_END(139)
    0xd0, 0x11,                                     // ROOM_FG_RS(17)
    0xd0, 0x1b,                                     // ROOM_FG_RS(27)
    0xcf, 0x07,                                     // ROOM_FG_PS(7)
    0x3c, 0x00, 0xd9, 0x00, 0x01, 0x00,             // FURN_ACT(217,on)
    0x3c, 0x00, 0xda, 0x00, 0x01, 0x00,             // FURN_ACT(218,on)
    0x3c, 0x00, 0xdb, 0x00, 0x01, 0x00,             // FURN_ACT(219,on)
    0x32, 0x00, 0x2d, 0x00,                         // DOOR_LOCK(45)
    0x28, 0x00, 0x22, 0x01,                         // ITEM_GET
    0x2f, 0x22, 0x6a, 0x00, 0x6b, 0x00, 0xff, 0xff, // ITEM_FIND
};

constexpr u_char XboxFurn180On[] = {0x3c, 0x00, 0xb4, 0x00, 0x01, 0x00};

// PS2 chapter 2 event 19, 30 bytes, verified against the Japanese IMG_HD
// M2_EVENT_OBJ entry.  The Xbox record prepends MSG_DISP(28); the remaining
// FURN_ACT(101,off), FURN_ACT(138,off) and two FATTR_CNG(138) records are
// byte-identical.
constexpr u_char Ps2Event19[] = {
    0x3c, 0x00, 0x65, 0x00, 0x00, 0x00,             // FURN_ACT(101,off)
    0x3c, 0x00, 0x8a, 0x00, 0x00, 0x00,             // FURN_ACT(138,off)
    0x3d, 0x00, 0x8a, 0x00, 0x20, 0x00, 0x00, 0x00, // FATTR_CNG(138)
    0x3d, 0x00, 0x8a, 0x00, 0x80, 0x00, 0x00, 0x00, // FATTR_CNG(138)
    0xff, 0xff,                                     // EV_END
};

constexpr u_char XboxMsg28[] = {0x0a, 0x00, 0x1c, 0x00};

// PS2 chapter 1 event 92, 30 bytes, verified against the Japanese IMG_HD
// M1_EVENT_OBJ entry.  The Xbox record inserts FILE_GET(0,49) at offset 16,
// after FILE_GET(0,47) and before FILE_GET(2,31) and FILE_FIND(0,7).  The added
// row is byte-identical to the existing PS2 map_file_dat0[49] descriptor, so
// the PC title/page fallback needs no new descriptor or text override.
constexpr u_char Ps2Event92[] = {
    0x2c, 0x00, 0x00, 0x07,                         // FILE_GET(0,7)
    0x2c, 0x00, 0x00, 0x2d,                         // FILE_GET(0,45)
    0x2c, 0x00, 0x00, 0x2e,                         // FILE_GET(0,46)
    0x2c, 0x00, 0x00, 0x2f,                         // FILE_GET(0,47)
    0x2c, 0x00, 0x02, 0x1f,                         // FILE_GET(2,31)
    0x30, 0x00, 0x00, 0x07, 0x13, 0x00, 0x14, 0x00, // FILE_FIND(0,7)
    0xff, 0xff,                                     // EV_END
};

constexpr u_char XboxFileGet0_49[] = {0x2c, 0x00, 0x00, 0x31};

constexpr FatalEventActionPatch FatalEventActionPatches[] = {
    {1, 78, 0, sizeof(Ps2Event78), 6, Ps2Event78, XboxFurn109On},
    {1, 92, 16, sizeof(Ps2Event92), 4, Ps2Event92, XboxFileGet0_49},
    {1, 141, 24, sizeof(Ps2Event141), 6, Ps2Event141, XboxFurn109Off},
    {1, 145, 0, sizeof(Ps2Event145), 6, Ps2Event145, XboxFurn109Off},
    {2, 52, 28, sizeof(Ps2Event52), 6, Ps2Event52, XboxFurn180On},
    {2, 19, 0, sizeof(Ps2Event19), 4, Ps2Event19, XboxMsg28},
};

// Chapter-start event 0.  The Japanese Xbox records add FURN_ACT callbacks to
// the unchanged PS2 chapter-start record.  FURN_ACT calls FurnActOnEve(), which
// sets f_dat_save[furn].eventflg; the Xbox hidden-ghost actions 70/91 require
// that flag through CHK_EVENT.  FurnSetXboxHiddenGhosts() places the same
// furniture records at room load but never sets eventflg, so it does not
// replace these callbacks.
//
// The records are 46..974 bytes in the verified Japanese IMG_HD entries.  The
// patch stores only the PS2 size and a deterministic 64-bit FNV-1a fingerprint
// of the whole guest record; EventMain rebuilds the inserted FURN_ACT commands
// in scratch only after both match.  A mismatch, a different chapter/profile,
// or missing Xbox ghost sources keeps the untouched guest record.  Clear-count
// gating and save data are unchanged: the inserted commands only call
// FurnActOnEve() for the authored ids.  Any validation failure falls back to
// the guest record.
constexpr std::uint64_t FatalEvent0FnvOffset = 14695981039346656037ULL;
constexpr std::uint64_t FatalEvent0FnvPrime = 1099511628211ULL;

std::uint64_t FatalEvent0Fingerprint(const u_char* record, int size)
{
    std::uint64_t hash = FatalEvent0FnvOffset;
    for (int i = 0; i < size; ++i)
    {
        hash ^= static_cast<std::uint64_t>(record[i]);
        hash *= FatalEvent0FnvPrime;
    }
    return hash;
}

struct FatalEvent0Patch
{
    int chapter;
    int insert_offset;
    int ps2_size;
    std::uint64_t ps2_fingerprint;
    int furniture_count;
    u_short furniture[3];
};

constexpr FatalEvent0Patch FatalEvent0Patches[] = {
    {0, 42, 46, 0xf8334dadd78f656fULL, 2, {401, 409}},
    {1, 72, 80, 0xeb629804e0432affULL, 3, {411, 410, 412}},
    {2, 928, 962, 0x13e636372d2a4f56ULL, 3, {414, 418, 413}},
    {3, 880, 974, 0x6134fc81df978187ULL, 3, {416, 415, 409}},
    {4, 110, 112, 0xeeb117207a87d7d3ULL, 1, {417}},
};

void WriteFatalEvent0FurnAct(u_char* out, u_short furniture)
{
    out[0] = 0x3c; // FURN_ACT
    out[1] = 0x00; // run once
    out[2] = static_cast<u_char>(furniture & 0xff);
    out[3] = static_cast<u_char>(furniture >> 8);
    out[4] = 0x01; // action on
    out[5] = 0x00;
}

bool FatalEventBaseProfile()
{
    return ingame_wrk.game == 0
        && ingame_wrk.difficult == 2 && MikuPanXbox::SavedFatalProfile()
        && MikuPan_IsJapaneseGameData();
}

bool FatalEventPatchProfile()
{
    return FatalEventBaseProfile()
        && (ingame_wrk.msn_no == 1 || ingame_wrk.msn_no == 2);
}

bool FatalEventDisplayProfile()
{
    // The verified display deltas span chapters 0-4.  They use the same FATAL
    // story gate as the chapter 1/2 furniture records, but not the chapter
    // restriction.
    return FatalEventBaseProfile();
}

bool FatalEvent0Profile()
{
#ifdef _WIN32
    // Chapter-start ids 409..418 exist only while the Xbox ghost list is
    // installed.  Without verified Xbox ghost sources the guest PS2 record
    // and the normal room furniture registration remain in effect.
    return FatalEventBaseProfile() && ingame_wrk.msn_no <= 4
        && MikuPanXbox::UsesXboxGhostList();
#else
    return false;
#endif
}

u_int ReadEventU32(const u_char* p)
{
    return static_cast<u_int>(p[0])
        | (static_cast<u_int>(p[1]) << 8)
        | (static_cast<u_int>(p[2]) << 16)
        | (static_cast<u_int>(p[3]) << 24);
}

struct FatalEventScratch
{
    u_char record[MaxFatalEventRecordSize];
    int event_no;
    const u_char* source;
    int size;
};

FatalEventScratch fatal_event_scratch = {{0}, -1, nullptr, 0};
int last_fatal_event_no = -1;

void ResetFatalEventScratch()
{
    fatal_event_scratch.event_no = -1;
    fatal_event_scratch.source = nullptr;
    fatal_event_scratch.size = 0;
    last_fatal_event_no = -1;
}

u_char* UseGuestFatalEventRecord(u_char* source)
{
    fatal_event_scratch.event_no = -1;
    fatal_event_scratch.source = nullptr;
    fatal_event_scratch.size = 0;
    return source;
}

u_char* FatalEventAction(u_char* source, int event_no)
{
    if (event_no < 0 || event_no >= 256)
        return UseGuestFatalEventRecord(source);

    const FatalEventActionPatch* patch = nullptr;
    if (FatalEventPatchProfile())
    {
        for (const FatalEventActionPatch& candidate : FatalEventActionPatches)
        {
            if (candidate.chapter == ingame_wrk.msn_no
                && candidate.event_no == event_no)
            {
                patch = &candidate;
                break;
            }
        }
    }

    const FatalEvent0Patch* event0_patch = nullptr;
    if (event_no == 0 && FatalEvent0Profile())
    {
        for (const FatalEvent0Patch& candidate : FatalEvent0Patches)
        {
            if (candidate.chapter == ingame_wrk.msn_no)
            {
                event0_patch = &candidate;
                break;
            }
        }
    }

    const EventDisplay::EventEdit* display = nullptr;
    if (FatalEventDisplayProfile())
    {
        display = EventDisplay::FindFirst(
            static_cast<std::uint8_t>(ingame_wrk.msn_no),
            static_cast<std::uint8_t>(event_no));
    }

    const int edit_sources = (patch != nullptr) + (event0_patch != nullptr)
        + (display != nullptr);
    if (edit_sources == 0)
        return UseGuestFatalEventRecord(source);
    if (edit_sources > 1)
        return UseGuestFatalEventRecord(source);

    auto* base = static_cast<u_char*>(MikuPan_GetHostPointer(MSN_TITLE_DAT_ADDRESS));
    if (base == nullptr || source < base)
        return UseGuestFatalEventRecord(source);

    const IMG_ARRANGEMENT* arrangement = GetImgArrangementP(M0_EVENT_OBJ + ingame_wrk.msn_no);
    if (arrangement == nullptr
        || arrangement->size < 12 || arrangement->size > EventDataBufferSize)
    {
        return UseGuestFatalEventRecord(source);
    }

    const u_int file_size = arrangement->size;
    const u_int event_table_offset = ReadEventU32(base);
    const u_int action_table_offset = ReadEventU32(base + 4);
    const u_int message_table_offset = ReadEventU32(base + 8);
    if (event_table_offset < 12 || event_table_offset >= file_size
        || action_table_offset < 12 || action_table_offset >= file_size
        || message_table_offset < 12 || message_table_offset >= file_size
        || static_cast<u_int>(event_no + 1) * sizeof(u_int)
            > file_size - action_table_offset)
    {
        return UseGuestFatalEventRecord(source);
    }

    int record_size;
    int inserted_bytes;
    if (event0_patch != nullptr)
    {
        record_size = event0_patch->ps2_size;
        inserted_bytes = event0_patch->furniture_count * 6;
    }
    else if (patch != nullptr)
    {
        record_size = patch->ps2_size;
        inserted_bytes = patch->insert_size;
    }
    else
    {
        record_size = static_cast<int>(EventDisplay::RecordSizeForEvent(
            static_cast<std::uint8_t>(ingame_wrk.msn_no),
            static_cast<std::uint8_t>(event_no)));
        inserted_bytes = static_cast<int>(EventDisplay::InsertedBytesForEvent(
            static_cast<std::uint8_t>(ingame_wrk.msn_no),
            static_cast<std::uint8_t>(event_no)));
    }

    const u_int source_offset = static_cast<u_int>(source - base);
    const u_int table_source_offset = ReadEventU32(
        base + action_table_offset + event_no * sizeof(u_int));
    if (record_size <= 0
        || record_size > MaxFatalEventRecordSize
        || inserted_bytes < 0
        || inserted_bytes > MaxFatalEventRecordSize - record_size
        || source_offset < 12 || source_offset != table_source_offset
        || source_offset > file_size
        || static_cast<u_int>(record_size) > file_size - source_offset)
    {
        return UseGuestFatalEventRecord(source);
    }

    if (event0_patch != nullptr
        && (event0_patch->insert_offset < 0
            || event0_patch->insert_offset > record_size
            || event0_patch->furniture_count < 0
            || event0_patch->furniture_count > 3))
    {
        return UseGuestFatalEventRecord(source);
    }

    if (patch != nullptr
        && (patch->insert_offset < 0 || patch->insert_offset > record_size
            || patch->insert_size < 0
            || patch->insert_size > MaxFatalEventRecordSize - record_size))
    {
        return UseGuestFatalEventRecord(source);
    }

    if (event0_patch != nullptr
        && FatalEvent0Fingerprint(source, record_size)
            != event0_patch->ps2_fingerprint)
    {
        return UseGuestFatalEventRecord(source);
    }

    if (patch != nullptr
        && memcmp(source, patch->ps2_record, record_size) != 0)
    {
        return UseGuestFatalEventRecord(source);
    }

    const int scratch_size = record_size + inserted_bytes;
    if (fatal_event_scratch.event_no == event_no
        && fatal_event_scratch.source == source
        && fatal_event_scratch.size == scratch_size)
    {
        return fatal_event_scratch.record;
    }

    if (event0_patch != nullptr)
    {
        memcpy(fatal_event_scratch.record, source, event0_patch->insert_offset);
        u_char* commands =
            fatal_event_scratch.record + event0_patch->insert_offset;
        for (int i = 0; i < event0_patch->furniture_count; ++i)
        {
            WriteFatalEvent0FurnAct(commands + i * 6,
                                    event0_patch->furniture[i]);
        }
        memcpy(fatal_event_scratch.record + event0_patch->insert_offset
                   + inserted_bytes,
               source + event0_patch->insert_offset,
               record_size - event0_patch->insert_offset);
    }
    else if (patch != nullptr)
    {
        memcpy(fatal_event_scratch.record, source, patch->insert_offset);
        memcpy(fatal_event_scratch.record + patch->insert_offset, patch->action,
               patch->insert_size);
        memcpy(fatal_event_scratch.record + patch->insert_offset + patch->insert_size,
               source + patch->insert_offset,
               record_size - patch->insert_offset);
    }
    else
    {
        std::size_t patched_size = 0;
        if (!EventDisplay::PatchEventRecord(
                static_cast<std::uint8_t>(ingame_wrk.msn_no),
                static_cast<std::uint8_t>(event_no), source,
                static_cast<std::size_t>(record_size),
                fatal_event_scratch.record,
                sizeof(fatal_event_scratch.record), &patched_size)
            || patched_size != static_cast<std::size_t>(scratch_size))
        {
            return UseGuestFatalEventRecord(source);
        }
    }

    fatal_event_scratch.event_no = event_no;
    fatal_event_scratch.source = source;
    fatal_event_scratch.size = scratch_size;
    return fatal_event_scratch.record;
}
} // namespace

#define DEG2RAD(x) ((float)(x)*PI/180.0f)

void EventWrkInit()
{
    ResetFatalEventScratch();
    memset(&ev_wrk, 0, sizeof(ev_wrk));
    memset(event_stts, 0, sizeof(event_stts));
    black_time = 0;
    load_file_id = 0;
}

void EventInit()
{
    int i;

    if (event_stts[0] == 0)
    {
        ingame_wrk.mode = INGAME_MODE_EVENT;

        ev_wrk.evt_no = 0;
        ev_wrk.mode = 1;
        ev_wrk.btl_ene = 0xff;
        ev_wrk.use_item = 0xff;
        ev_wrk.msg_init = 0;
        ev_wrk.pht_2d = 0xff;

        for (i = 0; i <= 9; i++)
        {
            ev_wrk.pht_ev[i] = 0xff;
        }

        for (i = 0; i <= 1; i++)
        {
            ev_wrk.gst_door[i] = 0xff;
        }

        EventMain();
    }
}

void EventMain()
{
    int i;
    int loop;
    int *addr;
    u_char *dat_adr;
    short int scene_no;
    const int event_no = ev_wrk.evt_no;

    if (event_no != last_fatal_event_no)
    {
        ResetFatalEventScratch();
        last_fatal_event_no = event_no;
    }

    addr = (int *)MikuPan_GetHostPointer(MSN_TITLE_DAT_ADDRESS);
    addr++;
    addr = (int *)MikuPan_GetHostPointer(*addr + MSN_TITLE_DAT_ADDRESS + event_no * 4);
    dat_adr = (u_char *)MikuPan_GetHostPointer(*addr + MSN_TITLE_DAT_ADDRESS);
    dat_adr = FatalEventAction(dat_adr, event_no);

    loop = 1;

    while(loop)
    {
        switch (dat_adr[0])
        {
        case MSG_DISP:
            if (dat_adr[1] == 0)
            {
                if (ev_wrk.msg_init == 0)
                {
                    SetMessageAddr(GetEventMessageAddr(*(short*)&dat_adr[2]));

                    ev_wrk.msg_init = 1;
                }

                if (ev_wrk.msg_init == 1)
                {
                    if (key_now[5][0] == 1)
                    {
                        MessageWaitOff();
                    }

                    if (SetMessage() == 0)
                    {
                        ev_wrk.msg_init = 2;
                    }

                    loop = 0;
                }
            }
            dat_adr += 4;
        break;
        case MOVIE_PLAY:
            if (dat_adr[1] == 0)
            {
                u_char temp_s2;
                u_char temp_s4;

                scene_no = dat_adr[2];
                temp_s2 = dat_adr[4];
                temp_s4 = dat_adr[6];

                eff_filament_off = 1;

                if (EventSceneCtrl(scene_no) == 2)
                {
                    dat_adr[1] = 1;
                    event_stts[ev_wrk.evt_no] = 1;
                    ingame_wrk.stts &= 0xD7;

                    if (temp_s2 != 0)
                    {
                        ingame_wrk.stts |= 0x20 | 0x8;

                        AdpcmSceneStop();
                        AdpcmMapNoUse();

                        if (temp_s4 == 0)
                        {
                            SetSysBackColor(0, 0, 0);
                            scene_bg_color = 0;
                        }
                        else
                        {
                            SetSysBackColor(0xFF, 0xFF, 0xFF);
                            scene_bg_color = 1;
                        }
                    }
                    else
                    {
                        SetSysBackColor(0, 0, 0);
                        scene_bg_color = 0;
                        SeRevival(0x1E);
                        eff_filament_off = 0;
                        AdpcmMapUse();

                        if (scene_no == 0x21)
                        {
                            r022_light_on = 1;

                            SetPreRenderR022(1);
                        }
                    }

                }
                dat_adr += 8; // it doesn't matter what increment is used (dat_adr is a local variable)
                return;
            }

            dat_adr += 8;
        break;
        case SAVE_POINT:
            SavePointMenuOpen();

            dat_adr += 2;
        break;
        case GAME_CLEAR:
            dat_adr += 2;
        break;
        case SPCL_REQ:
            ingame_wrk.mode = INGAME_MODE_SPECIAL_EVENT;
            loop = 0;
            SpecialEventInit(dat_adr[1]);
        break;
        case CG2D_DISP:
            dat_adr += 0xC;
        break;
        case DSP3D_OFF:
            if (dat_adr[1] == 0)
            {
                ingame_wrk.stts |= 0x20;
                dat_adr[1] = 1;
            }
            dat_adr += 2;
        break;
        case DSP3D_ON:
            if (dat_adr[1] == 0)
            {
                ingame_wrk.stts &= 0x80 | 0x40 | 0x10 | 0x8 | 0x4 | 0x2 | 0x1;
                dat_adr[1] = 1;
            }
            dat_adr += 2;
        break;
        case EV_BGM_REQ:
            if (dat_adr[1] == 0)
            {
                dat_adr[1] = 1;
            }
            dat_adr += 4;
        break;
        case EV_BGM_STOP:
            if (dat_adr[1] == 0)
            {
                dat_adr[1] = 1;
            }
            dat_adr += 4;
        break;
        case ADPCM_REQ:
            if (dat_adr[1] == 0)
            {
                AdpcmPlayEvent(*(short*)&dat_adr[2], *(u_short*)&dat_adr[4], *(short*)&dat_adr[6]);
                dat_adr[1] = 1;
            }
            dat_adr += 8;
        break;
        case ADPCM_STOP:
            if (dat_adr[1] == 0)
            {
                AdpcmStopEvent(*(short*)&dat_adr[2]);
                dat_adr[1] = 1;
            }
            dat_adr += 4;
        break;
        case EV_SE_REQ:
            if (dat_adr[1] == 0)
            {
                SeEvReq(dat_adr[2], dat_adr[3], 0, 0);
                dat_adr[1] = 1;
            }
            dat_adr += 4;
        break;
        case EV_SE_STOP:
            if (dat_adr[1] == 0)
            {
                SeEvStop(dat_adr[2]);
                dat_adr[1] = 1;
            }
            dat_adr += 4;
        break;
        case PLYR_DSP_OFF:
            if (dat_adr[1] == 0)
            {
                plyr_wrk.sta |= 0x10;
                dat_adr[1] = 1;
            }
            dat_adr += 2;
        break;
        case PLYR_DSP_ON:
            if (dat_adr[1] == 0)
            {
                plyr_wrk.sta &= ~0x10;
                dat_adr[1] = 1;
            }
            dat_adr += 2;
        break;
        case PPOS_SET:
            if (dat_adr[1] == 0)
            {
                plyr_wrk.move_box.pos[0] = *(u_short*)&dat_adr[2];
                plyr_wrk.move_box.pos[1] = *(short*)&dat_adr[4];
                plyr_wrk.move_box.pos[2] = *(u_short*)&dat_adr[6];
                plyr_wrk.mvsta = 0;
                SetPlyrAnime(0, 0);
                dat_adr[1] = 1;
            }
            dat_adr += 8;
        break;
        case PROT_SET:
            if (dat_adr[1] == 0)
            {
                plyr_wrk.move_box.rot[1] = SetRot360(*(short*)&dat_adr[2]);
                dat_adr[1] = 1;
            }
            dat_adr += 4;
        break;
        case ENE_SET:
            EventEnemySet(dat_adr);
            dat_adr += 0xA;
        break;
        case EPOS_SET:
            if (dat_adr[1] == 0)
            {
                ene_wrk[dat_adr[2]].move_box.pos[0] = *(u_short*)&dat_adr[4];
                ene_wrk[dat_adr[2]].move_box.pos[1] = *(short*)&dat_adr[6];
                ene_wrk[dat_adr[2]].move_box.pos[2] = *(u_short*)&dat_adr[8];
                ene_wrk[dat_adr[2]].move_box.pos[3] = 1.0f;
                dat_adr[1] = 1;
            }
            dat_adr += 0xA;
        break;
        case EROT_SET:
            if (dat_adr[1] == 0)
            {
                ene_wrk[dat_adr[2]].move_box.rot[1] = SetRot360(*(short*)&dat_adr[4]);
                ene_wrk[dat_adr[2]].move_box.rot[3] = 1.0f;
                dat_adr[1] = 1;
            }
            dat_adr += 6;
        break;
        case ENE_SE_LOAD:
            if (dat_adr[1] == 0)
            {
                dat_adr[1] = 1;
            }
            dat_adr += 6;
        break;
        case ITEM_GET:
            if (dat_adr[1] == 0)
            {
                if (poss_item[dat_adr[2]] + dat_adr[3] < 99)
                {
                    poss_item[dat_adr[2]] += dat_adr[3];
                }
                else
                {
                    poss_item[dat_adr[2]] = 99;
                }
                if (poss_item[9] != 0)
                {
                    poss_item[9] = 1;
                }

                dat_adr[1] = 1;
            }
            dat_adr += 4;
        break;
        case ITEM_LOST:
            if (dat_adr[1] == 0)
            {
                if (dat_adr[3] < poss_item[dat_adr[2]])
                {
                    poss_item[dat_adr[2]]--;
                }
                else
                {
                    poss_item[dat_adr[2]] = 0;
                }
                dat_adr[1] = 1;
            }
            if (dat_adr[2] == 9)
            {
                if (ingame_wrk.clear_count != 0)
                {
                    poss_item[9] = 1;
                }
            }
            dat_adr += 4;
        break;
        case ITEM_SET:
            if (dat_adr[1] == 0)
            {
                // MSN_TITLE_DAT_ADDRESS currently holds the PS2 chapter event file.
                const bool classic = MikuPanXbox::ApplyMapItemEvent(dat_adr[2], true, false);
                const bool mirror = MikuPanXbox::ApplyFatalMirrorPiecePlacements(
                    ingame_wrk.msn_no, ev_wrk.evt_no, dat_adr[2], true);
                if (classic || mirror)
                    ItemDispDataRenew();
                dat_adr[1] = 1;
            }
            dat_adr += 4;
        break;
        case ITEM_FIND:
            loop = 0;
            ItemGet(4, dat_adr[1], dat_adr[2], dat_adr[4]);
            ingame_wrk.mode = INGAME_MODE_GET_ITEM;
            ev_wrk.get_item = 1;
            event_stts[ev_wrk.evt_no] = 1;
            ev_wrk.evt_no = 0xFFU;
            ev_wrk.mode  = 0;
        break;
        case ITEM_DEL:
            if (dat_adr[1] == 0)
            {
                if (MikuPanXbox::ApplyMapItemEvent(dat_adr[2], false, false))
                    ItemDispDataRenew();
                dat_adr[1] = 1;
            }
            dat_adr += 4;
        break;
        case FILE_GET:
            if (dat_adr[1] == 0)
            {
                if (poss_file[dat_adr[2]][dat_adr[3]] != 3)
                {
                    poss_file[dat_adr[2]][dat_adr[3]] = 2;
                }
                dat_adr[1] = 1;
            }
            dat_adr += 4;
        break;
        case FILE_SET:
            if (dat_adr[1] == 0)
            {
                poss_file[dat_adr[2]][dat_adr[3]] = 1;
                dat_adr[1] = 1;
                ItemDispDataRenew();
            }
            dat_adr += 4;
        break;
        case FILE_FIND:
            loop = 0;
            ItemGet(dat_adr[2], dat_adr[3], dat_adr[4], dat_adr[6]);
            ingame_wrk.mode = INGAME_MODE_GET_ITEM;
            ev_wrk.get_item = 1;
            event_stts[ev_wrk.evt_no] = 1;
            ev_wrk.evt_no = 0xFFU;
            ev_wrk.mode  = 0;
        break;
        case FILE_DEL:
            if (dat_adr[1] == 0)
            {
                poss_file[dat_adr[2]][dat_adr[3]] = 0;
                dat_adr[1] = 1;
                ItemDispDataRenew();
            }
            dat_adr += 4;
        break;
        case DOOR_LOCK:
            if (dat_adr[1] == 0)
            {
                DoorKeyLockOnly(*(u_short*)&dat_adr[2]);
                dat_adr[1] = 1;
            }
            dat_adr += 4;
        break;
        case DOOR_UNLOCK:
            if (dat_adr[1] == 0)
            {
                DoorKeyUnlockOnly(*(short*)&dat_adr[2]);
                dat_adr[1] = 1;
            }
            dat_adr += 4;
        break;
        case DOOR_OPEN:
            if (dat_adr[1] == 0)
            {
                DoorSttsChange(*(short*)&dat_adr[2], 4);
                dat_adr[1] = 1;
            }
            dat_adr += 4;
        break;
        case DOOR_CLOSE:
            if (dat_adr[1] == 0)
            {
                DoorSttsChange(*(short*)&dat_adr[2], 1);
                dat_adr[1] = 1;
            }
            dat_adr += 4;
        break;
        case DOOR_OPNING:
            if (dat_adr[1] == 0)
            {
                DoorSttsChange(*(short*)&dat_adr[2], 3);
                dat_adr[1] = 1;
            }
            dat_adr += 4;
        break;
        case DOOR_OPNF:
            if (dat_adr[1] == 0)
            {
                DoorSttsChange(*(short*)&dat_adr[2], 5);
                dat_adr[1] = 1;
            }
            dat_adr += 4;
        break;
        case DOOR_CLSING:
            if (dat_adr[1] == 0)
            {
                DoorSttsChange(*(short*)&dat_adr[2], 6);
                dat_adr[1] = 1;
            }
            dat_adr += 4;
        break;
        case DOOR_APPEAR:
            if (dat_adr[1] == 0)
            {
                DoorPassSetHide(*(short*)&dat_adr[2]);
                dat_adr[1] = 1;
            }
            dat_adr += 4;
        break;
        case DOOR_CNG:
            if (dat_adr[1] == 0)
            {
                DoorChangeModel(*(short*)&dat_adr[2], *(short*)&dat_adr[4]);
                dat_adr[1] = 1;
            }
            dat_adr += 6;
        break;
        case DOOR_DSP:
            DoorDispOnOff(*(short*)&dat_adr[2], dat_adr[1]);
            dat_adr += 4;
        break;
        case ROT_DOOR_CNG:
            ChangeRotDoorFaceRoomId(*(short*)&dat_adr[2], dat_adr[1]);
            dat_adr += 4;
        break;
        case DOOR_PST:
            DoorPassSetTouch(*(short*)&dat_adr[2]);
            dat_adr += 4;
        break;
        case FURN_ACT:
            if (dat_adr[1] == 0)
            {
                if (dat_adr[4] != 0)
                {
                    FurnActOnEve(*(short*)&dat_adr[2]);
                }
                else
                {
                    FurnActOffEve(*(short*)&dat_adr[2]);
                }
            }
            dat_adr += 6;
        break;
        case FATTR_CNG:
            if (dat_adr[1] == 0)
            {
                SetFurnAttrEve(*(short*)&dat_adr[2], *(short*)&dat_adr[4], dat_adr[6]);
            }
            dat_adr += 8;
        break;
        case PHOTO_LOCK:
            if (dat_adr[1] != 0)
            {
                plyr_wrk.sta = plyr_wrk.sta & 0xFFFFFFFD;
            }
            else
            {
                plyr_wrk.sta |= 0x2;
            }

            if (ingame_wrk.clear_count != 0)
            {
                plyr_wrk.sta = plyr_wrk.sta & 0xFFFFFFFD;
            }
            dat_adr += 2;
        break;
        case PHT_EV_SET:
            ev_wrk.pht_ev[dat_adr[1]] = dat_adr[2];
            dat_adr += 4;
        break;
        case PHT_EV_CLR:
            for (i = 0; i < 10; i++)
            {
                ev_wrk.pht_ev[i] = 0xFF;
            }
            dat_adr += 2;
        break;
        case PGST_SET:
            PuzzleGhostReq(dat_adr[1]);
            dat_adr += 2;
        break;
        case PGST_REQ:
            PuzzleGhostLoadReq(dat_adr[1]);
            dat_adr += 2;
        break;
        case AGST_END:
            if (dat_adr[1] == 0)
            {
                EndAutoEne(1);
                dat_adr[1] = 1;
            }
            dat_adr += 2;
        break;
        case ZGST_PAUSE:
            ap_wrk.stts |= 0x80;
            dat_adr += 2;
        break;
        case ZGST_RSTRT:
            ap_wrk.stts &= 0x7F;
            dat_adr += 2;
        break;
        case FGST_PAUSE:
            FloatGhostAppearStop();
            dat_adr += 2;
        break;
        case FGST_RSTRT:
            FloatGhostAppearStart();
            dat_adr += 2;
        break;
        case ROOM_FG_RS:
            ap_wrk.room_fg[dat_adr[1]] = 1;
            dat_adr += 2;
        break;
        case ROOM_FG_PS:
            ap_wrk.room_fg[dat_adr[1]] = 0;
            dat_adr += 2;
        break;
        case FGST_DEL:
            FuyuEneRelease();
            dat_adr += 2;
        break;
        case RGST_PAUSE:
            ap_wrk.stts |= 0x20;
            dat_adr += 2;
        break;
        case RGST_RSTRT:
            ap_wrk.stts &= 0xDF;
            dat_adr += 2;
        break;
        case EVAP_FGST:
            ap_wrk.fg_ap = 0x3E8;
            dat_adr += 2;
        break;
        case EVAP_ZGST:
            ap_wrk.zh_ap = 0x3E8;
            ap_wrk.stts |= 4;
            dat_adr += 2;
        break;
        case SGST_SET:
            loop = 0;
            SettleGhostAppearReq(dat_adr[1]);
            event_stts[ev_wrk.evt_no] = 1;
            ev_wrk.evt_no  = 0xFFU;
            ev_wrk.mode = 0;
            dat_adr += 2;
        break;
        case DEL_LOAD:
            if (dat_adr[1] == 0)
            {
                DelDataLoadWrk(*(short*)&dat_adr[2]);
                dat_adr[1] = 1;
            }
            dat_adr += 4;
        break;
        case FLR_CNG:
            MapFloorChange(dat_adr[1]);
            dat_adr += 2;
        break;
        case PDOOR_OPEN:
            DoorOpenShiftForce(*(short*)&dat_adr[2]);
            if (ev_wrk.btl_lock != 0)
            {
                UnlockAllDoorInNowRoom();
                ev_wrk.btl_lock = 0;
            }
            dat_adr += 4;
        break;
        case DCAM_SET:
            ReqDramaCamera(dat_adr[1], *(short*)&dat_adr[2], *(short*)&dat_adr[4]);
            CameraNoRenewEach(MAP_CAMERA_D);
            dat_adr += 6;
        break;
        case BTL_LOCK:
            DoorLockBattleSet();
            dat_adr += 2;
        break;
        case MONO_DISP:
            ChangeMonochrome(dat_adr[1]);
            dat_adr += 2;
        break;
        case ZGST_DISP:
            ChangeMAGATOKI2(dat_adr[1]);
            dat_adr += 2;
        break;
        case EV_BLACK_OUT:
            if (dat_adr[1] == 0)
            {
                black_time = 64;
                SetBlackOut2(black_time);
                dat_adr[1] = 1;
            }
            if (black_time != 0)
            {
                loop = 0;
                black_time--;
            }
            dat_adr += 2;
        break;
        case EV_BLACK_IN:
            if (dat_adr[1] == 0)
            {
                SetBlackIn2(64);
                dat_adr[1] = 1;
            }
            dat_adr += 2;
        break;
        case EV_SE_LOAD:
            if (dat_adr[1] == 0)
            {
                load_file_id = SeFileLoadAndSetWide(*(short*)&dat_adr[2]);
                dat_adr[1] = 1;
            }
            if (dat_adr[1] == 1)
            {
                if ((load_file_id != -1) && (IsLoadEnd(load_file_id) == 0))
                {
                    loop = 0;
                }
                else
                {
                    dat_adr[1] = 2;
                }
            }
            dat_adr += 4;
        break;
        case HANYO_SE_REQ:
            if (dat_adr[1] == 0)
            {
               SeStartFix(SE_HANYOU,0,0x1000,0x1000,0);
                dat_adr[1] = 1U;
            }
            dat_adr += 2;
        break;
        case EV_SE_LOAD_BLK:
            if (dat_adr[1] == 0)
            {
                load_file_id = SeFileLoadAndSetWide(*(short*)&dat_adr[2]);
                SetBlackOut2(64);
                dat_adr[1] = 1;
            }
            if (black_time != 0)
            {
                loop = 0;
                black_time--;
            }
            if (dat_adr[1] == 1)
            {
                if (load_file_id != -1 && IsLoadEnd(load_file_id) == 0)
                {
                    loop = 0;
                }
                else
                {
                    dat_adr[1] = 2;
                }
            }
            dat_adr += 4;
        break;
        case OTHR_END:
            if (dat_adr[1] == 0)
            {
                const unsigned target = dat_adr[2] | (dat_adr[3] << 8);
                event_stts[target] = 1;
                if (MikuPanXbox::ApplyFatalMirrorPiecePlacements(
                        ingame_wrk.msn_no, ev_wrk.evt_no, target, false))
                {
                    dat_adr[1] = 1;
                    ItemDispDataRenew();
                }
            }
            dat_adr += 4;
        break;
        case NEXT_MSN:
            if (ingame_wrk.msn_no == 4)
            {
                EndingInit();
            }
            else if (ingame_wrk.msn_no != 0)
            {
                InterMissionInit();
            }
            else
            {
                ingame_wrk.msn_no += 1;
                NewgameItemInit2();
                InterMissionEnd();
            }
            ev_wrk.evt_no = 0xFF;
            loop = 0;
            ev_wrk.mode  = 0;
        break;
        case NV_END:
            if (ingame_wrk.mode != INGAME_MODE_SAVE_POINT)
            {
                ingame_wrk.mode = INGAME_MODE_NOMAL;
            }
            ev_wrk.evt_no = 0xFF;
            loop = 0;
            ev_wrk.mode  = 0;
        break;
        case EV_END:
            ingame_wrk.mode = INGAME_MODE_NOMAL;
            event_stts[ev_wrk.evt_no] = 1;
            loop = 0;
            ev_wrk.evt_no = 0xFF;
            ev_wrk.mode  = 0;
        break;
        }
    }
}

void EventOpenMain()
{
    if (ingame_wrk.mode != INGAME_MODE_EVENT && ev_wrk.get_item == 0 && IsDoorOpenCtrlMode() == 0 && EventOpenCtrl() != 0)
    {
        ingame_wrk.mode = INGAME_MODE_EVENT;
        ev_wrk.mode = 1;
    }
}

u_char EventOpenCtrl()
{
    int i;

    for (i = 0; i <= 15; i++)
    {
        if (ev_wrk.pos_req[i] != 0xFF && event_stts[ev_wrk.pos_req[i]] == 0 && EventOpenJudge(ev_wrk.pos_req[i]) != 0)
        {
            ev_wrk.evt_no = ev_wrk.pos_req[i];
            ev_wrk.use_item = 0xFF;
            ev_wrk.msg_init = 0;

            return 1;
        }
    }

    ev_wrk.use_item = 0xff;

    return 0;
}

u_char EventOpenJudge(short int event_no)
{
    int i;
    int *addr;
    sceVu0FVECTOR ev_pos;

    if (PuzzleGhostContinue(event_no) != 0)
    {
        return 0;
    }

    if (ev_wrk.get_item != 0)
    {
        return 0;
    }

    addr = (int *)MikuPan_GetHostPointer(MSN_TITLE_DAT_ADDRESS);
    addr = (int *)(*addr + (event_no * 4 + (int64_t)addr));
    addr = (int *)MikuPan_GetHostPointer(*addr + MSN_TITLE_DAT_ADDRESS);

    if (ap_wrk.zh_mode != ZH_NO_REQ && ((u_char *)addr)[3] != 202)
    {
        return 0;
    }

    if (plyr_wrk.sta & 1)
    {
        if (((u_char *)addr)[3] < 200 && ((u_char *)addr)[3] != 20 && ((u_char *)addr)[3] != 191 && ((u_char *)addr)[3] != 30)
        {
            return 0;
        }
    }

    for (i = 0; i < ((u_char *)addr)[0]; i++)
    {
        // skip the first 4 u_chars + 2 u_shorts and cycle over the next ((u_char *)addr)[0] shorts
        if (event_stts[(&((short *)addr)[4])[i]] == 0)
        {
            return 0;
        }
    }

    for (i = 0; i < ((u_char *)addr)[1]; i++)
    {
        // skip the first 4 u_chars + 2 u_shorts + ((u_char *)addr)[0] shorts and cycle over the next ((u_char *)addr)[1] shorts
        if (poss_item[(&((short *)addr)[4] + ((u_char *)addr)[0])[i]] == 0)
        {
            return 0;
        }
    }

    if (((u_char *)addr)[3] == 11 && ((u_char *)addr)[2] != ev_wrk.use_item)
    {
        return 0;
    }

    if (((u_char *)addr)[3] == 10 || ((u_char *)addr)[3] == 201 || ((u_char *)addr)[3] == 13)
    {
        if (plyr_wrk.mode != PMODE_NORMAL || CROSS_PRESSED() != 1 || GetLoadStartLock() != 0)
        {
            return 0;
        }
    }

    if (((u_char *)addr)[3] == 12)
    {
        if (ev_wrk.use_item == 0xff)
        {
            if (plyr_wrk.mode != PMODE_NORMAL || CROSS_PRESSED() != 1 || GetLoadStartLock() != 0)
            {
                return 0;
            }
        }
        else
        {
            if (((u_char *)addr)[2] != ev_wrk.use_item)
            {
                return 0;
            }
        }
    }

    if (((u_char *)addr)[3] == 30 && ((u_char *)addr)[2] != ev_wrk.pht_2d)
    {
        return 0;
    }

    if (((u_char *)addr)[3] == 40 && ((u_char *)addr)[2] != ev_wrk.pht_furn)
    {
        return 0;
    }

    ev_pos[0] = ((u_short *)addr)[2];
    ev_pos[2] = ((u_short *)addr)[3];

    if (ev_pos[0] != 0.0f && ev_pos[2] != 0.0f)
    {
        if (OutSightChk(ev_pos, plyr_wrk.move_box.pos, plyr_wrk.move_box.rot[1], DEG2RAD(60), 10000.0f) != 0)
        {
            if (((u_char *)addr)[3] != 13)
            {
                return 0;
            }

            if (GetDistV(ev_pos,plyr_wrk.move_box.pos) > 100.0f)
            {
                return 0;
            }
        }
    }

    const u_char event_type = ((u_char *)addr)[3];
    const int keep_finder_raised =
        mikupan_configuration.keep_finder_raised_for_apparitions != 0
        && event_type == 20;

    if (!keep_finder_raised && event_type < 190
        && plyr_wrk.mode == PMODE_FINDER)
    {
        FinderEndSet();
    }
    else if (!keep_finder_raised && event_type == 0xff
             && plyr_wrk.mode == PMODE_FINDER)
    {
        FinderEndSet();
    }

    return 1;
}

int64_t GetEventMessageAddr(short int msg_no)
{
    u_char *addr;
    char mod_category[24];

    std::snprintf(mod_category, sizeof(mod_category), "m%d_event#msg",
                 ingame_wrk.msn_no);
    const int64_t mod_addr = MikuPan_GetTextModAddr(mod_category, msg_no);
    if (mod_addr != 0)
    {
        return mod_addr;
    }

    addr = (u_char *)MikuPan_GetHostPointer(Get4Byte((u_char *)MikuPan_GetHostPointer(MSN_TITLE_DAT_ADDRESS + 2 * 4)));
    addr += msg_no * 4 + MSN_TITLE_DAT_ADDRESS;
    addr = (u_char *)MikuPan_GetHostPointer(Get4Byte(addr));

    return (int64_t)addr + MSN_TITLE_DAT_ADDRESS;
}

void EventEnemySet(u_char *addr)
{
    int i;

    ev_wrk.end_ev = addr[1];
    i = addr[2];

    if (ene_wrk[i].sta & 1)
    {
        ene_wrk[i].sta |= 0x2000;

        EneWrkReleaseChk(&ene_wrk[i]);
    }

    ev_wrk.btl_ene = addr[3];

    ene_wrk[i].dat_no = addr[3];
    ene_wrk[i].move_box.pos[0] = ((u_short *)addr)[2];
    ene_wrk[i].move_box.pos[1] = ((short *)addr)[3];
    ene_wrk[i].move_box.pos[2] = ((u_short *)addr)[4];
    ene_wrk[i].sta = 2;

    if (i == 3)
    {
        ene_wrk[i].type = 2;
    }
    else
    {
        ene_wrk[i].type = 0;
    }
}

int BattleEndEventOpenJudge(u_char ene_no)
{
    if (ingame_wrk.game != 1)
    {
        if (ev_wrk.btl_ene != ene_no)
        {
            return 0;
        }

        if (event_stts[ev_wrk.end_ev] != 0)
        {
            return 0;
        }

        if (EventOpenJudge(ev_wrk.end_ev) != 0)
        {
            ev_wrk.evt_no = ev_wrk.end_ev;
            ingame_wrk.mode = INGAME_MODE_EVENT;
            ingame_wrk.stts &= 0xdf;
            ev_wrk.mode = 1;
            ev_wrk.msg_init = 0;
            ev_wrk.btl_ene = 0xff;


            return 1;
        }
    }

    return 0;
}

int PhotoEventOpenJudge(u_char pht_2d, u_char pht_furn)
{
    int i;

    if (ingame_wrk.game == 1)
    {
        return 0;
    }

    ev_wrk.pht_2d = pht_2d;
    ev_wrk.pht_furn = pht_furn;

    for (i = 0; i < 10; i++)
    {
        if (
            event_stts[ev_wrk.pht_ev[i]] == 0 &&
            ev_wrk.pht_ev[i] != 0xff &&
            EventOpenJudge(ev_wrk.pht_ev[i]) != 0
        ) {
            ev_wrk.evt_no = ev_wrk.pht_ev[i];
            ingame_wrk.mode = INGAME_MODE_EVENT;
            ingame_wrk.stts &= 0xdf;
            ev_wrk.mode = 1;
            ev_wrk.pht_ev[i] = 0xff;
            ev_wrk.pht_2d = 0xff;
            ev_wrk.pht_furn = 0xff;
            ev_wrk.msg_init = 0;

            return 1;
        }
    }

    ev_wrk.pht_2d = 0xff;
    ev_wrk.pht_furn = 0xff;

    return 0;
}

bool IsPhotoClueComplete(u_char trigger, unsigned subject)
{
#ifndef BUILD_EU_VERSION
    if (ingame_wrk.game != 0 || ingame_wrk.msn_no >= 5 || subject >= 0xff)
        return false;

    // Use the same Japanese condition records that PhotoEventOpenJudge dispatches.
    const auto* entry = GetImgArrangementP(M0_EVENT_OBJ + ingame_wrk.msn_no);
    const auto* script = static_cast<const u_char*>(MikuPan_GetHostPointer(MSN_TITLE_DAT_ADDRESS));
    if (!entry || !script || entry->size < 8)
        return false;

    u_int table;
    memcpy(&table, script, sizeof(table));
    constexpr unsigned event_count = 0xff;
    if (table < 8 || table > entry->size || entry->size - table < event_count * sizeof(u_int))
        return false;

    // The first-night nameplate script registers event 65 only. The unused
    // event 194 has the same photo subject, so count it only if registered.
    constexpr unsigned nameplate_subject = 11;
    constexpr unsigned unused_nameplate_event = 194;
    const bool ignore_unused_nameplate_event = ingame_wrk.msn_no == 1 && trigger == PHT_2D
        && subject == nameplate_subject && MikuPan_IsJapaneseGameData()
        && memchr(ev_wrk.pht_ev, unused_nameplate_event, sizeof(ev_wrk.pht_ev)) == nullptr;

    bool completed = false;
    for (unsigned event = 0; event < event_count; ++event)
    {
        if (ignore_unused_nameplate_event && event == unused_nameplate_event)
            continue;
        u_int condition;
        memcpy(&condition, script + table + event * sizeof(condition), sizeof(condition));
        if (condition < 8 || condition > entry->size - 8)
            continue;
        if (script[condition + 2] == subject && script[condition + 3] == trigger)
        {
            // A later event can ask for the same subject again.
            if (!event_stts[event])
                return false;
            completed = true;
        }
    }
    return completed;
#else
    return false;
#endif
}

float SetRot360(short int rot360)
{
    float rot;

    rot = rot360 / 180.0F * PI;

    RotLimitChk(&rot);

    return rot;
}

int EventSceneCtrl(short int scene_no)
{
    int ret;

    ret = 0;

    switch(ev_wrk.movie_on)
    {
        case 0:
            if (ingame_wrk.stts & 0x20)
            {
                ingame_wrk.stts |= 0x20 | 0x8;

                if(SceneDecisionMovie(scene_no) == 0)
                {
                    if (SceneAllLoad(scene_no, (u_int *)MikuPan_GetHostPointer(SCENE_LOAD_ADDRESS)) != 0)
                    {
                        ev_wrk.movie_on = 4;
                        change_efbank = 0;

                        EventLoadDataInit();
                        SeStopAndBackup();
                        AdpcmMapNoUse();

                        scene_bg_load_flg = 1;
                    }

                    ret = 1;
                }
                else
                {
                    ret = 1;

                    SeStopAndBackup();
                    ReqMpegEvent(scene_no);

                    ev_wrk.movie_on = 3;
                    ingame_wrk.stts &= 0x80 | 0x40 | 0x10 | 0x4 | 0x2 | 0x1;
                }
            }
            else
            {
                if (SceneDecisionMovie(scene_no) == 0)
                {
                    SceneDataLoadReq(scene_no, (u_int *)MikuPan_GetHostPointer(SCENE_LOAD_ADDRESS));

                    change_efbank = 0;
                    ev_wrk.movie_on = 2;
                }
                else
                {
                    ev_wrk.movie_on = 1;
                }

                ret = 1;
            }
        break;
        case 2:
            if (SceneFadeOut() != 0)
            {
                if(SceneDataLoadWait())
                {
                    EventLoadDataInit();
                    AdpcmMapNoUse();

                    scene_bg_load_flg = 1;
                    ingame_wrk.stts |= 0x20 | 0x8;
                    ev_wrk.movie_on = 4;
                }
            }
        break;
        case 1:
            if (SceneFadeOut())
            {
                    ReqMpegEvent(scene_no);
                    ev_wrk.movie_on = 3;
                    ingame_wrk.stts |= 0x20 | 0x8;
            }
        break;
        case 3:
            if (movie_wrk.play_event_sta == 0)
            {
                ev_wrk.movie_on = 0;
                ingame_wrk.stts &= 0x80 | 0x40 | 0x10 | 0x8 | 0x4 | 0x2 | 0x1;

                AdpcmSceneStop();
                SetRenewDoorAddrForMovie();

                ret = 2;
            }
        break;
        case 4:
            if (EventLoadData(scene_no) != 0)
            {
                scene_bg_load_flg = 0;
            }

            gra2dDraw(GRA2D_CALL_IG0E);
            SceneDraw(scene_no);
            gra2dDraw(GRA2D_CALL_IG1E);
            gra2dDraw(GRA2D_CALL_IG2);

            if (SceneIsEnd() != 0)
            {
                ev_wrk.movie_on = 5;

                ret = 0;
            }
            else
            {
                SetSysBackColor(0,0,0);

                ret = 1;
            }
        break;
        case BTL_LOCK_AFTER_MSG:
            if (EventLoadData(scene_no))
            {
                Init3D();

                change_efbank = 1;
                ev_wrk.movie_on = 0;

                ret = 2;
            }
    }

    return ret;
}

int SceneFadeOut()
{
    static int fade_cnt = 0;
    static int fade_cnt2 = 0;
    int ret;
    int frame;
    float alpha;

    ret = 0;
    frame = 30;

    if (fade_cnt2 > 0)
    {
        fade_cnt2 -= 1;

        if (fade_cnt2 <= 0)
        {
            fade_cnt2 = 0;
            ret = 1;
        }

        {
            float eff_hw, eff_hh;
            MikuPan_GetFullScreenHalfExtent(&eff_hw, &eff_hh);
            SceneSetSquare(1, 320.0f - eff_hw, 224.0f - eff_hh, eff_hw * 2.0f, eff_hh * 2.0f, 0, 0, 0, 0x80);
        }

        return ret;
    }

    if (fade_cnt == 0)
    {
        AdpcmPreSceneFadeOut(30);
        SeStopAndBackup();

        fade_cnt = frame;
    }
    else
    {
        fade_cnt--;
    }

    alpha = (128.0f / frame) * (frame - fade_cnt);

    if (alpha < 0.0f)
    {
        alpha = 0.0f;
    }

    if (fade_cnt <= 0)
    {
        fade_cnt = 1;

        if (IsFadeoutEndAdpcmScene() != 0)
        {
            fade_cnt2 = 10;
            fade_cnt = 0;
            ingame_wrk.stts |= 0x28;
        }
    }

    {
        float eff_hw, eff_hh;
        MikuPan_GetFullScreenHalfExtent(&eff_hw, &eff_hh);
        SceneSetSquare(1, 320.0f - eff_hw, 224.0f - eff_hh, eff_hw * 2.0f, eff_hh * 2.0f, 0, 0, 0, alpha);
    }

    return ret;
}

int black_time = 0;
int load_file_id = 0;
int ending_mode = 0;
#ifdef _WIN32
static bool xbox_fatal_result = false;
static bool xbox_credits_started = false;

static void RetryFatalEndingOrReturnToTitle()
{
    const SDL_MessageBoxButtonData buttons[] = {
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, MikuPan_Translate("Retry")},
        {0, 2, MikuPan_Translate("Return to the title screen.")},
    };
    const SDL_MessageBoxData dialog = {
        SDL_MESSAGEBOX_ERROR, nullptr, MikuPan_Translate("Game data unavailable"),
        MikuPan_Translate("The Xbox ending could not be played. Restore the Japanese Xbox data including scene5030.wmv and retry. Returning to the title screen will discard unsaved progress."),
        2, buttons, nullptr,
    };
    int choice = 0;
    if (SDL_ShowMessageBox(&dialog, &choice) && choice == 2)
    {
        MikuPan::Xbox::ReleaseThirdEndingCredits();
        MikuPan::Xbox::ReleaseFatalResultTextures();
        sys_wrk.reset = 1;
        return;
    }
    MikuPan::Xbox::PrepareEndingAssets(std::filesystem::u8path(MikuPan_GetBaseDirectory()) / "binary");
}
#endif
int clear_disp = 0;
int clear_disp_mode = 0;
int first_clear_flg = 0;

void InterMissionInit()
{
    ingame_wrk.mode = INGAME_MODE_INTER_MSN;
    ingame_wrk.stts |= 0x20;
    ingame_wrk.msn_no += 1;
    ap_wrk.fgst_no = 0xff;
    ev_wrk.spev_tmp[0] = 0;
    effect_disp_flg = 1;

    EAdpcmFadeOut(60);
    AdpcmMapCtrlInit();
    SeStopAll();
    SavePointMenuOpenInit(1);
}

void InterMissionEnd()
{
    ingame_wrk.stts &= 0xdf;
    ev_wrk.spev_tmp[0] = 0;
    ev_wrk.next_msn = 1;

    InGameInit();

    ingame_wrk.mode = INGAME_MODE_MSN_TITLE;
    ap_wrk.fgst_no = 0xff;

    MissionTitleInit(ingame_wrk.msn_no);
}

void InterMissionMain()
{
    if (SavePointMenuMain(1) != 0 && IsEndAdpcmFadeOut() != 0)
    {
        InterMissionEnd();
    }
}

void DoorLockBattleSet()
{
    if (ev_wrk.btl_lock != 1)
    {
        LockAllDoorInNowRoom();

        ev_wrk.btl_lock = 1;
    }
}

void DoorLockBattleAfter()
{
    if (EnemyUseJudge(1) == 0)
    {
        if (ev_wrk.btl_lock == 1)
        {
            if (find_wrk.mode == 0 && ingame_wrk.mode != INGAME_MODE_GET_ITEM && plyr_wrk.mode == PMODE_MSG_DISP)
            {
                plyr_wrk.mode = PMODE_NORMAL;

                ReqEneStop(0,0);
            }

            UnlockAllDoorInNowRoom();

            ev_wrk.btl_lock = 0;
        }
        else if (ev_wrk.btl_lock == 2)
        {
            ev_wrk.btl_lock = 4;
        }
    }
}

void LockBattleDoorOpen(void)
{
    if (ev_wrk.btl_lock == 1 || ev_wrk.btl_lock == 2)
    {
        plyr_wrk.mode = PMODE_MSG_DISP;

        ReqEneStop(1, 0);
    }
    else if (ev_wrk.btl_lock == 4)
    {
        plyr_wrk.mode = PMODE_MSG_DISP;

        ReqEneStop(1, 0);
    }
}

int LockBattleAfterJudge()
{
  return ev_wrk.btl_lock == 4;
}

bool ArmoredWarriorSealMessageActive()
{
    return ingame_wrk.game == 0 && ingame_wrk.msn_no == 4 && ingame_wrk.difficult == 2
        && MikuPanXbox::SavedFatalProfile()
        && MikuPanXbox::save_extension[MikuPanXbox::SaveFields::ArmoredPhase] == 3;
}

void LockBattleDoorOpenMSGDisp()
{
    if (ArmoredWarriorSealMessageActive())
    {
        SetMessageV3((u_char *)GetIngameMSGAddr(IGMSG_MENU_MSG, 28), 0x64000);
        if (CROSS_PRESSED() == 1)
            MessageWaitOff();
        if (MesStatusCheck() == 0)
        {
            plyr_wrk.mode = PMODE_NORMAL;
            ReqEneStop(0, 0);
            MikuPanXbox::save_extension[MikuPanXbox::SaveFields::ArmoredPhase] = 2;
        }
        return;
    }

    switch(ev_wrk.btl_lock)
    {
        case BTL_LOCK_SET0:
        case BTL_LOCK_SET1:
            SetMessageV3((u_char *)GetIngameMSGAddr(IGMSG_MENU_MSG, 28),0x64000);

            if (MesStatusCheck() == 0)
            {
                plyr_wrk.mode = PMODE_NORMAL;
                ReqEneStop(0, 0);
            }
            else
            {
                ev_wrk.btl_lock = BTL_LOCK_SET_MSG;
            }
        break;
        case BTL_LOCK_SET_MSG:
            SetMessageV3((u_char *)GetIngameMSGAddr(IGMSG_MENU_MSG, 28), 0x64000);

            if (CROSS_PRESSED() == 1)
            {
                MessageWaitOff();
            }

            if (MesStatusCheck() == 0)
            {
                plyr_wrk.mode = PMODE_NORMAL;
                ReqEneStop(0,0);
                ev_wrk.btl_lock = BTL_LOCK_SET1;
            }
        break;
        case BTL_LOCK_AFTER:
            find_wrk.mode = 2;
            SetMessageV3((u_char *)GetIngameMSGAddr(IGMSG_MENU_MSG, 0x1d),0x64000);

            if (MesStatusCheck() == 0)
            {
                UnlockAllDoorInNowRoom();
                plyr_wrk.mode = PMODE_NORMAL;
                ReqEneStop(0, 0);
                ev_wrk.btl_lock = BTL_LOCK_NO_REQ;
            }
            else
            {
                ev_wrk.btl_lock = BTL_LOCK_AFTER_MSG;
            }
         break;
        case BTL_LOCK_AFTER_MSG:
            SetMessageV3((u_char *)GetIngameMSGAddr(IGMSG_MENU_MSG, 0x1d),0x64000);

            if (CROSS_PRESSED() == 1)
            {
                MessageWaitOff();
            }

            if (MesStatusCheck() == 0)
            {
                UnlockAllDoorInNowRoom();
                plyr_wrk.mode = PMODE_NORMAL;
                ReqEneStop(0, 0);
                ev_wrk.btl_lock = BTL_LOCK_NO_REQ;
                find_wrk.mode = 0;
            }
        break;
    }
}

int ScenePlay(short int scene_no)
{
    return EventSceneCtrl(scene_no) == 2;
}

void EndingInit()
{
    ingame_wrk.stts |= 0xa0;
    ev_wrk.spev_tmp[0] = 0;
    ingame_wrk.mode = INGAME_MODE_ENDING;
    ending_mode = 1;
    clear_disp = 0;
    clear_disp_mode = 0;
    first_clear_flg = 0;
#ifdef _WIN32
    xbox_fatal_result = ingame_wrk.game == 0 && ingame_wrk.difficult == 2
        && MikuPanXbox::SavedFatalProfile();
    xbox_credits_started = false;
#endif

    if (cam_custom_wrk.func_spe[2] == 0)
    {
        cam_custom_wrk.func_spe[2] = 1;
    }

    if (ingame_wrk.clear_count == 0)
    {
        first_clear_flg = 1;
        clear_disp_mode = 1;
        ingame_wrk.clear_count += 1;
    }

    else if ((cribo.clear_info & 2) != 0)
    {
        if (ingame_wrk.clear_count < 0x6c)
        {
            ingame_wrk.clear_count += 1;
        }

        if (ingame_wrk.difficult != 0)
        {
            if ((cribo.clear_info & 1) == 0)
            {
                clear_disp_mode = 2;
            }

            else if (ingame_wrk.clear_count == 3)
            {
                clear_disp_mode = 3;
            }

            cribo.clear_info = cribo.clear_info | 1;

            if (cam_custom_wrk.func_spe[3] == 0)
            {
                cam_custom_wrk.func_spe[3] = 1;
            }

        }
    }
    SavePointMenuOpenInit(2);

    return;
}

void EndingMain()
{
    switch(ending_mode)
    {
        case ENDING_MODE_MOVIE:
#ifdef _WIN32
            if (xbox_fatal_result)
            {
                const int playback = MoviePlay(MikuPan::Xbox::ThirdEndingScene);
                if (playback < 0)
                    RetryFatalEndingOrReturnToTitle();
                else if (playback == 0)
                {
                    ingame_wrk.stts |= 0x20;
                    ending_mode = ENDING_MODE_STAFF;
                }
                break;
            }
#endif
            if (ingame_wrk.difficult && cribo.clear_info & 2)
            {
                if (MoviePlay(SCENE_NO_5_02_0))
                {
                    break;
                }
            }
            else
            {
                if (MoviePlay(SCENE_NO_5_01_0))
                {
                    break;
                }
            }

            ingame_wrk.stts |= 0x20;
            ending_mode = ENDING_MODE_STAFF;
            break;

        case ENDING_MODE_STAFF:
#ifdef _WIN32
            if (xbox_fatal_result)
            {
                if (!xbox_credits_started)
                    xbox_credits_started = MikuPan::Xbox::BeginThirdEndingCredits();
                if (!xbox_credits_started)
                {
                    RetryFatalEndingOrReturnToTitle();
                    break;
                }
                if (MikuPan::Xbox::StepThirdEndingCredits(
                        CROSS_PRESSED() == 1 || START_PRESSED() == 1))
                    break;
                SavePointMenuOpenInit(2);
                ingame_wrk.stts |= 0x20;
                ending_mode = ENDING_MODE_CLEAR;
                SeBackupInit();
                break;
            }
#endif
            if (MoviePlay(SCENE_NO_9_00_1))
            {
                break;
            }
            ingame_wrk.stts |= 0x20;
            ending_mode = ENDING_MODE_CLEAR;
            SeBackupInit();
            break;

        case ENDING_MODE_CLEAR:
        {
#ifdef _WIN32
            const bool xbox_fatal = xbox_fatal_result;
            const bool xbox_background = xbox_fatal && MikuPan::Xbox::DrawFatalResultBackground();
            const bool xbox_overlay = xbox_background && MikuPan::Xbox::FatalResultOverlayReady();
#else
            constexpr bool xbox_fatal = false;
            constexpr bool xbox_background = false;
            constexpr bool xbox_overlay = false;
#endif
            if (CallStoryClear(xbox_fatal, xbox_background, xbox_overlay) != 0)
            {
                if (ingame_wrk.game == 0)
                {
                    if (ingame_wrk.difficult == 0)
                        MikuPanXbox::RecordNormalClear();
                    else if (ingame_wrk.difficult == 1)
                        MikuPanXbox::RecordNightmareClear();
#ifdef _WIN32
                    else if (ingame_wrk.difficult == 2
                             && MikuPanXbox::SavedFatalProfile())
                        MikuPanXbox::RecordFatalClear(StoryClearBestFatal());
#endif
                }
                ending_mode = ENDING_MODE_SAVE;
            }
            break;
        }

        case ENDING_MODE_SAVE:
#ifdef _WIN32
            if (xbox_fatal_result)
                MikuPan::Xbox::DrawFatalResultBackground();
#endif
            if (SavePointMenuMain(2) != 0)
            {
#ifdef _WIN32
                MikuPan::Xbox::ReleaseThirdEndingCredits();
                MikuPan::Xbox::ReleaseFatalResultTextures();
                xbox_fatal_result = false;
#endif
                EAdpcmFadeOut(60);
                sys_wrk.game_mode = GAME_MODE_OUTGAME;
                outgame_wrk.mode = OUTGAME_MODE_INIT;
            }
            break;
        }
}
