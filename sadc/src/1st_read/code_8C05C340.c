#include "common.h"
#include "sa1/sa1.h"

/*
 * 1ST_READ 8C05C340-8C05C6F4 (chunk asm/1st_read/text/8C05C340.src,
 * functions 1-6 of 6): O IRONB's dest and its ball children.
 *
 *  func_8C05C340  the post's dest: the moving land unregistered and freed
 *                 (when there is one), then 8C098E60 (the children).
 *  func_8C05C36A  a ball child's first exec: its model Iron_Ball in
 *                 counter.ptr, CCL list 4 (D_8C1B9A58); chain links
 *                 (8C05C6BA) at 6, 10, 14 ... along the arm while the index
 *                 is below the post's scl.x + 7, every odd one turned
 *                 (scl.y = 1); then dest 8C05C6B6, exec 8C05C560, disp
 *                 8C05C41A.
 *  func_8C05C41A  a ball's display: the ball, turned by its swing ang.y +
 *                 0x2000 inside the post's frame; its shadow at the stored
 *                 ground height scl.z unless the post's smode bit 2.
 *  func_8C05C560  a ball's exec: its place = the post + the post's frame
 *                 applied to (0, 0, (scl.x + 6) * 4 + 16) turned by its own
 *                 ang.y; the ground below it (GetShadowPos) every 40 steps
 *                 until one is found (smode bit 8; bit 0x10 every step);
 *                 CCL_Entry, the held-object step 8C058D3C and the loop SE
 *                 700 outside the edit mode; the draw; the links unless the
 *                 post's smode bit 2; the swing turns by the post's ang.y.
 *  func_8C05C6B6  the children's dest: nothing.
 *  func_8C05C6BA  a chain link's first exec: model Iron_Ball_Ring, CCL
 *                 list 4 (D_8C1B9A8C); dest 8C05C6B6, exec 8C05C808, disp
 *                 8C05C760.
 */

extern NJS_MODEL Iron_Ball;             /* the ball */
extern NJS_MODEL Iron_Ball_Ring;        /* a chain link */
extern CCL_INFO D_8C1B9A58[];           /* the ball: one shape */
extern CCL_INFO D_8C1B9A8C[];           /* a link: one shape */

void func_8C052A5E(NJS_OBJECT *obj);                    /* free a pooled NJS_OBJECT (code_8C052A00.c) */
void func_8C052940(task *tp, NJS_OBJECT *obj);          /* unregister moving land (code_8C052518.c) */
void func_8C05695C(Uint32 a, Uint32 b);                 /* clear draw flag bits (sa1/protos.h) */
Sint32 func_8C099500(void);                             /* njSetTexture of the object texlist (sa1/protos.h) */
void func_8C0943E0(Sint32 se, void *owner, Sint32 pri, Sint32 volofs, Sint32 timer,
                   Float x, Float y, Float z);          /* positional SE of an owner (code_8C07B500.c) */
void func_8C05C760(task *tp);                           /* a link's display (code_8C05C760.c) */
void func_8C05C808(task *tp);                           /* a link's exec (code_8C05C760.c) */

void func_8C05C36A(task *tp);
void func_8C05C41A(task *tp);
void func_8C05C560(task *tp);
void func_8C05C6B6(task *tp);
void func_8C05C6BA(task *tp);

void func_8C05C340(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (twp->counter.ptr != NULL) {
        func_8C052940(tp, (NJS_OBJECT *)twp->counter.ptr);
        func_8C052A5E((NJS_OBJECT *)twp->counter.ptr);
    }
    func_8C098E60(tp);
}

void func_8C05C36A(task *tp)
{
    taskwk *ptwp;
    task *ctp;
    taskwk *twp;
    Float z;
    Sint32 i;

    twp = tp->twp;
    twp->counter.ptr = &Iron_Ball;
    if (!func_8C042DC4(tp)) {
        CCL_Init(tp, D_8C1B9A58, 4, 1, 1);
    }
    z = 6.0f;
    ptwp = tp->ptp->twp;
    for (i = 0; (Float)i < ptwp->scl.x + 7.0f; i++) {
        ctp = CreateChildTask(2, func_8C05C6BA, tp);
        if (ctp != NULL) {
            ctp->twp->scl.x = z;
            if (i & 1) {
                ctp->twp->scl.y = 1.0f;
            }
        }
        z += 4.0f;
    }
    tp->dest = func_8C05C6B6;
    tp->exec = func_8C05C560;
    tp->disp = func_8C05C41A;
}

void func_8C05C41A(task *tp)
{
    taskwk *twp;
    taskwk *ptwp;
    NJS_POINT3 p;
    Angle a;

    twp = tp->twp;
    ptwp = tp->ptp->twp;
    func_8C056926();
    func_8C05695C(0, 0x80000);
    func_8C099500();
    njPushMatrix(NULL);
    njTranslateV(NULL, &twp->pos);
    ptwp->ang.z ? njRotateZ(NULL, ptwp->ang.z) : (void)0;
    ptwp->ang.x ? njRotateX(NULL, ptwp->ang.x) : (void)0;
    (a = twp->ang.y + 0x2000) ? njRotateY(NULL, a) : (void)0;
    func_8C036F12((NJS_MODEL *)twp->counter.ptr);
    njPopMatrix(1);
    func_8C056938();
    if (!(ptwp->smode & 2)) {
        p.x = twp->pos.x;
        p.y = twp->scl.z;
        p.z = twp->pos.z;
        func_8C0922EE(&twp->ang, &p, 1.19999996f);
    }
}

void func_8C05C560(task *tp)
{
    taskwk *ptwp;
    taskwk *twp;
    NJS_POINT3 v;

    ptwp = tp->ptp->twp;
    twp = tp->twp;
    v.x = v.y = 0.0f;
    v.z = SA1_FMAC(4.0f, ptwp->scl.x + 6.0f, 16.0f);
    njPushMatrix(D_8C67C640);
    ptwp->ang.z ? njRotateZ(NULL, ptwp->ang.z) : (void)0;
    ptwp->ang.x ? njRotateX(NULL, ptwp->ang.x) : (void)0;
    twp->ang.y ? njRotateY(NULL, twp->ang.y) : (void)0;
    njCalcVector(NULL, &v, &twp->pos);
    njAddVector(&twp->pos, &ptwp->pos);
    njPopMatrix(1);
    if (!(twp->smode & 2)) {
        if (twp->smode & 0x10) {
            twp->wtimer = 40;
        } else if (!(twp->smode & 8)) {
            twp->wtimer++;
        }
        if (twp->wtimer >= 40) {
            twp->scl.z = GetShadowPos(twp->pos.x, twp->pos.y, twp->pos.z, &twp->ang);
            if (twp->scl.z != -1000000.0f) {
                twp->smode |= 8;
            }
            twp->wtimer = 0;
        }
    }
    if (func_8C042DC4(tp)) {
        twp->scl.z = GetShadowPos(twp->pos.x, twp->pos.y, twp->pos.z, &twp->ang);
    } else {
        CCL_Entry(twp);
        func_8C058D3C(twp, NULL);
        func_8C0943E0(700, twp, 1, 0, 2, twp->pos.x, twp->pos.y, twp->pos.z);
    }
    func_8C05C41A(tp);
    if (!(ptwp->smode & 4)) {
        func_8C098E98(tp);
    }
    twp->ang.y += ptwp->ang.y;
}

void func_8C05C6B6(task *tp)
{
}

void func_8C05C6BA(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    twp->counter.ptr = &Iron_Ball_Ring;
    if (!func_8C042DC4(tp)) {
        CCL_Init(tp, D_8C1B9A8C, 4, 1, 1);
    }
    tp->dest = func_8C05C6B6;
    tp->exec = func_8C05C808;
    tp->disp = func_8C05C760;
}
