/*
 * sa1_skin_pics.c - a file skin's pictures: sources, sets, positions, fills, the report rows and the self-test (lane r1b-pics, 1.0.0-beta1b;
 * sa1_skin_pics.h says what and in which order; sadc docs/research/gsa1_100_skins.md 3.7 T1-T11 with RS2.3, RS2.4, RS2.6, RS2.8).
 *
 * Nothing of a mod is kept but the decoded pixels of the positions the skin draws: entry names are compared in memory for the measure by names
 * (a source with no global index) and never kept, logged or returned; log lines carry numbers and the host's own relative paths only.
 */
#include "sa1_picture.h"
#include "sa1_skin_pics.h"
#include "sa1_capture.h"

#include <stdio.h>
#include <stdlib.h>

#include "sa1_picture_samples.h"

/* ------------------------------------------------------------------------------------------------------------------------------ */
/* the words                                                                                                                       */
/* ------------------------------------------------------------------------------------------------------------------------------ */

static const char *const k_why[SA1K_WHY_COUNT] = {
    "",
    "no pictures for the set",
    "the pack has fewer entries",
    "its index.txt line names a file that is not there",
    "not a picture libsa1 reads",
    "a picture of a kind not read",
    "a PNG that breaks a rule",
    "a PNG with a bad CRC",
    "its compressed data is broken",
    "a JPEG that breaks a rule",
    "a JPEG of a kind not read",
    "a DDS that breaks a rule",
    "a DDS of a kind not read",
    "a PVR LIB's reader refuses",
    "a palettised or bump PVR: not read",
    "its sides or pixels are over the caps",
    "over 8 MiB",
    "its archive was refused",
    "over the skin's 32 MiB of pictures",
    "over the call's budget of decoded pixels",
    "over the 64 MiB of picture bytes a skin hands over",
    "not handed whole",
    "out of memory",
};

const char *sa1k_pics_why(uint32_t why)
{
    return why < SA1K_WHY_COUNT ? k_why[why] : "?";
}

/* ------------------------------------------------------------------------------------------------------------------------------ */
/* the self-test (T11)                                                                                                             */
/* ------------------------------------------------------------------------------------------------------------------------------ */

typedef struct st_sink {
    uint32_t crc;
} st_sink;

static sa1_status st_single(const sa1_host *mh, const uint8_t *b, uint32_t n, uint32_t *crc)
{
    sa1p_image im;
    sa1p_error e;
    uint64_t budget = SA1P_PIXELS_MAX;
    sa1_status st = sa1p_decode(mh, b, n, &budget, &im, &e);
    if (st != SA1_OK)
        return st;
    *crc = sa1p_crc32(*crc, im.rgba, (size_t)im.w * im.h * 4u);
    sa1p_image_free(mh, &im);
    return SA1_OK;
}

static sa1_status st_pvm(const sa1_host *mh, const uint8_t *b, uint32_t n, uint32_t *crc)
{
    sa1_pvm_entry ents[8];
    uint32_t cnt = 0, i;
    sa1_status st = sa1_pvm_parse(b, n, ents, 8, &cnt);
    if (st != SA1_OK)
        return st;
    for (i = 0; i < cnt; i++) {
        st = st_single(mh, b + ents[i].offset, ents[i].length, crc);
        if (st != SA1_OK)
            return st;
    }
    return cnt ? SA1_OK : SA1_ERR_BAD_FORMAT;
}

static sa1_status st_sample(const sa1_host *mh, const sa1p_sample *s, uint32_t *crc)
{
    *crc = 0;
    switch (s->form) {
    case SA1P_SAMPLE_SINGLE:
        return st_single(mh, s->bytes, s->len, crc);
    case SA1P_SAMPLE_PVMX: {
        sa1p_pvmx_entry ents[8];
        uint32_t cnt = 0, complete = 0, i;
        sa1p_error e;
        sa1_status st = sa1p_pvmx_parse(s->bytes, s->len, s->len, ents, 8, &cnt, &complete, &e);
        if (st != SA1_OK || !complete || cnt == 0)
            return st != SA1_OK ? st : SA1_ERR_BAD_FORMAT;
        for (i = 0; i < cnt; i++) {
            st = st_single(mh, s->bytes + ents[i].offset, (uint32_t)ents[i].size, crc);
            if (st != SA1_OK)
                return st;
        }
        return SA1_OK;
    }
    case SA1P_SAMPLE_PVM:
        return st_pvm(mh, s->bytes, s->len, crc);
    case SA1P_SAMPLE_PRS: {
        /* sa1_prs_decompress reads only ctx->host: a zeroed context of the same host */
        sa1_context *ctx = (sa1_context *)sa1_host_mem_alloc(mh, sizeof(sa1_context));
        uint8_t *out = NULL;
        uint32_t olen = 0;
        sa1_status st;
        if (!ctx)
            return SA1_ERR_OUT_OF_MEMORY;
        ctx->host = *mh;
        st = sa1_prs_decompress(ctx, s->bytes, s->len, SA1_MAX_UNPACKED_SIZE, &out, &olen);
        if (st == SA1_OK)
            st = st_pvm(mh, out, olen, crc);
        if (out)
            sa1_host_mem_free(mh, out);
        sa1_host_mem_free(mh, ctx);
        return st;
    }
    default: {
        uint8_t px[SA1P_CHECKER_SIDE * SA1P_CHECKER_SIDE * 4];
        sa1p_checker(px);
        *crc = sa1p_crc32(0, px, sizeof px);
        return SA1_OK;
    }
    }
}

sa1_status sa1k_pics_selftest(char *line, uint32_t line_size)
{
    return sa1p_selftest_samples(k_sa1p_samples, (uint32_t)(sizeof k_sa1p_samples / sizeof k_sa1p_samples[0]), line, line_size);
}

sa1_status sa1p_selftest_samples(const void *samples, uint32_t num, char *line, uint32_t line_size)
{
    static const char *const families[] = { "PNG", "JPEG", "DDS", "PVMX", "PVM", "PRS", "checkerboard" };
    const sa1p_sample *table = (const sa1p_sample *)samples;
    sa1_host mh;
    uint32_t f, i;
    char buf[160];
    size_t used = 0;
    memset(&mh, 0, sizeof mh);
    buf[0] = 0;
    for (f = 0; f < sizeof families / sizeof families[0]; f++) {
        uint32_t n = 0;
        for (i = 0; i < num; i++) {
            const sa1p_sample *s = &table[i];
            uint32_t crc = 0;
            sa1_status st;
            if (strcmp(s->family, families[f]) != 0)
                continue;
            n++;
            st = st_sample(&mh, s, &crc);
            if (st != SA1_OK || crc != s->crc) {
                if (line && line_size)
                    snprintf(line, line_size, "%s failed (%s: %s)", families[f], s->label, st != SA1_OK ? sa1_status_string(st) : "the pixels differ");
                return SA1_ERR_BAD_FORMAT;
            }
        }
        if (n == 0) {
            if (line && line_size)
                snprintf(line, line_size, "%s failed (no sample)", families[f]);
            return SA1_ERR_BAD_FORMAT;
        }
        used += (size_t)snprintf(buf + used, sizeof buf - used, "%s%s ok", f ? ", " : "", families[f]);
        if (used >= sizeof buf)
            used = sizeof buf - 1u;
    }
    if (line && line_size)
        snprintf(line, line_size, "%s", buf);
    return SA1_OK;
}

#if defined(SA1_API_SKIN_FILE)

SA1_API sa1_status sa1_skin_pictures_selftest(char *line, uint32_t line_size)
{
    return sa1k_pics_selftest(line, line_size);
}

/* ------------------------------------------------------------------------------------------------------------------------------ */
/* the made set                                                                                                                    */
/* ------------------------------------------------------------------------------------------------------------------------------ */

struct sa1k_pics {
    sa1_archive archive;
    int16_t pos[SA1_SKIN_SETS][SA1_SKIN_TEX_NUMBERS];   /* position of (set, number), -1 none */
    uint8_t alpha[SA1_SKIN_TEX_MAX];
    uint32_t super_uses_base;
    uint32_t held;
};

const sa1_archive *sa1k_pics_archive(const sa1k_pics *p)
{
    return p ? &p->archive : NULL;
}

int32_t sa1k_pics_position(const sa1k_pics *p, uint32_t set, uint32_t number)
{
    if (!p || set >= SA1_SKIN_SETS || number >= SA1_SKIN_TEX_NUMBERS)
        return -1;
    if (set == SA1_SKIN_SET_SUPER && p->super_uses_base)
        set = SA1_SKIN_SET_BASE;
    return p->pos[set][number];
}

uint32_t sa1k_pics_alpha(const sa1k_pics *p, int32_t position)
{
    if (!p || position < 0 || (uint32_t)position >= p->archive.num_textures)
        return SA1_TEXALPHA_NONE;
    return p->alpha[position];
}

uint32_t sa1k_pics_held(const sa1k_pics *p)
{
    return p ? p->held : 0u;
}

void sa1k_pics_free(sa1_context *ctx, sa1k_pics *p)
{
    uint32_t i;
    if (!p)
        return;
    if (p->archive.tex) {
        for (i = 0; i < p->archive.num_textures; i++)
            sa1_mem_free(ctx, p->archive.tex[i].rgba);
        sa1_mem_free(ctx, p->archive.tex);
    }
    sa1_mem_free(ctx, p);
}

/* ------------------------------------------------------------------------------------------------------------------------------ */
/* the call's working state                                                                                                        */
/* ------------------------------------------------------------------------------------------------------------------------------ */

#define PK_NONE 0xFFu
#define PK_ARCHIVES_MAX 32u
#define PK_SINGLES_MAX  512u

typedef struct pk_src {
    uint32_t kind, first, fmt, set, serves, cand, how, fault, why, entries, complete, by_names, group, refused, colour, has_gbix;
    uint32_t score[SA1_SKIN_SETS];
    const uint8_t *bytes;
    uint32_t size;
    uint64_t file_size;
    uint8_t *owned;              /* an unpacked PRS */
    sa1p_pvmx_entry *px;
    sa1_pvm_entry *pv;
    int16_t num[SA1_SKIN_TEX_NUMBERS];   /* a group: pics index of number n, -1 none */
    const char *name;
} pk_src;

typedef struct pk_disc {
    const sa1_archive *ar;
    uint32_t n;
    uint32_t *gbix_sorted;       /* (gbix) ascending, with the texture index in idx_sorted */
    uint16_t *idx_sorted;
    char (*names)[32];           /* lower-case names, sorted */
} pk_disc;

typedef struct pk_pos {
    uint32_t set, number, src, entry, status, why, format, src_w, src_h, w, h, gbix, pf, df, fill, halv, res, alpha;
    char text[112];              /* the decoder's words for a refusal */
} pk_pos;

typedef struct pk_call {
    sa1_context *ctx;
    const sa1_host *mh;
    const sa1_skin_file_desc *fd;
    int32_t base_kind;
    int make;
    pk_src *src;
    uint32_t nsrc;
    pk_disc disc[SA1_SKIN_SETS];
    uint32_t lives_gbix, lives_index;
    int32_t serve[SA1_SKIN_SETS];        /* source index serving each model set, -1 none (HUD: the source of the lives icon) */
    uint32_t hud_entry;
    int32_t hud_src;
    uint8_t used[SA1_SKIN_SETS][32];
    uint32_t super_own;                  /* SUPER drawn with a source of its own */
    pk_pos pos[SA1_SKIN_TEX_MAX];
    uint32_t npos;
    uint64_t budget;
    uint64_t prs_left;
} pk_call;

/* the host's name for a log line: its last 96 bytes, printable ASCII (a space kept), else '?' */
static void log_name(const char *in, char out[104])
{
    size_t n = 0, i, start = 0;
    if (!in) {
        snprintf(out, 104, "(no name)");
        return;
    }
    while (n < SA1_SKIN_NAME_MAX && in[n])
        n++;
    if (n > 96)
        start = n - 96;
    i = 0;
    if (start) {
        memcpy(out, "...", 3);
        i = 3;
    }
    for (; start < n; start++)
        out[i++] = (in[start] >= 0x20 && in[start] < 0x7F) ? in[start] : '?';
    out[i] = 0;
}

static char lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
}

/* the stem of a name (the part after the last / or \, before the last .), lower case, at most 31 bytes; 0: empty */
static uint32_t stem_of(const char *s, uint32_t len, char out[32])
{
    uint32_t a = 0, b = len, i, k = 0;
    for (i = 0; i < len; i++)
        if (s[i] == '/' || s[i] == '\\')
            a = i + 1u;
    for (i = len; i > a; i--)
        if (s[i - 1u] == '.') {
            b = i - 1u;
            break;
        }
    for (i = a; i < b && k < 31u; i++)
        out[k++] = lower(s[i]);
    out[k] = 0;
    return k;
}

static uint32_t cstrlen(const char *s, uint32_t max)
{
    uint32_t n = 0;
    while (s && n < max && s[n])
        n++;
    return n;
}

static int cmp_u32pair(const void *a, const void *b)
{
    const uint32_t *x = (const uint32_t *)a, *y = (const uint32_t *)b;
    return x[0] < y[0] ? -1 : x[0] > y[0] ? 1 : (x[1] < y[1] ? -1 : x[1] > y[1]);
}

static int cmp_name(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

/* the base's disc archives (only Sonic is a base in this version) */
static const char *const k_base_sets[SA1_SKIN_SETS] = { "SONIC", "SUPERSONIC", "CON_REGULAR" };
#define PK_LIVES_INDEX 12u

static int name_eq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if (lower(*a) != lower(*b))
            return 0;
    return *a == *b;
}

static void disc_free(pk_call *c)
{
    uint32_t s;
    for (s = 0; s < SA1_SKIN_SETS; s++) {
        sa1_mem_free(c->ctx, c->disc[s].gbix_sorted);
        sa1_mem_free(c->ctx, c->disc[s].names);
        memset(&c->disc[s], 0, sizeof c->disc[s]);
    }
}

static sa1_status disc_init(pk_call *c)
{
    const sa1_charset *cs = &c->ctx->chars[c->base_kind];
    uint32_t s, a, i;
    c->lives_gbix = 0xFFFFFFFFu;
    c->lives_index = PK_LIVES_INDEX;
    for (s = 0; s < SA1_SKIN_SETS; s++) {
        pk_disc *d = &c->disc[s];
        for (a = 0; a < cs->num_archives; a++)
            if (name_eq(cs->archives[a].name, k_base_sets[s]))
                break;
        if (a == cs->num_archives)
            continue;
        d->ar = &cs->archives[a];
        d->n = d->ar->num_textures;
        if (d->n == 0)
            continue;
        d->gbix_sorted = (uint32_t *)sa1_mem_array(c->ctx, d->n, 2u * sizeof(uint32_t));
        d->names = (char (*)[32])sa1_mem_array(c->ctx, d->n, 32u);
        if (!d->gbix_sorted || !d->names)
            return SA1_ERR_OUT_OF_MEMORY;
        for (i = 0; i < d->n; i++) {
            uint32_t k;
            d->gbix_sorted[2u * i] = d->ar->tex[i].gbix;
            d->gbix_sorted[2u * i + 1u] = i;
            for (k = 0; k < 31 && d->ar->tex[i].name[k]; k++)
                d->names[i][k] = lower(d->ar->tex[i].name[k]);
            d->names[i][k] = 0;
        }
        qsort(d->gbix_sorted, d->n, 2u * sizeof(uint32_t), cmp_u32pair);
        qsort(d->names, d->n, 32u, cmp_name);
        if (s == SA1_SKIN_SET_HUD && d->n > PK_LIVES_INDEX)
            c->lives_gbix = d->ar->tex[PK_LIVES_INDEX].gbix;
    }
    return SA1_OK;
}

/* the disc texture of set s carrying gbix, -1 none */
static int32_t disc_find_gbix(const pk_call *c, uint32_t s, uint32_t gbix)
{
    const pk_disc *d = &c->disc[s];
    uint32_t lo = 0, hi = d->n;
    if (!d->gbix_sorted || gbix == 0xFFFFFFFFu)
        return -1;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2u;
        if (d->gbix_sorted[2u * mid] < gbix)
            lo = mid + 1u;
        else
            hi = mid;
    }
    if (lo < d->n && d->gbix_sorted[2u * lo] == gbix)
        return (int32_t)d->gbix_sorted[2u * lo + 1u];
    return -1;
}

static int disc_has_name(const pk_call *c, uint32_t s, const char *stem)
{
    const pk_disc *d = &c->disc[s];
    char key[32];
    if (!d->names || !stem[0])
        return 0;
    memset(key, 0, sizeof key);
    memcpy(key, stem, strlen(stem) < 31 ? strlen(stem) : 31);
    return bsearch(key, d->names, d->n, 32u, cmp_name) != NULL;
}

/* ------------------------------------------------------------------------------------------------------------------------------ */
/* validation                                                                                                                      */
/* ------------------------------------------------------------------------------------------------------------------------------ */

sa1_status sa1k_pics_validate(sa1_context *ctx, const sa1_skin_file_desc *fd)
{
    uint32_t i;
    if (!fd)
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin pictures: no file description");
    if (fd->num_pics > SA1_SKIN_PIC_SOURCES_MAX)
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin pictures: %u picture sources handed; %u are read", (unsigned)fd->num_pics,
                        (unsigned)SA1_SKIN_PIC_SOURCES_MAX);
    if (fd->num_pics && !fd->pics)
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin pictures: %u picture sources and no array", (unsigned)fd->num_pics);
    if (fd->missing > SA1_SKIN_MISSING_BASE)
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin pictures: missing = %u (0, 1 or 2)", (unsigned)fd->missing);
    if (fd->pic_max != 0 && fd->pic_max != 256u && fd->pic_max != 512u && fd->pic_max != 1024u)
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin pictures: pic_max = %u (256, 512 or 1024)", (unsigned)fd->pic_max);
    for (i = 0; i < fd->num_pics; i++) {
        const sa1_skin_pic_src *p = &fd->pics[i];
        if (p->kind != SA1_SKIN_PIC_ARCHIVE && p->kind != SA1_SKIN_PIC_SINGLE)
            return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin pictures: source %u of kind %u", (unsigned)i, (unsigned)p->kind);
        if (p->set != SA1_SKIN_SET_AUTO && p->set >= SA1_SKIN_SETS)
            return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin pictures: source %u of set %u", (unsigned)i, (unsigned)p->set);
        if (p->kind == SA1_SKIN_PIC_SINGLE && p->number >= SA1_SKIN_TEX_NUMBERS)
            return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin pictures: source %u of number %u (0 to 255)", (unsigned)i, (unsigned)p->number);
        if (p->size > p->file_size || (p->size && !p->bytes))
            return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin pictures: source %u hands %u bytes of a file of %u", (unsigned)i, (unsigned)p->size,
                            (unsigned)p->file_size);
        if (!p->name || cstrlen(p->name, SA1_SKIN_NAME_MAX + 1u) > SA1_SKIN_NAME_MAX)
            return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin pictures: source %u has no name or one over %u bytes", (unsigned)i,
                            (unsigned)SA1_SKIN_NAME_MAX);
    }
    return SA1_OK;
}

/* ------------------------------------------------------------------------------------------------------------------------------ */
/* sources                                                                                                                         */
/* ------------------------------------------------------------------------------------------------------------------------------ */

static void src_refuse(pk_call *c, pk_src *s, uint32_t why, const char *text)
{
    char nm[104];
    s->fault = SA1_SKIN_FAULT_FILES;
    s->why = why;
    s->entries = 0;
    log_name(s->name, nm);
    sa1_log(c->ctx, SA1_LOG_WARN, "skin pictures: %s: refused: %s", nm, text);
}

/* an archive's index (PVMX) or entry table (PVM, PRS-packed allowed) */
static sa1_status src_open_archive(pk_call *c, pk_src *s)
{
    uint32_t k = sa1p_sniff(s->bytes, s->size);
    sa1p_error e;
    sa1_status st;
    char text[160];
    if (s->file_size > SA1_SKIN_PIC_ARCHIVE_MAX) {
        snprintf(text, sizeof text, "an archive of %llu bytes: up to %u are read", (unsigned long long)s->file_size, (unsigned)SA1_SKIN_PIC_ARCHIVE_MAX);
        src_refuse(c, s, SA1K_WHY_ARCHIVE, text);
        return SA1_OK;
    }
    if (c->make && s->size != s->file_size) {
        snprintf(text, sizeof text, "%u of %llu bytes handed at first use", (unsigned)s->size, (unsigned long long)s->file_size);
        src_refuse(c, s, SA1K_WHY_PARTIAL, text);
        return SA1_OK;
    }
    if (k == SA1P_KIND_PVMX) {
        s->fmt = SA1P_KIND_PVMX;
        s->px = (sa1p_pvmx_entry *)sa1_mem_array(c->ctx, SA1P_PVMX_ENTRIES_MAX, sizeof(sa1p_pvmx_entry));
        if (!s->px)
            return SA1_ERR_OUT_OF_MEMORY;
        st = sa1p_pvmx_parse(s->bytes, s->size, s->file_size, s->px, SA1P_PVMX_ENTRIES_MAX, &s->entries, &s->complete, &e);
        if (st != SA1_OK && st != SA1_ERR_NOT_FOUND) {
            src_refuse(c, s, SA1K_WHY_ARCHIVE, e.text);
            return SA1_OK;
        }
        return SA1_OK;
    }
    if (k == SA1P_KIND_GVM) {
        src_refuse(c, s, SA1K_WHY_KIND, "a GameCube archive: not read");
        return SA1_OK;
    }
    if (k != SA1P_KIND_PVM) {
        /* a PRS-packed PVM: no magic of its own */
        uint8_t *out = NULL;
        uint32_t olen = 0;
        size_t cap = SA1_MAX_UNPACKED_SIZE;
        if (s->size != s->file_size) {
            snprintf(text, sizeof text, "a PRS archive must be handed whole (%u of %llu bytes)", (unsigned)s->size, (unsigned long long)s->file_size);
            src_refuse(c, s, SA1K_WHY_ARCHIVE, text);
            return SA1_OK;
        }
        if (!c->make) {
            if (c->prs_left == 0) {
                src_refuse(c, s, SA1K_WHY_ARCHIVE, "over the check's 32 MiB of PRS output");
                return SA1_OK;
            }
            if (cap > c->prs_left)
                cap = (size_t)c->prs_left;
        }
        st = sa1_prs_decompress(c->ctx, s->bytes, s->size, cap, &out, &olen);
        if (st != SA1_OK) {
            snprintf(text, sizeof text, "not a PVM, PVMX or PRS-packed PVM (%s)", st == SA1_ERR_LIMIT ? "its PRS unpacks past the cap" : "unknown first bytes");
            src_refuse(c, s, SA1K_WHY_ARCHIVE, text);
            return SA1_OK;
        }
        if (!c->make)
            c->prs_left -= olen;
        s->owned = out;
        s->bytes = out;
        s->size = olen;
        s->file_size = olen;
        if (sa1p_sniff(out, olen) != SA1P_KIND_PVM) {
            src_refuse(c, s, SA1K_WHY_ARCHIVE, "a PRS that does not unpack to a PVM");
            return SA1_OK;
        }
    } else if (s->size != s->file_size) {
        snprintf(text, sizeof text, "a PVM must be handed whole (%u of %llu bytes)", (unsigned)s->size, (unsigned long long)s->file_size);
        src_refuse(c, s, SA1K_WHY_ARCHIVE, text);
        return SA1_OK;
    }
    s->fmt = SA1P_KIND_PVM;
    s->pv = (sa1_pvm_entry *)sa1_mem_array(c->ctx, SA1_MAX_TEXTURES, sizeof(sa1_pvm_entry));
    if (!s->pv)
        return SA1_ERR_OUT_OF_MEMORY;
    st = sa1_pvm_parse(s->bytes, s->size, s->pv, SA1_MAX_TEXTURES, &s->entries);
    if (st != SA1_OK) {
        snprintf(text, sizeof text, "a PVM LIB's reader refuses (%s)", sa1_status_string(st));
        src_refuse(c, s, SA1K_WHY_ARCHIVE, text);
        return SA1_OK;
    }
    s->complete = 1;
    return SA1_OK;
}

/* entry n of a source: its bytes (within what was handed), gbix and why it is not there */
typedef struct pk_ent {
    const uint8_t *b;
    uint32_t n, gbix, status, why, entry, pic;
    uint32_t known;          /* 0: lies past the bytes handed at the check */
} pk_ent;

static void src_entry(const pk_call *c, const pk_src *s, uint32_t number, pk_ent *o)
{
    memset(o, 0, sizeof *o);
    o->gbix = 0xFFFFFFFFu;
    o->pic = 0xFFFFu;
    o->entry = number;
    o->known = 1;
    if (s->fault) {
        o->status = SA1K_PIC_REFUSED;
        o->why = SA1K_WHY_ARCHIVE;
        return;
    }
    if (s->kind == SA1_SKIN_PIC_ARCHIVE) {
        o->pic = s->first;
        if (number >= s->entries) {
            if (!s->complete) {
                o->known = 0;       /* the index runs past the first bytes: known at first use */
                return;
            }
            o->status = SA1K_PIC_NO_ENTRY;
            o->why = SA1K_WHY_NO_ENTRY;
            return;
        }
        if (s->fmt == SA1P_KIND_PVMX) {
            const sa1p_pvmx_entry *e = &s->px[number];
            o->gbix = e->gbix;
            if (e->size > SA1P_FILE_MAX) {
                o->status = SA1K_PIC_REFUSED;
                o->why = SA1K_WHY_FILE_BIG;
                return;
            }
            if (e->offset > s->size || e->size > s->size - e->offset) {
                o->known = 0;
                if (e->offset < s->size) {
                    o->b = s->bytes + e->offset;
                    o->n = (uint32_t)(s->size - e->offset);
                }
                return;
            }
            o->b = s->bytes + e->offset;
            o->n = (uint32_t)e->size;
        } else {
            const sa1_pvm_entry *e = &s->pv[number];
            o->gbix = e->gbix;
            o->b = s->bytes + e->offset;
            o->n = e->length;
        }
        return;
    }
    {
        int32_t idx = s->num[number];
        const sa1_skin_pic_src *p;
        if (idx < 0) {
            o->status = SA1K_PIC_NO_ENTRY;
            o->why = SA1K_WHY_NO_ENTRY;
            return;
        }
        p = &c->fd->pics[idx];
        o->pic = (uint32_t)idx;
        o->gbix = p->gbix;
        o->entry = 0;
        if (p->file_size == 0) {
            o->status = SA1K_PIC_NO_ENTRY;
            o->why = SA1K_WHY_NOT_THERE;
            return;
        }
        if (p->file_size > SA1_SKIN_PIC_FILE_MAX) {
            o->status = SA1K_PIC_REFUSED;
            o->why = SA1K_WHY_FILE_BIG;
            return;
        }
        if (c->make && p->size != p->file_size) {
            o->status = SA1K_PIC_REFUSED;
            o->why = SA1K_WHY_PARTIAL;
            return;
        }
        o->b = p->bytes;
        o->n = p->size;
        o->known = 1;
    }
}

/* the stem of entry i's name (a group: its file's name; a PVM: its entry name; a PVMX: its name field) */
static uint32_t src_entry_stem(const pk_call *c, const pk_src *s, uint32_t i, char out[32])
{
    out[0] = 0;
    if (s->kind == SA1_SKIN_PIC_ARCHIVE) {
        if (i >= s->entries)
            return 0;
        if (s->fmt == SA1P_KIND_PVMX) {
            const sa1p_pvmx_entry *e = &s->px[i];
            if (!e->name_len)
                return 0;
            return stem_of((const char *)(s->bytes + e->name_at), e->name_len, out);
        }
        return stem_of(s->pv[i].name, cstrlen(s->pv[i].name, 32), out);
    }
    if (i < SA1_SKIN_TEX_NUMBERS && s->num[i] >= 0) {
        const char *nm = c->fd->pics[s->num[i]].name;
        return stem_of(nm, cstrlen(nm, SA1_SKIN_NAME_MAX), out);
    }
    return 0;
}

static uint32_t src_entry_gbix(const pk_call *c, const pk_src *s, uint32_t i)
{
    if (s->kind == SA1_SKIN_PIC_ARCHIVE) {
        if (i >= s->entries)
            return 0xFFFFFFFFu;
        return s->fmt == SA1P_KIND_PVMX ? s->px[i].gbix : s->pv[i].gbix;
    }
    return (i < SA1_SKIN_TEX_NUMBERS && s->num[i] >= 0) ? c->fd->pics[s->num[i]].gbix : 0xFFFFFFFFu;
}

static uint32_t src_count(const pk_src *s)
{
    return s->kind == SA1_SKIN_PIC_ARCHIVE ? s->entries : SA1_SKIN_TEX_NUMBERS;
}

static void src_score(pk_call *c, pk_src *s)
{
    uint32_t i, set, n = src_count(s);
    s->has_gbix = 0;
    for (i = 0; i < n; i++)
        if (src_entry_gbix(c, s, i) != 0xFFFFFFFFu)
            s->has_gbix = 1;
    s->by_names = !s->has_gbix;
    for (set = 0; set < SA1_SKIN_SETS; set++) {
        uint32_t sc = 0;
        for (i = 0; i < n; i++) {
            if (s->kind != SA1_SKIN_PIC_ARCHIVE && s->num[i] < 0)
                continue;
            if (s->has_gbix) {
                if (disc_find_gbix(c, set, src_entry_gbix(c, s, i)) >= 0)
                    sc++;
            } else {
                char st[32];
                if (src_entry_stem(c, s, i, st) && disc_has_name(c, set, st))
                    sc++;
            }
        }
        s->score[set] = sc;
    }
}

/* the source's own stem for the name rule (an archive: its file; a group: its folder) */
static void src_stem(const pk_src *s, char out[32])
{
    const char *nm = s->name;
    uint32_t len = cstrlen(nm, SA1_SKIN_NAME_MAX), i, a = 0, b = len, k = 0;
    if (s->kind == SA1_SKIN_PIC_ARCHIVE) {
        (void)stem_of(nm, len, out);
        return;
    }
    /* a group: the folder its first picture is in */
    for (i = 0; i < len; i++)
        if (nm[i] == '/' || nm[i] == '\\')
            b = i;
    for (i = 0; i < b; i++)
        if (nm[i] == '/' || nm[i] == '\\')
            a = i + 1u;
    if (b == len)
        b = 0;
    for (i = a; i < b && k < 31u; i++)
        out[k++] = lower(nm[i]);
    out[k] = 0;
}

static sa1_status sources_build(pk_call *c)
{
    const sa1_skin_file_desc *fd = c->fd;
    uint32_t i, archives = 0, singles = 0, skipped_a = 0, skipped_s = 0;
    uint64_t total = 0;
    int warned_total = 0;
    c->src = (pk_src *)sa1_mem_array(c->ctx, fd->num_pics ? fd->num_pics : 1u, sizeof(pk_src));
    if (!c->src)
        return SA1_ERR_OUT_OF_MEMORY;
    c->nsrc = 0;
    for (i = 0; i < fd->num_pics; i++) {
        const sa1_skin_pic_src *p = &fd->pics[i];
        pk_src *s = NULL;
        uint32_t k;
        int over_total;
        total += p->file_size;
        over_total = total > SA1_SKIN_PIC_TOTAL_MAX;
        if (p->kind == SA1_SKIN_PIC_SINGLE) {
            for (k = 0; k < c->nsrc; k++)
                if (c->src[k].kind == SA1_SKIN_PIC_SINGLE && c->src[k].group == p->group)
                    break;
            if (k < c->nsrc) {
                s = &c->src[k];
            } else {
                s = &c->src[c->nsrc++];
                memset(s, 0, sizeof *s);
                s->kind = SA1_SKIN_PIC_SINGLE;
                s->first = i;
                s->group = p->group;
                s->set = p->set;
                s->name = p->name;
                s->colour = 0xFFFFu;
                s->serves = PK_NONE;
                s->cand = PK_NONE;
                s->how = SA1K_HOW_NONE;
                s->complete = 1;
                memset(s->num, 0xFF, sizeof s->num);
            }
            if (++singles > PK_SINGLES_MAX) {
                skipped_s++;
                continue;
            }
            if (over_total) {
                if (!warned_total++)
                    sa1_log(c->ctx, SA1_LOG_WARN, "skin pictures: over the 64 MiB of picture bytes a skin hands over: the sources from %u on are not read",
                            (unsigned)i);
                continue;
            }
            if (s->num[p->number] < 0) {
                s->num[p->number] = (int16_t)i;
                s->entries++;
            } else {
                char nm[104];
                log_name(p->name, nm);
                sa1_log(c->ctx, SA1_LOG_INFO, "skin pictures: %s: a second picture for number %u in its group: the first is used", nm,
                        (unsigned)p->number);
            }
            continue;
        }
        s = &c->src[c->nsrc++];
        memset(s, 0, sizeof *s);
        s->kind = SA1_SKIN_PIC_ARCHIVE;
        s->first = i;
        s->set = p->set;
        s->name = p->name;
        s->bytes = p->bytes;
        s->size = p->size;
        s->file_size = p->file_size;
        s->colour = 0xFFFFu;
        s->serves = PK_NONE;
        s->cand = PK_NONE;
        s->how = SA1K_HOW_NONE;
        if (++archives > PK_ARCHIVES_MAX) {
            skipped_a++;
            s->refused = 1;
            src_refuse(c, s, SA1K_WHY_ARCHIVE, "more than 32 archives: not read");
            continue;
        }
        if (over_total) {
            s->refused = 1;
            src_refuse(c, s, SA1K_WHY_TOTAL, "over the 64 MiB of picture bytes a skin hands over");
            continue;
        }
        {
            sa1_status st = src_open_archive(c, s);
            if (st != SA1_OK)
                return st;
        }
    }
    if (skipped_a || skipped_s)
        sa1_log(c->ctx, SA1_LOG_WARN, "skin pictures: %u archives and %u single pictures past the caps (32, 512) are not read", (unsigned)skipped_a,
                (unsigned)skipped_s);
    for (i = 0; i < c->nsrc; i++)
        if (!c->src[i].fault)
            src_score(c, &c->src[i]);
    return SA1_OK;
}

static void sources_free(pk_call *c)
{
    uint32_t i;
    if (!c->src)
        return;
    for (i = 0; i < c->nsrc; i++) {
        sa1_mem_free(c->ctx, c->src[i].owned);
        sa1_mem_free(c->ctx, c->src[i].px);
        sa1_mem_free(c->ctx, c->src[i].pv);
    }
    sa1_mem_free(c->ctx, c->src);
    c->src = NULL;
}

/* ------------------------------------------------------------------------------------------------------------------------------ */
/* which source serves a set                                                                                                       */
/* ------------------------------------------------------------------------------------------------------------------------------ */

static int is_candidate(const pk_src *s, uint32_t set)
{
    uint32_t other = set == SA1_SKIN_SET_BASE ? SA1_SKIN_SET_SUPER : SA1_SKIN_SET_BASE;
    uint32_t n = s->entries;
    if (s->fault || s->set != SA1_SKIN_SET_AUTO || n == 0)
        return 0;
    return 2u * s->score[set] >= n && s->score[set] > s->score[other] && s->score[set] > 0;
}

/* the longest common prefix of two names (case-insensitive, the folder left out) that ends at a word separator */
static uint32_t style_prefix(const char *a, const char *b)
{
    uint32_t la = cstrlen(a, SA1_SKIN_NAME_MAX), lb = cstrlen(b, SA1_SKIN_NAME_MAX), i, sa = 0, sb = 0, cut = 0;
    for (i = 0; i < la; i++)
        if (a[i] == '/' || a[i] == '\\')
            sa = i + 1u;
    for (i = 0; i < lb; i++)
        if (b[i] == '/' || b[i] == '\\')
            sb = i + 1u;
    for (i = 0; sa + i < la && sb + i < lb; i++) {
        char x = lower(a[sa + i]), y = lower(b[sb + i]);
        if (x != y)
            break;
        if (x == '_' || x == '-' || x == '.' || x == ' ')
            cut = i + 1u;
    }
    return cut;
}

/* mean R, G, B of a picture in 1/256 of a level */
static void mean_rgb(const uint8_t *rgba, uint32_t w, uint32_t h, uint32_t out[3])
{
    uint64_t s[3] = { 0, 0, 0 }, n = (uint64_t)w * h, i;
    uint32_t c;
    for (i = 0; i < n; i++)
        for (c = 0; c < 3; c++)
            s[c] += rgba[4u * i + c];
    for (c = 0; c < 3; c++)
        out[c] = n ? (uint32_t)((s[c] * 256u + n / 2u) / n) : 0u;
}

/* the colour distance x 10 of a candidate to set's disc archive (tex 2.7's measure); 0xFFFF: no comparable entry */
static uint32_t colour_of(pk_call *c, pk_src *s, uint32_t set)
{
    uint64_t sum = 0, k = 0;
    uint32_t i;
    const pk_disc *d = &c->disc[set];
    if (!d->ar)
        return 0xFFFFu;
    for (i = 0; i < s->entries; i++) {
        int32_t t = disc_find_gbix(c, set, src_entry_gbix(c, s, i));
        pk_ent en;
        sa1p_image im;
        sa1p_error e;
        uint32_t a[3], b[3], ch;
        const sa1_texture *dt;
        if (t < 0)
            continue;
        dt = &d->ar->tex[t];
        if (!dt->rgba || dt->width == 0 || dt->height == 0)
            continue;
        src_entry(c, s, i, &en);
        if (en.status != SA1K_PIC_OK || !en.known || !en.b)
            continue;
        if (sa1p_decode(c->mh, en.b, en.n, &c->budget, &im, &e) != SA1_OK)
            continue;
        mean_rgb(im.rgba, im.w, im.h, a);
        sa1p_image_free(c->mh, &im);
        mean_rgb(dt->rgba, dt->width, dt->height, b);
        for (ch = 0; ch < 3; ch++)
            sum += a[ch] > b[ch] ? a[ch] - b[ch] : b[ch] - a[ch];
        k++;
    }
    if (k == 0)
        return 0xFFFFu;
    {
        uint64_t den = 3u * 256u * k, v = (sum * 10u + den / 2u) / den;
        return v > 0xFFFEu ? 0xFFFEu : (uint32_t)v;
    }
}

static void tell_set(pk_call *c, uint32_t set)
{
    uint32_t i, ncand = 0, named = 0, first_cand = 0, best_pref = 0;
    int32_t serve = -1;
    char nm[104], nm2[104];
    /* (1) named */
    for (i = 0; i < c->nsrc; i++) {
        pk_src *s = &c->src[i];
        if (s->fault || s->set != set)
            continue;
        if (!named++) {
            char st[32];
            serve = (int32_t)i;
            src_stem(s, st);
            s->how = (name_eq(st, k_base_sets[set]) || (s->kind == SA1_SKIN_PIC_SINGLE && name_eq(st, "textures")) || set == SA1_SKIN_SET_HUD)
                         ? SA1K_HOW_NAMED : SA1K_HOW_CHOSEN;
            s->serves = set;
        } else {
            s->how = SA1K_HOW_CANDIDATE;
            log_name(c->src[serve].name, nm);
            log_name(s->name, nm2);
            sa1_log(c->ctx, SA1_LOG_INFO, "skin pictures: %s and %s are both named for set %u: the first serves", nm, nm2, (unsigned)set);
        }
    }
    if (set == SA1_SKIN_SET_HUD) {
        c->serve[set] = serve;
        return;
    }
    /* (2) by measure */
    for (i = 0; i < c->nsrc; i++)
        if (is_candidate(&c->src[i], set)) {
            if (!ncand++)
                first_cand = i;
            c->src[i].how = SA1K_HOW_CANDIDATE;
            c->src[i].cand = set;
        }
    if (serve < 0 && ncand == 1) {
        serve = (int32_t)first_cand;
        c->src[first_cand].how = SA1K_HOW_MEASURE;
    } else if (serve < 0 && ncand >= 2) {
        serve = (int32_t)first_cand;     /* until the pick (the check: provisional) */
        if (c->make && (set == SA1_SKIN_SET_BASE || c->super_own)) {
            uint32_t best = 0xFFFFu;
            int32_t pick = -1;
            const char *base_name = (set == SA1_SKIN_SET_SUPER && c->serve[SA1_SKIN_SET_BASE] >= 0) ? c->src[c->serve[SA1_SKIN_SET_BASE]].name : NULL;
            if (base_name)
                for (i = 0; i < c->nsrc; i++)
                    if (is_candidate(&c->src[i], set)) {
                        uint32_t p = style_prefix(base_name, c->src[i].name);
                        if (p > best_pref)
                            best_pref = p;
                    }
            for (i = 0; i < c->nsrc; i++) {
                pk_src *s = &c->src[i];
                uint32_t col;
                if (!is_candidate(s, set) || (base_name && best_pref && style_prefix(base_name, s->name) != best_pref))
                    continue;
                col = colour_of(c, s, set);
                s->colour = col;
                if (col < best) {
                    best = col;
                    pick = (int32_t)i;
                }
            }
            if (pick >= 0) {
                serve = pick;
                c->src[pick].how = SA1K_HOW_COLOUR;
            } else {
                c->src[first_cand].how = SA1K_HOW_MEASURE;
                log_name(c->src[first_cand].name, nm);
                sa1_log(c->ctx, SA1_LOG_INFO, "skin pictures: set %u: %u candidates and none comparable with the disc's own pictures: %s, the first "
                        "by name, serves", (unsigned)set, (unsigned)ncand, nm);
            }
        }
    }
    if (serve >= 0)
        c->src[serve].serves = set;
    c->serve[set] = serve;
}

/* the lives icon: a source named HUD, else the first entry with the base's lives icon's global index */
static void tell_hud(pk_call *c)
{
    uint32_t i, e;
    c->hud_src = -1;
    c->hud_entry = 0;
    if (c->serve[SA1_SKIN_SET_HUD] >= 0) {
        pk_src *s = &c->src[c->serve[SA1_SKIN_SET_HUD]];
        c->hud_src = c->serve[SA1_SKIN_SET_HUD];
        if (s->kind == SA1_SKIN_PIC_SINGLE) {
            for (e = 0; e < SA1_SKIN_TEX_NUMBERS && s->num[e] < 0; e++)
                ;
            c->hud_entry = e < SA1_SKIN_TEX_NUMBERS ? e : 0u;
            return;
        }
        for (e = 0; e < s->entries; e++)
            if (c->lives_gbix != 0xFFFFFFFFu && src_entry_gbix(c, s, e) == c->lives_gbix) {
                c->hud_entry = e;
                return;
            }
        c->hud_entry = c->lives_index;
        return;
    }
    if (c->lives_gbix == 0xFFFFFFFFu)
        return;
    for (i = 0; i < c->nsrc; i++) {
        pk_src *s = &c->src[i];
        uint32_t n = src_count(s);
        if (s->fault)
            continue;
        for (e = 0; e < n; e++)
            if (src_entry_gbix(c, s, e) == c->lives_gbix) {
                c->hud_src = (int32_t)i;
                c->hud_entry = e;
                if (s->serves == PK_NONE)
                    s->serves = SA1_SKIN_SET_HUD;
                return;
            }
    }
}

/* ------------------------------------------------------------------------------------------------------------------------------ */
/* positions                                                                                                                       */
/* ------------------------------------------------------------------------------------------------------------------------------ */


/* the held size of a w x h picture: halved (both sides together) until both fit, then each side to its power of two */
static void held_size(uint32_t w, uint32_t h, uint32_t max, uint32_t *ow, uint32_t *oh, uint32_t *halv, uint32_t *res)
{
    uint32_t k = 0;
    while (w > max || h > max) {
        w = w > 1u ? (w + 1u) / 2u : 1u;
        h = h > 1u ? (h + 1u) / 2u : 1u;
        k++;
    }
    *halv = k;
    *res = (sa1p_next_pow2(w) != w || sa1p_next_pow2(h) != h);
    *ow = sa1p_next_pow2(w);
    *oh = sa1p_next_pow2(h);
}

static void pos_header(pk_call *c, pk_pos *p, const pk_ent *en)
{
    sa1p_head hd;
    sa1p_error e;
    sa1_status st;
    uint32_t halv, res;
    if (!en->known || !en->b) {
        p->status = SA1K_PIC_OK;    /* known at first use */
        return;
    }
    st = sa1p_header(en->b, en->n, &hd, &e);
    if (st == SA1_ERR_NOT_FOUND) {
        if (c->make || en->n >= SA1P_FILE_MAX) {
            p->status = SA1K_PIC_REFUSED;
            p->why = SA1K_WHY_NOT_PICTURE;
        }
        return;
    }
    if (st != SA1_OK) {
        p->status = SA1K_PIC_REFUSED;
        p->why = e.why;
        snprintf(p->text, sizeof p->text, "%s", e.text);
        if (!c->make) {
            char nm[104];
            log_name(c->fd->pics[en->pic < c->fd->num_pics ? en->pic : 0].name, nm);
            sa1_log(c->ctx, SA1_LOG_WARN, "skin pictures: %s entry %u: refused: %s", nm, (unsigned)en->entry, e.text);
        }
        return;
    }
    p->format = hd.kind;
    p->src_w = hd.w;
    p->src_h = hd.h;
    p->pf = hd.pvr_pf;
    p->df = hd.pvr_df;
    held_size(hd.w, hd.h, c->fd->pic_max ? c->fd->pic_max : 1024u, &p->w, &p->h, &halv, &res);
    p->halv = halv;
    p->res = res;
}

static void bit_set(uint8_t m[32], uint32_t n)
{
    m[n >> 3] = (uint8_t)(m[n >> 3] | (1u << (n & 7u)));
}

static int bit_on(const uint8_t m[32], uint32_t n)
{
    return (m[n >> 3] >> (n & 7u)) & 1u;
}

static void add_pos(pk_call *c, uint32_t set, uint32_t number, int32_t srci, uint32_t entry, uint32_t *n5)
{
    pk_pos *p;
    pk_ent en;
    if (c->npos >= SA1_SKIN_TEX_MAX) {
        (*n5)++;
        return;
    }
    p = &c->pos[c->npos++];
    memset(p, 0, sizeof *p);
    p->set = set;
    p->number = number;
    p->src = srci >= 0 ? (uint32_t)srci : 0xFFFFu;
    p->entry = entry;
    p->gbix = 0xFFFFFFFFu;
    p->pf = p->df = 0xFFFFFFFFu;
    p->fill = 0xFF;
    if (srci < 0) {
        p->status = SA1K_PIC_NO_SOURCE;
        p->why = SA1K_WHY_NO_SOURCE;
        return;
    }
    src_entry(c, &c->src[srci], entry, &en);
    p->gbix = en.gbix;
    if (en.pic != 0xFFFFu)
        p->src = en.pic;
    if (en.status != SA1K_PIC_OK) {
        p->status = en.status;
        p->why = en.why;
        return;
    }
    pos_header(c, p, &en);
}

static void positions(pk_call *c)
{
    uint32_t n, n5 = 0;
    uint8_t base_used[32];
    memcpy(base_used, c->used[SA1_SKIN_SET_BASE], 32);
    if (!c->super_own) {
        /* SUPER drawn without a source of its own: its numbers are BASE's positions */
        for (n = 0; n < SA1_SKIN_TEX_NUMBERS; n++)
            if (bit_on(c->used[SA1_SKIN_SET_SUPER], n))
                bit_set(base_used, n);
    }
    c->npos = 0;
    for (n = 0; n < SA1_SKIN_TEX_NUMBERS; n++)
        if (bit_on(base_used, n))
            add_pos(c, SA1_SKIN_SET_BASE, n, c->serve[SA1_SKIN_SET_BASE], n, &n5);
    if (c->super_own)
        for (n = 0; n < SA1_SKIN_TEX_NUMBERS; n++)
            if (bit_on(c->used[SA1_SKIN_SET_SUPER], n))
                add_pos(c, SA1_SKIN_SET_SUPER, n, c->serve[SA1_SKIN_SET_SUPER], n, &n5);
    if (c->hud_src >= 0)
        add_pos(c, SA1_SKIN_SET_HUD, 0, c->hud_src, c->hud_entry, &n5);
    if (n5)
        sa1_log(c->ctx, SA1_LOG_WARN, "skin pictures: more than %u pictures used: %u numbers are drawn untextured", (unsigned)SA1_SKIN_TEX_MAX,
                (unsigned)n5);
}

static uint16_t u16c(uint32_t v)
{
    return (uint16_t)(v > 0xFFFFu ? 0xFFFFu : v);
}

static void report_rows(pk_call *c, sa1_skin_report *rep)
{
    uint32_t i;
    rep->num_pics = c->npos;
    for (i = 0; i < c->npos; i++) {
        const pk_pos *p = &c->pos[i];
        sa1_skin_pic_info *o = &rep->pic[i];
        memset(o, 0, sizeof *o);
        o->set = (uint8_t)p->set;
        o->status = (uint8_t)p->status;
        o->fill = (uint8_t)p->fill;
        o->format = (uint8_t)p->format;
        o->number = (uint16_t)p->number;
        o->source = u16c(p->src);
        o->entry = u16c(p->entry);
        o->src_w = u16c(p->src_w);
        o->src_h = u16c(p->src_h);
        o->w = u16c(p->w);
        o->h = u16c(p->h);
        o->why = (uint8_t)p->why;
        o->alpha = (uint8_t)p->alpha;
        o->reduced = (uint8_t)p->halv;
        o->resampled = (uint8_t)p->res;
    }
    rep->num_srcs = c->nsrc;
    for (i = 0; i < c->nsrc && i < SA1_SKIN_SRC_INFO_MAX; i++) {
        const pk_src *s = &c->src[i];
        sa1_skin_src_info *o = &rep->src[i];
        uint32_t k;
        memset(o, 0, sizeof *o);
        o->source = u16c(s->first);
        o->kind = (uint8_t)s->kind;
        o->set = (uint8_t)(s->serves != PK_NONE ? s->serves : s->cand != PK_NONE ? s->cand : 0xFFu);
        o->how = (uint8_t)(s->fault ? SA1K_HOW_NONE : s->how);
        o->fault = (uint8_t)s->fault;
        o->entries = u16c(s->entries);
        for (k = 0; k < SA1_SKIN_SETS; k++)
            o->score[k] = u16c(s->score[k]);
        o->by_names = (uint8_t)s->by_names;
        o->colour = (uint16_t)s->colour;
    }
}

static sa1_status call_init(pk_call *c, sa1_context *ctx, int32_t base_kind, const sa1_skin_file_desc *fd, const sa1k_pics_need *need, int make)
{
    uint32_t s;
    sa1_status st;
    memset(c, 0, sizeof *c);
    c->ctx = ctx;
    c->mh = &ctx->host;
    c->fd = fd;
    c->base_kind = base_kind;
    c->make = make;
    c->budget = SA1_SKIN_PIC_BUDGET;
    c->prs_left = SA1_SKIN_CHECK_PRS_MAX;
    for (s = 0; s < SA1_SKIN_SETS; s++)
        c->serve[s] = -1;
    c->hud_src = -1;
    st = sa1k_pics_validate(ctx, fd);
    if (st != SA1_OK)
        return st;
    if (base_kind != SA1_CHAR_SONIC)
        return sa1_fail(ctx, SA1_ERR_UNSUPPORTED, "skin pictures: base kind %d: only Sonic (0) wears a skin in this version", (int)base_kind);
    if (!ctx->chars[base_kind].loaded)
        return sa1_fail(ctx, SA1_ERR_NOT_LOADED, "skin pictures: Sonic is not loaded");
    if (need)
        memcpy(c->used, need->used, sizeof c->used);
    if (!(need && need->super_drawn))
        memset(c->used[SA1_SKIN_SET_SUPER], 0, 32);
    st = disc_init(c);
    if (st != SA1_OK)
        return st;
    st = sources_build(c);
    if (st != SA1_OK)
        return st;
    tell_set(c, SA1_SKIN_SET_HUD);
    tell_set(c, SA1_SKIN_SET_BASE);
    c->super_own = 0;
    {
        /* SUPER has a source of its own when one is named or measured (decoded only when drawn) */
        uint32_t i, has = 0;
        for (i = 0; i < c->nsrc && !has; i++)
            if ((!c->src[i].fault && c->src[i].set == SA1_SKIN_SET_SUPER) || is_candidate(&c->src[i], SA1_SKIN_SET_SUPER))
                has = 1;
        c->super_own = has && need && need->super_drawn;
    }
    tell_set(c, SA1_SKIN_SET_SUPER);
    if ((fd->struct_size >= offsetof(sa1_skin_file_desc, life_icon) + sizeof fd->life_icon && fd->life_icon) || (c->used[SA1_SKIN_SET_HUD][0] & 1u))
        tell_hud(c);
    positions(c);
    return SA1_OK;
}

static void call_free(pk_call *c)
{
    sources_free(c);
    disc_free(c);
}

sa1_status sa1k_pics_check(sa1_context *ctx, int32_t base_kind, const sa1_skin_file_desc *fd, const sa1k_pics_need *need, sa1_skin_report *rep)
{
    pk_call *c;
    sa1_status st;
    if (!ctx || !rep)
        return SA1_ERR_INVALID_ARGUMENT;
    c = (pk_call *)sa1_mem_alloc(ctx, sizeof *c);
    if (!c)
        return SA1_ERR_OUT_OF_MEMORY;
    st = call_init(c, ctx, base_kind, fd, need, 0);
    if (st == SA1_OK) {
        uint32_t i;
        for (i = 0; i < c->npos; i++)
            if (c->pos[i].status != SA1K_PIC_OK)
                c->pos[i].fill = fd->missing;
        report_rows(c, rep);
        rep->pics_bytes_held = 0;
        rep->pics_ms = 0;
    }
    call_free(c);
    sa1_mem_free(ctx, c);
    return st;
}

/* ------------------------------------------------------------------------------------------------------------------------------ */
/* the decode (sa1k_pics_make)                                                                                                     */
/* ------------------------------------------------------------------------------------------------------------------------------ */

/* the base's own disc picture for a missing (set, number) (H4): by the entry's global index, else the same number */
static const sa1_texture *base_fill(const pk_call *c, const pk_pos *p)
{
    const pk_disc *d = &c->disc[p->set];
    int32_t t;
    if (!d->ar)
        return NULL;
    if (p->set == SA1_SKIN_SET_HUD) {
        return d->ar->num_textures > c->lives_index && d->ar->tex[c->lives_index].rgba ? &d->ar->tex[c->lives_index] : NULL;
    }
    t = disc_find_gbix(c, p->set, p->gbix);
    if (t < 0 && p->number < d->ar->num_textures)
        t = (int32_t)p->number;
    if (t < 0 || !d->ar->tex[t].rgba || d->ar->tex[t].width == 0)
        return NULL;
    return &d->ar->tex[t];
}

static sa1_status pos_fill(pk_call *c, pk_pos *p, sa1_texture *t, uint32_t *held)
{
    uint32_t kind = c->fd->missing;
    const sa1_texture *bt = kind == SA1_SKIN_MISSING_BASE ? base_fill(c, p) : NULL;
    size_t bytes;
    if (kind == SA1_SKIN_MISSING_BASE && (!bt || *held + (uint64_t)bt->width * bt->height * 4u > SA1_SKIN_PIC_HELD_MAX))
        kind = SA1_SKIN_MISSING_CHECKER;
    if (kind == SA1_SKIN_MISSING_BASE) {
        t->width = bt->width;
        t->height = bt->height;
    } else if (kind == SA1_SKIN_MISSING_WHITE) {
        t->width = t->height = 8u;
    } else {
        t->width = t->height = SA1P_CHECKER_SIDE;
    }
    bytes = (size_t)t->width * t->height * 4u;
    t->rgba = (uint8_t *)sa1_mem_alloc(c->ctx, bytes);
    if (!t->rgba)
        return SA1_ERR_OUT_OF_MEMORY;
    if (kind == SA1_SKIN_MISSING_BASE)
        memcpy(t->rgba, bt->rgba, bytes);
    else if (kind == SA1_SKIN_MISSING_WHITE)
        sa1p_white(t->rgba);
    else
        sa1p_checker(t->rgba);
    *held += (uint32_t)bytes;
    p->fill = kind;
    p->w = t->width;
    p->h = t->height;
    snprintf(t->name, sizeof t->name, "s%un%u_%s", (unsigned)p->set, (unsigned)p->number,
             kind == SA1_SKIN_MISSING_BASE ? "sonic" : kind == SA1_SKIN_MISSING_WHITE ? "white" : "missing");
    return SA1_OK;
}

static void log_missing(pk_call *c, const pk_pos *p, const char *detail)
{
    char nm[104];
    static const char *const sets[SA1_SKIN_SETS] = { "Sonic's", "Super Sonic's", "the lives icon's" };
    if (p->src != 0xFFFFu && p->src < c->fd->num_pics)
        log_name(c->fd->pics[p->src].name, nm);
    else
        snprintf(nm, sizeof nm, "(no source)");
    sa1_log(c->ctx, p->status == SA1K_PIC_REFUSED ? SA1_LOG_WARN : SA1_LOG_INFO, "skin pictures: %s picture %u is missing (%s%s%s; from %s entry %u): %s",
            sets[p->set], (unsigned)p->number, sa1k_pics_why(p->why), detail ? ": " : "", detail ? detail : "", nm, (unsigned)p->entry,
            c->fd->missing == SA1_SKIN_MISSING_WHITE ? "white" : c->fd->missing == SA1_SKIN_MISSING_BASE ? "Sonic's own" : "checkerboard");
}

sa1_status sa1k_pics_make(sa1_context *ctx, int32_t base_kind, const sa1_skin_file_desc *fd, const sa1k_pics_need *need, sa1_skin_report *rep,
                          sa1k_pics **out)
{
    pk_call *c;
    sa1k_pics *p = NULL;
    sa1_status st;
    double t0 = sa1_now_ms();
    uint32_t i, held = 0, max_side;
    if (out)
        *out = NULL;
    if (!ctx || !out || !rep)
        return SA1_ERR_INVALID_ARGUMENT;
    c = (pk_call *)sa1_mem_alloc(ctx, sizeof *c);
    if (!c)
        return SA1_ERR_OUT_OF_MEMORY;
    st = call_init(c, ctx, base_kind, fd, need, 1);
    if (st != SA1_OK)
        goto done;
    max_side = fd->pic_max ? fd->pic_max : 1024u;
    p = (sa1k_pics *)sa1_mem_alloc(ctx, sizeof *p);
    if (!p) {
        st = SA1_ERR_OUT_OF_MEMORY;
        goto done;
    }
    memset(p->pos, 0xFF, sizeof p->pos);
    p->super_uses_base = !c->super_own;
    snprintf(p->archive.name, sizeof p->archive.name, "SKINFILE");
    p->archive.tex = (sa1_texture *)sa1_mem_array(ctx, c->npos ? c->npos : 1u, sizeof(sa1_texture));
    if (!p->archive.tex) {
        st = SA1_ERR_OUT_OF_MEMORY;
        goto done;
    }
    p->archive.num_textures = c->npos;
    for (i = 0; i < c->npos; i++) {
        pk_pos *q = &c->pos[i];
        sa1_texture *t = &p->archive.tex[i];
        char detail[112];
        detail[0] = 0;
        t->gbix = q->gbix;
        t->pixel_format = (uint8_t)(q->format == SA1P_KIND_PVR ? q->pf : 0xFFu);
        t->data_format = (uint8_t)(q->format == SA1P_KIND_PVR ? q->df : 0xFFu);
        p->pos[q->set][q->number] = (int16_t)i;
        if (q->status == SA1K_PIC_OK) {
            pk_ent en;
            sa1p_image im;
            sa1p_error e;
            sa1_status ds;
            src_entry(c, &c->src[c->serve[q->set] >= 0 && q->set != SA1_SKIN_SET_HUD ? (uint32_t)c->serve[q->set] : (uint32_t)c->hud_src],
                      q->entry, &en);
            if (en.status != SA1K_PIC_OK || !en.b) {
                q->status = en.status != SA1K_PIC_OK ? en.status : SA1K_PIC_REFUSED;
                q->why = en.status != SA1K_PIC_OK ? en.why : SA1K_WHY_NOT_PICTURE;
            } else {
                memset(&e, 0, sizeof e);
                ds = sa1p_decode(c->mh, en.b, en.n, &c->budget, &im, &e);
                if (ds == SA1_OK) {
                    q->format = sa1p_sniff(en.b, en.n);
                    q->src_w = im.w;
                    q->src_h = im.h;
                    ds = sa1p_reduce(c->mh, &im, max_side, NULL);
                    if (ds == SA1_OK)
                        ds = sa1p_pow2(c->mh, &im, NULL);
                    if (ds != SA1_OK) {
                        sa1p_image_free(c->mh, &im);
                        e.why = SA1K_WHY_MEMORY;
                        snprintf(e.text, sizeof e.text, "out of memory");
                    }
                }
                if (ds == SA1_OK && (uint64_t)held + (uint64_t)im.w * im.h * 4u > SA1_SKIN_PIC_HELD_MAX) {
                    sa1p_image_free(c->mh, &im);
                    q->status = SA1K_PIC_OVER;
                    q->why = SA1K_WHY_HELD;
                } else if (ds == SA1_OK) {
                    uint32_t halv = 0, res = 0;
                    held_size(q->src_w, q->src_h, max_side, &q->w, &q->h, &halv, &res);
                    q->w = im.w;
                    q->h = im.h;
                    rep->pic[i].reduced = (uint8_t)halv;
                    rep->pic[i].resampled = (uint8_t)res;
                    t->width = im.w;
                    t->height = im.h;
                    /* the pixels were allocated from ctx->host (sa1_host_mem_alloc): sa1k_pics_free gives them back through sa1_mem_free */
                    t->rgba = im.rgba;
                    held += im.w * im.h * 4u;
                    snprintf(t->name, sizeof t->name, "s%un%u", (unsigned)q->set, (unsigned)q->number);
                } else {
                    q->status = e.why == SA1K_WHY_BUDGET ? SA1K_PIC_OVER : SA1K_PIC_REFUSED;
                    q->why = e.why;
                    snprintf(detail, sizeof detail, "%s", e.text);
                }
            }
        }
        if (q->status != SA1K_PIC_OK) {
            log_missing(c, q, detail[0] ? detail : NULL);
            st = pos_fill(c, q, t, &held);
            if (st != SA1_OK)
                goto done;
        }
        p->alpha[i] = (uint8_t)sa1_texture_alpha_kind(t->rgba, t->width, t->height);
    }
    p->held = held;
    {
        /* the reduced / resampled bytes were written above; keep them through report_rows */
        uint8_t red[SA1_SKIN_TEX_MAX], rs[SA1_SKIN_TEX_MAX];
        for (i = 0; i < c->npos; i++) {
            red[i] = rep->pic[i].reduced;
            rs[i] = rep->pic[i].resampled;
        }
        report_rows(c, rep);
        for (i = 0; i < c->npos; i++) {
            rep->pic[i].reduced = red[i];
            rep->pic[i].resampled = rs[i];
            rep->pic[i].alpha = p->alpha[i];
        }
    }
    rep->pics_bytes_held = held;
    {
        double ms = sa1_now_ms() - t0;
        rep->pics_ms = ms < 0.0 ? 0u : (uint32_t)(ms + 0.5);
    }
    *out = p;
    p = NULL;
done:
    if (p)
        sa1k_pics_free(ctx, p);
    call_free(c);
    sa1_mem_free(ctx, c);
    return st;
}

#endif /* SA1_API_SKIN_FILE */
