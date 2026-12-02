#include "common.h"
#include "typedefs.h"
#include "enums.h"
#include "ap_bgost.h"

#include "main/glob.h"
#include "os/eeiop/cdvd/eecdvd.h"
#include "os/eeiop/eese.h"
#include "ingame/event/ev_load.h"
#include "ingame/enemy/ene_ctl.h"
#include "ingame/map/door_ctl.h"
#include "mikupan/xbox/mikupan_xbox_documents.h"
#include "mikupan/xbox/mikupan_xbox_save.h"
#include "graphics/motion/mdlwork.h"
#include "graphics/graph2d/effect_ene.h" // LoadEneDmgTex should be undeclared
#include "graphics/motion/motion.h" // motInitEnemyAnm, motInitEnemyMdl should be undeclared

BGST_WRK bgst_wrk = {0};

void Mission03BindGhost01Delete()
{
    DelDataLoadWrk(M037_TOUSHU_MDL);
    DelDataLoadWrk(M900_ONNRYOU_MPK);
    DelDataLoadWrk(M037_TOUSHU_ANM);
    DelDataLoadWrk(SG037_TOUSHU_BD);
    DelDataLoadWrk(SGY001_BD);
}

void Mission04BindGhostLoad01Req()
{
    bgst_wrk.load_mode = 0;
    bgst_wrk.rel_mot = 17;
    bgst_wrk.bg_no = 6;
    bgst_wrk.mdl_adr = MikuPan_GetHostAddress(0xd80000);
    bgst_wrk.mot_adr = MikuPan_GetHostAddress(0xb90000);
    bgst_wrk.se_adr = SE_ADDRNO_GHOST2;
}

void Mission04BindGhostLoad02Req()
{
    return;
}

int BindGhostBattleEnd(int wrk_no)
{
    if (ingame_wrk.msn_no == 4)
    {
        if (ene_wrk[wrk_no].dat_no == 9 && ArmoredWarriorResourcesResident())
        {
            bgst_wrk.load_mode = BGLOAD_MODE_REQ;
            bgst_wrk.rel_mot = MANMDL_ANM_CONTROL_TOUSHU;
            bgst_wrk.bg_no = 4;
            bgst_wrk.mdl_adr = MikuPan_GetHostAddress(MODEL_ADDRESS);
            bgst_wrk.mot_adr = MikuPan_GetHostAddress(ANIM_ADDRESS);
            bgst_wrk.se_adr = SE_ADDRNO_GHOST2;
            DoorKeyUnlockOnly(41);
            DoorKeyUnlockOnly(101);
            MikuPanXbox::save_extension[MikuPanXbox::SaveFields::ArmoredPhase] = 0;
            MikuPan::Xbox::ActivatePostWarriorDocument();
            return 1;
        }
        if (ene_wrk[wrk_no].dat_no == 4)
        {
            Mission04BindGhostLoad01Req();

            return 1;
        }
        else if (ene_wrk[wrk_no].dat_no == 6)
        {
            Mission04BindGhostLoad02Req();

            return 1;
        }
    }

    return 0;
}

int BindGhostLoad(void)
{
    const bool after_armored = bgst_wrk.rel_mot == MANMDL_ANM_CONTROL_TOUSHU && bgst_wrk.bg_no == 4;
    switch(bgst_wrk.load_mode)
    {
    case BGLOAD_MODE_REQ:
        bgst_wrk.load_mode = BGLOAD_MODE_START;
    break;
    case BGLOAD_MODE_START:
        if (after_armored)
        {
            ClearArmoredWarriorResources();
            DelDataLoadWrk(M900_ONNRYOU_MPK);
            DelDataLoadWrk(M037_TOUSHU_ANM);
            DelDataLoadWrk(SG037_TOUSHU_BD);
        }
        else if (bgst_wrk.rel_mot != 0xff)
        {
            motReleaseAniMdlBuf(bgst_wrk.rel_mot, (u_int *)bgst_wrk.mot_adr);
        }

        LoadReqToHostPointer(jene_dat[ingame_wrk.msn_no][bgst_wrk.bg_no].mdl_no + M000_MIKU_MDL,
                             (void *)bgst_wrk.mdl_adr);

        bgst_wrk.load_mode = BGLOAD_MODE_MDL;
    break;
    case BGLOAD_MODE_MDL:
        if (IsLoadEndAll() != 0)
        {
            motInitEnemyMdl((u_int *)bgst_wrk.mdl_adr, jene_dat[ingame_wrk.msn_no][bgst_wrk.bg_no].mdl_no);
            LoadEneDmgTex(jene_dat[ingame_wrk.msn_no][bgst_wrk.bg_no].mdl_no, (u_int *)(bgst_wrk.mot_adr + ENE_DMG_TEX_BASE_ADDRESS));

            LoadReqToHostPointer(jene_dat[ingame_wrk.msn_no][bgst_wrk.bg_no].anm_no + M000_MIKU_ANM,
                                 (void *)bgst_wrk.mot_adr);

            bgst_wrk.load_mode = BGLOAD_MODE_MOT;
        }
    break;
    case BGLOAD_MODE_MOT:
        if (IsLoadEndAll() != 0)
        {
            motInitEnemyAnm((u_int *)bgst_wrk.mot_adr, jene_dat[ingame_wrk.msn_no][bgst_wrk.bg_no].mdl_no, jene_dat[ingame_wrk.msn_no][bgst_wrk.bg_no].anm_no);
            SeFileLoadAndSet((jene_dat[ingame_wrk.msn_no][bgst_wrk.bg_no].se_no), bgst_wrk.se_adr);

            bgst_wrk.load_mode = BGLOAD_MODE_SE;
        }
    break;
    case BGLOAD_MODE_SE:
        if (IsLoadEndAll() != 0)
        {
            if (after_armored)
            {
                const auto& enemy = jene_dat[ingame_wrk.msn_no][bgst_wrk.bg_no];
                MSN_LOAD_DAT resources[] = {
                    {static_cast<u_short>(enemy.mdl_no + M000_MIKU_MDL), FILE_TYPE_ENE_MDL, 0, MODEL_ADDRESS},
                    {static_cast<u_short>(enemy.anm_no + M000_MIKU_ANM), FILE_TYPE_BENE_MOT,
                     static_cast<u_char>(enemy.mdl_no), ANIM_ADDRESS},
                    {static_cast<u_short>(enemy.se_no), FILE_TYPE_SE, 0, SE_ADDRNO_GHOST2},
                };
                for (auto& resource : resources)
                    SetDataLoadWrk(&resource);
            }
            bgst_wrk.load_mode = BGLOAD_MODE_END;
        }
    break;
    case BGLOAD_MODE_END:
        return 1;
    break;
    }

    return 0;
}
