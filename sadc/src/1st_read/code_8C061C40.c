/*
 * 1ST_READ chunk 8C061C40-8C062020: O LINE RING, the switch's line of rings.
 *
 * A line of rings that appears one ring every 4 frames once the switch whose
 * ID is the low byte of ang.x is on (8C067D84). The SET entry's scl gives
 * the line: scl.x the horizontal length (along ang.y), scl.y the vertical
 * length, scl.z + 20 the ring interval (never under 2). The ring count is
 * length / interval + 1, at most 30 (8C061E68). The rings are child tasks
 * running objexec_RING; the line waits until they are all gone (or 600
 * frames), frees them and waits for the switch again.
 *
 * Work: twp->mode 0 wait for the switch, 1 make rings, 2 wait, 3 free;
 * twp->wtimer the frame counter, twp->value.l the rings made, twp->timer.l
 * the ring count; mwp->spd the step between two rings, mwp->acc the place
 * of the next ring.
 *
 * Staged by p-dc-B2 (1.0.0 chunk B part 2).
 */
#include "common.h"
#include "ninja.h"
#include "task.h"
#include "sa1/sa1.h"

extern void objexec_RING(task *tp);                                         /* code_8C0869E0.c */
extern Sint32 func_8C067D84(Uint32 id);                                     /* switch flag id is on (O SWITCH TU 8C067480) */
extern void func_8C045BB6(NJS_POINT3 *pos, NJS_POINT3 *spd, Float scl, Sint32 n); /* sparkle effect (TU 8C045B20) */
extern NJS_POINT3 D_8C154EB0;                                               /* the sparkle's vector */
extern char D_8C154E74[];                                                   /* edit-mode labels (njPrintC) */
extern char D_8C154E84[];
extern char D_8C154E90[];
extern char D_8C154E9C[];

void func_8C061C66(task *tp);
void func_8C061E62(task *tp);
void func_8C061E68(task *tp);
void func_8C061F80(task *tp);

void objexec_O_LINERING(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    twp->ang.z = 0;
    twp->mode = 0;
    twp->wtimer = 0;
    twp->mode = 0;
    func_8C061E68(tp);
    tp->exec = func_8C061C66;
    tp->dest = func_8C061E62;
}

/* NON_MATCHING: register allocation only (R11/R12 and FR13-FR15 of the ring position) */
#ifdef NON_MATCHING
void func_8C061C66(task *tp)
{
    taskwk *twp;
    motionwk *mwp;
    task *ctp;
    Float *s;
    Float *d;
    Float sx;
    Float z;
    Float y;
    Float x;
    NJS_POINT3 spd;
    Float sy;
    Float sz;

    twp = tp->twp;
    mwp = tp->mwp;
    if (func_8C0919CC(tp)) {
        return;
    }
    if (func_8C042DC4(tp)) {
        func_8C061E68(tp);
        func_8C061F80(tp);
        njPrintC(0x00110010, D_8C154E74);
        njPrintC(0x00110013, D_8C154E84);
        njPrintC(0x00110014, D_8C154E90);
        njPrintC(0x00110015, D_8C154E9C);
    } else if (D_8C19B468) {
        func_8C061F80(tp);
    }
    switch (twp->mode) {
    case 0:
        if (func_8C067D84(twp->ang.x & 0xFF)) {
            s = &twp->pos.x;
            d = &mwp->acc.x;
            twp->mode = 1;
            twp->value.l = 0;
            *d++ = *s++;
            *d++ = *s++;
            *d = *s;
        }
        break;
    case 1:
        twp->wtimer++;
        if (twp->wtimer > 3) {
            twp->wtimer = 0;
            twp->value.l++;
            if (twp->value.l > twp->timer.l) {
                twp->mode = 2;
                twp->wtimer = 0;
            } else {
                d = &mwp->acc.x;
                x = *d++;
                y = *d++;
                z = *d;
                d -= 2;
                s = &mwp->spd.x;
                sx = *s++;
                sy = *s++;
                sz = *s;
                ctp = CreateChildTask(2, objexec_RING, tp);
                if (ctp != NULL) {
                    s = &ctp->twp->pos.x;
                    *s++ = x;
                    *s++ = y;
                    *s = z;
                    x += sx;
                    y += sy;
                    z += sz;
                }
                spd = D_8C154EB0;
                func_8C045BB6((NJS_POINT3 *)d, &spd, 0.79999997f, 910);
                *d++ = x;
                *d++ = y;
                *d = z;
            }
        }
        func_8C098E98(tp);
        break;
    case 2:
        twp->wtimer++;
        if (twp->wtimer > 600 || tp->ctp == NULL) {
            twp->mode = 3;
            twp->wtimer = 0;
        }
        func_8C098E98(tp);
        break;
    case 3:
        func_8C098E60(tp);
        twp->mode = 0;
        break;
    }
}
#else
ASM_STUB(void func_8C061C66(task *tp))
#endif

void func_8C061E62(task *tp)
{
    func_8C098E60(tp);
}

void func_8C061E68(task *tp)
{
    taskwk *twp;
    Angle angy;
    Float *p;
    Float len;
    Float h;
    Float vy;
    Float step;
    NJS_VECTOR v;
    motionwk *mwp;

    twp = tp->twp;
    mwp = tp->mwp;
    p = &twp->scl.x;
    h = *p++;
    vy = *p++;
    step = *p + 20.0f;
    if (2.0f > step) {
        step = 2.0f;
    }
    angy = twp->ang.y;
    v.x = h * njCos(angy);
    v.y = vy;
    v.z = h * njSin(angy);
    njUnitVector(&v);
    p = &mwp->spd.x;
    *p++ = v.x * step;
    *p++ = v.y * step;
    *p = v.z * step;
    len = njSqrt(SA1_FMAC(h, h, vy * vy));
    if (!(step > 0.0f)) {
        twp->timer.l = 1;
    } else {
        twp->timer.l = (Uint16)SA1_FTOI(len / step) + 1;
        if (twp->timer.l >= 30) {
            twp->timer.l = 30;
        }
    }
}

/* NON_MATCHING: register allocation only (twp/i in R13/R14 swapped) */
#ifdef NON_MATCHING
void func_8C061F80(task *tp)
{
    taskwk *twp;
    motionwk *mwp;
    Sint32 i;

    mwp = tp->mwp;
    twp = tp->twp;
    njPushMatrix(NULL);
    njTranslateV(NULL, &twp->pos);
    for (i = 0; i < twp->timer.l; i++) {
        njPushMatrix(NULL);
        njScale(NULL, 0.29999999f, 0.29999999f, 0.29999999f);
        func_8C036F12(&Debug_Sphere);
        njPopMatrix(1);
        njTranslateV(NULL, &mwp->spd);
    }
    njPopMatrix(1);
}
#else
ASM_STUB(void func_8C061F80(task *tp))
#endif
