/*
 * sa1_picture.c - PNG, DDS, single PVR pictures, the PVMX index, the sniff and the picture pipeline (lane r1b-pics, 1.0.0-beta1b; sa1_picture.h).
 *
 * PNG (the W3C PNG specification): every colour type and bit depth (grey 1/2/4/8/16, RGB 8/16, palette 1/2/4/8, grey-alpha 8/16, RGBA 8/16),
 * PLTE, tRNS (palette alpha, grey and RGB keys), Adam7, the five filters, CRC-32 checked on the critical chunks (IHDR, PLTE, IDAT, IEND), IDATs
 * consecutive; 16-bit samples to 8 bits as (v * 255 + 32767) / 65535; gAMA, cHRM, iCCP, sRGB, pHYs, APNG frames and every other ancillary chunk
 * ignored (values as stored). Refused: an unknown critical chunk, a bad IHDR combination, a palette index past PLTE, sizes over the caps.
 * DDS (Microsoft Learn): "DDS ", the 124-byte header and its 32-byte pixel format; DXT1-DXT5 (DXT2 and DXT4 read as DXT3 and DXT5),
 * uncompressed by bit masks at 16, 24 and 32 bits, luminance (L8, A8L8) and alpha-only (A8); the top level only. Refused: a DX10 header, cube
 * maps, volumes, another FourCC, data short of the blocks.
 * PVR: a PVRT chunk (a GBIX chunk before it allowed) through LIB's sa1_pvr_header / sa1_pvr_decode as they are.
 */
#include "sa1_picture.h"

#include <stdarg.h>
#include <stdio.h>

/* ------------------------------------------------------------------------------------------------------------------------------ */
/* small things                                                                                                                    */
/* ------------------------------------------------------------------------------------------------------------------------------ */

sa1_status sa1p_err(sa1p_error *e, sa1_status st, uint32_t why, const char *fmt, ...)
{
    if (e) {
        va_list ap;
        e->why = why;
        va_start(ap, fmt);
        vsnprintf(e->text, sizeof e->text, fmt, ap);
        va_end(ap);
    }
    return st;
}

static const uint32_t k_crc_nib[16] = {
    0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
    0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu, 0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu
};

uint32_t sa1p_crc32(uint32_t crc, const uint8_t *p, size_t n)
{
    size_t i;
    crc = ~crc;
    for (i = 0; i < n; i++) {
        crc ^= p[i];
        crc = (crc >> 4) ^ k_crc_nib[crc & 15u];
        crc = (crc >> 4) ^ k_crc_nib[crc & 15u];
    }
    return ~crc;
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static uint64_t le64(const uint8_t *p)
{
    return (uint64_t)sa1_rd32(p) | ((uint64_t)sa1_rd32(p + 4) << 32);
}

uint32_t sa1p_next_pow2(uint32_t v)
{
    uint32_t p = 1;
    while (p < v && p < 0x80000000u)
        p <<= 1;
    return p;
}

void sa1p_image_free(const sa1_host *mh, sa1p_image *im)
{
    if (im) {
        sa1_host_mem_free(mh, im->rgba);
        im->rgba = NULL;
        im->w = im->h = 0;
    }
}

/* the side and pixel caps of a picture's own size, and the call's budget */
sa1_status sa1p_caps(uint32_t w, uint32_t h, uint32_t side_max, const char *what, sa1p_error *e)
{
    if (w == 0 || h == 0)
        return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_SIZE, "%s of %u x %u: a side of 0", what, (unsigned)w, (unsigned)h);
    if (w > side_max || h > side_max)
        return sa1p_err(e, SA1_ERR_LIMIT, SA1K_WHY_SIZE, "%s of %u x %u: sides up to %u are read", what, (unsigned)w, (unsigned)h,
                        (unsigned)side_max);
    if ((uint64_t)w * h > SA1P_PIXELS_MAX)
        return sa1p_err(e, SA1_ERR_LIMIT, SA1K_WHY_SIZE, "%s of %u x %u: up to %u pixels are read", what, (unsigned)w, (unsigned)h,
                        (unsigned)SA1P_PIXELS_MAX);
    return SA1_OK;
}

static sa1_status take_budget(uint64_t *budget, uint32_t w, uint32_t h, sa1p_error *e)
{
    uint64_t px = (uint64_t)w * h;
    if (budget) {
        if (*budget < px)
            return sa1p_err(e, SA1_ERR_LIMIT, SA1K_WHY_BUDGET, "%u x %u is over the call's budget of decoded pixels (%llu left)",
                            (unsigned)w, (unsigned)h, (unsigned long long)*budget);
        *budget -= px;
    }
    return SA1_OK;
}

static sa1_status alloc_image(const sa1_host *mh, uint32_t w, uint32_t h, sa1p_image *out, sa1p_error *e)
{
    out->w = w;
    out->h = h;
    out->rgba = (uint8_t *)sa1_host_mem_alloc(mh, (size_t)w * h * 4u);
    if (!out->rgba) {
        out->w = out->h = 0;
        return sa1p_err(e, SA1_ERR_OUT_OF_MEMORY, SA1K_WHY_MEMORY, "out of memory for %u x %u", (unsigned)w, (unsigned)h);
    }
    return SA1_OK;
}

uint32_t sa1p_sniff(const uint8_t *b, uint32_t n)
{
    static const uint8_t png_sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    if (!b)
        return SA1P_KIND_UNKNOWN;
    if (n >= 8 && memcmp(b, png_sig, 8) == 0)
        return SA1P_KIND_PNG;
    if (n >= 3 && b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF)
        return SA1P_KIND_JPEG;
    if (n >= 4 && memcmp(b, "DDS ", 4) == 0)
        return SA1P_KIND_DDS;
    if (n >= 4 && (memcmp(b, "PVRT", 4) == 0 || memcmp(b, "GBIX", 4) == 0))
        return SA1P_KIND_PVR;
    if (n >= 4 && memcmp(b, "PVMX", 4) == 0)
        return SA1P_KIND_PVMX;
    if (n >= 4 && memcmp(b, "PVMH", 4) == 0)
        return SA1P_KIND_PVM;
    if (n >= 4 && (memcmp(b, "GVMH", 4) == 0 || memcmp(b, "GVRT", 4) == 0 || memcmp(b, "GCIX", 4) == 0))
        return SA1P_KIND_GVM;
    if ((n >= 2 && b[0] == 'B' && b[1] == 'M') || (n >= 4 && memcmp(b, "GIF8", 4) == 0) || (n >= 4 && memcmp(b, "II*", 3) == 0) ||
        (n >= 4 && memcmp(b, "MM", 2) == 0 && b[2] == 0 && b[3] == 42) || (n >= 12 && memcmp(b, "RIFF", 4) == 0 && memcmp(b + 8, "WEBP", 4) == 0))
        return SA1P_KIND_OTHER;
    return SA1P_KIND_UNKNOWN;
}

const char *sa1p_kind_name(uint32_t kind)
{
    switch (kind) {
    case SA1P_KIND_PNG:   return "PNG";
    case SA1P_KIND_JPEG:  return "JPEG";
    case SA1P_KIND_DDS:   return "DDS";
    case SA1P_KIND_PVR:   return "PVR";
    case SA1P_KIND_PVMX:  return "PVMX";
    case SA1P_KIND_PVM:   return "PVM";
    case SA1P_KIND_GVM:   return "GameCube texture";
    case SA1P_KIND_OTHER: return "BMP, GIF, TIFF or WebP";
    default:              return "unknown";
    }
}

/* ------------------------------------------------------------------------------------------------------------------------------ */
/* PNG                                                                                                                             */
/* ------------------------------------------------------------------------------------------------------------------------------ */

typedef struct png_info {
    uint32_t w, h, depth, ctype, interlace;
    uint32_t channels, bits;     /* bits per pixel */
} png_info;

static const uint8_t k_png_sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };

static sa1_status png_ihdr(const uint8_t *b, uint32_t n, png_info *pi, sa1p_error *e)
{
    const uint8_t *d;
    uint32_t len, side_max, ok;
    if (n < 33u)
        return SA1_ERR_NOT_FOUND;
    if (memcmp(b, k_png_sig, 8) != 0)
        return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG, "not a PNG (its signature)");
    len = be32(b + 8);
    if (len != 13u || memcmp(b + 12, "IHDR", 4) != 0)
        return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG, "a PNG whose first chunk is not a 13-byte IHDR");
    if (sa1p_crc32(0, b + 12, 17) != be32(b + 29))
        return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG_CRC, "a PNG with a bad CRC in IHDR (offset 8 + 25)");
    d = b + 16;
    pi->w = be32(d);
    pi->h = be32(d + 4);
    pi->depth = d[8];
    pi->ctype = d[9];
    pi->interlace = d[12];
    if (d[10] != 0 || d[11] != 0 || d[12] > 1)
        return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG, "a PNG with compression %u, filter %u, interlace %u", (unsigned)d[10],
                        (unsigned)d[11], (unsigned)d[12]);
    switch (pi->ctype) {
    case 0: ok = pi->depth == 1 || pi->depth == 2 || pi->depth == 4 || pi->depth == 8 || pi->depth == 16; pi->channels = 1; break;
    case 2: ok = pi->depth == 8 || pi->depth == 16; pi->channels = 3; break;
    case 3: ok = pi->depth == 1 || pi->depth == 2 || pi->depth == 4 || pi->depth == 8; pi->channels = 1; break;
    case 4: ok = pi->depth == 8 || pi->depth == 16; pi->channels = 2; break;
    case 6: ok = pi->depth == 8 || pi->depth == 16; pi->channels = 4; break;
    default: ok = 0; pi->channels = 0; break;
    }
    if (!ok)
        return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG, "a PNG of colour type %u at %u bits", (unsigned)pi->ctype, (unsigned)pi->depth);
    pi->bits = pi->channels * pi->depth;
    side_max = pi->interlace ? SA1P_SIDE_MAX_WHOLE : SA1P_SIDE_MAX;
    if (pi->w > 0x7FFFFFFFu || pi->h > 0x7FFFFFFFu)
        return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG, "a PNG of %u x %u", (unsigned)pi->w, (unsigned)pi->h);
    return sa1p_caps(pi->w, pi->h, side_max, pi->interlace ? "an interlaced PNG" : "a PNG", e);
}

sa1_status sa1p_png_header(const uint8_t *b, uint32_t n, sa1p_head *hd, sa1p_error *e)
{
    png_info pi;
    sa1_status st;
    memset(hd, 0, sizeof *hd);
    st = png_ihdr(b, n, &pi, e);
    if (st != SA1_OK)
        return st;
    hd->kind = SA1P_KIND_PNG;
    hd->w = pi.w;
    hd->h = pi.h;
    hd->whole = pi.interlace;
    hd->pvr_pf = hd->pvr_df = hd->gbix = 0xFFFFFFFFu;
    return SA1_OK;
}

static const uint8_t k_a7[7][4] = { { 0, 0, 8, 8 }, { 4, 0, 8, 8 }, { 0, 4, 4, 8 }, { 2, 0, 4, 4 }, { 0, 2, 2, 4 }, { 1, 0, 2, 2 }, { 0, 1, 1, 2 } };

typedef struct png_dec {
    png_info pi;
    uint8_t plte[256 * 3];
    uint32_t nplte;
    uint8_t trns[256];
    uint32_t ntrns, has_key;
    uint32_t key[3];
    uint8_t *rgba;
    uint8_t *cur, *prev;        /* one row each: filter byte + rowbytes */
    uint32_t pass, npass, x0, y0, dx, dy, pw, ph, prow, rowbytes, fill;
    sa1p_error *e;
} png_dec;

static uint32_t png_rowbytes(const png_info *pi, uint32_t w)
{
    return (uint32_t)(((uint64_t)w * pi->bits + 7u) / 8u);
}

/* the next pass with pixels (Adam7) or the only one; 0: none left */
static int png_next_pass(png_dec *d)
{
    while (d->pass < d->npass) {
        uint32_t x0, y0, dx, dy;
        if (d->pi.interlace) {
            x0 = k_a7[d->pass][0];
            y0 = k_a7[d->pass][1];
            dx = k_a7[d->pass][2];
            dy = k_a7[d->pass][3];
        } else {
            x0 = y0 = 0;
            dx = dy = 1;
        }
        d->pass++;
        d->pw = d->pi.w > x0 ? (d->pi.w - x0 + dx - 1u) / dx : 0u;
        d->ph = d->pi.h > y0 ? (d->pi.h - y0 + dy - 1u) / dy : 0u;
        if (d->pw == 0 || d->ph == 0)
            continue;
        d->x0 = x0;
        d->y0 = y0;
        d->dx = dx;
        d->dy = dy;
        d->prow = 0;
        d->rowbytes = png_rowbytes(&d->pi, d->pw);
        d->fill = 0;
        memset(d->prev, 0, (size_t)d->rowbytes + 1u);
        return 1;
    }
    return 0;
}

static uint64_t png_need(const png_info *pi)
{
    uint64_t need = 0;
    uint32_t p;
    if (!pi->interlace)
        return (uint64_t)pi->h * (1u + png_rowbytes(pi, pi->w));
    for (p = 0; p < 7; p++) {
        uint32_t x0 = k_a7[p][0], y0 = k_a7[p][1], dx = k_a7[p][2], dy = k_a7[p][3];
        uint32_t pw = pi->w > x0 ? (pi->w - x0 + dx - 1u) / dx : 0u, ph = pi->h > y0 ? (pi->h - y0 + dy - 1u) / dy : 0u;
        if (pw && ph)
            need += (uint64_t)ph * (1u + png_rowbytes(pi, pw));
    }
    return need;
}

static uint8_t to8(uint32_t v16)
{
    return (uint8_t)((v16 * 255u + 32767u) / 65535u);
}

static uint32_t png_sample(const uint8_t *row, uint32_t i, uint32_t depth)
{
    if (depth == 8)
        return row[i];
    if (depth == 16)
        return ((uint32_t)row[2u * i] << 8) | row[2u * i + 1u];
    {
        uint32_t bit = i * depth, sh = 8u - depth - (bit & 7u);
        return ((uint32_t)row[bit >> 3] >> sh) & ((1u << depth) - 1u);
    }
}

static sa1_status png_emit(png_dec *d, const uint8_t *row)
{
    const png_info *pi = &d->pi;
    uint32_t x, y = d->y0 + d->prow * d->dy, dep = pi->depth;
    uint32_t maxv = (1u << dep) - 1u;
    for (x = 0; x < d->pw; x++) {
        uint8_t *o = d->rgba + 4u * ((size_t)y * pi->w + d->x0 + (size_t)x * d->dx);
        switch (pi->ctype) {
        case 0: {
            uint32_t v = png_sample(row, x, dep);
            uint8_t g = dep == 16 ? to8(v) : (uint8_t)(v * 255u / maxv);
            o[0] = o[1] = o[2] = g;
            o[3] = (d->has_key && v == d->key[0]) ? 0 : 255;
            break;
        }
        case 2: {
            uint32_t r = png_sample(row, 3u * x, dep), g = png_sample(row, 3u * x + 1u, dep), bl = png_sample(row, 3u * x + 2u, dep);
            if (dep == 16) {
                o[0] = to8(r); o[1] = to8(g); o[2] = to8(bl);
            } else {
                o[0] = (uint8_t)r; o[1] = (uint8_t)g; o[2] = (uint8_t)bl;
            }
            o[3] = (d->has_key && r == d->key[0] && g == d->key[1] && bl == d->key[2]) ? 0 : 255;
            break;
        }
        case 3: {
            uint32_t v = png_sample(row, x, dep);
            if (v >= d->nplte)
                return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG, "a PNG with palette index %u past its %u PLTE entries (row %u)",
                                (unsigned)v, (unsigned)d->nplte, (unsigned)y);
            o[0] = d->plte[3u * v];
            o[1] = d->plte[3u * v + 1u];
            o[2] = d->plte[3u * v + 2u];
            o[3] = v < d->ntrns ? d->trns[v] : 255;
            break;
        }
        case 4: {
            uint32_t g = png_sample(row, 2u * x, dep), a = png_sample(row, 2u * x + 1u, dep);
            o[0] = o[1] = o[2] = dep == 16 ? to8(g) : (uint8_t)g;
            o[3] = dep == 16 ? to8(a) : (uint8_t)a;
            break;
        }
        default: {
            uint32_t c;
            for (c = 0; c < 4; c++) {
                uint32_t v = png_sample(row, 4u * x + c, dep);
                o[c] = dep == 16 ? to8(v) : (uint8_t)v;
            }
            break;
        }
        }
    }
    return SA1_OK;
}

static uint8_t paeth(uint8_t a, uint8_t b, uint8_t c)
{
    int32_t p = (int32_t)a + b - c, pa = p - a, pb = p - b, pc = p - c;
    if (pa < 0) pa = -pa;
    if (pb < 0) pb = -pb;
    if (pc < 0) pc = -pc;
    if (pa <= pb && pa <= pc)
        return a;
    return pb <= pc ? b : c;
}

static sa1_status png_row_done(png_dec *d)
{
    uint8_t *r = d->cur + 1, *pr = d->prev + 1;
    uint32_t f = d->cur[0], i, n = d->rowbytes, bpp = d->pi.bits >= 8 ? d->pi.bits / 8u : 1u;
    sa1_status st;
    switch (f) {
    case 0:
        break;
    case 1:
        for (i = bpp; i < n; i++) r[i] = (uint8_t)(r[i] + r[i - bpp]);
        break;
    case 2:
        for (i = 0; i < n; i++) r[i] = (uint8_t)(r[i] + pr[i]);
        break;
    case 3:
        for (i = 0; i < n; i++) r[i] = (uint8_t)(r[i] + (((uint32_t)(i >= bpp ? r[i - bpp] : 0) + pr[i]) >> 1));
        break;
    case 4:
        for (i = 0; i < n; i++) r[i] = (uint8_t)(r[i] + paeth(i >= bpp ? r[i - bpp] : 0, pr[i], i >= bpp ? pr[i - bpp] : 0));
        break;
    default:
        return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG, "a PNG with filter type %u (row %u of pass %u)", (unsigned)f,
                        (unsigned)d->prow, (unsigned)d->pass);
    }
    st = png_emit(d, r);
    if (st != SA1_OK)
        return st;
    {
        uint8_t *t = d->prev;
        d->prev = d->cur;
        d->cur = t;
    }
    d->fill = 0;
    if (++d->prow == d->ph)
        (void)png_next_pass(d);
    return SA1_OK;
}

static sa1_status png_sink(void *user, const uint8_t *p, uint32_t n)
{
    png_dec *d = (png_dec *)user;
    while (n > 0) {
        uint32_t want, k;
        if (d->ph == 0 || d->prow >= d->ph)
            return sa1p_err(d->e, SA1_ERR_BAD_FORMAT, SA1K_WHY_INFLATE, "its compressed data is longer than the picture");
        want = d->rowbytes + 1u - d->fill;
        k = n < want ? n : want;
        memcpy(d->cur + d->fill, p, k);
        d->fill += k;
        p += k;
        n -= k;
        if (d->fill == d->rowbytes + 1u) {
            sa1_status st = png_row_done(d);
            if (st != SA1_OK)
                return st;
        }
    }
    return SA1_OK;
}

static int png_letters(const uint8_t *t)
{
    uint32_t i;
    for (i = 0; i < 4; i++)
        if (!((t[i] >= 'A' && t[i] <= 'Z') || (t[i] >= 'a' && t[i] <= 'z')))
            return 0;
    return 1;
}

sa1_status sa1p_png_decode(const sa1_host *mh, const uint8_t *b, uint32_t n, uint64_t *budget, sa1p_image *out, sa1p_error *e)
{
    png_dec *d;
    sa1_status st;
    uint32_t pos, idat_total = 0, idat_state = 0, seen_plte = 0, seen_iend = 0, pass, at = 0;
    uint8_t *idat = NULL;
    memset(out, 0, sizeof *out);
    d = (png_dec *)sa1_host_mem_alloc(mh, sizeof *d);
    if (!d)
        return sa1p_err(e, SA1_ERR_OUT_OF_MEMORY, SA1K_WHY_MEMORY, "out of memory");
    d->e = e;
    st = png_ihdr(b, n, &d->pi, e);
    if (st == SA1_ERR_NOT_FOUND)
        st = sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG, "a PNG of %u bytes", (unsigned)n);
    if (st != SA1_OK)
        goto done;
    /* the chunks, twice: first every rule and the IDAT bytes' total, then the copy */
    for (pass = 0; pass < 2 && st == SA1_OK; pass++) {
        pos = 33;
        idat_state = 0;
        seen_plte = 0;
        seen_iend = 0;
        while (pos < n && !seen_iend) {
            uint32_t len, crit;
            const uint8_t *t, *data;
            if (n - pos < 12u) {
                st = sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG, "a PNG chunk header cut at offset %u", (unsigned)pos);
                break;
            }
            len = be32(b + pos);
            t = b + pos + 4;
            data = b + pos + 8;
            if (len > 0x7FFFFFFFu || len > n - pos - 12u) {
                st = sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG, "a PNG chunk of %u bytes at offset %u runs past the file", (unsigned)len,
                              (unsigned)pos);
                break;
            }
            if (!png_letters(t)) {
                st = sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG, "a PNG chunk type that is not four letters (offset %u)", (unsigned)pos);
                break;
            }
            crit = !(t[0] & 0x20u);
            if (pass == 0 && crit && sa1p_crc32(0, t, (size_t)len + 4u) != be32(data + len)) {
                st = sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG_CRC, "a PNG with a bad CRC in %c%c%c%c (offset %u + %u)", t[0], t[1], t[2],
                              t[3], (unsigned)pos, (unsigned)(len + 8u));
                break;
            }
            if (memcmp(t, "IDAT", 4) == 0) {
                if (idat_state == 2) {
                    st = sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG, "a PNG whose IDAT chunks are not consecutive (offset %u)", (unsigned)pos);
                    break;
                }
                if (d->pi.ctype == 3 && !seen_plte) {
                    st = sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG, "a palette PNG with no PLTE before its IDAT");
                    break;
                }
                idat_state = 1;
                if (pass == 0)
                    idat_total += len;
                else {
                    memcpy(idat + at, data, len);
                    at += len;
                }
            } else {
                if (idat_state == 1)
                    idat_state = 2;
                if (memcmp(t, "IEND", 4) == 0) {
                    seen_iend = 1;
                } else if (memcmp(t, "PLTE", 4) == 0) {
                    if (seen_plte || idat_state) {
                        st = sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG, "a PNG with a second PLTE, or one after IDAT");
                        break;
                    }
                    seen_plte = 1;
                    if (d->pi.ctype == 0 || d->pi.ctype == 4) {
                        st = sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG, "a grey PNG with a PLTE");
                        break;
                    }
                    if (len == 0 || len % 3u != 0 || len / 3u > 256u || (d->pi.ctype == 3 && len / 3u > (1u << d->pi.depth))) {
                        st = sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG, "a PNG with a PLTE of %u bytes at %u bits", (unsigned)len,
                                      (unsigned)d->pi.depth);
                        break;
                    }
                    if (d->pi.ctype == 3) {
                        memcpy(d->plte, data, len);
                        d->nplte = len / 3u;
                    }
                } else if (memcmp(t, "tRNS", 4) == 0 && pass == 0 && !idat_state) {
                    if (d->pi.ctype == 3) {
                        if (!seen_plte || len > d->nplte) {
                            st = sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG, "a PNG with a tRNS of %u entries for %u PLTE entries",
                                          (unsigned)len, (unsigned)d->nplte);
                            break;
                        }
                        memcpy(d->trns, data, len);
                        d->ntrns = len;
                    } else if (d->pi.ctype == 0 || d->pi.ctype == 2) {
                        uint32_t want = d->pi.ctype == 0 ? 2u : 6u, k;
                        if (len != want) {
                            st = sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG, "a PNG with a tRNS of %u bytes for colour type %u", (unsigned)len,
                                          (unsigned)d->pi.ctype);
                            break;
                        }
                        for (k = 0; k < want / 2u; k++)
                            d->key[k] = ((uint32_t)data[2u * k] << 8) | data[2u * k + 1u];
                        d->has_key = 1;
                    }
                    /* colour types 4 and 6 carry alpha already: a tRNS there is ignored */
                } else if (crit) {
                    st = sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG, "a PNG with an unknown critical chunk %c%c%c%c (offset %u)", t[0], t[1],
                                  t[2], t[3], (unsigned)pos);
                    break;
                }
            }
            pos += 12u + len;
        }
        if (st != SA1_OK)
            break;
        if (pass == 0) {
            if (idat_total == 0) {
                st = sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PNG, "a PNG with no IDAT");
                break;
            }
            idat = (uint8_t *)sa1_host_mem_alloc(mh, idat_total);
            if (!idat) {
                st = sa1p_err(e, SA1_ERR_OUT_OF_MEMORY, SA1K_WHY_MEMORY, "out of memory");
                break;
            }
        }
    }
    if (st != SA1_OK)
        goto done;
    st = take_budget(budget, d->pi.w, d->pi.h, e);
    if (st != SA1_OK)
        goto done;
    st = alloc_image(mh, d->pi.w, d->pi.h, out, e);
    if (st != SA1_OK)
        goto done;
    d->rgba = out->rgba;
    {
        uint32_t rb = png_rowbytes(&d->pi, d->pi.w);
        d->cur = (uint8_t *)sa1_host_mem_alloc(mh, 2u * ((size_t)rb + 1u));
        if (!d->cur) {
            st = sa1p_err(e, SA1_ERR_OUT_OF_MEMORY, SA1K_WHY_MEMORY, "out of memory");
            goto done;
        }
        d->prev = d->cur + rb + 1u;
    }
    d->npass = d->pi.interlace ? 7u : 1u;
    d->pass = 0;
    (void)png_next_pass(d);
    {
        uint8_t *rows = d->cur < d->prev ? d->cur : d->prev;
        st = sa1p_inflate(mh, idat, idat_total, png_need(&d->pi), png_sink, d, e);
        d->cur = rows;
    }
done:
    if (st != SA1_OK)
        sa1p_image_free(mh, out);
    if (d) {
        sa1_host_mem_free(mh, d->cur);
        sa1_host_mem_free(mh, d);
    }
    sa1_host_mem_free(mh, idat);
    return st;
}

/* ------------------------------------------------------------------------------------------------------------------------------ */
/* DDS                                                                                                                             */
/* ------------------------------------------------------------------------------------------------------------------------------ */

#define DDPF_ALPHAPIXELS 0x1u
#define DDPF_ALPHA       0x2u
#define DDPF_FOURCC      0x4u
#define DDPF_RGB         0x40u
#define DDPF_YUV         0x200u
#define DDPF_LUMINANCE   0x20000u

typedef struct dds_info {
    uint32_t w, h, kind;     /* kind: 1 DXT1, 3 DXT3, 5 DXT5, 10 masks */
    uint32_t bits, mask[4];  /* masks: R G B A (luminance in R) */
    uint32_t lum, alpha_only, premul;
} dds_info;

static int mask_ok(uint32_t m, uint32_t bits, uint32_t *shift, uint32_t *width)
{
    uint32_t s = 0, w = 0;
    if (m == 0) {
        *shift = *width = 0;
        return 1;
    }
    if (bits < 32 && (m >> bits) != 0)
        return 0;
    while (!((m >> s) & 1u))
        s++;
    while (s + w < 32 && ((m >> (s + w)) & 1u))
        w++;
    if (s + w < 32 && (m >> (s + w)) != 0)
        return 0;       /* not contiguous */
    if (w > 16)
        return 0;
    *shift = s;
    *width = w;
    return 1;
}

static sa1_status dds_parse(const uint8_t *b, uint32_t n, dds_info *di, sa1p_error *e)
{
    uint32_t flags, pff, four, caps2, i, sh, wd;
    memset(di, 0, sizeof *di);
    if (n < 128u)
        return SA1_ERR_NOT_FOUND;
    if (memcmp(b, "DDS ", 4) != 0 || sa1_rd32(b + 4) != 124u || sa1_rd32(b + 76) != 32u)
        return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_DDS, "a DDS whose header sizes are not 124 and 32");
    flags = sa1_rd32(b + 8);
    di->h = sa1_rd32(b + 12);
    di->w = sa1_rd32(b + 16);
    pff = sa1_rd32(b + 80);
    four = sa1_rd32(b + 84);
    caps2 = sa1_rd32(b + 112);
    if (caps2 & 0x200u)
        return sa1p_err(e, SA1_ERR_UNSUPPORTED, SA1K_WHY_DDS_KIND, "a DDS cube map: not read");
    if ((caps2 & 0x200000u) || ((flags & 0x800000u) && sa1_rd32(b + 24) > 1u))
        return sa1p_err(e, SA1_ERR_UNSUPPORTED, SA1K_WHY_DDS_KIND, "a DDS volume texture: not read");
    if (pff & DDPF_FOURCC) {
        if (four == 0x31545844u) {              /* DXT1 */
            di->kind = 1;
        } else if (four == 0x32545844u || four == 0x33545844u) {   /* DXT2, DXT3 */
            di->kind = 3;
            di->premul = four == 0x32545844u;
        } else if (four == 0x34545844u || four == 0x35545844u) {   /* DXT4, DXT5 */
            di->kind = 5;
            di->premul = four == 0x34545844u;
        } else if (four == 0x30315844u) {       /* DX10 */
            return sa1p_err(e, SA1_ERR_UNSUPPORTED, SA1K_WHY_DDS_KIND, "a DDS with a DX10 header (BC4 to BC7 and the rest): not read");
        } else {
            return sa1p_err(e, SA1_ERR_UNSUPPORTED, SA1K_WHY_DDS_KIND, "a DDS of FourCC %08X: not read", (unsigned)four);
        }
    } else if (pff & DDPF_YUV) {
        return sa1p_err(e, SA1_ERR_UNSUPPORTED, SA1K_WHY_DDS_KIND, "a YUV DDS: not read");
    } else if (pff & (DDPF_RGB | DDPF_LUMINANCE | DDPF_ALPHA)) {
        di->kind = 10;
        di->bits = sa1_rd32(b + 88);
        for (i = 0; i < 4; i++)
            di->mask[i] = sa1_rd32(b + 92 + 4u * i);
        di->lum = (pff & DDPF_LUMINANCE) != 0;
        di->alpha_only = (pff & (DDPF_RGB | DDPF_LUMINANCE)) == 0;
        if (!(pff & (DDPF_ALPHAPIXELS | DDPF_ALPHA)))
            di->mask[3] = 0;
        if (di->alpha_only)
            di->mask[0] = di->mask[1] = di->mask[2] = 0;
        if (di->lum)
            di->mask[1] = di->mask[2] = 0;
        if (!(di->bits == 8 || di->bits == 16 || di->bits == 24 || di->bits == 32))
            return sa1p_err(e, SA1_ERR_UNSUPPORTED, SA1K_WHY_DDS_KIND, "a DDS of %u bits a pixel: not read", (unsigned)di->bits);
        for (i = 0; i < 4; i++)
            if (!mask_ok(di->mask[i], di->bits, &sh, &wd))
                return sa1p_err(e, SA1_ERR_UNSUPPORTED, SA1K_WHY_DDS_KIND, "a DDS with channel mask %08X at %u bits: not read",
                                (unsigned)di->mask[i], (unsigned)di->bits);
        if ((di->mask[0] & di->mask[1]) || (di->mask[0] & di->mask[2]) || (di->mask[1] & di->mask[2]) ||
            ((di->mask[0] | di->mask[1] | di->mask[2]) & di->mask[3]))
            return sa1p_err(e, SA1_ERR_UNSUPPORTED, SA1K_WHY_DDS_KIND, "a DDS whose channel masks overlap: not read");
        if ((di->mask[0] | di->mask[1] | di->mask[2] | di->mask[3]) == 0)
            return sa1p_err(e, SA1_ERR_UNSUPPORTED, SA1K_WHY_DDS_KIND, "a DDS with no channel mask: not read");
    } else {
        return sa1p_err(e, SA1_ERR_UNSUPPORTED, SA1K_WHY_DDS_KIND, "a DDS of pixel format flags %08X: not read", (unsigned)pff);
    }
    return sa1p_caps(di->w, di->h, SA1P_SIDE_MAX, "a DDS", e);
}

sa1_status sa1p_dds_header(const uint8_t *b, uint32_t n, sa1p_head *hd, sa1p_error *e)
{
    dds_info di;
    sa1_status st = dds_parse(b, n, &di, e);
    memset(hd, 0, sizeof *hd);
    if (st != SA1_OK)
        return st;
    hd->kind = SA1P_KIND_DDS;
    hd->w = di.w;
    hd->h = di.h;
    hd->pvr_pf = hd->pvr_df = hd->gbix = 0xFFFFFFFFu;
    return SA1_OK;
}

static void rgb565(uint32_t v, uint32_t c[3])
{
    uint32_t r = (v >> 11) & 31u, g = (v >> 5) & 63u, bl = v & 31u;
    c[0] = (r << 3) | (r >> 2);
    c[1] = (g << 2) | (g >> 4);
    c[2] = (bl << 3) | (bl >> 2);
}

/* one 4 x 4 colour block (BC1's layout) into px[16][4]; four: always the four-colour mode (BC2, BC3) */
static void dxt_colour(const uint8_t *blk, int four, uint8_t px[16][4])
{
    uint32_t c0 = sa1_rd16(blk), c1 = sa1_rd16(blk + 2), idx = sa1_rd32(blk + 4), pal[4][4], a[3], bb[3], i;
    rgb565(c0, a);
    rgb565(c1, bb);
    for (i = 0; i < 3; i++) {
        pal[0][i] = a[i];
        pal[1][i] = bb[i];
        if (four || c0 > c1) {
            pal[2][i] = (2u * a[i] + bb[i] + 1u) / 3u;
            pal[3][i] = (a[i] + 2u * bb[i] + 1u) / 3u;
        } else {
            pal[2][i] = (a[i] + bb[i]) / 2u;
            pal[3][i] = 0;
        }
    }
    pal[0][3] = pal[1][3] = pal[2][3] = 255;
    pal[3][3] = (four || c0 > c1) ? 255u : 0u;
    for (i = 0; i < 16; i++) {
        uint32_t k = (idx >> (2u * i)) & 3u;
        px[i][0] = (uint8_t)pal[k][0];
        px[i][1] = (uint8_t)pal[k][1];
        px[i][2] = (uint8_t)pal[k][2];
        px[i][3] = (uint8_t)pal[k][3];
    }
}

static uint32_t scale_bits(uint32_t v, uint32_t width)
{
    uint32_t mx;
    if (width == 0)
        return 0;
    if (width == 8)
        return v;
    mx = (1u << width) - 1u;
    return (v * 255u + mx / 2u) / mx;
}

sa1_status sa1p_dds_decode(const sa1_host *mh, const uint8_t *b, uint32_t n, uint64_t *budget, sa1p_image *out, sa1p_error *e)
{
    dds_info di;
    sa1_status st;
    const uint8_t *data = b + 128;
    uint64_t avail = n >= 128u ? (uint64_t)n - 128u : 0u;
    uint32_t x, y;
    memset(out, 0, sizeof *out);
    st = dds_parse(b, n, &di, e);
    if (st == SA1_ERR_NOT_FOUND)
        return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_DDS, "a DDS of %u bytes", (unsigned)n);
    if (st != SA1_OK)
        return st;
    if (di.kind != 10) {
        uint64_t bw = (di.w + 3u) / 4u, bh = (di.h + 3u) / 4u, bs = di.kind == 1 ? 8u : 16u;
        if (bw * bh * bs > avail)
            return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_DDS, "a DDS of %u x %u needs %llu bytes of blocks, has %llu", (unsigned)di.w,
                            (unsigned)di.h, (unsigned long long)(bw * bh * bs), (unsigned long long)avail);
        st = take_budget(budget, di.w, di.h, e);
        if (st == SA1_OK)
            st = alloc_image(mh, di.w, di.h, out, e);
        if (st != SA1_OK)
            return st;
        for (y = 0; y < bh; y++)
            for (x = 0; x < bw; x++) {
                const uint8_t *blk = data + (size_t)(y * bw + x) * bs;
                uint8_t px[16][4];
                uint32_t i;
                if (di.kind == 1) {
                    dxt_colour(blk, 0, px);
                } else if (di.kind == 3) {
                    dxt_colour(blk + 8, 1, px);
                    for (i = 0; i < 16; i++) {
                        uint32_t a4 = (blk[i >> 1] >> ((i & 1u) * 4u)) & 15u;
                        px[i][3] = (uint8_t)(a4 * 17u);
                    }
                } else {
                    uint32_t a0 = blk[0], a1 = blk[1], al[8], k;
                    uint64_t bits = 0;
                    dxt_colour(blk + 8, 1, px);
                    al[0] = a0;
                    al[1] = a1;
                    if (a0 > a1) {
                        for (k = 1; k <= 6; k++)
                            al[k + 1] = ((7u - k) * a0 + k * a1 + 3u) / 7u;
                    } else {
                        for (k = 1; k <= 4; k++)
                            al[k + 1] = ((5u - k) * a0 + k * a1 + 2u) / 5u;
                        al[6] = 0;
                        al[7] = 255;
                    }
                    for (k = 0; k < 6; k++)
                        bits |= (uint64_t)blk[2 + k] << (8u * k);
                    for (i = 0; i < 16; i++)
                        px[i][3] = (uint8_t)al[(bits >> (3u * i)) & 7u];
                }
                for (i = 0; i < 16; i++) {
                    uint32_t xx = 4u * x + (i & 3u), yy = 4u * y + (i >> 2);
                    if (xx < di.w && yy < di.h)
                        memcpy(out->rgba + 4u * ((size_t)yy * di.w + xx), px[i], 4);
                }
            }
        return SA1_OK;
    }
    {
        uint32_t bpp = di.bits / 8u, sh[4], wd[4], i;
        uint64_t need = (uint64_t)di.w * di.h * bpp;
        if (need > avail)
            return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_DDS, "a DDS of %u x %u at %u bits needs %llu bytes, has %llu", (unsigned)di.w,
                            (unsigned)di.h, (unsigned)di.bits, (unsigned long long)need, (unsigned long long)avail);
        for (i = 0; i < 4; i++)
            (void)mask_ok(di.mask[i], di.bits, &sh[i], &wd[i]);
        st = take_budget(budget, di.w, di.h, e);
        if (st == SA1_OK)
            st = alloc_image(mh, di.w, di.h, out, e);
        if (st != SA1_OK)
            return st;
        for (y = 0; y < di.h; y++)
            for (x = 0; x < di.w; x++) {
                const uint8_t *p = data + ((size_t)y * di.w + x) * bpp;
                uint8_t *o = out->rgba + 4u * ((size_t)y * di.w + x);
                uint32_t v = 0, k, c[4];
                for (k = 0; k < bpp; k++)
                    v |= (uint32_t)p[k] << (8u * k);
                for (k = 0; k < 4; k++)
                    c[k] = scale_bits((v & di.mask[k]) >> sh[k], wd[k]);
                if (di.lum)
                    c[1] = c[2] = c[0];
                o[0] = (uint8_t)c[0];
                o[1] = (uint8_t)c[1];
                o[2] = (uint8_t)c[2];
                o[3] = di.mask[3] ? (uint8_t)c[3] : 255u;
            }
    }
    return SA1_OK;
}

/* ------------------------------------------------------------------------------------------------------------------------------ */
/* a single PVR (LIB's reader)                                                                                                     */
/* ------------------------------------------------------------------------------------------------------------------------------ */

static sa1_status pvr_find(const uint8_t *b, uint32_t n, uint32_t *off, uint32_t *gbix, sa1p_error *e)
{
    *off = 0;
    *gbix = 0xFFFFFFFFu;
    if (n >= 8 && memcmp(b, "GBIX", 4) == 0) {
        uint32_t gl = sa1_rd32(b + 4);
        if (gl > n - 8u)
            return n < 16u ? SA1_ERR_NOT_FOUND : sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PVR, "a PVR whose GBIX chunk runs past the file");
        if (gl >= 4)
            *gbix = sa1_rd32(b + 8);
        *off = 8u + gl;
    }
    if (n - *off < 16u)
        return SA1_ERR_NOT_FOUND;
    if (memcmp(b + *off, "PVRT", 4) != 0)
        return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PVR, "a PVR with no PVRT chunk at offset %u", (unsigned)*off);
    return SA1_OK;
}

sa1_status sa1p_pvr_header1(const uint8_t *b, uint32_t n, sa1p_head *hd, sa1p_error *e)
{
    uint32_t off, gbix, w, h, pf, df;
    sa1_status st;
    memset(hd, 0, sizeof *hd);
    st = pvr_find(b, n, &off, &gbix, e);
    if (st != SA1_OK)
        return st;
    st = sa1_pvr_header(b + off, n - off, &w, &h, &pf, &df);
    if (st != SA1_OK)
        return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PVR, "a PVR LIB's reader refuses (%u x %u: sides 1 to %u)", (unsigned)sa1_rd16(b + off + 12),
                        (unsigned)sa1_rd16(b + off + 14), (unsigned)SA1P_PVR_SIDE_MAX);
    hd->kind = SA1P_KIND_PVR;
    hd->w = w;
    hd->h = h;
    hd->pvr_pf = pf;
    hd->pvr_df = df;
    hd->gbix = gbix;
    return SA1_OK;
}

sa1_status sa1p_pvr_decode1(const sa1_host *mh, const uint8_t *b, uint32_t n, uint64_t *budget, sa1p_image *out, sa1p_error *e)
{
    sa1p_head hd;
    uint32_t off, gbix;
    sa1_status st;
    memset(out, 0, sizeof *out);
    st = pvr_find(b, n, &off, &gbix, e);
    if (st == SA1_ERR_NOT_FOUND)
        return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PVR, "a PVR of %u bytes", (unsigned)n);
    if (st != SA1_OK)
        return st;
    st = sa1p_pvr_header1(b, n, &hd, e);
    if (st != SA1_OK)
        return st;
    st = take_budget(budget, hd.w, hd.h, e);
    if (st == SA1_OK)
        st = alloc_image(mh, hd.w, hd.h, out, e);
    if (st != SA1_OK)
        return st;
    st = sa1_pvr_decode(b + off, n - off, out->rgba, (size_t)hd.w * hd.h * 4u);
    if (st != SA1_OK) {
        sa1p_image_free(mh, out);
        if (st == SA1_ERR_UNSUPPORTED)
            return sa1p_err(e, SA1_ERR_UNSUPPORTED, SA1K_WHY_PVR_KIND, "a PVR of pixel format %u, data format %u: not read (palettised, bump or "
                            "another kind)", (unsigned)hd.pvr_pf, (unsigned)hd.pvr_df);
        return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_PVR, "a PVR of %u x %u (pixel format %u, data format %u) LIB's reader refuses: %s",
                        (unsigned)hd.w, (unsigned)hd.h, (unsigned)hd.pvr_pf, (unsigned)hd.pvr_df, "its data is shorter than its size");
    }
    return SA1_OK;
}

/* ------------------------------------------------------------------------------------------------------------------------------ */
/* dispatch                                                                                                                        */
/* ------------------------------------------------------------------------------------------------------------------------------ */

static sa1_status not_read(uint32_t kind, sa1p_error *e)
{
    if (kind == SA1P_KIND_UNKNOWN)
        return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_NOT_PICTURE, "not a picture libsa1 reads (unknown first bytes)");
    return sa1p_err(e, SA1_ERR_UNSUPPORTED, SA1K_WHY_KIND, "a %s picture: not read", sa1p_kind_name(kind));
}

sa1_status sa1p_header(const uint8_t *b, uint32_t n, sa1p_head *hd, sa1p_error *e)
{
    uint32_t k = sa1p_sniff(b, n);
    memset(hd, 0, sizeof *hd);
    switch (k) {
    case SA1P_KIND_PNG:  return sa1p_png_header(b, n, hd, e);
    case SA1P_KIND_JPEG: return sa1p_jpeg_header(b, n, hd, e);
    case SA1P_KIND_DDS:  return sa1p_dds_header(b, n, hd, e);
    case SA1P_KIND_PVR:  return sa1p_pvr_header1(b, n, hd, e);
    default:             return not_read(k, e);
    }
}

sa1_status sa1p_decode(const sa1_host *mh, const uint8_t *b, uint32_t n, uint64_t *budget, sa1p_image *out, sa1p_error *e)
{
    uint32_t k = sa1p_sniff(b, n);
    memset(out, 0, sizeof *out);
    if (n > SA1P_FILE_MAX)
        return sa1p_err(e, SA1_ERR_LIMIT, SA1K_WHY_FILE_BIG, "a picture of %u bytes: up to %u are read", (unsigned)n, (unsigned)SA1P_FILE_MAX);
    switch (k) {
    case SA1P_KIND_PNG:  return sa1p_png_decode(mh, b, n, budget, out, e);
    case SA1P_KIND_JPEG: return sa1p_jpeg_decode(mh, b, n, budget, out, e);
    case SA1P_KIND_DDS:  return sa1p_dds_decode(mh, b, n, budget, out, e);
    case SA1P_KIND_PVR:  return sa1p_pvr_decode1(mh, b, n, budget, out, e);
    default:             return not_read(k, e);
    }
}

/* ------------------------------------------------------------------------------------------------------------------------------ */
/* PVMX                                                                                                                            */
/* ------------------------------------------------------------------------------------------------------------------------------ */

sa1_status sa1p_pvmx_parse(const uint8_t *b, uint32_t n, uint64_t file_size, sa1p_pvmx_entry *ents, uint32_t max_ents, uint32_t *count,
                           uint32_t *complete, sa1p_error *e)
{
    uint32_t p = 5, cnt = 0;
    *count = 0;
    *complete = 0;
    if (!b || n < 5u) {
        if (file_size > n)
            return SA1_ERR_NOT_FOUND;
        return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_ARCHIVE, "a PVMX of %u bytes", (unsigned)n);
    }
    if (memcmp(b, "PVMX", 4) != 0)
        return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_ARCHIVE, "not a PVMX");
    if (b[4] != 1)
        return sa1p_err(e, SA1_ERR_UNSUPPORTED, SA1K_WHY_ARCHIVE, "a PVMX of version %u: version 1 is read", (unsigned)b[4]);
    for (;;) {
        sa1p_pvmx_entry en;
        uint32_t seen = 0;
        if (p >= n)
            goto cut;
        if (b[p] == 0) {
            *count = cnt;
            *complete = 1;
            return SA1_OK;
        }
        if (cnt >= max_ents || cnt >= SA1P_PVMX_ENTRIES_MAX)
            return sa1p_err(e, SA1_ERR_LIMIT, SA1K_WHY_ARCHIVE, "a PVMX with more than %u entries", (unsigned)SA1P_PVMX_ENTRIES_MAX);
        memset(&en, 0, sizeof en);
        en.gbix = 0xFFFFFFFFu;
        for (;;) {
            uint32_t t;
            if (p >= n)
                goto cut;
            t = b[p++];
            if (t == 0)
                break;
            if (t > 3)
                return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_ARCHIVE, "a PVMX with a field of type %u (entry %u, offset %u)", (unsigned)t,
                                (unsigned)cnt, (unsigned)(p - 1u));
            if (seen & (1u << t))
                return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_ARCHIVE, "a PVMX entry with two fields of type %u (entry %u)", (unsigned)t,
                                (unsigned)cnt);
            seen |= 1u << t;
            if (t == 1) {
                if (n - p < 4u)
                    goto cut;
                en.gbix = sa1_rd32(b + p);
                p += 4;
            } else if (t == 3) {
                if (n - p < 8u)
                    goto cut;
                en.dim_w = sa1_rd32(b + p);
                en.dim_h = sa1_rd32(b + p + 4);
                p += 8;
            } else {
                uint32_t k, lim = n - p < SA1P_PVMX_NAME_MAX + 1u ? n - p : SA1P_PVMX_NAME_MAX + 1u;
                for (k = 0; k < lim && b[p + k]; k++)
                    ;
                if (k == lim) {
                    if (lim < SA1P_PVMX_NAME_MAX + 1u)
                        goto cut;
                    return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_ARCHIVE, "a PVMX entry name over %u bytes (entry %u)",
                                    (unsigned)SA1P_PVMX_NAME_MAX, (unsigned)cnt);
                }
                en.name_at = p;
                en.name_len = k;
                p += k + 1u;
            }
        }
        if (n - p < 16u)
            goto cut;
        en.offset = le64(b + p);
        en.size = le64(b + p + 8);
        p += 16;
        if (en.offset > file_size || en.size > file_size - en.offset)
            return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_ARCHIVE, "a PVMX entry %u runs past the file (offset %llu, %llu bytes, file %llu)",
                            (unsigned)cnt, (unsigned long long)en.offset, (unsigned long long)en.size, (unsigned long long)file_size);
        if (ents)
            ents[cnt] = en;
        cnt++;
    }
cut:
    *count = cnt;
    if (file_size > n)
        return SA1_OK;      /* known at first use: *complete stays 0 */
    return sa1p_err(e, SA1_ERR_BAD_FORMAT, SA1K_WHY_ARCHIVE, "a PVMX whose index runs past the file (entry %u)", (unsigned)cnt);
}

/* ------------------------------------------------------------------------------------------------------------------------------ */
/* the pipeline                                                                                                                    */
/* ------------------------------------------------------------------------------------------------------------------------------ */

sa1_status sa1p_reduce(const sa1_host *mh, sa1p_image *im, uint32_t max_side, uint32_t *halvings)
{
    if (halvings)
        *halvings = 0;
    if (max_side == 0)
        return SA1_ERR_INVALID_ARGUMENT;
    while (im->w > max_side || im->h > max_side) {
        uint32_t nw = im->w > 1u ? (im->w + 1u) / 2u : 1u, nh = im->h > 1u ? (im->h + 1u) / 2u : 1u, x, y;
        uint8_t *o = (uint8_t *)sa1_host_mem_alloc(mh, (size_t)nw * nh * 4u);
        if (!o)
            return SA1_ERR_OUT_OF_MEMORY;
        for (y = 0; y < nh; y++)
            for (x = 0; x < nw; x++) {
                uint32_t xs[2], ys[2], i, j, c, sa = 0, sc[3] = { 0, 0, 0 }, pc[3] = { 0, 0, 0 };
                uint8_t *d = o + 4u * ((size_t)y * nw + x);
                xs[0] = 2u * x < im->w ? 2u * x : im->w - 1u;
                xs[1] = 2u * x + 1u < im->w ? 2u * x + 1u : xs[0];
                ys[0] = 2u * y < im->h ? 2u * y : im->h - 1u;
                ys[1] = 2u * y + 1u < im->h ? 2u * y + 1u : ys[0];
                for (j = 0; j < 2; j++)
                    for (i = 0; i < 2; i++) {
                        const uint8_t *s = im->rgba + 4u * ((size_t)ys[j] * im->w + xs[i]);
                        sa += s[3];
                        for (c = 0; c < 3; c++) {
                            sc[c] += (uint32_t)s[c] * s[3];
                            pc[c] += s[c];
                        }
                    }
                for (c = 0; c < 3; c++)
                    d[c] = (uint8_t)(sa ? (sc[c] + sa / 2u) / sa : (pc[c] + 2u) / 4u);
                d[3] = (uint8_t)((sa + 2u) / 4u);
            }
        sa1_host_mem_free(mh, im->rgba);
        im->rgba = o;
        im->w = nw;
        im->h = nh;
        if (halvings)
            (*halvings)++;
    }
    return SA1_OK;
}

/* 16.16 source coordinate of destination texel x (centres aligned, clamped to the edge texels) */
static void map_axis(uint32_t x, uint32_t src, uint32_t dst, uint32_t *i0, uint32_t *i1, uint32_t *f)
{
    int64_t s = (int64_t)(((uint64_t)(2u * x + 1u) * src * 65536u) / (2u * (uint64_t)dst)) - 32768;
    int64_t hi = (int64_t)(src - 1u) << 16;
    if (s < 0)
        s = 0;
    if (s > hi)
        s = hi;
    *i0 = (uint32_t)(s >> 16);
    *f = (uint32_t)(s & 0xFFFF);
    *i1 = *i0 + 1u < src ? *i0 + 1u : *i0;
}

sa1_status sa1p_pow2(const sa1_host *mh, sa1p_image *im, uint32_t *resampled)
{
    uint32_t W = sa1p_next_pow2(im->w), H = sa1p_next_pow2(im->h), x, y;
    uint8_t *o;
    if (resampled)
        *resampled = 0;
    if (W == im->w && H == im->h)
        return SA1_OK;
    o = (uint8_t *)sa1_host_mem_alloc(mh, (size_t)W * H * 4u);
    if (!o)
        return SA1_ERR_OUT_OF_MEMORY;
    for (y = 0; y < H; y++) {
        uint32_t y0, y1, fy;
        map_axis(y, im->h, H, &y0, &y1, &fy);
        for (x = 0; x < W; x++) {
            uint32_t x0, x1, fx, c;
            const uint8_t *s00, *s10, *s01, *s11;
            uint8_t *d = o + 4u * ((size_t)y * W + x);
            map_axis(x, im->w, W, &x0, &x1, &fx);
            s00 = im->rgba + 4u * ((size_t)y0 * im->w + x0);
            s10 = im->rgba + 4u * ((size_t)y0 * im->w + x1);
            s01 = im->rgba + 4u * ((size_t)y1 * im->w + x0);
            s11 = im->rgba + 4u * ((size_t)y1 * im->w + x1);
            for (c = 0; c < 4; c++) {
                uint64_t top = (uint64_t)s00[c] * (65536u - fx) + (uint64_t)s10[c] * fx;
                uint64_t bot = (uint64_t)s01[c] * (65536u - fx) + (uint64_t)s11[c] * fx;
                d[c] = (uint8_t)((top * (65536u - fy) + bot * fy + 0x80000000u) >> 32);
            }
        }
    }
    sa1_host_mem_free(mh, im->rgba);
    im->rgba = o;
    im->w = W;
    im->h = H;
    if (resampled)
        *resampled = 1;
    return SA1_OK;
}

void sa1p_checker(uint8_t *rgba)
{
    uint32_t x, y;
    for (y = 0; y < SA1P_CHECKER_SIDE; y++)
        for (x = 0; x < SA1P_CHECKER_SIDE; x++) {
            uint8_t *o = rgba + 4u * (y * SA1P_CHECKER_SIDE + x);
            int magenta = (((x >> 3) + (y >> 3)) & 1u) == 0;
            o[0] = magenta ? 0xFF : 0x00;
            o[1] = 0x00;
            o[2] = magenta ? 0xFF : 0x00;
            o[3] = 0xFF;
        }
}

void sa1p_white(uint8_t *rgba)
{
    memset(rgba, 0xFF, 8u * 8u * 4u);
}
