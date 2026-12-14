/*
 * sa1_world_motion.c - host motions, the world side (SA1_API_MOTION, libsa1 0.7; src/sa1_motion.h; sadc
 * docs/research/gsa1_100_photo.md 6.7 with RX.5, gsa1_100_master.md D5; lane b2-p1 of gsa1_100_b2.md 4.2).
 *
 * ONE ANIMATION BLOCK PER WORLD (photo 6.7 [RX.5], master D5). Segment 0x18 is a bump allocator that only a rebuild resets, and
 * many features allocate in it lazily later in a world's life (the collision adapter's window and candidates, host objects, SET
 * state, preview, faces, look, the board, the emote state and its bridge): copies made up to "what is free" would starve them.
 * So every copy of a world's EVENT and MOTION steps of sa1_character_emote_ex lives in one block allocated at the world's first
 * copy: SA1MO_WORLD_BUDGET (8 MiB), or less when segment 0x18 has less than that plus SA1MO_EXT_RESERVE free (never under 1 MiB:
 * then SA1_ERR_OUT_OF_MEMORY). Inside it the copies are kept in a table of SA1MO_WORLD_COPIES, sorted by place, allocated first
 * fit; the API side drops the copies no emote needs (sa1mo_world_keep, at every latch: the running emote's and the new request's
 * stay) and the emote lane empties the block when the world's emote is over (sa1mo_world_empty). The block's header is found by
 * w->emote.persist[0] and checked by magic and self, as every feature block there (a rebuild resets the segment: the next use
 * makes a new block and copies again). sa1_character_emote's own EVENT items keep R1's two slabs (src/world/sa1_world_emote.c):
 * this file serves only the longer queue.
 *
 * THE COPY is the game's layout with guest addresses: an NJS_MOTION {mdata, nbFrame, type | inp_fn << 16} (padded to 16), its
 * per-node table (n pointers then n counts per node, padded to 16), then every key list followed by ONE STOP KEY (frame
 * 0xFFFFFFFF, the list's last values): no frame the game could ask for walks past a list (defence in depth: the parser's rules
 * of photo 6.3 already stop the scans). A loaded motion's distinct lists are copied once; a cutscene block's channels each.
 * The copy's inp_fn of a loaded motion is its channel count (the curve bits, which the game masks off, are not written).
 *
 * THE SELF-CHECK LINE (gsa1_100_b2.md 11): the first block of a world of each kind reports segment 0x18's free bytes before it
 * and its own size to src/sa1_motion.c (sa1mo_note_block), which logs "animation files: libsa1 motion reader ready (API 1) ..."
 * once per context and one line per further kind. This runs between ticks (the API side's latch), where logging is allowed.
 */
#include "sa1_world.h"
#include "sa1_internal.h"
#include "sa1_motion.h"
#include "sa1_emote.h"

#include <string.h>

#define MO_BLOCK_MAGIC  0x4B4C424Du     /* "MBLK" */
#define MO_P_BLOCK      0u              /* w->emote.persist[]: the block's guest address (checked by magic and self) */
#define MO_MIN_BLOCK    (1u << 20)
#define MO_STOP_FRAME   0xFFFFFFFFu

typedef struct mo_copy {
    uint32_t key, off, size, frames;
} mo_copy;

typedef struct mo_block {
    uint32_t magic, self;
    uint32_t data;                      /* guest address of the data area */
    uint32_t size;                      /* its bytes */
    uint32_t n;                         /* copies, sorted by off */
    uint32_t free_before;
    uint32_t copies_made, bytes_made, reused, refused, empties;
    mo_copy c[SA1MO_WORLD_COPIES];
} mo_block;

static mo_block *mo_block_of(const sa1g_world *w)
{
    uint32_t g;
    mo_block *B;
    if (w == NULL || w->ext == NULL) {
        return NULL;
    }
    g = w->emote.persist[MO_P_BLOCK];
    if (g == 0u || ((g >> 24) & 31u) != SA1G_SEG_EXT || (g & 15u) != 0u ||
        (size_t)(g & 0xFFFFFFu) + sizeof(mo_block) > w->ext_used) {
        return NULL;
    }
    B = (mo_block *)(void *)(w->ext + (g & 0xFFFFFFu));
    return B->magic == MO_BLOCK_MAGIC && B->self == g && (size_t)(B->data & 0xFFFFFFu) + B->size <= w->ext_used ? B : NULL;
}

static mo_block *mo_block_make(sa1_context *ctx, sa1g_world *w, sa1_status *st)
{
    mo_block *B = mo_block_of(w);
    size_t free_now, want, head = (sizeof(mo_block) + 15u) & ~(size_t)15u;
    uint32_t g;
    void *host = NULL;
    if (B != NULL) {
        return B;
    }
    free_now = w->ext_used < SA1G_EXT_SIZE ? SA1G_EXT_SIZE - w->ext_used : 0u;
    want = SA1MO_WORLD_BUDGET;
    if (free_now < head + want + SA1MO_EXT_RESERVE) {
        want = free_now > head + SA1MO_EXT_RESERVE + 16u ? ((free_now - head - SA1MO_EXT_RESERVE) & ~(size_t)0xFFFFu) : 0u;
        if (want < MO_MIN_BLOCK) {
            *st = SA1_ERR_OUT_OF_MEMORY;
            return NULL;
        }
    }
    g = sa1g_world_ext_alloc(w, head + want, 16, &host);
    if (g == 0u || host == NULL) {
        *st = SA1_ERR_OUT_OF_MEMORY;
        return NULL;
    }
    B = (mo_block *)host;
    memset(B, 0, sizeof *B);
    B->magic = MO_BLOCK_MAGIC;
    B->self = g;
    B->data = g + (uint32_t)head;
    B->size = (uint32_t)want;
    B->free_before = (uint32_t)free_now;
    w->emote.persist[MO_P_BLOCK] = g;
    sa1mo_note_block(ctx, w->kind, (uint32_t)free_now, (uint32_t)want);
    return B;
}

static uint8_t *mo_host(const sa1g_world *w, uint32_t g)
{
    return w->ext + (g & 0xFFFFFFu);
}

static void mo_w32(uint8_t *p, uint32_t v)
{
    memcpy(p, &v, 4);
}

/* first fit among the copies (sorted by place); the copy's index, or -1 */
static int32_t mo_alloc(mo_block *B, uint32_t key, uint32_t size, uint32_t frames)
{
    uint32_t i, at = 0, k;
    size = (size + 15u) & ~15u;
    if (B->n >= SA1MO_WORLD_COPIES || size == 0u || size > B->size) {
        return -1;
    }
    for (i = 0; i <= B->n; i++) {
        uint32_t end = i < B->n ? B->c[i].off : B->size;
        if (end >= at && end - at >= size) {
            for (k = B->n; k > i; k--) {
                B->c[k] = B->c[k - 1u];
            }
            B->c[i].key = key;
            B->c[i].off = at;
            B->c[i].size = size;
            B->c[i].frames = frames;
            B->n++;
            return (int32_t)i;
        }
        if (i < B->n) {
            at = B->c[i].off + B->c[i].size;
        }
    }
    return -1;
}

static int32_t mo_find(const mo_block *B, uint32_t key)
{
    uint32_t i;
    for (i = 0; B != NULL && i < B->n; i++) {
        if (B->c[i].key == key) {
            return (int32_t)i;
        }
    }
    return -1;
}

uint32_t sa1mo_world_copy_motion(sa1_context *ctx, struct sa1g_world *w, const sa1mo_motion *m, sa1_status *st)
{
    mo_block *B;
    int32_t ci;
    uint32_t base, tab, keys, i, c, u, *lg;
    uint8_t *H;
    size_t table = ((size_t)8u * m->nf * m->parts + 15u) & ~(size_t)15u;
    *st = SA1_OK;
    B = mo_block_make(ctx, w, st);
    if (B == NULL) {
        return 0u;
    }
    ci = mo_find(B, m->id);
    if (ci >= 0) {
        B->reused++;
        return B->data + B->c[ci].off;
    }
    ci = mo_alloc(B, m->id, m->copy_bytes, m->frames);
    if (ci < 0) {
        B->refused++;
        *st = SA1_ERR_LIMIT;
        return 0u;
    }
    base = B->data + B->c[ci].off;
    H = mo_host(w, base);
    memset(H, 0, B->c[ci].size);
    tab = base + 16u;
    keys = tab + (uint32_t)table;
    mo_w32(H, tab);
    mo_w32(H + 4, m->frames);
    mo_w32(H + 8, m->type | (m->nf << 16));
    /* the distinct lists, each with its stop key; lg[u]: the list's guest address */
    lg = (uint32_t *)(void *)(H + 16u + table);     /* (scratch: the first list's place, overwritten below) */
    (void)lg;
    {
        uint32_t at = keys;
        uint32_t addr[SA1MO_MAX_PARTS * 3u];
        for (u = 0; u < m->nlists; u++) {
            const sa1mo_list *L = &m->lists[u];
            uint8_t *K = mo_host(w, at);
            uint32_t k;
            for (k = 0; k < L->count; k++) {
                if (L->ang) {
                    memcpy(K + 16u * k, &m->akeys[L->key0 + k], 16);
                } else {
                    memcpy(K + 16u * k, &m->fkeys[L->key0 + k], 16);
                }
            }
            memcpy(K + 16u * L->count, K + 16u * (L->count - 1u), 16);
            mo_w32(K + 16u * L->count, MO_STOP_FRAME);
            addr[u] = at;
            at += 16u * (L->count + 1u);
        }
        for (i = 0; i < m->parts; i++) {
            uint8_t *E = H + 16u + (size_t)8u * m->nf * i;
            for (c = 0; c < m->nf; c++) {
                int16_t l = m->chan[m->nf * i + c];
                mo_w32(E + 4u * c, l >= 0 ? addr[l] : 0u);
                mo_w32(E + 4u * (m->nf + c), l >= 0 ? m->lists[l].count : 0u);
            }
        }
    }
    B->copies_made++;
    B->bytes_made += m->copy_bytes;
    return base;
}

uint32_t sa1mo_world_copy_event(sa1_context *ctx, struct sa1g_world *w, uint32_t key, const struct sa1em_motion_block *b,
                                sa1_status *st)
{
    mo_block *B;
    int32_t ci;
    uint32_t nf, md, i, c, base, at;
    uint64_t size;
    size_t table;
    uint8_t *H;
    *st = SA1_OK;
    if (b == NULL || b->data == NULL || b->size < 12u) {
        *st = SA1_ERR_INVALID_ARGUMENT;
        return 0u;
    }
    nf = (uint32_t)(b->inp_fn & 0xFu);
    md = sa1_rd32(b->data);
    table = ((size_t)8u * nf * b->nodes + 15u) & ~(size_t)15u;
    if (nf < 1u || nf > 3u || (uint64_t)md + 8ull * nf * b->nodes > b->size) {
        *st = SA1_ERR_BAD_FORMAT;
        return 0u;
    }
    size = 16u + table;
    for (i = 0; i < b->nodes; i++) {
        for (c = 0; c < nf; c++) {
            uint32_t p = sa1_rd32(b->data + md + 8u * nf * i + 4u * c), n = sa1_rd32(b->data + md + 8u * nf * i + 4u * (nf + c));
            if (p != 0u && n != 0u) {
                if ((uint64_t)p + 16ull * n > b->size) {
                    *st = SA1_ERR_BAD_FORMAT;
                    return 0u;
                }
                size += 16ull * (n + 1u);
            }
        }
    }
    if (size > SA1MO_MAX_COPY) {
        *st = SA1_ERR_LIMIT;
        return 0u;
    }
    B = mo_block_make(ctx, w, st);
    if (B == NULL) {
        return 0u;
    }
    ci = mo_find(B, key);
    if (ci >= 0) {
        B->reused++;
        return B->data + B->c[ci].off;
    }
    ci = mo_alloc(B, key, (uint32_t)size, b->frames);
    if (ci < 0) {
        B->refused++;
        *st = SA1_ERR_LIMIT;
        return 0u;
    }
    base = B->data + B->c[ci].off;
    H = mo_host(w, base);
    memset(H, 0, B->c[ci].size);
    mo_w32(H, base + 16u);
    mo_w32(H + 4, b->frames);
    mo_w32(H + 8, (uint32_t)b->type | ((uint32_t)b->inp_fn << 16));
    at = base + 16u + (uint32_t)table;
    for (i = 0; i < b->nodes; i++) {
        uint8_t *E = H + 16u + (size_t)8u * nf * i;
        for (c = 0; c < nf; c++) {
            uint32_t p = sa1_rd32(b->data + md + 8u * nf * i + 4u * c), n = sa1_rd32(b->data + md + 8u * nf * i + 4u * (nf + c));
            if (p == 0u || n == 0u) {
                continue;
            }
            {
                uint8_t *K = mo_host(w, at);
                memcpy(K, b->data + p, 16u * n);
                memcpy(K + 16u * n, K + 16u * (n - 1u), 16);
                mo_w32(K + 16u * n, MO_STOP_FRAME);
            }
            mo_w32(E + 4u * c, at);
            mo_w32(E + 4u * (nf + c), n);
            at += 16u * (n + 1u);
        }
    }
    B->copies_made++;
    B->bytes_made += (uint32_t)size;
    return base;
}

void sa1mo_world_keep(struct sa1g_world *w, const uint32_t *keys, uint32_t n)
{
    mo_block *B = mo_block_of(w);
    uint32_t i, j, k = 0;
    if (B == NULL) {
        return;
    }
    for (i = 0; i < B->n; i++) {
        int keep = 0;
        for (j = 0; j < n && !keep; j++) {
            keep = keys[j] != 0u && keys[j] == B->c[i].key;
        }
        if (keep) {
            B->c[k++] = B->c[i];
        }
    }
    B->n = k;
}

void sa1mo_world_empty(struct sa1g_world *w)
{
    mo_block *B = mo_block_of(w);
    if (B != NULL && B->n != 0u) {
        B->n = 0;
        B->empties++;
    }
}

uint32_t sa1mo_world_copy_of(const struct sa1g_world *w, uint32_t key)
{
    const mo_block *B = mo_block_of(w);
    int32_t ci = mo_find(B, key);
    return ci >= 0 ? B->data + B->c[ci].off : 0u;
}

void sa1mo_world_stats_get(const struct sa1g_world *w, sa1mo_world_stats *out)
{
    const mo_block *B = mo_block_of(w);
    uint32_t i, at = 0, gap = 0;
    memset(out, 0, sizeof *out);
    if (B == NULL) {
        return;
    }
    out->has_block = 1;
    out->block_bytes = B->size;
    out->copies = B->n;
    for (i = 0; i <= B->n; i++) {
        uint32_t end = i < B->n ? B->c[i].off : B->size;
        if (end > at && end - at > gap) {
            gap = end - at;
        }
        if (i < B->n) {
            out->used_bytes += B->c[i].size;
            at = B->c[i].off + B->c[i].size;
        }
    }
    out->largest_gap = gap;
    out->copies_made = B->copies_made;
    out->bytes_made = B->bytes_made;
    out->reused = B->reused;
    out->refused = B->refused;
    out->empties = B->empties;
    out->free_before = B->free_before;
}
