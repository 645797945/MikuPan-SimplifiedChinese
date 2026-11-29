#include "common.h"
#include "typedefs.h"
#include "enums.h"
#include "message.h"
#include "message_prompts.h"

#include "tim2_new.h"
#include "mikupan/mikupan_memory.h"
#include "mikupan/io/mikupan_controller.h"
#include "mikupan/rendering/mikupan_font_textures.h"

#include <algorithm>
#include <cmath>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ee/eestruct.h"

#include "graphics/graph2d/effect.h"
#include "graphics/graph2d/effect_sub.h"
#include "graphics/graph2d/tim2.h"
#include "ingame/plyr/plyr_ctl.h"
#include "main/glob.h"
#include "mc/mc_main.h"
#include "os/eeiop/eese.h"
#include "os/key_cnf.h"
#include "mikupan/rendering/mikupan_renderer.h"
#ifdef BUILD_EU_VERSION
#include "graphics/graph2d/subtitles.h"
#endif
#include "graphics/graph3d/sglib.h"

#include "data/ascii_font_tbl.h"  // u_char ascii_font_tbl[];
#include "data/ascii_font_tbl2.h" // u_char ascii_font_tbl2[];
#include "data/wbyte_font_tbl0.h" // int wbyte_font_tbl0[];
#include "data/wbyte_font_tbl1.h" // int wbyte_font_tbl1[];
#include "data/wbyte_font_tbl2.h" // int wbyte_font_tbl2[];
#include "data/wbyte_font_tbl3.h" // int wbyte_font_tbl3[];
#include "data/wbyte_font_tbl4.h" // int wbyte_font_tbl4[];
#include "data/wbyte_font_tbl5.h" // int wbyte_font_tbl5[];
#include "data/font_w_b0.h"       // static int font_w_b0[];
#ifdef BUILD_EU_VERSION
#include "data/font_w_b0_e.h"     // static int font_w_b0_e[];
#endif
#include "data/font_w_b1.h"       // static int font_w_b1[];
#include "data/font_w_b2.h"       // static int font_w_b2[];
#include "data/font_w_b3.h"       // static int font_w_b3[];
#include "data/font_w_b4.h"       // static int font_w_b4[];

#include "data/fntdat.h"          // SPRT_DAT fntdat[];
#include "data/mesbox.h"          // SPRT_DAT mesbox[];
#include "data/btntex.h"          // SPRT_DAT btntex[];
int *mes_ex_nums[] = { &mc_ctrl.port_mes };

static MES_DAT msdat;
static MESV22 mesv22;
static int message_font_bank = -1;
static int selected_font_texture_bank = -1;
static constexpr float message_screen_bottom = 448.0f;
static float lower_message_box_top = message_screen_bottom;

// The Chinese atlas keeps the first four rows of bank 1 at 24 pixels.
// Its Han character rows use 25 cells of 20 pixels, including banks 2-5.
static constexpr int chinese_cell_size = 20;
static constexpr int chinese_columns = 25;
static constexpr int chinese_draw_size = 18;
static constexpr int latin_cell_size = 24;
static constexpr int latin_columns = 21;
static constexpr int latin_rows = 4;
static constexpr int latin_glyphs = latin_columns * latin_rows;
static constexpr int voice_caption_laugh_glyph = 0xf5;
static constexpr int inline_prompt_width = 18;
static constexpr int inline_stick_width = inline_prompt_width * 4;

static void DrawInlinePrompt(InlinePromptGlyph glyph, u_int pri, float x, float y,
                             u_char alpha);

static bool IsInlinePrompt(int bank, int glyph)
{
    return bank == 6 && MikuPanFonts::UsesChineseGlyphGrid()
        && glyph >= static_cast<int>(InlinePromptGlyph::Menu)
        && glyph <= static_cast<int>(InlinePromptGlyph::FinderMove);
}

static bool IsChineseGlyph(int bank, int glyph)
{
    return MikuPanFonts::UsesChineseGlyphGrid()
        && (bank > 1 || (bank == 1 && glyph >= latin_glyphs));
}

static bool ResolveChineseGlyphCell(int bank, int& glyph, int& atlas_bank, int& atlas_y)
{
    constexpr int first_page_han = 8 * chinese_columns;
    constexpr int page_han = 12 * chinese_columns;
    const int number = bank == 1 ? glyph : 0xf0 + (bank - 2) * 256 + glyph;
    glyph = number - latin_glyphs;
    atlas_bank = 1;
    atlas_y = latin_rows * latin_cell_size;
    if (glyph >= first_page_han)
    {
        glyph -= first_page_han;
        atlas_bank = 2 + glyph / page_han;
        glyph %= page_han;
        atlas_y = 0;
    }
    return glyph >= 0 && atlas_bank < 6;
}

static int MessageGlyphWidth(int bank, int glyph)
{
    if (IsInlinePrompt(bank, glyph))
    {
        const auto prompt = static_cast<InlinePromptGlyph>(glyph);
        return prompt == InlinePromptGlyph::FinderAim || prompt == InlinePromptGlyph::FinderMove
            ? inline_stick_width : inline_prompt_width;
    }

    if (IsChineseGlyph(bank, glyph))
    {
        return chinese_draw_size;
    }

    const int *const widths[] = {
        font_w_b0, font_w_b1, font_w_b2, font_w_b3, font_w_b4
    };
    return glyph >= 0 && glyph < 210 ? widths[bank - 1][glyph] : latin_cell_size;
}

void DrawNativeVoiceCaptionLine(const char* line, float y)
{
    struct Glyph
    {
        MikuPan_Rect source;
        MikuPan_Rect target;
        MikuPan_TextureInfo* texture;
    };
    Glyph glyphs[64];
    int count = 0;
    float width = 0;
    const auto add_glyph = [&](int atlas_bank, MikuPan_Rect source, MikuPan_Rect target) {
        MikuPan_SetFontTexture(atlas_bank);
        glyphs[count++] = {source, target, MikuPan_GetCurrentFontTexture()};
    };
    const auto* text = reinterpret_cast<const u_char*>(line);
    for (int column = 0; *text != 0xff && column < 32; ++column)
    {
        int glyph = *text++;
        if (glyph == voice_caption_laugh_glyph)
        {
            // The translated Japanese disc has no 笑 cell. Join the upper
            // strokes of 竹 and the lower shape of 天 from its Chinese atlas.
            add_glyph(4, {320, 122, 20, 11}, {width + 1, y + 1, 16, 7});
            add_glyph(2, {400, 62, 20, 17}, {width + 1, y + 7, 16, 11});
            width += chinese_draw_size;
            continue;
        }
        int bank = 1;
        if (glyph >= 0xf0 && glyph <= 0xf4)
        {
            bank = 2 + glyph - 0xf0;
            glyph = *text++;
        }
        const int advance = MessageGlyphWidth(bank, glyph);
        const bool chinese = IsChineseGlyph(bank, glyph);
        int atlas_bank = bank;
        int atlas_y = 0;
        if (chinese && !ResolveChineseGlyphCell(bank, glyph, atlas_bank, atlas_y))
            return;

        const int cell = chinese ? chinese_cell_size : latin_cell_size;
        const int columns = chinese ? chinese_columns : latin_columns;
        const float size = chinese ? chinese_draw_size : latin_cell_size;
        add_glyph(atlas_bank,
            {float(glyph % columns * cell), float(atlas_y + glyph / columns * cell),
                float(cell), float(cell)},
            {width, y, size, size});
        width += advance;
    }
    const float center = 320.0f - width / 2;
    const auto draw = [&](float dx, float dy, u_char color) {
        for (int i = 0; i < count; ++i)
        {
            const auto& glyph = glyphs[i];
            if (!glyph.texture)
                continue;
            auto target = glyph.target;
            target.x += center + dx;
            target.y += dy;
            MikuPan_RenderSprite(glyph.source, target, color, color, color, 0x80, glyph.texture);
        }
    };
    draw(2, 3, 0);
    draw(-1.5f, 0, 0);
    draw(1.5f, 0, 0);
    draw(0, -1.5f, 0);
    draw(0, 1.5f, 0);
    draw(0, 0, 0xff);
}

float GetLowerMessageBoxTop()
{
    return lower_message_box_top;
}

static void NoteMessageBox(float top, float bottom)
{
    if (sys_wrk.game_mode == GAME_MODE_INGAME && bottom > 320.0f)
        lower_message_box_top = std::min(lower_message_box_top, top);
}

static void SetMesFrame2(int pri, float bx, float by, float sw, float sh);
static void SetFontPacketHeader(int n, int type, u_char alp);
static void SetFont(int pri, int type, int no, int x, int y, u_char r, u_char g, u_char b, u_char a);
static void FontInit();
#ifdef BUILD_EU_VERSION
static void SetFontTex(int path, int flg, int bank, bool encoded_bank = true);
static void SetFontEnv(int path);
static void SetFontPat(int path, int pri, int fn, int x, int y, int fw, u_char r, u_char g, u_char b, u_char a);
#else
static void SetFontTex(int flg, int bank, bool encoded_bank = true);
static void SetFontEnv();
static void SetFontPat(int pri, int fn, int x, int y, int fw, u_char r, u_char g, u_char b, u_char a);
static void SetUnderLine(int sw, int pri, int x, int y, int fw, u_char r, u_char g, u_char b, u_char a);
#endif
static void PacketEnd();
static void MesKeyCheck();
static void MikuPan_MessageChoiceMouseInput(int *cursor, int count,
                                              const int *x, const int *y,
                                              const int *width);

#define PI 3.1415927f


static void MikuPan_MessageChoiceMouseInput(int *cursor, int count,
                                              const int *x, const int *y,
                                              const int *width)
{
    if (cursor == NULL || count <= 0 || x == NULL || y == NULL || width == NULL)
    {
        return;
    }

    MikuPan_LegacyMouseState mouse;
    if (!MikuPan_LegacyMouseGetState(&mouse))
    {
        return;
    }

    for (int i = 0; i < count; i++)
    {
        const float hit_width = width[i] > 16 ? (float)width[i] : 16.0f;
        if (!MikuPan_LegacyMouseHit((float)x[i], (float)y[i], hit_width, 28.0f))
        {
            continue;
        }

        if (mouse.moved && *cursor != i)
        {
            *cursor = i;
            SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 1);
        }
        if (mouse.left_pressed)
        {
            *cursor = i;
            MikuPan_QueueLegacyControllerButton(MIKUPAN_CONTROLLER_CROSS);
        }
        break;
    }

    if (mouse.right_pressed)
    {
        MikuPan_QueueLegacyControllerButton(MIKUPAN_CONTROLLER_TRIANGLE);
    }
}

#define SCR_WIDTH 640
#define SCR_HEIGHT 224

#define SCR_WIDTH_HALF (int)(SCR_WIDTH / 2)

void InitMessage()
{
    FontInit();
    save_mes_addr = 0;
    mesv22 = {};
}

void InitMessageEF()
{
    lower_message_box_top = message_screen_bottom;
    if (mesv22.pass != 0)
    {
        mesv22.pass = 0;
        mesv22.pass_flg = 1;
    }
    else
    {
        mesv22.pass_flg = 0;
    }

#ifdef BUILD_EU_VERSION
    if (msdat.bx_pass_st == 1 && msdat.bx_pass == 0)
    {
        msdat.bx_pass_st = 0;
    }

    msdat.bx_pass_old = msdat.bx_pass;
    msdat.bx_pass = 0;
#endif
}

void SetMessageDirect(uint64_t addr, int pri, int fn, int x, int y, u_char r, u_char g, u_char b)
{
    static DISP_STR ds;
    STR_DAT sd = {
        .str = NULL,
        .pos_x = 0,
        .pos_y = 0,
        .type = 1,
        .r = 0xFF,
        .g = 0xFF,
        .b = 0xFF,
        .alpha = 0x80,
        .pri = 0,
    };

    CopyStrDToStr(&ds, &sd);

    ds.pri = (u_char)pri * 4096;
    ds.str = (u_char *)addr;
    ds.pos_x = x;
    ds.pos_y = y;
    ds.r = r;
    ds.g = g;
    ds.b = b;

    SetMessageV2(&ds);
}

void SetMessageAddr(uint64_t addr)
{
    save_mes_addr = (u_char *)addr;
    SetMessageV3(save_mes_addr, 0x64000);
}

int SetMessage()
{
    SetMessageV3(save_mes_addr, 0x64000);
    return MesStatusCheck();
}

void MessageWaitOff()
{
    return;
}

static void SetMesFrame2(int pri, float bx, float by, float sw, float sh)
{
    float xx;
    float yy;

    xx = bx - 320.0f;
    yy = by - 224.0f;
    NoteMessageBox(by, by + sh + 35.0f);

    SetSquareS(pri, xx       , yy       , xx + sw + 14.0f, yy + sh + 35.0f, 0x00, 0x00, 0x00, 0x80);
    SetSquareS(pri, xx + 1.0f, yy + 1.0f, xx + sw + 13.0f, yy + sh + 33.0f, 0x40, 0x40, 0x40, 0x80);
    SetSquareS(pri, xx + 3.0f, yy + 3.0f, xx + sw + 11.0f, yy + sh + 31.0f, 0x80, 0x80, 0x80, 0x80);
    SetSquareS(pri, xx + 5.0f, yy + 5.0f, xx + sw +  9.0f, yy + sh + 29.0f, 0x40, 0x40, 0x40, 0x80);
    SetSquareS(pri, xx + 7.0f, yy + 7.0f, xx + sw +  7.0f, yy + sh + 27.0f, 0x00, 0x00, 0x00, 0x80);

    SetSquareS(pri, xx                    , yy                    , xx +       4.0f, yy +       4.0f, 0x00, 0x00, 0x00, 0x80);
    SetSquareS(pri, xx                    , yy + sh + 35.0f - 4.0f, xx +       4.0f, yy + sh + 35.0f, 0x00, 0x00, 0x00, 0x80);
    SetSquareS(pri, xx + sw + 14.0f - 4.0f, yy                    , xx + sw + 14.0f, yy +       4.0f, 0x00, 0x00, 0x00, 0x80);
    SetSquareS(pri, xx + sw + 14.0f - 4.0f, yy + sh + 35.0f - 4.0f, xx + sw + 14.0f, yy + sh + 35.0f, 0x00, 0x00, 0x00, 0x80);
}

void SetMesFrame(int pri, int type, float bx, float by, float sw, float sh)
{
    switch (type)
    {
        case 0:
            // do nothing
        break;
        case 1:
            SetMesFrame2(pri,bx,by,sw,sh);
        break;
    }
}

void SetInteger(float x, float y, int num)
{
    SetInteger2(0, x, y, 0, 0x80, 0x80, 0x80, num);
}

void SetInteger2(int pri, float x, float y, int type, u_char r, u_char g, u_char b, int num)
{
    char cwo[16];

    sprintf(cwo, "%5d", num);

    SetASCIIString2(pri, x, y, type, r, g, b, cwo);
}

void SetInteger3(int pri, float x, float y, int type, u_char r, u_char g, u_char b, u_char a, int num)
{
    char cwo[16];

    sprintf(cwo, "%d", num);

    SetASCIIString3(pri, x, y, type, r, g, b, a, cwo);
}

void SetASCIIString(float x, float y, char *str)
{
    SetASCIIString3(0, x, y, 0, 0x80, 0x80, 0x80, 0x80, str);
}

void SetASCIIString2(int pri, float x, float y, int type, u_char r, u_char g, u_char b, char *str)
{
    SetASCIIString3(pri, x, y, type, r, g, b, 0x80, str);
}

void SetASCIIString3(int pri, float x, float y, int type, u_char r, u_char g, u_char b, u_char a, char *str)
{
    int i;
    int n;
    int code;
    u_char c1;
    u_char c2;
    int w[2] = {24, 12};
    u_char *tbl;
    int ft;
    int offset;
    int xoff;

    i = 0;
    n = 0;
    xoff = 0;

    if (type & 1)
    {
        ft = 0;
    }
    else
    {
        ft = 1;
    }

    draw_mpri[nmdpri][0] = pri > 0 ? pri : 0x1000;
    draw_mpri[nmdpri][1] = nmdpkt;
    nmdpri++;

    while (str[i] != 0)
    {
        c2 = str[i+1];

        if (c2 == 0xde || c2 == 0xdf)
        {
            i++;
        }

        i++;
        n++;
    }

    SetFontPacketHeader(n, ft, 0x7f);

    i = 0;

    while (str[i] != 0)
    {
        c1 = str[i];
        c2 = str[i+1];

        if (c2 == 0xde)
        {
            if (c1 >= 0xb3 && c1 <= 0xce)
            {
                code = c1 + 11;
            }
            else
            {
                code = c1 - 32;
            }

            i++;
        }
        else if (c2 == 0xdf)
        {

            if (c1 >= 0xca && c1 <= 0xce)
            {
                code =  c1 + 16;
            }
            else
            {
                code = c1 - 32;
            }

            i++;
        }
        else
        {
            if (c1 >= 0x20 && c1 <= 0xdd)
            {
                code = c1 - 32;
            }
            else
            {
                code = 0;
            }
        }

        tbl = type & 1 ? ascii_font_tbl2 : ascii_font_tbl;

        offset = (type & 2) == 0 ? 0 : 10;

        SetFont(pri, type, tbl[code] + offset, x + xoff, y, r, g, b, a);

#if BUILD_EU_VERSION
        if (sys_wrk.language == 0)
        {
            if ((type & 1) == 0)
            {
                xoff += font_w_b0_e[tbl[code] + offset];
            }
            else
            {
                xoff += 12;
            }
        }
        else
        {
            if ((type & 1) == 0)
            {
                xoff += font_w_b0[tbl[code] + offset];
            }
            else
            {
                xoff += 12;
            }
        }
#else
        if ((type & 1) == 0)
        {
            xoff += font_w_b0[tbl[code] + offset];
        }
        else
        {
            xoff += 12;
        }
#endif

        i++;
    }
}

void SetWString2(int pri, float x, float y, u_char r, u_char g, u_char b, char *str)
{
    int i = 0;
    int n = 0;
    int code;
    int dc;
    int type;
    int font_code[2][16] = {
        {
            33089, 33096, 33359, 33375, 33376, 33401, 33409, 33434,
            33439, 33521, 33600, 33684, 33115, 33118, 33129, 33130,
        },
        {
            41378, 41385, 41904, 41913, 41921, 41946, 41953, 41978,
            42145, 42227, 42401, 42484, 41404, 41407, 41418, 41419
        },
    };

    draw_mpri[nmdpri][0] = pri;
    draw_mpri[nmdpri++][1] = nmdpkt;

    SetFontPacketHeader(strlen(str) * 0.5, 1, 0x7f);

    while(str[i] != 0)
    {
        dc = (u_char)str[i] << 8 | (u_char)str[i+1];

        if ((dc & 0xf000) == 0x8000)
        {
            type = 0;
        }
        else if ((dc & 0xf000) == (0x8000 | 0x2000))
        {
            type = 1;
        }
        else
        {
            type = 0;
        }

        if (font_code[type][0] <= dc && font_code[type][1] >= dc)
        {
            code = wbyte_font_tbl0[dc - font_code[type][0]];
        }

        if (font_code[type][2] <= dc && font_code[type][3] >= dc)
        {
            code = wbyte_font_tbl1[dc - font_code[type][2]];
        }

        if (font_code[type][4] <= dc && font_code[type][5] >= dc)
        {
            code = wbyte_font_tbl2[dc - font_code[type][4]];
        }

        if (font_code[type][6] <= dc && font_code[type][7] >= dc)
        {
            code = wbyte_font_tbl3[dc - font_code[type][6]];
        }

        if (font_code[type][8] <= dc && font_code[type][9] >= dc)
        {
            code = wbyte_font_tbl4[dc - font_code[type][8]];
        }

        if (font_code[type][10] <= dc && font_code[type][11] >= dc)
        {
            code = wbyte_font_tbl5[dc - font_code[type][10]];
        }

        if (dc == font_code[type][12])
        {
            code = 0xe2;
        }

        if (dc == font_code[type][13])
        {
            code = 0xe4;
        }

        if (dc == font_code[type][14])
        {
            code = 0xe0;
        }

        if (dc == font_code[type][15])
        {
            code = 0xe1;
        }

        SetFont(pri, 0, code, x + n * 24, y, r, g, b, 0x80);

        i += 2;
        n += 1;
    }
}

void SetString(float x, float y, char *fmt, ...)
{
    va_list ap;
    int i;
    int n;
    int flag;
    int len;
    char cw;
    char cwo[256];
    char str[256];
    char *buf;

    va_start(ap, fmt);

    buf = str;
    str[0] = '\0';

    while (*fmt != '\0')
    {
        if (*fmt == '%')
        {
            fmt++;
            cw = *fmt;
            n = -1;
            flag = 0;

            while (!flag)
            {
                switch (cw)
                {
                case 's':
                    sprintf(cwo, "%s", va_arg(ap, char *));
                    len = strlen(cwo);
                    if (len < n)
                    {
                        for (i = 0; i < n - len; i++)
                        {
                            *buf++= '+';
                        }
                    }
                    for (i = 0; i < strlen(cwo); i++)
                    {
                        *buf++ = cwo[i];
                    }
                    fmt++;
                    flag = 1;
                break;
                case 'd':
                    sprintf(cwo, "%d", va_arg(ap, int));
                    len = strlen(cwo);
                    if (len < n)
                    {
                        for (i = 0; i < n - len; i++)
                        {
                            *buf++ = '+';
                        }
                    }
                    for (i = 0; i < strlen(cwo); i++)
                    {
                        *buf++ = cwo[i];
                    }
                    fmt++;
                    flag = 1;
                break;
                case 'c':
                    sprintf(cwo, "%c", va_arg(ap, int));
                    len = strlen(cwo);
                    if (len < n)
                    {
                        for (i = 0; i < n - len; i++)
                        {
                            *buf++= '+';
                        }
                    }
                    for (i = 0; i < strlen(cwo); i++)
                    {
                        *buf++ = cwo[i];
                    }
                    fmt++;
                    flag = 1;
                break;
                case '%':
                    *buf++ = '%';
                    fmt++;
                    flag = 1;
                break;
                default:
                    // 0x30-0x39 are the ASCII values for 0-9
                    fmt++;
                    len = (cw - 0x30);
                    if ((len & 0xff) < 10U)
                    {
                        cw = *fmt;
                        n = len;
                        while (cw - 0x30U < 10)
                        {
                            fmt++;
                            n = n * 10 + cw - 0x30;
                            cw = *fmt;
                        }
                    }
                break;
                }
            }
        }
        else
        {
            *buf++ = *fmt++;
        }
    }

    va_end(ap);

    *buf = '\0';
    SetASCIIString(x, y, str);
}

void SetString2(int pri, float x, float y, int type, u_char r, u_char g, u_char b, char *fmt, ...)
{
    va_list ap;
    int i;
    int n;
    int flag;
    int len;
    char cw;
    char cwo[256];
    char str[256];
    char *buf;

    va_start(ap, fmt);

    buf = str;
    str[0] = '\0';

    while (*fmt != '\0')
    {
        if (*fmt == '%')
        {
            fmt++;
            cw = *fmt;
            n = -1;
            flag = 0;

            while (!flag)
            {
                switch (cw)
                {
                case 's':
                    sprintf(cwo, "%s", va_arg(ap, char *));
                    len = strlen(cwo);
                    if (len < n)
                    {
                        for (i = 0; i < n - len; i++)
                        {
                            *buf++= ' ';
                        }
                    }
                    for (i = 0; i < strlen(cwo); i++)
                    {
                        *buf++ = cwo[i];
                    }
                    fmt++;
                    flag = 1;
                break;
                case 'd':
                    sprintf(cwo, "%d", va_arg(ap, int));
                    len = strlen(cwo);
                    if (len < n)
                    {
                        for (i = 0; i < n - len; i++)
                        {
                            *buf++ = ' ';
                        }
                    }
                    for (i = 0; i < strlen(cwo); i++)
                    {
                        *buf++ = cwo[i];
                    }
                    fmt++;
                    flag = 1;
                break;
                case 'c':
                    sprintf(cwo, "%c", va_arg(ap, int));
                    len = strlen(cwo);
                    if (len < n)
                    {
                        for (i = 0; i < n - len; i++)
                        {
                            *buf++= ' ';
                        }
                    }
                    for (i = 0; i < strlen(cwo); i++)
                    {
                        *buf++ = cwo[i];
                    }
                    fmt++;
                    flag = 1;
                break;
                case '%':
                    *buf++ = '%';
                    fmt++;
                    flag = 1;
                break;
                default:
                    // 0x30-0x39 are the ASCII values for 0-9
                    fmt++;
                    len = (cw - 0x30);
                    if ((len & 0xff) < 10U)
                    {
                        cw = *fmt;
                        n = len;
                        while (cw - 0x30U < 10)
                        {
                            fmt++;
                            n = n * 10 + cw - 0x30;
                            cw = *fmt;
                        }
                    }
                break;
                }
            }
        }
        else
        {
            *buf++ = *fmt++;
        }
    }

    va_end(ap);

    *buf = '\0';
    SetASCIIString2(pri, x, y, type, r, g, b, str);
}

static void SetFontPacketHeader(int n, int type, u_char alp)
{
    sceGsTex0 Load;
    sceGsTex0 Change;
    int psm;

    psm = ((sceGsTex0 *)&fntdat[type].tex0)->PSM;
    if (psm == 20)
    {
        Load = *(sceGsTex0 *)&fntdat[type].tex0;
        Load.PSM = SCE_GS_PSMT8;
        Load.CSA = 0;
        Load.CLD = 1;
        Change = *(sceGsTex0 *)&fntdat[type].tex0;
        Change.CSA = 0;
        Change.CLD = 0;
    }

    MikuPan_SetFontTexture(type);

    mpbuf[nmdpkt].ul128 = u_long128_from_u64(0);

    mpbuf[nmdpkt++].ui32[0] = (DMAend | 10) + n * 5;

    mpbuf[nmdpkt].ul64[0] = SCE_GIF_SET_TAG(8, SCE_GS_TRUE, SCE_GS_FALSE, 0, SCE_GIF_PACKED, 1);
    mpbuf[nmdpkt++].ul64[1] = SCE_GIF_PACKED_AD;

    mpbuf[nmdpkt].ul64[0] = 0;
    mpbuf[nmdpkt++].ul64[1] = SCE_GS_TEXFLUSH;

    if (psm == 20)
    {
        mpbuf[nmdpkt].ul64[0] = *(unsigned long long *)&Load;
        mpbuf[nmdpkt++].ul64[1] = SCE_GS_TEX0_1;

        mpbuf[nmdpkt].ul64[0] = *(unsigned long long *)&Change;
        mpbuf[nmdpkt++].ul64[1] = SCE_GS_TEX0_1;
    }
    else
    {
        mpbuf[nmdpkt].ul64[0] = fntdat[type].tex0;
        mpbuf[nmdpkt++].ul64[1] = SCE_GS_TEX0_1;

        mpbuf[nmdpkt].ul64[0] = 0;
        mpbuf[nmdpkt++].ul64[1] = SCE_GS_NOP;
    }

    mpbuf[nmdpkt].ul64[0] = SCE_GS_SET_TEX1_1(0, 0, SCE_GS_LINEAR, SCE_GS_LINEAR_MIPMAP_NEAREST, 0, 0, 0);
    mpbuf[nmdpkt++].ul64[1] = SCE_GS_TEX1_1;

    mpbuf[nmdpkt].ul64[0] = SCE_GS_SET_ALPHA_1(SCE_GS_ALPHA_CS, SCE_GS_ALPHA_CD, SCE_GS_ALPHA_AS, SCE_GS_ALPHA_CD, alp);
    mpbuf[nmdpkt++].ul64[1] = SCE_GS_ALPHA_1;

    mpbuf[nmdpkt].ul64[0] = SCE_GS_SET_CLAMP_1(SCE_GS_REPEAT, SCE_GS_REPEAT, 0, 0, 0, 0);
    mpbuf[nmdpkt++].ul64[1] = SCE_GS_CLAMP_1;

    mpbuf[nmdpkt].ul64[0] = SCE_GS_SET_TEST_1(1, SCE_GS_ALPHA_GREATER, 0, SCE_GS_AFAIL_KEEP, 0, 0, 1, SCE_GS_DEPTH_GEQUAL);
    mpbuf[nmdpkt++].ul64[1] = SCE_GS_TEST_1;

    mpbuf[nmdpkt].ul64[0] = SCE_GS_SET_ZBUF_1(0x8c, SCE_GS_PSMCT24, 0);
    mpbuf[nmdpkt++].ul64[1] = SCE_GS_ZBUF_1;

    mpbuf[nmdpkt].ul64[0] = SCE_GIF_SET_TAG(n, SCE_GS_TRUE, SCE_GS_TRUE, SCE_GS_SET_PRIM(SCE_GS_PRIM_SPRITE, 0, 1, 0, 1, 0, 1, 0, 0), SCE_GIF_PACKED, 5);
    mpbuf[nmdpkt++].ul64[1] = 0 \
        | SCE_GS_RGBAQ << (4 * 0)
        | SCE_GS_UV    << (4 * 1)
        | SCE_GS_XYZF2 << (4 * 2)
        | SCE_GS_UV    << (4 * 3)
        | SCE_GS_XYZF2 << (4 * 4);
}

static void SetFont(int pri, int type, int no, int x, int y, u_char r, u_char g, u_char b, u_char a)
{
    unsigned int tw1;
    unsigned int th1;
    unsigned int tw2;
    unsigned int th2;
    int px2;
    int py2;
    int Font_W;
    int Font_H;
    int Num_W;
    int div;
    int off_w;
    int off_ht;
    int off_hd;
    int dx;
    int dy;
    int dw;
    int dh;
    int z;
    int ft = 0;

    if (type & 1)
    {
        Font_W = 12;
        Font_H = 14;
        Num_W = 42;
        off_w = 8;
        off_ht = 0;
        off_hd = -1;
        ft = 0;
    }
    else
    {
        Font_W = 24;
        Font_H = 24;
        Num_W = 21;
        off_w = 0;
        off_ht = 0;
        off_hd = 0;
        ft = 1;
    }

    div = g_bInterlace ? 2 : 1;

    z = pri > 0 ? 0xfffffff - pri : 0xfffefff;

    dx = x /* + 1728 */;
    dx *= 16;

    dw = Font_W;
    dw *= 16;

    dy = y / div /* + 2048 */;
    dy -= 448 / (div * 2);
    dy *= 16;

    dh = Font_H / div + 1;
    dh *= 16;

    px2 = dx + dw;
    py2 = dy + dh;

    tw1 = ((no % Num_W) * Font_W + off_w);              //tw1 *= 16;
    th1 = ((no / Num_W) * Font_H + off_ht);             //th1 *= 16;
    tw2 = ((no % Num_W) * Font_W + Font_W + off_w);     //tw2 *= 16;
    th2 = ((no / Num_W) * Font_H + Font_H + off_hd);    //th2 *= 16;

    DISP_SPRT s = {0};
    s.r = r;
    s.g = g;
    s.b = b;
    s.alpha = a;
    s.x = x;
    s.y = y;
    s.u = tw1;
    s.v = th1;
    s.w = Font_W;
    s.h = Font_H;
    s.z = z;

    MikuPan_Render2DMessage(&s, 1.0f);

    mpbuf[nmdpkt].ui32[0] = r;
    mpbuf[nmdpkt].ui32[1] = g;
    mpbuf[nmdpkt].ui32[2] = b;
    mpbuf[nmdpkt++].ui32[3] = a;

    mpbuf[nmdpkt].ui32[0] = tw1;
    mpbuf[nmdpkt].ui32[1] = th1;
    mpbuf[nmdpkt].ui32[2] = 0;
    mpbuf[nmdpkt++].ui32[3] = 0;

    mpbuf[nmdpkt].ui32[0] = dx;
    mpbuf[nmdpkt].ui32[1] = dy;
    mpbuf[nmdpkt].ui32[2] = z;
    mpbuf[nmdpkt++].ui32[3] = 0;

    mpbuf[nmdpkt].ui32[0] = tw2;
    mpbuf[nmdpkt].ui32[1] = th2;
    mpbuf[nmdpkt].ui32[2] = 0;
    mpbuf[nmdpkt++].ui32[3] = 0;

    mpbuf[nmdpkt].ui32[0] = px2;
    mpbuf[nmdpkt].ui32[1] = py2;
    mpbuf[nmdpkt].ui32[2] = z;
    mpbuf[nmdpkt++].ui32[3] = 0;
}

static void FontInit()
{
    msdat.pass = 0;

    msdat.bx = 0;
    msdat.by = 0;
    msdat.pri = 0;
    msdat.disptype = 0;

    msdat.stp = NULL;
    msdat.sta = 0x40;
    msdat.retst = 0;

    msdat.flg = 1;
    msdat.csr = 0;
    msdat.decide = 0;
    msdat.mes_is_end = 2;
    msdat.cnt = 0;

    msdat.r = 0xff;
    msdat.g = 0xff;
    msdat.b = 0xff;
    msdat.alp = 0x0;

    msdat.fntmcnt = 0;
    msdat.fntwait = 0;
    msdat.fntcnt = 0;
    msdat.selnum = 0;

#ifdef BUILD_EU_VERSION
    msdat.bx_pass = 0;
    msdat.bx_pass_old = 0;
    msdat.bx_pass_st = 0;
#endif
}

#ifdef BUILD_EU_VERSION
static void SetFontTex(int path, int flg, int bank, bool encoded_bank)
#else
static void SetFontTex(int flg, int bank, bool encoded_bank)
#endif
{
    sceGsTex0 tex0;

    if (encoded_bank)
    {
        message_font_bank = bank;
        if (flg != 0 && MikuPanFonts::UsesChineseGlyphGrid())
        {
            return;
        }
    }

    if (flg != 0 && bank == selected_font_texture_bank)
    {
        return;
    }

    MikuPan_SetFontTexture(bank);

    selected_font_texture_bank = bank;

    tex0 = *(sceGsTex0 *)&fntdat[bank].tex0;

#ifdef BUILD_EU_VERSION
    if (path == 1)
    {
        mpbuf[nmdpkt].ul128 = u_long128_from_u64(0);
        mpbuf[nmdpkt++].ui32[0] = DMAcnt | 4;
    }
#endif

    mpbuf[nmdpkt].ul64[0] = SCE_GIF_SET_TAG(3, SCE_GS_TRUE, SCE_GS_FALSE, 0, SCE_GIF_PACKED, 1);
    mpbuf[nmdpkt++].ul64[1] = SCE_GIF_PACKED_AD;

    mpbuf[nmdpkt].ul64[0] = 0;
    mpbuf[nmdpkt++].ul64[1] = SCE_GS_TEXFLUSH;

    if (tex0.PSM == 20)
    {
        sceGsTex0 _tex0 = tex0;
        _tex0.PSM = SCE_GS_PSMT8;
        _tex0.CSA = 0;
        _tex0.CLD = 1;
        mpbuf[nmdpkt].ul64[0] = *(u_long *)&_tex0;
        mpbuf[nmdpkt++].ul64[1] = SCE_GS_TEX0_1;

        _tex0 = tex0;
        _tex0.CSA = 0;
        _tex0.CLD = 0;
        mpbuf[nmdpkt].ul64[0] = *(u_long *)&_tex0;
        mpbuf[nmdpkt++].ul64[1] = SCE_GS_TEX0_1;
    }
    else
    {
        mpbuf[nmdpkt].ul64[0] = *(u_long *)&tex0;
        mpbuf[nmdpkt++].ul64[1] = SCE_GS_TEX0_1;

        mpbuf[nmdpkt].ul64[0] = 0;
        mpbuf[nmdpkt++].ul64[1] = SCE_GS_NOP;
    }
}

#ifdef BUILD_EU_VERSION
static void SetFontEnv(int path)
#else
static void SetFontEnv()
#endif
{
#ifdef BUILD_EU_VERSION
    if (path == 1)
    {
        mpbuf[nmdpkt].ul128 = u_long128_from_u64(0);
        mpbuf[nmdpkt++].ui32[0] = DMAcnt | 6;
    }
#endif

    mpbuf[nmdpkt].ul64[0] = SCE_GIF_SET_TAG(5, SCE_GS_TRUE, SCE_GS_FALSE, 0, SCE_GIF_PACKED, 1);
    mpbuf[nmdpkt++].ul64[1] = SCE_GIF_PACKED_AD;

    mpbuf[nmdpkt].ul64[0] = SCE_GS_SET_TEX1_1(1, 0, SCE_GS_LINEAR, SCE_GS_LINEAR_MIPMAP_LINEAR, 0, 0, 0);
    mpbuf[nmdpkt++].ul64[1] = SCE_GS_TEX1_1;

    mpbuf[nmdpkt].ul64[0] = SCE_GS_SET_ALPHA_1(SCE_GS_ALPHA_CS, SCE_GS_ALPHA_CD, SCE_GS_ALPHA_AS, SCE_GS_ALPHA_CD, 0x80);
    mpbuf[nmdpkt++].ul64[1] = SCE_GS_ALPHA_1;

    mpbuf[nmdpkt].ul64[0] = SCE_GS_SET_CLAMP_1(SCE_GS_REPEAT, SCE_GS_REPEAT, 0, 0, 0, 0);
    mpbuf[nmdpkt++].ul64[1] = SCE_GS_CLAMP_1;

    mpbuf[nmdpkt].ul64[0] = SCE_GS_SET_TEST_1(1, SCE_GS_ALPHA_GREATER, 0, SCE_GS_AFAIL_KEEP, 0, 0, 1, SCE_GS_DEPTH_GEQUAL);
    mpbuf[nmdpkt++].ul64[1] = SCE_GS_TEST_1;

#ifdef BUILD_EU_VERSION
    if (path == 1)
    {
        mpbuf[nmdpkt].ul64[0] = SCE_GS_SET_ZBUF_1(0x8c, SCE_GS_PSMCT24, 1);
    }
    else
    {
        mpbuf[nmdpkt].ul64[0] = SCE_GS_SET_ZBUF_1(0x8c, SCE_GS_PSMCT24, 0);
    }
#else
    mpbuf[nmdpkt].ul64[0] = SCE_GS_SET_ZBUF_1(0x8c, SCE_GS_PSMCT24, 0);
#endif
    mpbuf[nmdpkt++].ul64[1] = SCE_GS_ZBUF_1;
}

#ifdef BUILD_EU_VERSION
static void SetFontPat(int path, int pri, int fn, int x, int y, int fw, u_char r, u_char g, u_char b, u_char a)
#else
static void SetFontPat(int pri, int fn, int x, int y, int fw, u_char r, u_char g, u_char b, u_char a)
#endif
{
    if (IsInlinePrompt(message_font_bank, fn))
    {
        // Message panels use the late overlay queue, so keep the entire
        // inline prompt over the panel and draw its keycap before its label.
        MikuPan_BeginLate2DOverlayQueue();
        DrawInlinePrompt(static_cast<InlinePromptGlyph>(fn), pri, x, y, a);
        MikuPan_EndLate2DOverlayQueue();
        if (selected_font_texture_bank >= 0)
            MikuPan_SetFontTexture(selected_font_texture_bank);
        return;
    }

    int px2;
    int py2;
    u_int tw1;
    u_int th1;
    u_int tw2;
    u_int th2;
    u_int Font_W;
    u_int Num_W;
    int div;
    int dx;
    int dy;
    int dw;
    int dh;
    u_int z;

    int atlas_y = 0;
    const bool chinese = IsChineseGlyph(message_font_bank, fn);
    Font_W = latin_cell_size;
    Num_W = latin_columns;
    if (chinese)
    {
        Font_W = chinese_cell_size;
        Num_W = chinese_columns;

        int atlas_bank;
        if (!ResolveChineseGlyphCell(message_font_bank, fn, atlas_bank, atlas_y))
        {
            return;
        }
#ifdef BUILD_EU_VERSION
        SetFontTex(path, 1, atlas_bank, false);
#else
        SetFontTex(1, atlas_bank, false);
#endif
    }
    else if (MikuPanFonts::UsesChineseGlyphGrid())
    {
#ifdef BUILD_EU_VERSION
        SetFontTex(path, 1, message_font_bank, false);
#else
        SetFontTex(1, message_font_bank, false);
#endif
    }

    div = g_bInterlace ? 2 : 1;

    z = 0x0fffffff - pri;

    dx = (x + 0x6c0) * 16;
    dy = (((y - 0xe0) / div) + 0x800) * 16;
    dw = fw * 16;
    dh = ((chinese ? chinese_draw_size : Font_W) / div) * 16;

    px2 = dx + dw;
    py2 = dy + dh;

    tw1 = ((fn % Num_W) * Font_W)       * 16;
    th1 = (atlas_y + (fn / Num_W) * Font_W) * 16;
    tw2 = tw1 + (chinese ? Font_W : fw) * 16;
    th2 = th1 + Font_W * 16;


    DISP_SPRT dq = {0};

    dq.r = r;
    dq.g = g;
    dq.b = b;
    dq.alpha = a;
    dq.x = x;
    dq.y = y;
    dq.w = Font_W;
    dq.h = Font_W;
    dq.u = tw1/16;
    dq.v = th1/16;
    dq.z = z;

    const float scale = chinese ? float(chinese_draw_size) / chinese_cell_size : 1.0f;
    MikuPan_Render2DMessage(&dq, scale);

#ifdef BUILD_EU_VERSION
    if (path == 1)
    {
        mpbuf[nmdpkt].ul128 = u_long128_from_u64(0);
        mpbuf[nmdpkt++].ui32[0] = DMAcnt | 6;
    }
#endif

    mpbuf[nmdpkt].ul64[0] = SCE_GIF_SET_TAG(1, SCE_GS_TRUE, SCE_GS_TRUE, 342, SCE_GIF_PACKED, 5);
    mpbuf[nmdpkt++].ul64[1] = 0 \
            | SCE_GS_RGBAQ << (4 * 0)
            | SCE_GS_UV    << (4 * 1)
            | SCE_GS_XYZF2 << (4 * 2)
            | SCE_GS_UV    << (4 * 3)
            | SCE_GS_XYZF2 << (4 * 4);

    mpbuf[nmdpkt].ui32[0] = r;
    mpbuf[nmdpkt].ui32[1] = g;
    mpbuf[nmdpkt].ui32[2] = b;
    mpbuf[nmdpkt++].ui32[3] = a;

    mpbuf[nmdpkt].ui32[0] = tw1 + 8;
    mpbuf[nmdpkt].ui32[1] = th1 + 8;
    mpbuf[nmdpkt].ui32[2] = 0;
    mpbuf[nmdpkt++].ui32[3] = 0;

    mpbuf[nmdpkt].ui32[0] = dx + 8;
    mpbuf[nmdpkt].ui32[1] = dy + 8;
    mpbuf[nmdpkt].ui32[2] = z;
    mpbuf[nmdpkt++].ui32[3] = 0;

    mpbuf[nmdpkt].ui32[0] = tw2 - 8;
    mpbuf[nmdpkt].ui32[1] = th2 - 8;
    mpbuf[nmdpkt].ui32[2] = 0;
    mpbuf[nmdpkt++].ui32[3] = 0;

    mpbuf[nmdpkt].ui32[0] = px2 - 8;
    mpbuf[nmdpkt].ui32[1] = py2 - 8;
    mpbuf[nmdpkt].ui32[2] = z;
    mpbuf[nmdpkt++].ui32[3] = 0;
}

static void SetUnderLine(int sw, int pri, int x, int y, int fw, u_char r, u_char g, u_char b, u_char a)
{
    int px2;
    int py2;
    int div;
    int dx;
    int dy;
    int dw;
    int dh;
    u_int z;

    if (sw != 0)
    {
        div = g_bInterlace ? 2 : 1;

        dx = x + 0x6c0;
        dh = (y - 0xe0) / div + 0x800;
        dy = 24 / div + dh;
        dw = fw * 16;
        px2 = dx * 16 + dw;
        py2 = dy * 16 - 8;

        z = 0x0fffffff - pri;

        mpbuf[nmdpkt].ul64[0] = SCE_GIF_SET_TAG(1, SCE_GS_TRUE, SCE_GS_TRUE, 65, SCE_GIF_PACKED, 3);
        mpbuf[nmdpkt++].ul64[1] = 0 \
            | SCE_GS_RGBAQ << (4 * 0)
            | SCE_GS_XYZF2 << (4 * 1)
            | SCE_GS_XYZF2 << (4 * 2);

        mpbuf[nmdpkt].ui32[0] = r;
        mpbuf[nmdpkt].ui32[1] = g;
        mpbuf[nmdpkt].ui32[2] = b;
        mpbuf[nmdpkt++].ui32[3] = a;

        mpbuf[nmdpkt].ui32[0] = dx * 16;
        mpbuf[nmdpkt].ui32[1] = dy * 16 - 8;
        mpbuf[nmdpkt].ui32[2] = z;
        mpbuf[nmdpkt++].ui32[3] = 0;

        mpbuf[nmdpkt].ui32[0] = px2;
        mpbuf[nmdpkt].ui32[1] = py2;
        mpbuf[nmdpkt].ui32[2] = z;
        mpbuf[nmdpkt++].ui32[3] = 0;
    }
}

#ifdef BUILD_EU_VERSION
void MesPacketEnd()
#else
static void PacketEnd()
#endif
{
    mpbuf[nmdpkt].ul128 = u_long128_from_u64(0);

    mpbuf[nmdpkt++].ui32[0] = DMAend | 2;

    mpbuf[nmdpkt].ul64[0] = SCE_GIF_SET_TAG(1, SCE_GS_TRUE, SCE_GS_FALSE, 0, SCE_GIF_PACKED, 1);
    mpbuf[nmdpkt++].ul64[1] = SCE_GIF_PACKED_AD;

    mpbuf[nmdpkt].ul64[0] = 0;
    mpbuf[nmdpkt++].ul64[1] = SCE_GS_NOP;
}

void CopyStrDToStr(DISP_STR *s, STR_DAT *d)
{
    s->str = d->str;
    s->pos_x = d->pos_x;
    s->pos_y = d->pos_y;
    s->type = d->type;
    s->r = d->r;
    s->g = d->g;
    s->b = d->b;
    s->alpha = d->alpha;
    s->pri = d->pri;
    s->x_wide = 0;
    s->y_wide = 0;
    s->brnch_num = 0;
    s->csr = 0;
    s->st = 0;
}

int SetMessageV2_2(DISP_STR *s)
{
    u_char *c;
    u_char *cp;
    int i;
    int n;
    int m;
    int loop;
    int sflg;
    int npri;
    int nx;
    int ny;
    int nxw;
    int nyw;
    int px[32];
    int py[32];
    int pw[32];
    int selnum;
    u_char nr;
    u_char ng;
    u_char nb;
    u_char na;
    u_char nfn;
    u_char nfw;
    u_char nfh;
    char cwo[256];
    int line;
    int column;
    SQAR_DAT sq;
    DISP_SQAR dq;

    c = s->str;
    nxw = s->x_wide;
    nyw = s->y_wide;
    nr = s->r;
    ng = s->g;
    nb = s->b;
    na = s->alpha;
    npri = s->pri;
    nx = s->pos_x;
    ny = s->pos_y;

    if (c == 0 || c == (void*)0)
    {
        return 0;
    }

    selnum = 0;

    draw_mpri[nmdpri][0] = npri;
    draw_mpri[nmdpri][1] = nmdpkt++;

#ifdef BUILD_EU_VERSION
    SetFontTex(0, 0, 1);
    SetFontEnv(0);
#else
    SetFontTex(0, 1);
    SetFontEnv();
#endif

    loop = 1;
    sflg = 0;

    if ((mesv22.pass_flg == 0x0) || (mesv22.old_adr != c))
    {
        mesv22.cnt = 0;
        memset(mesv22.mes_alps, 0, sizeof(mesv22.mes_alps));
    }

    line = 0;
    column = 0;

    mesv22.old_adr = c;

    while (loop)
    {
        switch(*c)
        {
        case 0xf0:
        case 0xf1:
        case 0xf2:
        case 0xf3:
        case 0xf4:
        {
            const int bank = 2 + *c++ - 0xf0;
            if (bank == 6 && !MikuPanFonts::UsesChineseGlyphGrid())
            {
                break;
            }
            nfn = *c++;
            nfw = MessageGlyphWidth(bank, nfn);
#ifdef BUILD_EU_VERSION
            SetFontTex(0, 1, bank);
#else
            SetFontTex(1, bank);
#endif
            if (column <= mesv22.cnt - line)
            {
                mesv22.mes_alps[line][column] = mesv22.mes_alps[line][column] + 4 > 0x80 ? 0x80 : mesv22.mes_alps[line][column] + 4;
            }
#ifdef BUILD_EU_VERSION
            SetFontPat(0, npri, nfn, nx, ny, nfw, nr, ng, nb, mesv22.mes_alps[line][column] * na >> 7);
#else
            SetFontPat(npri, nfn, nx, ny, nfw, nr, ng, nb, mesv22.mes_alps[line][column] * na >> 7);
#endif
            nx += nfw + nxw;
            if (sflg != 0)
            {
                pw[selnum-1] += nfw + nxw;
            }
            column++;
        }
        break;
        case 0xf7:
            c++;
            nxw = *c++;
        break;
        case 0xf8:
            c++;
            nyw = *c++;
        break;
        case 0xf9:
            s->st |= 0x20;
            cp = c;
            c++;
            {
                u_char c1, c2;
                c1 = *++c;
                c2 = *++c;
                nx = c2 << 8 | c1;
            }
            c++;
            if (s->type != 0)
            {
                if (s->str != cp)
                {
                    nfh = 24;
                    ny += nfh + nyw;
                }
            }
            else
            {
                if ((s->str != cp) && (sflg == 0))
                {
                    nfh = 24;
                    ny += nfh + nyw;
                }
            }
            sflg = 1;
            px[selnum] = nx;
            py[selnum] = ny;
            pw[selnum] = 0;
            selnum++;
        break;
        case 0xfa:
            nx = s->pos_x;
            nfh = 24;
            ny += nyw + nfh;
            c++;
            column = 0;
            line++;
        break;
        case 0xfb:
            c++;
            m = *c++;
            sprintf(cwo, "%d", *mes_ex_nums[*c++]);
            i = 0;
            while (cwo[i] != '\0' && loop != 2)
            {
                nfn = m != 0 ? cwo[i] + 5 :  cwo[i] + 15;
#ifdef BUILD_EU_VERSION
                nfw = sys_wrk.language == 0 ? font_w_b0_e[nfn] : MessageGlyphWidth(1, nfn);
                SetFontTex(0, 1, 1);
#else
                nfw = MessageGlyphWidth(1, nfn);
                SetFontTex(1, 1);
#endif
                if (column <= mesv22.cnt - line)
                {
                    mesv22.mes_alps[line][column] = mesv22.mes_alps[line][column] + 4 > 0x80 ? 0x80 : mesv22.mes_alps[line][column] + 4;
                }
#ifdef BUILD_EU_VERSION
                SetFontPat(0, npri, nfn, nx, ny, nfw, nr, ng, nb, mesv22.mes_alps[line][column] * na >> 7);
#else
                SetFontPat(npri, nfn, nx, ny, nfw, nr, ng, nb, mesv22.mes_alps[line][column] * na >> 7);
#endif
                nx += nfw + nxw;
                if (sflg != 0)
                {
                    pw[selnum-1] += nfw + nxw;
                }
                i++;
            }
        break;
        case 0xfc:
            ++c;
        break;
        case 0xfd:
            nr = *++c;
            ng = *++c;
            nb = *++c;
            c++;
        break;
        case 0xfe:
            nx = s->pos_x;
            nfh = 24;
            ny += nyw + nfh;
            c++;
            column = 0;
            line++;
        break;
        case 0xff:
            loop = 0;
            s->st |= 0x40;
            c++;
            column = 0;
            line = 0;
        break;
        default:
            nfn = *c++;
#ifdef BUILD_EU_VERSION
            nfw = sys_wrk.language == 0 ? font_w_b0_e[nfn] : MessageGlyphWidth(1, nfn);
            SetFontTex(0, 1, 1);
#else
            nfw = MessageGlyphWidth(1, nfn);
            SetFontTex(1, 1);
#endif
            if (column <= mesv22.cnt - line)
            {
                mesv22.mes_alps[line][column] = mesv22.mes_alps[line][column] + 4 > 0x80 ? 0x80 : mesv22.mes_alps[line][column] + 4;
            }
#ifdef BUILD_EU_VERSION
            SetFontPat(0, npri, nfn, nx, ny, nfw, nr, ng, nb, mesv22.mes_alps[line][column] * na >> 7);
#else
            SetFontPat(npri, nfn, nx, ny, nfw, nr, ng, nb, mesv22.mes_alps[line][column] * na >> 7);
#endif
            nx += nfw + nxw;
            if (sflg != 0)
            {
                pw[selnum-1] += nfw + nxw;
            }
            column++;
        break;
        }
    }

    if (s->st & 0x20)
    {
        sq = SQAR_DAT{
            .w = 0x64,
            .h = 0x64,
            .x = 0,
            .y = 0,
            .pri = 0x4000,
            .r = 0x20,
            .g = 0x40,
            .b = 0x80,
            .alpha = 0x80,
        };

        if ((s->st & 0x80) == 0)
        {
            MikuPan_MessageChoiceMouseInput(&s->csr, selnum, px, py, pw);

            if (s->type != 0)
            {
                if (DPAD_UP_PRESSED() == 1)
                {
                    s->csr = s->csr > 0 ? s->csr - 1 : selnum - 1;
                }

                if (DPAD_DOWN_PRESSED() == 1)
                {
                    s->csr = s->csr >= selnum - 1 ? 0 : s->csr + 1;
                }
            }
            else
            {
                if (DPAD_LEFT_PRESSED() == 1)
                {
                    s->csr = s->csr > 0 ? s->csr - 1 : selnum - 1;
                }

                if (DPAD_RIGHT_PRESSED() == 1)
                {
                    s->csr = s->csr >= selnum - 1 ? 0 : s->csr + 1;
                }
            }

            if (CROSS_PRESSED() == 1)
            {
                s->st = s->st ^ 0x20 | 0x80;
            }
        }

        CopySqrDToSqr(&dq, &sq);

        n = s->csr;

        dq.x[1] = px[n] + dq.x[1] - dq.x[0];
        dq.x[0] = px[n];
        dq.x[3] = px[n] + dq.x[3] - dq.x[2];
        dq.x[2] = px[n];
        dq.y[2] = py[n] + dq.y[2] - dq.y[0];
        dq.y[3] = py[n] + dq.y[3] - dq.y[1];
        dq.y[0] = py[n];
        dq.y[1] = py[n];
        dq.x[1] = dq.x[0] + pw[n];
        dq.x[3] = dq.x[2] + pw[n];
        dq.y[2] = dq.y[0] + 24;
        dq.y[3] = dq.y[1] + 24;

        dq.alpha = 0x40;
        {
            int i;
            for (i = 0; i < 4; i++)
            {
                dq.r[i] = 0x20;
                dq.g[i] = 0x40;
                dq.b[i] = 0x80;
            }
        }
        dq.pri = npri - 16;
        dq.z = 0x1000000f - npri;
        MikuPan_BeginLate2DOverlayQueue();
        DispSqrD(&dq);
        MikuPan_EndLate2DOverlayQueue();
    }

    s->brnch_num = selnum;

    i = draw_mpri[nmdpri][1];

    mpbuf[i].ul128 = u_long128_from_u64(0);

    mpbuf[i].ui32[0] = nmdpkt + DMAend - i - 1;
    nmdpri++;

    mesv22.cnt++;
    mesv22.pass = 1;

    return s->csr + 1;
}

int SetMessageV2(DISP_STR *s)
{
    u_char *c;
    u_char *cp;
    int i;
    int n;
    int m;
    int loop;
    int sflg;
    int npri;
    int nx;
    int ny;
    int nxw;
    int nyw;
    int px[32];
    int py[32];
    int pw[32];
    int selnum;
    u_char nr;
    u_char ng;
    u_char nb;
    u_char na;
    u_char nfn;
    u_char nfw;
    u_char nfh;
    char cwo[256];
    SQAR_DAT sq;
    DISP_SQAR dq;

    c = s->str;
    nxw = s->x_wide;
    nyw = s->y_wide;
    nr = s->r;
    ng = s->g;
    nb = s->b;
    na = s->alpha;
    npri = s->pri;
    nx = s->pos_x;
    ny = s->pos_y;

    if (c == 0 || c == (void*)0)
    {
        return 0;
    }

    selnum = 0;

    draw_mpri[nmdpri][0] = npri;
    draw_mpri[nmdpri][1] = nmdpkt++;

#ifdef BUILD_EU_VERSION
    SetFontTex(0, 0, 1);
    SetFontEnv(0);
#else
    SetFontTex(0, 1);
    SetFontEnv();
#endif

    loop = 1;
    sflg = 0;

    while (loop)
    {
        switch(*c)
        {
        case 0xf0:
        case 0xf1:
        case 0xf2:
        case 0xf3:
        case 0xf4:
        {
            const int bank = 2 + *c++ - 0xf0;
            if (bank == 6 && !MikuPanFonts::UsesChineseGlyphGrid())
            {
                break;
            }
            nfn = *c++;
            nfw = MessageGlyphWidth(bank, nfn);
#ifdef BUILD_EU_VERSION
            SetFontTex(0, 1, bank);
            SetFontPat(0, npri, nfn, nx, ny, nfw, nr, ng, nb, na);
#else
            SetFontTex(1, bank);
            SetFontPat(npri, nfn, nx, ny, nfw, nr, ng, nb, na);
#endif
            nx += nfw + nxw;
            if (sflg != 0)
            {
                pw[selnum-1] += nfw + nxw;
            }
        }
        break;
        case 0xf7:
            c++;
            nxw = *c++;
        break;
        case 0xf8:
            c++;
            nyw = *c++;
        break;
        case 0xf9:
            s->st |= 0x20;
            cp = c;
            c++;
            {
                u_char c1, c2;
                c1 = *++c;
                c2 = *++c;
                nx = c2 << 8 | c1;
            }
            c++;
            if (s->type != 0)
            {
                if (s->str != cp)
                {
                    nfh = 24;
                    ny += nfh + nyw;
                }
            }
            else
            {
                if ((s->str != cp) && (sflg == 0))
                {
                    nfh = 24;
                    ny += nfh + nyw;
                }
            }
            sflg = 1;
            px[selnum] = nx;
            py[selnum] = ny;
            pw[selnum] = 0;
            selnum++;
        break;
        case 0xfa:
            nx = s->pos_x;
            nfh = 24;
            ny += nfh + nyw;
            c++;
        break;
        case 0xfb:
            c++;
            m = *c++;
            sprintf(cwo, "%d", *mes_ex_nums[*c++]);
            i = 0;
            while (cwo[i] != '\0' && loop != 2)
            {
                nfn = m != 0 ? cwo[i] + 5 :  cwo[i] + 15;
#ifdef BUILD_EU_VERSION
                nfw = sys_wrk.language == 0 ? font_w_b0_e[nfn] : MessageGlyphWidth(1, nfn);
                SetFontTex(0, 1, 1);
                SetFontPat(0, npri, nfn, nx, ny, nfw, nr, ng, nb, na);
#else
                nfw = MessageGlyphWidth(1, nfn);
                SetFontTex(1, 1);
                SetFontPat(npri, nfn, nx, ny, nfw, nr, ng, nb, na);
#endif
                nx += nfw + nxw;
                if (sflg != 0)
                {
                    pw[selnum-1] += nfw + nxw;
                }
                i++;
            }
        break;
        case 0xfc:
            ++c;
        break;
        case 0xfd:
            nr = *++c;
            ng = *++c;
            nb = *++c;
            c++;
        break;
        case 0xfe:
            c++;
            nx = s->pos_x;
            nfh = 24;
            ny += nyw + nfh;
        break;
        case 0xff:
            loop = 0;
            s->st |= 0x40;
            c++;
        break;
        default:
            nfn = *c++;
#ifdef BUILD_EU_VERSION
            nfw = sys_wrk.language == 0 ? font_w_b0_e[nfn] : MessageGlyphWidth(1, nfn);
            SetFontTex(0, 1, 1);
            SetFontPat(0, npri, nfn, nx, ny, nfw, nr, ng, nb, na);
#else
            nfw = MessageGlyphWidth(1, nfn);
            SetFontTex(1, 1);
            SetFontPat(npri, nfn, nx, ny, nfw, nr, ng, nb, na);
#endif
            nx += nfw + nxw;
            if (sflg != 0)
            {
                pw[selnum-1] += nfw + nxw;
            }
        break;
        }
    }

    if (s->st & 0x20)
    {
        sq = SQAR_DAT{
            .w = 0x64,
            .h = 0x64,
            .x = 0,
            .y = 0,
            .pri = 0x4000,
            .r = 0x20,
            .g = 0x40,
            .b = 0x80,
            .alpha = 0x80,
        };

        if ((s->st & 0x80) == 0)
        {
            MikuPan_MessageChoiceMouseInput(&s->csr, selnum, px, py, pw);

            if (s->type != 0)
            {
                if (DPAD_UP_PRESSED() == 1)
                {
                    s->csr = s->csr > 0 ? s->csr - 1 : selnum - 1;
                }

                if (DPAD_DOWN_PRESSED() == 1)
                {
                    s->csr = s->csr >= selnum - 1 ? 0 : s->csr + 1;
                }
            }
            else
            {
                if (DPAD_LEFT_PRESSED() == 1)
                {
                    s->csr = s->csr > 0 ? s->csr - 1 : selnum - 1;
                }

                if (DPAD_RIGHT_PRESSED() == 1)
                {
                    s->csr = s->csr >= selnum - 1 ? 0 : s->csr + 1;
                }
            }

            if (CROSS_PRESSED() == 1)
            {
                s->st = s->st ^ 0x20 | 0x80;
            }
        }

        CopySqrDToSqr(&dq, &sq);

        n = s->csr;

        dq.x[1] = px[n] + dq.x[1] - dq.x[0];
        dq.x[0] = px[n];
        dq.x[3] = px[n] + dq.x[3] - dq.x[2];
        dq.x[2] = px[n];
        dq.y[2] = py[n] + dq.y[2] - dq.y[0];
        dq.y[3] = py[n] + dq.y[3] - dq.y[1];
        dq.y[0] = py[n];
        dq.y[1] = py[n];
        dq.x[1] = dq.x[0] + pw[n];
        dq.x[3] = dq.x[2] + pw[n];
        dq.y[2] = dq.y[0] + 24;
        dq.y[3] = dq.y[1] + 24;

        dq.alpha = 0x40;
        {
            int i;
            for (i = 0; i < 4; i++)
            {
                dq.r[i] = 0x20;
                dq.g[i] = 0x40;
                dq.b[i] = 0x80;
            }
        }
        dq.pri = npri - 16;
        dq.z = 0x1000000f - npri;
        MikuPan_BeginLate2DOverlayQueue();
        DispSqrD(&dq);
        MikuPan_EndLate2DOverlayQueue();
    }

    s->brnch_num = selnum;

    i = draw_mpri[nmdpri][1];
    mpbuf[i].ul128 = u_long128_from_u64(0);

    mpbuf[i].ui32[0] = nmdpkt + DMAend - i - 1;
    nmdpri++;

    return s->csr + 1;
}

int SubMessageV3(u_char *s, int pri, int delflg)
{
    u_char *c;
    u_char *cp;
    int i;
    int j;
    int k;
    int n;
    int m;
    int loop;
    int sflg;
    int npri;
    int nx;
    int ny;
    int nxw;
    int nyw;
    int px[32];
    int py[32];
    int pw[32];
    u_char nr;
    u_char ng;
    u_char nb;
    u_char na;
    u_char nfn;
    u_char nfw;
    u_char nfh;
    u_char nul;
    char cwo[256];
    SQAR_DAT sq;
    DISP_SQAR dq;

    if (msdat.pass != 0)
    {
        return -1;
    }

    if (delflg != 0 && plyr_wrk.mode == 1)
    {
        FinderEndSet();
    }

    if (msdat.flg == 0)
    {
        if (s == 0)
        {
            return -1;
        }

        msdat.bx = (s[1] << 8) + s[0];
        msdat.by = (s[3] << 8) + s[2];
        msdat.pri = s[4];
        msdat.disptype = s[5];

        msdat.stp = &s[6];
        msdat.sta = 0;
        msdat.retst = 0;

        msdat.flg = 1;
        msdat.csr = 0;
        msdat.decide = 0;
        msdat.mes_is_end = 0;
        msdat.cnt = 0;

        msdat.r = 0x80;
        msdat.g = 0x80;
        msdat.b = 0x80;

        msdat.usrgb[0] = 0x0;
        msdat.usrgb[1] = 0x80;
        msdat.usrgb[2] = 0x80;
        msdat.usrgb[3] = 0x80;

        msdat.vib = 0;


        msdat.alp = 0;

        if (msdat.disptype != 0)
        {
            msdat.fntmcnt = 0;
        }
        else
        {
            msdat.fntmcnt = 0xffff;
        }

        msdat.fntwait = 0;
    }

    msdat.fntcnt = 0;
    msdat.selnum = 0;

    c = msdat.stp;

    if (c == 0 || c == (void*)0)
    {
        return 0;
    }

    npri = msdat.pri;
    nx = msdat.bx;
    ny = msdat.by;
    nr = msdat.r;
    ng = msdat.g;
    nb = msdat.b;
    na = msdat.alp;
    nxw = 0;
    nyw = 0;
    nul = msdat.usrgb[0];

    loop = 0;
    sflg = 0;

    DrawMessageBox(pri, msdat.bx - 24, msdat.by - 16, 528.0f, 106.0f, msdat.alp);

    draw_mpri[nmdpri][0] = npri;
    draw_mpri[nmdpri][1] = nmdpkt++;

#ifdef BUILD_EU_VERSION
    SetFontTex(0, 0, 1);
    SetFontEnv(0);
#else
    SetFontTex(0, 1);
    SetFontEnv();
#endif

    while (loop == 0)
    {
        switch(*c)
        {
        case 0xf0:
        case 0xf1:
        case 0xf2:
        case 0xf3:
        case 0xf4:
        {
            const int bank = 2 + *c++ - 0xf0;
            if (bank == 6 && !MikuPanFonts::UsesChineseGlyphGrid())
            {
                break;
            }
            nfn = *c++;
            nfw = MessageGlyphWidth(bank, nfn);
#ifdef BUILD_EU_VERSION
            SetFontTex(0, 1, bank);
            SetFontPat(0, npri, nfn, nx, ny, nfw, nr, ng, nb, na);
#else
            SetFontTex(1, bank);
            SetFontPat(npri, nfn, nx, ny, nfw, nr, ng, nb, na);
#endif
            SetUnderLine(nul, npri, nx, ny, nfw, msdat.usrgb[1], msdat.usrgb[2], msdat.usrgb[3], (u_int)na);
            nx += nfw + nxw;
            msdat.fntcnt++;
            if (sflg != 0)
            {
                pw[msdat.selnum-1] += nfw + nxw;
            }
        }
        break;
        case 0xf5:
            i = *++c;
            j = *++c;
            k = *++c;
            c++;
            if (msdat.vib == 0x0)
            {
                SetVibrate(i, j, k);
                msdat.vib = 1;
            }
        break;
        case 0xf6:
            nul = *++c;
            msdat.usrgb[1] = *++c;
            msdat.usrgb[2] = *++c;
            msdat.usrgb[3] = *++c;
            c++;
        break;
        case 0xf7:
            c++;
            nxw = *c++;
        break;
        case 0xf8:
            c++;
            nyw = *c++;
        break;
        case 0xf9:
            cp = c++;
            msdat.seltype = *c;
            msdat.sta |= 0x20;
            {
                u_char c1, c2;
                c1 = *++c;
                c2 = *++c;
                nx = c2 << 8 | c1;
            }
            c++;
            if (msdat.seltype != 0)
            {
                if (msdat.stp != cp)
                {
                    nfh = 24;
                    ny += nfh + nyw;
                }
            }
            else
            {
                if (msdat.stp != cp && sflg == 0)
                {
                    nfh = 24;
                    ny += nfh + nyw;
                }
            }
            sflg = 1;
            px[msdat.selnum] = nx;
            py[msdat.selnum] = ny;
            pw[msdat.selnum] = 0;
            msdat.selnum++;
        break;
        case 0xfa:
            c++;
            if (msdat.sta & 0x1)
            {
                nx = msdat.bx;
                ny = msdat.by;
                msdat.sta ^= 0x1f;
                msdat.stp = c;
                if (msdat.disptype != 0)
                {
                    msdat.fntmcnt = 0;
                    msdat.fntwait = 0;
                }
                msdat.r = nr;
                msdat.g = ng;
                msdat.b = nb;
                msdat.usrgb[0] = nul;
                msdat.vib = 0;
            }
            else
            {
                msdat.sta |= 0x10;
            }
            loop = 1;
        break;
        case 0xfb:
            c++;
            m = *c++;
            sprintf(cwo, "%d", *mes_ex_nums[*c++]);
            i = 0;
            while (cwo[i] != '\0' && loop != 2)
            {
                nfn = m != 0 ? cwo[i] + 5 :  cwo[i] + 15;
#ifdef BUILD_EU_VERSION
                nfw = sys_wrk.language == 0 ? font_w_b0_e[nfn] : MessageGlyphWidth(1, nfn);
                SetFontTex(0, 1, 1);
                SetFontPat(0, npri, nfn & 0xff, nx, ny, nfw, nr, ng, nb, na);
#else
                nfw = MessageGlyphWidth(1, nfn);
                SetFontTex(1, 1);
                SetFontPat(npri, nfn & 0xff, nx, ny, nfw, nr, ng, nb, na);
#endif
                SetUnderLine(nul, npri, nx, ny, nfw, msdat.usrgb[1], msdat.usrgb[2], msdat.usrgb[3], na);
                msdat.fntcnt++;
                nx += nfw + nxw;
                if (sflg != 0)
                {
                    pw[msdat.selnum-1] += nfw + nxw;
                }
                if (msdat.fntmcnt <= msdat.fntcnt)
                {
                    loop = 2;
                }
                i++;
            }
        break;
        case 0xfc:
            ++c;
        break;
        case 0xfd:
            nr = *++c;
            ng = *++c;
            nb = *++c;
            c++;
        break;
        case 0xfe:
            nx = msdat.bx;
            nfh = 24;
            ny += nyw + nfh;
            c++;
        break;
        case 0xff:
            if (msdat.mes_is_end == 0)
            {
                if (msdat.sta & 0x1)
                {
                    msdat.mes_is_end = 1;
                    SetVibrate(0, 0, 0);
                    SetVibrate(1, 0, 0);
                }
                else
                {
                    msdat.sta = msdat.sta | 0x40;
                }
            }
            loop = 1;
        break;
        default:
            nfn = *c++;
#ifdef BUILD_EU_VERSION
            nfw = sys_wrk.language == 0 ? font_w_b0_e[nfn] : MessageGlyphWidth(1, nfn);
            SetFontTex(0, 1, 1);
            SetFontPat(0, npri, nfn, nx, ny, nfw, nr, ng, nb, na);
#else
            nfw = MessageGlyphWidth(1, nfn);
            SetFontTex(1, 1);
            SetFontPat(npri, nfn, nx, ny, nfw, nr, ng, nb, na);
#endif
            SetUnderLine(nul, npri, nx, ny, nfw, msdat.usrgb[1], msdat.usrgb[2], msdat.usrgb[3], na);
            nx += nfw + nxw;
            msdat.fntcnt++;
            if (sflg != 0)
            {
                pw[msdat.selnum-1] += nfw + nxw;
            }
        break;
        }

        if (msdat.fntmcnt <= msdat.fntcnt)
        {
            loop = 2;
        }
    }

    if ((loop == 2) && (msdat.fntwait-- < 1))
    {
        msdat.fntmcnt++;
        msdat.fntwait = 4;
    }

    if ((msdat.sta & 0x10) != 0)
    {
        const float pulse = SgCosf((msdat.cnt * 6.0f * PI) / 180.0f);
        const float prompt_alpha = std::min<float>(msdat.alp, 80.0f + 24.0f * (pulse + 1.0f));
        MikuPan_BeginLate2DOverlayQueue();
        DrawButtonTex(
            pri - 16,
            3,
            msdat.bx + (nxw + 24) * 0x13,
            msdat.by + (nyw + 24) * 2,
            prompt_alpha);
        MikuPan_EndLate2DOverlayQueue();
        msdat.cnt = msdat.cnt + 1;
    }

    if ((msdat.sta & 0x20U) != 0)
    {
        sq = SQAR_DAT{
            .w = 0x64,
            .h = 0x64,
            .x = 0,
            .y = 0,
            .pri = 0x4000,
            .r = 0x20,
            .g = 0x40,
            .b = 0x80,
            .alpha = 0x80,
        };

        if (msdat.decide == 0)
        {
            MikuPan_MessageChoiceMouseInput(&msdat.csr, msdat.selnum, px, py, pw);

            if (msdat.seltype != 0)
            {
                if (DPAD_UP_PRESSED() == 1)
                {
                    msdat.csr = msdat.csr > 0 ? msdat.csr - 1 : msdat.selnum - 1;
                }

                if (DPAD_DOWN_PRESSED() == 1)
                {
                    msdat.csr = msdat.csr >= msdat.selnum - 1 ? 0 : msdat.csr + 1;
                }
            }
            else
            {
                if (DPAD_LEFT_PRESSED() == 1)
                {
                    msdat.csr = msdat.csr > 0 ? msdat.csr - 1 : msdat.selnum - 1;
                }

                if (DPAD_RIGHT_PRESSED() == 1)
                {
                    msdat.csr = msdat.csr >= msdat.selnum - 1 ? 0 : msdat.csr + 1;
                }
            }

            if (CROSS_PRESSED() == 1)
            {
                msdat.sta ^= 0x2f;
                msdat.decide = 1;
            }
        }

        msdat.retst = msdat.csr + 1;

        CopySqrDToSqr(&dq, &sq);

        n = msdat.csr;

        dq.x[1] = px[n] + dq.x[1] - dq.x[0];
        dq.x[0] = px[n];
        dq.x[3] = px[n] + dq.x[3] - dq.x[2];
        dq.x[2] = px[n];
        dq.y[2] = py[n] + dq.y[2] - dq.y[0];
        dq.y[3] = py[n] + dq.y[3] - dq.y[1];
        dq.y[0] = py[n];
        dq.y[1] = py[n];
        dq.x[1] = dq.x[0] + pw[n];
        dq.x[3] = dq.x[2] + pw[n];
        dq.y[2] = dq.y[0] + 24;
        dq.y[3] = dq.y[1] + 24;

        dq.alpha = msdat.alp / 2;
        {
            int i;
            for (i = 0; i < 4; i++)
            {
                dq.r[i] = 0x20;
                dq.g[i] = 0x40;
                dq.b[i] = 0x80;
            }
        }
        dq.pri = npri - 16;
        dq.z = 0x1000000f - npri;

        MikuPan_BeginLate2DOverlayQueue();
        DispSqrD(&dq);
        MikuPan_EndLate2DOverlayQueue();
    }

    switch (msdat.mes_is_end)
    {
    case 0:
        if (msdat.alp < 0x80)
        {
            msdat.alp = msdat.alp + 8 > 0x80 ? 0x80 : msdat.alp + 8;
        }
    break;
    case 1:
        if (msdat.alp == 0)
        {
            msdat.mes_is_end = 2;
        }
        else
        {
            msdat.alp = msdat.alp - 8 < 0 ? 0 : msdat.alp - 8;
        }
    case 2:
        // do nothing
    break;
    }

    i = draw_mpri[nmdpri][1];
    mpbuf[i].ul128 = u_long128_from_u64(0);

    mpbuf[i].ui32[0] = nmdpkt + DMAend - i - 1;
    nmdpri++;

    MesKeyCheck();

    msdat.pass = 1;

    return msdat.retst;
}

int SetMessageV3(u_char *s, int pri)
{
    return SubMessageV3(s, pri, 1);
}

int SetMessageV3_2(u_char *s, int pri)
{
    return SubMessageV3(s, pri, 0);
}

void MesPassCheck()
{
    if (msdat.pass == 0)
    {
        msdat.flg = 0;
    }

    msdat.pass = 0;
}

static void MesKeyCheck()
{
    if ((msdat.sta & 0x10) != 0 && CROSS_PRESSED() == 1)
    {
        msdat.sta |= 0x1;
    }

    if ((msdat.sta & 0x40) != 0)
    {
        msdat.sta |= 0x1;
    }
}

int MesStatusCheck()
{
    int ret;

    ret = 0;

    if (msdat.sta & 0x10)
    {
        ret = 1;
    }
    else if ((msdat.sta & 0x40) == 0 || msdat.mes_is_end != 2)
    {
        if (msdat.sta & 0x20)
        {
            ret = 3;
        }
        else
        {
            ret = 2;
        }
    }

    return ret;
}

static void DrawPromptRectangle(u_int pri, int x, int y, int w, int h,
                                u_char color, u_char alp)
{
    SQAR_DAT data{};
    data.x = x;
    data.y = y;
    data.w = w;
    data.h = h;
    data.pri = pri;
    data.r = data.g = data.b = color;
    data.alpha = alp;
    DISP_SQAR rectangle;
    CopySqrDToSqr(&rectangle, &data);
    rectangle.zbuf = SCE_GS_SET_ZBUF_1(0x8c, SCE_GS_PSMCT24, 1);
    DispSqrD(&rectangle);
}

static void DrawScaledPromptRectangle(u_int pri, float x, float y, float scale,
                                      int left, int top, int width, int height,
                                      u_char color, u_char alpha)
{
    const int x1 = std::lround(x + left * scale);
    const int y1 = std::lround(y + top * scale);
    const int x2 = std::lround(x + (left + width) * scale);
    const int y2 = std::lround(y + (top + height) * scale);
    DrawPromptRectangle(pri, x1, y1, std::max(1, x2 - x1),
                        std::max(1, y2 - y1), color, alpha);
}

static void DrawPromptFrame(u_int pri, float x, float y, float scale,
                            int inset, int height, u_char alpha)
{
    constexpr u_char border = 0xb8;
    const int width = 22 - inset * 2;
    const auto part = [&](int left, int top, int w, int h, u_char color) {
        DrawScaledPromptRectangle(pri, x, y, scale, 1 + inset + left, 3 + top,
                                  w, h, color, alpha);
    };
    part(2, 2, width - 4, height - 4, 0x26);
    part(0, 0, width, 2, border);
    part(0, 2, 2, height - 4, border);
    part(width - 2, 2, 2, height - 4, border);
    part(0, height - 2, width, 2, border);
}

static void DrawButtonPromptText(u_int pri, float x, float y, u_char alp,
                                 const MikuPan_ButtonPrompt& prompt, bool no_depth_write,
                                 float size_scale)
{
    constexpr int slot = 24;
    constexpr int glyph_width = 12;
    constexpr int glyph_height = 14;
    constexpr int advance = 8;
    enum class Arrow { None, Up, Down, Left, Right };
    Arrow arrow = Arrow::None;
    const char* const text = prompt.text;
    if (strcmp(text, "Up") == 0)
        arrow = Arrow::Up;
    else if (strcmp(text, "Down") == 0)
        arrow = Arrow::Down;
    else if (strcmp(text, "Left") == 0)
        arrow = Arrow::Left;
    else if (strcmp(text, "Right") == 0)
        arrow = Arrow::Right;
    const bool round = prompt.shape == MIKUPAN_PROMPT_FACE || prompt.shape == MIKUPAN_PROMPT_STICK;
    const auto box = [&](int left, int top, int w, int h, u_char color, u_int priority_offset = 1) {
        DrawScaledPromptRectangle(pri + priority_offset, x, y, size_scale,
                                  left + 1, top + 3, w, h, color, alp);
    };

    if (prompt.shape == MIKUPAN_PROMPT_STICK)
    {
        box(3, 1, 16, 12, 0xb8);
        box(5, 3, 12, 8, 0x26);
        box(9, 13, 4, 3, 0xb8);
        box(6, 16, 10, 2, 0xb8);
    }
    else if (round)
    {
        box(5, 0, 12, 18, 0xb8);
        box(2, 3, 18, 12, 0xb8);
        box(7, 2, 8, 14, 0x26);
        box(4, 5, 14, 8, 0x26);
    }
    else
    {
        const bool trigger = prompt.shape == MIKUPAN_PROMPT_TRIGGER;
        const bool shoulder = prompt.shape == MIKUPAN_PROMPT_SHOULDER;
        const int inset = trigger ? 3 : 0;
        DrawPromptFrame(pri + 1, x, y, size_scale, inset, shoulder ? 15 : 18, alp);
    }

    if (arrow != Arrow::None)
    {
        constexpr int arrow_size = 12;
        const auto arrow_part = [&](int left, int top, int width, int height) {
            if (arrow == Arrow::Down)
                top = arrow_size - top - height;
            else if (arrow == Arrow::Left || arrow == Arrow::Right)
            {
                if (arrow == Arrow::Right)
                    top = arrow_size - top - height;
                std::swap(left, top);
                std::swap(width, height);
            }
            box(5 + left, 3 + top, width, height, 0xff, 0);
        };
        for (int row = 0; row < 5; ++row)
            arrow_part(5 - row, row, 2 + row * 2, 1);
        arrow_part(5, 5, 2, 7);
        return;
    }

    const auto length = strlen(text);
    const float width = advance * static_cast<float>(length) + (glyph_width - advance);
    const int face_width = round ? 20 : 22;
    const float scale = size_scale * std::min(1.05f, (face_width - 4) / width);
    DISP_SPRT glyph{};
    glyph.r = glyph.g = glyph.b = 0x80;
    glyph.alpha = alp;
    glyph.w = glyph_width;
    glyph.h = glyph_height;
    glyph.x = x + (slot * size_scale - width * scale) * 0.5f;
    glyph.y = y + ((prompt.shape == MIKUPAN_PROMPT_SHOULDER ? 21 : slot) * size_scale
                   - glyph_height * scale) * 0.5f;
    glyph.z = 0x0fffffff - pri;
    MikuPan_SetFontTexture(0);

    for (const auto* c = reinterpret_cast<const unsigned char*>(text); *c; ++c)
    {
        if (*c != ' ')
        {
            const int code = *c >= 0x20 && *c <= 0x7e ? *c : '?';
            const int mapped = ascii_font_tbl2[code - 0x20];
            const int index = mapped ? mapped : ascii_font_tbl2['?' - 0x20];
            glyph.u = (index % 42) * glyph_width + 8;
            glyph.v = (index / 42) * glyph_height;
            MikuPan_Render2DMessage(&glyph, scale, !no_depth_write);
        }
        glyph.x += advance * scale;
    }
}

static void DrawButtonGlyph(u_int pri, const MikuPan_ButtonPrompt& prompt, float x, float y,
                            u_char alp, bool no_depth_write, float size_scale)
{
    if (alp == 0)
        return;

    int sprite = -1;
    switch (prompt.face)
    {
    case SDL_GAMEPAD_BUTTON_LABEL_SQUARE:   sprite = 0; break;
    case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: sprite = 1; break;
    case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE:   sprite = 2; break;
    case SDL_GAMEPAD_BUTTON_LABEL_CROSS:    sprite = 3; break;
    default:
        DrawButtonPromptText(pri, x, y, alp, prompt, no_depth_write, size_scale);
        return;
    }

    // Keep a silhouette behind the original PlayStation symbol texture.
    const auto rim = [&](int left, int top, int w, int h) {
        DrawScaledPromptRectangle(pri + 1, x, y, size_scale, left, top, w, h, 0x98, alp);
    };
    rim(7, 1, 10, 22);
    rim(4, 3, 16, 18);
    rim(1, 7, 22, 10);

    DISP_SPRT ds;
    CopySprDToSpr(&ds, &btntex[sprite]);
    ds.tex0 = effdat[0].tex0;
    ds.pri = pri;
    ds.z = 0x0fffffff - pri;
    ds.alpha = alp;
    ds.tex1 = SCE_GS_SET_TEX1_1(1, 0, SCE_GS_LINEAR, SCE_GS_LINEAR_MIPMAP_LINEAR, 0, 0, 0);
    if (no_depth_write)
        ds.zbuf = SCE_GS_SET_ZBUF_1(0x8c, SCE_GS_PSMCT24, 1);
    ds.x = x;
    ds.y = y;
    if (size_scale != 1.0f)
    {
        ds.scw = ds.sch = size_scale;
        ds.csx = x;
        ds.csy = y;
    }

    DispSprD(&ds);
}

static void DrawButtonPrompt(u_int pri, int logical, float x, float y, u_char alp,
                             bool no_depth_write, float size_scale = 1.0f)
{
    DrawButtonGlyph(pri, MikuPan_GetButtonPrompt(logical), x, y, alp, no_depth_write, size_scale);
}

static MikuPan_ButtonPrompt InlineKeyboardPrompt(int scancode)
{
    const char* name = scancode > 0 && scancode < SDL_SCANCODE_COUNT
        ? SDL_GetScancodeName(static_cast<SDL_Scancode>(scancode)) : nullptr;
    return {SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN, name && *name ? name : "-", MIKUPAN_PROMPT_KEY};
}

static MikuPan_ButtonPrompt InlineActionPrompt(int mode, int action, int special_action)
{
    if (!MikuPan_GamepadPromptsActive() && special_action >= 0)
    {
        const auto binding = mikupan_special_action_map[special_action];
        if (binding.kind == MIKUPAN_INPUT_BIND_KEYBOARD)
            return InlineKeyboardPrompt(binding.code);
        if (binding.kind == MIKUPAN_INPUT_BIND_MOUSE_BUTTON)
        {
            constexpr const char* buttons[] = {"-", "LMB", "MMB", "RMB", "M4", "M5"};
            return {SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN, buttons[binding.code], MIKUPAN_PROMPT_MOUSE};
        }
        if (binding.kind == MIKUPAN_INPUT_BIND_MOUSE_WHEEL)
            return {SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN, binding.code > 0 ? "MW Up" : "MW Dn",
                    MIKUPAN_PROMPT_MOUSE};
    }

    constexpr int buttons[] = {
        MIKUPAN_CONTROLLER_DPAD_UP, MIKUPAN_CONTROLLER_DPAD_DOWN,
        MIKUPAN_CONTROLLER_DPAD_LEFT, MIKUPAN_CONTROLLER_DPAD_RIGHT,
        MIKUPAN_CONTROLLER_TRIANGLE, MIKUPAN_CONTROLLER_CROSS,
        MIKUPAN_CONTROLLER_SQUARE, MIKUPAN_CONTROLLER_CIRCLE,
        MIKUPAN_CONTROLLER_L1, MIKUPAN_CONTROLLER_L2,
        MIKUPAN_CONTROLLER_R1, MIKUPAN_CONTROLLER_R2,
        MIKUPAN_CONTROLLER_START, MIKUPAN_CONTROLLER_SELECT,
        MIKUPAN_CONTROLLER_L3, MIKUPAN_CONTROLLER_R3,
    };
    const int target = MikuPan_IsCustomActionProfileEnabled()
        ? MikuPan_GetCustomActionProfileTarget(mode, action)
        : MikuPan_GetDefaultActionProfileTarget(action);
    return MikuPan_GetButtonPrompt(target >= 0 ? buttons[target] : -1);
}

static void DrawInlinePrompt(InlinePromptGlyph glyph, u_int pri, float x, float y, u_char alpha)
{
    constexpr auto unknown = SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN;
    const auto draw = [=](const MikuPan_ButtonPrompt& prompt, float offset = 0.0f) {
        DrawButtonGlyph(pri, prompt, x + offset, y, alpha, true, inline_prompt_width / 24.0f);
    };
    if (glyph == InlinePromptGlyph::FinderAim || glyph == InlinePromptGlyph::FinderMove)
    {
        const bool aim = glyph == InlinePromptGlyph::FinderAim;
        const bool use_right = aim == bool(MikuPan_KeyProfileSwapsFinderSticks());
        const int stick = use_right ? MIKUPAN_STICK_RX : MIKUPAN_STICK_LX;
        if (MikuPan_GamepadPromptsActive())
        {
            const int axis_x = mikupan_stick_controller_map[stick].axis;
            const int axis_y = mikupan_stick_controller_map[stick + 1].axis;
            if (axis_x == SDL_GAMEPAD_AXIS_LEFTX && axis_y == SDL_GAMEPAD_AXIS_LEFTY)
                draw({unknown, "LS", MIKUPAN_PROMPT_STICK});
            else if (axis_x == SDL_GAMEPAD_AXIS_RIGHTX && axis_y == SDL_GAMEPAD_AXIS_RIGHTY)
                draw({unknown, "RS", MIKUPAN_PROMPT_STICK});
            else
            {
                draw(MikuPan_GetGamepadAxisPrompt(static_cast<SDL_GamepadAxis>(axis_x)));
                draw(MikuPan_GetGamepadAxisPrompt(static_cast<SDL_GamepadAxis>(axis_y)),
                     inline_prompt_width);
            }
        }
        else if (aim)
        {
            draw({unknown, "Mouse", MIKUPAN_PROMPT_MOUSE});
        }
        else
        {
            const auto& horizontal = mikupan_stick_keyboard_map[stick];
            const auto& vertical = mikupan_stick_keyboard_map[stick + 1];
            draw(InlineKeyboardPrompt(vertical.neg_scancode));
            draw(InlineKeyboardPrompt(horizontal.neg_scancode), inline_prompt_width);
            draw(InlineKeyboardPrompt(vertical.pos_scancode), inline_prompt_width * 2);
            draw(InlineKeyboardPrompt(horizontal.pos_scancode), inline_prompt_width * 3);
        }
        return;
    }

    constexpr int normal = MIKUPAN_ACTION_PROFILE_MODE_NORMAL;
    constexpr int finder = MIKUPAN_ACTION_PROFILE_MODE_FINDER;
    const bool shoulder_toggle = MikuPan_KeyProfileUsesFinderShoulderToggle() != 0;
    switch (glyph)
    {
    case InlinePromptGlyph::Menu:
        draw(InlineActionPrompt(normal, 4, -1));
        break;
    case InlinePromptGlyph::RaiseCamera:
        draw(InlineActionPrompt(normal, shoulder_toggle ? 10 : 7, MIKUPAN_SPECIAL_ACTION_RAISE_CAMERA));
        break;
    case InlinePromptGlyph::Shutter:
        draw(InlineActionPrompt(finder, shoulder_toggle ? 7 : 10, MIKUPAN_SPECIAL_ACTION_TAKE_PHOTO));
        break;
    case InlinePromptGlyph::ShutterAlternate:
        draw(InlineActionPrompt(finder, 5, -1));
        break;
    case InlinePromptGlyph::QuickTurn:
        draw(InlineActionPrompt(finder, 6, -1));
        break;
    case InlinePromptGlyph::SpecialAbility:
        draw(InlineActionPrompt(finder, 8, MIKUPAN_SPECIAL_ACTION_SPECIAL_ABILITY));
        break;
    case InlinePromptGlyph::FinderAim:
    case InlinePromptGlyph::FinderMove:
        break;
    }
}

static void DrawLegacyButton(u_int pri, int type, float x, float y, u_char alp, bool no_depth_write)
{
    constexpr int logical[] = {MIKUPAN_CONTROLLER_SQUARE, MIKUPAN_CONTROLLER_TRIANGLE,
                               MIKUPAN_CONTROLLER_CIRCLE, MIKUPAN_CONTROLLER_CROSS};
    if (type >= 0 && type < 4)
        DrawButtonPrompt(pri, logical[type], x, y, alp, no_depth_write);
}

void DrawBoundButton(u_int pri, int logical, float x, float y, u_char alp)
{
    DrawButtonPrompt(pri, logical, x, y, alp, false);
}

void DrawBoundDirections(u_int pri, float x, float y, u_char alp)
{
    constexpr int directions[] = {MIKUPAN_CONTROLLER_DPAD_LEFT, MIKUPAN_CONTROLLER_DPAD_UP,
                                  MIKUPAN_CONTROLLER_DPAD_DOWN, MIKUPAN_CONTROLLER_DPAD_RIGHT};
    for (const int direction : directions)
    {
        DrawBoundButton(pri, direction, x, y, alp);
        x += 24.0f;
    }
}

void DrawBoundDirectionPad(u_int pri, float x, float y, u_char alp, bool four_way)
{
    if (!four_way)
    {
        DrawButtonPrompt(pri, MIKUPAN_CONTROLLER_DPAD_LEFT, x, y + 6, alp, false, 0.8f);
        DrawButtonPrompt(pri, MIKUPAN_CONTROLLER_DPAD_RIGHT, x + 22, y + 6, alp, false, 0.8f);
        return;
    }

    constexpr float scale = 0.6f;
    DrawButtonPrompt(pri, MIKUPAN_CONTROLLER_DPAD_UP, x + 14, y, alp, false, scale);
    DrawButtonPrompt(pri, MIKUPAN_CONTROLLER_DPAD_LEFT, x, y + 15, alp, false, scale);
    DrawButtonPrompt(pri, MIKUPAN_CONTROLLER_DPAD_DOWN, x + 14, y + 15, alp, false, scale);
    DrawButtonPrompt(pri, MIKUPAN_CONTROLLER_DPAD_RIGHT, x + 28, y + 15, alp, false, scale);
}

void DrawBoundFinderStick(u_int pri, float x, float y, u_char alpha, bool aim)
{
    DrawInlinePrompt(aim ? InlinePromptGlyph::FinderAim : InlinePromptGlyph::FinderMove,
                     pri, x, y, alpha);
}

void DrawButtonTex(u_int pri, int type, float x, float y, u_char alp)
{
    DrawLegacyButton(pri, type, x, y, alp, false);
}

void DrawButtonTexNZ(u_int pri, int type, float x, float y, u_char alp)
{
    DrawLegacyButton(pri, type, x, y, alp, true);
}

void DrawMessageBox(u_int pri, float x, float y, float sizew, float sizeh, u_char alp, bool modal)
{
    int i;
    float ssw;
    float ssh;
    float px[8];
    float py[8];
    float sw[4];
    float sh[4];
    float p1w;
    float p1h;
    DISP_SPRT ds;
    float msx;
    float msy;
    u_char alp1;
    u_char alp2;

    msx = 20.0f;
    msy = 10.0f;

    p1w = 30.0f;
    p1h = 14.0f;

    ReqPlayerStop(10);
    if (alp != 0)
        NoteMessageBox(y, y + sizeh);

    px[0] = x;
    py[0] = y;
    px[1] = (x + sizew) - p1w;
    py[1] = y;
    px[2] = x;
    py[2] = (y + sizeh) - p1h;
    px[3] = (x + sizew) - p1w;
    py[3] = (y + sizeh) - p1h;

    px[4] = x + p1w;
    py[4] = y;
    px[5] = x;
    py[5] = y + p1h;
    px[6] = (x + sizew) - p1w;
    py[6] = y + p1h;
    px[7] = x + p1w;
    py[7] = (y + sizeh) - p1h;

    ssw = sizew - 60.0f;
    ssh = sizeh - 28.0f;

    sw[0] = sw[3] = ssw / p1w;
    sw[1] = sw[2] = 1.0f;
    sh[1] = sh[2] = ssh / p1h;
    sh[0] = sh[3] = 1.0f;

#ifdef BUILD_EU_VERSION
    if (subtitles_sys.run != 0)
    {
        msdat.bx_pass_st = 1;
    }

    msdat.bx_pass = 1;

    if (msdat.bx_pass_st != 0)
    {
        alp1 = (alp * 128) / 128.0f;
    }
    else
    {
        alp1 = (alp * 80) / 128.0f;
    }

#else
    alp1 = (alp * 80) / 128.0f;
#endif
    alp2 = (alp * 4) / 128.0f;

    if (modal && alp != 0)
    {
        alp1 = alp;
        MikuPan_Mask2DMessages(x, y, sizew, sizeh, pri);
    }

    MikuPan_BeginLate2DOverlayQueue();

    SetSquareSN(
        pri,
        px[4]       - SCR_WIDTH_HALF - msx,
        py[5]       - SCR_HEIGHT - msy,
        px[4] + ssw - SCR_WIDTH_HALF + msx,
        py[5] + ssh - SCR_HEIGHT + msy,
        0x0b, 0x08, 0x07, alp1);

    // Renders corners and edges
    for (i = 0; i < 4; i++)
    {
        CopySprDToSpr(&ds, &mesbox[i]);

        ds.tex0 = effdat[26].tex0;
        ds.pri = pri;
        ds.z = 0x0fffffff - pri;
        ds.alpha = alp;
        ds.tex1 = SCE_GS_SET_TEX1_1(1, 0, SCE_GS_LINEAR, SCE_GS_LINEAR_MIPMAP_LINEAR, 0, 0, 0);
        ds.x = px[i];
        ds.y = py[i];
        DispSprD(&ds);
    }

    // Renders stretched edges
    for (i = 0; i < 4; i++)
    {
        CopySprDToSpr(&ds, &mesbox[i+4]);

        ds.tex0 = effdat[26].tex0;
        ds.pri = pri;
        ds.z = 0x0fffffff - pri;
        ds.alpha = alp;
        ds.tex1 = SCE_GS_SET_TEX1_1(1, 0, SCE_GS_LINEAR, SCE_GS_LINEAR_MIPMAP_LINEAR, 0, 0, 0);
        ds.x = px[i+4];
        ds.y = py[i+4];
        ds.scw = sw[i];
        ds.sch = sh[i];
        ds.csx = px[i+4];
        ds.csy = py[i+4];
        DispSprD(&ds);
    }

    SetSquareSN(
        pri,
        px[4]       - SCR_WIDTH_HALF,
        py[5]       - SCR_HEIGHT,
        px[4] + ssw - SCR_WIDTH_HALF,
        py[5] + ssh - SCR_HEIGHT,
        0x0b, 0x08, 0x07, alp2);

    MikuPan_EndLate2DOverlayQueue();
}

int GetStrLength(u_char *str)
{
    u_char *c;
    int num;
    int loop;

    c = str;

    num = 0;
    loop = 1;

    while (loop)
    {
        switch(*c)
        {
        case 0xf0:
        case 0xf1:
        case 0xf2:
        case 0xf3:
            c += 2;
            num++;
        break;
        case 0xf4:
            c += MikuPanFonts::UsesChineseGlyphGrid() ? 2 : 1;
            num++;
        break;
        case 0xf6:
            c += 5;
        break;
        case 0xf7:
        case 0xf8:
            c += 2;
        break;
        case 0xf9:
            c += 4;
        break;
        case 0xfb:
            c += 3;
        break;
        case 0xfc:
            ++c;
        break;
        case 0xfa:
        case 0xfe:
            c += 1;
        break;
        case 0xf5:
        case 0xfd:
            c += 4;
        break;
        case 0xff:
            c += 1;
            loop = 0;
        break;
        default:
            c += 1;
            num++;
        break;
        }
    }

    return num;
}

#ifdef BUILD_EU_VERSION
int GetStrWidthMain(u_char *str, int type)
{
    u_char *c;
    u_char n;
    int loop;
    int w;


    c = str;

    loop = 1;
    w = 0;

    while (loop)
    {
        switch(*c)
        {
        case 0xf0:
        case 0xf1:
        case 0xf2:
        case 0xf3:
        case 0xf4:
        {
            const int bank = 2 + *c++ - 0xf0;
            if (bank != 6 || MikuPanFonts::UsesChineseGlyphGrid())
            {
                w += MessageGlyphWidth(bank, *c++);
            }
        }
        break;
        case 0xf6:
            c += 5;
        break;
        case 0xf7:
        case 0xf8:
            c += 2;
        break;
        case 0xf9:
            c += 4;
        break;
        case 0xfb:
            c += 3;
        break;
        case 0xfc:
            ++c;
        break;
        case 0xf5:
        case 0xfd:
            c += 4;
        break;
        case 0xfa:
        case 0xfe:
        case 0xff:
            c += 1;
            loop = 0;
        break;
        default:
            n = c[0];
            if (type != 0)
            {
                w += MessageGlyphWidth(2, n);
            }
            else if (sys_wrk.language == 0)
            {
                w += font_w_b0_e[n];
            }
            else
            {
                w += MessageGlyphWidth(1, n);
            }
            c += 1;
        break;
        }
    }

    return w;
}

int GetStrWidth(u_char *str)
{
    return GetStrWidthMain(str, 0);
}
#else
int GetStrWidth(u_char *str)
{
    u_char *c;
    u_char n;
    int loop;
    int w;

    c = str;

    loop = 1;
    w = 0;

    while (loop)
    {
        switch(*c)
        {
        case 0xf0:
        case 0xf1:
        case 0xf2:
        case 0xf3:
        case 0xf4:
        {
            const int bank = 2 + *c++ - 0xf0;
            if (bank != 6 || MikuPanFonts::UsesChineseGlyphGrid())
            {
                w += MessageGlyphWidth(bank, *c++);
            }
        }
        break;
        case 0xf6:
            c += 5;
        break;
        case 0xf7:
        case 0xf8:
            c += 2;
        break;
        case 0xf9:
            c += 4;
        break;
        case 0xfb:
            c += 3;
        break;
        case 0xfc:
            ++c;
        break;
        case 0xfa:
        case 0xfe:
            c += 1;
        break;
        case 0xf5:
        case 0xfd:
            c += 4;
        break;
        case 0xff:
            c += 1;
            loop = 0;
        break;
        default:
            n = c[0];
            c += 1;
            w += MessageGlyphWidth(1, n);
        break;
        }
    }

    return w;
}
#endif

#ifdef BUILD_EU_VERSION
int GetStrWidthST(u_char *str)
{
    return GetStrWidthMain(str, 1);
}
#endif

void FontDispSample()
{
    static float w = 100.0f;
    static float h = 100.0f;
    static int fl = 0;
    u_char str3[14] = {
        0xF0, 0x00, 0xF0, 0x01,
        0xFB, 0x01, 0x00, 0xF1,
        0x00, 0xF1, 0x16, 0xF1,
        0x2A, 0xFF
    };
    u_char str2[11] = {
        0x3F, 0x40, 0x41, 0x42,
        0x43, 0x40, 0x42, 0x43,
        0x46, 0x77, 0xFF
    };
    u_char str1[11] = {
        0x3F, 0x40, 0x41, 0x42,
        0x43, 0x3F, 0x41, 0x42,
        0x45, 0x76, 0xFF
};
    DISP_STR ds;
    STR_DAT sd = {
        .str = NULL,
        .pos_x = 0,
        .pos_y = 0,
        .type = 1,
        .r = 0xFF,
        .g = 0xFF,
        .b = 0xFF,
        .alpha = 0x80,
        .pri = 0x5000,
    };

    CopyStrDToStr(&ds, &sd);

    ds.pri = 0x2000;
    ds.pos_x = 0x28;
    ds.pos_y = 0x5a;
    ds.str = str3;

    SetMessageV2(&ds);
}

#ifdef BUILD_EU_VERSION
int SetMessageMov(int path, int type, DISP_STR *s)
{
    u_char *c;
    int i;
    int loop;
    int npri;
    int nx;
    int ny;
    int nxw;
    int nyw;
    int px[32];
    int py[32];
    int pw[32];
    u_char nr;
    u_char ng;
    u_char nb;
    u_char na;
    u_char nfn;
    u_char nfw;
    int nfh;
    char cwo[256];

    c = s->str;
    nxw = s->x_wide;
    nyw = s->y_wide;
    nr = s->r;
    ng = s->g;
    nb = s->b;
    na = s->alpha;
    npri = s->pri;
    nx = type == 0 ? s->pos_x : s->pos_x - GetStrWidthST(c) / 2;
    ny = s->pos_y;

    draw_mpri[nmdpri][0] = npri;

    if (path == 1)
    {
        draw_mpri[nmdpri++][1] = nmdpkt;
    }
    else
    {
        draw_mpri[nmdpri][1] = nmdpkt++;
    }

    SetFontTex(path, 0, 1);
    SetFontEnv(path);

    loop = 1;

    while (loop)
    {
        switch(*c)
        {
        case 0xf0:
        case 0xf1:
        case 0xf2:
        case 0xf3:
        case 0xf4:
        {
            const int bank = 2 + *c++ - 0xf0;
            if (bank == 6 && !MikuPanFonts::UsesChineseGlyphGrid())
            {
                break;
            }
            nfn = *c++;
            nfw = MessageGlyphWidth(bank, nfn);
            SetFontTex(path, 1, bank);
            SetFontPat(path, npri, nfn, nx, ny, nfw, nr, ng, nb, na);
            nx += nfw + nxw;
        }
        break;
        case 0xfd:
            nr = *++c;
            ng = *++c;
            nb = *++c;
        case 0xf7:
        case 0xf8:
        case 0xf9:
        case 0xfa:
        case 0xfb:
        case 0xfc:
            c++;
        break;
        case 0xfe:
            c++;
            nx = type == 0 ? s->pos_x : s->pos_x - GetStrWidthST(c) / 2;
            nfh = 24;
            ny += nfh + nyw;
        break;
        case 0xff:
            c++;
            loop = 0;
            s->st |= 0x40;
        break;
        default:
            nfn = *c++;
            nfw = MessageGlyphWidth(2, nfn);
            SetFontTex(path, 1, 2);
            SetFontPat(path, npri, nfn, nx, ny, nfw, nr, ng, nb, na);
            nx += nfw + nxw;
        break;
        }
    }

    if (path != 1)
    {
        i = draw_mpri[nmdpri][1];
        mpbuf[i].ul128 = u_long128_from_u64(0);
        mpbuf[i].ui32[0] = nmdpkt + DMAend - i - 1;
        nmdpri++;
    }

    return s->csr + 1;
}
#endif

u_char *save_mes_addr = NULL;
