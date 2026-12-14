#include "common.h"
#include "sa1/sa1.h"

/*
 * 1ST_READ 8C059A80-8C059DD6 (chunk asm/1st_read/text/8C059A80.src,
 * functions 1-3 of 3): O AXPNL, the dash panel.
 *
 *  func_8C059A80    display: the panel's action D_8C1A6470 at frame
 *                   timer.f (when 8C038D00 says it can be seen, radius 30),
 *                   turned by ang.z, ang.x and ang.y + 0x8000; the frame
 *                   runs on unless the debug check 8C042DC4 or the game mode
 *                   test 8C04FE40 says otherwise
 *  func_8C059B42    dest: FreeTask
 *  objexec_O_AXPNL  mode 0: smode 13, the action, disp/dest, the collision
 *                   (D_8C1B9674, CCL list 4); scl.x (speed) defaults to 14,
 *                   scl.y (no-control time) to 60 when 0 or lower.
 *                   mode 1: draw, count value.l (the time left of the last
 *                   push) down, and when player n (hit_cwp->id 0) touches it
 *                   on the ground (flag & 1), unless it pushed the same
 *                   player last time and value.l is still running: order
 *                   8C07C8E0(n, (scl.x, D_8C154AD8.y, .z), &ang, value.l =
 *                   ceilf(scl.y)), SE 699, rumble (n, 4, 15), smode = n,
 *                   and for E-102 (character 6) 8C0D325E(n). Then
 *                   CCL_Entry. In the edit mode (8C042DC4) it prints its
 *                   help text instead.
 */

extern NJS_ACTION D_8C1A6470;           /* dash panel action */
extern CCL_INFO D_8C1B9674[];           /* one shape */
extern NJS_POINT3 D_8C154AD8;           /* push speed template (x replaced by scl.x) */
extern const char D_8C154A88[];         /* "SCL_X IS FOR SPEED." */
extern const char D_8C154A9C[];         /* "IF 0.0F OR LOWER," */
extern const char D_8C154AB0[];         /* "IT'S " */
extern const char D_8C154AB8[];
extern const char D_8C154ABC[];         /* "SCL_Y IS FOR DISABLE TIME." */
Sint32 func_8C099500(void);             /* njSetTexture of the object texlist (sa1/protos.h) */
void func_8C640F38(Int loc, Float value, Int digits);  /* debug print of a float (SDK; njPrintF's argument order) */
void func_8C07C8E0(Uint8 pno, NJS_POINT3 *spd, Angle3 *ang, Sint16 tm);   /* code_8C07C738.c */
void func_8C109EAC(Sint32 pno, Sint32 a, Sint32 b, Sint32 c);              /* pad vibration */
void func_8C0D325E(Sint32 pno);         /* E-102: playertwp[pno]->mode = 45 (code_8C0D2EC0.c) */

void func_8C059A80(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (func_8C038D00(twp->pos.x, twp->pos.y, twp->pos.z, 30.0f)) {
        func_8C099500();
        njPushMatrix(NULL);
        njTranslateV(NULL, &twp->pos);
        twp->ang.z ? njRotateZ(NULL, twp->ang.z) : (void)0;
        twp->ang.x ? njRotateX(NULL, twp->ang.x) : (void)0;
        (twp->ang.y + 0x8000) ? njRotateY(NULL, twp->ang.y + 0x8000) : (void)0;
        func_8C040942(twp->counter.ptr, twp->timer.f);
        njPopMatrix(1);
        if (!func_8C042DC4(tp) && !func_8C04FE40()) {
            if ((twp->timer.f += 1.0f) >= (Float)((NJS_ACTION *)twp->counter.ptr)->motion->nbFrame) {
                twp->timer.f = 0.0f;
            }
        }
    }
}

void func_8C059B42(task *tp)
{
    FreeTask(tp);
}

/*
 * NON_MATCHING: complete; 4 words differ, all in mode 0: the original loads
 * &D_8C1A6470 into R3 before the constant 1 for the mode store goes into R2
 * (this compiles the other way round). 120 orders of the five mode-0 stores,
 * arrays and casts were tried. Verified in a routed harness (LANDING.md).
 */
#ifdef NON_MATCHING
void objexec_O_AXPNL(task *tp)
{
    taskwk *twp;
    Angle ang[3];
    NJS_POINT3 spd;
    Sint8 pno;

    twp = tp->twp;
    if (func_8C0919CC(tp)) {
        return;
    }
    if (func_8C042DC4(tp)) {
        njPrintC(0x00140005, D_8C154A88);
        njPrintC(0x00140006, D_8C154A9C);
        njPrintC(0x00140007, D_8C154AB0);
        func_8C640F38(0x00190007, 14.0f, 2);
        njPrintC(0x00210007, D_8C154AB8);
        njPrintC(0x00140008, D_8C154ABC);
        njPrintC(0x00140009, D_8C154A9C);
        njPrintC(0x0014000A, D_8C154AB0);
        func_8C640F38(0x0019000A, 60.0f, 2);
        njPrintC(0x0021000A, D_8C154AB8);
        twp->counter.ptr = &D_8C1A6470;
        func_8C059A80(tp);
        return;
    }
    switch (twp->mode) {
    case 0:
        twp->mode = 1;
        twp->smode = 13;
        twp->counter.ptr = &D_8C1A6470;
        tp->dest = func_8C059B42;
        tp->disp = func_8C059A80;
        CCL_Init(tp, D_8C1B9674, 4, 1, 1);
        if (twp->scl.x <= 0.0f) {
            twp->scl.x = 14.0f;
        }
        if (twp->scl.y <= 0.0f) {
            twp->scl.y = 60.0f;
        }
        break;
    case 1:
        func_8C059A80(tp);
        if (twp->value.l > 0) {
            twp->value.l--;
        }
        if (func_8C042DC4(tp)) {
            break;
        }
        if ((CWP(twp)->flag & 2) && CWP(twp)->hit_cwp->id == 0) {
            pno = CWP(twp)->hit_cwp->mytask->twp->counter.b[0];
            if ((playertwp[pno]->flag & 1)
                && (twp->value.l == 0 || twp->smode != pno)) {
                spd = D_8C154AD8;
                spd.x = twp->scl.x;
                ang[0] = twp->ang.x;
                ang[1] = twp->ang.y;
                ang[2] = twp->ang.z;
                twp->value.l = SA1_FTOI(func_8C10D148(twp->scl.y));
                func_8C07C8E0(pno, &spd, (Angle3 *)ang, twp->value.l);
                func_8C0940DA(699, 0, 0, 0);
                func_8C109EAC(pno, 4, 15, 0);
                twp->smode = pno;
                if ((Uint8)playertwp[pno]->counter.b[1] == 6) {
                    func_8C0D325E(pno);
                }
            }
        }
        CCL_Entry(twp);
        break;
    case 2:
        break;
    }
}
#else
ASM_STUB(void objexec_O_AXPNL(task *tp))
#endif
