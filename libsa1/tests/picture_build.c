/*
 * tests/picture_build.c - the C side of the test pictures (picture_build.h). Every picture is made here from numbers.
 */
#include "picture_build.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void pb_init(pb_buf *b)
{
    memset(b, 0, sizeof *b);
}

void pb_free(pb_buf *b)
{
    free(b->p);
    memset(b, 0, sizeof *b);
}

static void pb_reserve(pb_buf *b, size_t extra)
{
    if (b->n + extra > b->cap) {
        size_t nc = b->cap ? b->cap : 4096;
        while (nc < b->n + extra)
            nc *= 2;
        b->p = (uint8_t *)realloc(b->p, nc);
        if (!b->p) {
            fprintf(stderr, "picture_build: out of memory\n");
            exit(3);
        }
        b->cap = nc;
    }
}

void pb_bytes(pb_buf *b, const void *p, size_t n)
{
    pb_reserve(b, n);
    if (n)
        memcpy(b->p + b->n, p, n);
    b->n += n;
}

void pb_u8(pb_buf *b, uint32_t v)
{
    uint8_t x = (uint8_t)v;
    pb_bytes(b, &x, 1);
}

void pb_be32(pb_buf *b, uint32_t v)
{
    uint8_t x[4] = { (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v };
    pb_bytes(b, x, 4);
}

void pb_le16(pb_buf *b, uint32_t v)
{
    uint8_t x[2] = { (uint8_t)v, (uint8_t)(v >> 8) };
    pb_bytes(b, x, 2);
}

void pb_le32(pb_buf *b, uint32_t v)
{
    uint8_t x[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
    pb_bytes(b, x, 4);
}

void pb_le64(pb_buf *b, uint64_t v)
{
    pb_le32(b, (uint32_t)v);
    pb_le32(b, (uint32_t)(v >> 32));
}

void pb_zero(pb_buf *b, size_t n)
{
    pb_reserve(b, n);
    memset(b->p + b->n, 0, n);
    b->n += n;
}

uint32_t pb_crc32(uint32_t crc, const uint8_t *p, size_t n)
{
    size_t i;
    int k;
    crc = ~crc;
    for (i = 0; i < n; i++) {
        crc ^= p[i];
        for (k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

uint32_t pb_adler32(uint32_t a, const uint8_t *p, size_t n)
{
    uint32_t s1 = a & 0xFFFF, s2 = a >> 16;
    size_t i;
    for (i = 0; i < n; i++) {
        s1 = (s1 + p[i]) % 65521u;
        s2 = (s2 + s1) % 65521u;
    }
    return (s2 << 16) | s1;
}

static void png_chunk(pb_buf *b, const char *t, const uint8_t *d, size_t n)
{
    size_t at;
    pb_be32(b, (uint32_t)n);
    at = b->n;
    pb_bytes(b, t, 4);
    pb_bytes(b, d, n);
    pb_be32(b, pb_crc32(0, b->p + at, n + 4));
}

/* ---- deflate bits ---- */
typedef struct dbits {
    pb_buf *b;
    uint32_t acc, n;
} dbits;

static void db_bits(dbits *d, uint32_t v, uint32_t n)
{
    d->acc |= v << d->n;
    d->n += n;
    while (d->n >= 8) {
        pb_u8(d->b, d->acc & 255u);
        d->acc >>= 8;
        d->n -= 8;
    }
}

static void db_huff(dbits *d, uint32_t code, uint32_t len)
{
    uint32_t r = 0, i;
    for (i = 0; i < len; i++)
        r = (r << 1) | ((code >> i) & 1u);
    db_bits(d, r, len);
}

static void db_flush(dbits *d)
{
    if (d->n)
        pb_u8(d->b, d->acc & 255u);
    d->acc = d->n = 0;
}

static void fixed_sym(dbits *d, uint32_t sym)
{
    if (sym < 144) db_huff(d, 0x30 + sym, 8);
    else if (sym < 256) db_huff(d, 0x190 + sym - 144, 9);
    else if (sym < 280) db_huff(d, sym - 256, 7);
    else db_huff(d, 0xC0 + sym - 280, 8);
}

static const uint16_t k_lbase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const uint8_t k_lextra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };

static void fixed_len(dbits *d, uint32_t len)
{
    uint32_t s = 28;
    while (k_lbase[s] > len)
        s--;
    if (s == 28 && len != 258)
        s = 27;
    fixed_sym(d, 257 + s);
    if (k_lextra[s])
        db_bits(d, len - k_lbase[s], k_lextra[s]);
    db_huff(d, 0, 5);   /* distance 1 */
}

/* zlib stream of n zero bytes */
static void zlib_zeros(pb_buf *b, uint64_t n, int kind)
{
    uint32_t adler = (uint32_t)((n % 65521u) << 16) | 1u;
    pb_u8(b, 0x78);
    pb_u8(b, 0x01);
    if (kind == PB_Z_STORED) {
        uint64_t left = n;
        do {
            uint32_t k = left > 65535u ? 65535u : (uint32_t)left;
            left -= k;
            pb_u8(b, left == 0 ? 1u : 0u);
            pb_le16(b, k);
            pb_le16(b, k ^ 0xFFFFu);
            pb_zero(b, k);
        } while (left > 0);
    } else {
        dbits d;
        uint64_t left = n;
        d.b = b;
        d.acc = d.n = 0;
        db_bits(&d, 1, 1);
        db_bits(&d, 1, 2);
        if (left) {
            fixed_sym(&d, 0);
            left--;
        }
        while (left >= 258u + 3u) {
            fixed_len(&d, 258);
            left -= 258;
        }
        if (left >= 3) {
            uint32_t a = (uint32_t)(left > 258 ? left - 3 : left);
            fixed_len(&d, a);
            left -= a;
        }
        while (left--)
            fixed_sym(&d, 0);
        fixed_sym(&d, 256);
        db_flush(&d);
    }
    pb_be32(b, adler);
}

static uint32_t rowbytes(uint32_t w, uint32_t ctype, uint32_t depth)
{
    uint32_t ch = ctype == 0 || ctype == 3 ? 1 : ctype == 2 ? 3 : ctype == 4 ? 2 : 4;
    return (uint32_t)(((uint64_t)w * ch * depth + 7u) / 8u);
}

void pb_png(pb_buf *out, uint32_t w, uint32_t h, uint32_t ctype, uint32_t depth, uint32_t interlace, int zkind, int extra, size_t pad_to)
{
    static const uint8_t a7[7][4] = { { 0, 0, 8, 8 }, { 4, 0, 8, 8 }, { 0, 4, 4, 8 }, { 2, 0, 4, 4 }, { 0, 2, 2, 4 }, { 1, 0, 2, 2 }, { 0, 1, 1, 2 } };
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    uint8_t ihdr[13];
    uint64_t need = 0;
    pb_buf z;
    uint32_t p;
    if (!interlace) {
        need = (uint64_t)h * (1u + rowbytes(w, ctype, depth));
    } else {
        for (p = 0; p < 7; p++) {
            uint32_t pw = w > a7[p][0] ? (w - a7[p][0] + a7[p][2] - 1u) / a7[p][2] : 0u;
            uint32_t ph = h > a7[p][1] ? (h - a7[p][1] + a7[p][3] - 1u) / a7[p][3] : 0u;
            if (pw && ph)
                need += (uint64_t)ph * (1u + rowbytes(pw, ctype, depth));
        }
    }
    need = (uint64_t)((int64_t)need + extra);
    pb_bytes(out, sig, 8);
    ihdr[0] = (uint8_t)(w >> 24); ihdr[1] = (uint8_t)(w >> 16); ihdr[2] = (uint8_t)(w >> 8); ihdr[3] = (uint8_t)w;
    ihdr[4] = (uint8_t)(h >> 24); ihdr[5] = (uint8_t)(h >> 16); ihdr[6] = (uint8_t)(h >> 8); ihdr[7] = (uint8_t)h;
    ihdr[8] = (uint8_t)depth;
    ihdr[9] = (uint8_t)ctype;
    ihdr[10] = ihdr[11] = 0;
    ihdr[12] = (uint8_t)interlace;
    png_chunk(out, "IHDR", ihdr, 13);
    if (ctype == 3) {
        uint8_t pl[3] = { 1, 2, 3 };
        png_chunk(out, "PLTE", pl, 3);
    }
    pb_init(&z);
    zlib_zeros(&z, need, zkind);
    png_chunk(out, "IDAT", z.p, z.n);
    pb_free(&z);
    if (pad_to) {
        size_t now = out->n + 12u + 12u;
        if (pad_to > now) {
            size_t l = pad_to - now;
            uint8_t *zz = (uint8_t *)calloc(l ? l : 1, 1);
            png_chunk(out, "zzZz", zz, l);
            free(zz);
        }
    }
    png_chunk(out, "IEND", NULL, 0);
}

void pb_png_flat(pb_buf *out, uint32_t w, uint32_t h, const uint8_t rgba[4])
{
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    uint8_t ihdr[13];
    pb_buf raw, z;
    uint32_t x, y;
    pb_init(&raw);
    for (y = 0; y < h; y++) {
        pb_u8(&raw, 0);
        for (x = 0; x < w; x++)
            pb_bytes(&raw, rgba, 4);
    }
    pb_init(&z);
    pb_u8(&z, 0x78);
    pb_u8(&z, 0x01);
    {
        size_t left = raw.n, at = 0;
        do {
            uint32_t k = left > 65535u ? 65535u : (uint32_t)left;
            left -= k;
            pb_u8(&z, left == 0 ? 1u : 0u);
            pb_le16(&z, k);
            pb_le16(&z, k ^ 0xFFFFu);
            pb_bytes(&z, raw.p + at, k);
            at += k;
        } while (left > 0);
    }
    pb_be32(&z, pb_adler32(1, raw.p, raw.n));
    pb_bytes(out, sig, 8);
    memset(ihdr, 0, sizeof ihdr);
    ihdr[0] = (uint8_t)(w >> 24); ihdr[1] = (uint8_t)(w >> 16); ihdr[2] = (uint8_t)(w >> 8); ihdr[3] = (uint8_t)w;
    ihdr[4] = (uint8_t)(h >> 24); ihdr[5] = (uint8_t)(h >> 16); ihdr[6] = (uint8_t)(h >> 8); ihdr[7] = (uint8_t)h;
    ihdr[8] = 8;
    ihdr[9] = 6;
    png_chunk(out, "IHDR", ihdr, 13);
    png_chunk(out, "IDAT", z.p, z.n);
    png_chunk(out, "IEND", NULL, 0);
    pb_free(&raw);
    pb_free(&z);
}

/* ---- JPEG ---- */
typedef struct jbits {
    pb_buf *b;
    uint32_t acc, n;
} jbits;

static void jb_put(jbits *j, uint32_t v, uint32_t n)
{
    while (n--) {
        j->acc = (j->acc << 1) | ((v >> n) & 1u);
        if (++j->n == 8) {
            pb_u8(j->b, j->acc);
            if (j->acc == 0xFF)
                pb_u8(j->b, 0);
            j->acc = j->n = 0;
        }
    }
}

static void jb_flush(jbits *j)
{
    if (j->n)
        jb_put(j, (1u << (8 - j->n)) - 1u, 8 - j->n);
}

static void jseg(pb_buf *b, uint32_t m, const uint8_t *d, size_t n)
{
    pb_u8(b, 0xFF);
    pb_u8(b, m);
    pb_u8(b, (uint32_t)((n + 2) >> 8));
    pb_u8(b, (uint32_t)((n + 2) & 255));
    pb_bytes(b, d, n);
}

static void jdht(pb_buf *b, uint32_t tc, uint32_t len_index, const uint8_t *vals, uint32_t nv)
{
    uint8_t d[1 + 16 + 16];
    memset(d, 0, sizeof d);
    d[0] = (uint8_t)(tc << 4);
    d[1 + len_index] = (uint8_t)nv;
    memcpy(d + 17, vals, nv);
    jseg(b, 0xC4, d, 17 + nv);
}

void pb_jpeg_frame(pb_buf *out, uint32_t w, uint32_t h, int progressive)
{
    uint8_t q[65], sof[9];
    pb_u8(out, 0xFF);
    pb_u8(out, 0xD8);
    memset(q, 1, sizeof q);
    q[0] = 0;
    jseg(out, 0xDB, q, 65);
    sof[0] = 8;
    sof[1] = (uint8_t)(h >> 8); sof[2] = (uint8_t)h;
    sof[3] = (uint8_t)(w >> 8); sof[4] = (uint8_t)w;
    sof[5] = 1;
    sof[6] = 1;
    sof[7] = 0x11;
    sof[8] = 0;
    jseg(out, progressive ? 0xC2 : 0xC0, sof, 9);
    pb_u8(out, 0xFF);
    pb_u8(out, 0xD9);
}

void pb_jpeg_prog(pb_buf *out, uint32_t w, uint32_t h, int ac, uint32_t refines)
{
    uint8_t q[65], sof[9], sos[6];
    uint32_t blocks = (w / 8u) * (h / 8u), i, r, k;
    jbits j;
    pb_u8(out, 0xFF);
    pb_u8(out, 0xD8);
    memset(q, 1, sizeof q);
    q[0] = 0;
    jseg(out, 0xDB, q, 65);
    sof[0] = 8;
    sof[1] = (uint8_t)(h >> 8); sof[2] = (uint8_t)h;
    sof[3] = (uint8_t)(w >> 8); sof[4] = (uint8_t)w;
    sof[5] = 1; sof[6] = 1; sof[7] = 0x11; sof[8] = 0;
    jseg(out, 0xC2, sof, 9);
    {
        uint8_t v = 0;
        jdht(out, 0, 0, &v, 1);
    }
    sos[0] = 1; sos[1] = 1; sos[2] = 0x00; sos[3] = 0; sos[4] = 0; sos[5] = 0x00;
    jseg(out, 0xDA, sos, 6);
    j.b = out;
    j.acc = j.n = 0;
    for (i = 0; i < blocks; i++)
        jb_put(&j, 0, 1);
    jb_flush(&j);
    if (ac) {
        uint8_t v = 0x01;
        jdht(out, 1, 0, &v, 1);
        sos[3] = 1; sos[4] = 63; sos[5] = 0x01;
        jseg(out, 0xDA, sos, 6);
        for (i = 0; i < blocks; i++)
            for (k = 0; k < 63; k++)
                jb_put(&j, 0x1, 2);         /* code '0' (symbol 0x01), then the value bit '1' */
        jb_flush(&j);
    }
    for (r = 0; r < refines; r++) {
        if (!ac) {
            sos[3] = 0; sos[4] = 0; sos[5] = 0x10;
            jseg(out, 0xDA, sos, 6);
            for (i = 0; i < blocks; i++)
                jb_put(&j, 0, 1);
            jb_flush(&j);
        } else {
            /* EOB runs of up to 32,767 blocks: symbols (run bits << 4) with 4-bit codes */
            uint8_t vals[16];
            uint32_t nv = 0, left = blocks, rr;
            uint32_t runs_r[64], nruns = 0;
            while (left) {
                uint32_t len = left > 32767u ? 32767u : left, b2 = 0;
                while ((2u << b2) <= len)
                    b2++;
                runs_r[nruns++] = b2;
                left -= len;
            }
            for (rr = 0; rr < nruns; rr++) {
                uint32_t t, seen = 0;
                for (t = 0; t < nv; t++)
                    if (vals[t] == (uint8_t)(runs_r[rr] << 4))
                        seen = 1;
                if (!seen)
                    vals[nv++] = (uint8_t)(runs_r[rr] << 4);
            }
            jdht(out, 1, 3, vals, nv);
            sos[3] = 1; sos[4] = 63; sos[5] = 0x10;
            jseg(out, 0xDA, sos, 6);
            left = blocks;
            for (rr = 0; rr < nruns; rr++) {
                uint32_t len = left > 32767u ? 32767u : left, code = 0, t;
                for (t = 0; t < nv; t++)
                    if (vals[t] == (uint8_t)(runs_r[rr] << 4))
                        code = t;
                jb_put(&j, code, 4);
                if (runs_r[rr])
                    jb_put(&j, len - (1u << runs_r[rr]), runs_r[rr]);
                for (i = 0; i < len; i++)
                    for (k = 0; k < 63; k += 21)
                        jb_put(&j, 0, 21);
                left -= len;
            }
            jb_flush(&j);
        }
    }
    pb_u8(out, 0xFF);
    pb_u8(out, 0xD9);
}

void pb_dds_dxt1(pb_buf *out, uint32_t w, uint32_t h)
{
    uint32_t i;
    pb_bytes(out, "DDS ", 4);
    pb_le32(out, 124);
    pb_le32(out, 0x1007);
    pb_le32(out, h);
    pb_le32(out, w);
    pb_le32(out, 0);
    pb_le32(out, 0);
    pb_le32(out, 0);
    for (i = 0; i < 11; i++)
        pb_le32(out, 0);
    pb_le32(out, 32);
    pb_le32(out, 0x4);
    pb_bytes(out, "DXT1", 4);
    for (i = 0; i < 5; i++)
        pb_le32(out, 0);
    pb_le32(out, 0x1000);
    for (i = 0; i < 4; i++)
        pb_le32(out, 0);
    pb_zero(out, (size_t)((w + 3) / 4) * ((h + 3) / 4) * 8u);
}

void pb_pvrt(pb_buf *out, uint32_t w, uint32_t h)
{
    size_t body = 8u + (size_t)w * h * 2u;
    while ((body + 8u) % 32u)
        body++;
    pb_bytes(out, "PVRT", 4);
    pb_le32(out, (uint32_t)body);
    pb_u8(out, 0);
    pb_u8(out, 9);
    pb_le16(out, 0);
    pb_le16(out, w);
    pb_le16(out, h);
    pb_zero(out, body - 8u);
}

void pb_pvmx(pb_buf *out, uint32_t n, const uint8_t *entry, size_t n_bytes, uint32_t gbix0, uint32_t name_len)
{
    size_t head = 5, i, k;
    uint32_t e;
    size_t per = (gbix0 != 0xFFFFFFFFu ? 5u : 0u) + (name_len ? 2u + name_len : 0u) + 9u + 1u + 16u;
    head = 5 + n * per + 1;
    pb_bytes(out, "PVMX\x01", 5);
    for (e = 0; e < n; e++) {
        if (gbix0 != 0xFFFFFFFFu) {
            pb_u8(out, 1);
            pb_le32(out, gbix0 + e);
        }
        if (name_len) {
            pb_u8(out, 2);
            for (k = 0; k < name_len; k++)
                pb_u8(out, 'n');
            pb_u8(out, 0);
        }
        pb_u8(out, 3);
        pb_le32(out, 0);
        pb_le32(out, 0);
        pb_u8(out, 0);
        pb_le64(out, head);
        pb_le64(out, n_bytes);
    }
    pb_u8(out, 0);
    i = out->n;
    (void)i;
    pb_bytes(out, entry, n_bytes);
}

void pb_pvmx_list(pb_buf *out, uint32_t n, const uint8_t *const *entries, const size_t *lens, const uint32_t *gbix)
{
    size_t head = 5 + 1, off;
    uint32_t e;
    for (e = 0; e < n; e++)
        head += (gbix && gbix[e] != 0xFFFFFFFFu ? 5u : 9u) + 1u + 16u;   /* an entry has at least one field: the dims when no global index */
    pb_bytes(out, "PVMX\x01", 5);
    off = head;
    for (e = 0; e < n; e++) {
        if (gbix && gbix[e] != 0xFFFFFFFFu) {
            pb_u8(out, 1);
            pb_le32(out, gbix[e]);
        } else {
            pb_u8(out, 3);
            pb_le32(out, 0);
            pb_le32(out, 0);
        }
        pb_u8(out, 0);
        pb_le64(out, off);
        pb_le64(out, lens[e]);
        off += lens[e];
    }
    pb_u8(out, 0);
    for (e = 0; e < n; e++)
        pb_bytes(out, entries[e], lens[e]);
}

void pb_pvm(pb_buf *out, uint32_t n, const uint8_t *const *chunks, const size_t *lens, const char *const *names, const uint32_t *gbix)
{
    uint32_t hsize = 4u + n * 38u, e;
    while ((8u + hsize) % 16u)
        hsize++;
    pb_bytes(out, "PVMH", 4);
    pb_le32(out, hsize);
    pb_le16(out, 0x0F);
    pb_le16(out, n);
    for (e = 0; e < n; e++) {
        char nm[28];
        memset(nm, 0, sizeof nm);
        if (names)
            strncpy(nm, names[e], sizeof nm);
        else
            snprintf(nm, sizeof nm, "tex%03u", (unsigned)e);
        pb_le16(out, e);
        pb_bytes(out, nm, 28);
        pb_le16(out, 0);
        pb_le16(out, 0);
        pb_le32(out, gbix ? gbix[e] : 0xFFFFFFFFu);
    }
    pb_zero(out, 8u + hsize - 0xCu - n * 38u);
    for (e = 0; e < n; e++)
        pb_bytes(out, chunks[e], lens[e]);
}

void pb_prs(pb_buf *out, const uint8_t *p, size_t n)
{
    size_t ctrl = 0, i = 0;
    uint32_t bit = 8;
#define PRS_BIT(b_)                                     \
    do {                                                \
        if (bit == 8) {                                 \
            ctrl = out->n;                              \
            pb_u8(out, 0);                              \
            bit = 0;                                    \
        }                                               \
        if (b_)                                         \
            out->p[ctrl] |= (uint8_t)(1u << bit);       \
        bit++;                                          \
    } while (0)
    while (i < n) {
        if (i > 0 && i + 1 < n && p[i] == p[i - 1] && p[i + 1] == p[i - 1]) {
            uint32_t run = 2, size;
            while (run < 5 && i + run < n && p[i + run] == p[i - 1])
                run++;
            size = run - 2;
            PRS_BIT(0);
            PRS_BIT(0);
            PRS_BIT((size >> 1) & 1u);
            PRS_BIT(size & 1u);
            pb_u8(out, 255);
            i += run;
            continue;
        }
        PRS_BIT(1);
        pb_u8(out, p[i]);
        i++;
    }
    PRS_BIT(0);
    PRS_BIT(1);
    pb_u8(out, 0);
    pb_u8(out, 0);
#undef PRS_BIT
}
