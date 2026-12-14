/*
 * emote_test.c - round 0.9.4a (094a-lib-emote): emotes - any of a character's animations played through the cutscenes' event
 * action queue (include/libsa1.h "emotes", SA1_API_EMOTE; src/sa1_emote.c, src/world/sa1_world_emote.c,
 * src/sa1_emote_names.c; sadc docs/research/faces_wheel_plan.md 4.5 / 5.3 / 6.3 with its Review R.1, R.2, R.7-R.9, R.13-R.17,
 * emote_wheel_lib.md). Round 0.9.4b (094b-lib-emote; objects2_plan.md 11.2): the end mode SA1_EMOTE_HOLD (E20 hold, E21
 * hold_memcheck, E22 hold_catalogue). Round 0.9.9a (099a-anim; sa1_world_emote.c THE BRIDGES; the class check of what is drawn is tests/anim_test.c): an entry starts by a bridge of `link`
 * pairs from what is on the screen, a once emote and a stop end by a bridge to the gameplay's pose, a stop starts it at once (a loop no longer finishes its cycle), a cancel's state is NONE at once and the queue
 * only draws the fade: the numbers of pairs below moved by that, the gameplay's identity (E1, E20) did not.
 *
 *   emote_test [--only NAME[,NAME]] [--list] [--verbose] [--guard-alloc] [--tsv DIR] GDI     (GDI: or $SA1_TEST_GDI)
 *
 * Built and run by tests/build_emote.py (a snapshot of build/<target>/libsa1.a and LIB's headers). Scene as set_test: native
 * coordinates, a flat GRID floor 6000 x 6000 at y = 0, characters made with SA1_CREATE_WORLD facing +X, one pair per tick,
 * the host camera left at its default (it keeps the character in view: the queue moves only on drawn pairs, review R.17).
 *
 * ---- API NOTES (094a-lib-emote -> 094a-gsa1-wheel; the full text, faces_wheel_plan.md 3.2) ----------------------------------
 * Header: include/libsa1.h "emotes" (SA1_API_EMOTE 1), exactly faces_wheel_plan.md 5.3. Functions:
 *   uint32_t   sa1_emote_count(ctx, kind, form)            0 without a disc or when the kind's set is not loaded
 *   sa1_status sa1_emote_get(ctx, kind, form, i, &info)    NOT_LOADED / NOT_FOUND (i past the list); no world needed
 *   sa1_status sa1_character_emote(ctx, id, &emote)        latched, applied at the character's next pair start
 *   sa1_status sa1_character_emote_stop(ctx, id, how)      STOP_NOW (EV_ClrAction at the next pair start) / STOP_BLEND
 *   sa1_state_ex.emote_state / emote_item / emote_row / emote_extra / emote_frame (after the pair; none: 0, -1, -1, -1, 0)
 * Lists (kind, form): Sonic 107 (form 0), General Super Sonic 119 (kind 0, form SA1_EMOTE_FORM_SUPER: GT rows + 130-141),
 *   Super Sonic kind 8: 92 (any form), Tails 140 (131 rows + 9 extras), Knuckles 122 (110 + 12), Amy 105 (97 + 8),
 *   E-102 89 (86 + 3), Big 96 (93 + 3); Eggman / Tikal: none. The form of a Sonic world: SA1_EMOTE_FORM_SUPER while the
 *   General look is on (a Sonic who turned Super keeps the "sonic" wheel; his list then is the Super one: rows 0-129 still
 *   offered on the golden body, plus 130-141).
 * Keys: a row = (SA1_EMOTE_ROW, row); an extra = (SA1_EMOTE_EXTRA, index among the kind's offered extras, list order).
 *   dup_of: the list position of the first entry with the same DRAWN object and motion (s_kimepose0 75 / 139 and ss_move2 133 / 134 are dups in the Super lists; names are not unique: the kinds' stand rows).
 * Refusals (sa1_last_error holds exactly these words): SA1_ERR_UNSUPPORTED "in the air", "hurt", "carrying something",
 *   "on the board", "moving", "busy" (and "Eggman has no emote list", "Tikal has no emote list", a puppet's own text; a follower id: "on the way" too, follower_test FEM3);
 *   SA1_ERR_INVALID_ARGUMENT "<internal name> is not available for <Sonic|Super Sonic|Tails|Knuckles|Amy|E-102|Big>" (or
 *   "row N" / "extra N" when the entry has no name); SA1_ERR_LIMIT "the game's memory is full"; SA1_ERR_NOT_FOUND no
 *   character. A call before the world's first pair is latched (SA1_OK) and checked at the pair start that applies it
 *   (it waits while the new character lands: a world starts him falling for a pair or two); a refusal at a pair start
 *   is logged (SA1_LOG_WARN "emote: <why>") at the next emote call. Every start / group start needs jvmode 1 (review
 *   R.8): it stays latched otherwise. The game heap is checked before queueing (largest free block > 4 KB + 48 bytes
 *   per entry, review R.7).
 * Groups (review R.1): a blend (link, default 8) only between entries of one object; an unblended transition (another
 *   object, link 0) starts a new group after a clear, so the game heap never leaks (E14: 220 emotes, free total back).
 * Measured (this test, x64 = x86): every entry of the 8 lists plays (E2); pacing 2 x racio per pair (Sonic / Tails 1.0,
 *   Knuckles / Amy 2.0, E-102 0.6, Big 0.4, kind 8's 130 0.5 frames per pair for row 0 / 130); the trailing stand ends
 *   with a jump of 0.003 units (NO_TRAIL: the game's pop 0.023); the General form's 130 = kind 8's (feet -1.17..-0.40,
 *   top 11.04..11.64), B_CHAOS7's own 1.000 lower; Amy's hammer 932 -> 998 triangles.
 * Pacing: frames per 60 Hz step = PL_ACTION.racio (mtnmode 9/10/11: 1; 12 or racio 0: 0.5; extras 1) x the item's speed;
 *   the queue frame advances 2 x that per pair for every kind (Amy / E-102 advance twice per pair at x1, the others once
 *   at x2). Rows loop when mtnmode is 3/9/10/11/12 (sa1_emote_info.play LOOP), hold rows (F_HOLD) play once.
 * Cancels: before a pair whose input moves him (stick past the game's dead zone, the jump / action presses) unless
 *   KEEP_INPUT; after a pair that left the standing mode (not with IN_AIR), hurt him, changed the held object, the form
 *   (the transformation / revert) or put him on a board. Moving the stick ends an emote AT ONCE (the gameplay of that pair
 *   is the no-emote world's). A once emote ends by itself with a blend into the stand (state ENDING while the trailing
 *   stand plays; item = count). STOP_BLEND: the stand after the current group (a loop finishes its cycle).
 * The queue moves only on pairs the character is drawn: off-camera an emote pauses (README known limit).
 * README lines: "Emote wheel animations: every animation of each character by its internal name; animations made for props
 *   (carrying, set pieces, Big's fishing, the board) play without the prop; moving, jumping or the action button ends an
 *   animation at once; an animation pauses while the character is off-screen and goes on when he is seen again."
 *
 * ---- API NOTES (round 0.9.4b, 094b-lib-emote -> 094b-gsa1-wheel; objects2_plan.md 11.2): SA1_EMOTE_HOLD --------------
 * Header (landed by 094b-lib-range from objects2/lanes/emote_header.txt): SA1_EMOTE_HOLD 0x20u (sa1_emote.flags),
 *   SA1_API_EMOTE_HOLD 1, SA1_EMOTE_STATE_HOLDING 3u (sa1_state_ex.emote_state). No new function, no struct change.
 * What it does: when the emote's LAST queued entry plays once (a once / hold row or extra, PLAY_ONCE, or the last row of
 *   its CHAIN), that entry stays on its motion's last frame (nbFrame - 1, the game's mtnmode 5 rule) instead of the
 *   trailing stand entry (HOLD implies no trailing stand). It reaches the last frame at the very pair the 0.9.4a emote
 *   would have started blending into the stand (E20: Sonic 75 at pair 32 both ways), then emote_state = HOLDING,
 *   emote_frame = nbFrame - 1, emote_item / emote_row / emote_extra = the held entry's, until: movement input (the stick
 *   past the dead zone, jump, action: ended before that pair, the gameplay of that pair is the no-emote world's), the
 *   state rules (left the standing mode, hurt, the held object, the form, a board), another sa1_character_emote (it
 *   replaces the pose at the next pair), sa1_character_emote_stop: STOP_NOW (the gameplay pose next pair) or STOP_BLEND
 *   (the entry ends at its next drawn pair and the stand blends in from the held frame: exactly the 0.9.4a trailing
 *   stand's blend, largest change between pairs 0.756 both ways). Measured: still HOLDING after 40 s without input (the
 *   game's idle timer does not end it; the idle voice may still play: the gameplay underneath is unchanged).
 *   A LOOPING last entry (a loop row by default, or PLAY_LOOP) is not affected: it loops until a cancel or a stop.
 *   IN_AIR / KEEP_INPUT / NO_PROPS / CHAIN combine as before; NO_TRAIL is implied.
 * Every once entry of all 8 lists holds on its last frame without a fault (E22: Sonic 56, Tails 80, Knuckles 72, Amy 57,
 *   E-102 61, Big 55, General Super Sonic 60, kind 8 43); the held world's gameplay equals a twin's in every pair (E20);
 *   no game-heap or host-heap leak over 20 held plays ended every way (E21, also under SA1_GUARD_ALLOC).
 * For G-SA1's wheel: pass SA1_EMOTE_HOLD for a slot whose "Hold the last pose" is on (default on for once entries; a loop
 *   entry ignores it); treat STATE_HOLDING like PLAYING where the wheel decides "chosen again: back to standing"
 *   (cl_wheel.lua W.PlayBody checks PLAYING / ENDING today) - STOP_BLEND then blends the held pose into the stand.
 * README line: "Emote wheel: an animation that ends in a pose (the victory pose and others) now holds its last frame until
 *   you move, jump, press the action button or pick another animation (option 'Hold the last pose', per slot)."
 * ------------------------------------------------------------------------------------------------------------------------
 *
 * ---- API NOTES (round 100-EV, G-SA1 1.0.0-beta1; sadc docs/research/emotes_ev.md 7.1, 10.1): the cutscene animations ----
 * Header: libsa1.h "cutscene animations" (SA1_API_EMOTE_EVENT 1): SA1_EMOTE_EVENT 2 (3 reserved: SA1_EMOTE_MOTION),
 *   SA1_EMOTE_CLASS_EVENT 15, SA1_EMOTE_F_EVENT / ROOT_MOVES / LIFTED / RESTS_ON 0x100 / 0x200 / 0x400 / 0x800,
 *   sa1_emote_info.event / event_order / cast / pace / lift / num_events / events (after dup_of), sa1_emote_event_load
 *   (any thread), sa1_emote_event_ready, SA1_COPT_EMOTE_LIFT 10 (routed in src/sa1_hostobj.c), sa1_state_ex.emote_lift.
 * The normal lists of the six end with their cutscene animations (Sonic 107 + 80, Tails 140 + 65, Knuckles 122 + 35, Amy
 *   105 + 88, E-102 89 + 31, Big 96 + 35; kind 8 and the General form: none); index = the place among them. E2, E12 and
 *   E22 test the rows and extras (base_count); T1-T7 and T9 (ev_*) the cutscene animations; T8 is the LIB gate.
 * Tests: T1 ev_catalogue, T2 ev_loader, T3 ev_play_all, T4 ev_identity, T5 ev_copy (the world's copy of the motion equals
 *   the disc's, key by key: in place of the plan's pose comparison), T6 ev_bridges, T7 ev_follower, T9 ev_lift.
 * Round r1-fix-ev (the verifier r1-verify-ev's findings): Knuckles 35 (his six EV016A / EV016B animations are his wheel's
 *   extras k_item_c0..2 / k_item_fg0..2 key for key: 334 in all); T2 also checks in a world of each kind that no cutscene
 *   animation is a copy of a row or extra of its wheel, and that a failed read leaves sa1_last_error as it was; T9 checks the
 *   lift refined at load with the welded CPU pose (the block's lift) and the drawn body's lowest point against the stand's.
 * ------------------------------------------------------------------------------------------------------------------------
 *
 * ---- API NOTES (round 1.0.0-beta2, b2-gen; sadc docs/research/emotes_ev.md 16.2.3, 16.6 E1, 10.1 T5; plan100b2/r2 3 C1, C4, C5)
 * Step E's data: the generated catalogues hold Dr. Eggman (kind 1: 24 rows + 3 extras, 20 cutscene animations) and Tikal
 *   (kind 4: 9 rows, 36 cutscene animations), from SADC/docs/research/emote_actions_eggman.tsv / _tikal.tsv. The generated
 *   sa1em_list_of / sa1ev_list_of give them only while SA1EM_EGGTIK_LISTED is 1 (never until src/sa1_emote.h defines
 *   SA1EM_EGGTIK_BUILT, then the -O0 build at once and the optimised archives once it is 1: b2-p1's switch, set once L7
 *   passes); sa1em_list_all / sa1ev_list_all (declared below) give every list. et_catalogue (16.6 E1) checks the counts,
 *   the order, the names and dup_of against the TSVs, the cutscene entries' fields, and the gate's state through a context
 *   with their character sets loaded; T1 / T2 follow the gate (the six's 334 unchanged).
 * C5: every label is "" (the field is kept: sa1em_entry and sa1_emote_info keep their shape); E12 checks it.
 * C1: --measure-lift measures Tails' stand and each pose over a whole tail cycle (LIFT_CYCLE pairs each; emote_lift.tsv's
 *   pairs column), ev_lift_tails checks his lifted entries the way the R1 verifier did (within 0.10 of the stand at 1/64).
 * C4: ev_matrix (10.1's T5) compares the drawn body's node matrices with an independent forward kinematics of the copied
 *   motion written in this file (never sa1_pose.c), within 1e-4.
 * ------------------------------------------------------------------------------------------------------------------------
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
#include "sa1_emote_ev.h"  /* round 100-EV: the cutscene animations' catalogue (T1-T9) */
#include "sa1_hostobj.h"    /* sa1ho_world_heap: the game heap */
#include "sa1_capture.h"    /* round 1.0.0-beta2 (C4): sa1_character_capture, the drawn models' records and matrices */
#include "test_util.h"
#include "guard_alloc.c"    /* SA1_GUARD_ALLOC=1 or --guard-alloc: every library heap block against a guard page */
#define sa1_host_defaults(h) (sa1_host_defaults(h), ga_host(h))

#if !defined(_WIN32)
#include <pthread.h>
#endif

#ifndef EMOTE_TEST_FACES
#define EMOTE_TEST_FACES 0
#endif

static int g_fail, g_ok, g_verbose, g_faults;
static const char *g_gdi;
static const char *g_tsv;
static const char *g_lift_out;      /* round r1-fix-ev: --measure-lift FILE */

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
#define A_PLAYER_TWP    0x8C78C608u
#define A_PLAYER_PWP    0x8C78C668u
#define T_FLAG          0x04u
#define T_EWP           0x3Cu
#define T_POS           0x20u
#define E_F3C           0x3Cu
#define E_LIST40        0x40u
#define E_BUF44         0x44u
#define E_FACE          0x5Cu           /* the face block 0x5C..0x6B */
#define P_JVMODE        0x122u
#define P_PLACT         0x140u
#define FN_MALLOC       0x8C098A80u     /* void *MAlloc(Sint32) */
#define FN_MFREE        0x8C098B42u     /* void MFree(void *) */
#define FN_SPRING       0x8C07C720u     /* (pno, x, y, z): the ground spring's request (smode 3 with a speed) */
#define FN_EV_SETACTION 0x8C04B4D2u
#define FN_EV_CLEAR     0x8C04B48Cu

static const char *k_kinds[9] = { "Sonic", "Eggman", "Tails", "Knuckles", "Tikal", "Amy", "E-102", "Big", "Super Sonic" };

/* round 0.9.5 (board095_perf.md 4, L1): the lines the host's callback gets, counted per level while g_logcap is set */
static int g_logcap;
static uint32_t g_log_error, g_log_warn, g_log_other;

static void log_cb(void *user, int32_t level, const char *msg)
{
    (void)user;
    if (g_logcap) {
        if (level >= SA1_LOG_ERROR) {
            g_log_error++;
        } else if (level == SA1_LOG_WARN) {
            g_log_warn++;
        } else {
            g_log_other++;
        }
    }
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
    if (!arena(g) || sa1g_world_rd32(w, g & ~3u, &v) != 0) {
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

static void wr32(sa1g_world *w, uint32_t g, uint32_t v)
{
    if (arena(g)) {
        sa1g_world_wr32(w, g & ~3u, v);
    }
}

static void wr16(sa1g_world *w, uint32_t g, uint32_t v)
{
    uint32_t a = g & ~3u, sh = 8u * (g & 2u), o = rd32(w, a);
    wr32(w, a, (o & ~(0xFFFFu << sh)) | ((v & 0xFFFFu) << sh));
}

/* any guest word the world maps (the arena, segment 0x18) */
static uint32_t rdx32(const sa1g_world *w, uint32_t g)
{
    uint32_t v = 0;
    const void *p;
    if (g == 0) {
        return 0;
    }
    if (arena(g)) {
        return rd32(w, g);
    }
    if (((g >> 24) & 31u) == SA1G_SEG_EXT && (size_t)(g & 0xFFFFFFu) + 4u <= w->ext_used) {
        p = sa1g_world_ptr(w, g);
        memcpy(&v, p, 4);
    }
    return v;
}

static uint32_t twp0(const sa1g_world *w)
{
    return rd32(w, A_PLAYER_TWP);
}

static uint32_t pwp0(const sa1g_world *w)
{
    return rd32(w, A_PLAYER_PWP);
}

static uint32_t ewp0(const sa1g_world *w)
{
    uint32_t t = twp0(w);
    return t ? rd32(w, t + T_EWP) : 0u;
}

static uint32_t heap_total(const sa1g_world *w)
{
    uint32_t total = 0, largest = 0;
    sa1ho_world_heap(w, &total, &largest);
    return total;
}

static uint32_t heap_largest(const sa1g_world *w)
{
    uint32_t total = 0, largest = 0;
    sa1ho_world_heap(w, &total, &largest);
    return largest;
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

#define MK_GENERAL      1   /* kind 0 super-capable General, Super from the start (SA1_SUPER_START), no drain */
#define MK_GENERAL_OFF  2   /* kind 0 super-capable General, normal at the start */
#define MK_PUPPET       4

static sa1_character_id mk(sa1_context *ctx, int32_t kind, float y, int how)
{
    sa1_character_desc d;
    sa1_character_id id = 0;
    sa1_status st;
    memset(&d, 0, sizeof d);
    d.struct_size = sizeof d;
    d.kind = kind;
    d.flags = (how & MK_PUPPET) ? SA1_CREATE_PUPPET : (SA1_CREATE_WORLD | SA1_CREATE_SA1_SPACE | SA1_CREATE_ANGLES |
                                                        SA1_CREATE_START_RINGS);
    d.position[0] = 100.0f;
    d.position[1] = y;
    d.position[2] = 100.0f;
    d.start_rings = 60;
    if (how & MK_PUPPET) {
        d.flags |= SA1_CREATE_SA1_SPACE;
    } else if (kind == SA1_CHAR_SUPER_SONIC) {
        d.flags |= SA1_CREATE_SUPER;
        d.super_flags = SA1_SUPER_NO_DRAIN;
    } else if (how & (MK_GENERAL | MK_GENERAL_OFF)) {
        d.flags |= SA1_CREATE_SUPER | SA1_CREATE_SUPER_CAPABLE;
        d.super_flags = SA1_SUPER_GENERAL | SA1_SUPER_NO_DRAIN | ((how & MK_GENERAL) ? SA1_SUPER_START : 0u);
    }
    st = sa1_character_create_ex(ctx, &d, &id);
    if (SA1_FAILED(st)) {
        printf("  create %s: %s: %s\n", kind >= 0 && kind < 9 ? k_kinds[kind] : "?", sa1_status_string(st),
               sa1_last_error(ctx));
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

static int run(sa1_context *ctx, sa1_character_id id, int pairs)
{
    int i;
    for (i = 0; i < pairs; i++) {
        if (tick(ctx, id, 0, 0, 0) != 0) {
            return -1;
        }
    }
    return 0;
}

static void xstate(sa1_context *ctx, sa1_character_id id, sa1_state_ex *x)
{
    memset(x, 0, sizeof *x);
    x->struct_size = sizeof *x;
    sa1_character_state_ex(ctx, id, x);
}

static sa1_status emote_ex(sa1_context *ctx, sa1_character_id id, uint32_t n, const uint32_t *src, const uint32_t *idx,
                           int32_t last_play, uint32_t flags, int32_t link)
{
    sa1_emote e;
    uint32_t i;
    memset(&e, 0, sizeof e);
    e.struct_size = sizeof e;
    e.count = n;
    for (i = 0; i < n; i++) {
        e.items[i].source = src[i];
        e.items[i].index = idx[i];
        e.items[i].play = i + 1u == n ? last_play : SA1_EMOTE_PLAY_DEFAULT;
    }
    e.link = link;
    e.flags = flags;
    return sa1_character_emote(ctx, id, &e);
}

static sa1_status emote_row(sa1_context *ctx, sa1_character_id id, uint32_t row, int32_t play, uint32_t flags)
{
    uint32_t s = SA1_EMOTE_ROW;
    return emote_ex(ctx, id, 1, &s, &row, play, flags, -1);
}

/* round 100-EV: the rows and extras of a list - sa1_emote_count less the cutscene animations after them (E2, E12, E22 are
   the rows' and extras' tests; T1-T9 below the cutscene animations') */
static uint32_t base_count(sa1_context *ctx, int32_t kind, uint32_t form)
{
    uint32_t n = sa1_emote_count(ctx, kind, form), i;
    for (i = 0; i < n; i++) {
        sa1_emote_info info;
        memset(&info, 0, sizeof info);
        info.struct_size = sizeof info;
        if (sa1_emote_get(ctx, kind, form, i, &info) == SA1_OK && info.source == SA1_EMOTE_EVENT) {
            return i;
        }
    }
    return n;
}

static void winfo(sa1_context *ctx, sa1_character_id id, sa1em_world_info *i)
{
    sa1em_world_info_get(sa1_character_world(ctx, id), i);
}

/* the opaque body draws of the last render: count, triangles, archives, extents relative to the drawn root */
typedef struct body_t {
    uint32_t draws, tris, archives;
    float lo, hi, span, cx, cy, cz;
} body_t;

static void body(sa1_context *ctx, sa1_character_id id, float alpha, body_t *b)
{
    const sa1_render *rd = NULL;
    uint32_t i, k, t, nv = 0;
    float lo = 1e9f, hi = -1e9f, xlo = 1e9f, xhi = -1e9f, zlo = 1e9f, zhi = -1e9f, sx = 0, sy = 0, sz = 0;
    memset(b, 0, sizeof *b);
    if (sa1_character_render(ctx, id, alpha, &rd) != SA1_OK || rd == NULL) {
        return;
    }
    for (i = 0; i < rd->num_draws; i++) {
        const sa1_draw *d = &rd->draws[i];
        if (d->prim != SA1_PRIM_TRIANGLES || d->source != SA1_SOURCE_CHARACTER || d->archive < 0 ||
            (d->flags & (SA1_DRAW_SHADOW | SA1_DRAW_BLEND | SA1_DRAW_EFFECT | SA1_DRAW_AFTERIMAGE))) {
            /* the opaque body only (not Super Sonic's aura, the after-images, effects or the blob shadow) */
            continue;
        }
        b->draws++;
        b->tris += d->count;
        if (d->archive < 32) {
            b->archives |= 1u << d->archive;
        }
        for (t = d->first; t < d->first + d->count; t++) {
            for (k = 0; k < 3; k++) {
                const float *p = &rd->positions[9 * t + 3 * k];
                float y = p[1] - rd->position[1], x = p[0] - rd->position[0], z = p[2] - rd->position[2];
                lo = y < lo ? y : lo;
                hi = y > hi ? y : hi;
                xlo = x < xlo ? x : xlo;
                xhi = x > xhi ? x : xhi;
                zlo = z < zlo ? z : zlo;
                zhi = z > zhi ? z : zhi;
                sx += x;
                sy += y;
                sz += z;
                nv++;
            }
        }
    }
    if (nv) {
        b->lo = lo;
        b->hi = hi;
        b->span = (xhi - xlo) > (zhi - zlo) ? (xhi - xlo) : (zhi - zlo);
        b->cx = sx / (float)nv;
        b->cy = sy / (float)nv;
        b->cz = sz / (float)nv;
    }
}

static float body_diff(const body_t *a, const body_t *b)
{
    float d = fabsf(a->lo - b->lo);
    d = fmaxf(d, fabsf(a->hi - b->hi));
    d = fmaxf(d, fabsf(a->span - b->span));
    d = fmaxf(d, fabsf(a->cx - b->cx));
    d = fmaxf(d, fabsf(a->cy - b->cy));
    d = fmaxf(d, fabsf(a->cz - b->cz));
    return d;
}

/* gameplay snapshot (identity) */
typedef struct snap_t {
    float pos[3], spd[3];
    int32_t mode, action;
    uint32_t rnd, flags;
    int32_t rings;
} snap_t;

static void snap(sa1_context *ctx, sa1_character_id id, snap_t *s)
{
    sa1_state_ex x;
    xstate(ctx, id, &x);
    memset(s, 0, sizeof *s);
    memcpy(s->pos, x.sa1_position, 12);
    memcpy(s->spd, x.speed, 12);
    s->mode = x.mode;
    s->action = x.action;
    s->rnd = x.rand_state;
    s->flags = x.game_flags;
    s->rings = x.rings;
}

static int snap_eq(const snap_t *a, const snap_t *b)
{
    return memcmp(a->pos, b->pos, 12) == 0 && memcmp(a->spd, b->spd, 12) == 0 && a->mode == b->mode &&
           a->action == b->action && a->rnd == b->rnd && a->flags == b->flags && a->rings == b->rings;
}

/* frames per pair of a row as the lane plays it (the TSVs' ev_speed x 2 / the per-pair advance) */
static float row_per_pair(sa1_context *ctx, int32_t kind, uint32_t row)
{
    sa1_action_info ai;
    float base;
    memset(&ai, 0, sizeof ai);
    ai.struct_size = sizeof ai;
    if (sa1_action_info_get(ctx, kind, row, &ai) != SA1_OK) {
        return 0.0f;
    }
    if (ai.mode == 9 || ai.mode == 10 || ai.mode == 11) {
        base = 1.0f;
    } else if (ai.mode == 12 || !(ai.speed > 0.0f)) {
        base = 0.5f;
    } else {
        base = ai.speed;
    }
    return 2.0f * base;
}

/* calls inside a world (tests only) */
typedef struct call_req {
    uint32_t fn, a;
    int32_t n;
    float f[3];
    uint32_t ret;
} call_req;

static void malloc_cb(sa1g_world *w, void *user)
{
    call_req *r = (call_req *)user;
    void *p = ((void *(*)(int32_t))sa1_fn(SA1_GFN_C(FN_MALLOC), 0u))(r->n);
    (void)w;
    r->ret = p != NULL ? sa1_encode(p) : 0u;
}

static void mfree_cb(sa1g_world *w, void *user)
{
    call_req *r = (call_req *)user;
    (void)w;
    ((void (*)(void *))sa1_fn(SA1_GFN_C(FN_MFREE), 0u))(sa1_decode(r->a));
}

static void spring_cb(sa1g_world *w, void *user)
{
    call_req *r = (call_req *)user;
    (void)w;
    ((void (*)(uint8_t, float, float, float))sa1_fn(SA1_GFN_C(FN_SPRING), 0u))(0, r->f[0], r->f[1], r->f[2]);
}

/* the raw queue (tests only: the research probe's way, in a world the lane never touched) */
static void rawq_cb(sa1g_world *w, void *user)
{
    call_req *r = (call_req *)user;
    void *t = sa1_decode(twp0(w));
    ((void (*)(void *))sa1_fn(SA1_GFN_C(FN_EV_CLEAR), 0u))(t);
    if (r->a != 0) {
        ((void (*)(void *, void *, void *, float, int32_t, int32_t))sa1_fn(SA1_GFN_C(FN_EV_SETACTION), 0u))(
            t, sa1_decode(r->a), NULL, r->f[0], 1, 0);
    }
}

/* ---- E1 identity -------------------------------------------------------------------------------------------------------- */
static void t_identity(sa1_context *ctx)
{
    sa1_character_id ia = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0), ib = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0);
    static const uint32_t sched_pair[5] = { 20, 130, 200, 255, 0xFFFFFFFFu };
    static const uint32_t sched_row[4] = { 26, 3, 81, 26 };
    uint32_t next = 0, p, emoting = 0, accepted = 0, refusals = 0, cancels = 0;
    int first = -1;
    sa1em_world_info wi;
    printf("== E1 identity: two Sonic worlds, 1,300 pairs of the same input, B emotes (cancelled by input)\n");
    if (!ia || !ib) {
        CHECK(0, "worlds");
        return;
    }
    for (p = 0; p < 1300; p++) {
        float sy = 0.0f;
        uint32_t bt = 0;
        snap_t sa, sb;
        sa1_state_ex xb;
        if (p >= 60 && p < 120) {
            sy = 1.0f;          /* run */
        }
        if (p == 160) {
            bt = SA1_BUTTON_JUMP;
        }
        if (p >= 240 && p < 250) {
            sy = 0.6f;          /* a short walk while B emotes: the input cancels it */
        }
        if (next < 4 && p >= sched_pair[next]) {
            sa1_status st = emote_row(ctx, ib, sched_row[next], SA1_EMOTE_PLAY_DEFAULT, SA1_EMOTE_CHAIN);
            if (st == SA1_OK) {
                accepted++;
                next++;
            } else {
                refusals++;     /* not standing yet (after the run, the jump): the next pair again */
            }
        }
        if (tick(ctx, ia, 0, sy, bt) != 0 || tick(ctx, ib, 0, sy, bt) != 0) {
            break;
        }
        xstate(ctx, ib, &xb);
        emoting += xb.emote_state != SA1_EMOTE_STATE_NONE;
        snap(ctx, ia, &sa);
        snap(ctx, ib, &sb);
        if (first < 0 && !snap_eq(&sa, &sb)) {
            first = (int)p;
            printf("  first difference at pair %u: A mode %d act %d pos %.3f %.3f %.3f rand %08X | B mode %d act %d pos "
                   "%.3f %.3f %.3f rand %08X\n", (unsigned)p, (int)sa.mode, (int)sa.action, (double)sa.pos[0],
                   (double)sa.pos[1], (double)sa.pos[2], (unsigned)sa.rnd, (int)sb.mode, (int)sb.action,
                   (double)sb.pos[0], (double)sb.pos[1], (double)sb.pos[2], (unsigned)sb.rnd);
        }
    }
    winfo(ctx, ib, &wi);
    cancels = wi.cancels_input;
    CHECK(first < 0, "position, speed, mode, action, flags, rings and rand identical in all 1,300 pairs");
    CHECK(emoting >= 1100u, "B emoted %u pairs (>= 1,100), %u emotes accepted (%u refusals while not standing), %u "
          "cancels by input", (unsigned)emoting, (unsigned)accepted, (unsigned)refusals, (unsigned)cancels);
    CHECK(cancels >= 2u, "the run and the walk cancelled emotes before their pairs (%u)", (unsigned)cancels);
    sa1_character_destroy(ctx, ia);
    sa1_character_destroy(ctx, ib);
}

/* ---- E2 catalogue: every entry of every list plays -------------------------------------------------------------------- */
typedef struct cat_list {
    int32_t kind;
    uint32_t form;
    int how;
    uint32_t want;              /* the TSVs' offered count */
} cat_list;

static const cat_list k_cat[8] = {
    { SA1_CHAR_SONIC, SA1_EMOTE_FORM_NORMAL, 0, 107 },     { SA1_CHAR_TAILS, 0, 0, 140 },
    { SA1_CHAR_KNUCKLES, 0, 0, 122 },                      { SA1_CHAR_AMY, 0, 0, 105 },
    { SA1_CHAR_GAMMA, 0, 0, 89 },                          { SA1_CHAR_BIG, 0, 0, 96 },
    { SA1_CHAR_SONIC, SA1_EMOTE_FORM_SUPER, MK_GENERAL, 119 }, { SA1_CHAR_SUPER_SONIC, 0, 0, 92 },
};

static void t_catalogue(sa1_context *ctx)
{
    size_t li;
    printf("== E2 catalogue: every entry of every list plays without a fault (one item, NO_TRAIL)\n");
    for (li = 0; li < sizeof k_cat / sizeof k_cat[0]; li++) {
        const cat_list *L = &k_cat[li];
        uint32_t n = base_count(ctx, L->kind, L->form), i, ok = 0, bad = 0, late = 0, arch_bad = 0, mode_bad = 0;
        uint32_t stand_mode = L->kind == SA1_CHAR_SUPER_SONIC ? 71u : 1u;
        uint32_t want_arch = L->kind == SA1_CHAR_SUPER_SONIC ? 1u : (L->how & MK_GENERAL) ? (1u << 5) : 0u;
        sa1_character_id id = mk(ctx, L->kind, 0.5f, L->how);
        char first_bad[160] = "";
        const char *name = L->how & MK_GENERAL ? "General Super Sonic" : k_kinds[L->kind];
        if (!id || run(ctx, id, 8) != 0) {
            CHECK(0, "%s: world", name);
            continue;
        }
        for (i = 0; i < n; i++) {
            sa1_emote_info info;
            sa1_status st = SA1_ERR_UNSUPPORTED;
            uint32_t pairs, maxp, draws = 0, arch = 0, tries;
            int loop, ended = 0, faulted = 0;
            float per_pair;
            memset(&info, 0, sizeof info);
            info.struct_size = sizeof info;
            sa1_emote_get(ctx, L->kind, L->form, i, &info);
            for (tries = 0; tries < 60 && st == SA1_ERR_UNSUPPORTED; tries++) {
                uint32_t s = info.source, x = info.index;
                st = emote_ex(ctx, id, 1, &s, &x, SA1_EMOTE_PLAY_DEFAULT, SA1_EMOTE_NO_TRAIL, -1);
                if (st == SA1_ERR_UNSUPPORTED) {
                    run(ctx, id, 1);
                }
            }
            if (st != SA1_OK) {
                bad++;
                if (!first_bad[0]) {
                    snprintf(first_bad, sizeof first_bad, "%u %s: %s (%s)", (unsigned)i, info.internal_name,
                             sa1_status_string(st), sa1_last_error(ctx));
                }
                continue;
            }
            loop = info.play == SA1_EMOTE_PLAY_LOOP;
            per_pair = info.source == SA1_EMOTE_EXTRA ? 2.0f : row_per_pair(ctx, L->kind, info.index);
            maxp = loop ? 12u : (uint32_t)ceilf((float)info.frames / (per_pair > 0.0f ? per_pair : 1.0f)) + 2u + 8u;  /* + the bridge into it */
            for (pairs = 0; pairs < maxp + 40u; pairs++) {
                sa1_state_ex x;
                body_t b;
                if (tick(ctx, id, 0, 0, 0) != 0) {
                    faulted = 1;
                    break;
                }
                xstate(ctx, id, &x);
                if ((uint32_t)x.mode != stand_mode) {
                    mode_bad++;
                }
                if (pairs == 0 || x.emote_state != SA1_EMOTE_STATE_NONE) {
                    /* the first pair drew the entry (a short one may end in it: Sonic's 82 at 30 frames per pair) */
                    body(ctx, id, 1.0f, &b);
                    draws = b.draws > draws ? b.draws : draws;
                    arch |= b.archives;
                }
                if (x.emote_state == SA1_EMOTE_STATE_NONE) {
                    ended = 1;
                    break;
                }
                if (loop && pairs + 1u >= maxp) {
                    break;
                }
            }
            if (faulted) {
                bad++;
                if (!first_bad[0]) {
                    snprintf(first_bad, sizeof first_bad, "%u %s: world fault", (unsigned)i, info.internal_name);
                }
                sa1_character_destroy(ctx, id);
                id = mk(ctx, L->kind, 0.5f, L->how);
                run(ctx, id, 8);
                continue;
            }
            if (loop) {
                sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_NOW);
                run(ctx, id, 1);
            } else if (!ended || pairs + 1u > maxp) {
                late++;
                if (!first_bad[0]) {
                    snprintf(first_bad, sizeof first_bad, "%u %s: once entry %s after %u pairs (bound %u)", (unsigned)i,
                             info.internal_name, ended ? "ended" : "still playing", (unsigned)pairs + 1u, (unsigned)maxp);
                }
                sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_NOW);
                run(ctx, id, 1);
            }
            if (draws == 0) {
                bad++;
                if (!first_bad[0]) {
                    snprintf(first_bad, sizeof first_bad, "%u %s: no body draws", (unsigned)i, info.internal_name);
                }
                continue;
            }
            if (arch != want_arch && !(want_arch == 0u && (arch & ~0x1Fu) == 0u)) {
                arch_bad++;
                if (!first_bad[0]) {
                    snprintf(first_bad, sizeof first_bad, "%u %s: archives %X (want %X)", (unsigned)i,
                             info.internal_name, (unsigned)arch, (unsigned)want_arch);
                }
            }
            ok++;
            run(ctx, id, 2);
        }
        CHECK(n == L->want && bad == 0 && late == 0 && arch_bad == 0 && mode_bad == 0,
              "%s: %u entries (TSVs: %u): %u played, %u failed, %u once entries late, %u archive mismatches, %u pairs out "
              "of the standing mode%s%s", name, (unsigned)n, (unsigned)L->want, (unsigned)ok, (unsigned)bad, (unsigned)late,
              (unsigned)arch_bad, (unsigned)mode_bad, first_bad[0] ? "; first: " : "", first_bad);
        sa1_character_destroy(ctx, id);
    }
}

/* ---- E3 cross_object ------------------------------------------------------------------------------------------------------ */
static void t_cross_object(sa1_context *ctx)
{
    static const struct { int32_t kind; uint32_t a, b; } k[2] = { { SA1_CHAR_SONIC, 82, 83 }, { SA1_CHAR_KNUCKLES, 33, 34 } };
    size_t i;
    printf("== E3 cross_object: two items of different objects (link 8): no fault, the second starts unblended\n");
    for (i = 0; i < 2; i++) {
        sa1_character_id id = mk(ctx, k[i].kind, 0.5f, 0);
        sa1g_world *w;
        uint32_t src[2] = { SA1_EMOTE_ROW, SA1_EMOTE_ROW }, idx[2], p, second = 0, link2 = 0xFF, faults0 = (uint32_t)g_faults;
        sa1em_world_info wi;
        sa1_status st;
        idx[0] = k[i].a;
        idx[1] = k[i].b;
        if (!id || run(ctx, id, 8) != 0) {
            CHECK(0, "world");
            continue;
        }
        w = sa1_character_world(ctx, id);
        st = emote_ex(ctx, id, 2, src, idx, SA1_EMOTE_PLAY_ONCE, SA1_EMOTE_NO_TRAIL, 8);
        for (p = 0; p < 200 && st == SA1_OK; p++) {
            sa1_state_ex x;
            if (tick(ctx, id, 0, 0, 0) != 0) {
                break;
            }
            xstate(ctx, id, &x);
            if (x.emote_item == 1 && !second) {
                uint32_t head = rd32(w, ewp0(w) + E_LIST40);
                second = p + 1u;
                link2 = head ? rd8(w, head + 1u) : 0xFEu;
            }
            if (x.emote_state == SA1_EMOTE_STATE_NONE) {
                break;
            }
        }
        winfo(ctx, id, &wi);
        CHECK(st == SA1_OK && (uint32_t)g_faults == faults0 && second > 0 && link2 == 0 && wi.groups >= 2u,
              "%s %u then %u: no fault, the second item from pair %u with linkframe %u, %u groups queued",
              k_kinds[k[i].kind], (unsigned)k[i].a, (unsigned)k[i].b, (unsigned)second, (unsigned)link2,
              (unsigned)wi.groups);
        sa1_character_destroy(ctx, id);
    }
}

/* ---- E4 pacing ------------------------------------------------------------------------------------------------------------- */
static void t_pacing(sa1_context *ctx)
{
    static const struct { int32_t kind; uint32_t row; } k[7] = {
        { SA1_CHAR_SONIC, 0 }, { SA1_CHAR_TAILS, 0 }, { SA1_CHAR_KNUCKLES, 0 }, { SA1_CHAR_AMY, 0 },
        { SA1_CHAR_GAMMA, 0 }, { SA1_CHAR_BIG, 0 },   { SA1_CHAR_SUPER_SONIC, 130 },
    };
    size_t i;
    printf("== E4 pacing: the queue frame advance per pair = 2 x racio for every kind (kind 8 included)\n");
    for (i = 0; i < 7; i++) {
        sa1_character_id id = mk(ctx, k[i].kind, 0.5f, 0);
        float want = row_per_pair(ctx, k[i].kind, k[i].row), sum = 0, prev = -1;
        int n = 0, p;
        if (!id || run(ctx, id, 8) != 0) {
            CHECK(0, "world");
            continue;
        }
        emote_row(ctx, id, k[i].row, SA1_EMOTE_PLAY_LOOP, 0);
        for (p = 0; p < 12; p++) {
            sa1_state_ex x;
            tick(ctx, id, 0, 0, 0);
            xstate(ctx, id, &x);
            if (prev >= 0.0f && x.emote_frame > prev) {
                sum += x.emote_frame - prev;
                n++;
            }
            prev = x.emote_frame;
        }
        CHECK(n > 0 && fabsf(sum / (float)n - want) < 1e-4f, "%s row %u: %.4f frames per pair (2 x racio %.4f)",
              k_kinds[k[i].kind], (unsigned)k[i].row, n ? (double)(sum / (float)n) : 0.0, (double)want);
        sa1_character_destroy(ctx, id);
    }
}

/* ---- E5 cancel -------------------------------------------------------------------------------------------------------------- */
static void cancel_input_case(sa1_context *ctx, const char *what, float sy, uint32_t bt, uint32_t flags)
{
    sa1_character_id ia = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0), ib = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0);
    sa1_state_ex xb;
    snap_t sa, sb;
    int p;
    run(ctx, ia, 8);
    run(ctx, ib, 8);
    emote_row(ctx, ib, 81, SA1_EMOTE_PLAY_DEFAULT, flags);
    for (p = 0; p < 6; p++) {
        tick(ctx, ia, 0, 0, 0);
        tick(ctx, ib, 0, 0, 0);
    }
    tick(ctx, ia, 0, sy, bt);
    tick(ctx, ib, 0, sy, bt);
    xstate(ctx, ib, &xb);
    snap(ctx, ia, &sa);
    snap(ctx, ib, &sb);
    if (flags & SA1_EMOTE_KEEP_INPUT) {
        sa1em_world_info wi;
        winfo(ctx, ib, &wi);
        CHECK(xb.emote_state != SA1_EMOTE_STATE_NONE && wi.cancels_input == 0 && snap_eq(&sa, &sb),
              "%s with KEEP_INPUT | IN_AIR (the host cancels; the walk leaves the standing mode, which IN_AIR keeps): "
              "still playing after the pair, no input cancel, the state equals the no-emote world's", what);
    } else {
        CHECK(xb.emote_state == SA1_EMOTE_STATE_NONE && snap_eq(&sa, &sb),
              "%s: the queue empty before the pair; that pair's state equals the no-emote world's", what);
    }
    sa1_character_destroy(ctx, ia);
    sa1_character_destroy(ctx, ib);
}

static void cancel_state_case(sa1_context *ctx, const char *what, int how)
{
    sa1_character_id id = mk(ctx, SA1_CHAR_SONIC, 0.5f, how == 3 || how == 4 ? (how == 3 ? MK_GENERAL_OFF : MK_GENERAL) : 0);
    sa1g_world *w;
    sa1_state_ex x0, x1;
    sa1em_world_info wi;
    sa1_status st = SA1_OK;
    if (!id || run(ctx, id, 8) != 0) {
        CHECK(0, "%s: world", what);
        return;
    }
    w = sa1_character_world(ctx, id);
    emote_row(ctx, id, 81, SA1_EMOTE_PLAY_DEFAULT, 0);
    run(ctx, id, 4);
    xstate(ctx, id, &x0);
    if (how == 0) {
        sa1_damage d;
        memset(&d, 0, sizeof d);
        d.struct_size = sizeof d;
        st = sa1_character_damage(ctx, id, &d);
    } else if (how == 1) {
        call_req r;
        memset(&r, 0, sizeof r);
        r.f[1] = 4.0f;
        st = sa1g_world_call(w, spring_cb, &r);
    } else if (how == 2) {
        /* leaving the ground: a moving floor that drops away - here the host moves him 40 units up between pairs */
        uint32_t t = twp0(w), v;
        float y;
        v = rd32(w, t + T_POS + 4u);
        memcpy(&y, &v, 4);
        y += 40.0f;
        memcpy(&v, &y, 4);
        wr32(w, t + T_POS + 4u, v);
    } else if (how == 3) {
        st = sa1_character_order(ctx, id, SA1_ORDER_SUPER);
    } else {
        st = sa1_character_order(ctx, id, SA1_ORDER_NORMAL);
    }
    tick(ctx, id, 0, 0, 0);
    tick(ctx, id, 0, 0, 0);
    xstate(ctx, id, &x1);
    winfo(ctx, id, &wi);
    CHECK(st == SA1_OK && x0.emote_state != SA1_EMOTE_STATE_NONE && x1.emote_state == SA1_EMOTE_STATE_NONE &&
              wi.cancels_state >= 1u,
          "%s: cancelled (playing before, none after; mode %d -> %d, %u state cancels)", what, (int)x0.mode, (int)x1.mode,
          (unsigned)wi.cancels_state);
    sa1_character_destroy(ctx, id);
}

static void t_cancel(sa1_context *ctx)
{
    printf("== E5 cancel: input before the pair, the gameplay after it\n");
    cancel_input_case(ctx, "stick", 0.6f, 0, 0);
    cancel_input_case(ctx, "jump", 0.0f, SA1_BUTTON_JUMP, 0);
    cancel_input_case(ctx, "action", 0.0f, SA1_BUTTON_ACTION, 0);
    cancel_input_case(ctx, "stick", 0.6f, 0, SA1_EMOTE_KEEP_INPUT | SA1_EMOTE_IN_AIR);
    cancel_state_case(ctx, "hurt (sa1_character_damage)", 0);
    cancel_state_case(ctx, "a spring (the game's spring request 8C07C720)", 1);
    cancel_state_case(ctx, "leaving the ground", 2);
    cancel_state_case(ctx, "the transformation (SA1_ORDER_SUPER, General)", 3);
    cancel_state_case(ctx, "the revert (SA1_ORDER_NORMAL, General)", 4);
}

/* ---- E6 end ------------------------------------------------------------------------------------------------------------------ */
static float end_jump(sa1_context *ctx, uint32_t flags, int *pairs_out)
{
    sa1_character_id id = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0);
    body_t prev, b;
    float jump = -1.0f;
    int p;
    run(ctx, id, 8);
    emote_row(ctx, id, 3, SA1_EMOTE_PLAY_ONCE, flags);
    memset(&prev, 0, sizeof prev);
    for (p = 0; p < 200; p++) {
        sa1_state_ex x;
        tick(ctx, id, 0, 0, 0);
        xstate(ctx, id, &x);
        body(ctx, id, 1.0f, &b);
        if (x.emote_state == SA1_EMOTE_STATE_NONE && p > 0) {
            /* this pair drew the emote's last pose (the bridge at its target, or the entry's last frame); the next one draws the gameplay */
            tick(ctx, id, 0, 0, 0);
            body(ctx, id, 1.0f, &prev);
            jump = body_diff(&b, &prev);
            break;
        }
        prev = b;
    }
    *pairs_out = p + 1;
    sa1_character_destroy(ctx, id);
    return jump;
}

static void t_end(sa1_context *ctx)
{
    int pairs = 0, p, loop_len;
    float j;
    sa1_character_id id;
    printf("== E6 end: the bridge back, NO_TRAIL, STOP_BLEND, STOP_NOW\n");
    j = end_jump(ctx, 0, &pairs);
    CHECK(j >= 0.0f && j < 0.05f, "row 3 once with the bridge back: ended after %d pairs, end jump %.3f (< 0.05)", pairs,
          (double)j);
    j = end_jump(ctx, SA1_EMOTE_NO_TRAIL, &pairs);
    CHECK(j >= 0.0f && j <= 1.5f, "row 3 with NO_TRAIL: the plain pop back to the gameplay %.3f (what the flag asks for) after %d pairs", (double)j,
          pairs);
    /* STOP_BLEND on a loop (row 81, 63 frames at 2 per pair: 32 pairs a cycle) */
    id = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0);
    run(ctx, id, 8);
    emote_row(ctx, id, 81, SA1_EMOTE_PLAY_DEFAULT, 0);
    run(ctx, id, 10);
    sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_BLEND);
    loop_len = (int)ceilf(63.0f / row_per_pair(ctx, SA1_CHAR_SONIC, 81)) + 8 + (int)ceilf(32.0f / row_per_pair(ctx, 0, 0));
    {
        int ending = 0;
        for (p = 0; p < 200; p++) {
            sa1_state_ex x;
            tick(ctx, id, 0, 0, 0);
            xstate(ctx, id, &x);
            ending |= x.emote_state == SA1_EMOTE_STATE_ENDING;
            if (x.emote_state == SA1_EMOTE_STATE_NONE) {
                break;
            }
        }
        CHECK(ending && p + 1 <= loop_len + 2, "STOP_BLEND on loop 81: blended into the stand (ENDING seen), ended after %d "
              "pairs (one loop + link + the stand: <= %d)", p + 1, loop_len + 2);
    }
    emote_row(ctx, id, 81, SA1_EMOTE_PLAY_DEFAULT, 0);
    run(ctx, id, 10);
    sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_NOW);
    tick(ctx, id, 0, 0, 0);
    {
        sa1_state_ex x;
        sa1g_world *w = sa1_character_world(ctx, id);
        xstate(ctx, id, &x);
        CHECK(x.emote_state == SA1_EMOTE_STATE_NONE && rd32(w, ewp0(w) + E_LIST40) == 0 && rd32(w, ewp0(w) + E_BUF44) == 0,
              "STOP_NOW: the gameplay pose the next pair (queue and blend source empty)");
    }
    sa1_character_destroy(ctx, id);
}

/* ---- E7 air ---------------------------------------------------------------------------------------------------------------- */
static void t_air(sa1_context *ctx)
{
    sa1_character_id ia = mk(ctx, SA1_CHAR_SONIC, 60.0f, 0), ib = mk(ctx, SA1_CHAR_SONIC, 60.0f, 0);
    sa1_status st0, st1;
    char err[128];
    int p, first = -1, land_a = -1, land_b = -1, playing = 0, pairs = 0;
    printf("== E7 air: IN_AIR from 60 units up: falls and lands as without, the queue plays throughout\n");
    if (!ia || !ib || tick(ctx, ia, 0, 0, 0) != 0 || tick(ctx, ib, 0, 0, 0) != 0) {
        CHECK(0, "worlds");
        return;
    }
    st0 = emote_row(ctx, ib, 81, SA1_EMOTE_PLAY_DEFAULT, 0);
    snprintf(err, sizeof err, "%s", sa1_last_error(ctx));
    CHECK(st0 == SA1_ERR_UNSUPPORTED && strcmp(err, "in the air") == 0,
          "without IN_AIR: %s \"%s\" (SA1_ERR_UNSUPPORTED \"in the air\")", sa1_status_string(st0), err);
    st1 = emote_row(ctx, ib, 81, SA1_EMOTE_PLAY_DEFAULT, SA1_EMOTE_IN_AIR);
    for (p = 0; p < 60 && st1 == SA1_OK; p++) {
        snap_t sa, sb;
        sa1_state_ex xa, xb;
        if (tick(ctx, ia, 0, 0, 0) != 0 || tick(ctx, ib, 0, 0, 0) != 0) {
            break;
        }
        snap(ctx, ia, &sa);
        snap(ctx, ib, &sb);
        xstate(ctx, ia, &xa);
        xstate(ctx, ib, &xb);
        if (first < 0 && !snap_eq(&sa, &sb)) {
            first = p;
        }
        if (land_a < 0 && (xa.game_flags & 3u)) {
            land_a = p;
        }
        if (land_b < 0 && (xb.game_flags & 3u)) {
            land_b = p;
        }
        playing += xb.emote_state != SA1_EMOTE_STATE_NONE;
        pairs++;
    }
    CHECK(st1 == SA1_OK && first < 0 && land_a > 0 && land_a == land_b && playing == pairs && pairs == 60,
          "with IN_AIR: %s; identical state in all %d pairs (first difference %d), landed at pair %d / %d, the queue played "
          "%d of %d pairs", sa1_status_string(st1), pairs, first, land_a, land_b, playing, pairs);
    sa1_character_destroy(ctx, ia);
    sa1_character_destroy(ctx, ib);
}

/* ---- E8 first_pair ------------------------------------------------------------------------------------------------------- */
static void t_first_pair(sa1_context *ctx)
{
    sa1_character_id id = mk(ctx, SA1_CHAR_SONIC, 0.0f, 0);    /* on the floor: standing from the first pair */
    sa1em_world_info w0, w1, w2;
    sa1_state_ex x1, x2;
    sa1g_world *w;
    sa1_status st;
    uint32_t jv1 = 0xFFFF;
    int p2;
    char why[SA1EM_WHY_MAX] = "";
    printf("== E8 first_pair: an emote asked before the world's first pair runs after it (never with jvmode != 1)\n");
    if (!id) {
        CHECK(0, "world");
        return;
    }
    st = emote_row(ctx, id, 81, SA1_EMOTE_PLAY_DEFAULT, 0);
    winfo(ctx, id, &w0);
    tick(ctx, id, 0, 0, 0);
    xstate(ctx, id, &x1);
    winfo(ctx, id, &w1);
    w = sa1_character_world(ctx, id);
    if (w != NULL && pwp0(w) != 0) {
        jv1 = rd16(w, pwp0(w) + P_JVMODE);
    }
    for (p2 = 0; p2 < 30; p2++) {
        tick(ctx, id, 0, 0, 0);
        xstate(ctx, id, &x2);
        if (x2.emote_state != SA1_EMOTE_STATE_NONE) {
            break;
        }
    }
    winfo(ctx, id, &w2);
    NOTE("after the first pair: mode %d smode %d flag %X action %d spd %.3f %.3f %.3f step %u", (int)x1.mode, (int)x1.smode,
         (unsigned)x1.game_flags, (int)x1.action, (double)x1.player_speed[0], (double)x1.player_speed[1],
         (double)x1.player_speed[2], (unsigned)x1.step);
    if (w != NULL && sa1em_world_take_note(w, why, sizeof why)) {
        NOTE("refused at the pair start: %s (mode %d)", why, (int)x2.mode);
    }
    CHECK(st == SA1_OK && w0.pending && w0.starts == 0 && x1.emote_state == SA1_EMOTE_STATE_NONE && w1.starts == 0 &&
              w1.pending && jv1 == 1u && x2.emote_state == SA1_EMOTE_STATE_PLAYING && w2.starts == 1 && !w2.pending &&
              w2.refused == 0 && x2.mode == 1,
          "latched (%s, pending %u); after the first pair not started (state %u, jvmode then %u); it waited %u pair(s) "
          "while he landed (the world starts him falling) and started at pair %d (state %u, mode %d, starts %u)",
          sa1_status_string(st), (unsigned)w0.pending, (unsigned)x1.emote_state, (unsigned)jv1,
          (unsigned)w2.waits_settle, p2 + 2, (unsigned)x2.emote_state, (int)x2.mode, (unsigned)w2.starts);

    sa1_character_destroy(ctx, id);
}

/* ---- E9 super ------------------------------------------------------------------------------------------------------------- */
typedef struct bob_t {
    float lo_min, lo_max, hi_min, hi_max;
    uint32_t archives, pairs;
} bob_t;

/* the body's feet / top range over `pairs` pairs while the queue plays */
static void bob(sa1_context *ctx, sa1_character_id id, int pairs, bob_t *o)
{
    int p;
    o->lo_min = o->hi_min = 1e9f;
    o->lo_max = o->hi_max = -1e9f;
    o->archives = 0;
    o->pairs = 0;
    for (p = 0; p < pairs; p++) {
        body_t b;
        if (tick(ctx, id, 0, 0, 0) != 0) {
            return;
        }
        body(ctx, id, 1.0f, &b);
        if (b.draws == 0) {
            continue;
        }
        o->lo_min = fminf(o->lo_min, b.lo);
        o->lo_max = fmaxf(o->lo_max, b.lo);
        o->hi_min = fminf(o->hi_min, b.hi);
        o->hi_max = fmaxf(o->hi_max, b.hi);
        o->archives |= b.archives;
        o->pairs++;
    }
}

static void t_super(sa1_context *ctx)
{
    static const uint32_t curled[4] = { 14, 15, 83, 125 };
    sa1_character_id k8 = mk(ctx, SA1_CHAR_SUPER_SONIC, 0.5f, 0), gen = mk(ctx, SA1_CHAR_SONIC, 0.5f, MK_GENERAL);
    sa1_character_id raw = mk(ctx, SA1_CHAR_SONIC, 0.5f, MK_GENERAL);
    bob_t bk8, bgen, braw, b3k8, b3gen;
    uint32_t i, refused = 0;
    sa1_status st;
    sa1g_world *wr;
    sa1_state_ex x;
    printf("== E9 super: kind 8 (Sonic's rows on the Super body, 130-141 own, curled rows refused) and the General form\n");
    if (!k8 || !gen || !raw || run(ctx, k8, 8) != 0 || run(ctx, gen, 8) != 0 || run(ctx, raw, 8) != 0) {
        CHECK(0, "worlds");
        return;
    }
    for (i = 0; i < 4; i++) {
        refused += emote_row(ctx, k8, curled[i], SA1_EMOTE_PLAY_DEFAULT, 0) == SA1_ERR_INVALID_ARGUMENT;
    }
    CHECK(refused == 4, "kind 8: the curled-body rows 14, 15, 83, 125 refused (%u of 4: SA1_ERR_INVALID_ARGUMENT)",
          (unsigned)refused);
    emote_row(ctx, k8, 3, SA1_EMOTE_PLAY_ONCE, SA1_EMOTE_NO_TRAIL);
    bob(ctx, k8, 20, &b3k8);
    emote_row(ctx, gen, 3, SA1_EMOTE_PLAY_ONCE, SA1_EMOTE_NO_TRAIL);
    bob(ctx, gen, 20, &b3gen);
    run(ctx, k8, 20);
    run(ctx, gen, 20);
    CHECK(b3k8.pairs > 0 && b3k8.archives == 1u, "kind 8 row 3 (Sonic's look-around on the Super body): body archives %X "
          "(archive 0 = SUPERSONIC only)", (unsigned)b3k8.archives);
    CHECK(b3gen.pairs > 0 && b3gen.archives == (1u << 5), "General row 3 (a GT row): body archives %X (archive 5 = "
          "SUPERSONIC in Sonic's set only)", (unsigned)b3gen.archives);
    /* 130 Stationary: kind 8 (its own action at center_height 6.4), the General form through sa1w_world_super_lifted, and
       B_CHAOS7's own action queued raw in a General world (1.0 lower at Sonic's 5.4) */
    st = emote_row(ctx, k8, 130, SA1_EMOTE_PLAY_LOOP, 0);
    run(ctx, k8, 10);       /* the bridge into it */
    bob(ctx, k8, 40, &bk8);
    emote_row(ctx, gen, 130, SA1_EMOTE_PLAY_LOOP, 0);
    run(ctx, gen, 10);
    bob(ctx, gen, 40, &bgen);
    wr = sa1_character_world(ctx, raw);
    {
        call_req r;
        uint32_t plact = rd32(wr, pwp0(wr) + P_PLACT);
        memset(&r, 0, sizeof r);
        r.a = rdx32(wr, plact + 16u * 130u);       /* GT lives in segment 0x18 */
        {
            uint32_t v = rdx32(wr, plact + 16u * 130u + 12u);
            float racio;
            memcpy(&racio, &v, 4);
            r.f[0] = 2.0f * racio;  /* one advance per pair (Sonic's display): 2 x racio, as the lane's */
        }
        sa1g_world_call(wr, rawq_cb, &r);
        bob(ctx, raw, 40, &braw);
        memset(&r, 0, sizeof r);
        sa1g_world_call(wr, rawq_cb, &r);   /* clear */
    }
    NOTE("130 kind 8: feet %.2f..%.2f top %.2f..%.2f | General (lifted): feet %.2f..%.2f top %.2f..%.2f | B_CHAOS7's own "
         "in a General world: feet %.2f..%.2f top %.2f..%.2f", (double)bk8.lo_min, (double)bk8.lo_max,
         (double)bk8.hi_min, (double)bk8.hi_max, (double)bgen.lo_min, (double)bgen.lo_max, (double)bgen.hi_min,
         (double)bgen.hi_max, (double)braw.lo_min, (double)braw.lo_max, (double)braw.hi_min, (double)braw.hi_max);
    CHECK(st == SA1_OK && bk8.pairs > 30 && bk8.archives == 1u, "kind 8 row 130 (its own motion): played, archives %X",
          (unsigned)bk8.archives);
    CHECK(bgen.pairs > 30 && fabsf(bgen.lo_min - bk8.lo_min) <= 0.02f && fabsf(bgen.lo_max - bk8.lo_max) <= 0.02f &&
              fabsf(bgen.hi_min - bk8.hi_min) <= 0.02f && fabsf(bgen.hi_max - bk8.hi_max) <= 0.02f &&
              fabsf(bgen.lo_min - -1.17f) <= 0.03f && fabsf(bgen.hi_max - 11.64f) <= 0.03f,
          "General row 130 from sa1w_world_super_lifted: feet / top within 0.02 of kind 8's (plan: -1.17..-0.40 / "
          "11.04..11.64)");
    CHECK(braw.pairs > 30 && fabsf((bgen.lo_min - braw.lo_min) - 1.0f) <= 0.03f &&
              fabsf((bgen.hi_max - braw.hi_max) - 1.0f) <= 0.03f,
          "B_CHAOS7's own 130 queued raw in a General world sits %.3f / %.3f lower (the lift 1.0)",
          (double)(bgen.lo_min - braw.lo_min), (double)(bgen.hi_max - braw.hi_max));
    /* the revert cancels (the General form's emote of a Super row) */
    st = sa1_character_order(ctx, gen, SA1_ORDER_NORMAL);
    run(ctx, gen, 2);
    xstate(ctx, gen, &x);
    CHECK(st == SA1_OK && x.emote_state == SA1_EMOTE_STATE_NONE && !(x.equipment & 0x8000u),
          "the revert (SA1_ORDER_NORMAL) cancelled the General form's 130 (state %u, equipment %04X)",
          (unsigned)x.emote_state, (unsigned)x.equipment);
    st = emote_row(ctx, gen, 130, SA1_EMOTE_PLAY_LOOP, 0);
    CHECK(st == SA1_ERR_INVALID_ARGUMENT, "after the revert 130 is not offered (%s: %s)", sa1_status_string(st),
          sa1_last_error(ctx));
    sa1_character_destroy(ctx, k8);
    sa1_character_destroy(ctx, gen);
    sa1_character_destroy(ctx, raw);
}

/* ---- E10 amy ---------------------------------------------------------------------------------------------------------------- */
/* the most body triangles over `pairs` pairs (stops early when the emote ends and `until_end`) */
static uint32_t max_tris(sa1_context *ctx, sa1_character_id id, int pairs, int until_end)
{
    uint32_t m = 0;
    int p;
    for (p = 0; p < pairs; p++) {
        body_t b;
        sa1_state_ex x;
        tick(ctx, id, 0, 0, 0);
        body(ctx, id, 1.0f, &b);
        m = b.tris > m ? b.tris : m;
        xstate(ctx, id, &x);
        if (until_end && x.emote_state == SA1_EMOTE_STATE_NONE) {
            break;
        }
    }
    return m;
}

static uint32_t tris_now(sa1_context *ctx, sa1_character_id id)
{
    body_t b;
    body(ctx, id, 1.0f, &b);
    return b.tris;
}

static void t_amy(sa1_context *ctx)
{
    sa1_character_id id = mk(ctx, SA1_CHAR_AMY, 0.5f, 0);
    uint32_t t0, t_play, t_end, t_np, t_cancel_play, t_cancel_end;
    sa1_state_ex x;
    printf("== E10 amy: an attack row shows the hammer (+66 triangles); its end, a cancel and NO_PROPS do not\n");
    if (!id || run(ctx, id, 8) != 0) {
        CHECK(0, "world");
        return;
    }
    t0 = tris_now(ctx, id);
    emote_row(ctx, id, 81, SA1_EMOTE_PLAY_ONCE, 0);
    t_play = max_tris(ctx, id, 200, 1);
    run(ctx, id, 15);
    t_end = tris_now(ctx, id);
    emote_row(ctx, id, 81, SA1_EMOTE_PLAY_ONCE, SA1_EMOTE_NO_PROPS);
    t_np = max_tris(ctx, id, 200, 1);
    run(ctx, id, 15);
    emote_row(ctx, id, 85, SA1_EMOTE_PLAY_LOOP, 0);
    t_cancel_play = max_tris(ctx, id, 10, 0);
    tick(ctx, id, 0, 0.6f, 0);          /* the stick cancels it before the pair */
    xstate(ctx, id, &x);
    run(ctx, id, 30);
    t_cancel_end = tris_now(ctx, id);
    CHECK(t_play == t0 + 66u && t_end == t0, "row 81 (a_attack1): %u -> %u triangles while it plays, %u after its end "
          "(the stand: %u; +66 = the hammer)", (unsigned)t0, (unsigned)t_play, (unsigned)t_end, (unsigned)t0);
    CHECK(t_np == t0, "row 81 with NO_PROPS: %u triangles (no hammer)", (unsigned)t_np);
    CHECK(t_cancel_play == t0 + 66u && x.emote_state == SA1_EMOTE_STATE_NONE && t_cancel_end == t0,
          "row 85 (a_rollat0) loop: %u while it plays; cancelled by the stick, %u after", (unsigned)t_cancel_play,
          (unsigned)t_cancel_end);
    sa1_character_destroy(ctx, id);
}

/* ---- E11 refusals -------------------------------------------------------------------------------------------------------- */
static int refused_nothing(sa1_context *ctx, sa1_character_id id, sa1_status st, sa1_status want)
{
    sa1g_world *w = sa1_character_world(ctx, id);
    sa1em_world_info wi;
    winfo(ctx, id, &wi);
    return st == want && !wi.pending && wi.state == SA1_EMOTE_STATE_NONE && (w == NULL || rd32(w, ewp0(w) + E_LIST40) == 0);
}

static void t_refusals(sa1_context *ctx)
{
    sa1_character_id so = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0), ta = mk(ctx, SA1_CHAR_TAILS, 0.5f, 0);
    sa1_character_id bi = mk(ctx, SA1_CHAR_BIG, 0.5f, 0), pu = mk(ctx, SA1_CHAR_SONIC, 0.5f, MK_PUPPET);
    uint32_t x, n, i, found = 0, src = SA1_EMOTE_EXTRA;
    sa1_status st;
    sa1_emote e;
    printf("== E11 refusals: entries not offered, a puppet, bad arguments - nothing queued\n");
    if (!so || !ta || !bi || !pu || run(ctx, so, 8) != 0 || run(ctx, ta, 8) != 0 || run(ctx, bi, 8) != 0) {
        CHECK(0, "worlds");
        return;
    }
    x = 0;
    st = emote_ex(ctx, so, 1, &src, &x, SA1_EMOTE_PLAY_DEFAULT, 0, -1);
    CHECK(refused_nothing(ctx, so, st, SA1_ERR_INVALID_ARGUMENT), "Sonic extra 0 (he has none): %s \"%s\"",
          sa1_status_string(st), sa1_last_error(ctx));
    x = 9;
    st = emote_ex(ctx, ta, 1, &src, &x, SA1_EMOTE_PLAY_DEFAULT, 0, -1);
    CHECK(refused_nothing(ctx, ta, st, SA1_ERR_INVALID_ARGUMENT), "Tails extra 9 (past his 9 extras): %s \"%s\"",
          sa1_status_string(st), sa1_last_error(ctx));
    st = emote_row(ctx, so, 88, SA1_EMOTE_PLAY_DEFAULT, 0);
    CHECK(refused_nothing(ctx, so, st, SA1_ERR_INVALID_ARGUMENT), "Sonic row 88 (a stage row, STG07): %s \"%s\"",
          sa1_status_string(st), sa1_last_error(ctx));
    st = emote_row(ctx, bi, 77, SA1_EMOTE_PLAY_DEFAULT, 0);
    CHECK(refused_nothing(ctx, bi, st, SA1_ERR_INVALID_ARGUMENT), "Big row 77 (empty in the game's table): %s \"%s\"",
          sa1_status_string(st), sa1_last_error(ctx));
    st = emote_row(ctx, so, 130, SA1_EMOTE_PLAY_DEFAULT, 0);
    CHECK(refused_nothing(ctx, so, st, SA1_ERR_INVALID_ARGUMENT) && strstr(sa1_last_error(ctx), "ss_wait0") != NULL,
          "Sonic row 130 in a plain world (Super-only): %s \"%s\"", sa1_status_string(st), sa1_last_error(ctx));
    n = sa1_emote_count(ctx, SA1_CHAR_AMY, 0);
    for (i = 0; i < n; i++) {
        sa1_emote_info info;
        memset(&info, 0, sizeof info);
        info.struct_size = sizeof info;
        if (sa1_emote_get(ctx, SA1_CHAR_AMY, 0, i, &info) == SA1_OK && strcmp(info.internal_name, "ad_dwalk") == 0) {
            found++;
        }
    }
    CHECK(n > 0 && found == 0, "Amy's ad_dwalk (the barrel's own motion: crashed the research probe) is not in her list "
          "(%u entries)", (unsigned)n);
    st = emote_row(ctx, pu, 3, SA1_EMOTE_PLAY_DEFAULT, 0);
    CHECK(st == SA1_ERR_UNSUPPORTED, "a puppet: %s \"%s\"", sa1_status_string(st), sa1_last_error(ctx));
    st = emote_row(ctx, (sa1_character_id)0x7FFF0007, 3, SA1_EMOTE_PLAY_DEFAULT, 0);
    CHECK(st == SA1_ERR_NOT_FOUND, "no such character: %s", sa1_status_string(st));
    /* syntax */
    memset(&e, 0, sizeof e);
    e.struct_size = sizeof e;
    e.link = -1;
    e.count = 0;
    st = sa1_character_emote(ctx, so, &e);
    CHECK(refused_nothing(ctx, so, st, SA1_ERR_INVALID_ARGUMENT), "count 0: %s", sa1_status_string(st));
    e.count = 2;
    e.items[0].source = e.items[1].source = SA1_EMOTE_ROW;
    e.items[0].index = 26;
    e.items[0].play = SA1_EMOTE_PLAY_LOOP;
    e.items[1].index = 3;
    st = sa1_character_emote(ctx, so, &e);
    CHECK(refused_nothing(ctx, so, st, SA1_ERR_INVALID_ARGUMENT), "a loop that is not the last item: %s \"%s\"",
          sa1_status_string(st), sa1_last_error(ctx));
    e.count = 1;
    e.items[0].play = SA1_EMOTE_PLAY_DEFAULT;
    e.items[0].speed = 100.0f;
    st = sa1_character_emote(ctx, so, &e);
    CHECK(refused_nothing(ctx, so, st, SA1_ERR_INVALID_ARGUMENT), "speed 100: %s", sa1_status_string(st));
    e.items[0].speed = 0.0f;
    e.flags = 0x100u;
    st = sa1_character_emote(ctx, so, &e);
    CHECK(refused_nothing(ctx, so, st, SA1_ERR_INVALID_ARGUMENT), "unknown flags: %s", sa1_status_string(st));
    e.flags = 0;
    e.struct_size = 8;
    st = sa1_character_emote(ctx, so, &e);
    CHECK(refused_nothing(ctx, so, st, SA1_ERR_INVALID_ARGUMENT), "struct_size 8: %s", sa1_status_string(st));
    st = sa1_character_emote_stop(ctx, so, 7);
    CHECK(st == SA1_ERR_INVALID_ARGUMENT, "emote_stop how 7: %s", sa1_status_string(st));
    /* the plain words of the gameplay refusals */
    tick(ctx, so, 0, 1.0f, 0);
    tick(ctx, so, 0, 1.0f, 0);
    g_log_error = g_log_warn = g_log_other = 0;
    g_logcap = 1;
    st = emote_row(ctx, so, 3, SA1_EMOTE_PLAY_DEFAULT, 0);
    g_logcap = 0;
    CHECK(refused_nothing(ctx, so, st, SA1_ERR_UNSUPPORTED) && strcmp(sa1_last_error(ctx), "moving") == 0,
          "running: %s \"%s\"", sa1_status_string(st), sa1_last_error(ctx));
    /* round 0.9.5 (board095_perf.md 4, L1): a refusal of the game's state is logged at DEBUG (the host's INFO level drops
       it); sa1_last_error keeps the words */
    CHECK(g_log_error == 0 && g_log_warn == 0, "L1: no SA1_LOG_ERROR / WARN line for the UNSUPPORTED refusal (%u error, %u warn; "
          "0.9.4f: one \"libsa1 error: moving\")", (unsigned)g_log_error, (unsigned)g_log_warn);
    run(ctx, so, 40);
    tick(ctx, so, 0, 0, SA1_BUTTON_JUMP);
    g_log_error = g_log_warn = g_log_other = 0;
    g_logcap = 1;
    st = emote_row(ctx, so, 3, SA1_EMOTE_PLAY_DEFAULT, 0);
    g_logcap = 0;
    CHECK(refused_nothing(ctx, so, st, SA1_ERR_UNSUPPORTED) && strcmp(sa1_last_error(ctx), "in the air") == 0,
          "jumping: %s \"%s\"", sa1_status_string(st), sa1_last_error(ctx));
    CHECK(g_log_error == 0 && g_log_warn == 0, "L1: no SA1_LOG_ERROR / WARN line for \"in the air\" (%u error, %u warn)",
          (unsigned)g_log_error, (unsigned)g_log_warn);
    /* an entry not offered stays an ERROR (a host mismatch, not a refusal) */
    g_log_error = g_log_warn = g_log_other = 0;
    g_logcap = 1;
    st = emote_row(ctx, so, 130, SA1_EMOTE_PLAY_DEFAULT, 0);
    g_logcap = 0;
    CHECK(st == SA1_ERR_INVALID_ARGUMENT && g_log_error == 1 && strstr(sa1_last_error(ctx), "is not available for") != NULL,
          "L1: an entry not offered (row 130 for Sonic): %s, %u SA1_LOG_ERROR line (\"%s\")", sa1_status_string(st),
          (unsigned)g_log_error, sa1_last_error(ctx));
    run(ctx, so, 40);
    {
        sa1_damage d;
        memset(&d, 0, sizeof d);
        d.struct_size = sizeof d;
        sa1_character_damage(ctx, so, &d);
        run(ctx, so, 2);
        st = emote_row(ctx, so, 3, SA1_EMOTE_PLAY_DEFAULT, 0);
        CHECK(refused_nothing(ctx, so, st, SA1_ERR_UNSUPPORTED) && strcmp(sa1_last_error(ctx), "hurt") == 0,
              "hurt: %s \"%s\"", sa1_status_string(st), sa1_last_error(ctx));
    }
    sa1_character_destroy(ctx, so);
    sa1_character_destroy(ctx, ta);
    sa1_character_destroy(ctx, bi);
    sa1_character_destroy(ctx, pu);
}

/* ---- E12 list --------------------------------------------------------------------------------------------------------------- */
typedef struct tsv_e {
    char name[64], label[96];
    uint32_t frames;
    uint32_t motion;            /* round 1.0.0-beta2: motion_addr (et_catalogue's dup_of) */
} tsv_e;

/* the offered entries of a (kind, form) list from the research TSVs, in list order; -1: the file is missing */
static int tsv_list(int32_t kind, uint32_t form, tsv_e *out, int max)
{
    static const char *files[9] = { "sonic", "eggman", "tails", "knuckles", "tikal", "amy", "gamma", "big", "supersonic" };
    char path[1024], line[8192], *cell[40];
    const char *f = (kind == SA1_CHAR_SONIC && form == SA1_EMOTE_FORM_SUPER) ? "supersonic" : files[kind];
    int n = 0, pass, hdr_n = 0, c_act = -1, c_name = -1, c_label = -1, c_wheel = -1, c_frames = -1, c_col = -1, c;
    int c_motion = -1;
    FILE *fp;
    char hdr[40][32];
    snprintf(path, sizeof path, "%s/emote_actions_%s.tsv", g_tsv, f);
    for (pass = 0; pass < 2; pass++) {
        if ((fp = fopen(path, "rb")) == NULL) {
            return -1;
        }
        hdr_n = 0;
        while (fgets(line, sizeof line, fp)) {
            int nc = 0;
            char *p = line;
            size_t L = strlen(line);
            while (L && (line[L - 1] == '\n' || line[L - 1] == '\r')) {
                line[--L] = 0;
            }
            if (line[0] == '#' || line[0] == 0) {
                continue;
            }
            cell[nc++] = p;
            while ((p = strchr(p, '\t')) != NULL && nc < 40) {
                *p++ = 0;
                cell[nc++] = p;
            }
            if (hdr_n == 0) {
                for (c = 0; c < nc; c++) {
                    snprintf(hdr[c], sizeof hdr[c], "%s", cell[c]);
                    c_act = !strcmp(cell[c], "action") ? c : c_act;
                    c_name = !strcmp(cell[c], "internal_name") ? c : c_name;
                    c_label = !strcmp(cell[c], "label") ? c : c_label;
                    c_wheel = !strcmp(cell[c], "wheel") ? c : c_wheel;
                    c_frames = !strcmp(cell[c], "frames") ? c : c_frames;
                    c_motion = !strcmp(cell[c], "motion_addr") ? c : c_motion;
                    if (kind == SA1_CHAR_SUPER_SONIC && !strcmp(cell[c], "kind8")) {
                        c_col = c;
                    }
                    if (kind == SA1_CHAR_SONIC && form == SA1_EMOTE_FORM_SUPER && !strcmp(cell[c], "general")) {
                        c_col = c;
                    }
                }
                hdr_n = nc;
                continue;
            }
            if (c_col >= 0) {
                if (pass == 1 || c_col >= nc || !strncmp(cell[c_col], "no", 2)) {
                    continue;
                }
            } else {
                int extra = !strcmp(cell[c_act], "-");
                if (c_wheel >= nc || strcmp(cell[c_wheel], "yes") || extra != pass) {
                    continue;
                }
            }
            if (n < max) {
                snprintf(out[n].name, sizeof out[n].name, "%s", cell[c_name]);
                snprintf(out[n].label, sizeof out[n].label, "%s", c_label >= 0 && c_label < nc ? cell[c_label] : "");
                out[n].frames = (uint32_t)strtoul(cell[c_frames], NULL, 10);
                out[n].motion = c_motion >= 0 && c_motion < nc ? (uint32_t)strtoul(cell[c_motion], NULL, 16) : 0u;
            }
            n++;
        }
        fclose(fp);
    }
    (void)hdr;
    return n;
}

/* the drawn (object, motion) of an entry in a world of its kind (the lane's own choice; review R.9) */
static void drawn_of(sa1g_world *w, int32_t kind, const sa1_emote_info *in, uint32_t *obj, uint32_t *mot)
{
    const sa1_char_desc *d = sa1_manifest_char(kind);
    *obj = *mot = 0;
    if (in->source == SA1_EMOTE_EXTRA) {
        const sa1em_entry *ce = sa1em_find(sa1em_list_of(kind, SA1_EMOTE_FORM_NORMAL), SA1_EMOTE_EXTRA, in->index, NULL);
        *obj = d != NULL ? d->main_object : 0u;
        *mot = ce != NULL ? ce->motion : 0u;
    } else {
        uint32_t plact = rd32(w, pwp0(w) + P_PLACT), act = rdx32(w, plact + 16u * in->index), i;
        *obj = rdx32(w, act);
        *mot = rdx32(w, act + 4u);
        if (kind == SA1_CHAR_SUPER_SONIC && in->index < 130u && d != NULL) {
            for (i = 0; i < d->num_subst; i++) {
                if ((d->subst[i][0] & 0x1FFFFFFFu) == (*obj & 0x1FFFFFFFu)) {
                    *obj = d->subst[i][1];
                }
            }
        }
    }
    *obj &= 0x1FFFFFFFu;
    *mot &= 0x1FFFFFFFu;
}

static void t_list(sa1_context *ctx)
{
    size_t li;
    sa1_context *c2 = NULL;
    sa1_host h;
    printf("== E12 list: the catalogue without a world equals the TSVs (names; every label \"\": C5); frames; dup_of by the drawn object and motion\n");
    sa1_host_defaults(&h);
    h.log = log_cb;
    if (sa1_init(&h, &c2) == SA1_OK) {
        sa1_emote_info info;
        memset(&info, 0, sizeof info);
        info.struct_size = sizeof info;
        CHECK(sa1_emote_count(c2, SA1_CHAR_SONIC, 0) == 0 && sa1_emote_get(c2, SA1_CHAR_SONIC, 0, 0, &info) ==
              SA1_ERR_NOT_LOADED, "a context without a disc: count 0, get SA1_ERR_NOT_LOADED");
        sa1_shutdown(c2);
    }
    for (li = 0; li < sizeof k_cat / sizeof k_cat[0]; li++) {
        const cat_list *L = &k_cat[li];
        static tsv_e T[256];
        int nt = tsv_list(L->kind, L->form, T, 256);
        uint32_t n = base_count(ctx, L->kind, L->form), i, j, name_bad = 0, frames_bad = 0, dup_bad = 0, extras = 0;
        uint32_t (*dk)[2] = (uint32_t(*)[2])calloc(n ? n : 1u, sizeof *dk);
        sa1_character_id id = mk(ctx, L->kind, 0.5f, L->how);
        sa1g_world *w;
        const char *nm = L->how & MK_GENERAL ? "General Super Sonic" : k_kinds[L->kind];
        char first[200] = "";
        if (!id || run(ctx, id, 4) != 0 || dk == NULL) {
            CHECK(0, "%s: world", nm);
            free(dk);
            continue;
        }
        w = sa1_character_world(ctx, id);
        for (i = 0; i < n; i++) {
            sa1_emote_info info;
            sa1_action_info ai;
            memset(&info, 0, sizeof info);
            info.struct_size = sizeof info;
            sa1_emote_get(ctx, L->kind, L->form, i, &info);
            /* round 1.0.0-beta2 (C5): the TSVs' labels are not shipped: every label is "" */
            if (nt < 0 || (int)i >= nt || strcmp(info.internal_name, T[i].name) || info.label == NULL || info.label[0] != 0) {
                name_bad++;
                if (!first[0]) {
                    snprintf(first, sizeof first, "entry %u %s / %s vs TSV %s / %s", (unsigned)i, info.internal_name,
                             info.label, (nt >= 0 && (int)i < nt) ? T[i].name : "-",
                             (nt >= 0 && (int)i < nt) ? T[i].label : "-");
                }
            }
            drawn_of(w, L->kind, &info, &dk[i][0], &dk[i][1]);
            if (info.source == SA1_EMOTE_EXTRA) {
                uint32_t nb = rdx32(w, dk[i][1] + 4u);
                extras++;
                if (nb != info.frames || !(info.flags & SA1_EMOTE_F_EXTRA)) {
                    frames_bad++;
                    if (!first[0]) {
                        snprintf(first, sizeof first, "extra %u %s: table %u, nbFrame on the disc %u", (unsigned)i,
                                 info.internal_name, (unsigned)info.frames, (unsigned)nb);
                    }
                }
            } else {
                memset(&ai, 0, sizeof ai);
                ai.struct_size = sizeof ai;
                sa1_action_info_get(ctx, L->kind, info.index, &ai);
                if (info.frames != ai.num_frames || (nt >= 0 && (int)i < nt && info.frames != T[i].frames)) {
                    frames_bad++;
                    if (!first[0]) {
                        snprintf(first, sizeof first, "row %u %s: frames %u, action info %u, TSV %u",
                                 (unsigned)info.index, info.internal_name, (unsigned)info.frames,
                                 (unsigned)ai.num_frames, (nt >= 0 && (int)i < nt) ? (unsigned)T[i].frames : 0u);
                    }
                }
            }
        }
        for (i = 0; i < n; i++) {
            sa1_emote_info info;
            int32_t want = -1;
            memset(&info, 0, sizeof info);
            info.struct_size = sizeof info;
            sa1_emote_get(ctx, L->kind, L->form, i, &info);
            for (j = 0; j < i && want < 0; j++) {
                if (dk[j][0] == dk[i][0] && dk[j][1] == dk[i][1] && dk[i][0] != 0) {
                    want = (int32_t)j;
                }
            }
            if (info.dup_of != want) {
                dup_bad++;
                if (!first[0]) {
                    snprintf(first, sizeof first, "entry %u %s (row %u): dup_of %d, by the drawn object and motion %d",
                             (unsigned)i, info.internal_name, (unsigned)info.index, (int)info.dup_of, (int)want);
                }
            }
        }
        CHECK(nt == (int)n && n == L->want && name_bad == 0 && frames_bad == 0 && dup_bad == 0,
              "%s: %u entries (%u extras; TSVs %d): %u name / label, %u frame, %u dup_of mismatches%s%s", nm, (unsigned)n,
              (unsigned)extras, nt, (unsigned)name_bad, (unsigned)frames_bad, (unsigned)dup_bad, first[0] ? "; first: " : "",
              first);
        if (L->kind == SA1_CHAR_KNUCKLES) {
            uint32_t p39 = 0, p54 = 0;
            const sa1em_list *kl = sa1em_list_of(SA1_CHAR_KNUCKLES, 0);
            const sa1em_entry *e39 = sa1em_find(kl, SA1_EMOTE_ROW, 39, &p39), *e54 = sa1em_find(kl, SA1_EMOTE_ROW, 54, &p54);
            CHECK(e39 != NULL && e54 != NULL && !strcmp(e39->name, "k_kimepose0") && !strcmp(e54->name, "k_panch0") &&
                      e54->dup_of != (int16_t)p39 && (dk[p39][0] != dk[p54][0] || dk[p39][1] != dk[p54][1]),
                  "Knuckles row 39 is k_kimepose0, his level clear pose (round 0.9.9a: the SA Tools labels call it k_panch0), row 54 k_panch0: different motions");
        }
        free(dk);
        sa1_character_destroy(ctx, id);
    }
}

/* ---- E13 with_faces ------------------------------------------------------------------------------------------------------- */
#if EMOTE_TEST_FACES
static void face_block(sa1g_world *w, uint32_t out[4])
{
    uint32_t e = ewp0(w), k;
    for (k = 0; k < 4; k++) {
        out[k] = e ? rd32(w, e + E_FACE + 4u * k) : 0u;
    }
}
#endif

static void t_with_faces(sa1_context *ctx)
{
#if EMOTE_TEST_FACES
    sa1_character_id ia = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0), ib = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0);
    sa1_face_entry fe[2];
    sa1_status s1, s2, s3;
    int p, diff = -1, emoting = 0, faced = 0;
    printf("== E13 with_faces: an emote and a face sequence at once: both play, the face block's timeline is unchanged\n");
    if (!ia || !ib || run(ctx, ia, 8) != 0 || run(ctx, ib, 8) != 0) {
        CHECK(0, "worlds");
        return;
    }
    memset(fe, 0, sizeof fe);
    fe[0].anim = 2;     /* 'C' */
    fe[0].enter = 6;
    fe[0].hold = 40;
    fe[1].anim = 7;     /* 'H' */
    fe[1].hold = 30;
    s1 = sa1_character_face_sequence(ctx, ia, fe, 2, 0);
    s2 = sa1_character_face_sequence(ctx, ib, fe, 2, 0);
    s3 = emote_row(ctx, ib, 81, SA1_EMOTE_PLAY_DEFAULT, 0);
    for (p = 0; p < 90; p++) {
        uint32_t fa[4], fb[4];
        sa1_state_ex xb;
        tick(ctx, ia, 0, 0, 0);
        tick(ctx, ib, 0, 0, 0);
        face_block(sa1_character_world(ctx, ia), fa);
        face_block(sa1_character_world(ctx, ib), fb);
        if (diff < 0 && memcmp(fa, fb, sizeof fa) != 0) {
            diff = p;
        }
        xstate(ctx, ib, &xb);
        emoting += xb.emote_state != SA1_EMOTE_STATE_NONE;
        faced += xb.face_activity != 0u;
    }
    CHECK(s1 == SA1_OK && s2 == SA1_OK && s3 == SA1_OK && diff < 0 && emoting == 90 && faced > 30,
          "face sequence %s / %s, emote %s: the face block equal in all 90 pairs (first difference %d); emoting %d, face "
          "activity %d pairs", sa1_status_string(s1), sa1_status_string(s2), sa1_status_string(s3), diff, emoting, faced);
    sa1_character_destroy(ctx, ia);
    sa1_character_destroy(ctx, ib);
#else
    (void)ctx;
    printf("== E13 with_faces: not run: faces not landed (this snapshot's libsa1.a has no sa1_character_face_sequence)\n");
    NOTE("E13 not run: faces not landed");
#endif
}

/* ---- E14 memcheck ----------------------------------------------------------------------------------------------------------- */
/* plays until the emote is over (bounded); 1 when it ended */
static int until_none(sa1_context *ctx, sa1_character_id id, int max)
{
    int p;
    for (p = 0; p < max; p++) {
        sa1_state_ex x;
        tick(ctx, id, 0, 0, 0);
        xstate(ctx, id, &x);
        if (x.emote_state == SA1_EMOTE_STATE_NONE) {
            return 1;
        }
    }
    return 0;
}

/* one of the memcheck cases on world B (A gets the same input, no emote); k = the case number */
static void mem_case(sa1_context *ctx, sa1_character_id ia, sa1_character_id ib, int32_t kind, uint32_t k)
{
    uint32_t src[2] = { SA1_EMOTE_ROW, SA1_EMOTE_ROW }, idx[2];
    int p;
    uint32_t c = kind == SA1_CHAR_SONIC ? k % 7u : kind == SA1_CHAR_TAILS ? (k % 2u ? 9u : 7u) : (k % 2u ? 8u : 10u);
    switch (c) {
    case 0:     /* a once row with the trailing stand, to its end */
        emote_row(ctx, ib, 3, SA1_EMOTE_PLAY_ONCE, 0);
        break;
    case 1:     /* 82 (body) then 83 (curled body): two groups */
        idx[0] = 82;
        idx[1] = 83;
        emote_ex(ctx, ib, 2, src, idx, SA1_EMOTE_PLAY_ONCE, 0, 8);
        break;
    case 2:     /* two items of one object with link 0: two groups */
        idx[0] = 3;
        idx[1] = 5;
        emote_ex(ctx, ib, 2, src, idx, SA1_EMOTE_PLAY_ONCE, 0, 0);
        break;
    case 3:     /* a loop stopped with a blend */
        emote_row(ctx, ib, 81, SA1_EMOTE_PLAY_LOOP, 0);
        run(ctx, ia, 7);
        run(ctx, ib, 7);
        sa1_character_emote_stop(ctx, ib, SA1_EMOTE_STOP_BLEND);
        break;
    case 4:     /* a loop stopped at once */
        emote_row(ctx, ib, 26, SA1_EMOTE_PLAY_LOOP, 0);
        run(ctx, ia, 5);
        run(ctx, ib, 5);
        sa1_character_emote_stop(ctx, ib, SA1_EMOTE_STOP_NOW);
        break;
    case 5:     /* a start that replaces a running emote, then the stick cancels */
        emote_row(ctx, ib, 26, SA1_EMOTE_PLAY_LOOP, 0);
        run(ctx, ia, 3);
        run(ctx, ib, 3);
        idx[0] = 82;
        idx[1] = 83;
        emote_ex(ctx, ib, 2, src, idx, SA1_EMOTE_PLAY_LOOP, 0, 8);
        run(ctx, ia, 2);
        run(ctx, ib, 2);
        tick(ctx, ia, 0, 0.5f, 0);
        tick(ctx, ib, 0, 0.5f, 0);
        break;
    case 6:     /* CHAIN in one object (Sonic 1 > 2, a loop), then a blended stop */
        emote_row(ctx, ib, 1, SA1_EMOTE_PLAY_ONCE, SA1_EMOTE_CHAIN);
        run(ctx, ia, 45);
        run(ctx, ib, 45);
        sa1_character_emote_stop(ctx, ib, SA1_EMOTE_STOP_BLEND);
        break;
    case 10:    /* Knuckles: 33 (body) then 34 (curled body), link 8: two groups (the probe's fault) */
        idx[0] = 33;
        idx[1] = 34;
        emote_ex(ctx, ib, 2, src, idx, SA1_EMOTE_PLAY_ONCE, 0, 8);
        break;
    case 7:     /* Tails: m_atack_1 (the flight model) with the trailing stand (another object: two groups) */
        emote_row(ctx, ib, 43, SA1_EMOTE_PLAY_ONCE, 0);
        break;
    case 8:     /* Knuckles: CHAIN across objects 18 (flight model) > 19 (body, loop), then a blended stop */
        emote_row(ctx, ib, 18, SA1_EMOTE_PLAY_DEFAULT, SA1_EMOTE_CHAIN);
        run(ctx, ia, 30);
        run(ctx, ib, 30);
        sa1_character_emote_stop(ctx, ib, SA1_EMOTE_STOP_BLEND);
        break;
    default:    /* Tails: m_flyup (flight model) loop, a blended stop: the stand at its wrap */
        emote_row(ctx, ib, 37, SA1_EMOTE_PLAY_LOOP, 0);
        run(ctx, ia, 9);
        run(ctx, ib, 9);
        sa1_character_emote_stop(ctx, ib, SA1_EMOTE_STOP_BLEND);
        break;
    }
    for (p = 0; p < 200; p++) {
        sa1_state_ex x;
        tick(ctx, ia, 0, 0, 0);
        tick(ctx, ib, 0, 0, 0);
        xstate(ctx, ib, &x);
        if (x.emote_state == SA1_EMOTE_STATE_NONE) {
            break;
        }
    }
    run(ctx, ia, 2);
    run(ctx, ib, 2);
}

static void t_memcheck(sa1_context *ctx)
{
    static const int32_t kinds[3] = { SA1_CHAR_SONIC, SA1_CHAR_TAILS, SA1_CHAR_KNUCKLES };
    static const uint32_t runs[3] = { 140, 30, 30 };
    ga_stats g0, g1;
    int guard = ga_enabled();
    uint32_t total = 0, ki;
    printf("== E14 memcheck: 200 emotes started / cancelled / ended (unblended transitions included): the game heap and "
           "the host heap come back (%s)\n", guard ? "SA1_GUARD_ALLOC" : "the CRT heap: run with SA1_GUARD_ALLOC=1");
    /* the context's own lazily made state (each kind's world image, caches) is made by a first world of each kind, which
       lives until sa1_shutdown: made here, before the count */
    for (ki = 0; ki < 3; ki++) {
        sa1_character_id iw = mk(ctx, kinds[ki], 0.5f, 0);
        run(ctx, iw, 2);
        sa1_character_destroy(ctx, iw);
    }
    ga_stats_get(&g0);
    for (ki = 0; ki < 3; ki++) {
        sa1_character_id ia = mk(ctx, kinds[ki], 0.5f, 0), ib = mk(ctx, kinds[ki], 0.5f, 0);
        sa1g_world *wa, *wb;
        uint32_t a0, b0, a1, b1, k, groups;
        sa1em_world_info wi;
        if (!ia || !ib || run(ctx, ia, 30) != 0 || run(ctx, ib, 30) != 0) {
            CHECK(0, "%s: worlds", k_kinds[kinds[ki]]);
            continue;
        }
        wa = sa1_character_world(ctx, ia);
        wb = sa1_character_world(ctx, ib);
        a0 = heap_total(wa);
        b0 = heap_total(wb);
        for (k = 0; k < runs[ki]; k++) {
            mem_case(ctx, ia, ib, kinds[ki], k);
        }
        run(ctx, ia, 30);
        run(ctx, ib, 30);
        a1 = heap_total(wa);
        b1 = heap_total(wb);
        winfo(ctx, ib, &wi);
        groups = wi.groups;
        total += wi.starts;
        CHECK(b1 - b0 == a1 - a0 && wi.state == SA1_EMOTE_STATE_NONE && rd32(wb, ewp0(wb) + E_BUF44) == 0,
              "%s: %u emotes (%u groups queued, %u entries, %u ends, %u input / %u state cancels, %u stops): the game "
              "heap's free total %u -> %u (the no-emote world: %u -> %u); the blend source freed", k_kinds[kinds[ki]],
              (unsigned)wi.starts, (unsigned)groups, (unsigned)wi.entries, (unsigned)wi.ends, (unsigned)wi.cancels_input,
              (unsigned)wi.cancels_state, (unsigned)wi.stops, (unsigned)b0, (unsigned)b1, (unsigned)a0, (unsigned)a1);
        sa1_character_destroy(ctx, ia);
        sa1_character_destroy(ctx, ib);
    }
    ga_stats_get(&g1);
    CHECK(total >= 200u, "%u emotes started in all", (unsigned)total);
    if (guard) {
        CHECK(g1.live == g0.live && ga_check() == 0, "host heap (guard allocator): %llu live blocks before, %llu after the "
              "worlds were destroyed; canaries intact", (unsigned long long)g0.live, (unsigned long long)g1.live);
    } else {
        NOTE("host heap not checked (no SA1_GUARD_ALLOC)");
    }
}

/* ---- E15 threads ----------------------------------------------------------------------------------------------------------- */
static uint32_t arena_hash(const sa1g_world *w, int masked)
{
    uint32_t h = 2166136261u, i, v, k;
    for (i = 0; i < SA1G_ARENA_SIZE; i += 4u) {
        memcpy(&v, w->ram + i, 4);
        if (masked && v != 0 && ((v >> 24) & 31u) == SA1G_SEG_EXT) {
            v = 0;
        }
        for (k = 0; k < 4u; k++) {
            h = (h ^ ((v >> (8u * k)) & 0xFFu)) * 16777619u;
        }
    }
    return h;
}

/* a fixed emote scenario on a Sonic world: 600 pairs of emotes, cancels, stops and runs; the arena hash */
static uint32_t det_scenario(sa1_context *ctx, uint32_t *masked)
{
    sa1_character_id id = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0);
    uint32_t p, h;
    if (!id) {
        return 0;
    }
    for (p = 0; p < 600; p++) {
        float sy = (p >= 200 && p < 230) ? 0.8f : 0.0f;
        uint32_t src[2] = { SA1_EMOTE_ROW, SA1_EMOTE_ROW }, idx[2] = { 82, 83 };
        if (p == 10 || p == 300) {
            emote_row(ctx, id, 26, SA1_EMOTE_PLAY_LOOP, 0);
        }
        if (p == 90) {
            sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_BLEND);
        }
        if (p == 150) {
            emote_ex(ctx, id, 2, src, idx, SA1_EMOTE_PLAY_ONCE, SA1_EMOTE_CHAIN, 8);
        }
        if (p == 260 || p == 420) {
            emote_row(ctx, id, 3, SA1_EMOTE_PLAY_ONCE, SA1_EMOTE_CHAIN);
        }
        if (p == 500) {
            emote_row(ctx, id, 81, SA1_EMOTE_PLAY_LOOP, 0);
        }
        if (tick(ctx, id, 0, sy, p == 350 ? SA1_BUTTON_JUMP : 0u) != 0) {
            break;
        }
    }
    h = arena_hash(sa1_character_world(ctx, id), 0);
    if (masked) {
        *masked = arena_hash(sa1_character_world(ctx, id), 1);
    }
    sa1_character_destroy(ctx, id);
    return h;
}

typedef struct det_job {
    uint32_t hash, masked;
    int ok;
} det_job;

static int new_ctx(sa1_context **out)
{
    sa1_host h;
    sa1_coords co;
    sa1_load_options lo;
    sa1_context *c = NULL;
    sa1_host_defaults(&h);
    h.log = log_cb;
    h.log_level = SA1_LOG_WARN;
    if (sa1_init(&h, &c) != SA1_OK) {
        return -1;
    }
    memset(&co, 0, sizeof co);
    co.struct_size = sizeof co;
    sa1_coords_preset(SA1_COORDS_PRESET_NATIVE, &co);
    sa1_set_coords(c, &co);
    memset(&lo, 0, sizeof lo);
    lo.struct_size = sizeof lo;
    lo.characters = (1u << SA1_CHAR_SONIC) | (1u << SA1_CHAR_TAILS) | (1u << SA1_CHAR_KNUCKLES) | (1u << SA1_CHAR_AMY) |
                    (1u << SA1_CHAR_GAMMA) | (1u << SA1_CHAR_BIG) | (1u << SA1_CHAR_SUPER_SONIC);
    lo.flags = SA1_LOAD_DEFAULT | SA1_LOAD_SUPER_FORMS;     /* as the main context: the same world image */
    if (SA1_FAILED(sa1_load_disc(c, g_gdi, &lo)) || scene(c) != 0) {
        sa1_shutdown(c);
        return -1;
    }
    *out = c;
    return 0;
}

#if defined(_WIN32)
static DWORD WINAPI det_thread(LPVOID arg)
#else
static void *det_thread(void *arg)
#endif
{
    det_job *j = (det_job *)arg;
    sa1_context *c = NULL;
    if (new_ctx(&c) == 0) {
        j->hash = det_scenario(c, &j->masked);
        j->ok = j->hash != 0;
        sa1_shutdown(c);
    }
#if defined(_WIN32)
    return 0;
#else
    return NULL;
#endif
}

static void t_threads(sa1_context *ctx)
{
    det_job j[2];
    uint32_t main_masked = 0, main_hash;
    int i;
#if defined(_WIN32)
    HANDLE th[2];
#else
    pthread_t th[2];
#endif
    printf("== E15 threads: the same emote scenario on the main thread and in two worlds on two threads (x86 = x64: "
           "build_emote.py compares the DETERMINISM lines)\n");
    main_hash = det_scenario(ctx, &main_masked);
    printf("DETERMINISM %08X\n", (unsigned)main_hash);
    printf("DETERMINISM_MASKED %08X\n", (unsigned)main_masked);
    memset(j, 0, sizeof j);
    for (i = 0; i < 2; i++) {
#if defined(_WIN32)
        th[i] = CreateThread(NULL, 0, det_thread, &j[i], 0, NULL);
#else
        pthread_create(&th[i], NULL, det_thread, &j[i]);
#endif
    }
    for (i = 0; i < 2; i++) {
#if defined(_WIN32)
        WaitForSingleObject(th[i], INFINITE);
        CloseHandle(th[i]);
#else
        pthread_join(th[i], NULL);
#endif
    }
    CHECK(main_hash != 0 && j[0].ok && j[1].ok && j[0].hash == j[1].hash && j[0].hash == main_hash,
          "arena hash: main %08X, thread 1 %08X, thread 2 %08X (identical)", (unsigned)main_hash, (unsigned)j[0].hash,
          (unsigned)j[1].hash);
}

/* ---- E16 no_call ------------------------------------------------------------------------------------------------------------ */
static void t_no_call(sa1_context *ctx)
{
    sa1_character_id ia = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0), ib = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0);
    sa1g_world *wa, *wb;
    sa1_state_ex x;
    sa1_emote_info info;
    uint32_t p, ha, hb;
    sa1_status st;
    printf("== E16 no_call: a world without an emote call has no hooks and runs exactly as before\n");
    if (!ia || !ib) {
        CHECK(0, "worlds");
        return;
    }
    memset(&info, 0, sizeof info);
    info.struct_size = sizeof info;
    sa1_emote_count(ctx, SA1_CHAR_SONIC, 0);
    sa1_emote_get(ctx, SA1_CHAR_SONIC, 0, 3, &info);
    st = sa1_character_emote_stop(ctx, ib, SA1_EMOTE_STOP_NOW);  /* a stop never installs the lane */
    for (p = 0; p < 300; p++) {
        float sy = (p >= 100 && p < 140) ? 1.0f : 0.0f;
        uint32_t b = p == 200 ? SA1_BUTTON_JUMP : 0u;
        tick(ctx, ia, 0, sy, b);
        tick(ctx, ib, 0, sy, b);
        if (p == 250) {
            sa1_character_emote_stop(ctx, ib, SA1_EMOTE_STOP_BLEND);
        }
    }
    wa = sa1_character_world(ctx, ia);
    wb = sa1_character_world(ctx, ib);
    xstate(ctx, ib, &x);
    ha = arena_hash(wa, 0);
    hb = arena_hash(wb, 0);
    CHECK(st == SA1_OK && wb->emote.pre == NULL && wb->emote.post == NULL && wb->emote.fill == NULL &&
              wb->emote.state == 0 && wa->emote.pre == NULL,
          "no emote call (the catalogue and two stops only): w->emote.pre / post / fill NULL, no block");
    CHECK(x.emote_state == 0 && x.emote_item == -1 && x.emote_row == -1 && x.emote_extra == -1 && x.emote_frame == 0.0f,
          "sa1_state_ex: emote_state 0, item / row / extra -1, frame 0");
    CHECK(ha == hb, "the arena after 300 pairs equals a world without any call (%08X)", (unsigned)ha);
    sa1_character_destroy(ctx, ia);
    sa1_character_destroy(ctx, ib);
}

/* ---- E17 heap_low ------------------------------------------------------------------------------------------------------------ */
static void t_heap_low(sa1_context *ctx)
{
    sa1_character_id id = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0);
    sa1g_world *w;
    uint32_t held[256], nh = 0, i, largest0, largest1, k;
    sa1_status st, st2, st3;
    char err[128];
    sa1em_world_info wi, wi2;
    sa1_state_ex x;
    printf("== E17 heap_low: the game heap nearly full: SA1_ERR_LIMIT \"the game's memory is full\", nothing queued\n");
    if (!id || run(ctx, id, 8) != 0) {
        CHECK(0, "world");
        return;
    }
    w = sa1_character_world(ctx, id);
    largest0 = heap_largest(w);
    /* take blocks until the largest free one is below 4 KB + one entry, keeping about 3 KB for the game */
    while (nh < 256u && (k = heap_largest(w)) > 4096u + 48u) {
        call_req r;
        memset(&r, 0, sizeof r);
        r.n = (int32_t)(k > 4096u + 3072u ? k - 3072u : k - 2048u);
        sa1g_world_call(w, malloc_cb, &r);
        if (r.ret == 0) {
            break;
        }
        held[nh++] = r.ret;
    }
    largest1 = heap_largest(w);
    st = emote_row(ctx, id, 81, SA1_EMOTE_PLAY_DEFAULT, 0);
    snprintf(err, sizeof err, "%s", sa1_last_error(ctx));
    winfo(ctx, id, &wi);
    CHECK(st == SA1_ERR_LIMIT && strcmp(err, "the game's memory is full") == 0 && !wi.pending &&
              rd32(w, ewp0(w) + E_LIST40) == 0,
          "largest free block %u -> %u bytes (%u blocks taken): %s \"%s\", nothing latched or queued", (unsigned)largest0,
          (unsigned)largest1, (unsigned)nh, sa1_status_string(st), err);
    /* the pair-start check: latched while there was room, then the heap filled before the pair */
    for (i = 0; i < nh; i++) {
        call_req r;
        memset(&r, 0, sizeof r);
        r.a = held[i];
        sa1g_world_call(w, mfree_cb, &r);
    }
    nh = 0;
    st2 = emote_row(ctx, id, 81, SA1_EMOTE_PLAY_DEFAULT, 0);
    while (nh < 256u && (k = heap_largest(w)) > 4096u + 48u) {
        call_req r;
        memset(&r, 0, sizeof r);
        r.n = (int32_t)(k > 4096u + 3072u ? k - 3072u : k - 2048u);
        sa1g_world_call(w, malloc_cb, &r);
        if (r.ret == 0) {
            break;
        }
        held[nh++] = r.ret;
    }
    tick(ctx, id, 0, 0, 0);
    winfo(ctx, id, &wi2);
    xstate(ctx, id, &x);
    CHECK(st2 == SA1_OK && wi2.refused >= 1u && wi2.starts == 0 && x.emote_state == SA1_EMOTE_STATE_NONE &&
              rd32(w, ewp0(w) + E_LIST40) == 0,
          "latched with room, the heap filled before the pair: refused at the pair start (%u refusals), no fault, nothing "
          "queued", (unsigned)wi2.refused);
    for (i = 0; i < nh; i++) {
        call_req r;
        memset(&r, 0, sizeof r);
        r.a = held[i];
        sa1g_world_call(w, mfree_cb, &r);
    }
    st3 = emote_row(ctx, id, 81, SA1_EMOTE_PLAY_DEFAULT, 0);
    tick(ctx, id, 0, 0, 0);
    xstate(ctx, id, &x);
    CHECK(st3 == SA1_OK && x.emote_state == SA1_EMOTE_STATE_PLAYING && heap_largest(w) + 64u >= largest0 - 4096u,
          "freed again: the same emote plays (state %u; largest free block %u)", (unsigned)x.emote_state,
          (unsigned)heap_largest(w));
    sa1_character_destroy(ctx, id);
}

/* ---- E18 jvmode_guard ------------------------------------------------------------------------------------------------------- */
static uint32_t g_jv_zero_steps;     /* E18: the set_post test hook writes jvmode 0 this many times when a group ends */

static void jv_post(sa1g_world *w, int32_t sub, void *user)
{
    uint32_t e = ewp0(w);
    sa1em_world_info wi;
    (void)sub;
    (void)user;
    sa1em_world_info_get(w, &wi);
    if (g_jv_zero_steps > 0 && e != 0 && rd32(w, e + E_LIST40) == 0 && wi.state != SA1_EMOTE_STATE_NONE &&
        wi.group + 1u < wi.groups_total) {
        wr16(w, pwp0(w) + P_JVMODE, 0);     /* the queue ran empty between groups: the next group must wait */
        g_jv_zero_steps--;
    }
}

static void t_jvmode_guard(sa1_context *ctx)
{
    sa1_character_id id = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0);
    sa1g_world *w;
    sa1em_world_info a, b, c;
    sa1_state_ex x1, x2;
    uint32_t src[2] = { SA1_EMOTE_ROW, SA1_EMOTE_ROW }, idx[2] = { 3, 5 };
    int p;
    printf("== E18 jvmode_guard: no queueing at a pair start (or a group start) that reads jvmode != 1\n");
    if (!id || run(ctx, id, 8) != 0) {
        CHECK(0, "world");
        return;
    }
    w = sa1_character_world(ctx, id);
    /* between pairs: the test writes 0 (as a re-made player task would read) */
    emote_row(ctx, id, 81, SA1_EMOTE_PLAY_DEFAULT, 0);
    wr16(w, pwp0(w) + P_JVMODE, 0);
    winfo(ctx, id, &a);
    tick(ctx, id, 0, 0, 0);
    winfo(ctx, id, &b);
    xstate(ctx, id, &x1);
    tick(ctx, id, 0, 0, 0);
    winfo(ctx, id, &c);
    xstate(ctx, id, &x2);
    CHECK(x1.emote_state == SA1_EMOTE_STATE_NONE && b.waits_jvmode > a.waits_jvmode && b.pending &&
              x2.emote_state == SA1_EMOTE_STATE_PLAYING && c.starts == a.starts + 1u,
          "jvmode 0 at the pair start: kept latched (%u waits), started at the next pair that read 1",
          (unsigned)(b.waits_jvmode - a.waits_jvmode));
    sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_NOW);
    run(ctx, id, 4);
    /* between groups (link 0: two groups): the set_post test hook writes 0 when the first group has run out */
    w->set_post = jv_post;
    g_jv_zero_steps = 1;
    winfo(ctx, id, &a);
    emote_ex(ctx, id, 2, src, idx, SA1_EMOTE_PLAY_ONCE, SA1_EMOTE_NO_TRAIL, 0);
    for (p = 0; p < 200; p++) {
        sa1_state_ex x;
        tick(ctx, id, 0, 0, 0);
        xstate(ctx, id, &x);
        if (x.emote_state == SA1_EMOTE_STATE_NONE) {
            break;
        }
    }
    w->set_post = NULL;
    winfo(ctx, id, &b);
    CHECK(g_jv_zero_steps == 0 && b.waits_jvmode > a.waits_jvmode && b.groups == a.groups + 2u && b.ends == a.ends + 1u &&
              g_faults == 0,
          "jvmode 0 when the first group ran out: the second group waited (%u waits), then played; the emote ended "
          "(no hang: build_emote.py runs this binary with a time limit)", (unsigned)(b.waits_jvmode - a.waits_jvmode));
    sa1_character_destroy(ctx, id);
}

/* ---- E19 groups -------------------------------------------------------------------------------------------------------------- */
static void t_groups(sa1_context *ctx)
{
    sa1_character_id id = mk(ctx, SA1_CHAR_TAILS, 0.5f, 0);
    sa1g_world *w;
    sa1em_world_info a, b;
    uint32_t h0, h1, empty = 0, pairs = 0, stand_from = 0, first_end = 0;
    int p, wrapped = 0;
    float prevf = -1.0f;
    printf("== E19 groups: an unblended transition is a new group (a clear and a queue in one post hook)\n");
    if (!id || run(ctx, id, 30) != 0) {
        CHECK(0, "world");
        return;
    }
    w = sa1_character_world(ctx, id);
    h0 = heap_total(w);
    winfo(ctx, id, &a);
    emote_row(ctx, id, 43, SA1_EMOTE_PLAY_ONCE, 0);     /* m_atack_1 (flight model) + the trailing stand (body) */
    for (p = 0; p < 200; p++) {
        sa1_state_ex x;
        tick(ctx, id, 0, 0, 0);
        xstate(ctx, id, &x);
        if (x.emote_state == SA1_EMOTE_STATE_NONE) {
            break;
        }
        pairs++;
        empty += rd32(w, ewp0(w) + E_LIST40) == 0;
        if (x.emote_item == 1 && !stand_from) {
            stand_from = (uint32_t)p + 1u;
        }
        if (x.emote_item == 0) {
            first_end = (uint32_t)p + 1u;
        }
    }
    run(ctx, id, 4);
    h1 = heap_total(w);
    winfo(ctx, id, &b);
    CHECK(b.groups == a.groups + 2u && empty == 0 && stand_from == first_end + 1u && h1 == h0,
          "Tails 43 then the stand: %u groups, the stand from pair %u right after the flight entry's last pair %u, the queue "
          "never empty in %u emote pairs, the game heap's free total %u -> %u", (unsigned)(b.groups - a.groups),
          (unsigned)stand_from, (unsigned)first_end, (unsigned)pairs, (unsigned)h0, (unsigned)h1);
    /* a loop of another object (m_flyup, flight model) with STOP_BLEND: the stand at its wrap */
    winfo(ctx, id, &a);
    emote_row(ctx, id, 37, SA1_EMOTE_PLAY_LOOP, 0);
    run(ctx, id, 12);       /* the bridge into it, then the loop */
    sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_BLEND);
    stand_from = 0;
    for (p = 0; p < 200; p++) {
        sa1_state_ex x;
        tick(ctx, id, 0, 0, 0);
        xstate(ctx, id, &x);
        if (x.emote_state == SA1_EMOTE_STATE_NONE) {
            break;
        }
        if (x.emote_item == 0 && prevf >= 0.0f && x.emote_frame < prevf) {
            wrapped = 1;
        }
        if (x.emote_item == 0) {
            prevf = x.emote_frame;
        }
        if (x.emote_item == 1 && !stand_from) {
            stand_from = (uint32_t)p + 1u;
        }
    }
    run(ctx, id, 4);
    winfo(ctx, id, &b);
    CHECK(b.groups == a.groups + 2u && stand_from > 0 && !wrapped && p < 200 && heap_total(w) == h0,
          "Tails 37 loop + STOP_BLEND: the bridge back at once, no wrap (pair %u after the stop), the "
          "emote ended (pair %d); heap %u", (unsigned)stand_from, p + 1, (unsigned)heap_total(w));
    sa1_character_destroy(ctx, id);
}

/* ---- E20 hold (round 0.9.4b, SA1_EMOTE_HOLD; objects2_plan.md 11.2) -------------------------------------------------------- */
#define N_MODE   0x00u          /* EV_ACTION_LIST.mode (bit 0 loop) */
#define N_MOTION 0x08u          /* .action.motion */
#define N_NEXT   0x10u          /* .next */
#define N_SPEED  0x14u          /* .speed */

static float rdfx(const sa1g_world *w, uint32_t g)
{
    uint32_t v = rdx32(w, g);
    float f;
    memcpy(&f, &v, 4);
    return f;
}

/* the queue head of player 0: its node, mode byte, next, speed, the queue frame (f3C), the blend source and its motion's
   last frame (nbFrame - 1; -1 none) */
typedef struct qhead_t {
    uint32_t node, mode, next, buf;
    float speed, frame, last;
} qhead_t;

static void qhead(const sa1g_world *w, qhead_t *q)
{
    uint32_t e = ewp0(w), mot;
    memset(q, 0, sizeof *q);
    q->last = -1.0f;
    if (!arena(e)) {
        return;
    }
    q->node = rd32(w, e + E_LIST40);
    q->buf = rd32(w, e + E_BUF44);
    q->frame = rdfx(w, e + E_F3C);
    if (!arena(q->node)) {
        q->node = 0;
        return;
    }
    q->mode = rd8(w, q->node + N_MODE);
    q->next = rd32(w, q->node + N_NEXT);
    q->speed = rdfx(w, q->node + N_SPEED);
    mot = rd32(w, q->node + N_MOTION);
    if (mot != 0) {
        q->last = (float)rdx32(w, mot + 4u) - 1.0f;
    }
}

/* one pair in both twin worlds with the same input; 1 when their gameplay states are equal */
static int tick2(sa1_context *ctx, sa1_character_id ia, sa1_character_id ib, float sx, float sy, uint32_t bt)
{
    snap_t a, b;
    tick(ctx, ia, sx, sy, bt);
    tick(ctx, ib, sx, sy, bt);
    snap(ctx, ia, &a);
    snap(ctx, ib, &b);
    return snap_eq(&a, &b);
}

/* pairs until the emote's state is `want` (1..max), 0: not within max (NONE ends the wait early unless want is NONE).
   ia: a twin that gets the same input (0: none); *ident &= the twins' equality */
static int until_state(sa1_context *ctx, sa1_character_id ia, sa1_character_id ib, uint32_t want, int max, int *ident)
{
    int p;
    for (p = 0; p < max; p++) {
        sa1_state_ex x;
        if (ia) {
            int eq = tick2(ctx, ia, ib, 0, 0, 0);
            if (ident) {
                *ident &= eq;
            }
        } else {
            tick(ctx, ib, 0, 0, 0);
        }
        xstate(ctx, ib, &x);
        if (x.emote_state == want) {
            return p + 1;
        }
        if (x.emote_state == SA1_EMOTE_STATE_NONE) {
            return 0;
        }
    }
    return 0;
}

/* emote_row, asked again each pair for up to 60 pairs while the character is not ready ("moving", "busy"); the twin ia (0:
   none) gets the same pairs */
static sa1_status emote_row_ready(sa1_context *ctx, sa1_character_id ia, sa1_character_id ib, uint32_t row, int32_t play,
                                  uint32_t flags, int *ident)
{
    sa1_status st = SA1_ERR_UNSUPPORTED;
    int t;
    for (t = 0; t < 60 && st == SA1_ERR_UNSUPPORTED; t++) {
        st = emote_row(ctx, ib, row, play, flags);
        if (st != SA1_ERR_UNSUPPORTED) {
            break;
        }
        if (ia) {
            int eq = tick2(ctx, ia, ib, 0, 0, 0);
            if (ident) {
                *ident &= eq;
            }
        } else {
            tick(ctx, ib, 0, 0, 0);
        }
    }
    return st;
}

static void t_hold(sa1_context *ctx)
{
    sa1_character_id ia, ib, id;
    sa1g_world *wb, *w;
    sa1_state_ex x;
    sa1em_world_info wi;
    qhead_t q, q0;
    body_t b0, b, ba, prev;
    int p, ident = 1, to_hold, held_ok = 1, ending_at = 0, holding = 0, wraps, waited;
    float drift = 0.0f, pose_vs_stand, jump, jump0, lastf, jump_trail;
    const uint32_t hold_chain = SA1_EMOTE_HOLD | SA1_EMOTE_CHAIN;
    printf("== E20 hold: SA1_EMOTE_HOLD keeps a once emote on its last frame until a cancel, a stop or another emote\n");

    /* (a) Sonic 75 s_kimepose0 (the level-clear pose: a hold row, mtnmode 5, 65 frames) as G-SA1 plays it (CHAIN) + HOLD,
       next to a twin world that gets the same input and never emotes */
    ia = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0);
    ib = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0);
    if (!ia || !ib || run(ctx, ia, 8) != 0 || run(ctx, ib, 8) != 0) {
        CHECK(0, "worlds");
        return;
    }
    wb = sa1_character_world(ctx, ib);
    CHECK(emote_row(ctx, ib, 75, SA1_EMOTE_PLAY_DEFAULT, hold_chain) == SA1_OK,
          "Sonic 75 s_kimepose0 with HOLD | CHAIN accepted");
    to_hold = until_state(ctx, ia, ib, SA1_EMOTE_STATE_HOLDING, 150, &ident);
    xstate(ctx, ib, &x);
    qhead(wb, &q0);
    /* the pair that reached HOLDING drew the step before the last frame (the queue draws f3C, then advances it): the
       held drawing starts with the next pair */
    ident &= tick2(ctx, ia, ib, 0, 0, 0);
    body(ctx, ib, 1.0f, &b0);
    CHECK(to_hold > 0 && q0.last == 64.0f && fabsf(q0.frame - q0.last) < 0.001f && (q0.mode & 1u) && q0.speed == 0.0f &&
              q0.next == 0 && x.emote_row == 75 && x.emote_item == 0 && fabsf(x.emote_frame - 64.0f) < 0.001f,
          "HOLDING after %d pairs: the queue head is row 75 at frame %.3f of its last %.0f (emote_frame %.3f, item %d), "
          "its loop bit set and its speed %.3f, nothing queued behind it (no trailing stand)", to_hold, (double)q0.frame,
          (double)q0.last, (double)x.emote_frame, (int)x.emote_item, (double)q0.speed);
    for (p = 0; p < 90; p++) {
        ident &= tick2(ctx, ia, ib, 0, 0, 0);
        xstate(ctx, ib, &x);
        qhead(wb, &q);
        body(ctx, ib, 1.0f, &b);
        held_ok &= x.emote_state == SA1_EMOTE_STATE_HOLDING && q.node == q0.node && fabsf(q.frame - q0.last) < 0.001f &&
                   fabsf(x.emote_frame - 64.0f) < 0.001f;
        drift = fmaxf(drift, body_diff(&b, &b0));
    }
    body(ctx, ia, 1.0f, &ba);
    pose_vs_stand = body_diff(&b, &ba);
    winfo(ctx, ib, &wi);
    CHECK(held_ok && drift < 0.001f && pose_vs_stand > 0.5f && wi.holds == 1u && wi.hold_phase == 2u,
          "90 more pairs (3 s) without input: still HOLDING on frame 64 of the same queue entry; the body moved %.5f "
          "(< 0.001); it differs from the twin's stand by %.2f (> 0.5: the pose, not the stand)", (double)drift,
          (double)pose_vs_stand);
    ident &= tick2(ctx, ia, ib, 0, 0.6f, 0);
    xstate(ctx, ib, &x);
    qhead(wb, &q);
    winfo(ctx, ib, &wi);
    CHECK(x.emote_state == SA1_EMOTE_STATE_NONE && wi.cancels_input == 1u,
          "a stick input: the emote ended before that pair (state NONE; %u input cancel; the queue only draws the fade)", (unsigned)wi.cancels_input);
    for (p = 0; p < 60; p++) {
        ident &= tick2(ctx, ia, ib, 0, 0, 0);
    }
    qhead(wb, &q);
    CHECK(q.node == 0 && q.buf == 0, "60 pairs later the fade is over: the queue and the blend source empty");
    body(ctx, ia, 1.0f, &ba);
    body(ctx, ib, 1.0f, &b);
    xstate(ctx, ib, &x);
    CHECK(x.mode == 1 && body_diff(&b, &ba) < 0.001f,
          "60 pairs after the stick was let go he stands again (mode %d), drawn as the twin that never emoted (difference "
          "%.5f)", (int)x.mode, (double)body_diff(&b, &ba));
    CHECK(ident, "every pair of the emoting world equals its twin's (position, speed, mode, action, flags, rings, rand): "
          "HOLD writes nothing of the gameplay");
    sa1_character_destroy(ctx, ia);
    sa1_character_destroy(ctx, ib);

    /* (b) without HOLD (0.9.4a unchanged): the stand blends in at the pair HOLD held instead; the emote ends by itself */
    id = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0);
    run(ctx, id, 8);
    emote_row(ctx, id, 75, SA1_EMOTE_PLAY_DEFAULT, SA1_EMOTE_CHAIN);
    memset(&prev, 0, sizeof prev);
    jump = 0.0f;
    for (p = 0; p < 200; p++) {
        tick(ctx, id, 0, 0, 0);
        xstate(ctx, id, &x);
        body(ctx, id, 1.0f, &b);
        holding |= x.emote_state == SA1_EMOTE_STATE_HOLDING;
        if (x.emote_state == SA1_EMOTE_STATE_ENDING && !ending_at) {
            ending_at = p + 1;
        }
        if (ending_at && ending_at < p + 1) {
            jump = fmaxf(jump, body_diff(&b, &prev));
        }
        prev = b;
        if (x.emote_state == SA1_EMOTE_STATE_NONE) {
            break;
        }
    }
    winfo(ctx, id, &wi);
    jump_trail = jump;
    CHECK(!holding && ending_at == to_hold && p < 200 && wi.holds == 0u,
          "without HOLD: the trailing stand at pair %d (HOLD held at pair %d), ended by itself after %d pairs, never "
          "HOLDING (the largest change between two pairs while the stand blends in: %.3f)", ending_at, to_hold, p + 1,
          (double)jump_trail);

    /* (c) STOP_BLEND on the held pose: the entry gets back its once mode and speed, the stand blends in from frame 64 */
    w = sa1_character_world(ctx, id);
    emote_row(ctx, id, 75, SA1_EMOTE_PLAY_DEFAULT, hold_chain);
    waited = until_state(ctx, 0, id, SA1_EMOTE_STATE_HOLDING, 150, NULL);
    run(ctx, id, 10);
    body(ctx, id, 1.0f, &prev);
    sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_BLEND);
    tick(ctx, id, 0, 0, 0);
    body(ctx, id, 1.0f, &b);
    jump0 = body_diff(&b, &prev);
    jump = jump0;
    prev = b;
    xstate(ctx, id, &x);
    ending_at = x.emote_state == SA1_EMOTE_STATE_ENDING;
    for (p = 1; p < 100 && x.emote_state != SA1_EMOTE_STATE_NONE; p++) {
        tick(ctx, id, 0, 0, 0);
        body(ctx, id, 1.0f, &b);
        jump = fmaxf(jump, body_diff(&b, &prev));
        prev = b;
        xstate(ctx, id, &x);
        ending_at |= x.emote_state == SA1_EMOTE_STATE_ENDING;
    }
    winfo(ctx, id, &wi);
    qhead(w, &q);
    CHECK(waited > 0 && ending_at && x.emote_state == SA1_EMOTE_STATE_NONE &&
              p <= 1 + 8 + (int)ceilf(32.0f / row_per_pair(ctx, SA1_CHAR_SONIC, 0)) + 4 && wi.hold_releases == 1u &&
              jump0 < 0.001f && jump <= jump_trail + 0.15f && q.node == 0 && q.buf == 0,
          "STOP_BLEND on the held pose: the first pair still draws frame 64 (change %.5f), then the bridge back from "
          "it (ENDING; the largest change between two pairs %.3f, the way back without HOLD %.3f); ended "
          "after %d pairs; 1 release", (double)jump0, (double)jump, (double)jump_trail, p);

    /* (d) STOP_NOW on a held pose: the gameplay pose at the next pair */
    emote_row(ctx, id, 75, SA1_EMOTE_PLAY_DEFAULT, hold_chain);
    waited = until_state(ctx, 0, id, SA1_EMOTE_STATE_HOLDING, 150, NULL);
    run(ctx, id, 5);
    sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_NOW);
    tick(ctx, id, 0, 0, 0);
    xstate(ctx, id, &x);
    qhead(w, &q);
    CHECK(waited > 0 && x.emote_state == SA1_EMOTE_STATE_NONE && q.node == 0 && q.buf == 0,
          "STOP_NOW on a held pose: state NONE the next pair, the queue and the blend source empty");

    /* (e) another emote replaces the held pose (the wheel again): it plays and ends as without the hold */
    emote_row(ctx, id, 75, SA1_EMOTE_PLAY_DEFAULT, hold_chain);
    waited = until_state(ctx, 0, id, SA1_EMOTE_STATE_HOLDING, 150, NULL);
    run(ctx, id, 5);
    emote_row(ctx, id, 3, SA1_EMOTE_PLAY_ONCE, 0);
    tick(ctx, id, 0, 0, 0);
    xstate(ctx, id, &x);
    {
        int playing = x.emote_state == SA1_EMOTE_STATE_PLAYING && x.emote_row == 3;
        int ended = until_state(ctx, 0, id, SA1_EMOTE_STATE_NONE, 200, NULL) > 0;
        winfo(ctx, id, &wi);
        CHECK(waited > 0 && playing && ended && wi.state == SA1_EMOTE_STATE_NONE,
              "another emote (row 3 once, no HOLD) replaces the held pose at the next pair (PLAYING row 3) and ends by "
              "itself");
    }

    /* (f) looping animations are unaffected: a loop row with HOLD loops; a once row played as a LOOP with HOLD loops */
    {
        static const struct { uint32_t row; int32_t play; const char *what; } k_loops[2] = {
            { 81, SA1_EMOTE_PLAY_DEFAULT, "row 81 s_furatsuki0 (a loop row)" },
            { 75, SA1_EMOTE_PLAY_LOOP, "row 75 played as a LOOP" },
        };
        int li;
        for (li = 0; li < 2; li++) {
            float spd0 = -1.0f;
            int bad = 0;
            holding = 0;
            wraps = 0;
            lastf = -1.0f;
            emote_row_ready(ctx, 0, id, k_loops[li].row, k_loops[li].play, hold_chain, NULL);
            run(ctx, id, 10);   /* the bridge into it */
            for (p = 0; p < 120; p++) {
                tick(ctx, id, 0, 0, 0);
                xstate(ctx, id, &x);
                qhead(w, &q);
                holding |= x.emote_state == SA1_EMOTE_STATE_HOLDING;
                bad |= x.emote_state == SA1_EMOTE_STATE_NONE || !(q.mode & 1u);
                if (spd0 < 0.0f && q.node != 0 && q.buf == 0) {
                    spd0 = q.speed;
                }
                bad |= q.node != 0 && q.buf == 0 && q.speed != spd0;
                if (lastf >= 0.0f && x.emote_frame < lastf) {
                    wraps++;
                }
                lastf = x.emote_frame;
            }
            tick(ctx, id, 0, 0.6f, 0);
            xstate(ctx, id, &x);
            run(ctx, id, 40);
            CHECK(!holding && !bad && wraps >= 2 && spd0 > 0.0f && x.emote_state == SA1_EMOTE_STATE_NONE,
                  "%s with HOLD: loops for 120 pairs (%d wraps, its speed %.2f unchanged, the loop bit kept), never "
                  "HOLDING; a stick input ends it", k_loops[li].what, wraps, (double)spd0);
        }
    }
    winfo(ctx, id, &wi);
    CHECK(wi.holds == 3u && wi.hold_releases == 1u, "Sonic's lane: %u holds reached, %u released by STOP_BLEND",
          (unsigned)wi.holds, (unsigned)wi.hold_releases);
    sa1_character_destroy(ctx, id);

    /* (g) another drawn object (Tails 43 m_atack_1, the flight model) and an extra: held; STOP_BLEND on the flight model
       queues the stand as its own group when the released entry ends */
    id = mk(ctx, SA1_CHAR_TAILS, 0.5f, 0);
    run(ctx, id, 30);
    w = sa1_character_world(ctx, id);
    {
        uint32_t h0 = heap_total(w), n = sa1_emote_count(ctx, SA1_CHAR_TAILS, 0), i, xi = 0xFFFFFFFFu;
        sa1_emote_info info;
        sa1em_world_info a;
        int got, ended;
        winfo(ctx, id, &a);
        emote_row(ctx, id, 43, SA1_EMOTE_PLAY_ONCE, SA1_EMOTE_HOLD);
        got = until_state(ctx, 0, id, SA1_EMOTE_STATE_HOLDING, 100, NULL);
        qhead(w, &q);
        run(ctx, id, 30);
        xstate(ctx, id, &x);
        sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_BLEND);
        ended = until_state(ctx, 0, id, SA1_EMOTE_STATE_NONE, 100, NULL) > 0;
        run(ctx, id, 4);
        winfo(ctx, id, &wi);
        CHECK(got > 0 && fabsf(q.frame - q.last) < 0.001f && x.emote_state == SA1_EMOTE_STATE_HOLDING && ended &&
                  wi.groups == a.groups + 2u && heap_total(w) == h0,
              "Tails 43 (the flight model) with HOLD: held on frame %.0f of %.0f for 30 pairs; STOP_BLEND: the stand as "
              "its own group (%u groups), ended; the game heap's free total %u -> %u", (double)q.frame, (double)q.last,
              (unsigned)(wi.groups - a.groups), (unsigned)h0, (unsigned)heap_total(w));
        for (i = 0; i < n && xi == 0xFFFFFFFFu; i++) {
            memset(&info, 0, sizeof info);
            info.struct_size = sizeof info;
            if (sa1_emote_get(ctx, SA1_CHAR_TAILS, 0, i, &info) == SA1_OK && info.source == SA1_EMOTE_EXTRA &&
                info.play == SA1_EMOTE_PLAY_ONCE) {
                xi = i;
            }
        }
        if (xi != 0xFFFFFFFFu) {
            uint32_t s = SA1_EMOTE_EXTRA, ix = info.index;
            emote_ex(ctx, id, 1, &s, &ix, SA1_EMOTE_PLAY_DEFAULT, SA1_EMOTE_HOLD, -1);
            got = until_state(ctx, 0, id, SA1_EMOTE_STATE_HOLDING, 200, NULL);
            qhead(w, &q);
            run(ctx, id, 10);
            xstate(ctx, id, &x);
            CHECK(got > 0 && x.emote_state == SA1_EMOTE_STATE_HOLDING && x.emote_extra == (int32_t)info.index &&
                      fabsf(q.frame - q.last) < 0.001f && q.last == (float)info.frames - 1.0f,
                  "Tails' extra %s (%u frames) with HOLD: held on frame %.0f after %d pairs, still after 10 more",
                  info.internal_name, (unsigned)info.frames, (double)q.frame, got);
            tick(ctx, id, 0.6f, 0, 0);
            run(ctx, id, 30);
        } else {
            CHECK(0, "Tails has a once extra");
        }
    }
    sa1_character_destroy(ctx, id);

    /* (h) a long hold: 40 s without input (the gameplay's own idle timer runs underneath) */
    id = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0);
    run(ctx, id, 8);
    emote_row(ctx, id, 75, SA1_EMOTE_PLAY_DEFAULT, hold_chain);
    waited = until_state(ctx, 0, id, SA1_EMOTE_STATE_HOLDING, 150, NULL);
    {
        int left = -1;
        for (p = 0; p < 1200; p++) {
            tick(ctx, id, 0, 0, 0);
            xstate(ctx, id, &x);
            if (x.emote_state != SA1_EMOTE_STATE_HOLDING) {
                left = p + 1;
                break;
            }
        }
        winfo(ctx, id, &wi);
        CHECK(waited > 0 && left < 0 && wi.cancels_state == 0u,
              "a long hold: %s (the gameplay underneath: mode %d, action %d; %u state cancels)",
              left < 0 ? "still HOLDING after 1,200 pairs (40 s) without input" : "ENDED", (int)x.mode, (int)x.action,
              (unsigned)wi.cancels_state);
    }
    sa1_character_destroy(ctx, id);
}

/* ---- E21 hold_memcheck --------------------------------------------------------------------------------------------------- */
static void t_hold_memcheck(sa1_context *ctx)
{
    static const int32_t kinds[2] = { SA1_CHAR_SONIC, SA1_CHAR_TAILS };
    ga_stats g0, g1;
    int guard = ga_enabled();
    uint32_t ki, total_holds = 0, plays = 0;
    printf("== E21 hold_memcheck: held plays ended every way (the stick, jump, STOP_BLEND, STOP_NOW, another emote): the game "
           "heap and the host heap come back (0.9.4a review R.1; %s)\n",
           guard ? "SA1_GUARD_ALLOC" : "the CRT heap: run with SA1_GUARD_ALLOC=1");
    for (ki = 0; ki < 2; ki++) {
        sa1_character_id iw = mk(ctx, kinds[ki], 0.5f, 0);
        run(ctx, iw, 2);
        sa1_character_destroy(ctx, iw);
    }
    ga_stats_get(&g0);
    for (ki = 0; ki < 2; ki++) {
        sa1_character_id ia = mk(ctx, kinds[ki], 0.5f, 0), ib = mk(ctx, kinds[ki], 0.5f, 0);
        sa1g_world *wa, *wb;
        sa1em_world_info wi;
        uint32_t a0, b0, a1, b1, k, nk = kinds[ki] == SA1_CHAR_SONIC ? 12u : 6u, held = 0;
        int ident = 1;
        if (!ia || !ib || run(ctx, ia, 30) != 0 || run(ctx, ib, 30) != 0) {
            CHECK(0, "%s: worlds", k_kinds[kinds[ki]]);
            continue;
        }
        wa = sa1_character_world(ctx, ia);
        wb = sa1_character_world(ctx, ib);
        a0 = heap_total(wa);
        b0 = heap_total(wb);
        for (k = 0; k < nk; k++) {
            uint32_t row = kinds[ki] == SA1_CHAR_SONIC ? (k % 2u ? 3u : 75u) : (k % 2u ? 56u : 43u);
            uint32_t fl = SA1_EMOTE_HOLD | (k % 3u == 0u ? SA1_EMOTE_CHAIN : 0u);
            int p;
            plays++;
            emote_row_ready(ctx, ia, ib, row, SA1_EMOTE_PLAY_DEFAULT, fl, &ident);
            held += until_state(ctx, ia, ib, SA1_EMOTE_STATE_HOLDING, 200, &ident) > 0;
            for (p = 0; p < 5; p++) {
                ident &= tick2(ctx, ia, ib, 0, 0, 0);
            }
            switch (k % 5u) {
            case 0:     /* the stick */
                ident &= tick2(ctx, ia, ib, 0, 0.6f, 0);
                break;
            case 1:     /* a blended stop: released, the stand */
                sa1_character_emote_stop(ctx, ib, SA1_EMOTE_STOP_BLEND);
                break;
            case 2:     /* at once */
                sa1_character_emote_stop(ctx, ib, SA1_EMOTE_STOP_NOW);
                break;
            case 3:     /* another held emote replaces it, then the jump button */
                emote_row_ready(ctx, ia, ib, kinds[ki] == SA1_CHAR_SONIC ? 3u : 43u, SA1_EMOTE_PLAY_ONCE, SA1_EMOTE_HOLD,
                                &ident);
                held += until_state(ctx, ia, ib, SA1_EMOTE_STATE_HOLDING, 200, &ident) > 0;
                plays++;
                ident &= tick2(ctx, ia, ib, 0, 0, SA1_BUTTON_JUMP);
                break;
            default:    /* the stick sideways */
                ident &= tick2(ctx, ia, ib, 0.6f, 0, 0);
                break;
            }
            for (p = 0; p < 200; p++) {
                sa1_state_ex x;
                ident &= tick2(ctx, ia, ib, 0, 0, 0);
                xstate(ctx, ib, &x);
                if (x.emote_state == SA1_EMOTE_STATE_NONE) {
                    break;
                }
            }
            for (p = 0; p < 60; p++) {
                ident &= tick2(ctx, ia, ib, 0, 0, 0);
            }
        }
        a1 = heap_total(wa);
        b1 = heap_total(wb);
        winfo(ctx, ib, &wi);
        total_holds += wi.holds;
        CHECK(b1 - b0 == a1 - a0 && wi.state == SA1_EMOTE_STATE_NONE && rd32(wb, ewp0(wb) + E_BUF44) == 0 &&
                  rd32(wb, ewp0(wb) + E_LIST40) == 0 && wi.holds == held && ident,
              "%s: %u emotes, %u held (%u releases, %u input / %u state cancels, %u stops): the game heap's free total "
              "%u -> %u (the twin: %u -> %u); queue and blend source empty; every pair equal to the twin's",
              k_kinds[kinds[ki]], (unsigned)wi.starts, (unsigned)wi.holds, (unsigned)wi.hold_releases,
              (unsigned)wi.cancels_input, (unsigned)wi.cancels_state, (unsigned)wi.stops, (unsigned)b0, (unsigned)b1,
              (unsigned)a0, (unsigned)a1);
        sa1_character_destroy(ctx, ia);
        sa1_character_destroy(ctx, ib);
    }
    ga_stats_get(&g1);
    CHECK(total_holds >= 10u, "%u held plays in all (%u emotes)", (unsigned)total_holds, (unsigned)plays);
    if (guard) {
        CHECK(g1.live == g0.live && ga_check() == 0, "host heap (guard allocator): %llu live blocks before, %llu after the "
              "worlds were destroyed; canaries intact", (unsigned long long)g0.live, (unsigned long long)g1.live);
    } else {
        NOTE("host heap not checked (no SA1_GUARD_ALLOC)");
    }
}

/* ---- E22 hold_catalogue: every once entry of every list, held on its last frame ------------------------------------------ */
static void t_hold_catalogue(sa1_context *ctx)
{
    size_t li;
    printf("== E22 hold_catalogue: every once entry of every list with HOLD: held on its motion's last frame, no fault\n");
    for (li = 0; li < sizeof k_cat / sizeof k_cat[0]; li++) {
        const cat_list *L = &k_cat[li];
        uint32_t n = base_count(ctx, L->kind, L->form), i, once = 0, ok = 0, bad = 0, nb_diff = 0;
        sa1_character_id id = mk(ctx, L->kind, 0.5f, L->how);
        sa1g_world *w;
        char first_bad[160] = "";
        const char *name = L->how & MK_GENERAL ? "General Super Sonic" : k_kinds[L->kind];
        int maxp_seen = 0;
        if (!id || run(ctx, id, 8) != 0) {
            CHECK(0, "%s: world", name);
            continue;
        }
        w = sa1_character_world(ctx, id);
        for (i = 0; i < n; i++) {
            sa1_emote_info info;
            sa1_status st = SA1_ERR_UNSUPPORTED;
            uint32_t tries, s, x;
            int got, p, held = 1, faulted;
            float per_pair;
            qhead_t q, q2;
            sa1_state_ex xs;
            memset(&info, 0, sizeof info);
            info.struct_size = sizeof info;
            sa1_emote_get(ctx, L->kind, L->form, i, &info);
            if (info.play != SA1_EMOTE_PLAY_ONCE) {
                continue;
            }
            once++;
            s = info.source;
            x = info.index;
            for (tries = 0; tries < 60 && st == SA1_ERR_UNSUPPORTED; tries++) {
                st = emote_ex(ctx, id, 1, &s, &x, SA1_EMOTE_PLAY_DEFAULT, SA1_EMOTE_HOLD, -1);
                if (st == SA1_ERR_UNSUPPORTED) {
                    run(ctx, id, 1);
                }
            }
            if (st != SA1_OK) {
                bad++;
                if (!first_bad[0]) {
                    snprintf(first_bad, sizeof first_bad, "%u %s: %s (%s)", (unsigned)i, info.internal_name,
                             sa1_status_string(st), sa1_last_error(ctx));
                }
                continue;
            }
            per_pair = info.source == SA1_EMOTE_EXTRA ? 2.0f : row_per_pair(ctx, L->kind, info.index);
            faulted = g_faults;
            got = until_state(ctx, 0, id, SA1_EMOTE_STATE_HOLDING,
                              (int)ceilf((float)info.frames / (per_pair > 0.0f ? per_pair : 1.0f)) + 40, NULL);
            maxp_seen = got > maxp_seen ? got : maxp_seen;
            qhead(w, &q);
            for (p = 0; p < 3 && got > 0; p++) {
                tick(ctx, id, 0, 0, 0);
                xstate(ctx, id, &xs);
                qhead(w, &q2);
                held &= xs.emote_state == SA1_EMOTE_STATE_HOLDING && q2.node == q.node && q2.frame == q.frame;
            }
            nb_diff += got > 0 && q.last != (float)info.frames - 1.0f;
            if (g_faults != faulted || got <= 0 || !held || fabsf(q.frame - q.last) >= 0.001f) {
                bad++;
                if (!first_bad[0]) {
                    snprintf(first_bad, sizeof first_bad, "%u %s: %s (frame %.3f of %.0f, after %d pairs)", (unsigned)i,
                             info.internal_name, g_faults != faulted ? "world fault" : got <= 0 ? "never HOLDING" :
                             !held ? "did not stay" : "not on the last frame", (double)q.frame, (double)q.last, got);
                }
                if (g_faults != faulted) {
                    sa1_character_destroy(ctx, id);
                    id = mk(ctx, L->kind, 0.5f, L->how);
                    run(ctx, id, 8);
                    w = sa1_character_world(ctx, id);
                    continue;
                }
            } else {
                ok++;
            }
            sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_NOW);
            run(ctx, id, 2);
        }
        CHECK(bad == 0 && ok == once && once > 0,
              "%s: %u once entries held on their last frame (of %u entries; %u failed; the longest wait %d pairs; %u "
              "motions whose nbFrame differs from the catalogue's frames)%s%s", name, (unsigned)ok, (unsigned)n,
              (unsigned)bad, maxp_seen, (unsigned)nb_diff, first_bad[0] ? "; first: " : "", first_bad);
        sa1_character_destroy(ctx, id);
    }
}

/* ==== round 100-EV (G-SA1 1.0.0-beta1; sadc docs/research/emotes_ev.md 10.1): the cutscene animations ================== */
static const struct {
    int32_t kind;
    uint32_t want;
} k_ev_want[6] = { { SA1_CHAR_SONIC, 80 }, { SA1_CHAR_TAILS, 65 }, { SA1_CHAR_KNUCKLES, 35 },
                   { SA1_CHAR_AMY, 88 },   { SA1_CHAR_GAMMA, 31 }, { SA1_CHAR_BIG, 35 } };

/* round 1.0.0-beta2 (b2-gen, step E): the generated files' lists with step E's gate ignored (src/sa1_emote_names.c,
   src/sa1_emote_events.c: no header declares them) and the gate's answer in this archive */
const sa1em_list *sa1em_list_all(int32_t kind, uint32_t form);
const sa1ev_list *sa1ev_list_all(int32_t kind);

static int et_listed(void)
{
    return sa1em_list_of(SA1_CHAR_EGGMAN, SA1_EMOTE_FORM_NORMAL) != NULL;
}

static int ev_find(int32_t kind, const char *name)
{
    const sa1ev_list *l = sa1ev_list_of(kind);
    uint32_t i;
    for (i = 0; l != NULL && i < l->count; i++) {
        if (strcmp(l->e[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static sa1_status emote_ev(sa1_context *ctx, sa1_character_id id, uint32_t idx, int32_t play, uint32_t flags, float speed)
{
    sa1_emote e;
    memset(&e, 0, sizeof e);
    e.struct_size = sizeof e;
    e.count = 1;
    e.items[0].source = SA1_EMOTE_EVENT;
    e.items[0].index = idx;
    e.items[0].play = play;
    e.items[0].speed = speed;
    e.link = -1;
    e.flags = flags;
    return sa1_character_emote(ctx, id, &e);
}

/* asked again each pair for up to 60 pairs while the character is not ready ("busy", "moving") */
static sa1_status emote_ev_ready(sa1_context *ctx, sa1_character_id id, uint32_t idx, int32_t play, uint32_t flags, float speed)
{
    sa1_status st = SA1_ERR_UNSUPPORTED;
    int t;
    for (t = 0; t < 60; t++) {
        st = emote_ev(ctx, id, idx, play, flags, speed);
        if (st != SA1_ERR_UNSUPPORTED) {
            break;
        }
        tick(ctx, id, 0, 0, 0);
    }
    return st;
}

/* the queue head's motion (guest), 0: none */
static uint32_t qhead_motion(const sa1g_world *w)
{
    uint32_t e = ewp0(w), node;
    if (!arena(e)) {
        return 0;
    }
    node = rd32(w, e + E_LIST40);
    return arena(node) ? rd32(w, node + N_MOTION) : 0u;
}

/* ---- 16.6 E1 et_catalogue (round 1.0.0-beta2, b2-gen, step E) -------------------------------------------------------------- */
static void t_et_catalogue(sa1_context *ctx)
{
    static const struct {
        int32_t kind;
        uint32_t rows, extras, events, nodes;
    } want[2] = { { SA1_CHAR_EGGMAN, 24u, 3u, 20u, 24u }, { SA1_CHAR_TIKAL, 9u, 0u, 36u, 103u } };
#if defined(SA1EM_EGGTIK_BUILT)
    const char *hdr = SA1EM_EGGTIK_BUILT ? "src/sa1_emote.h: SA1EM_EGGTIK_BUILT 1" : "src/sa1_emote.h: SA1EM_EGGTIK_BUILT 0";
#else
    const char *hdr = "src/sa1_emote.h does not define SA1EM_EGGTIK_BUILT";
#endif
    uint32_t k, i, j, labels = 0, lists = 0;
    const int listed = et_listed();
    (void)ctx;
    printf("== 16.6 E1 et_catalogue: Dr. Eggman's and Tikal's catalogue (step E) - rows, extras, cutscene animations, names, "
           "dup_of; no label in any list (C5); step E's gate\n");
    for (k = 0; k < 9u; k++) {
        for (j = 0; j < 2u; j++) {
            const sa1em_list *l = (j == 0u || k == 0u) ? sa1em_list_all((int32_t)k, j) : NULL;
            if (l == NULL) {
                continue;
            }
            lists++;
            for (i = 0; i < l->count; i++) {
                labels += l->e[i].label == NULL || l->e[i].label[0] != 0;
            }
        }
    }
    CHECK(lists == 10u && labels == 0u, "C5: every label of the %u lists of the names table is \"\" (%u are not)",
          (unsigned)lists, (unsigned)labels);
    for (k = 0; k < 2u; k++) {
        const sa1em_list *l = sa1em_list_all(want[k].kind, SA1_EMOTE_FORM_NORMAL);
        const sa1ev_list *v = sa1ev_list_all(want[k].kind);
        static tsv_e T[64];
        int nt = tsv_list(want[k].kind, SA1_EMOTE_FORM_NORMAL, T, 64);
        uint32_t rows = 0, extras = 0, order_bad = 0, tsv_bad = 0, dup_bad = 0, ev_names = 0, ev_bad = 0, keys = 0;
        char first[160] = "";
        for (i = 0; l != NULL && i < l->count; i++) {
            const sa1em_entry *e = &l->e[i];
            int32_t wd = -1;
            if (e->source == SA1_EMOTE_ROW) {
                order_bad += e->index != rows || extras != 0u || (e->flags & SA1_EMOTE_F_EXTRA) != 0u || e->frames != 0u;
                rows++;
            } else {
                order_bad += e->source != SA1_EMOTE_EXTRA || e->index != extras || !(e->flags & SA1_EMOTE_F_EXTRA);
                extras++;
            }
            for (j = 0; j < i; j++) {
                keys += l->e[j].source == e->source && l->e[j].index == e->index;
            }
            if (nt < 0 || (int)i >= nt || strcmp(e->name, T[i].name) != 0 ||
                (e->source == SA1_EMOTE_EXTRA && (e->frames != T[i].frames || e->motion != T[i].motion))) {
                tsv_bad++;
                if (!first[0]) {
                    snprintf(first, sizeof first, "entry %u %s vs the TSV's %s", (unsigned)i, e->name,
                             nt >= 0 && (int)i < nt ? T[i].name : "-");
                }
                continue;
            }
            for (j = 0; j < i && wd < 0; j++) {
                if (T[j].motion == T[i].motion) {
                    wd = (int32_t)j;
                }
            }
            if (e->dup_of != wd) {
                dup_bad++;
                if (!first[0]) {
                    snprintf(first, sizeof first, "entry %u %s: dup_of %d, the TSV's motion says %d", (unsigned)i, e->name,
                             (int)e->dup_of, (int)wd);
                }
            }
        }
        for (i = 0; v != NULL && i < v->count; i++) {
            const sa1ev_entry *e = &v->e[i];
            uint32_t has = 0;
            for (j = 0; j < i; j++) {
                ev_names += strcmp(v->e[j].name, e->name) == 0;
            }
            for (j = 0; j < e->num_events; j++) {
                has |= e->events[j] == e->event;
                ev_bad += j > 0 && e->events[j] <= e->events[j - 1];
            }
            ev_bad += !has || e->nodes != want[k].nodes || e->object != 0u || !(e->flags & SA1_EMOTE_F_EVENT) ||
                      e->file >= sa1ev_num_files || sa1ev_files[e->file].event != e->event ||
                      (sa1ev_files[e->file].cast & (1u << (uint32_t)want[k].kind)) == 0u || e->frames == 0u ||
                      (e->type != 3u && e->type != 7u) || e->lift < 0.0f || e->lift > 8.0f;
        }
        CHECK(l != NULL && v != NULL && rows == want[k].rows && extras == want[k].extras && nt == (int)(rows + extras) &&
                  v->count == want[k].events && order_bad == 0u && keys == 0u && tsv_bad == 0u && dup_bad == 0u &&
                  ev_names == 0u && ev_bad == 0u,
              "%s: %u rows and %u extras (the TSV's %d), %u cutscene animations on his/her %u-node body; %u order, %u key, %u "
              "name, %u dup_of mismatches; cutscene names unique (%u clashes), their fields (%u bad)%s%s",
              k_kinds[want[k].kind], (unsigned)rows, (unsigned)extras, nt, v != NULL ? (unsigned)v->count : 0u,
              (unsigned)want[k].nodes, (unsigned)order_bad, (unsigned)keys, (unsigned)tsv_bad, (unsigned)dup_bad,
              (unsigned)ev_names, (unsigned)ev_bad, first[0] ? "; first: " : "", first);
    }
    {
        /* the gate's answer through the public API, in a context with Eggman's and Tikal's character sets */
        sa1_context *c2 = NULL;
        sa1_host h;
        sa1_coords co;
        sa1_load_options lo;
        uint32_t n1 = 0, n4 = 0, get_bad = 0;
        sa1_status st = SA1_ERR_NOT_LOADED;
        sa1_host_defaults(&h);
        h.log = log_cb;
        h.log_level = SA1_LOG_WARN;
        if (sa1_init(&h, &c2) == SA1_OK) {
            memset(&co, 0, sizeof co);
            co.struct_size = sizeof co;
            sa1_coords_preset(SA1_COORDS_PRESET_NATIVE, &co);
            sa1_set_coords(c2, &co);
            memset(&lo, 0, sizeof lo);
            lo.struct_size = sizeof lo;
            lo.characters = (1u << SA1_CHAR_EGGMAN) | (1u << SA1_CHAR_TIKAL);
            lo.flags = SA1_LOAD_DEFAULT;
            st = sa1_load_disc(c2, g_gdi, &lo);
            if (!SA1_FAILED(st)) {
                n1 = sa1_emote_count(c2, SA1_CHAR_EGGMAN, SA1_EMOTE_FORM_NORMAL);
                n4 = sa1_emote_count(c2, SA1_CHAR_TIKAL, SA1_EMOTE_FORM_NORMAL);
                for (k = 0; k < 2u; k++) {
                    uint32_t n = k ? n4 : n1, base = sa1em_list_all(want[k].kind, 0)->count;
                    for (i = 0; i < n; i++) {
                        sa1_emote_info info;
                        memset(&info, 0, sizeof info);
                        info.struct_size = sizeof info;
                        get_bad += sa1_emote_get(c2, want[k].kind, SA1_EMOTE_FORM_NORMAL, i, &info) != SA1_OK ||
                                   info.label == NULL || info.label[0] != 0 ||
                                   info.source != (i < base ? sa1em_list_all(want[k].kind, 0)->e[i].source : SA1_EMOTE_EVENT);
                    }
                }
            }
            sa1_shutdown(c2);
        }
        CHECK(!SA1_FAILED(st) && n1 == (listed ? 47u : 0u) && n4 == (listed ? 45u : 0u) && get_bad == 0u &&
                  (sa1em_list_of(SA1_CHAR_TIKAL, 0) != NULL) == listed && (sa1ev_list_of(SA1_CHAR_EGGMAN) != NULL) == listed &&
                  (sa1ev_list_of(SA1_CHAR_TIKAL) != NULL) == listed,
              "step E's gate (%s): this archive %s - sa1_emote_count Eggman %u, Tikal %u (with their character sets; %u get "
              "mismatches); the four getters agree", hdr, listed ? "lists them (47 and 45)" : "does not list them yet (0 and 0)",
              (unsigned)n1, (unsigned)n4, (unsigned)get_bad);
    }
}

/* ---- T1 ev_catalogue ------------------------------------------------------------------------------------------------------- */
static void t_ev_catalogue(sa1_context *ctx)
{
    uint32_t k, total = 0, names_bad = 0, events_bad = 0, api_bad = 0, count_bad = 0, files_bad = 0, i, j;
    char counts[160] = "";
    printf("== T1 ev_catalogue: the cutscene animations' catalogue (per kind counts, unique names, events, files, the API)\n");
    for (k = 0; k < 6u; k++) {
        const sa1ev_list *l = sa1ev_list_of(k_ev_want[k].kind);
        uint32_t n = l != NULL ? l->count : 0u, base = base_count(ctx, k_ev_want[k].kind, SA1_EMOTE_FORM_NORMAL);
        uint32_t all = sa1_emote_count(ctx, k_ev_want[k].kind, SA1_EMOTE_FORM_NORMAL);
        size_t cl = strlen(counts);
        snprintf(counts + cl, sizeof counts - cl, "%s%s %u", k ? ", " : "", k_kinds[k_ev_want[k].kind], (unsigned)n);
        total += n;
        count_bad += n != k_ev_want[k].want || all != base + n;
        for (i = 0; i < n; i++) {
            const sa1ev_entry *e = &l->e[i];
            sa1_emote_info info;
            int has = 0;
            for (j = 0; j < i; j++) {
                names_bad += strcmp(l->e[j].name, e->name) == 0;
            }
            for (j = 0; j < e->num_events; j++) {
                has |= e->events[j] == e->event;
                events_bad += j > 0 && e->events[j] <= e->events[j - 1];
            }
            events_bad += !has || e->file >= sa1ev_num_files || sa1ev_files[e->file].event != e->event ||
                          sa1ev_file_of(e->event) != &sa1ev_files[e->file] || !(e->flags & SA1_EMOTE_F_EVENT);
            memset(&info, 0, sizeof info);
            info.struct_size = sizeof info;
            if (sa1_emote_get(ctx, k_ev_want[k].kind, SA1_EMOTE_FORM_NORMAL, base + i, &info) != SA1_OK ||
                info.source != SA1_EMOTE_EVENT || info.index != i || strcmp(info.internal_name, e->name) != 0 ||
                info.label == NULL || info.label[0] != 0 || info.emote_class != SA1_EMOTE_CLASS_EVENT ||
                info.flags != e->flags || info.frames != e->frames || info.event != e->event ||
                info.event_order != e->order || info.pace != e->pace || info.lift != e->lift ||
                info.num_events != e->num_events || info.events != e->events || info.dup_of != -1 ||
                info.play != (e->loop ? SA1_EMOTE_PLAY_LOOP : SA1_EMOTE_PLAY_ONCE) ||
                (info.cast & (1u << (uint32_t)k_ev_want[k].kind)) == 0u) {
                api_bad++;
            }
        }
    }
    for (i = 0; i < sa1ev_num_files; i++) {
        const sa1ev_file *f = &sa1ev_files[i];
        files_bad += strlen(f->sha1) != 40u || strspn(f->sha1, "0123456789abcdef") != 40u || f->image_size == 0u ||
                     f->image_size > (1u << 20) || f->prs_size == 0u || (i > 0 && f->event <= sa1ev_files[i - 1].event);
    }
    CHECK(total == 334u && count_bad == 0, "334 cutscene animations (%s), each list = its rows and extras + them", counts);
    CHECK(names_bad == 0 && events_bad == 0 && files_bad == 0,
          "names unique per kind (%u clashes); every event a file row, every events list ascending with its event (%u bad); "
          "%u file rows of 40-hex SHA-1, sizes, ascending (%u bad)", (unsigned)names_bad, (unsigned)events_bad,
          (unsigned)sa1ev_num_files, (unsigned)files_bad);
    CHECK(api_bad == 0, "sa1_emote_get gives them after the rows and extras: source 2, class 15, the table's fields, no "
          "label (%u bad)", (unsigned)api_bad);
    {
        int ix = ev_find(SA1_CHAR_SONIC, "ev0003_2");
        const sa1ev_entry *e = ix >= 0 ? &sa1ev_list_of(SA1_CHAR_SONIC)->e[ix] : NULL;
        CHECK(e != NULL && e->event == 3u && e->order == 2u && e->action == 0x0CB84D54u && e->motion == 0x0CB84D48u &&
                  e->frames == 30u && e->bytes == 6636u && fabsf(e->pace - 0.7f) < 1e-6f && e->lift > 1.5f && e->lift < 1.8f &&
                  e->loop && (e->flags & SA1_EMOTE_F_LIFTED) && !(e->flags & SA1_EMOTE_F_ROOT_MOVES),
              "the owner's example ev0003_2 (Sonic %d): EV0003 #2, NJS_ACTION 0CB84D54, motion 0CB84D48, 30 frames, 6,636 "
              "bytes, pace 0.7, lift %.2f, looped", ix, e ? (double)e->lift : 0.0);
    }
    CHECK(sa1_emote_count(ctx, SA1_CHAR_SUPER_SONIC, 0) == base_count(ctx, SA1_CHAR_SUPER_SONIC, 0) &&
              sa1_emote_count(ctx, SA1_CHAR_SONIC, SA1_EMOTE_FORM_SUPER) == base_count(ctx, SA1_CHAR_SONIC, SA1_EMOTE_FORM_SUPER) &&
              (sa1ev_list_of(SA1_CHAR_EGGMAN) != NULL) == et_listed() && (sa1ev_list_of(SA1_CHAR_TIKAL) != NULL) == et_listed(),
          "none for kind 8 and the General form; Eggman's and Tikal's %s (step E's gate, et_catalogue)",
          et_listed() ? "listed" : "not listed in this archive");
}

/* ---- round r1-fix-ev: no cutscene animation is a copy of its wheel's rows and extras --------------------------------------- */
/* FNV-1a of a motion's content as the generator's hash takes it (nbFrame, type and inp_fn, then per node and channel with
   keys: the node, the channel, the count and every key word); `rd` reads a word of the motion at an offset or address */
typedef uint32_t (*mot_rd_fn)(const void *src, uint32_t a);

static uint32_t mot_rd_world(const void *src, uint32_t a)
{
    return rdx32((const sa1g_world *)src, a);
}

static uint32_t mot_rd_block(const void *src, uint32_t a)
{
    const sa1em_motion_block *b = (const sa1em_motion_block *)src;
    return (uint64_t)a + 4u <= b->size ? sa1_rd32(b->data + a) : 0u;
}

static uint64_t mot_fnv(mot_rd_fn rd, const void *src, uint32_t mot, uint32_t nodes)
{
    uint64_t h = 1469598103934665603ull;
    uint32_t md = rd(src, mot), nf = (rd(src, mot + 8u) >> 16) & 0xFu, i, k, j, v[3];
    int b;
#define MOT_FNV(x) do { uint32_t x_ = (x); for (b = 0; b < 4; b++) { h ^= (x_ >> (8 * b)) & 0xFFu; h *= 1099511628211ull; } } while (0)
    MOT_FNV(rd(src, mot + 4u));
    MOT_FNV(rd(src, mot + 8u));
    if (nf < 1u || nf > 3u) {
        return 0;
    }
    for (i = 0; i < nodes; i++) {
        for (k = 0; k < nf; k++) {
            v[0] = rd(src, md + 8u * nf * i + 4u * k);
            v[1] = rd(src, md + 8u * nf * i + 4u * (nf + k));
            if (v[0] == 0u || v[1] == 0u) {
                continue;
            }
            MOT_FNV(i);
            MOT_FNV(k);
            MOT_FNV(v[1]);
            for (j = 0; j < 4u * v[1]; j++) {
                MOT_FNV(rd(src, v[0] + 4u * j));
            }
        }
    }
#undef MOT_FNV
    return h;
}

/* after every entry is loaded: per kind, in a world of it, the content of every loaded cutscene animation against the
   motions of the rows and extras its wheel offers on the main body; none equal (the verifier's finding: Knuckles had six) */
static void ev_no_copies(sa1_context *ctx)
{
    uint32_t k, i, j, compared = 0, entries = 0, copies = 0;
    char first[160] = "";
    for (k = 0; k < 6u; k++) {
        int32_t kind = k_ev_want[k].kind;
        const sa1ev_list *l = sa1ev_list_of(kind);
        uint32_t base = base_count(ctx, kind, SA1_EMOTE_FORM_NORMAL), nodes = l->e[0].nodes, ng = 0;
        uint32_t body0 = sa1ev_body(kind, 0) & 0x1FFFFFFFu;
        uint64_t *gh = (uint64_t *)calloc(base + 1u, sizeof(uint64_t));
        sa1_character_id id = mk(ctx, kind, 0.5f, 0);
        sa1g_world *w;
        run(ctx, id, 8);
        w = sa1_character_world(ctx, id);
        for (i = 0; gh != NULL && w != NULL && i < base; i++) {
            sa1_emote_info in;
            uint32_t obj = 0, mot = 0;
            memset(&in, 0, sizeof in);
            in.struct_size = sizeof in;
            if (sa1_emote_get(ctx, kind, SA1_EMOTE_FORM_NORMAL, i, &in) != SA1_OK) {
                continue;
            }
            drawn_of(w, kind, &in, &obj, &mot);
            if (obj != body0 || mot == 0u) {
                continue;
            }
            gh[ng++] = mot_fnv(mot_rd_world, w, mot | 0x0C000000u, nodes);
        }
        compared += ng;
        for (i = 0; gh != NULL && i < l->count; i++) {
            sa1_status bs = SA1_OK;
            const sa1em_motion_block *b = sa1ev_block(ctx, kind, i, &bs, NULL, 0);
            uint64_t eh;
            if (b == NULL) {
                continue;
            }
            entries++;
            eh = mot_fnv(mot_rd_block, b, 0u, b->nodes);
            for (j = 0; j < ng; j++) {
                if (gh[j] != 0u && gh[j] == eh) {
                    copies++;
                    if (!first[0]) {
                        snprintf(first, sizeof first, "%s %s", k_kinds[kind], l->e[i].name);
                    }
                    break;
                }
            }
        }
        free(gh);
        sa1_character_destroy(ctx, id);
    }
    CHECK(entries == 334u && compared > 0u && copies == 0u,
          "in a world of each kind, none of the %u loaded cutscene animations is a copy of the %u rows and extras its wheel "
          "offers on the main body (%u copies%s%s)", (unsigned)entries, (unsigned)compared, (unsigned)copies,
          first[0] ? "; first: " : "", first);
}
/* ---- T2 ev_loader ---------------------------------------------------------------------------------------------------------- */
/* a second context's file callback: 0 passes, 1 flips the byte after the signature (one cutscene file's first 32 bytes, read
   from the disc at test time, kept in memory only), 2 fails the read that holds it */
static struct {
    uint8_t sig[32];
    int mode;
    uint32_t hits;
} g_evcb;

static int32_t ev_cb_read(void *user, void *file, uint64_t off, void *buf, size_t size)
{
    int32_t r = sa1_stdio_read(user, file, off, buf, size);
    if (r == 0 && g_evcb.mode != 0 && size >= sizeof g_evcb.sig + 1u) {
        const uint8_t *b = (const uint8_t *)buf;
        size_t i;
        for (i = 0; i + sizeof g_evcb.sig < size; i++) {
            if (b[i] == g_evcb.sig[0] && memcmp(b + i, g_evcb.sig, sizeof g_evcb.sig) == 0) {
                g_evcb.hits++;
                if (g_evcb.mode == 2) {
                    return -1;
                }
                ((uint8_t *)buf)[i + sizeof g_evcb.sig] ^= 0x5Au;
                break;
            }
        }
    }
    return r;
}

static int ev_ctx(sa1_context **out, int callbacks)
{
    sa1_host h;
    sa1_coords co;
    sa1_load_options lo;
    sa1_context *c = NULL;
    sa1_host_defaults(&h);
    h.log = log_cb;
    h.log_level = SA1_LOG_DEBUG;
    if (callbacks) {
        h.file_open = sa1_stdio_open;
        h.file_size = sa1_stdio_size;
        h.file_read = ev_cb_read;
        h.file_close = sa1_stdio_close;
    }
    if (sa1_init(&h, &c) != SA1_OK) {
        return -1;
    }
    memset(&co, 0, sizeof co);
    co.struct_size = sizeof co;
    sa1_coords_preset(SA1_COORDS_PRESET_NATIVE, &co);
    sa1_set_coords(c, &co);
    memset(&lo, 0, sizeof lo);
    lo.struct_size = sizeof lo;
    lo.characters = (1u << SA1_CHAR_SONIC) | (1u << SA1_CHAR_TAILS) | (1u << SA1_CHAR_BIG);
    lo.flags = SA1_LOAD_DEFAULT;
    if (SA1_FAILED(sa1_load_disc(c, g_gdi, &lo)) || scene(c) != 0) {
        sa1_shutdown(c);
        return -1;
    }
    *out = c;
    return 0;
}

typedef struct ev_job {
    sa1_context *ctx;
    int reverse;
    int32_t kinds[2];
    uint32_t fails;
} ev_job;

#if defined(_WIN32)
static DWORD WINAPI ev_thread(LPVOID arg)
#else
static void *ev_thread(void *arg)
#endif
{
    ev_job *j = (ev_job *)arg;
    uint32_t k, i;
    for (k = 0; k < 2u; k++) {
        const sa1ev_list *l = sa1ev_list_of(j->kinds[k]);
        for (i = 0; l != NULL && i < l->count; i++) {
            uint32_t ix = j->reverse ? l->count - 1u - i : i;
            j->fails += sa1_emote_event_load(j->ctx, j->kinds[k], ix) != SA1_OK;
        }
    }
#if defined(_WIN32)
    return 0;
#else
    return NULL;
#endif
}

static void t_ev_loader(sa1_context *ctx)
{
    uint32_t k, i, fails = 0, notready = 0, loaded = 0, bytes = 0;
    double t0;
    printf("== T2 ev_loader: every cutscene animation loads (SHA-1, bounds); an altered or unreadable file; two threads\n");
    /* round 1.0.0-beta2: Eggman's and Tikal's too once step E's gate lists them (their entries share 10 cutscene files with
       the six, and the loader reads every kind's entries of a file at once) */
    const int32_t kinds[8] = { SA1_CHAR_SONIC, SA1_CHAR_TAILS, SA1_CHAR_KNUCKLES, SA1_CHAR_AMY, SA1_CHAR_GAMMA, SA1_CHAR_BIG,
                               SA1_CHAR_EGGMAN, SA1_CHAR_TIKAL };
    const uint32_t nk = et_listed() ? 8u : 6u, want = et_listed() ? 390u : 334u;
    t0 = tu_now_ms();
    for (k = 0; k < nk; k++) {
        const sa1ev_list *l = sa1ev_list_of(kinds[k]);
        for (i = 0; i < l->count; i++) {
            fails += sa1_emote_event_load(ctx, kinds[k], i) != SA1_OK;
        }
    }
    for (k = 0; k < nk; k++) {
        const sa1ev_list *l = sa1ev_list_of(kinds[k]);
        for (i = 0; i < l->count; i++) {
            notready += sa1_emote_event_ready(ctx, kinds[k], i) != 1;
        }
    }
    sa1ev_stats(ctx, &loaded, &bytes);
    CHECK(fails == 0 && notready == 0 && loaded == want,
          "all %u load from the GDI in %.0f ms (%u failed, %u not ready; the cache holds %u, %u bytes)", (unsigned)want,
          tu_now_ms() - t0, (unsigned)fails, (unsigned)notready, (unsigned)loaded, (unsigned)bytes);
    ev_no_copies(ctx);     /* round r1-fix-ev */
    CHECK(sa1_emote_event_load(ctx, SA1_CHAR_EGGMAN, sa1ev_list_all(SA1_CHAR_EGGMAN)->count) == SA1_ERR_INVALID_ARGUMENT &&
              sa1_emote_event_load(ctx, SA1_CHAR_SONIC, 80) == SA1_ERR_INVALID_ARGUMENT &&
              sa1_emote_event_ready(ctx, SA1_CHAR_TIKAL, sa1ev_list_all(SA1_CHAR_TIKAL)->count) == SA1_ERR_INVALID_ARGUMENT &&
              (et_listed() || (sa1_emote_event_load(ctx, SA1_CHAR_EGGMAN, 0) == SA1_ERR_INVALID_ARGUMENT &&
                               sa1_emote_event_ready(ctx, SA1_CHAR_TIKAL, 0) == SA1_ERR_INVALID_ARGUMENT)),
          "an index past Eggman's, Sonic's and Tikal's lists%s: SA1_ERR_INVALID_ARGUMENT",
          et_listed() ? "" : " (and any of theirs while step E's gate is closed)");
    {
        /* an altered file and an unreadable one, through a second context's file callback */
        sa1_context *c2 = NULL;
        sa1_disc disc;
        uint8_t *raw = NULL;
        uint32_t rawn = 0, logs0;
        int ix = ev_find(SA1_CHAR_SONIC, "ev0003_2"), iy = ev_find(SA1_CHAR_SONIC, "ev0001_1");
        sa1_status s1 = SA1_OK, s1b = SA1_OK, s2 = SA1_OK, s3 = SA1_OK, s4 = SA1_OK;
        int32_t r1 = 0, r2 = 0;
        char before[512], after[512];
        int same_err = 0;
        memset(&g_evcb, 0, sizeof g_evcb);
        memset(&disc, 0, sizeof disc);
        if (sa1_disc_open(ctx, g_gdi, &disc) == SA1_OK) {
            if (sa1_disc_read_file(&disc, "SONICADV/EV0003.PRS", &raw, &rawn) == SA1_OK && rawn > 64u) {
                memcpy(g_evcb.sig, raw, sizeof g_evcb.sig);
            }
            sa1_disc_close(&disc);
        }
        sa1_mem_free(ctx, raw);
        if (ev_ctx(&c2, 1) != 0 || ix < 0 || iy < 0) {
            CHECK(0, "a second context with a file callback");
        } else {
            sa1_emote dummy;
            memset(&dummy, 0, sizeof dummy);
            dummy.struct_size = sizeof dummy;
            dummy.count = 1;
            sa1_character_emote(c2, 0x7FFF, &dummy);       /* a known last error ("no character ...") */
            snprintf(before, sizeof before, "%s", sa1_last_error(c2));
            g_logcap = 1;
            logs0 = g_log_error + g_log_warn + g_log_other;
            g_evcb.mode = 1;
            s1 = sa1_emote_event_load(c2, SA1_CHAR_SONIC, (uint32_t)ix);
            g_evcb.mode = 0;
            s1b = sa1_emote_event_load(c2, SA1_CHAR_SONIC, (uint32_t)ix);  /* kept: a clean read does not undo it */
            r1 = sa1_emote_event_ready(c2, SA1_CHAR_SONIC, (uint32_t)ix);
            snprintf(after, sizeof after, "%s", sa1_last_error(c2));
            same_err = strcmp(before, after) == 0;
            CHECK(s1 == SA1_ERR_BAD_HASH && s1b == SA1_ERR_BAD_HASH && r1 == SA1_ERR_BAD_HASH && g_evcb.hits >= 1u &&
                      g_log_error + g_log_warn + g_log_other == logs0 && same_err,
                  "one byte of EV0003.PRS changed (the file callback, %u reads hit): %s, kept (%s, ready %d); nothing logged, "
                  "sa1_last_error as it was (\"%s\")", (unsigned)g_evcb.hits, sa1_status_string(s1), sa1_status_string(s1b),
                  (int)r1, after);
            /* an unreadable file: SA1_ERR_IO, not kept; the next clean read loads it */
            {
                const sa1ev_entry *ey = &sa1ev_list_of(SA1_CHAR_SONIC)->e[iy];
                uint8_t *raw2 = NULL;
                uint32_t raw2n = 0;
                char path[40];
                snprintf(path, sizeof path, "SONICADV/EV%04X.PRS", (unsigned)ey->event);
                memset(&disc, 0, sizeof disc);
                if (sa1_disc_open(ctx, g_gdi, &disc) == SA1_OK) {
                    if (sa1_disc_read_file(&disc, path, &raw2, &raw2n) == SA1_OK && raw2n > 64u) {
                        memcpy(g_evcb.sig, raw2, sizeof g_evcb.sig);
                    }
                    sa1_disc_close(&disc);
                }
                sa1_mem_free(ctx, raw2);
                g_evcb.hits = 0;
                g_evcb.mode = 2;
                s2 = sa1_emote_event_load(c2, SA1_CHAR_SONIC, (uint32_t)iy);
                r2 = sa1_emote_event_ready(c2, SA1_CHAR_SONIC, (uint32_t)iy);
                g_evcb.mode = 0;
                s3 = sa1_emote_event_load(c2, SA1_CHAR_SONIC, (uint32_t)iy);
                /* round r1-fix-ev (the verifier's finding): the failed read leaves sa1_last_error as it was too */
                snprintf(after, sizeof after, "%s", sa1_last_error(c2));
                CHECK(s2 == SA1_ERR_IO && r2 == 0 && s3 == SA1_OK && g_evcb.hits >= 1u &&
                          g_log_error + g_log_warn + g_log_other == logs0 && strcmp(before, after) == 0,
                      "%s unreadable: %s, not kept (ready %d), then read: %s; nothing logged, sa1_last_error as it was "
                      "(\"%s\")", path, sa1_status_string(s2), (int)r2, sa1_status_string(s3), after);
            }
            g_logcap = 0;
            {
                /* the game thread's call reports the kept reason */
                sa1_character_id id = mk(c2, SA1_CHAR_SONIC, 0.5f, 0);
                run(c2, id, 8);
                s4 = emote_ev(c2, id, (uint32_t)ix, SA1_EMOTE_PLAY_DEFAULT, 0, 0.0f);
                CHECK(s4 == SA1_ERR_BAD_HASH && strstr(sa1_last_error(c2), "does not match the US 1.005 disc") != NULL,
                      "sa1_character_emote of it: %s \"%s\" (on the calling thread)", sa1_status_string(s4),
                      sa1_last_error(c2));
                sa1_character_destroy(c2, id);
            }
            sa1_unload_disc(c2);
            CHECK(c2->emote_ev == NULL && sa1_emote_event_ready(c2, SA1_CHAR_SONIC, (uint32_t)iy) == 0 &&
                      sa1_emote_event_load(c2, SA1_CHAR_SONIC, (uint32_t)iy) == SA1_ERR_NOT_LOADED,
                  "sa1_unload_disc frees the cache; without a disc: not loaded");
            sa1_shutdown(c2);
        }
    }
    {
        /* two threads loading the same and different entries at once: no race, one copy each */
        sa1_context *c3 = NULL;
        ev_job j[2];
        int t;
        uint8_t used[256];
        uint32_t want = 0, wbytes = 0, kk;
#if defined(_WIN32)
        HANDLE th[2];
#else
        pthread_t th[2];
#endif
        if (ev_ctx(&c3, 0) != 0) {
            CHECK(0, "a third context");
            return;
        }
        memset(j, 0, sizeof j);
        j[0].ctx = j[1].ctx = c3;
        j[0].kinds[0] = SA1_CHAR_SONIC;
        j[0].kinds[1] = SA1_CHAR_TAILS;
        j[1].kinds[0] = SA1_CHAR_SONIC;
        j[1].kinds[1] = SA1_CHAR_BIG;
        j[1].reverse = 1;
        for (t = 0; t < 2; t++) {
#if defined(_WIN32)
            th[t] = CreateThread(NULL, 0, ev_thread, &j[t], 0, NULL);
#else
            pthread_create(&th[t], NULL, ev_thread, &j[t]);
#endif
        }
        for (t = 0; t < 2; t++) {
#if defined(_WIN32)
            WaitForSingleObject(th[t], INFINITE);
            CloseHandle(th[t]);
#else
            pthread_join(th[t], NULL);
#endif
        }
        memset(used, 0, sizeof used);
        for (kk = 0; kk < 3u; kk++) {
            int32_t kind = kk == 0 ? SA1_CHAR_SONIC : kk == 1 ? SA1_CHAR_TAILS : SA1_CHAR_BIG;
            const sa1ev_list *l = sa1ev_list_of(kind);
            for (i = 0; i < l->count; i++) {
                used[l->e[i].file] = 1;
            }
        }
        for (k = 0; k < (et_listed() ? 8u : 6u); k++) {     /* round 1.0.0-beta2: Eggman's and Tikal's once listed */
            const sa1ev_list *l = sa1ev_list_of(k < 6u ? k_ev_want[k].kind : k == 6u ? SA1_CHAR_EGGMAN : SA1_CHAR_TIKAL);
            for (i = 0; i < l->count; i++) {
                if (used[l->e[i].file]) {
                    want++;
                    wbytes += l->e[i].bytes;
                }
            }
        }
        sa1ev_stats(c3, &loaded, &bytes);
        CHECK(j[0].fails == 0 && j[1].fails == 0 && loaded == want && bytes == wbytes,
              "two threads (Sonic and Tails / Sonic backwards and Big) at once: %u + %u failed; %u entries kept (want %u: "
              "every entry of the files they read, once), %u bytes (want %u)", (unsigned)j[0].fails, (unsigned)j[1].fails,
              (unsigned)loaded, (unsigned)want, (unsigned)bytes, (unsigned)wbytes);
        sa1_shutdown(c3);
    }
}

/* ---- T3 ev_play_all -------------------------------------------------------------------------------------------------------- */
/* the item speed that plays an entry in at most about 60 pairs (the advance per pair is pace x speed: emotes_ev.md 2.5) */
static float ev_speed_for(const sa1ev_entry *e)
{
    float s = (float)e->frames / ((e->pace > 0.0f ? e->pace : 1.0f) * 60.0f);
    return s <= 1.0f ? 0.0f : (s > 16.0f ? 16.0f : s);
}

static void t_ev_play_all(sa1_context *ctx)
{
    uint32_t k;
    printf("== T3 ev_play_all: every cutscene animation plays in a world of its kind to its end (looped: 40 pairs)\n");
    for (k = 0; k < 6u; k++) {
        int32_t kind = k_ev_want[k].kind;
        const sa1ev_list *l = sa1ev_list_of(kind);
        sa1_character_id id = mk(ctx, kind, 0.5f, 0);
        sa1g_world *w;
        uint32_t i, ok = 0, bad = 0, late = 0, notslab = 0, pace_bad = 0, grow_bad = 0, heap0, heap1, leaks = 0;
        size_t ext0 = 0, ext1 = 0;
        char first_bad[200] = "";
        if (!id || run(ctx, id, 60) != 0) {
            CHECK(0, "%s: world", k_kinds[kind]);
            continue;
        }
        w = sa1_character_world(ctx, id);
        {
            /* a row first: the emote layer's own state and the bridge's block exist before the first cutscene animation, so
               what that one adds to segment 0x18 is its two slabs alone */
            sa1_emote_info r0;
            memset(&r0, 0, sizeof r0);
            r0.struct_size = sizeof r0;
            sa1_emote_get(ctx, kind, SA1_EMOTE_FORM_NORMAL, 0, &r0);
            emote_row_ready(ctx, 0, id, r0.index, SA1_EMOTE_PLAY_ONCE, SA1_EMOTE_NO_TRAIL, NULL);
            run(ctx, id, 12);
            sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_NOW);
            run(ctx, id, 30);
        }
        heap0 = heap_total(w);
        ext0 = w->ext_used;
        for (i = 0; i < l->count; i++) {
            const sa1ev_entry *e = &l->e[i];
            float sp = ev_speed_for(e), per = e->pace * (sp > 0.0f ? sp : 1.0f), last = -1.0f;
            uint32_t pairs, maxp, checked = 0, hb = heap_total(w);
            int faulted = 0, ended = 0;
            sa1_status st;
            sa1_emote_event_load(ctx, kind, i);
            st = emote_ev_ready(ctx, id, i, SA1_EMOTE_PLAY_DEFAULT, SA1_EMOTE_NO_TRAIL, sp);
            if (st != SA1_OK) {
                bad++;
                if (!first_bad[0]) {
                    snprintf(first_bad, sizeof first_bad, "%s: %s (%s)", e->name, sa1_status_string(st), sa1_last_error(ctx));
                }
                continue;
            }
            maxp = e->loop ? 40u : (uint32_t)ceilf((float)e->frames / per) + 8u + 12u;
            for (pairs = 0; pairs < maxp + 30u; pairs++) {
                sa1_state_ex x;
                if (tick(ctx, id, 0, 0, 0) != 0) {
                    faulted = 1;
                    break;
                }
                if (ext1 == 0 && w->ext_used != ext0) {
                    ext1 = w->ext_used;   /* the first EVENT emote's slabs */
                }
                xstate(ctx, id, &x);
                if (pairs >= 12u && x.emote_state == SA1_EMOTE_STATE_PLAYING && checked < 3u) {
                    uint32_t m = qhead_motion(w);
                    qhead_t q;
                    qhead(w, &q);
                    if (m == 0 || ((m >> 24) & 31u) != SA1G_SEG_EXT || rdx32(w, m + 4u) != e->frames) {
                        notslab++;
                    } else if (last >= 0.0f && q.frame > last && fabsf((q.frame - last) - per) > 1e-3f * (1.0f + per)) {
                        pace_bad++;
                        if (!first_bad[0]) {
                            snprintf(first_bad, sizeof first_bad, "%s: %.4f frames a pair (planned %.4f)", e->name,
                                     (double)(q.frame - last), (double)per);
                        }
                    }
                    last = q.frame;
                    checked++;
                }
                if (x.emote_state == SA1_EMOTE_STATE_NONE && pairs > 0) {
                    ended = 1;
                    break;
                }
                if (e->loop && pairs + 1u >= maxp) {
                    break;
                }
            }
            if (faulted) {
                bad++;
                if (!first_bad[0]) {
                    snprintf(first_bad, sizeof first_bad, "%s: world fault", e->name);
                }
                sa1_character_destroy(ctx, id);
                id = mk(ctx, kind, 0.5f, 0);
                run(ctx, id, 8);
                w = sa1_character_world(ctx, id);
                heap0 = heap_total(w);
                ext0 = w->ext_used;
                ext1 = 0;
                continue;
            }
            if (e->loop) {
                sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_NOW);
                run(ctx, id, 2);
            } else if (!ended) {
                late++;
                if (!first_bad[0]) {
                    snprintf(first_bad, sizeof first_bad, "%s: still playing after %u pairs", e->name, (unsigned)pairs);
                }
                sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_NOW);
                run(ctx, id, 2);
            }
            if (heap_total(w) < hb) {
                leaks++;
                if (g_verbose || leaks <= 3u) {
                    qhead_t q;
                    qhead(w, &q);
                    printf("  note  %s: the game heap's free total %u -> %u (%s, %u frames, pace %.3f, speed %.3f; queue node %08X)\n",
                           e->name, (unsigned)hb, (unsigned)heap_total(w), e->loop ? "loop" : "once", (unsigned)e->frames,
                           (double)e->pace, (double)sp, (unsigned)q.node);
                }
            }
            ok++;
        }
        run(ctx, id, 4);
        heap1 = heap_total(w);
        grow_bad = ext1 == 0 || ext1 - ext0 < 2u * SA1EM_SLAB_SIZE || ext1 - ext0 > 2u * SA1EM_SLAB_SIZE + 64u ||
                   w->ext_used != ext1;
        CHECK(bad == 0 && late == 0 && notslab == 0 && pace_bad == 0 && !grow_bad && leaks == 0,
              "%s: %u of %u played (%u failed, %u late); the queue head's motion in segment 0x18 (%u not), frames a pair = "
              "pace x speed (%u off); segment 0x18 grew once by %u bytes: two slabs (then %s); the game heap's free total "
              "after each end as before its start (%u lower; over the whole run %u -> %u, the world's own tasks included)%s%s",
              k_kinds[kind], (unsigned)ok, (unsigned)l->count, (unsigned)bad, (unsigned)late, (unsigned)notslab,
              (unsigned)pace_bad, (unsigned)(ext1 - ext0), w->ext_used == ext1 ? "no more" : "more", (unsigned)leaks,
              (unsigned)heap0, (unsigned)heap1, first_bad[0] ? "; first: " : "", first_bad);
        sa1_character_destroy(ctx, id);
    }
}

/* ---- T4 ev_identity -------------------------------------------------------------------------------------------------------- */
static void t_ev_identity(sa1_context *ctx)
{
    sa1_character_id ia = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0), ib = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0);
    const sa1ev_list *l = sa1ev_list_of(SA1_CHAR_SONIC);
    uint32_t p, k = 0, accepted = 0, emoting = 0;
    int first = -1;
    sa1em_world_info wi;
    printf("== T4 ev_identity: two Sonic worlds, 1,300 pairs of the same input, B plays 20 cutscene animations (input "
           "cancels)\n");
    if (!ia || !ib) {
        CHECK(0, "worlds");
        return;
    }
    for (p = 0; p < 1300; p++) {
        float sy = 0.0f;
        uint32_t bt = 0;
        snap_t sa, sb;
        sa1_state_ex xb;
        uint32_t phase = p % 60u;
        if (p >= 20u && k < 20u && phase == 20u % 60u + 0u) {
            uint32_t ix = (k * 7u) % l->count;
            sa1_emote_event_load(ctx, SA1_CHAR_SONIC, ix);
            if (emote_ev(ctx, ib, ix, SA1_EMOTE_PLAY_LOOP, 0, 0.0f) == SA1_OK) {
                accepted++;
            }
            k++;
        }
        if ((k & 1u) && phase >= 50u && phase < 54u) {
            sy = 1.0f;          /* a short run: the input cancels B's animation */
        }
        if (p == 700u) {
            bt = SA1_BUTTON_JUMP;
        }
        if (tick(ctx, ia, 0, sy, bt) != 0 || tick(ctx, ib, 0, sy, bt) != 0) {
            break;
        }
        xstate(ctx, ib, &xb);
        emoting += xb.emote_state != SA1_EMOTE_STATE_NONE;
        snap(ctx, ia, &sa);
        snap(ctx, ib, &sb);
        if (first < 0 && !snap_eq(&sa, &sb)) {
            first = (int)p;
            printf("  first difference at pair %u: A mode %d act %d | B mode %d act %d\n", (unsigned)p, (int)sa.mode,
                   (int)sa.action, (int)sb.mode, (int)sb.action);
        }
    }
    winfo(ctx, ib, &wi);
    CHECK(first < 0, "position, speed, mode, action, flags, rings and rand identical in all 1,300 pairs");
    CHECK(accepted >= 18u && emoting >= 600u && wi.cancels_input >= 5u,
          "B: %u cutscene animations accepted (of %u asked), %u pairs emoting, %u cancels by input", (unsigned)accepted,
          (unsigned)k, (unsigned)emoting, (unsigned)wi.cancels_input);
    sa1_character_destroy(ctx, ia);
    sa1_character_destroy(ctx, ib);
}

/* ---- T5 ev_copy ------------------------------------------------------------------------------------------------------------ */
/* the drawn motion is the disc's: for 30 sampled entries the queue head's motion in the world (its header and every node's
   channels, key by key) equals the cutscene image's NJS_MOTION, read and unpacked here from the disc */
static void t_ev_copy(sa1_context *ctx)
{
    uint32_t n = 0, same = 0, k, i, step = 0;
    char first_bad[160] = "";
    printf("== T5 ev_copy: 30 sampled entries - the world's copy of the motion equals the disc's image, key by key\n");
    for (k = 0; k < 6u && n < 30u; k++) {
        int32_t kind = k_ev_want[k].kind;
        const sa1ev_list *l = sa1ev_list_of(kind);
        sa1_character_id id = mk(ctx, kind, 0.5f, 0);
        sa1g_world *w;
        run(ctx, id, 8);
        w = sa1_character_world(ctx, id);
        for (i = step % 11u; i < l->count && n < 30u; i += 11u) {
            const sa1ev_entry *e = &l->e[i];
            const sa1ev_file *f = &sa1ev_files[e->file];
            sa1_disc disc;
            uint8_t *raw = NULL, *img = NULL;
            uint32_t rawn = 0, imgn = 0, m, md_img, nf, node, c, ok = 1;
            char path[40];
            n++;
            sa1_emote_event_load(ctx, kind, i);
            if (emote_ev_ready(ctx, id, i, SA1_EMOTE_PLAY_LOOP, 0, 0.0f) != SA1_OK) {
                continue;
            }
            run(ctx, id, 12);          /* past the bridge */
            m = qhead_motion(w);
            snprintf(path, sizeof path, "SONICADV/EV%04X.PRS", (unsigned)f->event);
            memset(&disc, 0, sizeof disc);
            if (m == 0 || sa1_disc_open(ctx, g_gdi, &disc) != SA1_OK) {
                continue;
            }
            if (sa1_disc_read_file(&disc, path, &raw, &rawn) == SA1_OK) {
                sa1_prs_decompress(ctx, raw, rawn, 1u << 20, &img, &imgn);
            }
            sa1_disc_close(&disc);
            sa1_mem_free(ctx, raw);
            if (img == NULL) {
                continue;
            }
#define IMG32(a) sa1_rd32(img + (((a) & 0x1FFFFFFFu) - 0x0CB80000u))
            md_img = IMG32(e->motion);
            nf = IMG32(e->motion + 8u) >> 16 & 0xFu;
            ok = rdx32(w, m + 4u) == IMG32(e->motion + 4u) && rdx32(w, m + 8u) == IMG32(e->motion + 8u);
            for (node = 0; node < e->nodes && ok; node++) {
                for (c = 0; c < nf && ok; c++) {
                    uint32_t pi = IMG32(md_img + 8u * nf * node + 4u * c), ni = IMG32(md_img + 8u * nf * node + 4u * (nf + c));
                    uint32_t mdw = rdx32(w, m), pw = rdx32(w, mdw + 8u * nf * node + 4u * c), nw = rdx32(w, mdw + 8u * nf * node + 4u * (nf + c));
                    uint32_t q;
                    if (ni != nw || ((pi == 0) != (pw == 0))) {
                        ok = 0;
                        break;
                    }
                    for (q = 0; pi != 0 && q < 4u * ni && ok; q++) {
                        ok = rdx32(w, pw + 4u * q) == IMG32(pi + 4u * q);
                    }
                }
            }
#undef IMG32
            sa1_mem_free(ctx, img);
            same += ok;
            if (!ok && !first_bad[0]) {
                snprintf(first_bad, sizeof first_bad, "%s differs", e->name);
            }
            sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_NOW);
            run(ctx, id, 2);
        }
        step++;
        sa1_character_destroy(ctx, id);
    }
    CHECK(n == 30u && same == 30u, "%u of %u sampled copies equal the disc's motion (header, per-node table, keys)%s%s",
          (unsigned)same, (unsigned)n, first_bad[0] ? "; " : "", first_bad);
}

/* ---- C4 ev_matrix (round 1.0.0-beta2, b2-gen; emotes_ev.md 10.1 T5, plan100b2/r2 section 3 C4) ----------------------------
   The plan's T5: the drawn body's node matrices against an independent forward kinematics written here (never sa1_pose.c):
   the body's NJS_OBJECT tree read from the world (evalflags, model, pos, ang, scl, child, sibling), every node's local
   matrix T(pos) Rz Ry Rx S(scl) (NJD_EVAL_ZXY_ANG: T Ry Rx Rz S; the Ninja SDK's documented order, angles 0x10000 a turn),
   the copied motion's keys (the world's slab copy at the queue head: T5 ev_copy checks it is the disc's) at the queue's
   frame, a channel without keys taking the node's own values. As the game's motion player does (READ sadc
   src/1st_read/code_8C03FDC0.c func_8C03FE60, code_8C03FF90.c func_8C0400A0 / _0400F8 / _040150 / _0401A8): every node is
   translated, turned and scaled whatever its NJD_EVAL_UNIT_* bits say, and the ROOT's NJD_EVAL_ZXY_ANG picks the turn order
   of the whole tree. Each tree node whose model the game drew in the last pair
   (the capture records, sa1_character_capture: the model's guest address and its model -> SA1 world matrix) is compared
   relative to the first such node, so the character's place, turn and the host's axes cancel. The emote is played once
   and held (SA1_EMOTE_HOLD) so the drawn frame is the queue's (nbFrame - 1, a fixed frame). The display's own models
   (not in the tree) are not compared. Within 1e-4 (rotation terms; translations relative to max(1, |t|)). */
typedef struct fk_node {
    uint32_t model, flags;
    int32_t parent;
    float pos[3], scl[3];
    int32_t ang[3];
} fk_node;

#define FK_MAX 128u

static void fk_walk(const sa1g_world *w, uint32_t a, int32_t parent, fk_node *out, uint32_t *n, int depth)
{
    while (a != 0u && *n < FK_MAX && depth < 64) {
        uint32_t i = (*n)++, k, ch;
        fk_node *nd = &out[i];
        nd->flags = rdx32(w, a);
        nd->model = rdx32(w, a + 4u) & 0x1FFFFFFFu;
        nd->parent = parent;
        for (k = 0; k < 3u; k++) {
            nd->pos[k] = rdfx(w, a + 8u + 4u * k);
            nd->ang[k] = (int32_t)rdx32(w, a + 0x14u + 4u * k);
            nd->scl[k] = rdfx(w, a + 0x20u + 4u * k);
        }
        ch = rdx32(w, a + 0x2Cu);
        if (ch != 0u) {
            fk_walk(w, ch, (int32_t)i, out, n, depth + 1);
        }
        a = rdx32(w, a + 0x30u);
    }
}

/* a channel's value at `f` (keys of 16 bytes: the frame, then 3 floats or 3 angles); 0: no keys */
static int fk_key(const sa1g_world *w, uint32_t p, uint32_t n, float f, int is_ang, double v[3])
{
    uint32_t j, k;
    if (p == 0u || n == 0u) {
        return 0;
    }
    for (j = 0; j + 1u < n && (float)rdx32(w, p + 16u * (j + 1u)) <= f; j++) {
    }
    for (k = 0; k < 3u; k++) {
        uint32_t a0 = rdx32(w, p + 16u * j + 4u + 4u * k);
        double x0 = is_ang ? (double)(int32_t)a0 : (double)rdfx(w, p + 16u * j + 4u + 4u * k), x1 = x0, t = 0.0;
        float f0 = (float)rdx32(w, p + 16u * j);
        if (j + 1u < n && f > f0) {
            float f1 = (float)rdx32(w, p + 16u * (j + 1u));
            x1 = is_ang ? (double)(int32_t)rdx32(w, p + 16u * (j + 1u) + 4u + 4u * k) : (double)rdfx(w, p + 16u * (j + 1u) + 4u + 4u * k);
            t = (double)(f - f0) / (double)(f1 - f0);
        }
        v[k] = x0 + (x1 - x0) * t;
    }
    return 1;
}

static void fk_mul(const double a[12], const double b[12], double r[12])
{
    int i, j;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 4; j++) {
            r[4 * i + j] = a[4 * i] * b[j] + a[4 * i + 1] * b[4 + j] + a[4 * i + 2] * b[8 + j] + (j == 3 ? a[4 * i + 3] : 0.0);
        }
    }
}

/* r = inv(a) * b for 3x4 affine matrices (column vectors) */
static int fk_rel(const double a[12], const double b[12], double r[12])
{
    double m[9], det, iv[12];
    int i, j;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            m[3 * i + j] = a[4 * i + j];
        }
    }
    det = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
    if (fabs(det) < 1e-12) {
        return 0;
    }
    iv[0] = (m[4] * m[8] - m[5] * m[7]) / det;
    iv[1] = (m[2] * m[7] - m[1] * m[8]) / det;
    iv[2] = (m[1] * m[5] - m[2] * m[4]) / det;
    iv[4] = (m[5] * m[6] - m[3] * m[8]) / det;
    iv[5] = (m[0] * m[8] - m[2] * m[6]) / det;
    iv[6] = (m[2] * m[3] - m[0] * m[5]) / det;
    iv[8] = (m[3] * m[7] - m[4] * m[6]) / det;
    iv[9] = (m[1] * m[6] - m[0] * m[7]) / det;
    iv[10] = (m[0] * m[4] - m[1] * m[3]) / det;
    for (i = 0; i < 3; i++) {
        iv[4 * i + 3] = -(iv[4 * i] * a[3] + iv[4 * i + 1] * a[7] + iv[4 * i + 2] * a[11]);
    }
    fk_mul(iv, b, r);
    return 1;
}

static void fk_rot(int axis, int32_t ang, double r[12])
{
    double t = (double)ang * (6.283185307179586 / 65536.0), c = cos(t), s = sin(t);
    memset(r, 0, 12 * sizeof(double));
    r[0] = r[5] = r[10] = 1.0;
    if (axis == 0) {
        r[5] = c; r[6] = -s; r[9] = s; r[10] = c;
    } else if (axis == 1) {
        r[0] = c; r[2] = s; r[8] = -s; r[10] = c;
    } else {
        r[0] = c; r[1] = -s; r[4] = s; r[5] = c;
    }
}

/* every node's model -> body matrix at frame f of the motion at guest `mot` (nodes in the tree's depth-first order, the
   motion's per-node table in the same order) */
static void fk_pose(const sa1g_world *w, const fk_node *nd, uint32_t n, uint32_t mot, float f, double (*out)[12])
{
    uint32_t md = rdx32(w, mot), typ = rdx32(w, mot + 8u) & 0xFFFFu, nf = (rdx32(w, mot + 8u) >> 16) & 0xFu, i, k, ch;
    const uint32_t zxy = n > 0u ? (nd[0].flags & 0x20u) : 0u;      /* the root's NJD_EVAL_ZXY_ANG, for every node */
    for (i = 0; i < n; i++) {
        double pos[3], ang[3], scl[3], l[12], m[12], r[12];
        uint32_t ord[3], q;
        for (k = 0; k < 3u; k++) {
            pos[k] = nd[i].pos[k];
            ang[k] = (double)nd[i].ang[k];
            scl[k] = nd[i].scl[k];
        }
        for (k = 0, ch = 0; k < 3u && ch < nf; k++) {
            uint32_t pp, cc;
            if (!(typ & (1u << k))) {
                continue;
            }
            pp = rdx32(w, md + 8u * nf * i + 4u * ch);
            cc = rdx32(w, md + 8u * nf * i + 4u * (nf + ch));
            ch++;
            fk_key(w, pp, cc, f, k == 1u, k == 0u ? pos : k == 1u ? ang : scl);
        }
        memset(l, 0, sizeof l);
        l[0] = l[5] = l[10] = 1.0;
        l[3] = pos[0];
        l[7] = pos[1];
        l[11] = pos[2];
        {
            if (zxy) {                      /* NJD_EVAL_ZXY_ANG: T Ry Rx Rz */
                ord[0] = 1; ord[1] = 0; ord[2] = 2;
            } else {                        /* T Rz Ry Rx */
                ord[0] = 2; ord[1] = 1; ord[2] = 0;
            }
            for (q = 0; q < 3u; q++) {
                fk_rot((int)ord[q], (int32_t)lround(ang[ord[q]]), r);
                fk_mul(l, r, m);
                memcpy(l, m, sizeof l);
            }
        }
        {
            for (q = 0; q < 3u; q++) {
                l[4u * q] *= scl[0];
                l[4u * q + 1u] *= scl[1];
                l[4u * q + 2u] *= scl[2];
            }
        }
        if (nd[i].parent >= 0) {
            fk_mul(out[nd[i].parent], l, out[i]);
        } else {
            memcpy(out[i], l, sizeof l);
        }
    }
}

static void t_ev_matrix(sa1_context *ctx)
{
    uint32_t n = 0, same = 0, k, i, step = 0, cmp_total = 0, skipped = 0;
    double worst_all = 0.0;
    char first_bad[200] = "", worst_name[16] = "";
    printf("== C4 ev_matrix (10.1's T5): 30 sampled entries, held on their last frame - the drawn body's node matrices against "
           "an independent forward kinematics of the copied motion (this file's, not sa1_pose.c), within 1e-4\n");
    for (k = 0; k < 6u && n < 30u; k++) {
        int32_t kind = k_ev_want[k].kind;
        const sa1ev_list *l = sa1ev_list_of(kind);
        sa1_character_id id = mk(ctx, kind, 0.5f, 0);
        sa1g_world *w;
        run(ctx, id, 8);
        w = sa1_character_world(ctx, id);
        for (i = (step * 5u) % 11u; l != NULL && w != NULL && i < l->count && n < 30u; i += 11u) {
            const sa1ev_entry *e = &l->e[i];
            static fk_node nd[FK_MAX];
            static double fk[FK_MAX][12];
            const sa1_cap_rec *recs = NULL;
            sa1_capture *cap;
            uint32_t nn = 0, nr, r, j, cmp = 0, m, firstn = 0xFFFFFFFFu;
            double worst = 0.0, cap_first[12], cap_m[12], rc[12], rf[12];
            int p, held = 0;
            qhead_t q;
            n++;
            sa1_emote_event_load(ctx, kind, i);
            if (emote_ev_ready(ctx, id, i, SA1_EMOTE_PLAY_ONCE, SA1_EMOTE_HOLD, 16.0f) != SA1_OK) {
                skipped++;
                continue;
            }
            for (p = 0; p < 4000 && !held; p++) {
                sa1_state_ex x;
                tick(ctx, id, 0, 0, 0);
                xstate(ctx, id, &x);
                held = x.emote_state == SA1_EMOTE_STATE_HOLDING;
            }
            tick(ctx, id, 0, 0, 0);
            qhead(w, &q);
            m = qhead_motion(w);
            cap = sa1_character_capture(ctx, id);
            nr = cap != NULL ? sa1_capture_records(cap, &recs) : 0u;
            if (!held || m == 0u || nr == 0u) {
                skipped++;
                if (!first_bad[0]) {
                    snprintf(first_bad, sizeof first_bad, "%s: held %d, motion %08X, %u records", e->name, held, (unsigned)m,
                             (unsigned)nr);
                }
                sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_NOW);
                run(ctx, id, 4);
                continue;
            }
            fk_walk(w, sa1ev_body(kind, e->object), -1, nd, &nn, 0);
            fk_pose(w, nd, nn, m, q.frame, fk);
            for (j = 0; j < nn; j++) {
                const sa1_cap_rec *hit = NULL;
                if (nd[j].model == 0u || (nd[j].flags & 0x8u)) {
                    continue;
                }
                for (r = 0; r < nr && hit == NULL; r++) {
                    if (SA1_CAP_IS_MODEL(recs[r].kind) && recs[r].sub == 0 && (recs[r].obj & 0x1FFFFFFFu) == nd[j].model) {
                        hit = &recs[r];
                    }
                }
                if (hit == NULL || !sa1_capture_world_matrix(hit, cap_m)) {
                    continue;
                }
                if (firstn == 0xFFFFFFFFu) {
                    firstn = j;
                    memcpy(cap_first, cap_m, sizeof cap_m);
                    continue;
                }
                if (fk_rel(cap_first, cap_m, rc) && fk_rel(fk[firstn], fk[j], rf)) {
                    uint32_t t;
                    for (t = 0; t < 12u; t++) {
                        double d = fabs(rc[t] - rf[t]) / (t % 4u == 3u ? fmax(1.0, fabs(rf[t])) : 1.0);
                        worst = d > worst ? d : worst;
                    }
                    cmp++;
                }
            }
            cmp_total += cmp;
            if (cmp >= 8u && worst <= 1e-4) {
                same++;
            } else if (!first_bad[0]) {
                snprintf(first_bad, sizeof first_bad, "%s: %u of %u nodes compared, worst %.2e at frame %.2f", e->name,
                         (unsigned)cmp, (unsigned)nn, worst, (double)q.frame);
            }
            if (worst > worst_all) {
                worst_all = worst;
                snprintf(worst_name, sizeof worst_name, "%s", e->name);
            }
            if (g_verbose) {
                printf("  info  %s: %u nodes, %u compared, worst %.3e, frame %.2f\n", e->name, (unsigned)nn, (unsigned)cmp, worst,
                       (double)q.frame);
            }
            sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_NOW);
            run(ctx, id, 4);
        }
        step++;
        sa1_character_destroy(ctx, id);
    }
    CHECK(n == 30u && same == 30u, "%u of %u sampled entries' drawn node matrices equal the independent forward kinematics "
          "within 1e-4 (%u node matrices compared, %u not held; worst %.2e, %s)%s%s", (unsigned)same, (unsigned)n,
          (unsigned)cmp_total, (unsigned)skipped, worst_all, worst_name, first_bad[0] ? "; first: " : "", first_bad);
}

#define LIM_BRIDGE 2.0f        /* tests/anim_test.c LIM_EX_EDGE: the body's extents between two pairs */

/* ---- T6 ev_bridges --------------------------------------------------------------------------------------------------------- */
static void t_ev_bridges(sa1_context *ctx)
{
    int ia = ev_find(SA1_CHAR_SONIC, "ev0003_2"), ib = ev_find(SA1_CHAR_SONIC, "ev0001_1"), ic = ev_find(SA1_CHAR_SONIC, "ev0003_4");
    int ih = ev_find(SA1_CHAR_SONIC, "ev0003_3");
    const sa1ev_list *l = sa1ev_list_of(SA1_CHAR_SONIC);
    sa1_character_id id = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0);
    sa1g_world *w;
    body_t prev, cur;
    float jump_in = 0.0f, jump_out = 0.0f, jump_ab = 0.0f, jump_abc = 0.0f;
    uint32_t p, faults0 = (uint32_t)g_faults;
    sa1_state_ex x;
    int ok_b = 0, ok_c = 0, held = 0;
    printf("== T6 ev_bridges: stand -> EV0003 #2 -> stand by bridges; A then B mid-bridge; A, B, C before a pair; HOLD\n");
    if (!id || ia < 0 || ib < 0 || ic < 0 || ih < 0) {
        CHECK(0, "the world and the entries");
        return;
    }
    sa1_emote_event_load(ctx, SA1_CHAR_SONIC, (uint32_t)ia);
    sa1_emote_event_load(ctx, SA1_CHAR_SONIC, (uint32_t)ib);
    sa1_emote_event_load(ctx, SA1_CHAR_SONIC, (uint32_t)ic);
    sa1_emote_event_load(ctx, SA1_CHAR_SONIC, (uint32_t)ih);
    run(ctx, id, 8);
    w = sa1_character_world(ctx, id);
    body(ctx, id, 1.0f, &prev);
    emote_ev_ready(ctx, id, (uint32_t)ia, SA1_EMOTE_PLAY_DEFAULT, 0, 0.0f);
    for (p = 0; p < 40u; p++) {
        tick(ctx, id, 0, 0, 0);
        body(ctx, id, 1.0f, &cur);
        jump_in = fmaxf(jump_in, body_diff(&prev, &cur));
        prev = cur;
    }
    sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_BLEND);
    for (p = 0; p < 30u; p++) {
        tick(ctx, id, 0, 0, 0);
        body(ctx, id, 1.0f, &cur);
        jump_out = fmaxf(jump_out, body_diff(&prev, &cur));
        prev = cur;
        xstate(ctx, id, &x);
        if (x.emote_state == SA1_EMOTE_STATE_NONE) {
            break;
        }
    }
    CHECK(jump_in <= LIM_BRIDGE && jump_out <= LIM_BRIDGE && x.emote_state == SA1_EMOTE_STATE_NONE,
          "stand -> EV0003 #2 -> stand: the largest change of the body between two pairs %.3f in, %.3f out (bound %.2f)",
          (double)jump_in, (double)jump_out, (double)LIM_BRIDGE);
    /* A, then B in the middle of A's bridge: B's copy goes into the other slab, A's motion stays while B's bridge samples it */
    run(ctx, id, 4);
    emote_ev_ready(ctx, id, (uint32_t)ia, SA1_EMOTE_PLAY_LOOP, 0, 0.0f);
    run(ctx, id, 3);
    body(ctx, id, 1.0f, &prev);
    emote_ev(ctx, id, (uint32_t)ib, SA1_EMOTE_PLAY_LOOP, 0, 0.0f);
    for (p = 0; p < 14u; p++) {
        tick(ctx, id, 0, 0, 0);
        body(ctx, id, 1.0f, &cur);
        jump_ab = fmaxf(jump_ab, body_diff(&prev, &cur));
        prev = cur;
    }
    ok_b = rdx32(w, qhead_motion(w) + 4u) == l->e[ib].frames;
    /* A, B and C before one pair: C plays (the latch's last call wins), no fault */
    emote_ev(ctx, id, (uint32_t)ia, SA1_EMOTE_PLAY_LOOP, 0, 0.0f);
    emote_ev(ctx, id, (uint32_t)ib, SA1_EMOTE_PLAY_LOOP, 0, 0.0f);
    emote_ev(ctx, id, (uint32_t)ic, SA1_EMOTE_PLAY_LOOP, 0, 0.0f);
    for (p = 0; p < 14u; p++) {
        tick(ctx, id, 0, 0, 0);
        body(ctx, id, 1.0f, &cur);
        jump_abc = fmaxf(jump_abc, body_diff(&prev, &cur));
        prev = cur;
    }
    {
        uint32_t m = qhead_motion(w);
        ok_c = ((m >> 24) & 31u) == SA1G_SEG_EXT && rdx32(w, m + 4u) == l->e[ic].frames;
    }
    CHECK(ok_b && ok_c && (uint32_t)g_faults == faults0 && jump_ab <= LIM_BRIDGE && jump_abc <= LIM_BRIDGE,
          "A then B mid-bridge: B plays (%d), largest change %.3f; A, B, C before a pair: C plays (%d), largest change %.3f; "
          "no fault", ok_b, (double)jump_ab, ok_c, (double)jump_abc);
    sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_NOW);
    run(ctx, id, 4);
    /* HOLD of a once entry: its last frame until a cancel */
    emote_ev_ready(ctx, id, (uint32_t)ih, SA1_EMOTE_PLAY_ONCE, SA1_EMOTE_HOLD, 0.0f);
    held = until_state(ctx, 0, id, SA1_EMOTE_STATE_HOLDING, 120, NULL);
    run(ctx, id, 10);
    xstate(ctx, id, &x);
    CHECK(held > 0 && x.emote_state == SA1_EMOTE_STATE_HOLDING && fabsf(x.emote_frame - ((float)l->e[ih].frames - 1.0f)) < 1e-3f,
          "HOLD of %s (once, %u frames): HOLDING after %d pairs, frame %.3f", l->e[ih].name, (unsigned)l->e[ih].frames, held,
          (double)x.emote_frame);
    sa1_character_destroy(ctx, id);
}

/* ---- T7 ev_follower -------------------------------------------------------------------------------------------------------- */
static void t_ev_follower(sa1_context *ctx)
{
    sa1_character_id lead = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0), fol = 0;
    sa1_follower_desc d;
    sa1_status st = SA1_ERR_UNSUPPORTED;
    sa1_state_ex x;
    uint32_t p, playing = 0, ix = 0;
    const sa1ev_list *l = sa1ev_list_of(SA1_CHAR_TAILS);
    float start[3], moved = 0.0f;
    int ended = 0;
    printf("== T7 ev_follower: a cutscene animation on a follower plays and ends; it follows afterwards\n");
    for (ix = 0; ix < l->count && !l->e[ix].loop; ix++) {
    }
    memset(&d, 0, sizeof d);
    d.struct_size = sizeof d;
    d.kind = SA1_CHAR_TAILS;
    d.leader = lead;
    if (!lead || run(ctx, lead, 8) != 0 || sa1_follower_create(ctx, &d, &fol) != SA1_OK) {
        CHECK(0, "a Tails follower of Sonic: %s", sa1_last_error(ctx));
        if (lead) {
            sa1_character_destroy(ctx, lead);
        }
        return;
    }
    for (p = 0; p < 60u; p++) {
        tick(ctx, lead, 0, 0, 0);
        tick(ctx, fol, 0, 0, 0);
    }
    sa1_emote_event_load(ctx, SA1_CHAR_TAILS, ix);
    for (p = 0; p < 60u && st != SA1_OK; p++) {
        st = emote_ev(ctx, fol, ix, SA1_EMOTE_PLAY_LOOP, 0, 0.0f);
        tick(ctx, lead, 0, 0, 0);
        tick(ctx, fol, 0, 0, 0);
    }
    for (p = 0; p < 90u; p++) {
        tick(ctx, lead, 0, 0, 0);
        tick(ctx, fol, 0, 0, 0);
        xstate(ctx, fol, &x);
        playing += x.emote_state == SA1_EMOTE_STATE_PLAYING;
    }
    sa1_character_emote_stop(ctx, fol, SA1_EMOTE_STOP_BLEND);
    for (p = 0; p < 40u && !ended; p++) {
        tick(ctx, lead, 0, 0, 0);
        tick(ctx, fol, 0, 0, 0);
        xstate(ctx, fol, &x);
        ended = x.emote_state == SA1_EMOTE_STATE_NONE;
    }
    xstate(ctx, fol, &x);
    memcpy(start, x.sa1_position, sizeof start);
    for (p = 0; p < 120u; p++) {
        tick(ctx, lead, 0, 1.0f, 0);
        tick(ctx, fol, 0, 0, 0);
    }
    xstate(ctx, fol, &x);
    moved = sqrtf((x.sa1_position[0] - start[0]) * (x.sa1_position[0] - start[0]) +
                  (x.sa1_position[2] - start[2]) * (x.sa1_position[2] - start[2]));
    CHECK(st == SA1_OK && playing >= 60u && ended && moved > 20.0f,
          "Tails follower, %s: %s, played %u of 90 pairs, ended by STOP_BLEND (%d), then followed the running leader %.0f "
          "units", l->e[ix].name, sa1_status_string(st), (unsigned)playing, ended, (double)moved);
    sa1_character_destroy(ctx, fol);
    sa1_character_destroy(ctx, lead);
}

/* round r1-fix-ev: the lowest drawn point of a settled standing body (the least of 8 pairs' body().lo; it stands still) */
static void stand_low(sa1_context *ctx, sa1_character_id id, body_t *out)
{
    int p;
    body_t b;
    body(ctx, id, 1.0f, out);
    for (p = 0; p < 8; p++) {
        tick(ctx, id, 0, 0, 0);
        body(ctx, id, 1.0f, &b);
        if (b.draws > 0u && b.lo < out->lo) {
            *out = b;
        }
    }
}
/* ---- T9 ev_lift ------------------------------------------------------------------------------------------------------------ */
/* the blob shadow's triangles relative to the drawn root (count, lowest y, centre) */
static void shadow_of(sa1_context *ctx, sa1_character_id id, float o[4])
{
    const sa1_render *rd = NULL;
    uint32_t i, t, k, n = 0;
    o[0] = 0.0f;
    o[1] = 1e9f;
    o[2] = o[3] = 0.0f;
    if (sa1_character_render(ctx, id, 1.0f, &rd) != SA1_OK || rd == NULL) {
        return;
    }
    for (i = 0; i < rd->num_draws; i++) {
        const sa1_draw *d = &rd->draws[i];
        if (d->prim != SA1_PRIM_TRIANGLES || !(d->flags & SA1_DRAW_SHADOW)) {
            continue;
        }
        for (t = d->first; t < d->first + d->count; t++) {
            for (k = 0; k < 3u; k++) {
                const float *v = &rd->positions[9u * t + 3u * k];
                o[1] = fminf(o[1], v[1] - rd->position[1]);
                o[2] += v[0] - rd->position[0];
                o[3] += v[2] - rd->position[2];
                n++;
            }
        }
        o[0] += (float)d->count;
    }
    if (n) {
        o[2] /= (float)n;
        o[3] /= (float)n;
    }
}

static void t_ev_lift(sa1_context *ctx)
{
    sa1_character_id ia = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0), ib = mk(ctx, SA1_CHAR_SONIC, 0.5f, 0);
    int ix = ev_find(SA1_CHAR_SONIC, "ev0003_2");
    const sa1ev_entry *e = ix >= 0 ? &sa1ev_list_of(SA1_CHAR_SONIC)->e[ix] : NULL;
    sa1_state_ex xa, xb;
    body_t ba, bb, stand;
    float sa[4], sb[4], mid = -1.0f, full = 0.0f, offb = 0.0f, after = -1.0f, bodyd = 0.0f, bl = 0.0f;
    float gap_lo = 1e9f, gap_hi = -1e9f, sink = 0.0f;
    uint32_t p;
    int ident = 1;
    printf("== T9 ev_lift: SA1_COPT_EMOTE_LIFT lifts the body's draws by the table's lift x the bridge weight, not the shadow; "
           "the lifted pose lies on the floor\n");
    if (!ia || !ib || e == NULL) {
        CHECK(0, "worlds");
        return;
    }
    CHECK(sa1_character_set_option(ctx, ia, SA1_COPT_EMOTE_LIFT, 1) == SA1_OK &&
              sa1_character_set_option(ctx, ib, SA1_COPT_EMOTE_LIFT, 0) == SA1_OK &&
              sa1_character_set_option(ctx, ia, SA1_COPT_EMOTE_LIFT, 2) == SA1_ERR_INVALID_ARGUMENT,
          "SA1_COPT_EMOTE_LIFT 10 is routed (0 / 1; 2 refused)");
    sa1_emote_event_load(ctx, SA1_CHAR_SONIC, (uint32_t)ix);
    bl = e->lift;
    run(ctx, ia, 40);
    run(ctx, ib, 40);
    stand_low(ctx, ia, &stand);        /* round r1-fix-ev: the settled stand's lowest drawn point */
    stand_low(ctx, ib, &bb);           /* the same pairs in the twin world (the gameplay compared below) */
    if (emote_ev(ctx, ia, (uint32_t)ix, SA1_EMOTE_PLAY_DEFAULT, 0, 0.0f) != SA1_OK ||
        emote_ev(ctx, ib, (uint32_t)ix, SA1_EMOTE_PLAY_DEFAULT, 0, 0.0f) != SA1_OK) {
        CHECK(0, "the emote: %s", sa1_last_error(ctx));
    }
    for (p = 0; p < 30u; p++) {
        ident &= tick2(ctx, ia, ib, 0, 0, 0);
        xstate(ctx, ia, &xa);
        xstate(ctx, ib, &xb);
        if (p == 3u) {
            mid = xa.emote_lift;
        }
        offb = fmaxf(offb, fabsf(xb.emote_lift));
        if (p >= 10u) {
            /* round r1-fix-ev: past the bridge, the lifted body's lowest point against the stand's, every pair */
            body_t bp, bq;
            body(ctx, ia, 1.0f, &bp);
            body(ctx, ib, 1.0f, &bq);
            gap_lo = fminf(gap_lo, bp.lo - stand.lo);
            gap_hi = fmaxf(gap_hi, bp.lo - stand.lo);
            sink = fminf(sink, bq.lo - stand.lo);
        }
    }
    full = xa.emote_lift;
    body(ctx, ia, 1.0f, &ba);
    body(ctx, ib, 1.0f, &bb);
    bodyd = ba.lo - bb.lo;
    shadow_of(ctx, ia, sa);
    shadow_of(ctx, ib, sb);
    CHECK(fabsf(full - bl) < 1e-4f && mid > 0.0f && mid < bl && offb == 0.0f,
          "emote_lift = the table's %.4f after the bridge (%.4f), %.4f in it; 0 with the option off (%.4f)", (double)bl,
          (double)full, (double)mid, (double)offb);
    CHECK(gap_lo > -0.03f && gap_hi < 0.10f && sink < -1.5f,
          "on the floor: past the bridge the lifted body's lowest point is %.3f to %.3f from the stand's over 20 pairs (the "
          "sway); without the lift it sinks %.3f", (double)gap_lo, (double)gap_hi, (double)-sink);
    CHECK(fabsf(bodyd - bl) < 0.01f && sa[0] > 0.0f && sa[0] == sb[0] && sa[1] == sb[1] && sa[2] == sb[2] &&
              sa[3] == sb[3] && ident,
          "the body drawn %.3f higher (native coordinates), the blob shadow's %u triangles unmoved, the gameplay identical",
          (double)bodyd, (unsigned)sa[0]);
    sa1_character_set_option(ctx, ia, SA1_COPT_EMOTE_LIFT, 0);
    tick2(ctx, ia, ib, 0, 0, 0);
    xstate(ctx, ia, &xa);
    after = xa.emote_lift;
    CHECK(after == 0.0f, "the option off again: 0 at once (%.4f)", (double)after);
    sa1_character_destroy(ctx, ia);
    sa1_character_destroy(ctx, ib);
}

/* ---- C1 ev_lift_tails (round 1.0.0-beta2, b2-gen; plan100b2/r2 section 3 C1): Tails' lifted poses on the floor ----------
   The R1 verifier's own rule (sadc build/research/r100/r1-verify2/r1v2_lift.c), here as a test: in a Tails world with
   SA1_COPT_EMOTE_LIFT on, the settled stand's lowest drawn point over 90 pairs (a whole tail cycle), then every entry the
   table lifts (SA1_EMOTE_F_LIFTED) played looped at 1/64 with the default bridge for 120 pairs: its lowest drawn point over
   pairs 30-119 lies within 0.10 of the stand's. Before C1 (8 stand pairs against 3 of the pose) 8 of the 13 sat 0.22-1.09
   low (ev0007_2 -0.366, ev002a_1 -0.704, ev0031_1 -0.801, ev0031_3 -0.217, ev0035_3 -1.091, ev0039_2 -0.455, ev0168_3
   -0.968, ev0169_2 -0.700: the verifier's numbers) */
static void t_ev_lift_tails(sa1_context *ctx)
{
    static const char *const named[8] = { "ev0007_2", "ev002a_1", "ev0031_1", "ev0031_3", "ev0035_3", "ev0039_2", "ev0168_3",
                                          "ev0169_2" };
    const sa1ev_list *l = sa1ev_list_of(SA1_CHAR_TAILS);
    sa1_character_id id = mk(ctx, SA1_CHAR_TAILS, 0.5f, 0);
    uint32_t i, k, lifted = 0, ok_n = 0, named_ok = 0, named_n = 0, notplayed = 0;
    float stand = 1e9f, worst = 0.0f;
    char worst_name[16] = "", list[400] = "";
    int q;
    printf("== C1 ev_lift_tails: Tails' lifted poses lie on the floor (the verifier's rule: within 0.10 of the stand's lowest "
           "drawn point over a whole tail cycle, at 1/64)\n");
    if (!id || l == NULL) {
        CHECK(0, "a Tails world and his list");
        return;
    }
    sa1_character_set_option(ctx, id, SA1_COPT_EMOTE_LIFT, 1);
    run(ctx, id, 40);
    for (q = 0; q < 90; q++) {
        body_t b;
        tick(ctx, id, 0, 0, 0);
        body(ctx, id, 1.0f, &b);
        if (b.draws > 0u && b.lo < stand) {
            stand = b.lo;
        }
    }
    for (i = 0; i < l->count; i++) {
        const sa1ev_entry *e = &l->e[i];
        sa1_emote em;
        sa1_status st = SA1_ERR_UNSUPPORTED;
        float lo = 1e9f, dev;
        int p, t, is_named = 0;
        size_t ln;
        if (!(e->flags & SA1_EMOTE_F_LIFTED)) {
            continue;
        }
        lifted++;
        for (k = 0; k < 8u; k++) {
            is_named |= strcmp(named[k], e->name) == 0;
        }
        named_n += (uint32_t)is_named;
        memset(&em, 0, sizeof em);
        em.struct_size = sizeof em;
        em.count = 1;
        em.items[0].source = SA1_EMOTE_EVENT;
        em.items[0].index = i;
        em.items[0].play = SA1_EMOTE_PLAY_LOOP;
        em.items[0].speed = 1.0f / 64.0f;
        em.link = -1;
        sa1_emote_event_load(ctx, SA1_CHAR_TAILS, i);
        for (t = 0; t < 60; t++) {
            st = sa1_character_emote(ctx, id, &em);
            if (st != SA1_ERR_UNSUPPORTED) {
                break;
            }
            tick(ctx, id, 0, 0, 0);
        }
        if (st != SA1_OK) {
            notplayed++;
            continue;
        }
        for (p = 0; p < 120; p++) {
            body_t b;
            tick(ctx, id, 0, 0, 0);
            if (p >= 30) {
                body(ctx, id, 1.0f, &b);
                if (b.draws > 0u && b.lo < lo) {
                    lo = b.lo;
                }
            }
        }
        dev = lo - stand;
        if (fabsf(dev) <= 0.10f) {
            ok_n++;
            named_ok += (uint32_t)is_named;
        }
        if (fabsf(dev) > fabsf(worst)) {
            worst = dev;
            snprintf(worst_name, sizeof worst_name, "%s", e->name);
        }
        ln = strlen(list);
        snprintf(list + ln, sizeof list - ln, "%s%s %+.3f", ln ? ", " : "", e->name, (double)dev);
        sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_NOW);
        until_none(ctx, id, 30);
        run(ctx, id, 6);
    }
    sa1_character_destroy(ctx, id);
    NOTE("Tails' lifted entries, lowest point minus the stand's: %s", list);
    CHECK(named_n == 8u && named_ok == 8u && ok_n == lifted && notplayed == 0u,
          "the verifier's 8 (%u of %u) and all %u lifted entries (%u) within 0.10 of the stand's %.3f; worst %+.3f (%s); %u not "
          "played", (unsigned)named_ok, (unsigned)named_n, (unsigned)lifted, (unsigned)ok_n, (double)stand, (double)worst,
          worst_name, (unsigned)notplayed);
}

/* ---- round r1-fix-ev: --measure-lift FILE (not a test): the lift of the body the game draws -------------------------------
   The catalogue's lift came from rigid model points (the research's floor.py); the body the game draws is welded and wears
   the display's own models, and its lowest point lies higher (the verifier r1-verify-ev MEASURED EV0003 #2 floating 0.18-0.25
   above the stand with the rigid 1.87; LIB's CPU pose evaluator, welds included, gives 1.8656, so it cannot stand in for the
   draw). This mode measures, in a world of each kind with SA1_COPT_EMOTE_LIFT off, the settled stand's lowest drawn point and
   each cutscene animation's at its first pairs (no bridge: link 0, the slowest speed, so frame 0 to about 0.2 is drawn), and
   writes tools/emote_lift.tsv (numbers and the catalogue's names only), which tools/gen_emote_events.py takes as the lift of
   every entry the research lifts: lift = max(0, stand - first). Run by a developer with the disc:
       build/emote_test/<target>/emote_test.exe --measure-lift tools/emote_lift.tsv <GDI> */
static sa1_status emote_ev_link0(sa1_context *ctx, sa1_character_id id, uint32_t idx)
{
    sa1_emote e;
    sa1_status st = SA1_ERR_UNSUPPORTED;
    int t;
    memset(&e, 0, sizeof e);
    e.struct_size = sizeof e;
    e.count = 1;
    e.items[0].source = SA1_EMOTE_EVENT;
    e.items[0].index = idx;
    e.items[0].play = SA1_EMOTE_PLAY_LOOP;
    e.items[0].speed = 1.0f / 64.0f;     /* the slowest (sa1_character_emote: 1/64..16) */
    e.link = 0;
    for (t = 0; t < 60; t++) {
        st = sa1_character_emote(ctx, id, &e);
        if (st != SA1_ERR_UNSUPPORTED) {
            break;
        }
        tick(ctx, id, 0, 0, 0);
    }
    return st;
}

/* round 1.0.0-beta2 (b2-gen, carry item C1): Tails' lowest drawn point is usually one of his two tails (archive 0, texture
   16), which swing about 1 unit while he stands, so 8 pairs of his stand against 3 of a pose compared two arbitrary phases of
   the swing (8 of his 13 lifted entries sat 0.22-1.09 low, the R1 verifier's r1v2_lift). His stand and each pose are
   measured over a whole tail cycle instead: the least point over LIFT_CYCLE pairs each (the pose's from its LIFT_SKIP-th
   pair at the queue head, the window the verifier's check reads). The other kinds keep 8 and 3 pairs */
#define LIFT_CYCLE 90
#define LIFT_SKIP  30

static int measure_lift(sa1_context *ctx, const char *path)
{
    FILE *f = fopen(path, "wb");
    uint32_t k, i, n = 0, bad = 0;
    if (f == NULL) {
        printf("measure-lift: cannot write %s\n", path);
        return 1;
    }
    fprintf(f, "# emote_lift.tsv - the drawn lift of the cutscene animations (round r1-fix-ev; tests/emote_test.c --measure-lift,\n");
    fprintf(f, "# libsa1 %s, the disc's game code in a LIB world of each kind, SA1_COPT_EMOTE_LIFT off). Numbers and the catalogue's\n",
            sa1_version_string());
    fprintf(f, "# names only. drawn: kind, name, the settled stand's lowest drawn point and the animation's at frame 0 to about 0.2\n");
    fprintf(f, "# (SA1 units, below the drawn root), lift = max(0, stand - first) (tools/gen_emote_events.py uses it where the\n");
    fprintf(f, "# research lifts the entry: travel and rise <= 2, a rigid lift > 0). pairs (round 1.0.0-beta2, carry item C1): the\n");
    fprintf(f, "# pairs each least point was taken over - Tails' stand and pose over a whole tail cycle (%d pairs; the pose from its\n",
            LIFT_CYCLE);
    fprintf(f, "# %d-th pair at the queue head), the other kinds 8 of the stand and the pose's first 3.\n", LIFT_SKIP);
    fprintf(f, "@header\tdrawn\tkind\tname\tstand\tfirst\tlift\tpairs\n");
    /* round 1.0.0-beta2 (b2-gen): Dr. Eggman's and Tikal's too once step E's gate lists them (their character sets are
       loaded for --measure-lift: main); until then tools/gen_emote_events.py keeps the research's numbers for them */
    for (k = 0; k < (et_listed() ? 8u : 6u); k++) {
        int32_t kind = k < 6u ? k_ev_want[k].kind : k == 6u ? SA1_CHAR_EGGMAN : SA1_CHAR_TIKAL;
        const sa1ev_list *l = sa1ev_list_of(kind);
        sa1_character_id id = mk(ctx, kind, 0.5f, 0);
        body_t st;
        const int cycle = kind == SA1_CHAR_TAILS;       /* C1 */
        int want = cycle ? LIFT_CYCLE : 3, skip = cycle ? LIFT_SKIP : 0, used;
        run(ctx, id, 40);
        stand_low(ctx, id, &st);
        if (cycle) {
            int q;
            for (q = 0; q < LIFT_CYCLE; q++) {
                body_t b;
                tick(ctx, id, 0, 0, 0);
                body(ctx, id, 1.0f, &b);
                if (b.draws > 0u && b.lo < st.lo) {
                    st = b;
                }
            }
        }
        for (i = 0; i < l->count; i++) {
            float lo = 1e9f;
            int p, got;
            sa1_emote_event_load(ctx, kind, i);
            if (st.draws == 0u || emote_ev_link0(ctx, id, i) != SA1_OK) {
                bad++;
                fprintf(f, "# %s %s: not played (%s)\n", k_kinds[kind], l->e[i].name, sa1_last_error(ctx));
                continue;
            }
            /* the first 3 pairs that draw the animation itself: the queue head is the slab's copy of it (segment 0x18, its
               nbFrame), at frame 0 to about 0.03 (1/64 of the cutscene's pace a pair) */
            for (p = 0, got = 0, used = 0; p < (cycle ? 30 + skip + want : 30) && got < skip + want; p++) {
                body_t b;
                sa1g_world *w;
                uint32_t m;
                tick(ctx, id, 0, 0, 0);
                w = sa1_character_world(ctx, id);
                m = w != NULL ? qhead_motion(w) : 0u;
                if (m == 0u || ((m >> 24) & 31u) != SA1G_SEG_EXT || rdx32(w, m + 4u) != l->e[i].frames) {
                    continue;
                }
                if (got++ < skip) {
                    continue;
                }
                body(ctx, id, 1.0f, &b);
                if (b.draws > 0u && b.lo < lo) {
                    lo = b.lo;
                }
                used++;
            }
            if (used == 0) {
                bad++;
                fprintf(f, "# %s %s: never drawn at the queue head\n", k_kinds[kind], l->e[i].name);
            } else {
                fprintf(f, "drawn\t%d\t%s\t%.4f\t%.4f\t%.3f\t%d\n", (int)kind, l->e[i].name, (double)st.lo, (double)lo,
                        (double)(st.lo - lo > 0.0f ? st.lo - lo : 0.0f), used);
                n++;
            }
            sa1_character_emote_stop(ctx, id, SA1_EMOTE_STOP_NOW);
            until_none(ctx, id, 30);
            run(ctx, id, 6);
        }
        sa1_character_destroy(ctx, id);
    }
    fclose(f);
    printf("measure-lift: %u entries measured, %u not played -> %s\n", (unsigned)n, (unsigned)bad, path);
    return bad != 0u;
}
/* ---- main ------------------------------------------------------------------------------------------------------------------- */
typedef struct test_case {
    const char *name;
    void (*fn)(sa1_context *);
} test_case;

static const test_case k_tests[] = {
    { "identity", t_identity },   { "catalogue", t_catalogue }, { "cross_object", t_cross_object },
    { "pacing", t_pacing },       { "cancel", t_cancel },       { "end", t_end },
    { "air", t_air },             { "first_pair", t_first_pair }, { "super", t_super },
    { "amy", t_amy },             { "refusals", t_refusals },   { "list", t_list },
    { "with_faces", t_with_faces }, { "memcheck", t_memcheck }, { "threads", t_threads },
    { "no_call", t_no_call },     { "heap_low", t_heap_low },   { "jvmode_guard", t_jvmode_guard },
    { "groups", t_groups },       { "hold", t_hold },           { "hold_memcheck", t_hold_memcheck },
    { "hold_catalogue", t_hold_catalogue },
    /* round 100-EV (emotes_ev.md 10.1: T8 is the LIB gate's strict replays) */
    { "et_catalogue", t_et_catalogue },  /* round 1.0.0-beta2 (b2-gen): 16.6 E1, step E */
    { "ev_catalogue", t_ev_catalogue }, { "ev_loader", t_ev_loader }, { "ev_play_all", t_ev_play_all },
    { "ev_identity", t_ev_identity },   { "ev_copy", t_ev_copy },     { "ev_bridges", t_ev_bridges },
    { "ev_matrix", t_ev_matrix },     /* round 1.0.0-beta2 (b2-gen): C4, 10.1's T5 */
    { "ev_follower", t_ev_follower },   { "ev_lift", t_ev_lift },
    { "ev_lift_tails", t_ev_lift_tails },  /* round 1.0.0-beta2 (b2-gen): C1 */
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
    setvbuf(stdout, NULL, _IONBF, 0);
    ga_args(&argc, argv);
    g_tsv = "../sadc/docs/research";
    for (a = 1; a < argc; a++) {
        if (!strcmp(argv[a], "--verbose")) {
            g_verbose = 1;
        } else if (!strcmp(argv[a], "--only") && a + 1 < argc) {
            only = argv[++a];
        } else if (!strcmp(argv[a], "--tsv") && a + 1 < argc) {
            g_tsv = argv[++a];
        } else if (!strcmp(argv[a], "--measure-lift") && a + 1 < argc) {
            g_lift_out = argv[++a];     /* round r1-fix-ev */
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
        printf("emote_test: needs the disc (GDI argument or SA1_TEST_GDI)\n");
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
    lo.characters = (1u << SA1_CHAR_SONIC) | (1u << SA1_CHAR_TAILS) | (1u << SA1_CHAR_KNUCKLES) | (1u << SA1_CHAR_AMY) |
                    (1u << SA1_CHAR_GAMMA) | (1u << SA1_CHAR_BIG) | (1u << SA1_CHAR_SUPER_SONIC);
    if (g_lift_out != NULL && et_listed()) {
        lo.characters |= (1u << SA1_CHAR_EGGMAN) | (1u << SA1_CHAR_TIKAL);     /* round 1.0.0-beta2: measure_lift */
    }
    lo.flags = SA1_LOAD_DEFAULT | SA1_LOAD_SUPER_FORMS;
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
    printf("libsa1 %s (SA1_API_EMOTE %d; faces %s)\n", sa1_version_string(), SA1_API_EMOTE,
           EMOTE_TEST_FACES ? "landed: E13 runs" : "not landed: E13 not run");
    if (g_lift_out != NULL) {
        int r = measure_lift(ctx, g_lift_out);     /* round r1-fix-ev: the drawn lift, not a test */
        sa1_shutdown(ctx);
        return r;
    }
    for (i = 0; i < sizeof k_tests / sizeof k_tests[0]; i++) {
        if (!selected(only, k_tests[i].name)) {
            continue;
        }
        t0 = tu_now_ms();
        k_tests[i].fn(ctx);
        printf("  (%s: %.1f s)\n", k_tests[i].name, (tu_now_ms() - t0) / 1000.0);
    }
    sa1_shutdown(ctx);
    printf("emote_test: %d ok, %d failed, %d tick faults\n", g_ok, g_fail, g_faults);
    return g_fail || g_faults ? 1 : 0;
}
