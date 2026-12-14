/*
 * sa1_skin_file.c - a skin from files (SA1_API_SKIN_FILE 1, 1.0.0-beta1b lane r1b-lib; sadc docs/research/gsa1_100_skins.md 3.3-3.8, 3.11, with Review 2 and the
 * owner's answers 37-42 of rounds plan 14.1br). Internal; sa1_skin_file.h says who calls what.
 *
 * HOST DEVIATIONS, render step only, all behind a file skin (sa1_skin_desc.file, G-SA1's "Load custom skins"): D11 the file's trees in place of the base's body, curled
 * body and ball; D12 the link fade of the joints the world draws no frame for; D9 the plant (beta 1a's, SA1_SKIN_ANIM_NO_PLANT); D13 the stitch (sa1_skin_stitch.c);
 * D6 the glow shells; D8 the trails (sa1_skin.c's, as Metal's). No game logic: the world is kind 0, Sonic's decompiled code, the same bytes as without a skin; the
 * task list and the live tree are only read (sa1_capture_read, through sa1_skin.c's note); no rand(); nothing of a file ever enters the world's memory.
 *
 * THE POSE (3.5). S is the base's tree (the disc's body; in the curled rows its curled body for a CURLED file), F the file's (the same parent list, node i on node i).
 * W(n) the world's drawn matrix of S's node n this pair; W0 a tree's rest (model space). F's rests use every stored offset, angle and scale (UNIT_POS, UNIT_ANG
 * and UNIT_SCL are never read), rot(W0_F) the product of the nodes' own rotations from their BAMS angles (scales left out).
 *   1. R_S(n): a drawn node: rot(W(n)) (RM.2's fix for a worn foot in a row with no key there); (a) a node whose frame is always a drawn node's (no node between
 *      them keyed by a loaded row of S): rot(W(c)) rot(W0_S(c))^T rot(W0_S(n)); (b) the others (node 1, the pure-offset joints): through their nearest meshed
 *      node below, by libsa1's private evaluation of the drawn row in a steady pair; in a link the last steady relative turn slerped toward the new row's first
 *      frame by the link's fraction (D12); no row known (Character Select, an emote): the rest's relative turn; then any node still without one from its parent
 *      by the rest's relative turn. (r1b-fix-lib) D12's "last steady" pose is kept per base tree (the body's and the curled body's apart, so a jump never loses
 *      the body's), and it is the last pose drawn from a row in full: an agreeing pair's, or a fitted pair's whose share came out 1.
 *   2. R_F(i) = R_S(i) rot(W0_S(i))^T rot(W0_F(i)).
 *   3. p_F(parent of S's anchor) = W(anchor)'s place less S's own offset of the anchor; every other place p_F(i) = p_F(parent) + R_F(parent) S_F(parent) scale
 *      off_F(i) (S_F the scale the node carries, axis by axis).
 *   4. A part is drawn at [R_F(i) S_F(i) scale | p_F(i)] unless it is HIDE, has a zero scale axis here or above, or sits under a BREAK node (3.5 rule 5); a part
 *      whose posed points are not all finite and within 1e6 units (or whose matrix is not) is left out of the pair (RS2.12), and so is such a shell, HEAD or BALL.
 * The ball: D = W_ball inv(W0_Sball) diag(scale) W0_Fball (the host's scale about the ball's root, as the body's). The plant (D9): the figure along Sonic's up so
 * that its lowest drawn point is Sonic's own lowest point of the pose, on the floor through the drawn root in Sonic's rows on his feet (beta 1a's rule, its share cw).
 */
#include "sa1_skin_file.h"
#include "sa1_mdlfile.h"
#include "sa1_skin_pics.h"
#include "sa1_skin_super.h"     /* 1.0.0-beta2: beta 1c's two lanes (b2-1c-super, b2-1c-parts): the hooks table below */
#include "sa1_skin_parts.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SK_PI 3.14159265358979323846
#define SK_TINY_SCALE   1e-6        /* 3.5 rule 6: an axis under this counts as zero */
#define SK_FAR_REST     10000.0     /* F17 */
#define SK_FAR_POSE     1.0e6       /* RS2.12 */
#define SK_CELL         0.02        /* RS2.7: render_interp's cell (2 x FOLLOW_EPS) */
#define SK_EQ_GAP       10.0        /* 3.4: the Super head rises at least this many degrees more */
#define SK_FIT          0.25        /* 3.4: within 25 % */
#define SK_ROUND        0.70        /* 3.4: a ball's smallest axis at least this of its largest */
#define SK_MIN_MESHED   14u         /* 3.4: a body candidate's meshed nodes */
#define SK_GROUND_STEP  0.25f       /* beta 1a's SK_OWN_GROUND */
#define SK_EVAL_AGREE   0.5         /* (b): degrees the private evaluation may differ from the world's drawn turns */

const sk_file_hooks sk_file_hooks_none = { NULL, NULL, NULL, NULL, NULL };
/* 1.0.0-beta2 (lane b2-1c-lib): every file skin's table, the two lanes' functions (sa1_skin_super.h, sa1_skin_parts.h). Each answers "nothing" (never a Super pair,
   the plain parts, no piece, the shells, the model's head) while its load answer (sk_file.sx / px) or its wearer's (sk_fchar.sxc / pxc) is NULL, so a skin beta
   1b2 drew is drawn the same (SF17) */
static const sk_file_hooks sk_file_hooks_1c = { sk_super_pair, sk_parts_upgrades, sk_parts_aura, sk_parts_quills, sk_parts_pieces };

/* ---- the address windows (sa1_skin_file.h) --------------------------------------------------------------------------------------------------------- */
static const uint32_t k_windows[16] = {
    0x10000000u, 0x10800000u, 0x11000000u, 0x11800000u, 0x12000000u, 0x12800000u, 0x14000000u, 0x14800000u,
    0x15000000u, 0x15800000u, 0x16000000u, 0x16800000u, 0x17000000u, 0x17800000u, 0x19000000u, 0x19800000u,
};

uint32_t sk_file_base(uint32_t slot)
{
    return slot < 16u ? k_windows[slot] : 0u;
}

/* ---- small maths (3x3 row-major; 3x4 row-major with the translation in 3, 7, 11) ---------------------------------------------------------------------- */
static void m3_mul(const double a[9], const double b[9], double o[9])
{
    double t[9];
    int i, j;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            t[3 * i + j] = a[3 * i] * b[j] + a[3 * i + 1] * b[3 + j] + a[3 * i + 2] * b[6 + j];
        }
    }
    memcpy(o, t, sizeof t);
}

static void m3_mul_t(const double a[9], const double b[9], double o[9])     /* a * transpose(b) */
{
    double t[9];
    int i, j;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            t[3 * i + j] = a[3 * i] * b[3 * j] + a[3 * i + 1] * b[3 * j + 1] + a[3 * i + 2] * b[3 * j + 2];
        }
    }
    memcpy(o, t, sizeof t);
}

static void m3_t_mul(const double a[9], const double b[9], double o[9])     /* transpose(a) * b */
{
    double t[9];
    int i, j;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            t[3 * i + j] = a[i] * b[j] + a[3 + i] * b[3 + j] + a[6 + i] * b[6 + j];
        }
    }
    memcpy(o, t, sizeof t);
}

static void m3_ident(double o[9])
{
    memset(o, 0, 9 * sizeof(double));
    o[0] = o[4] = o[8] = 1.0;
}

static void m3_of(const double m[12], double o[9])
{
    o[0] = m[0]; o[1] = m[1]; o[2] = m[2];
    o[3] = m[4]; o[4] = m[5]; o[5] = m[6];
    o[6] = m[8]; o[7] = m[9]; o[8] = m[10];
}

static void m3_of_f(const float *m, double o[9])
{
    o[0] = m[0]; o[1] = m[1]; o[2] = m[2];
    o[3] = m[4]; o[4] = m[5]; o[5] = m[6];
    o[6] = m[8]; o[7] = m[9]; o[8] = m[10];
}

/* the rotation of a matrix that may carry a scale (sa1_pose_polar3); identity when it has none */
static int m3_rot(const double a[9], double q[9])
{
    if (!sa1_pose_polar3(a, q)) {
        m3_ident(q);
        return 0;
    }
    return 1;
}

static void q_of(const double m[9], double q[4])
{
    double tr = m[0] + m[4] + m[8], t;
    if (tr > 0.0) {
        t = sqrt(tr + 1.0) * 2.0;
        q[0] = 0.25 * t;
        q[1] = (m[7] - m[5]) / t;
        q[2] = (m[2] - m[6]) / t;
        q[3] = (m[3] - m[1]) / t;
    } else if (m[0] > m[4] && m[0] > m[8]) {
        t = sqrt(1.0 + m[0] - m[4] - m[8]) * 2.0;
        q[0] = (m[7] - m[5]) / t;
        q[1] = 0.25 * t;
        q[2] = (m[1] + m[3]) / t;
        q[3] = (m[2] + m[6]) / t;
    } else if (m[4] > m[8]) {
        t = sqrt(1.0 + m[4] - m[0] - m[8]) * 2.0;
        q[0] = (m[2] - m[6]) / t;
        q[1] = (m[1] + m[3]) / t;
        q[2] = 0.25 * t;
        q[3] = (m[5] + m[7]) / t;
    } else {
        t = sqrt(1.0 + m[8] - m[0] - m[4]) * 2.0;
        q[0] = (m[3] - m[1]) / t;
        q[1] = (m[2] + m[6]) / t;
        q[2] = (m[5] + m[7]) / t;
        q[3] = 0.25 * t;
    }
}

static void m3_of_q(const double q[4], double m[9])
{
    double w = q[0], x = q[1], y = q[2], z = q[3];
    m[0] = 1.0 - 2.0 * (y * y + z * z); m[1] = 2.0 * (x * y - w * z);       m[2] = 2.0 * (x * z + w * y);
    m[3] = 2.0 * (x * y + w * z);       m[4] = 1.0 - 2.0 * (x * x + z * z); m[5] = 2.0 * (y * z - w * x);
    m[6] = 2.0 * (x * z - w * y);       m[7] = 2.0 * (y * z + w * x);       m[8] = 1.0 - 2.0 * (x * x + y * y);
}

static void m3_slerp(const double a[9], const double b[9], double t, double o[9])
{
    double qa[4], qb[4], q[4], d, th, st, s0, s1, l;
    int i;
    if (t <= 0.0) {
        memcpy(o, a, 9 * sizeof(double));
        return;
    }
    if (t >= 1.0) {
        memcpy(o, b, 9 * sizeof(double));
        return;
    }
    q_of(a, qa);
    q_of(b, qb);
    d = qa[0] * qb[0] + qa[1] * qb[1] + qa[2] * qb[2] + qa[3] * qb[3];
    if (d < 0.0) {
        for (i = 0; i < 4; i++) {
            qb[i] = -qb[i];
        }
        d = -d;
    }
    if (d > 0.9995) {
        s0 = 1.0 - t;
        s1 = t;
    } else {
        th = acos(d);
        st = sin(th);
        s0 = sin((1.0 - t) * th) / st;
        s1 = sin(t * th) / st;
    }
    for (i = 0; i < 4; i++) {
        q[i] = s0 * qa[i] + s1 * qb[i];
    }
    l = sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (!(l > 0.0)) {
        memcpy(o, a, 9 * sizeof(double));
        return;
    }
    for (i = 0; i < 4; i++) {
        q[i] /= l;
    }
    m3_of_q(q, o);
}

/* the angle between two rotations, degrees */
static double m3_angle(const double a[9], const double b[9])
{
    double tr = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] + a[4] * b[4] + a[5] * b[5] + a[6] * b[6] + a[7] * b[7] + a[8] * b[8], c = 0.5 * (tr - 1.0);
    c = c > 1.0 ? 1.0 : (c < -1.0 ? -1.0 : c);
    return acos(c) * 180.0 / SK_PI;
}

/* o = a * b, 3x4 affine */
static void m34_mul(const double a[12], const double b[12], double o[12])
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

/* the inverse of a 3x4 affine; 0 if singular (o: the identity) */
static int m34_inv(const double m[12], double o[12])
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

/* [RS2.12] every entry finite and within `far` (the turn-and-scale entries too: a part drawn with a matrix past 1e6 has no finite normals to promise) */
static int m34_finite(const double m[12], double far)
{
    int k;
    for (k = 0; k < 12; k++) {
        if (!isfinite(m[k]) || !(fabs(m[k]) < far)) {
            return 0;
        }
    }
    return 1;
}

/* [RS2.12] 1: every one of the np points (12 bytes each) posed by m is finite and within SK_FAR_POSE units on every axis. poison (tests only, SF3): the first
   posed point is made NaN before the test. The pose multiplies the scales axis by axis (3.5 rule 5), so a rest that cancels them (F17 measures Ninja's composed
   rest) can still pose a point far out: only the posed points tell (r1b-verify-lib V3) */
static int sk_pts_ok(const double m[12], const uint8_t *pts, uint32_t np, int poison)
{
    uint32_t i;
    if (!m34_finite(m, SK_FAR_POSE)) {
        return 0;
    }
    for (i = 0; i < np; i++) {
        const uint8_t *q = pts + 12u * i;
        double x = (double)sa1_rdf32(q), y = (double)sa1_rdf32(q + 4), z = (double)sa1_rdf32(q + 8);
        double a = m[0] * x + m[1] * y + m[2] * z + m[3], b = m[4] * x + m[5] * y + m[6] * z + m[7], c = m[8] * x + m[9] * y + m[10] * z + m[11];
        if (poison && i == 0u) {
            a = NAN;
        }
        if (!(fabs(a) < SK_FAR_POSE) || !(fabs(b) < SK_FAR_POSE) || !(fabs(c) < SK_FAR_POSE)) {
            return 0;       /* (NaN fails every comparison) */
        }
    }
    return 1;
}

static void m34_point(const double m[12], const double p[3], double o[3])
{
    double x = p[0], y = p[1], z = p[2];
    o[0] = m[0] * x + m[1] * y + m[2] * z + m[3];
    o[1] = m[4] * x + m[5] * y + m[6] * z + m[7];
    o[2] = m[8] * x + m[9] * y + m[10] * z + m[11];
}

static double rdf(const uint8_t *p)
{
    return (double)sa1_rdf32(p);
}

/* the host's name as a log line shows it */
static const char *sk_name(const char *name, char *buf, size_t size)
{
    sa1m_log_name(name, buf, size);
    return buf;
}

/* ---- the base's trees (the disc's own, from the charset at load: never stored in the source) ------------------------------------------------------------ */
static int sk_tree_path_rigid(const sk_btree *bt, int32_t a, int32_t b)
{
    /* 1 when no node strictly below the lowest common ancestor of a and b on the path to either is keyed (their relative turn is the rest's in every row) */
    int32_t da = 0, db = 0, x;
    for (x = a; x >= 0 && da <= (int32_t)SK_BT_NODES; x = bt->parent[x]) {
        da++;
    }
    for (x = b; x >= 0 && db <= (int32_t)SK_BT_NODES; x = bt->parent[x]) {
        db++;
    }
    while (da > db) {
        if (bt->keyed[a]) {
            return 0;
        }
        a = bt->parent[a];
        da--;
    }
    while (db > da) {
        if (bt->keyed[b]) {
            return 0;
        }
        b = bt->parent[b];
        db--;
    }
    while (a != b && a >= 0 && b >= 0) {
        if (bt->keyed[a] || bt->keyed[b]) {
            return 0;
        }
        a = bt->parent[a];
        b = bt->parent[b];
    }
    return a == b;
}

static uint32_t sk_tree_dist(const sk_btree *bt, int32_t a, int32_t b)
{
    uint32_t n = 0;
    int32_t x, y;
    /* depth by walking up; the trees are at most SK_BT_NODES deep */
    for (x = a; x >= 0; x = bt->parent[x]) {
        uint32_t m = 0;
        for (y = b; y >= 0; y = bt->parent[y]) {
            if (y == x) {
                return n + m;
            }
            m++;
        }
        n++;
    }
    return 0xFFFFFFFFu;
}

/* the tree of charset object `obj` at rest; view_shift: the view's node of node i is i - view_shift (the curled body: 1) */
static sa1_status sk_btree_init(sa1_context *ctx, const sa1_charset *cs, int32_t obj, int32_t view_shift, sk_btree *bt)
{
    const sa1_object *o;
    sa1_instance inst;
    sa1_status st;
    uint32_t i, a;
    int32_t par[SK_BT_NODES];
    memset(bt, 0, sizeof *bt);
    bt->obj = -1;
    bt->anchor = bt->anchor_parent = -1;
    if (obj < 0 || (uint32_t)obj >= cs->objects.count) {
        return SA1_OK;
    }
    o = &SA1_VEC(cs->objects, sa1_object)[obj];
    if (o->num_nodes == 0u || o->num_nodes > SK_BT_NODES) {
        return SA1_OK;
    }
    memset(&inst, 0, sizeof inst);
    inst.kind = SA1_CHAR_SONIC;
    st = sa1_instance_alloc(ctx, cs, &inst);
    if (st != SA1_OK) {
        return st;
    }
    st = sa1_pose_evaluate(ctx, cs, &inst, obj, -1, 0.0f, SA1_POSE_MODEL_SPACE | SA1_POSE_NO_WELD);
    if (st != SA1_OK) {
        sa1_instance_free(ctx, &inst);
        return st;
    }
    bt->obj = obj;
    bt->n = o->num_nodes;
    for (i = 0; i < bt->n; i++) {
        const sa1_node *nd = &o->nodes[i];
        double a9[9];
        bt->parent[i] = nd->parent >= 0 && (uint32_t)nd->parent < bt->n ? nd->parent : -1;
        par[i] = bt->parent[i];
        bt->view[i] = (int32_t)i - view_shift >= 0 && (int32_t)i - view_shift < (int32_t)SA1K_NODES ? (int32_t)i - view_shift : -1;
        bt->model[i] = nd->model >= 0 && (uint32_t)nd->model < cs->models.count ? nd->model : -1;
        bt->off[i][0] = nd->pos[0];
        bt->off[i][1] = nd->pos[1];
        bt->off[i][2] = nd->pos[2];
        m3_of_f(inst.node_mtx + 12u * i, a9);
        m3_rot(a9, bt->rest_r[i]);
        bt->rest_t[i][0] = inst.node_mtx[12u * i + 3u];
        bt->rest_t[i][1] = inst.node_mtx[12u * i + 7u];
        bt->rest_t[i][2] = inst.node_mtx[12u * i + 11u];
        bt->frame_of[i] = bt->below[i] = -1;
        if (bt->model[i] >= 0) {
            bt->meshed++;
        }
    }
    sa1_instance_free(ctx, &inst);
    bt->shape = sa1m_shape(par, bt->n);
    /* keyed: an angle or scale key at the node in any loaded row of this tree */
    for (a = 0; a < cs->num_actions; a++) {
        const sa1_action *ac = &cs->actions[a];
        const sa1_motion *mo;
        if (ac->status != SA1_ACTION_OK || ac->object != obj || ac->motion < 0 || (uint32_t)ac->motion >= cs->motions.count) {
            continue;
        }
        mo = &SA1_VEC(cs->motions, sa1_motion)[ac->motion];
        for (i = 0; i < mo->num_nodes && i < bt->n; i++) {
            if (mo->nodes[i].num_ang != 0u || mo->nodes[i].num_scl != 0u) {
                bt->keyed[i] = 1;
            }
        }
    }
    /* the anchor: the shallowest meshed node (Sonic's body: the torso, node 10 on node 1 at offset 0) */
    {
        uint32_t best = 0xFFFFFFFFu;
        for (i = 0; i < bt->n; i++) {
            uint32_t d = 0;
            int32_t x;
            if (bt->model[i] < 0) {
                continue;
            }
            for (x = bt->parent[i]; x >= 0; x = bt->parent[x]) {
                d++;
            }
            if (d < best) {
                best = d;
                bt->anchor = (int32_t)i;
            }
        }
        bt->anchor_parent = bt->anchor >= 0 ? bt->parent[bt->anchor] : -1;
    }
    /* 1 (a): a node without a model whose frame is always a meshed node's; 1 (b): its nearest meshed node below */
    for (i = 0; i < bt->n; i++) {
        uint32_t best = 0xFFFFFFFFu, bestb = 0xFFFFFFFFu, c;
        if (bt->model[i] >= 0) {
            continue;
        }
        for (c = 0; c < bt->n; c++) {
            uint32_t d;
            int32_t x, under = 0;
            if (bt->model[c] < 0) {
                continue;
            }
            for (x = bt->parent[c]; x >= 0; x = bt->parent[x]) {
                if (x == (int32_t)i) {
                    under = 1;
                    break;
                }
            }
            d = sk_tree_dist(bt, (int32_t)i, (int32_t)c);
            if (under && d < bestb) {
                bestb = d;
                bt->below[i] = (int32_t)c;
            }
            if (d < best && sk_tree_path_rigid(bt, (int32_t)i, (int32_t)c)) {
                best = d;
                bt->frame_of[i] = (int32_t)c;
            }
        }
    }
    return SA1_OK;
}

/* ---- a file's tree (from the parser's node table) ------------------------------------------------------------------------------------------------- */
typedef struct sk_model_view {      /* an NJS_MODEL read through the parser's bounded reader */
    uint32_t pts, nrm, meshsets, mats;
    uint32_t np, nms, nmat;
} sk_model_view;

static int sk_model_at(const sa1m_file *m, uint32_t addr, sk_model_view *mv)
{
    const uint8_t *p = addr != 0u ? sa1m_read((void *)(uintptr_t)m, addr, 0x28u) : NULL;
    int32_t np;
    memset(mv, 0, sizeof *mv);
    if (p == NULL) {
        return 0;
    }
    mv->pts = sa1_rd32(p);
    mv->nrm = sa1_rd32(p + 4);
    np = sa1_rds32(p + 8);
    mv->meshsets = sa1_rd32(p + 12);
    mv->mats = sa1_rd32(p + 16);
    mv->nms = sa1_rd16(p + 20);
    mv->nmat = sa1_rd16(p + 22);
    mv->np = np > 0 ? (uint32_t)np : 0u;
    return 1;
}

static void sk_tree_free(sa1_context *ctx, sk_tree *t)
{
    sk_stitch_free(ctx, &t->st);
    sa1_mem_free(ctx, t->nodes);
    sa1_mem_free(ctx, t->rest_r);
    sa1_mem_free(ctx, t->rest_s);
    sa1_mem_free(ctx, t->rest_m);
    sa1_mem_free(ctx, t->part_node);
    sa1_mem_free(ctx, (void *)(uintptr_t)t->part_pts);
    sa1_mem_free(ctx, (void *)(uintptr_t)t->part_nrm);
    sa1_mem_free(ctx, t->part_np);
    sa1_mem_free(ctx, t->glow);
    sa1_mem_free(ctx, (void *)(uintptr_t)t->glow_pts);
    sa1_mem_free(ctx, (void *)(uintptr_t)t->glow_nrm);
    sa1_mem_free(ctx, t->st_parent);
    sa1_mem_free(ctx, t->st_rest);
    sa1_mem_free(ctx, (void *)(uintptr_t)t->st_glow_pts);
    memset(t, 0, sizeof *t);
}

/* the tree of parsed file m: nodes, the drawn rule (3.5 rule 5), rests (every stored offset, angle and scale), parts. Points are read through m (its image) */
static sa1_status sk_tree_build(sa1_context *ctx, const sa1m_file *m, uint32_t role, uint32_t file, sk_tree *t)
{
    uint32_t i, k;
    uint8_t *zero, *brk;
    memset(t, 0, sizeof *t);
    t->role = role;
    t->file = file;
    t->num_nodes = m->num_nodes;
    if (m->num_nodes == 0u || m->num_nodes > SK_FILE_NODES_MAX) {
        return SA1_ERR_BAD_FORMAT;
    }
    t->nodes = (sk_node *)sa1_mem_alloc(ctx, sizeof(sk_node) * m->num_nodes);
    t->rest_r = (double (*)[9])sa1_mem_alloc(ctx, sizeof(double) * 9u * m->num_nodes);
    t->rest_s = (double (*)[3])sa1_mem_alloc(ctx, sizeof(double) * 3u * m->num_nodes);
    t->rest_m = (double (*)[12])sa1_mem_alloc(ctx, sizeof(double) * 12u * m->num_nodes);
    t->part_node = (uint16_t *)sa1_mem_alloc(ctx, sizeof(uint16_t) * m->num_nodes);
    t->part_pts = (const uint8_t **)sa1_mem_alloc(ctx, sizeof(uint8_t *) * m->num_nodes);
    t->part_nrm = (const uint8_t **)sa1_mem_alloc(ctx, sizeof(uint8_t *) * m->num_nodes);
    t->part_np = (uint32_t *)sa1_mem_alloc(ctx, sizeof(uint32_t) * m->num_nodes);
    zero = (uint8_t *)sa1_mem_alloc(ctx, 2u * m->num_nodes);
    if (t->nodes == NULL || t->rest_r == NULL || t->rest_s == NULL || t->rest_m == NULL || t->part_node == NULL || t->part_pts == NULL || t->part_nrm == NULL ||
        t->part_np == NULL || zero == NULL) {
        sa1_mem_free(ctx, zero);
        sk_tree_free(ctx, t);
        return SA1_ERR_OUT_OF_MEMORY;
    }
    brk = zero + m->num_nodes;
    for (i = 0; i < m->num_nodes; i++) {
        const sa1m_node *mn = &m->nodes[i];
        sk_node *nd = &t->nodes[i];
        double lr[9], lin[9], plin[9], s[3], ps[3] = { 1.0, 1.0, 1.0 };
        int32_t p = mn->parent >= 0 && (uint32_t)mn->parent < i ? mn->parent : -1;      /* depth first: a parent comes first */
        int pz = 0, pb = 0;
        nd->parent = p;
        nd->depth = mn->depth;
        nd->flags = mn->flags;
        nd->model = mn->model;
        nd->part = 0xFFFFu;
        for (k = 0; k < 3u; k++) {
            nd->off[k] = mn->pos[k];
            nd->ang[k] = mn->ang[k];
            nd->scl[k] = mn->scl[k];
            s[k] = fabs(nd->scl[k]) < SK_TINY_SCALE ? 0.0 : nd->scl[k];
        }
        if (p >= 0) {
            pz = zero[p];
            pb = brk[p] || (t->nodes[p].flags & SA1_EVAL_BREAK) != 0u;
            memcpy(ps, t->rest_s[p], sizeof ps);
        }
        zero[i] = (uint8_t)(pz || s[0] == 0.0 || s[1] == 0.0 || s[2] == 0.0);
        brk[i] = (uint8_t)pb;
        /* the node's own rotation from its stored angles (UNIT_ANG never read; ZXY kept), the product down the tree, scales left out (rule 5) */
        sa1_pose_rest_rotation(mn->flags & ~(uint32_t)(SA1_EVAL_UNIT_ANG | SA1_EVAL_UNIT_POS | SA1_EVAL_UNIT_SCL), mn->ang, lr);
        if (p >= 0) {
            m3_mul(t->rest_r[p], lr, t->rest_r[i]);
        } else {
            memcpy(t->rest_r[i], lr, sizeof lr);
        }
        for (k = 0; k < 3u; k++) {
            t->rest_s[i][k] = ps[k] * s[k];
        }
        /* the rest matrix as Ninja makes it: M(parent) T(off) R S */
        {
            double tr[3];
            if (p >= 0) {
                const double *pm = t->rest_m[p];
                m3_of(pm, plin);
                tr[0] = pm[0] * nd->off[0] + pm[1] * nd->off[1] + pm[2] * nd->off[2] + pm[3];
                tr[1] = pm[4] * nd->off[0] + pm[5] * nd->off[1] + pm[6] * nd->off[2] + pm[7];
                tr[2] = pm[8] * nd->off[0] + pm[9] * nd->off[1] + pm[10] * nd->off[2] + pm[11];
            } else {
                m3_ident(plin);
                tr[0] = nd->off[0];
                tr[1] = nd->off[1];
                tr[2] = nd->off[2];
            }
            m3_mul(plin, lr, lin);
            for (k = 0; k < 3u; k++) {
                t->rest_m[i][4u * k + 0u] = lin[3u * k + 0u] * s[0];
                t->rest_m[i][4u * k + 1u] = lin[3u * k + 1u] * s[1];
                t->rest_m[i][4u * k + 2u] = lin[3u * k + 2u] * s[2];
                t->rest_m[i][4u * k + 3u] = tr[k];
            }
        }
        if (nd->model != 0u) {
            if (mn->flags & SA1_EVAL_HIDE) {
                nd->why = SK_NODE_HIDE;
            } else if (zero[i]) {
                nd->why = SK_NODE_ZERO;
            } else if (brk[i]) {
                nd->why = SK_NODE_BREAK;
            } else {
                nd->drawn = 1;
            }
        }
    }
    sa1_mem_free(ctx, zero);
    for (i = 0; i < m->num_nodes; i++) {
        sk_node *nd = &t->nodes[i];
        sk_model_view mv;
        if (!nd->drawn || !sk_model_at(m, nd->model, &mv)) {
            nd->drawn = 0;
            continue;
        }
        nd->part = (uint16_t)t->num_parts;
        t->part_node[t->num_parts] = (uint16_t)i;
        t->part_np[t->num_parts] = mv.np;
        t->part_pts[t->num_parts] = mv.np ? sa1m_read((void *)(uintptr_t)m, mv.pts, 12u * mv.np) : NULL;
        t->part_nrm[t->num_parts] = mv.np && mv.nrm ? sa1m_read((void *)(uintptr_t)m, mv.nrm, 12u * mv.np) : NULL;
        if (mv.np && t->part_pts[t->num_parts] == NULL) {
            nd->drawn = 0;
            nd->part = 0xFFFFu;
            continue;
        }
        t->num_parts++;
    }
    return SA1_OK;
}

/* the parser's model of node i, NULL: none */
static const sa1m_model *sk_model_of(const sa1m_file *m, uint32_t i)
{
    int32_t k = i < m->num_nodes ? m->nodes[i].model_index : -1;
    return k >= 0 && (uint32_t)k < m->num_models ? &m->models[k] : NULL;
}

/* the drawn counts of a tree: parts, points, triangles, textured triangles */
static void sk_tree_counts(const sa1m_file *m, const sk_tree *t, uint32_t *parts, uint32_t *points, uint32_t *tris, uint32_t *tex)
{
    uint32_t i;
    *parts = *points = *tris = *tex = 0;
    for (i = 0; i < t->num_nodes; i++) {
        const sa1m_model *md;
        if (!t->nodes[i].drawn || (md = sk_model_of(m, i)) == NULL) {
            continue;
        }
        (*parts)++;
        *points += md->points;
        *tris += md->triangles;
        *tex += md->triangles_textured;
    }
}

/* the drawn rest's points of a tree (model space): bounds, height (Y, Sonic's up), the farthest from the root; and the centroid of node 22's points behind node
   12 (EQ, 3.4) */
typedef struct sk_meas {
    double lo[3], hi[3];
    double far;
    double eq;
    int32_t has_head;           /* node 22 is drawn with a mesh */
    uint32_t head_np;
    uint32_t cell;              /* the most drawn points of the tree's rest in one 0.02-unit cell at the skin's scale */
} sk_meas;

static int cmp_u64(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : (x > y ? 1 : 0);
}

static void sk_measure(sa1_context *ctx, const sk_tree *t, double scale, sk_meas *o)
{
    uint32_t p, v, k, total = 0, nk = 0;
    uint64_t *keys = NULL;
    double head[3] = { 0.0, 0.0, 0.0 }, neck[3] = { 0.0, 0.0, 0.0 };
    uint32_t nh = 0;
    memset(o, 0, sizeof *o);
    for (k = 0; k < 3u; k++) {
        o->lo[k] = 1e30;
        o->hi[k] = -1e30;
    }
    for (p = 0; p < t->num_parts; p++) {
        total += t->part_np[p];
    }
    if (total != 0u && total <= SA1_SKIN_DRAWN_POINTS_MAX * 4u) {
        keys = (uint64_t *)sa1_mem_alloc(ctx, sizeof(uint64_t) * total);
    }
    if (t->num_nodes > 22u) {
        neck[0] = t->rest_m[12][3];
        neck[1] = t->rest_m[12][7];
        neck[2] = t->rest_m[12][11];
        o->has_head = t->nodes[22].drawn && t->nodes[22].part != 0xFFFFu && t->part_np[t->nodes[22].part] != 0u;
        o->head_np = o->has_head ? t->part_np[t->nodes[22].part] : 0u;
    }
    for (p = 0; p < t->num_parts; p++) {
        uint32_t node = t->part_node[p];
        const double *m = t->rest_m[node];
        for (v = 0; v < t->part_np[p]; v++) {
            double pt[3], w[3], d;
            pt[0] = rdf(t->part_pts[p] + 12u * v);
            pt[1] = rdf(t->part_pts[p] + 12u * v + 4u);
            pt[2] = rdf(t->part_pts[p] + 12u * v + 8u);
            m34_point(m, pt, w);
            for (k = 0; k < 3u; k++) {
                if (w[k] < o->lo[k]) {
                    o->lo[k] = w[k];
                }
                if (w[k] > o->hi[k]) {
                    o->hi[k] = w[k];
                }
            }
            d = sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
            if (!(d <= o->far)) {
                o->far = isfinite(d) ? d : 1e30;
            }
            if (node == 22u && t->num_nodes > 22u && w[0] > neck[0]) {
                head[0] += w[0];
                head[1] += w[1];
                head[2] += w[2];
                nh++;
            }
            if (keys != NULL && nk < total) {
                int64_t cx = (int64_t)floor(w[0] * scale / SK_CELL), cy = (int64_t)floor(w[1] * scale / SK_CELL), cz = (int64_t)floor(w[2] * scale / SK_CELL);
                keys[nk++] = ((uint64_t)(cx & 0x1FFFFF) << 42) | ((uint64_t)(cy & 0x1FFFFF) << 21) | (uint64_t)(cz & 0x1FFFFF);
            }
        }
    }
    if (nh != 0u) {
        double dx = head[0] / nh - neck[0], dy = head[1] / nh - neck[1], dz = head[2] / nh - neck[2];
        o->eq = atan2(dy, sqrt(dx * dx + dz * dz)) * 180.0 / SK_PI;
    }
    if (keys != NULL && nk != 0u) {
        uint32_t run = 1;
        qsort(keys, nk, sizeof keys[0], cmp_u64);
        o->cell = 1;
        for (k = 1; k < nk; k++) {
            run = keys[k] == keys[k - 1u] ? run + 1u : 1u;
            if (run > o->cell) {
                o->cell = run;
            }
        }
    }
    sa1_mem_free(ctx, keys);
}

/* ---- the load: the base's numbers, the files, the roles (3.4) ------------------------------------------------------------------------------------------ */
typedef struct sk_base {
    const sa1_charset *cs;
    sk_btree bt[SK_BTREES];
    int32_t ball_obj, ball_node, ball_model;
    double ball_rest[12];
    double ball_lo[3], ball_hi[3];
    int32_t has_ball;
    uint32_t head_np;
    double head_lo[3], head_hi[3];
    double height;                  /* the body's drawn rest, Y */
    double eq;                      /* its head rise (3.4) */
    int32_t ring_obj, shoe_obj[2];  /* the worn upgrade objects (beta 1c draws them), -1: not in the charset */
    uint32_t ring_shape, shoe_shape, ring_n, shoe_n;
    double ring_lo[3], ring_hi[3], shoe_lo[3], shoe_hi[3];
} sk_base;

/* model k of the charset at the 3x4 matrix m: bounds */
static void sk_cs_bounds(const sa1_charset *cs, int32_t k, const double m[12], double lo[3], double hi[3])
{
    const sa1_model *md;
    uint32_t v, j;
    if (k < 0 || (uint32_t)k >= cs->models.count) {
        return;
    }
    md = &SA1_VEC(cs->models, sa1_model)[k];
    for (v = 0; md->points != NULL && v < md->num_points; v++) {
        double p[3], w[3];
        p[0] = md->points[3u * v];
        p[1] = md->points[3u * v + 1u];
        p[2] = md->points[3u * v + 2u];
        m34_point(m, p, w);
        for (j = 0; j < 3u; j++) {
            if (w[j] < lo[j]) {
                lo[j] = w[j];
            }
            if (w[j] > hi[j]) {
                hi[j] = w[j];
            }
        }
    }
}

static void sk_bounds_reset(double lo[3], double hi[3])
{
    lo[0] = lo[1] = lo[2] = 1e30;
    hi[0] = hi[1] = hi[2] = -1e30;
}

/* the rest model-space bounds of a charset object's drawn models, its shape and node count */
static sa1_status sk_cs_object(sa1_context *ctx, const sa1_charset *cs, int32_t obj, double lo[3], double hi[3], uint32_t *shape, uint32_t *n, int32_t *node_out,
                               double rest_out[12])
{
    const sa1_object *o;
    sa1_instance inst;
    sa1_status st;
    uint32_t i;
    int32_t par[SK_FILE_NODES_MAX];
    sk_bounds_reset(lo, hi);
    if (obj < 0 || (uint32_t)obj >= cs->objects.count) {
        return SA1_ERR_NOT_FOUND;
    }
    o = &SA1_VEC(cs->objects, sa1_object)[obj];
    if (o->num_nodes == 0u || o->num_nodes > SK_FILE_NODES_MAX) {
        return SA1_ERR_NOT_FOUND;
    }
    memset(&inst, 0, sizeof inst);
    inst.kind = SA1_CHAR_SONIC;
    st = sa1_instance_alloc(ctx, cs, &inst);
    if (st != SA1_OK) {
        return st;
    }
    st = sa1_pose_evaluate(ctx, cs, &inst, obj, -1, 0.0f, SA1_POSE_MODEL_SPACE | SA1_POSE_NO_WELD);
    if (st == SA1_OK) {
        for (i = 0; i < o->num_nodes; i++) {
            double m[12];
            int k;
            par[i] = o->nodes[i].parent;
            for (k = 0; k < 12; k++) {
                m[k] = inst.node_mtx[12u * i + (uint32_t)k];
            }
            if (o->nodes[i].model >= 0) {
                sk_cs_bounds(cs, o->nodes[i].model, m, lo, hi);
                if (node_out != NULL && *node_out < 0) {
                    *node_out = (int32_t)i;
                    if (rest_out != NULL) {
                        memcpy(rest_out, m, sizeof m);
                    }
                }
            }
        }
        if (shape != NULL) {
            *shape = sa1m_shape(par, o->num_nodes);
        }
        if (n != NULL) {
            *n = o->num_nodes;
        }
    }
    sa1_instance_free(ctx, &inst);
    return st;
}

static int32_t sk_cs_object_at(const sa1_charset *cs, uint32_t addr)
{
    uint32_t i;
    for (i = 0; i < cs->objects.count; i++) {
        if ((SA1_VEC(cs->objects, sa1_object)[i].addr & 0x1FFFFFFFu) == (addr & 0x1FFFFFFFu)) {
            return (int32_t)i;
        }
    }
    return -1;
}

static sa1_status sk_base_init(sa1_context *ctx, sk_base *b)
{
    const sa1_charset *cs = &ctx->chars[SA1_CHAR_SONIC];
    sa1_status st;
    uint32_t i;
    memset(b, 0, sizeof *b);
    b->cs = cs;
    b->ball_obj = b->ball_node = b->ball_model = -1;
    b->ring_obj = b->shoe_obj[0] = b->shoe_obj[1] = -1;
    st = sk_btree_init(ctx, cs, cs->main_object, 0, &b->bt[SK_BT_BODY]);
    if (st != SA1_OK) {
        return st;
    }
    if (b->bt[SK_BT_BODY].obj < 0 || b->bt[SK_BT_BODY].n > SA1K_NODES) {
        return sa1_fail(ctx, SA1_ERR_NOT_LOADED, "skin from files: Sonic's body is not loaded");
    }
    if (cs->num_actions > 14u && cs->actions[14].status == SA1_ACTION_OK && cs->actions[14].object != cs->main_object &&
        cs->actions[14].object >= 0 && (uint32_t)cs->actions[14].object < cs->objects.count &&
        SA1_VEC(cs->objects, sa1_object)[cs->actions[14].object].num_nodes == b->bt[SK_BT_BODY].n + 1u) {
        st = sk_btree_init(ctx, cs, cs->actions[14].object, 1, &b->bt[SK_BT_CURLED]);
        if (st != SA1_OK) {
            return st;
        }
    } else {
        b->bt[SK_BT_CURLED].obj = -1;
    }
    /* the ball: row 32's object, its one model */
    if (cs->num_actions > 32u && cs->actions[32].status == SA1_ACTION_OK) {
        b->ball_obj = cs->actions[32].object;
        if (sk_cs_object(ctx, cs, b->ball_obj, b->ball_lo, b->ball_hi, NULL, NULL, &b->ball_node, b->ball_rest) == SA1_OK && b->ball_node >= 0) {
            b->has_ball = 1;
            b->ball_model = SA1_VEC(cs->objects, sa1_object)[b->ball_obj].nodes[b->ball_node].model;
        }
    }
    /* the body's head (node 22), its rest height, its head rise */
    {
        const sk_btree *bt = &b->bt[SK_BT_BODY];
        double lo[3], hi[3];
        sa1_instance inst;
        sk_bounds_reset(lo, hi);
        sk_bounds_reset(b->head_lo, b->head_hi);
        memset(&inst, 0, sizeof inst);
        inst.kind = SA1_CHAR_SONIC;
        st = sa1_instance_alloc(ctx, cs, &inst);
        if (st != SA1_OK) {
            return st;
        }
        st = sa1_pose_evaluate(ctx, cs, &inst, bt->obj, -1, 0.0f, SA1_POSE_MODEL_SPACE | SA1_POSE_NO_WELD);
        if (st == SA1_OK) {
            double head[3] = { 0.0, 0.0, 0.0 }, neck[3] = { 0.0, 0.0, 0.0 };
            uint32_t nh = 0;
            if (bt->n > 22u) {
                neck[0] = inst.node_mtx[12u * 12u + 3u];
                neck[1] = inst.node_mtx[12u * 12u + 7u];
                neck[2] = inst.node_mtx[12u * 12u + 11u];
            }
            for (i = 0; i < bt->n; i++) {
                double m[12];
                int k;
                const sa1_node *nd = &SA1_VEC(cs->objects, sa1_object)[bt->obj].nodes[i];
                if (bt->model[i] < 0 || !nd->drawn) {
                    continue;
                }
                for (k = 0; k < 12; k++) {
                    m[k] = inst.node_mtx[12u * i + (uint32_t)k];
                }
                sk_cs_bounds(cs, bt->model[i], m, lo, hi);
                if (i == 22u) {
                    const sa1_model *md = &SA1_VEC(cs->models, sa1_model)[bt->model[i]];
                    uint32_t v;
                    b->head_np = md->num_points;
                    sk_cs_bounds(cs, bt->model[i], m, b->head_lo, b->head_hi);
                    for (v = 0; md->points != NULL && v < md->num_points; v++) {
                        double p[3], w[3];
                        p[0] = md->points[3u * v];
                        p[1] = md->points[3u * v + 1u];
                        p[2] = md->points[3u * v + 2u];
                        m34_point(m, p, w);
                        if (w[0] > neck[0]) {
                            head[0] += w[0];
                            head[1] += w[1];
                            head[2] += w[2];
                            nh++;
                        }
                    }
                }
            }
            b->height = hi[1] > lo[1] ? hi[1] - lo[1] : 0.0;
            if (nh != 0u) {
                double dx = head[0] / nh - neck[0], dy = head[1] / nh - neck[1], dz = head[2] / nh - neck[2];
                b->eq = atan2(dy, sqrt(dx * dx + dz * dz)) * 180.0 / SK_PI;
            }
        }
        sa1_instance_free(ctx, &inst);
        if (st != SA1_OK) {
            return st;
        }
    }
    /* the worn ring and shoes the game swaps in (SonicMain's three links, code_8C0A77BC.c:948-960: 8C1E12AC, 8C1E0EB0, 8C1E0550), when the charset holds them */
    b->ring_obj = sk_cs_object_at(cs, 0x8C1E12ACu);
    b->shoe_obj[0] = sk_cs_object_at(cs, 0x8C1E0EB0u);
    b->shoe_obj[1] = sk_cs_object_at(cs, 0x8C1E0550u);
    if (b->ring_obj >= 0 && sk_cs_object(ctx, cs, b->ring_obj, b->ring_lo, b->ring_hi, &b->ring_shape, &b->ring_n, NULL, NULL) != SA1_OK) {
        b->ring_obj = -1;
    }
    if (b->shoe_obj[0] >= 0 && sk_cs_object(ctx, cs, b->shoe_obj[0], b->shoe_lo, b->shoe_hi, &b->shoe_shape, &b->shoe_n, NULL, NULL) != SA1_OK) {
        b->shoe_obj[0] = -1;
    }
    return SA1_OK;
}

static int sk_within(const double alo[3], const double ahi[3], const double blo[3], const double bhi[3], double fit)
{
    int k;
    for (k = 0; k < 3; k++) {
        double a = ahi[k] - alo[k], c = bhi[k] - blo[k];
        if (!(a >= 0.0) || !(c > 0.0) || fabs(a - c) > fit * c) {
            return 0;
        }
    }
    return 1;
}

/* one handed file at the load */
typedef struct sk_fwork {
    sa1m_file *m;                   /* NULL: refused (or not parsed) */
    sk_tree t;
    int32_t have_t;
    sk_meas ms;
    uint32_t parts, points, tris, tex;
    uint32_t role, told;
    int32_t agrees;
    uint32_t va, vo, vx;            /* votes: items naming its root as an animation's object, as an object, anything else of it */
    int32_t kept, tree;             /* kept as SK_TREE_* */
    int32_t xt;                     /* 1.0.0-beta2: kept as the extra tree SK_XT_*, -1: not */
    uint32_t xoff;                  /* ... its image's offset in sk_file.block */
} sk_fwork;

/* the votes' order of two files of one class (more first), then the host's order */
static int sk_votes_before(const sk_fwork *a, uint32_t ia, const sk_fwork *b, uint32_t ib)
{
    if (a->va != b->va) {
        return a->va > b->va;
    }
    if (a->vo != b->vo) {
        return a->vo > b->vo;
    }
    if (a->vx != b->vx) {
        return a->vx > b->vx;
    }
    return ia < ib;
}

static int sk_has_votes(const sk_fwork *a)
{
    return a->va != 0u || a->vo != 0u || a->vx != 0u;
}

/* the first refusal of a skin: its fault and reason (sa1_last_error's words) */
static sa1_status sk_refuse(sa1_context *ctx, sa1_skin_report *rep, uint32_t fault, sa1_status st)
{
    if (rep != NULL && rep->fault == SA1_SKIN_FAULT_NONE) {
        rep->fault = fault;
        snprintf(rep->reason, sizeof rep->reason, "%s", sa1_last_error(ctx));
    }
    return st;
}

/* [RS2.7] the cell cap: parts in node order; a part whose points would take a 0.02-unit cell of the tree's rest (at the skin's scale) past SA1_SKIN_CELL_POINTS_MAX is
   not drawn. Returns the most points in one cell of what is drawn */
static uint32_t sk_cell_cap(sa1_context *ctx, sk_tree *t, double scale, const char *name, uint32_t *dropped)
{
    uint64_t *acc = NULL, *nacc = NULL, *pk = NULL;
    uint32_t *accn = NULL, *naccn = NULL, nacc_n = 0, acc_n = 0, total = 0, p, v, best = 0;
    char nb[SA1M_NAME_LOG + 8];
    *dropped = 0;
    for (p = 0; p < t->num_parts; p++) {
        total += t->part_np[p];
    }
    if (total == 0u) {
        return 0;
    }
    acc = (uint64_t *)sa1_mem_alloc(ctx, sizeof(uint64_t) * total);
    nacc = (uint64_t *)sa1_mem_alloc(ctx, sizeof(uint64_t) * total);
    accn = (uint32_t *)sa1_mem_alloc(ctx, sizeof(uint32_t) * total);
    naccn = (uint32_t *)sa1_mem_alloc(ctx, sizeof(uint32_t) * total);
    pk = (uint64_t *)sa1_mem_alloc(ctx, sizeof(uint64_t) * total);
    if (acc == NULL || nacc == NULL || accn == NULL || naccn == NULL || pk == NULL) {
        goto done;
    }
    for (p = 0; p < t->num_parts; p++) {
        const double *m = t->rest_m[t->part_node[p]];
        uint32_t n = t->part_np[p], i = 0, j = 0, ok = 1, q;
        for (v = 0; v < n; v++) {
            double pt[3], w[3];
            int64_t cx, cy, cz;
            pt[0] = rdf(t->part_pts[p] + 12u * v);
            pt[1] = rdf(t->part_pts[p] + 12u * v + 4u);
            pt[2] = rdf(t->part_pts[p] + 12u * v + 8u);
            m34_point(m, pt, w);
            cx = (int64_t)floor(w[0] * scale / SK_CELL);
            cy = (int64_t)floor(w[1] * scale / SK_CELL);
            cz = (int64_t)floor(w[2] * scale / SK_CELL);
            pk[v] = ((uint64_t)(cx & 0x1FFFFF) << 42) | ((uint64_t)(cy & 0x1FFFFF) << 21) | (uint64_t)(cz & 0x1FFFFF);
        }
        qsort(pk, n, sizeof pk[0], cmp_u64);
        /* merge-check against what is accepted */
        nacc_n = 0;
        q = 0;
        while (q < n || i < acc_n) {
            uint64_t key;
            uint32_t cnt = 0;
            if (q < n && (i >= acc_n || pk[q] <= acc[i])) {
                key = pk[q];
            } else {
                key = acc[i];
            }
            while (q < n && pk[q] == key) {
                cnt++;
                q++;
            }
            while (i < acc_n && acc[i] == key) {
                cnt += accn[i];
                i++;
            }
            if (cnt > SA1_SKIN_CELL_POINTS_MAX) {
                ok = 0;
                break;
            }
            nacc[nacc_n] = key;
            naccn[nacc_n++] = cnt;
        }
        if (!ok) {
            sk_node *nd = &t->nodes[t->part_node[p]];
            nd->drawn = 0;
            nd->why = SK_NODE_CELL;
            (*dropped)++;
            sa1_log(ctx, SA1_LOG_WARN, "skin model %s: node %u is not drawn: more than %u of its tree's points in one 0.02-unit cell", sk_name(name, nb, sizeof nb),
                    (unsigned)t->part_node[p], (unsigned)SA1_SKIN_CELL_POINTS_MAX);
            continue;
        }
        for (j = 0; j < nacc_n; j++) {
            acc[j] = nacc[j];
            accn[j] = naccn[j];
        }
        acc_n = nacc_n;
    }
    for (v = 0; v < acc_n; v++) {
        if (accn[v] > best) {
            best = accn[v];
        }
    }
done:
    sa1_mem_free(ctx, acc);
    sa1_mem_free(ctx, nacc);
    sa1_mem_free(ctx, accn);
    sa1_mem_free(ctx, naccn);
    sa1_mem_free(ctx, pk);
    return best;
}

/* the drawn parts again after a node was left out */
static void sk_tree_reparts(sk_tree *t)
{
    uint32_t p, n = 0;
    for (p = 0; p < t->num_parts; p++) {
        uint32_t node = t->part_node[p];
        if (!t->nodes[node].drawn) {
            t->nodes[node].part = 0xFFFFu;
            continue;
        }
        t->part_node[n] = (uint16_t)node;
        t->part_pts[n] = t->part_pts[p];
        t->part_nrm[n] = t->part_nrm[p];
        t->part_np[n] = t->part_np[p];
        t->nodes[node].part = (uint16_t)n;
        n++;
    }
    t->num_parts = n;
}

/* the glow shells of a tree's parts (sa1_skin.c's s_glow_build's method: a third, two thirds and all of glow_inflate along the vertex normals) */
static sa1_status sk_glow_build(sa1_context *ctx, sk_tree *t, double inflate, double scale)
{
    enum { SHELLS = 3 };
    uint32_t p, total = 0, off = 0, max_mat = 1;
    uint8_t *mats;
    if (t->num_parts == 0u) {
        return SA1_OK;
    }
    for (p = 0; p < t->num_parts; p++) {
        total += 12u * t->part_np[p] * (SHELLS + 1u);
    }
    t->glow_pts = (const uint8_t **)sa1_mem_alloc(ctx, sizeof(uint8_t *) * t->num_parts);
    t->glow_nrm = (const uint8_t **)sa1_mem_alloc(ctx, sizeof(uint8_t *) * t->num_parts);
    max_mat = 256u;                 /* SA1M_MAX_MODEL_MATS: a part never asks for more */
    t->glow_bytes = total + 20u * max_mat;
    t->glow = (uint8_t *)sa1_mem_alloc(ctx, t->glow_bytes);
    if (t->glow_pts == NULL || t->glow_nrm == NULL || t->glow == NULL) {
        return SA1_ERR_OUT_OF_MEMORY;
    }
    /* the aura's material as the disc's S_MOT has it: diffuse FF000000, attr 26182400 (ONE / ONE, unlit, no texture), as sa1_skin.c's */
    mats = t->glow + total;
    for (p = 0; p < max_mat; p++) {
        memset(mats + 20u * p, 0, 20u);
        mats[20u * p + 3u] = 0xFFu;
        mats[20u * p + 17u] = 0x24u;
        mats[20u * p + 18u] = 0x18u;
        mats[20u * p + 19u] = 0x26u;
    }
    t->glow_mats = mats;
    for (p = 0; p < t->num_parts; p++) {
        uint32_t np = t->part_np[p], v, k;
        uint8_t *out = t->glow + off, *nout = out + 12u * np * SHELLS;
        double mid[3] = { 0.0, 0.0, 0.0 };
        off += 12u * np * (SHELLS + 1u);
        t->glow_pts[p] = out;
        t->glow_nrm[p] = nout;
        for (v = 0; v < np; v++) {
            for (k = 0; k < 3u; k++) {
                mid[k] += rdf(t->part_pts[p] + 12u * v + 4u * k) / (double)np;
            }
        }
        for (v = 0; v < np; v++) {
            double pt[3], n[3], l;
            int shell;
            for (k = 0; k < 3u; k++) {
                pt[k] = rdf(t->part_pts[p] + 12u * v + 4u * k);
                n[k] = t->part_nrm[p] != NULL ? rdf(t->part_nrm[p] + 12u * v + 4u * k) : 0.0;
            }
            l = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (!(l > 1e-6)) {
                for (k = 0; k < 3u; k++) {
                    n[k] = pt[k] - mid[k];
                }
                l = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                if (!(l > 1e-6)) {
                    n[0] = 0.0;
                    n[1] = 1.0;
                    n[2] = 0.0;
                    l = 1.0;
                }
            }
            for (k = 0; k < 3u; k++) {
                float f = (float)(n[k] / l);
                memcpy(nout + 12u * v + 4u * k, &f, 4);
            }
            for (shell = 0; shell < SHELLS; shell++) {
                double o = inflate * (double)(shell + 1) / (double)SHELLS / scale;
                for (k = 0; k < 3u; k++) {
                    float f = (float)(pt[k] + o * n[k] / l);
                    memcpy(out + 12u * np * (uint32_t)shell + 12u * v + 4u * k, &f, 4);
                }
            }
        }
    }
    return SA1_OK;
}

/* the emit's reader (the parts in the skin's block, at its window); also the stitch's triangles' reader (1.0.0-beta1b2) */
typedef struct sk_emit {
    const sk_file *f;
    uint32_t set;
} sk_emit;

static const uint8_t *sk_read(void *user, uint32_t g, uint32_t n)
{
    const sk_emit *e = (const sk_emit *)user;
    uint32_t a = g & 0x1FFFFFFFu, off;
    if (a < e->f->base) {
        return NULL;
    }
    off = a - e->f->base;
    if (off > e->f->block_size || n > e->f->block_size - off) {
        return NULL;
    }
    return e->f->block + off;
}

/* 1.0.0-beta1b2 (lane jit-plant; jit-weld's CONTRACT.md 1): the BODY's widened stitch inputs. The game's own weld entries of the base body (cs->welds of
   bt's object, types 1-3, both nodes in the tree) with each pair's rest distance on the base's own models (base_dist; -1: that pair never fits); the parts'
   triangles as point indices (sk_stitch_tris, the emitter's rules). *welds / *dist / *tri / *ntri are sa1_mem arrays the caller frees after sk_stitch_build */
static sa1_status sk_stitch_inputs(sa1_context *ctx, const sk_file *f, const sk_tree *t, const sk_btree *bt, const sa1_charset *cs, sk_stitch_weld **welds_out,
                                   uint32_t *nwelds_out, float **dist_out, uint32_t ***tri_out, uint32_t **ntri_out)
{
    sk_stitch_weld *welds = NULL;
    float *dist = NULL;
    uint32_t **tri = NULL, *ntri = NULL, i, p, nw = 0, npairs = 0, used = 0;
    sk_emit e;
    *welds_out = NULL;
    *nwelds_out = 0;
    *dist_out = NULL;
    *tri_out = NULL;
    *ntri_out = NULL;
    for (i = 0; bt->obj >= 0 && cs->welds != NULL && i < cs->num_welds; i++) {
        const sa1_weld *w = &cs->welds[i];
        if (w->object == bt->obj && w->type >= 1u && w->type <= 3u && w->src_node >= 0 && w->dst_node >= 0 && (uint32_t)w->src_node < t->num_nodes &&
            (uint32_t)w->dst_node < t->num_nodes && w->num_pairs != 0u && w->pairs != NULL) {
            nw++;
            npairs += w->num_pairs;
        }
    }
    if (nw != 0u) {
        welds = (sk_stitch_weld *)sa1_mem_array(ctx, nw, sizeof *welds);
        dist = (float *)sa1_mem_array(ctx, npairs, sizeof *dist);
        if (welds == NULL || dist == NULL) {
            sa1_mem_free(ctx, welds);
            sa1_mem_free(ctx, dist);
            return SA1_ERR_OUT_OF_MEMORY;
        }
        nw = 0;
        for (i = 0; i < cs->num_welds; i++) {
            const sa1_weld *w = &cs->welds[i];
            sk_stitch_weld *o;
            const sa1_model *ms = NULL, *md = NULL;
            uint32_t k;
            if (!(w->object == bt->obj && w->type >= 1u && w->type <= 3u && w->src_node >= 0 && w->dst_node >= 0 && (uint32_t)w->src_node < t->num_nodes &&
                  (uint32_t)w->dst_node < t->num_nodes && w->num_pairs != 0u && w->pairs != NULL)) {
                continue;
            }
            o = &welds[nw++];
            o->src_node = (uint16_t)w->src_node;
            o->dst_node = (uint16_t)w->dst_node;
            o->type = w->type;
            o->num_pairs = w->num_pairs;
            o->pairs = (const uint16_t (*)[2])w->pairs;
            o->base_dist = dist + used;
            if ((uint32_t)w->src_node < bt->n && bt->model[w->src_node] >= 0) {
                ms = &SA1_VEC(cs->models, sa1_model)[bt->model[w->src_node]];
            }
            if ((uint32_t)w->dst_node < bt->n && bt->model[w->dst_node] >= 0) {
                md = &SA1_VEC(cs->models, sa1_model)[bt->model[w->dst_node]];
            }
            for (k = 0; k < w->num_pairs; k++) {
                uint32_t a = w->pairs[2u * k], b = w->pairs[2u * k + 1u], j;
                double ps[3], pd[3], dd = 0.0;
                if (ms == NULL || md == NULL || ms->points == NULL || md->points == NULL || a >= ms->num_points || b >= md->num_points) {
                    dist[used + k] = -1.0f;
                    continue;
                }
                for (j = 0; j < 3u; j++) {
                    const double *rs = bt->rest_r[w->src_node] + 3u * j, *rd = bt->rest_r[w->dst_node] + 3u * j;
                    ps[j] = rs[0] * ms->points[3u * a] + rs[1] * ms->points[3u * a + 1u] + rs[2] * ms->points[3u * a + 2u] + bt->rest_t[w->src_node][j];
                    pd[j] = rd[0] * md->points[3u * b] + rd[1] * md->points[3u * b + 1u] + rd[2] * md->points[3u * b + 2u] + bt->rest_t[w->dst_node][j];
                    dd += (ps[j] - pd[j]) * (ps[j] - pd[j]);
                }
                dist[used + k] = (float)sqrt(dd);
            }
            used += w->num_pairs;
        }
    }
    tri = (uint32_t **)sa1_mem_array(ctx, t->num_parts, sizeof *tri);
    ntri = (uint32_t *)sa1_mem_array(ctx, t->num_parts, sizeof *ntri);
    if (tri == NULL || ntri == NULL) {
        sa1_mem_free(ctx, tri);
        sa1_mem_free(ctx, ntri);
        sa1_mem_free(ctx, welds);
        sa1_mem_free(ctx, dist);
        return SA1_ERR_OUT_OF_MEMORY;
    }
    e.f = f;
    e.set = SA1_SKIN_SET_BASE;
    for (p = 0; p < t->num_parts; p++) {
        sa1_status st = sk_stitch_tris(ctx, sk_read, &e, t->nodes[t->part_node[p]].model, t->part_np[p], &tri[p], &ntri[p]);
        if (st == SA1_ERR_OUT_OF_MEMORY) {
            for (i = 0; i < p; i++) {
                sa1_mem_free(ctx, tri[i]);
            }
            sa1_mem_free(ctx, tri);
            sa1_mem_free(ctx, ntri);
            sa1_mem_free(ctx, welds);
            sa1_mem_free(ctx, dist);
            return st;
        }
        if (st != SA1_OK) {
            tri[p] = NULL;          /* a meshset the reader cannot reach: no open edge known on that part (no near meet, no rim there) */
            ntri[p] = 0u;
        }
    }
    *welds_out = welds;
    *nwelds_out = nw;
    *dist_out = dist;
    *tri_out = tri;
    *ntri_out = ntri;
    return SA1_OK;
}

/* the stitch's tables of a tree (its parts) and of its shells. 1.0.0-beta1b2: the BODY (which SK_TREE_BODY) also gets its parts' triangles and the base's own weld
   list (FW0-FW2, only at the joints the game welds); the CURLED file the exact rule only */
static sa1_status sk_stitch_tree(sa1_context *ctx, const sk_file *f, sk_tree *t, uint32_t which, const sa1_charset *cs, const char *name)
{
    uint32_t p, s, nwelds = 0, **tri = NULL, *ntri = NULL;
    sk_stitch_weld *welds = NULL;
    float *dist = NULL;
    sa1_status st;
    if (t->num_parts == 0u) {
        return SA1_OK;
    }
    t->st_parent = (int16_t *)sa1_mem_alloc(ctx, sizeof(int16_t) * t->num_nodes);
    t->st_rest = (double (*)[12])sa1_mem_alloc(ctx, sizeof(double) * 12u * t->num_parts);
    if (t->st_parent == NULL || t->st_rest == NULL) {
        return SA1_ERR_OUT_OF_MEMORY;
    }
    for (p = 0; p < t->num_nodes; p++) {
        t->st_parent[p] = (int16_t)t->nodes[p].parent;
    }
    for (p = 0; p < t->num_parts; p++) {
        memcpy(t->st_rest[p], t->rest_m[t->part_node[p]], sizeof t->st_rest[p]);
    }
    memset(&t->st_in, 0, sizeof t->st_in);
    t->st_in.name = name;
    t->st_in.num_nodes = t->num_nodes;
    t->st_in.parent = t->st_parent;
    t->st_in.num_parts = t->num_parts;
    t->st_in.part_node = t->part_node;
    t->st_in.rest = (const double (*)[12])t->st_rest;
    t->st_in.pts = t->part_pts;
    t->st_in.nrm = t->part_nrm;
    t->st_in.np = t->part_np;
    if (which == SK_TREE_BODY && f->bt[SK_BT_BODY].obj >= 0) {
        st = sk_stitch_inputs(ctx, f, t, &f->bt[SK_BT_BODY], cs, &welds, &nwelds, &dist, &tri, &ntri);
        if (st != SA1_OK) {
            return st;
        }
        t->st_in.tri = (const uint32_t *const *)tri;
        t->st_in.ntri = ntri;
        t->st_in.welds = welds;
        t->st_in.num_welds = nwelds;
        /* joints NULL: the distinct node pairs of the welds (CONTRACT.md 1) */
    }
    st = sk_stitch_build(ctx, &t->st_in, &t->st);
    for (p = 0; tri != NULL && p < t->num_parts; p++) {
        sa1_mem_free(ctx, tri[p]);
    }
    sa1_mem_free(ctx, tri);
    sa1_mem_free(ctx, ntri);
    sa1_mem_free(ctx, welds);
    sa1_mem_free(ctx, dist);
    t->st_in.tri = NULL;
    t->st_in.ntri = NULL;
    t->st_in.welds = NULL;
    t->st_in.num_welds = 0u;
    if (st != SA1_OK) {
        return st;
    }
    t->st_ok = sk_stitch_active(&t->st);     /* 1.0.0-beta1b2: a tree with rims and no group is stitched too (CONTRACT.md 2) */
    if (t->glow != NULL) {
        t->st_glow_pts = (const uint8_t **)sa1_mem_alloc(ctx, sizeof(uint8_t *) * 3u * t->num_parts);
        if (t->st_glow_pts == NULL) {
            return SA1_ERR_OUT_OF_MEMORY;
        }
        for (s = 0; s < 3u; s++) {
            for (p = 0; p < t->num_parts; p++) {
                t->st_glow_pts[s * t->num_parts + p] = t->glow_pts[p] + 12u * t->part_np[p] * s;
            }
            t->st_glow[s] = t->st_in;
            t->st_glow[s].pts = t->st_glow_pts + s * t->num_parts;
            t->st_glow[s].nrm = t->glow_nrm;
        }
    }
    return SA1_OK;
}

static const char *const k_role_word[SA1_SKIN_ROLES] = { "body", "curled", "ball", "ring", "shoes", "super body", "super ball", "head", "aura", "ring pickup",
                                                          "shoes pickup", "other" };

void sk_file_free(sa1_context *ctx, sk_file *f)
{
    uint32_t i;
    if (f == NULL) {
        return;
    }
    for (i = 0; i < SK_TREES; i++) {
        sk_tree_free(ctx, &f->tree[i]);
    }
    /* 1.0.0-beta2: the two lanes' load answers, then the extra trees */
    if (f->sx != NULL) {
        sk_super_free(ctx, f->sx);
    }
    if (f->px != NULL) {
        sk_parts_free(ctx, f->px);
    }
    for (i = 0; i < SK_XTREES; i++) {
        sk_tree_free(ctx, &f->xtree[i]);
    }
    sa1k_pics_free(ctx, f->pics);
    sa1_mem_free(ctx, f->block);
    sa1_mem_free(ctx, f);
}

/* the host's description, before any file is parsed (fault HOST, or FILES for the files' ceilings) */
static sa1_status sk_validate(sa1_context *ctx, const sa1_skin_desc *d, sa1_skin_report *rep)
{
    const sa1_skin_file_desc *fd = d->file;
    uint64_t total = 0;
    uint32_t k;
    if (fd->struct_size < offsetof(sa1_skin_file_desc, pic_max) + sizeof fd->pic_max) {
        return sk_refuse(ctx, rep, SA1_SKIN_FAULT_HOST, sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin from files: sa1_skin_file_desc is not whole"));
    }
    if (d->struct_size < offsetof(sa1_skin_desc, id) + sizeof d->id || d->id == NULL || d->id[0] == '\0' || strlen(d->id) > SA1_SKIN_ID_MAX) {
        return sk_refuse(ctx, rep, SA1_SKIN_FAULT_HOST, sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin from files: an id of 1 to %u bytes is required",
                                                                   (unsigned)SA1_SKIN_ID_MAX));
    }
    if (d->struct_size >= offsetof(sa1_skin_desc, base_kind) + sizeof d->base_kind && d->base_kind != SA1_CHAR_SONIC) {
        return sk_refuse(ctx, rep, SA1_SKIN_FAULT_HOST, sa1_fail(ctx, SA1_ERR_UNSUPPORTED, "skin %s: base_kind %d: only Sonic can wear a skin in this version",
                                                                   d->id, (int)d->base_kind));
    }
    if (!(d->scale >= 0.0f) || !isfinite(d->scale) || d->scale > 100.0f) {
        return sk_refuse(ctx, rep, SA1_SKIN_FAULT_HOST, sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin %s: scale is not 0 to 100", d->id));
    }
    if (d->struct_size >= offsetof(sa1_skin_desc, glow_inflate) + sizeof d->glow_inflate) {
        for (k = 0; k < 3u; k++) {
            if (!(d->glow_rgb[k] >= 0.0f && d->glow_rgb[k] <= 1.0f)) {
                return sk_refuse(ctx, rep, SA1_SKIN_FAULT_HOST, sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin %s: glow_rgb is not 0 to 1", d->id));
            }
        }
        if (!(d->glow_inflate >= 0.0f && d->glow_inflate <= 2.0f)) {
            return sk_refuse(ctx, rep, SA1_SKIN_FAULT_HOST, sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin %s: glow_inflate is not 0 to 2", d->id));
        }
    }
    if (d->struct_size >= offsetof(sa1_skin_desc, trail_rgb) + sizeof d->trail_rgb) {
        for (k = 0; k < 3u; k++) {
            if (!(d->trail_rgb[k] >= 0.0f && d->trail_rgb[k] <= 1.0f)) {
                return sk_refuse(ctx, rep, SA1_SKIN_FAULT_HOST, sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin %s: trail_rgb is not 0 to 1", d->id));
            }
        }
    }
    if (fd->num_files > SA1_SKIN_FILE_MAX_FILES) {
        return sk_refuse(ctx, rep, SA1_SKIN_FAULT_FILES, sa1_fail(ctx, SA1_ERR_LIMIT, "skin %s: %u model files; %u are read", d->id, (unsigned)fd->num_files,
                                                                    (unsigned)SA1_SKIN_FILE_MAX_FILES));
    }
    if (fd->num_files != 0u && fd->files == NULL) {
        return sk_refuse(ctx, rep, SA1_SKIN_FAULT_HOST, sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin %s: no files array", d->id));
    }
    for (k = 0; k < fd->num_files; k++) {
        const sa1_skin_file *sf = &fd->files[k];
        if ((sf->bytes == NULL && sf->size != 0u) || (sf->name != NULL && strlen(sf->name) > SA1_SKIN_NAME_MAX)) {
            return sk_refuse(ctx, rep, SA1_SKIN_FAULT_HOST, sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin %s: file %u: no bytes, or a name over %u bytes", d->id,
                                                                       (unsigned)k, (unsigned)SA1_SKIN_NAME_MAX));
        }
        if (sf->role != SA1_SKIN_ROLE_AUTO && sf->role >= SA1_SKIN_ROLES) {
            return sk_refuse(ctx, rep, SA1_SKIN_FAULT_HOST, sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin %s: file %u: role %u", d->id, (unsigned)k,
                                                                       (unsigned)sf->role));
        }
        total += sf->size;
    }
    if (total > SA1_SKIN_FILE_MAX_TOTAL) {
        return sk_refuse(ctx, rep, SA1_SKIN_FAULT_FILES, sa1_fail(ctx, SA1_ERR_LIMIT, "skin %s: its model files are %llu bytes; %u are read", d->id,
                                                                    (unsigned long long)total, (unsigned)SA1_SKIN_FILE_MAX_TOTAL));
    }
    if (fd->num_items > SA1_SKIN_ITEMS_MAX || (fd->num_items != 0u && fd->items == NULL)) {
        return sk_refuse(ctx, rep, SA1_SKIN_FAULT_HOST, sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin %s: %u items; at most %u, with an array", d->id,
                                                                   (unsigned)fd->num_items, (unsigned)SA1_SKIN_ITEMS_MAX));
    }
    if (sa1k_pics_validate(ctx, fd) != SA1_OK) {
        return sk_refuse(ctx, rep, SA1_SKIN_FAULT_HOST, SA1_ERR_INVALID_ARGUMENT);
    }
    return SA1_OK;
}

/* a one-node file with one drawn mesh: its rest bounds (at the file's own rest) */
static int sk_one_mesh(const sk_fwork *w)
{
    return w->m != NULL && w->m->num_nodes == 1u && w->have_t && w->t.num_parts == 1u;
}

static int sk_is_ball(const sk_base *b, const sk_fwork *w)
{
    double ext[3], mx = 0.0, mn = 1e30;
    int k;
    if (!b->has_ball || !sk_one_mesh(w) || !sk_within(w->ms.lo, w->ms.hi, b->ball_lo, b->ball_hi, SK_FIT)) {
        return 0;
    }
    for (k = 0; k < 3; k++) {
        ext[k] = w->ms.hi[k] - w->ms.lo[k];
        if (ext[k] > mx) {
            mx = ext[k];
        }
        if (ext[k] < mn) {
            mn = ext[k];
        }
    }
    return mn >= SK_ROUND * mx;
}

/* 3.4: one pass per test over every file still unclassed, in the host's order */
static void sk_roles(sa1_context *ctx, const sk_base *b, sk_fwork *w, uint32_t n, const char *ident, const sa1_skin_file_desc *fd)
{
    uint32_t i, cand[SA1_SKIN_FILE_MAX_FILES], nc = 0, body = 0xFFFFFFFFu, sup = 0xFFFFFFFFu, balls[SA1_SKIN_FILE_MAX_FILES], nb = 0;
    const sk_btree *bb = &b->bt[SK_BT_BODY], *bc = &b->bt[SK_BT_CURLED];
    for (i = 0; i < n; i++) {
        w[i].role = w[i].m != NULL ? SA1_SKIN_ROLE_OTHER : SA1_SKIN_ROLE_REFUSED;
        w[i].told = SA1_SKIN_TOLD_MEASURE;
        w[i].agrees = -1;
    }
    /* 1: body-shaped */
    for (i = 0; i < n; i++) {
        if (w[i].m == NULL || w[i].m->num_nodes != bb->n || w[i].m->shape != bb->shape) {
            continue;
        }
        if (w[i].parts >= SK_MIN_MESHED && 2u * w[i].tex >= w[i].tris) {
            if (nc < SA1_SKIN_FILE_MAX_FILES) {
                cand[nc++] = i;
            }
        } else if (w[i].parts != 0u && w[i].tex == 0u && w[i].parts < SK_MIN_MESHED) {
            w[i].role = SA1_SKIN_ROLE_AURA;
        }
    }
    if (nc == 1u) {
        body = cand[0];
    } else if (nc >= 2u) {
        uint32_t lo = cand[0], hi = cand[0], heads = 1, k, told = SA1_SKIN_TOLD_MEASURE;
        for (k = 0; k < nc; k++) {
            heads = heads && w[cand[k]].ms.has_head;
        }
        if (heads) {
            for (k = 1; k < nc; k++) {
                if (w[cand[k]].ms.eq < w[lo].ms.eq) {
                    lo = cand[k];
                }
                if (w[cand[k]].ms.eq > w[hi].ms.eq) {
                    hi = cand[k];
                }
            }
            if (w[hi].ms.eq - w[lo].ms.eq >= SK_EQ_GAP) {
                body = lo;
                sup = hi;
            }
        } else {
            /* a candidate with no mesh at node 22: the rest height (BODY the nearest the base's, SUPER_BODY at least 4 % taller) */
            double best = 1e30;
            for (k = 0; k < nc; k++) {
                double h = w[cand[k]].ms.hi[1] - w[cand[k]].ms.lo[1], dd = fabs(h - b->height);
                if (dd < best) {
                    best = dd;
                    lo = cand[k];
                }
            }
            for (k = 0; k < nc; k++) {
                double h = w[cand[k]].ms.hi[1] - w[cand[k]].ms.lo[1], hb = w[lo].ms.hi[1] - w[lo].ms.lo[1];
                if (cand[k] != lo && h >= 1.04 * hb && (sup == 0xFFFFFFFFu || h > w[sup].ms.hi[1] - w[sup].ms.lo[1])) {
                    sup = cand[k];
                }
            }
            body = lo;
            if (sup == 0xFFFFFFFFu) {
                body = 0xFFFFFFFFu;     /* the measure cannot tell */
            }
        }
        if (body == 0xFFFFFFFFu) {
            /* the votes (a Mod Loader data INI), then the host's order */
            uint32_t a = cand[0], c = cand[1];
            int votes = 0;
            for (k = 0; k < nc; k++) {
                votes |= sk_has_votes(&w[cand[k]]);
            }
            for (k = 1; k < nc; k++) {
                if (sk_votes_before(&w[cand[k]], cand[k], &w[a], a)) {
                    a = cand[k];
                }
            }
            for (k = 0; k < nc; k++) {
                if (cand[k] != a && (c == a || sk_votes_before(&w[cand[k]], cand[k], &w[c], c))) {
                    c = cand[k];
                }
            }
            body = a;
            sup = c;
            told = votes ? SA1_SKIN_TOLD_HOST : SA1_SKIN_TOLD_ORDER;
        }
        for (k = 0; k < nc; k++) {
            if (cand[k] != body && cand[k] != sup) {
                w[cand[k]].role = SA1_SKIN_ROLE_OTHER;
                sa1_log(ctx, SA1_LOG_INFO, "skin %s: file %u has Sonic's skeleton too (a third body): listed, not drawn", ident, (unsigned)cand[k]);
            }
        }
        if (sup != 0xFFFFFFFFu) {
            w[sup].role = SA1_SKIN_ROLE_SUPER_BODY;
            w[sup].told = told;
        }
        w[body].told = told;
        /* told_agrees: the measure against the votes, where both speak */
        if (told == SA1_SKIN_TOLD_MEASURE && sup != 0xFFFFFFFFu && (sk_has_votes(&w[body]) || sk_has_votes(&w[sup]))) {
            int ag = sk_votes_before(&w[body], body, &w[sup], sup);
            w[body].agrees = w[sup].agrees = ag;
        }
    }
    if (body != 0xFFFFFFFFu) {
        w[body].role = SA1_SKIN_ROLE_BODY;
    }
    /* 2: curled */
    for (i = 0; i < n && bc->obj >= 0; i++) {
        if (w[i].m != NULL && w[i].role == SA1_SKIN_ROLE_OTHER && w[i].m->num_nodes == bc->n && w[i].m->shape == bc->shape) {
            w[i].role = SA1_SKIN_ROLE_CURLED;
            break;
        }
    }
    /* 3: the head */
    for (i = 0; i < n; i++) {
        int ok;
        if (w[i].role != SA1_SKIN_ROLE_OTHER || !sk_one_mesh(&w[i])) {
            continue;
        }
        if (body != 0xFFFFFFFFu && w[body].ms.has_head) {
            ok = w[i].t.part_np[0] == w[body].ms.head_np;
        } else {
            ok = b->head_np != 0u && sk_within(w[i].ms.lo, w[i].ms.hi, b->head_lo, b->head_hi, SK_FIT);
        }
        if (ok && !sk_is_ball(b, &w[i])) {
            w[i].role = SA1_SKIN_ROLE_HEAD;
            break;
        }
    }
    /* 4: the worn ring and shoes (told and listed; beta 1c draws them) */
    for (i = 0; i < n; i++) {
        if (w[i].m == NULL || w[i].role != SA1_SKIN_ROLE_OTHER) {
            continue;
        }
        if (b->ring_obj >= 0 && w[i].m->num_nodes == b->ring_n && w[i].m->shape == b->ring_shape && sk_within(w[i].ms.lo, w[i].ms.hi, b->ring_lo, b->ring_hi, SK_FIT)) {
            w[i].role = SA1_SKIN_ROLE_RING;
        } else if (b->shoe_obj[0] >= 0 && w[i].m->num_nodes == b->shoe_n && w[i].m->shape == b->shoe_shape && w[i].t.num_parts >= 2u &&
                   sk_within(w[i].ms.lo, w[i].ms.hi, b->shoe_lo, b->shoe_hi, SK_FIT)) {
            w[i].role = SA1_SKIN_ROLE_SHOES;
        }
    }
    /* 5: the balls: no measure tells two apart: the votes, then the host's order */
    for (i = 0; i < n; i++) {
        if (w[i].role == SA1_SKIN_ROLE_OTHER && sk_is_ball(b, &w[i]) && nb < SA1_SKIN_FILE_MAX_FILES) {
            balls[nb++] = i;
        }
    }
    if (nb != 0u) {
        uint32_t a = balls[0], c = 0xFFFFFFFFu, k;
        int votes = 0;
        for (k = 0; k < nb; k++) {
            votes |= sk_has_votes(&w[balls[k]]);
        }
        for (k = 1; k < nb; k++) {
            if (sk_votes_before(&w[balls[k]], balls[k], &w[a], a)) {
                a = balls[k];
            }
        }
        for (k = 0; k < nb; k++) {
            if (balls[k] != a && (c == 0xFFFFFFFFu || sk_votes_before(&w[balls[k]], balls[k], &w[c], c))) {
                c = balls[k];
            }
        }
        w[a].role = SA1_SKIN_ROLE_BALL;
        w[a].told = nb > 1u ? (votes ? SA1_SKIN_TOLD_HOST : SA1_SKIN_TOLD_ORDER) : SA1_SKIN_TOLD_MEASURE;
        if (c != 0xFFFFFFFFu) {
            w[c].role = SA1_SKIN_ROLE_SUPER_BALL;
            w[c].told = w[a].told;
        }
    }
    /* a role the host names: taken only when the file passes that role's measure of 3.4 (G-SA1 names none). r1b-fix-lib: each role's own test, as the
       passes above apply it (a body candidate, an aura, the head's points or bounds, the worn ring's and shoe's shapes); the pickups are never told in beta 1b
       (no ADV00: spec 7.7 item 2), so a file named one is told by measure; OTHER (listed, never drawn) is always taken */
    for (i = 0; i < n; i++) {
        uint32_t r = fd->files[i].role;
        int pass, skel;
        if (r == SA1_SKIN_ROLE_AUTO || w[i].m == NULL || r == w[i].role) {
            continue;
        }
        skel = w[i].m->num_nodes == bb->n && w[i].m->shape == bb->shape;
        switch (r) {
        case SA1_SKIN_ROLE_BODY:
        case SA1_SKIN_ROLE_SUPER_BODY:
            pass = skel && w[i].parts >= SK_MIN_MESHED && 2u * w[i].tex >= w[i].tris;
            break;
        case SA1_SKIN_ROLE_AURA:
            pass = skel && w[i].parts != 0u && w[i].tex == 0u && w[i].parts < SK_MIN_MESHED;
            break;
        case SA1_SKIN_ROLE_CURLED:
            pass = bc->obj >= 0 && w[i].m->num_nodes == bc->n && w[i].m->shape == bc->shape;
            break;
        case SA1_SKIN_ROLE_BALL:
        case SA1_SKIN_ROLE_SUPER_BALL:
            pass = sk_is_ball(b, &w[i]);
            break;
        case SA1_SKIN_ROLE_HEAD:
            if (!sk_one_mesh(&w[i]) || sk_is_ball(b, &w[i])) {
                pass = 0;
            } else if (body != 0xFFFFFFFFu && w[body].ms.has_head) {
                pass = w[i].t.part_np[0] == w[body].ms.head_np;
            } else {
                pass = b->head_np != 0u && sk_within(w[i].ms.lo, w[i].ms.hi, b->head_lo, b->head_hi, SK_FIT);
            }
            break;
        case SA1_SKIN_ROLE_RING:
            pass = b->ring_obj >= 0 && w[i].m->num_nodes == b->ring_n && w[i].m->shape == b->ring_shape &&
                   sk_within(w[i].ms.lo, w[i].ms.hi, b->ring_lo, b->ring_hi, SK_FIT);
            break;
        case SA1_SKIN_ROLE_SHOES:
            pass = b->shoe_obj[0] >= 0 && w[i].m->num_nodes == b->shoe_n && w[i].m->shape == b->shoe_shape && w[i].t.num_parts >= 2u &&
                   sk_within(w[i].ms.lo, w[i].ms.hi, b->shoe_lo, b->shoe_hi, SK_FIT);
            break;
        case SA1_SKIN_ROLE_OTHER:
            pass = 1;
            break;
        default:        /* the pickups (beta 1b tells neither), and any other value */
            pass = 0;
            break;
        }
        if (pass) {
            uint32_t j;
            for (j = 0; j < n; j++) {
                if (j != i && w[j].role == r && r != SA1_SKIN_ROLE_OTHER) {
                    w[j].role = SA1_SKIN_ROLE_OTHER;     /* the named file takes the role */
                }
            }
            w[i].agrees = w[i].role == r;
            w[i].role = r;
            w[i].told = SA1_SKIN_TOLD_HOST;
        } else {
            sa1_log(ctx, SA1_LOG_INFO, "skin %s: file %u is named a %s, but it is not one: told by measure (%s)", ident, (unsigned)i, k_role_word[r],
                    w[i].role < SA1_SKIN_ROLES ? k_role_word[w[i].role] : "refused");
        }
    }
}

static void sk_info_of(const sk_fwork *w, const sa1_skin_file *sf, sa1_skin_file_info *fi)
{
    memset(fi, 0, sizeof *fi);
    fi->role = w->role;
    fi->fault = w->m == NULL ? SA1_SKIN_FAULT_FILES : SA1_SKIN_FAULT_NONE;
    fi->bytes = sf->size;
    fi->told = w->told;
    fi->told_agrees = w->agrees;
    fi->votes_action = w->va;
    fi->votes_object = w->vo;
    fi->votes_other = w->vx;
    if (w->m != NULL) {
        fi->version = w->m->version;
        fi->nodes = w->m->num_nodes;
        fi->depth = w->m->max_depth;
        fi->shape = w->m->shape;
        fi->models = w->m->num_models;
        fi->points = w->m->draw_points;
        fi->triangles = w->m->draw_tris;
        fi->textures = w->m->num_texids;
        fi->chunks = w->m->chunks;
        fi->hidden = w->m->hidden;
        fi->flattened = w->m->flattened;
        fi->vcolors = w->m->vcolors;
        fi->unit_over = w->m->unit_over;
        fi->head_rise = w->ms.has_head ? (float)w->ms.eq : 0.0f;
        fi->rest_height = w->ms.hi[1] > w->ms.lo[1] ? (float)(w->ms.hi[1] - w->ms.lo[1]) : 0.0f;
    }
}

/* the texture numbers a kept tree's drawn parts use (the parser's per-model sets) */
static void sk_need_of(const sa1m_file *m, const sk_tree *t, sa1k_pics_need *need)
{
    uint32_t p, k;
    for (p = 0; p < t->num_parts; p++) {
        const sa1m_model *md = sk_model_of(m, t->part_node[p]);
        if (md == NULL) {
            continue;
        }
        for (k = 0; k < 8u; k++) {
            uint32_t bits = md->texbits[k], j;
            for (j = 0; j < 32u; j++) {
                if (bits & (1u << j)) {
                    uint32_t num = 32u * k + j;
                    need->used[SA1_SKIN_SET_BASE][num >> 3] |= (uint8_t)(1u << (num & 7u));
                }
            }
        }
    }
}

/* 1.0.0-beta2 (b2-1c-lib): the texture numbers node i's model of m uses, into set `set` of need (sk_need_of's rule for one node, any set); and a tree's parts */
static void sk_need_of_model(const sa1m_file *m, uint32_t node, sa1k_pics_need *need, uint32_t set)
{
    const sa1m_model *md = m != NULL ? sk_model_of(m, node) : NULL;
    uint32_t k, j;
    if (md == NULL || set >= SA1_SKIN_SETS) {
        return;
    }
    for (k = 0; k < 8u; k++) {
        uint32_t bits = md->texbits[k];
        for (j = 0; j < 32u; j++) {
            if (bits & (1u << j)) {
                uint32_t num = 32u * k + j;
                need->used[set][num >> 3] |= (uint8_t)(1u << (num & 7u));
            }
        }
    }
}

static void sk_need_of_set(const sa1m_file *m, const sk_tree *t, sa1k_pics_need *need, uint32_t set)
{
    uint32_t p;
    for (p = 0; p < t->num_parts; p++) {
        sk_need_of_model(m, t->part_node[p], need, set);
    }
}

/* 1.0.0-beta2 (b2-1c-lib): 3.4's head rise (EQ, degrees) of charset object obj at its rest, as sk_base_init measures Sonic's body: the mean of node 22's points
   ahead of the neck (node 12's place) against it. 0: no such object or head (the report's disc_head_rise[1], the disc's Super body) */
static double sk_obj_head_rise(sa1_context *ctx, const sa1_charset *cs, int32_t obj)
{
    const sa1_object *o;
    sa1_instance inst;
    double eq = 0.0;
    if (cs == NULL || obj < 0 || (uint32_t)obj >= cs->objects.count) {
        return 0.0;
    }
    o = &SA1_VEC(cs->objects, sa1_object)[obj];
    if (o->num_nodes <= 22u || o->nodes[22].model < 0 || (uint32_t)o->nodes[22].model >= cs->models.count) {
        return 0.0;
    }
    memset(&inst, 0, sizeof inst);
    inst.kind = SA1_CHAR_SONIC;
    if (sa1_instance_alloc(ctx, cs, &inst) != SA1_OK) {
        return 0.0;
    }
    if (sa1_pose_evaluate(ctx, cs, &inst, obj, -1, 0.0f, SA1_POSE_MODEL_SPACE | SA1_POSE_NO_WELD) == SA1_OK) {
        const sa1_model *md = &SA1_VEC(cs->models, sa1_model)[o->nodes[22].model];
        double neck[3], head[3] = { 0.0, 0.0, 0.0 }, m[12];
        uint32_t v, nh = 0;
        int k;
        neck[0] = inst.node_mtx[12u * 12u + 3u];
        neck[1] = inst.node_mtx[12u * 12u + 7u];
        neck[2] = inst.node_mtx[12u * 12u + 11u];
        for (k = 0; k < 12; k++) {
            m[k] = inst.node_mtx[12u * 22u + (uint32_t)k];
        }
        for (v = 0; md->points != NULL && v < md->num_points; v++) {
            double p[3], w[3];
            p[0] = md->points[3u * v];
            p[1] = md->points[3u * v + 1u];
            p[2] = md->points[3u * v + 2u];
            m34_point(m, p, w);
            if (w[0] > neck[0]) {
                head[0] += w[0];
                head[1] += w[1];
                head[2] += w[2];
                nh++;
            }
        }
        if (nh != 0u) {
            double dx = head[0] / nh - neck[0], dy = head[1] / nh - neck[1], dz = head[2] / nh - neck[2];
            eq = atan2(dy, sqrt(dx * dx + dz * dz)) * 180.0 / SK_PI;
        }
    }
    sa1_instance_free(ctx, &inst);
    return eq;
}

/* 1.0.0-beta2 (b2-1c-lib): the base's Super body and Super ball in the charset, as general_drawn knows them (sa1_character.c: the actions whose object is the
   world's 0x0C909D2C / 0x0C90BD04; loaded with SA1_LOAD_SUPER_FORMS only), and the Super ball's model */
#define SK_SUPER_BODY_ADDR 0x0C909D2Cu
#define SK_SUPER_BALL_ADDR 0x0C90BD04u
static void sk_super_objs(const sa1_charset *cs, sk_file *f)
{
    uint32_t k, i;
    f->super_obj = f->super_ball_obj = -1;
    f->super_ball_model = 0u;
    for (k = 0; cs != NULL && k < cs->num_actions; k++) {
        const sa1_action *x = &cs->actions[k];
        if (x->status != SA1_ACTION_OK || x->object < 0 || (uint32_t)x->object >= cs->objects.count) {
            continue;
        }
        if (f->super_obj < 0 && (x->object_addr & 0x1FFFFFFFu) == (SK_SUPER_BODY_ADDR & 0x1FFFFFFFu)) {
            f->super_obj = x->object;
        }
        if (f->super_ball_obj < 0 && (x->object_addr & 0x1FFFFFFFu) == (SK_SUPER_BALL_ADDR & 0x1FFFFFFFu)) {
            f->super_ball_obj = x->object;
        }
    }
    if (f->super_ball_obj >= 0) {
        const sa1_object *o = &SA1_VEC(cs->objects, sa1_object)[f->super_ball_obj];
        for (i = 0; i < o->num_nodes; i++) {
            if (o->nodes[i].model >= 0 && (uint32_t)o->nodes[i].model < cs->models.count) {
                f->super_ball_model = SA1_VEC(cs->models, sa1_model)[o->nodes[i].model].addr & 0x1FFFFFFFu;
                break;
            }
        }
    }
}

sa1_status sk_file_load(sa1_context *ctx, const sa1_skin_desc *d, uint32_t slot, int keep, sa1_skin_report *rep_out, sk_file **out)
{
    const sa1_skin_file_desc *fd;
    sa1_skin_report *rep = NULL;
    sk_base *b = NULL;
    sk_fwork *w = NULL;
    sk_file *f = NULL;
    sa1m_items it;
    sa1m_item_info *iout = NULL;
    sa1k_pics_need need;
    sa1_status st = SA1_OK;
    uint32_t n = 0, i, k, off = 0, base, have_body = 0;
    int items_on = 0, infos_done = 0;
    double scale;
    char ident[SA1_SKIN_ID_MAX + 8];
    char nb[SA1M_NAME_LOG + 8];
    uint32_t xdrop = 0, xneed = 0;      /* 1.0.0-beta2 (D-1c-5): the extra trees dropped (the window), and their bytes */
    if (out != NULL) {
        *out = NULL;
    }
    if (ctx == NULL || d == NULL || d->struct_size < offsetof(sa1_skin_desc, file) + sizeof d->file || d->file == NULL) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    fd = d->file;
    rep = (sa1_skin_report *)sa1_mem_alloc(ctx, sizeof *rep);
    if (rep == NULL) {
        return SA1_ERR_OUT_OF_MEMORY;
    }
    rep->struct_size = sizeof *rep;
    rep->slot = rep->archive = 0xFFFFFFFFu;
    memset(&it, 0, sizeof it);
    st = sk_validate(ctx, d, rep);
    if (st != SA1_OK) {
        goto done;
    }
    snprintf(ident, sizeof ident, "id:%s", d->id);
    n = fd->num_files;
    rep->num_files = n;
    if (n == 0u) {
        st = sk_refuse(ctx, rep, SA1_SKIN_FAULT_HOST, sa1_fail(ctx, SA1_ERR_NOT_LOADED, "skin %s: no files handed and no such skin loaded", ident));
        goto done;
    }
    if (!ctx->disc_loaded || !ctx->chars[SA1_CHAR_SONIC].loaded) {
        st = sk_refuse(ctx, rep, SA1_SKIN_FAULT_NOT_NOW, sa1_fail(ctx, SA1_ERR_NOT_LOADED, "skin %s: no disc, or Sonic, is loaded", ident));
        goto done;
    }
    scale = d->scale > 0.0f ? (double)d->scale : 1.0;
    b = (sk_base *)sa1_mem_alloc(ctx, sizeof *b);
    w = (sk_fwork *)sa1_mem_alloc(ctx, sizeof *w * n);
    if (b == NULL || w == NULL) {
        st = SA1_ERR_OUT_OF_MEMORY;
        goto done;
    }
    st = sk_base_init(ctx, b);
    if (st != SA1_OK) {
        st = sk_refuse(ctx, rep, SA1_SKIN_FAULT_NOT_NOW, st);
        goto done;
    }
    /* parse every file (a refused file is refused alone, with its line) and measure it at its own rest */
    for (i = 0; i < n; i++) {
        const sa1_skin_file *sf = &fd->files[i];
        sa1_status ps = sa1m_parse(ctx, sf->bytes, sf->size, sf->name, &w[i].m);
        if (ps == SA1_ERR_OUT_OF_MEMORY) {
            st = ps;
            goto done;
        }
        if (ps != SA1_OK) {
            w[i].m = NULL;
            if (rep->reason[0] == '\0') {
                snprintf(rep->reason, sizeof rep->reason, "%s", sa1_last_error(ctx));
            }
            continue;
        }
        ps = sk_tree_build(ctx, w[i].m, SA1_SKIN_ROLE_AUTO, i, &w[i].t);
        if (ps == SA1_ERR_OUT_OF_MEMORY) {
            st = ps;
            goto done;
        }
        w[i].have_t = ps == SA1_OK;
        if (w[i].have_t) {
            sk_tree_counts(w[i].m, &w[i].t, &w[i].parts, &w[i].points, &w[i].tris, &w[i].tex);
            sk_measure(ctx, &w[i].t, scale, &w[i].ms);
        }
    }
    /* a Mod Loader data INI's items: answered from the files' LABL chunks (labels compared during the call, never kept), then the votes */
    if (fd->num_items != 0u) {
        iout = fd->items_out != NULL ? (sa1m_item_info *)(void *)fd->items_out : (sa1m_item_info *)sa1_mem_alloc(ctx, sizeof *iout * fd->num_items);
        if (iout == NULL) {
            st = SA1_ERR_OUT_OF_MEMORY;
            goto done;
        }
        st = sa1m_items_begin(ctx, &it, (const sa1m_item *)(const void *)fd->items, fd->num_items, iout);
        if (st != SA1_OK) {
            st = sk_refuse(ctx, rep, SA1_SKIN_FAULT_HOST, st);
            goto done;
        }
        items_on = 1;
        for (i = 0; i < n; i++) {
            if (w[i].m != NULL) {
                sa1m_labels_find(ctx, &it, w[i].m, fd->files[i].bytes, fd->files[i].size, i, fd->files[i].name);
            }
        }
        for (k = 0; k < fd->num_items; k++) {
            const sa1m_item_info *ii = &iout[k];
            if (ii->file == SA1M_NONE || ii->file >= n) {
                rep->items_missing++;
                continue;
            }
            rep->items_found++;
            if (ii->found == SA1M_FOUND_NODE && ii->node == 0u && fd->items[k].kind == SA1_SKIN_ITEM_ACTION) {
                w[ii->file].va++;
            } else if (ii->found == SA1M_FOUND_NODE && ii->node == 0u && fd->items[k].kind == SA1_SKIN_ITEM_OBJECT) {
                w[ii->file].vo++;
            } else {
                w[ii->file].vx++;
                if (ii->found == SA1M_FOUND_OTHER || ii->found == SA1M_FOUND_KIND) {
                    rep->items_other++;
                }
            }
        }
    }
    sk_roles(ctx, b, w, n, ident, fd);
    for (i = 0; i < n; i++) {
        have_body += w[i].role == SA1_SKIN_ROLE_BODY;
    }
    /* the caps of a drawn tree: its rest's reach (F17), its points (RS2.7) */
    for (i = 0; i < n; i++) {
        int drawn = w[i].role == SA1_SKIN_ROLE_BODY || w[i].role == SA1_SKIN_ROLE_CURLED || w[i].role == SA1_SKIN_ROLE_BALL || w[i].role == SA1_SKIN_ROLE_HEAD ||
                    w[i].role == SA1_SKIN_ROLE_SUPER_BODY || w[i].role == SA1_SKIN_ROLE_SUPER_BALL || w[i].role == SA1_SKIN_ROLE_AURA;
        if (!drawn || !w[i].have_t) {
            continue;
        }
        if (w[i].ms.far > SK_FAR_REST) {
            sa1_log(ctx, SA1_LOG_WARN, "skin model %s: refused: its rest pose reaches %.0f units from its root; 10,000 are read",
                    sk_name(fd->files[i].name, nb, sizeof nb), w[i].ms.far);
            w[i].role = SA1_SKIN_ROLE_REFUSED;
        } else if (w[i].points > SA1_SKIN_DRAWN_POINTS_MAX) {
            sa1_log(ctx, SA1_LOG_WARN, "skin model %s: refused: its drawn tree has %u points; %u are read", sk_name(fd->files[i].name, nb, sizeof nb),
                    (unsigned)w[i].points, (unsigned)SA1_SKIN_DRAWN_POINTS_MAX);
            w[i].role = SA1_SKIN_ROLE_REFUSED;
        }
    }
    {
        uint32_t still = 0;
        for (i = 0; i < n; i++) {
            still += w[i].role == SA1_SKIN_ROLE_BODY;
        }
        if (!still) {
            if (have_body) {
                st = sk_refuse(ctx, rep, SA1_SKIN_FAULT_FILES, sa1_fail(ctx, SA1_ERR_LIMIT, "skin %s: its body file is past a ceiling (the log says which)", ident));
            } else {
                st = sk_refuse(ctx, rep, SA1_SKIN_FAULT_FILES, sa1_fail(ctx, SA1_ERR_UNSUPPORTED,
                                                                          "skin %s: no file has Sonic's 73-joint skeleton with at least 14 parts", ident));
            }
            goto done;
        }
    }
    /* the trees kept: BODY, CURLED with meshes, BALL, HEAD for a BODY without a head mesh; relocated into the slot's window in the host's order */
    {
        uint32_t body_i = 0xFFFFFFFFu;
        for (i = 0; i < n; i++) {
            if (w[i].role == SA1_SKIN_ROLE_BODY) {
                body_i = i;
            }
        }
        for (i = 0; i < n; i++) {
            w[i].tree = -1;
            if (w[i].role == SA1_SKIN_ROLE_BODY) {
                w[i].tree = (int32_t)SK_TREE_BODY;
            } else if (w[i].role == SA1_SKIN_ROLE_CURLED && w[i].parts != 0u) {
                w[i].tree = (int32_t)SK_TREE_CURLED;
            } else if (w[i].role == SA1_SKIN_ROLE_BALL) {
                w[i].tree = (int32_t)SK_TREE_BALL;
            } else if (w[i].role == SA1_SKIN_ROLE_HEAD && body_i != 0xFFFFFFFFu && !w[body_i].ms.has_head) {
                w[i].tree = (int32_t)SK_TREE_HEAD;
                rep->head_used = 1;
            }
            if (w[i].tree >= 0) {
                off += (w[i].m->size + 15u) & ~15u;
            }
        }
    }
    if (off > SK_FILE_WINDOW_SIZE) {
        st = sk_refuse(ctx, rep, SA1_SKIN_FAULT_FILES, sa1_fail(ctx, SA1_ERR_LIMIT, "skin %s: the drawn files are %u bytes; %u are read", ident, (unsigned)off,
                                                                  (unsigned)SK_FILE_WINDOW_SIZE));
        goto done;
    }
    /* 1.0.0-beta2 (lane b2-1c-lib, D-1c-5): the extra trees, placed after the beta 1b ones in the host's order (so every beta 1b2 tree keeps its addresses): the
       SUPER_BODY, the SUPER_BALL, the AURA, the RING, the SHOES (right or left by the nearer of the base's two worn shoes; a second of one side takes the other),
       and the HEAD file always (the quills' original; a second copy when it is also beta 1b's SK_TREE_HEAD). When they would pass the slot's window they are all
       dropped with one line: the skin stays wearable as beta 1b2 drew it, and never turns Super (a skin beta 1b2 accepted is never refused for them) */
    {
        uint32_t xoff = off;
        int32_t taken[SK_XTREES];
        double llo[3], lhi[3];
        int have_l = b->shoe_obj[1] >= 0 && sk_cs_object(ctx, b->cs, b->shoe_obj[1], llo, lhi, NULL, NULL, NULL, NULL) == SA1_OK;
        for (k = 0; k < SK_XTREES; k++) {
            taken[k] = -1;
        }
        for (i = 0; i < n; i++) {
            int32_t x = -1;
            w[i].xt = -1;
            if (w[i].m == NULL || !w[i].have_t) {
                continue;
            }
            switch (w[i].role) {
            case SA1_SKIN_ROLE_SUPER_BODY: x = (int32_t)SK_XT_SUPER_BODY; break;
            case SA1_SKIN_ROLE_SUPER_BALL: x = (int32_t)SK_XT_SUPER_BALL; break;
            case SA1_SKIN_ROLE_AURA:       x = (int32_t)SK_XT_AURA; break;
            case SA1_SKIN_ROLE_RING:       x = (int32_t)SK_XT_RING; break;
            case SA1_SKIN_ROLE_HEAD:       x = (int32_t)SK_XT_HEAD; break;
            case SA1_SKIN_ROLE_SHOES: {
                double dr = 0.0, dl = 1e30;
                uint32_t a;
                for (a = 0; a < 3u; a++) {
                    double c = 0.5 * (w[i].ms.lo[a] + w[i].ms.hi[a]);
                    dr += fabs(c - 0.5 * (b->shoe_lo[a] + b->shoe_hi[a]));
                }
                if (have_l) {
                    dl = 0.0;
                    for (a = 0; a < 3u; a++) {
                        dl += fabs(0.5 * (w[i].ms.lo[a] + w[i].ms.hi[a]) - 0.5 * (llo[a] + lhi[a]));
                    }
                }
                x = (int32_t)(dl < dr ? SK_XT_SHOE_L : SK_XT_SHOE_R);
                if (taken[x] >= 0) {
                    x = x == (int32_t)SK_XT_SHOE_R ? (int32_t)SK_XT_SHOE_L : (int32_t)SK_XT_SHOE_R;
                }
                break;
            }
            default:
                break;
            }
            if (x >= 0 && taken[x] < 0) {
                taken[x] = (int32_t)i;
                w[i].xt = x;
                w[i].xoff = xoff;
                xoff += (w[i].m->size + 15u) & ~15u;
            }
        }
        if (xoff > SK_FILE_WINDOW_SIZE) {
            for (i = 0; i < n; i++) {
                w[i].xt = -1;
            }
            xdrop = 1;
            sa1_log(ctx, SA1_LOG_WARN, "skin %s: its Super Sonic, upgrade, aura and head files would make %u bytes; %u are read: they are left out (drawn as "
                    "before, it does not turn Super)", ident, (unsigned)xoff, (unsigned)SK_FILE_WINDOW_SIZE);
        } else {
            xneed = xoff - off;
            off = xoff;
        }
    }
    f = (sk_file *)sa1_mem_alloc(ctx, sizeof *f);
    if (f == NULL) {
        st = SA1_ERR_OUT_OF_MEMORY;
        goto done;
    }
    f->slot = keep ? slot : 0u;
    f->base = base = sk_file_base(f->slot);
    f->block_size = off;
    f->block = (uint8_t *)sa1_mem_alloc(ctx, off != 0u ? off : 16u);
    f->scale = scale;
    f->hooks = &sk_file_hooks_1c;       /* 1.0.0-beta2 (b2-1c-lib): beta 1c's hooks (beta 1b: sk_file_hooks_none) */
    f->xtrees_dropped = xdrop;
    f->glow_rgb[0] = d->glow_rgb[0];
    f->glow_rgb[1] = d->glow_rgb[1];
    f->glow_rgb[2] = d->glow_rgb[2];
    f->glow_inflate = d->glow_inflate;
    memcpy(f->bt, b->bt, sizeof f->bt);
    f->ball_obj = b->ball_obj;
    sk_super_objs(b->cs, f);            /* 1.0.0-beta2 (b2-1c-lib): the base's Super body and ball, the desc's upgrades and super_glow */
    f->upgrades = fd->upgrades;
#if defined(SA1_API_SKIN_SUPER)
    if (fd->struct_size >= offsetof(sa1_skin_file_desc, super_glow_rgb) + sizeof fd->super_glow_rgb) {
        int ok = 1, any = 0;
        for (k = 0; k < 3u; k++) {
            float c = fd->super_glow_rgb[k];
            ok &= sa1_finite(c) && c >= 0.0f && c <= 1.0f;
            any |= c != 0.0f;       /* a negative or NaN component is "given" too, so it is refused with the line below */
        }
        if (ok && any) {
            for (k = 0; k < 3u; k++) {
                f->super_glow_rgb[k] = (double)fd->super_glow_rgb[k];
            }
            f->have_super_glow = 1;
        } else if (any) {
            sa1_log(ctx, SA1_LOG_WARN, "skin %s: super_glow_rgb is not 0 to 1: the Super form's own glow", ident);
        }
    }
#endif
    m34_inv(b->ball_rest, f->ball_rest_inv);
    if (!b->has_ball) {
        memset(f->ball_rest_inv, 0, sizeof f->ball_rest_inv);
        f->ball_rest_inv[0] = f->ball_rest_inv[5] = f->ball_rest_inv[10] = 1.0;
    }
    if (f->bt[SK_BT_CURLED].obj >= 0) {
        const sk_btree *bc = &f->bt[SK_BT_CURLED];
        for (i = 0; i < bc->n && f->num_curled_models < SA1K_NODES + 1u; i++) {
            if (bc->model[i] >= 0) {
                f->curled_models[f->num_curled_models++] = SA1_VEC(b->cs->models, sa1_model)[bc->model[i]].addr & 0x1FFFFFFFu;
            }
        }
    }
    if (f->block == NULL) {
        st = SA1_ERR_OUT_OF_MEMORY;
        goto done;
    }
    memset(&need, 0, sizeof need);
    off = 0;
    for (i = 0; i < n; i++) {
        sk_tree *t;
        uint32_t p, dropped = 0;
        if (w[i].tree < 0) {
            continue;
        }
        t = &f->tree[w[i].tree];
        st = sa1m_relocate(w[i].m, base + off, base + SK_FILE_WINDOW_SIZE);
        if (st != SA1_OK) {
            st = sk_refuse(ctx, rep, SA1_SKIN_FAULT_FILES, st);
            goto done;
        }
        memcpy(f->block + off, w[i].m->image, w[i].m->size);
        st = sk_tree_build(ctx, w[i].m, w[i].role, i, t);
        if (st != SA1_OK) {
            st = sk_refuse(ctx, rep, SA1_SKIN_FAULT_FILES, st);
            goto done;
        }
        t->block_off = off;
        /* the parts' arrays from the parser's image into the block */
        for (p = 0; p < t->num_parts; p++) {
            if (t->part_pts[p] != NULL) {
                t->part_pts[p] = f->block + off + (uint32_t)(t->part_pts[p] - w[i].m->image);
            }
            if (t->part_nrm[p] != NULL) {
                t->part_nrm[p] = f->block + off + (uint32_t)(t->part_nrm[p] - w[i].m->image);
            }
        }
        f->have_tree[w[i].tree] = 1;
        off += (w[i].m->size + 15u) & ~15u;
        /* [RS2.7] the cell cap */
        {
            uint32_t cell = sk_cell_cap(ctx, t, scale, fd->files[i].name, &dropped);
            if (dropped) {
                sk_tree_reparts(t);
            }
            if (w[i].tree == (int32_t)SK_TREE_BODY) {
                rep->cell_points = cell;
            }
        }
        sk_need_of(w[i].m, t, &need);
        st = sk_glow_build(ctx, t, f->glow_inflate, scale);
        if (st == SA1_OK && (w[i].tree == (int32_t)SK_TREE_BODY || w[i].tree == (int32_t)SK_TREE_CURLED)) {
            st = sk_stitch_tree(ctx, f, t, (uint32_t)w[i].tree, b->cs, fd->files[i].name);
        }
        if (st != SA1_OK) {
            goto done;
        }
    }
    /* 1.0.0-beta2 (lane b2-1c-lib, D-1c-5): the extra trees at their places, each with its glow shells; the SUPER_BODY also with its own stitch tables by beta
       1b2's rules (its parts' triangles and the base's weld list: the Super tree has Sonic's numbering, gsa1_100_jitter.md 4.6). An extra file that does not
       relocate or build is left out with one line (never a refusal); only memory fails the load */
    for (i = 0; i < n; i++) {
        sk_tree *t;
        uint32_t p, dropped = 0, xt;
        if (w[i].xt < 0) {
            continue;
        }
        xt = (uint32_t)w[i].xt;
        t = &f->xtree[xt];
        st = sa1m_relocate(w[i].m, base + w[i].xoff, base + SK_FILE_WINDOW_SIZE);
        if (st == SA1_OK) {
            memcpy(f->block + w[i].xoff, w[i].m->image, w[i].m->size);
            st = sk_tree_build(ctx, w[i].m, w[i].role, i, t);
        }
        if (st == SA1_OK) {
            t->block_off = w[i].xoff;
            for (p = 0; p < t->num_parts; p++) {
                if (t->part_pts[p] != NULL) {
                    t->part_pts[p] = f->block + w[i].xoff + (uint32_t)(t->part_pts[p] - w[i].m->image);
                }
                if (t->part_nrm[p] != NULL) {
                    t->part_nrm[p] = f->block + w[i].xoff + (uint32_t)(t->part_nrm[p] - w[i].m->image);
                }
            }
            (void)sk_cell_cap(ctx, t, scale, fd->files[i].name, &dropped);
            if (dropped) {
                sk_tree_reparts(t);
            }
            st = sk_glow_build(ctx, t, f->glow_inflate, scale);
            if (st == SA1_OK && xt == SK_XT_SUPER_BODY) {
                st = sk_stitch_tree(ctx, f, t, SK_TREE_BODY, b->cs, fd->files[i].name);
            }
        }
        if (st == SA1_ERR_OUT_OF_MEMORY) {
            goto done;
        }
        if (st != SA1_OK) {
            sa1_log(ctx, SA1_LOG_WARN, "skin model %s: its %s file is left out (%s)", sk_name(fd->files[i].name, nb, sizeof nb), k_role_word[w[i].role],
                    sa1_status_string(st));
            sk_tree_free(ctx, t);
            memset(t, 0, sizeof *t);
            w[i].xt = -1;
            st = SA1_OK;
            continue;
        }
        f->have_xtree[xt] = 1;
        if (xt == SK_XT_SUPER_BODY || xt == SK_XT_SUPER_BALL) {
            sk_need_of_set(w[i].m, t, &need, SA1_SKIN_SET_SUPER);      /* the Super roles' pictures: the Super set (none of its own: BASE's) */
        }
    }
    /* the two lanes' load answers (sa1_skin_super.h, sa1_skin_parts.h): NULL leaves the skin as beta 1b2 drew it. Then the pieces' pictures: an own piece's
       numbers count as used only when the skin's word lets it be drawn (gsa1_100_skins.md 3.15.1, skins2-tex): the BODY's HIDE node at a swap point, a RING /
       SHOES file */
    if (f->have_xtree[SK_XT_SUPER_BODY]) {
        f->sx = sk_super_load(ctx, f, b->cs);
    }
    f->px = sk_parts_load(ctx, f, b->cs, fd->upgrades, ident, rep);
    if (f->px != NULL && fd->upgrades != SA1_SKIN_UPGRADES_NONE) {
        for (k = 0; k < SK_PARTS_SWAPS; k++) {
            sk_parts_swap sw;
            uint32_t q;
            if (!sk_parts_test_swap(f->px, k, &sw) || !sw.ok) {
                continue;
            }
            for (i = 0; i < n; i++) {
                if (sw.hide_node >= 0 && w[i].tree == (int32_t)SK_TREE_BODY) {
                    sk_need_of_model(w[i].m, (uint32_t)sw.hide_node, &need, SA1_SKIN_SET_BASE);
                }
                if (sw.file_tree >= 0 && w[i].xt == sw.file_tree) {
                    for (q = 0; q < w[i].m->num_nodes; q++) {
                        sk_need_of_model(w[i].m, q, &need, SA1_SKIN_SET_BASE);
                    }
                }
            }
        }
    }
    need.super_drawn = f->have_xtree[SK_XT_SUPER_BODY] || f->have_xtree[SK_XT_SUPER_BALL];
    memcpy(f->pic_used, need.used, sizeof f->pic_used);
    /* the pictures (sa1_skin_pics.h): the numbers the drawn parts use; the lives icon when asked; never Super's in beta 1b */
    if (fd->struct_size >= offsetof(sa1_skin_file_desc, life_icon) + sizeof fd->life_icon && fd->life_icon) {
        need.used[SA1_SKIN_SET_HUD][0] |= 1u;
    }
    /* (1.0.0-beta2: need.super_drawn is set above when a Super tree is kept; beta 1b never decoded the Super set) */
    if (keep) {
        st = sa1k_pics_make(ctx, 0, fd, &need, rep, &f->pics);
    } else {
        st = sa1k_pics_check(ctx, 0, fd, &need, rep);
    }
    if (st == SA1_ERR_OUT_OF_MEMORY) {
        goto done;
    }
    if (st != SA1_OK) {
        sa1_log(ctx, SA1_LOG_WARN, "skin %s: its pictures were not made (%s): every number is drawn untextured", ident, sa1_status_string(st));
        f->pics = NULL;
        st = SA1_OK;
    }
    /* the report */
    infos_done = 1;
    for (i = 0; i < n && i < SA1_SKIN_FILE_MAX_FILES; i++) {
        sa1_skin_file_info *fi = &rep->file[i];
        sk_info_of(&w[i], &fd->files[i], fi);
        if (w[i].role < SA1_SKIN_ROLES) {
            uint32_t bit = 1u << w[i].role;
            /* 1.0.0-beta2: an extra tree counts as drawn when its lane draws it: the Super roles when the skin turns Super, the aura and the pieces when the
               parts are loaded (the HEAD file as before: drawn only as beta 1b's SK_TREE_HEAD; its extra copy is the quills' original) */
            int xdrawn = w[i].xt >= 0 && w[i].xt != (int32_t)SK_XT_HEAD &&
                         ((w[i].xt == (int32_t)SK_XT_SUPER_BODY || w[i].xt == (int32_t)SK_XT_SUPER_BALL) ? sk_super_capable(f) : f->px != NULL);
            if (w[i].tree >= 0 || xdrawn) {
                rep->roles_drawn |= bit;
            } else if (w[i].role != SA1_SKIN_ROLE_OTHER) {
                rep->roles_unused |= bit;
            }
        }
        if (w[i].tree >= 0) {
            const sk_stitch *s = &f->tree[w[i].tree].st;
            fi->stitch_points = s->dst_points;
            fi->stitch_joins = s->joins;
            fi->stitch_left = s->left;
            fi->stitch_margin = s->margin;
            /* 1.0.0-beta1b2 (CONTRACT.md 3) */
            fi->stitch_exact = s->exact_points;
            fi->stitch_near = s->near_points;
            fi->stitch_rims = s->nrims;
            fi->stitch_rim_joins = s->rim_joins;
            fi->stitch_open = s->open_left;
            fi->stitch_open_far = s->open_far;
            fi->stitch_game = s->game_points;
            fi->stitch_game_joints = s->game_joints;
        }
        switch (w[i].role) {
        case SA1_SKIN_ROLE_BODY:
            if (f->have_tree[SK_TREE_BODY]) {
                const sk_tree *t = &f->tree[SK_TREE_BODY];
                uint32_t p;
                rep->parts = t->num_parts;
                rep->points = rep->triangles = 0;
                for (p = 0; p < t->num_parts; p++) {
                    const sa1m_model *md = sk_model_of(w[i].m, t->part_node[p]);
                    rep->points += t->part_np[p];
                    rep->triangles += md != NULL ? md->triangles : 0u;
                }
                memcpy(rep->stitch_join, t->st.join, sizeof rep->stitch_join);
                memcpy(rep->stitch_rim_join, t->st.rim_join, sizeof rep->stitch_rim_join);     /* 1.0.0-beta1b2 */
            }
            break;
        case SA1_SKIN_ROLE_BALL:
            rep->ball_points = w[i].points;
            rep->ball_triangles = w[i].tris;
            break;
        case SA1_SKIN_ROLE_CURLED:
            if (f->have_tree[SK_TREE_CURLED]) {
                rep->curled_parts = f->tree[SK_TREE_CURLED].num_parts;
                rep->curled_triangles = w[i].tris;
            }
            break;
        case SA1_SKIN_ROLE_SUPER_BODY:
            rep->super_parts = w[i].parts;
            rep->super_points = w[i].points;
            rep->super_triangles = w[i].tris;
            break;
        case SA1_SKIN_ROLE_SUPER_BALL:
            rep->super_ball_triangles = w[i].tris;
            break;
        case SA1_SKIN_ROLE_AURA:
            rep->aura_parts = w[i].parts;
            rep->aura_triangles = w[i].tris;
            break;
        default:
            break;
        }
    }
    rep->disc_head_rise[0] = (float)b->eq;
    rep->disc_head_rise[1] = (float)sk_obj_head_rise(ctx, b->cs, f->super_obj);    /* 1.0.0-beta2: the disc's Super body's (0: not loaded) */
    /* (1.0.0-beta2: upg_own, upg_fit, upgrades_drawn, upg_dist, quills_points and quills_moved are sk_parts_load's, written above) */
    if (items_on) {
        for (i = 0; i < n; i++) {
            if (w[i].agrees == 0) {
                rep->roles_disagree++;
            }
        }
    }
    rep->bytes_held = f->block_size + (f->pics != NULL ? sa1k_pics_held(f->pics) : 0u);
    for (i = 0; i < SK_TREES; i++) {
        rep->bytes_held += f->tree[i].glow_bytes;
    }
    for (i = 0; i < SK_XTREES; i++) {
        rep->bytes_held += f->xtree[i].glow_bytes;      /* 1.0.0-beta2 (the block_size above holds their images) */
    }
    if (keep) {
        rep->slot = slot;
        rep->archive = SA1_ARCHIVE_SKIN_FIRST + slot;
    }
    /* libsa1's own line: the roles and the drawn counts (numbers and the host's file names only) */
    {
        char line[512];
        size_t used = 0;
        for (i = 0; i < n && used + 80u < sizeof line; i++) {
            int r = snprintf(line + used, sizeof line - used, "%s%u %s", used ? ", " : "", (unsigned)i,
                             w[i].role < SA1_SKIN_ROLES ? k_role_word[w[i].role] : "refused");
            if (r > 0) {
                used += (size_t)r;
            }
        }
        /* 1.0.0-beta2 (b2-1c-lib, plan100b2/1c section 11): the Super, upgrade, aura and quill parts in plain numbers, from the report and the two lanes' load
           answers (never a mod's value) */
        {
            static const char *const k_upg[4] = { "none", "partial", "full", "auto" };
            char sup[128], upg[160], au[64], qu[96];
            sk_parts_info pi;
            uint32_t ch[SK_PARTS_SWAPS];
            sk_parts_get_info(f->px, &pi);
            if (sk_super_capable(f)) {
                if (f->have_xtree[SK_XT_SUPER_BALL]) {
                    snprintf(sup, sizeof sup, "Super: body %u parts, %u triangles, ball %u", (unsigned)rep->super_parts, (unsigned)rep->super_triangles,
                             (unsigned)rep->super_ball_triangles);
                } else {
                    snprintf(sup, sizeof sup, "Super: body %u parts, %u triangles, the game's Super ball", (unsigned)rep->super_parts,
                             (unsigned)rep->super_triangles);
                }
            } else if (f->have_xtree[SK_XT_SUPER_BODY]) {
                snprintf(sup, sizeof sup, "Super: its Super Sonic body file is not drawn: it does not turn Super");
            } else {
                snprintf(sup, sizeof sup, "no Super Sonic files: it does not turn Super");
            }
            for (k = 0; k < SK_PARTS_SWAPS; k++) {
                sk_parts_swap sw;
                ch[k] = SK_PARTS_PIECE_PLAIN;
                if (f->px != NULL && sk_parts_test_swap(f->px, k, &sw) && sw.ok) {
                    ch[k] = sk_parts_choice(&sw, fd->upgrades, 0u);
                }
            }
#define SK_PIECE_WORD(c) ((c) == SK_PARTS_PIECE_GAME ? "the game's" : ((c) == SK_PARTS_PIECE_PLAIN ? "plain" : "its own"))
            if (ch[SK_PARTS_SWAP_SHOE_R] == ch[SK_PARTS_SWAP_SHOE_L]) {
                snprintf(upg, sizeof upg, "%s: ring %s, shoes %s", k_upg[pi.upgrades_drawn & 3u], SK_PIECE_WORD(ch[SK_PARTS_SWAP_RING]),
                         SK_PIECE_WORD(ch[SK_PARTS_SWAP_SHOE_R]));
            } else {
                snprintf(upg, sizeof upg, "%s: ring %s, right shoe %s, left shoe %s", k_upg[pi.upgrades_drawn & 3u], SK_PIECE_WORD(ch[SK_PARTS_SWAP_RING]),
                         SK_PIECE_WORD(ch[SK_PARTS_SWAP_SHOE_R]), SK_PIECE_WORD(ch[SK_PARTS_SWAP_SHOE_L]));
            }
#undef SK_PIECE_WORD
            if (pi.aura_parts != 0u) {
                snprintf(au, sizeof au, "aura its own, %u parts", (unsigned)pi.aura_parts);
            } else {
                snprintf(au, sizeof au, "aura shells");
            }
            if (pi.quills_points == 0u) {
                snprintf(qu, sizeof qu, "quills: no head to sway");
            } else if (pi.quills_ok) {
                snprintf(qu, sizeof qu, "quills %u points behind the game's line", (unsigned)pi.quills_moved);
            } else {
                snprintf(qu, sizeof qu, "quills: not built like Sonic's head");
            }
            sa1_log(ctx, SA1_LOG_INFO, "skin %s: %s %u files: %s; the body drawn as %u parts, %u points, %u triangles, the most in one 0.02-unit cell %u; %s; "
                    "upgrades %s; %s; %s%s", ident, keep ? "loaded" : "checked", (unsigned)n, line, (unsigned)rep->parts, (unsigned)rep->points,
                    (unsigned)rep->triangles, (unsigned)rep->cell_points, sup, upg, au, qu, xdrop ? " (its extra files left out: the window)" : "");
            (void)xneed;
        }
    }
    if (keep) {
        memcpy(&f->rep, rep, sizeof f->rep);
        *out = f;
        f = NULL;
    }
done:
    if (w != NULL && !infos_done) {
        for (i = 0; i < n && i < SA1_SKIN_FILE_MAX_FILES; i++) {
            sk_info_of(&w[i], &fd->files[i], &rep->file[i]);
        }
    }
    if (items_on) {
        sa1m_items_end(ctx, &it);
    }
    if (iout != NULL && (const void *)iout != (const void *)fd->items_out) {
        sa1_mem_free(ctx, iout);
    }
    if (w != NULL) {
        for (i = 0; i < n; i++) {
            sk_tree_free(ctx, &w[i].t);
            sa1m_free(ctx, w[i].m);
        }
    }
    sa1_mem_free(ctx, w);
    sa1_mem_free(ctx, b);
    sk_file_free(ctx, f);
    if (rep_out != NULL) {
        if (st != SA1_OK && rep->fault == SA1_SKIN_FAULT_NONE) {
            rep->fault = st == SA1_ERR_OUT_OF_MEMORY ? SA1_SKIN_FAULT_NOT_NOW : SA1_SKIN_FAULT_FILES;
            snprintf(rep->reason, sizeof rep->reason, "%s", sa1_last_error(ctx));
        }
        if (rep_out->struct_size >= sizeof *rep_out) {
            uint32_t ss = rep_out->struct_size;
            memcpy(rep_out, rep, sizeof *rep);
            rep_out->struct_size = ss;
        } else if (rep_out->struct_size >= offsetof(sa1_skin_report, reason) + sizeof rep->reason) {
            uint32_t ss = rep_out->struct_size;
            memcpy(rep_out, rep, ss);
            rep_out->struct_size = ss;
        }
    }
    sa1_mem_free(ctx, rep);
    return st;
}

/* ---- a wearer --------------------------------------------------------------------------------------------------------------------------------------- */
sa1_status sk_fchar_new(sa1_context *ctx, const sk_file *f, sk_fchar **out)
{
    sk_fchar *fc;
    uint32_t t, need = 0;
    *out = NULL;
    fc = (sk_fchar *)sa1_mem_alloc(ctx, sizeof *fc);
    if (fc == NULL) {
        return SA1_ERR_OUT_OF_MEMORY;
    }
    for (t = 0; t < SK_TREES; t++) {
        if (f->have_tree[t] && f->tree[t].st.scratch_points > need) {
            need = f->tree[t].st.scratch_points;
        }
    }
    for (t = 0; t < SK_XTREES; t++) {
        if (f->have_xtree[t] && f->xtree[t].st.scratch_points > need) {
            need = f->xtree[t].st.scratch_points;      /* 1.0.0-beta2: the SUPER_BODY's stitch */
        }
    }
    if (need != 0u) {
        fc->scratch_bytes = 24u * need;
        fc->scratch = (uint8_t *)sa1_mem_alloc(ctx, fc->scratch_bytes);
        if (fc->scratch == NULL) {
            sa1_mem_free(ctx, fc);
            return SA1_ERR_OUT_OF_MEMORY;
        }
    }
    fc->fr_tree[0] = fc->fr_tree[1] = -1;
    fc->eval_obj = fc->eval_mot = -1;
    fc->cw = 1.0f;
    fc->pl_tree = -1;       /* 1.0.0-beta1b2: no tree drawn yet (the first drawn pair takes the plant's target at once) */
    fc->frame.struct_size = sizeof fc->frame;
    /* 1.0.0-beta2: the two lanes' wearer states (NULL: their hooks answer "nothing" for this wearer) */
    fc->sxc = f->sx != NULL ? sk_super_char_new(ctx, f) : NULL;
    fc->pxc = f->px != NULL ? sk_parts_char_new(ctx, f) : NULL;
    *out = fc;
    return SA1_OK;
}

void sk_fchar_free(sa1_context *ctx, sk_fchar *fc)
{
    if (fc != NULL) {
        if (fc->sxc != NULL) {
            sk_super_char_free(ctx, fc->sxc);   /* 1.0.0-beta2 */
        }
        if (fc->pxc != NULL) {
            sk_parts_char_free(ctx, fc->pxc);
        }
        if (fc->inst_ok) {
            sa1_instance_free(ctx, &fc->inst);
        }
        sa1_mem_free(ctx, fc->scratch);
        sa1_mem_free(ctx, fc);
    }
}

int sk_file_note_ball(const sk_file *f, uint32_t model, uint32_t base_ball)
{
    if (f->super_ball_model != 0u && (model & 0x1FFFFFFFu) == f->super_ball_model) {
        /* 1.0.0-beta2 (D-1c-2, the owner's answer 50): the world's Super ball. A skin with a SUPER_BALL: noted (sk_file_note_draw takes its matrix, the super hook
           draws it); without one: the game's own golden Super ball passes, as the Mod Loader shows it when a mod leaves it alone */
        return !f->have_xtree[SK_XT_SUPER_BALL];
    }
    if (f->have_tree[SK_TREE_BALL]) {
        return 0;       /* the capture notes it through sa1k_note_draw, which takes its matrix, and drops the world's draw */
    }
    return base_ball != 0u && (model & 0x1FFFFFFFu) == base_ball;     /* no BALL: the base's own ball, as the game draws it */
}

int sk_file_note_draw(const sk_file *f, sk_fchar *fc, uint32_t model, uint32_t base_ball, const double m[12], const sa1_draw_state *ds)
{
    if (f->have_xtree[SK_XT_SUPER_BALL] && f->super_ball_model != 0u && (model & 0x1FFFFFFFu) == f->super_ball_model) {
        /* 1.0.0-beta2: the world's Super ball, for the SUPER_BALL (the super hook draws it; sk_file_append draws no BALL in such a pair) */
        if (ds->material < 0 && ds->cmat[0] < 0.0f) {
            return 1;
        }
        memcpy(fc->ball_m, m, sizeof fc->ball_m);
        fc->ball_ds = *ds;
        fc->ball_have = 1;
        fc->super_ball_have = 1;
        return 1;
    }
    if (f->have_tree[SK_TREE_BALL] && base_ball != 0u && (model & 0x1FFFFFFFu) == base_ball) {
        if (ds->material < 0 && ds->cmat[0] < 0.0f) {
            return 1;       /* a fading copy: no pose */
        }
        memcpy(fc->ball_m, m, sizeof fc->ball_m);
        fc->ball_ds = *ds;
        fc->ball_have = 1;
        return 1;
    }
    if (sk_file_curled_model(f, model)) {
        fc->curled_pair = 1;
    }
    return 0;
}

void sk_file_note_begin(sk_fchar *fc)
{
    fc->ball_have = 0;
    fc->curled_pair = 0;
    fc->base_ball = 0;
    fc->super_ball_have = 0;    /* 1.0.0-beta2 */
}

int sk_file_curled_model(const sk_file *f, uint32_t model)
{
    uint32_t i, m = model & 0x1FFFFFFFu;
    for (i = 0; i < f->num_curled_models; i++) {
        if (f->curled_models[i] == m) {
            return 1;
        }
    }
    return 0;
}

void sk_file_note_pose(const sk_file *f, sk_fchar *fc, const sa1_charset *cs, int32_t object, const float *node_mtx, const float t[3])
{
    int sball = object >= 0 && object == f->super_ball_obj && f->have_xtree[SK_XT_SUPER_BALL];     /* 1.0.0-beta2: the Super ball's CPU pose */
    fc->ball_have = 0;
    fc->super_ball_have = 0;
    fc->curled_pair = object >= 0 && object == f->bt[SK_BT_CURLED].obj;
    if (object >= 0 && (sball || (object == f->ball_obj && f->have_tree[SK_TREE_BALL])) && (uint32_t)object < cs->objects.count) {
        fc->super_ball_have = sball;
        const sa1_object *o = &SA1_VEC(cs->objects, sa1_object)[object];
        uint32_t i;
        int k;
        for (i = 0; i < o->num_nodes; i++) {
            if (o->nodes[i].model >= 0) {
                for (k = 0; k < 12; k++) {
                    fc->ball_m[k] = node_mtx[12u * i + (uint32_t)k];
                }
                fc->ball_m[3] += t[0];
                fc->ball_m[7] += t[1];
                fc->ball_m[11] += t[2];
                memset(&fc->ball_ds, 0, sizeof fc->ball_ds);
                fc->ball_ds.hand = 1;
                fc->ball_ds.cmat[0] = fc->ball_ds.cmat[1] = fc->ball_ds.cmat[2] = fc->ball_ds.cmat[3] = 1.0f;
                fc->ball_have = 1;
                break;
            }
        }
    }
}

static int sk_on_foot(int32_t row)
{
    return (row >= 0 && row <= 13) || row == 20 || row == 30;      /* beta 1a's s_on_foot */
}

/* ---- 1.0.0-beta1b2 (lane jit-plant): D9 smoothed, the follower (sa1_skin_file.h sk_plant; also Mecha Sonic's, sa1_skin.c) ---------------------------------- */
void sk_plant_clear(sk_plant *pl)
{
    pl->after = 0;
    pl->have = 0;
    pl->root_have = 0;
    pl->reset_last = 0;
    pl->env_n = 0;
}

double sk_plant_follow(sk_plant *pl, double t, const float *root, int ev)
{
    int floor_style = pl->style == SK_PLANT_STYLE_FLOOR && pl->mode == 0, hyb = 0, hard = ev == SK_PLANT_EV_HARD, soft = ev == SK_PLANT_EV_SOFT, evp = 0;
    double g = floor_style ? SK_PLANT_GAIN_FLOOR : SK_PLANT_GAIN, gs = floor_style ? SK_PLANT_STILL_GAIN : SK_PLANT_STILL_GAIN_SKIN, tt = t, w = 0.0;
    double lo = 0.0, hi = 0.0;
    uint32_t k;
    if (pl->mode == 3 || pl->mode == 1) {
        hard = hard || soft;    /* tests: the lane's first follower and the tracker take T at once on every event */
        soft = 0;
    }
    if (pl->gain > 0.0 && pl->gain <= 1.0) {
        g = gs = pl->gain;      /* tests */
    } else if (pl->mode == 1) {
        g = gs = 0.2;
    } else if (pl->mode != 0) {
        g = gs = SK_PLANT_GAIN;
    }
    if (pl->tune_still > 0.0 && pl->tune_still <= 1.0) {
        gs = pl->tune_still;
    }
    if (soft) {
        pl->root_have = 0;      /* the root moved on through the pairs without the body (a jump's ball): its last step says nothing of this pair */
    }
    if (root != NULL) {
        double st[3];
        for (k = 0; k < 3u; k++) {
            st[k] = pl->root_have >= 1 ? (double)root[k] - pl->root[k] : 0.0;
        }
        if (pl->root_have >= 2) {
            double dx = st[0] - pl->step[0], dy = st[1] - pl->step[1], dz = st[2] - pl->step[2];
            if (!(dx * dx + dy * dy + dz * dz <= SK_PLANT_JUMP * SK_PLANT_JUMP)) {
                hard = 1;       /* off its own course: a respawn, a teleport (a NaN too) */
            }
        }
        if (pl->root_have >= 2) {
            /* how still the drawn root stands this pair: 1 under SK_PLANT_STILL units a pair, 0 from SK_PLANT_MOVING (a smoothstep between) */
            double sp = sqrt(st[0] * st[0] + st[1] * st[1] + st[2] * st[2]), u = (sp - SK_PLANT_STILL) / (SK_PLANT_MOVING - SK_PLANT_STILL);
            u = u < 0.0 ? 0.0 : (u > 1.0 ? 1.0 : u);
            w = sa1_finite((float)u) ? 1.0 - u * u * (3.0 - 2.0 * u) : 0.0;
        }
        for (k = 0; k < 3u; k++) {
            pl->step[k] = st[k];
            pl->root[k] = root[k];
        }
        pl->root_have = pl->root_have >= 1 ? 2 : 1;
    } else {
        pl->root_have = 0;
    }
    pl->still = w;
    if (!pl->have || hard || !sa1_finite((float)pl->s)) {
        pl->env_n = 0;
    }
    if (pl->mode == 2) {
        /* tests: the envelope of the last targets (contact once a stride), then the two stages */
        if (pl->env_n < SK_PLANT_ENV) {
            pl->env[pl->env_n++] = t;
        } else {
            memmove(pl->env, pl->env + 1, sizeof pl->env[0] * (SK_PLANT_ENV - 1u));
            pl->env[SK_PLANT_ENV - 1u] = t;
        }
        for (k = 0; k < pl->env_n; k++) {
            tt = pl->env[k] > tt ? pl->env[k] : tt;
        }
    }
    if (!pl->have || hard || !sa1_finite((float)pl->s) || !sa1_finite((float)pl->v) || !sa1_finite((float)pl->z1) || !sa1_finite((float)pl->z2) ||
        !sa1_finite((float)pl->a) || !sa1_finite((float)pl->lp)) {
        /* SK_PLANT_EV_HARD: T at once */
        pl->a = pl->s = pl->lp = tt;
        pl->z1 = pl->z2 = (pl->zc_ok ? pl->zc : 0.0) + tt;
        pl->v = 0.0;
        pl->ev_ex = 0.0;
        pl->have = 1;
        pl->resets++;
        pl->reset_last = 1;
        pl->after = SK_PLANT_EVENT_PAIRS;
        return pl->s;
    }
    pl->reset_last = 0;
    if (soft) {
        /* SK_PLANT_EV_SOFT: this pair exactly the shift the figure was last drawn with; from the next on toward T (the floor style at the event's gain) */
        double f0 = sa1_finite((float)pl->from) && fabs(pl->from) < 100.0 ? pl->from : pl->s;
        pl->a = pl->s = pl->lp = f0;
        pl->z1 = pl->z2 = (pl->zc_ok ? pl->zc : 0.0) + f0;
        pl->v = 0.0;
        pl->after = SK_PLANT_EVENT_PAIRS;
        pl->softs++;
        pl->ev_ex = 0.0;
        if (pl->ev_band && floor_style) {
            /* (b1b2-finish) how far the shift drawn last lies outside this pair's band: the band of the event's pairs starts that much wider */
            double over = f0 - (t + SK_PLANT_BAND_FLOAT), under = (t - SK_PLANT_BAND_SINK) - f0;
            pl->ev_ex = over > under ? over : under;
            pl->ev_ex = pl->ev_ex > 0.0 && pl->ev_ex < 100.0 ? pl->ev_ex : 0.0;
        }
        return pl->s;
    }
    g += (gs - g) * w;      /* a stand settles in a few pairs (no float after a stop) */
    if (pl->after > 0u) {
        pl->after--;
        if (floor_style || pl->mode != 0) {
            g = g > SK_PLANT_EVENT_GAIN ? g : SK_PLANT_EVENT_GAIN;
        } else {
            g = g > SK_PLANT_SOFT_GAIN_SKIN ? g : SK_PLANT_SOFT_GAIN_SKIN;
        }
        evp = 1;
    } else if (floor_style) {
        hyb = pl->zc_ok;
    }
    if (pl->mode == 1) {
        double sp = pl->s + pl->v, r = tt - sp;
        pl->s = sp + g * r;
        pl->v += g * g / (2.0 - g) * r;
        return pl->s;
    }
    pl->a += g * (tt - pl->a);
    pl->lp += g * (pl->a - pl->lp);
    if (hyb) {
        /* the floor style: the drawn height zc + S goes on as the last two pairs' did (damped by SK_PLANT_HYB_D), pulled the share SK_PLANT_HYB_K (all of it at a
           stand) toward the two stages' own S */
        double d = pl->zd > 0.0 ? pl->zd : SK_PLANT_HYB_D, kk = pl->zk > 0.0 ? pl->zk : SK_PLANT_HYB_K;
        double zp = pl->z1 + d * (pl->z1 - pl->z2), sz = zp - pl->zc;
        kk += (1.0 - kk) * w;
        pl->s = sz + kk * (pl->lp - sz);
    } else {
        pl->s = pl->lp;
    }
    /* the band: S within [T - lo, T + hi] at every pair (the lowest point at the game's step: GC, the Review's R.3 HIGH 1), but in an event's pairs (a clamp there
       is a step: the follower's own gain brings it in); the lane's first follower (mode 3, tests) had none */
    if (pl->mode == 0 && !evp) {
        lo = floor_style ? SK_PLANT_BAND_SINK : SK_PLANT_BAND_SKIN;
        hi = floor_style ? SK_PLANT_BAND_FLOAT : SK_PLANT_BAND_SKIN;
    } else if (pl->mode == 0 && evp && floor_style && pl->ev_band) {
        /* (b1b2-finish) a file skin's floor style: the band in an event's pairs too, wider by what the event's shift lay outside it, halved each pair */
        pl->ev_ex *= SK_PLANT_EV_BAND_DECAY;
        lo = SK_PLANT_BAND_SINK + pl->ev_ex;
        hi = SK_PLANT_BAND_FLOAT + pl->ev_ex;
    }
    if (pl->tune_band) {
        lo = pl->tune_lo;
        hi = pl->tune_hi;
    }
    if (lo > 0.0 || hi > 0.0) {
        double s0 = pl->s;
        pl->s = pl->s > t + hi ? t + hi : (pl->s < t - lo ? t - lo : pl->s);
        pl->clips += pl->s != s0;
    }
    if (!hyb) {
        pl->lp = pl->s;
    }
    pl->z2 = pl->z1;
    pl->z1 = (pl->zc_ok ? pl->zc : 0.0) + pl->s;
    return pl->s;
}

void sk_file_step(sk_fchar *fc, const sk_view *v)
{
    /* beta 1a's floor rule's share (D9): 1 at once in Sonic's rows on his feet (and after a pair that drew nothing of him), to 0 elsewhere in 4 pairs */
    float g = sk_on_foot(v->drive->row) ? 1.0f : 0.0f;
    if (!fc->last_drew || fc->cw < g) {
        fc->cw = g;
    } else if (fc->cw > g) {
        fc->cw = fc->cw - SK_GROUND_STEP < g ? g : fc->cw - SK_GROUND_STEP;
    }
    fc->pairs++;
    fc->last_row = v->drive->row;
    fc->last_steady = v->drive->steady;
    fc->last_linking = v->drive->linking;
}

int32_t sk_file_part_mesh(const sk_file *f, uint32_t model)
{
    uint32_t m = model & 0x1FFFFFFFu, t, i;
    if (m < f->base || m - f->base >= f->block_size) {
        return -1;
    }
    for (t = 0; t < SK_TREES; t++) {
        const sk_tree *tr = &f->tree[t];
        if (!f->have_tree[t]) {
            continue;
        }
        for (i = 0; i < tr->num_nodes; i++) {
            if (tr->nodes[i].model != 0u && (tr->nodes[i].model & 0x1FFFFFFFu) == m) {
                /* the base node it follows (body numbering: the caller adds 1 in a curled row); the ball: 0; the head: 22 */
                if (t == SK_TREE_CURLED) {
                    return i > 0u ? (int32_t)i - 1 : 0;
                }
                if (t == SK_TREE_HEAD) {
                    return 22;
                }
                return t == SK_TREE_BALL ? 0 : (int32_t)i;
            }
        }
    }
    /* 1.0.0-beta2 (b2-1c-lib): the extra trees, each at its own addresses (no part has a counterpart across the Super switch: gsa1_100_skins.md 3.12.4). The Super
       body and the aura file have the body's numbering; the Super ball follows the ball's; a RING / SHOES file's node j the j-th index its swap replaces
       (b2-1c-parts' walk: sk_parts_test_swap's first), -1 when the walk disagreed; the HEAD file node 22 */
    for (t = 0; t < SK_XTREES; t++) {
        const sk_tree *tr = &f->xtree[t];
        if (!f->have_xtree[t]) {
            continue;
        }
        for (i = 0; i < tr->num_nodes; i++) {
            if (tr->nodes[i].model != 0u && (tr->nodes[i].model & 0x1FFFFFFFu) == m) {
                if (t == SK_XT_SUPER_BALL) {
                    return 0;
                }
                if (t == SK_XT_HEAD) {
                    return 22;
                }
                if (t == SK_XT_RING || t == SK_XT_SHOE_R || t == SK_XT_SHOE_L) {
                    sk_parts_swap sw;
                    uint32_t s = t == SK_XT_RING ? SK_PARTS_SWAP_RING : (t == SK_XT_SHOE_R ? SK_PARTS_SWAP_SHOE_R : SK_PARTS_SWAP_SHOE_L);
                    if (f->px != NULL && sk_parts_test_swap(f->px, s, &sw) && sw.ok && sw.first >= 0 && i < sw.count) {
                        return sw.first + (int32_t)i;
                    }
                    return -1;
                }
                return (int32_t)i;
            }
        }
    }
    return -1;
}

const sa1_archive *sk_file_archive(const sk_file *f)
{
    return f != NULL && f->pics != NULL ? sa1k_pics_archive(f->pics) : NULL;
}

/* ---- the emit ------------------------------------------------------------------------------------------------------------------------------------- */
/* (sk_emit and sk_read: above sk_stitch_inputs, which reads the parts' triangles with them, 1.0.0-beta1b2) */

static int32_t sk_resolve(void *user, uint32_t texlist, uint32_t id, int32_t *archive)
{
    const sk_emit *e = (const sk_emit *)user;
    (void)texlist;
    *archive = (int32_t)(SA1_ARCHIVE_SKIN_FIRST + e->f->slot);
    if (e->f->pics == NULL) {
        return -1;
    }
    return sa1k_pics_position(e->f->pics, e->set, id);
}

static uint32_t sk_alpha(void *user, int32_t archive, int32_t index)
{
    const sk_emit *e = (const sk_emit *)user;
    (void)archive;
    return e->f->pics != NULL ? sa1k_pics_alpha(e->f->pics, index) : SA1_TEXALPHA_NONE;
}

/* ---- the pose (3.5) --------------------------------------------------------------------------------------------------------------------------------- */
/* 1: R_S(n) of every node of base tree bt (f->bt[bi]) this pair (known[n] 0: none) */
static void sk_pose_base(sa1_context *ctx, sk_fchar *fc, const sk_btree *bt, uint32_t bi, const sk_view *v, const sa1_charset *cs, double (*R)[9], uint8_t *known)
{
    const sa1k_drive *d = v->drive;
    const sa1_motion *mo = NULL;
    int32_t row = d->row, eval = 0;
    uint32_t n;
    int pass;
    /* D12's last agreeing pose of THIS tree (r1b-fix-lib: one slot per base tree; a shared one lost the body's after every curled pair) */
    double (*old)[9] = fc->eval_keep[bi < SK_BTREES ? bi : 0u];
    int32_t *have_old = &fc->eval_keep_have[bi < SK_BTREES ? bi : 0u];
    memset(known, 0, SK_BT_NODES);
    if (row >= 0 && (uint32_t)row < cs->num_actions && cs->actions[row].status == SA1_ACTION_OK && cs->actions[row].motion >= 0 &&
        (uint32_t)cs->actions[row].motion < cs->motions.count) {
        mo = &SA1_VEC(cs->motions, sa1_motion)[cs->actions[row].motion];
    }
    /* the drawn nodes */
    for (n = 0; n < bt->n; n++) {
        int32_t vi = bt->view[n];
        double a[9];
        if (vi < 0 || !v->have[vi]) {
            continue;
        }
        m3_of(v->mtx[vi], a);
        m3_rot(a, R[n]);
        /* RM.2: a worn foot rests 90 degrees from the plain one; a row with no key there keeps the plain rest */
        if (v->has_fix[vi] && mo != NULL && cs->actions[row].object == bt->obj && n < mo->num_nodes && mo->nodes[n].num_ang == 0u) {
            m3_mul(R[n], v->fix[vi], R[n]);
        }
        known[n] = 1;
    }
    /* (a) the frame table */
    for (n = 0; n < bt->n; n++) {
        int32_t c = bt->frame_of[n];
        double k[9];
        if (known[n] || c < 0 || known[c] != 1) {
            continue;
        }
        m3_t_mul(bt->rest_r[c], bt->rest_r[n], k);
        m3_mul(R[c], k, R[n]);
        known[n] = 2;
    }
    /* (b) libsa1's private evaluation of the drawn row at its frame, taken when it agrees with the world's own draw: every drawn node's turn against the anchor
       within SK_EVAL_AGREE degrees (MEASURED, skinfile_test SF2: the pair a row starts in is reported steady while the display still draws the link, 13 degrees
       off). D12, a link (or a pair the evaluation does not match): the (b) joints' relative turns between this tree's last pose drawn in full (old, below) and
       the new row's at its frame, by the share t in [0, 1] that best gives the drawn nodes' own turns (the game blends the two poses). No row known (Character
       Select, an emote): this tree's last pose drawn in full, else the rest's */
    if (mo != NULL && cs->actions[row].object == bt->obj && bt->anchor >= 0 && bt->view[bt->anchor] >= 0 && known[bt->anchor] == 1 && bt->n <= SK_BT_NODES) {
        int32_t obj = bt->obj, mot = cs->actions[row].motion;
        float frame = d->frame;
        if (!fc->inst_ok) {
            memset(&fc->inst, 0, sizeof fc->inst);
            fc->inst.kind = SA1_CHAR_SONIC;
            fc->inst_ok = sa1_instance_alloc(ctx, cs, &fc->inst) == SA1_OK;
        }
        if (fc->inst_ok && sa1_finite(frame) && frame >= 0.0f &&
            sa1_pose_evaluate(ctx, cs, &fc->inst, obj, mot, frame, SA1_POSE_MODEL_SPACE | SA1_POSE_NO_WELD) == SA1_OK) {
            double worst = 0.0;
            uint32_t a = (uint32_t)bt->anchor;
            for (n = 0; n < bt->n; n++) {
                double e9[9];
                m3_of_f(fc->inst.node_mtx + 12u * n, e9);
                m3_rot(e9, fc->eval_new[n]);
            }
            for (n = 0; n < bt->n; n++) {
                double wrel[9], erel[9], c;
                if (known[n] != 1 || n == a) {
                    continue;
                }
                m3_t_mul(R[a], R[n], wrel);
                m3_t_mul(fc->eval_new[a], fc->eval_new[n], erel);
                c = m3_angle(wrel, erel);
                if (c > worst) {
                    worst = c;
                }
            }
            if (worst <= SK_EVAL_AGREE) {
                eval = 1;
            } else if (*have_old) {
                /* the link: the share between the last agreeing pose and the new one that gives the drawn nodes' turns best */
                double best = 1e30, bt_t = 0.0;
                int k2;
                for (k2 = 0; k2 <= 20; k2++) {
                    double t = (double)k2 / 20.0, e = 0.0;
                    for (n = 0; n < bt->n; n++) {
                        double wrel[9], orel[9], nrel[9], brel[9];
                        if (known[n] != 1 || n == a) {
                            continue;
                        }
                        m3_t_mul(R[a], R[n], wrel);
                        m3_t_mul(old[a], old[n], orel);
                        m3_t_mul(fc->eval_new[a], fc->eval_new[n], nrel);
                        m3_slerp(orel, nrel, t, brel);
                        e += m3_angle(wrel, brel);
                    }
                    if (e < best) {
                        best = e;
                        bt_t = t;
                    }
                }
                eval = 2;
                fc->link_t = bt_t;
            }
            fc->eval_obj = obj;
            fc->eval_mot = mot;
            fc->eval_frame = frame;
        }
    }
    for (n = 0; n < bt->n; n++) {
        int32_t c = bt->below[n];
        double rel[9];
        if (known[n] || c < 0 || !known[c]) {
            continue;
        }
        if (eval == 1) {
            m3_t_mul(fc->eval_new[c], fc->eval_new[n], rel);
        } else if (eval == 2) {
            double orel[9], nrel[9];
            m3_t_mul(old[c], old[n], orel);
            m3_t_mul(fc->eval_new[c], fc->eval_new[n], nrel);
            m3_slerp(orel, nrel, fc->link_t, rel);
        } else if (*have_old) {
            m3_t_mul(old[c], old[n], rel);        /* held */
        } else {
            m3_t_mul(bt->rest_r[c], bt->rest_r[n], rel);
        }
        m3_mul(R[c], rel, R[n]);
        known[n] = 3;
    }
    if (eval == 1 || (eval == 2 && fc->link_t >= 1.0)) {
        /* the pose of the last pair drawn from the new row in full (agreeing, or the fit's share 1: the new row explains the drawn nodes best) is the next
           link's source (r1b-fix-lib, MEASURED with Sonic as a file: after a landing the first row is drawn this way, and the link that follows starts from it) */
        memcpy(old, fc->eval_new, sizeof fc->eval_keep[0]);
        *have_old = 1;
    }
    if (eval == 1) {
        memcpy(fc->eval_old, fc->eval_new, sizeof fc->eval_old);
        fc->eval_have = 1;
        fc->eval_bt = bt;
    }
    fc->eval_used = eval;
    /* any node still without one: from its parent, then (the root) from a child, by the rest's relative turn */
    for (pass = 0; pass < 2; pass++) {
        for (n = 0; n < bt->n; n++) {
            int32_t p = bt->parent[n];
            double k[9];
            if (known[n] || p < 0 || !known[p]) {
                continue;
            }
            m3_t_mul(bt->rest_r[p], bt->rest_r[n], k);
            m3_mul(R[p], k, R[n]);
            known[n] = 4;
        }
        for (n = 0; n < bt->n; n++) {
            uint32_t c;
            if (known[n]) {
                continue;
            }
            for (c = 0; c < bt->n; c++) {
                if (bt->parent[c] == (int32_t)n && known[c]) {
                    double k[9];
                    m3_t_mul(bt->rest_r[c], bt->rest_r[n], k);
                    m3_mul(R[c], k, R[n]);
                    known[n] = 4;
                    break;
                }
            }
        }
    }
}

/* the least of up . (W p) over the base's drawn models this pair (Sonic's own lowest point of the pose the world drew). fix-plant: as the world draws it, so a point
   the game's own welds move (a PL_JOIN_VERTEX destination of the base's object, types 1-3: sa1_pose.c puts it on its source, a point of another model counted
   here) is left out; a model past SK_LOW_MASK_PTS points keeps all of its */
#define SK_LOW_MASK_PTS 4096u
static double sk_low_live(const sk_btree *bt, const sk_view *v, const sa1_charset *cs, const double up[3])
{
    double low = 1e30;
    uint32_t n, p, i;
    uint8_t mask[SK_LOW_MASK_PTS / 8u];
    for (n = 0; n < bt->n; n++) {
        int32_t vi = bt->view[n];
        const sa1_model *md;
        const double *m;
        double a0, a1, a2, bb;
        int masked = 0;
        if (vi < 0 || !v->have[vi] || bt->model[n] < 0) {
            continue;
        }
        md = &SA1_VEC(cs->models, sa1_model)[bt->model[n]];
        m = v->mtx[vi];
        a0 = up[0] * m[0] + up[1] * m[4] + up[2] * m[8];
        a1 = up[0] * m[1] + up[1] * m[5] + up[2] * m[9];
        a2 = up[0] * m[2] + up[1] * m[6] + up[2] * m[10];
        bb = up[0] * m[3] + up[1] * m[7] + up[2] * m[11];
        for (i = 0; bt->obj >= 0 && cs->welds != NULL && md->num_points <= SK_LOW_MASK_PTS && i < cs->num_welds; i++) {
            const sa1_weld *w = &cs->welds[i];
            uint32_t k;
            if (w->object != bt->obj || w->type < 1u || w->type > 3u || w->dst_node != (int32_t)n || w->src_node < 0 || (uint32_t)w->src_node >= bt->n ||
                w->pairs == NULL) {
                continue;
            }
            if (!masked) {
                memset(mask, 0, sizeof mask);
                masked = 1;
            }
            for (k = 0; k < w->num_pairs; k++) {
                uint32_t b = w->pairs[2u * k + 1u];
                if (b < md->num_points) {
                    mask[b >> 3] |= (uint8_t)(1u << (b & 7u));
                }
            }
        }
        for (p = 0; md->points != NULL && p < md->num_points; p++) {
            double h;
            if (masked && (mask[p >> 3] & (1u << (p & 7u))) != 0u) {
                continue;
            }
            h = a0 * md->points[3u * p] + a1 * md->points[3u * p + 1u] + a2 * md->points[3u * p + 2u] + bb;
            if (h < low) {
                low = h;
            }
        }
    }
    return low;
}

/* fix-plant: the skin's lowest point along up of the pose D as the pair will draw it (gsa1_100_jitter.md 4.2's lm): a piece the stitch moves this pair counts with its
   points as sk_stitch_piece puts them (a met point on its source, halfway on its group's average, a held rim on its place), every other with its own; and the
   pose's height zc (the mean of its points along up, the floor style's drawn height). dp / drawn: the wearer's scratch for every part's matrix and whether it is
   drawn (as sk_emit_tree makes them); scratch: the stitch's (NULL or stitch 0: no stitch this pair) */
static double sk_plant_low(const sk_tree *t, const double (*D)[12], const double up[3], int stitch, uint32_t flags, uint8_t *scratch, double (*dp)[12],
                           uint8_t *drawn, double *zc, int *zc_ok)
{
    double lm = 1e30, zs = 0.0;
    uint32_t p, q, zn = 0;
    if (stitch && (scratch == NULL || t->num_parts > SK_FILE_NODES_MAX)) {
        stitch = 0;
    }
    for (p = 0; p < t->num_parts && p < SK_FILE_NODES_MAX; p++) {
        memcpy(dp[p], D[t->part_node[p]], sizeof dp[p]);
        drawn[p] = (uint8_t)sk_pts_ok(dp[p], t->part_pts[p], t->part_np[p], 0);
    }
    for (p = 0; p < t->num_parts && p < SK_FILE_NODES_MAX; p++) {
        const double *m = dp[p];
        const uint8_t *pts = t->part_pts[p];
        double a0, a1, a2, bb;
        if (!m34_finite(m, SK_FAR_POSE)) {
            continue;
        }
        if (stitch && drawn[p] && sk_stitch_piece(&t->st, &t->st_in, p, (const double (*)[12])dp, drawn, flags, scratch, NULL, NULL)) {
            pts = scratch;
        }
        a0 = up[0] * m[0] + up[1] * m[4] + up[2] * m[8];
        a1 = up[0] * m[1] + up[1] * m[5] + up[2] * m[9];
        a2 = up[0] * m[2] + up[1] * m[6] + up[2] * m[10];
        bb = up[0] * m[3] + up[1] * m[7] + up[2] * m[11];
        for (q = 0; q < t->part_np[p]; q++) {
            double h = a0 * rdf(pts + 12u * q) + a1 * rdf(pts + 12u * q + 4u) + a2 * rdf(pts + 12u * q + 8u) + bb;
            if (!(fabs(h) < SK_FAR_POSE)) {
                continue;
            }
            zs += h;
            zn++;
            if (h < lm) {
                lm = h;
            }
        }
    }
    *zc = zn > 0u ? zs / (double)zn : 0.0;
    *zc_ok = zn > 0u && sa1_finite((float)*zc);
    return lm;
}

/* 2-4: the file tree t's draw matrices this pair on base tree bt; D[i] for each node, ok[i] for a drawn part whose pose is finite. 0: nothing to draw (the
   anchor was not drawn: the hit blink, a ball pair) */
static int sk_pose_tree(const sk_file *f, sk_fchar *fc, const sk_tree *t, const sk_btree *bt, const double (*R)[9], const uint8_t *known, const sk_view *v,
                        double (*D)[12])
{
    double (*pos)[3] = fc->sc_pos, (*rf)[9] = fc->sc_rf;
    uint8_t *onp = fc->sc_onp;
    int32_t a = bt->anchor, P = bt->anchor_parent, vi = a >= 0 ? bt->view[a] : -1, x;
    uint32_t i, k;
    if (a < 0 || vi < 0 || !v->have[vi] || P < 0 || !known[P] || t->num_nodes > SK_FILE_NODES_MAX) {
        return 0;
    }
    for (i = 0; i < t->num_nodes; i++) {
        uint32_t s = i < bt->n ? i : 0u;
        double k9[9];
        if (i < bt->n && known[s]) {
            m3_mul_t(R[s], bt->rest_r[s], k9);
            m3_mul(k9, t->rest_r[i], rf[i]);
        } else if (t->nodes[i].parent >= 0) {
            /* a node past the base's tree: its parent's turn on its own rest */
            int32_t pp = t->nodes[i].parent;
            m3_mul_t(rf[pp], t->rest_r[pp], k9);
            m3_mul(k9, t->rest_r[i], rf[i]);
        } else {
            memcpy(rf[i], t->rest_r[i], sizeof rf[i]);
        }
    }
    /* the places: S's node P where the world drew the anchor, less S's own offset; F built out from there with its own offsets */
    memset(onp, 0, SK_FILE_NODES_MAX);
    {
        const double *w = v->mtx[vi];
        const double *o = bt->off[a];
        const double *r = R[P];
        if ((uint32_t)P >= t->num_nodes) {
            return 0;
        }
        pos[P][0] = w[3] - (r[0] * o[0] + r[1] * o[1] + r[2] * o[2]);
        pos[P][1] = w[7] - (r[3] * o[0] + r[4] * o[1] + r[5] * o[2]);
        pos[P][2] = w[11] - (r[6] * o[0] + r[7] * o[1] + r[8] * o[2]);
        onp[P] = 1;
    }
    for (x = P; t->nodes[x].parent >= 0; x = t->nodes[x].parent) {
        int32_t pp = t->nodes[x].parent;
        const double *r = rf[pp], *s = t->rest_s[pp], *o = t->nodes[x].off;
        double l[3];
        l[0] = s[0] * o[0] * f->scale;
        l[1] = s[1] * o[1] * f->scale;
        l[2] = s[2] * o[2] * f->scale;
        pos[pp][0] = pos[x][0] - (r[0] * l[0] + r[1] * l[1] + r[2] * l[2]);
        pos[pp][1] = pos[x][1] - (r[3] * l[0] + r[4] * l[1] + r[5] * l[2]);
        pos[pp][2] = pos[x][2] - (r[6] * l[0] + r[7] * l[1] + r[8] * l[2]);
        onp[pp] = 1;
    }
    for (i = 0; i < t->num_nodes; i++) {
        int32_t pp = t->nodes[i].parent;
        if (onp[i]) {
            continue;
        }
        if (pp < 0) {
            pos[i][0] = pos[P][0];
            pos[i][1] = pos[P][1];
            pos[i][2] = pos[P][2];
        } else {
            const double *r = rf[pp], *s = t->rest_s[pp], *o = t->nodes[i].off;
            double l[3];
            l[0] = s[0] * o[0] * f->scale;
            l[1] = s[1] * o[1] * f->scale;
            l[2] = s[2] * o[2] * f->scale;
            pos[i][0] = pos[pp][0] + r[0] * l[0] + r[1] * l[1] + r[2] * l[2];
            pos[i][1] = pos[pp][1] + r[3] * l[0] + r[4] * l[1] + r[5] * l[2];
            pos[i][2] = pos[pp][2] + r[6] * l[0] + r[7] * l[1] + r[8] * l[2];
        }
    }
    for (i = 0; i < t->num_nodes; i++) {
        const double *s = t->rest_s[i];
        for (k = 0; k < 3u; k++) {
            D[i][4u * k + 0u] = rf[i][3u * k + 0u] * s[0] * f->scale;
            D[i][4u * k + 1u] = rf[i][3u * k + 1u] * s[1] * f->scale;
            D[i][4u * k + 2u] = rf[i][3u * k + 2u] * s[2] * f->scale;
            D[i][4u * k + 3u] = pos[i][k];
        }
    }
    return 1;
}

/* ---- the append ------------------------------------------------------------------------------------------------------------------------------------- */
/* one part (or its shell) into b; v0: its first vertex, SK_STITCH_NOT_DRAWN when nothing was emitted */
static sa1_status sk_emit_part(sa1_context *ctx, const sk_file *f, const sk_tree *t, uint32_t p, const double m[12], const sa1_draw_state *ds, uint32_t set,
                               sa1_meshbuf *b, const uint8_t *snap_pts, const uint8_t *snap_nrm, int glow, uint32_t *v0, uint32_t *tris)
{
    sk_emit e;
    sa1_emit_info ei;
    uint32_t node = t->part_node[p], nn0 = b->nn, nt0 = b->nt, k;
    sa1_status st;
    e.f = f;
    e.set = set;
    memset(&ei, 0, sizeof ei);
    ei.reader = sk_read;
    ei.user = &e;
    ei.ds = ds;
    ei.ctx = ctx;
    ei.texlist = f->base;           /* one constant for every part (RM.8's anchor test) */
    ei.depth = (int32_t)t->nodes[node].depth + 1;
    if (!glow) {
        ei.resolve = sk_resolve;
        ei.textured = 1;
        ei.source = SA1_SOURCE_CHARACTER;
        ei.tex_alpha = sk_alpha;
    } else {
        ei.source = SA1_SOURCE_MODEL;
    }
    if (snap_pts != NULL) {
        const uint8_t *mp = sk_read(&e, t->nodes[node].model, 0x28u);
        uint32_t nmat = mp != NULL ? sa1_rd16(mp + 22) : 0u;
        ei.snap = 1;
        ei.snap_pts = snap_pts;
        ei.snap_nrm = snap_nrm;
        ei.snap_np = t->part_np[p];
        ei.snap_nmat = nmat;
        ei.snap_mats = glow ? t->glow_mats : (mp != NULL && nmat != 0u ? sk_read(&e, sa1_rd32(mp + 16), 20u * nmat) : NULL);
        if (!glow && nmat != 0u && ei.snap_mats == NULL) {
            ei.snap = 0;        /* (the parser bounded it: never; read live then) */
        }
    }
    st = sa1_pose_emit_model_ex(ctx, b, &ei, t->nodes[node].model, m);
    *v0 = b->nn > nn0 ? b->node_v[2u * nn0] : SK_STITCH_NOT_DRAWN;
    if (glow) {
        for (k = nn0; k < b->nn; k++) {
            b->node_fl[k] |= (uint8_t)SA1_NODE_SKIN_GLOW;
        }
    }
    if (tris != NULL) {
        *tris += b->nt - nt0;
    }
    return st == SA1_ERR_OUT_OF_MEMORY ? st : SA1_OK;
}

/* the draw state of the shell of the game's aura pass `pass` (D6, as Metal's): in glow_rgb, or the passes' own colours (GLOW_GAME, or no colour).
   1.0.0-beta2 (b2-1c-lib, D-1c-4): a hook's view may name another colour (v->glow_rgb: a Super pair's super_glow) or the passes' own (SK_GLOW_GAME); sk_view_of
   leaves both unset, so every beta 1b2 draw is the same */
static void sk_glow_state(const sk_file *f, const sk_view *v, uint32_t pass, sa1_draw_state *gs)
{
    const double *rgb = v->glow_rgb != NULL ? v->glow_rgb : f->glow_rgb;
    int game = (v->glow_how & SK_GLOW_GAME) != 0u || (v->anim & SA1_SKIN_ANIM_GLOW_GAME) != 0u || !(rgb[0] > 0.0 || rgb[1] > 0.0 || rgb[2] > 0.0);
    const float *c = v->glow_cmat[pass];
    double gg = c[2] > 0.0f ? (double)c[2] : 0.0, bb = c[3] > 0.0f ? (double)c[3] : 0.0;
    memset(gs, 0, sizeof *gs);
    gs->material = 1;
    gs->cmat[0] = 1.0f;
    if (game) {
        gs->cmat[1] = (float)((c[1] > 0.0f ? (double)c[1] : 0.0) / 2.3);
        gs->cmat[2] = (float)(gg / 2.3);
        gs->cmat[3] = (float)(bb / 2.3);
    } else {
        gs->cmat[1] = (float)((rgb[0] * bb + (1.0 - rgb[0]) * gg) / 2.3);
        gs->cmat[2] = (float)((rgb[1] * bb + (1.0 - rgb[1]) * gg) / 2.3);
        gs->cmat[3] = (float)((rgb[2] * bb + (1.0 - rgb[2]) * gg) / 2.3);
    }
}

/* the capture's golden T2 (sa1_capture.c cap_gold_complement: each corner colour mirrored about its own max + min) on triangles [t0, t1), when the view asks
   (SK_GLOW_GOLD: a Super pair with the golden charge, D-1c-4; host code on the skin's own vertices, not game logic) */
static void sk_gold(const sk_view *v, sa1_meshbuf *b, uint32_t t0, uint32_t t1)
{
    uint32_t t, k;
    if (!(v->glow_how & SK_GLOW_GOLD) || b->col == NULL) {
        return;
    }
    for (t = t0; t < t1; t++) {
        for (k = 0; k < 3u; k++) {
            uint8_t *p = b->col + 12u * t + 4u * k;
            uint32_t mx = p[0], mn = p[0];
            if (p[1] > mx) mx = p[1];
            if (p[2] > mx) mx = p[2];
            if (p[1] < mn) mn = p[1];
            if (p[2] < mn) mn = p[2];
            p[0] = (uint8_t)(mx + mn - p[0]);
            p[1] = (uint8_t)(mx + mn - p[1]);
            p[2] = (uint8_t)(mx + mn - p[2]);
        }
    }
}

/* the head copy this pair for a part of np points (beta 1c's quills hook, sa1_skin_file.h; NULL in beta 1b): np points then np normals, NULL: the model's */
static const uint8_t *sk_quills_of(const sk_file *f, sk_fchar *fc, const sk_view *v, uint32_t np)
{
    uint32_t qn = 0;
    const uint8_t *q;
    if (f->hooks->quills == NULL) {
        return NULL;
    }
    q = f->hooks->quills(f, fc, v, &qn);
    return q != NULL && qn == np ? q : NULL;
}

/* [RS2.12] a part, shell, head or ball left out of this pair: counted, one line a wearer */
static void sk_left_out(sa1_context *ctx, sk_fchar *fc, const sk_view *v, uint32_t n)
{
    if (n == 0u) {
        return;
    }
    fc->bad_pairs += n;
    if (!fc->said_bad) {
        sa1_log(ctx, SA1_LOG_WARN, "skin %s: a part's pose is not finite or reaches past 1e6 units: left out of the pair", v->ident);
        fc->said_bad = 1;
    }
}

/* the drawn parts of tree t at D (per node), stitched (D13), then their shells in the game's aura passes (D6). shown (the BODY only, beta 1c's upgrades hook;
   NULL or all 0 in beta 1b): a part whose shown[] is not 0 is left out, a piece takes its place. [RS2.12] a part whose posed points are not all finite and within
   1e6 units is left out of the pair (and is not drawn for the stitch); stitched or head-copy points that fail are replaced by the part's own (which passed) */
/* 1.0.0-beta2 (b2-1c-lib): set the pictures' set (SA1_SKIN_SET_BASE; a Super tree SA1_SKIN_SET_SUPER), tree_i SK_TREE_* or SK_FR_XTREE(x) (its record in
   fr_xv0); the shells take the view's colours and its gold (sk_glow_state, sk_gold: nothing new with sk_view_of's view) */
static sa1_status sk_emit_tree(sa1_context *ctx, const sk_file *f, sk_fchar *fc, const sk_tree *t, const double (*D)[12], const sk_view *v,
                               const sa1_draw_state *ds, sa1_meshbuf *b, uint32_t idx, uint32_t tree_i, const uint8_t *shown, uint32_t set)
{
    double (*Dp)[12] = fc->sc_dp, largest = 0.0;
    uint8_t *drawn = fc->sc_drawn;
    uint32_t *v0 = fc->sc_v0, *gv0 = fc->sc_gv0, p, sealed = 0, pass, tris = 0, bad = 0, ndrawn = 0;
    int stitch = t->st_ok && !(v->anim & SA1_SKIN_ANIM_NO_STITCH) && fc->scratch != NULL, half = (v->anim & SA1_SKIN_ANIM_STITCH_HALF) != 0u;
    /* 1.0.0-beta1b2 (jit-weld's CONTRACT.md 2): the stitch's flags, and what it did to the parts this pair (the shells not counted) */
    uint32_t flags = (half ? SK_STITCH_F_HALF : 0u) | ((v->anim & SA1_SKIN_ANIM_NO_RIMS) ? SK_STITCH_F_NO_RIMS : 0u);
    sk_stitch_stats ss;
    sa1_status st;
    memset(&ss, 0, sizeof ss);
    for (p = 0; p < t->num_parts && p < SK_FILE_NODES_MAX; p++) {
        memcpy(Dp[p], D[t->part_node[p]], sizeof Dp[p]);
        v0[p] = SK_STITCH_NOT_DRAWN;
        if (shown != NULL && shown[p] != 0u) {
            drawn[p] = 0;       /* beta 1c: an upgrade's piece stands in */
            continue;
        }
        drawn[p] = (uint8_t)sk_pts_ok(Dp[p], t->part_pts[p], t->part_np[p], fc->test_nan_part == p + 1u);
        bad += !drawn[p];
        ndrawn += drawn[p];
    }
    sk_left_out(ctx, fc, v, bad);
    for (p = 0; p < t->num_parts && p < SK_FILE_NODES_MAX; p++) {
        const uint8_t *sp = NULL, *sn = NULL, *q;
        uint32_t np = t->part_np[p];
        if (!drawn[p]) {
            continue;
        }
        if (tree_i == SK_TREE_BODY && t->part_node[p] == 22u && (q = sk_quills_of(f, fc, v, np)) != NULL) {
            sp = q;             /* beta 1c: the head copy (D17) */
            sn = t->part_nrm[p] != NULL ? q + 12u * np : NULL;
        } else if (stitch && sk_stitch_piece_ex(&t->st, &t->st_in, p, (const double (*)[12])Dp, drawn, flags, fc->scratch, fc->scratch + 12u * np, &ss)) {
            sp = fc->scratch;
            sn = t->part_nrm[p] != NULL ? fc->scratch + 12u * np : NULL;
        }
        if (sp != NULL && !sk_pts_ok(Dp[p], sp, np, 0)) {
            sp = sn = NULL;
        }
        st = sk_emit_part(ctx, f, t, p, Dp[p], ds, set, b, sp, sn, 0, &v0[p], &tris);
        if (st != SA1_OK) {
            return st;
        }
    }
    if (stitch) {
        sealed = sk_stitch_seal(&t->st, flags, v0, b->nv, b->pos, b->nrm);
        largest = ss.largest > ss.rim_largest ? ss.largest : ss.rim_largest;
    }
    if (tree_i < SK_TREES) {
        for (p = 0; p < t->num_parts && p < 256u; p++) {
            fc->fr_v0[idx][tree_i][p] = v0[p];
        }
        fc->fr_parts[idx] = t->num_parts;
    } else if (tree_i < SK_TREES + SK_XTREES) {
        for (p = 0; p < t->num_parts && p < 256u; p++) {
            fc->fr_xv0[idx][p] = v0[p];         /* 1.0.0-beta2: an extra tree's record (one a pair: the Super body) */
        }
        fc->fr_parts[idx] = t->num_parts;
    }
    fc->frame.parts += ndrawn;
    fc->frame.triangles += tris;
    fc->frame.stitch_sealed += sealed;
    fc->frame.rims_held += ss.rims;
    if ((sealed != 0u || ss.rims != 0u) && !fc->said_stitch) {
        sk_stitch_say_pair_ex(ctx, v->ident, &t->st, flags, sealed, ss.rims, largest);
        fc->said_stitch = 1;
    }
    /* the glow: the parts again, one shell for each pass the game drew of Sonic's aura (D6, as Metal's): in glow_rgb, or the passes' own colours (GLOW_GAME, or no colour) */
    if ((v->anim & SA1_SKIN_ANIM_GLOW) && v->glow_n > 0 && t->glow != NULL && (f->hooks->aura == NULL || !(fc->aura_drew = f->hooks->aura(ctx, f, fc, v, b) != 0))) {
        for (pass = 0; pass < (uint32_t)v->glow_n && pass < 3u; pass++) {
            sa1_draw_state gs;
            sk_glow_state(f, v, pass, &gs);
            bad = 0;
            for (p = 0; p < t->num_parts && p < SK_FILE_NODES_MAX; p++) {
                const uint8_t *sp = t->glow_pts[p] + 12u * t->part_np[p] * pass;
                gv0[p] = SK_STITCH_NOT_DRAWN;
                if (!drawn[p]) {
                    continue;
                }
                if (!sk_pts_ok(Dp[p], sp, t->part_np[p], 0)) {
                    bad++;
                    continue;
                }
                if (stitch && t->st_glow_pts != NULL &&
                    sk_stitch_piece(&t->st, &t->st_glow[pass], p, (const double (*)[12])Dp, drawn, flags, fc->scratch, fc->scratch + 12u * t->part_np[p], NULL) &&
                    sk_pts_ok(Dp[p], fc->scratch, t->part_np[p], 0)) {
                    sp = fc->scratch;
                }
                {
                    uint32_t gt0 = b->nt;
                    st = sk_emit_part(ctx, f, t, p, Dp[p], &gs, set, b, sp, t->glow_nrm[p], 1, &gv0[p], NULL);
                    if (st != SA1_OK) {
                        return st;
                    }
                    sk_gold(v, b, gt0, b->nt);      /* 1.0.0-beta2: SK_GLOW_GOLD only */
                }
            }
            sk_left_out(ctx, fc, v, bad);
            if (stitch) {
                sk_stitch_seal(&t->st, flags, gv0, b->nv, b->pos, NULL);
            }
        }
    }
    return SA1_OK;
}

sa1_status sk_file_append(sa1_context *ctx, const sk_file *f, sk_fchar *fc, const sk_view *v, const sa1_charset *cs, sa1_meshbuf *b)
{
    double (*R)[9] = fc->sc_r, (*D)[12] = fc->sc_d;
    uint8_t *known = fc->sc_known;
    uint32_t idx = fc->fr_n & 1u, tree;
    const sk_btree *bt;
    const sk_tree *t;
    sa1_draw_state ds;
    sa1_status st;
    int drew = 0, super = 0;
    memset(&fc->frame, 0, sizeof fc->frame);
    fc->frame.struct_size = sizeof fc->frame;
    fc->frame.pairs = fc->pairs;
    fc->frame.aura_passes = (uint32_t)(v->glow_n > 0 ? v->glow_n : 0);
    fc->fr_tree[idx] = -1;
    fc->fr_parts[idx] = 0;
    fc->fr_have_up[idx] = v->have_up;
    memcpy(fc->fr_up[idx], v->up, sizeof fc->fr_up[idx]);
    fc->aura_drew = 0;
    if (f->hooks->super_pair != NULL && f->hooks->super_pair(ctx, f, fc, v, cs, b)) {
        /* beta 1c (1.0.0-beta2): a Super pair. The hook drew the SUPER_BODY through sk_file_pose / _plant / _emit (which name its tree in fr_tree, so the 60 Hz
           frames seal it and D9 sees the switch as a change of tree) and the SUPER_BALL, or let the game's Super ball pass */
        fc->frame.super_pair = 1u;
        super = 1;
        drew = fc->fr_tree[idx] >= 0;
        goto record;
    }
    if (v->have_ds) {
        ds = *v->ds;
    } else {
        memset(&ds, 0, sizeof ds);
        ds.hand = 1;
        ds.cmat[0] = ds.cmat[1] = ds.cmat[2] = ds.cmat[3] = 1.0f;
    }
    /* the body, or the CURLED file with meshes in the world's curled rows (else the body on the curled draws) */
    tree = (fc->curled_pair && f->have_tree[SK_TREE_CURLED] && f->bt[SK_BT_CURLED].obj >= 0) ? SK_TREE_CURLED : SK_TREE_BODY;
    bt = &f->bt[tree == SK_TREE_CURLED ? SK_BT_CURLED : SK_BT_BODY];
    t = &f->tree[tree];
    if (f->have_tree[tree]) {
        sk_pose_base(ctx, fc, bt, tree == SK_TREE_CURLED ? SK_BT_CURLED : SK_BT_BODY, v, cs, R, known);
        drew = sk_pose_tree(f, fc, t, bt, (const double (*)[9])R, known, v, D);
    }
    if (drew) {
        const uint8_t *shown = NULL;
        /* D9, the plant (1.0.0-beta1b2, gsa1_100_jitter.md 4.2 and the owner's answers 44-45): the figure along Sonic's up by S, which follows its target T smoothly
           (sk_plant_follow). T: Sonic's own lowest point of the pose as the world draws it (sk_low_live) minus the skin's as the stitch draws it (sk_plant_low): its
           feet where his are, his bob kept, never snapped to the floor; with SA1_SKIN_ANIM_PLANT_FLOOR also on the floor through the drawn root in his rows on his feet
           (beta 1b's rule, its share cw), followed in the floor style (Mecha Sonic's). Events (fix-plant): T at once on the first drawn pair and a jump of the drawn
           root; on from the shift last drawn after a pair without the body (the ball carried it), at a change of tree and at a landing of PLANT_FLOOR. [RS2.12] a
           part RS2.12 will leave out (its matrix past 1e6) and a point not finite or past 1e6 never count */
        /* 1.0.0-beta2 (b2-1c-lib): the block moved into sk_file_plant (the same steps in the same order: T from sk_low_live of the drawn base tree; the skin's
           lowest point as the stitch draws it, sk_plant_low (fix-plant: a point the stitch puts on another piece's never sets the feet; also with NO_STITCH); the
           events: on from the shift last drawn after a pair without the body, at a change of tree, at a landing of PLANT_FLOOR; out of the base's own ball
           standing, T at once (b1b2-finish); PLANT_FLOOR's band in an event's pairs too), so a Super pair plants its SUPER_BODY by the same rule */
        sk_file_plant(f, fc, t, (int32_t)tree, v, (v->anim & SA1_SKIN_ANIM_NO_PLANT) ? 1e30 :
                      sk_low_live(&f->bt[fc->curled_pair && f->bt[SK_BT_CURLED].obj >= 0 ? SK_BT_CURLED : SK_BT_BODY], v, cs, v->up), 1, D);
        fc->frame.curled = tree == SK_TREE_CURLED;
        /* beta 1c's upgrades hook (sa1_skin_file.h; NULL in beta 1b: the plain parts, whatever the world shows) */
        if (tree == SK_TREE_BODY && f->hooks->upgrades != NULL) {
            memset(fc->sc_shown, 0, sizeof fc->sc_shown);
            fc->frame.upg_shown = f->hooks->upgrades(f, fc, v, fc->sc_shown);
            shown = fc->sc_shown;
        }
        st = sk_emit_tree(ctx, f, fc, t, (const double (*)[12])D, v, &ds, b, idx, tree, shown, SA1_SKIN_SET_BASE);
        if (st != SA1_OK) {
            return st;
        }
        fc->fr_tree[idx] = (int32_t)tree;
        /* beta 1c's pieces in place of the parts the upgrades hook left out (NULL in beta 1b) */
        if (shown != NULL && f->hooks->pieces != NULL) {
            st = f->hooks->pieces(ctx, f, fc, v, (const double (*)[12])D, shown, &ds, b);
            if (st != SA1_OK) {
                return st;
            }
        }
        /* the HEAD file at node 22, for a body without a head mesh (the head copy of beta 1c's quills hook when it answers), and its shells in the game's aura
           passes as the body's (D6) */
        if (tree == SK_TREE_BODY && f->have_tree[SK_TREE_HEAD] && t->num_nodes > 22u && f->tree[SK_TREE_HEAD].num_parts != 0u) {
            const sk_tree *h = &f->tree[SK_TREE_HEAD];
            const uint8_t *q = sk_quills_of(f, fc, v, h->part_np[0]), *qn = NULL;
            double hm[12];
            uint32_t hv0, pass;
            m34_mul(D[22], h->rest_m[h->part_node[0]], hm);
            if (q != NULL && !sk_pts_ok(hm, q, h->part_np[0], 0)) {
                q = NULL;
            }
            if (q != NULL && h->part_nrm[0] != NULL) {
                qn = q + 12u * h->part_np[0];
            }
            if (sk_pts_ok(hm, h->part_pts[0], h->part_np[0], 0)) {
                st = sk_emit_part(ctx, f, h, 0, hm, &ds, SA1_SKIN_SET_BASE, b, q, qn, 0, &hv0, &fc->frame.triangles);
                if (st != SA1_OK) {
                    return st;
                }
                fc->frame.parts++;
                if ((v->anim & SA1_SKIN_ANIM_GLOW) && v->glow_n > 0 && h->glow != NULL && !fc->aura_drew) {     /* 1.0.0-beta2: the shells unless the aura hook drew */
                    for (pass = 0; pass < (uint32_t)v->glow_n && pass < 3u; pass++) {
                        const uint8_t *sp = h->glow_pts[0] + 12u * h->part_np[0] * pass;
                        sa1_draw_state gs;
                        sk_glow_state(f, v, pass, &gs);
                        if (!sk_pts_ok(hm, sp, h->part_np[0], 0)) {
                            sk_left_out(ctx, fc, v, 1u);
                            continue;
                        }
                        st = sk_emit_part(ctx, f, h, 0, hm, &gs, SA1_SKIN_SET_BASE, b, sp, h->glow_nrm[0], 1, &hv0, NULL);
                        if (st != SA1_OK) {
                            return st;
                        }
                    }
                }
            } else {
                sk_left_out(ctx, fc, v, 1u);
            }
        }
    }
    /* the BALL at the world's ball matrix: D = W_ball inv(W0_Sball) diag(scale) W0_Fball (the host's scale about the ball's root, as the body's). 1.0.0-beta2: not at
       the world's Super ball (super_ball_have: the super hook's SUPER_BALL) */
    if (fc->ball_have && !fc->super_ball_have && f->have_tree[SK_TREE_BALL] && f->tree[SK_TREE_BALL].num_parts != 0u) {
        const sk_tree *bl = &f->tree[SK_TREE_BALL];
        double m[12], sr[12];
        uint32_t bv0, k;
        for (k = 0; k < 12u; k++) {
            sr[k] = bl->rest_m[bl->part_node[0]][k] * f->scale;
        }
        m34_mul(fc->ball_m, f->ball_rest_inv, m);
        m34_mul(m, sr, m);
        /* fix-plant (SK_PLANT_EV_SOFT): the ball carries the plant's shift, so the figure takes no step of it going into the ball or coming out: the body's own shift
           in a pair that draws both, else the body's last eased to 0 in two stages over the ball's pairs (NO_PLANT: 0, the ball where the world puts it) */
        if (drew) {
            fc->ball_a = fc->ball_s = fc->last_shift;
        } else if (fc->ball_from_body) {
            fc->ball_a = fc->ball_s = (v->anim & SA1_SKIN_ANIM_NO_PLANT) ? 0.0 : fc->pl.s;
        } else {
            fc->ball_a += SK_PLANT_GAIN * (0.0 - fc->ball_a);
            fc->ball_s += SK_PLANT_GAIN * (fc->ball_a - fc->ball_s);
        }
        if (!sa1_finite((float)fc->ball_s) || !(fabs(fc->ball_s) < 100.0) || (v->anim & SA1_SKIN_ANIM_NO_PLANT)) {
            fc->ball_a = fc->ball_s = 0.0;
        }
        if (fc->ball_s != 0.0) {
            m[3] += fc->ball_s * v->up[0];
            m[7] += fc->ball_s * v->up[1];
            m[11] += fc->ball_s * v->up[2];
        }
        if (sk_pts_ok(m, bl->part_pts[0], bl->part_np[0], 0)) {
            st = sk_emit_part(ctx, f, bl, 0, m, &fc->ball_ds, SA1_SKIN_SET_BASE, b, NULL, NULL, 0, &bv0, &fc->frame.triangles);
            if (st != SA1_OK) {
                return st;
            }
            fc->frame.ball = 1;
        } else {
            sk_left_out(ctx, fc, v, 1u);
        }
    }
record:
    fc->fr_buf[idx] = b;
    fc->fr_nv[idx] = b->nv;
    fc->fr_n++;
    fc->last_drew = drew || fc->frame.ball;
    fc->super_last = super;                                 /* 1.0.0-beta2: sa1k_trail_on's rule (D-1c-4) */
    fc->pl_tree = drew ? (int32_t)fc->fr_tree[idx] : -1;    /* 1.0.0-beta1b2: a pair without the body (the ball, the hit blink): an event at the next */
    fc->ball_last = !drew && fc->frame.ball;
    fc->base_ball_last = !drew && !fc->frame.ball && fc->base_ball;     /* (b1b2-finish) */
    fc->ball_from_body = drew;
    if (!fc->frame.ball && drew) {
        fc->ball_a = fc->ball_s = fc->last_shift;
    }
    if ((drew || fc->frame.ball) && !fc->said_drawn && fc->fr_n >= 2u) {
        /* 1.0.0-beta1b2: the plant's words (gsa1_100_jitter.md 9), from the wearer's second append on (its first is the create's pose, made before a host's option arrives) */
        sa1_log(ctx, SA1_LOG_INFO, "skin %s: drawn from its files: %u parts, %u triangles this pair%s, %u points stitched, %u rim points held, feet %s", v->ident,
                (unsigned)fc->frame.parts, (unsigned)fc->frame.triangles, fc->frame.ball ? " (the ball)" : "", (unsigned)fc->frame.stitch_sealed,
                (unsigned)fc->frame.rims_held, (v->anim & SA1_SKIN_ANIM_NO_PLANT) ? "off" : ((v->anim & SA1_SKIN_ANIM_PLANT_FLOOR) ? "always on the floor (smooth)" :
                "like Sonic's own (smooth)"));
        fc->said_drawn = 1;
    }
    return SA1_OK;
}

/* ---- the 60 Hz frames (sa1k_frame's twin) ------------------------------------------------------------------------------------------------------------
 * 1.0.0-beta1b2 (lane jit-plant, gsa1_100_jitter.md 4.1 F1): NO PUSH between two pairs any more. Beta 1a-1b moved every part here so that the lowest drawn point
 * lay on the line between the two pairs' own; the lowest point jumps from one foot to the other, so that shook the whole figure at the pair rate (MEASURED 3-5
 * times plain Sonic's height jerk, more the faster Garry's Mod draws: the owner's "jittery and stilted"). The plant's shift is in each part's matrix of a pair
 * (sk_file_append), so render_interp carries it smoothly. What stays: the seal again at the frame's vertices (D13) */
void sk_file_frame(sa1_context *ctx, const sk_file *f, sk_fchar *fc, uint32_t anim, const char *ident, const sa1_meshbuf *prev, const sa1_meshbuf *cur,
                   float alpha, float *vpos, float *vnrm)
{
    int32_t i0 = -1, i1 = -1, k;
    if (ctx == NULL || f == NULL || fc == NULL || prev == NULL || cur == NULL || vpos == NULL || !(alpha > 0.0f) || !(alpha < 1.0f) || cur->node_v == NULL ||
        cur->node_model == NULL || cur->node_fl == NULL) {
        return;
    }
    for (k = 0; k < 2; k++) {
        if (fc->fr_buf[k] == cur && fc->fr_nv[k] == cur->nv) {
            i1 = k;
        }
        if (fc->fr_buf[k] == prev && fc->fr_nv[k] == prev->nv) {
            i0 = k;
        }
    }
    if (fc->fr_n < 2u || i1 < 0 || i0 < 0 || i0 == i1) {
        return;
    }
    /* the seal again, at the frame's vertices (D13); its self-check line, once a wearer, with the plant's words (gsa1_100_jitter.md 9) */
    if (!(anim & SA1_SKIN_ANIM_NO_STITCH) && fc->fr_tree[i1] >= 0 && fc->fr_tree[i1] < (int32_t)(SK_TREES + SK_XTREES)) {
        /* 1.0.0-beta2: a record of an extra tree (SK_FR_XTREE: a Super pair's SUPER_BODY) seals with its own tables and first vertices */
        int32_t ti = fc->fr_tree[i1];
        const sk_tree *t = ti < (int32_t)SK_TREES ? &f->tree[ti] : &f->xtree[ti - (int32_t)SK_TREES];
        const uint32_t *fv0 = ti < (int32_t)SK_TREES ? fc->fr_v0[i1][ti] : fc->fr_xv0[i1];
        if (t->st_ok && fc->fr_parts[i1] == t->num_parts) {
            /* fix-plant (jit-weld's CONTRACT.md 8): the flags with NO_RIMS, and the held rims put on this frame's own drawing of the piece they are held to (GW2
               between pairs: render_interp lerps a rim's local point while it slerps the two pieces apart) */
            uint32_t fflags = ((anim & SA1_SKIN_ANIM_STITCH_HALF) != 0u ? SK_STITCH_F_HALF : 0u) | ((anim & SA1_SKIN_ANIM_NO_RIMS) != 0u ? SK_STITCH_F_NO_RIMS : 0u);
            uint32_t sealed = sk_stitch_seal(&t->st, fflags, fv0, cur->nv, vpos, vnrm);
            fc->frame_rims += sk_stitch_rims_frame(ctx, &t->st, fflags, fv0, cur->nv, vpos);
            fc->frames_sealed++;
            if (sealed != 0u && !fc->said_frames) {
                sk_stitch_say_frames_ex(ctx, ident, sealed, (anim & SA1_SKIN_ANIM_NO_PLANT) ? "no push (the plant is off)" : "no push (the plant is smoothed per pair)");
                fc->said_frames = 1;
                fc->said_frames_plant = 1;
            }
        }
    }
    if (!fc->said_frames_plant) {
        /* (a skin with nothing to seal, or NO_STITCH: the plant's own line) */
        sa1_log(ctx, SA1_LOG_INFO, "skin %s: the 60 Hz frames between two pairs: %s", ident != NULL ? ident : "?",
                (anim & SA1_SKIN_ANIM_NO_PLANT) ? "no push (the plant is off)" : "no push (the plant is smoothed per pair)");
        fc->said_frames_plant = 1;
    }
}

void sk_file_frame_info(const sk_fchar *fc, sa1_skin_frame_info *out)
{
    uint32_t ss = out->struct_size;
    sa1_skin_frame_info fi = fc->frame;
    fi.struct_size = (uint32_t)sizeof fi;
    if (ss >= sizeof fi) {
        *out = fi;
        out->struct_size = ss;
    } else if (ss > sizeof(uint32_t)) {
        memcpy(out, &fi, ss);
        out->struct_size = ss;
    }
}

/* T10: the pictures again (sa1_skin_pictures), in place: the same slot and archive, generation + 1 */
sa1_status sk_file_pictures(sa1_context *ctx, sk_file *f, const sa1_skin_desc *d, sa1_skin_report *rep)
{
    const sa1_skin_file_desc *fd = d->file;
    sa1k_pics_need need;
    sa1k_pics *np = NULL;
    sa1_status st;
    memset(&need, 0, sizeof need);
    memcpy(need.used, f->pic_used, sizeof need.used);
    need.super_drawn = f->have_xtree[SK_XT_SUPER_BODY] || f->have_xtree[SK_XT_SUPER_BALL];     /* 1.0.0-beta2: as the load */
    if (fd->struct_size >= offsetof(sa1_skin_file_desc, life_icon) + sizeof fd->life_icon && fd->life_icon) {
        need.used[SA1_SKIN_SET_HUD][0] |= 1u;
    }
    if (sa1k_pics_validate(ctx, fd) != SA1_OK) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    st = sa1k_pics_make(ctx, 0, fd, &need, rep, &np);
    if (st != SA1_OK) {
        return st;
    }
    sa1k_pics_free(ctx, f->pics);
    f->pics = np;
    f->generation++;
    return SA1_OK;
}

/* ---- tests ------------------------------------------------------------------------------------------------------------------------------------------ */
int32_t sk_file_test_pose(sa1_context *ctx, const sk_file *f, sk_fchar *fc, const sk_view *v, const sa1_charset *cs, double (*D)[12], uint32_t max_nodes)
{
    double R[SK_BT_NODES][9], Dl[SK_FILE_NODES_MAX][12];
    uint8_t known[SK_BT_NODES];
    uint32_t tree = (fc->curled_pair && f->have_tree[SK_TREE_CURLED] && f->bt[SK_BT_CURLED].obj >= 0) ? SK_TREE_CURLED : SK_TREE_BODY, i;
    const sk_btree *bt = &f->bt[tree == SK_TREE_CURLED ? SK_BT_CURLED : SK_BT_BODY];
    if (!f->have_tree[tree]) {
        return -1;
    }
    sk_pose_base(ctx, fc, bt, tree == SK_TREE_CURLED ? SK_BT_CURLED : SK_BT_BODY, v, cs, R, known);
    if (!sk_pose_tree(f, fc, &f->tree[tree], bt, (const double (*)[9])R, known, v, Dl)) {
        return -1;
    }
    for (i = 0; i < f->tree[tree].num_nodes && i < max_nodes; i++) {
        memcpy(D[i], Dl[i], sizeof Dl[i]);
    }
    return (int32_t)tree;
}

/* ---- 1.0.0-beta2: beta 1c's part (lane b2-1c-lib; sa1_skin_file.h's last block). The functions b2-1c-super and b2-1c-parts draw through --------------------- */
int sk_file_pose(sa1_context *ctx, const sk_file *f, sk_fchar *fc, const sk_tree *t, uint32_t bi, const sk_view *v, const sa1_charset *cs, double (*D)[12])
{
    const sk_btree *bt;
    if (ctx == NULL || f == NULL || fc == NULL || t == NULL || v == NULL || cs == NULL || D == NULL || bi >= SK_BTREES || t->num_nodes > SK_FILE_NODES_MAX) {
        return 0;
    }
    bt = &f->bt[bi];
    if (bt->obj < 0) {
        return 0;
    }
    sk_pose_base(ctx, fc, bt, bi, v, cs, fc->sc_r, fc->sc_known);
    return sk_pose_tree(f, fc, t, bt, (const double (*)[9])fc->sc_r, fc->sc_known, v, D);
}

double sk_file_low_live(const sk_file *f, uint32_t bi, int32_t object, const sk_view *v, const sa1_charset *cs)
{
    const sa1_object *o;
    double low = 1e30;
    uint32_t n, p, i;
    uint8_t mask[SK_LOW_MASK_PTS / 8u];
    if (f == NULL || v == NULL || cs == NULL) {
        return 1e30;
    }
    if (object < 0) {
        return bi < SK_BTREES && f->bt[bi].obj >= 0 ? sk_low_live(&f->bt[bi], v, cs, v->up) : 1e30;
    }
    if ((uint32_t)object >= cs->objects.count) {
        return 1e30;
    }
    o = &SA1_VEC(cs->objects, sa1_object)[object];
    for (n = 0; n < o->num_nodes && n < SA1K_NODES; n++) {
        const sa1_model *md;
        const double *m;
        double a0, a1, a2, bb;
        int masked = 0;
        if (!v->have[n] || o->nodes[n].model < 0 || (uint32_t)o->nodes[n].model >= cs->models.count) {
            continue;
        }
        md = &SA1_VEC(cs->models, sa1_model)[o->nodes[n].model];
        m = v->mtx[n];
        a0 = v->up[0] * m[0] + v->up[1] * m[4] + v->up[2] * m[8];
        a1 = v->up[0] * m[1] + v->up[1] * m[5] + v->up[2] * m[9];
        a2 = v->up[0] * m[2] + v->up[1] * m[6] + v->up[2] * m[10];
        bb = v->up[0] * m[3] + v->up[1] * m[7] + v->up[2] * m[11];
        for (i = 0; cs->welds != NULL && md->num_points <= SK_LOW_MASK_PTS && i < cs->num_welds; i++) {
            const sa1_weld *w = &cs->welds[i];
            uint32_t k;
            if (w->object != object || w->type < 1u || w->type > 3u || w->dst_node != (int32_t)n || w->src_node < 0 || (uint32_t)w->src_node >= o->num_nodes ||
                w->pairs == NULL) {
                continue;
            }
            if (!masked) {
                memset(mask, 0, sizeof mask);
                masked = 1;
            }
            for (k = 0; k < w->num_pairs; k++) {
                uint32_t b = w->pairs[2u * k + 1u];
                if (b < md->num_points) {
                    mask[b >> 3] |= (uint8_t)(1u << (b & 7u));
                }
            }
        }
        for (p = 0; md->points != NULL && p < md->num_points; p++) {
            double h;
            if (masked && (mask[p >> 3] & (1u << (p & 7u))) != 0u) {
                continue;
            }
            h = a0 * md->points[3u * p] + a1 * md->points[3u * p + 1u] + a2 * md->points[3u * p + 2u] + bb;
            if (h < low) {
                low = h;
            }
        }
    }
    return low;
}

int sk_file_plant(const sk_file *f, sk_fchar *fc, const sk_tree *t, int32_t tree_id, const sk_view *v, double live_low, int floor, double (*D)[12])
{
    uint32_t i;
    int applied = 0;
    (void)f;
    fc->last_shift = 0.0;
    fc->last_target = 0.0;
    if (!(v->anim & SA1_SKIN_ANIM_NO_PLANT)) {
        const double *up = v->up;
        double ls = live_low, lm = 1e30;
        if (floor && (v->anim & SA1_SKIN_ANIM_PLANT_FLOOR) && ls < 1e29 && v->drive->have_root && fc->cw > 0.0f) {
            double hf = up[0] * (double)v->drive->pos[0] + up[1] * (double)v->drive->pos[1] + up[2] * (double)v->drive->pos[2];
            if (hf < ls) {
                ls += (double)fc->cw * (hf - ls);
            }
        }
        {
            uint32_t sfl = ((v->anim & SA1_SKIN_ANIM_STITCH_HALF) ? SK_STITCH_F_HALF : 0u) | ((v->anim & SA1_SKIN_ANIM_NO_RIMS) ? SK_STITCH_F_NO_RIMS : 0u);
            lm = sk_plant_low(t, (const double (*)[12])D, up, t->st_ok, sfl, fc->scratch, fc->sc_dp, fc->sc_drawn, &fc->pl.zc, &fc->pl.zc_ok);
        }
        fc->pl.style = (v->anim & SA1_SKIN_ANIM_PLANT_FLOOR) ? SK_PLANT_STYLE_FLOOR : SK_PLANT_STYLE_SKIN;
        if (ls < 1e29 && lm < 1e29 && fabs(ls - lm) < 100.0) {
            double tg = ls - lm, s;
            int ev = (fc->pl_tree != tree_id || ((v->anim & SA1_SKIN_ANIM_PLANT_FLOOR) && fc->cw >= 1.0f && fc->pl_cw < 1.0f)) ? SK_PLANT_EV_SOFT : SK_PLANT_EV_NONE;
            if (ev == SK_PLANT_EV_SOFT && fc->pl_tree < 0 && fc->base_ball_last && fabs((double)v->drive->speed) < SK_PLANT_COME_STILL) {
                ev = SK_PLANT_EV_HARD;
            }
            fc->pl.ev_band = 1;
            fc->pl.from = fc->ball_last ? fc->ball_s : fc->pl.s;
            s = sk_plant_follow(&fc->pl, tg, v->drive->have_root ? v->drive->pos : NULL, ev);
            for (i = 0; i < t->num_nodes; i++) {
                D[i][3] += s * up[0];
                D[i][7] += s * up[1];
                D[i][11] += s * up[2];
            }
            fc->last_shift = s;
            fc->last_target = tg;
            applied = 1;
        }
        if (!applied) {
            sk_plant_clear(&fc->pl);
        }
    } else {
        sk_plant_clear(&fc->pl);
    }
    fc->frame.plant_shift = (float)fc->last_shift;
    fc->frame.plant_target = (float)fc->last_target;
    fc->pl_cw = fc->cw;
    return applied;
}

sa1_status sk_file_emit(sa1_context *ctx, const sk_file *f, sk_fchar *fc, const sk_tree *t, int32_t tree_id, const double (*D)[12], const sk_view *v,
                        const sa1_draw_state *ds, uint32_t set, const uint8_t *shown, sa1_meshbuf *b)
{
    uint32_t idx;
    sa1_status st;
    if (ctx == NULL || f == NULL || fc == NULL || t == NULL || D == NULL || v == NULL || ds == NULL || b == NULL || tree_id < 0 ||
        tree_id >= (int32_t)(SK_TREES + SK_XTREES)) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    idx = fc->fr_n & 1u;
    st = sk_emit_tree(ctx, f, fc, t, D, v, ds, b, idx, (uint32_t)tree_id, shown, set);
    if (st == SA1_OK) {
        fc->fr_tree[idx] = tree_id;
    }
    return st;
}

sa1_status sk_file_emit_part(sa1_context *ctx, const sk_file *f, const sk_tree *t, uint32_t p, const double m[12], const sa1_draw_state *ds, uint32_t set,
                             sa1_meshbuf *b, const uint8_t *snap_pts, const uint8_t *snap_nrm, int glow, uint32_t *v0, uint32_t *tris)
{
    uint32_t dv0 = SK_STITCH_NOT_DRAWN;
    if (ctx == NULL || f == NULL || t == NULL || m == NULL || ds == NULL || b == NULL || p >= t->num_parts) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    return sk_emit_part(ctx, f, t, p, m, ds, set, b, snap_pts, snap_nrm, glow, v0 != NULL ? v0 : &dv0, tris);
}

void sk_file_glow_state(const sk_file *f, const sk_view *v, uint32_t pass, sa1_draw_state *gs)
{
    if (f == NULL || v == NULL || gs == NULL || v->glow_cmat == NULL || pass >= 3u) {
        if (gs != NULL) {
            memset(gs, 0, sizeof *gs);
        }
        return;
    }
    sk_glow_state(f, v, pass, gs);
}

void sk_file_glow_gold(const sk_view *v, sa1_meshbuf *b, uint32_t t0, uint32_t t1)
{
    if (v != NULL && b != NULL && t0 <= t1 && t1 <= b->nt) {
        sk_gold(v, b, t0, t1);
    }
}

int sk_file_pts_ok(const double m[12], const uint8_t *pts, uint32_t np)
{
    return m != NULL && pts != NULL && sk_pts_ok(m, pts, np, 0);
}

void sk_file_left_out(sa1_context *ctx, sk_fchar *fc, const sk_view *v, uint32_t n)
{
    if (ctx != NULL && fc != NULL && v != NULL) {
        sk_left_out(ctx, fc, v, n);
    }
}
