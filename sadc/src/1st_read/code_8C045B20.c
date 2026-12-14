/*
 * 1ST_READ 8C045B20-8C045C68 (chunk asm/1st_read/text/8C045B20.src,
 * functions 1-2 of 6): the sparkle particles of the checkpoint, the switch's
 * ring lines and 8C05B8C0 (the remaining four functions of the chunk,
 * 8C045C68..8C045DCE, stay assembly: no B1 object reaches them).
 *
 *  func_8C045B20  exec of a sparkle in the effect list D_8C19BC70: the cell
 *                 from the frame counter; past the descriptor's last cell the
 *                 particle is released (func_8C09DE34); otherwise the frame
 *                 advances 0.01, the velocity grows 1.02 in x and z and falls
 *                 0.98 in y, the position moves, the angle turns by the
 *                 particle's own spin and the scale shrinks 0.98333
 *  func_8C045BB6  spawn one sparkle (pos, velocity, scale, spin range n):
 *                 frame 0, a random angle, white opaque, spin
 *                 n * rand() / 32768 - n / 2
 */
#include "common.h"
#include "sa1/sa1.h"

/* Sprite descriptor of an effect list (same layout as code_8C046480.c) */
typedef struct {
    NJS_TEXLIST *texlist;       /* DC 0x00 */
    void *cells;                /* DC 0x04 animation cell table */
    Sint32 ncell;               /* DC 0x08 number of cells (the execs read
                                 * its low half) */
    Sint32 w0C;                 /* DC 0x0C */
    Sint32 w10;                 /* DC 0x10 */
} SA1_EFFECT_DESC;              /* DC 0x14 */

/* Particle node of the effect lists (same layout as code_8C046480.c; the
 * sparkle keeps its spin, an Angle step, in the parameter slot 0x44) */
struct sa1_effect_list;
typedef struct sa1_effect {
    struct sa1_effect *next;    /* DC 0x00 */
    void (*exec)(struct sa1_effect *ep, struct sa1_effect_list *list); /* DC 0x04 */
    Sint16 w08;                 /* DC 0x08 */
    Sint16 cell;                /* DC 0x0A animation cell */
    Angle ang;                  /* DC 0x0C */
    Float frame;                /* DC 0x10 */
    Float scl;                  /* DC 0x14 */
    NJS_POINT3 pos;             /* DC 0x18 */
    NJS_POINT3 spd;             /* DC 0x24 */
    NJS_ARGB argb;              /* DC 0x30 */
    Float f40;                  /* DC 0x40 B_8C7A0D4C at allocation */
    union {
        void *param;            /* the other particles' parameter block */
        Angle spin;             /* the sparkle's angle step */
    } u;                        /* DC 0x44 */
} SA1_EFFECT;                   /* DC 0x48 */

/* Effect list (CAlloc(1, 0x1C + extra) by func_8C09DE3A) */
typedef struct sa1_effect_list {
    struct sa1_effect_list *next; /* DC 0x00 list of lists B_8C7A0D20 */
    SA1_EFFECT *head;           /* DC 0x04 */
    Sint32 w08;                 /* DC 0x08 */
    Sint32 count;               /* DC 0x0C */
    SA1_EFFECT_DESC *desc;      /* DC 0x10 */
} SA1_EFFECT_LIST;

#if SA1_PTR32
SA1_ASSERT_SIZE(SA1_EFFECT, 0x48);
SA1_ASSERT_OFFSET(SA1_EFFECT, cell, 0x0A);
SA1_ASSERT_OFFSET(SA1_EFFECT, frame, 0x10);
SA1_ASSERT_OFFSET(SA1_EFFECT, spd, 0x24);
SA1_ASSERT_OFFSET(SA1_EFFECT, argb, 0x30);
SA1_ASSERT_OFFSET(SA1_EFFECT, u, 0x44);
SA1_ASSERT_OFFSET(SA1_EFFECT_LIST, desc, 0x10);
SA1_ASSERT_OFFSET(SA1_EFFECT_DESC, ncell, 0x08);
#endif

typedef void (*SA1_EFFECT_EXEC)(SA1_EFFECT *ep, SA1_EFFECT_LIST *list);

extern SA1_EFFECT_LIST *D_8C19BC70;     /* sparkle effect list */

SA1_EFFECT *func_8C09DDFC(SA1_EFFECT_LIST *list, SA1_EFFECT_EXEC exec);
void func_8C09DE34(SA1_EFFECT *ep);

void func_8C045B20(SA1_EFFECT *ep, SA1_EFFECT_LIST *list)
{
    ep->cell = (Sint16)SA1_FTOI(ep->frame);
    if (ep->cell >= (Sint16)list->desc->ncell) {
        ep->cell = (Sint16)(list->desc->ncell - 1);
        func_8C09DE34(ep);
        return;
    }
    ep->frame += 0.0099999998f;
    ep->spd.x *= 1.02f;
    ep->spd.y *= 0.97999996f;
    ep->spd.z *= 1.02f;
    ep->pos.x += ep->spd.x;
    ep->pos.y += ep->spd.y;
    ep->pos.z += ep->spd.z;
    ep->ang += ep->u.spin;
    ep->scl *= 0.9833333f;
}

void func_8C045BB6(NJS_POINT3 *pos, NJS_POINT3 *spd, Float scl, Sint32 n)
{
    SA1_EFFECT *ep;

    ep = func_8C09DDFC(D_8C19BC70, func_8C045B20);
    if (ep != NULL) {
        ep->pos = *pos;
        ep->spd = *spd;
        ep->scl = scl * 1.0f;
        ep->frame = 0.0f;
        ep->ang = SA1_FTOI((Float)rand() * 1.9999999f);
        ep->argb.a = 1.0f;
        ep->argb.r = 1.0f;
        ep->argb.g = 1.0f;
        ep->argb.b = 1.0f;
        ep->u.spin = SA1_FTOI((Float)n * (Float)rand() * 3.0517579e-05f - (Float)(n / 2));
    }
}
