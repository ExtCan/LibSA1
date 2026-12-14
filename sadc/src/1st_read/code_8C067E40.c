#include "common.h"
#include "sa1/sa1.h"

/*
 * 1ST_READ 8C067E40-8C068230 (chunk asm/1st_read/text/8C067E40.src,
 * functions 1-5 of 5): O SPRING H, the wide spring.
 *
 *  objexec_O_SPRING_H  first exec: six layout checks the original makes at
 *                      run time (offsets of the task work, always equal on
 *                      the Dreamcast; on the PC target they are not made),
 *                      mode 0, scl.z 0, the collision (D_8C1BAC94, CCL list
 *                      4, cwp->flag |= 0x800); a width scl.x > 0 sizes the
 *                      shape (b = scl.x * 20, range = b + 16); then exec
 *                      8C067EFC, disp 8C0681A6, dest 8C06822C
 *  func_8C067EFC       exec: a touch by player 0 or 1 (hit object id 0,
 *                      cwp->flag 2 and 8) launches it (8C0680A0); draw;
 *                      CCL_Entry; in mode 1 the bounce (wtimer counts 120
 *                      down, timer.l the phase, counter.f the amplitude,
 *                      scl.z = counter.f * sin(timer.l)), then mode 0 again;
 *                      value.l counts the SE pause down; the edit mode prints
 *                      two lines and sizes the shape again
 *  func_8C0680A0       launch player pno: puts the player on the spring's
 *                      line (8 units out along the spring's turned z) and
 *                      orders 8C07C952(pno, D_8C15516C + (0, scl.y, 0),
 *                      ang + (0, 0x8000, 0), 30); SE 9 every 10 frames
 *  func_8C0681A6       disp: D_8C1B3D18 scaled in x by scl.x, D_8C1B3AE8
 *                      moved by the bounce
 *  func_8C06822C       dest: nothing
 */

extern CCL_INFO D_8C1BAC94[];           /* one shape */
extern NJS_POINT3 D_8C15516C;           /* launch speed template */
extern NJS_MODEL D_8C1B3D18;            /* base */
extern NJS_MODEL D_8C1B3AE8;            /* top */
extern const char D_8C155154[];
extern const char D_8C155160[];
Sint32 func_8C099500(void);             /* njSetTexture of the object texlist (sa1/protos.h) */
void func_8C07C952(Uint8 pno, NJS_POINT3 *spd, Angle3 *ang, Sint16 tm);   /* code_8C07C738.c */

void func_8C067EFC(task *tp);
void func_8C0680A0(task *tp, Sint32 pno);
void func_8C0681A6(task *tp);
void func_8C06822C(task *tp);

/*
 * The original compares member offsets of the task work at run time (SHC
 * cannot fold them): six pairs, each equal on the Dreamcast. Under
 * TARGET_PC the layouts are the host's, so the checks are not made.
 */
#if defined(TARGET_PC)
#define SPRH_SAME(m) 1
#else
typedef struct {
    Sint8 mode;
    Sint8 smode;
    Uint8 id;
    Uint8 btimer;
    Sint16 flag;
    Uint16 wtimer;
    TaskWkUnion counter;
    TaskWkUnion timer;
    TaskWkUnion value;
    Angle3 ang;
    NJS_POINT3 pos;
    NJS_POINT3 scl;
    void *cwp;
    void *ewp;
} sprh_taskwk;
#define SPRH_SAME(m) (&((taskwk *)0)->m == &((sprh_taskwk *)0)->m)
#endif

void objexec_O_SPRING_H(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (SPRH_SAME(pos) && SPRH_SAME(id) && SPRH_SAME(cwp) && SPRH_SAME(ewp)
        && SPRH_SAME(pos) && SPRH_SAME(flag)) {
        twp->mode = 0;
        twp->scl.z = 0.0f;
        CCL_Init(tp, D_8C1BAC94, 4, 1, 1);
        CWP(twp)->flag |= 0x800;
        if (twp->scl.x > 0.0f) {
            CWP(twp)->info->b = twp->scl.x * 20.0f;
            CWP(twp)->range = CWP(twp)->info->b + 16.0f;
        }
        tp->dest = func_8C06822C;
        tp->exec = func_8C067EFC;
        tp->disp = func_8C0681A6;
    }
}

/*
 * NON_MATCHING only because of FSCA (_builtin_fsca), which the build's
 * asmsh cannot assemble (sa1/shc_intrinsics.h): with the FSCA words written
 * as the original's .DATA.W H'F0FD the code is identical to the original
 * (153 of 153 words; LANDING.md, shcdiff_fsca.py).
 */
#ifdef NON_MATCHING
void func_8C067EFC(task *tp)
{
    Float s;
    Float c;
    taskwk *twp;
    task *ptp;
    Sint32 flag;
    Sint32 i;

    twp = tp->twp;
    if (func_8C0919CC(tp)) {
        return;
    }
    flag = CWP(twp)->flag;
    if ((flag & 2) && CWP(twp)->hit_cwp->id == 0 && (flag & 8)) {
        CWP(twp)->flag &= 0xF7FF;
        ptp = CWP(twp)->hit_cwp->mytask;
        for (i = 0; i < 2; i++) {
            if (GetPlayerTaskPointer(i) == ptp) {
                func_8C0680A0(tp, i);
            }
        }
    }
    func_8C0681A6(tp);
    CCL_Entry(twp);
    if (twp->mode == 1) {
        if ((Sint16)--twp->wtimer < 0) {
            twp->mode = 0;
            twp->scl.z = 0.0f;
            CWP(twp)->flag |= 0x800;
        } else {
            twp->timer.l += 0x888;
            twp->counter.f -= -0.024999999f;
            _builtin_fsca(twp->timer.l, &s, &c);
            twp->scl.z = twp->counter.f * s;
        }
    }
    if (twp->value.l != 0) {
        twp->value.l--;
    }
    if (func_8C042DC4(tp)) {
        njPrintC(0x00110013, D_8C155154);
        njPrintC(0x00110014, D_8C155160);
        CWP(twp)->info->b = twp->scl.x * 20.0f;
        CWP(twp)->range = CWP(twp)->info->b + 16.0f;
    }
}
#else
ASM_STUB(void func_8C067EFC(task *tp))
#endif

/*
 * NON_MATCHING: contains FSCA (see 8C067EFC), and the arithmetic of the
 * projection allocates its registers differently (34 words; same count,
 * 131, and the same 2 FMACs; the register copy cc of the cosine is what
 * gives the original's count). Complete and functionally faithful
 * (LANDING.md: routed traces, negative control, diff --warm).
 */
#ifdef NON_MATCHING
void func_8C0680A0(task *tp, Sint32 pno)
{
    NJS_POINT3 spd;
    Angle ang[3];
    NJS_POINT3 p;
    Float c;
    Float s;
    taskwk *twp;
    Float t;
    Float cc;

    twp = tp->twp;
    spd = D_8C15516C;
    twp->mode = 1;
    twp->wtimer = 120;
    twp->counter.f = -3.0f;
    twp->timer.l = 0;
    twp->scl.z = 0.0f;
    _builtin_fsca(twp->ang.y, &s, &c);
    s = -s;
    GetPlayerPosition(pno, 0, &p, NULL);
    t = SA1_FMAC(c, p.x - twp->pos.x, (p.z - twp->pos.z) * s);
    cc = c;
    p.x = t * cc - s * 8.0f + twp->pos.x;
    p.z = SA1_FMAC(s, t, cc * 8.0f) + twp->pos.z;
    SetPositionP(pno, p.x, p.y, p.z);
    spd.y += twp->scl.y;
    ang[0] = twp->ang.x;
    ang[1] = twp->ang.y + 0x8000;
    ang[2] = twp->ang.z;
    func_8C07C952(pno, &spd, (Angle3 *)ang, 30);
    if (twp->value.l == 0) {
        func_8C0940DA(9, 0, 0, 0);
        twp->value.l = 10;
    }
}
#else
ASM_STUB(void func_8C0680A0(task *tp, Sint32 pno))
#endif

/*
 * NON_MATCHING: complete; 7 words differ: the two factors of the top's
 * offset go into FR3/FR2 the other way round (and scl.z into FR15).
 */
#ifdef NON_MATCHING
void func_8C0681A6(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    func_8C099500();
    njPushMatrix(NULL);
    njTranslateV(NULL, &twp->pos);
    twp->ang.y ? njRotateY(NULL, twp->ang.y) : (void)0;
    if (twp->scl.x > 0.0f) {
        njScale(NULL, twp->scl.x, 1.0f, 1.0f);
    }
    func_8C03700C(&D_8C1B3D18);
    if (twp->mode == 1) {
        njTranslate(NULL, 0.0f, twp->scl.z * 0.803207f, twp->scl.z * 0.59569897f);
    }
    func_8C03700C(&D_8C1B3AE8);
    njPopMatrix(1);
}
#else
ASM_STUB(void func_8C0681A6(task *tp))
#endif

void func_8C06822C(task *tp)
{
}
