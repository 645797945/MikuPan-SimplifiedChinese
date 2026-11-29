#include "common.h"
#include "typedefs.h"
#include "enums.h"
#include "mc_at.h"

#include "mikupan/mikupan_memory.h"
#include "mikupan/io/mikupan_controller.h"
#include "mikupan/io/mikupan_file.h"
#include "mikupan/rendering/mikupan_font_textures.h"
#include "mikupan/rendering/mikupan_renderer.h"
#include "ingame/menu/ig_file.h"
#include "ingame/menu/sp_menu.h"
#include "ingame/menu/item.h"
#include "graphics/graph2d/message.h"
#include "graphics/graph2d/tim2.h"
// #include "mc/mc_album.h" // mcAlbumSaveMain
#include "mc/mc_disp.h"
#include "mc/mc_exec.h"
#include "mc/mc_main.h"
#include "mc_album.h"
#include "os/eeiop/eese.h"

#include <algorithm>

typedef struct {
    u_char alp;
} DSP_MC;

static DSP_MC dsp_mc;

static char McAtAlbmMainLoop();
static char McAtSaveMainLoop();
static char McAtLoadMainLoop(u_char type);

enum class AlbumCardInput
{
    None,
    Slot,
    File,
    Type,
    Choice,
    Acknowledge,
};

static constexpr int album_card_footer_y = 425;
static constexpr int album_card_confirm_x = 382;
static constexpr int album_card_back_x = 501;
static MenuMouseArea album_card_choices[2];

static AlbumCardInput GetAlbumCardInput()
{
    switch (mc_ctrl.step)
    {
    case MC_SEL_SLOT:
        return AlbumCardInput::Slot;
    case MC_SEL_FILE:
        return AlbumCardInput::File;
    case MC_SEL_ALBUM_TYPE:
        return AlbumCardInput::Type;
    case MC_SEL_NEW_OR_LOAD:
    case MC_SEL_GOTITLE:
    case MC_SEL_LOAD:
    case MC_SEL_SAVE:
    case MC_SEL_FORMAT:
    case MC_SEL_MAKE_DIR:
    case MC_SEL_REMAKE_DIR:
    case MC_SEL_ALBUM_CHECK:
        return AlbumCardInput::Choice;
    case MC_CAP_ALBUM_LOAD:
    case MC_LOAD_END:
    case MC_SAVE_END:
    case MC_DISP_ERR:
        return AlbumCardInput::Acknowledge;
    default:
        return AlbumCardInput::None;
    }
}

static void DrawAlbumCardFooter()
{
    if (!MikuPan_IsJapaneseGameData())
        return;
    const auto input = GetAlbumCardInput();
    const auto alpha = dsp_mc.alp;
    if (input == AlbumCardInput::None || alpha == 0 || mc_ctrl.step != mc_ctrl.stepbak)
        return;

    constexpr int priority = 0x0f00;
    MikuPan_BeginLate2DOverlayQueue();
    PolySquareYW(18, album_card_footer_y, 604, 23, 0x1e1711, alpha,
                 1.0f, 1.0f, priority + 2, 0, 0, 0);
    if (input != AlbumCardInput::Acknowledge)
    {
        const bool horizontal = input == AlbumCardInput::Choice;
        int label_x = 94;
        if (input == AlbumCardInput::Type)
        {
            DrawBoundDirections(priority, 42, album_card_footer_y - 1, alpha);
            label_x = 145;
        }
        else
        {
            DrawBoundButton(priority, horizontal ? MIKUPAN_CONTROLLER_DPAD_LEFT : MIKUPAN_CONTROLLER_DPAD_UP,
                            42, album_card_footer_y - 1, alpha);
            DrawBoundButton(priority, horizontal ? MIKUPAN_CONTROLLER_DPAD_RIGHT : MIKUPAN_CONTROLLER_DPAD_DOWN,
                            66, album_card_footer_y - 1, alpha);
        }
        DrawChineseMenuCaption(MNU_GRB_CAP_SELECT, label_x, album_card_footer_y + 3, alpha, priority);
        DrawBoundButton(priority, MIKUPAN_CONTROLLER_TRIANGLE,
                        album_card_back_x, album_card_footer_y - 1, alpha);
        DrawChineseMenuCaption(MNU_GRB_CAP_EXIT, album_card_back_x + 28,
                               album_card_footer_y + 3, alpha, priority);
    }

    DrawBoundButton(priority, MIKUPAN_CONTROLLER_CROSS,
                    album_card_confirm_x, album_card_footer_y - 1, alpha);
    if (MikuPanFonts::UsesChineseGlyphGrid())
    {
        u_char label[] = {0xf1, 0xa1, 0xf1, 0xda, 0xff}; // Confirm in the native Chinese atlas.
        STR_DAT style{label, album_card_confirm_x + 28, album_card_footer_y + 3, 0,
                      0x80, 0x80, 0x80, alpha, priority};
        DISP_STR draw;
        CopyStrDToStr(&draw, &style);
        SetMessageV2(&draw);
    }
    MikuPan_EndLate2DOverlayQueue();
}

static void AlbumCardSelect(int& selected, int row, const MikuPan_LegacyMouseState& mouse)
{
    if (selected != row)
    {
        selected = row;
        SeStartFix(SE_CSR0, 0, 0x1000, 0x1000, 0);
    }
    if (mouse.left_pressed)
        MikuPan_QueueLegacyControllerButton(MIKUPAN_CONTROLLER_CROSS);
}

static void HandleAlbumCardMouse()
{
    if (!MikuPan_IsJapaneseGameData())
        return;
    const auto input = GetAlbumCardInput();
    MikuPan_LegacyMouseState mouse;
    if (input == AlbumCardInput::None || dsp_mc.alp < 0x80
        || mc_ctrl.step != mc_ctrl.stepbak || !MikuPan_LegacyMouseGetState(&mouse))
        return;

    const bool acknowledge = input == AlbumCardInput::Acknowledge;
    if (mouse.right_pressed || (!acknowledge && mouse.left_pressed
        && MikuPan_LegacyMouseHit(album_card_back_x, album_card_footer_y, 76, 23)))
    {
        MikuPan_QueueLegacyControllerButton(acknowledge
            ? MIKUPAN_CONTROLLER_CROSS : MIKUPAN_CONTROLLER_TRIANGLE);
        return;
    }
    if (mouse.left_pressed && MikuPan_LegacyMouseHit(album_card_confirm_x, album_card_footer_y, 76, 23))
    {
        MikuPan_QueueLegacyControllerButton(MIKUPAN_CONTROLLER_CROSS);
        return;
    }
    if (acknowledge)
    {
        const float y = mcCheckMsgType(mc_ctrl.msg_no) == 0 ? 280.0f : 380.0f;
        if (mouse.left_pressed && MikuPan_LegacyMouseHit(552, y, 24, 24))
            MikuPan_QueueLegacyControllerButton(MIKUPAN_CONTROLLER_CROSS);
        return;
    }
    if (mouse.wheel_y && (input == AlbumCardInput::File || input == AlbumCardInput::Slot))
    {
        const bool over_list = input == AlbumCardInput::File
            ? MikuPan_LegacyMouseHit(209, 33, 376, 295) : MikuPan_LegacyMouseHit(33, 218, 122, 106);
        if (over_list)
        {
            MikuPan_QueueLegacyControllerButton(mouse.wheel_y > 0
                ? MIKUPAN_CONTROLLER_DPAD_UP : MIKUPAN_CONTROLLER_DPAD_DOWN);
            return;
        }
    }
    if (!mouse.moved && !mouse.left_pressed)
        return;

    switch (input)
    {
    case AlbumCardInput::Slot:
        for (int row = 0; row < 3; ++row)
        {
            if (!MikuPan_LegacyMouseHit(33, 218 + row * 38, 122, 30))
                continue;
            AlbumCardSelect(mc_ctrl.port, row, mouse);
            break;
        }
        return;
    case AlbumCardInput::File:
    {
        int count = mc_ctrl.album.file_num;
        if (mc_ctrl.mode == MC_MODE_ALBUMSAVE && count < 5 && mcCheckEmpty(0) == 0)
            ++count;
        for (int row = 0; row < std::min(count, 5); ++row)
        {
            if (!MikuPan_LegacyMouseHit(209, 33 + row * 59, 376, 54))
                continue;
            AlbumCardSelect(mc_ctrl.now_cur, row, mouse);
            mc_ctrl.sel_cur = row;
            break;
        }
        return;
    }
    case AlbumCardInput::Type:
        for (int index = 0; index < 6; ++index)
        {
            if (!MikuPan_LegacyMouseHit(120 + (index % 3) * 140, 71 + (index / 3) * 110, 122, 83))
                continue;
            AlbumCardSelect(mc_ctrl.now_cur, index, mouse);
            mc_ctrl.album.type = index;
            break;
        }
        return;
    case AlbumCardInput::Choice:
        for (int choice = 0; choice < 2; ++choice)
        {
            if (mc_ctrl.sub_step != MC_INIT && album_card_choices[choice].Hit())
            {
                AlbumCardSelect(mc_ctrl.now_cur, choice, mouse);
                break;
            }
        }
        return;
    default:
        return;
    }
}

char McAtLoadChk(u_char type)
{
    char end_flg;
    char ret;

    if (type == 2)
        HandleAlbumCardMouse();
    end_flg = mcLoadMain();

    ret = McAtLoadMainLoop(type);

    if (ret == 2 && end_flg != 0)
    {
        return end_flg;
    }

    return 0;
}

char McAtSaveChk()
{
    char end_flg;
    char ret;

    end_flg = mcSaveMain();

    ret = McAtSaveMainLoop();

    if (ret == 2 && end_flg != 0)
    {
        return end_flg;
    }

    return 0;
}

char McAtAlbmChk()
{
    char end_flg;
    char ret;

    HandleAlbumCardMouse();
    end_flg = mcAlbumSaveMain();

    ret = McAtAlbmMainLoop();

    if (ret == 2 && end_flg != 0)
    {
        return end_flg;
    }

    return 0;
}

static char McAtLoadMainLoop(u_char type)
{
    char rtrn;
    u_char csr0;
    u_char yes_no;
    static u_char csr1;
    static u_char csr2;
    u_char msg;
    u_char alt;
    static u_char fdt;

    csr0 = 0xff;

    switch(mc_ctrl.stepbak)
    {
    case MC_INIT:
        fdt = 0xff;
        csr1 = csr2 = 0xff;
        dsp_mc.alp = 0;
    break;
    case MC_SEL_NEW_OR_LOAD:
        fdt = 0xff;
        csr0 = mc_ctrl.now_cur;
    break;
    case MC_SEL_GOTITLE:
        fdt = 0xff;
        csr0 = mc_ctrl.now_cur;
    break;
    case MC_SEL_SLOT:
        fdt = 0xff;
        csr1 = mc_ctrl.port;
        csr2 = 0xff;
    break;
    case MC_SEL_FILE:
        fdt = 1;
        csr2 = mc_ctrl.sel_cur;
    break;
    case MC_SEL_LOAD:
        csr0 = mc_ctrl.now_cur;
    break;
    case MC_LOAD:
    case MC_LOAD_END:
    case MC_END:
        // do nothing ...
    break;
    case MC_ERR_END:
        fdt = 0xff;
    break;
    default:
        fdt = 0xff;
    break;
    }

    rtrn = 0;

    if (mc_ctrl.step == MC_END || mc_ctrl.step == MC_ERR_END)
    {
        if (dsp_mc.alp - 8 > 0)
        {
            dsp_mc.alp -= 8;
        }
        else
        {
            dsp_mc.alp = 0;
            rtrn = 2;
        }
    }
    else
    {
        if (dsp_mc.alp + 8 < 0x80)
        {
            dsp_mc.alp += 8;
        }
        else
        {
            dsp_mc.alp = 0x80;
            rtrn = 1;
        }
    }


    yes_no = alt = msg = 0xff;

    if (mc_ctrl.msg_no != MC_MSG_NONE)
    {
        switch (mcCheckMsgType(mc_ctrl.msg_no))
        {
        case 0:
            alt = mc_ctrl.msg_no;
        break;
        case 1:
            msg = mc_ctrl.msg_no;
        break;
        case MC_SEL_NEW_OR_LOAD:
            alt = mc_ctrl.msg_no;
            yes_no = 1;
        break;
        }
    }

    BgFusumaYW(0x606060, 0.0f, dsp_mc.alp, 0x7d000);

    if (type == 2)
        album_card_choices[0] = album_card_choices[1] = {};
    DspMemSavePoint(0xff, msg, fdt, 1, alt, csr0, csr1, csr2, yes_no, dsp_mc.alp, type,
                    type == 2 ? album_card_choices : nullptr);
    if (type == 2)
        DrawAlbumCardFooter();

    return rtrn;
}

static char McAtSaveMainLoop()
{
    char rtrn;
    u_char csr0;
    u_char yes_no;
    static u_char csr1;
    static u_char csr2;
    u_char msg;
    u_char alt;
    static u_char fdt;

    csr0 = 0xff;

    switch(mc_ctrl.stepbak)
    {
    case MC_INIT:
        fdt = 0xff;
        csr1 = csr2 = 0xff;
        dsp_mc.alp = 0;
    break;
    case MC_SEL_SLOT:
        fdt = 0xff;
        csr1 = mc_ctrl.port;
        csr2 = 0xff;
    break;
    case MC_SEL_FILE:
        fdt = 1;
        csr2 = mc_ctrl.sel_cur;
    break;
    case MC_SEL_SAVE:
        csr0 = mc_ctrl.now_cur;
    break;
    case MC_SEL_MAKE_DIR:
        fdt = 0xff;
        csr0 = mc_ctrl.now_cur;
    break;
    case MC_SEL_REMAKE_DIR:
        fdt = 0xff;
        csr0 = mc_ctrl.now_cur;
    break;
    case MC_SEL_FORMAT:
        fdt = 0xff;
        csr0 = mc_ctrl.now_cur;
    break;
    case MC_SAVE:
        // do nothing ...
    break;
    case MC_SAVE_END:
        fdt = 1;
    break;
    case MC_SEL_GOTITLE:
    case MC_END:
    case MC_ERR_END:
    default:
        fdt = 0xff;
    break;
    }

    rtrn = 0;

    if (mc_ctrl.step == MC_END || mc_ctrl.step == MC_ERR_END)
    {
        if (dsp_mc.alp - 8 > 0)
        {
            dsp_mc.alp -= 8;
        }
        else
        {
            dsp_mc.alp = 0;
            rtrn = 2;
        }
    }
    else
    {
        if (dsp_mc.alp + 8 < 0x80)
        {
            dsp_mc.alp += 8;
        }
        else
        {
            dsp_mc.alp = 0x80;
            rtrn = 1;
        }
    }

    yes_no = alt = msg = 0xff;

    if (mc_ctrl.msg_no != MC_MSG_NONE)
    {
        switch (mcCheckMsgType(mc_ctrl.msg_no))
        {
        case 0:
            alt = mc_ctrl.msg_no;
        break;
        case 1:
            msg = mc_ctrl.msg_no;
        break;
        case MC_SEL_NEW_OR_LOAD:
            alt = mc_ctrl.msg_no;
            yes_no = 1;
        break;
        }
    }


    BgFusumaYW(0x606060, 0.0f, dsp_mc.alp, 0x7d000);

    DspMemSavePoint(0xff, msg, fdt, 1, alt, csr0, csr1, csr2, yes_no, dsp_mc.alp, 0);

    return rtrn;
}

static char McAtAlbmMainLoop()
{
    char rtrn;
    u_char csr0;
    u_char yes_no;
    static u_char csr1;
    static u_char csr2;
    static u_char csr3;
    u_char msg;
    u_char alt;
    static u_char fdt;

    csr0 = 0xff;

    switch(mc_ctrl.stepbak)
    {
    case MC_INIT:
        fdt = 0xff;
        csr1 = mc_ctrl.port;
        csr2 = csr3 = 0xff;
        dsp_mc.alp = 0;
    break;
    case MC_SEL_SLOT:
        fdt = 0xff;
        csr1 = mc_ctrl.port;
        csr2 = 0xff;
    break;
    case MC_SEL_FILE:
        fdt = 1;
        csr2 = mc_ctrl.now_cur;
        csr3 = 0xff;
    break;
    case MC_SEL_ALBUM_TYPE:
        csr3 = mc_ctrl.now_cur;
    break;
    case MC_SEL_FORMAT:
        fdt = 0xff;
        csr0 = mc_ctrl.now_cur;
    break;
    case MC_SEL_MAKE_DIR:
        fdt = 0xff;
        csr0 = mc_ctrl.now_cur;
    break;
    case MC_SAVE:
        // do nothing ...
    break;
    case MC_MAKE_DIR:
        fdt = 1;
        csr0 = mc_ctrl.now_cur;
    break;
    case MC_SEL_SAVE:
        csr0 = mc_ctrl.now_cur;
    break;
    case MC_SEL_REMAKE_DIR:
        csr0 = mc_ctrl.now_cur;
    break;
    case MC_SEL_ALBUM_CHECK:
        csr0 = mc_ctrl.now_cur;
    break;
    case MC_SAVE_END:
        fdt = 1;
    break;
    case MC_SEL_GOTITLE:
    case MC_END:
    case MC_ERR_END:
    default:
        fdt = 0xff;
    break;
    }

    rtrn = 0;

    if (mc_ctrl.step == MC_END || mc_ctrl.step == MC_ERR_END)
    {
        if (dsp_mc.alp - 8 > 0)
        {
            dsp_mc.alp -= 8;
        }
        else
        {
            dsp_mc.alp = 0;

            if (csr3 != 0xff)
            {
                mc_album_type = csr3;
            }
            else if (csr2 < mc_ctrl.album.file_num
                     && csr2 < sizeof(mc_ctrl.album.file_no) / sizeof(mc_ctrl.album.file_no[0]))
            {
                u_char no = mc_ctrl.album.file_no[csr2];
                if (no < sizeof(mc_header_buf) / sizeof(mc_header_buf[0]))
                {
                    mc_album_type = mc_header_buf[no].album.type;
                }
            }

            rtrn = 2;
        }
    }
    else
    {
        if (dsp_mc.alp + 8 < 0x80)
        {
            dsp_mc.alp += 8;
        }
        else
        {
            dsp_mc.alp = 0x80;

            rtrn = 1;
        }
    }

    yes_no = alt = msg = 0xff;

    if (mc_ctrl.msg_no != MC_MSG_NONE)
    {
        switch (mcCheckMsgType(mc_ctrl.msg_no))
        {
        case 0:
            alt = mc_ctrl.msg_no;
        break;
        case 1:
            msg = mc_ctrl.msg_no;
        break;
        case MC_SEL_NEW_OR_LOAD:
            alt = mc_ctrl.msg_no;
            yes_no = 1;
        break;
        }
    }

    SetSprFile(MikuPan_GetHostAddress(0x1ce0000));

    BgFusumaYW(0x606060, 0.0f, 128.0f, 0x7d000);

    album_card_choices[0] = album_card_choices[1] = {};
    DspMemSavePoint(0xff, msg, fdt, 0x1, alt, csr0, csr1, csr2, yes_no, dsp_mc.alp, 2,
                    album_card_choices);

    AlbmSlct(csr3, mc_ctrl.stepbak, dsp_mc.alp, 0x0);
    DrawAlbumCardFooter();

    return rtrn;
}
