/*
 * tests/mdlfile_test.c - the tests of the .sa1mdl reader (src/sa1_mdlfile.c), lane r1b-fmt of 1.0.0-beta1b (sadc docs/research/gsa1_100_skins.md 3.2 and
 * 6 rows T1-T9; sadc build/research/plan100s/fmt/section.md 5; plan100s2/dxfmt/section.md 5.4; plan100s2/modloader/section.md 10.5 T9).
 *
 *   T1  the builder (tests/mdlfile_build.c) makes every file from numbers: no byte of any game or mod file is in this test
 *   T2  accept: each built file parses, every number equals the builder's, the image equals the builder's model region (header and metadata zero), and
 *       libsa1's two existing model readers take the image: sa1_pose_emit_model_ex (each model, the builder's triangles) and sa1_ninja_object (the nodes)
 *   T3  one case per refusal F1-F16 and per note N1-N6 (status, the line's fixed words, *out NULL, the allocator balanced)
 *   T4  every ceiling exactly (accepted) and one past it (refused, or the note); "T4 probe": the F13 probes inside the file's one work budget (crafted,
 *       timed: 256 models whose probes each decode a whole list of SA1M_MAX_CORNERS corners, under 50 ms on x64), and F13 still named within it
 *   T5  the fuzz: seeded mutants of every builder shape, each parsed twice with a no-access page right after its last byte and right before its first;
 *       each accepted or refused, never a fault; both placements give the same answer; accepted mutants pass T2's two readers and the label lookup
 *   T6  the worst case's time (a 4 MiB file at the ceilings): printed, not a gate
 *   T7  --skins-dir DIR (opt-in, never in a gate): every *.sa1mdl under DIR read and parsed, its lines printed; nothing written, nothing else opened; one
 *       open function, which refuses a .dll / .exe name before any open and counts every open ("program files opened: N" is a count; checked always)
 *   T8  sa1m_relocate: every pointer field against the builder's numbers + base; the readers on the moved image; the errors
 *   T9  sa1m_labels_find: found / kinds / not found / a string outside its chunk / no end within 256 bytes / an address that is no structure / 4,097
 *       entries / versions 1-3 / two files / guard pages / the crafted case of RS2.5 (timed) / 16,385 entries dropped; the layouts against libsa1.h's
 *   T10 the layouts of the owner's newer Mod Loader packs (1.0.0-beta1b2, lane jit-load), built from numbers: polygon normals (one per polygon) followed
 *       at once by the UVs; N7 a materials pointer with no materials (the empty lists pointing at their own model; past the file; on a drawn model);
 *       two meshsets sharing one normals or UV array; two kinds on one byte still refused; per-corner normals still read. T3's F12 case of beta 1b
 *       ("a materials pointer with no materials") is N7 now; the fuzz (T5) and T8 take the new layouts too
 *
 *   mdlfile_test [--fuzz N] [--seed S] [--skins-dir DIR] [--guard-alloc[=OPTIONS]] [--verbose] [GDI (ignored)]
 *
 * Prints "DETERMINISM mdlfile ..." lines (x86 = x64, compared by tests/build_mdlfile.py) and "mdlfile_test: N checks, M failed"; exit 0 only when every
 * check holds.
 */
#include "test_util.h"
#include "guard_alloc.c"
#include "sa1_mdlfile.h"
#include "sa1_capture.h"
#include "mdlfile_build.h"

#include <math.h>
#include <stdarg.h>

#if !defined(_WIN32)
#include <dirent.h>
#include <signal.h>
#include <sys/mman.h>
#endif

/* ---- the host: a counting allocator that can fail one allocation, and a captured log -------------------------------------------------------------- */
static int64_t g_live;
static int64_t g_fail_at = -1;          /* >= 0: let that many allocations pass, fail the next one (then -2) */
static int g_print_log, g_verbose;
static char g_lines[96][384];
static uint32_t g_nlines, g_log_total;
static uint32_t g_checks, g_failed;
static char g_where[256];               /* what runs now (printed by the fault handler) */

static void *t_alloc(void *u, size_t n)
{
    void *p;
    (void)u;
    if (g_fail_at >= 0) {
        if (g_fail_at == 0) {
            g_fail_at = -2;
            return NULL;
        }
        g_fail_at--;
    }
    p = ga_malloc(n);
    if (p != NULL)
        g_live++;
    return p;
}

static void t_free(void *u, void *p)
{
    (void)u;
    if (p != NULL) {
        g_live--;
        ga_free(p);
    }
}

static void t_log(void *u, int32_t level, const char *msg)
{
    (void)u;
    g_log_total++;
    if (g_nlines < 96u)
        snprintf(g_lines[g_nlines++], sizeof g_lines[0], "%s", msg);
    if (g_print_log)
        printf("  [%s] %s\n", level >= SA1_LOG_ERROR ? "error" : level >= SA1_LOG_WARN ? "warn" : level >= SA1_LOG_INFO ? "info" : "debug", msg);
}

static void log_reset(void)
{
    g_nlines = 0;
}

static int log_has(const char *words)
{
    uint32_t i;
    for (i = 0; i < g_nlines; i++)
        if (strstr(g_lines[i], words) != NULL)
            return 1;
    return 0;
}

#define CHECK(c, ...)                                                                                                                                  \
    do {                                                                                                                                               \
        g_checks++;                                                                                                                                    \
        if (!(c)) {                                                                                                                                    \
            g_failed++;                                                                                                                                \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                                                                               \
            printf(__VA_ARGS__);                                                                                                                       \
            printf("\n");                                                                                                                              \
        }                                                                                                                                              \
    } while (0)

static sa1_context *make_ctx(void)
{
    sa1_host h;
    sa1_context *ctx = NULL;
    sa1_host_defaults(&h);
    h.log = t_log;
    h.log_level = SA1_LOG_DEBUG;
    h.alloc = t_alloc;
    h.free = t_free;
    if (sa1_init(&h, &ctx) != SA1_OK)
        return NULL;
    return ctx;
}

/* ---- guard pages around an input buffer ------------------------------------------------------------------------------------------------------------ */
typedef struct gp {
    uint8_t *base;
    size_t page, data;
} gp;

static int gp_init(gp *g, size_t cap)
{
#if defined(_WIN32)
    SYSTEM_INFO si;
    DWORD old;
    GetSystemInfo(&si);
    g->page = si.dwPageSize;
    g->data = (cap + g->page - 1u) / g->page * g->page;
    g->base = (uint8_t *)VirtualAlloc(NULL, g->data + 2u * g->page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (g->base == NULL)
        return -1;
    if (!VirtualProtect(g->base, g->page, PAGE_NOACCESS, &old) || !VirtualProtect(g->base + g->page + g->data, g->page, PAGE_NOACCESS, &old))
        return -1;
#else
    g->page = 4096u;
    g->data = (cap + g->page - 1u) / g->page * g->page;
    g->base = (uint8_t *)mmap(NULL, g->data + 2u * g->page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (g->base == (uint8_t *)MAP_FAILED)
        return -1;
    if (mprotect(g->base, g->page, PROT_NONE) != 0 || mprotect(g->base + g->page + g->data, g->page, PROT_NONE) != 0)
        return -1;
#endif
    return 0;
}

static void gp_done(gp *g)
{
    if (g->base == NULL)
        return;
#if defined(_WIN32)
    VirtualFree(g->base, 0, MEM_RELEASE);
#else
    munmap(g->base, g->data + 2u * g->page);
#endif
    g->base = NULL;
}

/* the bytes placed so that the last one is right before the no-access page (end 1) or the first one right after the other (end 0) */
static const uint8_t *gp_place(gp *g, const uint8_t *src, size_t n, int end)
{
    uint8_t *p;
    if (n > g->data)
        return NULL;
    p = end ? g->base + g->page + g->data - n : g->base + g->page;
    if (n)
        memcpy(p, src, n);
    return p;
}

#if defined(_WIN32)
static LONG WINAPI t_fault(EXCEPTION_POINTERS *e)
{
    printf("FAULT 0x%08lX at %p while: %s\n", (unsigned long)e->ExceptionRecord->ExceptionCode, e->ExceptionRecord->ExceptionAddress, g_where);
    fflush(stdout);
    return EXCEPTION_EXECUTE_HANDLER;
}
#else
static void t_fault(int sig)
{
    printf("FAULT signal %d while: %s\n", sig, g_where);
    fflush(stdout);
    _exit(3);
}
#endif

/* ---- a deterministic generator (no clock) --------------------------------------------------------------------------------------------------------- */
static uint64_t g_rng = 0x9E3779B97F4A7C15ull;

static uint32_t rnd(void)
{
    g_rng ^= g_rng >> 12;
    g_rng ^= g_rng << 25;
    g_rng ^= g_rng >> 27;
    return (uint32_t)((g_rng * 2685821657736338717ull) >> 32);
}

static uint64_t fnv64(uint64_t h, const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    size_t i;
    for (i = 0; i < n; i++)
        h = (h ^ b[i]) * 1099511628211ull;
    return h;
}

static uint64_t fnv64u(uint64_t h, uint32_t v)
{
    return fnv64(h, &v, 4);
}

static uint64_t file_hash(uint64_t h, const sa1m_file *f)
{
    uint32_t i;
    h = fnv64u(h, f->size);
    h = fnv64u(h, f->num_nodes);
    h = fnv64u(h, f->max_depth);
    h = fnv64u(h, f->shape);
    h = fnv64u(h, f->num_models);
    h = fnv64u(h, f->draw_points);
    h = fnv64u(h, f->draw_tris);
    h = fnv64u(h, f->num_texids);
    h = fnv64u(h, f->tex_over);
    h = fnv64u(h, f->meta);
    h = fnv64u(h, f->chunks);
    h = fnv64u(h, f->hidden);
    h = fnv64u(h, f->flattened);
    h = fnv64u(h, f->vcolors);
    h = fnv64u(h, f->vcolor_nonwhite);
    h = fnv64u(h, f->unit_over);
    h = fnv64u(h, f->num_fixups);
    for (i = 0; i < f->num_models; i++) {
        h = fnv64u(h, f->models[i].triangles);
        h = fnv64u(h, f->models[i].triangles_textured);
    }
    return fnv64(h, f->image, f->size);
}

/* ---- the two existing readers on an image (T2) ---------------------------------------------------------------------------------------------------- */
static int check_readers(sa1_context *ctx, const sa1m_file *f, const char *what, int quiet)
{
    static const double ident[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
    uint32_t k;
    int ok = 1;
    sa1_status st;
    for (k = 0; k < f->num_models; k++) {
        sa1_meshbuf b;
        sa1_emit_info ei;
        memset(&b, 0, sizeof b);
        memset(&ei, 0, sizeof ei);
        ei.reader = sa1m_read;
        ei.user = (void *)f;
        ei.textured = 1;
        st = sa1_pose_emit_model_ex(ctx, &b, &ei, f->models[k].off, ident);
        if (st != SA1_OK || b.nt != f->models[k].triangles || b.nv != f->models[k].points) {
            if (!quiet)
                printf("  %s: model %u: emit %s, %u triangles (want %u), %u points (want %u)\n", what, (unsigned)k, sa1_status_string(st),
                       (unsigned)b.nt, (unsigned)f->models[k].triangles, (unsigned)b.nv, (unsigned)f->models[k].points);
            ok = 0;
        }
        sa1_meshbuf_free(ctx, &b);
    }
    {
        sa1_image im;
        sa1_view v;
        sa1_charset cs;
        int32_t idx;
        memset(&im, 0, sizeof im);
        memcpy(im.name, "mdlfile", 8);
        im.load_addr = f->base;
        im.phys = f->base & 0x1FFFFFFFu;
        im.size = f->size;
        im.data = f->image;
        im.id = 9;
        memset(&v, 0, sizeof v);
        v.img[0] = &im;
        v.n = 1;
        memset(&cs, 0, sizeof cs);
        cs.arena.ctx = ctx;
        cs.models.elem = sizeof(sa1_model);
        cs.objects.elem = sizeof(sa1_object);
        cs.motions.elem = sizeof(sa1_motion);
        cs.main_object = -1;
        idx = sa1_ninja_object(ctx, &cs, &v, f->root, &st);
        if (idx < 0 || st != SA1_OK) {
            if (!quiet)
                printf("  %s: sa1_ninja_object: %s\n", what, sa1_status_string(st));
            ok = 0;
        } else {
            const sa1_object *o = &SA1_VEC(cs.objects, sa1_object)[idx];
            if (o->num_nodes != f->num_nodes) {
                if (!quiet)
                    printf("  %s: sa1_ninja_object: %u nodes (want %u)\n", what, (unsigned)o->num_nodes, (unsigned)f->num_nodes);
                ok = 0;
            }
        }
        sa1_charset_free(ctx, &cs);
    }
    return ok;
}

/* every number of the parse against the builder's (T2) */
static void check_numbers(const sa1m_file *f, const mb_file *e, const mb_figure *fig, const char *what)
{
    uint32_t i, z = 1;
    CHECK(f->num_nodes == e->nodes, "%s: nodes %u, builder %u", what, (unsigned)f->num_nodes, (unsigned)e->nodes);
    CHECK(f->max_depth == e->depth, "%s: depth %u, builder %u", what, (unsigned)f->max_depth, (unsigned)e->depth);
    CHECK(f->shape == e->shape, "%s: shape %08X, builder %08X", what, (unsigned)f->shape, (unsigned)e->shape);
    CHECK(f->num_models == e->models, "%s: models %u, builder %u", what, (unsigned)f->num_models, (unsigned)e->models);
    CHECK(f->draw_points == e->draw_points, "%s: points %u, builder %u", what, (unsigned)f->draw_points, (unsigned)e->draw_points);
    CHECK(f->draw_tris == e->draw_tris, "%s: triangles %u, builder %u", what, (unsigned)f->draw_tris, (unsigned)e->draw_tris);
    CHECK(f->num_texids == e->num_texids && memcmp(f->texbits, e->texbits, sizeof f->texbits) == 0, "%s: texture numbers %u, builder %u", what,
          (unsigned)f->num_texids, (unsigned)e->num_texids);
    CHECK(f->tex_over == e->tex_over, "%s: numbers past 255: %u, builder %u", what, (unsigned)f->tex_over, (unsigned)e->tex_over);
    CHECK(f->chunks == e->chunks, "%s: chunks %u, builder %u", what, (unsigned)f->chunks, (unsigned)e->chunks);
    CHECK(f->num_meshsets == e->meshsets && f->num_materials == e->materials, "%s: meshsets %u / %u, materials %u / %u", what,
          (unsigned)f->num_meshsets, (unsigned)e->meshsets, (unsigned)f->num_materials, (unsigned)e->materials);
    CHECK(f->hidden == e->hidden && f->flattened == e->flattened, "%s: hidden %u / %u, flattened %u / %u", what, (unsigned)f->hidden,
          (unsigned)e->hidden, (unsigned)f->flattened, (unsigned)e->flattened);
    CHECK(f->vcolors == e->vcolors && f->vcolor_nonwhite == e->vcolor_nonwhite, "%s: colours %u / %u, non-white %u / %u", what,
          (unsigned)f->vcolors, (unsigned)e->vcolors, (unsigned)f->vcolor_nonwhite, (unsigned)e->vcolor_nonwhite);
    CHECK(f->unit_over == e->unit_over, "%s: unit_over %u, builder %u", what, (unsigned)f->unit_over, (unsigned)e->unit_over);
    CHECK(f->size == e->model_end, "%s: size %u, builder's model data ends at %u", what, (unsigned)f->size, (unsigned)e->model_end);
    CHECK(f->root == e->root + f->base && f->region == e->region && f->bytes == e->size, "%s: root / region / bytes", what);
    for (i = 0; i < f->num_nodes && i < e->nodes; i++) {
        int32_t fm = fig->nodes[i].model;
        uint32_t want = fm >= 0 ? e->model_off[fm] + f->base : 0u;
        CHECK(f->nodes[i].off == e->node_off[i] + f->base, "%s: node %u at 0x%X, builder 0x%X", what, (unsigned)i, (unsigned)f->nodes[i].off,
              (unsigned)e->node_off[i]);
        CHECK(f->nodes[i].parent == fig->nodes[i].parent && f->nodes[i].flags == fig->nodes[i].flags, "%s: node %u parent / flags", what, (unsigned)i);
        CHECK(f->nodes[i].model == want, "%s: node %u model 0x%X, builder 0x%X", what, (unsigned)i, (unsigned)f->nodes[i].model, (unsigned)want);
        if (fm >= 0 && f->nodes[i].model_index >= 0)
            CHECK(f->models[f->nodes[i].model_index].triangles == e->model_tris[fm], "%s: node %u's model: %u triangles, builder %u", what,
                  (unsigned)i, (unsigned)f->models[f->nodes[i].model_index].triangles, (unsigned)e->model_tris[fm]);
    }
    for (i = 1; i < f->num_texids; i++)
        CHECK(f->texids[i - 1u] < f->texids[i], "%s: texids not ascending", what);
    for (i = 0; i < f->region && i < f->size; i++)
        z &= f->image[i] == 0;
    CHECK(z, "%s: the image's header is not zero", what);
    CHECK(f->size <= e->size && memcmp(f->image + f->region, e->data + f->region, f->size - f->region) == 0,
          "%s: the image differs from the builder's model region", what);
}

static uint64_t g_det = 0xCBF29CE484222325ull;

/* T2 on one figure: returns the parse (the caller frees) or NULL */
static sa1m_file *t2_one(sa1_context *ctx, const char *what, const mb_figure *fig, mb_file *e)
{
    sa1m_file *f = NULL;
    sa1_status st;
    if (mb_build(fig, e) != 0) {
        CHECK(0, "%s: the builder refused its figure", what);
        return NULL;
    }
    log_reset();
    st = sa1m_parse(ctx, e->data, e->size, what, &f);
    CHECK(st == SA1_OK && f != NULL, "%s: parse %s (%s)", what, sa1_status_string(st), sa1_last_error(ctx));
    if (st != SA1_OK)
        return NULL;
    check_numbers(f, e, fig, what);
    CHECK(check_readers(ctx, f, what, 0), "%s: libsa1's readers refuse the image", what);
    CHECK(log_has("read ") && log_has("SA1MDL v") && log_has("metadata chunks (not read)"), "%s: no success line", what);
    g_det = file_hash(g_det, f);
    return f;
}

/* ---- T3: refusals and notes ----------------------------------------------------------------------------------------------------------------------- */
static void t3_refuse(sa1_context *ctx, const char *what, const uint8_t *buf, size_t len, sa1_status want, const char *words)
{
    sa1m_file *f = NULL;
    int64_t live = g_live;
    sa1_status st;
    const char *err;
    log_reset();
    st = sa1m_parse(ctx, buf, len, what, &f);
    err = sa1_last_error(ctx);
    CHECK(st == want, "%s: status %s, wanted %s (%s)", what, sa1_status_string(st), sa1_status_string(want), err);
    CHECK(f == NULL, "%s: *out is not NULL after a refusal", what);
    if (st != SA1_OK) {
        CHECK(strstr(err, "skin model ") != NULL && strstr(err, ": refused: ") != NULL, "%s: the line '%s' is not a refusal line", what, err);
        CHECK(words == NULL || strstr(err, words) != NULL, "%s: the line '%s' lacks '%s'", what, err, words);
        CHECK(log_has(": refused: "), "%s: the refusal line was not logged", what);
    }
    if (g_verbose)
        printf("  %s -> %s\n", what, err);
    if (f != NULL)
        sa1m_free(ctx, f);
    CHECK(g_live == live, "%s: the allocator is not balanced (%lld blocks)", what, (long long)(g_live - live));
}

/* parses buf, expects SA1_OK and (words != NULL) a logged line with the words; returns the parse */
static sa1m_file *t3_accept(sa1_context *ctx, const char *what, const uint8_t *buf, size_t len, const char *words, int want_note)
{
    sa1m_file *f = NULL;
    sa1_status st;
    log_reset();
    st = sa1m_parse(ctx, buf, len, what, &f);
    CHECK(st == SA1_OK, "%s: parse %s (%s)", what, sa1_status_string(st), sa1_last_error(ctx));
    if (words != NULL)
        CHECK(want_note ? log_has(words) : !log_has(words), "%s: the note '%s' is %s", what, words, want_note ? "missing" : "there");
    return f;
}

static uint8_t *dup_buf(const mb_file *e)
{
    uint8_t *p = (uint8_t *)malloc(e->size ? e->size : 1u);
    if (p != NULL)
        memcpy(p, e->data, e->size);
    return p;
}

#define P32(off, v) mb_wr32(b + (off), (uint32_t)(v))
#define P16(off, v) mb_wr16(b + (off), (uint16_t)(v))
#define RESET() memcpy(b, e.data, e.size)

static void wr_float(uint8_t *p, float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    mb_wr32(p, u);
}

static void t3(sa1_context *ctx)
{
    static const uint32_t white14[14] = { 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu,
                                          0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu };
    mb_kit k;
    mb_file e;
    uint8_t *b, *big;
    uint32_t N0, N1, N2, M, MS, MAT, POLY, len, i;
    sa1m_file *f;
    char what[96];
    printf("T3 refusals and notes\n");
    if (mb_kit_cube(&k, 3) != 0)
        return;
    k.meshsets[0].attrs = 1;
    k.meshsets[0].cnormals = 2;         /* one normal a corner: beta 1b's T3 file byte for byte (the reader claims one a polygon of it: T10 (i)) */
    k.meshsets[0].vcolor = white14;
    if (mb_build(&k.fig, &e) != 0) {
        CHECK(0, "T3: the cube");
        mb_kit_free(&k);
        return;
    }
    b = dup_buf(&e);
    len = e.size;
    N0 = e.node_off[0];
    N1 = e.node_off[1];
    N2 = e.node_off[2];
    M = e.model_off[0];
    MS = e.meshsets_off[0];
    MAT = e.mats_off[0];
    POLY = mb_rd32(b + MS + 4);
    /* F1 */
    t3_refuse(ctx, "F1 15 bytes", b, 15, SA1_ERR_BAD_FORMAT, "the file is 15 bytes; a model file is 16 to 4194304 bytes");
    big = (uint8_t *)calloc(SA1M_MAX_FILE + 1u, 1);
    if (big != NULL) {
        memcpy(big, b, len);
        t3_refuse(ctx, "F1 4 MiB + 1", big, SA1M_MAX_FILE + 1u, SA1_ERR_LIMIT, "the file is 4194305 bytes");
        free(big);
    }
    /* F2 - F4 */
    b[5] = 'X';
    t3_refuse(ctx, "F2 magic", b, len, SA1_ERR_BAD_FORMAT, "not a .sa1mdl file (it does not start with SA1MDL)");
    RESET();
    b[6] = 1;
    t3_refuse(ctx, "F2 byte 6", b, len, SA1_ERR_BAD_FORMAT, "not a .sa1mdl file");
    RESET();
    memcpy(b, "SA2MDL\0\3", 8);
    t3_refuse(ctx, "F3 SA2MDL", b, len, SA1_ERR_UNSUPPORTED, "a Chunk model (.sa2mdl, the Sonic Adventure 2 kind)");
    memcpy(b, "SA2BMDL\3", 8);
    t3_refuse(ctx, "F3 SA2BMDL", b, len, SA1_ERR_UNSUPPORTED, "a GameCube model (.sa2bmdl)");
    memcpy(b, "XJMDL\0\0\3", 8);
    t3_refuse(ctx, "F3 XJMDL", b, len, SA1_ERR_UNSUPPORTED, "an XJ model");
    RESET();
    b[7] = 4;
    t3_refuse(ctx, "F4 version 4", b, len, SA1_ERR_UNSUPPORTED, "version 4; versions 0 to 3 are read");
    RESET();
    b[7] = 1;
    t3_refuse(ctx, "F1 version 1 of 20 bytes", b, 20, SA1_ERR_BAD_FORMAT, "the file is 20 bytes; a version 1 model file is 24 to 4194304 bytes");
    RESET();
    /* F5 */
    P32(8, 0);
    t3_refuse(ctx, "F5 root 0", b, len, SA1_ERR_BAD_FORMAT, "the root object at 0x0 is outside the model data");
    P32(8, len - 0x30u);
    t3_refuse(ctx, "F5 root past the end", b, len, SA1_ERR_BAD_FORMAT, "is outside the model data");
    P32(8, N0 + 2u);
    t3_refuse(ctx, "F5 root unaligned", b, len, SA1_ERR_BAD_FORMAT, "is not on a 4-byte boundary");
    RESET();
    /* F6 */
    P32(N0 + 0x2C, len);
    t3_refuse(ctx, "F6 child", b, len, SA1_ERR_BAD_FORMAT, "node 0: its child at");
    RESET();
    P32(N0 + 0x30, 0x7FFFFFF0u);
    t3_refuse(ctx, "F6 sibling", b, len, SA1_ERR_BAD_FORMAT, "node 0: its sibling at 0x7FFFFFF0 is outside the model data");
    RESET();
    P32(N0 + 4, len - 8u);
    t3_refuse(ctx, "F6 model", b, len, SA1_ERR_BAD_FORMAT, "node 0: its model at");
    RESET();
    P32(M + 0, len - 8u);
    t3_refuse(ctx, "F6 points", b, len, SA1_ERR_BAD_FORMAT, "its points array (0x");
    RESET();
    P32(M + 4, len - 8u);
    t3_refuse(ctx, "F6 normals", b, len, SA1_ERR_BAD_FORMAT, "its normals array (0x");
    RESET();
    P32(M + 0x0C, len - 8u);
    t3_refuse(ctx, "F6 meshsets", b, len, SA1_ERR_BAD_FORMAT, "its meshset array (0x");
    RESET();
    P32(M + 0x10, len - 8u);
    t3_refuse(ctx, "F6 materials", b, len, SA1_ERR_BAD_FORMAT, "its material array (0x");
    RESET();
    P32(MS + 4, len);
    t3_refuse(ctx, "F6 polygons", b, len, SA1_ERR_BAD_FORMAT, "its polygon list at");
    RESET();
    P32(MS + 8, len);
    t3_refuse(ctx, "F6 attributes", b, len, SA1_ERR_BAD_FORMAT, "its attribute array (0x");
    RESET();
    P32(MS + 12, len - 4u);
    t3_refuse(ctx, "F6 polygon normals", b, len, SA1_ERR_BAD_FORMAT, "its polygon normals array (0x");
    RESET();
    P32(MS + 16, len - 4u);
    t3_refuse(ctx, "F6 colours", b, len, SA1_ERR_BAD_FORMAT, "its colour array (0x");
    RESET();
    P32(MS + 20, len - 4u);
    t3_refuse(ctx, "F6 UVs", b, len, SA1_ERR_BAD_FORMAT, "its UV array (0x");
    RESET();
    /* F7 */
    P32(N0 + 0x2C, N1 + 2u);
    t3_refuse(ctx, "F7 child", b, len, SA1_ERR_BAD_FORMAT, "node 0: its child at");
    CHECK(strstr(sa1_last_error(ctx), "is not on a 4-byte boundary") != NULL, "F7 child: %s", sa1_last_error(ctx));
    RESET();
    P32(M + 0, mb_rd32(b + M) + 2u);
    t3_refuse(ctx, "F7 points", b, len, SA1_ERR_BAD_FORMAT, "is not on a 4-byte boundary");
    RESET();
    P32(MS + 4, POLY + 1u);
    t3_refuse(ctx, "F7 polygons", b, len, SA1_ERR_BAD_FORMAT, "its polygon list at");
    CHECK(strstr(sa1_last_error(ctx), "2-byte boundary") != NULL, "F7 polygons: %s", sa1_last_error(ctx));
    RESET();
    P32(MS + 20, mb_rd32(b + MS + 20) + 1u);
    t3_refuse(ctx, "F7 UVs", b, len, SA1_ERR_BAD_FORMAT, "its UV array at");
    RESET();
    /* F8 */
    P32(N2 + 0x2C, N2);
    t3_refuse(ctx, "F8 child is itself", b, len, SA1_ERR_BAD_FORMAT, "is reached twice (a loop or a shared object)");
    RESET();
    P32(N1 + 0x30, N0);
    t3_refuse(ctx, "F8 sibling is the root", b, len, SA1_ERR_BAD_FORMAT, "is reached twice");
    RESET();
    P32(N0 + 0x30, N2);
    t3_refuse(ctx, "F8 a shared object", b, len, SA1_ERR_BAD_FORMAT, "is reached twice");
    RESET();
    /* F9 (the ceilings are T4's) */
    P32(M + 8, 0xFFFFFFFFu);
    t3_refuse(ctx, "F9 -1 vertices", b, len, SA1_ERR_LIMIT, "-1 vertices (at most 65535)");
    RESET();
    P16(M + 0x14, 257);
    t3_refuse(ctx, "F9 257 meshsets", b, len, SA1_ERR_LIMIT, "257 meshsets (at most 256)");
    RESET();
    P16(M + 0x16, 257);
    t3_refuse(ctx, "F9 257 materials", b, len, SA1_ERR_LIMIT, "257 materials (at most 256)");
    RESET();
    /* F10 */
    P32(N1 + 8, 0x7FC00000u);
    t3_refuse(ctx, "F10 position NaN", b, len, SA1_ERR_BAD_FORMAT, "node 1: its position is not a finite number or is beyond 10000");
    RESET();
    wr_float(b + N1 + 12, 1.0e5f);
    t3_refuse(ctx, "F10 position 1e5", b, len, SA1_ERR_BAD_FORMAT, "node 1: its position");
    RESET();
    P32(N1 + 0x24, 0x7F800000u);
    t3_refuse(ctx, "F10 scale Inf", b, len, SA1_ERR_BAD_FORMAT, "node 1: its scale is not a finite number or is beyond 1000");
    RESET();
    wr_float(b + N1 + 0x20, -2000.0f);
    t3_refuse(ctx, "F10 scale -2000", b, len, SA1_ERR_BAD_FORMAT, "node 1: its scale");
    RESET();
    P32(mb_rd32(b + M) + 36u, 0x7FC00000u);
    t3_refuse(ctx, "F10 vertex NaN", b, len, SA1_ERR_BAD_FORMAT, "vertex 3 is not a finite number");
    RESET();
    P32(mb_rd32(b + M + 4) + 64u, 0xFF800000u);
    t3_refuse(ctx, "F10 normal -Inf", b, len, SA1_ERR_BAD_FORMAT, "normal 5 is not a finite number");
    RESET();
    P32(M + 0x1C, 0x7FC00000u);
    t3_refuse(ctx, "F10 centre NaN", b, len, SA1_ERR_BAD_FORMAT, "its centre or radius");
    RESET();
    wr_float(b + M + 0x24, -1.0f);
    t3_refuse(ctx, "F10 radius -1", b, len, SA1_ERR_BAD_FORMAT, "its centre or radius");
    RESET();
    P32(MAT + 8, 0x7FC00000u);
    t3_refuse(ctx, "F10 exponent NaN", b, len, SA1_ERR_BAD_FORMAT, "material 0: its exponent is not a finite number");
    RESET();
    /* F11 */
    P16(POLY + 2u, 8);
    t3_refuse(ctx, "F11 an index past the points", b, len, SA1_ERR_BAD_FORMAT, "meshset 0, polygon 0: vertex 8 of 8");
    RESET();
    P16(POLY, 0x7FFF);
    t3_refuse(ctx, "F11 a list past the end", b, len, SA1_ERR_BAD_FORMAT, "its polygon list runs past the model data");
    RESET();
    /* F12 */
    P16(MS, (3u << 14) | 1u);
    t3_refuse(ctx, "F12 material 1 of 1", b, len, SA1_ERR_BAD_FORMAT, "meshset 0: material 1 of 1");
    RESET();
    /* N7 (1.0.0-beta1b2; beta 1b refused it as F12): nbMat 0 with the pointer set reads no materials; the pointer is written 0, the meshset drawn
       untextured */
    P16(M + 0x16, 0);
    f = t3_accept(ctx, "N7 materials with nbMat 0", b, len,
                  "note: 1 model has a materials pointer but no materials; it is not read (1 of its meshsets draw, untextured)", 1);
    CHECK(f && f->num_materials == 0u && f->num_texids == 0u && f->models[0].triangles_textured == 0u && f->models[0].triangles == 12u &&
          mb_rd32(f->image + M + 0x10u) == 0u, "N7: materials %u, textures %u, the image's pointer 0x%X", f ? (unsigned)f->num_materials : 0u,
          f ? (unsigned)f->num_texids : 0u, f ? (unsigned)mb_rd32(f->image + M + 0x10u) : 0u);
    if (f)
        CHECK(check_readers(ctx, f, "N7", 0), "N7: readers");
    sa1m_free(ctx, f);
    RESET();
    /* F14 */
    P32(M + 0, POLY);
    t3_refuse(ctx, "F14 points over a polygon list", b, len, SA1_ERR_BAD_FORMAT, "overlap at 0x");
    RESET();
    P32(MS + 20, M);
    t3_refuse(ctx, "F14 UVs over a model", b, len, SA1_ERR_BAD_FORMAT, "overlap at 0x");
    RESET();
    P32(0x0C, M);
    t3_refuse(ctx, "F14 a metadata chunk over a model", b, len, SA1_ERR_BAD_FORMAT, "metadata chunk");
    RESET();
    P32(N0 + 0x30, N1 + 4u);
    t3_refuse(ctx, "F14 two objects 4 bytes apart", b, len, SA1_ERR_BAD_FORMAT, "a object and a object overlap");
    RESET();
    /* F15: every allocation of a good parse failed in turn */
    {
        int64_t at;
        uint32_t fails = 0;
        for (at = 0; at < 64; at++) {
            sa1m_file *g = NULL;
            int64_t live = g_live;
            sa1_status st;
            log_reset();
            g_fail_at = at;
            st = sa1m_parse(ctx, b, len, "F15", &g);
            if (g_fail_at != -2) {          /* every allocation passed: done */
                g_fail_at = -1;
                CHECK(st == SA1_OK, "F15: the parse after the last allocation: %s", sa1_status_string(st));
                sa1m_free(ctx, g);
                break;
            }
            g_fail_at = -1;
            fails++;
            CHECK(st == SA1_ERR_OUT_OF_MEMORY && g == NULL && strstr(sa1_last_error(ctx), "refused: out of memory (") != NULL,
                  "F15: allocation %d failed: %s (%s)", (int)at, sa1_status_string(st), sa1_last_error(ctx));
            CHECK(g_live == live, "F15: allocation %d: the allocator is not balanced", (int)at);
        }
        CHECK(fails >= 3u, "F15: only %u allocations were failed", (unsigned)fails);
    }
    /* F16 */
    {
        sa1m_file *g = (sa1m_file *)1;
        uint32_t lines = g_log_total;
        CHECK(sa1m_parse(NULL, b, len, "F16", &g) == SA1_ERR_INVALID_ARGUMENT && g == NULL, "F16: no context");
        CHECK(sa1m_parse(ctx, NULL, len, "F16", &g) == SA1_ERR_INVALID_ARGUMENT, "F16: no buffer");
        CHECK(sa1m_parse(ctx, b, len, "F16", NULL) == SA1_ERR_INVALID_ARGUMENT, "F16: no out");
        CHECK(g_log_total == lines, "F16: a line was logged");
    }
    /* N1 */
    P32(0x0C, mb_rd32(b + 0x0C) + 2u);
    f = t3_accept(ctx, "N1 unaligned list", b, len, "unreadable (not on a 4-byte boundary): ignored", 1);
    CHECK(f && (f->meta & SA1M_META_BROKEN) && f->chunks == 0u, "N1: meta / chunks");
    sa1m_free(ctx, f);
    RESET();
    P32(mb_rd32(b + 0x0C) + 4u, 0xFFFFFFF8u);
    f = t3_accept(ctx, "N1 a chunk size past the end", b, len, "runs past the end of the file): ignored", 1);
    sa1m_free(ctx, f);
    RESET();
    mb_file_free(&e);
    /* N2: no END */
    k.fig.no_end = 1;
    if (mb_build(&k.fig, &e) == 0) {
        f = t3_accept(ctx, "N2 no END", e.data, e.size, "no END chunk: metadata ignored past 0x", 1);
        CHECK(f && f->chunks == 2u, "N2: chunks %u", f ? (unsigned)f->chunks : 0u);
        sa1m_free(ctx, f);
        mb_file_free(&e);
    }
    k.fig.no_end = 0;
    /* N3: no models */
    k.nodes[0].model = -1;
    k.nodes[2].model = -1;
    if (mb_build(&k.fig, &e) == 0) {
        f = t3_accept(ctx, "N3 no models", e.data, e.size, "note: no models: it draws nothing", 1);
        CHECK(f && f->num_models == 0u && f->draw_tris == 0u, "N3: models");
        if (f)
            CHECK(check_readers(ctx, f, "N3", 0), "N3: readers");
        sa1m_free(ctx, f);
        mb_file_free(&e);
    }
    k.nodes[0].model = 0;
    k.nodes[2].model = 0;
    /* N4: numbers 255, 256, 0x3FFFFFFF */
    {
        static const uint32_t nums[3] = { 255u, 256u, 0x3FFFFFFFu };
        for (i = 0; i < 3u; i++) {
            k.mats[0].texid = nums[i] | (i == 2u ? 0xC0000000u : 0u);
            if (mb_build(&k.fig, &e) != 0)
                continue;
            snprintf(what, sizeof what, "N4 number %u", (unsigned)nums[i]);
            f = t3_accept(ctx, what, e.data, e.size, "numbers 0 to 255 are read", i > 0u);
            if (f != NULL) {
                uint32_t attr = mb_rd32(f->image + e.mats_off[0] + 16u);
                CHECK(i == 0u ? (f->num_texids == 1u && f->texids[0] == 255u && f->tex_over == 0u && (attr & 0x00200000u))
                              : (f->num_texids == 0u && f->tex_over == 1u && !(attr & 0x00200000u) && f->models[0].triangles_textured == 0u),
                      "%s: texids %u, over %u, the image's texture bit %u", what, (unsigned)f->num_texids, (unsigned)f->tex_over,
                      (unsigned)((attr >> 21) & 1u));
                CHECK(check_readers(ctx, f, what, 0), "%s: readers", what);
                sa1m_free(ctx, f);
            }
            mb_file_free(&e);
        }
        k.mats[0].texid = 0;
    }
    free(b);
    mb_kit_free(&k);
    /* N5, N6 and F13 on their own kits */
    for (i = 0; i < 2u; i++) {
        if (mb_kit_modloader(&k, (int)i) != 0)
            continue;
        if (mb_build(&k.fig, &e) == 0) {
            f = t3_accept(ctx, i ? "N5 non-white colours" : "N5 white colours", e.data, e.size, "carry per-corner colours that are not opaque white", (int)i);
            CHECK(f && f->vcolors == 4u && f->vcolor_nonwhite == i, "N5: vcolors %u, non-white %u", f ? (unsigned)f->vcolors : 0u,
                  f ? (unsigned)f->vcolor_nonwhite : 0u);
            sa1m_free(ctx, f);
            mb_file_free(&e);
        }
        mb_kit_free(&k);
    }
    if (mb_kit_curled(&k) == 0) {
        if (mb_build(&k.fig, &e) == 0) {
            f = t3_accept(ctx, "N6 the curled tree", e.data, e.size, "note: 3 nodes set an ignore bit over a stored offset, angle or scale", 1);
            CHECK(f && f->unit_over == 3u, "N6: unit_over %u", f ? (unsigned)f->unit_over : 0u);
            sa1m_free(ctx, f);
            mb_file_free(&e);
        }
        mb_kit_free(&k);
    }
    for (i = 1; i <= 2u; i++) {
        if (mb_kit_dx(&k, i) != 0)
            continue;
        if (mb_build(&k.fig, &e) == 0) {
            if (i == 2u) {
                t3_refuse(ctx, "F13 two DX meshsets", e.data, e.size, SA1_ERR_UNSUPPORTED,
                          "the PC game's in-memory layout (28-byte meshsets), which SA Tools never writes into a model file; save it again as SA1MDL");
            } else {
                f = t3_accept(ctx, "F13 one DX meshset accepted", e.data, e.size, NULL, 0);
                CHECK(f && f->num_meshsets == 1u && f->draw_tris == 2u, "F13: one meshset");
                if (f)
                    CHECK(check_readers(ctx, f, "F13 one", 0), "F13 one: readers");
                sa1m_free(ctx, f);
            }
            mb_file_free(&e);
        }
        mb_kit_free(&k);
    }
    /* F13 keeps its place now that the probes run after the main reading (sa1_mdlfile.c mf_probe_models): a DX model 0 that reads both ways is named
       before model 1's own failure (its first meshset names material 2 of 2, which both readings refuse) */
    if (mb_kit_dx(&k, 2u) == 0) {
        mb_figure two = k.fig;
        mb_model md2[2];
        mb_node nd2[2];
        md2[0] = md2[1] = k.models[0];
        nd2[0] = nd2[1] = k.nodes[0];
        nd2[1].parent = 0;
        nd2[1].model = 1;
        two.nodes = nd2;
        two.num_nodes = 2;
        two.models = md2;
        two.num_models = 2;
        if (mb_build(&two, &e) == 0) {
            char words[160];
            uint8_t *tm = e.data + e.meshsets_off[1];
            mb_wr16(tm, (uint16_t)((((uint32_t)tm[0] | (uint32_t)tm[1] << 8) & 0xC000u) | 2u));
            snprintf(words, sizeof words, "the model at 0x%X: the PC game's in-memory layout", (unsigned)e.model_off[0]);
            t3_refuse(ctx, "F13 before a later model's failure", e.data, e.size, SA1_ERR_UNSUPPORTED, words);
            mb_file_free(&e);
        } else {
            CHECK(0, "F13 before a later model's failure: the builder refused its figure");
        }
        mb_kit_free(&k);
    }
}

/* ---- T4: the ceilings, exactly and one past ------------------------------------------------------------------------------------------------------- */
static float g_tri_pts[9] = { 0, 0, 0, 1, 0, 0, 0, 1, 0 };
static uint16_t g_tri_head[1] = { 3 };
static uint16_t g_tri_idx[3] = { 0, 1, 2 };
static mb_material g_mat0 = { 0xFFFFFFFFu, 0, 11.0f, 0, MB_USE_TEXTURE };
static mb_meshset g_tri_ms = { 3, 0, 1, g_tri_head, g_tri_idx, 3, NULL, NULL, 0, 0 };
static mb_model g_tri_model = { 3, g_tri_pts, NULL, 1, &g_tri_ms, 1, &g_mat0, { 0, 0, 0 }, 1.0f };

static void node_init(mb_node *nd, int32_t parent, int32_t model)
{
    memset(nd, 0, sizeof *nd);
    nd->parent = parent;
    nd->model = model;
    nd->scl[0] = nd->scl[1] = nd->scl[2] = 1.0f;
}

static sa1m_file *t4_ok(sa1_context *ctx, const char *what, const mb_figure *fig, mb_file *e)
{
    sa1m_file *f = NULL;
    sa1_status st;
    if (mb_build(fig, e) != 0) {
        CHECK(0, "%s: the builder refused its figure", what);
        return NULL;
    }
    log_reset();
    st = sa1m_parse(ctx, e->data, e->size, what, &f);
    CHECK(st == SA1_OK, "%s: parse %s (%s)", what, sa1_status_string(st), sa1_last_error(ctx));
    if (f != NULL)
        check_numbers(f, e, fig, what);
    return f;
}

static void t4_no(sa1_context *ctx, const char *what, const mb_figure *fig, sa1_status want, const char *words)
{
    mb_file e;
    if (mb_build(fig, &e) != 0) {
        CHECK(0, "%s: the builder refused its figure", what);
        return;
    }
    t3_refuse(ctx, what, e.data, e.size, want, words);
    mb_file_free(&e);
}

/* the meshsets s0 + 1 .. s1 - 1 of the model whose array is at msa: one polygon, the list of meshset `from` (a shared list: same kind, same place) */
static void share_list(mb_file *e, uint32_t msa, uint32_t from, uint32_t s0, uint32_t s1)
{
    uint32_t s, list = mb_rd32(e->data + msa + 24u * from + 4u);
    for (s = s0; s < s1; s++) {
        mb_wr16(e->data + msa + 24u * s + 2u, 1);
        mb_wr32(e->data + msa + 24u * s + 4u, list);
    }
}

static void t4(sa1_context *ctx)
{
    mb_figure fig;
    mb_file e;
    sa1m_file *f;
    mb_node *nd = (mb_node *)calloc(300, sizeof(mb_node));
    mb_model *md = (mb_model *)calloc(300, sizeof(mb_model));
    mb_meshset *ms = (mb_meshset *)calloc(300, sizeof(mb_meshset));
    mb_material *mats = (mb_material *)calloc(300, sizeof(mb_material));
    float *pts = (float *)calloc(3u * 65536u, sizeof(float));
    uint16_t *idx = (uint16_t *)calloc((1u << 20) + 64u, sizeof(uint16_t)), heads[40];
    uint32_t i;
    printf("T4 the ceilings\n");
    if (!nd || !md || !ms || !mats || !pts || !idx)
        goto done;
    /* nodes: 256, then 257 */
    node_init(&nd[0], -1, 0);
    for (i = 1; i < 300u; i++)
        node_init(&nd[i], 0, -1);
    memset(&fig, 0, sizeof fig);
    fig.version = 3;
    fig.nodes = nd;
    fig.models = &g_tri_model;
    fig.num_models = 1;
    fig.num_nodes = 256;
    f = t4_ok(ctx, "T4 256 nodes", &fig, &e);
    sa1m_free(ctx, f);
    mb_file_free(&e);
    fig.num_nodes = 257;
    t4_no(ctx, "T4 257 nodes", &fig, SA1_ERR_LIMIT, "more than 256 nodes");
    /* 256 distinct models (one a node: 257 models cannot be held by 256 nodes, so "more than 256 models" is a guard no file reaches) */
    for (i = 0; i < 256u; i++) {
        md[i] = g_tri_model;
        nd[i].model = (int32_t)i;
    }
    fig.models = md;
    fig.num_models = 256;
    fig.num_nodes = 256;
    f = t4_ok(ctx, "T4 256 models", &fig, &e);
    CHECK(f && f->num_models == 256u, "T4 256 models");
    sa1m_free(ctx, f);
    mb_file_free(&e);
    /* depth 32, then 33 */
    for (i = 0; i < 40u; i++)
        node_init(&nd[i], (int32_t)i - 1, i == 0u ? 0 : -1);
    fig.models = &g_tri_model;
    fig.num_models = 1;
    fig.num_nodes = 33;
    f = t4_ok(ctx, "T4 depth 32", &fig, &e);
    CHECK(f && f->max_depth == 32u, "T4 depth 32");
    sa1m_free(ctx, f);
    mb_file_free(&e);
    fig.num_nodes = 34;
    t4_no(ctx, "T4 depth 33", &fig, SA1_ERR_LIMIT, "deeper than 32");
    /* 65,535 points, then 65,536 */
    node_init(&nd[0], -1, 0);
    md[0] = g_tri_model;
    md[0].points = pts;
    md[0].num_points = 65535;
    fig.models = md;
    fig.num_nodes = 1;
    f = t4_ok(ctx, "T4 65535 points", &fig, &e);
    CHECK(f && f->draw_points == 65535u, "T4 65535 points");
    if (f)
        CHECK(check_readers(ctx, f, "T4 65535 points", 0), "T4 65535 points: readers");
    sa1m_free(ctx, f);
    mb_file_free(&e);
    md[0].num_points = 65536;
    t4_no(ctx, "T4 65536 points", &fig, SA1_ERR_LIMIT, "65536 vertices (at most 65535)");
    /* 256 materials of the numbers 0 .. 255, then 257 materials */
    for (i = 0; i < 257u; i++) {
        mats[i] = g_mat0;
        mats[i].texid = i & 0xFFu;
    }
    md[0] = g_tri_model;
    md[0].mats = mats;
    md[0].num_mats = 256;
    f = t4_ok(ctx, "T4 the numbers 0 to 255", &fig, &e);
    CHECK(f && f->num_texids == 256u && f->texids[255] == 255u && f->tex_over == 0u, "T4 256 numbers: %u", f ? (unsigned)f->num_texids : 0u);
    sa1m_free(ctx, f);
    mb_file_free(&e);
    md[0].num_mats = 257;
    t4_no(ctx, "T4 257 materials", &fig, SA1_ERR_LIMIT, "257 materials (at most 256)");
    /* 256 meshsets in a model, then 257 */
    for (i = 0; i < 257u; i++)
        ms[i] = g_tri_ms;
    md[0] = g_tri_model;
    md[0].meshsets = ms;
    md[0].num_meshsets = 256;
    f = t4_ok(ctx, "T4 256 meshsets in a model", &fig, &e);
    CHECK(f && f->draw_tris == 256u, "T4 256 meshsets");
    sa1m_free(ctx, f);
    mb_file_free(&e);
    md[0].num_meshsets = 257;
    t4_no(ctx, "T4 257 meshsets in a model", &fig, SA1_ERR_LIMIT, "257 meshsets (at most 256)");
    /* 4,096 meshsets in a file, then 4,097 */
    for (i = 0; i < 17u; i++) {
        md[i] = g_tri_model;
        md[i].meshsets = ms;
        md[i].num_meshsets = i < 16u ? 256u : 1u;
        node_init(&nd[i], i == 0u ? -1 : 0, (int32_t)i);
    }
    fig.num_models = 17;
    fig.num_nodes = 16;
    f = t4_ok(ctx, "T4 4096 meshsets", &fig, &e);
    CHECK(f && f->num_meshsets == 4096u, "T4 4096 meshsets");
    sa1m_free(ctx, f);
    mb_file_free(&e);
    fig.num_nodes = 17;
    t4_no(ctx, "T4 4097 meshsets", &fig, SA1_ERR_LIMIT, "more than 4096 meshsets");
    /* 1,048,576 corners in a meshset (degenerate strips: no triangle), then one more */
    node_init(&nd[0], -1, 0);
    fig.num_nodes = 1;
    fig.num_models = 1;
    for (i = 0; i < 32u; i++)
        heads[i] = 32767;
    heads[32] = 32;
    ms[0] = g_tri_ms;
    ms[0].heads = heads;
    ms[0].idx = idx;
    ms[0].num_polys = 33;
    ms[0].num_corners = 32u * 32767u + 32u;
    md[0] = g_tri_model;
    md[0].meshsets = ms;
    md[0].num_meshsets = 1;
    md[0].num_points = 1;
    f = t4_ok(ctx, "T4 1048576 corners", &fig, &e);
    CHECK(f && f->models[0].corners == 1048576u && f->draw_tris == 0u, "T4 1048576 corners");
    sa1m_free(ctx, f);
    mb_file_free(&e);
    heads[32] = 33;
    ms[0].num_corners++;
    t4_no(ctx, "T4 1048577 corners", &fig, SA1_ERR_LIMIT, "more than 1048576 corners");
    /* 4,194,304 polygons + corners in a file (128 meshsets sharing one list of 32,767 corners), then one more */
    heads[0] = 32767;
    heads[1] = 0;
    ms[0].heads = heads;
    ms[0].num_polys = 1;
    ms[0].num_corners = 32767;
    for (i = 1; i < 128u; i++) {
        ms[i] = g_tri_ms;
        ms[i].num_polys = 0;
    }
    ms[128] = g_tri_ms;
    ms[128].heads = heads + 1;
    ms[128].num_corners = 0;
    md[0].num_meshsets = 128;
    if (mb_build(&fig, &e) == 0) {
        share_list(&e, e.meshsets_off[0], 0, 1, 128);
        log_reset();
        f = NULL;
        CHECK(sa1m_parse(ctx, e.data, e.size, "T4 4194304 entries", &f) == SA1_OK, "T4 4194304 entries: %s", sa1_last_error(ctx));
        sa1m_free(ctx, f);
        mb_file_free(&e);
    }
    md[0].num_meshsets = 129;
    if (mb_build(&fig, &e) == 0) {
        share_list(&e, e.meshsets_off[0], 0, 1, 128);
        t3_refuse(ctx, "T4 4194305 entries", e.data, e.size, SA1_ERR_LIMIT, "the polygon lists hold more than 4194304 entries");
        mb_file_free(&e);
    }
    /* 131,072 points drawn, then one more */
    md[0] = g_tri_model;
    md[0].points = pts;
    md[0].num_points = 65535;
    md[0].num_meshsets = 0;
    md[1] = md[0];
    md[2] = g_tri_model;
    md[2].num_points = 2;
    md[2].num_meshsets = 0;
    node_init(&nd[0], -1, 0);
    node_init(&nd[1], 0, 1);
    node_init(&nd[2], 0, 2);
    fig.num_nodes = 3;
    fig.num_models = 3;
    f = t4_ok(ctx, "T4 131072 points drawn", &fig, &e);
    CHECK(f && f->draw_points == 131072u, "T4 131072 points");
    sa1m_free(ctx, f);
    mb_file_free(&e);
    md[2].num_points = 3;
    t4_no(ctx, "T4 131073 points drawn", &fig, SA1_ERR_LIMIT, "the figure draws 131073 vertices (at most 131072)");
    /* 262,144 triangles drawn, then one more */
    for (i = 0; i < (1u << 20); i++)
        idx[i] = (uint16_t)(i & 3u);
    for (i = 0; i < 8u; i++)
        heads[i] = 32767;
    heads[8] = 26;
    ms[0] = g_tri_ms;
    ms[0].heads = heads;
    ms[0].idx = idx;
    ms[0].num_polys = 9;
    ms[0].num_corners = 8u * 32767u + 26u;
    md[0] = g_tri_model;
    md[0].points = pts;
    md[0].num_points = 4;
    md[0].meshsets = ms;
    fig.num_nodes = 1;
    fig.num_models = 1;
    f = t4_ok(ctx, "T4 262144 triangles drawn", &fig, &e);
    CHECK(f && f->draw_tris == 262144u, "T4 262144 triangles: %u", f ? (unsigned)f->draw_tris : 0u);
    if (f)
        CHECK(check_readers(ctx, f, "T4 262144 triangles", 0), "T4 262144 triangles: readers");
    sa1m_free(ctx, f);
    mb_file_free(&e);
    heads[8] = 27;
    ms[0].num_corners++;
    t4_no(ctx, "T4 262145 triangles drawn", &fig, SA1_ERR_LIMIT, "the figure draws 262145 triangles (at most 262144)");
    /* 64 metadata chunks, then 65 (N1: the walk stops at 64), and 4,194,304 bytes, then one more */
    {
        mb_kit k;
        mb_chunk ch[64];
        memset(ch, 0, sizeof ch);
        for (i = 0; i < 64u; i++)
            ch[i].type = 0x00585443u + i;   /* the test's own types */
        if (mb_kit_cube(&k, 3) == 0) {
            k.fig.chunks = ch;
            k.fig.num_chunks = 61;
            if (mb_build(&k.fig, &e) == 0) {
                f = t3_accept(ctx, "T4 64 chunks", e.data, e.size, "more than 64 chunks", 0);
                CHECK(f && f->chunks == 64u && !(f->meta & SA1M_META_BROKEN), "T4 64 chunks: %u", f ? (unsigned)f->chunks : 0u);
                sa1m_free(ctx, f);
                mb_file_free(&e);
            }
            k.fig.num_chunks = 62;
            if (mb_build(&k.fig, &e) == 0) {
                f = t3_accept(ctx, "T4 65 chunks", e.data, e.size, "unreadable (more than 64 chunks): ignored", 1);
                CHECK(f && f->chunks == 64u && (f->meta & SA1M_META_BROKEN), "T4 65 chunks: %u", f ? (unsigned)f->chunks : 0u);
                sa1m_free(ctx, f);
                mb_file_free(&e);
            }
            k.fig.num_chunks = 1;
            ch[0].size = 0;
            if (mb_build(&k.fig, &e) == 0) {
                uint32_t s0 = e.size;
                mb_file_free(&e);
                ch[0].size = SA1M_MAX_FILE - s0;
                if (mb_build(&k.fig, &e) == 0) {
                    f = t3_accept(ctx, "T4 4194304 bytes", e.data, e.size, NULL, 0);
                    CHECK(f && f->bytes == SA1M_MAX_FILE, "T4 4194304 bytes: %u", f ? (unsigned)f->bytes : 0u);
                    sa1m_free(ctx, f);
                    mb_file_free(&e);
                }
                ch[0].size += 4u;     /* + 1 is absorbed by the builder's 4-byte alignment of the next chunk; T3's F1 has the 4 MiB + 1 buffer */
                if (mb_build(&k.fig, &e) == 0) {
                    t3_refuse(ctx, "T4 4194308 bytes", e.data, e.size, SA1_ERR_LIMIT, "the file is 4194308 bytes");
                    mb_file_free(&e);
                }
            }
            mb_kit_free(&k);
        }
    }
done:
    free(nd);
    free(md);
    free(ms);
    free(mats);
    free(pts);
    free(idx);
}

/* ---- T6: the worst case's time (printed) ---------------------------------------------------------------------------------------------------------- */
static void t6(sa1_context *ctx)
{
    mb_figure fig;
    mb_file e;
    mb_node *nd = (mb_node *)calloc(256, sizeof(mb_node));
    mb_model *md = (mb_model *)calloc(16, sizeof(mb_model));
    mb_meshset *ms = (mb_meshset *)calloc(16u * 256u, sizeof(mb_meshset));
    float *pts = (float *)calloc(3u * 8192u, sizeof(float)), *nrm = (float *)calloc(3u * 8192u, sizeof(float));
    uint16_t *ring = (uint16_t *)calloc(16386u, sizeof(uint16_t)), *zeros = (uint16_t *)calloc(962u, sizeof(uint16_t));
    uint16_t h_ring = 16386, h_zero = 962;
    mb_chunk pad;
    uint32_t i, m;
    printf("T6 the worst case (printed, not a gate)\n");
    if (!nd || !md || !ms || !pts || !nrm || !ring || !zeros)
        goto done;
    for (i = 0; i < 8192u; i++) {
        pts[3u * i] = (float)(i % 97u) * 0.01f;
        pts[3u * i + 1u] = (float)(i / 97u) * 0.01f;
        nrm[3u * i + 1u] = 1.0f;
    }
    for (i = 0; i < 16386u; i++)
        ring[i] = (uint16_t)(i & 3u);
    for (m = 0; m < 16u; m++) {
        mb_meshset *s = ms + 256u * m;
        s[0] = g_tri_ms;
        s[0].heads = &h_ring;
        s[0].idx = ring;
        s[0].num_corners = 16386;
        for (i = 1; i < 256u; i++) {
            s[i] = g_tri_ms;
            s[i].num_polys = (m == 0u && i == 1u) ? 1u : 0u;
            s[i].heads = &h_zero;
            s[i].idx = zeros;
            s[i].num_corners = 962;
        }
        md[m] = g_tri_model;
        md[m].num_points = 8192;
        md[m].points = pts;
        md[m].normals = nrm;
        md[m].num_meshsets = 256;
        md[m].meshsets = s;
    }
    node_init(&nd[0], -1, 0);
    for (i = 1; i <= 32u; i++)
        node_init(&nd[i], (int32_t)i - 1, i < 16u ? (int32_t)i : -1);
    for (i = 33; i < 256u; i++)
        node_init(&nd[i], 0, -1);
    memset(&fig, 0, sizeof fig);
    fig.version = 3;
    fig.nodes = nd;
    fig.num_nodes = 256;
    fig.models = md;
    fig.num_models = 16;
    memset(&pad, 0, sizeof pad);
    pad.type = 0x00444150u;
    fig.chunks = &pad;
    fig.num_chunks = 1;
    if (mb_build(&fig, &e) == 0) {
        uint32_t s0 = e.size;
        mb_file_free(&e);
        pad.size = s0 < SA1M_MAX_FILE ? SA1M_MAX_FILE - s0 : 0u;
        if (mb_build(&fig, &e) == 0) {
            sa1m_file *f = NULL;
            sa1_status st;
            double t0, t1;
            uint32_t list = mb_rd32(e.data + e.meshsets_off[0] + 24u + 4u);
            for (m = 0; m < 16u; m++) {
                uint32_t s;
                for (s = (m == 0u ? 2u : 1u); s < 256u; s++) {
                    mb_wr16(e.data + e.meshsets_off[m] + 24u * s + 2u, 1);
                    mb_wr32(e.data + e.meshsets_off[m] + 24u * s + 4u, list);
                }
            }
            log_reset();
            t0 = tu_now_ms();
            st = sa1m_parse(ctx, e.data, e.size, "T6", &f);
            t1 = tu_now_ms();
            CHECK(st == SA1_OK, "T6: %s", sa1_last_error(ctx));
            if (f != NULL)
                printf("T6: %u bytes, %u nodes (depth %u), %u models, %u meshsets, %u points and %u triangles drawn: parsed in %.2f ms\n",
                       (unsigned)f->bytes, (unsigned)f->num_nodes, (unsigned)f->max_depth, (unsigned)f->num_models, (unsigned)f->num_meshsets,
                       (unsigned)f->draw_points, (unsigned)f->draw_tris, t1 - t0);
            sa1m_free(ctx, f);
            mb_file_free(&e);
        }
    }
done:
    free(nd);
    free(md);
    free(ms);
    free(pts);
    free(nrm);
    free(ring);
    free(zeros);
}

/* ---- T4 probe: the F13 probes' work bound, crafted and timed (r1b-verify-fmt's finding; gsa1_100_skins.md 0.3 item 19, K33) -------------------------
 * 256 models of two empty 24-byte meshsets whose 28-byte reading (zero last words) holds a second meshset of 33 strips and 1,048,576 corners
 * (SA1M_MAX_CORNERS); all 256 share one list in a metadata chunk, and its very last corner names vertex 4 of 4, so every probe decodes the whole list and
 * fails at its end. When each probe counted from the main reading's count alone, the file cost 256 whole lists (about 268 million entries); now all probes
 * share what the main reading left of SA1M_MAX_STREAM. Accepted either way (no model draws anything). With model 0's second record cut to its first strip
 * (32,767 corners; its UV word, the model's points word, then names an array inside the file), model 0's probe reads and F13 names it. */
static void t4_probe(sa1_context *ctx)
{
    static const float pts4[12] = { 0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0 };
    const uint32_t strips = 33u, corners = 32u * 32767u + 32u, list_bytes = 2u * (33u + 32u * 32767u + 32u);
    mb_meshset ms2[2];
    mb_model *md = (mb_model *)calloc(256, sizeof(mb_model));
    mb_node *nd = (mb_node *)calloc(256, sizeof(mb_node));
    uint8_t *list = (uint8_t *)calloc(list_bytes + 4u, 1);
    uint32_t i, j, at = 0, c, ok = 1;
    mb_chunk pad;
    mb_figure fig;
    mb_file e;
    printf("T4 probe: the F13 probes' work bound (crafted, timed)\n");
    if (!md || !nd || !list) {
        CHECK(0, "T4 probe: memory");
        goto done;
    }
    for (i = 0; i < strips; i++) {
        uint32_t n = i + 1u < strips ? 32767u : 32u;
        mb_wr16(list + at, (uint16_t)n);
        at += 2u;
        for (j = 0; j < n; j++, at += 2u)
            mb_wr16(list + at, (uint16_t)(i + 1u == strips && j + 1u == n ? 4u : (j & 3u)));
    }
    memset(ms2, 0, sizeof ms2);
    for (i = 0; i < 256u; i++) {
        md[i].num_points = 4;
        md[i].points = pts4;
        md[i].num_meshsets = 2;
        md[i].meshsets = ms2;
        md[i].radius = 1.0f;
        node_init(&nd[i], i == 0u ? -1 : 0, (int32_t)i);
    }
    memset(&pad, 0, sizeof pad);
    pad.type = 0x00444150u;
    pad.size = (list_bytes + 3u) & ~3u;
    pad.data = list;
    memset(&fig, 0, sizeof fig);
    fig.version = 3;
    fig.nodes = nd;
    fig.num_nodes = 256;
    fig.models = md;
    fig.num_models = 256;
    fig.chunks = &pad;
    fig.num_chunks = 1;
    if (mb_build(&fig, &e) != 0) {
        CHECK(0, "T4 probe: the builder refused its figure");
        goto done;
    }
    /* the chunk's data in the file */
    at = 0;
    c = e.meta;
    while (c != 0u && c + 8u <= e.size && at == 0u) {
        uint32_t type = mb_rd32(e.data + c);
        if (type == pad.type)
            at = c + 8u;
        else if (type == 0x00444E45u)
            break;
        else
            c += 8u + mb_rd32(e.data + c + 4u);
    }
    ok = at != 0u && (at & 1u) == 0u && at + list_bytes <= e.size;
    /* each model: record 0 of the 28-byte reading is meshset 0 (empty) with the 24-byte meshset 1's first word (zero) as its last word; record 1 is meshset
       1's pointer words (an empty meshset's, never read by the main reading) and the model's points and normals words (no normals: its last word 0) */
    for (i = 0; i < 256u && ok; i++) {
        uint8_t *a = e.data + e.meshsets_off[i];
        ok = e.model_off[i] == e.meshsets_off[i] + 48u && mb_rd32(a + 24u) == 0u && mb_rd32(a + 52u) == 0u;
        mb_wr16(a + 28u, (uint16_t)0xC000u);
        mb_wr16(a + 30u, (uint16_t)strips);
        mb_wr32(a + 32u, at);
        mb_wr32(a + 36u, 0);
        mb_wr32(a + 40u, 0);
        mb_wr32(a + 44u, 0);
    }
    CHECK(ok, "T4 probe: the built file is not laid out as this case assumes");
    if (ok) {
        sa1m_file *f = NULL;
        sa1_status st;
        double t0, t1;
        char words[160];
        log_reset();
        t0 = tu_now_ms();
        st = sa1m_parse(ctx, e.data, e.size, "T4 probe", &f);
        t1 = tu_now_ms();
        CHECK(st == SA1_OK && f != NULL && f->num_models == 256u && f->num_meshsets == 512u && f->draw_tris == 0u, "T4 probe: %s (%s)",
              sa1_status_string(st), sa1_last_error(ctx));
        printf("T4 probe: %u models, each probe's list %u corners failing at its end: parsed in %.2f ms (%s)\n", 256u, (unsigned)corners, t1 - t0,
               st == SA1_OK ? "read" : "refused");
        if (sizeof(void *) == 8u)
            CHECK(t1 - t0 < 50.0, "T4 probe: %.2f ms (at most 50 on x64)", t1 - t0);
        sa1m_free(ctx, f);
        mb_wr16(e.data + e.meshsets_off[0] + 30u, 1u);
        snprintf(words, sizeof words, "the model at 0x%X: the PC game's in-memory layout", (unsigned)e.model_off[0]);
        t3_refuse(ctx, "T4 probe, the list whole", e.data, e.size, SA1_ERR_UNSUPPORTED, words);
    }
    mb_file_free(&e);
done:
    free(md);
    free(nd);
    free(list);
}

/* ---- T8: relocation ------------------------------------------------------------------------------------------------------------------------------- */
static void t8_one(sa1_context *ctx, const char *what, const mb_figure *fig)
{
    const uint32_t base = 0x10000000u;
    mb_file e;
    sa1m_file *f;
    uint8_t *copy;
    uint32_t i, nz = 0, bad = 0;
    f = t2_one(ctx, what, fig, &e);
    if (f == NULL) {
        mb_file_free(&e);
        return;
    }
    copy = (uint8_t *)malloc(f->size);
    if (copy == NULL)
        goto done;
    memcpy(copy, f->image, f->size);
    CHECK(sa1m_relocate(f, base, base + 0x00800000u) == SA1_OK && f->base == base, "%s: relocate", what);
    for (i = 0; i < e.num_ptrs; i++) {
        const mb_ptr *p = &e.ptrs[i];
        uint32_t got = mb_rd32(f->image + p->off), want = p->value ? p->value + base : 0u;
        nz += p->value != 0u;
        bad += got != want;
    }
    CHECK(bad == 0u, "%s: %u of %u pointer fields are not the builder's + base", what, (unsigned)bad, (unsigned)e.num_ptrs);
    CHECK(f->num_fixups == nz, "%s: %u fixups, the builder wrote %u non-zero pointers", what, (unsigned)f->num_fixups, (unsigned)nz);
    for (i = 0; i < f->num_nodes; i++)
        CHECK(f->nodes[i].off == e.node_off[i] + base, "%s: node %u not moved", what, (unsigned)i);
    CHECK(f->root == e.root + base, "%s: the root not moved", what);
    CHECK(check_readers(ctx, f, what, 0), "%s: the readers on the moved image", what);
    CHECK(sa1m_read(f, 0, 4) == NULL && sa1m_read(f, base, 4) == NULL && sa1m_read(f, base + f->region - 1u, 1) == NULL, "%s: reads below region",
          what);
    CHECK(sa1m_read(f, base + f->size, 1) == NULL && sa1m_read(f, base + f->size - 4u, 4) != NULL && sa1m_read(f, f->root, 0x34) == f->image + e.root,
          "%s: reads at the end", what);
    CHECK(sa1m_read(f, (base + e.root) | 0x80000000u, 0x34) != NULL, "%s: the masked read", what);
    CHECK(sa1m_relocate(f, base + 4u, 0) == SA1_ERR_INVALID_ARGUMENT && f->base == base, "%s: an unaligned base", what);
    CHECK(sa1m_relocate(f, base + 0x00800000u - 16u, base + 0x00800000u) == SA1_ERR_LIMIT && f->base == base, "%s: past the window", what);
    CHECK(sa1m_relocate(f, 0xFFFFFFF0u, 0) == SA1_ERR_LIMIT, "%s: past 4 GiB", what);
    CHECK(sa1m_relocate(f, base + 16u, 0) == SA1_OK && f->root == e.root + base + 16u, "%s: moved again", what);
    CHECK(sa1m_relocate(f, 0, 0) == SA1_OK && memcmp(f->image, copy, f->size) == 0 && f->root == e.root, "%s: moved back", what);
    CHECK(sa1m_relocate(NULL, base, 0) == SA1_ERR_INVALID_ARGUMENT, "%s: NULL", what);
done:
    free(copy);
    sa1m_free(ctx, f);
    mb_file_free(&e);
}

static void t8(sa1_context *ctx)
{
    mb_kit k;
    printf("T8 relocation\n");
    if (mb_kit_cube(&k, 3) == 0) {
        t8_one(ctx, "T8 cube", &k.fig);
        mb_kit_free(&k);
    }
    if (mb_kit_modloader(&k, 0) == 0) {
        t8_one(ctx, "T8 Mod Loader shape", &k.fig);
        mb_kit_free(&k);
    }
    if (mb_kit_curled(&k) == 0) {
        t8_one(ctx, "T8 curled", &k.fig);
        mb_kit_free(&k);
    }
    if (mb_kit_packed(&k) == 0) {
        t8_one(ctx, "T8 polygon normals (T10's layout)", &k.fig);
        mb_kit_free(&k);
    }
}

/* ---- T9: the labels ------------------------------------------------------------------------------------------------------------------------------- */
#if defined(SA1_API_SKIN_FILE)
/* libsa1.h's sa1_skin_item / sa1_skin_item_info and their constants are sa1m_item / sa1m_item_info field for field (sa1_mdlfile.h) */
typedef char t9_item_size[sizeof(sa1m_item) == sizeof(sa1_skin_item) ? 1 : -1];
typedef char t9_item_fields[(offsetof(sa1m_item, kind) == offsetof(sa1_skin_item, kind) && offsetof(sa1m_item, index) == offsetof(sa1_skin_item, index)
                             && offsetof(sa1m_item, label) == offsetof(sa1_skin_item, label)
                             && offsetof(sa1m_item, label_len) == offsetof(sa1_skin_item, label_len)) ? 1 : -1];
typedef char t9_info_size[sizeof(sa1m_item_info) == sizeof(sa1_skin_item_info) ? 1 : -1];
typedef char t9_info_fields[(offsetof(sa1m_item_info, file) == offsetof(sa1_skin_item_info, file)
                             && offsetof(sa1m_item_info, found) == offsetof(sa1_skin_item_info, found)
                             && offsetof(sa1m_item_info, node) == offsetof(sa1_skin_item_info, node)
                             && offsetof(sa1m_item_info, also) == offsetof(sa1_skin_item_info, also)) ? 1 : -1];
typedef char t9_consts[(SA1M_ITEM_OBJECT == SA1_SKIN_ITEM_OBJECT && SA1M_ITEM_ACTION == SA1_SKIN_ITEM_ACTION && SA1M_ITEM_ATTACH == SA1_SKIN_ITEM_ATTACH
                        && SA1M_FOUND_NONE == SA1_SKIN_FOUND_NONE && SA1M_FOUND_NODE == SA1_SKIN_FOUND_NODE
                        && SA1M_FOUND_ATTACH == SA1_SKIN_FOUND_ATTACH && SA1M_FOUND_OTHER == SA1_SKIN_FOUND_OTHER
                        && SA1M_FOUND_KIND == SA1_SKIN_FOUND_KIND && SA1M_MAX_ITEMS == SA1_SKIN_ITEMS_MAX && SA1M_LABEL_MAX == SA1_SKIN_LABEL_MAX
                        && SA1M_MAX_LABELS == SA1_SKIN_LABELS_MAX) ? 1 : -1];
#define T9_LAYOUT "checked against libsa1.h's sa1_skin_item at compile time"
#else
#define T9_LAYOUT "libsa1.h has no SA1_API_SKIN_FILE yet: not checked"
#endif

static void item(sa1m_item *it, uint32_t kind, const char *label, uint32_t len)
{
    it->kind = kind;
    it->index = 0;
    it->label = label;
    it->label_len = len ? len : (uint32_t)strlen(label);
}

/* parse e, look its labels up as file `index` (placed against a no-access page when g != NULL) */
static sa1m_file *t9_find(sa1_context *ctx, sa1m_items *s, const mb_file *e, uint32_t index, const char *what, gp *g, int end)
{
    sa1m_file *f = NULL;
    const uint8_t *p = g ? gp_place(g, e->data, e->size, end) : e->data;
    if (p == NULL)
        p = e->data;
    if (sa1m_parse(ctx, p, e->size, what, &f) != SA1_OK) {
        CHECK(0, "%s: parse: %s", what, sa1_last_error(ctx));
        return NULL;
    }
    CHECK(sa1m_labels_find(ctx, s, f, p, e->size, index, what) == SA1_OK, "%s: labels_find: %s", what, sa1_last_error(ctx));
    return f;
}

static void t9(sa1_context *ctx)
{
    static const char *const vname[4] = { "v0", "v1", "v2", "v3" };
    sa1m_item it[16];
    sa1m_item_info out[16];
    sa1m_items s;
    mb_kit k;
    mb_file e;
    sa1m_file *f, *f2;
    gp g;
    uint32_t v, i;
    char what[64], q256[300], r255[300];
    printf("T9 the labels (layouts: %s)\n", T9_LAYOUT);
    memset(&g, 0, sizeof g);
    if (gp_init(&g, 2u << 20) != 0)
        CHECK(0, "T9: guard pages");
    item(&it[0], SA1M_ITEM_OBJECT, "aa", 0);
    item(&it[1], SA1M_ITEM_ACTION, "ab", 0);
    item(&it[2], SA1M_ITEM_ATTACH, "ad", 0);
    item(&it[3], SA1M_ITEM_ATTACH, "ac", 0);
    item(&it[4], SA1M_ITEM_OBJECT, "ad", 0);
    item(&it[5], SA1M_ITEM_OBJECT, "zz", 0);
    item(&it[6], SA1M_ITEM_ACTION, "aa", 0);
    item(&it[7], SA1M_ITEM_OBJECT, "a", 0);
    item(&it[8], SA1M_ITEM_OBJECT, "aaa", 0);
    /* versions 0-3, both guard placements */
    for (v = 0; v < 4u; v++) {
        int end;
        if (mb_kit_cube(&k, v) != 0 || mb_build(&k.fig, &e) != 0) {
            CHECK(0, "T9: the cube %s", vname[v]);
            mb_kit_free(&k);
            continue;
        }
        for (end = 0; end < 2; end++) {
            snprintf(what, sizeof what, "T9 cube %s %s", vname[v], end ? "end" : "start");
            CHECK(sa1m_items_begin(ctx, &s, it, 9, out) == SA1_OK, "%s: begin", what);
            f = t9_find(ctx, &s, &e, 5, what, g.base ? &g : NULL, end);
            if (v == 0u) {
                CHECK(s.found == 0u && out[0].file == SA1M_NONE, "%s: version 0 has no labels", what);
            } else if (f != NULL) {
                CHECK(out[0].file == 5u && out[0].found == SA1M_FOUND_NODE && out[0].node == 0u, "%s: aa object: %u %u %u", what, (unsigned)out[0].file,
                      (unsigned)out[0].found, (unsigned)out[0].node);
                CHECK(out[1].found == SA1M_FOUND_NODE && out[1].node == 1u, "%s: ab action", what);
                CHECK(out[2].found == SA1M_FOUND_ATTACH && out[2].node == 0u, "%s: ad attach: %u %u", what, (unsigned)out[2].found, (unsigned)out[2].node);
                CHECK(out[3].found == SA1M_FOUND_KIND && out[3].node == 2u, "%s: ac attach names an object", what);
                CHECK(out[4].found == SA1M_FOUND_KIND && out[4].node == 0u, "%s: ad object names a model", what);
                CHECK(out[5].file == SA1M_NONE && out[5].found == SA1M_FOUND_NONE && out[5].node == SA1M_NONE, "%s: zz not found", what);
                CHECK(out[6].found == SA1M_FOUND_NODE && out[6].node == 0u, "%s: aa action", what);
                CHECK(out[7].file == SA1M_NONE && out[8].file == SA1M_NONE, "%s: a / aaa (prefixes) not found", what);
                CHECK(s.found == 6u && s.entries == 4u && s.bad == 0u && out[0].also == 0u, "%s: found %u entries %u", what, (unsigned)s.found,
                      (unsigned)s.entries);
            }
            sa1m_items_end(ctx, &s);
            sa1m_free(ctx, f);
        }
        mb_file_free(&e);
        mb_kit_free(&k);
    }
    /* two files: the first wins, the second counts in `also` */
    if (mb_kit_cube(&k, 3) == 0 && mb_build(&k.fig, &e) == 0) {
        CHECK(sa1m_items_begin(ctx, &s, it, 9, out) == SA1_OK, "T9 two files: begin");
        f = t9_find(ctx, &s, &e, 0, "T9 file 0", NULL, 0);
        f2 = t9_find(ctx, &s, &e, 1, "T9 file 1", NULL, 0);
        CHECK(out[0].file == 0u && out[0].also == 1u && out[1].also == 1u && out[5].also == 0u, "T9 two files: also %u", (unsigned)out[0].also);
        sa1m_items_end(ctx, &s);
        sa1m_free(ctx, f);
        sa1m_free(ctx, f2);
        /* a string offset outside its chunk */
        CHECK(sa1m_items_begin(ctx, &s, it, 9, out) == SA1_OK, "T9 outside: begin");
        mb_wr32(e.data + e.label_entry[1] + 4u, 0x00010000u);
        log_reset();
        f = t9_find(ctx, &s, &e, 0, "T9 outside", NULL, 0);
        CHECK(out[1].file == SA1M_NONE && out[0].file == 0u && s.bad == 1u && log_has("1 label entries not compared"), "T9 outside: bad %u",
              (unsigned)s.bad);
        sa1m_items_end(ctx, &s);
        sa1m_free(ctx, f);
        /* not the parsed file's bytes */
        CHECK(sa1m_items_begin(ctx, &s, it, 9, out) == SA1_OK, "T9 mismatch: begin");
        f = NULL;
        if (sa1m_parse(ctx, e.data, e.size, "T9 mismatch", &f) == SA1_OK) {
            CHECK(sa1m_labels_find(ctx, &s, f, e.data, e.size - 4u, 0, "T9 mismatch") == SA1_ERR_INVALID_ARGUMENT, "T9 mismatch: length");
            e.data[7] = 2;
            CHECK(sa1m_labels_find(ctx, &s, f, e.data, e.size, 0, "T9 mismatch") == SA1_ERR_INVALID_ARGUMENT, "T9 mismatch: version");
            e.data[7] = 3;
        }
        sa1m_items_end(ctx, &s);
        sa1m_free(ctx, f);
        mb_file_free(&e);
    }
    mb_kit_free(&k);
    /* 255 bytes found; 256 bytes with no NUL inside them not compared; an address that is no object or model */
    memset(q256, 'q', 256);
    q256[256] = 0;
    memset(r255, 'r', 255);
    r255[255] = 0;
    if (mb_kit_cube(&k, 3) == 0) {
        mb_label lb[7];
        memcpy(lb, k.labels, 4u * sizeof(mb_label));
        lb[4].what = MB_LABEL_NODE; lb[4].index = 1; lb[4].text = q256; lb[4].len = 256;
        lb[5].what = MB_LABEL_NODE; lb[5].index = 2; lb[5].text = r255; lb[5].len = 255;
        lb[6].what = MB_LABEL_ADDR; lb[6].index = 0x11; lb[6].text = "ae"; lb[6].len = 0;
        k.fig.labels = lb;
        k.fig.num_labels = 7;
        if (mb_build(&k.fig, &e) == 0) {
            item(&it[9], SA1M_ITEM_OBJECT, q256, 255);
            item(&it[10], SA1M_ITEM_OBJECT, r255, 255);
            item(&it[11], SA1M_ITEM_OBJECT, "ae", 0);
            CHECK(sa1m_items_begin(ctx, &s, it, 12, out) == SA1_OK, "T9 long: begin");
            log_reset();
            f = t9_find(ctx, &s, &e, 3, "T9 long", NULL, 0);
            CHECK(out[9].file == SA1M_NONE && out[10].found == SA1M_FOUND_NODE && out[10].node == 2u && s.bad == 1u, "T9 long: 256 %u, 255 %u, bad %u",
                  (unsigned)out[9].found, (unsigned)out[10].found, (unsigned)s.bad);
            CHECK(out[11].file == 3u && out[11].found == SA1M_FOUND_OTHER && out[11].node == SA1M_NONE, "T9 an address that is no structure: %u",
                  (unsigned)out[11].found);
            sa1m_items_end(ctx, &s);
            sa1m_free(ctx, f);
            mb_file_free(&e);
        }
        k.fig.labels = k.labels;
        mb_kit_free(&k);
    }
    /* 4,097 entries in one chunk (L1: not compared), and in two chunks (read) */
    {
        mb_label *lb = (mb_label *)calloc(4097, sizeof(mb_label));
        char *names = (char *)calloc(4097u * 8u, 1);
        if (lb != NULL && names != NULL && mb_kit_cube(&k, 3) == 0) {
            for (i = 0; i < 4097u; i++) {
                snprintf(names + 8u * i, 8, "L%04u", (unsigned)i);
                lb[i].what = MB_LABEL_NODE;
                lb[i].index = i % 3u;
                lb[i].text = names + 8u * i;
            }
            item(&it[0], SA1M_ITEM_OBJECT, names, 0);
            item(&it[1], SA1M_ITEM_OBJECT, names + 8u * 4096u, 0);
            k.fig.labels = lb;
            k.fig.num_labels = 4097;
            for (v = 0; v < 2u; v++) {
                k.fig.labels_per_chunk = v ? 4096u : 0u;
                if (mb_build(&k.fig, &e) != 0)
                    continue;
                CHECK(sa1m_items_begin(ctx, &s, it, 2, out) == SA1_OK, "T9 4097: begin");
                log_reset();
                f = t9_find(ctx, &s, &e, 0, v ? "T9 4097 in two chunks" : "T9 4097 in one chunk", NULL, 0);
                if (v == 0u)
                    CHECK(s.skipped == 1u && s.found == 0u && log_has("holds more than 4096 entries: its labels are not compared"), "T9 4097 in one: %u",
                          (unsigned)s.skipped);
                else
                    CHECK(s.skipped == 0u && s.found == 2u && out[1].node == 4096u % 3u && s.entries == 4097u, "T9 4097 in two: found %u", (unsigned)s.found);
                sa1m_items_end(ctx, &s);
                sa1m_free(ctx, f);
                mb_file_free(&e);
            }
            k.fig.labels = k.labels;
            mb_kit_free(&k);
        }
        free(lb);
        free(names);
    }
    /* the item checks */
    item(&it[0], SA1M_ITEM_OBJECT, "aa", 0);
    item(&it[1], 3, "aa", 0);
    CHECK(sa1m_items_begin(ctx, &s, it, 2, out) == SA1_ERR_INVALID_ARGUMENT && strstr(sa1_last_error(ctx), "item 1 has kind 3") != NULL, "T9 kind 3");
    item(&it[1], SA1M_ITEM_OBJECT, "aa", 0);
    it[1].label_len = 256;
    CHECK(sa1m_items_begin(ctx, &s, it, 2, out) == SA1_ERR_INVALID_ARGUMENT && strstr(sa1_last_error(ctx), "item 1 has a label of 256 bytes") != NULL,
          "T9 a 256-byte label");
    it[1].label_len = 0;
    CHECK(sa1m_items_begin(ctx, &s, it, 2, out) == SA1_ERR_INVALID_ARGUMENT, "T9 an empty label");
    it[1].label = NULL;
    it[1].label_len = 2;
    CHECK(sa1m_items_begin(ctx, &s, it, 2, out) == SA1_ERR_INVALID_ARGUMENT, "T9 no label");
    item(&it[1], SA1M_ITEM_OBJECT, "aa", 0);
    CHECK(sa1m_items_begin(ctx, &s, it, 2, NULL) == SA1_ERR_INVALID_ARGUMENT, "T9 no answers");
    CHECK(sa1m_items_begin(ctx, &s, it, 4097, out) == SA1_ERR_INVALID_ARGUMENT && strstr(sa1_last_error(ctx), "4097 items (at most 4096)") != NULL,
          "T9 4097 items");
    CHECK(sa1m_items_begin(ctx, &s, NULL, 0, NULL) == SA1_OK && s.order == NULL, "T9 no items");
    sa1m_items_end(ctx, &s);
    /* RS2.5's crafted case: 4,096 items and 16,384 entries of 255 bytes alike but for their last two, then one entry more (dropped) */
    {
        uint32_t nf = 4, per = 4096, fi, j, want = 0;
        char *lab = (char *)malloc((size_t)(nf * per + per) * 256u);
        mb_label *lb = (mb_label *)calloc(per, sizeof(mb_label));
        sa1m_item *items = (sa1m_item *)calloc(per, sizeof(sa1m_item));
        sa1m_item_info *ans = (sa1m_item_info *)calloc(per, sizeof(sa1m_item_info));
        mb_file *ef = (mb_file *)calloc(nf + 1u, sizeof(mb_file));
        sa1m_file **ff = (sa1m_file **)calloc(nf + 1u, sizeof(sa1m_file *));
        mb_figure tf;
        mb_node one;
        double t0, t1;
        if (lab && lb && items && ans && ef && ff) {
            for (j = 0; j < nf * per + per; j++) {
                char *l = lab + 256u * j;
                memset(l, 'x', 253);
                l[253] = (char)(0x01u + (j & 0x7Fu));
                l[254] = (char)(0x01u + ((j >> 7) & 0xFFu));
                l[255] = 0;
            }
            node_init(&one, -1, 0);
            memset(&tf, 0, sizeof tf);
            tf.version = 3;
            tf.nodes = &one;
            tf.num_nodes = 1;
            tf.models = &g_tri_model;
            tf.num_models = 1;
            tf.labels = lb;
            for (fi = 0; fi < nf; fi++) {
                for (j = 0; j < per; j++) {
                    lb[j].what = MB_LABEL_NODE;
                    lb[j].index = 0;
                    lb[j].text = lab + 256u * (fi * per + j);
                    lb[j].len = 255;
                }
                tf.num_labels = per;
                if (mb_build(&tf, &ef[fi]) != 0)
                    CHECK(0, "T9 crafted: file %u", (unsigned)fi);
            }
            lb[0].text = lab + 256u * (nf * per);   /* the 16,385th entry */
            tf.num_labels = 1;
            if (mb_build(&tf, &ef[nf]) != 0)
                CHECK(0, "T9 crafted: the last file");
            /* the items: every even label of the four files' (found), every odd one past them (not found) */
            for (j = 0; j < per; j++) {
                uint32_t gi = (j & 1u) ? nf * per + j : (j / 2u) * 8u % (nf * per);
                item(&items[j], SA1M_ITEM_OBJECT, lab + 256u * gi, 255);
            }
            for (fi = 0; fi < nf; fi++)
                if (sa1m_parse(ctx, ef[fi].data, ef[fi].size, "T9 crafted", &ff[fi]) != SA1_OK)
                    CHECK(0, "T9 crafted: parse %u: %s", (unsigned)fi, sa1_last_error(ctx));
            if (sa1m_parse(ctx, ef[nf].data, ef[nf].size, "T9 crafted last", &ff[nf]) != SA1_OK)
                CHECK(0, "T9 crafted: parse the last");
            for (j = 0; j < per; j += 2u)
                want++;
            t0 = tu_now_ms();
            CHECK(sa1m_items_begin(ctx, &s, items, per, ans) == SA1_OK, "T9 crafted: begin");
            for (fi = 0; fi < nf; fi++)
                if (ff[fi] != NULL)
                    (void)sa1m_labels_find(ctx, &s, ff[fi], ef[fi].data, ef[fi].size, fi, "T9 crafted");
            t1 = tu_now_ms();
            printf("T9 crafted: %u items against %u entries of 255 bytes alike but their last two: %.2f ms (%u found)\n", (unsigned)per,
                   (unsigned)s.entries, t1 - t0, (unsigned)s.found);
            CHECK(s.entries == nf * per && s.found == want && s.dropped == 0u, "T9 crafted: entries %u found %u of %u", (unsigned)s.entries,
                  (unsigned)s.found, (unsigned)want);
            if (sizeof(void *) == 8u)
                CHECK(t1 - t0 < 50.0, "T9 crafted: %.2f ms (at most 50 on x64)", t1 - t0);
            log_reset();
            if (ff[nf] != NULL)
                (void)sa1m_labels_find(ctx, &s, ff[nf], ef[nf].data, ef[nf].size, nf, "T9 crafted last");
            CHECK(s.dropped == 1u && s.found == 0u && ans[0].file == SA1M_NONE && log_has("hold more than 16384 label entries"),
                  "T9 16385 entries: dropped %u", (unsigned)s.dropped);
            sa1m_items_end(ctx, &s);
            for (fi = 0; fi <= nf; fi++) {
                sa1m_free(ctx, ff[fi]);
                mb_file_free(&ef[fi]);
            }
        }
        free(lab);
        free(lb);
        free(items);
        free(ans);
        free(ef);
        free(ff);
    }
    gp_done(&g);
}

/* ---- T2: every builder shape --------------------------------------------------------------------------------------------------------------------- */
static void t2(sa1_context *ctx)
{
    static const char *const vname[4] = { "T2 cube v0", "T2 cube v1", "T2 cube v2", "T2 cube v3" };
    mb_kit k;
    mb_file e;
    sa1m_file *f;
    uint32_t v;
    printf("T1/T2 the builder's files, accepted\n");
    for (v = 0; v < 4u; v++) {
        if (mb_kit_cube(&k, v) != 0)
            continue;
        f = t2_one(ctx, vname[v], &k.fig, &e);
        if (f != NULL) {
            CHECK(f->version == v && f->num_nodes == 3u && f->num_models == 1u && f->draw_tris == 24u && f->draw_points == 16u && f->models[0].uses == 2u,
                  "%s: the cube's own numbers", vname[v]);
            CHECK(f->models[0].triangles_textured == 12u && f->num_texids == 1u && f->texids[0] == 0u, "%s: textured", vname[v]);
            CHECK(v >= 2u ? f->chunks == 3u && (f->meta & (SA1M_META_LABELS | SA1M_META_DESC)) == (SA1M_META_LABELS | SA1M_META_DESC)
                          : f->chunks == 0u && (v == 1u ? (f->meta & SA1M_META_LABELS) != 0u : f->meta == 0u),
                  "%s: metadata %u chunks, meta %u", vname[v], (unsigned)f->chunks, (unsigned)f->meta);
            CHECK(f->nodes[0].child == 1 && f->nodes[1].child == 2 && f->nodes[0].sibling == -1 && f->nodes[2].depth == 2u, "%s: links", vname[v]);
        }
        sa1m_free(ctx, f);
        mb_file_free(&e);
        mb_kit_free(&k);
    }
    for (v = 0; v < 2u; v++) {
        if (mb_kit_modloader(&k, (int)v) != 0)
            continue;
        f = t2_one(ctx, v ? "T2 Mod Loader shape (a non-white colour)" : "T2 Mod Loader shape", &k.fig, &e);
        if (f != NULL) {
            CHECK(f->num_nodes == 5u && f->num_models == 2u && f->nodes[0].flags == 0xD7u && f->vcolors == 4u && f->hidden == 0u,
                  "T2 Mod Loader shape: nodes / flags / colours");
            CHECK(f->models[1].triangles == 2u + 4u + 2u && f->models[1].nonempty == 3u && f->models[0].triangles == 3u, "T2 Mod Loader shape: triangles");
        }
        sa1m_free(ctx, f);
        mb_file_free(&e);
        mb_kit_free(&k);
    }
    if (mb_kit_curled(&k) == 0) {
        f = t2_one(ctx, "T2 the 74-node curled tree", &k.fig, &e);
        if (f != NULL)
            CHECK(f->num_nodes == 74u && f->max_depth == 8u && f->num_models == 1u && f->models[0].uses == 20u && f->draw_points == 80u &&
                  f->unit_over == 3u, "T2 curled: the numbers");
        sa1m_free(ctx, f);
        mb_file_free(&e);
        mb_kit_free(&k);
    }
    if (mb_kit_dx(&k, 1) == 0) {
        f = t2_one(ctx, "T2 one DX meshset", &k.fig, &e);
        sa1m_free(ctx, f);
        mb_file_free(&e);
        mb_kit_free(&k);
    }
}

/* ---- T5: the fuzz --------------------------------------------------------------------------------------------------------------------------------- */
typedef struct fz {
    sa1_context *ctx;
    gp           g;
    uint8_t     *mut;
    sa1m_item    items[24];
    uint32_t     num_items;
    uint64_t     det;
    uint32_t     accepted, refused, done, labels_found;
    double       worst_ms;
} fz;

static void fz_run(fz *z, const uint8_t *buf, uint32_t n)
{
    sa1_status st[2];
    uint64_t h[2] = { 0, 0 };
    uint32_t lab = 0;
    int end;
    for (end = 1; end >= 0; end--) {
        sa1m_file *f = NULL;
        const uint8_t *p = gp_place(&z->g, buf, n, end);
        double t0, t1;
        if (p == NULL)
            return;
        snprintf(g_where, sizeof g_where, "T5 mutant %u (%u bytes, the no-access page %s)", (unsigned)z->done, (unsigned)n, end ? "after" : "before");
        t0 = tu_now_ms();
        st[end] = sa1m_parse(z->ctx, p, n, "fuzz", &f);
        t1 = tu_now_ms();
        if (t1 - t0 > z->worst_ms)
            z->worst_ms = t1 - t0;
        if (f != NULL) {
            h[end] = file_hash(0xCBF29CE484222325ull, f);
            if (end == 1) {
                sa1m_items s;
                sa1m_item_info out[24];
                if (!check_readers(z->ctx, f, g_where, 1))
                    CHECK(0, "%s: accepted, but a reader refuses the image", g_where);
                if (sa1m_items_begin(z->ctx, &s, z->items, z->num_items, out) == SA1_OK) {
                    (void)sa1m_labels_find(z->ctx, &s, f, p, n, 0, "fuzz");
                    lab = s.found;
                    z->labels_found += s.found;
                    sa1m_items_end(z->ctx, &s);
                }
            }
            sa1m_free(z->ctx, f);
        }
    }
    CHECK(st[0] == st[1] && h[0] == h[1], "T5 mutant %u: the two placements answer %d and %d", (unsigned)z->done, (int)st[0], (int)st[1]);
    if (st[1] == SA1_OK)
        z->accepted++;
    else
        z->refused++;
    z->det = fnv64u(fnv64u(fnv64(z->det, &h[1], 8), (uint32_t)st[1]), lab);
    z->done++;
}
static void t5(sa1_context *ctx, uint32_t total, uint64_t seed)
{
    static const uint32_t words[7] = { 0u, 1u, 0xFFFFFFFCu /* len - 4 */, 0xFFFFFFFDu /* len */, 0xFFFFFFFEu /* len + 4 */, 0xFFFFFFFFu, 0x8C010000u };
    static const char *const lab[] = { "aa", "ab", "ac", "ad", "ma", "mb", "mc", "md", "me", "mf", "mg", "c0", "c3", "c9", "zz" };
    mb_kit k;
    mb_file seeds[11];
    uint32_t ns = 0, i, s, w, v;
    fz z;
    int64_t live = g_live;
    double t0 = tu_now_ms();
    printf("T5 the fuzz: %u mutants, each twice against a no-access page (seed %016llX)\n", (unsigned)total, (unsigned long long)seed);
    memset(&z, 0, sizeof z);
    memset(seeds, 0, sizeof seeds);
    z.ctx = ctx;
    z.det = 0xCBF29CE484222325ull;
    g_rng = seed;
    for (i = 0; i < sizeof lab / sizeof lab[0]; i++)
        item(&z.items[z.num_items++], i % 3u, lab[i], 0);
    if (gp_init(&z.g, 64u << 10) != 0 || (z.mut = (uint8_t *)malloc(64u << 10)) == NULL) {
        CHECK(0, "T5: memory");
        return;
    }
    for (v = 0; v < 4u; v++)
        if (mb_kit_cube(&k, v) == 0) {
            if (mb_build(&k.fig, &seeds[ns]) == 0)
                ns++;
            mb_kit_free(&k);
        }
    for (v = 0; v < 2u; v++)
        if (mb_kit_modloader(&k, (int)v) == 0) {
            if (mb_build(&k.fig, &seeds[ns]) == 0)
                ns++;
            mb_kit_free(&k);
        }
    if (mb_kit_curled(&k) == 0) {
        if (mb_build(&k.fig, &seeds[ns]) == 0)
            ns++;
        mb_kit_free(&k);
    }
    for (v = 1; v <= 2u; v++)
        if (mb_kit_dx(&k, v) == 0) {
            if (mb_build(&k.fig, &seeds[ns]) == 0)
                ns++;
            mb_kit_free(&k);
        }
    /* T10's layouts (1.0.0-beta1b2): polygon normals followed by their UVs, and the same file with the empty lists pointing at their model (N7) */
    if (mb_kit_packed(&k) == 0) {
        if (mb_build(&k.fig, &seeds[ns]) == 0) {
            ns++;
            if (mb_build(&k.fig, &seeds[ns]) == 0) {
                mb_wr32(seeds[ns].data + seeds[ns].model_off[1] + 0x0Cu, seeds[ns].model_off[1]);
                mb_wr32(seeds[ns].data + seeds[ns].model_off[1] + 0x10u, seeds[ns].model_off[1]);
                ns++;
            }
        }
        mb_kit_free(&k);
    }
    CHECK(ns == 11u, "T5: %u seeds built", (unsigned)ns);
    /* the fixed mutants of each seed: truncations, every word set to each special value, every chunk size, child to itself and sibling to its parent */
    for (s = 0; s < ns && z.done < total; s++) {
        const mb_file *e = &seeds[s];
        uint32_t n = e->size, c;
        for (i = 0; i < n && z.done < total; i++)
            fz_run(&z, e->data, i);
        for (w = 0; w + 4u <= n && z.done < total; w += 4u) {
            for (v = 0; v < 7u && z.done < total; v++) {
                uint32_t val = words[v] >= 0xFFFFFFFCu && words[v] != 0xFFFFFFFFu ? n + 4u * (words[v] - 0xFFFFFFFDu) : words[v];
                memcpy(z.mut, e->data, n);
                mb_wr32(z.mut + w, val);
                fz_run(&z, z.mut, n);
            }
        }
        c = e->meta;
        for (i = 0; c != 0u && c + 8u <= n && i < 64u && z.done < total; i++) {
            uint32_t size = mb_rd32(e->data + c + 4u);
            memcpy(z.mut, e->data, n);
            mb_wr32(z.mut + c + 4u, 0xFFFFFFF8u);
            fz_run(&z, z.mut, n);
            if (mb_rd32(e->data + c) == 0x00444E45u)
                break;
            c += 8u + size;
        }
        for (i = 0; i < e->nodes && z.done < total; i++) {
            memcpy(z.mut, e->data, n);
            mb_wr32(z.mut + e->node_off[i] + 0x2Cu, e->node_off[i]);
            fz_run(&z, z.mut, n);
            if (i > 0u) {
                memcpy(z.mut, e->data, n);
                mb_wr32(z.mut + e->node_off[i] + 0x30u, e->node_off[0]);
                fz_run(&z, z.mut, n);
            }
        }
    }
    /* the rest: one to eight random changes to a seed (bytes, bits, 16- and 32-bit fields with chosen values, a cut) */
    while (z.done < total) {
        const mb_file *e = &seeds[z.done % ns];
        uint32_t n = e->size, changes = 1u + rnd() % 8u, c;
        memcpy(z.mut, e->data, n);
        for (c = 0; c < changes && n > 0u; c++) {
            uint32_t r = rnd() % 100u, at = rnd() % n;
            if (r < 30u) {
                z.mut[at] = (uint8_t)rnd();
            } else if (r < 50u) {
                z.mut[at] ^= (uint8_t)(1u << (rnd() % 8u));
            } else if (r < 70u) {
                static const uint16_t v16[8] = { 0, 1, 2, 3, 0x7FFF, 0x8000, 0xFFFF, 0x4003 };
                at &= ~1u;
                if (at + 2u <= n)
                    mb_wr16(z.mut + at, rnd() % 4u ? v16[rnd() % 8u] : (uint16_t)rnd());
            } else if (r < 95u) {
                uint32_t val;
                at &= ~3u;
                switch (rnd() % 6u) {
                case 0: val = 0; break;
                case 1: val = rnd() % n; break;
                case 2: val = (rnd() % n) & ~3u; break;
                case 3: val = 0xFFFFFFFFu; break;
                case 4: val = n - (rnd() % 64u); break;
                default: val = rnd(); break;
                }
                if (at + 4u <= n)
                    mb_wr32(z.mut + at, val);
            } else {
                n = rnd() % n;
            }
        }
        fz_run(&z, z.mut, n);
    }
    printf("T5: %u mutants: %u accepted (each through both readers and the labels), %u refused; the slowest parse %.3f ms; %.1f s\n",
           (unsigned)z.done, (unsigned)z.accepted, (unsigned)z.refused, z.worst_ms, (tu_now_ms() - t0) / 1000.0);
    printf("DETERMINISM mdlfile fuzz %016llX accepted %u refused %u labels %u\n", (unsigned long long)z.det, (unsigned)z.accepted, (unsigned)z.refused,
           (unsigned)z.labels_found);
    CHECK(z.worst_ms < 1000.0, "T5: a parse took %.1f ms", z.worst_ms);
    CHECK(z.accepted > 1000u && z.refused > 1000u, "T5: %u accepted, %u refused: the mutants do not reach both answers", (unsigned)z.accepted,
          (unsigned)z.refused);
    for (s = 0; s < ns; s++)
        mb_file_free(&seeds[s]);
    free(z.mut);
    gp_done(&z.g);
    CHECK(g_live == live, "T5: the allocator is not balanced (%lld blocks)", (long long)(g_live - live));
    snprintf(g_where, sizeof g_where, "after T5");
}

/* ---- T7: the owner's folder (opt-in, prints only, writes nothing; never in a gate) ----------------------------------------------------------------- */
typedef struct t7s {
    sa1_context *ctx;
    uint32_t files, read, refused;
    uint64_t bytes;
    uint32_t opened;                    /* files t7_open opened */
    uint32_t prog_seen;                 /* program files (.dll, .exe, any case) the walk met: never offered to t7_open */
    uint32_t prog_refused;              /* program files' names t7_open refused before any open */
    uint32_t prog_opened;               /* opens of a program file's name (the summary's "program files opened": a count) */
} t7s;

/* name ends with ext (lower case), compared without case */
static int ends_ci(const char *name, const char *ext)
{
    size_t n = strlen(name), e = strlen(ext), i;
    if (n < e)
        return 0;
    for (i = 0; i < e; i++) {
        char c = name[n - e + i];
        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
        if (c != ext[i])
            return 0;
    }
    return 1;
}

static int ends_sa1mdl(const char *name)
{
    return ends_ci(name, ".sa1mdl");
}

static int is_program(const char *name)
{
    return ends_ci(name, ".dll") || ends_ci(name, ".exe");
}

/* T7's one open function (gsa1_100_skins.md 0.3 item 10, RS2.15): a program file's name is refused before any open and counted; every open is counted,
   and an open of a program file's name would be counted apart (prog_opened), so "program files opened" is measured, not printed as a constant */
static FILE *t7_open(t7s *t, const char *path)
{
    FILE *fp;
    if (is_program(path)) {
        t->prog_refused++;
        return NULL;
    }
    fp = fopen(path, "rb");
    if (fp != NULL) {
        t->opened++;
        t->prog_opened += is_program(path) != 0;
    }
    return fp;
}

static void t7_file(t7s *t, const char *path, const char *rel)
{
    FILE *fp;
    long size;
    uint8_t *buf = NULL;
    size_t got = 0;
    sa1m_file *f = NULL;
    sa1_status st;
    fp = t7_open(t, path);             /* opened read only; only names ending in .sa1mdl come here */
    t->files++;
    if (fp == NULL) {
        printf("T7 %s: cannot be opened\n", rel);
        return;
    }
    if (fseek(fp, 0, SEEK_END) == 0 && (size = ftell(fp)) >= 0 && fseek(fp, 0, SEEK_SET) == 0) {
        buf = (uint8_t *)malloc((size_t)size + 1u);
        if (buf != NULL)
            got = fread(buf, 1, (size_t)size, fp);
    } else {
        size = -1;
    }
    fclose(fp);
    if (buf == NULL) {
        printf("T7 %s: not read\n", rel);
        return;
    }
    g_print_log = 1;
    st = sa1m_parse(t->ctx, buf, got, rel, &f);
    g_print_log = 0;
    printf("T7 %s: read %u of %ld bytes: %s\n", rel, (unsigned)got, size, st == SA1_OK ? "read" : "refused");
    t->read += st == SA1_OK;
    t->refused += st != SA1_OK;
    t->bytes += got;
    if (f != NULL)
        printf("T7   hidden %u, flattened %u, colours %u (non-white %u), unit_over %u, meta %u\n", (unsigned)f->hidden, (unsigned)f->flattened,
               (unsigned)f->vcolors, (unsigned)f->vcolor_nonwhite, (unsigned)f->unit_over, (unsigned)f->meta);
    sa1m_free(t->ctx, f);
    free(buf);
}

static void t7_walk(t7s *t, const char *dir, const char *rel, int depth)
{
    char path[1024], sub[1024];
    if (depth > 8)
        return;
#if defined(_WIN32)
    {
        WIN32_FIND_DATAA fd;
        HANDLE h;
        snprintf(path, sizeof path, "%s\\*", dir);
        h = FindFirstFileA(path, &fd);
        if (h == INVALID_HANDLE_VALUE)
            return;
        do {
            if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
                continue;
            snprintf(path, sizeof path, "%s\\%s", dir, fd.cFileName);
            snprintf(sub, sizeof sub, "%s%s%s", rel, *rel ? "/" : "", fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                t7_walk(t, path, sub, depth + 1);
            else if (is_program(fd.cFileName))
                t->prog_seen++;
            else if (ends_sa1mdl(fd.cFileName))
                t7_file(t, path, sub);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
#else
    {
        DIR *d = opendir(dir);
        struct dirent *de;
        if (d == NULL)
            return;
        while ((de = readdir(d)) != NULL) {
            DIR *probe;
            if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
                continue;
            snprintf(path, sizeof path, "%s/%s", dir, de->d_name);
            snprintf(sub, sizeof sub, "%s%s%s", rel, *rel ? "/" : "", de->d_name);
            probe = opendir(path);
            if (probe != NULL) {
                closedir(probe);
                t7_walk(t, path, sub, depth + 1);
            } else if (is_program(de->d_name)) {
                t->prog_seen++;
            } else if (ends_sa1mdl(de->d_name)) {
                t7_file(t, path, sub);
            }
        }
        closedir(d);
    }
#endif
}

static void t7(sa1_context *ctx, const char *dir)
{
    t7s t;
    memset(&t, 0, sizeof t);
    t.ctx = ctx;
    printf("T7 the model files under the folder given (read in place, printed only; nothing written; only names ending in .sa1mdl opened)\n");
    t7_walk(&t, dir, "", 0);
    printf("T7: %u model files (%llu bytes): %u read, %u refused; files opened %u; program files met %u (never offered), refused by the open function %u;"
           " program files opened: %u\n", (unsigned)t.files, (unsigned long long)t.bytes, (unsigned)t.read, (unsigned)t.refused, (unsigned)t.opened,
           (unsigned)t.prog_seen, (unsigned)t.prog_refused, (unsigned)t.prog_opened);
    CHECK(t.prog_opened == 0u && t.opened <= t.files, "T7: program files opened %u", (unsigned)t.prog_opened);
}

/* T7's open function refuses a program file's name before any open, in any case (the paths do not exist: nothing is touched) */
static void t7_open_check(void)
{
    t7s t;
    memset(&t, 0, sizeof t);
    CHECK(t7_open(&t, "no such folder/x.DLL") == NULL && t7_open(&t, "no such folder/x.Exe") == NULL && t7_open(&t, "no such folder/x.dll") == NULL &&
          t.prog_refused == 3u && t.opened == 0u && t.prog_opened == 0u, "T7 open: %u refused, %u opened", (unsigned)t.prog_refused,
          (unsigned)t.opened);
}

/* ---- T10: the layouts of the newer Mod Loader packs (1.0.0-beta1b2, lane jit-load; every file built here from numbers, none read from a mod) ---------
 * MEASURED on the owner's folders, numbers only (sadc build/research/jitfix/jit-load/NOTES.md): (1) a meshset's normals are one per polygon, each array
 * followed at once by the next one or by the UVs: beta 1b claimed one per corner and refused "a corner normals array and a UV array overlap"; (2) a model of
 * points only whose meshset and material pointers both hold its own address with counts 0: beta 1b refused "a materials pointer with no materials". */
/* f's image against src[0, end): the header zero, the words at zero[] zero (written 0), the byte ranges gap[2i] .. gap[2i + 1] zero (no longer model data) */
static void t10_image(const sa1m_file *f, const uint8_t *src, uint32_t end, uint32_t region, const uint32_t *zero, uint32_t nz, const uint32_t *gap,
                      uint32_t ng, const char *what)
{
    uint8_t *want;
    uint32_t i;
    if (f == NULL)
        return;
    want = (uint8_t *)malloc(end ? end : 1u);
    if (want == NULL) {
        CHECK(0, "%s: memory", what);
        return;
    }
    memcpy(want, src, end);
    memset(want, 0, region);
    for (i = 0; i < nz; i++)
        mb_wr32(want + zero[i], 0);
    for (i = 0; i < ng; i++)
        memset(want + gap[2u * i], 0, gap[2u * i + 1u] - gap[2u * i]);
    CHECK(f->size == end && memcmp(f->image, want, end) == 0, "%s: the image (%u bytes, want %u) is not the file's model data with its unread words zero",
          what, (unsigned)f->size, (unsigned)end);
    free(want);
}

static uint32_t nonzero_ptrs(const mb_file *e)
{
    uint32_t i, n = 0;
    for (i = 0; i < e->num_ptrs; i++)
        n += e->ptrs[i].value != 0u;
    return n;
}

static void t10(sa1_context *ctx)
{
    static const char n7none[] = "materials pointer but no materials";
    mb_kit k;
    mb_file e;
    sa1m_file *f;
    uint8_t *b;
    uint32_t M0, M1, MS0, MAT0, len, pn0, pn1, uv0, uv1, zero[2], gap[2], nz;
    printf("T10 the layouts of the newer Mod Loader packs (polygon normals, empty lists pointing at their model, shared arrays)\n");
    if (mb_kit_packed(&k) != 0) {
        CHECK(0, "T10: the kit");
        return;
    }
    /* (a) every meshset's polygon normals followed at once by its UVs: read, every number the builder's, the image the file's model data */
    f = t2_one(ctx, "T10 polygon normals followed by their UVs", &k.fig, &e);
    if (e.data == NULL) {               /* the builder refused (t2_one said so); a refused parse goes on, so a negative control shows every case */
        mb_file_free(&e);
        mb_kit_free(&k);
        return;
    }
    M0 = e.model_off[0];
    M1 = e.model_off[1];
    MS0 = e.meshsets_off[0];
    MAT0 = e.mats_off[0];
    pn0 = mb_rd32(e.data + MS0 + 12u);
    uv0 = mb_rd32(e.data + MS0 + 20u);
    pn1 = mb_rd32(e.data + MS0 + 24u + 12u);
    uv1 = mb_rd32(e.data + MS0 + 24u + 20u);
    nz = nonzero_ptrs(&e);
    CHECK(f && f->num_models == 2u && f->num_meshsets == 3u && f->draw_tris == 15u && f->models[0].triangles == 15u &&
          f->models[0].triangles_textured == 15u && f->num_texids == 3u && f->models[1].meshsets == 0u && f->models[1].points == 6u && !log_has(n7none),
          "T10 (a): the numbers");
    /* the layout beta 1b refused: ms0's 3 polygon normals end where its UVs begin, inside the 15 x 12 bytes a per-corner claim takes */
    CHECK(pn0 != 0u && uv0 == pn0 + 36u && pn0 + 12u * 15u > uv0 && pn1 != 0u && uv1 == pn1 + 24u && pn1 + 12u * 8u > uv1,
          "T10 (a): the layout: normals 0x%X, UVs 0x%X; normals 0x%X, UVs 0x%X", (unsigned)pn0, (unsigned)uv0, (unsigned)pn1, (unsigned)uv1);
    sa1m_free(ctx, f);
    b = dup_buf(&e);
    len = e.size;
    if (b == NULL) {
        CHECK(0, "T10: memory");
        mb_file_free(&e);
        mb_kit_free(&k);
        return;
    }
    /* (b) N7: the points-only model's empty meshset and material lists both point at the model itself */
    P32(M1 + 0x0C, M1);
    P32(M1 + 0x10, M1);
    f = t3_accept(ctx, "T10 N7 empty lists pointing at their model", b, len,
                  "note: 1 model has a materials pointer but no materials; it is not read (0 of its meshsets draw, untextured)", 1);
    zero[0] = M1 + 0x0Cu;
    zero[1] = M1 + 0x10u;
    t10_image(f, b, e.model_end, e.region, zero, 2u, NULL, 0u, "T10 (b)");
    CHECK(f && f->num_fixups == nz && f->models[1].meshsets == 0u && f->models[1].materials == 0u && f->draw_tris == 15u,
          "T10 (b): fixups %u (want %u)", f ? (unsigned)f->num_fixups : 0u, (unsigned)nz);
    if (f)
        CHECK(check_readers(ctx, f, "T10 (b)", 0), "T10 (b): readers");
    sa1m_free(ctx, f);
    RESET();
    /* (c) N7 whatever the pointer holds: past the end of the file (never followed) */
    P32(M1 + 0x10, 0xFFFFFFF0u);
    f = t3_accept(ctx, "T10 N7 a pointer past the file", b, len, "note: 1 model has a materials pointer but no materials", 1);
    t10_image(f, b, e.model_end, e.region, zero + 1, 1u, NULL, 0u, "T10 (c)");
    sa1m_free(ctx, f);
    RESET();
    /* (d) N7 on a model that draws: nbMat 0 over its 3 materials: drawn untextured, the materials no longer model data */
    P16(M0 + 0x16, 0);
    f = t3_accept(ctx, "T10 N7 a drawn model", b, len,
                  "note: 1 model has a materials pointer but no materials; it is not read (3 of its meshsets draw, untextured)", 1);
    zero[0] = M0 + 0x10u;
    gap[0] = MAT0;
    gap[1] = MAT0 + 60u;
    t10_image(f, b, e.model_end, e.region, zero, 1u, gap, 1u, "T10 (d)");
    CHECK(f && f->num_texids == 0u && f->num_materials == 0u && f->models[0].triangles_textured == 0u && f->draw_tris == 15u, "T10 (d): untextured");
    if (f)
        CHECK(check_readers(ctx, f, "T10 (d)", 0), "T10 (d): readers");
    sa1m_free(ctx, f);
    RESET();
    /* (e) two meshsets share one normals array (SA Tools reuses an array by its label): read once; ms1's own array is no longer model data */
    P32(MS0 + 24u + 12u, pn0);
    f = t3_accept(ctx, "T10 a shared normals array", b, len, n7none, 0);
    gap[0] = pn1;
    gap[1] = pn1 + 24u;
    t10_image(f, b, e.model_end, e.region, NULL, 0u, gap, 1u, "T10 (e)");
    if (f)
        CHECK(check_readers(ctx, f, "T10 (e)", 0), "T10 (e): readers");
    sa1m_free(ctx, f);
    RESET();
    /* (f) two meshsets share one UV array (ms1's 8 corners read the first 8 of ms0's 15) */
    P32(MS0 + 24u + 20u, uv0);
    f = t3_accept(ctx, "T10 a shared UV array", b, len, NULL, 0);
    gap[0] = uv1;
    gap[1] = uv1 + 32u;
    t10_image(f, b, e.model_end, e.region, NULL, 0u, gap, 1u, "T10 (f)");
    if (f)
        CHECK(check_readers(ctx, f, "T10 (f)", 0), "T10 (f): readers");
    sa1m_free(ctx, f);
    RESET();
    /* (g) truly two kinds on one byte stays refused: the normals over the UVs, over the points, over the meshset array; past the end (F6) */
    P32(MS0 + 12u, uv0);
    t3_refuse(ctx, "T10 F14 normals over the UVs", b, len, SA1_ERR_BAD_FORMAT, "a UV array and a polygon normals array overlap at 0x");
    RESET();
    P32(MS0 + 12u, mb_rd32(b + M0));
    t3_refuse(ctx, "T10 F14 normals over the points", b, len, SA1_ERR_BAD_FORMAT, "a points array and a polygon normals array overlap at 0x");
    RESET();
    P32(MS0 + 12u, MS0);
    t3_refuse(ctx, "T10 F14 normals over the meshsets", b, len, SA1_ERR_BAD_FORMAT, "overlap at 0x");
    RESET();
    P32(MS0 + 12u, len - 32u);
    t3_refuse(ctx, "T10 F6 normals past the end", b, len, SA1_ERR_BAD_FORMAT, "its polygon normals array (0x");
    RESET();
    /* (h) a shared array longer than its first use runs into the next structure: two kinds on one byte, refused */
    P32(MS0 + 24u + 12u, pn0 + 24u);
    t3_refuse(ctx, "T10 F14 a shared normals array into the UVs", b, len, SA1_ERR_BAD_FORMAT, "polygon normals array");
    RESET();
    free(b);
    mb_file_free(&e);
    mb_kit_free(&k);
    /* (i) the per-corner normals an older tool may write (longer than one per polygon): read; the tail past one per polygon is not model data */
    if (mb_kit_cube(&k, 3) == 0) {
        k.meshsets[0].cnormals = 2;
        if (mb_build(&k.fig, &e) == 0) {
            uint32_t pn = mb_rd32(e.data + e.meshsets_off[0] + 12u);
            f = t3_accept(ctx, "T10 per-corner normals", e.data, e.size, n7none, 0);
            gap[0] = pn + 12u;
            gap[1] = pn + 12u * 14u;
            CHECK(pn != 0u && mb_rd32(e.data + e.meshsets_off[0] + 20u) == pn + 12u * 14u, "T10 (i): the layout");
            t10_image(f, e.data, e.model_end, e.region, NULL, 0u, gap, 1u, "T10 (i)");
            if (f)
                CHECK(check_readers(ctx, f, "T10 (i)", 0) && f->draw_tris == 24u, "T10 (i): readers");
            sa1m_free(ctx, f);
            mb_file_free(&e);
        }
        mb_kit_free(&k);
    }
}
/* ---- main ----------------------------------------------------------------------------------------------------------------------------------------- */
int main(int argc, char **argv)
{
    sa1_context *ctx;
    const char *skins = getenv("SA1_TEST_SKINS_DIR");
    uint32_t fuzz = 200000u;
    uint64_t seed = 0x5A1D0F00D5EEDull;
    int i;
    double t0 = tu_now_ms();
    ga_args(&argc, argv);
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--fuzz") == 0 && i + 1 < argc)
            fuzz = (uint32_t)strtoul(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc)
            seed = strtoull(argv[++i], NULL, 16);
        else if (strcmp(argv[i], "--skins-dir") == 0 && i + 1 < argc)
            skins = argv[++i];
        else if (strcmp(argv[i], "--verbose") == 0)
            g_verbose = 1;
    }
    setvbuf(stdout, NULL, _IONBF, 0);
#if defined(_WIN32)
    SetUnhandledExceptionFilter(t_fault);
#else
    signal(SIGSEGV, t_fault);
    signal(SIGBUS, t_fault);
#endif
    snprintf(g_where, sizeof g_where, "start");
    printf("mdlfile_test: libsa1 %s, %s, guard heap %s\n", sa1_version_string(), sizeof(void *) == 8u ? "x64" : "x86", ga_enabled() ? "on" : "off");
    ctx = make_ctx();
    if (ctx == NULL) {
        printf("mdlfile_test: no context\n");
        return 2;
    }
    {
        int64_t live = g_live;
        t2(ctx);
        t3(ctx);
        t4(ctx);
        t4_probe(ctx);
        t8(ctx);
        t9(ctx);
        t10(ctx);
        t6(ctx);
        t7_open_check();
        CHECK(g_live == live, "T2-T9: the allocator is not balanced (%lld blocks)", (long long)(g_live - live));
        printf("DETERMINISM mdlfile accept %016llX\n", (unsigned long long)g_det);
        if (fuzz > 0u)
            t5(ctx, fuzz, seed);
        if (skins != NULL && *skins)
            t7(ctx, skins);
    }
    sa1_shutdown(ctx);
    CHECK(g_live == 0, "the allocator holds %lld blocks after sa1_shutdown", (long long)g_live);
    printf("mdlfile_test: %u checks, %u failed (%.1f s)\n", (unsigned)g_checks, (unsigned)g_failed, (tu_now_ms() - t0) / 1000.0);
    return g_failed ? 1 : 0;
}
