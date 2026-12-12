#ifndef MIKUPAN_HDPACK_H
#define MIKUPAN_HDPACK_H

/// PCSX2-style replacement textures for the offline baker.
///
/// The baker replays the game's GS uploads into a 4 MB VRAM image and decodes
/// every TEX0 once (mikupan_bake.cpp).  That is exactly the state PCSX2 used
/// when it dumped its "replacements" folder, so the same key can be computed
/// here: TEX0Hash = XXH3-64 over the texture's 256-byte GS blocks in swizzled
/// block order, CLUTHash = XXH3-64 over the palette as PCSX2's GSClut reads
/// it, bits = PSM | TW << 6 | TH << 10.
///
/// Probe() records "decoded image hash -> matching DDS path" while the baker
/// decodes; StoreImage() then writes the replacement's pixels into the pack
/// instead of the original ones.  The runtime (mikupan_baked_texture.cpp)
/// needs no changes: it already creates a texture from the pack entry's own
/// width/height/pixels.
///
/// Modes (MIKUPAN_HDPACK): 0 = off, anything else "probe" (default, only
/// report what would be replaced), 1 = replace.  MIKUPAN_HDPACK_DIR gives an
/// absolute replacements folder, MIKUPAN_HDPACK_SERIAL changes the folder
/// name under resources/textures.
///
/// Dependency-free C++17, like mikupan_bake.cpp: no SDL, no logging library.

#include "mikupan/gs/mikupan_gs_memory.h"

#define XXH_INLINE_ALL
#include "xxhash.h"

#define BCDEC_STATIC
#define BCDEC_IMPLEMENTATION
#include "bcdec.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif
#else
#include <unistd.h>
#endif

namespace MikuPanHdPack
{
namespace
{

constexpr int kClutVariants = 10;
constexpr uint32_t kBitsMask = 0x3fffu;  // PSM(6) | TW(4) | TH(4)

enum Mode
{
    kOff,
    kProbe,
    kReplace
};

struct Candidate
{
    uint64_t clut = 0;
    uint32_t bits = 0;
    std::string path;
};

struct Stats
{
    uint64_t probes = 0;
    uint64_t tex_hits = 0;
    uint64_t full_hits = 0;
    uint64_t exact_hits = 0;
    uint64_t unique_hits = 0;
    uint64_t decode_ok = 0;
    uint64_t decode_fail = 0;
    uint64_t replaced = 0;
    uint64_t alpha_pixels = 0;
    uint64_t solid_sources = 0;
    size_t files = 0;
};

struct State
{
    bool ready = false;
    Mode mode = kProbe;
    std::string dir;
    std::string root;
    std::unordered_map<uint64_t, std::vector<Candidate>> by_tex;
    std::unordered_map<uint64_t, std::pair<std::string, bool>> by_image;
    Stats stats;
};

inline State &S()
{
    static State s;
    return s;
}

inline uint32_t ReadU32(const unsigned char *p)
{
    uint32_t v = 0;
    std::memcpy(&v, p, 4);
    return v;
}

inline std::string DirPath()
{
    const char *env = std::getenv("MIKUPAN_HDPACK_DIR");
    if (env != nullptr && *env != '\0')
    {
        return env;
    }

    const char *serial = std::getenv("MIKUPAN_HDPACK_SERIAL");
    const std::string sub = std::string("resources/textures/")
        + ((serial != nullptr && *serial != '\0') ? serial : "SLUS-20388")
        + "/replacements";

    std::error_code ec;
#ifdef _WIN32
    char exe[4096] = {};
    const DWORD n = GetModuleFileNameA(nullptr, exe, (DWORD)sizeof(exe));
    if (n > 0 && n < sizeof(exe))
    {
        std::filesystem::path p = std::filesystem::u8path(exe).parent_path() / sub;
        if (std::filesystem::is_directory(p, ec))
        {
            return p.string();
        }
    }
#else
    char exe[4096] = {};
    const ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n > 0)
    {
        exe[n] = '\0';
        std::filesystem::path p = std::filesystem::u8path(exe).parent_path() / sub;
        if (std::filesystem::is_directory(p, ec))
        {
            return p.string();
        }
    }
#endif
    std::filesystem::path p = std::filesystem::current_path() / sub;
    if (std::filesystem::is_directory(p, ec))
    {
        return p.string();
    }
    return {};
}

inline void Init()
{
    State &s = S();
    if (s.ready)
    {
        return;
    }
    s.ready = true;

    const char *env = std::getenv("MIKUPAN_HDPACK");
    if (env != nullptr && *env != '\0')
    {
        if (env[0] == '0')
        {
            s.mode = kOff;
        }
        else if (env[0] == '1')
        {
            s.mode = kReplace;
        }
        else
        {
            s.mode = kProbe;
        }
    }

    if (s.mode == kOff)
    {
        return;
    }

    s.dir = DirPath();
    if (s.dir.empty())
    {
        return;
    }

    /// The game logs only to stdout, which a Windows GUI launch has no way
    /// to show.  Keep the tally next to the executable as well.
    std::filesystem::path root = std::filesystem::u8path(s.dir);
    for (int i = 0; i < 4; i++)
    {
        root = root.parent_path();
    }
    s.root = root.string();

    std::error_code ec;
    for (const auto &entry :
         std::filesystem::directory_iterator(s.dir, ec))
    {
        if (!entry.is_regular_file(ec) || entry.path().extension() != ".dds")
        {
            continue;
        }
        const std::string name = entry.path().filename().string();
        unsigned long long tex = 0, clut = 0;
        unsigned int bits = 0;
        char tail = 0;
        if (std::sscanf(name.c_str(), "%llx-%llx-%x.dds%c",
                        &tex, &clut, &bits, &tail) != 3)
        {
            continue;
        }
        Candidate c;
        c.clut = (uint64_t)clut;
        c.bits = (uint32_t)bits;
        c.path = entry.path().string();
        s.by_tex[(uint64_t)tex].push_back(std::move(c));
        ++s.stats.files;
    }
}

/* PCSX2 GSTextureCache::HashTextureLevel(): feed 256-byte GS blocks in
 * swizzled block order into an XXH3 stream.  PSMT8/PSMT4 are the only
 * formats this HD pack contains (psm 19/20). */
inline uint64_t TextureHash(const GS::Tex0 &t, const char *mem,
                            size_t mem_size)
{
    int bsx = 0, bsy = 0, kind = 0;
    if (t.psm == 0x13)       // PSMT8
    {
        bsx = 16; bsy = 16; kind = 8;
    }
    else if (t.psm == 0x14)  // PSMT4
    {
        bsx = 32; bsy = 16; kind = 4;
    }
    else
    {
        return 0;
    }

    const int tw = 1 << t.tw;
    const int th = 1 << t.th;
    if (tw < bsx || th < bsy)
    {
        return 0;
    }
    const int bw = ((tw + bsx - 1) / bsx) * bsx;
    const int bh = ((th + bsy - 1) / bsy) * bsy;
    const int buf_width = t.tbw > 0 ? t.tbw : 1;

    XXH3_state_t st;
    XXH3_64bits_reset(&st);
    for (int y = 0; y < bh; y += bsy)
    {
        for (int x = 0; x < bw; x += bsx)
        {
            const int addr = (kind == 8)
                ? GS::GetPixelAddressPSMT8(t.tbp0, buf_width, x, y)
                : GS::GetPixelAddressPSMT4(t.tbp0, buf_width, x, y);
            const int block = addr & ~0xff;
            if (block < 0 || (size_t)block + 256 > mem_size)
            {
                return 0;
            }
            XXH3_64bits_update(&st, mem + block, 256);
        }
    }
    return XXH3_64bits_digest(&st);
}

/* PCSX2 hashes the u32 palette GSClut::Read32() produces.  Its order comes
 * from the GS CLUT swizzle (clutTableT32I8 / clutTableT32I4) and the CSA
 * window for CSM2.  Hash a few plausible orderings and let the filenames
 * decide, exactly as the ReiPan port does. */
inline void ClutHashes(const GS::Tex0 &t, const char *mem, size_t mem_size,
                       uint64_t *out)
{
    for (int i = 0; i < kClutVariants; i++)
    {
        out[i] = 0;
    }

    const int count = (t.psm == 0x13) ? 256 : 16;
    const size_t bytes = (size_t)count * 4u;
    const int cw = t.tbw > 0 ? t.tbw : 1;

    auto read = [&](int x, int y) -> uint32_t
    {
        const int a = GS::GetPixelAddressPSMCT32(t.cbp, cw, x, y);
        if (a < 0 || (size_t)a + 4 > mem_size)
        {
            return 0;
        }
        uint32_t v = 0;
        std::memcpy(&v, mem + a, 4);
        return v;
    };

    uint32_t lut[256] = {};
    const int csa = t.csa;
    const int x0 = (csa & 1) << 3;
    const int y0 = csa & 0x0e;

    const size_t clut_base = (size_t)t.cbp * 256u;
    if (clut_base + bytes <= mem_size)
    {
        out[0] = XXH3_64bits(mem + clut_base, bytes);
    }

    /* Variant 1: linear palette order; for 16 entries the CSM2 8x2 window. */
    for (int i = 0; i < count; i++)
    {
        lut[i] = (count == 256) ? read(i & 0xf, i >> 4)
                                : read(x0 + (i & 7), y0 + (i >> 3));
    }
    out[1] = XXH3_64bits(lut, bytes);

    /* Variant 2: column-major, or CSM1 with a CSA offset in index space. */
    if (count == 16)
    {
        for (int i = 0; i < 16; i++)
        {
            lut[i] = read(x0 + (i >> 1), y0 + (i & 1));
        }
    }
    else
    {
        const int shift = (csa & 15) << 4;
        for (int i = 0; i < 256; i++)
        {
            const int j = (i + shift) & 0xff;
            lut[i] = read(j & 0xf, j >> 4);
        }
    }
    out[2] = XXH3_64bits(lut, bytes);

    const int base = GS::GetPixelAddressPSMCT32(t.cbp, cw, 0, 0);
    if (base >= 0 && (size_t)base + bytes <= mem_size)
    {
        out[3] = XXH3_64bits(mem + base, bytes);
    }

    /* Variants 4..9: PCSX2 GSClut CSM1 storage order. */
    static const int kRowStart[16] =
        {0, 64, 16, 80, 32, 96, 48, 112,
         128, 192, 144, 208, 160, 224, 176, 240};
    static const int kCol[16] =
        {0, 1, 4, 5, 8, 9, 12, 13, 2, 3, 6, 7, 10, 11, 14, 15};

    uint32_t csm[256] = {};
    if (clut_base + 1024u <= mem_size)
    {
        for (int j = 0; j < 16; j++)
        {
            for (int k = 0; k < 16; k++)
            {
                const size_t off =
                    clut_base + 4u * (size_t)(kRowStart[j] + kCol[k]);
                uint32_t v = 0;
                std::memcpy(&v, mem + off, 4);
                csm[16 * j + k] = v;
            }
        }
        out[4] = XXH3_64bits(csm, 1024u);

        const int shift = (csa & 15) << 4;
        if (shift != 0)
        {
            uint32_t shifted[256];
            for (int i = 0; i < 256; i++)
            {
                shifted[i] = csm[(i + shift) & 255];
            }
            out[5] = XXH3_64bits(shifted, 1024u);
        }

        out[6] = XXH3_64bits(mem + clut_base, 1024u);
        out[7] = XXH3_64bits(csm, 64u);
        const int win = (csa & 15) * 16;
        out[8] = XXH3_64bits(csm + win, 64u);

        uint32_t opaque[256];
        for (int i = 0; i < 256; i++)
        {
            opaque[i] = csm[i] | 0xff000000u;
        }
        out[9] = XXH3_64bits(opaque, 1024u);
    }
}

inline std::string FindFile(uint64_t tex, const uint64_t *clut, uint32_t bits)
{
    State &s = S();
    if (tex == 0)
    {
        return {};
    }
    auto it = s.by_tex.find(tex);
    if (it == s.by_tex.end())
    {
        return {};
    }
    ++s.stats.tex_hits;

    const std::vector<Candidate> &list = it->second;
    for (int i = 0; i < kClutVariants; i++)
    {
        if (clut[i] == 0)
        {
            continue;
        }
        for (const Candidate &c : list)
        {
            if (c.clut == clut[i] && (c.bits & kBitsMask) == (bits & kBitsMask))
            {
                ++s.stats.exact_hits;
                ++s.stats.full_hits;
                return c.path;
            }
        }
    }

    /* A tex hash with only one dumped candidate cannot be a wrong CLUT. */
    if (list.size() == 1)
    {
        ++s.stats.unique_hits;
        ++s.stats.full_hits;
        return list[0].path;
    }
    return {};
}

/// `image_hash` is the baker's own HashBytes() of the decoded RGBA8 image,
/// so StoreImage() can look the replacement up without recomputing anything.
inline void Probe(const GS::Tex0 &t, const char *mem, size_t mem_size,
                  uint64_t image_hash, const uint8_t *rgba, int w, int h)
{
    Init();
    State &s = S();
    if (s.mode == kOff || s.by_tex.empty())
    {
        return;
    }
    ++s.stats.probes;

    uint64_t clut[kClutVariants];
    const uint64_t tex = TextureHash(t, mem, mem_size);
    ClutHashes(t, mem, mem_size, clut);
    const uint32_t bits = (uint32_t)(t.psm | (t.tw << 6) | (t.th << 10));
    const std::string file = FindFile(tex, clut, bits);
    if (file.empty() || s.by_image.count(image_hash) != 0)
    {
        return;
    }

    /* The ROM decode already went through ConvertImageAlpha(), so its 0xff
     * means opaque.  A solid source must stay solid in the replacement. */
    uint64_t opaque = 0;
    const uint64_t pixels = (uint64_t)w * (uint64_t)h;
    for (uint64_t i = 0; i < pixels; i++)
    {
        if (rgba[i * 4 + 3] >= 0xfc)
        {
            ++opaque;
        }
    }
    const bool solid = opaque * 200 >= pixels * 199;  // >= 99.5%
    if (solid)
    {
        ++s.stats.solid_sources;
    }
    s.by_image.emplace(image_hash, std::make_pair(file, solid));
}

inline bool Lookup(uint64_t image_hash, std::string *file, bool *solid)
{
    Init();
    State &s = S();
    if (s.mode != kReplace)
    {
        return false;
    }
    auto it = s.by_image.find(image_hash);
    if (it == s.by_image.end())
    {
        return false;
    }
    *file = it->second.first;
    *solid = it->second.second;
    return true;
}

inline bool DecodeDds(const std::string &path, std::vector<uint8_t> *rgba,
                      int *out_w, int *out_h, bool source_solid)
{
    std::ifstream f(std::filesystem::u8path(path), std::ios::binary);
    if (!f)
    {
        return false;
    }
    unsigned char head[128];
    f.read((char *)head, sizeof(head));
    if (f.gcount() != (std::streamsize)sizeof(head)
        || std::memcmp(head, "DDS ", 4) != 0
        || std::memcmp(head + 84, "DXT5", 4) != 0)
    {
        return false;
    }

    const uint32_t height = ReadU32(head + 12);
    const uint32_t width = ReadU32(head + 16);
    if (width == 0 || height == 0 || width > 8192 || height > 8192)
    {
        return false;
    }
    const int bx = (int)((width + 3u) / 4u);
    const int by = (int)((height + 3u) / 4u);
    const size_t compressed = (size_t)bx * (size_t)by * 16u;
    if (compressed > 64ull * 1024ull * 1024ull)
    {
        return false;
    }

    /* Dumps from older PCSX2 builds write a pitch/linear-size field that
     * does not match the BC3 data length, so trust the file size instead. */
    f.seekg(0, std::ios::end);
    const std::streamoff available = f.tellg() - (std::streamoff)sizeof(head);
    if (available < (std::streamoff)compressed)
    {
        return false;
    }
    f.seekg((std::streamoff)sizeof(head), std::ios::beg);

    std::vector<unsigned char> src(compressed);
    f.read((char *)src.data(), (std::streamsize)compressed);
    if ((size_t)f.gcount() != compressed)
    {
        return false;
    }

    const int pw = bx * 4;
    const int ph = by * 4;
    std::vector<unsigned char> padded((size_t)pw * (size_t)ph * 4u);
    for (int y = 0; y < by; y++)
    {
        for (int x = 0; x < bx; x++)
        {
            unsigned char *dst = padded.data()
                + ((size_t)y * 4u * (size_t)pw + (size_t)x * 4u) * 4u;
            bcdec_bc3(src.data()
                          + ((size_t)y * (size_t)bx + (size_t)x) * 16u,
                      dst, pw * 4);
        }
    }

    rgba->assign((size_t)width * (size_t)height * 4u, 0);
    for (uint32_t y = 0; y < height; y++)
    {
        std::memcpy(rgba->data() + (size_t)y * (size_t)width * 4u,
                    padded.data() + (size_t)y * (size_t)pw * 4u,
                    (size_t)width * 4u);
    }

    /* PCSX2 dumps keep alpha in GS terms: 0x80 is opaque.  The baker's own
     * decode runs ConvertImageAlpha(); replacements must do the same, or
     * walls and furniture render 50% transparent. */
    State &s = S();
    for (size_t i = 3; i < rgba->size(); i += 4)
    {
        const unsigned char a = (*rgba)[i];
        const unsigned char fixed = source_solid ? 0xff
            : (a <= 127 ? (unsigned char)(a << 1) : 0xff);
        if (fixed != a)
        {
            (*rgba)[i] = fixed;
            ++s.stats.alpha_pixels;
        }
    }

    *out_w = (int)width;
    *out_h = (int)height;
    ++s.stats.decode_ok;
    return true;
}

inline void NoteDecodeFailure()
{
    ++S().stats.decode_fail;
}

inline void NoteReplaced()
{
    ++S().stats.replaced;
}

inline bool IsReplacing()
{
    Init();
    return S().mode == kReplace;
}

inline std::string Report()
{
    Init();
    const State &s = S();
    if (s.mode == kOff)
    {
        return "hdpack: off (MIKUPAN_HDPACK=0)";
    }
    char buf[1024];
    std::snprintf(buf, sizeof(buf),
                  "hdpack: mode %s, dir %s, indexed %zu dds | "
                  "probes %llu, tex hits %llu, full %llu (exact %llu, "
                  "unique %llu), mapped %zu images | "
                  "decoded %llu, failed %llu, replaced %llu, "
                  "solid-src %llu, alpha-fixed %llu px",
                  s.mode == kReplace ? "replace" : "probe",
                  s.dir.empty() ? "(none)" : s.dir.c_str(),
                  s.stats.files,
                  (unsigned long long)s.stats.probes,
                  (unsigned long long)s.stats.tex_hits,
                  (unsigned long long)s.stats.full_hits,
                  (unsigned long long)s.stats.exact_hits,
                  (unsigned long long)s.stats.unique_hits,
                  s.by_image.size(),
                  (unsigned long long)s.stats.decode_ok,
                  (unsigned long long)s.stats.decode_fail,
                  (unsigned long long)s.stats.replaced,
                  (unsigned long long)s.stats.solid_sources,
                  (unsigned long long)s.stats.alpha_pixels);
    const std::string text(buf);

    const char *report_env = std::getenv("MIKUPAN_HDPACK_REPORT");
    std::filesystem::path out;
    if (report_env != nullptr && *report_env != '\0')
    {
        out = std::filesystem::u8path(report_env);
    }
    else if (!s.root.empty())
    {
        out = std::filesystem::u8path(s.root) / "hdpack-report.txt";
    }
    if (!out.empty())
    {
        std::ofstream f(out, std::ios::trunc);
        if (f)
        {
            f << text << "\n";
        }
    }
    return text;
}

}// namespace
}// namespace MikuPanHdPack

#endif// MIKUPAN_HDPACK_H
