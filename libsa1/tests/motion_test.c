/*
 * motion_test.c - libsa1 0.7 (lane b2-p1, sadc docs/research/gsa1_100_b2.md 4.2): host motions (include/libsa1.h "host motions",
 * SA1_API_MOTION; src/sa1_motion.c, src/world/sa1_world_motion.c), the longer queue ("the longer queue", SA1_API_EMOTE_EX;
 * src/sa1_emote.c, src/world/sa1_world_emote.c) and step E (Eggman's and Tikal's emotes; emotes_ev.md 16.2, 16.6).
 *
 *   motion_test [--only NAME[,NAME]] [--list] [--verbose] [--seed N] [--fuzz N] GDI     (GDI: or $SA1_TEST_GDI)
 *
 * Built and run by tests/build_motion.py (a snapshot of build/<target>[-debug]/libsa1.a and LIB's headers). Made-up files only:
 * every .saanim here is written by mk_file from photo 6.2's layout (numbers this test chooses; never a file of anyone's); the
 * game's data only from the disc at run time (L8 reads the game's own motions from the loaded character sets, in memory).
 * Scene as emote_test: native coordinates, a flat GRID floor 6000 x 6000 at y = 0, characters made with SA1_CREATE_WORLD.
 *
 * Tests (gsa1_100_photo.md 10 L1-L11; emotes_ev.md 16.6 E2-E4; this lane's L12 and S1):
 *   L1  parse          types 3 and 7, parts 24 68 73 77 78 103, frames 2 and 36000, DESC / LABL / an unknown chunk / no END:
 *                      the canonical form equals what was written
 *   L2  refusals       every row of photo 6.4, its sentence in sa1_last_error, nothing kept; 64 chunks at the file's end taken
 *   L3  fuzz           mutations of L1's files (bit flips, cuts, offsets, counts, aliased lists): no read outside the buffer,
 *                      the one allocation within the size + 64 KiB, every accepted motion consistent
 *   L4  play           every kind with a file of its part count: 1200 pairs, identical gameplay to a world that never played it;
 *                      once, looped, held
 *   L5  blends         row -> file (type 7) -> row; file -> file; a 74-part file on Sonic and "another body" refused
 *   L6  append         SA1_EMOTE_APPEND of a 3-step list again and again over 10000 pairs: the order, the heap at the end
 *   L7  eggman/tikal   (= E4) a row, an extra, a cutscene and a file step, 600 pairs each: no fault, 2 file frames a pair
 *                      (the em_gated fix) while Sonic's file step also moves 2 a pair, a stick input ends it, the welds finite;
 *                      the row, extra and cutscene steps at 2 x the game's own speed (the action table's, 1, the cutscene's pace)
 *   L8  fit check      the game's own Knuckles motions on Sonic's body and Sonic's own: the warning rates
 *   L9  re-creation    a character made again during a play: the copy made again at the next use, the pose the same; the
 *                      stop key after every list of the copy
 *   L10 32 steps       32 steps with their own blends and speeds play in order; 33 refused; a step naming a freed file
 *                      (also freed while it plays): SA1_ERR_NOT_FOUND
 *   L11 block full     a full animation block refuses the next copy; the lazy users of segment 0x18 still allocate and the
 *                      world runs 600 pairs; the block empties when no emote holds a copy; the free extension space per kind
 *   L12 hint           (needs b2-p1's "char" note in src/sa1_character.c) no render hint while a MOTION step draws
 *   S1  self-check     the log line "animation files: libsa1 motion reader ready (API 1) ..." once, numbers filled
 *   E2  play-all       Eggman's and Tikal's every entry plays to its end (120 pairs if looped), the heap where it started
 *   E3  identity       two worlds of each, 1300 pairs, one playing 20 emotes with input cancels: identical gameplay
 * The DETERMINISM line (x86 = x64) hashes L1's canonical forms, L3's outcome counts and L4's / L10's frame sequences.
 */
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libsa1.h"
#include "sa1_internal.h"
#include "sa1_world.h"
#include "sa1_api_world.h"
#include "sa1_emote.h"
#include "sa1_emote_ev.h"
#include "sa1_motion.h"
#include "sa1_hostobj.h"
#include "test_util.h"

static int g_fail, g_ok, g_verbose, g_faults;
static const char *g_gdi;
static uint32_t g_seed = 20261122u, g_fuzz = 200000u;
static uint64_t g_det = 1469598103934665603ull;

#define CHECK(cond, ...)                                                                                                    \
    do {                                                                                                                    \
        int c_ = (cond) ? 1 : 0;                                                                                            \
        printf(c_ ? "  ok    " : "  FAIL  ");                                                                               \
        printf(__VA_ARGS__);                                                                                                \
        printf("\n");                                                                                                       \
        if (c_) {                                                                                                           \
            g_ok++;                                                                                                         \
        } else {                                                                                                            \
            g_fail++;                                                                                                       \
        }                                                                                                                   \
    } while (0)
#define NOTE(...)                                                                                                           \
    do {                                                                                                                    \
        printf("  note  ");                                                                                                 \
        printf(__VA_ARGS__);                                                                                                \
        printf("\n");                                                                                                       \
    } while (0)

static void det_add(const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    size_t i;
    for (i = 0; i < n; i++) {
        g_det ^= b[i];
        g_det *= 1099511628211ull;
    }
}

static void det_u32(uint32_t v)
{
    det_add(&v, 4);
}

static uint32_t rnd(uint32_t *s)
{
    *s ^= *s << 13;
    *s ^= *s >> 17;
    *s ^= *s << 5;
    return *s;
}

static const char *k_kinds[9] = { "Sonic", "Eggman", "Tails", "Knuckles", "Tikal", "Amy", "E-102", "Big", "Super Sonic" };

/* ---- the log ------------------------------------------------------------------------------------------------------------ */
static int g_logcap;
static char g_lines[64][320];
static uint32_t g_nlines;

static void log_cb(void *user, int32_t level, const char *msg)
{
    (void)user;
    if (g_logcap && g_nlines < 64) {
        snprintf(g_lines[g_nlines++], sizeof g_lines[0], "%s", msg);
    }
    if (strncmp(msg, "animation files:", 16) == 0) {
        printf("    [libsa1] %s\n", msg);   /* the self-check line, as the owner's log shows it */
    } else if (level >= SA1_LOG_WARN || g_verbose) {
        printf("    [libsa1] %s\n", msg);
    }
}

/* ---- a made-up .saanim (photo 6.2's layout; numbers this test chooses) ---------------------------------------------------- */
#define MF_TYPE7     0x1u       /* type 7: a scale list on every node */
#define MF_NO_DESC   0x2u
#define MF_LABL      0x4u
#define MF_UNKNOWN   0x8u       /* an unknown chunk before END */
#define MF_NO_END    0x10u
#define MF_ROOT_POS  0x20u      /* a position list on the root */
#define MF_ALL_POS   0x40u      /* a position list on every node */
#define MF_CURVES    0x80u      /* inp_fn | 0x80 */
#define MF_ALIAS     0x100u     /* every node's rotation shares one list */
#define MF_NO_META   0x200u     /* metadata offset 0 */

typedef struct mfile {
    uint8_t *d;
    uint32_t n, cap;
    uint32_t parts, frames, keys, type, nf;
    uint32_t motion, mdata, meta;
} mfile;

static void mf_w32(mfile *f, uint32_t at, uint32_t v)
{
    f->d[at] = (uint8_t)v;
    f->d[at + 1] = (uint8_t)(v >> 8);
    f->d[at + 2] = (uint8_t)(v >> 16);
    f->d[at + 3] = (uint8_t)(v >> 24);
}

static void mf_wf(mfile *f, uint32_t at, float v)
{
    uint32_t u;
    memcpy(&u, &v, 4);
    mf_w32(f, at, u);
}

/* the rest pose of a kind's body: the main object's node positions (the fit check's own reference; L4 keys around it) */
static const sa1_object *body_of(sa1_context *ctx, int32_t kind)
{
    const sa1_charset *cs = &ctx->chars[kind];
    if (!cs->loaded || cs->main_object < 0) {
        return NULL;
    }
    return &SA1_VEC(cs->objects, sa1_object)[cs->main_object];
}

/* writes a file: `keys` keys per list, evenly from frame 0 to frames - 1; values from the seed, bounded; positions around
   `rest` (the body's node positions, or 0) */
static int mk_file(mfile *f, uint32_t parts, uint32_t frames, uint32_t keys, uint32_t flags, uint32_t seed, const char *desc,
                   const sa1_object *rest)
{
    uint32_t nf = (flags & MF_TYPE7) ? 3u : 2u, i, c, k, at, lists = 0;
    uint32_t *off;
    uint64_t need;
    memset(f, 0, sizeof *f);
    if (keys < 2u) {
        keys = 2u;
    }
    if (keys > frames) {
        keys = frames;
    }
    need = 64u + (uint64_t)parts * nf * (16u * keys + 8u) + 1024u + (desc != NULL ? strlen(desc) : 0u);
    f->cap = (uint32_t)need;
    f->d = (uint8_t *)calloc(1, f->cap);
    off = (uint32_t *)calloc((size_t)parts * nf + 1u, sizeof *off);
    if (f->d == NULL || off == NULL) {
        free(f->d);
        free(off);
        return 0;
    }
    f->parts = parts;
    f->frames = frames;
    f->keys = keys;
    f->type = (flags & MF_TYPE7) ? 7u : 3u;
    f->nf = nf;
    memcpy(f->d, "SAANIM", 6);
    f->d[6] = 0;
    f->d[7] = 2;
    mf_w32(f, 16, parts);
    at = 20;
    for (i = 0; i < parts; i++) {
        for (c = 0; c < nf; c++) {
            int want = c == 1u || (c == 0u && ((flags & MF_ALL_POS) || (i == 0u && (flags & MF_ROOT_POS)))) || c == 2u;
            if (!want || (c == 1u && (flags & MF_ALIAS) && i > 0u)) {
                continue;
            }
            off[nf * i + c] = at;
            lists++;
            for (k = 0; k < keys; k++) {
                uint32_t fr = keys == 1u ? 0u : (uint32_t)(((uint64_t)k * (frames - 1u)) / (keys - 1u));
                uint32_t r = seed * 2654435761u + i * 40503u + c * 977u + k * 131u, j;
                mf_w32(f, at, fr);
                for (j = 0; j < 3u; j++) {
                    r = r * 1664525u + 1013904223u;
                    if (c == 1u) {
                        mf_w32(f, at + 4u + 4u * j, (uint32_t)(int32_t)((int32_t)(r >> 20) - 2048));  /* +-1/32 turn */
                    } else if (c == 0u) {
                        float base = rest != NULL && i < rest->num_nodes ? rest->nodes[i].pos[j] : 0.0f;
                        mf_wf(f, at + 4u + 4u * j, base + ((float)(r >> 16) / 65536.0f - 0.5f) * 0.25f);
                    } else {
                        mf_wf(f, at + 4u + 4u * j, 1.0f + ((float)(r >> 16) / 65536.0f - 0.5f) * 0.1f);
                    }
                }
                at += 16u;
            }
        }
        if ((flags & MF_ALIAS) && i == 0u) {
            uint32_t n;
            for (n = 1; n < parts; n++) {
                off[nf * n + 1u] = off[1];
            }
        }
    }
    at = (at + 15u) & ~15u;
    f->mdata = at;
    for (i = 0; i < parts; i++) {
        for (c = 0; c < nf; c++) {
            mf_w32(f, at + 4u * c, off[nf * i + c]);
            mf_w32(f, at + 4u * nf + 4u * c, off[nf * i + c] ? keys : 0u);
        }
        at += 8u * nf;
    }
    at = (at + 3u) & ~3u;
    f->motion = at;
    mf_w32(f, at, f->mdata);
    mf_w32(f, at + 4u, frames);
    mf_w32(f, at + 8u, f->type | ((nf | ((flags & MF_CURVES) ? 0x80u : 0u)) << 16));
    at += 12u;
    mf_w32(f, 8, f->motion);
    f->meta = (flags & MF_NO_META) ? 0u : at;
    mf_w32(f, 12, f->meta);
    if (!(flags & MF_NO_META)) {
        if (flags & MF_LABL) {
            memcpy(f->d + at, "LABL", 4);
            mf_w32(f, at + 4u, 16u);
            memcpy(f->d + at + 8u, "part0\0part1\0\0\0\0\0", 16);
            at += 24u;
        }
        if (!(flags & MF_NO_DESC) && desc != NULL) {
            uint32_t l = (uint32_t)strlen(desc) + 1u;
            memcpy(f->d + at, "DESC", 4);
            mf_w32(f, at + 4u, l);
            memcpy(f->d + at + 8u, desc, l);
            at += 8u + l;
        }
        if (flags & MF_UNKNOWN) {
            memcpy(f->d + at, "ZZZZ", 4);
            mf_w32(f, at + 4u, 4u);
            mf_w32(f, at + 8u, 0x12345678u);
            at += 12u;
        }
        if (!(flags & MF_NO_END)) {
            memcpy(f->d + at, "END\0", 4);
            mf_w32(f, at + 4u, 0u);
            at += 8u;
        }
    }
    f->n = at;
    free(off);
    (void)lists;
    return 1;
}

static void mf_free(mfile *f)
{
    free(f->d);
    memset(f, 0, sizeof *f);
}
/* ---- the scene and the characters (as emote_test) -------------------------------------------------------------------- */
static int scene(sa1_context *ctx)
{
    sa1_collision_tri t[2];
    float q[4][3] = { { -3000, 0, -3000 }, { -3000, 0, 3000 }, { 3000, 0, 3000 }, { 3000, 0, -3000 } };
    memset(t, 0, sizeof t);
    memcpy(t[0].v[0], q[0], 12);
    memcpy(t[0].v[1], q[1], 12);
    memcpy(t[0].v[2], q[2], 12);
    memcpy(t[1].v[0], q[0], 12);
    memcpy(t[1].v[1], q[2], 12);
    memcpy(t[1].v[2], q[3], 12);
    t[0].surface = t[1].surface = SA1_SURFACE_SOLID;
    return SA1_FAILED(sa1_collision_set_static(ctx, t, 2)) ? -1 : 0;
}

static sa1_character_id mk(sa1_context *ctx, int32_t kind, float x)
{
    sa1_character_desc d;
    sa1_character_id id = 0;
    sa1_status st;
    memset(&d, 0, sizeof d);
    d.struct_size = sizeof d;
    d.kind = kind;
    d.flags = SA1_CREATE_WORLD | SA1_CREATE_SA1_SPACE | SA1_CREATE_ANGLES | SA1_CREATE_START_RINGS;
    d.position[0] = x;
    d.position[1] = 2.0f;
    d.position[2] = 100.0f;
    d.start_rings = 60;
    if (kind == SA1_CHAR_SUPER_SONIC) {
        d.flags |= SA1_CREATE_SUPER;
        d.super_flags = SA1_SUPER_NO_DRAIN;
    }
    st = sa1_character_create_ex(ctx, &d, &id);
    if (SA1_FAILED(st)) {
        printf("  create %s: %s: %s\n", kind >= 0 && kind < 9 ? k_kinds[kind] : "?", sa1_status_string(st), sa1_last_error(ctx));
        return 0;
    }
    return id;
}

static void poll_all(sa1_context *ctx)
{
    sa1_event ev[64];
    uint32_t n;
    do {
        n = 0;
        sa1_poll_events(ctx, ev, 64, &n);
    } while (n == 64);
}

static int tick_in(sa1_context *ctx, sa1_character_id id, float sx, float sy, uint32_t buttons)
{
    sa1_input in;
    sa1_status st;
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.stick_x = sx;
    in.stick_y = sy;
    in.buttons = buttons;
    st = sa1_character_tick(ctx, id, &in, 1.0f / 30.0f, NULL, NULL);
    poll_all(ctx);
    if (st != SA1_OK) {
        g_faults++;
        printf("  tick: %s: %s\n", sa1_status_string(st), sa1_last_error(ctx));
        return -1;
    }
    return 0;
}

static int tick(sa1_context *ctx, sa1_character_id id)
{
    return tick_in(ctx, id, 0.0f, 0.0f, 0u);
}

static int run(sa1_context *ctx, sa1_character_id id, int pairs)
{
    int i;
    for (i = 0; i < pairs; i++) {
        if (tick(ctx, id) != 0) {
            return -1;
        }
    }
    return 0;
}

/* a twin world ticked in lockstep (the heap baseline: the game frees some start-up blocks later in a world's life, MEASURED +1.5-1.7 KB
   free after 10000 pairs with no emote at all, so "the heap where it started" is the twin's heap at the same pair) */
static sa1_character_id g_twin;
static int tick2(sa1_context *ctx, sa1_character_id id)
{
    int r = tick(ctx, id);
    if (g_twin != 0 && tick(ctx, g_twin) != 0) {
        r = -1;
    }
    return r;
}

static void xstate(sa1_context *ctx, sa1_character_id id, sa1_state_ex *x)
{
    memset(x, 0, sizeof *x);
    x->struct_size = sizeof *x;
    sa1_character_state_ex(ctx, id, x);
}

static uint32_t heap_total(sa1_context *ctx, sa1_character_id id)
{
    uint32_t total = 0, largest = 0;
    const struct sa1g_world *w = sa1_character_world(ctx, id);
    if (w != NULL) {
        sa1ho_world_heap(w, &total, &largest);
    }
    return total;
}

static sa1_status load(sa1_context *ctx, const mfile *f, sa1_motion_id *id, sa1_motion_info *info)
{
    sa1_motion_info tmp;
    if (info == NULL) {
        info = &tmp;
    }
    memset(info, 0, sizeof *info);
    info->struct_size = sizeof *info;
    return sa1_motion_load(ctx, f->d, f->n, id, info);
}

/* a file for a kind's body (rotations keyed on every node, the root's position around its rest place) */
static sa1_motion_id body_file(sa1_context *ctx, int32_t kind, uint32_t frames, uint32_t keys, uint32_t flags, uint32_t seed)
{
    const sa1_object *o = body_of(ctx, kind);
    mfile f;
    sa1_motion_id id = 0;
    if (o == NULL || !mk_file(&f, o->num_nodes, frames, keys, flags | MF_ROOT_POS, seed, "motion_test body file", o)) {
        return 0;
    }
    if (load(ctx, &f, &id, NULL) != SA1_OK) {
        printf("  body_file %s: %s\n", k_kinds[kind], sa1_last_error(ctx));
        id = 0;
    }
    mf_free(&f);
    return id;
}

static sa1_status play(sa1_context *ctx, sa1_character_id id, uint32_t n, const sa1_emote_step *steps, int32_t link,
                       uint32_t flags)
{
    sa1_emote_ex e;
    memset(&e, 0, sizeof e);
    e.struct_size = sizeof e;
    e.count = n;
    e.steps = steps;
    e.link = link;
    e.flags = flags;
    e.motion_fps = 60.0f;
    return sa1_character_emote_ex(ctx, id, &e);
}

static sa1_emote_step step_of(uint32_t source, uint32_t index, int32_t play_mode, float speed, int32_t link)
{
    sa1_emote_step s;
    s.source = source;
    s.index = index;
    s.play = play_mode;
    s.speed = speed;
    s.link = link;
    return s;
}

/* ---- L1 parse ----------------------------------------------------------------------------------------------------------- */
static void t_parse(sa1_context *ctx)
{
    static const uint32_t parts[6] = { 24, 68, 73, 77, 78, 103 };
    uint32_t i, ok = 0, total = 0;
    printf("L1 parse: types 3 and 7, parts 24 68 73 77 78 103, frames 2 and 36000, the chunks\n");
    for (i = 0; i < 6u * 2u * 2u; i++) {
        uint32_t p = parts[i % 6u], frames = (i / 6u) % 2u ? 36000u : 2u, flags = (i / 12u) ? MF_TYPE7 : 0u, k;
        uint32_t keys = frames == 2u ? 2u : 7u;
        mfile f;
        sa1_motion_id id = 0;
        sa1_motion_info info;
        sa1_status st;
        const sa1mo_motion *m;
        int same = 1;
        flags |= (i & 1u) ? (MF_LABL | MF_UNKNOWN) : MF_ALL_POS;
        flags |= (i % 5u == 0u) ? MF_NO_END : 0u;
        flags |= (i % 7u == 0u) ? MF_NO_DESC : 0u;
        flags |= (i % 11u == 0u) ? MF_CURVES : 0u;
        if (!mk_file(&f, p, frames, keys, flags, 100u + i, "a test motion: L1", NULL)) {
            continue;
        }
        total++;
        st = load(ctx, &f, &id, &info);
        m = st == SA1_OK ? sa1mo_find(ctx, id) : NULL;
        if (m != NULL) {
            uint32_t n, c;
            same = info.parts == p && info.frames == frames && info.type == f.type && m->nf == f.nf && id != 0u &&
                   ((flags & MF_CURVES) ? info.flags == SA1_MOTIONF_CURVES : info.flags == 0u) &&
                   strcmp(info.description, (flags & MF_NO_DESC) ? "" : "a test motion: L1") == 0;
            /* every channel's keys equal the file's */
            for (n = 0; n < p && same; n++) {
                for (c = 0; c < f.nf && same; c++) {
                    uint32_t fo = sa1_rd32(f.d + f.mdata + 8u * f.nf * n + 4u * c);
                    int16_t li = m->chan[m->nf * n + c];
                    if ((fo == 0u) != (li < 0)) {
                        same = 0;
                        break;
                    }
                    if (li >= 0) {
                        const sa1mo_list *L = &m->lists[li];
                        same = L->count == keys;
                        for (k = 0; k < keys && same; k++) {
                            const uint8_t *kb = f.d + fo + 16u * k;
                            const void *mk2 = L->ang ? (const void *)&m->akeys[L->key0 + k] : (const void *)&m->fkeys[L->key0 + k];
                            same = memcmp(kb, mk2, 16) == 0;
                        }
                    }
                }
            }
            det_add(&info.copy_bytes, 4);
            det_u32(m->nlists);
        }
        ok += st == SA1_OK && same;
        if (st != SA1_OK || !same || g_verbose) {
            printf("    file %u: parts %u frames %u flags 0x%X: %s %s\n", (unsigned)i, (unsigned)p, (unsigned)frames,
                   (unsigned)flags, sa1_status_string(st), st == SA1_OK ? (same ? "same" : "DIFFERS") : sa1_last_error(ctx));
        }
        if (id != 0u) {
            sa1_motion_free(ctx, id);
        }
        mf_free(&f);
    }
    CHECK(ok == total && total == 24u, "L1: %u of %u made-up files load and their canonical form equals what was written",
          (unsigned)ok, (unsigned)total);
    {
        mfile f;
        sa1_motion_id id = 0;
        const sa1mo_motion *m;
        if (mk_file(&f, 73, 40, 5, MF_ALIAS, 9u, "alias", NULL)) {
            CHECK(load(ctx, &f, &id, NULL) == SA1_OK && (m = sa1mo_find(ctx, id)) != NULL && m->nlists == 1u,
                  "L1: 73 nodes sharing one rotation list keep it once (%u list)", id ? (unsigned)sa1mo_find(ctx, id)->nlists : 0u);
            if (id) {
                sa1_motion_free(ctx, id);
            }
            mf_free(&f);
        }
    }
    CHECK(sa1mo_loaded(ctx) == 0u, "L1: every motion freed (%u left)", (unsigned)sa1mo_loaded(ctx));
}

/* ---- L2 refusals -------------------------------------------------------------------------------------------------------- */
typedef void (*mut_fn)(mfile *f);
static void m_magic(mfile *f) { f->d[2] = 'X'; }
static void m_version(mfile *f) { f->d[7] = 3; }
static void m_mot_unaligned(mfile *f) { mf_w32(f, 8, f->motion + 2u); }
static void m_mot_low(mfile *f) { mf_w32(f, 8, 16u); }
static void m_mot_out(mfile *f) { mf_w32(f, 8, f->n - 8u); }
static void m_meta_out(mfile *f) { mf_w32(f, 12, f->n + 4u); }
static void m_meta_low(mfile *f) { mf_w32(f, 12, f->motion + 4u); }
static void m_16bit(mfile *f) { mf_w32(f, 16, f->parts | 0x80000000u); }
static void m_parts0(mfile *f) { mf_w32(f, 16, 0u); }
static void m_parts129(mfile *f) { mf_w32(f, 16, 129u); }
static void m_frames1(mfile *f) { mf_w32(f, f->motion + 4u, 1u); }
static void m_frames_long(mfile *f) { mf_w32(f, f->motion + 4u, 36001u); }
static void m_type5(mfile *f) { mf_w32(f, f->motion + 8u, 5u | (2u << 16)); }
static void m_type_shape(mfile *f) { mf_w32(f, f->motion + 8u, 0x30u | (2u << 16)); }
static void m_inp(mfile *f) { mf_w32(f, f->motion + 8u, 3u | (3u << 16)); }
static void m_inp_bits(mfile *f) { mf_w32(f, f->motion + 8u, 3u | (0x12u << 16)); }
static void m_table_out(mfile *f) { mf_w32(f, f->motion, f->n - 16u); }
static void m_table_low(mfile *f) { mf_w32(f, f->motion, 12u); }
static void m_list_out(mfile *f) { mf_w32(f, f->mdata + 4u, f->n - 8u); }
static void m_list_low(mfile *f) { mf_w32(f, f->mdata + 4u, 8u); }
static void m_count1(mfile *f) { mf_w32(f, f->mdata + 12u, 1u); }
static void m_count_big(mfile *f) { mf_w32(f, f->mdata + 12u, f->frames + 1u); }
static void m_start(mfile *f) { mf_w32(f, sa1_rd32(f->d + f->mdata + 4u), 1u); }
static void m_end(mfile *f) { mf_w32(f, sa1_rd32(f->d + f->mdata + 4u) + 16u * (f->keys - 1u), f->frames - 2u); }
static void m_back(mfile *f) { mf_w32(f, sa1_rd32(f->d + f->mdata + 4u) + 16u, 0u); }
static void m_pos_big(mfile *f) { mf_wf(f, sa1_rd32(f->d + f->mdata) + 4u, 200000.0f); }
static void m_pos_nan(mfile *f) { mf_w32(f, sa1_rd32(f->d + f->mdata) + 8u, 0x7FC00000u); }
static void m_ang_big(mfile *f) { mf_w32(f, sa1_rd32(f->d + f->mdata + 4u) + 4u, 16777217u); }
static void m_scl_big(mfile *f) { mf_wf(f, sa1_rd32(f->d + f->mdata + 8u) + 4u, 2000.0f); }
static void m_scl_inf(mfile *f) { mf_w32(f, sa1_rd32(f->d + f->mdata + 8u) + 4u, 0x7F800000u); }
static void m_mixed(mfile *f) { mf_w32(f, f->mdata + 4u, sa1_rd32(f->d + f->mdata + 0u)); }
static void m_chunk_size(mfile *f) { mf_w32(f, f->meta + 4u, 0x7FFFFFFFu); }
static void m_chunk_cut(mfile *f) { f->n = f->meta + 8u + 3u + 4u; }    /* DESC "L2" (3 bytes), then half of END's header */
static void m_small(mfile *f) { f->n = 31u; }
typedef struct refusal_case {
    const char *name;
    mut_fn fn;
    const char *want;
} refusal_case;

/* L2's 24-part base with `nz` empty chunks of an unknown tag, then END (end != 0) or the file's end; loaded (*id kept) */
static sa1_status load_chunks(sa1_context *ctx, uint32_t nz, int end, sa1_motion_id *id)
{
    mfile f;
    sa1_status st = SA1_ERR_OUT_OF_MEMORY;
    *id = 0;
    if (mk_file(&f, 24, 40, 5, MF_NO_META, 4u, NULL, NULL)) {
        uint8_t *d = (uint8_t *)calloc(1, f.n + (nz + 1u) * 8u + 16u);
        uint32_t j, at = f.n;
        if (d != NULL) {
            memcpy(d, f.d, f.n);
            d[12] = (uint8_t)f.n;
            d[13] = (uint8_t)(f.n >> 8);
            d[14] = (uint8_t)(f.n >> 16);
            d[15] = (uint8_t)(f.n >> 24);
            for (j = 0; j < nz; j++) {
                memcpy(d + at, "ZZZZ", 4);
                at += 8u;
            }
            if (end) {
                memcpy(d + at, "END", 4);       /* "END" and its 0; size 0 */
                at += 8u;
            }
            st = sa1_motion_load(ctx, d, at, id, NULL);
            free(d);
        }
        mf_free(&f);
    }
    return st;
}

static void t_refusals(sa1_context *ctx)
{
    static const refusal_case k[] = {
        { "bytes 0-6", m_magic, "not an SA Tools animation" },
        { "under 32 bytes", m_small, "not an SA Tools animation" },
        { "version 3", m_version, "made by an older or newer SA Tools (version 3)" },
        { "motion offset not a multiple of 4", m_mot_unaligned, "damaged (the motion is outside the file)" },
        { "motion offset under 20", m_mot_low, "damaged (the motion is outside the file)" },
        { "motion past the end", m_mot_out, "damaged (the motion is outside the file)" },
        { "metadata past the end", m_meta_out, "damaged (the description is outside the file)" },
        { "metadata before the motion's end", m_meta_low, "damaged (the description is outside the file)" },
        { "16-bit rotations", m_16bit, "uses 16-bit rotations (chao-style); not in 1.0.0" },
        { "0 parts", m_parts0, "made for a model with 0 parts" },
        { "129 parts", m_parts129, "made for a model with 129 parts" },
        { "1 frame", m_frames1, "too short" },
        { "36001 frames", m_frames_long, "longer than 10 minutes" },
        { "type 5", m_type5, "a face, camera or other kind of animation: only body animations" },
        { "type 0x30 (shape)", m_type_shape, "a face, camera or other kind of animation: only body animations" },
        { "inp_fn 3 channels on type 3", m_inp, "damaged (channels)" },
        { "inp_fn other bits", m_inp_bits, "damaged (channels)" },
        { "part table past the end", m_table_out, "damaged (the part table is outside the file)" },
        { "part table under 20", m_table_low, "damaged (the part table is outside the file)" },
        { "a key list past the end", m_list_out, "damaged (part 0: keys outside the file)" },
        { "a key list under 20", m_list_low, "damaged (part 0: keys outside the file)" },
        { "a list of 1 key", m_count1, "damaged (part 0: keys outside the file)" },
        { "a list longer than the frames", m_count_big, "damaged (part 0: keys outside the file)" },
        { "keys not starting at 0", m_start, "part 0: its keys do not start at 0" },
        { "keys not ending at the last frame", m_end, "part 0: its keys do not end at the last frame" },
        { "keys going back", m_back, "part 0: its keys go back" },
        { "a position of 200000", m_pos_big, "part 0: a position out of range" },
        { "a position NaN", m_pos_nan, "part 0: a position out of range" },
        { "a rotation of 256 turns + 1", m_ang_big, "part 0: a rotation out of range" },
        { "a scale of 2000", m_scl_big, "part 0: a scale out of range" },
        { "a scale +inf", m_scl_inf, "part 0: a scale out of range" },
        { "one list for a rotation and a position", m_mixed, "damaged (part 0: one key list for a rotation and a position or scale)" },
        { "a chunk larger than the file", m_chunk_size, "damaged (description chunks)" },
        { "a chunk header cut", m_chunk_cut, "damaged (description chunks)" },
    };
    uint32_t i, good = 0, loaded0 = sa1mo_loaded(ctx);
    printf("L2 refusals: every row of photo 6.4, its sentence, nothing kept\n");
    for (i = 0; i < sizeof k / sizeof k[0]; i++) {
        mfile f;
        sa1_motion_id id = 77;
        sa1_status st;
        int ok;
        if (!mk_file(&f, 73, 40, 5, MF_TYPE7 | MF_ALL_POS, 7u, "L2", NULL)) {
            continue;
        }
        k[i].fn(&f);
        st = load(ctx, &f, &id, NULL);
        ok = st == SA1_ERR_INVALID_ARGUMENT && id == 0u && strstr(sa1_last_error(ctx), k[i].want) != NULL &&
             sa1mo_loaded(ctx) == loaded0;
        good += ok;
        if (!ok || g_verbose) {
            printf("    %-40s %s: \"%s\"%s\n", k[i].name, sa1_status_string(st), sa1_last_error(ctx), ok ? "" : "  <- want this");
            if (!ok) {
                printf("      want \"%s\"\n", k[i].want);
            }
        }
        mf_free(&f);
    }
    CHECK(good == sizeof k / sizeof k[0], "L2: %u of %u refusals with their sentence, nothing kept", (unsigned)good,
          (unsigned)(sizeof k / sizeof k[0]));
    {
        /* too big: the size alone (never read past it) */
        mfile f;
        uint8_t *big = (uint8_t *)calloc(1, (16u << 20) + 1u);
        sa1_motion_id id = 0;
        if (big != NULL && mk_file(&f, 24, 40, 5, 0, 3u, NULL, NULL)) {
            sa1_status st;
            memcpy(big, f.d, f.n);
            st = sa1_motion_load(ctx, big, (16u << 20) + 1u, &id, NULL);
            CHECK(st == SA1_ERR_INVALID_ARGUMENT && strstr(sa1_last_error(ctx), "too big (over 16 MB)") != NULL && id == 0u,
                  "L2: 16 MiB + 1 byte refused \"%s\"", sa1_last_error(ctx));
            mf_free(&f);
        }
        free(big);
    }
    {
        /* too long for one character: a copy over SA1_MOTION_MAX_COPY (8 MiB) from a file under 16 MiB */
        mfile f;
        sa1_motion_id id = 0;
        if (mk_file(&f, 128, 36000, 4200, 0, 5u, NULL, NULL)) {
            sa1_status st = load(ctx, &f, &id, NULL);
            CHECK(st == SA1_ERR_INVALID_ARGUMENT && strstr(sa1_last_error(ctx), "too long for one character (at most ") != NULL,
                  "L2: a %u-byte file whose copy passes 8 MiB refused \"%s\"", (unsigned)f.n, sa1_last_error(ctx));
            mf_free(&f);
        }
    }
    {
        /* 65 chunks */
        mfile f;
        sa1_motion_id id = 0;
        if (mk_file(&f, 24, 40, 5, MF_NO_META, 4u, NULL, NULL)) {
            uint8_t *d = (uint8_t *)calloc(1, f.n + 65u * 8u + 16u);
            uint32_t j, at = f.n;
            sa1_status st;
            memcpy(d, f.d, f.n);
            d[12] = (uint8_t)f.n;
            d[13] = (uint8_t)(f.n >> 8);
            d[14] = (uint8_t)(f.n >> 16);
            d[15] = (uint8_t)(f.n >> 24);
            for (j = 0; j < 65u; j++) {
                memcpy(d + at, "ZZZZ", 4);
                at += 8u;
            }
            st = sa1_motion_load(ctx, d, at, &id, NULL);
            CHECK(st == SA1_ERR_INVALID_ARGUMENT && strstr(sa1_last_error(ctx), "damaged (description chunks)") != NULL,
                  "L2: 65 chunks refused \"%s\"", sa1_last_error(ctx));
            free(d);
            mf_free(&f);
        }
    }
    {
        /* photo 6.4's chunks: at most 64; END or the end of the file ends (v-b2-p1's H64 of 2026-12-13: the 64th chunk ending
           at the file's end was refused) */
        sa1_motion_id a = 0, b = 0, c = 0;
        sa1_status sa, sb, sc;
        char wc[160];
        sa = load_chunks(ctx, 63u, 1, &a);
        sb = load_chunks(ctx, 64u, 0, &b);
        sc = load_chunks(ctx, 64u, 1, &c);
        snprintf(wc, sizeof wc, "%s", sa1_last_error(ctx));
        CHECK(sa == SA1_OK && a != 0u && sb == SA1_OK && b != 0u,
              "L2: 63 chunks and END taken (%s); 64 chunks, then the file's end, taken (%s)", sa1_status_string(sa),
              sa1_status_string(sb));
        CHECK(sc == SA1_ERR_INVALID_ARGUMENT && c == 0u && strstr(wc, "damaged (description chunks)") != NULL,
              "L2: 64 chunks and END (a 65th chunk) refused \"%s\"", wc);
        if (a != 0u) {
            sa1_motion_free(ctx, a);
        }
        if (b != 0u) {
            sa1_motion_free(ctx, b);
        }
        if (c != 0u) {
            sa1_motion_free(ctx, c);
        }
    }
    CHECK(sa1mo_loaded(ctx) == loaded0, "L2: nothing kept (%u loaded)", (unsigned)sa1mo_loaded(ctx));
}

/* ---- L3 fuzz ----------------------------------------------------------------------------------------------------------- */
static int consistent(const sa1mo_motion *m)
{
    uint32_t u, k;
    if (m->parts < 1u || m->parts > 128u || m->frames < 2u || m->frames > 36000u || (m->type != 3u && m->type != 7u)) {
        return 0;
    }
    for (u = 0; u < m->nlists; u++) {
        const sa1mo_list *L = &m->lists[u];
        uint32_t prev = 0;
        if (L->count < 2u || L->count > m->frames) {
            return 0;
        }
        for (k = 0; k < L->count; k++) {
            uint32_t fr = L->ang ? m->akeys[L->key0 + k].frame : m->fkeys[L->key0 + k].frame;
            if ((k == 0u && fr != 0u) || (k > 0u && fr <= prev)) {
                return 0;
            }
            prev = fr;
            if (!L->ang) {
                uint32_t j;
                for (j = 0; j < 3u; j++) {
                    float v = m->fkeys[L->key0 + k].v[j];
                    if (!(v == v) || v > 100000.0f || v < -100000.0f) {
                        return 0;
                    }
                }
            }
        }
        if (prev != m->frames - 1u) {
            return 0;
        }
    }
    return 1;
}

static void t_fuzz(sa1_context *ctx)
{
    mfile base[6];
    uint32_t nb = 0, i, s = g_seed, accepted = 0, refused = 0, outside = 0, over = 0, bad = 0;
    uint64_t reads = 0;
    printf("L3 fuzz: %u mutations of L1's files\n", (unsigned)g_fuzz);
    if (mk_file(&base[nb], 24, 40, 5, MF_ALL_POS, 1u, "fuzz", NULL)) nb++;
    if (mk_file(&base[nb], 73, 23, 4, MF_TYPE7 | MF_LABL, 2u, "fuzz", NULL)) nb++;
    if (mk_file(&base[nb], 103, 12, 3, MF_ROOT_POS | MF_UNKNOWN, 3u, "fuzz", NULL)) nb++;
    if (mk_file(&base[nb], 68, 60, 6, MF_ALIAS | MF_TYPE7, 4u, "fuzz", NULL)) nb++;
    if (mk_file(&base[nb], 2, 5, 2, MF_NO_META, 5u, NULL, NULL)) nb++;
    if (mk_file(&base[nb], 77, 2, 2, MF_ALL_POS | MF_NO_END, 6u, "fuzz", NULL)) nb++;
    for (i = 0; i < g_fuzz && nb > 0u; i++) {
        const mfile *b = &base[rnd(&s) % nb];
        uint32_t n = b->n, kind = rnd(&s) % 6u, j;
        uint8_t *d = (uint8_t *)malloc(n + 64u);
        sa1mo_parse_stats ps;
        sa1_status st;
        char why[160];
        sa1mo_motion *m;
        if (d == NULL) {
            break;
        }
        memcpy(d, b->d, n);
        switch (kind) {
        case 0: /* bit flips */
            for (j = 1u + rnd(&s) % 8u; j > 0u; j--) {
                d[rnd(&s) % n] ^= (uint8_t)(1u << (rnd(&s) & 7u));
            }
            break;
        case 1: /* a cut */
            n = rnd(&s) % (n + 1u);
            break;
        case 2: /* a word: 0, all ones, random, an offset inside the file */
        {
            uint32_t at = (rnd(&s) % (n / 4u)) * 4u, v, w = rnd(&s) % 4u;
            v = w == 0u ? 0u : w == 1u ? 0xFFFFFFFFu : w == 2u ? rnd(&s) : rnd(&s) % n;
            memcpy(d + at, &v, 4);
            break;
        }
        case 3: /* a count in the part table: 0, 1, huge, random */
        {
            uint32_t ent = b->mdata + 8u * b->nf * (rnd(&s) % b->parts) + 4u * b->nf + 4u * (rnd(&s) % b->nf), w = rnd(&s) % 4u;
            uint32_t v = w == 0u ? 0u : w == 1u ? 1u : w == 2u ? 0x7FFFFFFFu : rnd(&s) % 64u;
            if (ent + 4u <= n) {
                memcpy(d + ent, &v, 4);
            }
            break;
        }
        case 4: /* every list offset to one list's (aliased by every node and channel) */
        {
            uint32_t p, c, src = b->mdata + 4u * (rnd(&s) % b->nf), v = src + 4u <= n ? sa1_rd32(d + src) : 0u;
            for (p = 0; p < b->parts; p++) {
                for (c = 0; c < b->nf; c++) {
                    uint32_t at = b->mdata + 8u * b->nf * p + 4u * c;
                    if (at + 4u <= n) {
                        memcpy(d + at, &v, 4);
                    }
                }
            }
            break;
        }
        default: /* an offset anywhere: the motion, the metadata, a list */
        {
            uint32_t at = (rnd(&s) % 3u == 0u) ? 8u : (rnd(&s) % 2u) ? 12u : b->mdata + 4u * (rnd(&s) % (8u * b->nf) / 4u);
            uint32_t v = rnd(&s) % (n + 32u);
            if (at + 4u <= n) {
                memcpy(d + at, &v, 4);
            }
            break;
        }
        }
        m = sa1mo_parse(ctx, d, n, &st, why, sizeof why, &ps);
        reads += ps.reads;
        outside += ps.outside != 0u;
        if (m != NULL) {
            accepted++;
            over += ps.alloc > (size_t)n + 65536u;
            bad += !consistent(m);
            sa1mo_motion_destroy(ctx, m);
        } else {
            refused++;
        }
        free(d);
    }
    for (i = 0; i < nb; i++) {
        mf_free(&base[i]);
    }
    det_u32(accepted);
    det_u32(refused);
    CHECK(outside == 0u, "L3: %u parses, %llu reads through the counting accessors, 0 outside the buffer (%u parses read outside)",
          (unsigned)(accepted + refused), (unsigned long long)reads, (unsigned)outside);
    CHECK(over == 0u && bad == 0u, "L3: %u accepted (each within its size + 64 KiB: %u over; consistent: %u not), %u refused",
          (unsigned)accepted, (unsigned)over, (unsigned)bad, (unsigned)refused);
}
/* ---- the gameplay of two worlds (the identity method of emote_wheel_lib.md / emote_test E1) -------------------------------- */
typedef struct gstate {
    float pos[3], spd[3];
    int32_t mode;
    uint32_t rnd, action, flag;
    int32_t rings;
} gstate;

static void gstate_of(sa1_context *ctx, sa1_character_id id, gstate *g)
{
    sa1_state_ex x;
    xstate(ctx, id, &x);
    memset(g, 0, sizeof *g);
    memcpy(g->pos, x.sa1_position, sizeof g->pos);
    memcpy(g->spd, x.speed, sizeof g->spd);
    g->mode = x.mode;
    g->rnd = x.rand_state;
    g->action = (uint32_t)x.action;
    g->flag = x.game_flags;
    g->rings = x.rings;
}

static int gsame(const gstate *a, const gstate *b)
{
    return memcmp(a->pos, b->pos, sizeof a->pos) == 0 && memcmp(a->spd, b->spd, sizeof a->spd) == 0 && a->mode == b->mode &&
           a->rnd == b->rnd && a->action == b->action && a->flag == b->flag && a->rings == b->rings;
}

static int gate_open(sa1_context *ctx, sa1_character_id id)
{
    sa1_emote_step s = step_of(SA1_EMOTE_ROW, 0, SA1_EMOTE_PLAY_ONCE, 0.0f, -1);
    sa1_status st = play(ctx, id, 1, &s, -1, 0);
    if (st == SA1_ERR_UNSUPPORTED && strstr(sa1_last_error(ctx), "has no emote list") != NULL) {
        return 0;
    }
    sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_NOW);
    return 1;
}

/* ---- L4 play every kind ----------------------------------------------------------------------------------------------------- */
static void t_play(sa1_context *ctx)
{
    static const int32_t kinds[9] = { 0, 2, 3, 5, 6, 7, 8, 1, 4 };
    uint32_t ki;
    printf("L4 play: every kind with a file of its part count, 1200 pairs, gameplay identical to a world that never played it\n");
    for (ki = 0; ki < 9u; ki++) {
        int32_t kind = kinds[ki];
        sa1_character_id a = mk(ctx, kind, 100.0f), b = mk(ctx, kind, 100.0f);
        sa1_motion_id m = body_file(ctx, kind, 40, 6, 0, 30u + (uint32_t)kind);
        uint32_t i, same = 1, playing = 0, faults0 = (uint32_t)g_faults, mode;
        const struct sa1g_world *wa;
        if (a == 0 || b == 0 || m == 0) {
            CHECK(0, "L4 %s: characters and file made", k_kinds[kind]);
            goto next;
        }
        run(ctx, a, 30);              /* settled on the floor (a new world starts them falling) */
        run(ctx, b, 30);
        if (!gate_open(ctx, a) && (kind == SA1_CHAR_EGGMAN || kind == SA1_CHAR_TIKAL)) {
            NOTE("L4 %s: step E's gate is closed in this archive (the -O0 build or SA1EM_EGGTIK_BUILT 1 opens it)", k_kinds[kind]);
            goto next;
        }
        run(ctx, a, 2);
        run(ctx, b, 2);
        for (mode = 0; mode < 3u; mode++) {
            /* once, looped, held */
            sa1_emote_step s = step_of(SA1_EMOTE_MOTION, m, mode == 1u ? SA1_EMOTE_PLAY_LOOP : SA1_EMOTE_PLAY_ONCE, 0.0f, -1);
            sa1_status st = play(ctx, a, 1, &s, -1, mode == 2u ? SA1_EMOTE_HOLD : 0u);
            if (st != SA1_OK) {
                printf("    %s mode %u: %s: %s\n", k_kinds[kind], (unsigned)mode, sa1_status_string(st), sa1_last_error(ctx));
                same = 0;
                break;
            }
            for (i = 0; i < 400u; i++) {
                gstate ga, gb;
                sa1_state_ex x;
                if (tick(ctx, a) != 0 || tick(ctx, b) != 0) {
                    same = 0;
                    break;
                }
                gstate_of(ctx, a, &ga);
                gstate_of(ctx, b, &gb);
                if (!gsame(&ga, &gb)) {
                    if (same) {
                        printf("    %s: pair %u of mode %u differs: mode %d / %d pos %.3f / %.3f\n", k_kinds[kind], (unsigned)i,
                               (unsigned)mode, (int)ga.mode, (int)gb.mode, (double)ga.pos[1], (double)gb.pos[1]);
                    }
                    same = 0;
                }
                xstate(ctx, a, &x);
                playing += x.emote_state != SA1_EMOTE_STATE_NONE;
                if (i == 100u) {
                    det_add(&x.emote_frame, 4);
                }
            }
            sa1_character_emote_stop(ctx, a, SA1_EMOTE_STOP_NOW);
            run(ctx, a, 2);
            run(ctx, b, 2);
        }
        wa = sa1_character_world(ctx, a);
        {
            sa1em_world_ex_info xi;
            sa1em_world_ex_info_get(wa, &xi);
            CHECK(same && playing > 100u && (uint32_t)g_faults == faults0 && xi.motion_entries >= 3u,
                  "L4 %s: 1200 pairs once / looped / held, %u of them emoting, %u MOTION entries queued, no fault, gameplay = the twin's",
                  k_kinds[kind], (unsigned)playing, (unsigned)xi.motion_entries);
        }
    next:
        if (a) sa1_character_destroy(ctx, a);
        if (b) sa1_character_destroy(ctx, b);
        if (m) sa1_motion_free(ctx, m);
    }
}

/* ---- L5 blends -------------------------------------------------------------------------------------------------------- */
static void t_blends(sa1_context *ctx)
{
    sa1_character_id id = mk(ctx, SA1_CHAR_SONIC, 100.0f);
    sa1_motion_id m3 = body_file(ctx, SA1_CHAR_SONIC, 30, 5, 0, 51u), m7 = body_file(ctx, SA1_CHAR_SONIC, 30, 5, MF_TYPE7, 52u);
    uint32_t i, items = 0, last = 99, other = 0xFFFFFFFFu, n, ball = 0;
    int ok = 1;
    sa1_status st;
    printf("L5 blends: a row into a file (type 7) into a row; a file into a file; the curled body refused\n");
    if (id == 0 || m3 == 0 || m7 == 0) {
        CHECK(0, "L5: made");
        return;
    }
    run(ctx, id, 6);
    {
        sa1_emote_step s[3];
        s[0] = step_of(SA1_EMOTE_ROW, 0, SA1_EMOTE_PLAY_ONCE, 0.0f, 8);
        s[1] = step_of(SA1_EMOTE_MOTION, m7, SA1_EMOTE_PLAY_ONCE, 1.0f, 6);
        s[2] = step_of(SA1_EMOTE_ROW, 0, SA1_EMOTE_PLAY_ONCE, 0.0f, 4);
        st = play(ctx, id, 3, s, 8, SA1_EMOTE_NO_TRAIL);
        CHECK(st == SA1_OK, "L5: row -> file (type 7) -> row: %s %s", sa1_status_string(st), st ? sa1_last_error(ctx) : "");
        for (i = 0; i < 300u && ok; i++) {
            sa1_state_ex x;
            ok = tick(ctx, id) == 0;
            xstate(ctx, id, &x);
            if (x.emote_state != SA1_EMOTE_STATE_NONE && (uint32_t)x.emote_item != last) {
                last = (uint32_t)x.emote_item;
                items = items * 10u + last + 1u;
            }
        }
        CHECK(ok && items == 123u, "L5: the three steps played in order (items %u), no fault", (unsigned)items);
    }
    {
        sa1_emote_step s[2];
        s[0] = step_of(SA1_EMOTE_MOTION, m3, SA1_EMOTE_PLAY_ONCE, 1.0f, 8);
        s[1] = step_of(SA1_EMOTE_MOTION, m7, SA1_EMOTE_PLAY_ONCE, 2.0f, 8);
        st = play(ctx, id, 2, s, 8, 0);
        ok = st == SA1_OK && run(ctx, id, 200) == 0;
        CHECK(ok, "L5: file -> file played (%s)", st ? sa1_last_error(ctx) : "ok");
    }
    /* a cutscene step through the longer queue: its copy in the animation block beside the files' (master D5: one way in) */
    if (sa1_emote_event_load(ctx, SA1_CHAR_SONIC, 0) == SA1_OK) {
        sa1_emote_step s[3];
        sa1mo_world_stats ms;
        const struct sa1g_world *w = sa1_character_world(ctx, id);
        uint32_t made0, has;
        sa1mo_world_stats_get(w, &ms);
        made0 = ms.copies_made;
        s[0] = step_of(SA1_EMOTE_MOTION, m3, SA1_EMOTE_PLAY_ONCE, 0.0f, 6);
        s[1] = step_of(SA1_EMOTE_EVENT, 0, SA1_EMOTE_PLAY_ONCE, 0.0f, 6);
        s[2] = step_of(SA1_EMOTE_MOTION, m7, SA1_EMOTE_PLAY_ONCE, 0.0f, 6);
        st = play(ctx, id, 3, s, 6, 0);
        sa1mo_world_stats_get(w, &ms);
        has = sa1mo_world_copy_of(w, SA1MO_KEY_EVENT(SA1_CHAR_SONIC, 0)) != 0u;
        last = 99;
        items = 0;
        for (i = 0; i < 2000u && st == SA1_OK; i++) {
            sa1_state_ex x;
            if (tick(ctx, id) != 0) {
                break;
            }
            xstate(ctx, id, &x);
            if (x.emote_state == SA1_EMOTE_STATE_NONE) {
                break;
            }
            if ((uint32_t)x.emote_item != last && (uint32_t)x.emote_item < 3u) {
                last = (uint32_t)x.emote_item;
                items = items * 10u + last + 1u;
            }
        }
        CHECK(st == SA1_OK && ms.copies_made >= made0 + 1u && has && items == 123u,
              "L5: file -> cutscene animation -> file through the longer queue: the cutscene's copy in the animation block, the steps in "
              "order (%u), %s", (unsigned)items, st ? sa1_last_error(ctx) : "ok");
    } else {
        CHECK(0, "L5: Sonic's first cutscene animation loads");
    }
    /* a 74-part file on Sonic (his curled spin-ball body's count) */

    {
        mfile f;
        sa1_motion_id m74 = 0;
        uint32_t warn = 9;
        if (mk_file(&f, 74, 20, 3, 0, 53u, NULL, NULL) && load(ctx, &f, &m74, NULL) == SA1_OK) {
            sa1_emote_step s = step_of(SA1_EMOTE_MOTION, m74, SA1_EMOTE_PLAY_ONCE, 0.0f, -1);
            st = sa1_motion_fits(ctx, m74, SA1_CHAR_SONIC, &warn);
            CHECK(st == SA1_ERR_UNSUPPORTED && strstr(sa1_last_error(ctx), "made for the 74-part spin ball") != NULL,
                  "L5: a 74-part file does not fit Sonic: \"%s\"", sa1_last_error(ctx));
            st = play(ctx, id, 1, &s, -1, 0);
            CHECK(st == SA1_ERR_INVALID_ARGUMENT && strstr(sa1_last_error(ctx), "74-part spin ball") != NULL,
                  "L5: ... and is refused as a step: \"%s\"", sa1_last_error(ctx));
            sa1_motion_free(ctx, m74);
        }
        mf_free(&f);
    }
    /* "another body": a blend of 1 or more into an entry of another object (a ball row) */
    n = sa1_emote_count(ctx, SA1_CHAR_SONIC, SA1_EMOTE_FORM_NORMAL);
    for (i = 0; i < n && other == 0xFFFFFFFFu; i++) {
        sa1_emote_info info;
        memset(&info, 0, sizeof info);
        info.struct_size = sizeof info;
        if (sa1_emote_get(ctx, SA1_CHAR_SONIC, 0, i, &info) == SA1_OK && info.source == SA1_EMOTE_ROW &&
            (info.flags & SA1_EMOTE_F_OTHER_OBJECT)) {
            other = info.index;
            ball = info.emote_class;
        }
    }
    if (other != 0xFFFFFFFFu) {
        sa1_emote_step s[2];
        s[0] = step_of(SA1_EMOTE_MOTION, m3, SA1_EMOTE_PLAY_ONCE, 0.0f, -1);
        s[1] = step_of(SA1_EMOTE_ROW, other, SA1_EMOTE_PLAY_ONCE, 0.0f, 6);
        st = play(ctx, id, 2, s, -1, 0);
        CHECK(st == SA1_ERR_INVALID_ARGUMENT && strstr(sa1_last_error(ctx), "another body") != NULL,
              "L5: a 6-pair blend from the file into row %u (another object, class %u) refused: \"%s\"", (unsigned)other,
              (unsigned)ball, sa1_last_error(ctx));
        s[1].link = 0;
        st = play(ctx, id, 2, s, -1, 0);
        CHECK(st == SA1_OK, "L5: the same with link 0 (the plain pop) taken: %s", st ? sa1_last_error(ctx) : "ok");
        run(ctx, id, 120);
    }
    sa1_character_destroy(ctx, id);
    sa1_motion_free(ctx, m3);
    sa1_motion_free(ctx, m7);
}

/* ---- L6 append ---------------------------------------------------------------------------------------------------------- */
static void t_append(sa1_context *ctx)
{
    sa1_character_id id = mk(ctx, SA1_CHAR_SONIC, 100.0f), twin = mk(ctx, SA1_CHAR_SONIC, 400.0f);
    sa1_motion_id ma = body_file(ctx, SA1_CHAR_SONIC, 20, 4, 0, 61u), mb = body_file(ctx, SA1_CHAR_SONIC, 26, 4, MF_TYPE7, 62u);
    sa1_emote_step s[3];
    uint32_t i, heap0, heap1, appends = 0, order_bad = 0, transitions = 0, last = 0xFFFFFFFFu, refused = 0;
    sa1_status st;
    sa1em_world_ex_info xi;
    printf("L6 append: a 3-step list appended again and again for 10000 pairs: the order, the heap\n");
    if (id == 0 || twin == 0 || ma == 0 || mb == 0) {
        CHECK(0, "L6: made");
        return;
    }
    run(ctx, id, 60);
    run(ctx, twin, 60);
    g_twin = twin;
    s[0] = step_of(SA1_EMOTE_MOTION, ma, SA1_EMOTE_PLAY_ONCE, 1.0f, -1);
    s[1] = step_of(SA1_EMOTE_ROW, 0, SA1_EMOTE_PLAY_ONCE, 1.0f, 4);
    s[2] = step_of(SA1_EMOTE_MOTION, mb, SA1_EMOTE_PLAY_ONCE, 1.0f, 4);
    st = play(ctx, id, 3, s, 6, SA1_EMOTE_APPEND);
    CHECK(st == SA1_ERR_UNSUPPORTED && strstr(sa1_last_error(ctx), "nothing plays") != NULL,
          "L6: APPEND with nothing playing refused: \"%s\"", sa1_last_error(ctx));
    heap0 = heap_total(ctx, id);
    st = play(ctx, id, 3, s, 6, 0);
    CHECK(st == SA1_OK, "L6: the first list started (%s)", st ? sa1_last_error(ctx) : "ok");
    for (i = 0; i < 10000u; i++) {
        sa1_state_ex x;
        if (tick2(ctx, id) != 0) {
            break;
        }
        xstate(ctx, id, &x);
        if (x.emote_state == SA1_EMOTE_STATE_NONE) {
            break;
        }
        if ((uint32_t)x.emote_item != last) {
            uint32_t want = last == 0xFFFFFFFFu ? 0u : (last + 1u) % 3u;
            order_bad += (uint32_t)x.emote_item != want;
            transitions++;
            last = (uint32_t)x.emote_item;
            if (last == 2u) {
                /* the last step plays: the same list behind it */
                st = play(ctx, id, 3, s, 6, SA1_EMOTE_APPEND);
                appends += st == SA1_OK;
                refused += st != SA1_OK;
                if (st != SA1_OK && refused < 3u) {
                    printf("    append at pair %u: %s: %s\n", (unsigned)i, sa1_status_string(st), sa1_last_error(ctx));
                }
            }
        }
    }
    sa1em_world_ex_info_get(sa1_character_world(ctx, id), &xi);
    sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_NOW);
    {
        uint32_t k;
        for (k = 0; k < 4u; k++) {
            tick2(ctx, id);
        }
    }
    heap1 = heap_total(ctx, id);
    heap0 = heap_total(ctx, twin);
    g_twin = 0;
    det_u32(transitions);
    CHECK(i == 10000u && order_bad == 0u && appends > 100u && refused == 0u,
          "L6: 10000 pairs, %u steps in order 0,1,2,0,... (%u out of order), %u appends (%u refused; the world took %u, %u refused there)",
          (unsigned)transitions, (unsigned)order_bad, (unsigned)appends, (unsigned)refused, (unsigned)xi.appends,
          (unsigned)xi.appends_refused);
    CHECK(heap1 == heap0, "L6: the game heap's free bytes at the end equal the idle twin's (%u, %u)", (unsigned)heap1, (unsigned)heap0);
    sa1_character_destroy(ctx, id);
    sa1_character_destroy(ctx, twin);
    sa1_motion_free(ctx, ma);
    sa1_motion_free(ctx, mb);
}
/* ---- the queue head (guest memory, read only) ------------------------------------------------------------------------- */
#define A_PLAYER_TWP 0x8C78C608u
static uint32_t grd32(const struct sa1g_world *w, uint32_t g)
{
    uint32_t v = 0;
    if (g == 0u || ((g >> 24) & 31u) != SA1G_SEG_ARENA || sa1g_world_rd32(w, g & ~3u, &v) != 0) {
        return 0u;
    }
    return v;
}

/* the speed of the queue head's entry (frames per draw), -1 when the queue is empty */
static float head_speed(sa1_context *ctx, sa1_character_id id)
{
    const struct sa1g_world *w = sa1_character_world(ctx, id);
    uint32_t twp, ewp, head, v;
    float f;
    if (w == NULL) {
        return -1.0f;
    }
    twp = grd32(w, A_PLAYER_TWP);
    ewp = twp ? grd32(w, twp + 0x3Cu) : 0u;
    head = ewp ? grd32(w, ewp + 0x40u) : 0u;
    if (head == 0u) {
        return -1.0f;
    }
    v = grd32(w, head + 0x14u);
    memcpy(&f, &v, 4);
    return f;
}

/* the game's own speed of a table row, frames per 60 Hz step (emote_wheel_lib.md 4.3, the TSVs' ev_speed: mtnmode 9 / 10 / 11
   1, mtnmode 12 or racio 0 0.5, else racio), from the player's PL_ACTION row (playerwk mj.plactptr +0x140; the row's mtnmode
   byte at +5, racio at +12); -1 when it cannot be read */
static float row_base(sa1_context *ctx, sa1_character_id id, uint32_t row)
{
    const struct sa1g_world *w = sa1_character_world(ctx, id);
    uint32_t pwp, plact, v;
    int32_t mm;
    float racio;
    if (w == NULL) {
        return -1.0f;
    }
    pwp = grd32(w, SA1G_ADDR_PLAYER_PWP);
    plact = pwp ? grd32(w, pwp + 0x140u) : 0u;
    if (plact == 0u) {
        return -1.0f;
    }
    v = grd32(w, plact + 16u * row + 4u);
    mm = (int32_t)(int8_t)(uint8_t)((v >> 8) & 0xFFu);
    v = grd32(w, plact + 16u * row + 12u);
    memcpy(&racio, &v, 4);
    if (mm == 9 || mm == 10 || mm == 11) {
        return 1.0f;
    }
    if (mm == 12 || !(racio > 0.0f)) {
        return 0.5f;
    }
    return racio;
}

static int geometry_finite(sa1_context *ctx, sa1_character_id id, uint32_t *nv)
{
    const sa1_geometry *g = NULL;
    uint32_t i;
    *nv = 0;
    if (sa1_character_geometry(ctx, id, &g) != SA1_OK || g == NULL || g->positions == NULL) {
        return 0;
    }
    *nv = g->num_vertices;
    for (i = 0; i < 3u * g->num_vertices; i++) {
        if (!(g->positions[i] == g->positions[i]) || g->positions[i] > 1e7f || g->positions[i] < -1e7f) {
            return 0;
        }
    }
    return 1;
}

/* frames the emote's frame advanced per pair over `pairs` pairs of a steady step (no bridge: the step index stays) */
static double frames_per_pair(sa1_context *ctx, sa1_character_id id, uint32_t pairs, float *speed)
{
    sa1_state_ex x;
    float f0, f1;
    int32_t item;
    uint32_t i, n = 0;
    double sum = 0.0;
    xstate(ctx, id, &x);
    f0 = x.emote_frame;
    item = x.emote_item;
    *speed = head_speed(ctx, id);
    for (i = 0; i < pairs; i++) {
        if (tick(ctx, id) != 0) {
            break;
        }
        xstate(ctx, id, &x);
        f1 = x.emote_frame;
        if (x.emote_item == item && f1 > f0) {
            sum += (double)(f1 - f0);
            n++;
        }
        f0 = f1;
        item = x.emote_item;
    }
    return n ? sum / (double)n : 0.0;
}

/* ---- L7 / E4 Eggman and Tikal ------------------------------------------------------------------------------------------- */
static void t_eggtik(sa1_context *ctx)
{
    static const int32_t kinds[3] = { SA1_CHAR_EGGMAN, SA1_CHAR_TIKAL, SA1_CHAR_SONIC };
    uint32_t ki;
    printf("L7 (E4) Eggman and Tikal: a row, an extra, a cutscene and a file step, 600 pairs each; 2 file frames a pair\n");
    for (ki = 0; ki < 3u; ki++) {
        int32_t kind = kinds[ki];
        sa1_character_id id = mk(ctx, kind, 100.0f);
        sa1_motion_id m = body_file(ctx, kind, 400, 9, 0, 70u + (uint32_t)kind);
        uint32_t n, i, nrow = 0, nextra = 0, nev = 0, faults0 = (uint32_t)g_faults, row = 0xFFFFFFFFu, extra = 0xFFFFFFFFu,
                       ev = 0xFFFFFFFFu, nv = 0;
        int ok = 1;
        sa1_status st;
        float sp = 0.0f, evpace = 0.0f;
        double fpp;
        if (id == 0 || m == 0) {
            CHECK(0, "L7 %s: made", k_kinds[kind]);
            continue;
        }
        run(ctx, id, 6);
        if (!gate_open(ctx, id)) {
            NOTE("L7 %s: not run: step E's gate is closed in this archive (the -O0 build, or SA1EM_EGGTIK_BUILT 1, opens it)",
                 k_kinds[kind]);
            sa1_character_destroy(ctx, id);
            sa1_motion_free(ctx, m);
            continue;
        }
        n = sa1_emote_count(ctx, kind, SA1_EMOTE_FORM_NORMAL);
        for (i = 0; i < n; i++) {
            sa1_emote_info info;
            memset(&info, 0, sizeof info);
            info.struct_size = sizeof info;
            if (sa1_emote_get(ctx, kind, 0, i, &info) != SA1_OK) {
                continue;
            }
            if (info.source == SA1_EMOTE_ROW) {
                nrow++;
                if (row == 0xFFFFFFFFu && info.play == SA1_EMOTE_PLAY_LOOP) {
                    row = info.index;
                }
            } else if (info.source == SA1_EMOTE_EXTRA) {
                nextra++;
                if (extra == 0xFFFFFFFFu) {
                    extra = info.index;
                }
            } else if (info.source == SA1_EMOTE_EVENT) {
                nev++;
                if (ev == 0xFFFFFFFFu) {
                    ev = info.index;
                    evpace = info.pace;
                }
            }
        }
        if (kind != SA1_CHAR_SONIC) {
            CHECK((kind == SA1_CHAR_EGGMAN && nrow == 24u && nextra == 3u && nev == 20u) ||
                      (kind == SA1_CHAR_TIKAL && nrow == 9u && nextra == 0u && nev == 36u),
                  "L7 %s: the catalogue offers %u rows, %u extras, %u cutscene animations", k_kinds[kind], (unsigned)nrow,
                  (unsigned)nextra, (unsigned)nev);
        }
        /* each source alone, looped, 600 pairs */
        {
            uint32_t src;
            for (src = 0; src < 4u && ok; src++) {
                sa1_emote_step s;
                uint32_t idx = src == 0u ? row : src == 1u ? extra : src == 2u ? ev : m;
                if (idx == 0xFFFFFFFFu || (kind == SA1_CHAR_SONIC && src != 3u)) {
                    continue;
                }
                if (src == 2u) {
                    st = sa1_emote_event_load(ctx, kind, idx);
                    if (st != SA1_OK) {
                        printf("    %s: the cutscene animation %u does not load: %s\n", k_kinds[kind], (unsigned)idx,
                               sa1_status_string(st));
                        ok = 0;
                        break;
                    }
                }
                s = step_of(src == 0u ? SA1_EMOTE_ROW : src == 1u ? SA1_EMOTE_EXTRA : src == 2u ? SA1_EMOTE_EVENT : SA1_EMOTE_MOTION,
                            idx, SA1_EMOTE_PLAY_LOOP, 0.0f, -1);
                st = play(ctx, id, 1, &s, -1, 0);
                if (st != SA1_OK) {
                    printf("    %s source %u: %s: %s\n", k_kinds[kind], (unsigned)src, sa1_status_string(st), sa1_last_error(ctx));
                    ok = 0;
                    break;
                }
                run(ctx, id, 20);           /* past the bridge in */
                fpp = frames_per_pair(ctx, id, 100, &sp);
                if (src == 3u) {
                    CHECK(fabs(fpp - 2.0) < 1e-3, "L7 %s: a file step at 60 frames a second moves %.3f frames a pair (entry speed %.3f: "
                          "%s)", k_kinds[kind], fpp, (double)sp, kind == SA1_CHAR_SONIC ? "once a pair" : "twice a pair");
                    det_add(&fpp, sizeof fpp);
                } else {
                    /* the pace from the game's own numbers, not only the entry's (2 x the entry's speed alone also passes a
                       doubled rate: v-b2-p1's mutation of em_gated, 2026-12-13): a row at 2 x its action-table speed (row_base),
                       an extra at 2 x 1, a cutscene step at its pace (sa1_emote_info.pace, frames per 1/30 s = one pair); the
                       queue moves twice a pair at the entry's speed, and moves (no 0) */
                    double base = src == 0u ? (double)row_base(ctx, id, row) : src == 1u ? 1.0 : 0.5 * (double)evpace;
                    double want = 2.0 * base;
                    CHECK(base > 0.0 && fabs(fpp - want) < 1e-3 && fabs(fpp - 2.0 * (double)sp) < 1e-3,
                          "L7 %s source %u: %.3f frames a pair = 2 x the game's own speed %.3f (the entry's %.3f)", k_kinds[kind],
                          (unsigned)src, fpp, base, (double)sp);
                }
                ok = run(ctx, id, 480) == 0;
                {
                    sa1_state_ex x;
                    xstate(ctx, id, &x);
                    ok = ok && x.emote_state == SA1_EMOTE_STATE_PLAYING;
                }
                ok = ok && geometry_finite(ctx, id, &nv);
                /* a stick input ends it */
                tick_in(ctx, id, 1.0f, 0.0f, 0u);
                {
                    sa1_state_ex x;
                    xstate(ctx, id, &x);
                    if (x.emote_state != SA1_EMOTE_STATE_NONE) {
                        printf("    %s source %u: the stick did not end it (state %u)\n", k_kinds[kind], (unsigned)src,
                               (unsigned)x.emote_state);
                        ok = 0;
                    }
                }
                run(ctx, id, 30);
            }
        }
        CHECK(ok && (uint32_t)g_faults == faults0, "L7 %s: every source played 600 pairs looped, no fault, %u drawn points finite, "
              "a stick input ended each", k_kinds[kind], (unsigned)nv);
        sa1_character_destroy(ctx, id);
        sa1_motion_free(ctx, m);
    }
}

/* ---- L8 the fit check ------------------------------------------------------------------------------------------------ */
/* a .saanim in memory from one of the game's motions of the loaded set (numbers only, never kept) */
static int file_of_motion(const sa1_motion *mo, mfile *f)
{
    uint32_t nf, i, c, at, k;
    uint64_t need = 64u;
    memset(f, 0, sizeof *f);
    if ((mo->type != 3u && mo->type != 7u) || mo->num_nodes < 1u || mo->num_nodes > 128u) {
        return 0;
    }
    nf = mo->type == 7u ? 3u : 2u;
    for (i = 0; i < mo->num_nodes; i++) {
        need += 16ull * (mo->nodes[i].num_pos + mo->nodes[i].num_ang + mo->nodes[i].num_scl) + 8u * nf;
    }
    f->cap = (uint32_t)need + 64u;
    f->d = (uint8_t *)calloc(1, f->cap);
    if (f->d == NULL) {
        return 0;
    }
    f->parts = mo->num_nodes;
    f->frames = mo->num_frames;
    f->type = mo->type;
    f->nf = nf;
    memcpy(f->d, "SAANIM", 6);
    f->d[7] = 2;
    mf_w32(f, 16, f->parts);
    at = 20;
    {
        uint32_t *off = (uint32_t *)calloc((size_t)f->parts * nf, sizeof *off), *cnt = (uint32_t *)calloc((size_t)f->parts * nf, 4);
        for (i = 0; i < f->parts; i++) {
            const sa1_motion_node *nd = &mo->nodes[i];
            for (c = 0; c < nf; c++) {
                uint32_t num = c == 0u ? nd->num_pos : c == 1u ? nd->num_ang : nd->num_scl;
                if (num == 0u) {
                    continue;
                }
                off[nf * i + c] = at;
                cnt[nf * i + c] = num;
                for (k = 0; k < num; k++) {
                    if (c == 1u) {
                        mf_w32(f, at, nd->ang[k].frame);
                        mf_w32(f, at + 4u, (uint32_t)nd->ang[k].v[0]);
                        mf_w32(f, at + 8u, (uint32_t)nd->ang[k].v[1]);
                        mf_w32(f, at + 12u, (uint32_t)nd->ang[k].v[2]);
                    } else {
                        const sa1_key3 *K = c == 0u ? &nd->pos[k] : &nd->scl[k];
                        mf_w32(f, at, K->frame);
                        mf_wf(f, at + 4u, K->v[0]);
                        mf_wf(f, at + 8u, K->v[1]);
                        mf_wf(f, at + 12u, K->v[2]);
                    }
                    at += 16u;
                }
            }
        }
        at = (at + 15u) & ~15u;
        f->mdata = at;
        for (i = 0; i < f->parts; i++) {
            for (c = 0; c < nf; c++) {
                mf_w32(f, at + 4u * c, off[nf * i + c]);
                mf_w32(f, at + 4u * nf + 4u * c, cnt[nf * i + c]);
            }
            at += 8u * nf;
        }
        free(off);
        free(cnt);
    }
    f->motion = at;
    mf_w32(f, at, f->mdata);
    mf_w32(f, at + 4u, f->frames);
    mf_w32(f, at + 8u, f->type | (nf << 16));
    at += 12u;
    mf_w32(f, 8, f->motion);
    mf_w32(f, 12, 0u);
    f->n = at;
    return 1;
}

static int cmp_float(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

static void fit_rate(sa1_context *ctx, int32_t from, int32_t on, uint32_t *tried, uint32_t *loaded, uint32_t *warned)
{
    float med[1024];
    uint32_t nmed = 0, few = 0;
    const sa1_charset *cs = &ctx->chars[from];
    uint32_t a, seen[1024], ns = 0;
    *tried = *loaded = *warned = 0;
    for (a = 0; a < cs->num_actions; a++) {
        const sa1_action *ac = &cs->actions[a];
        mfile f;
        sa1_motion_id id = 0;
        uint32_t j, dup = 0, warn = 0;
        if (ac->status != SA1_ACTION_OK || ac->object != cs->main_object || ac->motion < 0) {
            continue;
        }
        for (j = 0; j < ns; j++) {
            dup |= seen[j] == (uint32_t)ac->motion;
        }
        if (dup || ns >= 1024u) {
            continue;
        }
        seen[ns++] = (uint32_t)ac->motion;
        if (!file_of_motion(&SA1_VEC(cs->motions, sa1_motion)[ac->motion], &f)) {
            continue;
        }
        (*tried)++;
        if (load(ctx, &f, &id, NULL) == SA1_OK) {
            uint32_t cnt = 0;
            float md = sa1mo_fit_median(ctx, sa1mo_find(ctx, id), on, &cnt);
            (*loaded)++;
            if (cnt >= 8u && nmed < 1024u) {
                med[nmed++] = md;
            } else {
                few++;
            }
            if (sa1_motion_fits(ctx, id, on, &warn) == SA1_OK && warn) {
                (*warned)++;
            }
            sa1_motion_free(ctx, id);
        }
        mf_free(&f);
    }
    qsort(med, nmed, sizeof med[0], cmp_float);
    {
        uint32_t i;
        printf("    %s on %s: %u motions key 8+ part positions (%u fewer); their medians:", k_kinds[from], k_kinds[on], (unsigned)nmed,
               (unsigned)few);
        for (i = 0; i < nmed; i++) {
            printf(" %.3f", (double)med[i]);
        }
        printf("\n");
    }
}

static void t_fit(sa1_context *ctx)
{
    uint32_t t1, l1, w1, t2, l2, w2, t3, l3, w3;
    printf("L8 fit check: the game's own Knuckles motions on Sonic's body, Sonic's own, Knuckles' own (read from the disc now)\n");
    fit_rate(ctx, SA1_CHAR_KNUCKLES, SA1_CHAR_SONIC, &t1, &l1, &w1);
    fit_rate(ctx, SA1_CHAR_SONIC, SA1_CHAR_SONIC, &t2, &l2, &w2);
    fit_rate(ctx, SA1_CHAR_KNUCKLES, SA1_CHAR_KNUCKLES, &t3, &l3, &w3);
    printf("    Knuckles on Sonic: %u motions, %u load, %u warned\n", (unsigned)t1, (unsigned)l1, (unsigned)w1);
    printf("    Sonic on Sonic:    %u motions, %u load, %u warned\n", (unsigned)t2, (unsigned)l2, (unsigned)w2);
    printf("    Knuckles on his own body: %u motions, %u load, %u warned\n", (unsigned)t3, (unsigned)l3, (unsigned)w3);
    det_u32(w1);
    det_u32(w2);
    CHECK(l1 > 0u && l2 > 0u, "L8: the game's motions convert and load (%u of %u Knuckles', %u of %u Sonic's)", (unsigned)l1,
          (unsigned)t1, (unsigned)l2, (unsigned)t2);
    /* photo 6.5's rule: keep the warning only if it warns on most and never on Sonic's own. The medians above (a quarter of the
       parts' lengths is the plan's threshold) decide it; libsa1 0.7 dropped it (src/sa1_motion.c THE FIT): *warn is always 0 */
    CHECK(w1 == 0u && w2 == 0u && w3 == 0u, "L8: sa1_motion_fits warns on none (the dropped check: Knuckles on Sonic %u, Sonic %u, "
          "Knuckles %u); the medians above are the measure", (unsigned)w1, (unsigned)w2, (unsigned)w3);
}
/* ---- L9 re-creation; the stop keys ------------------------------------------------------------------------------------ */
static int copy_has_stops(const struct sa1g_world *w, uint32_t g, uint32_t parts, uint32_t nf, uint32_t *lists)
{
    uint32_t md, i, c;
    const uint8_t *H;
    *lists = 0;
    if (g == 0u) {
        return 0;
    }
    H = (const uint8_t *)sa1g_world_ptr(w, g);
    md = sa1_rd32(H);
    for (i = 0; i < parts; i++) {
        for (c = 0; c < nf; c++) {
            const uint8_t *E = (const uint8_t *)sa1g_world_ptr(w, md) + 8u * nf * i;
            uint32_t p = sa1_rd32(E + 4u * c), n = sa1_rd32(E + 4u * (nf + c));
            const uint8_t *K;
            if (p == 0u) {
                continue;
            }
            K = (const uint8_t *)sa1g_world_ptr(w, p);
            if (sa1_rd32(K + 16u * n) != 0xFFFFFFFFu || memcmp(K + 16u * n + 4u, K + 16u * (n - 1u) + 4u, 12) != 0) {
                return 0;
            }
            (*lists)++;
        }
    }
    return 1;
}

static int geom_copy(sa1_context *ctx, sa1_character_id id, float *out, uint32_t cap, uint32_t *n)
{
    const sa1_geometry *g = NULL;
    *n = 0;
    if (sa1_character_geometry(ctx, id, &g) != SA1_OK || g == NULL || g->positions == NULL || 3u * g->num_vertices > cap) {
        return 0;
    }
    *n = 3u * g->num_vertices;
    memcpy(out, g->positions, sizeof(float) * *n);
    return 1;
}

static void t_recreate(sa1_context *ctx)
{
    static float ga[3u * 65536u], gb[3u * 65536u];
    sa1_motion_id m = body_file(ctx, SA1_CHAR_SONIC, 60, 7, MF_TYPE7, 91u);
    uint32_t round, na = 0, nb = 0, lists = 0, stops = 0, copies = 0;
    printf("L9 re-creation: the copy made again at the next use, the pose the same; a stop key after every list\n");
    for (round = 0; round < 2u; round++) {
        sa1_character_id id = mk(ctx, SA1_CHAR_SONIC, 300.0f);
        sa1_emote_step s = step_of(SA1_EMOTE_MOTION, m, SA1_EMOTE_PLAY_LOOP, 0.0f, -1);
        const struct sa1g_world *w;
        sa1mo_world_stats ms;
        if (id == 0) {
            break;
        }
        run(ctx, id, 8);
        if (play(ctx, id, 1, &s, -1, 0) != SA1_OK) {
            printf("    round %u: %s\n", (unsigned)round, sa1_last_error(ctx));
        }
        run(ctx, id, 47);
        w = sa1_character_world(ctx, id);
        sa1mo_world_stats_get(w, &ms);
        copies += ms.copies_made;
        stops += copy_has_stops(w, sa1mo_world_copy_of(w, m), sa1mo_find(ctx, m)->parts, sa1mo_find(ctx, m)->nf, &lists);
        geom_copy(ctx, id, round ? gb : ga, 3u * 65536u, round ? &nb : &na);
        sa1_character_destroy(ctx, id);
    }
    CHECK(copies == 2u && stops == 2u && lists > 0u, "L9: each new world made its own copy (%u in all), every list (%u) ends with a stop key",
          (unsigned)copies, (unsigned)lists);
    CHECK(na > 0u && na == nb && memcmp(ga, gb, sizeof(float) * na) == 0, "L9: the pose after the re-creation equals the first (%u floats)",
          (unsigned)na);
    sa1_motion_free(ctx, m);
}

/* ---- L10 32 steps --------------------------------------------------------------------------------------------------- */
static void t_steps32(sa1_context *ctx)
{
    sa1_character_id id = mk(ctx, SA1_CHAR_KNUCKLES, 100.0f);
    sa1_motion_id m[4];
    sa1_emote_step s[33];
    uint32_t i, seen = 0, last = 0xFFFFFFFFu, bad = 0;
    sa1_status st;
    printf("L10 32 steps: their own blends and speeds, in order; 33 refused\n");
    for (i = 0; i < 4u; i++) {
        m[i] = body_file(ctx, SA1_CHAR_KNUCKLES, 10u + 4u * i, 3, i & 1u ? MF_TYPE7 : 0u, 100u + i);
    }
    if (id == 0 || !m[0] || !m[1] || !m[2] || !m[3]) {
        CHECK(0, "L10: made");
        return;
    }
    run(ctx, id, 6);
    for (i = 0; i < 33u; i++) {
        s[i] = i % 4u == 3u ? step_of(SA1_EMOTE_ROW, 0, SA1_EMOTE_PLAY_ONCE, 1.0f, (int32_t)(i % 5u))
                            : step_of(SA1_EMOTE_MOTION, m[i % 4u], SA1_EMOTE_PLAY_ONCE, 0.5f + 0.25f * (float)(i % 6u),
                                      (int32_t)(i % 9u) - 1);
    }
    st = play(ctx, id, 33, s, 4, 0);
    CHECK(st == SA1_ERR_INVALID_ARGUMENT && strstr(sa1_last_error(ctx), "count 33") != NULL, "L10: 33 steps refused: \"%s\"",
          sa1_last_error(ctx));
    st = play(ctx, id, 32, s, 4, SA1_EMOTE_NO_TRAIL);
    CHECK(st == SA1_OK, "L10: 32 steps taken (%s)", st ? sa1_last_error(ctx) : "ok");
    for (i = 0; i < 4000u; i++) {
        sa1_state_ex x;
        if (tick(ctx, id) != 0) {
            break;
        }
        xstate(ctx, id, &x);
        if (x.emote_state == SA1_EMOTE_STATE_NONE) {
            break;
        }
        if ((uint32_t)x.emote_item != last) {
            bad += last != 0xFFFFFFFFu && (uint32_t)x.emote_item != last + 1u;
            last = (uint32_t)x.emote_item;
            seen++;
            det_u32(i);
        }
    }
    CHECK(seen == 32u && bad == 0u && last == 31u, "L10: the 32 steps played in order (%u seen, %u out of order) in %u pairs",
          (unsigned)seen, (unsigned)bad, (unsigned)i);
    {
        /* a step naming an animation file that is not loaded (freed; freed while a world plays it): SA1_ERR_NOT_FOUND, as every
           call with the id after sa1_motion_free ("host motions"; v-b2-p1's W4 of 2026-12-13 found SA1_ERR_INVALID_ARGUMENT) */
        sa1_emote_step g;
        sa1_status f0, q0, q1, f1, i1, q2;
        sa1_motion_info mi;
        char w0[160], w2[160];
        run(ctx, id, 30);
        f0 = sa1_motion_free(ctx, m[0]);
        g = step_of(SA1_EMOTE_MOTION, m[0], SA1_EMOTE_PLAY_ONCE, 0.0f, -1);
        q0 = play(ctx, id, 1, &g, 4, 0);
        snprintf(w0, sizeof w0, "%s", sa1_last_error(ctx));
        m[0] = 0;
        g = step_of(SA1_EMOTE_MOTION, m[1], SA1_EMOTE_PLAY_LOOP, 0.0f, -1);
        q1 = play(ctx, id, 1, &g, 4, 0);
        run(ctx, id, 10);
        f1 = sa1_motion_free(ctx, m[1]);
        memset(&mi, 0, sizeof mi);
        mi.struct_size = sizeof mi;
        i1 = sa1_motion_info_get(ctx, m[1], &mi);
        q2 = play(ctx, id, 1, &g, 4, 0);
        snprintf(w2, sizeof w2, "%s", sa1_last_error(ctx));
        m[1] = 0;
        sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_NOW);
        run(ctx, id, 4);
        CHECK((f0 == SA1_OK || f0 == SA1_PARTIAL) && q0 == SA1_ERR_NOT_FOUND && strstr(w0, "is not loaded") != NULL,
              "L10: a step naming a freed animation file: %s \"%s\" (the free: %s)", sa1_status_string(q0), w0,
              sa1_status_string(f0));
        CHECK(q1 == SA1_OK && f1 == SA1_PARTIAL && i1 == SA1_ERR_NOT_FOUND && q2 == SA1_ERR_NOT_FOUND &&
                  strstr(w2, "is not loaded") != NULL,
              "L10: freed while it plays: %s, its info then %s, a step naming it %s \"%s\"", sa1_status_string(f1),
              sa1_status_string(i1), sa1_status_string(q2), w2);
    }
    sa1_character_destroy(ctx, id);
    for (i = 0; i < 4u; i++) {
        sa1_motion_free(ctx, m[i]);
    }
}

/* ---- L11 the animation block full; the free extension space per kind ------------------------------------------------- */
static void t_block(sa1_context *ctx)
{
    static const int32_t kinds[9] = { 0, 1, 2, 3, 4, 5, 6, 7, 8 };
    sa1_character_id id = mk(ctx, SA1_CHAR_SONIC, 100.0f);
    sa1_motion_id big[5];
    sa1_emote_step s[5];
    uint32_t i, faults0;
    sa1_status st;
    sa1mo_world_stats ms;
    printf("L11 the animation block: full, the lazy users, empty again; the free extension space per kind\n");
    for (i = 0; i < 5u; i++) {
        big[i] = body_file(ctx, SA1_CHAR_SONIC, 2000, 1700, 0, 200u + i);
        s[i] = step_of(SA1_EMOTE_MOTION, big[i], SA1_EMOTE_PLAY_LOOP, 0.0f, -1);
    }
    if (id == 0 || !big[0] || !big[4]) {
        CHECK(0, "L11: made");
        return;
    }
    {
        sa1_motion_info info;
        memset(&info, 0, sizeof info);
        info.struct_size = sizeof info;
        sa1_motion_info_get(ctx, big[0], &info);
        NOTE("L11: each big file's copy takes %u bytes", (unsigned)info.copy_bytes);
    }
    run(ctx, id, 6);
    for (i = 0; i < 4u; i++) {
        s[i].play = i == 3u ? SA1_EMOTE_PLAY_LOOP : SA1_EMOTE_PLAY_ONCE;
    }
    st = play(ctx, id, 4, s, -1, 0);
    CHECK(st == SA1_OK, "L11: 4 big steps copied (%s)", st ? sa1_last_error(ctx) : "ok");
    run(ctx, id, 4);
    st = play(ctx, id, 1, &s[4], -1, SA1_EMOTE_APPEND);
    CHECK(st == SA1_ERR_LIMIT && strstr(sa1_last_error(ctx), "the emote is too long") != NULL,
          "L11: a fifth one behind them does not fit the block: %s \"%s\"", sa1_status_string(st), sa1_last_error(ctx));
    /* the lazy users of segment 0x18 still allocate: a host object near, a look, a face; 600 pairs */
    faults0 = (uint32_t)g_faults;
    {
        sa1_hostobj_desc d;
        sa1_look lk;
        uint32_t ho = 0;
        memset(&d, 0, sizeof d);
        d.struct_size = sizeof d;
        d.kind = SA1_HOSTOBJ_TARGET;
        d.position[0] = 130.0f;
        d.position[1] = 10.0f;
        d.position[2] = 100.0f;
        d.armor = -1;
        d.touch = -1;
        d.num_shapes = 1;
        d.shapes[0].form = SA1_SHAPE_SPHERE;
        d.shapes[0].size[0] = 6.0f;
        CHECK(sa1_hostobj_add(ctx, &d, &ho) == SA1_OK, "L11: a host object added beside the full block");
        memset(&lk, 0, sizeof lk);
        lk.struct_size = sizeof lk;
        lk.kind = SA1_LOOK_POINT;
        lk.point[0] = 130.0f;
        lk.point[1] = 10.0f;
        lk.point[2] = 100.0f;
        CHECK(sa1_character_look(ctx, id, &lk) == SA1_OK, "L11: a look started (%s)", sa1_last_error(ctx));
        CHECK(sa1_character_face(ctx, id, "C", 0) == SA1_OK, "L11: a face started (%s)", sa1_last_error(ctx));
        CHECK(run(ctx, id, 600) == 0 && (uint32_t)g_faults == faults0, "L11: 600 pairs with the full block, no fault");
        sa1_hostobj_remove(ctx, ho, SA1_HOSTOBJ_REMOVE_SILENT);
    }
    sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_NOW);
    run(ctx, id, 4);
    sa1mo_world_stats_get(sa1_character_world(ctx, id), &ms);
    CHECK(ms.has_block && ms.copies == 0u && ms.empties >= 1u, "L11: no emote holds a copy: the block is empty (%u copies, %u empties)",
          (unsigned)ms.copies, (unsigned)ms.empties);
    st = play(ctx, id, 1, &s[4], -1, 0);
    CHECK(st == SA1_OK && run(ctx, id, 30) == 0, "L11: the emptied block takes a new copy (%s)", st ? sa1_last_error(ctx) : "ok");
    sa1_character_destroy(ctx, id);
    for (i = 0; i < 5u; i++) {
        sa1_motion_free(ctx, big[i]);
    }
    /* the free extension space per kind: a world of each kind makes its block (the self-check line's numbers) */
    for (i = 0; i < 9u; i++) {
        int32_t kind = kinds[i];
        sa1_character_id c = mk(ctx, kind, 100.0f);
        sa1_motion_id m = body_file(ctx, kind, 20, 3, 0, 300u + i);
        sa1_emote_step one = step_of(SA1_EMOTE_MOTION, m, SA1_EMOTE_PLAY_ONCE, 0.0f, -1);
        if (c == 0 || m == 0) {
            continue;
        }
        run(ctx, c, 30);
        st = play(ctx, c, 1, &one, -1, 0);
        sa1mo_world_stats_get(sa1_character_world(ctx, c), &ms);
        if (st == SA1_OK) {
            printf("    %-11s free extension space %u bytes before its animation block of %u bytes (%.1f MB after it)\n", k_kinds[kind],
                   (unsigned)ms.free_before, (unsigned)ms.block_bytes, (double)(ms.free_before - ms.block_bytes) / 1048576.0);
            CHECK(ms.block_bytes == SA1_MOTION_WORLD_BUDGET && ms.free_before >= ms.block_bytes + SA1MO_EXT_RESERVE,
                  "L11 %s: the block takes %u of %u free bytes, at least 1 MiB stays for the lazy users", k_kinds[kind],
                  (unsigned)ms.block_bytes, (unsigned)ms.free_before);
        } else {
            NOTE("L11 %s: %s (%s)", k_kinds[kind], sa1_status_string(st), sa1_last_error(ctx));
        }
        sa1_character_destroy(ctx, c);
        sa1_motion_free(ctx, m);
    }
}

/* ---- L12 the render hint (b2-p1's note "char" in src/sa1_character.c) ---------------------------------------------------- */
#ifndef MOTION_TEST_CHAR
#define MOTION_TEST_CHAR 0
#endif
static void t_hint(sa1_context *ctx)
{
    sa1_character_id id = mk(ctx, SA1_CHAR_SONIC, 100.0f);
    sa1_motion_id m = body_file(ctx, SA1_CHAR_SONIC, 60, 7, 0, 401u);
    sa1_emote_step s = step_of(SA1_EMOTE_MOTION, m, SA1_EMOTE_PLAY_LOOP, 0.0f, -1);
    sa1w_hint_info hi;
    const sa1_render *r = NULL;
    int32_t valid_row = -1, valid_motion = -1;
    printf("L12 the render hint: none while a MOTION step draws\n");
    if (id == 0 || m == 0) {
        CHECK(0, "L12: made");
        return;
    }
    run(ctx, id, 10);
    sa1_character_render(ctx, id, 0.5f, &r);
    if (sa1w_test_hint(ctx, id, &hi) == SA1_OK) {
        valid_row = hi.valid;
    }
    play(ctx, id, 1, &s, -1, 0);
    run(ctx, id, 30);
    sa1_character_render(ctx, id, 0.5f, &r);
    if (sa1w_test_hint(ctx, id, &hi) == SA1_OK) {
        valid_motion = hi.valid;
    }
#if MOTION_TEST_CHAR
    CHECK(valid_row == 1 && valid_motion == 0, "L12: the standing pair has its hint (%d), the MOTION step's has none (%d)",
          (int)valid_row, (int)valid_motion);
#else
    NOTE("L12 not run: src/sa1_character.c of this snapshot has no MOTION hint yet (b2-p1's note \"char\"): standing %d, MOTION %d",
         (int)valid_row, (int)valid_motion);
#endif
    sa1_character_destroy(ctx, id);
    sa1_motion_free(ctx, m);
}

/* ---- S1 the self-check line ------------------------------------------------------------------------------------------- */
static void t_selfcheck(sa1_context *ctx)
{
    uint32_t i, ready = 0, kinds = 0, filled = 1;
    (void)ctx;
    printf("S1 the self-check line: once, its numbers filled at run time\n");
    for (i = 0; i < g_nlines; i++) {
        const char *l = g_lines[i];
        unsigned a = 0, b = 0;
        const char *q;
        if (strncmp(l, "animation files: libsa1 motion reader ready (API 1)", 51) == 0) {
            ready++;
        } else if (strncmp(l, "animation files: ", 17) != 0) {
            continue;
        }
        kinds++;
        q = strstr(l, "free extension space ");
        if (q == NULL || sscanf(q, "free extension space %u bytes before its animation block of %u bytes", &a, &b) != 2 || a == 0u ||
            b == 0u) {
            filled = 0;
        }
    }
    CHECK(ready == 1u && kinds >= 1u && filled, "S1: \"animation files: libsa1 motion reader ready (API 1) ...\" logged %u time(s), "
          "%u kind line(s), numbers filled", (unsigned)ready, (unsigned)kinds);
}
/* ---- E2 play-all (Eggman's and Tikal's every entry) -------------------------------------------------------------------- */
static void t_playall(sa1_context *ctx)
{
    static const int32_t kinds[2] = { SA1_CHAR_EGGMAN, SA1_CHAR_TIKAL };
    uint32_t ki;
    printf("E2 play-all: every entry of Eggman's and Tikal's lists to its end (120 pairs if looped), the heap where it started\n");
    for (ki = 0; ki < 2u; ki++) {
        int32_t kind = kinds[ki];
        sa1_character_id id = mk(ctx, kind, 100.0f);
        uint32_t n, i, played = 0, refused = 0, heap0, heap1, faults0 = (uint32_t)g_faults;
        g_twin = mk(ctx, kind, 400.0f);
        if (id == 0 || g_twin == 0) {
            CHECK(0, "E2 %s: made", k_kinds[kind]);
            continue;
        }
        run(ctx, g_twin, 6);
        run(ctx, id, 6);
        if (!gate_open(ctx, id)) {
            NOTE("E2 %s: not run: step E's gate is closed in this archive", k_kinds[kind]);
            sa1_character_destroy(ctx, id);
            continue;
        }
        run(ctx, id, 4);
        run(ctx, g_twin, 4);
        heap0 = heap_total(ctx, g_twin);
        n = sa1_emote_count(ctx, kind, SA1_EMOTE_FORM_NORMAL);
        for (i = 0; i < n; i++) {
            sa1_emote_info info;
            sa1_emote_step s;
            sa1_status st;
            uint32_t k;
            memset(&info, 0, sizeof info);
            info.struct_size = sizeof info;
            if (sa1_emote_get(ctx, kind, 0, i, &info) != SA1_OK) {
                continue;
            }
            if (info.source == SA1_EMOTE_EVENT && sa1_emote_event_load(ctx, kind, info.index) != SA1_OK) {
                refused++;
                continue;
            }
            s = step_of(info.source, info.index, SA1_EMOTE_PLAY_DEFAULT, 0.0f, -1);
            st = play(ctx, id, 1, &s, -1, 0);
            if (st != SA1_OK) {
                refused++;
                printf("    %s %s: %s: %s\n", k_kinds[kind], info.internal_name ? info.internal_name : "?", sa1_status_string(st),
                       sa1_last_error(ctx));
                continue;
            }
            for (k = 0; k < 2000u; k++) {
                sa1_state_ex x;
                if (tick2(ctx, id) != 0) {
                    break;
                }
                xstate(ctx, id, &x);
                if (x.emote_state == SA1_EMOTE_STATE_NONE && k > 2u) {
                    break;
                }
                if (info.play == SA1_EMOTE_PLAY_LOOP && k >= 120u) {
                    sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_BLEND);
                }
            }
            played++;
            for (k = 0; k < 4u; k++) {
                tick2(ctx, id);
            }
        }
        heap1 = heap_total(ctx, id);
        heap0 = heap_total(ctx, g_twin);
        CHECK(played == n && refused == 0u && (uint32_t)g_faults == faults0 && heap1 == heap0 &&
                  ((kind == SA1_CHAR_EGGMAN && n == 47u) || (kind == SA1_CHAR_TIKAL && n == 45u)),
              "E2 %s: %u of %u entries played to their end, %u refused, no fault, the game heap %u = the idle twin's %u", k_kinds[kind],
              (unsigned)played, (unsigned)n, (unsigned)refused, (unsigned)heap1, (unsigned)heap0);
        sa1_character_destroy(ctx, id);
        sa1_character_destroy(ctx, g_twin);
        g_twin = 0;
    }
}

/* ---- E3 identity ---------------------------------------------------------------------------------------------------- */
static void t_identity(sa1_context *ctx)
{
    static const int32_t kinds[2] = { SA1_CHAR_EGGMAN, SA1_CHAR_TIKAL };
    uint32_t ki;
    printf("E3 identity: two worlds of each, 1300 pairs, one playing 20 emotes with input cancels\n");
    for (ki = 0; ki < 2u; ki++) {
        int32_t kind = kinds[ki];
        sa1_character_id a = mk(ctx, kind, 100.0f), b = mk(ctx, kind, 100.0f);
        sa1_motion_id m = body_file(ctx, kind, 50, 6, 0, 500u + (uint32_t)kind);
        uint32_t i, same = 1, emotes = 0, emoting = 0, s = 77u + (uint32_t)kind, n;
        if (a == 0 || b == 0 || m == 0) {
            CHECK(0, "E3 %s: made", k_kinds[kind]);
            continue;
        }
        run(ctx, a, 6);
        run(ctx, b, 6);
        if (!gate_open(ctx, a)) {
            NOTE("E3 %s: not run: step E's gate is closed in this archive", k_kinds[kind]);
            goto done;
        }
        run(ctx, a, 2);
        run(ctx, b, 2);
        n = sa1_emote_count(ctx, kind, SA1_EMOTE_FORM_NORMAL);
        for (i = 0; i < 1300u; i++) {
            float sx = 0.0f;
            gstate ga, gb;
            sa1_state_ex x;
            if (i % 60u == 59u) {
                sx = 0.9f;              /* a stick input: it cancels the emote of a */
            }
            if (i % 60u == 10u && emotes < 20u) {
                sa1_emote_step st1;
                sa1_emote_info info;
                uint32_t pick = rnd(&s) % (n + 1u);
                memset(&info, 0, sizeof info);
                info.struct_size = sizeof info;
                if (pick == n || sa1_emote_get(ctx, kind, 0, pick, &info) != SA1_OK || info.source == SA1_EMOTE_EVENT) {
                    st1 = step_of(SA1_EMOTE_MOTION, m, SA1_EMOTE_PLAY_LOOP, 0.0f, -1);
                } else {
                    st1 = step_of(info.source, info.index, SA1_EMOTE_PLAY_LOOP, 0.0f, -1);
                }
                emotes += play(ctx, a, 1, &st1, -1, 0) == SA1_OK;
            }
            if (tick_in(ctx, a, sx, 0.0f, 0u) != 0 || tick_in(ctx, b, sx, 0.0f, 0u) != 0) {
                same = 0;
                break;
            }
            gstate_of(ctx, a, &ga);
            gstate_of(ctx, b, &gb);
            if (!gsame(&ga, &gb)) {
                if (same) {
                    printf("    %s: pair %u differs\n", k_kinds[kind], (unsigned)i);
                }
                same = 0;
            }
            xstate(ctx, a, &x);
            emoting += x.emote_state != SA1_EMOTE_STATE_NONE;
        }
        CHECK(same && emotes == 20u && emoting > 200u,
              "E3 %s: 1300 pairs, %u emotes (%u pairs emoting) with input cancels: position, speed, mode, action, flags, rings and rand "
              "identical to the twin's", k_kinds[kind], (unsigned)emotes, (unsigned)emoting);
    done:
        sa1_character_destroy(ctx, a);
        sa1_character_destroy(ctx, b);
        sa1_motion_free(ctx, m);
    }
}

/* ---- the list ------------------------------------------------------------------------------------------------------- */
typedef struct test_case {
    const char *name;
    void (*fn)(sa1_context *ctx);
} test_case;

static const test_case k_tests[] = {
    { "parse", t_parse },       { "refusals", t_refusals }, { "fuzz", t_fuzz },         { "play", t_play },
    { "blends", t_blends },     { "append", t_append },     { "eggtik", t_eggtik },     { "fit", t_fit },
    { "recreate", t_recreate }, { "steps32", t_steps32 },   { "block", t_block },       { "hint", t_hint },
    { "playall", t_playall },   { "identity", t_identity }, { "selfcheck", t_selfcheck },
};

static int selected(const char *only, const char *name)
{
    const char *p;
    size_t n = strlen(name);
    if (only == NULL) {
        return 1;
    }
    for (p = only; *p;) {
        const char *e = strchr(p, ',');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        if (l == n && strncmp(p, name, n) == 0) {
            return 1;
        }
        p += l + (e ? 1u : 0u);
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *only = NULL;
    sa1_context *ctx = NULL;
    sa1_host h;
    sa1_coords co;
    sa1_load_options lo;
    sa1_status st;
    size_t i;
    int a;
    double t0;
    setvbuf(stdout, NULL, _IONBF, 0);
    for (a = 1; a < argc; a++) {
        if (!strcmp(argv[a], "--verbose")) {
            g_verbose = 1;
        } else if (!strcmp(argv[a], "--only") && a + 1 < argc) {
            only = argv[++a];
        } else if (!strcmp(argv[a], "--seed") && a + 1 < argc) {
            g_seed = (uint32_t)strtoul(argv[++a], NULL, 0);
        } else if (!strcmp(argv[a], "--fuzz") && a + 1 < argc) {
            g_fuzz = (uint32_t)strtoul(argv[++a], NULL, 0);
        } else if (!strcmp(argv[a], "--list")) {
            for (i = 0; i < sizeof k_tests / sizeof k_tests[0]; i++) {
                printf("%s\n", k_tests[i].name);
            }
            return 0;
        } else {
            g_gdi = argv[a];
        }
    }
    if (g_gdi == NULL) {
        g_gdi = getenv("SA1_TEST_GDI");
    }
    if (g_gdi == NULL) {
        printf("motion_test: needs the disc (GDI argument or SA1_TEST_GDI)\n");
        return 2;
    }
    if (g_seed == 0u) {
        g_seed = 1u;
    }
    sa1_host_defaults(&h);
    h.log = log_cb;
    h.log_level = SA1_LOG_INFO;
    if (sa1_init(&h, &ctx) != SA1_OK) {
        printf("sa1_init failed\n");
        return 1;
    }
    memset(&co, 0, sizeof co);
    co.struct_size = sizeof co;
    sa1_coords_preset(SA1_COORDS_PRESET_NATIVE, &co);
    sa1_set_coords(ctx, &co);
    memset(&lo, 0, sizeof lo);
    lo.struct_size = sizeof lo;
    lo.characters = SA1_CHAR_MASK_ALL;
    lo.flags = SA1_LOAD_DEFAULT | SA1_LOAD_SUPER_FORMS;
    st = sa1_load_disc(ctx, g_gdi, &lo);
    if (SA1_FAILED(st) || scene(ctx) != 0) {
        printf("sa1_load_disc: %s: %s\n", sa1_status_string(st), sa1_last_error(ctx));
        sa1_shutdown(ctx);
        return 1;
    }
    printf("libsa1 %s (SA1_API_MOTION %d, SA1_API_EMOTE_EX %d; SA1EM_EGGTIK_BUILT %d: step E is open in the -O0 archive, in an optimised one once 1)\n",
           sa1_version_string(), SA1_API_MOTION, SA1_API_EMOTE_EX, SA1EM_EGGTIK_BUILT);
    g_logcap = 1;
    for (i = 0; i < sizeof k_tests / sizeof k_tests[0]; i++) {
        if (!selected(only, k_tests[i].name)) {
            continue;
        }
        t0 = tu_now_ms();
        k_tests[i].fn(ctx);
        printf("  (%s: %.1f s)\n", k_tests[i].name, (tu_now_ms() - t0) / 1000.0);
    }
    sa1_shutdown(ctx);
    printf("DETERMINISM %016llx\n", (unsigned long long)g_det);
    printf("motion_test: %d ok, %d failed, %d world faults\n", g_ok, g_fail, g_faults);
    return g_fail || g_faults ? 1 : 0;
}