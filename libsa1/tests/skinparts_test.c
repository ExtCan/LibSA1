/*
 * skinparts_test.c - the upgrade pieces, the aura file and the quills on a skin from files (1.0.0-beta2's beta 1c part, lane b2-1c-parts; src/sa1_skin_parts.h,
 * sadc build/research/plan100b2/1c/section.md 7 SF14-SF16, docs/research/gsa1_100_skins.md 3.15).
 * No mod's file: every model a test wears is built here (tests/mdlfile_build.c) from Sonic's own Dreamcast models read out of a world's memory at run time (the
 * disc the test is handed) and from numbers, in memory only, never written. The game's own draws and output are the reference.
 *
 *   py -3.12 tests/build_skinparts.py --run --gdi GDI [--target x86_64-windows]
 *
 * PART A (the load and the game's own output, on any tree): U1 the code map against Sonic's loaded body (the three swaps, their indices, the fit of "Sonic as a
 * file", the report's numbers); U2 a body with node 52 moved 30 %; U3 a meshed HIDE box at node 28 (its own ring piece); U4 R-U2's choice over every word, UPG
 * field and piece; U5 the quills' load check (Sonic's head, a head with 10 % behind the line); SF16a the three passes transcribed against the world's own head
 * copy D_8C1C5F14[0] (in memory after each pair, and as drawn: the capture's snapshot), 600 pairs with jumps and speed; U6 the aura passes' E_p from the
 * capture's records of a charged Light Speed Dash (1.05^p).
 * PART B (a file skin worn, sa1_skin_file.c's hooks table pointing at these hooks: b2-1c-lib's base): SF14 the upgrades (none, partial with the HIDE box,
 * full: the world's worn models within 1e-4 of the world's own draw of them, node 52 moved 30 %, option 5 flipped pair by pair, the UPG field 1 and 2);
 * SF15 the aura file in the three passes (each 1.05^p of pass 0, its noted state; AURA_SHELLS: the shells as with no aura file); SF16b the quills on the
 * worn skin (the copy equal to the world's drawn copy, none without the bit, a head built otherwise still, no world byte changed by the bit).
 */
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libsa1.h"
#include "sa1_internal.h"
#include "sa1_api_world.h"
#include "sa1_capture.h"
#include "sa1_world.h"
#include "sa1_skin.h"
#include "sa1_skin_file.h"
#include "sa1_skin_parts.h"

#include "mdlfile_build.c"

static sa1_context *g_ctx;
static int g_fail, g_ok;
static uint32_t g_hash = 2166136261u;
static int g_part_b = 1;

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

static const char *g_log_want;
static int g_log_hits;
static void log_cb(void *user, int32_t level, const char *msg)
{
    (void)user;
    if (g_log_want != NULL && strstr(msg, g_log_want) != NULL) {
        g_log_hits++;
    }
    if (level >= SA1_LOG_WARN || (level == SA1_LOG_INFO && (strstr(msg, "upgrades:") != NULL || strstr(msg, "quills:") != NULL ||
                                                              strstr(msg, "Light Speed glow") != NULL) && getenv("SKINPARTS_QUIET") == NULL)) {
        printf("    [libsa1] %s\n", msg);
    }
}

static void hmix(const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    size_t i;
    for (i = 0; i < n; i++) {
        g_hash = (g_hash ^ b[i]) * 16777619u;
    }
}

/* ---- the scene and the character (tests/skinfile_test.c's) ------------------------------------------------------------------------------------- */
static void add_tri(sa1_collision_tri **t, uint32_t *n, uint32_t *cap, const float a[3], const float c[3], const float d[3])
{
    if (*n == *cap) {
        *cap = *cap ? *cap * 2u : 1024u;
        *t = (sa1_collision_tri *)realloc(*t, *cap * sizeof **t);
    }
    memset(&(*t)[*n], 0, sizeof **t);
    memcpy((*t)[*n].v[0], a, 12);
    memcpy((*t)[*n].v[1], c, 12);
    memcpy((*t)[*n].v[2], d, 12);
    (*n)++;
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

static sa1_status create(const sa1_skin_desc *skin, sa1_character_id *id)
{
    sa1_character_desc d;
    memset(&d, 0, sizeof d);
    d.struct_size = sizeof d;
    d.kind = SA1_CHAR_SONIC;
    d.flags = SA1_CREATE_WORLD | (skin != NULL ? SA1_CREATE_SKIN : 0u);
    d.position[2] = 40.0f;
    d.skin = skin;
    *id = 0;
    return sa1_character_create_ex(g_ctx, &d, id);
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

/* the Crystal Ring's and the Light Speed Shoes' event flags (0x8D, 0x8E): the upgrades the character holds */
static void flags_on(sa1_character_id id)
{
    static const uint32_t fl[2] = { 0x8Du, 0x8Eu };
    struct sa1g_world *w = sa1_character_world(g_ctx, id);
    int k;
    for (k = 0; k < 2; k++) {
        uint32_t a = 0x8C799920u + fl[k], word = a & ~3u, v = 0, sh = 8u * (a & 3u);
        sa1g_world_rd32(w, word, &v);
        v = (v & ~(0xFFu << sh)) | (1u << sh);
        sa1g_world_wr32(w, word, v);
    }
}

static void speed_of(sa1_character_id id, float v)
{
    struct sa1g_world *w = sa1_character_world(g_ctx, id);
    uint32_t p = 0, u;
    sa1g_world_rd32(w, 0x8C78C668u, &p);
    if (p == 0u || ((p >> 24) & 31u) != SA1G_SEG_ARENA) {
        return;
    }
    memcpy(&u, &v, 4);
    sa1g_world_wr32(w, p + 0x38u, u);
}

/* the run: stand, a spin dash held (the Light Speed charge with the shoes), a run up to a sprint, jumps; 600 pairs */
static uint32_t script(int p, float *sx, float *sy, sa1_character_id id)
{
    uint32_t b = 0u;
    *sx = 0.0f;
    *sy = 0.0f;
    if (p >= 30 && p < 110) {
        b |= SA1_BUTTON_ACTION;
    }
    if (p >= 150 && p < 420) {
        *sy = p < 270 ? (float)(p - 150) / 120.0f : 1.0f;
        *sx = 0.35f * (float)sin(0.05 * (double)p);
    }
    if (p >= 300 && p < 360) {
        speed_of(id, 5.6f);
    }
    if ((p >= 430 && p < 438) || (p >= 480 && p < 488) || (p >= 520 && p < 530)) {
        b |= SA1_BUTTON_JUMP;
    }
    if (p >= 540 && p < 600) {
        *sy = 0.6f;
    }
    if (p >= 560 && p < 566) {
        b |= SA1_BUTTON_JUMP;
    }
    return b;
}

/* ---- Sonic's own models, read out of a world's memory, rebuilt as .sa1mdl files (in memory only; tests/skinfile_test.c's builder) --------------------- */
typedef struct gw {
    struct sa1g_world *w;
} gw;

static uint32_t gw32(const gw *g, uint32_t a)
{
    uint32_t v = 0;
    sa1g_world_rd32(g->w, a & ~3u, &v);
    if (a & 3u) {
        uint32_t v2 = 0, sh = 8u * (a & 3u);
        sa1g_world_rd32(g->w, (a & ~3u) + 4u, &v2);
        v = (v >> sh) | (v2 << (32u - sh));
    }
    return v;
}

static uint16_t gw16(const gw *g, uint32_t a)
{
    return (uint16_t)(gw32(g, a) & 0xFFFFu);
}

static float gwf(const gw *g, uint32_t a)
{
    uint32_t u = gw32(g, a);
    float f;
    memcpy(&f, &u, 4);
    return f;
}

typedef struct gm {
    mb_figure fig;
    mb_node nodes[256];
    mb_model models[256];
    uint32_t maddr[256];
    void *allocs[8192];
    uint32_t na;
    mb_label labels[4];
} gm;

static void *gm_alloc(gm *m, size_t n)
{
    void *p = calloc(1, n ? n : 1);
    if (m->na < 8192u) {
        m->allocs[m->na++] = p;
    }
    return p;
}

static void gm_free(gm *m)
{
    uint32_t i;
    for (i = 0; i < m->na; i++) {
        free(m->allocs[i]);
    }
    m->na = 0;
}

static int32_t gm_model(gm *m, const gw *g, uint32_t addr)
{
    uint32_t i, np, nms, nmat, pts, nrm, msa, mta, k;
    mb_model *md;
    mb_meshset *ms;
    mb_material *mt;
    for (i = 0; i < m->fig.num_models; i++) {
        if (m->maddr[i] == addr) {
            return (int32_t)i;
        }
    }
    if (m->fig.num_models >= 256u) {
        return -1;
    }
    i = m->fig.num_models++;
    m->maddr[i] = addr;
    md = &m->models[i];
    pts = gw32(g, addr);
    nrm = gw32(g, addr + 4u);
    np = gw32(g, addr + 8u);
    msa = gw32(g, addr + 12u);
    mta = gw32(g, addr + 16u);
    nms = gw16(g, addr + 20u);
    nmat = gw16(g, addr + 22u);
    md->num_points = np;
    md->points = (float *)gm_alloc(m, 12u * np);
    for (k = 0; k < 3u * np; k++) {
        ((float *)(uintptr_t)md->points)[k] = gwf(g, pts + 4u * k);
    }
    if (nrm != 0u) {
        md->normals = (float *)gm_alloc(m, 12u * np);
        for (k = 0; k < 3u * np; k++) {
            ((float *)(uintptr_t)md->normals)[k] = gwf(g, nrm + 4u * k);
        }
    }
    md->centre[0] = gwf(g, addr + 24u);
    md->centre[1] = gwf(g, addr + 28u);
    md->centre[2] = gwf(g, addr + 32u);
    md->radius = gwf(g, addr + 36u);
    md->num_mats = nmat;
    mt = (mb_material *)gm_alloc(m, sizeof *mt * (nmat ? nmat : 1u));
    for (k = 0; k < nmat; k++) {
        uint32_t a = mta + 20u * k;
        mt[k].diffuse = gw32(g, a);
        mt[k].specular = gw32(g, a + 4u);
        mt[k].exponent = gwf(g, a + 8u);
        mt[k].texid = gw32(g, a + 12u);
        mt[k].attr = gw32(g, a + 16u);
    }
    md->mats = mt;
    md->num_meshsets = nms;
    ms = (mb_meshset *)gm_alloc(m, sizeof *ms * (nms ? nms : 1u));
    for (k = 0; k < nms; k++) {
        uint32_t a = msa + 24u * k, tm = gw16(g, a), nm = gw16(g, a + 2u), list = gw32(g, a + 4u), uv = gw32(g, a + 20u), vc = gw32(g, a + 16u);
        uint32_t type = (tm >> 14) & 3u, j, corners = 0, pos = list;
        uint16_t *heads = NULL, *idx;
        ms[k].type = type;
        ms[k].material = tm & 0x3FFFu;
        ms[k].num_polys = nm;
        if (type == 0u || type == 1u) {
            corners = (type == 0u ? 3u : 4u) * nm;
            idx = (uint16_t *)gm_alloc(m, 2u * corners);
            for (j = 0; j < corners; j++) {
                idx[j] = gw16(g, list + 2u * j);
            }
        } else {
            uint32_t total = 0, q;
            heads = (uint16_t *)gm_alloc(m, 2u * nm);
            for (j = 0; j < nm; j++) {
                uint16_t h = gw16(g, pos);
                heads[j] = (uint16_t)(h & 0xBFFFu);
                total += h & 0x3FFFu;
                pos += 2u + 2u * (h & 0x3FFFu);
            }
            idx = (uint16_t *)gm_alloc(m, 2u * (total ? total : 1u));
            pos = list;
            for (j = 0, q = 0; j < nm; j++) {
                uint16_t h = gw16(g, pos), c = (uint16_t)(h & 0x3FFFu), r;
                pos += 2u;
                for (r = 0; r < c; r++) {
                    idx[q++] = gw16(g, pos);
                    pos += 2u;
                }
            }
            corners = total;
        }
        ms[k].heads = heads;
        ms[k].idx = idx;
        ms[k].num_corners = corners;
        if (uv != 0u) {
            int16_t *u = (int16_t *)gm_alloc(m, 4u * corners);
            for (j = 0; j < 2u * corners; j++) {
                u[j] = (int16_t)gw16(g, uv + 2u * j);
            }
            ms[k].uv = u;
        }
        if (vc != 0u) {
            uint32_t *c = (uint32_t *)gm_alloc(m, 4u * corners);
            for (j = 0; j < corners; j++) {
                c[j] = gw32(g, vc + 4u * j);
            }
            ms[k].vcolor = c;
        }
    }
    md->meshsets = ms;
    return (int32_t)i;
}

static void gm_walk(gm *m, const gw *g, uint32_t addr, int32_t parent, int depth)
{
    while (addr != 0u && m->fig.num_nodes < 256u && depth < 40) {
        uint32_t i = m->fig.num_nodes++, model = gw32(g, addr + 4u), k;
        mb_node *n = &m->nodes[i];
        n->parent = parent;
        n->flags = gw32(g, addr);
        n->model = model != 0u ? gm_model(m, g, model) : -1;
        for (k = 0; k < 3u; k++) {
            n->pos[k] = gwf(g, addr + 8u + 4u * k);
            n->ang[k] = (int32_t)gw32(g, addr + 20u + 4u * k);
            n->scl[k] = gwf(g, addr + 32u + 4u * k);
        }
        gm_walk(m, g, gw32(g, addr + 0x2Cu), (int32_t)i, depth + 1);
        addr = gw32(g, addr + 0x30u);
        if (parent < 0) {
            break;      /* the root has no sibling */
        }
    }
}

typedef void (*gm_edit_fn)(gm *m, int arg);

static int gm_build_edit(const gw *g, uint32_t addr, const char *label, gm_edit_fn fn, int arg, mb_file *out)
{
    gm *m = (gm *)calloc(1, sizeof *m);
    int r;
    if (m == NULL) {
        return -1;
    }
    m->fig.version = 3;
    m->fig.nodes = m->nodes;
    m->fig.models = m->models;
    gm_walk(m, g, addr, -1, 0);
    if (fn != NULL) {
        fn(m, arg);
    }
    if (label != NULL) {
        m->labels[0].what = MB_LABEL_NODE;
        m->labels[0].index = 0;
        m->labels[0].text = label;
        m->fig.num_labels = 1;
        m->fig.labels = m->labels;
    }
    r = mb_build(&m->fig, out);
    gm_free(m);
    free(m);
    return r;
}

/* the edits (numbers only) */
static const float k_box_pts[8][3] = {
    { 1.00f, -0.45f, -0.45f }, { 1.20f, -0.45f, -0.45f }, { 1.20f, 0.45f, -0.45f }, { 1.00f, 0.45f, -0.45f },
    { 1.00f, -0.45f, 0.45f }, { 1.20f, -0.45f, 0.45f }, { 1.20f, 0.45f, 0.45f }, { 1.00f, 0.45f, 0.45f },
};
static const uint16_t k_box_idx[36] = { 0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7, 0, 1, 5, 0, 5, 4, 3, 7, 6, 3, 6, 2, 0, 4, 7, 0, 7, 3, 1, 2, 6, 1, 6, 5 };
static const int16_t k_box_uv[72] = { 0 };
static mb_meshset g_box_ms;
static mb_material g_box_mat;

/* a meshed HIDE box at node `arg` (the swap point 28: a band where the Crystal Ring sits, kept hidden by its file), textured with number 5 */
static void ed_hide_box(gm *m, int arg)
{
    uint32_t i;
    mb_model *md;
    if ((uint32_t)arg >= m->fig.num_nodes || m->fig.num_models >= 256u) {
        return;
    }
    memset(&g_box_ms, 0, sizeof g_box_ms);
    g_box_ms.type = 0;
    g_box_ms.material = 0;
    g_box_ms.num_polys = 12;
    g_box_ms.idx = k_box_idx;
    g_box_ms.num_corners = 36;
    g_box_ms.uv = k_box_uv;
    memset(&g_box_mat, 0, sizeof g_box_mat);
    g_box_mat.diffuse = 0xFFFFFFFFu;
    g_box_mat.texid = 5u;
    g_box_mat.attr = MB_USE_TEXTURE;
    i = m->fig.num_models++;
    md = &m->models[i];
    memset(md, 0, sizeof *md);
    md->num_points = 8;
    md->points = &k_box_pts[0][0];
    md->num_meshsets = 1;
    md->meshsets = &g_box_ms;
    md->num_mats = 1;
    md->mats = &g_box_mat;
    md->centre[0] = 1.1f;
    md->radius = 0.7f;
    m->nodes[arg].model = (int32_t)i;
    m->nodes[arg].flags |= SA1_EVAL_HIDE;
}

/* node arg's offset 30 % longer */
static void ed_far(gm *m, int arg)
{
    if ((uint32_t)arg < m->fig.num_nodes) {
        m->nodes[arg].pos[0] *= 1.3f;
        m->nodes[arg].pos[1] *= 1.3f;
        m->nodes[arg].pos[2] *= 1.3f;
    }
}

/* the head (node 22) with two of every three points behind the line x < -1.2 moved to x = -1.0 (about 10 % behind it, Sonic's 30 %) */
static void ed_head10(gm *m, int arg)
{
    int32_t md = m->fig.num_nodes > 22u ? m->nodes[22].model : -1;
    uint32_t v, k = 0;
    float *p;
    (void)arg;
    if (md < 0) {
        return;
    }
    p = (float *)gm_alloc(m, 12u * m->models[md].num_points);
    memcpy(p, m->models[md].points, 12u * m->models[md].num_points);
    for (v = 0; v < m->models[md].num_points; v++) {
        if (p[3u * v] < -1.2f && (k++ % 3u) != 0u) {
            p[3u * v] = -1.0f;
        }
    }
    m->models[md].points = p;
}

/* one node holding the body's node 22 model: a head file */
static void ed_head_file(gm *m, int arg)
{
    int32_t md = m->fig.num_nodes > 22u ? m->nodes[22].model : -1;
    (void)arg;
    memset(&m->nodes[0], 0, sizeof m->nodes[0]);
    m->nodes[0].parent = -1;
    m->nodes[0].model = md;
    m->nodes[0].scl[0] = m->nodes[0].scl[1] = m->nodes[0].scl[2] = 1.0f;
    m->fig.num_nodes = 1;
}

/* an aura's shape: the body's tree with only the shoes' meshes (52, 62) and two never-drawn ones, untextured (the role AURA) */
static void ed_aura(gm *m, int arg)
{
    uint32_t i, k;
    (void)arg;
    for (i = 0; i < m->fig.num_nodes; i++) {
        if (i != 52u && i != 62u) {
            m->nodes[i].model = -1;
        }
    }
    for (i = 0; i < m->fig.num_models; i++) {
        for (k = 0; k < m->models[i].num_mats; k++) {
            ((mb_material *)(uintptr_t)m->models[i].mats)[k].attr &= ~MB_USE_TEXTURE;
        }
    }
}

/* ---- a file skin's description ----------------------------------------------------------------------------------------------------------------------- */
typedef struct fskin {
    sa1_skin_desc d;
    sa1_skin_file_desc fd;
    sa1_skin_file files[SA1_SKIN_FILE_MAX_FILES];
    mb_file mf[SA1_SKIN_FILE_MAX_FILES];
    char id[64];
} fskin;

static void fs_init(fskin *s, const char *id, uint32_t word)
{
    memset(s, 0, sizeof *s);
    snprintf(s->id, sizeof s->id, "%s", id);
    s->d.struct_size = sizeof s->d;
    s->d.id = s->id;
    s->d.base_kind = SA1_CHAR_SONIC;
    s->d.glow_inflate = 0.30f;
    s->d.file = &s->fd;
    s->fd.struct_size = sizeof s->fd;
    s->fd.files = s->files;
    s->fd.upgrades = word;
    s->fd.missing = SA1_SKIN_MISSING_CHECKER;
}

static void fs_add(fskin *s, const char *name, const mb_file *f)
{
    uint32_t k = s->fd.num_files++;
    s->mf[k].data = (uint8_t *)malloc(f->size);
    memcpy(s->mf[k].data, f->data, f->size);
    s->mf[k].size = f->size;
    s->files[k].role = SA1_SKIN_ROLE_AUTO;
    s->files[k].bytes = s->mf[k].data;
    s->files[k].size = s->mf[k].size;
    s->files[k].name = name;
}

static void fs_free(fskin *s)
{
    uint32_t k;
    for (k = 0; k < s->fd.num_files; k++) {
        free(s->mf[k].data);
        s->mf[k].data = NULL;
    }
    s->fd.num_files = 0;
}

/* the files, from a plain world's memory at its creation */
enum { F_BODY, F_BALL, F_BODY_HIDE, F_BODY_FAR52, F_BODY_HEAD10, F_HEAD, F_AURA, F_RING, F_SHOE_R, F_SHOE_L, F_COUNT };
static mb_file g_f[F_COUNT];
static int g_have_files;
static int g_extra3 = -1;     /* a third extra file for load_skin (SF14e) */

static int build_files(void)
{
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    sa1_character_id id = 0;
    gw g;
    int r = 0;
    if (create(NULL, &id) != SA1_OK) {
        return -1;
    }
    g.w = sa1_character_world(g_ctx, id);
    r |= gm_build_edit(&g, cs->main_object_addr | 0x80000000u, "bd", NULL, 0, &g_f[F_BODY]);
    r |= gm_build_edit(&g, cs->actions[32].object_addr | 0x80000000u, "bl", NULL, 0, &g_f[F_BALL]);
    r |= gm_build_edit(&g, cs->main_object_addr | 0x80000000u, "bd", ed_hide_box, 28, &g_f[F_BODY_HIDE]);
    r |= gm_build_edit(&g, cs->main_object_addr | 0x80000000u, "bd", ed_far, 52, &g_f[F_BODY_FAR52]);
    r |= gm_build_edit(&g, cs->main_object_addr | 0x80000000u, "bd", ed_head10, 0, &g_f[F_BODY_HEAD10]);
    r |= gm_build_edit(&g, cs->main_object_addr | 0x80000000u, "hd", ed_head_file, 0, &g_f[F_HEAD]);
    r |= gm_build_edit(&g, cs->main_object_addr | 0x80000000u, "au", ed_aura, 0, &g_f[F_AURA]);
    /* the world's own worn pieces as files (the roles RING and SHOES: the worn objects' shapes): an own piece in a file, R-U2 (2) */
    r |= gm_build_edit(&g, 0x8C1E12ACu, "rg", NULL, 0, &g_f[F_RING]);
    r |= gm_build_edit(&g, 0x8C1E0EB0u, "sr", NULL, 0, &g_f[F_SHOE_R]);
    r |= gm_build_edit(&g, 0x8C1E0550u, "sl", NULL, 0, &g_f[F_SHOE_L]);
    sa1_character_destroy(g_ctx, id);
    g_have_files = r == 0;
    return r;
}

/* a skin of the body file `body` (+ the ball, + the extra files given) loaded; its sk_file and the parts state: the library's (f->px, b2-1c-lib's load) or this
   test's own load (*own 1: free it) */
static const sk_file *load_skin(fskin *s, const char *id, uint32_t word, int body, int extra1, int extra2, sa1_skin_report *rep, struct sk_parts **px, int *own)
{
    const sk_file *f;
    sa1_status st;
    fs_init(s, id, word);
    fs_add(s, "models/a_body.sa1mdl", &g_f[body]);
    fs_add(s, "models/b_ball.sa1mdl", &g_f[F_BALL]);
    if (extra1 >= 0) {
        fs_add(s, "models/c_extra.sa1mdl", &g_f[extra1]);
    }
    if (extra2 >= 0) {
        fs_add(s, "models/d_extra.sa1mdl", &g_f[extra2]);
    }
    if (g_extra3 >= 0) {
        fs_add(s, "models/e_extra.sa1mdl", &g_f[g_extra3]);
    }
    memset(rep, 0, sizeof *rep);
    rep->struct_size = sizeof *rep;
    st = sa1_skin_preload(g_ctx, &s->d, rep);
    if (st != SA1_OK) {
        printf("    preload %s: %s (%s)\n", id, sa1_status_string(st), sa1_last_error(g_ctx));
        *px = NULL;
        *own = 0;
        return NULL;
    }
    f = sa1k_test_file_of(g_ctx, id);
    *own = 0;
    *px = f != NULL ? f->px : NULL;
    if (f != NULL && *px == NULL) {
        char ident[80];
        snprintf(ident, sizeof ident, "id:%s", id);
        *px = sk_parts_load(g_ctx, f, &g_ctx->chars[SA1_CHAR_SONIC], word, ident, NULL);
        *own = 1;
    }
    return f;
}

static void unload_skin(fskin *s, struct sk_parts *px, int own)
{
    if (own) {
        sk_parts_free(g_ctx, px);
    }
    sa1_skin_release(g_ctx, s->id);
    fs_free(s);
}

/* ---- U1-U5: the load ---------------------------------------------------------------------------------------------------------------------------- */
static void test_load(void)
{
    fskin s;
    sa1_skin_report *rep = (sa1_skin_report *)calloc(1, sizeof *rep);
    struct sk_parts *px = NULL;
    sk_parts_swap sw[3];
    sk_parts_info in;
    const sk_file *f;
    int own = 0, k, ok;
    printf("U1-U5 the load: the code map against Sonic's loaded body, the fit, the own pieces, the choice, the quills' check\n");
    f = load_skin(&s, "sp_u1", SA1_SKIN_UPGRADES_AUTO, F_BODY, -1, -1, rep, &px, &own);
    CHECK(f != NULL && px != NULL, "U1 Sonic as a file loaded and its parts state made (%s)", own ? "by this test's own call: the library does not call sk_parts_load yet" :
          "by the library's load");
    if (f != NULL && px != NULL) {
        for (k = 0; k < 3; k++) {
            sk_parts_test_swap(px, (uint32_t)k, &sw[k]);
        }
        sk_parts_get_info(px, &in);
        CHECK(sw[0].ok && sw[0].point == 28 && sw[0].parent == 27 && sw[0].first == 29 && sw[0].count == 1u && sw[0].relink == 30,
              "U1 the Crystal Ring's swap found in the loaded body by the code map: point %d (parent %d), replaces %d x %u, links back to %d (plan100s2/parts 2.1: "
              "28 under 27, the cuff 29, the hand 30)", sw[0].point, sw[0].parent, sw[0].first, (unsigned)sw[0].count, sw[0].relink);
        CHECK(sw[1].ok && sw[1].point == 51 && sw[1].first == 52 && sw[1].count == 2u && sw[2].ok && sw[2].point == 61 && sw[2].first == 62 && sw[2].count == 2u,
              "U1 the shoes' swaps: right point %d replaces %d x %u (links back to %d), left point %d replaces %d x %u (links back to %d) (2.1: 51 -> 52-53, 61 -> 62-63)",
              sw[1].point, sw[1].first, (unsigned)sw[1].count, sw[1].relink, sw[2].point, sw[2].first, (unsigned)sw[2].count, sw[2].relink);
        CHECK(sw[0].fits && sw[1].fits && sw[2].fits && sw[0].dist < 1e-6 && sw[1].dist < 1e-6 && sw[2].dist < 1e-6 && sw[0].hide_node < 0 && sw[0].file_tree < 0,
              "U1 Sonic's own offsets fit every swap (largest %.6f, %.6f, %.6f units); no own piece", sw[0].dist, sw[1].dist, sw[2].dist);
        CHECK(in.upg_fit == (SA1_UPGRADE_CRYSTAL_RING | SA1_UPGRADE_LIGHT_SPEED_SHOES) && in.upg_own == 0u && in.upgrades_drawn == SA1_SKIN_UPGRADES_FULL &&
              in.swaps_ok == 3u, "U1 the load's answer: upg_fit 0x%X (ring and shoes), upg_own 0x%X, auto measured %u (FULL 2: the game's pieces on every upgrade), "
              "swaps %u", (unsigned)in.upg_fit, (unsigned)in.upg_own, (unsigned)in.upgrades_drawn, (unsigned)in.swaps_ok);
        CHECK(in.quills_ok && in.quills_points == 205u && in.quills_moved == 62u, "U5 Sonic's own head passes the quills' check: %u points, %u behind the line "
              "(%.1f %%), reach %.3f against Sonic's %.3f (plan100s2/parts 4.2: 205, 62, 30 %%)", (unsigned)in.quills_points, (unsigned)in.quills_moved,
              100.0 * in.quills_share, (double)in.quills_reach, (double)in.quills_reach_sonic);
        if (!own) {
            CHECK(rep->upg_fit == in.upg_fit && rep->upgrades_drawn == in.upgrades_drawn && rep->quills_points == in.quills_points,
                  "U1 the report carries the load's numbers: upg_fit 0x%X, upgrades_drawn %u, quills_points %u", (unsigned)rep->upg_fit, (unsigned)rep->upgrades_drawn,
                  (unsigned)rep->quills_points);
        }
        hmix(sw, sizeof sw);
    }
    unload_skin(&s, px, own);
    /* U2: node 52 moved 30 % */
    f = load_skin(&s, "sp_u2", SA1_SKIN_UPGRADES_AUTO, F_BODY_FAR52, -1, -1, rep, &px, &own);
    if (f != NULL && px != NULL) {
        for (k = 0; k < 3; k++) {
            sk_parts_test_swap(px, (uint32_t)k, &sw[k]);
        }
        sk_parts_get_info(px, &in);
        CHECK(sw[0].fits && !sw[1].fits && sw[2].fits && fabs(sw[1].share - 0.30) < 0.005 && in.upg_fit == SA1_UPGRADE_CRYSTAL_RING &&
              in.upgrades_drawn == SA1_SKIN_UPGRADES_PARTIAL, "U2 node 52 30 %% longer: the right shoe does not fit (%.3f units, %.1f %%), the ring and the left "
              "shoe do; upg_fit 0x%X; auto measured %u (PARTIAL 1)", sw[1].dist, 100.0 * sw[1].share, (unsigned)in.upg_fit, (unsigned)in.upgrades_drawn);
        CHECK(sk_parts_choice(&sw[1], SA1_SKIN_UPGRADES_FULL, 0) == SK_PARTS_PIECE_PLAIN && sk_parts_choice(&sw[2], SA1_SKIN_UPGRADES_FULL, 0) == SK_PARTS_PIECE_GAME,
              "U2 full: the right shoe plain (it does not fit), the left the game's");
    } else {
        CHECK(0, "U2 the skin with node 52 moved loaded");
    }
    unload_skin(&s, px, own);
    /* U3: a HIDE box at node 28 */
    f = load_skin(&s, "sp_u3", SA1_SKIN_UPGRADES_NONE, F_BODY_HIDE, -1, -1, rep, &px, &own);
    if (f != NULL && px != NULL) {
        uint8_t used[32];
        sk_parts_test_swap(px, 0, &sw[0]);
        sk_parts_get_info(px, &in);
        memset(used, 0, sizeof used);
        sk_parts_need(px, f, used);
        CHECK(sw[0].hide_node == 28 && in.upg_own == SA1_UPGRADE_CRYSTAL_RING && in.upgrades_drawn == SA1_SKIN_UPGRADES_NONE && used[0] == 0u,
              "U3 a meshed HIDE box at node 28: its own ring piece (hide node %d), upg_own 0x%X; skin.ini none: drawn %u, no picture number asked (byte 0 0x%02X)",
              sw[0].hide_node, (unsigned)in.upg_own, (unsigned)in.upgrades_drawn, (unsigned)used[0]);
    } else {
        CHECK(0, "U3 the skin with the HIDE box loaded");
    }
    unload_skin(&s, px, own);
    f = load_skin(&s, "sp_u3b", SA1_SKIN_UPGRADES_PARTIAL, F_BODY_HIDE, -1, -1, rep, &px, &own);
    if (f != NULL && px != NULL) {
        uint8_t used[32];
        memset(used, 0, sizeof used);
        sk_parts_need(px, f, used);
        sk_parts_test_swap(px, 0, &sw[0]);
        CHECK(sk_parts_choice(&sw[0], SA1_SKIN_UPGRADES_PARTIAL, 0) == SK_PARTS_PIECE_HIDE && (used[0] & 0x20u) != 0u,
              "U3 partial: the HIDE box is the ring's piece, and its picture number 5 is asked for (byte 0 0x%02X; skins2-tex: used with partial or full only)",
              (unsigned)used[0]);
    } else {
        CHECK(0, "U3 the partial skin loaded");
    }
    unload_skin(&s, px, own);
    /* U5: a head with about 10 % behind the line */
    f = load_skin(&s, "sp_u5", SA1_SKIN_UPGRADES_AUTO, F_BODY_HEAD10, -1, -1, rep, &px, &own);
    if (f != NULL && px != NULL) {
        sk_parts_get_info(px, &in);
        CHECK(!in.quills_ok && in.quills_points == 205u && in.quills_share < 0.15f && (own || rep->quills_points == 0u),
              "U5 a head of %u points with %.1f %% behind the line stays still (the check fails: 15-60 %% are swayed); the report's quills_points %u (0: still)",
              (unsigned)in.quills_points, 100.0 * in.quills_share, (unsigned)rep->quills_points);
    } else {
        CHECK(0, "U5 the skin with the head edited loaded");
    }
    unload_skin(&s, px, own);
    /* U4: R-U2's choice table */
    {
        sk_parts_swap a;
        uint32_t w, u, bad = 0, n = 0;
        int hide, file, fits;
        for (hide = 0; hide < 2; hide++) {
            for (file = 0; file < 2; file++) {
                for (fits = 0; fits < 2; fits++) {
                    for (w = 0; w < 4u; w++) {
                        for (u = 0; u < 3u; u++) {
                            uint32_t want, got;
                            memset(&a, 0, sizeof a);
                            a.ok = 1;
                            a.hide_node = hide ? 28 : -1;
                            a.file_tree = file ? (int32_t)SK_XT_RING : -1;
                            a.fits = fits;
                            if (w == SA1_SKIN_UPGRADES_NONE || u == 2u) {
                                want = SK_PARTS_PIECE_PLAIN;
                            } else if (hide) {
                                want = SK_PARTS_PIECE_HIDE;
                            } else if (file) {
                                want = SK_PARTS_PIECE_FILE;
                            } else if (fits && u == 0u && (w == SA1_SKIN_UPGRADES_FULL || w == SA1_SKIN_UPGRADES_AUTO)) {
                                want = SK_PARTS_PIECE_GAME;
                            } else {
                                want = SK_PARTS_PIECE_PLAIN;
                            }
                            got = sk_parts_choice(&a, w, u);
                            bad += got != want;
                            n++;
                        }
                    }
                }
            }
        }
        memset(&a, 0, sizeof a);
        a.hide_node = 28;
        a.fits = 1;
        ok = sk_parts_choice(&a, SA1_SKIN_UPGRADES_FULL, 0) == SK_PARTS_PIECE_PLAIN;
        CHECK(bad == 0u && ok, "U4 R-U2's choice over %u cases (own HIDE piece, own file, the fit; none / partial / full / auto; the UPG field 0, 1 never the game's, 2 none): "
              "%u wrong; a swap whose walk disagreed is always plain", (unsigned)n, (unsigned)bad);
    }
    free(rep);
}

/* ---- SF16a: the three passes against the game's own head copy ------------------------------------------------------------------------------------- */
typedef struct sp_rd {
    struct sa1g_world *w;
} sp_rd;

static const uint8_t *rd_world(void *user, uint32_t g, uint32_t n)
{
    (void)n;
    return (const uint8_t *)sa1g_world_ptr(((sp_rd *)user)->w, g);
}

static void test_sf16a(void)
{
    sa1_character_id id = 0;
    sp_rd rd;
    uint32_t task = 0, copy_m = 0, orig_m = 0, np = 0, cpts = 0, cnrm = 0, opts = 0, onrm = 0, k;
    float *orig = NULL, *orign = NULL, *mine = NULL, *minen = NULL, *drawn = NULL, *drawnn = NULL;
    double worst_mem = 0.0, worst_memn = 0.0, worst_drawn = 0.0, worst_cur = 0.0, largest_move = 0.0;
    int p, found = 0, mem_cmp = 0, drawn_cmp = 0, moving = 0, max_ang = 0;
    int32_t prev[3] = { 0, 0, 0 };
    int have_prev = 0;
    printf("SF16a the quills' three passes against the world's own head copy (D_8C1C5F14[0]), a plain world, 600 pairs with jumps and speed\n");
    if (create(NULL, &id) != SA1_OK) {
        CHECK(0, "SF16a the world");
        return;
    }
    flags_on(id);
    rd.w = sa1_character_world(g_ctx, id);
    for (p = 0; p < 600; p++) {
        float sx, sy;
        uint32_t b = script(p, &sx, &sy, id), twp;
        const uint8_t *tw, *mp;
        int32_t ang[3];
        tick(id, sx, sy, b);
        task = sk_parts_head_task(rd_world, &rd, 0u, task);
        if (task == 0u) {
            continue;
        }
        found++;
        twp = sa1_rd32(rd_world(&rd, task + SK_PARTS_TASK_TWP, 4u));
        tw = rd_world(&rd, twp, 0x20u);
        ang[0] = sa1_rds32(tw + SK_PARTS_TWP_ANG);
        ang[1] = sa1_rds32(tw + SK_PARTS_TWP_ANG + 4u);
        ang[2] = sa1_rds32(tw + SK_PARTS_TWP_ANG + 8u);
        if (copy_m == 0u) {
            /* the morph array: {copy, original}; both models' arrays read from the world (the original is the disc's sonic_z) */
            copy_m = sa1_rd32(rd_world(&rd, 0x8C1C5F14u, 4u));
            orig_m = sa1_rd32(rd_world(&rd, 0x8C1C5F18u, 4u));
            mp = rd_world(&rd, orig_m, 0x28u);
            np = sa1_rd32(mp + 8);
            opts = sa1_rd32(mp);
            onrm = sa1_rd32(mp + 4);
            mp = rd_world(&rd, copy_m, 0x28u);
            cpts = sa1_rd32(mp);
            cnrm = sa1_rd32(mp + 4);
            orig = (float *)malloc(12u * np);
            orign = (float *)malloc(12u * np);
            mine = (float *)malloc(12u * np);
            minen = (float *)malloc(12u * np);
            drawn = (float *)malloc(12u * np);
            drawnn = (float *)malloc(12u * np);
            memcpy(orig, rd_world(&rd, opts, 12u * np), 12u * np);
            memcpy(orign, rd_world(&rd, onrm, 12u * np), 12u * np);
            /* this test's copies start as the world's copy now (its unselected entries are the copy's own values, as the game's) */
            memcpy(mine, rd_world(&rd, cpts, 12u * np), 12u * np);
            memcpy(minen, rd_world(&rd, cnrm, 12u * np), 12u * np);
            memcpy(drawn, mine, 12u * np);
            memcpy(drawnn, minen, 12u * np);
            printf("  info  SF16a the head task 0x%08X, copy 0x%08X, original 0x%08X, %u points\n", (unsigned)task, (unsigned)copy_m, (unsigned)orig_m, (unsigned)np);
            memcpy(prev, ang, sizeof prev);
            have_prev = 1;
            continue;
        }
        if ((int8_t)tw[SK_PARTS_TWP_MODE] != 1) {
            continue;
        }
        /* in memory after the pair: the copy built on its sub step 1 with the angles the task holds now */
        sk_parts_quill_passes(orig, orign, np, ang, mine, minen);
        {
            const float *wp = (const float *)(const void *)rd_world(&rd, cpts, 12u * np), *wn = (const float *)(const void *)rd_world(&rd, cnrm, 12u * np);
            for (k = 0; k < 3u * np; k++) {
                double d = fabs((double)mine[k] - (double)wp[k]), dn = fabs((double)minen[k] - (double)wn[k]);
                if (d > worst_mem) {
                    worst_mem = d;
                }
                if (dn > worst_memn) {
                    worst_memn = dn;
                }
            }
            mem_cmp++;
        }
        /* as drawn this pair (the capture's snapshot of the head's draw): the copy of the angles of the pair before */
        {
            sa1_capture *cap = sa1_character_capture(g_ctx, id);
            const sa1_cap_rec *recs = NULL;
            uint32_t n = cap != NULL ? sa1_capture_records(cap, &recs) : 0u, i;
            float tmp[3 * 4096], tmpn[3 * 4096];
            if (have_prev && np <= 4096u) {
                memcpy(tmp, drawn, 12u * np);
                memcpy(tmpn, drawnn, 12u * np);
                sk_parts_quill_passes(orig, orign, np, prev, tmp, tmpn);
                for (i = 0; i < n; i++) {
                    sa1_emit_info ei;
                    if (!SA1_CAP_IS_MODEL(recs[i].kind) || (recs[i].obj & 0x1FFFFFFFu) != (copy_m & 0x1FFFFFFFu)) {
                        continue;
                    }
                    memset(&ei, 0, sizeof ei);
                    if (sa1_capture_model_snapshot(cap, &recs[i], &ei) && ei.snap_np == np && ei.snap_pts != NULL) {
                        double wd = 0.0, wc = 0.0;
                        for (k = 0; k < 3u * np; k++) {
                            float s;
                            double d;
                            memcpy(&s, ei.snap_pts + 4u * k, 4);
                            d = fabs((double)tmp[k] - (double)s);
                            if (d > wd) {
                                wd = d;
                            }
                            d = fabs((double)mine[k] - (double)s);
                            if (d > wc) {
                                wc = d;
                            }
                        }
                        if (wd > worst_drawn) {
                            worst_drawn = wd;
                        }
                        if (wc > worst_cur) {
                            worst_cur = wc;
                        }
                        drawn_cmp++;
                    }
                    break;
                }
                memcpy(drawn, tmp, 12u * np);
                memcpy(drawnn, tmpn, 12u * np);
            }
        }
        {
            int a = abs(ang[1]) > abs(ang[0] + ang[2]) ? abs(ang[1]) : abs(ang[0] + ang[2]);
            double mv = 0.0;
            if (a > max_ang) {
                max_ang = a;
            }
            for (k = 0; k < np; k++) {
                double dx = (double)mine[3u * k] - (double)orig[3u * k], dy = (double)mine[3u * k + 1u] - (double)orig[3u * k + 1u],
                       dz = (double)mine[3u * k + 2u] - (double)orig[3u * k + 2u], d = sqrt(dx * dx + dy * dy + dz * dz);
                if (d > mv) {
                    mv = d;
                }
            }
            moving += mv > 0.01;
            if (mv > largest_move) {
                largest_move = mv;
            }
        }
        memcpy(prev, ang, sizeof prev);
        have_prev = 1;
    }
    sa1_character_destroy(g_ctx, id);
    CHECK(found > 500 && mem_cmp > 400 && worst_mem < 1e-4 && worst_memn < 1e-4, "SF16a the passes, transcribed, give the world's own copy in memory after each pair: "
          "%d pairs compared (the task found in %d), worst point %.7f, worst normal %.7f units (gate 1e-4)", mem_cmp, found, worst_mem, worst_memn);
    CHECK(drawn_cmp > 400 && worst_drawn < 1e-4, "SF16a and, with the angles the task held after the pair before, the copy the world DREW this pair (its snapshot): %d pairs, "
          "worst point %.7f units (gate 1e-4); the angles of the same pair would be %.4f off", drawn_cmp, worst_drawn, worst_cur);
    CHECK(moving > 50 && largest_move > 0.1, "SF16a the quills move: %d pairs over 0.01 units, the largest tip move %.3f units, the largest angle %d BAMS (%.1f degrees)",
          moving, largest_move, max_ang, (double)max_ang * 360.0 / 65536.0);
    hmix(&mem_cmp, sizeof mem_cmp);
    free(orig);
    free(orign);
    free(mine);
    free(minen);
    free(drawn);
    free(drawnn);
}

/* ---- U6: the aura passes' E_p from the capture ---------------------------------------------------------------------------------------------------- */
static void test_u6(void)
{
    sa1_character_id id = 0;
    int p, charged = 0;
    double worst = 0.0;
    printf("U6 the aura passes from the capture: a charged Light Speed Dash (the Crystal Ring and the Light Speed Shoes), E_p = m_p(n) * m_0(n)^-1\n");
    if (create(NULL, &id) != SA1_OK) {
        CHECK(0, "U6 the world");
        return;
    }
    flags_on(id);
    for (p = 0; p < 130; p++) {
        double E[12];
        uint32_t pass;
        tick(id, 0.0f, 0.0f, p >= 20 ? SA1_BUTTON_ACTION : 0u);
        if (!sk_parts_aura_pass(sa1_character_capture(g_ctx, id), 2u, E)) {
            continue;
        }
        charged++;
        for (pass = 1; pass < 3u; pass++) {
            double want = pass == 1u ? 1.05 : 1.05 * 1.05, d = 0.0;
            uint32_t r, c;
            sk_parts_aura_pass(sa1_character_capture(g_ctx, id), pass, E);
            for (r = 0; r < 3u; r++) {
                for (c = 0; c < 3u; c++) {
                    double v = fabs(E[4u * r + c] - (r == c ? want : 0.0));
                    if (v > d) {
                        d = v;
                    }
                }
            }
            if (d > worst) {
                worst = d;
            }
        }
    }
    sa1_character_destroy(g_ctx, id);
    CHECK(charged > 10 && worst < 1e-4, "U6 in %d charged pairs each pass's E is 1.05^p about the root: worst linear part off by %.7f (gate 1e-4)", charged, worst);
}

/* ---- PART B: a file skin worn (the library's hooks) ----------------------------------------------------------------------------------------------- */
typedef struct wear {
    fskin s;
    sa1_character_id id;
    const sk_file *f;
    sk_fchar *fc;
    sa1k_char *sc;
} wear;

static int wear_on(wear *w, const char *id, uint32_t word, int body, int e1, int e2, uint32_t anim)
{
    sa1_skin_report *rep = (sa1_skin_report *)calloc(1, sizeof *rep);
    struct sk_parts *px = NULL;
    int own = 0;
    sa1_status st;
    memset(w, 0, sizeof *w);
    w->f = load_skin(&w->s, id, word, body, e1, e2, rep, &px, &own);
    free(rep);
    if (own) {
        sk_parts_free(g_ctx, px);
    }
    if (w->f == NULL || w->f->px == NULL) {
        printf("    %s: the library's load made no parts state (f->px NULL): the hooks are not wired in this build\n", id);
        return 0;
    }
    st = create(&w->s.d, &w->id);
    if (st != SA1_OK) {
        printf("    %s: create: %s (%s)\n", id, sa1_status_string(st), sa1_last_error(g_ctx));
        return 0;
    }
    sa1_character_set_option(g_ctx, w->id, SA1_COPT_SKIN_ANIM, (int32_t)anim);
    w->sc = sa1k_char_of(g_ctx, w->id);
    w->fc = sa1k_test_fchar(w->sc);
    return w->fc != NULL && w->fc->pxc != NULL;
}

static void wear_off(wear *w)
{
    if (w->id != 0) {
        sa1_character_destroy(g_ctx, w->id);
    }
    sa1_skin_release(g_ctx, w->s.id);
    fs_free(&w->s);
}

/* the drawn model nodes of the character's last buffer whose model is `model` (physical): their count and the first's model -> SA1 world matrix */
static uint32_t buf_nodes_of(const sa1_meshbuf *b, uint32_t model, double wm[12])
{
    uint32_t i, n = 0;
    for (i = 0; b != NULL && i < b->nn; i++) {
        if ((b->node_model[i] & 0x1FFFFFFFu) == (model & 0x1FFFFFFFu)) {
            if (n == 0u && wm != NULL) {
                memcpy(wm, b->node_wm + 12u * i, 12u * sizeof(double));
            }
            n++;
        }
    }
    return n;
}

static double m_diff(const double a[12], const double b[12])
{
    double d = 0.0;
    int i;
    for (i = 0; i < 12; i++) {
        double v = fabs(a[i] - b[i]);
        if (v > d) {
            d = v;
        }
    }
    return d;
}

#define UPG_ON(bits) ((int32_t)(SA1_UPGRADE_MODELS_ON | (bits)))

/* SF2's clean pair (tests/skinfile_test.c): steady, the private evaluation agreeing with the world's draw, a drawn row that keys no limb position and no scale */
static int clean_pair(const sk_fchar *fc)
{
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    int32_t row = fc->last_row;
    int keyed = 0;
    if (row >= 0 && (uint32_t)row < cs->num_actions && cs->actions[row].status == SA1_ACTION_OK && cs->actions[row].motion >= 0) {
        const sa1_motion *mo = &SA1_VEC(cs->motions, sa1_motion)[cs->actions[row].motion];
        uint32_t q;
        for (q = 0; q < mo->num_nodes; q++) {
            keyed |= (q >= 1u && mo->nodes[q].num_pos != 0u) || mo->nodes[q].num_scl != 0u;
        }
    }
    return fc->last_steady && fc->eval_used == 1 && !keyed;
}

static void test_sf14(void)
{
    static const uint32_t words[3] = { SA1_SKIN_UPGRADES_NONE, SA1_SKIN_UPGRADES_PARTIAL, SA1_SKIN_UPGRADES_FULL };
    uint32_t wi;
    printf("SF14 the upgrades on a worn file skin: R-U1 follows the world's live tree, R-U2 the piece (the game's own draws the reference)\n");
    for (wi = 0; wi < 3u; wi++) {
        wear w;
        int p, shown_pairs = 0, piece_pairs = 0, mismatch = 0, game_cmp = 0, flips = 0, follow_bad = 0, plain_pairs = 0, other_cmp = 0;
        double worst = 0.0, worst_other = 0.0, worst_dn = 0.0;
        int body = words[wi] == SA1_SKIN_UPGRADES_PARTIAL ? F_BODY_HIDE : F_BODY;
        char id[32];
        snprintf(id, sizeof id, "sf14_%u", (unsigned)wi);
        if (!wear_on(&w, id, words[wi], body, -1, -1, SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_NO_PLANT | SA1_SKIN_ANIM_NO_STITCH)) {
            CHECK(0, "SF14 %s worn with the library's parts state", id);
            wear_off(&w);
            continue;
        }
        flags_on(w.id);
        for (p = 0; p < 360; p++) {
            float sx, sy;
            uint32_t b = script(p, &sx, &sy, w.id), want_ring;
            const sa1_render *r = NULL;
            sa1_skin_frame_info fi;
            sk_parts_swap sw;
            sa1k_test_info ti;
            int32_t gopt;
            /* game option 5 flipped every 40 pairs: none shown, the ring, the shoes, both */
            gopt = (p / 40) % 4 == 0 ? UPG_ON(0) : (p / 40) % 4 == 1 ? UPG_ON(SA1_UPGRADE_CRYSTAL_RING) : (p / 40) % 4 == 2 ? UPG_ON(SA1_UPGRADE_LIGHT_SPEED_SHOES) :
                   UPG_ON(SA1_UPGRADE_CRYSTAL_RING | SA1_UPGRADE_LIGHT_SPEED_SHOES);
            if (p % 40 == 0) {
                sa1_character_set_game_option(g_ctx, w.id, SA1_GOPT_UPGRADE_MODELS, gopt);
                flips++;
            }
            tick(w.id, sx, sy, b);
            sa1_character_render(g_ctx, w.id, 1.0f, &r);
            memset(&fi, 0, sizeof fi);
            fi.struct_size = sizeof fi;
            if (sa1_character_skin_frame(g_ctx, w.id, &fi) != SA1_OK) {
                continue;
            }
            sa1k_test_get(w.sc, &ti);
            sk_parts_test_swap(w.f->px, SK_PARTS_SWAP_RING, &sw);
            /* the world's live tree: the worn ring at index 29 */
            want_ring = (fi.upg_shown & SA1_UPGRADE_CRYSTAL_RING) != 0u;
            if (fi.parts == 0u) {
                continue;       /* the ball, a hidden pair */
            }
            if (p % 40 >= 2) {
                /* option 5 followed pair by pair (a pair of settling after each flip) */
                uint32_t exp = (uint32_t)gopt & (SA1_UPGRADE_CRYSTAL_RING | SA1_UPGRADE_LIGHT_SPEED_SHOES);
                follow_bad += fi.upg_shown != exp;
            }
            if (want_ring) {
                shown_pairs++;
                if (words[wi] == SA1_SKIN_UPGRADES_NONE) {
                    plain_pairs += (fi.upg_plain & SA1_UPGRADE_CRYSTAL_RING) != 0u;
                    mismatch += (fi.upg_own_drawn | fi.upg_game_drawn) != 0u;
                } else if (words[wi] == SA1_SKIN_UPGRADES_PARTIAL) {
                    piece_pairs += (fi.upg_own_drawn & SA1_UPGRADE_CRYSTAL_RING) != 0u;
                    mismatch += (fi.upg_game_drawn & SA1_UPGRADE_CRYSTAL_RING) != 0u;
                } else {
                    /* full without own pieces: the world's worn model, at the world's own draw of it (Sonic as a file: the file's place is Sonic's) */
                    sa1_capture *cap = sa1_character_capture(g_ctx, w.id);
                    const sa1_cap_rec *recs = NULL;
                    uint32_t n = sa1_capture_records(cap, &recs), i, live = 0;
                    double wm[12], rm[12];
                    piece_pairs += (fi.upg_game_drawn & SA1_UPGRADE_CRYSTAL_RING) != 0u;
                    /* the worn pieces' models: the world's objects 8C1E12AC (the ring), 8C1E0EB0 and 8C1E0550 (the shoes) and the shoes' toes (their child) */
                    uint32_t models[5], nm = 0, mi;
                    {
                        struct sa1g_world *ww = sa1_character_world(g_ctx, w.id);
                        uint32_t v = 0, c = 0;
                        sa1g_world_rd32(ww, 0x8C1E12ACu + 4u, &v);
                        models[nm++] = v & 0x1FFFFFFFu;
                        if (fi.upg_shown & SA1_UPGRADE_LIGHT_SPEED_SHOES) {
                            sa1g_world_rd32(ww, 0x8C1E0EB0u + 4u, &v);
                            models[nm++] = v & 0x1FFFFFFFu;
                            sa1g_world_rd32(ww, 0x8C1E0EB0u + 0x2Cu, &c);
                            sa1g_world_rd32(ww, c + 4u, &v);
                            models[nm++] = v & 0x1FFFFFFFu;
                            sa1g_world_rd32(ww, 0x8C1E0550u + 4u, &v);
                            models[nm++] = v & 0x1FFFFFFFu;
                            sa1g_world_rd32(ww, 0x8C1E0550u + 0x2Cu, &c);
                            sa1g_world_rd32(ww, c + 4u, &v);
                            models[nm++] = v & 0x1FFFFFFFu;
                        }
                    }
                    static const uint32_t k_idx[5] = { 29u, 52u, 53u, 62u, 63u };
                    static double Dn[SK_FILE_NODES_MAX][12];
                    int32_t dtree = sa1k_test_file_pose(g_ctx, w.sc, Dn, SK_FILE_NODES_MAX);
                    for (mi = 0; mi < nm; mi++)
                    for (live = models[mi], i = 0; i < n; i++) {
                        if (SA1_CAP_IS_MODEL(recs[i].kind) && (recs[i].obj & 0x1FFFFFFFu) == live) {
                            sa1_capture_world_matrix(&recs[i], rm);
                            if (dtree == (int32_t)SK_TREE_BODY && clean_pair(w.fc)) {
                                /* the design's first reading, "at the file's place of that index" (D[n]): how far that is from the world's own draw */
                                double dd = sqrt((Dn[k_idx[mi]][3] - rm[3]) * (Dn[k_idx[mi]][3] - rm[3]) + (Dn[k_idx[mi]][7] - rm[7]) * (Dn[k_idx[mi]][7] - rm[7]) +
                                                 (Dn[k_idx[mi]][11] - rm[11]) * (Dn[k_idx[mi]][11] - rm[11]));
                                if (dd > worst_dn) {
                                    worst_dn = dd;
                                }
                            }
                            if (buf_nodes_of(ti.buf, live, wm) == 1u) {
                                double d = m_diff(wm, rm);
                                if (!clean_pair(w.fc)) {
                                    /* the BODY's own pose is the world's within 1e-4 only in SF2's clean pairs; elsewhere D12's fit (gate 0.1) */
                                    if (d > worst_other) {
                                        worst_other = d;
                                    }
                                    other_cmp++;
                                    break;
                                }
                                if (d > worst) {
                                    if (getenv("SKINPARTS_DEBUG") != NULL) {
                                        printf("    pair %d: piece  %9.5f %9.5f %9.5f %9.5f | %9.5f %9.5f %9.5f %9.5f | %9.5f %9.5f %9.5f %9.5f\n", p, wm[0], wm[1], wm[2], wm[3],
                                               wm[4], wm[5], wm[6], wm[7], wm[8], wm[9], wm[10], wm[11]);
                                        printf("    pair %d: world  %9.5f %9.5f %9.5f %9.5f | %9.5f %9.5f %9.5f %9.5f | %9.5f %9.5f %9.5f %9.5f\n", p, rm[0], rm[1], rm[2], rm[3],
                                               rm[4], rm[5], rm[6], rm[7], rm[8], rm[9], rm[10], rm[11]);
                                    }
                                    worst = d;
                                }
                                game_cmp++;
                            }
                            break;
                        }
                    }
                }
            } else {
                mismatch += (fi.upg_own_drawn & SA1_UPGRADE_CRYSTAL_RING) != 0u;
            }
            hmix(&fi.upg_shown, sizeof fi.upg_shown);
        }
        CHECK(follow_bad == 0 && flips >= 9, "SF14 %s: game option 5 flipped %d times; the shown upgrades follow it pair by pair (%d pairs off)", id, flips, follow_bad);
        if (words[wi] == SA1_SKIN_UPGRADES_NONE) {
            CHECK(shown_pairs > 50 && plain_pairs == shown_pairs && mismatch == 0, "SF14 none: the ring shown in %d pairs, never a piece (%d plain, %d pieces)", shown_pairs,
                  plain_pairs, mismatch);
        } else if (words[wi] == SA1_SKIN_UPGRADES_PARTIAL) {
            CHECK(shown_pairs > 50 && piece_pairs == shown_pairs && mismatch == 0, "SF14 partial with a HIDE box at node 28: drawn in exactly the %d pairs whose live tree "
                  "holds the worn ring (%d drawn, %d off)", shown_pairs, piece_pairs, mismatch);
        } else {
            CHECK(shown_pairs > 50 && piece_pairs == shown_pairs && game_cmp > 60 && worst < 1e-4, "SF14 full without own pieces: the world's worn ring in the %d pairs "
                  "it shows (%d drawn); the worn ring, shoes and toes at the world's own draw of them within %.7f in %d draws of the clean pairs (SF2's: steady, the "
                  "evaluation agreeing, no limb position or scale key; gate 1e-4)", shown_pairs, piece_pairs, worst, game_cmp);
            CHECK(other_cmp == 0 || worst_other < 0.1, "SF14 full: in the %d other pairs the piece follows the BODY's pose (D12's fit): worst %.4f (SF2's link gate 0.1)",
                  other_cmp, worst_other);
            printf("  info  SF14 full: the place of the replaced index itself (D[n], the design's first reading) would be %.4f units off the world's own draw of the "
                   "worn pieces in the clean pairs (the worn chain's own offsets: the hook's way)\n", worst_dn);
        }
        wear_off(&w);
    }
}

/* SF14b: node 52 moved 30 % (full): the right shoe plain with its reason, the left the game's; SF14c: the UPG field 1 (never the game's) and 2 (none) */
static void test_sf14bc(void)
{
    static const struct { const char *id; int body; uint32_t upg; } k_case[3] = { { "sf14b", F_BODY_FAR52, 0u }, { "sf14c1", F_BODY_HIDE, 1u }, { "sf14c2", F_BODY_HIDE, 2u } };
    uint32_t c;
    printf("SF14b/c a body that does not fit one shoe; the UPG field 1 and 2\n");
    for (c = 0; c < 3u; c++) {
        wear w;
        int p, both = 0, bad = 0;
        uint32_t anim = SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_NO_PLANT | (k_case[c].upg << SA1_SKIN_ANIM_UPG_SHIFT);
        if (!wear_on(&w, k_case[c].id, SA1_SKIN_UPGRADES_FULL, k_case[c].body, -1, -1, anim)) {
            CHECK(0, "SF14b/c %s worn", k_case[c].id);
            wear_off(&w);
            continue;
        }
        flags_on(w.id);
        sa1_character_set_game_option(g_ctx, w.id, SA1_GOPT_UPGRADE_MODELS, UPG_ON(SA1_UPGRADE_CRYSTAL_RING | SA1_UPGRADE_LIGHT_SPEED_SHOES));
        for (p = 0; p < 160; p++) {
            float sx, sy;
            uint32_t b = script(p, &sx, &sy, w.id), ch[3], np, task, want[3];
            const uint8_t *copy;
            const sa1_render *r = NULL;
            sa1_skin_frame_info fi;
            tick(w.id, sx, sy, b);
            sa1_character_render(g_ctx, w.id, 1.0f, &r);
            memset(&fi, 0, sizeof fi);
            fi.struct_size = sizeof fi;
            if (sa1_character_skin_frame(g_ctx, w.id, &fi) != SA1_OK || fi.parts == 0u ||
                fi.upg_shown != (SA1_UPGRADE_CRYSTAL_RING | SA1_UPGRADE_LIGHT_SPEED_SHOES)) {
                continue;
            }
            sk_parts_test_char(w.fc->pxc, ch, &copy, &np, &task);
            if (c == 0u) {
                want[0] = SK_PARTS_PIECE_GAME;
                want[1] = SK_PARTS_PIECE_PLAIN;
                want[2] = SK_PARTS_PIECE_GAME;
            } else if (c == 1u) {
                want[0] = SK_PARTS_PIECE_HIDE;
                want[1] = want[2] = SK_PARTS_PIECE_PLAIN;
            } else {
                want[0] = want[1] = want[2] = SK_PARTS_PIECE_PLAIN;
            }
            both++;
            bad += ch[0] != want[0] || ch[1] != want[1] || ch[2] != want[2];
        }
        CHECK(both > 50 && bad == 0, "SF14%s %s: in %d pairs with both upgrades shown the pieces are %s (%d pairs off)", c == 0u ? "b" : "c", k_case[c].id, both,
              c == 0u ? "the game's ring, the right shoe plain (0.421 units, 30 %), the game's left shoe" :
              c == 1u ? "its own ring (the HIDE box), both shoes plain (UPG 1: never the game's)" : "all plain (UPG 2: none at all, its own ring too)", bad);
        wear_off(&w);
    }
}

/* the distinct corner colours (RGBA) of the glow triangles (SA1_NODE_SKIN_GLOW nodes) of a buffer, sorted; returns their count (at most 16) */
static int glow_colours(const sa1_meshbuf *b, uint32_t out[16])
{
    uint32_t i, t, n = 0, k;
    for (i = 0; b != NULL && i < b->nn; i++) {
        uint32_t v0, v1;
        if (!(b->node_fl[i] & SA1_NODE_SKIN_GLOW)) {
            continue;
        }
        v0 = b->node_v[2u * i];
        v1 = v0 + b->node_v[2u * i + 1u];
        for (t = 0; t < b->nt; t++) {
            uint32_t c;
            if (b->idx[3u * t] < v0 || b->idx[3u * t] >= v1) {
                continue;
            }
            memcpy(&c, b->col + 12u * t, 4);
            for (k = 0; k < n && out[k] != c; k++)
                ;
            if (k == n && n < 16u) {
                out[n++] = c;
            }
        }
    }
    for (i = 1; i < n; i++) {
        for (k = i; k > 0 && out[k - 1] > out[k]; k--) {
            uint32_t x = out[k];
            out[k] = out[k - 1];
            out[k - 1] = x;
        }
    }
    return (int)n;
}

/* SF14e: its own pieces in files (R-U2 (2)): the world's own worn ring and shoes rebuilt as files, partial: each drawn at the world's own draw of the worn piece */
static void test_sf14e(void)
{
    wear w;
    int p, file_pairs = 0, cmp = 0, other = 0, ok_roles;
    double worst = 0.0;
    uint32_t x, models[3][2], nmod[3] = { 0, 0, 0 };
    printf("SF14e its own ring and shoes in files (the world's worn objects as files), partial\n");
    g_extra3 = F_SHOE_L;
    ok_roles = wear_on(&w, "sf14e", SA1_SKIN_UPGRADES_PARTIAL, F_BODY, F_RING, F_SHOE_R, SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_NO_PLANT | SA1_SKIN_ANIM_NO_STITCH);
    g_extra3 = -1;
    if (!ok_roles) {
        CHECK(0, "SF14e worn");
        wear_off(&w);
        return;
    }
    {
        sk_parts_swap sw[3];
        for (x = 0; x < 3u; x++) {
            sk_parts_test_swap(w.f->px, x, &sw[x]);
        }
        printf("  info  SF14e the extra trees kept: ring %d (%u nodes, %u parts), right shoe %d (%u, %u), left shoe %d (%u, %u); the report's roles %u %u %u %u %u\n",
               (int)w.f->have_xtree[SK_XT_RING], (unsigned)w.f->xtree[SK_XT_RING].num_nodes, (unsigned)w.f->xtree[SK_XT_RING].num_parts,
               (int)w.f->have_xtree[SK_XT_SHOE_R], (unsigned)w.f->xtree[SK_XT_SHOE_R].num_nodes, (unsigned)w.f->xtree[SK_XT_SHOE_R].num_parts,
               (int)w.f->have_xtree[SK_XT_SHOE_L], (unsigned)w.f->xtree[SK_XT_SHOE_L].num_nodes, (unsigned)w.f->xtree[SK_XT_SHOE_L].num_parts,
               (unsigned)w.f->rep.file[0].role, (unsigned)w.f->rep.file[1].role, (unsigned)w.f->rep.file[2].role, (unsigned)w.f->rep.file[3].role,
               (unsigned)w.f->rep.file[4].role);
        if (sw[0].file_tree < 0 && sw[1].file_tree < 0 && sw[2].file_tree < 0 && !w.f->have_xtree[SK_XT_RING] && !w.f->have_xtree[SK_XT_SHOE_R]) {
            /* the roles RING / SHOES are told against the base's worn objects in the charset (sa1_skin_file.c sk_base_init, sk_cs_object_at 8C1E12AC / 8C1E0EB0 /
               8C1E0550), which a disc load does not hold: no file is told so, R-U2 (2) is never reached and the swaps fall to (3) / (4) */
            {
                const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
                uint32_t o, held = 0;
                for (o = 0; o < cs->objects.count; o++) {
                    uint32_t a = SA1_VEC(cs->objects, sa1_object)[o].addr & 0x1FFFFFFFu;
                    held += a == 0x0C1E12ACu || a == 0x0C1E0EB0u || a == 0x0C1E0550u;
                }
                printf("  info  SF14e Sonic's charset holds %u of the 3 worn objects (%u objects in all)\n", (unsigned)held, (unsigned)cs->objects.count);
            }
            printf("  info  SF14e R-U2 (2) not reachable in this build: the worn-shaped files are told OTHER (the charset holds no worn object to measure them "
                   "against); the skin draws as partial without own pieces: plain\n");
            CHECK(w.f->rep.file[2].role == SA1_SKIN_ROLE_OTHER, "SF14e the worn-shaped files are listed (role %u, OTHER 11), never drawn as pieces", (unsigned)w.f->rep.file[2].role);
            wear_off(&w);
            return;
        }
        CHECK(sw[0].file_tree == (int32_t)SK_XT_RING && sw[1].file_tree == (int32_t)SK_XT_SHOE_R && sw[2].file_tree == (int32_t)SK_XT_SHOE_L,
              "SF14e the files kept as its own pieces: ring %d, right shoe %d, left shoe %d (SK_XT_RING 3, _SHOE_R 4, _SHOE_L 5)", sw[0].file_tree, sw[1].file_tree,
              sw[2].file_tree);
    }
    /* the files' part models (relocated into the skin's window), by swap */
    for (x = 0; x < 3u; x++) {
        const sk_tree *xt = &w.f->xtree[SK_XT_RING + x];
        uint32_t q;
        for (q = 0; w.f->have_xtree[SK_XT_RING + x] && q < xt->num_parts && q < 2u; q++) {
            models[x][nmod[x]++] = xt->nodes[xt->part_node[q]].model & 0x1FFFFFFFu;
        }
    }
    flags_on(w.id);
    sa1_character_set_game_option(g_ctx, w.id, SA1_GOPT_UPGRADE_MODELS, UPG_ON(SA1_UPGRADE_CRYSTAL_RING | SA1_UPGRADE_LIGHT_SPEED_SHOES));
    for (p = 0; p < 300; p++) {
        float sx, sy;
        uint32_t b = script(p, &sx, &sy, w.id), n, i, s2, q;
        const sa1_render *r = NULL;
        sa1_skin_frame_info fi;
        sa1k_test_info ti;
        sa1_capture *cap;
        const sa1_cap_rec *recs = NULL;
        struct sa1g_world *ww;
        tick(w.id, sx, sy, b);
        sa1_character_render(g_ctx, w.id, 1.0f, &r);
        memset(&fi, 0, sizeof fi);
        fi.struct_size = sizeof fi;
        if (sa1_character_skin_frame(g_ctx, w.id, &fi) != SA1_OK || fi.parts == 0u || fi.upg_shown != (SA1_UPGRADE_CRYSTAL_RING | SA1_UPGRADE_LIGHT_SPEED_SHOES)) {
            continue;
        }
        file_pairs += fi.upg_own_drawn == (SA1_UPGRADE_CRYSTAL_RING | SA1_UPGRADE_LIGHT_SPEED_SHOES) && fi.upg_game_drawn == 0u;
        sa1k_test_get(w.sc, &ti);
        cap = sa1_character_capture(g_ctx, w.id);
        n = sa1_capture_records(cap, &recs);
        ww = sa1_character_world(g_ctx, w.id);
        for (s2 = 0; s2 < 3u; s2++) {
            static const uint32_t k_worn[3] = { 0x8C1E12ACu, 0x8C1E0EB0u, 0x8C1E0550u };
            uint32_t wm_[2], c = 0, v = 0;
            sa1g_world_rd32(ww, k_worn[s2] + 4u, &v);
            wm_[0] = v & 0x1FFFFFFFu;
            sa1g_world_rd32(ww, k_worn[s2] + 0x2Cu, &c);
            v = 0;
            if (c != 0u) {
                sa1g_world_rd32(ww, c + 4u, &v);
            }
            wm_[1] = v & 0x1FFFFFFFu;
            for (q = 0; q < nmod[s2]; q++) {
                double fm[12], rm[12];
                if (buf_nodes_of(ti.buf, models[s2][q], fm) != 1u) {
                    continue;
                }
                for (i = 0; i < n; i++) {
                    if (SA1_CAP_IS_MODEL(recs[i].kind) && (recs[i].obj & 0x1FFFFFFFu) == wm_[q]) {
                        double d;
                        sa1_capture_world_matrix(&recs[i], rm);
                        d = m_diff(fm, rm);
                        if (clean_pair(w.fc)) {
                            if (d > worst) {
                                worst = d;
                            }
                            cmp++;
                        } else {
                            other++;
                        }
                        break;
                    }
                }
            }
        }
    }
    CHECK(file_pairs > 100 && cmp > 60 && worst < 1e-4, "SF14e partial: its own files drawn for the ring and both shoes in %d pairs; each file part at the world's own draw of "
          "the worn piece it stands for within %.7f in %d draws of the clean pairs (gate 1e-4; %d draws in D12's fitted pairs)", file_pairs, worst, cmp, other);
    wear_off(&w);
}

/* SF14d: Character Select's circle with sa1_frontend_set_upgrade_models: the same pieces as in play */
static void test_sf14d(void)
{
    fskin s;
    sa1_skin_report *rep = (sa1_skin_report *)calloc(1, sizeof *rep);
    struct sk_parts *px = NULL;
    sa1_frontend_desc d;
    sa1_frontend *fe = NULL;
    int own = 0, fr, shown = 0, drawn = 0, frames = 0;
    sa1_status st;
    printf("SF14d Character Select's circle wearing the skin, the Crystal Ring and the Light Speed Shoes shown (sa1_frontend_set_upgrade_models)\n");
    if (load_skin(&s, "sf14d", SA1_SKIN_UPGRADES_FULL, F_BODY, -1, -1, rep, &px, &own) == NULL || own) {
        CHECK(0, "SF14d the skin loaded with the library's parts state");
        unload_skin(&s, px, own);
        free(rep);
        return;
    }
    memset(&d, 0, sizeof d);
    d.struct_size = sizeof d;
    d.language = 1;
    d.slot = 0;
    d.open_slots = ~0u;
    if (SA1_FAILED(sa1_frontend_open(g_ctx, &d, &fe))) {
        CHECK(0, "SF14d open: %s", sa1_last_error(g_ctx));
        unload_skin(&s, px, own);
        free(rep);
        return;
    }
    st = sa1_frontend_set_slot_skin(fe, 0, &s.d);
    st = st == SA1_OK ? sa1_frontend_set_upgrade_models(fe, SA1_CHAR_SONIC, SA1_UPGRADE_MODELS_ON | SA1_UPGRADE_CRYSTAL_RING | SA1_UPGRADE_LIGHT_SPEED_SHOES) : st;
    for (fr = 0; st == SA1_OK && fr < 240; fr++) {
        sa1_frontend_input in;
        uint32_t n = 0;
        const sa1_render *r = NULL;
        int32_t kind = -1;
        sa1_event ev[64];
        sk_fchar *fc;
        memset(&in, 0, sizeof in);
        in.struct_size = sizeof in;
        sa1_frontend_tick(fe, 1.0f / 60.0f, &in, &n);
        do {
            n = 0;
            sa1_frontend_poll(fe, ev, 64, &n);
        } while (n == 64);
        if (sa1_frontend_render(fe, &r, &kind) != SA1_OK || r == NULL) {
            continue;
        }
        fc = sa1k_test_fchar(sa1fe_test_skin(fe));
        if (fc == NULL || fc->frame.parts == 0u) {
            continue;
        }
        frames++;
        if (fc->frame.upg_shown & SA1_UPGRADE_CRYSTAL_RING) {
            shown++;
            drawn += (fc->frame.upg_game_drawn & (SA1_UPGRADE_CRYSTAL_RING | SA1_UPGRADE_LIGHT_SPEED_SHOES)) ==
                     (SA1_UPGRADE_CRYSTAL_RING | SA1_UPGRADE_LIGHT_SPEED_SHOES);
        }
    }
    CHECK(st == SA1_OK && frames > 50 && shown > 50 && drawn == shown, "SF14d the circle: %d frames drew the skin, the world showed the ring in %d, the game's ring "
          "and shoes drawn on it in %d (%s)", frames, shown, drawn, sa1_status_string(st));
    sa1_frontend_close(fe);
    unload_skin(&s, px, own);
    free(rep);
}

/* a hash of a render's triangles (positions and colours) */
static uint32_t render_hash(const sa1_render *r)
{
    uint32_t h = 2166136261u, i;
    const uint8_t *p;
    if (r == NULL) {
        return 0u;
    }
    p = (const uint8_t *)r->positions;
    for (i = 0; p != NULL && i < 36u * r->num_triangles; i++) {
        h = (h ^ p[i]) * 16777619u;
    }
    for (i = 0; r->colors != NULL && i < 12u * r->num_triangles; i++) {
        h = (h ^ r->colors[i]) * 16777619u;
    }
    return h;
}

static void test_sf15(void)
{
    wear w;
    int p, aura_pairs = 0, pass3 = 0, cmp = 0;
    double worst = 0.0;
    printf("SF15 the aura file in the game's three passes (a charged Light Speed Dash)\n");
    if (!wear_on(&w, "sf15", SA1_SKIN_UPGRADES_AUTO, F_BODY, F_AURA, -1, SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_NO_PLANT)) {
        CHECK(0, "SF15 the skin with an aura file worn");
        wear_off(&w);
        return;
    }
    flags_on(w.id);
    {
        sk_parts_info in;
        sk_parts_get_info(w.f->px, &in);
        printf("  info  SF15 the aura file kept %d, its parts %u, triangles %u\n", (int)w.f->have_xtree[SK_XT_AURA], (unsigned)in.aura_parts, (unsigned)in.aura_triangles);
    }
    for (p = 0; p < 130; p++) {
        const sa1_render *r = NULL;
        sa1_skin_frame_info fi;
        tick(w.id, 0.0f, 0.0f, p >= 20 ? SA1_BUTTON_ACTION : 0u);
        sa1_character_render(g_ctx, w.id, 1.0f, &r);
        memset(&fi, 0, sizeof fi);
        fi.struct_size = sizeof fi;
        if (sa1_character_skin_frame(g_ctx, w.id, &fi) != SA1_OK || fi.aura_passes == 0u) {
            continue;
        }
        if (aura_pairs < 2) {
            printf("  info  SF15 pair %d: aura passes %u, aura parts %u, parts %u, ball %u\n", p, (unsigned)fi.aura_passes, (unsigned)fi.aura_parts, (unsigned)fi.parts,
                   (unsigned)fi.ball);
        }
        aura_pairs++;
        pass3 += fi.aura_passes == 3u && fi.aura_parts == 2u;
        /* each pass's draw of the aura file's first part: E_p (the world's own pass matrices) times pass 0's, within 1e-4 */
        {
            const sk_tree *at = &w.f->xtree[SK_XT_AURA];
            uint32_t model = at->num_parts != 0u ? at->nodes[at->part_node[0]].model & 0x1FFFFFFFu : 0u, i, k = 0;
            double m[3][12];
            sa1k_test_info ti;
            sa1k_test_get(w.sc, &ti);
            for (i = 0; ti.buf != NULL && i < ti.buf->nn && k < 3u; i++) {
                if ((ti.buf->node_model[i] & 0x1FFFFFFFu) == model) {
                    memcpy(m[k++], ti.buf->node_wm + 12u * i, sizeof m[0]);
                }
            }
            if (k == 3u) {
                uint32_t q;
                for (q = 1; q < 3u; q++) {
                    double E[12], want[12], d;
                    int r2, c2;
                    if (!sk_parts_aura_pass(sa1_character_capture(g_ctx, w.id), q, E)) {
                        continue;
                    }
                    for (r2 = 0; r2 < 3; r2++) {
                        for (c2 = 0; c2 < 4; c2++) {
                            want[4 * r2 + c2] = E[4 * r2] * m[0][c2] + E[4 * r2 + 1] * m[0][4 + c2] + E[4 * r2 + 2] * m[0][8 + c2] + (c2 == 3 ? E[4 * r2 + 3] : 0.0);
                        }
                    }
                    d = m_diff(m[q], want);
                    if (d > worst) {
                        worst = d;
                    }
                }
                cmp++;
            }
        }
    }
    CHECK(aura_pairs > 10 && pass3 == aura_pairs, "SF15 in %d charged pairs the aura file's 2 parts drawn in each of the 3 passes (%d pairs)", aura_pairs, pass3);
    CHECK(cmp > 10 && worst < 1e-4, "SF15 each pass p of the aura file at E_p (1.05^p about the root, the world's own pass matrices) times pass 0: %d pairs, worst %.7f "
          "(gate 1e-4)", cmp, worst);
    wear_off(&w);
    /* AURA_SHELLS: the shells as for the same body without an aura file, render for render (positions and colours) */
    {
        wear a, n;
        int same = 0, diff = 0;
        int oka = wear_on(&a, "sf15s", SA1_SKIN_UPGRADES_AUTO, F_BODY, F_AURA, -1, SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_NO_PLANT | SA1_SKIN_ANIM_AURA_SHELLS);
        int okn = wear_on(&n, "sf15n", SA1_SKIN_UPGRADES_AUTO, F_BODY, -1, -1, SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_NO_PLANT);
        if (oka && okn) {
            flags_on(a.id);
            flags_on(n.id);
            for (p = 0; p < 130; p++) {
                const sa1_render *ra = NULL, *rn = NULL;
                uint32_t ha, hn;
                tick(a.id, 0.0f, 0.0f, p >= 20 ? SA1_BUTTON_ACTION : 0u);
                tick(n.id, 0.0f, 0.0f, p >= 20 ? SA1_BUTTON_ACTION : 0u);
                sa1_character_render(g_ctx, a.id, 1.0f, &ra);
                ha = render_hash(ra);
                sa1_character_render(g_ctx, n.id, 1.0f, &rn);
                hn = render_hash(rn);
                same += ha == hn;
                diff += ha != hn;
            }
        }
        CHECK(oka && okn && diff == 0 && same == 130, "SF15 AURA_SHELLS: D6's shells, render for render as the same body without an aura file (%d equal, %d different)",
              same, diff);
        wear_off(&a);
        wear_off(&n);
    }
    /* each pass's noted state: the aura file's colours, pass by pass, are the shells' colours of the same body without an aura file in the same pair */
    {
        wear a, n;
        int pairs = 0, off = 0, okc;
        memset(&a, 0, sizeof a);
        memset(&n, 0, sizeof n);
        okc = wear_on(&a, "sf15c", SA1_SKIN_UPGRADES_AUTO, F_BODY, F_AURA, -1, SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_NO_PLANT) &&
              wear_on(&n, "sf15d", SA1_SKIN_UPGRADES_AUTO, F_BODY, -1, -1, SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_NO_PLANT);
        if (okc) {
            flags_on(a.id);
            flags_on(n.id);
            for (p = 0; p < 130; p++) {
                const sa1_render *r = NULL;
                sa1k_test_info ta, tn;
                uint32_t ca[16], cn[16];
                int na, nn;
                tick(a.id, 0.0f, 0.0f, p >= 20 ? SA1_BUTTON_ACTION : 0u);
                tick(n.id, 0.0f, 0.0f, p >= 20 ? SA1_BUTTON_ACTION : 0u);
                sa1_character_render(g_ctx, a.id, 1.0f, &r);
                sa1_character_render(g_ctx, n.id, 1.0f, &r);
                sa1k_test_get(a.sc, &ta);
                sa1k_test_get(n.sc, &tn);
                na = glow_colours(ta.buf, ca);
                nn = glow_colours(tn.buf, cn);
                if (na == 0 && nn == 0) {
                    continue;
                }
                pairs++;
                off += na != nn || memcmp(ca, cn, sizeof ca[0] * (size_t)na) != 0;
            }
        }
        CHECK(okc && pairs > 10 && off == 0, "SF15 the aura file in each pass's noted state: its colours are the shells' of the same body without one in %d charged pairs "
              "(%d differ)", pairs, off);
        wear_off(&a);
        wear_off(&n);
    }
}

static void test_sf16b(void)
{
    wear w;
    int p, cmp = 0, found = 0, none_bad = 0;
    double worst = 0.0;
    uint32_t copy_m = 0;
    printf("SF16b the quills on a worn file skin (Sonic as a file with his own head as the HEAD file)\n");
    if (!wear_on(&w, "sf16b", SA1_SKIN_UPGRADES_AUTO, F_BODY, F_HEAD, -1, SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_NO_PLANT | SA1_SKIN_ANIM_QUILLS)) {
        CHECK(0, "SF16b the skin worn");
        wear_off(&w);
        return;
    }
    flags_on(w.id);
    for (p = 0; p < 600; p++) {
        float sx, sy;
        uint32_t b = script(p, &sx, &sy, w.id), choice[3], np = 0, task = 0, k;
        const uint8_t *copy = NULL;
        const sa1_render *r = NULL;
        sa1_skin_frame_info fi;
        if (p == 400) {
            sa1_character_set_option(g_ctx, w.id, SA1_COPT_SKIN_ANIM, (int32_t)(SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_NO_PLANT));
        }
        tick(w.id, sx, sy, b);
        sa1_character_render(g_ctx, w.id, 1.0f, &r);
        memset(&fi, 0, sizeof fi);
        fi.struct_size = sizeof fi;
        sa1_character_skin_frame(g_ctx, w.id, &fi);
        if (p >= 400) {
            none_bad += fi.quills_found != 0u || fi.quills_moved != 0u;
            continue;
        }
        found += fi.quills_found != 0u;
        sk_parts_test_char(w.fc->pxc, choice, &copy, &np, &task);
        if (copy_m == 0u) {
            uint32_t v = 0;
            sa1g_world_rd32(sa1_character_world(g_ctx, w.id), 0x8C1C5F14u, &v);
            copy_m = v & 0x1FFFFFFFu;
        }
        if (fi.quills_found && copy != NULL) {
            sa1_capture *cap = sa1_character_capture(g_ctx, w.id);
            const sa1_cap_rec *recs = NULL;
            uint32_t n = sa1_capture_records(cap, &recs), i;
            for (i = 0; i < n; i++) {
                sa1_emit_info ei;
                if (!SA1_CAP_IS_MODEL(recs[i].kind) || (recs[i].obj & 0x1FFFFFFFu) != copy_m) {
                    continue;
                }
                memset(&ei, 0, sizeof ei);
                if (sa1_capture_model_snapshot(cap, &recs[i], &ei) && ei.snap_np == np) {
                    for (k = 0; k < 3u * np; k++) {
                        float a, s;
                        double d;
                        memcpy(&a, copy + 4u * k, 4);
                        memcpy(&s, ei.snap_pts + 4u * k, 4);
                        d = fabs((double)a - (double)s);
                        if (d > worst) {
                            worst = d;
                        }
                    }
                    cmp++;
                }
                break;
            }
        }
    }
    CHECK(found > 300 && cmp > 300 && worst < 1e-4, "SF16b with QUILLS the skin's head copy equals the world's drawn copy: %d pairs (the task found in %d), worst point %.7f "
          "units (gate 1e-4)", cmp, found, worst);
    CHECK(none_bad == 0, "SF16b without the bit: no head step read, the file's head as it is (%d pairs off)", none_bad);
    wear_off(&w);
    /* a head built otherwise (10 % behind the line) stays still with QUILLS on */
    {
        wear h;
        int moved = 0, n = 0;
        if (wear_on(&h, "sf16h", SA1_SKIN_UPGRADES_AUTO, F_BODY_HEAD10, -1, -1, SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_NO_PLANT | SA1_SKIN_ANIM_QUILLS)) {
            for (p = 0; p < 200; p++) {
                float sx, sy;
                uint32_t b = script(p, &sx, &sy, h.id);
                const sa1_render *r = NULL;
                sa1_skin_frame_info fi;
                tick(h.id, sx, sy, b);
                sa1_character_render(g_ctx, h.id, 1.0f, &r);
                memset(&fi, 0, sizeof fi);
                fi.struct_size = sizeof fi;
                if (sa1_character_skin_frame(g_ctx, h.id, &fi) == SA1_OK) {
                    n++;
                    moved += fi.quills_found != 0u || fi.quills_moved != 0u;
                }
            }
        }
        CHECK(n > 150 && moved == 0, "SF16b a head with 10 %% behind the line with QUILLS on: still in all %d pairs (%d moved)", n, moved);
        wear_off(&h);
    }
    /* no world byte changes with the bit: two worlds of the same skin in lockstep, QUILLS on and off, the whole arena compared every 100 pairs */
    {
        wear a, c;
        int okk = wear_on(&a, "sf16w1", SA1_SKIN_UPGRADES_AUTO, F_BODY, F_HEAD, -1, SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_QUILLS);
        int okc = wear_on(&c, "sf16w2", SA1_SKIN_UPGRADES_AUTO, F_BODY, F_HEAD, -1, SA1_SKIN_ANIM_GLOW);
        int compared = 0;
        uint32_t differ = 0;
        if (okk && okc) {
            flags_on(a.id);
            flags_on(c.id);
            for (p = 0; p < 600; p++) {
                float sx, sy;
                uint32_t b = script(p, &sx, &sy, a.id);
                const sa1_render *r = NULL;
                script(p, &sx, &sy, c.id);
                tick(a.id, sx, sy, b);
                tick(c.id, sx, sy, b);
                sa1_character_render(g_ctx, a.id, 1.0f, &r);
                sa1_character_render(g_ctx, c.id, 1.0f, &r);
                if ((p + 1) % 100 == 0) {
                    const uint8_t *ma = (const uint8_t *)sa1g_world_ptr(sa1_character_world(g_ctx, a.id), 0x8C000000u);
                    const uint8_t *mc = (const uint8_t *)sa1g_world_ptr(sa1_character_world(g_ctx, c.id), 0x8C000000u);
                    uint32_t k;
                    if (ma != NULL && mc != NULL) {
                        for (k = 0; k < SA1G_ARENA_SIZE; k++) {
                            differ += ma[k] != mc[k];
                        }
                        compared++;
                    }
                }
            }
        }
        CHECK(okk && okc && compared == 6 && differ == 0, "SF16b no world byte changes with QUILLS: the arenas of two worlds of the same skin (on, off) in lockstep "
              "compared at pairs 100 .. 600: %d compares, %u bytes differ", compared, (unsigned)differ);
        wear_off(&a);
        wear_off(&c);
    }
}

int main(int argc, char **argv)
{
    sa1_host h;
    sa1_load_options lo;
    sa1_coords co;
    const char *gdi = NULL;
    int i;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--part-a") == 0) {
            g_part_b = 0;
        } else {
            gdi = argv[i];
        }
    }
    if (gdi == NULL) {
        gdi = getenv("SA1_TEST_GDI");
    }
    if (gdi == NULL || !*gdi) {
        printf("usage: skinparts_test [--part-a] GDI\n");
        return 2;
    }
    sa1_host_defaults(&h);
    h.log = log_cb;
    h.log_level = SA1_LOG_INFO;
    if (sa1_init(&h, &g_ctx) != SA1_OK) {
        return 1;
    }
    memset(&co, 0, sizeof co);
    co.struct_size = sizeof co;
    sa1_coords_preset(SA1_COORDS_PRESET_SOURCE, &co);
    sa1_set_coords(g_ctx, &co);
    memset(&lo, 0, sizeof lo);
    lo.struct_size = sizeof lo;
    lo.characters = 1u << SA1_CHAR_SONIC;
    lo.flags = SA1_LOAD_DEFAULT;
    if (SA1_FAILED(sa1_load_disc(g_ctx, gdi, &lo))) {
        printf("load: %s\n", sa1_last_error(g_ctx));
        return 1;
    }
    printf("skinparts_test: libsa1 %s, %d-bit\n", sa1_version_string(), (int)(sizeof(void *) * 8));
    if (scene_flat(g_ctx) != 0 || build_files() != 0) {
        printf("setup failed\n");
        return 1;
    }
    test_load();
    test_sf16a();
    test_u6();
    if (g_part_b) {
        test_sf14();
        test_sf14bc();
        test_sf14e();
        test_sf14d();
        test_sf15();
        test_sf16b();
    } else {
        printf("  info  PART B (SF14, SF15, SF16b: a worn file skin through the library's hooks) not run: --part-a\n");
    }
    printf("DETERMINISM skinparts %08X\n", (unsigned)g_hash);
    printf("\nskinparts_test: %d checks, %d failed\n", g_ok + g_fail, g_fail);
    for (i = 0; i < F_COUNT; i++) {
        mb_file_free(&g_f[i]);
    }
    sa1_shutdown(g_ctx);
    return g_fail ? 1 : 0;
}
