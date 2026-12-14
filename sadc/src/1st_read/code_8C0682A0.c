#include "common.h"
#include "sa1/sa1.h"

/*
 * 1ST_READ 8C0682A0-8C068676 (chunk asm/1st_read/text/8C0682A0.src,
 * functions 1-6 of 6): O TOGE, the spike field.
 *
 *  objexec_O_TOGE  the first exec: the counts (8C06850A); mode 0, btimer 0;
 *                  only the turn word ang.x & 0xC000 is kept (0, 0x4000,
 *                  0x8000, 0xC000), ang.z = 0; CCL list 4 with two shapes
 *                  (D_8C1BACC8): shape 0 the field's base (x count * 7.5 by
 *                  3.5 by z count * 7.5, the axes swapped for the turns
 *                  0x4000 and 0xC000), shape 1 the spikes (count * 7.5 - 1,
 *                  height 2); then exec 8C0683C0, dest 8C0683B4, disp
 *                  8C0683B8. In the edit mode only the exec, dest, disp.
 *  func_8C0683B4   dest: nothing.
 *  func_8C0683B8   disp: 8C068560(twp).
 *  func_8C0683C0   the run: the spikes' cycle in value.f (the height):
 *                  mode 0 down 60 steps; 1 rising 0.6 a step for 10 steps,
 *                  then up (6), shape 1's attr bit 0x10 cleared (it hurts);
 *                  2 up 60 steps, then the bit set again; 3 falling 0.6 a
 *                  step for 10 steps, then 0. CCL_Entry; the draw. Edit
 *                  mode: two lines and the counts again.
 *  func_8C06850A   the counts timer.w[0] = scl.x, timer.w[1] = scl.z, each
 *                  at least 1.
 *  func_8C068560   the draw: the field of x count by z count spikes, 15
 *                  apart, each the base model and its child raised by
 *                  value.f.
 */

extern CCL_INFO D_8C1BACC8[];           /* O TOGE: two shapes */
extern NJS_OBJECT Spikes;               /* one spike: base and the moving child */
extern const char D_8C155178[];         /* "SCL X -> X NUMBER" */
extern const char D_8C15518C[];         /* "SCL Z -> Z NUMBER" */

void func_8C05695C(Uint32 a, Uint32 b);                 /* clear draw flag bits (sa1/protos.h) */
Sint32 func_8C099500(void);                             /* njSetTexture of the object texlist (sa1/protos.h) */

void func_8C0683B4(task *tp);
void func_8C0683B8(task *tp);
void func_8C0683C0(task *tp);
void func_8C06850A(taskwk *twp);
void func_8C068560(taskwk *twp);

void objexec_O_TOGE(task *tp)
{
    taskwk *twp;
    CCL_INFO *info;

    twp = tp->twp;
    if (!func_8C042DC4(tp)) {
        func_8C06850A(twp);
        twp->mode = 0;
        twp->btimer = 0;
        twp->ang.x &= 0xC000;
        twp->ang.z = 0;
        CCL_Init(tp, D_8C1BACC8, 4, 1, 2);
        info = CWP(twp)->info;
        if ((twp->ang.x & 0xC000) == 0 || (twp->ang.x & 0xC000) == 0x8000) {
            info->a = (Float)twp->timer.w[0] * 7.5f;
            info->b = 3.5f;
            info->c = (Float)twp->timer.w[1] * 7.5f;
        } else {
            info->a = (Float)twp->timer.w[0] * 7.5f;
            info->b = (Float)twp->timer.w[1] * 7.5f;
            info->c = 3.5f;
        }
        info = &CWP(twp)->info[1];
        if ((twp->ang.x & 0xC000) == 0 || (twp->ang.x & 0xC000) == 0x8000) {
            info->a = SA1_FMAC(7.5f, (Float)twp->timer.w[0], -1.0f);
            info->b = 2.0f;
            info->c = SA1_FMAC(7.5f, (Float)twp->timer.w[1], -1.0f);
        } else {
            info->a = SA1_FMAC(7.5f, (Float)twp->timer.w[0], -1.0f);
            info->b = SA1_FMAC(7.5f, (Float)twp->timer.w[1], -1.0f);
            info->c = 2.0f;
        }
    } else {
        /* the edit mode: nothing (the original has an empty branch here) */
    }
    tp->exec = func_8C0683C0;
    tp->dest = func_8C0683B4;
    tp->disp = func_8C0683B8;
}

void func_8C0683B4(task *tp)
{
}

void func_8C0683B8(task *tp)
{
    func_8C068560(tp->twp);
}

void func_8C0683C0(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (func_8C0919CC(tp)) {
        return;
    }
    if (func_8C042DC4(tp)) {
        njPrintC(0x000A001F, D_8C155178);
        njPrintC(0x000A0021, D_8C15518C);
        func_8C06850A(twp);
    } else {
        switch (twp->mode) {
        case 0:
            twp->btimer++;
            if (twp->btimer == 60) {
                twp->btimer = 0;
                twp->mode = 1;
            }
            break;
        case 1:
            twp->value.f += 0.59999998f;
            twp->btimer++;
            if (twp->btimer == 10) {
                twp->btimer = 0;
                twp->mode = 2;
                twp->value.f = 6.0f;
                CWP(twp)->info[1].attr &= ~0x10;
            }
            break;
        case 2:
            twp->btimer++;
            if (twp->btimer == 60) {
                twp->btimer = 0;
                twp->mode = 3;
                CWP(twp)->info[1].attr |= 0x10;
            }
            break;
        case 3:
            twp->value.f -= 0.59999998f;
            twp->btimer++;
            if (twp->btimer == 10) {
                twp->btimer = 0;
                twp->mode = 0;
                twp->value.f = 0.0f;
            }
            break;
        }
        CCL_Entry(twp);
    }
    func_8C068560(twp);
}

void func_8C06850A(taskwk *twp)
{
    Sint16 nx;
    Sint16 nz;

    nx = SA1_FTOI(twp->scl.x);
    nz = SA1_FTOI(twp->scl.z);
    twp->timer.w[0] = (nx < 1) ? 1 : nx;
    twp->timer.w[1] = (nz < 1) ? 1 : nz;
}

void func_8C068560(taskwk *twp)
{
    NJS_OBJECT *obj;
    Sint32 i;
    Sint32 j;
    Angle a;

    obj = &Spikes;
    func_8C056926();
    func_8C05695C(0, 0x80000);
    func_8C099500();
    njPushMatrix(NULL);
    njTranslateV(NULL, &twp->pos);
    twp->ang.y ? njRotateY(NULL, twp->ang.y) : (void)0;
    (a = twp->ang.x & 0xC000) ? njRotateX(NULL, a) : (void)0;
    njTranslate(NULL, (Float)(1 - twp->timer.w[0]) * 7.5f, 0.0f, (Float)(1 - twp->timer.w[1]) * 7.5f);
    for (i = 0; i < twp->timer.w[0]; i++) {
        njPushMatrix(NULL);
        for (j = 0; j < twp->timer.w[1]; j++) {
            njPushMatrix(NULL);
            func_8C03700C(obj->model);
            njTranslate(NULL, 0.0f, twp->value.f, 0.0f);
            func_8C03700C(obj->child->model);
            njPopMatrix(1);
            njTranslate(NULL, 0.0f, 0.0f, 15.0f);
        }
        njPopMatrix(1);
        njTranslate(NULL, 15.0f, 0.0f, 0.0f);
    }
    njPopMatrix(1);
    func_8C056938();
}
