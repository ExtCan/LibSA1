/*
 * sethost_test.c - the SET host state (1.0.0-beta2, lane b2-o-host): the checkpoint store and the switch flags across
 * re-made worlds (libsa1.h "SET host state", SA1_API_SET_HOST; src/sa1_sethost.h; sadc docs/research/gsa1_100_b2.md 4.1,
 * gsa1_100_plan.md 3.3 with its Review R100.10, R100.12; build/research/plan100b2/r3/section.md 6.2, 7.1). Built and run by
 * tests/build_sethost.py; needs the user's GD-ROM dump (argument or SA1_TEST_GDI). LIB's build.py --test runs none of it.
 *
 * Cases (sethost_test --list; --only NAME[,NAME]):
 *   refusals    every call's refusals: NULL, struct_size short, a bad put (valid, flags, reserved, the clock, a position),
 *               a character id out of range or gone; a context without records; a world that has run no pair with records;
 *               in a build without chunk B's code every call answers SA1_ERR_UNSUPPORTED "B did not land in this build"
 *   quiet       a world with records whose host never used the host state: nothing written (the store and the flags 0)
 *   store       an O Save Point record touched by Sonic: SA1_SET_EVENT_BROKEN from the record's slot, then the getter's
 *               store equals the world's own B_8C78C590 byte for byte (the original's store after the same touch: the
 *               --orig run of build_sethost.py, the harness against libsa1's replay of savept_ec1)
 *   restore     the store put into a re-made world: at its first pair the game's restore 8C064EB2 ran - the place and the
 *               angles are the store's, the clock its time, the rings 0, the item bit 0x8000 and its 120-step task
 *   keep_rings  the same with SA1_SET_CP_KEEP_RINGS: the rings the restore took are given back; a negative control without
 *   relight     the record's state USED: the re-made world's Save Point starts lit (mode 3), no new BROKEN
 *   rebuild     a world re-made between get and put: the old report is never the new world's; the put waits for the new
 *               world's first pair; a get before it is refused
 *   switch      a switch pressed in world A (its flag by id, A's own change), the host's put written into world B (made
 *               later, far away) by id, B's O LINE RING with that id shows its rings; merge by id; A's own unread change
 *               wins over a put; read back each pair
 *   timer       the timer kind runs out in the world that pressed it: B never ends it itself; the host's next put does
 *   rocket      a rocket's launcher is never freed while its flying part carries the character (removed during the ride:
 *               deferred until SetInputP 24, then freed)
 * DETERMINISM_SETHOST: the store after the touch, the restored place, the switch rounds (x86 = x64: build_sethost.py).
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
#include "sa1_sethost.h"
#include "test_util.h"
#include "guard_alloc.c"    /* SA1_GUARD_ALLOC=1 or --guard-alloc: every library heap block against a guard page */
#define sa1_host_defaults(h) (sa1_host_defaults(h), ga_host(h))

static int g_fail, g_ok, g_verbose, g_b;
static const char *g_gdi;
static uint32_t g_det[8];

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
#define NOTE(...)                                                                                                       \
    do {                                                                                                                \
        printf("  note  ");                                                                                             \
        printf(__VA_ARGS__);                                                                                            \
        printf("\n");                                                                                                   \
    } while (0)

/* ---- addresses (US v1.005) ---------------------------------------------------------------------------------------- */
#define A_TASK_LISTS    0x8C79F04Cu     /* task *B_8C79F04C[8] */
#define A_PLAYER_TWP    0x8C78C608u     /* playertwp[8] */
#define A_PLAYER_MWP    0x8C78C628u
#define A_PLAYER_PWP    0x8C78C668u
#define A_RINGS         0x8C752BE4u     /* Sint16 */
#define A_CLOCK_MIN     0x8C752BE1u     /* Sint8 B_8C752BE1 min, BE2 sec, BE3 frame (8C08AB20 / 8C08AB2E) */
#define A_COND          0x8C79A3E0u     /* OBJ_CONDITION[1024] */
#define A_STORE         SA1SH_ADDR_STORE
#define A_FLAGS         SA1SH_ADDR_FLAGS
#define X_ITEMBIT       0x8C07D560u     /* the 120-step item bit task (8C07D5AA) */
#define X_LAUNCHER_H    0x8C063100u     /* objexec_Rocket_H */
#define X_FLY_RIDE      0x8C063B92u     /* the flying part's ride (mode 5) */
#define X_FLY_PULL      0x8C063B72u
#define X_FLY_TAKEOFF   0x8C063B82u
#define X_FLY_WAIT      0x8C063ABCu     /* modes 0-2 (rise, wait for a player) */
#define X_FLY_END       0x8C063CEAu     /* mode 8: the launcher went during the ride (SetInputP 24 called) */

static void log_cb(void *user, int32_t level, const char *msg)
{
    (void)user;
    if (level >= SA1_LOG_WARN || g_verbose) {
        printf("    [libsa1] %s\n", msg);
    }
}

/* ---- guest memory --------------------------------------------------------------------------------------------------- */
static int arena(uint32_t g)
{
    return g != 0 && ((g >> 24) & 31u) == SA1G_SEG_ARENA;
}

static uint32_t rd32(const sa1g_world *w, uint32_t g)
{
    uint32_t v = 0;
    if (w == NULL || sa1g_world_rd32(w, g & ~3u, &v) != 0) {
        return 0;
    }
    return v;
}

static uint32_t rd16(const sa1g_world *w, uint32_t g)
{
    return (rd32(w, g & ~3u) >> (8u * (g & 2u))) & 0xFFFFu;
}

static uint32_t rd8(const sa1g_world *w, uint32_t g)
{
    return (rd32(w, g & ~3u) >> (8u * (g & 3u))) & 0xFFu;
}

static float rdf(const sa1g_world *w, uint32_t g)
{
    uint32_t v = rd32(w, g);
    float f;
    memcpy(&f, &v, 4);
    return f;
}

static void wr32(sa1g_world *w, uint32_t g, uint32_t v)
{
    if (w != NULL) {
        sa1g_world_wr32(w, g & ~3u, v);
    }
}

static void wrf(sa1g_world *w, uint32_t g, float f)
{
    uint32_t v;
    memcpy(&v, &f, 4);
    wr32(w, g, v);
}

static int same(uint32_t a, uint32_t b)
{
    return (a & 0x1FFFFFFFu) == (b & 0x1FFFFFFFu);
}

static uint32_t twp0(const sa1g_world *w)
{
    uint32_t t = rd32(w, A_PLAYER_TWP);
    return arena(t) ? t : 0u;
}

static void ppos(const sa1g_world *w, float p[3])
{
    uint32_t t = twp0(w);
    p[0] = t ? rdf(w, t + 0x20u) : 0.0f;
    p[1] = t ? rdf(w, t + 0x24u) : 0.0f;
    p[2] = t ? rdf(w, t + 0x28u) : 0.0f;
}

static int16_t rings_of(const sa1g_world *w)
{
    return (int16_t)rd16(w, A_RINGS);
}

static uint32_t clock_of(const sa1g_world *w)
{
    /* min * 3600 + sec * 60 + frame (the clock's three Sint8) */
    return rd8(w, A_CLOCK_MIN) * 3600u + rd8(w, A_CLOCK_MIN + 1u) * 60u + rd8(w, A_CLOCK_MIN + 2u);
}

static uint32_t flag_of(const sa1g_world *w, uint32_t id)
{
    return rd8(w, A_FLAGS + id);
}

static uint32_t task_mode(const sa1g_world *w, uint32_t tp)
{
    uint32_t twp = arena(tp) ? rd32(w, tp + 0x20u) : 0u;
    return arena(twp) ? rd8(w, twp) : 0xEEu;
}

static uint32_t count_exec(const sa1g_world *w, uint32_t exec, uint32_t *first)
{
    uint32_t lv, n = 0;
    if (first != NULL) {
        *first = 0;
    }
    for (lv = 0; lv < 8u; lv++) {
        uint32_t tp = rd32(w, A_TASK_LISTS + 4u * lv), guard = 0;
        while (arena(tp) && guard++ < 0x2000u) {
            if (same(rd32(w, tp + 0x10u), exec)) {
                if (first != NULL && n == 0) {
                    *first = tp;
                }
                n++;
            }
            tp = rd32(w, tp);
        }
    }
    return n;
}

static void tele(sa1g_world *w, float x, float y, float z)
{
    uint32_t t = twp0(w), m = rd32(w, A_PLAYER_MWP), p = rd32(w, A_PLAYER_PWP), k;
    if (!t) {
        return;
    }
    wrf(w, t + 0x20u, x);
    wrf(w, t + 0x24u, y);
    wrf(w, t + 0x28u, z);
    for (k = 0; k < 3; k++) {
        if (arena(m)) {
            wrf(w, m + 0x04u + 4u * k, 0.0f);
        }
        if (arena(p)) {
            wrf(w, p + 0x38u + 4u * k, 0.0f);
        }
    }
}

static void store_bytes(const sa1g_world *w, uint8_t b[SA1SH_STORE])
{
    uint32_t k;
    for (k = 0; k < SA1SH_STORE; k += 4u) {
        uint32_t v = rd32(w, A_STORE + k);
        b[k] = (uint8_t)v;
        b[k + 1u] = (uint8_t)(v >> 8);
        b[k + 2u] = (uint8_t)(v >> 16);
        b[k + 3u] = (uint8_t)(v >> 24);
    }
}

static void hex36(const uint8_t b[SA1SH_STORE], char out[2 * SA1SH_STORE + 1])
{
    uint32_t k;
    for (k = 0; k < SA1SH_STORE; k++) {
        snprintf(out + 2u * k, 3, "%02x", b[k]);
    }
}

/* ---- the scene and the characters -------------------------------------------------------------------------------- */
static int scene(sa1_context *ctx)
{
    sa1_collision_tri t[2];
    float q[4][3] = { { -3000, 0, -3000 }, { -3000, 0, 3000 }, { 3000, 0, 3000 }, { 3000, 0, -3000 } };
    sa1_status st;
    memset(t, 0, sizeof t);
    memcpy(t[0].v[0], q[0], 12);
    memcpy(t[0].v[1], q[1], 12);
    memcpy(t[0].v[2], q[2], 12);
    memcpy(t[1].v[0], q[0], 12);
    memcpy(t[1].v[1], q[2], 12);
    memcpy(t[1].v[2], q[3], 12);
    t[0].surface = t[1].surface = SA1_SURFACE_SOLID;
    st = sa1_collision_set_static(ctx, t, 2);
    if (SA1_FAILED(st)) {
        printf("  set_static: %s: %s\n", sa1_status_string(st), sa1_last_error(ctx));
        return -1;
    }
    return 0;
}

static sa1_character_id mk(sa1_context *ctx, int32_t kind, float x, float y, float z, int32_t rings)
{
    sa1_character_desc d;
    sa1_character_id id = 0;
    sa1_status st;
    memset(&d, 0, sizeof d);
    d.struct_size = sizeof d;
    d.kind = kind;
    d.flags = SA1_CREATE_WORLD | SA1_CREATE_SA1_SPACE | SA1_CREATE_ANGLES;
    d.position[0] = x;
    d.position[1] = y;
    d.position[2] = z;
    if (rings >= 0) {
        d.flags |= SA1_CREATE_START_RINGS;
        d.start_rings = rings;
    }
    st = sa1_character_create_ex(ctx, &d, &id);
    if (SA1_FAILED(st)) {
        printf("  create %d: %s: %s\n", (int)kind, sa1_status_string(st), sa1_last_error(ctx));
        return 0;
    }
    return id;
}

/* ---- running, with the SET event log ------------------------------------------------------------------------------- */
static sa1_set_event *g_ev;
static uint32_t g_nev, g_cap;
static int g_faults;

static void poll_all(sa1_context *ctx)
{
    sa1_event ev[64];
    sa1_set_event se[64];
    uint32_t n, k;
    do {
        n = 0;
        sa1_poll_events(ctx, ev, 64, &n);
        for (k = 0; k < n; k++) {
            if (ev[k].type == SA1_EVENT_FAULT || ev[k].type == SA1_EVENT_UNIMPLEMENTED) {
                g_faults++;
                printf("  event %u (fault / unimplemented) id %u\n", (unsigned)ev[k].type, (unsigned)ev[k].id);
            }
        }
    } while (n == 64);
    do {
        n = 0;
        sa1_poll_set_events(ctx, se, 64, &n);
        for (k = 0; k < n; k++) {
            if (g_nev == g_cap) {
                g_cap = g_cap ? 2u * g_cap : 1024u;
                g_ev = (sa1_set_event *)realloc(g_ev, (size_t)g_cap * sizeof *g_ev);
            }
            g_ev[g_nev++] = se[k];
            if (g_verbose) {
                printf("    set event %u record %08X cond %04X step %u\n", (unsigned)se[k].type, (unsigned)se[k].record,
                       (unsigned)se[k].condition, (unsigned)se[k].step);
            }
        }
    } while (n == 64);
}

static uint32_t n_set(uint32_t type, uint32_t record, sa1_character_id who)
{
    uint32_t i, c = 0;
    for (i = 0; i < g_nev; i++) {
        c += g_ev[i].type == type && (record == 0 || g_ev[i].record == record) && (who == 0 || g_ev[i].character == who);
    }
    return c;
}

static int tick(sa1_context *ctx, sa1_character_id id, float sx, float sy, uint32_t buttons)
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

static int run(sa1_context *ctx, sa1_character_id id, int pairs, float sx, float sy, uint32_t buttons)
{
    int i;
    for (i = 0; i < pairs; i++) {
        if (tick(ctx, id, sx, sy, buttons) != 0) {
            return -1;
        }
    }
    return 0;
}

/* ---- records -------------------------------------------------------------------------------------------------------- */
#define MAX_RECS 256u
static uint32_t g_recs[MAX_RECS], g_nrecs;

static uint32_t rec_raw(sa1_context *ctx, uint32_t type, float x, float y, float z, float p0, float p1, float p2,
                        uint32_t raw_flags, uint16_t rx, sa1_status *st_out)
{
    sa1_set_record r;
    uint32_t id = 0;
    sa1_status st;
    memset(&r, 0, sizeof r);
    r.struct_size = sizeof r;
    r.type = type;
    r.position[0] = x;
    r.position[1] = y;
    r.position[2] = z;
    r.params[0] = p0;
    r.params[1] = p1;
    r.params[2] = p2;
    r.flags = raw_flags;
    r.raw_ang[0] = rx;
    r.user = 0x5000u + g_nrecs;
    st = sa1_set_add(ctx, &r, &id);
    if (st_out != NULL) {
        *st_out = st;
    } else if (st != SA1_OK) {
        printf("  sa1_set_add type %u: %s: %s\n", (unsigned)type, sa1_status_string(st), sa1_last_error(ctx));
    }
    if (st == SA1_OK && g_nrecs < MAX_RECS) {
        g_recs[g_nrecs++] = id;
    }
    return id;
}

static uint32_t rec(sa1_context *ctx, uint32_t type, float x, float y, float z, float p0, float p1, float p2)
{
    return rec_raw(ctx, type, x, y, z, p0, p1, p2, 0u, 0u, NULL);
}

static void clear_recs(sa1_context *ctx)
{
    uint32_t i;
    for (i = 0; i < g_nrecs; i++) {
        sa1_set_remove(ctx, g_recs[i]);
    }
    g_nrecs = 0;
}

static uint32_t task_of(const sa1g_world *w, uint32_t id)
{
    int32_t k = sa1w_set_world_slot(w, id);
    uint32_t c, tp;
    if (k < 0) {
        return 0;
    }
    c = A_COND + 0x10u * (uint32_t)k;
    tp = rd32(w, c + 4u);
    return arena(tp) && rd32(w, tp + 0x1Cu) == c && rd32(w, tp + 0x10u) != 0 ? tp : 0u;
}

static uint32_t cond_of(const sa1g_world *w, uint32_t id)
{
    int32_t k = sa1w_set_world_slot(w, id);
    return k < 0 ? 0xFFFFFFFFu : rd16(w, A_COND + 0x10u * (uint32_t)k + 2u);
}

static int type_available(sa1_context *ctx, uint32_t type)
{
    sa1_object_info oi;
    memset(&oi, 0, sizeof oi);
    oi.struct_size = sizeof oi;
    return sa1_object_info_get(ctx, type, &oi) == SA1_OK && oi.available;
}

static int has_err(sa1_context *ctx, const char *needle)
{
    return strstr(sa1_last_error(ctx), needle) != NULL;
}

static sa1_set_checkpoint cp_blank(void)
{
    sa1_set_checkpoint c;
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    return c;
}

/* ---- refusals ------------------------------------------------------------------------------------------------------ */
static void t_refusals(sa1_context *ctx)
{
    sa1_set_checkpoint cp = cp_blank(), out = cp_blank(), bad;
    uint32_t on = 7, ch = 7;
    sa1_character_id s, gone, ids[4];
    sa1_status a, b, c, d;
    uint32_t i, ok;
    float nan = sqrtf(-1.0f);
    printf("refusals: every call's refusals\n");
    clear_recs(ctx);
    cp.valid = 1;
    a = sa1_set_checkpoint_get(NULL, 1, &out);
    b = sa1_set_checkpoint_put(NULL, 1, &cp);
    c = sa1_set_switch_get(NULL, 1, &on, &ch);
    d = sa1_set_switch_put(NULL, 0);
    CHECK(a == SA1_ERR_INVALID_ARGUMENT && b == SA1_ERR_INVALID_ARGUMENT && c == SA1_ERR_INVALID_ARGUMENT &&
              d == SA1_ERR_INVALID_ARGUMENT && on == 0 && ch == 0,
          "a NULL context: SA1_ERR_INVALID_ARGUMENT from all four (%d %d %d %d), the switch outs zeroed", (int)a, (int)b,
          (int)c, (int)d);
    a = sa1_set_checkpoint_get(ctx, 1, NULL);
    b = sa1_set_checkpoint_put(ctx, 1, NULL);
    CHECK(a == SA1_ERR_INVALID_ARGUMENT && b == SA1_ERR_INVALID_ARGUMENT, "a NULL checkpoint: SA1_ERR_INVALID_ARGUMENT");
    out.struct_size = SA1_SET_CHECKPOINT_MIN_SIZE - 4u;
    a = sa1_set_checkpoint_get(ctx, 1, &out);
    ok = a == SA1_ERR_INVALID_ARGUMENT && has_err(ctx, "struct_size");
    bad = cp;
    bad.struct_size = SA1_SET_CHECKPOINT_MIN_SIZE - 4u;
    b = sa1_set_checkpoint_put(ctx, 1, &bad);
    CHECK(ok && b == SA1_ERR_INVALID_ARGUMENT && has_err(ctx, "struct_size"),
          "struct_size short (%u, at least %u): get and put SA1_ERR_INVALID_ARGUMENT, named", (unsigned)bad.struct_size,
          (unsigned)SA1_SET_CHECKPOINT_MIN_SIZE);
    out = cp_blank();
    {
        sa1_set_checkpoint v[9];
        const char *what[9] = { "valid 0", "flags 2", "reserved 1", "second 60", "frame 60", "minute 100", "stage 65536",
                                "position NaN", "position 1e9" };
        uint32_t nbad = 0;
        for (i = 0; i < 9u; i++) {
            v[i] = cp;
        }
        v[0].valid = 0;
        v[1].flags = 2u;
        v[2].reserved = 1;
        v[3].second = 60;
        v[4].frame = 60;
        v[5].minute = 100;
        v[6].stage = 0x10000u;
        v[7].position[1] = nan;
        v[8].position[0] = 1.0e9f;
        for (i = 0; i < 9u; i++) {
            sa1_status st = sa1_set_checkpoint_put(ctx, 1, &v[i]);
            if (st != SA1_ERR_INVALID_ARGUMENT) {
                printf("    put with %s: %s\n", what[i], sa1_status_string(st));
                nbad++;
            }
        }
        CHECK(nbad == 0, "a bad put (valid 0, flags 2, reserved 1, second 60, frame 60, minute 100, stage 65536, a NaN or "
              "far position): SA1_ERR_INVALID_ARGUMENT, before the character is looked at (%u not)", (unsigned)nbad);
    }
    s = mk(ctx, SA1_CHAR_SONIC, 0, 0.5f, 0, -1);
    gone = mk(ctx, SA1_CHAR_SONIC, 50, 0.5f, 0, -1);
    sa1_character_destroy(ctx, gone);
    ids[0] = 0;
    ids[1] = -5;
    ids[2] = (sa1_character_id)0x00000101;                      /* slot 256: past SA1_MAX_INSTANCES */
    ids[3] = gone;                                              /* destroyed */
    ok = 1;
    for (i = 0; i < 4u; i++) {
        out = cp_blank();
        a = sa1_set_checkpoint_get(ctx, ids[i], &out);
        b = sa1_set_checkpoint_put(ctx, ids[i], &cp);
        c = sa1_set_switch_get(ctx, ids[i], &on, &ch);
        if (a != SA1_ERR_NOT_FOUND || b != SA1_ERR_NOT_FOUND || c != SA1_ERR_NOT_FOUND) {
            printf("    id %08X: %d %d %d\n", (unsigned)ids[i], (int)a, (int)b, (int)c);
            ok = 0;
        }
    }
    CHECK(ok, "a character id out of range (0, -5, slot 256) or destroyed: SA1_ERR_NOT_FOUND from get, put and switch_get");
    if (!g_b) {
        sa1_status st14;
        rec(ctx, SA1_OBJTYPE_RING, 200, 6, 0, 0, 0, 0);
        rec_raw(ctx, SA1_OBJTYPE_O_SAVE_POINT, 40, 0, 0, 0, 0, 0, 0u, 0u, &st14);
        a = sa1_set_checkpoint_get(ctx, s, &out);
        ok = a == SA1_ERR_UNSUPPORTED && has_err(ctx, "B did not land in this build");
        b = sa1_set_checkpoint_put(ctx, s, &cp);
        ok &= b == SA1_ERR_UNSUPPORTED && has_err(ctx, "B did not land in this build");
        c = sa1_set_switch_get(ctx, s, &on, &ch);
        ok &= c == SA1_ERR_UNSUPPORTED && has_err(ctx, "B did not land in this build");
        d = sa1_set_switch_put(ctx, 1u);
        ok &= d == SA1_ERR_UNSUPPORTED && has_err(ctx, "B did not land in this build");
        CHECK(ok && st14 == SA1_ERR_UNSUPPORTED && !type_available(ctx, SA1_OBJTYPE_O_SAVE_POINT),
              "a build without chunk B: every call SA1_ERR_UNSUPPORTED \"B did not land in this build\" (%d %d %d %d), the "
              "O Save Point row not available (sa1_set_add %d)", (int)a, (int)b, (int)c, (int)d, (int)st14);
        clear_recs(ctx);
        sa1_character_destroy(ctx, s);
        return;
    }
    /* a context without records */
    a = sa1_set_checkpoint_get(ctx, s, &out);
    ok = a == SA1_ERR_UNSUPPORTED && has_err(ctx, "no SET records");
    b = sa1_set_checkpoint_put(ctx, s, &cp);
    ok &= b == SA1_ERR_UNSUPPORTED && has_err(ctx, "no SET records");
    c = sa1_set_switch_get(ctx, s, &on, &ch);
    ok &= c == SA1_ERR_UNSUPPORTED && has_err(ctx, "no SET records");
    d = sa1_set_switch_put(ctx, 0u);
    ok &= d == SA1_ERR_UNSUPPORTED && has_err(ctx, "no SET records");
    CHECK(ok, "a context without records: SA1_ERR_UNSUPPORTED \"no SET records\" from all four (%d %d %d %d)", (int)a,
          (int)b, (int)c, (int)d);
    /* a world that has run no pair with records yet */
    rec(ctx, SA1_OBJTYPE_RING, 2000, 6, 2000, 0, 0, 0);
    a = sa1_set_checkpoint_get(ctx, s, &out);
    ok = a == SA1_ERR_UNSUPPORTED && has_err(ctx, "no pair with records");
    c = sa1_set_switch_get(ctx, s, &on, &ch);
    ok &= c == SA1_ERR_UNSUPPORTED && has_err(ctx, "no pair with records");
    CHECK(ok, "records, and a world that has run no pair with them: get and switch_get SA1_ERR_UNSUPPORTED (%d %d)",
          (int)a, (int)c);
    run(ctx, s, 1, 0, 0, 0);
    out = cp_blank();
    a = sa1_set_checkpoint_get(ctx, s, &out);
    c = sa1_set_switch_get(ctx, s, &on, &ch);
    CHECK(a == SA1_OK && out.valid == 0 && out.struct_size == sizeof out && c == SA1_OK && on == 0 && ch == 0,
          "after one pair with records: get SA1_OK valid 0 (no touch), switch_get SA1_OK on 0 changed 0");
    {
        /* struct_size of the first version (44): record and step not written */
        sa1_set_checkpoint small;
        memset(&small, 0xAB, sizeof small);
        small.struct_size = SA1_SET_CHECKPOINT_MIN_SIZE;
        a = sa1_set_checkpoint_get(ctx, s, &small);
        CHECK(a == SA1_OK && small.struct_size == SA1_SET_CHECKPOINT_MIN_SIZE && small.valid == 0 && small.record == 0xABABABABu &&
                  small.step == 0xABABABABu, "a get with struct_size %u writes up to flags only (record, step untouched)",
              (unsigned)SA1_SET_CHECKPOINT_MIN_SIZE);
    }
    clear_recs(ctx);
    sa1_character_destroy(ctx, s);
}

/* ---- a world with records whose host never used the host state ---------------------------------------------------- */
static void t_quiet(sa1_context *ctx)
{
    sa1_character_id s;
    sa1g_world *w;
    uint8_t b[SA1SH_STORE];
    uint32_t i, nz = 0, fl = 0;
    printf("quiet: a world with records and no host-state call: LIB writes nothing\n");
    if (!g_b) {
        NOTE("chunk B is not in this build: nothing to check here (refusals covers the build)");
        return;
    }
    clear_recs(ctx);
    s = mk(ctx, SA1_CHAR_SONIC, 0, 0.5f, 0, -1);
    w = sa1_character_world(ctx, s);
    rec(ctx, SA1_OBJTYPE_RING, 50, 6, 0, 0, 0, 0);
    run(ctx, s, 30, 0, 0, 0);
    store_bytes(w, b);
    for (i = 0; i < SA1SH_STORE; i++) {
        nz += b[i] != 0;
    }
    for (i = 0; i < 32u; i++) {
        fl |= flag_of(w, i);
    }
    CHECK(nz == 0 && fl == 0, "after 30 pairs: the store's 36 bytes 0 (%u not), the 32 switch flags 0 (or %02X)",
          (unsigned)nz, (unsigned)fl);
    clear_recs(ctx);
    sa1_character_destroy(ctx, s);
}

/* ---- the store: an O Save Point touched ----------------------------------------------------------------------------- */
static sa1_set_checkpoint g_cp;
static uint8_t g_store[SA1SH_STORE];
static uint32_t g_sp;
static int g_have_cp;

/* Sonic runs at the Save Point record sp until its 0x0004 rises (the BROKEN event); 1 if it did */
static int touch(sa1_context *ctx, sa1_character_id s, uint32_t sp, int pairs)
{
    int i;
    for (i = 0; i < pairs; i++) {
        if (n_set(SA1_SET_EVENT_BROKEN, sp, s) != 0) {
            return 1;
        }
        tick(ctx, s, 0.0f, 1.0f, 0);
    }
    return n_set(SA1_SET_EVENT_BROKEN, sp, s) != 0;
}

static void t_store(sa1_context *ctx)
{
    sa1_character_id s;
    sa1g_world *w;
    sa1sh_slot sl;
    uint8_t b[SA1SH_STORE];
    char hx[2 * SA1SH_STORE + 1];
    float raw[3];
    int touched, same_bytes, same_fields;
    sa1_status st;
    printf("store: an O Save Point record touched; the getter's store is the world's B_8C78C590\n");
    if (!g_b) {
        NOTE("chunk B is not in this build: the refusal path (refusals) is this build's check");
        return;
    }
    CHECK(type_available(ctx, SA1_OBJTYPE_O_SAVE_POINT), "the O Save Point row is available (SA1_API_SET_CATALOGUE 14)");
    clear_recs(ctx);
    g_nev = 0;
    s = mk(ctx, SA1_CHAR_SONIC, 0, 0.5f, 0, -1);
    w = sa1_character_world(ctx, s);
    g_sp = rec(ctx, SA1_OBJTYPE_O_SAVE_POINT, 40.0f, 0.0f, -0.1035f * 40.0f, 0, 0, 0);
    run(ctx, s, 10, 0, 0, 0);
    touched = touch(ctx, s, g_sp, 80);
    if (!touched) {
        /* not on Sonic's line after all: stand him on the post */
        tele(w, 40.0f, 1.0f, -0.1035f * 40.0f);
        touched = touch(ctx, s, g_sp, 20);
    }
    CHECK(touched && (cond_of(w, g_sp) & 4u), "Sonic touches the Save Point: SA1_SET_EVENT_BROKEN from its slot, the "
          "condition %04X has 0x0004", (unsigned)(cond_of(w, g_sp) & 0xFFFFu));
    g_cp = cp_blank();
    st = sa1_set_checkpoint_get(ctx, s, &g_cp);
    store_bytes(w, b);
    memcpy(g_store, b, sizeof b);
    memcpy(&raw[0], b + 0x0C, 4);
    memcpy(&raw[1], b + 0x10, 4);
    memcpy(&raw[2], b + 0x14, 4);
    memset(&sl, 0, sizeof sl);
    sa1sh_test_slot(ctx, s, &sl);
    same_bytes = memcmp(sl.snap, b, sizeof b) == 0;
    same_fields = g_cp.stage == (uint32_t)(b[0] | (b[1] << 8)) && g_cp.minute == b[2] && g_cp.second == b[3] &&
                  g_cp.frame == b[4] && memcmp(g_cp.position, raw, 12) == 0 &&
                  memcmp(g_cp.angle, b + 0x18, 12) == 0 && b[8] == 1 && b[9] == 0 && b[10] == 0 && b[11] == 0;
    hex36(b, hx);
    printf("  store after the touch (world RAM): %s\n", hx);
    CHECK(st == SA1_OK && g_cp.valid == 1 && g_cp.record == g_sp && g_cp.step == sl.snap_step && sl.touches == 1 &&
              same_bytes && same_fields,
          "get: valid 1, record %08X (the Save Point), step %u; the snapshot is the world's 36 bytes (%s); the fields are "
          "the bytes (stage %04X, clock %u:%u:%u, place (%.3f %.3f %.3f), angles %X %X %X, valid word 1: %s)",
          (unsigned)g_cp.record, (unsigned)g_cp.step, same_bytes ? "equal" : "DIFFERENT", (unsigned)g_cp.stage,
          (unsigned)g_cp.minute, (unsigned)g_cp.second, (unsigned)g_cp.frame, (double)g_cp.position[0],
          (double)g_cp.position[1], (double)g_cp.position[2], (unsigned)g_cp.angle[0], (unsigned)g_cp.angle[1],
          (unsigned)g_cp.angle[2], same_fields ? "yes" : "NO");
    {
        float d = sqrtf((raw[0] - 40.0f) * (raw[0] - 40.0f) + (raw[2] + 4.14f) * (raw[2] + 4.14f));
        CHECK(d < 25.0f, "the stored place is Sonic's at the touch, by the post (%.2f units from it)", (double)d);
    }
    g_det[0] = tu_crc32(0, b, sizeof b);
    g_det[1] = g_cp.step;
    g_have_cp = st == SA1_OK && g_cp.valid == 1;
    sa1_character_destroy(ctx, s);
}

/* ---- the restore in a re-made world ----------------------------------------------------------------------------------- */
/* the clock's advance over one pair in a world nobody puts anything into (0 when the clock does not run) */
static uint32_t clock_step(sa1_context *ctx)
{
    sa1_character_id c = mk(ctx, SA1_CHAR_SONIC, 300.0f, 0.5f, 300.0f, -1);
    sa1g_world *w = sa1_character_world(ctx, c);
    uint32_t t0, t1;
    run(ctx, c, 1, 0, 0, 0);
    t0 = clock_of(w);
    run(ctx, c, 1, 0, 0, 0);
    t1 = clock_of(w);
    sa1_character_destroy(ctx, c);
    return t1 - t0;
}

static void t_restore(sa1_context *ctx)
{
    sa1_character_id s, c;
    sa1g_world *w, *wc;
    sa1_set_checkpoint cp2;
    sa1sh_slot sl;
    float p[3], pc[3];
    uint32_t t, twp, pwp, item, dclk, want_clk, ang[3], k;
    sa1_status st;
    printf("restore: the store put into a re-made world: the game's restore 8C064EB2 at its first pair\n");
    if (!g_b || !g_have_cp) {
        NOTE("%s", !g_b ? "chunk B is not in this build" : "no store from the case store");
        CHECK(g_b == 0, "restore needs the case store's checkpoint");
        return;
    }
    dclk = clock_step(ctx);
    cp2 = g_cp;
    cp2.minute = 1;
    cp2.second = 23;
    cp2.frame = 45;
    want_clk = 1u * 3600u + 23u * 60u + 45u;
    s = mk(ctx, SA1_CHAR_SONIC, -300.0f, 0.5f, -300.0f, 20);
    c = mk(ctx, SA1_CHAR_SONIC, -300.0f, 0.5f, 300.0f, 20);    /* the control: no put */
    w = sa1_character_world(ctx, s);
    wc = sa1_character_world(ctx, c);
    st = sa1_set_checkpoint_put(ctx, s, &cp2);
    memset(&sl, 0, sizeof sl);
    sa1sh_test_slot(ctx, s, &sl);
    CHECK(st == SA1_OK && sl.put_id == s && sl.puts_applied == 0, "put before the new world's first pair: SA1_OK, pending");
    run(ctx, s, 1, 0, 0, 0);
    run(ctx, c, 1, 0, 0, 0);
    ppos(w, p);
    ppos(wc, pc);
    twp = twp0(w);
    pwp = rd32(w, A_PLAYER_PWP);
    item = arena(pwp) ? rd16(w, pwp + 6u) : 0u;
    for (k = 0; k < 3u; k++) {
        ang[k] = rd32(w, twp + 0x14u + 4u * k);
    }
    t = clock_of(w);
    memset(&sl, 0, sizeof sl);
    sa1sh_test_slot(ctx, s, &sl);
    CHECK(sl.puts_applied == 1 && sl.put_id == 0, "the put applied once at the first pair (applied %u, dropped %u)",
          (unsigned)sl.puts_applied, (unsigned)sl.puts_dropped);
    CHECK(memcmp(&p[0], g_store + 0x0C, 4) == 0 && memcmp(&p[2], g_store + 0x14, 4) == 0 && fabsf(p[1] - g_cp.position[1]) < 2.0f,
          "the place is the store's: x %.4f z %.4f bit for bit (y %.3f after the pair's two steps, the store's %.3f)",
          (double)p[0], (double)p[2], (double)p[1], (double)g_cp.position[1]);
    CHECK(ang[0] == (uint32_t)g_cp.angle[0] && ang[1] == (uint32_t)g_cp.angle[1] && ang[2] == (uint32_t)g_cp.angle[2],
          "the angles are the store's (%X %X %X)", (unsigned)ang[0], (unsigned)ang[1], (unsigned)ang[2]);
    CHECK(t == want_clk + dclk, "the clock is the store's 1:23:45 (+%u frames of the pair, as a world without a put "
          "advances): %u:%02u:%02u", (unsigned)dclk, (unsigned)(t / 3600u), (unsigned)(t / 60u % 60u), (unsigned)(t % 60u));
    CHECK(rings_of(w) == 0 && sl.rings_before == 20 && sl.rings_after == 0 && rings_of(wc) == 20,
          "the rings to 0 (%d; 20 before the restore; the control keeps its %d)", (int)rings_of(w), (int)rings_of(wc));
    CHECK((item & 0x8000u) != 0 && count_exec(w, X_ITEMBIT, NULL) == 1 && count_exec(wc, X_ITEMBIT, NULL) == 0,
          "the 120-step item bit: playerwk.item %04X has 0x8000, its task 8C07D560 runs (the control: none)",
          (unsigned)item);
    CHECK(fabsf(pc[0] + 300.0f) < 1.0f && fabsf(pc[2] - 300.0f) < 1.0f, "the control stays where it was made (%.1f %.1f)",
          (double)pc[0], (double)pc[2]);
    run(ctx, s, 70, 0, 0, 0);
    item = arena(pwp) ? rd16(w, pwp + 6u) : 0u;
    CHECK((item & 0x8000u) == 0 && count_exec(w, X_ITEMBIT, NULL) == 0,
          "after 142 steps the item bit is gone again with its task (item %04X)", (unsigned)item);
    {
        uint32_t crc = tu_crc32(0, (const uint8_t *)p, sizeof p);
        g_det[2] = tu_crc32(crc, (const uint8_t *)ang, sizeof ang);
    }
    /* SA1_SET_CP_KEEP_RINGS */
    {
        sa1_character_id s3 = mk(ctx, SA1_CHAR_SONIC, -300.0f, 0.5f, -600.0f, 30);
        sa1g_world *w3 = sa1_character_world(ctx, s3);
        cp2.flags = SA1_SET_CP_KEEP_RINGS;
        st = sa1_set_checkpoint_put(ctx, s3, &cp2);
        run(ctx, s3, 1, 0, 0, 0);
        memset(&sl, 0, sizeof sl);
        sa1sh_test_slot(ctx, s3, &sl);
        ppos(w3, p);
        CHECK(st == SA1_OK && sl.puts_applied == 1 && rings_of(w3) == 30 && sl.rings_before == 30 && sl.rings_after == 30 &&
                  memcmp(&p[0], g_store + 0x0C, 4) == 0,
              "SA1_SET_CP_KEEP_RINGS (the host deviation): the 30 rings the restore took are given back (%d), the place "
              "the store's; without it 20 -> 0 above", (int)rings_of(w3));
        sa1_character_destroy(ctx, s3);
    }
    sa1_character_destroy(ctx, s);
    sa1_character_destroy(ctx, c);
}

/* ---- the checkpoint lit again in a re-made world ---------------------------------------------------------------------- */
static void t_relight(sa1_context *ctx)
{
    sa1_character_id s;
    sa1g_world *w;
    sa1_set_checkpoint out = cp_blank();
    uint32_t tp, m, nb;
    sa1_status st, sg;
    printf("relight: the record's state USED lights the Save Point of a re-made world (the game's own lit start)\n");
    if (!g_b || g_sp == 0) {
        CHECK(g_b == 0, "relight needs the case store's record");
        return;
    }
    st = sa1_set_state(ctx, g_sp, SA1_SET_STATE_PRESENT | SA1_SET_STATE_USED, 0u);
    g_nev = 0;
    s = mk(ctx, SA1_CHAR_SONIC, 0, 0.5f, 0, -1);
    w = sa1_character_world(ctx, s);
    run(ctx, s, 6, 0, 0, 0);
    tp = task_of(w, g_sp);
    m = task_mode(w, tp);
    nb = n_set(SA1_SET_EVENT_BROKEN, g_sp, s);
    sg = sa1_set_checkpoint_get(ctx, s, &out);
    CHECK(st == SA1_OK && tp != 0 && m == 3u && (cond_of(w, g_sp) & 4u) && nb == 0 && sg == SA1_OK && out.valid == 0,
          "sa1_set_state(PRESENT | USED) %s: the new world's Save Point starts lit (mode %u, condition %04X), no BROKEN "
          "(%u), the store not reported (valid %u: no touch in this world)", sa1_status_string(st), (unsigned)m,
          (unsigned)(cond_of(w, g_sp) & 0xFFFFu), (unsigned)nb, (unsigned)out.valid);
    sa1_set_state(ctx, g_sp, SA1_SET_STATE_PRESENT, 0u);
    sa1_character_destroy(ctx, s);
}

/* ---- a world re-made between get and put ------------------------------------------------------------------------------- */
static void t_rebuild(sa1_context *ctx)
{
    sa1_character_id a, b;
    sa1g_world *wa, *wb;
    sa1_set_checkpoint cp = cp_blank(), out = cp_blank();
    sa1sh_slot sl;
    float p[3];
    sa1_status st, sg, sp;
    int touched;
    printf("rebuild: a world re-made between get and put\n");
    if (!g_b || g_sp == 0) {
        CHECK(g_b == 0, "rebuild needs the case store's record");
        return;
    }
    g_nev = 0;
    a = mk(ctx, SA1_CHAR_SONIC, 0, 0.5f, 0, -1);
    wa = sa1_character_world(ctx, a);
    run(ctx, a, 10, 0, 0, 0);
    touched = touch(ctx, a, g_sp, 80);
    if (!touched) {
        tele(wa, 40.0f, 1.0f, -0.1035f * 40.0f);
        touched = touch(ctx, a, g_sp, 20);
    }
    st = sa1_set_checkpoint_get(ctx, a, &cp);
    CHECK(touched && st == SA1_OK && cp.valid == 1, "world A: touched, get valid 1");
    sa1_character_destroy(ctx, a);
    b = mk(ctx, SA1_CHAR_KNUCKLES, 500.0f, 0.5f, 500.0f, -1);   /* the re-made world (it may take A's slot) */
    wb = sa1_character_world(ctx, b);
    sg = sa1_set_checkpoint_get(ctx, b, &out);
    CHECK(sg == SA1_ERR_UNSUPPORTED && has_err(ctx, "no pair with records"),
          "world B before its first pair: get refused (A's report is never B's): %s", sa1_status_string(sg));
    sp = sa1_set_checkpoint_put(ctx, b, &cp);
    run(ctx, b, 1, 0, 0, 0);
    ppos(wb, p);
    memset(&sl, 0, sizeof sl);
    sa1sh_test_slot(ctx, b, &sl);
    out = cp_blank();
    sg = sa1_set_checkpoint_get(ctx, b, &out);
    CHECK(sp == SA1_OK && sl.puts_applied == 1 && fabsf(p[0] - cp.position[0]) < 0.001f && fabsf(p[2] - cp.position[2]) < 0.001f &&
              sg == SA1_OK && out.valid == 0,
          "put into B (Knuckles), applied at its first pair: at the store's place (%.2f %.2f); B's own get valid 0", (double)p[0],
          (double)p[2]);
    (void)wa;
    sa1_character_destroy(ctx, b);
}

/* ---- switches ------------------------------------------------------------------------------------------------------- */
/* stand Sonic of world w on the switch at (x, z): from above, until its flag id changes (at most `pairs`) */
static int press(sa1_context *ctx, sa1_character_id s, sa1g_world *w, float x, float z, uint32_t id, int pairs)
{
    uint32_t f0 = flag_of(w, id) & 1u;
    int i;
    tele(w, x, 12.0f, z);
    for (i = 0; i < pairs; i++) {
        tick(ctx, s, 0, 0, 0);
        if ((flag_of(w, id) & 1u) != f0) {
            return 1;
        }
    }
    return 0;
}

/* off the switch long enough for its press test to end (btimer 18 steps), standing far away */
static void step_off(sa1_context *ctx, sa1_character_id s, sa1g_world *w, float x, float z)
{
    tele(w, x + 150.0f, 1.0f, z);
    run(ctx, s, 15, 0, 0, 0);
}

static void t_switch(sa1_context *ctx)
{
    sa1_character_id a, b;
    sa1g_world *wa, *wb;
    sa1sh_slot sla, slb;
    uint32_t sw, line, on = 0, ch = 0, on2 = 0, ch2 = 0, lt, lm0, lm1, wr0, i;
    sa1_status st;
    int pressed;
    printf("switch: a switch in world A by id, the host's put in world B, B's ring line reads it\n");
    if (!g_b) {
        NOTE("chunk B is not in this build");
        return;
    }
    CHECK(type_available(ctx, SA1_OBJTYPE_O_SWITCH) && type_available(ctx, SA1_OBJTYPE_O_LINE_RING),
          "the O SWITCH and O LINE RING rows are available");
    clear_recs(ctx);
    g_sp = 0;
    g_nev = 0;
    sw = rec(ctx, SA1_OBJTYPE_O_SWITCH, 0.0f, 0.0f, 0.0f, 0.0f, 5.0f, 60.0f);    /* kind 0 (toggle), id 5 */
    line = rec_raw(ctx, SA1_OBJTYPE_O_LINE_RING, 1040.0f, 4.5f, 0.0f, 10.0f, 40.0f, 0.0f, SA1_SET_REC_RAW_X, 5u, NULL);
    a = mk(ctx, SA1_CHAR_SONIC, 0.0f, 12.0f, 0.0f, -1);
    wa = sa1_character_world(ctx, a);
    run(ctx, a, 2, 0, 0, 0);
    pressed = press(ctx, a, wa, 0.0f, 0.0f, 5u, 40);
    CHECK(pressed && (flag_of(wa, 5u) & 1u), "world A: Sonic on the switch, flag 5 on (%02X; the game's 8C067D64)",
          (unsigned)flag_of(wa, 5u));
    st = sa1_set_switch_get(ctx, a, &on, &ch);
    sa1_set_switch_get(ctx, a, &on2, &ch2);
    CHECK(st == SA1_OK && (on & (1u << 5)) && (ch & (1u << 5)) && (on2 & (1u << 5)) && ch2 == 0,
          "switch_get(A): on %08X, changed %08X (its own press); a second get: changed %08X (cleared)", (unsigned)on,
          (unsigned)ch, (unsigned)ch2);
    b = mk(ctx, SA1_CHAR_SONIC, 1000.0f, 0.5f, 0.0f, -1);    /* made later, far from the switch */
    wb = sa1_character_world(ctx, b);
    run(ctx, b, 6, 0, 0, 0);
    lt = task_of(wb, line);
    lm0 = task_mode(wb, lt);
    st = sa1_set_switch_get(ctx, b, &on, &ch);
    CHECK(st == SA1_OK && on == 0 && ch == 0 && (flag_of(wb, 5u) & 1u) == 0 && lt != 0 && lm0 == 0u,
          "world B before a put: flag 5 off, its ring line waits in mode %u (no rings)", (unsigned)lm0);
    memset(&sla, 0, sizeof sla);
    sa1sh_test_slot(ctx, a, &sla);
    wr0 = sla.sw_writes;
    st = sa1_set_switch_put(ctx, 1u << 5);
    run(ctx, b, 1, 0, 0, 0);
    run(ctx, a, 1, 0, 0, 0);
    memset(&sla, 0, sizeof sla);
    memset(&slb, 0, sizeof slb);
    sa1sh_test_slot(ctx, a, &sla);
    sa1sh_test_slot(ctx, b, &slb);
    CHECK(st == SA1_OK && (flag_of(wb, 5u) & 1u) && slb.sw_writes == 1 && sla.sw_writes == wr0,
          "the host's put (bit 5): written into B by id at its next pair (flag %02X, one write), A already on (no write)",
          (unsigned)flag_of(wb, 5u));
    lm1 = 0;
    for (i = 0; i < 20u && lm1 == 0; i++) {
        run(ctx, b, 1, 0, 0, 0);
        lm1 = task_mode(wb, task_of(wb, line));
    }
    CHECK(lm1 != 0, "B's O LINE RING with id 5 reads the flag: mode %u (its rings out) after %u pairs", (unsigned)lm1,
          (unsigned)i);
    sa1_set_switch_get(ctx, b, &on, &ch);
    CHECK((on & (1u << 5)) && ch == 0, "switch_get(B): on %08X, changed %08X (LIB's write is not B's own change)",
          (unsigned)on, (unsigned)ch);
    /* merge by id */
    sa1_set_switch_put(ctx, (1u << 5) | (1u << 9));
    run(ctx, a, 1, 0, 0, 0);
    run(ctx, b, 1, 0, 0, 0);
    memset(&sla, 0, sizeof sla);
    memset(&slb, 0, sizeof slb);
    sa1sh_test_slot(ctx, a, &sla);
    sa1sh_test_slot(ctx, b, &slb);
    CHECK((flag_of(wa, 9u) & 1u) && (flag_of(wb, 9u) & 1u) && (flag_of(wa, 5u) & 1u) && sla.sw_writes == wr0 + 1u &&
              slb.sw_writes == 2u, "a put of 5 and 9: merged by id (A wrote only 9, B only 9: writes %u, %u)",
          (unsigned)(sla.sw_writes - wr0), (unsigned)(slb.sw_writes - 1u));
    /* A's own change wins over a put the host made before reading it */
    step_off(ctx, a, wa, 0.0f, 0.0f);
    pressed = press(ctx, a, wa, 0.0f, 0.0f, 5u, 40);
    sa1_set_switch_put(ctx, (1u << 5) | (1u << 9));          /* stale: the host has not read A's press */
    run(ctx, a, 2, 0, 0, 0);
    CHECK(pressed && (flag_of(wa, 5u) & 1u) == 0, "A presses the toggle again: flag 5 off; a stale put of 5 on does not "
          "undo A's unread change (flag %02X)", (unsigned)flag_of(wa, 5u));
    sa1_set_switch_get(ctx, a, &on, &ch);
    sa1_set_switch_put(ctx, on);                             /* the host merges A's report */
    run(ctx, b, 1, 0, 0, 0);
    run(ctx, a, 1, 0, 0, 0);
    CHECK(!(on & (1u << 5)) && (ch & (1u << 5)) && (flag_of(wb, 5u) & 1u) == 0 && (flag_of(wa, 5u) & 1u) == 0 &&
              (flag_of(wb, 9u) & 1u), "the host reads A (on %08X, changed %08X) and puts it: B's 5 off, 9 still on",
          (unsigned)on, (unsigned)ch);
    g_det[3] = (uint32_t)(flag_of(wa, 5u) | (flag_of(wa, 9u) << 8) | (flag_of(wb, 5u) << 16) | (flag_of(wb, 9u) << 24));
    sa1_set_switch_put(ctx, 0u);
    run(ctx, a, 1, 0, 0, 0);
    run(ctx, b, 1, 0, 0, 0);
    (void)sw;
    clear_recs(ctx);
    sa1_character_destroy(ctx, a);
    sa1_character_destroy(ctx, b);
}

/* the timer kind (2) runs out in the world that pressed it; the host takes the off to the others */
static void t_timer(sa1_context *ctx)
{
    sa1_character_id a, b;
    sa1g_world *wa, *wb;
    uint32_t on, ch, bch = 0, i, pa_on = 0, pa_off = 0, pb_on = 0, pb_off = 0;
    int pressed;
    printf("timer: a timer switch (kind 2, 60 steps) runs out in the world that pressed it\n");
    if (!g_b) {
        NOTE("chunk B is not in this build");
        return;
    }
    clear_recs(ctx);
    g_nev = 0;
    rec(ctx, SA1_OBJTYPE_O_SWITCH, 200.0f, 0.0f, 200.0f, 2.0f, 7.0f, 60.0f);   /* kind 2, id 7, 60 steps */
    sa1_set_switch_put(ctx, 0u);
    a = mk(ctx, SA1_CHAR_SONIC, 200.0f, 12.0f, 200.0f, -1);
    b = mk(ctx, SA1_CHAR_SONIC, -1000.0f, 0.5f, 0.0f, -1);
    wa = sa1_character_world(ctx, a);
    wb = sa1_character_world(ctx, b);
    run(ctx, a, 2, 0, 0, 0);
    run(ctx, b, 2, 0, 0, 0);
    pressed = press(ctx, a, wa, 200.0f, 200.0f, 7u, 40);
    step_off(ctx, a, wa, 200.0f, 200.0f);                    /* off it: the timer runs (a press re-arms it each step) */
    for (i = 1; i <= 80u; i++) {
        /* the host each pair: read A, merge, put; read B */
        sa1_set_switch_get(ctx, a, &on, &ch);
        if (ch != 0) {
            sa1_set_switch_put(ctx, on);
        }
        sa1_set_switch_get(ctx, b, NULL, &ch);
        bch |= ch;
        tick(ctx, a, 0, 0, 0);
        tick(ctx, b, 0, 0, 0);
        if (!pa_on && (flag_of(wa, 7u) & 1u)) {
            pa_on = i;
        }
        if (!pb_on && (flag_of(wb, 7u) & 1u)) {
            pb_on = i;
        }
        if (pa_on && !pa_off && !(flag_of(wa, 7u) & 1u)) {
            pa_off = i;
        }
        if (pb_on && !pb_off && !(flag_of(wb, 7u) & 1u)) {
            pb_off = i;
        }
    }
    NOTE("A on before the loop (pressed %d), A off at loop pair %u; B on at %u, off at %u", pressed, (unsigned)pa_off,
         (unsigned)pb_on, (unsigned)pb_off);
    CHECK(pressed && pb_on != 0 && pa_off != 0 && pb_off != 0 && pb_off >= pa_off && pb_off <= pa_off + 2u &&
              !(bch & (1u << 7)),
          "A's timer ends A's flag (pair %u); B (no switch of its own) never ends it itself (its changed bits %08X) and "
          "goes off with the host's next put (pair %u)", (unsigned)pa_off, (unsigned)bch, (unsigned)pb_off);
    g_det[4] = pa_off | (pb_off << 8) | (pb_on << 16);
    sa1_set_switch_put(ctx, 0u);
    clear_recs(ctx);
    sa1_character_destroy(ctx, a);
    sa1_character_destroy(ctx, b);
}

/* ---- rockets: never freed while carrying -------------------------------------------------------------------------- */
static uint32_t fly_carrying(const sa1g_world *w)
{
    return count_exec(w, X_FLY_PULL, NULL) + count_exec(w, X_FLY_TAKEOFF, NULL) + count_exec(w, X_FLY_RIDE, NULL);
}

static void t_rocket(sa1_context *ctx)
{
    sa1_character_id s;
    sa1g_world *w;
    sa1set_world_info i0, i1;
    uint32_t rk, i, ride = 0, alive_during = 0, freed_at = 0, ended_at = 0, d0, d1;
    float p0[3];
    printf("rocket: a launcher is never freed while its flying part carries the character\n");
    if (!g_b) {
        NOTE("chunk B is not in this build");
        return;
    }
    CHECK(type_available(ctx, SA1_OBJTYPE_ROCKET_H), "the Rocket H row is available");
    clear_recs(ctx);
    g_nev = 0;
    /* as the reference rocket_h_ec1: 8 above Sonic's line, the target 300 back, 60 up, 150 across (a host point) */
    rk = rec(ctx, SA1_OBJTYPE_ROCKET_H, 40.0f, 8.0f, -0.1035f * 40.0f, -260.0f, 68.0f, 150.0f - 4.14f);
    s = mk(ctx, SA1_CHAR_SONIC, 0, 0.5f, 0, -1);
    w = sa1_character_world(ctx, s);
    run(ctx, s, 10, 0, 0, 0);
    for (i = 0; i < 120u && ride == 0; i++) {
        tick(ctx, s, 0.0f, 1.0f, 0);
        if (count_exec(w, X_FLY_RIDE, NULL) != 0) {
            ride = i + 1u;
        }
    }
    CHECK(ride != 0, "Sonic catches the rocket and rides (the flying part's ride exec 8C063B92 after %u pairs)",
          (unsigned)ride);
    if (ride == 0) {
        clear_recs(ctx);
        sa1_character_destroy(ctx, s);
        return;
    }
    sa1w_set_world_info(w, &i0);
    d0 = i0.deferred;
    sa1_set_remove(ctx, rk);                                 /* the record leaves while the rocket carries him */
    g_nrecs = 0;
    for (i = 0; i < 300u; i++) {
        tick(ctx, s, 0, 0, 0);
        if (fly_carrying(w) != 0) {
            alive_during += count_exec(w, X_LAUNCHER_H, NULL) != 0;
        } else if (ended_at == 0) {
            ended_at = i + 1u;
        }
        if (ended_at != 0 && freed_at == 0 && count_exec(w, X_LAUNCHER_H, NULL) == 0) {
            freed_at = i + 1u;
        }
        if (freed_at != 0) {
            break;
        }
    }
    sa1w_set_world_info(w, &i1);
    d1 = i1.deferred;
    ppos(w, p0);
    CHECK(alive_during >= 1 && ended_at != 0 && freed_at >= ended_at && freed_at <= ended_at + 2u && d1 > d0,
          "removed during the ride: the launcher lives while the flying part holds Sonic (%u pairs, the touch rule deferred "
          "it %u times), the ride ends (SetInputP 24) at pair %u, the launcher freed at pair %u; Sonic free at (%.0f %.0f %.0f)",
          (unsigned)alive_during, (unsigned)(d1 - d0), (unsigned)ended_at, (unsigned)freed_at, (double)p0[0],
          (double)p0[1], (double)p0[2]);
    /* the negative control: removed while nobody rides, freed at once */
    {
        uint32_t rk2 = rec(ctx, SA1_OBJTYPE_ROCKET_H, p0[0] + 40.0f, p0[1] + 8.0f, p0[2], p0[0] + 300.0f, p0[1], p0[2]);
        uint32_t live = 0, after;
        for (i = 0; i < 10u && live == 0; i++) {
            tick(ctx, s, 0, 0, 0);
            live = task_of(w, rk2) != 0;
        }
        sa1_set_remove(ctx, rk2);
        g_nrecs = 0;
        run(ctx, s, 2, 0, 0, 0);
        after = count_exec(w, X_LAUNCHER_H, NULL);
        CHECK(live && after == 0, "the control: a launcher nobody rides is freed at once when its record leaves (live %u, "
              "after 2 pairs %u)", (unsigned)live, (unsigned)after);
    }
    g_det[5] = ride | (ended_at << 8) | (freed_at << 16);
    clear_recs(ctx);
    sa1_character_destroy(ctx, s);
}

/* ---- main ----------------------------------------------------------------------------------------------------------- */
typedef struct test_case {
    const char *name;
    void (*fn)(sa1_context *ctx);
} test_case;

static const test_case k_tests[] = {
    { "refusals", t_refusals }, { "quiet", t_quiet }, { "store", t_store }, { "restore", t_restore },
    { "relight", t_relight }, { "rebuild", t_rebuild }, { "switch", t_switch }, { "timer", t_timer },
    { "rocket", t_rocket },
};

static int selected(const char *only, const char *name)
{
    size_t n = strlen(name);
    const char *p = only;
    if (only == NULL) {
        return 1;
    }
    while ((p = strstr(p, name)) != NULL) {
        if ((p == only || p[-1] == ',') && (p[n] == 0 || p[n] == ',')) {
            return 1;
        }
        p += n;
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
    ga_args(&argc, argv);
    for (a = 1; a < argc; a++) {
        if (!strcmp(argv[a], "--verbose")) {
            g_verbose = 1;
        } else if (!strcmp(argv[a], "--only") && a + 1 < argc) {
            only = argv[++a];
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
        printf("sethost_test: needs the disc (GDI argument or SA1_TEST_GDI)\n");
        return 2;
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
    lo.characters = (1u << SA1_CHAR_SONIC) | (1u << SA1_CHAR_KNUCKLES);
    lo.flags = SA1_LOAD_DEFAULT;
    st = sa1_load_disc(ctx, g_gdi, &lo);
    if (SA1_FAILED(st)) {
        printf("sa1_load_disc: %s: %s\n", sa1_status_string(st), sa1_last_error(ctx));
        sa1_shutdown(ctx);
        return 1;
    }
    if (scene(ctx) != 0) {
        sa1_shutdown(ctx);
        return 1;
    }
    g_b = sa1w_set_exec_native(SA1SH_FN_RESTORE) && sa1w_set_exec_native(SA1SH_FN_SAVEPOINT) &&
          sa1w_set_exec_native(SA1SH_FN_FLAG_SET) && sa1w_set_exec_native(SA1SH_FN_SWITCH);
    printf("libsa1 %s (SA1_API_SET_HOST %d, SA1_API_SET_CATALOGUE %d); chunk B's code in this build: %s\n",
           sa1_version_string(), SA1_API_SET_HOST, SA1_API_SET_CATALOGUE, g_b ? "yes" : "no (the refusal path)");
    for (i = 0; i < sizeof k_tests / sizeof k_tests[0]; i++) {
        if (!selected(only, k_tests[i].name)) {
            continue;
        }
        t0 = tu_now_ms();
        k_tests[i].fn(ctx);
        printf("  (%s: %.1f s)\n", k_tests[i].name, (tu_now_ms() - t0) / 1000.0);
    }
    if (only == NULL) {
        printf("DETERMINISM_SETHOST b=%d store=%08X step=%u restore=%08X switch=%08X timer=%08X rocket=%08X\n", g_b,
               (unsigned)g_det[0], (unsigned)g_det[1], (unsigned)g_det[2], (unsigned)g_det[3], (unsigned)g_det[4],
               (unsigned)g_det[5]);
    }
    sa1_shutdown(ctx);
    free(g_ev);
    printf("sethost_test: %d ok, %d failed, %d tick faults\n", g_ok, g_fail, g_faults);
    return g_fail || g_faults ? 1 : 0;
}
