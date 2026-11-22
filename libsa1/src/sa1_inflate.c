/*
 * sa1_inflate.c - inflate (RFC 1950 zlib streams, RFC 1951 deflate), written from the RFCs (lane r1b-pics, 1.0.0-beta1b; sa1_picture.h).
 *
 * Streaming: the output goes through a 64 KiB ring (the 32 KiB window and its slack) to the caller's sink, in pieces of at most 32,768 bytes, so
 * a picture never needs its raw scanlines whole. Exactly `need` bytes: a byte past it is refused at once, a stream that ends short is refused.
 * At most 16 + need / 1024 blocks (RS2.6: real encoders write blocks of 16 KiB and more). Code lengths that over-subscribe or leave a code
 * incomplete are refused, except a distance code with no code or with one code (RFC 1951 3.2.7). Every bit read is bounded by the input.
 */
#include "sa1_picture.h"

#include <stdio.h>

#define INF_RING   65536u
#define INF_FLUSH  32768u
#define INF_MAXBITS 15
#define INF_FAST   9

typedef struct inf_huff {
    uint16_t count[INF_MAXBITS + 1];    /* codes of each length */
    uint16_t sym[320];                  /* symbols in canonical order */
    uint16_t fast[1u << INF_FAST];      /* reversed 9-bit lookahead: (len << 12) | sym, 0: longer or none */
    uint32_t ncodes;
} inf_huff;

typedef struct inf_state {
    const uint8_t *in;
    uint32_t in_len, pos;
    uint32_t bitbuf, bitcnt;
    uint8_t ring[INF_RING];
    uint64_t out, flushed, need;
    sa1p_sink sink;
    void *user;
    sa1p_error *e;
    sa1_status sink_st;
} inf_state;

static const uint16_t k_len_base[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131,
                                         163, 195, 227, 258 };
static const uint8_t k_len_extra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const uint16_t k_dist_base[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537,
                                          2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const uint8_t k_dist_extra[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
static const uint8_t k_clen_order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };

/* n bits (0..16), LSB first; 0 when the input ran out */
static int inf_bits(inf_state *s, uint32_t n, uint32_t *v)
{
    while (s->bitcnt < n) {
        if (s->pos >= s->in_len)
            return 0;
        s->bitbuf |= (uint32_t)s->in[s->pos++] << s->bitcnt;
        s->bitcnt += 8;
    }
    *v = n ? (s->bitbuf & ((1u << n) - 1u)) : 0u;
    s->bitbuf = n < 32 ? s->bitbuf >> n : 0u;
    s->bitcnt -= n;
    return 1;
}

static uint32_t rev_bits(uint32_t v, uint32_t n)
{
    uint32_t r = 0, i;
    for (i = 0; i < n; i++) {
        r = (r << 1) | (v & 1u);
        v >>= 1;
    }
    return r;
}

/* 0 ok; 1 over-subscribed; 2 incomplete (with ncodes saying how many) */
static int inf_build(inf_huff *h, const uint8_t *lens, uint32_t n)
{
    uint16_t offs[INF_MAXBITS + 2];
    int32_t left = 1;
    uint32_t len, i, code, first;
    memset(h, 0, sizeof *h);
    for (i = 0; i < n; i++)
        h->count[lens[i]]++;
    h->ncodes = n - h->count[0];
    h->count[0] = 0;
    for (len = 1; len <= INF_MAXBITS; len++) {
        left <<= 1;
        left -= h->count[len];
        if (left < 0)
            return 1;
    }
    offs[1] = 0;
    for (len = 1; len < INF_MAXBITS; len++)
        offs[len + 1] = (uint16_t)(offs[len] + h->count[len]);
    for (i = 0; i < n; i++)
        if (lens[i])
            h->sym[offs[lens[i]]++] = (uint16_t)i;
    /* the fast table: every code of up to INF_FAST bits, reversed (deflate sends Huffman codes from the most significant bit) */
    code = 0;
    first = 0;
    for (len = 1; len <= INF_FAST; len++) {
        uint32_t k;
        for (k = 0; k < h->count[len]; k++) {
            uint32_t c = code + k, r = rev_bits(c, len), step = 1u << len, j;
            uint16_t val = (uint16_t)((len << 12) | h->sym[first + k]);
            for (j = r; j < (1u << INF_FAST); j += step)
                h->fast[j] = val;
        }
        first += h->count[len];
        code = (code + h->count[len]) << 1;
    }
    return left > 0 ? 2 : 0;
}

/* one symbol; -1: no such code (or the input ran out) */
static int32_t inf_decode(inf_state *s, const inf_huff *h)
{
    uint32_t code = 0, first = 0, index = 0, len, b;
    if (h->ncodes == 0)
        return -1;
    /* the fast path when 9 bits are at hand (or can be: past the end the slow path decides) */
    while (s->bitcnt < INF_FAST && s->pos < s->in_len) {
        s->bitbuf |= (uint32_t)s->in[s->pos++] << s->bitcnt;
        s->bitcnt += 8;
    }
    if (s->bitcnt >= INF_FAST) {
        uint16_t f = h->fast[s->bitbuf & ((1u << INF_FAST) - 1u)];
        if (f) {
            uint32_t l = (uint32_t)f >> 12;
            s->bitbuf >>= l;
            s->bitcnt -= l;
            return (int32_t)(f & 0x0FFFu);
        }
    }
    for (len = 1; len <= INF_MAXBITS; len++) {
        uint32_t count;
        if (!inf_bits(s, 1, &b))
            return -1;
        code |= b;
        count = h->count[len];
        if (code < first + count)
            return (int32_t)h->sym[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

static int inf_flush(inf_state *s)
{
    while (s->flushed < s->out) {
        uint32_t at = (uint32_t)(s->flushed & (INF_RING - 1u)), n = (uint32_t)(s->out - s->flushed);
        if (n > INF_RING - at)
            n = INF_RING - at;
        s->sink_st = s->sink(s->user, s->ring + at, n);
        if (s->sink_st != SA1_OK)
            return 0;
        s->flushed += n;
    }
    return 1;
}

static int inf_put(inf_state *s, uint8_t b)
{
    if (s->out >= s->need) {
        sa1p_err(s->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_INFLATE, "its compressed data is longer than the picture (%llu bytes)",
                 (unsigned long long)s->need);
        return 0;
    }
    s->ring[s->out & (INF_RING - 1u)] = b;
    s->out++;
    return 1;
}

static sa1_status inf_fail(inf_state *s, const char *what)
{
    return sa1p_err(s->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_INFLATE, "its compressed data is broken: %s (at byte %u of %u)", what,
                    (unsigned)s->pos, (unsigned)s->in_len);
}

/* the Huffman-coded body of one block */
static sa1_status inf_codes(inf_state *s, const inf_huff *lh, const inf_huff *dh)
{
    for (;;) {
        int32_t sym;
        if (s->out - s->flushed >= INF_FLUSH && !inf_flush(s))
            return s->sink_st;
        sym = inf_decode(s, lh);
        if (sym < 0)
            return inf_fail(s, "a code that is not in its table");
        if (sym < 256) {
            if (!inf_put(s, (uint8_t)sym))
                return SA1_ERR_BAD_FORMAT;
        } else if (sym == 256) {
            return SA1_OK;
        } else {
            uint32_t len, dist, extra, i;
            int32_t dsym;
            sym -= 257;
            if (sym >= 29)
                return inf_fail(s, "a length code past 285");
            if (!inf_bits(s, k_len_extra[sym], &extra))
                return inf_fail(s, "it ends inside a length");
            len = k_len_base[sym] + extra;
            dsym = inf_decode(s, dh);
            if (dsym < 0)
                return inf_fail(s, "a distance code that is not in its table");
            if (dsym >= 30)
                return inf_fail(s, "a distance code past 29");
            if (!inf_bits(s, k_dist_extra[dsym], &extra))
                return inf_fail(s, "it ends inside a distance");
            dist = k_dist_base[dsym] + extra;
            if ((uint64_t)dist > s->out)
                return inf_fail(s, "a distance back past the start of the data");
            if (len > s->need - s->out) {
                return sa1p_err(s->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_INFLATE, "its compressed data is longer than the picture (%llu bytes)",
                                (unsigned long long)s->need);
            }
            for (i = 0; i < len; i++) {
                uint8_t b = s->ring[(s->out - dist) & (INF_RING - 1u)];
                s->ring[s->out & (INF_RING - 1u)] = b;
                s->out++;
            }
        }
    }
}

static sa1_status inf_stored(inf_state *s)
{
    uint32_t len, nlen;
    /* to the byte boundary: whole bytes still in the buffer go back */
    s->pos -= s->bitcnt / 8u;
    s->bitbuf = 0;
    s->bitcnt = 0;
    if (s->in_len - s->pos < 4u)
        return inf_fail(s, "it ends inside a stored block's length");
    len = (uint32_t)s->in[s->pos] | ((uint32_t)s->in[s->pos + 1] << 8);
    nlen = (uint32_t)s->in[s->pos + 2] | ((uint32_t)s->in[s->pos + 3] << 8);
    s->pos += 4;
    if ((len ^ 0xFFFFu) != nlen)
        return inf_fail(s, "a stored block's length and its complement differ");
    if (len > s->in_len - s->pos)
        return inf_fail(s, "a stored block runs past the data");
    while (len > 0) {
        uint32_t n = len, at;
        if (s->out - s->flushed >= INF_FLUSH && !inf_flush(s))
            return s->sink_st;
        if (n > INF_FLUSH)
            n = INF_FLUSH;
        if (n > s->need - s->out) {
            return sa1p_err(s->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_INFLATE, "its compressed data is longer than the picture (%llu bytes)",
                            (unsigned long long)s->need);
        }
        for (at = 0; at < n; at++) {
            s->ring[s->out & (INF_RING - 1u)] = s->in[s->pos + at];
            s->out++;
        }
        s->pos += n;
        len -= n;
    }
    return SA1_OK;
}

static sa1_status inf_dynamic(inf_state *s, inf_huff *lh, inf_huff *dh)
{
    uint8_t lens[320];
    uint32_t nlen, ndist, ncode, i, v;
    inf_huff ch;
    int r;
    if (!inf_bits(s, 5, &nlen) || !inf_bits(s, 5, &ndist) || !inf_bits(s, 4, &ncode))
        return inf_fail(s, "it ends inside a block header");
    nlen += 257;
    ndist += 1;
    ncode += 4;
    if (nlen > 286 || ndist > 30)
        return inf_fail(s, "more than 286 length or 30 distance codes");
    memset(lens, 0, sizeof lens);
    for (i = 0; i < ncode; i++) {
        if (!inf_bits(s, 3, &v))
            return inf_fail(s, "it ends inside the code-length code");
        lens[k_clen_order[i]] = (uint8_t)v;
    }
    r = inf_build(&ch, lens, 19);
    if (r != 0)
        return inf_fail(s, r == 1 ? "an over-subscribed code-length code" : "an incomplete code-length code");
    memset(lens, 0, sizeof lens);
    i = 0;
    while (i < nlen + ndist) {
        int32_t sym = inf_decode(s, &ch);
        uint32_t rep = 0;
        uint8_t val = 0;
        if (sym < 0)
            return inf_fail(s, "a code length that is not in its table");
        if (sym < 16) {
            lens[i++] = (uint8_t)sym;
            continue;
        }
        if (sym == 16) {
            if (i == 0)
                return inf_fail(s, "a repeat with no length before it");
            val = lens[i - 1];
            if (!inf_bits(s, 2, &v))
                return inf_fail(s, "it ends inside a repeat");
            rep = 3 + v;
        } else if (sym == 17) {
            if (!inf_bits(s, 3, &v))
                return inf_fail(s, "it ends inside a repeat");
            rep = 3 + v;
        } else {
            if (!inf_bits(s, 7, &v))
                return inf_fail(s, "it ends inside a repeat");
            rep = 11 + v;
        }
        if (i + rep > nlen + ndist)
            return inf_fail(s, "a repeat past the code lengths");
        while (rep--)
            lens[i++] = val;
    }
    if (lens[256] == 0)
        return inf_fail(s, "no end-of-block code");
    r = inf_build(lh, lens, nlen);
    if (r != 0)
        return inf_fail(s, r == 1 ? "an over-subscribed length code" : "an incomplete length code");
    r = inf_build(dh, lens + nlen, ndist);
    if (r == 1 || (r == 2 && dh->ncodes > 1))
        return inf_fail(s, r == 1 ? "an over-subscribed distance code" : "an incomplete distance code");
    return SA1_OK;
}

static void inf_fixed(inf_huff *lh, inf_huff *dh)
{
    uint8_t lens[288];
    uint32_t i;
    for (i = 0; i < 144; i++) lens[i] = 8;
    for (; i < 256; i++) lens[i] = 9;
    for (; i < 280; i++) lens[i] = 7;
    for (; i < 288; i++) lens[i] = 8;
    (void)inf_build(lh, lens, 288);
    for (i = 0; i < 30; i++) lens[i] = 5;
    (void)inf_build(dh, lens, 30);      /* incomplete (30 of 32 codes): 30 and 31 are never valid */
}

static uint32_t adler_feed(uint32_t a, const uint8_t *p, uint32_t n)
{
    uint32_t s1 = a & 0xFFFFu, s2 = a >> 16;
    while (n > 0) {
        uint32_t k = n < 3800u ? n : 3800u;
        n -= k;
        while (k--) {
            s1 += *p++;
            s2 += s1;
        }
        s1 %= 65521u;
        s2 %= 65521u;
    }
    return (s2 << 16) | s1;
}

typedef struct inf_tee {
    sa1p_sink sink;
    void *user;
    uint32_t adler;
} inf_tee;

static sa1_status inf_tee_sink(void *user, const uint8_t *p, uint32_t n)
{
    inf_tee *t = (inf_tee *)user;
    t->adler = adler_feed(t->adler, p, n);
    return t->sink(t->user, p, n);
}

sa1_status sa1p_inflate(const sa1_host *mh, const uint8_t *in, uint32_t in_len, uint64_t need, sa1p_sink sink, void *user, sa1p_error *e)
{
    inf_state *s;
    inf_huff *lh, *dh;
    inf_tee tee;
    uint32_t cmf, flg, last, type, blocks = 0;
    uint64_t max_blocks = 16u + need / 1024u;
    sa1_status st = SA1_OK;
    if (!in || !sink)
        return sa1p_err(e, SA1_ERR_INVALID_ARGUMENT, SA1K_WHY_INFLATE, "no data");
    if (in_len < 6u)
        return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_INFLATE, "its compressed data is %u bytes", (unsigned)in_len);
    cmf = in[0];
    flg = in[1];
    if ((cmf & 15u) != 8u || (cmf >> 4) > 7u || ((cmf << 8) | flg) % 31u != 0 || (flg & 0x20u))
        return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_INFLATE, "not a zlib stream (header %02X %02X)", (unsigned)cmf, (unsigned)flg);
    s = (inf_state *)sa1_host_mem_alloc(mh, sizeof *s + 2u * sizeof(inf_huff));
    if (!s)
        return sa1p_err(e, SA1_ERR_OUT_OF_MEMORY, SA1K_WHY_MEMORY, "out of memory");
    lh = (inf_huff *)(void *)((uint8_t *)s + sizeof *s);
    dh = lh + 1;
    tee.sink = sink;
    tee.user = user;
    tee.adler = 1;
    s->in = in;
    s->in_len = in_len;
    s->pos = 2;
    s->need = need;
    s->sink = inf_tee_sink;
    s->user = &tee;
    s->e = e;
    do {
        uint32_t hdr;
        if (++blocks > max_blocks) {
            st = sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_INFLATE, "its compressed data has more than %llu blocks",
                          (unsigned long long)max_blocks);
            break;
        }
        if (!inf_bits(s, 3, &hdr)) {
            st = inf_fail(s, "it ends before a block");
            break;
        }
        last = hdr & 1u;
        type = hdr >> 1;
        if (type == 0) {
            st = inf_stored(s);
        } else if (type == 1) {
            inf_fixed(lh, dh);
            st = inf_codes(s, lh, dh);
        } else if (type == 2) {
            st = inf_dynamic(s, lh, dh);
            if (st == SA1_OK)
                st = inf_codes(s, lh, dh);
        } else {
            st = inf_fail(s, "a block of type 3");
        }
    } while (st == SA1_OK && !last);
    if (st == SA1_OK && s->out != need) {
        st = sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_INFLATE, "its compressed data is shorter than the picture (%llu of %llu bytes)",
                      (unsigned long long)s->out, (unsigned long long)need);
    }
    if (st == SA1_OK && !inf_flush(s))
        st = s->sink_st;
    if (st == SA1_OK) {
        uint32_t p = s->pos, a;
        /* the Adler-32 starts at the next byte boundary: the bits left in the buffer belong to it */
        p -= s->bitcnt / 8u;
        if (in_len - p < 4u) {
            st = inf_fail(s, "no Adler-32 after the data");
        } else {
            a = ((uint32_t)in[p] << 24) | ((uint32_t)in[p + 1] << 16) | ((uint32_t)in[p + 2] << 8) | in[p + 3];
            if (a != tee.adler)
                st = sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_INFLATE, "its Adler-32 is %08X, the data's %08X", (unsigned)a,
                              (unsigned)tee.adler);
        }
    }
    sa1_host_mem_free(mh, s);
    return st;
}
