/*
 * sa1_pose_edit.c - the pose edit layer (SA1_API_POSE_EDIT 1, 1.0.0-beta2 lane b2-pose; sadc docs/research/gsa1_100_photo.md 4.14,
 * 6.9, 8.1, 10 PE1-PE7 with the review's RY.8). HOST DEVIATION D-P1, RENDER ONLY: see sa1_pose_edit.h and libsa1.h "pose edits".
 *
 * THE START (sa1_character_pose_begin): the render output at alpha 1 (the last pair as the game drew it, or the CPU pose of a
 * puppet / a hidden pair), copied. Each drawn model is matched to its node of the body's tree by its model's address (the
 * capture's node_model, sa1_pose_node_of_model), a worn disc skin's parts to Sonic's mesh node they follow (sa1k_part_mesh).
 * Relaunch 2026-12-06 (MEASURED, pose_edit_test PE4's root turn): a model the charset does not hold is looked up in the body's
 * tree as the world holds it (pe_live_tree: the models the game swaps into its copy - a head's morph copy, Tails' bent tails -
 * are their node's own; the models of an object it links in ride on the nearest node above them), then a model drawn on exactly
 * one node's frame by other code (E-102's arm parts) rides on that node (pe_ride_frames). A model that rides moves with its node
 * and gives it no frame. Repair fix-b2-pose 2026-12-13 (MEASURED, the verifier's sweep and PE8): the tree as the world holds it
 * is taken when its links reach the body's nodes, whatever models they hold (Knuckles' second body in his action 12); the
 * models still on no node - pieces a display draws on a node's frame after the body (E-102's head piece, his aiming arm, the
 * Jet Booster, Amy's Warrior Feather), parts linked in only around the draw (the shown Laser Blaster) - ride on the node their
 * draw names (pe_place_foreign); a pair that drew nothing of the body (a spin ball) rides on the root. Fourth relaunch
 * 2026-12-13 (MEASURED by the second verifier, research/b2/v2-b2-pose, and research/b2/b2-pose/relaunch3): the world's tree is
 * walked beside the charset's own, so an object the game links in the place of a node its copy no longer holds (an upgrade's
 * part: Sonic's ring and shoes, Tails' shoes, E-102's shown blaster; the face's EV head in the head's place) is that node's:
 * its models move with the node and give it its frame when no model of the node's own did (the pivot the game turned the part
 * about). E-102's head piece and Jet Booster ride on the nodes his display names (pe_pieces: at his first drawn pair their
 * matrices are not computed yet, so no frame rule can find them). Second repair fix-b2-pose 2026-12-13 (MEASURED by v-b2-pose
 * r4: with every upgrade's model shown a turn of E-102's node 37 swung his shown blaster's part about a point 1.0 unit from the
 * one the game turns it about): an object the game links in a node's place only around the draw (that blaster) is found by its
 * draw (pe_place_foreign (0')) and is that node's as one found in the world's tree is; and a part the world's tree holds in a
 * node's place with as many points as the node's model is in the weld pass's view (Sonic's ring: the points the game's welds
 * move follow a turn as they do).
 * FRAMES (host space, 3x4): a node that drew a model has the frame it was drawn with; another node takes its parent's frame times
 * its local transform in the CPU pose of the same object, motion and frame (sa1pe_cpu_pose: the pose hidden pairs show); a root
 * that drew nothing is put where its first drawn descendant says; with nothing drawn at all (a skin's figure) the CPU frames
 * are moved by the drawn root against the CPU root, and a skin part's node takes the part's own origin, so a flown or remapped
 * row turns about the figure's own joints (RY.8: s_flown's output, by the same parts table).
 * A TURN is a unit quaternion per node, in the host axes of the picture posing began from: node i's delta D(i) = D(parent) *
 * [the turn about the node's origin as drawn], so the turn rides on the parent's. Every point of a model of node i is D(i) of its
 * drawn point (its normal D(i)'s rotation of the drawn one); then the body's weld list again (sa1_pose_welds_apply, types 1-3)
 * on the nodes that moved. Effects, game objects, the blob shadow and fading copies (their draws' flags) stay as drawn, as do
 * sprites and lines. A point that did not move is the drawn output's, bit for bit (PE1, PE3).
 * MIRROR PAIRS from the bind pose of the body object: node origins reflected through the middle plane (the one that takes the
 * right hand's attach point, weld type 4, onto the left's, type 5; else the feet's, 6 and 7; else the model's x = 0 or z = 0,
 * whichever pairs more nodes) within 0.5 units of another node at the same depth; on the plane a node pairs with itself.
 * THE WRITER (sa1_character_pose_motion, 6.9): the edited pose as a version-2 .saanim, the node's local turn as drawn with the
 * edit on it in its own angle order (65,536 to a turn), two keys per list.
 */
#include "sa1_pose_edit.h"
#include "sa1_skin.h"
#include "sa1_skin_file.h"    /* sa1k_test_file: a custom skin from files (refused in this version) */

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define PE_MAX   128u                       /* SA1_POSE_EDIT_MAX_NODES */
#define PE_PI    3.14159265358979323846
#define PE_NONE  0xFFFFFFFFu

struct sa1pe_layer {
    sa1_character_id id;
    const sa1_charset *cs;                  /* the kind's (stable while the disc is loaded: every character goes with it) */
    int32_t kind, object, skin;
    uint32_t nn;                            /* nodes of the body object */
    int32_t parent[PE_MAX], mirror[PE_MAX], depth[PE_MAX];
    uint32_t nflags[PE_MAX];                /* SA1_POSE_NODE_DRAWN / _SKIN */
    double F[PE_MAX][12];                   /* node frames as posing began (host, 3x4, model -> host) */
    double q[PE_MAX][4];                    /* the turns (x, y, z, w), the picture's host axes */
    double D[PE_MAX][12];                   /* the deltas (host -> host) */
    uint8_t moved[PE_MAX];
    uint8_t edited[PE_MAX];
    double plane_n[3];                      /* the middle plane's normal, host */
    double L0[PE_MAX][12];                  /* the writer: the node's local transform as drawn (SA1 units) */
    double A[9];                            /* the coords' axis matrix (host dir = A * SA1 dir), row-major */
    /* the drawn models */
    uint32_t nm;
    int32_t *mnode;                         /* per model: its node (-1: stays as drawn) */
    uint8_t *mride;                         /* per model: 0 its node's own; 1 it rides on its node (moves with it, gives it no
                                               frame); 2 it is drawn in the node's place in the world's tree (moves with it, gives it
                                               its frame when no model of the node's own did, never the weld pass's view) */
    uint32_t *mv;                           /* 2 per model: first vertex, count */
    uint32_t nlive, nride;                  /* models found in the world's tree: a node's own, riding (the log line) */
    uint32_t norig, nhang, nball;           /* models on a node's origin, hanging on such (pe_place_foreign), on the root (a ball) */
    /* vertices of the source (the last pair's, or the CPU pose's) */
    uint32_t nv;
    float *vpos0, *vnrm0, *vpos, *vnrm;
    uint8_t *vchg;
    uint32_t vbase[PE_MAX], npts[PE_MAX];   /* the weld pass's view of the vertices (PE_NONE: no points) */
    int32_t welds;                          /* 1: the body's welds run again (not on a skin's figure) */
    /* the render output */
    uint32_t nt, nsrc, nd, ns, nl;
    uint32_t *cvtx;                         /* 3 per source triangle: the vertex of each corner */
    float *cpos0, *cnrm0, *cpos, *cnrm, *uv;
    uint8_t *col;
    sa1_draw *draws;
    sa1_sprite *spr;
    sa1_line_vertex *lv;
    sa1_render r;
    /* the indexed geometry */
    sa1_geometry g;
    float *gmtx0, *gmtx;                    /* 12 per g.num_nodes */
    int32_t gcpu;                           /* 1: g's nodes are the body's nodes (the CPU pose), else the drawn models */
    uint32_t *rgen;
    /* fourth relaunch 2026-12-13 (kept last: the verifiers' notes read the fields above through a copy of this struct) */
    uint32_t nplace;                        /* models found in the world's tree in a node's place (the log line) */
    uint8_t fplace[PE_MAX];                 /* 1: the node's frame is a model's drawn in its place (the writer keeps the position
                                               its own model has there: the CPU pose's local) */
    /* fix-b2-pose second repair 2026-12-13 (kept last, as above) */
    uint32_t ndplace;                       /* models put in a node's place by their draw (pe_place_foreign (0'): the log line) */
    uint8_t dplace[PE_MAX];                 /* 1: the node's frame is a model's put in its place by its draw ((0'): an object the game
                                               links there only around the draw, after its weld pass: never the weld pass's view) */
};

/* ---- small mathematics (host space, 3x4 row-major, column vectors) ---------------------------------------------------- */
static void m_ident(double m[12])
{
    memset(m, 0, 12 * sizeof(double));
    m[0] = m[5] = m[10] = 1.0;
}

static void m_mul(const double a[12], const double b[12], double r[12])
{
    double t[12];
    int i;
    for (i = 0; i < 3; i++) {
        const double *ar = a + 4 * i;
        t[4 * i + 0] = ar[0] * b[0] + ar[1] * b[4] + ar[2] * b[8];
        t[4 * i + 1] = ar[0] * b[1] + ar[1] * b[5] + ar[2] * b[9];
        t[4 * i + 2] = ar[0] * b[2] + ar[1] * b[6] + ar[2] * b[10];
        t[4 * i + 3] = ar[0] * b[3] + ar[1] * b[7] + ar[2] * b[11] + ar[3];
    }
    memcpy(r, t, sizeof t);
}

/* the inverse of an affine 3x4; 0 if singular */
static int m_inv(const double a[12], double o[12])
{
    double c00 = a[5] * a[10] - a[6] * a[9], c01 = a[6] * a[8] - a[4] * a[10], c02 = a[4] * a[9] - a[5] * a[8];
    double det = a[0] * c00 + a[1] * c01 + a[2] * c02, id;
    double r[9];
    int i;
    if (!(fabs(det) > 1e-30))
        return 0;
    id = 1.0 / det;
    r[0] = c00 * id;
    r[1] = (a[2] * a[9] - a[1] * a[10]) * id;
    r[2] = (a[1] * a[6] - a[2] * a[5]) * id;
    r[3] = c01 * id;
    r[4] = (a[0] * a[10] - a[2] * a[8]) * id;
    r[5] = (a[2] * a[4] - a[0] * a[6]) * id;
    r[6] = c02 * id;
    r[7] = (a[1] * a[8] - a[0] * a[9]) * id;
    r[8] = (a[0] * a[5] - a[1] * a[4]) * id;
    for (i = 0; i < 3; i++) {
        o[4 * i + 0] = r[3 * i];
        o[4 * i + 1] = r[3 * i + 1];
        o[4 * i + 2] = r[3 * i + 2];
        o[4 * i + 3] = -(r[3 * i] * a[3] + r[3 * i + 1] * a[7] + r[3 * i + 2] * a[11]);
    }
    return 1;
}

static void m_of_f(const float *f, double m[12])
{
    int i;
    for (i = 0; i < 12; i++)
        m[i] = f[i];
}

static void m_point(const double m[12], const float p[3], float o[3])
{
    double x = p[0], y = p[1], z = p[2];
    o[0] = (float)(m[0] * x + m[1] * y + m[2] * z + m[3]);
    o[1] = (float)(m[4] * x + m[5] * y + m[6] * z + m[7]);
    o[2] = (float)(m[8] * x + m[9] * y + m[10] * z + m[11]);
}

static void m_dir(const double m[12], const float p[3], float o[3])
{
    double x = p[0], y = p[1], z = p[2];
    o[0] = (float)(m[0] * x + m[1] * y + m[2] * z);
    o[1] = (float)(m[4] * x + m[5] * y + m[6] * z);
    o[2] = (float)(m[8] * x + m[9] * y + m[10] * z);
}

/* the rotation of a unit quaternion (x, y, z, w), row-major 3x3 */
static void q_mat(const double q[4], double r[9])
{
    double x = q[0], y = q[1], z = q[2], w = q[3];
    r[0] = 1.0 - 2.0 * (y * y + z * z);
    r[1] = 2.0 * (x * y - z * w);
    r[2] = 2.0 * (x * z + y * w);
    r[3] = 2.0 * (x * y + z * w);
    r[4] = 1.0 - 2.0 * (x * x + z * z);
    r[5] = 2.0 * (y * z - x * w);
    r[6] = 2.0 * (x * z - y * w);
    r[7] = 2.0 * (y * z + x * w);
    r[8] = 1.0 - 2.0 * (x * x + y * y);
}

/* r = a * b (Hamilton product, (x, y, z, w)) */
static void q_mul(const double a[4], const double b[4], double r[4])
{
    double t[4];
    t[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    t[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    t[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    t[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
    memcpy(r, t, sizeof t);
}

static int q_norm(double q[4])
{
    double l = sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    int i;
    if (!(l > 1e-12) || !(l < 1e300))
        return 0;
    for (i = 0; i < 4; i++)
        q[i] /= l;
    if (q[3] < 0.0)
        for (i = 0; i < 4; i++)
            q[i] = -q[i];       /* one of the two: w >= 0 */
    return 1;
}

static int q_is_ident(const double q[4])
{
    return q[0] == 0.0 && q[1] == 0.0 && q[2] == 0.0 && q[3] == 1.0;
}

static void q_ident(double q[4])
{
    q[0] = q[1] = q[2] = 0.0;
    q[3] = 1.0;
}

/* the turn reflected through the plane of normal n: its axis reflected, its angle reversed */
static void q_reflect(const double q[4], const double n[3], double o[4])
{
    double d = q[0] * n[0] + q[1] * n[1] + q[2] * n[2];
    o[0] = -(q[0] - 2.0 * d * n[0]);
    o[1] = -(q[1] - 2.0 * d * n[1]);
    o[2] = -(q[2] - 2.0 * d * n[2]);
    o[3] = q[3];
    q_norm(o);
}

static int fin3(const float v[3])
{
    return sa1_finite(v[0]) && sa1_finite(v[1]) && sa1_finite(v[2]);
}
/* ---- the layer ------------------------------------------------------------------------------------------------------- */
void sa1pe_layer_free(const sa1_context *ctx, sa1pe_layer *L)
{
    if (L == NULL)
        return;
    sa1_mem_free(ctx, L->mnode);
    sa1_mem_free(ctx, L->mride);
    sa1_mem_free(ctx, L->mv);
    sa1_mem_free(ctx, L->vpos0);
    sa1_mem_free(ctx, L->vnrm0);
    sa1_mem_free(ctx, L->vpos);
    sa1_mem_free(ctx, L->vnrm);
    sa1_mem_free(ctx, L->vchg);
    sa1_mem_free(ctx, L->cvtx);
    sa1_mem_free(ctx, L->cpos0);
    sa1_mem_free(ctx, L->cnrm0);
    sa1_mem_free(ctx, L->cpos);
    sa1_mem_free(ctx, L->cnrm);
    sa1_mem_free(ctx, L->uv);
    sa1_mem_free(ctx, L->col);
    sa1_mem_free(ctx, L->draws);
    sa1_mem_free(ctx, L->spr);
    sa1_mem_free(ctx, L->lv);
    sa1_mem_free(ctx, L->gmtx0);
    sa1_mem_free(ctx, L->gmtx);
    sa1_mem_free(ctx, L);
}

const sa1_render *sa1pe_layer_render(const sa1pe_layer *L)
{
    return L != NULL ? &L->r : NULL;
}

const sa1_geometry *sa1pe_layer_geometry(const sa1pe_layer *L)
{
    return L != NULL ? &L->g : NULL;
}

/* the deltas from the turns, then every point of a moved node, the welds on the moved nodes, the corners, the geometry's
 * matrices; the generation bumped. A point of no moved node is the drawn one, bit for bit */
static void pe_apply(sa1pe_layer *L)
{
    uint32_t i, k, v, t;
    uint8_t want[PE_MAX];
    int any = 0;
    for (i = 0; i < L->nn; i++) {
        int32_t p = L->parent[i];
        int pm = p >= 0 && L->moved[p];
        L->edited[i] = (uint8_t)!q_is_ident(L->q[i]);
        if (!L->edited[i] && !pm) {
            m_ident(L->D[i]);
            L->moved[i] = 0;
            continue;
        }
        if (L->edited[i]) {
            double R[9], G[12];
            const double *o = L->F[i];
            q_mat(L->q[i], R);
            G[0] = R[0]; G[1] = R[1]; G[2] = R[2];
            G[4] = R[3]; G[5] = R[4]; G[6] = R[5];
            G[8] = R[6]; G[9] = R[7]; G[10] = R[8];
            G[3] = o[3] - (R[0] * o[3] + R[1] * o[7] + R[2] * o[11]);
            G[7] = o[7] - (R[3] * o[3] + R[4] * o[7] + R[5] * o[11]);
            G[11] = o[11] - (R[6] * o[3] + R[7] * o[7] + R[8] * o[11]);
            if (pm)
                m_mul(L->D[p], G, L->D[i]);
            else
                memcpy(L->D[i], G, sizeof G);
        } else {
            memcpy(L->D[i], L->D[p], sizeof L->D[i]);
        }
        L->moved[i] = 1;
        any = 1;
    }
    if (L->nv) {
        memcpy(L->vpos, L->vpos0, 3u * sizeof(float) * L->nv);
        memcpy(L->vnrm, L->vnrm0, 3u * sizeof(float) * L->nv);
        memset(L->vchg, 0, L->nv);
    }
    if (any) {
        for (k = 0; k < L->nm; k++) {
            int32_t nd = L->mnode[k];
            uint32_t v0 = L->mv[2u * k], n = L->mv[2u * k + 1u];
            if (nd < 0 || !L->moved[nd])
                continue;
            for (v = v0; v < v0 + n && v < L->nv; v++) {
                m_point(L->D[nd], L->vpos0 + 3u * v, L->vpos + 3u * v);
                m_dir(L->D[nd], L->vnrm0 + 3u * v, L->vnrm + 3u * v);
                L->vchg[v] = 1u;
            }
        }
        if (L->welds) {
            for (i = 0; i < L->nn; i++)
                want[i] = L->moved[i];
            sa1_pose_welds_apply(L->cs, L->object, L->vbase, L->npts, want, L->vpos, L->vnrm, L->vchg);
        }
    }
    if (L->nt) {
        memcpy(L->cpos, L->cpos0, 9u * sizeof(float) * L->nt);
        memcpy(L->cnrm, L->cnrm0, 9u * sizeof(float) * L->nt);
    }
    if (any) {
        for (t = 0; t < L->nsrc; t++) {
            for (k = 0; k < 3u; k++) {
                uint32_t c = 3u * t + k, j;
                v = L->cvtx[c];
                if (v >= L->nv || !L->vchg[v])
                    continue;
                for (j = 0; j < 3u; j++) {
                    /* the drawn corner's offset from its vertex kept (the cutscene lift, D-EV1) */
                    L->cpos[3u * c + j] = L->vpos[3u * v + j] + (L->cpos0[3u * c + j] - L->vpos0[3u * v + j]);
                    L->cnrm[3u * c + j] = L->vnrm[3u * v + j];
                }
            }
        }
    }
    for (k = 0; k < L->g.num_nodes; k++) {
        int32_t nd = L->gcpu ? (int32_t)k : (k < L->nm ? L->mnode[k] : -1);
        if (nd >= 0 && (uint32_t)nd < L->nn && L->moved[nd]) {
            double m[12], e[12];
            m_of_f(L->gmtx0 + 12u * k, m);
            m_mul(L->D[nd], m, e);
            for (i = 0; i < 12u; i++)
                L->gmtx[12u * k + i] = (float)e[i];
        } else {
            memcpy(L->gmtx + 12u * k, L->gmtx0 + 12u * k, 12 * sizeof(float));
        }
    }
    (*L->rgen)++;
    L->r.generation = *L->rgen;
}

/* ---- mirror pairs (from the bind pose) ------------------------------------------------------------------------------- */
typedef struct pe_cand {
    double d;
    uint16_t i, j;
} pe_cand;

static void pe_reflect_pt(const double p[3], const double n[3], const double c[3], double o[3])
{
    double d = (p[0] - c[0]) * n[0] + (p[1] - c[1]) * n[1] + (p[2] - c[2]) * n[2];
    o[0] = p[0] - 2.0 * d * n[0];
    o[1] = p[1] - 2.0 * d * n[1];
    o[2] = p[2] - 2.0 * d * n[2];
}

/* greedy pairs by distance; returns how many nodes were paired (a self pair counts once) */
static uint32_t pe_pairs(const sa1_context *ctx, uint32_t nn, const double (*B)[3], const int32_t *depth, const double n[3],
                         const double c[3], int32_t *mirror)
{
    pe_cand *cand = (pe_cand *)sa1_mem_array(ctx, (size_t)nn * (nn + 1u) / 2u + 1u, sizeof(pe_cand));
    uint32_t nc = 0, i, j, a, paired = 0;
    for (i = 0; i < nn; i++)
        mirror[i] = -1;
    if (cand == NULL)
        return 0;
    for (i = 0; i < nn; i++) {
        double r[3];
        pe_reflect_pt(B[i], n, c, r);
        for (j = i; j < nn; j++) {
            double dx = r[0] - B[j][0], dy = r[1] - B[j][1], dz = r[2] - B[j][2], d;
            if (depth[i] != depth[j])
                continue;
            d = sqrt(dx * dx + dy * dy + dz * dz);
            if (d <= 0.5) {
                cand[nc].d = d;
                cand[nc].i = (uint16_t)i;
                cand[nc].j = (uint16_t)j;
                nc++;
            }
        }
    }
    /* insertion sort by distance, then by i, j (stable and the same on every target) */
    for (a = 1; a < nc; a++) {
        pe_cand x = cand[a];
        uint32_t b = a;
        while (b > 0 && (cand[b - 1].d > x.d || (cand[b - 1].d == x.d && (cand[b - 1].i > x.i ||
                                                                           (cand[b - 1].i == x.i && cand[b - 1].j > x.j))))) {
            cand[b] = cand[b - 1];
            b--;
        }
        cand[b] = x;
    }
    for (a = 0; a < nc; a++) {
        i = cand[a].i;
        j = cand[a].j;
        if (mirror[i] >= 0 || mirror[j] >= 0)
            continue;
        mirror[i] = (int32_t)j;
        mirror[j] = (int32_t)i;
        paired += i == j ? 1u : 2u;
    }
    sa1_mem_free(ctx, cand);
    return paired;
}

/* the bind pose's node origins, the middle plane and the pairs; *plane: the plane's normal in the model's space */
static uint32_t pe_mirror_pairs(const sa1_context *ctx, const sa1_charset *cs, int32_t object, uint32_t nn,
                                const int32_t *parent, const int32_t *depth, int32_t *mirror, double plane[3])
{
    double Bm[PE_MAX][12], B[PE_MAX][3], n[3], c[3];
    int32_t att[4] = { -1, -1, -1, -1 }, best[PE_MAX];
    uint32_t i, got = 0, w;
    for (i = 0; i < nn; i++) {
        double l[12];
        sa1_pose_rest_local(cs, object, i, l);
        if (parent[i] >= 0)
            m_mul(Bm[parent[i]], l, Bm[i]);
        else
            memcpy(Bm[i], l, sizeof l);
        B[i][0] = Bm[i][3];
        B[i][1] = Bm[i][7];
        B[i][2] = Bm[i][11];
    }
    for (w = 0; w < cs->num_welds; w++) {
        const sa1_weld *x = &cs->welds[w];
        if (x->object == object && x->type >= 4 && x->type <= 7 && x->src_node >= 0 && (uint32_t)x->src_node < nn &&
            att[x->type - 4] < 0)
            att[x->type - 4] = x->src_node;
    }
    plane[0] = 0.0;
    plane[1] = 0.0;
    plane[2] = 1.0;
    for (i = 0; i < nn; i++)
        mirror[i] = -1;
    /* the candidates in order: the hands' plane, the feet's, the model's x = 0 and z = 0; the one that pairs the most nodes wins (the
       first on a tie): a body not symmetric at rest (E-102's arm gun) keeps the plane most of it is symmetric about */
    for (w = 0; w < 4u; w++) {
        uint32_t g;
        if (w < 2u) {
            int32_t r = att[2 * w], l = att[2 * w + 1];
            double d[3], len;
            if (r < 0 || l < 0 || r == l)
                continue;
            d[0] = B[l][0] - B[r][0];
            d[1] = B[l][1] - B[r][1];
            d[2] = B[l][2] - B[r][2];
            len = sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (!(len > 1e-3))
                continue;
            n[0] = d[0] / len;
            n[1] = d[1] / len;
            n[2] = d[2] / len;
            c[0] = 0.5 * (B[l][0] + B[r][0]);
            c[1] = 0.5 * (B[l][1] + B[r][1]);
            c[2] = 0.5 * (B[l][2] + B[r][2]);
        } else {
            n[0] = w == 2u ? 1.0 : 0.0;
            n[1] = 0.0;
            n[2] = w == 3u ? 1.0 : 0.0;
            c[0] = c[1] = c[2] = 0.0;
        }
        g = pe_pairs(ctx, nn, (const double (*)[3])B, depth, n, c, best);
        if (g > got) {
            got = g;
            memcpy(mirror, best, sizeof(int32_t) * nn);
            memcpy(plane, n, sizeof n);
        }
    }
    return got;
}
/* ---- begin: the copy, the nodes, the frames ---------------------------------------------------------------------------- */
#define PE_EXCLUDE (SA1_NODE_SHADOW | SA1_NODE_FADE | SA1_NODE_OBJECT)

static sa1_status pe_alloc_copy(const sa1_context *ctx, sa1pe_layer *L, const sa1pe_view *v)
{
    const sa1_render *b = v->base;
    uint32_t nv = v->cur ? v->cur->nv : v->geom->num_vertices;
    L->nv = nv;
    L->nt = b->num_triangles;
    L->nd = b->num_draws;
    L->ns = b->num_sprites;
    L->nl = b->num_line_vertices;
    L->nsrc = v->base_src_tris < L->nt ? v->base_src_tris : L->nt;
    L->vpos0 = (float *)sa1_mem_array(ctx, 3u * (size_t)nv + 3u, sizeof(float));
    L->vnrm0 = (float *)sa1_mem_array(ctx, 3u * (size_t)nv + 3u, sizeof(float));
    L->vpos = (float *)sa1_mem_array(ctx, 3u * (size_t)nv + 3u, sizeof(float));
    L->vnrm = (float *)sa1_mem_array(ctx, 3u * (size_t)nv + 3u, sizeof(float));
    L->vchg = (uint8_t *)sa1_mem_array(ctx, (size_t)nv + 1u, 1);
    L->cvtx = (uint32_t *)sa1_mem_array(ctx, 3u * (size_t)L->nsrc + 3u, sizeof(uint32_t));
    L->cpos0 = (float *)sa1_mem_array(ctx, 9u * (size_t)L->nt + 9u, sizeof(float));
    L->cnrm0 = (float *)sa1_mem_array(ctx, 9u * (size_t)L->nt + 9u, sizeof(float));
    L->cpos = (float *)sa1_mem_array(ctx, 9u * (size_t)L->nt + 9u, sizeof(float));
    L->cnrm = (float *)sa1_mem_array(ctx, 9u * (size_t)L->nt + 9u, sizeof(float));
    L->uv = (float *)sa1_mem_array(ctx, 6u * (size_t)L->nt + 6u, sizeof(float));
    L->col = (uint8_t *)sa1_mem_array(ctx, 12u * (size_t)L->nt + 12u, 1);
    L->draws = (sa1_draw *)sa1_mem_array(ctx, (size_t)L->nd + 1u, sizeof(sa1_draw));
    L->spr = (sa1_sprite *)sa1_mem_array(ctx, (size_t)L->ns + 1u, sizeof(sa1_sprite));
    L->lv = (sa1_line_vertex *)sa1_mem_array(ctx, (size_t)L->nl + 1u, sizeof(sa1_line_vertex));
    L->g = *v->geom;
    L->gmtx0 = (float *)sa1_mem_array(ctx, 12u * (size_t)L->g.num_nodes + 12u, sizeof(float));
    L->gmtx = (float *)sa1_mem_array(ctx, 12u * (size_t)L->g.num_nodes + 12u, sizeof(float));
    if (!L->vpos0 || !L->vnrm0 || !L->vpos || !L->vnrm || !L->vchg || !L->cvtx || !L->cpos0 || !L->cnrm0 || !L->cpos ||
        !L->cnrm || !L->uv || !L->col || !L->draws || !L->spr || !L->lv || !L->gmtx0 || !L->gmtx)
        return SA1_ERR_OUT_OF_MEMORY;
    if (nv) {
        memcpy(L->vpos0, v->cur ? v->cur->pos : v->geom->positions, 3u * sizeof(float) * nv);
        memcpy(L->vnrm0, v->cur ? v->cur->nrm : v->geom->normals, 3u * sizeof(float) * nv);
    }
    if (L->nsrc)
        memcpy(L->cvtx, v->cur ? v->cur->idx : v->geom->indices, 3u * sizeof(uint32_t) * L->nsrc);
    if (L->nt) {
        memcpy(L->cpos0, b->positions, 9u * sizeof(float) * L->nt);
        memcpy(L->cnrm0, b->normals, 9u * sizeof(float) * L->nt);
        memcpy(L->uv, b->uvs, 6u * sizeof(float) * L->nt);
        memcpy(L->col, b->colors, 12u * (size_t)L->nt);
    }
    if (L->nd)
        memcpy(L->draws, b->draws, sizeof(sa1_draw) * L->nd);
    if (L->ns)
        memcpy(L->spr, b->sprites, sizeof(sa1_sprite) * L->ns);
    if (L->nl)
        memcpy(L->lv, b->line_vertices, sizeof(sa1_line_vertex) * L->nl);
    if (L->g.num_nodes && L->g.node_matrices)
        memcpy(L->gmtx0, L->g.node_matrices, 12u * sizeof(float) * L->g.num_nodes);
    else
        L->g.num_nodes = 0;
    L->g.positions = L->vpos;
    L->g.normals = L->vnrm;
    L->g.node_matrices = L->g.num_nodes ? L->gmtx : NULL;
    memset(&L->r, 0, sizeof L->r);
    L->r.struct_size = sizeof L->r;
    L->r.alpha = 1.0f;
    L->r.interpolated = 0;
    L->r.flags = b->struct_size >= offsetof(sa1_render, flags) + sizeof b->flags ? (b->flags & SA1_RENDER_DRAWN_ROOT) : 0u;
    memcpy(L->r.position, b->position, sizeof L->r.position);
    L->r.yaw = b->yaw;
    L->r.num_triangles = L->nt;
    L->r.positions = L->cpos;
    L->r.normals = L->cnrm;
    L->r.uvs = L->uv;
    L->r.colors = L->col;
    L->r.num_draws = L->nd;
    L->r.draws = L->draws;
    L->r.num_sprites = L->ns;
    L->r.sprites = L->spr;
    L->r.num_line_vertices = L->nl;
    L->r.line_vertices = L->lv;
    return SA1_OK;
}

/* ---- the body's tree as the world holds it (relaunch 2026-12-06; fourth relaunch 2026-12-13) ------------------------------------
 * MEASURED (pose_edit_test PE4's root turn; the arena's model pointer at each node's address + 4 against the drawn models): the
 * game draws some nodes with a model it swapped into its copy of the body - Sonic's node 22, Knuckles' 21 and Amy's 21 (a head's
 * morph copy), Tails' 7 and his bent tails 62 / 66, Amy's 77, Big's 62 - so those draws carry the copy's address, not the
 * charset's, and stayed as drawn when an ancestor turned. The tree is walked from the body's root through the world's capture
 * (its bounded guest reader; reads only, outside any world call) beside the charset's own tree: an object stands in the place of
 * the charset node its links lead to (a child in the place's first child, a sibling in the place's next sibling; an object at a
 * body node's address puts the walk back at that node). A node's model there is that node's own. An object in the place of a
 * node the walk never meets is that node's (fourth relaunch, MEASURED research/b2/b2-pose/relaunch3 r3_diag1 / r3_diag3: the game
 * links an upgrade's part in the place of the node it replaces - Sonic's ring in 29's, his shoes and toes in 52, 53, 62 and 63's,
 * Tails' in 38, 39, 48 and 49's, E-102's shown blaster in 36 and 37's - and the face task its EV head in the head's place: Sonic
 * 22 and 23, Tails 7 to 9, Knuckles 21 and 22, Amy 21 to 25; each walk meets as many objects as the body has nodes; the old rule
 * hung them on the node above, so a turn of the foot or the head left them as drawn). An object linked in anywhere else has its
 * models ride on the nearest node of the body above it. Taken only when the arena holds this body: the walk reaches at least 3
 * of 4 of the body's nodes through the arena's own links (fix-b2-pose 2026-12-13, MEASURED: Knuckles' second body, drawn in his
 * action 12, has 9 of its 28 models swapped by the game - both hands and the head - and the old test, at least 3 of 4 of the
 * walk's nodes with a charset model still pointing at it, refused the walk, so those nine stayed as drawn; its links are all the
 * charset's, 73 of 73 nodes met), or at least 3 of 4 of the walk's nodes with a charset model still point at it there. */
#define PE_LIVE_MAX 512u                    /* objects of the walk at most */

typedef struct pe_live {
    uint32_t model;                         /* physical */
    int32_t node;                           /* the body's node */
    int32_t own;                            /* 1: the node's own model; 2: an object's in the node's place; 0: a linked object's,
                                               riding on the node */
} pe_live;

/* the walk's work (on the heap) */
typedef struct pe_walk {
    uint32_t sa[PE_LIVE_MAX];               /* the stack: an object's address, */
    int32_t ss[PE_LIVE_MAX];                /* the charset node whose place it stands in (-1: none), */
    int32_t sr[PE_LIVE_MAX];                /* the record of the object it hangs below (-1: none) */
    uint32_t rm[PE_LIVE_MAX];               /* per object met: its model (physical), */
    int32_t ri[PE_LIVE_MAX];                /* the body node at its address (-1: none), */
    int32_t rs[PE_LIVE_MAX];                /* the charset node whose place it stands in, */
    int32_t rp[PE_LIVE_MAX];                /* the record of the object it hangs below, */
    int32_t rn[PE_LIVE_MAX];                /* the node it is put on (-1: none) */
} pe_walk;

static int32_t pe_node_at(const sa1_object *o, uint32_t addr)
{
    uint32_t i, a = addr & 0x1FFFFFFFu;
    for (i = 0; i < o->num_nodes; i++)
        if ((o->nodes[i].addr & 0x1FFFFFFFu) == a)
            return (int32_t)i;
    return -1;
}

/* the charset node after `slot` in the walk beside the charset's tree: its first child or its next sibling (-1: none) */
static int32_t pe_slot_next(const sa1_object *o, int32_t slot, int child)
{
    int32_t x;
    if (slot < 0 || (uint32_t)slot >= o->num_nodes)
        return -1;
    x = child ? o->nodes[slot].child : o->nodes[slot].sibling;
    return (x >= 0 && (uint32_t)x < o->num_nodes) ? x : -1;
}

/* the walk into out[PE_LIVE_MAX] (w: its work); returns how many models it found (0: no world tree of this body) */
static uint32_t pe_live_tree(const sa1_charset *cs, const sa1_object *o, sa1_capture *cap, pe_walk *w, pe_live *out)
{
    uint32_t sp = 1, nr = 0, n = 0, seen = 0, have = 0, same = 0, met = 0, r;
    uint8_t hit[PE_MAX];
    if (cap == NULL || o->num_nodes == 0 || o->num_nodes > PE_MAX || o->nodes[0].addr == 0u)
        return 0;
    memset(hit, 0, sizeof hit);
    w->sa[0] = o->nodes[0].addr;
    w->ss[0] = 0;
    w->sr[0] = -1;
    while (sp > 0 && seen < PE_LIVE_MAX) {
        const uint8_t *p;
        uint32_t a, child, sib;
        int32_t slot, up, i;
        sp--;
        a = w->sa[sp];
        slot = w->ss[sp];
        up = w->sr[sp];
        seen++;
        p = sa1_capture_read(cap, a, 0x34u);    /* NJS_OBJECT: +0x04 model, +0x2C child, +0x30 sibling */
        if (p == NULL)
            continue;
        i = pe_node_at(o, a);
        if (i >= 0) {
            int32_t mi = o->nodes[i].model;
            slot = i;                           /* a body node: the walk beside the charset's tree is back at it */
            if (!hit[i]) {
                hit[i] = 1u;
                met++;
            }
            if (mi >= 0 && (uint32_t)mi < cs->models.count) {
                have++;
                if ((sa1_rd32(p + 0x04) & 0x1FFFFFFFu) == (SA1_VEC(cs->models, sa1_model)[mi].addr & 0x1FFFFFFFu))
                    same++;
            }
        }
        r = nr++;
        w->rm[r] = sa1_rd32(p + 0x04) & 0x1FFFFFFFu;
        w->ri[r] = i;
        w->rs[r] = slot;
        w->rp[r] = up;
        child = sa1_rd32(p + 0x2C);
        sib = sa1_rd32(p + 0x30);
        if (sib != 0u && sp < PE_LIVE_MAX) {
            w->sa[sp] = sib;
            w->ss[sp] = pe_slot_next(o, slot, 0);
            w->sr[sp] = up;
            sp++;
        }
        if (child != 0u && sp < PE_LIVE_MAX) {
            w->sa[sp] = child;
            w->ss[sp] = pe_slot_next(o, slot, 1);
            w->sr[sp] = (int32_t)r;
            sp++;
        }
    }
    if (!(4u * met >= 3u * o->num_nodes || (have > 0u && 4u * same >= 3u * have)))
        return 0u;
    /* the objects in the walk's order (an object before those below it): at a body node's address that node's; in the place of a
       node the walk never met that node's; else riding on the node of the object it hangs below */
    for (r = 0; r < nr; r++) {
        int32_t i = w->ri[r], s = w->rs[r], nd, own;
        if (i >= 0) {
            nd = i;
            own = 1;
        } else if (s >= 0 && !hit[s]) {
            nd = s;
            own = 2;
        } else {
            nd = w->rp[r] >= 0 ? w->rn[w->rp[r]] : -1;
            own = 0;
        }
        w->rn[r] = nd;
        if (w->rm[r] != 0u && nd >= 0 && n < PE_LIVE_MAX) {
            out[n].model = w->rm[r];
            out[n].node = nd;
            out[n].own = own;
            n++;
        }
    }
    return n;
}

/* the drawn models: their node and vertices (the capture's per-model arrays, or the CPU pose's drawn nodes in order) */
static sa1_status pe_models(sa1_context *ctx, sa1pe_layer *L, const sa1pe_view *v, const sa1_object *o)
{
    uint32_t k;
    if (v->cur) {
        const sa1_meshbuf *m = v->cur;
        pe_live *live = NULL;
        uint32_t nlive = 0;
        L->nm = m->nn;
        L->mnode = (int32_t *)sa1_mem_array(ctx, (size_t)L->nm + 1u, sizeof(int32_t));
        L->mride = (uint8_t *)sa1_mem_array(ctx, (size_t)L->nm + 1u, 1);
        L->mv = (uint32_t *)sa1_mem_array(ctx, 2u * (size_t)L->nm + 2u, sizeof(uint32_t));
        if (!L->mnode || !L->mride || !L->mv)
            return SA1_ERR_OUT_OF_MEMORY;
        if (!L->skin && v->cap != NULL) {
            pe_walk *w = (pe_walk *)sa1_mem_alloc(ctx, sizeof(pe_walk));
            live = (pe_live *)sa1_mem_array(ctx, PE_LIVE_MAX, sizeof(pe_live));
            if (live == NULL || w == NULL) {
                sa1_mem_free(ctx, live);
                sa1_mem_free(ctx, w);
                return SA1_ERR_OUT_OF_MEMORY;
            }
            nlive = pe_live_tree(L->cs, o, v->cap, w, live);
            sa1_mem_free(ctx, w);
        }
        for (k = 0; k < L->nm; k++) {
            int32_t nd = -1;
            L->mv[2u * k] = m->node_v[2u * k];
            L->mv[2u * k + 1u] = m->node_v[2u * k + 1u];
            if (!(m->node_fl[k] & PE_EXCLUDE)) {
                nd = L->skin ? sa1k_part_mesh(v->skin, m->node_model[k]) : sa1_pose_node_of_model(L->cs, L->object, m->node_model[k]);
                if (nd < 0 && nlive) {
                    /* the world's tree: a node's own model first, else an object's in a node's place, else a linked object's */
                    uint32_t j, mm = m->node_model[k] & 0x1FFFFFFFu;
                    int32_t place = -1, ride = -1;
                    for (j = 0; j < nlive && nd < 0; j++) {
                        if (live[j].model != mm)
                            continue;
                        if (live[j].own == 1)
                            nd = live[j].node;
                        else if (live[j].own == 2 && place < 0)
                            place = live[j].node;
                        else if (live[j].own == 0 && ride < 0)
                            ride = live[j].node;
                    }
                    if (nd >= 0) {
                        L->nlive++;
                    } else if (place >= 0) {
                        nd = place;
                        L->mride[k] = 2u;
                        L->nplace++;
                    } else if (ride >= 0) {
                        nd = ride;
                        L->mride[k] = 1u;
                        L->nride++;
                    }
                }
                if (nd >= 0 && (uint32_t)nd >= L->nn) {
                    nd = -1;
                    L->mride[k] = 0u;
                }
            }
            L->mnode[k] = nd;
        }
        sa1_mem_free(ctx, live);
    } else {
        uint32_t i, vb = 0;
        L->nm = 0;
        for (i = 0; i < o->num_nodes; i++)
            if (o->nodes[i].drawn && o->nodes[i].model >= 0)
                L->nm++;
        L->mnode = (int32_t *)sa1_mem_array(ctx, (size_t)L->nm + 1u, sizeof(int32_t));
        L->mride = (uint8_t *)sa1_mem_array(ctx, (size_t)L->nm + 1u, 1);
        L->mv = (uint32_t *)sa1_mem_array(ctx, 2u * (size_t)L->nm + 2u, sizeof(uint32_t));
        if (!L->mnode || !L->mride || !L->mv)
            return SA1_ERR_OUT_OF_MEMORY;
        for (i = 0, k = 0; i < o->num_nodes; i++) {
            const sa1_node *nd = &o->nodes[i];
            uint32_t np;
            if (!nd->drawn || nd->model < 0)
                continue;
            np = SA1_VEC(L->cs->models, sa1_model)[nd->model].num_points;
            L->mnode[k] = (int32_t)i;
            L->mv[2u * k] = vb;
            L->mv[2u * k + 1u] = np;
            vb += np;
            k++;
        }
        if (vb != L->nv)
            return sa1_fail(ctx, SA1_ERR_UNSUPPORTED,
                            "pose edits: the CPU pose has %u points, its drawn nodes %u", (unsigned)L->nv, (unsigned)vb);
    }
    return SA1_OK;
}
/* the frames (host): drawn, or the parent's times the CPU pose's local transform; a skin's: the CPU pose's moved to the drawn
 * root, a part's node at the part's own origin */
static void pe_frames(sa1pe_layer *L, const sa1pe_view *v, const sa1_instance *cpu)
{
    uint32_t i, k;
    int32_t first_drawn = -1;
    int have[PE_MAX];
    double shift[3];
    for (k = 0; k < 3u; k++)
        shift[k] = (double)v->root_pos[k] - (double)v->cpu_pos[k];
    for (i = 0; i < L->nn; i++)
        have[i] = 0;
    if (v->cur) {
        for (k = 0; k < L->nm; k++) {
            int32_t nd = L->mnode[k];
            if (nd < 0 || have[nd] || L->mride[k])
                continue;
            if (L->skin) {
                /* a skin part: its own origin (the figure's joint) on the CPU frame of Sonic's node */
                have[nd] = 2;
                m_of_f(v->cur->node_mtx + 12u * k, L->F[nd]);
            } else {
                have[nd] = 1;
                m_of_f(v->cur->node_mtx + 12u * k, L->F[nd]);
                if (first_drawn < 0 || nd < first_drawn)
                    first_drawn = nd;
            }
        }
        /* a model drawn in a node's place in the world's tree (mride 2) gives that node its drawn frame when no model of the node's own
           did: the pivot the game turned the part about (MEASURED relaunch3 r3_diag1: Tails' upgrade toes in 39 / 49's places stand
           0.3 units from the charset's toes); a frame the game had not computed (all zero) is none */
        for (k = 0; k < L->nm; k++) {
            int32_t nd = L->mnode[k];
            double f[12], fi[12];
            if (nd < 0 || have[nd] || L->mride[k] != 2u)
                continue;
            m_of_f(v->cur->node_mtx + 12u * k, f);
            if (!m_inv(f, fi))
                continue;
            memcpy(L->F[nd], f, sizeof f);
            have[nd] = 1;
            L->fplace[nd] = 1u;
        }
    } else {
        /* the CPU pose is the output: its frames are exact */
        for (i = 0; i < L->nn && i < L->g.num_nodes; i++) {
            m_of_f(L->gmtx0 + 12u * i, L->F[i]);
            have[i] = 1;
        }
    }
    for (i = 0; i < L->nn; i++) {
        double N[12], Np[12], inv[12], loc[12];
        int32_t p = L->parent[i];
        m_of_f(cpu->node_mtx + 12u * i, N);
        if (have[i] == 1) {
            L->nflags[i] |= SA1_POSE_NODE_DRAWN;
            continue;
        }
        if (L->skin || first_drawn < 0) {
            /* the CPU frame at the drawn root */
            double C[12];
            m_of_f(cpu->geom.node_matrices + 12u * i, C);
            C[3] += shift[0];
            C[7] += shift[1];
            C[11] += shift[2];
            if (have[i] == 2) {
                /* a skin part's node: the part's origin */
                C[3] = L->F[i][3];
                C[7] = L->F[i][7];
                C[11] = L->F[i][11];
                L->nflags[i] |= SA1_POSE_NODE_DRAWN | SA1_POSE_NODE_SKIN;
            }
            memcpy(L->F[i], C, sizeof C);
            continue;
        }
        if (p >= 0) {
            m_of_f(cpu->node_mtx + 12u * (uint32_t)p, Np);
            if (m_inv(Np, inv)) {
                m_mul(inv, N, loc);
                m_mul(L->F[p], loc, L->F[i]);
                continue;
            }
        } else {
            /* a root that drew nothing: where its first drawn descendant puts it */
            double Nd[12];
            m_of_f(cpu->node_mtx + 12u * (uint32_t)first_drawn, Nd);
            if (m_inv(Nd, inv)) {
                m_mul(inv, N, loc);
                m_mul(L->F[first_drawn], loc, L->F[i]);
                continue;
            }
        }
        {
            double C[12];
            m_of_f(cpu->geom.node_matrices + 12u * i, C);
            C[3] += shift[0];
            C[7] += shift[1];
            C[11] += shift[2];
            memcpy(L->F[i], C, sizeof C);
        }
    }
}


/* the writer's locals (SA1 units): drawn against a drawn parent, else the CPU pose's; the root against the model's root. A node whose
 * frame is a model's drawn in its place (fplace) takes the CPU pose's: the motion's turn there, the position the node's own model
 * has (the part's own position stays the part's when the pose is played with it shown: no position key) */
static void pe_locals(sa1pe_layer *L, const sa1pe_view *v, const sa1_instance *cpu)
{
    uint32_t i;
    double a = PE_PI + (double)v->cpu_yaw, c = cos(a), s = sin(a), RootInv[12];
    m_ident(RootInv);
    /* the CPU evaluator's root turn Ry(pi + yaw) (sa1_pose_evaluate_ov), inverted */
    RootInv[0] = c;
    RootInv[2] = -s;
    RootInv[8] = s;
    RootInv[10] = c;
    for (i = 0; i < L->nn; i++) {
        int32_t p = L->parent[i];
        double N[12], Np[12], inv[12];
        if (p >= 0 && !L->skin && (L->nflags[i] & SA1_POSE_NODE_DRAWN) && (L->nflags[p] & SA1_POSE_NODE_DRAWN) && !L->fplace[i] &&
            m_inv(L->F[p], inv)) {
            m_mul(inv, L->F[i], L->L0[i]);      /* host frames: F = s A W, so F(p)^-1 F(i) = W(p)^-1 W(i) */
            continue;
        }
        m_of_f(cpu->node_mtx + 12u * i, N);
        if (p >= 0) {
            m_of_f(cpu->node_mtx + 12u * (uint32_t)p, Np);
            if (m_inv(Np, inv)) {
                m_mul(inv, N, L->L0[i]);
                continue;
            }
            sa1_pose_rest_local(L->cs, L->object, i, L->L0[i]);
        } else {
            m_mul(RootInv, N, L->L0[i]);
        }
    }
}

/* a model still without a node that the game drew on exactly one node's frame (by other code: E-102's arm parts, MEASURED within
   0.003 host units of the CPU frames of his nodes 36 and 37) rides on that node: within 0.01 SA1 units in the origin and 0.01 in
   each element of the turn (the host scale taken out), every other node at least 0.05 and ten times as far. Returns how many */
static uint32_t pe_ride_frames(sa1pe_layer *L, const sa1pe_view *v, double scale)
{
    uint32_t k, i, j, n = 0;
    if (v->cur == NULL || L->skin || !(scale > 0.0))
        return 0;
    for (k = 0; k < L->nm; k++) {
        const float *M = v->cur->node_mtx + 12u * k;
        double best = 1e300, second = 1e300;
        int32_t bn = -1;
        if (L->mnode[k] >= 0 || (v->cur->node_fl[k] & PE_EXCLUDE))
            continue;
        for (i = 0; i < L->nn; i++) {
            double s = 0.0;
            for (j = 0; j < 12u; j++) {
                double d = fabs((double)M[j] - L->F[i][j]) / scale;
                if (d > s)
                    s = d;
            }
            if (s < best) {
                second = best;
                best = s;
                bn = (int32_t)i;
            } else if (s < second) {
                second = s;
            }
        }
        if (bn >= 0 && best <= 0.01 && second >= 0.05 && second >= 10.0 * best) {
            L->mnode[k] = bn;
            L->mride[k] = 1u;
            n++;
        }
    }
    return n;
}

/* fix-b2-pose (2026-12-13; MEASURED by the verifier's root turn at every 5th pair of 600 pairs of play, research/b2/v-b2-pose, and
 * this repair's sweep with every upgrade's model shown, research/b2/fix-b2-pose): the models of the character's own draw still on
 * no node here. E-102's display 8C0CFACE draws after the body a head piece (three models) on the frame 8C0CBE00 computes for node 54,
 * turned about y, while he aims an arm (four models) on node 39's, turned a quarter about z, and the Jet Booster on node 30's; with
 * the Laser Blaster shown and not held the blaster's two parts are linked into his tree only around the body's draw; Amy's display
 * 8C0DA106 draws the Warrior Feather on node 22's frame moved 0.1 along its z. (0) A model drawn inside the body's own draw (between
 * two of the body's models by the same code, at the matrix depth the body's nodes keep) takes the place of a node of its depth among
 * the nodes the draw passed between those two (the nearest origin; none of its depth: their parent's), riding on it. (1) A model
 * whose frame origin lies within 0.01 SA1 units of a node's origin (every other node at least 0.05 away) rides on that node; of
 * nodes sharing that origin the deepest (the frame the game took passes through each of them: E-102's 51-52-54 and 31-32-39 give
 * 54 and 39, the nodes his code names). (2) A model whose frame turns as a node's does (each element within 0.01 SA1 units) with
 * its origin within 1 unit of the node's rides on it (the nearest; the deepest of equals). (3) A model drawn right after a riding
 * one by the same code, one matrix level deeper, is its child in Ninja's order (a parent before its children) and rides with it.
 * (4) The rest of a run of such models (consecutive in the draw, the same code, none of the body's own) ride with the run's placed
 * model whose frame origin is nearest, the nearest pair first. (5) A pair that drew nothing of the body (a spin ball: the game
 * draws the ball's own object, not the body): every model rides on the root, so the root's turn turns the figure. Not for a skin
 * but (5). Effects, fading copies, game objects, the board and the blob shadow (their models' draw flags) stay as drawn, and so
 * does a run with no model placed by (0) to (2). Before (0), (P): a display's pieces by the body object (pe_pieces). A model in
 * a node's place in the world's tree (mride 2) counts as the body's own here. After (4), (0') (fix-b2-pose second repair 2026-12-13,
 * MEASURED by v-b2-pose r4 and research/b2/fix-b2-pose/r5): a model (0) put on a node of its own depth that drew nothing of its own
 * stands in that node's place (an object the game links there for the draw only: E-102's shown blaster with every upgrade's model
 * shown, its second part 1.0 unit from the CPU pose's node 37; Amy's shown upgrade hammer while she swings it), so it is that
 * node's as a model in a node's place in the world's tree is (mride 2): the first such model of a node gives it its drawn frame
 * (the caller computes the frames again), the pivot the game turns the part about. With it E-102's nodes 36 and 37 keep the frames
 * his plain blaster gives them at every moment measured (37 moved only to the shown part's own origin), also while he aims, where
 * the CPU pose's frames there were up to 4.0 units and 0.94 rad off. cnt: (P) and (0) to (2), (3) and (4), (5), (0') */
#define PE_NOT_BODY (SA1_DRAW_EFFECT | SA1_DRAW_SHADOW | SA1_DRAW_OBJECT | SA1_DRAW_AFTERIMAGE | SA1_DRAW_BOARD)

/* (P) fourth relaunch 2026-12-13 (READ sadc src/1st_read/code_8C0CFACE.c, E-102's display; MEASURED research/b2/b2-pose/relaunch3
 * r3_diag2, every 4th pair of 600 with every upgrade's model shown): after the body the display draws the head piece (three
 * models) on the matrix 8C0CBE00 keeps for node 54 (exactly its frame) and the Jet Booster on the one for node 30, turned a half
 * turn about z, moved 1.25 units along x and 1.0 to 1.5 along y (the hover) and turned by the jet's angles (up to 0.35 off the
 * half turn), so no frame rule finds 30 (the run's rule (4) hung it on the head's 54); at his first drawn pair those matrices are
 * not computed yet (all zero: the pieces collapse to a point, on no node). These models ride on the node the display names. */
static const struct pe_piece {
    uint32_t body;                          /* the body object (physical) */
    uint32_t model;                         /* the piece's model (physical) */
    int32_t node;
} pe_pieces[] = {
    { 0x0C42CC34u, 0x0C431460u, 54 },       /* E-102's head piece */
    { 0x0C42CC34u, 0x0C431148u, 54 },
    { 0x0C42CC34u, 0x0C430EACu, 54 },
    { 0x0C42CC34u, 0x0C43099Cu, 30 },       /* the Jet Booster */
};

static sa1_status pe_place_foreign(const sa1_context *ctx, sa1pe_layer *L, const sa1pe_view *v, double scale, uint32_t cnt[4])
{
    const sa1_meshbuf *m = v->cur;
    uint8_t *excl, *bydraw;
    int32_t *vm;
    uint32_t k, i, t, placed = 0;
    cnt[0] = cnt[1] = cnt[2] = cnt[3] = 0;
    if (m == NULL || L->nm == 0 || L->nn == 0 || !(scale > 0.0))
        return SA1_OK;
    excl = (uint8_t *)sa1_mem_array(ctx, (size_t)L->nm + 1u, 1);
    bydraw = (uint8_t *)sa1_mem_array(ctx, (size_t)L->nm + 1u, 1);
    vm = (int32_t *)sa1_mem_array(ctx, (size_t)m->nv + 1u, sizeof(int32_t));
    if (excl == NULL || bydraw == NULL || vm == NULL) {
        sa1_mem_free(ctx, excl);
        sa1_mem_free(ctx, bydraw);
        sa1_mem_free(ctx, vm);
        return SA1_ERR_OUT_OF_MEMORY;
    }
    for (i = 0; i < m->nv; i++)
        vm[i] = -1;
    for (k = 0; k < L->nm; k++) {
        uint32_t v0 = L->mv[2u * k], n = L->mv[2u * k + 1u];
        excl[k] = (uint8_t)((m->node_fl[k] & PE_EXCLUDE) != 0u);
        for (i = v0; i < v0 + n && i < m->nv; i++)
            vm[i] = (int32_t)k;
        if (L->mnode[k] >= 0)
            placed++;
    }
    for (i = 0; i < m->ndraw; i++) {
        const sa1_draw *d = &m->draws[i];
        if (d->prim != SA1_PRIM_TRIANGLES || !(d->flags & PE_NOT_BODY))
            continue;
        for (t = d->first; t < d->first + d->count && t < m->nt; t++) {
            uint32_t c = m->idx[3u * t];
            if (c < m->nv && vm[c] >= 0)
                excl[vm[c]] = 1u;
        }
    }
    if (placed == 0) {
        /* (5) nothing of the body drawn: the figure turns with the root */
        for (k = 0; k < L->nm; k++) {
            if (excl[k])
                continue;
            L->mnode[k] = 0;
            L->mride[k] = 1u;
            cnt[2]++;
        }
    } else if (!L->skin) {
        {
            /* (P) a display's pieces by the body object */
            uint32_t j, body = SA1_VEC(L->cs->objects, sa1_object)[L->object].addr & 0x1FFFFFFFu;
            for (k = 0; k < L->nm; k++) {
                uint32_t mm = m->node_model[k] & 0x1FFFFFFFu;
                if (L->mnode[k] >= 0 || excl[k])
                    continue;
                for (j = 0; j < (uint32_t)(sizeof pe_pieces / sizeof pe_pieces[0]); j++) {
                    if (pe_pieces[j].body != body || pe_pieces[j].model != mm || (uint32_t)pe_pieces[j].node >= L->nn)
                        continue;
                    L->mnode[k] = pe_pieces[j].node;
                    L->mride[k] = 1u;
                    cnt[0]++;
                    break;
                }
            }
        }
        /* (0) inside the body's own draw: a node's place */
        for (k = 0; k < L->nm && m->node_depth != NULL; k++) {
            const float *M = m->node_mtx + 12u * k;
            int32_t pp = -1, pn = -1, na, nb, c, tdep, bn = -1, pass;
            uint32_t j;
            double bd = 1e300;
            if (L->mnode[k] >= 0 || excl[k])
                continue;
            for (j = k; j-- > 0u;)
                if (L->mnode[j] >= 0 && L->mride[j] != 1u) {
                    pp = (int32_t)j;
                    break;
                }
            for (j = k + 1u; j < L->nm; j++)
                if (L->mnode[j] >= 0 && L->mride[j] != 1u) {
                    pn = (int32_t)j;
                    break;
                }
            if (pp < 0 || pn < 0 ||
                (m->node_exec != NULL && (m->node_exec[pp] != m->node_exec[k] || m->node_exec[pn] != m->node_exec[k])))
                continue;
            na = L->mnode[pp];
            nb = L->mnode[pn];
            c = (int32_t)m->node_depth[pp] - (int32_t)L->depth[na];
            if (na >= nb || (int32_t)m->node_depth[pn] - (int32_t)L->depth[nb] != c)
                continue;
            tdep = (int32_t)m->node_depth[k] - c;
            for (pass = 0; pass < 2 && bn < 0; pass++) {
                /* pass 0: a node of its depth the draw passed; pass 1: one of their parents' depth on the draw's way */
                int32_t want = tdep - pass;
                for (i = (uint32_t)na; i < (uint32_t)nb; i++) {
                    double dx, dy, dz, d;
                    if ((int32_t)L->depth[i] != want || (pass == 0 && i == (uint32_t)na))
                        continue;
                    dx = (double)M[3] - L->F[i][3];
                    dy = (double)M[7] - L->F[i][7];
                    dz = (double)M[11] - L->F[i][11];
                    d = dx * dx + dy * dy + dz * dz;
                    if (d < bd) {
                        bd = d;
                        bn = (int32_t)i;
                    }
                }
                if (pass == 1) {
                    int32_t q;
                    for (q = L->parent[na]; q >= 0; q = L->parent[q]) {
                        double dx, dy, dz, d;
                        if ((int32_t)L->depth[q] != want)
                            continue;
                        dx = (double)M[3] - L->F[q][3];
                        dy = (double)M[7] - L->F[q][7];
                        dz = (double)M[11] - L->F[q][11];
                        d = dx * dx + dy * dy + dz * dz;
                        if (d < bd) {
                            bd = d;
                            bn = q;
                        }
                    }
                }
            }
            if (bn >= 0) {
                L->mnode[k] = bn;
                L->mride[k] = 1u;
                bydraw[k] = (uint8_t)((int32_t)L->depth[bn] == tdep);   /* pass 0: a node of its own depth */
                cnt[0]++;
            }
        }
        /* (1) on a node's origin */
        for (k = 0; k < L->nm; k++) {
            const float *M = m->node_mtx + 12u * k;
            double second = 1e300;
            int32_t bn = -1;
            if (L->mnode[k] >= 0 || excl[k])
                continue;
            for (i = 0; i < L->nn; i++) {
                double dx = (double)M[3] - L->F[i][3], dy = (double)M[7] - L->F[i][7], dz = (double)M[11] - L->F[i][11];
                double d = sqrt(dx * dx + dy * dy + dz * dz) / scale;
                if (!(d <= 0.01)) {
                    if (d < second)
                        second = d;
                    continue;
                }
                if (bn < 0 || L->depth[i] > L->depth[bn] ||
                    (L->depth[i] == L->depth[bn] && (L->nflags[i] & SA1_POSE_NODE_DRAWN) && !(L->nflags[bn] & SA1_POSE_NODE_DRAWN)))
                    bn = (int32_t)i;
            }
            if (bn >= 0 && second >= 0.05) {
                L->mnode[k] = bn;
                L->mride[k] = 1u;
                cnt[0]++;
            }
        }
        /* (2) the frame turned as a node's, its origin near the node's */
        for (k = 0; k < L->nm; k++) {
            const float *M = m->node_mtx + 12u * k;
            int32_t bn = -1;
            double bd = 1e300;
            if (L->mnode[k] >= 0 || excl[k])
                continue;
            for (i = 0; i < L->nn; i++) {
                static const uint8_t el[9] = { 0, 1, 2, 4, 5, 6, 8, 9, 10 };
                double dx = (double)M[3] - L->F[i][3], dy = (double)M[7] - L->F[i][7], dz = (double)M[11] - L->F[i][11];
                double d = sqrt(dx * dx + dy * dy + dz * dz) / scale;
                uint32_t e;
                if (!(d <= 1.0) || d > bd + 1e-4)
                    continue;
                for (e = 0; e < 9u; e++)
                    if (!(fabs((double)M[el[e]] - L->F[i][el[e]]) / scale <= 0.01))
                        break;
                if (e < 9u)
                    continue;
                if (bn < 0 || d < bd - 1e-4 || L->depth[i] > L->depth[bn]) {
                    bd = d < bd ? d : bd;
                    bn = (int32_t)i;
                }
            }
            if (bn >= 0) {
                L->mnode[k] = bn;
                L->mride[k] = 1u;
                cnt[0]++;
            }
        }
        /* (3) the children in the draw, then (4) the rest of each run by the nearest placed origin, until nothing changes */
        for (;;) {
            uint32_t got = 0, a, b;
            for (k = 1; k < L->nm; k++) {
                if (L->mnode[k] >= 0 || excl[k] || L->mnode[k - 1u] < 0 || L->mride[k - 1u] != 1u || excl[k - 1u] ||
                    (m->node_exec != NULL && m->node_exec[k] != m->node_exec[k - 1u]) || m->node_depth == NULL ||
                    m->node_depth[k] != m->node_depth[k - 1u] + 1)
                    continue;
                L->mnode[k] = L->mnode[k - 1u];
                L->mride[k] = 1u;
                cnt[1]++;
                got++;
            }
            for (a = 0; a < L->nm; a = b) {
                uint32_t bt = 0, bs = 0;
                double bd = 1e300;
                b = a + 1u;
                if (excl[a] || (L->mnode[a] >= 0 && L->mride[a] != 1u))
                    continue;
                while (b < L->nm && !excl[b] && !(L->mnode[b] >= 0 && L->mride[b] != 1u) &&
                       (m->node_exec == NULL || m->node_exec[b] == m->node_exec[a]))
                    b++;
                for (k = a; k < b; k++) {
                    const float *P = m->node_mtx + 12u * k;
                    if (L->mnode[k] >= 0)
                        continue;
                    for (i = a; i < b; i++) {
                        const float *Q = m->node_mtx + 12u * i;
                        double dx, dy, dz, d;
                        if (L->mnode[i] < 0)
                            continue;
                        dx = (double)P[3] - Q[3];
                        dy = (double)P[7] - Q[7];
                        dz = (double)P[11] - Q[11];
                        d = dx * dx + dy * dy + dz * dz;
                        if (d < bd) {
                            bd = d;
                            bt = k;
                            bs = i;
                        }
                    }
                }
                if (bd < 1e300) {
                    L->mnode[bt] = L->mnode[bs];
                    L->mride[bt] = 1u;
                    cnt[1]++;
                    got++;
                    b = a;      /* the same run again: its nearest pair next */
                }
            }
            if (got == 0)
                break;
        }
        {
            /* (0') a model (0) put in the place of a node of its own depth that drew nothing of its own: that node's (mride 2) */
            for (k = 0; k < L->nm; k++) {
                int32_t nd = L->mnode[k];
                double f[12], fi[12];
                if (!bydraw[k] || nd < 0 || (uint32_t)nd >= L->nn || L->mride[k] != 1u || (L->nflags[nd] & SA1_POSE_NODE_DRAWN) ||
                    L->dplace[nd])
                    continue;
                m_of_f(m->node_mtx + 12u * k, f);
                if (!m_inv(f, fi))
                    continue;           /* a frame the game had not computed (all zero) is none */
                L->mride[k] = 2u;
                L->dplace[nd] = 1u;
                cnt[3]++;
            }
        }
    }
    sa1_mem_free(ctx, excl);
    sa1_mem_free(ctx, bydraw);
    sa1_mem_free(ctx, vm);
    return SA1_OK;
}
#if defined(SA1_API_POSE_EDIT)
/* the layer of `id` or why there is none */
static sa1_status pe_get(sa1_context *ctx, sa1_character_id id, sa1pe_layer **out)
{
    uint32_t *rg = NULL;
    sa1pe_layer **slot;
    *out = NULL;
    if (ctx == NULL)
        return SA1_ERR_INVALID_ARGUMENT;
    slot = sa1pe_slot_of(ctx, id, &rg);
    if (slot == NULL)
        return SA1_ERR_NOT_FOUND;
    if (*slot == NULL)
        return sa1_refuse(ctx, SA1_ERR_UNSUPPORTED, SA1_LOG_DEBUG, "pose edits: character %d has no layer begun "
                          "(sa1_character_pose_begin)", (int)id);
    *out = *slot;
    return SA1_OK;
}

static int32_t pe_count_matches(const sa1_charset *cs, int32_t object, const sa1_meshbuf *m)
{
    uint32_t k;
    int32_t n = 0;
    if (object < 0 || (uint32_t)object >= cs->objects.count)
        return -1;
    for (k = 0; k < m->nn; k++)
        if (!(m->node_fl[k] & PE_EXCLUDE) && sa1_pose_node_of_model(cs, object, m->node_model[k]) >= 0)
            n++;
    return n;
}

sa1_status sa1_character_pose_begin(sa1_context *ctx, sa1_character_id id)
{
    sa1pe_view v, vv;
    sa1pe_layer *L, **slot;
    uint32_t *rg = NULL, i, k, ndrawn = 0, paired, unpaired = 0, nframe;
    const sa1_object *o;
    sa1_instance cpu;
    sa1_status st;
    double pm[3], pw[3];
    float pf[3], ph[3];
    if (ctx == NULL)
        return SA1_ERR_INVALID_ARGUMENT;
    slot = sa1pe_slot_of(ctx, id, &rg);
    if (slot == NULL)
        return SA1_ERR_NOT_FOUND;
    if (*slot != NULL)
        return SA1_OK;                      /* a layer is kept as it is */
    st = sa1pe_view_of(ctx, id, &v);
    if (st != SA1_OK)
        return st;
    v.skin_file = v.skin != NULL && sa1k_test_file(v.skin) != NULL;
    if (v.create_flags & SA1_CREATE_QUESTION)
        return sa1_refuse(ctx, SA1_ERR_UNSUPPORTED, SA1_LOG_DEBUG, "pose edits: character %d is the question mark: no body "
                          "to pose", (int)id);
    if (v.skin_file)
        return sa1_refuse(ctx, SA1_ERR_UNSUPPORTED, SA1_LOG_INFO, "pose edits: character %d wears a custom skin from files: "
                          "posing a custom skin is not in this build yet (its parts are stitched and planted by its own "
                          "steps; RY.8)", (int)id);
    if (v.base == NULL || v.base->num_triangles == 0)
        return sa1_refuse(ctx, SA1_ERR_UNSUPPORTED, SA1_LOG_DEBUG, "pose edits: character %d has drawn nothing yet", (int)id);
    L = (sa1pe_layer *)sa1_mem_alloc(ctx, sizeof *L);
    if (L == NULL)
        return SA1_ERR_OUT_OF_MEMORY;
    L->id = id;
    L->cs = v.cs;
    L->kind = v.kind;
    L->skin = v.skin != NULL;
    L->rgen = rg;
    /* the body object: a skin follows Sonic's body; a pair's draws pick the object most of them belong to */
    L->object = v.object;
    if (L->skin) {
        L->object = v.cs->main_object;
    } else if (v.cur) {
        int32_t a = pe_count_matches(v.cs, v.object, v.cur), b = pe_count_matches(v.cs, v.cs->main_object, v.cur);
        if (b > a)
            L->object = v.cs->main_object;
    }
    if (L->object < 0 || (uint32_t)L->object >= v.cs->objects.count) {
        sa1pe_layer_free(ctx, L);
        return sa1_fail(ctx, SA1_ERR_NOT_LOADED, "pose edits: character %d: no body object loaded", (int)id);
    }
    o = &SA1_VEC(v.cs->objects, sa1_object)[L->object];
    L->nn = o->num_nodes;
    if (L->nn == 0 || L->nn > PE_MAX) {
        sa1pe_layer_free(ctx, L);
        return sa1_fail(ctx, SA1_ERR_LIMIT, "pose edits: character %d: a body of %u nodes (at most %u)", (int)id,
                        (unsigned)o->num_nodes, (unsigned)PE_MAX);
    }
    for (i = 0; i < L->nn; i++) {
        int32_t p = o->nodes[i].parent;
        L->parent[i] = (p >= 0 && (uint32_t)p < i) ? p : -1;
        L->depth[i] = L->parent[i] >= 0 ? L->depth[L->parent[i]] + 1 : 0;
        q_ident(L->q[i]);
        m_ident(L->D[i]);
    }
    st = pe_alloc_copy(ctx, L, &v);
    if (st == SA1_OK)
        st = pe_models(ctx, L, &v, o);
    L->gcpu = v.cur == NULL;
    if (st != SA1_OK) {
        sa1pe_layer_free(ctx, L);
        return st;
    }
    /* the CPU pose of the body object (its motion where it is the drawn object's) for the frames that drew nothing */
    vv = v;
    vv.object = L->object;
    if (L->object != v.object)
        vv.motion = -1;
    memset(&cpu, 0, sizeof cpu);
    st = sa1_instance_alloc(ctx, v.cs, &cpu);
    if (st != SA1_OK) {
        /* sa1_instance_alloc has freed what it took (its pointers are not cleared: no second free; v-b2-pose r4, LOW) */
        sa1pe_layer_free(ctx, L);
        return st;
    }
    st = sa1pe_cpu_pose(ctx, id, &vv, &cpu);
    if (st != SA1_OK) {
        sa1_instance_free(ctx, &cpu);
        sa1pe_layer_free(ctx, L);
        return st;
    }
    pe_frames(L, &v, &cpu);
    pe_locals(L, &v, &cpu);
    nframe = pe_ride_frames(L, &v, (double)ctx->coords.scale);
    {
        uint32_t cnt[4];
        st = pe_place_foreign(ctx, L, &v, (double)ctx->coords.scale, cnt);
        if (st != SA1_OK) {
            sa1_instance_free(ctx, &cpu);
            sa1pe_layer_free(ctx, L);
            return st;
        }
        L->norig = cnt[0];
        L->nhang = cnt[1];
        L->nball = cnt[2];
        L->ndplace = cnt[3];
        if (cnt[3]) {
            /* (0'): the frames again, those nodes framed by the models drawn in their places and their descendants from them */
            pe_frames(L, &v, &cpu);
            pe_locals(L, &v, &cpu);
        }
    }
    sa1_instance_free(ctx, &cpu);
    /* the weld pass's view: a node's first drawn model, when it holds the model's points */
    L->welds = !L->skin;
    for (i = 0; i < L->nn; i++) {
        L->vbase[i] = PE_NONE;
        L->npts[i] = 0;
    }
    for (k = 0; k < L->nm && L->welds; k++) {
        int32_t nd = L->mnode[k], mi;
        if (nd < 0 || L->mride[k] || L->vbase[nd] != PE_NONE)
            continue;
        mi = o->nodes[nd].model;
        if (mi >= 0 && (uint32_t)mi < v.cs->models.count &&
            SA1_VEC(v.cs->models, sa1_model)[mi].num_points == L->mv[2u * k + 1u]) {
            L->vbase[nd] = L->mv[2u * k];
            L->npts[nd] = L->mv[2u * k + 1u];
        }
    }
    /* fix-b2-pose second repair 2026-12-13 (v-b2-pose r4, LOW; MEASURED research/b2/fix-b2-pose/r5): then, for a node with none, the
       first model the world's tree holds in its place (mride 2) on the same terms: as many points as the node's model, so the welds'
       pairs index the same points. The game's weld pass runs on its tree as linked (Sonic's upgrade parts are linked before it, READ
       sadc src/1st_read/code_8C0A77BC.c): a welded point of the ring in Sonic's node 29's place (23 points as his node's model has)
       follows a turn of 29 or 27 as the game moves it (0.377 host units off before); a part of another count is not taken (the
       charset keeps only the welds of its own tree: with Tails' toe in node 39's place, 16 points against 14, the node's welds put
       its points 1.8 units off). Never a model put in a node's place by its draw ((0'): linked only around the draw, after that pass) */
    for (k = 0; k < L->nm && L->welds; k++) {
        int32_t nd = L->mnode[k], mi;
        if (nd < 0 || L->mride[k] != 2u || L->vbase[nd] != PE_NONE || L->dplace[nd])
            continue;
        mi = o->nodes[nd].model;
        if (mi >= 0 && (uint32_t)mi < v.cs->models.count &&
            SA1_VEC(v.cs->models, sa1_model)[mi].num_points == L->mv[2u * k + 1u]) {
            L->vbase[nd] = L->mv[2u * k];
            L->npts[nd] = L->mv[2u * k + 1u];
        }
    }
    for (i = 0; i < L->nn; i++)
        if (L->nflags[i] & SA1_POSE_NODE_DRAWN)
            ndrawn++;
    /* the mirror pairs and the plane in the picture's host axes (the model's turned by the drawn yaw, as the evaluator turns it) */
    paired = pe_mirror_pairs(ctx, v.cs, L->object, L->nn, L->parent, L->depth, L->mirror, pm);
    {
        double a = PE_PI + (double)v.root_yaw, c = cos(a), s = sin(a), l;
        pw[0] = c * pm[0] + s * pm[2];
        pw[1] = pm[1];
        pw[2] = -s * pm[0] + c * pm[2];
        pf[0] = (float)pw[0];
        pf[1] = (float)pw[1];
        pf[2] = (float)pw[2];
        sa1_to_host_dir(ctx, pf, ph);
        l = sqrt((double)ph[0] * ph[0] + (double)ph[1] * ph[1] + (double)ph[2] * ph[2]);
        for (k = 0; k < 3u; k++)
            L->plane_n[k] = l > 1e-12 ? ph[k] / l : (k == 2u ? 1.0 : 0.0);
    }
    for (i = 0; i < 9u; i++)
        L->A[i] = ctx->coords.axis[i];
    for (i = 0; i < L->nn; i++)
        if (L->mirror[i] < 0)
            unpaired++;
    (void)paired;
    pe_apply(L);
    *slot = L;
    {
        char ball[96];
        ball[0] = 0;
        if (L->nball)
            snprintf(ball, sizeof ball, "; nothing of the body drawn (a ball): %u models turn with the root", (unsigned)L->nball);
        sa1_log(ctx, SA1_LOG_INFO, "pose edits: character %d (%s%s): posing began, %u nodes (%u with a drawn frame), %u nodes in "
                "mirror pairs, %u without a partner; models found in the world's tree %u (and %u in a node's place, %u riding), on a "
                "node's frame %u, on a node by their draw %u (%u of them in a node's place, and %u hanging on them)%s%s",
                (int)id, sa1_character_name(v.kind) ? sa1_character_name(v.kind) : "?", L->skin ? ", a skin" : "", (unsigned)L->nn,
                (unsigned)ndrawn, (unsigned)(L->nn - unpaired), (unsigned)unpaired, (unsigned)L->nlive, (unsigned)L->nplace,
                (unsigned)L->nride, (unsigned)nframe, (unsigned)L->norig, (unsigned)L->ndplace, (unsigned)L->nhang, ball,
                v.skin_flying ? "; the skin draws a flown row: its parts turn about their own joints" : "");
    }
    return SA1_OK;
}

sa1_status sa1_character_pose_turn(sa1_context *ctx, sa1_character_id id, uint32_t node, const float axis[3], float radians)
{
    sa1pe_layer *L;
    sa1_status st = pe_get(ctx, id, &L);
    double a[3], b[3], h[4], l, s;
    int32_t p;
    if (st != SA1_OK)
        return st;
    if (node >= L->nn)
        return sa1_fail(ctx, SA1_ERR_NOT_FOUND, "pose edits: node %u out of range (%u nodes)", (unsigned)node, (unsigned)L->nn);
    if (axis == NULL || !fin3(axis) || !sa1_finite(radians))
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "pose edits: an axis or an angle that is not finite");
    a[0] = axis[0];
    a[1] = axis[1];
    a[2] = axis[2];
    l = sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
    if (!(l > 1e-12) || !(l < 1e30))
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "pose edits: a zero axis");
    a[0] /= l;
    a[1] /= l;
    a[2] /= l;
    /* the axis in the picture's axes under the parent's delta (the turn rides on the parent's) */
    p = L->parent[node];
    if (p >= 0 && L->moved[p]) {
        const double *d = L->D[p];
        b[0] = d[0] * a[0] + d[4] * a[1] + d[8] * a[2];
        b[1] = d[1] * a[0] + d[5] * a[1] + d[9] * a[2];
        b[2] = d[2] * a[0] + d[6] * a[1] + d[10] * a[2];
    } else {
        memcpy(b, a, sizeof b);
    }
    s = sin(0.5 * (double)radians);
    h[0] = b[0] * s;
    h[1] = b[1] * s;
    h[2] = b[2] * s;
    h[3] = cos(0.5 * (double)radians);
    q_mul(h, L->q[node], L->q[node]);
    if (!q_norm(L->q[node]))
        q_ident(L->q[node]);
    pe_apply(L);
    return SA1_OK;
}

sa1_status sa1_character_pose_set(sa1_context *ctx, sa1_character_id id, uint32_t node, const float quat[4])
{
    sa1pe_layer *L;
    sa1_status st = pe_get(ctx, id, &L);
    double q[4];
    if (st != SA1_OK)
        return st;
    if (node >= L->nn)
        return sa1_fail(ctx, SA1_ERR_NOT_FOUND, "pose edits: node %u out of range (%u nodes)", (unsigned)node, (unsigned)L->nn);
    if (quat == NULL || !sa1_finite(quat[0]) || !sa1_finite(quat[1]) || !sa1_finite(quat[2]) || !sa1_finite(quat[3]))
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "pose edits: a turn that is not finite");
    q[0] = quat[0];
    q[1] = quat[1];
    q[2] = quat[2];
    q[3] = quat[3];
    if (!q_norm(q))
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "pose edits: a zero quaternion");
    if (fabs(q[0]) < 1e-12 && fabs(q[1]) < 1e-12 && fabs(q[2]) < 1e-12)
        q_ident(q);
    memcpy(L->q[node], q, sizeof q);
    pe_apply(L);
    return SA1_OK;
}

sa1_status sa1_character_pose_nodes(const sa1_context *ctx, sa1_character_id id, sa1_pose_node *out, uint32_t cap, uint32_t *count)
{
    uint32_t *rg = NULL, i, stride;
    sa1pe_layer **slot, *L;
    if (count != NULL)
        *count = 0;
    if (ctx == NULL || count == NULL || (cap && out == NULL))
        return SA1_ERR_INVALID_ARGUMENT;
    slot = sa1pe_slot_of(ctx, id, &rg);
    if (slot == NULL)
        return SA1_ERR_NOT_FOUND;
    L = *slot;
    if (L == NULL)
        return SA1_ERR_UNSUPPORTED;
    stride = cap ? out[0].struct_size : 0u;
    if (cap && stride == 0u)
        stride = sizeof(sa1_pose_node);     /* struct_size not set: this header's */
    /* fix-b2-pose (2026-12-13): a stride shorter than this header's struct, or not a multiple of 4, is refused (as
     * sa1_coladapt's struct_size), never taken as this header's: a short stride wrote past the caller's array */
    if (cap && (stride < offsetof(sa1_pose_node, turn) + sizeof out[0].turn || (stride & 3u) != 0u))
        return SA1_ERR_INVALID_ARGUMENT;
    *count = L->nn;
    for (i = 0; i < cap && i < L->nn; i++) {
        sa1_pose_node n;
        const double *d = L->D[i], *o = L->F[i];
        memset(&n, 0, sizeof n);
        n.struct_size = sizeof n;
        n.parent = L->parent[i];
        n.mirror = L->mirror[i];
        n.flags = L->nflags[i] | (L->edited[i] ? SA1_POSE_NODE_EDITED : 0u);
        n.origin[0] = (float)(d[0] * o[3] + d[1] * o[7] + d[2] * o[11] + d[3]);
        n.origin[1] = (float)(d[4] * o[3] + d[5] * o[7] + d[6] * o[11] + d[7]);
        n.origin[2] = (float)(d[8] * o[3] + d[9] * o[7] + d[10] * o[11] + d[11]);
        n.turn[0] = (float)L->q[i][0];
        n.turn[1] = (float)L->q[i][1];
        n.turn[2] = (float)L->q[i][2];
        n.turn[3] = (float)L->q[i][3];
        memcpy((uint8_t *)out + (size_t)i * stride, &n, stride < sizeof n ? stride : sizeof n);
    }
    return cap < L->nn ? SA1_ERR_BUFFER_TOO_SMALL : SA1_OK;
}

sa1_status sa1_character_pose_mirror(sa1_context *ctx, sa1_character_id id, uint32_t node)
{
    sa1pe_layer *L;
    sa1_status st = pe_get(ctx, id, &L);
    uint32_t i;
    if (st != SA1_OK)
        return st;
    if (node == SA1_POSE_ALL) {
        double nq[PE_MAX][4];
        for (i = 0; i < L->nn; i++) {
            int32_t j = L->mirror[i];
            if (j < 0)
                memcpy(nq[i], L->q[i], sizeof nq[i]);
            else
                q_reflect(L->q[j], L->plane_n, nq[i]);
        }
        for (i = 0; i < L->nn; i++) {
            memcpy(L->q[i], nq[i], sizeof nq[i]);
            if (q_is_ident(L->q[i]) || (fabs(L->q[i][0]) < 1e-12 && fabs(L->q[i][1]) < 1e-12 && fabs(L->q[i][2]) < 1e-12))
                q_ident(L->q[i]);
        }
        pe_apply(L);
        return SA1_OK;
    }
    if (node >= L->nn)
        return sa1_fail(ctx, SA1_ERR_NOT_FOUND, "pose edits: node %u out of range (%u nodes)", (unsigned)node, (unsigned)L->nn);
    if (L->mirror[node] < 0)
        return sa1_refuse(ctx, SA1_ERR_UNSUPPORTED, SA1_LOG_DEBUG, "pose edits: node %u has no mirror partner", (unsigned)node);
    {
        double r[4];
        q_reflect(L->q[node], L->plane_n, r);
        if (fabs(r[0]) < 1e-12 && fabs(r[1]) < 1e-12 && fabs(r[2]) < 1e-12)
            q_ident(r);
        memcpy(L->q[L->mirror[node]], r, sizeof r);
    }
    pe_apply(L);
    return SA1_OK;
}

sa1_status sa1_character_pose_reset(sa1_context *ctx, sa1_character_id id, uint32_t node)
{
    sa1pe_layer *L;
    sa1_status st = pe_get(ctx, id, &L);
    uint32_t i;
    if (st != SA1_OK)
        return st;
    if (node == SA1_POSE_ALL) {
        for (i = 0; i < L->nn; i++)
            q_ident(L->q[i]);
    } else if (node < L->nn) {
        q_ident(L->q[node]);
    } else {
        return sa1_fail(ctx, SA1_ERR_NOT_FOUND, "pose edits: node %u out of range (%u nodes)", (unsigned)node, (unsigned)L->nn);
    }
    pe_apply(L);
    return SA1_OK;
}

sa1_status sa1_character_pose_end(sa1_context *ctx, sa1_character_id id)
{
    uint32_t *rg = NULL;
    sa1pe_layer **slot;
    if (ctx == NULL)
        return SA1_ERR_INVALID_ARGUMENT;
    slot = sa1pe_slot_of(ctx, id, &rg);
    if (slot == NULL)
        return SA1_ERR_NOT_FOUND;
    if (*slot != NULL) {
        sa1pe_layer_free(ctx, *slot);
        *slot = NULL;
        if (rg != NULL)
            (*rg)++;
    }
    return SA1_OK;
}
/* ---- the writer (gsa1_100_photo.md 6.2, 6.9) -------------------------------------------------------------------------- */
static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void wr16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void wrf(uint8_t *p, float f)
{
    uint32_t u;
    memcpy(&u, &f, sizeof u);
    wr32(p, u);
}

/* an angle in radians as the game's 32-bit angle, wrapped into one turn (-32768 .. 32767) */
static int32_t pe_bams(double rad)
{
    double x = floor(rad * (65536.0 / (2.0 * PE_PI)) + 0.5);
    int64_t v;
    if (!(x == x) || x > 1e12 || x < -1e12)
        return 0;
    v = (int64_t)x % 65536;
    if (v < -32768)
        v += 65536;
    if (v > 32767)
        v -= 65536;
    return (int32_t)v;
}

/* Gram-Schmidt of the columns of a 3x3 (row-major), into r; 0 when degenerate */
static int pe_ortho(const double m[9], double r[9])
{
    double c[3][3];
    int j, k;
    for (j = 0; j < 3; j++)
        for (k = 0; k < 3; k++)
            c[j][k] = m[3 * k + j];
    for (j = 0; j < 3; j++) {
        double l;
        int i;
        for (i = 0; i < j; i++) {
            double d = c[j][0] * c[i][0] + c[j][1] * c[i][1] + c[j][2] * c[i][2];
            for (k = 0; k < 3; k++)
                c[j][k] -= d * c[i][k];
        }
        l = sqrt(c[j][0] * c[j][0] + c[j][1] * c[j][1] + c[j][2] * c[j][2]);
        if (!(l > 1e-12))
            return 0;
        for (k = 0; k < 3; k++)
            c[j][k] /= l;
    }
    for (j = 0; j < 3; j++)
        for (k = 0; k < 3; k++)
            r[3 * k + j] = c[j][k];
    return 1;
}

static void mul33(const double a[9], const double b[9], double r[9])
{
    double t[9];
    int i, j;
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            t[3 * i + j] = a[3 * i] * b[j] + a[3 * i + 1] * b[3 + j] + a[3 * i + 2] * b[6 + j];
    memcpy(r, t, sizeof t);
}

static void tr33(const double a[9], double r[9])
{
    int i, j;
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            r[3 * i + j] = a[3 * j + i];
}

/* one node's pose: its angles (BAMS, x y z), position and scale as the motion keys them */
typedef struct pe_key {
    int32_t ang[3];
    float pos[3], scl[3];
    int pos_list, scl_diff;
} pe_key;

static void pe_node_key(const sa1pe_layer *L, uint32_t i, pe_key *k)
{
    const sa1_node *nd = &SA1_VEC(L->cs->objects, sa1_object)[L->object].nodes[i];
    double lin[9], R[9], Rq[9], At[9], U[9], Ut[9], T[9], E[9], M[9], s[3], rest_p[3], rest_s[3], a = 0, b = 0, g = 0;
    const double *l0 = L->L0[i];
    int j;
    /* the turn in the node's own axes: U^T (A^T Rq A) U, U the node's SA1 frame made orthonormal */
    q_mat(L->q[i], Rq);
    tr33(L->A, At);
    mul33(At, Rq, T);
    mul33(T, L->A, T);
    for (j = 0; j < 3; j++) {
        lin[3 * j] = L->F[i][4 * j];
        lin[3 * j + 1] = L->F[i][4 * j + 1];
        lin[3 * j + 2] = L->F[i][4 * j + 2];
    }
    mul33(At, lin, lin);
    if (!pe_ortho(lin, U)) {
        U[0] = U[4] = U[8] = 1.0;
        U[1] = U[2] = U[3] = U[5] = U[6] = U[7] = 0.0;
    }
    tr33(U, Ut);
    mul33(Ut, T, E);
    mul33(E, U, E);
    /* the local as drawn times the turn */
    for (j = 0; j < 3; j++) {
        M[3 * j] = l0[4 * j];
        M[3 * j + 1] = l0[4 * j + 1];
        M[3 * j + 2] = l0[4 * j + 2];
    }
    mul33(M, E, M);
    for (j = 0; j < 3; j++) {
        s[j] = sqrt(M[j] * M[j] + M[3 + j] * M[3 + j] + M[6 + j] * M[6 + j]);
        if (!(s[j] > 1e-12))
            s[j] = 1.0;
    }
    for (j = 0; j < 3; j++) {
        R[3 * j] = M[3 * j] / s[0];
        R[3 * j + 1] = M[3 * j + 1] / s[1];
        R[3 * j + 2] = M[3 * j + 2] / s[2];
    }
    if (!pe_ortho(R, R)) {
        R[0] = R[4] = R[8] = 1.0;
        R[1] = R[2] = R[3] = R[5] = R[6] = R[7] = 0.0;
    }
    if (nd->flags & SA1_EVAL_ZXY_ANG) {
        /* Ry(b) Rx(a) Rz(g) */
        double sa = -R[5];
        sa = sa > 1.0 ? 1.0 : (sa < -1.0 ? -1.0 : sa);
        a = asin(sa);
        if (fabs(cos(a)) > 1e-9) {
            b = atan2(R[2], R[8]);
            g = atan2(R[3], R[4]);
        } else {
            g = 0.0;
            b = atan2(-R[6], R[0]);
        }
    } else {
        /* Rz(g) Ry(b) Rx(a) */
        double sb = -R[6];
        sb = sb > 1.0 ? 1.0 : (sb < -1.0 ? -1.0 : sb);
        b = asin(sb);
        if (fabs(cos(b)) > 1e-9) {
            a = atan2(R[7], R[8]);
            g = atan2(R[3], R[0]);
        } else {
            a = 0.0;
            g = atan2(-R[1], R[4]);
        }
    }
    k->ang[0] = pe_bams(a);
    k->ang[1] = pe_bams(b);
    k->ang[2] = pe_bams(g);
    for (j = 0; j < 3; j++) {
        rest_p[j] = (nd->flags & SA1_EVAL_UNIT_POS) ? 0.0 : nd->pos[j];
        rest_s[j] = (nd->flags & SA1_EVAL_UNIT_SCL) ? 1.0 : nd->scl[j];
    }
    k->pos[0] = (float)l0[3];
    k->pos[1] = (float)l0[7];
    k->pos[2] = (float)l0[11];
    k->pos_list = fabs(k->pos[0] - rest_p[0]) > 0.001 || fabs(k->pos[1] - rest_p[1]) > 0.001 || fabs(k->pos[2] - rest_p[2]) > 0.001;
    for (j = 0; j < 3; j++)
        k->scl[j] = (float)s[j];
    k->scl_diff = fabs(s[0] - rest_s[0]) > 0.001 || fabs(s[1] - rest_s[1]) > 0.001 || fabs(s[2] - rest_s[2]) > 0.001;
}

sa1_status sa1_character_pose_motion(sa1_context *ctx, sa1_character_id id, uint32_t frames, void *buf, size_t cap, size_t *len)
{
    sa1pe_layer *L;
    sa1_status st;
    pe_key *keys;
    uint32_t i, ch, type, lists = 0, scl_any = 0, mdata, motion, meta, size, o, ent;
    char desc[96];
    uint32_t dlen;
    uint8_t *w;
    if (len != NULL)
        *len = 0;
    st = pe_get(ctx, id, &L);
    if (st != SA1_OK)
        return st;
    if (len == NULL || (cap && buf == NULL))
        return SA1_ERR_INVALID_ARGUMENT;
    if (frames < 2u || frames > 600u)
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "pose edits: a pose of %u frames (2 to 600)", (unsigned)frames);
    keys = (pe_key *)sa1_mem_array(ctx, L->nn, sizeof(pe_key));
    if (keys == NULL)
        return SA1_ERR_OUT_OF_MEMORY;
    for (i = 0; i < L->nn; i++) {
        pe_node_key(L, i, &keys[i]);
        if (!fin3(keys[i].pos) || !fin3(keys[i].scl)) {
            sa1_mem_free(ctx, keys);
            return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "pose edits: node %u holds a value that is not finite", (unsigned)i);
        }
        scl_any |= (uint32_t)keys[i].scl_diff;
    }
    type = scl_any ? 0x7u : 0x3u;
    ch = scl_any ? 3u : 2u;
    for (i = 0; i < L->nn; i++)
        lists += 1u + (uint32_t)keys[i].pos_list + (scl_any && keys[i].scl_diff ? 1u : 0u);
    ent = 8u * ch;
    snprintf(desc, sizeof desc, "G-SA1 pose, %s, %u frames", sa1_character_name(L->kind) ? sa1_character_name(L->kind) : "?",
             (unsigned)frames);
    dlen = (uint32_t)strlen(desc);
    mdata = 20u + lists * 32u;
    motion = mdata + L->nn * ent;
    meta = motion + 12u;
    size = meta + 8u + dlen + 8u;
    *len = size;
    if (cap < size) {
        sa1_mem_free(ctx, keys);
        return SA1_ERR_BUFFER_TOO_SMALL;
    }
    w = (uint8_t *)buf;
    memset(w, 0, size);
    memcpy(w, "SAANIM", 6);
    w[6] = 0;
    w[7] = 2;
    wr32(w + 8, motion);
    wr32(w + 12, meta);
    wr32(w + 16, L->nn);                    /* bit 31 clear: 32-bit rotations */
    o = 20u;
    for (i = 0; i < L->nn; i++) {
        const pe_key *k = &keys[i];
        uint8_t *e = w + mdata + i * ent;
        uint32_t kf;
        /* position (only where it is not the model's own), rotation (always), scale (type 7, where it differs) */
        if (k->pos_list) {
            wr32(e + 0, o);
            wr32(e + 4u * ch, 2u);
            for (kf = 0; kf < 2u; kf++) {
                uint8_t *q = w + o + 16u * kf;
                wr32(q, kf ? frames - 1u : 0u);
                wrf(q + 4, k->pos[0]);
                wrf(q + 8, k->pos[1]);
                wrf(q + 12, k->pos[2]);
            }
            o += 32u;
        }
        wr32(e + 4, o);
        wr32(e + 4u * ch + 4u, 2u);
        for (kf = 0; kf < 2u; kf++) {
            uint8_t *q = w + o + 16u * kf;
            wr32(q, kf ? frames - 1u : 0u);
            wr32(q + 4, (uint32_t)k->ang[0]);
            wr32(q + 8, (uint32_t)k->ang[1]);
            wr32(q + 12, (uint32_t)k->ang[2]);
        }
        o += 32u;
        if (scl_any && k->scl_diff) {
            wr32(e + 8, o);
            wr32(e + 4u * ch + 8u, 2u);
            for (kf = 0; kf < 2u; kf++) {
                uint8_t *q = w + o + 16u * kf;
                wr32(q, kf ? frames - 1u : 0u);
                wrf(q + 4, k->scl[0]);
                wrf(q + 8, k->scl[1]);
                wrf(q + 12, k->scl[2]);
            }
            o += 32u;
        }
    }
    wr32(w + motion, mdata);
    wr32(w + motion + 4, frames);
    wr16(w + motion + 8, type);
    wr16(w + motion + 10, ch);              /* inp_fn: the channel count, no curve bits */
    memcpy(w + meta, "DESC", 4);
    wr32(w + meta + 4, dlen);
    memcpy(w + meta + 8, desc, dlen);
    memcpy(w + meta + 8 + dlen, "END", 3);  /* the fourth byte 0 */
    wr32(w + meta + 8 + dlen + 4, 0u);
    sa1_mem_free(ctx, keys);
    return SA1_OK;
}
#endif /* SA1_API_POSE_EDIT */