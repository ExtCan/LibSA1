/*
 * sa1_sethost.c - the SET host state, the context side (1.0.0-beta2, lane b2-o-host; src/sa1_sethost.h says what and why;
 * the public calls are libsa1.h's section "SET host state", SA1_API_SET_HOST).
 *
 * The context side keeps, per context, the host's switch flags and per character slot the host's pending checkpoint and
 * the world's last report (sa1sh_state, src/sa1_sethost.h). Where it lives: a process table keyed by the context (a short
 * spin lock guards the table, never a world), as the SET registry's (src/sa1_set.c), made by sa1sh_context_attach (called
 * when the SET registry is made) or by the first public call, freed by sa1sh_context_free (called when the registry is
 * freed, at sa1_shutdown), so the context's own layout does not change.
 *
 * Order of a public call: the argument syntax, the character, the build (SA1_NO_WORLD: SA1_ERR_NOT_IMPLEMENTED; chunk B's
 * code not in the code map: SA1_ERR_UNSUPPORTED "B did not land in this build"), the context's records, the world, then
 * the work. Nothing changes on an error. A bad argument or an unknown character is a failure (sa1_fail: logged); the
 * game's state saying no (no records, no world or no pair with records yet, no chunk B) is a refusal (sa1_refuse at
 * SA1_LOG_DEBUG: a host may ask every tick without filling its log), with the same sa1_last_error text. Threading: as sa1_set_*, the thread that ticks the context's characters, between
 * its ticks (the worlds read the context-level fields during their ticks, never at the same time as a call: SA1_API_PARALLEL).
 */
#include "sa1_sethost.h"
#include "sa1_api_world.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define SH_TABLE 64u                        /* contexts with a host state per process (the SET registry's count) */
#define SH_MAX_SA1 100000.0f                /* SA1 units: the farthest record from the origin (src/sa1_set.c SA1SET_MAX_SA1) */

/* ---- the process table ------------------------------------------------------------------------------------------- */
static struct {
    const sa1_context *ctx;
    sa1sh_state *s;
} g_tab[SH_TABLE];
static volatile int32_t g_lock;

static void tab_lock(void)
{
    while (sa1_atomic_add32(&g_lock, 1) != 1) {
        sa1_atomic_add32(&g_lock, -1);
    }
}

static void tab_unlock(void)
{
    sa1_atomic_add32(&g_lock, -1);
}

sa1sh_state *sa1sh_of(const sa1_context *ctx)
{
    sa1sh_state *s = NULL;
    uint32_t i;
    if (ctx == NULL) {
        return NULL;
    }
    /* as sa1set_registry_of: every pair of every world with records asks this, on many threads: no lock for the read. An
       entry is written under the lock by a call of its own context, which never runs during that context's ticks */
    for (i = 0; i < SH_TABLE; i++) {
        if (*(const sa1_context *const volatile *)&g_tab[i].ctx == ctx) {
            s = g_tab[i].s;
            break;
        }
    }
    return s;
}

static sa1sh_state *sh_make(sa1_context *ctx)
{
    sa1sh_state *s = sa1sh_of(ctx);
    uint32_t i, slot = SH_TABLE;
    if (s != NULL || ctx == NULL) {
        return s;
    }
    s = (sa1sh_state *)sa1_mem_alloc(ctx, sizeof *s);
    if (s == NULL) {
        return NULL;
    }
    s->magic = SA1SH_MAGIC;
    s->ctx = ctx;
    tab_lock();
    for (i = 0; i < SH_TABLE; i++) {
        if (g_tab[i].ctx == NULL && slot == SH_TABLE) {
            slot = i;
        }
    }
    if (slot < SH_TABLE) {
        g_tab[slot].s = s;
        g_tab[slot].ctx = ctx;
    }
    tab_unlock();
    if (slot == SH_TABLE) {
        sa1_mem_free(ctx, s);
        return NULL;
    }
    return s;
}

void sa1sh_context_attach(sa1_context *ctx)
{
    (void)sh_make(ctx);
}

void sa1sh_context_free(sa1_context *ctx)
{
    sa1sh_state *s = NULL;
    uint32_t i;
    if (ctx == NULL) {
        return;
    }
    tab_lock();
    for (i = 0; i < SH_TABLE; i++) {
        if (g_tab[i].ctx == ctx) {
            s = g_tab[i].s;
            g_tab[i].ctx = NULL;
            g_tab[i].s = NULL;
        }
    }
    tab_unlock();
    if (s != NULL) {
        s->magic = 0;
        sa1_mem_free(ctx, s);
    }
}

/* the slot index of a live character id, or -1 */
static int32_t sh_index(const sa1_context *ctx, sa1_character_id id)
{
    uint32_t slot = ((uint32_t)id & 0xFFFFu) - 1u, gen = ((uint32_t)id >> 16) & 0x7FFFu;
    if (id <= 0 || slot >= SA1_MAX_INSTANCES || ctx->inst[slot] == NULL || ctx->inst_gen[slot] != gen) {
        return -1;
    }
    return (int32_t)slot;
}

sa1_status sa1sh_test_slot(const sa1_context *ctx, sa1_character_id id, sa1sh_slot *out)
{
    const sa1sh_state *s;
    int32_t k;
    if (ctx == NULL || out == NULL) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    s = sa1sh_of(ctx);
    k = sh_index(ctx, id);
    if (s == NULL || k < 0) {
        return SA1_ERR_NOT_FOUND;
    }
    *out = s->slot[k];
    return SA1_OK;
}

#if defined(SA1_API_SET_HOST)
/* ---- the public calls (libsa1.h "SET host state") ----------------------------------------------------------------- */
#if !defined(SA1_NO_WORLD)
/* chunk B's code in this build's code map: the checkpoint (the restore and the Save Point) and the switch (the flag setter
 * and the switch). Without it every call refuses (gsa1_100_b2.md 4.1: B's rows then stay available 0 too) */
static sa1_status sh_need_b(sa1_context *ctx, const char *call, int cp)
{
    uint32_t a = cp ? SA1SH_FN_RESTORE : SA1SH_FN_FLAG_SET, b = cp ? SA1SH_FN_SAVEPOINT : SA1SH_FN_SWITCH;
    if (!sa1w_set_exec_native(a) || !sa1w_set_exec_native(b)) {
        return sa1_refuse(ctx, SA1_ERR_UNSUPPORTED, SA1_LOG_DEBUG, "%s: B did not land in this build (no code for %08X / %08X)", call,
                        (unsigned)a, (unsigned)b);
    }
    return SA1_OK;
}

static sa1_status sh_need_records(sa1_context *ctx, const char *call)
{
    const sa1set_registry *R = sa1set_registry_of(ctx);
    if (R == NULL || R->count == 0) {
        return sa1_refuse(ctx, SA1_ERR_UNSUPPORTED, SA1_LOG_DEBUG, "%s: no SET records in this context (the host state lives in the worlds "
                        "that hold records)", call);
    }
    return SA1_OK;
}
#endif

/* the common head of the four calls: the character (id 0: none), the build, the records, the host state */
static sa1_status sh_head(sa1_context *ctx, const char *call, sa1_character_id id, int need_id, int cp, int32_t *slot,
                          sa1sh_state **out)
{
    sa1_status st;
    *out = NULL;
    *slot = -1;
    if (need_id) {
        *slot = sh_index(ctx, id);
        if (*slot < 0) {
            return sa1_fail(ctx, SA1_ERR_NOT_FOUND, "%s: no character %d", call, (int)id);
        }
    }
#if defined(SA1_NO_WORLD)
    (void)cp;
    (void)st;
    return sa1_fail(ctx, SA1_ERR_NOT_IMPLEMENTED, "%s: this libsa1 build has no world core (SA1_NO_WORLD)", call);
#else
    st = sh_need_b(ctx, call, cp);
    if (st != SA1_OK) {
        return st;
    }
    st = sh_need_records(ctx, call);
    if (st != SA1_OK) {
        return st;
    }
    *out = sh_make(ctx);
    if (*out == NULL) {
        return sa1_fail(ctx, SA1_ERR_OUT_OF_MEMORY, "%s: cannot make the context's host state (%u bytes, or %u contexts)",
                        call, (unsigned)sizeof(sa1sh_state), (unsigned)SH_TABLE);
    }
    return SA1_OK;
#endif
}

sa1_status sa1_set_checkpoint_get(sa1_context *ctx, sa1_character_id id, sa1_set_checkpoint *out)
{
    sa1_set_checkpoint cp;
    sa1sh_state *S;
    int32_t k;
    sa1_status st;
    if (ctx == NULL || out == NULL) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    if (out->struct_size < SA1_SET_CHECKPOINT_MIN_SIZE) {
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "sa1_set_checkpoint_get: struct_size %u (at least %u)",
                        (unsigned)out->struct_size, (unsigned)SA1_SET_CHECKPOINT_MIN_SIZE);
    }
    st = sh_head(ctx, "sa1_set_checkpoint_get", id, 1, 1, &k, &S);
    if (st != SA1_OK) {
        return st;
    }
    memset(&cp, 0, sizeof cp);
    cp.struct_size = sizeof cp;
#if !defined(SA1_NO_WORLD)
    {
        struct sa1g_world *w = sa1_character_world(ctx, id);
        const sa1sh_slot *sl = &S->slot[k];
        if (w == NULL) {
            return sa1_refuse(ctx, SA1_ERR_UNSUPPORTED, SA1_LOG_DEBUG, "sa1_set_checkpoint_get: character %d has no world (a puppet, or "
                            "before its first tick)", (int)id);
        }
        if (sl->id != id || !sa1wsh_fresh(w, sl)) {
            return sa1_refuse(ctx, SA1_ERR_UNSUPPORTED, SA1_LOG_DEBUG, "sa1_set_checkpoint_get: character %d's world has run no pair with "
                            "records since it was made", (int)id);
        }
        if (sl->snap_valid) {
            const uint8_t *b = sl->snap;
            float p[3];
            cp.valid = 1;
            cp.stage = sa1_rd16(b + 0);
            cp.minute = b[2];
            cp.second = b[3];
            cp.frame = b[4];
            p[0] = sa1_rdf32(b + 0x0C);
            p[1] = sa1_rdf32(b + 0x10);
            p[2] = sa1_rdf32(b + 0x14);
            sa1_to_host_point(ctx, p, cp.position);
            cp.angle[0] = sa1_rds32(b + 0x18);
            cp.angle[1] = sa1_rds32(b + 0x1C);
            cp.angle[2] = sa1_rds32(b + 0x20);
            cp.record = sl->snap_record;
            cp.step = sl->snap_step;
        }
    }
#endif
    sa1_copy_out(out, &cp, sizeof cp);
    return SA1_OK;
}

sa1_status sa1_set_checkpoint_put(sa1_context *ctx, sa1_character_id id, const sa1_set_checkpoint *in)
{
    sa1_set_checkpoint c;
    sa1sh_state *S;
    int32_t k;
    uint32_t i;
    float lim;
    sa1_status st;
    if (ctx == NULL || in == NULL) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    if (in->struct_size < SA1_SET_CHECKPOINT_MIN_SIZE) {
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "sa1_set_checkpoint_put: struct_size %u (at least %u)",
                        (unsigned)in->struct_size, (unsigned)SA1_SET_CHECKPOINT_MIN_SIZE);
    }
    memset(&c, 0, sizeof c);
    memcpy(&c, in, in->struct_size < sizeof c ? in->struct_size : sizeof c);
    if (c.valid != 1u || (c.flags & ~SA1_SET_CP_KEEP_RINGS) != 0 || c.reserved != 0 || c.stage > 0xFFFFu ||
        c.minute > 99u || c.second > 59u || c.frame > 59u) {
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "sa1_set_checkpoint_put: valid %u (1), flags 0x%X (SA1_SET_CP_*), "
                        "reserved %u (0), stage %u (0..65535), clock %u:%u:%u (0..99, 0..59, 0..59)", (unsigned)c.valid,
                        (unsigned)c.flags, (unsigned)c.reserved, (unsigned)c.stage, (unsigned)c.minute,
                        (unsigned)c.second, (unsigned)c.frame);
    }
    lim = SH_MAX_SA1 * ctx->coords.scale;
    for (i = 0; i < 3; i++) {
        if (!sa1_finite(c.position[i]) || fabsf(c.position[i]) > lim) {
            return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "sa1_set_checkpoint_put: position[%u] %g (finite, within %g host "
                            "units)", (unsigned)i, (double)c.position[i], (double)lim);
        }
    }
    st = sh_head(ctx, "sa1_set_checkpoint_put", id, 1, 1, &k, &S);
    if (st != SA1_OK) {
        return st;
    }
#if !defined(SA1_NO_WORLD)
    {
        struct sa1g_world *w = NULL;
        sa1sh_slot *sl = &S->slot[k];
        /* the world now (as the other per-character calls: a world built here is the one the first tick runs) */
        st = sa1w_character_world_ensure(ctx, id, &w);
        if (SA1_FAILED(st) || w == NULL) {
            return SA1_FAILED(st) ? st : sa1_refuse(ctx, SA1_ERR_UNSUPPORTED, SA1_LOG_DEBUG, "sa1_set_checkpoint_put: "
                                                    "character %d has no world (a puppet)", (int)id);
        }
        if (sa1wsh_char_slot(w) != 0) {
            return sa1_refuse(ctx, SA1_ERR_UNSUPPORTED, SA1_LOG_DEBUG, "sa1_set_checkpoint_put: character %d is a follower (player 0 of its "
                            "world is the leader's proxy; the checkpoint is its leader's)", (int)id);
        }
        sl->put_flags = c.flags;
        memcpy(sl->put_pos, c.position, sizeof sl->put_pos);
        memcpy(sl->put_ang, c.angle, sizeof sl->put_ang);
        sl->put_stage = c.stage;
        sl->put_min = c.minute;
        sl->put_sec = c.second;
        sl->put_frame = c.frame;
        sl->put_id = id;            /* last: the world applies it at its next pair start with records */
    }
#endif
    return SA1_OK;
}

sa1_status sa1_set_switch_get(sa1_context *ctx, sa1_character_id id, uint32_t *on_bits, uint32_t *changed_bits)
{
    sa1sh_state *S;
    int32_t k;
    sa1_status st;
    if (on_bits != NULL) {
        *on_bits = 0;
    }
    if (changed_bits != NULL) {
        *changed_bits = 0;
    }
    if (ctx == NULL) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    st = sh_head(ctx, "sa1_set_switch_get", id, 1, 0, &k, &S);
    if (st != SA1_OK) {
        return st;
    }
#if !defined(SA1_NO_WORLD)
    {
        struct sa1g_world *w = sa1_character_world(ctx, id);
        sa1sh_slot *sl = &S->slot[k];
        if (w == NULL) {
            return sa1_refuse(ctx, SA1_ERR_UNSUPPORTED, SA1_LOG_DEBUG, "sa1_set_switch_get: character %d has no world (a puppet, or before "
                            "its first tick)", (int)id);
        }
        if (sl->id != id || !sa1wsh_fresh(w, sl) || !sl->sw_read) {
            return sa1_refuse(ctx, SA1_ERR_UNSUPPORTED, SA1_LOG_DEBUG, "sa1_set_switch_get: character %d's world has run no pair with "
                            "records since it was made", (int)id);
        }
        if (on_bits != NULL) {
            *on_bits = sl->sw_seen;
        }
        if (changed_bits != NULL) {
            *changed_bits = sl->sw_changed;
        }
        sl->sw_changed = 0;         /* the host has read them: its next put may write those ids again */
    }
#endif
    return SA1_OK;
}

sa1_status sa1_set_switch_put(sa1_context *ctx, uint32_t on_bits)
{
    sa1sh_state *S;
    int32_t k;
    sa1_status st;
    if (ctx == NULL) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    st = sh_head(ctx, "sa1_set_switch_put", 0, 0, 0, &k, &S);
    if (st != SA1_OK) {
        return st;
    }
    S->sw_on = on_bits;
    S->sw_version++;
    if (S->sw_version == 0) {
        S->sw_version = 1;          /* 0 means "none yet" in a world's slot */
    }
    return SA1_OK;
}
#endif /* SA1_API_SET_HOST */
