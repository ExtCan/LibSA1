#include "common.h"
#include "sa1/sa1.h"

/*
 * 1ST_READ 8C067480-8C067E12 (chunk asm/1st_read/text/8C067480.src,
 * functions 1-21 of 21): O SWITCH and the switch flags B_8C78C5B4[32].
 *
 *  objexec_O_SWITCH  mode 0: 8C06752A (init); mode 1: the display 8C067778
 *                    and the run 8C0676AC. In the edit mode (8C042DC4, a
 *                    `ret 0` stub in LIB) mode 1 rebuilds the moving land
 *                    every step and prints six lines through 8C034C80.
 *  func_8C06752A     init: dest 8C067892, disp 8C067778, the enemy work
 *                    (8C047040), CCL list 2 (D_8C1BAC60, 1 shape), cwp flag
 *                    &= ~0x800, range 50, then 8C0675E0; mode 1.
 *  func_8C0675E0     the parameters: kind = (unsigned)scl.x, above 4 -> 4,
 *                    into timer.w[0]; id = (unsigned)scl.y, 32 or more -> 31,
 *                    into timer.w[1]; clears btimer, wtimer, counter.b[0],
 *                    smode, counter.b[1] and the force work; takes a pooled
 *                    NJS_OBJECT (8C052A1E, no NULL test: plan RS.2) into
 *                    value.ptr at pos - (0, 2, 0), the switch's angles, model
 *                    D_8C1A8E78, and registers it as moving land (8C0528AE,
 *                    0x60004000).
 *  func_8C0676AC     the run: by kind 1 (8C067992), 2 (8C0679C8, timer),
 *                    3 (8C067B60), else 0 (8C0678AA); then the press test
 *                    8C067C60 and the glow 8C067BAA; flag 0x100 while within
 *                    70 of a player (8C07CD16); CCL_Entry.
 *  func_8C067778     the display (within 410 of a player and visible): the
 *                    base D_8C1A98BC, then the button D_8C1A9560 lowered by
 *                    1.2 when the flag of its id is on (0.3 when off), its
 *                    materials 3 and 4 tinted grey by counter.b[1].
 *  func_8C067892     dest: frees the moving land.
 *  func_8C0678AA     kind 0 (toggle): each new press flips the id's flag.
 *  func_8C067992     kind 1: on while pressed.
 *  func_8C0679C8     kind 2 (timer): a press sets the flag for wtimer steps
 *                    (scl.z, 5..30000, 8C067ACA), blinking (8C067AEE).
 *  func_8C067ACA     wtimer = scl.z if 5 < scl.z < 30000, else 5.
 *  func_8C067AEE     the blink period counter.w[1] from wtimer.
 *  func_8C067B60     kind 3: a press sets the flag (never cleared here).
 *  func_8C067B92     smode (lit) = on; counter.b[1] (the grey) = 255 when lit.
 *  func_8C067BAA     unlit: the grey falls by 30 to 20.
 *  func_8C067BC8     sets the id's flag to on, SE 13 when it changes.
 *  func_8C067C14     the id's flag (8C067D84).
 *  func_8C067C60     the press test: btimer = 18 while player n stands
 *                    within 7 (xz, in the switch's frame) of its centre or
 *                    a hit by E-102's lock-on or by character 5; else it
 *                    counts down.
 *  func_8C067D64     B_8C78C5B4[id] bit 0 = on, bit 1 (changed) set.
 *  func_8C067D84     B_8C78C5B4[id] bit 0.
 *  func_8C067DE0     B_8C78C5B4[id] bit 1.
 *  func_8C067DF4     the reset: B_8C78C5B4[0..31] = 0.
 */

extern Uint8 B_8C78C5B4[32];            /* switch flags by id: bit 0 on, bit 1 changed */
extern CCL_INFO D_8C1BAC60[];           /* O SWITCH: one shape */
extern NJS_MODEL D_8C1A8E78;            /* the moving land's model */
extern NJS_MODEL D_8C1A98BC;            /* the switch base */
extern NJS_MODEL D_8C1A9560;            /* the button */
extern NJS_MATERIAL D_8C1A8ED4[];       /* the button's materials */
extern const char D_8C1550C4[];         /* "<- ANGLE X" */
extern const char D_8C1550D0[];         /* "<- ANGLE Y" */
extern const char D_8C1550DC[];         /* "<- ANGLE Z" */
extern const char D_8C1550E8[];         /* "<- KIND:%s" */
extern const char D_8C1550F4[];         /* "<- ID" */
extern const char D_8C1550FC[];         /* "<- TIMER" */
extern const char *D_8C1BAC4C[];        /* the kinds' names */

Sint32 func_8C034C80(Sint32 loc, const char *fmt, ...);   /* njPrintC of a vsprintf (edit mode only) */
void *func_8C047040(task *tp, taskwk *twp);             /* enemy work init (code_8C047040.c), unused here */
NJS_OBJECT *func_8C052A1E(void);                        /* allocate a pooled NJS_OBJECT (code_8C052A00.c) */
void func_8C052A5E(NJS_OBJECT *obj);                    /* free it (code_8C052A00.c) */
void func_8C0528AE(Uint32 attr, task *tp, NJS_OBJECT *obj); /* register moving land (code_8C052518.c) */
void func_8C052940(task *tp, NJS_OBJECT *obj);          /* unregister it (code_8C052518.c) */
Sint32 func_8C07CD16(NJS_POINT3 *pos, Float r);         /* a player within r (code_8C07CBEC.c) */
Sint32 func_8C07D060(NJS_POINT3 *pos);                  /* the nearest player (code_8C07D060.c) */
Bool func_8C07D1D0(Uint8 pno, task *tp);                /* player pno stands on tp (code_8C07D060.c) */
void func_8C0D5D90(task *tp);                           /* release E-102's lock-on marker (code_8C0D5D90.c) */
void func_8C056972(void);                               /* save draw flags (code_8C056860.c) */
void func_8C05697C(void);                               /* restore draw flags (code_8C05697C.c) */
void func_8C638DEC(NJS_MODEL *model);                   /* SDK: draw a model */
Sint32 func_8C099500(void);                             /* njSetTexture of the object texlist (sa1/protos.h) */

void func_8C06752A(task *tp);
void func_8C0675E0(task *tp);
void func_8C0676AC(task *tp);
void func_8C067778(task *tp);
void func_8C067892(task *tp);
void func_8C0678AA(task *tp);
void func_8C067992(task *tp);
void func_8C0679C8(task *tp);
void func_8C067ACA(taskwk *twp);
void func_8C067AEE(taskwk *twp);
void func_8C067B60(task *tp);
void func_8C067B92(taskwk *twp, Sint32 on);
void func_8C067BAA(taskwk *twp);
void func_8C067BC8(task *tp, Sint32 on);
Sint32 func_8C067C14(task *tp);
void func_8C067C60(task *tp);
void func_8C067D64(Uint32 id, Sint32 on);
Sint32 func_8C067D84(Uint32 id);
Sint32 func_8C067DE0(Uint32 id);
void func_8C067DF4(void);

/*
 * pressed: the press test's countdown (btimer) runs. A file-local function
 * that SHC inlines at every call (-inline); it is not in the binary.
 */
static Sint32 sw_pressed(task *tp)
{
    if (tp->twp->btimer) {
        return 1;
    }
    return 0;
}

/*
 * The grey of the lit button (taskwk counter.b[1]): the game reads and writes
 * it unsigned (EXTU.B), so through a Uint8 view of the same byte.
 */
#define SW_GREY(twp) (*(Uint8 *)&(twp)->counter.b[1])

/*
 * Float to unsigned as SHC does it (FTRC after taking 2^32 off a value above
 * 2^31). On PC the C conversion is undefined for negative values, so the
 * SH-4's result is computed explicitly (FTRC saturates).
 */
#if defined(TARGET_PC)
#define SW_FTOU(f) ((f) > 2147483648.0f ? (Uint32)SA1_FTOI((f) + -4294967296.0f) : (Uint32)SA1_FTOI(f))
#else
#define SW_FTOU(f) ((Uint32)(f))
#endif

void objexec_O_SWITCH(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (func_8C042DC4(tp)) {
        switch (twp->mode) {
        case 0:
            func_8C06752A(tp);
            break;
        case 1:
            func_8C067892(tp);
            func_8C0675E0(tp);
            func_8C067778(tp);
            break;
        default:
            break;
        }
        func_8C034C80(0x00110010, D_8C1550C4);
        func_8C034C80(0x00110011, D_8C1550D0);
        func_8C034C80(0x00110012, D_8C1550DC);
        func_8C034C80(0x00110013, D_8C1550E8, D_8C1BAC4C[twp->timer.w[0]]);
        func_8C034C80(0x00110014, D_8C1550F4);
        if (twp->timer.w[0] == 2) {
            func_8C034C80(0x00110015, D_8C1550FC);
        }
    } else {
        switch (twp->mode) {
        case 0:
            func_8C06752A(tp);
            break;
        case 1:
            func_8C067778(tp);
            func_8C0676AC(tp);
            break;
        }
    }
}

void func_8C06752A(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    tp->dest = func_8C067892;
    tp->disp = func_8C067778;
    func_8C047040(tp, twp);
    CCL_Init(tp, D_8C1BAC60, 2, 1, 1);
    CWP(twp)->flag &= 0xF7FF;
    CWP(twp)->range = 50.0f;
    func_8C0675E0(tp);
    twp->mode = 1;
}

void func_8C0675E0(task *tp)
{
    taskwk *twp;
    sa1_forcewk *fwp;
    NJS_OBJECT *obj;
    Uint32 kind;
    Uint16 id;

    twp = tp->twp;
    kind = SW_FTOU(twp->scl.x);
    if (kind > 4) {
        kind = 4;
    }
    twp->timer.w[0] = kind;
    id = SW_FTOU(twp->scl.y);
    if (id >= 32) {
        id = 31;
    }
    twp->timer.w[1] = id;
    twp->btimer = 0;
    twp->wtimer = 0;
    twp->counter.b[0] = 0;
    twp->smode = 0;
    twp->counter.b[1] = 0;
    fwp = (sa1_forcewk *)tp->fwp;
    fwp->pos_spd.x = 0.0f;
    fwp->pos_spd.y = 0.0f;
    fwp->pos_spd.z = 0.0f;
    fwp->ang_spd.x = 0;
    fwp->ang_spd.y = 0;
    fwp->ang_spd.z = 0;
    twp->value.ptr = obj = func_8C052A1E();
    obj->pos[0] = twp->pos.x;
    obj->pos[1] = twp->pos.y + -2.0f;
    obj->pos[2] = twp->pos.z;
    obj->ang[0] = twp->ang.x;
    obj->ang[1] = twp->ang.y;
    obj->ang[2] = twp->ang.z;
    obj->scl[0] = 1.0f;
    obj->scl[1] = 1.0f;
    obj->scl[2] = 1.0f;
    obj->model = &D_8C1A8E78;
    func_8C0528AE(0x60004000, tp, obj);
}

void func_8C0676AC(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (!func_8C042DC4(tp)) {
        switch (twp->timer.w[0]) {
        case 0:
            func_8C0678AA(tp);
            break;
        case 1:
            func_8C067992(tp);
            break;
        case 2:
            func_8C0679C8(tp);
            break;
        case 3:
            func_8C067B60(tp);
            break;
        default:
            func_8C0678AA(tp);
            break;
        }
        func_8C067C60(tp);
        func_8C067BAA(twp);
    }
    if (func_8C07CD16(&twp->pos, 70.0f)) {
        twp->flag |= 0x100;
    } else {
        twp->flag &= ~0x100;
    }
    CCL_Entry(twp);
}

void func_8C067778(task *tp)
{
    taskwk *twp;
    Sint32 c;

    twp = tp->twp;
    if (func_8C07CD16(&twp->pos, 410.0f) != 0) {
        if (func_8C038D00(twp->pos.x, twp->pos.y, twp->pos.z, 12.0f)) {
            func_8C099500();
            func_8C038CEC(2);
            njPushMatrix(NULL);
            njTranslateV(NULL, &twp->pos);
            twp->ang.x ? njRotateX(NULL, twp->ang.x) : (void)0;
            twp->ang.y ? njRotateY(NULL, twp->ang.y) : (void)0;
            twp->ang.z ? njRotateZ(NULL, twp->ang.z) : (void)0;
            func_8C638DEC(&D_8C1A98BC);
            func_8C038CEC(0);
            if (func_8C067C14(tp)) {
                njTranslate(NULL, 0.0f, -1.19999996f, 0.0f);
            } else {
                njTranslate(NULL, 0.0f, -0.29999999f, 0.0f);
            }
            func_8C056972();
            func_8C60EDE0(0x16C);
            c = SW_GREY(twp);
            D_8C1A8ED4[3].attrflags |= 0x02080000;
            D_8C1A8ED4[3].diffuse.argb.b = c;
            D_8C1A8ED4[3].diffuse.argb.g = c;
            D_8C1A8ED4[3].diffuse.argb.r = c;
            D_8C1A8ED4[3].diffuse.argb.a = 100;
            D_8C1A8ED4[4].attrflags |= 0x02080000;
            D_8C1A8ED4[4].diffuse.argb.b = c;
            D_8C1A8ED4[4].diffuse.argb.g = c;
            D_8C1A8ED4[4].diffuse.argb.r = c;
            D_8C1A8ED4[4].diffuse.argb.a = 100;
            func_8C638DEC(&D_8C1A9560);
            func_8C05697C();
            njPopMatrix(1);
        }
    }
}

void func_8C067892(task *tp)
{
    NJS_OBJECT *obj;

    obj = (NJS_OBJECT *)tp->twp->value.ptr;
    func_8C052940(tp, obj);
    func_8C052A5E(obj);
}

void func_8C0678AA(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (sw_pressed(tp)) {
        if (twp->counter.b[0] == 0) {
            func_8C067BC8(tp, 1 - func_8C067C14(tp));
        }
        twp->counter.b[0] = 1;
    } else {
        twp->counter.b[0] = 0;
    }
    func_8C067B92(twp, func_8C067C14(tp));
}

void func_8C067992(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (sw_pressed(tp)) {
        func_8C067BC8(tp, 1);
        func_8C067B92(twp, 1);
    } else {
        func_8C067BC8(tp, 0);
        func_8C067B92(twp, 0);
    }
}

void func_8C0679C8(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (func_8C067DE0(twp->timer.w[1])) {
        B_8C78C5B4[twp->timer.w[1]] &= ~2;
        if (func_8C067C14(tp) == 1) {
            func_8C067B92(twp, 1);
            func_8C067ACA(twp);
            func_8C067AEE(twp);
        } else {
            func_8C067B92(twp, 0);
            twp->counter.w[1] = 0;
        }
    }
    if (sw_pressed(tp)) {
        func_8C067BC8(tp, 1);
        func_8C067B92(twp, 1);
        func_8C067ACA(twp);
        func_8C067AEE(twp);
        return;
    }
    if (func_8C067C14(tp) == 1) {
        if (twp->counter.w[1] != 0) {
            twp->counter.w[1]--;
        } else {
            func_8C067B92(twp, 1 - twp->smode);
            func_8C067AEE(twp);
            func_8C0940DA(13, 0, 0, 0);
        }
        if (twp->wtimer > 0) {
            twp->wtimer--;
            if (twp->wtimer == 0) {
                func_8C067BC8(tp, 0);
                func_8C067B92(twp, 0);
            }
        }
    } else {
        func_8C067B92(twp, 0);
    }
}

void func_8C067ACA(taskwk *twp)
{
    if (twp->scl.z > 5.0f && 30000.0f > twp->scl.z) {
        twp->wtimer = SA1_FTOI(twp->scl.z);
    } else {
        twp->wtimer = 5;
    }
}

/*
 * NON_MATCHING: complete. 28 vs 24 words: the original keeps (Float)n in
 * FR4, the factor in FR3 and the product in FR2, and stores the result in
 * both branches (no tail merge); a dozen spellings (locals for the factor
 * and the float, the store at the join, a ternary, operand order) did not
 * give that allocation. Verified by the routed traces and diff --warm
 * (LANDING.md).
 */
#ifdef NON_MATCHING
void func_8C067AEE(taskwk *twp)
{
    Sint32 n;

    n = twp->wtimer - 40;
    if (n > 0) {
        twp->counter.w[1] = SA1_FTOI((Float)n * (twp->smode ? 0.06f : 0.04f)) + 1;
    } else {
        twp->counter.w[1] = 1;
    }
}
#else
ASM_STUB(void func_8C067AEE(taskwk *twp))
#endif

void func_8C067B60(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (sw_pressed(tp)) {
        func_8C067BC8(tp, 1);
    }
    func_8C067B92(twp, func_8C067C14(tp));
}

void func_8C067B92(taskwk *twp, Sint32 on)
{
    if (on) {
        twp->smode = 1;
        SW_GREY(twp) = 0xFF;
    } else {
        twp->smode = 0;
    }
}

void func_8C067BAA(taskwk *twp)
{
    if (twp->smode == 0) {
        if (SW_GREY(twp) >= 50) {
            twp->counter.b[1] -= 30;
        } else {
            twp->counter.b[1] = 20;
        }
    }
}

void func_8C067BC8(task *tp, Sint32 on)
{
    if (on) {
        if (func_8C067D84(tp->twp->timer.w[1]) == 0) {
            func_8C0940DA(13, 0, 0, 0);
        }
        on = 1;
    } else {
        if (func_8C067D84(tp->twp->timer.w[1]) != 0) {
            func_8C0940DA(13, 0, 0, 0);
        }
        on = 0;
    }
    func_8C067D64(tp->twp->timer.w[1], on);
}

Sint32 func_8C067C14(task *tp)
{
    return func_8C067D84(tp->twp->timer.w[1]);
}

void func_8C067C60(task *tp)
{
    taskwk *twp;
    Sint32 hit;
    NJS_POINT3 p;
    NJS_POINT3 q;

    twp = tp->twp;
    hit = 0;
    if (func_8C07D1D0(0, tp)) {
        p = playertwp[func_8C07D060(&twp->pos)]->pos;
        njPushMatrix(D_8C67C640);
        njTranslateV(NULL, &twp->pos);
        twp->ang.x ? njRotateX(NULL, twp->ang.x) : (void)0;
        twp->ang.y ? njRotateY(NULL, twp->ang.y) : (void)0;
        twp->ang.z ? njRotateZ(NULL, twp->ang.z) : (void)0;
        njInvertMatrix(NULL);
        njCalcPoint(NULL, &p, &q);
        njPopMatrix(1);
        if (SA1_FMAC(q.x, q.x, q.z * q.z) < 49.0f) {
            hit = 1;
        }
    }
    if (twp->flag & 4) {
        if (CWP(twp)->hit_cwp->id == 1) {
            func_8C0D5D90(tp);
            hit = 1;
        } else if (func_8C07CFAA(CWP(twp)->hit_cwp->mytask) == 5) {
            hit = 1;
        }
    }
    if (hit) {
        twp->btimer = 18;
    } else if (twp->btimer) {
        twp->btimer--;
    }
}

void func_8C067D64(Uint32 id, Sint32 on)
{
    if (on) {
        B_8C78C5B4[id] |= 1;
    } else {
        B_8C78C5B4[id] &= ~1;
    }
    B_8C78C5B4[id] |= 2;
}

Sint32 func_8C067D84(Uint32 id)
{
    if (B_8C78C5B4[id] & 1) {
        return 1;
    }
    return 0;
}

Sint32 func_8C067DE0(Uint32 id)
{
    if (B_8C78C5B4[id] & 2) {
        return 1;
    }
    return 0;
}

void func_8C067DF4(void)
{
    Sint32 i;

    for (i = 0; i < 32; i++) {
        B_8C78C5B4[i] = 0;
    }
}
