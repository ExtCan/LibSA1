#include "common.h"
#include "sa1/sa1.h"

/*
 * 1ST_READ 8C02D980-8C02DFEC (chunk asm/1st_read/text/8C02D980.src,
 * functions 1-6 of 10): the invisible collision volumes.
 *
 *  func_8C02D980       debug draw of a volume (only while D_8C19B468, the
 *                      debug flag, is set): a wire sphere, cylinder or cube
 *                      the size of the volume, the WALL's arrow and its edit
 *                      text, or (type 7) a circle of lines
 *  func_8C02DD8E       volume size: the first shape's a, b, c = scl + 10,
 *                      then the range again (8C02F400)
 *  objexec_C_SPHERE    CCL list 4 sphere   (D_8C19604C)
 *  objexec_C_CYLINDER  CCL list 4 cylinder (D_8C196080)
 *  objexec_C_CUBE      CCL list 4 box      (D_8C1960B4)
 *  objexec_WALL        CCL list 8 wall     (D_8C1960E8)
 *
 * The execs: mode 0 makes the collision (CCL_Init(tp, info, id, 1, 1)) and
 * sizes it, mode 1 enters it every frame (CCL_Entry), any other mode goes
 * back to 0. Nothing is drawn: the volumes are invisible.
 */

extern NJS_MODEL Debug_Cube_1;          /* 8C199B6C debug cube */
extern NJS_MODEL Debug_Cylinder;        /* 8C199918 debug cylinder */
extern const char D_8C112528[];         /* "< WALL >" */
extern const char D_8C112534[];         /* "<      >" */
extern const char D_8C112540[];         /* "->             " */
extern const char D_8C112550[];         /* "-> ROT Y       " */
extern const char D_8C112560[];         /* "-> YOKO        " */
extern const char D_8C112570[];         /* "-> TATE        " */
extern CCL_INFO D_8C19604C[];           /* sphere, one shape */
extern CCL_INFO D_8C196080[];           /* cylinder, one shape */
extern CCL_INFO D_8C1960B4[];           /* box, one shape */
extern CCL_INFO D_8C1960E8[];           /* wall, one shape */
void func_8C043AEE(NJS_POINT3 *v1, NJS_POINT3 *v2);    /* debug line (code_8C043A20.c) */

/*
 * NON_MATCHING (debug only: reached only while the debug flag D_8C19B468 is
 * set): complete; the same blocks and calls (465 against 460 words), the
 * register and spill allocation differs (the original keeps sx in FR13 and
 * Debug_Cube_1 in R9). Verified by the harness's differential test (diff
 * --warm, the Ninja draws compared by the TA data they write; LANDING.md).
 * The debug models are drawn with njDrawObject, so they are taken as
 * NJS_OBJECT here (collision.h declares Debug_Sphere as an NJS_MODEL).
 */
#ifdef NON_MATCHING
void func_8C02D980(task *tp, Uint16 type)
{
    NJS_POINT3 p;
    NJS_POINT3 v1;
    NJS_POINT3 v2;
    taskwk *twp;
    Float sx;
    Float sy;
    Float sz;
    Angle a;
    Angle b;

    twp = tp->twp;
    sx = twp->scl.x + 10.0f;
    sy = twp->scl.y + 10.0f;
    sz = twp->scl.z + 10.0f;
    func_8C043A20(0.0f, 0.0f, 0.0f, 0.0f);
    njPushMatrix(NULL);
    njTranslateV(NULL, &twp->pos);
    twp->ang.y ? njRotateY(NULL, twp->ang.y) : (void)0;
    switch (type) {
    case 0:
        njScale(NULL, sx * 0.099999996f, sx * 0.099999996f, sx * 0.099999996f);
        njDrawObject((NJS_OBJECT *)&Debug_Sphere);
        break;
    case 1:
        njScale(NULL, sx * 0.099999996f, sy * 0.099999996f, sx * 0.099999996f);
        njDrawObject((NJS_OBJECT *)&Debug_Cylinder);
        break;
    case 4:
        njScale(NULL, sx * 0.19999999f, sy * 0.19999999f, sz * 0.19999999f);
        njDrawObject((NJS_OBJECT *)&Debug_Cube_1);
        break;
    case 8:
        njPushMatrix(NULL);
        njTranslate(NULL, 0.0f, 0.0f, 10.0f);
        njScale(NULL, 0.099999996f, 0.099999996f, 2.0f);
        njDrawObject((NJS_OBJECT *)&Debug_Cube_1);
        njPopMatrix(1);
        njPushMatrix(NULL);
        njTranslate(NULL, 0.0f, 0.0f, 20.0f);
        njRotateX(NULL, 0x2000);
        njTranslate(NULL, 0.0f, 0.0f, -3.0f);
        njScale(NULL, 0.099999996f, 0.099999996f, 0.7f);
        njDrawObject((NJS_OBJECT *)&Debug_Cube_1);
        njPopMatrix(1);
        njPushMatrix(NULL);
        njTranslate(NULL, 0.0f, 0.0f, 20.0f);
        njRotateX(NULL, -0x2000);
        njTranslate(NULL, 0.0f, 0.0f, -3.0f);
        njScale(NULL, 0.099999996f, 0.099999996f, 0.7f);
        njDrawObject((NJS_OBJECT *)&Debug_Cube_1);
        njPopMatrix(1);
        njScale(NULL, sx * 0.19999999f, sy * 0.19999999f, 0.099999996f);
        njDrawObject((NJS_OBJECT *)&Debug_Cube_1);
        if (func_8C042DC4(tp)) {
            njPrintC(0x00080008, twp->btimer > 25 ? D_8C112528 : D_8C112534);
            if (twp->btimer++ > 50) {
                twp->btimer = 0;
            }
            njPrintC(0x00110010, D_8C112540);
            njPrintC(0x00110011, D_8C112550);
            njPrintC(0x00110012, D_8C112540);
            njPrintC(0x00110013, D_8C112560);
            njPrintC(0x00110014, D_8C112570);
            njPrintC(0x00110015, D_8C112540);
        }
        break;
    case 7:
        p.x = sx;
        p.y = 0.0f;
        p.z = 0.0f;
        for (a = 0, b = 0x800; a < 0x10000; a += 0x800, b += 0x800) {
            njPushMatrix(D_8C67C640);
            if (a) {
                njRotateY(NULL, a);
            }
            njCalcPoint(NULL, &p, &v1);
            njPopMatrix(1);
            njPushMatrix(D_8C67C640);
            if (b) {
                njRotateY(NULL, b);
            }
            njCalcPoint(NULL, &p, &v2);
            njPopMatrix(1);
            func_8C043AEE(&v1, &v2);
        }
        break;
    }
    njPopMatrix(1);
}
#else
ASM_STUB(void func_8C02D980(task *tp, Uint16 type))
#endif

void func_8C02DD8E(taskwk *twp)
{
    CCL_INFO *info;

    info = CWP(twp)->info;
    info->a = twp->scl.x + 10.0f;
    info->b = twp->scl.y + 10.0f;
    info->c = twp->scl.z + 10.0f;
    func_8C02F400(CWP(twp));
}

void objexec_C_SPHERE(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (D_8C19B468) {
        func_8C02D980(tp, 0);
    } else {
        if (func_8C0919CC(tp)) {
        }
        switch (twp->mode) {
        case 0:
            CCL_Init(tp, D_8C19604C, 4, 1, 1);
            func_8C02DD8E(twp);
            twp->mode = 1;
            break;
        case 1:
            CCL_Entry(twp);
            break;
        default:
            twp->mode = 0;
            break;
        }
    }
}

void objexec_C_CYLINDER(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (D_8C19B468) {
        func_8C02D980(tp, 1);
    } else {
        if (func_8C0919CC(tp)) {
        }
        switch (twp->mode) {
        case 0:
            CCL_Init(tp, D_8C196080, 4, 1, 1);
            func_8C02DD8E(twp);
            twp->mode = 1;
            break;
        case 1:
            CCL_Entry(twp);
            break;
        default:
            twp->mode = 0;
            break;
        }
    }
}

void objexec_C_CUBE(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (D_8C19B468) {
        func_8C02D980(tp, 4);
    } else {
        if (func_8C0919CC(tp)) {
        }
        switch (twp->mode) {
        case 0:
            CCL_Init(tp, D_8C1960B4, 4, 1, 1);
            func_8C02DD8E(twp);
            twp->mode = 1;
            break;
        case 1:
            CCL_Entry(twp);
            break;
        default:
            twp->mode = 0;
            break;
        }
    }
}

void objexec_WALL(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    if (D_8C19B468) {
        func_8C02D980(tp, 8);
    } else {
        if (func_8C0919CC(tp)) {
        }
        switch (twp->mode) {
        case 0:
            CCL_Init(tp, D_8C1960E8, 8, 1, 1);
            func_8C02DD8E(twp);
            twp->mode = 1;
            break;
        case 1:
            CCL_Entry(twp);
            break;
        default:
            twp->mode = 0;
            break;
        }
    }
}
