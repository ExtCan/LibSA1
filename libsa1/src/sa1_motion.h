/*
 * sa1_motion.h - host motions (SA1_API_MOTION, libsa1 0.7, G-SA1 1.0.0-beta2; include/libsa1.h "host motions"; sadc
 * docs/research/gsa1_100_photo.md 6, 8.1, 10). Internal: the header between the asset-layer side (src/sa1_motion.c: the .saanim
 * parser, the context's registry of loaded motions, the public API; plain C99, no world headers) and the world side
 * (src/world/sa1_world_motion.c: a world's animation block in segment 0x18 and its copies; src/world/sa1_world_emote.c: the
 * queue's MOTION steps). Only opaque world types cross it.
 *
 * Lane b2-p1 (sadc docs/research/gsa1_100_b2.md 4.2). The public functions are compiled only once include/libsa1.h has the
 * sections "host motions" and "the longer queue" (#if defined(SA1_API_MOTION)); everything here is always compiled.
 */
#ifndef SA1_MOTION_H
#define SA1_MOTION_H

#include "sa1_internal.h"

struct sa1g_world;
struct sa1em_motion_block;

/* the numbers of the header's section (checked against it in src/sa1_motion.c when it is there) */
#define SA1MO_MAX_FILE      (16u << 20)
#define SA1MO_MIN_FILE      32u
#define SA1MO_MAX_PARTS     128u
#define SA1MO_MAX_FRAMES    36000u
#define SA1MO_MAX_COPY      (8u << 20)
#define SA1MO_MAX_LOADED    4096u
#define SA1MO_WORLD_BUDGET  (8u << 20)
#define SA1MO_DESC          128u
#define SA1MO_MAX_CHUNKS    64u
#define SA1MO_MAX_POS       100000.0f       /* photo 6.4: position values */
#define SA1MO_MAX_ANG       16777216        /* 256 turns */
#define SA1MO_MAX_SCL       1000.0f
#define SA1MO_F_CURVES      0x1u            /* SA1_MOTIONF_CURVES */

/* a distinct key list of a motion: `count` keys of 16 bytes from the file; `ang`: a rotation list (int32 values), else floats */
typedef struct sa1mo_list {
    uint32_t count;
    uint32_t key0;                  /* its first key in sa1mo_motion.fkeys (floats) or .akeys (angles) */
    uint32_t ang;
} sa1mo_list;

/* a loaded motion: the canonical form of a checked file, in one host allocation */
typedef struct sa1mo_motion {
    uint32_t id;                    /* sa1_motion_id: (generation << 16) | (slot + 1) */
    uint32_t parts, frames, type, nf, flags;   /* nf: the channels per node (2 for type 3, 3 for type 7) */
    uint32_t nlists, nfkeys, nakeys;
    uint32_t copy_bytes;            /* a world's copy: the header, the per-node table, every list with its stop key */
    uint32_t pos_keyed;             /* parts besides the root with a position list (the fit check needs 8) */
    int16_t *chan;                  /* parts x nf: the list of each node channel (position, rotation, scale), -1: none */
    sa1mo_list *lists;
    sa1_key3 *fkeys;
    sa1_keya *akeys;
    sa1_motion view;                /* the same keys as sa1_internal.h's motion (the CPU pose of a hidden pair, src/sa1_character.c) */
    sa1_motion_node *vnodes;
    uint32_t released;              /* the host freed it while a world held it: freed when the last holder lets go */
    char desc[SA1MO_DESC];
} sa1mo_motion;

/* the last parse's reads through the counting accessors (tests: L3 asks for 0 outside the buffer) */
typedef struct sa1mo_parse_stats {
    uint64_t reads, outside;
    size_t alloc;                   /* bytes of the one allocation (0 on a refusal) */
} sa1mo_parse_stats;

/* parses and checks a file into a new canonical motion (one allocation, made after every check); NULL on a refusal with the
   reason in why (photo 6.4's sentences) and *st (SA1_ERR_INVALID_ARGUMENT, SA1_ERR_OUT_OF_MEMORY). Any thread: only the host's
   allocator of ctx */
sa1mo_motion *sa1mo_parse(const sa1_context *ctx, const void *bytes, size_t size, sa1_status *st, char *why, size_t n,
                          sa1mo_parse_stats *stats);
void sa1mo_motion_destroy(const sa1_context *ctx, sa1mo_motion *m);

/* the registry (ctx->motion, made on the first use; freed with the disc) */
const sa1mo_motion *sa1mo_find(const sa1_context *ctx, uint32_t id);        /* the host's view: NULL when freed */
const sa1mo_motion *sa1mo_find_any(const sa1_context *ctx, uint32_t id);    /* also a released one a world still holds */
void sa1mo_free(sa1_context *ctx);                                          /* sa1_unload_disc */
void sa1mo_sweep(sa1_context *ctx);         /* frees the released motions no world holds any more */
void sa1mo_last_stats(const sa1_context *ctx, sa1mo_parse_stats *out);       /* tests */
uint32_t sa1mo_loaded(const sa1_context *ctx);                              /* tests: motions in the registry */

/* the body a kind's MOTION steps play on, in the charset of `kind` (kind 8: the Super body): its node count, 0 when not loaded */
uint32_t sa1mo_body_nodes(const sa1_context *ctx, int32_t kind);
/* the fit of a motion on a kind's body: SA1_OK (*warn the fit check), SA1_ERR_UNSUPPORTED (why: the parts), SA1_ERR_NOT_LOADED */
sa1_status sa1mo_fit(const sa1_context *ctx, const sa1mo_motion *m, int32_t kind, uint32_t *warn, char *why, size_t n);
/* the fit check's number: the median of |key0 - the body's part position| / |the body's part position| over the parts besides
   the root with a position list (*count of them; 0: no such part, or another part count); it warns above SA1MO_FIT_MEDIAN with
   8 or more such parts (photo 6.5; test L8 measures the threshold on the game's own motions) */
float sa1mo_fit_median(const sa1_context *ctx, const sa1mo_motion *m, int32_t kind, uint32_t *count);
#define SA1MO_FIT_MEDIAN 0.25f

/* the self-check line (gsa1_100_b2.md 11): logged once per context at the first animation block of any world ("animation files:
   libsa1 motion reader ready (API 1) ...") and once per further kind, with the free extension space measured in that world */
void sa1mo_note_block(sa1_context *ctx, int32_t kind, uint32_t free_before, uint32_t block_bytes);

/* ---- the world side (src/world/sa1_world_motion.c; not in SA1_NO_WORLD builds) ----------------------------------------------- */
/* a copy's key: a MOTION step's motion id (bit 31 clear), an EVENT entry's SA1MO_KEY_EVENT(kind, index) */
#define SA1MO_KEY_EVENT(kind, index) (0x80000000u | ((uint32_t)(kind) & 0xFFu) << 20 | ((uint32_t)(index) & 0xFFFFFu))
#define SA1MO_WORLD_COPIES  96u         /* copies one world's block holds at once (a running 32-step emote and a new one) */
#define SA1MO_EXT_RESERVE   (1u << 20)  /* segment 0x18 left to its lazy users when a world makes its block (L11) */

/* the guest address of the world's copy of a loaded motion / a cutscene animation's block, made now if needed (between ticks,
   the API side). 0 with *st: SA1_ERR_LIMIT (the block is full: "the emote is too long"), SA1_ERR_OUT_OF_MEMORY (no room for the
   block in segment 0x18) */
uint32_t sa1mo_world_copy_motion(sa1_context *ctx, struct sa1g_world *w, const sa1mo_motion *m, sa1_status *st);
uint32_t sa1mo_world_copy_event(sa1_context *ctx, struct sa1g_world *w, uint32_t key, const struct sa1em_motion_block *b,
                                sa1_status *st);
/* drops every copy whose key is not in keys[0..n) (the running emote's and the new request's) */
void sa1mo_world_keep(struct sa1g_world *w, const uint32_t *keys, uint32_t n);
/* empties the block (no emote holds a copy); a world without a block: nothing */
void sa1mo_world_empty(struct sa1g_world *w);
/* tests and diagnostics */
typedef struct sa1mo_world_stats {
    uint32_t has_block, block_bytes, copies, used_bytes, largest_gap;
    uint32_t copies_made, bytes_made, reused, refused, empties;
    uint32_t free_before;           /* segment 0x18's free bytes when the block was made */
} sa1mo_world_stats;
void sa1mo_world_stats_get(const struct sa1g_world *w, sa1mo_world_stats *out);
/* the guest address of a copy by key (0: none), for tests */
uint32_t sa1mo_world_copy_of(const struct sa1g_world *w, uint32_t key);

/* src/world/sa1_world_emote.c: 1 while the world's emote holds a copy of motion `id` (its plan or its latched request) */
int sa1mo_world_holds(const struct sa1g_world *w, uint32_t id);
/* src/world/sa1_world_emote.c, for src/sa1_character.c (the CPU pose of a hidden pair, the render hint): 1 when the queue head
   draws a MOTION step now; *mo (ctx and mo may be NULL) its canonical motion's view, *frame the head's frame */
int sa1mo_world_drawn(const sa1_context *ctx, const struct sa1g_world *w, const sa1_motion **mo, float *frame);

#endif /* SA1_MOTION_H */