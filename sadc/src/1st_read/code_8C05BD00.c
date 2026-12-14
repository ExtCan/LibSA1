#include "common.h"
#include "sa1/sa1.h"

/*
 * 1ST_READ 8C05BD00-8C05C2B6 (chunk asm/1st_read/text/8C05BD00.src,
 * functions 1-4 of 4): O IRONB, the swinging iron balls on a post.
 *
 *  objexec_O_IRONB  the first exec: the post's model Iron_Ball_Joint in
 *                   timer.ptr; outside the edit mode a pooled NJS_OBJECT
 *                   (8C052A1E, no NULL test: plan RS.2) with the post's
 *                   place, angles and model, registered as moving land
 *                   (8C0528AE, 0x40000001), in counter.ptr; the parameters
 *                   (8C05BDC8); one ball child (8C05C36A), a second one
 *                   turned by 0x8000 unless smode bit 0 ("one ball"); then
 *                   dest 8C05C340, exec 8C05BF42, disp 8C05BEE0.
 *  func_8C05BDC8    the parameters: timer.f = the base height pos.y;
 *                   scl.y (the up and down range) to -5..50; ang.y (the
 *                   swing speed) to 0..0x1000 or 0xF000..0xFFFF; smode
 *                   from the digits of scl.z: 4 (hundreds: no chain),
 *                   2 or 0x10 (tens 1-8 or 9: the shadow, the weight),
 *                   1 (units: one ball).
 *  func_8C05BEE0    the display: the post.
 *  func_8C05BF42    the exec: the post moves up and down (pos.y = base +
 *                   scl.y * (1 + sin(wtimer)) / 2, wtimer + 256 + 512 per
 *                   thousand of scl.z), the moving land follows; flag 0x100
 *                   while a player is within the model's radius + 20. Edit
 *                   mode: ten lines, the parameters again, the second ball
 *                   made or removed, two debug cylinders. Then the children.
 */

extern NJS_OBJECT Iron_Ball_Joint;      /* the post */
extern NJS_MODEL Debug_Cylinder;        /* debug shape (8C199918) */
extern const char D_8C154B44[];         /* "-> ROTATION Y SPEED" */
extern const char D_8C154B58[];         /* "-> ARM LENGTH" */
extern const char D_8C154B68[];         /* "-> Y TRANS RANGE" */
extern const char D_8C154B7C[];         /* "-> 1000 Y TRANS SPEED" */
extern const char D_8C154B94[];         /* "100 CHANE" */
extern const char D_8C154BA0[];         /* "10 SHADOW" */
extern const char D_8C154BAC[];         /* "1 IRONBALL" */
extern const char D_8C154BB8[];         /* "OFF" */
extern const char D_8C154BBC[];         /* "ON" */
extern const char D_8C154BC0[];         /* "HEAVY" */
extern const char D_8C154BC8[];         /* "LITE" */
extern const char D_8C154BD0[];         /* "ONE" */
extern const char D_8C154BD4[];         /* "TWO" */

NJS_OBJECT *func_8C052A1E(void);                        /* allocate a pooled NJS_OBJECT (code_8C052A00.c) */
void func_8C0528AE(Uint32 attr, task *tp, NJS_OBJECT *obj); /* register moving land (code_8C052518.c) */
Sint32 func_8C07CD16(NJS_POINT3 *pos, Float r);         /* a player within r (code_8C07CBEC.c) */
void func_8C05695C(Uint32 a, Uint32 b);                 /* clear draw flag bits (sa1/protos.h) */
Sint32 func_8C099500(void);                             /* njSetTexture of the object texlist (sa1/protos.h) */
void func_8C05C340(task *tp);                           /* dest (code_8C05C340.c) */
void func_8C05C36A(task *tp);                           /* the ball child's exec (code_8C05C340.c) */

void func_8C05BDC8(taskwk *twp);
void func_8C05BEE0(task *tp);

/*
 * The post's height: base + range / 2 + range / 2 * sin(wtimer). The game
 * computes base + range * 0.5 and keeps it across the sine call, then one
 * FMAC; on PC the two multiply-adds are fused as the SH-4's FMACs are.
 */
#if defined(TARGET_PC)
#define IB_Y(twp) SA1_FMAC((twp)->scl.y * njSin((twp)->wtimer), 0.5f, SA1_FMAC((twp)->scl.y, 0.5f, (twp)->timer.f))
#else
#define IB_Y(twp) ((twp)->timer.f + (twp)->scl.y * 0.5f + (twp)->scl.y * njSin((twp)->wtimer) * 0.5f)
#endif
void func_8C05BF42(task *tp);

void objexec_O_IRONB(task *tp)
{
    taskwk *twp;
    NJS_OBJECT *obj;

    twp = tp->twp;
    twp->timer.ptr = &Iron_Ball_Joint;
    if (!func_8C042DC4(tp)) {
        twp->counter.ptr = obj = func_8C052A1E();
        obj->evalflags = 16;
        obj->scl[0] = 1.0f;
        obj->scl[1] = 1.0f;
        obj->scl[2] = 1.0f;
        obj->ang[0] = twp->ang.x;
        obj->ang[1] = twp->ang.y;
        obj->ang[2] = twp->ang.z;
        obj->pos[0] = twp->pos.x;
        obj->pos[1] = twp->pos.y;
        obj->pos[2] = twp->pos.z;
        obj->model = ((NJS_OBJECT *)twp->timer.ptr)->model;
        obj->child = ((NJS_OBJECT *)twp->timer.ptr)->child;
        obj->sibling = ((NJS_OBJECT *)twp->timer.ptr)->sibling;
        func_8C0528AE(0x40000001, tp, obj);
    } else {
        twp->counter.ptr = twp->timer.ptr;
    }
    func_8C05BDC8(twp);
    CreateChildTask(2, func_8C05C36A, tp);
    if (!(twp->smode & 1)) {
        CreateChildTask(2, func_8C05C36A, tp);
        if (tp->ctp != NULL && tp->ctp->next != NULL) {
            tp->ctp->twp->ang.y = tp->ctp->next->twp->ang.y + 0x8000;
        }
    }
    tp->dest = func_8C05C340;
    tp->exec = func_8C05BF42;
    tp->disp = func_8C05BEE0;
}

void func_8C05BDC8(taskwk *twp)
{
    Sint32 v;

    twp->smode = 0;
    twp->timer.f = twp->pos.y;
    if (twp->scl.x > 50.0f) {
        twp->scl.x = 50.0f;
    }
    if (twp->scl.x < -5.0f) {
        twp->scl.x = -5.0f;
    }
    twp->ang.y &= 0xFFFF;
    if (twp->ang.y <= 0x7FFF && twp->ang.y > 0x1000) {
        twp->ang.y = 0x1000;
    }
    if (twp->ang.y >= 0x8000 && twp->ang.y < 0xF000) {
        twp->ang.y = 0xF000;
    }
    v = SA1_FTOI(twp->scl.z);
    v = SA1_FTOI(_builtin_fabsf((Float)(v % 1000)));
    if (v >= 100) {
        twp->smode |= 4;
    }
    v = v % 100;
    if (v >= 10) {
        if (v >= 90) {
            twp->smode |= 0x10;
        } else {
            twp->smode |= 2;
        }
    }
    v = v % 10;
    if (v >= 1) {
        twp->smode |= 1;
    }
}

void func_8C05BEE0(task *tp)
{
    taskwk *twp;

    twp = tp->twp;
    func_8C056926();
    func_8C05695C(0, 0x80000);
    func_8C099500();
    njPushMatrix(NULL);
    njTranslateV(NULL, &twp->pos);
    twp->ang.z ? njRotateZ(NULL, twp->ang.z) : (void)0;
    twp->ang.x ? njRotateX(NULL, twp->ang.x) : (void)0;
    func_8C03700C(((NJS_OBJECT *)twp->counter.ptr)->model);
    njPopMatrix(1);
    func_8C056938();
}

void func_8C05BF42(task *tp)
{
    taskwk *twp;
    NJS_OBJECT *obj;
    Float y;
    Float s;

    twp = tp->twp;
    if (func_8C0919CC(tp)) {
        return;
    }
    func_8C05BEE0(tp);
    if (!func_8C042DC4(tp)) {
        twp->pos.y = IB_Y(twp);
        twp->wtimer += (SA1_FTOI(twp->scl.z * 0.00099999996f) << 9) + 0x100;
        obj = (NJS_OBJECT *)twp->counter.ptr;
        obj->pos[0] = twp->pos.x;
        obj->pos[1] = twp->pos.y;
        obj->pos[2] = twp->pos.z;
        obj->ang[0] = twp->ang.x;
        obj->ang[1] = twp->ang.y;
        obj->ang[2] = twp->ang.z;
        if (func_8C07CD16(&twp->pos, obj->model->r + 20.0f)) {
            twp->flag |= 0x100;
        } else {
            twp->flag &= ~0x100;
        }
    } else {
        y = IB_Y(twp);
        twp->wtimer += (SA1_FTOI(twp->scl.z * 0.00099999996f) << 9) + 0x100;
        njPrintC(0x00110011, D_8C154B44);
        njPrintC(0x00110013, D_8C154B58);
        njPrintC(0x00110014, D_8C154B68);
        njPrintC(0x00110015, D_8C154B7C);
        njPrintC(0x00150016, D_8C154B94);
        njPrintC(0x00160017, D_8C154BA0);
        njPrintC(0x00170018, D_8C154BAC);
        if (twp->smode & 4) {
            njPrintC(0x00220016, D_8C154BB8);
        } else {
            njPrintC(0x00220016, D_8C154BBC);
        }
        if (twp->smode & 2) {
            njPrintC(0x00220017, D_8C154BB8);
        } else if (twp->smode & 0x10) {
            njPrintC(0x00220017, D_8C154BC0);
        } else {
            njPrintC(0x00220017, D_8C154BC8);
        }
        if (twp->smode & 1) {
            njPrintC(0x00220018, D_8C154BD0);
        } else {
            njPrintC(0x00220018, D_8C154BD4);
        }
        func_8C05BDC8(twp);
        if (!(twp->smode & 1)) {
            if (tp->ctp != NULL && tp->ctp->next == NULL) {
                CreateChildTask(2, func_8C05C36A, tp);
                tp->ctp->twp->ang.y = tp->ctp->next->twp->ang.y + 0x8000;
            }
        } else {
            if (tp->ctp != NULL && tp->ctp->next != NULL) {
                DestroyTask(tp->ctp->next);
            }
        }
        s = SA1_FMAC(0.39999998f, twp->scl.x + 6.0f, 0.59999998f);
        njPushMatrix(NULL);
        njTranslate(NULL, twp->pos.x, SA1_FMAC(0.5f, twp->scl.y, twp->timer.f), twp->pos.z);
        njScale(NULL, s, twp->scl.y * 0.049999998f, s);
        func_8C043A20(0.099999996f, 0.39999998f, 1.0f, 0.19999999f);
        func_8C036F12(&Debug_Cylinder);
        njPopMatrix(1);
        s = SA1_FMAC(0.39999998f, twp->scl.x + 6.0f, 0.59999998f);
        njPushMatrix(NULL);
        njTranslate(NULL, twp->pos.x, y, twp->pos.z);
        njScale(NULL, s, 0.099999996f, s);
        func_8C043A20(0.099999996f, 1.0f, 0.39999998f, 0.79999997f);
        func_8C036F12(&Debug_Cylinder);
        njPopMatrix(1);
        func_8C043A20(0.0f, 0.0f, 0.0f, 0.0f);
    }
    func_8C098E98(tp);
}
