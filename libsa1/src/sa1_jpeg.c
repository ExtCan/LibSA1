/*
 * sa1_jpeg.c - JPEG (ITU-T T.81 with JFIF; the Adobe APP14 transform flag), written from the specification (lane r1b-pics, 1.0.0-beta1b;
 * sa1_picture.h).
 *
 * Read: baseline and extended sequential 8-bit Huffman (SOF0, SOF1), progressive Huffman (SOF2: spectral selection and successive approximation),
 * 1 or 3 components (YCbCr by JFIF; RGB with an Adobe APP14 of transform 0), sampling factors 1-4, restart intervals, 8- and 16-bit
 * quantisation tables. Integer only: the IDCT is the separable textbook sum with 13-bit constants (k_idct: round(8192 * C(k) / 2 * cos((2n + 1)
 * k pi / 16)), C(0) = 1 / sqrt 2), 3 fractional bits kept between its passes; YCbCr to RGB by JFIF's equations in 16.16; chroma by replication.
 * Refused: arithmetic coding, lossless, hierarchical, 12-bit, 2 or 4 components (CMYK), DNL, a bad Huffman code, a coefficient run past 63, more
 * than 64 scans, sides over 4,096 (2,048 progressive) or over 16,777,216 pixels (from the frame header, before any scan). EXIF orientation is
 * ignored. A stream that ends early keeps what it decoded (the rest of that scan is not decoded: libjpeg's "insufficient data" rule), so the work
 * is bounded by the input.
 */
#include "sa1_picture.h"

#include <stdio.h>

static const int32_t k_idct[8][8] = {
    { 2896, 4017, 3784, 3406, 2896, 2276, 1567, 799 },
    { 2896, 3406, 1567, -799, -2896, -4017, -3784, -2276 },
    { 2896, 2276, -1567, -4017, -2896, 799, 3784, 3406 },
    { 2896, 799, -3784, -2276, 2896, 3406, -1567, -4017 },
    { 2896, -799, -3784, 2276, 2896, -3406, -1567, 4017 },
    { 2896, -2276, -1567, 4017, -2896, -799, 3784, -3406 },
    { 2896, -3406, 1567, 799, -2896, 4017, -3784, 2276 },
    { 2896, -4017, 3784, -3406, 2896, -2276, 1567, -799 },
};

/* zigzag position k -> natural index (row * 8 + column) */
static const uint8_t k_zz[64] = { 0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
                                  41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
                                  30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63 };

typedef struct j_huff {
    uint8_t  look_len[512], look_sym[512];
    int32_t  maxcode[18], valoff[18];
    uint8_t  val[256];
    uint32_t defined;
} j_huff;

typedef struct j_comp {
    uint32_t id, h, v, tq;
    uint32_t bw, bh;            /* blocks stored (MCU-padded) */
    uint32_t cw, ch;            /* the component's own size in samples */
    uint32_t nbw, nbh;          /* blocks of a non-interleaved scan */
    uint8_t *plane;             /* bw * 8 x bh * 8 samples */
    int16_t *coef;              /* progressive: bw * bh * 64, zigzag-free natural order */
    uint16_t qt[64];            /* natural order; latched at the component's first scan */
    uint32_t latched;
    int32_t pred;
    uint32_t dc_tab, ac_tab;
} j_comp;

typedef struct j_bits {
    const uint8_t *d;
    uint32_t n, pos;
    uint32_t buf, cnt, fake;
    uint32_t marker;            /* a marker (or the end) was met: zeros are fed */
    uint32_t insufficient;      /* a fed zero was consumed */
} j_bits;

typedef struct j_dec {
    const sa1_host *mh;
    sa1p_error *e;
    uint32_t w, h, ncomp, progressive, frame, hmax, vmax, mcux, mcuy, restart, scans, adobe, transform;
    j_comp comp[3];
    uint16_t qt[4][64];         /* natural order */
    uint32_t qt_defined[4];
    j_huff dc[4], ac[4];
    uint32_t eobrun;
} j_dec;

static uint32_t be16(const uint8_t *p)
{
    return ((uint32_t)p[0] << 8) | p[1];
}

/* ---- Huffman tables (T.81 C, F.2.2.3) ---- */
static int j_huff_build(j_huff *t, const uint8_t counts[16], const uint8_t *vals, uint32_t nvals)
{
    uint32_t code = 0, k = 0, l, i;
    memset(t, 0, sizeof *t);
    memcpy(t->val, vals, nvals);
    for (l = 1; l <= 16; l++) {
        uint32_t c = counts[l - 1];
        if (code + c > (1u << l))
            return 0;           /* over-subscribed: refused before a code of it is written into the lookahead */
        if (c == 0) {
            t->maxcode[l] = -1;
        } else {
            t->valoff[l] = (int32_t)k - (int32_t)code;
            for (i = 0; i < c; i++) {
                if (l <= 9) {
                    uint32_t lo = (code + i) << (9u - l), hi = lo + (1u << (9u - l)), j;
                    for (j = lo; j < hi; j++) {
                        t->look_len[j] = (uint8_t)l;
                        t->look_sym[j] = vals[k + i];
                    }
                }
            }
            code += c;
            k += c;
            t->maxcode[l] = (int32_t)code - 1;
        }
        if (code > (1u << l))
            return 0;           /* over-subscribed */
        code <<= 1;
    }
    t->maxcode[17] = 0x7FFFFFFF;
    t->defined = 1;
    return 1;
}

/* ---- the entropy-coded bits ---- */
static void j_fill(j_bits *b)
{
    while (b->cnt <= 24) {
        uint32_t byte = 0;
        if (!b->marker) {
            if (b->pos >= b->n) {
                b->marker = 1;
            } else if (b->d[b->pos] == 0xFF) {
                if (b->pos + 1u < b->n && b->d[b->pos + 1u] == 0x00) {
                    byte = 0xFF;
                    b->pos += 2;
                } else {
                    b->marker = 1;
                }
            } else {
                byte = b->d[b->pos++];
            }
        }
        if (b->marker)
            b->fake += 8;
        b->buf = (b->buf << 8) | byte;
        b->cnt += 8;
    }
}

static void j_used(j_bits *b)
{
    if (b->cnt < b->fake) {
        b->fake = b->cnt;
        b->insufficient = 1;
    }
}

static uint32_t j_getbits(j_bits *b, uint32_t s)
{
    uint32_t v;
    if (s == 0)
        return 0;
    if (b->cnt < s)
        j_fill(b);
    v = (b->buf >> (b->cnt - s)) & ((1u << s) - 1u);
    b->cnt -= s;
    j_used(b);
    return v;
}

static int32_t j_extend(uint32_t v, uint32_t s)
{
    if (s == 0)
        return 0;
    if (v < (1u << (s - 1u)))
        return (int32_t)v - (int32_t)(1u << s) + 1;
    return (int32_t)v;
}

/* one symbol; -1: a bad code */
static int32_t j_decode(j_bits *b, const j_huff *t)
{
    uint32_t look, l, code;
    if (b->cnt < 16)
        j_fill(b);
    look = (b->buf >> (b->cnt - 9u)) & 511u;
    if (t->look_len[look]) {
        l = t->look_len[look];
        b->cnt -= l;
        j_used(b);
        return t->look_sym[look];
    }
    code = (b->buf >> (b->cnt - 9u)) & 511u;
    for (l = 10; l <= 16; l++) {
        code = (code << 1) | ((b->buf >> (b->cnt - l)) & 1u);
        if (t->maxcode[l] >= 0 && (int32_t)code <= t->maxcode[l]) {
            int32_t idx = t->valoff[l] + (int32_t)code;
            b->cnt -= l;
            j_used(b);
            if (idx < 0 || idx > 255)
                return -1;
            return t->val[idx];
        }
    }
    return -1;
}

static void j_bits_reset(j_bits *b)
{
    b->buf = 0;
    b->cnt = 0;
    b->fake = 0;
}

/* a restart: the bits left are padding; the RSTn marker is passed */
static void j_restart(j_dec *d, j_bits *b)
{
    uint32_t c;
    j_bits_reset(b);
    if (b->pos + 1u < b->n && b->d[b->pos] == 0xFF && (b->d[b->pos + 1u] & 0xF8u) == 0xD0u) {
        b->pos += 2;
        b->marker = 0;
        b->insufficient = 0;
    }
    for (c = 0; c < d->ncomp; c++)
        d->comp[c].pred = 0;
    d->eobrun = 0;
}

/* ---- the IDCT and the sample planes ---- */
static void j_idct(const int32_t *F, uint8_t *out, uint32_t stride)
{
    int32_t t1[64];
    uint32_t u, n, x;
    for (u = 0; u < 8; u++) {
        uint32_t v, ac = 0;
        for (v = 1; v < 8; v++)
            ac |= (uint32_t)F[v * 8u + u];
        if (ac == 0) {
            int32_t c = (k_idct[0][0] * F[u] + 512) >> 10;
            for (n = 0; n < 8; n++)
                t1[n * 8u + u] = c;
            continue;
        }
        for (n = 0; n < 8; n++) {
            int32_t s = 0;
            for (v = 0; v < 8; v++)
                s += k_idct[n][v] * F[v * 8u + u];
            t1[n * 8u + u] = (s + 512) >> 10;
        }
    }
    for (n = 0; n < 8; n++) {
        const int32_t *r = t1 + n * 8u;
        uint32_t ac = (uint32_t)(r[1] | r[2] | r[3] | r[4] | r[5] | r[6] | r[7]);
        for (x = 0; x < 8; x++) {
            int64_t s = 0;
            int32_t o;
            if (ac == 0) {
                s = (int64_t)k_idct[0][0] * r[0];
            } else {
                for (u = 0; u < 8; u++)
                    s += (int64_t)k_idct[x][u] * r[u];
            }
            o = (int32_t)((s + 32768) >> 16) + 128;
            out[n * stride + x] = (uint8_t)(o < 0 ? 0 : o > 255 ? 255 : o);
        }
    }
}

static int32_t clamp16(int64_t v)
{
    return v < -32768 ? -32768 : v > 32767 ? 32767 : (int32_t)v;
}

/* coefficients (natural order) -> samples of block (bx, by) of component c */
static void j_block_out(j_dec *d, j_comp *c, const int16_t *coef, uint32_t bx, uint32_t by)
{
    int32_t F[64];
    uint32_t i, stride = c->bw * 8u;
    for (i = 0; i < 64; i++)
        F[i] = clamp16((int64_t)coef[i] * c->qt[i]);
    (void)d;
    j_idct(F, c->plane + ((size_t)by * 8u) * stride + (size_t)bx * 8u, stride);
}

/* ---- sequential: one block ---- */
static int j_seq_block(j_dec *d, j_bits *b, j_comp *c, int16_t coef[64])
{
    int32_t s = j_decode(b, &d->dc[c->dc_tab]), k;
    memset(coef, 0, 64u * sizeof coef[0]);
    if (s < 0 || s > 15)
        return 0;
    c->pred += j_extend(j_getbits(b, (uint32_t)s), (uint32_t)s);
    if (c->pred > 0x3FFFFFFF || c->pred < -0x3FFFFFFF)
        c->pred = 0;
    coef[0] = (int16_t)clamp16(c->pred);
    for (k = 1; k < 64;) {
        int32_t rs = j_decode(b, &d->ac[c->ac_tab]), r, sz;
        if (rs < 0)
            return 0;
        r = rs >> 4;
        sz = rs & 15;
        if (sz == 0) {
            if (r != 15)
                break;
            k += 16;
            continue;
        }
        k += r;
        if (k > 63)
            return 0;
        coef[k_zz[k]] = (int16_t)clamp16(j_extend(j_getbits(b, (uint32_t)sz), (uint32_t)sz));
        k++;
    }
    return 1;
}

/* ---- progressive: the four kinds of scan (T.81 G.1.2) ---- */
static int j_prog_dc(j_dec *d, j_bits *b, j_comp *c, int16_t *coef, uint32_t ah, uint32_t al)
{
    if (ah == 0) {
        int32_t s = j_decode(b, &d->dc[c->dc_tab]);
        if (s < 0 || s > 15)
            return 0;
        c->pred += j_extend(j_getbits(b, (uint32_t)s), (uint32_t)s);
        if (c->pred > 0xFFFF || c->pred < -0xFFFF)
            c->pred = 0;
        coef[0] = (int16_t)clamp16((int64_t)c->pred * (1 << al));
    } else if (j_getbits(b, 1)) {
        coef[0] = (int16_t)clamp16((int64_t)coef[0] | (1 << al));
    }
    return 1;
}

static int j_prog_ac_first(j_dec *d, j_bits *b, j_comp *c, int16_t *coef, uint32_t ss, uint32_t se, uint32_t al)
{
    uint32_t k;
    if (d->eobrun > 0) {
        d->eobrun--;
        return 1;
    }
    for (k = ss; k <= se;) {
        int32_t rs = j_decode(b, &d->ac[c->ac_tab]), r, s;
        if (rs < 0)
            return 0;
        r = rs >> 4;
        s = rs & 15;
        if (s == 0) {
            if (r < 15) {
                d->eobrun = (1u << r) - 1u;
                if (r)
                    d->eobrun += j_getbits(b, (uint32_t)r);
                break;
            }
            k += 16;
            continue;
        }
        k += (uint32_t)r;
        if (k > se)
            return 0;
        coef[k_zz[k]] = (int16_t)clamp16((int64_t)j_extend(j_getbits(b, (uint32_t)s), (uint32_t)s) * (1 << al));
        k++;
    }
    return 1;
}

static void j_refine(j_bits *b, int16_t *cf, int32_t p1)
{
    if (j_getbits(b, 1) && (*cf & p1) == 0)
        *cf = (int16_t)clamp16((int64_t)*cf + (*cf >= 0 ? p1 : -p1));
}

static int j_prog_ac_refine(j_dec *d, j_bits *b, j_comp *c, int16_t *coef, uint32_t ss, uint32_t se, uint32_t al)
{
    int32_t p1 = 1 << al;
    uint32_t k = ss;
    if (d->eobrun == 0) {
        while (k <= se) {
            int32_t rs = j_decode(b, &d->ac[c->ac_tab]), r, s, val = 0, done = 0;
            if (rs < 0)
                return 0;
            r = rs >> 4;
            s = rs & 15;
            if (s != 0) {
                if (s != 1)
                    return 0;
                val = j_getbits(b, 1) ? p1 : -p1;
            } else if (r != 15) {
                d->eobrun = 1u << r;
                if (r)
                    d->eobrun += j_getbits(b, (uint32_t)r);
                break;
            }
            /* pass r zero coefficients (refining the non-zero ones met), then put val in the next zero one */
            while (k <= se) {
                int16_t *cf = &coef[k_zz[k]];
                if (*cf != 0) {
                    j_refine(b, cf, p1);
                } else {
                    if (r == 0) {
                        if (val)
                            *cf = (int16_t)val;
                        k++;
                        done = 1;
                        break;
                    }
                    r--;
                }
                k++;
            }
            if (!done && val)
                return 0;   /* the run went past the band before its new coefficient */
        }
    }
    if (d->eobrun > 0) {
        for (; k <= se; k++) {
            int16_t *cf = &coef[k_zz[k]];
            if (*cf != 0)
                j_refine(b, cf, p1);
        }
        d->eobrun--;
    }
    return 1;
}

/* ---- a scan ---- */
static sa1_status j_scan(j_dec *d, const uint8_t *seg, uint32_t len, const uint8_t *data, uint32_t n, uint32_t *consumed)
{
    uint32_t ns, i, ss, se, ah, al, idx[4], mcu = 0, total, inter;
    j_bits b;
    int16_t blk[64];
    *consumed = 0;
    if (!d->frame)
        return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG scan before its frame header");
    if (++d->scans > SA1P_JPEG_SCANS_MAX)
        return sa1p_err(d->e, SA1_ERR_LIMIT, SA1K_WHY_JPEG, "a JPEG with more than %u scans", (unsigned)SA1P_JPEG_SCANS_MAX);
    if (len < 1)
        return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "an empty JPEG scan header");
    ns = seg[0];
    if (ns < 1 || ns > d->ncomp || len != 4u + 2u * ns)
        return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG scan of %u components in a frame of %u", (unsigned)ns, (unsigned)d->ncomp);
    for (i = 0; i < ns; i++) {
        uint32_t cs = seg[1 + 2 * i], t = seg[2 + 2 * i], c, j;
        for (c = 0; c < d->ncomp && d->comp[c].id != cs; c++)
            ;
        if (c == d->ncomp)
            return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG scan naming component %u, not in its frame", (unsigned)cs);
        for (j = 0; j < i; j++)
            if (idx[j] == c)
                return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG scan naming component %u twice", (unsigned)cs);
        idx[i] = c;
        d->comp[c].dc_tab = t >> 4;
        d->comp[c].ac_tab = t & 15u;
        if (d->comp[c].dc_tab > 3 || d->comp[c].ac_tab > 3)
            return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG scan naming Huffman table %u", (unsigned)t);
    }
    ss = seg[1 + 2 * ns];
    se = seg[2 + 2 * ns];
    ah = seg[3 + 2 * ns] >> 4;
    al = seg[3 + 2 * ns] & 15u;
    if (d->progressive) {
        if (ss > se || se > 63 || (ss == 0 && se != 0) || (ss > 0 && ns != 1) || al > 13 || ah > 13 || (ah != 0 && ah != al + 1u))
            return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a progressive JPEG scan of band %u-%u, bits %u/%u", (unsigned)ss,
                            (unsigned)se, (unsigned)ah, (unsigned)al);
    } else if (ss != 0 || se != 63 || ah != 0 || al != 0) {
        return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a sequential JPEG scan of band %u-%u, bits %u/%u", (unsigned)ss, (unsigned)se,
                        (unsigned)ah, (unsigned)al);
    }
    for (i = 0; i < ns; i++) {
        j_comp *c = &d->comp[idx[i]];
        int need_dc = ss == 0 && ah == 0, need_ac = ss > 0 || !d->progressive;
        if (!c->latched) {
            if (!d->qt_defined[c->tq])
                return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG component with no quantisation table %u", (unsigned)c->tq);
            memcpy(c->qt, d->qt[c->tq], sizeof c->qt);
            c->latched = 1;
        }
        if ((need_dc && !d->dc[c->dc_tab].defined) || (need_ac && !d->ac[c->ac_tab].defined))
            return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG scan with an undefined Huffman table");
        c->pred = 0;
    }
    if (ns > 1) {
        uint32_t sum = 0;
        for (i = 0; i < ns; i++)
            sum += d->comp[idx[i]].h * d->comp[idx[i]].v;
        if (sum > 10)
            return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG scan of %u blocks an MCU (10 at most)", (unsigned)sum);
    }
    memset(&b, 0, sizeof b);
    b.d = data;
    b.n = n;
    d->eobrun = 0;
    inter = ns > 1;
    total = inter ? d->mcux * d->mcuy : d->comp[idx[0]].nbw * d->comp[idx[0]].nbh;
    for (mcu = 0; mcu < total; mcu++) {
        if (d->restart && mcu > 0 && mcu % d->restart == 0)
            j_restart(d, &b);
        if (b.insufficient)
            continue;
        for (i = 0; i < ns; i++) {
            j_comp *c = &d->comp[idx[i]];
            uint32_t bx0, by0, nx, ny, x, y;
            if (inter) {
                bx0 = (mcu % d->mcux) * c->h;
                by0 = (mcu / d->mcux) * c->v;
                nx = c->h;
                ny = c->v;
            } else {
                bx0 = mcu % c->nbw;
                by0 = mcu / c->nbw;
                nx = ny = 1;
            }
            for (y = 0; y < ny; y++)
                for (x = 0; x < nx; x++) {
                    uint32_t bx = bx0 + x, by = by0 + y;
                    int ok;
                    if (!d->progressive) {
                        ok = j_seq_block(d, &b, c, blk);
                        if (ok && !b.insufficient)
                            j_block_out(d, c, blk, bx, by);
                    } else {
                        int16_t *cf = c->coef + ((size_t)by * c->bw + bx) * 64u;
                        if (ss == 0)
                            ok = j_prog_dc(d, &b, c, cf, ah, al);
                        else if (ah == 0)
                            ok = j_prog_ac_first(d, &b, c, cf, ss, se, al);
                        else
                            ok = j_prog_ac_refine(d, &b, c, cf, ss, se, al);
                    }
                    if (!ok && !b.insufficient)
                        return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG with a bad code or run in scan %u (MCU %u)",
                                        (unsigned)d->scans, (unsigned)mcu);
                }
        }
    }
    /* the scan ends at the next marker that is not a restart */
    {
        uint32_t p = b.pos;
        while (p + 1u < n) {
            if (data[p] == 0xFF && data[p + 1u] != 0x00 && data[p + 1u] != 0xFF && (data[p + 1u] & 0xF8u) != 0xD0u)
                break;
            p++;
        }
        *consumed = p + 1u < n ? p : n;
    }
    return SA1_OK;
}

/* ---- the frame header ---- */
static sa1_status j_frame(j_dec *d, uint32_t m, const uint8_t *seg, uint32_t len)
{
    uint32_t i, side_max;
    if (d->frame)
        return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG with two frame headers");
    if (m == 0xC3 || m == 0xC5 || m == 0xC6 || m == 0xC7 || m >= 0xC9)
        return sa1p_err(d->e, SA1_ERR_UNSUPPORTED, SA1K_WHY_JPEG_KIND, "a JPEG of frame type %02X (%s): not read", (unsigned)m,
                        m == 0xC3 ? "lossless" : (m < 0xC8 ? "hierarchical" : "arithmetic coding"));
    if (len < 6)
        return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG frame header of %u bytes", (unsigned)len);
    if (seg[0] != 8)
        return sa1p_err(d->e, SA1_ERR_UNSUPPORTED, SA1K_WHY_JPEG_KIND, "a %u-bit JPEG: 8-bit JPEGs are read", (unsigned)seg[0]);
    d->h = be16(seg + 1);
    d->w = be16(seg + 3);
    d->ncomp = seg[5];
    if (d->h == 0)
        return sa1p_err(d->e, SA1_ERR_UNSUPPORTED, SA1K_WHY_JPEG_KIND, "a JPEG whose height comes in a DNL marker: not read");
    if (d->ncomp != 1 && d->ncomp != 3)
        return sa1p_err(d->e, SA1_ERR_UNSUPPORTED, SA1K_WHY_JPEG_KIND, "a JPEG of %u components (CMYK and the like): 1 or 3 are read",
                        (unsigned)d->ncomp);
    if (len != 6u + 3u * d->ncomp)
        return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG frame header of %u bytes for %u components", (unsigned)len,
                        (unsigned)d->ncomp);
    d->progressive = m == 0xC2;
    side_max = d->progressive ? SA1P_SIDE_MAX_WHOLE : SA1P_SIDE_MAX;
    for (i = 0; i < d->ncomp; i++) {
        j_comp *c = &d->comp[i];
        uint32_t k;
        c->id = seg[6 + 3 * i];
        c->h = seg[7 + 3 * i] >> 4;
        c->v = seg[7 + 3 * i] & 15u;
        c->tq = seg[8 + 3 * i];
        if (c->h < 1 || c->h > 4 || c->v < 1 || c->v > 4 || c->tq > 3)
            return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG component of sampling %ux%u, table %u", (unsigned)c->h,
                            (unsigned)c->v, (unsigned)c->tq);
        for (k = 0; k < i; k++)
            if (d->comp[k].id == c->id)
                return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG with two components of id %u", (unsigned)c->id);
    }
    if (d->ncomp == 1)
        d->comp[0].h = d->comp[0].v = 1;
    d->frame = 1;
    return sa1p_caps(d->w, d->h, side_max, d->progressive ? "a progressive JPEG" : "a JPEG", d->e);
}

static sa1_status j_layout(j_dec *d)
{
    uint32_t i;
    d->hmax = d->vmax = 1;
    for (i = 0; i < d->ncomp; i++) {
        if (d->comp[i].h > d->hmax) d->hmax = d->comp[i].h;
        if (d->comp[i].v > d->vmax) d->vmax = d->comp[i].v;
    }
    d->mcux = (d->w + 8u * d->hmax - 1u) / (8u * d->hmax);
    d->mcuy = (d->h + 8u * d->vmax - 1u) / (8u * d->vmax);
    for (i = 0; i < d->ncomp; i++) {
        j_comp *c = &d->comp[i];
        c->bw = d->mcux * c->h;
        c->bh = d->mcuy * c->v;
        c->cw = (d->w * c->h + d->hmax - 1u) / d->hmax;
        c->ch = (d->h * c->v + d->vmax - 1u) / d->vmax;
        c->nbw = (c->cw + 7u) / 8u;
        c->nbh = (c->ch + 7u) / 8u;
        c->plane = (uint8_t *)sa1_host_mem_alloc(d->mh, (size_t)c->bw * c->bh * 64u);
        if (!c->plane)
            return sa1p_err(d->e, SA1_ERR_OUT_OF_MEMORY, SA1K_WHY_MEMORY, "out of memory");
        memset(c->plane, 128, (size_t)c->bw * c->bh * 64u);
        if (d->progressive) {
            c->coef = (int16_t *)sa1_host_mem_alloc(d->mh, (size_t)c->bw * c->bh * 64u * sizeof(int16_t));
            if (!c->coef)
                return sa1p_err(d->e, SA1_ERR_OUT_OF_MEMORY, SA1K_WHY_MEMORY, "out of memory");
        }
    }
    return SA1_OK;
}

static int32_t clamp255(int32_t v)
{
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

static void j_output(j_dec *d, uint8_t *rgba)
{
    uint32_t x, y, c;
    if (d->progressive) {
        for (c = 0; c < d->ncomp; c++) {
            j_comp *cp = &d->comp[c];
            uint32_t bx, by;
            for (by = 0; by < cp->bh; by++)
                for (bx = 0; bx < cp->bw; bx++)
                    j_block_out(d, cp, cp->coef + ((size_t)by * cp->bw + bx) * 64u, bx, by);
        }
    }
    for (y = 0; y < d->h; y++)
        for (x = 0; x < d->w; x++) {
            uint8_t *o = rgba + 4u * ((size_t)y * d->w + x);
            int32_t s[3];
            for (c = 0; c < d->ncomp; c++) {
                const j_comp *cp = &d->comp[c];
                uint32_t sx = x * cp->h / d->hmax, sy = y * cp->v / d->vmax;
                s[c] = cp->plane[(size_t)sy * cp->bw * 8u + sx];
            }
            if (d->ncomp == 1) {
                o[0] = o[1] = o[2] = (uint8_t)s[0];
            } else if (d->adobe && d->transform == 0) {
                o[0] = (uint8_t)s[0];
                o[1] = (uint8_t)s[1];
                o[2] = (uint8_t)s[2];
            } else {
                int32_t yy = s[0], cb = s[1] - 128, cr = s[2] - 128;
                o[0] = (uint8_t)clamp255(yy + ((91881 * cr + 32768) >> 16));
                o[1] = (uint8_t)clamp255(yy + ((-22554 * cb - 46802 * cr + 32768) >> 16));
                o[2] = (uint8_t)clamp255(yy + ((116130 * cb + 32768) >> 16));
            }
            o[3] = 255;
        }
}

static sa1_status j_tables(j_dec *d, uint32_t m, const uint8_t *seg, uint32_t len)
{
    uint32_t p = 0;
    if (m == 0xDB) {
        while (p < len) {
            uint32_t pq = seg[p] >> 4, tq = seg[p] & 15u, k, sz;
            if (pq > 1 || tq > 3)
                return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG quantisation table %u of precision %u", (unsigned)tq,
                                (unsigned)pq);
            sz = pq ? 128u : 64u;
            if (len - p - 1u < sz)
                return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG quantisation table cut short");
            for (k = 0; k < 64; k++)
                d->qt[tq][k_zz[k]] = (uint16_t)(pq ? be16(seg + p + 1 + 2 * k) : seg[p + 1 + k]);
            d->qt_defined[tq] = 1;
            p += 1u + sz;
        }
        return SA1_OK;
    }
    while (p < len) {
        uint32_t tc, th, k, total = 0;
        if (len - p < 17u)
            return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG Huffman table cut short");
        tc = seg[p] >> 4;
        th = seg[p] & 15u;
        if (tc > 1 || th > 3)
            return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG Huffman table of class %u, id %u", (unsigned)tc, (unsigned)th);
        for (k = 0; k < 16; k++)
            total += seg[p + 1 + k];
        if (total > 256 || len - p - 17u < total)
            return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG Huffman table of %u codes", (unsigned)total);
        if (!j_huff_build(tc ? &d->ac[th] : &d->dc[th], seg + p + 1, seg + p + 17, total))
            return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG Huffman table with more codes than its lengths allow");
        p += 17u + total;
    }
    return SA1_OK;
}

/* the marker walk; header_only: stop after the frame header */
static sa1_status j_walk(j_dec *d, const uint8_t *b, uint32_t n, int header_only)
{
    uint32_t pos = 2;
    sa1_status st;
    if (n < 4 || b[0] != 0xFF || b[1] != 0xD8)
        return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "not a JPEG (no SOI)");
    for (;;) {
        uint32_t m, len;
        const uint8_t *seg;
        while (pos < n && b[pos] != 0xFF)
            pos++;          /* bytes between segments: passed over */
        while (pos + 1u < n && b[pos + 1u] == 0xFF)
            pos++;          /* fill bytes */
        if (pos + 1u >= n)
            return header_only ? SA1_ERR_NOT_FOUND : (d->scans ? SA1_OK : sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG with no scan"));
        m = b[pos + 1u];
        pos += 2;
        if (m == 0xD9)
            return header_only ? sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG with no frame header")
                               : (d->scans ? SA1_OK : sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG with no scan"));
        if (m == 0xD8)
            return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG with a second SOI");
        if ((m & 0xF8u) == 0xD0u || m == 0x01 || m == 0x00)
            continue;
        if (n - pos < 2u)
            return header_only ? SA1_ERR_NOT_FOUND : sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG cut inside a segment");
        len = be16(b + pos);
        if (len < 2u)
            return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG segment of length %u", (unsigned)len);
        if (len > n - pos)
            return header_only ? SA1_ERR_NOT_FOUND : sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG segment runs past the file");
        seg = b + pos + 2;
        len -= 2;
        pos += len + 2u;
        if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
            st = j_frame(d, m, seg, len);
            if (st != SA1_OK || header_only)
                return st;
            st = j_layout(d);
            if (st != SA1_OK)
                return st;
        } else if (m == 0xC4 || m == 0xDB) {
            if (!header_only) {
                st = j_tables(d, m, seg, len);
                if (st != SA1_OK)
                    return st;
            }
        } else if (m == 0xCC) {
            return sa1p_err(d->e, SA1_ERR_UNSUPPORTED, SA1K_WHY_JPEG_KIND, "a JPEG with arithmetic coding conditions: not read");
        } else if (m == 0xDD) {
            if (len != 2)
                return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG restart interval of %u bytes", (unsigned)len);
            d->restart = be16(seg);
        } else if (m == 0xDC) {
            return sa1p_err(d->e, SA1_ERR_UNSUPPORTED, SA1K_WHY_JPEG_KIND, "a JPEG with a DNL marker: not read");
        } else if (m == 0xEE) {
            if (len >= 12 && memcmp(seg, "Adobe", 5) == 0) {
                d->adobe = 1;
                d->transform = seg[11];
            }
        } else if (m == 0xDA) {
            uint32_t used;
            if (header_only)
                return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG scan before its frame header");
            st = j_scan(d, seg, len, b + pos, n - pos, &used);
            if (st != SA1_OK)
                return st;
            pos += used;
        } else if ((m >= 0xE0 && m <= 0xEF) || m == 0xFE) {
            /* APPn, COM: passed over */
        } else if (m >= 0xF0 && m <= 0xFD) {
            /* JPGn extensions: passed over */
        } else if (m == 0xDE || m == 0xDF) {
            return sa1p_err(d->e, SA1_ERR_UNSUPPORTED, SA1K_WHY_JPEG_KIND, "a hierarchical JPEG: not read");
        } else {
            return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG with marker %02X", (unsigned)m);
        }
    }
}

static void j_free(j_dec *d)
{
    uint32_t i;
    for (i = 0; i < 3; i++) {
        sa1_host_mem_free(d->mh, d->comp[i].plane);
        sa1_host_mem_free(d->mh, d->comp[i].coef);
    }
    sa1_host_mem_free(d->mh, d);
}

sa1_status sa1p_jpeg_header(const uint8_t *b, uint32_t n, sa1p_head *hd, sa1p_error *e)
{
    j_dec d;
    sa1_status st;
    memset(hd, 0, sizeof *hd);
    memset(&d, 0, sizeof d);
    d.e = e;
    st = j_walk(&d, b, n, 1);
    if (st != SA1_OK)
        return st;
    hd->kind = SA1P_KIND_JPEG;
    hd->w = d.w;
    hd->h = d.h;
    hd->whole = d.progressive;
    hd->pvr_pf = hd->pvr_df = hd->gbix = 0xFFFFFFFFu;
    return SA1_OK;
}

sa1_status sa1p_jpeg_decode(const sa1_host *mh, const uint8_t *b, uint32_t n, uint64_t *budget, sa1p_image *out, sa1p_error *e)
{
    sa1p_head hd;
    j_dec *d;
    sa1_status st;
    memset(out, 0, sizeof *out);
    st = sa1p_jpeg_header(b, n, &hd, e);
    if (st == SA1_ERR_NOT_FOUND)
        return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_JPEG, "a JPEG of %u bytes with no frame header", (unsigned)n);
    if (st != SA1_OK)
        return st;
    if (budget) {
        uint64_t px = (uint64_t)hd.w * hd.h;
        if (*budget < px)
            return sa1p_err(e, SA1_ERR_LIMIT, SA1K_WHY_BUDGET, "%u x %u is over the call's budget of decoded pixels (%llu left)", (unsigned)hd.w,
                            (unsigned)hd.h, (unsigned long long)*budget);
        *budget -= px;
    }
    d = (j_dec *)sa1_host_mem_alloc(mh, sizeof *d);
    if (!d)
        return sa1p_err(e, SA1_ERR_OUT_OF_MEMORY, SA1K_WHY_MEMORY, "out of memory");
    d->mh = mh;
    d->e = e;
    st = j_walk(d, b, n, 0);
    if (st == SA1_OK) {
        out->rgba = (uint8_t *)sa1_host_mem_alloc(mh, (size_t)d->w * d->h * 4u);
        if (!out->rgba) {
            st = sa1p_err(e, SA1_ERR_OUT_OF_MEMORY, SA1K_WHY_MEMORY, "out of memory");
        } else {
            out->w = d->w;
            out->h = d->h;
            j_output(d, out->rgba);
        }
    }
    j_free(d);
    return st;
}
