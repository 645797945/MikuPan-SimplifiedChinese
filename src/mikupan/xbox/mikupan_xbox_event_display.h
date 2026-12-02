#pragma once

// Verified Japanese-Xbox event-display deltas applied to the PS2 action record
// at EventMain time.  The table is data only: no full disc record is copied and
// no guest event byte is written.  `expected` is the small original signature at
// the edit point (the next opcode pair for an insertion).  The integration must
// fall back to the guest record on any mismatch.
//
// 31 edits: 8 ZGST_DISP authoring differences (4 replace MONO_DISP, 4 insert)
// plus 23 MOVIE_PLAY background-control bits.  The current PC MOVIE_PLAY handler
// consumes byte 6 only when mode != 0: 12 of the 23 authored bits are consumed,
// 11 are authored-but-inert under the current handler.  The largest record is
// chapter 2 event 101 at exactly 64 bytes and has no insertion; bound checks
// must use `ps2_record_size + inserted_bytes`, not `ps2_size + 6`.

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace MikuPanXbox::EventDisplay
{

enum class Domain : std::uint8_t
{
    ZgstDisp,
    MovieBackground,
};

enum class Kind : std::uint8_t
{
    Replace,
    Insert,
};

struct Bytes
{
    std::uint8_t size;
    std::uint8_t data[2];
};

constexpr Bytes B(std::uint8_t a, std::uint8_t b) noexcept
{
    return {2, {a, b}};
}

constexpr Bytes B(std::uint8_t a) noexcept
{
    return {1, {a, 0}};
}

inline constexpr std::uint8_t kNoMovie = 0xFF;
inline constexpr std::uint8_t kMoviePlayOpcode = 11;
inline constexpr std::uint8_t kMonoDispOpcode = 140;
inline constexpr std::uint8_t kZgstDispOpcode = 141;
inline constexpr std::uint8_t kMovieBackgroundOffset = 6;
inline constexpr std::size_t kMaxPatchedRecordSize = 64;

struct EventEdit
{
    std::uint8_t chapter;
    std::uint8_t event_no;
    std::uint8_t offset;
    std::uint8_t ps2_record_size;
    Bytes expected;
    Bytes replacement;
    Kind kind;
    Domain domain;
    std::uint8_t movie_scene;
    std::uint8_t movie_mode;
};

inline constexpr EventEdit kEdits[] = {
    {0, 35, 6, 14, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 1, 1},
    {1, 147, 24, 38, B(0x20, 0x94), B(0x8d, 0x01), Kind::Insert, Domain::ZgstDisp, kNoMovie, kNoMovie},
    {1, 148, 6, 10, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 34, 1},
    {1, 150, 10, 12, B(0xfa, 0xff), B(0x8d, 0x00), Kind::Insert, Domain::ZgstDisp, kNoMovie, kNoMovie},
    {2, 47, 6, 10, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 50, 0},
    {2, 84, 6, 38, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 49, 0},
    {2, 96, 12, 32, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 40, 0},
    {2, 100, 6, 10, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 41, 1},
    {2, 101, 6, 64, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 46, 0},
    {2, 110, 6, 30, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 51, 0},
    {2, 114, 6, 26, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 54, 0},
    {2, 116, 6, 10, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 55, 1},
    {2, 117, 8, 20, B(0x8c, 0x00), B(0x8d, 0x00), Kind::Replace, Domain::ZgstDisp, kNoMovie, kNoMovie},
    {2, 117, 16, 20, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 57, 0},
    {2, 164, 6, 10, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 61, 1},
    {2, 183, 6, 10, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 62, 0},
    {2, 204, 6, 10, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 36, 0},
    {2, 205, 6, 20, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 42, 1},
    {2, 206, 6, 14, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 43, 0},
    {2, 207, 6, 10, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 52, 1},
    {2, 208, 6, 40, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 56, 0},
    {2, 208, 8, 40, B(0x8c, 0x01), B(0x8d, 0x01), Kind::Replace, Domain::ZgstDisp, kNoMovie, kNoMovie},
    {2, 213, 6, 10, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 58, 1},
    {2, 215, 6, 10, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 53, 1},
    {3, 96, 6, 10, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 71, 1},
    {3, 97, 6, 10, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 70, 1},
    {3, 114, 6, 10, B(0x00), B(0x01), Kind::Replace, Domain::MovieBackground, 75, 1},
    {4, 70, 12, 62, B(0x8c, 0x01), B(0x8d, 0x01), Kind::Replace, Domain::ZgstDisp, kNoMovie, kNoMovie},
    {4, 72, 2, 8, B(0x8c, 0x00), B(0x8d, 0x00), Kind::Replace, Domain::ZgstDisp, kNoMovie, kNoMovie},
    {4, 95, 24, 26, B(0xff, 0xff), B(0x8d, 0x01), Kind::Insert, Domain::ZgstDisp, kNoMovie, kNoMovie},
    {4, 110, 4, 6, B(0xfa, 0xff), B(0x8d, 0x00), Kind::Insert, Domain::ZgstDisp, kNoMovie, kNoMovie},
};

inline constexpr std::size_t kEditCount = sizeof(kEdits) / sizeof(kEdits[0]);

constexpr bool IsMovie(const EventEdit& edit) noexcept
{
    return edit.domain == Domain::MovieBackground;
}

constexpr bool ConsumedByMovieHandler(const EventEdit& edit) noexcept
{
    return IsMovie(edit) && edit.movie_mode != 0;
}

constexpr std::uint8_t InsertedBytes(const EventEdit& edit) noexcept
{
    return edit.kind == Kind::Insert ? edit.replacement.size : 0;
}

constexpr std::size_t PatchedSize(const EventEdit& edit) noexcept
{
    return static_cast<std::size_t>(edit.ps2_record_size) + InsertedBytes(edit);
}

constexpr bool IsValidEdit(const EventEdit& edit) noexcept
{
    if (edit.chapter > 4)
        return false;
    if (edit.ps2_record_size == 0 || edit.ps2_record_size > kMaxPatchedRecordSize)
        return false;
    if (edit.offset > edit.ps2_record_size)
        return false;
    if (edit.expected.size < 1 || edit.expected.size > 2)
        return false;
    if (edit.replacement.size < 1 || edit.replacement.size > 2)
        return false;

    if (edit.kind == Kind::Replace)
    {
        if (edit.expected.size != edit.replacement.size)
            return false;
        if (static_cast<std::size_t>(edit.offset) + edit.expected.size
            > edit.ps2_record_size)
            return false;
    }
    else
    {
        if (edit.replacement.size != 2 || edit.expected.size != 2)
            return false;
        if (static_cast<std::size_t>(edit.offset) + edit.expected.size
            > edit.ps2_record_size)
            return false;
    }

    if (PatchedSize(edit) > kMaxPatchedRecordSize)
        return false;

    if (edit.domain == Domain::ZgstDisp)
    {
        if (edit.movie_scene != kNoMovie || edit.movie_mode != kNoMovie)
            return false;
        if (edit.replacement.data[0] != kZgstDispOpcode)
            return false;
        if (edit.kind == Kind::Replace)
        {
            if (edit.expected.size != 2 || edit.replacement.size != 2)
                return false;
            if (edit.expected.data[0] != kMonoDispOpcode)
                return false;
            if (edit.expected.data[1] != edit.replacement.data[1])
                return false;
        }
        return true;
    }

    if (edit.kind != Kind::Replace)
        return false;
    if (edit.expected.size != 1 || edit.replacement.size != 1)
        return false;
    if (edit.expected.data[0] != 0 || edit.replacement.data[0] != 1)
        return false;
    if (edit.offset < kMovieBackgroundOffset)
        return false;
    if (edit.movie_scene == kNoMovie || edit.movie_mode > 1)
        return false;
    return true;
}

constexpr bool AllEditsValid() noexcept
{
    for (std::size_t i = 0; i < kEditCount; ++i)
        if (!IsValidEdit(kEdits[i]))
            return false;
    return true;
}

constexpr bool SortedAndUnique() noexcept
{
    for (std::size_t i = 1; i < kEditCount; ++i)
    {
        const EventEdit& previous = kEdits[i - 1];
        const EventEdit& current = kEdits[i];
        if (current.chapter < previous.chapter)
            return false;
        if (current.chapter == previous.chapter
            && current.event_no < previous.event_no)
            return false;
        if (current.chapter == previous.chapter
            && current.event_no == previous.event_no)
        {
            if (current.ps2_record_size != previous.ps2_record_size)
                return false;
            if (current.offset <= previous.offset)
                return false;
        }
    }
    return true;
}

constexpr std::size_t CountDomain(Domain domain) noexcept
{
    std::size_t count = 0;
    for (std::size_t i = 0; i < kEditCount; ++i)
        if (kEdits[i].domain == domain)
            ++count;
    return count;
}

constexpr std::size_t CountKind(Kind kind) noexcept
{
    std::size_t count = 0;
    for (std::size_t i = 0; i < kEditCount; ++i)
        if (kEdits[i].kind == kind)
            ++count;
    return count;
}

constexpr std::size_t CountConsumedMovieBits() noexcept
{
    std::size_t count = 0;
    for (std::size_t i = 0; i < kEditCount; ++i)
        if (ConsumedByMovieHandler(kEdits[i]))
            ++count;
    return count;
}

constexpr std::size_t MaxTableRecordSize() noexcept
{
    std::size_t size = 0;
    for (std::size_t i = 0; i < kEditCount; ++i)
        if (kEdits[i].ps2_record_size > size)
            size = kEdits[i].ps2_record_size;
    return size;
}

inline constexpr std::size_t kZgstEditCount = CountDomain(Domain::ZgstDisp);
inline constexpr std::size_t kMovieBackgroundEditCount =
    CountDomain(Domain::MovieBackground);
inline constexpr std::size_t kInsertCount = CountKind(Kind::Insert);
inline constexpr std::size_t kReplaceCount = CountKind(Kind::Replace);
inline constexpr std::size_t kMovieConsumedCount = CountConsumedMovieBits();
inline constexpr std::size_t kMovieInertCount =
    kMovieBackgroundEditCount - kMovieConsumedCount;
inline constexpr std::size_t kMaxTableRecordSize = MaxTableRecordSize();

static_assert(kEditCount == 31);
static_assert(kZgstEditCount == 8);
static_assert(kMovieBackgroundEditCount == 23);
static_assert(kMovieConsumedCount == 12);
static_assert(kMovieInertCount == 11);
static_assert(kInsertCount == 4);
static_assert(kReplaceCount == 27);
static_assert(kMaxTableRecordSize == 64);
static_assert(AllEditsValid());
static_assert(SortedAndUnique());

constexpr std::size_t FindFirstIndex(std::uint8_t chapter,
                                     std::uint8_t event_no) noexcept
{
    for (std::size_t i = 0; i < kEditCount; ++i)
        if (kEdits[i].chapter == chapter && kEdits[i].event_no == event_no)
            return i;
    return kEditCount;
}

constexpr const EventEdit* FindFirst(std::uint8_t chapter,
                                     std::uint8_t event_no) noexcept
{
    const std::size_t index = FindFirstIndex(chapter, event_no);
    return index == kEditCount ? nullptr : &kEdits[index];
}

constexpr std::uint8_t RecordSizeForEvent(std::uint8_t chapter,
                                          std::uint8_t event_no) noexcept
{
    const std::size_t index = FindFirstIndex(chapter, event_no);
    return index == kEditCount ? 0 : kEdits[index].ps2_record_size;
}

constexpr std::size_t InsertedBytesForEvent(std::uint8_t chapter,
                                            std::uint8_t event_no) noexcept
{
    std::size_t inserted = 0;
    for (std::size_t i = 0; i < kEditCount; ++i)
        if (kEdits[i].chapter == chapter && kEdits[i].event_no == event_no)
            inserted += InsertedBytes(kEdits[i]);
    return inserted;
}

constexpr std::size_t PatchedSizeForEvent(std::uint8_t chapter,
                                          std::uint8_t event_no) noexcept
{
    const std::uint8_t size = RecordSizeForEvent(chapter, event_no);
    return size == 0 ? 0 : static_cast<std::size_t>(size)
        + InsertedBytesForEvent(chapter, event_no);
}

// The caller owns both buffers.  `source_size` must be the exact authored
// record size from the table.  Signatures and MOVIE_PLAY context are checked
// before any output is written; `output_size` is set only on success.
inline bool PatchEventRecord(std::uint8_t chapter, std::uint8_t event_no,
                             const std::uint8_t* source,
                             std::size_t source_size, std::uint8_t* output,
                             std::size_t output_capacity,
                             std::size_t* output_size) noexcept
{
    if (source == nullptr || output == nullptr || output_size == nullptr)
        return false;

    const std::size_t first = FindFirstIndex(chapter, event_no);
    if (first == kEditCount)
        return false;

    const std::uint8_t record_size = kEdits[first].ps2_record_size;
    if (source_size != record_size)
        return false;

    std::size_t patched_size = source_size;
    std::size_t last = first;
    for (; last < kEditCount; ++last)
    {
        const EventEdit& edit = kEdits[last];
        if (edit.chapter != chapter || edit.event_no != event_no)
            break;

        if (edit.ps2_record_size != record_size || !IsValidEdit(edit))
            return false;
        if (edit.offset > source_size)
            return false;
        if (static_cast<std::size_t>(edit.offset) + edit.expected.size
            > source_size)
            return false;
        if (std::memcmp(source + edit.offset, edit.expected.data,
                        edit.expected.size) != 0)
            return false;

        if (IsMovie(edit))
        {
            const std::size_t movie_offset =
                static_cast<std::size_t>(edit.offset) - kMovieBackgroundOffset;
            if (movie_offset + 8 > source_size)
                return false;
            if (source[movie_offset] != kMoviePlayOpcode)
                return false;
            if (source[movie_offset + 2] != edit.movie_scene)
                return false;
            if (source[movie_offset + 4] != edit.movie_mode)
                return false;
        }

        patched_size += InsertedBytes(edit);
    }

    if (last == first)
        return false;
    if (patched_size > output_capacity || patched_size > kMaxPatchedRecordSize)
        return false;

    std::size_t source_cursor = 0;
    std::size_t output_cursor = 0;
    for (std::size_t i = first; i < last; ++i)
    {
        const EventEdit& edit = kEdits[i];
        if (edit.offset < source_cursor)
            return false;

        const std::size_t chunk =
            static_cast<std::size_t>(edit.offset) - source_cursor;
        std::memcpy(output + output_cursor, source + source_cursor, chunk);
        output_cursor += chunk;
        source_cursor = edit.offset;

        std::memcpy(output + output_cursor, edit.replacement.data,
                    edit.replacement.size);
        output_cursor += edit.replacement.size;

        if (edit.kind == Kind::Replace)
            source_cursor += edit.expected.size;
    }

    const std::size_t tail = source_size - source_cursor;
    if (output_cursor + tail != patched_size)
        return false;
    std::memcpy(output + output_cursor, source + source_cursor, tail);

    *output_size = patched_size;
    return true;
}

} // namespace MikuPanXbox::EventDisplay
