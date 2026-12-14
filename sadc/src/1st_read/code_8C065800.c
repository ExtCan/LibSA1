#include "common.h"
#include "sa1/sa1.h"

/*
 * 1ST_READ 8C065800-8C0662D0 (chunk asm/1st_read/text/8C065800.src,
 * functions 1-7 of 7): SPRING (ground spring) and SPRINGB (air spring).
 *
 *  objexec_SPRING   mode 0: dest/disp, the collision (D_8C1BA884, CCL list
 *                   4, cwp->flag |= 0x800), the spring's phase scl.x = 180,
 *                   its speed scl.z = 0, the swing value.f = 0.5.
 *                   mode 1: counter.f (the squash) = -|value.f * sin(phase)|;
 *                   unless the debug flag D_8C19B468 is set the phase runs
 *                   on, the swing dies away (value.f = cos(..) * 0.6) and,
 *                   10 steps after the last launch, a touch by player 0 or 1
 *                   (hit_cwp->mytask) arms the launch: counter.f 0.1, smode =
 *                   the player, phase 270, speed 20, mode 2. Then the draw.
 *                   mode 2: SE 9, btimer 0, launch (8C065A98(tp, 0)), draw.
 *                   mode 3: 8C091BA4 (the SET object's removal).
 *  func_8C065A98    the launch, for player twp->smode: the top of the spring
 *                   is pos + (0, scl.y + 5, 0) turned by ang (D_8C1550AC is
 *                   the unturned point). Within 2..14 of it (xz), and unless
 *                   the player is fast (8C07CE58 >= 1) and the spring has
 *                   just launched (counter.f == 0.1), the player is pulled 2
 *                   units towards it; a fast player on a fresh launch is put
 *                   on it. SPRING (type 0) orders 8C07C720(pno, v) with v
 *                   the turned (0, scl.y + 5, 0); SPRINGB (type 1) orders
 *                   8C07C768(pno, scl.y + 5, &ang, scl.x) (scl.x, the
 *                   no-control time, clamped to 0 or more) after putting the
 *                   player on the spring's line. mode 1, counter.f 0.1, a
 *                   rumble (pno, 4, 15).
 *  func_8C065DDA    SPRING's dest: nothing
 *  func_8C065E00    SPRING's display: the base model D_8C1A40C0, the coil
 *                   D_8C1A3DD4 stretched by 1 + counter.f, the top
 *                   D_8C1A3988 raised by counter.f * 4
 *  objexec_SPRINGB  as SPRING, with the phase in timer.f, btimer 10 at start,
 *                   speed 15 at the turn, the launch 8C065A98(tp, 1) with
 *                   btimer 5 and the SE after the draw; the edit mode prints
 *                   two lines
 *  func_8C0661E0    SPRINGB's display (D_8C1A3574, D_8C1A3298, D_8C1A2E4C)
 *  func_8C0662CC    SPRINGB's dest: nothing
 */

extern CCL_INFO D_8C1BA884[];           /* SPRING: one shape */
extern CCL_INFO D_8C1BA8B8[];           /* SPRINGB: one shape */
extern NJS_POINT3 D_8C1550AC;           /* launch point template (y replaced by scl.y + 5) */
extern const char D_8C1550A0[];         /* "<- ADD YSPD" */
extern const char D_8C1550B8[];
extern NJS_MODEL D_8C1A40C0;            /* SPRING base */
extern NJS_OBJECT D_8C1A3DD4;           /* SPRING coil */
extern NJS_OBJECT D_8C1A3988;           /* SPRING top */
extern NJS_MODEL D_8C1A3574;            /* SPRINGB base */
extern NJS_OBJECT D_8C1A3298;           /* SPRINGB coil */
extern NJS_OBJECT D_8C1A2E4C;           /* SPRINGB top */
Sint32 func_8C099500(void);             /* njSetTexture of the object texlist (sa1/protos.h) */
void func_8C07C768(Uint8 pno, Float spd, Angle3 *ang, Sint16 tm);  /* code_8C07C738.c */
void func_8C109EAC(Sint32 pno, Sint32 a, Sint32 b, Sint32 c);      /* pad vibration */
void func_8C091BA4(task *tp);           /* SET object removal (code_8C091B8A.c) */
void func_8C02E7E4(void);

void func_8C065A98(task *tp, Uint8 type);
void func_8C065DDA(task *tp);
void func_8C065E00(task *tp);
void func_8C0661E0(task *tp);
void func_8C0662CC(task *tp);

void objexec_SPRING(task *tp)
{
    taskwk *twp;
    task *ptp;
    Uint8 i;

    twp = tp->twp;
    if (func_8C0919CC(tp)) {
        return;
    }
    switch (twp->mode) {
    case 0:
        tp->dest = func_8C065DDA;
        tp->disp = func_8C065E00;
        CCL_Init(tp, D_8C1BA884, 4, 1, 1);
        CWP(twp)->flag |= 0x800;
        twp->scl.x = 180.0f;
        twp->scl.z = 0.0f;
        twp->value.f = 0.5f;
        twp->mode = 1;
        break;
    case 1:
        twp->counter.f = -_builtin_fabsf(twp->value.f * njSin(SA1_FTOI(twp->scl.x * 182.04444f)));
        if (func_8C042DC4(tp)) {
            njPrintC(0x00110014, D_8C1550A0);
        }
        if (D_8C19B468 == 0) {
            twp->scl.x += twp->scl.z;
            if (twp->scl.x >= 290.0f && twp->scl.z + 290.0f > twp->scl.x) {
                twp->scl.z = 18.0f;
            }
            twp->value.f = njCos(SA1_FTOI((twp->scl.x + -180.0f) * 18.2044415f)) * 0.59999998f;
            if (twp->value.f < 0.0f) {
                twp->scl.x = 180.0f;
                twp->scl.z = 0.0f;
            }
            twp->btimer++;
            if (twp->btimer > 10) {
                if (CWP(twp)->flag & 2) {
                    CWP(twp)->flag &= 0xFFFD;
                    for (i = 0; i < 2; i++) {
                        ptp = GetPlayerTaskPointer(i);
                        if (CWP(twp)->hit_cwp->mytask == ptp) {
                            twp->counter.f = 0.099999996f;
                            twp->smode = i;
                            twp->scl.z = 20.0f;
                            twp->scl.x = 270.0f;
                            twp->mode = 2;
                            break;
                        }
                    }
                }
                if (twp->mode != 2) {
                    CCL_Entry(twp);
                }
            }
            if (twp->btimer > 50) {
                twp->btimer = 50;
            }
        }
        func_8C065E00(tp);
        break;
    case 2:
        func_8C0940DA(9, 0, 0, 0);
        twp->btimer = 0;
        func_8C065A98(tp, 0);
        func_8C065E00(tp);
        break;
    case 3:
        func_8C091BA4(tp);
        break;
    }
}

/*
 * NON_MATCHING: complete and functionally faithful (5 FMACs, as the
 * original). Same instruction count as the original (362 vs 363) and the
 * same blocks; the register allocation differs (the original keeps
 * SetInputP in R10, the type in R8 and dx, dz, 5.0, dist in FR12-FR15).
 * Shapes needed: a block-local Angle array in each SPRINGB leaf (no
 * hoisted base pointer) and twp->mode = 1 in every leaf. Verified in a
 * routed harness (LANDING.md).
 */
#ifdef NON_MATCHING
void func_8C065A98(task *tp, Uint8 type)
{
    NJS_POINT3 base;
    NJS_POINT3 pos;
    NJS_POINT3 v;
    Float spd;
    taskwk *twp;
    taskwk *ptwp;
    Float dx;
    Float dy;
    Float dz;
    Float dist;
    Uint8 pno;

    twp = tp->twp;
    base = D_8C1550AC;
    ptwp = playertwp[twp->smode];
    base.y = twp->scl.y + 5.0f;
    njPushMatrix(D_8C67C640);
    twp->ang.z ? njRotateZ(NULL, twp->ang.z) : (void)0;
    twp->ang.x ? njRotateX(NULL, twp->ang.x) : (void)0;
    twp->ang.y ? njRotateY(NULL, twp->ang.y) : (void)0;
    njCalcPoint(NULL, &base, &v);
    njPopMatrix(1);
    pos.x = twp->pos.x + v.x;
    pos.y = twp->pos.y + v.y;
    pos.z = twp->pos.z + v.z;
    if (ptwp == NULL) {
        return;
    }
    pno = twp->smode;
    dx = pos.x - ptwp->pos.x;
    dy = _builtin_fabsf(pos.y - ptwp->pos.y);
    dz = pos.z - ptwp->pos.z;
    dist = njSqrt(SA1_FMAC(dx, dx, dz * dz));
    func_8C07CE58(pno, &spd);
    if (spd < 1.0f || twp->counter.f != 0.099999996f) {
        if (dist < 14.0f && dist >= 2.0f) {
            SetInputP(pno, 12);
            dx /= dist;
            dz /= dist;
            ptwp->pos.x = SA1_FMAC(2.0f, dx, ptwp->pos.x);
            ptwp->pos.z = SA1_FMAC(2.0f, dz, ptwp->pos.z);
            SetInputP(pno, 24);
            if (type == 0) {
                func_8C07C720(pno, v.x, v.y, v.z);
                twp->mode = 1;
            } else {
                Angle ang[3];

                ang[0] = twp->ang.x;
                ang[1] = twp->ang.y;
                ang[2] = twp->ang.z;
                ptwp->pos.x = pos.x;
                ptwp->pos.y = SA1_FMAC(0.79999997f, v.y, twp->pos.y);
                ptwp->pos.z = pos.z;
                if (twp->scl.x <= 0.0f) {
                    twp->scl.x = 0.0f;
                }
                func_8C07C768(pno, twp->scl.y + 5.0f, (Angle3 *)ang, SA1_FTOI(twp->scl.x));
                twp->mode = 1;
            }
        } else {
            if (type == 0) {
                func_8C07C720(pno, v.x, v.y, v.z);
                twp->mode = 1;
            } else {
                Angle ang[3];

                ang[0] = twp->ang.x;
                ang[1] = twp->ang.y;
                ang[2] = twp->ang.z;
                ptwp->pos.x = pos.x;
                ptwp->pos.y = SA1_FMAC(0.79999997f, v.y, twp->pos.y);
                ptwp->pos.z = pos.z;
                if (twp->scl.x <= 0.0f) {
                    twp->scl.x = 0.0f;
                }
                func_8C07C768(pno, twp->scl.y + 5.0f, (Angle3 *)ang, SA1_FTOI(twp->scl.x));
                twp->mode = 1;
            }
        }
    } else {
        SetInputP(pno, 12);
        ptwp->pos = pos;
        SetInputP(pno, 24);
        if (type == 0) {
            func_8C07C720(pno, v.x, v.y, v.z);
            twp->mode = 1;
        } else {
            Angle ang[3];

            ang[0] = twp->ang.x;
            ang[1] = twp->ang.y;
            ang[2] = twp->ang.z;
            if (twp->scl.x <= 0.0f) {
                twp->scl.x = 0.0f;
            }
            func_8C07C768(pno, twp->scl.y + 5.0f, (Angle3 *)ang, SA1_FTOI(twp->scl.x));
            twp->mode = 1;
        }
    }
    twp->counter.f = 0.099999996f;
    func_8C109EAC(pno, 4, 15, 0);
}
#else
ASM_STUB(void func_8C065A98(task *tp, Uint8 type))
#endif

void func_8C065DDA(task *tp)
{
}

/*
 * NON_MATCHING: complete; 2 words differ: the original loads func_8C03700C
 * into R12 before &D_8C1A40C0 into R4 at the first draw.
 */
#ifdef NON_MATCHING
void func_8C065E00(task *tp)
{
    taskwk *twp;
    NJS_OBJECT *obj;

    twp = tp->twp;
    func_8C099500();
    njPushMatrix(NULL);
    njTranslate(NULL, twp->pos.x, twp->pos.y, twp->pos.z);
    twp->ang.z ? njRotateZ(NULL, twp->ang.z) : (void)0;
    twp->ang.x ? njRotateX(NULL, twp->ang.x) : (void)0;
    twp->ang.y ? njRotateY(NULL, twp->ang.y) : (void)0;
    func_8C03700C(&D_8C1A40C0);
    njPushMatrix(NULL);
    obj = &D_8C1A3DD4;
    njTranslate(NULL, obj->pos[0], obj->pos[1], obj->pos[2]);
    njScale(NULL, 1.0f, twp->counter.f + 1.0f, 1.0f);
    func_8C03700C(obj->model);
    func_8C02E7E4();
    obj = &D_8C1A3988;
    njTranslate(NULL, obj->pos[0], obj->pos[1], obj->pos[2]);
    njTranslate(NULL, 0.0f, twp->counter.f * 4.0f, 0.0f);
    func_8C03700C(obj->model);
    njPopMatrix(1);
    njPopMatrix(1);
}
#else
ASM_STUB(void func_8C065E00(task *tp))
#endif

void objexec_SPRINGB(task *tp)
{
    taskwk *twp;
    task *ptp;
    Uint8 i;

    twp = tp->twp;
    if (func_8C0919CC(tp)) {
        return;
    }
    switch (twp->mode) {
    case 0:
        tp->dest = func_8C0662CC;
        tp->disp = func_8C0661E0;
        CCL_Init(tp, D_8C1BA8B8, 4, 1, 1);
        CWP(twp)->flag |= 0x800;
        twp->timer.f = 180.0f;
        twp->scl.z = 0.0f;
        twp->value.f = 0.5f;
        twp->btimer = 10;
        twp->mode = 1;
        break;
    case 1:
        twp->counter.f = -_builtin_fabsf(twp->value.f * njSin(SA1_FTOI(twp->timer.f * 182.04444f)));
        if (func_8C042DC4(tp)) {
            njPrintC(0x00110013, D_8C1550B8);
            njPrintC(0x00110014, D_8C1550A0);
        }
        if (D_8C19B468 == 0) {
            twp->timer.f += twp->scl.z;
            if (twp->timer.f >= 290.0f && twp->scl.z + 290.0f > twp->timer.f) {
                twp->scl.z = 15.0f;
            }
            twp->value.f = njCos(SA1_FTOI((twp->timer.f + -180.0f) * 18.2044415f)) * 0.59999998f;
            if (twp->value.f < 0.0f) {
                twp->timer.f = 180.0f;
                twp->scl.z = 0.0f;
            }
            twp->btimer++;
            if (twp->btimer > 10) {
                if (CWP(twp)->flag & 2) {
                    CWP(twp)->flag &= 0xFFFD;
                    for (i = 0; i < 2; i++) {
                        ptp = GetPlayerTaskPointer(i);
                        if (CWP(twp)->hit_cwp->mytask == ptp) {
                            twp->counter.f = 0.099999996f;
                            twp->smode = i;
                            twp->scl.z = 20.0f;
                            twp->timer.f = 270.0f;
                            twp->mode = 2;
                            break;
                        }
                    }
                }
                if (twp->mode != 2) {
                    CCL_Entry(twp);
                }
            }
            if (twp->btimer > 50) {
                twp->btimer = 50;
            }
        }
        func_8C0661E0(tp);
        break;
    case 2:
        twp->btimer = 5;
        func_8C065A98(tp, 1);
        func_8C0661E0(tp);
        func_8C0940DA(9, 0, 0, 0);
        break;
    case 3:
        func_8C091BA4(tp);
        break;
    }
}

/*
 * NON_MATCHING: complete; 11 words differ: the original has njPushMatrix
 * in R11 and func_8C03700C in R12 (swapped here). The unused v keeps the
 * original's 16-byte frame.
 */
#ifdef NON_MATCHING
void func_8C0661E0(task *tp)
{
    NJS_POINT3 v;
    taskwk *twp;
    NJS_OBJECT *obj;

    twp = tp->twp;
    func_8C099500();
    njPushMatrix(NULL);
    njTranslate(NULL, twp->pos.x, twp->pos.y, twp->pos.z);
    twp->ang.z ? njRotateZ(NULL, twp->ang.z) : (void)0;
    twp->ang.x ? njRotateX(NULL, twp->ang.x) : (void)0;
    twp->ang.y ? njRotateY(NULL, twp->ang.y) : (void)0;
    func_8C03700C(&D_8C1A3574);
    njPushMatrix(NULL);
    obj = &D_8C1A3298;
    njTranslate(NULL, obj->pos[0], obj->pos[1], obj->pos[2]);
    njPushMatrix(NULL);
    obj = &D_8C1A2E4C;
    njTranslate(NULL, obj->pos[0], obj->pos[1], obj->pos[2]);
    njTranslate(NULL, 0.0f, twp->counter.f * 4.0f, 0.0f);
    func_8C03700C(obj->model);
    njPopMatrix(1);
    obj = &D_8C1A3298;
    njScale(NULL, 1.0f, twp->counter.f + 1.0f, 1.0f);
    func_8C03700C(obj->model);
    njPopMatrix(1);
    njPopMatrix(1);
}
#else
ASM_STUB(void func_8C0661E0(task *tp))
#endif

void func_8C0662CC(task *tp)
{
}
