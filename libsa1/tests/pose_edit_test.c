/*
 * pose_edit_test.c - the pose edit layer (SA1_API_POSE_EDIT 1, 1.0.0-beta2 lane b2-pose; sadc docs/research/gsa1_100_photo.md 4.14,
 * 6.9, 10 PE1-PE7 with the review's RY.8; gsa1_100_b2.md 4.2; PE8 by the repair fix-b2-pose, PE10 by its second repair).
 *
 *   py -3.12 tests/build_pose_edit.py --run [--target windows|all] [-- --only PE1,PE3,...]      (SA1_TEST_GDI)
 *
 * Game data only from the owner's disc at run time; the file skin of PE3 / PE6 is made from numbers in memory: Sonic's own models read
 * out of a plain world's memory and written as .sa1mdl bytes (tests/mdlfile_build.c), never a mod's.
 *   PE1 off is off: a world whose layer was begun, turned and ended before every 10th pair against an untouched twin fed the same input:
 *       the render output (alpha 0.5), the mesh and the indexed geometry identical in every pair, 600 pairs per body (with no layer the
 *       library's output is the code before this lane's: S-GOLD's skin_test, skinfile_test, skinstitch_test, super_test and the strict
 *       replay gate are the proof, run by build.py / the lane's gate)
 *   PE2 render only: a world posed every pair (turns on 20 nodes, rendered) and ticked 600 pairs against an untouched twin: sa1_state_ex,
 *       its events (sounds and voices included) and its world RAM (the 16 MB arena, byte for byte) identical in every pair
 *   PE3 the start is the picture: sa1_character_pose_begin at 50 moments per body (standing, running, jumping, spinning, Metal Sonic
 *       flying, Mecha Sonic in rows 12 and 13) gives the render at alpha 1, the mesh and the geometry within 0.001 at every point; the
 *       nodes that draw nothing listed per body with how far they sit from their nearest drawn ancestor; a file skin refused; the
 *       photo list's other moments: an emote in its bridge (mid-blend) and playing (six kinds), a cutscene step (Sonic, Knuckles), a
 *       pose file of this layer played as a MOTION step (the CPU pose), Tails flying, a face playing (four kinds)
 *   PE4 turning and mirror: a turn moves the node's models and its descendants' by that rotation about its origin (1e-4 SA1 units),
 *       nothing else but their welds; welded points equal again (types 1-3, a puppet); the mirror pairs are a pairing, the hands and the
 *       feet pair, the unpaired nodes listed; a mirrored turn on the bind pose gives the reflected origins within 0.01 units; on world
 *       characters (six kinds standing, four with a face playing) a turn of the root moves every model the world's copy of the body
 *       holds (the models the game swapped in: a head's morph copy, Tails' bent tails; the face's EV head), the rest listed
 *   PE5 the writer: 2, 60 and 600 frames; the bytes follow photo 6.2 / 6.4 (checked here) and pass sa1_motion_load once b2-p1's parser
 *       is real; the file's keys chained give the edited pose's node origins within 0.01 units (a puppet); Sonic's file size; played on
 *       a world Sonic as b2-p1's MOTION step (the CPU pose), its drawn node origins give the edited pose's within 0.01 units (the nodes
 *       outside listed), and the drawn mesh is measured against the edited render
 *   PE6 the bodies: Metal and Mecha Sonic (live and flown / remapped rows), kind 8, Tails, Eggman, Tikal, a puppet; refusals (a node out
 *       of range, a zero axis, values that are not finite, a file skin) keep nothing
 *   PE7 a fuzz of 20,000 operations on 3 characters: no fault, no growth of memory after the first cycle, no layer after a tick
 *   PE8 (fix-b2-pose) the whole figure turns: a root turn at every 5th pair of the scripted play on every body, plain and with every
 *       upgrade's model shown, moves every triangle of the body's own draws and no effect / shadow / object / fading-copy / board one
 *       (a spin ball turns with the root); at known moments the node each model the body object does not hold rides on (E-102's head
 *       piece 54, his aiming arm 39, the shown Laser Blaster's parts 36 and 37, Amy's Warrior Feather 22, a ball the root); a short
 *       stride of sa1_character_pose_nodes refused with nothing written
 *   PE9 (b2-pose, fourth relaunch) the parts the world's tree holds in a node's place (Sonic's and Tails' upgrade parts, E-102's
 *       shown blaster, the face's EV head in the head's place) and E-102's display pieces (the head piece on 54, the Jet Booster on
 *       30, also at his first drawn pair): each moves with a turn of the node it stands for and of each node above, with no other,
 *       rigidly about the node's origin; a root turn at E-102's first drawn pair moves his whole figure (fix-b2-pose second repair:
 *       a part's points the body's welds move follow the weld's other node: Sonic's ring in node 29's place moves with 33 too)
 *   PE10 (fix-b2-pose, second repair) the parts in a node's place through the writer: E-102 with every upgrade's model shown (the
 *       shown blaster, linked in nodes 36 / 37's places only around the draw) at rest and at pair 24: those nodes at the parts' drawn
 *       origins, a turn of 37, 36 or 34 written and played as a MOTION step puts each part where the edited render had it; Sonic
 *       with every upgrade's model shown: turns of 29, 27 and 33 played, the ring in node 29's place (its welded points too) where
 *       the edited render had it; Amy's shown hammer while she swings it: nodes 35 and 36 at its parts' origins; every allocation of
 *       a begin failed in turn: no layer left, no byte kept, no block freed twice
 */
#include <math.h>
#include <stddef.h>
#include <stdint.h>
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
#include "sa1_face.h"         /* PE4's tree: the kind's EV head */
#include "sa1_pose_edit.h"    /* PE4's tree: sa1pe_view_of, the drawn models of the last pair */

#include "mdlfile_build.c"

#define PI 3.14159265358979323846

static sa1_context *g_ctx;
static int g_fail, g_pass;
static const char *g_only;
static uint32_t g_det = 2166136261u;

#define CHECK(cond, ...)                                                                                                  \
    do {                                                                                                                  \
        if (cond) {                                                                                                       \
            g_pass++;                                                                                                     \
            printf("  ok    ");                                                                                           \
        } else {                                                                                                          \
            g_fail++;                                                                                                     \
            printf("  FAIL  ");                                                                                           \
        }                                                                                                                 \
        printf(__VA_ARGS__);                                                                                              \
        printf("\n");                                                                                                     \
    } while (0)

static uint32_t fnv(uint32_t h, const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    size_t i;
    for (i = 0; i < n; i++) {
        h ^= b[i];
        h *= 16777619u;
    }
    return h;
}

static int want(const char *name)
{
    const char *p;
    size_t n = strlen(name);
    if (g_only == NULL)
        return 1;
    for (p = g_only; *p;) {
        const char *e = strchr(p, ',');
        size_t m = e ? (size_t)(e - p) : strlen(p);
        if (m == n && strncmp(p, name, n) == 0)
            return 1;
        p += m + (e ? 1 : 0);
        if (!e)
            break;
    }
    return 0;
}

/* ---- memory (PE7): live bytes through the host's allocator; PE10: the n-th allocation fails (g_fail_at), and while g_quarantine is
   set a freed block is marked and kept (not returned), so a second free of it is counted, not done ------------------------------- */
static long long g_live, g_allocs, g_count, g_fail_at = -1;
static int g_quarantine;
static uint32_t g_bad_free;
#define PE_MAGIC 0xA110CA7Eu
#define PE_FREED 0xF4EEDF4Eu
#define PE_QMAX 65536u
static void *g_qblk[PE_QMAX];
static uint32_t g_qn;
static void *h_alloc(void *user, size_t n)
{
    size_t *p;
    (void)user;
    g_count++;
    if (g_fail_at >= 0 && g_count == g_fail_at)
        return NULL;
    p = (size_t *)malloc(n + 16u);
    if (!p)
        return NULL;
    p[0] = n;
    p[1] = (size_t)PE_MAGIC;
    g_live += (long long)n;
    g_allocs++;
    return (uint8_t *)p + 16;
}
static void h_free(void *user, void *ptr)
{
    size_t *p;
    (void)user;
    if (!ptr)
        return;
    p = (size_t *)(void *)((uint8_t *)ptr - 16);
    if (p[1] != (size_t)PE_MAGIC) {
        g_bad_free++;
        return;
    }
    p[1] = (size_t)PE_FREED;
    g_live -= (long long)p[0];
    if (g_quarantine && g_qn < PE_QMAX) {
        g_qblk[g_qn++] = p;
        return;
    }
    free(p);
}
static void pe_quarantine_release(void)
{
    uint32_t i;
    for (i = 0; i < g_qn; i++)
        free(g_qblk[i]);
    g_qn = 0;
}

static int g_quiet;
static uint32_t g_log_begin, g_log_flown;
static char g_log_last[512];       /* the last "posing began" line (PE4's tree prints it) */
static void log_cb(void *user, int32_t level, const char *msg)
{
    (void)user;
    if (strncmp(msg, "pose edits: ", 12) == 0) {
        if (strstr(msg, "posing began")) {
            g_log_begin++;
            snprintf(g_log_last, sizeof g_log_last, "%s", msg);
        }
        if (strstr(msg, "flown row"))
            g_log_flown++;
        return;
    }
    if (!g_quiet && level >= SA1_LOG_WARN)
        printf("    [libsa1] %s\n", msg);
}

/* ---- the scene ----------------------------------------------------------------------------------------------------------------- */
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

static int scene_flat(void)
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
    st = sa1_collision_set_static(g_ctx, t, n);
    free(t);
    if (SA1_FAILED(st)) {
        printf("  set_static: %s: %s\n", sa1_status_string(st), sa1_last_error(g_ctx));
        return -1;
    }
    return 0;
}

/* ---- the two disc skins, as tests/skin_test.c gives them (numbers only; the bytes are read from the disc at run time) ------------------ */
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
/* ---- a file skin made from numbers: Sonic's own body read out of a plain world's memory, written as a .sa1mdl in memory (the method
 *      of tests/skinfile_test.c's gm_build; nothing leaves the process) ------------------------------------------------------------- */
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
} gm;
static void *gm_alloc(gm *m, size_t n)
{
    void *p = calloc(1, n ? n : 1);
    if (m->na < 8192u)
        m->allocs[m->na++] = p;
    return p;
}
static void gm_free(gm *m)
{
    uint32_t i;
    for (i = 0; i < m->na; i++)
        free(m->allocs[i]);
    m->na = 0;
}
static int32_t gm_model(gm *m, const gw *g, uint32_t addr)
{
    uint32_t i, np, nms, nmat, pts, nrm, msa, mta, k;
    mb_model *md;
    mb_meshset *ms;
    mb_material *mt;
    for (i = 0; i < m->fig.num_models; i++)
        if (m->maddr[i] == addr)
            return (int32_t)i;
    if (m->fig.num_models >= 256u)
        return -1;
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
    for (k = 0; k < 3u * np; k++)
        ((float *)(uintptr_t)md->points)[k] = gwf(g, pts + 4u * k);
    if (nrm != 0u) {
        md->normals = (float *)gm_alloc(m, 12u * np);
        for (k = 0; k < 3u * np; k++)
            ((float *)(uintptr_t)md->normals)[k] = gwf(g, nrm + 4u * k);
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
            for (j = 0; j < corners; j++)
                idx[j] = gw16(g, list + 2u * j);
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
                uint16_t h = gw16(g, pos), cn = (uint16_t)(h & 0x3FFFu), r;
                pos += 2u;
                for (r = 0; r < cn; r++) {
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
            for (j = 0; j < 2u * corners; j++)
                u[j] = (int16_t)gw16(g, uv + 2u * j);
            ms[k].uv = u;
        }
        if (vc != 0u) {
            uint32_t *cc = (uint32_t *)gm_alloc(m, 4u * corners);
            for (j = 0; j < corners; j++)
                cc[j] = gw32(g, vc + 4u * j);
            ms[k].vcolor = cc;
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
        if (parent < 0)
            break;
    }
}
static int gm_build(const gw *g, uint32_t addr, mb_file *out)
{
    gm *m = (gm *)calloc(1, sizeof *m);
    int r;
    if (m == NULL)
        return -1;
    m->fig.version = 3;
    m->fig.nodes = m->nodes;
    m->fig.models = m->models;
    gm_walk(m, g, addr, -1, 0);
    r = mb_build(&m->fig, out);
    gm_free(m);
    free(m);
    return r;
}
static sa1_skin_desc g_fskin;
static sa1_skin_file_desc g_ffd;
static sa1_skin_file g_ffiles[1];
static mb_file g_fbody;
static int g_have_fskin;

/* ---- characters ---------------------------------------------------------------------------------------------------------------- */
typedef struct body {
    const char *name;
    int32_t kind;
    uint32_t flags, super_flags;
    const sa1_skin_desc *skin;
    int32_t anim;                   /* SA1_COPT_SKIN_ANIM after the create (-1: the library's default) */
} body;
enum { B_SONIC, B_TAILS, B_KNUCKLES, B_AMY, B_GAMMA, B_BIG, B_SUPER, B_EGGMAN, B_TIKAL, B_METAL, B_MECHA, B_GENERAL, B_MECHA_PLANT, B_MECHA_NOPLANT,
       NBODY };
/* G-SA1's Mecha Sonic options (tests/skin_test.c JS1: 25613 with the plant D9; 25629 = the same with SA1_SKIN_ANIM_NO_PLANT) */
#define MECHA_ANIM_GSA1    25613
#define MECHA_ANIM_NOPLANT (25613 | SA1_SKIN_ANIM_NO_PLANT)
static body g_bodies[NBODY] = {
    { "Sonic", SA1_CHAR_SONIC, 0, 0, NULL, -1 },
    { "Tails", SA1_CHAR_TAILS, 0, 0, NULL, -1 },
    { "Knuckles", SA1_CHAR_KNUCKLES, 0, 0, NULL, -1 },
    { "Amy", SA1_CHAR_AMY, 0, 0, NULL, -1 },
    { "E-102", SA1_CHAR_GAMMA, 0, 0, NULL, -1 },
    { "Big", SA1_CHAR_BIG, 0, 0, NULL, -1 },
    { "Super Sonic (8)", SA1_CHAR_SUPER_SONIC, 0, 0, NULL, -1 },
    { "Eggman", SA1_CHAR_EGGMAN, 0, 0, NULL, -1 },
    { "Tikal", SA1_CHAR_TIKAL, 0, 0, NULL, -1 },
    { "Metal Sonic", SA1_CHAR_SONIC, SA1_CREATE_SKIN, 0, &g_metal, -1 },
    { "Mecha Sonic", SA1_CHAR_SONIC, SA1_CREATE_SKIN, 0, &g_mecha, -1 },
    { "General Super", SA1_CHAR_SONIC, SA1_CREATE_SUPER_CAPABLE | SA1_CREATE_SUPER,
      SA1_SUPER_GENERAL | SA1_SUPER_START | SA1_SUPER_NO_DRAIN, NULL, -1 },
    { "Mecha Sonic, the plant on (G-SA1's 25613)", SA1_CHAR_SONIC, SA1_CREATE_SKIN, 0, &g_mecha, MECHA_ANIM_GSA1 },
    { "Mecha Sonic, the plant off (NO_PLANT)", SA1_CHAR_SONIC, SA1_CREATE_SKIN, 0, &g_mecha, MECHA_ANIM_NOPLANT },
};

static sa1_character_id make(const body *b, float x)
{
    sa1_character_desc d;
    sa1_character_id id = 0;
    memset(&d, 0, sizeof d);
    d.struct_size = sizeof d;
    d.kind = b->kind;
    d.flags = SA1_CREATE_WORLD | b->flags;
    d.super_flags = b->super_flags;
    d.position[0] = x;
    d.position[2] = 40.0f;
    d.skin = b->skin;
    if (SA1_FAILED(sa1_character_create_ex(g_ctx, &d, &id))) {
        printf("    create %s: %s\n", b->name, sa1_last_error(g_ctx));
        return 0;
    }
    if (b->anim >= 0 && sa1_character_set_option(g_ctx, id, SA1_COPT_SKIN_ANIM, b->anim) != SA1_OK)
        printf("    %s: SA1_COPT_SKIN_ANIM %d: %s\n", b->name, (int)b->anim, sa1_last_error(g_ctx));
    return id;
}

static sa1_character_id make_puppet(int32_t kind)
{
    sa1_character_desc d;
    sa1_character_id id = 0;
    memset(&d, 0, sizeof d);
    d.struct_size = sizeof d;
    d.kind = kind;
    d.flags = SA1_CREATE_PUPPET;
    if (SA1_FAILED(sa1_character_create_ex(g_ctx, &d, &id))) {
        printf("    create a puppet: %s\n", sa1_last_error(g_ctx));
        return 0;
    }
    return id;
}

/* the scripted input of moment p (of a 600-pair run): stand, walk, run, jump, spin, run again */
static void input_of(int p, sa1_input *in)
{
    memset(in, 0, sizeof *in);
    in->struct_size = sizeof *in;
    if (p < 40) {
        return;
    } else if (p < 120) {
        in->stick_y = 0.4f;
    } else if (p < 260) {
        in->stick_y = 1.0f;
        in->stick_x = (p / 40) % 2 ? 0.3f : -0.3f;
        if (p % 60 == 0)
            in->buttons = SA1_BUTTON_JUMP;
    } else if (p < 330) {
        if (p % 30 < 3)
            in->buttons = SA1_BUTTON_JUMP;
    } else if (p < 400) {
        in->buttons = (p % 40 < 30) ? SA1_BUTTON_ACTION : 0u;
    } else {
        in->stick_y = 1.0f;
        if (p % 50 == 10)
            in->buttons = SA1_BUTTON_JUMP;
    }
}

static sa1_status tick_p(sa1_character_id id, int p)
{
    sa1_input in;
    input_of(p, &in);
    return sa1_character_tick(g_ctx, id, &in, 1.0f / 30.0f, NULL, NULL);
}

/* a render's bytes (not its generation) */
static uint32_t hash_render(const sa1_render *r)
{
    uint32_t h = 2166136261u;
    if (r == NULL)
        return 0;
    h = fnv(h, &r->num_triangles, 4);
    if (r->num_triangles) {
        h = fnv(h, r->positions, 36u * r->num_triangles);
        h = fnv(h, r->normals, 36u * r->num_triangles);
        h = fnv(h, r->uvs, 24u * r->num_triangles);
        h = fnv(h, r->colors, 12u * r->num_triangles);
    }
    h = fnv(h, &r->num_draws, 4);
    if (r->num_draws)
        h = fnv(h, r->draws, sizeof(sa1_draw) * r->num_draws);
    h = fnv(h, &r->num_sprites, 4);
    if (r->num_sprites)
        h = fnv(h, r->sprites, sizeof(sa1_sprite) * r->num_sprites);
    h = fnv(h, &r->num_line_vertices, 4);
    if (r->num_line_vertices)
        h = fnv(h, r->line_vertices, sizeof(sa1_line_vertex) * r->num_line_vertices);
    h = fnv(h, r->position, 12);
    h = fnv(h, &r->yaw, 4);
    return h;
}

static uint32_t hash_geom(const sa1_geometry *g)
{
    uint32_t h = 2166136261u;
    if (g == NULL)
        return 0;
    h = fnv(h, &g->num_vertices, 4);
    if (g->num_vertices && g->positions)
        h = fnv(h, g->positions, 12u * g->num_vertices);
    if (g->num_vertices && g->normals)
        h = fnv(h, g->normals, 12u * g->num_vertices);
    h = fnv(h, &g->num_triangles, 4);
    if (g->num_triangles && g->indices)
        h = fnv(h, g->indices, 12u * g->num_triangles);
    h = fnv(h, &g->num_nodes, 4);
    if (g->num_nodes && g->node_matrices)
        h = fnv(h, g->node_matrices, 48u * g->num_nodes);
    return h;
}

static float g_mpos[9 * 200000];
static uint32_t hash_mesh(sa1_character_id id, float alpha)
{
    sa1_mesh m;
    uint32_t h = 2166136261u;
    memset(&m, 0, sizeof m);
    m.struct_size = sizeof m;
    m.position = g_mpos;
    m.max_triangles = 200000u;
    if (sa1_character_mesh_lerp(g_ctx, id, alpha, &m) != SA1_OK)
        return 1u;
    h = fnv(h, &m.num_triangles, 4);
    return fnv(h, g_mpos, 36u * m.num_triangles);
}

/* a copy of a render's corners */
typedef struct rcopy {
    uint32_t nt;
    float *pos, *nrm;
} rcopy;
static void rc_take(rcopy *c, const sa1_render *r)
{
    c->nt = r->num_triangles;
    c->pos = (float *)realloc(c->pos, 36u * (c->nt + 1u));
    c->nrm = (float *)realloc(c->nrm, 36u * (c->nt + 1u));
    memcpy(c->pos, r->positions, 36u * c->nt);
    memcpy(c->nrm, r->normals, 36u * c->nt);
}
static double rc_maxdiff(const rcopy *c, const sa1_render *r, uint32_t *ndiff)
{
    double m = 0.0;
    uint32_t i, n = 0;
    if (r->num_triangles != c->nt) {
        *ndiff = 0xFFFFFFFFu;
        return 1e30;
    }
    for (i = 0; i < 9u * c->nt; i++) {
        double d = fabs((double)c->pos[i] - (double)r->positions[i]);
        if (d > m)
            m = d;
        if (d > 0.0)
            n++;
    }
    *ndiff = n;
    return m;
}
/* ---- PE1 off is off ------------------------------------------------------------------------------------------------------------ */
static void test_pe1(void)
{
    int b;
    printf("PE1 off is off: a layer begun, turned and ended before every 10th pair against an untouched twin, 600 pairs a body\n");
    for (b = 0; b < NBODY; b++) {
        sa1_character_id A = make(&g_bodies[b], 0.0f), B = make(&g_bodies[b], 0.0f);
        int p, bad = 0, cycles = 0, faults = 0;
        uint32_t hh = 2166136261u;
        if (!A || !B) {
            CHECK(0, "PE1 %s: created", g_bodies[b].name);
            continue;
        }
        for (p = 0; p < 600; p++) {
            const sa1_render *ra = NULL, *rb = NULL;
            const sa1_geometry *ga = NULL, *gb = NULL;
            uint32_t ha, hb;
            if (tick_p(A, p) != SA1_OK || tick_p(B, p) != SA1_OK)
                faults++;
            if (p % 10 == 0) {
                float ax[3] = { 0.0f, 0.0f, 1.0f };
                if (sa1_character_pose_begin(g_ctx, B) == SA1_OK) {
                    sa1_character_pose_turn(g_ctx, B, 1u, ax, 0.5f);
                    sa1_character_pose_turn(g_ctx, B, 5u, ax, -0.7f);
                    cycles++;
                }
                sa1_character_pose_end(g_ctx, B);
            }
            sa1_character_render(g_ctx, A, 0.5f, &ra);
            ha = hash_render(ra);
            sa1_character_render(g_ctx, B, 0.5f, &rb);
            hb = hash_render(rb);
            if (ha != hb)
                bad++;
            if (hash_mesh(A, 0.5f) != hash_mesh(B, 0.5f))
                bad++;
            sa1_character_geometry(g_ctx, A, &ga);
            sa1_character_geometry(g_ctx, B, &gb);
            if (hash_geom(ga) != hash_geom(gb))
                bad++;
            hh = fnv(hh, &ha, 4);
        }
        (void)hh;   /* the twins' own renders (alpha 0.5, host interpolation) are not the layer's: not in the cross-target line */
        CHECK(bad == 0 && cycles >= 55 && faults == 0, "PE1 %s: render, mesh and geometry equal the twin's in 600 of 600 pairs (%d differ; %d "
              "layers begun and ended; %d faults)", g_bodies[b].name, bad, cycles, faults);
        sa1_character_destroy(g_ctx, A);
        sa1_character_destroy(g_ctx, B);
    }
}

/* ---- PE2 render only ----------------------------------------------------------------------------------------------------------- */
static void test_pe2(void)
{
    static const int bodies[3] = { B_SONIC, B_TAILS, B_METAL };
    int bi;
    printf("PE2 render only: a world posed every pair (turns on 20 nodes, rendered) against an untouched twin, 600 pairs\n");
    for (bi = 0; bi < 3; bi++) {
        const body *bd = &g_bodies[bodies[bi]];
        sa1_character_id A = make(bd, 0.0f), B = make(bd, 0.0f);
        int p, sbad = 0, ebad = 0, rbad = 0, posed = 0, rams = 0;
        if (!A || !B) {
            CHECK(0, "PE2 %s: created", bd->name);
            continue;
        }
        for (p = 0; p < 600; p++) {
            sa1_state_ex xa, xb;
            sa1_event ev[512];
            uint32_t n = 0, i, ca = 0, cb = 0;
            uint32_t ea = 2166136261u, eb = 2166136261u;
            tick_p(A, p);
            tick_p(B, p);
            memset(&xa, 0, sizeof xa);
            memset(&xb, 0, sizeof xb);
            xa.struct_size = xb.struct_size = sizeof xa;
            sa1_character_state_ex(g_ctx, A, &xa);
            sa1_character_state_ex(g_ctx, B, &xb);
            if (memcmp(&xa, &xb, sizeof xa) != 0)
                sbad++;
            sa1_poll_events(g_ctx, ev, 512u, &n);
            for (i = 0; i < n; i++) {
                sa1_event e = ev[i];
                sa1_character_id who = e.character;
                e.character = 0;
                if (who == A) {
                    ea = fnv(ea, &e, sizeof e);
                    ca++;
                } else if (who == B) {
                    eb = fnv(eb, &e, sizeof e);
                    cb++;
                }
            }
            if (ea != eb || ca != cb)
                ebad++;
            /* the world's RAM in every pair: the two arenas compared byte for byte (photo 10 PE2) */
            {
                struct sa1g_world *wa = sa1_character_world(g_ctx, A), *wb = sa1_character_world(g_ctx, B);
                if (wa == NULL || wb == NULL || memcmp(wa->ram, wb->ram, SA1G_ARENA_SIZE) != 0)
                    rbad++;
                rams++;
            }
            /* pose B for this pair: 20 nodes turned, rendered; the next tick ends it */
            if (sa1_character_pose_begin(g_ctx, B) == SA1_OK) {
                uint32_t k, cnt = 0;
                const sa1_render *r = NULL;
                sa1_character_pose_nodes(g_ctx, B, NULL, 0, &cnt);
                for (k = 0; k < 20u && cnt; k++) {
                    float ax[3] = { (float)((k * 7u) % 5u) - 2.0f, 1.0f, (float)(k % 3u) - 1.0f };
                    sa1_character_pose_turn(g_ctx, B, (k * 13u + (uint32_t)p) % cnt, ax, 0.3f + 0.05f * (float)k);
                }
                sa1_character_render(g_ctx, B, 0.5f, &r);
                posed++;
            }
        }
        CHECK(sbad == 0 && ebad == 0 && rbad == 0 && rams == 600 && posed == 600, "PE2 %s: sa1_state_ex, events (sounds and voices "
              "included) and the world's RAM (16 MB byte for byte, %d checks) equal the twin's in every pair (state %d, events %d, RAM %d "
              "differ); posed %d of 600 pairs", bd->name, rams, sbad, ebad, rbad, posed);
        sa1_character_destroy(g_ctx, A);
        sa1_character_destroy(g_ctx, B);
    }
}

/* ---- PE3's moments of the photo's list (gsa1_100_photo.md 10 PE3: mid-blend, an emote, a cutscene step, Tails flying, a face
 *      playing; and a pose file played as b2-p1's MOTION step, drawn through the CPU pose): begin at each, the output the picture -- */
typedef struct pe3m {
    int moments, bad, refused, active;
    double worst;
} pe3m;

/* one moment: the render at alpha 1, then the layer begun: its output at alpha 0.3 within 0.001 of it, the geometry and the mesh at
   alpha 0.7 equal (as test_pe3's loop) */
static void pe3_moment(sa1_character_id A, rcopy *c0, pe3m *m, int active)
{
    const sa1_render *r = NULL;
    const sa1_geometry *g0 = NULL, *g1 = NULL;
    uint32_t gh0, mh0, ndiff = 0;
    double d;
    sa1_character_render(g_ctx, A, 1.0f, &r);
    if (r == NULL) {
        m->bad++;
        return;
    }
    rc_take(c0, r);
    sa1_character_geometry(g_ctx, A, &g0);
    gh0 = hash_geom(g0);
    mh0 = hash_mesh(A, 1.0f);
    if (sa1_character_pose_begin(g_ctx, A) != SA1_OK) {
        m->refused++;
        return;
    }
    m->moments++;
    m->active += active != 0;
    sa1_character_render(g_ctx, A, 0.3f, &r);
    d = rc_maxdiff(c0, r, &ndiff);
    if (d > m->worst)
        m->worst = d;
    if (d > 0.001)
        m->bad++;
    sa1_character_geometry(g_ctx, A, &g1);
    if (hash_geom(g1) != gh0 || hash_mesh(A, 0.7f) != mh0)
        m->bad++;
    sa1_character_pose_end(g_ctx, A);
}

static void state_of(sa1_character_id id, sa1_state_ex *x)
{
    memset(x, 0, sizeof *x);
    x->struct_size = sizeof *x;
    sa1_character_state_ex(g_ctx, id, x);
}

static sa1_status tick_buttons(sa1_character_id id, uint32_t buttons)
{
    sa1_input in;
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.buttons = buttons;
    return sa1_character_tick(g_ctx, id, &in, 1.0f / 30.0f, NULL, NULL);
}

/* the first entry of the kind's list that is drawn on its main body with nothing else (no prop, no other object, no board, no
   travel, no lift): event 0 a pose or idle row or extra of 20 frames or more; event 1 a cutscene animation */
static int pick_emote(int32_t kind, int event, sa1_emote_info *out)
{
    uint32_t i, n = sa1_emote_count(g_ctx, kind, SA1_EMOTE_FORM_NORMAL);
    for (i = 0; i < n; i++) {
        sa1_emote_info e;
        memset(&e, 0, sizeof e);
        e.struct_size = sizeof e;
        if (sa1_emote_get(g_ctx, kind, SA1_EMOTE_FORM_NORMAL, i, &e) != SA1_OK)
            continue;
        if (event ? e.source != SA1_EMOTE_EVENT : (e.source != SA1_EMOTE_ROW && e.source != SA1_EMOTE_EXTRA))
            continue;
        if (e.flags & (SA1_EMOTE_F_NEEDS_PROP | SA1_EMOTE_F_OTHER_OBJECT | SA1_EMOTE_F_BOARD | SA1_EMOTE_F_SUPER_ONLY |
                       SA1_EMOTE_F_ROOT_MOVES | SA1_EMOTE_F_RESTS_ON | SA1_EMOTE_F_LIFTED))
            continue;
        if (!event && e.emote_class != SA1_EMOTE_CLASS_POSE && e.emote_class != SA1_EMOTE_CLASS_IDLE)
            continue;
        if (e.frames < 20u)
            continue;
        *out = e;
        return 1;
    }
    return 0;
}

/* 24 moments over the 48 standing pairs after an emote call: every 2nd pair, the first four inside its 8-pair bridge (mid-blend) */
static void pe3_run_emote(sa1_character_id A, rcopy *c0, pe3m *m, int *bridge)
{
    int p;
    for (p = 0; p < 48; p++) {
        sa1_state_ex x;
        tick_buttons(A, 0u);
        if (p % 2 != 1)
            continue;
        state_of(A, &x);
        if (p < 8 && x.emote_state == SA1_EMOTE_STATE_PLAYING)
            (*bridge)++;
        pe3_moment(A, c0, m, x.emote_state == SA1_EMOTE_STATE_PLAYING);
    }
}

static void test_pe3_list(void)
{
    static const int emote_bodies[6] = { B_SONIC, B_TAILS, B_KNUCKLES, B_AMY, B_GAMMA, B_BIG };
    static const int event_bodies[2] = { B_SONIC, B_KNUCKLES };
    static const int face_bodies[4] = { B_SONIC, B_TAILS, B_KNUCKLES, B_AMY };
    rcopy c0;
    int i;
    memset(&c0, 0, sizeof c0);
    printf("PE3 the photo's list: mid-blend and an emote playing, a cutscene step, a pose file as a MOTION step, Tails flying, a face\n");
    /* an emote: a pose or idle entry looped with an 8-pair bridge from the stand */
    for (i = 0; i < 6; i++) {
        const body *bd = &g_bodies[emote_bodies[i]];
        sa1_character_id A = make(bd, 0.0f);
        sa1_emote_info e;
        sa1_emote em;
        sa1_status st = SA1_ERR_NOT_FOUND;
        pe3m m;
        int p, bridge = 0;
        memset(&m, 0, sizeof m);
        if (!A || !pick_emote(bd->kind, 0, &e)) {
            CHECK(0, "PE3 %s: an emote of its list (created %d)", bd->name, A != 0);
            if (A)
                sa1_character_destroy(g_ctx, A);
            continue;
        }
        for (p = 0; p < 20; p++)
            tick_buttons(A, 0u);
        memset(&em, 0, sizeof em);
        em.struct_size = sizeof em;
        em.count = 1;
        em.items[0].source = e.source;
        em.items[0].index = e.index;
        em.items[0].play = SA1_EMOTE_PLAY_LOOP;
        em.items[0].speed = 1.0f;
        em.link = 8;
        st = sa1_character_emote(g_ctx, A, &em);
        if (st == SA1_OK)
            pe3_run_emote(A, &c0, &m, &bridge);
        CHECK(st == SA1_OK && m.moments >= 20 && m.active >= 20 && bridge >= 3 && m.bad == 0 && m.worst <= 0.001,
              "PE3 %s with an emote (%s %u, %u frames, looped): %d moments, %d while it plays, %d of them in its 8-pair bridge "
              "(mid-blend); the output equals the picture (worst %.6g host units, %d differ; %d refused)%s%s", bd->name,
              e.source == SA1_EMOTE_ROW ? "row" : "extra", (unsigned)e.index, (unsigned)e.frames, m.moments, m.active, bridge, m.worst, m.bad, m.refused, st == SA1_OK ? "" : "; the call: ",
              st == SA1_OK ? "" : sa1_last_error(g_ctx));
        sa1_character_destroy(g_ctx, A);
    }
    /* a cutscene step: the kind's first cutscene animation drawn on its body alone, loaded from the disc, looped */
    for (i = 0; i < 2; i++) {
        const body *bd = &g_bodies[event_bodies[i]];
        sa1_character_id A = make(bd, 0.0f);
        sa1_emote_info e;
        sa1_emote em;
        sa1_status st = SA1_ERR_NOT_FOUND;
        pe3m m;
        int p, bridge = 0;
        memset(&m, 0, sizeof m);
        if (!A || !pick_emote(bd->kind, 1, &e)) {
            CHECK(0, "PE3 %s: a cutscene animation of its list (created %d)", bd->name, A != 0);
            if (A)
                sa1_character_destroy(g_ctx, A);
            continue;
        }
        for (p = 0; p < 20; p++)
            tick_buttons(A, 0u);
        st = sa1_emote_event_load(g_ctx, bd->kind, e.index);
        if (st == SA1_OK) {
            memset(&em, 0, sizeof em);
            em.struct_size = sizeof em;
            em.count = 1;
            em.items[0].source = SA1_EMOTE_EVENT;
            em.items[0].index = e.index;
            em.items[0].play = SA1_EMOTE_PLAY_LOOP;
            em.items[0].speed = 1.0f;
            em.link = 8;
            st = sa1_character_emote(g_ctx, A, &em);
        }
        if (st == SA1_OK)
            pe3_run_emote(A, &c0, &m, &bridge);
        CHECK(st == SA1_OK && m.moments >= 20 && m.active >= 20 && m.bad == 0 && m.worst <= 0.001,
              "PE3 %s in a cutscene step (cutscene %u #%u, %u frames, looped): %d moments, %d while it plays (%d in its bridge); "
              "the output equals the picture (worst %.6g host units, %d differ; %d refused)%s%s", bd->name, (unsigned)e.event, (unsigned)e.event_order, (unsigned)e.frames, m.moments,
              m.active, bridge, m.worst, m.bad, m.refused, st == SA1_OK ? "" : "; the call: ", st == SA1_OK ? "" : sa1_last_error(g_ctx));
        sa1_character_destroy(g_ctx, A);
    }
    /* a pose file (this layer's writer, a turn on the most connected drawn node) loaded and played as b2-p1's MOTION step */
    {
        sa1_character_id A = make(&g_bodies[B_SONIC], 0.0f);
        static uint8_t buf[65536];
        static sa1_pose_node q[SA1_POSE_EDIT_MAX_NODES];
        size_t len = 0;
        sa1_motion_id mid = 0;
        sa1_motion_info mi;
        sa1_status st = SA1_ERR_NOT_FOUND;
        pe3m m;
        int p, bridge = 0;
        uint32_t best = 0;
        memset(&m, 0, sizeof m);
        memset(&mi, 0, sizeof mi);
        mi.struct_size = sizeof mi;
        if (A) {
            for (p = 0; p < 40; p++)
                tick_buttons(A, 0u);
            if (sa1_character_pose_begin(g_ctx, A) == SA1_OK) {
                float ax[3] = { 0.0f, 1.0f, 0.2f };
                uint32_t k, nd = 0, bestn = 0;
                q[0].struct_size = sizeof q[0];
                sa1_character_pose_nodes(g_ctx, A, q, SA1_POSE_EDIT_MAX_NODES, &nd);
                for (k = 0; k < nd && k < SA1_POSE_EDIT_MAX_NODES; k++) {
                    uint32_t j, n = 0;
                    if (!(q[k].flags & SA1_POSE_NODE_DRAWN) || q[k].parent < 0)
                        continue;
                    for (j = 0; j < nd && j < SA1_POSE_EDIT_MAX_NODES; j++) {
                        int32_t a = (int32_t)j;
                        while (a >= 0 && a != (int32_t)k)
                            a = q[a].parent;
                        n += a == (int32_t)k && (q[j].flags & SA1_POSE_NODE_DRAWN);
                    }
                    if (n > bestn) {
                        bestn = n;
                        best = k;
                    }
                }
                sa1_character_pose_turn(g_ctx, A, best, ax, 0.6f);
                st = sa1_character_pose_motion(g_ctx, A, 60u, buf, sizeof buf, &len);
                sa1_character_pose_end(g_ctx, A);
            }
            if (st == SA1_OK)
                st = sa1_motion_load(g_ctx, buf, len, &mid, &mi);
            if (st == SA1_OK) {
                sa1_emote_step s;
                sa1_emote_ex ex;
                s.source = SA1_EMOTE_MOTION;
                s.index = mid;
                s.play = SA1_EMOTE_PLAY_LOOP;
                s.speed = 1.0f;
                s.link = -1;
                memset(&ex, 0, sizeof ex);
                ex.struct_size = sizeof ex;
                ex.count = 1;
                ex.steps = &s;
                ex.link = 8;
                ex.motion_fps = 60.0f;
                st = sa1_character_emote_ex(g_ctx, A, &ex);
            }
            if (st == SA1_OK)
                pe3_run_emote(A, &c0, &m, &bridge);
        }
        CHECK(A && st == SA1_OK && m.moments >= 20 && m.active >= 20 && m.bad == 0 && m.worst <= 0.001,
              "PE3 Sonic playing a pose file as a MOTION step (this layer's writer: node %u turned, 60 frames, %u bytes; b2-p1's CPU "
              "pose): %d moments, %d while it plays (%d in its bridge); the output equals the picture (worst %.6g host units, %d "
              "differ; %d refused)%s%s", (unsigned)best, (unsigned)len, m.moments, m.active, bridge, m.worst, m.bad, m.refused,
              st == SA1_OK ? "" : "; the calls: ", st == SA1_OK ? "" : sa1_last_error(g_ctx));
        if (A)
            sa1_character_destroy(g_ctx, A);
        if (mid)
            sa1_motion_free(g_ctx, mid);
    }
    /* Tails flying: a jump, then the jump button held in the air (tests/look_test.c's input; actions 37-53 his flight). make() drops
       the body from 40 units up: 30 standing pairs first (after 4 he is still falling, the first press flies at once and he lands, and
       the held button after it is a jump from the ground: 7 flying pairs of 60 where these give 52) */
    {
        sa1_character_id A = make(&g_bodies[B_TAILS], 0.0f);
        pe3m m;
        int p, flying = 0;
        memset(&m, 0, sizeof m);
        if (A) {
            for (p = 0; p < 30; p++)
                tick_buttons(A, 0u);
            for (p = 0; p < 60; p++) {
                sa1_state_ex x;
                int fl;
                tick_buttons(A, (p < 2 || (p >= 8 && p < 50)) ? SA1_BUTTON_JUMP : 0u);
                state_of(A, &x);
                fl = x.action >= 37 && x.action <= 53;
                flying += fl;
                if (p % 3 == 2)
                    pe3_moment(A, &c0, &m, fl);
            }
        }
        CHECK(A && m.moments >= 18 && m.active >= 15 && m.bad == 0 && m.worst <= 0.001,
              "PE3 Tails flying: %d moments, %d of them in flight (%d flying pairs of 60); the output equals the picture (worst %.6g "
              "host units, %d differ; %d refused)", m.moments, m.active, flying, m.worst, m.bad, m.refused);
        if (A)
            sa1_character_destroy(g_ctx, A);
    }
    /* a face playing: the game's talk animations C, D, E looped at once (GAME mode: the EV head while it runs) */
    for (i = 0; i < 4; i++) {
        const body *bd = &g_bodies[face_bodies[i]];
        sa1_character_id A = make(bd, 0.0f);
        sa1_status st = SA1_ERR_NOT_FOUND;
        pe3m m;
        int p;
        memset(&m, 0, sizeof m);
        if (A) {
            for (p = 0; p < 10; p++)
                tick_buttons(A, 0u);
            st = sa1_character_face(g_ctx, A, "CDE", SA1_FACE_NOW | SA1_FACE_LOOP);
            for (p = 0; st == SA1_OK && p < 40; p++) {
                sa1_state_ex x;
                tick_buttons(A, 0u);
                if (p % 2 != 1)
                    continue;
                state_of(A, &x);
                pe3_moment(A, &c0, &m, x.face_shown && x.face_letter >= 2 && x.face_letter <= 4);
            }
        }
        CHECK(A && st == SA1_OK && m.moments >= 20 && m.active >= 15 && m.bad == 0 && m.worst <= 0.001,
              "PE3 %s with a face playing (C, D, E looped): %d moments, %d with the EV head drawn on one of them; the output equals the "
              "picture (worst %.6g host units, %d differ; %d refused)%s%s", bd->name, m.moments, m.active, m.worst, m.bad, m.refused,
              st == SA1_OK ? "" : "; the call: ", st == SA1_OK ? "" : sa1_last_error(g_ctx));
        if (A)
            sa1_character_destroy(g_ctx, A);
    }
    free(c0.pos);
    free(c0.nrm);
}

/* ---- PE3 the start is the picture ---------------------------------------------------------------------------------------------- */
static void test_pe3(void)
{
    int b;
    rcopy c0;
    memset(&c0, 0, sizeof c0);
    printf("PE3 the start is the picture: begin at 50 moments a body, the output within 0.001 of the render at alpha 1\n");
    for (b = 0; b < NBODY; b++) {
        sa1_character_id A = make(&g_bodies[b], 0.0f);
        int p, moments = 0, bad = 0, flown = 0, remap = 0, refused = 0;
        double worst = 0.0, far_nd = 0.0;
        uint32_t nodes = 0, undrawn_max = 0, nd_hash = 2166136261u;
        sa1k_char *sc;
        if (!A) {
            CHECK(0, "PE3 %s: created", g_bodies[b].name);
            continue;
        }
        sc = sa1k_char_of(g_ctx, A);
        for (p = 0; p < 600; p++) {
            const sa1_render *r = NULL;
            const sa1_geometry *g0 = NULL, *g1 = NULL;
            uint32_t gh0, mh0, nd = 0, k, undrawn = 0;
            sa1_status st;
            sa1_state_ex x;
            sa1_pose_node pn[SA1_POSE_EDIT_MAX_NODES];
            tick_p(A, p);
            if (p % 12 != 11)
                continue;
            memset(&x, 0, sizeof x);
            x.struct_size = sizeof x;
            sa1_character_state_ex(g_ctx, A, &x);
            if (sc && sa1k_flying(sc))
                flown++;
            if ((b == B_MECHA || b == B_MECHA_PLANT || b == B_MECHA_NOPLANT) && (x.action == 12 || x.action == 13))
                remap++;
            sa1_character_render(g_ctx, A, 1.0f, &r);
            rc_take(&c0, r);
            sa1_character_geometry(g_ctx, A, &g0);
            gh0 = hash_geom(g0);
            mh0 = hash_mesh(A, 1.0f);
            st = sa1_character_pose_begin(g_ctx, A);
            if (st != SA1_OK) {
                refused++;
                continue;
            }
            moments++;
            sa1_character_render(g_ctx, A, 0.3f, &r);
            {
                uint32_t ndiff;
                double d = rc_maxdiff(&c0, r, &ndiff);
                if (d > worst)
                    worst = d;
                if (d > 0.001)
                    bad++;
            }
            sa1_character_geometry(g_ctx, A, &g1);
            if (hash_geom(g1) != gh0 || hash_mesh(A, 0.7f) != mh0)
                bad++;
            pn[0].struct_size = sizeof pn[0];
            sa1_character_pose_nodes(g_ctx, A, pn, SA1_POSE_EDIT_MAX_NODES, &nd);
            if (nd > nodes)
                nodes = nd;     /* the body object can change between moments (a ball, a hidden pair's CPU pose) */
            for (k = 0; k < nd && k < SA1_POSE_EDIT_MAX_NODES; k++) {
                int32_t a = pn[k].parent;
                if (pn[k].flags & SA1_POSE_NODE_DRAWN)
                    continue;
                undrawn++;
                while (a >= 0 && !(pn[a].flags & SA1_POSE_NODE_DRAWN))
                    a = pn[a].parent;
                if (a >= 0) {
                    double dx = pn[k].origin[0] - pn[a].origin[0], dy = pn[k].origin[1] - pn[a].origin[1], dz = pn[k].origin[2] - pn[a].origin[2];
                    double dd = sqrt(dx * dx + dy * dy + dz * dz);
                    if (dd > far_nd)
                        far_nd = dd;
                }
            }
            if (undrawn > undrawn_max)
                undrawn_max = undrawn;
            nd_hash = fnv(nd_hash, &undrawn, 4);
            sa1_character_pose_end(g_ctx, A);
        }
        g_det = fnv(g_det, &nd_hash, 4);
        CHECK(moments >= 48 && bad == 0 && worst <= 0.001, "PE3 %s: %d moments, the output equals the picture (worst %.6g host units, %d differ; "
              "%d refused)", g_bodies[b].name, moments, worst, bad, refused);
        printf("  info  PE3 %s: up to %u nodes, up to %u without a drawn frame (CPU pose from the parent), the farthest %.2f host units from its "
               "nearest drawn ancestor%s\n", g_bodies[b].name, (unsigned)nodes, (unsigned)undrawn_max, far_nd,
               b == B_METAL ? "" : "");
        if (b == B_METAL)
            CHECK(flown > 0, "PE3 Metal Sonic flying (RY.8): %d of the moments in a flown row, posed from his own parts' joints", flown);
        if (b == B_MECHA || b == B_MECHA_PLANT || b == B_MECHA_NOPLANT)
            CHECK(remap > 0, "PE3 %s in rows 12 / 13 (RY.8, drawn as row 11): %d of the moments", g_bodies[b].name, remap);
        sa1_character_destroy(g_ctx, A);
    }
    free(c0.pos);
    free(c0.nrm);
    /* the file skin: refused, nothing kept */
    if (g_have_fskin) {
        body fb = { "a file skin", SA1_CHAR_SONIC, SA1_CREATE_SKIN, 0, &g_fskin, -1 };
        sa1_character_id F = make(&fb, 0.0f);
        int p;
        if (F) {
            const sa1_render *r = NULL;
            uint32_t h0, h1, cnt = 0;
            sa1_status st, sn;
            for (p = 0; p < 60; p++)
                tick_p(F, p + 100);
            sa1_character_render(g_ctx, F, 1.0f, &r);
            h0 = hash_render(r);
            st = sa1_character_pose_begin(g_ctx, F);
            sn = sa1_character_pose_nodes(g_ctx, F, NULL, 0, &cnt);
            sa1_character_render(g_ctx, F, 1.0f, &r);
            h1 = hash_render(r);
            CHECK(st == SA1_ERR_UNSUPPORTED && sn == SA1_ERR_UNSUPPORTED && h0 == h1, "PE3 a file skin made from numbers: begin %s (\"%s\"), no layer "
                  "kept (%s), the output unchanged", sa1_status_string(st), sa1_last_error(g_ctx), sa1_status_string(sn));
            sa1_character_destroy(g_ctx, F);
        } else {
            CHECK(0, "PE3 the file skin made from numbers is created");
        }
    } else {
        CHECK(0, "PE3 the file skin made from numbers is built");
    }
    test_pe3_list();
}
/* ---- helpers for the puppet tests ----------------------------------------------------------------------------------------------- */
static sa1_status pose_puppet(sa1_character_id id, int32_t action, float frame, int bind)
{
    sa1_pose ps;
    memset(&ps, 0, sizeof ps);
    ps.struct_size = sizeof ps;
    ps.action = action;
    ps.frame = frame;
    ps.flags = bind ? SA1_POSE_BIND : 0u;
    return sa1_character_pose(g_ctx, id, &ps, NULL);
}

static void rot_about(const double axis[3], double th, const float o[3], const float p[3], double out[3])
{
    double l = sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]), u[3], v[3], c = cos(th), s = sin(th), d;
    u[0] = axis[0] / l;
    u[1] = axis[1] / l;
    u[2] = axis[2] / l;
    v[0] = (double)p[0] - o[0];
    v[1] = (double)p[1] - o[1];
    v[2] = (double)p[2] - o[2];
    d = u[0] * v[0] + u[1] * v[1] + u[2] * v[2];
    out[0] = v[0] * c + (u[1] * v[2] - u[2] * v[1]) * s + u[0] * d * (1.0 - c) + o[0];
    out[1] = v[1] * c + (u[2] * v[0] - u[0] * v[2]) * s + u[1] * d * (1.0 - c) + o[1];
    out[2] = v[2] * c + (u[0] * v[1] - u[1] * v[0]) * s + u[2] * d * (1.0 - c) + o[2];
}

/* the body object of a puppet's pose and its vertex base per node (drawn nodes in order, as the CPU evaluator emits them) */
static int32_t puppet_object(int32_t kind, int32_t action, int bind)
{
    const sa1_charset *cs = &g_ctx->chars[kind];
    if (bind || action < 0 || (uint32_t)action >= cs->num_actions)
        return cs->main_object;
    return cs->actions[action].object;
}
static void puppet_vbase(int32_t kind, int32_t object, uint32_t *vb, uint32_t *np, int32_t *vnode, uint32_t cap_v)
{
    const sa1_charset *cs = &g_ctx->chars[kind];
    const sa1_object *o = &SA1_VEC(cs->objects, sa1_object)[object];
    uint32_t i, v = 0, k;
    for (i = 0; i < o->num_nodes; i++) {
        vb[i] = 0xFFFFFFFFu;
        np[i] = 0;
        if (!o->nodes[i].drawn || o->nodes[i].model < 0)
            continue;
        vb[i] = v;
        np[i] = SA1_VEC(cs->models, sa1_model)[o->nodes[i].model].num_points;
        for (k = 0; k < np[i] && v + k < cap_v; k++)
            vnode[v + k] = (int32_t)i;
        v += np[i];
    }
}

/* ---- PE4 the world's tree (relaunch 2026-12-06): the game draws some nodes with a model it swapped into its copy of the body in the
 *      arena (a head's morph copy, Tails' bent tails) and links objects into it (the face's EV head); a turn of the root must move them
 *      too. The test reads the tree itself (the capture's guest reader): each node's model at its address + 4, the EV head's subtree */
/* the models of the arena's object at `root` and of everything below it (not the root's own siblings: the tree it hangs in) */
static uint32_t tree_models(sa1_capture *cap, uint32_t root, uint32_t *out, uint32_t cap_n)
{
    uint32_t st[512], sp = 0, n = 0, seen = 0, m;
    const uint8_t *p = root != 0u && cap != NULL ? sa1_capture_read(cap, root, 0x34u) : NULL;
    if (p == NULL)
        return 0;
    m = sa1_rd32(p + 0x04) & 0x1FFFFFFFu;
    if (m != 0u && n < cap_n)
        out[n++] = m;
    if (sa1_rd32(p + 0x2C) != 0u)
        st[sp++] = sa1_rd32(p + 0x2C);
    while (sp > 0 && seen < 512u) {
        uint32_t a = st[--sp];
        seen++;
        p = sa1_capture_read(cap, a, 0x34u);
        if (p == NULL)
            continue;
        m = sa1_rd32(p + 0x04) & 0x1FFFFFFFu;
        if (m != 0u && n < cap_n)
            out[n++] = m;
        if (sa1_rd32(p + 0x30) != 0u && sp < 512u)
            st[sp++] = sa1_rd32(p + 0x30);
        if (sa1_rd32(p + 0x2C) != 0u && sp < 512u)
            st[sp++] = sa1_rd32(p + 0x2C);
    }
    return n;
}

static void test_pe4_tree(void)
{
    static const int bodies[6] = { B_SONIC, B_TAILS, B_KNUCKLES, B_AMY, B_GAMMA, B_BIG };
    static uint32_t s_models[1024];
    static int32_t s_tri_model[60000];
    static uint8_t s_in[4096], s_ev[4096];
    rcopy c1;
    int face, bi;
    memset(&c1, 0, sizeof c1);
    printf("PE4 the world's tree: a turn of the root moves every model the world's copy of the body holds (six kinds standing, four with "
           "a face playing)\n");
    for (face = 0; face < 2; face++) {
        for (bi = 0; bi < 6; bi++) {
            const body *bd = &g_bodies[bodies[bi]];
            const sa1_charset *cs = &g_ctx->chars[bd->kind];
            const sa1_object *mo = &SA1_VEC(cs->objects, sa1_object)[cs->main_object];
            const sa1f_kind *fk = sa1f_kind_of(bd->kind);
            sa1_character_id A;
            sa1_capture *cap;
            sa1pe_view v;
            sa1_status st = SA1_OK;
            sa1_state_ex x;
            uint32_t ns = 0, nev = 0, i, k, t, nt = 0, nm = 0, tree_drawn = 0, foreign = 0, ev_drawn = 0, stay = 0, stay_all = 0;
            char list[600];
            int p, at = 0, begun = 0, shown = 0, last_draw = -1;
            list[0] = 0;
            if (face && (fk == NULL || fk->ev_head == 0u || bd->kind == SA1_CHAR_BIG))
                continue;   /* the photo list's four face kinds (Sonic, Tails, Knuckles, Amy) */
            A = make(bd, 0.0f);
            if (!A) {
                CHECK(0, "PE4 %s: a world character made: %s", bd->name, sa1_last_error(g_ctx));
                continue;
            }
            for (p = 0; p < 30; p++)
                tick_buttons(A, 0u);
            memset(&x, 0, sizeof x);
            if (face) {
                st = sa1_character_face(g_ctx, A, "CDE", SA1_FACE_NOW | SA1_FACE_LOOP);
                for (p = 0; st == SA1_OK && p < 40; p++) {
                    tick_buttons(A, 0u);
                    state_of(A, &x);
                    if (p >= 9 && x.face_shown)
                        break;
                }
                shown = x.face_shown != 0u;
            }
            cap = sa1_character_capture(g_ctx, A);
            /* the tree as the world holds it: every node's model at its address + 4; with a face, the EV head's subtree */
            for (i = 0; cap != NULL && i < mo->num_nodes && ns < 1024u; i++) {
                const uint8_t *q = sa1_capture_read(cap, mo->nodes[i].addr + 4u, 4u);
                if (q != NULL && (sa1_rd32(q) & 0x1FFFFFFFu) != 0u)
                    s_models[ns++] = sa1_rd32(q) & 0x1FFFFFFFu;
            }
            if (face && fk != NULL) {
                nev = tree_models(cap, fk->ev_head, s_models + ns, 1024u - ns);
                ns += nev;
            }
            if (st == SA1_OK && sa1pe_view_of(g_ctx, A, &v) == SA1_OK && v.cur != NULL && cap != NULL) {
                const sa1_meshbuf *m = v.cur;
                nm = m->nn < 4096u ? m->nn : 4096u;
                for (k = 0; k < nm; k++) {
                    uint32_t mm = m->node_model[k] & 0x1FFFFFFFu;
                    s_in[k] = 0;
                    s_ev[k] = 0;
                    /* by the layer's rule a fading copy, the blob shadow and a game object's draw stay as drawn */
                    for (i = 0; i < ns && !(m->node_fl[k] & (SA1_NODE_SHADOW | SA1_NODE_FADE | SA1_NODE_OBJECT)); i++) {
                        if (s_models[i] == mm) {
                            s_in[k] = 1;
                            s_ev[k] = i >= ns - nev;
                            break;
                        }
                    }
                    if (s_in[k]) {
                        tree_drawn++;
                        foreign += sa1_pose_node_of_model(cs, cs->main_object, mm) < 0;
                        ev_drawn += s_ev[k];
                    }
                }
                nt = v.base_src_tris < 60000u ? v.base_src_tris : 60000u;
                for (t = 0; t < nt; t++) {
                    uint32_t vx = m->idx[3u * t];
                    s_tri_model[t] = -1;
                    for (k = 0; k < nm; k++) {
                        if (vx >= m->node_v[2u * k] && vx < m->node_v[2u * k] + m->node_v[2u * k + 1u]) {
                            s_tri_model[t] = (int32_t)k;
                            break;
                        }
                    }
                }
                if (sa1_character_pose_begin(g_ctx, A) == SA1_OK) {
                    const sa1_render *r0 = NULL, *r1 = NULL;
                    float ax[3] = { 0.0f, 0.0f, 1.0f };
                    begun = 1;
                    sa1_character_render(g_ctx, A, 1.0f, &r0);
                    if (r0 != NULL)
                        rc_take(&c1, r0);
                    sa1_character_pose_turn(g_ctx, A, 0u, ax, 0.5f);
                    sa1_character_render(g_ctx, A, 1.0f, &r1);
                    for (t = 0; r0 != NULL && r1 != NULL && t < nt && t < r1->num_triangles; t++) {
                        int32_t mk = s_tri_model[t];
                        uint32_t d;
                        if (memcmp(c1.pos + 9u * t, r1->positions + 9u * t, 36) != 0)
                            continue;
                        stay_all++;
                        if (mk >= 0 && s_in[mk])
                            stay++;
                        for (d = 0; d < r1->num_draws; d++) {
                            const sa1_draw *dw = &r1->draws[d];
                            if (dw->prim == SA1_PRIM_TRIANGLES && t >= dw->first && t < dw->first + dw->count) {
                                if ((int)d != last_draw && at < (int)sizeof list - 48) {
                                    at += snprintf(list + at, sizeof list - (size_t)at, " d%u(fl %X%s)", (unsigned)d, (unsigned)dw->flags,
                                                   mk >= 0 && s_in[mk] ? ", THE TREE'S" : "");
                                    last_draw = (int)d;
                                }
                                break;
                            }
                        }
                    }
                    sa1_character_pose_end(g_ctx, A);
                }
            }
            if (face)
                CHECK(begun && shown && nev > 0 && ev_drawn > 0 && stay == 0, "PE4 %s with a face playing: %u drawn models in the world's tree, "
                      "%u of them the EV head's (%u models in its subtree), %u not the charset's; after a root turn %u of their triangles stay "
                      "(%u triangles stay in all)", bd->name, (unsigned)tree_drawn, (unsigned)ev_drawn, (unsigned)nev, (unsigned)foreign,
                      (unsigned)stay, (unsigned)stay_all);
            else
                CHECK(begun && tree_drawn > 0 && stay == 0, "PE4 %s standing: %u drawn models in the world's tree, %u of them not the "
                      "charset's (swapped in by the game); after a root turn %u of their triangles stay (%u triangles stay in all)", bd->name,
                      (unsigned)tree_drawn, (unsigned)foreign, (unsigned)stay, (unsigned)stay_all);
            printf("  info  PE4 %s%s: the draws whose triangles stay as drawn:%s; the layer: \"%s\"\n", bd->name, face ? " (a face)" : "", at ? list : " none",
                   begun ? g_log_last : "-");
            sa1_character_destroy(g_ctx, A);
        }
    }
    free(c1.pos);
    free(c1.nrm);
}

/* ---- PE4 turning and mirror ---------------------------------------------------------------------------------------------------- */
static float g_g0[3 * 60000];
static int32_t g_vnode[60000];
static void test_pe4(void)
{
    static const int32_t kinds[8] = { SA1_CHAR_SONIC, SA1_CHAR_EGGMAN, SA1_CHAR_TAILS, SA1_CHAR_KNUCKLES, SA1_CHAR_TIKAL, SA1_CHAR_AMY, SA1_CHAR_GAMMA, SA1_CHAR_BIG };
    sa1_pose_node pn[SA1_POSE_EDIT_MAX_NODES], pn1[SA1_POSE_EDIT_MAX_NODES];
    uint32_t vb[SA1_POSE_EDIT_MAX_NODES], np[SA1_POSE_EDIT_MAX_NODES];
    int ki;
    printf("PE4 turning and mirror (puppets)\n");
    /* the turn: Sonic standing (action 0), the node with the largest subtree below the root's children */
    {
        sa1_character_id P = make_puppet(SA1_CHAR_SONIC);
        const sa1_geometry *g = NULL;
        uint32_t nd = 0, i, k, v, best = 0, bestn = 0, rigid_bad = 0, weld_pts = 0, weld_bad = 0, moved = 0, nv;
        int32_t obj;
        uint8_t sub[SA1_POSE_EDIT_MAX_NODES], wv_flag[60000];
        double worst = 0.0, axis[3] = { 0.3, 0.8, 0.5 }, th = 0.6;
        float fax[3] = { 0.3f, 0.8f, 0.5f };
        const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
        if (!P || pose_puppet(P, 0, 3.0f, 0) != SA1_OK || sa1_character_pose_begin(g_ctx, P) != SA1_OK) {
            CHECK(0, "PE4 a Sonic puppet posed and begun: %s", sa1_last_error(g_ctx));
            return;
        }
        obj = puppet_object(SA1_CHAR_SONIC, 0, 0);
        pn[0].struct_size = sizeof pn[0];
        sa1_character_pose_nodes(g_ctx, P, pn, SA1_POSE_EDIT_MAX_NODES, &nd);
        for (i = 1; i < nd; i++) {
            uint32_t n = 0;
            for (k = 0; k < nd; k++) {
                int32_t a = (int32_t)k;
                while (a >= 0 && a != (int32_t)i)
                    a = pn[a].parent;
                n += a == (int32_t)i;
            }
            if (pn[i].parent > 0 && n > bestn && n < nd / 2u) {
                bestn = n;
                best = i;
            }
        }
        for (k = 0; k < nd; k++) {
            int32_t a = (int32_t)k;
            while (a >= 0 && a != (int32_t)best)
                a = pn[a].parent;
            sub[k] = a == (int32_t)best;
        }
        sa1_character_geometry(g_ctx, P, &g);
        nv = g->num_vertices < 60000u ? g->num_vertices : 60000u;
        memcpy(g_g0, g->positions, 12u * nv);
        puppet_vbase(SA1_CHAR_SONIC, obj, vb, np, g_vnode, 60000u);
        memset(wv_flag, 0, sizeof wv_flag);
        for (i = 0; i < cs->num_welds; i++) {
            const sa1_weld *w = &cs->welds[i];
            if (w->object != obj || w->type < 1 || w->type > 3 || w->src_node < 0 || w->dst_node < 0 || vb[w->src_node] == 0xFFFFFFFFu ||
                vb[w->dst_node] == 0xFFFFFFFFu)
                continue;
            for (k = 0; k < w->num_pairs; k++) {
                uint32_t a = vb[w->src_node] + w->pairs[2 * k], b = vb[w->dst_node] + w->pairs[2 * k + 1];
                if (a < nv && b < nv)
                    wv_flag[a] = wv_flag[b] = 1;
            }
        }
        sa1_character_pose_turn(g_ctx, P, best, fax, (float)th);
        sa1_character_geometry(g_ctx, P, &g);
        for (v = 0; v < nv; v++) {
            double e[3], d;
            int in = g_vnode[v] >= 0 && sub[g_vnode[v]];
            if (in)
                rot_about(axis, th, pn[best].origin, g_g0 + 3u * v, e);
            else {
                e[0] = g_g0[3u * v];
                e[1] = g_g0[3u * v + 1u];
                e[2] = g_g0[3u * v + 2u];
            }
            d = fabs(e[0] - g->positions[3u * v]) + fabs(e[1] - g->positions[3u * v + 1u]) + fabs(e[2] - g->positions[3u * v + 2u]);
            if (memcmp(g_g0 + 3u * v, g->positions + 3u * v, 12) != 0)
                moved++;
            if (wv_flag[v])
                continue;
            if (d > worst)
                worst = d;
            if (d > 4e-4 || (!in && memcmp(g_g0 + 3u * v, g->positions + 3u * v, 12) != 0))
                rigid_bad++;
        }
        g_det = fnv(g_det, g->positions, 12u * nv);
        /* the welds: every turn cleared, then the source node of each weld of the object turned in its turn: its pairs equal again */
        for (i = 0; i < cs->num_welds; i++) {
            const sa1_weld *w = &cs->welds[i];
            uint32_t s;
            if (w->object != obj || w->type < 1 || w->type > 3 || w->src_node < 0 || w->dst_node < 0 || w->src_node == w->dst_node ||
                vb[w->src_node] == 0xFFFFFFFFu || vb[w->dst_node] == 0xFFFFFFFFu)
                continue;
            s = (uint32_t)w->src_node;
            sa1_character_pose_reset(g_ctx, P, SA1_POSE_ALL);
            sa1_character_pose_turn(g_ctx, P, s, fax, (float)th);
            sa1_character_geometry(g_ctx, P, &g);
            for (k = 0; k < w->num_pairs; k++) {
                uint32_t a = vb[w->src_node] + w->pairs[2 * k], b = vb[w->dst_node] + w->pairs[2 * k + 1];
                if (a >= nv || b >= nv)
                    continue;
                weld_pts++;
                if (memcmp(g->positions + 3u * a, g->positions + 3u * b, 12) != 0)
                    weld_bad++;
            }
        }
        CHECK(rigid_bad == 0 && moved > 0, "PE4 a turn of node %u (%u nodes below it) moves its models by exactly that rotation about its origin "
              "(worst %.2e host units over %u vertices, the limit 4e-4 = 1e-4 SA1 units; %u moved), nothing else", best, bestn, worst, nv,
              moved);
        CHECK(weld_bad == 0 && weld_pts > 0, "PE4 welded points equal their sources again (types 1-3): %u pairs touching the turned nodes, %u differ",
              weld_pts, weld_bad);
        sa1_character_destroy(g_ctx, P);
    }
    /* the pairs, per kind, and a mirrored turn on Sonic's bind pose */
    for (ki = 0; ki < 8; ki++) {
        int32_t kind = kinds[ki];
        const sa1_charset *cs = &g_ctx->chars[kind];
        sa1_character_id P = make_puppet(kind);
        uint32_t nd = 0, i, invol = 0, unpaired = 0, self = 0;
        int32_t att[4] = { -1, -1, -1, -1 };
        int hands = -1, feet = -1;
        if (!P || pose_puppet(P, 0, 0.0f, 1) != SA1_OK || sa1_character_pose_begin(g_ctx, P) != SA1_OK) {
            CHECK(0, "PE4 kind %d: a puppet in the bind pose, begun: %s", (int)kind, sa1_last_error(g_ctx));
            if (P)
                sa1_character_destroy(g_ctx, P);
            continue;
        }
        pn[0].struct_size = sizeof pn[0];
        sa1_character_pose_nodes(g_ctx, P, pn, SA1_POSE_EDIT_MAX_NODES, &nd);
        for (i = 0; i < nd; i++) {
            int32_t m = pn[i].mirror;
            if (m < 0) {
                unpaired++;
                continue;
            }
            if (m == (int32_t)i)
                self++;
            if ((uint32_t)m >= nd || pn[m].mirror != (int32_t)i)
                invol++;
        }
        for (i = 0; i < cs->num_welds; i++) {
            const sa1_weld *w = &cs->welds[i];
            if (w->object == cs->main_object && w->type >= 4 && w->type <= 7 && att[w->type - 4] < 0)
                att[w->type - 4] = w->src_node;
        }
        if (att[0] >= 0 && att[1] >= 0 && att[0] != att[1])
            hands = pn[att[0]].mirror == att[1];
        if (att[2] >= 0 && att[3] >= 0 && att[2] != att[3])
            feet = pn[att[2]].mirror == att[3];
        /* E-102 is not symmetric at rest (his arm gun: photo 13): his hands are listed, not asked */
        CHECK(invol == 0 && (kind == SA1_CHAR_GAMMA || (hands != 0 && feet != 0)), "PE4 %s: the mirror pairs are a pairing (%u nodes: %u in pairs, %u "
              "on the plane, %u without a partner); the hands %s, the feet %s", sa1_character_name(kind), nd, nd - unpaired - self, self, unpaired,
              hands < 0 ? "have no attach points" : (hands ? "pair" : "do not pair"), feet < 0 ? "have no attach points" : (feet ? "pair" : "do not pair"));
        g_det = fnv(g_det, &unpaired, 4);
        if (unpaired) {
            /* the unpaired nodes to the log (photo 10 PE4) */
            char ul[400];
            int at = 0;
            ul[0] = 0;
            for (i = 0; i < nd && at < (int)sizeof ul - 8; i++)
                if (pn[i].mirror < 0)
                    at += snprintf(ul + at, sizeof ul - (size_t)at, "%s%u", at ? " " : "", (unsigned)i);
            printf("  info  PE4 %s: the nodes without a partner: %s\n", sa1_character_name(kind), ul);
        }
        if (kind == SA1_CHAR_SONIC && att[0] >= 0 && att[1] >= 0) {
            /* a mirrored turn: an arm turned, its partner given the reflected turn; the origins of the two sides reflect */
            double n[3], c[3], l, rest = 0.0, after = 0.0;
            float fax[3] = { 0.2f, 0.9f, -0.3f };
            uint32_t arm = 0xFFFFFFFFu, k, nd1 = 0;
            for (k = 0; k < 3u; k++) {
                n[k] = (double)pn[att[1]].origin[k] - pn[att[0]].origin[k];
                c[k] = 0.5 * ((double)pn[att[1]].origin[k] + pn[att[0]].origin[k]);
            }
            l = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            for (k = 0; k < 3u; k++)
                n[k] /= l;
            /* the arm: the ancestor of the right hand two levels up */
            {
                int32_t a = att[0], up = 0;
                while (a >= 0 && up < 2) {
                    a = pn[a].parent;
                    up++;
                }
                if (a > 0 && pn[a].mirror >= 0 && pn[a].mirror != a)
                    arm = (uint32_t)a;
            }
            if (arm == 0xFFFFFFFFu) {
                CHECK(0, "PE4 Sonic: an arm with a partner above the right hand");
            } else {
                for (k = 0; k < nd; k++) {
                    int32_t m = pn[k].mirror;
                    double r[3], d, dd;
                    if (m < 0)
                        continue;
                    d = ((double)pn[k].origin[0] - c[0]) * n[0] + ((double)pn[k].origin[1] - c[1]) * n[1] + ((double)pn[k].origin[2] - c[2]) * n[2];
                    r[0] = pn[k].origin[0] - 2.0 * d * n[0];
                    r[1] = pn[k].origin[1] - 2.0 * d * n[1];
                    r[2] = pn[k].origin[2] - 2.0 * d * n[2];
                    dd = sqrt((r[0] - pn[m].origin[0]) * (r[0] - pn[m].origin[0]) + (r[1] - pn[m].origin[1]) * (r[1] - pn[m].origin[1]) +
                              (r[2] - pn[m].origin[2]) * (r[2] - pn[m].origin[2]));
                    if (dd > rest)
                        rest = dd;
                }
                sa1_character_pose_turn(g_ctx, P, arm, fax, 0.8f);
                sa1_character_pose_mirror(g_ctx, P, arm);
                pn1[0].struct_size = sizeof pn1[0];
                sa1_character_pose_nodes(g_ctx, P, pn1, SA1_POSE_EDIT_MAX_NODES, &nd1);
                for (k = 0; k < nd1; k++) {
                    int32_t m = pn1[k].mirror;
                    double r[3], d, dd;
                    if (m < 0)
                        continue;
                    d = ((double)pn1[k].origin[0] - c[0]) * n[0] + ((double)pn1[k].origin[1] - c[1]) * n[1] + ((double)pn1[k].origin[2] - c[2]) * n[2];
                    r[0] = pn1[k].origin[0] - 2.0 * d * n[0];
                    r[1] = pn1[k].origin[1] - 2.0 * d * n[1];
                    r[2] = pn1[k].origin[2] - 2.0 * d * n[2];
                    dd = sqrt((r[0] - pn1[m].origin[0]) * (r[0] - pn1[m].origin[0]) + (r[1] - pn1[m].origin[1]) * (r[1] - pn1[m].origin[1]) +
                              (r[2] - pn1[m].origin[2]) * (r[2] - pn1[m].origin[2]));
                    if (dd > after)
                        after = dd;
                }
                CHECK(after <= rest + 0.04, "PE4 Sonic's bind pose, node %u turned and mirrored: the two sides' origins reflect within %.4f host units "
                      "(at rest %.4f; 0.01 SA1 units = 0.04 host)", arm, after, rest);
            }
        }
        sa1_character_destroy(g_ctx, P);
    }
    test_pe4_tree();
}
/* ---- PE5 the writer ------------------------------------------------------------------------------------------------------------ */
static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static float rdf(const uint8_t *p)
{
    uint32_t u = rd32(p);
    float f;
    memcpy(&f, &u, 4);
    return f;
}

/* photo 6.2 / 6.4's rules on the bytes; the node keys out (frame 0's): returns NULL when every rule holds, else the first broken */
typedef struct pkey {
    int has_pos, has_rot, has_scl;
    float pos[3], scl[3];
    int32_t ang[3];
} pkey;
static const char *check_saanim(const uint8_t *b, size_t n, uint32_t parts, uint32_t frames, pkey *keys, char *desc, size_t dcap)
{
    uint32_t mo, me, np, md, nf, type, inp, ch, ent, i, c;
    if (n < 32u || n > (16u << 20))
        return "size";
    if (memcmp(b, "SAANIM", 6) != 0 || b[6] != 0)
        return "magic";
    if (b[7] != 2)
        return "version";
    mo = rd32(b + 8);
    me = rd32(b + 12);
    np = rd32(b + 16);
    if (mo % 4u || mo < 20u || (size_t)mo + 12u > n)
        return "motion offset";
    if (me != 0 && (me < mo + 12u || (size_t)me + 8u > n))
        return "metadata offset";
    if ((np & 0x80000000u) || np < 1u || np > 128u || np != parts)
        return "parts";
    md = rd32(b + mo);
    nf = rd32(b + mo + 4);
    type = (uint32_t)b[mo + 8] | ((uint32_t)b[mo + 9] << 8);
    inp = (uint32_t)b[mo + 10] | ((uint32_t)b[mo + 11] << 8);
    if (nf != frames || nf < 2u || nf > 36000u)
        return "frames";
    if (type != 3u && type != 7u)
        return "type";
    ch = type == 7u ? 3u : 2u;
    if ((inp & 0x0Fu) != ch || (inp & ~0xCFu))
        return "inp_fn";
    ent = 8u * ch;
    if (md < 20u || (size_t)md + (size_t)np * ent > n)
        return "part table";
    for (i = 0; i < np; i++) {
        const uint8_t *e = b + md + i * ent;
        memset(&keys[i], 0, sizeof keys[i]);
        for (c = 0; c < ch; c++) {
            uint32_t off = rd32(e + 4u * c), cnt = rd32(e + 4u * ch + 4u * c), k, last = 0;
            if (off == 0)
                continue;
            if (off < 20u || cnt < 2u || cnt > nf || (size_t)off + 16u * (size_t)cnt > n)
                return "a key list outside the file";
            for (k = 0; k < cnt; k++) {
                const uint8_t *q = b + off + 16u * k;
                uint32_t f = rd32(q), j;
                if ((k == 0 && f != 0) || (k > 0 && f <= last) || (k == cnt - 1u && f != nf - 1u))
                    return "a key list's frames";
                last = f;
                for (j = 0; j < 3u; j++) {
                    if (c == 1u) {
                        int32_t a = (int32_t)rd32(q + 4u + 4u * j);
                        if (a > 16777216 || a < -16777216)
                            return "a rotation out of range";
                    } else {
                        float v = rdf(q + 4u + 4u * j);
                        if (!(v == v) || fabsf(v) > (c == 0u ? 100000.0f : 1000.0f))
                            return "a value out of range";
                    }
                }
                if (k == 0) {
                    for (j = 0; j < 3u; j++) {
                        if (c == 0u)
                            keys[i].pos[j] = rdf(q + 4u + 4u * j);
                        else if (c == 1u)
                            keys[i].ang[j] = (int32_t)rd32(q + 4u + 4u * j);
                        else
                            keys[i].scl[j] = rdf(q + 4u + 4u * j);
                    }
                }
            }
            if (c == 0u)
                keys[i].has_pos = 1;
            else if (c == 1u)
                keys[i].has_rot = 1;
            else
                keys[i].has_scl = 1;
        }
    }
    desc[0] = 0;
    if (me) {
        size_t o = me;
        int guard = 0;
        while (o + 8u <= n && guard++ < 64) {
            uint32_t sz = rd32(b + o + 4);
            if (memcmp(b + o, "END", 3) == 0)
                break;
            if (o + 8u + sz > n)
                return "chunks";
            if (memcmp(b + o, "DESC", 4) == 0) {
                size_t k, m = 0;
                for (k = 0; k < sz && m + 1 < dcap; k++)
                    if (b[o + 8 + k] >= 32 && b[o + 8 + k] < 127)
                        desc[m++] = (char)b[o + 8 + k];
                desc[m] = 0;
            }
            if (memcmp(b + o, "LABL", 4) == 0)
                return "a LABL chunk";
            o += 8u + sz;
        }
    }
    return NULL;
}

/* the file's frame-0 pose chained (model space, SA1) -> host, against the layer's node origins */
static double chain_check(int32_t kind, int32_t object, const pkey *keys, const sa1_pose_node *pn, uint32_t nd, const float host_pos[3], float yaw)
{
    const sa1_charset *cs = &g_ctx->chars[kind];
    const sa1_object *o = &SA1_VEC(cs->objects, sa1_object)[object];
    static double W[SA1_POSE_EDIT_MAX_NODES][12];
    uint32_t i;
    double worst = 0.0, a = PI + (double)yaw, ca = cos(a), sa = sin(a);
    for (i = 0; i < nd && i < o->num_nodes; i++) {
        const sa1_node *n = &o->nodes[i];
        double L[12], r[9], t[3], s[3];
        int32_t ang[3], k, j;
        uint32_t fl = n->flags;
        for (k = 0; k < 3; k++) {
            t[k] = keys[i].has_pos ? keys[i].pos[k] : ((fl & SA1_EVAL_UNIT_POS) ? 0.0 : n->pos[k]);
            s[k] = keys[i].has_scl ? keys[i].scl[k] : ((fl & SA1_EVAL_UNIT_SCL) ? 1.0 : n->scl[k]);
            ang[k] = keys[i].has_rot ? keys[i].ang[k] : ((fl & SA1_EVAL_UNIT_ANG) ? 0 : n->ang[k]);
        }
        sa1_pose_rest_rotation(fl & ~(uint32_t)SA1_EVAL_UNIT_ANG, ang, r);
        for (k = 0; k < 3; k++) {
            for (j = 0; j < 3; j++)
                L[4 * k + j] = r[3 * k + j] * s[j];
            L[4 * k + 3] = t[k];
        }
        if (n->parent >= 0) {
            const double *P = W[n->parent];
            for (k = 0; k < 3; k++) {
                for (j = 0; j < 4; j++)
                    W[i][4 * k + j] = P[4 * k] * L[j] + P[4 * k + 1] * L[4 + j] + P[4 * k + 2] * L[8 + j] + (j == 3 ? P[4 * k + 3] : 0.0);
            }
        } else {
            memcpy(W[i], L, sizeof L);
        }
        {
            float w[3], h[3];
            double dx, dy, dz, d;
            /* the CPU evaluator's root: Ry(pi + yaw), then host space at the puppet's position */
            w[0] = (float)(ca * W[i][3] + sa * W[i][11]);
            w[1] = (float)W[i][7];
            w[2] = (float)(-sa * W[i][3] + ca * W[i][11]);
            sa1_to_host_point(g_ctx, w, h);
            dx = h[0] + host_pos[0] - pn[i].origin[0];
            dy = h[1] + host_pos[1] - pn[i].origin[1];
            dz = h[2] + host_pos[2] - pn[i].origin[2];
            d = sqrt(dx * dx + dy * dy + dz * dz);
            if (d > worst)
                worst = d;
        }
    }
    return worst;
}

/* the models the game swapped into its copy of character A's main body: a node's model in the arena (the capture's guest reader, at
   the node's address + 4) that is not the charset's (a head's morph copy, whose points the game rewrites itself). Returns how many */
static uint32_t swapped_models(sa1_character_id A, int32_t kind, uint32_t *out, uint32_t cap_n)
{
    const sa1_charset *cs = &g_ctx->chars[kind];
    const sa1_object *mo = &SA1_VEC(cs->objects, sa1_object)[cs->main_object];
    sa1_capture *cap = sa1_character_capture(g_ctx, A);
    uint32_t i, n = 0;
    for (i = 0; cap != NULL && i < mo->num_nodes && n < cap_n; i++) {
        const uint8_t *q = sa1_capture_read(cap, mo->nodes[i].addr + 4u, 4u);
        int32_t mi = mo->nodes[i].model;
        uint32_t live = q != NULL ? sa1_rd32(q) & 0x1FFFFFFFu : 0u;
        if (live != 0u && (mi < 0 || live != (SA1_VEC(cs->models, sa1_model)[mi].addr & 0x1FFFFFFFu)))
            out[n++] = live;
    }
    return n;
}

/* the index of model `addr` among the models of A's last pair (-1: not drawn) and, with sw, its source triangles marked; call with
   no layer on */
static int32_t drawn_index(sa1_character_id A, uint32_t addr, uint8_t *sw, uint32_t cap_t)
{
    sa1pe_view v;
    uint32_t k, t;
    if (sa1pe_view_of(g_ctx, A, &v) != SA1_OK || v.cur == NULL)
        return -1;
    for (k = 0; k < v.cur->nn; k++) {
        uint32_t a = v.cur->node_v[2u * k], b = a + v.cur->node_v[2u * k + 1u];
        if ((v.cur->node_model[k] & 0x1FFFFFFFu) != (addr & 0x1FFFFFFFu) || (v.cur->node_fl[k] & (SA1_NODE_FADE | SA1_NODE_SHADOW)))
            continue;
        for (t = 0; sw != NULL && t < v.base_src_tris && t < cap_t; t++)
            if (v.cur->idx[3u * t] >= a && v.cur->idx[3u * t] < b)
                sw[t] = 1u;
        return (int32_t)k;
    }
    return -1;
}
/* PE5 played (gsa1_100_photo.md 10 PE5: "played on the same kind through the CPU pose they give the edited pose within 0.01 units
   (parts bent by a display or by a morph listed)"): a world Sonic standing, PE5's five turns, the 60-frame file loaded and played as
   b2-p1's MOTION step with no bridge; 20 pairs on, the layer begun on what is drawn: each node's origin against the edited pose's,
   both from the root, within 0.04 host units (0.01 SA1 units); the drawn mesh against the edited render within 0.04 host units but
   for the models the game swapped into its copy of the body, whose points it rewrites itself (a head's morph copy: listed); the
   nodes and the draws outside listed */
static void test_pe5_play(void)
{
    static uint8_t buf[65536], s_sw[60000];
    static sa1_pose_node e[SA1_POSE_EDIT_MAX_NODES], q[SA1_POSE_EDIT_MAX_NODES];
    sa1_character_id A = make(&g_bodies[B_SONIC], 0.0f);
    sa1_motion_id mid = 0;
    sa1_motion_info mi;
    sa1_status st = SA1_ERR_NOT_FOUND;
    sa1_state_ex x;
    rcopy ce;
    size_t len = 0;
    uint32_t nd = 0, nq = 0, k, out = 0, nsw = 0, tsw = 0;
    double worst = 0.0, mesh = -1.0, mesh_sw = 0.0, frame_d = 0.0;
    uint32_t swm[8];
    int32_t ke[8];
    float fe[8][12];
    char list[600], dlist[600];
    int p, at = 0, dat = 0, playing = 0;
    memset(&ce, 0, sizeof ce);
    memset(&mi, 0, sizeof mi);
    mi.struct_size = sizeof mi;
    list[0] = 0;
    dlist[0] = 0;
    if (A) {
        for (p = 0; p < 30; p++)
            tick_buttons(A, 0u);
        nsw = swapped_models(A, SA1_CHAR_SONIC, swm, 8u);
        for (k = 0; k < nsw; k++)
            ke[k] = drawn_index(A, swm[k], NULL, 0u);
        if (sa1_character_pose_begin(g_ctx, A) == SA1_OK) {
            const sa1_render *r = NULL;
            e[0].struct_size = sizeof e[0];
            sa1_character_pose_nodes(g_ctx, A, e, SA1_POSE_EDIT_MAX_NODES, &nd);
            for (k = 0; k < 5u && nd; k++) {
                float ax[3] = { 0.5f - 0.2f * (float)k, 1.0f, 0.3f * (float)k };
                sa1_character_pose_turn(g_ctx, A, (7u + 11u * k) % nd, ax, 0.4f + 0.15f * (float)k);
            }
            sa1_character_pose_nodes(g_ctx, A, e, SA1_POSE_EDIT_MAX_NODES, &nd);
            if (sa1_character_render(g_ctx, A, 1.0f, &r) == SA1_OK && r)
                rc_take(&ce, r);
            {
                /* the swapped models' frames as edited (the layer's geometry: a drawn model's matrix with its node's turn) */
                const sa1_geometry *g = NULL;
                sa1_character_geometry(g_ctx, A, &g);
                for (k = 0; k < nsw; k++)
                    if (g && g->node_matrices && ke[k] >= 0 && (uint32_t)ke[k] < g->num_nodes)
                        memcpy(fe[k], g->node_matrices + 12u * (uint32_t)ke[k], sizeof fe[k]);
            }
            st = sa1_character_pose_motion(g_ctx, A, 60u, buf, sizeof buf, &len);
            sa1_character_pose_end(g_ctx, A);
        }
        if (st == SA1_OK)
            st = sa1_motion_load(g_ctx, buf, len, &mid, &mi);
        if (st == SA1_OK) {
            sa1_emote_step s;
            sa1_emote_ex ex;
            s.source = SA1_EMOTE_MOTION;
            s.index = mid;
            s.play = SA1_EMOTE_PLAY_LOOP;
            s.speed = 1.0f;
            s.link = 0;
            memset(&ex, 0, sizeof ex);
            ex.struct_size = sizeof ex;
            ex.count = 1;
            ex.steps = &s;
            ex.link = 0;
            ex.motion_fps = 60.0f;
            st = sa1_character_emote_ex(g_ctx, A, &ex);
        }
        if (st == SA1_OK) {
            const sa1_render *r = NULL;
            for (p = 0; p < 20; p++)
                tick_buttons(A, 0u);
            state_of(A, &x);
            playing = x.emote_state == SA1_EMOTE_STATE_PLAYING;
            memset(s_sw, 0, sizeof s_sw);
            for (k = 0; k < nsw; k++) {
                /* the swapped models' frames as the game draws the file: against the edited ones */
                int32_t kp = drawn_index(A, swm[k], s_sw, (uint32_t)sizeof s_sw);
                sa1pe_view hv;
                uint32_t j;
                if (kp < 0 || ke[k] < 0 || sa1pe_view_of(g_ctx, A, &hv) != SA1_OK || hv.cur == NULL) {
                    frame_d = 1e30;
                    continue;
                }
                for (j = 0; j < 12u; j++) {
                    double d = fabs((double)hv.cur->node_mtx[12u * (uint32_t)kp + j] - (double)fe[k][j]);
                    if (d > frame_d)
                        frame_d = d;
                }
            }
            if (sa1_character_render(g_ctx, A, 1.0f, &r) == SA1_OK && r && ce.pos && r->num_triangles == ce.nt) {
                uint32_t t, j, d3;
                mesh = 0.0;
                for (t = 0; t < ce.nt; t++) {
                    int sw = t < (uint32_t)sizeof s_sw && s_sw[t];
                    tsw += sw != 0;
                    for (j = 0; j < 9u; j++) {
                        double d2 = fabs((double)ce.pos[9u * t + j] - (double)r->positions[9u * t + j]);
                        if (sw && d2 > mesh_sw)
                            mesh_sw = d2;
                        else if (!sw && d2 > mesh)
                            mesh = d2;
                    }
                }
                for (d3 = 0; d3 < r->num_draws; d3++) {
                    const sa1_draw *dw = &r->draws[d3];
                    double dm = 0.0;
                    if (dw->prim != SA1_PRIM_TRIANGLES)
                        continue;
                    for (j = 9u * dw->first; j < 9u * (dw->first + dw->count) && j < 9u * ce.nt; j++) {
                        double d2 = fabs((double)ce.pos[j] - (double)r->positions[j]);
                        if (d2 > dm)
                            dm = d2;
                    }
                    if (dm > 0.04 && dat < (int)sizeof dlist - 64)
                        dat += snprintf(dlist + dat, sizeof dlist - (size_t)dat, " d%u (%u triangles%s) %.4f", (unsigned)d3, (unsigned)dw->count,
                                        dw->first < (uint32_t)sizeof s_sw && s_sw[dw->first] ? ", a model the game swapped in" : "", dm);
                }
            }
            st = sa1_character_pose_begin(g_ctx, A);
            if (st == SA1_OK) {
                q[0].struct_size = sizeof q[0];
                sa1_character_pose_nodes(g_ctx, A, q, SA1_POSE_EDIT_MAX_NODES, &nq);
                sa1_character_pose_end(g_ctx, A);
            }
        }
    }
    if (st == SA1_OK && nq == nd && nd > 0) {
        for (k = 0; k < nd; k++) {
            double d = 0.0, c;
            uint32_t j;
            for (j = 0; j < 3u; j++) {
                c = ((double)q[k].origin[j] - q[0].origin[j]) - ((double)e[k].origin[j] - e[0].origin[j]);
                d += c * c;
            }
            d = sqrt(d);
            if (d > worst)
                worst = d;
            if (d > 0.04) {
                out++;
                if (at < (int)sizeof list - 48)
                    at += snprintf(list + at, sizeof list - (size_t)at, "%s%u%s %.3f", out > 1 ? ", " : "", (unsigned)k,
                                   (e[k].flags & SA1_POSE_NODE_DRAWN) ? "" : " (not drawn)", d);
            }
        }
    }
    printf("  info  PE5 played: the nodes outside 0.04 host units: %s; the draws outside:%s\n", out ? list : "none", dat ? dlist : " none");
    CHECK(st == SA1_OK && playing && nq == nd && nd > 0 && out == 0 && mesh >= 0.0 && mesh <= 0.04 && frame_d <= 0.04, "PE5 the 60-frame "
          "file played on a world Sonic as b2-p1's MOTION step (%u bytes, %u parts, %s; the CPU pose): its drawn node origins give the "
          "edited pose's within %.5f host units (0.04 = 0.01 SA1 units; %u nodes outside); the drawn mesh within %.5f of the edited render "
          "but for the %u model(s) the game swapped in and rewrites: their frames within %.5f, their points (%u triangles) within %.5f: the "
          "game's own morph, listed%s%s", (unsigned)len, (unsigned)mi.parts, playing ? "playing" : "NOT playing", worst, (unsigned)out, mesh,
          (unsigned)nsw, frame_d, (unsigned)tsw, mesh_sw, st == SA1_OK ? "" : "; the calls: ", st == SA1_OK ? "" : sa1_last_error(g_ctx));
    free(ce.pos);
    free(ce.nrm);
    if (A)
        sa1_character_destroy(g_ctx, A);
    if (mid)
        sa1_motion_free(g_ctx, mid);
}
static void test_pe5(void)
{
    static const uint32_t frames[3] = { 2u, 60u, 600u };
    sa1_character_id P = make_puppet(SA1_CHAR_SONIC);
    sa1_pose_node pn[SA1_POSE_EDIT_MAX_NODES];
    pkey keys[SA1_POSE_EDIT_MAX_NODES];
    uint32_t nd = 0, i, k;
    float zero[3] = { 0.0f, 0.0f, 0.0f };
    int32_t obj = puppet_object(SA1_CHAR_SONIC, 0, 0);
    printf("PE5 the writer\n");
    if (!P || pose_puppet(P, 0, 5.0f, 0) != SA1_OK || sa1_character_pose_begin(g_ctx, P) != SA1_OK) {
        CHECK(0, "PE5 a Sonic puppet posed and begun: %s", sa1_last_error(g_ctx));
        return;
    }
    pn[0].struct_size = sizeof pn[0];
    sa1_character_pose_nodes(g_ctx, P, pn, SA1_POSE_EDIT_MAX_NODES, &nd);
    {
        /* the unedited pose first: the file chained gives the drawn node origins */
        uint8_t *b = (uint8_t *)malloc(1u << 20);
        size_t len = 0;
        char desc[160];
        const char *why;
        sa1_status st = sa1_character_pose_motion(g_ctx, P, 2u, b, 1u << 20, &len);
        why = st == SA1_OK ? check_saanim(b, len, nd, 2u, keys, desc, sizeof desc) : "not written";
        CHECK(st == SA1_OK && why == NULL, "PE5 the unedited pose written (%u bytes): %s", (unsigned)len, why ? why : "every rule of photo 6.4 holds");
        if (why == NULL) {
            double w = chain_check(SA1_CHAR_SONIC, obj, keys, pn, nd, zero, 0.0f);
            CHECK(w <= 0.04, "PE5 its keys chained give the drawn node origins within %.5f host units (0.04 = 0.01 SA1 units)", w);
        }
        free(b);
    }
    /* turns on five nodes */
    for (k = 0; k < 5u; k++) {
        float ax[3] = { 0.5f - 0.2f * (float)k, 1.0f, 0.3f * (float)k };
        sa1_character_pose_turn(g_ctx, P, (7u + 11u * k) % nd, ax, 0.4f + 0.15f * (float)k);
    }
    sa1_character_pose_nodes(g_ctx, P, pn, SA1_POSE_EDIT_MAX_NODES, &nd);
    for (i = 0; i < 3u; i++) {
        size_t len = 0, need = 0;
        uint8_t *b;
        char desc[160];
        const char *why;
        sa1_status st = sa1_character_pose_motion(g_ctx, P, frames[i], NULL, 0, &need);
        b = (uint8_t *)malloc(need ? need : 1u);
        if (st == SA1_ERR_BUFFER_TOO_SMALL)
            st = sa1_character_pose_motion(g_ctx, P, frames[i], b, need, &len);
        why = st == SA1_OK ? check_saanim(b, len, nd, frames[i], keys, desc, sizeof desc) : "not written";
        CHECK(st == SA1_OK && why == NULL && len == need, "PE5 %u frames: %u bytes (asked %u), %s; DESC \"%s\"", (unsigned)frames[i], (unsigned)len,
              (unsigned)need, why ? why : "every rule of photo 6.4 holds", why ? "" : desc);
        if (why == NULL) {
            double w = chain_check(SA1_CHAR_SONIC, obj, keys, pn, nd, zero, 0.0f);
            CHECK(w <= 0.04, "PE5 %u frames: the keys chained give the edited pose's node origins within %.5f host units", (unsigned)frames[i], w);
            g_det = fnv(g_det, b, len);
            if (i == 0)
                printf("  info  PE5 Sonic's pose file: %u bytes (%u parts)\n", (unsigned)len, (unsigned)nd);
#if defined(SA1_API_MOTION)
            {
                sa1_motion_id m = 0;
                sa1_motion_info mi;
                sa1_status ls;
                memset(&mi, 0, sizeof mi);
                mi.struct_size = sizeof mi;
                ls = sa1_motion_load(g_ctx, b, len, &m, &mi);
                if (ls == SA1_ERR_NOT_IMPLEMENTED) {
                    printf("  info  PE5 sa1_motion_load is not real in this build yet (b2-p1's parser): %s\n", sa1_last_error(g_ctx));
                } else {
                    uint32_t warn = 0;
                    sa1_status fs = ls == SA1_OK ? sa1_motion_fits(g_ctx, m, SA1_CHAR_SONIC, &warn) : ls;
                    CHECK(ls == SA1_OK && mi.parts == nd && mi.frames == frames[i] && fs == SA1_OK, "PE5 %u frames: sa1_motion_load takes it (%s; %u "
                          "parts, %u frames, type %u, \"%s\"), sa1_motion_fits on Sonic %s (warn %u)", (unsigned)frames[i], sa1_status_string(ls),
                          (unsigned)mi.parts, (unsigned)mi.frames, (unsigned)mi.type, mi.description, sa1_status_string(fs), (unsigned)warn);
                    if (ls == SA1_OK)
                        sa1_motion_free(g_ctx, m);
                }
            }
#endif
        }
        free(b);
    }
    {
        uint8_t small[16];
        size_t len = 0;
        sa1_status a = sa1_character_pose_motion(g_ctx, P, 1u, small, sizeof small, &len);
        sa1_status b2 = sa1_character_pose_motion(g_ctx, P, 601u, small, sizeof small, &len);
        sa1_status c2 = sa1_character_pose_motion(g_ctx, P, 2u, small, sizeof small, &len);
        CHECK(a == SA1_ERR_INVALID_ARGUMENT && b2 == SA1_ERR_INVALID_ARGUMENT && c2 == SA1_ERR_BUFFER_TOO_SMALL && len > 16u,
              "PE5 1 and 601 frames refused (%s, %s); a small buffer: %s with the size %u", sa1_status_string(a), sa1_status_string(b2),
              sa1_status_string(c2), (unsigned)len);
    }
    sa1_character_destroy(g_ctx, P);
    test_pe5_play();
}
/* ---- PE6 the bodies and the refusals --------------------------------------------------------------------------------------------- */
static uint32_t corners_moved(const rcopy *c, const sa1_render *r)
{
    uint32_t n = 0, t;
    if (r->num_triangles != c->nt)
        return 0xFFFFFFFFu;
    for (t = 0; t < 3u * c->nt; t++)
        if (memcmp(c->pos + 3u * t, r->positions + 3u * t, 12) != 0)
            n++;
    return n;
}

static void test_pe6(void)
{
    static const int bodies[9] = { B_METAL, B_MECHA, B_MECHA_PLANT, B_MECHA_NOPLANT, B_SUPER, B_TAILS, B_EGGMAN, B_TIKAL, B_GENERAL };
    rcopy c0;
    int bi;
    memset(&c0, 0, sizeof c0);
    printf("PE6 the bodies and the refusals\n");
    for (bi = 0; bi < 9; bi++) {
        const body *bd = &g_bodies[bodies[bi]];
        sa1_character_id A = make(bd, 0.0f);
        int p, tries = 0, okn = 0, flown_ok = 0, remap_ok = 0, balls = 0;
        uint32_t moved_min = 0xFFFFFFFFu;
        sa1k_char *sc;
        if (!A) {
            CHECK(0, "PE6 %s: created", bd->name);
            continue;
        }
        sc = sa1k_char_of(g_ctx, A);
        for (p = 0; p < 600; p++) {
            const sa1_render *r = NULL;
            float ax[3] = { 0.0f, 1.0f, 0.2f };
            uint32_t mv, nd = 0;
            sa1_state_ex x;
            tick_p(A, p);
            if (p % 40 != 39)
                continue;
            memset(&x, 0, sizeof x);
            x.struct_size = sizeof x;
            sa1_character_state_ex(g_ctx, A, &x);
            sa1_character_render(g_ctx, A, 1.0f, &r);
            rc_take(&c0, r);
            tries++;
            if (sa1_character_pose_begin(g_ctx, A) != SA1_OK)
                continue;
            {
                /* the drawn node with the most drawn nodes below it; a moment with none drawn (a ball: no limbs) is skipped */
                static sa1_pose_node q[SA1_POSE_EDIT_MAX_NODES];
                uint32_t k, bestn = 0, best = 0;
                q[0].struct_size = sizeof q[0];
                sa1_character_pose_nodes(g_ctx, A, q, SA1_POSE_EDIT_MAX_NODES, &nd);
                for (k = 0; k < nd; k++) {
                    uint32_t j, n = 0;
                    if (!(q[k].flags & SA1_POSE_NODE_DRAWN))
                        continue;
                    for (j = 0; j < nd; j++) {
                        int32_t a = (int32_t)j;
                        while (a >= 0 && a != (int32_t)k)
                            a = q[a].parent;
                        n += a == (int32_t)k && (q[j].flags & SA1_POSE_NODE_DRAWN);
                    }
                    if (n > bestn) {
                        bestn = n;
                        best = k;
                    }
                }
                if (bestn == 0) {
                    balls++;
                    tries--;
                    sa1_character_pose_end(g_ctx, A);
                    continue;
                }
                sa1_character_pose_turn(g_ctx, A, best, ax, 0.9f);
            }
            sa1_character_render(g_ctx, A, 0.5f, &r);
            mv = corners_moved(&c0, r);
            if (mv != 0xFFFFFFFFu && mv < moved_min)
                moved_min = mv;
            if (mv > 0u && mv != 0xFFFFFFFFu) {
                okn++;
                if (sc && sa1k_flying(sc))
                    flown_ok++;
                if ((bodies[bi] == B_MECHA || bodies[bi] == B_MECHA_PLANT || bodies[bi] == B_MECHA_NOPLANT) && (x.action == 12 || x.action == 13))
                    remap_ok++;
            }
            sa1_character_pose_end(g_ctx, A);
        }
        CHECK(okn == tries && tries >= 10, "PE6 %s: a turn of its most connected drawn node moves the drawn figure at %d of %d moments (the fewest "
              "corners moved %u; %d moments with nothing drawn to turn, a ball)%s", bd->name, okn, tries, (unsigned)moved_min, balls,
              bodies[bi] == B_METAL ? " (Metal Sonic's parts follow it)" : "");
        if (bodies[bi] == B_METAL)
            printf("  info  PE6 Metal Sonic: %d of those moments in a flown row (RY.8)\n", flown_ok);
        if (bodies[bi] == B_MECHA || bodies[bi] == B_MECHA_PLANT || bodies[bi] == B_MECHA_NOPLANT)
            printf("  info  PE6 %s: %d of those moments in rows 12 / 13 (RY.8)\n", bd->name, remap_ok);
        sa1_character_destroy(g_ctx, A);
    }
    free(c0.pos);
    free(c0.nrm);
    /* a file skin made from numbers (RY.8): at moments in play every pose call is refused (begin and the writer included), no layer is
       kept and the output is the drawn one; end with no layer is SA1_OK */
    if (g_have_fskin) {
        body fb = { "a file skin", SA1_CHAR_SONIC, SA1_CREATE_SKIN, 0, &g_fskin, -1 };
        sa1_character_id F = make(&fb, 0.0f);
        int p, moments = 0, bad = 0;
        sa1_status sb = SA1_OK, sx[7] = { SA1_OK, SA1_OK, SA1_OK, SA1_OK, SA1_OK, SA1_OK, SA1_OK };
        if (F) {
            static uint8_t mbuf[65536];
            for (p = 0; p < 400; p++) {
                const sa1_render *r = NULL;
                float ax[3] = { 0.0f, 1.0f, 0.2f }, q[4] = { 0.0f, 0.0f, 0.38268343f, 0.92387953f };
                uint32_t h0, h1, cnt = 0, k;
                size_t len = 0;
                tick_p(F, p + 100);
                if (p % 40 != 39)
                    continue;
                sa1_character_render(g_ctx, F, 1.0f, &r);
                h0 = hash_render(r);
                sb = sa1_character_pose_begin(g_ctx, F);
                sx[0] = sa1_character_pose_turn(g_ctx, F, 1u, ax, 0.9f);
                sx[1] = sa1_character_pose_set(g_ctx, F, 1u, q);
                sx[2] = sa1_character_pose_mirror(g_ctx, F, SA1_POSE_ALL);
                sx[3] = sa1_character_pose_reset(g_ctx, F, SA1_POSE_ALL);
                sx[4] = sa1_character_pose_nodes(g_ctx, F, NULL, 0, &cnt);
                sx[5] = sa1_character_pose_motion(g_ctx, F, 2u, mbuf, sizeof mbuf, &len);
                sx[6] = sa1_character_pose_end(g_ctx, F);
                sa1_character_render(g_ctx, F, 1.0f, &r);
                h1 = hash_render(r);
                moments++;
                for (k = 0; k < 6; k++)
                    bad += sx[k] != SA1_ERR_UNSUPPORTED;
                bad += sb != SA1_ERR_UNSUPPORTED || sx[6] != SA1_OK || len != 0 || h0 == 0 || h0 != h1;
            }
            CHECK(moments == 10 && bad == 0, "PE6 a file skin made from numbers: at %d moments in play begin %s, turn %s, set %s, mirror %s, "
                  "reset %s, nodes %s, the writer %s, end %s; no layer kept, the output the drawn one (%d differ)", moments,
                  sa1_status_string(sb), sa1_status_string(sx[0]), sa1_status_string(sx[1]), sa1_status_string(sx[2]),
                  sa1_status_string(sx[3]), sa1_status_string(sx[4]), sa1_status_string(sx[5]), sa1_status_string(sx[6]), bad);
            sa1_character_destroy(g_ctx, F);
        } else {
            CHECK(0, "PE6 the file skin made from numbers is created");
        }
    } else {
        CHECK(0, "PE6 the file skin made from numbers is built");
    }
    /* a puppet, and every refusal keeping nothing */
    {
        sa1_character_id P = make_puppet(SA1_CHAR_KNUCKLES), none = 0x7FFF7FFF;
        sa1_pose_node a0[SA1_POSE_EDIT_MAX_NODES], a1[SA1_POSE_EDIT_MAX_NODES];
        uint32_t nd = 0, nd1 = 0, unp = 0xFFFFFFFFu, k;
        float ax[3] = { 1.0f, 0.0f, 0.0f }, zero[3] = { 0.0f, 0.0f, 0.0f }, nanv = (float)NAN, infax[3] = { (float)INFINITY, 0.0f, 0.0f };
        float qn[4] = { 0.0f, 0.0f, 0.0f, 0.0f }, qnan[4] = { 0.0f, (float)NAN, 0.0f, 1.0f };
        sa1_status s0, s1, s2, s3, s4, s5, s6, s7, s8, s9;
        if (!P || pose_puppet(P, 0, 2.0f, 0) != SA1_OK) {
            CHECK(0, "PE6 a Knuckles puppet");
            return;
        }
        s0 = sa1_character_pose_turn(g_ctx, P, 1u, ax, 0.5f);
        s9 = sa1_character_pose_begin(g_ctx, none);
        CHECK(s0 == SA1_ERR_UNSUPPORTED && s9 == SA1_ERR_NOT_FOUND, "PE6 a turn with no layer: %s; begin on no character: %s", sa1_status_string(s0),
              sa1_status_string(s9));
        CHECK(sa1_character_pose_begin(g_ctx, P) == SA1_OK, "PE6 a puppet begins");
        sa1_character_pose_turn(g_ctx, P, 3u, ax, 0.5f);
        a0[0].struct_size = sizeof a0[0];
        sa1_character_pose_nodes(g_ctx, P, a0, SA1_POSE_EDIT_MAX_NODES, &nd);
        for (k = 0; k < nd; k++)
            if (a0[k].mirror < 0) {
                unp = k;
                break;
            }
        s1 = sa1_character_pose_turn(g_ctx, P, nd, ax, 0.5f);
        s2 = sa1_character_pose_turn(g_ctx, P, 2u, zero, 0.5f);
        s3 = sa1_character_pose_turn(g_ctx, P, 2u, ax, nanv);
        s4 = sa1_character_pose_turn(g_ctx, P, 2u, infax, 0.5f);
        s5 = sa1_character_pose_set(g_ctx, P, 2u, qn);
        s6 = sa1_character_pose_set(g_ctx, P, 2u, qnan);
        s7 = sa1_character_pose_set(g_ctx, P, nd + 5u, qn);
        s8 = unp != 0xFFFFFFFFu ? sa1_character_pose_mirror(g_ctx, P, unp) : SA1_ERR_UNSUPPORTED;
        a1[0].struct_size = sizeof a1[0];
        sa1_character_pose_nodes(g_ctx, P, a1, SA1_POSE_EDIT_MAX_NODES, &nd1);
        CHECK(s1 == SA1_ERR_NOT_FOUND && s2 == SA1_ERR_INVALID_ARGUMENT && s3 == SA1_ERR_INVALID_ARGUMENT && s4 == SA1_ERR_INVALID_ARGUMENT &&
              s5 == SA1_ERR_INVALID_ARGUMENT && s6 == SA1_ERR_INVALID_ARGUMENT && s7 == SA1_ERR_NOT_FOUND && s8 == SA1_ERR_UNSUPPORTED &&
              nd1 == nd && memcmp(a0, a1, sizeof(sa1_pose_node) * nd) == 0,
              "PE6 refusals keep nothing: a node out of range %s, a zero axis %s, a NaN angle %s, an infinite axis %s, a zero quaternion %s, a NaN one %s, "
              "set out of range %s, mirror without a partner (node %d) %s; the nodes unchanged", sa1_status_string(s1), sa1_status_string(s2),
              sa1_status_string(s3), sa1_status_string(s4), sa1_status_string(s5), sa1_status_string(s6), sa1_status_string(s7),
              (int)(unp == 0xFFFFFFFFu ? -1 : (int)unp), sa1_status_string(s8));
        CHECK(sa1_character_pose_end(g_ctx, P) == SA1_OK && sa1_character_pose_nodes(g_ctx, P, NULL, 0, &nd1) == SA1_ERR_UNSUPPORTED,
              "PE6 end: no layer is left");
        sa1_character_destroy(g_ctx, P);
    }
}

/* ---- PE7 the fuzz ---------------------------------------------------------------------------------------------------------------- */
static uint32_t g_rng = 12345u;
static uint32_t rnd(void)
{
    g_rng = g_rng * 1664525u + 1013904223u;
    return g_rng >> 8;
}
static float frnd(void)
{
    return (float)(rnd() % 20001u) / 10000.0f - 1.0f;
}

/* one fuzz run: 10 cycles of 2,000 operations, each on 3 characters made at its start and destroyed at its end; layer: the pose calls
   take part; destroys: a character is also destroyed and made again within the cycle (5 in 100). live[c]: the live bytes after cycle c,
   every character gone (any growth from cycle to cycle is memory kept by something) */
static void fuzz_run(int layer, int destroys, long long live[10], int *faults, int *after_tick_bad, long *ops)
{
    static const int bodies[3] = { B_SONIC, B_METAL, B_TAILS };
    sa1_character_id C[3];
    int i, cyc, p[3] = { 0, 0, 0 };
    g_rng = 12345u;
    for (cyc = 0; cyc < 10; cyc++) {
        int op;
        for (i = 0; i < 3; i++) {
            C[i] = make(&g_bodies[bodies[i]], 300.0f * (float)i);
            p[i] = 0;
        }
        for (op = 0; op < 2000; op++, (*ops)++) {
            int w = (int)(rnd() % 3u);
            uint32_t r = rnd() % 100u, cnt = 0, node;
            float ax[3], ang;
            sa1_status st = SA1_OK;
            sa1_character_pose_nodes(g_ctx, C[w], NULL, 0, &cnt);
            node = cnt ? rnd() % (cnt + 2u) : rnd() % 4u;
            ax[0] = frnd();
            ax[1] = frnd();
            ax[2] = frnd();
            if (rnd() % 50u == 0)
                ax[0] = ax[1] = ax[2] = 0.0f;
            ang = 3.0f * frnd();
            if (rnd() % 97u == 0)
                ang = (float)NAN;
            if (!layer && r < 68)
                r = 68u + r % 27u;          /* the control: ticks and renders only (and the destroys) */
            if (r < 15) {
                st = sa1_character_pose_begin(g_ctx, C[w]);
            } else if (r < 45) {
                st = sa1_character_pose_turn(g_ctx, C[w], node, ax, ang);
            } else if (r < 52) {
                float q[4] = { frnd(), frnd(), frnd(), frnd() };
                st = sa1_character_pose_set(g_ctx, C[w], node, q);
            } else if (r < 58) {
                st = sa1_character_pose_mirror(g_ctx, C[w], rnd() % 4u == 0 ? SA1_POSE_ALL : node);
            } else if (r < 63) {
                st = sa1_character_pose_reset(g_ctx, C[w], rnd() % 3u == 0 ? SA1_POSE_ALL : node);
            } else if (r < 68) {
                st = sa1_character_pose_end(g_ctx, C[w]);
            } else if (r < 78) {
                uint32_t n2 = 0;
                if (tick_p(C[w], p[w]++ % 600) != SA1_OK)
                    (*faults)++;
                if (sa1_character_pose_nodes(g_ctx, C[w], NULL, 0, &n2) != SA1_ERR_UNSUPPORTED)
                    (*after_tick_bad)++;
            } else if (r < 90) {
                const sa1_render *rr = NULL;
                const sa1_geometry *gg = NULL;
                sa1_character_render(g_ctx, C[w], frnd() * 0.5f + 0.5f, &rr);
                sa1_character_geometry(g_ctx, C[w], &gg);
                if (rr == NULL || gg == NULL)
                    (*faults)++;
            } else if (r < 95) {
                static uint8_t buf[65536];
                size_t len = 0;
                if (layer)
                    st = sa1_character_pose_motion(g_ctx, C[w], 2u + rnd() % 600u, buf, sizeof buf, &len);
            } else if (destroys) {
                sa1_character_destroy(g_ctx, C[w]);
                C[w] = make(&g_bodies[bodies[w]], 300.0f * (float)w);
                p[w] = 0;
            }
            (void)st;
        }
        for (i = 0; i < 3; i++) {
            sa1_character_pose_end(g_ctx, C[i]);
            sa1_character_destroy(g_ctx, C[i]);
        }
        live[cyc] = g_live;
    }
}

static int grows(const long long live[10])
{
    int c, n = 0;
    for (c = 2; c < 10; c++)
        if (live[c] > live[1] + 65536)
            n++;
    return n;
}

static void test_pe7(void)
{
    long long a[10], b[10], c[10];
    int fa = 0, ta = 0, fb = 0, tb = 0, fc = 0, tc = 0;
    long oa = 0, ob = 0, oc = 0;
    printf("PE7 a fuzz of 20,000 operations on 3 characters (Sonic, Metal Sonic, Tails)\n");
    g_quiet = 1;
    fuzz_run(1, 0, a, &fa, &ta, &oa);
    fuzz_run(0, 1, b, &fb, &tb, &ob);
    fuzz_run(1, 1, c, &fc, &tc, &oc);
    g_quiet = 0;
    CHECK(fa == 0 && ta == 0 && grows(a) == 0, "PE7 %ld operations with the pose calls: %d faults, %d layers left after a tick; the live bytes "
          "after each cycle (its characters gone): %lld, %lld .. %lld (none above cycle 2 by 64 KiB: %s)", oa, fa, ta, a[0], a[1], a[9],
          grows(a) == 0 ? "yes" : "NO");
    CHECK(fc == 0 && tc == 0 && grows(c) == 0, "PE7 %ld operations with the pose calls and characters destroyed and made again: %d faults, %d "
          "layers after a tick; the live bytes after each cycle %lld .. %lld (the control without the pose calls: %lld .. %lld)", oc, fc, tc, c[1],
          c[9], b[1], b[9]);
}
/* ---- PE8 the whole figure turns (fix-b2-pose, 2026-12-13) ------------------------------------------------------------------------
 * The verifier's sweep (research/b2/v-b2-pose): a 0.5 rad turn of the root at every 5th pair of the scripted play left part of the drawn
 * body in place (Knuckles' second body in his action 12: models the game swapped in; E-102's head piece at every moment and his aiming
 * arm, which his display draws after the body on the frames of nodes 54 and 39), and a spin ball did not turn at all; PE4's tree looked
 * at standing bodies only. Here on every body, plain and with every upgrade's model shown (SA1_GOPT_UPGRADE_MODELS: Amy's Warrior
 * Feather, the Laser Blaster's parts linked into E-102's tree only around the draw, the Jet Booster): at every 5th pair every triangle of
 * the body's own draws (no effect, shadow, object, fading-copy or board flag) moves and every other triangle stays bit for bit; at known
 * moments of the script, the node each model the body object does not hold rides on (the deepest node whose turn alone moves it), none
 * on no node; sa1_character_pose_nodes refuses a stride below its struct or not a multiple of 4 and writes nothing */
#define PE8_NB (SA1_DRAW_EFFECT | SA1_DRAW_SHADOW | SA1_DRAW_OBJECT | SA1_DRAW_AFTERIMAGE | SA1_DRAW_BOARD)
#define PE8_MAXT 200000u
#define PE8_MAXM 4096u
static float g_pe8_c0[9u * PE8_MAXT];

/* per drawn model of the last pair that the body object does not hold by its address and that has a triangle in a body draw
 * (foreign[k]): the deepest node whose turn alone moves its triangles (where[k], -1: none); 0 when the layer cannot begin */
static int pe8_places(sa1_character_id A, int32_t *where, uint8_t *foreign, uint32_t *nm)
{
    static int32_t tmodel[PE8_MAXT];
    static sa1_pose_node pn[SA1_POSE_EDIT_MAX_NODES];
    const sa1_render *r0 = NULL, *r1 = NULL;
    const sa1_meshbuf *m;
    sa1pe_view v;
    uint32_t nt, t, k, i, n = 0;
    const float ax[3] = { 0.3f, 0.5f, 0.8f }, q0[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    *nm = 0;
    if (sa1pe_view_of(g_ctx, A, &v) != SA1_OK || v.cur == NULL || v.cur->nn > PE8_MAXM ||
        sa1_character_render(g_ctx, A, 1.0f, &r0) != SA1_OK || r0 == NULL || r0->num_triangles > PE8_MAXT)
        return 0;
    m = v.cur;
    nt = r0->num_triangles;
    memcpy(g_pe8_c0, r0->positions, 36u * nt);
    for (k = 0; k < m->nn; k++) {
        where[k] = -1;
        foreign[k] = 0;
    }
    for (t = 0; t < nt; t++) {
        tmodel[t] = -1;
        if (t < m->nt) {
            uint32_t c = m->idx[3u * t];
            for (k = 0; k < m->nn; k++)
                if (c >= m->node_v[2u * k] && c < m->node_v[2u * k] + m->node_v[2u * k + 1u]) {
                    tmodel[t] = (int32_t)k;
                    break;
                }
        }
    }
    for (i = 0; i < r0->num_draws; i++) {
        const sa1_draw *d = &r0->draws[i];
        if (d->prim != SA1_PRIM_TRIANGLES || (d->flags & PE8_NB))
            continue;
        for (t = d->first; t < d->first + d->count && t < nt; t++) {
            int32_t mk = tmodel[t];
            if (mk >= 0 && !(m->node_fl[mk] & (SA1_NODE_SHADOW | SA1_NODE_FADE | SA1_NODE_OBJECT)) &&
                sa1_pose_node_of_model(v.cs, v.cs->main_object, m->node_model[mk]) < 0)
                foreign[mk] = 1u;
        }
    }
    if (sa1_character_pose_begin(g_ctx, A) != SA1_OK)
        return 0;
    pn[0].struct_size = sizeof pn[0];
    sa1_character_pose_nodes(g_ctx, A, pn, SA1_POSE_EDIT_MAX_NODES, &n);
    for (i = 0; i < n && i < SA1_POSE_EDIT_MAX_NODES; i++) {
        sa1_character_pose_turn(g_ctx, A, i, ax, 0.5f);
        sa1_character_render(g_ctx, A, 1.0f, &r1);
        for (t = 0; t < nt && t < r1->num_triangles; t++)
            if (tmodel[t] >= 0 && foreign[tmodel[t]] && memcmp(g_pe8_c0 + 9u * t, r1->positions + 9u * t, 36) != 0)
                where[tmodel[t]] = (int32_t)i;      /* Ninja's order: of the nodes that move it, the last is the deepest */
        sa1_character_pose_set(g_ctx, A, i, q0);
    }
    sa1_character_pose_end(g_ctx, A);
    *nm = m->nn;
    return 1;
}

static void test_pe8(void)
{
    static uint8_t isb[PE8_MAXT];
    static int32_t where[PE8_MAXM];
    static uint8_t foreign[PE8_MAXM];
    static const struct pe8_at {
        int b, upg, p;
        int32_t node;
        uint32_t least;
        const char *what;
    } at[] = {
        { B_GAMMA, 0, 24, 54, 3, "E-102 standing: the head piece his display draws on node 54's frame" },
        { B_GAMMA, 0, 344, 54, 3, "E-102 aiming: the head piece on node 54" },
        { B_GAMMA, 0, 344, 39, 4, "E-102 aiming: the arm his display draws on node 39's frame" },
        { B_GAMMA, 1, 4, 36, 1, "E-102 with the Laser Blaster shown: its first part, in the tree only around the draw, in node 36's place" },
        { B_GAMMA, 1, 4, 37, 1, "E-102 with the Laser Blaster shown: its second part in node 37's place" },
        { B_AMY, 1, 4, 22, 1, "Amy with the Warrior Feather shown: drawn on node 22's frame moved 0.1 along its z" },
        { B_KNUCKLES, 0, 224, -1, 0, "Knuckles in his action 12 (his second body, models swapped in)" },
        { B_SONIC, 0, 124, 0, 1, "Sonic's spin ball: on the root" },
        { B_METAL, 0, 124, 0, 1, "Metal Sonic's spin ball: on the root" },
    };
    int b, up;
    uint32_t g;
    printf("PE8 the whole figure turns: a root turn at every 5th pair on every body, plain and with every upgrade's model shown; where the "
           "models the body object does not hold ride; a short stride refused\n");
    for (up = 0; up < 2; up++) {
        for (b = 0; b < NBODY; b++) {
            const body *bd = &g_bodies[b];
            sa1_character_id A = make(bd, 0.0f);
            int p, n = 0, full = 0, part = 0, none = 0, exm = 0, balls = 0, worst_p = -1;
            uint32_t part_tris = 0, worst = 0, h[7];
            if (!A) {
                CHECK(0, "PE8 %s: created", bd->name);
                continue;
            }
            if (up && sa1_character_set_game_option(g_ctx, A, SA1_GOPT_UPGRADE_MODELS,
                                                    (int32_t)(SA1_UPGRADE_MODELS_ON | SA1_UPGRADE_MODELS_ALL)) != SA1_OK) {
                CHECK(0, "PE8 %s: every upgrade's model shown: %s", bd->name, sa1_last_error(g_ctx));
                sa1_character_destroy(g_ctx, A);
                continue;
            }
            for (p = 0; p < 600; p++) {
                const sa1_render *r = NULL, *r1 = NULL;
                uint32_t t, i, nt0, nmov = 0, bstay = 0, xmov = 0;
                const float ax[3] = { 0.3f, 0.5f, 0.8f };
                tick_p(A, p);
                if (p % 5 != 4)
                    continue;
                if (sa1_character_render(g_ctx, A, 1.0f, &r) != SA1_OK || r == NULL || r->num_triangles > PE8_MAXT)
                    continue;
                nt0 = r->num_triangles;
                memcpy(g_pe8_c0, r->positions, 36u * nt0);
                memset(isb, 0, nt0);
                for (i = 0; i < r->num_draws; i++)
                    if (r->draws[i].prim == SA1_PRIM_TRIANGLES && !(r->draws[i].flags & PE8_NB))
                        for (t = r->draws[i].first; t < r->draws[i].first + r->draws[i].count && t < nt0; t++)
                            isb[t] = 1u;
                g_log_last[0] = 0;
                if (sa1_character_pose_begin(g_ctx, A) != SA1_OK)
                    continue;
                n++;
                balls += strstr(g_log_last, "(a ball)") != NULL;
                sa1_character_pose_turn(g_ctx, A, 0u, ax, 0.5f);
                sa1_character_render(g_ctx, A, 1.0f, &r1);
                for (t = 0; t < nt0 && t < r1->num_triangles; t++) {
                    int mvd = memcmp(g_pe8_c0 + 9u * t, r1->positions + 9u * t, 36) != 0;
                    nmov += (uint32_t)mvd;
                    if (isb[t] && !mvd)
                        bstay++;
                    if (!isb[t] && mvd)
                        xmov++;
                }
                if (nmov == 0)
                    none++;
                else if (bstay == 0)
                    full++;
                if (bstay) {
                    part++;
                    part_tris += bstay;
                    if (bstay > worst) {
                        worst = bstay;
                        worst_p = p;
                    }
                }
                if (xmov)
                    exm++;
                sa1_character_pose_end(g_ctx, A);
            }
            CHECK(n == 120 && full == 120 && part == 0 && none == 0 && exm == 0, "PE8 %s%s: %d moments begun; the root's turn moved every triangle of the "
                  "body's own draws at %d (%d of them a ball turning with the root), nothing at %d, part of the body stayed at %d (%u triangles; "
                  "the most at pair %d: %u), an effect / shadow / object / fading-copy / board triangle moved at %d", bd->name,
                  up ? " (every upgrade's model shown)" : "", n, full, balls, none, part, (unsigned)part_tris, worst_p,
                  (unsigned)worst, exm);
            if (b == B_SONIC || b == B_METAL)
                CHECK(balls > 0, "PE8 %s%s: a spin ball turned with the root at %d moments (the begin's line names it)", bd->name,
                      up ? " (every upgrade's model shown)" : "", balls);
            h[0] = (uint32_t)n;
            h[1] = (uint32_t)part;
            h[2] = (uint32_t)none;
            h[3] = (uint32_t)exm;
            h[4] = (uint32_t)balls;
            h[5] = part_tris;
            h[6] = (uint32_t)full;
            g_det = fnv(g_det, h, sizeof h);
            sa1_character_destroy(g_ctx, A);
        }
    }
    for (g = 0; g < sizeof at / sizeof at[0]; g++) {
        const body *bd = &g_bodies[at[g].b];
        sa1_character_id A = make(bd, 0.0f);
        uint32_t nm = 0, k, nf = 0, nun = 0, non = 0;
        int p, ok;
        if (!A) {
            CHECK(0, "PE8 %s: created", bd->name);
            continue;
        }
        if (at[g].upg)
            sa1_character_set_game_option(g_ctx, A, SA1_GOPT_UPGRADE_MODELS, (int32_t)(SA1_UPGRADE_MODELS_ON | SA1_UPGRADE_MODELS_ALL));
        for (p = 0; p <= at[g].p; p++)
            tick_p(A, p);
        g_log_last[0] = 0;
        ok = pe8_places(A, where, foreign, &nm);
        for (k = 0; k < nm; k++) {
            if (!foreign[k])
                continue;
            nf++;
            nun += where[k] < 0;
            non += at[g].node >= 0 && where[k] == at[g].node;
        }
        if (at[g].node >= 0)
            CHECK(ok && nf > 0 && nun == 0 && non >= at[g].least, "PE8 %s (pair %d): %u of the %u drawn models the body object does not "
                  "hold ride on node %d (at least %u), %u on no node; the layer: \"%s\"", at[g].what, at[g].p, (unsigned)non, (unsigned)nf,
                  (int)at[g].node, (unsigned)at[g].least, (unsigned)nun,
                  strstr(g_log_last, "posing began") ? strstr(g_log_last, "posing began") : g_log_last);
        else
            CHECK(ok && nf > 0 && nun == 0, "PE8 %s (pair %d): each of the %u drawn models the body object does not hold rides on a node (%u on "
                  "none); the layer: \"%s\"", at[g].what, at[g].p, (unsigned)nf, (unsigned)nun,
                  strstr(g_log_last, "posing began") ? strstr(g_log_last, "posing began") : g_log_last);
        g_det = fnv(g_det, &non, sizeof non);
        g_det = fnv(g_det, &nf, sizeof nf);
        sa1_character_destroy(g_ctx, A);
    }
    /* the stride */
    {
        static uint32_t sb[1024];
        sa1_character_id P = make_puppet(SA1_CHAR_SONIC);
        uint32_t cnt = 0, j, untouched8 = 1, untouched46 = 1, tail0 = 1, gaps48 = 1;
        sa1_status s8 = SA1_ERR_NOT_FOUND, s46 = SA1_ERR_NOT_FOUND, s0 = SA1_ERR_NOT_FOUND, s48 = SA1_ERR_NOT_FOUND;
        const uint8_t *by = (const uint8_t *)sb;
        if (P && pose_puppet(P, 0, 3.0f, 0) == SA1_OK && sa1_character_pose_begin(g_ctx, P) == SA1_OK) {
            memset(sb, 0xA5, sizeof sb);
            sb[0] = 8u;
            s8 = sa1_character_pose_nodes(g_ctx, P, (sa1_pose_node *)(void *)sb, 4u, &cnt);
            for (j = 4; j < sizeof sb; j++)
                untouched8 &= by[j] == 0xA5u;
            memset(sb, 0xA5, sizeof sb);
            sb[0] = 46u;
            s46 = sa1_character_pose_nodes(g_ctx, P, (sa1_pose_node *)(void *)sb, 4u, &cnt);
            for (j = 4; j < sizeof sb; j++)
                untouched46 &= by[j] == 0xA5u;
            memset(sb, 0xA5, sizeof sb);
            sb[0] = 0u;
            s0 = sa1_character_pose_nodes(g_ctx, P, (sa1_pose_node *)(void *)sb, 4u, &cnt);
            for (j = 4u * (uint32_t)sizeof(sa1_pose_node); j < sizeof sb; j++)
                tail0 &= by[j] == 0xA5u;
            memset(sb, 0xA5, sizeof sb);
            sb[0] = (uint32_t)sizeof(sa1_pose_node) + 4u;
            s48 = sa1_character_pose_nodes(g_ctx, P, (sa1_pose_node *)(void *)sb, 4u, &cnt);
            for (j = 0; j < sizeof sb; j++) {
                uint32_t o = j % ((uint32_t)sizeof(sa1_pose_node) + 4u);
                if ((j >= 4u * ((uint32_t)sizeof(sa1_pose_node) + 4u) || o >= (uint32_t)sizeof(sa1_pose_node)) && by[j] != 0xA5u)
                    gaps48 = 0;
            }
            sa1_character_pose_end(g_ctx, P);
        }
        CHECK(s8 == SA1_ERR_INVALID_ARGUMENT && untouched8 && s46 == SA1_ERR_INVALID_ARGUMENT && untouched46 && s0 == SA1_ERR_BUFFER_TOO_SMALL &&
              tail0 && s48 == SA1_ERR_BUFFER_TOO_SMALL && gaps48, "PE8 sa1_character_pose_nodes with cap 4: struct_size 8 %s (%s), 46 %s (%s); "
              "0 takes this header's size (%s, nothing past 4 nodes: %s), %u + 4 keeps each node's last 4 bytes (%s, %s)", sa1_status_string(s8),
              untouched8 ? "nothing written" : "WRITTEN", sa1_status_string(s46), untouched46 ? "nothing written" : "WRITTEN", sa1_status_string(s0),
              tail0 ? "yes" : "NO", (unsigned)sizeof(sa1_pose_node), sa1_status_string(s48), gaps48 ? "untouched" : "WRITTEN");
        if (P)
            sa1_character_destroy(g_ctx, P);
    }
}
/* ---- PE9 the parts in a node's place, the display's pieces (b2-pose, fourth relaunch 2026-12-13) -------------------------------------
 * The second verifier v2-b2-pose MEASURED (research/b2/v2-b2-pose): with every upgrade's model shown, the parts the world's tree holds in
 * the place of Sonic's nodes 52, 53, 62, 63 and of Tails' 38, 48 rode on the node above (49 / 59, 35 / 45), E-102's shown blaster parts
 * in 36 / 37's places on 34, so a turn of the foot or the arm left them as drawn; his Jet Booster moved with the head (54), not with
 * node 30; at his first drawn pair his head piece was on no node. With a face playing the EV head stands in the head's place (research/
 * b2/b2-pose/relaunch3 r3_diag3). Each set below at its moment: every listed part drawn; a 0.5 rad turn of each node in turn moves the
 * part exactly when the node is the one it stands for or a node above that one (no other node's turn moves it); the turn of its own
 * node moves every point of it as the rigid turn about the node's origin as posing began; at E-102's first drawn pair a root turn moves
 * every triangle of his body's own draws and no other. */
typedef struct pe9_set {
    int b, upg, p, face;
    uint32_t n;
    uint32_t model[5];
    int32_t node[5];
    const char *what;
} pe9_set;

static void test_pe9(void)
{
    static const pe9_set sets[] = {
        { B_SONIC, 1, 24, 0, 5, { 0x0C1E1284u, 0x0C1E0E88u, 0x0C1E0898u, 0x0C1E0528u, 0x0C1DFF2Cu }, { 29, 52, 53, 62, 63 },
          "Sonic with every upgrade's model shown: the parts in the places of nodes 29, 52, 53, 62, 63" },
        { B_TAILS, 1, 24, 0, 4, { 0x0C290E2Cu, 0x0C290790u, 0x0C29045Cu, 0x0C28FDC0u, 0 }, { 38, 39, 48, 49, -1 },
          "Tails with every upgrade's model shown: the parts in the places of nodes 38, 39, 48, 49" },
        { B_GAMMA, 0, 24, 0, 5, { 0x0C42E29Cu, 0x0C42DD0Cu, 0x0C431460u, 0x0C431148u, 0x0C430EACu }, { 36, 37, 54, 54, 54 },
          "E-102 standing: the blaster's parts in the places of nodes 36, 37; the head piece on 54" },
        { B_GAMMA, 1, 24, 0, 4, { 0x0C43099Cu, 0x0C431460u, 0x0C431148u, 0x0C430EACu, 0 }, { 30, 54, 54, 54, -1 },
          "E-102 with every upgrade's model shown: the Jet Booster on node 30 (not the head's 54); the head piece on 54" },
        { B_GAMMA, 0, 0, 0, 5, { 0x0C431460u, 0x0C431148u, 0x0C430EACu, 0x0C42E29Cu, 0x0C42DD0Cu }, { 54, 54, 54, 36, 37 },
          "E-102 at his first drawn pair: the head piece (drawn on a matrix not computed yet) on node 54; the blaster's parts" },
        { B_GAMMA, 1, 0, 0, 4, { 0x0C431460u, 0x0C431148u, 0x0C430EACu, 0x0C43099Cu, 0 }, { 54, 54, 54, 30, -1 },
          "E-102 with every upgrade's model shown at his first drawn pair: the head piece on node 54, the Jet Booster on 30" },
        { B_SONIC, 0, 0, 1, 2, { 0x0C1DFBB0u, 0x0C1DD7B8u, 0, 0, 0 }, { 22, 23, -1, -1, -1 },
          "Sonic with a face playing: the EV head in the places of nodes 22, 23" },
        { B_TAILS, 0, 0, 1, 3, { 0x0C279170u, 0x0C275964u, 0x0C2757E8u, 0, 0 }, { 7, 8, 9, -1, -1 },
          "Tails with a face playing: the EV head in the places of nodes 7, 8, 9" },
        { B_KNUCKLES, 0, 0, 1, 2, { 0x0C372714u, 0x0C370024u, 0, 0, 0 }, { 21, 22, -1, -1, -1 },
          "Knuckles with a face playing: the EV head in the places of nodes 21, 22" },
        { B_AMY, 0, 0, 1, 5, { 0x0C4D06F0u, 0x0C4CD3A4u, 0x0C4CD0C0u, 0x0C4CC970u, 0x0C4CC740u }, { 21, 22, 23, 24, 25 },
          "Amy with a face playing: the EV head in the places of nodes 21 to 25" },
    };
    static int32_t tmodel[PE8_MAXT];
    static int32_t want_node[PE8_MAXM];
    static int32_t wpart[PE8_MAXM][4];
    static uint8_t isb[PE8_MAXT];
    static sa1_pose_node pn[SA1_POSE_EDIT_MAX_NODES];
    const float ax[3] = { 0.3f, 0.5f, 0.8f }, q0[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    double R[9];
    uint32_t g;
    {
        double l = sqrt(0.3 * 0.3 + 0.5 * 0.5 + 0.8 * 0.8), x = 0.3 / l, y = 0.5 / l, z = 0.8 / l, c = cos(0.5), s = sin(0.5), u = 1.0 - c;
        R[0] = u * x * x + c;     R[1] = u * x * y - s * z; R[2] = u * x * z + s * y;
        R[3] = u * x * y + s * z; R[4] = u * y * y + c;     R[5] = u * y * z - s * x;
        R[6] = u * x * z - s * y; R[7] = u * y * z + s * x; R[8] = u * z * z + c;
    }
    printf("PE9 the parts the world's tree holds in a node's place and the display's pieces: each moves with the node it stands for\n");
    for (g = 0; g < sizeof sets / sizeof sets[0]; g++) {
        const pe9_set *S = &sets[g];
        const body *bd = &g_bodies[S->b];
        sa1_character_id A = make(bd, 0.0f);
        const sa1_render *r0 = NULL, *r1 = NULL;
        const sa1_meshbuf *m;
        sa1pe_view v;
        uint8_t *wv = NULL;
        uint32_t nt = 0, t, k, i, j, n = 0, found = 0, ntri = 0, wrong = 0, turns = 0, rstay = 0, rxmov = 0, nweld = 0, h[6];
        int p, begun = 0, shown = 1, first_wrong_node = -1;
        double worst = 0.0;
        char line[600];
        line[0] = 0;
        if (!A) {
            CHECK(0, "PE9 %s: created", bd->name);
            continue;
        }
        if (S->upg)
            sa1_character_set_game_option(g_ctx, A, SA1_GOPT_UPGRADE_MODELS, (int32_t)(SA1_UPGRADE_MODELS_ON | SA1_UPGRADE_MODELS_ALL));
        if (S->face) {
            sa1_state_ex x;
            sa1_status st;
            for (p = 0; p < 30; p++)
                tick_buttons(A, 0u);
            memset(&x, 0, sizeof x);
            st = sa1_character_face(g_ctx, A, "CDE", SA1_FACE_NOW | SA1_FACE_LOOP);
            for (p = 0; st == SA1_OK && p < 40; p++) {
                tick_buttons(A, 0u);
                state_of(A, &x);
                if (p >= 9 && x.face_shown)
                    break;
            }
            shown = st == SA1_OK && x.face_shown != 0u;
        } else {
            for (p = 0; p <= S->p; p++)
                tick_p(A, p);
        }
        if (shown && sa1pe_view_of(g_ctx, A, &v) == SA1_OK && v.cur != NULL && v.cur->nn <= PE8_MAXM &&
            sa1_character_render(g_ctx, A, 1.0f, &r0) == SA1_OK && r0 != NULL && r0->num_triangles <= PE8_MAXT) {
            m = v.cur;
            nt = r0->num_triangles;
            for (t = 0; t < nt; t++) {
                tmodel[t] = -1;
                if (t < m->nt) {
                    uint32_t c = m->idx[3u * t];
                    for (k = 0; k < m->nn; k++)
                        if (c >= m->node_v[2u * k] && c < m->node_v[2u * k] + m->node_v[2u * k + 1u]) {
                            tmodel[t] = (int32_t)k;
                            break;
                        }
                }
            }
            memset(isb, 0, nt);
            for (i = 0; i < r0->num_draws; i++)
                if (r0->draws[i].prim == SA1_PRIM_TRIANGLES && !(r0->draws[i].flags & PE8_NB))
                    for (t = r0->draws[i].first; t < r0->draws[i].first + r0->draws[i].count && t < nt; t++)
                        isb[t] = 1u;
            /* the listed parts: every drawn model of that address that is no fading copy, shadow or object */
            for (k = 0; k < m->nn; k++) {
                want_node[k] = -1;
                if (m->node_fl[k] & (SA1_NODE_SHADOW | SA1_NODE_FADE | SA1_NODE_OBJECT))
                    continue;
                for (j = 0; j < S->n; j++)
                    if ((m->node_model[k] & 0x1FFFFFFFu) == S->model[j])
                        want_node[k] = S->node[j];
            }
            for (j = 0; j < S->n; j++) {
                uint32_t tris = 0;
                for (t = 0; t < nt; t++)
                    if (tmodel[t] >= 0 && (m->node_model[tmodel[t]] & 0x1FFFFFFFu) == S->model[j] && want_node[tmodel[t]] >= 0)
                        tris++;
                found += tris > 0u;
                ntri += tris;
            }
            /* fix-b2-pose second repair: a listed part in the place of a node whose own model is not drawn, holding as many points as
               that model (the layer takes it into the weld pass's view then): the points the body's welds write (types 1-3) follow the
               weld's other node, so they stay out of the rigid turn and a turn of that node or of one above it moves the part */
            wv = (uint8_t *)calloc((size_t)m->nv + 1u, 1);
            for (k = 0; k < m->nn; k++) {
                const sa1_charset *cs = &g_ctx->chars[bd->kind];
                const sa1_object *ob = &SA1_VEC(cs->objects, sa1_object)[cs->main_object];
                int32_t e = want_node[k], mi;
                uint32_t w, qq, np = 0, own = 0;
                wpart[k][0] = wpart[k][1] = wpart[k][2] = wpart[k][3] = -1;
                if (e < 0 || wv == NULL || (uint32_t)e >= ob->num_nodes)
                    continue;
                mi = ob->nodes[e].model;
                if (mi < 0 || (uint32_t)mi >= cs->models.count ||
                    SA1_VEC(cs->models, sa1_model)[mi].num_points != m->node_v[2u * k + 1u])
                    continue;
                for (qq = 0; qq < m->nn; qq++)
                    own += (m->node_model[qq] & 0x1FFFFFFFu) == (SA1_VEC(cs->models, sa1_model)[mi].addr & 0x1FFFFFFFu);
                if (own)
                    continue;
                for (w = 0; w < cs->num_welds; w++) {
                    const sa1_weld *x = &cs->welds[w];
                    int side = -1;
                    if (x->object != cs->main_object || x->type < 1u || x->type > 3u)
                        continue;
                    if (x->src_node == e && (x->type == 1u || x->type == 3u))
                        side = 0;
                    else if (x->dst_node == e && (x->type == 1u || x->type == 2u))
                        side = 1;
                    if (side < 0)
                        continue;
                    if (np < 4u)
                        wpart[k][np++] = side == 0 ? x->dst_node : x->src_node;
                    for (qq = 0; qq < x->num_pairs; qq++) {
                        uint32_t ix = side == 0 ? x->pairs[2u * qq] : x->pairs[2u * qq + 1u];
                        if (ix < m->node_v[2u * k + 1u] && m->node_v[2u * k] + ix < m->nv) {
                            nweld += !wv[m->node_v[2u * k] + ix];
                            wv[m->node_v[2u * k] + ix] = 1u;
                        }
                    }
                }
            }
            memcpy(g_pe8_c0, r0->positions, 36u * nt);
            g_log_last[0] = 0;
            if (sa1_character_pose_begin(g_ctx, A) == SA1_OK) {
                begun = 1;
                pn[0].struct_size = sizeof pn[0];
                sa1_character_pose_nodes(g_ctx, A, pn, SA1_POSE_EDIT_MAX_NODES, &n);
                for (i = 0; i < n && i < SA1_POSE_EDIT_MAX_NODES; i++) {
                    sa1_character_pose_turn(g_ctx, A, i, ax, 0.5f);
                    sa1_character_render(g_ctx, A, 1.0f, &r1);
                    for (k = 0; r1 != NULL && k < m->nn; k++) {
                        int32_t e = want_node[k], q;
                        int moved = 0, should = 0;
                        if (e < 0)
                            continue;
                        for (q = e; q >= 0 && q < (int32_t)n; q = pn[q].parent)
                            if (q == (int32_t)i)
                                should = 1;
                        for (j = 0; j < 4u && wpart[k][j] >= 0; j++)
                            for (q = wpart[k][j]; q >= 0 && q < (int32_t)n; q = pn[q].parent)
                                if (q == (int32_t)i)
                                    should = 1;   /* the weld's other node or one above it: the welded points follow */
                        for (t = 0; t < nt && t < r1->num_triangles; t++) {
                            uint32_t cc;
                            if (tmodel[t] != (int32_t)k)
                                continue;
                            if (memcmp(g_pe8_c0 + 9u * t, r1->positions + 9u * t, 36) != 0)
                                moved = 1;
                            for (cc = 0; (int32_t)i == e && cc < 3u; cc++) {
                                /* the rigid turn about the node's origin as posing began (a welded point follows its weld) */
                                const float *c0 = g_pe8_c0 + 9u * t + 3u * cc, *c1 = r1->positions + 9u * t + 3u * cc;
                                double d0 = (double)c0[0] - pn[i].origin[0], d1 = (double)c0[1] - pn[i].origin[1],
                                       d2 = (double)c0[2] - pn[i].origin[2], ex, ey, ez, dist;
                                if (wv != NULL && t < m->nt && m->idx[3u * t + cc] < m->nv && wv[m->idx[3u * t + cc]])
                                    continue;
                                ex = pn[i].origin[0] + R[0] * d0 + R[1] * d1 + R[2] * d2 - (double)c1[0];
                                ey = pn[i].origin[1] + R[3] * d0 + R[4] * d1 + R[5] * d2 - (double)c1[1];
                                ez = pn[i].origin[2] + R[6] * d0 + R[7] * d1 + R[8] * d2 - (double)c1[2];
                                dist = sqrt(ex * ex + ey * ey + ez * ez);
                                if (dist > worst)
                                    worst = dist;
                            }
                        }
                        turns++;
                        if (moved != should) {
                            wrong++;
                            if (first_wrong_node < 0)
                                first_wrong_node = (int)i;
                        }
                    }
                    sa1_character_pose_set(g_ctx, A, i, q0);
                }
                if (S->p == 0 && !S->face) {
                    /* at the first drawn pair a root turn moves the whole figure */
                    sa1_character_pose_turn(g_ctx, A, 0u, ax, 0.5f);
                    sa1_character_render(g_ctx, A, 1.0f, &r1);
                    for (t = 0; r1 != NULL && t < nt && t < r1->num_triangles; t++) {
                        int mvd = memcmp(g_pe8_c0 + 9u * t, r1->positions + 9u * t, 36) != 0;
                        rstay += (uint32_t)(isb[t] && !mvd);
                        rxmov += (uint32_t)(!isb[t] && mvd);
                    }
                }
                snprintf(line, sizeof line, "%s", strstr(g_log_last, "posing began") ? strstr(g_log_last, "posing began") : g_log_last);
                sa1_character_pose_end(g_ctx, A);
            }
        }
        free(wv);
        CHECK(shown && begun && found == S->n && wrong == 0 && turns > 0 && worst <= 0.01 && rstay == 0 && rxmov == 0,
              "PE9 %s (%s %d): %u of %u parts drawn (%u triangles); %u part-turns, %u wrong (first at node %d): each moved by a turn of "
              "its node and of each node above it (and its %u welded points by the weld's other node), by no other; its own node's turn "
              "moves its other points as the rigid turn about the node's origin (worst %.6f host units)%s; the layer: \"%s\"", S->what,
              S->face ? "a face shown" : "pair", S->face ? shown : S->p, (unsigned)found, (unsigned)S->n, (unsigned)ntri, (unsigned)turns,
              (unsigned)wrong, first_wrong_node, (unsigned)nweld, worst,
              (S->p == 0 && !S->face) ? (rstay == 0 && rxmov == 0 ? "; a root turn moved every triangle of the body's own draws and no other"
                                                                 : "; a root turn LEFT body triangles or moved others") : "", line);
        if (S->p == 0 && !S->face)
            printf("  info  PE9 %s: after a root turn %u body triangles stayed, %u other triangles moved\n", bd->name, (unsigned)rstay,
                   (unsigned)rxmov);
        h[0] = found;
        h[1] = ntri;
        h[2] = turns;
        h[3] = wrong;
        h[4] = rstay;
        h[5] = rxmov;
        g_det = fnv(g_det, h, sizeof h);
        sa1_character_destroy(g_ctx, A);
    }
}
/* ---- PE10 the parts in a node's place through the writer, a begin's failed allocations (fix-b2-pose second repair 2026-12-13) ------
 * The verifier v-b2-pose (r4) MEASURED (research/b2/v-b2-pose): with every upgrade's model shown E-102's shown blaster is linked in his
 * nodes 36 / 37's places only around the draw, and the layer turned its second part about the CPU pose's node 37, 1.0 SA1 unit from
 * the joint the game turns it about (the written file played it 1.84 host units from the edited render); the ring in Sonic's node
 * 29's place moved rigidly while the game's weld pass moves some of its points (0.377 off; 1.19 for a turn of 33, research/b2/
 * fix-b2-pose/r5); a failed allocation inside sa1_character_pose_begin freed the CPU pose's arrays twice. Each case at its moment:
 * the listed parts drawn, their nodes drawn and at the parts' drawn origins within 0.04 host units (0.01 SA1 units); with a turn
 * (0.5 rad) the 60-frame file loaded and played as b2-p1's MOTION step, 20 pairs on: every point of each part (matched by the
 * model's address, from node 0's origin) where the edited render had it, within 0.04 host units. Then every allocation of a begin
 * failed in turn: out of memory or absorbed (the begin still worked), no layer left, the live bytes as before, no block freed twice. */
#define PE10_NONE 0xFFFFFFFFu
typedef struct pe10_case {
    int b, upg, p;                  /* p < 0: 30 pairs at rest */
    uint32_t turn;                  /* PE10_NONE: no turn */
    int play;                       /* 1: through the writer */
    uint32_t n;
    uint32_t model[2];
    int32_t node[2];
    const char *what;
} pe10_case;

static float g_pe10_ce[9u * PE8_MAXT], g_pe10_c1[9u * PE8_MAXT];
static uint32_t g_pe10_t0[2][4096], g_pe10_t1[2][4096];

/* the first drawn model of address `addr` (no shadow, fading copy or object): its index, and its triangles among the first nt in
   draw order; -1: not drawn */
static int32_t pe10_tris(const sa1_meshbuf *m, uint32_t nt, uint32_t addr, uint32_t *out, uint32_t cap, uint32_t *n)
{
    uint32_t k, t;
    *n = 0;
    for (k = 0; k < m->nn; k++) {
        uint32_t a, b;
        if ((m->node_model[k] & 0x1FFFFFFFu) != (addr & 0x1FFFFFFFu) || (m->node_fl[k] & (SA1_NODE_SHADOW | SA1_NODE_FADE | SA1_NODE_OBJECT)))
            continue;
        a = m->node_v[2u * k];
        b = a + m->node_v[2u * k + 1u];
        for (t = 0; t < nt && t < m->nt; t++)
            if (m->idx[3u * t] >= a && m->idx[3u * t] < b && *n < cap)
                out[(*n)++] = t;
        return (int32_t)k;
    }
    return -1;
}

static void pe10_case_run(const pe10_case *C)
{
    static uint8_t buf[65536];
    static sa1_pose_node e[SA1_POSE_EDIT_MAX_NODES], q[SA1_POSE_EDIT_MAX_NODES];
    const body *bd = &g_bodies[C->b];
    sa1_character_id A = make(bd, 0.0f);
    sa1_motion_id mid = 0;
    sa1_motion_info mi;
    sa1_status st = SA1_ERR_NOT_FOUND;
    size_t len = 0;
    uint32_t nd = 0, nq = 0, j, n0[2] = { 0, 0 }, n1[2] = { 0, 0 }, nt0 = 0, nt1 = 0, drawn = 0, h[6];
    int32_t k0[2] = { -1, -1 }, k1[2] = { -1, -1 };
    double o0[3] = { 0, 0, 0 }, o1[3] = { 0, 0, 0 }, org = -1.0, worst = -1.0;
    int p, playing = 0, begun = 0;
    sa1pe_view v;
    char line[600];
    line[0] = 0;
    memset(&mi, 0, sizeof mi);
    mi.struct_size = sizeof mi;
    if (!A) {
        CHECK(0, "PE10 %s: created", C->what);
        return;
    }
    if (C->upg)
        sa1_character_set_game_option(g_ctx, A, SA1_GOPT_UPGRADE_MODELS, (int32_t)(SA1_UPGRADE_MODELS_ON | SA1_UPGRADE_MODELS_ALL));
    if (C->p < 0)
        for (p = 0; p < 30; p++)
            tick_buttons(A, 0u);
    else
        for (p = 0; p <= C->p; p++)
            tick_p(A, p);
    g_log_last[0] = 0;
    if (sa1pe_view_of(g_ctx, A, &v) == SA1_OK && v.cur != NULL && sa1_character_pose_begin(g_ctx, A) == SA1_OK) {
        const sa1_render *r = NULL;
        begun = 1;
        e[0].struct_size = sizeof e[0];
        sa1_character_pose_nodes(g_ctx, A, e, SA1_POSE_EDIT_MAX_NODES, &nd);
        org = 0.0;
        for (j = 0; j < C->n; j++) {
            const float *M;
            double dx, dy, dz, d;
            k0[j] = pe10_tris(v.cur, 0u, C->model[j], g_pe10_t0[j], 4096u, &n0[j]);
            if (k0[j] < 0 || C->node[j] < 0 || (uint32_t)C->node[j] >= nd) {
                org = 1e30;
                continue;
            }
            M = v.cur->node_mtx + 12u * (uint32_t)k0[j];
            dx = (double)M[3] - e[C->node[j]].origin[0];
            dy = (double)M[7] - e[C->node[j]].origin[1];
            dz = (double)M[11] - e[C->node[j]].origin[2];
            d = sqrt(dx * dx + dy * dy + dz * dz);
            if (d > org)
                org = d;
            drawn += (e[C->node[j]].flags & SA1_POSE_NODE_DRAWN) != 0u;
        }
        if (nd > 0)
            for (j = 0; j < 3u; j++)
                o0[j] = e[0].origin[j];
        if (C->turn != PE10_NONE) {
            const float ax[3] = { 0.3f, 1.0f, 0.2f };
            sa1_character_pose_turn(g_ctx, A, C->turn, ax, 0.5f);
        }
        if (sa1_character_render(g_ctx, A, 1.0f, &r) == SA1_OK && r != NULL && r->num_triangles <= PE8_MAXT) {
            nt0 = r->num_triangles;
            memcpy(g_pe10_ce, r->positions, 36u * nt0);
            for (j = 0; j < C->n; j++)
                pe10_tris(v.cur, nt0, C->model[j], g_pe10_t0[j], 4096u, &n0[j]);
        }
        snprintf(line, sizeof line, "%s", strstr(g_log_last, "posing began") ? strstr(g_log_last, "posing began") : g_log_last);
        if (C->play)
            st = sa1_character_pose_motion(g_ctx, A, 60u, buf, sizeof buf, &len);
        sa1_character_pose_end(g_ctx, A);
    }
    if (C->play && st == SA1_OK)
        st = sa1_motion_load(g_ctx, buf, len, &mid, &mi);
    if (C->play && st == SA1_OK) {
        sa1_emote_step s;
        sa1_emote_ex ex;
        s.source = SA1_EMOTE_MOTION;
        s.index = mid;
        s.play = SA1_EMOTE_PLAY_LOOP;
        s.speed = 1.0f;
        s.link = 0;
        memset(&ex, 0, sizeof ex);
        ex.struct_size = sizeof ex;
        ex.count = 1;
        ex.steps = &s;
        ex.link = 0;
        ex.motion_fps = 60.0f;
        st = sa1_character_emote_ex(g_ctx, A, &ex);
    }
    if (C->play && st == SA1_OK) {
        const sa1_render *r1 = NULL;
        sa1_state_ex x;
        sa1pe_view v1;
        for (p = 0; p < 20; p++)
            tick_buttons(A, 0u);
        state_of(A, &x);
        playing = x.emote_state == SA1_EMOTE_STATE_PLAYING;
        if (sa1pe_view_of(g_ctx, A, &v1) == SA1_OK && v1.cur != NULL && sa1_character_render(g_ctx, A, 1.0f, &r1) == SA1_OK && r1 != NULL &&
            r1->num_triangles <= PE8_MAXT) {
            nt1 = r1->num_triangles;
            memcpy(g_pe10_c1, r1->positions, 36u * nt1);
            for (j = 0; j < C->n; j++)
                k1[j] = pe10_tris(v1.cur, nt1, C->model[j], g_pe10_t1[j], 4096u, &n1[j]);
        }
        st = sa1_character_pose_begin(g_ctx, A);
        if (st == SA1_OK) {
            q[0].struct_size = sizeof q[0];
            sa1_character_pose_nodes(g_ctx, A, q, SA1_POSE_EDIT_MAX_NODES, &nq);
            sa1_character_pose_end(g_ctx, A);
            if (nq > 0)
                for (j = 0; j < 3u; j++)
                    o1[j] = q[0].origin[j];
        }
    }
    if (C->play && st == SA1_OK && nt0 > 0 && nt1 > 0 && nq > 0) {
        worst = 0.0;
        for (j = 0; j < C->n; j++) {
            uint32_t t, c;
            if (k0[j] < 0 || k1[j] < 0 || n0[j] != n1[j] || n0[j] == 0u) {
                worst = 1e30;
                continue;
            }
            for (t = 0; t < n0[j]; t++)
                for (c = 0; c < 9u; c++) {
                    double d = fabs(((double)g_pe10_ce[9u * g_pe10_t0[j][t] + c] - o0[c % 3u]) -
                                    ((double)g_pe10_c1[9u * g_pe10_t1[j][t] + c] - o1[c % 3u]));
                    if (d > worst)
                        worst = d;
                }
        }
    }
    if (C->play)
        CHECK(begun && drawn == C->n && org >= 0.0 && org <= 0.04 && st == SA1_OK && playing && worst >= 0.0 && worst <= 0.04,
              "PE10 %s: %u of %u parts' nodes drawn, at the parts' drawn origins within %.5f host units (0.04); turned %d, the 60-frame file "
              "(%u bytes, %s) played: the parts (%u and %u triangles) within %.5f host units of the edited render (0.04)%s%s; the layer: \"%s\"",
              C->what, (unsigned)drawn, (unsigned)C->n, org, C->turn == PE10_NONE ? -1 : (int)C->turn, (unsigned)len,
              playing ? "playing" : "NOT playing", (unsigned)n0[0], (unsigned)n0[1], worst, st == SA1_OK ? "" : "; the calls: ",
              st == SA1_OK ? "" : sa1_last_error(g_ctx), line);
    else
        CHECK(begun && drawn == C->n && org >= 0.0 && org <= 0.04, "PE10 %s: %u of %u parts' nodes drawn, at the parts' drawn origins within "
              "%.5f host units (0.04; %u and %u triangles); the layer: \"%s\"", C->what, (unsigned)drawn, (unsigned)C->n, org, (unsigned)n0[0],
              (unsigned)n0[1], line);
    h[0] = drawn;
    h[1] = n0[0];
    h[2] = n0[1];
    h[3] = (uint32_t)playing;
    h[4] = (uint32_t)(org >= 0.0 && org <= 0.04);
    h[5] = (uint32_t)(worst >= 0.0 && worst <= 0.04);
    g_det = fnv(g_det, h, sizeof h);
    sa1_character_destroy(g_ctx, A);
    if (mid)
        sa1_motion_free(g_ctx, mid);
}

static void pe10_fail(void)
{
    sa1_character_id A = make(&g_bodies[B_GAMMA], 0.0f);
    long long n, total = -1, before;
    uint32_t oom = 0, absorbed = 0, others = 0, left = 0, kept = 0, bad0, h[6];
    int p;
    if (!A) {
        CHECK(0, "PE10 allocation failures: created");
        return;
    }
    sa1_character_set_game_option(g_ctx, A, SA1_GOPT_UPGRADE_MODELS, (int32_t)(SA1_UPGRADE_MODELS_ON | SA1_UPGRADE_MODELS_ALL));
    for (p = 0; p < 30; p++)
        tick_buttons(A, 0u);
    /* a begin and an end first: what a first begin keeps for the character stays kept from here on */
    if (sa1_character_pose_begin(g_ctx, A) == SA1_OK)
        sa1_character_pose_end(g_ctx, A);
    g_quarantine = 1;
    bad0 = g_bad_free;
    for (n = 1; n < 2000; n++) {
        sa1_status st;
        sa1_pose_node one[1];
        uint32_t cnt = 0;
        before = g_live;
        g_count = 0;
        g_fail_at = n;
        st = sa1_character_pose_begin(g_ctx, A);
        g_fail_at = -1;
        if (st == SA1_OK) {
            int injected = g_count >= n;
            sa1_character_pose_end(g_ctx, A);
            if (g_live != before)
                kept++;
            if (!injected) {
                total = n - 1;
                break;
            }
            absorbed++;
            continue;
        }
        if (st == SA1_ERR_OUT_OF_MEMORY)
            oom++;
        else
            others++;
        one[0].struct_size = sizeof one[0];
        if (sa1_character_pose_nodes(g_ctx, A, one, 1, &cnt) != SA1_ERR_UNSUPPORTED)
            left++;
        if (g_live != before)
            kept++;
    }
    g_quarantine = 0;
    pe_quarantine_release();
    CHECK(total > 0 && others == 0 && left == 0 && kept == 0 && g_bad_free == bad0, "PE10 each of the %lld allocations of a begin failed "
          "in turn (E-102 with every upgrade's model shown, at rest): %u out of memory, %u absorbed (the begin still worked), %u other "
          "statuses, %u left a layer, %u kept bytes, %u block(s) freed twice", total, (unsigned)oom, (unsigned)absorbed, (unsigned)others,
          (unsigned)left, (unsigned)kept, (unsigned)(g_bad_free - bad0));
    h[0] = (uint32_t)total;
    h[1] = oom;
    h[2] = absorbed;
    h[3] = others;
    h[4] = left;
    h[5] = kept + (g_bad_free - bad0);
    g_det = fnv(g_det, h, sizeof h);
    sa1_character_destroy(g_ctx, A);
}

static void test_pe10(void)
{
    static const pe10_case cases[] = {
        { B_GAMMA, 1, -1, PE10_NONE, 1, 2, { 0x0C42EF24u, 0x0C42E5E8u }, { 36, 37 },
          "E-102 with every upgrade's model shown at rest: the shown blaster's parts, linked in nodes 36 / 37's places only around the draw" },
        { B_GAMMA, 1, -1, 37u, 1, 2, { 0x0C42EF24u, 0x0C42E5E8u }, { 36, 37 },
          "E-102 with every upgrade's model shown at rest: the shown blaster's parts, the elbow (37) turned" },
        { B_GAMMA, 1, -1, 36u, 1, 2, { 0x0C42EF24u, 0x0C42E5E8u }, { 36, 37 },
          "E-102 with every upgrade's model shown at rest: the shown blaster's parts, 36 turned" },
        { B_GAMMA, 1, -1, 34u, 1, 2, { 0x0C42EF24u, 0x0C42E5E8u }, { 36, 37 },
          "E-102 with every upgrade's model shown at rest: the shown blaster's parts, 34 above them turned" },
        { B_GAMMA, 1, 24, 37u, 1, 2, { 0x0C42EF24u, 0x0C42E5E8u }, { 36, 37 },
          "E-102 with every upgrade's model shown at pair 24: the shown blaster's parts, 37 turned" },
        { B_GAMMA, 1, 24, 36u, 1, 2, { 0x0C42EF24u, 0x0C42E5E8u }, { 36, 37 },
          "E-102 with every upgrade's model shown at pair 24: the shown blaster's parts, 36 turned" },
        { B_GAMMA, 0, -1, 37u, 1, 2, { 0x0C42E29Cu, 0x0C42DD0Cu }, { 36, 37 },
          "E-102 at rest: his blaster's parts in the world's tree in nodes 36 / 37's places, 37 turned" },
        { B_SONIC, 1, -1, 29u, 1, 1, { 0x0C1E1284u, 0u }, { 29, -1 },
          "Sonic with every upgrade's model shown at rest: the ring in node 29's place (its welded points), 29 turned" },
        { B_SONIC, 1, -1, 27u, 1, 1, { 0x0C1E1284u, 0u }, { 29, -1 },
          "Sonic with every upgrade's model shown at rest: the ring in node 29's place, 27 above it turned" },
        { B_SONIC, 1, -1, 33u, 1, 1, { 0x0C1E1284u, 0u }, { 29, -1 },
          "Sonic with every upgrade's model shown at rest: the ring in node 29's place, 33 (its welds' other node) turned" },
        { B_AMY, 1, 149, PE10_NONE, 0, 2, { 0x0C4CBA5Cu, 0x0C4CB5E0u }, { 35, 36 },
          "Amy with every upgrade's model shown swinging her hammer (pair 149): its parts, linked in nodes 35 / 36's places for the draw" },
    };
    uint32_t g;
    printf("PE10 the parts in a node's place through the writer (the pivot the game turns them about, their welded points); a begin's "
           "failed allocations\n");
    for (g = 0; g < sizeof cases / sizeof cases[0]; g++)
        pe10_case_run(&cases[g]);
    pe10_fail();
}
/* ---- main ------------------------------------------------------------------------------------------------------------------------ */
int main(int argc, char **argv)
{
    sa1_host h;
    sa1_load_options lo;
    sa1_coords co;
    const char *gdi = NULL;
    int i;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--only") == 0 && i + 1 < argc)
            g_only = argv[++i];
        else
            gdi = argv[i];
    }
    if (!gdi) {
        printf("usage: pose_edit_test [--only PE1,PE2,...,PE10] <disc.gdi>\n");
        return 2;
    }
    sa1_host_defaults(&h);
    h.log = log_cb;
    h.log_level = SA1_LOG_INFO;
    h.alloc = h_alloc;
    h.free = h_free;
    if (sa1_init(&h, &g_ctx) != SA1_OK) {
        printf("init failed\n");
        return 1;
    }
    memset(&co, 0, sizeof co);
    co.struct_size = sizeof co;
    sa1_coords_preset(SA1_COORDS_PRESET_SOURCE, &co);
    sa1_set_coords(g_ctx, &co);
    memset(&lo, 0, sizeof lo);
    lo.struct_size = sizeof lo;
    lo.characters = 0x1FFu;
    lo.flags = SA1_LOAD_DEFAULT | SA1_LOAD_WORLD_IMAGES | SA1_LOAD_SUPER_FORMS;
    if (SA1_FAILED(sa1_load_disc(g_ctx, gdi, &lo))) {
        printf("load_disc: %s\n", sa1_last_error(g_ctx));
        return 1;
    }
    if (scene_flat() != 0)
        return 1;
    skins_init();
    {
        /* the file skin made from numbers: Sonic's own body out of a plain world's memory, as a .sa1mdl in memory */
        sa1_character_id id = make(&g_bodies[B_SONIC], 0.0f);
        const sa1_charset *cs = &g_ctx->chars[SA1_CHAR_SONIC];
        gw g;
        if (id) {
            g.w = sa1_character_world(g_ctx, id);
            if (g.w && gm_build(&g, cs->main_object_addr | 0x80000000u, &g_fbody) == 0) {
                memset(&g_fskin, 0, sizeof g_fskin);
                memset(&g_ffd, 0, sizeof g_ffd);
                g_fskin.struct_size = sizeof g_fskin;
                g_fskin.id = "pose_edit_test_numbers";
                g_fskin.base_kind = SA1_CHAR_SONIC;
                g_fskin.glow_inflate = 0.30f;
                g_fskin.file = &g_ffd;
                g_ffd.struct_size = sizeof g_ffd;
                g_ffd.files = g_ffiles;
                g_ffd.num_files = 1;
                g_ffd.upgrades = SA1_SKIN_UPGRADES_AUTO;
                g_ffd.missing = SA1_SKIN_MISSING_CHECKER;
                g_ffiles[0].role = SA1_SKIN_ROLE_AUTO;
                g_ffiles[0].bytes = g_fbody.data;
                g_ffiles[0].size = g_fbody.size;
                g_ffiles[0].name = "body.nja.sa1mdl";
                g_have_fskin = 1;
            }
            sa1_character_destroy(g_ctx, id);
        }
    }
    if (want("PE1")) {
        test_pe1();
        printf("DETERMINISM after PE1 %08X\n", (unsigned)g_det);
    }
    if (want("PE2")) {
        test_pe2();
        printf("DETERMINISM after PE2 %08X\n", (unsigned)g_det);
    }
    if (want("PE3")) {
        test_pe3();
        printf("DETERMINISM after PE3 %08X\n", (unsigned)g_det);
    }
    if (want("PE4")) {
        test_pe4();
        printf("DETERMINISM after PE4 %08X\n", (unsigned)g_det);
    }
    if (want("PE5")) {
        test_pe5();
        printf("DETERMINISM after PE5 %08X\n", (unsigned)g_det);
    }
    if (want("PE6")) {
        test_pe6();
        printf("DETERMINISM after PE6 %08X\n", (unsigned)g_det);
    }
    if (want("PE7")) {
        test_pe7();
        printf("DETERMINISM after PE7 %08X\n", (unsigned)g_det);
    }
    if (want("PE8")) {
        test_pe8();
        printf("DETERMINISM after PE8 %08X\n", (unsigned)g_det);
    }
    if (want("PE9")) {
        test_pe9();
        printf("DETERMINISM after PE9 %08X\n", (unsigned)g_det);
    }
    if (want("PE10")) {
        test_pe10();
        printf("DETERMINISM after PE10 %08X\n", (unsigned)g_det);
    }
    printf("  info  the layer's begin lines in the log: %u (%u of them for a flown row)\n", (unsigned)g_log_begin, (unsigned)g_log_flown);
    printf("DETERMINISM pose_edit %08X\n", (unsigned)g_det);
    printf("pose_edit_test: %d ok, %d failed\n", g_pass, g_fail);
    if (g_have_fskin)
        mb_file_free(&g_fbody);
    sa1_shutdown(g_ctx);
    return g_fail ? 1 : 0;
}