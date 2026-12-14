#include "common.h"
#include "ninja.h"
#include "task.h"
#include "sa1/sa1.h"

/*
 * 1ST_READ chunk 8C066320-8C0670B4: small vector, task and collision helpers.
 * func_8C066660 (code_8C066660.c) and func_8C066732 (code_8C066732.c) are
 * separate files of the same chunk; the rest of the chunk stays assembly.
 * Staged by p-dc-B2 (1.0.0 chunk B part 2, the rockets): 8C066352,
 * 8C0663CA, 8C066798, 8C066F72, 8C066FEA added after func_8C066320.
 */

extern Float atan2f(Float y, Float x);
extern NJS_OBJECT *func_8C052A1E(void);                                 /* take a free entry of the moving land object pool (code_8C052A00.c) */
extern void func_8C0528AE(Uint32 attr, task *tp, NJS_OBJECT *obj);      /* register a moving land collision object (code_8C052518.c) */
extern Sint32 func_8C07CD16(NJS_POINT3 *pos, Float r);                  /* first player within r of pos, 1-based; 0 = none (code_8C07CBEC.c) */

/* 8C066320: copy a 3-float vector (src -> dst). */
void func_8C066320(NJS_POINT3 *src, NJS_POINT3 *dst) {
    Float *s;
    Float *d;

    s = &src->x;
    d = &dst->x;
    *d++ = *s++;
    *d++ = *s++;
    *d = *s;
}

/* 8C066352: out = a + b. */
void func_8C066352(NJS_POINT3 *a, NJS_POINT3 *b, NJS_POINT3 *out)
{
    Float *p;
    Float *q;
    Float *r;

    p = &a->x;
    q = &b->x;
    r = &out->x;
    *r++ = *p++ + *q++;
    *r++ = *p++ + *q++;
    *r = *p + *q;
}

/* 8C0663CA: the task's display. The rockets call it from their execs. */
void func_8C0663CA(task *tp)
{
    TaskFuncPtr disp;

    disp = tp->disp;
    disp(tp);
}

/*
 * 8C066798: the angles that turn (0, 1, 0)-relative work into v's direction:
 * *angy = -atan2f(v->z, v->x) and *angx = atan2f(v->y, |v.xz|), radians to
 * Angle (10430.381f = 0x4622F986). Sibling of func_8C066732.
 */
void func_8C066798(NJS_POINT3 *v, Angle *angy, Angle *angx)
{
    *angy = -(Angle)SA1_FTOI(atan2f(v->z, v->x) * 10430.381f);
    *angx = (Angle)SA1_FTOI(atan2f(v->y, njSqrt(SA1_FMAC(v->z, v->z, v->x * v->x))) * 10430.381f);
}

/*
 * 8C066F72: make the moving land object of a task: an NJS_OBJECT from the
 * pool 8C052A1E with the task's position and angles, scale 1, the model
 * mdl, registered with attribute 0. When the pool is full the task's
 * twp->btimer gets bit 2 and the result is NULL.
 */
NJS_OBJECT *func_8C066F72(task *tp, NJS_MODEL *mdl)
{
    taskwk *twp;
    NJS_OBJECT *obj;

    twp = tp->twp;
    if ((obj = func_8C052A1E()) != NULL) {
        obj->evalflags = 16;
        obj->scl[0] = 1.0f;
        obj->scl[1] = 1.0f;
        obj->scl[2] = 1.0f;
        obj->pos[0] = twp->pos.x;
        obj->pos[1] = twp->pos.y;
        obj->pos[2] = twp->pos.z;
        obj->ang[0] = twp->ang.x;
        obj->ang[1] = twp->ang.y;
        obj->ang[2] = twp->ang.z;
        obj->model = mdl;
        obj->child = NULL;
        obj->sibling = NULL;
        func_8C0528AE(0, tp, obj);
        return obj;
    }
    twp->btimer |= 2;
    return NULL;
}

/*
 * 8C066FEA: keep a task's moving land object on the task. Unless bit 2 of
 * btimer is set: when a player is within the model's radius + 20 of the
 * task, twp->flag gets 0x100 and the object takes the task's position and
 * angles; else 0x100 is cleared.
 */
void func_8C066FEA(taskwk *twp, NJS_OBJECT *obj)
{
    if (!(twp->btimer & 2)) {
        if (func_8C07CD16(&twp->pos, obj->model->r + 20.0f)) {
            twp->flag |= 0x100;
            obj->pos[0] = twp->pos.x;
            obj->pos[1] = twp->pos.y;
            obj->pos[2] = twp->pos.z;
            obj->ang[0] = twp->ang.x;
            obj->ang[1] = twp->ang.y;
            obj->ang[2] = twp->ang.z;
        } else {
            twp->flag &= ~0x100;
        }
    }
}
