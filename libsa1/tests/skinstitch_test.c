/*
 * skinstitch_test.c - the stitch of a file skin (round 1.0.0-beta1b, lane r1b-stitch; sadc docs/research/gsa1_100_skins.md 3.14 and 6 "ST1-ST5",
 * build/research/plan100s2/stitch/section.md 7; the code is src/sa1_skin_stitch.c). Every model here is built by this test from numbers: tubes on
 * Sonic's own leg nodes, his parent list and rest read from the loaded charset at run time. No mod's file, no game byte is written anywhere.
 *
 *   ST1 the table: exact rings met (through float rounding of turned rests), the counts as built, the shallower piece the source, a ring 2e-4 off not
 *       met and one 0.5e-4 off met, a duplicated point in the source, three pieces at one point, two shins touching exactly 10 edges apart not met, a
 *       tie of depth broken by the node, NaN / infinite / far points left out, a group of 9 left alone, the report's numbers and joins, determinism.
 *   ST2 hostile: 131,070 points at one place, and on a 1e-5 grid, each built under 100 ms, counted, left solid; over and at the 4,096 cap; the test
 *       allocator balanced and every allocation failed once (SA1_ERR_OUT_OF_MEMORY, nothing kept).
 *   ST3 the pose: the built legs posed by Sonic's own rows 0, 11, 13, 23, 33 (8 frames each, his node matrices from the charset) and emitted through
 *       sa1_pose_emit_model_ex as sa1_skin_file.c emits a file skin (the scratch through ei.snap): every met pair bit-equal after the seal (type 2
 *       and type 1), the scratch's own points within 1e-4 before the seal, everything not met equal to the rigid draw, the normals carried, a piece
 *       not drawn leaving its partners rigid, the plant's lowest point within 0.005, the self-check line.
 *   ST4, ST5 (the world; after r1b-lib-base.done): see their own comments below and in tests/skinstitch_world.inc (ST4 on the flat floor and in
 *       Emerald Coast act 1; ST1 through the file: a HIDE, a zero-scale, an under-BREAK and an under-zero-scale piece never in the table; ST5's
 *       Character Select slot with ST4's file sealed).
 *
 *   1.0.0-beta1b2 (lane jit-weld): ST6-ST11 and GW6, the stitch widened at the joints the game itself welds (their own comment, before ST10's), ST4 and
 *       ST1-file with the table built from the same widened inputs (rims excluded from "as NO_STITCH", rims at their held places through the real path),
 *       ST5 rewritten (Metal and plain Sonic against S-GOLD, Mecha's bits clear against set). Built against beta 1b's library and header (the negative
 *       control) the widened checks print beta 1b's numbers instead.
 *
 *     py -3.12 tests/build_skinstitch.py --target windows --run [--gdi GDI] [-- --no-world]
 */
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <time.h>
#endif

#include "libsa1.h"
#include "sa1_internal.h"
#include "sa1_api_world.h"
#include "sa1_capture.h"
#include "sa1_world.h"
#include "sa1_skin_stitch.h"
#include "sa1_skin.h"
#include "sa1_skin_file.h"       /* 1.0.0-beta1b2: sa1k_test_file_pose for the rims through the real path (ST4) */

static sa1_context *g_ctx;
static int g_fail, g_ok;
static uint32_t g_hash = 2166136261u;

#define CHECK(cond, ...)                                                                                                \
    do {                                                                                                                \
        int c_ = (cond) ? 1 : 0;                                                                                        \
        printf(c_ ? "  ok    " : "  FAIL  ");                                                                           \
        printf(__VA_ARGS__);                                                                                            \
        printf("\n");                                                                                                   \
        if (c_) {                                                                                                       \
            g_ok++;                                                                                                     \
        } else {                                                                                                        \
            g_fail++;                                                                                                   \
        }                                                                                                               \
    } while (0)

static void hash_u32(uint32_t v)
{
    int k;
    for (k = 0; k < 4; k++) {
        g_hash = (g_hash ^ ((v >> (8 * k)) & 0xFFu)) * 16777619u;
    }
}

/* ---- the host: a counting allocator (ST2's balance and its failed allocations) and the log ---------------------------------------------------- */
static long g_live, g_count, g_fail_at = -1;

static void *t_alloc(void *user, size_t n)
{
    void *p;
    (void)user;
    g_count++;
    if (g_fail_at >= 0 && g_count == g_fail_at) {
        return NULL;
    }
    p = malloc(n);
    if (p != NULL) {
        g_live++;
    }
    return p;
}

static void t_free(void *user, void *p)
{
    (void)user;
    if (p != NULL) {
        g_live--;
        free(p);
    }
}

#define LOG_KEEP 256
static char g_log[LOG_KEEP][600];
static unsigned g_log_n;
static int g_log_print = 1;

static void log_cb(void *user, int32_t level, const char *msg)
{
    (void)user;
    snprintf(g_log[g_log_n % LOG_KEEP], sizeof g_log[0], "%s", msg);
    g_log_n++;
    if (level >= SA1_LOG_WARN && g_log_print) {
        printf("    [libsa1] %s\n", msg);
    }
}

/* the first log line since `mark` holding `a` (and `b`, if not NULL); NULL: none */
static const char *said(unsigned mark, const char *a, const char *b)
{
    unsigned i;
    if (g_log_n - mark > LOG_KEEP) {
        mark = g_log_n - LOG_KEEP;
    }
    for (i = mark; i < g_log_n; i++) {
        const char *s = g_log[i % LOG_KEEP];
        if (strstr(s, a) != NULL && (b == NULL || strstr(s, b) != NULL)) {
            return s;
        }
    }
    return NULL;
}

/* ---- Sonic's tree, read from the loaded charset ------------------------------------------------------------------------------------------- */
static int16_t g_parent[256];
static int32_t g_depth[256];
static uint32_t g_nodes;
static double g_rest[256][12];      /* his body at rest, model space (sa1_pose_evaluate without a motion) */
static sa1_instance *g_inst;

static int sonic_tree(void)
{
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    const sa1_object *o;
    uint32_t i, k;
    if (!cs->loaded || cs->main_object < 0) {
        return -1;
    }
    o = &SA1_VEC(cs->objects, sa1_object)[cs->main_object];
    if (o->num_nodes > 256u || o->num_nodes < 66u) {
        return -1;
    }
    g_nodes = o->num_nodes;
    for (i = 0; i < g_nodes; i++) {
        int32_t d = 0, j = (int32_t)i;
        g_parent[i] = (int16_t)o->nodes[i].parent;
        while (o->nodes[j].parent >= 0 && d < 256) {
            j = o->nodes[j].parent;
            d++;
        }
        g_depth[i] = d;
    }
    g_inst = (sa1_instance *)calloc(1, sizeof *g_inst);
    g_inst->kind = SA1_CHAR_SONIC;
    if (sa1_instance_alloc(g_ctx, cs, g_inst) != SA1_OK ||
        sa1_pose_evaluate(g_ctx, cs, g_inst, cs->main_object, -1, 0.0f, SA1_POSE_MODEL_SPACE | SA1_POSE_NO_WELD) != SA1_OK) {
        return -1;
    }
    for (i = 0; i < g_nodes; i++) {
        for (k = 0; k < 12u; k++) {
            g_rest[i][k] = (double)g_inst->node_mtx[12u * i + k];
        }
    }
    return 0;
}

static uint32_t tree_edges(uint32_t a, uint32_t b)
{
    uint32_t e = 0;
    while (g_depth[a] > g_depth[b]) {
        a = (uint32_t)g_parent[a];
        e++;
    }
    while (g_depth[b] > g_depth[a]) {
        b = (uint32_t)g_parent[b];
        e++;
    }
    while (a != b) {
        if (g_parent[a] < 0 || g_parent[b] < 0) {
            return 999u;
        }
        a = (uint32_t)g_parent[a];
        b = (uint32_t)g_parent[b];
        e += 2u;
    }
    return e;
}

/* ---- small maths ---------------------------------------------------------------------------------------------------------------------------- */
static void m_mul(const double a[12], const double b[12], double o[12])     /* 3x4 affine product a * b */
{
    double t[12];
    int r, c;
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 4; c++) {
            t[4 * r + c] = a[4 * r] * b[c] + a[4 * r + 1] * b[4 + c] + a[4 * r + 2] * b[8 + c] + (c == 3 ? a[4 * r + 3] : 0.0);
        }
    }
    memcpy(o, t, sizeof t);
}

static int m_inv(const double m[12], double o[12])
{
    double a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], k = m[10], det, i9[9];
    det = a * (e * k - f * h) - b * (d * k - f * g) + c * (d * h - e * g);
    if (!(fabs(det) > 1e-15)) {
        return 0;
    }
    i9[0] = (e * k - f * h) / det; i9[1] = (c * h - b * k) / det; i9[2] = (b * f - c * e) / det;
    i9[3] = (f * g - d * k) / det; i9[4] = (a * k - c * g) / det; i9[5] = (c * d - a * f) / det;
    i9[6] = (d * h - e * g) / det; i9[7] = (b * g - a * h) / det; i9[8] = (a * e - b * d) / det;
    o[0] = i9[0]; o[1] = i9[1]; o[2] = i9[2];
    o[4] = i9[3]; o[5] = i9[4]; o[6] = i9[5];
    o[8] = i9[6]; o[9] = i9[7]; o[10] = i9[8];
    o[3] = -(i9[0] * m[3] + i9[1] * m[7] + i9[2] * m[11]);
    o[7] = -(i9[3] * m[3] + i9[4] * m[7] + i9[5] * m[11]);
    o[11] = -(i9[6] * m[3] + i9[7] * m[7] + i9[8] * m[11]);
    return 1;
}

static void m_rot(const double axis[3], double deg, double o[12])    /* a rotation about axis (normalised here), no translation */
{
    double l = sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]), x = axis[0] / l, y = axis[1] / l, z = axis[2] / l;
    double a = deg * 3.14159265358979323846 / 180.0, c = cos(a), s = sin(a), t = 1.0 - c;
    o[0] = t * x * x + c;     o[1] = t * x * y - s * z; o[2] = t * x * z + s * y;  o[3] = 0.0;
    o[4] = t * x * y + s * z; o[5] = t * y * y + c;     o[6] = t * y * z - s * x;  o[7] = 0.0;
    o[8] = t * x * z - s * y; o[9] = t * y * z + s * x; o[10] = t * z * z + c;     o[11] = 0.0;
}

static void v_norm(double v[3])
{
    double l = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > 1e-12) {
        v[0] /= l;
        v[1] /= l;
        v[2] /= l;
    }
}

static void wf32(uint8_t *p, float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    p[0] = (uint8_t)u;
    p[1] = (uint8_t)(u >> 8);
    p[2] = (uint8_t)(u >> 16);
    p[3] = (uint8_t)(u >> 24);
}

/* ---- a built tree: pieces at Sonic's nodes, their rests, points, normals and triangles; the stitch's view of it ------------------------------- */
#define BT_MAX 64u

typedef struct bpiece {
    uint16_t node;
    double rest[12];
    uint32_t np, cap, ntri, cap_t;
    uint8_t *pts, *nrm;
    uint16_t *tri;
} bpiece;

typedef struct btree {
    uint32_t n;
    bpiece pc[BT_MAX];
    uint16_t node[BT_MAX];
    double rest[BT_MAX][12];
    const uint8_t *pts[BT_MAX], *nrm[BT_MAX];
    uint32_t np[BT_MAX];
    sk_stitch_in in;
} btree;

static void bt_init(btree *t)
{
    memset(t, 0, sizeof *t);
}

static void bt_free(btree *t)
{
    uint32_t i;
    for (i = 0; i < t->n; i++) {
        free(t->pc[i].pts);
        free(t->pc[i].nrm);
        free(t->pc[i].tri);
    }
    memset(t, 0, sizeof *t);
}

static uint32_t bt_piece(btree *t, uint32_t node, const double rest[12])
{
    bpiece *p = &t->pc[t->n];
    memset(p, 0, sizeof *p);
    p->node = (uint16_t)node;
    memcpy(p->rest, rest, sizeof p->rest);
    return t->n++;
}

/* a point at world (rest model space) place w with world normal nw (NULL: none), stored in the piece's own frame as floats */
static uint32_t bt_point(btree *t, uint32_t k, const double w[3], const double nw[3])
{
    bpiece *p = &t->pc[k];
    double inv[12], l[3], n[3];
    if (p->np == p->cap) {
        p->cap = p->cap ? 2u * p->cap : 64u;
        p->pts = (uint8_t *)realloc(p->pts, 12u * (size_t)p->cap);
        p->nrm = (uint8_t *)realloc(p->nrm, 12u * (size_t)p->cap);
    }
    m_inv(p->rest, inv);
    l[0] = inv[0] * w[0] + inv[1] * w[1] + inv[2] * w[2] + inv[3];
    l[1] = inv[4] * w[0] + inv[5] * w[1] + inv[6] * w[2] + inv[7];
    l[2] = inv[8] * w[0] + inv[9] * w[1] + inv[10] * w[2] + inv[11];
    if (!isfinite(w[0]) || !isfinite(w[1]) || !isfinite(w[2])) {
        l[0] = w[0];
        l[1] = w[1];
        l[2] = w[2];
    }
    wf32(p->pts + 12u * p->np, (float)l[0]);
    wf32(p->pts + 12u * p->np + 4u, (float)l[1]);
    wf32(p->pts + 12u * p->np + 8u, (float)l[2]);
    if (nw != NULL) {
        n[0] = inv[0] * nw[0] + inv[1] * nw[1] + inv[2] * nw[2];
        n[1] = inv[4] * nw[0] + inv[5] * nw[1] + inv[6] * nw[2];
        n[2] = inv[8] * nw[0] + inv[9] * nw[1] + inv[10] * nw[2];
        v_norm(n);
    } else {
        n[0] = 0.0;
        n[1] = 1.0;
        n[2] = 0.0;
    }
    wf32(p->nrm + 12u * p->np, (float)n[0]);
    wf32(p->nrm + 12u * p->np + 4u, (float)n[1]);
    wf32(p->nrm + 12u * p->np + 8u, (float)n[2]);
    return p->np++;
}

static void bt_tri(btree *t, uint32_t k, uint32_t a, uint32_t b, uint32_t c)
{
    bpiece *p = &t->pc[k];
    if (p->ntri == p->cap_t) {
        p->cap_t = p->cap_t ? 2u * p->cap_t : 64u;
        p->tri = (uint16_t *)realloc(p->tri, 6u * (size_t)p->cap_t);
    }
    p->tri[3u * p->ntri] = (uint16_t)a;
    p->tri[3u * p->ntri + 1u] = (uint16_t)b;
    p->tri[3u * p->ntri + 2u] = (uint16_t)c;
    p->ntri++;
}

static void bt_finish(btree *t, const char *name, int normals)
{
    uint32_t i;
    for (i = 0; i < t->n; i++) {
        t->node[i] = t->pc[i].node;
        memcpy(t->rest[i], t->pc[i].rest, sizeof t->rest[i]);
        t->pts[i] = t->pc[i].pts;
        t->nrm[i] = normals ? t->pc[i].nrm : NULL;
        t->np[i] = t->pc[i].np;
    }
    memset(&t->in, 0, sizeof t->in);
    t->in.name = name;
    t->in.num_nodes = g_nodes;
    t->in.parent = g_parent;
    t->in.num_parts = t->n;
    t->in.part_node = t->node;
    t->in.rest = (const double(*)[12])t->rest;
    t->in.pts = t->pts;
    t->in.nrm = t->nrm;
    t->in.np = t->np;
}

/* the world point of piece k's point i at rest (as the stitch sees it) */
static void bt_world(const btree *t, uint32_t k, uint32_t i, double o[3])
{
    const bpiece *p = &t->pc[k];
    const uint8_t *q = p->pts + 12u * i;
    double x = sa1_rdf32(q), y = sa1_rdf32(q + 4), z = sa1_rdf32(q + 8);
    o[0] = p->rest[0] * x + p->rest[1] * y + p->rest[2] * z + p->rest[3];
    o[1] = p->rest[4] * x + p->rest[5] * y + p->rest[6] * z + p->rest[7];
    o[2] = p->rest[8] * x + p->rest[9] * y + p->rest[10] * z + p->rest[11];
}

/* ---- ST1's legs: thigh, knee, shin, shoe and toe of each leg (Sonic's nodes 55, 54, 51, 52, 53 and 65, 64, 61, 62, 63) --------------------------
 * Tubes of two rings each. The thigh's lower ring IS the knee's upper ring (the same world points, stored in each piece's own frame), the knee's lower
 * ring the shin's upper ring, the shoe's front ring the toe's back ring: three seams a leg, of K_AB, K_BC and K_EF points, where Sonic's own legs are
 * welded. The shin's lower ring and the shoe's back ring overlap 0.02 apart (an ankle that does not meet). The normals lean along each piece's own
 * axis, so the two sides of a seam have different normals. Each shoe and each toe has a sole point under it and a box around the toe joint (the foot's
 * outside: its seam inside it). */
#define K_AB 5u
#define K_BC 7u
#define K_EF 9u
#define ANKLE_GAP 0.02

static const uint32_t k_leg[2][5] = { { 55, 54, 51, 52, 53 }, { 65, 64, 61, 62, 63 } };

typedef struct bodyopt {
    double off_ab;          /* leg 0: the knee's upper ring moved this far off the thigh's (perpendicular to the leg) */
    int dup;                /* leg 0: the thigh's lower ring point 0 twice */
    int three;              /* leg 0: the shin gets a point at the thigh / knee seam's point 0 (three pieces at one point) */
    int shins;              /* the right shin gets a point exactly on the left shin's upper ring point 0 (10 edges apart) */
    int bad;                /* the left thigh gets a NaN, an infinite and a 2e6 point */
    int nine;               /* the left thigh 5 and the left knee 4 points at one place */
    int turned;             /* every piece's own frame turned (its rest times a rotation of its own), the world places the same */
} bodyopt;

typedef struct legmap {
    uint32_t piece[2][5];                   /* the pieces of each leg */
    uint32_t seam_first[2][3];              /* the first point of each seam ring in its source piece (thigh, knee, shoe) */
    uint32_t seam_dst_first[2][3];          /* ... and in its destination piece (knee, shin, toe) */
} legmap;

static void origin_of(uint32_t node, double o[3])
{
    o[0] = g_rest[node][3];
    o[1] = g_rest[node][7];
    o[2] = g_rest[node][11];
}

static void dir_of(const double a[3], const double b[3], const double fallback[3], double o[3])
{
    o[0] = b[0] - a[0];
    o[1] = b[1] - a[1];
    o[2] = b[2] - a[2];
    if (sqrt(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]) < 1e-3) {
        memcpy(o, fallback, 3 * sizeof(double));
    }
    v_norm(o);
}

static void ring_point(const double c[3], const double axis[3], double r, uint32_t i, uint32_t K, double o[3])
{
    double h[3] = { 0.0, 0.0, 1.0 }, u[3], v[3], a = 2.0 * 3.14159265358979323846 * ((double)i + 0.25) / (double)K;
    if (fabs(axis[2]) > 0.9) {
        h[0] = 1.0;
        h[2] = 0.0;
    }
    u[0] = axis[1] * h[2] - axis[2] * h[1];
    u[1] = axis[2] * h[0] - axis[0] * h[2];
    u[2] = axis[0] * h[1] - axis[1] * h[0];
    v_norm(u);
    v[0] = axis[1] * u[2] - axis[2] * u[1];
    v[1] = axis[2] * u[0] - axis[0] * u[2];
    v[2] = axis[0] * u[1] - axis[1] * u[0];
    o[0] = c[0] + r * (cos(a) * u[0] + sin(a) * v[0]);
    o[1] = c[1] + r * (cos(a) * u[1] + sin(a) * v[1]);
    o[2] = c[2] + r * (cos(a) * u[2] + sin(a) * v[2]);
}

/* a ring of K points on piece k: places from ring_point (plus `shift`), normals radial leaning along `lean` */
static uint32_t add_ring(btree *t, uint32_t k, const double c[3], const double axis[3], double r, uint32_t K, const double shift[3], const double lean[3])
{
    uint32_t i, first = t->pc[k].np;
    for (i = 0; i < K; i++) {
        double p[3], n[3];
        ring_point(c, axis, r, i, K, p);
        n[0] = p[0] - c[0] + 0.3 * lean[0];
        n[1] = p[1] - c[1] + 0.3 * lean[1];
        n[2] = p[2] - c[2] + 0.3 * lean[2];
        v_norm(n);
        if (shift != NULL) {
            p[0] += shift[0];
            p[1] += shift[1];
            p[2] += shift[2];
        }
        bt_point(t, k, p, n);
    }
    return first;
}

/* the triangles between a ring of K0 points at r0 and one of K1 at r1: every point of both used */
static void add_tube(btree *t, uint32_t k, uint32_t r0, uint32_t K0, uint32_t r1, uint32_t K1)
{
    uint32_t i, M = K0 > K1 ? K0 : K1;
    for (i = 0; i < M; i++) {
        uint32_t i2 = (i + 1u) % M, a = r0 + i * K0 / M, a2 = r0 + i2 * K0 / M, b = r1 + i * K1 / M, b2 = r1 + i2 * K1 / M;
        if (a != a2) {
            bt_tri(t, k, a, a2, b);
        }
        if (b != b2) {
            bt_tri(t, k, a2, b2, b);
        }
    }
}

/* the shoe's and the toe's outside: a box of 8 corners h from the toe joint each way (the shoe 0.5, the toe 0.6: they never meet), so the seam between
   them lies inside the foot, as a modelled shoe's does (the foot's lowest point is then never a seam point) */
static void add_shell(btree *t, uint32_t k, const double c[3], double h)
{
    uint32_t i, first = t->pc[k].np;
    for (i = 0; i < 8u; i++) {
        double p[3], n[3];
        p[0] = c[0] + ((i & 1u) ? h : -h);
        p[1] = c[1] + ((i & 2u) ? h : -h);
        p[2] = c[2] + ((i & 4u) ? h : -h);
        n[0] = p[0] - c[0];
        n[1] = p[1] - c[1];
        n[2] = p[2] - c[2];
        v_norm(n);
        bt_point(t, k, p, n);
    }
    for (i = 1; i + 1u < 8u; i++) {
        bt_tri(t, k, first, first + i, first + i + 1u);
    }
}

static void build_body(btree *t, const bodyopt *o, legmap *lm)
{
    static const double down[3] = { 0.0, -1.0, 0.0 }, fwd[3] = { 1.0, 0.0, 0.0 };
    uint32_t L, j;
    bt_init(t);
    memset(lm, 0, sizeof *lm);
    for (L = 0; L < 2u; L++) {
        double O[5][3], ax_ab[3], ax_bc[3], ax_ce[3], ax_ef[3], toe_end[3], ankle[3], rr[12];
        uint32_t a0, a1, b0, b1, c0, c1, e0, e1, f0, f1, k;
        for (j = 0; j < 5u; j++) {
            double rest[12];
            origin_of(k_leg[L][j], O[j]);
            memcpy(rest, g_rest[k_leg[L][j]], sizeof rest);
            if (o->turned) {
                double ax[3];
                ax[0] = 1.0;
                ax[1] = 2.0 + (double)j;
                ax[2] = 3.0 - (double)L;
                m_rot(ax, 17.0 + 11.0 * (double)(5u * L + j), rr);
                m_mul(rest, rr, rest);
            }
            lm->piece[L][j] = bt_piece(t, k_leg[L][j], rest);
        }
        dir_of(O[0], O[1], down, ax_ab);
        dir_of(O[1], O[2], down, ax_bc);
        dir_of(O[2], O[3], down, ax_ce);
        dir_of(O[3], O[4], fwd, ax_ef);
        toe_end[0] = O[4][0] + 0.6 * ax_ef[0];
        toe_end[1] = O[4][1] + 0.6 * ax_ef[1];
        toe_end[2] = O[4][2] + 0.6 * ax_ef[2];
        /* the thigh: its upper ring, then the seam with the knee */
        k = lm->piece[L][0];
        a0 = add_ring(t, k, O[0], ax_ab, 0.45, K_AB, NULL, ax_ab);
        a1 = add_ring(t, k, O[1], ax_ab, 0.40, K_AB, NULL, ax_ab);
        add_tube(t, k, a0, K_AB, a1, K_AB);
        lm->seam_first[L][0] = a1;
        if (L == 0u && o->dup) {
            double p[3];
            bt_world(t, k, a1, p);
            bt_point(t, k, p, NULL);
        }
        /* the knee: the same world points as the thigh's lower ring (or moved off it), then the seam with the shin */
        k = lm->piece[L][1];
        {
            double sh[3];
            ring_point(O[1], ax_ab, 1.0, 0, 4u, sh);
            sh[0] -= O[1][0];
            sh[1] -= O[1][1];
            sh[2] -= O[1][2];
            v_norm(sh);
            sh[0] *= (L == 0u) ? o->off_ab : 0.0;
            sh[1] *= (L == 0u) ? o->off_ab : 0.0;
            sh[2] *= (L == 0u) ? o->off_ab : 0.0;
            b0 = add_ring(t, k, O[1], ax_ab, 0.40, K_AB, sh, ax_bc);
        }
        b1 = add_ring(t, k, O[2], ax_bc, 0.35, K_BC, NULL, ax_bc);
        add_tube(t, k, b0, K_AB, b1, K_BC);
        lm->seam_dst_first[L][0] = b0;
        lm->seam_first[L][1] = b1;
        /* the shin: the knee's lower ring, then its own lower ring at the ankle */
        k = lm->piece[L][2];
        c0 = add_ring(t, k, O[2], ax_bc, 0.35, K_BC, NULL, ax_ce);
        c1 = add_ring(t, k, O[3], ax_ce, 0.30, K_BC, NULL, ax_ce);
        add_tube(t, k, c0, K_BC, c1, K_BC);
        lm->seam_dst_first[L][1] = c0;
        if (L == 0u && o->three) {
            double p[3];
            bt_world(t, lm->piece[0][0], lm->seam_first[0][0], p);
            bt_point(t, k, p, NULL);
        }
        if (L == 1u && o->shins) {
            double p[3];
            bt_world(t, lm->piece[0][2], lm->seam_dst_first[0][1], p);
            bt_point(t, k, p, NULL);
        }
        /* the shoe: its back ring 0.02 off the shin's lower ring (not met), its front ring the seam with the toe, a sole point */
        k = lm->piece[L][3];
        ankle[0] = ankle[1] = ankle[2] = ANKLE_GAP / sqrt(3.0);
        e0 = add_ring(t, k, O[3], ax_ce, 0.30, K_BC, ankle, ax_ef);
        e1 = add_ring(t, k, O[4], ax_ef, 0.32, K_EF, NULL, ax_ef);
        add_tube(t, k, e0, K_BC, e1, K_EF);
        {
            double sole[3], n[3] = { 0.0, -1.0, 0.0 };
            uint32_t s;
            sole[0] = O[3][0] + 0.5 * ax_ef[0];
            sole[1] = O[3][1] - 0.8;
            sole[2] = O[3][2] + 0.5 * ax_ef[2];
            s = bt_point(t, k, sole, n);
            bt_tri(t, k, s, e0, e0 + 1u);
            add_shell(t, k, O[4], 0.5);
        }
        lm->seam_first[L][2] = e1;
        /* the toe: the shoe's front ring, then its tip */
        k = lm->piece[L][4];
        f0 = add_ring(t, k, O[4], ax_ef, 0.32, K_EF, NULL, ax_ef);
        f1 = add_ring(t, k, toe_end, ax_ef, 0.20, K_EF, NULL, ax_ef);
        add_tube(t, k, f0, K_EF, f1, K_EF);
        {
            double sole[3], n[3] = { 0.0, -1.0, 0.0 };
            uint32_t s;
            sole[0] = O[4][0] + 0.3 * ax_ef[0];
            sole[1] = O[4][1] - 0.8;
            sole[2] = O[4][2] + 0.3 * ax_ef[2];
            s = bt_point(t, k, sole, n);
            bt_tri(t, k, s, f1, f1 + 1u);
            add_shell(t, k, O[4], 0.6);
        }
        lm->seam_dst_first[L][2] = f0;
        if (L == 0u && o->bad) {
            double nan_p[3], inf_p[3], far_p[3];
            nan_p[0] = nan("");
            nan_p[1] = 0.0;
            nan_p[2] = 0.0;
            inf_p[0] = 0.0;
            inf_p[1] = HUGE_VAL;
            inf_p[2] = 0.0;
            far_p[0] = 0.0;
            far_p[1] = 0.0;
            far_p[2] = 2e6;
            bt_point(t, lm->piece[0][0], nan_p, NULL);
            bt_point(t, lm->piece[0][0], inf_p, NULL);
            bt_point(t, lm->piece[0][0], far_p, NULL);
        }
        if (L == 0u && o->nine) {
            double p[3];
            uint32_t q;
            p[0] = O[1][0] + 0.15;
            p[1] = O[1][1] + 0.05;
            p[2] = O[1][2];
            for (q = 0; q < 5u; q++) {
                bt_point(t, lm->piece[0][0], p, NULL);
            }
            for (q = 0; q < 4u; q++) {
                bt_point(t, lm->piece[0][1], p, NULL);
            }
        }
    }
}

/* ---- ST1 ---------------------------------------------------------------------------------------------------------------------------------- */
static int32_t group_of(const sk_stitch *s, uint32_t piece, uint32_t point)
{
    uint32_t k;
    for (k = 0; k < s->nmembers; k++) {
        if (s->mem[k][0] == piece && s->mem[k][1] == point) {
            return (int32_t)s->mgroup[k];
        }
    }
    return -1;
}

/* every seam point of legmap lm (leg L, seam j) in one group with its partner, the source's point first */
static int seams_ok(const btree *t, const sk_stitch *s, const legmap *lm, int skip_leg0_ab, char *why, size_t nwhy)
{
    static const uint32_t K[3] = { K_AB, K_BC, K_EF };
    static const uint32_t src_j[3] = { 0, 1, 3 }, dst_j[3] = { 1, 2, 4 };
    uint32_t L, j, i;
    (void)t;
    for (L = 0; L < 2u; L++) {
        for (j = 0; j < 3u; j++) {
            if (skip_leg0_ab && L == 0u && j == 0u) {
                continue;
            }
            for (i = 0; i < K[j]; i++) {
                uint32_t sp = lm->piece[L][src_j[j]], dp = lm->piece[L][dst_j[j]];
                int32_t ga = group_of(s, sp, lm->seam_first[L][j] + i), gb = group_of(s, dp, lm->seam_dst_first[L][j] + i);
                if (ga < 0 || ga != gb || s->mem[s->gfirst[ga]][0] != sp || s->mem[s->gfirst[ga]][1] != lm->seam_first[L][j] + i) {
                    snprintf(why, nwhy, "leg %u seam %u point %u: groups %d / %d", (unsigned)L, (unsigned)j, (unsigned)i, (int)ga, (int)gb);
                    return 0;
                }
            }
        }
    }
    return 1;
}

static int same_table(const sk_stitch *a, const sk_stitch *b)
{
    if (a->ngroups != b->ngroups || a->nmembers != b->nmembers || a->dst_points != b->dst_points || a->joins != b->joins || a->margin != b->margin ||
        a->left != b->left || a->ntouched != b->ntouched) {
        return 0;
    }
    if (a->ngroups == 0u) {
        return 1;
    }
    return memcmp(a->gfirst, b->gfirst, 4u * (a->ngroups + 1u)) == 0 && memcmp(a->mem, b->mem, 4u * a->nmembers) == 0 &&
           memcmp(a->join, b->join, sizeof a->join) == 0 && memcmp(a->touched, b->touched, 2u * a->ntouched) == 0;
}

static void hash_table(const sk_stitch *s)
{
    uint32_t k;
    hash_u32(s->ngroups);
    hash_u32(s->dst_points);
    hash_u32(s->joins);
    hash_u32(s->left);
    for (k = 0; k < s->nmembers; k++) {
        hash_u32(((uint32_t)s->mem[k][0] << 16) | s->mem[k][1]);
    }
}

static void test_st1(void)
{
    static const uint32_t KJ[3] = { K_AB, K_BC, K_EF };
    btree t;
    legmap lm;
    bodyopt o;
    sk_stitch s, s2;
    char why[200];
    uint32_t L, j, k, expect = 2u * (K_AB + K_BC + K_EF), ok;
    unsigned mark;
    const char *line;
    printf("ST1 the table (tubes on Sonic's leg nodes, built from numbers; his parent list and rest from the loaded charset)\n");
    printf("  info  Sonic's body: %u nodes; depths 55 %d, 54 %d, 51 %d, 52 %d, 53 %d; tree edges 55-54 %u, 54-51 %u, 52-53 %u, 51-52 %u, 51-61 %u, 55-51 %u\n",
           (unsigned)g_nodes, (int)g_depth[55], (int)g_depth[54], (int)g_depth[51], (int)g_depth[52], (int)g_depth[53], (unsigned)tree_edges(55, 54),
           (unsigned)tree_edges(54, 51), (unsigned)tree_edges(52, 53), (unsigned)tree_edges(51, 52), (unsigned)tree_edges(51, 61), (unsigned)tree_edges(55, 51));
    /* the plain legs */
    memset(&o, 0, sizeof o);
    build_body(&t, &o, &lm);
    bt_finish(&t, "st1/legs.sa1mdl", 1);
    mark = g_log_n;
    CHECK(sk_stitch_build(g_ctx, &t.in, &s) == SA1_OK && s.refused == 0u, "ST1 built: %u pieces, %u ms", (unsigned)t.n, (unsigned)(s.build_ms + 0.5));
    CHECK(s.dst_points == expect && s.joins == 6u && s.ngroups == expect && s.nmembers == 2u * expect && s.left == 0u && s.big_groups == 0u && s.cut == 0u,
          "ST1 the met points exactly as built: %u points (%u) at %u joins (6) in %u groups, %u members; left %u, big %u, crowded cells %u",
          (unsigned)s.dst_points, (unsigned)expect, (unsigned)s.joins, (unsigned)s.ngroups, (unsigned)s.nmembers, (unsigned)s.left, (unsigned)s.big_groups,
          (unsigned)s.cut);
    ok = seams_ok(&t, &s, &lm, 0, why, sizeof why);
    CHECK(ok, "ST1 every seam point in one group with its partner, the source the thigh's / knee's / shoe's point%s%s", ok ? "" : ": ", ok ? "" : why);
    {
        /* the joins: (source node, destination node, points) sorted by the two nodes; each source the shallower (or the lower node at a tie) */
        uint32_t want[6], nw = 0, good = 1;
        for (L = 0; L < 2u; L++) {
            static const uint32_t sj[3] = { 0, 1, 3 }, dj[3] = { 1, 2, 4 };
            for (j = 0; j < 3u; j++) {
                want[nw++] = (k_leg[L][sj[j]] << 24) | (k_leg[L][dj[j]] << 16) | KJ[j];
            }
        }
        for (j = 0; j < 6u; j++) {
            for (k = j + 1u; k < 6u; k++) {
                if (want[k] < want[j]) {
                    uint32_t x = want[j];
                    want[j] = want[k];
                    want[k] = x;
                }
            }
        }
        for (j = 0; j < 6u; j++) {
            uint32_t got = ((uint32_t)s.join[j][0] << 24) | ((uint32_t)s.join[j][1] << 16) | s.join[j][2];
            good &= got == want[j];
            good &= g_depth[s.join[j][0]] < g_depth[s.join[j][1]] || (g_depth[s.join[j][0]] == g_depth[s.join[j][1]] && s.join[j][0] < s.join[j][1]);
        }
        CHECK(good, "ST1 the joins: %u-%u %u, %u-%u %u, %u-%u %u, %u-%u %u, %u-%u %u, %u-%u %u (Sonic's own weld pairs, the shallower piece the source)",
              s.join[0][0], s.join[0][1], s.join[0][2], s.join[1][0], s.join[1][1], s.join[1][2], s.join[2][0], s.join[2][1], s.join[2][2], s.join[3][0],
              s.join[3][1], s.join[3][2], s.join[4][0], s.join[4][1], s.join[4][2], s.join[5][0], s.join[5][1], s.join[5][2]);
    }
    CHECK(fabs((double)s.margin - ANKLE_GAP) < 1e-5 && !s.margin_cut, "ST1 the nearest pieces that do not meet: %.6f apart (the ankles, %.2f)", (double)s.margin,
          ANKLE_GAP);
    CHECK(s.ntouched == 10u && s.scratch_points > 0u, "ST1 %u pieces touched (10: every leg piece has a met point), the scratch %u points", (unsigned)s.ntouched,
          (unsigned)s.scratch_points);
    line = said(mark, "skin model st1/legs.sa1mdl: stitch: 42 points met at 6 joins (42 exact, 0 by the game's own welds, 0 within 0.02), 0 points of 0 open edges held at 0 joins; open edges left near their joint: 0 points", NULL);
    CHECK(line != NULL, "ST1 libsa1's line: %s", line != NULL ? line : "(none)");
    CHECK(sk_stitch_build(g_ctx, &t.in, &s2) == SA1_OK && same_table(&s, &s2), "ST1 built again: the same table");
    hash_table(&s);
    sk_stitch_free(g_ctx, &s2);
    sk_stitch_free(g_ctx, &s);
    bt_free(&t);

    /* the same legs with every piece's own frame turned (the stored points rounded otherwise; the world places the same) */
    memset(&o, 0, sizeof o);
    o.turned = 1;
    build_body(&t, &o, &lm);
    bt_finish(&t, "st1/turned.sa1mdl", 1);
    sk_stitch_build(g_ctx, &t.in, &s);
    ok = seams_ok(&t, &s, &lm, 0, why, sizeof why);
    CHECK(s.dst_points == expect && s.joins == 6u && ok, "ST1 turned rests (float rounding of a turned frame): %u points at %u joins%s%s", (unsigned)s.dst_points,
          (unsigned)s.joins, ok ? "" : ": ", ok ? "" : why);
    hash_table(&s);
    sk_stitch_free(g_ctx, &s);
    bt_free(&t);

    /* a ring 2e-4 off: not met; 0.5e-4 off: met */
    memset(&o, 0, sizeof o);
    o.off_ab = 2e-4;
    build_body(&t, &o, &lm);
    bt_finish(&t, "st1/off2.sa1mdl", 1);
    sk_stitch_build(g_ctx, &t.in, &s);
    ok = seams_ok(&t, &s, &lm, 1, why, sizeof why);
    CHECK(s.dst_points == expect - K_AB && s.joins == 5u && group_of(&s, lm.piece[0][1], lm.seam_dst_first[0][0]) < 0 && ok,
          "ST1 the left knee's ring 2e-4 off the thigh's: not met (%u points at %u joins; the other seams as built)", (unsigned)s.dst_points, (unsigned)s.joins);
    CHECK(fabs((double)s.margin - 2e-4) < 2e-6, "ST1 ... and the margin says how far: %.7f", (double)s.margin);
    sk_stitch_free(g_ctx, &s);
    bt_free(&t);
    o.off_ab = 0.5e-4;
    build_body(&t, &o, &lm);
    bt_finish(&t, "st1/off05.sa1mdl", 1);
    sk_stitch_build(g_ctx, &t.in, &s);
    ok = seams_ok(&t, &s, &lm, 0, why, sizeof why);
    CHECK(s.dst_points == expect && s.joins == 6u && ok, "ST1 the left knee's ring 0.5e-4 off: met (%u points at %u joins)", (unsigned)s.dst_points, (unsigned)s.joins);
    sk_stitch_free(g_ctx, &s);
    bt_free(&t);

    /* a duplicated point in the source: a group of 3, the source the first of the two, the knee takes it, the duplicate stays */
    memset(&o, 0, sizeof o);
    o.dup = 1;
    build_body(&t, &o, &lm);
    bt_finish(&t, "st1/dup.sa1mdl", 1);
    sk_stitch_build(g_ctx, &t.in, &s);
    {
        int32_t g = group_of(&s, lm.piece[0][0], lm.seam_first[0][0]);
        uint32_t dup_pt = t.pc[lm.piece[0][0]].np - 1u;
        ok = g >= 0 && s.gfirst[g + 1] - s.gfirst[g] == 3u && group_of(&s, lm.piece[0][0], dup_pt) == g && s.mem[s.gfirst[g]][1] == lm.seam_first[0][0] &&
             group_of(&s, lm.piece[0][1], lm.seam_dst_first[0][0]) == g;
        CHECK(ok && s.dst_points == expect, "ST1 a duplicated point in the source: one group of 3, its source the thigh's first point %u (not the copy %u); %u points",
              (unsigned)lm.seam_first[0][0], (unsigned)dup_pt, (unsigned)s.dst_points);
    }
    sk_stitch_free(g_ctx, &s);
    bt_free(&t);

    /* three pieces at one point: thigh, knee and shin; both deeper ones take the thigh's */
    memset(&o, 0, sizeof o);
    o.three = 1;
    build_body(&t, &o, &lm);
    bt_finish(&t, "st1/three.sa1mdl", 1);
    sk_stitch_build(g_ctx, &t.in, &s);
    {
        int32_t g = group_of(&s, lm.piece[0][0], lm.seam_first[0][0]);
        uint32_t extra = t.pc[lm.piece[0][2]].np - 1u;
        ok = g >= 0 && s.gfirst[g + 1] - s.gfirst[g] == 3u && group_of(&s, lm.piece[0][2], extra) == g && s.mem[s.gfirst[g]][0] == lm.piece[0][0];
        CHECK(ok && s.dst_points == expect + 1u, "ST1 three pieces at one point (thigh %u, knee %u, shin %u): one group, the thigh the source, %u points (%u)",
              (unsigned)g_depth[55], (unsigned)g_depth[54], (unsigned)g_depth[51], (unsigned)s.dst_points, (unsigned)(expect + 1u));
    }
    sk_stitch_free(g_ctx, &s);
    bt_free(&t);

    /* two shins touching exactly, 10 edges apart: never met (the guard); the margin about 0 but never 0 (0 says "none": r1b-verify-stitch's finding) */
    memset(&o, 0, sizeof o);
    o.shins = 1;
    build_body(&t, &o, &lm);
    bt_finish(&t, "st1/shins.sa1mdl", 1);
    sk_stitch_build(g_ctx, &t.in, &s);
    CHECK(tree_edges(51, 61) > 4u && s.dst_points == expect && group_of(&s, lm.piece[1][2], t.pc[lm.piece[1][2]].np - 1u) < 0 && s.margin < 1e-6f &&
              s.margin > 0.0f,
          "ST1 the two shins touching exactly, %u edges apart: not met (%u points), the margin %.7f (%g: an exact contact, never the 0 of none)",
          (unsigned)tree_edges(51, 61), (unsigned)s.dst_points, (double)s.margin, (double)s.margin);
    sk_stitch_free(g_ctx, &s);
    bt_free(&t);

    /* NaN, infinite and far points: left out and counted, the rest as built */
    memset(&o, 0, sizeof o);
    o.bad = 1;
    build_body(&t, &o, &lm);
    bt_finish(&t, "st1/bad.sa1mdl", 1);
    mark = g_log_n;
    g_log_print = 0;
    sk_stitch_build(g_ctx, &t.in, &s);
    g_log_print = 1;
    CHECK(s.left == 3u && s.dst_points == expect && said(mark, "st1/bad.sa1mdl: stitch: 3 points are not finite", NULL) != NULL,
          "ST1 a NaN, an infinite and a 2e6 point: %u left out, their line, %u points", (unsigned)s.left, (unsigned)s.dst_points);
    sk_stitch_free(g_ctx, &s);
    bt_free(&t);

    /* a group of 9: left alone and counted */
    memset(&o, 0, sizeof o);
    o.nine = 1;
    build_body(&t, &o, &lm);
    bt_finish(&t, "st1/nine.sa1mdl", 1);
    mark = g_log_n;
    g_log_print = 0;
    sk_stitch_build(g_ctx, &t.in, &s);
    g_log_print = 1;
    CHECK(s.big_groups == 1u && s.left == 9u && s.dst_points == expect && group_of(&s, lm.piece[0][1], t.pc[lm.piece[0][1]].np - 1u) < 0 &&
              said(mark, "st1/nine.sa1mdl: stitch: 9 points meet at 1 places of more than 8", NULL) != NULL,
          "ST1 9 points at one place: left as they are (big groups %u, left %u), their line, %u points", (unsigned)s.big_groups, (unsigned)s.left,
          (unsigned)s.dst_points);
    sk_stitch_free(g_ctx, &s);
    bt_free(&t);

    /* a tie of depth: two nodes of one depth within 4 edges; the lower node is the source, whatever the pieces' order */
    {
        uint32_t a = 0, b = 0, found = 0, r;
        for (a = 1; a < g_nodes && !found; a++) {
            for (b = a + 1u; b < g_nodes && !found; b++) {
                if (g_depth[a] == g_depth[b] && tree_edges(a, b) <= 4u) {
                    found = 1;
                }
            }
        }
        a--;
        b--;
        for (r = 0; r < 2u && found; r++) {
            double p[3];
            uint32_t pa, pb;
            bt_init(&t);
            pb = r ? bt_piece(&t, b, g_rest[b]) : 0u;
            pa = bt_piece(&t, a, g_rest[a]);
            if (!r) {
                pb = bt_piece(&t, b, g_rest[b]);
            }
            origin_of(a, p);
            p[0] += 0.25;
            bt_point(&t, pa, p, NULL);
            bt_point(&t, pb, p, NULL);
            bt_finish(&t, "st1/tie.sa1mdl", 0);
            sk_stitch_build(g_ctx, &t.in, &s);
            CHECK(s.ngroups == 1u && s.dst_points == 1u && s.mem[s.gfirst[0]][0] == pa && s.join[0][0] == a && s.join[0][1] == b,
                  "ST1 a tie of depth (nodes %u and %u, depth %d, %u edges; the piece of node %u %s): the lower node the source", (unsigned)a, (unsigned)b,
                  (int)g_depth[a], (unsigned)tree_edges(a, b), (unsigned)b, r ? "first" : "second");
            sk_stitch_free(g_ctx, &s);
            bt_free(&t);
        }
        CHECK(found, "ST1 Sonic's tree has two nodes of one depth within 4 edges");
    }
    /* nothing to stitch: no piece, one piece, pieces apart */
    {
        uint32_t i;
        bt_init(&t);
        bt_finish(&t, "st1/none.sa1mdl", 1);
        CHECK(sk_stitch_build(g_ctx, &t.in, &s) == SA1_OK && s.ngroups == 0u && s.refused == 0u, "ST1 no piece: an empty table");
        sk_stitch_free(g_ctx, &s);
        i = bt_piece(&t, 55, g_rest[55]);
        {
            double p[3] = { 0.0, 1.0, 0.0 };
            bt_point(&t, i, p, NULL);
            bt_point(&t, i, p, NULL);
        }
        bt_finish(&t, "st1/one.sa1mdl", 1);
        mark = g_log_n;
        CHECK(sk_stitch_build(g_ctx, &t.in, &s) == SA1_OK && s.ngroups == 0u && s.margin == 0.0f && said(mark, "st1/one.sa1mdl: stitch: 0 points met at 0 joins", NULL) != NULL,
              "ST1 one piece with two points at one place: nothing meets (one piece is rigid), its line");
        sk_stitch_free(g_ctx, &s);
        bt_free(&t);
    }
}
/* ---- ST2: hostile shapes ------------------------------------------------------------------------------------------------------------------------ */
/* two pieces (nodes 55 and 54, 3 edges apart) of na = nb points (65,535 at most: the parser's most a model), point i in the second when odd, at place(i) */
static void build_pair(btree *t, uint32_t na, uint32_t nb, void (*place)(uint32_t i, double w[3]))
{
    static const double ident[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
    uint32_t i, a, b;
    bt_init(t);
    a = bt_piece(t, 55, ident);
    b = bt_piece(t, 54, ident);
    for (i = 0; i < na + nb; i++) {
        double w[3];
        place(i, w);
        bt_point(t, (i & 1u) ? b : a, w, NULL);
    }
}

static void place_one(uint32_t i, double w[3])
{
    (void)i;
    w[0] = 0.123;
    w[1] = 0.456;
    w[2] = 0.789;
}

static void place_grid(uint32_t i, double w[3])        /* a 1e-5 grid, 52 x 50 x n */
{
    w[0] = 1e-5 * (double)(i % 52u);
    w[1] = 1e-5 * (double)((i / 52u) % 50u);
    w[2] = 1e-5 * (double)(i / 2600u);
}

static void place_plane(uint32_t i, double w[3])      /* x = 0.25 for all; y, z on a 1e-3 grid, the two pieces interleaved */
{
    w[0] = 0.25;
    w[1] = 1e-3 * (double)(i % 362u);
    w[2] = 1e-3 * (double)(i / 362u);
}

static void place_pairs(uint32_t i, double w[3])      /* point pairs: 2k in one piece, 2k + 1 in the other, at one place; places 1e-3 apart */
{
    uint32_t k = i / 2u;
    w[0] = 1e-3 * (double)(k % 64u);
    w[1] = 1e-3 * (double)(k / 64u);
    w[2] = 0.5;
}

/* this thread's processor time in ms (the time bounds: a build's own work, whatever else the machine runs: Garry's Mod, the other lanes' builds) */
static double cpu_ms(void)
{
#if defined(_WIN32)
    FILETIME c, e, k, u;
    if (GetThreadTimes(GetCurrentThread(), &c, &e, &k, &u)) {
        ULARGE_INTEGER a, b;
        a.LowPart = k.dwLowDateTime;
        a.HighPart = k.dwHighDateTime;
        b.LowPart = u.dwLowDateTime;
        b.HighPart = u.dwHighDateTime;
        return (double)(a.QuadPart + b.QuadPart) / 10000.0;
    }
    return 0.0;
#else
    struct timespec ts;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
#endif
}

/* three builds of t (the table of the last kept). Returns the least wall time of the three; ms3[0] gets the least processor time of the three (to the
   scheduler's tick, 15.6 ms on Windows). A time bound holds when either is under it, so a busy machine (Garry's Mod, the other lanes' builds, the
   build governor's low priority) does not decide it */
static double timed_build(btree *t, sk_stitch *s, double ms3[3])
{
    double best = 1e30, cbest = 1e30;
    int r;
    for (r = 0; r < 3; r++) {
        double t0 = sa1_now_ms(), c0 = cpu_ms(), c, wl;
        sk_stitch_build(g_ctx, &t->in, s);
        c = cpu_ms() - c0;
        wl = sa1_now_ms() - t0;
        best = wl < best ? wl : best;
        cbest = c < cbest ? c : cbest;
        ms3[0] = cbest;
        if (r < 2) {
            sk_stitch_free(g_ctx, s);
        }
    }
    return best;
}

static void test_st2(void)
{
    btree t;
    sk_stitch s;
    double t0, ms, ms3[3];
    unsigned mark;
    long live0, n_alloc, k, bad = 0, kept = 0;
    uint32_t cap = SA1_SKIN_DRAWN_POINTS_MAX / 2u;
    printf("ST2 hostile shapes at the stitch's ceiling (a drawn tree's %u points, SA1_SKIN_DRAWN_POINTS_MAX: RS2.7), each built under 100 ms (the least of "
           "three builds' wall times, or their processor time); the skin is never refused, a tree only left solid\n", (unsigned)SA1_SKIN_DRAWN_POINTS_MAX);
    /* all at one place: every point in one cell */
    build_pair(&t, cap, cap, place_one);
    bt_finish(&t, "st2/one_place.sa1mdl", 0);
    live0 = g_live;
    mark = g_log_n;
    g_log_print = 0;
    ms = timed_build(&t, &s, ms3);
    g_log_print = 1;
    CHECK(ms < 100.0 || ms3[0] < 100.0, "ST2 %u points at one place in two pieces: built in %.1f ms (the least wall time of three; processor time %.1f ms)",
          2u * cap, ms, ms3[0]);
    CHECK(s.ngroups == 0u && s.dst_points == 0u && s.big_groups == 1u && s.cut == 1u && s.refused == 0u && s.margin == 0.0f &&
              said(mark, "st2/one_place.sa1mdl: stitch: ", "more than 16 points") != NULL && said(mark, "st2/one_place.sa1mdl: stitch: ", "left as they are") != NULL,
          "ST2 ... nothing stitched (one place of %u points left alone: big %u, crowded cells %u; no margin over points left out), their lines", (unsigned)s.left,
          (unsigned)s.big_groups, (unsigned)s.cut);
    sk_stitch_free(g_ctx, &s);
    CHECK(g_live == live0, "ST2 ... allocations balanced (%ld live before, %ld after)", live0, g_live);
    bt_free(&t);
    /* a 1e-5 grid: every point within 1e-4 of hundreds */
    build_pair(&t, cap, cap, place_grid);
    bt_finish(&t, "st2/grid.sa1mdl", 0);
    live0 = g_live;
    g_log_print = 0;
    ms = timed_build(&t, &s, ms3);
    g_log_print = 1;
    CHECK(ms < 100.0 || ms3[0] < 100.0, "ST2 %u points on a 1e-5 grid in two pieces: built in %.1f ms (the least wall time of three; processor time %.1f ms)",
          2u * cap, ms, ms3[0]);
    CHECK(s.ngroups == 0u && s.dst_points == 0u && s.big_groups >= 1u && s.cut > 0u, "ST2 ... nothing stitched (big groups %u, %u points left, crowded cells %u)",
          (unsigned)s.big_groups, (unsigned)s.left, (unsigned)s.cut);
    sk_stitch_free(g_ctx, &s);
    CHECK(g_live == live0, "ST2 ... allocations balanced");
    bt_free(&t);
    /* points on a plane of one x, 1e-3 apart (nothing meets, nothing left out): every point alone in its exact cell; the margin's cells (0.05 units) hold
       2,500 points each, so its walk is capped there and it says how many cells (beta1b2: no comparison budget, gsa1_100_jitter.md 4.7) */
    build_pair(&t, cap, cap, place_plane);
    bt_finish(&t, "st2/plane.sa1mdl", 0);
    mark = g_log_n;
    ms = timed_build(&t, &s, ms3);
    CHECK((ms < 100.0 || ms3[0] < 100.0) && s.ngroups == 0u && s.left == 0u && s.margin_cut > 0u && fabs((double)s.margin - 1e-3) < 1e-6 &&
              said(mark, "st2/plane.sa1mdl: stitch: 0 points met", NULL) != NULL,
          "ST2 %u points on a plane of one x: built in %.1f ms (the least wall time of three; processor time %.1f ms), nothing met, the margin's cells "
          "crowded %u (walk capped), the nearest %.6f, its line", 2u * cap, ms, ms3[0], (unsigned)s.margin_cut, (double)s.margin);
    sk_stitch_free(g_ctx, &s);
    bt_free(&t);
    /* past the ceiling: 131,070 points (two pieces at the parser's 65,535 a model) are left solid at once, with their line */
    build_pair(&t, 65535u, 65535u, place_grid);
    bt_finish(&t, "st2/past.sa1mdl", 0);
    mark = g_log_n;
    g_log_print = 0;
    t0 = sa1_now_ms();
    sk_stitch_build(g_ctx, &t.in, &s);
    ms = sa1_now_ms() - t0;
    g_log_print = 1;
    CHECK(s.refused == SK_STITCH_REFUSED_INPUT && s.ngroups == 0u && ms < 100.0 && said(mark, "st2/past.sa1mdl: stitch: more than ", "drawn solid") != NULL,
          "ST2 131070 points: left solid in %.2f ms of wall time (refused %u), its line; the skin is still worn (sa1_skin_file.c refuses such a tree first: RS2.7)", ms,
          (unsigned)s.refused);
    sk_stitch_free(g_ctx, &s);
    bt_free(&t);
    /* the cap: 4,096 points that take another's place are stitched, 4,097 are not */
    build_pair(&t, 4096u, 4096u, place_pairs);
    bt_finish(&t, "st2/cap.sa1mdl", 0);
    sk_stitch_build(g_ctx, &t.in, &s);
    CHECK(s.refused == 0u && s.dst_points == 4096u && s.ngroups == 4096u, "ST2 4096 met pairs: stitched (%u points, %u groups)", (unsigned)s.dst_points,
          (unsigned)s.ngroups);
    sk_stitch_free(g_ctx, &s);
    bt_free(&t);
    build_pair(&t, 4097u, 4097u, place_pairs);
    bt_finish(&t, "st2/cap1.sa1mdl", 0);
    mark = g_log_n;
    g_log_print = 0;
    sk_stitch_build(g_ctx, &t.in, &s);
    g_log_print = 1;
    CHECK(s.refused == SK_STITCH_REFUSED_MAX && s.dst_points == 0u && s.ngroups == 0u && said(mark, "st2/cap1.sa1mdl: stitch: 4097 points would take", NULL) != NULL,
          "ST2 4097: not stitched (refused %u), its line, the table empty", (unsigned)s.refused);
    CHECK(sk_stitch_piece(&s, &t.in, 0, (const double(*)[12])t.rest, NULL, 0, t.pc[0].pts, NULL, NULL) == 0, "ST2 ... and a refused table writes no scratch");
    sk_stitch_free(g_ctx, &s);
    bt_free(&t);
    /* bad descriptions: past the bounds, a parent loop */
    {
        int16_t loop_parent[256];
        static const double ident[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
        double w[3] = { 0.0, 0.0, 0.0 };
        bt_init(&t);
        bt_point(&t, bt_piece(&t, 1, ident), w, NULL);
        bt_point(&t, bt_piece(&t, 2, ident), w, NULL);
        bt_finish(&t, "st2/loop.sa1mdl", 0);
        memcpy(loop_parent, g_parent, sizeof loop_parent);
        loop_parent[1] = 2;
        loop_parent[2] = 1;
        t.in.parent = loop_parent;
        g_log_print = 0;
        sk_stitch_build(g_ctx, &t.in, &s);
        CHECK(s.refused == SK_STITCH_REFUSED_INPUT && s.ngroups == 0u, "ST2 a parent loop: left solid (refused %u)", (unsigned)s.refused);
        sk_stitch_free(g_ctx, &s);
        t.in.parent = g_parent;
        t.in.num_nodes = 257u;
        sk_stitch_build(g_ctx, &t.in, &s);
        CHECK(s.refused == SK_STITCH_REFUSED_INPUT, "ST2 257 nodes: left solid");
        sk_stitch_free(g_ctx, &s);
        t.in.num_nodes = g_nodes;
        t.np[0] = 65536u;
        sk_stitch_build(g_ctx, &t.in, &s);
        CHECK(s.refused == SK_STITCH_REFUSED_INPUT, "ST2 a piece of 65536 points: left solid");
        sk_stitch_free(g_ctx, &s);
        t.np[0] = 1u;
        t.node[0] = (uint16_t)g_nodes;
        sk_stitch_build(g_ctx, &t.in, &s);
        CHECK(s.refused == SK_STITCH_REFUSED_INPUT, "ST2 a piece on a node past the tree: left solid");
        sk_stitch_free(g_ctx, &s);
        g_log_print = 1;
        bt_free(&t);
    }
    /* every allocation of a build failed once: SA1_ERR_OUT_OF_MEMORY, nothing kept, all freed */
    {
        btree tl;
        legmap lm;
        bodyopt o;
        memset(&o, 0, sizeof o);
        build_body(&tl, &o, &lm);
        bt_finish(&tl, "st2/oom.sa1mdl", 1);
        g_count = 0;
        sk_stitch_build(g_ctx, &tl.in, &s);
        n_alloc = g_count;
        sk_stitch_free(g_ctx, &s);
        g_log_print = 0;
        for (k = 1; k <= n_alloc; k++) {
            sa1_status st;
            live0 = g_live;
            g_count = 0;
            g_fail_at = k;
            st = sk_stitch_build(g_ctx, &tl.in, &s);
            g_fail_at = -1;
            if (st != SA1_ERR_OUT_OF_MEMORY || s.ngroups != 0u || s.gfirst != NULL) {
                bad++;
            }
            sk_stitch_free(g_ctx, &s);
            if (g_live != live0) {
                kept++;
            }
        }
        g_log_print = 1;
        CHECK(n_alloc > 5 && bad == 0 && kept == 0, "ST2 each of a build's %ld allocations failed in turn: SA1_ERR_OUT_OF_MEMORY and an empty table %ld times of %ld, "
              "nothing left allocated (%ld leaks)", n_alloc, n_alloc - bad, n_alloc, kept);
        bt_free(&tl);
    }
}
/* ---- ST3: the pose, through the real emitter --------------------------------------------------------------------------------------------------
 * Each piece of the built legs becomes a Ninja basic model in a block of "guest" memory of this test (points, normals, one meshset of triangles, one
 * untextured material), emitted by sa1_pose_emit_model_ex exactly as sa1_skin_file.c emits a file skin's part: from the block (rigid), or with
 * ei.snap and the wearer's scratch (stitched), then the seal. The draw matrices are Sonic's own node matrices of a row and frame (the charset's
 * motions, sa1_pose_evaluate), each piece at its node: D = W(node) * inv(W0(node)) * rest(piece). */
typedef struct gmem {
    uint8_t *buf;
    uint32_t base, size, cap;
} gmem;

static const uint8_t *g_read(void *user, uint32_t g, uint32_t n)
{
    const gmem *m = (const gmem *)user;
    if (g < m->base || g - m->base > m->size || n > m->size - (g - m->base)) {
        return NULL;
    }
    return m->buf + (g - m->base);
}

static uint32_t gm_put(gmem *m, const void *p, uint32_t n)
{
    uint32_t at = (m->size + 3u) & ~3u;
    if (at + n > m->cap) {
        m->cap = (at + n) * 2u + 4096u;
        m->buf = (uint8_t *)realloc(m->buf, m->cap);
    }
    memset(m->buf + m->size, 0, at - m->size);
    if (p != NULL) {
        memcpy(m->buf + at, p, n);
    } else {
        memset(m->buf + at, 0, n);
    }
    m->size = at + n;
    return m->base + at;
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* the models of t's pieces into m: model[k] its address, *mat the material's bytes */
static void bt_models(const btree *t, gmem *m, uint32_t *model, uint32_t *mat_addr)
{
    uint8_t mat[20], ms[24], mo[0x28];
    uint32_t k;
    memset(m, 0, sizeof *m);
    m->base = 0x0E000000u;
    memset(mat, 0, sizeof mat);
    put32(mat, 0xFFFFFFFFu);
    *mat_addr = gm_put(m, mat, 20u);
    for (k = 0; k < t->n; k++) {
        const bpiece *p = &t->pc[k];
        uint32_t ap = gm_put(m, p->pts, 12u * p->np), an = gm_put(m, p->nrm, 12u * p->np), at = gm_put(m, p->tri, 6u * p->ntri), as;
        memset(ms, 0, sizeof ms);
        ms[0] = 0;
        ms[1] = 0;                          /* type 0 (triangles), material 0 */
        ms[2] = (uint8_t)p->ntri;
        ms[3] = (uint8_t)(p->ntri >> 8);
        put32(ms + 4, at);
        as = gm_put(m, ms, 24u);
        memset(mo, 0, sizeof mo);
        put32(mo, ap);
        put32(mo + 4, an);
        put32(mo + 8, p->np);
        put32(mo + 12, as);
        put32(mo + 16, *mat_addr);
        mo[20] = 1;
        mo[22] = 1;
        model[k] = gm_put(m, mo, 0x28u);
    }
}

typedef struct st3_buf {
    sa1_meshbuf b;
    uint32_t v0[BT_MAX];
    uint32_t sealed;
    double largest;
} st3_buf;

/* mode 0 rigid, 2 type 2, 1 type 1 (half); seal 1: sk_stitch_seal after the pieces */
static int emit_tree(const btree *t, const gmem *gm, const uint32_t *model, uint32_t mat_addr, const double (*D)[12], const sk_stitch *s, int mode,
                     const uint8_t *drawn, int seal, st3_buf *o, uint8_t *sp, uint8_t *sn)
{
    sa1_emit_info ei;
    uint32_t k;
    sa1_meshbuf_reset(&o->b);
    o->largest = 0.0;
    o->sealed = 0;
    memset(&ei, 0, sizeof ei);
    ei.reader = g_read;
    ei.user = (void *)(uintptr_t)gm;
    ei.ctx = g_ctx;
    ei.source = SA1_SOURCE_CHARACTER;
    for (k = 0; k < t->n; k++) {
        sa1_emit_info e = ei;
        if (drawn != NULL && !drawn[k]) {
            o->v0[k] = SK_STITCH_NOT_DRAWN;
            continue;
        }
        o->v0[k] = o->b.nv;
        if (mode != 0 && sk_stitch_piece(s, &t->in, k, D, drawn, mode == 1, sp, sn, &o->largest)) {
            e.snap = 1;
            e.snap_np = t->np[k];
            e.snap_pts = sp;
            e.snap_nrm = t->nrm[k] != NULL ? sn : NULL;
            e.snap_mats = g_read((void *)(uintptr_t)gm, mat_addr, 20u);
            e.snap_nmat = 1;
        }
        if (sa1_pose_emit_model_ex(g_ctx, &o->b, &e, model[k], D[k]) != SA1_OK) {
            return -1;
        }
    }
    if (mode != 0 && seal) {
        o->sealed = sk_stitch_seal(s, mode == 1, o->v0, o->b.nv, o->b.pos, o->b.nrm);
    }
    return 0;
}

static double vdist(const float *a, const float *b)
{
    double x = (double)a[0] - b[0], y = (double)a[1] - b[1], z = (double)a[2] - b[2];
    return sqrt(x * x + y * y + z * z) / 4.0;   /* host units (SA1_COORDS_PRESET_SOURCE: 4 a unit) to SA1 units */
}

static double low_of(const sa1_meshbuf *b)
{
    uint32_t v;
    double lo = 1e30;
    for (v = 0; v < b->nv; v++) {
        double z = (double)b->pos[3u * v + 2u] / 4.0;
        if (z < lo) {
            lo = z;
        }
    }
    return lo;
}

static void test_st3(void)
{
    static const int32_t rows[5] = { 0, 11, 13, 23, 33 };
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    btree t;
    legmap lm;
    bodyopt o;
    sk_stitch s;
    gmem gm;
    uint32_t model[BT_MAX], mat_addr, ri, f, k, frames = 0, v;
    st3_buf R, T2, T2u, T1, Rh, T2h;
    double row_low[5] = { 0.0, 0.0, 0.0, 0.0, 0.0 };
    double D[BT_MAX][12], gap_rigid = 0.0, pre_seal = 0.0, half_off = 0.0, low2 = 0.0, low1 = 0.0, move_vs_gap = 0.0;
    uint32_t bad_seal2 = 0, bad_seal1 = 0, bad_nrm2 = 0, bad_nrm1 = 0, bad_rest2 = 0, bad_rest1 = 0, bad_topo = 0, bad_hidden = 0, sealed2 = 0, emit_fail = 0;
    uint8_t *sp, *sn, *member;
    unsigned mark;
    const char *line;
    printf("ST3 the pose: the built legs posed by Sonic's rows 0, 11, 13, 23, 33 (8 frames each) and emitted by sa1_pose_emit_model_ex\n");
    memset(&o, 0, sizeof o);
    build_body(&t, &o, &lm);
    bt_finish(&t, "st3/legs.sa1mdl", 1);
    sk_stitch_build(g_ctx, &t.in, &s);
    bt_models(&t, &gm, model, &mat_addr);
    sp = (uint8_t *)malloc(12u * s.scratch_points + 12u);
    sn = (uint8_t *)malloc(12u * s.scratch_points + 12u);
    memset(&R, 0, sizeof R);
    memset(&T2, 0, sizeof T2);
    memset(&T2u, 0, sizeof T2u);
    memset(&T1, 0, sizeof T1);
    memset(&Rh, 0, sizeof Rh);
    memset(&T2h, 0, sizeof T2h);
    member = NULL;
    for (ri = 0; ri < 5u; ri++) {
        const sa1_action *a;
        const sa1_motion *mo;
        if ((uint32_t)rows[ri] >= cs->num_actions) {
            continue;
        }
        a = &cs->actions[rows[ri]];
        if (a->object != cs->main_object || a->motion < 0) {
            printf("  info  row %d is not drawn on Sonic's body tree: left out\n", (int)rows[ri]);
            continue;
        }
        mo = &SA1_VEC(cs->motions, sa1_motion)[a->motion];
        for (f = 0; f < 8u; f++) {
            double fr = (double)mo->num_frames * (double)f / 8.0;
            if (sa1_pose_evaluate(g_ctx, cs, g_inst, cs->main_object, a->motion, (float)fr, SA1_POSE_MODEL_SPACE | SA1_POSE_NO_WELD) != SA1_OK) {
                emit_fail++;
                continue;
            }
            for (k = 0; k < t.n; k++) {
                double W[12], inv0[12], x[12];
                uint32_t q;
                for (q = 0; q < 12u; q++) {
                    W[q] = (double)g_inst->node_mtx[12u * t.node[k] + q];
                }
                m_inv(g_rest[t.node[k]], inv0);
                m_mul(W, inv0, x);
                m_mul(x, t.rest[k], D[k]);
            }
            if (emit_tree(&t, &gm, model, mat_addr, (const double(*)[12])D, &s, 0, NULL, 0, &R, sp, sn) ||
                emit_tree(&t, &gm, model, mat_addr, (const double(*)[12])D, &s, 2, NULL, 1, &T2, sp, sn) ||
                emit_tree(&t, &gm, model, mat_addr, (const double(*)[12])D, &s, 2, NULL, 0, &T2u, sp, sn) ||
                emit_tree(&t, &gm, model, mat_addr, (const double(*)[12])D, &s, 1, NULL, 1, &T1, sp, sn)) {
                emit_fail++;
                continue;
            }
            frames++;
            free(member);
            member = (uint8_t *)calloc(R.b.nv + 1u, 1);
            if (R.b.nv != T2.b.nv || R.b.nt != T2.b.nt || R.b.nv != T1.b.nv || memcmp(R.b.idx, T2.b.idx, 12u * R.b.nt) != 0 ||
                memcmp(R.b.idx, T1.b.idx, 12u * R.b.nt) != 0) {
                bad_topo++;
                continue;
            }
            sealed2 = T2.sealed;
            /* the groups */
            for (k = 0; k < s.ngroups; k++) {
                uint32_t m0 = s.gfirst[k], m1 = s.gfirst[k + 1], src = R.v0[s.mem[m0][0]] + s.mem[m0][1], q;
                double mean[3] = { 0.0, 0.0, 0.0 };
                for (q = m0; q < m1; q++) {
                    uint32_t vv = R.v0[s.mem[q][0]] + s.mem[q][1];
                    member[vv] = (uint8_t)(1u + (s.mem[q][0] != s.mem[m0][0]));
                    mean[0] += (double)R.b.pos[3u * vv] / (double)(m1 - m0);
                    mean[1] += (double)R.b.pos[3u * vv + 1u] / (double)(m1 - m0);
                    mean[2] += (double)R.b.pos[3u * vv + 2u] / (double)(m1 - m0);
                }
                for (q = m0 + 1u; q < m1; q++) {
                    uint32_t vv = R.v0[s.mem[q][0]] + s.mem[q][1];
                    float mf[3];
                    double d;
                    d = vdist(R.b.pos + 3u * vv, R.b.pos + 3u * src);
                    if (d > gap_rigid) {
                        gap_rigid = d;
                    }
                    d = vdist(T2u.b.pos + 3u * vv, T2u.b.pos + 3u * src);
                    if (d > pre_seal) {
                        pre_seal = d;
                    }
                    if (memcmp(T2.b.pos + 3u * vv, T2.b.pos + 3u * src, 12u) != 0) {
                        bad_seal2++;
                    }
                    if (memcmp(T2.b.nrm + 3u * vv, T2.b.nrm + 3u * src, 12u) != 0) {
                        bad_nrm2++;
                    }
                    if (memcmp(T1.b.pos + 3u * vv, T1.b.pos + 3u * src, 12u) != 0) {
                        bad_seal1++;
                    }
                    if (memcmp(T1.b.nrm + 3u * vv, T1.b.nrm + 3u * src, 12u) != 0) {
                        bad_nrm1++;
                    }
                    mf[0] = (float)mean[0];
                    mf[1] = (float)mean[1];
                    mf[2] = (float)mean[2];
                    d = vdist(T1.b.pos + 3u * src, mf);
                    if (d > half_off) {
                        half_off = d;
                    }
                }
            }
            /* everything else as the rigid draw, bit for bit: type 2 moves only the points that take the source's place, type 1 every met point */
            for (v = 0; v < R.b.nv; v++) {
                if (member[v] != 2u && (memcmp(T2.b.pos + 3u * v, R.b.pos + 3u * v, 12u) != 0 || memcmp(T2.b.nrm + 3u * v, R.b.nrm + 3u * v, 12u) != 0)) {
                    bad_rest2++;
                }
                if (member[v] == 0u && (memcmp(T1.b.pos + 3u * v, R.b.pos + 3u * v, 12u) != 0 || memcmp(T1.b.nrm + 3u * v, R.b.nrm + 3u * v, 12u) != 0)) {
                    bad_rest1++;
                }
            }
            {
                /* the lowest point (the plant's measure) */
                double d2 = fabs(low_of(&T2.b) - low_of(&R.b)), d1 = fabs(low_of(&T1.b) - low_of(&R.b));
                low2 = d2 > low2 ? d2 : low2;
                low1 = d1 > low1 ? d1 : low1;
                row_low[ri] = d2 > row_low[ri] ? d2 : row_low[ri];
                row_low[ri] = d1 > row_low[ri] ? d1 : row_low[ri];
            }
            /* the largest move the scratch reports (type 2: the farthest a point went to its source; at most the rigid gap) */
            if (T2.largest > move_vs_gap) {
                move_vs_gap = T2.largest;
            }
            /* the left knee not drawn this pair: its groups are not applied, so the left thigh and shin are as the rigid draw without it */
            if (ri == 2u && f == 4u) {
                uint8_t drawn[BT_MAX];
                uint32_t kk, knee = lm.piece[0][1];
                memset(drawn, 1, sizeof drawn);
                drawn[knee] = 0;
                if (emit_tree(&t, &gm, model, mat_addr, (const double(*)[12])D, &s, 0, drawn, 0, &Rh, sp, sn) ||
                    emit_tree(&t, &gm, model, mat_addr, (const double(*)[12])D, &s, 2, drawn, 1, &T2h, sp, sn) || Rh.b.nv != T2h.b.nv) {
                    bad_hidden++;
                } else {
                    for (kk = 0; kk < t.n; kk++) {
                        uint32_t first = Rh.v0[kk], pv;
                        int left_leg = kk == lm.piece[0][0] || kk == lm.piece[0][2];
                        if (first == SK_STITCH_NOT_DRAWN || !left_leg) {
                            continue;
                        }
                        for (pv = 0; pv < t.np[kk]; pv++) {
                            if (memcmp(T2h.b.pos + 3u * (first + pv), Rh.b.pos + 3u * (first + pv), 12u) != 0) {
                                bad_hidden++;
                            }
                        }
                    }
                    if (T2h.sealed != T2.sealed - (K_AB + K_BC)) {
                        bad_hidden++;
                    }
                }
            }
        }
    }
    CHECK(frames >= 32u && emit_fail == 0u && bad_topo == 0u, "ST3 %u frames posed and emitted four ways (rigid, type 2 sealed and not, type 1), the same triangles", (unsigned)frames);
    CHECK(gap_rigid > 0.02, "ST3 drawn rigid the seams open up to %.4f units (the stitch has something to close)", gap_rigid);
    CHECK(pre_seal < 1e-4, "ST3 type 2 before the seal: each destination point within %.2g units of its source (the scratch's own arithmetic, inv(D_dst) * D_src)",
          pre_seal);
    CHECK(bad_seal2 == 0u && bad_nrm2 == 0u && sealed2 == s.dst_points, "ST3 type 2 sealed: every met pair bit-equal in position (%u differ) and normal (%u differ); %u sealed a pair",
          (unsigned)bad_seal2, (unsigned)bad_nrm2, (unsigned)sealed2);
    CHECK(bad_rest2 == 0u, "ST3 type 2: every other vertex (the sources' among them) bit-equal to the rigid draw (%u differ)", (unsigned)bad_rest2);
    CHECK(bad_seal1 == 0u && bad_nrm1 == 0u && half_off < 1e-4, "ST3 type 1 sealed: every met pair bit-equal (%u, %u differ), at the pair's average within %.2g units",
          (unsigned)bad_seal1, (unsigned)bad_nrm1, half_off);
    CHECK(bad_rest1 == 0u, "ST3 type 1: every vertex not met bit-equal to the rigid draw (%u differ)", (unsigned)bad_rest1);
    CHECK(low2 <= 0.005 && low1 <= 0.005, "ST3 the plant's lowest point: within %.5f (type 2) and %.5f (type 1) of the rigid draw's (0.005; feet whose seams lie "
          "inside them; the owner's real shapes are OF's measure)", low2, low1);
    printf("  info  the lowest point's largest change by row: 0 %.4f, 11 %.4f, 13 %.4f, 23 %.4f, 33 %.4f\n", row_low[0], row_low[1], row_low[2], row_low[3],
           row_low[4]);
    CHECK(move_vs_gap > 0.0 && move_vs_gap <= gap_rigid + 1e-5, "ST3 the largest move the scratch reports: %.4f units (at most the rigid gap %.4f)", move_vs_gap, gap_rigid);
    CHECK(bad_hidden == 0u, "ST3 the left knee not drawn for a pair: its two seams not applied, the left thigh and shin as the rigid draw without it, the rest sealed");
    mark = g_log_n;
    sk_stitch_say_pair(g_ctx, "id:st3", &s, 0, sealed2, move_vs_gap);
    sk_stitch_say_frames(g_ctx, "id:st3", sealed2);
    line = said(mark, "skin id:st3: stitched this pair: ", " joins (type 2), 0 rim points held, sealed in the buffer; the largest move ");
    CHECK(line != NULL && said(mark, "skin id:st3: the 60 Hz frames between two pairs: ", " met points sealed") != NULL, "ST3 the self-check lines: %s",
          line != NULL ? line : "(none)");
    hash_u32(sealed2);
    free(member);
    free(sp);
    free(sn);
    sa1_meshbuf_free(g_ctx, &R.b);
    sa1_meshbuf_free(g_ctx, &T2.b);
    sa1_meshbuf_free(g_ctx, &T2u.b);
    sa1_meshbuf_free(g_ctx, &T1.b);
    sa1_meshbuf_free(g_ctx, &Rh.b);
    sa1_meshbuf_free(g_ctx, &T2h.b);
    free(gm.buf);
    sk_stitch_free(g_ctx, &s);
    bt_free(&t);
}
/* ==== 1.0.0-beta1b2 (lane jit-weld; sadc docs/research/gsa1_100_jitter.md 4.5-4.7 and 5.3 with its Review, the owner's answers 46 and 48) ==============
 * The widened stitch at the joints the GAME welds: the joint table and the weld pairs are read from the loaded charset (Sonic's own PL_JOIN_VERTEX list,
 * numbers only, at run time), the models are built here from numbers on Sonic's tree (or are Sonic's own disc model in memory for FW0 / GW6).
 *   ST6  open edges (rule 1): a tube's two ends are two loops, a UV split's duplicate points merge (no extra open edge), a closed shell has none.
 *   ST7  near meets (FW1): rings 0.002 and 0.008 off meet (groups of 2, mutual nearest), bit-equal after the seal at every pair and every in-between
 *        frame (60-165 Hz and the uneven model U); a ring 0.015 off does not meet (it is held as a rim); a pair outside the game's table never meets.
 *   ST8  held rims (FW2): a rim overlapping its parent by 0.12 is held (RIM <= 0.02 at pairs, <= 0.05 between, every rate); NO_RIMS opens it; the
 *        loop share; one direction per joint (and the other direction when the destination has no loop); never across the legs; the blend by distance
 *        is continuous (no switch, no spike) on a bad pose.
 *   ST9  folds and stretch on the made legs through Sonic's rows 0, 11, 13, 23, 33: beta 1b's table (type 2), the widened one (type 2 with rims) and
 *        halfway, per joint; GW4's bounds.
 *   ST10 hostile shapes at the caps: the near and rim searches within 100 ms, at most 8,192 rims, deterministic.
 *   ST11 the report's counts and the lines against a made leg's known numbers.
 *   GW6  Sonic's own model as a tree: every weld entry of the game fits by index (FW0), and the stitched points equal the game's own welded points
 *        (sa1_pose_evaluate's PL_JOIN_VERTEX) within 1e-4 in every posed frame.
 * In the negative control build (-DSTB1B: beta 1b's sa1_skin_stitch.c and header) these print beta 1b's numbers and the gates it fails. */
#if defined(SK_STITCH_F_HALF)
#define ST_WIDE 1
#else
#define ST_WIDE 0
#endif

#ifndef SA1_SKIN_ANIM_NO_RIMS
#define SA1_SKIN_ANIM_NO_RIMS 0x1000000u
#endif

#if ST_WIDE
#define SK_STITCH_NO_RIMS_FLAG SK_STITCH_F_NO_RIMS
#else
#define SK_STITCH_NO_RIMS_FLAG 0u
#endif

static const double k_rates[6] = { 60.0, 75.0, 100.0, 120.0, 144.0, 165.0 };

/* the game's own joints and weld entries of Sonic's body (the charset's welds of his main object, types 1-3) */
static uint16_t g_gj[64][2];
static uint32_t g_ngj;
#if ST_WIDE
static sk_stitch_weld g_gw[64];
static float g_gwd[64][16];
static uint32_t g_ngw;
#endif

static void game_welds(void)
{
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    const sa1_object *o = &SA1_VEC(cs->objects, sa1_object)[cs->main_object];
    uint32_t i, k, j;
    g_ngj = 0;
    for (i = 0; i < cs->num_welds && g_ngj < 64u; i++) {
        const sa1_weld *w = &cs->welds[i];
        int dup = 0;
        if (w->object != cs->main_object || w->type < 1u || w->type > 3u || w->src_node < 0 || w->dst_node < 0 || w->pairs == NULL || w->num_pairs == 0u) {
            continue;
        }
        for (j = 0; j < g_ngj; j++) {
            dup |= g_gj[j][0] == (uint16_t)w->src_node && g_gj[j][1] == (uint16_t)w->dst_node;
        }
        if (!dup) {
            g_gj[g_ngj][0] = (uint16_t)w->src_node;
            g_gj[g_ngj][1] = (uint16_t)w->dst_node;
            g_ngj++;
        }
#if ST_WIDE
        if (g_ngw < 64u && w->num_pairs <= 16u) {
            sk_stitch_weld *e = &g_gw[g_ngw];
            const sa1_model *ms = o->nodes[w->src_node].model >= 0 ? &SA1_VEC(cs->models, sa1_model)[o->nodes[w->src_node].model] : NULL;
            const sa1_model *md = o->nodes[w->dst_node].model >= 0 ? &SA1_VEC(cs->models, sa1_model)[o->nodes[w->dst_node].model] : NULL;
            e->src_node = (uint16_t)w->src_node;
            e->dst_node = (uint16_t)w->dst_node;
            e->type = w->type;
            e->num_pairs = w->num_pairs;
            e->pairs = (const uint16_t(*)[2])w->pairs;
            e->base_dist = g_gwd[g_ngw];
            for (k = 0; k < w->num_pairs; k++) {
                uint32_t a = w->pairs[2u * k], b = w->pairs[2u * k + 1u];
                double pa[3], pb[3];
                if (ms == NULL || md == NULL || a >= ms->num_points || b >= md->num_points) {
                    g_gwd[g_ngw][k] = -1.0f;
                    continue;
                }
                for (j = 0; j < 3u; j++) {
                    const double *rs = g_rest[w->src_node], *rd = g_rest[w->dst_node];
                    pa[j] = rs[4 * j] * ms->points[3u * a] + rs[4 * j + 1] * ms->points[3u * a + 1u] + rs[4 * j + 2] * ms->points[3u * a + 2u] + rs[4 * j + 3];
                    pb[j] = rd[4 * j] * md->points[3u * b] + rd[4 * j + 1] * md->points[3u * b + 1u] + rd[4 * j + 2] * md->points[3u * b + 2u] + rd[4 * j + 3];
                }
                g_gwd[g_ngw][k] = (float)sqrt((pa[0] - pb[0]) * (pa[0] - pb[0]) + (pa[1] - pb[1]) * (pa[1] - pb[1]) + (pa[2] - pb[2]) * (pa[2] - pb[2]));
            }
            g_ngw++;
        }
#endif
    }
}

/* the widened inputs of a built tree: its triangles as uint32 point indices, the game's joint table (and its weld entries when `welds`) */
typedef struct btx {
    uint32_t *tri[BT_MAX];
    const uint32_t *trip[BT_MAX];
    uint32_t ntri[BT_MAX];
} btx;

static void bt_widen(btree *t, btx *x, int welds)
{
    uint32_t k, i;
    memset(x, 0, sizeof *x);
    for (k = 0; k < t->n; k++) {
        x->tri[k] = (uint32_t *)malloc(12u * (size_t)t->pc[k].ntri + 12u);
        for (i = 0; i < 3u * t->pc[k].ntri; i++) {
            x->tri[k][i] = t->pc[k].tri[i];
        }
        x->trip[k] = x->tri[k];
        x->ntri[k] = t->pc[k].ntri;
    }
#if ST_WIDE
    t->in.tri = x->trip;
    t->in.ntri = x->ntri;
    t->in.joints = (const uint16_t(*)[2])g_gj;
    t->in.num_joints = g_ngj;
    if (welds) {
        t->in.welds = g_gw;
        t->in.num_welds = g_ngw;
    }
#else
    (void)welds;
#endif
}

static void btx_free(btx *x)
{
    uint32_t k;
    for (k = 0; k < BT_MAX; k++) {
        free(x->tri[k]);
    }
    memset(x, 0, sizeof *x);
}

/* the draw matrices of t's pieces at Sonic's row `row`, frame fr (his node matrices; each piece D = W(node) * inv(W0(node)) * rest(piece)). 0: the row is
   not on his body tree */
static int pose_at(const btree *t, int32_t row, double fr, double (*D)[12], double *nframes)
{
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    const sa1_action *a;
    const sa1_motion *mo;
    uint32_t k, q;
    if ((uint32_t)row >= cs->num_actions) {
        return 0;
    }
    a = &cs->actions[row];
    if (a->object != cs->main_object || a->motion < 0) {
        return 0;
    }
    mo = &SA1_VEC(cs->motions, sa1_motion)[a->motion];
    if (nframes != NULL) {
        *nframes = (double)mo->num_frames;
    }
    if (sa1_pose_evaluate(g_ctx, cs, g_inst, cs->main_object, a->motion, (float)fr, SA1_POSE_MODEL_SPACE | SA1_POSE_NO_WELD) != SA1_OK) {
        return 0;
    }
    for (k = 0; k < t->n; k++) {
        double W[12], inv0[12], x[12];
        for (q = 0; q < 12u; q++) {
            W[q] = (double)g_inst->node_mtx[12u * t->node[k] + q];
        }
        m_inv(g_rest[t->node[k]], inv0);
        m_mul(W, inv0, x);
        m_mul(x, t->rest[k], D[k]);
    }
    return 1;
}

/* the emit with the stitch's flags (0 rigid when s is NULL) */
static int emit_flags(const btree *t, const gmem *gm, const uint32_t *model, uint32_t mat_addr, const double (*D)[12], const sk_stitch *s, uint32_t flags,
                      st3_buf *o, uint8_t *sp, uint8_t *sn)
{
    sa1_emit_info ei;
    uint32_t k;
    sa1_meshbuf_reset(&o->b);
    o->largest = 0.0;
    o->sealed = 0;
    memset(&ei, 0, sizeof ei);
    ei.reader = g_read;
    ei.user = (void *)(uintptr_t)gm;
    ei.ctx = g_ctx;
    ei.source = SA1_SOURCE_CHARACTER;
    for (k = 0; k < t->n; k++) {
        sa1_emit_info e = ei;
        o->v0[k] = o->b.nv;
        if (s != NULL && sk_stitch_piece(s, &t->in, k, D, NULL, flags, sp, sn, &o->largest)) {
            e.snap = 1;
            e.snap_np = t->np[k];
            e.snap_pts = sp;
            e.snap_nrm = t->nrm[k] != NULL ? sn : NULL;
            e.snap_mats = g_read((void *)(uintptr_t)gm, mat_addr, 20u);
            e.snap_nmat = 1;
        }
        if (sa1_pose_emit_model_ex(g_ctx, &o->b, &e, model[k], D[k]) != SA1_OK) {
            return -1;
        }
    }
    if (s != NULL) {
        o->sealed = sk_stitch_seal(s, flags, o->v0, o->b.nv, o->b.pos, o->b.nrm);
    }
    return 0;
}

/* the in-between frames of the rates and of U: alpha values in (0, 1) (U: the beta 1b session's histogram, a fixed LCG, plan 5.2) */
static uint32_t alphas(double *a, uint32_t cap)
{
    uint32_t n = 0, r, k;
    uint32_t lcg = 12345u;
    for (r = 0; r < 6u; r++) {
        double per = k_rates[r] / 30.0;     /* render frames a pair of two 60 Hz steps */
        for (k = 1; (double)k < per && n < cap; k++) {
            a[n++] = (double)k / per;
        }
    }
    for (k = 0; k < 24u && n < cap; k++) {
        lcg = lcg * 1664525u + 1013904223u;
        a[n++] = 0.02 + 0.96 * (double)(lcg >> 8) / 16777216.0;
    }
    return n;
}

/* an SA1-space point in the emitter's host units (as the buffer holds it) */
static void to_host(const double w[3], float o[3])
{
    float f[3];
    f[0] = (float)w[0];
    f[1] = (float)w[1];
    f[2] = (float)w[2];
    sa1_to_host_point(g_ctx, f, o);
}

/* ---- one made leg (Sonic's nodes 55 thigh, 54 knee, 51 shin, 52 shoe, 53 toe): tubes of two rings of 8, each seam set by legopt ----------------------- */
#define LK 8u
typedef struct legopt {
    double knee_off;        /* the knee's upper ring moved this far off the thigh's lower ring, across the leg (0: met exactly) */
    double knee_lap;        /* ... or back along the leg into the thigh by this much (a rim overlapping its parent) */
    uint32_t knee_far;      /* of the knee's upper ring, this many points moved 0.5 outwards (the loop share) */
    int knee_cap;           /* the knee's upper ring closed by a fan: no open loop there (the other direction is then held) */
    double shin_off, shin_lap;
    double ankle;           /* the shoe's back ring this far off the shin's lower ring (51 > 52 is no joint of the game's) */
    double toe_off;
    uint32_t stray;         /* 1: an open triangle on node 64 (the other leg's knee) inside the thigh: never held (55 > 64 is no joint) */
} legopt;

typedef struct legmap2 {
    uint32_t piece[5];
    uint32_t ring[5][2];    /* each piece's two rings' first points */
    uint32_t stray_piece;
} legmap2;

static void build_leg(btree *t, const legopt *o, legmap2 *m)
{
    static const uint32_t nodes[5] = { 55, 54, 51, 52, 53 };
    static const double down[3] = { 0.0, -1.0, 0.0 }, fwd[3] = { 1.0, 0.0, 0.0 };
    double O[6][3], ax[5][3], R[5][2] = { { 0.45, 0.40 }, { 0.40, 0.35 }, { 0.35, 0.30 }, { 0.30, 0.32 }, { 0.32, 0.20 } };
    uint32_t j;
    bt_init(t);
    memset(m, 0, sizeof *m);
    for (j = 0; j < 5u; j++) {
        origin_of(nodes[j], O[j]);
        m->piece[j] = bt_piece(t, nodes[j], g_rest[nodes[j]]);
    }
    for (j = 0; j < 4u; j++) {
        dir_of(O[j], O[j + 1u], j < 3u ? down : fwd, ax[j]);
    }
    ax[4][0] = ax[3][0];
    ax[4][1] = ax[3][1];
    ax[4][2] = ax[3][2];
    O[5][0] = O[4][0] + 0.6 * ax[4][0];
    O[5][1] = O[4][1] + 0.6 * ax[4][1];
    O[5][2] = O[4][2] + 0.6 * ax[4][2];
    for (j = 0; j < 5u; j++) {
        double sh[3] = { 0.0, 0.0, 0.0 }, off = 0.0, lap = 0.0, across[3];
        uint32_t k = m->piece[j], r0, r1;
        if (j == 1u) {
            off = o->knee_off;
            lap = o->knee_lap;
        } else if (j == 2u) {
            off = o->shin_off;
            lap = o->shin_lap;
        } else if (j == 3u) {
            off = o->ankle;
        } else if (j == 4u) {
            off = o->toe_off;
        }
        ring_point(O[j], ax[j > 0u ? j - 1u : 0u], 1.0, 0, 4u, across);
        across[0] -= O[j][0];
        across[1] -= O[j][1];
        across[2] -= O[j][2];
        v_norm(across);
        sh[0] = off * across[0] - lap * ax[j > 0u ? j - 1u : 0u][0];
        sh[1] = off * across[1] - lap * ax[j > 0u ? j - 1u : 0u][1];
        sh[2] = off * across[2] - lap * ax[j > 0u ? j - 1u : 0u][2];
        /* its upper ring on the parent's lower ring (the parent's axis), then its own lower ring */
        r0 = add_ring(t, k, O[j], ax[j > 0u ? j - 1u : 0u], R[j > 0u ? j - 1u : 0u][1], LK, sh, ax[j]);
        if (j == 0u) {
            /* the thigh's top: its own radius at the hip */
            uint32_t i;
            t->pc[k].np = r0;
            r0 = add_ring(t, k, O[0], ax[0], R[0][0], LK, NULL, ax[0]);
            (void)i;
        }
        if (j == 1u && o->knee_far > 0u) {
            uint32_t i;
            for (i = 0; i < o->knee_far && i < LK; i++) {
                double p[3], c[3];
                bt_world(t, k, r0 + i, p);
                c[0] = p[0] - O[1][0];
                c[1] = p[1] - O[1][1];
                c[2] = p[2] - O[1][2];
                v_norm(c);
                p[0] += 0.5 * c[0];
                p[1] += 0.5 * c[1];
                p[2] += 0.5 * c[2];
                t->pc[k].np = r0 + i;
                bt_point(t, k, p, c);
            }
            t->pc[k].np = r0 + LK;
        }
        {
            /* a middle ring too (a limb has rings between its ends: its own points off the seams' planes) */
            double mid[3];
            uint32_t rm;
            mid[0] = 0.5 * (O[j][0] + O[j + 1u][0]);
            mid[1] = 0.5 * (O[j][1] + O[j + 1u][1]);
            mid[2] = 0.5 * (O[j][2] + O[j + 1u][2]);
            rm = add_ring(t, k, mid, ax[j], 0.5 * (R[j > 0u ? j - 1u : 0u][1] + R[j][1]) * 1.05, LK, NULL, ax[j]);
            r1 = add_ring(t, k, O[j + 1u], ax[j], R[j][1], LK, NULL, ax[j]);
            add_tube(t, k, r0, LK, rm, LK);
            add_tube(t, k, rm, LK, r1, LK);
        }
        if (j == 1u && o->knee_cap) {
            double c[3];
            uint32_t ci, i;
            bt_world(t, k, r0, c);
            for (i = 1; i < LK; i++) {
                double p[3];
                bt_world(t, k, r0 + i, p);
                c[0] += p[0];
                c[1] += p[1];
                c[2] += p[2];
            }
            c[0] /= (double)LK;
            c[1] /= (double)LK;
            c[2] /= (double)LK;
            ci = bt_point(t, k, c, ax[0]);
            for (i = 0; i < LK; i++) {
                bt_tri(t, k, ci, r0 + (i + 1u) % LK, r0 + i);
            }
        }
        m->ring[j][0] = r0;
        m->ring[j][1] = r1;
    }
    if (o->stray) {
        double p[3], q[3];
        uint32_t k = bt_piece(t, 64, g_rest[64]), a, b, c;
        bt_world(t, m->piece[0], m->ring[0][1], p);
        q[0] = p[0] + 0.05;
        q[1] = p[1] + 0.05;
        q[2] = p[2];
        a = bt_point(t, k, q, NULL);
        q[2] += 0.05;
        b = bt_point(t, k, q, NULL);
        q[0] -= 0.05;
        c = bt_point(t, k, q, NULL);
        bt_tri(t, k, a, b, c);
        m->stray_piece = k;
    }
}

/* the rims of piece k in s (0 when it has none) */
static uint32_t rims_of(const sk_stitch *s, uint32_t k)
{
#if ST_WIDE
    return (s->rfirst != NULL && k < s->num_parts) ? s->rfirst[k + 1u] - s->rfirst[k] : 0u;
#else
    (void)s;
    (void)k;
    return 0u;
#endif
}

/* ---- ST6 ------------------------------------------------------------------------------------------------------------------------------------------ */
static void test_st6(void)
{
    btree t;
    btx x;
    sk_stitch s;
    double O[3], O2[3], ax[3] = { 0.0, -1.0, 0.0 }, c1[3];
    uint32_t k, a0, a1, i, dA, dB, open_plain = 0, loops_plain = 0, open_split = 0, loops_split = 0, open_none = 1, oct_open = 1;
    printf("ST6 open edges (rule 1): points merged by their 12 bytes, edges of one triangle, their loops\n");
    for (i = 0; i < 2u; i++) {
        bt_init(&t);
        k = bt_piece(&t, 54, g_rest[54]);
        origin_of(54, O);
        c1[0] = O[0];
        c1[1] = O[1] - 0.8;
        c1[2] = O[2];
        a0 = add_ring(&t, k, O, ax, 0.4, 8u, NULL, ax);
        a1 = add_ring(&t, k, c1, ax, 0.35, 8u, NULL, ax);
        add_tube(&t, k, a0, 8u, a1, 8u);
        if (i == 1u) {
            /* a UV split along column 0: its two points again (the same bytes), the last column's two triangles using the copies */
            double p[3];
            uint32_t tt;
            bt_world(&t, k, a0, p);
            dA = bt_point(&t, k, p, NULL);
            bt_world(&t, k, a1, p);
            dB = bt_point(&t, k, p, NULL);
            for (tt = t.pc[k].ntri - 2u; tt < t.pc[k].ntri; tt++) {
                uint32_t q;
                for (q = 0; q < 3u; q++) {
                    if (t.pc[k].tri[3u * tt + q] == a0) {
                        t.pc[k].tri[3u * tt + q] = (uint16_t)dA;
                    } else if (t.pc[k].tri[3u * tt + q] == a1) {
                        t.pc[k].tri[3u * tt + q] = (uint16_t)dB;
                    }
                }
            }
        }
        /* a closed octahedron on node 55, 3 units off: no open edge */
        k = bt_piece(&t, 55, g_rest[55]);
        origin_of(55, O2);
        {
            static const int8_t v6[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
            static const uint8_t f8[8][3] = { { 0, 2, 4 }, { 2, 1, 4 }, { 1, 3, 4 }, { 3, 0, 4 }, { 2, 0, 5 }, { 1, 2, 5 }, { 3, 1, 5 }, { 0, 3, 5 } };
            uint32_t q, b0 = t.pc[k].np;
            for (q = 0; q < 6u; q++) {
                double p[3];
                p[0] = O2[0] + 3.0 + 0.2 * v6[q][0];
                p[1] = O2[1] + 0.2 * v6[q][1];
                p[2] = O2[2] + 0.2 * v6[q][2];
                bt_point(&t, k, p, NULL);
            }
            for (q = 0; q < 8u; q++) {
                bt_tri(&t, k, b0 + f8[q][0], b0 + f8[q][1], b0 + f8[q][2]);
            }
        }
        bt_finish(&t, i ? "st6/split.sa1mdl" : "st6/tube.sa1mdl", 1);
        bt_widen(&t, &x, 0);
        sk_stitch_build(g_ctx, &t.in, &s);
#if ST_WIDE
        if (i == 0u) {
            open_plain = s.open_points;
            loops_plain = s.open_loops;
        } else {
            open_split = s.open_points;
            loops_split = s.open_loops;
        }
        oct_open &= rims_of(&s, 1) == 0u;
#endif
        sk_stitch_free(g_ctx, &s);
#if ST_WIDE
        t.in.tri = NULL;
        sk_stitch_build(g_ctx, &t.in, &s);
        open_none &= s.open_points == 0u;
        sk_stitch_free(g_ctx, &s);
#endif
        btx_free(&x);
        bt_free(&t);
    }
    CHECK(open_plain == 16u && loops_plain == 2u, "ST6 a tube of two rings of 8: %u open-edge points in %u loops (16 in 2), the octahedron none", (unsigned)open_plain,
          (unsigned)loops_plain);
    CHECK(open_split == 16u && loops_split == 2u, "ST6 the same tube with a UV split (two points twice, the same 12 bytes): %u points in %u loops (merged first: no "
          "open edge along the split)", (unsigned)open_split, (unsigned)loops_split);
    CHECK(open_none && oct_open, "ST6 without triangles no open edge is known (nothing near, nothing held); a closed shell holds nothing");
    hash_u32(open_plain * 1000u + loops_plain);
}

/* the met groups of s (each other member against its group's first) bit-equal in b; *n counts the pairs looked at */
static uint32_t groups_unequal(const sk_stitch *s, const st3_buf *b, int half, uint32_t *n)
{
    uint32_t g, q, bad = 0;
    for (g = 0; g < s->ngroups; g++) {
        uint32_t m0 = s->gfirst[g], src = b->v0[s->mem[m0][0]] + s->mem[m0][1];
        for (q = m0 + 1u; q < s->gfirst[g + 1u]; q++) {
            uint32_t v = b->v0[s->mem[q][0]] + s->mem[q][1];
            if (!half && s->mem[q][0] == s->mem[m0][0]) {
                continue;
            }
            (*n)++;
            bad += memcmp(b->b.pos + 3u * v, b->b.pos + 3u * src, 12u) != 0;
        }
    }
    return bad;
}

/* ---- ST7 ------------------------------------------------------------------------------------------------------------------------------------------ */
static void test_st7(void)
{
    static const double offs[3] = { 0.002, 0.008, 0.03 };
    static const int32_t rows[5] = { 0, 11, 13, 23, 33 };
    uint32_t vi, near_n[3] = { 0, 0, 0 }, rim_n[3] = { 0, 0, 0 }, exact_n[3] = { 0, 0, 0 }, mutual_ok = 1, bad_pair = 0, bad_mid = 0, looked = 0, frames = 0;
    uint32_t outside_near = 0, outside_rim = 0;
    double al[64];
    uint32_t na = alphas(al, 64u);
    printf("ST7 near meets (FW1): the knee's upper ring %.3f, %.3f and %.3f off the thigh's, at the game's joint 55>54 (the table read from the disc: %u "
           "joints)\n", offs[0], offs[1], offs[2], (unsigned)g_ngj);
    for (vi = 0; vi < 3u; vi++) {
        btree t;
        btx x;
        legmap2 m;
        legopt o;
        sk_stitch s;
        memset(&o, 0, sizeof o);
        o.knee_off = offs[vi];
        o.ankle = 0.005;        /* within SK_STITCH_NEAR, but 51 > 52 is no joint of the game's: never met */
        build_leg(&t, &o, &m);
        bt_finish(&t, "st7/leg.sa1mdl", 1);
        bt_widen(&t, &x, 0);
        sk_stitch_build(g_ctx, &t.in, &s);
#if ST_WIDE
        near_n[vi] = s.near_points;
        exact_n[vi] = s.exact_points;
        rim_n[vi] = rims_of(&s, m.piece[1]);
        outside_rim += rims_of(&s, m.piece[3]) + rims_of(&s, m.piece[2]);
        {
            /* each near group: 2 points, the knee's ring point i with the thigh's lower ring point i */
            uint32_t i;
            for (i = 0; vi < 2u && i < LK; i++) {
                int32_t ga = group_of(&s, m.piece[1], m.ring[1][0] + i), gb = group_of(&s, m.piece[0], m.ring[0][1] + i);
                if (ga < 0 || ga != gb || s.gfirst[ga + 1] - s.gfirst[ga] != 2u) {
                    mutual_ok = 0;
                }
            }
            for (i = 0; i < LK; i++) {
                outside_near += group_of(&s, m.piece[3], m.ring[3][0] + i) >= 0;
            }
        }
#endif
        if (vi < 2u) {
            gmem gm;
            uint32_t model[BT_MAX], mat_addr, ri, f;
            uint8_t *sp = (uint8_t *)malloc(12u * s.scratch_points + 12u), *sn = (uint8_t *)malloc(12u * s.scratch_points + 12u);
            st3_buf B[2], M;
            double D[BT_MAX][12];
            memset(B, 0, sizeof B);
            memset(&M, 0, sizeof M);
            bt_models(&t, &gm, model, &mat_addr);
            for (ri = 0; ri < 5u; ri++) {
                for (f = 0; f < 8u; f++) {
                    double nf = 0.0;
                    uint32_t half, ai;
                    if (!pose_at(&t, rows[ri], 0.0, D, &nf) || !pose_at(&t, rows[ri], nf * (double)f / 8.0, D, NULL)) {
                        continue;
                    }
                    for (half = 0; half < 2u; half++) {
                        if (emit_flags(&t, &gm, model, mat_addr, (const double(*)[12])D, &s, half, &B[0], sp, sn) != 0 ||
                            !pose_at(&t, rows[ri], nf * ((double)f + 0.5) / 8.0, D, NULL) ||
                            emit_flags(&t, &gm, model, mat_addr, (const double(*)[12])D, &s, half, &B[1], sp, sn) != 0 ||
                            !pose_at(&t, rows[ri], nf * (double)f / 8.0, D, NULL)) {
                            bad_pair++;
                            continue;
                        }
                        frames++;
                        bad_pair += groups_unequal(&s, &B[0], (int)half, &looked) + groups_unequal(&s, &B[1], (int)half, &looked);
                        /* the frames between the two pairs: their vertices lerped (render_interp's local points of one piece lerp the same way), sealed again */
                        for (ai = 0; ai < na && B[0].b.nv == B[1].b.nv; ai++) {
                            uint32_t v;
                            M = B[0];
                            M.b.pos = (float *)malloc(12u * (size_t)B[0].b.nv + 12u);
                            for (v = 0; v < 3u * B[0].b.nv; v++) {
                                M.b.pos[v] = (float)((1.0 - al[ai]) * (double)B[0].b.pos[v] + al[ai] * (double)B[1].b.pos[v]);
                            }
                            sk_stitch_seal(&s, half, M.v0, M.b.nv, M.b.pos, NULL);
                            bad_mid += groups_unequal(&s, &M, (int)half, &looked);
                            free(M.b.pos);
                        }
                    }
                }
            }
            sa1_meshbuf_free(g_ctx, &B[0].b);
            sa1_meshbuf_free(g_ctx, &B[1].b);
            free(gm.buf);
            free(sp);
            free(sn);
        }
        sk_stitch_free(g_ctx, &s);
        btx_free(&x);
        bt_free(&t);
    }
#if ST_WIDE
    CHECK(near_n[0] == LK && near_n[1] == LK && mutual_ok, "ST7 rings %.3f and %.3f off: %u and %u near points (8 each), groups of 2, each the mutual nearest pair",
          offs[0], offs[1], (unsigned)near_n[0], (unsigned)near_n[1]);
    CHECK(near_n[2] == 0u && rim_n[2] == LK, "ST7 a ring %.3f off: not met (%u near), held as a rim instead (%u rim points of 8)", offs[2], (unsigned)near_n[2],
          (unsigned)rim_n[2]);
    CHECK(outside_near == 0u && outside_rim == 0u, "ST7 the ankle 0.005 off (within SK_STITCH_NEAR; 51>52, a joint the game leaves open): never met (%u), never held (%u)",
          (unsigned)outside_near, (unsigned)outside_rim);
    CHECK(exact_n[0] == 2u * LK && exact_n[2] == 2u * LK, "ST7 the exact rule unchanged beside them: %u and %u exact points (the shin and the toe: 16)",
          (unsigned)exact_n[0], (unsigned)exact_n[2]);
#else
    printf("  info  NEGATIVE CONTROL (beta 1b): near points none: the rings %.3f and %.3f off are left open (GW1-GW3 fail as expected)\n", offs[0], offs[1]);
#endif
    CHECK(frames >= 64u && bad_pair == 0u && bad_mid == 0u, "ST7 GW1: every met group bit-equal: %u posed pairs (type 2 and halfway), %u in-between frames each "
          "(60-165 Hz and U), %u member pairs looked at, %u / %u differ", (unsigned)frames, (unsigned)na, (unsigned)looked, (unsigned)bad_pair, (unsigned)bad_mid);
    hash_u32(near_n[0] + 100u * rim_n[2]);
}

/* the RIM measure of piece k's rim points in a buffer: each one's distance from its held place D_to * inv(Rest_to) * Rest_own * p (SA1 units); the largest */
static double rim_measure(const btree *t, const sk_stitch *s, uint32_t k, const st3_buf *b, const double (*D)[12])
{
    double worst = 0.0;
#if ST_WIDE
    uint32_t q;
    for (q = (s->rfirst != NULL ? s->rfirst[k] : 0u); s->rfirst != NULL && q < s->rfirst[k + 1u]; q++) {
        uint32_t r = s->rlist[q], to = s->rim_to[r], pt = s->rim[r][1];
        double inv[12], K[12], x[12], p[3], h[3];
        float hh[3];
        const uint8_t *qq = t->pc[k].pts + 12u * pt;
        m_inv(t->rest[to], inv);
        m_mul(inv, t->rest[k], K);
        m_mul(D[to], K, x);
        p[0] = sa1_rdf32(qq);
        p[1] = sa1_rdf32(qq + 4);
        p[2] = sa1_rdf32(qq + 8);
        h[0] = x[0] * p[0] + x[1] * p[1] + x[2] * p[2] + x[3];
        h[1] = x[4] * p[0] + x[5] * p[1] + x[6] * p[2] + x[7];
        h[2] = x[8] * p[0] + x[9] * p[1] + x[10] * p[2] + x[11];
        to_host(h, hh);
        {
            double d = vdist(b->b.pos + 3u * (b->v0[k] + pt), hh);
            worst = d > worst ? d : worst;
        }
    }
#else
    (void)t;
    (void)s;
    (void)k;
    (void)b;
    (void)D;
#endif
    return worst;
}

/* the same measure on the points of ring r (LK points from `first`) of piece k held to piece `to` (for beta 1b's table, which holds none: the opening) */
static double ring_opening(const btree *t, uint32_t k, uint32_t first, uint32_t to, const st3_buf *b, const double (*D)[12])
{
    double worst = 0.0, inv[12], K[12], x[12];
    uint32_t i;
    m_inv(t->rest[to], inv);
    m_mul(inv, t->rest[k], K);
    m_mul(D[to], K, x);
    for (i = 0; i < LK; i++) {
        const uint8_t *qq = t->pc[k].pts + 12u * (first + i);
        double p[3], h[3], d;
        float hh[3];
        p[0] = sa1_rdf32(qq);
        p[1] = sa1_rdf32(qq + 4);
        p[2] = sa1_rdf32(qq + 8);
        h[0] = x[0] * p[0] + x[1] * p[1] + x[2] * p[2] + x[3];
        h[1] = x[4] * p[0] + x[5] * p[1] + x[6] * p[2] + x[7];
        h[2] = x[8] * p[0] + x[9] * p[1] + x[10] * p[2] + x[11];
        to_host(h, hh);
        d = vdist(b->b.pos + 3u * (b->v0[k] + first + i), hh);
        worst = d > worst ? d : worst;
    }
    return worst;
}

/* RIM between two pairs as render_interp draws a rim point: its piece's transform at the in-between pose (here the motion's own in-between pose stands in
   for the slerp of the two pairs' transforms), its local point the lerp of the two pairs' stitched local points; against its held place at that pose */
static double rim_between(const btree *t, const sk_stitch *s, uint32_t k, const double (*D0)[12], const double (*D1)[12], const double (*Dm)[12], double a,
                          uint8_t *sp, uint8_t *sn, uint8_t *sp0)
{
    double worst = 0.0;
#if ST_WIDE
    uint32_t q;
    if (!sk_stitch_piece(s, &t->in, k, D0, NULL, 0u, sp, sn, NULL)) {
        return 0.0;
    }
    memcpy(sp0, sp, 12u * t->np[k]);
    if (!sk_stitch_piece(s, &t->in, k, D1, NULL, 0u, sp, sn, NULL)) {
        return 0.0;
    }
    for (q = (s->rfirst != NULL ? s->rfirst[k] : 0u); s->rfirst != NULL && q < s->rfirst[k + 1u]; q++) {
        uint32_t r = s->rlist[q], to = s->rim_to[r], pt = s->rim[r][1], c;
        double inv[12], K[12], x[12], p[3], l[3], dr[3], h[3], d;
        const uint8_t *qq = t->pc[k].pts + 12u * pt;
        for (c = 0; c < 3u; c++) {
            l[c] = (1.0 - a) * (double)sa1_rdf32(sp0 + 12u * pt + 4u * c) + a * (double)sa1_rdf32(sp + 12u * pt + 4u * c);
            p[c] = sa1_rdf32(qq + 4u * c);
        }
        m_inv(t->rest[to], inv);
        m_mul(inv, t->rest[k], K);
        m_mul(Dm[to], K, x);
        for (c = 0; c < 3u; c++) {
            h[c] = x[4 * c] * p[0] + x[4 * c + 1] * p[1] + x[4 * c + 2] * p[2] + x[4 * c + 3];
            dr[c] = Dm[k][4 * c] * l[0] + Dm[k][4 * c + 1] * l[1] + Dm[k][4 * c + 2] * l[2] + Dm[k][4 * c + 3];
        }
        d = sqrt((h[0] - dr[0]) * (h[0] - dr[0]) + (h[1] - dr[1]) * (h[1] - dr[1]) + (h[2] - dr[2]) * (h[2] - dr[2]));
        worst = d > worst ? d : worst;
    }
#else
    (void)t; (void)s; (void)k; (void)D0; (void)D1; (void)Dm; (void)a; (void)sp; (void)sn; (void)sp0;
#endif
    return worst;
}

/* ---- ST8 ------------------------------------------------------------------------------------------------------------------------------------------ */
static void test_st8(void)
{
    static const int32_t rows[5] = { 0, 11, 13, 23, 33 };
    btree t;
    btx x;
    legmap2 m;
    legopt o;
    sk_stitch s;
    gmem gm;
    uint32_t model[BT_MAX], mat_addr, ri, f, ai, na, frames = 0, held = 0, thigh_rims = 0, part_rims = 0, part_left = 0, rev_rims = 0, rev_to_ok = 1, stray = 1;
    double al[64], rim_pair = 0.0, rim_mid = 0.0, open_norims = 0.0, open_b1b_mid = 0.0, D[BT_MAX][12], D2[BT_MAX][12], Dm[BT_MAX][12];
    uint8_t *sp, *sn, *sp0;
    st3_buf B[2], NR;
    na = alphas(al, 64u);
    printf("ST8 held rims (FW2): the knee's upper ring 0.12 inside the thigh (joint 55>54 of the game's)\n");
    memset(&o, 0, sizeof o);
    o.knee_lap = 0.12;
    o.stray = 1;
    build_leg(&t, &o, &m);
    bt_finish(&t, "st8/leg.sa1mdl", 1);
    bt_widen(&t, &x, 0);
    sk_stitch_build(g_ctx, &t.in, &s);
    held = rims_of(&s, m.piece[1]);
    thigh_rims = rims_of(&s, m.piece[0]);
    stray = rims_of(&s, m.stray_piece) == 0u;
    bt_models(&t, &gm, model, &mat_addr);
    sp = (uint8_t *)malloc(12u * (s.scratch_points + 64u));
    sn = (uint8_t *)malloc(12u * (s.scratch_points + 64u));
    sp0 = (uint8_t *)malloc(12u * (s.scratch_points + 64u));
    memset(B, 0, sizeof B);
    memset(&NR, 0, sizeof NR);
    for (ri = 0; ri < 5u; ri++) {
        for (f = 0; f < 8u; f++) {
            double nf = 0.0;
            /* two pairs one frame of the motion apart (about a pair of the game's 60 Hz steps in a run) */
            if (!pose_at(&t, rows[ri], 0.0, D, &nf) || !pose_at(&t, rows[ri], nf * (double)f / 8.0, D, NULL) ||
                !pose_at(&t, rows[ri], nf * (double)f / 8.0 + 1.0, D2, NULL)) {
                continue;
            }
            if (emit_flags(&t, &gm, model, mat_addr, (const double(*)[12])D, &s, 0u, &B[0], sp, sn) != 0 ||
                emit_flags(&t, &gm, model, mat_addr, (const double(*)[12])D2, &s, 0u, &B[1], sp, sn) != 0 ||
                emit_flags(&t, &gm, model, mat_addr, (const double(*)[12])D, &s, SK_STITCH_NO_RIMS_FLAG, &NR, sp, sn) != 0) {
                continue;
            }
            frames++;
            {
                double r0 = ST_WIDE ? rim_measure(&t, &s, m.piece[1], &B[0], (const double(*)[12])D) : ring_opening(&t, m.piece[1], m.ring[1][0], m.piece[0], &B[0], (const double(*)[12])D);
                double r1 = ring_opening(&t, m.piece[1], m.ring[1][0], m.piece[0], &NR, (const double(*)[12])D);
                rim_pair = r0 > rim_pair ? r0 : rim_pair;
                open_norims = r1 > open_norims ? r1 : open_norims;
            }
            /* between the two pairs: the pose at the in-between frame, the drawn point the lerp of the two pairs' (render_interp's local points, its
               transform interpolated: here the motion's own in-between pose stands in for its slerp) */
            for (ai = 0; ai < na && B[0].b.nv == B[1].b.nv; ai++) {
                double r;
                if (!pose_at(&t, rows[ri], nf * (double)f / 8.0 + al[ai], Dm, NULL)) {
                    continue;
                }
                if (ST_WIDE) {
                    r = rim_between(&t, &s, m.piece[1], (const double(*)[12])D, (const double(*)[12])D2, (const double(*)[12])Dm, al[ai], sp, sn, sp0);
                    rim_mid = r > rim_mid ? r : rim_mid;
                } else {
                    r = ring_opening(&t, m.piece[1], m.ring[1][0], m.piece[0], &B[0], (const double(*)[12])D);
                    open_b1b_mid = r > open_b1b_mid ? r : open_b1b_mid;
                }
            }
        }
    }
    sa1_meshbuf_free(g_ctx, &B[0].b);
    sa1_meshbuf_free(g_ctx, &B[1].b);
    sa1_meshbuf_free(g_ctx, &NR.b);
    free(gm.buf);
    free(sp);
    free(sn);
    free(sp0);
    sk_stitch_free(g_ctx, &s);
    btx_free(&x);
    bt_free(&t);
    /* the loop share: 3 of the ring's 8 points 0.5 out (5 of 8 within: 62 %, under 75 %) */
    memset(&o, 0, sizeof o);
    o.knee_lap = 0.12;
    o.knee_far = 3u;
    build_leg(&t, &o, &m);
    bt_finish(&t, "st8/share.sa1mdl", 1);
    bt_widen(&t, &x, 0);
    sk_stitch_build(g_ctx, &t.in, &s);
    part_rims = rims_of(&s, m.piece[1]);
#if ST_WIDE
    part_left = s.open_left;
#endif
    sk_stitch_free(g_ctx, &s);
    btx_free(&x);
    bt_free(&t);
    /* the other direction: the knee's upper ring closed (no open loop there), so the thigh's lower loop is held to the knee */
    memset(&o, 0, sizeof o);
    o.knee_lap = 0.12;
    o.knee_cap = 1;
    build_leg(&t, &o, &m);
    bt_finish(&t, "st8/reverse.sa1mdl", 1);
    bt_widen(&t, &x, 0);
    sk_stitch_build(g_ctx, &t.in, &s);
    rev_rims = rims_of(&s, m.piece[0]);
#if ST_WIDE
    {
        uint32_t q;
        for (q = (s.rfirst != NULL ? s.rfirst[m.piece[0]] : 0u); s.rfirst != NULL && q < s.rfirst[m.piece[0] + 1u]; q++) {
            rev_to_ok &= s.rim_to[s.rlist[q]] == m.piece[1];
        }
        rev_to_ok &= rims_of(&s, m.piece[1]) == 0u;
    }
#endif
    sk_stitch_free(g_ctx, &s);
    btx_free(&x);
    bt_free(&t);
#if ST_WIDE
    CHECK(held == LK && thigh_rims == 0u, "ST8 the knee's ring 0.12 inside the thigh: %u rim points held (8), the thigh's own ring not (%u: one direction per joint)",
          (unsigned)held, (unsigned)thigh_rims);
    CHECK(frames >= 32u && rim_pair <= 0.02 && rim_mid <= 0.05, "ST8 GW2: RIM at the %u posed pairs %.6f (<= 0.02), at %u in-between frames each (60-165 Hz "
          "and U) %.4f (<= 0.05)", (unsigned)frames, rim_pair, (unsigned)na, rim_mid);
    CHECK(open_norims > 0.05, "ST8 NO_RIMS: the ring opens again, up to %.4f units", open_norims);
    CHECK(part_rims == 0u && part_left == 5u, "ST8 the loop share: 5 of 8 points within (62 %%, under 75 %%): not held (%u rims), the 5 counted as left (%u)",
          (unsigned)part_rims, (unsigned)part_left);
    CHECK(rev_rims == LK && rev_to_ok, "ST8 the knee's ring closed: the thigh's lower loop held to the knee instead (%u rims, every one to the knee, none on the knee)",
          (unsigned)rev_rims);
    CHECK(stray, "ST8 an open triangle of node 64 (the other leg) inside the thigh: never held (55 > 64 is no joint of the game's)");
#else
    printf("  info  NEGATIVE CONTROL (beta 1b): no rim held; the knee's ring opens up to %.4f units at the pairs and %.4f between (GW2 fails as expected)\n",
           rim_pair, open_b1b_mid);
    (void)held; (void)thigh_rims; (void)part_rims; (void)part_left; (void)rev_rims; (void)rev_to_ok; (void)stray; (void)open_norims; (void)rim_mid;
#endif
    hash_u32(held * 7u + rev_rims);
}

/* the pull's blend on a bad pose: the knee turned about the hip far past any stride, 0.5 degrees a step to 180; each rim point's move from its own place
   continuous in the turn and never past PULL + FADE */
static void test_st8_blend(void)
{
#if ST_WIDE
    btree t;
    btx x;
    legmap2 m;
    legopt o;
    sk_stitch s;
    uint32_t a, k, jumps = 0, free_at_end = 0;
    double prev_move = -1.0, worst_step = 0.0, worst_move = 0.0;
    uint8_t *sp, *sn;
    memset(&o, 0, sizeof o);
    o.knee_lap = 0.12;
    build_leg(&t, &o, &m);
    bt_finish(&t, "st8/blend.sa1mdl", 1);
    bt_widen(&t, &x, 0);
    sk_stitch_build(g_ctx, &t.in, &s);
    sp = (uint8_t *)malloc(12u * (s.scratch_points + 8u));
    sn = (uint8_t *)malloc(12u * (s.scratch_points + 8u));
    for (a = 0; a <= 360u; a++) {
        double D[BT_MAX][12], R[12], T[12], axis[3] = { 0.0, 0.0, 1.0 }, move = 0.0;
        sk_stitch_stats st;
        for (k = 0; k < t.n; k++) {
            memcpy(D[k], t.rest[k], sizeof D[k]);
        }
        /* the knee and everything below it turned about a point 3 units off the knee (a broken file's pivot) */
        m_rot(axis, 0.5 * (double)a, R);
        R[3] = 3.0 - (R[0] * 3.0);
        R[7] = -(R[4] * 3.0);
        R[11] = -(R[8] * 3.0);
        for (k = 1; k < 5u; k++) {
            m_mul(R, t.rest[m.piece[k]], T);
            memcpy(D[m.piece[k]], T, sizeof T);
        }
        memset(&st, 0, sizeof st);
        sk_stitch_piece_ex(&s, &t.in, m.piece[1], (const double(*)[12])D, NULL, 0u, sp, sn, &st);
        move = st.rim_largest;
        if (prev_move >= 0.0) {
            double step = fabs(move - prev_move);
            worst_step = step > worst_step ? step : worst_step;
            jumps += step > 0.25;
        }
        worst_move = move > worst_move ? move : worst_move;
        prev_move = move;
        if (a == 360u) {
            free_at_end = st.rims_free;
        }
    }
    CHECK(jumps == 0u && worst_move <= 2.5 + 2.0 && free_at_end == LK, "ST8 the blend on a bad pose (the knee turned to 180 degrees about a pivot 3 units off): "
          "the rims' largest move changes by at most %.4f units a half degree (no switch), at most %.3f units (PULL + FADE 4.5), all %u let go at the end",
          worst_step, worst_move, (unsigned)free_at_end);
    free(sp);
    free(sn);
    sk_stitch_free(g_ctx, &s);
    btx_free(&x);
    bt_free(&t);
#endif
}


/* ---- ST8 between pairs: the frames render_interp draws, each piece's transform slerped and its local points lerped (as sa1_character.c's RN_LOCAL),
   then the 60 Hz frame's seal and sk_stitch_rims_frame; at an ordinary pair and at a pose jump ------------------------------------------------------- */
static void q_m2q(const double r[9], double q[4])
{
    double tr = r[0] + r[4] + r[8], s;
    if (tr > 0.0) {
        s = sqrt(tr + 1.0) * 2.0;
        q[0] = 0.25 * s; q[1] = (r[7] - r[5]) / s; q[2] = (r[2] - r[6]) / s; q[3] = (r[3] - r[1]) / s;
    } else if (r[0] > r[4] && r[0] > r[8]) {
        s = sqrt(1.0 + r[0] - r[4] - r[8]) * 2.0;
        q[0] = (r[7] - r[5]) / s; q[1] = 0.25 * s; q[2] = (r[1] + r[3]) / s; q[3] = (r[2] + r[6]) / s;
    } else if (r[4] > r[8]) {
        s = sqrt(1.0 + r[4] - r[0] - r[8]) * 2.0;
        q[0] = (r[2] - r[6]) / s; q[1] = (r[1] + r[3]) / s; q[2] = 0.25 * s; q[3] = (r[5] + r[7]) / s;
    } else {
        s = sqrt(1.0 + r[8] - r[0] - r[4]) * 2.0;
        q[0] = (r[3] - r[1]) / s; q[1] = (r[2] + r[6]) / s; q[2] = (r[5] + r[7]) / s; q[3] = 0.25 * s;
    }
}

static void q_interp(const double a[12], const double b[12], double t, double o[12])
{
    double ra[9], rb[9], sa[3], sb[3], qa[4], qb[4], q[4], d, th, wa, wb, l, R[9];
    int c, r;
    for (c = 0; c < 3; c++) {
        sa[c] = sqrt(a[c] * a[c] + a[4 + c] * a[4 + c] + a[8 + c] * a[8 + c]);
        sb[c] = sqrt(b[c] * b[c] + b[4 + c] * b[4 + c] + b[8 + c] * b[8 + c]);
        for (r = 0; r < 3; r++) {
            ra[3 * r + c] = a[4 * r + c] / sa[c];
            rb[3 * r + c] = b[4 * r + c] / sb[c];
        }
    }
    q_m2q(ra, qa);
    q_m2q(rb, qb);
    d = qa[0] * qb[0] + qa[1] * qb[1] + qa[2] * qb[2] + qa[3] * qb[3];
    if (d < 0.0) {
        d = -d;
        for (c = 0; c < 4; c++) {
            qb[c] = -qb[c];
        }
    }
    if (d > 0.9995) {
        wa = 1.0 - t;
        wb = t;
    } else {
        th = acos(d);
        wa = sin((1.0 - t) * th) / sin(th);
        wb = sin(t * th) / sin(th);
    }
    l = 0.0;
    for (c = 0; c < 4; c++) {
        q[c] = wa * qa[c] + wb * qb[c];
        l += q[c] * q[c];
    }
    l = sqrt(l);
    for (c = 0; c < 4; c++) {
        q[c] /= l;
    }
    R[0] = 1 - 2 * (q[2] * q[2] + q[3] * q[3]); R[1] = 2 * (q[1] * q[2] - q[0] * q[3]); R[2] = 2 * (q[1] * q[3] + q[0] * q[2]);
    R[3] = 2 * (q[1] * q[2] + q[0] * q[3]); R[4] = 1 - 2 * (q[1] * q[1] + q[3] * q[3]); R[5] = 2 * (q[2] * q[3] - q[0] * q[1]);
    R[6] = 2 * (q[1] * q[3] - q[0] * q[2]); R[7] = 2 * (q[2] * q[3] + q[0] * q[1]); R[8] = 1 - 2 * (q[1] * q[1] + q[2] * q[2]);
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) {
            o[4 * r + c] = R[3 * r + c] * ((1.0 - t) * sa[c] + t * sb[c]);
        }
        o[4 * r + 3] = (1.0 - t) * a[4 * r + 3] + t * b[4 * r + 3];
    }
}

/* one frame between pairs A and B of t (table s): every piece's vertices (host units, v0 = each piece's first) as render_interp draws them; then (fix) the
   seal and sk_stitch_rims_frame. Returns RIM there (SA1 units), the largest over the rims */
static double st8_frame_f(const btree *t, const sk_stitch *s, const double (*DA)[12], const double (*DB)[12], double al, int fix, uint32_t flags,
                          uint32_t *wrote)
{
    static float pos[3u * 4096u];
    static uint32_t v0[BT_MAX];
    static uint8_t la[BT_MAX][12u * 256u], lb[BT_MAX][12u * 256u], sn[12u * 256u];
    double worst = 0.0, Dm[BT_MAX][12];
    uint32_t k, v, nv = 0, q;
    for (k = 0; k < t->n; k++) {
        if (!sk_stitch_piece(s, &t->in, k, DA, NULL, flags, la[k], sn, NULL)) {
            memcpy(la[k], t->pc[k].pts, 12u * t->np[k]);
        }
        if (!sk_stitch_piece(s, &t->in, k, DB, NULL, flags, lb[k], sn, NULL)) {
            memcpy(lb[k], t->pc[k].pts, 12u * t->np[k]);
        }
        q_interp(DA[k], DB[k], al, Dm[k]);
        v0[k] = nv;
        for (v = 0; v < t->np[k] && nv < 4096u; v++, nv++) {
            double l[3], w[3];
            float h[3];
            uint32_t c;
            for (c = 0; c < 3u; c++) {
                l[c] = (1.0 - al) * (double)sa1_rdf32(la[k] + 12u * v + 4u * c) + al * (double)sa1_rdf32(lb[k] + 12u * v + 4u * c);
            }
            for (c = 0; c < 3u; c++) {
                w[c] = Dm[k][4 * c] * l[0] + Dm[k][4 * c + 1] * l[1] + Dm[k][4 * c + 2] * l[2] + Dm[k][4 * c + 3];
            }
            to_host(w, h);
            memcpy(pos + 3u * nv, h, 12u);
        }
    }
    if (fix) {
        sk_stitch_seal(s, flags, v0, nv, pos, NULL);
#if ST_WIDE
        *wrote += sk_stitch_rims_frame(g_ctx, s, flags, v0, nv, pos);
#endif
    }
#if ST_WIDE
    for (q = 0; q < s->nrims; q++) {
        uint32_t own = s->rim[q][0], pt = s->rim[q][1], to = s->rim_to[q], c;
        double inv[12], K[12], x[12], p[3], h[3], d;
        float hh[3];
        m_inv(t->rest[to], inv);
        m_mul(inv, t->rest[own], K);
        m_mul(Dm[to], K, x);
        for (c = 0; c < 3u; c++) {
            p[c] = sa1_rdf32(t->pc[own].pts + 12u * pt + 4u * c);
        }
        for (c = 0; c < 3u; c++) {
            h[c] = x[4 * c] * p[0] + x[4 * c + 1] * p[1] + x[4 * c + 2] * p[2] + x[4 * c + 3];
        }
        to_host(h, hh);
        d = vdist(pos + 3u * (v0[own] + pt), hh);
        worst = d > worst ? d : worst;
    }
#else
    (void)q;
    (void)wrote;
#endif
    return worst;
}

static double st8_frame(const btree *t, const sk_stitch *s, const double (*DA)[12], const double (*DB)[12], double al, int fix, uint32_t *wrote)
{
    return st8_frame_f(t, s, DA, DB, al, fix, 0u, wrote);
}

static void test_st8_frames(void)
{
#if ST_WIDE
    static const int32_t rows[5] = { 0, 11, 13, 23, 33 };
    btree t;
    btx x;
    legmap2 m;
    legopt o;
    sk_stitch s;
    double al[64], DA[BT_MAX][12], DB[BT_MAX][12], DJ[BT_MAX][12], DX[BT_MAX][12], plain = 0.0, plain_fix = 0.0, jump = 0.0, jump_fix = 0.0, wild = 0.0,
           wild_fix = 0.0;
    uint32_t na = alphas(al, 64u), ri, f, ai, wrote = 0, frames = 0;
    memset(&o, 0, sizeof o);
    o.knee_lap = 0.12;
    o.shin_lap = 0.12;
    build_leg(&t, &o, &m);
    bt_finish(&t, "st8/frames.sa1mdl", 1);
    bt_widen(&t, &x, 0);
    sk_stitch_build(g_ctx, &t.in, &s);
    for (ri = 0; ri < 5u; ri++) {
        for (f = 0; f < 8u; f++) {
            double nf = 0.0;
            if (!pose_at(&t, rows[ri], 0.0, DA, &nf) || !pose_at(&t, rows[ri], nf * (double)f / 8.0, DA, NULL) ||
                !pose_at(&t, rows[ri], nf * (double)f / 8.0 + 1.0, DB, NULL) || !pose_at(&t, rows[ri], nf * ((double)f + 2.0) / 8.0, DJ, NULL) ||
                !pose_at(&t, rows[(ri + 2u) % 5u], nf * (double)(7u - f) / 8.0, DX, NULL)) {
                continue;
            }
            for (ai = 0; ai < na; ai++) {
                double r;
                r = st8_frame(&t, &s, (const double(*)[12])DA, (const double(*)[12])DB, al[ai], 0, &wrote);
                plain = r > plain ? r : plain;
                r = st8_frame(&t, &s, (const double(*)[12])DA, (const double(*)[12])DB, al[ai], 1, &wrote);
                plain_fix = r > plain_fix ? r : plain_fix;
                /* a pose jump: a quarter of the row's cycle in one pair */
                r = st8_frame(&t, &s, (const double(*)[12])DA, (const double(*)[12])DJ, al[ai], 0, &wrote);
                jump = r > jump ? r : jump;
                r = st8_frame(&t, &s, (const double(*)[12])DA, (const double(*)[12])DJ, al[ai], 1, &wrote);
                jump_fix = r > jump_fix ? r : jump_fix;
                /* (info) a wild one: another row's pose in one pair, where render_interp would pop past half a turn */
                r = st8_frame(&t, &s, (const double(*)[12])DA, (const double(*)[12])DX, al[ai], 0, &wrote);
                wild = r > wild ? r : wild;
                r = st8_frame(&t, &s, (const double(*)[12])DA, (const double(*)[12])DX, al[ai], 1, &wrote);
                wild_fix = r > wild_fix ? r : wild_fix;
                frames++;
            }
        }
    }
    CHECK(frames > 0u && plain_fix <= 0.05 && jump_fix <= 0.05 && wrote > 0u, "ST8 GW2 between pairs as render_interp draws them (each piece's transform "
          "slerped, its local points lerped), %u frames: one frame of the motion apart RIM %.4f, a quarter cycle apart %.4f; with the 60 Hz frame's "
          "sk_stitch_rims_frame %.5f and %.5f (<= 0.05)", (unsigned)frames, plain, jump, plain_fix, jump_fix);
    printf("  info  ... another row's pose in one pair: %.4f, with sk_stitch_rims_frame %.4f (the pieces torn apart past SK_STITCH_RIM_PULL there: the blend "
           "lets go, as at a pair)\n", wild, wild_fix);
    sk_stitch_free(g_ctx, &s);
    btx_free(&x);
    bt_free(&t);
    /* fix-weld (v-weld 2026-11-22: halfway, the frame's rims stayed on the lerp wherever an anchor was a met group's source): the knee's rim held to the
       thigh while its lower ring meets the shin exactly, so the knee's points are rims, sources and the middle ring; its anchors come from the middle ring
       (no group's point: valid in both modes), and the halfway frames hold the rims too */
    {
        uint32_t knee, kind = 0, wrote_h = 0, frames_h = 0, odd = 1, k;
        double half = 0.0, half_fix = 0.0;
        memset(&o, 0, sizeof o);
        o.knee_lap = 0.12;
        build_leg(&t, &o, &m);
        bt_finish(&t, "st8/frames-half.sa1mdl", 1);
        bt_widen(&t, &x, 0);
        sk_stitch_build(g_ctx, &t.in, &s);
        knee = m.piece[1];
        for (k = 0; k < t.n; k++) {
            if (rims_of(&s, k) > 0u || (s.rim_to != NULL && s.nrims > 0u)) {
                uint32_t r, used = rims_of(&s, k) > 0u;
                for (r = 0; r < s.nrims && !used; r++) {
                    used = s.rim_to[r] == k;
                }
                if (used && s.anchor_ok != NULL && !(s.anchor_ok[k] & 1u)) {
                    odd = 0;
                }
            }
        }
        kind = s.anchor_ok != NULL ? s.anchor_ok[knee] : 0u;
        for (ri = 0; ri < 5u; ri++) {
            for (f = 0; f < 8u; f++) {
                double nf = 0.0;
                if (!pose_at(&t, rows[ri], 0.0, DA, &nf) || !pose_at(&t, rows[ri], nf * (double)f / 8.0, DA, NULL) ||
                    !pose_at(&t, rows[ri], nf * ((double)f + 2.0) / 8.0, DJ, NULL)) {
                    continue;
                }
                for (ai = 0; ai < na; ai++) {
                    double r = st8_frame_f(&t, &s, (const double(*)[12])DA, (const double(*)[12])DJ, al[ai], 0, SK_STITCH_F_HALF, &wrote_h);
                    half = r > half ? r : half;
                    r = st8_frame_f(&t, &s, (const double(*)[12])DA, (const double(*)[12])DJ, al[ai], 1, SK_STITCH_F_HALF, &wrote_h);
                    half_fix = r > half_fix ? r : half_fix;
                    frames_h++;
                }
            }
        }
        hash_table(&s);
        CHECK(s.ngroups > 0u && rims_of(&s, knee) > 0u && odd && frames_h > 0u && wrote_h > 0u && half_fix <= 0.05,
              "ST8 halfway (SK_STITCH_F_HALF) between pairs: the knee's %u rims held to the thigh, its lower ring met exactly (%u groups); every rimmed "
              "piece anchored by points of no group (the knee's kind %u: 1 four points, 3 a flat set), %u frames a quarter cycle apart: RIM %.4f, with "
              "sk_stitch_rims_frame %.5f (<= 0.05)", (unsigned)rims_of(&s, knee), (unsigned)s.ngroups, (unsigned)kind, (unsigned)frames_h, half, half_fix);
        sk_stitch_free(g_ctx, &s);
        btx_free(&x);
        bt_free(&t);
    }
#endif
}

/* ---- ST12 (fix-weld): a weighted model's bone, a BARE piece (points, no triangle of its own) carrying a copy of its mesh's points: the mesh follows the
   bone (v-weld 2026-11-22: such a body's limbs did not bend, the exact rule moved only the bone's invisible copies) ------------------------------------ */
static void test_st12(void)
{
#if ST_WIDE && defined(SK_STITCH_HAS_FOLLOW)
    btree t;
    btx x;
    sk_stitch s, s0;
    double O34[3], O33[3], O29[3], a1[3], a2[3], mid[3], D[BT_MAX][12], R[12], T1[12], T2[12], ax[3] = { 0.0, 0.0, 1.0 };
    static uint8_t sp[12u * 256u], sn[12u * 256u];
    static float pos[3u * 256u];
    uint32_t A, B, rA0, rA1, i, g, src_b = 0, src_a0 = 0, half_ok = 1, b_moved = 0, b_moved_h = 0, nv, v0[BT_MAX];
    int wa, wb, wah, wbh;
    double gap = 0.0, gap_h = 0.0, gap0 = 0.0, sealed_gap = 0.0, b_shift = 0.0;
    static const double down[3] = { 0.0, -1.0, 0.0 };
    bt_init(&t);
    origin_of(34, O34);
    origin_of(33, O33);
    origin_of(29, O29);
    dir_of(O34, O33, down, a1);
    dir_of(O33, O29, a1, a2);
    mid[0] = 0.5 * (O33[0] + O29[0]);
    mid[1] = 0.5 * (O33[1] + O29[1]);
    mid[2] = 0.5 * (O33[2] + O29[2]);
    /* the upper arm's mesh reaches down the forearm (its last ring halfway to the wrist); the forearm's bone holds a copy of that ring, no triangle */
    A = bt_piece(&t, 34, g_rest[34]);
    rA0 = add_ring(&t, A, O34, a1, 0.20, LK, NULL, a1);
    (void)add_ring(&t, A, O33, a1, 0.19, LK, NULL, a1);
    rA1 = add_ring(&t, A, mid, a2, 0.18, LK, NULL, a2);
    add_tube(&t, A, rA0, LK, rA0 + LK, LK);
    add_tube(&t, A, rA0 + LK, LK, rA1, LK);
    B = bt_piece(&t, 33, g_rest[33]);
    for (i = 0; i < LK; i++) {
        double w[3];
        bt_world(&t, A, rA1 + i, w);
        bt_point(&t, B, w, a2);
    }
    bt_finish(&t, "st12/bone.sa1mdl", 1);
    /* beta 1b's inputs (no triangles handed in): the exact rule's old source, the shallower piece (the mesh) */
    sk_stitch_build(g_ctx, &t.in, &s0);
    for (g = 0; g < s0.ngroups; g++) {
        src_a0 += s0.mem[s0.gfirst[g]][0] == A;
    }
    bt_widen(&t, &x, 0);
    sk_stitch_build(g_ctx, &t.in, &s);
    for (g = 0; g < s.ngroups; g++) {
        src_b += s.mem[s.gfirst[g]][0] == B && s.gfollow != NULL && s.gfollow[g] == 1u;
    }
    hash_table(&s);
    hash_u32(s.follow_groups);
    CHECK(s0.ngroups == LK && src_a0 == LK && s0.gfollow == NULL && s.ngroups == LK && src_b == LK && s.follow_groups == LK && s.follow_points == LK &&
              s.dst_points == LK,
          "ST12 a bare piece (node 33: %u points, no triangle) holding a copy of its mesh's last ring (node 34): without the triangles the mesh is the "
          "source of the %u groups (%u: beta 1b's rule); with them the bone is (%u of %u groups follow it, %u mesh points take its place)",
          (unsigned)LK, (unsigned)s0.ngroups, (unsigned)src_a0, (unsigned)src_b, (unsigned)s.ngroups, (unsigned)s.follow_points);
    /* a pair with the elbow bent 90 degrees: the forearm's bone turned about the elbow, the upper arm as at rest */
    for (i = 0; i < t.n; i++) {
        memcpy(D[i], t.rest[i], sizeof D[i]);
    }
    ax[0] = a1[1] * 0.0 - a1[2] * 1.0;
    ax[1] = a1[2] * 0.0 - a1[0] * 0.0;
    ax[2] = a1[0] * 1.0 - a1[1] * 0.0;
    if (sqrt(ax[0] * ax[0] + ax[1] * ax[1] + ax[2] * ax[2]) < 1e-3) {
        ax[0] = 1.0;
        ax[1] = 0.0;
        ax[2] = 0.0;
    }
    m_rot(ax, 90.0, R);
    memset(T1, 0, sizeof T1);
    memset(T2, 0, sizeof T2);
    T1[0] = T1[5] = T1[10] = 1.0;
    T2[0] = T2[5] = T2[10] = 1.0;
    T1[3] = -O33[0];
    T1[7] = -O33[1];
    T1[11] = -O33[2];
    T2[3] = O33[0];
    T2[7] = O33[1];
    T2[11] = O33[2];
    m_mul(R, T1, T1);
    m_mul(T2, T1, T1);
    m_mul(T1, t.rest[B], D[B]);
    wa = sk_stitch_piece(&s, &t.in, A, (const double(*)[12])D, NULL, 0u, sp, sn, NULL);
    for (i = 0; i < LK; i++) {
        double pa[3], pb[3], l[3], e;
        uint32_t c;
        for (c = 0; c < 3u; c++) {
            l[c] = sa1_rdf32(sp + 12u * (rA1 + i) + 4u * c);
        }
        for (c = 0; c < 3u; c++) {
            pa[c] = D[A][4 * c] * l[0] + D[A][4 * c + 1] * l[1] + D[A][4 * c + 2] * l[2] + D[A][4 * c + 3];
            pb[c] = D[B][4 * c] * sa1_rdf32(t.pc[B].pts + 12u * i) + D[B][4 * c + 1] * sa1_rdf32(t.pc[B].pts + 12u * i + 4u) +
                    D[B][4 * c + 2] * sa1_rdf32(t.pc[B].pts + 12u * i + 8u) + D[B][4 * c + 3];
        }
        e = sqrt((pa[0] - pb[0]) * (pa[0] - pb[0]) + (pa[1] - pb[1]) * (pa[1] - pb[1]) + (pa[2] - pb[2]) * (pa[2] - pb[2]));
        gap = e > gap ? e : gap;
        for (c = 0; c < 3u; c++) {
            l[c] = sa1_rdf32(t.pc[A].pts + 12u * (rA1 + i) + 4u * c);
            pa[c] = D[A][4 * c] * l[0] + D[A][4 * c + 1] * l[1] + D[A][4 * c + 2] * l[2] + D[A][4 * c + 3];
        }
        e = sqrt((pa[0] - pb[0]) * (pa[0] - pb[0]) + (pa[1] - pb[1]) * (pa[1] - pb[1]) + (pa[2] - pb[2]) * (pa[2] - pb[2]));
        gap0 = e > gap0 ? e : gap0;
    }
    wb = sk_stitch_piece(&s, &t.in, B, (const double(*)[12])D, NULL, 0u, sp, sn, NULL);
    b_moved = (uint32_t)wb;
    /* halfway: such a group stays type 2 (the bone's copy is never drawn) */
    wah = sk_stitch_piece(&s, &t.in, A, (const double(*)[12])D, NULL, SK_STITCH_F_HALF, sp, sn, NULL);
    for (i = 0; i < LK; i++) {
        double pa[3], pb[3], l[3], e;
        uint32_t c;
        for (c = 0; c < 3u; c++) {
            l[c] = sa1_rdf32(sp + 12u * (rA1 + i) + 4u * c);
        }
        for (c = 0; c < 3u; c++) {
            pa[c] = D[A][4 * c] * l[0] + D[A][4 * c + 1] * l[1] + D[A][4 * c + 2] * l[2] + D[A][4 * c + 3];
            pb[c] = D[B][4 * c] * sa1_rdf32(t.pc[B].pts + 12u * i) + D[B][4 * c + 1] * sa1_rdf32(t.pc[B].pts + 12u * i + 4u) +
                    D[B][4 * c + 2] * sa1_rdf32(t.pc[B].pts + 12u * i + 8u) + D[B][4 * c + 3];
        }
        e = sqrt((pa[0] - pb[0]) * (pa[0] - pb[0]) + (pa[1] - pb[1]) * (pa[1] - pb[1]) + (pa[2] - pb[2]) * (pa[2] - pb[2]));
        gap_h = e > gap_h ? e : gap_h;
    }
    wbh = sk_stitch_piece(&s, &t.in, B, (const double(*)[12])D, NULL, SK_STITCH_F_HALF, sp, sn, NULL);
    b_moved_h = (uint32_t)wbh;
    half_ok = wah && !wbh && gap_h <= 1e-5;
    CHECK(wa && !b_moved && gap <= 1e-5 && gap0 > 0.1 && half_ok, "ST12 a pair with the elbow bent 90 degrees: the mesh's ring on the bone's copy within %.2g "
          "units (type 2) and %.2g (halfway: still type 2), the bone's own points unmoved (%u, %u); drawn rigid the ring stays %.3f units off (beta 1b's rule "
          "moved only the bone's invisible copy)", gap, gap_h, (unsigned)b_moved, (unsigned)b_moved_h, gap0);
    /* the seal, halfway: the bone's vertices stay, the mesh's take theirs (bit-equal) */
    nv = 0;
    for (i = 0; i < t.n; i++) {
        uint32_t v;
        int moved = sk_stitch_piece(&s, &t.in, i, (const double(*)[12])D, NULL, SK_STITCH_F_HALF, sp, sn, NULL);
        v0[i] = nv;
        for (v = 0; v < t.np[i] && nv < 256u; v++, nv++) {
            const uint8_t *q = (moved ? sp : t.pc[i].pts) + 12u * v;
            double w[3];
            uint32_t c;
            for (c = 0; c < 3u; c++) {
                w[c] = D[i][4 * c] * sa1_rdf32(q) + D[i][4 * c + 1] * sa1_rdf32(q + 4) + D[i][4 * c + 2] * sa1_rdf32(q + 8) + D[i][4 * c + 3];
            }
            to_host(w, pos + 3u * nv);
        }
    }
    {
        float before[3u * LK];
        memcpy(before, pos + 3u * v0[B], sizeof before);
        sk_stitch_seal(&s, SK_STITCH_F_HALF, v0, nv, pos, NULL);
        for (i = 0; i < LK; i++) {
            double d = vdist(pos + 3u * (v0[A] + rA1 + i), pos + 3u * (v0[B] + i)), e = vdist(before + 3u * i, pos + 3u * (v0[B] + i));
            sealed_gap = d > sealed_gap ? d : sealed_gap;
            b_shift = e > b_shift ? e : b_shift;
        }
    }
    CHECK(sealed_gap == 0.0 && b_shift == 0.0, "ST12 the seal, halfway: the mesh's ring bit-equal to the bone's copy (%.3g), the bone's vertices where its own "
          "matrix puts them (%.3g)", sealed_gap, b_shift);
    sk_stitch_free(g_ctx, &s);
    sk_stitch_free(g_ctx, &s0);
    btx_free(&x);
    bt_free(&t);
#elif ST_WIDE
    printf("  info  ST12 not in this build: its sa1_skin_stitch.h has no bare-piece sources (SK_STITCH_HAS_FOLLOW)\n");
#endif
}

/* ---- ST10: hostile shapes at the caps ------------------------------------------------------------------------------------------------------------- */
static uint32_t g_lcg = 1u;
static double lcg01(void)
{
    g_lcg = g_lcg * 1664525u + 1013904223u;
    return (double)(g_lcg >> 8) / 16777216.0;
}

static void test_st10(void)
{
    btree t;
    btx x;
    sk_stitch s, s2;
    double ms, ms3[3];
    uint32_t shape, n = 16000u;
    printf("ST10 hostile shapes at the caps: two pieces at the game's joint 55>54, 16,000 points each\n");
    for (shape = 0; shape < 3u; shape++) {
        uint32_t k, i;
        int same = 1;
        bt_init(&t);
        g_lcg = 7u + shape;
        for (k = 0; k < 2u; k++) {
            uint32_t pc = bt_piece(&t, k == 0u ? 55u : 54u, g_rest[k == 0u ? 55u : 54u]);
            double O[3];
            origin_of(54, O);
            for (i = 0; i < n; i++) {
                double p[3];
                if (shape == 0u) {          /* scattered in a 0.25 cube: every triangle its own loop, all within SK_STITCH_RIM */
                    p[0] = O[0] + 0.25 * lcg01();
                    p[1] = O[1] + 0.25 * lcg01();
                    p[2] = O[2] + 0.25 * lcg01();
                } else if (shape == 1u) {   /* all at one place: the merge leaves one point a piece, every triangle degenerate */
                    p[0] = O[0];
                    p[1] = O[1];
                    p[2] = O[2];
                } else {                    /* a 2e-3 grid, the two pieces interleaved: many near candidates within SK_STITCH_NEAR */
                    p[0] = O[0] + 2e-3 * (double)(i % 40u) + 1e-3 * (double)k;
                    p[1] = O[1] + 2e-3 * (double)((i / 40u) % 40u);
                    p[2] = O[2] + 2e-3 * (double)(i / 1600u);
                }
                bt_point(&t, pc, p, NULL);
            }
            for (i = 0; i + 2u < n; i += 3u) {
                bt_tri(&t, pc, i, i + 1u, i + 2u);
            }
        }
        bt_finish(&t, "st10/hostile.sa1mdl", 0);
        bt_widen(&t, &x, 0);
        g_log_print = 0;
        ms = timed_build(&t, &s, ms3);
        sk_stitch_build(g_ctx, &t.in, &s2);
        g_log_print = 1;
#if ST_WIDE
        same = s.nrims == s2.nrims && s.ngroups == s2.ngroups && s.near_points == s2.near_points && s.open_left == s2.open_left &&
               (s.nrims == 0u || (memcmp(s.rim, s2.rim, 4u * s.nrims) == 0 && memcmp(s.rim_to, s2.rim_to, 2u * s.nrims) == 0)) &&
               (s.nmembers == 0u || memcmp(s.mem, s2.mem, 4u * s.nmembers) == 0);
        CHECK((ms < 100.0 || ms3[0] < 100.0) && s.nrims <= 8192u && same, "ST10 shape %u (%s): built in %.1f ms (the least wall time of three; processor %.1f ms), "
              "%u rims (at most 8192), %u near, %u exact, %u left past the cap; built again: the same table", (unsigned)shape,
              shape == 0u ? "scattered, every triangle a loop" : (shape == 1u ? "one place" : "a 2e-3 grid"), ms, ms3[0], (unsigned)s.nrims,
              (unsigned)s.near_points, (unsigned)s.exact_points, (unsigned)s.left_bound);
        hash_u32(s.nrims ^ (s.near_points << 16));
#else
        printf("  info  NEGATIVE CONTROL shape %u: built in %.1f ms, %u met\n", (unsigned)shape, ms, (unsigned)s.dst_points);
        (void)same;
#endif
        sk_stitch_free(g_ctx, &s);
        sk_stitch_free(g_ctx, &s2);
        btx_free(&x);
        bt_free(&t);
    }
}

/* ---- ST9: folds and stretch (stitch section 3.4's measure) ------------------------------------------------------------------------------------------ */
typedef struct foldsum {
    uint32_t tris, folds;
    double stretch;
} foldsum;

/* the seam triangles of piece k (a corner moved by the table: a member that is not its group's source, or a rim point) in the drawn buffer T against the
   rigid buffer R (the rest normal carried by its own piece): folded past 90 degrees, and their longest edge against the rigid one */
static void folds_of(const btree *t, const sk_stitch *s, int half, uint32_t k, const st3_buf *T, const st3_buf *R, foldsum *o)
{
    uint8_t moved[512];
    uint32_t i, g, q;
    memset(moved, 0, sizeof moved);
    for (g = 0; g < s->ngroups; g++) {
        for (q = s->gfirst[g] + (half ? 0u : 1u); q < s->gfirst[g + 1u]; q++) {
            if (s->mem[q][0] == k && s->mem[q][1] < 512u) {
                moved[s->mem[q][1]] = 1u;
            }
        }
    }
#if ST_WIDE
    for (q = (s->rfirst != NULL ? s->rfirst[k] : 0u); s->rfirst != NULL && q < s->rfirst[k + 1u]; q++) {
        if (s->rim[s->rlist[q]][1] < 512u) {
            moved[s->rim[s->rlist[q]][1]] = 1u;
        }
    }
#endif
    for (i = 0; i < t->pc[k].ntri; i++) {
        uint32_t a = t->pc[k].tri[3u * i], b = t->pc[k].tri[3u * i + 1u], c = t->pc[k].tri[3u * i + 2u], e;
        double n1[3], n2[3], u[3], v[3], w[3], x[3], dot, l1 = 0.0, l2 = 0.0;
        const float *ta, *tb, *tc, *ra, *rb, *rc;
        if (a >= 512u || b >= 512u || c >= 512u || !(moved[a] | moved[b] | moved[c])) {
            continue;
        }
        ta = T->b.pos + 3u * (T->v0[k] + a);
        tb = T->b.pos + 3u * (T->v0[k] + b);
        tc = T->b.pos + 3u * (T->v0[k] + c);
        ra = R->b.pos + 3u * (R->v0[k] + a);
        rb = R->b.pos + 3u * (R->v0[k] + b);
        rc = R->b.pos + 3u * (R->v0[k] + c);
        for (e = 0; e < 3u; e++) {
            u[e] = (double)tb[e] - ta[e];
            v[e] = (double)tc[e] - ta[e];
            w[e] = (double)rb[e] - ra[e];
            x[e] = (double)rc[e] - ra[e];
        }
        n1[0] = u[1] * v[2] - u[2] * v[1];
        n1[1] = u[2] * v[0] - u[0] * v[2];
        n1[2] = u[0] * v[1] - u[1] * v[0];
        n2[0] = w[1] * x[2] - w[2] * x[1];
        n2[1] = w[2] * x[0] - w[0] * x[2];
        n2[2] = w[0] * x[1] - w[1] * x[0];
        dot = n1[0] * n2[0] + n1[1] * n2[1] + n1[2] * n2[2];
        o->tris++;
        o->folds += dot < 0.0;
        l1 = vdist(ta, tb);
        l1 = vdist(tb, tc) > l1 ? vdist(tb, tc) : l1;
        l1 = vdist(tc, ta) > l1 ? vdist(tc, ta) : l1;
        l2 = vdist(ra, rb);
        l2 = vdist(rb, rc) > l2 ? vdist(rb, rc) : l2;
        l2 = vdist(rc, ra) > l2 ? vdist(rc, ra) : l2;
        if (l2 > 1e-9 && l1 / l2 > o->stretch) {
            o->stretch = l1 / l2;
        }
    }
}

static void st9_run(const legopt *o, int widened, uint32_t flags, foldsum *knee, foldsum *shin)
{
    static const int32_t rows[5] = { 0, 11, 13, 23, 33 };
    btree t;
    btx x;
    legmap2 m;
    sk_stitch s;
    gmem gm;
    uint32_t model[BT_MAX], mat_addr, ri, f;
    uint8_t *sp, *sn;
    st3_buf T, R;
    double D[BT_MAX][12];
    build_leg(&t, o, &m);
    bt_finish(&t, "st9/leg.sa1mdl", 1);
    memset(&x, 0, sizeof x);
    if (widened) {
        bt_widen(&t, &x, 0);
    }
    sk_stitch_build(g_ctx, &t.in, &s);
    bt_models(&t, &gm, model, &mat_addr);
    sp = (uint8_t *)malloc(12u * (s.scratch_points + 8u));
    sn = (uint8_t *)malloc(12u * (s.scratch_points + 8u));
    memset(&T, 0, sizeof T);
    memset(&R, 0, sizeof R);
    for (ri = 0; ri < 5u; ri++) {
        for (f = 0; f < 8u; f++) {
            double nf = 0.0;
            if (!pose_at(&t, rows[ri], 0.0, D, &nf) || !pose_at(&t, rows[ri], nf * (double)f / 8.0, D, NULL)) {
                continue;
            }
            if (emit_flags(&t, &gm, model, mat_addr, (const double(*)[12])D, &s, flags, &T, sp, sn) != 0 ||
                emit_flags(&t, &gm, model, mat_addr, (const double(*)[12])D, NULL, 0u, &R, sp, sn) != 0) {
                continue;
            }
            folds_of(&t, &s, (flags & 1u) != 0u, m.piece[1], &T, &R, knee);
            folds_of(&t, &s, (flags & 1u) != 0u, m.piece[2], &T, &R, shin);
        }
    }
    sa1_meshbuf_free(g_ctx, &T.b);
    sa1_meshbuf_free(g_ctx, &R.b);
    free(gm.buf);
    free(sp);
    free(sn);
    sk_stitch_free(g_ctx, &s);
    btx_free(&x);
    bt_free(&t);
}

static double pct(const foldsum *f)
{
    return f->tris ? 100.0 * (double)f->folds / (double)f->tris : 0.0;
}

static void test_st9(void)
{
    legopt ex, lap, nr;
    foldsum a1 = { 0, 0, 0.0 }, a2 = { 0, 0, 0.0 }, b1 = { 0, 0, 0.0 }, b2 = { 0, 0, 0.0 }, c1 = { 0, 0, 0.0 }, c2 = { 0, 0, 0.0 }, d1 = { 0, 0, 0.0 },
            d2 = { 0, 0, 0.0 };
    printf("ST9 folds and stretch on the made leg through Sonic's rows 0, 11, 13, 23, 33 (seam triangles: a corner the table moves)\n");
    memset(&ex, 0, sizeof ex);
    memset(&lap, 0, sizeof lap);
    memset(&nr, 0, sizeof nr);
    ex.knee_off = 0.0;          /* the knee met exactly: beta 1b's table */
    lap.knee_lap = 0.12;        /* the knee's ring 0.12 inside the thigh, the shin's 0.12 inside the knee: held rims */
    lap.shin_lap = 0.12;
    nr.knee_off = 0.008;        /* near rings */
    nr.shin_off = 0.008;
    st9_run(&ex, 0, 0u, &a1, &a2);
    st9_run(&lap, 1, 0u, &b1, &b2);
    st9_run(&ex, 0, 1u, &c1, &c2);
    st9_run(&nr, 1, 1u, &d1, &d2);
    printf("  info  knee / shin seam triangles: beta 1b type 2 (met exactly) %u / %u, folds %.2f / %.2f %%, stretch %.3f / %.3f\n", (unsigned)a1.tris,
           (unsigned)a2.tris, pct(&a1), pct(&a2), a1.stretch, a2.stretch);
#if ST_WIDE
    printf("  info  ... type 2 with rims (0.12 inside) %u / %u, folds %.2f / %.2f %%, stretch %.3f / %.3f\n", (unsigned)b1.tris, (unsigned)b2.tris, pct(&b1),
           pct(&b2), b1.stretch, b2.stretch);
    printf("  info  ... halfway: met exactly %.2f / %.2f %%, near rings %.2f / %.2f %% (stretch %.3f / %.3f)\n", pct(&c1), pct(&c2), pct(&d1), pct(&d2), d1.stretch,
           d2.stretch);
    CHECK(b1.tris > 0u && pct(&b1) <= pct(&a1) + 1.0 && pct(&b2) <= pct(&a2) + 1.0, "ST9 GW4: type 2 with rims folds at most beta 1b's type 2 + 1 point (knee %.2f "
          "against %.2f, shin %.2f against %.2f %%)", pct(&b1), pct(&a1), pct(&b2), pct(&a2));
    CHECK(pct(&c1) <= 1.0 && pct(&c2) <= 1.0 && pct(&d1) <= 1.0 && pct(&d2) <= 1.0, "ST9 GW4: halfway folds at most 1 %% (%.2f, %.2f, %.2f, %.2f)", pct(&c1),
          pct(&c2), pct(&d1), pct(&d2));
    hash_u32(b1.folds * 1000u + b1.tris);
#endif
}

/* ---- ST11: the report and the lines ----------------------------------------------------------------------------------------------------------------- */
static void test_st11(void)
{
#if ST_WIDE
    btree t;
    btx x;
    legmap2 m;
    legopt o;
    sk_stitch s;
    unsigned mark;
    const char *line, *jl, *pl;
    uint16_t bad[3][2];
    uint32_t i;
    printf("ST11 the report's counts and the lines (a made leg: the knee 0.008 off, the shin 0.12 inside the knee, the ankle 0.02 off, the toe met)\n");
    memset(&o, 0, sizeof o);
    o.knee_off = 0.008;
    o.shin_lap = 0.12;
    o.ankle = 0.02;
    build_leg(&t, &o, &m);
    bt_finish(&t, "st11/leg.sa1mdl", 1);
    bt_widen(&t, &x, 0);
    mark = g_log_n;
    sk_stitch_build(g_ctx, &t.in, &s);
    CHECK(s.exact_points == LK && s.near_points == LK && s.game_points == 0u && s.dst_points == 2u * LK && s.joins == 2u && s.nrims == LK && s.rim_joins == 1u &&
          s.rim_loops == 1u && s.joints_used == g_ngj && s.joints_absent == g_ngj - 3u && s.joints_dropped == 0u,
          "ST11 the counts: %u exact, %u near, %u by the game's welds, %u met at %u joins; %u rims in %u loops at %u joins; %u joints used (%u absent, %u dropped); "
          "left %u (the farthest %.4f); open %u points in %u loops", (unsigned)s.exact_points, (unsigned)s.near_points, (unsigned)s.game_points,
          (unsigned)s.dst_points, (unsigned)s.joins, (unsigned)s.nrims, (unsigned)s.rim_loops, (unsigned)s.rim_joins, (unsigned)s.joints_used,
          (unsigned)s.joints_absent, (unsigned)s.joints_dropped, (unsigned)s.open_left, (double)s.open_far, (unsigned)s.open_points, (unsigned)s.open_loops);
    CHECK(s.rim_join[0][0] == 54u && s.rim_join[0][1] == 51u && s.rim_join[0][2] == LK && s.njrep == 3u, "ST11 the report's held joins: %u>%u %u points; %u joints "
          "read out", (unsigned)s.rim_join[0][0], (unsigned)s.rim_join[0][1], (unsigned)s.rim_join[0][2], (unsigned)s.njrep);
    line = said(mark, "skin model st11/leg.sa1mdl: stitch: 16 points met at 2 joins (8 exact, 0 by the game's own welds, 8 within 0.02), 8 points of 1 open edges "
                "held at 1 joins; open edges left near their joint: ", "; game welds: 0 joints (");
    jl = said(mark, "skin model st11/leg.sa1mdl: stitch joints: thigh to knee 55>54: met 8, held 0, left 0; knee to shin 54>51: met 0, held 8, left ", "; shoe to toe 52>53: met 8, held 0, left 0");
    CHECK(line != NULL && jl != NULL, "ST11 the load lines: %s / %s", line != NULL ? line : "(none)", jl != NULL ? jl : "(none)");
    mark = g_log_n;
    sk_stitch_say_pair_ex(g_ctx, "id:st11", &s, 0u, 16u, 8u, 0.25);
    sk_stitch_say_pair(g_ctx, "id:st11b", &s, SK_STITCH_F_NO_RIMS, 16u, 0.25);
    sk_stitch_say_frames_ex(g_ctx, "id:st11", 16u, "no push (the plant is smoothed per pair)");
    pl = said(mark, "skin id:st11: stitched this pair: 16 points at 2 joins (type 2), 8 rim points held, sealed in the buffer; the largest move 0.2500 units", NULL);
    CHECK(pl != NULL && said(mark, "skin id:st11b: stitched this pair: 16 points at 2 joins (type 2), 0 rim points held", NULL) != NULL &&
          said(mark, "skin id:st11: the 60 Hz frames between two pairs: 16 met points sealed; no push (the plant is smoothed per pair)", NULL) != NULL,
          "ST11 the wearer's lines: %s", pl != NULL ? pl : "(none)");
    hash_u32(s.dst_points * 31u + s.nrims);
    sk_stitch_free(g_ctx, &s);
    /* a table with two bad pairs: reversed (not an ancestor) and a node past the tree; each dropped with its line, the rest as before */
    for (i = 0; i < 3u; i++) {
        bad[i][0] = i == 0u ? 54u : (i == 1u ? 300u : 55u);
        bad[i][1] = i == 0u ? 55u : (i == 1u ? 1u : 54u);
    }
    t.in.joints = (const uint16_t(*)[2])bad;
    t.in.num_joints = 3u;
    mark = g_log_n;
    g_log_print = 0;
    sk_stitch_build(g_ctx, &t.in, &s);
    g_log_print = 1;
    CHECK(s.joints_dropped == 2u && s.joints_used == 1u && s.near_points == LK && s.nrims == 0u &&
              said(mark, "skin model st11/leg.sa1mdl: stitch: joint 54>55 dropped: node 54 does not hang above node 55 in the file's tree", NULL) != NULL &&
              said(mark, "skin model st11/leg.sa1mdl: stitch: joint 300>1 dropped: a node past the file's", NULL) != NULL,
          "ST11 a table with a reversed pair and one past the tree: %u dropped with their lines, %u kept (55>54: its near meets %u, the shin not held %u)",
          (unsigned)s.joints_dropped, (unsigned)s.joints_used, (unsigned)s.near_points, (unsigned)s.nrims);
    sk_stitch_free(g_ctx, &s);
    btx_free(&x);
    bt_free(&t);
#endif
}

/* ---- GW6: Sonic's own model, his own welds by index (FW0) ------------------------------------------------------------------------------------------ */
static int sonic_as_tree(btree *t, uint32_t *node_piece)
{
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    const sa1_object *o = &SA1_VEC(cs->objects, sa1_object)[cs->main_object];
    uint32_t n, i;
    bt_init(t);
    for (n = 0; n < 256u; n++) {
        node_piece[n] = 0xFFFFFFFFu;
    }
    for (n = 0; n < o->num_nodes && t->n < BT_MAX; n++) {
        const sa1_model *md;
        uint32_t k, s;
        if (o->nodes[n].model < 0 || (o->nodes[n].flags & SA1_EVAL_HIDE)) {
            continue;
        }
        md = &SA1_VEC(cs->models, sa1_model)[o->nodes[n].model];
        if (md->num_points == 0u || md->points == NULL) {
            continue;
        }
        k = bt_piece(t, n, g_rest[n]);
        node_piece[n] = k;
        t->pc[k].np = t->pc[k].cap = md->num_points;
        t->pc[k].pts = (uint8_t *)malloc(12u * (size_t)md->num_points);
        t->pc[k].nrm = (uint8_t *)malloc(12u * (size_t)md->num_points);
        for (i = 0; i < md->num_points; i++) {
            wf32(t->pc[k].pts + 12u * i, md->points[3u * i]);
            wf32(t->pc[k].pts + 12u * i + 4u, md->points[3u * i + 1u]);
            wf32(t->pc[k].pts + 12u * i + 8u, md->points[3u * i + 2u]);
            wf32(t->pc[k].nrm + 12u * i, md->normals != NULL ? md->normals[3u * i] : 0.0f);
            wf32(t->pc[k].nrm + 12u * i + 4u, md->normals != NULL ? md->normals[3u * i + 1u] : 1.0f);
            wf32(t->pc[k].nrm + 12u * i + 8u, md->normals != NULL ? md->normals[3u * i + 2u] : 0.0f);
        }
        for (s = 0; s < md->num_meshsets; s++) {
            const sa1_meshset *ms = &md->meshsets[s];
            for (i = 0; i < ms->num_tris; i++) {
                bt_tri(t, k, ms->corner_vtx[ms->tris[3u * i]], ms->corner_vtx[ms->tris[3u * i + 1u]], ms->corner_vtx[ms->tris[3u * i + 2u]]);
            }
        }
    }
    return t->n > 0u ? 0 : -1;
}

static void test_gw6(void)
{
#if ST_WIDE
    static const int32_t rows[5] = { 0, 11, 13, 23, 33 };
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    const sa1_object *o = &SA1_VEC(cs->objects, sa1_object)[cs->main_object];
    btree t;
    btx x;
    sk_stitch s, s0;
    uint32_t node_piece[256], ri, f, e, k, frames = 0, pairs = 0, expect_pts = 0, b0 = 0;
    double worst = 0.0;
    uint8_t *sp, *sn;
    float saved[16];
    printf("GW6 Sonic's own model as a tree (from the disc, in memory): his own weld list by index (FW0)\n");
    if (sonic_as_tree(&t, node_piece) != 0) {
        CHECK(0, "GW6 Sonic's model");
        return;
    }
    bt_finish(&t, "gw6/sonic.sa1mdl", 1);
    bt_widen(&t, &x, 1);
    for (e = 0; e < g_ngw; e++) {
        expect_pts += g_gw[e].num_pairs;
    }
    sk_stitch_build(g_ctx, &t.in, &s);
    CHECK(s.game_joints == g_ngw && s.game_entries == g_ngw && s.game_points >= expect_pts - 0u, "GW6 every one of the game's %u weld entries fits by index "
          "(%u applied), %u points by the game's own pairs (%u pairs listed), %u near, %u rims at %u joins; %u exact", (unsigned)g_ngw, (unsigned)s.game_joints,
          (unsigned)s.game_points, (unsigned)expect_pts, (unsigned)s.near_points, (unsigned)s.nrims, (unsigned)s.rim_joins, (unsigned)s.exact_points);
    sp = (uint8_t *)malloc(12u * (s.scratch_points + 8u));
    sn = (uint8_t *)malloc(12u * (s.scratch_points + 8u));
    for (ri = 0; ri < 5u; ri++) {
        for (f = 0; f < 8u; f++) {
            const sa1_action *a;
            const sa1_motion *mo;
            double D[BT_MAX][12];
            if ((uint32_t)rows[ri] >= cs->num_actions || cs->actions[rows[ri]].object != cs->main_object || cs->actions[rows[ri]].motion < 0) {
                continue;
            }
            a = &cs->actions[rows[ri]];
            mo = &SA1_VEC(cs->motions, sa1_motion)[a->motion];
            /* the game's welded pose (PL_JOIN_VERTEX applied by sa1_pose_evaluate, as plain Sonic is drawn) */
            if (sa1_pose_evaluate(g_ctx, cs, g_inst, cs->main_object, a->motion, (float)((double)mo->num_frames * (double)f / 8.0), SA1_POSE_MODEL_SPACE) != SA1_OK) {
                continue;
            }
            for (k = 0; k < t.n; k++) {
                uint32_t q;
                for (q = 0; q < 12u; q++) {
                    D[k][q] = (double)g_inst->node_mtx[12u * t.node[k] + q];
                }
            }
            frames++;
            for (e = 0; e < g_ngw; e++) {
                const sk_stitch_weld *w = &g_gw[e];
                uint32_t pd = node_piece[w->dst_node], i;
                if (pd == 0xFFFFFFFFu || !sk_stitch_piece(&s, &t.in, pd, (const double(*)[12])D, NULL, 0u, sp, sn, NULL)) {
                    continue;
                }
                for (i = 0; i < w->num_pairs; i++) {
                    uint32_t b = w->pairs[i][1];
                    const float *gw = g_inst->wpos + 3u * (o->nodes[w->dst_node].vbase + b);
                    const uint8_t *q = sp + 12u * b;
                    double l[3], p[3], d;
                    l[0] = sa1_rdf32(q);
                    l[1] = sa1_rdf32(q + 4);
                    l[2] = sa1_rdf32(q + 8);
                    p[0] = D[pd][0] * l[0] + D[pd][1] * l[1] + D[pd][2] * l[2] + D[pd][3];
                    p[1] = D[pd][4] * l[0] + D[pd][5] * l[1] + D[pd][6] * l[2] + D[pd][7];
                    p[2] = D[pd][8] * l[0] + D[pd][9] * l[1] + D[pd][10] * l[2] + D[pd][11];
                    d = sqrt((p[0] - gw[0]) * (p[0] - gw[0]) + (p[1] - gw[1]) * (p[1] - gw[1]) + (p[2] - gw[2]) * (p[2] - gw[2]));
                    worst = d > worst ? d : worst;
                    pairs++;
                }
            }
        }
    }
    /* the folds of the game's own welds on his own model (the reference for a file's joints the game welds: GW4 "as the game") */
    {
        gmem gm;
        uint32_t model[BT_MAX], mat_addr, j;
        st3_buf T, R;
        uint8_t *fp = (uint8_t *)malloc(12u * (s.scratch_points + 8u)), *fn = (uint8_t *)malloc(12u * (s.scratch_points + 8u));
        static foldsum fs[BT_MAX];
        memset(fs, 0, sizeof fs);
        memset(&T, 0, sizeof T);
        memset(&R, 0, sizeof R);
        bt_models(&t, &gm, model, &mat_addr);
        for (ri = 0; ri < 5u; ri++) {
            for (f = 0; f < 8u; f++) {
                double D[BT_MAX][12];
                if (!pose_at(&t, rows[ri], 0.0, D, NULL)) {
                    continue;
                }
                {
                    double nf = 0.0;
                    pose_at(&t, rows[ri], 0.0, D, &nf);
                    if (!pose_at(&t, rows[ri], nf * (double)f / 8.0, D, NULL)) {
                        continue;
                    }
                }
                if (emit_flags(&t, &gm, model, mat_addr, (const double(*)[12])D, &s, 0u, &T, fp, fn) != 0 ||
                    emit_flags(&t, &gm, model, mat_addr, (const double(*)[12])D, NULL, 0u, &R, fp, fn) != 0) {
                    continue;
                }
                for (k = 0; k < t.n; k++) {
                    folds_of(&t, &s, 0, k, &T, &R, &fs[k]);
                }
            }
        }
        printf("  info  GW6 the game's own welds on his own model: folds per welded joint (seam triangle-frames, %%):");
        for (j = 0; j < g_ngw; j++) {
            uint32_t pd = node_piece[g_gw[j].dst_node];
            if (pd != 0xFFFFFFFFu) {
                printf(" %u>%u %u %.2f", (unsigned)g_gw[j].src_node, (unsigned)g_gw[j].dst_node, (unsigned)fs[pd].tris, pct(&fs[pd]));
            }
        }
        printf("\n");
        sa1_meshbuf_free(g_ctx, &T.b);
        sa1_meshbuf_free(g_ctx, &R.b);
        free(gm.buf);
        free(fp);
        free(fn);
    }
    CHECK(frames >= 32u && pairs > 0u && worst <= 1e-4, "GW6 Sonic as a file, stitched (type 2): every one of the game's weld points where the game's own "
          "PL_JOIN_VERTEX puts it, within %.2g units (1e-4) over %u posed frames, %u points", worst, (unsigned)frames, (unsigned)pairs);
    /* an entry that does not fit is not applied: the first entry's first pair pulled 0.05 away from its own rest distance */
    sk_stitch_free(g_ctx, &s);
    if (g_ngw > 0u && g_gw[0].base_dist != NULL) {
        memcpy(saved, g_gwd[0], sizeof saved);
        g_gwd[0][0] = g_gwd[0][0] > 0.06f ? g_gwd[0][0] - 0.05f : 0.0f;
        if (g_gwd[0][0] == 0.0f) {
            g_gwd[0][0] = -1.0f;
        }
        sk_stitch_build(g_ctx, &t.in, &s0);
        b0 = s0.game_joints;
        memcpy(g_gwd[0], saved, sizeof saved);
        sk_stitch_free(g_ctx, &s0);
        CHECK(b0 == g_ngw - 1u, "GW6 an entry with one pair that does not fit (its base distance 0.05 less, or unknown): not applied (%u of %u)", (unsigned)b0,
              (unsigned)g_ngw);
    }
    free(sp);
    free(sn);
    btx_free(&x);
    bt_free(&t);
#endif
}

/* ---- the world's helpers (as tests/skin_test.c's: its flat floor, its tick, the event flags, the speed, its S-GOLD run) ------------------------- */
#define EVF 0x8C799920u             /* the event flags: 0x8D, 0x8E are the Light Speed Shoes and the Crystal Ring */
#define A_PLAYER_PWP 0x8C78C668u    /* playerpwp[8]; playerwk.spd.x at +0x38 */

static void add_tri(sa1_collision_tri **t, uint32_t *n, uint32_t *cap, const float a[3], const float c[3], const float d[3])
{
    sa1_collision_tri *q;
    if (*n == *cap) {
        *cap = *cap ? 2u * *cap : 1024u;
        *t = (sa1_collision_tri *)realloc(*t, (size_t)*cap * sizeof **t);
    }
    q = &(*t)[(*n)++];
    memset(q, 0, sizeof *q);
    memcpy(q->v[0], a, 12);
    memcpy(q->v[1], c, 12);
    memcpy(q->v[2], d, 12);
    q->surface = SA1_SURFACE_SOLID;
}

static int scene_flat(sa1_context *ctx)
{
    sa1_collision_tri *t = NULL;
    uint32_t n = 0, cap = 0;
    float x, y;
    sa1_status st;
    for (x = -65536.0f; x < 65535.0f; x += 2048.0f) {
        for (y = -65536.0f; y < 65535.0f; y += 2048.0f) {
            float p0[3] = { x, y, 0.0f }, p1[3] = { x + 2048.0f, y, 0.0f }, p2[3] = { x + 2048.0f, y + 2048.0f, 0.0f }, p3[3] = { x, y + 2048.0f, 0.0f };
            add_tri(&t, &n, &cap, p0, p1, p2);
            add_tri(&t, &n, &cap, p0, p2, p3);
        }
    }
    st = sa1_collision_set_static(ctx, t, n);
    free(t);
    return SA1_FAILED(st) ? -1 : 0;
}

static sa1_status tick(sa1_character_id id, float sx, float sy, uint32_t buttons)
{
    sa1_input in;
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.stick_x = sx;
    in.stick_y = sy;
    in.buttons = buttons;
    return sa1_character_tick(g_ctx, id, &in, 1.0f / 30.0f, NULL, NULL);
}

static void state_of(sa1_character_id id, sa1_state_ex *x)
{
    memset(x, 0, sizeof *x);
    x->struct_size = sizeof *x;
    sa1_character_state_ex(g_ctx, id, x);
}

static void flags_on(sa1_character_id id, const uint32_t *fl, int n)
{
    struct sa1g_world *w = sa1_character_world(g_ctx, id);
    int k;
    for (k = 0; k < n; k++) {
        uint32_t a = EVF + fl[k], word = a & ~3u, v = 0, sh = 8u * (a & 3u);
        sa1g_world_rd32(w, word, &v);
        v = (v & ~(0xFFu << sh)) | (1u << sh);
        sa1g_world_wr32(w, word, v);
    }
}

static void set_speed(sa1_character_id id, float v)
{
    struct sa1g_world *w = sa1_character_world(g_ctx, id);
    uint32_t p = 0, u;
    if (w == NULL) {
        return;
    }
    sa1g_world_rd32(w, A_PLAYER_PWP, &p);
    if (p == 0u || ((p >> 24) & 31u) != SA1G_SEG_ARENA) {
        return;
    }
    memcpy(&u, &v, 4);
    sa1g_world_wr32(w, p + 0x38u, u);
}

static uint32_t hash_bytes(uint32_t h, const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    size_t i;
    for (i = 0; i < n; i++) {
        h = (h ^ b[i]) * 16777619u;
    }
    return h;
}

/* ---- ST5: never the others ---------------------------------------------------------------------------------------------------------------------
 * Metal Sonic's, Mecha Sonic's and plain Sonic's draws through tests/skin_test.c's S-GOLD run (every byte of sa1_render at alpha 0 and 0.5 after each
 * of 600 pairs: the shoes and the ring shown, a spin dash into the Light Speed charge, a run to a sprint, two jumps, a hit, hidden pairs), once with
 * the render option as a create leaves it and once with SA1_SKIN_ANIM_NO_STITCH and SA1_SKIN_ANIM_STITCH_HALF added (a disc skin ignores both):
 * each equal to S-GOLD's value, recorded by lane r1b-lib on a scratch copy of 1.0.0-beta1a's released libsa1 (skin_test.c SG_*); and Character
 * Select's slot 0 with each of them. */
static const uint16_t k_keep[9] = { 76, 77, 97, 98, 99, 100, 101, 102, 103 };
static const sa1_skin_part k_parts[25] = {
    {1, 10, -1, -1}, {12, 22, -1, -1}, {12, 22, -1, -1},
    {25, 34, -1, -1}, {25, 34, 5, 27}, {27, 29, 6, 30}, {30, 30, -1, -1}, {30, 30, -1, -1}, {30, 30, -1, -1},
    {36, 45, -1, -1}, {36, 45, 11, 38}, {38, 40, 12, 41}, {41, 41, -1, -1}, {41, 41, -1, -1}, {41, 41, -1, -1},
    {47, 55, 16, 49}, {49, 51, 18, 52}, {49, 51, -1, -1}, {52, 52, -1, -1}, {52, 52, -1, -1},
    {57, 65, 21, 59}, {59, 61, 23, 62}, {59, 61, -1, -1}, {62, 62, -1, -1}, {62, 62, -1, -1},
};
static const uint16_t k_anim[4][2] = { {10, 132}, {11, 133}, {12, 134}, {13, 134} };
static const uint16_t k_walk[1][2] = { {9, 131} };
static const uint16_t k_fast[1][2] = { {9, 132} };
static const uint16_t k_mkeep[22] = { 7, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96 };
static const sa1_skin_part k_mparts[20] = {
    {1, 10, -1, -1}, {12, 22, -1, -1}, {12, 22, -1, -1}, {1, 10, -1, -1},
    {47, 55, 5, 49}, {49, 51, 6, 52}, {52, 52, -1, -1}, {52, 52, -1, -1}, {52, 52, -1, -1},
    {25, 34, 10, 27}, {27, 29, 11, 30}, {30, 30, -1, -1},
    {57, 65, 13, 59}, {59, 61, 14, 62}, {62, 62, -1, -1}, {62, 62, -1, -1}, {62, 62, -1, -1},
    {36, 45, 18, 38}, {38, 40, 19, 41}, {41, 41, -1, -1},
};
static const uint16_t k_mjog[2][2] = { {12, 11}, {13, 11} };
static sa1_skin_desc g_metal, g_mecha;

static void skins_init(void)
{
    memset(&g_metal, 0, sizeof g_metal);
    g_metal.struct_size = sizeof g_metal;
    g_metal.model_file = "ADV02.PRS";
    g_metal.model_sha1 = "ab5f600e707681f538794520c296c4fefe84659c";
    g_metal.model_load = 0x0C900000u;
    g_metal.model_first = 0x0CA8B9CCu;
    g_metal.model_end = 0x0CA92EB8u;
    g_metal.model_root = 0x0CA92E84u;
    g_metal.tex_file = "ADV_MR03.PRS";
    g_metal.tex_sha1 = "cca1620491391e3d6e44d83be478d0687d5fa14f";
    g_metal.tex_keep = k_keep;
    g_metal.num_tex_keep = 9;
    g_metal.scale = 0.70f;
    g_metal.lift = 1.0f;
    g_metal.turn = SA1_SKIN_TURN_MINUS_Z;
    g_metal.ball_texture = 101;
    g_metal.parts = k_parts;
    g_metal.num_parts = 25;
    g_metal.anim = k_anim;
    g_metal.num_anim = 4;
    g_metal.anim_walk = k_walk;
    g_metal.num_anim_walk = 1;
    g_metal.anim_fast = k_fast;
    g_metal.num_anim_fast = 1;
    g_metal.fast_on = 0.25f;
    g_metal.fast_off = 0.215f;
    g_metal.glow_rgb[0] = 0.55f;
    g_metal.glow_rgb[1] = 0.10f;
    g_metal.glow_rgb[2] = 1.00f;
    g_metal.glow_inflate = 0.30f;
    g_metal.id = "metalsonic";
    g_metal.base_kind = SA1_CHAR_SONIC;
    g_metal.trail_rgb[0] = 0.55f;
    g_metal.trail_rgb[1] = 0.10f;
    g_metal.trail_rgb[2] = 1.00f;
    g_mecha = g_metal;
    g_mecha.anim = k_mjog;
    g_mecha.num_anim = 2;
    g_mecha.anim_walk = NULL;
    g_mecha.num_anim_walk = 0;
    g_mecha.anim_fast = NULL;
    g_mecha.num_anim_fast = 0;
    g_mecha.fast_on = 0.0f;
    g_mecha.fast_off = 0.0f;
    g_mecha.model_first = 0x0CA824C0u;
    g_mecha.model_end = 0x0CA88AF8u;
    g_mecha.model_root = 0x0CA88AC4u;
    g_mecha.tex_keep = k_mkeep;
    g_mecha.num_tex_keep = 22;
    g_mecha.scale = 0.52f;
    g_mecha.lift = 0.0f;
    g_mecha.ball_texture = 86;
    g_mecha.parts = k_mparts;
    g_mecha.num_parts = 20;
    g_mecha.glow_rgb[0] = 1.00f;
    g_mecha.glow_rgb[1] = 0.45f;
    g_mecha.glow_rgb[2] = 0.05f;
    g_mecha.glow_inflate = 0.35f;
    g_mecha.id = "mechasonic";
    g_mecha.trail_rgb[0] = 1.00f;
    g_mecha.trail_rgb[1] = 0.45f;
    g_mecha.trail_rgb[2] = 0.05f;
}

#ifndef SA1_SKIN_ANIM_NO_STITCH
#define SA1_SKIN_ANIM_NO_STITCH 64u         /* gsa1_100_skins.md 3.3's table (libsa1.h has it from r1b-lib-header.done) */
#define SA1_SKIN_ANIM_STITCH_HALF 128u
#endif

/* the values of 1.0.0-beta1a's released libsa1 (tests/skin_test.c's SG_*, MEASURED by r1b-lib 2026-11-09, x86-windows = x86_64-windows) */
#define SG_METAL      0x9C8D493Fu
#define SG_MECHA      0xE275D055u
#define SG_SONIC      0x9CB12CD3u
#define SG_SEL_METAL  0x4F6C33CBu
#define SG_SEL_MECHA  0x2FF02D18u
#define SG_SEL_SONIC  0x4CE384AEu

static uint32_t sg_u32(uint32_t h, uint32_t v)
{
    return hash_bytes(h, &v, 4);
}

static uint32_t sg_render(uint32_t h, const sa1_render *r)
{
    uint32_t i;
    if (r == NULL) {
        return sg_u32(h, 0xA5A5A5A5u);
    }
    h = sg_u32(h, r->num_triangles);
    h = sg_u32(h, r->interpolated);
    h = hash_bytes(h, r->position, sizeof r->position);
    h = hash_bytes(h, &r->yaw, sizeof r->yaw);
    h = sg_u32(h, r->flags);
    if (r->num_triangles) {
        if (r->positions) {
            h = hash_bytes(h, r->positions, 36u * r->num_triangles);
        }
        if (r->normals) {
            h = hash_bytes(h, r->normals, 36u * r->num_triangles);
        }
        if (r->uvs) {
            h = hash_bytes(h, r->uvs, 24u * r->num_triangles);
        }
        if (r->colors) {
            h = hash_bytes(h, r->colors, 12u * r->num_triangles);
        }
    }
    h = sg_u32(h, r->num_draws);
    for (i = 0; i < r->num_draws && r->draws != NULL; i++) {
        const sa1_draw *d = &r->draws[i];
        h = sg_u32(h, d->prim);
        h = sg_u32(h, d->first);
        h = sg_u32(h, d->count);
        h = sg_u32(h, (uint32_t)d->archive);
        h = sg_u32(h, (uint32_t)d->texture);
        h = sg_u32(h, d->material);
        h = sg_u32(h, d->flags);
        h = sg_u32(h, (uint32_t)d->blend_src | ((uint32_t)d->blend_dst << 8) | ((uint32_t)d->source << 16));
        h = sg_u32(h, d->order);
        h = hash_bytes(h, d->diffuse, 4);
    }
    h = sg_u32(h, r->num_sprites);
    if (r->num_sprites && r->sprites) {
        h = hash_bytes(h, r->sprites, sizeof r->sprites[0] * r->num_sprites);
    }
    h = sg_u32(h, r->num_line_vertices);
    if (r->num_line_vertices && r->line_vertices) {
        h = hash_bytes(h, r->line_vertices, sizeof r->line_vertices[0] * r->num_line_vertices);
    }
    return h;
}

/* skin_test.c's sg_run, with the render option set to `anim` right after the create when anim is not 0 */
static int sg_run(const sa1_skin_desc *skin, uint32_t anim, uint32_t *h_out, int32_t *opt_status)
{
    static const uint32_t fl[2] = { 0x8Du, 0x8Eu };
    static const uint32_t screen[] = { 0x8C88F5E4u, 0x8C88F5E8u, 0x8C88F5ECu, 0x8C88F600u, 0x8C88F604u, 0x8C88F608u, 0x8C88F60Cu, 0x8C88F618u, 0x8C88F61Cu };
    sa1_character_desc d;
    sa1_character_id id = 0;
    int p, sub;
    uint32_t k, h = 2166136261u;
    memset(&d, 0, sizeof d);
    d.struct_size = sizeof d;
    d.kind = SA1_CHAR_SONIC;
    d.flags = SA1_CREATE_WORLD | (skin != NULL ? SA1_CREATE_SKIN : 0u);
    d.position[2] = 40.0f;
    d.skin = skin;
    if (sa1_character_create_ex(g_ctx, &d, &id) != SA1_OK || id == 0) {
        printf("  ST5 create: %s\n", sa1_last_error(g_ctx));
        return -1;
    }
    *opt_status = 0;
    if (anim != 0u) {
        *opt_status = (int32_t)sa1_character_set_option(g_ctx, id, SA1_COPT_SKIN_ANIM, (int32_t)anim);
    }
    flags_on(id, fl, 2);
    sa1_character_add_rings(g_ctx, id, 20);
    for (p = 0; p < 600; p++) {
        uint32_t b = 0u;
        float sy = 0.0f;
        if (p >= 30 && p < 170) {
            b |= SA1_BUTTON_ACTION;
        }
        if (p >= 200 && p < 450) {
            sy = p < 320 ? (float)(p - 200) / 120.0f : 1.0f;
        }
        if (p >= 260 && p < 330) {
            set_speed(id, 5.6f);
        }
        if ((p >= 455 && p < 463) || (p >= 505 && p < 513)) {
            b |= SA1_BUTTON_JUMP;
        }
        if (p == 470) {
            sa1_damage dm;
            memset(&dm, 0, sizeof dm);
            dm.struct_size = sizeof dm;
            sa1_character_damage(g_ctx, id, &dm);
        }
        if (p == 560) {
            for (k = 0; k < sizeof screen / sizeof screen[0]; k++) {
                sa1g_world_wr32(sa1_character_world(g_ctx, id), screen[k], 0u);
            }
        }
        tick(id, 0.0f, sy, b);
        for (sub = 0; sub < 2; sub++) {
            const sa1_render *r = NULL;
            sa1_character_render(g_ctx, id, sub ? 0.5f : 0.0f, &r);
            h = sg_render(h, r);
        }
    }
    sa1_character_destroy(g_ctx, id);
    *h_out = h;
    return 0;
}

static int sg_select(const sa1_skin_desc *skin, uint32_t *h_out)
{
    sa1_frontend_desc d;
    sa1_frontend *fe = NULL;
    int f;
    uint32_t h = 2166136261u;
    memset(&d, 0, sizeof d);
    d.struct_size = sizeof d;
    d.language = 1;
    d.slot = 0;
    d.open_slots = ~0u;
    if (SA1_FAILED(sa1_frontend_open(g_ctx, &d, &fe))) {
        return -1;
    }
    for (f = 0; f < 420; f++) {
        sa1_frontend_input in;
        uint32_t n = 0;
        const sa1_render *r = NULL;
        int32_t kind = -1;
        sa1_event ev[64];
        memset(&in, 0, sizeof in);
        in.struct_size = sizeof in;
        if (f == 10 && skin != NULL) {
            sa1_frontend_set_skin(fe, skin);
        }
        if (f == 300) {
            in.buttons = SA1_FRONTEND_B_A;
        }
        sa1_frontend_tick(fe, 1.0f / 60.0f, &in, &n);
        do {
            n = 0;
            sa1_frontend_poll(fe, ev, 64, &n);
        } while (n == 64);
        if (sa1_frontend_render(fe, &r, &kind) == SA1_OK && r != NULL) {
            h = sg_render(h, r);
        }
    }
    sa1_frontend_close(fe);
    *h_out = h;
    return 0;
}

static void test_st5(void)
{
    const uint32_t base = SA1_SKIN_ANIM_FLY | SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_TRAIL,
                   bits = SA1_SKIN_ANIM_NO_STITCH | SA1_SKIN_ANIM_STITCH_HALF | (ST_WIDE ? SA1_SKIN_ANIM_NO_RIMS : 0u);
    uint32_t m0 = 0, m1 = 0, c0 = 0, c1 = 0, s0 = 0, s1 = 0, hm = 0, hc = 0, hs = 0;
    int32_t om = 0, oc = 0, os = 0, x = 0;
    printf("ST5 never the others: the stitch's bits (NO_STITCH, STITCH_HALF, NO_RIMS) never change Metal's, Mecha's or plain Sonic's draws: Metal and Sonic "
           "against S-GOLD, Mecha's bits clear against set (his own pin moves with 1.0.0-beta1b2's smooth plant, jit-plant's S-GOLD)\n");
    skins_init();
    if (sg_run(&g_metal, 0u, &m0, &x) || sg_run(&g_mecha, 0u, &c0, &x) || sg_run(NULL, 0u, &s0, &x) || sg_run(&g_metal, base | bits, &m1, &om) ||
        sg_run(&g_mecha, base | bits, &c1, &oc) || sg_run(NULL, base | bits, &s1, &os) || sg_select(&g_metal, &hm) || sg_select(&g_mecha, &hc) ||
        sg_select(NULL, &hs)) {
        CHECK(0, "ST5 the runs");
        return;
    }
    printf("DETERMINISM st5 %08X %08X %08X %08X %08X %08X %08X %08X %08X\n", (unsigned)m0, (unsigned)c0, (unsigned)s0, (unsigned)m1, (unsigned)c1, (unsigned)s1,
           (unsigned)hm, (unsigned)hc, (unsigned)hs);
    CHECK(om == SA1_OK && oc == SA1_OK && os != SA1_OK, "ST5 the option with both bits taken by Metal (%d) and Mecha (%d); plain Sonic has no skin to take it (%d)",
          (int)om, (int)oc, (int)os);
    CHECK(m0 == SG_METAL && s0 == SG_SONIC, "ST5 the bits clear: Metal %08X, plain Sonic %08X (S-GOLD %08X, %08X); Mecha %08X (beta 1b's %08X: his smooth plant)",
          (unsigned)m0, (unsigned)s0, (unsigned)SG_METAL, (unsigned)SG_SONIC, (unsigned)c0, (unsigned)SG_MECHA);
    CHECK(m1 == SG_METAL && s1 == SG_SONIC && c1 == c0, "ST5 the stitch's bits set: Metal %08X, plain Sonic %08X (S-GOLD), Mecha %08X (= his bits clear %08X)",
          (unsigned)m1, (unsigned)s1, (unsigned)c1, (unsigned)c0);
    CHECK(hm == SG_SEL_METAL && hs == SG_SEL_SONIC, "ST5 Character Select's slot 0: Metal %08X, Sonic %08X (S-GOLD %08X, %08X); Mecha %08X (beta 1b's %08X)",
          (unsigned)hm, (unsigned)hs, (unsigned)SG_SEL_METAL, (unsigned)SG_SEL_SONIC, (unsigned)hc, (unsigned)SG_SEL_MECHA);
}
/* ---- ST4 (the world at 60 Hz) is below main's helpers: tests/skinstitch_world.inc, written after r1b-lib-base.done ---------------------------- */
#if defined(ST_WORLD)
#include "skinstitch_world.inc"
#else
static void test_st4(void)
{
    printf("ST4 PENDING: built without tests/skinstitch_world.inc (the file skin's world path, after r1b-lib-base.done)\n");
}
static void test_st1_file(void)
{
    printf("ST1 through the file PENDING: built without tests/skinstitch_world.inc\n");
}
static void test_st4_ec(void)
{
}
#endif

int main(int argc, char **argv)
{
    sa1_host h;
    sa1_load_options lo;
    sa1_coords co;
    const char *gdi = NULL;
    int world = 1, i;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--no-world") == 0) {
            world = 0;
        } else {
            gdi = argv[i];
        }
    }
    if (gdi == NULL || !*gdi) {
        gdi = getenv("SA1_TEST_GDI");
    }
    if (gdi == NULL || !*gdi) {
        printf("usage: skinstitch_test [--no-world] GDI\n");
        return 2;
    }
    sa1_host_defaults(&h);
    h.log = log_cb;
    h.log_level = SA1_LOG_INFO;
    h.alloc = t_alloc;
    h.free = t_free;
    if (sa1_init(&h, &g_ctx) != SA1_OK) {
        return 1;
    }
    memset(&co, 0, sizeof co);
    co.struct_size = sizeof co;
    sa1_coords_preset(SA1_COORDS_PRESET_SOURCE, &co);
    sa1_set_coords(g_ctx, &co);
    memset(&lo, 0, sizeof lo);
    lo.struct_size = sizeof lo;
    lo.characters = (1u << SA1_CHAR_SONIC) | (1u << SA1_CHAR_TAILS) | (1u << SA1_CHAR_KNUCKLES) | (1u << SA1_CHAR_AMY) | (1u << SA1_CHAR_BIG) | (1u << SA1_CHAR_GAMMA);
    lo.flags = SA1_LOAD_DEFAULT | SA1_LOAD_SUPER_FORMS;
    if (SA1_FAILED(sa1_load_disc(g_ctx, gdi, &lo))) {
        printf("load: %s\n", sa1_last_error(g_ctx));
        return 1;
    }
    printf("skinstitch_test: libsa1 %s, %d-bit\n", sa1_version_string(), (int)(sizeof(void *) * 8));
    if (sonic_tree() != 0) {
        printf("Sonic's body tree could not be read\n");
        return 1;
    }
    game_welds();
    test_st1();
    test_st2();
    test_st3();
    test_st6();
    test_st7();
    test_st8();
    test_st8_blend();
    test_st8_frames();
    test_st12();
    test_st9();
    test_st10();
    test_st11();
    test_gw6();
    if (world) {
        if (scene_flat(g_ctx) != 0) {
            printf("the flat floor could not be set\n");
            return 1;
        }
        test_st4();             /* the flat floor, the glow shells, ST5's file row (Character Select) */
        test_st1_file();
        test_st5();             /* S-GOLD's runs, on the flat floor they were recorded on */
        test_st4_ec();          /* last: the context's collision becomes Emerald Coast act 1's */
    }
    printf("DETERMINISM skinstitch %08X\n", (unsigned)g_hash);
    printf("\nskinstitch_test: %d checks, %d failed\n", g_ok + g_fail, g_fail);
    sa1_instance_free(g_ctx, g_inst);
    free(g_inst);
    sa1_shutdown(g_ctx);
    return g_fail ? 1 : 0;
}
