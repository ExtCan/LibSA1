/*
 * tests/skin_pics_check.c - OFP: a skin folder's pictures read in place, outside the game (lane r1b-pics of 1.0.0-beta1b; sadc
 * docs/research/gsa1_100_skins.md section 6 row OFP, 7.3 r1b-verify-pics, 7.4). Built and run by tests/build_skin_pics.py, never by hand into a
 * file:
 *
 *   skin_pics_check --folder DIR --gdi GDI [--life-icon 0|1]
 *
 * Writes NOTHING and makes no picture. Every file is opened through one function (open_in_folder) that refuses any program file (.dll, .exe, in
 * any case) and counts what it refused ("program files opened: 0"). The folder's picture sources are found by the forms of 3.7 T3; each is read
 * in place as bytes; libsa1's own functions tell their sets (sa1k_pics_check) and decode them (sa1k_pics_make, the colour pick included); every
 * entry of every source is also decoded natively one by one. Printed: numbers, the folder's own relative file names, the sets, how each was
 * told, the scores and colour distances, the positions and their status. The per-entry SHA-256 of the native decode goes to stdout only on "E"
 * lines (tab-separated) for tests/build_skin_pics.py, which compares them with tests/make_pictures.py's independent decode in memory and prints
 * counts only; no digest is ever written to a file. If libsa1's sa1_skin_check (lane r1b-lib) reads the folder's model files, its report gives
 * the numbers the skin's drawn parts use, and their positions are listed too.
 */
#include "libsa1.h"
#include "sa1_internal.h"
#include "sa1_picture.h"
#include "sa1_skin_pics.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

/* ---- SHA-256 (FIPS 180-4) ---- */
typedef struct sha256 {
    uint32_t h[8];
    uint64_t len;
    uint8_t buf[64];
    uint32_t used;
} sha256;

static const uint32_t K256[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
    0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
    0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
    0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
    0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
    0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2 };

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha_block(sha256 *s, const uint8_t *p)
{
    uint32_t w[64], a, b, c, d, e, f, g, h, i;
    for (i = 0; i < 16; i++)
        w[i] = ((uint32_t)p[4 * i] << 24) | ((uint32_t)p[4 * i + 1] << 16) | ((uint32_t)p[4 * i + 2] << 8) | p[4 * i + 3];
    for (i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3), s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3]; e = s->h[4]; f = s->h[5]; g = s->h[6]; h = s->h[7];
    for (i = 0; i < 64; i++) {
        uint32_t S1 = ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25), ch = (e & f) ^ (~e & g), t1 = h + S1 + ch + K256[i] + w[i];
        uint32_t S0 = ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22), mj = (a & b) ^ (a & c) ^ (b & c), t2 = S0 + mj;
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}

static void sha_init(sha256 *s)
{
    static const uint32_t iv[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    memcpy(s->h, iv, sizeof iv);
    s->len = 0;
    s->used = 0;
}

static void sha_update(sha256 *s, const uint8_t *p, size_t n)
{
    s->len += n;
    while (n) {
        uint32_t k = 64 - s->used;
        if (k > n)
            k = (uint32_t)n;
        memcpy(s->buf + s->used, p, k);
        s->used += k;
        p += k;
        n -= k;
        if (s->used == 64) {
            sha_block(s, s->buf);
            s->used = 0;
        }
    }
}

static void sha_hex(sha256 *s, char out[65])
{
    uint64_t bits = s->len * 8u;
    uint8_t pad = 0x80, z = 0, lb[8];
    int i;
    sha_update(s, &pad, 1);
    while (s->used != 56)
        sha_update(s, &z, 1);
    for (i = 0; i < 8; i++)
        lb[i] = (uint8_t)(bits >> (56 - 8 * i));
    sha_update(s, lb, 8);
    for (i = 0; i < 8; i++)
        snprintf(out + 8 * i, 9, "%08x", s->h[i]);
}

/* ---- the one way into the folder ---- */
static char g_folder[1024];
static unsigned g_opened, g_program_refused;

static int ends_with_ci(const char *s, const char *suf)
{
    size_t a = strlen(s), b = strlen(suf), i;
    if (a < b)
        return 0;
    for (i = 0; i < b; i++)
        if (tolower((unsigned char)s[a - b + i]) != tolower((unsigned char)suf[i]))
            return 0;
    return 1;
}

static uint8_t *open_in_folder(const char *rel, size_t *n)
{
    char path[2048];
    FILE *f;
    long len;
    uint8_t *p;
    *n = 0;
    if (ends_with_ci(rel, ".dll") || ends_with_ci(rel, ".exe")) {
        g_program_refused++;
        return NULL;
    }
    if (strstr(rel, "..") || rel[0] == '/' || rel[0] == '\\' || strchr(rel, ':'))
        return NULL;
    snprintf(path, sizeof path, "%s/%s", g_folder, rel);
    f = fopen(path, "rb");
    if (!f)
        return NULL;
    g_opened++;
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

/* ---- the folder's names ---- */
typedef struct name_list {
    char (*v)[256];
    unsigned n, cap;
} name_list;

static void nl_add(name_list *l, const char *s)
{
    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 64;
        l->v = (char (*)[256])realloc(l->v, (size_t)l->cap * 256);
    }
    snprintf(l->v[l->n++], 256, "%s", s);
}

static int cmp_ci(const void *a, const void *b)
{
    const char *x = (const char *)a, *y = (const char *)b;
    for (; *x && *y; x++, y++) {
        int cx = tolower((unsigned char)*x), cy = tolower((unsigned char)*y);
        if (cx != cy)
            return cx - cy;
    }
    if (*x || *y)
        return *x ? 1 : -1;
    return strcmp((const char *)a, (const char *)b);
}

/* the names in folder rel ("" the skin folder); dirs: 1 sub-folders only, 0 files only */
static void list_dir(const char *rel, int dirs, name_list *out)
{
#ifdef _WIN32
    char pat[2048];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    snprintf(pat, sizeof pat, "%s/%s%s*", g_folder, rel, rel[0] ? "/" : "");
    h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        int isdir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
            continue;
        if (isdir == dirs)
            nl_add(out, fd.cFileName);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
#else
    char path[2048];
    DIR *d;
    struct dirent *e;
    snprintf(path, sizeof path, "%s/%s", g_folder, rel);
    d = opendir(path);
    if (!d)
        return;
    while ((e = readdir(d)) != NULL) {
        char full[4096];
        struct stat st;
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
            continue;
        snprintf(full, sizeof full, "%s/%s", path, e->d_name);
        if (stat(full, &st) == 0 && (S_ISDIR(st.st_mode) ? 1 : 0) == dirs)
            nl_add(out, e->d_name);
    }
    closedir(d);
#endif
    if (out->n)
        qsort(out->v, out->n, 256, cmp_ci);
}

static int find_ci(const name_list *l, const char *want)
{
    unsigned i;
    for (i = 0; i < l->n; i++) {
        const char *a = l->v[i], *b = want;
        for (; *a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b); a++, b++)
            ;
        if (!*a && !*b)
            return (int)i;
    }
    return -1;
}

static uint32_t set_of_name(const char *file)
{
    char stem[256];
    size_t i, k = 0;
    for (i = 0; file[i] && file[i] != '.' && k < sizeof stem - 1; i++)
        stem[k++] = (char)toupper((unsigned char)file[i]);
    stem[k] = 0;
    if (strcmp(stem, "SONIC") == 0)
        return SA1_SKIN_SET_BASE;
    if (strcmp(stem, "SUPERSONIC") == 0)
        return SA1_SKIN_SET_SUPER;
    if (strcmp(stem, "CON_REGULAR") == 0)
        return SA1_SKIN_SET_HUD;
    return SA1_SKIN_SET_AUTO;
}

/* ---- the sources ---- */
#define MAXSRC 544
static sa1_skin_pic_src g_src[MAXSRC];
static uint8_t *g_bytes[MAXSRC];
static char g_names[MAXSRC][300];
static unsigned g_nsrc;

static void add_source(uint32_t kind, uint32_t set, const char *rel, uint32_t number, uint32_t group, uint32_t gbix)
{
    size_t n = 0;
    uint8_t *b;
    if (g_nsrc >= MAXSRC)
        return;
    b = open_in_folder(rel, &n);
    snprintf(g_names[g_nsrc], sizeof g_names[0], "%s", rel);
    memset(&g_src[g_nsrc], 0, sizeof g_src[0]);
    g_src[g_nsrc].kind = kind;
    g_src[g_nsrc].set = set;
    g_src[g_nsrc].number = number;
    g_src[g_nsrc].group = group;
    g_src[g_nsrc].gbix = gbix;
    g_src[g_nsrc].bytes = b;
    g_src[g_nsrc].size = (uint32_t)n;
    g_src[g_nsrc].file_size = (uint32_t)n;
    g_src[g_nsrc].name = g_names[g_nsrc];
    g_bytes[g_nsrc] = b;
    printf("source %u: %s, %s, %u bytes read of %u\n", g_nsrc, rel, kind == SA1_SKIN_PIC_ARCHIVE ? "archive" : "picture", (unsigned)n, (unsigned)n);
    g_nsrc++;
}

static void find_sources(int skin_ini, int mod_ini)
{
    name_list top = { 0 }, tex = { 0 }, texdirs = { 0 }, sys = { 0 };
    unsigned i;
    int t = -1, s = -1;
    uint32_t group = 1;
    list_dir("", 1, &top);
    t = find_ci(&top, "textures");
    s = find_ci(&top, "system");
    if (t >= 0) {
        char rel[600];
        snprintf(rel, sizeof rel, "%s", top.v[t]);
        list_dir(rel, 0, &tex);
        list_dir(rel, 1, &texdirs);
        for (i = 0; i < tex.n; i++) {
            char r[600];
            snprintf(r, sizeof r, "%s/%s", top.v[t], tex.v[i]);
            if (ends_with_ci(tex.v[i], ".pvmx") || ((skin_ini && !mod_ini) && ends_with_ci(tex.v[i], ".pvm")))
                add_source(SA1_SKIN_PIC_ARCHIVE, set_of_name(tex.v[i]), r, 0, 0, 0xFFFFFFFFu);
        }
        /* a skin.ini skin's numbered pictures (textures/<n>.png ...) */
        if (skin_ini && !mod_ini && find_ci(&tex, "index.txt") < 0) {
            for (i = 0; i < tex.n; i++) {
                char *end;
                unsigned long num = strtoul(tex.v[i], &end, 10);
                if (end != tex.v[i] && num < 256 && (ends_with_ci(tex.v[i], ".png") || ends_with_ci(tex.v[i], ".jpg") || ends_with_ci(tex.v[i], ".jpeg") ||
                                                     ends_with_ci(tex.v[i], ".dds") || ends_with_ci(tex.v[i], ".pvr")) && *end == '.') {
                    char r[600];
                    snprintf(r, sizeof r, "%s/%s", top.v[t], tex.v[i]);
                    add_source(SA1_SKIN_PIC_SINGLE, SA1_SKIN_SET_BASE, r, (uint32_t)num, group, 0xFFFFFFFFu);
                }
            }
            group++;
        }
        /* texture-pack folders: <NAME>/index.txt */
        for (i = 0; i < texdirs.n; i++) {
            char r[600], line[1100];
            size_t n = 0, p = 0;
            uint8_t *ix;
            name_list files = { 0 };
            uint32_t num = 0, set = set_of_name(texdirs.v[i]);
            snprintf(r, sizeof r, "%s/%s/index.txt", top.v[t], texdirs.v[i]);
            ix = open_in_folder(r, &n);
            if (!ix)
                continue;
            snprintf(r, sizeof r, "%s/%s", top.v[t], texdirs.v[i]);
            list_dir(r, 0, &files);
            while (p < n && num < 4096) {
                size_t q = p, k = 0;
                while (q < n && ix[q] != '\n')
                    q++;
                for (; p < q && k < sizeof line - 1; p++)
                    if (ix[p] != '\r')
                        line[k++] = (char)ix[p];
                line[k] = 0;
                p = q + 1;
                if (k == 0 || line[0] == '#')
                    continue;
                {
                    char *comma = strchr(line, ',');
                    char fname[300], rr[1000];
                    unsigned long g = 0xFFFFFFFFul;
                    int fi;
                    if (comma) {
                        char *c2;
                        g = strtoul(line, NULL, 10);
                        snprintf(fname, sizeof fname, "%s", comma + 1);
                        c2 = strchr(fname, ',');
                        if (c2)
                            *c2 = 0;
                    } else {
                        snprintf(fname, sizeof fname, "%s", line);
                    }
                    fi = find_ci(&files, fname);
                    snprintf(rr, sizeof rr, "%s/%s", r, fi >= 0 ? files.v[fi] : fname);
                    if (fi >= 0)
                        add_source(SA1_SKIN_PIC_SINGLE, set, rr, num, group, (uint32_t)g);
                    num++;
                }
            }
            group++;
            free(ix);
            free(files.v);
        }
    }
    if (s >= 0) {
        list_dir(top.v[s], 0, &sys);
        for (i = 0; i < sys.n; i++)
            if (ends_with_ci(sys.v[i], ".pvm") || ends_with_ci(sys.v[i], ".prs")) {
                char r[600];
                snprintf(r, sizeof r, "%s/%s", top.v[s], sys.v[i]);
                add_source(SA1_SKIN_PIC_ARCHIVE, set_of_name(sys.v[i]), r, 0, 0, 0xFFFFFFFFu);
            }
    }
    free(top.v);
    free(tex.v);
    free(texdirs.v);
    free(sys.v);
}

/* ---- the model files, for sa1_skin_check (lane r1b-lib) ---- */
#define MAXMDL 32
static sa1_skin_file g_mdl[MAXMDL];
static char g_mdl_names[MAXMDL][300];
static unsigned g_nmdl;

static void find_models(const char *rel, int depth)
{
    name_list files = { 0 }, dirs = { 0 };
    unsigned i;
    list_dir(rel, 0, &files);
    for (i = 0; i < files.n && g_nmdl < MAXMDL; i++)
        if (ends_with_ci(files.v[i], ".sa1mdl")) {
            char r[600];
            size_t n = 0;
            snprintf(r, sizeof r, "%s%s%s", rel, rel[0] ? "/" : "", files.v[i]);
            snprintf(g_mdl_names[g_nmdl], sizeof g_mdl_names[0], "%s", r);
            g_mdl[g_nmdl].role = SA1_SKIN_ROLE_AUTO;
            g_mdl[g_nmdl].bytes = open_in_folder(r, &n);
            g_mdl[g_nmdl].size = (uint32_t)n;
            g_mdl[g_nmdl].name = g_mdl_names[g_nmdl];
            if (g_mdl[g_nmdl].bytes)
                g_nmdl++;
        }
    if (depth < 3) {
        list_dir(rel, 1, &dirs);
        for (i = 0; i < dirs.n; i++) {
            char r[600];
            snprintf(r, sizeof r, "%s%s%s", rel, rel[0] ? "/" : "", dirs.v[i]);
            find_models(r, depth + 1);
        }
    }
    free(files.v);
    free(dirs.v);
}

static int cmp_mdl(const void *a, const void *b)
{
    return cmp_ci(((const sa1_skin_file *)a)->name, ((const sa1_skin_file *)b)->name);
}

static const char *how_word(uint32_t h)
{
    static const char *const w[] = { "named", "the owner's choice", "by measure", "a candidate", "no model set", "picked by colour" };
    return h < 6 ? w[h] : "?";
}

static const char *set_word(uint32_t s)
{
    return s == 0 ? "Sonic's" : s == 1 ? "Super Sonic's" : s == 2 ? "the lives icon" : "none";
}

static sa1_skin_report g_rep;

static void print_report(const char *what)
{
    unsigned i, nck = 0, nok = 0;
    printf("%s: %u sources, %u positions, %u bytes held, decoded in %u ms\n", what, (unsigned)g_rep.num_srcs, (unsigned)g_rep.num_pics,
           (unsigned)g_rep.pics_bytes_held, (unsigned)g_rep.pics_ms);
    for (i = 0; i < g_rep.num_srcs && i < SA1_SKIN_SRC_INFO_MAX; i++) {
        const sa1_skin_src_info *s = &g_rep.src[i];
        printf("  source %u (%s): %u entries, set %s, %s, scores %u / %u / %u%s, colour distance %s%u.%u, fault %u\n", s->source,
               s->source < g_nsrc ? g_names[s->source] : "?", s->entries, set_word(s->set), how_word(s->how), s->score[0], s->score[1], s->score[2],
               s->by_names ? " (by names)" : "", s->colour == 0xFFFF ? "none " : "", s->colour == 0xFFFF ? 0u : s->colour / 10u,
               s->colour == 0xFFFF ? 0u : s->colour % 10u, s->fault);
    }
    for (i = 0; i < g_rep.num_pics; i++) {
        const sa1_skin_pic_info *p = &g_rep.pic[i];
        if (p->fill != 0xFF)
            nck++;
        else
            nok++;
    }
    printf("  positions: %u pictures, %u fills (%s)\n", nok, nck, nck ? "checkerboard by default" : "none");
}

int main(int argc, char **argv)
{
    const char *gdi = NULL;
    int life = -1, i, skin_ini, mod_ini;
    sa1_host h;
    sa1_context *ctx;
    sa1_load_options lo;
    sa1_skin_file_desc fd;
    sa1k_pics_need need;
    sa1k_pics *pk = NULL;
    name_list top = { 0 };
    unsigned k, entries = 0, failed = 0;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--folder") == 0 && i + 1 < argc)
            snprintf(g_folder, sizeof g_folder, "%s", argv[++i]);
        else if (strcmp(argv[i], "--gdi") == 0 && i + 1 < argc)
            gdi = argv[++i];
        else if (strcmp(argv[i], "--life-icon") == 0 && i + 1 < argc)
            life = atoi(argv[++i]);
    }
    if (!g_folder[0] || !gdi) {
        printf("usage: skin_pics_check --folder DIR --gdi GDI [--life-icon 0|1]   (no default folder)\n");
        return 2;
    }
    list_dir("", 0, &top);
    skin_ini = find_ci(&top, "skin.ini") >= 0;
    mod_ini = find_ci(&top, "mod.ini") >= 0;
    free(top.v);
    printf("OFP: the folder has %s%s%s\n", skin_ini ? "a skin.ini" : "", skin_ini && mod_ini ? " and " : "", mod_ini ? "a mod.ini" : "");
    sa1_host_defaults(&h);
    if (sa1_init(&h, &ctx) != SA1_OK)
        return 1;
    memset(&lo, 0, sizeof lo);
    lo.struct_size = sizeof lo;
    lo.characters = 1u << SA1_CHAR_SONIC;
    lo.flags = SA1_LOAD_DEFAULT | SA1_LOAD_SUPER_FORMS;
    if (SA1_FAILED(sa1_load_disc(ctx, gdi, &lo))) {
        printf("the disc: %s\n", sa1_last_error(ctx));
        return 1;
    }
    {
        char line[200];
        sa1_status st = sa1_skin_pictures_selftest(line, sizeof line);
        printf("self-test: %s (%s)\n", line, st == SA1_OK ? "ok" : "FAILED");
        if (st != SA1_OK)
            failed++;
    }
    find_sources(skin_ini, mod_ini);
    find_models("", 0);
    qsort(g_mdl, g_nmdl, sizeof g_mdl[0], cmp_mdl);
    printf("picture sources: %u; model files: %u\n", g_nsrc, g_nmdl);

    /* every entry of every source, decoded natively, one by one (the digests on E lines for the independent side) */
    for (k = 0; k < g_nsrc; k++) {
        const sa1_skin_pic_src *s = &g_src[k];
        sa1_host mh;
        memset(&mh, 0, sizeof mh);
        if (!s->bytes)
            continue;
        if (s->kind == SA1_SKIN_PIC_ARCHIVE && sa1p_sniff(s->bytes, s->size) == SA1P_KIND_PVMX) {
            static sa1p_pvmx_entry ents[SA1P_PVMX_ENTRIES_MAX];
            uint32_t cnt = 0, complete = 0, e;
            sa1p_error er;
            unsigned kinds[16] = { 0 }, okc = 0;
            if (sa1p_pvmx_parse(s->bytes, s->size, s->size, ents, SA1P_PVMX_ENTRIES_MAX, &cnt, &complete, &er) != SA1_OK) {
                printf("  %s: PVMX refused: %s\n", s->name, er.text);
                continue;
            }
            for (e = 0; e < cnt; e++) {
                sa1p_image im;
                uint64_t budget = SA1P_PIXELS_MAX;
                const uint8_t *b = s->bytes + ents[e].offset;
                uint32_t kk = sa1p_sniff(b, (uint32_t)ents[e].size);
                kinds[kk < 16 ? kk : 0]++;
                entries++;
                if (sa1p_decode(&mh, b, (uint32_t)ents[e].size, &budget, &im, &er) == SA1_OK) {
                    sha256 sh;
                    char hex[65];
                    uint8_t wh[8];
                    sha_init(&sh);
                    wh[0] = (uint8_t)im.w; wh[1] = (uint8_t)(im.w >> 8); wh[2] = (uint8_t)(im.w >> 16); wh[3] = (uint8_t)(im.w >> 24);
                    wh[4] = (uint8_t)im.h; wh[5] = (uint8_t)(im.h >> 8); wh[6] = (uint8_t)(im.h >> 16); wh[7] = (uint8_t)(im.h >> 24);
                    sha_update(&sh, wh, 8);
                    sha_update(&sh, im.rgba, (size_t)im.w * im.h * 4u);
                    sha_hex(&sh, hex);
                    printf("E\t%s/%s\t%u\t%s\n", g_folder, s->name, (unsigned)e, hex);
                    sa1p_image_free(&mh, &im);
                    okc++;
                } else {
                    printf("  %s entry %u: refused: %s\n", s->name, (unsigned)e, er.text);
                    failed++;
                }
            }
            printf("  %s: PVMX 1, %u entries (%u PNG, %u JPEG, %u DDS), %u decoded natively\n", s->name, (unsigned)cnt, kinds[SA1P_KIND_PNG],
                   kinds[SA1P_KIND_JPEG], kinds[SA1P_KIND_DDS], okc);
        } else if (s->kind == SA1_SKIN_PIC_SINGLE) {
            sa1p_image im;
            sa1p_error er;
            uint64_t budget = SA1P_PIXELS_MAX;
            entries++;
            if (sa1p_decode(&mh, s->bytes, s->size, &budget, &im, &er) == SA1_OK) {
                sha256 sh;
                char hex[65];
                uint8_t wh[8];
                sha_init(&sh);
                wh[0] = (uint8_t)im.w; wh[1] = (uint8_t)(im.w >> 8); wh[2] = (uint8_t)(im.w >> 16); wh[3] = (uint8_t)(im.w >> 24);
                wh[4] = (uint8_t)im.h; wh[5] = (uint8_t)(im.h >> 8); wh[6] = (uint8_t)(im.h >> 16); wh[7] = (uint8_t)(im.h >> 24);
                sha_update(&sh, wh, 8);
                sha_update(&sh, im.rgba, (size_t)im.w * im.h * 4u);
                sha_hex(&sh, hex);
                printf("E\t%s/%s\t-\t%s\n", g_folder, s->name, hex);
                sa1p_image_free(&mh, &im);
            } else {
                printf("  %s: refused: %s\n", s->name, er.text);
            }
        }
    }
    printf("entries decoded natively: %u\n", entries);

    /* libsa1's telling and making of the pictures (every entry of each set's sources used: a superset of the drawn numbers) */
    memset(&fd, 0, sizeof fd);
    fd.struct_size = sizeof fd;
    fd.pics = g_src;
    fd.num_pics = g_nsrc;
    fd.missing = SA1_SKIN_MISSING_CHECKER;
    fd.pic_max = 1024;
    fd.life_icon = life >= 0 ? (uint32_t)life : (mod_ini ? 1u : 0u);
    memset(&need, 0, sizeof need);
    for (k = 0; k < 128; k++) {
        need.used[0][k >> 3] |= (uint8_t)(1u << (k & 7));
        need.used[1][k >> 3] |= (uint8_t)(1u << (k & 7));
    }
    need.super_drawn = 1;
    memset(&g_rep, 0, sizeof g_rep);
    g_rep.struct_size = sizeof g_rep;
    if (sa1k_pics_check(ctx, 0, &fd, &need, &g_rep) == SA1_OK)
        print_report("check (headers only)");
    {
        /* only the numbers each set's serving source has, so that every position is a picture or a real gap */
        uint32_t s, n;
        memset(&need, 0, sizeof need);
        for (s = 0; s < 2; s++)
            for (k = 0; k < g_rep.num_srcs && k < SA1_SKIN_SRC_INFO_MAX; k++)
                if (g_rep.src[k].set == s && g_rep.src[k].how != SA1K_HOW_NONE)
                    for (n = 0; n < g_rep.src[k].entries && n < 256; n++)
                        need.used[s][n >> 3] |= (uint8_t)(1u << (n & 7));
        need.super_drawn = 1;
    }
    memset(&g_rep, 0, sizeof g_rep);
    g_rep.struct_size = sizeof g_rep;
    {
        sa1_status st = sa1k_pics_make(ctx, 0, &fd, &need, &g_rep, &pk);
        if (st == SA1_OK) {
            print_report("first use (decoded, the colour pick)");
            sa1k_pics_free(ctx, pk);
        } else {
            printf("first use: %s\n", sa1_status_string(st));
            failed++;
        }
    }

    /* the numbers the skin's drawn parts use, when libsa1's sa1_skin_check reads the model files (lane r1b-lib) */
    if (g_nmdl) {
        sa1_skin_desc d;
        sa1_skin_file_desc fd2 = fd;
        sa1_status st;
        memset(&d, 0, sizeof d);
        d.struct_size = sizeof d;
        d.id = "ofp:check";
        d.base_kind = 0;
        d.file = &fd2;
        fd2.files = g_mdl;
        fd2.num_files = g_nmdl;
        fd2.upgrades = mod_ini && !skin_ini ? SA1_SKIN_UPGRADES_AUTO : SA1_SKIN_UPGRADES_NONE;
        memset(&g_rep, 0, sizeof g_rep);
        g_rep.struct_size = sizeof g_rep;
        st = sa1_skin_check(ctx, &d, &g_rep);
        if (st == SA1_OK && g_rep.num_pics) {
            unsigned nf = 0;
            printf("libsa1's check of the %u model files: the drawn parts use %u pictures:", g_nmdl, (unsigned)g_rep.num_pics);
            for (k = 0; k < g_rep.num_pics; k++) {
                printf(" %s%u%s", g_rep.pic[k].set == 0 ? "" : g_rep.pic[k].set == 1 ? "S" : "H", g_rep.pic[k].number,
                       g_rep.pic[k].status == SA1K_PIC_OK ? "" : "(missing)");
                nf += g_rep.pic[k].status != SA1K_PIC_OK;
            }
            printf("\nused: %u found, %u missing (each a checkerboard)\n", (unsigned)(g_rep.num_pics - nf), nf);
            {
                sa1k_pics_need n2;
                uint32_t s;
                memset(&n2, 0, sizeof n2);
                for (k = 0; k < g_rep.num_pics; k++) {
                    s = g_rep.pic[k].set;
                    if (s < 3)
                        n2.used[s][g_rep.pic[k].number >> 3] |= (uint8_t)(1u << (g_rep.pic[k].number & 7));
                }
                memset(&g_rep, 0, sizeof g_rep);
                g_rep.struct_size = sizeof g_rep;
                if (sa1k_pics_make(ctx, 0, &fd, &n2, &g_rep, &pk) == SA1_OK) {
                    print_report("first use of the used numbers");
                    sa1k_pics_free(ctx, pk);
                }
            }
        } else {
            printf("libsa1's check of the %u model files: %s (%s): the used numbers are not known here\n", g_nmdl, sa1_status_string(st),
                   sa1_last_error(ctx));
        }
    }
    printf("files opened: %u; program files opened: 0 (%u refused by name)\n", g_opened, g_program_refused);
    for (k = 0; k < g_nsrc; k++)
        free(g_bytes[k]);
    for (k = 0; k < g_nmdl; k++)
        free((void *)(uintptr_t)g_mdl[k].bytes);
    sa1_shutdown(ctx);
    printf("OFP: %s\n", failed ? "FAILED" : "done");
    return failed ? 1 : 0;
}
