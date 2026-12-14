/*
 * sa1_sethost.h - the SET host state: checkpoints and switches across re-made worlds (1.0.0-beta2, lane b2-o-host; sadc
 * docs/research/gsa1_100_b2.md 4.1, gsa1_100_plan.md 3.3 with R100.10 and R100.12, build/research/plan100b2/r3/section.md 6.2).
 * Internal: not part of the public API (the public calls are libsa1.h's section "SET host state", SA1_API_SET_HOST).
 *
 *   src/sa1_sethost.c               the context side (asset-layer flags, no world headers): the context's host state, a process
 *                                   table keyed by the context as the SET registry's (src/sa1_set.c), and the public calls
 *   src/world/sa1_world_sethost.c   the world side: what the SET layer's call places run inside a world that holds records
 *
 * What the game keeps beyond one object (READ the staged sadc build/staging/100/B1/code_8C064E80.c and code_8C067480.c):
 *   the checkpoint store B_8C78C590 (36 bytes): Uint16 stage +0, Sint8 min, sec, frame +2..+4, Sint32 valid +8, NJS_POINT3 pos
 *     +0x0C, Angle3 ang +0x18; written by the store 8C064EF6 when player 0 touches an O Save Point (8C06546E, which then sets the
 *     record's condition 0x0004 through 8C091B54) and read by the restart 8C04F8FA through the restore 8C064EB2(pos, ang)
 *   the switch flags B_8C78C5B4[32]: bit 0 on, bit 1 changed (8C067D64 sets both; 8C067D84 reads bit 0)
 * A host makes a new world at every respawn, so both would be lost; the context keeps them (sa1sh_state) and the worlds that hold
 * records report and receive them through the call places below.
 *
 * THE SEAM: the SET layer's call places (lane b2-o-lib's files). A world with no records never reaches them (st_pre / st_post
 * return before them while the world has no SET state), so the strict replays cannot move:
 *
 *   src/sa1_set.c   registry_get, right after a new registry went into the table:      sa1sh_context_attach(ctx);
 *                   sa1set_context_free, before the registry is freed:                  sa1sh_context_free(ctx);
 *   src/world/sa1_world_set.c
 *                   st_pre, last (after st_hold, before set_test_pre), when S != NULL:  sa1wsh_pre(w, sub);
 *                   st_post, where SA1_SET_EVENT_BROKEN is raised (the slot's 0x0004 went 0 -> 1), for every type:
 *                                                                                       sa1wsh_used(w, sl->id, sl->type);
 *                   st_post, last (after the slot loop):                                sa1wsh_post(w, sub);
 *                   st_protected, for a type it has no rule of its own for (its default case):
 *                                                                                       return sa1wsh_protected(w, type, tp);
 *
 * Each of them is safe to call at any time with any arguments (NULL contexts and worlds, a type the host state does not know:
 * nothing happens, sa1wsh_protected answers 0). Until lane b2-o-host's code lands they are stubs that do nothing (and
 * sa1wsh_protected answers 0, the SET layer's own default): the call places link and change nothing.
 *
 * What they do (the code, after chunk B landed):
 *   sa1wsh_pre         sub step 0 (the pair start, before the executor): a checkpoint the host put for the world's character is
 *                      written into B_8C78C590 and the game's own restore 8C064EB2(&pos, &ang) of player 0's taskwk runs (R100.10:
 *                      place, angles, the clock, the rings to 0, the 120-step item bit 8C07D5AA(0)); the host's switch flags are
 *                      written by id through the game's own 8C067D64
 *   sa1wsh_used        a Save Point record's 0x0004 rising: the store as the touch left it, kept for sa1_set_checkpoint_get
 *                      (R100.12: never from inside 8C064EF6, which Big's mode machine and the emerald hunt call too)
 *   sa1wsh_post        sub step 1 (the end of the pair): the switch flags read back (what the world's own code changed)
 *   sa1wsh_protected   1 while a rocket's flying part carries a player (SetInputP 20 .. SetInputP 24): the launcher is never
 *                      freed in flight
 */
#ifndef SA1_SETHOST_H
#define SA1_SETHOST_H

#include "sa1_internal.h"

struct sa1g_world;

/* ---- the seam (called by the SET layer, lane b2-o-lib) ------------------------------------------------------------------ */
/* the context side (src/sa1_sethost.c) */
void sa1sh_context_attach(sa1_context *ctx);
void sa1sh_context_free(sa1_context *ctx);
/* the world side (src/world/sa1_world_sethost.c; not in SA1_NO_WORLD builds, as the SET layer's world side) */
void sa1wsh_pre(struct sa1g_world *w, int32_t sub);
void sa1wsh_used(struct sa1g_world *w, uint32_t record, uint32_t type);
void sa1wsh_post(struct sa1g_world *w, int32_t sub);
int sa1wsh_protected(const struct sa1g_world *w, uint32_t type, uint32_t tp);

/* ---- the context's host state (lane b2-o-host's own; src/sa1_sethost.c makes and frees it) -------------------------------
 * One block per context (sa1_mem_alloc), made by sa1sh_context_attach (the SET registry's creation) or by the first public
 * call. The context-level fields are written only by the public calls (between ticks); a slot's report fields only by its
 * own world's thread during that world's pairs (worlds of one context may tick in parallel: SA1_API_PARALLEL), so no lock.
 * A world finds its slot by its character (the context's instance whose world it is). */
#define SA1SH_MAGIC  0x54534853u            /* "SHST" */
#define SA1SH_STORE  36u                    /* B_8C78C590's bytes */
/* the game's addresses and functions the host state uses (READ the staged chunk B, sadc build/staging/100/B1, B2) */
#define SA1SH_ADDR_STORE     0x8C78C590u    /* CHECKPOINT_STORE B_8C78C590 (code_8C064E80.c) */
#define SA1SH_ADDR_FLAGS     0x8C78C5B4u    /* Uint8 B_8C78C5B4[32]: bit 0 on, bit 1 changed (code_8C067480.c) */
#define SA1SH_FN_RESTORE     0x8C064EB2u    /* func_8C064EB2(NJS_POINT3 *pos, Angle3 *ang): the restore (R100.10) */
#define SA1SH_FN_SAVEPOINT   0x8C064F40u    /* objexec_O_Save_Point */
#define SA1SH_FN_FLAG_SET    0x8C067D64u    /* func_8C067D64(Uint32 id, Sint32 on): bit 0 = on, bit 1 set */
#define SA1SH_FN_SWITCH      0x8C067480u    /* objexec_O_SWITCH */
#define SA1SH_FN_RINGS       0x8C08A2BCu    /* Sint16 func_8C08A2BC(void): the ring count */
#define SA1SH_FN_ADD_RINGS   0x8C08A198u    /* func_8C08A198(Sint16 n): add rings */
#define SA1SH_TYPE_SAVEPOINT 14u            /* SA1_OBJTYPE_O_SAVE_POINT (SA1_API_SET_CATALOGUE) */
#define SA1SH_TYPE_ROCKET_H  21u            /* SA1_OBJTYPE_ROCKET_H .. SA1_OBJTYPE_ROCKET_VS (21..24) */
#define SA1SH_TYPE_ROCKET_VS 24u

typedef struct sa1sh_slot {
    /* the host's put (sa1_set_checkpoint_put; applied by the world at its next pair start with records) */
    int32_t  put_id;                        /* the character it is for (0: none pending) */
    uint32_t put_flags;                     /* SA1_SET_CP_* */
    float    put_pos[3];                    /* host space (the world converts it in its own FP mode) */
    int32_t  put_ang[3];
    uint32_t put_stage;
    uint8_t  put_min, put_sec, put_frame, put_pad;
    /* the world's report (its own thread, during its pairs) */
    int32_t  id;                            /* the character the report is of (0: none) */
    const struct sa1g_world *w;             /* its world */
    uint32_t blk, serial;                   /* the world's token in its segment 0x18 (a rebuild resets the segment: a
                                               report whose token is gone is of a world that no longer exists) */
    uint32_t snap_valid, snap_record, snap_step;
    uint8_t  snap[SA1SH_STORE];             /* the store at the last O Save Point touch (sa1wsh_used) */
    uint32_t sw_version;                    /* the context's switch version this world has taken (0: none) */
    uint32_t sw_seen;                       /* bit 0 of each flag as LIB last wrote or read it */
    uint32_t sw_changed;                    /* the ids the world's own code changed since the host's last get */
    uint32_t sw_read;                       /* 1: sw_seen was read in this world */
    /* bookkeeping (tests: sa1sh_test_slot): the slot's current character's, set to 0 at the first pair of a new character */
    uint32_t touches, puts_applied, puts_dropped, sw_writes;
    int32_t  rings_before, rings_after;     /* the last restore: the ring count before 8C064EB2 and after LIB's work */
} sa1sh_slot;

typedef struct sa1sh_state {
    uint32_t magic;
    const sa1_context *ctx;
    uint32_t sw_on;                         /* the host's flags (sa1_set_switch_put), bit n = id n */
    uint32_t sw_version;                    /* 0: no put yet */
    sa1sh_slot slot[SA1_MAX_INSTANCES];
} sa1sh_state;

/* the host state of a context (NULL: none made yet) */
sa1sh_state *sa1sh_of(const sa1_context *ctx);
/* tests: a copy of the slot of character id (SA1_ERR_NOT_FOUND: no host state or no such character) */
sa1_status sa1sh_test_slot(const sa1_context *ctx, sa1_character_id id, sa1sh_slot *out);

/* the world side for the context side's calls (between ticks; not in SA1_NO_WORLD builds) */
/* 1: the report in sl is of world w as it is now (its token holds: w has run a pair with records since it was made) */
int sa1wsh_fresh(const struct sa1g_world *w, const sa1sh_slot *sl);
/* the world's character slot (0; 1 in a follower world, whose player 0 is the leader's proxy) */
int32_t sa1wsh_char_slot(const struct sa1g_world *w);

#endif /* SA1_SETHOST_H */
