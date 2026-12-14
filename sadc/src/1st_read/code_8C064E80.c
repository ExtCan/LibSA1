#include "common.h"
#include "sa1/sa1.h"
#include "sa1/pending.h"

/*
 * 1ST_READ 8C064E80-8C0657D8 (chunk asm/1st_read/text/8C064E80.src,
 * functions 1-15 of 15): the checkpoint store and O Save Point.
 *
 *  func_8C064E80        clear the store (36 bytes). Called by 8C04CA40,
 *                       8C04E3AA and 8C064E92.
 *  func_8C064E92        the store's flag, after clearing a store of another
 *                       stage. Called by the restart 8C04F8FA.
 *  func_8C064EB2        restore: the stored place and angles into *pos,
 *                       *ang, the stored time back on the clock
 *                       (8C08AB20), the rings to 0 (8C08A198(-rings)) and
 *                       8C07D5AA(0) (the 120-step item bit). Called by the
 *                       restart 8C04F8FA.
 *  func_8C064EF6        store: the clock's time (8C08AB2E), *pos, *ang,
 *                       flag 1 and the stage number into B_8C78C590.
 *  objexec_O_Save_Point mode 0: the work (8C06523C) into awp, dest/disp,
 *                       two lamp children (8C065386, an empty exec), CCL
 *                       list 4 (D_8C1BA808), the lamps placed (8C06538A),
 *                       swing angles 0x4000 / -0x4000; if the SET entry
 *                       is used up (8C091B68, bit 4) it starts lit: mode 3.
 *                       mode 1: display, touch test (8C06546E); 2: also the
 *                       swing (8C0655A0) and the time digits (8C0656E4);
 *                       3: touch and digits; 4: display; 5 and up: removed.
 *                       Edit mode: the work and the display only.
 *  func_8C06510C        dest: frees the work.
 *  func_8C065180        display (visible within 20): the post Checkpoint,
 *                       its lamp nodes with texture 59 while unlit (mode 1),
 *                       60 when lit, the lamp heads by 8C06526A.
 *  func_8C06523C        MAlloc and zero the 56-byte work.
 *  func_8C06526A        draw callback of the two lamp nodes: the work's
 *                       colour, the node's place, the swing (mirrored in y
 *                       for the second lamp).
 *  func_8C065386        the lamp children's exec: nothing.
 *  func_8C06538A        the lamps' places: the post's frame applied to
 *                       D_8C1BA854 / D_8C1BA860, added to the children.
 *  func_8C06546E        the lamps' angles follow the post and the swing; in
 *                       mode 1 a touch by player 0 lights it: mode 2, the
 *                       swing speed from 8C065780, 300 steps of time
 *                       digits, the store of player 0's place (8C064EF6),
 *                       the SET entry used up (8C091B54), SE 10; CCL_Entry.
 *  func_8C0655A0        the swing: damped 0.995 in y, pulled back in x;
 *                       up to 3 sparkles (8C045BB6) at player 0; when both
 *                       speeds reach 0: mode 3.
 *  func_8C0656E4        the stored time (8C057934) for 300 steps, blinking.
 *  func_8C065780        player 0's speed, negative when it faces away
 *                       from the post.
 */

/* The checkpoint store (B_8C78C590, 0x24 bytes; 8C064E80 clears it). */
typedef struct {
    Uint16 stage;               /* 0x00 GetStageNumber() at the store */
    Sint8 min;                  /* 0x02 the clock (8C08AB2E / 8C08AB20) */
    Sint8 sec;                  /* 0x03 */
    Sint8 frame;                /* 0x04 */
    Sint8 pad05[3];
    Sint32 valid;               /* 0x08 1 once stored (B_8C78C598, read by 8C064E92) */
    NJS_POINT3 pos;             /* 0x0C */
    Angle3 ang;                 /* 0x18 */
} CHECKPOINT_STORE;             /* 0x24 */

/* The Save Point's work (MAlloc(0x38) by 8C06523C; tp->awp->work[0]). */
typedef struct {
    Sint32 w00;                 /* 0x00 */
    Angle angx;                 /* 0x04 the lamps' swing */
    Angle angy;                 /* 0x08 */
    Angle angz;                 /* 0x0C */
    Angle spdx;                 /* 0x10 swing speed */
    Angle spdy;                 /* 0x14 */
    Sint32 w18;                 /* 0x18 */
    task *lamp[2];              /* 0x1C the lamp children */
    Float col[3];               /* 0x24 the lamps' constant material r, g, b */
    Sint32 timer;               /* 0x30 steps of the time digits left */
    Sint16 count;               /* 0x34 sparkles made */
    Sint16 pad36;
} SAVEPOINT_WK;                 /* 0x38 */

/* a local angle pair of the swing (only x and y are used) */
typedef struct {
    Sint16 x;
    Sint16 y;
    Sint16 z;
} SP_SANG;

#if SA1_PTR32
SA1_ASSERT_SIZE(CHECKPOINT_STORE, 0x24);
SA1_ASSERT_OFFSET(CHECKPOINT_STORE, pos, 0x0C);
SA1_ASSERT_OFFSET(CHECKPOINT_STORE, ang, 0x18);
SA1_ASSERT_SIZE(SAVEPOINT_WK, 0x38);
SA1_ASSERT_OFFSET(SAVEPOINT_WK, lamp, 0x1C);
SA1_ASSERT_OFFSET(SAVEPOINT_WK, col, 0x24);
SA1_ASSERT_OFFSET(SAVEPOINT_WK, timer, 0x30);
SA1_ASSERT_OFFSET(SAVEPOINT_WK, count, 0x34);
#endif

#define SP_WK(tp) (((sa1_anywk *)(tp)->awp)->work[0].ptr)

extern CHECKPOINT_STORE B_8C78C590;     /* the checkpoint store */
extern SAVEPOINT_WK *B_8C78C58C;        /* the work of the Save Point being run */
extern CCL_INFO D_8C1BA808[];           /* O Save Point: one shape */
extern NJS_OBJECT Checkpoint;           /* the post */
extern NJS_OBJECT D_8C1B5440;           /* lamp node 1 of Checkpoint */
extern NJS_OBJECT D_8C1B4B40;           /* lamp node 2 */
extern OBJECT_DRAW_FUNC D_8C1BA83C[];   /* the lamp nodes' draw callbacks (8C06526A) */
extern NJS_POINT3 D_8C1BA854;           /* lamp 1 offset */
extern NJS_POINT3 D_8C1BA860;           /* lamp 2 offset */
extern NUMLAYOUT D_8C1BA86C;            /* the time digits */

void func_8C08AB20(Sint8 min, Sint8 sec, Sint8 fr);     /* set the clock (code_8C08A71E.c) */
void func_8C08AB2E(Sint8 *min, Sint8 *sec, Sint8 *fr);  /* read the clock (code_8C08A71E.c) */
/*
 * The ring count (code_8C08A198.c, Sint16). The restore 8C064EB2 negates
 * its result with no EXTS.W, as a call without a prototype (int) compiles:
 * that spelling on SHC, the real one on PC (same value: the callee returns
 * it sign-extended).
 */
#if defined(TARGET_PC)
Sint16 func_8C08A2BC(void);
#else
Sint32 func_8C08A2BC(void);
#endif
void func_8C07D5AA(Uint8 pno);                          /* code_8C07D560.c */
void func_8C08A198(Sint16 n);                           /* add rings (sa1/protos.h) */
void func_8C091B54(task *tp);                           /* ocp->ssCondition |= 4 (sa1/protos.h) */
Sint32 func_8C091B68(task *tp);                         /* ocp->ssCondition & 4 (sa1/protos.h) */
void func_8C091B5E(task *tp);                           /* ocp->ssCondition |= 0x10 */
void func_8C091BA4(task *tp);                           /* SET object removal (code_8C091B8A.c) */
void func_8C057934(NUMLAYOUT *nd, Sint32 a, Sint32 b);  /* two 2-digit numbers (code_8C057780.c) */
void func_8C045BB6(NJS_POINT3 *pos, NJS_POINT3 *spd, Float scl, Sint32 n); /* a sparkle (code_8C045B20.c) */
Sint32 func_8C099500(void);                             /* njSetTexture of the object texlist (sa1/protos.h) */

void func_8C064E80(void);
void func_8C064EF6(NJS_POINT3 *pos, Angle3 *ang);
void func_8C06510C(task *tp);
void func_8C065180(task *tp);
SAVEPOINT_WK *func_8C06523C(void);
void func_8C06526A(NJS_OBJECT *obj);
void func_8C065386(task *tp);
void func_8C06538A(taskwk *twp);
void func_8C06546E(task *tp, taskwk *twp);
void func_8C0655A0(task *tp, taskwk *twp);
void func_8C0656E4(task *tp, taskwk *twp);
Float func_8C065780(task *tp, taskwk *twp);

void func_8C064E80(void)
{
    Uint8 *p;
    Sint32 i;

    p = (Uint8 *)&B_8C78C590;
    for (i = sizeof(CHECKPOINT_STORE); i != 0; i--) {
        *p++ = 0;
    }
}

Sint32 func_8C064E92(void)
{
    if (GetStageNumber() != B_8C78C590.stage) {
        func_8C064E80();
    }
    return B_8C78C590.valid;
}

void func_8C064EB2(NJS_POINT3 *pos, Angle3 *ang)
{
    CHECKPOINT_STORE *s;

    s = &B_8C78C590;
    *pos = s->pos;
    *ang = s->ang;
    func_8C08AB20(s->min, s->sec, s->frame);
    func_8C08A198(-func_8C08A2BC());
    func_8C07D5AA(0);
}

void func_8C064EF6(NJS_POINT3 *pos, Angle3 *ang)
{
    CHECKPOINT_STORE *s;

    s = &B_8C78C590;
    func_8C08AB2E(&s->min, &s->sec, &s->frame);
    s->pos = *pos;
    s->ang = *ang;
    s->valid = 1;
    s->stage = GetStageNumber();
}

void objexec_O_Save_Point(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (func_8C0919CC(tp)) {
        return;
    }
    B_8C78C58C = (SAVEPOINT_WK *)SP_WK(tp);
    if (func_8C042DC4(tp)) {
        if (twp->mode == 0) {
            twp->mode++;
            SP_WK(tp) = func_8C06523C();
            tp->dest = func_8C06510C;
            tp->disp = func_8C065180;
        }
        B_8C78C58C = (SAVEPOINT_WK *)SP_WK(tp);
        func_8C065180(tp);
        return;
    } else {
        /* the original has an empty branch here */
    }
    switch (twp->mode) {
    case 0:
        twp->mode = 1;
        SP_WK(tp) = func_8C06523C();
        B_8C78C58C = (SAVEPOINT_WK *)SP_WK(tp);
        tp->dest = func_8C06510C;
        tp->disp = func_8C065180;
        B_8C78C58C->lamp[0] = CreateChildTask(2, func_8C065386, tp);
        B_8C78C58C->lamp[1] = CreateChildTask(2, func_8C065386, tp);
        CCL_Init(tp, D_8C1BA808, 4, 1, 1);
        func_8C06538A(twp);
        B_8C78C58C->angx = 0x4000;
        B_8C78C58C->angy = -0x4000;
        if (tp->ocp) {
            func_8C091B5E(tp);
        }
        if (func_8C091B68(tp)) {
            B_8C78C58C->angx = 0;
            twp->mode = 3;
        }
        break;
    case 1:
        func_8C065180(tp);
        func_8C06546E(tp, twp);
        break;
    case 2:
        func_8C065180(tp);
        func_8C06546E(tp, twp);
        func_8C0655A0(tp, twp);
        func_8C0656E4(tp, twp);
        break;
    case 3:
        func_8C065180(tp);
        func_8C06546E(tp, twp);
        func_8C0656E4(tp, twp);
        break;
    case 4:
        func_8C065180(tp);
        break;
    case 5:
        func_8C091BA4(tp);
        break;
    default:
        func_8C091BA4(tp);
        break;
    }
}

void func_8C06510C(task *tp)
{
    if (SP_WK(tp) != NULL) {
        MFree(SP_WK(tp));
        SP_WK(tp) = NULL;
    }
}

void func_8C065180(task *tp)
{
    taskwk *twp;
    NJS_OBJECT *o1;
    NJS_OBJECT *o2;

    twp = tp->twp;
    if (!func_8C038D00(twp->pos.x, twp->pos.y, twp->pos.z, 20.0f)) {
        return;
    }
    B_8C78C58C = (SAVEPOINT_WK *)SP_WK(tp);
    njPushMatrix(NULL);
    njTranslateV(NULL, &twp->pos);
    twp->ang.z ? njRotateZ(NULL, twp->ang.z) : (void)0;
    twp->ang.x ? njRotateX(NULL, twp->ang.x) : (void)0;
    twp->ang.y ? njRotateY(NULL, twp->ang.y) : (void)0;
    func_8C099500();
    o2 = &D_8C1B4B40;
    o1 = &D_8C1B5440;
    if (twp->mode != 1) {
        o1->model->mats->attr_texId = 60;
        o2->model->mats->attr_texId = 60;
    } else {
        o1->model->mats->attr_texId = 59;
        o2->model->mats->attr_texId = 59;
    }
    twp->counter.ptr = &Checkpoint;
    func_8C057460(&Checkpoint, D_8C1BA83C);
    njPopMatrix(1);
}

/*
 * NON_MATCHING: complete; the original also has a TST R0,R0 of the MAlloc
 * result whose branch is gone (an empty if gives TST R14,R14, one word off).
 * The loop and every store are the original's. Verified: LANDING.md.
 */
#ifdef NON_MATCHING
SAVEPOINT_WK *func_8C06523C(void)
{
    SAVEPOINT_WK *wk;
    Uint8 *p;
    Sint32 i;

    wk = (SAVEPOINT_WK *)MAlloc(sizeof(SAVEPOINT_WK));
    p = (Uint8 *)wk;
    for (i = 0; i < (Sint32)sizeof(SAVEPOINT_WK); i++) {
        p[i] = 0;
    }
    return wk;
}
#else
ASM_STUB(SAVEPOINT_WK *func_8C06523C(void))
#endif

void func_8C06526A(NJS_OBJECT *o)
{
    NJS_OBJECT *obj;
    Float *c;

    obj = o;
    c = B_8C78C58C->col;
    func_8C043A20(1.0f, c[0], c[1], c[2]);
    njTranslateV(NULL, (NJS_VECTOR *)obj->pos);
    if (obj == &D_8C1B5440) {
        B_8C78C58C->angy ? njRotateY(NULL, B_8C78C58C->angy) : (void)0;
        B_8C78C58C->angx ? njRotateX(NULL, B_8C78C58C->angx) : (void)0;
    } else {
        -B_8C78C58C->angy ? njRotateY(NULL, -B_8C78C58C->angy) : (void)0;
        B_8C78C58C->angx ? njRotateX(NULL, B_8C78C58C->angx) : (void)0;
    }
    func_8C03700C(obj->model);
    func_8C043A20(0.0f, 0.0f, 0.0f, 0.0f);
}

void func_8C065386(task *tp)
{
}

/*
 * NON_MATCHING: complete; same calls and adds, but the original keeps the
 * two vectors' addresses in R14/R13 and recomputes the matrix address at
 * every call, where SHC here keeps the matrix address. Verified: LANDING.md.
 */
#ifdef NON_MATCHING
void func_8C06538A(taskwk *twp)
{
    NJS_POINT3 b;
    NJS_POINT3 a;
    NJS_MATRIX m;

    njUnitMatrix(m);
    twp->ang.z ? njRotateZ(m, twp->ang.z) : (void)0;
    twp->ang.x ? njRotateX(m, twp->ang.x) : (void)0;
    twp->ang.y ? njRotateY(m, twp->ang.y) : (void)0;
    njCalcVector(m, &D_8C1BA854, &a);
    njCalcVector(m, &D_8C1BA860, &b);
    B_8C78C58C->lamp[0]->twp->pos.x += a.x;
    B_8C78C58C->lamp[0]->twp->pos.y += a.y;
    B_8C78C58C->lamp[0]->twp->pos.z += a.z;
    B_8C78C58C->lamp[1]->twp->pos.x += b.x;
    B_8C78C58C->lamp[1]->twp->pos.y += b.y;
    B_8C78C58C->lamp[1]->twp->pos.z += b.z;
}
#else
ASM_STUB(void func_8C06538A(taskwk *twp))
#endif

/*
 * NON_MATCHING: complete; 4 words of 109: the original shares one stack
 * slot between the collision work and player 0's taskwk (an 8-byte frame),
 * here they take two (12). Verified: LANDING.md.
 */
#ifdef NON_MATCHING
void func_8C06546E(task *tp, taskwk *twp)
{
    colliwk *cwp;

    B_8C78C58C->lamp[0]->twp->ang.x = B_8C78C58C->angx + twp->ang.x;
    B_8C78C58C->lamp[0]->twp->ang.y = -B_8C78C58C->angy + twp->ang.y;
    B_8C78C58C->lamp[0]->twp->ang.z = B_8C78C58C->angz + twp->ang.z;
    B_8C78C58C->lamp[1]->twp->ang.x = B_8C78C58C->angx + twp->ang.x;
    B_8C78C58C->lamp[1]->twp->ang.y = B_8C78C58C->angy + twp->ang.y;
    B_8C78C58C->lamp[1]->twp->ang.z = B_8C78C58C->angz + twp->ang.z;
    if (twp->mode == 1 && ((cwp = CWP(twp))->flag & 2)
        && cwp->hit_cwp->mytask == GetPlayerTaskPointer(0)) {
        twp->mode = 2;
        B_8C78C58C->spdy = SA1_FTOI(func_8C065780(tp, twp) * 1820.44434f);
        B_8C78C58C->timer = 300;
        func_8C064EF6(&playertwp[0]->pos, &playertwp[0]->ang);
        func_8C091B54(tp);
        func_8C0940DA(10, 0, 0, 0);
    }
    CCL_Entry(twp);
}
#else
ASM_STUB(void func_8C06546E(task *tp, taskwk *twp))
#endif

/*
 * NON_MATCHING: complete; the original reaches the four shorts of the swing
 * through pointer registers (R13, R11, R12 and a stack slot: it looks like an
 * inlined helper taking their addresses), here through the frame. Same
 * arithmetic, same calls. Verified: LANDING.md.
 */
#ifdef NON_MATCHING
void func_8C0655A0(task *tp, taskwk *twp)
{
    SP_SANG spd;
    SP_SANG ang;
    NJS_POINT3 vec;
    NJS_POINT3 pos;
    Sint16 a;
    Sint16 t;

    ang.x = B_8C78C58C->angx;
    ang.y = B_8C78C58C->angy;
    spd.x = B_8C78C58C->spdx;
    spd.y = B_8C78C58C->spdy;
    ang.x += spd.x;
    ang.y += spd.y;
    spd.y = SA1_FTOI((Float)spd.y * 0.99499995f);
    a = SA1_FTOI(_builtin_fabsf((Float)spd.y));
    if (a < 0xE38) {
        t = (ang.x > 0x2000) ? 0x47D2 - ang.x : ang.x;
        spd.x = -SA1_FTOI((Float)(0xE38 - a) * (Float)t * 0.0000122070307f);
    }
    B_8C78C58C->angx = ang.x;
    B_8C78C58C->angy = ang.y;
    B_8C78C58C->spdx = spd.x;
    B_8C78C58C->spdy = spd.y;
    if (spd.x == 0 && spd.y == 0) {
        twp->mode = 3;
    } else if (B_8C78C58C->count < 3) {
        vec.x = 0.0f;
        vec.y = -0.29999999f;
        vec.z = 0.0f;
        pos = playertwp[0]->pos;
        pos.y += 4.0f;
        func_8C045BB6(&pos, &vec, 0.099999996f, 0x38E);
        B_8C78C58C->count++;
    }
}
#else
ASM_STUB(void func_8C0655A0(task *tp, taskwk *twp))
#endif

void func_8C0656E4(task *tp, taskwk *twp)
{
    if (B_8C78C58C->timer > 0) {
        B_8C78C58C->timer--;
        switch ((300 - B_8C78C58C->timer) / 10) {
        case 1:
        case 3:
        case 5:
        case 7:
        case 9:
        case 11:
            break;
        default:
            func_8C057934(&D_8C1BA86C, (Uint8)B_8C78C590.min, (Uint8)B_8C78C590.sec);
            break;
        }
    }
}

Float func_8C065780(task *tp, taskwk *twp)
{
    Float spd;
    Sint32 d;

    spd = njScalor(&func_8C07CFDE(0)->spd);
    d = SubAngle(0x4000 - playertwp[0]->ang.y, twp->ang.y);
    if (SA1_FTOI(_builtin_fabsf((Float)d)) > 0x4000) {
        return -spd;
    }
    return spd;
}
