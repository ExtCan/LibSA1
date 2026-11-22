/*
 * tests/picture_test.c - the picture decoders and a file skin's pictures (lane r1b-pics of 1.0.0-beta1b; sadc docs/research/gsa1_100_skins.md
 * section 6, rows P1-P7 and SP1; 3.7 T1-T11 with RS2.3, RS2.4, RS2.6, RS2.8). Built and run by tests/build_picture.py:
 *
 *   picture_test --corpus DIR [--fuzz N] [--seed S] [--only P2,P5,...] [GDI]
 *
 * P1 the builders (tests/make_pictures.py's corpus in DIR, picture_build.c's pictures); P2 every case decodes to the RGBA make_pictures.py's own
 * models expect, exactly; P3 every refusal with its reason code, the allocator balanced; P4 every cap exactly and one over; P5 200,000 seeded
 * mutants per family (PNG, JPEG, DDS, PVMX, PVM / PVR, PRS), each run twice with a no-access page right after its last byte and right before its
 * first, also as a check buffer cut short with the no-access page at the cut (RS2.8), each under 50 ms, no leak; the timed work bombs (RS2.6);
 * P6 the pipeline and the checkerboard; P7 the self-test, and its failure with the right word. With GDI (the owner's disc, read in memory only):
 * SP1 the sources told to their sets against the disc's SONIC, SUPERSONIC and CON_REGULAR (global indexes read at run time), the half rule,
 * named / chosen / measured, ties, the HUD entry, names, the colour pick and its prefix rule, the fills, dense positions and the resolve, the
 * caps, 64 / 65 sources with a no-access page after the report (RS2.4), and the two timed call bombs. Exit 0: every check passed.
 */
#include "libsa1.h"
#include "sa1_internal.h"
#include "sa1_picture.h"
#include "sa1_skin_pics.h"
#include "sa1_capture.h"
#include "sa1_picture_samples.h"
#include "picture_build.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#endif

static int g_fail, g_checks;
static uint32_t g_det;    /* CRC-32 of every decoded picture of the corpus, in order: x86 = x64 */
static const char *g_only;

#define CHECK(cond, ...)                                                                \
    do {                                                                                \
        g_checks++;                                                                     \
        if (!(cond)) {                                                                  \
            g_fail++;                                                                   \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                 \
            printf(__VA_ARGS__);                                                        \
            printf("\n");                                                               \
        }                                                                               \
    } while (0)

static int want(const char *part)
{
    return !g_only || strstr(g_only, part) != NULL;
}

/* ---- time ---- */
static double now_ms(void)
{
#ifdef _WIN32
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
#endif
}

/* ---- a counting allocator: every decode must give back what it took ---- */
static long g_live;
static void *cnt_alloc(void *u, size_t n)
{
    void *p = malloc(n);
    (void)u;
    if (p)
        g_live++;
    return p;
}
static void cnt_free(void *u, void *p)
{
    (void)u;
    if (p)
        g_live--;
    free(p);
}
static sa1_host g_mh;

/* ---- guard pages: [no access][data][no access] ---- */
typedef struct guard {
    uint8_t *base, *lo, *hi;    /* lo: the first data byte; hi: the first byte of the upper no-access page */
    size_t page, data;
} guard;

static void guard_init(guard *g, size_t data)
{
#ifdef _WIN32
    SYSTEM_INFO si;
    DWORD old;
    GetSystemInfo(&si);
    g->page = si.dwPageSize;
#else
    g->page = (size_t)sysconf(_SC_PAGESIZE);
#endif
    g->data = (data + g->page - 1) / g->page * g->page;
#ifdef _WIN32
    g->base = (uint8_t *)VirtualAlloc(NULL, g->data + 2 * g->page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    VirtualProtect(g->base, g->page, PAGE_NOACCESS, &old);
    VirtualProtect(g->base + g->page + g->data, g->page, PAGE_NOACCESS, &old);
#else
    g->base = (uint8_t *)mmap(NULL, g->data + 2 * g->page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    mprotect(g->base, g->page, PROT_NONE);
    mprotect(g->base + g->page + g->data, g->page, PROT_NONE);
#endif
    g->lo = g->base + g->page;
    g->hi = g->lo + g->data;
}

/* the bytes placed so their last byte is right before the upper no-access page (after != 0) or their first right after the lower one */
static const uint8_t *guard_put(guard *g, const uint8_t *p, size_t n, int after)
{
    uint8_t *d;
    if (n > g->data) {
        printf("guard: %u bytes is more than the guarded area\n", (unsigned)n);
        exit(3);
    }
    d = after ? g->hi - n : g->lo;
    if (n)
        memcpy(d, p, n);
    return d;
}

/* ---- files ---- */
static uint8_t *read_file(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    uint8_t *p;
    long len;
    *n = 0;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    p = (uint8_t *)malloc(len > 0 ? (size_t)len : 1u);
    if (p && len > 0 && fread(p, 1, (size_t)len, f) != (size_t)len) {
        free(p);
        p = NULL;
    }
    fclose(f);
    if (p)
        *n = (size_t)len;
    return p;
}

static const char *g_corpus;

static uint8_t *corpus_file(const char *name, const char *ext, size_t *n)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s%s", g_corpus, name, ext);
    return read_file(path, n);
}

/* ---- decoding helpers ---- */
static sa1_context *g_ctx;   /* for sa1_prs_decompress (and SP1) */

/* every entry of an archive (PVMX, PVM, PRS-packed PVM), concatenated */
static sa1_status decode_archive(const uint8_t *b, size_t n, pb_buf *out, sa1p_error *e)
{
    uint32_t k = sa1p_sniff(b, (uint32_t)n), i;
    uint8_t *own = NULL;
    sa1_status st = SA1_OK;
    if (k != SA1P_KIND_PVMX && k != SA1P_KIND_PVM) {
        uint32_t olen = 0;
        st = sa1_prs_decompress(g_ctx, b, n, SA1_MAX_UNPACKED_SIZE, &own, &olen);
        if (st != SA1_OK)
            return st;
        b = own;
        n = olen;
        k = sa1p_sniff(b, (uint32_t)n);
    }
    if (k == SA1P_KIND_PVMX) {
        static sa1p_pvmx_entry ents[SA1P_PVMX_ENTRIES_MAX];
        uint32_t cnt = 0, complete = 0;
        st = sa1p_pvmx_parse(b, (uint32_t)n, n, ents, SA1P_PVMX_ENTRIES_MAX, &cnt, &complete, e);
        for (i = 0; st == SA1_OK && i < cnt; i++) {
            sa1p_image im;
            uint64_t budget = SA1P_PIXELS_MAX;
            st = sa1p_decode(&g_mh, b + ents[i].offset, (uint32_t)ents[i].size, &budget, &im, e);
            if (st == SA1_OK) {
                pb_bytes(out, im.rgba, (size_t)im.w * im.h * 4u);
                sa1p_image_free(&g_mh, &im);
            }
        }
    } else if (k == SA1P_KIND_PVM) {
        static sa1_pvm_entry ents[SA1_MAX_TEXTURES];
        uint32_t cnt = 0;
        st = sa1_pvm_parse(b, (uint32_t)n, ents, SA1_MAX_TEXTURES, &cnt);
        for (i = 0; st == SA1_OK && i < cnt; i++) {
            sa1p_image im;
            uint64_t budget = SA1P_PIXELS_MAX;
            st = sa1p_decode(&g_mh, b + ents[i].offset, ents[i].length, &budget, &im, e);
            if (st == SA1_OK) {
                pb_bytes(out, im.rgba, (size_t)im.w * im.h * 4u);
                sa1p_image_free(&g_mh, &im);
            }
        }
    } else {
        st = SA1_ERR_BAD_FORMAT;
    }
    if (own)
        sa1_mem_free(g_ctx, own);
    return st;
}

/* ================================================================================================================================ */
/* P2, P3, P6: the corpus                                                                                                           */
/* ================================================================================================================================ */
static void test_corpus(void)
{
    char path[1024], line[512];
    FILE *f;
    unsigned ok = 0, refused = 0, archives = 0, pipes = 0;
    snprintf(path, sizeof path, "%s/cases.txt", g_corpus);
    f = fopen(path, "r");
    CHECK(f != NULL, "no %s (make_pictures.py --corpus)", path);
    if (!f)
        return;
    while (fgets(line, sizeof line, f)) {
        char name[256], expect[32], why[32];
        int tol = 0;
        size_t n = 0, en = 0;
        uint8_t *b, *exp;
        long live0 = g_live;
        if (sscanf(line, "%255s %31s %31s %d", name, expect, why, &tol) < 3)
            continue;
        b = corpus_file(name, ".bin", &n);
        CHECK(b != NULL, "%s: no file", name);
        if (!b)
            continue;
        exp = corpus_file(name, ".rgba", &en);
        if (strcmp(expect, "ok") == 0) {
            sa1p_image im;
            sa1p_error e;
            uint64_t budget = SA1P_PIXELS_MAX;
            sa1_status st;
            memset(&e, 0, sizeof e);
            st = sa1p_decode(&g_mh, b, (uint32_t)n, &budget, &im, &e);
            CHECK(st == SA1_OK, "P2 %s: %s (%s)", name, sa1_status_string(st), e.text);
            if (st == SA1_OK && exp) {
                uint32_t w = sa1_rd32(exp), h = sa1_rd32(exp + 4);
                CHECK(im.w == w && im.h == h, "P2 %s: %ux%u, expected %ux%u", name, (unsigned)im.w, (unsigned)im.h, (unsigned)w, (unsigned)h);
                g_det = pb_crc32(g_det, im.rgba, (size_t)im.w * im.h * 4u);
                if (im.w == w && im.h == h && en == 8u + (size_t)w * h * 4u) {
                    size_t i, bad = 0, first = 0;
                    for (i = 0; i < (size_t)w * h * 4u; i++)
                        if (abs((int)im.rgba[i] - (int)exp[8 + i]) > tol) {
                            if (!bad)
                                first = i;
                            bad++;
                        }
                    CHECK(bad == 0, "P2 %s: %u bytes differ (first at texel %u channel %u: %u, expected %u)", name, (unsigned)bad,
                          (unsigned)(first / 4), (unsigned)(first % 4), (unsigned)im.rgba[first], (unsigned)exp[8 + first]);
                }
                sa1p_image_free(&g_mh, &im);
            }
            ok++;
        } else if (strcmp(expect, "refuse") == 0) {
            sa1p_image im;
            sa1p_error e;
            uint64_t budget = SA1P_PIXELS_MAX;
            sa1_status st;
            memset(&e, 0, sizeof e);
            st = sa1p_decode(&g_mh, b, (uint32_t)n, &budget, &im, &e);
            CHECK(st != SA1_OK, "P3 %s: decoded, expected a refusal", name);
            CHECK(st == SA1_OK || (int)e.why == atoi(why), "P3 %s: why %u (%s), expected %s", name, (unsigned)e.why, e.text, why);
            if (st == SA1_OK)
                sa1p_image_free(&g_mh, &im);
            refused++;
        } else if (strcmp(expect, "archive") == 0) {
            pb_buf out;
            sa1p_error e;
            sa1_status st;
            pb_init(&out);
            memset(&e, 0, sizeof e);
            st = decode_archive(b, n, &out, &e);
            CHECK(st == SA1_OK, "P2 %s: %s (%s)", name, sa1_status_string(st), e.text);
            g_det = pb_crc32(g_det, out.p, out.n);
            CHECK(st != SA1_OK || (exp && out.n == en && memcmp(out.p, exp, en) == 0), "P2 %s: the entries differ (%u bytes, expected %u)", name,
                  (unsigned)out.n, (unsigned)en);
            pb_free(&out);
            archives++;
        } else if (strcmp(expect, "refuse_archive") == 0) {
            static sa1p_pvmx_entry ents[64];
            uint32_t cnt = 0, complete = 0;
            sa1p_error e;
            sa1_status st;
            memset(&e, 0, sizeof e);
            st = sa1p_pvmx_parse(b, (uint32_t)n, n, ents, 64, &cnt, &complete, &e);
            CHECK(st != SA1_OK, "P3 %s: parsed, expected a refusal", name);
            CHECK(st == SA1_OK || (int)e.why == atoi(why), "P3 %s: why %u (%s), expected %s", name, (unsigned)e.why, e.text, why);
            refused++;
        } else if (strcmp(expect, "pipe") == 0) {
            size_t dn = 0;
            uint8_t *dim = corpus_file(name, ".dim", &dn);
            unsigned w = 0, h = 0;
            if (dim && sscanf((const char *)dim, "%u %u", &w, &h) == 2 && exp && n == (size_t)w * h * 4u) {
                sa1p_image im;
                uint32_t halv = 0, res = 0;
                sa1_status st;
                im.w = w;
                im.h = h;
                im.rgba = (uint8_t *)sa1_host_mem_alloc(&g_mh, n);
                memcpy(im.rgba, b, n);
                st = sa1p_reduce(&g_mh, &im, (uint32_t)atoi(why), &halv);
                if (st == SA1_OK)
                    st = sa1p_pow2(&g_mh, &im, &res);
                CHECK(st == SA1_OK, "P6 %s: %s", name, sa1_status_string(st));
                CHECK(im.w == sa1_rd32(exp) && im.h == sa1_rd32(exp + 4) && memcmp(im.rgba, exp + 8, (size_t)im.w * im.h * 4u) == 0,
                      "P6 %s: %ux%u differs from the model's %ux%u", name, (unsigned)im.w, (unsigned)im.h, (unsigned)sa1_rd32(exp),
                      (unsigned)sa1_rd32(exp + 4));
                sa1p_image_free(&g_mh, &im);
            } else {
                CHECK(0, "P6 %s: no dimensions or model", name);
            }
            free(dim);
            pipes++;
        }
        free(b);
        free(exp);
        CHECK(g_live == live0, "P3 %s: %ld allocations not given back", name, g_live - live0);
    }
    fclose(f);
    {
        size_t n = 0;
        uint8_t *exp = corpus_file("checker", ".rgba", &n), px[64 * 64 * 4];
        sa1p_checker(px);
        CHECK(exp && n == 8u + sizeof px && memcmp(exp + 8, px, sizeof px) == 0, "P6 the checkerboard differs from the model's");
        CHECK(px[0] == 0xFF && px[1] == 0 && px[2] == 0xFF && px[3] == 0xFF && px[4 * 8] == 0 && px[4 * 8 + 3] == 0xFF,
              "P6 the checkerboard's corner squares");
        free(exp);
    }
    printf("P2/P3/P6 corpus: %u pictures, %u refusals, %u archives, %u pipelines\n", ok, refused, archives, pipes);
}

/* ================================================================================================================================ */
/* P4: the caps, exactly and one over                                                                                               */
/* ================================================================================================================================ */
static sa1_status dec(const pb_buf *b, sa1p_error *e, uint32_t *w, uint32_t *h)
{
    sa1p_image im;
    uint64_t budget = SA1P_PIXELS_MAX;
    sa1_status st;
    memset(e, 0, sizeof *e);
    st = sa1p_decode(&g_mh, b->p, (uint32_t)b->n, &budget, &im, e);
    if (st == SA1_OK) {
        if (w) *w = im.w;
        if (h) *h = im.h;
        sa1p_image_free(&g_mh, &im);
    }
    return st;
}

static void test_caps(void)
{
    pb_buf b;
    sa1p_error e;
    sa1p_head hd;
    sa1_status st;
    uint32_t w, h;
    struct { uint32_t w, h, ct, dp, il; int ok; } png[] = { { 4096, 1, 6, 8, 0, 1 }, { 4097, 1, 6, 8, 0, 0 }, { 1, 4096, 0, 1, 0, 1 },
                                                            { 1, 4097, 0, 1, 0, 0 }, { 2048, 1, 2, 8, 1, 1 }, { 2049, 1, 2, 8, 1, 0 },
                                                            { 4096, 4096, 0, 1, 0, 1 } };
    unsigned i;
    for (i = 0; i < sizeof png / sizeof png[0]; i++) {
        pb_init(&b);
        pb_png(&b, png[i].w, png[i].h, png[i].ct, png[i].dp, png[i].il, PB_Z_ZEROS, 0, 0);
        st = dec(&b, &e, &w, &h);
        CHECK(png[i].ok ? st == SA1_OK : (st != SA1_OK && e.why == SA1K_WHY_SIZE), "P4 PNG %ux%u interlace %u: %s (%s)", (unsigned)png[i].w,
              (unsigned)png[i].h, (unsigned)png[i].il, sa1_status_string(st), e.text);
        pb_free(&b);
    }
    for (i = 0; i < 3; i++) {
        int extra = i == 0 ? 0 : i == 1 ? 1 : -1;
        pb_init(&b);
        pb_png(&b, 33, 9, 2, 8, 0, i == 2 ? PB_Z_STORED : PB_Z_ZEROS, extra, 0);
        st = dec(&b, &e, NULL, NULL);
        CHECK(extra == 0 ? st == SA1_OK : (st != SA1_OK && e.why == SA1K_WHY_INFLATE), "P4 inflate output need %+d: %s (%s)", extra,
              sa1_status_string(st), e.text);
        pb_free(&b);
    }
    pb_init(&b);
    pb_png(&b, 16, 16, 6, 8, 0, PB_Z_ZEROS, 0, SA1P_FILE_MAX);
    CHECK(b.n == SA1P_FILE_MAX, "P4 the 8 MiB PNG is %u bytes", (unsigned)b.n);
    st = dec(&b, &e, NULL, NULL);
    CHECK(st == SA1_OK, "P4 a PNG of exactly 8 MiB: %s (%s)", sa1_status_string(st), e.text);
    pb_free(&b);
    pb_init(&b);
    pb_png(&b, 16, 16, 6, 8, 0, PB_Z_ZEROS, 0, SA1P_FILE_MAX + 1u);
    st = dec(&b, &e, NULL, NULL);
    CHECK(st != SA1_OK && e.why == SA1K_WHY_FILE_BIG, "P4 a PNG of 8 MiB + 1: %s (%s)", sa1_status_string(st), e.text);
    pb_free(&b);
    {
        struct { uint32_t w, h; int prog, ok; } j[] = { { 4096, 8, 0, 1 }, { 4097, 8, 0, 0 }, { 8, 4096, 0, 1 }, { 2048, 8, 1, 1 }, { 2049, 8, 1, 0 },
                                                        { 8, 2049, 1, 0 } };
        for (i = 0; i < sizeof j / sizeof j[0]; i++) {
            pb_init(&b);
            pb_jpeg_frame(&b, j[i].w, j[i].h, j[i].prog);
            memset(&e, 0, sizeof e);
            st = sa1p_header(b.p, (uint32_t)b.n, &hd, &e);
            CHECK(j[i].ok ? st == SA1_OK : (st != SA1_OK && e.why == SA1K_WHY_SIZE), "P4 JPEG %ux%u %s: %s (%s)", (unsigned)j[i].w, (unsigned)j[i].h,
                  j[i].prog ? "progressive" : "baseline", sa1_status_string(st), e.text);
            pb_free(&b);
        }
    }
    {
        struct { uint32_t w, h; int ok; } d[] = { { 4096, 4, 1 }, { 4097, 4, 0 }, { 4, 4096, 1 }, { 4, 4097, 0 } };
        for (i = 0; i < sizeof d / sizeof d[0]; i++) {
            pb_init(&b);
            pb_dds_dxt1(&b, d[i].w, d[i].h);
            st = dec(&b, &e, NULL, NULL);
            CHECK(d[i].ok ? st == SA1_OK : (st != SA1_OK && e.why == SA1K_WHY_SIZE), "P4 DDS %ux%u: %s (%s)", (unsigned)d[i].w, (unsigned)d[i].h,
                  sa1_status_string(st), e.text);
            pb_free(&b);
        }
    }
    {
        struct { uint32_t w, h; int ok; } p[] = { { 1024, 2, 1 }, { 1025, 2, 0 }, { 2, 1024, 1 }, { 2, 1025, 0 } };
        for (i = 0; i < sizeof p / sizeof p[0]; i++) {
            pb_init(&b);
            pb_pvrt(&b, p[i].w, p[i].h);
            st = dec(&b, &e, NULL, NULL);
            CHECK(p[i].ok ? st == SA1_OK : (st != SA1_OK && e.why == SA1K_WHY_PVR), "P4 PVR %ux%u: %s (%s)", (unsigned)p[i].w, (unsigned)p[i].h,
                  sa1_status_string(st), e.text);
            pb_free(&b);
        }
    }
    {
        pb_buf png1;
        static sa1p_pvmx_entry ents[SA1P_PVMX_ENTRIES_MAX];
        uint32_t cnt, complete;
        const uint8_t px[4] = { 1, 2, 3, 4 };
        pb_init(&png1);
        pb_png_flat(&png1, 2, 2, px);
        for (i = 0; i < 4; i++) {
            uint32_t n = i == 0 ? 4096u : i == 1 ? 4097u : 1u, nl = i == 2 ? 255u : i == 3 ? 256u : 3u;
            int okk = i == 0 || i == 2;
            pb_init(&b);
            pb_pvmx(&b, n, png1.p, png1.n, 7000, nl);
            memset(&e, 0, sizeof e);
            st = sa1p_pvmx_parse(b.p, (uint32_t)b.n, b.n, ents, SA1P_PVMX_ENTRIES_MAX, &cnt, &complete, &e);
            CHECK(okk ? (st == SA1_OK && complete && cnt == n) : st != SA1_OK, "P4 PVMX of %u entries, names of %u bytes: %s (%s), %u entries",
                  (unsigned)n, (unsigned)nl, sa1_status_string(st), e.text, (unsigned)cnt);
            pb_free(&b);
        }
        pb_free(&png1);
    }
    {
        /* the budget: exactly the picture's pixels, and one fewer */
        sa1p_image im;
        uint64_t budget;
        pb_init(&b);
        pb_png(&b, 64, 32, 6, 8, 0, PB_Z_ZEROS, 0, 0);
        budget = 64u * 32u;
        st = sa1p_decode(&g_mh, b.p, (uint32_t)b.n, &budget, &im, &e);
        CHECK(st == SA1_OK && budget == 0, "P4 the budget exactly: %s", sa1_status_string(st));
        if (st == SA1_OK)
            sa1p_image_free(&g_mh, &im);
        budget = 64u * 32u - 1u;
        st = sa1p_decode(&g_mh, b.p, (uint32_t)b.n, &budget, &im, &e);
        CHECK(st != SA1_OK && e.why == SA1K_WHY_BUDGET, "P4 the budget one short: %s (%s)", sa1_status_string(st), e.text);
        pb_free(&b);
    }
    printf("P4 caps: done\n");
}

/* ================================================================================================================================ */
/* P5: the fuzz and the work bombs                                                                                                  */
/* ================================================================================================================================ */
static uint32_t g_rng = 0x1234567u;
static uint32_t rnd(void)
{
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return g_rng;
}

static void png_fix_crcs(uint8_t *p, size_t n)
{
    size_t pos = 8;
    while (pos + 12 <= n) {
        uint32_t len = ((uint32_t)p[pos] << 24) | ((uint32_t)p[pos + 1] << 16) | ((uint32_t)p[pos + 2] << 8) | p[pos + 3];
        uint32_t c;
        if (len > n - pos - 12)
            break;
        c = pb_crc32(0, p + pos + 4, (size_t)len + 4u);
        p[pos + 8 + len] = (uint8_t)(c >> 24);
        p[pos + 9 + len] = (uint8_t)(c >> 16);
        p[pos + 10 + len] = (uint8_t)(c >> 8);
        p[pos + 11 + len] = (uint8_t)c;
        pos += 12u + len;
    }
}

static size_t mutate(uint8_t *m, size_t n, size_t cap, uint32_t family)
{
    uint32_t ops = 1 + rnd() % 4, k;
    for (k = 0; k < ops && n > 0; k++) {
        uint32_t op = rnd() % 10;
        size_t at = rnd() % n;
        if (family == 3 && n > 64 && rnd() % 2)
            at = rnd() % (n < 400 ? n : 400);      /* the PVMX index */
        switch (op) {
        case 0: case 1: case 2:
            m[at] ^= (uint8_t)(1u << (rnd() % 8));
            break;
        case 3: case 4:
            m[at] = (uint8_t)rnd();
            break;
        case 5:
            m[at] = (uint8_t)(rnd() % 2 ? 0xFF : 0x00);
            break;
        case 6:
            if (n + 1 <= cap) {
                memmove(m + at + 1, m + at, n - at);
                m[at] = (uint8_t)rnd();
                n++;
            }
            break;
        case 7:
            memmove(m + at, m + at + 1, n - at - 1);
            n--;
            break;
        case 8:
            n = at + 1;
            break;
        default: {
            size_t len = 1 + rnd() % 16, src = rnd() % n;
            if (src + len <= n && at + len <= n)
                memmove(m + at, m + src, len);
            break;
        }
        }
    }
    if (family == 0 && rnd() % 2)
        png_fix_crcs(m, n);
    return n;
}

static void fuzz_one(uint32_t family, const uint8_t *b, size_t n, double *worst)
{
    double t0 = now_ms(), dt;
    sa1p_error e;
    memset(&e, 0, sizeof e);
    if (family == 3 || family == 4 || family == 5) {
        pb_buf out;
        pb_init(&out);
        if (family == 4 && sa1p_sniff(b, (uint32_t)n) == SA1P_KIND_PVR) {
            sa1p_image im;
            uint64_t budget = SA1P_PIXELS_MAX;
            if (sa1p_decode(&g_mh, b, (uint32_t)n, &budget, &im, &e) == SA1_OK)
                sa1p_image_free(&g_mh, &im);
        } else {
            (void)decode_archive(b, n, &out, &e);
        }
        pb_free(&out);
    } else {
        sa1p_image im;
        uint64_t budget = SA1P_PIXELS_MAX;
        if (sa1p_decode(&g_mh, b, (uint32_t)n, &budget, &im, &e) == SA1_OK)
            sa1p_image_free(&g_mh, &im);
    }
    dt = now_ms() - t0;
    if (dt > *worst)
        *worst = dt;
}

static const char *const k_family[6] = { "PNG", "JPEG", "DDS", "PVMX", "PVM / PVR", "PRS" };
static const char *const k_seeds[6][6] = {
    { "png_t6_d8_i0_13x7", "png_t3_d4_i1_33x17", "png_t0_d16_i1_13x7", "png_t2_d8_i0_33x17", "png_t4_d16_i0_13x7", "inflate_fixed_ok" },
    { "jpeg_base_420", "jpeg_prog_420", "jpeg_restart_444", "jpeg_prog_restart_422", "jpeg_base_grey", "jpeg_prog_411" },
    { "dds_dxt1_8x8", "dds_dxt5_6x5", "dds_dxt3_8x8", "dds_a8r8g8b8", "dds_a8l8", "dds_r5g6b5" },
    { "pvmx_order_123", "pvmx_order_321", "pvmx_names", "pvmx_order_231", NULL, NULL },
    { "pvm_three", "pvr_twiddled_1555_gbix", "pvr_vq_4444", "pvr_rect_565", NULL, NULL },
    { "prs_pvm_three", NULL, NULL, NULL, NULL, NULL },
};

static void test_fuzz(uint32_t per_family)
{
    guard g;
    uint32_t f;
    uint8_t *m = (uint8_t *)malloc(1u << 20);
    guard_init(&g, 1u << 20);
    for (f = 0; f < 6; f++) {
        uint8_t *seed[6];
        size_t sn[6];
        uint32_t ns = 0, i;
        double worst = 0.0, worst_cut = 0.0, t0 = now_ms();
        long live0 = g_live;
        for (i = 0; i < 6 && k_seeds[f][i]; i++) {
            seed[ns] = corpus_file(k_seeds[f][i], ".bin", &sn[ns]);
            CHECK(seed[ns] != NULL, "P5 no seed %s", k_seeds[f][i]);
            if (seed[ns])
                ns++;
        }
        if (!ns)
            continue;
        for (i = 0; i < per_family; i++) {
            uint32_t s = rnd() % ns;
            size_t n;
            const uint8_t *p;
            if (sn[s] > (1u << 20) - 64)
                continue;
            memcpy(m, seed[s], sn[s]);
            n = mutate(m, sn[s], (1u << 20) - 64, f);
            p = guard_put(&g, m, n, 1);
            fuzz_one(f, p, n, &worst);
            p = guard_put(&g, m, n, 0);
            fuzz_one(f, p, n, &worst);
            /* RS2.8: the check's reads within a buffer cut short, the no-access page at the cut */
            if (n > 1) {
                size_t cut = 1 + rnd() % (n - 1);
                sa1p_head hd;
                sa1p_error e;
                double c0 = now_ms(), dc;
                p = guard_put(&g, m, cut, 1);
                memset(&e, 0, sizeof e);
                if (f == 3) {
                    static sa1p_pvmx_entry ents[SA1P_PVMX_ENTRIES_MAX];
                    uint32_t cnt, complete;
                    (void)sa1p_pvmx_parse(p, (uint32_t)cut, n, ents, SA1P_PVMX_ENTRIES_MAX, &cnt, &complete, &e);
                } else {
                    (void)sa1p_header(p, (uint32_t)cut, &hd, &e);
                }
                dc = now_ms() - c0;
                if (dc > worst_cut)
                    worst_cut = dc;
            }
        }
        CHECK(g_live == live0, "P5 %s: %ld allocations not given back", k_family[f], g_live - live0);
        CHECK(worst < 50.0, "P5 %s: the slowest mutant took %.2f ms (50 at most)", k_family[f], worst);
        printf("P5 fuzz %s: %u mutants x 2 guard placements + a cut check buffer, %.1f s, the slowest %.3f ms (cut %.3f ms), no fault, no leak\n",
               k_family[f], (unsigned)per_family, (now_ms() - t0) / 1000.0, worst, worst_cut);
        for (i = 0; i < ns; i++)
            free(seed[i]);
    }
    free(m);
}

static void bomb(const char *what, const pb_buf *b, double limit_ms, int expect_ok)
{
    sa1p_image im;
    sa1p_error e;
    uint64_t budget = SA1P_PIXELS_MAX;
    double t0 = now_ms(), dt;
    sa1_status st;
    memset(&e, 0, sizeof e);
    st = sa1p_decode(&g_mh, b->p, (uint32_t)b->n, &budget, &im, &e);
    dt = now_ms() - t0;
    if (st == SA1_OK)
        sa1p_image_free(&g_mh, &im);
    CHECK(expect_ok ? st == SA1_OK : st != SA1_OK, "P5 bomb %s: %s (%s)", what, sa1_status_string(st), e.text);
    CHECK(dt < limit_ms, "P5 bomb %s: %.1f ms (%.0f at most)", what, dt, limit_ms);
    printf("P5 bomb %s: %u bytes, %s in %.1f ms\n", what, (unsigned)b->n, st == SA1_OK ? "decoded" : e.text, dt);
}

static void test_bombs(void)
{
    pb_buf b;
    pb_init(&b);
    pb_png(&b, 4096, 4096, 6, 16, 0, PB_Z_ZEROS, 0, 0);
    bomb("a 4096 x 4096 PNG at 16 bits (RGBA)", &b, 1000.0, 1);
    pb_free(&b);
    pb_init(&b);
    pb_png(&b, 2048, 2048, 6, 16, 1, PB_Z_ZEROS, 0, 0);
    bomb("a 2048 x 2048 Adam7 PNG at 16 bits", &b, 1000.0, 1);
    pb_free(&b);
    pb_init(&b);
    pb_jpeg_prog(&b, 2048, 2048, 0, 63);
    bomb("64 progressive scans (2048 x 2048, DC)", &b, 1000.0, 1);
    pb_free(&b);
    pb_init(&b);
    pb_jpeg_prog(&b, 2048, 2048, 1, 13);
    CHECK(b.n <= SA1P_FILE_MAX, "P5 the AC bomb is %u bytes", (unsigned)b.n);
    bomb("15 progressive scans, every coefficient refined (2048 x 2048)", &b, 1000.0, 1);
    pb_free(&b);
    {
        /* empty stored blocks: a stream of a million */
        static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
        pb_buf z;
        uint32_t i, c;
        pb_init(&z);
        pb_u8(&z, 0x78);
        pb_u8(&z, 0x01);
        for (i = 0; i < 1000000u; i++) {
            pb_u8(&z, 0);
            pb_le16(&z, 0);
            pb_le16(&z, 0xFFFF);
        }
        pb_bytes(&b, sig, 8);
        {
            uint8_t ihdr[17] = { 'I', 'H', 'D', 'R', 0, 0, 0, 8, 0, 0, 0, 8, 8, 2, 0, 0, 0 };
            pb_be32(&b, 13);
            pb_bytes(&b, ihdr, 17);
            pb_be32(&b, pb_crc32(0, ihdr, 17));
        }
        pb_be32(&b, (uint32_t)z.n);
        c = (uint32_t)b.n;
        pb_bytes(&b, "IDAT", 4);
        pb_bytes(&b, z.p, z.n);
        pb_be32(&b, pb_crc32(0, b.p + c, z.n + 4));
        pb_be32(&b, 0);
        pb_bytes(&b, "IEND", 4);
        pb_be32(&b, pb_crc32(0, (const uint8_t *)"IEND", 4));
        bomb("a million empty stored blocks", &b, 1000.0, 0);
        pb_free(&z);
        pb_free(&b);
    }
}

/* ================================================================================================================================ */
/* P7: the self-test                                                                                                                */
/* ================================================================================================================================ */
static void test_selftest(void)
{
    char line[200];
    sa1_status st = sa1_skin_pictures_selftest(line, sizeof line);
    sa1p_sample copy[sizeof k_sa1p_samples / sizeof k_sa1p_samples[0]];
    unsigned i;
    CHECK(st == SA1_OK, "P7 the self-test: %s", line);
    CHECK(strcmp(line, "PNG ok, JPEG ok, DDS ok, PVMX ok, PVM ok, PRS ok, checkerboard ok") == 0, "P7 the self-test's line: \"%s\"", line);
    printf("P7 self-test: %s\n", line);
    for (i = 0; i < sizeof copy / sizeof copy[0]; i++) {
        char want_[64];
        memcpy(copy, k_sa1p_samples, sizeof copy);
        copy[i].crc ^= 1u;
        st = sa1p_selftest_samples(copy, (uint32_t)(sizeof copy / sizeof copy[0]), line, sizeof line);
        snprintf(want_, sizeof want_, "%s failed (%s", copy[i].family, copy[i].label);
        CHECK(st != SA1_OK && strncmp(line, want_, strlen(want_)) == 0, "P7 a changed constant of sample %u: \"%s\"", i, line);
    }
}

/* ================================================================================================================================ */
/* SP1: a file skin's sources and sets against the disc (and its fills, positions, caps)                                            */
/* ================================================================================================================================ */
typedef struct disc_set {
    uint32_t archive, n;
    uint32_t gbix[512];
    char name[512][32];
    uint32_t mean[512][3];
} disc_set;
static disc_set g_disc[3];
static uint32_t g_sup[512], g_nsup;     /* SUPERSONIC textures whose global index is not one of SONIC's (they share some on the disc) */

static int disc_sets(void)
{
    static const char *const names[3] = { "SONIC", "SUPERSONIC", "CON_REGULAR" };
    uint32_t a, s, i;
    for (s = 0; s < 3; s++) {
        g_disc[s].n = 0;
        for (a = 0; a < 16; a++) {
            const char *nm = NULL;
            uint32_t n = 0;
            if (sa1_texture_archive(g_ctx, SA1_CHAR_SONIC, a, &nm, &n) != SA1_OK)
                break;
            if (nm && strcmp(nm, names[s]) == 0) {
                g_disc[s].archive = a;
                g_disc[s].n = n > 512 ? 512 : n;
                for (i = 0; i < g_disc[s].n; i++) {
                    sa1_texture_info ti;
                    uint64_t sum[3] = { 0, 0, 0 }, k, np;
                    memset(&ti, 0, sizeof ti);
                    ti.struct_size = sizeof ti;
                    if (sa1_texture_get(g_ctx, SA1_CHAR_SONIC, a, i, &ti) != SA1_OK)
                        continue;
                    g_disc[s].gbix[i] = ti.global_index;
                    snprintf(g_disc[s].name[i], 32, "%s", ti.name ? ti.name : "");
                    np = (uint64_t)ti.width * ti.height;
                    for (k = 0; ti.rgba && k < np; k++) {
                        sum[0] += ti.rgba[4 * k];
                        sum[1] += ti.rgba[4 * k + 1];
                        sum[2] += ti.rgba[4 * k + 2];
                    }
                    for (k = 0; k < 3; k++)
                        g_disc[s].mean[i][k] = np ? (uint32_t)(sum[k] / np) : 0u;
                }
                break;
            }
        }
    }
    g_nsup = 0;
    for (i = 0; i < g_disc[1].n; i++) {
        uint32_t j, shared = 0;
        for (j = 0; j < g_disc[0].n; j++)
            shared |= g_disc[0].gbix[j] == g_disc[1].gbix[i];
        if (!shared)
            g_sup[g_nsup++] = i;
    }
    printf("SP1 the disc's sets (read at run time): SONIC %u, SUPERSONIC %u (%u of them not SONIC's), CON_REGULAR %u textures\n",
           (unsigned)g_disc[0].n, (unsigned)g_disc[1].n, (unsigned)g_nsup, (unsigned)g_disc[2].n);
    return g_disc[0].n > 8 && g_nsup >= 8 && g_disc[2].n > 12;
}

/* a PVMX of n flat PNG entries: entry i's global index gbix[i], its colour col[i] */
static void flat_pvmx(pb_buf *out, uint32_t n, const uint32_t *gbix, const uint8_t (*col)[4], uint32_t side)
{
    pb_buf pngs[64];
    const uint8_t *ptr[64];
    size_t len[64];
    uint32_t i;
    for (i = 0; i < n; i++) {
        pb_init(&pngs[i]);
        pb_png_flat(&pngs[i], side, side, col[i]);
        ptr[i] = pngs[i].p;
        len[i] = pngs[i].n;
    }
    pb_pvmx_list(out, n, ptr, len, gbix);
    for (i = 0; i < n; i++)
        pb_free(&pngs[i]);
}

typedef struct sp_desc {
    sa1_skin_file_desc fd;
    sa1_skin_pic_src src[600];
    pb_buf bufs[600];
    uint32_t n;
    sa1k_pics_need need;
} sp_desc;

static void sp_init(sp_desc *d)
{
    memset(d, 0, sizeof *d);
    d->fd.struct_size = sizeof d->fd;
    d->fd.pics = d->src;
    d->fd.pic_max = 1024;
}

static void sp_free(sp_desc *d)
{
    uint32_t i;
    for (i = 0; i < d->n; i++)
        pb_free(&d->bufs[i]);
}

static sa1_skin_pic_src *sp_add(sp_desc *d, uint32_t kind, uint32_t set, const char *name, pb_buf *b)
{
    sa1_skin_pic_src *s = &d->src[d->n];
    memset(s, 0, sizeof *s);
    s->kind = kind;
    s->set = set;
    s->name = name;
    s->gbix = 0xFFFFFFFFu;
    if (b) {
        d->bufs[d->n] = *b;
        s->bytes = b->p;
        s->size = (uint32_t)b->n;
        s->file_size = (uint32_t)b->n;
        pb_init(b);
    }
    d->n++;
    d->fd.num_pics = d->n;
    return s;
}

static void use(sp_desc *d, uint32_t set, uint32_t n)
{
    d->need.used[set][n >> 3] = (uint8_t)(d->need.used[set][n >> 3] | (1u << (n & 7u)));
}

static sa1_skin_report g_rep;

static void test_sp1(void)
{
    sp_desc *d = (sp_desc *)calloc(1, sizeof *d);
    sa1_status st;
    sa1k_pics *pk;
    uint32_t i, gb[64];
    uint8_t col[64][4];
    pb_buf b;
    if (!disc_sets()) {
        CHECK(0, "SP1: the disc's SONIC / SUPERSONIC / CON_REGULAR are not loaded");
        free(d);
        return;
    }
    /* 1. by measure, the half rule, and SUPER */
    sp_init(d);
    for (i = 0; i < 8; i++) {
        gb[i] = i < 4 ? g_disc[0].gbix[i] : 0x7F000000u + i;      /* 4 of 8: exactly half */
        col[i][0] = col[i][1] = col[i][2] = (uint8_t)(i * 20);
        col[i][3] = 255;
    }
    pb_init(&b);
    flat_pvmx(&b, 8, gb, (const uint8_t (*)[4])col, 4);
    sp_add(d, SA1_SKIN_PIC_ARCHIVE, SA1_SKIN_SET_AUTO, "textures/half.pvmx", &b);
    for (i = 0; i < 8; i++)
        gb[i] = i < 3 ? g_disc[0].gbix[i] : 0x7E000000u + i;      /* 3 of 8: under half */
    pb_init(&b);
    flat_pvmx(&b, 8, gb, (const uint8_t (*)[4])col, 4);
    sp_add(d, SA1_SKIN_PIC_ARCHIVE, SA1_SKIN_SET_AUTO, "textures/under.pvmx", &b);
    for (i = 0; i < 8; i++)
        gb[i] = g_disc[1].gbix[g_sup[i]];
    pb_init(&b);
    flat_pvmx(&b, 8, gb, (const uint8_t (*)[4])col, 4);
    sp_add(d, SA1_SKIN_PIC_ARCHIVE, SA1_SKIN_SET_AUTO, "textures/super.pvmx", &b);
    use(d, SA1_SKIN_SET_BASE, 0);
    use(d, SA1_SKIN_SET_BASE, 3);
    use(d, SA1_SKIN_SET_SUPER, 1);
    use(d, SA1_SKIN_SET_SUPER, 9);
    d->need.super_drawn = 1;
    memset(&g_rep, 0, sizeof g_rep);
    st = sa1k_pics_check(g_ctx, 0, &d->fd, &d->need, &g_rep);
    CHECK(st == SA1_OK, "SP1.1 check: %s", sa1_status_string(st));
    CHECK(g_rep.num_srcs == 3, "SP1.1 sources %u", (unsigned)g_rep.num_srcs);
    CHECK(g_rep.src[0].set == SA1_SKIN_SET_BASE && g_rep.src[0].how == SA1K_HOW_MEASURE && g_rep.src[0].score[0] == 4,
          "SP1.1 half: set %u how %u score %u", g_rep.src[0].set, g_rep.src[0].how, g_rep.src[0].score[0]);
    CHECK(g_rep.src[1].how == SA1K_HOW_NONE && g_rep.src[1].set == 0xFF, "SP1.1 under half: set %u how %u", g_rep.src[1].set, g_rep.src[1].how);
    CHECK(g_rep.src[2].set == SA1_SKIN_SET_SUPER && g_rep.src[2].how == SA1K_HOW_MEASURE && g_rep.src[2].score[1] == 8,
          "SP1.1 super: set %u how %u scores %u %u %u", g_rep.src[2].set, g_rep.src[2].how, g_rep.src[2].score[0], g_rep.src[2].score[1], g_rep.src[2].score[2]);
    CHECK(g_rep.num_pics == 4 && g_rep.pic[0].set == 0 && g_rep.pic[0].number == 0 && g_rep.pic[1].number == 3 && g_rep.pic[2].set == 1 &&
          g_rep.pic[2].number == 1 && g_rep.pic[3].number == 9,
          "SP1.1 dense positions: %u", (unsigned)g_rep.num_pics);
    CHECK(g_rep.pic[3].status == SA1K_PIC_NO_ENTRY && g_rep.pic[0].status == SA1K_PIC_OK, "SP1.1 statuses %u %u", g_rep.pic[3].status,
          g_rep.pic[0].status);
    st = sa1k_pics_make(g_ctx, 0, &d->fd, &d->need, &g_rep, &pk);
    CHECK(st == SA1_OK, "SP1.1 make: %s", sa1_status_string(st));
    if (st == SA1_OK) {
        const sa1_archive *ar = sa1k_pics_archive(pk);
        CHECK(ar->num_textures == 4, "SP1.1 archive of %u", (unsigned)ar->num_textures);
        CHECK(sa1k_pics_position(pk, 0, 3) == 1 && sa1k_pics_position(pk, 1, 9) == 3 && sa1k_pics_position(pk, 0, 1) == -1 &&
              sa1k_pics_position(pk, 0, 300) == -1, "SP1.1 the resolve");
        CHECK(strcmp(ar->tex[1].name, "s0n3") == 0 && strcmp(ar->tex[3].name, "s1n9_missing") == 0 && ar->tex[3].width == 64,
              "SP1.1 names %s %s", ar->tex[1].name, ar->tex[3].name);
        CHECK(ar->tex[1].rgba[0] == 60 && ar->tex[1].width == 4, "SP1.1 picture 3 painted (%u)", ar->tex[1].rgba[0]);
        sa1k_pics_free(g_ctx, pk);
    }
    /* SUPER without a source of its own uses BASE's positions */
    d->src[2].set = SA1_SKIN_SET_AUTO;
    d->fd.num_pics = 2;
    st = sa1k_pics_make(g_ctx, 0, &d->fd, &d->need, &g_rep, &pk);
    CHECK(st == SA1_OK, "SP1.1b make: %s", sa1_status_string(st));
    if (st == SA1_OK) {
        CHECK(sa1k_pics_position(pk, 1, 1) == sa1k_pics_position(pk, 0, 1) && sa1k_pics_position(pk, 0, 1) >= 0 &&
              sa1k_pics_archive(pk)->num_textures == 4, "SP1.1b SUPER -> BASE");
        sa1k_pics_free(g_ctx, pk);
    }
    sp_free(d);

    /* 2. two candidates: provisional at the check, the colour pick at first use; named beats both; the owner's choice */
    sp_init(d);
    for (i = 0; i < 8; i++) {
        gb[i] = g_disc[0].gbix[i];
        col[i][0] = (uint8_t)(255 - g_disc[0].mean[i][0]);
        col[i][1] = (uint8_t)(255 - g_disc[0].mean[i][1]);
        col[i][2] = (uint8_t)(255 - g_disc[0].mean[i][2]);
        col[i][3] = 255;
    }
    pb_init(&b);
    flat_pvmx(&b, 8, gb, (const uint8_t (*)[4])col, 4);
    sp_add(d, SA1_SKIN_PIC_ARCHIVE, SA1_SKIN_SET_AUTO, "textures/a_far.pvmx", &b);
    for (i = 0; i < 8; i++) {
        col[i][0] = (uint8_t)g_disc[0].mean[i][0];
        col[i][1] = (uint8_t)g_disc[0].mean[i][1];
        col[i][2] = (uint8_t)g_disc[0].mean[i][2];
    }
    pb_init(&b);
    flat_pvmx(&b, 8, gb, (const uint8_t (*)[4])col, 4);
    sp_add(d, SA1_SKIN_PIC_ARCHIVE, SA1_SKIN_SET_AUTO, "textures/b_near.pvmx", &b);
    use(d, SA1_SKIN_SET_BASE, 2);
    st = sa1k_pics_check(g_ctx, 0, &d->fd, &d->need, &g_rep);
    CHECK(st == SA1_OK && g_rep.src[0].how == SA1K_HOW_CANDIDATE && g_rep.src[1].how == SA1K_HOW_CANDIDATE && g_rep.pic[0].source == 0,
          "SP1.2 the check lists both, the first serves until the pick (%u %u, source %u)", g_rep.src[0].how, g_rep.src[1].how, g_rep.pic[0].source);
    st = sa1k_pics_make(g_ctx, 0, &d->fd, &d->need, &g_rep, &pk);
    CHECK(st == SA1_OK && g_rep.src[1].how == SA1K_HOW_COLOUR && g_rep.src[0].how == SA1K_HOW_CANDIDATE && g_rep.pic[0].source == 1 &&
          g_rep.src[1].colour < g_rep.src[0].colour && g_rep.src[1].colour <= 10,
          "SP1.2 the pick by colour: how %u / %u, colours %u / %u, source %u", g_rep.src[0].how, g_rep.src[1].how, g_rep.src[0].colour,
          g_rep.src[1].colour, g_rep.pic[0].source);
    printf("SP1.2 colour distances x 10: far %u, near %u\n", g_rep.src[0].colour, g_rep.src[1].colour);
    if (st == SA1_OK)
        sa1k_pics_free(g_ctx, pk);
    /* ties by the host's order: the same colours */
    d->bufs[1].n = d->bufs[0].n;
    memcpy(d->bufs[1].p, d->bufs[0].p, d->bufs[0].n);
    d->src[1].size = d->src[1].file_size = (uint32_t)d->bufs[0].n;
    st = sa1k_pics_make(g_ctx, 0, &d->fd, &d->need, &g_rep, &pk);
    CHECK(st == SA1_OK && g_rep.src[0].how == SA1K_HOW_COLOUR && g_rep.pic[0].source == 0, "SP1.2 a tie goes by the host's order (%u)",
          g_rep.src[0].how);
    if (st == SA1_OK)
        sa1k_pics_free(g_ctx, pk);
    /* named beats measured; another name is the owner's choice */
    pb_init(&b);
    flat_pvmx(&b, 8, gb, (const uint8_t (*)[4])col, 4);
    sp_add(d, SA1_SKIN_PIC_ARCHIVE, SA1_SKIN_SET_BASE, "textures/SONIC.PVMX", &b);
    st = sa1k_pics_check(g_ctx, 0, &d->fd, &d->need, &g_rep);
    CHECK(st == SA1_OK && g_rep.src[2].how == SA1K_HOW_NAMED && g_rep.src[2].set == 0 && g_rep.pic[0].source == 2 &&
          g_rep.src[0].how == SA1K_HOW_CANDIDATE, "SP1.2 named (how %u, source %u)", g_rep.src[2].how, g_rep.pic[0].source);
    d->src[2].name = "textures/my_pick.pvmx";
    st = sa1k_pics_check(g_ctx, 0, &d->fd, &d->need, &g_rep);
    CHECK(st == SA1_OK && g_rep.src[2].how == SA1K_HOW_CHOSEN && g_rep.pic[0].source == 2, "SP1.2 the owner's choice (how %u)", g_rep.src[2].how);
    sp_free(d);

    /* 3. the HUD entry by the lives icon's global index; names when a source has no global index */
    sp_init(d);
    for (i = 0; i < 3; i++) {
        gb[i] = i == 1 ? g_disc[2].gbix[12] : 0x7D000000u + i;
        col[i][0] = col[i][1] = col[i][2] = (uint8_t)(40 + i);
        col[i][3] = 255;
    }
    pb_init(&b);
    flat_pvmx(&b, 3, gb, (const uint8_t (*)[4])col, 8);
    sp_add(d, SA1_SKIN_PIC_ARCHIVE, SA1_SKIN_SET_AUTO, "textures/gui.pvmx", &b);
    {
        /* a PVM with no global index whose entry names are SONIC's own (read from the disc in memory now) */
        pb_buf ch[8];
        const uint8_t *cp[8];
        size_t cl[8];
        const char *nm[8];
        for (i = 0; i < 8; i++) {
            pb_init(&ch[i]);
            pb_pvrt(&ch[i], 8, 8);
            cp[i] = ch[i].p;
            cl[i] = ch[i].n;
            nm[i] = g_disc[0].name[i];
        }
        pb_init(&b);
        pb_pvm(&b, 8, cp, cl, nm, NULL);
        for (i = 0; i < 8; i++)
            pb_free(&ch[i]);
        sp_add(d, SA1_SKIN_PIC_ARCHIVE, SA1_SKIN_SET_AUTO, "system/body.pvm", &b);
    }
    use(d, SA1_SKIN_SET_BASE, 1);
    d->fd.life_icon = 1;
    st = sa1k_pics_make(g_ctx, 0, &d->fd, &d->need, &g_rep, &pk);
    CHECK(st == SA1_OK, "SP1.3 make: %s", sa1_status_string(st));
    if (st == SA1_OK) {
        int32_t hp = sa1k_pics_position(pk, SA1_SKIN_SET_HUD, 0);
        CHECK(hp == 1 && g_rep.pic[1].set == 2 && g_rep.pic[1].entry == 1 && g_rep.pic[1].status == SA1K_PIC_OK &&
              sa1k_pics_archive(pk)->tex[1].rgba[0] == 41, "SP1.3 the HUD entry (position %d, entry %u)", (int)hp, g_rep.pic[1].entry);
        CHECK(g_rep.src[1].by_names == 1 && g_rep.src[1].set == 0 && g_rep.src[1].score[0] == 8 && g_rep.src[1].how == SA1K_HOW_MEASURE,
              "SP1.3 by names: by_names %u set %u score %u how %u", g_rep.src[1].by_names, g_rep.src[1].set, g_rep.src[1].score[0],
              g_rep.src[1].how);
        CHECK(g_rep.pic[0].format == SA1K_FMT_PVR && g_rep.pic[0].status == SA1K_PIC_OK, "SP1.3 a PVM entry decoded (%u)", g_rep.pic[0].format);
        sa1k_pics_free(g_ctx, pk);
    }
    sp_free(d);

    /* 4. the prefix rule for SUPER, and "no comparable entry" */
    sp_init(d);
    for (i = 0; i < 8; i++) {
        gb[i] = g_disc[0].gbix[i];
        col[i][0] = (uint8_t)g_disc[0].mean[i][0];
        col[i][1] = (uint8_t)g_disc[0].mean[i][1];
        col[i][2] = (uint8_t)g_disc[0].mean[i][2];
        col[i][3] = 255;
    }
    pb_init(&b);
    flat_pvmx(&b, 8, gb, (const uint8_t (*)[4])col, 4);
    sp_add(d, SA1_SKIN_PIC_ARCHIVE, SA1_SKIN_SET_AUTO, "textures/aa_sonic.pvmx", &b);
    {
        const char *names[3] = { "textures/aa_super.pvmx", "textures/aa_hyper.pvmx", "textures/bb_super.pvmx" };
        int offs[3] = { 120, 30, 0 };
        uint32_t k;
        for (k = 0; k < 3; k++) {
            for (i = 0; i < 8; i++) {
                uint32_t t = g_sup[i];
                gb[i] = g_disc[1].gbix[t];
                col[i][0] = (uint8_t)((g_disc[1].mean[t][0] + (uint32_t)offs[k]) % 256u);
                col[i][1] = (uint8_t)g_disc[1].mean[t][1];
                col[i][2] = (uint8_t)g_disc[1].mean[t][2];
            }
            pb_init(&b);
            flat_pvmx(&b, 8, gb, (const uint8_t (*)[4])col, 4);
            sp_add(d, SA1_SKIN_PIC_ARCHIVE, SA1_SKIN_SET_AUTO, names[k], &b);
        }
    }
    use(d, SA1_SKIN_SET_BASE, 0);
    use(d, SA1_SKIN_SET_SUPER, 0);
    d->need.super_drawn = 1;
    st = sa1k_pics_make(g_ctx, 0, &d->fd, &d->need, &g_rep, &pk);
    CHECK(st == SA1_OK, "SP1.4 make: %s", sa1_status_string(st));
    if (st == SA1_OK) {
        CHECK(g_rep.src[2].how == SA1K_HOW_COLOUR && g_rep.src[1].how == SA1K_HOW_CANDIDATE && g_rep.src[3].how == SA1K_HOW_CANDIDATE &&
              g_rep.src[3].colour == 0xFFFF && g_rep.pic[1].source == 2,
              "SP1.4 the Super pick in BASE's style: how %u %u %u, colours %u %u %u, source %u", g_rep.src[1].how, g_rep.src[2].how,
              g_rep.src[3].how, g_rep.src[1].colour, g_rep.src[2].colour, g_rep.src[3].colour, g_rep.pic[1].source);
        sa1k_pics_free(g_ctx, pk);
    }
    sp_free(d);
    sp_init(d);
    {
        /* two candidates by names (no global index): no comparable entry: the first by name serves */
        uint32_t k;
        for (k = 0; k < 2; k++) {
            pb_buf ch[8];
            const uint8_t *cp[8];
            size_t cl[8];
            const char *nm[8];
            for (i = 0; i < 8; i++) {
                pb_init(&ch[i]);
                pb_pvrt(&ch[i], 8, 8);
                cp[i] = ch[i].p;
                cl[i] = ch[i].n;
                nm[i] = g_disc[0].name[i];
            }
            pb_init(&b);
            pb_pvm(&b, 8, cp, cl, nm, NULL);
            for (i = 0; i < 8; i++)
                pb_free(&ch[i]);
            sp_add(d, SA1_SKIN_PIC_ARCHIVE, SA1_SKIN_SET_AUTO, k ? "system/b.pvm" : "system/a.pvm", &b);
        }
        use(d, SA1_SKIN_SET_BASE, 0);
        st = sa1k_pics_make(g_ctx, 0, &d->fd, &d->need, &g_rep, &pk);
        CHECK(st == SA1_OK && g_rep.src[0].how == SA1K_HOW_MEASURE && g_rep.pic[0].source == 0 && g_rep.src[0].colour == 0xFFFF,
              "SP1.4b no comparable entry: how %u source %u colour %u", g_rep.src[0].how, g_rep.pic[0].source, g_rep.src[0].colour);
        if (st == SA1_OK)
            sa1k_pics_free(g_ctx, pk);
    }
    sp_free(d);

    /* 5. the fills: checkerboard, white, Sonic's own by global index, then by number; an index.txt line whose file is not there */
    {
        uint32_t mode;
        for (mode = 0; mode < 3; mode++) {
            sa1_skin_pic_src *s;
            sp_init(d);
            s = sp_add(d, SA1_SKIN_PIC_SINGLE, SA1_SKIN_SET_BASE, "textures/a/5.png", NULL);
            s->number = 1;
            s->group = 1;
            s->gbix = g_disc[0].gbix[5];        /* the line's global index: the file is not there */
            use(d, SA1_SKIN_SET_BASE, 1);
            use(d, SA1_SKIN_SET_BASE, 7);
            d->fd.missing = mode;
            st = sa1k_pics_make(g_ctx, 0, &d->fd, &d->need, &g_rep, &pk);
            CHECK(st == SA1_OK, "SP1.5 make: %s", sa1_status_string(st));
            if (st == SA1_OK) {
                const sa1_archive *ar = sa1k_pics_archive(pk);
                sa1_texture_info t5, t7;
                memset(&t5, 0, sizeof t5);
                memset(&t7, 0, sizeof t7);
                t5.struct_size = t7.struct_size = sizeof t5;
                sa1_texture_get(g_ctx, SA1_CHAR_SONIC, g_disc[0].archive, 5, &t5);
                sa1_texture_get(g_ctx, SA1_CHAR_SONIC, g_disc[0].archive, 7, &t7);
                CHECK(g_rep.pic[0].status == SA1K_PIC_NO_ENTRY && g_rep.pic[0].why == SA1K_WHY_NOT_THERE && g_rep.pic[1].status == SA1K_PIC_NO_ENTRY,
                      "SP1.5 statuses %u/%u %u", g_rep.pic[0].status, g_rep.pic[0].why, g_rep.pic[1].status);
                if (mode == 0) {
                    uint8_t px[64 * 64 * 4];
                    sa1p_checker(px);
                    CHECK(ar->tex[0].width == 64 && memcmp(ar->tex[0].rgba, px, sizeof px) == 0 && strcmp(ar->tex[0].name, "s0n1_missing") == 0 &&
                          g_rep.pic[0].fill == 0, "SP1.5 the checkerboard (%s)", ar->tex[0].name);
                } else if (mode == 1) {
                    CHECK(ar->tex[0].width == 8 && ar->tex[0].rgba[5] == 255 && strcmp(ar->tex[0].name, "s0n1_white") == 0 && g_rep.pic[0].fill == 1,
                          "SP1.5 white (%s)", ar->tex[0].name);
                } else {
                    CHECK(ar->tex[0].width == t5.width && memcmp(ar->tex[0].rgba, t5.rgba, (size_t)t5.width * t5.height * 4u) == 0 &&
                          strcmp(ar->tex[0].name, "s0n1_sonic") == 0, "SP1.5 Sonic's own by global index (%s)", ar->tex[0].name);
                    CHECK(ar->tex[1].width == t7.width && memcmp(ar->tex[1].rgba, t7.rgba, (size_t)t7.width * t7.height * 4u) == 0,
                          "SP1.5 Sonic's own by number");
                }
                CHECK(sa1k_pics_alpha(pk, 0) == SA1_TEXALPHA_NONE || mode == 2, "SP1.5 the fill is opaque");
                sa1k_pics_free(g_ctx, pk);
            }
            sp_free(d);
        }
    }

    /* 6. more than 128 numbers (N5), archives over their caps, the 64 MiB total, a partial file at first use */
    sp_init(d);
    for (i = 0; i < 140; i++)
        use(d, SA1_SKIN_SET_BASE, i);
    st = sa1k_pics_check(g_ctx, 0, &d->fd, &d->need, &g_rep);
    CHECK(st == SA1_OK && g_rep.num_pics == SA1_SKIN_TEX_MAX, "SP1.6 positions past 128: %u", (unsigned)g_rep.num_pics);
    sp_free(d);
    sp_init(d);
    {
        sa1_skin_pic_src *s;
        pb_init(&b);
        pb_bytes(&b, "PVMX\x01", 5);
        s = sp_add(d, SA1_SKIN_PIC_ARCHIVE, SA1_SKIN_SET_BASE, "textures/SONIC.pvmx", &b);
        s->file_size = SA1_SKIN_PIC_ARCHIVE_MAX + 1u;
        use(d, SA1_SKIN_SET_BASE, 0);
        st = sa1k_pics_check(g_ctx, 0, &d->fd, &d->need, &g_rep);
        CHECK(st == SA1_OK && g_rep.src[0].fault == SA1_SKIN_FAULT_FILES && g_rep.pic[0].status != SA1K_PIC_OK,
              "SP1.6 an archive of 32 MiB + 1: fault %u, status %u", g_rep.src[0].fault, g_rep.pic[0].status);
        s->file_size = 5;
        for (i = 0; i < 3; i++) {
            sa1_skin_pic_src *t;
            pb_init(&b);
            pb_bytes(&b, "PVMX\x01", 5);
            t = sp_add(d, SA1_SKIN_PIC_ARCHIVE, SA1_SKIN_SET_AUTO, "textures/big.pvmx", &b);
            t->file_size = 30u << 20;
        }
        st = sa1k_pics_check(g_ctx, 0, &d->fd, &d->need, &g_rep);
        CHECK(st == SA1_OK && g_rep.src[1].fault == 0 && g_rep.src[2].fault == 0 && g_rep.src[3].fault == SA1_SKIN_FAULT_FILES,
              "SP1.6 the 64 MiB total: faults %u %u %u", g_rep.src[1].fault, g_rep.src[2].fault, g_rep.src[3].fault);
    }
    sp_free(d);
    sp_init(d);
    {
        sa1_skin_pic_src *s;
        const uint8_t px[4] = { 9, 9, 9, 255 };
        pb_init(&b);
        pb_png_flat(&b, 4, 4, px);
        s = sp_add(d, SA1_SKIN_PIC_SINGLE, SA1_SKIN_SET_BASE, "textures/0.png", &b);
        s->size -= 10;
        use(d, SA1_SKIN_SET_BASE, 0);
        st = sa1k_pics_check(g_ctx, 0, &d->fd, &d->need, &g_rep);
        CHECK(st == SA1_OK && g_rep.pic[0].status == SA1K_PIC_OK && g_rep.pic[0].src_w == 4, "SP1.6 first bytes at the check: status %u w %u",
              g_rep.pic[0].status, g_rep.pic[0].src_w);
        st = sa1k_pics_make(g_ctx, 0, &d->fd, &d->need, &g_rep, &pk);
        CHECK(st == SA1_OK && g_rep.pic[0].status == SA1K_PIC_REFUSED && g_rep.pic[0].why == SA1K_WHY_PARTIAL, "SP1.6 partial at first use: %u %u",
              g_rep.pic[0].status, g_rep.pic[0].why);
        if (st == SA1_OK)
            sa1k_pics_free(g_ctx, pk);
        /* the host's mistakes: SA1_ERR_INVALID_ARGUMENT */
        s->size = s->file_size + 1u;
        CHECK(sa1k_pics_check(g_ctx, 0, &d->fd, &d->need, &g_rep) == SA1_ERR_INVALID_ARGUMENT, "SP1.6 size past file_size");
        s->size = s->file_size;
        s->number = 256;
        CHECK(sa1k_pics_check(g_ctx, 0, &d->fd, &d->need, &g_rep) == SA1_ERR_INVALID_ARGUMENT, "SP1.6 number 256");
        s->number = 0;
        d->fd.pic_max = 300;
        CHECK(sa1k_pics_check(g_ctx, 0, &d->fd, &d->need, &g_rep) == SA1_ERR_INVALID_ARGUMENT, "SP1.6 pic_max 300");
        d->fd.pic_max = 0;
        d->fd.missing = 3;
        CHECK(sa1k_pics_check(g_ctx, 0, &d->fd, &d->need, &g_rep) == SA1_ERR_INVALID_ARGUMENT, "SP1.6 missing 3");
        d->fd.missing = 0;
        {
            char longname[300];
            memset(longname, 'a', sizeof longname);
            longname[261] = 0;
            s->name = longname;
            CHECK(sa1k_pics_check(g_ctx, 0, &d->fd, &d->need, &g_rep) == SA1_ERR_INVALID_ARGUMENT, "SP1.6 a 261-byte name");
            longname[260] = 0;
            CHECK(sa1k_pics_check(g_ctx, 0, &d->fd, &d->need, &g_rep) == SA1_OK, "SP1.6 a 260-byte name");
            s->name = "textures/0.png";
        }
    }
    sp_free(d);

    /* 7. RS2.4: 64 and 65 sources, the report's end right before a no-access page */
    {
        guard g;
        uint32_t n;
        guard_init(&g, sizeof(sa1_skin_report));
        for (n = 64; n <= 65; n++) {
            sa1_skin_report *rp = (sa1_skin_report *)(void *)(g.hi - sizeof(sa1_skin_report));
            const uint8_t px[4] = { 1, 1, 1, 255 };
            sp_init(d);
            for (i = 0; i < n; i++) {
                sa1_skin_pic_src *s;
                pb_init(&b);
                pb_png_flat(&b, 2, 2, px);
                s = sp_add(d, SA1_SKIN_PIC_SINGLE, SA1_SKIN_SET_AUTO, "textures/x/0.png", &b);
                s->group = i;
            }
            use(d, SA1_SKIN_SET_BASE, 0);
            if (((uintptr_t)rp & 7u) != 0)
                rp = (sa1_skin_report *)(void *)(((uintptr_t)rp) & ~(uintptr_t)7u);
            memset(rp, 0, sizeof *rp);
            st = sa1k_pics_check(g_ctx, 0, &d->fd, &d->need, rp);
            CHECK(st == SA1_OK && rp->num_srcs == n, "SP1.7 %u sources: %s, num_srcs %u", (unsigned)n, sa1_status_string(st), (unsigned)rp->num_srcs);
            sp_free(d);
        }
    }

    /* 8. RS2.6: a call at its pixel budget (128 pictures of 512 x 512, held at 256), and 32 PRS archives at the check */
    {
        pb_buf png;
        const uint8_t *ptr[128];
        size_t len[128];
        uint32_t gbx[128];
        double t0, dt;
        pb_init(&png);
        pb_png(&png, 512, 512, 6, 8, 0, PB_Z_ZEROS, 0, 0);
        for (i = 0; i < 128; i++) {
            ptr[i] = png.p;
            len[i] = png.n;
            gbx[i] = 0xFFFFFFFFu;
        }
        sp_init(d);
        pb_init(&b);
        pb_pvmx_list(&b, 128, ptr, len, gbx);
        sp_add(d, SA1_SKIN_PIC_ARCHIVE, SA1_SKIN_SET_BASE, "textures/SONIC.pvmx", &b);
        for (i = 0; i < 128; i++)
            use(d, SA1_SKIN_SET_BASE, i);
        d->fd.pic_max = 256;
        t0 = now_ms();
        st = sa1k_pics_make(g_ctx, 0, &d->fd, &d->need, &g_rep, &pk);
        dt = now_ms() - t0;
        CHECK(st == SA1_OK, "SP1.8 the budget call: %s", sa1_status_string(st));
        if (st == SA1_OK) {
            uint32_t okc = 0;
            for (i = 0; i < g_rep.num_pics; i++)
                okc += g_rep.pic[i].status == SA1K_PIC_OK && g_rep.pic[i].w == 256;
            if (okc != 128)
            printf("SP1.8 position 0: status %u why %u (%s), %ux%u\n", g_rep.pic[0].status, g_rep.pic[0].why, sa1k_pics_why(g_rep.pic[0].why), g_rep.pic[0].w, g_rep.pic[0].h);
        CHECK(okc == 128 && sa1k_pics_held(pk) == SA1_SKIN_PIC_HELD_MAX, "SP1.8 %u of 128 decoded at 256, %u bytes held", (unsigned)okc,
                  (unsigned)sa1k_pics_held(pk));
            sa1k_pics_free(g_ctx, pk);
        }
        CHECK(dt < 2000.0, "SP1.8 the budget call took %.1f ms (2000 at most)", dt);
        printf("SP1.8 a call at its pixel budget (128 x 512 x 512 = %u pixels): %.1f ms\n", (unsigned)(128u * 512u * 512u), dt);
        /* the held bytes one over: at 512 a side only 32 pictures fit the skin's 32 MiB; the rest are fills with the word "held" */
        d->fd.pic_max = 512;
        st = sa1k_pics_make(g_ctx, 0, &d->fd, &d->need, &g_rep, &pk);
        if (st == SA1_OK) {
            uint32_t okc = 0, over = 0;
            for (i = 0; i < g_rep.num_pics; i++) {
                okc += g_rep.pic[i].status == SA1K_PIC_OK;
                over += g_rep.pic[i].status == SA1K_PIC_OVER && g_rep.pic[i].why == SA1K_WHY_HELD;
            }
            CHECK(okc == 32 && over == 96, "SP1.8b the held cap: %u held, %u over", (unsigned)okc, (unsigned)over);
            sa1k_pics_free(g_ctx, pk);
        } else {
            CHECK(0, "SP1.8b make: %s", sa1_status_string(st));
        }
        sp_free(d);
        pb_free(&png);
    }
    {
        pb_buf pv, raw;
        const uint8_t *cp[1];
        size_t cl[1];
        double t0, dt;
        uint32_t k, refused = 0;
        pb_init(&raw);
        pb_pvrt(&raw, 1024, 520);
        cp[0] = raw.p;
        cl[0] = raw.n;
        pb_init(&pv);
        pb_pvm(&pv, 1, cp, cl, NULL, NULL);
        sp_init(d);
        for (k = 0; k < 32; k++) {
            pb_init(&b);
            pb_prs(&b, pv.p, pv.n);
            sp_add(d, SA1_SKIN_PIC_ARCHIVE, SA1_SKIN_SET_AUTO, "system/x.prs", &b);
        }
        use(d, SA1_SKIN_SET_BASE, 0);
        t0 = now_ms();
        st = sa1k_pics_check(g_ctx, 0, &d->fd, &d->need, &g_rep);
        dt = now_ms() - t0;
        for (k = 0; k < 32; k++)
            refused += g_rep.src[k].fault != 0;
        CHECK(st == SA1_OK && refused >= 1 && refused < 32, "SP1.8 32 PRS archives of %u bytes unpacked: %u refused past the 32 MiB", (unsigned)pv.n,
              (unsigned)refused);
        CHECK(dt < 2000.0, "SP1.8 32 PRS archives at the check took %.1f ms (2000 at most)", dt);
        printf("SP1.8 32 PRS archives at the check: %.1f ms, %u past the check's 32 MiB of PRS output\n", dt, (unsigned)refused);
        sp_free(d);
        pb_free(&pv);
        pb_free(&raw);
    }
    free(d);
}

static void log_cb(void *u, int32_t level, const char *msg)
{
    (void)u;
    if (level >= SA1_LOG_ERROR)
        printf("libsa1: %s\n", msg);
}

int main(int argc, char **argv)
{
    const char *gdi = NULL;
    uint32_t fuzz = 200000;
    int i;
    sa1_host h;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--corpus") == 0 && i + 1 < argc)
            g_corpus = argv[++i];
        else if (strcmp(argv[i], "--fuzz") == 0 && i + 1 < argc)
            fuzz = (uint32_t)strtoul(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc)
            g_rng = (uint32_t)strtoul(argv[++i], NULL, 0) | 1u;
        else if (strcmp(argv[i], "--only") == 0 && i + 1 < argc)
            g_only = argv[++i];
        else
            gdi = argv[i];
    }
    if (!g_corpus) {
        printf("usage: picture_test --corpus DIR [--fuzz N] [--seed S] [--only P2,P5,...] [GDI]\n");
        return 2;
    }
    memset(&g_mh, 0, sizeof g_mh);
    g_mh.struct_size = sizeof g_mh;
    g_mh.alloc = cnt_alloc;
    g_mh.free = cnt_free;
    sa1_host_defaults(&h);
    h.log = log_cb;
    h.log_level = SA1_LOG_WARN;
    if (sa1_init(&h, &g_ctx) != SA1_OK)
        return 1;
    printf("picture_test: libsa1 %s, %d-bit\n", sa1_version_string(), (int)(sizeof(void *) * 8));
    if (want("P2") || want("P3") || want("P6"))
        test_corpus();
    if (want("P4"))
        test_caps();
    if (want("P7"))
        test_selftest();
    if (want("P5")) {
        test_bombs();
        test_fuzz(fuzz);
    }
    if (gdi && want("SP1")) {
        sa1_load_options lo;
        memset(&lo, 0, sizeof lo);
        lo.struct_size = sizeof lo;
        lo.characters = 1u << SA1_CHAR_SONIC;
        lo.flags = SA1_LOAD_DEFAULT | SA1_LOAD_SUPER_FORMS;
        if (SA1_FAILED(sa1_load_disc(g_ctx, gdi, &lo))) {
            CHECK(0, "SP1: the disc: %s", sa1_last_error(g_ctx));
        } else {
            test_sp1();
        }
    } else if (want("SP1")) {
        printf("SP1: skipped (no GDI given)\n");
    }
    sa1_shutdown(g_ctx);
    printf("picture_test: %d checks, %d failed\n", g_checks, g_fail);
    printf("DETERMINISM picture_test corpus %08X\n", (unsigned)g_det);
    return g_fail ? 1 : 0;
}
