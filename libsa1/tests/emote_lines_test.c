/*
 * emote_lines_test.c - the cutscenes' lines (G-SA1 1.0.0-beta2, lane b2-ev2-lib; include/libsa1.h "cutscene lines",
 * SA1_API_EMOTE_LINES; src/sa1_emote_lines.c and its generated catalogue src/sa1_emote_lines_table.c; sadc
 * docs/research/emotes_ev.md 16.3 and 16.6 H1-H4 with its reviews RX.6 and RY.7).
 *
 *   emote_lines_test [--only NAME[,NAME]] [--list] GDI     (GDI: or $SA1_TEST_GDI)
 *
 * Built and run by tests/build_emote_lines.py (a snapshot of build/<target>/libsa1.a, LIB's headers and src/sa1_emote_lines.c
 * for its declarations). THE GAME'S TEXT STAYS IN MEMORY: this test prints, writes and keeps no line and no byte of a line, only
 * counts, numbers and hashes; the lines it reads from the owner's disc are freed before it returns.
 *
 *   H0 catalogue   the generated catalogue alone (no disc): 177 cutscenes ascending, their numbers against src/sa1_emote_events.c's
 *                  file rows, every kind's entries against the animations' catalogue entry for entry, the lines beside them
 *                  inside their cutscene's count
 *   H1 lines       every cutscene with lines loads from the GDI: the count is the catalogue's, every line valid UTF-8 with no
 *                  byte below 0x20 but "\n", the SHA-1 of each cutscene's four languages (made here from sa1_emote_line's
 *                  answers) the catalogue's, the dropped bytes over the disc exactly 4 (two French, two German), the row breaks
 *                  per language as the research counted them (one at most a line); the catalogue's cutscenes without lines:
 *                  SA1_ERR_NOT_FOUND
 *   H2 refusals    one byte of a cutscene file changed through the file callback: SA1_ERR_BAD_HASH (kept; nothing logged,
 *                  sa1_last_error as it was); an unreadable file: SA1_ERR_IO, not kept; an image changed in memory (a line
 *                  pointer outside it, a language's array outside it, a line without its layout byte, one letter changed):
 *                  SA1_ERR_BAD_FORMAT; language 0 and 5, a line past the count, a NULL buffer: SA1_ERR_INVALID_ARGUMENT; a
 *                  buffer too small: SA1_ERR_LIMIT with the length; no disc: SA1_ERR_NOT_LOADED; no such cutscene:
 *                  SA1_ERR_NOT_FOUND
 *   H3 threads     two threads loading every cutscene at once (one forwards, one backwards): no failure, one copy each; the
 *                  same cutscene from four threads at once: one copy; sa1_unload_disc frees the cache (every block back)
 *   H4 beside      sa1_emote_line_of for every kind and entry, home and every cutscene of its list: a line below that
 *                  cutscene's count, or -1 with SA1_LINE_NONE exactly when it has no lines; the five kinds of 16.3.3 per
 *                  character against the counts MEASURED by the research (the difference explained below); the owner's
 *                  example EV0003 #2: line 0, SA1_LINE_NEXT; refusals
 *
 * THE NUMBERS OF H4 (emotes_ev.md 16.3.3, MEASURED by plan100b/plan-anim-b/tools/ev_lines2.py on 2026-11-08 over 396 entries:
 * as it starts 122, next 170, before it 8, first line 51, none 45). The catalogue has 390: Knuckles lost six (r1-fix-ev: his
 * EV016A / EV016B animations are his wheel's extras k_item_c0..2 / k_item_fg0..2 key for key), whose lines were 4 "as it starts"
 * and 2 "next" in the research's per-character table (Knuckles 41: next 19, as it starts 13, none 6, first line 3; here 35:
 * next 17, as it starts 9, none 6, first line 3). Every other character's counts are the research's exactly; so are the 909
 * (entry, cutscene) pairs (the research's 915 bindings less Knuckles' six: as it starts 281 - 4, next 396 - 2, before it 17,
 * first line 149, none 72).
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libsa1.h"
#include "sa1_internal.h"
#include "sa1_emote_ev.h"
#define SA1_EMOTE_LINES_DECLARATIONS_ONLY 1
#include "sa1_emote_lines.c"    /* the catalogue's types and the internal functions (sa1el_parse, sa1el_stats, sa1el_free) */
#include "test_util.h"
#include "guard_alloc.c"        /* SA1_GUARD_ALLOC=1: every library heap block against a guard page */

#if !defined(_WIN32)
#include <pthread.h>
#endif

/* every list of the animations' catalogue, step E's gate ignored (src/sa1_emote_events.c, generated: Eggman's and Tikal's lists
   are there but sa1ev_list_of gives them only once b2-p1's step E sets SA1EM_EGGTIK_BUILT) */
const sa1ev_list *sa1ev_list_all(int32_t kind);

#if !defined(SA1_API_EMOTE_LINES)
#error "include/libsa1.h has no section \"cutscene lines\" (SA1_API_EMOTE_LINES): the keeper's handover b2-ev2-lib-h"
#endif

static int g_fail, g_ok;
static const char *g_gdi;
static const char *g_only;

#define CHECK(cond, ...)                                                                                                \
    do {                                                                                                                \
        int c_ = (cond) ? 1 : 0;                                                                                        \
        printf(c_ ? "  ok    " : "  FAIL  ");                                                                           \
        printf(__VA_ARGS__);                                                                                            \
        printf("\n");                                                                                                   \
        if (c_) {                                                                                                       \
            g_ok++;                                                                                                     \
        } else {                                                                                                        \
            g_fail++;                                                                                                   \
        }                                                                                                               \
        fflush(stdout);                                                                                                 \
    } while (0)

/* ---- the host: counted blocks, a log that counts, a file callback that can change one byte ----------------------------- */
static volatile int32_t g_live;         /* the host's blocks now */
static volatile int32_t g_logs;         /* log calls of every context */

static void *cnt_alloc(void *user, size_t n)
{
    void *p = ga_malloc(n);
    (void)user;
    if (p != NULL) {
        __atomic_add_fetch(&g_live, 1, __ATOMIC_ACQ_REL);
    }
    return p;
}

static void cnt_free(void *user, void *p)
{
    (void)user;
    if (p != NULL) {
        __atomic_add_fetch(&g_live, -1, __ATOMIC_ACQ_REL);
    }
    ga_free(p);
}

static void log_cb(void *user, int32_t level, const char *msg)
{
    (void)user;
    (void)level;
    (void)msg;              /* never printed: a refusal's text is libsa1's own, but nothing here needs it */
    __atomic_add_fetch(&g_logs, 1, __ATOMIC_ACQ_REL);
}

/* 0 passes; 1 changes the byte after the signature (one cutscene file's first 32 bytes, read from the disc at test time and kept
   in memory only); 2 fails the read that holds it */
static struct {
    uint8_t sig[32];
    int mode;
    uint32_t hits;
} g_cb;

static int32_t cb_read(void *user, void *file, uint64_t off, void *buf, size_t size)
{
    int32_t r = sa1_stdio_read(user, file, off, buf, size);
    if (r == 0 && g_cb.mode != 0 && size >= sizeof g_cb.sig + 1u) {
        uint8_t *b = (uint8_t *)buf;
        size_t i;
        for (i = 0; i + sizeof g_cb.sig < size; i++) {
            if (b[i] == g_cb.sig[0] && memcmp(b + i, g_cb.sig, sizeof g_cb.sig) == 0) {
                g_cb.hits++;
                if (g_cb.mode == 2) {
                    return -1;
                }
                b[i + sizeof g_cb.sig] ^= 0x5Au;
                break;
            }
        }
    }
    return r;
}

static sa1_context *mkctx(int callbacks, int disc)
{
    sa1_host h;
    sa1_coords co;
    sa1_load_options lo;
    sa1_context *c = NULL;
    sa1_host_defaults(&h);
    h.alloc = cnt_alloc;
    h.free = cnt_free;
    h.log = log_cb;
    h.log_level = SA1_LOG_DEBUG;
    if (callbacks) {
        h.file_open = sa1_stdio_open;
        h.file_size = sa1_stdio_size;
        h.file_read = cb_read;
        h.file_close = sa1_stdio_close;
    }
    if (sa1_init(&h, &c) != SA1_OK) {
        return NULL;
    }
    memset(&co, 0, sizeof co);
    co.struct_size = sizeof co;
    sa1_coords_preset(SA1_COORDS_PRESET_NATIVE, &co);
    sa1_set_coords(c, &co);
    if (disc) {
        memset(&lo, 0, sizeof lo);
        lo.struct_size = sizeof lo;
        lo.characters = 1u << SA1_CHAR_SONIC;
        lo.flags = SA1_LOAD_DEFAULT;
        if (SA1_FAILED(sa1_load_disc(c, g_gdi, &lo))) {
            sa1_shutdown(c);
            return NULL;
        }
    }
    return c;
}

/* ---- helpers ---------------------------------------------------------------------------------------------------------------- */
/* 1 when s[0..n) is well-formed UTF-8 (no overlong form, no surrogate, at most U+10FFFF) with no byte below 0x20 but "\n" */
static int utf8_ok(const char *s, size_t n)
{
    const uint8_t *p = (const uint8_t *)s;
    size_t i = 0;
    while (i < n) {
        uint32_t b = p[i], cp, k, need;
        if (b < 0x80u) {
            if (b < 0x20u && b != 0x0Au) {
                return 0;
            }
            if (b == 0x7Fu) {
                return 0;
            }
            i++;
            continue;
        }
        if (b >= 0xC2u && b <= 0xDFu) {
            need = 1;
            cp = b & 0x1Fu;
        } else if (b >= 0xE0u && b <= 0xEFu) {
            need = 2;
            cp = b & 0x0Fu;
        } else if (b >= 0xF0u && b <= 0xF4u) {
            need = 3;
            cp = b & 0x07u;
        } else {
            return 0;
        }
        for (k = 1; k <= need; k++) {
            if (i + k >= n || (p[i + k] & 0xC0u) != 0x80u) {
                return 0;
            }
            cp = (cp << 6) | (p[i + k] & 0x3Fu);
        }
        if ((need == 2 && cp < 0x800u) || (need == 3 && cp < 0x10000u) || (cp >= 0xD800u && cp <= 0xDFFFu) || cp > 0x10FFFFu) {
            return 0;
        }
        i += need + 1u;
    }
    return 1;
}

static void sha_hex(sa1_sha1 *s, char hex[41])
{
    static const char hx[] = "0123456789abcdef";
    uint8_t d[20];
    int k;
    sa1_sha1_final(s, d);
    for (k = 0; k < 20; k++) {
        hex[2 * k] = hx[d[k] >> 4];
        hex[2 * k + 1] = hx[d[k] & 15u];
    }
    hex[40] = 0;
}

static int run(const char *name)
{
    char buf[256];
    const char *p;
    size_t n = strlen(name);
    if (g_only == NULL) {
        return 1;
    }
    snprintf(buf, sizeof buf, ",%s,", g_only);
    for (p = buf; (p = strstr(p, name)) != NULL; p++) {
        if (p[-1] == ',' && p[n] == ',') {
            return 1;
        }
    }
    return 0;
}

static int entry_named(int32_t kind, const char *name)
{
    const sa1ev_list *l = sa1ev_list_of(kind);
    uint32_t i;
    for (i = 0; l != NULL && i < l->count; i++) {
        if (strcmp(l->e[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

/* ---- H0 the catalogue ---------------------------------------------------------------------------------------------------- */
static void t_catalogue(void)
{
    uint32_t i, k, bad_order = 0, bad_row = 0, bad_file = 0, joined = 0, cat_with = 0, cat_without = 0, bad_kind = 0;
    uint32_t bad_ent = 0, ents = 0, pairs = 0, kinds = 0;
    printf("== H0 catalogue: the generated table alone (numbers and SHA-1), against the animations' catalogue\n");
    for (i = 0; i < sa1el_num_cuts; i++) {
        const sa1el_cut *c = &sa1el_cuts[i];
        const sa1ev_file *f = sa1ev_file_of(c->event);
        size_t a = c->sha1 != NULL ? strlen(c->sha1) : 0, b = c->file_sha1 != NULL ? strlen(c->file_sha1) : 0;
        if (i > 0 && sa1el_cuts[i - 1].event >= c->event) {
            bad_order++;
        }
        if (c->count < 1u || c->count > SA1EL_MAX_LINES || c->bytes < 4u * c->count || a != 40u || b != 40u ||
            strspn(c->sha1, "0123456789abcdef") != 40u || strspn(c->file_sha1, "0123456789abcdef") != 40u ||
            (c->table & 3u) != 0u || c->table < 0x0CB80000u || c->image_size == 0u || c->prs_size == 0u ||
            sa1el_cut_of(c->event) != c) {
            bad_row++;
        }
        if (f != NULL) {
            joined++;
            if (f->prs_size != c->prs_size || f->image_size != c->image_size || strcmp(f->sha1, c->file_sha1) != 0) {
                bad_file++;
            }
        }
    }
    for (i = 0; i < sa1ev_num_files; i++) {
        if (sa1el_cut_of(sa1ev_files[i].event) != NULL) {
            cat_with++;
        } else {
            cat_without++;
        }
    }
    CHECK(sa1el_num_cuts == 177u && bad_order == 0 && bad_row == 0 && sa1el_num_cuts <= SA1EL_MAX_CUTS,
          "177 cutscenes with lines (%u), ascending (%u out of order), every row well formed (%u not)",
          (unsigned)sa1el_num_cuts, (unsigned)bad_order, (unsigned)bad_row);
    CHECK(bad_file == 0 && joined == cat_with && cat_with + cat_without == sa1ev_num_files,
          "the animations' %u cutscene files: %u with lines, %u without; the file numbers of both tables agree (%u differ)",
          (unsigned)sa1ev_num_files, (unsigned)cat_with, (unsigned)cat_without, (unsigned)bad_file);
    for (k = 0; k < (uint32_t)SA1_CHAR_COUNT; k++) {
        const sa1ev_list *l = sa1ev_list_all((int32_t)k);
        const sa1el_kind *K = NULL;
        for (i = 0; i < sa1el_num_kinds; i++) {
            if (sa1el_kinds[i].kind == (int32_t)k) {
                K = &sa1el_kinds[i];
            }
        }
        if ((l == NULL) != (K == NULL) || (l != NULL && l->count != K->count)) {
            bad_kind++;
            continue;
        }
        if (l == NULL) {
            continue;
        }
        kinds++;
        for (i = 0; i < l->count; i++) {
            const sa1el_entry *e = &K->e[i];
            const sa1ev_entry *ev = &l->e[i];
            uint32_t j;
            ents++;
            if (e->event != ev->event || e->num_events != ev->num_events) {
                bad_ent++;
                continue;
            }
            for (j = 0; j < e->num_events; j++) {
                const sa1el_at *at = &sa1el_ats[e->at + j];
                const sa1el_cut *c = sa1el_cut_of(at->event);
                pairs++;
                if (at->event != ev->events[j] || at->how > SA1_LINE_FIRST ||
                    (c == NULL ? (at->line != -1 || at->how != SA1_LINE_NONE)
                               : (at->line < 0 || (uint32_t)at->line >= c->count || at->how == SA1_LINE_NONE ||
                                  (at->how == SA1_LINE_FIRST && at->line != 0))) ||
                    (at->event == e->event && (at->line != e->line || at->how != e->how))) {
                    bad_ent++;
                    break;
                }
            }
        }
    }
    CHECK(bad_kind == 0 && kinds == sa1el_num_kinds && bad_ent == 0 && ents == 390u && pairs == 909u,
          "%u kinds, %u entries and %u (entry, cutscene) pairs, entry for entry the animations' catalogue's (want 8, 390, 909; "
          "%u kinds and %u entries differ); every line inside its cutscene's count, -1 / none exactly without lines",
          (unsigned)kinds, (unsigned)ents, (unsigned)pairs, (unsigned)bad_kind, (unsigned)bad_ent);
}

/* ---- H1 the lines ---------------------------------------------------------------------------------------------------------- */
static void t_lines(sa1_context *ctx)
{
    uint32_t i, L, k, fails = 0, badcount = 0, badutf = 0, badsha = 0, lines = 0, longest = 0, breaks[5] = { 0 }, twice = 0;
    uint32_t dropped[5] = { 0 }, bytes = 0, badinfo = 0, ncut = 0, nbytes = 0, nolines = 0, nolines_bad = 0;
    char line[SA1_LINE_MAX_BYTES], allhex[41];
    sa1_sha1 all;
    double t0;
    printf("== H1 lines: every cutscene with lines from the GDI (counts and hashes only)\n");
    sa1_sha1_init(&all);
    t0 = tu_now_ms();
    for (i = 0; i < sa1el_num_cuts; i++) {
        fails += sa1_emote_lines_load(ctx, sa1el_cuts[i].event) != SA1_OK;
    }
    printf("  (loaded in %.0f ms)\n", tu_now_ms() - t0);
    for (i = 0; i < sa1el_num_cuts; i++) {
        const sa1el_cut *c = &sa1el_cuts[i];
        int32_t n = sa1_emote_lines_count(ctx, c->event);
        sa1_emote_lines_info in;
        sa1_sha1 sh;
        char hex[41];
        if (n != (int32_t)c->count) {
            badcount++;
            continue;
        }
        sa1_sha1_init(&sh);
        for (L = SA1_LINES_ENGLISH; L <= SA1_LINES_GERMAN; L++) {
            for (k = 0; k < (uint32_t)n; k++) {
                size_t len = 0, j, nb = 0;
                if (sa1_emote_line(ctx, c->event, (int32_t)L, k, line, sizeof line, &len) != SA1_OK || len != strlen(line)) {
                    badutf++;
                    continue;
                }
                if (!utf8_ok(line, len)) {
                    badutf++;
                }
                for (j = 0; j < len; j++) {
                    nb += line[j] == '\n';
                }
                breaks[L] += nb == 1u;
                twice += nb > 1u;
                longest = len + 1u > longest ? (uint32_t)len + 1u : longest;
                sa1_sha1_update(&sh, line, len + 1u);
                sa1_sha1_update(&all, line, len + 1u);
                lines++;
            }
        }
        sha_hex(&sh, hex);
        badsha += strcmp(hex, c->sha1) != 0;
        memset(&in, 0, sizeof in);
        in.struct_size = sizeof in;
        if (sa1_emote_lines_info_get(ctx, c->event, &in) != SA1_OK || in.status != SA1_OK || in.lines != c->count ||
            in.bytes != c->bytes || in.why[0] != 0 || in.dropped[0] != 0u) {
            badinfo++;
        }
        for (L = 1; L <= 4u; L++) {
            dropped[L] += in.dropped[L];
        }
        bytes += in.bytes;
    }
    sha_hex(&all, allhex);
    printf("DETERMINISM lines %s\n", allhex);
    sa1el_stats(ctx, &ncut, &nbytes);
    CHECK(fails == 0 && badcount == 0 && badinfo == 0 && ncut == sa1el_num_cuts && nbytes == bytes,
          "all %u load (%u failed); every count the catalogue's (%u not); sa1_emote_lines_info_get agrees (%u not); the cache "
          "holds %u cutscenes, %u bytes", (unsigned)sa1el_num_cuts, (unsigned)fails, (unsigned)badcount, (unsigned)badinfo,
          (unsigned)ncut, (unsigned)nbytes);
    CHECK(lines == 4u * 1182u && badutf == 0 && badsha == 0 && longest <= SA1_LINE_MAX_BYTES,
          "%u lines (4 x 1182): each valid UTF-8 with no byte below 0x20 but \"\\n\" (%u not); each cutscene's SHA-1 of its four "
          "languages, made here from sa1_emote_line, the catalogue's (%u differ); the longest %u bytes with its end byte",
          (unsigned)lines, (unsigned)badutf, (unsigned)badsha, (unsigned)longest);
    CHECK(dropped[1] == 0u && dropped[2] == 2u && dropped[3] == 0u && dropped[4] == 2u,
          "bytes dropped over the disc: %u (want 4: English %u, French %u, Spanish %u, German %u; want 0, 2, 0, 2)",
          (unsigned)(dropped[1] + dropped[2] + dropped[3] + dropped[4]), (unsigned)dropped[1], (unsigned)dropped[2],
          (unsigned)dropped[3], (unsigned)dropped[4]);
    CHECK(breaks[1] == 511u && breaks[2] == 539u && breaks[3] == 575u && breaks[4] == 484u && twice == 0u,
          "lines with one row break: English %u, French %u, Spanish %u, German %u (the research's 511, 539, 575, 484); with two "
          "or more: %u", (unsigned)breaks[1], (unsigned)breaks[2], (unsigned)breaks[3], (unsigned)breaks[4], (unsigned)twice);
    for (i = 0; i < sa1ev_num_files; i++) {
        uint32_t ev = sa1ev_files[i].event;
        sa1_emote_lines_info in;
        if (sa1el_cut_of(ev) != NULL) {
            continue;
        }
        nolines++;
        memset(&in, 0, sizeof in);
        in.struct_size = sizeof in;
        if (sa1_emote_lines_load(ctx, ev) != SA1_ERR_NOT_FOUND || sa1_emote_lines_count(ctx, ev) != SA1_ERR_NOT_FOUND ||
            sa1_emote_lines_info_get(ctx, ev, &in) != SA1_OK || in.status != SA1_ERR_NOT_FOUND || in.lines != 0u) {
            nolines_bad++;
        }
    }
    CHECK(nolines == 10u && nolines_bad == 0,
          "the animations' %u cutscenes without lines: SA1_ERR_NOT_FOUND from load, count and info (%u not)", (unsigned)nolines,
          (unsigned)nolines_bad);
}

/* ---- H2 the refusals --------------------------------------------------------------------------------------------------------- */
static sa1_status parse_copy(sa1_context *ctx, const sa1el_cut *c, const uint8_t *img, uint32_t n, uint32_t at, uint32_t value,
                             int byte, char *why, size_t nwhy)
{
    uint8_t *m = (uint8_t *)malloc(n);
    sa1el_lines *b = NULL;
    sa1_status st;
    if (m == NULL) {
        return SA1_ERR_OUT_OF_MEMORY;
    }
    memcpy(m, img, n);
    if (byte) {
        m[at] = (uint8_t)value;
    } else {
        m[at] = (uint8_t)value;
        m[at + 1u] = (uint8_t)(value >> 8);
        m[at + 2u] = (uint8_t)(value >> 16);
        m[at + 3u] = (uint8_t)(value >> 24);
    }
    st = sa1el_parse(ctx, c, m, n, &b, why, nwhy);
    if (b != NULL) {
        sa1_mem_free(ctx, b);
    }
    memset(m, 0, n);
    free(m);
    return st;
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void t_refusals(sa1_context *ctx)
{
    const sa1el_cut *c3 = sa1el_cut_of(3u), *c1 = sa1el_cut_of(1u);
    sa1_context *c2, *c0;
    sa1_disc disc;
    uint8_t *raw = NULL, *img = NULL;
    uint32_t rawn = 0, imgn = 0;
    char line[SA1_LINE_MAX_BYTES], why[96], before[512], after[512];
    sa1_status s1, s1b, s2, s3;
    size_t len = 0;
    int32_t logs0, r1;
    sa1_emote_lines_info in;
    printf("== H2 refusals: a changed file, an unreadable one, a changed image, the arguments, no disc\n");
    if (c3 == NULL || c1 == NULL) {
        CHECK(0, "EV0003 and EV0001 have lines in the catalogue");
        return;
    }
    /* a changed file and an unreadable one, through a second context's file callback */
    memset(&g_cb, 0, sizeof g_cb);
    memset(&disc, 0, sizeof disc);
    if (sa1_disc_open(ctx, g_gdi, &disc) == SA1_OK) {
        if (sa1_disc_read_file(&disc, "SONICADV/EV0003.PRS", &raw, &rawn) == SA1_OK && rawn > 64u) {
            memcpy(g_cb.sig, raw, sizeof g_cb.sig);
        }
        sa1_disc_close(&disc);
    }
    c2 = mkctx(1, 1);
    if (c2 == NULL || raw == NULL) {
        CHECK(0, "a second context with a file callback, and EV0003.PRS from the disc");
    } else {
        {
            sa1_emote dummy;
            memset(&dummy, 0, sizeof dummy);
            dummy.struct_size = sizeof dummy;
            dummy.count = 1;
            sa1_character_emote(c2, 0x7FFF, &dummy);   /* a known last error ("no character ...") */
        }
        snprintf(before, sizeof before, "%s", sa1_last_error(c2));
        logs0 = __atomic_load_n(&g_logs, __ATOMIC_ACQUIRE);
        g_cb.mode = 1;
        s1 = sa1_emote_lines_load(c2, 3u);
        g_cb.mode = 0;
        s1b = sa1_emote_lines_load(c2, 3u);    /* kept: a clean read does not undo it */
        r1 = sa1_emote_lines_count(c2, 3u);
        memset(&in, 0, sizeof in);
        in.struct_size = sizeof in;
        sa1_emote_lines_info_get(c2, 3u, &in);
        snprintf(after, sizeof after, "%s", sa1_last_error(c2));
        CHECK(s1 == SA1_ERR_BAD_HASH && s1b == SA1_ERR_BAD_HASH && r1 == SA1_ERR_BAD_HASH && in.status == SA1_ERR_BAD_HASH &&
                  strstr(in.why, "does not match the US 1.005 disc") != NULL && g_cb.hits >= 1u &&
                  __atomic_load_n(&g_logs, __ATOMIC_ACQUIRE) == logs0 && strcmp(before, after) == 0,
              "one byte of EV0003.PRS changed (the file callback, %u reads hit): %s, kept (%s, count %d, info %s with its reason); "
              "nothing logged, sa1_last_error as it was", (unsigned)g_cb.hits, sa1_status_string(s1), sa1_status_string(s1b),
              (int)r1, sa1_status_string(in.status));
        /* an unreadable file: SA1_ERR_IO, not kept; the next clean read loads it */
        {
            uint8_t *raw1 = NULL;
            uint32_t raw1n = 0;
            memset(&disc, 0, sizeof disc);
            if (sa1_disc_open(ctx, g_gdi, &disc) == SA1_OK) {
                if (sa1_disc_read_file(&disc, "SONICADV/EV0001.PRS", &raw1, &raw1n) == SA1_OK && raw1n > 64u) {
                    memcpy(g_cb.sig, raw1, sizeof g_cb.sig);
                }
                sa1_disc_close(&disc);
            }
            if (raw1 != NULL) {
                memset(raw1, 0, raw1n);
            }
            sa1_mem_free(ctx, raw1);
            g_cb.hits = 0;
            g_cb.mode = 2;
            s2 = sa1_emote_lines_load(c2, 1u);
            r1 = sa1_emote_lines_count(c2, 1u);
            g_cb.mode = 0;
            s3 = sa1_emote_lines_load(c2, 1u);
            snprintf(after, sizeof after, "%s", sa1_last_error(c2));
            CHECK(s2 == SA1_ERR_IO && r1 == SA1_ERR_NOT_LOADED && s3 == SA1_OK && g_cb.hits >= 1u &&
                      sa1_emote_lines_count(c2, 1u) == (int32_t)c1->count &&
                      __atomic_load_n(&g_logs, __ATOMIC_ACQUIRE) == logs0 && strcmp(before, after) == 0,
                  "EV0001.PRS unreadable: %s, not kept (count %d), then read: %s; nothing logged, sa1_last_error as it was",
                  sa1_status_string(s2), (int)r1, sa1_status_string(s3));
        }
        sa1_shutdown(c2);
    }
    /* an image changed in memory (a test-only copy; never written anywhere) */
    if (raw != NULL && sa1_prs_decompress(ctx, raw, rawn, 1u << 20, &img, &imgn) == SA1_OK && imgn == c3->image_size) {
        uint32_t t = c3->table - 0x0CB80000u, en = (rd32(img + t + 4u) & 0x1FFFFFFFu) - 0x0CB80000u;
        uint32_t l0 = (rd32(img + en) & 0x1FFFFFFFu) - 0x0CB80000u;
        sa1el_lines *b = NULL;
        sa1_status sok = sa1el_parse(ctx, c3, img, imgn, &b, why, sizeof why), sa, sb, sc, sd, se;
        if (b != NULL) {
            sa1_mem_free(ctx, b);
        }
        sa = parse_copy(ctx, c3, img, imgn, en, 0x0CB80000u + imgn + 64u, 0, why, sizeof why);       /* line 0 outside */
        sb = parse_copy(ctx, c3, img, imgn, t + 8u, 0x0CB80000u + imgn - 2u, 0, why, sizeof why);    /* French array outside */
        sc = parse_copy(ctx, c3, img, imgn, l0, 'A', 1, why, sizeof why);                             /* no layout byte */
        sd = parse_copy(ctx, c3, img, imgn, l0 + 1u, img[l0 + 1u] ^ 0x01u, 1, why, sizeof why);        /* one letter */
        se = parse_copy(ctx, c3, img, imgn, t, 0x0CB80002u, 0, why, sizeof why);                       /* no table */
        CHECK(sok == SA1_OK && sa == SA1_ERR_BAD_FORMAT && sb == SA1_ERR_BAD_FORMAT && sc == SA1_ERR_BAD_FORMAT &&
                  sd == SA1_ERR_BAD_FORMAT && se == SA1_ERR_BAD_FORMAT,
              "EV0003's image as read: %s; changed in memory: a line pointer outside it %s, the French array outside it %s, a "
              "line without its layout byte %s, one letter changed %s, the table's Japanese pointer misaligned %s",
              sa1_status_string(sok), sa1_status_string(sa), sa1_status_string(sb), sa1_status_string(sc),
              sa1_status_string(sd), sa1_status_string(se));
        memset(img, 0, imgn);
        sa1_mem_free(ctx, img);
    } else {
        CHECK(0, "EV0003.PRS unpacks to its image");
    }
    if (raw != NULL) {
        memset(raw, 0, rawn);
    }
    sa1_mem_free(ctx, raw);
    /* the arguments (ctx has every cutscene loaded by H1, or loads EV0003 now) */
    sa1_emote_lines_load(ctx, 3u);
    {
        sa1_status a0 = sa1_emote_line(ctx, 3u, 0, 0u, line, sizeof line, &len);
        sa1_status a5 = sa1_emote_line(ctx, 3u, 5, 0u, line, sizeof line, &len);
        sa1_status ap = sa1_emote_line(ctx, 3u, SA1_LINES_ENGLISH, c3->count, line, sizeof line, &len);
        sa1_status an = sa1_emote_line(ctx, 3u, SA1_LINES_ENGLISH, 0u, NULL, 8u, &len);
        sa1_status ok, small, query;
        size_t full = 0, lsmall = 0, lquery = 0;
        ok = sa1_emote_line(ctx, 3u, SA1_LINES_ENGLISH, 0u, line, sizeof line, &full);
        small = sa1_emote_line(ctx, 3u, SA1_LINES_ENGLISH, 0u, line, full, &lsmall);
        query = sa1_emote_line(ctx, 3u, SA1_LINES_ENGLISH, 0u, NULL, 0u, &lquery);
        CHECK(a0 == SA1_ERR_INVALID_ARGUMENT && a5 == SA1_ERR_INVALID_ARGUMENT && ap == SA1_ERR_INVALID_ARGUMENT &&
                  an == SA1_ERR_INVALID_ARGUMENT && ok == SA1_OK && full > 0u && small == SA1_ERR_LIMIT && lsmall == full &&
                  line[0] == 0 && query == SA1_ERR_LIMIT && lquery == full,
              "language 0 %s, language 5 %s, line %u (the count) %s, a NULL buffer %s; a buffer of the line's length (no room for "
              "its end byte) %s with the length and \"\", none with size 0 %s with the length",
              sa1_status_string(a0), sa1_status_string(a5), (unsigned)c3->count, sa1_status_string(ap),
              sa1_status_string(an), sa1_status_string(small), sa1_status_string(query));
    }
    {
        int32_t l = 0;
        uint32_t h = 9;
        sa1_status n0 = sa1_emote_lines_load(ctx, 0u), nf = sa1_emote_lines_load(ctx, 0xFFFFu);
        sa1_status nn = sa1_emote_lines_load(NULL, 3u), lo = sa1_emote_line_of(ctx, SA1_CHAR_SONIC, 0u, 0u, NULL, &h);
        memset(&in, 0, sizeof in);
        in.struct_size = 4u;
        CHECK(n0 == SA1_ERR_NOT_FOUND && nf == SA1_ERR_NOT_FOUND && nn == SA1_ERR_INVALID_ARGUMENT &&
                  sa1_emote_lines_count(NULL, 3u) == SA1_ERR_INVALID_ARGUMENT && lo == SA1_ERR_INVALID_ARGUMENT &&
                  h == SA1_LINE_NONE && sa1_emote_lines_info_get(ctx, 3u, &in) == SA1_ERR_INVALID_ARGUMENT &&
                  sa1_emote_lines_info_get(ctx, 3u, NULL) == SA1_ERR_INVALID_ARGUMENT &&
                  sa1_emote_line_of(ctx, SA1_CHAR_SONIC, 0u, 0u, &l, NULL) == SA1_ERR_INVALID_ARGUMENT && l == -1,
              "EV0000 and EVFFFF: %s, %s; ctx NULL: %s; sa1_emote_line_of without line or how, info without room: "
              "SA1_ERR_INVALID_ARGUMENT", sa1_status_string(n0), sa1_status_string(nf), sa1_status_string(nn));
    }
    /* no disc */
    c0 = mkctx(0, 0);
    if (c0 == NULL) {
        CHECK(0, "a context without a disc");
    } else {
        memset(&in, 0, sizeof in);
        in.struct_size = sizeof in;
        CHECK(sa1_emote_lines_load(c0, 3u) == SA1_ERR_NOT_LOADED && sa1_emote_lines_count(c0, 3u) == SA1_ERR_NOT_LOADED &&
                  sa1_emote_line(c0, 3u, SA1_LINES_ENGLISH, 0u, line, sizeof line, &len) == SA1_ERR_NOT_LOADED &&
                  sa1_emote_lines_info_get(c0, 3u, &in) == SA1_OK && in.status == SA1_ERR_NOT_LOADED && in.lines == c3->count,
              "without a disc: load, count and line SA1_ERR_NOT_LOADED; info SA1_ERR_NOT_LOADED with the catalogue's %u lines",
              (unsigned)in.lines);
        sa1_shutdown(c0);
    }
}

/* ---- H3 threads ---------------------------------------------------------------------------------------------------------------- */
typedef struct job {
    sa1_context *ctx;
    int mode;           /* 0 forwards, 1 backwards, 2 EV0003 only */
    uint32_t fails;
} job;

#if defined(_WIN32)
static DWORD WINAPI job_run(LPVOID arg)
#else
static void *job_run(void *arg)
#endif
{
    job *j = (job *)arg;
    uint32_t i;
    if (j->mode == 2) {
        j->fails += sa1_emote_lines_load(j->ctx, 3u) != SA1_OK;
    } else {
        for (i = 0; i < sa1el_num_cuts; i++) {
            uint32_t r = j->mode ? sa1el_num_cuts - 1u - i : i;
            j->fails += sa1_emote_lines_load(j->ctx, sa1el_cuts[r].event) != SA1_OK;
        }
    }
#if defined(_WIN32)
    return 0;
#else
    return NULL;
#endif
}

static void threads(job *j, int n)
{
    int t;
#if defined(_WIN32)
    HANDLE th[4];
    for (t = 0; t < n; t++) {
        th[t] = CreateThread(NULL, 0, job_run, &j[t], 0, NULL);
    }
    for (t = 0; t < n; t++) {
        WaitForSingleObject(th[t], INFINITE);
        CloseHandle(th[t]);
    }
#else
    pthread_t th[4];
    for (t = 0; t < n; t++) {
        pthread_create(&th[t], NULL, job_run, &j[t]);
    }
    for (t = 0; t < n; t++) {
        pthread_join(th[t], NULL);
    }
#endif
}

static void t_threads(void)
{
    sa1_context *c;
    job j[4];
    uint32_t kept = 0, bytes = 0, want = 0, i;
    int32_t live0, live1, live2, logs0;
    printf("== H3 threads: two threads over every cutscene at once, four on one; the unload frees the cache\n");
#if !defined(SA1_CTX_EMOTE_LINES)
    CHECK(0, "src/sa1_internal.h has sa1_context.emote_lines (the handover b2-ev2-lib-int): without it nothing is kept");
    return;
#else
    c = mkctx(0, 1);
    if (c == NULL) {
        CHECK(0, "a third context with the disc");
        return;
    }
    for (i = 0; i < sa1el_num_cuts; i++) {
        want += sa1el_cuts[i].bytes;
    }
    live0 = __atomic_load_n(&g_live, __ATOMIC_ACQUIRE);
    logs0 = __atomic_load_n(&g_logs, __ATOMIC_ACQUIRE);
    memset(j, 0, sizeof j);
    j[0].ctx = j[1].ctx = c;
    j[1].mode = 1;
    threads(j, 2);
    sa1el_stats(c, &kept, &bytes);
    CHECK(j[0].fails == 0 && j[1].fails == 0 && kept == sa1el_num_cuts && bytes == want &&
              __atomic_load_n(&g_logs, __ATOMIC_ACQUIRE) == logs0,
          "two threads (forwards / backwards) at once: %u + %u failed; %u cutscenes kept (want %u: each once), %u bytes (want %u); "
          "nothing logged", (unsigned)j[0].fails, (unsigned)j[1].fails, (unsigned)kept, (unsigned)sa1el_num_cuts,
          (unsigned)bytes, (unsigned)want);
    live1 = __atomic_load_n(&g_live, __ATOMIC_ACQUIRE);
    sa1_unload_disc(c);
    live2 = __atomic_load_n(&g_live, __ATOMIC_ACQUIRE);
    {
        sa1el_state *S = c->emote_lines;
        CHECK(S == NULL && live1 - live0 == (int32_t)sa1el_num_cuts + 1 && sa1_emote_lines_count(c, 3u) == SA1_ERR_NOT_LOADED &&
                  sa1_emote_lines_load(c, 3u) == SA1_ERR_NOT_LOADED,
              "the cache took %d blocks (want %u: one a cutscene and its state); sa1_unload_disc frees it (the context's cache "
              "pointer NULL; %d blocks of the disc's and the cache's left after the unload); then not loaded", (int)(live1 - live0),
              (unsigned)sa1el_num_cuts + 1u, (int)live2);
    }
    sa1_shutdown(c);
    c = mkctx(0, 1);
    if (c == NULL) {
        CHECK(0, "a fourth context with the disc");
        return;
    }
    live0 = __atomic_load_n(&g_live, __ATOMIC_ACQUIRE);
    memset(j, 0, sizeof j);
    for (i = 0; i < 4u; i++) {
        j[i].ctx = c;
        j[i].mode = 2;
    }
    threads(j, 4);
    sa1el_stats(c, &kept, &bytes);
    live1 = __atomic_load_n(&g_live, __ATOMIC_ACQUIRE);
    sa1el_free(c);
    live2 = __atomic_load_n(&g_live, __ATOMIC_ACQUIRE);
    CHECK(j[0].fails + j[1].fails + j[2].fails + j[3].fails == 0 && kept == 1u && bytes == sa1el_cut_of(3u)->bytes &&
              live1 - live0 == 2 && live2 == live0,
          "four threads on EV0003 at once: %u failed; %u kept (%u bytes: one copy); %d blocks, all freed by the cache's free "
          "(%d left)", (unsigned)(j[0].fails + j[1].fails + j[2].fails + j[3].fails), (unsigned)kept, (unsigned)bytes,
          (int)(live1 - live0), (int)(live2 - live0));
    sa1_shutdown(c);
#endif
}

/* ---- H4 the line beside ---------------------------------------------------------------------------------------------------- */
/* per kind: none, as it starts, next, before it, first line (the research's per character; Knuckles less his six: the header) */
static const struct {
    int32_t kind;
    const char *name;
    uint32_t n[5];
} k_want[] = {
    { SA1_CHAR_SONIC, "Sonic", { 6, 23, 39, 0, 12 } },
    { SA1_CHAR_EGGMAN, "Eggman", { 1, 8, 6, 0, 5 } },
    { SA1_CHAR_TAILS, "Tails", { 17, 17, 21, 1, 9 } },
    { SA1_CHAR_KNUCKLES, "Knuckles", { 6, 9, 17, 0, 3 } },
    { SA1_CHAR_TIKAL, "Tikal", { 0, 17, 12, 5, 2 } },
    { SA1_CHAR_AMY, "Amy", { 0, 26, 46, 1, 15 } },
    { SA1_CHAR_GAMMA, "E-102", { 9, 7, 9, 1, 5 } },
    { SA1_CHAR_BIG, "Big", { 6, 11, 18, 0, 0 } },
};

/* the line beside entry i of `kind` in `event` (0: home): through sa1_emote_line_of while the kind's list is offered; while step
   E's gate hides it (Eggman, Tikal), the API must refuse and the catalogue's own row is read (the same numbers once it opens) */
static sa1_status beside_of(sa1_context *ctx, int32_t kind, int listed, uint32_t i, uint32_t event, int32_t *line, uint32_t *how)
{
    const sa1el_kind *K = NULL;
    const sa1el_entry *e;
    uint32_t j;
    if (listed) {
        return sa1_emote_line_of(ctx, kind, i, event, line, how);
    }
    for (j = 0; j < sa1el_num_kinds; j++) {
        if (sa1el_kinds[j].kind == kind) {
            K = &sa1el_kinds[j];
        }
    }
    if (K == NULL || i >= K->count) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    e = &K->e[i];
    if (event == 0u || event == e->event) {
        *line = e->line;
        *how = e->how;
        return SA1_OK;
    }
    for (j = 0; j < e->num_events; j++) {
        if (sa1el_ats[e->at + j].event == event) {
            *line = sa1el_ats[e->at + j].line;
            *how = sa1el_ats[e->at + j].how;
            return SA1_OK;
        }
    }
    return SA1_ERR_INVALID_ARGUMENT;
}

static void t_beside(sa1_context *ctx)
{
    uint32_t w, i, j, all[5] = { 0 }, every[5] = { 0 }, bad = 0, kinds = 0, fnv = 2166136261u;
    int ix;
    printf("== H4 beside: the line beside every entry, home and every cutscene of its list\n");
    for (w = 0; w < sizeof k_want / sizeof k_want[0]; w++) {
        const sa1ev_list *l = sa1ev_list_all(k_want[w].kind);
        int listed = sa1ev_list_of(k_want[w].kind) != NULL;
        uint32_t n[5] = { 0 }, badk = 0;
        int32_t gl = 0;
        uint32_t gh = 0;
        sa1_status gated = SA1_OK;
        if (l == NULL) {
            CHECK(0, "%s has cutscene animations in the catalogue (b2-gen's tables)", k_want[w].name);
            continue;
        }
        if (!listed) {
            gated = sa1_emote_line_of(ctx, k_want[w].kind, 0u, 0u, &gl, &gh);
        }
        kinds++;
        for (i = 0; i < l->count; i++) {
            const sa1ev_entry *e = &l->e[i];
            int32_t line = 0;
            uint32_t how = 0;
            sa1_status st = beside_of(ctx, k_want[w].kind, listed, i, 0u, &line, &how);
            const sa1el_cut *c = sa1el_cut_of(e->event);
            int32_t line2 = 0;
            uint32_t how2 = 0;
            if (st != SA1_OK || how > SA1_LINE_FIRST ||
                beside_of(NULL, k_want[w].kind, listed, i, e->event, &line2, &how2) != SA1_OK || line2 != line || how2 != how ||
                (c == NULL ? (line != -1 || how != SA1_LINE_NONE) : (line < 0 || (uint32_t)line >= c->count))) {
                badk++;
                continue;
            }
            n[how]++;
            for (j = 0; j < e->num_events; j++) {
                const sa1el_cut *cj = sa1el_cut_of(e->events[j]);
                if (beside_of(ctx, k_want[w].kind, listed, i, e->events[j], &line2, &how2) != SA1_OK || how2 > SA1_LINE_FIRST ||
                    (cj == NULL ? (line2 != -1 || how2 != SA1_LINE_NONE)
                                : (line2 < 0 || (uint32_t)line2 >= cj->count || how2 == SA1_LINE_NONE))) {
                    badk++;
                    break;
                }
                every[how2]++;
                fnv = (fnv ^ (uint32_t)k_want[w].kind) * 16777619u;
                fnv = (fnv ^ i) * 16777619u;
                fnv = (fnv ^ e->events[j]) * 16777619u;
                fnv = (fnv ^ (uint32_t)line2) * 16777619u;
                fnv = (fnv ^ how2) * 16777619u;
            }
        }
        bad += badk;
        for (j = 0; j < 5u; j++) {
            all[j] += n[j];
        }
        CHECK(badk == 0 && memcmp(n, k_want[w].n, sizeof n) == 0 &&
                  (listed || (gated == SA1_ERR_INVALID_ARGUMENT && gl == -1 && gh == SA1_LINE_NONE)),
              "%-8s %3u entries: none %u, as it starts %u, next %u, before it %u, first line %u (want %u, %u, %u, %u, %u)%s%s",
              k_want[w].name, (unsigned)l->count, (unsigned)n[0], (unsigned)n[1], (unsigned)n[2], (unsigned)n[3],
              (unsigned)n[4], (unsigned)k_want[w].n[0], (unsigned)k_want[w].n[1], (unsigned)k_want[w].n[2],
              (unsigned)k_want[w].n[3], (unsigned)k_want[w].n[4], badk ? "; an answer out of its cutscene's range" : "",
              listed ? "" : gated == SA1_ERR_INVALID_ARGUMENT ? " [step E's gate closed: sa1_emote_line_of refuses (invalid argument), "
                                                                  "the catalogue's rows counted]"
                                                                : " [step E's gate closed but sa1_emote_line_of did not refuse]");
    }
    printf("DETERMINISM beside %08x\n", (unsigned)fnv);
    CHECK(kinds == 8u && bad == 0 && all[0] == 45u && all[1] == 118u && all[2] == 168u && all[3] == 8u && all[4] == 51u,
          "all 390: none %u, as it starts %u, next %u, before it %u, first line %u (the research's 396 gave 45, 122, 170, 8, 51: "
          "Knuckles' six copies, 4 as it starts and 2 next, are no longer entries)", (unsigned)all[0], (unsigned)all[1],
          (unsigned)all[2], (unsigned)all[3], (unsigned)all[4]);
    CHECK(every[0] == 72u && every[1] == 277u && every[2] == 394u && every[3] == 17u && every[4] == 149u,
          "every (entry, cutscene) pair: none %u, as it starts %u, next %u, before it %u, first line %u (want 72, 277, 394, 17, "
          "149: the research's 915 bindings less Knuckles' six)", (unsigned)every[0], (unsigned)every[1], (unsigned)every[2],
          (unsigned)every[3], (unsigned)every[4]);
    ix = entry_named(SA1_CHAR_SONIC, "ev0003_2");
    {
        int32_t line = 9, line1 = 9;
        uint32_t how = 9, how1 = 9;
        int i1 = entry_named(SA1_CHAR_SONIC, "ev0003_1");
        sa1_status st = ix >= 0 ? sa1_emote_line_of(ctx, SA1_CHAR_SONIC, (uint32_t)ix, 0u, &line, &how) : SA1_ERR_NOT_FOUND;
        sa1_status st1 = i1 >= 0 ? sa1_emote_line_of(ctx, SA1_CHAR_SONIC, (uint32_t)i1, 3u, &line1, &how1) : SA1_ERR_NOT_FOUND;
        CHECK(st == SA1_OK && line == 0 && how == SA1_LINE_NEXT && st1 == SA1_OK && line1 == 4 && how1 == SA1_LINE_AS_STARTS,
              "the owner's example EV0003 #2: line %d, how %u (want 0, SA1_LINE_NEXT: Sonic lies down, then the cutscene's first "
              "line); EV0003 #1: line %d, how %u (want 4, SA1_LINE_AS_STARTS)", (int)line, (unsigned)how, (int)line1,
              (unsigned)how1);
    }
    {
        int32_t line = 0;
        uint32_t how = 0;
        const sa1ev_list *l = sa1ev_list_of(SA1_CHAR_SONIC);
        sa1_status a = sa1_emote_line_of(ctx, 8, 0u, 0u, &line, &how);
        sa1_status b = sa1_emote_line_of(ctx, SA1_CHAR_SONIC, l != NULL ? l->count : 0u, 0u, &line, &how);
        sa1_status c = ix >= 0 ? sa1_emote_line_of(ctx, SA1_CHAR_SONIC, (uint32_t)ix, 0x00FEu, &line, &how) : SA1_OK;
        CHECK(a == SA1_ERR_INVALID_ARGUMENT && b == SA1_ERR_INVALID_ARGUMENT && c == SA1_ERR_INVALID_ARGUMENT && line == -1 &&
                  how == SA1_LINE_NONE,
              "kind 8 (no cutscene animations) %s, an index past Sonic's list %s, a cutscene that does not play EV0003 #2 %s "
              "(then line -1, none)", sa1_status_string(a), sa1_status_string(b), sa1_status_string(c));
    }
}
int main(int argc, char **argv)
{
    sa1_context *ctx;
    int i;
    ga_args(&argc, argv);
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--only") == 0 && i + 1 < argc) {
            g_only = argv[++i];
        } else if (strcmp(argv[i], "--list") == 0) {
            printf("catalogue lines refusals threads beside\n");
            return 0;
        } else {
            g_gdi = argv[i];
        }
    }
    if (g_gdi == NULL) {
        g_gdi = getenv("SA1_TEST_GDI");
    }
    printf("emote_lines_test: libsa1 %s, the cutscene lines (SA1_API_EMOTE_LINES %d)%s\n", sa1_version_string(),
           SA1_API_EMOTE_LINES, ga_enabled() ? ", guard allocator on" : "");
    if (run("catalogue")) {
        t_catalogue();
    }
    if (g_gdi == NULL || !g_gdi[0]) {
        printf("no GDI (argument or SA1_TEST_GDI): H1-H4 need the disc\n");
        return 1;
    }
    ctx = mkctx(0, 1);
    if (ctx == NULL) {
        printf("FAIL: the disc does not load\n");
        return 1;
    }
    if (run("lines")) {
        t_lines(ctx);
    }
    if (run("refusals")) {
        t_refusals(ctx);
    }
    if (run("beside")) {
        t_beside(ctx);
    }
    sa1_shutdown(ctx);
    if (run("threads")) {
        t_threads();
    }
    {
        int32_t live = __atomic_load_n(&g_live, __ATOMIC_ACQUIRE);
        CHECK(live == 0, "every context shut down: %d host blocks left", (int)live);
    }
    printf("emote_lines_test: %d ok, %d failed\n", g_ok, g_fail);
    return g_fail ? 1 : 0;
}
