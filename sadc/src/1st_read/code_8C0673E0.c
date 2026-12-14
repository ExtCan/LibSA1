/*
 * 1ST_READ 8C0673E0: small helpers from chunk 8C0670B4-8C067480.
 *
 * func_8C0670B4(twp, obj): the rockets' version of 8C066FEA: unless bit 2
 * of btimer is set, twp->flag 0x100 follows whether a player is within the
 * model's radius + 20 of the task (the moving land object is not moved).
 *
 * func_8C0670FE(twp) / func_8C067126(twp): clear / set bit 0x10 of the
 * attribute of every collision shape of the task (0x10: the shape is off).
 *
 * func_8C0673E0(): 1 when the current level (high byte of GetStageNumber())
 * is below 15 (the action stages), else 0. Called by TailsModeMachine.
 *
 * func_8C067414(v): normalises v in place and returns its length before
 * normalisation; a vector shorter than 1e-6 is replaced by (0, 1, 0) first.
 *
 * Functions 1-3 staged by p-dc-B2 (1.0.0 chunk B part 2, the rockets);
 * functions 4-9 and 12 of the chunk stay assembly.
 */
#include "common.h"
#include "ninja.h"
#include "task.h"
#include "sa1/sa1.h"

extern void func_8C066320(const NJS_VECTOR *src, NJS_VECTOR *dst);   /* vector copy (chunk 8C066320) */
extern Sint32 func_8C07CD16(NJS_POINT3 *pos, Float r);                /* first player within r of pos, 1-based; 0 = none (code_8C07CBEC.c) */

void func_8C0670B4(taskwk *twp, NJS_OBJECT *obj)
{
    if (!(twp->btimer & 2)) {
        if (func_8C07CD16(&twp->pos, obj->model->r + 20.0f)) {
            twp->flag |= 0x100;
        } else {
            twp->flag &= ~0x100;
        }
    }
}

void func_8C0670FE(taskwk *twp)
{
    CCL_INFO *info;
    Sint32 i;
    Uint16 n;

    n = ((colliwk *)twp->cwp)->nbInfo;
    info = ((colliwk *)twp->cwp)->info;
    for (i = 0; i < n; i++) {
        info->attr &= ~0x10;
        info++;
    }
}

void func_8C067126(taskwk *twp)
{
    CCL_INFO *info;
    Sint32 i;
    Uint16 n;

    n = ((colliwk *)twp->cwp)->nbInfo;
    info = ((colliwk *)twp->cwp)->info;
    for (i = 0; i < n; i++) {
        info->attr |= 0x10;
        info++;
    }
}

Sint32 func_8C0673E0(void)
{
    Uint16 level;

    level = (Uint8)((Sint32)GetStageNumber() >> 8);
    if (level >= 0 && level < 15) {
        return 1;
    }
    return 0;
}

Float func_8C067414(NJS_VECTOR *v)
{
    NJS_VECTOR tmp;
    Float len;

    func_8C066320(v, &tmp);
    len = njScalor(&tmp);
    if (len < 0.000001f) {
        v->x = 0.0f;
        v->y = 1.0f;
        v->z = 0.0f;
    }
    njUnitVector(v);
    return len;
}
