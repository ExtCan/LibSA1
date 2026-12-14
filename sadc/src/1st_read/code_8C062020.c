/*
 * 1ST_READ chunk 8C062020-8C062620: O LINE RING V, the switch's vertical
 * line of rings.
 *
 * Once the switch whose ID is the low byte of ang.x is on (8C067D84), rings
 * appear one every 4 frames along a quarter circle of radius scl.x + 20
 * (at least 10) that rises from the object's place and turns along ang.y,
 * then straight up for scl.y more (at least 0), one ring every scl.z + 24
 * (at least 10) along the path, at most 30 rings (8C0623A0). The rings are
 * child tasks running objexec_RING; the line waits until they are gone (or
 * 600 frames), frees them and waits for the switch again.
 *
 * Work: twp->mode 0 wait for the switch, 1 the arc, 2 the vertical part,
 * 3 wait, 4 free; twp->wtimer the frame counter, twp->value.f the length
 * made so far, twp->counter.f the arc's length, twp->scl.y the vertical
 * length; mwp->height the radius, mwp->weight the ring interval,
 * mwp->ang_spd.z the angle on the arc, mwp->ang_aim.z its step, mwp->acc
 * the place of the next ring on the vertical part.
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
extern Float func_8C63A994(Float x);                                        /* truncation toward zero (SDK; LIB rt_libm.c) */
extern NJS_POINT3 D_8C154EF8;                                               /* the sparkle's vector, arc */
extern NJS_POINT3 D_8C154F04;                                               /* the sparkle's vector, vertical part */
extern char D_8C154EBC[];                                                   /* edit-mode labels (njPrintC) */
extern char D_8C154ECC[];
extern char D_8C154ED8[];
extern char D_8C154EE4[];

void func_8C062046(task *tp);
void func_8C06237A(task *tp);
void func_8C0623A0(task *tp);
void func_8C06247C(task *tp);

void objexec_O_LINERING_V(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    twp->ang.z = 0;
    twp->mode = 0;
    twp->wtimer = 0;
    twp->mode = 0;
    func_8C0623A0(tp);
    tp->exec = func_8C062046;
    tp->dest = func_8C06237A;
}

/* NON_MATCHING: register allocation (z and the constant 0.8f: the original keeps 0.8f in FR14 and z on the stack) and scheduling */
#ifdef NON_MATCHING
void func_8C062046(task *tp)
{
    taskwk *twp;
    motionwk *mwp;
    task *ctp;
    Float *p;
    Float *q;
    Angle angy;
    Float x;
    Float y;
    Float c;
    NJS_POINT3 v;
    Float sz;
    Float sy;
    Float z;
    Angle a;
    Float r;

    twp = tp->twp;
    mwp = tp->mwp;
    if (func_8C0919CC(tp)) {
        return;
    }
    if (func_8C042DC4(tp)) {
        func_8C0623A0(tp);
        func_8C06247C(tp);
        njPrintC(0x00110010, D_8C154EBC);
        njPrintC(0x00110013, D_8C154ECC);
        njPrintC(0x00110014, D_8C154ED8);
        njPrintC(0x00110015, D_8C154EE4);
    } else if (D_8C19B468) {
        func_8C06247C(tp);
    }
    switch (twp->mode) {
    case 0:
        if (func_8C067D84(twp->ang.x & 0xFF)) {
            twp->mode = 1;
            twp->value.f = 0.0f;
            mwp->ang_spd.z = -0x4000;
        }
        break;
    case 1:
        twp->wtimer++;
        if (twp->wtimer > 3) {
            twp->wtimer = 0;
            p = &twp->pos.x;
            x = *p++;
            y = *p++ + mwp->height;
            z = *p;
            ctp = CreateChildTask(2, objexec_RING, tp);
            if (ctp != NULL) {
                a = mwp->ang_spd.z;
                r = mwp->height;
                angy = twp->ang.y;
                c = njCos(a) * r;
                sy = njSin(a) * r;
                sz = -(njSin(angy) * c);
                c = njCos(angy) * c;
                p = &ctp->twp->pos.x;
                *p++ = x + c;
                *p++ = y + sy;
                *p = z + sz;
            }
            mwp->ang_spd.z += mwp->ang_aim.z;
            v = D_8C154EF8;
            func_8C045BB6((NJS_POINT3 *)(p - 2), &v, 0.79999997f, 910);
            twp->value.f += mwp->weight;
            if (twp->value.f > twp->counter.f) {
                twp->value.f -= twp->counter.f;
                twp->mode = 2;
                mwp->acc.x = SA1_FMAC(mwp->height, njCos(twp->ang.y), x);
                mwp->acc.y = y + twp->value.f;
                mwp->acc.z = z - njSin(twp->ang.y) * mwp->height;
            }
        }
        func_8C098E98(tp);
        break;
    case 2:
        twp->wtimer++;
        if (twp->wtimer > 3) {
            twp->wtimer = 0;
            q = &mwp->acc.x;
            x = *q++;
            y = *q++;
            z = *q++;
            q -= 2;
            *q = y + mwp->weight;
            /* The original leaves p unset when no child task can be made (it
             * then holds the NULL result, so the sparkle reads (Float *)-8).
             * The PC build takes the line's own place instead. */
            PC_ONLY(p = &twp->pos.z;)
            ctp = CreateChildTask(2, objexec_RING, tp);
            if (ctp != NULL) {
                p = &ctp->twp->pos.x;
                *p++ = x;
                *p++ = y;
                *p = z;
            }
            v = D_8C154F04;
            func_8C045BB6((NJS_POINT3 *)(p - 2), &v, 0.79999997f, 910);
            twp->value.f += mwp->weight;
            if (twp->value.f > twp->scl.y) {
                twp->mode = 3;
            }
        }
        func_8C098E98(tp);
        break;
    case 3:
        twp->wtimer++;
        if (twp->wtimer > 600 || tp->ctp == NULL) {
            twp->mode = 4;
            twp->wtimer = 0;
        }
        func_8C098E98(tp);
        break;
    case 4:
        func_8C098E60(tp);
        twp->mode = 0;
        break;
    }
}
#else
ASM_STUB(void func_8C062046(task *tp))
#endif

void func_8C06237A(task *tp)
{
    func_8C098E60(tp);
}

void func_8C0623A0(task *tp)
{
    taskwk *twp;
    motionwk *mwp;
    Float *p;
    Float r;
    Float h;
    Float step;
    Float n;
    Float t;
    Float rest;

    twp = tp->twp;
    mwp = tp->mwp;
    p = &twp->scl.x;
    r = *p++ + 20.0f;
    h = *p++;
    step = *p + 24.0f;
    if (10.0f > r) {
        r = 10.0f;
    }
    if (0.0f > h) {
        h = 0.0f;
    }
    if (10.0f > step) {
        step = 10.0f;
    }
    twp->counter.f = r * 1.57079592f;
    mwp->ang_aim.z = SA1_FTOI(step * 16384.0f / twp->counter.f);
    n = func_8C63A994(twp->counter.f / step) + 1.0f;
    rest = twp->counter.f - step * n;
    if (SA1_FTOI(n) > 30) {
        step = twp->counter.f * 0.033333332f;
        h = 0.0f;
    } else {
        t = func_8C63A994((h + rest) / step);
        if (SA1_FTOI(n + t) > 30) {
            h = (30.0f - n) * step - rest;
        }
    }
    mwp->height = r;
    twp->scl.y = h;
    mwp->weight = step;
}

/* NON_MATCHING: register allocation (the arc angle kept in R8, the original on the stack with 8C036F12 in R8) */
#ifdef NON_MATCHING
void func_8C06247C(task *tp)
{
    motionwk *mwp;
    taskwk *twp;
    Float c;
    Float h;

    mwp = tp->mwp;
    twp = tp->twp;
    mwp->ang_spd.z = -0x4000;
    njPushMatrix(NULL);
    njTranslateV(NULL, &twp->pos);
    njTranslate(NULL, 0.0f, mwp->height, 0.0f);
    twp->ang.y ? njRotateY(NULL, twp->ang.y) : (void)0;
    for (h = 0.0f; twp->counter.f > h; h += mwp->weight) {
        Angle ang;

        ang = mwp->ang_spd.z;
        njPushMatrix(NULL);
        c = njCos(ang) * mwp->height;
        njTranslate(NULL, c, njSin(ang) * mwp->height, 0.0f);
        njScale(NULL, 0.29999999f, 0.29999999f, 0.29999999f);
        func_8C036F12(&Debug_Sphere);
        njPopMatrix(1);
        mwp->ang_spd.z += mwp->ang_aim.z;
    }
    h -= twp->counter.f;
    njTranslate(NULL, mwp->height, h, 0.0f);
    for (; twp->scl.y > h; h += mwp->weight) {
        njPushMatrix(NULL);
        njScale(NULL, 0.29999999f, 0.29999999f, 0.29999999f);
        func_8C036F12(&Debug_Sphere);
        njPopMatrix(1);
        njTranslate(NULL, 0.0f, mwp->weight, 0.0f);
    }
    njPopMatrix(1);
}
#else
ASM_STUB(void func_8C06247C(task *tp))
#endif
