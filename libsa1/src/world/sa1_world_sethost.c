/*
 * sa1_world_sethost.c - the SET host state, the world side (1.0.0-beta2, lane b2-o-host; src/sa1_sethost.h says what and why;
 * sadc docs/research/gsa1_100_plan.md 3.3 with its Review R100.10, R100.12; gsa1_100_b2.md 4.1).
 *
 * Reached only through the SET layer's call places (src/world/sa1_world_set.c, lane b2-o-lib), which run only in a world
 * whose context holds records: a reference world never gets here, so the strict replays cannot move. Game calls go through
 * the code map (sa1_fn(SA1_GFN_C(addr), 0)), each only when the code map has native code for it (sa1w_set_exec_native: a
 * build without chunk B makes no call and writes nothing).
 *
 * The world's slot (sa1sh_slot of the context's host state): the slot of the context's character whose world this is. Its
 * report fields belong to this world only while its TOKEN holds: a 16-byte block in segment 0x18 {magic, self, serial},
 * made at the slot's first use in the world; a rebuild resets segment 0x18, so a report of a world that was re-made since
 * (or of a destroyed character whose slot a new one took) is void (sa1wsh_fresh 0) and is made again at its next pair.
 *
 * At the pair start (sa1wsh_pre, sub step 0, before the executor):
 *   the checkpoint  the host's put for this world's character: B_8C78C590 gets the store (stage, clock, valid 1, the place
 *                   converted to SA1 space in the world's FP mode, the angles), then the game's own restore
 *                   8C064EB2(&player 0's taskwk pos, &its ang) runs (R100.10: place, angles, the clock 8C08AB20, the rings
 *                   to 0 by 8C08A198(-8C08A2BC()), the item bit 8C07D5AA(0)), then the position history 8C07CEF2(0, 0, pos)
 *                   as the game's restart 8C04F8FA does right after it (READ sadc build/ghidra/1ST_READ/decomp/8C04F8FA.c).
 *                   SA1_SET_CP_KEEP_RINGS: the rings counted before the restore are added back right after it (a host
 *                   deviation). Not in a follower world (player 0 there is the leader's proxy): dropped and counted
 *   the switches    the flags the world's own code changed since the last read are added to the slot's changed set; then,
 *                   if the host put new flags since this world took them, every id whose bit differs and that is not in
 *                   the changed set is written through the game's own 8C067D64(id, on) (bit 0 and the changed bit 1, as a
 *                   press of another switch of that id does)
 * At an O Save Point's touch (sa1wsh_used: the record's 0x0004 rising, raised by the SET layer's post hook right after the
 * CCL pass of the step whose Save Point exec stored it): the 36 bytes of B_8C78C590 as they are now, with the record and the
 * step (R100.12: never from inside 8C064EF6).
 * At the end of the pair (sa1wsh_post, sub step 1): the flags read back; what differs from what LIB last wrote or read is the
 * world's own change.
 * The touch rule (sa1wsh_protected): a rocket's launcher is protected while one of its flying parts is in the modes that
 * hold a player - 3 (pull in, 8C063B72; SetInputP 20 was called), 4 (take off, 8C063B82), 5 (the ride, 8C063B92) - which end
 * with SetInputP 24 (8C063DC2 / 8C063E4A / 8C063B92 set the blink or the end exec then). The flying part is its own task
 * (CreateElementalTask(15, 3, 8C063ABC), ctp->ptp = the launcher, mwp->work.ptr = the launcher's taskwk: READ the staged
 * code_8C063100.c:473-489, :517-544), found by its exec in the eight task lists and its work pointer.
 *
 * Threading: a world's hooks run on the thread that ticks it; they write only their own slot's report fields and read the
 * context-level fields, which only the public calls write (never during the context's ticks).
 */
#include "sa1_world.h"
#include "sa1_world_lookup.h"
#include "sa1_internal.h"
#include "sa1_api_world.h"
#include "sa1_sethost.h"

#include <stddef.h>
#include <string.h>

#if defined(SA1_SET_CP_KEEP_RINGS)
#define WSH_KEEP_RINGS SA1_SET_CP_KEEP_RINGS
#else
#define WSH_KEEP_RINGS 0x1u             /* SA1_SET_CP_KEEP_RINGS of libsa1.h's section "SET host state" */
#endif
#if defined(SA1_OBJTYPE_O_SAVE_POINT) && SA1_OBJTYPE_O_SAVE_POINT != SA1SH_TYPE_SAVEPOINT
#error "SA1SH_TYPE_SAVEPOINT must be SA1_OBJTYPE_O_SAVE_POINT"
#endif
#if defined(SA1_OBJTYPE_ROCKET_H) && (SA1_OBJTYPE_ROCKET_H != SA1SH_TYPE_ROCKET_H || SA1_OBJTYPE_ROCKET_VS != SA1SH_TYPE_ROCKET_VS)
#error "SA1SH_TYPE_ROCKET_H .. _VS must be SA1_OBJTYPE_ROCKET_H .. _VS"
#endif

#define WSH_MAGIC       0x54485357u     /* "WSHT" */
#define WSH_EXEC_PULL   0x0C063B72u     /* the rocket's flying part, mode 3: pull the player in (& 0x1FFFFFFF) */
#define WSH_EXEC_TAKEOFF 0x0C063B82u    /* mode 4: the take-off */
#define WSH_EXEC_RIDE   0x0C063B92u     /* mode 5: the ride */

typedef struct wsh_token {
    uint32_t magic, self, serial, pad;
} wsh_token;

static volatile int32_t g_serial;

/* ---- guest memory (the arena, bounded; the world's own accessors) -------------------------------------------------- */
static int wsh_arena(uint32_t g)
{
    return g != 0 && ((g >> 24) & 31u) == SA1G_SEG_ARENA;
}

static uint32_t wsh_rd32(const sa1g_world *w, uint32_t g)
{
    uint32_t v = 0;
    if (!wsh_arena(g) || sa1g_world_rd32(w, g & ~3u, &v) != 0) {
        return 0;
    }
    return v;
}

static void wsh_wr32(sa1g_world *w, uint32_t g, uint32_t v)
{
    if (wsh_arena(g)) {
        sa1g_world_wr32(w, g & ~3u, v);
    }
}

/* bit 0 of the 32 switch flags B_8C78C5B4[0..31] */
static uint32_t wsh_flags(const sa1g_world *w)
{
    uint32_t bits = 0, k;
    for (k = 0; k < 8u; k++) {
        uint32_t v = wsh_rd32(w, SA1SH_ADDR_FLAGS + 4u * k), b;
        for (b = 0; b < 4u; b++) {
            bits |= ((v >> (8u * b)) & 1u) << (4u * k + b);
        }
    }
    return bits;
}

/* ---- the token and the slot ------------------------------------------------------------------------------------------ */
static const wsh_token *wsh_tok(const sa1g_world *w, uint32_t g)
{
    const wsh_token *T;
    if (w == NULL || w->ext == NULL || g == 0 || ((g >> 24) & 31u) != SA1G_SEG_EXT || (g & 15u) != 0 ||
        (size_t)(g & 0xFFFFFFu) + sizeof(wsh_token) > w->ext_used) {
        return NULL;
    }
    T = (const wsh_token *)(const void *)(w->ext + (g & 0xFFFFFFu));
    return T->magic == WSH_MAGIC && T->self == g ? T : NULL;
}

int sa1wsh_fresh(const struct sa1g_world *w, const sa1sh_slot *sl)
{
    const wsh_token *T;
    if (w == NULL || sl == NULL || sl->w != w || sl->serial == 0) {
        return 0;
    }
    T = wsh_tok(w, sl->blk);
    return T != NULL && T->serial == sl->serial;
}

int32_t sa1wsh_char_slot(const struct sa1g_world *w)
{
    return w != NULL ? w->slot : 0;
}

/* the slot of this world's character (NULL: no host state, or the world is no character's); a new or re-made world's report
 * starts empty with a new token */
static sa1sh_slot *wsh_own(sa1g_world *w, sa1_character_id *pid)
{
    sa1_context *ctx = w->set_ctx;
    sa1sh_state *S = sa1sh_of(ctx);
    uint32_t k;
    if (S == NULL || S->magic != SA1SH_MAGIC) {
        return NULL;
    }
    for (k = 0; k < SA1_MAX_INSTANCES; k++) {
        sa1_character_id id;
        sa1sh_slot *sl;
        if (ctx->inst[k] == NULL) {
            continue;
        }
        id = (sa1_character_id)(((uint32_t)ctx->inst_gen[k] << 16) | (k + 1u));
        if (sa1_character_world(ctx, id) != w) {
            continue;
        }
        sl = &S->slot[k];
        if (sl->id != id || !sa1wsh_fresh(w, sl)) {
            wsh_token *T = NULL;
            uint32_t g = sa1g_world_ext_alloc(w, sizeof(wsh_token), 16, (void **)&T);
            if (sl->id != id) {
                /* a new character in the slot: its bookkeeping starts at 0 (the counts were the slot's earlier
                   character's) */
                sl->touches = sl->puts_applied = sl->puts_dropped = sl->sw_writes = 0;
                sl->rings_before = sl->rings_after = 0;
            }
            if (sl->put_id != 0 && sl->put_id != id) {
                sl->put_id = 0;             /* a put for the slot's earlier character, which is gone */
                sl->puts_dropped++;
            }
            sl->id = id;
            sl->w = w;
            sl->blk = 0;
            sl->serial = 0;
            sl->snap_valid = sl->snap_record = sl->snap_step = 0;
            memset(sl->snap, 0, sizeof sl->snap);
            sl->sw_version = 0;
            sl->sw_seen = 0;
            sl->sw_changed = 0;
            sl->sw_read = 0;
            if (g != 0 && T != NULL) {
                uint32_t s = (uint32_t)sa1_atomic_add32(&g_serial, 1);
                if (s == 0) {
                    s = (uint32_t)sa1_atomic_add32(&g_serial, 1);
                }
                T->magic = WSH_MAGIC;
                T->self = g;
                T->serial = s;
                T->pad = 0;
                sl->blk = g;
                sl->serial = s;
            }
        }
        *pid = id;
        return sl;
    }
    return NULL;
}

/* ---- the checkpoint ------------------------------------------------------------------------------------------------- */
static void wsh_restore(sa1g_world *w, sa1sh_slot *sl)
{
    uint32_t twp = wsh_rd32(w, SA1G_ADDR_PLAYER_TWP), v, i;
    int rings = sa1w_set_exec_native(SA1SH_FN_RINGS) && sa1w_set_exec_native(SA1SH_FN_ADD_RINGS);
    int16_t before = 0;
    float p[3];
    if (w->slot != 0 || !wsh_arena(twp) || !sa1w_set_exec_native(SA1SH_FN_RESTORE)) {
        sl->puts_dropped++;         /* a follower world, no player 0, or no restore in this build */
        return;
    }
    sa1w_set_point(&w->set_ctx->coords, sl->put_pos, p);
    /* the store as 8C064EF6 lays it out: Uint16 stage, Sint8 min, sec, frame, 3 pad, Sint32 valid, pos, ang */
    wsh_wr32(w, SA1SH_ADDR_STORE + 0x00u, (sl->put_stage & 0xFFFFu) | ((uint32_t)sl->put_min << 16) |
                                          ((uint32_t)sl->put_sec << 24));
    wsh_wr32(w, SA1SH_ADDR_STORE + 0x04u, (uint32_t)sl->put_frame);
    wsh_wr32(w, SA1SH_ADDR_STORE + 0x08u, 1u);
    for (i = 0; i < 3u; i++) {
        memcpy(&v, &p[i], 4);
        wsh_wr32(w, SA1SH_ADDR_STORE + 0x0Cu + 4u * i, v);
        wsh_wr32(w, SA1SH_ADDR_STORE + 0x18u + 4u * i, (uint32_t)sl->put_ang[i]);
    }
    if (rings) {
        before = ((int16_t (*)(void))sa1_fn(SA1_GFN_C(SA1SH_FN_RINGS), 0u))();
    }
    /* the game's restart: 8C064EB2(twp + 0x20, twp + 0x14), then 8C07CEF2(pno, 0, twp + 0x20) */
    ((void (*)(void *, void *))sa1_fn(SA1_GFN_C(SA1SH_FN_RESTORE), 0u))(sa1_decode(twp + 0x20u), sa1_decode(twp + 0x14u));
    ((int32_t (*)(uint8_t, int32_t, void *, void *))sa1_fn(SA1_GFN_C(SA1G_FN_POS_HISTORY), 0u))(0u, 0, sa1_decode(twp + 0x20u),
                                                                                              NULL);
    if (rings && (sl->put_flags & WSH_KEEP_RINGS) && before > 0) {
        ((void (*)(int16_t))sa1_fn(SA1_GFN_C(SA1SH_FN_ADD_RINGS), 0u))(before);    /* the host deviation */
    }
    sl->rings_before = before;
    sl->rings_after = rings ? ((int16_t (*)(void))sa1_fn(SA1_GFN_C(SA1SH_FN_RINGS), 0u))() : 0;
    sl->puts_applied++;
}

/* ---- the switches --------------------------------------------------------------------------------------------------- */
static void wsh_switches(sa1g_world *w, const sa1sh_state *S, sa1sh_slot *sl)
{
    uint32_t cur = wsh_flags(w), diff, id;
    if (sl->sw_read) {
        sl->sw_changed |= cur ^ sl->sw_seen;
    }
    if (S->sw_version != 0 && S->sw_version != sl->sw_version && sa1w_set_exec_native(SA1SH_FN_FLAG_SET)) {
        diff = (cur ^ S->sw_on) & ~sl->sw_changed;
        for (id = 0; id < 32u; id++) {
            if (diff & (1u << id)) {
                ((void (*)(uint32_t, int32_t))sa1_fn(SA1_GFN_C(SA1SH_FN_FLAG_SET), 0u))(id, (int32_t)((S->sw_on >> id) & 1u));
                sl->sw_writes++;
            }
        }
        sl->sw_version = S->sw_version;
        cur = wsh_flags(w);
    }
    sl->sw_seen = cur;
    sl->sw_read = 1;
}

/* ---- the seam ------------------------------------------------------------------------------------------------------- */
void sa1wsh_pre(struct sa1g_world *w, int32_t sub)
{
    sa1_character_id id = 0;
    sa1sh_slot *sl;
    if (w == NULL || w->set_ctx == NULL || w->replay || sub != 0) {
        return;
    }
    sl = wsh_own(w, &id);
    if (sl == NULL) {
        return;
    }
    if (sl->put_id != 0 && sl->put_id == id) {
        wsh_restore(w, sl);
        sl->put_id = 0;
    }
    wsh_switches(w, sa1sh_of(w->set_ctx), sl);
}

void sa1wsh_used(struct sa1g_world *w, uint32_t record, uint32_t type)
{
    sa1_character_id id = 0;
    sa1sh_slot *sl;
    uint32_t k;
    if (w == NULL || w->set_ctx == NULL || w->replay || type != SA1SH_TYPE_SAVEPOINT || w->slot != 0) {
        return;
    }
    sl = wsh_own(w, &id);
    if (sl == NULL) {
        return;
    }
    for (k = 0; k < SA1SH_STORE; k += 4u) {
        uint32_t v = wsh_rd32(w, SA1SH_ADDR_STORE + k);
        sl->snap[k + 0u] = (uint8_t)v;
        sl->snap[k + 1u] = (uint8_t)(v >> 8);
        sl->snap[k + 2u] = (uint8_t)(v >> 16);
        sl->snap[k + 3u] = (uint8_t)(v >> 24);
    }
    sl->snap_valid = 1;
    sl->snap_record = record;
    sl->snap_step = (uint32_t)w->steps;
    sl->touches++;
}

void sa1wsh_post(struct sa1g_world *w, int32_t sub)
{
    sa1_character_id id = 0;
    sa1sh_slot *sl;
    uint32_t cur;
    if (w == NULL || w->set_ctx == NULL || w->replay || sub != 1) {
        return;
    }
    sl = wsh_own(w, &id);
    if (sl == NULL) {
        return;
    }
    cur = wsh_flags(w);
    if (sl->sw_read) {
        sl->sw_changed |= cur ^ sl->sw_seen;
    }
    sl->sw_seen = cur;
    sl->sw_read = 1;
}

int sa1wsh_protected(const struct sa1g_world *w, uint32_t type, uint32_t tp)
{
    uint32_t ltwp, lv;
    if (w == NULL || type < SA1SH_TYPE_ROCKET_H || type > SA1SH_TYPE_ROCKET_VS || !wsh_arena(tp)) {
        return 0;
    }
    ltwp = wsh_rd32(w, tp + 0x20u);
    if (!wsh_arena(ltwp)) {
        return 0;
    }
    for (lv = 0; lv < 8u; lv++) {
        uint32_t t = wsh_rd32(w, SA1G_ADDR_TASK_LISTS + 4u * lv), guard = 0;
        while (wsh_arena(t) && guard++ < 0x2000u) {
            uint32_t ex = wsh_rd32(w, t + 0x10u) & 0x1FFFFFFFu;
            if (ex == WSH_EXEC_PULL || ex == WSH_EXEC_TAKEOFF || ex == WSH_EXEC_RIDE) {
                uint32_t mwp = wsh_rd32(w, t + 0x24u);
                if (wsh_arena(mwp) && wsh_rd32(w, mwp) == ltwp) {
                    return 1;       /* a flying part of this launcher holds a player (until SetInputP 24) */
                }
            }
            t = wsh_rd32(w, t);
        }
    }
    return 0;
}
