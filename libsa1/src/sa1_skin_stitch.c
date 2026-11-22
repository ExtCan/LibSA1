/*
 * sa1_skin_stitch.c - the stitch of a file skin (HOST DEVIATION D13, round 1.0.0-beta1b, the owner's answer 32 "Other way"; sadc
 * docs/research/gsa1_100_skins.md 3.14, build/research/plan100s2/stitch/section.md 4; widened in 1.0.0-beta1b2 by lane jit-weld: sadc
 * docs/research/gsa1_100_jitter.md 4.5-4.8 with its Review, the owner's answers 44-48; the contract is sa1_skin_stitch.h).
 *
 * The game welds Sonic's legs each frame (PJoinVertexes, sadc src/1st_read/code_8C07A55C.c: type 2 at 174-186 puts the destination's welded points on
 * the source's, carried through the inverse of the destination node's matrix times the source's, the normals too; type 1 at 151-173 puts both on their
 * average, the normals on their normalised sum). A model file has no weld list of its own, so the met points are found by measure (the header), and at
 * the joints the game itself welds (its own weld list, read from the disc by sa1_skin_file.c) by the game's own pairs where they fit (FW0), by near
 * meets (FW1) and by held rims (FW2). The exact rule's tolerance, tree guard and group bound are the measured ones of
 * build/research/plan100s2/stitch/section.md 3.2; the widened rules' numbers are build/research/jitfix/jit-weld/NOTES.md's.
 * No game logic is run or copied here: only the arithmetic of the two weld types and of a rim held to its joint's other piece, on the host's own copy of a
 * piece, in the render step.
 *
 * Every search sorts its points by their cell (bottom-up merge sorts: O(n log n) whatever a file holds) and finds each of the 27 cells around a point by
 * binary search, so no hash table exists that crafted points could flood (Review 2 RS2.5's lesson); a cell's walk is capped. Deterministic: integer
 * cells, doubles, ties by index, no rand(), no state outside the call.
 */
#include "sa1_skin_stitch.h"

#include <float.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* ---- beta 1b's exact rule (unchanged) ---- */
#define SK_STITCH_TOL          1e-4        /* met: within this at rest (stitch 3.2: 190 x the farthest real pair, 34 x under the closest accident) */
#define SK_STITCH_CELL          2e-4        /* the search's cells: 2 x TOL, so a point within TOL is in one of the 27 around */
#define SK_STITCH_EDGES         4           /* the two pieces' nodes at most this many tree edges apart (real joins 1 or 3, cross-leg accidents 10) */
#define SK_STITCH_WALK          16u         /* points looked at in one cell (stitch 3.9: the hostile shapes' times) */
#define SK_STITCH_GROUP         8u          /* a group of more points is left alone (every real group: 2) */
#define SK_STITCH_MAX           4096u       /* points that take another's place, a tree (stitch section 4.1 step 5) */
#define SK_STITCH_FAR           1e6         /* a rest coordinate beyond this never meets (and keeps the cells far inside int64) */
#define SK_STITCH_NODES         256u        /* the parser's ceilings (gsa1_100_skins.md 3.2) */
#define SK_STITCH_PARTS         256u
#define SK_STITCH_PART_POINTS   65535u
/* [RS2.7] a tree a file skin draws holds at most SA1_SKIN_DRAWN_POINTS_MAX points (32,768; sa1_skin_file.c refuses a larger one before it is stitched) */
#if defined(SA1_SKIN_DRAWN_POINTS_MAX)
#define SK_STITCH_POINTS        SA1_SKIN_DRAWN_POINTS_MAX
#else
#define SK_STITCH_POINTS        32768u
#endif
#define SK_STITCH_MARGIN        0.05        /* the nearest pieces that do not meet are reported within this */
#define SK_STITCH_DET_MIN       1e-12       /* a draw matrix with a smaller determinant is not inverted: its piece is not stitched that pair */
#define SK_NONE                 0xFFFFFFFFu
/* ---- 1.0.0-beta1b2 (jit-weld): at the joints the game welds (NOTES.md has the measures behind each number) ---- */
#ifndef SK_STITCH_NEAR
#define SK_STITCH_NEAR          0.02        /* FW1: an open-edge point and its mutual nearest of the joint's other piece within this at rest meet
                                               (tuned in [0.005, 0.02] on the owner's folders: NOTES.md) */
#endif
#ifndef SK_STITCH_RIM
#define SK_STITCH_RIM           0.30        /* FW2: a loop's point within this of the other side at rest counts for the loop share */
#endif
#ifndef SK_STITCH_LOOP
#define SK_STITCH_LOOP          0.75        /* FW2: the share of a loop's points that must be within SK_STITCH_RIM for it to be held */
#endif
#ifndef SK_STITCH_RIM_PULL
#define SK_STITCH_RIM_PULL      2.5         /* FW2: a rim point is held the whole way while its held place is within this of its own (Review HIGH 3;
                                               the folders' largest pull at a pair 0.47; a frame between two pairs of a pose jump tears the two pieces
                                               further apart: ST8's quarter cycle eases at 1.0 (RIM 0.16), never at 2.5) */
#endif
#ifndef SK_STITCH_RIM_FADE
#define SK_STITCH_RIM_FADE      2.0         /* ... then a smoothstep down to nothing at PULL + FADE (4.5): blended, never switched */
#endif
#ifndef SK_STITCH_GAME_TOL
#define SK_STITCH_GAME_TOL      0.01        /* FW0: a weld pair fits when its rest distance is within the base model's own + this (Review MEDIUM 5) */
#endif
#define SK_STITCH_RIM_MAX       8192u       /* rim points a tree */
#ifndef SK_STITCH_RIM_WALK
#define SK_STITCH_RIM_WALK      32u         /* points looked at in one cell of the near, rim and margin searches */
#endif
#define SK_STITCH_JOINTS        64u         /* joint pairs read from the table */
#define SK_STITCH_TRIS          262144u     /* triangles a tree (the parser's SA1M_MAX_DRAW_TRIS) */
#define SK_STITCH_HOW_EXACT     1u
#define SK_STITCH_HOW_GAME      2u
#define SK_STITCH_HOW_NEAR      3u

typedef struct sk_pt {
    double w[3];            /* at rest, model space */
    int64_t c[3];           /* its cell */
    uint32_t piece, point;
} sk_pt;

/* the joints' words, by Sonic's node numbers (the disc's weld list names the pairs; these are only the line's words) */
static const struct {
    uint16_t s, d;
    const char *word;
} k_joint_word[] = {
    { 34, 33, "elbow" }, { 45, 44, "elbow" }, { 33, 29, "wrist" }, { 44, 40, "wrist" }, { 55, 54, "thigh to knee" }, { 65, 64, "thigh to knee" },
    { 54, 51, "knee to shin" }, { 64, 61, "knee to shin" }, { 52, 53, "shoe to toe" }, { 62, 63, "shoe to toe" }, { 41, 43, "hand to finger" },
    { 30, 32, "hand to finger" },
};

/* ---- small helpers ---------------------------------------------------------------------------------------------------------------------------------- */
static void s_name(char out[104], const char *name)
{
    size_t n = 0, i, o = 0, from = 0;
    if (name == NULL) {
        out[0] = '?';
        out[1] = '\0';
        return;
    }
    while (n < 1024u && name[n] != '\0') {
        n++;
    }
    if (n > 96u) {
        memcpy(out, "...", 3);
        o = 3;
        from = n - 96u;
    }
    for (i = from; i < n; i++) {
        unsigned char ch = (unsigned char)name[i];
        out[o++] = (ch >= 0x20u && ch < 0x7Fu) ? (char)ch : '?';
    }
    out[o] = '\0';
}

static const char *s_joint_word(uint32_t s, uint32_t d)
{
    size_t i;
    for (i = 0; i < sizeof k_joint_word / sizeof k_joint_word[0]; i++) {
        if (k_joint_word[i].s == s && k_joint_word[i].d == d) {
            return k_joint_word[i].word;
        }
    }
    return "joint";
}

static void s_wf32(uint8_t *p, float f)
{
    uint32_t u;
    memcpy(&u, &f, sizeof u);
    p[0] = (uint8_t)u;
    p[1] = (uint8_t)(u >> 8);
    p[2] = (uint8_t)(u >> 16);
    p[3] = (uint8_t)(u >> 24);
}

static void s_point(const double m[12], double x, double y, double z, double o[3])
{
    o[0] = m[0] * x + m[1] * y + m[2] * z + m[3];
    o[1] = m[4] * x + m[5] * y + m[6] * z + m[7];
    o[2] = m[8] * x + m[9] * y + m[10] * z + m[11];
}

static void s_dir(const double m[12], double x, double y, double z, double o[3])
{
    o[0] = m[0] * x + m[1] * y + m[2] * z;
    o[1] = m[4] * x + m[5] * y + m[6] * z;
    o[2] = m[8] * x + m[9] * y + m[10] * z;
}

static int s_finite12(const double m[12])
{
    int k;
    for (k = 0; k < 12; k++) {
        if (!isfinite(m[k])) {
            return 0;
        }
    }
    return 1;
}

/* the inverse of m's 3x3 (row-major); 0 when it cannot be inverted */
static int s_inv3(const double m[12], double o[9])
{
    double a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], k = m[10], det;
    if (!s_finite12(m)) {
        return 0;
    }
    det = a * (e * k - f * h) - b * (d * k - f * g) + c * (d * h - e * g);
    if (!(fabs(det) >= SK_STITCH_DET_MIN) || !isfinite(det)) {
        return 0;
    }
    o[0] = (e * k - f * h) / det; o[1] = (c * h - b * k) / det; o[2] = (b * f - c * e) / det;
    o[3] = (f * g - d * k) / det; o[4] = (a * k - c * g) / det; o[5] = (c * d - a * f) / det;
    o[6] = (d * h - e * g) / det; o[7] = (b * g - a * h) / det; o[8] = (a * e - b * d) / det;
    return 1;
}

/* o = inv(a) * b for 3x4 affine matrices; 0 when a cannot be inverted */
static int s_inv_mul(const double a[12], const double b[12], double o[12])
{
    double inv[9], t[3];
    int r, c;
    if (!s_inv3(a, inv) || !s_finite12(b)) {
        return 0;
    }
    for (r = 0; r < 3; r++) {
        t[r] = -(inv[3 * r] * a[3] + inv[3 * r + 1] * a[7] + inv[3 * r + 2] * a[11]);
    }
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) {
            o[4 * r + c] = inv[3 * r] * b[c] + inv[3 * r + 1] * b[4 + c] + inv[3 * r + 2] * b[8 + c];
        }
        o[4 * r + 3] = inv[3 * r] * b[3] + inv[3 * r + 1] * b[7] + inv[3 * r + 2] * b[11] + t[r];
    }
    return s_finite12(o);
}

static double s_dist(const double a[3], const double b[3])
{
    double x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return sqrt(x * x + y * y + z * z);
}

/* the merge sorts: bottom-up, O(n log n) whatever a file holds, a total order (ties by index); tmp holds n more */
#define SK_CELL_LESS(p, a, b) ((p)[a].c[0] != (p)[b].c[0] ? (p)[a].c[0] < (p)[b].c[0] : \
                               (p)[a].c[1] != (p)[b].c[1] ? (p)[a].c[1] < (p)[b].c[1] : \
                               (p)[a].c[2] != (p)[b].c[2] ? (p)[a].c[2] < (p)[b].c[2] : (a) < (b))
#define SK_MERGE_SORT(NAME, LESS)                                                                                              \
    static void NAME(const sk_pt *p, uint32_t *idx, uint32_t *tmp, uint32_t n)                                                  \
    {                                                                                                                          \
        uint32_t width, i, *a = idx, *b = tmp, *t;                                                                             \
        for (width = 1u; width < n; width *= 2u) {                                                                             \
            for (i = 0; i < n; i += 2u * width) {                                                                              \
                uint32_t mid = (n - i > width) ? i + width : n, hi = (n - i > 2u * width) ? i + 2u * width : n, x = i, y = mid, o = i; \
                while (x < mid && y < hi) {                                                                                    \
                    b[o++] = LESS(p, a[y], a[x]) ? a[y++] : a[x++];                                                            \
                }                                                                                                              \
                while (x < mid) {                                                                                              \
                    b[o++] = a[x++];                                                                                           \
                }                                                                                                              \
                while (y < hi) {                                                                                               \
                    b[o++] = a[y++];                                                                                           \
                }                                                                                                              \
            }                                                                                                                  \
            t = a;                                                                                                             \
            a = b;                                                                                                             \
            b = t;                                                                                                             \
        }                                                                                                                      \
        if (a != idx) {                                                                                                        \
            memcpy(idx, a, (size_t)n * sizeof *idx);                                                                           \
        }                                                                                                                      \
    }
SK_MERGE_SORT(s_sort_cells, SK_CELL_LESS)

/* the same for plain values */
static void s_sort_u32(uint32_t *v, uint32_t *tmp, uint32_t n)
{
    uint32_t width, i, *a = v, *b = tmp, *t;
    for (width = 1u; width < n; width *= 2u) {
        for (i = 0; i < n; i += 2u * width) {
            uint32_t mid = (n - i > width) ? i + width : n, hi = (n - i > 2u * width) ? i + 2u * width : n, x = i, y = mid, o = i;
            while (x < mid && y < hi) {
                b[o++] = (a[y] < a[x]) ? a[y++] : a[x++];
            }
            while (x < mid) {
                b[o++] = a[x++];
            }
            while (y < hi) {
                b[o++] = a[y++];
            }
        }
        t = a;
        a = b;
        b = t;
    }
    if (a != v) {
        memcpy(v, a, (size_t)n * sizeof *v);
    }
}

/* a piece's points as records of their 12 stored bytes (three words) and index, sorted by the words, then the index: equal bytes come together, lowest
   index first (fix-weld, GW5: contiguous records instead of indices compared through memcmp; any total order of the bytes gives the same classes) */
typedef struct sk_bk {
    uint32_t k[3], i;
} sk_bk;

static int s_bk_less(const sk_bk *a, const sk_bk *b)
{
    if (a->k[0] != b->k[0]) {
        return a->k[0] < b->k[0];
    }
    if (a->k[1] != b->k[1]) {
        return a->k[1] < b->k[1];
    }
    if (a->k[2] != b->k[2]) {
        return a->k[2] < b->k[2];
    }
    return a->i < b->i;
}

static void s_sort_bk(sk_bk *v, sk_bk *tmp, uint32_t n)
{
    uint32_t width, i, x, y;
    sk_bk *a = v, *b = tmp, *t;
    /* runs of 8 by insertion first (a total order, so the same result as merging from 1) */
    for (i = 0; i < n; i += 8u) {
        uint32_t e = n - i > 8u ? i + 8u : n;
        for (x = i + 1u; x < e; x++) {
            sk_bk c = v[x];
            for (y = x; y > i && s_bk_less(&c, &v[y - 1u]); y--) {
                v[y] = v[y - 1u];
            }
            v[y] = c;
        }
    }
    for (width = 8u; width < n; width *= 2u) {
        for (i = 0; i < n; i += 2u * width) {
            uint32_t mid = (n - i > width) ? i + width : n, hi = (n - i > 2u * width) ? i + 2u * width : n, o = i;
            x = i;
            y = mid;
            while (x < mid && y < hi) {
                b[o++] = s_bk_less(&a[y], &a[x]) ? a[y++] : a[x++];
            }
            while (x < mid) {
                b[o++] = a[x++];
            }
            while (y < hi) {
                b[o++] = a[y++];
            }
        }
        t = a;
        a = b;
        b = t;
    }
    if (a != v) {
        memcpy(v, a, (size_t)n * sizeof *v);
    }
}

/* fix-weld (GW5): the same from position `from` on, where every position before `from` is known to be below c (a sweep over cells in sorted order:
   each target only moves forward): a gallop, then a binary search */
static uint32_t s_lower_from(const sk_pt *p, const uint32_t *idx, uint32_t n, uint32_t from, const int64_t c[3])
{
    uint32_t lo, hi, step = 1u;
#define SK_BELOW(m) ((m)[0] != c[0] ? (m)[0] < c[0] : ((m)[1] != c[1] ? (m)[1] < c[1] : (m)[2] < c[2]))
    if (from >= n || !SK_BELOW(p[idx[from]].c)) {
        return from;
    }
    lo = from;
    while (n - lo > step && SK_BELOW(p[idx[lo + step]].c)) {
        lo += step;
        step *= 2u;
    }
    hi = n - lo > step ? lo + step : n;
    lo++;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        if (SK_BELOW(p[idx[mid]].c)) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
#undef SK_BELOW
    return lo;
}

/* the first position of the sorted points whose cell is not below c */
static uint32_t s_lower(const sk_pt *p, const uint32_t *idx, uint32_t n, const int64_t c[3])
{
    uint32_t lo = 0, hi = n;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        const int64_t *m = p[idx[mid]].c;
        int below = m[0] != c[0] ? m[0] < c[0] : (m[1] != c[1] ? m[1] < c[1] : m[2] < c[2]);
        if (below) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

static uint32_t s_find(uint32_t *uf, uint32_t a)
{
    while (uf[a] != a) {
        uf[a] = uf[uf[a]];
        a = uf[a];
    }
    return a;
}

/* joins the groups of a and b (the lower root stays the root); sz: each root's size. Returns the size of the joined group */
static uint32_t s_union(uint32_t *uf, uint32_t *sz, uint32_t a, uint32_t b)
{
    a = s_find(uf, a);
    b = s_find(uf, b);
    if (a < b) {
        uf[b] = a;
        sz[a] += sz[b];
        return sz[a];
    }
    if (b < a) {
        uf[a] = b;
        sz[b] += sz[a];
        return sz[b];
    }
    return sz[a];
}

/* tree edges between nodes a and b (depth[]: their depths), SK_NONE when they are in different trees */
static uint32_t s_edges(const int16_t *parent, const int32_t *depth, uint32_t a, uint32_t b)
{
    uint32_t e = 0;
    while (depth[a] > depth[b]) {
        a = (uint32_t)parent[a];
        e++;
    }
    while (depth[b] > depth[a]) {
        b = (uint32_t)parent[b];
        e++;
    }
    while (a != b) {
        if (parent[a] < 0 || parent[b] < 0) {
            return SK_NONE;
        }
        a = (uint32_t)parent[a];
        b = (uint32_t)parent[b];
        e += 2u;
    }
    return e;
}

/* ---- a sorted cell grid over a set of points (the near, rim and margin searches) -------------------------------------------------------------- */
typedef struct sk_gp {
    int64_t c[3];
    double w[3];
    uint32_t id;            /* the caller's: an index into sk_work.pt */
} sk_gp;

typedef struct sk_grid {
    uint32_t n, cap;
    double cell;
    sk_gp *p, *tmp;
    uint32_t crowded;       /* cells holding more than SK_STITCH_RIM_WALK points */
} sk_grid;

static int s_gp_less(const sk_gp *a, const sk_gp *b)
{
    if (a->c[0] != b->c[0]) {
        return a->c[0] < b->c[0];
    }
    if (a->c[1] != b->c[1]) {
        return a->c[1] < b->c[1];
    }
    if (a->c[2] != b->c[2]) {
        return a->c[2] < b->c[2];
    }
    return a->id < b->id;
}

/* sorts g->p[0, n) by cell, then id */
static void s_grid_sort(sk_grid *g)
{
    uint32_t width, i, n = g->n;
    sk_gp *a = g->p, *b = g->tmp, *t;
    for (width = 1u; width < n; width *= 2u) {
        for (i = 0; i < n; i += 2u * width) {
            uint32_t mid = (n - i > width) ? i + width : n, hi = (n - i > 2u * width) ? i + 2u * width : n, x = i, y = mid, o = i;
            while (x < mid && y < hi) {
                b[o++] = s_gp_less(&a[y], &a[x]) ? a[y++] : a[x++];
            }
            while (x < mid) {
                b[o++] = a[x++];
            }
            while (y < hi) {
                b[o++] = a[y++];
            }
        }
        t = a;
        a = b;
        b = t;
    }
    if (a != g->p) {
        memcpy(g->p, a, (size_t)n * sizeof *a);
    }
}

static void s_grid_put(sk_grid *g, const sk_pt *pt, uint32_t id)
{
    sk_gp *q;
    int k;
    if (g->n >= g->cap) {
        return;
    }
    q = &g->p[g->n++];
    for (k = 0; k < 3; k++) {
        q->w[k] = pt[id].w[k];
        q->c[k] = (int64_t)floor(pt[id].w[k] / g->cell);
    }
    q->id = id;
}

static void s_grid_done(sk_grid *g)
{
    uint32_t i, j;
    s_grid_sort(g);
    g->crowded = 0;
    for (i = 0; i < g->n; i = j) {
        for (j = i + 1u; j < g->n && g->p[j].c[0] == g->p[i].c[0] && g->p[j].c[1] == g->p[i].c[1] && g->p[j].c[2] == g->p[i].c[2]; j++) {
        }
        if (j - i > SK_STITCH_RIM_WALK) {
            g->crowded++;
        }
    }
}

static uint32_t s_grid_lower(const sk_grid *g, const int64_t c[3])
{
    uint32_t lo = 0, hi = g->n;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        const int64_t *m = g->p[mid].c;
        int below = m[0] != c[0] ? m[0] < c[0] : (m[1] != c[1] ? m[1] < c[1] : m[2] < c[2]);
        if (below) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

/* the 27 cells' first positions around the last query's cell (a mesh's queries come in runs of one cell) */
typedef struct sk_gcache {
    const sk_grid *g;
    int64_t c[3];
    uint32_t lo[27];
} sk_gcache;

/* the nearest point of the grid within sqrt(max2) of x (ties: the lower id), SK_NONE: none; *d2 its squared distance. At most SK_STITCH_RIM_WALK
   points of each of the 27 cells around x are looked at (max2 must be within one cell). gc: the caller's cache (zeroed once; NULL: none) */
static uint32_t s_grid_near(const sk_grid *g, const double x[3], double max2, double *d2, sk_gcache *gc)
{
    int64_t c0[3], c[3];
    uint32_t best = SK_NONE, bid = SK_NONE, lo[27];
    double bd = max2;
    int k, dx, dy, dz, ci;
    if (g->n == 0u) {
        return SK_NONE;
    }
    for (k = 0; k < 3; k++) {
        c0[k] = (int64_t)floor(x[k] / g->cell);
    }
    if (gc != NULL && gc->g == g && gc->c[0] == c0[0] && gc->c[1] == c0[1] && gc->c[2] == c0[2]) {
        memcpy(lo, gc->lo, sizeof lo);
    } else {
        for (ci = 0; ci < 27; ci++) {
            c[0] = c0[0] + (ci / 9) - 1;
            c[1] = c0[1] + ((ci / 3) % 3) - 1;
            c[2] = c0[2] + (ci % 3) - 1;
            lo[ci] = s_grid_lower(g, c);
        }
        if (gc != NULL) {
            gc->g = g;
            memcpy(gc->c, c0, sizeof gc->c);
            memcpy(gc->lo, lo, sizeof lo);
        }
    }
    for (dx = -1; dx <= 1; dx++) {
        for (dy = -1; dy <= 1; dy++) {
            for (dz = -1; dz <= 1; dz++) {
                uint32_t pos, walked = 0;
                c[0] = c0[0] + dx;
                c[1] = c0[1] + dy;
                c[2] = c0[2] + dz;
                pos = lo[(dx + 1) * 9 + (dy + 1) * 3 + (dz + 1)];
                while (pos < g->n && walked < SK_STITCH_RIM_WALK) {
                    const sk_gp *q = &g->p[pos];
                    double ex, ey, ez, e2;
                    if (q->c[0] != c[0] || q->c[1] != c[1] || q->c[2] != c[2]) {
                        break;
                    }
                    walked++;
                    pos++;
                    ex = q->w[0] - x[0];
                    ey = q->w[1] - x[1];
                    ez = q->w[2] - x[2];
                    e2 = ex * ex + ey * ey + ez * ez;
                    if (e2 <= max2 && (best == SK_NONE || e2 < bd || (e2 == bd && q->id < bid))) {
                        best = pos - 1u;
                        bid = q->id;
                        bd = e2;
                    }
                }
            }
        }
    }
    if (d2 != NULL) {
        *d2 = bd;
    }
    return bid;
}

/* smoothstep: the share of the way a rim point is held at distance e between its held place and its own (1 up to PULL, 0 from PULL + FADE) */
static double s_hold(double e)
{
    double u;
    if (!(e > SK_STITCH_RIM_PULL)) {
        return 1.0;
    }
    if (!(e < SK_STITCH_RIM_PULL + SK_STITCH_RIM_FADE)) {
        return 0.0;
    }
    u = (e - SK_STITCH_RIM_PULL) / SK_STITCH_RIM_FADE;
    return 1.0 - u * u * (3.0 - 2.0 * u);
}

void sk_stitch_free(const sa1_context *ctx, sk_stitch *s)
{
    if (s == NULL) {
        return;
    }
    sa1_mem_free(ctx, s->gfirst);
    sa1_mem_free(ctx, s->mem);
    sa1_mem_free(ctx, s->pfirst);
    sa1_mem_free(ctx, s->pmem);
    sa1_mem_free(ctx, s->mgroup);
    sa1_mem_free(ctx, s->has_nrm);
    sa1_mem_free(ctx, s->touched);
    sa1_mem_free(ctx, s->K);
    sa1_mem_free(ctx, s->rim);
    sa1_mem_free(ctx, s->rim_to);
    sa1_mem_free(ctx, s->rim_k);
    sa1_mem_free(ctx, s->rfirst);
    sa1_mem_free(ctx, s->rlist);
    sa1_mem_free(ctx, s->anchor);
    sa1_mem_free(ctx, s->anchor_ok);
    sa1_mem_free(ctx, s->rim_beta);
    sa1_mem_free(ctx, s->rim_gamma);
    sa1_mem_free(ctx, s->anchor_len);
    sa1_mem_free(ctx, s->anchor_sign);
    sa1_mem_free(ctx, s->gfollow);
    memset(s, 0, sizeof *s);
}

int sk_stitch_active(const sk_stitch *s)
{
    return s != NULL && s->refused == 0u && (s->ngroups != 0u || s->nrims != 0u);
}

/* ---- the table (at load) ---------------------------------------------------------------------------------------------------------------------------- */
typedef struct sk_work {
    sk_pt *pt;
    uint32_t *ord, *tmp, *uf, *sz, *cnt, *best, *gid, *fill, *jk, *pcnt;
    uint32_t *colstart, *cellof;    /* fix-weld: the exact search's 9 column starts per cell (in sorted order), each point's cell there */
    uint8_t *nearp;
    uint8_t *bare;                  /* fix-weld: per piece, 1 when it has points and no triangle (the triangles handed in); NULL: not known */
    /* 1.0.0-beta1b2: global points g = base[piece] + point (all of them, the left out too) */
    uint32_t *base;                 /* num_parts + 1 */
    uint32_t *wp;                   /* per g: its index in pt, SK_NONE when left out (not finite, far) */
    uint32_t *canon;                /* per g: the point of its piece with the same 12 stored bytes and the lowest index */
    uint32_t *dnext;                /* per g: the next point of its piece with the same bytes, SK_NONE: none (a chain from each canon) */
    uint8_t *open;                  /* per canonical g: on an open edge (rule 1) */
    uint32_t *luf;                  /* per g: the loops' union-find (canonical open points joined by their open edges) */
    uint32_t *lsize, *lwithin, *lseen;   /* per loop root: its canonical open points; this pass's within SK_STITCH_RIM; the pass that saw it */
    uint8_t *lheld;                 /* per loop root: held (by any joint) */
    uint16_t *lto;                  /* per loop root, this pass: the piece its nearest point lies on */
    double *lbest;                  /* per loop root, this pass: that nearest distance */
    uint32_t *gtmp, *gtmp2;
    uint8_t *how;                   /* per pt: SK_STITCH_HOW_* of the first rule that grouped it, 0: none */
    uint8_t *isrim;                 /* per pt */
    sk_bk *bk, *bktmp;              /* fix-weld: a piece's byte records (rule 1), its largest piece's room */
    uint32_t *ecnt, *adj, *atmp;    /* fix-weld: rule 1's edges listed under their lower point (counted, then filled), a long list's sort room */
    uint32_t rcap, kcap;            /* fix-weld: the rims' and the K tables' room: what the tree can hold, at most SK_STITCH_RIM_MAX */
    uint32_t *qa_id, *qa_n, *qb_id, *qb_n;  /* a joint's two passes: the canonical open point (g), its nearest point (pt index) */
    double *qa_d, *qb_d;            /* ... and that distance (-1: none within SK_STITCH_RIM) */
    uint32_t *r_pt, *r_k;           /* the rims as found: pt index, K index */
    uint16_t *r_to;                 /* ... the piece held to */
    uint32_t nr, nK, pass;
    double (*K)[12];
    uint16_t (*Kp)[2];              /* (to piece, own piece) of each K */
    uint16_t joint[SK_STITCH_JOINTS][2];
    uint32_t nj;
    sk_grid g1, g2;
} sk_work;

static void s_work_free(const sa1_context *ctx, sk_work *w)
{
    sa1_mem_free(ctx, w->pt);
    sa1_mem_free(ctx, w->ord);
    sa1_mem_free(ctx, w->tmp);
    sa1_mem_free(ctx, w->uf);
    sa1_mem_free(ctx, w->sz);
    sa1_mem_free(ctx, w->cnt);
    sa1_mem_free(ctx, w->best);
    sa1_mem_free(ctx, w->gid);
    sa1_mem_free(ctx, w->fill);
    sa1_mem_free(ctx, w->jk);
    sa1_mem_free(ctx, w->pcnt);
    sa1_mem_free(ctx, w->colstart);
    sa1_mem_free(ctx, w->cellof);
    sa1_mem_free(ctx, w->nearp);
    sa1_mem_free(ctx, w->bare);
    sa1_mem_free(ctx, w->base);
    sa1_mem_free(ctx, w->wp);
    sa1_mem_free(ctx, w->canon);
    sa1_mem_free(ctx, w->dnext);
    sa1_mem_free(ctx, w->open);
    sa1_mem_free(ctx, w->luf);
    sa1_mem_free(ctx, w->lsize);
    sa1_mem_free(ctx, w->lwithin);
    sa1_mem_free(ctx, w->lseen);
    sa1_mem_free(ctx, w->lheld);
    sa1_mem_free(ctx, w->lto);
    sa1_mem_free(ctx, w->lbest);
    sa1_mem_free(ctx, w->gtmp);
    sa1_mem_free(ctx, w->gtmp2);
    sa1_mem_free(ctx, w->how);
    sa1_mem_free(ctx, w->isrim);
    sa1_mem_free(ctx, w->bk);
    sa1_mem_free(ctx, w->bktmp);
    sa1_mem_free(ctx, w->ecnt);
    sa1_mem_free(ctx, w->adj);
    sa1_mem_free(ctx, w->atmp);
    sa1_mem_free(ctx, w->qa_id);
    sa1_mem_free(ctx, w->qa_n);
    sa1_mem_free(ctx, w->qb_id);
    sa1_mem_free(ctx, w->qb_n);
    sa1_mem_free(ctx, w->qa_d);
    sa1_mem_free(ctx, w->qb_d);
    sa1_mem_free(ctx, w->r_pt);
    sa1_mem_free(ctx, w->r_k);
    sa1_mem_free(ctx, w->r_to);
    sa1_mem_free(ctx, w->K);
    sa1_mem_free(ctx, w->Kp);
    sa1_mem_free(ctx, w->g1.p);
    sa1_mem_free(ctx, w->g1.tmp);
    sa1_mem_free(ctx, w->g2.p);
    sa1_mem_free(ctx, w->g2.tmp);
    memset(w, 0, sizeof *w);
}

static sa1_status s_solid(const sa1_context *ctx, const char *nm, const char *why, sk_stitch *out)
{
    sa1_log(ctx, SA1_LOG_WARN, "skin model %s: stitch: %s: not stitched (its pieces are drawn solid)", nm, why);
    out->refused = SK_STITCH_REFUSED_INPUT;
    return SA1_OK;
}

/* the source of a group: the shallowest piece's point, then the lower node, then the lower piece and point (index order is piece order, then point).
   fix-weld: before all of them a point of a BARE piece (points and no triangle of its own, when the triangles are handed in): a weighted model's bone
   that carries a copy of its mesh's points (its weights are not read, gsa1_100_jitter.md 4.11), so the drawn mesh point takes the bone's place */
static int s_src_before(const sk_stitch_in *in, const int32_t *depth, const sk_pt *pt, const uint8_t *bare, uint32_t a, uint32_t b)
{
    uint32_t na = in->part_node[pt[a].piece], nb = in->part_node[pt[b].piece];
    if (bare != NULL && bare[pt[a].piece] != bare[pt[b].piece]) {
        return bare[pt[a].piece] != 0u;
    }
    if (depth[na] != depth[nb]) {
        return depth[na] < depth[nb];
    }
    if (na != nb) {
        return na < nb;
    }
    return a < b;
}

static void s_tag(sk_work *w, uint32_t a, uint32_t how)
{
    if (w->how[a] == 0u) {
        w->how[a] = (uint8_t)how;
    }
}

/* puts every point with ga's bytes (in its piece) and every point with gb's bytes (in its) into one group: FW0's and FW1's groups */
static void s_join_dups(sk_work *w, uint32_t ga, uint32_t gb, uint32_t how)
{
    uint32_t x, ra = SK_NONE;
    ga = w->canon[ga];
    gb = w->canon[gb];
    for (x = ga; x != SK_NONE; x = w->dnext[x]) {
        if (w->wp[x] == SK_NONE) {
            continue;
        }
        if (ra == SK_NONE) {
            ra = w->wp[x];
        } else {
            s_union(w->uf, w->sz, ra, w->wp[x]);
        }
        s_tag(w, w->wp[x], how);
    }
    for (x = gb; x != SK_NONE; x = w->dnext[x]) {
        if (w->wp[x] == SK_NONE) {
            continue;
        }
        if (ra != SK_NONE) {
            s_union(w->uf, w->sz, ra, w->wp[x]);
        } else {
            ra = w->wp[x];
        }
        s_tag(w, w->wp[x], how);
    }
}

static int s_grouped(sk_work *w, uint32_t pt)
{
    return w->sz[s_find(w->uf, pt)] > 1u;
}

/* the only drawn piece at node, SK_NONE: none or more than one */
static uint32_t s_piece_at(const sk_stitch_in *in, uint32_t node)
{
    uint32_t p, found = SK_NONE;
    for (p = 0; p < in->num_parts; p++) {
        if (in->part_node[p] == node) {
            if (found != SK_NONE) {
                return SK_NONE;
            }
            found = p;
        }
    }
    return found;
}

static int s_has_piece(const sk_stitch_in *in, uint32_t node)
{
    uint32_t p;
    for (p = 0; p < in->num_parts; p++) {
        if (in->part_node[p] == node) {
            return 1;
        }
    }
    return 0;
}

/* a joint's pass: the canonical open points of the pieces at qnode and their nearest point of the pieces at tnode within SK_STITCH_RIM (ids: the
   global point, d: the distance or -1, nr: the nearest's pt index). Returns the count */
static uint32_t s_pass(sk_work *w, const sk_stitch_in *in, uint32_t qnode, uint32_t tnode, uint32_t *ids, double *d, uint32_t *nr)
{
    uint32_t p, j, k = 0;
    sk_gcache gc;
    memset(&gc, 0, sizeof gc);
    w->g1.n = 0;
    w->g1.cell = SK_STITCH_RIM;
    for (p = 0; p < in->num_parts; p++) {
        if (in->part_node[p] != tnode) {
            continue;
        }
        for (j = 0; j < in->np[p]; j++) {
            uint32_t g = w->base[p] + j;
            if (w->wp[g] != SK_NONE) {
                s_grid_put(&w->g1, w->pt, w->wp[g]);
            }
        }
    }
    s_grid_done(&w->g1);
    for (p = 0; p < in->num_parts; p++) {
        if (in->part_node[p] != qnode) {
            continue;
        }
        for (j = 0; j < in->np[p]; j++) {
            uint32_t g = w->base[p] + j, q;
            double d2 = 0.0;
            if (w->canon[g] != g || !w->open[g] || w->wp[g] == SK_NONE) {
                continue;
            }
            q = s_grid_near(&w->g1, w->pt[w->wp[g]].w, SK_STITCH_RIM * SK_STITCH_RIM, &d2, &gc);
            ids[k] = g;
            nr[k] = q;
            d[k] = q == SK_NONE ? -1.0 : sqrt(d2);
            k++;
        }
    }
    return k;
}

/* FW1 at one joint: the destination's open points (the pass qa) and their mutual nearest of the source within SK_STITCH_NEAR, neither grouped */
static void s_near_joint(sk_work *w, const sk_stitch_in *in, uint32_t s, uint32_t d)
{
    uint32_t k = s_pass(w, in, d, s, w->qa_id, w->qa_d, w->qa_n), i;
    sk_gcache gc;
    memset(&gc, 0, sizeof gc);
    w->g2.n = 0;
    w->g2.cell = SK_STITCH_RIM;
    for (i = 0; i < k; i++) {
        s_grid_put(&w->g2, w->pt, w->wp[w->qa_id[i]]);
    }
    s_grid_done(&w->g2);
    for (i = 0; i < k; i++) {
        uint32_t p = w->wp[w->qa_id[i]], q = w->qa_n[i], back;
        if (!(w->qa_d[i] >= 0.0 && w->qa_d[i] <= SK_STITCH_NEAR) || q == SK_NONE) {
            continue;
        }
        back = s_grid_near(&w->g2, w->pt[q].w, SK_STITCH_NEAR * SK_STITCH_NEAR, NULL, &gc);
        if (back != p || s_grouped(w, p) || s_grouped(w, q)) {
            continue;
        }
        s_join_dups(w, w->qa_id[i], w->base[w->pt[q].piece] + w->pt[q].point, SK_STITCH_HOW_NEAR);
    }
}

/* K for (to, own): found or added; SK_NONE when Rest_to cannot be inverted */
static uint32_t s_k_of(sk_work *w, const sk_stitch_in *in, uint32_t to, uint32_t own)
{
    uint32_t i;
    for (i = 0; i < w->nK; i++) {
        if (w->Kp[i][0] == to && w->Kp[i][1] == own) {
            return i;
        }
    }
    if (w->nK >= w->kcap || !s_inv_mul(in->rest[to], in->rest[own], w->K[w->nK])) {
        return SK_NONE;
    }
    w->Kp[w->nK][0] = (uint16_t)to;
    w->Kp[w->nK][1] = (uint16_t)own;
    return w->nK++;
}

/* FW2 rule 3 on one pass: holds each loop of the queries' side, not held yet, whose share within SK_STITCH_RIM reaches SK_STITCH_LOOP, to the piece of
   its nearest point; every point of it in no group becomes a rim. Returns the loops held; *held / *bound: rims added / past SK_STITCH_RIM_MAX */
static uint32_t s_hold_pass(sk_work *w, const sk_stitch_in *in, const uint32_t *ids, const double *d, const uint32_t *nr, uint32_t k, uint32_t *held,
                            uint32_t *bound, uint32_t *rim_loops)
{
    uint32_t i, loops = 0, pass = ++w->pass;
    for (i = 0; i < k; i++) {
        uint32_t r = s_find(w->luf, ids[i]);
        if (w->lseen[r] != pass) {
            w->lseen[r] = pass;
            w->lwithin[r] = 0;
            w->lbest[r] = -1.0;
            w->lto[r] = 0xFFFFu;
        }
        if (d[i] >= 0.0 && d[i] <= SK_STITCH_RIM) {
            w->lwithin[r]++;
            if (w->lbest[r] < 0.0 || d[i] < w->lbest[r]) {
                w->lbest[r] = d[i];
                w->lto[r] = (uint16_t)w->pt[nr[i]].piece;
            }
        }
    }
    /* decide each loop once (the first time it is met), held ones marked lheld = 2 for this pass, then 1 */
    for (i = 0; i < k; i++) {
        uint32_t r = s_find(w->luf, ids[i]);
        if (w->lseen[r] != pass || w->lheld[r] != 0u) {
            continue;
        }
        w->lseen[r] = pass + 0x80000000u;   /* decided */
        if (w->lto[r] != 0xFFFFu && (double)w->lwithin[r] >= SK_STITCH_LOOP * (double)w->lsize[r] && w->lwithin[r] > 0u) {
            w->lheld[r] = 2u;
            loops++;
        }
    }
    if (loops == 0u) {
        return 0;
    }
    for (i = 0; i < k; i++) {
        uint32_t r = s_find(w->luf, ids[i]);
        if (w->lheld[r] == 2u) {
            w->lwithin[r] = 0;      /* from here: the rims this loop got */
        }
    }
    for (i = 0; i < k; i++) {
        uint32_t r = s_find(w->luf, ids[i]), x, kk;
        if (w->lheld[r] != 2u) {
            continue;
        }
        kk = s_k_of(w, in, w->lto[r], w->pt[w->wp[ids[i]]].piece);
        for (x = ids[i]; x != SK_NONE; x = w->dnext[x]) {
            uint32_t p = w->wp[x];
            if (p == SK_NONE || s_grouped(w, p) || w->isrim[p] || kk == SK_NONE) {
                continue;
            }
            if (w->nr >= w->rcap) {
                (*bound)++;
                continue;
            }
            w->r_pt[w->nr] = p;
            w->r_to[w->nr] = w->lto[r];
            w->r_k[w->nr] = kk;
            w->nr++;
            w->isrim[p] = 1u;
            w->lwithin[r]++;
            (*held)++;
        }
    }
    for (i = 0; i < k; i++) {
        uint32_t r = s_find(w->luf, ids[i]);
        if (w->lheld[r] == 2u) {
            w->lheld[r] = 1u;
            *rim_loops += w->lwithin[r] > 0u;
        }
    }
    return loops;
}

/* LEFT on one side of a joint: its open points within SK_STITCH_RIM of the other side that are neither met nor held */
static uint32_t s_left_pass(sk_work *w, const uint32_t *ids, const double *d, uint32_t k, uint32_t *lloop, uint32_t *lbound, double *far)
{
    uint32_t i, left = 0;
    for (i = 0; i < k; i++) {
        uint32_t r = s_find(w->luf, ids[i]), x;
        if (!(d[i] >= 0.0 && d[i] <= SK_STITCH_RIM)) {
            continue;
        }
        for (x = ids[i]; x != SK_NONE; x = w->dnext[x]) {
            uint32_t p = w->wp[x];
            if (p == SK_NONE || s_grouped(w, p) || w->isrim[p]) {
                continue;
            }
            left++;
            if (w->lheld[r]) {
                (*lbound)++;
            } else {
                (*lloop)++;
            }
            if (d[i] > *far) {
                *far = d[i];
            }
        }
    }
    return left;
}

/* rule 2: the joint table (in->joints, else the distinct pairs of in->welds), each pair checked against the file's parent list */
static void s_joints(const sa1_context *ctx, const char *nm, const sk_stitch_in *in, sk_work *w, sk_stitch *s)
{
    uint32_t i, n = in->joints != NULL ? in->num_joints : (in->welds != NULL ? in->num_welds : 0u);
    for (i = 0; i < n; i++) {
        uint32_t a, b, k, m, guard = 0, dup = 0;
        if (in->joints != NULL) {
            a = in->joints[i][0];
            b = in->joints[i][1];
        } else {
            if (in->welds[i].type < 1u || in->welds[i].type > 3u) {
                continue;
            }
            a = in->welds[i].src_node;
            b = in->welds[i].dst_node;
        }
        for (k = 0; k < w->nj; k++) {
            dup |= w->joint[k][0] == a && w->joint[k][1] == b;
        }
        if (dup) {
            continue;
        }
        if (a >= in->num_nodes || b >= in->num_nodes) {
            sa1_log(ctx, SA1_LOG_WARN, "skin model %s: stitch: joint %u>%u dropped: a node past the file's %u", nm, (unsigned)a, (unsigned)b,
                    (unsigned)in->num_nodes);
            s->joints_dropped++;
            continue;
        }
        /* the game's own pairs are not parent and child: Sonic's meshes hang off bones (55 thigh under the hip bone 47, 54 knee under the knee bone 48
           under 47), so a pair is kept when the source's parent node is an ancestor of the destination, the source is the shallower and the two are at
           most SK_STITCH_EDGES tree edges apart (every pair of the game's: 1 or 3) */
        m = b;
        {
            int32_t pa = in->parent[a], da = 0, db = 0;
            uint32_t x = a, e = 0;
            int above = 0;
            while (in->parent[x] >= 0 && guard++ < SK_STITCH_NODES) {
                x = (uint32_t)in->parent[x];
                da++;
            }
            guard = 0;
            x = b;
            while (in->parent[x] >= 0 && guard++ < SK_STITCH_NODES) {
                x = (uint32_t)in->parent[x];
                db++;
            }
            guard = 0;
            while (pa >= 0 && m != (uint32_t)pa && in->parent[m] >= 0 && guard++ < SK_STITCH_NODES) {
                m = (uint32_t)in->parent[m];
                e++;
            }
            above = pa >= 0 && m == (uint32_t)pa && da < db && e + 1u <= (uint32_t)SK_STITCH_EDGES;
            if (a == b || !above) {
                sa1_log(ctx, SA1_LOG_WARN, "skin model %s: stitch: joint %u>%u dropped: node %u does not hang above node %u in the file's tree", nm, (unsigned)a,
                        (unsigned)b, (unsigned)a, (unsigned)b);
                s->joints_dropped++;
                continue;
            }
        }
        if (w->nj >= SK_STITCH_JOINTS) {
            s->joints_dropped++;
            continue;
        }
        w->joint[w->nj][0] = (uint16_t)a;
        w->joint[w->nj][1] = (uint16_t)b;
        w->nj++;
    }
    s->joints_used = w->nj;
}

static int s_is_joint(const sk_work *w, uint32_t a, uint32_t b)
{
    uint32_t k;
    for (k = 0; k < w->nj; k++) {
        if (w->joint[k][0] == a && w->joint[k][1] == b) {
            return 1;
        }
    }
    return 0;
}

/* rule 1: each piece's points merged by their 12 bytes (canon, dnext), its open edges and loops (open, luf, lsize). 0: out of memory */
static int s_open_edges(const sa1_context *ctx, const char *nm, const sk_stitch_in *in, sk_work *w, uint32_t total, sk_stitch *s)
{
    uint32_t P = in->num_parts, p, j, ne = 0, tris = 0, i, pass, maxdeg = 0;
    for (p = 0; p < P; p++) {
        uint32_t np = in->np[p], b = w->base[p];
        const uint8_t *pts = in->pts[p];
        for (j = 0; j < np; j++) {
            memcpy(w->bk[j].k, pts + 12u * j, 12u);
            w->bk[j].i = j;
        }
        s_sort_bk(w->bk, w->bktmp, np);
        for (j = 0; j < np; j = i) {
            uint32_t head = w->bk[j].i, prev;
            w->canon[b + head] = b + head;
            prev = b + head;
            for (i = j + 1u; i < np && memcmp(w->bk[i].k, w->bk[j].k, 12u) == 0; i++) {
                w->canon[b + w->bk[i].i] = b + head;
                w->dnext[prev] = b + w->bk[i].i;
                prev = b + w->bk[i].i;
            }
            w->dnext[prev] = SK_NONE;
        }
    }
    for (i = 0; i < total; i++) {
        w->luf[i] = i;
    }
    if (in->tri == NULL || in->ntri == NULL) {
        return 1;
    }
    /* fix-weld (GW5): each edge (lower canonical point, higher) listed under its lower point (counted, then filled: no sort of the tree's edges), each
       point's list sorted on its own; an edge in one triangle only is open. The loops are the same union-find as a sort of every edge gave (a loop's
       root is its lowest point whatever the order) */
    w->ecnt = (uint32_t *)sa1_mem_array(ctx, (size_t)total + 1u, sizeof(uint32_t));
    if (w->ecnt == NULL) {
        return 0;
    }
    for (pass = 0; pass < 2u; pass++) {
        tris = 0;
        for (p = 0; p < P; p++) {
            const uint32_t *t = in->tri[p];
            uint32_t nt = in->ntri[p], np = in->np[p], b = w->base[p];
            if (t == NULL || nt > SK_STITCH_TRIS - tris) {
                if (pass == 0u && t != NULL && nt > 0u) {
                    sa1_log(ctx, SA1_LOG_WARN, "skin model %s: stitch: piece %u's %u triangles pass the tree's %u: its open edges are not looked for", nm,
                            (unsigned)p, (unsigned)nt, (unsigned)SK_STITCH_TRIS);
                }
                continue;
            }
            tris += nt;
            for (j = 0; j < nt; j++) {
                uint32_t c[3], e;
                if (t[3u * j] >= np || t[3u * j + 1u] >= np || t[3u * j + 2u] >= np) {
                    continue;
                }
                c[0] = w->canon[b + t[3u * j]];
                c[1] = w->canon[b + t[3u * j + 1u]];
                c[2] = w->canon[b + t[3u * j + 2u]];
                if (c[0] == c[1] || c[1] == c[2] || c[0] == c[2]) {
                    continue;
                }
                for (e = 0; e < 3u; e++) {
                    uint32_t x = c[e], y = c[(e + 1u) % 3u], lo = x < y ? x : y, hi = x < y ? y : x;
                    if (pass == 0u) {
                        w->ecnt[lo + 1u]++;
                        ne++;
                    } else {
                        w->adj[w->ecnt[lo]++] = hi;
                    }
                }
            }
        }
        if (pass == 0u) {
            if (ne == 0u) {
                return 1;
            }
            for (i = 0; i < total; i++) {
                maxdeg = w->ecnt[i + 1u] > maxdeg ? w->ecnt[i + 1u] : maxdeg;
                w->ecnt[i + 1u] += w->ecnt[i];
            }
            w->adj = (uint32_t *)sa1_mem_array(ctx, ne, sizeof(uint32_t));
            w->atmp = maxdeg > 32u ? (uint32_t *)sa1_mem_array(ctx, maxdeg, sizeof(uint32_t)) : NULL;
            if (w->adj == NULL || (maxdeg > 32u && w->atmp == NULL)) {
                return 0;
            }
        }
    }
    /* (after the fill, ecnt[x] is the end of x's list, ecnt[x - 1] its start) */
    for (i = 0; i < total; i++) {
        uint32_t lo = i != 0u ? w->ecnt[i - 1u] : 0u, cnt = w->ecnt[i] - lo, a, k;
        uint32_t *v = w->adj + lo;
        if (cnt == 0u) {
            continue;
        }
        if (cnt <= 32u) {
            for (a = 1; a < cnt; a++) {
                uint32_t x = v[a];
                for (k = a; k > 0u && v[k - 1u] > x; k--) {
                    v[k] = v[k - 1u];
                }
                v[k] = x;
            }
        } else {
            s_sort_u32(v, w->atmp, cnt);
        }
        for (a = 0; a < cnt; a = k) {
            for (k = a + 1u; k < cnt && v[k] == v[a]; k++) {
            }
            if (k - a == 1u) {
                uint32_t x = i, y = v[a], rx, ry;
                w->open[x] = 1u;
                w->open[y] = 1u;
                rx = s_find(w->luf, x);
                ry = s_find(w->luf, y);
                if (rx < ry) {
                    w->luf[ry] = rx;
                } else if (ry < rx) {
                    w->luf[rx] = ry;
                }
            }
        }
    }
    for (i = 0; i < total; i++) {
        if (w->open[i] && w->canon[i] == i) {
            s->open_points++;
            if (w->lsize[s_find(w->luf, i)]++ == 0u) {
                s->open_loops++;
            }
        }
    }
    return 1;
}

/* ---- the rims between pairs: anchors (sk_stitch_rims_frame) ------------------------------------------------------------------------------------- */
static void s_local(const uint8_t *pts, uint32_t i, double o[3])
{
    o[0] = (double)sa1_rdf32(pts + 12u * i);
    o[1] = (double)sa1_rdf32(pts + 12u * i + 4u);
    o[2] = (double)sa1_rdf32(pts + 12u * i + 8u);
}

/* four points of piece p (its own frame) the table never moves, spread as far as they go: a tetrahedron. 0: none (too few, flat or not finite) */
static int s_anchor(const sk_stitch_in *in, uint32_t p, const uint8_t *moved, uint32_t a[4])
{
    uint32_t np = in->np[p], i, k;
    const uint8_t *pts = in->pts[p];
    double x0[3], x1[3], x2[3], best, e1[3], n[3], l1, ln;
    a[0] = a[1] = a[2] = a[3] = SK_NONE;
    for (i = 0; i < np && a[0] == SK_NONE; i++) {
        double x[3];
        s_local(pts, i, x);
        if (!moved[i] && isfinite(x[0]) && isfinite(x[1]) && isfinite(x[2]) && fabs(x[0]) < SK_STITCH_FAR && fabs(x[1]) < SK_STITCH_FAR && fabs(x[2]) < SK_STITCH_FAR) {
            a[0] = i;
        }
    }
    if (a[0] == SK_NONE) {
        return 0;
    }
    s_local(pts, a[0], x0);
    for (k = 1; k < 4u; k++) {
        best = 0.0;
        if (k == 2u) {
            e1[0] = x1[0] - x0[0];
            e1[1] = x1[1] - x0[1];
            e1[2] = x1[2] - x0[2];
        }
        for (i = 0; i < np; i++) {
            double x[3], d[3], v;
            if (moved[i]) {
                continue;
            }
            s_local(pts, i, x);
            if (!isfinite(x[0]) || !isfinite(x[1]) || !isfinite(x[2]) || fabs(x[0]) >= SK_STITCH_FAR || fabs(x[1]) >= SK_STITCH_FAR || fabs(x[2]) >= SK_STITCH_FAR) {
                continue;
            }
            d[0] = x[0] - x0[0];
            d[1] = x[1] - x0[1];
            d[2] = x[2] - x0[2];
            if (k == 1u) {
                v = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
            } else if (k == 2u) {
                double c[3];
                c[0] = d[1] * e1[2] - d[2] * e1[1];
                c[1] = d[2] * e1[0] - d[0] * e1[2];
                c[2] = d[0] * e1[1] - d[1] * e1[0];
                v = c[0] * c[0] + c[1] * c[1] + c[2] * c[2];
            } else {
                v = fabs(d[0] * n[0] + d[1] * n[1] + d[2] * n[2]);
            }
            if (v > best) {
                best = v;
                a[k] = i;
            }
        }
        if (a[k] == SK_NONE) {
            if (k == 3u) {
                a[3] = a[0];        /* (every other point on the plane) */
                return 3;
            }
            return 0;
        }
        if (k == 1u) {
            s_local(pts, a[1], x1);
        } else if (k == 2u) {
            double d2[3];
            s_local(pts, a[2], x2);
            d2[0] = x2[0] - x0[0];
            d2[1] = x2[1] - x0[1];
            d2[2] = x2[2] - x0[2];
            n[0] = e1[1] * d2[2] - e1[2] * d2[1];
            n[1] = e1[2] * d2[0] - e1[0] * d2[2];
            n[2] = e1[0] * d2[1] - e1[1] * d2[0];
        }
    }
    /* not flat: the tetrahedron's height over its base at least 1e-4 of its longest edge, the base not a sliver */
    l1 = sqrt(e1[0] * e1[0] + e1[1] * e1[1] + e1[2] * e1[2]);
    ln = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (!(l1 > 1e-6) || !(ln > 1e-6 * l1 * l1)) {
        return 0;
    }
    {
        double x3[3], h;
        s_local(pts, a[3], x3);
        h = fabs((x3[0] - x0[0]) * n[0] + (x3[1] - x0[1]) * n[1] + (x3[2] - x0[2]) * n[2]) / ln;
        if (!(h > 1e-3 * l1)) {
            return 3;           /* flat (a ring): the triangle a[0..2] and its plane's normal */
        }
    }
    return 1;
}

/* the affine weights b of x among the four anchors of piece p (sum 1): x = sum b_i * point(a_i). 0: not solved */
static int s_weights(const sk_stitch_in *in, uint32_t p, const uint32_t a[4], const double x[3], double b[4])
{
    double q[4][3], m[12], inv[9], d[3];
    uint32_t k;
    for (k = 0; k < 4u; k++) {
        s_local(in->pts[p], a[k], q[k]);
    }
    memset(m, 0, sizeof m);
    for (k = 0; k < 3u; k++) {
        m[4u * k] = q[1][k] - q[0][k];
        m[4u * k + 1u] = q[2][k] - q[0][k];
        m[4u * k + 2u] = q[3][k] - q[0][k];
    }
    if (!s_inv3(m, inv)) {
        return 0;
    }
    d[0] = x[0] - q[0][0];
    d[1] = x[1] - q[0][1];
    d[2] = x[2] - q[0][2];
    b[1] = inv[0] * d[0] + inv[1] * d[1] + inv[2] * d[2];
    b[2] = inv[3] * d[0] + inv[4] * d[1] + inv[5] * d[2];
    b[3] = inv[6] * d[0] + inv[7] * d[1] + inv[8] * d[2];
    b[0] = 1.0 - b[1] - b[2] - b[3];
    return isfinite(b[0]) && isfinite(b[1]) && isfinite(b[2]) && isfinite(b[3]);
}

/* the weights b of x in the frame of the triangle a[0..2] of piece p: x = q0 + b[1] e1 + b[2] e2 + b[3] (e1 x e2), b[0] unused. 0: not solved */
static int s_weights3(const sk_stitch_in *in, uint32_t p, const uint32_t a[4], const double x[3], double b[4])
{
    double q[3][3], e1[3], e2[3], e3[3], m[12], inv[9], d[3];
    uint32_t k;
    for (k = 0; k < 3u; k++) {
        s_local(in->pts[p], a[k], q[k]);
    }
    for (k = 0; k < 3u; k++) {
        e1[k] = q[1][k] - q[0][k];
        e2[k] = q[2][k] - q[0][k];
    }
    e3[0] = e1[1] * e2[2] - e1[2] * e2[1];
    e3[1] = e1[2] * e2[0] - e1[0] * e2[2];
    e3[2] = e1[0] * e2[1] - e1[1] * e2[0];
    memset(m, 0, sizeof m);
    for (k = 0; k < 3u; k++) {
        m[4u * k] = e1[k];
        m[4u * k + 1u] = e2[k];
        m[4u * k + 2u] = e3[k];
    }
    if (!s_inv3(m, inv)) {
        return 0;
    }
    d[0] = x[0] - q[0][0];
    d[1] = x[1] - q[0][1];
    d[2] = x[2] - q[0][2];
    b[0] = 0.0;
    b[1] = inv[0] * d[0] + inv[1] * d[1] + inv[2] * d[2];
    b[2] = inv[3] * d[0] + inv[4] * d[1] + inv[5] * d[2];
    b[3] = inv[6] * d[0] + inv[7] * d[1] + inv[8] * d[2];
    return isfinite(b[1]) && isfinite(b[2]) && isfinite(b[3]);
}

/* the anchors of the pieces the rims touch and each rim's weights (after the table is made). 0: out of memory */
static int s_rim_anchors(const sa1_context *ctx, const sk_stitch_in *in, sk_stitch *s)
{
    uint32_t P = s->num_parts, p, r, g, k, maxnp = 0;
    uint8_t *need, *moved, *moved2;
    s->anchor = (uint32_t (*)[4])sa1_mem_array(ctx, P, sizeof s->anchor[0]);
    s->anchor_ok = (uint8_t *)sa1_mem_array(ctx, P, 1u);
    s->rim_beta = (double (*)[4])sa1_mem_array(ctx, s->nrims, sizeof s->rim_beta[0]);
    s->rim_gamma = (double (*)[4])sa1_mem_array(ctx, s->nrims, sizeof s->rim_gamma[0]);
    s->anchor_len = (double *)sa1_mem_array(ctx, P, sizeof(double));
    s->anchor_sign = (int8_t *)sa1_mem_array(ctx, P, 1u);
    need = (uint8_t *)sa1_mem_array(ctx, P, 1u);
    for (p = 0; p < P; p++) {
        maxnp = in->np[p] > maxnp ? in->np[p] : maxnp;
    }
    moved = (uint8_t *)sa1_mem_array(ctx, (size_t)maxnp + 1u, 1u);
    moved2 = (uint8_t *)sa1_mem_array(ctx, (size_t)maxnp + 1u, 1u);
    if (s->anchor == NULL || s->anchor_ok == NULL || s->rim_beta == NULL || s->rim_gamma == NULL || s->anchor_len == NULL || s->anchor_sign == NULL ||
        need == NULL || moved == NULL || moved2 == NULL) {
        sa1_mem_free(ctx, need);
        sa1_mem_free(ctx, moved);
        sa1_mem_free(ctx, moved2);
        return 0;
    }
    for (r = 0; r < s->nrims; r++) {
        need[s->rim[r][0]] = 1u;
        need[s->rim_to[r]] = 1u;
    }
    for (p = 0; p < P; p++) {
        if (!need[p] || in->np[p] < 4u) {
            continue;
        }
        /* never the rims, nor a point that takes another piece's place (type 2); a group's source (and a copy of it in its own piece) stays with
           type 2, so it may anchor, marked 2 (halfway moves it) */
        memset(moved, 0, in->np[p]);
        for (g = 0; g < s->ngroups && s->mem != NULL; g++) {
            uint32_t sp = s->mem[s->gfirst[g]][0];
            for (k = s->gfirst[g]; k < s->gfirst[g + 1u]; k++) {
                if (s->mem[k][0] == p && s->mem[k][1] < in->np[p]) {
                    moved[s->mem[k][1]] = sp == p ? 2u : 1u;
                }
            }
        }
        for (k = s->rfirst[p]; k < s->rfirst[p + 1u]; k++) {
            moved[s->rim[s->rlist[k]][1]] = 1u;
        }
        {
            uint32_t i, src = 0;
            /* fix-weld: first four points of no group at all (a source is moved halfway with SK_STITCH_F_HALF): such anchors serve both modes */
            for (i = 0; i < in->np[p]; i++) {
                moved2[i] = moved[i] != 0u;
            }
            s->anchor_ok[p] = (uint8_t)s_anchor(in, p, moved2, s->anchor[p]);
            for (i = 0; i < in->np[p] && !s->anchor_ok[p]; i++) {
                if (moved[i] == 2u) {
                    moved[i] = 0u;
                    src = 1u;
                }
            }
            if (!s->anchor_ok[p]) {
                s->anchor_ok[p] = (uint8_t)s_anchor(in, p, moved, s->anchor[p]);
            } else {
                src = 0u;
            }
            if (s->anchor_ok[p]) {
                double q0[3], q1[3];
                const double *m = in->rest[p];
                double det = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) + m[2] * (m[4] * m[9] - m[5] * m[8]);
                s_local(in->pts[p], s->anchor[p][0], q0);
                s_local(in->pts[p], s->anchor[p][1], q1);
                s->anchor_len[p] = s_dist(q0, q1);
                s->anchor_sign[p] = (int8_t)(det < 0.0 ? -1 : 1);
            }
            if (s->anchor_ok[p] && src) {
                /* is one of the four a source (or its copy)? */
                uint8_t base = s->anchor_ok[p];
                for (g = 0; g < s->ngroups && s->mem != NULL && s->anchor_ok[p] == base; g++) {
                    for (k = s->gfirst[g]; k < s->gfirst[g + 1u]; k++) {
                        if (s->mem[k][0] == p && (s->mem[k][1] == s->anchor[p][0] || s->mem[k][1] == s->anchor[p][1] || s->mem[k][1] == s->anchor[p][2] ||
                                                  s->mem[k][1] == s->anchor[p][3])) {
                            s->anchor_ok[p] = (uint8_t)(base + 1u);
                            break;
                        }
                    }
                }
            }
        }
    }
    /* fix-weld: the two sets of weights apart (a rim whose own piece has no anchors still gets its held place: sk_stitch_rims_frame then takes the frame's
       own drawing of the rim point for its own place) */
    for (r = 0; r < s->nrims; r++) {
        uint32_t own = s->rim[r][0], to = s->rim_to[r];
        double x[3], kx[3];
        s_local(in->pts[own], s->rim[r][1], x);
        s_point(s->K[s->rim_k[r]], x[0], x[1], x[2], kx);
        if (s->anchor_ok[to] &&
            !(s->anchor_ok[to] <= 2u ? s_weights(in, to, s->anchor[to], kx, s->rim_beta[r]) : s_weights3(in, to, s->anchor[to], kx, s->rim_beta[r]))) {
            s->rim_beta[r][0] = s->rim_beta[r][1] = s->rim_beta[r][2] = s->rim_beta[r][3] = 0.0;
        }
        if (s->anchor_ok[own] &&
            !(s->anchor_ok[own] <= 2u ? s_weights(in, own, s->anchor[own], x, s->rim_gamma[r]) : s_weights3(in, own, s->anchor[own], x, s->rim_gamma[r]))) {
            s->rim_gamma[r][0] = s->rim_gamma[r][1] = s->rim_gamma[r][2] = s->rim_gamma[r][3] = 0.0;
        }
    }
    sa1_mem_free(ctx, need);
    sa1_mem_free(ctx, moved);
    sa1_mem_free(ctx, moved2);
    return 1;
}


sa1_status sk_stitch_build(sa1_context *ctx, const sk_stitch_in *in, sk_stitch *out)
{
    char nm[104], why[160];
    int32_t depth[SK_STITCH_NODES];
    sk_work w;
    double t0 = sa1_now_ms(), best2, open_far = 0.0;
    uint32_t P, i, j, n = 0, total = 0, far_left = 0, ng = 0, nmem = 0, dst = 0, big_pts = 0, nj = 0, found = 0, nrims = 0;
    uint32_t jmet[SK_STITCH_JOINTS], jheld[SK_STITCH_JOINTS], jleft[SK_STITCH_JOINTS];
    int widened;
    sk_stitch s;

    if (out == NULL) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    memset(out, 0, sizeof *out);
    if (in == NULL) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    memset(&w, 0, sizeof w);
    memset(&s, 0, sizeof s);
    memset(jmet, 0, sizeof jmet);
    memset(jheld, 0, sizeof jheld);
    memset(jleft, 0, sizeof jleft);
    s_name(nm, in->name);
    P = in->num_parts;
    out->num_parts = P;
    if (P == 0u) {
        return SA1_OK;
    }
    /* the bounds of the tree */
    if (P > SK_STITCH_PARTS || in->num_nodes == 0u || in->num_nodes > SK_STITCH_NODES) {
        snprintf(why, sizeof why, "%u pieces of %u nodes (at most %u of %u are read)", (unsigned)P, (unsigned)in->num_nodes, (unsigned)SK_STITCH_PARTS,
                 (unsigned)SK_STITCH_NODES);
        return s_solid(ctx, nm, why, out);
    }
    if (in->parent == NULL || in->part_node == NULL || in->rest == NULL || in->pts == NULL || in->np == NULL) {
        return s_solid(ctx, nm, "the description of its tree is incomplete", out);
    }
    for (i = 0; i < in->num_nodes; i++) {
        int32_t d = 0, k = (int32_t)i;
        while (in->parent[k] >= 0) {
            if (in->parent[k] >= (int32_t)in->num_nodes || d >= (int32_t)in->num_nodes) {
                snprintf(why, sizeof why, "node %u's parents leave the tree or loop", (unsigned)i);
                return s_solid(ctx, nm, why, out);
            }
            k = in->parent[k];
            d++;
        }
        depth[i] = d;
    }
    for (i = 0; i < P; i++) {
        if (in->part_node[i] >= in->num_nodes || in->np[i] > SK_STITCH_PART_POINTS || (in->np[i] > 0u && in->pts[i] == NULL)) {
            snprintf(why, sizeof why, "piece %u (node %u, %u points) is not one the parser hands over", (unsigned)i, (unsigned)in->part_node[i],
                     (unsigned)in->np[i]);
            return s_solid(ctx, nm, why, out);
        }
        total += in->np[i];
        if (total > SK_STITCH_POINTS) {
            snprintf(why, sizeof why, "more than %u points in its drawn pieces", (unsigned)SK_STITCH_POINTS);
            return s_solid(ctx, nm, why, out);
        }
    }
    /* which pieces may meet: their nodes at most SK_STITCH_EDGES apart */
    w.nearp = (uint8_t *)sa1_mem_array(ctx, (size_t)P * P, 1u);
    w.base = (uint32_t *)sa1_mem_array(ctx, (size_t)P + 1u, sizeof(uint32_t));
    if (w.nearp == NULL || w.base == NULL) {
        goto oom;
    }
    for (i = 0; i < P; i++) {
        for (j = 0; j < P; j++) {
            uint32_t e = s_edges(in->parent, depth, in->part_node[i], in->part_node[j]);
            w.nearp[(size_t)i * P + j] = (uint8_t)(i != j && e != SK_NONE && e <= (uint32_t)SK_STITCH_EDGES);
        }
        w.base[i + 1u] = w.base[i] + in->np[i];
    }
    /* fix-weld: the bare pieces (points, no triangle: a weighted model's bones), known only from the handed-in triangles */
    if (in->tri != NULL && in->ntri != NULL) {
        w.bare = (uint8_t *)sa1_mem_array(ctx, P, 1u);
        if (w.bare == NULL) {
            goto oom;
        }
        for (i = 0; i < P; i++) {
            w.bare[i] = (uint8_t)(in->np[i] > 0u && in->ntri[i] == 0u);
        }
    }
    /* each point's rest place and cell; a point not finite or far never meets */
    if (total > 0u) {
        w.pt = (sk_pt *)sa1_mem_array(ctx, total, sizeof(sk_pt));
        w.wp = (uint32_t *)sa1_mem_array(ctx, total, sizeof(uint32_t));
        if (w.pt == NULL || w.wp == NULL) {
            goto oom;
        }
    }
    for (i = 0; i < P; i++) {
        const double *m = in->rest[i];
        int ok = s_finite12(m);
        for (j = 0; j < in->np[i]; j++) {
            const uint8_t *q = in->pts[i] + 12u * j;
            double x[3];
            int k, good = ok;
            w.wp[w.base[i] + j] = SK_NONE;
            if (good) {
                s_point(m, (double)sa1_rdf32(q), (double)sa1_rdf32(q + 4), (double)sa1_rdf32(q + 8), x);
                for (k = 0; k < 3; k++) {
                    if (!isfinite(x[k]) || fabs(x[k]) > SK_STITCH_FAR) {
                        good = 0;
                    }
                }
            }
            if (!good) {
                far_left++;
                continue;
            }
            for (k = 0; k < 3; k++) {
                w.pt[n].w[k] = x[k];
                w.pt[n].c[k] = (int64_t)floor(x[k] / SK_STITCH_CELL);
            }
            w.pt[n].piece = i;
            w.pt[n].point = j;
            w.wp[w.base[i] + j] = n;
            n++;
        }
    }
    out->left = far_left;
    if (n > 0u) {
        w.ord = (uint32_t *)sa1_mem_array(ctx, n, sizeof(uint32_t));
        w.tmp = (uint32_t *)sa1_mem_array(ctx, n, sizeof(uint32_t));
        w.uf = (uint32_t *)sa1_mem_array(ctx, n, sizeof(uint32_t));
        w.sz = (uint32_t *)sa1_mem_array(ctx, n, sizeof(uint32_t));
        w.cnt = (uint32_t *)sa1_mem_array(ctx, n, sizeof(uint32_t));
        w.best = (uint32_t *)sa1_mem_array(ctx, n, sizeof(uint32_t));
        w.gid = (uint32_t *)sa1_mem_array(ctx, n, sizeof(uint32_t));
        w.how = (uint8_t *)sa1_mem_array(ctx, n, 1u);
        w.isrim = (uint8_t *)sa1_mem_array(ctx, n, 1u);
        w.g1.p = (sk_gp *)sa1_mem_array(ctx, n, sizeof(sk_gp));
        w.g1.tmp = (sk_gp *)sa1_mem_array(ctx, n, sizeof(sk_gp));
        if (w.ord == NULL || w.tmp == NULL || w.uf == NULL || w.sz == NULL || w.cnt == NULL || w.best == NULL || w.gid == NULL || w.how == NULL ||
            w.isrim == NULL || w.g1.p == NULL || w.g1.tmp == NULL) {
            goto oom;
        }
        w.g1.cap = n;
    }
    for (i = 0; i < n; i++) {
        w.ord[i] = i;
        w.uf[i] = i;
        w.sz[i] = 1u;
        w.best[i] = SK_NONE;
        w.gid[i] = SK_NONE;
    }
    s_sort_cells(w.pt, w.ord, w.tmp, n);
    /* crowded cells */
    for (i = 0; i < n; i = j) {
        const int64_t *c = w.pt[w.ord[i]].c;
        for (j = i + 1u; j < n; j++) {
            const int64_t *d = w.pt[w.ord[j]].c;
            if (d[0] != c[0] || d[1] != c[1] || d[2] != c[2]) {
                break;
            }
        }
        if (j - i > SK_STITCH_WALK) {
            out->cut++;
        }
    }
    /* the exact search (beta 1b's): the 27 cells around each point, as 9 columns of three cells, each found by binary search (again only when a point's
       cell is not the one before's: a mesh's points come in runs). A point whose group has grown past SK_STITCH_GROUP is looked from no more (its group is
       left alone whatever else it meets), so a crowded shape costs little */
    /* fix-weld (GW5): each cell's 9 column starts found once, by one forward sweep over the cells in sorted order (a column's start only moves forward
       as the cells do), and each point reads its cell's: the same positions as beta 1b's binary searches, so the same walks in the same order */
    if (n > 0u) {
        uint32_t q, qe, ncell = 0, cid = 0, at[9];
        for (q = 0; q < n; q = qe) {
            const int64_t *c = w.pt[w.ord[q]].c;
            for (qe = q + 1u; qe < n && w.pt[w.ord[qe]].c[0] == c[0] && w.pt[w.ord[qe]].c[1] == c[1] && w.pt[w.ord[qe]].c[2] == c[2]; qe++) {
            }
            ncell++;
        }
        w.colstart = (uint32_t *)sa1_mem_array(ctx, 9u * (size_t)ncell, sizeof(uint32_t));
        w.cellof = (uint32_t *)sa1_mem_array(ctx, n, sizeof(uint32_t));
        if (w.colstart == NULL || w.cellof == NULL) {
            goto oom;
        }
        memset(at, 0, sizeof at);
        for (q = 0; q < n; q = qe) {
            const int64_t *c = w.pt[w.ord[q]].c;
            int ci;
            for (qe = q + 1u; qe < n && w.pt[w.ord[qe]].c[0] == c[0] && w.pt[w.ord[qe]].c[1] == c[1] && w.pt[w.ord[qe]].c[2] == c[2]; qe++) {
            }
            for (ci = 0; ci < 9; ci++) {
                int64_t tc[3];
                tc[0] = c[0] + (ci / 3) - 1;
                tc[1] = c[1] + (ci % 3) - 1;
                tc[2] = c[2] - 1;
                at[ci] = s_lower_from(w.pt, w.ord, n, at[ci], tc);
                w.colstart[9u * (size_t)cid + (uint32_t)ci] = at[ci];
            }
            for (j = q; j < qe; j++) {
                w.cellof[w.ord[j]] = cid;
            }
            cid++;
        }
    }
    {
        uint32_t col[9];
        for (i = 0; i < n; i++) {
            const sk_pt *pa;
            const uint8_t *nr;
            int ci, big;
            pa = &w.pt[i];
            nr = w.nearp + (size_t)pa->piece * P;
            if (w.sz[s_find(w.uf, i)] > SK_STITCH_GROUP) {
                continue;
            }
            memcpy(col, w.colstart + 9u * (size_t)w.cellof[i], sizeof col);
            big = 0;
            for (ci = 0; ci < 9 && !big; ci++) {
                int64_t c0 = pa->c[0] + (ci / 3) - 1, c1 = pa->c[1] + (ci % 3) - 1, cell = pa->c[2] - 1;
                uint32_t pos = col[ci], walked = 0;
                while (pos < n) {
                    uint32_t b = w.ord[pos];
                    const sk_pt *pb = &w.pt[b];
                    double ex, ey, ez;
                    if (pb->c[0] != c0 || pb->c[1] != c1 || pb->c[2] > pa->c[2] + 1) {
                        break;
                    }
                    if (pb->c[2] != cell) {
                        cell = pb->c[2];
                        walked = 0;
                    }
                    if (walked == SK_STITCH_WALK) {
                        int64_t nc[3];
                        nc[0] = c0;
                        nc[1] = c1;
                        nc[2] = cell + 1;
                        pos = s_lower(w.pt, w.ord, n, nc);
                        continue;
                    }
                    walked++;
                    pos++;
                    if (b == i || pb->piece == pa->piece || !nr[pb->piece]) {
                        continue;
                    }
                    ex = pb->w[0] - pa->w[0];
                    ey = pb->w[1] - pa->w[1];
                    ez = pb->w[2] - pa->w[2];
                    if (ex * ex + ey * ey + ez * ez <= SK_STITCH_TOL * SK_STITCH_TOL) {
                        uint32_t joined = s_union(w.uf, w.sz, i, b);
                        s_tag(&w, i, SK_STITCH_HOW_EXACT);
                        s_tag(&w, b, SK_STITCH_HOW_EXACT);
                        if (joined > SK_STITCH_GROUP) {
                            big = 1;
                            break;
                        }
                    }
                }
            }
        }
    }
    /* ---- 1.0.0-beta1b2: the joints the game welds (rule 2), its own pairs (FW0), near meets (FW1), held rims (FW2) ---- */
    s_joints(ctx, nm, in, &w, &s);
    widened = w.nj > 0u && n > 0u;
    if (widened) {
        w.canon = (uint32_t *)sa1_mem_array(ctx, total, sizeof(uint32_t));
        w.dnext = (uint32_t *)sa1_mem_array(ctx, total, sizeof(uint32_t));
        w.open = (uint8_t *)sa1_mem_array(ctx, total, 1u);
        w.luf = (uint32_t *)sa1_mem_array(ctx, total, sizeof(uint32_t));
        w.lsize = (uint32_t *)sa1_mem_array(ctx, total, sizeof(uint32_t));
        w.lwithin = (uint32_t *)sa1_mem_array(ctx, total, sizeof(uint32_t));
        w.lseen = (uint32_t *)sa1_mem_array(ctx, total, sizeof(uint32_t));
        w.lheld = (uint8_t *)sa1_mem_array(ctx, total, 1u);
        w.lto = (uint16_t *)sa1_mem_array(ctx, total, sizeof(uint16_t));
        w.lbest = (double *)sa1_mem_array(ctx, total, sizeof(double));
        {
            uint32_t maxnp = 0;
            for (i = 0; i < P; i++) {
                maxnp = in->np[i] > maxnp ? in->np[i] : maxnp;
            }
            w.bk = (sk_bk *)sa1_mem_array(ctx, (size_t)maxnp + 1u, sizeof(sk_bk));
            w.bktmp = (sk_bk *)sa1_mem_array(ctx, (size_t)maxnp + 1u, sizeof(sk_bk));
        }
        if (w.canon == NULL || w.dnext == NULL || w.open == NULL || w.luf == NULL || w.lsize == NULL || w.lwithin == NULL || w.lseen == NULL ||
            w.lheld == NULL || w.lto == NULL || w.lbest == NULL || w.bk == NULL || w.bktmp == NULL) {
            goto oom;
        }
        if (!s_open_edges(ctx, nm, in, &w, total, &s)) {
            goto oom;
        }
        /* fix-weld (GW5): the passes' and the rims' arrays as large as what they can hold: the open-edge points (canonical ones for the queries, every
           copy for the rims), the piece pairs for K, never more than SK_STITCH_RIM_MAX rims */
        {
            uint32_t ropen = 0, ncap = s.open_points + 1u;
            for (i = 0; i < total; i++) {
                ropen += w.open[w.canon[i]] != 0u;
            }
            w.rcap = ropen < SK_STITCH_RIM_MAX ? ropen : SK_STITCH_RIM_MAX;
            w.kcap = P * P < SK_STITCH_RIM_MAX ? P * P : SK_STITCH_RIM_MAX;
            w.qa_id = (uint32_t *)sa1_mem_array(ctx, ncap, sizeof(uint32_t));
            w.qa_n = (uint32_t *)sa1_mem_array(ctx, ncap, sizeof(uint32_t));
            w.qa_d = (double *)sa1_mem_array(ctx, ncap, sizeof(double));
            w.qb_id = (uint32_t *)sa1_mem_array(ctx, ncap, sizeof(uint32_t));
            w.qb_n = (uint32_t *)sa1_mem_array(ctx, ncap, sizeof(uint32_t));
            w.qb_d = (double *)sa1_mem_array(ctx, ncap, sizeof(double));
            w.r_pt = (uint32_t *)sa1_mem_array(ctx, (size_t)w.rcap + 1u, sizeof(uint32_t));
            w.r_k = (uint32_t *)sa1_mem_array(ctx, (size_t)w.rcap + 1u, sizeof(uint32_t));
            w.r_to = (uint16_t *)sa1_mem_array(ctx, (size_t)w.rcap + 1u, sizeof(uint16_t));
            w.K = (double (*)[12])sa1_mem_array(ctx, (size_t)w.kcap + 1u, sizeof(double) * 12u);
            w.Kp = (uint16_t (*)[2])sa1_mem_array(ctx, (size_t)w.kcap + 1u, sizeof(uint16_t) * 2u);
            w.g2.p = (sk_gp *)sa1_mem_array(ctx, ncap, sizeof(sk_gp));
            w.g2.tmp = (sk_gp *)sa1_mem_array(ctx, ncap, sizeof(sk_gp));
            if (w.qa_id == NULL || w.qa_n == NULL || w.qa_d == NULL || w.qb_id == NULL || w.qb_n == NULL || w.qb_d == NULL || w.r_pt == NULL ||
                w.r_k == NULL || w.r_to == NULL || w.K == NULL || w.Kp == NULL || w.g2.p == NULL || w.g2.tmp == NULL) {
                goto oom;
            }
            w.g2.cap = ncap;
        }
        /* FW0: the game's own pairs, entry by entry, wherever every pair of the entry fits by index */
        for (i = 0; in->welds != NULL && i < in->num_welds; i++) {
            const sk_stitch_weld *e = &in->welds[i];
            uint32_t ps, pd, k, fits = 1;
            if (e->type < 1u || e->type > 3u || e->pairs == NULL || e->num_pairs == 0u || e->num_pairs > SK_STITCH_PART_POINTS ||
                !s_is_joint(&w, e->src_node, e->dst_node)) {
                continue;
            }
            ps = s_piece_at(in, e->src_node);
            pd = s_piece_at(in, e->dst_node);
            if (ps == SK_NONE || pd == SK_NONE) {
                continue;
            }
            s.game_entries++;
            for (k = 0; k < e->num_pairs && fits; k++) {
                uint32_t a = e->pairs[k][0], b = e->pairs[k][1];
                double tol = (e->base_dist != NULL ? (double)e->base_dist[k] : 0.0) + SK_STITCH_GAME_TOL;
                if (a >= in->np[ps] || b >= in->np[pd] || w.wp[w.base[ps] + a] == SK_NONE || w.wp[w.base[pd] + b] == SK_NONE ||
                    (e->base_dist != NULL && !(e->base_dist[k] >= 0.0f)) ||
                    !(s_dist(w.pt[w.wp[w.base[ps] + a]].w, w.pt[w.wp[w.base[pd] + b]].w) <= tol)) {
                    fits = 0;
                }
            }
            if (!fits) {
                continue;
            }
            for (k = 0; k < e->num_pairs; k++) {
                s_join_dups(&w, w.base[ps] + e->pairs[k][0], w.base[pd] + e->pairs[k][1], SK_STITCH_HOW_GAME);
            }
            s.game_joints++;
        }
        /* FW1: near meets at each joint */
        for (j = 0; j < w.nj; j++) {
            if (s_has_piece(in, w.joint[j][0]) && s_has_piece(in, w.joint[j][1])) {
                s_near_joint(&w, in, w.joint[j][0], w.joint[j][1]);
            }
        }
        /* FW2: held rims at each joint, one direction; then LEFT on the side that was (or would have been) held */
        for (j = 0; j < w.nj; j++) {
            uint32_t a = w.joint[j][0], b = w.joint[j][1], ka, kb, loops, held = 0, bound = 0, lloop = 0, lbound = 0, rloops = 0;
            if (!s_has_piece(in, a) || !s_has_piece(in, b)) {
                s.joints_absent++;
                continue;
            }
            ka = s_pass(&w, in, b, a, w.qa_id, w.qa_d, w.qa_n);
            loops = s_hold_pass(&w, in, w.qa_id, w.qa_d, w.qa_n, ka, &held, &bound, &rloops);
            if (loops == 0u) {
                kb = s_pass(&w, in, a, b, w.qb_id, w.qb_d, w.qb_n);
                loops = s_hold_pass(&w, in, w.qb_id, w.qb_d, w.qb_n, kb, &held, &bound, &rloops);
                jleft[j] = loops > 0u ? s_left_pass(&w, w.qb_id, w.qb_d, kb, &lloop, &lbound, &open_far)
                                      : s_left_pass(&w, w.qa_id, w.qa_d, ka, &lloop, &lbound, &open_far);
            } else {
                jleft[j] = s_left_pass(&w, w.qa_id, w.qa_d, ka, &lloop, &lbound, &open_far);
            }
            s.rim_loops += rloops;
            jheld[j] = held;
            s.open_left += jleft[j];
            s.left_loop += lloop;
            s.left_bound += lbound;
            if (held > 0u) {
                if (s.rim_joins < 16u) {
                    s.rim_join[s.rim_joins][0] = (uint16_t)a;
                    s.rim_join[s.rim_joins][1] = (uint16_t)b;
                    s.rim_join[s.rim_joins][2] = (uint16_t)(held > 0xFFFFu ? 0xFFFFu : held);
                }
                s.rim_joins++;
            }
            (void)bound;
        }
        s.open_far = (float)open_far;
        nrims = w.nr;
    }
    /* the groups: their sizes and sources */
    for (i = 0; i < n; i++) {
        uint32_t r = s_find(w.uf, i);
        w.uf[i] = r;
        w.cnt[r]++;
        if (w.best[r] == SK_NONE || s_src_before(in, depth, w.pt, w.bare, i, w.best[r])) {
            w.best[r] = i;
        }
    }
    for (i = 0; i < n; i++) {
        uint32_t r = w.uf[i];
        if (w.cnt[r] < 2u) {
            continue;
        }
        if (w.cnt[r] > SK_STITCH_GROUP) {
            big_pts++;
            if (r == i) {
                out->big_groups++;
            }
            continue;
        }
        nmem++;
        if (w.pt[i].piece != w.pt[w.best[r]].piece) {
            dst++;
            if (w.how[i] == SK_STITCH_HOW_GAME) {
                s.game_points++;
            } else if (w.how[i] == SK_STITCH_HOW_NEAR) {
                s.near_points++;
            } else {
                s.exact_points++;
            }
            if (w.gid[r] == SK_NONE) {
                w.gid[r] = ng++;
            }
        }
    }
    out->left += big_pts;
    if (dst > SK_STITCH_MAX) {
        sa1_log(ctx, SA1_LOG_WARN, "skin model %s: stitch: %u points would take another piece's place, more than %u: not stitched (its pieces are drawn solid)",
                nm, (unsigned)dst, (unsigned)SK_STITCH_MAX);
        out->refused = SK_STITCH_REFUSED_MAX;
        ng = 0;
        nmem = 0;
        dst = 0;
        nrims = 0;
        s.exact_points = s.game_points = s.near_points = 0;
        for (i = 0; i < n; i++) {
            w.gid[i] = SK_NONE;
        }
    }
    /* the table: each group's source first, then its other points in piece and point order; groups in the order of their first other point */
    if (ng > 0u || nrims > 0u) {
        s.has_nrm = (uint8_t *)sa1_mem_array(ctx, P, 1u);
        s.touched = (uint16_t *)sa1_mem_array(ctx, P, sizeof(uint16_t));
        w.pcnt = (uint32_t *)sa1_mem_array(ctx, P, sizeof(uint32_t));
        if (s.has_nrm == NULL || s.touched == NULL || w.pcnt == NULL) {
            goto oom;
        }
    }
    if (ng > 0u) {
        s.gfirst = (uint32_t *)sa1_mem_array(ctx, (size_t)ng + 1u, sizeof(uint32_t));
        s.mem = (uint16_t(*)[2])sa1_mem_array(ctx, nmem, sizeof s.mem[0]);
        s.mgroup = (uint32_t *)sa1_mem_array(ctx, nmem, sizeof(uint32_t));
        s.pfirst = (uint32_t *)sa1_mem_array(ctx, (size_t)P + 1u, sizeof(uint32_t));
        s.pmem = (uint32_t *)sa1_mem_array(ctx, nmem, sizeof(uint32_t));
        w.fill = (uint32_t *)sa1_mem_array(ctx, ng, sizeof(uint32_t));
        w.jk = (uint32_t *)sa1_mem_array(ctx, (size_t)dst + 1u, sizeof(uint32_t));
        if (s.gfirst == NULL || s.mem == NULL || s.mgroup == NULL || s.pfirst == NULL || s.pmem == NULL || w.fill == NULL || w.jk == NULL) {
            goto oom;
        }
        for (i = 0; i < n; i++) {
            uint32_t g = w.gid[w.uf[i]];
            if (g != SK_NONE) {
                s.gfirst[g + 1u]++;
            }
        }
        for (i = 0; i < ng; i++) {
            s.gfirst[i + 1u] += s.gfirst[i];
        }
        for (i = 0; i < n; i++) {
            uint32_t r = w.uf[i], g = w.gid[r], k;
            if (g == SK_NONE) {
                continue;
            }
            k = (i == w.best[r]) ? s.gfirst[g] : s.gfirst[g] + 1u + w.fill[g]++;
            s.mem[k][0] = (uint16_t)w.pt[i].piece;
            s.mem[k][1] = (uint16_t)w.pt[i].point;
            s.mgroup[k] = g;
        }
        s.ngroups = ng;
        s.nmembers = nmem;
        /* fix-weld: a group whose source is a bare piece's point follows it in both stitch modes (the bone's copy is never drawn: halfway to it would
           leave the drawn point between the bone and its mesh) */
        if (w.bare != NULL) {
            for (i = 0; i < ng && s.gfollow == NULL; i++) {
                if (w.bare[s.mem[s.gfirst[i]][0]]) {
                    s.gfollow = (uint8_t *)sa1_mem_array(ctx, ng, 1u);
                    if (s.gfollow == NULL) {
                        goto oom;
                    }
                }
            }
            for (i = 0; s.gfollow != NULL && i < ng; i++) {
                if (w.bare[s.mem[s.gfirst[i]][0]]) {
                    s.gfollow[i] = 1u;
                    s.follow_groups++;
                    s.follow_points += s.gfirst[i + 1u] - s.gfirst[i] - 1u;
                }
            }
        }
        /* the joins, by (source node, destination node) */
        for (i = 0; i < ng; i++) {
            uint32_t sp = s.mem[s.gfirst[i]][0], k;
            for (k = s.gfirst[i] + 1u; k < s.gfirst[i + 1u]; k++) {
                if (s.mem[k][0] != sp) {
                    w.jk[nj++] = ((uint32_t)in->part_node[sp] << 16) | (uint32_t)in->part_node[s.mem[k][0]];
                }
            }
        }
        s_sort_u32(w.jk, w.tmp, nj);
        for (i = 0; i < nj; i = j) {
            uint32_t k;
            for (j = i + 1u; j < nj && w.jk[j] == w.jk[i]; j++) {
            }
            if (s.joins < 16u) {
                s.join[s.joins][0] = (uint16_t)(w.jk[i] >> 16);
                s.join[s.joins][1] = (uint16_t)(w.jk[i] & 0xFFFFu);
                s.join[s.joins][2] = (uint16_t)(j - i);
            }
            s.joins++;
            for (k = 0; k < w.nj; k++) {
                if (((uint32_t)w.joint[k][0] << 16 | w.joint[k][1]) == w.jk[i] || ((uint32_t)w.joint[k][1] << 16 | w.joint[k][0]) == w.jk[i]) {
                    jmet[k] += j - i;
                }
            }
        }
        s.dst_points = nj;
        /* each piece's members */
        for (i = 0; i < nmem; i++) {
            s.pfirst[s.mem[i][0] + 1u]++;
        }
        for (i = 0; i < P; i++) {
            s.pfirst[i + 1u] += s.pfirst[i];
        }
        for (i = 0; i < nmem; i++) {
            uint32_t pc = s.mem[i][0];
            s.pmem[s.pfirst[pc] + w.pcnt[pc]++] = i;
        }
    }
    /* the rims (FW2): in the order found, each piece's list */
    if (nrims > 0u) {
        s.rim = (uint16_t(*)[2])sa1_mem_array(ctx, nrims, sizeof s.rim[0]);
        s.rim_to = (uint16_t *)sa1_mem_array(ctx, nrims, sizeof(uint16_t));
        s.rim_k = (uint32_t *)sa1_mem_array(ctx, nrims, sizeof(uint32_t));
        s.K = (double (*)[12])sa1_mem_array(ctx, w.nK > 0u ? w.nK : 1u, sizeof(double) * 12u);
        s.rfirst = (uint32_t *)sa1_mem_array(ctx, (size_t)P + 1u, sizeof(uint32_t));
        s.rlist = (uint32_t *)sa1_mem_array(ctx, nrims, sizeof(uint32_t));
        if (s.rim == NULL || s.rim_to == NULL || s.rim_k == NULL || s.K == NULL || s.rfirst == NULL || s.rlist == NULL) {
            goto oom;
        }
        memcpy(s.K, w.K, sizeof(double) * 12u * w.nK);
        s.nK = w.nK;
        for (i = 0; i < nrims; i++) {
            s.rim[i][0] = (uint16_t)w.pt[w.r_pt[i]].piece;
            s.rim[i][1] = (uint16_t)w.pt[w.r_pt[i]].point;
            s.rim_to[i] = w.r_to[i];
            s.rim_k[i] = w.r_k[i];
            s.rfirst[s.rim[i][0] + 1u]++;
        }
        for (i = 0; i < P; i++) {
            s.rfirst[i + 1u] += s.rfirst[i];
            w.pcnt[i] = 0;
        }
        for (i = 0; i < nrims; i++) {
            uint32_t pc = s.rim[i][0];
            s.rlist[s.rfirst[pc] + w.pcnt[pc]++] = i;
        }
        s.nrims = nrims;
        s.num_parts = P;
        if (!s_rim_anchors(ctx, in, &s)) {
            goto oom;
        }
    }
    if (ng > 0u || nrims > 0u) {
        for (i = 0; i < P; i++) {
            int g = ng > 0u && s.pfirst[i + 1u] > s.pfirst[i], r = nrims > 0u && s.rfirst[i + 1u] > s.rfirst[i];
            s.has_nrm[i] = (uint8_t)(in->nrm != NULL && in->nrm[i] != NULL && in->np[i] > 0u);
            if (g || r) {
                s.touched[s.ntouched++] = (uint16_t)i;
                if (in->np[i] > s.scratch_points) {
                    s.scratch_points = in->np[i];
                }
            }
        }
    }
    /* the per-joint read-out (the first 16 joints with a piece on both sides, in the table's order) */
    for (j = 0; j < w.nj && s.njrep < 16u; j++) {
        if (!s_has_piece(in, w.joint[j][0]) || !s_has_piece(in, w.joint[j][1])) {
            continue;
        }
        s.jrep[s.njrep][SK_STITCH_JREP_SRC] = w.joint[j][0];
        s.jrep[s.njrep][SK_STITCH_JREP_DST] = w.joint[j][1];
        s.jrep[s.njrep][SK_STITCH_JREP_MET] = (uint16_t)(jmet[j] > 0xFFFFu ? 0xFFFFu : jmet[j]);
        s.jrep[s.njrep][SK_STITCH_JREP_HELD] = (uint16_t)(out->refused ? 0u : (jheld[j] > 0xFFFFu ? 0xFFFFu : jheld[j]));
        s.jrep[s.njrep][SK_STITCH_JREP_LEFT] = (uint16_t)(jleft[j] > 0xFFFFu ? 0xFFFFu : jleft[j]);
        s.njrep++;
    }
    if (out->refused) {
        s.rim_joins = 0;
        memset(s.rim_join, 0, sizeof s.rim_join);
    }
    /* the margin: the closest two points of two pieces that do not meet, within SK_STITCH_MARGIN (a cell search over the points not left out, each
       cell's walk capped: no comparison budget, 4.7). fix-weld (GW5): the points sorted by their cells of SK_STITCH_MARGIN, and each cell's 9 columns
       (dx, dy) found once by a forward sweep over the cells in sorted order; a column holds the cells dz -1, 0, +1 one after another, each walked up to
       SK_STITCH_WALK points as before (a crowded cell's rest skipped by a binary search), and a column farther from the point than the closest pair found
       so far is not walked (no point there could be closer). The same pairs as walking the 27 cells, without their 27 binary searches a point */
    best2 = SK_STITCH_MARGIN * SK_STITCH_MARGIN;
    w.g1.n = 0;
    w.g1.cell = SK_STITCH_MARGIN;
    for (i = 0; i < n; i++) {
        if (w.cnt[w.uf[i]] <= SK_STITCH_GROUP) {
            s_grid_put(&w.g1, w.pt, i);
        }
    }
    s_grid_done(&w.g1);
    s.margin_cut = w.g1.crowded;
    {
        uint32_t q, qe, at[9];
        const sk_gp *gp = w.g1.p;
        memset(at, 0, sizeof at);
        for (q = 0; q < w.g1.n; q = qe) {
            const int64_t *c = gp[q].c;
            uint32_t col[9], a;
            int ci;
            for (qe = q + 1u; qe < w.g1.n && gp[qe].c[0] == c[0] && gp[qe].c[1] == c[1] && gp[qe].c[2] == c[2]; qe++) {
            }
            for (ci = 0; ci < 9; ci++) {
                int64_t tc[3];
                uint32_t lo = at[ci], hi, step = 1u;
                tc[0] = c[0] + (ci / 3) - 1;
                tc[1] = c[1] + (ci % 3) - 1;
                tc[2] = c[2] - 1;
#define SK_GBELOW(m) ((m)[0] != tc[0] ? (m)[0] < tc[0] : ((m)[1] != tc[1] ? (m)[1] < tc[1] : (m)[2] < tc[2]))
                if (lo < w.g1.n && SK_GBELOW(gp[lo].c)) {
                    while (w.g1.n - lo > step && SK_GBELOW(gp[lo + step].c)) {
                        lo += step;
                        step *= 2u;
                    }
                    hi = w.g1.n - lo > step ? lo + step : w.g1.n;
                    lo++;
                    while (lo < hi) {
                        uint32_t mid = lo + (hi - lo) / 2u;
                        if (SK_GBELOW(gp[mid].c)) {
                            lo = mid + 1u;
                        } else {
                            hi = mid;
                        }
                    }
                }
#undef SK_GBELOW
                at[ci] = lo;
                col[ci] = lo;
            }
            for (a = q; a < qe; a++) {
                const sk_gp *pa = &gp[a];
                uint32_t ga = w.gid[w.uf[pa->id]], pca = w.pt[pa->id].piece;
                double f0[3], f1[3];
                int k, oi;
                for (k = 0; k < 3; k++) {
                    double sl = 1e-9 * (1.0 + fabs(pa->w[k]));
                    f0[k] = pa->w[k] - (double)c[k] * SK_STITCH_MARGIN - sl;
                    f1[k] = (double)(c[k] + 1) * SK_STITCH_MARGIN - pa->w[k] - sl;
                }
                for (oi = 0; oi < 9; oi++) {
                    int cj = oi == 0 ? 4 : (oi <= 4 ? oi - 1 : oi), dx = cj / 3 - 1, dy = cj % 3 - 1;
                    int64_t c0 = c[0] + dx, c1 = c[1] + dy, cell = c[2] - 1;
                    uint32_t pos = col[cj], walked = 0;
                    double bx = dx < 0 ? f0[0] : (dx > 0 ? f1[0] : 0.0), by = dy < 0 ? f0[1] : (dy > 0 ? f1[1] : 0.0), box = 0.0;
                    if (bx > 0.0) {
                        box += bx * bx;
                    }
                    if (by > 0.0) {
                        box += by * by;
                    }
                    if (box > best2) {
                        continue;
                    }
                    while (pos < w.g1.n) {
                        const sk_gp *pb = &gp[pos];
                        double ex, ey, ez, d2;
                        if (pb->c[0] != c0 || pb->c[1] != c1 || pb->c[2] > c[2] + 1) {
                            break;
                        }
                        if (pb->c[2] != cell) {
                            cell = pb->c[2];
                            walked = 0;
                        }
                        if (walked == SK_STITCH_WALK) {
                            int64_t nc[3];
                            nc[0] = c0;
                            nc[1] = c1;
                            nc[2] = cell + 1;
                            pos = s_grid_lower(&w.g1, nc);
                            continue;
                        }
                        walked++;
                        pos++;
                        ex = pb->w[0] - pa->w[0];
                        ey = pb->w[1] - pa->w[1];
                        ez = pb->w[2] - pa->w[2];
                        d2 = ex * ex + ey * ey + ez * ez;
                        if (d2 <= best2 && w.pt[pb->id].piece != pca && !(ga != SK_NONE && ga == w.gid[w.uf[pb->id]])) {
                            best2 = d2;
                            found = 1u;
                        }
                    }
                }
            }
        }
    }
    s.margin = found ? (float)sqrt(best2) : 0.0f;
    if (found && !(s.margin >= FLT_MIN)) {
        s.margin = FLT_MIN;     /* an exact contact of two pieces that do not meet (too far apart in the tree): never 0, which says none */
    }
    /* done: the report's numbers into the table */
    s.num_parts = P;
    s.left = out->left;
    s.cut = out->cut;
    s.big_groups = out->big_groups;
    s.refused = out->refused;
    s_work_free(ctx, &w);
    *out = s;
    out->build_ms = sa1_now_ms() - t0;
    if (out->cut > 0u) {
        sa1_log(ctx, SA1_LOG_WARN, "skin model %s: stitch: %u cells of %g units hold more than %u points: a point there may not find every point it meets", nm,
                (unsigned)out->cut, SK_STITCH_CELL, (unsigned)SK_STITCH_WALK);
    }
    if (out->big_groups > 0u) {
        sa1_log(ctx, SA1_LOG_WARN, "skin model %s: stitch: %u points meet at %u places of more than %u points each: left as they are", nm, (unsigned)big_pts,
                (unsigned)out->big_groups, (unsigned)SK_STITCH_GROUP);
    }
    if (far_left > 0u) {
        sa1_log(ctx, SA1_LOG_WARN, "skin model %s: stitch: %u points are not finite or lie beyond %.0f units at rest: they never meet", nm, (unsigned)far_left,
                SK_STITCH_FAR);
    }
    if (out->left_bound > 0u) {
        sa1_log(ctx, SA1_LOG_WARN, "skin model %s: stitch: %u open-edge points of held loops are not held: past the tree's %u rim points", nm,
                (unsigned)out->left_bound, (unsigned)SK_STITCH_RIM_MAX);
    }
    if (!out->refused) {
        sa1_log(ctx, SA1_LOG_INFO,
                "skin model %s: stitch: %u points met at %u joins (%u exact, %u by the game's own welds, %u within %.2f), %u points of %u open edges held at %u "
                "joins; open edges left near their joint: %u points (the farthest %.4f units); game welds: %u joints (%.2f ms)",
                nm, (unsigned)out->dst_points, (unsigned)out->joins, (unsigned)out->exact_points, (unsigned)out->game_points, (unsigned)out->near_points,
                SK_STITCH_NEAR, (unsigned)out->nrims, (unsigned)out->rim_loops, (unsigned)out->rim_joins, (unsigned)out->open_left, (double)out->open_far,
                (unsigned)out->game_joints, out->build_ms);
    }
    if (out->njrep > 0u) {
        char txt[1400];
        size_t o = 0;
        for (i = 0; i < out->njrep && o + 80u < sizeof txt; i++) {
            int k = snprintf(txt + o, sizeof txt - o, "%s%s %u>%u: met %u, held %u, left %u", i ? "; " : "", s_joint_word(out->jrep[i][0], out->jrep[i][1]),
                             (unsigned)out->jrep[i][0], (unsigned)out->jrep[i][1], (unsigned)out->jrep[i][SK_STITCH_JREP_MET],
                             (unsigned)out->jrep[i][SK_STITCH_JREP_HELD], (unsigned)out->jrep[i][SK_STITCH_JREP_LEFT]);
            if (k < 0) {
                break;
            }
            o += (size_t)k < sizeof txt - o ? (size_t)k : sizeof txt - o - 1u;
        }
        sa1_log(ctx, SA1_LOG_INFO, "skin model %s: stitch joints: %s", nm, txt);
    }
    return SA1_OK;
oom:
    s_work_free(ctx, &w);
    sk_stitch_free(ctx, &s);
    memset(out, 0, sizeof *out);
    return SA1_ERR_OUT_OF_MEMORY;
}

/* ---- the triangles of a model (sk_stitch_in.tri) -------------------------------------------------------------------------------------------------- */
sa1_status sk_stitch_tris(const sa1_context *ctx, const uint8_t *(*reader)(void *user, uint32_t g, uint32_t n), void *user, uint32_t model, uint32_t np,
                          uint32_t **tri, uint32_t *ntri)
{
    const uint8_t *mp, *ms;
    uint32_t nms, m, maxtri = 0, t = 0, pass;
    uint32_t *out = NULL;
    if (tri == NULL || ntri == NULL) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    *tri = NULL;
    *ntri = 0;
    if (reader == NULL || model == 0u) {
        return SA1_OK;
    }
    mp = reader(user, model, 0x28u);
    if (mp == NULL) {
        return SA1_ERR_BAD_FORMAT;
    }
    nms = sa1_rd16(mp + 20);
    if (nms == 0u || sa1_rd32(mp + 12) == 0u) {
        return SA1_OK;
    }
    ms = reader(user, sa1_rd32(mp + 12), 0x18u * nms);
    if (ms == NULL) {
        return SA1_ERR_BAD_FORMAT;
    }
    /* pass 0 counts, pass 1 writes */
    for (pass = 0; pass < 2u; pass++) {
        for (m = 0; m < nms; m++) {
            const uint8_t *e = ms + 0x18u * m, *s;
            uint32_t tm = sa1_rd16(e), nmesh = sa1_rd16(e + 2), polys = sa1_rd32(e + 4), ptype = tm >> 14, pos = 0, ncorn = 0, i, j;
            if (nmesh == 0u) {
                continue;
            }
            if (ptype < 2u) {
                ncorn = nmesh * (ptype == 0u ? 3u : 4u);
                s = reader(user, polys, 2u * ncorn);
                if (s == NULL) {
                    sa1_mem_free(ctx, out);
                    return SA1_ERR_BAD_FORMAT;
                }
                if (pass == 0u) {
                    maxtri += ptype == 0u ? nmesh : 2u * nmesh;
                    continue;
                }
                for (i = 0; i < nmesh; i++) {
                    uint32_t k0 = 2u * (ptype == 0u ? 3u : 4u) * i, c[4];
                    for (j = 0; j < (ptype == 0u ? 3u : 4u); j++) {
                        c[j] = sa1_rd16(s + k0 + 2u * j);
                        if (c[j] >= np) {
                            sa1_mem_free(ctx, out);
                            return SA1_ERR_BAD_FORMAT;
                        }
                    }
                    if (t < maxtri) {
                        out[3u * t] = c[0]; out[3u * t + 1u] = c[1]; out[3u * t + 2u] = c[2];
                        t++;
                    }
                    if (ptype == 1u && t < maxtri) {
                        out[3u * t] = c[2]; out[3u * t + 1u] = c[1]; out[3u * t + 2u] = c[3];
                        t++;
                    }
                }
                continue;
            }
            /* strips / N-gons: u16 header (count | 0x8000 reversed), then the count indices */
            for (i = 0; i < nmesh; i++) {
                const uint8_t *h = reader(user, polys + pos, 2u);
                uint32_t cn;
                if (h == NULL) {
                    sa1_mem_free(ctx, out);
                    return SA1_ERR_BAD_FORMAT;
                }
                cn = sa1_rd16(h) & 0x7FFFu;
                pos += 2u + 2u * cn;
                ncorn += cn;
                if (ncorn > SA1_MAX_CORNERS) {
                    sa1_mem_free(ctx, out);
                    return SA1_ERR_LIMIT;
                }
                if (pass == 0u && cn >= 3u) {
                    maxtri += cn - 2u;
                }
            }
            if (pass == 0u) {
                continue;
            }
            s = reader(user, polys, pos);
            if (s == NULL) {
                sa1_mem_free(ctx, out);
                return SA1_ERR_BAD_FORMAT;
            }
            pos = 0;
            for (i = 0; i < nmesh; i++) {
                uint32_t hdr = sa1_rd16(s + pos), cn = hdr & 0x7FFFu, rev = (hdr >> 15) & 1u, k0 = pos + 2u;
                pos += 2u + 2u * cn;
                for (j = 0; j < cn; j++) {
                    if (sa1_rd16(s + k0 + 2u * j) >= np) {
                        sa1_mem_free(ctx, out);
                        return SA1_ERR_BAD_FORMAT;
                    }
                }
                for (j = 0; j + 2u < cn; j++) {
                    uint32_t a = sa1_rd16(s + k0 + 2u * j), b = sa1_rd16(s + k0 + 2u * (j + 1u)), c = sa1_rd16(s + k0 + 2u * (j + 2u));
                    if ((j & 1u) ^ rev) {
                        uint32_t x = a;
                        a = b;
                        b = x;
                    }
                    if (a != b && b != c && a != c && t < maxtri) {
                        out[3u * t] = a; out[3u * t + 1u] = b; out[3u * t + 2u] = c;
                        t++;
                    }
                }
            }
        }
        if (pass == 0u) {
            if (maxtri == 0u) {
                return SA1_OK;
            }
            if (maxtri > SK_STITCH_TRIS) {
                return SA1_ERR_LIMIT;
            }
            out = (uint32_t *)sa1_mem_array(ctx, 3u * (size_t)maxtri, sizeof(uint32_t));
            if (out == NULL) {
                return SA1_ERR_OUT_OF_MEMORY;
            }
        }
    }
    if (t == 0u) {
        sa1_mem_free(ctx, out);
        return SA1_OK;
    }
    *tri = out;
    *ntri = t;
    return SA1_OK;
}

/* ---- each pair (the wearer's scratch) and the seal ------------------------------------------------------------------------------------------------ */
/* 1: every piece of group g is drawn this pair */
static int s_group_drawn(const sk_stitch *s, uint32_t g, const uint8_t *drawn)
{
    uint32_t k;
    if (drawn == NULL) {
        return 1;
    }
    for (k = s->gfirst[g]; k < s->gfirst[g + 1u]; k++) {
        if (!drawn[s->mem[k][0]]) {
            return 0;
        }
    }
    return 1;
}

int sk_stitch_piece_ex(const sk_stitch *s, const sk_stitch_in *in, uint32_t part, const double (*D)[12], const uint8_t *drawn, uint32_t flags,
                       uint8_t *pts, uint8_t *nrm, sk_stitch_stats *st)
{
    const uint8_t *own, *own_n;
    double inv[9];
    uint32_t np, k;
    int wrote = 0, copied = 0, normals, half = (flags & SK_STITCH_F_HALF) != 0u, has_g, has_r;
    if (s == NULL || in == NULL || D == NULL || pts == NULL || s->refused || part >= s->num_parts || in->num_parts != s->num_parts || in->pts == NULL ||
        in->np == NULL || (drawn != NULL && !drawn[part])) {
        return 0;
    }
    has_g = s->ngroups != 0u && s->pfirst != NULL && s->pfirst[part] != s->pfirst[part + 1u];
    has_r = s->nrims != 0u && s->rfirst != NULL && s->rfirst[part] != s->rfirst[part + 1u];
    if (has_r && (flags & SK_STITCH_F_NO_RIMS)) {
        if (st != NULL) {
            st->rims_free += s->rfirst[part + 1u] - s->rfirst[part];
        }
        has_r = 0;
    }
    if (!has_g && !has_r) {
        return 0;
    }
    np = in->np[part];
    own = in->pts[part];
    own_n = (in->nrm != NULL) ? in->nrm[part] : NULL;
    normals = own_n != NULL && nrm != NULL;
    if (own == NULL || !s_inv3(D[part], inv)) {
        return 0;
    }
    for (k = has_g ? s->pfirst[part] : 0u; has_g && k < s->pfirst[part + 1u]; k++) {
        uint32_t mi = s->pmem[k], g = s->mgroup[mi], first = s->gfirst[g], last = s->gfirst[g + 1u], pt = s->mem[mi][1], src = s->mem[first][0], m;
        double wpt[3], wn[3], cur[3], loc[3], d[3], l;
        int have_n = 0, ok = 1;
        if (pt >= np || !s_group_drawn(s, g, drawn)) {
            continue;
        }
        if (!half || (s->gfollow != NULL && s->gfollow[g])) {
            const uint8_t *q;
            uint32_t sp = s->mem[first][1];
            /* type 2: the source's own piece keeps its points */
            if (src == part || sp >= in->np[src] || in->pts[src] == NULL || !s_finite12(D[src])) {
                continue;
            }
            q = in->pts[src] + 12u * sp;
            s_point(D[src], (double)sa1_rdf32(q), (double)sa1_rdf32(q + 4), (double)sa1_rdf32(q + 8), wpt);
            if (in->nrm != NULL && in->nrm[src] != NULL) {
                const uint8_t *r = in->nrm[src] + 12u * sp;
                s_dir(D[src], (double)sa1_rdf32(r), (double)sa1_rdf32(r + 4), (double)sa1_rdf32(r + 8), wn);
                have_n = 1;
            }
        } else {
            /* type 1: every point of the group on the average, the normals on their normalised sum */
            double c = 0.0;
            wpt[0] = wpt[1] = wpt[2] = 0.0;
            wn[0] = wn[1] = wn[2] = 0.0;
            for (m = first; m < last && ok; m++) {
                uint32_t pc = s->mem[m][0], pp = s->mem[m][1];
                const uint8_t *q;
                double x[3];
                if (pp >= in->np[pc] || in->pts[pc] == NULL || !s_finite12(D[pc])) {
                    ok = 0;
                    break;
                }
                q = in->pts[pc] + 12u * pp;
                s_point(D[pc], (double)sa1_rdf32(q), (double)sa1_rdf32(q + 4), (double)sa1_rdf32(q + 8), x);
                wpt[0] += x[0];
                wpt[1] += x[1];
                wpt[2] += x[2];
                c += 1.0;
                if (in->nrm != NULL && in->nrm[pc] != NULL) {
                    const uint8_t *r = in->nrm[pc] + 12u * pp;
                    double y[3];
                    s_dir(D[pc], (double)sa1_rdf32(r), (double)sa1_rdf32(r + 4), (double)sa1_rdf32(r + 8), y);
                    l = sqrt(y[0] * y[0] + y[1] * y[1] + y[2] * y[2]);
                    if (l > 1e-20 && isfinite(l)) {
                        wn[0] += y[0] / l;
                        wn[1] += y[1] / l;
                        wn[2] += y[2] / l;
                        have_n = 1;
                    }
                }
            }
            if (!ok || c < 1.0) {
                continue;
            }
            wpt[0] /= c;
            wpt[1] /= c;
            wpt[2] /= c;
            l = sqrt(wn[0] * wn[0] + wn[1] * wn[1] + wn[2] * wn[2]);
            if (have_n && l > 1e-20 && isfinite(l)) {
                wn[0] /= l;
                wn[1] /= l;
                wn[2] /= l;
            } else {
                have_n = 0;
            }
        }
        if (!isfinite(wpt[0]) || !isfinite(wpt[1]) || !isfinite(wpt[2])) {
            continue;
        }
        if (!copied) {
            memcpy(pts, own, (size_t)np * 12u);
            if (normals) {
                memcpy(nrm, own_n, (size_t)np * 12u);
            }
            copied = 1;
        }
        /* back into the piece's own frame: inv(D_part) * (w - t) */
        d[0] = wpt[0] - D[part][3];
        d[1] = wpt[1] - D[part][7];
        d[2] = wpt[2] - D[part][11];
        loc[0] = inv[0] * d[0] + inv[1] * d[1] + inv[2] * d[2];
        loc[1] = inv[3] * d[0] + inv[4] * d[1] + inv[5] * d[2];
        loc[2] = inv[6] * d[0] + inv[7] * d[1] + inv[8] * d[2];
        if (st != NULL) {
            const uint8_t *q = own + 12u * pt;
            double e;
            s_point(D[part], (double)sa1_rdf32(q), (double)sa1_rdf32(q + 4), (double)sa1_rdf32(q + 8), cur);
            e = s_dist(cur, wpt);
            if (e > st->largest) {
                st->largest = e;
            }
            st->moved++;
        }
        s_wf32(pts + 12u * pt, (float)loc[0]);
        s_wf32(pts + 12u * pt + 4u, (float)loc[1]);
        s_wf32(pts + 12u * pt + 8u, (float)loc[2]);
        if (normals && have_n) {
            double ln[3];
            ln[0] = inv[0] * wn[0] + inv[1] * wn[1] + inv[2] * wn[2];
            ln[1] = inv[3] * wn[0] + inv[4] * wn[1] + inv[5] * wn[2];
            ln[2] = inv[6] * wn[0] + inv[7] * wn[1] + inv[8] * wn[2];
            if (isfinite(ln[0]) && isfinite(ln[1]) && isfinite(ln[2])) {
                s_wf32(nrm + 12u * pt, (float)ln[0]);
                s_wf32(nrm + 12u * pt + 4u, (float)ln[1]);
                s_wf32(nrm + 12u * pt + 8u, (float)ln[2]);
            }
        }
        wrote = 1;
    }
    /* the rims (FW2): M p with M = inv(D_own) * D_to * K, blended by the distance between the held place and the point's own place */
    for (k = has_r ? s->rfirst[part] : 0u; has_r && k < s->rfirst[part + 1u]; k++) {
        uint32_t r = s->rlist[k], to = s->rim_to[r], pt = s->rim[r][1];
        const double *K = s->K[s->rim_k[r]];
        const uint8_t *q;
        double kp[3], h[3], o[3], t[3], d[3], loc[3], e, wgt;
        if (pt >= np || to >= s->num_parts || (drawn != NULL && !drawn[to]) || !s_finite12(D[to])) {
            if (st != NULL) {
                st->rims_free++;
            }
            continue;
        }
        q = own + 12u * pt;
        s_point(K, (double)sa1_rdf32(q), (double)sa1_rdf32(q + 4), (double)sa1_rdf32(q + 8), kp);
        s_point(D[to], kp[0], kp[1], kp[2], h);
        s_point(D[part], (double)sa1_rdf32(q), (double)sa1_rdf32(q + 4), (double)sa1_rdf32(q + 8), o);
        e = s_dist(h, o);
        wgt = s_hold(e);
        if (!(wgt > 0.0) || !isfinite(e)) {
            if (st != NULL) {
                st->rims_free++;
            }
            continue;
        }
        t[0] = o[0] + wgt * (h[0] - o[0]);
        t[1] = o[1] + wgt * (h[1] - o[1]);
        t[2] = o[2] + wgt * (h[2] - o[2]);
        if (!copied) {
            memcpy(pts, own, (size_t)np * 12u);
            if (normals) {
                memcpy(nrm, own_n, (size_t)np * 12u);
            }
            copied = 1;
        }
        d[0] = t[0] - D[part][3];
        d[1] = t[1] - D[part][7];
        d[2] = t[2] - D[part][11];
        loc[0] = inv[0] * d[0] + inv[1] * d[1] + inv[2] * d[2];
        loc[1] = inv[3] * d[0] + inv[4] * d[1] + inv[5] * d[2];
        loc[2] = inv[6] * d[0] + inv[7] * d[1] + inv[8] * d[2];
        s_wf32(pts + 12u * pt, (float)loc[0]);
        s_wf32(pts + 12u * pt + 4u, (float)loc[1]);
        s_wf32(pts + 12u * pt + 8u, (float)loc[2]);
        if (normals) {
            const uint8_t *nn = own_n + 12u * pt;
            double kn[3], hn[3], on[3], tn[3], ln[3];
            s_dir(K, (double)sa1_rdf32(nn), (double)sa1_rdf32(nn + 4), (double)sa1_rdf32(nn + 8), kn);
            s_dir(D[to], kn[0], kn[1], kn[2], hn);
            s_dir(D[part], (double)sa1_rdf32(nn), (double)sa1_rdf32(nn + 4), (double)sa1_rdf32(nn + 8), on);
            tn[0] = on[0] + wgt * (hn[0] - on[0]);
            tn[1] = on[1] + wgt * (hn[1] - on[1]);
            tn[2] = on[2] + wgt * (hn[2] - on[2]);
            ln[0] = inv[0] * tn[0] + inv[1] * tn[1] + inv[2] * tn[2];
            ln[1] = inv[3] * tn[0] + inv[4] * tn[1] + inv[5] * tn[2];
            ln[2] = inv[6] * tn[0] + inv[7] * tn[1] + inv[8] * tn[2];
            if (isfinite(ln[0]) && isfinite(ln[1]) && isfinite(ln[2])) {
                s_wf32(nrm + 12u * pt, (float)ln[0]);
                s_wf32(nrm + 12u * pt + 4u, (float)ln[1]);
                s_wf32(nrm + 12u * pt + 8u, (float)ln[2]);
            }
        }
        if (st != NULL) {
            st->rims++;
            if (wgt < 1.0) {
                st->rims_eased++;
            }
            if (wgt * e > st->rim_largest) {
                st->rim_largest = wgt * e;
            }
            if ((1.0 - wgt) * e > st->rim_gap) {
                st->rim_gap = (1.0 - wgt) * e;
            }
        }
        wrote = 1;
    }
    return wrote;
}

int sk_stitch_piece(const sk_stitch *s, const sk_stitch_in *in, uint32_t part, const double (*D)[12], const uint8_t *drawn, uint32_t flags,
                    uint8_t *pts, uint8_t *nrm, double *largest)
{
    sk_stitch_stats st;
    int r;
    memset(&st, 0, sizeof st);
    r = sk_stitch_piece_ex(s, in, part, D, drawn, flags, pts, nrm, largest != NULL ? &st : NULL);
    if (largest != NULL) {
        if (st.largest > *largest) {
            *largest = st.largest;
        }
        if (st.rim_largest > *largest) {
            *largest = st.rim_largest;
        }
    }
    return r;
}

uint32_t sk_stitch_seal(const sk_stitch *s, uint32_t flags, const uint32_t *v0, uint32_t nv, float *pos, float *nrm)
{
    uint32_t g, k, sealed = 0;
    int half = (flags & SK_STITCH_F_HALF) != 0u;
    if (s == NULL || v0 == NULL || pos == NULL || s->refused || s->ngroups == 0u) {
        return 0;
    }
    for (g = 0; g < s->ngroups; g++) {
        uint32_t first = s->gfirst[g], last = s->gfirst[g + 1u], rp = s->mem[first][0], rv, ok = 1;
        for (k = first; k < last; k++) {
            uint32_t pc = s->mem[k][0], b = v0[pc];
            if (b == SK_STITCH_NOT_DRAWN || b >= nv || (uint32_t)s->mem[k][1] >= nv - b) {
                ok = 0;
                break;
            }
        }
        if (!ok) {
            continue;
        }
        rv = v0[rp] + s->mem[first][1];
        for (k = first + 1u; k < last; k++) {
            uint32_t pc = s->mem[k][0], v = v0[pc] + s->mem[k][1];
            if ((!half || (s->gfollow != NULL && s->gfollow[g])) && pc == rp) {
                continue;
            }
            pos[3u * v] = pos[3u * rv];
            pos[3u * v + 1u] = pos[3u * rv + 1u];
            pos[3u * v + 2u] = pos[3u * rv + 2u];
            if (nrm != NULL && s->has_nrm[pc] && s->has_nrm[rp]) {
                nrm[3u * v] = nrm[3u * rv];
                nrm[3u * v + 1u] = nrm[3u * rv + 1u];
                nrm[3u * v + 2u] = nrm[3u * rv + 2u];
            }
            sealed++;
        }
    }
    return sealed;
}

/* the place of weights b among the drawn anchors of piece p (first vertex bp): 0 when an anchor is past the buffer or not finite */
static int s_anchor_place(const sk_stitch *s, uint32_t p, uint32_t bp, uint32_t nv, const float *pos, const double b[4], double axis_sign, double o[3])
{
    uint32_t k, c;
    for (k = 0; k < 4u; k++) {
        if (s->anchor[p][k] >= nv - bp) {
            return 0;
        }
    }
    if (s->anchor_ok[p] <= 2u) {
        o[0] = o[1] = o[2] = 0.0;
        for (k = 0; k < 4u; k++) {
            for (c = 0; c < 3u; c++) {
                o[c] += b[k] * (double)pos[3u * (bp + s->anchor[p][k]) + c];
            }
        }
    } else {
        /* a flat set: the frame's triangle, its plane's normal (E1 x E2) / scale on the side the rest's determinant and the host's axes give */
        double P0[3], E1[3], E2[3], E3[3], l, sc;
        for (c = 0; c < 3u; c++) {
            P0[c] = pos[3u * (bp + s->anchor[p][0]) + c];
            E1[c] = (double)pos[3u * (bp + s->anchor[p][1]) + c] - P0[c];
            E2[c] = (double)pos[3u * (bp + s->anchor[p][2]) + c] - P0[c];
        }
        l = sqrt(E1[0] * E1[0] + E1[1] * E1[1] + E1[2] * E1[2]);
        if (!(l > 0.0) || !(s->anchor_len[p] > 0.0)) {
            return 0;
        }
        sc = (double)s->anchor_sign[p] * axis_sign * s->anchor_len[p] / l;
        E3[0] = (E1[1] * E2[2] - E1[2] * E2[1]) * sc;
        E3[1] = (E1[2] * E2[0] - E1[0] * E2[2]) * sc;
        E3[2] = (E1[0] * E2[1] - E1[1] * E2[0]) * sc;
        for (c = 0; c < 3u; c++) {
            o[c] = P0[c] + b[1] * E1[c] + b[2] * E2[c] + b[3] * E3[c];
        }
    }
    return isfinite(o[0]) && isfinite(o[1]) && isfinite(o[2]);
}

uint32_t sk_stitch_rims_frame(const sa1_context *ctx, const sk_stitch *s, uint32_t flags, const uint32_t *v0, uint32_t nv, float *pos)
{
    uint32_t r, wrote = 0;
    double scale = 1.0;
    if (s == NULL || v0 == NULL || pos == NULL || s->refused || s->nrims == 0u || s->anchor_ok == NULL || (flags & SK_STITCH_F_NO_RIMS)) {
        return 0;
    }
    double axis_sign = 1.0;
    if (ctx != NULL && ctx->coords.scale > 0.0f) {
        const float *a = ctx->coords.axis;
        scale = (double)ctx->coords.scale;
        axis_sign = (double)a[0] * ((double)a[4] * a[8] - (double)a[5] * a[7]) - (double)a[1] * ((double)a[3] * a[8] - (double)a[5] * a[6]) +
                    (double)a[2] * ((double)a[3] * a[7] - (double)a[4] * a[6]) < 0.0 ? -1.0 : 1.0;
    }
    for (r = 0; r < s->nrims; r++) {
        uint32_t own = s->rim[r][0], to = s->rim_to[r], pt = s->rim[r][1], bo = v0[own], bt = v0[to], c;
        double h[3] = { 0.0, 0.0, 0.0 }, o[3] = { 0.0, 0.0, 0.0 }, e, wgt;
        int ok = 1, own_ok, half = (flags & SK_STITCH_F_HALF) != 0u;
        /* the piece it is held to: its anchors must stay rigid in this mode (a met group's source moves halfway) */
        if (!s->anchor_ok[to] || (half && !(s->anchor_ok[to] & 1u)) || bo == SK_STITCH_NOT_DRAWN || bt == SK_STITCH_NOT_DRAWN || bo >= nv || bt >= nv ||
            pt >= nv - bo || (s->rim_beta[r][0] == 0.0 && s->rim_beta[r][1] == 0.0 && s->rim_beta[r][2] == 0.0 && s->rim_beta[r][3] == 0.0)) {
            continue;
        }
        own_ok = s->anchor_ok[own] && !(half && !(s->anchor_ok[own] & 1u)) &&
                 !(s->rim_gamma[r][0] == 0.0 && s->rim_gamma[r][1] == 0.0 && s->rim_gamma[r][2] == 0.0 && s->rim_gamma[r][3] == 0.0);
        ok = s_anchor_place(s, to, bt, nv, pos, s->rim_beta[r], axis_sign, h);
        if (ok && own_ok) {
            ok = s_anchor_place(s, own, bo, nv, pos, s->rim_gamma[r], axis_sign, o);
        } else if (ok) {
            /* fix-weld: its own piece has no anchors rigid in this mode (a small piece whose points are nearly all welded): its own place is taken as
               the frame draws the rim point (the lerp of its held places), so a rim held at both pairs is held here unless the frame tore it past
               SK_STITCH_RIM_PULL from there */
            o[0] = pos[3u * (bo + pt)];
            o[1] = pos[3u * (bo + pt) + 1u];
            o[2] = pos[3u * (bo + pt) + 2u];
            ok = isfinite(o[0]) && isfinite(o[1]) && isfinite(o[2]);
        }
        if (!ok) {
            continue;
        }
        e = s_dist(h, o) / scale;
        wgt = s_hold(e);
        if (!(wgt > 0.0)) {
            continue;
        }
        for (c = 0; c < 3u; c++) {
            pos[3u * (bo + pt) + c] = (float)(o[c] + wgt * (h[c] - o[c]));
        }
        wrote++;
    }
    return wrote;
}

void sk_stitch_say_pair_ex(const sa1_context *ctx, const char *ident, const sk_stitch *s, uint32_t flags, uint32_t points, uint32_t rims, double largest)
{
    if (s == NULL) {
        return;
    }
    sa1_log(ctx, SA1_LOG_INFO, "skin %s: stitched this pair: %u points at %u joins (type %d), %u rim points held, sealed in the buffer; the largest move %.4f units",
            ident != NULL ? ident : "?", (unsigned)points, (unsigned)s->joins, (flags & SK_STITCH_F_HALF) ? 1 : 2, (unsigned)rims, largest);
}

void sk_stitch_say_pair(const sa1_context *ctx, const char *ident, const sk_stitch *s, uint32_t flags, uint32_t points, double largest)
{
    if (s == NULL) {
        return;
    }
    sk_stitch_say_pair_ex(ctx, ident, s, flags, points, (flags & SK_STITCH_F_NO_RIMS) ? 0u : s->nrims, largest);
}

void sk_stitch_say_frames(const sa1_context *ctx, const char *ident, uint32_t points)
{
    sa1_log(ctx, SA1_LOG_INFO, "skin %s: the 60 Hz frames between two pairs: %u met points sealed", ident != NULL ? ident : "?", (unsigned)points);
}

void sk_stitch_say_frames_ex(const sa1_context *ctx, const char *ident, uint32_t points, const char *tail)
{
    if (tail == NULL || tail[0] == '\0') {
        sk_stitch_say_frames(ctx, ident, points);
        return;
    }
    sa1_log(ctx, SA1_LOG_INFO, "skin %s: the 60 Hz frames between two pairs: %u met points sealed; %s", ident != NULL ? ident : "?", (unsigned)points, tail);
}
