/*
 * sa1_motion.c - host motions, the asset-layer side (SA1_API_MOTION, libsa1 0.7, G-SA1 1.0.0-beta2; include/libsa1.h "host
 * motions"; sadc docs/research/gsa1_100_photo.md 6.2-6.7, 8.1, 10 L1-L3, L8; lane b2-p1 of gsa1_100_b2.md 4.2).
 *
 * THE PARSER (photo 6.4). A .saanim of version 2 is: "SAANIM", 0, the version (2); the motion's offset (an NJS_MOTION of 12
 * bytes, a multiple of 4, at least 20); the metadata's offset (0, or at least the motion + 12); the part count (bit 31: 16-bit
 * rotations, refused); key lists; the per-node table; the motion; the metadata chunks (a 4-letter tag, a 32-bit size, the data:
 * LABL the parts' names, skipped; DESC a description, kept as printable ASCII; END). Every offset is from the file's start, every
 * value little-endian. Every read goes through mo_u32 / mo_u16 / mo_u8, which count it and answer 0 (counting it "outside") for
 * a byte past the buffer: every read is checked against the buffer's length before it is made, so a correct parser never counts
 * one outside (test L3). The rules come from the game's own motion code (photo 6.3): type 3 or 7 only (the weld evaluator
 * 8C057BC0 takes the channels by position); a list with an offset has 2 keys or more (the key search 8C03FEB8 loops for ever
 * on 0); every list starts at frame 0, ends at nbFrame - 1 and rises strictly (8C057BC0's key scan has no count); the inp_fn
 * channels equal the type's, curve bits 0x40 / 0x80 allowed (masked off by the dispatcher 8C03FE1A: straight lines). The values:
 * positions finite within 100,000, scales finite within 1,000, angles within 256 turns. Lists are kept once per distinct
 * (offset, count); a list used as a rotation and as a position or scale is refused, and the distinct lists together may not
 * take more bytes than the file (an aliasing file cannot grow memory: the one allocation stays within the file's size plus
 * about 10 KB). That last rule ("damaged (the key lists overlap)") can also refuse a made-up file whose lists each pass every
 * row: a list's offset has no alignment rule, so lists that start inside one another at other offsets count once each; SA
 * Tools writes each list once. The world's copy (src/world/sa1_world_motion.c) of a motion is at most SA1_MOTION_MAX_COPY.
 *
 * THE REGISTRY (ctx->motion, made at the first use, freed with the disc by sa1_unload_disc): up to SA1_MOTION_MAX_LOADED
 * motions; an id is (generation << 16) | (slot + 1), never 0, bit 31 clear. sa1_motion_free of a motion a world's emote still
 * holds (sa1mo_world_holds) takes the id away at once and frees the memory when the last holder lets go (sa1mo_sweep, at the
 * next load, free or emote_ex call): the CPU pose of a hidden pair reads the canonical keys while the copy plays.
 *
 * THE FIT (photo 6.5): the parts must equal the body's (the kind's main object: kind 8's is the Super body). The fit check's
 * warning (the median of |key0 - the body's part position| / |the body's part position| over 8 or more keyed parts above 0.25)
 * was measured by test L8 on the game's own motions and dropped by photo 6.5's own rule (it doubted some of Sonic's own):
 * sa1_motion_fits' *warn is 0; the folder decides whose a file is (Sonic, Knuckles and Big have 73 parts).
 */
#include "sa1_internal.h"
#include "sa1_api_world.h"
#include "sa1_motion.h"

#include <stdio.h>
#include <string.h>

#if defined(SA1_API_MOTION)
typedef char sa1mo_numbers_check[(SA1_MOTION_MAX_FILE == SA1MO_MAX_FILE && SA1_MOTION_MAX_PARTS == SA1MO_MAX_PARTS &&
                                   SA1_MOTION_MAX_FRAMES == SA1MO_MAX_FRAMES && SA1_MOTION_MAX_COPY == SA1MO_MAX_COPY &&
                                   SA1_MOTION_MAX_LOADED == SA1MO_MAX_LOADED &&
                                   SA1_MOTION_WORLD_BUDGET == SA1MO_WORLD_BUDGET && SA1_MOTIONF_CURVES == SA1MO_F_CURVES &&
                                   sizeof(((sa1_motion_info *)0)->description) == SA1MO_DESC)
                                      ? 1
                                      : -1];
#endif
typedef char sa1mo_key_check[(sizeof(sa1_key3) == 16 && sizeof(sa1_keya) == 16) ? 1 : -1];

#define SA1MO_MAGIC 0x4E4F4D53u         /* "SMON" */
#define MO_USE_POS  1u
#define MO_USE_ANG  2u
#define MO_USE_SCL  4u

typedef struct sa1mo_state {
    uint32_t magic;
    sa1mo_motion *slot[SA1MO_MAX_LOADED];
    uint16_t gen[SA1MO_MAX_LOADED];
    uint32_t count;
    sa1mo_parse_stats last;
    uint32_t ready_logged;
    uint32_t kinds_logged;
} sa1mo_state;

/* ---- the counting accessors ------------------------------------------------------------------------------------------- */
typedef struct mo_rd {
    const uint8_t *d;
    size_t n;
    uint64_t reads, outside;
} mo_rd;

static int mo_has(const mo_rd *r, uint64_t off, uint64_t len)
{
    return off <= (uint64_t)r->n && len <= (uint64_t)r->n - off;
}

static uint32_t mo_u32(mo_rd *r, uint64_t off)
{
    r->reads++;
    if (!mo_has(r, off, 4)) {
        r->outside++;
        return 0;
    }
    return sa1_rd32(r->d + (size_t)off);
}

static uint32_t mo_u16(mo_rd *r, uint64_t off)
{
    r->reads++;
    if (!mo_has(r, off, 2)) {
        r->outside++;
        return 0;
    }
    return sa1_rd16(r->d + (size_t)off);
}

static uint32_t mo_u8(mo_rd *r, uint64_t off)
{
    r->reads++;
    if (!mo_has(r, off, 1)) {
        r->outside++;
        return 0;
    }
    return r->d[(size_t)off];
}

static float mo_f32(mo_rd *r, uint64_t off)
{
    uint32_t u = mo_u32(r, off);
    float f;
    memcpy(&f, &u, sizeof f);
    return f;
}

static int mo_finite(float f)
{
    uint32_t u;
    memcpy(&u, &f, sizeof u);
    return (u & 0x7F800000u) != 0x7F800000u;
}

static float mo_abs(float f)
{
    return f < 0.0f ? -f : f;
}

/* ---- the parser ------------------------------------------------------------------------------------------------------- */
typedef struct mo_ul {
    uint32_t off, count, use;
} mo_ul;

typedef struct mo_scan {
    uint32_t parts, frames, type, nf, inp, mdata, meta, flags;
    uint32_t nul, nfkeys, nakeys, pos_keyed;
    uint64_t key_bytes, copy_bytes;
    mo_ul ul[SA1MO_MAX_PARTS * 3u];
    int16_t chan[SA1MO_MAX_PARTS * 3u];
    char desc[SA1MO_DESC];
} mo_scan;

/* one distinct list's keys for one use (photo 6.4: frames 0 .. nbFrame - 1, rising; the values' bounds) */
static int mo_check_list(mo_rd *r, uint32_t part, uint32_t off, uint32_t count, uint32_t frames, uint32_t use, char *why,
                         size_t n)
{
    uint32_t k, j, prev = 0;
    for (k = 0; k < count; k++) {
        uint64_t at = (uint64_t)off + 16u * (uint64_t)k;
        uint32_t f = mo_u32(r, at);
        if (k == 0 && f != 0u) {
            snprintf(why, n, "part %u: its keys do not start at 0", (unsigned)part);
            return 0;
        }
        if (k > 0 && f <= prev) {
            snprintf(why, n, "part %u: its keys go back", (unsigned)part);
            return 0;
        }
        prev = f;
        for (j = 0; j < 3u; j++) {
            if (use & MO_USE_ANG) {
                int32_t a = (int32_t)mo_u32(r, at + 4u + 4u * j);
                if (a > SA1MO_MAX_ANG || a < -SA1MO_MAX_ANG) {
                    snprintf(why, n, "part %u: a rotation out of range", (unsigned)part);
                    return 0;
                }
            } else {
                float v = mo_f32(r, at + 4u + 4u * j);
                if ((use & MO_USE_POS) && (!mo_finite(v) || mo_abs(v) > SA1MO_MAX_POS)) {
                    snprintf(why, n, "part %u: a position out of range", (unsigned)part);
                    return 0;
                }
                if ((use & MO_USE_SCL) && (!mo_finite(v) || mo_abs(v) > SA1MO_MAX_SCL)) {
                    snprintf(why, n, "part %u: a scale out of range", (unsigned)part);
                    return 0;
                }
            }
        }
    }
    if (prev != frames - 1u) {
        snprintf(why, n, "part %u: its keys do not end at the last frame", (unsigned)part);
        return 0;
    }
    return 1;
}

/* the metadata chunks: at most 64; LABL and unknown tags skipped; DESC kept as printable ASCII; END or the file's end ends */
static int mo_chunks(mo_rd *r, mo_scan *s, char *why, size_t n)
{
    uint64_t pos = s->meta;
    uint32_t k, have_desc = 0;
    s->desc[0] = 0;
    if (s->meta == 0u) {
        return 1;
    }
    for (k = 0; k < SA1MO_MAX_CHUNKS; k++) {
        uint32_t t0, t1, t2, t3, size;
        if (pos == (uint64_t)r->n) {
            return 1;
        }
        if (!mo_has(r, pos, 8)) {
            break;
        }
        t0 = mo_u8(r, pos);
        t1 = mo_u8(r, pos + 1u);
        t2 = mo_u8(r, pos + 2u);
        t3 = mo_u8(r, pos + 3u);
        size = mo_u32(r, pos + 4u);
        if (!mo_has(r, pos + 8u, size)) {
            break;
        }
        if (t0 == 'E' && t1 == 'N' && t2 == 'D' && t3 == 0u) {
            return 1;
        }
        if (t0 == 'D' && t1 == 'E' && t2 == 'S' && t3 == 'C' && !have_desc) {
            uint32_t i, o = 0;
            for (i = 0; i < size && o + 1u < SA1MO_DESC; i++) {
                uint32_t ch = mo_u8(r, pos + 8u + i);
                if (ch == 0u) {
                    break;
                }
                if (ch >= 0x20u && ch <= 0x7Eu) {
                    s->desc[o++] = (char)ch;
                }
            }
            s->desc[o] = 0;
            have_desc = 1;
        }
        pos += 8u + (uint64_t)size;
    }
    if (k == SA1MO_MAX_CHUNKS && pos == (uint64_t)r->n) {
        return 1;   /* the 64th chunk ends at the file's end (photo 6.4: at most 64; the end of the file ends) */
    }
    snprintf(why, n, "damaged (description chunks)");
    return 0;
}

/* every check of photo 6.4 over the whole file; nothing allocated */
static int mo_scan_file(mo_rd *r, mo_scan *s, char *why, size_t n)
{
    static const uint8_t k_magic[7] = { 'S', 'A', 'A', 'N', 'I', 'M', 0 };
    uint32_t i, c, mo, ver;
    memset(s, 0, sizeof *s);
    if (r->n > SA1MO_MAX_FILE) {
        snprintf(why, n, "too big (over 16 MB)");
        return 0;
    }
    if (r->n < SA1MO_MIN_FILE) {
        snprintf(why, n, "not an SA Tools animation");
        return 0;
    }
    for (i = 0; i < 7u; i++) {
        if (mo_u8(r, i) != k_magic[i]) {
            snprintf(why, n, "not an SA Tools animation");
            return 0;
        }
    }
    ver = mo_u8(r, 7);
    if (ver != 2u) {
        snprintf(why, n, "made by an older or newer SA Tools (version %u)", (unsigned)ver);
        return 0;
    }
    mo = mo_u32(r, 8);
    if ((mo & 3u) != 0u || mo < 20u || !mo_has(r, mo, 12)) {
        snprintf(why, n, "damaged (the motion is outside the file)");
        return 0;
    }
    s->meta = mo_u32(r, 12);
    if (s->meta != 0u && ((uint64_t)s->meta < (uint64_t)mo + 12u || ((size_t)s->meta != r->n && !mo_has(r, s->meta, 8)))) {
        snprintf(why, n, "damaged (the description is outside the file)");
        return 0;
    }
    s->parts = mo_u32(r, 16);
    if (s->parts & 0x80000000u) {
        snprintf(why, n, "uses 16-bit rotations (chao-style); not in 1.0.0");
        return 0;
    }
    if (s->parts == 0u || s->parts > SA1MO_MAX_PARTS) {
        snprintf(why, n, "made for a model with %u parts (at most %u)", (unsigned)s->parts, (unsigned)SA1MO_MAX_PARTS);
        return 0;
    }
    s->mdata = mo_u32(r, mo);
    s->frames = mo_u32(r, (uint64_t)mo + 4u);
    s->type = mo_u16(r, (uint64_t)mo + 8u);
    s->inp = mo_u16(r, (uint64_t)mo + 10u);
    if (s->frames < 2u) {
        snprintf(why, n, "too short");
        return 0;
    }
    if (s->frames > SA1MO_MAX_FRAMES) {
        snprintf(why, n, "longer than 10 minutes");
        return 0;
    }
    if (s->type != 3u && s->type != 7u) {
        snprintf(why, n, "a face, camera or other kind of animation: only body animations");
        return 0;
    }
    s->nf = s->type == 7u ? 3u : 2u;
    if ((s->inp & 0x0Fu) != s->nf || (s->inp & ~0xCFu) != 0u) {
        snprintf(why, n, "damaged (channels)");
        return 0;
    }
    s->flags = (s->inp & 0xC0u) ? SA1MO_F_CURVES : 0u;
    if (s->mdata < 20u || !mo_has(r, s->mdata, 8ull * s->nf * s->parts)) {
        snprintf(why, n, "damaged (the part table is outside the file)");
        return 0;
    }
    s->copy_bytes = 16u + ((8ull * s->nf * s->parts + 15u) & ~15ull);   /* the header (12, padded), the per-node table (padded) */
    for (i = 0; i < s->parts; i++) {
        for (c = 0; c < s->nf; c++) {
            uint64_t ent = (uint64_t)s->mdata + 8ull * s->nf * i;
            uint32_t off = mo_u32(r, ent + 4u * c), cnt = mo_u32(r, ent + 4u * s->nf + 4u * c);
            uint32_t use = c == 0u ? MO_USE_POS : c == 1u ? MO_USE_ANG : MO_USE_SCL, u;
            int16_t *ch = &s->chan[s->nf * i + c];
            *ch = -1;
            if (off == 0u) {
                continue;
            }
            if (off < 20u || cnt < 2u || cnt > s->frames || !mo_has(r, off, 16ull * cnt)) {
                snprintf(why, n, "damaged (part %u: keys outside the file)", (unsigned)i);
                return 0;
            }
            for (u = 0; u < s->nul; u++) {
                if (s->ul[u].off == off && s->ul[u].count == cnt) {
                    break;
                }
            }
            if (u < s->nul) {
                if (((s->ul[u].use & MO_USE_ANG) != 0u) != (use == MO_USE_ANG)) {
                    snprintf(why, n, "damaged (part %u: one key list for a rotation and a position or scale)", (unsigned)i);
                    return 0;
                }
                if (!(s->ul[u].use & use)) {
                    if (!mo_check_list(r, i, off, cnt, s->frames, use, why, n)) {
                        return 0;
                    }
                    s->ul[u].use |= use;
                }
            } else {
                if (!mo_check_list(r, i, off, cnt, s->frames, use, why, n)) {
                    return 0;
                }
                s->ul[u].off = off;
                s->ul[u].count = cnt;
                s->ul[u].use = use;
                s->nul++;
                s->key_bytes += 16ull * cnt;
                s->copy_bytes += 16ull * (cnt + 1u);
                if (use == MO_USE_ANG) {
                    s->nakeys += cnt;
                } else {
                    s->nfkeys += cnt;
                }
            }
            *ch = (int16_t)u;
            if (c == 0u && i > 0u) {
                s->pos_keyed++;
            }
        }
    }
    if (s->key_bytes > (uint64_t)r->n) {
        snprintf(why, n, "damaged (the key lists overlap)");
        return 0;
    }
    if (s->copy_bytes > SA1MO_MAX_COPY) {
        uint64_t secs = (uint64_t)s->frames * SA1MO_MAX_COPY / s->copy_bytes / 60u;
        snprintf(why, n, "too long for one character (at most %u seconds)", (unsigned)secs);
        return 0;
    }
    return mo_chunks(r, s, why, n);
}

static size_t mo_align(size_t v)
{
    return (v + 15u) & ~(size_t)15u;
}

sa1mo_motion *sa1mo_parse(const sa1_context *ctx, const void *bytes, size_t size, sa1_status *st, char *why, size_t n,
                          sa1mo_parse_stats *stats)
{
    mo_rd r;
    mo_scan *s;
    sa1mo_motion *m = NULL;
    size_t o_chan, o_lists, o_nodes, o_f, o_a, total;
    uint8_t *base;
    uint32_t i, u, fk = 0, ak = 0;
    *st = SA1_ERR_INVALID_ARGUMENT;
    if (why != NULL && n > 0) {
        why[0] = 0;
    }
    if (stats != NULL) {
        memset(stats, 0, sizeof *stats);
    }
    if (ctx == NULL || bytes == NULL) {
        snprintf(why, n, "no bytes");
        return NULL;
    }
    r.d = (const uint8_t *)bytes;
    r.n = size;
    r.reads = 0;
    r.outside = 0;
    s = (mo_scan *)sa1_mem_alloc(ctx, sizeof *s);    /* (the scan's tables: 3 KB, freed below) */
    if (s == NULL) {
        *st = SA1_ERR_OUT_OF_MEMORY;
        snprintf(why, n, "out of memory");
        return NULL;
    }
    if (!mo_scan_file(&r, s, why, n)) {
        goto done;
    }
    o_chan = mo_align(sizeof(sa1mo_motion));
    o_lists = mo_align(o_chan + sizeof(int16_t) * s->parts * s->nf);
    o_nodes = mo_align(o_lists + sizeof(sa1mo_list) * (s->nul ? s->nul : 1u));
    o_f = mo_align(o_nodes + sizeof(sa1_motion_node) * s->parts);
    o_a = mo_align(o_f + sizeof(sa1_key3) * s->nfkeys);
    total = o_a + sizeof(sa1_keya) * s->nakeys;
    base = (uint8_t *)sa1_mem_alloc(ctx, total);
    if (base == NULL) {
        *st = SA1_ERR_OUT_OF_MEMORY;
        snprintf(why, n, "out of memory");
        goto done;
    }
    m = (sa1mo_motion *)(void *)base;
    m->parts = s->parts;
    m->frames = s->frames;
    m->type = s->type;
    m->nf = s->nf;
    m->flags = s->flags;
    m->nlists = s->nul;
    m->nfkeys = s->nfkeys;
    m->nakeys = s->nakeys;
    m->copy_bytes = (uint32_t)s->copy_bytes;
    m->pos_keyed = s->pos_keyed;
    m->chan = (int16_t *)(void *)(base + o_chan);
    m->lists = (sa1mo_list *)(void *)(base + o_lists);
    m->vnodes = (sa1_motion_node *)(void *)(base + o_nodes);
    m->fkeys = (sa1_key3 *)(void *)(base + o_f);
    m->akeys = (sa1_keya *)(void *)(base + o_a);
    memcpy(m->chan, s->chan, sizeof(int16_t) * s->parts * s->nf);
    memcpy(m->desc, s->desc, sizeof m->desc);
    /* the keys, read again through the accessors (every one checked by the scan) */
    for (u = 0; u < s->nul; u++) {
        sa1mo_list *L = &m->lists[u];
        uint32_t k;
        L->count = s->ul[u].count;
        L->ang = (s->ul[u].use & MO_USE_ANG) != 0u;
        L->key0 = L->ang ? ak : fk;
        for (k = 0; k < L->count; k++) {
            uint64_t at = (uint64_t)s->ul[u].off + 16u * (uint64_t)k;
            if (L->ang) {
                sa1_keya *K = &m->akeys[ak++];
                K->frame = mo_u32(&r, at);
                K->v[0] = (int32_t)mo_u32(&r, at + 4u);
                K->v[1] = (int32_t)mo_u32(&r, at + 8u);
                K->v[2] = (int32_t)mo_u32(&r, at + 12u);
            } else {
                sa1_key3 *K = &m->fkeys[fk++];
                K->frame = mo_u32(&r, at);
                K->v[0] = mo_f32(&r, at + 4u);
                K->v[1] = mo_f32(&r, at + 8u);
                K->v[2] = mo_f32(&r, at + 12u);
            }
        }
    }
    /* the CPU pose's view: sa1_internal.h's motion over the same keys */
    m->view.addr = 0;
    m->view.image = -1;
    m->view.num_frames = m->frames;
    m->view.type = (uint16_t)m->type;
    m->view.inp_fn = (uint16_t)m->nf;
    m->view.num_nodes = m->parts;
    m->view.nodes = m->vnodes;
    m->view.num_keys = m->nfkeys + m->nakeys;
    for (i = 0; i < m->parts; i++) {
        sa1_motion_node *V = &m->vnodes[i];
        int16_t cp = m->chan[m->nf * i], ca = m->chan[m->nf * i + 1u], cs = m->nf > 2u ? m->chan[m->nf * i + 2u] : (int16_t)-1;
        if (cp >= 0) {
            V->num_pos = m->lists[cp].count;
            V->pos = &m->fkeys[m->lists[cp].key0];
        }
        if (ca >= 0) {
            V->num_ang = m->lists[ca].count;
            V->ang = &m->akeys[m->lists[ca].key0];
        }
        if (cs >= 0) {
            V->num_scl = m->lists[cs].count;
            V->scl = &m->fkeys[m->lists[cs].key0];
        }
    }
    *st = SA1_OK;
    if (stats != NULL) {
        stats->alloc = total;
    }
done:
    if (stats != NULL) {
        stats->reads = r.reads;
        stats->outside = r.outside;
    }
    sa1_mem_free(ctx, s);
    return m;
}

void sa1mo_motion_destroy(const sa1_context *ctx, sa1mo_motion *m)
{
    if (m != NULL) {
        sa1_mem_free(ctx, m);
    }
}
/* ---- the registry ------------------------------------------------------------------------------------------------------ */
static sa1mo_state *mo_state(const sa1_context *ctx)
{
    sa1mo_state *S = ctx != NULL ? ctx->motion : NULL;
    return S != NULL && S->magic == SA1MO_MAGIC ? S : NULL;
}

static sa1mo_state *mo_state_make(sa1_context *ctx)
{
    sa1mo_state *S = mo_state(ctx);
    uint32_t i;
    if (S != NULL || ctx == NULL) {
        return S;
    }
    S = (sa1mo_state *)sa1_mem_alloc(ctx, sizeof *S);
    if (S == NULL) {
        return NULL;
    }
    S->magic = SA1MO_MAGIC;
    for (i = 0; i < SA1MO_MAX_LOADED; i++) {
        S->gen[i] = 1;
    }
    ctx->motion = S;
    return S;
}

static sa1mo_motion *mo_lookup(const sa1_context *ctx, uint32_t id, int any)
{
    const sa1mo_state *S = mo_state(ctx);
    uint32_t slot = (id & 0xFFFFu) - 1u, gen = (id >> 16) & 0x7FFFu;
    sa1mo_motion *m;
    if (S == NULL || id == 0u || (id & 0x80000000u) || slot >= SA1MO_MAX_LOADED || S->gen[slot] != gen) {
        return NULL;
    }
    m = S->slot[slot];
    if (m == NULL || m->id != id || (m->released && !any)) {
        return NULL;
    }
    return m;
}

const sa1mo_motion *sa1mo_find(const sa1_context *ctx, uint32_t id)
{
    return mo_lookup(ctx, id, 0);
}

const sa1mo_motion *sa1mo_find_any(const sa1_context *ctx, uint32_t id)
{
    return mo_lookup(ctx, id, 1);
}

uint32_t sa1mo_loaded(const sa1_context *ctx)
{
    const sa1mo_state *S = mo_state(ctx);
    return S != NULL ? S->count : 0u;
}

void sa1mo_last_stats(const sa1_context *ctx, sa1mo_parse_stats *out)
{
    const sa1mo_state *S = mo_state(ctx);
    if (S != NULL) {
        *out = S->last;
    } else {
        memset(out, 0, sizeof *out);
    }
}

/* 1 while a world of the context holds a copy of motion `id` */
static int mo_held(const sa1_context *ctx, uint32_t id)
{
#if !defined(SA1_NO_WORLD)
    uint32_t s;
    for (s = 0; s < SA1_MAX_INSTANCES; s++) {
        if (ctx->inst[s] != NULL) {
            sa1_character_id cid = (sa1_character_id)(((uint32_t)ctx->inst_gen[s] << 16) | (s + 1u));
            const struct sa1g_world *w = sa1_character_world(ctx, cid);
            if (w != NULL && sa1mo_world_holds(w, id)) {
                return 1;
            }
        }
    }
#else
    (void)ctx;
    (void)id;
#endif
    return 0;
}

static void mo_drop(sa1_context *ctx, sa1mo_state *S, uint32_t slot)
{
    sa1mo_motion_destroy(ctx, S->slot[slot]);
    S->slot[slot] = NULL;
    S->gen[slot] = (uint16_t)(((S->gen[slot] + 1u) & 0x7FFFu) ? ((S->gen[slot] + 1u) & 0x7FFFu) : 1u);
    S->count--;
}

void sa1mo_sweep(sa1_context *ctx)
{
    sa1mo_state *S = mo_state(ctx);
    uint32_t i;
    if (S == NULL) {
        return;
    }
    for (i = 0; i < SA1MO_MAX_LOADED; i++) {
        if (S->slot[i] != NULL && S->slot[i]->released && !mo_held(ctx, S->slot[i]->id)) {
            mo_drop(ctx, S, i);
        }
    }
}

void sa1mo_free(sa1_context *ctx)
{
    sa1mo_state *S = mo_state(ctx);
    uint32_t i;
    if (S == NULL) {
        return;
    }
    for (i = 0; i < SA1MO_MAX_LOADED; i++) {
        if (S->slot[i] != NULL) {
            sa1mo_motion_destroy(ctx, S->slot[i]);
        }
    }
    ctx->motion = NULL;
    sa1_mem_free(ctx, S);
}

/* ---- the body and the fit ---------------------------------------------------------------------------------------------- */
static const sa1_object *mo_body(const sa1_context *ctx, int32_t kind)
{
    const sa1_charset *cs;
    if (ctx == NULL || kind < 0 || kind >= SA1_CHAR_COUNT || !ctx->disc_loaded) {
        return NULL;
    }
    cs = &ctx->chars[kind];
    if (!cs->loaded || cs->main_object < 0 || (uint32_t)cs->main_object >= cs->objects.count) {
        return NULL;
    }
    return &SA1_VEC(cs->objects, sa1_object)[cs->main_object];
}

uint32_t sa1mo_body_nodes(const sa1_context *ctx, int32_t kind)
{
    const sa1_object *o = mo_body(ctx, kind);
    return o != NULL ? o->num_nodes : 0u;
}

static const char *mo_who(int32_t kind)
{
    static const char *const names[SA1_CHAR_COUNT] = { "Sonic", "Eggman", "Tails", "Knuckles", "Tikal", "Amy", "E-102", "Big",
                                                       "Super Sonic" };
    return kind >= 0 && kind < SA1_CHAR_COUNT ? names[kind] : "this character";
}

sa1_status sa1mo_fit(const sa1_context *ctx, const sa1mo_motion *m, int32_t kind, uint32_t *warn, char *why, size_t n)
{
    const sa1_object *o = mo_body(ctx, kind);
    if (warn != NULL) {
        *warn = 0;
    }
    if (why != NULL && n > 0) {
        why[0] = 0;
    }
    if (o == NULL) {
        snprintf(why, n, "%s is not loaded", mo_who(kind));
        return SA1_ERR_NOT_LOADED;
    }
    if (m->parts != o->num_nodes) {
        int32_t k;
        const char *same = NULL;
        if (m->parts == o->num_nodes + 1u && (kind == SA1_CHAR_SONIC || kind == SA1_CHAR_KNUCKLES || kind == SA1_CHAR_SUPER_SONIC)) {
            snprintf(why, n, "made for the %u-part spin ball", (unsigned)m->parts);
            return SA1_ERR_UNSUPPORTED;
        }
        for (k = 0; k < SA1_CHAR_COUNT && same == NULL; k++) {
            if (k != kind && k != SA1_CHAR_SUPER_SONIC && sa1mo_body_nodes(ctx, k) == m->parts) {
                same = mo_who(k);
            }
        }
        if (same != NULL) {
            snprintf(why, n, "made for a model with %u parts; %s has %u (this count is %s's)", (unsigned)m->parts, mo_who(kind),
                     (unsigned)o->num_nodes, same);
        } else {
            snprintf(why, n, "made for a model with %u parts; %s has %u", (unsigned)m->parts, mo_who(kind),
                     (unsigned)o->num_nodes);
        }
        return SA1_ERR_UNSUPPORTED;
    }
    /* the fit check of photo 6.5 (the keyed part positions at frame 0 against the body's own) is NOT kept: test L8 measured it on
       the game's own motions (MEASURED 2026-11-22: it doubted all 11 checkable Knuckles motions over Sonic's body, medians
       0.386-3.330, but also 1 of Sonic's own 9, median 3.562, and 2 of Knuckles' own 11), and photo 6.5 keeps it "only if it
       warns on most and never on Sonic's own". *warn stays 0; sa1mo_fit_median is the measure, for the tests */
    return SA1_OK;
}

float sa1mo_fit_median(const sa1_context *ctx, const sa1mo_motion *m, int32_t kind, uint32_t *count)
{
    const sa1_object *o = mo_body(ctx, kind);
    float ratio[SA1MO_MAX_PARTS];
    uint32_t i, nr = 0, a, b;
    *count = 0;
    if (o == NULL || m == NULL || m->parts != o->num_nodes) {
        return 0.0f;
    }
    for (i = 1; i < m->parts; i++) {
        int16_t c = m->chan[m->nf * i];
        const sa1_node *nd = &o->nodes[i];
        double bl = (double)nd->pos[0] * nd->pos[0] + (double)nd->pos[1] * nd->pos[1] + (double)nd->pos[2] * nd->pos[2], d = 0.0;
        uint32_t j;
        if (c < 0 || !(bl > 1e-4)) {
            continue;
        }
        for (j = 0; j < 3u; j++) {
            double e = (double)m->fkeys[m->lists[c].key0].v[j] - (double)nd->pos[j];
            d += e * e;
        }
        ratio[nr++] = (float)(sqrt(d) / sqrt(bl));
    }
    *count = nr;
    if (nr == 0u) {
        return 0.0f;
    }
    for (a = 1; a < nr; a++) {                  /* insertion sort: at most 127 */
        float v = ratio[a];
        for (b = a; b > 0 && ratio[b - 1u] > v; b--) {
            ratio[b] = ratio[b - 1u];
        }
        ratio[b] = v;
    }
    return (nr & 1u) ? ratio[nr / 2u] : 0.5f * (ratio[nr / 2u - 1u] + ratio[nr / 2u]);
}
/* ---- the self-check line (gsa1_100_b2.md 11; the beta-1 lesson: numbers filled at run time) ------------------------------ */
void sa1mo_note_block(sa1_context *ctx, int32_t kind, uint32_t free_before, uint32_t block_bytes)
{
    sa1mo_state *S = mo_state_make(ctx);
    const char *name = sa1_character_name(kind);
    if (S == NULL || kind < 0 || kind >= SA1_CHAR_COUNT || (S->kinds_logged & (1u << kind))) {
        return;
    }
    S->kinds_logged |= 1u << kind;
    if (!S->ready_logged) {
        S->ready_logged = 1;
        sa1_log(ctx, SA1_LOG_INFO, "animation files: libsa1 motion reader ready (API 1); %s: free extension space %u bytes "
                "before its animation block of %u bytes", name != NULL ? name : "?", (unsigned)free_before,
                (unsigned)block_bytes);
    } else {
        sa1_log(ctx, SA1_LOG_INFO, "animation files: %s: free extension space %u bytes before its animation block of %u bytes",
                name != NULL ? name : "?", (unsigned)free_before, (unsigned)block_bytes);
    }
}

/* ---- the public API (the section "host motions" of include/libsa1.h) ---------------------------------------------------- */
#if defined(SA1_API_MOTION)
static void mo_info(const sa1mo_motion *m, sa1_motion_info *out)
{
    sa1_motion_info info;
    memset(&info, 0, sizeof info);
    info.struct_size = sizeof info;
    info.parts = m->parts;
    info.frames = m->frames;
    info.type = m->type;
    info.copy_bytes = m->copy_bytes;
    info.flags = m->flags;
    memcpy(info.description, m->desc, sizeof info.description);
    info.description[sizeof info.description - 1u] = 0;
    sa1_copy_out(out, &info, sizeof info);
}

sa1_status sa1_motion_load(sa1_context *ctx, const void *bytes, size_t size, sa1_motion_id *out, sa1_motion_info *info)
{
    sa1mo_state *S;
    sa1mo_motion *m;
    sa1mo_parse_stats ps;
    sa1_status st;
    char why[160];
    uint32_t i;
    if (out != NULL) {
        *out = 0;
    }
    if (ctx == NULL || out == NULL || (info != NULL && info->struct_size < sizeof(uint32_t))) {
        return ctx != NULL ? sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "sa1_motion_load: out NULL or info->struct_size 0")
                           : SA1_ERR_INVALID_ARGUMENT;
    }
    S = mo_state_make(ctx);
    if (S == NULL) {
        return sa1_fail(ctx, SA1_ERR_OUT_OF_MEMORY, "sa1_motion_load: out of memory");
    }
    sa1mo_sweep(ctx);
    if (S->count >= SA1MO_MAX_LOADED) {
        return sa1_fail(ctx, SA1_ERR_LIMIT, "animation files: %u are loaded already (free some first)", (unsigned)S->count);
    }
    m = sa1mo_parse(ctx, bytes, size, &st, why, sizeof why, &ps);
    S->last = ps;
    if (m == NULL) {
        if (st == SA1_ERR_OUT_OF_MEMORY) {
            return sa1_fail(ctx, st, "animation file: %s", why);
        }
        return sa1_refuse(ctx, SA1_ERR_INVALID_ARGUMENT, SA1_LOG_DEBUG, "%s", why[0] ? why : "not an SA Tools animation");
    }
    for (i = 0; i < SA1MO_MAX_LOADED && S->slot[i] != NULL; i++) {
    }
    m->id = ((uint32_t)S->gen[i] << 16) | (i + 1u);
    S->slot[i] = m;
    S->count++;
    *out = m->id;
    if (info != NULL) {
        mo_info(m, info);
    }
    return SA1_OK;
}

sa1_status sa1_motion_info_get(const sa1_context *ctx, sa1_motion_id id, sa1_motion_info *out)
{
    const sa1mo_motion *m;
    if (ctx == NULL || out == NULL || out->struct_size < sizeof(uint32_t)) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    m = sa1mo_find(ctx, id);
    if (m == NULL) {
        return SA1_ERR_NOT_FOUND;
    }
    mo_info(m, out);
    return SA1_OK;
}

sa1_status sa1_motion_fits(sa1_context *ctx, sa1_motion_id id, int32_t kind, uint32_t *warn)
{
    const sa1mo_motion *m;
    sa1_status st;
    char why[160];
    if (warn != NULL) {
        *warn = 0;
    }
    if (ctx == NULL) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    if (kind < 0 || kind >= SA1_CHAR_COUNT) {
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "sa1_motion_fits: kind %d", (int)kind);
    }
    m = sa1mo_find(ctx, id);
    if (m == NULL) {
        return sa1_fail(ctx, SA1_ERR_NOT_FOUND, "sa1_motion_fits: no animation file %u", (unsigned)id);
    }
    st = sa1mo_fit(ctx, m, kind, warn, why, sizeof why);
    if (st == SA1_ERR_UNSUPPORTED) {
        return sa1_refuse(ctx, st, SA1_LOG_DEBUG, "%s", why);
    }
    if (st != SA1_OK) {
        return sa1_fail(ctx, st, "%s", why);
    }
    return SA1_OK;
}

sa1_status sa1_motion_free(sa1_context *ctx, sa1_motion_id id)
{
    sa1mo_state *S = mo_state(ctx);
    sa1mo_motion *m;
    if (ctx == NULL) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    m = mo_lookup(ctx, id, 0);
    if (S == NULL || m == NULL) {
        return SA1_ERR_NOT_FOUND;
    }
    if (mo_held(ctx, id)) {
        m->released = 1;            /* gone for the host now; its memory when the last holder lets go (sa1mo_sweep) */
        return SA1_PARTIAL;
    }
    mo_drop(ctx, S, (id & 0xFFFFu) - 1u);
    sa1mo_sweep(ctx);
    return SA1_OK;
}
#endif /* SA1_API_MOTION */