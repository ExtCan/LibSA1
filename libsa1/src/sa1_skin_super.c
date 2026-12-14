/*
 * sa1_skin_super.c - Super Sonic on a skin from files (1.0.0-beta2's beta 1c part, lane b2-1c-super; sa1_skin_super.h says what and who calls it).
 *
 * HOST DEVIATION D13 (gsa1_100_skins.md 3.12), render step only, behind a file skin worn in a General world (SA1_CREATE_SKIN with SA1_CREATE_SUPER_CAPABLE,
 * SA1_SUPER_GENERAL: the world G-SA1's own transforming Sonic gets, byte for byte). Nothing here reads or writes the world: the hook sees the pair as sa1_skin.c's
 * note gave it (sk_view) and draws through sa1_skin_file.c's exported pose, plant and emit (lane b2-1c-lib), so the SUPER_BODY is posed, planted, stitched and
 * shelled exactly as the BODY is.
 *
 * THE POSE (plan100s2/super/section.md 5.2, MEASURED there over every readable row: 0.0000 degrees from "Sonic's body posed by the same row" in the 11 Super
 * rows and the 102 body rows). The disc's Super tree has Sonic's parent list, but its local rests turn from Sonic's at 8 nodes: the head 22 and the face 23 by
 * 173.2 degrees (never keyed by a readable row), the arms 25-27 and 36-38 by up to 32.3 (keyed by every row). So in a Super pair the drawn Super matrices W_DS
 * are made Sonic-equivalent at every node n the drawn row does not key whose Super local rest turns from Sonic's (the set S0), and at every node below one:
 *     W'(n) = W'(parent) * L_S(n)            (L_S: Sonic's own local matrix, offset, turn and scale, from his body's rest; a keyed node below keeps its drawn
 *                                              local turn L = inv(W_DS(parent)) * W_DS(n))
 * and the parent of a top node of the set is the world's own drawn frame there, W_DS(parent) = W_DS(n) * inv(L_SS(n)) when the parent drew no model (L_SS: the
 * Super tree's local rest). Then sk_file_pose runs the body's 3.5 unchanged against Sonic's body rest (SK_BT_BODY). Rule A (W_DS as drawn) only by the test
 * switch: the head turns 173 degrees. The sets: S0 from the two trees at load (the local rests compared, no stored list), "not keyed" from the drawn row's motion
 * when the row is known (and the General Super pose's own, sa1w_super_anims_row, when the row has one), else the union over every row of either tree.
 *
 * THE HOVER (5.3). D9's target from the drawn Super body's own lowest point (its own models at its own drawn matrices: sk_file_low_live of the base's Super
 * object), never the floor rule in a General Super pose: READ sa1_world_tick.c:552 and sa1_world_super.c:617-631, the drive's row is Sonic's own row there
 * (GA keeps Sonic's numbering), so the floor rule (PLANT_FLOOR, Sonic's rows on his feet) is let in only when the row has no Super pose (sa1w_super_anims_row 0)
 * or the private evaluation of Sonic's own row agreed with the drawn pose (GT: the Super poses off). The switch of tree is D9's own event (sk_file_plant).
 *
 * THE BALL (5.4). In a pair whose ball is the world's Super ball and the skin keeps a SUPER_BALL: the SUPER_BALL at the drawn ball matrix with nothing taken off
 * (the disc Super ball's own rest, Z -9378 BAMS, never reaches a draw); the plant's shift carried as the BALL carries it. No SUPER_BALL: the world's Super ball
 * passes as the game draws it (D-1c-2, the owner's answer 50).
 *
 * COLOURS (D-1c-4, the owner's answer 52). The shells take the aura passes' own colours (SK_GLOW_GAME) and the golden T2 when the pair's charge is gold
 * (SK_GLOW_GOLD from sk_view.super_gold); a skin whose skin.ini gives super_glow takes that colour instead (sk_file.super_glow_rgb, remapped from the passes'
 * colours as glow_color is: SK_GLOW_GAME off, v->glow_rgb set), unless the pair's anim has SA1_SKIN_ANIM_GLOW_GAME (G-SA1's "own colours" switched off: the
 * Super form's own then, as for a skin without super_glow). glow_color and trail_color stay the normal form's (sa1k_trail_on: no trail in a Super pair).
 * No upgrade piece in a Super pair (D-1c-10: the game's Super tree is never swapped): the upgrades hook is not called here.
 *
 * Deterministic: no clock, no rand(), no process static; the wearer's own thread. Every log line through sa1_log, numbers only.
 */
#include "sa1_skin_super.h"
#include "sa1_skin_file.h"
#include "sa1_api_world.h"      /* sa1w_super_anims_row */

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define SKS_PI          3.14159265358979323846
#define SKS_N           SK_BT_NODES
#define SKS_REST_DEG    0.01        /* degrees: a local rest turn this far from Sonic's differs */
#define SKS_TORSO       10u         /* the torso (sa1_skin_file.h: the body's anchor) */

typedef char sks_nodes_check[(SK_SUPER_NODES == SK_BT_NODES) ? 1 : -1];

struct sk_super {
    int32_t body_obj, super_obj;
    uint32_t n;                         /* nodes of both trees (the same parent list) */
    int32_t parent[SKS_N];
    double ls[SKS_N][12];               /* L_S(n): Sonic's local rest (inv(W0_S(parent)) * W0_S(n); the root: W0_S(root)) */
    double lss[SKS_N][12];              /* L_SS(n): the Super tree's */
    double lss_inv[SKS_N][12];
    uint8_t differs[SKS_N];             /* the Super local rest turns from Sonic's here */
    float diff_deg[SKS_N];
    uint8_t keyed_any[SKS_N];           /* angle- or scale-keyed by any loaded row of either tree */
    uint8_t swap_any[SKS_N];            /* the set with keyed_any (a row not known) */
    uint32_t num_differs, num_swap_any;
};

struct sk_super_char {
    double m[SKS_N][12];                /* the matrices handed to the pose: the view's, Sonic-equivalent in the set */
    double w[SKS_N][12];                /* the world's drawn frames, reconstructed through unkeyed nodes */
    double wp[SKS_N][12];               /* W' */
    uint8_t wk[SKS_N], wpk[SKS_N], keyed[SKS_N], swap[SKS_N], no_fix[SKS_N];
    uint8_t have2[SKS_N];                /* the table's drawn nodes (the view's, then the evaluation's) */
    double e[SKS_N][12];                /* the evaluation of the drawn motion on Sonic's body (model space) */
    sa1_instance inst;                  /* its instance (allocated at the first Super pair) */
    int32_t inst_ok;                    /* 0 not yet, 1 allocated, -1 failed */
    sa1k_drive drive;                   /* the view's drive with no row, when the table holds every node */
    double D[SK_FILE_NODES_MAX][12];    /* the last Super pair's SUPER_BODY draw matrices (tests) */
    uint32_t D_n;
    int32_t form;                       /* 1: the last pair that drew a torso or a ball drew Super */
    int32_t rule;                       /* tests: SK_SUPER_RULE_* */
    sk_super_test_info ti;
    int32_t said_drawn, said_ball, said_glow, said_fail;
};

/* ---- small maths (3x4 row-major, the translation in 3, 7, 11; sa1_skin_file.c's conventions) ---------------------------------------------------------- */
static void s_mul(const double a[12], const double b[12], double o[12])
{
    double t[12];
    int i;
    for (i = 0; i < 3; i++) {
        const double *r = a + 4 * i;
        t[4 * i + 0] = r[0] * b[0] + r[1] * b[4] + r[2] * b[8];
        t[4 * i + 1] = r[0] * b[1] + r[1] * b[5] + r[2] * b[9];
        t[4 * i + 2] = r[0] * b[2] + r[1] * b[6] + r[2] * b[10];
        t[4 * i + 3] = r[0] * b[3] + r[1] * b[7] + r[2] * b[11] + r[3];
    }
    memcpy(o, t, sizeof t);
}

static int s_inv(const double m[12], double o[12])
{
    double a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], i = m[10];
    double A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g, det = a * A + b * B + c * C, r[9];
    int k;
    if (!(fabs(det) > 1e-300) || !isfinite(det)) {
        memset(o, 0, 12 * sizeof(double));
        o[0] = o[5] = o[10] = 1.0;
        return 0;
    }
    r[0] = A / det; r[1] = -(b * i - c * h) / det; r[2] = (b * f - c * e) / det;
    r[3] = B / det; r[4] = (a * i - c * g) / det;  r[5] = -(a * f - c * d) / det;
    r[6] = C / det; r[7] = -(a * h - b * g) / det; r[8] = (a * e - b * d) / det;
    for (k = 0; k < 3; k++) {
        o[4 * k + 0] = r[3 * k];
        o[4 * k + 1] = r[3 * k + 1];
        o[4 * k + 2] = r[3 * k + 2];
        o[4 * k + 3] = -(r[3 * k] * m[3] + r[3 * k + 1] * m[7] + r[3 * k + 2] * m[11]);
    }
    return 1;
}

static int s_finite(const double m[12])
{
    int k;
    for (k = 0; k < 12; k++) {
        if (!isfinite(m[k]) || !(fabs(m[k]) < 1.0e6)) {
            return 0;
        }
    }
    return 1;
}

/* the angle between the turns of two 3x4 matrices (their scales divided out), degrees */
static double s_turn_deg(const double a[12], const double b[12])
{
    double ra[9], rb[9], qa[9], qb[9], tr = 0.0, c;
    int i, j;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            ra[3 * i + j] = a[4 * i + j];
            rb[3 * i + j] = b[4 * i + j];
        }
    }
    if (!sa1_pose_polar3(ra, qa) || !sa1_pose_polar3(rb, qb)) {
        return 180.0;
    }
    for (i = 0; i < 9; i++) {
        tr += qa[i] * qb[i];
    }
    c = 0.5 * (tr - 1.0);
    c = c > 1.0 ? 1.0 : (c < -1.0 ? -1.0 : c);
    return acos(c) * 180.0 / SKS_PI;
}

/* ---- the load -------------------------------------------------------------------------------------------------------------------------------------- */
/* W0 (model space) of every node of charset object obj, rest pose, into w (n rows); 0: failed */
static int s_rest(sa1_context *ctx, const sa1_charset *cs, int32_t obj, uint32_t n, double (*w)[12])
{
    sa1_instance inst;
    uint32_t i, k;
    memset(&inst, 0, sizeof inst);
    inst.kind = SA1_CHAR_SONIC;
    if (sa1_instance_alloc(ctx, cs, &inst) != SA1_OK) {
        return 0;
    }
    if (sa1_pose_evaluate(ctx, cs, &inst, obj, -1, 0.0f, SA1_POSE_MODEL_SPACE | SA1_POSE_NO_WELD) != SA1_OK) {
        sa1_instance_free(ctx, &inst);
        return 0;
    }
    for (i = 0; i < n; i++) {
        for (k = 0; k < 12u; k++) {
            w[i][k] = (double)inst.node_mtx[12u * i + k];
        }
    }
    sa1_instance_free(ctx, &inst);
    return 1;
}

/* the keys of a motion: angle or scale keyed at each node (OR into k) */
static void s_motion_keys(const sa1_charset *cs, int32_t motion, uint8_t *k, uint32_t n)
{
    const sa1_motion *mo;
    uint32_t i;
    if (motion < 0 || (uint32_t)motion >= cs->motions.count) {
        return;
    }
    mo = &SA1_VEC(cs->motions, sa1_motion)[motion];
    for (i = 0; i < mo->num_nodes && i < n; i++) {
        if (mo->nodes[i].num_ang != 0u || mo->nodes[i].num_scl != 0u) {
            k[i] = 1;
        }
    }
}

static int s_row_ok(const sa1_charset *cs, int32_t row)
{
    return row >= 0 && (uint32_t)row < cs->num_actions && cs->actions[row].status == SA1_ACTION_OK && cs->actions[row].motion >= 0 &&
           (uint32_t)cs->actions[row].motion < cs->motions.count;
}

struct sk_super *sk_super_load(sa1_context *ctx, const struct sk_file *f, const sa1_charset *cs)
{
    struct sk_super *sx;
    const sa1_object *ob, *os;
    double (*w0s)[12] = NULL, (*w0ss)[12] = NULL;
    uint32_t i, a;
    if (ctx == NULL || f == NULL || cs == NULL || !f->have_xtree[SK_XT_SUPER_BODY]) {
        return NULL;            /* no Super Sonic body kept: the skin does not turn Super (the load line says so) */
    }
    if (f->super_obj < 0 || (uint32_t)f->super_obj >= cs->objects.count || f->bt[SK_BT_BODY].obj < 0 ||
        (uint32_t)f->bt[SK_BT_BODY].obj >= cs->objects.count) {
        sa1_log(ctx, SA1_LOG_WARN, "skin from files: a Super Sonic body file, but the disc's Super Sonic is not loaded (SA1_LOAD_SUPER_FORMS): it does not turn Super");
        return NULL;
    }
    ob = &SA1_VEC(cs->objects, sa1_object)[f->bt[SK_BT_BODY].obj];
    os = &SA1_VEC(cs->objects, sa1_object)[f->super_obj];
    if (ob->num_nodes == 0u || ob->num_nodes != os->num_nodes || ob->num_nodes > SKS_N) {
        sa1_log(ctx, SA1_LOG_WARN, "skin from files: the disc's Super Sonic tree has %u nodes, Sonic's body %u: it does not turn Super", (unsigned)os->num_nodes,
                (unsigned)ob->num_nodes);
        return NULL;
    }
    for (i = 0; i < ob->num_nodes; i++) {
        int32_t p = ob->nodes[i].parent;
        if (p != os->nodes[i].parent || p >= (int32_t)i) {
            sa1_log(ctx, SA1_LOG_WARN, "skin from files: the disc's Super Sonic tree is not built on Sonic's parent list (node %u): it does not turn Super", (unsigned)i);
            return NULL;
        }
    }
    sx = (struct sk_super *)sa1_mem_alloc(ctx, sizeof *sx);
    w0s = (double (*)[12])sa1_mem_alloc(ctx, 2u * SKS_N * sizeof *w0s);
    if (sx == NULL || w0s == NULL) {
        sa1_mem_free(ctx, sx);
        sa1_mem_free(ctx, w0s);
        return NULL;
    }
    memset(sx, 0, sizeof *sx);
    w0ss = w0s + SKS_N;
    sx->body_obj = f->bt[SK_BT_BODY].obj;
    sx->super_obj = f->super_obj;
    sx->n = ob->num_nodes;
    if (!s_rest(ctx, cs, sx->body_obj, sx->n, w0s) || !s_rest(ctx, cs, sx->super_obj, sx->n, w0ss)) {
        sa1_log(ctx, SA1_LOG_WARN, "skin from files: the rests of Sonic's body and Super Sonic could not be evaluated: it does not turn Super");
        sa1_mem_free(ctx, w0s);
        sa1_mem_free(ctx, sx);
        return NULL;
    }
    for (i = 0; i < sx->n; i++) {
        int32_t p = ob->nodes[i].parent;
        double inv[12];
        sx->parent[i] = p;
        if (p < 0) {
            memcpy(sx->ls[i], w0s[i], sizeof sx->ls[i]);
            memcpy(sx->lss[i], w0ss[i], sizeof sx->lss[i]);
        } else {
            s_inv(w0s[p], inv);
            s_mul(inv, w0s[i], sx->ls[i]);
            s_inv(w0ss[p], inv);
            s_mul(inv, w0ss[i], sx->lss[i]);
        }
        s_inv(sx->lss[i], sx->lss_inv[i]);
        sx->diff_deg[i] = (float)s_turn_deg(sx->ls[i], sx->lss[i]);
        sx->differs[i] = sx->diff_deg[i] > SKS_REST_DEG;
        sx->num_differs += sx->differs[i];
    }
    sa1_mem_free(ctx, w0s);
    /* the union of every loaded row of either tree */
    for (a = 0; a < cs->num_actions; a++) {
        const sa1_action *ac = &cs->actions[a];
        if (ac->status == SA1_ACTION_OK && (ac->object == sx->body_obj || ac->object == sx->super_obj)) {
            s_motion_keys(cs, ac->motion, sx->keyed_any, sx->n);
        }
    }
    for (i = 0; i < sx->n; i++) {
        sx->swap_any[i] = (uint8_t)((sx->differs[i] && !sx->keyed_any[i]) || (sx->parent[i] >= 0 && sx->swap_any[sx->parent[i]]));
        sx->num_swap_any += sx->swap_any[i];
    }
    {
        char list[96];
        size_t o = 0;
        uint32_t never = 0;
        list[0] = 0;
        for (i = 0; i < sx->n; i++) {
            if (sx->differs[i] && !sx->keyed_any[i]) {
                never++;
            }
            if (sx->differs[i] && !sx->keyed_any[i] && o + 16u < sizeof list) {
                o += (size_t)snprintf(list + o, sizeof list - o, "%s%u (%.1f)", o ? ", " : "", (unsigned)i, (double)sx->diff_deg[i]);
            }
        }
        sa1_log(ctx, SA1_LOG_INFO, "skin from files: Super Sonic: the disc's Super tree turns from Sonic's body at %u nodes, %u of them never keyed (%s degrees): "
                "the Super body is drawn Sonic-equivalent at those and every node below them (%u nodes in all)", (unsigned)sx->num_differs,
                (unsigned)never, o ? list : "none", (unsigned)sx->num_swap_any);
    }
    return sx;
}

void sk_super_free(sa1_context *ctx, struct sk_super *sx)
{
    if (sx != NULL) {
        sa1_mem_free(ctx, sx);
    }
}

struct sk_super_char *sk_super_char_new(sa1_context *ctx, const struct sk_file *f)
{
    struct sk_super_char *sc;
    if (!sk_super_capable(f)) {
        return NULL;
    }
    sc = (struct sk_super_char *)sa1_mem_alloc(ctx, sizeof *sc);
    if (sc != NULL) {
        memset(sc, 0, sizeof *sc);
        sc->ti.struct_size = (uint32_t)sizeof sc->ti;
    }
    return sc;
}

void sk_super_char_free(sa1_context *ctx, struct sk_super_char *sxc)
{
    if (sxc != NULL) {
        if (sxc->inst_ok == 1) {
            sa1_instance_free(ctx, &sxc->inst);
        }
        sa1_mem_free(ctx, sxc);
    }
}

int sk_super_capable(const struct sk_file *f)
{
    return f != NULL && f->sx != NULL && f->have_xtree[SK_XT_SUPER_BODY];
}

/* ---- the pair -------------------------------------------------------------------------------------------------------------------------------------- */
/* this pair's keyed nodes; 1: the drawn row is known */
static int s_keys(const struct sk_super *sx, const sa1_charset *cs, const sk_view *v, uint8_t *k)
{
    int32_t row = v->drive != NULL ? v->drive->row : -1;
    memset(k, 0, SKS_N);
    if (!s_row_ok(cs, row)) {
        memcpy(k, sx->keyed_any, SKS_N);
        return 0;
    }
    s_motion_keys(cs, cs->actions[row].motion, k, sx->n);
    {
        uint32_t sa = sa1w_super_anims_row((uint32_t)row);
        if (sa != 0u && s_row_ok(cs, (int32_t)sa)) {
            s_motion_keys(cs, cs->actions[sa].motion, k, sx->n);    /* GA's pose of this row (the Super poses on), lifted at its root only */
        }
    }
    return 1;
}

/* the view's matrices made Sonic-equivalent (sc->m); returns the nodes swapped (swap_fail counts a top node whose parent frame is not known) */
static uint32_t s_equivalent(const struct sk_super *sx, struct sk_super_char *sc, const sk_view *v, const sa1_charset *cs)
{
    uint32_t i, n = sx->n, swapped = 0;
    int pass;
    for (i = 0; i < SKS_N; i++) {
        sc->wk[i] = (uint8_t)(i < SA1K_NODES && v->have[i]);
        if (sc->wk[i]) {
            memcpy(sc->m[i], v->mtx[i], sizeof sc->m[i]);
            memcpy(sc->w[i], v->mtx[i], sizeof sc->w[i]);
        } else {
            memset(sc->m[i], 0, sizeof sc->m[i]);
        }
        sc->wpk[i] = 0;
    }
    sc->ti.row_known = s_keys(sx, cs, v, sc->keyed);
    for (i = 0; i < n; i++) {
        int32_t p = sx->parent[i];
        sc->swap[i] = (uint8_t)((sx->differs[i] && !sc->keyed[i]) || (p >= 0 && sc->swap[p]));
    }
    for (; i < SKS_N; i++) {
        sc->swap[i] = 0;
    }
    if (sc->rule == SK_SUPER_RULE_A) {
        return 0;               /* tests: the Super tree's drawn matrices as they are */
    }
    /* the world's drawn frames through the unkeyed nodes: down from a known parent, up from a known child */
    for (pass = 0; pass < 4; pass++) {
        for (i = 0; i < n; i++) {
            int32_t p = sx->parent[i];
            if (!sc->wk[i] && p >= 0 && sc->wk[p] && !sc->keyed[i]) {
                s_mul(sc->w[p], sx->lss[i], sc->w[i]);
                sc->wk[i] = 1;
            }
        }
        for (i = n; i-- > 0;) {
            int32_t p = sx->parent[i];
            if (sc->wk[i] && p >= 0 && !sc->wk[p] && !sc->keyed[i]) {
                s_mul(sc->w[i], sx->lss_inv[i], sc->w[p]);
                sc->wk[p] = 1;
            }
        }
    }
    for (i = 0; i < n; i++) {
        int32_t p = sx->parent[i];
        double base[12], loc[12], inv[12];
        int have_base = 0;
        if (!sc->swap[i]) {
            continue;
        }
        if (p >= 0 && sc->swap[p]) {
            if (sc->wpk[p]) {
                memcpy(base, sc->wp[p], sizeof base);
                have_base = 1;
            }
        } else if (p >= 0 && sc->wk[p]) {
            memcpy(base, sc->w[p], sizeof base);
            have_base = 1;
        } else if (p < 0 && sc->wk[i]) {
            s_mul(sc->w[i], sx->lss_inv[i], base);     /* the root: the world frame it hangs in */
            have_base = 1;
        }
        if (!have_base) {
            sc->ti.swap_fail++;
            continue;
        }
        if (!sc->keyed[i]) {
            memcpy(loc, sx->ls[i], sizeof loc);
        } else if (p >= 0 && sc->wk[p] && sc->wk[i]) {
            s_inv(sc->w[p], inv);
            s_mul(inv, sc->w[i], loc);                  /* a keyed node below the set keeps its drawn local turn */
        } else {
            memcpy(loc, sx->ls[i], sizeof loc);
        }
        s_mul(base, loc, sc->wp[i]);
        if (!s_finite(sc->wp[i])) {
            sc->ti.swap_fail++;
            continue;
        }
        sc->wpk[i] = 1;
        if (i < SA1K_NODES && v->have[i]) {
            memcpy(sc->m[i], sc->wp[i], sizeof sc->m[i]);
            swapped++;
        }
    }
    return swapped;
}

/* the turn of a 3x4 matrix (its scale divided out); 0: none */
static int s_rot(const double m[12], double q[9])
{
    double a[9];
    int i, j;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            a[3 * i + j] = m[4 * i + j];
        }
    }
    return sa1_pose_polar3(a, q);
}

/* the angle between q_a^T q_b and q_c^T q_d (four turns), degrees */
static double s_rel_deg(const double qa[9], const double qb[9], const double qc[9], const double qd[9])
{
    double r1[9], r2[9], tr = 0.0, c;
    int i, j, k;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            double s1 = 0.0, s2 = 0.0;
            for (k = 0; k < 3; k++) {
                s1 += qa[3 * k + i] * qb[3 * k + j];
                s2 += qc[3 * k + i] * qd[3 * k + j];
            }
            r1[3 * i + j] = s1;
            r2[3 * i + j] = s2;
        }
    }
    for (i = 0; i < 9; i++) {
        tr += r1[i] * r2[i];
    }
    c = 0.5 * (tr - 1.0);
    c = c > 1.0 ? 1.0 : (c < -1.0 ? -1.0 : c);
    return acos(c) * 180.0 / SKS_PI;
}

/* THE NODES THE WORLD DREW NO MODEL FOR (the body's 3.5 1 (b), with the motion the world really draws). The motion of the drawn row (its General Super pose,
   GA's sa1w_super_anims_row, when it has one; else the row's own: GT) is evaluated on Sonic's body at the drawn frame, and taken when every drawn node's turn
   against the torso agrees with the Sonic-equivalent table within SKS_EVAL_AGREE degrees: then every node without a drawn model gets its turn from it, anchored
   at the drawn torso (sk_file_pose then sees every node drawn). The body's own (b) evaluates the row's own motion only, which a General Super pose never
   matches. Returns SK_SUPER_EVAL_*: none agreed (a link between rows: sk_file_pose's own D12 then), the row's own, its General Super pose */
#define SKS_EVAL_AGREE 0.5
static int s_evalfill(sa1_context *ctx, const struct sk_super *sx, struct sk_super_char *sc, const sk_view *v, const sa1_charset *cs, int32_t anchor)
{
    const sa1k_drive *d = v->drive;
    int32_t motions[2], kinds[2];
    int nc = 0, c;
    uint32_t sa, i;
    double qa[9];
    if (d == NULL || !s_row_ok(cs, d->row) || anchor < 0 || (uint32_t)anchor >= sx->n || !sc->have2[anchor] || !isfinite(d->frame) || !(d->frame >= 0.0f) ||
        !s_rot(sc->m[anchor], qa)) {
        return SK_SUPER_EVAL_NONE;
    }
    sa = sa1w_super_anims_row((uint32_t)d->row);
    if (sa != 0u && s_row_ok(cs, (int32_t)sa)) {
        motions[nc] = cs->actions[sa].motion;
        kinds[nc++] = SK_SUPER_EVAL_GA;
    }
    motions[nc] = cs->actions[d->row].motion;
    kinds[nc++] = SK_SUPER_EVAL_ROW;
    if (!sc->inst_ok) {
        memset(&sc->inst, 0, sizeof sc->inst);
        sc->inst.kind = SA1_CHAR_SONIC;
        sc->inst_ok = sa1_instance_alloc(ctx, cs, &sc->inst) == SA1_OK ? 1 : -1;
    }
    if (sc->inst_ok != 1) {
        return SK_SUPER_EVAL_NONE;
    }
    for (c = 0; c < nc; c++) {
        double worst = 0.0, ea[12], einv[12], qe[9], base[12];
        uint32_t k;
        if (sa1_pose_evaluate(ctx, cs, &sc->inst, sx->body_obj, motions[c], d->frame, SA1_POSE_MODEL_SPACE | SA1_POSE_NO_WELD) != SA1_OK) {
            continue;
        }
        for (i = 0; i < sx->n; i++) {
            for (k = 0; k < 12u; k++) {
                sc->e[i][k] = (double)sc->inst.node_mtx[12u * i + k];
            }
        }
        if (!s_rot(sc->e[anchor], qe)) {
            continue;
        }
        for (i = 0; i < sx->n && worst <= SKS_EVAL_AGREE; i++) {
            double qn[9], qen[9], dg;
            if (i == (uint32_t)anchor || !sc->have2[i] || !s_rot(sc->m[i], qn) || !s_rot(sc->e[i], qen)) {
                continue;
            }
            dg = s_rel_deg(qa, qn, qe, qen);
            if (dg > worst) {
                worst = dg;
            }
        }
        sc->ti.eval_worst = worst;
        if (worst > SKS_EVAL_AGREE) {
            continue;
        }
        memcpy(ea, sc->e[anchor], sizeof ea);
        s_inv(ea, einv);
        s_mul(sc->m[anchor], einv, base);
        for (i = 0; i < sx->n && i < SA1K_NODES; i++) {
            if (!sc->have2[i]) {
                s_mul(base, sc->e[i], sc->m[i]);
                sc->have2[i] = 1;
            }
        }
        return kinds[c];
    }
    return SK_SUPER_EVAL_NONE;
}

/* the SUPER_BALL at the drawn ball matrix, nothing taken off; the plant's shift carried as sk_file_append carries it for the BALL */
static sa1_status s_ball(sa1_context *ctx, const sk_file *f, sk_fchar *fc, struct sk_super_char *sc, const sk_view *v, int body_drawn, sa1_meshbuf *b)
{
    const sk_tree *bl = &f->xtree[SK_XT_SUPER_BALL];
    double m[12], sr[12];
    uint32_t k, bv0;
    sa1_status st;
    if (bl->num_parts == 0u) {
        return SA1_OK;
    }
    for (k = 0; k < 12u; k++) {
        sr[k] = bl->rest_m[bl->part_node[0]][k] * f->scale;
    }
    s_mul(fc->ball_m, sr, m);
    if (body_drawn) {
        fc->ball_a = fc->ball_s = fc->last_shift;
    } else if (fc->ball_from_body) {
        fc->ball_a = fc->ball_s = (v->anim & SA1_SKIN_ANIM_NO_PLANT) ? 0.0 : fc->pl.s;
    } else {
        fc->ball_a += SK_PLANT_GAIN * (0.0 - fc->ball_a);
        fc->ball_s += SK_PLANT_GAIN * (fc->ball_a - fc->ball_s);
    }
    if (!isfinite(fc->ball_s) || !(fabs(fc->ball_s) < 100.0) || (v->anim & SA1_SKIN_ANIM_NO_PLANT)) {
        fc->ball_a = fc->ball_s = 0.0;
    }
    if (fc->ball_s != 0.0) {
        m[3] += fc->ball_s * v->up[0];
        m[7] += fc->ball_s * v->up[1];
        m[11] += fc->ball_s * v->up[2];
    }
    if (!sk_file_pts_ok(m, bl->part_pts[0], bl->part_np[0])) {
        sk_file_left_out(ctx, fc, v, 1u);
        return SA1_OK;
    }
    st = sk_file_emit_part(ctx, f, bl, 0, m, &fc->ball_ds, SA1_SKIN_SET_SUPER, b, NULL, NULL, 0, &bv0, &fc->frame.triangles);
    if (st != SA1_OK) {
        return st;
    }
    fc->frame.ball = 1;
    sc->ti.ball_pairs++;
    if (!sc->said_ball) {
        sa1_log(ctx, SA1_LOG_INFO, "skin %s: drawn Super: its own Super ball (%u points) at the world's Super ball", v->ident != NULL ? v->ident : "?",
                (unsigned)bl->part_np[0]);
        sc->said_ball = 1;
    }
    return SA1_OK;
}

int sk_super_pair(sa1_context *ctx, const struct sk_file *f, struct sk_fchar *fc, const struct sk_view *v, const sa1_charset *cs, struct sa1_meshbuf *b)
{
    const struct sk_super *sx;
    struct sk_super_char *sc;
    const sk_btree *bt;
    const sk_tree *t;
    sk_view vv;
    sa1_draw_state ds;
    int32_t a, torso, tree_id = SK_FR_XTREE(SK_XT_SUPER_BODY);
    uint32_t swapped, row_sa;
    int floor, drew;
    double live;
    sa1_status st;
    if (ctx == NULL || f == NULL || fc == NULL || v == NULL || cs == NULL || b == NULL || v->have == NULL || v->mtx == NULL) {
        return 0;
    }
    sx = f->sx;
    sc = fc->sxc;
    if (sx == NULL || sc == NULL) {
        return 0;
    }
    bt = &f->bt[SK_BT_BODY];
    a = bt->anchor;
    torso = a >= 0 && bt->view[a] >= 0 && v->have[bt->view[a]];
    sc->ti.pairs++;
    sc->ti.last_super = 0;
    sc->ti.last_kind = SK_SUPER_KIND_NONE;
    if (!v->super_torso) {
        if (torso) {
            sc->form = 0;           /* a plain pair: the BODY by sk_file_append */
            return 0;
        }
        if (v->super_ball && fc->ball_have && f->have_xtree[SK_XT_SUPER_BALL]) {
            /* a Super ball pair: the SUPER_BALL */
            st = s_ball(ctx, f, fc, sc, v, 0, b);
            sc->form = 1;
            sc->ti.last_super = 1;
            sc->ti.last_kind = SK_SUPER_KIND_BALL;
            fc->frame.super_pair = 1u;
            (void)st;           /* (the hook answers drawn or not; the emit's own refusals are its left-out parts) */
            return 1;
        }
        if (fc->ball_have) {
            sc->form = 0;           /* Sonic's own ball noted: the BALL by sk_file_append */
            return 0;
        }
        if (sc->form) {
            /* nothing of the figure this pair while Super (the world's Super ball passing for a skin without a SUPER_BALL, a hit blink): nothing drawn, still a
               Super pair (no SA1_DRAW_SKIN_TRAIL, D-1c-4) */
            sc->ti.passed_pairs++;
            sc->ti.last_super = 1;
            sc->ti.last_kind = SK_SUPER_KIND_PASS;
            fc->frame.super_pair = 1u;
            return 1;
        }
        return 0;
    }
    /* a Super pair: the SUPER_BODY */
    sc->form = 1;
    sc->ti.last_super = 1;
    sc->ti.last_kind = SK_SUPER_KIND_BODY;
    sc->ti.super_pairs++;
    fc->frame.super_pair = 1u;
    t = &f->xtree[SK_XT_SUPER_BODY];
    swapped = s_equivalent(sx, sc, v, cs);
    sc->ti.swapped = swapped;
    memcpy(sc->ti.swap, sc->swap, sizeof sc->ti.swap);
    {
        uint32_t i;
        for (i = 0; i < SKS_N; i++) {
            sc->have2[i] = (uint8_t)(i < SA1K_NODES && v->have[i]);
        }
    }
    sc->ti.eval_kind = sc->rule == SK_SUPER_RULE_A ? SK_SUPER_EVAL_NONE : s_evalfill(ctx, sx, sc, v, cs, a);
    vv = *v;
    vv.mtx = (const double (*)[12])sc->m;
    vv.have = sc->have2;
    memset(sc->no_fix, 0, sizeof sc->no_fix);
    vv.has_fix = sc->no_fix;        /* RM.2's worn-foot fix is Sonic's tree's (the game never swaps the Super tree): none here */
    if (sc->ti.eval_kind != SK_SUPER_EVAL_NONE && v->drive != NULL) {
        /* every node in the table: sk_file_pose's own (b) has nothing left to do, and no row for it to evaluate (its D12 keep stays the BODY's) */
        sc->drive = *v->drive;
        sc->drive.row = -1;
        vv.drive = &sc->drive;
    }
    if (f->have_super_glow && !(v->anim & SA1_SKIN_ANIM_GLOW_GAME)) {
        vv.glow_how = 0u;           /* the owner's answer 52: the skin's super_glow, remapped from the passes' colours as glow_color is; G-SA1's colours
                                       off (SA1_SKIN_ANIM_GLOW_GAME): the Super form's own below, as for a skin without one (b2-1c-gsa1's note glow) */
        vv.glow_rgb = f->super_glow_rgb;
    } else {
        vv.glow_how = SK_GLOW_GAME | (v->super_gold ? SK_GLOW_GOLD : 0u);
        vv.glow_rgb = NULL;
    }
    if (v->have_ds) {
        ds = *v->ds;
    } else {
        memset(&ds, 0, sizeof ds);
        ds.hand = 1;
        ds.cmat[0] = ds.cmat[1] = ds.cmat[2] = ds.cmat[3] = 1.0f;
    }
    drew = sk_file_pose(ctx, f, fc, t, SK_BT_BODY, &vv, cs, fc->sc_d);
    if (drew) {
        uint32_t i, k;
        /* the hover: the drawn Super body's own lowest point (the world's own view, its own models at its own matrices) */
        live = sk_file_low_live(f, SK_BT_BODY, f->super_obj, v, cs);
        /* the floor rule (PLANT_FLOOR, Sonic's rows on his feet) only where the world draws Sonic's own row on the Super body: the evaluation found the row's own
           motion (GT), or the row has no General Super pose; never while it draws one (GA: the hover), nor in a link that may be one */
        row_sa = v->drive != NULL && v->drive->row >= 0 ? sa1w_super_anims_row((uint32_t)v->drive->row) : 0u;
        floor = sc->ti.eval_kind == SK_SUPER_EVAL_ROW || (sc->ti.eval_kind == SK_SUPER_EVAL_NONE && row_sa == 0u);
        sc->ti.floor = floor;
        sc->ti.row = v->drive != NULL ? v->drive->row : -1;
        sc->ti.steady = v->drive != NULL ? v->drive->steady : 0;
        sc->ti.linking = v->drive != NULL ? v->drive->linking : 0;
        sc->ti.frame = v->drive != NULL ? v->drive->frame : 0.0f;
        sc->ti.eval_used = fc->eval_used;
        sc->ti.low_live = live;
        sk_file_plant(f, fc, t, tree_id, &vv, live, floor, fc->sc_d);
        sc->ti.target = fc->last_target;
        sc->ti.shift = fc->last_shift;
        st = sk_file_emit(ctx, f, fc, t, tree_id, (const double (*)[12])fc->sc_d, &vv, &ds, SA1_SKIN_SET_SUPER, NULL, b);
        if (st != SA1_OK) {
            return 1;
        }
        sc->D_n = t->num_nodes < SK_FILE_NODES_MAX ? t->num_nodes : SK_FILE_NODES_MAX;
        for (i = 0; i < sc->D_n; i++) {
            for (k = 0; k < 12u; k++) {
                sc->D[i][k] = fc->sc_d[i][k];
            }
        }
        if (!sc->said_drawn) {
            uint32_t n22 = 0;
            for (i = 0; i < sx->n; i++) {
                n22 += sc->swap[i];
            }
            sa1_log(ctx, SA1_LOG_INFO, "skin %s: drawn Super: its own Super Sonic body, %u parts, %u triangles this pair; %u nodes drawn as Sonic's (the Super tree's "
                    "own turn there left out: the head and the face), the hover on the drawn Super body's own lowest point%s", v->ident != NULL ? v->ident : "?",
                    (unsigned)fc->frame.parts, (unsigned)fc->frame.triangles, (unsigned)n22, floor ? "" : " (no floor rule: a Super pose)");
            sc->said_drawn = 1;
        }
        if (v->glow_n > 0 && (v->anim & SA1_SKIN_ANIM_GLOW) && !sc->said_glow) {
            if (f->have_super_glow && !(v->anim & SA1_SKIN_ANIM_GLOW_GAME)) {
                unsigned rr = (unsigned)(f->super_glow_rgb[0] * 255.0 + 0.5), gg = (unsigned)(f->super_glow_rgb[1] * 255.0 + 0.5),
                         bb = (unsigned)(f->super_glow_rgb[2] * 255.0 + 0.5);
                sa1_log(ctx, SA1_LOG_INFO, "skin %s: the Light Speed glow while Super: its skin.ini super_glow %02X%02X%02X (%u passes)", v->ident != NULL ? v->ident : "?",
                        rr > 255u ? 255u : rr, gg > 255u ? 255u : gg, bb > 255u ? 255u : bb, (unsigned)v->glow_n);
            } else {
                sa1_log(ctx, SA1_LOG_INFO, "skin %s: the Light Speed glow while Super: the Super form's own, %s (%u passes)", v->ident != NULL ? v->ident : "?",
                        v->super_gold ? "gold (the golden Light Speed charge)" : "the game's colours", (unsigned)v->glow_n);
            }
            sc->said_glow = 1;
        }
    } else {
        sc->D_n = 0;
    }
    sc->ti.drew = drew;
    if (sc->ti.swap_fail != 0u && !sc->said_fail) {
        sa1_log(ctx, SA1_LOG_WARN, "skin %s: drawn Super: %u nodes kept the world's own turn (their parent's frame was not drawn)", v->ident != NULL ? v->ident : "?",
                (unsigned)sc->ti.swap_fail);
        sc->said_fail = 1;
    }
    /* a Super ball drawn in the same pair (the SUPER_BALL at it) */
    if (v->super_ball && fc->ball_have && f->have_xtree[SK_XT_SUPER_BALL]) {
        (void)s_ball(ctx, f, fc, sc, v, drew, b);
    }
    return 1;
}

/* ---- tests ----------------------------------------------------------------------------------------------------------------------------------------- */
void sk_super_test_rule(struct sk_fchar *fc, int32_t rule)
{
    if (fc != NULL && fc->sxc != NULL) {
        fc->sxc->rule = rule;
    }
}

void sk_super_test_get(const struct sk_fchar *fc, sk_super_test_info *out)
{
    uint32_t ss;
    if (out == NULL) {
        return;
    }
    ss = out->struct_size;
    if (fc == NULL || fc->sxc == NULL) {
        memset(out, 0, sizeof *out);
        out->struct_size = ss;
        return;
    }
    *out = fc->sxc->ti;
    out->rule = fc->sxc->rule;
    out->form = fc->sxc->form;
    out->struct_size = ss;
}

uint32_t sk_super_test_pose(const struct sk_fchar *fc, double (*D)[12], uint32_t max_nodes)
{
    uint32_t i, n;
    if (fc == NULL || fc->sxc == NULL || D == NULL) {
        return 0u;
    }
    n = fc->sxc->D_n < max_nodes ? fc->sxc->D_n : max_nodes;
    for (i = 0; i < n; i++) {
        memcpy(D[i], fc->sxc->D[i], sizeof fc->sxc->D[i]);
    }
    return n;
}

uint32_t sk_super_test_load(const struct sk_file *f, uint8_t *differs, float *deg, uint8_t *keyed_any, uint32_t max_nodes)
{
    uint32_t i, n;
    if (f == NULL || f->sx == NULL) {
        return 0u;
    }
    n = f->sx->n < max_nodes ? f->sx->n : max_nodes;
    for (i = 0; i < n; i++) {
        if (differs != NULL) {
            differs[i] = f->sx->differs[i];
        }
        if (deg != NULL) {
            deg[i] = f->sx->diff_deg[i];
        }
        if (keyed_any != NULL) {
            keyed_any[i] = f->sx->keyed_any[i];
        }
    }
    return n;
}
