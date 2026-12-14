/*
 * skinfile_test.c - skins from files (SA1_API_SKIN_FILE 1, 1.0.0-beta1b lane r1b-lib; sadc docs/research/gsa1_100_skins.md 3.3-3.8, 6 "SF1-SF13", "SP2", "LIB-K").
 * No mod's file: every model a test wears is built here (tests/mdlfile_build.c) from numbers, or from Sonic's own Dreamcast models read out of a world's memory at
 * run time (the disc the test is handed), in memory only, never written.
 *
 *   py -3.12 tests/build_skinfile.py --run --gdi GDI [--target x86_64-windows]
 *
 * What it pins: SF12 the 16 address windows; SF2 "Sonic as a file" (his body, ball and curled body rebuilt as .sa1mdl files) worn: each drawn node's matrix equal to
 * the world's own within 1e-4 in every steady pair, the ball at the world's ball matrix; SF1 the report's numbers; SF3 UNIT_POS over a stored offset never read;
 * (r1b-fix-lib) SF2 with the welded nodes, the curled rows and a second script landing jumps into a run (D12's links); SF3's rules: UNIT_POS | UNIT_ANG | UNIT_SCL
 * over stored values, BREAK and zero scale above meshes, a mirror, F17 by every node scaled 10, the NaN switch, a scale chain whose rest cancels (RS2.12); SF11 at
 * RS2.7's caps timed at 60 Hz; a role the host names (3.4), the BALL at the host's scale, the HEAD file's shells, sa1k_test_glow_bytes of a file skin;
 * SF5 slots, release, generation; SF6 / SF13 roles by measure, the votes, the order; SF7 the draws (the hit blink, the ball, the plant); SF10 Character Select;
 * SF11 the 60 Hz frames; SP2 the archive of a skin without pictures (checkerboards, dense positions, names); LIB-K the shells' colours. Beta 1c's Super, upgrade,
 * aura and quill parts are not here.
 */
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "libsa1.h"
#include "sa1_internal.h"
#include "sa1_api_world.h"
#include "sa1_capture.h"
#include "sa1_world.h"
#include "sa1_skin.h"
#include "sa1_skin_file.h"

#include "mdlfile_build.c"

#ifdef _WIN32
#include <windows.h>
#endif

static double now_ms(void)
{
#ifdef _WIN32
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
#endif
}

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
static const char *g_log_want;     /* (r1b-fix-lib) a line the test waits for, counted in g_log_hits */
static int g_log_hits;
static uint32_t g_depth_max;       /* Sonic's deepest chain (ed_all10) */
static void log_cb(void *user, int32_t level, const char *msg)
{
    (void)user;
    if (g_log_want != NULL && strstr(msg, g_log_want) != NULL) {
        g_log_hits++;
    }
    if (level >= SA1_LOG_WARN && !g_quiet) {
        printf("    [libsa1] %s\n", msg);
    }
    if (level == SA1_LOG_INFO && getenv("SKINFILE_VERBOSE") != NULL) {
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

/* ---- the scene (tests/skin_test.c's) --------------------------------------------------------------------------------------------------------------- */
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

static sa1_status tick(sa1_character_id id, float sy, uint32_t buttons)
{
    sa1_input in;
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.stick_y = sy;
    in.buttons = buttons;
    return sa1_character_tick(g_ctx, id, &in, 1.0f / 30.0f, NULL, NULL);
}

static sa1k_char *skin_of(sa1_character_id id)
{
    return sa1k_char_of(g_ctx, id);
}

/* ---- Sonic's own models, read out of a world's memory, rebuilt as .sa1mdl files (in memory only) ---------------------------------------------------- */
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

/* the object at guest address `addr` of a world as a .sa1mdl file; label: a label on the root (NULL: none) */
static int gm_build(const gw *g, uint32_t addr, const char *label, mb_file *out)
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

/* ---- a file skin's description --------------------------------------------------------------------------------------------------------------------- */
typedef struct fskin {
    sa1_skin_desc d;
    sa1_skin_file_desc fd;
    sa1_skin_file files[SA1_SKIN_FILE_MAX_FILES];
    mb_file mf[SA1_SKIN_FILE_MAX_FILES];
    sa1_skin_item items[16];
    sa1_skin_item_info iout[16];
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
    s->files[k].bytes = f->data;
    s->files[k].size = f->size;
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

/* Sonic's body, ball and curled body as .sa1mdl files (from a plain world's memory, at its creation) */
static mb_file g_body, g_ball, g_curled;
static int g_have_files;

static int build_sonic_files(void)
{
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    sa1_character_id id = 0;
    gw g;
    int r = 0;
    if (create(NULL, &id) != SA1_OK) {
        return -1;
    }
    g.w = sa1_character_world(g_ctx, id);
    r |= gm_build(&g, cs->main_object_addr | 0x80000000u, "bd", &g_body);
    r |= gm_build(&g, cs->actions[32].object_addr | 0x80000000u, "bl", &g_ball);
    r |= gm_build(&g, cs->actions[14].object_addr | 0x80000000u, "cu", &g_curled);
    sa1_character_destroy(g_ctx, id);
    g_have_files = r == 0;
    return r;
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

/* ---- SF12: the address windows ----------------------------------------------------------------------------------------------------------------------- */
static void test_sf12(void)
{
    uint32_t k, j, bad = 0;
    printf("SF12 the address windows\n");
    for (k = 0; k < 16u; k++) {
        uint32_t b = sk_file_base(k), seg = (b >> 24) & 31u;
        if (b == 0u || (b & 0x7FFFFFu) != 0u || seg == SA1G_SEG_ARENA || (seg >= SA1G_SEG_COL0 && seg < SA1G_SEG_COL0 + SA1G_SEG_COL_COUNT) || seg == SA1G_SEG_NEGTRAP ||
            seg == SA1G_SEG_EXT || seg == SA1G_SEG_STACK || seg == 0x1Fu || seg == 0u || b + SK_FILE_WINDOW_SIZE - 1u > 0x1FFFFFFFu) {
            bad++;
        }
        for (j = 0; j < k; j++) {
            uint32_t a = sk_file_base(j);
            if (!(a + SK_FILE_WINDOW_SIZE <= b || b + SK_FILE_WINDOW_SIZE <= a)) {
                bad++;
            }
        }
    }
    CHECK(bad == 0u && sk_file_base(16) == 0u, "SF12 16 windows of 8 MiB, distinct, in no segment a world maps (the arena 0x0C, collision 0x08-0x0B, 0x13, 0x18, 0x1D, the host "
          "images 0x1F), inside the 0x1FFFFFFF mask: %u faults", (unsigned)bad);
}

/* ---- SF2: Sonic as a file ---------------------------------------------------------------------------------------------------------------------------- */
static double ang_between(const double *a, const double *b)   /* 3x4 rotations (scales divided out) */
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

/* the script of a run (600 pairs): stand, spin dash held, a run up to a sprint, jumps, a hit, hidden pairs */
static uint32_t script(int p, float *sy, sa1_character_id id)
{
    uint32_t b = 0u;
    *sy = 0.0f;
    if (p >= 30 && p < 110) {
        b |= SA1_BUTTON_ACTION;
    }
    if (p >= 150 && p < 420) {
        *sy = p < 270 ? (float)(p - 150) / 120.0f : 1.0f;
    }
    if (p >= 300 && p < 360) {
        speed_of(id, 5.6f);
    }
    if ((p >= 430 && p < 438) || (p >= 480 && p < 488)) {
        b |= SA1_BUTTON_JUMP;
    }
    return b;
}

/* r1b-fix-lib: the second script (300 pairs): a turning run with jumps landing into it (the link after a landing, D12 from the body's own last pose), a jump
   from a walk, a spin dash from a stand and its roll, a turning run with a jump, stops */
static uint32_t script2(int p, float *sx, float *sy)
{
    uint32_t b = 0u;
    *sx = 0.0f;
    *sy = 0.0f;
    if (p >= 15 && p < 130) {
        *sy = p < 75 ? (float)(p - 15) / 60.0f : 1.0f;
        *sx = 0.4f * (float)sin(0.06 * (double)p);
    }
    if ((p >= 90 && p < 95) || (p >= 118 && p < 126)) {
        b |= SA1_BUTTON_JUMP;
    }
    if (p >= 150 && p < 190) {
        *sy = 0.5f;
    }
    if (p >= 165 && p < 170) {
        b |= SA1_BUTTON_JUMP;
    }
    if (p >= 200 && p < 230) {
        b |= SA1_BUTTON_ACTION;
    }
    if (p >= 240 && p < 290) {
        *sy = 0.8f;
        *sx = -0.3f;
    }
    if (p >= 262 && p < 268) {
        b |= SA1_BUTTON_JUMP;
    }
    return b;
}

static sa1_status tick2(sa1_character_id id, float sx, float sy, uint32_t buttons)
{
    sa1_input in;
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.stick_x = sx;
    in.stick_y = sy;
    in.buttons = buttons;
    return sa1_character_tick(g_ctx, id, &in, 1.0f / 30.0f, NULL, NULL);
}

static double place_of(const double *a, const double *b)
{
    return sqrt((a[3] - b[3]) * (a[3] - b[3]) + (a[7] - b[7]) * (a[7] - b[7]) + (a[11] - b[11]) * (a[11] - b[11]));
}

/* 1.0.0-beta2 (b2-1c-lib): SF8's count over the first script with the upgrades shown: the triangles of Sonic's own models drawn on the skin (no effect, shadow or
   object), and the pairs whose read-out says the game's pieces were drawn */
static void sf8_count(const sa1_skin_desc *skin, uint32_t anim, uint32_t *own_tris, uint32_t *game_pairs)
{
    sa1_character_id id = 0;
    int p;
    *own_tris = *game_pairs = 0;
    if (create(skin, &id) != SA1_OK || id == 0) {
        return;
    }
    sa1_character_set_option(g_ctx, id, SA1_COPT_SKIN_ANIM, (int32_t)anim);
    flags_on(id);
    for (p = 0; p < 560; p++) {
        float sy;
        uint32_t b = script(p, &sy, id), i;
        const sa1_render *r = NULL;
        sa1_skin_frame_info fi;
        tick(id, sy, b);
        sa1_character_render(g_ctx, id, 1.0f, &r);
        for (i = 0; r != NULL && r->draws != NULL && i < r->num_draws; i++) {
            const sa1_draw *dr = &r->draws[i];
            if (dr->prim == SA1_PRIM_TRIANGLES && dr->archive >= 0 && dr->archive < (int32_t)SA1_ARCHIVE_SKIN && !(dr->flags & (SA1_DRAW_EFFECT | SA1_DRAW_SHADOW | SA1_DRAW_OBJECT))) {
                *own_tris += dr->count;
            }
        }
        memset(&fi, 0, sizeof fi);
        fi.struct_size = sizeof fi;
        if (sa1_character_skin_frame(g_ctx, id, &fi) == SA1_OK && fi.upg_game_drawn != 0u) {
            (*game_pairs)++;
        }
    }
    sa1_character_destroy(g_ctx, id);
}

static void test_sf2(void)
{
    fskin s;
    sa1_skin_report rep;
    static double D[SK_FILE_NODES_MAX][12];
    sa1k_test_info *ti = (sa1k_test_info *)malloc(sizeof *ti);
    double worst_a = 0.0, worst_t = 0.0, worst_link_t = 0.0, worst_keyed = 0.0, worst_ds = 0.0, worst_c_t = 0.0, worst_c_a = 0.0, worst_land = 0.0;
    int p, pass, steady = 0, links = 0, balls = 0, curled = 0, curled_cmp = 0, hidden = 0, worst_row = -1, keyed_row = -1, ds_pairs = 0, ds_over = 0, landings = 0;
    int worst_node = -1, worst_pair = -1, link_node = -1, link_row = -1, ds_pair = -1, c_row = -1;
    uint32_t own_tris = 0, nwelded = 0;
    sa1_status st;
    printf("SF2 Sonic as a file: his body, ball and curled body rebuilt from his Dreamcast models\n");
    if (!g_have_files || ti == NULL) {
        CHECK(0, "SF2 the files");
        free(ti);
        return;
    }
    fs_init(&s, "sf2sonic");
    {
        mb_file a = mf_copy(&g_body), b = mf_copy(&g_ball), c = mf_copy(&g_curled);
        fs_add(&s, "models/a_body.sa1mdl", &a);
        fs_add(&s, "models/b_ball.sa1mdl", &b);
        fs_add(&s, "models/c_curled.sa1mdl", &c);
    }
    memset(&rep, 0, sizeof rep);
    rep.struct_size = sizeof rep;
    st = sa1_skin_check(g_ctx, &s.d, &rep);
    CHECK(st == SA1_OK && rep.file[0].role == SA1_SKIN_ROLE_BODY && rep.file[1].role == SA1_SKIN_ROLE_BALL && rep.file[2].role == SA1_SKIN_ROLE_CURLED &&
          rep.slot == 0xFFFFFFFFu, "SF2 sa1_skin_check: %s; roles %u %u %u (body, ball, curled); no slot taken (%08X); %s", sa1_status_string(st),
          (unsigned)rep.file[0].role, (unsigned)rep.file[1].role, (unsigned)rep.file[2].role, (unsigned)rep.slot, rep.reason);
    printf("  info  SF2 the body: %u parts, %u points, %u triangles, head rise %.1f (the disc's: %.1f), rest height %.3f, cell %u; the ball %u triangles, curled %u parts\n",
           (unsigned)rep.parts, (unsigned)rep.points, (unsigned)rep.triangles, (double)rep.file[0].head_rise, (double)rep.disc_head_rise[0],
           (double)rep.file[0].rest_height, (unsigned)rep.cell_points, (unsigned)rep.ball_triangles, (unsigned)rep.curled_parts);
    {
        const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
        uint32_t k;
        for (k = 0; k < cs->num_welds; k++) {
            nwelded += cs->welds[k].object == cs->main_object;
        }
        printf("  info  SF2 %u welds on Sonic's body: their nodes are compared too (r1b-fix-lib); script 1 shows the upgrades, script 2 does not\n", (unsigned)nwelded);
    }
    /* pass 0: the first script (560 pairs); pass 1: the second (300 pairs), each in a world of its own */
    for (pass = 0; pass < 2; pass++) {
        sa1_character_id id = 0;
        int npairs = pass == 0 ? 560 : 300, prev_tree = -2;
        st = create(&s.d, &id);
        CHECK(st == SA1_OK && id != 0, "SF2 SA1_CREATE_SKIN with the files (script %d): %s (%s)", pass + 1, sa1_status_string(st), sa1_last_error(g_ctx));
        if (id == 0) {
            continue;
        }
        sa1_character_set_option(g_ctx, id, SA1_COPT_SKIN_ANIM, (int32_t)(SA1_SKIN_ANIM_NO_PLANT | SA1_SKIN_ANIM_NO_STITCH));
        if (pass == 0) {
            flags_on(id);       /* the Crystal Ring and the Light Speed Shoes shown (SF8); script 2 runs without them */
        }
        for (p = 0; p < npairs; p++) {
            float sx = 0.0f, sy;
            uint32_t b, n;
            const sa1_render *r = NULL;
            sk_fchar *fc;
            int32_t tree;
            if (pass == 0) {
                b = script(p, &sy, id);
                tick(id, sy, b);
            } else {
                b = script2(p, &sx, &sy);
                tick2(id, sx, sy, b);
            }
            sa1_character_render(g_ctx, id, 1.0f, &r);
            {
                /* beta 1b: nothing of Sonic's own models is drawn on a skin, the upgrade pieces the game swaps in included (they are beta 1c's) */
                uint32_t i;
                for (i = 0; r != NULL && r->draws != NULL && i < r->num_draws; i++) {
                    const sa1_draw *dr = &r->draws[i];
                    if (dr->prim == SA1_PRIM_TRIANGLES && dr->archive >= 0 && dr->archive < (int32_t)SA1_ARCHIVE_SKIN &&
                        !(dr->flags & (SA1_DRAW_EFFECT | SA1_DRAW_SHADOW | SA1_DRAW_OBJECT))) {
                        own_tris += dr->count;
                    }
                }
            }
            sa1k_test_get(skin_of(id), ti);
            fc = sa1k_test_fchar(skin_of(id));
            hidden += sa1_capture_hidden(sa1_character_capture(g_ctx, id)) != 0;
            tree = sa1k_test_file_pose(g_ctx, skin_of(id), D, SK_FILE_NODES_MAX);
            if (fc != NULL && fc->ball_have) {
                balls++;
            }
            if (tree < 0 || fc == NULL) {
                prev_tree = tree;
                continue;
            }
            {
                /* a row whose motion keys a limb's position or any scale draws Sonic's limb lengths; the file keeps its own (here Sonic's own offsets: fit 2.5) */
                int keyed = 0, clean, ds, link, landing;
                const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
                int32_t row = fc->last_row;
                double pw = 0.0, pa = 0.0;
                int pn = -1;
                if (row >= 0 && (uint32_t)row < cs->num_actions && cs->actions[row].status == SA1_ACTION_OK && cs->actions[row].motion >= 0) {
                    const sa1_motion *mo = &SA1_VEC(cs->motions, sa1_motion)[cs->actions[row].motion];
                    uint32_t q;
                    for (q = 0; q < mo->num_nodes; q++) {
                        keyed |= (q >= 1u && mo->nodes[q].num_pos != 0u) || mo->nodes[q].num_scl != 0u;
                    }
                }
                if (tree == (int32_t)SK_TREE_CURLED) {
                    /* the CURLED file in the world's curled rows: curled node k at the world's drawn matrix of body node k - 1 (the capture files the curled draws
                       under the body's numbers). Script 2 only: with the upgrades shown the world draws the worn shoes and ring at their own rests and offsets, which
                       a file skin keeps its plain parts against (RM.2's rest fix; beta 1b draws no upgrade piece) */
                    curled++;
                    if (pass == 1 && fc->last_steady && !fc->last_linking && !keyed) {
                        curled_cmp++;
                        for (n = 1; n < 74u; n++) {
                            double t, a;
                            if (!ti->have[n - 1u]) {
                                continue;
                            }
                            t = place_of(D[n], ti->mtx[n - 1u]);
                            a = ang_between(D[n], ti->mtx[n - 1u]);
                            if (t > worst_c_t) {
                                worst_c_t = t;
                                c_row = row;
                            }
                            if (a > worst_c_a) {
                                worst_c_a = a;
                            }
                        }
                    }
                    prev_tree = tree;
                    continue;
                }
                for (n = 0; n < 73u; n++) {
                    double t, a;
                    /* script 1 shows the upgrades: the nodes the worn pieces replace (the cuff 29, the shoes and toes 52, 53, 62, 63) are drawn from the worn
                       objects' own rests and offsets there, so they are compared in script 2 only */
                    if (!ti->have[n] || (pass == 0 && (n == 29u || n == 52u || n == 53u || n == 62u || n == 63u))) {
                        continue;
                    }
                    t = place_of(D[n], ti->mtx[n]);
                    a = ang_between(D[n], ti->mtx[n]);
                    if (t > pw) {
                        pw = t;
                        pn = (int)n;
                    }
                    if (a > pa) {
                        pa = a;
                    }
                }
                clean = fc->last_steady && fc->eval_used == 1 && !keyed;
                ds = fc->last_steady && !fc->last_linking && !keyed && fc->eval_used != 1;
                link = (fc->last_linking || fc->eval_used != 1) && !keyed;
                landing = pass == 1 && (prev_tree == (int32_t)SK_TREE_CURLED || prev_tree == -1) && !keyed;
                if (clean) {
                    steady++;
                    if (pa > worst_a) {
                        worst_a = pa;
                    }
                    if (pw > worst_t) {
                        worst_t = pw;
                        worst_row = row;
                        worst_node = pn;
                        worst_pair = p;
                    }
                } else if (link) {
                    links++;
                    if (pw > worst_link_t) {
                        worst_link_t = pw;
                        link_node = pn;
                        link_row = row;
                    }
                } else if (pw > worst_keyed) {
                    worst_keyed = pw;
                    keyed_row = row;
                }
                if (ds) {
                    ds_pairs++;
                    ds_over += pw > 1e-4;
                    if (pw > worst_ds) {
                        worst_ds = pw;
                        ds_pair = p;
                    }
                }
                if (landing) {
                    landings++;
                    if (pw > worst_land) {
                        worst_land = pw;
                    }
                }
            }
            prev_tree = tree;
        }
        sa1_character_destroy(g_ctx, id);
    }
    CHECK(steady > 150 && worst_a < 0.001 && worst_t < 1e-4, "SF2 every node the world drew (welds included) of the file at the world's own matrix in each steady pair "
          "whose drawn row the evaluation agrees with, rows without limb position or scale keys: %d pairs, worst turn %.6f degrees, worst place %.6f units (row %d, "
          "node %d, pair %d; gate 0.001 degrees, 0.0001 units)", steady, worst_a, worst_t, worst_row, worst_node, worst_pair);
    CHECK(links > 0 && worst_link_t < 0.1, "SF2 the link pairs and the pairs whose drawn row the world does not show as it is (D12, fitted): %d pairs, worst place %.4f "
          "units at node %d, row %d (gate 0.1)", links, worst_link_t, link_node, link_row);
    CHECK(ds_pairs > 0 && worst_ds < 0.1, "SF2 [r1b-verify-lib V1] the pairs the world calls steady while the display still blends (their evaluation disagrees): %d pairs, "
          "%d over 0.0001, worst place %.4f units (pair %d; D12's fit, gate 0.1)", ds_pairs, ds_over, worst_ds, ds_pair);
    CHECK(landings > 0 && worst_land < 0.1, "SF2 [r1b-verify-lib V1] script 2's first body pair after a jump (a curled or ball pair before it): %d pairs, worst place %.4f "
          "units (D12 from the body's own last pose, gate 0.1)", landings, worst_land);
    CHECK(curled_cmp > 10 && worst_c_t < 1e-4 && worst_c_a < 0.001, "SF2 the CURLED file in the world's steady curled rows at the world's own curled draw: %d pairs of %d, "
          "worst place %.6f units, turn %.6f degrees (row %d; gate 0.0001 units, 0.001 degrees)", curled_cmp, curled, worst_c_t, worst_c_a, c_row);
    /* 1.0.0-beta2 (b2-1c-lib): beta 1c draws the game's upgrade pieces on a body that fits them (R-U2 (3), the word auto: "Sonic as a file" fits exactly), so with
       the upgrades shown the triangles of Sonic's own models on the skin are those pieces (in pairs whose read-out says so); with the UPG field 2 ("no piece at
       all", SA1_SKIN_ANIM_UPG_SHIFT) none, as beta 1b drew it */
    {
        uint32_t off_tris = 0, game_pairs = 0, game_pairs_off = 0, plain_tris = 0;
        sf8_count(&s.d, SA1_SKIN_ANIM_NO_PLANT | SA1_SKIN_ANIM_NO_STITCH, &plain_tris, &game_pairs);
        sf8_count(&s.d, SA1_SKIN_ANIM_NO_PLANT | SA1_SKIN_ANIM_NO_STITCH | (2u << SA1_SKIN_ANIM_UPG_SHIFT), &off_tris, &game_pairs_off);
        CHECK(off_tris == 0u && game_pairs_off == 0u && (own_tris == 0u || game_pairs > 0u),
              "SF8 with the Crystal Ring and the Light Speed Shoes shown: the UPG field 2 (no piece) draws no triangle of Sonic's own models on the skin (%u, %u pairs "
              "with the game's pieces); by default %u triangles of them (SF2's run; %u in a run of its own), the game's own pieces in %u pairs (R-U2 3, a body that fits)",
              (unsigned)off_tris, (unsigned)game_pairs_off, (unsigned)own_tris, (unsigned)plain_tris, (unsigned)game_pairs);
    }
    printf("  info  SF2 rows keying a limb's position or a scale (the file keeps its own lengths): worst place %.4f (row %d); ball pairs %d, curled pairs %d, hidden "
           "pairs %d\n", worst_keyed, keyed_row, balls, curled, hidden);
    hmix(&steady, sizeof steady);
    hmix(&links, sizeof links);
    sa1_skin_release(g_ctx, s.id);
    fs_free(&s);
    free(ti);
}

/* ---- built files: the edits a test makes to Sonic's own figure (in memory) --------------------------------------------------------------------------- */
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

/* the head turned up by arg BAMS about node 22 (a Super head that rises more) */
static void ed_head(gm *m, int arg)
{
    if (m->fig.num_nodes > 22u) {
        m->nodes[22].ang[2] += arg;
    }
}

/* only 4 meshed nodes, untextured: an aura's shape */
static void ed_aura(gm *m, int arg)
{
    uint32_t i, kept = 0, k;
    (void)arg;
    for (i = 0; i < m->fig.num_nodes; i++) {
        if (m->nodes[i].model >= 0) {
            if (kept < 4u) {
                kept++;
            } else {
                m->nodes[i].model = -1;
            }
        }
    }
    for (i = 0; i < m->fig.num_models; i++) {
        for (k = 0; k < m->models[i].num_mats; k++) {
            ((mb_material *)(uintptr_t)m->models[i].mats)[k].attr &= ~MB_USE_TEXTURE;
        }
    }
}

/* no mesh at all (an empty curled body) */
static void ed_empty(gm *m, int arg)
{
    uint32_t i;
    (void)arg;
    for (i = 0; i < m->fig.num_nodes; i++) {
        m->nodes[i].model = -1;
    }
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

/* UNIT_POS over node arg's stored offset (SF3: never read) */
static void ed_unit_pos(gm *m, int arg)
{
    if ((uint32_t)arg < m->fig.num_nodes) {
        m->nodes[arg].flags |= SA1_EVAL_UNIT_POS | SA1_EVAL_UNIT_ANG;
    }
}

static int build_edit(uint32_t addr, const char *label, gm_edit_fn fn, int arg, mb_file *out)
{
    sa1_character_id id = 0;
    gw g;
    int r;
    if (create(NULL, &id) != SA1_OK) {
        return -1;
    }
    g.w = sa1_character_world(g_ctx, id);
    r = gm_build_edit(&g, addr | 0x80000000u, label, fn, arg, out);
    sa1_character_destroy(g_ctx, id);
    return r;
}

/* ---- SF1, SP2: a skin's report and its archive --------------------------------------------------------------------------------------------------- */
static void test_sf1_sp2(void)
{
    fskin s;
    sa1_skin_report *rep = (sa1_skin_report *)calloc(1, sizeof *rep);
    uint32_t k, n = 0, missing = 0, sizes = 0, names = 0, texels = 0;
    const char *aname = NULL;
    sa1_status st;
    printf("SF1, SP2 the report of a skin from files; its archive without pictures\n");
    fs_init(&s, "sf1");
    {
        mb_file a = mf_copy(&g_body), b = mf_copy(&g_ball);
        fs_add(&s, "models/a_body.sa1mdl", &a);
        fs_add(&s, "models/b_ball.sa1mdl", &b);
    }
    rep->struct_size = sizeof *rep;
    st = sa1_skin_preload(g_ctx, &s.d, rep);
    CHECK(st == SA1_OK && rep->slot < 16u && rep->archive == SA1_ARCHIVE_SKIN_FIRST + rep->slot && rep->fault == SA1_SKIN_FAULT_NONE,
          "SF1 sa1_skin_preload: %s, slot %u, archive %u, generation %u", sa1_status_string(st), (unsigned)rep->slot, (unsigned)rep->archive, (unsigned)rep->generation);
    CHECK(rep->num_files == 2u && rep->file[0].role == SA1_SKIN_ROLE_BODY && rep->file[1].role == SA1_SKIN_ROLE_BALL && rep->file[0].nodes == g_body.nodes &&
          rep->file[0].shape == g_body.shape && rep->file[0].points == g_body.draw_points && rep->file[0].triangles == g_body.draw_tris &&
          (rep->roles_drawn & ((1u << SA1_SKIN_ROLE_BODY) | (1u << SA1_SKIN_ROLE_BALL))) == ((1u << SA1_SKIN_ROLE_BODY) | (1u << SA1_SKIN_ROLE_BALL)),
          "SF1 the report's numbers are the builder's: nodes %u / %u, shape %08X / %08X, vertices %u / %u, triangles %u / %u; roles drawn %X",
          (unsigned)rep->file[0].nodes, (unsigned)g_body.nodes, (unsigned)rep->file[0].shape, (unsigned)g_body.shape, (unsigned)rep->file[0].points,
          (unsigned)g_body.draw_points, (unsigned)rep->file[0].triangles, (unsigned)g_body.draw_tris, (unsigned)rep->roles_drawn);
    /* SP2: dense positions, one checkerboard per used number */
    if (st == SA1_OK && sa1_texture_archive(g_ctx, SA1_CHAR_SONIC, rep->archive, &aname, &n) == SA1_OK) {
        for (k = 0; k < n; k++) {
            sa1_texture_info ti;
            memset(&ti, 0, sizeof ti);
            ti.struct_size = sizeof ti;
            if (sa1_texture_get(g_ctx, SA1_CHAR_SONIC, rep->archive, k, &ti) != SA1_OK) {
                continue;
            }
            sizes += ti.width == 64u && ti.height == 64u;
            names += strstr(ti.name, "_missing") != NULL && ti.name[0] == 's';
            if (ti.rgba != NULL && ti.width == 64u) {
                const uint8_t *a0 = ti.rgba, *a8 = ti.rgba + 4u * 8u;
                texels += a0[0] == 0xFFu && a0[1] == 0x00u && a0[2] == 0xFFu && a0[3] == 0xFFu && a8[0] == 0u && a8[1] == 0u && a8[2] == 0u && a8[3] == 0xFFu;
            }
        }
    }
    for (k = 0; k < rep->num_pics && k < SA1_SKIN_TEX_MAX; k++) {
        missing += rep->pic[k].fill == SA1_SKIN_MISSING_CHECKER;
    }
    CHECK(n != 0u && n == rep->num_pics && missing == n && sizes == n && names == n && texels == n,
          "SP2 no pictures handed: archive %u holds %u positions (the report: %u), %u checkerboards of 64 x 64 (magenta at 0, black at 8: %u), named s<set>n<number>_missing: %u",
          (unsigned)rep->archive, (unsigned)n, (unsigned)rep->num_pics, (unsigned)missing, (unsigned)texels, (unsigned)names);
    st = sa1_skin_preload(g_ctx, &s.d, rep);
    CHECK(st == SA1_OK && rep->slot < 16u, "SF1 a second preload of the same id answers the loaded skin: %s, slot %u", sa1_status_string(st), (unsigned)rep->slot);
    /* T10: the pictures made again in place (missing pictures white now), generation + 1, the same slot and archive */
    {
        uint32_t gen0 = rep->generation, slot0 = rep->slot, whites = 0, n2 = 0;
        fskin w = s;
        w.d.file = &w.fd;
        w.fd.files = NULL;
        w.fd.num_files = 0;
        w.fd.missing = SA1_SKIN_MISSING_WHITE;
        st = sa1_skin_pictures(g_ctx, &w.d, rep);
        if (st == SA1_OK && sa1_texture_archive(g_ctx, SA1_CHAR_SONIC, rep->archive, &aname, &n2) == SA1_OK) {
            for (k = 0; k < n2; k++) {
                sa1_texture_info ti;
                memset(&ti, 0, sizeof ti);
                ti.struct_size = sizeof ti;
                if (sa1_texture_get(g_ctx, SA1_CHAR_SONIC, rep->archive, k, &ti) == SA1_OK && ti.rgba != NULL && ti.rgba[0] == 0xFFu && ti.rgba[1] == 0xFFu &&
                    ti.rgba[2] == 0xFFu) {
                    whites++;
                }
            }
        }
        CHECK(st == SA1_OK && rep->generation == gen0 + 1u && rep->slot == slot0 && n2 == n && whites == n2,
              "SF1 T10 sa1_skin_pictures (missing: white): %s, generation %u (was %u), slot %u, %u of %u positions white", sa1_status_string(st),
              (unsigned)rep->generation, (unsigned)gen0, (unsigned)rep->slot, (unsigned)whites, (unsigned)n2);
        /* missing 2: Sonic's own Dreamcast pictures (H4), named _sonic */
        w.fd.missing = SA1_SKIN_MISSING_BASE;
        st = sa1_skin_pictures(g_ctx, &w.d, rep);
        whites = 0;
        if (st == SA1_OK && sa1_texture_archive(g_ctx, SA1_CHAR_SONIC, rep->archive, &aname, &n2) == SA1_OK) {
            for (k = 0; k < n2; k++) {
                sa1_texture_info ti;
                memset(&ti, 0, sizeof ti);
                ti.struct_size = sizeof ti;
                if (sa1_texture_get(g_ctx, SA1_CHAR_SONIC, rep->archive, k, &ti) == SA1_OK && strstr(ti.name, "_sonic") != NULL) {
                    whites++;
                }
            }
        }
        CHECK(st == SA1_OK && rep->generation == gen0 + 2u && whites == n2 && n2 == n, "SF1 T10 missing 2 (Sonic's own pictures): %s, generation %u, %u of %u named _sonic",
              sa1_status_string(st), (unsigned)rep->generation, (unsigned)whites, (unsigned)n2);
    }
    CHECK(sa1_skin_release(g_ctx, s.id) == SA1_OK, "SF1 released (nothing wears it)");
    hmix(&rep->parts, sizeof rep->parts);
    fs_free(&s);
    free(rep);
}

/* ---- SF6 / SF13: roles by measure, the votes, the order ---------------------------------------------------------------------------------------------- */
static void test_sf6(void)
{
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    fskin s;
    sa1_skin_report *rep = (sa1_skin_report *)calloc(1, sizeof *rep);
    mb_file f[8];
    mb_kit cube;
    int r = 0;
    sa1_status st;
    printf("SF6 / SF13 roles by measure\n");
    memset(f, 0, sizeof f);
    r |= build_edit(cs->main_object_addr, "aa", NULL, 0, &f[0]);
    r |= build_edit(cs->main_object_addr, "ab", NULL, 0, &f[1]);
    r |= build_edit(cs->main_object_addr, NULL, ed_aura, 0, &f[2]);
    r |= build_edit(cs->actions[14].object_addr, NULL, ed_empty, 0, &f[3]);
    r |= build_edit(cs->actions[32].object_addr, NULL, NULL, 0, &f[4]);
    r |= build_edit(cs->actions[32].object_addr, NULL, NULL, 0, &f[5]);
    r |= build_edit(cs->main_object_addr, NULL, ed_head_file, 0, &f[6]);
    r |= mb_kit_cube(&cube, 3) != 0 || mb_build(&cube.fig, &f[7]) != 0;
    if (r) {
        CHECK(0, "SF6 the built files");
        free(rep);
        return;
    }
    fs_init(&s, "sf6");
    fs_add(&s, "a.sa1mdl", &f[0]);
    fs_add(&s, "b.sa1mdl", &f[1]);
    fs_add(&s, "c_aura.sa1mdl", &f[2]);
    fs_add(&s, "d_curled.sa1mdl", &f[3]);
    fs_add(&s, "e_ball.sa1mdl", &f[4]);
    fs_add(&s, "f_ball.sa1mdl", &f[5]);
    fs_add(&s, "g_head.sa1mdl", &f[6]);
    fs_add(&s, "h_cube.sa1mdl", &f[7]);
    rep->struct_size = sizeof *rep;
    st = sa1_skin_check(g_ctx, &s.d, rep);
    CHECK(st == SA1_OK && rep->file[0].role == SA1_SKIN_ROLE_BODY && rep->file[1].role == SA1_SKIN_ROLE_SUPER_BODY && rep->file[1].told == SA1_SKIN_TOLD_ORDER &&
          rep->file[2].role == SA1_SKIN_ROLE_AURA && rep->file[3].role == SA1_SKIN_ROLE_CURLED && rep->file[4].role == SA1_SKIN_ROLE_BALL &&
          rep->file[5].role == SA1_SKIN_ROLE_SUPER_BALL && rep->file[6].role == SA1_SKIN_ROLE_HEAD && rep->file[7].role == SA1_SKIN_ROLE_OTHER,
          "SF6 two equal bodies: the first BODY, the second SUPER_BODY told by order (%u); an aura, an empty curled body, two balls by order, a head, a cube OTHER: "
          "roles %u %u %u %u %u %u %u %u", (unsigned)rep->file[1].told, (unsigned)rep->file[0].role, (unsigned)rep->file[1].role, (unsigned)rep->file[2].role,
          (unsigned)rep->file[3].role, (unsigned)rep->file[4].role, (unsigned)rep->file[5].role, (unsigned)rep->file[6].role, (unsigned)rep->file[7].role);
    /* 1.0.0-beta2 (b2-1c-lib): the Super body and the aura are kept now (D-1c-5) and count as drawn when their lane draws them (the skin turns Super; the parts
       loaded), else unused: each in exactly one of the two sets. The head (the body has its own) and the empty curled body stay unused as in beta 1b */
    CHECK((rep->roles_drawn & (1u << SA1_SKIN_ROLE_HEAD)) == 0u &&
          (((rep->roles_drawn >> SA1_SKIN_ROLE_SUPER_BODY) ^ (rep->roles_unused >> SA1_SKIN_ROLE_SUPER_BODY)) & 1u) != 0u &&
          (((rep->roles_drawn >> SA1_SKIN_ROLE_AURA) ^ (rep->roles_unused >> SA1_SKIN_ROLE_AURA)) & 1u) != 0u &&
          rep->curled_parts == 0u && rep->head_used == 0u,
          "SF6 the body and the ball drawn; the Super body and the aura each drawn or unused (beta 1c: by their lanes), the empty curled body and the head (the body has "
          "its own) told and unused: drawn %X, unused %X", (unsigned)rep->roles_drawn, (unsigned)rep->roles_unused);
    /* SF13: the votes order two bodies the measure cannot tell: three action items naming the second's root */
    {
        sa1_skin_item it[3];
        sa1_skin_item_info io[3];
        uint32_t k;
        for (k = 0; k < 3u; k++) {
            it[k].kind = SA1_SKIN_ITEM_ACTION;
            it[k].index = 100u + k;
            it[k].label = "ab";
            it[k].label_len = 2;
        }
        s.fd.items = it;
        s.fd.num_items = 3;
        s.fd.items_out = io;
        st = sa1_skin_check(g_ctx, &s.d, rep);
        CHECK(st == SA1_OK && rep->file[1].role == SA1_SKIN_ROLE_BODY && rep->file[0].role == SA1_SKIN_ROLE_SUPER_BODY && rep->file[1].told == SA1_SKIN_TOLD_HOST &&
              rep->file[1].votes_action == 3u && rep->items_found == 3u && io[0].file == 1u && io[0].node == 0u,
              "SF13 the data INI's votes order them: the second is BODY (told %u, %u action votes), %u of 3 items found in file %u node %u", (unsigned)rep->file[1].told,
              (unsigned)rep->file[1].votes_action, (unsigned)rep->items_found, (unsigned)io[0].file, (unsigned)io[0].node);
        s.fd.items = NULL;
        s.fd.num_items = 0;
        s.fd.items_out = NULL;
    }
    /* SF13: the head rise tells them apart (the measure wins over the order) */
    {
        mb_file hi;
        double eq0, eq1;
        if (build_edit(cs->main_object_addr, NULL, ed_head, 0x1000, &hi) == 0) {
            mb_file_free(&s.mf[0]);
            s.mf[0] = hi;
            s.files[0].bytes = hi.data;
            s.files[0].size = hi.size;
            st = sa1_skin_check(g_ctx, &s.d, rep);
            eq0 = rep->file[0].head_rise;
            eq1 = rep->file[1].head_rise;
            CHECK(st == SA1_OK && fabs(eq0 - eq1) >= 10.0 && rep->file[eq0 < eq1 ? 0 : 1].role == SA1_SKIN_ROLE_BODY &&
                  rep->file[eq0 < eq1 ? 1 : 0].role == SA1_SKIN_ROLE_SUPER_BODY && rep->file[0].told == SA1_SKIN_TOLD_MEASURE,
                  "SF13 a head turned 22.5 degrees: head rises %.1f and %.1f: the lower BODY, the higher SUPER_BODY, told by measure", eq0, eq1);
        }
    }
    /* no BODY: refused, fault FILES */
    {
        fskin t;
        fs_init(&t, "sf6none");
        t.fd.files = s.files + 4;
        t.fd.num_files = 3;
        st = sa1_skin_check(g_ctx, &t.d, rep);
        CHECK(st == SA1_ERR_UNSUPPORTED && rep->fault == SA1_SKIN_FAULT_FILES && strstr(rep->reason, "73-joint") != NULL,
              "SF6 no body: %s, fault %u: \"%s\"", sa1_status_string(st), (unsigned)rep->fault, rep->reason);
    }
    fs_free(&s);
    mb_kit_free(&cube);
    free(rep);
}

/* ---- SF5: slots, release, generation; the host's faults ----------------------------------------------------------------------------------------------- */
static void test_sf5(void)
{
    fskin s;
    sa1_skin_report *rep = (sa1_skin_report *)calloc(1, sizeof *rep);
    sa1_character_id id = 0;
    char ids[20][16];
    uint32_t k, slot_a, gen_a, loaded = 0;
    sa1_status st;
    printf("SF5 slots, release, generation\n");
    rep->struct_size = sizeof *rep;
    fs_init(&s, "sf5a");
    {
        mb_file a = mf_copy(&g_body);
        fs_add(&s, "a.sa1mdl", &a);
    }
    st = sa1_skin_preload(g_ctx, &s.d, rep);
    slot_a = rep->slot;
    gen_a = rep->generation;
    CHECK(st == SA1_OK, "SF5 preload a: slot %u, generation %u", (unsigned)slot_a, (unsigned)gen_a);
    st = create(&s.d, &id);
    CHECK(st == SA1_OK && sa1_skin_release(g_ctx, s.id) == SA1_ERR_UNSUPPORTED, "SF5 a worn skin is not released: %s", sa1_last_error(g_ctx));
    sa1_character_destroy(g_ctx, id);
    CHECK(sa1_skin_release(g_ctx, s.id) == SA1_OK && sa1_skin_release(g_ctx, s.id) == SA1_ERR_NOT_FOUND, "SF5 released once nothing wears it; again: not found");
    st = sa1_skin_preload(g_ctx, &s.d, rep);
    CHECK(st == SA1_OK && rep->slot == slot_a && rep->generation == gen_a + 1u, "SF5 loaded again: the same lowest slot %u, generation %u (was %u)", (unsigned)rep->slot,
          (unsigned)rep->generation, (unsigned)gen_a);
    {
        fskin z;
        fs_init(&z, "sf5unknown");
        st = sa1_skin_preload(g_ctx, &z.d, rep);
        CHECK(st == SA1_ERR_NOT_LOADED && rep->fault == SA1_SKIN_FAULT_HOST, "SF5 no files, not loaded: %s, fault %u", sa1_status_string(st), (unsigned)rep->fault);
        fs_init(&z, "sf5a");
        st = create(&z.d, &id);
        CHECK(st == SA1_OK, "SF5 no files, loaded: worn, nothing read (%s)", sa1_status_string(st));
        sa1_character_destroy(g_ctx, id);
    }
    /* fill every slot: the 17th is not now */
    for (k = 0; k < 20u; k++) {
        fskin t;
        mb_file a = mf_copy(&g_ball);
        mb_file b = mf_copy(&g_body);
        snprintf(ids[k], sizeof ids[k], "sf5f%u", (unsigned)k);
        fs_init(&t, ids[k]);
        fs_add(&t, "a.sa1mdl", &b);
        fs_add(&t, "b.sa1mdl", &a);
        g_quiet = 1;
        st = sa1_skin_preload(g_ctx, &t.d, rep);
        g_quiet = 0;
        fs_free(&t);
        if (st != SA1_OK) {
            break;
        }
        loaded++;
    }
    CHECK(st == SA1_ERR_LIMIT && rep->fault == SA1_SKIN_FAULT_NOT_NOW && loaded >= 10u, "SF5 %u more loaded, then %s, fault %u (not now)", (unsigned)loaded,
          sa1_status_string(st), (unsigned)rep->fault);
    for (k = 0; k < loaded; k++) {
        sa1_skin_release(g_ctx, ids[k]);
    }
    CHECK(sa1_skin_release(g_ctx, s.id) == SA1_OK, "SF5 every skin of the test released");
    /* the host's faults: a long name, a bad role, a bad item */
    {
        static char longname[300];
        memset(longname, 'a', sizeof longname - 1u);
        s.files[0].name = longname;
        st = sa1_skin_check(g_ctx, &s.d, rep);
        CHECK(st == SA1_ERR_INVALID_ARGUMENT && rep->fault == SA1_SKIN_FAULT_HOST, "SF5 a file name of 299 bytes: %s, fault HOST", sa1_status_string(st));
        s.files[0].name = "a.sa1mdl";
        s.d.base_kind = SA1_CHAR_TAILS;
        st = sa1_skin_check(g_ctx, &s.d, rep);
        CHECK(st == SA1_ERR_UNSUPPORTED && rep->fault == SA1_SKIN_FAULT_HOST, "SF5 base_kind 1: %s", sa1_status_string(st));
        s.d.base_kind = SA1_CHAR_SONIC;
    }
    fs_free(&s);
    free(rep);
}

/* ---- SF3: the ignore bits are never read; SF7 the draws; SF11 the 60 Hz frames ---------------------------------------------------------------------- */
static uint32_t skin_tris(const sa1_render *r, uint32_t arch)
{
    uint32_t i, n = 0;
    for (i = 0; r != NULL && r->draws != NULL && i < r->num_draws; i++) {
        if (r->draws[i].prim == SA1_PRIM_TRIANGLES && r->draws[i].archive == (int32_t)arch) {
            n += r->draws[i].count;
        }
    }
    return n;
}

static uint32_t skin_tris_of(const sa1_render *r, uint32_t arch)
{
    return skin_tris(r, arch);
}

static double skin_low(const sa1_render *r, uint32_t arch)
{
    uint32_t i, k;
    double lo = 1e30;
    for (i = 0; r != NULL && r->draws != NULL && i < r->num_draws; i++) {
        const sa1_draw *d = &r->draws[i];
        if (d->prim != SA1_PRIM_TRIANGLES || d->archive != (int32_t)arch) {
            continue;
        }
        for (k = 0; k < 3u * d->count; k++) {
            double z = (double)r->positions[3u * (3u * d->first) + 3u * k + 2u] / 4.0;
            if (z < lo) {
                lo = z;
            }
        }
    }
    return lo;
}

static void test_sf3_sf7_sf11(void)
{
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    fskin a, b;
    mb_file up;
    sa1_character_id ia = 0, ib = 0;
    static double DA[SK_FILE_NODES_MAX][12], DB[SK_FILE_NODES_MAX][12];
    double worst = 0.0, low_hi = -1e30, low_lo = 1e30, worst_60 = 0.0, ms = 0.0, plant_worst = 0.0;
    int p, blink = 0, shown = 0, balls = 0, stand = 0, frames = 0, nonfinite = 0;
    uint32_t arch = 0;
    sa1_skin_frame_info fi;
    printf("SF3 UNIT_POS / UNIT_ANG over stored values never read; SF7 the draws; SF11 the 60 Hz frames\n");
    if (build_edit(cs->main_object_addr, NULL, ed_unit_pos, 52, &up) != 0) {
        CHECK(0, "SF3 the file");
        return;
    }
    fs_init(&a, "sf3plain");
    fs_init(&b, "sf3unit");
    {
        mb_file x = mf_copy(&g_body), y = mf_copy(&g_ball);
        fs_add(&a, "a.sa1mdl", &x);
        fs_add(&a, "b.sa1mdl", &y);
        fs_add(&b, "a.sa1mdl", &up);
    }
    if (create(&a.d, &ia) != SA1_OK || create(&b.d, &ib) != SA1_OK) {
        CHECK(0, "SF3 the worlds: %s", sa1_last_error(g_ctx));
        fs_free(&a);
        fs_free(&b);
        return;
    }
    sa1_character_skin_archive(g_ctx, ia, &arch);
    sa1_character_add_rings(g_ctx, ia, 20);
    sa1_character_add_rings(g_ctx, ib, 20);
    for (p = 0; p < 560; p++) {
        float sy;
        uint32_t bt = script(p, &sy, ia), n;
        const sa1_render *r = NULL;
        clock_t c0;
        script(p, &sy, ib);
        if (p == 470) {
            sa1_damage dm;
            memset(&dm, 0, sizeof dm);
            dm.struct_size = sizeof dm;
            sa1_character_damage(g_ctx, ia, &dm);
            sa1_character_damage(g_ctx, ib, &dm);
        }
        tick(ia, sy, bt);
        tick(ib, sy, bt);
        sa1_character_render(g_ctx, ib, 1.0f, &r);
        sa1_character_render(g_ctx, ia, 1.0f, &r);
        if (sa1k_test_file_pose(g_ctx, skin_of(ia), DA, SK_FILE_NODES_MAX) >= 0 && sa1k_test_file_pose(g_ctx, skin_of(ib), DB, SK_FILE_NODES_MAX) >= 0) {
            for (n = 0; n < 73u; n++) {
                double d = fabs(DA[n][3] - DB[n][3]) + fabs(DA[n][7] - DB[n][7]) + fabs(DA[n][11] - DB[n][11]);
                if (d > worst) {
                    worst = d;
                }
            }
        }
        memset(&fi, 0, sizeof fi);
        fi.struct_size = sizeof fi;
        if (sa1_character_skin_frame(g_ctx, ia, &fi) == SA1_OK) {
            shown += fi.parts != 0u;
            balls += fi.ball != 0u;
            if (p >= 470 && p < 520 && fi.parts == 0u && !fi.ball) {
                blink++;
            }
        }
        if (p >= 10 && p < 28) {
            double lo = skin_low(r, arch);
            stand++;
            if (lo > low_hi) {
                low_hi = lo;
            }
            if (lo < low_lo) {
                low_lo = lo;
            }
            /* 1.0.0-beta1b2 (gsa1_100_jitter.md 5.3 SF7 per mode): the default puts the feet where Sonic's own are; for Sonic's own models as a file the target and the shift are 0 */
#if defined(SA1_API_SKIN_SMOOTH)
            if (fabs((double)fi.plant_target) > plant_worst) {
                plant_worst = fabs((double)fi.plant_target);
            }
#endif
            if (fabs((double)fi.plant_shift) > plant_worst) {
                plant_worst = fabs((double)fi.plant_shift);
            }
        }
        /* SF11: frames between two pairs */
        if (p > 5) {
            int sub;
            for (sub = 1; sub < 4; sub++) {
                const sa1_render *rm = NULL;
                uint32_t i, k;
                c0 = clock();
                sa1_character_render(g_ctx, ia, 0.25f * (float)sub, &rm);
                ms += 1000.0 * (double)(clock() - c0) / CLOCKS_PER_SEC;
                frames++;
                for (i = 0; rm != NULL && rm->draws != NULL && i < rm->num_draws; i++) {
                    const sa1_draw *d = &rm->draws[i];
                    if (d->prim != SA1_PRIM_TRIANGLES || d->archive != (int32_t)arch) {
                        continue;
                    }
                    for (k = 0; k < 9u * d->count; k++) {
                        float v = rm->positions[9u * d->first + k];
                        if (!isfinite(v)) {
                            nonfinite++;
                        }
                    }
                }
                (void)worst_60;
            }
        }
        hmix(&fi.parts, sizeof fi.parts);
    }
    CHECK(worst < 1e-6, "SF3 UNIT_POS and UNIT_ANG set over node 52's stored offset and angles change nothing drawn: the largest difference %.9f units over 560 pairs", worst);
    CHECK(shown > 300 && balls > 5 && blink > 0, "SF7 the file skin drawn in %d pairs, its ball in %d, a hit's blink draws nothing in %d pairs", shown, balls, blink);
    CHECK(stand > 0 && plant_worst <= 1e-4, "SF7 the plant's default (feet like Sonic's own, the owner's answer 44) on Sonic's own models: target and shift at most %.2e units at a stand (1e-4), its lowest "
          "point there Sonic's own: %.3f to %.3f units over the floor (PLANT_FLOOR's rule, 0.08 at a stand: JF2)", plant_worst, low_lo, low_hi);
    CHECK(frames > 1000 && nonfinite == 0, "SF11 %d frames between pairs (alpha 0.25, 0.5, 0.75): every vertex finite (%d not), %.3f ms a frame", frames, nonfinite,
          frames ? ms / frames : 0.0);
    sa1_character_destroy(g_ctx, ia);
    sa1_character_destroy(g_ctx, ib);
    sa1_skin_release(g_ctx, a.id);
    sa1_skin_release(g_ctx, b.id);
    fs_free(&a);
    fs_free(&b);
}

/* ---- round 1.0.0-beta1b2 (lane jit-plant; sadc docs/research/gsa1_100_jitter.md 4.2, 4.4, 5.1-5.3 with its Review R.3; the owner's answers 44-48) ----------------------------------
 * skin_test.c's measure (JS1, the same code: sm_*), as Garry's Mod calls libsa1 (tick(dt), render(-1)), every character in lockstep, at 60-165 Hz and U:
 *   JF1 Sonic as a file (his own models: T = 0 by construction) worn with the plant on by default, with NO_PLANT and with NO_PLANT | NO_STITCH (S-GOLD-F: beta 1b's draws byte for
 *       byte), and plain Sonic: z and v of the default within 1.00 +- 0.05 of plain Sonic's, p and a of Sonic as a file with NO_PLANT | NO_STITCH (equal to plain Sonic's on z and v: the
 *       proxy of his parts); |S| at most 1e-4 every pair; the draw within 1e-4 of its NO_PLANT draw every frame. A made file (legs 1.2 times as long): GJ1 its default against itself with
 *       NO_PLANT (z, p, a <= 1.10, the floor of a nearly still row as JS1's), the plant's resets only on events
 *   JF2 the made file's feet: by default where Sonic's are (skin lowest minus plain Sonic's lowest every ground frame: |mean| <= 0.10, p95 <= 0.30 per row class); PLANT_FLOOR at a stand
 *       within 0.08 of the floor (SF7's rule, kept for that mode)
 *   JF3 (F4) a made file with a mesh at a node the world draws no model on (posed by libsa1's own evaluation or D12's link fit): its turn jerk in rows 9-13 at most 1.10 x that of the
 *       meshed node below it that it follows; the pose source (sk_fchar.eval_used) never switches inside a steady row */
#define SM_ROWS 9
static const char *const k_sm_row[SM_ROWS] = { "stand 0-8", "walk 9", "jog 10-11", "run 12-13", "turn", "stop", "jump, land", "spin dash", "other" };
#define SM_OTHER 8
#define SM_RATES 7
static const int k_sm_hz[SM_RATES] = { 60, 75, 100, 120, 144, 165, 0 };
#define SM_MAXP 64
#define SM_PAIRS 540

typedef struct sm_vec {
    double *v;
    long n, cap;
} sm_vec;

static void sm_push(sm_vec *s, double x)
{
    if (s->n == s->cap) {
        s->cap = s->cap ? 2 * s->cap : 256;
        s->v = (double *)realloc(s->v, (size_t)s->cap * sizeof(double));
    }
    s->v[s->n++] = x;
}

static int sm_cmp(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

/* the q-quantile (0..1) of s (sorted in place); 0 when empty */
static double sm_q(sm_vec *s, double q)
{
    long k;
    if (s->n == 0) {
        return 0.0;
    }
    qsort(s->v, (size_t)s->n, sizeof(double), sm_cmp);
    k = (long)floor(q * (double)(s->n - 1) + 0.5);
    return s->v[k < 0 ? 0 : (k >= s->n ? s->n - 1 : k)];
}

static double sm_mean(const sm_vec *s)
{
    double t = 0.0;
    long i;
    for (i = 0; i < s->n; i++) {
        t += s->v[i];
    }
    return s->n ? t / (double)s->n : 0.0;
}

typedef struct sm_acc {
    double z_ss, v_ss, p_ss, a_ss;
    long z_n, v_n, p_n, a_n, zig, holds, frames, aback, resets, pairs;
    double sag_min, sag_max, low_min, low_max;
    sm_vec pairlow, dlow;           /* the lowest point over the floor at each ground pair; the lowest point against plain Sonic's every ground frame */
} sm_acc;

typedef struct sm_part {
    uint32_t model, occ, nv;
    int32_t an[3];
    int seen, hn;
    double c[3], R[9], v[3], w[3], dt;
    double a_ss;                    /* (JF3) its own turn jerk in rows 9-13 */
    long a_n;
    int32_t node;                   /* the base node it follows (sa1k_part_mesh) */
} sm_part;

typedef struct sm_char {
    const char *label;
    sa1_character_id id;
    int skin;                       /* 1: its parts are the skin's draws (archives 64-79); 0 plain Sonic's body */
    int floor;                      /* 1: its feet are judged against the floor (Mecha planted, PLANT_FLOOR) */
    sm_part parts[SM_MAXP];
    int np;
    uint32_t *vmap, vmap_cap;
    const sa1_meshbuf *vmap_buf;
    uint32_t vmap_gen;
    float *soup[3];
    uint32_t nsoup[3];
    double sdt[3], smax_prev;
    int sk;
    double cz[3], czdt[3];
    int czn;
    uint32_t gen_prev;
    float alpha_prev;
    int have_prev;
    double L0, L1;                  /* the lowest point at the last two pairs' own frames */
    int Ln;
    uint32_t L1_gen;
    double low;                     /* this frame's lowest point over the floor */
    int ground;
    uint32_t resets_seen;
    sm_acc acc[SM_ROWS];
} sm_char;

static void sm_init(sm_char *c, const char *label, sa1_character_id id, int skin, int floor)
{
    int s;
    memset(c, 0, sizeof *c);
    c->label = label;
    c->id = id;
    c->skin = skin;
    c->floor = floor;
    c->vmap_gen = 0xFFFFFFFFu;
    for (s = 0; s < SM_ROWS; s++) {
        c->acc[s].sag_min = c->acc[s].low_min = 1e30;
        c->acc[s].sag_max = c->acc[s].low_max = -1e30;
    }
}

static void sm_free(sm_char *c)
{
    int k, s;
    for (k = 0; k < 3; k++) {
        free(c->soup[k]);
    }
    free(c->vmap);
    for (s = 0; s < SM_ROWS; s++) {
        free(c->acc[s].pairlow.v);
        free(c->acc[s].dlow.v);
    }
}

static int sm_is_body(const sa1_draw *d, int skin)
{
    if (d->prim != SA1_PRIM_TRIANGLES || (d->flags & (SA1_DRAW_EFFECT | SA1_DRAW_SHADOW | SA1_DRAW_OBJECT)) != 0u) {
        return 0;
    }
    if (skin) {
        return d->archive >= (int32_t)SA1_ARCHIVE_SKIN_FIRST && d->archive <= (int32_t)SA1_ARCHIVE_SKIN_LAST;
    }
    return d->archive >= 0 && d->archive < (int32_t)SA1_ARCHIVE_SKIN_FIRST;
}

/* the lowest body corner over the floor (z = 0, SA1 units) */
static double sm_low(const sa1_render *r, int skin)
{
    uint32_t i, k;
    double lo = 1e30;
    for (i = 0; r != NULL && r->draws != NULL && i < r->num_draws; i++) {
        const sa1_draw *d = &r->draws[i];
        if (!sm_is_body(d, skin)) {
            continue;
        }
        for (k = 0; k < 3u * d->count; k++) {
            double z = (double)r->positions[9u * d->first + 3u * k + 2u] / 4.0;
            lo = z < lo ? z : lo;
        }
    }
    return lo;
}

static void sm_sub(const double *a, const double *b, double *o)
{
    o[0] = a[0] - b[0];
    o[1] = a[1] - b[1];
    o[2] = a[2] - b[2];
}

static double sm_len(const double *a)
{
    return sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
}

static int sm_frame3(const double *p0, const double *p1, const double *p2, double R[9])
{
    double e1[3], e2[3], e3[3], l, d;
    sm_sub(p1, p0, e1);
    l = sm_len(e1);
    if (!(l > 1e-9)) {
        return 0;
    }
    e1[0] /= l; e1[1] /= l; e1[2] /= l;
    sm_sub(p2, p0, e2);
    d = e2[0] * e1[0] + e2[1] * e1[1] + e2[2] * e1[2];
    e2[0] -= d * e1[0]; e2[1] -= d * e1[1]; e2[2] -= d * e1[2];
    l = sm_len(e2);
    if (!(l > 1e-9)) {
        return 0;
    }
    e2[0] /= l; e2[1] /= l; e2[2] /= l;
    e3[0] = e1[1] * e2[2] - e1[2] * e2[1];
    e3[1] = e1[2] * e2[0] - e1[0] * e2[2];
    e3[2] = e1[0] * e2[1] - e1[1] * e2[0];
    R[0] = e1[0]; R[3] = e1[1]; R[6] = e1[2];
    R[1] = e2[0]; R[4] = e2[1]; R[7] = e2[2];
    R[2] = e3[0]; R[5] = e3[1]; R[8] = e3[2];
    return 1;
}

static void sm_rotvec(const double A[9], const double B[9], double w[3])
{
    double M[9], tr, th, s;
    int i, j, k;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            double x = 0.0;
            for (k = 0; k < 3; k++) {
                x += B[3 * i + k] * A[3 * j + k];
            }
            M[3 * i + j] = x;
        }
    }
    tr = M[0] + M[4] + M[8];
    th = acos(fmax(-1.0, fmin(1.0, 0.5 * (tr - 1.0))));
    s = sin(th);
    if (th < 1e-9) {
        w[0] = 0.5 * (M[7] - M[5]); w[1] = 0.5 * (M[2] - M[6]); w[2] = 0.5 * (M[3] - M[1]);
        return;
    }
    if (s < 1e-6) {
        w[0] = th; w[1] = 0.0; w[2] = 0.0;
        return;
    }
    w[0] = (M[7] - M[5]) * th / (2.0 * s);
    w[1] = (M[2] - M[6]) * th / (2.0 * s);
    w[2] = (M[3] - M[1]) * th / (2.0 * s);
}
static int sm_vmap(sm_char *c, const sa1_meshbuf *b, const sa1_render *r)
{
    uint32_t t, k, nt;
    if (b == NULL || b->idx == NULL || b->node_v == NULL || b->node_model == NULL || b->node_fl == NULL || b->lpos == NULL) {
        return 0;
    }
    if (c->vmap_buf == b && c->vmap_gen == r->generation) {
        return 1;
    }
    if (b->nv > c->vmap_cap) {
        c->vmap = (uint32_t *)realloc(c->vmap, (size_t)b->nv * sizeof(uint32_t));
        c->vmap_cap = b->nv;
    }
    for (t = 0; t < b->nv; t++) {
        c->vmap[t] = 0xFFFFFFFFu;
    }
    nt = b->nt < r->num_triangles ? b->nt : r->num_triangles;
    for (t = 0; t < nt; t++) {
        for (k = 0; k < 3u; k++) {
            uint32_t v = b->idx[3u * t + k];
            if (v < b->nv && c->vmap[v] == 0xFFFFFFFFu) {
                c->vmap[v] = 3u * t + k;
            }
        }
    }
    c->vmap_buf = b;
    c->vmap_gen = r->generation;
    return 1;
}

static int sm_vpos(const sm_char *c, const sa1_render *r, uint32_t v, double out[3])
{
    uint32_t q;
    if (v >= c->vmap_cap || (q = c->vmap[v]) == 0xFFFFFFFFu) {
        return 0;
    }
    out[0] = (double)r->positions[3u * q] / 4.0;
    out[1] = (double)r->positions[3u * q + 1u] / 4.0;
    out[2] = (double)r->positions[3u * q + 2u] / 4.0;
    return 1;
}

static sa1k_test_info *g_sm_ti;
static int g_dump_cls, g_dump_ground;
static void (*g_sm_hook)(const sa1_render *const *R, sm_char *C, int ns);     /* (skinfile_test) each frame after the renders */
static long g_sm_planted, g_sm_posed;     /* JS3: the first spec's sa1k_frame tallies over the runs */

/* one character's frame, right after its sa1_character_render(-1) */
static void sm_measure(sm_char *c, const sa1_render *r, const sa1k_char *sc, int cls, double dt, int fno)
{
    sm_acc *A = &c->acc[cls];
    uint32_t i, k, n = 0, m;
    double cz = 0.0, low = 1e30, rp[3];
    int newpair, slot;
    float *sp;
    if (r == NULL) {
        return;
    }
    A->frames++;
    rp[0] = r->position[0] / 4.0;
    rp[1] = r->position[1] / 4.0;
    rp[2] = r->position[2] / 4.0;
    newpair = !c->have_prev || r->generation != c->gen_prev;
    if (c->have_prev && !newpair && r->alpha < c->alpha_prev - 1e-6f) {
        A->aback++;
    }
    for (i = 0; r->draws != NULL && i < r->num_draws; i++) {
        if (sm_is_body(&r->draws[i], c->skin)) {
            n += 3u * r->draws[i].count;
        }
    }
    slot = c->sk % 3;
    sp = c->soup[slot] = (float *)realloc(c->soup[slot], (size_t)(n ? n : 1u) * 3u * sizeof(float));
    c->nsoup[slot] = n;
    c->sdt[slot] = dt;
    m = 0;
    for (i = 0; r->draws != NULL && i < r->num_draws; i++) {
        const sa1_draw *d = &r->draws[i];
        if (!sm_is_body(d, c->skin)) {
            continue;
        }
        for (k = 0; k < 3u * d->count; k++, m++) {
            const float *v = r->positions + 9u * d->first + 3u * k;
            double z = (double)v[2] / 4.0;
            sp[3u * m] = (float)(v[0] / 4.0 - rp[0]);
            sp[3u * m + 1u] = (float)(v[1] / 4.0 - rp[1]);
            sp[3u * m + 2u] = (float)(z - rp[2]);
            cz += z;
            low = z < low ? z : low;
        }
    }
    c->sk++;
    if (c->sk >= 3 && n > 0u && c->nsoup[(c->sk - 2) % 3] == n && c->nsoup[(c->sk - 3) % 3] == n) {
        const float *x2 = c->soup[(c->sk - 1) % 3], *x1 = c->soup[(c->sk - 2) % 3], *x0 = c->soup[(c->sk - 3) % 3];
        double dt2 = c->sdt[(c->sk - 1) % 3], dt1 = c->sdt[(c->sk - 2) % 3], ss = 0.0, mx01 = 0.0, mx12 = 0.0;
        for (i = 0; i < 3u * n; i++) {
            double d01 = (double)x1[i] - x0[i], d12 = (double)x2[i] - x1[i], a = (d12 / dt2 - d01 / dt1) / (0.5 * (dt1 + dt2));
            ss += a * a;
            mx01 = fabs(d01) > mx01 ? fabs(d01) : mx01;
            mx12 = fabs(d12) > mx12 ? fabs(d12) : mx12;
        }
        A->v_ss += ss / (double)n;
        A->v_n++;
        if (mx01 < 1e-7 && mx12 > 1e-3 && c->smax_prev > 1e-3) {
            A->holds++;
        }
        c->smax_prev = mx01;
    }
    if (n > 0u) {
        cz /= (double)n;
        c->cz[2] = c->cz[1];
        c->cz[1] = c->cz[0];
        c->cz[0] = cz;
        c->czdt[2] = c->czdt[1];
        c->czdt[1] = c->czdt[0];
        c->czdt[0] = dt;
        c->czn++;
        if (c->czn >= 3) {
            double d1 = c->cz[1] - c->cz[2], d2 = c->cz[0] - c->cz[1], a = (d2 / c->czdt[0] - d1 / c->czdt[1]) / (0.5 * (c->czdt[0] + c->czdt[1]));
            A->z_ss += a * a;
            A->z_n++;
            if (fabs(d1) > 0.005 && fabs(d2) > 0.005 && (d1 > 0.0) != (d2 > 0.0)) {
                A->zig++;
            }
        }
    } else {
        c->czn = 0;
    }
    c->low = n > 0u ? low : 1e30;
#if defined(SA1_API_SKIN_SMOOTH)
    /* each drawn part of the skin (the last pair's meshbuf), its centroid and turn as drawn */
    if (c->skin && sc != NULL) {
        const sa1_meshbuf *b;
        sa1k_test_get(sc, g_sm_ti);
        b = g_sm_ti->buf;
        if (sm_vmap(c, b, r)) {
            for (k = 0; k < b->nn; k++) {
                uint32_t v0 = b->node_v[2u * k], nv = b->node_v[2u * k + 1u], occ = 0, j, cnt = 0;
                double cc[3] = { 0.0, 0.0, 0.0 }, P[3][3], R[9];
                sm_part *pt;
                int pi = -1, ok = 1;
                if ((b->node_fl[k] & (SA1_NODE_SHADOW | SA1_NODE_OBJECT | SA1_NODE_FADE | SA1_NODE_SKIN_GLOW)) || nv < 4u || v0 + nv > b->nv ||
                    sa1k_part_mesh(sc, b->node_model[k]) < 0) {
                    continue;
                }
                for (j = 0; j < k; j++) {
                    occ += b->node_model[j] == b->node_model[k];
                }
                for (j = 0; j < (uint32_t)c->np; j++) {
                    if (c->parts[j].model == b->node_model[k] && c->parts[j].occ == occ) {
                        pi = (int)j;
                        break;
                    }
                }
                if (pi < 0) {
                    if (c->np >= SM_MAXP) {
                        continue;
                    }
                    pi = c->np++;
                    memset(&c->parts[pi], 0, sizeof c->parts[pi]);
                    c->parts[pi].model = b->node_model[k];
                    c->parts[pi].occ = occ;
                    c->parts[pi].seen = -10;
                    c->parts[pi].node = sa1k_part_mesh(sc, b->node_model[k]);
                }
                pt = &c->parts[pi];
                if (pt->nv != nv) {
                    const float *lp = b->lpos + 3u * v0;
                    double best = -1.0, b2 = -1.0, e[3], q[3], l;
                    pt->nv = nv;
                    pt->an[0] = 0;
                    pt->an[1] = 1;
                    pt->an[2] = 2;
                    pt->hn = 0;
                    for (j = 1; j < nv; j++) {
                        double dx = lp[3 * j] - lp[0], dy = lp[3 * j + 1] - lp[1], dz = lp[3 * j + 2] - lp[2], dd = dx * dx + dy * dy + dz * dz;
                        if (dd > best) {
                            best = dd;
                            pt->an[1] = (int32_t)j;
                        }
                    }
                    e[0] = lp[3 * pt->an[1]] - lp[0];
                    e[1] = lp[3 * pt->an[1] + 1] - lp[1];
                    e[2] = lp[3 * pt->an[1] + 2] - lp[2];
                    l = sm_len(e);
                    if (l > 0.0) {
                        e[0] /= l; e[1] /= l; e[2] /= l;
                    }
                    for (j = 1; j < nv; j++) {
                        double d0 = (lp[3 * j] - lp[0]) * e[0] + (lp[3 * j + 1] - lp[1]) * e[1] + (lp[3 * j + 2] - lp[2]) * e[2];
                        q[0] = lp[3 * j] - lp[0] - d0 * e[0];
                        q[1] = lp[3 * j + 1] - lp[1] - d0 * e[1];
                        q[2] = lp[3 * j + 2] - lp[2] - d0 * e[2];
                        if (sm_len(q) > b2) {
                            b2 = sm_len(q);
                            pt->an[2] = (int32_t)j;
                        }
                    }
                }
                for (j = 0; j < nv; j++) {
                    double x[3];
                    if (!sm_vpos(c, r, v0 + j, x)) {
                        continue;
                    }
                    cc[0] += x[0];
                    cc[1] += x[1];
                    cc[2] += x[2];
                    cnt++;
                }
                if (cnt == 0u) {
                    continue;
                }
                cc[0] = cc[0] / cnt - rp[0];
                cc[1] = cc[1] / cnt - rp[1];
                cc[2] = cc[2] / cnt - rp[2];
                for (j = 0; j < 3u; j++) {
                    ok &= sm_vpos(c, r, v0 + (uint32_t)pt->an[j], P[j]);
                }
                if (!ok || !sm_frame3(P[0], P[1], P[2], R)) {
                    pt->hn = 0;
                    continue;
                }
                if (pt->seen == fno - 1 && pt->hn >= 1) {
                    double dc[3], vn[3], wv[3], wn[3];
                    sm_sub(cc, pt->c, dc);
                    sm_rotvec(pt->R, R, wv);
                    vn[0] = dc[0] / dt; vn[1] = dc[1] / dt; vn[2] = dc[2] / dt;
                    wn[0] = wv[0] / dt; wn[1] = wv[1] / dt; wn[2] = wv[2] / dt;
                    if (pt->hn >= 2) {
                        double h = 0.5 * (dt + pt->dt), a[3], aw[3];
                        a[0] = (vn[0] - pt->v[0]) / h; a[1] = (vn[1] - pt->v[1]) / h; a[2] = (vn[2] - pt->v[2]) / h;
                        aw[0] = (wn[0] - pt->w[0]) / h; aw[1] = (wn[1] - pt->w[1]) / h; aw[2] = (wn[2] - pt->w[2]) / h;
                        A->p_ss += a[0] * a[0] + a[1] * a[1] + a[2] * a[2];
                        A->p_n++;
                        A->a_ss += aw[0] * aw[0] + aw[1] * aw[1] + aw[2] * aw[2];
                        A->a_n++;
                        if (cls >= 1 && cls <= 3) {
                            pt->a_ss += aw[0] * aw[0] + aw[1] * aw[1] + aw[2] * aw[2];
                            pt->a_n++;
                        }
                    }
                    memcpy(pt->v, vn, sizeof vn);
                    memcpy(pt->w, wn, sizeof wn);
                    pt->dt = dt;
                    pt->hn++;
                } else {
                    pt->hn = 1;
                }
                memcpy(pt->c, cc, sizeof cc);
                memcpy(pt->R, R, sizeof R);
                pt->seen = fno;
            }
        }
        if (newpair && g_sm_ti->plant_resets > c->resets_seen) {
            A->resets += (long)(g_sm_ti->plant_resets - c->resets_seen);
        }
        c->resets_seen = g_sm_ti->plant_resets;
    }
#else
    (void)sc;
    (void)fno;
#endif
    c->alpha_prev = r->alpha;
    c->gen_prev = r->generation;
    c->have_prev = 1;
}

static double sm_rms(double ss, long n)
{
    return n > 0 ? sqrt(ss / (double)n) : 0.0;
}

static double sm_ratio(double a, double b)
{
    return b > 1e-12 ? a / b : (a > 1e-12 ? 99.0 : 1.0);
}

/* the U model's frame time (gsa1_100_jitter.md 5.2: the beta 1b session's histogram, K3:1360), a fixed LCG */
static uint32_t g_sm_lcg;
static double sm_rand(void)
{
    g_sm_lcg = g_sm_lcg * 1664525u + 1013904223u;
    return (double)(g_sm_lcg >> 8) / 16777216.0;
}

static float sm_dt(int hz)
{
    double u, v, ms;
    if (hz > 0) {
        return (float)(1.0 / (double)hz);
    }
    u = sm_rand();
    v = sm_rand();
    if (u < 0.388) {
        ms = 16.4 + 0.4 * v;
    } else if (u < 0.791) {
        ms = 16.8 + 3.3 * v;
    } else if (u < 0.939) {
        ms = 20.1 + 5.0 * v;
    } else if (u < 0.976) {
        ms = 25.1 + 8.3 * v;
    } else {
        ms = 33.4 + 26.6 * v;
    }
    return (float)(ms / 1000.0);
}

/* jit-measure's script (sadc build/research/jitter/measure/probe/jm_common.h), by pair */
static const int k_sm_seg_end[12] = { 30, 90, 150, 210, 250, 290, 360, 380, 420, 440, 500, 540 };
static int sm_seg_of(int p)
{
    int s;
    for (s = 0; s < 12; s++) {
        if (p < k_sm_seg_end[s]) {
            return s;
        }
    }
    return 11;
}

static void sm_input(int p, sa1_input *in, int *sprint)
{
    memset(in, 0, sizeof *in);
    in->struct_size = sizeof *in;
    *sprint = 0;
    switch (sm_seg_of(p)) {
    case 1:
    case 2:
        in->stick_y = (float)(0.2 + 0.8 * (double)(p - 30) / 120.0);
        break;
    case 3:
        in->stick_y = 1.0f;
        break;
    case 4:
        in->stick_y = 1.0f;
        *sprint = 1;
        break;
    case 6: {
        double th = 6.283185307179586 * (double)(p - 290) / 70.0;
        in->stick_x = (float)sin(th);
        in->stick_y = (float)cos(th);
        break;
    }
    case 8:
        in->stick_y = 0.5f;
        if (p >= 382 && p < 390) {
            in->buttons = SA1_BUTTON_JUMP;
        }
        break;
    case 10:
        if (p >= 445 && p < 480) {
            in->buttons = SA1_BUTTON_ACTION;
        }
        break;
    default:
        break;
    }
}

/* the rows of 5.1: by the script's phase where it is one (the spawn's fall and landing with the jump's), else by the drawn row; outside rows 0-13 "other" */
static int sm_class(int seg, int32_t row, int p)
{
    if (p < 20 || seg == 8 || (seg == 9 && p < k_sm_seg_end[8] + 10)) {
        return 6;       /* the spawn's fall and landing, the jump and its landing */
    }
    if (seg == 10 || (seg == 11 && p < k_sm_seg_end[10] + 10)) {
        return 7;       /* the spin dash, its roll and its end */
    }
    if (row < 0 || row > 13) {
        return SM_OTHER;
    }
    if (seg == 6) {
        return 4;
    }
    if (seg == 5 || seg == 7) {
        return 5;
    }
    if (row <= 8) {
        return 0;
    }
    if (row == 9) {
        return 1;
    }
    if (row == 10 || row == 11) {
        return 2;
    }
    return 3;
}
typedef struct sm_spec {
    const char *label;
    const sa1_skin_desc *skin;      /* NULL: plain Sonic */
    int32_t anim;                   /* SA1_COPT_SKIN_ANIM after the create, -1: the create's */
    int floor;
    double gain;                    /* sa1k_test_tune (0: libsa1's) */
    int32_t mode, repose;
} sm_spec;

/* one run of the script at hz (0: U); C[ns] filled; ref: the spec whose drawn row classes the frames (a skin); plain: plain Sonic's (the default feet's reference) */
static int sm_run(const sm_spec *spec, int ns, int hz, sm_char *C, int ref, int plain, sm_vec *phase_out)
{
    const sa1_render *R[16];
    double tsec = 0.0;
    int i, f = 0, row_prev = -1, ok = 1;
    uint32_t posed_prev = 0;
    for (i = 0; i < ns && i < 16; i++) {
        sa1_character_desc d;
        sa1_character_id id = 0;
        memset(&d, 0, sizeof d);
        d.struct_size = sizeof d;
        d.kind = SA1_CHAR_SONIC;
        d.flags = SA1_CREATE_WORLD | (spec[i].skin != NULL ? SA1_CREATE_SKIN : 0u);
        d.position[0] = 1024.0f;     /* inside a floor square (at the scene's vertex 0, 0 the walk's first pairs fell 2.8 units through it, rows 18) */
        d.position[1] = 1024.0f;
        d.position[2] = 40.0f;
        d.skin = spec[i].skin;
        if (sa1_character_create_ex(g_ctx, &d, &id) != SA1_OK || id == 0) {
            printf("  JS create %s: %s\n", spec[i].label, sa1_last_error(g_ctx));
            ok = 0;
        }
        if (spec[i].skin != NULL && id != 0 && spec[i].anim >= 0) {
            sa1_character_set_option(g_ctx, id, SA1_COPT_SKIN_ANIM, spec[i].anim);
        }
#if defined(SA1_API_SKIN_SMOOTH)
        if (spec[i].skin != NULL && id != 0) {
            sa1k_test_tune(sa1k_char_of(g_ctx, id), spec[i].gain, spec[i].mode, spec[i].repose);
        }
#endif
        sm_init(&C[i], spec[i].label, id, spec[i].skin != NULL, spec[i].floor);
        R[i] = NULL;
    }
    g_sm_lcg = 12345u;
    while (ok) {
        sa1_input in;
        int sprint, p = (int)(tsec * 30.0 + 1e-9), seg, cls, ground;
        int32_t row;
        float dt;
        sa1k_char *rs;
        if (p >= SM_PAIRS) {
            break;
        }
        seg = sm_seg_of(p);
        sm_input(p, &in, &sprint);
        dt = sm_dt(hz);
        for (i = 0; i < ns; i++) {
            if (sprint) {
                speed_of(C[i].id, 5.6f);
            }
            sa1_character_tick(g_ctx, C[i].id, &in, dt, NULL, NULL);
        }
        tsec += dt;
        rs = sa1k_char_of(g_ctx, C[ref].id);
        sa1k_test_get(rs, g_sm_ti);
        row = g_sm_ti->drive_row;
        cls = sm_class(seg, row, p);
        for (i = 0; i < ns; i++) {
            sa1_character_render(g_ctx, C[i].id, -1.0f, &R[i]);
        }
        ground = R[plain] != NULL && row >= 0 && row <= 13 && row_prev >= 0 && row_prev <= 13 && R[plain]->position[2] / 4.0f < 0.03f;
        for (i = 0; i < ns; i++) {
            const sa1_render *r = R[i];
            int newpair = r != NULL && (!C[i].have_prev || r->generation != C[i].gen_prev);
            float al = r != NULL ? r->alpha : 0.0f;
            uint32_t gen = r != NULL ? r->generation : 0u;
            sm_acc *A = &C[i].acc[cls];
            sm_measure(&C[i], r, C[i].skin ? sa1k_char_of(g_ctx, C[i].id) : NULL, cls, (double)dt, f);
            if (r == NULL) {
                continue;
            }
            if (C[i].low < 1e29 && ground) {
                A->low_min = C[i].low < A->low_min ? C[i].low : A->low_min;
                A->low_max = C[i].low > A->low_max ? C[i].low : A->low_max;
            }
            if (newpair) {
                const sa1_render *r1 = NULL;
                double L;
                sa1_character_render(g_ctx, C[i].id, 1.0f, &r1);
                L = sm_low(r1, C[i].skin);
                if (C[i].Ln >= 1 && gen == C[i].L1_gen + 1u) {
                    C[i].L0 = C[i].L1;
                    C[i].Ln++;
                } else {
                    C[i].Ln = 1;
                }
                C[i].L1 = L;
                C[i].L1_gen = gen;
                if (ground && L < 1e29) {
                    sm_push(&A->pairlow, L);
                    A->pairs++;
                }
            }
            if (ground && C[i].Ln >= 2 && gen == C[i].L1_gen && al > 0.0f && al < 1.0f && C[i].low < 1e29 && C[i].L0 < 1e29 && C[i].L1 < 1e29) {
                double sag = C[i].low - (C[i].L0 + (double)al * (C[i].L1 - C[i].L0));
                A->sag_min = sag < A->sag_min ? sag : A->sag_min;
                A->sag_max = sag > A->sag_max ? sag : A->sag_max;
            }
        }
        if (ground) {
            for (i = 0; i < ns; i++) {
                if (C[i].skin && !C[i].floor && C[i].low < 1e29 && C[plain].low < 1e29) {
                    sm_push(&C[i].acc[cls].dlow, C[i].low - C[plain].low);
                }
            }
        }
        if (g_sm_hook != NULL) {
            for (i = 0; i < ns; i++) {
                sa1_character_render(g_ctx, C[i].id, -1.0f, &R[i]);     /* (again at the same alpha: the pair renders at alpha 1 above replaced them) */
            }
            g_dump_cls = cls;
            g_dump_ground = ground;
            g_sm_hook(R, C, ns);
        }
#if defined(SA1_API_SKIN_SMOOTH)
        if (phase_out != NULL) {
            /* JS4: the first spec's drawn phase on each frame posed again (a run of them ends at a frame that was not) */
            sa1k_char *s0 = sa1k_char_of(g_ctx, C[0].id);
            sa1k_test_get(s0, g_sm_ti);
            if ((uint32_t)g_sm_ti->frames_posed > posed_prev) {
                sm_push(phase_out, g_sm_ti->frame_ph);
            } else if (phase_out->n > 0 && phase_out->v[phase_out->n - 1] >= 0.0) {
                sm_push(phase_out, -1.0);
            }
            posed_prev = (uint32_t)g_sm_ti->frames_posed;
        }
#else
        (void)posed_prev;
        (void)phase_out;
#endif
        row_prev = row;
        f++;
    }
    if (C[0].skin && C[0].id) {
        sa1k_test_get(sa1k_char_of(g_ctx, C[0].id), g_sm_ti);
        g_sm_planted += g_sm_ti->frames_planted;
        g_sm_posed += g_sm_ti->frames_posed;
    }
    for (i = 0; i < ns; i++) {
        if (C[i].id) {
            sa1_character_destroy(g_ctx, C[i].id);
        }
    }
    return ok;
}

/* the class sums of one character over the classes in mask */
typedef struct sm_sum {
    double z, v, p, a;
    long zig, holds, frames, aback, resets, pairs;
} sm_sum;

static void sm_sum_of(const sm_char *c, int cls, sm_sum *s)
{
    const sm_acc *A = &c->acc[cls];
    s->z = sm_rms(A->z_ss, A->z_n);
    s->v = sm_rms(A->v_ss, A->v_n);
    s->p = sm_rms(A->p_ss, A->p_n);
    s->a = sm_rms(A->a_ss, A->a_n);
    s->zig = A->zig;
    s->holds = A->holds;
    s->frames = A->frames;
    s->aback = A->aback;
    s->resets = A->resets;
    s->pairs = A->pairs;
}


/* the made files of JF2 and JF3 (built from Sonic's own models in memory) */
static int gm_below(const gm *m, uint32_t i, uint32_t anc)
{
    int32_t x = (int32_t)i;
    int guard = 0;
    while (x >= 0 && guard++ < 300) {
        if ((uint32_t)x == anc) {
            return 1;
        }
        x = m->nodes[x].parent;
    }
    return 0;
}

/* legs 1.2 times as long: every node of the two legs' joint chains (under nodes 46 and 56 of Sonic's body: the hips' meshes 55 and 65 hang off them) moved out 1.2 times, the
   legs' models 1.2 times as large (copies) */
static void ed_longlegs(gm *m, int arg)
{
    uint32_t i, k, j;
    int32_t done[256];
    (void)arg;
    for (i = 0; i < 256u; i++) {
        done[i] = -1;
    }
    for (i = 0; i < m->fig.num_nodes; i++) {
        int leg = gm_below(m, i, 46u) || gm_below(m, i, 56u);
        if (!leg) {
            continue;
        }
        if (i != 46u && i != 56u) {
            for (k = 0; k < 3u; k++) {
                m->nodes[i].pos[k] *= 1.2f;
            }
        }
        if (m->nodes[i].model >= 0 && m->fig.num_models < 256u) {
            int32_t md = m->nodes[i].model;
            if (done[md] < 0) {
                mb_model *nm = &m->models[m->fig.num_models];
                float *pts = (float *)gm_alloc(m, 12u * m->models[md].num_points);
                *nm = m->models[md];
                for (j = 0; j < 3u * m->models[md].num_points; j++) {
                    pts[j] = m->models[md].points[j] * 1.2f;
                }
                nm->points = pts;
                nm->radius *= 1.2f;
                m->maddr[m->fig.num_models] = 0u;
                done[md] = (int32_t)m->fig.num_models++;
            }
            m->nodes[i].model = done[md];
        }
    }
}

/* JF3: a mesh at a node the world draws no model on: the first meshless node under the torso with a meshed child gets a copy of that child's model (its own model, so the parts are told
   apart by address); *g_jf3_node / *g_jf3_child say which */
static int32_t g_jf3_node = -1, g_jf3_child = -1;
static void ed_extra_joint(gm *m, int arg)
{
    uint32_t i, c;
    (void)arg;
    g_jf3_node = g_jf3_child = -1;
    if (getenv("JF_DEBUG") != NULL) {
        for (i = 0; i < m->fig.num_nodes; i++) {
            printf("    gm node %u parent %d model %d\n", (unsigned)i, (int)m->nodes[i].parent, (int)m->nodes[i].model);
        }
    }
    for (i = 24u; i < m->fig.num_nodes && g_jf3_node < 0; i++) {      /* (the limbs hang off node 1: the arms from 24, the legs from 46) */
        if (m->nodes[i].model >= 0) {
            continue;
        }
        for (c = i + 1u; c < m->fig.num_nodes; c++) {
            if (m->nodes[c].parent == (int32_t)i && m->nodes[c].model >= 0 && m->fig.num_models < 256u) {
                mb_model *nm = &m->models[m->fig.num_models];
                *nm = m->models[m->nodes[c].model];
                m->maddr[m->fig.num_models] = 0u;
                m->nodes[i].model = (int32_t)m->fig.num_models++;
                m->nodes[i].flags &= ~(uint32_t)(SA1_EVAL_HIDE | SA1_EVAL_BREAK);    /* drawn (3.5 rule 5) */
                if (!(fabs(m->nodes[i].scl[0]) > 1e-3) || !(fabs(m->nodes[i].scl[1]) > 1e-3) || !(fabs(m->nodes[i].scl[2]) > 1e-3)) {
                    m->nodes[i].scl[0] = m->nodes[i].scl[1] = m->nodes[i].scl[2] = 1.0f;
                }
                g_jf3_node = (int32_t)i;
                g_jf3_child = (int32_t)c;
                break;
            }
        }
    }
}

#define JF_DEFAULT  (SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_GLOW_GAME)                      /* G-SA1's file skins: 36 (the plant on, the stitch on) */
#define JF_NOPLANT  (JF_DEFAULT | SA1_SKIN_ANIM_NO_PLANT)                               /* 52 */
#define JF_GOLD     (JF_DEFAULT | SA1_SKIN_ANIM_NO_PLANT | SA1_SKIN_ANIM_NO_STITCH)     /* 116: S-GOLD-F */

/* JF1's per-frame checks of Sonic as a file, run beside sm_run's frames: |S| and the draw against its NO_PLANT draw (the same world, the same triangles) */
static double g_jf_s_worst, g_jf_draw_worst;

static long g_jf_draw_n;
static void jf_hook(const sa1_render *const *R, sm_char *C, int ns)
{
    const sa1_render *a = R[0], *b = R[6];
    uint32_t k;
    (void)ns;
#if defined(SA1_API_SKIN_SMOOTH)
    sa1k_test_get(sa1k_char_of(g_ctx, C[0].id), g_sm_ti);
    g_jf_s_worst = fabs(g_sm_ti->plant_s) > g_jf_s_worst ? fabs(g_sm_ti->plant_s) : g_jf_s_worst;
#else
    (void)C;
#endif
    if (getenv("JF_DUMP") != NULL && ns > 4 && R[3] != NULL && R[4] != NULL) {
        static FILE *dfp;
        if (dfp == NULL) {
            dfp = fopen(getenv("JF_DUMP"), "w");
        }
#if defined(SA1_API_SKIN_SMOOTH)
        sa1k_test_get(sa1k_char_of(g_ctx, C[3].id), g_sm_ti);
#endif
        if (dfp != NULL) {
            fprintf(dfp, "J %ld %.6f %u %u %u %.6f %.6f %.6f %.6f %d %d %.6f %.6f %.6f\n", g_jf_draw_n, (double)R[3]->alpha, R[3]->generation, R[3]->num_triangles, R[4]->num_triangles,
                    C[3].cz[0], C[4].cz[0], C[3].low, C[4].low, g_dump_cls, g_dump_ground, C[1].low,
#if defined(SA1_API_SKIN_SMOOTH)
                    g_sm_ti->plant_s, g_sm_ti->plant_t
#else
                    0.0, 0.0
#endif
                    );
        }
    }
    if (a == NULL || b == NULL || a->num_triangles != b->num_triangles) {
        return;
    }
    for (k = 0; k < 9u * a->num_triangles; k++) {
        double d = fabs((double)a->positions[k] - (double)b->positions[k]) / 4.0;
        g_jf_draw_worst = d > g_jf_draw_worst ? d : g_jf_draw_worst;
    }
    g_jf_draw_n++;
}

static void test_jf(void)
{
    fskin a, b, e;
    mb_file legs, extra;
    sm_spec spec[8];
    sm_char *C = (sm_char *)calloc(8, sizeof(sm_char));
    int k, cls, i;
    int gj1_bad = 0, gj1_n = 0, son_bad = 0, son_n = 0, reset_bad = 0, jf2_bad = 0, jf2_n = 0, jf3_bad = 0, jf3_n = 0, jf2_fbad = 0, jf2_tradeoff = 0;
    double son_worst = 0.0, gj1_worst = 0.0, jf3_worst = 0.0, stand_worst = 0.0, jf_s_worst = 0.0, jf_draw_worst = 0.0;
    long jf_draw_n = 0;
    long switches = 0, steady_pairs = 0;
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    printf("JF1-JF3 (jit-plant) file skins frame by frame as Garry's Mod calls libsa1 (tick(dt), render(-1)), in lockstep with plain Sonic\n");
    g_sm_ti = (sa1k_test_info *)malloc(sizeof *g_sm_ti);
    if (!g_have_files || build_edit(cs->main_object_addr, NULL, ed_longlegs, 0, &legs) != 0 || build_edit(cs->main_object_addr, NULL, ed_extra_joint, 0, &extra) != 0) {
        CHECK(0, "JF the files");
        free(C);
        return;
    }
    fs_init(&a, "jfsonic");
    fs_init(&b, "jflegs");
    fs_init(&e, "jfextra");
    {
        mb_file x = mf_copy(&g_body), y = mf_copy(&g_ball), z = mf_copy(&g_curled), y2 = mf_copy(&g_ball), y3 = mf_copy(&g_ball);
        fs_add(&a, "a_body.sa1mdl", &x);
        fs_add(&a, "b_ball.sa1mdl", &y);
        fs_add(&a, "c_curled.sa1mdl", &z);
        fs_add(&b, "a_body.sa1mdl", &legs);
        fs_add(&b, "b_ball.sa1mdl", &y2);
        fs_add(&e, "a_body.sa1mdl", &extra);
        fs_add(&e, "b_ball.sa1mdl", &y3);
    }
    printf("  info  JF3 the made joint: node %d (no model in Sonic's body) holds a copy of its child %d's model\n", (int)g_jf3_node, (int)g_jf3_child);
    memset(spec, 0, sizeof spec);
    spec[0].label = "Sonic as a file";
    spec[0].skin = &a.d;
    spec[0].anim = (int32_t)JF_DEFAULT;
    spec[1].label = "Sonic as a file, NO_PLANT | NO_STITCH";
    spec[1].skin = &a.d;
    spec[1].anim = (int32_t)JF_GOLD;
    spec[2].label = "plain Sonic";
    spec[3].label = "long legs";
    spec[3].skin = &b.d;
    spec[3].anim = (int32_t)JF_DEFAULT;
    spec[4].label = "long legs, NO_PLANT";
    spec[4].skin = &b.d;
    spec[4].anim = (int32_t)JF_NOPLANT;
    spec[5].label = "long legs, PLANT_FLOOR";
    spec[5].skin = &b.d;
#if defined(SA1_API_SKIN_SMOOTH)
    spec[5].anim = (int32_t)(JF_DEFAULT | SA1_SKIN_ANIM_PLANT_FLOOR);
#else
    spec[5].anim = (int32_t)JF_DEFAULT;     /* (the negative control: beta 1b's library has no PLANT_FLOOR; its plant is the floor rule) */
#endif
    spec[5].floor = 1;
    spec[6].label = "Sonic as a file, NO_PLANT";
    spec[6].skin = &a.d;
    spec[6].anim = (int32_t)JF_NOPLANT;
    spec[7].label = "the made joint";
    spec[7].skin = &e.d;
    spec[7].anim = (int32_t)JF_DEFAULT;
    for (k = 0; k < SM_RATES; k++) {
        int hz = k_sm_hz[k];
        char rate[16];
        sm_sum jo, jn;
        double fz, fp, fa;
        snprintf(rate, sizeof rate, hz ? "%d Hz" : "U", hz);
        memset(C, 0, 8 * sizeof(sm_char));
        g_jf_s_worst = g_jf_draw_worst = 0.0;
        g_jf_draw_n = 0;
        g_sm_hook = jf_hook;
        if (!sm_run(spec, 8, hz, C, 1, 1, NULL)) {
            CHECK(0, "JF the run at %s", rate);
            break;
        }
        g_sm_hook = NULL;
        printf("  info  JF1 %-6s Sonic as a file, the default: |S| at most %.2e units; its draw at most %.2e units from its NO_PLANT draw (%ld frames)\n", rate, g_jf_s_worst, g_jf_draw_worst, g_jf_draw_n);
        jf_s_worst = fmax(jf_s_worst, g_jf_s_worst);
        jf_draw_worst = fmax(jf_draw_worst, g_jf_draw_worst);
        jf_draw_n += g_jf_draw_n;
        sm_sum_of(&C[2], 2, &jo);
        sm_sum_of(&C[4], 2, &jn);
        fz = 0.02 * jo.z;
        fp = 0.02 * jn.p;
        fa = 0.02 * jn.a;
        for (cls = 0; cls < SM_ROWS; cls++) {
            sm_sum f0, f1, f6, ps, l3, l4, l5, l7;
            double zr, vr, pr, ar, lz, lp, la;
            sm_sum_of(&C[0], cls, &f0);
            sm_sum_of(&C[1], cls, &f1);
            sm_sum_of(&C[2], cls, &ps);
            sm_sum_of(&C[3], cls, &l3);
            sm_sum_of(&C[4], cls, &l4);
            sm_sum_of(&C[5], cls, &l5);
            sm_sum_of(&C[7], cls, &l7);
            if (f0.frames < 20 || cls == SM_OTHER) {
                continue;
            }
            /* Sonic as a file, the plant on, against himself with NO_PLANT (the same stitch): z, v, p, a. His NO_PLANT | NO_STITCH self is beta 1b's draw byte for byte (S-GOLD-F: his
               own models where the world draws them); plain Sonic's own draw also holds models a file skin never draws, so its z, v differ in some rows by as much for both (printed) */
            sm_sum_of(&C[6], cls, &f6);
            zr = sm_ratio(f0.z, f6.z);
            vr = sm_ratio(f0.v, f6.v);
            pr = sm_ratio(f0.p, f6.p);
            ar = sm_ratio(f0.a, f6.a);
            lz = sm_ratio(l3.z, l4.z);
            lp = sm_ratio(l3.p, l4.p);
            la = sm_ratio(l3.a, l4.a);
            printf("  info  JF1 %-6s %-10s Sonic as a file / NO_PLANT: z %.3f v %.3f p %.3f a %.3f (NO_PLANT | NO_STITCH, beta 1b's, against plain Sonic's own draw: z %.3f v %.3f) | long legs / NO_PLANT: z %.3f p %.3f "
                   "a %.3f, PLANT_FLOOR z %.3f | resets %ld %ld | z %.1f %.1f units/s2\n", rate, k_sm_row[cls], zr, vr, pr, ar, sm_ratio(f1.z, ps.z), sm_ratio(f1.v, ps.v), lz, lp, la,
                   sm_ratio(l5.z, l4.z), f0.resets, l3.resets, l3.z, l4.z);
            son_n++;
            if (fabs(zr - 1.0) > 0.05 || fabs(vr - 1.0) > 0.05 || fabs(pr - 1.0) > 0.05 || fabs(ar - 1.0) > 0.05) {
                son_bad++;
                printf("  info  JF1 %s %s Sonic as a file off his own motion by more than 0.05\n", rate, k_sm_row[cls]);
            }
            son_worst = fmax(son_worst, fmax(fmax(fabs(zr - 1.0), fabs(vr - 1.0)), fmax(fabs(pr - 1.0), fabs(ar - 1.0))));
#if !defined(SA1_API_SKIN_SMOOTH)
            lp = la = 1.0;      /* (beta 1b's library: no part read-out, z only) */
            l3.p = l4.p = l3.a = l4.a = 0.0;
#endif
            {
                /* GJ1 in every row class, the jump's and the spin dash's ball switches too (fix-plant: the ball carries the plant's shift and eases it out, the body comes out of the
                   ball from it: no step of the plant's own); the floor (2 % of the jog's own) only at a stand, where NO_PLANT stands still */
                double fzc = cls == 0 ? fz : 0.0, fpc = cls == 0 ? fp : 0.0, fac = cls == 0 ? fa : 0.0;
                gj1_n++;
                printf("  info  JF1 %s %s long legs PLANT_FLOOR / NO_PLANT z %.3f p %.3f a %.3f\n", rate, k_sm_row[cls], sm_ratio(l5.z, l4.z), sm_ratio(l5.p, l4.p), sm_ratio(l5.a, l4.a));
                if (l3.z > 1.10 * l4.z + fzc || l3.p > 1.10 * l4.p + fpc || l3.a > 1.10 * l4.a + fac) {
                    gj1_bad++;
                    printf("  info  JF1 GJ1 over 1.10: %s %s (z %.3f p %.3f a %.3f)\n", rate, k_sm_row[cls], lz, lp, la);
                }
                gj1_worst = cls != 0 ? fmax(gj1_worst, fmax(lz, fmax(lp, la))) : gj1_worst;     /* the worst ratio of a row judged without the floor */
            }
            if (cls >= 1 && cls <= 4 && (l3.resets != 0 || f0.resets != 0)) {
                reset_bad++;
            }
            /* JF2: the default's feet where Sonic's are; PLANT_FLOOR's at pairs on the floor */
            {
                sm_acc *A = &C[3].acc[cls], *F = &C[5].acc[cls];
                double mean = sm_mean(&A->dlow), p95, fm = sm_mean(&F->pairlow);
                sm_vec ab;
                long q;
                memset(&ab, 0, sizeof ab);
                for (q = 0; q < A->dlow.n; q++) {
                    sm_push(&ab, fabs(A->dlow.v[q]));
                }
                p95 = sm_q(&ab, 0.95);
                free(ab.v);
                if (A->dlow.n >= 20 && cls <= 7) {
                    /* GC, the file default (gsa1_100_jitter.md 5.7): |mean| <= 0.10, p95 <= 0.30 in every row; after the jump's ball (class 6) the body comes out of the ball where the ball
                       was drawn and eases to its size correction (no step: GJ1, the must), so there p95 is judged at the plan's fallback 0.75 ("smoothness wins up to max 0.75") and the
                       0.30 printed (fix-plant). PLANT_FLOOR (the Review's R.3 GC of a floor mode): at pairs over the floor mean <= 0.15, p95 <= 0.35, max <= 0.60 */
                    double pb = cls == 6 ? 0.75 : 0.30, fp95 = sm_q(&F->pairlow, 0.95), fmax = sm_q(&F->pairlow, 1.0);
                    int fbad = F->pairlow.n >= 5 && (fabs(fm) > 0.15 || fp95 > 0.35 || fmax > 0.60);
                    jf2_n++;
                    jf2_bad += fabs(mean) > 0.10 || p95 > pb;
                    jf2_fbad += fbad;
                    jf2_tradeoff += cls == 6 && p95 > 0.30;
                    printf("  info  JF2 %-6s %-10s long legs, its lowest point against Sonic's own models' every ground frame: mean %+.3f, p95 |.| %.3f (0.10, %.2f) | PLANT_FLOOR over the floor at pairs: mean "
                           "%+.3f p95 %+.3f max %+.3f (0.15, 0.35, 0.60)%s%s\n", rate, k_sm_row[cls], mean, p95, pb, fm, fp95, fmax, fabs(mean) > 0.10 || p95 > pb ? "  <- JF2" : "",
                           fbad ? "  <- JF2 PLANT_FLOOR" : (cls == 6 && p95 > 0.30 ? "  (p95 over 0.30 after the ball: the trade-off)" : ""));
                }
            }
        }
        /* JF3: the made joint's part against the part on the node below it it follows, rows 9-13 */
        {
            double an = -1.0, ac = -1.0;
            int q;
            for (q = 0; q < C[7].np; q++) {
                const sm_part *pt = &C[7].parts[q];
                if (pt->node == g_jf3_node && pt->a_n > 0) {
                    an = sm_rms(pt->a_ss, pt->a_n);
                }
                if (pt->node == g_jf3_child && pt->a_n > 0) {
                    ac = sm_rms(pt->a_ss, pt->a_n);
                }
            }
            if (an >= 0.0 && ac > 0.0) {
                jf3_n++;
                jf3_bad += an > 1.10 * ac;
                jf3_worst = fmax(jf3_worst, an / ac);
                printf("  info  JF3 %-6s the made joint (node %d) turns %.1f rad/s2, the node below it (%d) %.1f: %.3f (1.10)\n", rate, (int)g_jf3_node, an, (int)g_jf3_child, ac, an / ac);
            }
        }
        for (i = 0; i < 8; i++) {
            sm_free(&C[i]);
        }
    }
    {
        /* JF2: PLANT_FLOOR at a stand (row 0, from the 21st pair of it: the smoothed shift settled), as Garry's Mod calls libsa1 at 60 Hz */
        sa1_character_id id = 0;
        uint32_t gen = 0xFFFFFFFFu;
        int f, run = 0, n = 0;
        if (create(&b.d, &id) == SA1_OK && id != 0) {
            sa1_character_set_option(g_ctx, id, SA1_COPT_SKIN_ANIM, (int32_t)spec[5].anim);
            for (f = 0; f < 600; f++) {
                sa1_input in;
                const sa1_render *r = NULL;
                memset(&in, 0, sizeof in);
                in.struct_size = sizeof in;
                if (f >= 120 && f < 240) {
                    in.stick_y = 0.6f;      /* a walk, then a stop and a stand (row 0, as 100-S6's) */
                }
                sa1_character_tick(g_ctx, id, &in, 1.0f / 60.0f, NULL, NULL);
                sa1_character_render(g_ctx, id, -1.0f, &r);
                if (r != NULL && r->generation != gen) {
                    const sa1_render *r1 = NULL;
                    uint32_t arch = 0;
                    double lo;
                    gen = r->generation;
                    sa1k_test_get(skin_of(id), g_sm_ti);
                    run = g_sm_ti->drive_row == 0 ? run + 1 : 0;
                    sa1_character_skin_archive(g_ctx, id, &arch);
                    sa1_character_render(g_ctx, id, 1.0f, &r1);
                    lo = skin_low(r1, arch);
                    if (run > 20 && lo < 1e29) {
                        n++;
                        stand_worst = fmax(stand_worst, fabs(lo));
                    }
                }
            }
            sa1_character_destroy(g_ctx, id);
        }
        printf("  info  JF2 PLANT_FLOOR at a stand: %d pairs settled, its lowest point within %.3f of the floor\n", n, stand_worst);
        if (n < 20) {
            stand_worst = 1.0;
        }
    }
    (void)switches;
    (void)steady_pairs;
    CHECK(son_n > 20 && son_bad == 0, "JF1 Sonic as a file, the plant on (the default): z, v, p, a within 1.00 +- 0.05 of himself with NO_PLANT in every row class at every rate "
          "(%d of %d off; the worst %.3f)", son_bad, son_n, son_worst);
    CHECK(jf_draw_n > 1000 && jf_s_worst <= 2e-3 && jf_draw_worst <= 2e-3, "JF1 Sonic as a file, the default: the plant's shift |S| at most %.2e units every pair, its draw at most %.2e units from "
          "its NO_PLANT draw in %ld frames (2e-3, 0.008 Garry's Mod units: T is Sonic's own lowest point minus his file's, read from a world's memory, MEASURED 1e-3 apart)", jf_s_worst, jf_draw_worst,
          jf_draw_n);
    CHECK(gj1_n > 20 && gj1_bad == 0, "JF1 GJ1 a made file (legs 1.2 x): its default plant adds no jitter: z, p, a at most 1.10 x itself with NO_PLANT in every row class, the jump and the spin "
          "dash included (the stand: + 2 %% of the jog's own, NO_PLANT standing still there) (%d of %d over; the worst ratio of every other row %.3f)", gj1_bad, gj1_n, gj1_worst);
    CHECK(reset_bad == 0, "JF1 the plant's follower takes its target at once only on events: no reset in rows 9-13 or the turn (%d classes with one)", reset_bad);
    CHECK(jf2_n > 20 && jf2_bad == 0 && stand_worst <= 0.08, "JF2 the made long legs: by default its lowest point where Sonic's own models' is (|mean| 0.10, p95 0.30; out of the jump's ball 0.75: "
          "%d of %d classes over; %d with p95 over 0.30 there); PLANT_FLOOR at a stand within %.3f of the floor (0.08)", jf2_bad, jf2_n, jf2_tradeoff, stand_worst);
    CHECK(jf2_n > 20 && jf2_fbad == 0, "JF2 PLANT_FLOOR (the Review's GC of a floor mode): at pairs over the floor mean at most 0.15, p95 0.35, max 0.60 in every row class at every rate (%d of %d over)",
          jf2_fbad, jf2_n);
    CHECK(jf3_n > 3 && jf3_bad == 0, "JF3 the made joint (a node the world draws no model on) turns at most 1.10 x the node below it that it follows in rows 9-13 (%d of %d rates over; the worst %.3f)", jf3_bad,
          jf3_n, jf3_worst);
    sa1_skin_release(g_ctx, a.id);
    sa1_skin_release(g_ctx, b.id);
    sa1_skin_release(g_ctx, e.id);
    fs_free(&a);
    fs_free(&b);
    fs_free(&e);
    free(C);
    free(g_sm_ti);
    g_sm_ti = NULL;
}
/* (b1b2-finish; sadc docs/research/gsa1_100_jitter.md "b1b2-finish") JF4: a file skin without a BALL of its own comes out of the base's own ball after a jump in place with
   its feet on Sonic's at once (sk_fchar.base_ball_last: SK_PLANT_EV_HARD; nothing of the skin was drawn in the ball). MEASURED before on the real path (the owner's two
   skins without a ball): eased from the shift before the jump, the body came out 0.47-0.60 units under Sonic's lowest point and rose over 6 pairs after every landing.
   The scope: the same long legs WITH a ball go on from the ball's shift (fix-plant's SK_PLANT_EV_SOFT, unchanged). As Garry's Mod calls libsa1 at 60 Hz */
static void test_jf4(void)
{
#if defined(SA1_API_SKIN_SMOOTH)
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    sa1k_test_info *ti = (sa1k_test_info *)malloc(sizeof *ti);
    int which, ok_all = 1;
    double out_d[2] = { -1.0, -1.0 }, after_w[2] = { 0.0, 0.0 }, out_t[2] = { 0.0, 0.0 };
    int outs[2] = { 0, 0 }, n_after[2] = { 0, 0 }, balls[2] = { 0, 0 };
    printf("JF4 (b1b2-finish) a file skin without a BALL out of the base's own ball after a jump in place, as Garry's Mod calls libsa1 at 60 Hz\n");
    for (which = 0; which < 2; which++) {
        fskin f;
        mb_file legs, ball;
        sa1_character_id id = 0;
        int fr, pair = 0, hidden = 0, out_pair = -1;
        uint32_t gen = 0xFFFFFFFFu;
        if (build_edit(cs->main_object_addr, NULL, ed_longlegs, 0, &legs) != 0) {
            CHECK(0, "JF4 the file");
            ok_all = 0;
            break;
        }
        fs_init(&f, which == 0 ? "jf4noball" : "jf4ball");
        fs_add(&f, "a_body.sa1mdl", &legs);
        if (which == 1) {
            ball = mf_copy(&g_ball);
            fs_add(&f, "b_ball.sa1mdl", &ball);
        }
        if (create(&f.d, &id) != SA1_OK || id == 0) {
            CHECK(0, "JF4 the wearer: %s", sa1_last_error(g_ctx));
            fs_free(&f);
            ok_all = 0;
            break;
        }
        sa1_character_set_option(g_ctx, id, SA1_COPT_SKIN_ANIM, (int32_t)JF_DEFAULT);
        for (fr = 0; fr < 360; fr++) {
            sa1_input in;
            const sa1_render *r = NULL;
            memset(&in, 0, sizeof in);
            in.struct_size = sizeof in;
            in.buttons = (pair >= 60 && pair < 64) ? SA1_BUTTON_JUMP : 0u;     /* a jump in place, after the spawn's landing has settled */
            sa1_character_tick(g_ctx, id, &in, 1.0f / 60.0f, NULL, NULL);
            sa1_character_render(g_ctx, id, -1.0f, &r);
            if (r != NULL && r->generation != gen) {
                sa1_skin_frame_info fi;
                int body;
                gen = r->generation;
                pair++;
                memset(&fi, 0, sizeof fi);
                fi.struct_size = sizeof fi;
                if (sa1_character_skin_frame(g_ctx, id, &fi) != SA1_OK) {
                    continue;
                }
                body = fi.parts != 0u && !fi.ball;
                balls[which] += fi.ball != 0u;
                sa1k_test_get(skin_of(id), ti);
                if (pair > 60 && !body) {
                    hidden++;
                } else if (pair > 60 && body && hidden >= 3 && out_pair < 0) {
                    out_pair = pair;
                    outs[which]++;
                    out_d[which] = fabs(ti->plant_s - ti->plant_t);
                    out_t[which] = ti->plant_t;
                } else if (out_pair >= 0 && body && pair > out_pair && pair <= out_pair + 6) {
                    double d = fabs(ti->plant_s - ti->plant_t);
                    after_w[which] = d > after_w[which] ? d : after_w[which];
                    n_after[which]++;
                }
            }
        }
        printf("  info  JF4 %s: %d pairs of the ball (its own drawn %d), out at pair %d: |S - T| %.6f (T %+.4f), the 6 pairs after it at most %.4f (%d)\n",
               which == 0 ? "without a BALL" : "with a BALL", hidden, balls[which], out_pair, out_d[which], out_t[which], after_w[which], n_after[which]);
        sa1_character_destroy(g_ctx, id);
        fs_free(&f);
    }
    if (ok_all) {
        CHECK(outs[0] == 1 && balls[0] == 0 && out_d[0] >= 0.0 && out_d[0] <= 1e-6 && n_after[0] >= 5 && after_w[0] <= 0.10,
              "JF4 without a BALL: out of the base's own ball after a jump in place, its shift takes its target at once (|S - T| %.6f; 1e-6) and stays within %.4f of it the "
              "6 pairs after (0.10): no rise after the landing", out_d[0], after_w[0]);
        CHECK(outs[1] == 1 && balls[1] > 0 && out_d[1] > 1e-3, "JF4 with a BALL of its own (%d ball pairs drawn): the body goes on from the ball's shift (|S - T| %.4f at its first pair: "
              "fix-plant's SK_PLANT_EV_SOFT, unchanged)", balls[1], out_d[1]);
    }
    free(ti);
#else
    printf("JF4: this libsa1 has no SA1_API_SKIN_SMOOTH\n");
#endif
}

/* ---- S-GOLD-F (round 1.0.0-beta1b2, lane jit-plant; sadc docs/research/gsa1_100_jitter.md 5.6, JF1): Sonic as a file with NO_PLANT | NO_STITCH byte for byte -------
 * Every byte of sa1_render (skin_test.c's S-GOLD hash) of Sonic as a file worn with G-SA1's file-skin option (GLOW | GLOW_GAME) plus NO_PLANT | NO_STITCH: script 1 through
 * the pair loop (alpha 0 and 0.5, the shoes and the ring shown, a hit at pair 470), script 1 again as Garry's Mod calls libsa1 at 144 Hz (tick(1 / 144), render(-1)), and
 * script 2 (its links, curled rows and landings) through the pair loop. Recorded on a scratch copy of 1.0.0-beta1b's released libsa1 (sadc build/scratch/jitfix/b1b_lib:
 * x86_64-windows libsa1.a sha1 358df221b39c, x86-windows f2103427e700) before the lane's first edit of libsa1's sources, x86-windows = x86_64-windows. */
#define SGF_PAIRS     0xA732BFC6u     /* (from pair 1 on: pair 0 is the create's own first pose, made before the option reaches a pair, with the create's default, the plant on; the */
#define SGF_144       0x708FB13Fu     /*  first recording, every pair, was 06D81D2F 7D4B051C C4AD21B8 on beta 1b and differed only in pair 0's two frames, by design: the plant's default) */
#define SGF_SCRIPT2   0xB1E02B99u
#define SGF_ANIM      (SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_GLOW_GAME | SA1_SKIN_ANIM_NO_PLANT | SA1_SKIN_ANIM_NO_STITCH)
/* 1.0.0-beta2 (b2-1c-lib): the pin's run asks for no upgrade piece (the UPG field 2): script 1 shows the upgrades, which beta 1b drew as the plain parts and beta 1c
   draws as the game's pieces on a body that fits (R-U2 3, by design); every other 1c part is off in the pin's run by itself (no Super world, no AURA file, no
   quills bit). The default's script-1 hashes are printed beside it, not pinned */
#define SGF_NO_PIECES (2u << SA1_SKIN_ANIM_UPG_SHIFT)
static uint32_t g_sgf_anim = SGF_ANIM | SGF_NO_PIECES;

static uint32_t sgf_u32(uint32_t h, uint32_t v)
{
    const uint8_t *b = (const uint8_t *)&v;
    int i;
    for (i = 0; i < 4; i++) {
        h = (h ^ b[i]) * 16777619u;
    }
    return h;
}

static uint32_t sgf_bytes(uint32_t h, const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    size_t i;
    for (i = 0; i < n; i++) {
        h = (h ^ b[i]) * 16777619u;
    }
    return h;
}

static uint32_t sgf_render(uint32_t h, const sa1_render *r)
{
    uint32_t i;
    if (r == NULL) {
        return sgf_u32(h, 0xA5A5A5A5u);
    }
    h = sgf_u32(h, r->num_triangles);
    h = sgf_u32(h, r->interpolated);
    h = sgf_bytes(h, r->position, sizeof r->position);
    h = sgf_bytes(h, &r->yaw, sizeof r->yaw);
    h = sgf_u32(h, r->flags);
    if (r->num_triangles) {
        if (r->positions) {
            h = sgf_bytes(h, r->positions, 36u * r->num_triangles);
        }
        if (r->normals) {
            h = sgf_bytes(h, r->normals, 36u * r->num_triangles);
        }
        if (r->uvs) {
            h = sgf_bytes(h, r->uvs, 24u * r->num_triangles);
        }
        if (r->colors) {
            h = sgf_bytes(h, r->colors, 12u * r->num_triangles);
        }
    }
    h = sgf_u32(h, r->num_draws);
    for (i = 0; i < r->num_draws && r->draws != NULL; i++) {
        const sa1_draw *d = &r->draws[i];
        h = sgf_u32(h, d->prim);
        h = sgf_u32(h, d->first);
        h = sgf_u32(h, d->count);
        h = sgf_u32(h, (uint32_t)d->archive);
        h = sgf_u32(h, (uint32_t)d->texture);
        h = sgf_u32(h, d->material);
        h = sgf_u32(h, d->flags);
        h = sgf_u32(h, (uint32_t)d->blend_src | ((uint32_t)d->blend_dst << 8) | ((uint32_t)d->source << 16));
        h = sgf_u32(h, d->order);
        h = sgf_bytes(h, d->diffuse, 4);
    }
    h = sgf_u32(h, r->num_sprites);
    if (r->num_sprites && r->sprites) {
        h = sgf_bytes(h, r->sprites, sizeof r->sprites[0] * r->num_sprites);
    }
    h = sgf_u32(h, r->num_line_vertices);
    if (r->num_line_vertices && r->line_vertices) {
        h = sgf_bytes(h, r->line_vertices, sizeof r->line_vertices[0] * r->num_line_vertices);
    }
    return h;
}

/* one run: mode 0 script 1 by pairs, 1 script 1 at 144 Hz, 2 script 2 by pairs; *tris the skin's triangles drawn */
static int sgf_run(const sa1_skin_desc *skin, int mode, uint32_t *h_out, uint32_t *skin_tris)
{
    sa1_character_id id = 0;
    uint32_t h = 2166136261u, arch = 0;
    int p;
    *skin_tris = 0;
    if (create(skin, &id) != SA1_OK || id == 0) {
        printf("  S-GOLD-F create: %s\n", sa1_last_error(g_ctx));
        return -1;
    }
    sa1_character_set_option(g_ctx, id, SA1_COPT_SKIN_ANIM, (int32_t)g_sgf_anim);
    sa1_character_skin_archive(g_ctx, id, &arch);
    if (mode != 2) {
        flags_on(id);
        sa1_character_add_rings(g_ctx, id, 20);
    }
    if (mode == 1) {
        int f, nf = 560 * 144 / 30, hit = 0;
        for (f = 0; f < nf; f++) {
            float sy;
            uint32_t b;
            const sa1_render *r = NULL;
            sa1_input in;
            p = (int)((int64_t)f * 30 / 144);
            b = script(p, &sy, id);
            /* (pair 0's frames are hashed from pair 1 on: the create's own first pose, before the option above reaches a pair, is the create's default, the plant on) */
            if (p >= 470 && !hit) {
                sa1_damage dm;
                memset(&dm, 0, sizeof dm);
                dm.struct_size = sizeof dm;
                sa1_character_damage(g_ctx, id, &dm);
                hit = 1;
            }
            memset(&in, 0, sizeof in);
            in.struct_size = sizeof in;
            in.stick_y = sy;
            in.buttons = b;
            sa1_character_tick(g_ctx, id, &in, 1.0f / 144.0f, NULL, NULL);
            sa1_character_render(g_ctx, id, -1.0f, &r);
            if (p >= 2) {       /* (render(-1) interpolates from the create's pose until the second pair) */
                h = sgf_render(h, r);
                *skin_tris += skin_tris_of(r, arch);
            }
        }
    } else {
        int np = mode == 0 ? 560 : 300;
        for (p = 0; p < np; p++) {
            float sx = 0.0f, sy;
            uint32_t b;
            int sub;
            if (mode == 0) {
                b = script(p, &sy, id);
                if (p == 470) {
                    sa1_damage dm;
                    memset(&dm, 0, sizeof dm);
                    dm.struct_size = sizeof dm;
                    sa1_character_damage(g_ctx, id, &dm);
                }
                tick(id, sy, b);
            } else {
                b = script2(p, &sx, &sy);
                tick2(id, sx, sy, b);
            }
            for (sub = 0; sub < 2; sub++) {
                const sa1_render *r = NULL;
                sa1_character_render(g_ctx, id, sub ? 0.5f : 0.0f, &r);
                if (p == 0) {
                    continue;   /* the create's own first pose, before the option reached a pair (the create's default: the plant on) */
                }
                h = sgf_render(h, r);
                *skin_tris += skin_tris_of(r, arch);
                if (getenv("SGF_DUMP") != NULL && mode == 0 && r != NULL) {
                    uint32_t i, hp = sgf_bytes(2166136261u, r->positions, 36u * r->num_triangles), hn = sgf_bytes(2166136261u, r->normals, 36u * r->num_triangles), hd = 2166136261u;
                    for (i = 0; i < r->num_draws; i++) {
                        hd = sgf_bytes(hd, &r->draws[i], sizeof r->draws[i]);
                    }
                    printf("sgf %d %d tris %u draws %u pos %08X nrm %08X draws %08X spr %u lines %u\n", p, sub, (unsigned)r->num_triangles, (unsigned)r->num_draws, (unsigned)hp, (unsigned)hn, (unsigned)hd,
                           (unsigned)r->num_sprites, (unsigned)r->num_line_vertices);
                }
            }
        }
    }
    sa1_character_destroy(g_ctx, id);
    *h_out = h;
    return 0;
}

static void test_sgold_f(void)
{
    fskin s;
    uint32_t h[3] = { 0, 0, 0 }, t[3] = { 0, 0, 0 };
    int k;
    printf("S-GOLD-F (jit-plant) Sonic as a file with NO_PLANT | NO_STITCH byte for byte 1.0.0-beta1b's\n");
    if (!g_have_files) {
        CHECK(0, "S-GOLD-F the files");
        return;
    }
    fs_init(&s, "sgfsonic");
    {
        mb_file a = mf_copy(&g_body), b = mf_copy(&g_ball), c = mf_copy(&g_curled);
        fs_add(&s, "models/a_body.sa1mdl", &a);
        fs_add(&s, "models/b_ball.sa1mdl", &b);
        fs_add(&s, "models/c_curled.sa1mdl", &c);
    }
    for (k = 0; k < 3; k++) {
        if (sgf_run(&s.d, k, &h[k], &t[k]) != 0) {
            CHECK(0, "S-GOLD-F run %d", k);
            sa1_skin_release(g_ctx, s.id);
            fs_free(&s);
            return;
        }
    }
    printf("  info  S-GOLD-F option %u: script 1 by pairs %08X (%u skin triangles), at 144 Hz as Garry's Mod calls it %08X (%u), script 2 %08X (%u)\n", (unsigned)g_sgf_anim,
           (unsigned)h[0], (unsigned)t[0], (unsigned)h[1], (unsigned)t[1], (unsigned)h[2], (unsigned)t[2]);
    printf("DETERMINISM sgold-f %08X %08X %08X\n", (unsigned)h[0], (unsigned)h[1], (unsigned)h[2]);
    CHECK(t[0] > 0u && t[1] > 0u && t[2] > 0u && h[0] == SGF_PAIRS && h[1] == SGF_144 && h[2] == SGF_SCRIPT2,
          "JF1 S-GOLD-F Sonic as a file with NO_PLANT | NO_STITCH byte for byte 1.0.0-beta1b's: %08X %08X %08X (1.0.0-beta1b: %08X %08X %08X)", (unsigned)h[0], (unsigned)h[1],
          (unsigned)h[2], (unsigned)SGF_PAIRS, (unsigned)SGF_144, (unsigned)SGF_SCRIPT2);
    {
        /* 1.0.0-beta2 (b2-1c-lib): the same runs with the UPG field 0 (the word auto: the game's pieces where the body fits), not pinned: script 2 shows no upgrade
           and stays the pin's */
        uint32_t hd[3] = { 0, 0, 0 }, td[3] = { 0, 0, 0 };
        g_sgf_anim = SGF_ANIM;
        for (k = 0; k < 3; k++) {
            if (sgf_run(&s.d, k, &hd[k], &td[k]) != 0) {
                break;
            }
        }
        g_sgf_anim = SGF_ANIM | SGF_NO_PIECES;
        printf("  info  S-GOLD-F option %u (the upgrade pieces by the word): script 1 by pairs %08X (%u skin triangles), at 144 Hz %08X (%u), script 2 %08X (%u)\n",
               (unsigned)SGF_ANIM, (unsigned)hd[0], (unsigned)td[0], (unsigned)hd[1], (unsigned)td[1], (unsigned)hd[2], (unsigned)td[2]);
        CHECK(k == 3 && hd[2] == SGF_SCRIPT2, "S-GOLD-F's second script (no upgrade shown) with the pieces by the word: %08X (the pin %08X)", (unsigned)hd[2],
              (unsigned)SGF_SCRIPT2);
    }
    sa1_skin_release(g_ctx, s.id);
    fs_free(&s);
}

/* ---- SF10: Character Select ------------------------------------------------------------------------------------------------------------------------------ */
static void test_sf10(void)
{
    fskin s;
    sa1_frontend_desc d;
    sa1_frontend *fe = NULL;
    int f;
    uint32_t tris = 0, arch = 0, slot = 0;
    sa1_skin_report rep;
    sa1_status st;
    printf("SF10 Character Select wears a skin from files\n");
    fs_init(&s, "sf10");
    {
        mb_file a = mf_copy(&g_body), b = mf_copy(&g_ball);
        fs_add(&s, "a.sa1mdl", &a);
        fs_add(&s, "b.sa1mdl", &b);
    }
    memset(&rep, 0, sizeof rep);
    rep.struct_size = sizeof rep;
    sa1_skin_preload(g_ctx, &s.d, &rep);
    slot = rep.slot;
    arch = SA1_ARCHIVE_SKIN_FIRST + slot;
    memset(&d, 0, sizeof d);
    d.struct_size = sizeof d;
    d.language = 1;
    d.slot = 0;
    d.open_slots = ~0u;
    if (SA1_FAILED(sa1_frontend_open(g_ctx, &d, &fe))) {
        CHECK(0, "SF10 open: %s", sa1_last_error(g_ctx));
        fs_free(&s);
        return;
    }
    st = sa1_frontend_set_slot_skin(fe, 0, &s.d);
    CHECK(st == SA1_OK, "SF10 sa1_frontend_set_slot_skin: %s", sa1_status_string(st));
    CHECK(sa1_skin_release(g_ctx, s.id) == SA1_ERR_UNSUPPORTED, "SF10 Character Select's slot is a wearer: not released");
    for (f = 0; f < 200; f++) {
        sa1_frontend_input in;
        uint32_t n = 0;
        const sa1_render *r = NULL;
        int32_t kind = -1;
        sa1_event ev[64];
        memset(&in, 0, sizeof in);
        in.struct_size = sizeof in;
        sa1_frontend_tick(fe, 1.0f / 60.0f, &in, &n);
        do {
            n = 0;
            sa1_frontend_poll(fe, ev, 64, &n);
        } while (n == 64);
        if (sa1_frontend_render(fe, &r, &kind) == SA1_OK && r != NULL) {
            tris += skin_tris(r, arch);
        }
    }
    CHECK(tris > 0u, "SF10 Character Select's slot 0 draws the file skin's parts: %u triangles on archive %u over 200 frames", (unsigned)tris, (unsigned)arch);
    sa1_frontend_close(fe);
    CHECK(sa1_skin_release(g_ctx, s.id) == SA1_OK, "SF10 released once Character Select closed");
    fs_free(&s);
}

/* ---- LIB-K: the shells' colours (GLOW_GAME, glow_rgb) --------------------------------------------------------------------------------------------- */
static int shell_col(const sa1_render *r, uint8_t col[3])
{
    uint32_t i;
    for (i = 0; r != NULL && r->draws != NULL && i < r->num_draws; i++) {
        const sa1_draw *d = &r->draws[i];
        if (d->prim == SA1_PRIM_TRIANGLES && d->archive < 0 && d->source == SA1_SOURCE_MODEL && d->material == 0x26182400u && d->count != 0u) {
            memcpy(col, r->colors + 12u * d->first, 3);
            return 1;
        }
    }
    return 0;
}

static void test_libk(void)
{
    fskin s;
    sa1_character_id ia = 0, ib = 0;
    int p, na = 0, nb = 0;
    uint8_t ca[3] = { 0, 0, 0 }, cb[3] = { 0, 0, 0 };
    printf("LIB-K the shells in the skin's glow colour or the game's\n");
    fs_init(&s, "libk");
    s.d.glow_rgb[0] = 1.0f;
    s.d.glow_rgb[1] = 0.0f;
    s.d.glow_rgb[2] = 0.0f;
    {
        mb_file a = mf_copy(&g_body);
        fs_add(&s, "a.sa1mdl", &a);
    }
    if (create(&s.d, &ia) != SA1_OK || create(&s.d, &ib) != SA1_OK) {
        CHECK(0, "LIB-K the worlds");
        fs_free(&s);
        return;
    }
    sa1_character_set_option(g_ctx, ia, SA1_COPT_SKIN_ANIM, (int32_t)SA1_SKIN_ANIM_GLOW);
    sa1_character_set_option(g_ctx, ib, SA1_COPT_SKIN_ANIM, (int32_t)(SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_GLOW_GAME));
    flags_on(ia);
    flags_on(ib);
    for (p = 0; p < 200; p++) {
        const sa1_render *r = NULL;
        uint8_t c[3];
        uint32_t bt = (p >= 30 && p < 170) ? SA1_BUTTON_ACTION : 0u;
        tick(ia, 0.0f, bt);
        tick(ib, 0.0f, bt);
        sa1_character_render(g_ctx, ia, 1.0f, &r);
        if (shell_col(r, c) && na++ == 0) {
            memcpy(ca, c, 3);
        }
        sa1_character_render(g_ctx, ib, 1.0f, &r);
        if (shell_col(r, c) && nb++ == 0) {
            memcpy(cb, c, 3);
        }
    }
    CHECK(na > 0 && nb > 0 && ca[0] > ca[2] && cb[2] > cb[0], "LIB-K the charge's shells: in glow_rgb red (%u pairs, %02X%02X%02X), with GLOW_GAME the game's blue (%u pairs, %02X%02X%02X)",
          na, ca[0], ca[1], ca[2], nb, cb[0], cb[1], cb[2]);
    sa1_character_destroy(g_ctx, ia);
    sa1_character_destroy(g_ctx, ib);
    sa1_skin_release(g_ctx, s.id);
    fs_free(&s);
}


/* ---- SF4: hostile files through the skin path; the caps of RS2.7 / RS2.12 ------------------------------------------------------------------------------ */
static uint32_t g_rng = 0x2545F491u;
static uint32_t rnd(void)
{
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return g_rng;
}

/* node 10's model's points all in one 0.02-unit cell (RS2.7: that part is not drawn) */
static void ed_dense(gm *m, int arg)
{
    int32_t md = m->fig.num_nodes > 10u ? m->nodes[10].model : -1;
    uint32_t k;
    (void)arg;
    if (md < 0 || m->models[md].num_points > 200u) {
        return;
    }
    {
        float *pts = (float *)gm_alloc(m, 12u * 200u), *nrm = (float *)gm_alloc(m, 12u * 200u);
        for (k = 0; k < 3u * 200u; k++) {
            pts[k] = 0.001f * (float)(k % 3u);
            nrm[k] = k % 3u == 1u ? 1.0f : 0.0f;
        }
        if (m->models[md].num_points < 200u) {
            m->models[md].num_points = 200u;
        }
        m->models[md].points = pts;
        if (m->models[md].normals != NULL) {
            m->models[md].normals = nrm;
        }
    }
}

/* a scale of 1e-30 on node 22 (RS2.12: counts as zero, the head and its subtree not drawn) */
static void ed_tiny(gm *m, int arg)
{
    (void)arg;
    if (m->fig.num_nodes > 22u) {
        m->nodes[22].scl[0] = m->nodes[22].scl[1] = m->nodes[22].scl[2] = 1e-30f;
    }
}

/* node 30 placed 20,000 units away (F17: its rest reaches past 10,000 units) */
static void ed_far(gm *m, int arg)
{
    (void)arg;
    if (m->fig.num_nodes > 30u) {
        m->nodes[30].pos[0] = 9000.0f;
        m->nodes[29].pos[0] = 9000.0f;
        m->nodes[27].pos[0] = 9000.0f;
    }
}

static void test_sf4(void)
{
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    sa1_skin_report *rep = (sa1_skin_report *)calloc(1, sizeof *rep);
    fskin s;
    mb_file fd_, ft, ff;
    uint32_t k, accepted = 0, refused = 0, worn = 0, faults = 0, nonfinite = 0, i;
    sa1_status st;
    clock_t c0 = clock();
    printf("SF4 hostile files through the skin path; the caps\n");
    rep->struct_size = sizeof *rep;
    /* the caps */
    if (build_edit(cs->main_object_addr, NULL, ed_dense, 0, &fd_) == 0 && build_edit(cs->main_object_addr, NULL, ed_tiny, 0, &ft) == 0 &&
        build_edit(cs->main_object_addr, NULL, ed_far, 0, &ff) == 0) {
        fs_init(&s, "sf4dense");
        fs_add(&s, "a.sa1mdl", &fd_);
        g_quiet = 1;
        st = sa1_skin_check(g_ctx, &s.d, rep);
        g_quiet = 0;
        CHECK(st == SA1_OK && rep->parts == 27u && rep->cell_points <= SA1_SKIN_CELL_POINTS_MAX,
              "SF4 [RS2.7] a part with every point in one 0.02-unit cell is not drawn: %s, %u parts of 28 drawn, the most in a cell %u", sa1_status_string(st),
              (unsigned)rep->parts, (unsigned)rep->cell_points);
        fs_free(&s);
        fs_init(&s, "sf4tiny");
        fs_add(&s, "a.sa1mdl", &ft);
        st = sa1_skin_check(g_ctx, &s.d, rep);
        CHECK(st == SA1_OK && rep->parts == 26u, "SF4 [RS2.12] a scale of 1e-30 counts as zero: the head and its face not drawn (%u parts of 28)", (unsigned)rep->parts);
        fs_free(&s);
        fs_init(&s, "sf4far");
        fs_add(&s, "a.sa1mdl", &ff);
        g_quiet = 1;
        st = sa1_skin_check(g_ctx, &s.d, rep);
        g_quiet = 0;
        CHECK(st != SA1_OK && rep->fault == SA1_SKIN_FAULT_FILES && rep->file[0].role == SA1_SKIN_ROLE_REFUSED,
              "SF4 [RS2.12] F17 a rest reaching past 10,000 units: the body refused (%s, fault %u)", sa1_status_string(st), (unsigned)rep->fault);
        fs_free(&s);
    } else {
        CHECK(0, "SF4 the built files");
    }
    /* mutants of Sonic's own body and ball: byte flips, words of 0 / 0xFFFFFFFF / a large count, truncations */
    g_quiet = 1;
    for (k = 0; k < 2000u; k++) {
        mb_file a = mf_copy(&g_body), b = mf_copy(&g_ball);
        uint32_t n = 1u + rnd() % 8u, j, kind = rnd() % 4u;
        sa1_character_id id = 0;
        for (j = 0; j < n; j++) {
            uint32_t off = 16u + rnd() % (a.size - 20u);
            if (kind == 0u) {
                a.data[off] ^= (uint8_t)(1u << (rnd() % 8u));
            } else if (kind == 1u) {
                uint32_t v = (rnd() & 1u) ? 0xFFFFFFFFu : (rnd() % 3u == 0u ? 0x7FFFu : 0u);
                memcpy(a.data + (off & ~3u), &v, 4);
            } else if (kind == 2u) {
                a.data[off] = (uint8_t)rnd();
            }
        }
        if (kind == 3u) {
            a.size = 16u + rnd() % (a.size - 16u);
        }
        fs_init(&s, "sf4mut");
        fs_add(&s, "a.sa1mdl", &a);
        fs_add(&s, "b.sa1mdl", &b);
        st = sa1_skin_check(g_ctx, &s.d, rep);
        if (st == SA1_OK) {
            accepted++;
        } else {
            refused++;
            faults += rep->fault != SA1_SKIN_FAULT_FILES && rep->fault != SA1_SKIN_FAULT_HOST;
        }
        if (st == SA1_OK && k % 10u == 0u && create(&s.d, &id) == SA1_OK) {
            int p;
            for (p = 0; p < 20; p++) {
                const sa1_render *r = NULL;
                tick(id, p > 5 ? 1.0f : 0.0f, p == 12 ? SA1_BUTTON_JUMP : 0u);
                sa1_character_render(g_ctx, id, p & 1 ? 0.5f : 1.0f, &r);
                for (i = 0; r != NULL && r->positions != NULL && i < 9u * r->num_triangles; i++) {
                    if (!isfinite(r->positions[i])) {
                        nonfinite++;
                    }
                }
            }
            sa1_character_destroy(g_ctx, id);
            worn++;
        }
        sa1_skin_release(g_ctx, s.id);
        fs_free(&s);
    }
    g_quiet = 0;
    CHECK(accepted + refused == 2000u && faults == 0u && nonfinite == 0u && worn > 0u,
          "SF4 2000 mutants of Sonic's own body: %u accepted, %u refused (each with the files' fault), %u worn for 20 pairs with no non-finite vertex (%u), %.1f s",
          (unsigned)accepted, (unsigned)refused, (unsigned)worn, (unsigned)nonfinite, (double)(clock() - c0) / CLOCKS_PER_SEC);
    free(rep);
}

/* ---- SF3 (r1b-fix-lib, gsa1_100_skins.md 6 SF3 and 3.5 rules 5-6): every ignore bit over stored values, BREAK and zero scale above meshes, a mirror, F17 by
   every node scaled 10, a NaN put into a posed point by the test switch, and a scale chain whose rest cancels but whose pose does not (RS2.12) -------------- */
static int32_t g_ed_node = -1;     /* the node an edit chose */
static uint32_t g_ed_under;        /* the meshed nodes under it */

static uint32_t gm_depth(const gm *m, uint32_t i)
{
    uint32_t d = 0;
    int32_t p = m->nodes[i].parent;
    while (p >= 0 && d < 300u) {
        d++;
        p = m->nodes[p].parent;
    }
    return d;
}

static int gm_under(const gm *m, uint32_t i, uint32_t anc)
{
    int32_t p = m->nodes[i].parent;
    uint32_t guard = 0;
    while (p >= 0 && guard++ < 300u) {
        if ((uint32_t)p == anc) {
            return 1;
        }
        p = m->nodes[p].parent;
    }
    return 0;
}

static uint32_t gm_meshed_under(const gm *m, uint32_t anc)
{
    uint32_t i, n = 0;
    for (i = 0; i < m->fig.num_nodes; i++) {
        n += m->nodes[i].model >= 0 && gm_under(m, i, anc);
    }
    return n;
}

static int gm_has_child(const gm *m, uint32_t k)
{
    uint32_t i;
    for (i = 0; i < m->fig.num_nodes; i++) {
        if (m->nodes[i].parent == (int32_t)k) {
            return 1;
        }
    }
    return 0;
}

/* the first meshed node at or after `from` with at least `under` meshed nodes below it */
static int32_t gm_pick(const gm *m, uint32_t from, uint32_t under)
{
    uint32_t i;
    for (i = from; i < m->fig.num_nodes; i++) {
        if (m->nodes[i].model >= 0 && gm_meshed_under(m, i) >= under) {
            return (int32_t)i;
        }
    }
    return -1;
}

/* the first meshed leaf at or after `from` at depth `depth` or more */
static int32_t gm_pick_leaf(const gm *m, uint32_t from, uint32_t depth)
{
    uint32_t i;
    for (i = from; i < m->fig.num_nodes; i++) {
        if (m->nodes[i].model >= 0 && !gm_has_child(m, i) && gm_depth(m, i) >= depth) {
            return (int32_t)i;
        }
    }
    return -1;
}

/* a non-uniform stored scale on a meshed leaf; arg 1: and UNIT_POS | UNIT_ANG | UNIT_SCL on every node over its stored offset, angles and scale (never read) */
static void ed_bits(gm *m, int arg)
{
    int32_t k = gm_pick_leaf(m, 15u, 3u);
    uint32_t i;
    g_ed_node = k;
    if (k >= 0) {
        m->nodes[k].scl[0] = 1.25f;
        m->nodes[k].scl[1] = 0.8f;
        m->nodes[k].scl[2] = 1.1f;
    }
    for (i = 0; arg && i < m->fig.num_nodes; i++) {
        m->nodes[i].flags |= SA1_EVAL_UNIT_POS | SA1_EVAL_UNIT_ANG | SA1_EVAL_UNIT_SCL;
    }
}

/* BREAK on a meshed node with meshed nodes under it (its own part drawn, none under it) */
static void ed_break(gm *m, int arg)
{
    int32_t k = gm_pick(m, (uint32_t)arg, 2u);
    g_ed_node = k;
    g_ed_under = k >= 0 ? gm_meshed_under(m, (uint32_t)k) : 0u;
    if (k >= 0) {
        m->nodes[k].flags |= SA1_EVAL_BREAK;
    }
}

/* a zero scale axis on a meshed node with meshed nodes under it (it and every node under it left out) */
static void ed_zero(gm *m, int arg)
{
    int32_t k = gm_pick(m, (uint32_t)arg, 2u);
    g_ed_node = k;
    g_ed_under = k >= 0 ? 1u + gm_meshed_under(m, (uint32_t)k) : 0u;
    if (k >= 0) {
        m->nodes[k].scl[0] = 0.0f;
    }
}

/* a mirror (-1, 1, 1) on a meshed node with meshed nodes under it */
static void ed_mirror(gm *m, int arg)
{
    int32_t k = gm_pick(m, (uint32_t)arg, 1u);
    g_ed_node = k;
    if (k >= 0) {
        m->nodes[k].scl[0] = -1.0f;
    }
}

/* every node scaled 10 (F17: the rest reaches past 10,000 units) */
static void ed_all10(gm *m, int arg)
{
    uint32_t i, k;
    (void)arg;
    for (i = 0, g_depth_max = 0; i < m->fig.num_nodes; i++) {
        g_depth_max = gm_depth(m, i) > g_depth_max ? gm_depth(m, i) : g_depth_max;
    }
    for (i = 0; i < m->fig.num_nodes; i++) {
        for (k = 0; k < 3u; k++) {
            m->nodes[i].scl[k] *= 10.0f;
        }
    }
}

/* RS2.12: six levels above a deep meshed leaf scaled (1000, 0.001, 1) and turned 90 degrees about z, offsets 0: Ninja's composed rest cancels (F17 passes), the
   pose's scales axis by axis do not */
static void ed_cancel(gm *m, int arg)
{
    int32_t k = gm_pick_leaf(m, 0u, 7u), x;
    int lv;
    (void)arg;
    g_ed_node = k;
    for (x = k >= 0 ? m->nodes[k].parent : -1, lv = 0; x > 0 && lv < 6; x = m->nodes[x].parent, lv++) {
        m->nodes[x].scl[0] = 1000.0f;
        m->nodes[x].scl[1] = 0.001f;
        m->nodes[x].scl[2] = 1.0f;
        m->nodes[x].ang[2] += 0x4000;
        m->nodes[x].pos[0] = m->nodes[x].pos[1] = m->nodes[x].pos[2] = 0.0f;
    }
    g_ed_under = (uint32_t)lv;
}

/* the skin archive's triangles: non-finite floats, the largest |coordinate| (host units), a hash of every position and normal */
static void skin_stat(const sa1_render *r, uint32_t arch, uint32_t *nonfinite, double *maxabs, uint32_t *h)
{
    uint32_t i, k;
    for (i = 0; r != NULL && r->draws != NULL && i < r->num_draws; i++) {
        const sa1_draw *d = &r->draws[i];
        if (d->prim != SA1_PRIM_TRIANGLES || d->archive != (int32_t)arch) {
            continue;
        }
        for (k = 0; k < 9u * d->count; k++) {
            float v = r->positions[9u * d->first + k], nv = r->normals[9u * d->first + k];
            if (!isfinite(v) || !isfinite(nv)) {
                (*nonfinite)++;
            } else if (fabs((double)v) > *maxabs) {
                *maxabs = fabs((double)v);
            }
            if (h != NULL) {
                const uint8_t *b = (const uint8_t *)&r->positions[9u * d->first + k], *c = (const uint8_t *)&r->normals[9u * d->first + k];
                int j;
                for (j = 0; j < 4; j++) {
                    *h = (*h ^ b[j]) * 16777619u;
                    *h = (*h ^ c[j]) * 16777619u;
                }
            }
        }
    }
}

/* one skin of the body file (and Sonic's ball), worn n pairs of the first script with its 60 Hz frames: the skin draws' stats */
static int wear_stats(const mb_file *body, const char *id, int n, uint32_t *nonfinite, double *maxabs, uint32_t *bad, uint32_t *parts_lo, uint32_t *parts_hi)
{
    fskin s;
    sa1_character_id ch = 0;
    uint32_t arch = 0;
    int p;
    fs_init(&s, id);
    {
        mb_file a = mf_copy(body), b = mf_copy(&g_ball);
        fs_add(&s, "a.sa1mdl", &a);
        fs_add(&s, "b.sa1mdl", &b);
    }
    if (create(&s.d, &ch) != SA1_OK) {
        fs_free(&s);
        return -1;
    }
    sa1_character_skin_archive(g_ctx, ch, &arch);
    *parts_lo = 0xFFFFFFFFu;
    *parts_hi = 0;
    for (p = 0; p < n; p++) {
        float sy;
        uint32_t bt = script(p + 140, &sy, ch);
        const sa1_render *r = NULL;
        sa1_skin_frame_info fi;
        int sub;
        tick(ch, sy, bt);
        sa1_character_render(g_ctx, ch, 1.0f, &r);
        skin_stat(r, arch, nonfinite, maxabs, NULL);
        memset(&fi, 0, sizeof fi);
        fi.struct_size = sizeof fi;
        if (sa1_character_skin_frame(g_ctx, ch, &fi) == SA1_OK && fi.parts != 0u) {
            *parts_lo = fi.parts < *parts_lo ? fi.parts : *parts_lo;
            *parts_hi = fi.parts > *parts_hi ? fi.parts : *parts_hi;
        }
        for (sub = 1; sub < 4; sub++) {
            sa1_character_render(g_ctx, ch, 0.25f * (float)sub, &r);
            skin_stat(r, arch, nonfinite, maxabs, NULL);
        }
    }
    {
        sk_fchar *fc = sa1k_test_fchar(skin_of(ch));
        *bad = fc != NULL ? fc->bad_pairs : 0u;
    }
    sa1_character_destroy(g_ctx, ch);
    sa1_skin_release(g_ctx, s.id);
    fs_free(&s);
    return 0;
}

static void test_sf3_rules(void)
{
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    sa1_skin_report *rep = (sa1_skin_report *)calloc(1, sizeof *rep);
    fskin s;
    mb_file fp, fq, fb, fz, fm, f10, fc_;
    uint32_t base_parts, nf, bad, plo, phi;
    int32_t brk_node, zero_node, mirror_node, cancel_node, bits_node;
    uint32_t brk_under, zero_under, cancel_levels;
    double mx;
    sa1_status st;
    printf("SF3 (r1b-fix-lib) the tree rules over stored values: ignore bits, BREAK, zero scale, a mirror, F17, the NaN switch, a scale chain (RS2.12)\n");
    rep->struct_size = sizeof *rep;
    fs_init(&s, "sf3base");
    {
        mb_file a = mf_copy(&g_body);
        fs_add(&s, "a.sa1mdl", &a);
    }
    st = sa1_skin_check(g_ctx, &s.d, rep);
    base_parts = st == SA1_OK ? rep->parts : 0u;
    fs_free(&s);
    if (build_edit(cs->main_object_addr, NULL, ed_bits, 0, &fp) != 0) {
        CHECK(0, "SF3 the built files");
        free(rep);
        return;
    }
    bits_node = g_ed_node;
    build_edit(cs->main_object_addr, NULL, ed_bits, 1, &fq);
    build_edit(cs->main_object_addr, NULL, ed_break, 20, &fb);
    brk_node = g_ed_node;
    brk_under = g_ed_under;
    build_edit(cs->main_object_addr, NULL, ed_zero, 20, &fz);
    zero_node = g_ed_node;
    zero_under = g_ed_under;
    build_edit(cs->main_object_addr, NULL, ed_mirror, 15, &fm);
    mirror_node = g_ed_node;
    build_edit(cs->main_object_addr, NULL, ed_all10, 0, &f10);
    build_edit(cs->main_object_addr, NULL, ed_cancel, 0, &fc_);
    cancel_node = g_ed_node;
    cancel_levels = g_ed_under;
    /* (1) UNIT_POS | UNIT_ANG | UNIT_SCL on every node over stored offsets, angles and a non-uniform scale: never read (0.3 item 1) */
    {
        fskin a, b;
        sa1_character_id ia = 0, ib = 0;
        uint32_t aa = 0, ab = 0, ha = 2166136261u, hb = 2166136261u, nfa = 0, nfb = 0, posed_diff = 0;
        double ma = 0.0, mb = 0.0;
        static double DA[SK_FILE_NODES_MAX][12], DB[SK_FILE_NODES_MAX][12];
        int p;
        fs_init(&a, "sf3bits0");
        fs_init(&b, "sf3bits1");
        fs_add(&a, "a.sa1mdl", &fp);
        fs_add(&b, "a.sa1mdl", &fq);
        if (create(&a.d, &ia) == SA1_OK && create(&b.d, &ib) == SA1_OK) {
            sa1_character_skin_archive(g_ctx, ia, &aa);
            sa1_character_skin_archive(g_ctx, ib, &ab);
            for (p = 0; p < 200; p++) {
                float sy;
                uint32_t bt = script(p + 100, &sy, ia), n;
                const sa1_render *r = NULL;
                int sub;
                script(p + 100, &sy, ib);
                tick(ia, sy, bt);
                tick(ib, sy, bt);
                for (sub = 0; sub < 4; sub++) {
                    float al = sub == 0 ? 1.0f : 0.25f * (float)sub;
                    sa1_character_render(g_ctx, ia, al, &r);
                    skin_stat(r, aa, &nfa, &ma, &ha);
                    sa1_character_render(g_ctx, ib, al, &r);
                    skin_stat(r, ab, &nfb, &mb, &hb);
                }
                if (sa1k_test_file_pose(g_ctx, skin_of(ia), DA, SK_FILE_NODES_MAX) >= 0 && sa1k_test_file_pose(g_ctx, skin_of(ib), DB, SK_FILE_NODES_MAX) >= 0) {
                    for (n = 0; n < 73u; n++) {
                        posed_diff += memcmp(DA[n], DB[n], sizeof DA[n]) != 0;
                    }
                }
            }
            CHECK(bits_node >= 0 && posed_diff == 0u && ha == hb && nfa == 0u, "SF3 UNIT_POS | UNIT_ANG | UNIT_SCL on every node over the stored offsets, angles and node "
                  "%d's scale (1.25, 0.8, 1.1): every posed matrix byte-equal (%u differ) and every drawn position and normal of 200 pairs and their 60 Hz frames "
                  "byte-equal (%08X %08X)", (int)bits_node, (unsigned)posed_diff, (unsigned)ha, (unsigned)hb);
        } else {
            CHECK(0, "SF3 the bits worlds: %s", sa1_last_error(g_ctx));
        }
        sa1_character_destroy(g_ctx, ia);
        sa1_character_destroy(g_ctx, ib);
        sa1_skin_release(g_ctx, a.id);
        sa1_skin_release(g_ctx, b.id);
        fs_free(&a);
        fs_free(&b);
    }
    /* (2) BREAK above meshes, (3) a zero scale axis above meshes, (4) a mirror: the drawn rule (3.5 rule 5) and no NaN */
    fs_init(&s, "sf3break");
    fs_add(&s, "a.sa1mdl", &fb);
    st = sa1_skin_check(g_ctx, &s.d, rep);
    CHECK(st == SA1_OK && brk_node >= 0 && brk_under >= 2u && rep->parts == base_parts - brk_under, "SF3 BREAK on meshed node %d with %u meshed nodes under it: %u parts "
          "of %u (its own drawn, none under it)", (int)brk_node, (unsigned)brk_under, (unsigned)rep->parts, (unsigned)base_parts);
    fs_free(&s);
    fs_init(&s, "sf3zero");
    fs_add(&s, "a.sa1mdl", &fz);
    st = sa1_skin_check(g_ctx, &s.d, rep);
    CHECK(st == SA1_OK && zero_node >= 0 && rep->parts == base_parts - zero_under, "SF3 scale (0, 1, 1) on meshed node %d: %u parts of %u (it and the %u meshed nodes "
          "under it left out)", (int)zero_node, (unsigned)rep->parts, (unsigned)base_parts, (unsigned)(zero_under - 1u));
    fs_free(&s);
    nf = 0;
    mx = 0.0;
    bad = 0;
    st = wear_stats(&fm, "sf3mirror", 120, &nf, &mx, &bad, &plo, &phi) == 0 ? SA1_OK : SA1_ERR_INVALID_ARGUMENT;
    CHECK(st == SA1_OK && mirror_node >= 0 && nf == 0u && bad == 0u && plo == base_parts && phi == base_parts, "SF3 scale (-1, 1, 1) on meshed node %d worn 120 pairs "
          "and their 60 Hz frames: %u parts each pair, 0 non-finite (%u), the largest coordinate %.1f, none left out (%u)", (int)mirror_node, (unsigned)phi, (unsigned)nf,
          mx, (unsigned)bad);
    mb_file_free(&fm);
    /* (5) F17: every node scaled 10 */
    fs_init(&s, "sf3ten");
    fs_add(&s, "a.sa1mdl", &f10);
    g_log_want = "10,000 are read";
    g_log_hits = 0;
    g_quiet = 1;
    st = sa1_skin_check(g_ctx, &s.d, rep);
    g_quiet = 0;
    CHECK(st != SA1_OK && rep->fault == SA1_SKIN_FAULT_FILES && rep->file[0].role == SA1_SKIN_ROLE_REFUSED && g_log_hits > 0, "SF3 [RS2.12] F17 every node scaled 10 "
          "(Sonic's deepest chain %u levels): refused (%s, fault %u), F17's line logged %d time(s)", (unsigned)g_depth_max, sa1_status_string(st), (unsigned)rep->fault,
          g_log_hits);
    g_log_want = NULL;
    fs_free(&s);
    /* (6) the NaN switch: a NaN put into the first posed point of one part: that part left out of each pair, no fault, nothing non-finite drawn */
    {
        fskin a;
        sa1_character_id ia = 0;
        uint32_t aa = 0, nfa = 0, with = 0, without = 0, drawn_on = 0, drawn_off = 0;
        double ma = 0.0;
        int p;
        fs_init(&a, "sf3nan");
        {
            mb_file x = mf_copy(&g_body), y = mf_copy(&g_ball);
            fs_add(&a, "a.sa1mdl", &x);
            fs_add(&a, "b.sa1mdl", &y);
        }
        g_log_want = "is not finite or reaches past 1e6 units";
        g_log_hits = 0;
        if (create(&a.d, &ia) == SA1_OK) {
            sa1_character_skin_archive(g_ctx, ia, &aa);
            for (p = 0; p < 120; p++) {
                float sy;
                uint32_t bt = script(p + 150, &sy, ia);
                const sa1_render *r = NULL;
                sk_fchar *fc = sa1k_test_fchar(skin_of(ia));
                sa1_skin_frame_info fi;
                if (fc != NULL) {
                    fc->test_nan_part = (p >= 20 && p < 80) ? 1u : 0u;
                }
                g_quiet = 1;
                tick(ia, sy, bt);
                sa1_character_render(g_ctx, ia, 1.0f, &r);
                skin_stat(r, aa, &nfa, &ma, NULL);
                sa1_character_render(g_ctx, ia, 0.5f, &r);
                skin_stat(r, aa, &nfa, &ma, NULL);
                g_quiet = 0;
                memset(&fi, 0, sizeof fi);
                fi.struct_size = sizeof fi;
                if (sa1_character_skin_frame(g_ctx, ia, &fi) == SA1_OK && fi.parts != 0u) {
                    if (p >= 21 && p < 80) {
                        drawn_on++;
                        with += fi.parts == base_parts - 1u;
                    } else if (p >= 81) {
                        drawn_off++;
                        without += fi.parts == base_parts;
                    }
                }
            }
            CHECK(drawn_on > 20u && with == drawn_on && drawn_off > 20u && without == drawn_off && nfa == 0u && g_log_hits == 1,
                  "SF3 [RS2.12] the test switch puts a NaN into part 0's first posed point: %u parts in each of %u drawn pairs (%u), all %u again once it is off (%u of %u), "
                  "0 non-finite drawn (%u), no fault, the left-out line once (%d)", (unsigned)(base_parts - 1u), (unsigned)drawn_on, (unsigned)with, (unsigned)base_parts,
                  (unsigned)without, (unsigned)drawn_off, (unsigned)nfa, g_log_hits);
        } else {
            CHECK(0, "SF3 the NaN world: %s", sa1_last_error(g_ctx));
        }
        g_log_want = NULL;
        sa1_character_destroy(g_ctx, ia);
        sa1_skin_release(g_ctx, a.id);
        fs_free(&a);
    }
    /* (7) RS2.12, the posed points: a scale chain whose rest cancels passes the check; its pose is left out, nothing non-finite or past 1e6 units drawn */
    fs_init(&s, "sf3cancel");
    {
        mb_file x = mf_copy(&fc_);
        fs_add(&s, "a.sa1mdl", &x);
    }
    st = sa1_skin_check(g_ctx, &s.d, rep);
    fs_free(&s);
    nf = 0;
    mx = 0.0;
    bad = 0;
    g_log_want = "is not finite or reaches past 1e6 units";
    g_log_hits = 0;
    g_quiet = 1;
    {
        int ok = st == SA1_OK && rep->fault == SA1_SKIN_FAULT_NONE && wear_stats(&fc_, "sf3cancelw", 90, &nf, &mx, &bad, &plo, &phi) == 0;
        g_quiet = 0;
        CHECK(ok && cancel_node >= 0 && cancel_levels == 6u && nf == 0u && mx < 4.0e6 && bad > 0u && g_log_hits == 1, "SF3 [RS2.12] (1000, 0.001, 1) turned 90 degrees on "
              "the 6 levels above leaf %d, offsets 0: the check passes (%s, %u parts), worn 90 pairs and their 60 Hz frames: 0 non-finite (%u), the largest "
              "coordinate %.3g host units (1e6 units = 4e6 here), %u parts left out over the run, %u to %u parts a pair, the line once (%d)", (int)cancel_node,
              sa1_status_string(st), (unsigned)rep->parts, (unsigned)nf, mx, (unsigned)bad, (unsigned)plo, (unsigned)phi, g_log_hits);
    }
    g_log_want = NULL;
    mb_file_free(&fc_);
    hmix(&base_parts, sizeof base_parts);
    free(rep);
}

/* ---- SF11 at RS2.7's caps (r1b-fix-lib): a body of about 32,768 drawn points, 64 of them in each 0.02-unit cell of the torso, worn at 60 Hz ---------------- */
static uint32_t g_caps_points;

static void ed_caps(gm *m, int arg)
{
    int32_t md = m->fig.num_nodes > 10u ? m->nodes[10].model : -1;
    uint32_t i, others = 0, orig, target, clusters, np, k, c;
    float *pts, *nrm;
    (void)arg;
    if (md < 0) {
        return;
    }
    for (i = 0; i < m->fig.num_nodes; i++) {
        if (i != 10u && m->nodes[i].model >= 0) {
            others += m->models[m->nodes[i].model].num_points;
        }
    }
    orig = m->models[md].num_points;
    target = SA1_SKIN_DRAWN_POINTS_MAX - others;
    clusters = (target - orig) / 64u;
    np = orig + 64u * clusters;
    pts = (float *)gm_alloc(m, 12u * np);
    nrm = (float *)gm_alloc(m, 12u * np);
    memcpy(pts, m->models[md].points, 12u * orig);
    if (m->models[md].normals != NULL) {
        memcpy(nrm, m->models[md].normals, 12u * orig);
    }
    for (c = 0; c < clusters; c++) {
        double bx = -0.6 + 0.1 * (double)(c % 13u) + 0.007, by = -0.6 + 0.1 * (double)((c / 13u) % 13u) + 0.007, bz = -0.6 + 0.1 * (double)(c / 169u) + 0.007;
        for (k = 0; k < 64u; k++) {
            uint32_t v = orig + 64u * c + k;
            pts[3u * v] = (float)(bx + 0.0002 * (double)(k % 4u));
            pts[3u * v + 1u] = (float)(by + 0.0002 * (double)((k / 4u) % 4u));
            pts[3u * v + 2u] = (float)(bz + 0.0002 * (double)(k / 16u));
            nrm[3u * v] = 0.0f;
            nrm[3u * v + 1u] = 1.0f;
            nrm[3u * v + 2u] = 0.0f;
        }
    }
    m->models[md].points = pts;
    if (m->models[md].normals != NULL) {
        m->models[md].normals = nrm;
    }
    m->models[md].num_points = np;
    g_caps_points = others + np;
}

static int cmp_dbl(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

static void test_sf11_caps(void)
{
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    sa1_skin_report *rep = (sa1_skin_report *)calloc(1, sizeof *rep);
    static double t60[1200];
    fskin s;
    mb_file fcap;
    sa1_character_id id = 0;
    uint32_t arch = 0, nf = 0, n60 = 0;
    double mx = 0.0, sum = 0.0, p95, worst;
    int p;
    sa1_status st;
    printf("SF11 (r1b-fix-lib) RS2.7's caps worn at 60 Hz\n");
    rep->struct_size = sizeof *rep;
    if (build_edit(cs->main_object_addr, NULL, ed_caps, 0, &fcap) != 0) {
        CHECK(0, "SF11 the file at the caps");
        free(rep);
        return;
    }
    fs_init(&s, "sf11caps");
    fs_add(&s, "a.sa1mdl", &fcap);
    {
        mb_file b = mf_copy(&g_ball);
        fs_add(&s, "b.sa1mdl", &b);
    }
    g_quiet = 1;
    st = sa1_skin_check(g_ctx, &s.d, rep);
    g_quiet = 0;
    CHECK(st == SA1_OK && rep->points <= SA1_SKIN_DRAWN_POINTS_MAX && rep->points + 64u > SA1_SKIN_DRAWN_POINTS_MAX && rep->cell_points == SA1_SKIN_CELL_POINTS_MAX &&
          rep->parts == 28u, "SF11 [RS2.7] a body at the caps is taken: %s, %u drawn points (%u built; the cap %u), the most in one 0.02-unit cell %u (the cap %u), %u parts",
          sa1_status_string(st), (unsigned)rep->points, (unsigned)g_caps_points, (unsigned)SA1_SKIN_DRAWN_POINTS_MAX, (unsigned)rep->cell_points,
          (unsigned)SA1_SKIN_CELL_POINTS_MAX, (unsigned)rep->parts);
    g_quiet = 1;
    if (st != SA1_OK || create(&s.d, &id) != SA1_OK) {
        g_quiet = 0;
        CHECK(0, "SF11 the world at the caps: %s", sa1_last_error(g_ctx));
        fs_free(&s);
        free(rep);
        return;
    }
    sa1_character_skin_archive(g_ctx, id, &arch);
    for (p = 0; p < 300; p++) {
        float sy;
        uint32_t bt = script(p + 140, &sy, id);
        const sa1_render *r = NULL;
        int sub;
        tick(id, sy, bt);
        sa1_character_render(g_ctx, id, 1.0f, &r);
        skin_stat(r, arch, &nf, &mx, NULL);
        for (sub = 1; sub < 4; sub++) {
            double t0 = now_ms();
            sa1_character_render(g_ctx, id, 0.25f * (float)sub, &r);
            if (p >= 100 && n60 < 1200u) {
                t60[n60] = now_ms() - t0;
                sum += t60[n60++];
            }
            skin_stat(r, arch, &nf, &mx, NULL);
        }
    }
    g_quiet = 0;
    qsort(t60, n60, sizeof t60[0], cmp_dbl);
    p95 = n60 ? t60[(n60 * 95u) / 100u] : 0.0;
    worst = n60 ? t60[n60 - 1u] : 0.0;
    if (sizeof(void *) == 8u) {
        CHECK(n60 >= 500u && nf == 0u && sum / (double)n60 < 2.0, "SF11 [RS2.7] the body at the caps worn 300 pairs, its 60 Hz frames timed (the last 200 pairs): mean %.3f ms "
              "a frame (gate 2 ms on x64), 95th percentile %.3f, the slowest %.3f (UNVERIFIED on a quiet machine: other builds share this one), 0 non-finite (%u)",
              n60 ? sum / (double)n60 : 0.0, p95, worst, (unsigned)nf);
    } else {
        CHECK(n60 >= 500u && nf == 0u, "SF11 [RS2.7] the body at the caps worn 300 pairs at 60 Hz: 0 non-finite (%u); x86: mean %.3f ms, 95th percentile %.3f, the slowest "
              "%.3f (the 2 ms line is x64's)", (unsigned)nf, n60 ? sum / (double)n60 : 0.0, p95, worst);
    }
    sa1_character_destroy(g_ctx, id);
    sa1_skin_release(g_ctx, s.id);
    fs_free(&s);
    free(rep);
}

/* ---- r1b-fix-lib: a role the host names (3.4: taken only when the file passes that role's measure), the host's scale on the BALL, the HEAD file's shells in the
   game's aura passes, the shells' bytes of a file skin ------------------------------------------------------------------------------------------------------ */
static void ed_nohead(gm *m, int arg)
{
    (void)arg;
    if (m->fig.num_nodes > 22u) {
        m->nodes[22].model = -1;
    }
}

static uint32_t glow_tris(const sa1_render *r)
{
    uint32_t i, n = 0;
    for (i = 0; r != NULL && r->draws != NULL && i < r->num_draws; i++) {
        const sa1_draw *d = &r->draws[i];
        if (d->prim == SA1_PRIM_TRIANGLES && d->archive < 0 && d->source == SA1_SOURCE_MODEL && d->material == 0x26182400u) {
            n += d->count;
        }
    }
    return n;
}

static int skin_bounds(const sa1_render *r, uint32_t arch, double lo[3], double hi[3])
{
    uint32_t i, k, n = 0;
    for (k = 0; k < 3u; k++) {
        lo[k] = 1e30;
        hi[k] = -1e30;
    }
    for (i = 0; r != NULL && r->draws != NULL && i < r->num_draws; i++) {
        const sa1_draw *d = &r->draws[i];
        if (d->prim != SA1_PRIM_TRIANGLES || d->archive != (int32_t)arch) {
            continue;
        }
        for (k = 0; k < 9u * d->count; k++) {
            double v = (double)r->positions[9u * d->first + k];
            lo[k % 3u] = v < lo[k % 3u] ? v : lo[k % 3u];
            hi[k % 3u] = v > hi[k % 3u] ? v : hi[k % 3u];
            n++;
        }
    }
    return n != 0u;
}

static void test_fix_lows(void)
{
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    sa1_skin_report *rep = (sa1_skin_report *)calloc(1, sizeof *rep);
    fskin s;
    mb_kit cube;
    mb_file fcube, fcube2, fnh, fhead;
    sa1_status st;
    int p;
    printf("r1b-fix-lib: a role the host names, the BALL at the host's scale, the HEAD file's shells, the shells' bytes\n");
    rep->struct_size = sizeof *rep;
    if (mb_kit_cube(&cube, 3) != 0 || mb_build(&cube.fig, &fcube) != 0 || mb_build(&cube.fig, &fcube2) != 0 ||
        build_edit(cs->main_object_addr, NULL, ed_nohead, 0, &fnh) != 0 || build_edit(cs->main_object_addr, NULL, ed_head_file, 0, &fhead) != 0) {
        CHECK(0, "r1b-fix-lib the built files");
        free(rep);
        return;
    }
    /* (1) named roles: a ball named BODY, a cube named RING, a cube named a pickup: none passes, each told by measure with its line */
    fs_init(&s, "fxroles1");
    {
        mb_file a = mf_copy(&g_body), b = mf_copy(&g_ball);
        fs_add(&s, "a.sa1mdl", &a);
        fs_add(&s, "b.sa1mdl", &b);
        fs_add(&s, "c.sa1mdl", &fcube);
        fs_add(&s, "d.sa1mdl", &fcube2);
        s.files[1].role = SA1_SKIN_ROLE_BODY;
        s.files[2].role = SA1_SKIN_ROLE_RING;
        s.files[3].role = SA1_SKIN_ROLE_PICKUP_RING;
    }
    g_log_want = "but it is not one: told by measure";
    g_log_hits = 0;
    st = sa1_skin_check(g_ctx, &s.d, rep);
    CHECK(st == SA1_OK && rep->file[0].role == SA1_SKIN_ROLE_BODY && rep->file[1].role == SA1_SKIN_ROLE_BALL && rep->file[2].role == SA1_SKIN_ROLE_OTHER &&
          rep->file[3].role == SA1_SKIN_ROLE_OTHER && g_log_hits == 3, "3.4 a role the host names is taken only when the file passes its measure: a ball named BODY stays "
          "BALL, a cube named RING and one named a ring pickup (never told in beta 1b) stay OTHER: roles %u %u %u %u, the line %d times of 3", (unsigned)rep->file[0].role,
          (unsigned)rep->file[1].role, (unsigned)rep->file[2].role, (unsigned)rep->file[3].role, g_log_hits);
    g_log_want = NULL;
    fs_free(&s);
    /* the ball named OTHER: taken (OTHER is listed, never drawn); the body named HEAD: not one mesh, stays BODY */
    fs_init(&s, "fxroles2");
    {
        mb_file a = mf_copy(&g_body), b = mf_copy(&g_ball);
        fs_add(&s, "a.sa1mdl", &a);
        fs_add(&s, "b.sa1mdl", &b);
        s.files[0].role = SA1_SKIN_ROLE_HEAD;
        s.files[1].role = SA1_SKIN_ROLE_OTHER;
    }
    g_quiet = 1;
    st = sa1_skin_check(g_ctx, &s.d, rep);
    g_quiet = 0;
    CHECK(st == SA1_OK && rep->file[0].role == SA1_SKIN_ROLE_BODY && rep->file[1].role == SA1_SKIN_ROLE_OTHER && rep->file[1].told == SA1_SKIN_TOLD_HOST &&
          (rep->roles_drawn & (1u << SA1_SKIN_ROLE_BALL)) == 0u, "3.4 the ball named OTHER is taken (told %u, not drawn: drawn %X); the body named HEAD stays BODY (%u)",
          (unsigned)rep->file[1].told, (unsigned)rep->roles_drawn, (unsigned)rep->file[0].role);
    fs_free(&s);
    /* (2) the BALL at the host's scale: scale 2 against 1 in two worlds in lockstep, the ball pairs' bounds twice as large about the ball's root */
    {
        fskin a, b;
        sa1_character_id ia = 0, ib = 0;
        uint32_t aa = 0, ab = 0, pairs = 0;
        double worst = 0.0;
        fs_init(&a, "fxscale1");
        fs_init(&b, "fxscale2");
        {
            mb_file x = mf_copy(&g_body), y = mf_copy(&g_ball), z = mf_copy(&g_body), w = mf_copy(&g_ball);
            fs_add(&a, "a.sa1mdl", &x);
            fs_add(&a, "b.sa1mdl", &y);
            fs_add(&b, "a.sa1mdl", &z);
            fs_add(&b, "b.sa1mdl", &w);
        }
        b.d.scale = 2.0f;
        if (create(&a.d, &ia) == SA1_OK && create(&b.d, &ib) == SA1_OK) {
            sa1_character_skin_archive(g_ctx, ia, &aa);
            sa1_character_skin_archive(g_ctx, ib, &ab);
            for (p = 0; p < 200; p++) {
                float sy;
                uint32_t bt = script(p + 400, &sy, ia);
                const sa1_render *r = NULL;
                sa1_skin_frame_info fa, fb;
                double la[3], ha[3], lb[3], hb[3];
                int oka, okb, k;
                script(p + 400, &sy, ib);
                tick(ia, sy, bt);
                tick(ib, sy, bt);
                sa1_character_render(g_ctx, ia, 1.0f, &r);
                oka = skin_bounds(r, aa, la, ha);
                sa1_character_render(g_ctx, ib, 1.0f, &r);
                okb = skin_bounds(r, ab, lb, hb);
                memset(&fa, 0, sizeof fa);
                memset(&fb, 0, sizeof fb);
                fa.struct_size = fb.struct_size = sizeof fa;
                if (oka && okb && sa1_character_skin_frame(g_ctx, ia, &fa) == SA1_OK && sa1_character_skin_frame(g_ctx, ib, &fb) == SA1_OK && fa.ball && fb.ball &&
                    fa.parts == 0u && fb.parts == 0u) {
                    pairs++;
                    for (k = 0; k < 3; k++) {
                        double e = fabs((hb[k] - lb[k]) / (ha[k] - la[k]) - 2.0);
                        worst = e > worst ? e : worst;
                    }
                }
            }
            CHECK(pairs > 20u && worst < 1e-3, "the BALL at the host's scale 2: %u ball pairs, each axis of its bounds twice scale 1's within %.6f (gate 0.001)", (unsigned)pairs,
                  worst);
        } else {
            CHECK(0, "the scale worlds: %s", sa1_last_error(g_ctx));
        }
        sa1_character_destroy(g_ctx, ia);
        sa1_character_destroy(g_ctx, ib);
        sa1_skin_release(g_ctx, a.id);
        sa1_skin_release(g_ctx, b.id);
        fs_free(&a);
        fs_free(&b);
    }
    /* (3) the HEAD file's shells: a body without a head mesh and the head as its own file glows as the whole body does; (4) the shells' bytes */
    {
        fskin a, b;
        sa1_character_id ia = 0, ib = 0;
        uint32_t ga = 0, gb = 0, passes = 0, bytes = 0, sum = 0, t;
        fs_init(&a, "fxhead0");
        fs_init(&b, "fxhead1");
        {
            mb_file x = mf_copy(&g_body), y = mf_copy(&g_ball), w = mf_copy(&g_ball);
            fs_add(&a, "a.sa1mdl", &x);
            fs_add(&a, "b.sa1mdl", &y);
            fs_add(&b, "a.sa1mdl", &fnh);
            fs_add(&b, "b.sa1mdl", &w);
            fs_add(&b, "c.sa1mdl", &fhead);
        }
        if (create(&a.d, &ia) == SA1_OK && create(&b.d, &ib) == SA1_OK) {
            const sk_file *ff = sa1k_test_file(skin_of(ia));
            sa1_character_set_option(g_ctx, ia, SA1_COPT_SKIN_ANIM, (int32_t)SA1_SKIN_ANIM_GLOW);
            sa1_character_set_option(g_ctx, ib, SA1_COPT_SKIN_ANIM, (int32_t)SA1_SKIN_ANIM_GLOW);
            flags_on(ia);
            flags_on(ib);
            for (p = 0; p < 200; p++) {
                const sa1_render *r = NULL;
                uint32_t bt = (p >= 30 && p < 170) ? SA1_BUTTON_ACTION : 0u, x, y;
                tick(ia, 0.0f, bt);
                tick(ib, 0.0f, bt);
                sa1_character_render(g_ctx, ia, 1.0f, &r);
                x = glow_tris(r);
                sa1_character_render(g_ctx, ib, 1.0f, &r);
                y = glow_tris(r);
                ga += x;
                gb += y;
                passes += x != 0u;
            }
            bytes = sa1k_test_glow_bytes(skin_of(ia));
            for (t = 0; ff != NULL && t < SK_TREES; t++) {
                sum += ff->have_tree[t] ? ff->tree[t].glow_bytes : 0u;
            }
            CHECK(passes > 0u && ga > 0u && ga == gb, "D6 the HEAD file's shells: a body without a head mesh plus the head as its own file glows as the whole body does: %u "
                  "and %u shell triangles over %u charged pairs", (unsigned)ga, (unsigned)gb, (unsigned)passes);
            CHECK(bytes != 0u && bytes == sum, "sa1k_test_glow_bytes of a file skin: its trees' shells, %u bytes (the trees: %u)", (unsigned)bytes, (unsigned)sum);
        } else {
            CHECK(0, "the head worlds: %s", sa1_last_error(g_ctx));
        }
        sa1_character_destroy(g_ctx, ia);
        sa1_character_destroy(g_ctx, ib);
        sa1_skin_release(g_ctx, a.id);
        sa1_skin_release(g_ctx, b.id);
        fs_free(&a);
        fs_free(&b);
    }
    mb_kit_free(&cube);
    free(rep);
}

/* ---- SF17 (1.0.0-beta2, lane b2-1c-lib; build/research/plan100b2/1c/section.md 4.1 step 5, D-1c-5): a skin whose files hold every role keeps exactly the extra
 * trees (the Super body, the Super ball, the aura, the ring, both shoes, the head), in the slot's window after the beta 1b trees, whose addresses do not move; and the
 * draws of its BODY in a plain world (no Super pair, no upgrade shown, no charge, no quills bit) are byte for byte those of the same skin with its extras dropped. A
 * draw's texture is hashed by its picture's name (s<set>n<number>): the pieces' pictures count as used when the skin's word lets them be drawn (skins2-tex), which
 * may move archive positions, never what a part shows. Every file is Sonic's own (the disc in memory) or an edit of it ---- */
static uint32_t sf17_render(uint32_t h, const sa1_render *r, uint32_t arch)
{
    uint32_t i;
    if (r == NULL) {
        return sgf_u32(h, 0xA5A5A5A5u);
    }
    h = sgf_u32(h, r->num_triangles);
    h = sgf_bytes(h, r->position, sizeof r->position);
    if (r->num_triangles) {
        if (r->positions) {
            h = sgf_bytes(h, r->positions, 36u * r->num_triangles);
        }
        if (r->normals) {
            h = sgf_bytes(h, r->normals, 36u * r->num_triangles);
        }
        if (r->uvs) {
            h = sgf_bytes(h, r->uvs, 24u * r->num_triangles);
        }
        if (r->colors) {
            h = sgf_bytes(h, r->colors, 12u * r->num_triangles);
        }
    }
    h = sgf_u32(h, r->num_draws);
    for (i = 0; i < r->num_draws && r->draws != NULL; i++) {
        const sa1_draw *d = &r->draws[i];
        h = sgf_u32(h, d->prim);
        h = sgf_u32(h, d->first);
        h = sgf_u32(h, d->count);
        if (d->archive >= 0 && (uint32_t)d->archive == arch && d->texture >= 0) {
            sa1_texture_info ti;
            memset(&ti, 0, sizeof ti);
            ti.struct_size = sizeof ti;
            if (sa1_texture_get(g_ctx, SA1_CHAR_SONIC, arch, (uint32_t)d->texture, &ti) == SA1_OK && ti.name != NULL) {
                h = sgf_bytes(h, ti.name, strlen(ti.name));
            } else {
                h = sgf_u32(h, 0xEEEEEEEEu);
            }
        } else {
            h = sgf_u32(h, (uint32_t)d->archive);
            h = sgf_u32(h, (uint32_t)d->texture);
        }
        h = sgf_u32(h, d->material);
        h = sgf_u32(h, d->flags);
        h = sgf_u32(h, (uint32_t)d->blend_src | ((uint32_t)d->blend_dst << 8) | ((uint32_t)d->source << 16));
        h = sgf_bytes(h, d->diffuse, 4);
    }
    h = sgf_u32(h, r->num_sprites);
    if (r->num_sprites && r->sprites) {
        h = sgf_bytes(h, r->sprites, sizeof r->sprites[0] * r->num_sprites);
    }
    return h;
}

/* one plain-world run: which 0 the first script without the upgrades' flags or rings (no charge, no upgrade shown; 500 pairs), 1 the second script (300) */
static int sf17_run(const sa1_skin_desc *skin, uint32_t anim, int which, uint32_t *h_out, uint32_t *tris, uint32_t *super_pairs)
{
    sa1_character_id id = 0;
    uint32_t h = 2166136261u, arch = 0;
    int p, np = which == 0 ? 500 : 300;
    *tris = *super_pairs = 0;
    if (create(skin, &id) != SA1_OK || id == 0) {
        printf("  SF17 create: %s\n", sa1_last_error(g_ctx));
        return -1;
    }
    sa1_character_set_option(g_ctx, id, SA1_COPT_SKIN_ANIM, (int32_t)anim);
    sa1_character_skin_archive(g_ctx, id, &arch);
    for (p = 0; p < np; p++) {
        float sx = 0.0f, sy;
        uint32_t b;
        int sub;
        sa1_skin_frame_info fi;
        if (which == 0) {
            b = script(p, &sy, id);
            tick(id, sy, b);
        } else {
            b = script2(p, &sx, &sy);
            tick2(id, sx, sy, b);
        }
        memset(&fi, 0, sizeof fi);
        fi.struct_size = sizeof fi;
        if (sa1_character_skin_frame(g_ctx, id, &fi) == SA1_OK && fi.super_pair) {
            (*super_pairs)++;
        }
        for (sub = 0; sub < 2; sub++) {
            const sa1_render *r = NULL;
            sa1_character_render(g_ctx, id, sub ? 0.5f : 0.0f, &r);
            if (p == 0) {
                continue;
            }
            h = sf17_render(h, r, arch);
            *tris += skin_tris_of(r, arch);
        }
    }
    sa1_character_destroy(g_ctx, id);
    *h_out = h;
    return 0;
}

static void test_sf17(void)
{
    const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
    static const char *const names[10] = { "models/a_body.sa1mdl", "models/b_ball.sa1mdl", "models/c_curled.sa1mdl", "models/d_superbody.sa1mdl",
                                           "models/e_superball.sa1mdl", "models/f_aura.sa1mdl", "models/g_head.sa1mdl", "models/h_ring.sa1mdl",
                                           "models/i_shoe_r.sa1mdl", "models/j_shoe_l.sa1mdl" };
    static const uint32_t want_role[10] = { SA1_SKIN_ROLE_BODY, SA1_SKIN_ROLE_BALL, SA1_SKIN_ROLE_CURLED, SA1_SKIN_ROLE_SUPER_BODY, SA1_SKIN_ROLE_SUPER_BALL,
                                            SA1_SKIN_ROLE_AURA, SA1_SKIN_ROLE_HEAD, SA1_SKIN_ROLE_RING, SA1_SKIN_ROLE_SHOES, SA1_SKIN_ROLE_SHOES };
    static const int32_t want_xt[10] = { -1, -1, -1, (int32_t)SK_XT_SUPER_BODY, (int32_t)SK_XT_SUPER_BALL, (int32_t)SK_XT_AURA, (int32_t)SK_XT_HEAD,
                                         (int32_t)SK_XT_RING, (int32_t)SK_XT_SHOE_R, (int32_t)SK_XT_SHOE_L };
    static const uint32_t anims[2] = { SGF_ANIM, SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_TRAIL };
    uint32_t want_role_x[10], nkeep = SK_XTREES;
    int32_t want_xt_x[10];
    fskin A, B;
    sa1_skin_report *rep = (sa1_skin_report *)calloc(1, sizeof *rep);
    mb_file f[10], cand;
    const sk_file *fa, *fb;
    uint32_t k, roles_ok = 0, bad_addr = 0, moved = 0, kept = 0;
    int r = 0, sign, found = 0;
    sa1_status st;
    printf("SF17 (1.0.0-beta2) the extra trees kept in the window; the BODY's draws byte for byte those of the skin without them\n");
    memcpy(want_role_x, want_role, sizeof want_role_x);
    memcpy(want_xt_x, want_xt, sizeof want_xt_x);
    if (!g_have_files || rep == NULL) {
        CHECK(0, "SF17 the files");
        free(rep);
        return;
    }
    memset(f, 0, sizeof f);
    f[0] = mf_copy(&g_body);
    f[1] = mf_copy(&g_ball);
    f[2] = mf_copy(&g_curled);
    /* the Super body: the head turned so that it rises more (the sign that makes it the higher, found by the measure) */
    for (sign = 1; sign >= -1 && !found; sign -= 2) {
        fskin t;
        if (build_edit(cs->main_object_addr, NULL, ed_head, sign * 0x1000, &cand) != 0) {
            r = 1;
            break;
        }
        fs_init(&t, "sf17probe");
        t.files[0].role = SA1_SKIN_ROLE_AUTO;
        t.files[0].bytes = f[0].data;
        t.files[0].size = f[0].size;
        t.files[0].name = names[0];
        t.files[1].role = SA1_SKIN_ROLE_AUTO;
        t.files[1].bytes = cand.data;
        t.files[1].size = cand.size;
        t.files[1].name = names[3];
        t.fd.num_files = 2;
        rep->struct_size = sizeof *rep;
        st = sa1_skin_check(g_ctx, &t.d, rep);
        if (st == SA1_OK && rep->file[0].role == SA1_SKIN_ROLE_BODY && rep->file[1].role == SA1_SKIN_ROLE_SUPER_BODY && rep->file[1].told == SA1_SKIN_TOLD_MEASURE) {
            f[3] = cand;
            found = 1;
        } else {
            mb_file_free(&cand);
        }
    }
    r |= !found;
    f[4] = mf_copy(&g_ball);
    r |= build_edit(cs->main_object_addr, NULL, ed_aura, 0, &f[5]);
    r |= build_edit(cs->main_object_addr, NULL, ed_head_file, 0, &f[6]);
    r |= build_edit(0x8C1E12ACu, NULL, NULL, 0, &f[7]);     /* the worn Crystal Ring, the right and the left worn Light Speed Shoe (SonicMain's three links) */
    r |= build_edit(0x8C1E0EB0u, NULL, NULL, 0, &f[8]);
    r |= build_edit(0x8C1E0550u, NULL, NULL, 0, &f[9]);
    if (r) {
        CHECK(0, "SF17 the built files (a Super body told by measure: %d)", found);
        for (k = 0; k < 10u; k++) {
            mb_file_free(&f[k]);
        }
        free(rep);
        return;
    }
    fs_init(&A, "sf17plain");
    fs_init(&B, "sf17every");
    for (k = 0; k < 10u; k++) {
        if (k < 3u) {
            mb_file c = mf_copy(&f[k]);
            fs_add(&A, names[k], &c);
        }
        fs_add(&B, names[k], &f[k]);        /* (B owns the built files) */
    }
    /* the worn ring and shoes are told only when the charset holds the worn objects (sk_base_init, beta 1b's rule): else OTHER, and not kept */
    {
        uint32_t o, worn = 0;
        for (o = 0; o < cs->objects.count; o++) {
            uint32_t a = SA1_VEC(cs->objects, sa1_object)[o].addr & 0x1FFFFFFFu;
            worn += a == (0x8C1E12ACu & 0x1FFFFFFFu) || a == (0x8C1E0EB0u & 0x1FFFFFFFu) || a == (0x8C1E0550u & 0x1FFFFFFFu);
        }
        printf("  info  SF17 the charset holds %u of the 3 worn upgrade objects (the ring and shoes are told by their shapes only then)\n", (unsigned)worn);
        if (worn < 3u) {
            want_role_x[7] = want_role_x[8] = want_role_x[9] = SA1_SKIN_ROLE_OTHER;
            want_xt_x[7] = want_xt_x[8] = want_xt_x[9] = -1;
            nkeep = 4u;
        }
    }
    rep->struct_size = sizeof *rep;
    st = sa1_skin_preload(g_ctx, &A.d, rep);
    CHECK(st == SA1_OK, "SF17 the skin without extras loads: %s", sa1_status_string(st));
    st = sa1_skin_preload(g_ctx, &B.d, rep);
    for (k = 0; k < 10u && k < rep->num_files; k++) {
        roles_ok += rep->file[k].role == want_role_x[k];
    }
    CHECK(st == SA1_OK && roles_ok == 10u, "SF17 every role told: %s, %u of 10 as built (body, ball, curled, Super body by measure, Super ball by order, aura, head, ring, "
          "shoes right and left): %u %u %u %u %u %u %u %u %u %u", sa1_status_string(st), (unsigned)roles_ok, (unsigned)rep->file[0].role, (unsigned)rep->file[1].role,
          (unsigned)rep->file[2].role, (unsigned)rep->file[3].role, (unsigned)rep->file[4].role, (unsigned)rep->file[5].role, (unsigned)rep->file[6].role,
          (unsigned)rep->file[7].role, (unsigned)rep->file[8].role, (unsigned)rep->file[9].role);
    fa = sa1k_test_file_of(g_ctx, A.id);
    fb = sa1k_test_file_of(g_ctx, B.id);
    if (fa == NULL || fb == NULL) {
        CHECK(0, "SF17 both skins loaded");
    } else {
        uint32_t t, i;
        for (t = 0; t < SK_XTREES; t++) {
            kept += fb->have_xtree[t] != 0;
            for (i = 0; fb->have_xtree[t] && i < fb->xtree[t].num_nodes; i++) {
                uint32_t m = fb->xtree[t].nodes[i].model & 0x1FFFFFFFu;
                if (m != 0u && (m < fb->base + fa->block_size || m >= fb->base + fb->block_size)) {
                    bad_addr++;     /* before the beta 1b trees' end, or past the block */
                }
            }
        }
        for (t = 0; t < SK_TREES; t++) {
            if (fa->have_tree[t] != fb->have_tree[t] || fa->tree[t].num_nodes != fb->tree[t].num_nodes) {
                moved++;
                continue;
            }
            for (i = 0; fa->have_tree[t] && i < fa->tree[t].num_nodes; i++) {
                if ((fa->tree[t].nodes[i].model == 0u) != (fb->tree[t].nodes[i].model == 0u) ||
                    (fa->tree[t].nodes[i].model != 0u && fa->tree[t].nodes[i].model - fa->base != fb->tree[t].nodes[i].model - fb->base)) {
                    moved++;
                }
            }
        }
        for (k = 3; k < 10u; k++) {
            if (want_xt_x[k] >= 0 && (!fb->have_xtree[want_xt_x[k]] || fb->xtree[want_xt_x[k]].file != k)) {
                bad_addr++;
            }
        }
        CHECK(kept == nkeep && fb->xtrees_dropped == 0u && fa->have_xtree[0] == 0 && bad_addr == 0u && moved == 0u && fb->block_size <= SK_FILE_WINDOW_SIZE &&
              fb->block_size > fa->block_size,
              "SF17 D-1c-5: %u of %u extra trees kept, each at its own file (shoes by side), every model after the beta 1b trees and inside the window (%u faults); "
              "the beta 1b trees at the same offsets as without them (%u moved); the block %u bytes (%u without the extras; the window %u)", (unsigned)kept,
              (unsigned)nkeep, (unsigned)bad_addr, (unsigned)moved, (unsigned)fb->block_size, (unsigned)fa->block_size, (unsigned)SK_FILE_WINDOW_SIZE);
        CHECK(fb->xtree[SK_XT_SUPER_BODY].st_ok == fb->tree[SK_TREE_BODY].st_ok && fb->xtree[SK_XT_SUPER_BODY].glow != NULL && fb->xtree[SK_XT_AURA].glow != NULL,
              "SF17 the Super body has its own stitch tables (active %d, the body's %d) and glow shells; the aura its shells", fb->xtree[SK_XT_SUPER_BODY].st_ok,
              fb->tree[SK_TREE_BODY].st_ok);
        hmix(&kept, sizeof kept);
    }
    /* the draws, plain world, with every 1c option at its default */
    {
        uint32_t ha, hb, ta, tb, sa, sb, eq = 0, runs = 0, any_super = 0;
        int a, w;
        for (a = 0; a < 2; a++) {
            for (w = 0; w < 2; w++) {
                if (sf17_run(&A.d, anims[a], w, &ha, &ta, &sa) != 0 || sf17_run(&B.d, anims[a], w, &hb, &tb, &sb) != 0) {
                    continue;
                }
                runs++;
                eq += ha == hb && ta == tb && ta > 0u;
                any_super += sa + sb;
                printf("  info  SF17 option %u, script %d: without the extras %08X (%u skin triangles), with them %08X (%u)\n", (unsigned)anims[a], w + 1, (unsigned)ha,
                       (unsigned)ta, (unsigned)hb, (unsigned)tb);
                hmix(&ha, sizeof ha);
            }
        }
        CHECK(runs == 4u && eq == 4u && any_super == 0u,
              "SF17 the BODY's draws in a plain world byte for byte the same with the extras kept: %u of 4 runs equal (two options, two scripts; %u Super pairs)",
              (unsigned)eq, (unsigned)any_super);
    }
    sa1_skin_release(g_ctx, A.id);
    sa1_skin_release(g_ctx, B.id);
    fs_free(&A);
    fs_free(&B);
    free(rep);
}

/* SF17's second part (the owner's answer 52, rounds plan 14.1bu): sa1_skin_file_desc.super_glow_rgb, the skin.ini super_glow, reaches the loaded skin as the colour of
   its glow while Super (sk_file.super_glow_rgb / have_super_glow, which b2-1c-super's Super pair hands its shells); out of 0..1 it is ignored with a line; a host
   whose struct_size stops short of it hands none */
static void test_sf17_glow(void)
{
#if defined(SA1_API_SKIN_SUPER)
    static const char *const ids[4] = { "sf17glow", "sf17glowbad", "sf17glowshort", "sf17glowneg" };
    static const float cols[4][3] = { { 0.25f, 0.5f, 1.0f }, { 2.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 0.0f }, { -0.5f, 0.0f, 0.0f } };
    sa1_skin_report *rep = (sa1_skin_report *)calloc(1, sizeof *rep);
    int ok[4] = { 0, 0, 0, 0 }, k, said = 0, said_neg = 0;
    printf("SF17 the skin.ini super_glow (sa1_skin_file_desc.super_glow_rgb)\n");
    if (!g_have_files || rep == NULL) {
        CHECK(0, "SF17 super_glow: the files");
        free(rep);
        return;
    }
    for (k = 0; k < 4; k++) {
        fskin s;
        const sk_file *f;
        mb_file a = mf_copy(&g_body);
        fs_init(&s, ids[k]);
        fs_add(&s, "models/a_body.sa1mdl", &a);
        memcpy(s.fd.super_glow_rgb, cols[k], sizeof s.fd.super_glow_rgb);
        if (k == 2) {
            s.fd.struct_size = (uint32_t)offsetof(sa1_skin_file_desc, super_glow_rgb);
        }
        g_log_want = "super_glow_rgb is not 0 to 1";
        g_log_hits = 0;
        g_quiet = 1;
        rep->struct_size = sizeof *rep;
        if (sa1_skin_preload(g_ctx, &s.d, rep) == SA1_OK && (f = sa1k_test_file_of(g_ctx, s.id)) != NULL) {
            if (k == 0) {
                ok[k] = f->have_super_glow == 1 && f->super_glow_rgb[0] == 0.25 && f->super_glow_rgb[1] == 0.5 && f->super_glow_rgb[2] == 1.0;
            } else {
                ok[k] = f->have_super_glow == 0 && f->super_glow_rgb[0] == 0.0;
            }
            if (k == 1) {
                said = g_log_hits;
            }
            if (k == 3) {
                said_neg = g_log_hits;
            }
        }
        g_quiet = 0;
        g_log_want = NULL;
        sa1_skin_release(g_ctx, s.id);
        fs_free(&s);
    }
    CHECK(ok[0] && ok[1] && said == 1 && ok[2] && ok[3] && said_neg == 1, "SF17 super_glow: given 0.25 0.5 1.0 reaches the skin (%d); 2.0 is ignored with one "
          "line (%d, %d lines); a struct_size short of it hands none (%d); -0.5 is ignored with one line too (%d, %d lines)", ok[0], ok[1], said, ok[2], ok[3],
          said_neg);
    free(rep);
#else
    printf("SF17 super_glow: this libsa1.h has no SA1_API_SKIN_SUPER yet\n");
#endif
}

int main(int argc, char **argv)
{
    sa1_host h;
    sa1_load_options lo;
    sa1_coords co;
    const char *gdi = argc > 1 ? argv[1] : getenv("SA1_TEST_GDI");
    if (gdi == NULL || !*gdi) {
        printf("usage: skinfile_test GDI\n");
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
    printf("skinfile_test: libsa1 %s, %d-bit\n", sa1_version_string(), (int)(sizeof(void *) * 8));
    if (scene_flat(g_ctx) != 0 || build_sonic_files() != 0) {
        printf("setup failed\n");
        return 1;
    }
    test_sf12();
    test_sf2();
    test_sf1_sp2();
    test_sf6();
    test_sf5();
    test_sf3_sf7_sf11();
    test_sf10();
    test_libk();
    test_sf4();
    test_sf3_rules();
    test_sf11_caps();
    test_fix_lows();
    test_sgold_f();         /* round 1.0.0-beta1b2 (lane jit-plant): S-GOLD-F */
    test_jf();              /* round 1.0.0-beta1b2 (lane jit-plant): JF1-JF3 */
    test_jf4();             /* (b1b2-finish) JF4 */
    test_sf17();            /* 1.0.0-beta2 (lane b2-1c-lib): SF17 */
    test_sf17_glow();       /* ... and the owner's answer 52 */
    printf("DETERMINISM skinfile %08X\n", (unsigned)g_hash);
    printf("\nskinfile_test: %d checks, %d failed\n", g_ok + g_fail, g_fail);
    mb_file_free(&g_body);
    mb_file_free(&g_ball);
    mb_file_free(&g_curled);
    sa1_shutdown(g_ctx);
    return g_fail ? 1 : 0;
}
