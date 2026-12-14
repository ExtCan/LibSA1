/*
 * 1ST_READ chunk 8C063100-8C064980: the rockets (Rocket H, Rocket HS,
 * Rocket V, Rocket VS).
 *
 * A rocket is a launcher (the SET object) and a flying part, a child task
 * of the launcher made by 8C063740 (H) or 8C06383A (V) with
 * CreateElementalTask(15, 3, 8C063ABC). The flying part waits on the
 * launcher (mode 1), then catches player 0 or 1 when one stands at its grip
 * (8C063F60), pulls the player in (8C064108), and flies, H towards the
 * target point scl (an absolute point: 8C0635FC turns the launcher to it),
 * V straight up, until the player lets go (jump), the target is passed
 * (H: the horizontal distance from the start, 8C063DC2) or 300 units above
 * scl.y (V, 8C063E4A); then it blinks out and frees itself (8C063BEA,
 * 8C063C66). The V ride pushes an EVENT camera 8C01AD2C(8C0211AC, 0, 2) for
 * player 0 and pops it with 8C01AE60 (gsa1_100_plan.md R100.7: 8C0211AC
 * stays address-only).
 *
 * HS and VS are the armed variants: they wait for the switch whose ID is
 * ang.x & 15 (kept in smode, 8C0635FC / 8C06369C), read with 8C067D84, and
 * clear it again when their launcher closes.
 *
 * Every rocket draws only through 8C0663CA (tp->disp(tp)): the four execs,
 * the flying part (8C063ABC, 8C063B72, 8C063B82, 8C063B92) and the blink
 * (8C063BEA, 8C063C66) call it (gsa1_100_plan.md R100.1).
 *
 * Launcher work: twp->mode 0 init, 1 wait, 2 open, 3 open and wait, 4 close;
 * twp->smode the switch ID (armed) or the flying part's slot (flying part);
 * twp->btimer 4 = the flying part has gone (8C063DC2 / 8C063E4A set it),
 * 8 = the SET manager took the object (the flying part frees itself);
 * twp->counter.ptr the NJS_ACTION, twp->value.f its frame, twp->timer.ptr
 * the moving land object (8C066F72).
 * Flying part: twp->mode 0 init, 1 rise, 2 wait for a player, 3 pull in,
 * 4 ride, 5 ride (player held), 6 blink, 7 gone, 8 launcher gone;
 * twp->btimer 16 = vertical, 32 = flying; twp->value.tp the player's task;
 * mwp->work.ptr the launcher's taskwk, mwp->acc the grip point (mode 2) or
 * the speed (acc.x, modes 4-5), mwp->spd the step, mwp->rad the target's
 * horizontal distance squared (H), mwp->height the pull-in counter,
 * mwp->weight the rise counter or the ride's last frame; fwp->pos_spd the
 * start point; awp: ROCKET_FLYWK.
 *
 * Staged by p-dc-B2 (1.0.0 chunk B part 2).
 */
#include "common.h"
#include "ninja.h"
#include "task.h"
#include "sa1/sa1.h"
#include "sa1/shc_intrinsics.h"

/* the launcher's task.awp (CAlloc(1, 0x10)) */
typedef struct {
    Float dist2;                /* 0x00 target's horizontal distance squared (8C0635FC) */
    Angle angz;                 /* 0x04 pitch towards the target (8C066798), the flying part's ang.z */
    Sint32 w08;
    Sint32 w0C;
} ROCKET_AWP;                   /* 0x10 */

/* the flying part's task.awp (CAlloc(1, 0x10)) */
typedef struct {
    Sint8 lit;                  /* 0x00 1 while flying: flame and smoke (8C06426A) */
    Sint8 pad01[3];
    Float cell;                 /* 0x04 flame sprite cell 0..2 (8C0646C0) */
    Sint32 w08;
    Sint32 w0C;
} ROCKET_FLYWK;                 /* 0x10 */

/* The event camera's parameter block B_8C6B7010 (CAMPARAM_CC of
 * code_8C019F4A.c, 9 words): the V ride writes the camera's point at +0x10. */
typedef struct {
    Uint32 w00[4];
    NJS_POINT3 pos;             /* 0x10 */
    Uint32 w1C[2];
} ROCKET_CAMPARAM;              /* 0x24 */

SA1_ASSERT_SIZE(ROCKET_AWP, 0x10);
SA1_ASSERT_SIZE(ROCKET_FLYWK, 0x10);
SA1_ASSERT_SIZE(ROCKET_CAMPARAM, 0x24);

struct sa1_effect_list;
typedef struct {
    Sint32 w[15];
} ROCKET_EFFECT_PARAM;          /* SA1_EFFECT_PARAM of code_8C0465E0.c (0x3C), only passed on */

/* Particle node (SA1_EFFECT of code_8C0465E0.c / code_8C0D67C0.c) */
typedef struct rocket_effect {
    struct rocket_effect *next; /* DC 0x00 */
    void (*exec)(struct rocket_effect *ep, struct sa1_effect_list *list); /* DC 0x04 */
    Sint16 w08;                 /* DC 0x08 */
    Sint16 cell;                /* DC 0x0A */
    Angle ang;                  /* DC 0x0C */
    Float frame;                /* DC 0x10 */
    Float scl;                  /* DC 0x14 */
    NJS_POINT3 pos;             /* DC 0x18 */
    NJS_POINT3 spd;             /* DC 0x24 */
    NJS_ARGB argb;              /* DC 0x30 */
    Float f40;                  /* DC 0x40 */
    ROCKET_EFFECT_PARAM *param; /* DC 0x44 */
} ROCKET_EFFECT;                /* DC 0x48 */

#if SA1_PTR32
SA1_ASSERT_SIZE(ROCKET_EFFECT, 0x48);
SA1_ASSERT_OFFSET(ROCKET_EFFECT, pos, 0x18);
SA1_ASSERT_OFFSET(ROCKET_EFFECT, argb, 0x30);
SA1_ASSERT_OFFSET(ROCKET_EFFECT, param, 0x44);
#endif

typedef void (*ROCKET_EFFECT_EXEC)(ROCKET_EFFECT *ep, struct sa1_effect_list *list);

extern ROCKET_EFFECT *func_8C09DDFC(struct sa1_effect_list *list, ROCKET_EFFECT_EXEC exec); /* take a particle (code_8C046480.c) */
extern void func_8C0464EE(ROCKET_EFFECT *ep, struct sa1_effect_list *list);                 /* particle exec (code_8C046480.c) */
extern void func_8C01AD2C(void (*func)(void), Sint8 adjust, Sint8 direct);  /* push an EVENT camera (sa1/protos.h) */
extern void func_8C01AE60(void);                                            /* pop the EVENT camera (code_8C01ABDC.c) */
extern Sint32 func_8C099500(void);                                          /* set the object texture list (sa1/protos.h) */
extern void func_8C0211AC(void);                                            /* the rockets' camera mode (address only, R100.7) */
extern void func_8C052940(task *tp, NJS_OBJECT *obj);                       /* withdraw a moving land collision object (code_8C052518.c) */
extern void func_8C052A5E(NJS_OBJECT *obj);                                 /* give back a moving land object (code_8C052A00.c) */
extern void func_8C066352(NJS_POINT3 *a, NJS_POINT3 *b, NJS_POINT3 *out);   /* out = a + b (code_8C066320.c) */
extern void func_8C0663CA(task *tp);                                        /* tp->disp(tp) (code_8C066320.c) */
extern void func_8C066798(NJS_POINT3 *v, Angle *angy, Angle *angx);         /* direction angles (code_8C066320.c) */
extern NJS_OBJECT *func_8C066F72(task *tp, NJS_MODEL *mdl);                 /* make the moving land object (code_8C066320.c) */
extern void func_8C066FEA(taskwk *twp, NJS_OBJECT *obj);                    /* keep it on the task (code_8C066320.c) */
extern void func_8C0670B4(taskwk *twp, NJS_OBJECT *obj);                    /* its collision on near a player (code_8C0673E0.c) */
extern void func_8C0670FE(taskwk *twp);                                     /* collision shapes on (code_8C0673E0.c) */
extern void func_8C067126(taskwk *twp);                                     /* collision shapes off (code_8C0673E0.c) */
extern void func_8C067D64(Uint32 id, Sint32 on);                            /* set a switch flag (O SWITCH TU 8C067480) */
extern Sint32 func_8C067D84(Uint32 id);                                     /* switch flag id is on (O SWITCH TU 8C067480) */

extern NJS_ACTION D_8C1AD61C;           /* the launcher's action */
extern NJS_ACTION D_8C1B1200;           /* the flying part's action, H */
extern NJS_ACTION D_8C1B16C4;           /* the flying part's action, V */
extern NJS_OBJECT Rocket_Platform[];    /* the launcher's moving land model; an array here, as the
                                         * original reads its model base + displacement */
extern CCL_INFO D_8C154F2C[];           /* the flying part's collision shape */
extern NJS_POINT3 D_8C154F60[];         /* grip point per character, player space */
extern NJS_POINT3 D_8C154FC0[];         /* hang point per character, H */
extern NJS_POINT3 D_8C155020[];         /* hang point per character, V */
extern char D_8C155080[];               /* edit-mode labels (njPrintC) */
extern char D_8C155090[];
extern NJS_SPRITE D_8C1BA540;           /* the flame */
extern struct sa1_effect_list *D_8C1BA628; /* the smoke's particle list */
extern ROCKET_EFFECT_PARAM D_8C1BA62C;  /* the smoke's parameters */
extern ROCKET_CAMPARAM B_8C6B7010;      /* event camera parameters */
extern taskwk *B_8C78C564[10];          /* flying parts in use */
extern NJS_POINT3 B_8C754A54;           /* scratch vectors of this file */
extern NJS_POINT3 B_8C754A60;
extern NJS_POINT3 B_8C754A84;
extern NJS_POINT3 B_8C754A90;
extern NJS_MATRIX B_8C754A9C;           /* scratch matrix of 8C0644EA */

void func_8C0635C0(void);
Sint32 func_8C0635D8(taskwk *twp);
void func_8C0635FC(task *tp);
void func_8C06369C(task *tp);
void func_8C063740(task *tp);
void func_8C06383A(task *tp);
void func_8C0639F0(task *tp);
void func_8C063A16(task *tp);
void func_8C063A42(task *tp);
void func_8C063AA6(task *tp);
void func_8C063ABC(task *tp);
void func_8C063B72(task *tp);
void func_8C063B82(task *tp);
void func_8C063B92(task *tp);
void func_8C063BEA(task *tp);
void func_8C063C66(task *tp);
void func_8C063CA0(task *tp);
void func_8C063CA6(task *tp);
void func_8C063CEA(task *tp);
void func_8C063CF0(task *tp);
void func_8C063D30(taskwk *twp, motionwk *mwp);
void func_8C063DC2(task *tp);
void func_8C063E4A(task *tp);
Sint32 func_8C063F60(task *tp, Uint8 pno);
Sint32 func_8C064108(task *tp);
Sint32 func_8C06426A(task *tp);
void func_8C0643A0(task *tp);
void func_8C0644EA(taskwk *twp, NJS_ACTION *action, Float frame, NJS_POINT3 *out);
void func_8C0645A0(task *tp);
void func_8C064624(task *tp);
void func_8C064636(NJS_POINT3 *pos, NJS_POINT3 *spd, Float scl);
void func_8C0646C0(task *tp);
void func_8C064830(task *tp);

#define ROCKET_LAST_FRAME(twp) \
    ((Float)((NJS_ACTION *)(twp)->counter.ptr)->motion->nbFrame - 1.0f)

/*
 * The armed rockets' "back to waiting" (mode 1, frame 0). The original is an
 * inline helper (SHC "#pragma inline": the caller copies tp into R4 first);
 * only the SHC build needs the pragma.
 */
#if !defined(TARGET_PC)
#pragma inline(rocket_rewait)
#endif
static void rocket_rewait(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    twp->mode = 1;
    twp->value.f = 0.0f;
}

void objexec_Rocket_H(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (func_8C042DC4(tp)) {
        njPrintC(0x00110013, D_8C155080);
    }
    if (func_8C0919CC(tp)) {
        twp->btimer |= 8;
        return;
    }
    switch (twp->mode) {
    case 0:
        func_8C0635FC(tp);
        func_8C063740(tp);
        break;
    case 1:
        if (twp->btimer & 4) {
            func_8C063740(tp);
        }
        break;
    case 2:
        if ((twp->value.f += 0.049999998f) >= ROCKET_LAST_FRAME(twp)) {
            func_8C0639F0(tp);
        }
        break;
    case 3:
        if (twp->btimer & 4) {
            func_8C063A16(tp);
        }
        break;
    case 4:
        if (0.0f > (twp->value.f -= 0.049999998f)) {
            func_8C063740(tp);
        }
        break;
    }
    func_8C0670B4(twp, (NJS_OBJECT *)twp->timer.ptr);
    func_8C0663CA(tp);
}

void objexec_Rocket_HS(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (func_8C042DC4(tp)) {
        njPrintC(0x00110010, D_8C155090);
        njPrintC(0x00110013, D_8C155080);
    }
    if (func_8C0919CC(tp)) {
        twp->btimer |= 8;
        return;
    }
    switch (twp->mode) {
    case 0:
        func_8C0635FC(tp);
        break;
    case 1:
        if (func_8C067D84((Uint8)twp->smode)) {
            func_8C063740(tp);
        }
        break;
    case 2:
        if ((twp->value.f += 0.049999998f) >= ROCKET_LAST_FRAME(twp)) {
            func_8C0639F0(tp);
        }
        break;
    case 3:
        if (twp->btimer & 4) {
            func_8C063A16(tp);
        }
        break;
    case 4:
        if (0.0f > (twp->value.f -= 0.049999998f)) {
            func_8C067D64((Uint8)twp->smode, 0);
            rocket_rewait(tp);
        }
        break;
    }
    func_8C0670B4(twp, (NJS_OBJECT *)twp->timer.ptr);
    func_8C0663CA(tp);
}

void objexec_Rocket_V(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (func_8C042DC4(tp)) {
        njPrintC(0x00110013, D_8C155080);
    }
    if (func_8C0919CC(tp)) {
        twp->btimer |= 8;
        return;
    }
    switch (twp->mode) {
    case 0:
        func_8C06369C(tp);
        func_8C06383A(tp);
        break;
    case 1:
        if (twp->btimer & 4) {
            func_8C06383A(tp);
        }
        break;
    case 2:
        if ((twp->value.f += 0.049999998f) >= ROCKET_LAST_FRAME(twp)) {
            func_8C0639F0(tp);
        }
        break;
    case 3:
        if (twp->btimer & 4) {
            func_8C063A16(tp);
        }
        break;
    case 4:
        if (0.0f > (twp->value.f -= 0.049999998f)) {
            func_8C06383A(tp);
        }
        break;
    }
    func_8C0670B4(twp, (NJS_OBJECT *)twp->timer.ptr);
    func_8C0663CA(tp);
}

void objexec_Rocket_VS(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (func_8C042DC4(tp)) {
        njPrintC(0x00110010, D_8C155090);
        njPrintC(0x00110013, D_8C155080);
    }
    if (func_8C0919CC(tp)) {
        twp->btimer |= 8;
        return;
    }
    switch (twp->mode) {
    case 0:
        func_8C06369C(tp);
        break;
    case 1:
        if (func_8C067D84((Uint8)twp->smode)) {
            func_8C06383A(tp);
        }
        break;
    case 2:
        if ((twp->value.f += 0.049999998f) >= ROCKET_LAST_FRAME(twp)) {
            func_8C0639F0(tp);
        }
        break;
    case 3:
        if (twp->btimer & 4) {
            func_8C063A16(tp);
        }
        break;
    case 4:
        if (0.0f > (twp->value.f -= 0.049999998f)) {
            func_8C067D64((Uint8)twp->smode, 0);
            rocket_rewait(tp);
        }
        break;
    }
    func_8C0670B4(twp, (NJS_OBJECT *)twp->timer.ptr);
    func_8C0663CA(tp);
}

/* reset: no flying part in use (8C058E48's stage-start list) */
void func_8C0635C0(void)
{
    Sint32 i;
    taskwk **p;

    p = B_8C78C564;
    for (i = 0; i < 10; i++) {
        *p++ = NULL;
    }
}

/* take a slot of B_8C78C564 for a flying part: 1, or 0 when all 10 are used */
Sint32 func_8C0635D8(taskwk *twp)
{
    taskwk **p;
    Sint32 i;

    p = B_8C78C564;
    for (i = 0; i < 10; i++) {
        if (*p == NULL) {
            *p = twp;
            twp->smode = i;
            return 1;
        }
        p++;
    }
    return 0;
}

/* Rocket H / HS init: turn to the target point scl */
/* NON_MATCHING: register allocation only (tp/v in R12/R13 swapped, FMAC operands in FR4/FR5); same instructions */
#ifdef NON_MATCHING
void func_8C0635FC(task *tp)
{
    taskwk *twp;
    ROCKET_AWP *awp;
    NJS_POINT3 *v;
    NJS_OBJECT *obj;

    v = &B_8C754A54;
    twp = tp->twp;
    awp = (ROCKET_AWP *)tp->awp;
    twp->counter.ptr = &D_8C1AD61C;
    tp->disp = func_8C063A42;
    tp->dest = func_8C063AA6;
    twp->mode = 1;
    twp->smode = twp->ang.x & 15;
    twp->ang.x = 0;
    v->x = twp->scl.x - twp->pos.x;
    v->y = twp->scl.y - twp->pos.y;
    v->z = twp->scl.z - twp->pos.z;
    func_8C066798(v, &twp->ang.y, &awp->angz);
    awp->dist2 = SA1_FMAC(v->x, v->x, v->z * v->z);
    if ((obj = func_8C066F72(tp, Rocket_Platform->model)) != NULL) {
        twp->timer.ptr = obj;
        func_8C066FEA(twp, obj);
    }
}
#else
ASM_STUB(void func_8C0635FC(task *tp))
#endif

/* Rocket V / VS init */
void func_8C06369C(task *tp)
{
    taskwk *twp;
    NJS_OBJECT *obj;

    twp = tp->twp;
    twp->counter.ptr = &D_8C1AD61C;
    tp->disp = func_8C063A42;
    tp->dest = func_8C063AA6;
    twp->mode = 1;
    twp->smode = twp->ang.x & 15;
    twp->ang.x = 0;
    if ((obj = func_8C066F72(tp, Rocket_Platform->model)) != NULL) {
        twp->timer.ptr = obj;
        func_8C066FEA(twp, obj);
    }
}

/* Rocket H: open the launcher and make the flying part */
void func_8C063740(task *tp)
{
    taskwk *twp;
    ROCKET_AWP *awp;
    task *ctp;
    taskwk *ctwp;
    motionwk *cmwp;
    Float rise;

    twp = tp->twp;
    awp = (ROCKET_AWP *)tp->awp;
    twp->mode = 2;
    twp->value.f = 0.0f;
    twp->btimer &= ~4;
    if (func_8C042DC4(tp)) {
        return;
    }
    if ((ctp = CreateElementalTask(15, 3, func_8C063ABC)) == NULL) {
        return;
    }
    ctwp = ctp->twp;
    cmwp = ctp->mwp;
    twp->mode = 2;
    ctp->ptp = tp;
    ctwp->counter.ptr = &D_8C1B1200;
    ctwp->pos.x = twp->pos.x;
    ctwp->pos.y = twp->pos.y;
    ctwp->pos.z = twp->pos.z;
    ctwp->scl.x = twp->scl.x;
    ctwp->scl.y = twp->scl.y;
    ctwp->scl.z = twp->scl.z;
    ctwp->ang.y = twp->ang.y;
    ctwp->ang.z = awp->angz;
    cmwp->work.ptr = twp;
    cmwp->weight = (Float)((NJS_ACTION *)twp->counter.ptr)->motion->nbFrame * 20.0f;
    cmwp->rad = awp->dist2;
    func_8C0644EA(ctwp, (NJS_ACTION *)ctwp->counter.ptr, ctwp->timer.f, &B_8C754A54);
    rise = 8.0f - B_8C754A54.y;
    cmwp->spd.y = rise / cmwp->weight;
    func_8C0635D8(ctwp);
    func_8C09413A(0x2C1, 0, 0, 0, twp->pos.x, twp->pos.y, twp->pos.z);
}

/* Rocket V: open the launcher and make the flying part */
void func_8C06383A(task *tp)
{
    taskwk *twp;
    task *ctp;
    taskwk *ctwp;
    motionwk *cmwp;
    NJS_POINT3 *v;
    NJS_POINT3 *w;
    Float rise;

    twp = tp->twp;
    twp->mode = 2;
    twp->value.f = 0.0f;
    twp->btimer &= ~4;
    if (func_8C042DC4(tp)) {
        return;
    }
    if ((ctp = CreateElementalTask(15, 3, func_8C063ABC)) == NULL) {
        return;
    }
    ctwp = ctp->twp;
    cmwp = ctp->mwp;
    twp->mode = 2;
    ctp->ptp = tp;
    ctwp->btimer |= 16;
    ctwp->counter.ptr = &D_8C1B16C4;
    ctwp->timer.f = 2.0f;
    v = &B_8C754A54;
    v->x = 4.0f;
    v->y = 0.0f;
    v->z = 0.0f;
    njPushMatrix(D_8C67C640);
    twp->ang.y ? njRotateY(NULL, twp->ang.y) : (void)0;
    njCalcVector(NULL, &B_8C754A54, &B_8C754A60);
    njPopMatrix(1);
    w = &B_8C754A60;
    ctwp->pos.x = twp->pos.x + w->x;
    ctwp->pos.y = twp->pos.y;
    ctwp->pos.z = twp->pos.z + w->z;
    ctwp->scl.x = twp->scl.x;
    ctwp->scl.y = twp->scl.y;
    ctwp->scl.z = twp->scl.z;
    ctwp->ang.y = twp->ang.y + 0x8000;
    ctwp->ang.z = 0x4000;
    cmwp->work.ptr = twp;
    cmwp->weight = (Float)((NJS_ACTION *)twp->counter.ptr)->motion->nbFrame * 20.0f;
    func_8C0644EA(ctwp, (NJS_ACTION *)ctwp->counter.ptr, ctwp->timer.f, &B_8C754A54);
    rise = 8.0f - v->y;
    cmwp->spd.y = rise / cmwp->weight;
    func_8C09413A(0x2C1, 0, 0, 0, twp->pos.x, twp->pos.y, twp->pos.z);
}

/* launcher fully open */
void func_8C0639F0(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    twp->mode = 3;
    twp->value.f = ROCKET_LAST_FRAME(twp);
}

/* launcher closes */
void func_8C063A16(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    twp->mode = 4;
    twp->value.f = ROCKET_LAST_FRAME(twp);
    twp->btimer &= ~4;
}

/* launcher display */
void func_8C063A42(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (!func_8C038D00(twp->pos.x, twp->pos.y, twp->pos.z, 30.0f)) {
        return;
    }
    func_8C099500();
    njPushMatrix(NULL);
    njTranslateV(NULL, &twp->pos);
    twp->ang.y ? njRotateY(NULL, twp->ang.y) : (void)0;
    func_8C040942((NJS_ACTION *)twp->counter.ptr, twp->value.f);
    njPopMatrix(1);
}

/* launcher dest */
void func_8C063AA6(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    func_8C052940(tp, (NJS_OBJECT *)twp->timer.ptr);
    func_8C052A5E((NJS_OBJECT *)twp->timer.ptr);
}

/* flying part exec, modes 0-2 */
void func_8C063ABC(task *tp)
{
    motionwk *mwp;
    taskwk *ptwp;
    taskwk *twp;

    mwp = tp->mwp;
    ptwp = tp->ptp->twp;
    twp = tp->twp;
    if (ptwp != (taskwk *)mwp->work.ptr || (ptwp->btimer & 8)) {
        FreeTask(tp);
    } else {
        switch (twp->mode) {
        case 0:
            func_8C063CF0(tp);
            break;
        case 1:
            func_8C063D30(twp, mwp);
            break;
        case 2:
            if (!func_8C063F60(tp, 0)) {
                func_8C063F60(tp, 1);
            }
            break;
        }
        func_8C02F63C(twp);
        func_8C0663CA(tp);
    }
}

/* flying part exec, mode 3: pull the player in */
void func_8C063B72(task *tp)
{
    func_8C064108(tp);
    func_8C0663CA(tp);
}

/* flying part exec, mode 4: take off */
void func_8C063B82(task *tp)
{
    func_8C06426A(tp);
    func_8C0663CA(tp);
}

/* flying part exec, mode 5: the ride */
void func_8C063B92(task *tp)
{
    taskwk *twp;
    taskwk *ptwp;

    twp = tp->twp;
    if (twp->btimer & 8) {
        ptwp = twp->value.tp->twp;
        tp->exec = func_8C063CEA;
        twp->mode = 8;
        SetInputP(ptwp->counter.b[0], 24);
        func_8C0670FE(ptwp);
        return;
    }
    if (!(twp->btimer & 16)) {
        func_8C063DC2(tp);
    } else {
        func_8C063E4A(tp);
    }
    func_8C0663CA(tp);
    func_8C064830(tp);
    func_8C0643A0(tp);
}

/* flying part exec, H after the ride: blink, gone after 60 frames */
/* NON_MATCHING: one register only (the pool load of 8C0663CA in R3, the original R2) */
#ifdef NON_MATCHING
void func_8C063BEA(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    twp->wtimer++;
    if (twp->wtimer == 60) {
        tp->exec = func_8C063CA0;
        twp->mode = 7;
    }
    if (twp->wtimer <= 30 || (twp->wtimer & 3)) {
        func_8C0663CA(tp);
        func_8C0643A0(tp);
    }
}
#else
ASM_STUB(void func_8C063BEA(task *tp))
#endif

/* flying part exec, V after the ride: blink, then wait for the player */
/* NON_MATCHING: one register only (the pool load of 8C0663CA in R2, the original R3) */
#ifdef NON_MATCHING
void func_8C063C66(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    twp->wtimer++;
    if (twp->wtimer == 30) {
        tp->exec = func_8C063CA6;
        twp->mode = 7;
    }
    if (twp->wtimer & 3) {
        func_8C0663CA(tp);
        func_8C0643A0(tp);
    }
}
#else
ASM_STUB(void func_8C063C66(task *tp))
#endif

void func_8C063CA0(task *tp)
{
    FreeTask(tp);
}

/* V gone: pop player 0's camera once the player lands or falls below scl.y */
/* NON_MATCHING: register allocation (twp in R5, ptwp in R4: the original R4/R5) and one MOV more */
#ifdef NON_MATCHING
void func_8C063CA6(task *tp)
{
    taskwk *twp;
    taskwk *ptwp;

    twp = tp->twp;
    ptwp = twp->value.tp->twp;
    if ((twp->btimer & 16) && ((ptwp->flag & 3) || ptwp->pos.y < twp->scl.y)) {
        if (ptwp->counter.b[0] == 0) {
            func_8C01AE60();
        }
        FreeTask(tp);
    }
}
#else
ASM_STUB(void func_8C063CA6(task *tp))
#endif

void func_8C063CEA(task *tp)
{
    FreeTask(tp);
}

/* flying part, mode 0 */
void func_8C063CF0(task *tp)
{
    taskwk *twp;
    sa1_forcewk *fwp;

    twp = tp->twp;
    fwp = (sa1_forcewk *)tp->fwp;
    twp->mode = 1;
    tp->disp = func_8C0645A0;
    tp->dest = func_8C064624;
    fwp->pos_spd.x = twp->pos.x;
    fwp->pos_spd.y = twp->pos.y;
    fwp->pos_spd.z = twp->pos.z;
    CCL_Init(tp, D_8C154F2C, 4, 1, 1);
}

/* flying part, mode 1: rise out of the launcher */
void func_8C063D30(taskwk *twp, motionwk *mwp)
{
    NJS_POINT3 *v;

    mwp->weight -= 1.0f;
    if (mwp->weight > 0.0f) {
        twp->pos.y += mwp->spd.y;
    } else {
        twp->mode = 2;
        func_8C0644EA(twp, (NJS_ACTION *)twp->counter.ptr, twp->timer.f, &B_8C754A54);
        v = &B_8C754A54;
        mwp->acc.x = twp->pos.x + v->x;
        mwp->acc.y = twp->pos.y + v->y;
        mwp->acc.z = twp->pos.z + v->z;
    }
}

/* the H ride: let go on jump or past the target */
void func_8C063DC2(task *tp)
{
    taskwk *twp;
    motionwk *mwp;
    sa1_forcewk *fwp;
    taskwk *ptwp;
    Float dx;
    Float dz;

    twp = tp->twp;
    mwp = tp->mwp;
    ptwp = twp->value.tp->twp;
    fwp = (sa1_forcewk *)tp->fwp;
    twp->wtimer++;
    if (twp->wtimer == 10) {
        twp->btimer |= 4;
    }
    dx = twp->pos.x - fwp->pos_spd.x;
    dz = twp->pos.z - fwp->pos_spd.z;
    if (((B_8C754DA8[0]->press & (D_8C19E38C | D_8C19E390)) && (twp->btimer & 4))
        || SA1_FMAC(dx, dx, dz * dz) > mwp->rad) {
        tp->exec = func_8C063BEA;
        twp->mode = 6;
        twp->wtimer = 0;
        SetInputP(ptwp->counter.b[0], 24);
        func_8C0670FE(ptwp);
    }
}

/* the V ride: player 0's camera; let go on jump or 300 above scl.y */
void func_8C063E4A(task *tp)
{
    taskwk *twp;
    taskwk *ptwp;

    twp = tp->twp;
    ptwp = twp->value.tp->twp;
    twp->wtimer++;
    if (twp->wtimer == 15) {
        twp->btimer |= 4;
        if (ptwp->counter.b[0] == 0) {
            B_8C6B7010.pos.x = twp->scl.x;
            B_8C6B7010.pos.y = twp->scl.y;
            B_8C6B7010.pos.z = twp->scl.z;
            func_8C01AD2C(func_8C0211AC, 0, 2);
        }
    }
    if (((B_8C754DA8[0]->press & (D_8C19E38C | D_8C19E390)) && (twp->btimer & 4))
        || twp->pos.y > twp->scl.y + 300.0f) {
        tp->exec = func_8C063C66;
        twp->mode = 6;
        twp->wtimer = 0;
        SetInputP(ptwp->counter.b[0], 24);
        if (GetPlayerNumber() || ptwp->pos.y < twp->scl.y) {
            if (ptwp->counter.b[0] == 0) {
                func_8C01AE60();
            }
        }
        func_8C0670FE(ptwp);
    }
}

/* flying part, mode 2: catch player pno when its grip point is at ours */
/* NON_MATCHING: register allocation and scheduling (FR4/FR6 of the grip distance, the 8.0/6.0 constant loads, one instruction fewer) */
#ifdef NON_MATCHING
Sint32 func_8C063F60(task *tp, Uint8 pno)
{
    motionwk *mwp;
    taskwk *twp;
    task *ptp;
    taskwk *ptwp;
    NJS_POINT3 *v;
    NJS_POINT3 *g;
    NJS_POINT3 *w;
    Float r;
    NJS_POINT3 d;
    NJS_POINT3 p;

    twp = tp->twp;
    mwp = tp->mwp;
    ptp = GetPlayerTaskPointer(pno);
    if (ptp == NULL || (twp->btimer & 8)) {
        return 0;
    }
    ptwp = ptp->twp;
    if (!(ptwp->flag & 3)) {
        return 0;
    }
    g = &D_8C154F60[(Uint8)ptwp->counter.b[1]];
    v = &B_8C754A54;
    v->x = g->x;
    v->y = g->y;
    v->z = g->z;
    PConvertVector_P2G(ptwp, v);
    p.x = ptwp->pos.x + v->x;
    p.y = ptwp->pos.y + v->y;
    p.z = ptwp->pos.z + v->z;
    d.x = p.x - mwp->acc.x;
    d.y = p.y - mwp->acc.y;
    d.z = p.z - mwp->acc.z;
    if (_builtin_fabsf(d.y) > 2.0f) {
        return 0;
    }
    r = SH_ONLY(d.x * d.x + d.y * d.y + d.z * d.z) PC_ONLY(SA1_FMAC(d.z, d.z, SA1_FMAC(d.x, d.x, d.y * d.y)));
    if (r > 30.25f) {
        return 0;
    }
    twp->mode = 3;
    tp->exec = func_8C063B72;
    twp->value.tp = ptp;
    SetInputP(pno, 20);
    if (!(twp->btimer & 16)) {
        v->x = 1.0f;
        v->y = 0.0f;
    } else {
        v->x = 0.0f;
        v->y = 1.0f;
    }
    v->z = 0.0f;
    njPushMatrix(D_8C67C640);
    twp->ang.y ? njRotateY(NULL, twp->ang.y) : (void)0;
    twp->ang.z ? njRotateZ(NULL, twp->ang.z) : (void)0;
    njCalcVector(NULL, &B_8C754A54, &B_8C754A60);
    njPopMatrix(1);
    w = &B_8C754A60;
    func_8C07C9FA(ptwp->counter.b[0], w->x, w->y, w->z);
    mwp->height = 6.0f;
    mwp->spd.x = (mwp->acc.x - p.x) / 8.0f;
    mwp->spd.y = (p.y - mwp->acc.y) / 8.0f;
    mwp->spd.z = (mwp->acc.z - p.z) / 8.0f;
    return 1;
}
#else
ASM_STUB(Sint32 func_8C063F60(task *tp, Uint8 pno))
#endif

/* flying part, mode 3: pull the player in for 6 frames, then hang on */
/* NON_MATCHING: register allocation only (ptwp/v in R12/R13 swapped) */
#ifdef NON_MATCHING
Sint32 func_8C064108(task *tp)
{
    motionwk *mwp;
    taskwk *twp;
    taskwk *ptwp;
    NJS_POINT3 *v;
    NJS_POINT3 *g;
    Float y;

    twp = tp->twp;
    mwp = tp->mwp;
    ptwp = twp->value.tp->twp;
    mwp->height -= 1.0f;
    if (mwp->height > 0.0f) {
        ptwp->pos.x += mwp->spd.x;
        twp->pos.y += mwp->spd.y;
        ptwp->pos.z += mwp->spd.z;
    } else {
        tp->exec = func_8C063B82;
        twp->mode = 4;
        mwp->weight = ROCKET_LAST_FRAME(twp);
        g = &D_8C154F60[(Uint8)ptwp->counter.b[1]];
        v = &B_8C754A54;
        v->x = g->x;
        v->y = g->y;
        v->z = g->z;
        PConvertVector_P2G(ptwp, v);
        y = ptwp->pos.y + v->y;
        twp->pos.y += y - mwp->acc.y;
        mwp->acc.y = y;
        SetPositionP(ptwp->counter.b[0], mwp->acc.x - v->x, mwp->acc.y - v->y, mwp->acc.z - v->z);
        func_8C067126(ptwp);
        return 1;
    }
    return 0;
}
#else
ASM_STUB(Sint32 func_8C064108(task *tp))
#endif

/* flying part, mode 4: the take-off animation, then the ride */
/* NON_MATCHING: register allocation: the player's twp kept on the stack (the original R11), the timer compare's registers */
#ifdef NON_MATCHING
Sint32 func_8C06426A(task *tp)
{
    taskwk *twp;
    motionwk *mwp;
    ROCKET_FLYWK *awp;
    taskwk *ptwp;
    taskwk *ltwp;
    NJS_POINT3 *v;

    twp = tp->twp;
    mwp = tp->mwp;
    awp = (ROCKET_FLYWK *)tp->awp;
    ptwp = twp->value.tp->twp;
    twp->timer.f += 0.19999999f;
    if (mwp->weight > twp->timer.f) {
        func_8C0644EA(twp, (NJS_ACTION *)twp->counter.ptr, twp->timer.f, &B_8C754A54);
        v = &B_8C754A54;
        twp->pos.x = mwp->acc.x - v->x;
        twp->pos.y = mwp->acc.y - v->y;
        twp->pos.z = mwp->acc.z - v->z;
    } else {
        ltwp = tp->ptp->twp;
        twp->mode = 5;
        tp->exec = func_8C063B92;
        SetInputP(ptwp->counter.b[0], (twp->btimer & 16) ? 22 : 21);
        if (ltwp == (taskwk *)mwp->work.ptr) {
            ltwp->btimer |= 4;
        }
        twp->btimer |= 32;
        twp->timer.f = mwp->weight;
        twp->wtimer = 0;
        mwp->acc.x = 0.0f;
        awp->lit = 1;
        func_8C0940DA(0x2C2, 0, 0, 0);
        return 1;
    }
    return 0;
}
#else
ASM_STUB(Sint32 func_8C06426A(task *tp))
#endif

/* fly: speed up to 12, move along the flying part's axis; carry the player */
/* NON_MATCHING: register allocation (mwp/v in R12/R13 swapped) and one instruction more */
#ifdef NON_MATCHING
void func_8C0643A0(task *tp)
{
    motionwk *mwp;
    taskwk *twp;
    taskwk *ptwp;
    NJS_POINT3 *v;
    NJS_POINT3 *w;
    NJS_POINT3 *h;

    twp = tp->twp;
    mwp = tp->mwp;
    if (12.0f > mwp->acc.x) {
        mwp->acc.x += 0.9f;
    }
    njPushMatrix(D_8C67C640);
    v = &B_8C754A54;
    v->x = mwp->acc.x;
    v->y = 0.0f;
    v->z = 0.0f;
    twp->ang.y ? njRotateY(NULL, twp->ang.y) : (void)0;
    twp->ang.z ? njRotateZ(NULL, twp->ang.z) : (void)0;
    njCalcVector(NULL, &B_8C754A54, &B_8C754A60);
    w = &B_8C754A60;
    twp->pos.x += w->x;
    twp->pos.y += w->y;
    twp->pos.z += w->z;
    if (twp->mode == 5) {
        ptwp = twp->value.tp->twp;
        if (ptwp->smode != 24) {
            func_8C0644EA(twp, (NJS_ACTION *)twp->counter.ptr, twp->timer.f, &B_8C754A54);
            v->x += twp->pos.x;
            v->y += twp->pos.y;
            v->z += twp->pos.z;
            if (!(twp->btimer & 16)) {
                h = &D_8C154FC0[(Uint8)ptwp->counter.b[1]];
            } else {
                h = &D_8C155020[(Uint8)ptwp->counter.b[1]];
            }
            w->x = h->x;
            w->y = h->y;
            w->z = h->z;
            PConvertVector_P2G(ptwp, &B_8C754A60);
            ptwp->pos.x = v->x - w->x;
            ptwp->pos.y = v->y - w->y;
            ptwp->pos.z = v->z - w->z;
        }
    }
    njPopMatrix(1);
}
#else
ASM_STUB(void func_8C0643A0(task *tp))
#endif

/* the point of node 3 of the action at frame, turned like twp, into out */
/* NON_MATCHING: parameter spill slots of action and out swapped (12/16) */
#ifdef NON_MATCHING
void func_8C0644EA(taskwk *twp, NJS_ACTION *action, Float frame, NJS_POINT3 *out)
{
    NJS_POINT3 *v;
    NJS_MATRIX_PTR m;

    v = &B_8C754A54;
    m = B_8C754A9C;
    v->x = 0.0f;
    v->y = 0.0f;
    v->z = 0.0f;
    njPushMatrix(D_8C67C640);
    twp->ang.y ? njRotateY(NULL, twp->ang.y) : (void)0;
    twp->ang.z ? njRotateZ(NULL, twp->ang.z) : (void)0;
    func_8C0583A0(NULL, action, frame, 3, m);
    njCalcPoint(m, &B_8C754A54, out);
    njPopMatrix(1);
}
#else
ASM_STUB(void func_8C0644EA(taskwk *twp, NJS_ACTION *action, Float frame, NJS_POINT3 *out))
#endif

/* flying part display */
void func_8C0645A0(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (!func_8C038D00(twp->pos.x, twp->pos.y, twp->pos.z, 30.0f)) {
        return;
    }
    func_8C099500();
    njPushMatrix(NULL);
    njTranslate(NULL, twp->pos.x, twp->pos.y, twp->pos.z);
    twp->ang.y ? njRotateY(NULL, twp->ang.y) : (void)0;
    twp->ang.z ? njRotateZ(NULL, twp->ang.z) : (void)0;
    func_8C040942((NJS_ACTION *)twp->counter.ptr, twp->timer.f);
    njPopMatrix(1);
    func_8C0646C0(tp);
}

/* flying part dest */
void func_8C064624(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    tp->ptp = NULL;
    B_8C78C564[twp->smode] = NULL;
}

/* one smoke puff */
void func_8C064636(NJS_POINT3 *pos, NJS_POINT3 *spd, Float scl)
{
    ROCKET_EFFECT *ep;

    ep = func_8C09DDFC(D_8C1BA628, func_8C0464EE);
    if (ep != NULL) {
        ep->pos = *pos;
        ep->spd = *spd;
        ep->scl = scl * 0.149999995f;
        ep->frame = (Float)rand() * 0.00018310547f;
        ep->ang = SA1_FTOI((Float)rand() * 1.9999999f);
        ep->argb.a = 1.0f;
        ep->argb.r = 1.0f;
        ep->argb.g = 1.0f;
        ep->argb.b = 1.0f;
        ep->param = &D_8C1BA62C;
    }
}

/* the flame: four sprites behind the flying part */
/* NON_MATCHING: register allocation only (awp/twp in R13/R14 swapped, R11/R12) */
#ifdef NON_MATCHING
void func_8C0646C0(task *tp)
{
    ROCKET_FLYWK *awp;
    taskwk *twp;
    Float cell;
    Float zero;
    Sint32 n;

    awp = (ROCKET_FLYWK *)tp->awp;
    twp = tp->twp;
    zero = 0.0f;
    if (!func_8C04FE40()) {
        cell = awp->cell + 1.0f;
        if (!(3.0f > cell)) {
            cell = zero;
        }
        awp->cell = cell;
    } else {
        cell = awp->cell;
    }
    if (awp->lit && !B_8C754EC8) {
        njColorBlendingMode(0, 8);
        njColorBlendingMode(1, 10);
        njPushMatrix(NULL);
        njTranslateV(NULL, &twp->pos);
        twp->ang.y ? njRotateY(NULL, twp->ang.y) : (void)0;
        twp->ang.z ? njRotateZ(NULL, twp->ang.z) : (void)0;
        njTranslate(NULL, -8.0f, 2.3999999f, -2.3999999f);
        n = SA1_FTOI(cell);
        njDrawSprite3D(&D_8C1BA540, n, 48);
        njTranslate(NULL, zero, zero, 4.7999998f);
        njDrawSprite3D(&D_8C1BA540, n, 48);
        njTranslate(NULL, zero, -4.7999998f, zero);
        njDrawSprite3D(&D_8C1BA540, n, 48);
        njTranslate(NULL, zero, zero, -4.7999998f);
        njDrawSprite3D(&D_8C1BA540, n, 48);
        njPopMatrix(1);
        njColorBlendingMode(0, 8);
        njColorBlendingMode(1, 6);
    }
}
#else
ASM_STUB(void func_8C0646C0(task *tp))
#endif

/* the smoke: one puff behind the flying part each frame */
void func_8C064830(task *tp)
{
    motionwk *mwp;
    taskwk *twp;
    ROCKET_FLYWK *awp;
    NJS_POINT3 *p;
    NJS_POINT3 *v;
    Float zero;

    twp = tp->twp;
    mwp = tp->mwp;
    awp = (ROCKET_FLYWK *)tp->awp;
    if (awp->lit && !B_8C754EC8) {
        njPushMatrix(D_8C67C640);
        twp->ang.y ? njRotateY(NULL, twp->ang.y) : (void)0;
        twp->ang.z ? njRotateZ(NULL, twp->ang.z) : (void)0;
        p = &B_8C754A84;
        zero = 0.0f;
        p->x = -mwp->acc.x + -3.0f;
        p->y = zero;
        p->z = zero;
        njCalcPoint(NULL, &B_8C754A84, &B_8C754A90);
        func_8C066352(&twp->pos, &B_8C754A90, &B_8C754A84);
        v = &B_8C754A54;
        v->x = mwp->acc.x;
        v->y = zero;
        v->z = zero;
        njCalcVector(NULL, &B_8C754A54, &B_8C754A60);
        njPopMatrix(1);
        func_8C064636(&B_8C754A84, &B_8C754A60, 0.79999997f);
    }
}
