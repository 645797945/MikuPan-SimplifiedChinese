#include "common.h"
#include "typedefs.h"
#include "enums.h"
#include "ig_file.h"
#include "graphics/graph2d/effect_sub.h"
#include "graphics/graph2d/message.h"
#include "mikupan/xbox/mikupan_xbox_documents.h"
#ifdef _WIN32
#include "mikupan/xbox/mikupan_xbox_component_import.h"
#endif
#include "graphics/graph2d/tim2.h"
#include "ingame/info/inf_disp.h"
#include "ingame/map/item_ctl.h"
#include "ingame/menu/ig_file.h"
#include "ingame/menu/ig_glst.h"
#include "ingame/menu/ig_menu.h"
#include "ingame/menu/item.h"
#include "main/glob.h"
#include "mikupan/io/mikupan_controller.h"
#include "mikupan/io/mikupan_file.h"
#include "mikupan/mikupan_memory.h"
#include "mikupan/rendering/mikupan_font_textures.h"
#include "mikupan/rendering/mikupan_gpu.h"
#include "os/eeiop/cdvd/eecdvd.h"
#include "os/eeiop/eese.h"
#include "os/pad.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <SDL3/SDL.h>
#include <span>
#include <string.h>

namespace
{
struct DocumentText
{
    int slot;
    int pages;
    const char* title;
    const char* description;
    const char* body;
};

constexpr DocumentText xbox_documents_zh_hans[] = {
#include "mikupan/xbox/mikupan_xbox_documents_zh_hans.inc"
};

const DocumentText* XboxDocumentText(int slot)
{
    for (const auto& document : xbox_documents_zh_hans)
    {
        if (document.slot == slot)
            return &document;
    }
    return nullptr;
}

#ifdef _WIN32
std::span<const unsigned char> JapaneseXboxDocumentBank()
{
    static const auto bank = []() -> std::vector<std::uint8_t> {
        const char* base = SDL_GetBasePath();
        if (!base)
            return {};

        constexpr std::array<MikuPan::Xbox::ComponentSourceFile, 1> files{{
            {"Media/msg/ig_msg_j.obj", 103400,
             "227e66219ba2b0f1e84ed21e5674990738b19af0c27de9fa01678c8826d6b27a"},
        }};
        const std::filesystem::path binary =
            std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(base))) / "binary";
        const auto cache = binary / ".mikupan-xbox" / "document-source-v1";
        const auto imported = MikuPan::Xbox::PrepareVerifiedComponentFiles(
            binary, cache, files, 1851392,
            "54cff7979d5b77a86c68ba09f9efd90335b465e38d39865a2a3a941b2c405def");
        if (imported != MikuPan::Xbox::ComponentImportResult::Cached &&
            imported != MikuPan::Xbox::ComponentImportResult::Imported)
            return {};

        auto source = MikuPan::Xbox::ReadVerifiedComponentSource(
            binary, cache, files, files[0].relative_path);
        return source ? std::move(*source) : std::vector<std::uint8_t>{};
    }();
    return bank;
}

const unsigned char* JapaneseXboxDocumentMessage(int category, int slot)
{
    const auto bank = JapaneseXboxDocumentBank();
    if (bank.empty())
        return nullptr;

    const auto offset = [bank](std::size_t address) {
        return std::uint32_t(bank[address]) | (std::uint32_t(bank[address + 1]) << 8) |
               (std::uint32_t(bank[address + 2]) << 16) | (std::uint32_t(bank[address + 3]) << 24);
    };
    const std::size_t table = offset(category * 4);
    const std::size_t entry = table + slot * 4;
    if (entry > bank.size() - 4)
        return nullptr;

    const std::size_t message = offset(entry);
    if (message <= entry || message >= bank.size())
        return nullptr;
    return bank.data() + message;
}
#endif
} // namespace

bool MikuPan::Xbox::XboxDocumentTextAvailable()
{
    if (MikuPanFonts::UsesChineseGlyphGrid())
        return true;
#ifdef _WIN32
    return !JapaneseXboxDocumentBank().empty();
#else
    return false;
#endif
}

const unsigned char* MikuPan::Xbox::XboxDocumentMessage(int category, int slot)
{
    if ((category != 10 && category != 14 && category != 18) || !FatalDocumentsActive())
        return nullptr;
    const auto* document = XboxDocumentText(slot);
    if (!document)
        return nullptr;

    if (MikuPanFonts::UsesChineseGlyphGrid())
    {
        const char* text = category == 10 ? document->title
            : category == 14 ? document->description : document->body;
        return reinterpret_cast<const unsigned char*>(text);
    }
#ifdef _WIN32
    return JapaneseXboxDocumentMessage(category, slot);
#else
    return nullptr;
#endif
}

int MikuPan::Xbox::XboxDocumentPageCount(int category, int slot)
{
    if (category != 18 || !FatalDocumentsActive())
        return 0;
    const auto* document = XboxDocumentText(slot);
    return document && XboxDocumentTextAvailable() ? document->pages : 0;
}

static void FileCntInit();
static void FileCntRenew();
static void FileModeInOut();
static void FileModeInOut2();
static void DspFileOut(short int pos_x, short int pos_y, short int alpha);
static void DspKindTab(short int pos_x, short int pos_y, short int alpha);
static void DspFile2D(short int pos_x, short int pos_y, short int alpha);
static void DspFile2D2(short int pos_x, short int pos_y, short int alpha);
static void DspFileLst(short int pos_x, short int pos_y, short int alpha);
static void PutBarScale(short int pos_x, short int pos_y, u_short now_lng, u_char alp, u_short chr_top);
static void SideTri(u_char hav_now, u_char dsp_max, u_short chr_top, short int alpha);
static void DspMsgWndw(short int pos_x, short int pos_y, short int alpha);
static void DspFileDtl(short int pos_x, short int pos_y, short int alpha);
static void DspFileBook(short int pos_x, short int pos_y, short int alpha);
static void DspFilePhot(short int pos_x, short int pos_y, short int alpha);
static void PhotDispCtrl(u_char alp);
static char AllVramTensoOK(char pht_num, DSP_BOX *dsp_box);
static short int TargetPhot(short int csr, short int no);
static u_char DspPhot2D(u_long tex, u_char rt, short int px, short int py, short int sx, short int sy, u_char alp);
static void DspBack2D(short int pht_no, u_char rt, short int px, short int py, short int sx, short int sy, u_char alp);
static void DspFileCmmn(short int pos_x, short int pos_y, short int alpha);
static char TateizFreeSpace();


#ifdef BUILD_EU_VERSION
#define LOAD_ADDRESS 0x1d51db0
#define SPRT_ADDRESS 0x1d83000
#define SPRT_ADDRESS_2 0x1e04000
#else
#define LOAD_ADDRESS 0x1d573b0
#define SPRT_ADDRESS 0x1d88100
#define SPRT_ADDRESS_2 0x1e05b00
#endif

u_char file_kind[] = { 0,  2,  1, 0xff };
#include "data/name_plate.h" // static RELATION_NAME_PLATE name_plate[];
#include "data/spr_dat_tmp.h" // SPRT_DAT spr_dat_tmp[];
#include "data/exp_table.h" // static char exp_table[][8][2];
#include "data/hum_table.h" // static char hum_table[][8][2];
#include "data/rel_com.h" // RELATION_COM rel_com[];

#ifdef BUILD_EU_VERSION
#include "data/rel_com_pos_adj.h" // int rel_com_pos_adj[][5][2];
#endif

#include "data/name_rbl.h" // static char name_rbl[][2];
#include "data/rel_prt.h" // RELATION_PRT rel_prt[];
#include "data/rel_dat.h" // RELATION_DAT rel_dat[];
#include "data/rel_yaj.h" // RELATION_YAJI rel_yaj[];
#include "data/caption_list.h" // CAPTION_LIST caption_list[];
#include "data/caption_data.h" // CAPTION_DATA caption_data[];

#ifndef BUILD_EU_VERSION
#include "japanese_relationship_layout.inc"
#endif

static std::span<RELATION_COM> RelationshipComments()
{
#ifndef BUILD_EU_VERSION
    if (MikuPan_IsJapaneseGameData())
        return japanese_comments;
#endif
    return rel_com;
}

static std::span<RELATION_YAJI> RelationshipArrows()
{
#ifndef BUILD_EU_VERSION
    if (MikuPan_IsJapaneseGameData())
        return japanese_arrows;
#endif
    return rel_yaj;
}

static void DispRelationshipLabel(DISP_SPRT& sprite)
{
#ifndef BUILD_EU_VERSION
    if (MikuPan_IsJapaneseGameData() && MikuPanFonts::UsesChineseGlyphGrid())
    {
        // Each section keeps the original sprite UVs within the Chinese sheet.
        struct AtlasRegion { u_long tex0; int u, v; };
        static constexpr AtlasRegion regions[] = {
            {0x2004d405dd40a680, 384, 256}, // controls
            {0x2004e426214126a1, 0,   256}, // relationship lines
            {0x2004e845dd40a722, 256, 256}, // group names
            {0x200530c62541a886, 0,     0}, // character statuses
            {0x20053925a14129a9, 256, 384}, // chart title
        };
        const auto* region = std::find_if(std::begin(regions), std::end(regions),
            [&](const AtlasRegion& candidate) { return candidate.tex0 == sprite.tex0; });
        if (region != std::end(regions))
        {
            constexpr int texture_size = 1024;
            // The renderer releases its registered textures at shutdown.
            static const auto atlas = [] {
                MikuPan_TextureInfo texture{};
                char path[4096];
                if (MikuPan_ResolveBasePath("resources/text/relationship-chart-zh-Hans.png",
                                            path, sizeof(path)))
                {
                    SDL_Surface* surface = SDL_LoadPNG(path);
                    if (surface && surface->w == texture_size && surface->h == texture_size)
                        texture.id = MikuPan_GPUCreateTextureFromSurface(surface);
                    SDL_DestroySurface(surface);
                }
                if (!texture.id)
                    SDL_Log("MikuPan: could not load Simplified Chinese relationship chart labels");
                return texture;
            }();
            if (atlas.id)
            {
                auto translated = sprite;
                translated.u += region->u;
                translated.v += region->v;
                translated.tex0 = SCE_GS_SET_TEX0_1(0, 8, SCE_GS_PSMCT32, 9, 9, 1,
                    SCE_GS_MODULATE, 0, SCE_GS_PSMCT32, 0, 0, 0);
                translated.tex1 = SCE_GS_SET_TEX1_1(1, 0, SCE_GS_LINEAR, SCE_GS_LINEAR_MIPMAP_LINEAR, 0, 0, 0);
                DispSprDTextureInfo(&translated, &atlas);
                return;
            }
        }
    }
#endif
    DispSprD(&sprite);
}

RELATION_CSR rel_csr = {0};
static FILE_REL file_rel;
static FLSH_CORE flsh[4];
static MEM_BOX mem_box[3];
static MENU_FILE menu_file;
static MenuScrollbarDrag file_scroll_drag;
static PHOT_FILE phot_file[4];
static short int menu_dsp_file[50];

void NewgameMenuFileInit()
{
    menu_file = {};

    memset(&phot_file, 0, sizeof(phot_file));
}

void LoadgameMenuFileInit()
{
    menu_file = {};

    memset(&phot_file, 0, sizeof(phot_file));
}

void StartFileModeInit()
{
    int i;

    ig_menu_wrk.csr[1] = ig_menu_wrk.csr[2] = 0;

    menu_file.load_id = -1;
    menu_file.tex_now = 0;
    menu_file.tex_bak = 0;
    menu_file.alp_now = 0;
    menu_file.alp_bak = 0;
    menu_file.f_mode = 0;
    menu_file.can_dsp = 0xff;
    menu_file.lst_top = 0;
    file_scroll_drag = {};
    menu_file.mod = 0;
    menu_file.open_page = 1;
    menu_file.poss_chk = 0;

    for (i = 0; i < 4; i++)
    {
        GetDispMenuFile(file_kind[i]);

        menu_file.poss_chk = menu_file.poss_chk + ig_menu_wrk.file_num;
    }

    menu_file.pht_alp = 0;

    memset(mem_box, -1, sizeof(mem_box));

    yw2d.pad_lock = 1;

    menu_file.pad_lock = 0;
}

static void FileMenuMouseInput()
{
    MikuPan_LegacyMouseState mouse;
    if (yw2d.pad_lock || menu_file.pad_lock || !MikuPan_LegacyMouseGetState(&mouse))
        return;

    if (mouse.right_pressed)
    {
        MikuPan_QueueLegacyControllerButton(MIKUPAN_CONTROLLER_TRIANGLE);
        return;
    }
    if (menu_file.poss_chk == 0 || menu_file.mod > 1)
        return;

    const int x = yw2d.io_x[4];
    const int y = yw2d.io_y[4];
    auto& kind = ig_menu_wrk.csr[1];
    auto& selected = ig_menu_wrk.csr[2];
    for (int i = 0; menu_file.mod == 0 && i < 4; ++i)
    {
        if (!MikuPan_LegacyMouseHit(x + 32, y + 180 + i * 38, 122, 30))
            continue;
        if (kind != i && (mouse.moved || mouse.left_pressed))
        {
            kind = i;
            selected = menu_file.lst_top = 0;
            GetDispMenuFile(file_kind[kind]);
            SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 1);
        }
        if (mouse.left_pressed)
            MikuPan_QueueLegacyControllerButton(MIKUPAN_CONTROLLER_CROSS);
        return;
    }

    const int count = ig_menu_wrk.file_num;
    if (count == 0 || file_kind[kind] == 0xff)
        return;
    const int last_top = std::max(0, count - 8);
    const bool scroll_bar = MenuScrollbarMouse(file_scroll_drag, mouse, menu_file.lst_top,
        count, 8, 281, FIL_SCRBAR_PICK_U, FIL_SCR_TRIANGLE_U, FIL_SCR_TRIANGLE_D, 0, 0, 0, 0);
    if (scroll_bar || (mouse.wheel_y && MikuPan_LegacyMouseHit(x + 257, y + 42, 357, 272)))
    {
        if (!scroll_bar)
            menu_file.lst_top = std::clamp<int>(menu_file.lst_top - mouse.wheel_y, 0, last_top);
        selected = std::clamp<int>(selected, menu_file.lst_top,
                                        std::min<int>(count - 1, menu_file.lst_top + 7));
        return;
    }
    for (int row = 0; row < 8 && row + menu_file.lst_top < count; ++row)
    {
        if (!MikuPan_LegacyMouseHit(x + 257, y + 42 + row * 34, 334, 34))
            continue;
        if (selected != row + menu_file.lst_top && (mouse.moved || mouse.left_pressed))
        {
            selected = row + menu_file.lst_top;
            SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 1);
        }
        if (mouse.left_pressed)
        {
            if (menu_file.mod == 0)
                menu_file.mod = 1;
            MikuPan_QueueLegacyControllerButton(MIKUPAN_CONTROLLER_CROSS);
        }
        return;
    }
}

void IngameMenuFile()
{
    FileMenuMouseInput();
    IngameMenuFileDisp();

    if (menu_file.poss_chk == 0)
    {
        if (yw2d.pad_lock == 0 && TRIANGLE_PRESSED() == 1)
        {
            yw2d.out_mode_cnt = 11;

            SeStartFix(SE_CANCEL, 0, 0x1000, 0x1000, 1);
        }

        return;
    }

    switch (menu_file.mod)
    {
    case 0:
        if (yw2d.pad_lock != 0 || menu_file.pad_lock != 0)
        {
            break;
        }

        if (TRIANGLE_PRESSED() == 1)
        {
            yw2d.out_mode_cnt = 11;

            SeStartFix(SE_CANCEL, 0, 0x1000, 0x1000, 1);
        }
        else if (SQUARE_PRESSED() == 1 || CROSS_PRESSED() == 1)
        {
            if (ig_menu_wrk.csr[1] < 3)
            {
                if (ig_menu_wrk.file_num != 0)
                {
                    menu_file.mod = 1;

                    SeStartFix(SE_CLIC, 0, 0x1000, 0x1000, 1);
                }
                else
                {
                    menu_file.mod = 2;

                    SeStartFix(SE_CLIC_NO, 0, 0x1000, 0x1000, 1);
                }
            }
            else
            {
                ig_menu_wrk.mode = 11;

                file_rel.load_id = -1;
                file_rel.step = 0;

                SeStartFix(SE_CLIC, 0, 0x1000, 0x1000, 1);
            }
        }
        else if (
            DPAD_UP_PRESSED() == 1 ||
            (DPAD_UP_PRESSED() > 25 && (DPAD_UP_PRESSED() % 5) == 1) ||
            Ana2PadDirCnt(0) == 1 ||
            (Ana2PadDirCnt(0) > 25 && (Ana2PadDirCnt(0) % 5) == 1)
        )
        {
            if (menu_file.poss_chk != 0)
            {
                if (ig_menu_wrk.csr[1] != 0)
                {
                    ig_menu_wrk.csr[1]--;
                }
                else
                {
                    ig_menu_wrk.csr[1] = 3;
                }

                ig_menu_wrk.csr[2] = 0;

                menu_file.lst_top = 0;

                SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 1);
            }
        }
        else if (
            DPAD_DOWN_PRESSED() == 1 ||
            (DPAD_DOWN_PRESSED() > 25 && (DPAD_DOWN_PRESSED() % 5) == 1) ||
            Ana2PadDirCnt(2) == 1 ||
            (Ana2PadDirCnt(2) > 25 && (Ana2PadDirCnt(2) % 5) == 1)
        )
        {
            if (menu_file.poss_chk != 0)
            {
                if (ig_menu_wrk.csr[1] <= 2)
                {
                    ig_menu_wrk.csr[1]++;
                }
                else
                {
                    ig_menu_wrk.csr[1] = 0;
                }

                ig_menu_wrk.csr[2] = 0;

                menu_file.lst_top = 0;

                SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 1);
            }
        }
    break;
    case 1:
        if (yw2d.pad_lock != 0 || menu_file.pad_lock != 0)
        {
            break;
        }

        if (TRIANGLE_PRESSED() == 1)
        {
            menu_file.mod = 0;

            SeStartFix(SE_CANCEL, 0, 0x1000, 0x1000, 1);
        }
        else if (SQUARE_PRESSED() == 1 || CROSS_PRESSED() == 1)
        {
            ig_menu_wrk.mode = IGMENU_MODE_FILE_DATA;

            menu_file.mod = 3;

            switch (ig_menu_wrk.csr[1])
            {
            case 0:
                menu_file.dtl = 0;
            break;
            case 1:
                menu_file.dtl = 2;
            break;
            case 2:
                menu_file.dtl = 3;
                menu_file.pht_alp = 0;
            break;
            case 3:
                menu_file.dtl = 0xff;
            break;
            }

            menu_file.open_page = 1;
            menu_file.csr_bak = 0xff;

            SeStartFix(SE_CLIC, 0, 0x1000, 0x1000, 1);
        }
        else if (
            DPAD_UP_PRESSED() == 1 ||
            (DPAD_UP_PRESSED() > 25 && (DPAD_UP_PRESSED() % 5) == 1) ||
            Ana2PadDirCnt(0) == 1 ||
            (Ana2PadDirCnt(0) > 25 && (Ana2PadDirCnt(0) % 5) == 1)
        )
        {
            if (ig_menu_wrk.csr[2] != 0)
            {
                if (ig_menu_wrk.csr[2] == menu_file.lst_top)
                {
                    menu_file.lst_top--;
                }

                ig_menu_wrk.csr[2]--;
            }
            else
            {
                ig_menu_wrk.csr[2] = ig_menu_wrk.file_num - 1;

                if (ig_menu_wrk.file_num >= 8)
                {
                    menu_file.lst_top = ig_menu_wrk.file_num - 8;
                }
                else
                {
                    menu_file.lst_top = 0;
                }
            }

            SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 1);
        }
        else if (
            DPAD_DOWN_PRESSED() == 1 ||
            (DPAD_DOWN_PRESSED() > 25 && (DPAD_DOWN_PRESSED() % 5) == 1) ||
            Ana2PadDirCnt(2) == 1 ||
            (Ana2PadDirCnt(2) > 25 && (Ana2PadDirCnt(2) % 5) == 1)
        )
        {
            if (ig_menu_wrk.csr[2] < ig_menu_wrk.file_num - 1)
            {
                if (ig_menu_wrk.csr[2] == menu_file.lst_top + 7)
                {
                    menu_file.lst_top++;
                }

                ig_menu_wrk.csr[2]++;
            }
            else
            {
                ig_menu_wrk.csr[2] = 0;

                menu_file.lst_top = 0;
            }

            SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 1);
        }
    break;
    case 2:
        if (yw2d.pad_lock != 0 || menu_file.pad_lock != 0)
        {
            break;
        }

        if (TRIANGLE_PRESSED() == 1)
        {
            menu_file.mod = 0;

            SeStartFix(SE_CANCEL, 0, 0x1000, 0x1000, 1);
        }
        else if (SQUARE_PRESSED() == 1 || CROSS_PRESSED() == 1)
        {
            menu_file.mod = 0;

            SeStartFix(SE_CLIC, 0, 0x1000, 0x1000, 1);
        }
        else if (
            DPAD_UP_PRESSED() == 1 ||
            (DPAD_UP_PRESSED() > 25 && (DPAD_UP_PRESSED() % 5) == 1) ||
            Ana2PadDirCnt(0) == 1 ||
            (Ana2PadDirCnt(0) > 25 && (Ana2PadDirCnt(0) % 5) == 1)
        )
        {
            if (menu_file.poss_chk != 0)
            {
                if (ig_menu_wrk.csr[1] != 0)
                {
                    ig_menu_wrk.csr[1]--;
                }
                else
                {
                    ig_menu_wrk.csr[1] = 3;
                }

                ig_menu_wrk.csr[2] = 0;

                menu_file.lst_top = 0;
                menu_file.mod = 0;

                SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 1);
            }
        }
        else if (
            DPAD_DOWN_PRESSED() == 1 ||
            (DPAD_DOWN_PRESSED() > 25 && (DPAD_DOWN_PRESSED() % 5) == 1) ||
            Ana2PadDirCnt(2) == 1 ||
            (Ana2PadDirCnt(2) > 25 && (Ana2PadDirCnt(2) % 5) == 1)
        )
        {
            if (menu_file.poss_chk != 0)
            {
                if (ig_menu_wrk.csr[1] <= 2)
                {
                    ig_menu_wrk.csr[1]++;
                }
                else
                {
                    ig_menu_wrk.csr[1] = 0;
                }

                ig_menu_wrk.csr[2] = 0;

                menu_file.lst_top = 0;
                menu_file.mod = 0;

                SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 1);
            }
        }
    break;
    }
}

void IngameMenuFileDisp()
{
    GetDispMenuFile(file_kind[ig_menu_wrk.csr[1]]);
    FileCntInit();
    FileModeInOut();
    DspMenuTitle(yw2d.io_x[1], yw2d.io_y[1], yw2d.io_a[1], 0x32, 4);

    if (menu_file.poss_chk != 0)
    {
        DspFileOut(yw2d.io_x[4], yw2d.io_y[4], yw2d.io_a[4]);
    }
    else
    {
        DrawMessageBox(0x64000, 170.0f, 210.0f, 300.0f, 60.0f, yw2d.io_a[4]);
        PutStringYW(21, 3, 195, 228, 0x808080, yw2d.io_a[4], 0x1000, 0);
    }

    FileModeInOut2();
    FileCntRenew();
}

void IngameMenuFileData()
{
    short int no;

    IngameMenuFileDataDisp();

    MikuPan_LegacyMouseState mouse;
    if (!yw2d.pad_lock && !menu_file.pad_lock && MikuPan_LegacyMouseGetState(&mouse))
    {
        if (mouse.right_pressed)
            MikuPan_QueueLegacyControllerButton(MIKUPAN_CONTROLLER_TRIANGLE);
        else if (mouse.wheel_y > 0 || (mouse.left_pressed && MenuSpriteMouseHit(539)))
            MikuPan_QueueLegacyControllerButton(MIKUPAN_CONTROLLER_DPAD_LEFT);
        else if (mouse.wheel_y < 0 || (mouse.left_pressed && MenuSpriteMouseHit(540)))
            MikuPan_QueueLegacyControllerButton(MIKUPAN_CONTROLLER_DPAD_RIGHT);
        else if (mouse.left_pressed && menu_file.dtl != 3 && MikuPan_LegacyMouseHit(140, 91, 360, 328))
            MikuPan_QueueLegacyControllerButton(MIKUPAN_CONTROLLER_CROSS);
    }

    if (menu_file.dtl != 3)
    {
        if (yw2d.pad_lock == 0 && menu_file.pad_lock == 0)
        {
            if (TRIANGLE_PRESSED() == 1)
            {
                menu_file.mod = 1;

                ig_menu_wrk.mode = IGMENU_MODE_FILE;

                SeStartFix(SE_CANCEL, 0, 0x1000, 0x1000, 1);
            }
            else if (SQUARE_PRESSED() == 1 || CROSS_PRESSED() == 1)
            {
                if (menu_file.page_all >= 2)
                {
                    if (menu_file.open_page < menu_file.page_all)
                    {
                        menu_file.open_page++;

                        SeStartFix(SE_CSR1, 0, 0x1000, 0x1000, 1);
                    }
                    else
                    {
                        menu_file.mod = 1;

                        ig_menu_wrk.mode = IGMENU_MODE_FILE;

                        SeStartFix(SE_CLIC, 0, 0x1000, 0x1000, 1);
                    }
                }
                else
                {
                    menu_file.mod = 1;

                    ig_menu_wrk.mode = IGMENU_MODE_FILE;

                    SeStartFix(SE_CANCEL, 0, 0x1000, 0x1000, 1);
                }
            }
            else if (
                DPAD_RIGHT_PRESSED() == 1 ||
                (DPAD_RIGHT_PRESSED() > 25 && (DPAD_RIGHT_PRESSED() % 5) == 1) ||
                Ana2PadDirCnt(1) == 1 ||
                (Ana2PadDirCnt(1) > 25 && (Ana2PadDirCnt(1) % 5) == 1)
            )
            {
                if (menu_file.page_all >= 2 && menu_file.page_all > menu_file.open_page)
                {
                    menu_file.open_page++;

                    SeStartFix(SE_CSR1, 0, 0x1000, 0x1000, 1);
                }
            }
            else if (
                DPAD_LEFT_PRESSED() == 1 ||
                (DPAD_LEFT_PRESSED() > 25 && (DPAD_LEFT_PRESSED() % 5) == 1) ||
                Ana2PadDirCnt(3) == 1 ||
                (Ana2PadDirCnt(3) > 25 && (Ana2PadDirCnt(3) % 5) == 1)
            )
            {
                if (menu_file.page_all >= 2 && menu_file.open_page >= 2)
                {
                    menu_file.open_page--;

                    SeStartFix(SE_CSR1, 0, 0x1000, 0x1000, 1);
                }
            }
        }
    }
    else
    {
        if (yw2d.pad_lock == 0 && menu_file.pad_lock == 0)
        {
            if (TRIANGLE_PRESSED() == 1)
            {
                if (IsLoadEndAll() != 0)
                {
                    menu_file.tex_now = 0;
                    menu_file.load_id = -1;
                    menu_file.can_dsp = 0xff;
                    menu_file.alp_now = 0;
                    menu_file.tex_bak = 0;

                    memset(mem_box, -1, sizeof(mem_box));

                    menu_file.mod = 1;

                    ig_menu_wrk.mode = IGMENU_MODE_FILE;

                    SeStartFix(SE_CANCEL, 0, 0x1000, 0x1000, 1);
                }
            }
            else if (
                DPAD_LEFT_PRESSED() == 1 ||
                (DPAD_LEFT_PRESSED() > 25 && (DPAD_LEFT_PRESSED() % 5) == 1) ||
                Ana2PadDirCnt(3) == 1 ||
                (Ana2PadDirCnt(3) > 25 && (Ana2PadDirCnt(3) % 5) == 1)
            )
            {
                if (ig_menu_wrk.file_num >= 2)
                {
                    if (ig_menu_wrk.csr[2] != 0)
                    {
                        ig_menu_wrk.csr[2]--;
                    }
                    else
                    {
                        ig_menu_wrk.csr[2] = ig_menu_wrk.file_num - 1;

                        if (ig_menu_wrk.csr[2] > 7)
                        {
                            menu_file.lst_top = ig_menu_wrk.csr[2] + -7;
                        }
                        else
                        {
                            menu_file.lst_top = 0;
                        }
                    }

                    if (ig_menu_wrk.csr[2] - menu_file.lst_top < 0)
                    {
                        menu_file.lst_top--;
                    }

                    menu_file.pht_alp = 0;

                    SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 1);
                }
            }
            else if (
                DPAD_RIGHT_PRESSED() == 1 ||
                (DPAD_RIGHT_PRESSED() > 25 && (DPAD_RIGHT_PRESSED() % 5) == 1) ||
                Ana2PadDirCnt(1) == 1 ||
                (Ana2PadDirCnt(1) > 25 && (Ana2PadDirCnt(1) % 5) == 1)
            )
            {
                if (ig_menu_wrk.file_num > 1)
                {
                    if (ig_menu_wrk.file_num - 1 > ig_menu_wrk.csr[2])
                    {
                        ig_menu_wrk.csr[2]++;
                    }
                    else
                    {
                        ig_menu_wrk.csr[2] = 0;

                        menu_file.lst_top = 0;
                    }

                    if (ig_menu_wrk.csr[2] - menu_file.lst_top > 7)
                    {
                        menu_file.lst_top++;
                    }

                    SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 1);

                    menu_file.pht_alp = 0;
                }
            }
        }
    }

    if (file_kind[ig_menu_wrk.csr[1]] != 1)
    {
        if (poss_file[file_kind[ig_menu_wrk.csr[1]]][menu_dsp_file[ig_menu_wrk.csr[2]]] == 2)
        {
            poss_file[file_kind[ig_menu_wrk.csr[1]]][menu_dsp_file[ig_menu_wrk.csr[2]]] = 3;
        }
    }
    else if (menu_dsp_file[ig_menu_wrk.csr[2]] < 50)
    {
        if (poss_file[1][menu_dsp_file[ig_menu_wrk.csr[2]]] == 2)
        {
            poss_file[1][menu_dsp_file[ig_menu_wrk.csr[2]]] = 3;
        }
    }
    else
    {
        no = menu_dsp_file[ig_menu_wrk.csr[2]] - 50;

        if (poss_file[3][no] == 2)
        {
            poss_file[3][no] = 3;
        }
    }
}

void IngameMenuFileDataDisp()
{
    GetDispMenuFile(file_kind[ig_menu_wrk.csr[1]]);

    DspMenuTitle(yw2d.io_x[1], yw2d.io_y[1], yw2d.io_a[1], 0x32, 4);

    DspFileDtl(0, 0, 0x80);
}

void GetDispMenuFile(u_char csr)
{
    int i;

    if (csr == 0xff)
    {
        ig_menu_wrk.file_num = 0;

        return;
    }

    memset(menu_dsp_file, -1, sizeof(menu_dsp_file[0]) * 25); // memset only half of menu_dsp_file?

    ig_menu_wrk.file_num = 0;

    for (i = 0; i < 50; i++)
    {
        if (MikuPan::Xbox::IsFatalDocument(csr, i) &&
            (!MikuPan::Xbox::FatalDocumentsActive() || !MikuPan::Xbox::XboxDocumentTextAvailable()))
            continue;

        if (poss_file[csr][i]> 1)
        {
            menu_dsp_file[ig_menu_wrk.file_num] = i;

            ig_menu_wrk.file_num++;
        }
    }

    if (csr == 1)
    {
        for (i = 0; i < 50; i++)
        {
            if (poss_file[3][i] > 1)
            {
                menu_dsp_file[ig_menu_wrk.file_num] = i + 50;

                ig_menu_wrk.file_num++;
            }
        }
    }
}

static void FileCntInit()
{
    return;
}

static void FileCntRenew()
{
    if (yw2d.inn_mode_cnt < 65535)
    {
        yw2d.inn_mode_cnt++;
    }

    if (yw2d.out_mode_cnt != 0)
    {
        yw2d.out_mode_cnt--;
    }
}

static void FileModeInOut()
{
    int i;
    float fade_in;
    float fade_out;

    if (yw2d.inn_mode_cnt < 11)
    {
        fade_in = (yw2d.inn_mode_cnt * 128) / 10.0f;
        fade_out = (1.0f - yw2d.inn_mode_cnt / 10.0f) * 128.0f;

        yw2d.io_a[0] = 128.0f;
        yw2d.io_a[1] = fade_in;
        yw2d.io_a[2] = fade_out;
        yw2d.io_a[3] = fade_out;
        yw2d.io_a[4] = fade_in;

        PlayerStatusYW(yw2d.io_a[2]);
        DspTopMenu(yw2d.io_x[3], yw2d.io_y[3], yw2d.io_a[3], 0);
        DspPlayData(yw2d.io_x[2], yw2d.io_y[2], yw2d.io_a[2], 1);

        if (yw2d.inn_mode_cnt == 10)
        {
            yw2d.pad_lock = 0;
        }
    }
    else if (yw2d.out_mode_cnt != 0)
    {
        fade_in = (1.0f - (yw2d.out_mode_cnt - 1) / 10.0f) * 128.0f;
        fade_out = ((yw2d.out_mode_cnt - 1) * 128) / 10.0f;

        yw2d.io_a[0] = 128.0f;
        yw2d.io_a[1] = fade_out;
        yw2d.io_a[2] = fade_in;
        yw2d.io_a[3] = fade_in;
        yw2d.io_a[4] = fade_out;

        PlayerStatusYW(yw2d.io_a[2]);
        DspTopMenu(yw2d.io_x[3], yw2d.io_y[3], yw2d.io_a[3], 0);
        DspPlayData(yw2d.io_x[2], yw2d.io_y[2], yw2d.io_a[2], 1);

        yw2d.pad_lock = 1;

        if (yw2d.out_mode_cnt == 1)
        {
            ig_menu_wrk.mode = IGMENU_MODE_SLCT;

            IngameMenuModeSlctDispInit();

            yw2d.menu_io_flg = 0;
            yw2d.pad_lock = 0;
        }
    }
    else
    {
        for (i = 0; i < 7; i++)
        {
            XYAdefaultYW(i);
        }
    }
}

static void FileModeInOut2()
{
    if (yw2d.inn_mode_cnt < 11)
    {
        DspPlayData(yw2d.io_x[2], yw2d.io_y[2], yw2d.io_a[2], 2);
    }
    else if (yw2d.out_mode_cnt != 0)
    {
        DspPlayData(yw2d.io_x[2], yw2d.io_y[2], yw2d.io_a[2], 2);
    }
}

static void DspFileOut(short int pos_x, short int pos_y, short int alpha)
{
    DspKindTab(pos_x - 15, pos_y,alpha);
    DspFile2D2(pos_x - 15, pos_y,alpha);
    DspFileLst(pos_x,pos_y, alpha);
    DspMsgWndw(pos_x,pos_y, alpha);
}

static void DspKindTab(short int pos_x, short int pos_y, short int alpha)
{
    int rgb;

    WakuWaku(pos_x - 2, pos_y + 0x94, alpha, 4, 0x2d);

    PutSpriteYW(FIL_SEL_MNU_REPORT, FIL_SEL_MEU_PHOT, pos_x + 5, pos_y - 3, 0.0f, 0x808080, alpha, 1.0f, 1.0f, 0, 0xff, 1, 0, 0);

    if (menu_file.mod == 0)
    {
        FlashStarYW(flsh, 64, 96, 90, 0);

        CLRtoRGB(&rgb, flsh[0].alpha, flsh[0].alpha, flsh[0].alpha);
    }
    else
    {
        FlashStarYW(flsh, 64, 96, 90, 0xff);

        CLRtoRGB(&rgb, flsh[0].alpha, flsh[0].alpha, flsh[0].alpha);
    }

    CmnCursol(pos_x + 47, (pos_y + 180) + ig_menu_wrk.csr[1] * 38,  122, 30, flsh[0].alpha, alpha, 0x23000);
}

static void DspFile2D(short int pos_x, short int pos_y, short int alpha)
{
    int i;
    char add;

    add = alpha / 30.0f;

    for (i = 0; i < 4; i++)
    {
        if (i == ig_menu_wrk.csr[1])
        {
            if (menu_file.pic_alp[i] + add < alpha)
            {
                menu_file.pic_alp[i] += add;
            }
            else
            {
                menu_file.pic_alp[i] = alpha;
            }
        }
        else
        {
            if (menu_file.pic_alp[i] - add > 0)
            {
                menu_file.pic_alp[i] -= add;
            }
            else
            {
                menu_file.pic_alp[i] = 0;
            }
        }
    }

    PutSpriteYW(FIL_MEDIA_05_A, FIL_MEDIA_05_B, pos_x, pos_y, 0.0f, 0x808080, menu_file.pic_alp[0], 1.0f, 1.0f, 0, 0xff, 1, 0, 0);
    PutSpriteYW(FIL_MEDIA_01, FIL_MEDIA_01, pos_x, pos_y, 0.0f, 0x808080, menu_file.pic_alp[1], 1.0f, 1.0f, 0, 0xff, 1, 0, 0);
    PutSpriteYW(FIL_MEDIA_06_A, FIL_END, pos_x, pos_y, 0.0f, 0x808080, menu_file.pic_alp[2], 1.0f, 1.0f, 0, 0xff, 1, 0, 0);
    PutSpriteYW(FIL_MEDIA_02, FIL_MEDIA_02, pos_x, pos_y, 0.0f, 0x808080, menu_file.pic_alp[3], 1.0f, 1.0f, 0, 0xff, 1, 0, 0);
    PutSpriteYW(FIL_SEL_LENS, FIL_SEL_LENS, pos_x, pos_y, 0.0f, 0x808080, alpha, 1.0f, 1.0f, 0, 0xff, 1, 0, 0);
}

static void DspFile2D2(short int pos_x, short int pos_y, short int alpha)
{
    short int no;
    u_short alp_add;

    if (file_kind[ig_menu_wrk.csr[1]] != 0xff)
    {
        alp_add = alpha / 30.0f;

        if (menu_file.mod == 0)
        {
            if (menu_file.alp_bak - alp_add > 0)
            {
                menu_file.alp_bak -= alp_add;
            }
            else
            {
                menu_file.alp_bak = 0;
            }

            if (menu_file.alp_now - alp_add > 0)
            {
                menu_file.alp_now -= alp_add;
            }
            else
            {
                menu_file.can_dsp = 0xff;
                menu_file.tex_now = 0;
                menu_file.tex_bak = 0;
            }
        }
        else if (menu_file.mod == 1)
        {
            if (file_kind[ig_menu_wrk.csr[1]] != 1)
            {
                no = menu_dsp_file[ig_menu_wrk.csr[2]];

                menu_file.csr_now = GetMapFileData(file_kind[ig_menu_wrk.csr[1]], no).dsp_pct;

                if (menu_file.csr_now != menu_file.can_dsp)
                {
                    if (menu_file.load_id == -1)
                    {
                        menu_file.loading = menu_file.csr_now;
                        menu_file.load_id = LoadItem2D(4, menu_file.loading);
                        menu_file.dsp_flg = 1;
                    }
                }
                else
                {
                    if (menu_file.alp_now == alpha && menu_file.dsp_flg != 0)
                    {
                        menu_file.tex_bak = menu_file.tex_now;
                        menu_file.tex_now = VramItem2D(menu_file.f_mode, 2);
                        menu_file.f_mode = 1 - menu_file.f_mode;
                        menu_file.alp_now = 0;
                        menu_file.dsp_flg = 0;
                    }
                }

                if (IsLoadEnd(menu_file.load_id) != 0)
                {
                    menu_file.load_id = -1;
                    menu_file.can_dsp = menu_file.loading;
                }

                if (menu_file.alp_now + alp_add < alpha)
                {
                    menu_file.alp_now += alp_add;
                }
                else
                {
                    menu_file.alp_now = alpha;
                }

                menu_file.alp_bak = alpha - menu_file.alp_now;
            }

            DspItem2D(menu_file.tex_now, pos_x - 365, pos_y - 92, 0x808080, menu_file.alp_now, 0.4f, 0.4f, 0x32);
            DspItem2D(menu_file.tex_bak, pos_x - 365, pos_y - 92, 0x808080, menu_file.alp_bak, 0.4f, 0.4f, 0x32);
        }
    }
    else
    {
        if (menu_dsp_file[ig_menu_wrk.csr[2]] < 50)
        {
            no = menu_dsp_file[ig_menu_wrk.csr[2]];

            menu_file.csr_now = map_file_dat[1][no].dsp_pct;
        }
        else
        {
            no = menu_dsp_file[ig_menu_wrk.csr[2]] - 50;

            menu_file.csr_now = map_file_dat[3][no].dsp_pct;
        }
    }

    PutSpriteYW(FIL_SEL_LENS, FIL_SEL_LENS, pos_x, pos_y, 0.0f, 0x808080, alpha, 1.0f, 1.0f, 0, 0xff, 1, 0, 0);
}

static void DspFileLst(short int pos_x, short int pos_y, short int alpha)
{
    int i;
    short int no;

    CmnWindow(8, pos_x, pos_y, alpha, 0x80);

    PutSpriteYW(FIL_SCRBAR_BASE_U, FIL_SCRBAR_BASE_U, pos_x, pos_y, 0.0f, 0x808080, alpha, 1.0f, 1.0f, 0, 0xff, 1, 0, 0);
    PutSpriteYW(FIL_SCRBAR_BASE_D, FIL_SCRBAR_BASE_D, pos_x, pos_y, 0.0f, 0x808080, alpha, 1.0f, 1.0f, 0, 0xff, 1, 0, 0);
    PutSpriteYW(FIL_SCRBAR_BASE_M, FIL_SCRBAR_BASE_M, pos_x, pos_y, 0.0f, 0x808080, alpha, 1.0f, 26.2f, 0, 0xff, 1, 0, 0);

    SideBar(ig_menu_wrk.file_num, 8, 281, menu_file.lst_top, 0x199, alpha, 0, 0);

    SideTri(ig_menu_wrk.file_num, 8, 407, alpha);

    if (file_kind[ig_menu_wrk.csr[1]] == 0xff)
    {
        DispCaption(12, alpha);

        return;
    }

    for (i = 0; i < 8; i++)
    {
        if (menu_dsp_file[i + menu_file.lst_top] == -1) break; // must be on the same line without braces!!

        if (file_kind[ig_menu_wrk.csr[1]] != 1)
        {
            PutStringYW(file_kind[ig_menu_wrk.csr[1]] + 10, menu_dsp_file[i + menu_file.lst_top], pos_x + 266, i * 34 + 48 + pos_y, 0x808080, alpha, 0x23000, 0);

            if (poss_file[file_kind[ig_menu_wrk.csr[1]]][menu_dsp_file[i + menu_file.lst_top]] == 2)
            {
                PutSpriteYW(FIL_SEL_FNT_SHINKI, FIL_SEL_FNT_SHINKI, pos_x, i * 34 + pos_y, 0.0f, 0x808080, alpha, 1.0f, 1.0f, 0, 0xff, 1, 0, 0);
            }
        }
        else
        {
            if (menu_dsp_file[i + menu_file.lst_top] < 50)
            {
                no = menu_dsp_file[i + menu_file.lst_top];

                PutStringYW(11, no, pos_x + 266, i * 34 + 48 + pos_y , 0x808080, alpha, 0x23000, 0);

                if (poss_file[1][no] == 2)
                {
                    PutSpriteYW(FIL_SEL_FNT_SHINKI, FIL_SEL_FNT_SHINKI, pos_x, i * 34 + pos_y, 0.0f, 0x808080, alpha, 1.0f, 1.0f, 0, 0xff, 1, 0, 0);
                }
            }
            else
            {
                no = menu_dsp_file[i + menu_file.lst_top] - 50;

                PutStringYW(24, file2item[no], pos_x + 266, i * 34 + 48 + pos_y, 0x808080, alpha, 0x23000, 0);

                if (poss_file[3][no] == 2)
                {
                    PutSpriteYW(FIL_SEL_FNT_SHINKI, FIL_SEL_FNT_SHINKI, pos_x, i * 34 + pos_y, 0.0f, 0x808080, alpha, 1.0f, 1.0f, 0, 0xff, 1, 0, 0);
                }
            }
        }
    }

    if (ig_menu_wrk.file_num != 0)
    {
        if (menu_file.mod == 1)
        {
            FlashStarYW(&flsh[1], 64, 96, 90, 0);

            CmnCursol(pos_x + 257, pos_y + 42 + (ig_menu_wrk.csr[2] - menu_file.lst_top) * 34, 334, 35, flsh[1].alpha, alpha, 0x28000);
        }
        else
        {
            FlashStarYW(flsh + 1, 64, 96, 90, 0xff);
        }
    }

    DispCaption(12, alpha);
}

MenuMouseArea MenuSpriteMouseArea(int sprite, float x, float y)
{
    const auto& area = spr_dat[sprite];
    return {area.x + x, area.y + y, static_cast<float>(area.w), static_cast<float>(area.h)};
}

bool MenuSpriteMouseHit(int sprite, float x, float y)
{
    return MenuSpriteMouseArea(sprite, x, y).Hit();
}

static int ScrollThumbLength(int count, int visible, int length, int sprite)
{
    if (count <= visible)
        return length;
    const int minimum = std::min(length, spr_dat[sprite].h + spr_dat[sprite + FND_FRAME_R].h + 1);
    return std::clamp(length * visible / count, minimum, length);
}

bool MenuScrollbarMouse(MenuScrollbarDrag& drag, const MikuPan_LegacyMouseState& mouse,
                        u_char& top, int count, int visible, int length,
                        int thumb, int up, int down, int x, int y,
                        int up_dy, int down_dy)
{
    if (!mouse.left_down || mouse.left_pressed)
        drag.held = false;
    const int last = count - visible;
    if (last <= 0)
        return false;

    const auto& sprite = spr_dat[thumb];
    const float track_start = sprite.y + y;
    const float bar_x = sprite.x + x;
    const int thumb_length = ScrollThumbLength(count, visible, length, thumb);
    const int travel = length - thumb_length;
    const float thumb_start = track_start + travel * std::min<int>(top, last) / last;
    const bool track = MikuPan_LegacyMouseHit(bar_x - 3, track_start, sprite.w + 6, length);
    int next = top;
    if (drag.held)
    {
        if (travel > 0)
            next = static_cast<int>(std::lround((mouse.y - track_start - drag.offset) * last / travel));
    }
    else if (mouse.left_pressed && MenuSpriteMouseHit(up, x, up_dy))
        --next;
    else if (mouse.left_pressed && MenuSpriteMouseHit(down, x, down_dy))
        ++next;
    else if (track && mouse.wheel_y)
        next -= mouse.wheel_y;
    else if (track && mouse.left_pressed)
    {
        if (mouse.y >= thumb_start && mouse.y < thumb_start + thumb_length)
        {
            drag.held = mouse.left_down != 0;
            drag.offset = mouse.y - thumb_start;
        }
        else
            next += mouse.y < thumb_start ? -visible : visible;
    }
    else
        return false;

    top = std::clamp(next, 0, last);
    return true;
}

void SideBar(u_char hav_now, u_char dsp_max, u_short mov_lng, u_char lst_top, u_short chr_top, u_char alp, short int dx, short int dy)
{
    if (hav_now == 0)
        return;
    const int length = ScrollThumbLength(hav_now, dsp_max, mov_lng, chr_top);
    const int last = hav_now - dsp_max;
    const int offset = last > 0 ? (mov_lng - length) * std::min<int>(lst_top, last) / last : 0;
    PutBarScale(dx, dy + offset, length, alp, chr_top);
}

static void PutBarScale(short int pos_x, short int pos_y, u_short now_lng, u_char alp, u_short chr_top)
{
    int i;
    float scl_px;
    float scl_py;
    float mdl_lng;
    float mdl_scl;
    DISP_SPRT ds;

    scl_px = spr_dat[chr_top + FND_CONT_BASE].x;
    scl_py = spr_dat[chr_top + FND_CONT_BASE].y;

    mdl_scl = (now_lng - (spr_dat[chr_top].h + spr_dat[chr_top + FND_FRAME_R].h)) / (float)spr_dat[chr_top + FND_CONT_BASE].h;
    mdl_lng = mdl_scl * spr_dat[chr_top + FND_CONT_BASE].h;

    for (i = 0; i < 3; i++)
    {
        CopySprDToSpr(&ds, &spr_dat[chr_top + i]);

        if (i == 0)
        {
            ds.x += pos_x;
            ds.y += pos_y;
        }
        else if (i == 1)
        {
            ds.x += pos_x;
            ds.y = ds.y + pos_y + mdl_lng;
        }
        else if (i == 2)
        {
            ds.x += pos_x;
            ds.y = ds.y + pos_y / mdl_scl;

            ds.scw = 1.0f;
            ds.sch = mdl_scl;

            ds.csx = scl_px;
            ds.csy = scl_py;
        }

        ds.alpha = alp;

        ds.tex1 = SCE_GS_SET_TEX1_1(1, 0, SCE_GS_NEAREST, SCE_GS_LINEAR_MIPMAP_LINEAR, 0, 0, 0);

        DispSprD(&ds);
    }
}

static void SideTri(u_char hav_now, u_char dsp_max, u_short chr_top, short int alpha)
{
    int rgb_l;
    int rgb_r;

    if (menu_file.mod != 3)
    {
        if (dsp_max < hav_now)
        {
            FlashStarYW(&flsh[2], 64, 192, 60, 0);
            CLRtoRGB(&rgb_r, flsh[2].alpha, flsh[2].alpha, flsh[2].alpha);

            rgb_l = rgb_r;
        }
        else
        {
            FlashStarYW(&flsh[2], 64, 192, 60, 0xff);
            CLRtoRGB(&rgb_r, flsh[2].alpha, flsh[2].alpha, flsh[2].alpha);

            rgb_l = rgb_r;
        }

        PutSpriteYW(chr_top, chr_top, 0.0f, 0.0f, 0.0f, rgb_l, alpha, 1.0f, 1.0f, 0, 0xff, 1, 0, 0);
        PutSpriteYW(chr_top + FND_FRAME_R, chr_top + FND_FRAME_R, 0.0f, 0.0f, 0.0f, rgb_r, alpha, 1.0f, 1.0f, 0, 0xff, 1, 0, 0);
    }
    else
    {
        if (menu_file.dtl != 3)
        {
            if (dsp_max >= 2)
            {
                FlashStarYW(&flsh[3], 64, 192, 60, 0);
                CLRtoRGB(&rgb_r, flsh[3].alpha, flsh[3].alpha, flsh[3].alpha);

                rgb_l = rgb_r;

                if (hav_now > 1)
                {
                    PutSpriteYW(chr_top, chr_top, 0.0f, 0.0f, 0.0f, rgb_l, alpha, 1.0f, 1.0f, 0, 0xff, 1, 0, 0);
                }

                if (dsp_max > hav_now)
                {
                    PutSpriteYW(chr_top + FND_FRAME_R, chr_top + FND_FRAME_R, 0.0f, 0.0f, 0.0f, rgb_r, alpha, 1.0f, 1.0f, 0, 0xff, 1, 0, 0);
                }
            }
            else
            {
                FlashStarYW(flsh + 3, 64, 192, 60, 0xff);
                CLRtoRGB(&rgb_r, flsh[3].alpha, flsh[3].alpha, flsh[3].alpha);
            }
        }
        else if (hav_now >= 2)
        {
            FlashStarYW(&flsh[3], 64, 192, 60, 0);
            CLRtoRGB(&rgb_r, flsh[3].alpha, flsh[3].alpha, flsh[3].alpha);

            rgb_l = rgb_r;

            PutSpriteYW(chr_top, chr_top, 0.0f, 0.0f, 0.0f, rgb_l, alpha, 1.0f, 1.0f, 0, 0xff, 1, 0, 0);
            PutSpriteYW(chr_top + FND_FRAME_R, chr_top + FND_FRAME_R, 0.0f, 0.0f, 0.0f, rgb_r, alpha, 1.0f, 1.0f, 0, 0xff, 1, 0, 0);
        }
        else
        {
            FlashStarYW(&flsh[3], 64, 192, 60, 0xff);
        }
    }
}

static void DspMsgWndw(short int pos_x, short int pos_y, short int alpha)
{
    short int no;

    DrawMessageBox(0x1e000, pos_x + 26, pos_y + 340, 588.0f, 80.0f, alpha);

    if (file_kind[ig_menu_wrk.csr[1]] != 0xff)
    {
        switch (menu_file.mod)
        {
        case 0:
            PutStringYW(21, file_kind[ig_menu_wrk.csr[1]] + 4, pos_x + 48, pos_y + 356, 0x808080, alpha, 0x19000, 0);
        break;
        case 1:
            if (file_kind[ig_menu_wrk.csr[1]] != 1)
            {
                PutStringYW(file_kind[ig_menu_wrk.csr[1]] + 14, menu_dsp_file[ig_menu_wrk.csr[2]], pos_x + 48, pos_y + 356, 0x808080, alpha, 0x19000, 0);
            }
            else if (menu_dsp_file[ig_menu_wrk.csr[2]] < 50)
            {
                no = menu_dsp_file[ig_menu_wrk.csr[2]];

                PutStringYW(15, no, pos_x + 48, pos_y + 356, 0x808080, alpha, 0x19000, 0);
            }
            else
            {
                no = menu_dsp_file[ig_menu_wrk.csr[2]] - 50;

                PutStringYW(22, file2item[no], pos_x + 48, pos_y + 356, 0x808080, alpha, 0x19000, 0);
            }
        break;
        case 2:
            PutStringYW(21, 0, pos_x + 48, pos_y + 356, 0x808080, alpha, 0x19000, 0);
        break;
        }
    }
    else
    {
        PutStringYW(21, 8, pos_x + 48, pos_y + 356, 0x808080, alpha, 0x19000, 0);
    }
}

static void DspFileDtl(short int pos_x, short int pos_y, short int alpha)
{
    if (menu_file.dtl != 3)
    {
        DspFileBook(pos_x, pos_y, alpha);
    }
    else
    {
        DspFilePhot(pos_x, pos_y, alpha);
    }
}

static void DspFileBook(short int pos_x, short int pos_y, short int alpha)
{
    PolySquareYW(55.0f, 91.0f, 530, 328, 0, alpha * 0.5f, 1.0f, 1.0f, 0x1e000, 0, 0, 0);

    DspFileCmmn(pos_x, pos_y, alpha);

    CmnWindow(10, pos_x, pos_y, alpha, 0x80);

    menu_file.page_all = ChkPageYW(file_kind[ig_menu_wrk.csr[1]] + 18, menu_dsp_file[ig_menu_wrk.csr[2]]);

    PageInfo(menu_file.open_page, menu_file.page_all, pos_x, pos_y - 13, alpha);

    SideTri(menu_file.open_page, menu_file.page_all, 539, alpha);

    if (ig_menu_wrk.file_num != 0)
    {
        PutStringYW(file_kind[ig_menu_wrk.csr[1]] + 10, menu_dsp_file[ig_menu_wrk.csr[2]], 235, 35, 0x808080, 0x80, 0x19000, 0);

        PutPage2YW(file_kind[ig_menu_wrk.csr[1]] + 18, menu_dsp_file[ig_menu_wrk.csr[2]], menu_file.open_page, 90, 110, 0x808080, 0x80, 0x19000);
    }

    DispCaption(13, alpha);
}

static void DspFilePhot(short int pos_x, short int pos_y, short int alpha)
{
    short int no;

    DspFileCmmn(pos_x, pos_y, alpha);

    PutSpriteYW(FIL_PHT_FRAME_LFT1, FIL_PHT_FRAME_RGT3, pos_x, pos_y, 0.0f, 0x808080, alpha, 1.0f, 1.0f, 0, 0xff, 1, 0, 0);
    PutSpriteYW(FIL_PHT_FRAME_EMBS_LUV1, FIL_PHT_FRAME_EMBS_RDH4, pos_x, pos_y, 0.0f, 0x808080, alpha, 1.0f, 1.0f, 0, 0xff, 1, 0, 0);

    SideTri(ig_menu_wrk.file_num, 8, 539, alpha);

    if (file_kind[ig_menu_wrk.csr[1]] != 1)
    {
        PutStringYW(file_kind[ig_menu_wrk.csr[1]] + 10, menu_dsp_file[ig_menu_wrk.csr[2]], 235, 35, 0x808080, 0x80, 0x19000, 0);
    }
    else if (menu_dsp_file[ig_menu_wrk.csr[2]] < 50)
    {
        no = menu_dsp_file[ig_menu_wrk.csr[2]];

        PutStringYW(11, no, 235, 35, 0x808080, 0x80, 0x19000, 0);
    }
    else
    {
        no = menu_dsp_file[ig_menu_wrk.csr[2]] - 50;

        PutStringYW(0x18, file2item[no], 235, 35, 0x808080, 0x80, 0x19000, 0);
    }

    PhotDispCtrl(alpha);

    DispCaption(14, alpha);
}

static void PhotDispCtrl(u_char alp)
{
    int i;
    int j;
    short int no;
    short int wk_no;
    char tate_yoko;
    signed char box_no;
    signed char lod_chk;
    u_int mem_ofs;
    SPRITE_DATA dmy;
    DSP_BOX dsp_box[3];
    DSP_PHT dsp_pht[6] = {
        { .px = 105, .py = 262, .sx = 78,  .sy =  52, },
        { .px = 320, .py = 261, .sx = 288, .sy = 192, },
        { .px = 535, .py = 262, .sx = 78,  .sy =  52, },
        { .px = 105, .py = 262, .sx = 52,  .sy =  78, },
        { .px = 320, .py = 261, .sx = 192, .sy = 288, },
        { .px = 535, .py = 262, .sx = 52,  .sy =  78, },
    };
    u_int tim_offset;

    for (i = 0; i < 3; i++)
    {
        mem_box[i].vrm_no = -1;
        dsp_box[i].lod_rq = -1;
        dsp_box[i].mem_no = -1;
    }

    for (i = 0; i < 3; i++)
    {
        dsp_box[i].pht_no = TargetPhot(ig_menu_wrk.csr[2], i);

        if (dsp_box[i].pht_no == -1)
        {
            continue;
        }

        box_no = -1;

        for (j = 0; j < 3; j++)
        {
            if (dsp_box[i].pht_no == mem_box[j].dsp_ok)
            {
                box_no = j;

                break;
            }
        }

        if (box_no != -1)
        {
            mem_box[box_no].vrm_no = i;

            dsp_box[i].mem_no = box_no;
        }
        else
        {
            lod_chk = 0;

            for (j = 0; j < 3; j++)
            {
                if (dsp_box[i].pht_no == mem_box[j].lod_no)
                {
                    lod_chk++;
                }
            }

            if (lod_chk == 0)
            {
                dsp_box[i].lod_rq = dsp_box[i].pht_no;
            }
        }
    }

    for (i = 0; i < 3; i++)
    {
        if (dsp_box[i].pht_no == -1)
        {
            continue;
        }

        if (dsp_box[i].pht_no < 50)
        {
            tate_yoko = 0;
        }
        else
        {
            no = dsp_box[i].pht_no - 50;

            tate_yoko = pht_waku_put[no];
        }

        DspBack2D(dsp_box[i].pht_no, tate_yoko, dsp_pht[i].px, dsp_pht[i].py, dsp_pht[i].sx, dsp_pht[i].sy, alp);
    }

    for (i = 0; i < 3; i++)
    {
        if (dsp_box[i].mem_no == -1)
        {
            continue;
        }

        mem_ofs = dsp_box[i].mem_no * 0x10440;
        tim_offset = dsp_box[i].mem_no * 0x204 + 0x3080;

        mem_box[dsp_box[i].mem_no].tx = LoadTIM2Sub(&dmy, (char *)MikuPan_GetHostPointer(LOAD_ADDRESS + mem_ofs), 0, tim_offset);
    }

    if (AllVramTensoOK(3, dsp_box) != 0)
    {
        if (menu_file.pht_alp + 16 < alp)
        {
            menu_file.pht_alp += 16;
        }
        else
        {
            menu_file.pht_alp = alp;
        }

        for (i = 0; i < 3; i++)
        {
            if (dsp_box[i].pht_no == -1)
            {
                continue;
            }

            if (dsp_box[i].pht_no < 50)
            {
                tate_yoko = 0;
            }
            else
            {
                no = dsp_box[i].pht_no - 50;

                tate_yoko = pht_waku_put[no];
            }

            DspPhot2D(mem_box[dsp_box[i].mem_no].tx, tate_yoko, dsp_pht[i].px, dsp_pht[i].py, dsp_pht[i].sx, dsp_pht[i].sy, menu_file.pht_alp);
        }
    }

    for (i = 0; i < 3; i++)
    {
        if (dsp_box[i].pht_no == -1)
        {
            continue;
        }

        if (dsp_box[i].pht_no < 50)
        {
            tate_yoko = 0;
        }
        else
        {
            no = dsp_box[i].pht_no - 50;

            tate_yoko = pht_waku_put[no];
        }

        if (tate_yoko == 0)
        {
            switch (i)
            {
            case 0:
                PolySquareYW(66.0f, 237.0f, 0x4e, 0x32, 0, 1.0f, 1.0f, 1.0f, 0x1000, 0, 0, 0);
                PolySquareYW(64.0f, 235.0f, 0x52, 0x36, 0x808080, alp, 1.0f, 1.0f, 0x3000, 0, 0, 0);
            break;
            case 1:
                PolySquareYW(176.0f, 165.0f, 0x120, 0xbc, 0, 1.0f, 1.0f, 1.0f, 0x1000, 0, 0, 0);
                PolySquareYW(170.0f, 159.0f, 300, 200, 0x808080, alp, 1.0f, 1.0f, 0x3000, 0, 0, 0);
            break;
            case 2:
                PolySquareYW(496.0f, 237.0f, 0x4e, 0x32, 0, 1.0f, 1.0f, 1.0f, 0x1000, 0, 0, 0);
                PolySquareYW(494.0f, 235.0f, 0x52, 0x36, 0x808080, alp, 1.0f, 1.0f, 0x3000, 0, 0, 0);
            break;
            }
        }
        else
        {
            switch (i)
            {
            case 0:
                PolySquareYW(80.0f, 224.0f, 0x32, 0x4e, 0, 1.0f, 1.0f, 1.0f, 0x1000, 0, 0, 0);
                PolySquareYW(78.0f, 222.0f, 0x36, 0x52, 0x808080, alp, 1.0f, 1.0f, 0x3000, 0, 0, 0);
            break;
            case 1:
                PolySquareYW(226.0f, 120.0f, 0xbc, 0x11c, 0, 1.0f, 1.0f, 1.0f, 0x1000, 0, 0, 0);
                PolySquareYW(220.0f, 114.0f, 200, 0x128, 0x808080, alp, 1.0f, 1.0f, 0x3000, 0, 0, 0);
            break;
            case 2:
                PolySquareYW(510.0f, 224.0f, 0x32, 0x4e, 0, 1.0f, 1.0f, 1.0f, 0x1000, 0, 0, 0);
                PolySquareYW(508.0f, 222.0f, 0x36, 0x52, 0x808080, alp, 1.0f, 1.0f, 0x3000, 0, 0, 0);
            break;
            }
        }
    }

    for (i = 0; i < 3; i++)
    {
        if (dsp_box[i].lod_rq == -1)
        {
            continue;
        }

        for (j = 0; j < 3; j++)
        {
            if (mem_box[j].lod_id == -1 && mem_box[j].vrm_no == -1)
            {
                mem_box[j].lod_no = dsp_box[i].lod_rq;
                mem_box[j].dsp_ok = 0xffff;

                mem_ofs = j * 0x10440;

                if (dsp_box[i].lod_rq < 50)
                {
                    wk_no = mem_box[j].lod_no;

                    mem_box[j].lod_id = LoadReq(wk_no + HINT_00_TM2, LOAD_ADDRESS + mem_ofs);
                }
                else
                {
                    wk_no = mem_box[j].lod_no - 50;

                    mem_box[j].lod_id = LoadReq(file2phot[wk_no] + IPHT_00_TM2, LOAD_ADDRESS + mem_ofs);
                }

                break;
            }
        }
    }

    for (i = 0; i < 3; i++)
    {
        if (mem_box[i].lod_id == -1)
        {
            continue;
        }

        if (IsLoadEnd(mem_box[i].lod_id) != 0)
        {
            mem_box[i].dsp_ok = mem_box[i].lod_no;
            mem_box[i].lod_no = 0xffff;
            mem_box[i].lod_id = -1;
        }
    }
}

static char AllVramTensoOK(char pht_num, DSP_BOX *dsp_box)
{
    int i;
    short int dsp_ok;

    dsp_ok = 0;

    for (i = 0; i < 3; i++)
    {
        if (mem_box[i].lod_id == -1)
        {
            dsp_ok++;
        }
    }

    return dsp_ok == pht_num;
}

static short int TargetPhot(short int csr, short int no)
{
    short int pht_no;
    short int load_pht;

    if (ig_menu_wrk.file_num > 1)
    {
        load_pht = csr + no - 1;

        if (load_pht < 0)
        {
            load_pht = ig_menu_wrk.file_num - 1;
        }

        if (ig_menu_wrk.file_num - 1 < load_pht)
        {
            load_pht = 0;
        }

        pht_no = menu_dsp_file[load_pht];
    }
    else if (no == 1)
    {
        pht_no = menu_dsp_file[csr];
    }
    else
    {
        pht_no = -1;
    }

    return pht_no;
}

static u_char DspPhot2D(u_long tex, u_char rt, short int px, short int py, short int sx, short int sy, u_char alp)
{
    DISP_SPRT ds;

    if (tex == 0xffffffffffffffff)
    {
        return 1;
    }

    if (alp == 0)
    {
        return 2;
    }

    CopySprDToSpr(&ds, &spr_dat[ITM_CAM_FLR]);

    ds.tex0 = tex;

    ds.w = 288;
    ds.h = 192;

    ds.csx = px;
    ds.csy = py;

    ds.scw = sx / 288.0f;
    ds.sch = sy / 192.0f;

    ds.x = px - 144.0f;
    ds.y = py - 96.0f;

    if (rt != 0)
    {
        ds.rot = -90.0f;
        ds.crx = px;
        ds.cry = py;
    }

    ds.alpha = alp;

    ds.pri = 0x5000;
    ds.z = 0xfffffff - ds.pri;

    ds.tex1 = SCE_GS_SET_TEX1_1(1, 0, SCE_GS_LINEAR, SCE_GS_LINEAR_MIPMAP_LINEAR, 0, 0, 0);

    DispSprD(&ds);

    return 0;
}

static void DspBack2D(short int pht_no, u_char rt, short int px, short int py, short int sx, short int sy, u_char alp)
{
    if (pht_no == -1)
    {
        return;
    }

    if (rt == 0)
    {
        PolySquareYW(px - sx * 0.5f, py - sy * 0.5f, sx, sy, 0, alp, 1.0f, 1.0f, 0xa000, 0, 0, 0);
    }
    else
    {
        PolySquareYW(px - sy * 0.5f, py - sx * 0.5f, sy, sx, 0, alp, 1.0f, 1.0f, 0xa000, 0, 0, 0);
    }
}

static void DspFileCmmn(short int pos_x, short int pos_y, short int alpha)
{
    CmnWindow(9, pos_x, pos_y, alpha, 0x80);
}

void PageInfo(u_char now, u_char all, short int pos_x, short int pos_y, u_char alpha)
{
    PolySquareYW(pos_x + 272, pos_y + 402, 17, 2, 0x808080, alpha, 1.0f, 1.0f, 0x19000, 0, 0, 0);
    PutNumberYW(0, now, pos_x + 291, pos_y + 390, 1.0f, 1.0f, 0x808080, alpha, 0x19000, 1, 0);
    for (int segment = 0; segment < 6; ++segment)
    {
        PolySquareYW(pos_x + 316 + segment * 2,
                     pos_y + 407 - segment * 3,
                     2, 3, 0x808080, alpha, 1.0f, 1.0f,
                     0x19000, 0, 0, 0);
    }
    PutNumberYW(0, all, pos_x + 327, pos_y + 390, 1.0f, 1.0f, 0x808080, alpha, 0x19000, 1, 0);
    PolySquareYW(pos_x + 353, pos_y + 402, 17, 2, 0x808080, alpha, 1.0f, 1.0f, 0x19000, 0, 0, 0);
}

void DokiDokiLetter(u_char level)
{
    u_char musinon_tbl[6] = { 0, 90, 60, 45, 30, 28 };
    u_short ketuatu_tbl[6] = { 0, 120, 150, 180, 200, 220 };
    static u_char musinon = 0;
    static u_char sinpaku = 0;
    static u_short ketuatu = 0;

    if (5 < level)
    {
        level = 5;
    }

    if (level == 0)
    {
        return;
    }

    if (sinpaku != 0)
    {
        if (sinpaku == 18)
        {
            SeStartFix(SE_TERROR, 0, 0x1000, 0x1000, 0x1);
        }

        sinpaku--;

        VibrateRequest2(0, ketuatu);
    }
    else if (musinon == 0)
    {
        musinon = musinon_tbl[level];
        sinpaku = 18;
        ketuatu = ketuatu_tbl[level];
    }
    else
    {
        musinon--;
    }
}

void RelationShip()
{
    switch(file_rel.step)
    {
    case 0:
#ifdef BUILD_EU_VERSION
        file_rel.load_id = LoadReqLanguage(PL_FILE_REL_E_PK2, SPRT_ADDRESS);
        file_rel.load_id = LoadReqLanguage(PL_GLST_E_PK2, EVENT_ADDRESS);
#else
        file_rel.load_id = LoadReq(PL_FILE_REL_PK2, SPRT_ADDRESS);
        file_rel.load_id = LoadReq(PL_GLST_PK2, EVENT_ADDRESS);
#endif
        file_rel.step = 1;
    break;
    case 1:
        if (IsLoadEnd(file_rel.load_id) != 0)
        {
            file_rel.step = 2;
        }
    break;
    case 2:
        SetSprFile(MikuPan_GetHostAddress(SPRT_ADDRESS));
        if (TateizFreeSpace() != 0)
        {
            file_rel.step = 3;
#ifdef BUILD_EU_VERSION
            file_rel.load_id = LoadReqLanguage(PL_FILE_E_PK2, EVENT_ADDRESS);
            file_rel.load_id = LoadReqLanguage(PL_FNDR_E_PK2, SPRT_ADDRESS);
#else
            file_rel.load_id = LoadReq(PL_FILE_PK2, EVENT_ADDRESS);
            file_rel.load_id = LoadReq(PL_FNDR_PK2, SPRT_ADDRESS);
#endif
        }
    break;
    case 3:
        if (IsLoadEnd(file_rel.load_id) != 0)
        {
            file_rel.step = 4;
        }
    break;
    case 4:
        ig_menu_wrk.mode = IGMENU_MODE_FILE;
    break;
    }
}

static constexpr MenuMouseArea japanese_relationship_controls{432, 5, 201, 74};
static constexpr MenuMouseArea japanese_relationship_group_keys{468, 54, 48, 24};

static MenuMouseArea RelationshipGroupKeyArea(bool japanese)
{
    if (japanese)
        return japanese_relationship_group_keys;

    const auto& keys = spr_dat[MAP_FNT_L1R1];
    return {keys.x - 45.0f, keys.y + rel_csr.offy + 97.0f, 48, 24};
}

static void RelationshipMouseInput()
{
    MikuPan_LegacyMouseState mouse;
    if (!MikuPan_LegacyMouseGetState(&mouse))
        return;
    if (mouse.right_pressed)
    {
        MikuPan_QueueLegacyControllerButton(MIKUPAN_CONTROLLER_TRIANGLE);
        return;
    }
    if (rel_csr.attribute & 1)
        return;
    const bool japanese = MikuPan_IsJapaneseGameData();
    const auto group_keys = RelationshipGroupKeyArea(japanese);
    if (mouse.left_pressed && group_keys.Hit())
    {
        MikuPan_QueueLegacyControllerButton(mouse.x < group_keys.x + group_keys.width * 0.5f
            ? MIKUPAN_CONTROLLER_L1 : MIKUPAN_CONTROLLER_R1);
        return;
    }
    if (mouse.wheel_y)
    {
        MikuPan_QueueLegacyControllerButton(mouse.wheel_y > 0
            ? MIKUPAN_CONTROLLER_L1 : MIKUPAN_CONTROLLER_R1);
        return;
    }
    if (japanese && japanese_relationship_controls.Hit())
        return;
    if (!mouse.moved && !mouse.left_pressed)
        return;

    for (auto& person : rel_dat)
    {
        if (person.attribute != 0)
            continue;
        const auto& portrait = *person.ssd_p;
        const auto& plate = *person.plate_p;
        if (!MikuPan_LegacyMouseHit(portrait.x + plate.x + rel_csr.offx,
                                    portrait.y + plate.y + rel_csr.offy, portrait.w, portrait.h))
            continue;
        if (rel_csr.now_dat != &person)
        {
            rel_csr.now_dat = &person;
            SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 1);
        }
        if (mouse.left_pressed)
            MikuPan_QueueLegacyControllerButton(MIKUPAN_CONTROLLER_CROSS);
        break;
    }
}

static void DrawRelationshipControls();

static char TateizFreeSpace()
{
    u_int i;
    int ret_num;
    DISP_SPRT ds;

    ret_num = 0;

    if (rel_csr.init_switch == 0)
    {
        RelationMapInit();

        rel_csr.init_switch = 1;
    }

    RelAtributeChg();
    RelComAtributeChg();

    if ((rel_csr.attribute & 0x2) == 0)
    {
        RelationshipMouseInput();
        ret_num = ButtonManager();

        if (ret_num == 1)
        {
            return 1;
        }
    }

    if ((rel_csr.attribute & 0x1) == 0)
    {
        MoveBeyondData();
        MoveBeyondGroup();
        RelMapScroolY(rel_csr.now_prt);
    }

    RelDspBackGrd();

    RelDspPrtFla(rel_csr.now_prt);

    for (i = 0; i < 32; i++)
    {
        RelationDispDat(&rel_dat[i]);
    }

    for (auto& arrow : RelationshipArrows())
    {
        RelDspYajirusi(&arrow);
    }

    RelDspComment();

    // The detail sheet only partially covers the fixed keyboard / controller panel.
    if (rel_csr.attribute & 0x1)
        RelationDispMsg(rel_csr.now_dat);
    else
        DrawRelationshipControls();

    if (ret_num == 1)
    {
        return 1;
    }

    return ret_num;
}

void RelationMapInit()
{
#ifndef BUILD_EU_VERSION
    if (MikuPan_IsJapaneseGameData())
    {
        static_assert(std::size(japanese_people) == std::size(rel_dat));
        static_assert(std::size(japanese_groups) == std::size(rel_prt));
        std::copy(std::begin(japanese_people), std::end(japanese_people), rel_dat);
        std::copy(std::begin(japanese_groups), std::end(japanese_groups), rel_prt);
    }
#endif

    for (auto& comment : RelationshipComments())
        comment.attribute = 0x2;

    for (auto& person : rel_dat)
        person.attribute = 0x2;

    rel_csr.now_dat = rel_dat;
    rel_csr.now_prt = rel_dat[0].parent_p;
    rel_csr.attribute = 0;
    rel_csr.offx = 0;
    rel_csr.offy = 0;
    rel_csr.mode = 0;
    rel_csr.load_id = -1;

    RelAtributeChg();
}

void RelAtributeChg()
{
    const bool japanese = MikuPan_IsJapaneseGameData();
    u_int i; // STAB say int but for loop has unsigned logic => index literal is probably unsigned, but making the variable unsigned is cleaner
    u_int j; // STAB say int but for loop has unsigned logic => index literal is probably unsigned, but making the variable unsigned is cleaner
    int k;

    for (i = 0; i < 32; i++)
    {
        for (j = 0; j < 8; j++)
        {
            if (exp_table[i][j][0] == -1)
            {
                break;
            }

            if (exp_table[i][j][0] == -2)
            {
                rel_dat[i].attribute = 0;
                rel_dat[rel_dat[i].dat_idx].msg_idx = rel_dat[i].msg_idx;

                while (exp_table[i][j][0] != -1)
                {
                    j++;
                }

                for (k = exp_table[i][j][1]; k > 0; k--)
                {
                    rel_dat[i - k].attribute = 1;
                }

                break;
            }

            if (exp_table[i][j][0] == -4)
            {
                if (exp_table[i][j][1] <= ingame_wrk.msn_no || ingame_wrk.clear_count != 0)
                {
                    rel_dat[i].attribute = 0;
                    rel_dat[rel_dat[i].dat_idx].msg_idx = rel_dat[i].msg_idx;

                    while (exp_table[i][j][0] != -1)
                    {
                        j++;
                    }

                    for (k = exp_table[i][j][1]; k > 0; k--)
                    {
                        rel_dat[i - k].attribute = 1;
                    }

                    break;
                }
            }
            // SLPS-25074 unlocks the assistant's second entry with file 1/31.
            else if (poss_file[japanese && i == 5 && j == 0 ? 1 : exp_table[i][j][0]][exp_table[i][j][1]] == 3)
            {
                rel_dat[i].attribute = 0;
                rel_dat[rel_dat[i].dat_idx].msg_idx = rel_dat[i].msg_idx;

                while (exp_table[i][j][0] != -1)
                {
                    j++;
                }

                for (k = exp_table[i][j][1]; k > 0; k--)
                {
                    rel_dat[i - k].attribute = 1;
                }

                break;
            }
        }
    }
}

void RelComAtributeChg()
{
    const auto comments = RelationshipComments();
    const auto* requirements = hum_table;
#ifndef BUILD_EU_VERSION
    if (MikuPan_IsJapaneseGameData())
    {
        static_assert(std::size(japanese_comment_requirements) == std::size(japanese_comments));
        requirements = japanese_comment_requirements;
    }
#endif
    u_int j; // STAB say int but for loop has unsigned logic => index literal is probably unsigned, but making the variable unsigned is cleaner
    int k;

    for (size_t i = 0; i < comments.size(); ++i)
    {
        for (j = 0; j < 8; j++)
        {
            if (requirements[i][j][0] == -1)
            {
                break;
            }

            if (requirements[i][j][0] == -2)
            {
                comments[i].attribute = 0;

                while (requirements[i][j][0] != -1)
                {
                    j++;
                }

                for (k = requirements[i][j][1]; k > 0; k--)
                {
                    comments[i - k].attribute = 1;
                }

                break;
            }

            if (requirements[i][j][0] == -4)
            {
                if (requirements[i][j][1] <= ingame_wrk.msn_no || ingame_wrk.clear_count != 0)
                {
                    comments[i].attribute = 0;

                    while (requirements[i][j][0] != -1)
                    {
                        j++;
                    }

                    for (k = requirements[i][j][1]; k > 0; k--)
                    {
                        comments[i - k].attribute = 1;
                    }

                    break;
                }
            }
            else if (poss_file[requirements[i][j][0]][requirements[i][j][1]] == 3)
            {
                comments[i].attribute = 0;

                while (requirements[i][j][0] != -1)
                {
                    j++;
                }

                for (k = requirements[i][j][1]; k > 0; k--)
                {
                    comments[i - k].attribute = 1;
                }

                break;
            }
        }
    }
}

void MoveBeyondData()
{
    if (
        DPAD_LEFT_PRESSED() == 1 ||
        (DPAD_LEFT_PRESSED() > 25 && (DPAD_LEFT_PRESSED() % 5) == 1) ||
        Ana2PadDirCnt(3) == 1 ||
        (Ana2PadDirCnt(3) > 25 && (Ana2PadDirCnt(3) % 5) == 1)
    )
    {
        if (rel_csr.now_dat->left_p != NULL && rel_csr.now_dat->left_p->attribute != 2)
        {
            rel_csr.now_dat = rel_csr.now_dat->left_p;

            SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0x1);
        }
    }
    else if (
        DPAD_RIGHT_PRESSED() == 1 ||
        (DPAD_RIGHT_PRESSED() > 25 && (DPAD_RIGHT_PRESSED() % 5) == 1) ||
        Ana2PadDirCnt(1) == 1 ||
        (Ana2PadDirCnt(1) > 25 && (Ana2PadDirCnt(1) % 5) == 1)
    )
    {
        if (rel_csr.now_dat->right_p != NULL && rel_csr.now_dat->right_p->attribute != 2)
        {
            rel_csr.now_dat = rel_csr.now_dat->right_p;

            SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0x1);
        }
    }
    else if (
        DPAD_UP_PRESSED() == 1 ||
        (DPAD_UP_PRESSED() > 25 && (DPAD_UP_PRESSED() % 5) == 1) ||
        Ana2PadDirCnt(0) == 1 ||
        (Ana2PadDirCnt(0) > 25 && (Ana2PadDirCnt(0) % 5) == 1)
    )
    {
        if (rel_csr.now_dat->up_p != NULL && rel_csr.now_dat->up_p->attribute != 2)
        {
            rel_csr.now_dat = rel_csr.now_dat->up_p;

            SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0x1);
        }
    }
    else if (
        DPAD_DOWN_PRESSED() == 1 ||
        (DPAD_DOWN_PRESSED() > 25 && (DPAD_DOWN_PRESSED() % 5) == 1) ||
        Ana2PadDirCnt(2) == 1 ||
        (Ana2PadDirCnt(2) > 25 && (Ana2PadDirCnt(2) % 5) == 1)
    )
    {
        if (rel_csr.now_dat->down_p != NULL && rel_csr.now_dat->down_p->attribute != 2)
        {
            rel_csr.now_dat = rel_csr.now_dat->down_p;

            SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0x1);
        }
    }
}

void MoveBeyondGroup()
{
    u_int i; // STAB say int but loop upper bound must be an unsigned literal. u_int is cleaner
    RELATION_PRT *temp_prt;

    temp_prt = rel_csr.now_prt;

    if (L1_PRESSED() == 1)
    {
        while (temp_prt->left_prt->mission_no > ingame_wrk.msn_no && ingame_wrk.clear_count == 0)
        {
            temp_prt = temp_prt->left_prt;
        }

        rel_csr.now_prt = temp_prt->left_prt;

        for (i = 0; i < 4; i++)
        {
            if (rel_csr.now_prt->st_index[i] == -1)
            {
                rel_csr.now_dat = &rel_dat[rel_csr.now_prt->st_index[0]];

                break;
            }

            if (rel_dat[rel_csr.now_prt->st_index[i]].attribute != 2)
            {
                rel_csr.now_dat = &rel_dat[rel_csr.now_prt->st_index[i]];

                break;
            }
        }

        if (i == 4)
        {
            rel_csr.now_dat = &rel_dat[rel_csr.now_prt->st_index[0]];
        }

        rel_csr.attribute |= 2;

        SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0x1);
    }
    else if (R1_PRESSED() == 1)
    {
        while (temp_prt->right_prt->mission_no > ingame_wrk.msn_no && ingame_wrk.clear_count == 0)
        {
            temp_prt = temp_prt->right_prt;
        }

        rel_csr.now_prt = temp_prt->right_prt;

        for (i = 0; i < 4; i++)
        {
            if (rel_csr.now_prt->st_index[i] == -1)
            {
                rel_csr.now_dat = &rel_dat[rel_csr.now_prt->st_index[0]];

                break;
            }

            if (rel_dat[rel_csr.now_prt->st_index[i]].attribute != 2)
            {
                rel_csr.now_dat = &rel_dat[rel_csr.now_prt->st_index[i]];

                break;
            }
        }

        if (i == 4)
        {
            rel_csr.now_dat = &rel_dat[rel_csr.now_prt->st_index[0]];
        }

        rel_csr.attribute |= 2;

        SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0x1);
    }
}

void RelMapScroolX(RELATION_DAT *r_dat)
{
    if (rel_csr.offx < r_dat->parent_p->ssd_p->x - 320 + r_dat->parent_p->ssd_p->w / 2)
    {
        rel_csr.offx += 8;

        if (rel_csr.offx >= r_dat->parent_p->ssd_p->x - 320 + r_dat->parent_p->ssd_p->w / 2)
        {
            rel_csr.offx = r_dat->parent_p->ssd_p->x - 320 + r_dat->parent_p->ssd_p->w / 2;
        }

    }
    else if (rel_csr.offx > r_dat->parent_p->ssd_p->x - 320 + r_dat->parent_p->ssd_p->w / 2)
    {
        rel_csr.offx -= 8;

        if (rel_csr.offx <= r_dat->parent_p->ssd_p->x - 320 + r_dat->parent_p->ssd_p->w / 2)
        {
            rel_csr.offx = r_dat->parent_p->ssd_p->x - 320 + r_dat->parent_p->ssd_p->w / 2;
        }
    }
}

void RelMapScroolY(RELATION_PRT *r_prt)
{
    if (rel_csr.offy > 224 - r_prt->csr_y)
    {
        rel_csr.offy -= 8;

        if (rel_csr.offy <= 224 - r_prt->csr_y)
        {
            rel_csr.offy = 224 - r_prt->csr_y;

            rel_csr.attribute &= ~0x2;
        }
    }
    else if (rel_csr.offy < 224 - r_prt->csr_y)
    {
        rel_csr.offy += 8;

        if (rel_csr.offy >= 224 - r_prt->csr_y)
        {
            rel_csr.offy = 224 - r_prt->csr_y;

            rel_csr.attribute &= ~0x2;
        }
    }
    else
    {
        rel_csr.attribute &= ~0x2;
    }
}

int ButtonManager()
{
    int ret_num;

    ret_num = 0;

    if ((SQUARE_PRESSED() == 1 || CROSS_PRESSED() == 1) && rel_csr.now_dat->attribute != 2)
    {
        rel_csr.mode = 0;
        rel_csr.attribute ^= 0x1;

        SeStartFix(SE_CLIC, 0, 0x1000, 0x1000, 1);
    }

    if (TRIANGLE_PRESSED() == 1)
    {
        if (rel_csr.attribute & 0x1)
        {
            rel_csr.mode = 0;
            rel_csr.attribute ^= 0x1;
        }
        else
        {
            rel_csr.init_switch = 0;

            ret_num = 1;
        }

        SeStartFix(SE_CANCEL, 0, 0x1000, 0x1000, 1);
    }

    return ret_num;
}

void RelationDispDat(RELATION_DAT *r_dat)
{
    SPRT_DAT ssd;
    DISP_SPRT ds;

    if (r_dat->attribute == 0x2)
    {
        return;
    }

    if (rel_csr.now_dat == r_dat)
    {
        ssd = r_dat->fla_p[0];

        ssd.x += r_dat->plate_p->x;
        ssd.y += r_dat->plate_p->y;

        ssd.y += + rel_csr.offy;

        CopySprDToSpr(&ds, &ssd);

        ds.tex1 = SCE_GS_SET_TEX1_1(1, 0, SCE_GS_LINEAR, SCE_GS_LINEAR_MIPMAP_LINEAR, 0, 0, 0);

        DispSprD(&ds);

        ssd = r_dat->fla_p[1];

        ssd.x += r_dat->plate_p->x;
        ssd.y += r_dat->plate_p->y;

        ssd.y += rel_csr.offy;

        CopySprDToSpr(&ds, &ssd);

        ds.att |= 0x2;

        ds.tex1 = SCE_GS_SET_TEX1_1(1, 0, SCE_GS_LINEAR, SCE_GS_LINEAR_MIPMAP_LINEAR, 0, 0, 0);

        DispSprD(&ds);
    }

    if (r_dat->attribute != 0x1)
    {
        ssd = *r_dat->ssd_p;

        ssd.x += r_dat->plate_p->x;
        ssd.y += r_dat->plate_p->y;

        ssd.x += rel_csr.offx;
        ssd.y += rel_csr.offy;

        CopySprDToSpr(&ds, &ssd);

        if (r_dat != rel_dat + 27)
        {
            ds.r = 0;
            ds.g = 0;
            ds.b = 0;
        }

        ds.tex1 = SCE_GS_SET_TEX1_1(1, 0, SCE_GS_LINEAR, SCE_GS_LINEAR_MIPMAP_LINEAR, 0, 0, 0);

        DispSprD(&ds);

        ssd = r_dat->ssd_p[1];

        ssd.x += r_dat->plate_p->x - 1;
        ssd.y += r_dat->plate_p->y;

        ssd.x += rel_csr.offx;
        ssd.y += rel_csr.offy;

        CopySprDToSpr(&ds, &ssd);

        if (r_dat != rel_dat + 27)
        {
            ds.r = 0x0;
            ds.g = 0x0;
            ds.b = 0x0;
        }

        ds.att |= 0x2;

        ds.tex1 = SCE_GS_SET_TEX1_1(1, 0, SCE_GS_LINEAR, SCE_GS_LINEAR_MIPMAP_LINEAR, 0, 0, 0);

        DispSprD(&ds);

        ssd = *r_dat->fnt_p;

        ssd.x += r_dat->plate_p->x;
        ssd.y += r_dat->plate_p->y;

        ssd.u = r_dat->plate_p->u;
        ssd.v = r_dat->plate_p->v;

        ssd.x += rel_csr.offx;
        ssd.y += rel_csr.offy;

        CopySprDToSpr(&ds, &ssd);

        DispSprD(&ds);

        ssd = spr_dat[r_dat->plate_p->tbl_no];
        ssd.x += r_dat->plate_p->x + rel_csr.offx;
        ssd.y += r_dat->plate_p->y + rel_csr.offy;
        ssd.u = r_dat->plate_p->exp_u;
        ssd.v = r_dat->plate_p->exp_v;
        CopySprDToSpr(&ds, &ssd);
        DispRelationshipLabel(ds);
    }
}

void RelDspYajirusi(RELATION_YAJI *r_yaj)
{
    float temp_x1;
    float temp_y1;
    float temp_x2;
    float temp_y2;
    float temp_x3;
    float temp_y3;
    u_char yaj_r;
    int yaj_pri;
    float f14;
    float f15;

    const auto& comment = RelationshipComments()[r_yaj->com_idx];
    if (comment.attribute == 0x2)
    {
        return;
    }

    if (
        (comment.dat_idx[0] >= 0 && rel_csr.now_dat == rel_dat + comment.dat_idx[0]) ||
        (comment.dat_idx[1] >= 0 && rel_csr.now_dat == rel_dat + comment.dat_idx[1])
    )
    {
        yaj_r = 0x80;
        yaj_pri = 0x14000;

#ifdef MATCHING_DECOMP
        if (DPAD_RIGHT_PRESSED() != 1 && DPAD_LEFT_PRESSED() != 1 && DPAD_LEFT_PRESSED() != 1)
        {
            char c = ~c; // dead code
        }
#endif
    }
    else
    {
        yaj_r = 0;
        yaj_pri = 0x19000;

#ifdef MATCHING_DECOMP
        if (DPAD_RIGHT_PRESSED() != 1 && DPAD_LEFT_PRESSED() != 1 && DPAD_LEFT_PRESSED() != 1)
        {
            char c = ~c; // dead code
        }
#endif
    }

    if (r_yaj->attribute & 0x1)
    {
        temp_x1 = r_yaj->x1 - 320;
        temp_y1 = r_yaj->y1 + rel_csr.offy - 224;
        f14 = temp_x1 + r_yaj->len;
        f15 = temp_y1 + 2.0f;

        SetSquareS(yaj_pri, temp_x1, temp_y1, f14, f15, yaj_r, 0, 0, 0x80);
    }

    if (r_yaj->attribute & 0x2)
    {
        temp_x1 = r_yaj->x1 - 320;
        temp_y1 = r_yaj->y1 + rel_csr.offy - 224;
        f14 = temp_x1 + 2.0f;
        f15 = temp_y1 + r_yaj->len;

        SetSquareS(yaj_pri, temp_x1, temp_y1, f14, f15, yaj_r, 0, 0, 0x80);
    }

    if (r_yaj->attribute & (0x20 | 0x10 | 0x8 | 0x4))
    {
        if (r_yaj->attribute & 0x4)
        {
            temp_x1 = r_yaj->x1 - 325;
            temp_y1 = r_yaj->y1 + rel_csr.offy - 224;
            temp_x2 = temp_x1 + 9.0f + 1.0f;
            temp_y2 = r_yaj->y1 + rel_csr.offy - 224;
            temp_x3 = temp_x1 + 4.0f;
            temp_y3 = temp_y1 - 14.0f - 1.0f;
        }

        if (r_yaj->attribute & 0x8)
        {
            temp_x1 = r_yaj->x1 - 325;
            temp_y1 = r_yaj->y1 + rel_csr.offy - 224;
            temp_x2 = temp_x1 + 9.0f + 1.0f;
            temp_y2 = r_yaj->y1 + rel_csr.offy - 224;
            temp_x3 = temp_x1 + 4.0f;
            temp_y3 = temp_y1 + 14.0f + 1.0f;
        }

        if (r_yaj->attribute & 0x10)
        {
            temp_x1 = r_yaj->x1 - 320;
            temp_y1 = r_yaj->y1 + rel_csr.offy - 228;
            temp_x2 = r_yaj->x1 - 320;
            temp_y2 = temp_y1 + 9.0f;
            temp_x3 = temp_x1 - 14.0f;
            temp_y3 = r_yaj->y1 + rel_csr.offy - 224;
        }

        if (r_yaj->attribute & 0x20)
        {
            temp_x1 = r_yaj->x1 - 320;
            temp_y1 = r_yaj->y1 + rel_csr.offy - 228;
            temp_x2 = r_yaj->x1 - 320;
            temp_y2 = temp_y1 + 9.0f;
            temp_x3 = temp_x1 + 14.0f;
            temp_y3 = r_yaj->y1 + rel_csr.offy - 224;
        }

        SetTriangle(yaj_pri, temp_x1, temp_y1, temp_x2, temp_y2, temp_x3, temp_y3, yaj_r, 0, 0, 0x80);
    }
}

void RelDspComment()
{
    const bool japanese = MikuPan_IsJapaneseGameData();
    const auto comments = RelationshipComments();
    for (size_t i = 0; i < comments.size(); ++i)
    {
        const auto& comment = comments[i];
        if (comment.attribute == 1 || comment.attribute == 2)
            continue;

        const bool selected = std::any_of(std::begin(comment.dat_idx), std::end(comment.dat_idx),
            [](int person) { return person >= 0 && rel_csr.now_dat == rel_dat + person; });
        for (size_t label = 0; label < std::size(comment.ssd_p) && comment.ssd_p[label]; ++label)
        {
            auto sprite = *comment.ssd_p[label];
#ifdef BUILD_EU_VERSION
            sprite.x += rel_csr.offx + rel_com_pos_adj[i][sys_wrk.language][0];
            sprite.y += rel_csr.offy + rel_com_pos_adj[i][sys_wrk.language][1];
#else
            sprite.x += rel_csr.offx;
            sprite.y += rel_csr.offy;
#endif
            sprite.alpha = selected ? 0x80 : 0x30;
            sprite.pri = selected ? 0x18000 : 0x19000;
            DISP_SPRT display;
            CopySprDToSpr(&display, &sprite);
            if (!selected)
                display.r = display.g = display.b = 0xff;
            if (!japanese && flip_table[comment.flp_num[label]] != 0)
            {
                display.crx = sprite.x;
                display.cry = sprite.y;
                display.rot = 90.0f;
            }
            DispRelationshipLabel(display);
        }
    }
}

void RelDspPrtFla(RELATION_PRT *r_prt)
{
    int i;
    int j;
    int scl_flg;
    float scl_tmpx;
    float scl_tmpy;
    SPRT_DAT ssd;
    DISP_SPRT ds;

    j = 0;

    if (r_prt->attribute == 1)
    {
        return;
    }

    if (ingame_wrk.msn_no < r_prt->mission_no && ingame_wrk.clear_count == 0)
    {
        return;
    }

    for (i = r_prt->start_no; i <= r_prt->end_no; i++)
    {
        scl_flg = 0;

        scl_tmpy = 1.0f;
        scl_tmpx = 1.0f;

        ssd = spr_dat[i];

        ssd.x += rel_csr.offx;
        ssd.y += rel_csr.offy;

        CopySprDToSpr(&ds, &ssd);

        ds.att |= flip_table[i];

        ds.tex1 = SCE_GS_SET_TEX1_1(1, 0, SCE_GS_LINEAR, SCE_GS_LINEAR_MIPMAP_LINEAR, 0, 0, 0);

        if (r_prt->wk_scl[j][0] != 0)
        {
            scl_tmpx = (r_prt->wk_scl[j][0] + (float)r_prt->ssd_p->w) / r_prt->ssd_p->w;

            scl_flg = 1;
        }

        if (r_prt->wk_scl[j][1] != 0)
        {
            scl_tmpy = (r_prt->wk_scl[j][1] + (float)r_prt->ssd_p->h) / r_prt->ssd_p->h;

            scl_flg = 1;
        }

        if (scl_flg)
        {
            ds.csx = (int)(ssd.x + ssd.w / 2);
            ds.csy = (int)(ssd.y + ssd.h / 2);

            ds.scw = scl_tmpx;
            ds.sch = scl_tmpy;
        }

        DispSprD(&ds);

        j++;
    }
}

void RelDspPrt(RELATION_PRT *r_prt)
{
    if (r_prt->attribute == 1 || (r_prt->mission_no > ingame_wrk.msn_no && ingame_wrk.clear_count == 0))
        return;

    // A later file can replace the entry at st_index. Check the visible versions
    // drawn by RelationDispDat, including replacements elsewhere in the table.
    const bool has_people = std::any_of(std::begin(rel_dat), std::end(rel_dat),
        [r_prt](const RELATION_DAT& person) {
            return person.parent_p == r_prt && person.attribute == 0;
        });
    if (has_people && r_prt == rel_csr.now_prt)
        return;

    for (const auto& rect : r_prt->wk_pos)
    {
        if (rect[0] == rect[2])
            continue;

        const float left = rect[0] - 320;
        const float top = rect[1] + rel_csr.offy - 224;
        const float right = rect[2] - 320;
        const float bottom = rect[3] + rel_csr.offy - 224;
        if (!has_people)
        {
            SetSquareS(0x25000, left, top, right, bottom, 0, 0, 0, 0x7f);
            continue;
        }

        // The GS masked out a four-pixel inset with a higher Z value. PC solid
        // rectangles bypass depth testing, so draw only the exposed edges.
        constexpr float edge = 4.0f;
        SetSquareS(0x25000, left, top, right, top + edge, 0, 0, 0, 0x7f);
        SetSquareS(0x25000, left, bottom - edge, right, bottom, 0, 0, 0, 0x7f);
        SetSquareS(0x25000, left, top + edge, left + edge, bottom - edge, 0, 0, 0, 0x7f);
        SetSquareS(0x25000, right - edge, top + edge, right, bottom - edge, 0, 0, 0, 0x7f);
    }
}

static void DrawRelationshipLabel(SPRT_DAT sprite, int offset_y, float scale = 1.0f)
{
    DISP_SPRT ds;
    sprite.y += offset_y;
    CopySprDToSpr(&ds, &sprite);
    ds.scw = ds.sch = scale;
    ds.csx = ds.x;
    ds.csy = ds.y;
    ds.tex1 = SCE_GS_SET_TEX1_1(1, 0, SCE_GS_LINEAR, SCE_GS_LINEAR_MIPMAP_LINEAR, 0, 0, 0);
    DispRelationshipLabel(ds);
}

void RelDspBackGrd()
{
    const bool japanese = MikuPan_IsJapaneseGameData();
    int i;
    int j;
    SPRT_DAT ssd;
    SPRT_DAT ssd_sakka = {
        .tex0 = SCE_GS_SET_TEX0_1(0x2781, 4, SCE_GS_PSMT4, 8, 7, 1, SCE_GS_MODULATE, 0x27c1, SCE_GS_PSMCT32, 0, 0, 1),
       .u = 1,
       .v = 1,
       .w = 164,
       .h = 24,
       .x = 30,
       .y = 0x62,
       .pri = 0x1e000,
       .alpha = 0x80,
    };
    SPRT_DAT ssd_himuro = {
       .tex0 = SCE_GS_SET_TEX0_1(0x2781, 4, SCE_GS_PSMT4, 8, 7, 1, SCE_GS_MODULATE, 0x27c1, SCE_GS_PSMCT32, 0, 0, 1),
       .u = 1,
       .v = 0x1b,
       .w = 164,
       .h = 24,
       .x = 26,
       .y = 338,
       .pri = 0x1e000,
       .alpha = 0x80,
    };
    SPRT_DAT ssd_hina = {
       .tex0 = SCE_GS_SET_TEX0_1(0x2781, 4, SCE_GS_PSMT4, 8, 7, 1, SCE_GS_MODULATE, 0x27c1, SCE_GS_PSMCT32, 0, 0, 1),
       .u = 1,
       .v = 53,
       .w = 164,
       .h = 24,
       .x = 453,
       .y = 379,
       .pri = 0x1e000,
       .alpha = 0x80,
    };
    SPRT_DAT ssd_muna = {
       .tex0 = SCE_GS_SET_TEX0_1(0x2781, 4, SCE_GS_PSMT4, 8, 7, 1, SCE_GS_MODULATE, 0x27c1, SCE_GS_PSMCT32, 0, 0, 1),
       .u = 1,
       .v = 79,
       .w = 164,
       .h = 24,
       .x = 30,
       .y = 668,
       .pri = 0x1e000,
       .alpha = 0x80,
    };
    DISP_SPRT ds;
    if (japanese)
    {
        constexpr auto heading = SCE_GS_SET_TEX0_1(0x29a9, 4, SCE_GS_PSMT4, 8, 6, 1, SCE_GS_MODULATE, 0x29c9, SCE_GS_PSMCT32, 0, 0, 1);
        constexpr auto group_names = SCE_GS_SET_TEX0_1(0x2722, 2, SCE_GS_PSMT4, 7, 7, 1, SCE_GS_MODULATE, 0x2742, SCE_GS_PSMCT32, 0, 0, 1);
        ssd = {heading, 1, 11, 246, 50, 190, 32 + rel_csr.offy, 0x1e000, 0x80};
        CopySprDToSpr(&ds, &ssd);
        DispRelationshipLabel(ds);
        ssd_sakka = {group_names, 1, 1, 87, 25, 25, 97, 0x1e000, 0x80};
        ssd_himuro = {group_names, 1, 26, 87, 25, 26, 337, 0x1e000, 0x80};
        ssd_hina = {group_names, 1, 51, 87, 25, 512, 375, 0x1e000, 0x80};
        ssd_muna = {group_names, 1, 76, 87, 25, 27, 664, 0x1e000, 0x80};
    }
    else
    {
        ssd = spr_dat[REL_TITLE_00];
        ssd.y += rel_csr.offy;
        CopySprDToSpr(&ds, &ssd);
        DispSprD(&ds);
        ssd = spr_dat[REL_TITLE_01];
        ssd.y += rel_csr.offy;
        CopySprDToSpr(&ds, &ssd);
        DispSprD(&ds);
    }

    SetSprFile(MikuPan_GetHostAddress(EVENT_ADDRESS));

    SetSprFile(MikuPan_GetHostAddress(SPRT_ADDRESS_2));

    for (i = 0; i < 10; i++)
    {
        for (j = 0; j < 6; j++)
        {
            ssd = spr_dat[MAP_SEAT_PAPER];

            ssd.x = ssd.w * j;
            ssd.y = ssd.h * i;
            ssd.y += rel_csr.offy - 50;

            if (japanese)
            {
                if (ssd.x >= 640 || ssd.y >= 448 || ssd.y + ssd.h <= 0)
                    continue;
                if (ssd.y < 0)
                {
                    ssd.v -= ssd.y;
                    ssd.h += ssd.y;
                    ssd.y = 0;
                }
                ssd.w = std::min<int>(ssd.w, 640 - ssd.x);
                ssd.h = std::min<int>(ssd.h, 448 - ssd.y);
            }

            CopySprDToSpr(&ds, &ssd);

            DispSprD(&ds);
        }
    }

    PutSpriteYW(MAP_BACK_MASK1, MAP_BACK_MASK4, 0.0f, 0.0f, 0.0f, 0x808080, 80.0f, 2.6890757f, 2.698795f, 1, 0xff, 1, 0, 0);

    for (auto& group : rel_prt)
        RelDspPrt(&group);

    SetSprFile(MikuPan_GetHostAddress(SPRT_ADDRESS));
    DrawRelationshipLabel(ssd_sakka, rel_csr.offy);
    if (ingame_wrk.msn_no > 1 || (japanese && ingame_wrk.clear_count != 0))
        DrawRelationshipLabel(ssd_muna, rel_csr.offy);
    DrawRelationshipLabel(ssd_himuro, rel_csr.offy);
    DrawRelationshipLabel(ssd_hina, rel_csr.offy);

    SetSprFile(MikuPan_GetHostAddress(SPRT_ADDRESS_2));
    DspMenuTitle(yw2d.io_x[1], yw2d.io_y[1] + rel_csr.offy - 22.0f, 128.0f, 30, 4);
    SetSprFile(MikuPan_GetHostAddress(SPRT_ADDRESS));
}

static void DrawRelationshipControls()
{
    const bool japanese = MikuPan_IsJapaneseGameData();
    const int control_priority = japanese ? 0x12000 : 0x14000;
    if (japanese)
    {
        const auto& panel = japanese_relationship_controls;
        SetSquareS(0x13000, panel.x - 320, panel.y - 224,
                   panel.x + panel.width - 320, panel.y + panel.height - 224,
                   0x40, 0x40, 0x40, 0x60);
        constexpr auto instructions = SCE_GS_SET_TEX0_1(0x2680, 2, SCE_GS_PSMT4, 7, 7, 1, SCE_GS_MODULATE, 0x26a0, SCE_GS_PSMCT32, 0, 0, 1);
        DrawRelationshipLabel({instructions, 1, 1, 126, 95, 536, 7, control_priority, 0x80}, 0, 0.75f);
    }
    else
    {
#ifdef BUILD_EU_VERSION
        SetSquareS(0x1e000, 100.0f, rel_csr.offy - 0x80, 310.0f, rel_csr.offy - 13, 0x40, 0x40, 0x40, 0x40);
#else
        SetSquareS(0x1e000, 100.0f, rel_csr.offy - 0x80, 300.0f, rel_csr.offy - 13, 0x40, 0x40, 0x40, 0x40);
#endif
        constexpr auto instructions = SCE_GS_SET_TEX0_1(0x2944, 4, SCE_GS_PSMT4, 8, 7, 1, SCE_GS_MODULATE, 0x2984, SCE_GS_PSMCT32, 0, 0, 1);
        DrawRelationshipLabel({instructions, 1, 1, 156, 95, 472, 122, 0x1e000, 0x80}, rel_csr.offy);
    }

    SetSprFile(MikuPan_GetHostAddress(SPRT_ADDRESS_2));
    const auto& directions = spr_dat[MAP_DIRECTION];
    const auto group_keys = RelationshipGroupKeyArea(japanese);
    DrawButtonTex(control_priority, 3, japanese ? 476 : directions.x - 45,
                  japanese ? 6 : directions.y + rel_csr.offy + 69, 0x64);
    DrawBoundDirections(control_priority, japanese ? 436 : directions.x - 85,
                        japanese ? 31 : directions.y + rel_csr.offy + 97, 0x64);
    DrawBoundButton(control_priority, MIKUPAN_CONTROLLER_L1, group_keys.x, group_keys.y, 0x64);
    DrawBoundButton(control_priority, MIKUPAN_CONTROLLER_R1,
                    group_keys.x + group_keys.width * 0.5f, group_keys.y, 0x64);
    if (!japanese)
    {
        DrawButtonTex(0x14000, 1, directions.x - 45, directions.y + rel_csr.offy + 43, 0x64);
        auto exit_label = spr_dat[MNU_GRB_CAP_EXIT];
        exit_label.pri = 0x14000;
        exit_label.alpha = 0x64;
        exit_label.x = 474;
        exit_label.y = 96;
        DrawRelationshipLabel(exit_label, rel_csr.offy);
    }
    SetSprFile(MikuPan_GetHostAddress(SPRT_ADDRESS));
}

void RelationDispMsg(RELATION_DAT *r_dat)
{
    const auto* character_messages = name_rbl;
#ifndef BUILD_EU_VERSION
    if (MikuPan_IsJapaneseGameData())
        character_messages = japanese_character_messages;
#endif
    SPRT_SDAT ssd;
    SPRT_SDAT ssd2;
    SPRT_SDAT ssd3;
    SPRT_SDAT ssd4;
    DISP_SQAR dsq;
    DISP_STR ds;
    STR_DAT spev_str{};
    short int dsp_offy;

    if (r_dat->dsp_pos != 1)
    {
        dsp_offy = 0;
    }
    else
    {
        dsp_offy = 230;
    }

    spev_str.str = (u_char *)GetIngameMSGAddr(HUMAN_NAME_TBL, character_messages[r_dat->msg_idx][0]);
    spev_str.pos_x = 80;
    spev_str.pos_y = dsp_offy + 30;
    spev_str.r = 0;
    spev_str.g = 0;
    spev_str.b = 0;
    spev_str.alpha = 0x80;
    spev_str.pri = 0xc;

    CopyStrDToStr(&ds, &spev_str);

    SetMessageV2(&ds);

    spev_str.str = (u_char *)GetIngameMSGAddr(HUMAN_MSG_TBL, character_messages[r_dat->msg_idx][1]);
    spev_str.pos_x = 240;
    spev_str.pos_y = dsp_offy + 50;
    spev_str.r = 0;
    spev_str.g = 0;
    spev_str.b = 0;
    spev_str.alpha = 0x80;
    spev_str.pri = 0xc;

    CopyStrDToStr(&ds, &spev_str);

    SetMessageV2(&ds);

    switch (rel_csr.mode)
    {
    case 0:
        if (r_dat->tm2_id != -1)
        {
            rel_csr.load_id = LoadReq(r_dat->tm2_id, LOAD_ADDRESS);
            if (rel_csr.load_id >= 0)
                rel_csr.mode = 1;
        }
    break;
    case 1:
        if (IsLoadEnd(rel_csr.load_id) != 0)
        {
            rel_csr.load_id = -1;
            rel_csr.mode = 2;
        }
    break;
    case 2:
        rel_csr.mode = 3;
    break;
    case 3:
        rel_csr.tex_keep = VramItem2D(0, 3);

        PkTm2(rel_csr.tex_keep, 39, dsp_offy + 57, 192, 128, 0x80, 0xd000);
    break;
    }

    SetSprFile(MikuPan_GetHostAddress(EVENT_ADDRESS));

#ifdef BUILD_EU_VERSION
    Sheet(814, 20, dsp_offy + 20, 600, 180, 0xf, 0x80);
    Fuchidori(816, 20, dsp_offy + 20, 600, 180, 0xe, 0x80);
#else
    Sheet(GLST_PHT_DAI, 20, dsp_offy + 20, 600, 180, 0xf, 0x80);
    Fuchidori(GLST_FUTI1, 20, dsp_offy + 20, 600, 180, 0xe, 0x80);
#endif

    SetSprFile(MikuPan_GetHostAddress(SPRT_ADDRESS));
}

void SimpleDispSprtDS(SPRT_DAT *ssd, u_int addr, int sp_no, SPRT_SROT *srot, SPRT_SSCL *sscl, u_char alp_rate)
{
    DISP_SPRT ds;
    SPRT_DAT sd;

    sd.tex0 = ssd->tex0;
    sd.u = ssd->u;
    sd.v = ssd->v;
    sd.w = ssd->w;
    sd.h = ssd->h;
    sd.x = ssd->x;
    sd.y = ssd->y;
    sd.pri = (ssd->pri & 0xff) << 12;

    if (alp_rate == 0xff)
    {
        ds.alphar = SCE_GS_SET_ALPHA_1(SCE_GS_ALPHA_CS, SCE_GS_ALPHA_ZERO, SCE_GS_ALPHA_AS, SCE_GS_ALPHA_CD, 0);
    }
    else
    {
        sd.alpha = (ssd->alpha * alp_rate) / 100;
    }

    CopySprDToSpr(&ds,&sd);

    if (srot != NULL)
    {
        if (srot->cx != 0x7fff)
        {
            ds.rot = srot->rot;
            ds.crx = srot->cx;
            ds.cry = srot->cy;
        }
        else
        {
            ds.att |= srot->cy;
        }
    }

    if (sscl != NULL)
    {
        ds.scw = sscl->sw / 100.0f;
        ds.sch = sscl->sh / 100.0f;
        ds.csx = sscl->cx;
        ds.csy = sscl->cy;
    }

    DispSprD(&ds);
}

void TestPk2DataSou(long long sendtexaddr)
{
    static int ttest_count = 0;
    SPRT_DAT ssd;

    if (L1_PRESSED() == 1)
    {
        ttest_count++;
    }

    if (L2_PRESSED() == 1)
    {
        ttest_count--;
    }

    ssd.tex0 = spr_dat[REL_NAME_WAKU].tex0;

    ssd.u = 1;
    ssd.v = 1;

    ssd.w = 680;
    ssd.h = 512;

    ssd.x = 0;
    ssd.y = 0;

    ssd.pri = 0;

    SimpleDispSprtDS(&ssd, (u_int)sendtexaddr, ttest_count, NULL, NULL, 0x64);
}

bool DrawChineseMenuCaption(u_short label, int x, int y, u_char alpha, int priority)
{
    if (!MikuPan_IsJapaneseGameData() || !MikuPanFonts::UsesChineseGlyphGrid()
        || label < MNU_GRB_CAP_MENU || label > MNU_GRB_CAP_PROTECT)
        return false;

    // Glyph codes from the Simplified Chinese SLPS-25074 font atlas.
    static constexpr u_char labels[][5] = {
        {0xf2, 0xbe, 0xf1, 0xd4, 0xff}, // 菜单
        {0xf2, 0xfe, 0xf0, 0x32, 0xff}, // 移动
        {0xf1, 0x72, 0xf0, 0x1d, 0xff}, // 返回
        {0xb0, 0x82, 0xff},             // 使用
        {0xf0, 0xaf, 0xf0, 0xd5, 0xff}, // 选择
        {0x6c, 0x59, 0xf3, 0x12, 0xff}, // 下一页
        {0x83, 0x8f, 0xff},             // 放大
        {0xf0, 0x75, 0xf0, 0xdf, 0xff}, // 保护
    };
    static_assert(std::size(labels) == MNU_GRB_CAP_PROTECT - MNU_GRB_CAP_MENU + 1);
    u_char text[sizeof(labels[0])];
    memcpy(text, labels[label - MNU_GRB_CAP_MENU], sizeof(text));
    STR_DAT style{text, x, y, 0, 0x80, 0x80, 0x80, alpha, priority};
    DISP_STR draw;
    CopyStrDToStr(&draw, &style);
    SetMessageV2(&draw);
    return true;
}

void DispCaption(int no, u_char alp)
{
    int i;
    u_int pri = 0xa000;
    SPRT_DAT ssd;
    DISP_SPRT ds;
    CAPTION_DATA_SUB *cdsp;
    CAPTION_DATA *cdp;
    CAPTION_LIST *clp;
    DISP_SQAR dq;
    SQAR_DAT sq = {
        .w = 100,
        .h = 100,
        .x = 0,
        .y = 0,
        .pri = 0,
        .r = 0,
        .g = 0,
        .b = 0,
        .alpha = 0x80,
    };

    clp = &caption_list[no];
    cdp = &caption_data[clp->no];

    if (clp->pnl != 0)
    {
        CopySqrDToSqr(&dq, &sq);

        dq.x[0] = clp->x;
        dq.x[2] = clp->x;

        dq.y[0] = clp->y;
        dq.y[1] = clp->y;

        dq.pri = pri;
        dq.z = 0xfffffff - pri;

        dq.x[1] = clp->x + cdp->w;
        dq.x[3] = clp->x + cdp->w;

        dq.y[2] = clp->y + cdp->h;
        dq.y[3] = clp->y + cdp->h;

        dq.zbuf = SCE_GS_SET_ZBUF_1(0x8c, SCE_GS_PSMCT24, 1);

        dq.alpha = alp * 2 / 3;

        DispSqrD(&dq);
    }

    for (i = 0; i < 4 && cdp->cds[i].str != 0; i++)
    {
        cdsp = &cdp->cds[i];
        DrawButtonTexNZ(0xa000, cdsp->mark, clp->x + cdsp->x, clp->y + cdsp->y + 1, alp);
        if (DrawChineseMenuCaption(cdsp->str, clp->x + cdsp->x + 27,
                                   clp->y + cdsp->y + 4, alp, pri))
            continue;

        ssd = spr_dat[cdsp->str];

        CopySprDToSpr(&ds, &ssd);

        ds.pri = pri;
        ds.z = 0xfffffff - pri;

        ds.zbuf = SCE_GS_SET_ZBUF_1(0x8c, SCE_GS_PSMCT24, 1);

        ds.alpha = alp;

        ds.x = clp->x + cdsp->x + 24;
        ds.y = clp->y + cdsp->y;

        DispSprD(&ds);

    }
}

enum NAME_PLATE_RABEL NAME_PLATE_RABEL = SAKKA;
enum PARENT_RABEL PARENT_RABEL = SAKKA_PRT;
enum REL_DIRECTION REL_DIRECTION = R_UP;
enum REL_ALPB REL_ALPB = R_A;
