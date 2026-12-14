/*
 * sa1_skin_parts.c - the upgrade pieces, the aura file and the quills on a skin from files (lane b2-1c-parts; sa1_skin_parts.h says what and who calls it).
 *
 * Every hook only reads the world (sa1_capture_read through the pair's capture, the view's tables) and writes only into the meshbuf it is handed, the
 * wearer's own state (sk_parts_char) and the frame read-out's beta 1c fields of fc->frame. No rand(), no process static but the const code map, no FP state.
 * Matrices are sa1_skin_file.c's: 3x4, row-major, column vectors (m[4k + j] row k, column j; the translation at m[3], m[7], m[11]), SA1 space.
 */
#include "sa1_skin_parts.h"
#include "sa1_skin_pics.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define SP_MASK  0x1FFFFFFFu
#define SP_NONE  0xFFFFu

/* SonicMain's three swaps (code_8C0A77BC.c:948-960): the ring, the right shoe, the left shoe */
const sk_parts_swap_def sk_parts_swap_table[SK_PARTS_SWAPS] = {
    { 0x8C1CAD20u, 0x8C1E12ACu, 0x8C1CACECu, SA1_UPGRADE_CRYSTAL_RING },
    { 0x8C1C8CA4u, 0x8C1E0EB0u, 0x8C1C8888u, SA1_UPGRADE_LIGHT_SPEED_SHOES },
    { 0x8C1C7D70u, 0x8C1E0550u, 0x8C1C7938u, SA1_UPGRADE_LIGHT_SPEED_SHOES },
};
static const char *const k_swap_name[SK_PARTS_SWAPS] = { "the Crystal Ring", "the right Light Speed Shoe", "the left Light Speed Shoe" };
static const char *const k_word[4] = { "none", "partial", "full", "auto" };
#define SP_MORPH_ARRAY 0x8C1C5F14u      /* NJS_MODEL *D_8C1C5F14[4]: {the drawn morph copy, the original, ...} (code_8C0B2338.c) */
#define SP_HEAD_NODE   22u              /* the body's head (D_8C1CD82C), the node the copy is drawn at */

struct sk_parts {
    const sa1_context *ctx;             /* for the hooks' lines (the skin's own context) */
    const sa1_charset *cs;              /* Sonic's, the one the load measured against */
    uint32_t word;                      /* the skin's SA1_SKIN_UPGRADES_* */
    sk_parts_swap sw[SK_PARTS_SWAPS];
    uint32_t relink_addr[SK_PARTS_SWAPS];   /* the plain chain's sibling object (physical), 0: none */
    sk_parts_info info;
    int32_t aura;                       /* the AURA tree is kept, with parts, within SK_FILE_NODES_MAX nodes */
    /* the quills: the original the passes run from (the HEAD file, else the drawn head part's own), the drawn head part's own normals */
    int32_t q_ok;
    const uint8_t *q_pts, *q_nrm, *q_draw_nrm;
    uint32_t q_np;
};

struct sk_parts_char {
    uint32_t worn_model[SK_PARTS_SWAPS];    /* the worn object's model (physical), read through the capture */
    int32_t worn_ok[SK_PARTS_SWAPS];        /* 0 not read yet, 1 read and its chain agrees with the body's walk, -1 it disagrees */
    double worn_off[SK_PARTS_SWAPS][SK_PARTS_CHAIN_MAX][3];     /* the worn chain's stored offsets, depth first (the body's replaced indices' order) */
    int32_t worn_par[SK_PARTS_SWAPS][SK_PARTS_CHAIN_MAX];       /* each one's parent in the chain, -1: the chain's root (it hangs from the swap point's parent) */
    uint32_t choice[SK_PARTS_SWAPS];        /* this pair's SK_PARTS_PIECE_* (PLAIN while not shown) */
    uint32_t shown;                         /* bit s: swap s shown this pair */
    int32_t said_worn[SK_PARTS_SWAPS], said_bad;
    /* the aura file's pose (allocated only for a skin with an AURA tree) */
    double (*ad)[12];
    double (*apos)[3];
    double (*arf)[9];
    uint8_t *aonp;
    /* the quills */
    uint8_t *copy;                          /* np points then np normals, 12 bytes each, the head's own model space */
    uint32_t np;
    uint32_t task;                          /* the cached head task (0: none) */
    uint32_t q_pair;
    int32_t q_have;                         /* the copy was made (or refused) for pair q_pair */
    const uint8_t *q_answer;
    int32_t ang_last[3];                    /* the head task's angles read at pair ang_pair */
    uint32_t ang_pair;
    int32_t ang_have;
};

/* ---- small maths ------------------------------------------------------------------------------------------------------------------------------- */
static void sp_mul(const double a[12], const double b[12], double o[12])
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

static int sp_inv(const double a[12], double o[12])
{
    double d = a[0] * (a[5] * a[10] - a[6] * a[9]) - a[1] * (a[4] * a[10] - a[6] * a[8]) + a[2] * (a[4] * a[9] - a[5] * a[8]), r[9], k;
    int i;
    if (!(fabs(d) > 1e-12)) {
        return 0;
    }
    k = 1.0 / d;
    r[0] = (a[5] * a[10] - a[6] * a[9]) * k;
    r[1] = (a[2] * a[9] - a[1] * a[10]) * k;
    r[2] = (a[1] * a[6] - a[2] * a[5]) * k;
    r[3] = (a[6] * a[8] - a[4] * a[10]) * k;
    r[4] = (a[0] * a[10] - a[2] * a[8]) * k;
    r[5] = (a[2] * a[4] - a[0] * a[6]) * k;
    r[6] = (a[4] * a[9] - a[5] * a[8]) * k;
    r[7] = (a[1] * a[8] - a[0] * a[9]) * k;
    r[8] = (a[0] * a[5] - a[1] * a[4]) * k;
    for (i = 0; i < 3; i++) {
        o[4 * i] = r[3 * i];
        o[4 * i + 1] = r[3 * i + 1];
        o[4 * i + 2] = r[3 * i + 2];
        o[4 * i + 3] = -(r[3 * i] * a[3] + r[3 * i + 1] * a[7] + r[3 * i + 2] * a[11]);
    }
    return 1;
}

static void sp_ident(double o[12])
{
    memset(o, 0, 12u * sizeof(double));
    o[0] = o[5] = o[10] = 1.0;
}

static void m3_mul(const double a[9], const double b[9], double o[9])
{
    double t[9];
    int r, c;
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) {
            t[3 * r + c] = a[3 * r] * b[c] + a[3 * r + 1] * b[3 + c] + a[3 * r + 2] * b[6 + c];
        }
    }
    memcpy(o, t, sizeof t);
}

static void m3_mul_t(const double a[9], const double b[9], double o[9])     /* a * transpose(b) */
{
    double t[9];
    int r, c;
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) {
            t[3 * r + c] = a[3 * r] * b[3 * c] + a[3 * r + 1] * b[3 * c + 1] + a[3 * r + 2] * b[3 * c + 2];
        }
    }
    memcpy(o, t, sizeof t);
}

static double sp_len3(const double a[3], const double b[3])
{
    double x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return sqrt(x * x + y * y + z * z);
}

/* ---- reading the file's own block and the world --------------------------------------------------------------------------------------------- */
typedef struct sp_emit {
    const sk_file *f;
    uint32_t set;
} sp_emit;

static const uint8_t *sp_read(void *user, uint32_t g, uint32_t n)
{
    const sp_emit *e = (const sp_emit *)user;
    uint32_t a = g & SP_MASK, off;
    if (a < e->f->base) {
        return NULL;
    }
    off = a - e->f->base;
    if (off > e->f->block_size || n > e->f->block_size - off) {
        return NULL;
    }
    return e->f->block + off;
}

static int32_t sp_resolve(void *user, uint32_t texlist, uint32_t id, int32_t *archive)
{
    const sp_emit *e = (const sp_emit *)user;
    (void)texlist;
    *archive = (int32_t)(SA1_ARCHIVE_SKIN_FIRST + e->f->slot);
    if (e->f->pics == NULL) {
        return -1;
    }
    return sa1k_pics_position(e->f->pics, e->set, id);
}

static uint32_t sp_alpha(void *user, int32_t archive, int32_t index)
{
    const sp_emit *e = (const sp_emit *)user;
    (void)archive;
    return e->f->pics != NULL ? sa1k_pics_alpha(e->f->pics, index) : SA1_TEXALPHA_NONE;
}

static uint32_t sp_cap32(sa1_capture *cap, uint32_t g, int *ok)
{
    const uint8_t *p = cap != NULL ? sa1_capture_read(cap, g, 4u) : NULL;
    if (p == NULL) {
        *ok = 0;
        return 0u;
    }
    return sa1_rd32(p);
}

/* ---- R-U1 / R-U2 at load ---------------------------------------------------------------------------------------------------------------------- */
static int sp_under(const sa1_object *o, int32_t i, int32_t anc)
{
    int guard = 0;
    while (i >= 0 && guard++ < 256) {
        if (i == anc) {
            return 1;
        }
        i = o->nodes[i].parent;
    }
    return 0;
}

uint32_t sk_parts_choice(const sk_parts_swap *s, uint32_t word, uint32_t upg_field)
{
    if (s == NULL || !s->ok || upg_field >= 2u || word == SA1_SKIN_UPGRADES_NONE || word > SA1_SKIN_UPGRADES_AUTO) {
        return SK_PARTS_PIECE_PLAIN;
    }
    if (s->hide_node >= 0) {
        return SK_PARTS_PIECE_HIDE;
    }
    if (s->file_tree >= 0) {
        return SK_PARTS_PIECE_FILE;
    }
    if ((word == SA1_SKIN_UPGRADES_FULL || word == SA1_SKIN_UPGRADES_AUTO) && upg_field == 0u && s->fits) {
        return SK_PARTS_PIECE_GAME;
    }
    return SK_PARTS_PIECE_PLAIN;
}

/* one node's offset against Sonic's (R-U2 (3)): 1 when within the fit; *d the distance, *l Sonic's length */
static int sp_fit_node(const sk_file *f, const sk_tree *t, int32_t n, double *d, double *l)
{
    const double *a = t->nodes[n].off, *b = f->bt[SK_BT_BODY].off[n];
    double z[3] = { 0.0, 0.0, 0.0 };
    *d = sp_len3(a, b);
    *l = sp_len3(b, z);
    return *l >= SK_PARTS_FIT_SHORT ? *d <= SK_PARTS_FIT_SHARE * *l : *d <= SK_PARTS_FIT_ABS;
}

static void sp_swaps(struct sk_parts *px, const sk_file *f, const sa1_charset *cs, const char *ident)
{
    const sa1_object *o = NULL;
    const sk_tree *t = f->have_tree[SK_TREE_BODY] ? &f->tree[SK_TREE_BODY] : NULL;
    uint32_t s;
    if (cs != NULL && cs->main_object >= 0 && (uint32_t)cs->main_object < cs->objects.count) {
        o = &SA1_VEC(cs->objects, sa1_object)[cs->main_object];
    }
    for (s = 0; s < SK_PARTS_SWAPS; s++) {
        const sk_parts_swap_def *def = &sk_parts_swap_table[s];
        sk_parts_swap *sw = &px->sw[s];
        int32_t i, point = -1, first, relink;
        uint32_t count = 0, j, x;
        const char *why = NULL;
        memset(sw, 0, sizeof *sw);
        sw->point = sw->parent = sw->first = sw->relink = sw->hide_node = sw->file_tree = -1;
        for (j = 0; j < SK_PARTS_CHAIN_MAX; j++) {
            sw->part[j] = SP_NONE;
        }
        if (o == NULL || t == NULL) {
            why = o == NULL ? "Sonic's body is not loaded" : "no body file";
        }
        for (i = 0; why == NULL && i < (int32_t)o->num_nodes; i++) {
            if ((o->nodes[i].addr & SP_MASK) == (def->point & SP_MASK)) {
                point = i;
                break;
            }
        }
        if (why == NULL && point < 0) {
            why = "the swap point is not in the disc's body";
        }
        first = why == NULL ? o->nodes[point].sibling : -1;
        if (why == NULL && (first < 0 || (uint32_t)first >= o->num_nodes || (o->nodes[first].addr & SP_MASK) != (def->plain & SP_MASK))) {
            why = "the plain part is not the swap point's sibling";
        }
        if (why == NULL) {
            count = 1u;
            for (i = first + 1; i < (int32_t)o->num_nodes && sp_under(o, i, first); i++) {
                count++;
            }
            if (count > SK_PARTS_CHAIN_MAX || (uint32_t)first + count > SA1K_NODES) {
                why = "the plain chain is longer than the code map allows";
            }
        }
        relink = why == NULL ? o->nodes[first].sibling : -1;
        if (why == NULL && (t->num_nodes != o->num_nodes || (uint32_t)first + count > t->num_nodes)) {
            why = "the body file's node count is not the disc body's";
        }
        for (j = 0; why == NULL && j < count; j++) {
            if (t->nodes[first + (int32_t)j].parent != o->nodes[first + (int32_t)j].parent) {
                why = "the body file's parent list differs at the swap";
            }
        }
        if (why == NULL && t->nodes[point].parent != o->nodes[point].parent) {
            why = "the body file's parent list differs at the swap point";
        }
        if (why != NULL) {
            sa1_log(px->ctx, SA1_LOG_WARN, "skin %s: upgrades: %s: %s: no piece is drawn for it", ident, k_swap_name[s], why);
            continue;
        }
        sw->ok = 1;
        sw->point = point;
        sw->parent = o->nodes[point].parent;
        sw->first = first;
        sw->count = count;
        sw->relink = relink;
        px->relink_addr[s] = relink >= 0 ? o->nodes[relink].addr & SP_MASK : 0u;
        for (j = 0; j < count; j++) {
            sw->part[j] = t->nodes[first + (int32_t)j].part;
        }
        /* R-U2 (1): the BODY's own meshed part at the swap point, kept hidden by its file */
        if (t->nodes[point].model != 0u && t->nodes[point].why == SK_NODE_HIDE) {
            sw->hide_node = point;
        }
        /* R-U2 (2): its own RING / SHOES file of this chain's shape */
        x = s == SK_PARTS_SWAP_RING ? SK_XT_RING : (s == SK_PARTS_SWAP_SHOE_R ? SK_XT_SHOE_R : SK_XT_SHOE_L);
        if (f->have_xtree[x] && f->xtree[x].num_nodes == count && f->xtree[x].num_parts != 0u) {
            sw->file_tree = (int32_t)x;
        }
        /* R-U2 (3): the fit, over the swap point's parent, the swap point, each replaced node and the node the chain links back to */
        {
            int32_t nodes[SK_PARTS_CHAIN_MAX + 3u];
            uint32_t nn = 0, k;
            int fits = 1;
            if (sw->parent >= 0) {
                nodes[nn++] = sw->parent;
            }
            nodes[nn++] = point;
            for (j = 0; j < count; j++) {
                nodes[nn++] = first + (int32_t)j;
            }
            if (relink >= 0) {
                nodes[nn++] = relink;
            }
            for (k = 0; k < nn; k++) {
                double d, l;
                if (nodes[k] >= (int32_t)t->num_nodes || nodes[k] >= (int32_t)SK_BT_NODES) {
                    fits = 0;
                    continue;
                }
                fits &= sp_fit_node(f, t, nodes[k], &d, &l);
                if (d > sw->dist) {
                    sw->dist = d;
                    sw->share = l > 0.0 ? d / l : 0.0;
                }
            }
            sw->fits = fits;
        }
    }
}

/* the texture numbers (set BASE) of a model in the file's block, as the parser's texbits count them (a meshset's textured material, number < 256) */
static void sp_model_need(const sk_file *f, uint32_t model, uint8_t used[32])
{
    sp_emit e;
    const uint8_t *mp, *ms, *mt;
    uint32_t nms, nmat, k;
    e.f = f;
    e.set = SA1_SKIN_SET_BASE;
    mp = sp_read(&e, model, 0x28u);
    if (mp == NULL) {
        return;
    }
    nms = sa1_rd16(mp + 20);
    nmat = sa1_rd16(mp + 22);
    ms = nms != 0u ? sp_read(&e, sa1_rd32(mp + 12), 24u * nms) : NULL;
    mt = nmat != 0u ? sp_read(&e, sa1_rd32(mp + 16), 20u * nmat) : NULL;
    for (k = 0; ms != NULL && mt != NULL && k < nms; k++) {
        uint32_t mat = sa1_rd16(ms + 24u * k) & 0x3FFFu, attr, num;
        if (mat >= nmat) {
            continue;
        }
        attr = sa1_rd32(mt + 20u * mat + 16u);
        num = sa1_rd32(mt + 20u * mat + 12u) & 0x3FFFFFFFu;
        if ((attr & SA1_MAT_USE_TEXTURE) && num < 256u) {
            used[num >> 3] |= (uint8_t)(1u << (num & 7u));
        }
    }
}

/* the triangles of a model of the file's block, by the loader's rules (triangles, quads 2, N-gons and strips count - 2) */
static uint32_t sp_model_tris(const sk_file *f, uint32_t model)
{
    sp_emit e;
    const uint8_t *mp, *ms;
    uint32_t nms, k, tris = 0;
    e.f = f;
    e.set = SA1_SKIN_SET_BASE;
    mp = sp_read(&e, model, 0x28u);
    nms = mp != NULL ? sa1_rd16(mp + 20) : 0u;
    ms = nms != 0u ? sp_read(&e, sa1_rd32(mp + 12), 24u * nms) : NULL;
    for (k = 0; ms != NULL && k < nms; k++) {
        uint32_t tm = sa1_rd16(ms + 24u * k), type = (tm >> 14) & 3u, nm = sa1_rd16(ms + 24u * k + 2u), pos = sa1_rd32(ms + 24u * k + 4u), j;
        if (type == 0u) {
            tris += nm;
        } else if (type == 1u) {
            tris += 2u * nm;
        } else {
            for (j = 0; j < nm; j++) {
                const uint8_t *h = sp_read(&e, pos, 2u);
                uint32_t c;
                if (h == NULL) {
                    break;
                }
                c = sa1_rd16(h) & 0x3FFFu;
                tris += c >= 3u ? c - 2u : 0u;
                pos += 2u + 2u * c;
            }
        }
    }
    return tris;
}

void sk_parts_need(const struct sk_parts *px, const sk_file *f, uint8_t used[32])
{
    uint32_t s, p;
    if (px == NULL || f == NULL || used == NULL) {
        return;
    }
    for (s = 0; s < SK_PARTS_SWAPS; s++) {
        const sk_parts_swap *sw = &px->sw[s];
        uint32_t c = sk_parts_choice(sw, px->word, 0u);
        if (c == SK_PARTS_PIECE_HIDE) {
            sp_model_need(f, f->tree[SK_TREE_BODY].nodes[sw->hide_node].model, used);
        } else if (c == SK_PARTS_PIECE_FILE) {
            const sk_tree *xt = &f->xtree[sw->file_tree];
            for (p = 0; p < xt->num_parts; p++) {
                sp_model_need(f, xt->nodes[xt->part_node[p]].model, used);
            }
        }
    }
}

/* ---- D17 at load: the head the passes run on, and its check ------------------------------------------------------------------------------------ */
static void sp_head_measure(const float *pts, uint32_t n, uint32_t *behind, double *reach)
{
    uint32_t v;
    *behind = 0;
    *reach = 0.0;
    for (v = 0; v < n; v++) {
        float x = pts[3u * v];
        if (x < SK_PARTS_Q2_X) {
            double dy = (double)pts[3u * v + 1u] + (double)SK_PARTS_Q_PIVOT, r = sqrt((double)x * (double)x + dy * dy + (double)pts[3u * v + 2u] * (double)pts[3u * v + 2u]);
            (*behind)++;
            if (r > *reach) {
                *reach = r;
            }
        }
    }
}

static void sp_quills(struct sk_parts *px, const sk_file *f, const sa1_charset *cs, const char *ident)
{
    const sk_tree *t = f->have_tree[SK_TREE_BODY] ? &f->tree[SK_TREE_BODY] : NULL;
    const uint8_t *dpts = NULL, *dnrm = NULL;
    uint32_t dnp = 0, behind = 0, sb = 0, n;
    double reach = 0.0, sreach = 0.0, share;
    float *tmp = NULL;
    if (t != NULL && t->num_nodes > SP_HEAD_NODE && t->nodes[SP_HEAD_NODE].part != SP_NONE && t->nodes[SP_HEAD_NODE].part < t->num_parts) {
        uint32_t p = t->nodes[SP_HEAD_NODE].part;
        dpts = t->part_pts[p];
        dnrm = t->part_nrm[p];
        dnp = t->part_np[p];
    } else if (f->have_tree[SK_TREE_HEAD] && f->tree[SK_TREE_HEAD].num_parts != 0u) {
        dpts = f->tree[SK_TREE_HEAD].part_pts[0];
        dnrm = f->tree[SK_TREE_HEAD].part_nrm[0];
        dnp = f->tree[SK_TREE_HEAD].part_np[0];
    }
    if (dpts == NULL || dnp == 0u) {
        sa1_log(px->ctx, SA1_LOG_INFO, "skin %s: quills: no head to sway (the quills stay as the model has them)", ident);
        return;
    }
    px->q_pts = dpts;
    px->q_nrm = dnrm;
    px->q_draw_nrm = dnrm;
    px->q_np = dnp;
    /* the original: the HEAD file when it has the drawn head's point count (the Mod Loader's copy and original, gsa1_100_skins.md 3.15.3), else the drawn head */
    if (f->have_xtree[SK_XT_HEAD] && f->xtree[SK_XT_HEAD].num_parts != 0u && f->xtree[SK_XT_HEAD].part_np[0] == dnp && f->xtree[SK_XT_HEAD].part_pts[0] != NULL) {
        px->q_pts = f->xtree[SK_XT_HEAD].part_pts[0];
        px->q_nrm = f->xtree[SK_XT_HEAD].part_nrm[0];
    }
    n = px->q_np;
    tmp = (float *)sa1_mem_alloc(px->ctx, 12u * (size_t)n);
    if (tmp == NULL) {
        px->q_np = 0;
        return;
    }
    memcpy(tmp, px->q_pts, 12u * (size_t)n);
    sp_head_measure(tmp, n, &behind, &reach);
    sa1_mem_free(px->ctx, tmp);
    /* Sonic's own head (the disc's original at the body's node 22) */
    if (cs != NULL && f->bt[SK_BT_BODY].n > SP_HEAD_NODE && f->bt[SK_BT_BODY].model[SP_HEAD_NODE] >= 0 &&
        (uint32_t)f->bt[SK_BT_BODY].model[SP_HEAD_NODE] < cs->models.count) {
        const sa1_model *md = &SA1_VEC(cs->models, sa1_model)[f->bt[SK_BT_BODY].model[SP_HEAD_NODE]];
        if (md->points != NULL) {
            sp_head_measure(md->points, md->num_points, &sb, &sreach);
        }
    }
    share = n != 0u ? (double)behind / (double)n : 0.0;
    px->info.quills_moved = behind;
    px->info.quills_share = (float)share;
    px->info.quills_reach = (float)reach;
    px->info.quills_reach_sonic = (float)sreach;
    px->q_ok = share >= SK_PARTS_Q_SHARE_LO && share <= SK_PARTS_Q_SHARE_HI && sreach > 0.0 && fabs(reach - sreach) <= SK_PARTS_Q_REACH * sreach;
    px->info.quills_ok = px->q_ok;
    px->info.quills_points = n;         /* the head's points (0: no head); the report's quills_points is 0 when the check fails (still) */
    if (px->q_ok) {
        sa1_log(px->ctx, SA1_LOG_INFO, "skin %s: quills: the game's head step can sway its head (%u points, %u behind the game's line, %.0f %%; reach %.2f against "
                "Sonic's %.2f; the option \"quills\" turns it on)", ident, (unsigned)n, (unsigned)behind, 100.0 * share, reach, sreach);
    } else {
        sa1_log(px->ctx, SA1_LOG_INFO, "skin %s: quills: they stay still: its head is not built like Sonic's (%u of %u points behind the game's line, %.0f %%, "
                "15-60 %% are swayed; reach %.2f against Sonic's %.2f, within 25 %%)", ident, (unsigned)behind, (unsigned)n, 100.0 * share, reach, sreach);
    }
}

/* ---- the load ------------------------------------------------------------------------------------------------------------------------------------- */
static void sp_info(struct sk_parts *px)
{
    sk_parts_info *in = &px->info;
    uint32_t s, c[SK_PARTS_SWAPS];
    int ring, shoes;
    for (s = 0; s < SK_PARTS_SWAPS; s++) {
        c[s] = sk_parts_choice(&px->sw[s], px->word == SA1_SKIN_UPGRADES_NONE ? SA1_SKIN_UPGRADES_FULL : px->word, 0u);
        in->swaps_ok += px->sw[s].ok != 0;
        in->upg_dist[s] = (float)px->sw[s].dist;
    }
    if (px->sw[0].ok && (px->sw[0].hide_node >= 0 || px->sw[0].file_tree >= 0)) {
        in->upg_own |= SA1_UPGRADE_CRYSTAL_RING;
    }
    if (px->sw[1].ok && px->sw[2].ok && (px->sw[1].hide_node >= 0 || px->sw[1].file_tree >= 0) && (px->sw[2].hide_node >= 0 || px->sw[2].file_tree >= 0)) {
        in->upg_own |= SA1_UPGRADE_LIGHT_SPEED_SHOES;
    }
    if (px->sw[0].ok && px->sw[0].fits) {
        in->upg_fit |= SA1_UPGRADE_CRYSTAL_RING;
    }
    if (px->sw[1].ok && px->sw[2].ok && px->sw[1].fits && px->sw[2].fits) {
        in->upg_fit |= SA1_UPGRADE_LIGHT_SPEED_SHOES;
    }
    if (px->word != SA1_SKIN_UPGRADES_AUTO) {
        in->upgrades_drawn = px->word;
        return;
    }
    ring = c[0] != SK_PARTS_PIECE_PLAIN;
    shoes = c[1] != SK_PARTS_PIECE_PLAIN && c[2] != SK_PARTS_PIECE_PLAIN;
    in->upgrades_drawn = ring && shoes ? SA1_SKIN_UPGRADES_FULL : (ring || shoes ? SA1_SKIN_UPGRADES_PARTIAL : SA1_SKIN_UPGRADES_NONE);
}

static void sp_say_upgrades(const struct sk_parts *px, const sk_file *f, const char *ident)
{
    char line[640];
    size_t used = 0;
    uint32_t s;
    for (s = 0; s < SK_PARTS_SWAPS && used + 160u < sizeof line; s++) {
        const sk_parts_swap *sw = &px->sw[s];
        int r;
        if (!sw->ok) {
            r = snprintf(line + used, sizeof line - used, "%s%s: never (the disc body's walk disagreed)", s ? "; " : "", k_swap_name[s]);
        } else if (sw->hide_node >= 0) {
            const sk_tree *t = &f->tree[SK_TREE_BODY];
            sp_emit e;
            const uint8_t *mp;
            e.f = f;
            e.set = SA1_SKIN_SET_BASE;
            mp = sp_read(&e, t->nodes[sw->hide_node].model, 0x28u);
            r = snprintf(line + used, sizeof line - used, "%s%s: its own (node %d, %u points, hidden by its file)", s ? "; " : "", k_swap_name[s], (int)sw->hide_node,
                         mp != NULL ? (unsigned)sa1_rd32(mp + 8) : 0u);
        } else if (sw->file_tree >= 0) {
            r = snprintf(line + used, sizeof line - used, "%s%s: its own file (%u parts)", s ? "; " : "", k_swap_name[s], (unsigned)f->xtree[sw->file_tree].num_parts);
        } else if (sw->fits) {
            r = snprintf(line + used, sizeof line - used, "%s%s: the game's (fits: largest %.3f units, %.0f %%)", s ? "; " : "", k_swap_name[s], sw->dist, 100.0 * sw->share);
        } else {
            r = snprintf(line + used, sizeof line - used, "%s%s: none of its own, the game's does not fit (%.3f units, %.0f %%)", s ? "; " : "", k_swap_name[s], sw->dist,
                         100.0 * sw->share);
        }
        if (r > 0) {
            used += (size_t)r;
        }
    }
    if (px->word == SA1_SKIN_UPGRADES_AUTO) {
        sa1_log(px->ctx, SA1_LOG_INFO, "skin %s: upgrades: %s; no skin.ini line (auto): %s", ident, line, k_word[px->info.upgrades_drawn & 3u]);
    } else if (px->word == SA1_SKIN_UPGRADES_NONE && px->info.upg_own != 0u) {
        sa1_log(px->ctx, SA1_LOG_INFO, "skin %s: upgrades: %s; skin.ini says none: plain parts (write upgrade_model_compatibility=partial to show its own pieces)", ident, line);
    } else {
        sa1_log(px->ctx, SA1_LOG_INFO, "skin %s: upgrades: %s; skin.ini says %s", ident, line, k_word[px->word & 3u]);
    }
    /* R-U2 (4): one line a skin and upgrade drawn plain although the word allows pieces */
    for (s = 0; px->word != SA1_SKIN_UPGRADES_NONE && s < SK_PARTS_SWAPS; s++) {
        if (px->sw[s].ok && sk_parts_choice(&px->sw[s], px->word, 0u) == SK_PARTS_PIECE_PLAIN) {
            sa1_log(px->ctx, SA1_LOG_INFO, "skin %s: upgrades: %s is drawn as its plain parts while shown (%s)", ident, k_swap_name[s],
                    px->word == SA1_SKIN_UPGRADES_PARTIAL ? "partial: only pieces of its own, and it has none" :
                    "none of its own, and the game's piece does not fit its skeleton");
        }
    }
}

struct sk_parts *sk_parts_load(sa1_context *ctx, const sk_file *f, const sa1_charset *cs, uint32_t upgrades, const char *ident, sa1_skin_report *rep)
{
    struct sk_parts *px;
    if (rep != NULL) {
        rep->upg_own = rep->upg_fit = 0u;
        rep->upgrades_drawn = SA1_SKIN_UPGRADES_NONE;
        memset(rep->upg_dist, 0, sizeof rep->upg_dist);
        rep->quills_points = rep->quills_moved = 0u;
    }
    if (ctx == NULL || f == NULL) {
        return NULL;
    }
    if (ident == NULL) {
        ident = "?";
    }
    px = (struct sk_parts *)sa1_mem_alloc(ctx, sizeof *px);
    if (px == NULL) {
        return NULL;
    }
    px->ctx = ctx;
    px->cs = cs;
    px->word = upgrades <= SA1_SKIN_UPGRADES_AUTO ? upgrades : SA1_SKIN_UPGRADES_NONE;
    sp_swaps(px, f, cs, ident);
    if (f->have_xtree[SK_XT_AURA] && f->xtree[SK_XT_AURA].num_parts != 0u && f->xtree[SK_XT_AURA].num_nodes <= SK_FILE_NODES_MAX) {
        const sk_tree *at = &f->xtree[SK_XT_AURA];
        uint32_t p;
        px->aura = 1;
        px->info.aura_parts = at->num_parts;
        for (p = 0; p < at->num_parts; p++) {
            px->info.aura_triangles += sp_model_tris(f, at->nodes[at->part_node[p]].model);
        }
    }
    sp_quills(px, f, cs, ident);
    sp_info(px);
    sp_say_upgrades(px, f, ident);
    if (px->aura) {
        sa1_log(ctx, SA1_LOG_INFO, "skin %s: the Light Speed glow: its own aura model (%u parts, %u triangles, in the game's three passes)", ident,
                (unsigned)px->info.aura_parts, (unsigned)px->info.aura_triangles);
    }
    if (rep != NULL) {
        uint32_t s;
        rep->upg_own = px->info.upg_own;
        rep->upg_fit = px->info.upg_fit;
        rep->upgrades_drawn = px->info.upgrades_drawn;
        for (s = 0; s < 4u; s++) {
            rep->upg_dist[s] = px->info.upg_dist[s];
        }
        rep->quills_points = px->info.quills_ok ? px->info.quills_points : 0u;     /* the head the step runs on (0: still) */
        rep->quills_moved = px->info.quills_moved;
    }
    return px;
}

void sk_parts_free(sa1_context *ctx, struct sk_parts *px)
{
    sa1_mem_free(ctx, px);
}

void sk_parts_get_info(const struct sk_parts *px, sk_parts_info *out)
{
    if (px == NULL) {
        memset(out, 0, sizeof *out);
        out->upgrades_drawn = SA1_SKIN_UPGRADES_NONE;
        return;
    }
    *out = px->info;
}

struct sk_parts_char *sk_parts_char_new(sa1_context *ctx, const sk_file *f)
{
    const struct sk_parts *px = f != NULL ? f->px : NULL;
    struct sk_parts_char *pxc;
    if (px == NULL) {
        return NULL;
    }
    pxc = (struct sk_parts_char *)sa1_mem_alloc(ctx, sizeof *pxc);
    if (pxc == NULL) {
        return NULL;
    }
    if (px->aura) {
        pxc->ad = (double (*)[12])sa1_mem_alloc(ctx, sizeof(double) * 12u * SK_FILE_NODES_MAX);
        pxc->apos = (double (*)[3])sa1_mem_alloc(ctx, sizeof(double) * 3u * SK_FILE_NODES_MAX);
        pxc->arf = (double (*)[9])sa1_mem_alloc(ctx, sizeof(double) * 9u * SK_FILE_NODES_MAX);
        pxc->aonp = (uint8_t *)sa1_mem_alloc(ctx, SK_FILE_NODES_MAX);
        if (pxc->ad == NULL || pxc->apos == NULL || pxc->arf == NULL || pxc->aonp == NULL) {
            sk_parts_char_free(ctx, pxc);
            return NULL;
        }
    }
    if (px->q_ok && px->q_np != 0u) {
        pxc->copy = (uint8_t *)sa1_mem_alloc(ctx, 24u * (size_t)px->q_np);
        if (pxc->copy == NULL) {
            sk_parts_char_free(ctx, pxc);
            return NULL;
        }
        pxc->np = px->q_np;
        /* the copy starts as the original (the game's own copy starts as its original's points: MEASURED plan100s2/parts 4.1) */
        memcpy(pxc->copy, px->q_pts, 12u * (size_t)px->q_np);
        if (px->q_nrm != NULL) {
            memcpy(pxc->copy + 12u * px->q_np, px->q_nrm, 12u * (size_t)px->q_np);
        } else if (px->q_draw_nrm != NULL) {
            memcpy(pxc->copy + 12u * px->q_np, px->q_draw_nrm, 12u * (size_t)px->q_np);
        }
    }
    return pxc;
}

void sk_parts_char_free(sa1_context *ctx, struct sk_parts_char *pxc)
{
    if (pxc == NULL) {
        return;
    }
    sa1_mem_free(ctx, pxc->ad);
    sa1_mem_free(ctx, pxc->apos);
    sa1_mem_free(ctx, pxc->arf);
    sa1_mem_free(ctx, pxc->aonp);
    sa1_mem_free(ctx, pxc->copy);
    sa1_mem_free(ctx, pxc);
}

/* ---- R-U1 each pair ------------------------------------------------------------------------------------------------------------------------------- */
static const sa1_cap_rec *sp_record(sa1_capture *cap, uint32_t model);

/* the worn object of swap s as the world holds it: its model, and its chain against the body's walk (node count, its root's sibling) */
static void sp_worn(const struct sk_parts *px, struct sk_parts_char *pxc, uint32_t s, sa1_capture *cap)
{
    const sk_parts_swap_def *def = &sk_parts_swap_table[s];
    /* the worn object's chain, depth first (child before sibling, as the live walk and the body's indices): the root and its descendants, its root's sibling */
    uint32_t stack_a[16], sp = 0, addr, n = 0, sib, k;
    int32_t stack_p[16], par = -1;
    int ok = 1;
    if (cap == NULL) {
        return;
    }
    pxc->worn_model[s] = sp_cap32(cap, def->worn + 4u, &ok) & SP_MASK;
    sib = sp_cap32(cap, def->worn + 0x30u, &ok) & SP_MASK;
    addr = def->worn;
    while (ok && addr != 0u && n <= SK_PARTS_CHAIN_MAX) {
        uint32_t c, sb;
        if (n < SK_PARTS_CHAIN_MAX) {
            for (k = 0; k < 3u; k++) {
                uint32_t u = sp_cap32(cap, addr + 8u + 4u * k, &ok);
                float fv;
                memcpy(&fv, &u, 4);
                pxc->worn_off[s][n][k] = (double)fv;
            }
            pxc->worn_par[s][n] = par;
        }
        c = sp_cap32(cap, addr + 0x2Cu, &ok);
        sb = n == 0u ? 0u : sp_cap32(cap, addr + 0x30u, &ok);     /* the root's own sibling is the re-link, not the chain */
        if (c != 0u) {
            if (sb != 0u && sp < 16u) {
                stack_a[sp] = sb;
                stack_p[sp++] = par;
            }
            par = (int32_t)n;
            addr = c;
        } else if (sb != 0u) {
            addr = sb;
        } else if (sp > 0u) {
            sp--;
            addr = stack_a[sp];
            par = stack_p[sp];
        } else {
            addr = 0u;
        }
        n++;
    }
    if (!ok) {
        pxc->worn_ok[s] = 0;        /* not readable: again next pair */
        return;
    }
    pxc->worn_ok[s] = (pxc->worn_model[s] != 0u && n == px->sw[s].count && sib == px->relink_addr[s]) ? 1 : -1;
}

uint32_t sk_parts_upgrades(const struct sk_file *f, struct sk_fchar *fc, const sk_view *v, uint8_t *shown)
{
    const struct sk_parts *px = f != NULL ? f->px : NULL;
    struct sk_parts_char *pxc = fc != NULL ? fc->pxc : NULL;
    const sk_tree *t;
    uint32_t s, j, bits = 0, upg;
    if (px == NULL || pxc == NULL || v == NULL || !f->have_tree[SK_TREE_BODY]) {
        return 0u;
    }
    memset(pxc->choice, 0, sizeof pxc->choice);
    pxc->shown = 0u;
    if (v->live_model == NULL || v->super_torso || fc->curled_pair) {
        return 0u;          /* nothing known yet; a Super pair (D-1c-10: the game's Super tree is never swapped); a curled pair (the world's curled body carries no
                               swap: its plain parts, as the game draws it) */
    }
    t = &f->tree[SK_TREE_BODY];
    upg = (v->anim & SA1_SKIN_ANIM_UPG_MASK) >> SA1_SKIN_ANIM_UPG_SHIFT;
    for (s = 0; s < SK_PARTS_SWAPS; s++) {
        const sk_parts_swap *sw = &px->sw[s];
        uint32_t bit = sk_parts_swap_table[s].bit, c;
        if (!sw->ok) {
            continue;
        }
        if (pxc->worn_ok[s] == 0) {
            sp_worn(px, pxc, s, v->cap);
        }
        if (pxc->worn_ok[s] < 0) {
            if (!pxc->said_worn[s]) {
                sa1_log(px->ctx, SA1_LOG_WARN, "skin %s: upgrades: the world's worn piece of %s does not match the disc body's walk: no piece is drawn for it",
                        v->ident, k_swap_name[s]);
                pxc->said_worn[s] = 1;
            }
            continue;
        }
        if (pxc->worn_ok[s] == 0 || (uint32_t)sw->first >= SA1K_NODES || v->live_model[sw->first] != pxc->worn_model[s] ||
            sp_record(v->cap, pxc->worn_model[s]) == NULL) {
            continue;       /* not shown: the plain parts, an own piece hidden (also a pair the world did not draw the worn piece in: a hidden pair) */
        }
        bits |= bit;
        pxc->shown |= 1u << s;
        c = sk_parts_choice(sw, px->word, upg);
        /* the file's and the game's pieces stand at the world's rotation of each replaced index: drawn only when the world drew them all this pair */
        if (c == SK_PARTS_PIECE_FILE || c == SK_PARTS_PIECE_GAME) {
            for (j = 0; j < sw->count; j++) {
                uint32_t n = (uint32_t)sw->first + j;
                if (v->have == NULL || !v->have[n] || (c == SK_PARTS_PIECE_GAME && v->live_model[n] == 0u)) {
                    c = SK_PARTS_PIECE_PLAIN;
                }
            }
        }
        pxc->choice[s] = c;
        if (c == SK_PARTS_PIECE_FILE || c == SK_PARTS_PIECE_GAME) {
            for (j = 0; j < sw->count; j++) {
                if (sw->part[j] != SP_NONE && sw->part[j] < t->num_parts) {
                    shown[sw->part[j]] = (uint8_t)(c == SK_PARTS_PIECE_FILE ? 1u : 2u);
                }
            }
        }
        if (c == SK_PARTS_PIECE_HIDE || c == SK_PARTS_PIECE_FILE) {
            fc->frame.upg_own_drawn |= bit;
        } else if (c == SK_PARTS_PIECE_GAME) {
            fc->frame.upg_game_drawn |= bit;
        } else {
            fc->frame.upg_plain |= bit;
        }
    }
    return bits;
}

/* ---- R-U2's pieces -------------------------------------------------------------------------------------------------------------------------------- */
/* a model of the file's block (the BODY's hidden piece) at m, as the BODY's parts are emitted (textured from the skin's own archive, set BASE) */
static sa1_status sp_emit_model(sa1_context *ctx, const sk_file *f, uint32_t model, uint32_t depth, const double m[12], const sa1_draw_state *ds, sa1_meshbuf *b,
                                uint32_t *tris)
{
    sp_emit e;
    sa1_emit_info ei;
    uint32_t nt0 = b->nt;
    sa1_status st;
    e.f = f;
    e.set = SA1_SKIN_SET_BASE;
    memset(&ei, 0, sizeof ei);
    ei.reader = sp_read;
    ei.user = &e;
    ei.ds = ds;
    ei.ctx = ctx;
    ei.texlist = f->base;
    ei.depth = (int32_t)depth + 1;
    ei.resolve = sp_resolve;
    ei.textured = 1;
    ei.source = SA1_SOURCE_CHARACTER;
    ei.tex_alpha = sp_alpha;
    st = sa1_pose_emit_model_ex(ctx, b, &ei, model, m);
    *tris += b->nt - nt0;
    return st == SA1_ERR_OUT_OF_MEMORY ? st : SA1_OK;
}

/* the world's draw record of `model` this pair (not a fading copy), NULL: none */
static const sa1_cap_rec *sp_record(sa1_capture *cap, uint32_t model)
{
    const sa1_cap_rec *recs = NULL;
    uint32_t n = cap != NULL ? sa1_capture_records(cap, &recs) : 0u, i;
    for (i = 0; i < n; i++) {
        const sa1_cap_rec *r = &recs[i];
        sa1_draw_state ds;
        if (!SA1_CAP_IS_MODEL(r->kind) || (r->obj & SP_MASK) != model) {
            continue;
        }
        sa1_capture_draw_state(r, &ds);
        if (ds.material < 0 && ds.cmat[0] < 0.0f) {
            continue;
        }
        return r;
    }
    return NULL;
}

/* a piece's chain node: the world's rotation of that index's draw w (its columns by s3 and the skin's scale), placed from its chain parent P (the swap point's
   parent's D for the chain's root) by its own offset o, as the world places the worn object and the BODY's rule places a part (sk_pose_tree: the parent's turn
   on the offset scaled by the parent's rest scale and the skin's): Sonic worn as a file gets the world's own draw of the worn piece exactly */
static void sp_piece_m(const double w[12], const double P[12], const double o[3], const double s3[3], double scale, double m[12])
{
    uint32_t k;
    for (k = 0; k < 3u; k++) {
        m[4u * k + 0u] = w[4u * k + 0u] * s3[0] * scale;
        m[4u * k + 1u] = w[4u * k + 1u] * s3[1] * scale;
        m[4u * k + 2u] = w[4u * k + 2u] * s3[2] * scale;
        m[4u * k + 3u] = P[4u * k + 3u] + P[4u * k + 0u] * o[0] + P[4u * k + 1u] * o[1] + P[4u * k + 2u] * o[2];
    }
}

sa1_status sk_parts_pieces(sa1_context *ctx, const struct sk_file *f, struct sk_fchar *fc, const sk_view *v, const double (*D)[12], const uint8_t *shown,
                           const sa1_draw_state *ds, sa1_meshbuf *b)
{
    const struct sk_parts *px = f != NULL ? f->px : NULL;
    struct sk_parts_char *pxc = fc != NULL ? fc->pxc : NULL;
    const sk_tree *t;
    static const double one3[3] = { 1.0, 1.0, 1.0 };
    uint32_t s, j, p, bad = 0;
    sa1_status st;
    (void)shown;
    if (px == NULL || pxc == NULL || v == NULL || D == NULL || pxc->shown == 0u || !f->have_tree[SK_TREE_BODY]) {
        return SA1_OK;
    }
    t = &f->tree[SK_TREE_BODY];
    for (s = 0; s < SK_PARTS_SWAPS; s++) {
        const sk_parts_swap *sw = &px->sw[s];
        uint32_t tris = 0, parts = 0;
        if (!(pxc->shown & (1u << s)) || pxc->choice[s] == SK_PARTS_PIECE_PLAIN) {
            continue;
        }
        if (pxc->choice[s] == SK_PARTS_PIECE_HIDE) {
            /* (1) the BODY's own hidden piece at the swap point, posed as a part of the BODY (D), added: nothing replaced */
            const sk_node *nd = &t->nodes[sw->hide_node];
            sp_emit e;
            const uint8_t *mp, *pts;
            e.f = f;
            e.set = SA1_SKIN_SET_BASE;
            mp = sp_read(&e, nd->model, 0x28u);
            pts = mp != NULL ? sp_read(&e, sa1_rd32(mp), 12u * sa1_rd32(mp + 8)) : NULL;
            if (pts == NULL || !sk_file_pts_ok(D[sw->hide_node], pts, sa1_rd32(mp + 8))) {
                bad++;
                continue;
            }
            st = sp_emit_model(ctx, f, nd->model, nd->depth, D[sw->hide_node], ds, b, &tris);
            if (st != SA1_OK) {
                return st;
            }
            parts++;
        } else if (pxc->choice[s] == SK_PARTS_PIECE_FILE) {
            /* (2) its own RING / SHOES file: node j stands for the replaced index first + j: the world's rotation of that index's draw, placed from the swap
               point's parent's D by the file's own offsets (sp_piece_m) */
            const sk_tree *xt = &f->xtree[sw->file_tree];
            double M[SK_PARTS_CHAIN_MAX][12];
            for (j = 0; j < sw->count && j < xt->num_nodes; j++) {
                int32_t pj = xt->nodes[j].parent;
                sp_piece_m(v->mtx[(uint32_t)sw->first + j], pj >= 0 && (uint32_t)pj < j ? M[pj] : D[sw->parent], xt->nodes[j].off, xt->rest_s[j], f->scale, M[j]);
            }
            for (p = 0; p < xt->num_parts; p++) {
                uint32_t jn = xt->part_node[p], v0;
                const double *m;
                if (jn >= sw->count) {
                    continue;
                }
                m = M[jn];
                if (!sk_file_pts_ok(m, xt->part_pts[p], xt->part_np[p])) {
                    bad++;
                    continue;
                }
                st = sk_file_emit_part(ctx, f, xt, p, m, ds, SA1_SKIN_SET_BASE, b, NULL, NULL, 0, &v0, &tris);
                if (st != SA1_OK) {
                    return st;
                }
                parts++;
            }
        } else {
            /* (3) the game's worn model at each replaced index: the world's own draw (its snapshot: the vertices the game welded, its texlist and draw state),
               the world's rotation of that draw, placed from the swap point's parent's D by the worn chain's own offsets (as the world places it: MEASURED by
               skinparts_test SF14, 6.2e-5 units off the world's own draw for Sonic worn as a file where the index's own place D[n] is 0.0095 off); textured from
               the base's own archive through the capture */
            double M[SK_PARTS_CHAIN_MAX][12];
            for (j = 0; j < sw->count; j++) {
                int32_t pj = pxc->worn_par[s][j];
                sp_piece_m(v->mtx[(uint32_t)sw->first + j], pj >= 0 && (uint32_t)pj < j ? M[pj] : D[sw->parent], pxc->worn_off[s][j], one3, f->scale, M[j]);
            }
            for (j = 0; j < sw->count; j++) {
                uint32_t n = (uint32_t)sw->first + j, nt0 = b->nt;
                const sa1_cap_rec *r = sp_record(v->cap, v->live_model[n]);
                sa1_draw_state rds;
                sa1_emit_info ei;
                double w[12], m[12];
                if (r == NULL) {
                    continue;
                }
                /* the record's own matrix for the rotation (it is the draw v->mtx noted), the chain's place */
                sa1_capture_world_matrix(r, w);
                memcpy(m, M[j], sizeof m);
                {
                    uint32_t k;
                    for (k = 0; k < 3u; k++) {
                        m[4u * k + 0u] = w[4u * k + 0u] * f->scale;
                        m[4u * k + 1u] = w[4u * k + 1u] * f->scale;
                        m[4u * k + 2u] = w[4u * k + 2u] * f->scale;
                    }
                }
                sa1_capture_draw_state(r, &rds);
                memset(&ei, 0, sizeof ei);
                ei.reader = sa1_capture_read;
                ei.user = v->cap;
                ei.ds = &rds;
                ei.ctx = ctx;
                ei.cs = px->cs;
                ei.texlist = r->texlist;
                ei.depth = r->depth;
                ei.textured = 1;
                ei.source = (uint8_t)(rds.hand ? SA1_SOURCE_CHARACTER : SA1_SOURCE_MODEL);
                ei.resolve = sa1_capture_resolve;
                sa1_capture_model_snapshot(v->cap, r, &ei);
                st = sa1_pose_emit_model_ex(ctx, b, &ei, r->obj, m);
                if (st == SA1_ERR_OUT_OF_MEMORY) {
                    return st;
                }
                tris += b->nt - nt0;
                parts += st == SA1_OK;
            }
        }
        fc->frame.parts += parts;
        fc->frame.triangles += tris;
    }
    sk_file_left_out(ctx, fc, v, bad);
    return SA1_OK;
}

/* ---- D16: the aura file in the game's passes ------------------------------------------------------------------------------------------------------ */
int sk_parts_aura_pass(const sa1_capture *cap, uint32_t pass, double E[12])
{
    const sa1_cap_rec *recs = NULL;
    uint32_t n, i, p = 0, model0 = 0;
    float cm[4];
    double m0[12], inv[12];
    int have0 = 0;
    sp_ident(E);
    if (cap == NULL || pass >= SK_PARTS_AURA_PASSES) {
        return 0;
    }
    n = sa1_capture_records((sa1_capture *)(uintptr_t)cap, &recs);
    /* the aura's records: Ninja's action draws of models whose material list is the aura's; a new pass by its constant colour (sa1k_note_glow's rule) */
    for (i = 0; i < n; i++) {
        const sa1_cap_rec *r = &recs[i];
        const uint8_t *mp;
        float c[4];
        if (r->kind != SA1_CAP_NJMOTION || !(r->flags & SA1_CAPF_NJ_ACTION)) {
            continue;
        }
        mp = sa1_capture_read((void *)(uintptr_t)cap, r->obj, 0x28u);
        if (mp == NULL || (sa1_rd32(mp + 16) & SP_MASK) != SK_PARTS_AURA_MATS) {
            continue;
        }
        memcpy(c, r->cmat, sizeof c);
        if (!have0) {
            sa1_capture_world_matrix(r, m0);
            model0 = r->obj & SP_MASK;
            memcpy(cm, c, sizeof cm);
            have0 = 1;
            if (pass == 0u) {
                return 1;
            }
            continue;
        }
        if (memcmp(c, cm, sizeof c) != 0) {
            p++;
            memcpy(cm, c, sizeof cm);
        }
        if (p == pass && (r->obj & SP_MASK) == model0) {
            double mp_[12];
            sa1_capture_world_matrix(r, mp_);
            if (!sp_inv(m0, inv)) {
                return 0;
            }
            sp_mul(mp_, inv, E);
            return 1;
        }
        if (p > pass) {
            break;
        }
    }
    return 0;
}

/* the AURA tree posed by the BODY's rule (sa1_skin_file.c sk_pose_tree, the same lines) on this pair's base pose of Sonic's body (fc->sc_r / sc_known, which
   sk_file_append filled for the BODY right before), then the plant's shift of the BODY (fc->last_shift along v->up) */
static int sp_pose_aura(const sk_file *f, const sk_fchar *fc, struct sk_parts_char *pxc, const sk_view *v)
{
    const sk_tree *t = &f->xtree[SK_XT_AURA];
    const sk_btree *bt = &f->bt[SK_BT_BODY];
    const double (*R)[9] = (const double (*)[9])fc->sc_r;
    const uint8_t *known = fc->sc_known;
    double (*pos)[3] = pxc->apos, (*rf)[9] = pxc->arf, (*D)[12] = pxc->ad;
    uint8_t *onp = pxc->aonp;
    int32_t a = bt->anchor, P = bt->anchor_parent, vi = a >= 0 ? bt->view[a] : -1, x;
    uint32_t i, k;
    if (a < 0 || vi < 0 || !v->have[vi] || P < 0 || !known[P] || t->num_nodes > SK_FILE_NODES_MAX || (uint32_t)P >= t->num_nodes) {
        return 0;
    }
    for (i = 0; i < t->num_nodes; i++) {
        uint32_t s = i < bt->n ? i : 0u;
        double k9[9];
        if (i < bt->n && known[s]) {
            m3_mul_t(R[s], bt->rest_r[s], k9);
            m3_mul(k9, t->rest_r[i], rf[i]);
        } else if (t->nodes[i].parent >= 0) {
            int32_t pp = t->nodes[i].parent;
            m3_mul_t(rf[pp], t->rest_r[pp], k9);
            m3_mul(k9, t->rest_r[i], rf[i]);
        } else {
            memcpy(rf[i], t->rest_r[i], sizeof rf[i]);
        }
    }
    memset(onp, 0, SK_FILE_NODES_MAX);
    {
        const double *w = v->mtx[vi], *o = bt->off[a], *r = R[P];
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
            memcpy(pos[i], pos[P], sizeof pos[i]);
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
            D[i][4u * k + 3u] = pos[i][k] + fc->last_shift * v->up[k];
        }
    }
    return 1;
}

int sk_parts_aura(sa1_context *ctx, const struct sk_file *f, struct sk_fchar *fc, const sk_view *v, sa1_meshbuf *b)
{
    const struct sk_parts *px = f != NULL ? f->px : NULL;
    struct sk_parts_char *pxc = fc != NULL ? fc->pxc : NULL;
    const sk_tree *t;
    uint32_t pass, p, drew = 0, bad = 0, first_parts = 0;
    if (px == NULL || pxc == NULL || v == NULL || !px->aura || pxc->ad == NULL || v->super_torso || (v->anim & SA1_SKIN_ANIM_AURA_SHELLS) ||
        !(v->anim & SA1_SKIN_ANIM_GLOW) || v->glow_n <= 0 || v->have == NULL || v->mtx == NULL) {
        return 0;           /* D6's shells (a Super pair: the Super body's own, the super lane's rule) */
    }
    if (fc->curled_pair && f->have_tree[SK_TREE_CURLED] && f->bt[SK_BT_CURLED].obj >= 0) {
        return 0;           /* a CURLED file's pair: its shells (the AURA is built on the BODY's skeleton) */
    }
    if (!sp_pose_aura(f, fc, pxc, v)) {
        return 0;
    }
    t = &f->xtree[SK_XT_AURA];
    for (pass = 0; pass < (uint32_t)v->glow_n && pass < SK_PARTS_AURA_PASSES; pass++) {
        double E[12];
        sa1_draw_state gs;
        uint32_t t0 = b->nt, parts = 0;
        sp_ident(E);
        if (pass > 0u) {
            /* E_p = m_p(n) * m_0(n)^-1 from the view's first draw of each pass (the same aura node in both), else from the capture's records */
            double inv[12];
            if (v->glow_m != NULL && v->glow_model != NULL && v->glow_model[pass] != 0u && v->glow_model[pass] == v->glow_model[0] && sp_inv(v->glow_m[0], inv)) {
                sp_mul(v->glow_m[pass], inv, E);
            } else if (!sk_parts_aura_pass(v->cap, pass, E)) {
                sp_ident(E);
            }
        }
        sk_file_glow_state(f, v, pass, &gs);
        for (p = 0; p < t->num_parts; p++) {
            uint32_t v0;
            double m[12];
            sa1_status st;
            sp_mul(E, pxc->ad[t->part_node[p]], m);
            if (!sk_file_pts_ok(m, t->part_pts[p], t->part_np[p])) {
                bad++;
                continue;
            }
            st = sk_file_emit_part(ctx, f, t, p, m, &gs, SA1_SKIN_SET_BASE, b, NULL, NULL, 1, &v0, NULL);
            if (st != SA1_OK) {
                break;
            }
            parts++;
        }
        sk_file_glow_gold(v, b, t0, b->nt);
        if (pass == 0u) {
            first_parts = parts;
        }
        drew += parts;
    }
    sk_file_left_out(ctx, fc, v, bad);
    fc->frame.aura_parts = first_parts;
    return drew != 0u;
}

/* ---- D17: the head task and the three passes ----------------------------------------------------------------------------------------------------- */
static int sp_is_head(const uint8_t *(*read)(void *user, uint32_t g, uint32_t n), void *user, uint32_t tp, uint32_t player)
{
    const uint8_t *p = read(user, tp, 0x24u), *q;
    if (p == NULL || (sa1_rd32(p + SK_PARTS_TASK_EXEC) & SP_MASK) != (SK_PARTS_HEAD_EXEC & SP_MASK)) {
        return 0;
    }
    q = read(user, sa1_rd32(p + SK_PARTS_TASK_TWP), 0x20u);
    return q != NULL && q[SK_PARTS_TWP_PLAYER] == (uint8_t)player;
}

uint32_t sk_parts_head_task(const uint8_t *(*read)(void *user, uint32_t g, uint32_t n), void *user, uint32_t player, uint32_t cache)
{
    uint32_t lv;
    if (read == NULL) {
        return 0u;
    }
    if (cache != 0u && sp_is_head(read, user, cache, player)) {
        return cache;
    }
    for (lv = 0; lv < SK_PARTS_TASK_LEVELS; lv++) {
        const uint8_t *h = read(user, SK_PARTS_TASK_LISTS + 4u * lv, 4u);
        uint32_t tp = h != NULL ? sa1_rd32(h) : 0u, guard = 0;
        while (tp != 0u && guard++ < SK_PARTS_TASK_STEPS) {
            const uint8_t *p;
            if (sp_is_head(read, user, tp, player)) {
                return tp;
            }
            p = read(user, tp + SK_PARTS_TASK_NEXT, 4u);
            tp = p != NULL ? sa1_rd32(p) : 0u;
        }
    }
    return 0u;
}

/* njCalcVector(NULL, v, dst) after njPushMatrix(unit), njRotateY(ay) when ay != 0, njRotateZ(az) when az != 0: Ninja's row vectors, M = Rz * Ry (each rotation
   pre-multiplies, rt_matrix.c), dst = v * M: first z's turn in the x-y plane, then y's in the z-x plane */
static void sp_rot(const float in[3], int32_t ay, int32_t az, float out[3])
{
    double x = (double)in[0], y = (double)in[1] + (double)SK_PARTS_Q_PIVOT, z = (double)in[2];
    const double k = 6.283185307179586476925 / 65536.0;
    if (az != 0) {
        double a = (double)(uint16_t)(uint32_t)az * k, c = cos(a), s = sin(a), x1 = x * c - y * s, y1 = x * s + y * c;
        x = x1;
        y = y1;
    }
    if (ay != 0) {
        double a = (double)(uint16_t)(uint32_t)ay * k, c = cos(a), s = sin(a), x2 = x * c + z * s, z2 = z * c - x * s;
        x = x2;
        z = z2;
    }
    out[0] = (float)x;
    out[1] = (float)((float)y - SK_PARTS_Q_PIVOT);
    out[2] = (float)z;
}

uint32_t sk_parts_quill_passes(const float *pts_in, const float *nrm_in, uint32_t n, const int32_t ang[3], float *pts_out, float *nrm_out)
{
    int32_t angz = (int32_t)((uint32_t)ang[0] + (uint32_t)ang[2]), angy = ang[1];
    uint32_t v, moved = 0;
    if (pts_in == NULL || pts_out == NULL) {
        return 0u;
    }
    /* pass 1: x < -2.0, the full angles */
    for (v = 0; v < n; v++) {
        if (pts_in[3u * v] < SK_PARTS_Q1_X) {
            sp_rot(pts_in + 3u * v, angy, angz, pts_out + 3u * v);
        }
    }
    /* pass 2: x < -1.2, the half angles (every point of pass 1 again) */
    for (v = 0; v < n; v++) {
        if (pts_in[3u * v] < SK_PARTS_Q2_X) {
            sp_rot(pts_in + 3u * v, angy >> 1, angz >> 1, pts_out + 3u * v);
            moved++;
        }
    }
    /* pass 3: the normals with x < -0.6, the quarter angles, the points' pivot (the Dreamcast's quirk, transcribed) */
    if (nrm_in != NULL && nrm_out != NULL) {
        for (v = 0; v < n; v++) {
            if (nrm_in[3u * v] < SK_PARTS_Q3_X) {
                sp_rot(nrm_in + 3u * v, angy >> 2, angz >> 2, nrm_out + 3u * v);
            }
        }
    }
    return moved;
}

const uint8_t *sk_parts_quills(const struct sk_file *f, struct sk_fchar *fc, const sk_view *v, uint32_t *np)
{
    const struct sk_parts *px = f != NULL ? f->px : NULL;
    struct sk_parts_char *pxc = fc != NULL ? fc->pxc : NULL;
    const uint8_t *tw;
    uint32_t twp, n, k, moved = 0;
    int32_t cur[3], use[3];
    float *cp, *cn;
    double largest = 0.0;
    int ok = 1;
    if (np != NULL) {
        *np = 0u;
    }
    if (px == NULL || pxc == NULL || v == NULL || np == NULL || !px->q_ok || pxc->copy == NULL || !(v->anim & SA1_SKIN_ANIM_QUILLS) || v->super_torso) {
        return NULL;        /* off (the owner's answer 38: the positive bit only), not built like Sonic's head, a Super pair */
    }
    n = pxc->np;
    if (pxc->q_have && pxc->q_pair == fc->pairs) {
        if (pxc->q_answer != NULL) {
            *np = n;
        }
        return pxc->q_answer;       /* this pair's copy (the BODY's node 22 and the HEAD file ask for the same one) */
    }
    pxc->q_have = 1;
    pxc->q_pair = fc->pairs;
    pxc->q_answer = NULL;
    if (v->cap == NULL) {
        return NULL;
    }
    pxc->task = sk_parts_head_task(sa1_capture_read, v->cap, v->player, pxc->task);
    if (pxc->task == 0u) {
        return NULL;        /* no head task: the head as the model has it (as Sonic's own then) */
    }
    twp = sp_cap32(v->cap, pxc->task + SK_PARTS_TASK_TWP, &ok);
    tw = ok ? sa1_capture_read(v->cap, twp, 0x20u) : NULL;
    if (tw == NULL) {
        return NULL;
    }
    fc->frame.quills_found = 1u;
    cur[0] = sa1_rds32(tw + SK_PARTS_TWP_ANG);
    cur[1] = sa1_rds32(tw + SK_PARTS_TWP_ANG + 4u);
    cur[2] = sa1_rds32(tw + SK_PARTS_TWP_ANG + 8u);
    /* the angles of the copy the world DREW this pair: its display draws on sub step 0 the copy the head task built on the last pair's sub step 1, with that
       step's angles, which the task held after the last pair (read then); the world's memory after this pair holds the next copy (SF16 measures both) */
    if (pxc->ang_have && pxc->ang_pair + 1u == fc->pairs) {
        memcpy(use, pxc->ang_last, sizeof use);
    } else {
        memcpy(use, cur, sizeof use);
    }
    memcpy(pxc->ang_last, cur, sizeof cur);
    pxc->ang_pair = fc->pairs;
    pxc->ang_have = 1;
    if ((int8_t)tw[SK_PARTS_TWP_MODE] != 1) {
        return NULL;        /* the head step does not run (mode 1 only): the head as the model has it */
    }
    /* the world's own head is the morph copy (its node 22 drawn from D_8C1C5F14[0]); else the face code hangs another head there (talking): the model's */
    if (v->live_model != NULL) {
        uint32_t copy = sp_cap32(v->cap, SP_MORPH_ARRAY, &ok) & SP_MASK;
        if (!ok || copy == 0u || v->live_model[SP_HEAD_NODE] != copy) {
            return NULL;
        }
    }
    cp = (float *)(void *)pxc->copy;
    cn = (float *)(void *)(pxc->copy + 12u * n);
    sk_parts_quill_passes((const float *)(const void *)px->q_pts, (const float *)(const void *)px->q_nrm, n, use, cp, px->q_nrm != NULL ? cn : NULL);
    for (k = 0; k < n; k++) {
        const float *o = (const float *)(const void *)(px->q_pts + 12u * k);
        double dx = (double)cp[3u * k] - (double)o[0], dy = (double)cp[3u * k + 1u] - (double)o[1], dz = (double)cp[3u * k + 2u] - (double)o[2];
        double d = sqrt(dx * dx + dy * dy + dz * dz);
        if (d > 1e-6) {
            moved++;
        }
        if (d > largest) {
            largest = d;
        }
    }
    fc->frame.quills_moved = moved;
    fc->frame.quills_largest = (float)largest;
    fc->frame.quills_ang[0] = use[0];
    fc->frame.quills_ang[1] = use[1];
    fc->frame.quills_ang[2] = use[2];
    pxc->q_answer = pxc->copy;
    *np = n;
    return pxc->copy;
}

/* ---- tests ---------------------------------------------------------------------------------------------------------------------------------------------- */
int sk_parts_test_swap(const struct sk_parts *px, uint32_t s, sk_parts_swap *out)
{
    if (px == NULL || s >= SK_PARTS_SWAPS) {
        memset(out, 0, sizeof *out);
        return 0;
    }
    *out = px->sw[s];
    return 1;
}

void sk_parts_test_char(const struct sk_parts_char *pxc, uint32_t choice[SK_PARTS_SWAPS], const uint8_t **copy, uint32_t *np, uint32_t *task)
{
    if (pxc == NULL) {
        memset(choice, 0, SK_PARTS_SWAPS * sizeof choice[0]);
        *copy = NULL;
        *np = 0u;
        *task = 0u;
        return;
    }
    memcpy(choice, pxc->choice, SK_PARTS_SWAPS * sizeof choice[0]);
    *copy = pxc->copy;
    *np = pxc->np;
    *task = pxc->task;
}
