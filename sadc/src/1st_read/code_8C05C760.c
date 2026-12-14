#include "common.h"
#include "sa1/sa1.h"

/*
 * 1ST_READ 8C05C760-8C05D046 (chunk asm/1st_read/text/8C05C760.src,
 * functions 1-8 of 8): O IRONB's chain links, and O FeBJG, the iron ball
 * that rises and drops on the ground.
 *
 *  func_8C05C760    a link's display (not when the post's smode bit 2): the
 *                   link model (counter.ptr, an NJS_OBJECT), in the post's
 *                   frame turned by the ball's swing; the odd links (scl.y
 *                   set) turned by 0x4000 in z.
 *  func_8C05C808    a link's exec: its place = the post + the frame applied
 *                   to (0, 0, scl.x) turned by the ball's swing; CCL_Entry
 *                   and 8C058D3C outside the edit mode; the draw.
 *  objexec_O_FeBJG  the first exec: model Iron_Ball, CCL list 4
 *                   (D_8C1B9A58); the ground height timer.f = pos.y; the
 *                   height scl.x and the rise speed scl.y made positive;
 *                   dest 8C05CDD8, exec 8C05C9CA, disp 8C05CD40; with ang.z
 *                   == 1 ("ground move") smode is a ground-test phase 0..8
 *                   shared by all such balls (D_8C1BF0F8), else -1; stage
 *                   0x0302 calls the STG03 overlay's 0x0C907998.
 *  func_8C05C9CA    the exec: mode 0 rises by scl.y to scl.x (the height
 *                   above the ground in scl.z); 1 waits 31 steps; 2 falls,
 *                   0.1 per step faster up to 4, on the ground: mode 3, a
 *                   ring of 16 dust puffs (8C05CF52), SE 701; 3 waits 31
 *                   steps, mode 0. With "ground move" the ground below is
 *                   looked up every 9 steps when the camera is within 400:
 *                   within 8 of the old height it is followed, else the ball
 *                   rolls away (exec 8C05CDDC). pos.y = ground + scl.z;
 *                   CCL_Entry, 8C058D3C. Edit mode: five lines and two debug
 *                   shapes. Then the draw and the children.
 *  func_8C05CD40    the display: the ball, its shadow on the ground (timer.f
 *                   + 0.3), smaller the higher it is.
 *  func_8C05CDD8    dest: nothing.
 *  func_8C05CDDC    the roll-away exec: a random direction ang.x, a hop
 *                   2.4, 120 steps of rolling (speed 2, spin 0x444, gravity
 *                   0.12, bounces of -0.8 on the ground looked up every 9
 *                   steps), then removed (8C091BA4).
 *  func_8C05CF52    a ring of n dust puffs (8C0465E0) at r from pos, scaled
 *                   by s.
 */

extern NJS_MODEL Iron_Ball;             /* the ball */
extern NJS_MODEL Debug_Cylinder;        /* debug shape (8C199918) */
extern NJS_MODEL Debug_Sphere;          /* debug shape (8C199518; sa1/collision.h declares it the same way) */
extern CCL_INFO D_8C1B9A58[];           /* the ball: one shape */
extern Sint32 D_8C1BF0F8;               /* the next ground-test phase of the FeBJG balls, 0..8 */
extern NJS_POINT3 D_8C154C1C;           /* a dust puff's velocity */
extern NJS_POINT3 D_8C154C28;           /* a dust puff's offset (z replaced by r) */
extern const char D_8C154BD8[];         /* "-> ROTATION Y" */
extern const char D_8C154BE8[];         /* "=1:Ground Move" */
extern const char D_8C154B68[];         /* "-> Y TRANS RANGE" */
extern const char D_8C154BF8[];         /* "-> Y TRANS SPEED" */
extern const char D_8C154C0C[];         /* "Be Sure To Land" */

void func_8C05695C(Uint32 a, Uint32 b);                 /* clear draw flag bits (sa1/protos.h) */
Sint32 func_8C099500(void);                             /* njSetTexture of the object texlist (sa1/protos.h) */
void func_8C091BA4(task *tp);                           /* SET object removal (code_8C091B8A.c) */
void func_8C0465E0(NJS_POINT3 *pos, NJS_POINT3 *spd, Float scl); /* a dust puff (code_8C0465E0.c) */

/* Function of the STG03 (Twinkle Park) overlay (overlays load at
 * 0x0C900000), called with the task in stage 0x0302 (as the item box does,
 * code_8C05D0A0.c). PC: provided by the overlay loader (libsa1: void
 * policy). */
#if defined(TARGET_PC)
extern void func_0C907998(task *tp);
#define STG03_FUNC_0C907998 func_0C907998
#else
#define STG03_FUNC_0C907998 ((TaskFuncPtr)0x0C907998)
#endif

void func_8C05C760(task *tp);
void func_8C05C808(task *tp);
void func_8C05C9CA(task *tp);
void func_8C05CD40(task *tp);
void func_8C05CDD8(task *tp);
void func_8C05CDDC(task *tp);
void func_8C05CF52(NJS_POINT3 *pos, Uint8 n, Float r, Float s);

void func_8C05C760(task *tp)
{
    taskwk *twp;
    taskwk *btwp;
    taskwk *ptwp;

    twp = tp->twp;
    btwp = tp->ptp->twp;
    ptwp = tp->ptp->ptp->twp;
    if (ptwp->smode & 4) {
        return;
    }
    func_8C056926();
    func_8C05695C(0, 0x80000);
    func_8C099500();
    njPushMatrix(NULL);
    njTranslateV(NULL, &twp->pos);
    ptwp->ang.z ? njRotateZ(NULL, ptwp->ang.z) : (void)0;
    ptwp->ang.x ? njRotateX(NULL, ptwp->ang.x) : (void)0;
    btwp->ang.y ? njRotateY(NULL, btwp->ang.y) : (void)0;
    if (twp->scl.y != 0.0f) {
        njRotateZ(NULL, 0x4000);
    }
    func_8C03700C(((NJS_OBJECT *)twp->counter.ptr)->model);
    njPopMatrix(1);
    func_8C056938();
}

void func_8C05C808(task *tp)
{
    taskwk *twp;
    taskwk *btwp;
    taskwk *ptwp;
    NJS_POINT3 v;

    twp = tp->twp;
    btwp = tp->ptp->twp;
    ptwp = tp->ptp->ptp->twp;
    v.x = v.y = 0.0f;
    v.z = twp->scl.x;
    njPushMatrix(D_8C67C640);
    ptwp->ang.z ? njRotateZ(NULL, ptwp->ang.z) : (void)0;
    ptwp->ang.x ? njRotateX(NULL, ptwp->ang.x) : (void)0;
    btwp->ang.y ? njRotateY(NULL, btwp->ang.y) : (void)0;
    njCalcVector(NULL, &v, &twp->pos);
    njAddVector(&twp->pos, &ptwp->pos);
    njPopMatrix(1);
    if (!func_8C042DC4(tp)) {
        CCL_Entry(twp);
        func_8C058D3C(twp, NULL);
    }
    func_8C05C760(tp);
}

void objexec_O_FeBJG(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    twp->counter.ptr = &Iron_Ball;
    if (!func_8C042DC4(tp)) {
        CCL_Init(tp, D_8C1B9A58, 4, 1, 1);
    }
    twp->timer.f = twp->pos.y;
    twp->scl.x = _builtin_fabsf(twp->scl.x);
    twp->scl.y = _builtin_fabsf(twp->scl.y);
    tp->dest = func_8C05CDD8;
    tp->exec = func_8C05C9CA;
    tp->disp = func_8C05CD40;
    if (twp->ang.z == 1) {
        twp->smode = D_8C1BF0F8;
        D_8C1BF0F8++;
        if (D_8C1BF0F8 > 8) {
            D_8C1BF0F8 = 0;
        }
    } else {
        twp->smode = -1;
    }
    if (GetStageNumber() == 0x302) {
        STG03_FUNC_0C907998(tp);
    }
}

/*
 * NON_MATCHING: complete; same blocks, same calls, 337 words both, but the
 * allocation differs: the original keeps 1.0 in FR14 and 0.0 in FR15 (here
 * swapped), loads scl.z again for mode 0's test, evaluates the camera
 * distance's arguments x first and keeps the camera pointer in R4 (here
 * z first and R11). Verified: LANDING.md.
 */
#ifdef NON_MATCHING
void func_8C05C9CA(task *tp)
{
    taskwk *twp;
    Angle3 a;
    Float h;
    Float f;
    Float g;
    Float y;

    twp = tp->twp;
    if (func_8C0919CC(tp)) {
        return;
    }
    twp->scl.x = _builtin_fabsf(twp->scl.x);
    twp->scl.y = _builtin_fabsf(twp->scl.y);
    switch (twp->mode) {
    case 0:
        twp->scl.z += twp->scl.y;
        if (!(twp->scl.x > twp->scl.z)) {
            twp->scl.z = twp->scl.x;
            twp->mode = 1;
            twp->wtimer = 0;
        }
        break;
    case 1:
        if (twp->wtimer++ > 30) {
            twp->mode = 2;
            twp->wtimer = 0;
        }
        break;
    case 2:
        f = (Float)twp->wtimer * 0.099999996f;
        if (f > 4.0f) {
            f = 4.0f;
        }
        twp->scl.z -= f;
        if (!(twp->scl.z > 0.0f)) {
            twp->scl.z = 0.0f;
            twp->mode = 3;
            twp->wtimer = 0;
            func_8C05CF52(&twp->pos, 16, 12.0f, 1.0f);
            func_8C09413A(701, 0, 0, 0, twp->pos.x, twp->pos.y, twp->pos.z);
        } else {
            twp->wtimer++;
        }
        break;
    case 3:
    default:
        if (twp->wtimer++ > 30) {
            twp->mode = 0;
            twp->wtimer = 0;
        }
        break;
    }
    if (!func_8C042DC4(tp)) {
        if (twp->smode >= 0) {
            twp->smode--;
            if (twp->smode == -1) {
                twp->smode = 8;
                if (160000.0f > func_8C02CF68(camera_twp->pos.x - twp->pos.x, camera_twp->pos.y - twp->pos.y,
                                              camera_twp->pos.z - twp->pos.z)) {
                    g = GetShadowPos(twp->pos.x, twp->pos.y + 10.0f, twp->pos.z, &a);
                    if (8.0f > _builtin_fabsf(g - twp->timer.f)) {
                        twp->timer.f = g;
                    } else {
                        tp->exec = func_8C05CDDC;
                        twp->mode = 0;
                    }
                }
            }
        }
        twp->pos.y = twp->scl.z + twp->timer.f;
        CCL_Entry(twp);
        func_8C058D3C(twp, NULL);
    } else {
        twp->timer.f = twp->pos.y;
        y = twp->scl.z + twp->timer.f;
        njPrintC(0x00110011, D_8C154BD8);
        njPrintC(0x00110012, D_8C154BE8);
        njPrintC(0x00110013, D_8C154B68);
        njPrintC(0x00110014, D_8C154BF8);
        njPrintC(0x00110016, D_8C154C0C);
        h = twp->scl.x * 0.049999998f;
        njPushMatrix(NULL);
        njTranslate(NULL, twp->pos.x, SA1_FMAC(0.5f, twp->scl.x, twp->timer.f), twp->pos.z);
        njScale(NULL, 1.0f, h, 1.0f);
        func_8C043A20(0.099999996f, 0.39999998f, 1.0f, 0.19999999f);
        func_8C036F12(&Debug_Cylinder);
        njPopMatrix(1);
        njPushMatrix(NULL);
        njTranslate(NULL, twp->pos.x, y, twp->pos.z);
        func_8C043A20(0.099999996f, 1.0f, 0.39999998f, 0.79999997f);
        func_8C036F12(&Debug_Sphere);
        njPopMatrix(1);
        func_8C043A20(0.0f, 0.0f, 0.0f, 0.0f);
    }
    func_8C05CD40(tp);
    func_8C098E98(tp);
}
#else
ASM_STUB(void func_8C05C9CA(task *tp))
#endif

void func_8C05CD40(task *tp)
{
    taskwk *twp;
    NJS_POINT3 p;

    twp = tp->twp;
    func_8C056926();
    func_8C05695C(0, 0x80000);
    func_8C099500();
    njPushMatrix(NULL);
    njTranslateV(NULL, &twp->pos);
    twp->ang.y ? njRotateY(NULL, twp->ang.y) : (void)0;
    func_8C036F12((NJS_MODEL *)twp->counter.ptr);
    njPopMatrix(1);
    func_8C056938();
    p.x = twp->pos.x;
    p.y = twp->timer.f + 0.29999999f;
    p.z = twp->pos.z;
    func_8C0922EE(&twp->ang, &p, 2.0f / SA1_FMAC(0.03f, _builtin_fabsf(twp->pos.y - twp->timer.f), 1.0f));
}

void func_8C05CDD8(task *tp)
{
}

void func_8C05CDDC(task *tp)
{
    taskwk *twp;
    Angle3 a;
    Float k;

    twp = tp->twp;
    switch (twp->mode) {
    case 0:
        twp->mode = 1;
        twp->ang.x = SA1_FTOI((Float)rand() * 1.9999999f);
        twp->scl.y = 2.3999999f;
        twp->wtimer = 120;
        func_8C05CD40(tp);
        break;
    case 1:
        twp->smode--;
        if (twp->smode == -1) {
            twp->smode = 8;
            twp->timer.f = GetShadowPos(twp->pos.x, twp->pos.y, twp->pos.z, &a);
        }
        twp->ang.y += 0x444;
        twp->wtimer--;
        k = 1.0f;
        if (!(twp->wtimer > 0)) {
            twp->mode = 4;
        }
        k += k;
        twp->scl.x = njSin(twp->ang.x) * k;
        twp->scl.z = njCos(twp->ang.x) * k;
        twp->scl.y -= 0.12f;
        twp->pos.x += twp->scl.x;
        twp->pos.y += twp->scl.y;
        twp->pos.z += twp->scl.z;
        if (!(twp->timer.f < twp->pos.y)) {
            twp->scl.y *= -0.79999997f;
        }
        func_8C05CD40(tp);
        break;
    case 4:
        func_8C091BA4(tp);
        break;
    }
}

void func_8C05CF52(NJS_POINT3 *pos, Uint8 n, Float r, Float s)
{
    NJS_POINT3 a;
    NJS_POINT3 b;
    NJS_POINT3 c;
    NJS_POINT3 d;
    Angle step;
    Angle ang;
    Uint8 i;

    a = D_8C154C1C;
    b = D_8C154C28;
    step = SA1_DIV(0x10000, n);
    ang = 0;
    b.z = r;
    njPushMatrix(NULL);
    njUnitMatrix(NULL);
    a.y *= s;
    a.z *= s;
    for (i = 0; i < n; i++) {
        ang ? njRotateY(NULL, ang) : (void)0;
        njCalcPoint(NULL, &b, &c);
        njCalcVector(NULL, &a, &d);
        c.x += pos->x;
        c.y += pos->y;
        c.z += pos->z;
        func_8C0465E0(&c, &d, s);
        ang += step;
    }
    njPopMatrix(1);
}
