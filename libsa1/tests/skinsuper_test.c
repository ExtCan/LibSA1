/*
 * skinsuper_test.c - Super Sonic on a skin from files (1.0.0-beta2's beta 1c part, lane b2-1c-super; sadc build/research/plan100b2/1c/section.md 7 "SS1-SS8",
 * docs/research/gsa1_100_skins.md 3.12, build/research/plan100s2/super/section.md 5). No mod's file: every model a test wears is built here
 * (tests/mdlfile_build.c) from Sonic's own Dreamcast models read out of a world's memory at run time (the disc the test is handed), in memory only, never written.
 *
 *   py -3.12 tests/build_skinsuper.py --run --gdi GDI [--target windows]
 *
 * SS0 the load's table: the nodes where the disc's Super tree turns from Sonic's body, which no row keys (the head and the face), the arms (keyed).
 * SS1 roles: two bodies with heads 20 degrees apart (the higher SUPER_BODY by measure, its tree kept, the skin Super capable); 5 degrees (by order); three bodies
 *     (BODY, SUPER_BODY, OTHER); two equal balls (BALL, SUPER_BALL by order); one body (never SUPER_BODY, not Super capable).
 * SS6 refusals: SKIN | SUPER_CAPABLE with a disc skin, without SA1_SUPER_GENERAL, kind 8, SA1_CREATE_STAGE_TASKS, SA1_CREATE_QUESTION (SA1_ERR_INVALID_ARGUMENT
 *     with its reason); a file skin without a SUPER_BODY: SA1_ERR_UNSUPPORTED (the owner's answer 39); the General world with a Super body: SA1_OK.
 * SS3 the world: a General world wearing "Sonic as a Super file" against two plain General worlds over 600 pairs (run, jump, the order in a jump, Super stand
 *     and moves with the Super poses on and off, a spin dash, the order back, the drain at 0 rings, the order again): every byte of the arena, of segment 0x18's
 *     world part and of the collision segments equal where the two controls agree, at pairs 100, 200, ... 600; states and events equal.
 * SS2 the pose (the same run): in every steady Super pair whose motion keys no limb position and no scale, each vertex of the SUPER_BODY within 1e-4 of Sonic's
 *     body posed by the drawn motion (the General Super pose 130-134 with the poses on, Sonic's own row with them off), the head within 1e-3 degrees; rule A
 *     (the Super tree's drawn matrices as they are, a test switch) off by 173 degrees.
 * SS4 60 Hz (the same run): at both switches each in-between frame holds one figure's parts (nothing of the BODY's in a Super pair's buffer, nothing of the
 *     SUPER_BODY's in a plain one), no NaN at any frame.
 * SS5 what a Super pair draws: a SUPER_BODY without a SUPER_BALL lets the game's Super ball pass (its draws name SUPERSONIC); no upgrade piece in a Super pair;
 *     no SA1_DRAW_SKIN_TRAIL in a Super pair (one in a plain charge); the shells gold with SA1_SUPOPT_LSD_GOLD (the capture's T2 on every corner of the plain
 *     Super charge's shells), and the skin's super_glow colour while Super with a skin that gives one (the owner's answer 52).
 * SS8 the hover (the same run): in the General Super stand the skin's lowest point within 0.05 of the drawn Super body's own once settled, never pulled to
 *     the floor (also with PLANT_FLOOR); with the poses off and PLANT_FLOOR Sonic's on-feet rows keep the floor rule; the switch is D9's change of tree.
 * SS7 runs by name: tests/build_super.py --target windows --run and tests/build_skin.py (S-GOLD), not here.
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
#include "sa1_skin_super.h"

#include "mdlfile_build.c"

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

static int g_quiet;
static const char *g_log_want;
static int g_log_hits;
static char g_log_last[256];
static void log_cb(void *user, int32_t level, const char *msg)
{
    (void)user;
    if (g_log_want != NULL && strstr(msg, g_log_want) != NULL) {
        g_log_hits++;
        snprintf(g_log_last, sizeof g_log_last, "%s", msg);
    }
    if (level >= SA1_LOG_WARN && !g_quiet) {
        printf("    [libsa1] %s\n", msg);
    }
    if (level == SA1_LOG_INFO && getenv("SKINSUPER_VERBOSE") != NULL) {
        printf("    [libsa1 info] %s\n", msg);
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

static void hmix_u(uint32_t v)
{
    hmix(&v, sizeof v);
}

/* ---- the scene (tests/skinfile_test.c's) ----------------------------------------------------------------------------------------------------------- */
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

/* ---- Sonic's own models, read out of a world's memory, rebuilt as .sa1mdl files (tests/skinfile_test.c's builder, in memory only) -------------------- */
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
            break;
        }
    }
}

typedef void (*gm_edit_fn)(gm *m, int arg);

static int gm_build_edit(const gw *g, uint32_t addr, gm_edit_fn fn, int arg, mb_file *out)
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
    r = mb_build(&m->fig, out);
    gm_free(m);
    free(m);
    return r;
}

/* the head turned up by arg BAMS about node 22 (a Super head that rises more) */
static void ed_head(gm *m, int arg)
{
    if (m->fig.num_nodes > 22u) {
        m->nodes[22].ang[2] += arg;
    }
}

static sa1_status create_plain(sa1_character_id *id)
{
    sa1_character_desc d;
    memset(&d, 0, sizeof d);
    d.struct_size = sizeof d;
    d.kind = SA1_CHAR_SONIC;
    d.flags = SA1_CREATE_WORLD;
    d.position[2] = 40.0f;
    *id = 0;
    return sa1_character_create_ex(g_ctx, &d, id);
}

static int build_edit(uint32_t addr, gm_edit_fn fn, int arg, mb_file *out)
{
    sa1_character_id id = 0;
    gw g;
    int r;
    if (create_plain(&id) != SA1_OK) {
        return -1;
    }
    g.w = sa1_character_world(g_ctx, id);
    r = gm_build_edit(&g, addr | 0x80000000u, fn, arg, out);
    sa1_character_destroy(g_ctx, id);
    return r;
}

/* ---- a file skin's description --------------------------------------------------------------------------------------------------------------------- */
typedef struct fskin {
    sa1_skin_desc d;
    sa1_skin_file_desc fd;
    sa1_skin_file files[SA1_SKIN_FILE_MAX_FILES];
    mb_file mf[SA1_SKIN_FILE_MAX_FILES];
    char id[64];
} fskin;

static void fs_init(fskin *s, const char *id)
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
    s->fd.upgrades = SA1_SKIN_UPGRADES_AUTO;
    s->fd.missing = SA1_SKIN_MISSING_CHECKER;
}

static void fs_add(fskin *s, const char *name, const mb_file *f)
{
    uint32_t k = s->fd.num_files++;
    s->mf[k] = *f;
    s->files[k].role = SA1_SKIN_ROLE_AUTO;
    s->files[k].bytes = s->mf[k].data;
    s->files[k].size = s->mf[k].size;
    s->files[k].name = name;
}

static void fs_free(fskin *s)
{
    uint32_t k;
    for (k = 0; k < s->fd.num_files; k++) {
        mb_file_free(&s->mf[k]);
    }
    s->fd.num_files = 0;
}

static mb_file mf_copy(const mb_file *f)
{
    mb_file c;
    memset(&c, 0, sizeof c);
    c.data = (uint8_t *)malloc(f->size);
    memcpy(c.data, f->data, f->size);
    c.size = f->size;
    return c;
}

static mb_file g_body, g_ball;
static int g_have_files;

static int build_files(void)
{
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    int r = build_edit(cs->main_object_addr, NULL, 0, &g_body);
    r |= build_edit(cs->actions[32].object_addr, NULL, 0, &g_ball);
    g_have_files = r == 0;
    return r;
}

/* "Sonic as a Super file": his body and ball, then the same two again (the second body SUPER_BODY and the second ball SUPER_BALL by the sorted order) */
static void fs_sonic_super(fskin *s, const char *id, int with_sball)
{
    mb_file a = mf_copy(&g_body), b = mf_copy(&g_ball), c = mf_copy(&g_body);
    fs_init(s, id);
    fs_add(s, "models/a_body.sa1mdl", &a);
    fs_add(s, "models/b_ball.sa1mdl", &b);
    fs_add(s, "models/c_super.sa1mdl", &c);
    if (with_sball) {
        mb_file d = mf_copy(&g_ball);
        fs_add(s, "models/d_sball.sa1mdl", &d);
    }
}

/* ---- a General world (G-SA1's own transforming Sonic's: SA1_CREATE_SUPER_CAPABLE, SA1_CREATE_SUPER with SA1_SUPER_GENERAL) -------------------------- */
static sa1_status create_gen(const sa1_skin_desc *skin, int32_t kind, uint32_t flags_extra, uint32_t sflags, int32_t rings, sa1_character_id *id)
{
    sa1_character_desc d;
    memset(&d, 0, sizeof d);
    d.struct_size = sizeof d;
    d.kind = kind;
    d.flags = SA1_CREATE_WORLD | SA1_CREATE_SUPER_CAPABLE | SA1_CREATE_SUPER | SA1_CREATE_START_RINGS | (skin != NULL ? SA1_CREATE_SKIN : 0u) | flags_extra;
    d.super_flags = sflags;
    d.start_rings = rings;
    d.position[2] = 40.0f;
    d.skin = skin;
    *id = 0;
    return sa1_character_create_ex(g_ctx, &d, id);
}

static void flags_on(sa1_character_id id)
{
    static const uint32_t fl[2] = { 0x8Du, 0x8Eu };     /* the Light Speed Shoes, the Crystal Ring (skinfile_test's) */
    struct sa1g_world *w = sa1_character_world(g_ctx, id);
    int k;
    for (k = 0; k < 2; k++) {
        uint32_t a = 0x8C799920u + fl[k], word = a & ~3u, v = 0, sh = 8u * (a & 3u);
        sa1g_world_rd32(w, word, &v);
        v = (v & ~(0xFFu << sh)) | (1u << sh);
        sa1g_world_wr32(w, word, v);
    }
}

static sa1_status tick_in(sa1_character_id id, float sx, float sy, uint32_t buttons)
{
    sa1_input in;
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.stick_x = sx;
    in.stick_y = sy;
    in.buttons = buttons;
    return sa1_character_tick(g_ctx, id, &in, 1.0f / 30.0f, NULL, NULL);
}

/* ---- small maths ----------------------------------------------------------------------------------------------------------------------------------- */
static void m_mul(const double a[12], const double b[12], double o[12])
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

static void m_inv(const double m[12], double o[12])
{
    double a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], i = m[10];
    double A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g, det = a * A + b * B + c * C, r[9];
    int k;
    if (!(fabs(det) > 1e-300)) {
        memset(o, 0, 12 * sizeof(double));
        o[0] = o[5] = o[10] = 1.0;
        return;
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
}

static double ang_between(const double *a, const double *b)   /* 3x4 turns (scales divided out), degrees */
{
    double ra[9], rb[9], tr = 0.0, c;
    int i, j;
    for (i = 0; i < 3; i++) {
        double la = 0.0, lb = 0.0;
        for (j = 0; j < 3; j++) {
            la += a[4 * j + i] * a[4 * j + i];
            lb += b[4 * j + i] * b[4 * j + i];
        }
        la = sqrt(la);
        lb = sqrt(lb);
        for (j = 0; j < 3; j++) {
            ra[3 * j + i] = la > 0.0 ? a[4 * j + i] / la : 0.0;
            rb[3 * j + i] = lb > 0.0 ? b[4 * j + i] / lb : 0.0;
        }
    }
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            tr += ra[3 * i + j] * rb[3 * i + j];
        }
    }
    c = 0.5 * (tr - 1.0);
    c = c > 1.0 ? 1.0 : (c < -1.0 ? -1.0 : c);
    return acos(c) * 180.0 / 3.14159265358979323846;
}

static int32_t archive_named(const char *name)
{
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    uint32_t k;
    for (k = 0; k < cs->num_archives; k++) {
        if (strcmp(cs->archives[k].name, name) == 0) {
            return (int32_t)k;
        }
    }
    return -1;
}

/* ---- SS0, SS1: the load's table, the roles --------------------------------------------------------------------------------------------------------- */
static sa1_skin_report *g_rep;

static void test_ss0_ss1(void)
{
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    fskin s;
    sa1_status st;
    const sk_file *f;
    uint8_t differs[SK_SUPER_NODES], keyed[SK_SUPER_NODES];
    float deg[SK_SUPER_NODES];
    uint32_t n, i, never = 0, arms = 0, bad_never = 0;
    double head_deg = 0.0;
    printf("SS0 the load's table of \"Sonic as a Super file\"; SS1 roles\n");
    fs_sonic_super(&s, "ss0", 1);
    memset(g_rep, 0, sizeof *g_rep);
    g_rep->struct_size = sizeof *g_rep;
    st = sa1_skin_preload(g_ctx, &s.d, g_rep);
    f = sa1k_test_file_of(g_ctx, s.id);
    CHECK(st == SA1_OK && f != NULL && g_rep->file[2].role == SA1_SKIN_ROLE_SUPER_BODY && g_rep->file[3].role == SA1_SKIN_ROLE_SUPER_BALL &&
          f->have_xtree[SK_XT_SUPER_BODY] && f->have_xtree[SK_XT_SUPER_BALL] && sk_super_capable(f),
          "SS1 Sonic's body twice and his ball twice: the second body SUPER_BODY (told %u), the second ball SUPER_BALL (told %u), both trees kept (%d %d), Super "
          "capable %d: %s", (unsigned)g_rep->file[2].told, (unsigned)g_rep->file[3].told, f != NULL ? (int)f->have_xtree[SK_XT_SUPER_BODY] : -1,
          f != NULL ? (int)f->have_xtree[SK_XT_SUPER_BALL] : -1, f != NULL ? sk_super_capable(f) : -1, sa1_status_string(st));
    n = sk_super_test_load(f, differs, deg, keyed, SK_SUPER_NODES);
    for (i = 0; i < n; i++) {
        if (differs[i]) {
            printf("  info  SS0 node %u: the Super local rest turns %.2f degrees from Sonic's; %s\n", (unsigned)i, (double)deg[i],
                   keyed[i] ? "keyed by a row" : "never keyed");
        }
        if (differs[i] && !keyed[i]) {
            never++;
            bad_never += i != 22u && i != 23u;
            if (i == 22u) {
                head_deg = deg[i];
            }
        }
        arms += differs[i] && keyed[i] && ((i >= 25u && i <= 27u) || (i >= 36u && i <= 38u));
    }
    CHECK(n == 73u && never == 2u && bad_never == 0u && fabs(head_deg - 173.2) < 0.2 && arms >= 4u,
          "SS0 the disc's Super tree against Sonic's body (%u nodes): never keyed and turned: %u nodes, all of them the head 22 and the face 23 (others %u), the "
          "head by %.2f degrees (super section 5.1: 173.2); the keyed arms 25-27 / 36-38 that differ: %u", (unsigned)n, (unsigned)never, (unsigned)bad_never,
          head_deg, (unsigned)arms);
    hmix_u(n);
    hmix_u(never);
    sa1_skin_release(g_ctx, s.id);
    fs_free(&s);
    /* SS1: heads 20 degrees apart (measure), 5 (order), three bodies, one body */
    {
        mb_file b0, b20, b5, b40;
        int r = build_edit(cs->main_object_addr, NULL, 0, &b0) | build_edit(cs->main_object_addr, ed_head, 3641, &b20) |
                build_edit(cs->main_object_addr, ed_head, 910, &b5) | build_edit(cs->main_object_addr, ed_head, 7282, &b40);
        fskin t;
        double e0, e1;
        if (r != 0) {
            CHECK(0, "SS1 the built bodies");
            return;
        }
        fs_init(&t, "ss1a");
        fs_add(&t, "models/a.sa1mdl", &b20);
        fs_add(&t, "models/b.sa1mdl", &b0);
        st = sa1_skin_preload(g_ctx, &t.d, g_rep);
        f = sa1k_test_file_of(g_ctx, t.id);
        e0 = g_rep->file[0].head_rise;
        e1 = g_rep->file[1].head_rise;
        CHECK(st == SA1_OK && g_rep->file[0].role == (e0 > e1 ? SA1_SKIN_ROLE_SUPER_BODY : SA1_SKIN_ROLE_BODY) &&
              g_rep->file[1].role == (e0 > e1 ? SA1_SKIN_ROLE_BODY : SA1_SKIN_ROLE_SUPER_BODY) && g_rep->file[0].told == SA1_SKIN_TOLD_MEASURE &&
              fabs(e0 - e1) >= 10.0 && f != NULL && f->have_xtree[SK_XT_SUPER_BODY] && sk_super_capable(f),
              "SS1 heads 20 degrees apart (head rises %.1f and %.1f): the higher SUPER_BODY by measure (told %u), its tree kept, Super capable %d", e0, e1,
              (unsigned)g_rep->file[0].told, f != NULL ? sk_super_capable(f) : -1);
        sa1_skin_release(g_ctx, t.id);
        t.fd.num_files = 0;     /* (the files stay for the next skins: freed at the end) */
        fs_init(&t, "ss1b");
        fs_add(&t, "models/a.sa1mdl", &b5);
        fs_add(&t, "models/b.sa1mdl", &b0);
        st = sa1_skin_check(g_ctx, &t.d, g_rep);
        CHECK(st == SA1_OK && g_rep->file[0].role == SA1_SKIN_ROLE_BODY && g_rep->file[1].role == SA1_SKIN_ROLE_SUPER_BODY &&
              g_rep->file[1].told == SA1_SKIN_TOLD_ORDER, "SS1 heads 5 degrees apart (%.1f, %.1f): the measure cannot tell, by the sorted order (told %u)",
              (double)g_rep->file[0].head_rise, (double)g_rep->file[1].head_rise, (unsigned)g_rep->file[1].told);
        fs_init(&t, "ss1c");
        fs_add(&t, "models/a.sa1mdl", &b20);
        fs_add(&t, "models/b.sa1mdl", &b0);
        fs_add(&t, "models/c.sa1mdl", &b40);
        st = sa1_skin_check(g_ctx, &t.d, g_rep);
        {
            /* by the measured rises (the direction of ed_head's turn is the measure's, not assumed): the lowest BODY, the highest SUPER_BODY, the middle OTHER */
            double h[3];
            uint32_t lo = 0, hi = 0, k;
            for (k = 0; k < 3u; k++) {
                h[k] = g_rep->file[k].head_rise;
                lo = h[k] < h[lo] ? k : lo;
                hi = h[k] > h[hi] ? k : hi;
            }
            CHECK(st == SA1_OK && lo != hi && g_rep->file[lo].role == SA1_SKIN_ROLE_BODY && g_rep->file[hi].role == SA1_SKIN_ROLE_SUPER_BODY &&
                  g_rep->file[3u - lo - hi].role == SA1_SKIN_ROLE_OTHER,
                  "SS1 three bodies (heads 0, 20, 40 degrees apart; rises %.1f %.1f %.1f): the lowest BODY, the highest SUPER_BODY, the third OTHER: roles %u %u %u",
                  h[0], h[1], h[2], (unsigned)g_rep->file[0].role, (unsigned)g_rep->file[1].role, (unsigned)g_rep->file[2].role);
        }
        fs_init(&t, "ss1d");
        fs_add(&t, "models/b.sa1mdl", &b0);
        st = sa1_skin_preload(g_ctx, &t.d, g_rep);
        f = sa1k_test_file_of(g_ctx, t.id);
        CHECK(st == SA1_OK && g_rep->file[0].role == SA1_SKIN_ROLE_BODY && f != NULL && !f->have_xtree[SK_XT_SUPER_BODY] && !sk_super_capable(f),
              "SS1 one body: BODY, never SUPER_BODY; no Super tree kept, not Super capable (%d)", f != NULL ? sk_super_capable(f) : -1);
        sa1_skin_release(g_ctx, t.id);
        mb_file_free(&b0);
        mb_file_free(&b20);
        mb_file_free(&b5);
        mb_file_free(&b40);
    }
    {
        fskin t;
        mb_file a = mf_copy(&g_body), b = mf_copy(&g_ball), c = mf_copy(&g_ball);
        fs_init(&t, "ss1e");
        fs_add(&t, "models/a.sa1mdl", &a);
        fs_add(&t, "models/b.sa1mdl", &b);
        fs_add(&t, "models/c.sa1mdl", &c);
        st = sa1_skin_check(g_ctx, &t.d, g_rep);
        CHECK(st == SA1_OK && g_rep->file[1].role == SA1_SKIN_ROLE_BALL && g_rep->file[2].role == SA1_SKIN_ROLE_SUPER_BALL && g_rep->file[2].told == SA1_SKIN_TOLD_ORDER,
              "SS1 two equal balls: BALL, then SUPER_BALL by the sorted order (told %u)", (unsigned)g_rep->file[2].told);
        fs_free(&t);
    }
}

/* ---- SS6: the refusals (the create rule of sa1_character.c, the owner's answer 39) ----------------------------------------------------------------- */
static void test_ss6(void)
{
    fskin s, nb;
    sa1_skin_desc disc;
    sa1_character_id id = 0;
    sa1_status st;
    printf("SS6 the create rule\n");
    fs_sonic_super(&s, "ss6", 1);
    memset(&disc, 0, sizeof disc);
    disc.struct_size = sizeof disc;     /* a disc skin: no file (Metal's and Mecha's kind) */
    disc.id = "ss6disc";
    st = create_gen(&disc, SA1_CHAR_SONIC, 0u, SA1_SUPER_GENERAL, 50, &id);
    CHECK(st == SA1_ERR_INVALID_ARGUMENT && strstr(sa1_last_error(g_ctx), "skin of the disc") != NULL, "SS6 a disc skin with SUPER_CAPABLE: %s \"%s\"",
          sa1_status_string(st), sa1_last_error(g_ctx));
    st = create_gen(&s.d, SA1_CHAR_SONIC, 0u, 0u, 50, &id);
    CHECK(st == SA1_ERR_INVALID_ARGUMENT && strstr(sa1_last_error(g_ctx), "General form") != NULL, "SS6 without SA1_SUPER_GENERAL: %s \"%s\"", sa1_status_string(st),
          sa1_last_error(g_ctx));
    {
        sa1_character_desc d;
        memset(&d, 0, sizeof d);
        d.struct_size = sizeof d;
        d.kind = SA1_CHAR_SONIC;
        d.flags = SA1_CREATE_WORLD | SA1_CREATE_SUPER_CAPABLE | SA1_CREATE_SKIN;    /* SUPER_CAPABLE without SA1_CREATE_SUPER */
        d.skin = &s.d;
        st = sa1_character_create_ex(g_ctx, &d, &id);
        CHECK(st == SA1_ERR_INVALID_ARGUMENT && strstr(sa1_last_error(g_ctx), "General form") != NULL, "SS6 SUPER_CAPABLE without SA1_CREATE_SUPER: %s \"%s\"",
              sa1_status_string(st), sa1_last_error(g_ctx));
    }
    st = create_gen(&s.d, SA1_CHAR_SUPER_SONIC, 0u, SA1_SUPER_GENERAL, 50, &id);
    CHECK(st == SA1_ERR_INVALID_ARGUMENT && strstr(sa1_last_error(g_ctx), "only kind 0") != NULL, "SS6 kind 8: %s \"%s\"", sa1_status_string(st),
          sa1_last_error(g_ctx));
    st = create_gen(&s.d, SA1_CHAR_SONIC, SA1_CREATE_STAGE_TASKS, SA1_SUPER_GENERAL, 50, &id);
    CHECK(st == SA1_ERR_INVALID_ARGUMENT && strstr(sa1_last_error(g_ctx), "STAGE_TASKS") != NULL, "SS6 SA1_CREATE_STAGE_TASKS: %s \"%s\"", sa1_status_string(st),
          sa1_last_error(g_ctx));
    st = create_gen(&s.d, SA1_CHAR_SONIC, SA1_CREATE_QUESTION, SA1_SUPER_GENERAL, 50, &id);
    CHECK(st == SA1_ERR_INVALID_ARGUMENT, "SS6 SA1_CREATE_QUESTION: %s \"%s\"", sa1_status_string(st), sa1_last_error(g_ctx));
    /* the owner's answer 39: a file skin without a Super Sonic body */
    {
        mb_file a = mf_copy(&g_body), b = mf_copy(&g_ball);
        fs_init(&nb, "ss6nobody");
        fs_add(&nb, "models/a_body.sa1mdl", &a);
        fs_add(&nb, "models/b_ball.sa1mdl", &b);
    }
    st = create_gen(&nb.d, SA1_CHAR_SONIC, 0u, SA1_SUPER_GENERAL, 50, &id);
    CHECK(st == SA1_ERR_UNSUPPORTED && strstr(sa1_last_error(g_ctx), "skin ss6nobody has no Super Sonic body file: it does not turn Super") != NULL,
          "SS6 a skin from files without a Super Sonic body: %s \"%s\" (the owner's answer 39)", sa1_status_string(st), sa1_last_error(g_ctx));
    {
        sa1_character_id ok = 0;
        st = create_gen(&s.d, SA1_CHAR_SONIC, 0u, SA1_SUPER_GENERAL, 50, &ok);
        CHECK(st == SA1_OK && ok != 0, "SS6 the same skin with a Super Sonic body, the General form: %s %s", sa1_status_string(st),
              st == SA1_OK ? "" : sa1_last_error(g_ctx));
        if (ok != 0) {
            sa1_character_destroy(g_ctx, ok);
        }
        st = create_gen(NULL, SA1_CHAR_SONIC, 0u, SA1_SUPER_GENERAL, 50, &ok);
        CHECK(st == SA1_OK, "SS6 the plain General world (no skin) as before: %s", sa1_status_string(st));
        if (ok != 0) {
            sa1_character_destroy(g_ctx, ok);
        }
    }
    sa1_skin_release(g_ctx, nb.id);
    sa1_skin_release(g_ctx, s.id);
    fs_free(&nb);
    fs_free(&s);
}

/* ---- the run of SS2, SS3, SS4, SS8 (600 pairs) ----------------------------------------------------------------------------------------------------- */
#define RUN_PAIRS 600
/* the script: run, jump, the order in a jump, Super stand and moves with the Super poses on and off, a spin dash, the order back, the drain at 0 rings,
   the order again (start: 12 rings; the drain takes one every 30 pairs) */
static void script(int p, float *sx, float *sy, uint32_t *b, int *order, int *anims, int *rings)
{
    *sx = 0.0f;
    *sy = 0.0f;
    *b = 0u;
    *order = 0;
    *anims = -1;
    *rings = 0;
    if (p >= 20 && p < 26) {
        *b |= SA1_BUTTON_JUMP;
    }
    if (p == 23) {
        *order = SA1_ORDER_SUPER;           /* in the jump, as G-SA1 turns him */
    }
    if (p >= 130 && p < 200) {
        *sy = p < 160 ? (float)(p - 130) / 30.0f : 1.0f;
    }
    if (p >= 200 && p < 206) {
        *sy = 1.0f;
        *b |= SA1_BUTTON_JUMP;
    }
    if (p >= 206 && p < 215) {
        *sy = 0.5f;
    }
    if (p == 240) {
        *anims = 0;                         /* the Super poses off: Sonic's own rows on the Super body (GT) */
    }
    if (p >= 262 && p < 280) {
        *sy = 0.4f;
    }
    if (p == 280) {
        *anims = 1;
    }
    if (p >= 288 && p < 302) {
        *b |= SA1_BUTTON_ACTION;            /* a spin dash from a stand */
    }
    if (p >= 310 && p < 314) {
        *b |= SA1_BUTTON_JUMP;              /* out of the roll (it keeps rolling on the flat floor) */
    }
    if (p == 320) {
        *order = SA1_ORDER_NORMAL;
    }
    if (p >= 330 && p < 350) {
        *sy = 1.0f;
    }
    if (p == 365) {
        *order = SA1_ORDER_SUPER;           /* standing; the rings left run out (the drain's revert) */
    }
    if (p == 440) {
        *rings = 5;
    }
    if (p == 450) {
        *order = SA1_ORDER_SUPER;           /* the order again */
    }
    if (p >= 470 && p < 530) {
        *sy = 0.8f;
        *sx = 0.3f * (float)sin(0.08 * (double)p);
    }
    if (p >= 545 && p < 551) {
        *b |= SA1_BUTTON_JUMP;
    }
}

typedef struct runw {
    sa1_character_id id;
    sa1_state_ex *s;
    sa1_event *e;
    uint32_t ne, cap;
    int skin;
} runw;

static void run_poll(runw *w)
{
    sa1_event ev[64];
    uint32_t n, i;
    do {
        n = 0;
        sa1_poll_events(g_ctx, ev, 64, &n);
        for (i = 0; i < n; i++) {
            if (w->ne == w->cap) {
                w->cap = w->cap ? 2u * w->cap : 4096u;
                w->e = (sa1_event *)realloc(w->e, (size_t)w->cap * sizeof *w->e);
            }
            ev[i].character = 0;
            w->e[w->ne++] = ev[i];
        }
    } while (n == 64);
}

/* the figure a pair's buffer holds: bit 1 a part of the plain trees (BODY, CURLED, BALL, HEAD), bit 2 of the Super trees (SUPER_BODY, SUPER_BALL) */
static uint32_t buf_figure(const sk_file *f, const sa1_meshbuf *b)
{
    uint32_t k, t, i, fig = 0;
    if (b == NULL || b->node_model == NULL) {
        return 0;
    }
    for (k = 0; k < b->nn; k++) {
        uint32_t m = b->node_model[k] & 0x1FFFFFFFu;
        if (m < f->base || m - f->base >= f->block_size) {
            continue;
        }
        for (t = 0; t < SK_TREES; t++) {
            for (i = 0; f->have_tree[t] && i < f->tree[t].num_nodes; i++) {
                if (f->tree[t].nodes[i].model != 0u && (f->tree[t].nodes[i].model & 0x1FFFFFFFu) == m) {
                    fig |= 1u;
                }
            }
        }
        for (t = 0; t < 2u; t++) {      /* SK_XT_SUPER_BODY, SK_XT_SUPER_BALL */
            for (i = 0; f->have_xtree[t] && i < f->xtree[t].num_nodes; i++) {
                if (f->xtree[t].nodes[i].model != 0u && (f->xtree[t].nodes[i].model & 0x1FFFFFFFu) == m) {
                    fig |= 2u;
                }
            }
        }
    }
    return fig;
}

static int render_finite(const sa1_render *r)
{
    uint32_t i;
    if (r == NULL) {
        return 0;
    }
    for (i = 0; r->positions != NULL && i < 9u * r->num_triangles; i++) {
        if (!isfinite(r->positions[i])) {
            return 0;
        }
    }
    return 1;
}

static uint32_t render_skin_tris(const sa1_render *r, uint32_t arch)
{
    uint32_t i, n = 0;
    for (i = 0; r != NULL && r->draws != NULL && i < r->num_draws; i++) {
        if (r->draws[i].prim == SA1_PRIM_TRIANGLES && r->draws[i].archive == (int32_t)arch) {
            n += r->draws[i].count;
        }
    }
    return n;
}

/* the lowest point of the last SUPER_BODY pose along y (SA1 space; a flat floor at 0) */
static double super_low(const sk_file *f, const sk_fchar *fc)
{
    static double D[SK_FILE_NODES_MAX][12];
    const sk_tree *t = &f->xtree[SK_XT_SUPER_BODY];
    uint32_t n = sk_super_test_pose(fc, D, SK_FILE_NODES_MAX), p, q;
    double lo = 1e30;
    for (p = 0; n != 0u && p < t->num_parts; p++) {
        const double *m = D[t->part_node[p]];
        for (q = 0; q < t->part_np[p]; q++) {
            const uint8_t *x = t->part_pts[p] + 12u * q;
            double y = m[4] * sa1_rdf32(x) + m[5] * sa1_rdf32(x + 4) + m[6] * sa1_rdf32(x + 8) + m[7];
            if (y < lo) {
                lo = y;
            }
        }
    }
    return lo;
}

/* a motion that keys a limb's position (nodes past the root) or any scale: the file keeps its own lengths there (SF2's rule) */
static int motion_keys_lengths(const sa1_charset *cs, int32_t motion)
{
    const sa1_motion *mo;
    uint32_t q;
    if (motion < 0 || (uint32_t)motion >= cs->motions.count) {
        return 1;
    }
    mo = &SA1_VEC(cs->motions, sa1_motion)[motion];
    for (q = 0; q < mo->num_nodes; q++) {
        if ((q >= 1u && mo->nodes[q].num_pos != 0u) || mo->nodes[q].num_scl != 0u) {
            return 1;
        }
    }
    return 0;
}

typedef struct ss2_acc {
    int n_ga, n_row, keyed, links, swaps_ok, over;
    double worst_ga, worst_row, head_ga, head_row, exact, nf, over_err, over_bound;
    int worst_row_row, worst_ga_row;
} ss2_acc;

/* SS2: one steady SUPER_BODY pair against Sonic's body posed by the drawn motion (its own evaluation), relative to the torso */
static void ss2_pair(const sk_file *f, const sk_fchar *fc, const sk_super_test_info *ti, const sa1k_test_info *tab, sa1_instance *inst, ss2_acc *a, int rule_a,
                     double *head_out, double *nf_out)
{
    static double D[SK_FILE_NODES_MAX][12], E[SK_SUPER_NODES][12];
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    const sk_tree *t = &f->xtree[SK_XT_SUPER_BODY];
    int32_t row = ti->row, motion;
    uint32_t sa, n, p, q, k;
    double di[12], ei[12], wi[12], worst = 0.0, head, nf = 0.0, exact = 0.0, reach = 0.0;
    int ga;
    if (row < 0 || (uint32_t)row >= cs->num_actions || cs->actions[row].status != SA1_ACTION_OK) {
        return;
    }
    sa = sa1w_super_anims_row((uint32_t)row);
    ga = rule_a ? (sa != 0u) : ti->eval_kind == SK_SUPER_EVAL_GA;
    if (!rule_a && ti->eval_kind == SK_SUPER_EVAL_NONE) {
        a->links++;
        return;
    }
    motion = ga ? cs->actions[sa].motion : cs->actions[row].motion;
    if (motion_keys_lengths(cs, motion)) {
        a->keyed++;
        return;
    }
    n = sk_super_test_pose(fc, D, SK_FILE_NODES_MAX);
    if (n < 73u || sa1_pose_evaluate(g_ctx, cs, inst, f->bt[SK_BT_BODY].obj, motion, ti->frame, SA1_POSE_MODEL_SPACE | SA1_POSE_NO_WELD) != SA1_OK) {
        return;
    }
    for (p = 0; p < 73u; p++) {
        for (k = 0; k < 12u; k++) {
            E[p][k] = (double)inst->node_mtx[12u * p + k];
        }
    }
    m_inv(D[10], di);
    m_inv(E[10], ei);
    /* the world's own table (W_DS): every drawn node outside the set keeps its drawn turn exactly (exact); the noise floor nf of Sonic's CPU evaluation against
       the game's own draw of the same keys, torso-relative, over the drawn keyed nodes outside the set (the reference E carries it) */
    if (tab != NULL && tab->have[10]) {
        m_inv(tab->mtx[10], wi);
        for (p = 0; p < 73u; p++) {
            double wr[12], er[12], g;
            if (!tab->have[p] || ti->swap[p]) {
                continue;
            }
            g = ang_between(D[p], tab->mtx[p]);
            exact = g > exact ? g : exact;
            if (p == 10u) {
                continue;
            }
            m_mul(wi, tab->mtx[p], wr);
            m_mul(ei, E[p], er);
            g = ang_between(wr, er);
            nf = g > nf ? g : nf;
        }
    }
    for (p = 0; p < t->num_parts; p++) {
        uint32_t nd = t->part_node[p];
        double dr[12], er[12];
        if (nd >= 73u) {
            continue;
        }
        m_mul(di, D[nd], dr);
        m_mul(ei, E[nd], er);
        for (q = 0; q < t->part_np[p]; q++) {
            const uint8_t *x = t->part_pts[p] + 12u * q;
            double px = sa1_rdf32(x), py = sa1_rdf32(x + 4), pz = sa1_rdf32(x + 8), e2 = 0.0;
            int c;
            for (c = 0; c < 3; c++) {
                double u = dr[4 * c] * px + dr[4 * c + 1] * py + dr[4 * c + 2] * pz + dr[4 * c + 3];
                double v = er[4 * c] * px + er[4 * c + 1] * py + er[4 * c + 2] * pz + er[4 * c + 3];
                e2 += (u - v) * (u - v);
            }
            if (sqrt(e2) > worst) {
                worst = sqrt(e2);
            }
            {
                double r2 = 0.0;
                for (c = 0; c < 3; c++) {
                    double v = er[4 * c] * px + er[4 * c + 1] * py + er[4 * c + 2] * pz + er[4 * c + 3];
                    r2 += v * v;
                }
                reach = sqrt(r2) > reach ? sqrt(r2) : reach;
            }
        }
    }
    {
        double dr[12], er[12];
        m_mul(di, D[22], dr);
        m_mul(ei, E[22], er);
        head = ang_between(dr, er);
    }
    if (head_out != NULL) {
        *head_out = head;
    }
    if (nf_out != NULL) {
        *nf_out = nf;
    }
    if (rule_a) {
        return;
    }
    a->swaps_ok += ti->swap[22] && ti->swap[23];
    a->exact = exact > a->exact ? exact : a->exact;
    a->nf = nf > a->nf ? nf : a->nf;
    /* the gates: the head within the noise floor (+1e-4 degrees) of Sonic's posed head; each vertex within 1e-4 + 2 nf (radians) x its reach from the torso */
    {
        double bound = 1e-4 + 2.0 * nf * 3.14159265358979323846 / 180.0 * reach;
        if (worst > bound || head > nf + 1e-4) {
            a->over++;
            if (worst - bound > a->over_err - a->over_bound) {
                a->over_err = worst;
                a->over_bound = bound;
            }
        }
    }
    if (ga) {
        a->n_ga++;
        if (worst > a->worst_ga) {
            a->worst_ga = worst;
            a->worst_ga_row = row;
        }
        if (head > a->head_ga) {
            a->head_ga = head;
        }
    } else {
        a->n_row++;
        if (worst > a->worst_row) {
            a->worst_row = worst;
            a->worst_row_row = row;
        }
        if (head > a->head_row) {
            a->head_row = head;
        }
    }
}

static int bytes_masked(const uint8_t *a, const uint8_t *b, const uint8_t *c, size_t n, uint32_t *ctl, uint32_t *other, uint32_t base)
{
    size_t i;
    for (i = 0; i < n; i++) {
        int m = a[i] != b[i];
        *ctl += (uint32_t)m;
        if (!m && a[i] != c[i]) {
            if (*other < 8u) {
                printf("  FAIL  the skin's world differs at guest %08X: %02X, %02X; the control does not\n", (unsigned)(base + i), a[i], c[i]);
            }
            (*other)++;
        }
    }
    return 0;
}

static void test_run(void)
{
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    fskin s;
    runw w[4];          /* A, B: plain General worlds; C: the skin; D: the skin with PLANT_FLOOR */
    sa1_instance inst;
    ss2_acc acc;
    sk_super_test_info ti;
    const sk_file *f = NULL;
    uint32_t arch = 0, ctl = 0, other = 0, ectl = 0, eother = 0, colctl = 0, colother = 0, checks = 0, sd = 0, ed = 0, mixed = 0, nan_frames = 0, switches = 0;
    uint32_t sw_frames = 0, sw_bad = 0, supers = 0, ga_pairs = 0, gt_pairs = 0, ball_pairs = 0, floor_ga = 0, floor_gt = 0, softs0 = 0, softs_sw = 0;
    int p, k, prev_fig = 0, since = 0;
    double h_stand_worst = 0.0, h_move_max = 0.0, d_ga_stand_worst = 0.0, d_gt_band_lo = 1e30, d_gt_band_hi = -1e30, d_hover_lo = 1e30, d_hover_live = 0.0;
    uint32_t h_stand_n = 0, h_move_n = 0, d_ga_n = 0, d_gt_n = 0, to_super = 0, to_body = 0, tree_soft = 0, pre_softs = 0;
    int32_t pre_tree = -1;
    sa1_status st;
    printf("SS3 / SS2 / SS4 / SS8 a General world wearing \"Sonic as a Super file\" against two plain General worlds, %d pairs\n", RUN_PAIRS);
    memset(w, 0, sizeof w);
    memset(&acc, 0, sizeof acc);
    memset(&inst, 0, sizeof inst);
    inst.kind = SA1_CHAR_SONIC;
    if (sa1_instance_alloc(g_ctx, cs, &inst) != SA1_OK) {
        CHECK(0, "SS2 the reference instance");
        return;
    }
    fs_sonic_super(&s, "ssrun", 1);
    for (k = 0; k < 4; k++) {
        w[k].skin = k >= 2;
        st = create_gen(k >= 2 ? &s.d : NULL, SA1_CHAR_SONIC, 0u, SA1_SUPER_GENERAL, 12, &w[k].id);
        if (st != SA1_OK) {
            CHECK(0, "SS3 world %d: %s %s", k, sa1_status_string(st), sa1_last_error(g_ctx));
            for (; k >= 0; k--) {
                if (w[k].id != 0) {
                    sa1_character_destroy(g_ctx, w[k].id);
                }
            }
            sa1_instance_free(g_ctx, &inst);
            fs_free(&s);
            return;
        }
        w[k].s = (sa1_state_ex *)calloc(RUN_PAIRS, sizeof *w[k].s);
        sa1_character_set_super_option(g_ctx, w[k].id, SA1_SUPOPT_SUPER_ANIMS, 1);
    }
    sa1_character_set_option(g_ctx, w[2].id, SA1_COPT_SKIN_ANIM, (int32_t)(SA1_SKIN_ANIM_GLOW));
    sa1_character_set_option(g_ctx, w[3].id, SA1_COPT_SKIN_ANIM, (int32_t)(SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_PLANT_FLOOR));
    f = sa1k_test_file(sa1k_char_of(g_ctx, w[2].id));
    {
        uint32_t a2 = 0;
        if (sa1_character_skin_archive(g_ctx, w[2].id, &a2) == SA1_OK) {
            arch = a2;
        }
    }
    for (p = 0; p < RUN_PAIRS; p++) {
        float sx, sy;
        uint32_t b;
        int order, anims, rings;
        script(p, &sx, &sy, &b, &order, &anims, &rings);
        {
            const sk_fchar *fc0 = sa1k_test_fchar(sa1k_char_of(g_ctx, w[2].id));
            pre_softs = fc0 != NULL ? fc0->pl.softs : 0u;
            pre_tree = fc0 != NULL ? fc0->pl_tree : -1;
        }
        for (k = 0; k < 4; k++) {
            const sa1_render *r = NULL;
            if (anims >= 0) {
                sa1_character_set_super_option(g_ctx, w[k].id, SA1_SUPOPT_SUPER_ANIMS, anims);
            }
            if (rings > 0) {
                sa1_character_add_rings(g_ctx, w[k].id, rings);
            }
            if (order != 0) {
                sa1_character_order(g_ctx, w[k].id, order);
            }
            st = tick_in(w[k].id, sx, sy, b);
            if (st != SA1_OK) {
                printf("  tick %d world %d: %s %s\n", p, k, sa1_status_string(st), sa1_last_error(g_ctx));
            }
            w[k].s[p].struct_size = sizeof w[k].s[p];
            sa1_character_state_ex(g_ctx, w[k].id, &w[k].s[p]);
            run_poll(&w[k]);
            sa1_character_render(g_ctx, w[k].id, 1.0f, &r);
        }
        /* SS2, SS4, SS8 on the skin's world C (and D for the floor rule) */
        for (k = 2; k < 4; k++) {
            sa1k_char *sc = sa1k_char_of(g_ctx, w[k].id);
            sk_fchar *fc = sa1k_test_fchar(sc);
            sa1k_test_info *tinfo = (sa1k_test_info *)calloc(1, sizeof *tinfo);
            const sa1_render *r = NULL;
            uint32_t fig;
            ti.struct_size = sizeof ti;
            sk_super_test_get(fc, &ti);
            if (tinfo != NULL) {
                sa1k_test_get(sc, tinfo);
            }
            fig = tinfo != NULL ? buf_figure(f, tinfo->buf) : 0u;
            if (k == 2) {
                mixed += fig == 3u;
                if (fig != 0u && prev_fig != 0 && fig != (uint32_t)prev_fig) {
                    double al;
                    switches++;
                    softs_sw += fc->pl.softs > softs0;
                    for (al = 0.25; al < 0.9; al += 0.25) {
                        uint32_t t0;
                        sa1_character_render(g_ctx, w[k].id, (float)al, &r);
                        t0 = render_skin_tris(r, arch);
                        sw_frames++;
                        sa1_character_render(g_ctx, w[k].id, 1.0f, &r);
                        sw_bad += !render_finite(r) || t0 != render_skin_tris(r, arch);
                    }
                }
                softs0 = fc->pl.softs;
                if (getenv("SKINSUPER_TRACE") != NULL && ((p >= 315 && p < 330) || (p >= 360 && p < 372) || (p >= 445 && p < 456) || (p >= 18 && p < 50))) {
                    printf("  trace pair %d: kind %d, pl_tree %d (before %d), softs %u (before %u), rings %d, mode %d, row %d\n", p, (int)ti.last_kind,
                           (int)fc->pl_tree, (int)pre_tree, (unsigned)fc->pl.softs, (unsigned)pre_softs, (int)w[2].s[p].rings, (int)w[2].s[p].mode, (int)ti.row);
                }
                /* SS8: the switch of tree straight from one body to the other (an order while standing) is D9's change of tree (SK_PLANT_EV_SOFT) */
                if (pre_tree == (int32_t)SK_TREE_BODY && fc->pl_tree == SK_FR_XTREE(SK_XT_SUPER_BODY)) {
                    to_super++;
                    tree_soft += fc->pl.softs > pre_softs;
                } else if (pre_tree == SK_FR_XTREE(SK_XT_SUPER_BODY) && fc->pl_tree == (int32_t)SK_TREE_BODY) {
                    to_body++;
                    tree_soft += fc->pl.softs > pre_softs;
                }
                if (fig != 0u) {
                    prev_fig = (int)fig;
                }
                sa1_character_render(g_ctx, w[k].id, 0.5f, &r);
                nan_frames += !render_finite(r);
                if (ti.last_super) {
                    supers++;
                }
                if (ti.last_kind == SK_SUPER_KIND_BALL) {
                    ball_pairs++;
                }
                if (ti.last_kind == SK_SUPER_KIND_BODY) {
                    since++;
                    ga_pairs += ti.eval_kind == SK_SUPER_EVAL_GA;
                    gt_pairs += ti.eval_kind == SK_SUPER_EVAL_ROW;
                    floor_ga += ti.eval_kind == SK_SUPER_EVAL_GA && ti.floor;
                    floor_gt += ti.eval_kind == SK_SUPER_EVAL_ROW && ti.floor;
                    if (ti.steady && !ti.linking) {
                        ss2_pair(f, fc, &ti, tinfo, &inst, &acc, 0, NULL, NULL);
                    }
                    /* SS8: the hover */
                    {
                        double low = super_low(f, fc), dif = low - ti.low_live;
                        int stand = ti.eval_kind == SK_SUPER_EVAL_GA && sa1w_super_anims_row((uint32_t)(ti.row < 0 ? 0 : ti.row)) == 130u;
                        int move = ti.eval_kind == SK_SUPER_EVAL_GA && !stand;
                        if (stand && since > 30 && ti.steady) {
                            h_stand_n++;
                            if (fabs(dif) > h_stand_worst) {
                                h_stand_worst = fabs(dif);
                            }
                        }
                        if (move) {
                            h_move_n++;
                            if (fabs(dif) > h_move_max) {
                                h_move_max = fabs(dif);
                            }
                        }
                    }
                } else {
                    since = 0;
                }
            } else if (ti.last_kind == SK_SUPER_KIND_BODY) {
                /* D: PLANT_FLOOR. In the General Super stand the same hover as C (no floor rule); with the poses off, his rows on his feet: the floor's band */
                double low = super_low(f, fc);
                if (ti.eval_kind == SK_SUPER_EVAL_GA && sa1w_super_anims_row((uint32_t)(ti.row < 0 ? 0 : ti.row)) == 130u && ti.steady && since > 30) {
                    double dif = fabs(low - ti.low_live);
                    d_ga_n++;
                    if (dif > d_ga_stand_worst) {
                        d_ga_stand_worst = dif;
                    }
                    if (low < d_hover_lo) {
                        d_hover_lo = low;
                        d_hover_live = ti.low_live;
                    }
                    if (getenv("SKINSUPER_VERBOSE") != NULL) {
                        printf("  info  SS8 pair %d PLANT_FLOOR GA stand row %d: the skin's lowest %.4f, the drawn Super body's own %.4f, floor arg %d\n", p, (int)ti.row, low,
                               ti.low_live, (int)ti.floor);
                    }
                }
                if (ti.eval_kind == SK_SUPER_EVAL_ROW && ((ti.row >= 0 && ti.row <= 2) || ti.row == 7 || ti.row == 8) && ti.steady && p >= 249 && p < 262) {
                    d_gt_n++;
                    if (low < d_gt_band_lo) {
                        d_gt_band_lo = low;
                    }
                    if (low > d_gt_band_hi) {
                        d_gt_band_hi = low;
                    }
                }
            }
            free(tinfo);
        }
        /* SS3 at pairs 100, 200, ... 600 */
        if ((p + 1) % 100 == 0) {
            struct sa1g_world *wa = sa1_character_world(g_ctx, w[0].id), *wb = sa1_character_world(g_ctx, w[1].id);
            for (k = 2; k < 4; k++) {
                struct sa1g_world *wc = sa1_character_world(g_ctx, w[k].id);
                checks++;
                bytes_masked(wa->ram, wb->ram, wc->ram, SA1G_ARENA_SIZE, &ctl, &other, 0x8C000000u);
                if (wa->ext_used == wb->ext_used && wa->ext_used == wc->ext_used && wa->ext != NULL) {
                    bytes_masked(wa->ext, wb->ext, wc->ext, wa->ext_used, &ectl, &eother, SA1G_EXT_GUEST);
                } else {
                    eother += 1u;
                    printf("  FAIL  segment 0x18 in use: %u, %u, %u bytes\n", (unsigned)wa->ext_used, (unsigned)wb->ext_used, (unsigned)wc->ext_used);
                }
                if (wa->shared != NULL && wb->shared != NULL && wc->shared != NULL && wa->shared->col_used == wc->shared->col_used &&
                    wa->shared->col_used == wb->shared->col_used) {
                    bytes_masked(wa->shared->col, wb->shared->col, wc->shared->col, wa->shared->col_used, &colctl, &colother, SA1G_COL_GUEST);
                } else if (!(wa->shared == NULL && wc->shared == NULL)) {
                    colother += 1u;
                }
            }
        }
    }
    for (p = 0; p < RUN_PAIRS; p++) {
        sd += memcmp(&w[0].s[p], &w[2].s[p], sizeof w[0].s[p]) != 0;
        sd += memcmp(&w[0].s[p], &w[3].s[p], sizeof w[0].s[p]) != 0;
    }
    ed = (w[0].ne != w[2].ne || (w[0].ne && memcmp(w[0].e, w[2].e, w[0].ne * sizeof w[0].e[0]) != 0)) ? 1u : 0u;
    ed += (w[0].ne != w[3].ne || (w[0].ne && memcmp(w[0].e, w[3].e, w[0].ne * sizeof w[0].e[0]) != 0)) ? 1u : 0u;
    {
        int modes = 0, supermode = 0;
        for (p = 1; p < RUN_PAIRS; p++) {
            modes += w[0].s[p].mode != w[0].s[p - 1].mode;
        }
        (void)supermode;
        printf("  info  the plain General world: %d mode changes, %u events; the skin's: %u Super pairs (%u of the body: General Super poses %u, Sonic's rows %u; "
               "%u of the Super ball)\n", modes, (unsigned)w[0].ne, (unsigned)supers, (unsigned)(ga_pairs + gt_pairs), (unsigned)ga_pairs, (unsigned)gt_pairs,
               (unsigned)ball_pairs);
    }
    CHECK(checks == 12u && other == 0u && eother == 0u && colother == 0u,
          "SS3 at pairs 100 .. 600, both skinned worlds (feet as Sonic's, and PLANT_FLOOR): the arena (the control differs at %u bytes, the skins' %u where it "
          "does not), segment 0x18's world part (%u / %u), the collision segments (%u / %u): equal wherever the two controls agree", (unsigned)ctl, (unsigned)other,
          (unsigned)ectl, (unsigned)eother, (unsigned)colctl, (unsigned)colother);
    CHECK(sd == 0u && ed == 0u, "SS3 every sa1_state_ex and every event of both skinned worlds equal the plain General world's: %u states differ, events differ %u "
          "(%u events)", (unsigned)sd, (unsigned)ed, (unsigned)w[0].ne);
    CHECK(supers > 200u && ga_pairs > 50u && gt_pairs > 5u && ball_pairs > 3u, "SS3 the script reached the Super body in the General Super poses (%u pairs) and in "
          "Sonic's own rows (%u), the Super ball (%u)", (unsigned)ga_pairs, (unsigned)gt_pairs, (unsigned)ball_pairs);
    CHECK(acc.n_ga > 20 && acc.n_row > 3 && acc.exact < 1e-4 && acc.swaps_ok == acc.n_ga + acc.n_row,
          "SS2 every drawn node outside the set keeps the world's own drawn turn: worst %.7f degrees over %d steady Super pairs (gate 1e-4); the head and the face in "
          "the set every pair (%d)", acc.exact, acc.n_ga + acc.n_row, acc.swaps_ok);
    CHECK(acc.n_ga > 20 && acc.n_row > 3 && acc.over == 0,
          "SS2 each vertex of the SUPER_BODY against Sonic's body posed by the drawn motion (libsa1's CPU evaluation), relative to the torso, in every steady Super "
          "pair: the General Super poses %d pairs, worst %.6f units (row %d), head %.6f degrees; Sonic's rows %d pairs, worst %.6f (row %d), head %.6f; the CPU "
          "evaluation's own noise against the game's draw of the same keys (nf) at most %.6f degrees: %d pairs past 1e-4 + 2 nf x reach or a head past nf + 1e-4 "
          "(the worst %.6f against %.6f); links %d, rows keying lengths %d left out", acc.n_ga, acc.worst_ga, acc.worst_ga_row, acc.head_ga, acc.n_row, acc.worst_row,
          acc.worst_row_row, acc.head_row, acc.nf, acc.over, acc.over_err, acc.over_bound, acc.links, acc.keyed);
    CHECK(switches >= 4u && mixed == 0u && sw_bad == 0u && nan_frames == 0u,
          "SS4 %u switches of figure: %u in-between frames at each of them hold only the new pair's parts (%u not), no pair's buffer holds both figures (%u), "
          "no frame at alpha 0.5 holds a NaN (%u); D9's change of tree at %u switches", (unsigned)switches, (unsigned)sw_frames, (unsigned)sw_bad, (unsigned)mixed,
          (unsigned)nan_frames, (unsigned)softs_sw);
    CHECK(h_stand_n > 20u && h_stand_worst < 0.05 && floor_ga == 0u, "SS8 the General Super stand, settled (30 pairs after the switch): the skin's lowest point within "
          "%.4f of the drawn Super body's own over %u pairs (gate 0.05); no floor rule in a General Super pose (%u pairs asked for it)", h_stand_worst,
          (unsigned)h_stand_n, (unsigned)floor_ga);
    CHECK(to_super >= 1u && tree_soft == to_super + to_body, "SS8 the switch straight from the body to the Super body (%u) and back (%u) is D9's change of tree "
          "(SK_PLANT_EV_SOFT: the shift last drawn, then the new target) at %u of them", (unsigned)to_super, (unsigned)to_body, (unsigned)tree_soft);
    CHECK(h_move_n > 20u && h_move_max <= 0.75, "SS8 the General Super moves: %u pairs, the lowest point at most %.4f from the drawn Super body's own (D9's band 0.75)",
          (unsigned)h_move_n, h_move_max);
    CHECK(d_ga_n > 20u && d_ga_stand_worst < 0.05 && floor_ga == 0u, "SS8 PLANT_FLOOR: the General Super stand keeps the hover: the lowest point within %.4f of the drawn "
          "Super body's own over %u settled pairs (30 after the switch, as without PLANT_FLOOR; gate 0.05; the floor rule never asked in a General Super pose); its lowest %.4f where the world's own Super body's "
          "is %.4f (the floor at 0)", d_ga_stand_worst, (unsigned)d_ga_n, d_hover_lo, d_hover_live);
    CHECK(d_gt_n > 3u && floor_gt > 0u && d_gt_band_lo >= -0.35 - 1e-6 && d_gt_band_hi <= 0.30 + 1e-6,
          "SS8 PLANT_FLOOR with the Super poses off: Sonic's own stand on the Super body keeps the floor rule (%u pairs asked for it), the lowest point %.4f .. %.4f "
          "over the floor in %u settled pairs (the floor style's band -0.35 .. 0.30)", (unsigned)floor_gt, d_gt_band_lo, d_gt_band_hi, (unsigned)d_gt_n);
    hmix_u(supers);
    hmix_u(ga_pairs);
    hmix_u(gt_pairs);
    hmix_u(ball_pairs);
    hmix_u((uint32_t)acc.n_ga);
    hmix_u((uint32_t)acc.n_row);
    hmix_u(switches);
    hmix_u(other);
    for (k = 0; k < 4; k++) {
        sa1_character_destroy(g_ctx, w[k].id);
        free(w[k].s);
        free(w[k].e);
    }
    sa1_instance_free(g_ctx, &inst);
    sa1_skin_release(g_ctx, s.id);
    fs_free(&s);
}

/* ---- SS2's rule A: the Super tree's drawn matrices as they are turn the head 173 degrees ----------------------------------------------------------- */
static void test_rule_a(void)
{
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    fskin s;
    sa1_character_id id = 0;
    sa1_instance inst;
    ss2_acc acc;
    int p, n = 0;
    double head_min = 1e30, head_taken = 0.0, nf_taken = 0.0;
    printf("SS2 rule A (a test switch): the Super tree's drawn matrices as they are\n");
    fs_sonic_super(&s, "ssrulea", 1);
    memset(&inst, 0, sizeof inst);
    memset(&acc, 0, sizeof acc);
    inst.kind = SA1_CHAR_SONIC;
    if (create_gen(&s.d, SA1_CHAR_SONIC, 0u, SA1_SUPER_GENERAL | SA1_SUPER_NO_DRAIN, 50, &id) != SA1_OK || sa1_instance_alloc(g_ctx, cs, &inst) != SA1_OK) {
        CHECK(0, "SS2 rule A's world: %s", sa1_last_error(g_ctx));
        fs_free(&s);
        return;
    }
    sa1_character_set_super_option(g_ctx, id, SA1_SUPOPT_SUPER_ANIMS, 1);
    for (p = 0; p < 90; p++) {
        sk_super_test_info ti;
        const sa1_render *r = NULL;
        sk_fchar *fc = sa1k_test_fchar(sa1k_char_of(g_ctx, id));
        if (p == 5) {
            sa1_character_order(g_ctx, id, SA1_ORDER_SUPER);
        }
        sk_super_test_rule(fc, p >= 50 ? SK_SUPER_RULE_A : SK_SUPER_RULE_TAKEN);
        tick_in(id, 0.0f, 0.0f, 0u);
        sa1_character_render(g_ctx, id, 1.0f, &r);
        ti.struct_size = sizeof ti;
        sk_super_test_get(fc, &ti);
        if (ti.last_kind == SK_SUPER_KIND_BODY && ti.steady && p > 30) {
            double head = 0.0, nf = 0.0;
            sa1k_test_info *tab = (sa1k_test_info *)calloc(1, sizeof *tab);
            if (tab != NULL) {
                sa1k_test_get(sa1k_char_of(g_ctx, id), tab);
            }
            ss2_pair(sa1k_test_file(sa1k_char_of(g_ctx, id)), fc, &ti, tab, &inst, &acc, 1, &head, &nf);
            free(tab);
            if (p >= 52) {
                n++;
                if (head < head_min) {
                    head_min = head;
                }
            } else if (p < 50 && head > head_taken) {
                head_taken = head;
                nf_taken = nf;
            }
        }
    }
    CHECK(n > 10 && head_min > 170.0 && head_taken <= nf_taken + 1e-4, "SS2 rule A turns the head %.2f degrees at the least over %d Super stand pairs (it must fail "
          "by 173: the Super tree's own head rest); the taken rule in the same world %.6f degrees (the CPU evaluation's noise there %.6f)", head_min, n, head_taken,
          nf_taken);
    sa1_character_destroy(g_ctx, id);
    sa1_instance_free(g_ctx, &inst);
    sa1_skin_release(g_ctx, s.id);
    fs_free(&s);
}

/* ---- SS2: a hidden pair while Super (the CPU pose: sa1_character.c's skin_from_pose hands sa1k_note_pose the Super body general_drawn draws) ----------- */
static void test_hidden(void)
{
    static const uint32_t screen[] = { 0x8C88F5E4u, 0x8C88F5E8u, 0x8C88F5ECu, 0x8C88F600u, 0x8C88F604u, 0x8C88F608u, 0x8C88F60Cu, 0x8C88F618u, 0x8C88F61Cu };
    fskin s;
    sa1_character_id id = 0;
    uint32_t arch = 0, k, tris = 0;
    int p, hidden = 0, ok = 0, super_before = 0;
    printf("SS2 a hidden pair while Super (the CPU pose of the Super body)\n");
    fs_sonic_super(&s, "sshidden", 1);
    if (create_gen(&s.d, SA1_CHAR_SONIC, 0u, SA1_SUPER_GENERAL | SA1_SUPER_NO_DRAIN, 50, &id) != SA1_OK) {
        CHECK(0, "SS2 the hidden pairs' world: %s", sa1_last_error(g_ctx));
        fs_free(&s);
        return;
    }
    sa1_character_set_super_option(g_ctx, id, SA1_SUPOPT_SUPER_ANIMS, 1);
    sa1_character_skin_archive(g_ctx, id, &arch);
    tris = 0u;
    for (p = 0; p < 80; p++) {
        const sa1_render *r = NULL;
        sk_super_test_info ti;
        if (p == 5) {
            sa1_character_order(g_ctx, id, SA1_ORDER_SUPER);
        }
        if (p == 50) {
            /* the reference simulator's zero screen (tests/skin_test.c S7): the game's visibility test never passes, every pair hidden */
            for (k = 0; k < sizeof screen / sizeof screen[0]; k++) {
                sa1g_world_wr32(sa1_character_world(g_ctx, id), screen[k], 0u);
            }
        }
        tick_in(id, 0.0f, 0.0f, 0u);
        sa1_character_render(g_ctx, id, 1.0f, &r);
        ti.struct_size = sizeof ti;
        sk_super_test_get(sa1k_test_fchar(sa1k_char_of(g_ctx, id)), &ti);
        if (p == 49) {
            super_before = ti.last_kind == SK_SUPER_KIND_BODY;
            tris = render_skin_tris(r, arch);       /* a visible Super stand pair's: the reference */
        }
        if (p > 50 && sa1_capture_hidden(sa1_character_capture(g_ctx, id))) {
            hidden++;
            ok += ti.last_kind == SK_SUPER_KIND_BODY && ti.swap[22] && ti.swap[23] && render_skin_tris(r, arch) == tris && render_finite(r);
            if (getenv("SKINSUPER_VERBOSE") != NULL && hidden < 4) {
                printf("  info  hidden pair %d: kind %d, swap %d %d, skin triangles %u, eval %d, super pairs %u\n", p, (int)ti.last_kind, (int)ti.swap[22], (int)ti.swap[23],
                       (unsigned)render_skin_tris(r, arch), (int)ti.eval_kind, (unsigned)ti.super_pairs);
            }
        }
    }
    CHECK(super_before && hidden > 10 && ok == hidden, "SS2 %d hidden pairs while Super: the SUPER_BODY drawn from the CPU pose in %d of them (%u triangles, the head and "
          "the face in the set; sa1_character.c's skin_from_pose names the Super body)", hidden, ok, (unsigned)tris);
    hmix_u((uint32_t)ok);
    sa1_character_destroy(g_ctx, id);
    sa1_skin_release(g_ctx, s.id);
    fs_free(&s);
}

/* ---- SS5: what a Super pair draws ------------------------------------------------------------------------------------------------------------------ */
typedef struct ss5_out {
    uint32_t plain_trail, super_trail, plain_charge, super_charge, super_pairs, upg_super, pass_pairs, passed_tris, ball_super;
    uint8_t *col;           /* the Super charge's shell corner colours (RGB), in order */
    uint32_t ncol, capcol;
    uint8_t *pcol;          /* the plain charge's */
    uint32_t npcol, cappcol;
    double sum_r, sum_g, sum_b;
    uint32_t nsum;
    char glow_line[256];    /* libsa1's log line naming the glow colour used while Super (the owner's answer 52), as the owner's log shows it */
    int glow_hits;
} ss5_out;

static void col_push(uint8_t **a, uint32_t *n, uint32_t *cap, const uint8_t *c)
{
    if (*n + 3u > *cap) {
        *cap = *cap ? 2u * *cap : 65536u;
        *a = (uint8_t *)realloc(*a, *cap);
    }
    memcpy(*a + *n, c, 3);
    *n += 3u;
}

/* a skin of the run: charge as Sonic (flags on), turn Super, charge again, jump. mode: 0 the game's colours, 1 the golden charge, 2 the skin's super_glow
   red (the owner's answer 52), 3 the same super_glow with SA1_SKIN_ANIM_GLOW_GAME and the golden charge (G-SA1's own colours switched off: the Super form's
   own, as mode 1; b2-1c-gsa1's note glow); sball: the skin has a SUPER_BALL */
static int ss5_run(int mode, int sball, ss5_out *o)
{
    fskin s;
    sa1_character_id id = 0;
    int32_t sarch = archive_named("SUPERSONIC");
    int p;
    sa1_status st;
    char sid[32];
    memset(o, 0, sizeof *o);
    snprintf(sid, sizeof sid, "ss5m%ds%d", mode, sball);
    fs_sonic_super(&s, sid, sball);
    s.d.glow_rgb[0] = 0.1f;
    s.d.glow_rgb[1] = 1.0f;
    s.d.glow_rgb[2] = 0.1f;             /* the normal form's glow: green */
    s.d.trail_rgb[0] = 1.0f;            /* a trail colour: its trails are SA1_DRAW_SKIN_TRAIL in a plain pair */
#if defined(SA1_API_SKIN_SUPER)
    if (mode == 2 || mode == 3) {
        s.fd.super_glow_rgb[0] = 1.0f;
        s.fd.super_glow_rgb[1] = 0.0f;
        s.fd.super_glow_rgb[2] = 0.0f;
    }
#endif
    st = create_gen(&s.d, SA1_CHAR_SONIC, 0u, SA1_SUPER_GENERAL | SA1_SUPER_NO_DRAIN, 50, &id);
    if (st != SA1_OK) {
        printf("  SS5 world: %s %s\n", sa1_status_string(st), sa1_last_error(g_ctx));
        fs_free(&s);
        return -1;
    }
#if !defined(SA1_API_SKIN_SUPER)
    if (mode == 2 || mode == 3) {
        /* (until libsa1.h's sa1_skin_file_desc.super_glow_rgb lands with b2-1c-lib's section: the loaded skin's value, as the field would hand it) */
        sk_file *fw = (sk_file *)(uintptr_t)sa1k_test_file(sa1k_char_of(g_ctx, id));
        fw->super_glow_rgb[0] = 1.0;
        fw->super_glow_rgb[1] = 0.0;
        fw->super_glow_rgb[2] = 0.0;
        fw->have_super_glow = 1;
    }
#endif
    sa1_character_set_option(g_ctx, id, SA1_COPT_SKIN_ANIM, (int32_t)(SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_TRAIL | (mode == 3 ? SA1_SKIN_ANIM_GLOW_GAME : 0u)));
    sa1_character_set_super_option(g_ctx, id, SA1_SUPOPT_SUPER_ANIMS, 1);
    sa1_character_set_super_option(g_ctx, id, SA1_SUPOPT_LSD_GOLD, (mode == 1 || mode == 3) ? 1 : 0);
    flags_on(id);
    g_log_want = "the Light Speed glow while Super";
    g_log_hits = 0;
    g_log_last[0] = 0;
    for (p = 0; p < 330; p++) {
        const sa1_render *r = NULL;
        sk_super_test_info ti;
        sk_fchar *fc;
        uint32_t bt = ((p >= 20 && p < 120) || (p >= 170 && p < 270)) ? SA1_BUTTON_ACTION : 0u, i, trail = 0, shells = 0;
        if (p >= 290 && p < 296) {
            bt |= SA1_BUTTON_JUMP;
        }
        if (p == 140) {
            sa1_character_order(g_ctx, id, SA1_ORDER_SUPER);
        }
        tick_in(id, 0.0f, 0.0f, bt);
        sa1_character_render(g_ctx, id, 1.0f, &r);
        fc = sa1k_test_fchar(sa1k_char_of(g_ctx, id));
        ti.struct_size = sizeof ti;
        sk_super_test_get(fc, &ti);
        for (i = 0; r != NULL && r->draws != NULL && i < r->num_draws; i++) {
            const sa1_draw *d = &r->draws[i];
            trail += (d->flags & SA1_DRAW_SKIN_TRAIL) != 0u;
            if (d->prim == SA1_PRIM_TRIANGLES && d->archive < 0 && d->source == SA1_SOURCE_MODEL && d->material == 0x26182400u && d->count != 0u) {
                uint32_t t, c;
                shells++;
                for (t = d->first; t < d->first + d->count; t++) {
                    for (c = 0; c < 3u; c++) {
                        const uint8_t *col = r->colors + 12u * t + 4u * c;
                        if (ti.last_super) {
                            col_push(&o->col, &o->ncol, &o->capcol, col);
                            o->sum_r += col[0];
                            o->sum_g += col[1];
                            o->sum_b += col[2];
                            o->nsum++;
                        } else {
                            col_push(&o->pcol, &o->npcol, &o->cappcol, col);
                        }
                    }
                }
            }
            if (ti.last_kind == SK_SUPER_KIND_PASS && d->prim == SA1_PRIM_TRIANGLES && d->archive == sarch) {
                o->passed_tris += d->count;
            }
        }
        if (ti.last_super) {
            o->super_pairs++;
            o->super_trail += trail;
            o->super_charge += shells != 0u;
            o->upg_super += fc->frame.upg_shown + fc->frame.upg_own_drawn + fc->frame.upg_game_drawn;
            o->pass_pairs += ti.last_kind == SK_SUPER_KIND_PASS;
            o->ball_super += ti.last_kind == SK_SUPER_KIND_BALL || (ti.last_kind == SK_SUPER_KIND_BODY && fc->frame.ball);
        } else {
            o->plain_trail += trail;
            o->plain_charge += shells != 0u;
        }
    }
    snprintf(o->glow_line, sizeof o->glow_line, "%s", g_log_last);
    o->glow_hits = g_log_hits;
    g_log_want = NULL;
    sa1_character_destroy(g_ctx, id);
    sa1_skin_release(g_ctx, s.id);
    fs_free(&s);
    return 0;
}

static void test_ss5(void)
{
    ss5_out o0, o1, o2, o3, o4;
    uint32_t i, t2_bad = 0;
    printf("SS5 what a Super pair draws\n");
    if (ss5_run(0, 1, &o0) || ss5_run(1, 1, &o1) || ss5_run(2, 1, &o2) || ss5_run(0, 0, &o3) || ss5_run(3, 1, &o4)) {
        CHECK(0, "SS5 the runs");
        return;
    }
    CHECK(o0.plain_trail > 0u && o0.super_pairs > 100u && o0.super_trail == 0u, "SS5 SA1_DRAW_SKIN_TRAIL: %u draws in the plain charge, none in %u Super pairs (%u)",
          (unsigned)o0.plain_trail, (unsigned)o0.super_pairs, (unsigned)o0.super_trail);
    CHECK(o0.upg_super == 0u && o1.upg_super == 0u, "SS5 the Crystal Ring and the Light Speed Shoes shown: no upgrade piece in a Super pair (%u, %u)",
          (unsigned)o0.upg_super, (unsigned)o1.upg_super);
    CHECK(o0.super_charge > 10u && o0.nsum > 0u && o0.sum_b > o0.sum_r, "SS5 the Super charge's shells in the passes' own colours (%u pairs; mean RGB %.0f %.0f %.0f)",
          (unsigned)o0.super_charge, o0.sum_r / (o0.nsum ? o0.nsum : 1u), o0.sum_g / (o0.nsum ? o0.nsum : 1u), o0.sum_b / (o0.nsum ? o0.nsum : 1u));
    for (i = 0; i < o0.ncol && i < o1.ncol; i += 3u) {
        const uint8_t *a = o0.col + i, *b = o1.col + i;
        uint32_t mx = a[0], mn = a[0], c;
        for (c = 1; c < 3u; c++) {
            mx = a[c] > mx ? a[c] : mx;
            mn = a[c] < mn ? a[c] : mn;
        }
        for (c = 0; c < 3u; c++) {
            t2_bad += b[c] != (uint8_t)(mx + mn - a[c]);
        }
    }
    CHECK(o0.ncol == o1.ncol && o0.ncol > 0u && t2_bad == 0u, "SS5 with SA1_SUPOPT_LSD_GOLD the Super charge's shells are gold: every corner the capture's T2 of the "
          "plain colours (%u corners, %u channels off)", (unsigned)(o1.ncol / 3u), (unsigned)t2_bad);
    CHECK(o2.nsum > 0u && o2.sum_r > o2.sum_g && o2.sum_r > o2.sum_b && o2.npcol == o0.npcol && (o0.npcol == 0u || memcmp(o2.pcol, o0.pcol, o0.npcol) == 0),
          "SS5 the owner's answer 52: a skin with super_glow FF0000 glows red while Super (mean RGB %.0f %.0f %.0f), its normal form's glow (green) unchanged (%u "
          "corners equal the skin without super_glow)", o2.sum_r / (o2.nsum ? o2.nsum : 1u), o2.sum_g / (o2.nsum ? o2.nsum : 1u), o2.sum_b / (o2.nsum ? o2.nsum : 1u),
          (unsigned)(o2.npcol / 3u));
    /* the log line that names the colour used (the owner's answer 52), once per wearer, its words filled at run time from the skin and the pair */
    CHECK(o0.glow_hits == 1 && strstr(o0.glow_line, "the Super form's own, the game's colours") != NULL && o1.glow_hits == 1 &&
          strstr(o1.glow_line, "the Super form's own, gold") != NULL && o2.glow_hits == 1 && strstr(o2.glow_line, "its skin.ini super_glow FF0000") != NULL,
          "SS5 the log names the glow colour used while Super, once a wearer: \"%s\" (%d); \"%s\" (%d); \"%s\" (%d)", o0.glow_line, o0.glow_hits, o1.glow_line,
          o1.glow_hits, o2.glow_line, o2.glow_hits);
    /* b2-1c-gsa1's note glow: with G-SA1's own colours switched off (SA1_SKIN_ANIM_GLOW_GAME) a skin with super_glow glows as the Super form does (gold with the
       golden charge: the same corners as mode 1's skin without super_glow), and the log says so */
    CHECK(o4.ncol == o1.ncol && o4.ncol > 0u && memcmp(o4.col, o1.col, o1.ncol) == 0 && o4.glow_hits == 1 &&
              strstr(o4.glow_line, "the Super form's own, gold") != NULL,
          "SS5 a skin with super_glow FF0000 and SA1_SKIN_ANIM_GLOW_GAME (its own colours off) glows gold with the golden charge while Super: %u corners equal "
          "the skin without super_glow (%u); \"%s\" (%d)", (unsigned)(o4.ncol / 3u), (unsigned)(o1.ncol / 3u), o4.glow_line, o4.glow_hits);
    CHECK(o3.pass_pairs > 3u && o3.passed_tris > 0u && o0.ball_super > 3u, "SS5 a Super body without a Super ball: in %u Super ball pairs the game's own Super ball "
          "passes (%u triangles from SUPERSONIC); with a SUPER_BALL it is drawn (%u pairs)", (unsigned)o3.pass_pairs, (unsigned)o3.passed_tris,
          (unsigned)o0.ball_super);
    hmix_u(o0.super_pairs);
    hmix_u(o0.ncol);
    hmix_u(o3.pass_pairs);
    free(o0.col);
    free(o1.col);
    free(o2.col);
    free(o3.col);
    free(o4.col);
    free(o0.pcol);
    free(o1.pcol);
    free(o2.pcol);
    free(o3.pcol);
    free(o4.pcol);
}

int main(int argc, char **argv)
{
    sa1_host h;
    sa1_load_options lo;
    sa1_coords co;
    const char *gdi = argc > 1 ? argv[1] : getenv("SA1_TEST_GDI");
    const char *only = getenv("SKINSUPER_ONLY");
    if (gdi == NULL || !*gdi) {
        printf("usage: skinsuper_test GDI\n");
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
    lo.characters = (1u << SA1_CHAR_SONIC) | (1u << SA1_CHAR_SUPER_SONIC);
    lo.flags = SA1_LOAD_DEFAULT | SA1_LOAD_SUPER_FORMS;
    if (SA1_FAILED(sa1_load_disc(g_ctx, gdi, &lo))) {
        printf("load: %s\n", sa1_last_error(g_ctx));
        return 1;
    }
    printf("skinsuper_test: libsa1 %s, %d-bit\n", sa1_version_string(), (int)(sizeof(void *) * 8));
    g_rep = (sa1_skin_report *)calloc(1, sizeof *g_rep);
    if (g_rep == NULL || scene_flat(g_ctx) != 0 || build_files() != 0) {
        printf("setup failed\n");
        return 1;
    }
    if (only == NULL || strstr(only, "ss0") != NULL) {
        test_ss0_ss1();
    }
    if (only == NULL || strstr(only, "ss6") != NULL) {
        test_ss6();
    }
    if (only == NULL || strstr(only, "run") != NULL) {
        test_run();
    }
    if (only == NULL || strstr(only, "rulea") != NULL) {
        test_rule_a();
    }
    if (only == NULL || strstr(only, "hidden") != NULL) {
        test_hidden();
    }
    if (only == NULL || strstr(only, "ss5") != NULL) {
        test_ss5();
    }
    printf("DETERMINISM skinsuper %08X\n", (unsigned)g_hash);
    printf("\nskinsuper_test: %d checks, %d failed\n", g_ok + g_fail, g_fail);
    mb_file_free(&g_body);
    mb_file_free(&g_ball);
    free(g_rep);
    sa1_shutdown(g_ctx);
    (void)g_quiet;
    (void)g_log_hits;
    return g_fail ? 1 : 0;
}
