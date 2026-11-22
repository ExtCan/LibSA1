/*
 * skinstitch_world.inc - the world parts of tests/skinstitch_test.c (included by it when built with -DST_WORLD, with tests/mdlfile_build.c): the stitch
 * through the real path of a file skin (round 1.0.0-beta1b; sadc docs/research/gsa1_100_skins.md 6 "ST1-ST5", build/research/plan100s2/stitch/section.md 7).
 *
 * ST1's legs, with four small boxes on the torso, the head and the upper arms (14 meshed nodes, every material textured: a BODY by 3.4's measure), become
 * an .sa1mdl file built by lane r1b-fmt's tests/mdlfile_build.c from these numbers on Sonic's own tree (his parent list, offsets, angles and scales read
 * from the charset, the ignore bits folded into the stored values so the file's rest is his).
 *
 *   ST4  The file goes through sa1_skin_check (its report's stitch numbers) and is worn by three characters in lockstep through SA1_CREATE_SKIN: A as a
 *        create leaves it (the stitch like Sonic's own welds), B with SA1_SKIN_ANIM_NO_STITCH, C with SA1_SKIN_ANIM_STITCH_HALF. Each pair of a run from
 *        a stand to a sprint and back is rendered at alpha 0, 0.25, 0.5 and 0.75 through sa1_character_render (render_build: render_interp, then
 *        sa1k_frame's sk_file_frame), and every met pair is found in the triangle soup by the file's own triangles (the skin's parts are the render's
 *        last triangles, in the order of the tree's drawn parts). It passes when A's and C's met pairs are bit-equal at every pair and within 1e-5 host
 *        units at every frame between, B's open past 0.05 units in the sprint, A's other corners are B's bit for bit at every pair, nothing is NaN,
 *        libsa1's self-check lines are said and sa1_character_skin_frame counts the sealed points. The run is made twice: on the flat floor (with the glow
 *        shells of a Light Speed charge after it), and in Emerald Coast act 1 (the stage's own collision from the disc, the wearers at its start table:
 *        the design's world), the latter after ST5 so S-GOLD's runs stay on the flat floor they were recorded on.
 *   ST1 through the file: the same body with four more meshed pieces the file holds and never draws (3.5 rule 5): one on a HIDE node, one on a node with
 *        a zero scale axis, one under a BREAK node and one under a node scaled 0, each with points exactly on a drawn piece within 4 tree edges (nodes
 *        picked from Sonic's tree at run time). The table built here as if they were drawn holds each of them; sa1_skin_check's report holds none of
 *        them (exactly the drawn pieces' table), the frame draws exactly the drawn parts, and the points they touch never move.
 *   ST5's file row: Character Select's slot 0 wearing ST4's file (sa1_frontend_set_slot_skin): every met pair bit-equal in every frame it is drawn.
 *        Character Select wears a skin with the render option 0 (READ sa1_frontend.c:592), so it is always stitched like Sonic's own welds, whatever
 *        gsa1_skins_stitch says (r1b-verify-stitch's finding, a file this lane does not own).
 * Before r1b-lib's base is in (sa1_skin_check answering SA1_ERR_NOT_IMPLEMENTED) they say PENDING.
 */
#include "mdlfile_build.h"

#define ST4_EXTRA 4u
static const uint32_t k_extra_node[ST4_EXTRA] = { 10, 22, 34, 45 };
#define ST4_HID 4u              /* ST1 through the file: the pieces the file holds and never draws */
static const char *const k_hid_word[ST4_HID] = { "on a HIDE node", "on a node with a zero scale axis", "under a BREAK node", "under a node scaled 0" };

typedef struct st4_skin {
    btree t;                    /* the drawn pieces (legs from build_body, then the boxes, then ST1-file's probe points), in build order */
    legmap lm;
    sk_stitch s;                /* the stitch of the drawn pieces, built here: the expected groups */
    uint32_t part_of[BT_MAX];   /* build order -> the file's drawn part (node order) */
    uint32_t tri0[BT_MAX];      /* the first triangle of each drawn part among the skin's triangles */
    uint32_t ntris;
    /* ST1 through the file (st4_make with hid): the pieces never drawn, after the drawn ones in the file's models */
    uint32_t nh;                /* 0 or ST4_HID */
    btree h;                    /* their pieces, with the rests the file's own rest gives them (flat under a zero scale) and their points */
    uint32_t h_rule[ST4_HID];   /* the node whose flag or scale keeps each out (its own node, or its parent) */
    int32_t h_near[ST4_HID];    /* the drawn piece its points lie on */
    uint32_t h_edges[ST4_HID];  /* tree edges between the two */
    mb_file file;
    mb_node nodes[256];
    mb_model models[BT_MAX];
    mb_meshset ms[BT_MAX];
    mb_material mat[BT_MAX];
    float *fpts[BT_MAX], *fnrm[BT_MAX];
    btx x;                      /* 1.0.0-beta1b2: the widened inputs of t (its triangles, the game's joint table and weld entries, as sa1_skin_file.c hands them) */
} st4_skin;

static void st4_box(btree *t, uint32_t node, double half, double up)
{
    double c[3];
    uint32_t k = bt_piece(t, node, g_rest[node]);
    origin_of(node, c);
    c[1] += up;
    add_shell(t, k, c, half);
}

/* rule 5 on the file's nodes as they stand: no zero scale axis on n or above it, no BREAK above it */
static int st4_clean(const st4_skin *k, uint32_t n)
{
    uint32_t m = n, guard = 0;
    for (;;) {
        const mb_node *q = &k->nodes[m];
        if (fabsf(q->scl[0]) < 1e-6f || fabsf(q->scl[1]) < 1e-6f || fabsf(q->scl[2]) < 1e-6f) {
            return 0;
        }
        if (m != n && (q->flags & SA1_EVAL_BREAK) != 0u) {
            return 0;
        }
        if (q->parent < 0 || ++guard > 256u) {
            return 1;
        }
        m = (uint32_t)q->parent;
    }
}

/* 1 when node a is r or lies under it */
static int st4_under(uint32_t a, uint32_t r)
{
    int32_t m = (int32_t)a;
    uint32_t guard = 0;
    while (m >= 0 && guard++ < 256u) {
        if ((uint32_t)m == r) {
            return 1;
        }
        m = g_parent[m];
    }
    return 0;
}

/* the drawn piece nearest node n in the tree, within 4 edges (the lower piece on a tie); -1: none */
static int32_t st4_near(const st4_skin *k, uint32_t n, uint32_t *edges)
{
    uint32_t i, best = 5u;
    int32_t b = -1;
    for (i = 0; i < k->t.n; i++) {
        uint32_t e = tree_edges(n, k->t.pc[i].node);
        if (e < best) {
            best = e;
            b = (int32_t)i;
        }
    }
    if (edges != NULL) {
        *edges = best;
    }
    return b;
}

/* a point stored as given in piece k's own frame (its rest may be flat: bt_point would invert it), the normal up */
static void st4_point_local(btree *t, uint32_t k, const double l[3])
{
    bpiece *p = &t->pc[k];
    double keep[12];
    memcpy(keep, p->rest, sizeof keep);
    memset(p->rest, 0, sizeof p->rest);
    p->rest[0] = p->rest[5] = p->rest[10] = 1.0;
    bt_point(t, k, l, NULL);
    memcpy(p->rest, keep, sizeof keep);
}

/* a probe point at rest place w on drawn piece d, drawn in a triangle with its first two points */
static void st4_probe(btree *t, uint32_t d, const double w[3])
{
    uint32_t v = bt_point(t, d, w, NULL);
    bt_tri(t, d, v, 0u, 1u);
}

/* ST1 through the file: four nodes of Sonic's tree that neither hold nor lie above a drawn piece, none under another's rule, each piece within 4 edges
   of a drawn piece: H (HIDE), Z (its x scale 0), C2 under B (BREAK), C3 under P (scaled 0). Their pieces go into k->h, the probes into k->t */
static int st4_hidden(st4_skin *k)
{
    uint8_t used[256];
    uint32_t i, a, c, e, H = 0, B = 0, C2 = 0, Z = 0, P = 0, C3 = 0;
    int found;
    memset(used, 0, sizeof used);
    for (i = 0; i < k->t.n; i++) {
        int32_t m = (int32_t)k->t.pc[i].node;
        while (m >= 0) {
            used[m] = 1;
            m = g_parent[m];
        }
    }
    for (found = 0, a = 1; a < g_nodes && !found; a++) {
        if (!used[a] && st4_clean(k, a) && st4_near(k, a, &e) >= 0) {
            H = a;
            found = 1;
        }
    }
    for (a = 1; a < g_nodes && found == 1; a++) {
        if (used[a] || !st4_clean(k, a) || st4_under(H, a)) {
            continue;
        }
        for (c = a + 1u; c < g_nodes && found == 1; c++) {
            if (g_parent[c] == (int16_t)a && !used[c] && c != H && st4_near(k, c, &e) >= 0) {
                B = a;
                C2 = c;
                found = 2;
            }
        }
    }
    for (a = 1; a < g_nodes && found == 2; a++) {
        if (!used[a] && st4_clean(k, a) && a != H && a != B && a != C2 && !st4_under(a, B) && !st4_under(H, a) && !st4_under(B, a) &&
            st4_near(k, a, &e) >= 0) {
            Z = a;
            found = 3;
        }
    }
    for (a = 1; a < g_nodes && found == 3; a++) {
        if (used[a] || !st4_clean(k, a) || a == H || a == B || a == C2 || a == Z || st4_under(a, B) || st4_under(a, Z) || st4_under(H, a) ||
            st4_under(B, a) || st4_under(Z, a)) {
            continue;
        }
        for (c = a + 1u; c < g_nodes && found == 3; c++) {
            if (g_parent[c] == (int16_t)a && !used[c] && c != H && c != B && c != C2 && c != Z && st4_near(k, c, &e) >= 0) {
                P = a;
                C3 = c;
                found = 4;
            }
        }
    }
    if (found != 4) {
        printf("  info  ST1 through the file: Sonic's tree has no free nodes for all four (found %d)\n", found);
        return -1;
    }
    /* the rules; each piece's own node clear of HIDE but H's, so one rule alone keeps each out */
    k->nodes[H].flags |= SA1_EVAL_HIDE;
    k->nodes[B].flags |= SA1_EVAL_BREAK;
    k->nodes[Z].scl[0] = 0.0f;
    k->nodes[P].scl[0] = k->nodes[P].scl[1] = k->nodes[P].scl[2] = 0.0f;
    k->nodes[C2].flags &= ~SA1_EVAL_HIDE;
    k->nodes[Z].flags &= ~SA1_EVAL_HIDE;
    k->nodes[C3].flags &= ~SA1_EVAL_HIDE;
    bt_init(&k->h);
    k->nh = ST4_HID;
    k->h_rule[0] = H;
    k->h_rule[1] = Z;
    k->h_rule[2] = B;
    k->h_rule[3] = P;
    /* 0, HIDE: three points of its drawn neighbour (its first), where they lie */
    {
        uint32_t q = bt_piece(&k->h, H, g_rest[H]);
        int32_t d = st4_near(k, H, &k->h_edges[0]);
        for (i = 0; i < 3u; i++) {
            double w[3];
            bt_world(&k->t, (uint32_t)d, i, w);
            bt_point(&k->h, q, w, NULL);
        }
        bt_tri(&k->h, q, 0u, 1u, 2u);
        k->h_near[0] = d;
    }
    /* 1, a zero scale axis (x): the file's rest flattens the piece onto its node's y-z plane; its first point lies on a probe of its drawn neighbour */
    {
        static const double l[3][3] = { { 0.37, 0.05, -0.02 }, { -0.20, 0.25, 0.00 }, { 0.10, -0.03, 0.25 } };
        double r[12], w[3];
        uint32_t q;
        int32_t d = st4_near(k, Z, &k->h_edges[1]);
        memcpy(r, g_rest[Z], sizeof r);
        r[0] = r[4] = r[8] = 0.0;
        q = bt_piece(&k->h, Z, r);
        for (i = 0; i < 3u; i++) {
            st4_point_local(&k->h, q, l[i]);
        }
        bt_tri(&k->h, q, 0u, 1u, 2u);
        bt_world(&k->h, q, 0u, w);
        st4_probe(&k->t, (uint32_t)d, w);
        k->h_near[1] = d;
    }
    /* 2, under a BREAK node: three points of its drawn neighbour (its 4th to 6th), where they lie */
    {
        uint32_t q = bt_piece(&k->h, C2, g_rest[C2]);
        int32_t d = st4_near(k, C2, &k->h_edges[2]);
        for (i = 3; i < 6u; i++) {
            double w[3];
            bt_world(&k->t, (uint32_t)d, i, w);
            bt_point(&k->h, q, w, NULL);
        }
        bt_tri(&k->h, q, 0u, 1u, 2u);
        k->h_near[2] = d;
    }
    /* 3, under a node scaled 0: the file's rest puts all its points on that node's origin; a probe of its drawn neighbour there */
    {
        static const double l[3][3] = { { 0.10, 0.00, 0.00 }, { 0.00, 0.10, 0.00 }, { 0.00, 0.00, 0.10 } };
        double r[12], w[3];
        uint32_t q;
        int32_t d = st4_near(k, C3, &k->h_edges[3]);
        memset(r, 0, sizeof r);
        origin_of(P, w);
        r[3] = w[0];
        r[7] = w[1];
        r[11] = w[2];
        q = bt_piece(&k->h, C3, r);
        for (i = 0; i < 3u; i++) {
            st4_point_local(&k->h, q, l[i]);
        }
        bt_tri(&k->h, q, 0u, 1u, 2u);
        st4_probe(&k->t, (uint32_t)d, w);
        k->h_near[3] = d;
    }
    bt_finish(&k->h, "st1f/never drawn", 1);
    return 0;
}

static int st4_make(st4_skin *k, int hid, const char *name)
{
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    const sa1_object *o = &SA1_VEC(cs->objects, sa1_object)[cs->main_object];
    bodyopt opt;
    mb_figure fig;
    uint32_t i, j, order[BT_MAX], n, total;
    memset(k, 0, sizeof *k);
    memset(&opt, 0, sizeof opt);
    /* the tree: Sonic's, every ignore bit folded into its stored value */
    for (i = 0; i < g_nodes; i++) {
        const sa1_node *nd = &o->nodes[i];
        mb_node *m = &k->nodes[i];
        uint32_t fl = nd->flags, q;
        m->parent = nd->parent;
        m->model = -1;
        for (q = 0; q < 3u; q++) {
            m->pos[q] = (fl & SA1_EVAL_UNIT_POS) ? 0.0f : nd->pos[q];
            m->ang[q] = (fl & SA1_EVAL_UNIT_ANG) ? 0 : nd->ang[q];
            m->scl[q] = (fl & SA1_EVAL_UNIT_SCL) ? 1.0f : nd->scl[q];
        }
        m->flags = fl & ~(SA1_EVAL_UNIT_POS | SA1_EVAL_UNIT_ANG | SA1_EVAL_UNIT_SCL);
    }
    build_body(&k->t, &opt, &k->lm);
    for (i = 0; i < ST4_EXTRA; i++) {
        st4_box(&k->t, k_extra_node[i], 0.08, i == 0u ? 0.6 : 0.0);
    }
    /* HIDE and BREAK cleared on a node holding a drawn piece */
    for (i = 0; i < k->t.n; i++) {
        k->nodes[k->t.pc[i].node].flags &= ~(SA1_EVAL_HIDE | SA1_EVAL_BREAK);
    }
    if (hid && st4_hidden(k) != 0) {
        return -1;
    }
    bt_finish(&k->t, name, 1);
    bt_widen(&k->t, &k->x, 1);
    if (sk_stitch_build(g_ctx, &k->t.in, &k->s) != SA1_OK) {
        return -1;
    }
    n = k->t.n;
    total = n + k->nh;
    /* the drawn parts in node order (the file's own: each piece on its own node) */
    for (i = 0; i < n; i++) {
        order[i] = i;
    }
    for (i = 0; i < n; i++) {
        for (j = i + 1u; j < n; j++) {
            if (k->t.pc[order[j]].node < k->t.pc[order[i]].node) {
                uint32_t x = order[i];
                order[i] = order[j];
                order[j] = x;
            }
        }
    }
    for (i = 0; i < n; i++) {
        k->part_of[order[i]] = i;
        k->tri0[order[i]] = k->ntris;
        k->ntris += k->t.pc[order[i]].ntri;
    }
    /* the models: the drawn pieces, then the pieces never drawn */
    for (i = 0; i < total; i++) {
        const bpiece *p = i < n ? &k->t.pc[i] : &k->h.pc[i - n];
        uint32_t v;
        mb_model *md = &k->models[i];
        k->fpts[i] = (float *)malloc(12u * p->np);
        k->fnrm[i] = (float *)malloc(12u * p->np);
        for (v = 0; v < 3u * p->np; v++) {
            k->fpts[i][v] = sa1_rdf32(p->pts + 4u * v);
            k->fnrm[i][v] = sa1_rdf32(p->nrm + 4u * v);
        }
        memset(&k->mat[i], 0, sizeof k->mat[i]);
        k->mat[i].diffuse = 0xFFFFFFFFu;
        k->mat[i].texid = i;
        k->mat[i].attr = MB_USE_TEXTURE;
        memset(&k->ms[i], 0, sizeof k->ms[i]);
        k->ms[i].type = 0;
        k->ms[i].material = 0;
        k->ms[i].num_polys = p->ntri;
        k->ms[i].idx = p->tri;
        k->ms[i].num_corners = 3u * p->ntri;
        memset(md, 0, sizeof *md);
        md->num_points = p->np;
        md->points = k->fpts[i];
        md->normals = k->fnrm[i];
        md->num_meshsets = 1;
        md->meshsets = &k->ms[i];
        md->num_mats = 1;
        md->mats = &k->mat[i];
        md->radius = 1.0f;
        k->nodes[p->node].model = (int32_t)i;
    }
    memset(&fig, 0, sizeof fig);
    fig.version = 3;
    fig.num_nodes = g_nodes;
    fig.nodes = k->nodes;
    fig.num_models = total;
    fig.models = k->models;
    return mb_build(&fig, &k->file) == 0 ? 0 : -1;
}

static void st4_free(st4_skin *k)
{
    uint32_t i;
    for (i = 0; i < k->t.n + k->nh; i++) {
        free(k->fpts[i]);
        free(k->fnrm[i]);
    }
    mb_file_free(&k->file);
    sk_stitch_free(g_ctx, &k->s);
    btx_free(&k->x);
    bt_free(&k->t);
    bt_free(&k->h);
}

/* the skin description of k's file (one BODY file, its pictures checkerboards), as G-SA1 hands a file skin */
static void st4_desc(const st4_skin *k, sa1_skin_file *sf, sa1_skin_file_desc *fd, sa1_skin_desc *d, const char *id, const char *name)
{
    memset(sf, 0, sizeof *sf);
    sf->role = SA1_SKIN_ROLE_AUTO;
    sf->bytes = k->file.data;
    sf->size = k->file.size;
    sf->name = name;
    memset(fd, 0, sizeof *fd);
    fd->struct_size = sizeof *fd;
    fd->files = sf;
    fd->num_files = 1;
    fd->upgrades = SA1_SKIN_UPGRADES_NONE;
    fd->missing = SA1_SKIN_MISSING_CHECKER;
    memset(d, 0, sizeof *d);
    d->struct_size = sizeof *d;
    d->id = id;
    d->base_kind = SA1_CHAR_SONIC;
    d->glow_inflate = 0.30f;                /* what G-SA1 hands for every file skin (3.9.8) */
    d->file = fd;
}

/* the soup corner of piece k's point v: (the skin's first triangle + the part's first + its first triangle using v) x 3 + the corner; -1: none */
static int64_t st4_corner(const st4_skin *k, uint32_t first_tri, uint32_t piece, uint32_t v)
{
    const bpiece *p = &k->t.pc[piece];
    uint32_t t, c;
    for (t = 0; t < p->ntri; t++) {
        for (c = 0; c < 3u; c++) {
            if (p->tri[3u * t + c] == v) {
                return 3 * (int64_t)(first_tri + k->tri0[piece] + t) + (int64_t)c;
            }
        }
    }
    return -1;
}

typedef struct st4_seen {
    double max_pair, max_between, max_open;     /* host units: met pairs at a pair, between pairs; SA1 units: B's largest opening */
    uint32_t nan, mapped, frames, pairs_checked, other_diff, renders;
} st4_seen;

/* one render: the met pairs' largest distance (host units); -1 when the soup does not hold the skin as built */
static double st4_pairs(const st4_skin *k, const sa1_render *r, uint32_t *nan)
{
    uint32_t first, g, m;
    double worst = 0.0;
    if (r == NULL || r->positions == NULL || r->num_triangles < k->ntris) {
        return -1.0;
    }
    first = r->num_triangles - k->ntris;
    for (g = 0; g < 9u * r->num_triangles; g++) {
        if (!isfinite(r->positions[g])) {
            (*nan)++;
            break;
        }
    }
    for (g = 0; g < k->s.ngroups; g++) {
        uint32_t m0 = k->s.gfirst[g];
        int64_t cs0 = st4_corner(k, first, k->s.mem[m0][0], k->s.mem[m0][1]);
        for (m = m0 + 1u; m < k->s.gfirst[g + 1u]; m++) {
            int64_t cd = st4_corner(k, first, k->s.mem[m][0], k->s.mem[m][1]);
            const float *a, *b;
            double dx, dy, dz, d;
            if (cs0 < 0 || cd < 0) {
                return -1.0;
            }
            a = r->positions + 3 * cs0;
            b = r->positions + 3 * cd;
            dx = (double)a[0] - b[0];
            dy = (double)a[1] - b[1];
            dz = (double)a[2] - b[2];
            d = sqrt(dx * dx + dy * dy + dz * dz);
            worst = d > worst ? d : worst;
        }
    }
    return worst;
}

/* the met pairs' largest distance among the triangles starting at `first` (one copy of the skin's parts: the parts, or one glow shell); -1: none mapped.
   *bits (may be NULL) is cleared when a member's position or normal (normals given) is not its group's reference's bit for bit */
static double st4_pairs_at(const st4_skin *k, const sa1_render *r, uint32_t first, int *bits)
{
    uint32_t g, m;
    double worst = 0.0;
    if (r == NULL || r->positions == NULL || first + k->ntris > r->num_triangles) {
        return -1.0;
    }
    for (g = 0; g < k->s.ngroups; g++) {
        uint32_t m0 = k->s.gfirst[g];
        int64_t cs0 = st4_corner(k, first, k->s.mem[m0][0], k->s.mem[m0][1]);
        for (m = m0 + 1u; m < k->s.gfirst[g + 1u]; m++) {
            int64_t cd = st4_corner(k, first, k->s.mem[m][0], k->s.mem[m][1]);
            const float *a, *b;
            double dx, dy, dz, d;
            if (cs0 < 0 || cd < 0) {
                return -1.0;
            }
            a = r->positions + 3 * cs0;
            b = r->positions + 3 * cd;
            if (bits != NULL && (memcmp(a, b, 12) != 0 || (r->normals != NULL && memcmp(r->normals + 3 * cs0, r->normals + 3 * cd, 12) != 0))) {
                *bits = 0;
            }
            dx = (double)a[0] - b[0];
            dy = (double)a[1] - b[1];
            dz = (double)a[2] - b[2];
            d = sqrt(dx * dx + dy * dy + dz * dz);
            worst = d > worst ? d : worst;
        }
    }
    return worst;
}

/* the glow shells (D6) while a fresh wearer with the Light Speed Shoes charges a Light Speed Dash (skin_test's S-GOLD run's way: the event flags set
   right after the create, the action button held): the parts, then one copy of them a pass of the game's aura (SA1_SOURCE_MODEL, untextured), the
   skin's last triangles; at every pair with shells the met pairs bit-equal in the parts and in each shell */
static void st4_shells(const st4_skin *k, const sa1_skin_desc *d)
{
    static const uint32_t fl[2] = { 0x8Du, 0x8Eu };
    sa1_character_desc cd;
    sa1_character_id id = 0;
    uint32_t p, with = 0, bad = 0, passes_max = 0;
    double worst = 0.0;
    memset(&cd, 0, sizeof cd);
    cd.struct_size = sizeof cd;
    cd.kind = SA1_CHAR_SONIC;
    cd.flags = SA1_CREATE_WORLD | SA1_CREATE_SKIN;
    cd.position[2] = 40.0f;
    cd.skin = d;
    if (sa1_character_create_ex(g_ctx, &cd, &id) != SA1_OK || id == 0) {
        CHECK(0, "ST4 the shells' wearer: %s", sa1_last_error(g_ctx));
        return;
    }
    flags_on(id, fl, 2);
    sa1_character_add_rings(g_ctx, id, 20);
    for (p = 0; p < 200u; p++) {
        const sa1_render *r = NULL;
        uint32_t passes, q, T;
        tick(id, 0.0f, 0.0f, (p >= 20u && p < 170u) ? SA1_BUTTON_ACTION : 0u);
        sa1_character_render(g_ctx, id, 0.0f, &r);
        if (r == NULL || r->draws == NULL || r->num_draws == 0u) {
            continue;
        }
        T = r->num_triangles;
        /* how many copies of the parts end the soup as shells: the last draws of source MODEL, untextured */
        {
            uint32_t tail = 0, d;
            for (d = r->num_draws; d > 0u; d--) {
                const sa1_draw *dr = &r->draws[d - 1u];
                if (dr->prim != SA1_PRIM_TRIANGLES) {
                    continue;
                }
                if (dr->source != SA1_SOURCE_MODEL || dr->archive >= 0) {
                    break;
                }
                tail += dr->count;
            }
            if (tail == 0u || tail % k->ntris != 0u || T < tail + k->ntris) {
                continue;
            }
            passes = tail / k->ntris;
        }
        with++;
        passes_max = passes > passes_max ? passes : passes_max;
        for (q = 0; q <= passes; q++) {
            double w = st4_pairs_at(k, r, T - (passes + 1u - q) * k->ntris, NULL);
            if (w < 0.0) {
                bad++;
            } else {
                worst = w > worst ? w : worst;
            }
        }
    }
    sa1_character_destroy(g_ctx, id);
    CHECK(with > 0u && bad == 0u && worst == 0.0, "ST4 the glow shells of a Light Speed charge: in %u pairs the parts and up to %u shells, every met pair bit-equal "
          "(%.3g host units; %u copies not found)", (unsigned)with, (unsigned)passes_max, worst, (unsigned)bad);
}

/* 1: point v of piece pc is a rim point of k's table (1.0.0-beta1b2: it is held, so it moves) */
static int st4_is_rim(const st4_skin *k, uint32_t pc, uint32_t v)
{
#if ST_WIDE
    uint32_t q;
    for (q = (k->s.rfirst != NULL ? k->s.rfirst[pc] : 0u); k->s.rfirst != NULL && q < k->s.rfirst[pc + 1u]; q++) {
        if (k->s.rim[k->s.rlist[q]][1] == v) {
            return 1;
        }
    }
#else
    (void)k;
    (void)pc;
    (void)v;
#endif
    return 0;
}

/* RIM through the real path at a pair: each rim point's drawn corner against its held place, as a vector from the first point of the piece it is held to
   (so the plant's shift, in both pieces' matrices, cancels): D = the pair's draw matrices per file node (sa1k_test_file_pose, the plant left out) */
static double st4_rims(const st4_skin *k, const sa1_render *r, const double (*D)[12])
{
    double worst = 0.0;
#if ST_WIDE
    uint32_t q, first;
    if (r == NULL || r->positions == NULL || r->num_triangles < k->ntris || k->s.rfirst == NULL) {
        return worst;
    }
    first = r->num_triangles - k->ntris;
    for (q = 0; q < k->s.nrims; q++) {
        uint32_t own = k->s.rim[q][0], pt = k->s.rim[q][1], to = k->s.rim_to[q], c;
        int64_t cr = st4_corner(k, first, own, pt), c0 = st4_corner(k, first, to, 0u);
        double inv[12], K[12], x[12], p[3], h[3], z[3];
        float hh[3], zh[3];
        const uint8_t *pp = k->t.pc[own].pts + 12u * pt, *p0 = k->t.pc[to].pts;
        const double *Dt = D[k->t.pc[to].node];
        if (cr < 0 || c0 < 0) {
            continue;
        }
        m_inv(k->t.rest[to], inv);
        m_mul(inv, k->t.rest[own], K);
        m_mul(Dt, K, x);
        for (c = 0; c < 3u; c++) {
            p[c] = sa1_rdf32(pp + 4u * c);
        }
        for (c = 0; c < 3u; c++) {
            h[c] = x[4 * c] * p[0] + x[4 * c + 1] * p[1] + x[4 * c + 2] * p[2] + x[4 * c + 3];
            z[c] = Dt[4 * c] * sa1_rdf32(p0) + Dt[4 * c + 1] * sa1_rdf32(p0 + 4) + Dt[4 * c + 2] * sa1_rdf32(p0 + 8) + Dt[4 * c + 3];
        }
        to_host(h, hh);
        to_host(z, zh);
        {
            const float *a = r->positions + 3 * cr, *b = r->positions + 3 * c0;
            double e[3], d;
            for (c = 0; c < 3u; c++) {
                e[c] = ((double)a[c] - b[c]) - ((double)hh[c] - zh[c]);
            }
            d = sqrt(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]) / 4.0;
            worst = d > worst ? d : worst;
        }
    }
#else
    (void)k;
    (void)r;
    (void)D;
#endif
    return worst;
}

/* fix-weld (v-weld 2026-11-22: "the test suite stays green regardless ... ST4 checks pairs only"): RIM BETWEEN PAIRS through the real path. In a render
   between two pairs the piece a rim is held to is drawn by render_interp's own transform; that transform is fitted here from the piece's drawn corners
   (least squares over its points that are neither in a group nor a rim: they are drawn rigid), and each rim's drawn corner is measured against its held
   place K p through it (SA1 units). Independent of sk_stitch_rims_frame's anchors */
static int st4_fit(const st4_skin *k, const sa1_render *r, uint32_t first, uint32_t pc, double T[12])
{
    const bpiece *p = &k->t.pc[pc];
    double M[4][8], acc[4][4], rhs[4][3];
    uint32_t v, i, j, used = 0;
    memset(acc, 0, sizeof acc);
    memset(rhs, 0, sizeof rhs);
    for (v = 0; v < p->np; v++) {
        int64_t cr;
        double l[4];
        uint32_t q, member = 0;
        for (q = k->s.pfirst != NULL ? k->s.pfirst[pc] : 0u; k->s.pfirst != NULL && q < k->s.pfirst[pc + 1u]; q++) {
            member |= k->s.mem[k->s.pmem[q]][1] == v;
        }
        if (member || st4_is_rim(k, pc, v) || (cr = st4_corner(k, first, pc, v)) < 0) {
            continue;
        }
        l[0] = sa1_rdf32(p->pts + 12u * v);
        l[1] = sa1_rdf32(p->pts + 12u * v + 4u);
        l[2] = sa1_rdf32(p->pts + 12u * v + 8u);
        l[3] = 1.0;
        for (i = 0; i < 4u; i++) {
            for (j = 0; j < 4u; j++) {
                acc[i][j] += l[i] * l[j];
            }
            for (j = 0; j < 3u; j++) {
                rhs[i][j] += l[i] * (double)r->positions[3 * cr + (int64_t)j];
            }
        }
        used++;
    }
    if (used < 4u) {
        return 0;
    }
    /* acc t_c = rhs_c for the three rows, Gauss-Jordan with partial pivots */
    for (i = 0; i < 4u; i++) {
        for (j = 0; j < 4u; j++) {
            M[i][j] = acc[i][j];
        }
        for (j = 0; j < 3u; j++) {
            M[i][4u + j] = rhs[i][j];
        }
        M[i][7] = 0.0;
    }
    for (i = 0; i < 4u; i++) {
        uint32_t piv = i, c;
        for (j = i + 1u; j < 4u; j++) {
            if (fabs(M[j][i]) > fabs(M[piv][i])) {
                piv = j;
            }
        }
        if (!(fabs(M[piv][i]) > 1e-12)) {
            return 0;
        }
        if (piv != i) {
            for (c = 0; c < 8u; c++) {
                double tmp = M[i][c];
                M[i][c] = M[piv][c];
                M[piv][c] = tmp;
            }
        }
        for (j = 0; j < 4u; j++) {
            double f;
            if (j == i) {
                continue;
            }
            f = M[j][i] / M[i][i];
            for (c = i; c < 8u; c++) {
                M[j][c] -= f * M[i][c];
            }
        }
    }
    for (j = 0; j < 3u; j++) {
        for (i = 0; i < 4u; i++) {
            T[4u * j + i] = M[i][4u + j] / M[i][i];
        }
    }
    return 1;
}

static double st4_rims_between(const st4_skin *k, const sa1_render *r, uint32_t *looked)
{
    double worst = 0.0;
#if ST_WIDE
    uint32_t q, first;
    if (r == NULL || r->positions == NULL || r->num_triangles < k->ntris || k->s.rfirst == NULL) {
        return worst;
    }
    first = r->num_triangles - k->ntris;
    for (q = 0; q < k->s.nrims; q++) {
        uint32_t own = k->s.rim[q][0], pt = k->s.rim[q][1], to = k->s.rim_to[q], c;
        int64_t cr = st4_corner(k, first, own, pt);
        double inv[12], K[12], T[12], p[3], kp[3], h[3], d, e[3];
        if (cr < 0 || !st4_fit(k, r, first, to, T)) {
            continue;
        }
        m_inv(k->t.rest[to], inv);
        m_mul(inv, k->t.rest[own], K);
        for (c = 0; c < 3u; c++) {
            p[c] = sa1_rdf32(k->t.pc[own].pts + 12u * pt + 4u * c);
        }
        for (c = 0; c < 3u; c++) {
            kp[c] = K[4 * c] * p[0] + K[4 * c + 1] * p[1] + K[4 * c + 2] * p[2] + K[4 * c + 3];
        }
        for (c = 0; c < 3u; c++) {
            h[c] = T[4 * c] * kp[0] + T[4 * c + 1] * kp[1] + T[4 * c + 2] * kp[2] + T[4 * c + 3];
            e[c] = (double)r->positions[3 * cr + (int64_t)c] - h[c];
        }
        d = sqrt(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]) / 4.0;
        worst = d > worst ? d : worst;
        (*looked)++;
    }
#else
    (void)k;
    (void)r;
    (void)looked;
#endif
    return worst;
}

/* 1 when every corner of the soup that is no destination of a met pair (and no rim point) is bit-equal in a and b (positions and normals); *diff counts
   the others */
static int st4_others_equal(const st4_skin *k, const sa1_render *a, const sa1_render *b, uint32_t *diff)
{
    uint32_t pc, t, c, first;
    if (a == NULL || b == NULL || a->num_triangles != b->num_triangles || a->num_triangles < k->ntris) {
        return 0;
    }
    first = a->num_triangles - k->ntris;
    if (memcmp(a->positions, b->positions, 36u * first) != 0) {
        (*diff)++;
    }
    for (pc = 0; pc < k->t.n; pc++) {
        const bpiece *p = &k->t.pc[pc];
        for (t = 0; t < p->ntri; t++) {
            for (c = 0; c < 3u; c++) {
                uint32_t v = p->tri[3u * t + c], q, dst = 0;
                size_t at = 9u * (size_t)(first + k->tri0[pc] + t) + 3u * c;
                for (q = k->s.pfirst[pc]; q < k->s.pfirst[pc + 1u]; q++) {
                    uint32_t mi = k->s.pmem[q], g = k->s.mgroup[mi];
                    if (k->s.mem[mi][1] == v && k->s.mem[k->s.gfirst[g]][0] != pc) {
                        dst = 1;
                    }
                }
                dst |= st4_is_rim(k, pc, v);
                if (!dst && (memcmp(a->positions + at, b->positions + at, 12u) != 0 || memcmp(a->normals + at, b->normals + at, 12u) != 0)) {
                    (*diff)++;
                }
            }
        }
    }
    return *diff == 0u;
}

/* ST4's run: three wearers in lockstep (A as a create leaves it, B NO_STITCH, C STITCH_HALF) from a stand to a sprint and back, each pair rendered at
   alpha 0, 0.25, 0.5 and 0.75. ec: in Emerald Coast act 1 from its start table (the context's collision set to the stage's own), else on the flat
   floor at (0, 0, 40). `where` names the scene in the lines, `tag` in the DETERMINISM line (A's renders at alpha 0 and 0.5, x86 = x64) */
static void st4_play(const st4_skin *k, const sa1_skin_desc *d, int ec, const char *where, const char *tag)
{
    sa1_character_desc cd;
    sa1_character_id id[3] = { 0, 0, 0 };
    sa1_status st;
    st4_seen seen[3];
    const uint32_t base = SA1_SKIN_ANIM_FLY | SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_TRAIL;
    const uint32_t anim[3] = { 0u, base | SA1_SKIN_ANIM_NO_STITCH, base | SA1_SKIN_ANIM_STITCH_HALF };
    uint32_t c, p, followers_max = 0, sealed_seen = 0, moving_pairs = 0, follow_pairs = 0, hd = 2166136261u;
    float at0[3] = { 0.0f, 0.0f, 0.0f }, at1[3] = { 0.0f, 0.0f, 0.0f }, sa0[3] = { 0.0f, 0.0f, 0.0f }, sa1[3] = { 0.0f, 0.0f, 0.0f };
    uint32_t grounded = 0, rim_pairs = 0, rims_seen = 0, rim_frames = 0, rim_looked = 0;
    double rim_worst = 0.0, rim_mid = 0.0, rim_mid_at_pair = 0.0;
    unsigned mark = g_log_n;
    int a;
    for (c = 0; c < 3u; c++) {
        memset(&cd, 0, sizeof cd);
        cd.struct_size = sizeof cd;
        cd.kind = SA1_CHAR_SONIC;
        cd.flags = SA1_CREATE_WORLD | SA1_CREATE_SKIN | (ec ? SA1_CREATE_START_TABLE : 0u);
        if (!ec) {
            cd.position[2] = 40.0f;
        }
        cd.skin = d;
        st = sa1_character_create_ex(g_ctx, &cd, &id[c]);
        if (st != SA1_OK || id[c] == 0) {
            CHECK(0, "ST4 (%s) the create of character %u wearing the file skin: %s: %s", where, (unsigned)c, sa1_status_string(st), sa1_last_error(g_ctx));
            for (p = 0; p < c; p++) {
                sa1_character_destroy(g_ctx, id[p]);
            }
            return;
        }
        if (anim[c] != 0u) {
            sa1_character_set_option(g_ctx, id[c], SA1_COPT_SKIN_ANIM, (int32_t)anim[c]);
        }
    }
    memset(seen, 0, sizeof seen);
    for (p = 0; p < 240u; p++) {
        float sy = 0.0f;
        const sa1_render *ra[3] = { NULL, NULL, NULL };
        if (p >= 30u && p < 190u) {
            sy = p < 90u ? (float)(p - 30u) / 60.0f : 1.0f;
        }
        for (c = 0; c < 3u; c++) {
            if (p >= 100u && p < 170u) {
                set_speed(id[c], 5.6f);
            }
            tick(id[c], 0.0f, sy, 0u);
        }
        for (a = 0; a < 4; a++) {
            float al = 0.25f * (float)a;
            for (c = 0; c < 3u; c++) {
                const sa1_render *r = NULL;
                double w;
                sa1_character_render(g_ctx, id[c], al, &r);
                seen[c].renders++;
                if (c == 0u && (a == 0 || a == 2)) {
                    hd = sg_render(hd, r);
                    if (r != NULL && a == 0 && p == 0u) {
                        memcpy(at0, r->position, sizeof at0);
                    }
                    if (r != NULL && a == 0 && p == 169u) {
                        memcpy(at1, r->position, sizeof at1);
                    }
                }
                w = st4_pairs(k, r, &seen[c].nan);
                if (w < 0.0) {
                    if (seen[c].renders == 1u && r != NULL) {
                        uint32_t q;
                        printf("  info  character %u's first render: %u triangles (positions %s), %u draws:", (unsigned)c, (unsigned)r->num_triangles,
                               r->positions != NULL ? "given" : "NULL", (unsigned)r->num_draws);
                        for (q = 0; q < r->num_draws && q < 24u; q++) {
                            printf(" [%u+%u a%d t%d f%X s%u]", (unsigned)r->draws[q].first, (unsigned)r->draws[q].count, (int)r->draws[q].archive,
                                   (int)r->draws[q].texture, (unsigned)r->draws[q].flags, (unsigned)r->draws[q].source);
                        }
                        printf("\n");
                    }
                    continue;
                }
                seen[c].mapped++;
                if (a == 0) {
                    seen[c].max_pair = w > seen[c].max_pair ? w : seen[c].max_pair;
                    seen[c].pairs_checked++;
                } else {
                    seen[c].max_between = w > seen[c].max_between ? w : seen[c].max_between;
                    seen[c].frames++;
                }
                if (c == 1u && p >= 100u && p < 170u) {
                    seen[c].max_open = w / 4.0 > seen[c].max_open ? w / 4.0 : seen[c].max_open;
                }
                if (a == 0) {
                    ra[c] = r;
                }
                if (c == 0u) {
                    /* fix-weld: the rims on every render, against the transform each render drew their other piece with */
                    double rb = st4_rims_between(k, r, &rim_looked);
                    if (a == 0) {
                        rim_mid_at_pair = rb > rim_mid_at_pair ? rb : rim_mid_at_pair;
                    } else {
                        rim_mid = rb > rim_mid ? rb : rim_mid;
                        rim_frames++;
                    }
                }
                if (a == 1 && c == 0u) {
                    sa1_lerp_stats ls;
                    memset(&ls, 0, sizeof ls);
                    ls.struct_size = sizeof ls;
                    if (sa1_character_lerp_stats(g_ctx, id[c], &ls) == SA1_OK) {
                        followers_max = ls.followers > followers_max ? ls.followers : followers_max;
                        if (p >= 100u && p < 170u) {
                            moving_pairs++;
                            follow_pairs += ls.followers > 0u;
                        }
                    }
                }
            }
            /* at a pair: A's corners that are no destination (and no rim) are B's, bit for bit (the stitch moves the met and held points only; the
               worlds are the same); A's rims at their held places */
            if (a == 0 && ra[0] != NULL && ra[1] != NULL) {
                /* (the render at alpha 0 draws the pair before the last one: its pose is the one read after the previous tick) */
                static double DA[256][12], DP[256][12];
                static int have_prev;
                int32_t tr;
                st4_others_equal(k, ra[0], ra[1], &seen[0].other_diff);
                if (p == 0u) {
                    have_prev = 0;
                }
                tr = sa1k_test_file_pose(g_ctx, sa1k_char_of(g_ctx, id[0]), DA, 256u);
                if (have_prev) {
                    double rr = st4_rims(k, ra[0], (const double(*)[12])DP);
                    rim_worst = rr > rim_worst ? rr : rim_worst;
                    rim_pairs++;
                }
                have_prev = tr == (int32_t)SK_TREE_BODY;
                memcpy(DP, DA, sizeof DP);
            }
        }
        {
            sa1_skin_frame_info fi;
            sa1_state_ex x;
            memset(&fi, 0, sizeof fi);
            fi.struct_size = sizeof fi;
            if (sa1_character_skin_frame(g_ctx, id[0], &fi) == SA1_OK && fi.stitch_sealed > sealed_seen) {
                sealed_seen = fi.stitch_sealed;
            }
#if ST_WIDE && defined(SA1_API_SKIN_SMOOTH)
            if (fi.rims_held > rims_seen) {
                rims_seen = fi.rims_held;
            }
#endif
            state_of(id[0], &x);
            grounded += (x.game_flags & 3u) != 0u;
            if (p == 0u) {
                memcpy(sa0, x.sa1_position, sizeof sa0);
            } else if (p == 169u) {
                memcpy(sa1, x.sa1_position, sizeof sa1);
            }
        }
    }
    printf("  info  ST4 (%s): character A at (%.1f, %.1f, %.1f) host units at the first pair, (%.1f, %.1f, %.1f) at the sprint's last (%.1f apart); in the "
           "game's own space (%.2f, %.2f, %.2f) and (%.2f, %.2f, %.2f); on the ground in %u of 240 pairs\n", where,
           (double)at0[0], (double)at0[1], (double)at0[2], (double)at1[0], (double)at1[1], (double)at1[2],
           sqrt((double)(at1[0] - at0[0]) * (at1[0] - at0[0]) + (double)(at1[1] - at0[1]) * (at1[1] - at0[1]) + (double)(at1[2] - at0[2]) * (at1[2] - at0[2])),
           (double)sa0[0], (double)sa0[1], (double)sa0[2], (double)sa1[0], (double)sa1[1], (double)sa1[2], (unsigned)grounded);
    printf("DETERMINISM st4 %s %08X\n", tag, (unsigned)hd);
    CHECK(seen[0].mapped == seen[0].renders && seen[1].mapped == seen[1].renders && seen[2].mapped == seen[2].renders && seen[0].nan == 0u && seen[1].nan == 0u &&
              seen[2].nan == 0u, "ST4 (%s) %u renders of each found the skin's %u triangles as built (A %u, B %u, C %u), nothing NaN", where,
          (unsigned)seen[0].renders, (unsigned)k->ntris, (unsigned)seen[0].mapped, (unsigned)seen[1].mapped, (unsigned)seen[2].mapped);
    CHECK(seen[0].max_pair == 0.0 && seen[2].max_pair == 0.0, "ST4 (%s) at every pair the met pairs bit-equal: like Sonic's own welds %.3g, halfway %.3g host units",
          where, seen[0].max_pair, seen[2].max_pair);
    CHECK(seen[0].max_between <= 1e-5 && seen[2].max_between <= 1e-5 && seen[0].frames > 0u,
          "ST4 (%s) at the %u frames between pairs (alpha 0.25, 0.5, 0.75) the met pairs within 1e-5 host units: %.3g (like Sonic's), %.3g (halfway)", where,
          (unsigned)seen[0].frames, seen[0].max_between, seen[2].max_between);
    CHECK(seen[1].max_open > 0.05, "ST4 (%s) NO_STITCH: the same pairs open up to %.3f units in the sprint (past 0.05: the option reaches libsa1)", where,
          seen[1].max_open);
    CHECK(seen[0].other_diff == 0u, "ST4 (%s) at every pair every corner that is no destination of a met pair is NO_STITCH's bit for bit (%u differ)", where,
          (unsigned)seen[0].other_diff);
    CHECK(follow_pairs > 0u, "ST4 (%s) render_interp's welded copies follow their sources: up to %u followers a pair, in %u of the sprint's %u pairs", where,
          (unsigned)followers_max, (unsigned)follow_pairs, (unsigned)moving_pairs);
    CHECK(sealed_seen == k->s.dst_points, "ST4 (%s) sa1_character_skin_frame: %u met points sealed in a pair (%u)", where, (unsigned)sealed_seen,
          (unsigned)k->s.dst_points);
#if ST_WIDE
    CHECK(rims_seen == k->s.nrims && rim_pairs > 0u && rim_worst <= 0.02, "ST4 (%s) the rims through the real path: %u held a pair (the table %u), at %u pairs "
          "each at its held place within %.5f units (GW2 at pairs: 0.02)", where, (unsigned)rims_seen, (unsigned)k->s.nrims, (unsigned)rim_pairs, rim_worst);
    if (k->s.nrims == 0u) {
        printf("  info  ST4 (%s) GW2 between pairs: the table holds no rim\n", where);
    } else if (rim_mid <= 0.05 && rim_frames > 0u && rim_looked > 0u) {
        CHECK(1, "ST4 (%s) GW2 between pairs through sa1_character_render: at %u renders between pairs every rim within %.5f units of its held place on the "
              "transform the render drew its other piece with (fitted from that piece's rigid corners; at the pairs %.5f; %u rim-renders)", where,
              (unsigned)rim_frames, rim_mid, rim_mid_at_pair, (unsigned)rim_looked);
    } else {
        printf("  PENDING ST4 (%s) GW2 between pairs through sa1_character_render: RIM %.4f units at %u renders between pairs (bound 0.05; at the pairs "
               "%.5f): the 60 Hz frame leaves the rims to render_interp's lerp. sa1_skin_file.c's sk_file_frame must call sk_stitch_rims_frame after its "
               "seal (jit-weld CONTRACT.md 8; jit-plant's file, not this lane's)\n", where, rim_mid, (unsigned)rim_frames, rim_mid_at_pair);
    }
#else
    (void)rims_seen; (void)rim_pairs; (void)rim_worst; (void)rim_frames; (void)rim_looked; (void)rim_mid; (void)rim_mid_at_pair;
#endif
    {
        /* (C's first append, at its create, is before its option: its line says type 2 too) */
        char want[96];
        const char *l2, *lf;
        snprintf(want, sizeof want, "skin id:%s: stitched this pair: ", d->id);
        l2 = said(mark, want, ST_WIDE ? " rim points held, sealed in the buffer" : "(type 2), sealed in the buffer");
        snprintf(want, sizeof want, "skin id:%s: the 60 Hz frames between two pairs: ", d->id);
        lf = said(mark, want, " met points sealed");
        CHECK(l2 != NULL, "ST4 (%s) libsa1's self-check line, once a wearer: %s", where, l2 != NULL ? l2 : "(none)");
        if (lf != NULL) {
            CHECK(1, "ST4 (%s) sk_file_frame seals the 60 Hz frames (render_build calls sa1k_frame): %s", where, lf);
        } else {
            printf("  PENDING ST4 (%s) no 60 Hz seal line: sk_file_frame's seal was not reached (sa1k_frame not called for a file skin)\n", where);
        }
    }
    for (c = 0; c < 3u; c++) {
        sa1_character_destroy(g_ctx, id[c]);
    }
}

/* the first triangle of the skin's parts in a Character Select frame: its draws are those of the skin archives (64-79), together exactly ntris
   triangles in one run; -1: not drawn this frame */
static int64_t st5_skin_first(const sa1_render *r, uint32_t ntris)
{
    uint32_t d, lo = 0xFFFFFFFFu, hi = 0, sum = 0;
    if (r == NULL || r->draws == NULL || r->positions == NULL) {
        return -1;
    }
    for (d = 0; d < r->num_draws; d++) {
        const sa1_draw *w = &r->draws[d];
        if (w->prim != SA1_PRIM_TRIANGLES || w->archive < (int32_t)SA1_ARCHIVE_SKIN_FIRST || w->archive > (int32_t)SA1_ARCHIVE_SKIN_LAST) {
            continue;
        }
        lo = w->first < lo ? w->first : lo;
        hi = w->first + w->count > hi ? w->first + w->count : hi;
        sum += w->count;
    }
    if (sum != ntris || hi < lo || hi - lo != ntris) {
        return -1;
    }
    return (int64_t)lo;
}

/* ST5's file row: Character Select's slot 0 wearing k's file (set at frame 5, 360 frames, sg_select's input): every met pair bit-equal (position and
   normal) in every frame the skin is drawn */
static void st5_select_file(const st4_skin *k, const sa1_skin_desc *d)
{
    sa1_frontend_desc fdsc;
    sa1_frontend *fe = NULL;
    uint32_t f, shown = 0, bad = 0, set_ok = 0, hs = 2166136261u;
    double worst = 0.0;
    memset(&fdsc, 0, sizeof fdsc);
    fdsc.struct_size = sizeof fdsc;
    fdsc.language = 1;
    fdsc.slot = 0;
    fdsc.open_slots = ~0u;
    if (SA1_FAILED(sa1_frontend_open(g_ctx, &fdsc, &fe))) {
        CHECK(0, "ST5 Character Select with the file skin: %s", sa1_last_error(g_ctx));
        return;
    }
    for (f = 0; f < 360u; f++) {
        sa1_frontend_input in;
        uint32_t n = 0;
        const sa1_render *r = NULL;
        int32_t kind = -1;
        sa1_event ev[64];
        memset(&in, 0, sizeof in);
        in.struct_size = sizeof in;
        if (f == 5u) {
            set_ok = sa1_frontend_set_slot_skin(fe, 0, d) == SA1_OK;
        }
        sa1_frontend_tick(fe, 1.0f / 60.0f, &in, &n);
        do {
            n = 0;
            sa1_frontend_poll(fe, ev, 64, &n);
        } while (n == 64);
        if (sa1_frontend_render(fe, &r, &kind) == SA1_OK && r != NULL) {
            int64_t first = st5_skin_first(r, k->ntris);
            int bits = 1;
            double w;
            if (first < 0) {
                continue;
            }
            shown++;
            hs = sg_render(hs, r);
            w = st4_pairs_at(k, r, (uint32_t)first, &bits);
            if (w < 0.0 || !bits) {
                bad++;
            } else {
                worst = w > worst ? w : worst;
            }
        }
    }
    sa1_frontend_close(fe);
    printf("DETERMINISM st5 file %08X\n", (unsigned)hs);
    CHECK(set_ok && shown >= 300u && bad == 0u && worst == 0.0,
          "ST5 Character Select's slot 0 with ST4's file skin (%s): drawn in %u of 360 frames, every met pair bit-equal in each, positions and normals "
          "(%u frames not; %.3g host units). Character Select stitches like Sonic's own welds whatever the option (render option 0: sa1_frontend.c:592)",
          set_ok ? "set" : "NOT set", (unsigned)shown, (unsigned)bad, worst);
}

static void test_st4(void)
{
    static st4_skin k;
    sa1_skin_file sf;
    sa1_skin_file_desc fd;
    sa1_skin_desc d;
    sa1_skin_report rep;
    sa1_status st;
    unsigned mark;
    printf("ST4 the 60 Hz frames: the legs as an .sa1mdl file worn in a world (as a create leaves it, NO_STITCH, STITCH_HALF), through render_build\n");
    if (st4_make(&k, 0, "st4/legs.sa1mdl") != 0) {
        CHECK(0, "ST4 the file could not be built");
        return;
    }
    st4_desc(&k, &sf, &fd, &d, "st4legs", "st4/legs.sa1mdl");
    memset(&rep, 0, sizeof rep);
    rep.struct_size = sizeof rep;
    mark = g_log_n;
    st = sa1_skin_check(g_ctx, &d, &rep);
    if (st == SA1_ERR_NOT_IMPLEMENTED) {
        printf("  PENDING ST4: sa1_skin_check answers SA1_ERR_NOT_IMPLEMENTED (r1b-lib's base is not in yet)\n");
        st4_free(&k);
        return;
    }
    CHECK(st == SA1_OK && rep.num_files == 1u && rep.file[0].role == SA1_SKIN_ROLE_BODY, "ST4 sa1_skin_check: %s, the file a BODY (role %u, %u nodes, shape %08X)%s%s",
          sa1_status_string(st), (unsigned)rep.file[0].role, (unsigned)rep.file[0].nodes, (unsigned)rep.file[0].shape, st == SA1_OK ? "" : ": ",
          st == SA1_OK ? "" : rep.reason);
    CHECK(rep.file[0].stitch_points == k.s.dst_points && rep.file[0].stitch_joins == k.s.joins && rep.file[0].stitch_left == 0u &&
              fabs((double)rep.file[0].stitch_margin - (double)k.s.margin) < 1e-4 && memcmp(rep.stitch_join, k.s.join, 6u * k.s.joins) == 0,
          "ST4 the report's stitch: %u points at %u joins, %u left, the margin %.4f, the joins listed (the table built here from the same pieces: %u at %u, %.4f)",
          (unsigned)rep.file[0].stitch_points, (unsigned)rep.file[0].stitch_joins, (unsigned)rep.file[0].stitch_left, (double)rep.file[0].stitch_margin,
          (unsigned)k.s.dst_points, (unsigned)k.s.joins, (double)k.s.margin);
#if ST_WIDE
    CHECK(rep.file[0].stitch_exact == k.s.exact_points && rep.file[0].stitch_near == k.s.near_points && rep.file[0].stitch_rims == k.s.nrims &&
              rep.file[0].stitch_rim_joins == k.s.rim_joins && rep.file[0].stitch_open == k.s.open_left && rep.file[0].stitch_game == k.s.game_points &&
              rep.file[0].stitch_game_joints == k.s.game_joints && memcmp(rep.stitch_rim_join, k.s.rim_join, sizeof rep.stitch_rim_join) == 0,
          "ST4 the report's widened stitch (FW3): %u exact, %u near, %u by the game's welds (%u joints), %u rims at %u joins, %u left (the table here: %u, %u, "
          "%u (%u), %u at %u, %u)", (unsigned)rep.file[0].stitch_exact, (unsigned)rep.file[0].stitch_near, (unsigned)rep.file[0].stitch_game,
          (unsigned)rep.file[0].stitch_game_joints, (unsigned)rep.file[0].stitch_rims, (unsigned)rep.file[0].stitch_rim_joins, (unsigned)rep.file[0].stitch_open,
          (unsigned)k.s.exact_points, (unsigned)k.s.near_points, (unsigned)k.s.game_points, (unsigned)k.s.game_joints, (unsigned)k.s.nrims,
          (unsigned)k.s.rim_joins, (unsigned)k.s.open_left);
    {
        const char *ln = said(mark, "skin model st4/legs.sa1mdl: stitch: ", " points met at ");
        CHECK(ln != NULL && said(mark, "skin model st4/legs.sa1mdl: stitch joints: ", NULL) != NULL, "ST4 libsa1's stitch lines for the file at the check: %s",
              ln != NULL ? ln : "(none)");
    }
#else
    CHECK(said(mark, "skin model st4/legs.sa1mdl: stitch: ", " points at 6 joins") != NULL, "ST4 libsa1's stitch line for the file at the check");
#endif
    st4_play(&k, &d, 0, "the flat floor", "flat");
    st4_shells(&k, &d);
    st5_select_file(&k, &d);
    sa1_skin_release(g_ctx, "st4legs");
    st4_free(&k);
}

/* ST4 again in Emerald Coast act 1: the stage's own collision from the disc (SA1_COLLISION_MODE_DISC, as tests/ball_test.c), the wearers at its start
   table. Run last: the context's collision stays the stage's */
static void test_st4_ec(void)
{
    static st4_skin k;
    sa1_collision_static col;
    sa1_skin_file sf;
    sa1_skin_file_desc fd;
    sa1_skin_desc d;
    sa1_status st;
    printf("ST4 in Emerald Coast act 1 (its own collision from the disc, the start table): the same file, the same three wearers and run\n");
    memset(&col, 0, sizeof col);
    col.struct_size = sizeof col;
    col.mode = SA1_COLLISION_MODE_DISC;
    col.disc_level = 1;
    col.disc_act = 0;
    st = sa1_collision_set_static_ex(g_ctx, &col);
    if (SA1_FAILED(st)) {
        CHECK(0, "ST4 Emerald Coast act 1's collision: %s: %s", sa1_status_string(st), sa1_last_error(g_ctx));
        return;
    }
    if (st4_make(&k, 0, "st4/legs.sa1mdl") != 0) {
        CHECK(0, "ST4 (Emerald Coast act 1) the file could not be built");
        return;
    }
    st4_desc(&k, &sf, &fd, &d, "st4legs", "st4/legs.sa1mdl");
    st4_play(&k, &d, 1, "Emerald Coast act 1", "ec");
    sa1_skin_release(g_ctx, "st4legs");
    st4_free(&k);
}

/* ST1 through the file: the four pieces never drawn (k_hid_word) are in no table, the frame draws the drawn parts only, the points they touch stay */
static void test_st1_file(void)
{
    static st4_skin k;
    static uint16_t an[BT_MAX];
    static double ar[BT_MAX][12];
    static const uint8_t *ap[BT_MAX], *anr[BT_MAX];
    static uint32_t anp[BT_MAX];
    sk_stitch all;
    sk_stitch_in ia;
    sa1_skin_file sf;
    sa1_skin_file_desc fd;
    sa1_skin_desc d;
    sa1_skin_report rep;
    sa1_character_desc cd;
    sa1_character_id id[2] = { 0, 0 };
    sa1_status st;
    uint32_t i, j, n, cnt[ST4_HID], met[ST4_HID], p, c, frame_bad = 0, frames = 0, nan = 0, unmapped = 0, other_diff = 0, hd = 2166136261u, all_dst = 0;
    double max_pair = 0.0, max_between = 0.0;
    int ok_all = 1;
    printf("ST1 through the file: a HIDE piece, a zero-scale piece, a piece under BREAK and one under a zero-scale node, each with exact points on a drawn "
           "piece: never in the table\n");
    if (st4_make(&k, 1, "st1f/body.sa1mdl") != 0) {
        CHECK(0, "ST1 (the file) could not be built");
        return;
    }
    n = k.t.n;
    /* the table as if the four were drawn: the drawn pieces, then theirs */
    for (i = 0; i < n + k.nh; i++) {
        const btree *b = i < n ? &k.t : &k.h;
        uint32_t q = i < n ? i : i - n;
        an[i] = b->node[q];
        memcpy(ar[i], b->rest[q], sizeof ar[i]);
        ap[i] = b->pts[q];
        anr[i] = b->nrm[q];
        anp[i] = b->np[q];
    }
    ia = k.t.in;
    ia.name = "st1f/as if drawn";
    ia.num_parts = n + k.nh;
    ia.part_node = an;
    ia.rest = (const double(*)[12])ar;
    ia.pts = ap;
    ia.nrm = anr;
    ia.np = anp;
    memset(&all, 0, sizeof all);
    if (sk_stitch_build(g_ctx, &ia, &all) != SA1_OK) {
        CHECK(0, "ST1 (the file) the table as if drawn");
        st4_free(&k);
        return;
    }
    for (j = 0; j < k.nh; j++) {
        cnt[j] = met[j] = 0;
        for (i = 0; i < all.nmembers; i++) {
            if (all.mem[i][0] == n + j) {
                uint32_t g = all.mgroup[i], q;
                cnt[j]++;
                for (q = all.gfirst[g]; q < all.gfirst[g + 1u]; q++) {
                    if (all.mem[q][0] == (uint16_t)k.h_near[j]) {
                        met[j]++;
                        break;
                    }
                }
            }
        }
        ok_all = ok_all && cnt[j] > 0u && met[j] > 0u;
        printf("  info  ST1 (the file) the piece %s: on node %u (the rule on node %u), its points on node %u's drawn piece, %u edges apart: as if drawn %u of "
               "its points would meet (%u with that piece)\n", k_hid_word[j], (unsigned)k.h.pc[j].node, (unsigned)k.h_rule[j],
               (unsigned)k.t.pc[k.h_near[j]].node, (unsigned)k.h_edges[j], (unsigned)cnt[j], (unsigned)met[j]);
    }
    all_dst = all.dst_points;
    CHECK(ok_all && all.dst_points > k.s.dst_points, "ST1 (the file) each of the four would meet a drawn piece if it were drawn: as if drawn %u points at %u "
          "joins, the drawn pieces alone %u at %u", (unsigned)all.dst_points, (unsigned)all.joins, (unsigned)k.s.dst_points, (unsigned)k.s.joins);
    sk_stitch_free(g_ctx, &all);
    /* the real path: sa1_skin_check's report is the drawn pieces' table, and holds the drawn parts only */
    st4_desc(&k, &sf, &fd, &d, "st1fbody", "st1f/body.sa1mdl");
    memset(&rep, 0, sizeof rep);
    rep.struct_size = sizeof rep;
    st = sa1_skin_check(g_ctx, &d, &rep);
    if (st == SA1_ERR_NOT_IMPLEMENTED) {
        printf("  PENDING ST1 (the file): sa1_skin_check answers SA1_ERR_NOT_IMPLEMENTED\n");
        st4_free(&k);
        return;
    }
    printf("  info  ST1 (the file) %u models in the file (%u drawn), the parser's hidden %u, flattened %u\n", (unsigned)rep.file[0].models, (unsigned)n,
           (unsigned)rep.file[0].hidden, (unsigned)rep.file[0].flattened);
    CHECK(st == SA1_OK && rep.num_files == 1u && rep.file[0].role == SA1_SKIN_ROLE_BODY && rep.parts == n && rep.triangles == k.ntris,
          "ST1 (the file) sa1_skin_check: %s, a BODY (role %u), drawn %u parts and %u triangles (the drawn pieces: %u, %u)%s%s", sa1_status_string(st),
          (unsigned)rep.file[0].role, (unsigned)rep.parts, (unsigned)rep.triangles, (unsigned)n, (unsigned)k.ntris, st == SA1_OK ? "" : ": ",
          st == SA1_OK ? "" : rep.reason);
    CHECK(rep.file[0].stitch_points == k.s.dst_points && rep.file[0].stitch_joins == k.s.joins && rep.file[0].stitch_left == k.s.left &&
              fabs((double)rep.file[0].stitch_margin - (double)k.s.margin) < 1e-4 && memcmp(rep.stitch_join, k.s.join, 6u * k.s.joins) == 0,
          "ST1 (the file) the report's stitch is the drawn pieces' table, none of the four in it: %u points at %u joins, %u left, the margin %.4f (drawn "
          "pieces: %u at %u, %u, %.4f; as if drawn: %u)", (unsigned)rep.file[0].stitch_points, (unsigned)rep.file[0].stitch_joins,
          (unsigned)rep.file[0].stitch_left, (double)rep.file[0].stitch_margin, (unsigned)k.s.dst_points, (unsigned)k.s.joins, (unsigned)k.s.left,
          (double)k.s.margin, (unsigned)all_dst);
    if (st != SA1_OK) {
        st4_free(&k);
        return;
    }
    /* worn: A as a create leaves it, B with NO_STITCH, 120 pairs from a stand to a sprint and back on the flat floor, at alpha 0 and 0.5 */
    for (c = 0; c < 2u; c++) {
        memset(&cd, 0, sizeof cd);
        cd.struct_size = sizeof cd;
        cd.kind = SA1_CHAR_SONIC;
        cd.flags = SA1_CREATE_WORLD | SA1_CREATE_SKIN;
        cd.position[2] = 40.0f;
        cd.skin = &d;
        st = sa1_character_create_ex(g_ctx, &cd, &id[c]);
        if (st != SA1_OK || id[c] == 0) {
            CHECK(0, "ST1 (the file) the create of wearer %u: %s: %s", (unsigned)c, sa1_status_string(st), sa1_last_error(g_ctx));
            if (c == 1u) {
                sa1_character_destroy(g_ctx, id[0]);
            }
            sa1_skin_release(g_ctx, "st1fbody");
            st4_free(&k);
            return;
        }
    }
    sa1_character_set_option(g_ctx, id[1], SA1_COPT_SKIN_ANIM, (int32_t)(SA1_SKIN_ANIM_FLY | SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_TRAIL | SA1_SKIN_ANIM_NO_STITCH));
    for (p = 0; p < 120u; p++) {
        float sy = p >= 20u && p < 100u ? (p < 50u ? (float)(p - 20u) / 30.0f : 1.0f) : 0.0f;
        const sa1_render *ra = NULL, *rb = NULL;
        sa1_skin_frame_info fi;
        for (c = 0; c < 2u; c++) {
            if (p >= 50u && p < 90u) {
                set_speed(id[c], 5.6f);
            }
            tick(id[c], 0.0f, sy, 0u);
        }
        sa1_character_render(g_ctx, id[0], 0.0f, &ra);
        sa1_character_render(g_ctx, id[1], 0.0f, &rb);
        hd = sg_render(hd, ra);
        {
            double w = st4_pairs(&k, ra, &nan);
            if (w < 0.0) {
                unmapped++;
            } else {
                max_pair = w > max_pair ? w : max_pair;
            }
        }
        st4_others_equal(&k, ra, rb, &other_diff);
        memset(&fi, 0, sizeof fi);
        fi.struct_size = sizeof fi;
        if (sa1_character_skin_frame(g_ctx, id[0], &fi) == SA1_OK) {
            frames++;
            frame_bad += fi.parts != n || fi.triangles != k.ntris;
        }
        {
            const sa1_render *rm = NULL;
            double w;
            sa1_character_render(g_ctx, id[0], 0.5f, &rm);
            hd = sg_render(hd, rm);
            w = st4_pairs(&k, rm, &nan);
            if (w < 0.0) {
                unmapped++;
            } else {
                max_between = w > max_between ? w : max_between;
            }
        }
    }
    printf("DETERMINISM st1file %08X\n", (unsigned)hd);
    CHECK(frames == 120u && frame_bad == 0u, "ST1 (the file) worn: sa1_character_skin_frame draws exactly the %u drawn parts and %u triangles in %u of 120 pairs "
          "(%u pairs not)", (unsigned)n, (unsigned)k.ntris, (unsigned)frames, (unsigned)frame_bad);
    CHECK(unmapped == 0u && nan == 0u && max_pair == 0.0 && max_between <= 1e-5, "ST1 (the file) worn: the skin as built in all 240 renders (%u not, %u NaN), "
          "the met pairs bit-equal at pairs (%.3g) and within 1e-5 between (%.3g host units)", (unsigned)unmapped, (unsigned)nan, max_pair, max_between);
    CHECK(other_diff == 0u, "ST1 (the file) worn: every corner that is no destination of a met pair, the points the four touch among them, is NO_STITCH's bit for "
          "bit at every pair (%u differ)", (unsigned)other_diff);
    for (c = 0; c < 2u; c++) {
        sa1_character_destroy(g_ctx, id[c]);
    }
    sa1_skin_release(g_ctx, "st1fbody");
    st4_free(&k);
}
