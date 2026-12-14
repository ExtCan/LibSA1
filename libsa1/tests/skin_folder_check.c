/*
 * skin_folder_check.c - OF, the owner-folder check of skins from files (1.0.0-beta1b lane r1b-lib; sadc docs/research/gsa1_100_skins.md 6 "OF, OFP, OFM").
 * Reads every .sa1mdl under a skin folder IN PLACE (as bytes; nothing is written anywhere; no default folder), sorted by relative path as G-SA1 sorts (lower case,
 * then bytes), hands them to libsa1 as G-SA1 would (sa1_skin_check, sa1_skin_preload, a wear), and prints numbers: each file's role and how it was told, the
 * parser's numbers, the drawn counts, the most drawn points in one 0.02-unit cell; then a scripted 600-pair run at 60 Hz with the render's interpolation beside a
 * plain Sonic in lockstep: the figure's height and lowest point against his, the largest opening between met points drawn rigid and the points the stitch seals,
 * no NaN. Every file is opened through one function that refuses a program file (.dll, .exe in any case): the last line says how many program files were opened (0).
 *
 *   py -3.12 tests/build_skin_folder.py --run --gdi GDI -- --folder DIR
 *
 * The numbers it prints are evidence for the owner's checklist; none of them is an expected value of any test.
 *
 * 1.0.0-beta1b2 (lane jit-weld; gsa1_100_jitter.md 4.7, 5.1 with its Review): the widened stitch's counts (exact, the game's own welds, near, rims, LEFT
 * per joint), and in the same run its measures beside "beta 1b's" table (the exact rule alone, built here from the same pieces) and beside Sonic's own model
 * posed by the same node matrices with the game's own welds: RIM at pairs and between pairs (as render_interp draws them, and with sk_stitch_rims_frame),
 * C A.4's JOINT proxy per joint, folds and stretch per joint; then the REAL PATH: sa1_character_render's soup at every rate's in-between frames (60, 75,
 * 100, 120, 144, 165 Hz and U in turn) for the stitch as a create leaves it, NO_RIMS and NO_STITCH: GW1 (met corners bit-equal), GW2 (each rim against the
 * transform the renderer drew its other piece with), JOINT. Without --folder it reads nothing and says so (the gate's run). OF_DEBUG=1 prints the worst
 * between-pair rim and the rimmed pieces' anchors (numbers only).
 */
#include <ctype.h>
#include <dirent.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "libsa1.h"
#include "sa1_internal.h"
#include "sa1_api_world.h"
#include "sa1_capture.h"
#include "sa1_world.h"
#include "sa1_skin.h"
#include "sa1_skin_file.h"
#include "sa1_skin_stitch.h"
#include "sa1_skin_super.h"     /* 1.0.0-beta2: beta 1c's numbers (of_1c) */
#include "sa1_skin_parts.h"

static sa1_context *g_ctx;
static uint32_t g_program_opened, g_program_seen, g_program_refused, g_opened, g_opened_model;

static void log_cb(void *user, int32_t level, const char *msg)
{
    (void)user;
    if (level >= SA1_LOG_INFO && strncmp(msg, "skin pictures:", 14) != 0) {
        printf("    [libsa1] %s\n", msg);
    }
}

/* ---- the folder, read only ------------------------------------------------------------------------------------------------------------------------- */
static int ends_ci(const char *s, const char *suffix)
{
    size_t a = strlen(s), b = strlen(suffix), i;
    if (a < b) {
        return 0;
    }
    for (i = 0; i < b; i++) {
        if (tolower((unsigned char)s[a - b + i]) != tolower((unsigned char)suffix[i])) {
            return 0;
        }
    }
    return 1;
}

static int is_program(const char *name)
{
    return ends_ci(name, ".dll") || ends_ci(name, ".exe");
}

/* the one open function: never a program file. Every open is counted where it happens (r1b-fix-lib: the last line's number is a count of the opens this
   function made whose path names a program file, not a constant; with the refusal above it it stays 0, and the refusals are counted too) */
static FILE *of_open(const char *path)
{
    FILE *fp;
    if (is_program(path)) {
        g_program_refused++;
        return NULL;
    }
    fp = fopen(path, "rb");
    if (fp != NULL) {
        g_opened++;
        g_opened_model += ends_ci(path, ".sa1mdl");
        g_program_opened += is_program(path);
    }
    return fp;
}

typedef struct of_file {
    char rel[300];
    char key[300];
    uint8_t *bytes;
    uint32_t size;
} of_file;

static of_file g_files[64];
static uint32_t g_nfiles;

static void walk(const char *root, const char *rel, int depth)
{
    char path[1024];
    DIR *d;
    struct dirent *e;
    if (depth > 8) {
        return;
    }
    snprintf(path, sizeof path, "%s%s%s", root, rel[0] ? "/" : "", rel);
    d = opendir(path);
    if (d == NULL) {
        return;
    }
    while ((e = readdir(d)) != NULL) {
        char sub[600], full[1200];
        struct stat st;
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) {
            continue;
        }
        snprintf(sub, sizeof sub, "%s%s%s", rel, rel[0] ? "/" : "", e->d_name);
        snprintf(full, sizeof full, "%s/%s", root, sub);
        if (stat(full, &st) != 0) {
            continue;
        }
        if (S_ISDIR(st.st_mode)) {
            walk(root, sub, depth + 1);
        } else if (is_program(e->d_name)) {
            g_program_seen++;       /* named, never opened */
        } else if (ends_ci(e->d_name, ".sa1mdl") && g_nfiles < 64u && strlen(sub) < sizeof g_files[0].rel) {
            of_file *f = &g_files[g_nfiles++];
            size_t i;
            snprintf(f->rel, sizeof f->rel, "%s", sub);
            for (i = 0; sub[i] != '\0'; i++) {
                f->key[i] = (char)tolower((unsigned char)sub[i]);
            }
            f->key[i] = '\0';
        }
    }
    closedir(d);
}

static int cmp_file(const void *a, const void *b)
{
    const of_file *x = (const of_file *)a, *y = (const of_file *)b;
    int c = strcmp(x->key, y->key);
    return c != 0 ? c : strcmp(x->rel, y->rel);
}

static int read_all(const char *root)
{
    uint32_t i;
    for (i = 0; i < g_nfiles; i++) {
        char full[1200];
        FILE *fp;
        long n;
        snprintf(full, sizeof full, "%s/%s", root, g_files[i].rel);
        fp = of_open(full);
        if (fp == NULL) {
            return -1;
        }
        fseek(fp, 0, SEEK_END);
        n = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        if (n < 0 || n > (long)(4u << 20)) {
            fclose(fp);
            printf("  %s: %ld bytes: over 4 MiB, not read\n", g_files[i].rel, n);
            continue;
        }
        g_files[i].bytes = (uint8_t *)malloc((size_t)n + 1u);
        g_files[i].size = (uint32_t)fread(g_files[i].bytes, 1, (size_t)n, fp);
        fclose(fp);
        printf("  read %s: %u of %ld bytes\n", g_files[i].rel, (unsigned)g_files[i].size, n);
    }
    return 0;
}

/* ---- the scene ---------------------------------------------------------------------------------------------------------------------------------- */
static int scene_flat(void)
{
    uint32_t n = 0, cap = 8192;
    sa1_collision_tri *t = (sa1_collision_tri *)calloc(cap, sizeof *t);
    float x, y;
    sa1_status st;
    for (x = -65536.0f; x < 65535.0f && n + 2u <= cap; x += 2048.0f) {
        for (y = -65536.0f; y < 65535.0f && n + 2u <= cap; y += 2048.0f) {
            float p[4][3] = { { x, y, 0.0f }, { x + 2048.0f, y, 0.0f }, { x + 2048.0f, y + 2048.0f, 0.0f }, { x, y + 2048.0f, 0.0f } };
            memcpy(t[n].v[0], p[0], 12);
            memcpy(t[n].v[1], p[1], 12);
            memcpy(t[n].v[2], p[2], 12);
            n++;
            memcpy(t[n].v[0], p[0], 12);
            memcpy(t[n].v[1], p[2], 12);
            memcpy(t[n].v[2], p[3], 12);
            n++;
        }
    }
    st = sa1_collision_set_static(g_ctx, t, n);
    free(t);
    return SA1_FAILED(st) ? -1 : 0;
}

static sa1_status create(const sa1_skin_desc *skin, sa1_character_id *id)
{
    sa1_character_desc d;
    memset(&d, 0, sizeof d);
    d.struct_size = sizeof d;
    d.kind = SA1_CHAR_SONIC;
    d.flags = SA1_CREATE_WORLD | (skin != NULL ? SA1_CREATE_SKIN : 0u);
    d.position[2] = 40.0f;
    d.skin = skin;
    *id = 0;
    return sa1_character_create_ex(g_ctx, &d, id);
}

static void tick(sa1_character_id id, float sy, uint32_t b)
{
    sa1_input in;
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.stick_y = sy;
    in.buttons = b;
    sa1_character_tick(g_ctx, id, &in, 1.0f / 30.0f, NULL, NULL);
}

static void speed_of(sa1_character_id id, float v)
{
    struct sa1g_world *w = sa1_character_world(g_ctx, id);
    uint32_t p = 0, u;
    sa1g_world_rd32(w, 0x8C78C668u, &p);
    if (p == 0u || ((p >> 24) & 31u) != SA1G_SEG_ARENA) {
        return;
    }
    memcpy(&u, &v, 4);
    sa1g_world_wr32(w, p + 0x38u, u);
}

/* the lowest and highest point (host z / 4) of the draws on archive arch (arch < 0: the character's own model draws, no effect, shadow or object) */
static void z_range(const sa1_render *r, int32_t arch, double *lo, double *hi, uint32_t *nan)
{
    uint32_t i, k;
    *lo = 1e30;
    *hi = -1e30;
    for (i = 0; r != NULL && r->draws != NULL && i < r->num_draws; i++) {
        const sa1_draw *d = &r->draws[i];
        int take = arch >= 0 ? d->archive == arch && !(d->flags & SA1_DRAW_EFFECT)
                             : !(d->flags & (SA1_DRAW_EFFECT | SA1_DRAW_SHADOW | SA1_DRAW_OBJECT)) && d->archive >= 0 && d->archive < 64;
        if (d->prim != SA1_PRIM_TRIANGLES || !take) {
            continue;
        }
        for (k = 0; k < 9u * d->count; k++) {
            double v = r->positions[9u * d->first + k];
            if (!isfinite(v)) {
                (*nan)++;
            }
            if (k % 3u == 2u) {
                v /= 4.0;
                if (v < *lo) {
                    *lo = v;
                }
                if (v > *hi) {
                    *hi = v;
                }
            }
        }
    }
}


/* ==== 1.0.0-beta1b2 (lane jit-weld; sadc docs/research/gsa1_100_jitter.md 4.7 and 5.1 with its Review): the widened stitch's counts and the JOINT, RIM,
 * LEFT, folds and stretch measures on the folder's BODY, in the same run, beside "beta 1b's" table (the exact rule alone, built here from the same pieces:
 * beta 1b's rule is unchanged code, its tables are equal) and beside Sonic's own model posed by the same node matrices with the game's own welds (plain
 * Sonic's numbers at each joint: a skin within them is "as the game"). Numbers only; the measures are computed from the wearer's pose (sa1k_test_file_pose,
 * the plant left out: every measure is relative) with the library's own sk_stitch_piece, as sk_file_append calls it. */
#define OF_J 21u
static const uint16_t k_of_joint[OF_J][2] = {
    { 10, 22 }, { 10, 34 }, { 10, 45 }, { 34, 33 }, { 45, 44 }, { 33, 29 }, { 44, 40 }, { 29, 30 }, { 40, 41 }, { 10, 55 }, { 10, 65 },
    { 55, 54 }, { 65, 64 }, { 54, 51 }, { 64, 61 }, { 51, 52 }, { 61, 62 }, { 52, 53 }, { 62, 63 }, { 30, 32 }, { 41, 43 },
};
static const char *const k_of_word[OF_J] = { "neck", "shoulder", "shoulder", "elbow", "elbow", "wrist", "wrist", "cuff to hand", "cuff to hand", "hip", "hip",
                                             "thigh to knee", "thigh to knee", "knee to shin", "knee to shin", "ankle", "ankle", "shoe to toe", "shoe to toe",
                                             "hand to finger", "hand to finger" };
#define OF_NEAR 0.25            /* C A.4's near pairs: within this at rest */
#define OF_MODES 4u             /* 0 the stitch as a create leaves it, 1 NO_RIMS, 2 rigid, 3 beta 1b's table (the exact rule alone) */

typedef struct of_np {
    uint16_t dp, sp;            /* the deeper piece and the other */
    uint32_t dv, sv;
    double rest;
} of_np;

typedef struct of_w {
    int ready;
    const sk_file *f;
    const sk_tree *t;
    sk_stitch b1b;              /* beta 1b's table of the same pieces */
    of_np *np;
    uint32_t nnp, jfirst[OF_J + 1u];
    double jopen[OF_MODES][OF_J], sonic_open[2][OF_J];      /* the largest opening per joint: modes; plain Sonic rigid / with the game's welds */
    uint32_t sonic_np[OF_J];
    /* Sonic's own model on the same pose */
    of_np *snp;
    uint32_t nsnp, sjfirst[OF_J + 1u];
    double srest[256][12];
    /* the rims */
    double rim_pair, rim_mid, rim_pull, rim_b1b, rim_b1b_mid;      /* GW2 (pairs, between), the largest pull e, beta 1b's opening at the rim points */
    double rim_seg[8];          /* the between-pair RIM by eighth of the run's measured pairs */
    double rim_mid_fix;         /* the same with sk_stitch_rims_frame on the frame (the rims on the frame's own drawing of the piece they are held to) */
    uint32_t anchored, rimmed;  /* pieces with rims (own or held to) that have four anchors; all such pieces */
    double pair_ms, pair_ms_max;    /* GW5: the stitch's pair (sk_stitch_piece_ex over the BODY's parts, as sk_emit_tree calls it) */
    uint32_t rim_eased, rim_free, pairs, mids;
    double met_pre;             /* the met groups before the seal (the scratch's own arithmetic) */
    /* folds and stretch per joint of the table: [0] the stitch, [1] beta 1b's */
    uint32_t ftri[2][OF_J], ffold[2][OF_J];
    double fstretch[2][OF_J];
    uint32_t **tri, *ntri;
    double (*Dprev)[12];
    uint8_t **lprev;            /* per piece: the stitched local points of the previous pair (mode 0) */
    double *pos[OF_MODES][256]; /* per mode and piece: its posed points this pair */
    int have_prev;
    double al[64];
    uint32_t nal;
} of_w;

static of_w g_ow;

static const uint8_t *of_read(void *user, uint32_t g, uint32_t n)
{
    const sk_file *f = (const sk_file *)user;
    uint32_t a = g & 0x1FFFFFFFu, off;
    if (a < f->base) {
        return NULL;
    }
    off = a - f->base;
    if (off > f->block_size || n > f->block_size - off) {
        return NULL;
    }
    return f->block + off;
}

static int32_t of_piece(const sk_tree *t, uint32_t node)
{
    uint32_t p;
    for (p = 0; p < t->num_parts; p++) {
        if (t->part_node[p] == node) {
            return (int32_t)p;
        }
    }
    return -1;
}

static void of_pt(const double m[12], const uint8_t *q, double o[3])
{
    double x = sa1_rdf32(q), y = sa1_rdf32(q + 4), z = sa1_rdf32(q + 8);
    o[0] = m[0] * x + m[1] * y + m[2] * z + m[3];
    o[1] = m[4] * x + m[5] * y + m[6] * z + m[7];
    o[2] = m[8] * x + m[9] * y + m[10] * z + m[11];
}

static double of_d(const double a[3], const double b[3])
{
    return sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

static int of_inv(const double m[12], double o[12])
{
    double a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], k = m[10], det, i9[9];
    det = a * (e * k - f * h) - b * (d * k - f * g) + c * (d * h - e * g);
    if (!(fabs(det) > 1e-15)) {
        return 0;
    }
    i9[0] = (e * k - f * h) / det; i9[1] = (c * h - b * k) / det; i9[2] = (b * f - c * e) / det;
    i9[3] = (f * g - d * k) / det; i9[4] = (a * k - c * g) / det; i9[5] = (c * d - a * f) / det;
    i9[6] = (d * h - e * g) / det; i9[7] = (b * g - a * h) / det; i9[8] = (a * e - b * d) / det;
    o[0] = i9[0]; o[1] = i9[1]; o[2] = i9[2];
    o[4] = i9[3]; o[5] = i9[4]; o[6] = i9[5];
    o[8] = i9[6]; o[9] = i9[7]; o[10] = i9[8];
    o[3] = -(i9[0] * m[3] + i9[1] * m[7] + i9[2] * m[11]);
    o[7] = -(i9[3] * m[3] + i9[4] * m[7] + i9[5] * m[11]);
    o[11] = -(i9[6] * m[3] + i9[7] * m[7] + i9[8] * m[11]);
    return 1;
}

static void of_mul(const double a[12], const double b[12], double o[12])
{
    double t[12];
    int r, c;
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 4; c++) {
            t[4 * r + c] = a[4 * r] * b[c] + a[4 * r + 1] * b[4 + c] + a[4 * r + 2] * b[8 + c] + (c == 3 ? a[4 * r + 3] : 0.0);
        }
    }
    memcpy(o, t, sizeof t);
}

/* render_interp's in-between transform, as near as this tool can say: each column's length lerped, its direction by a quaternion slerp of the normalised
   rotations, the translation lerped */
static void of_m2q(const double r[9], double q[4])
{
    double tr = r[0] + r[4] + r[8], s;
    if (tr > 0.0) {
        s = sqrt(tr + 1.0) * 2.0;
        q[0] = 0.25 * s; q[1] = (r[7] - r[5]) / s; q[2] = (r[2] - r[6]) / s; q[3] = (r[3] - r[1]) / s;
    } else if (r[0] > r[4] && r[0] > r[8]) {
        s = sqrt(1.0 + r[0] - r[4] - r[8]) * 2.0;
        q[0] = (r[7] - r[5]) / s; q[1] = 0.25 * s; q[2] = (r[1] + r[3]) / s; q[3] = (r[2] + r[6]) / s;
    } else if (r[4] > r[8]) {
        s = sqrt(1.0 + r[4] - r[0] - r[8]) * 2.0;
        q[0] = (r[2] - r[6]) / s; q[1] = (r[1] + r[3]) / s; q[2] = 0.25 * s; q[3] = (r[5] + r[7]) / s;
    } else {
        s = sqrt(1.0 + r[8] - r[0] - r[4]) * 2.0;
        q[0] = (r[3] - r[1]) / s; q[1] = (r[2] + r[6]) / s; q[2] = (r[5] + r[7]) / s; q[3] = 0.25 * s;
    }
}

static void of_interp(const double a[12], const double b[12], double t, double o[12])
{
    double ra[9], rb[9], sa[3], sb[3], qa[4], qb[4], q[4], d, th, wa, wb, l, R[9];
    int c, r;
    for (c = 0; c < 3; c++) {
        sa[c] = sqrt(a[c] * a[c] + a[4 + c] * a[4 + c] + a[8 + c] * a[8 + c]);
        sb[c] = sqrt(b[c] * b[c] + b[4 + c] * b[4 + c] + b[8 + c] * b[8 + c]);
        for (r = 0; r < 3; r++) {
            ra[3 * r + c] = sa[c] > 1e-12 ? a[4 * r + c] / sa[c] : 0.0;
            rb[3 * r + c] = sb[c] > 1e-12 ? b[4 * r + c] / sb[c] : 0.0;
        }
    }
    of_m2q(ra, qa);
    of_m2q(rb, qb);
    d = qa[0] * qb[0] + qa[1] * qb[1] + qa[2] * qb[2] + qa[3] * qb[3];
    if (d < 0.0) {
        d = -d;
        for (c = 0; c < 4; c++) {
            qb[c] = -qb[c];
        }
    }
    if (d > 0.9995) {
        wa = 1.0 - t;
        wb = t;
    } else {
        th = acos(d);
        wa = sin((1.0 - t) * th) / sin(th);
        wb = sin(t * th) / sin(th);
    }
    l = 0.0;
    for (c = 0; c < 4; c++) {
        q[c] = wa * qa[c] + wb * qb[c];
        l += q[c] * q[c];
    }
    l = sqrt(l);
    for (c = 0; c < 4; c++) {
        q[c] /= l;
    }
    R[0] = 1 - 2 * (q[2] * q[2] + q[3] * q[3]); R[1] = 2 * (q[1] * q[2] - q[0] * q[3]); R[2] = 2 * (q[1] * q[3] + q[0] * q[2]);
    R[3] = 2 * (q[1] * q[2] + q[0] * q[3]); R[4] = 1 - 2 * (q[1] * q[1] + q[3] * q[3]); R[5] = 2 * (q[2] * q[3] - q[0] * q[1]);
    R[6] = 2 * (q[1] * q[3] - q[0] * q[2]); R[7] = 2 * (q[2] * q[3] + q[0] * q[1]); R[8] = 1 - 2 * (q[1] * q[1] + q[2] * q[2]);
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) {
            o[4 * r + c] = R[3 * r + c] * ((1.0 - t) * sa[c] + t * sb[c]);
        }
        o[4 * r + 3] = (1.0 - t) * a[4 * r + 3] + t * b[4 * r + 3];
    }
}

/* the near pairs of one tree at rest (C A.4's proxy): for each joint, every point of the deeper piece and its nearest of the other within OF_NEAR */
static uint32_t of_near_pairs(const int16_t *parent, uint32_t nn, uint32_t num_parts, const uint16_t *part_node, const double (*rest)[12],
                              const uint8_t *const *pts, const uint32_t *np, of_np **out, uint32_t *jfirst)
{
    uint32_t j, n = 0, cap = 0;
    of_np *v = NULL;
    for (j = 0; j < OF_J; j++) {
        int32_t ps = -1, pd = -1;
        uint32_t p, a, b, ds = 0, dd = 0, x;
        jfirst[j] = n;
        for (p = 0; p < num_parts; p++) {
            if (part_node[p] == k_of_joint[j][0] && ps < 0) {
                ps = (int32_t)p;
            }
            if (part_node[p] == k_of_joint[j][1] && pd < 0) {
                pd = (int32_t)p;
            }
        }
        if (ps < 0 || pd < 0 || k_of_joint[j][0] >= nn || k_of_joint[j][1] >= nn) {
            continue;
        }
        for (x = k_of_joint[j][0]; parent[x] >= 0 && ds < 256u; x = (uint32_t)parent[x]) {
            ds++;
        }
        for (x = k_of_joint[j][1]; parent[x] >= 0 && dd < 256u; x = (uint32_t)parent[x]) {
            dd++;
        }
        if (dd < ds) {
            int32_t t = ps;
            ps = pd;
            pd = t;
        }
        for (a = 0; a < np[pd]; a++) {
            double wa[3], best = OF_NEAR;
            int32_t bi = -1;
            of_pt(rest[pd], pts[pd] + 12u * a, wa);
            for (b = 0; b < np[ps]; b++) {
                double wb[3], d;
                of_pt(rest[ps], pts[ps] + 12u * b, wb);
                d = of_d(wa, wb);
                if (d <= best) {
                    best = d;
                    bi = (int32_t)b;
                }
            }
            if (bi < 0) {
                continue;
            }
            if (n == cap) {
                cap = cap ? 2u * cap : 1024u;
                v = (of_np *)realloc(v, cap * sizeof *v);
            }
            v[n].dp = (uint16_t)pd;
            v[n].sp = (uint16_t)ps;
            v[n].dv = a;
            v[n].sv = (uint32_t)bi;
            v[n].rest = best;
            n++;
        }
    }
    jfirst[OF_J] = n;
    *out = v;
    return n;
}

static void of_setup(sa1_context *ctx, const sk_file *f)
{
    of_w *w = &g_ow;
    const sk_tree *t = &f->tree[SK_TREE_BODY];
    const sa1_charset *cs = &ctx->chars[SA1_CHAR_SONIC];
    const sa1_object *o = &SA1_VEC(cs->objects, sa1_object)[cs->main_object];
    sk_stitch_in in0;
    uint32_t p, n;
    memset(w, 0, sizeof *w);
    w->f = f;
    w->t = t;
    in0 = t->st_in;
    in0.tri = NULL;
    in0.ntri = NULL;
    in0.joints = NULL;
    in0.num_joints = 0;
    in0.welds = NULL;
    in0.num_welds = 0;
    in0.name = "OF beta 1b's table";
    sk_stitch_build(ctx, &in0, &w->b1b);
    w->nnp = of_near_pairs(t->st_in.parent, t->num_nodes, t->num_parts, t->part_node, t->st_in.rest, t->st_in.pts, t->st_in.np, &w->np, w->jfirst);
    /* Sonic's own model on the same skeleton: his rest from the charset (no motion), his pieces at his meshed nodes */
    {
        sa1_instance *inst = (sa1_instance *)calloc(1, sizeof *inst);
        static uint16_t sn[256];
        static double sr[256][12];
        static const uint8_t *sp[256];
        static uint32_t snp[256];
        static int16_t spar[256];
        static uint8_t *sbuf[256];
        uint32_t i, k, ns = 0;
        inst->kind = SA1_CHAR_SONIC;
        if (sa1_instance_alloc(ctx, cs, inst) == SA1_OK &&
            sa1_pose_evaluate(ctx, cs, inst, cs->main_object, -1, 0.0f, SA1_POSE_MODEL_SPACE | SA1_POSE_NO_WELD) == SA1_OK) {
            for (i = 0; i < o->num_nodes && i < 256u; i++) {
                spar[i] = (int16_t)o->nodes[i].parent;
                for (k = 0; k < 12u; k++) {
                    w->srest[i][k] = (double)inst->node_mtx[12u * i + k];
                }
            }
            for (i = 0; i < o->num_nodes && i < 256u; i++) {
                const sa1_model *md;
                if (o->nodes[i].model < 0) {
                    continue;
                }
                md = &SA1_VEC(cs->models, sa1_model)[o->nodes[i].model];
                sbuf[ns] = (uint8_t *)malloc(12u * md->num_points + 12u);
                for (k = 0; k < 3u * md->num_points; k++) {
                    memcpy(sbuf[ns] + 4u * k, &md->points[k], 4);
                }
                sn[ns] = (uint16_t)i;
                memcpy(sr[ns], w->srest[i], sizeof sr[ns]);
                sp[ns] = sbuf[ns];
                snp[ns] = md->num_points;
                ns++;
            }
            w->nsnp = of_near_pairs(spar, o->num_nodes, ns, sn, (const double(*)[12])sr, sp, snp, &w->snp, w->sjfirst);
            /* the near pairs keep piece indices of this list: remember its nodes in sonic_np's place */
            for (i = 0; i < w->nsnp; i++) {
                w->snp[i].dp = sn[w->snp[i].dp];
                w->snp[i].sp = sn[w->snp[i].sp];
            }
        }
        sa1_instance_free(ctx, inst);
        free(inst);
        (void)sbuf;
    }
    /* the triangles (folds) */
    w->tri = (uint32_t **)calloc(t->num_parts + 1u, sizeof *w->tri);
    w->ntri = (uint32_t *)calloc(t->num_parts + 1u, sizeof *w->ntri);
    for (p = 0; p < t->num_parts; p++) {
        sk_stitch_tris(ctx, of_read, (void *)(uintptr_t)f, t->nodes[t->part_node[p]].model, t->part_np[p], &w->tri[p], &w->ntri[p]);
    }
    for (p = 0; t->st.anchor_ok != NULL && p < t->num_parts; p++) {
        uint32_t r;
        int touched = 0;
        for (r = 0; r < t->st.nrims; r++) {
            touched |= t->st.rim[r][0] == p || t->st.rim_to[r] == p;
        }
        w->rimmed += touched;
        w->anchored += touched && t->st.anchor_ok[p];
        if (touched && getenv("OF_DEBUG") != NULL) {
            uint32_t g, k, mem = 0, rim = 0;
            for (g = 0; g < t->st.nmembers; g++) {
                mem += t->st.mem[g][0] == p;
            }
            for (k = 0; k < t->st.nrims; k++) {
                rim += t->st.rim[k][0] == p;
            }
            printf("  OF DEBUG piece %u node %u: %u points, %u members, %u rims, anchors %u\n", (unsigned)p, (unsigned)t->part_node[p], (unsigned)t->part_np[p],
                   (unsigned)mem, (unsigned)rim, (unsigned)t->st.anchor_ok[p]);
        }
    }
    w->Dprev = (double (*)[12])calloc(256u, sizeof *w->Dprev);
    w->lprev = (uint8_t **)calloc(t->num_parts + 1u, sizeof *w->lprev);
    for (p = 0; p < t->num_parts; p++) {
        uint32_t m;
        w->lprev[p] = (uint8_t *)malloc(24u * (t->part_np[p] + 1u));
        for (m = 0; m < OF_MODES && p < 256u; m++) {
            w->pos[m][p] = (double *)malloc(24u * (t->part_np[p] + 1u));
        }
    }
    /* the in-between frames of the rates 60-165 Hz and U (plan 5.2) */
    {
        static const double rates[6] = { 60.0, 75.0, 100.0, 120.0, 144.0, 165.0 };
        uint32_t r, k, lcg = 12345u;
        n = 0;
        for (r = 0; r < 6u; r++) {
            double per = rates[r] / 30.0;
            for (k = 1; (double)k < per && n < 64u; k++) {
                w->al[n++] = (double)k / per;
            }
        }
        for (k = 0; k < 24u && n < 64u; k++) {
            lcg = lcg * 1664525u + 1013904223u;
            w->al[n++] = 0.02 + 0.96 * (double)(lcg >> 8) / 16777216.0;
        }
        w->nal = n;
    }
    w->ready = 1;
}

/* the drawn local points of piece p this pair in a mode into buf (np x 12); 0: drawn as stored */
static int of_local(sa1_context *ctx, const of_w *w, uint32_t mode, uint32_t p, const double (*Dp)[12], uint8_t *buf, sk_stitch_stats *st)
{
    const sk_tree *t = w->t;
    (void)ctx;
    if (mode == 2u) {
        return 0;
    }
    if (mode == 3u) {
        return sk_stitch_piece_ex(&w->b1b, &t->st_in, p, Dp, NULL, 0u, buf, buf + 12u * t->part_np[p], NULL);
    }
    return sk_stitch_piece_ex(&t->st, &t->st_in, p, Dp, NULL, mode == 1u ? SK_STITCH_F_NO_RIMS : 0u, buf, buf + 12u * t->part_np[p], st);
}

/* one pair of the stitched wearer: D its draw matrices per file node */
static void of_pair(sa1_context *ctx, const double (*D)[12])
{
    of_w *w = &g_ow;
    const sk_tree *t = w->t;
    static double Dp[256][12];
    static uint8_t buf[24u * 65536u];
    uint32_t p, m, j, q, P;
    uint32_t np_cap = 65536u;
    if (!w->ready || t == NULL) {
        return;         /* (fix-weld: before the setup the tree is not known yet: read only after this test) */
    }
    P = t->num_parts < 256u ? t->num_parts : 256u;
    for (p = 0; p < P; p++) {
        memcpy(Dp[p], D[t->part_node[p]], sizeof Dp[p]);
    }
    /* GW5: the pair's stitch alone, timed (the parts' scratch as sk_emit_tree makes it) */
    {
        double t0 = sa1_now_ms(), dt;
        uint32_t rep;
        for (rep = 0; rep < 8u; rep++) {
            for (p = 0; p < P; p++) {
                sk_stitch_piece_ex(&t->st, &t->st_in, p, (const double(*)[12])Dp, NULL, 0u, buf, buf + 12u * t->part_np[p], NULL);
            }
        }
        dt = (sa1_now_ms() - t0) / 8.0;
        w->pair_ms += dt;
        w->pair_ms_max = dt > w->pair_ms_max ? dt : w->pair_ms_max;
    }
    /* the posed points per mode (the joint measure reads the pieces' first 1024 points) */
    for (m = 0; m < OF_MODES; m++) {
        for (p = 0; p < P; p++) {
            uint32_t v, nv = t->part_np[p] < np_cap ? t->part_np[p] : np_cap;
            sk_stitch_stats st;
            int moved;
            memset(&st, 0, sizeof st);
            moved = of_local(ctx, w, m, p, (const double(*)[12])Dp, buf, &st);
            for (v = 0; v < nv; v++) {
                of_pt(Dp[p], (moved ? buf : t->part_pts[p]) + 12u * v, w->pos[m][p] + 3u * v);
            }
            if (m == 0u) {
                w->rim_eased += st.rims_eased;
                w->rim_free += st.rims_free;
                if (st.rim_gap > w->rim_pair) {
                    w->rim_pair = st.rim_gap;
                }
                /* between this pair and the one before: the rim points as render_interp draws them */
                if (w->have_prev && t->st.rfirst != NULL && t->st.rfirst[p + 1u] > t->st.rfirst[p] && moved) {
                    uint32_t ai;
                    for (ai = 0; ai < w->nal; ai++) {
                        double Dm[12], Dt[12];
                        for (q = t->st.rfirst[p]; q < t->st.rfirst[p + 1u]; q++) {
                            uint32_t r = t->st.rlist[q], to = t->st.rim_to[r], pt = t->st.rim[r][1], c;
                            double l[3], dr[3], h[3], kp[3];
                            of_interp(w->Dprev[t->part_node[p]], D[t->part_node[p]], w->al[ai], Dm);
                            of_interp(w->Dprev[t->part_node[to]], D[t->part_node[to]], w->al[ai], Dt);
                            for (c = 0; c < 3u; c++) {
                                l[c] = (1.0 - w->al[ai]) * (double)sa1_rdf32(w->lprev[p] + 12u * pt + 4u * c) + w->al[ai] * (double)sa1_rdf32(buf + 12u * pt + 4u * c);
                            }
                            dr[0] = Dm[0] * l[0] + Dm[1] * l[1] + Dm[2] * l[2] + Dm[3];
                            dr[1] = Dm[4] * l[0] + Dm[5] * l[1] + Dm[6] * l[2] + Dm[7];
                            dr[2] = Dm[8] * l[0] + Dm[9] * l[1] + Dm[10] * l[2] + Dm[11];
                            of_pt(t->st.K[t->st.rim_k[r]], t->part_pts[p] + 12u * pt, kp);
                            h[0] = Dt[0] * kp[0] + Dt[1] * kp[1] + Dt[2] * kp[2] + Dt[3];
                            h[1] = Dt[4] * kp[0] + Dt[5] * kp[1] + Dt[6] * kp[2] + Dt[7];
                            h[2] = Dt[8] * kp[0] + Dt[9] * kp[1] + Dt[10] * kp[2] + Dt[11];
                            {
                                /* with sk_stitch_rims_frame: the held place and the own place from the frame's own drawing of each piece (exactly
                                   Dt K p and Dm p when both have anchors), the point the share s_hold(e) of the way */
                                double o2[3], e2, wgt, fix;
                                o2[0] = Dm[0] * sa1_rdf32(t->part_pts[p] + 12u * pt) + Dm[1] * sa1_rdf32(t->part_pts[p] + 12u * pt + 4u) +
                                        Dm[2] * sa1_rdf32(t->part_pts[p] + 12u * pt + 8u) + Dm[3];
                                o2[1] = Dm[4] * sa1_rdf32(t->part_pts[p] + 12u * pt) + Dm[5] * sa1_rdf32(t->part_pts[p] + 12u * pt + 4u) +
                                        Dm[6] * sa1_rdf32(t->part_pts[p] + 12u * pt + 8u) + Dm[7];
                                o2[2] = Dm[8] * sa1_rdf32(t->part_pts[p] + 12u * pt) + Dm[9] * sa1_rdf32(t->part_pts[p] + 12u * pt + 4u) +
                                        Dm[10] * sa1_rdf32(t->part_pts[p] + 12u * pt + 8u) + Dm[11];
                                e2 = of_d(h, o2);
                                wgt = e2 <= 2.5 ? 1.0 : (e2 >= 4.5 ? 0.0 : 1.0 - ((e2 - 2.5) / 2.0) * ((e2 - 2.5) / 2.0) * (3.0 - 2.0 * (e2 - 2.5) / 2.0));
                                fix = (t->st.anchor_ok != NULL && t->st.anchor_ok[p] && t->st.anchor_ok[to]) ? (1.0 - wgt) * e2 : of_d(dr, h);
                                if (fix > w->rim_mid_fix) {
                                    w->rim_mid_fix = fix;
                                }
                            }
                            if (of_d(dr, h) > w->rim_seg[w->pairs * 8u / 600u > 7u ? 7u : w->pairs * 8u / 600u]) {
                                w->rim_seg[w->pairs * 8u / 600u > 7u ? 7u : w->pairs * 8u / 600u] = of_d(dr, h);
                            }
                            if (of_d(dr, h) > w->rim_mid) {
                                w->rim_mid = of_d(dr, h);
                                if (getenv("OF_DEBUG") != NULL) {
                                    double l0[3], l1[3], o0[3], o1[3];
                                    for (c = 0; c < 3u; c++) {
                                        l0[c] = sa1_rdf32(w->lprev[p] + 12u * pt + 4u * c);
                                        l1[c] = sa1_rdf32(buf + 12u * pt + 4u * c);
                                    }
                                    of_pt(w->Dprev[t->part_node[p]], w->lprev[p] + 12u * pt, o0);
                                    of_pt(D[t->part_node[p]], buf + 12u * pt, o1);
                                    printf("  OF DEBUG pair %u node %u>%u pt %u a %.2f: err %.4f |dl| %.4f |dworld| %.4f l0 %.3f %.3f %.3f l1 %.3f %.3f %.3f\n", (unsigned)w->pairs,
                                           (unsigned)t->part_node[to], (unsigned)t->part_node[p], (unsigned)pt, w->al[ai], of_d(dr, h), of_d(l0, l1), of_d(o0, o1),
                                           l0[0], l0[1], l0[2], l1[0], l1[1], l1[2]);
                                }
                            }
                        }
                    }
                    w->mids++;
                }
                if (moved) {
                    memcpy(w->lprev[p], buf, 12u * t->part_np[p]);
                } else {
                    memcpy(w->lprev[p], t->part_pts[p], 12u * t->part_np[p]);
                }
            }
        }
    }
    /* the rims' pull and beta 1b's opening there (the rigid draw's own place against the held place) */
    for (q = 0; t->st.rfirst != NULL && q < t->st.nrims; q++) {
        uint32_t own = t->st.rim[q][0], pt = t->st.rim[q][1], to = t->st.rim_to[q];
        double kp[3], h[3], o[3];
        of_pt(t->st.K[t->st.rim_k[q]], t->part_pts[own] + 12u * pt, kp);
        h[0] = Dp[to][0] * kp[0] + Dp[to][1] * kp[1] + Dp[to][2] * kp[2] + Dp[to][3];
        h[1] = Dp[to][4] * kp[0] + Dp[to][5] * kp[1] + Dp[to][6] * kp[2] + Dp[to][7];
        h[2] = Dp[to][8] * kp[0] + Dp[to][9] * kp[1] + Dp[to][10] * kp[2] + Dp[to][11];
        of_pt(Dp[own], t->part_pts[own] + 12u * pt, o);
        if (of_d(h, o) > w->rim_pull) {
            w->rim_pull = of_d(h, o);
        }
    }
    /* JOINT: the near pairs' opening (posed distance minus rest) per mode */
    for (j = 0; j < OF_J; j++) {
        for (q = w->jfirst[j]; q < w->jfirst[j + 1u]; q++) {
            const of_np *e = &w->np[q];
            if (e->dv >= np_cap || e->sv >= np_cap) {
                continue;
            }
            for (m = 0; m < OF_MODES; m++) {
                double o = of_d(w->pos[m][e->dp] + 3u * e->dv, w->pos[m][e->sp] + 3u * e->sv) - e->rest;
                if (o > w->jopen[m][j]) {
                    w->jopen[m][j] = o;
                }
            }
        }
    }
    /* Sonic's own model on the same node matrices (D_sonic = D * inv(rest_file) * rest_sonic), rigid and with the game's welds */
    {
        const sa1_charset *cs = &ctx->chars[SA1_CHAR_SONIC];
        const sa1_object *ob = &SA1_VEC(cs->objects, sa1_object)[cs->main_object];
        for (j = 0; j < OF_J; j++) {
            for (q = w->sjfirst[j]; q < w->sjfirst[j + 1u]; q++) {
                const of_np *e = &w->snp[q];
                double Ds[2][12], inv[12], pa[3], pb[3], o0, o1;
                const sa1_model *md = &SA1_VEC(cs->models, sa1_model)[ob->nodes[e->dp].model], *ms = &SA1_VEC(cs->models, sa1_model)[ob->nodes[e->sp].model];
                uint32_t i, k, nd = e->dp, ns = e->sp, welded = 0, wsrc = 0;
                if (nd >= t->num_nodes || ns >= t->num_nodes || !of_inv(t->rest_m[nd], inv)) {
                    continue;
                }
                of_mul(D[nd], inv, Ds[0]);
                of_mul(Ds[0], w->srest[nd], Ds[0]);
                if (!of_inv(t->rest_m[ns], inv)) {
                    continue;
                }
                of_mul(D[ns], inv, Ds[1]);
                of_mul(Ds[1], w->srest[ns], Ds[1]);
                {
                    uint8_t qa[12], qb[12];
                    memcpy(qa, &md->points[3u * e->dv], 12);
                    memcpy(qb, &ms->points[3u * e->sv], 12);
                    of_pt(Ds[0], qa, pa);
                    of_pt(Ds[1], qb, pb);
                }
                o0 = of_d(pa, pb) - e->rest;
                if (o0 > w->sonic_open[0][j]) {
                    w->sonic_open[0][j] = o0;
                }
                /* the game's welds: a weld pair whose destination is this point puts it on its source */
                for (i = 0; i < cs->num_welds && !welded; i++) {
                    const sa1_weld *wd = &cs->welds[i];
                    if (wd->object != cs->main_object || wd->type < 1u || wd->type > 3u || (uint32_t)wd->dst_node != nd) {
                        continue;
                    }
                    for (k = 0; k < wd->num_pairs; k++) {
                        if (wd->pairs[2u * k + 1u] == e->dv) {
                            welded = 1;
                            wsrc = (uint32_t)wd->src_node;
                            {
                                const sa1_model *mw = &SA1_VEC(cs->models, sa1_model)[ob->nodes[wsrc].model];
                                double Dw[12], iw[12];
                                uint8_t qw[12];
                                if (of_inv(t->rest_m[wsrc], iw)) {
                                    of_mul(D[wsrc], iw, Dw);
                                    of_mul(Dw, w->srest[wsrc], Dw);
                                    memcpy(qw, &mw->points[3u * wd->pairs[2u * k]], 12);
                                    of_pt(Dw, qw, pa);
                                }
                            }
                            break;
                        }
                    }
                }
                o1 = of_d(pa, pb) - e->rest;
                if (o1 > w->sonic_open[1][j]) {
                    w->sonic_open[1][j] = o1;
                }
            }
        }
    }
    /* folds and stretch: the seam triangles of each table, against the rigid draw */
    for (m = 0; m < 2u; m++) {
        const sk_stitch *s = m == 0u ? &t->st : &w->b1b;
        uint32_t mode = m == 0u ? 0u : 3u;
        for (p = 0; p < P; p++) {
            static uint8_t moved[65536];
            static uint16_t carrier[65536];     /* fix-weld: the piece whose matrix carries the point (a follow group's: its bare source) */
            uint32_t i, g, jj = OF_J, nv = t->part_np[p] < np_cap ? t->part_np[p] : np_cap;
            int any = 0;
            memset(moved, 0, t->part_np[p]);
            for (i = 0; i < t->part_np[p] && i < 65536u; i++) {
                carrier[i] = (uint16_t)p;
            }
            for (g = 0; s->ngroups != 0u && g < s->ngroups; g++) {
                for (q = s->gfirst[g] + 1u; q < s->gfirst[g + 1u]; q++) {
                    if (s->mem[q][0] == p && s->mem[s->gfirst[g]][0] != p) {
                        moved[s->mem[q][1]] = 1u;
                        any = 1;
#if defined(SK_STITCH_HAS_FOLLOW)
                        if (s->gfollow != NULL && s->gfollow[g]) {
                            carrier[s->mem[q][1]] = s->mem[s->gfirst[g]][0];
                        }
#endif
                    }
                }
            }
            for (q = (s->rfirst != NULL ? s->rfirst[p] : 0u); s->rfirst != NULL && q < s->rfirst[p + 1u]; q++) {
                moved[s->rim[s->rlist[q]][1]] = 1u;
                any = 1;
            }
            if (!any || w->tri[p] == NULL) {
                continue;
            }
            for (g = 0; g < OF_J; g++) {
                if (k_of_joint[g][1] == t->part_node[p] || (k_of_joint[g][0] == t->part_node[p] && jj == OF_J)) {
                    jj = g;
                    if (k_of_joint[g][1] == t->part_node[p]) {
                        break;
                    }
                }
            }
            if (jj == OF_J) {
                continue;
            }
            for (i = 0; i < w->ntri[p]; i++) {
                uint32_t a = w->tri[p][3u * i], b = w->tri[p][3u * i + 1u], c = w->tri[p][3u * i + 2u], e;
                double u[3], v[3], x[3], y[3], n1[3], n2[3], l1, l2;
                const double *ta, *tb, *tc, *ra, *rb, *rc;
                if (a >= nv || b >= nv || c >= nv || !(moved[a] | moved[b] | moved[c])) {
                    continue;
                }
                ta = w->pos[mode][p] + 3u * a; tb = w->pos[mode][p] + 3u * b; tc = w->pos[mode][p] + 3u * c;
                ra = w->pos[2][p] + 3u * a; rb = w->pos[2][p] + 3u * b; rc = w->pos[2][p] + 3u * c;
                {
                    /* fix-weld: a triangle all of whose corners follow one bone (a weighted model's) turns with that bone, not with its own piece: its
                       reference is its rest place carried by that bone's matrix (C = D_bone inv(rest_bone) rest_own) */
                    static double rr[3][3];
                    uint32_t cb = carrier[a];
                    if (cb != p && carrier[b] == cb && carrier[c] == cb && cb < P) {
                        double Ci[12], C1[12], C[12];
                        uint32_t k3;
                        if (of_inv(t->st_in.rest[cb], Ci)) {
                            of_mul(Dp[cb], Ci, C1);
                            of_mul(C1, t->st_in.rest[p], C);
                            for (k3 = 0; k3 < 3u; k3++) {
                                uint32_t vv = k3 == 0u ? a : (k3 == 1u ? b : c);
                                of_pt(C, t->part_pts[p] + 12u * vv, rr[k3]);
                            }
                            ra = rr[0];
                            rb = rr[1];
                            rc = rr[2];
                        }
                    }
                }
                for (e = 0; e < 3u; e++) {
                    u[e] = tb[e] - ta[e];
                    v[e] = tc[e] - ta[e];
                    x[e] = rb[e] - ra[e];
                    y[e] = rc[e] - ra[e];
                }
                n1[0] = u[1] * v[2] - u[2] * v[1]; n1[1] = u[2] * v[0] - u[0] * v[2]; n1[2] = u[0] * v[1] - u[1] * v[0];
                n2[0] = x[1] * y[2] - x[2] * y[1]; n2[1] = x[2] * y[0] - x[0] * y[2]; n2[2] = x[0] * y[1] - x[1] * y[0];
                w->ftri[m][jj]++;
                w->ffold[m][jj] += (n1[0] * n2[0] + n1[1] * n2[1] + n1[2] * n2[2]) < 0.0;
                l1 = of_d(ta, tb);
                l1 = of_d(tb, tc) > l1 ? of_d(tb, tc) : l1;
                l1 = of_d(tc, ta) > l1 ? of_d(tc, ta) : l1;
                l2 = of_d(ra, rb);
                l2 = of_d(rb, rc) > l2 ? of_d(rb, rc) : l2;
                l2 = of_d(rc, ra) > l2 ? of_d(rc, ra) : l2;
                if (l2 > 1e-9 && l1 / l2 > w->fstretch[m][jj]) {
                    w->fstretch[m][jj] = l1 / l2;
                }
            }
        }
    }
    memcpy(w->Dprev, D, 256u * sizeof *w->Dprev);
    w->have_prev = 1;
    w->pairs++;
}

static void of_report(void)
{
    of_w *w = &g_ow;
    const sk_tree *t = w->t;
    const sk_stitch *s;
    uint32_t j;
    if (!w->ready) {
        printf("OF beta1b2: no BODY wearer measured\n");
        return;
    }
    s = &t->st;
    printf("OF beta1b2 the table: %u points met at %u joins (%u exact, %u by the game's own welds at %u of %u entries, %u near), %u rims in %u loops at %u joins, "
           "%u left (loop share %u, cap %u; the farthest %.4f), open %u points in %u loops; joints used %u (absent %u, dropped %u); built in %.2f ms; beta 1b's "
           "table %u points (%.2f ms)\n", (unsigned)s->dst_points, (unsigned)s->joins, (unsigned)s->exact_points, (unsigned)s->game_points,
           (unsigned)s->game_joints, (unsigned)s->game_entries, (unsigned)s->near_points, (unsigned)s->nrims, (unsigned)s->rim_loops, (unsigned)s->rim_joins,
           (unsigned)s->open_left, (unsigned)s->left_loop, (unsigned)s->left_bound, (double)s->open_far, (unsigned)s->open_points, (unsigned)s->open_loops,
           (unsigned)s->joints_used, (unsigned)s->joints_absent, (unsigned)s->joints_dropped, s->build_ms, (unsigned)w->b1b.dst_points, w->b1b.build_ms);
#if defined(SK_STITCH_HAS_FOLLOW)
    {
        /* fix-weld: the bare pieces (points, no triangle: a weighted model's bones) and the groups that follow them (their drawn points take the bone's
           place) */
        uint32_t p2, bare = 0;
        for (p2 = 0; p2 < t->num_parts; p2++) {
            bare += w->ntri != NULL && w->ntri[p2] == 0u && t->part_np[p2] > 0u;
        }
        printf("OF fix-weld bare pieces (points, no triangle) %u; groups whose source is one (the drawn point follows that bone, type 2 in both modes) %u, "
               "their other points %u\n", (unsigned)bare, (unsigned)s->follow_groups, (unsigned)s->follow_points);
    }
#endif
    for (j = 0; j < s->njrep; j++) {
        printf("  OF joint %u>%u: met %u, held %u, left %u\n", (unsigned)s->jrep[j][0], (unsigned)s->jrep[j][1], (unsigned)s->jrep[j][2], (unsigned)s->jrep[j][3],
               (unsigned)s->jrep[j][4]);
    }
    printf("OF beta1b2 RIM (GW2) over %u pairs: at pairs %.5f, between pairs (60-165 Hz and U, %u in-between frames a pair, %u pairs; OF's own model of render_interp "
           "without the frame's call, not what is drawn: the REAL PATH lines are) %.5f; the largest pull %.4f "
           "(beta 1b leaves it open that far), rims eased %u, let go %u (pair-points)\n", (unsigned)w->pairs, w->rim_pair, (unsigned)w->nal, (unsigned)w->mids,
           w->rim_mid, w->rim_pull, (unsigned)w->rim_eased, (unsigned)w->rim_free);
    printf("OF beta1b2 GW5 the pair's stitch (every BODY part through sk_stitch_piece_ex, rims and groups): mean %.4f ms, the largest %.4f ms\n",
           w->pairs ? w->pair_ms / (double)w->pairs : 0.0, w->pair_ms_max);
    printf("OF beta1b2 RIM between pairs with sk_stitch_rims_frame on the frame (jit-weld's CONTRACT.md 8; sk_file_frame makes this call since fix-plant): %.5f; pieces "
           "with rims anchored %u of %u\n", w->rim_mid_fix, (unsigned)w->anchored, (unsigned)w->rimmed);
    printf("OF beta1b2 RIM between pairs by eighth of the run (%u measured pairs): %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f\n", (unsigned)w->pairs, w->rim_seg[0],
           w->rim_seg[1], w->rim_seg[2], w->rim_seg[3], w->rim_seg[4], w->rim_seg[5], w->rim_seg[6], w->rim_seg[7]);
    printf("OF beta1b2 JOINT (C A.4's proxy, the largest opening a joint over the run; stitched / NO_RIMS / rigid / beta 1b's stitch; plain Sonic's own model on "
           "the same pose rigid / with the game's welds):\n");
    for (j = 0; j < OF_J; j++) {
        uint32_t n = w->jfirst[j + 1u] - w->jfirst[j], ns = w->sjfirst[j + 1u] - w->sjfirst[j];
        if (n == 0u && ns == 0u) {
            continue;
        }
        printf("  OF JOINT %-14s %2u>%-2u (%4u near pairs): %.3f / %.3f / %.3f / %.3f; Sonic (%3u): %.3f / %.3f\n", k_of_word[j], (unsigned)k_of_joint[j][0],
               (unsigned)k_of_joint[j][1], (unsigned)n, w->jopen[0][j], w->jopen[1][j], w->jopen[2][j], w->jopen[3][j], (unsigned)ns, w->sonic_open[0][j],
               w->sonic_open[1][j]);
    }
    printf("OF beta1b2 folds / stretch per joint (seam triangle-frames; the stitch | beta 1b's type 2):\n");
    for (j = 0; j < OF_J; j++) {
        if (w->ftri[0][j] == 0u && w->ftri[1][j] == 0u) {
            continue;
        }
        printf("  OF FOLDS %-14s %2u>%-2u: %6u, %.2f %%, stretch %.3f | %6u, %.2f %%, stretch %.3f\n", k_of_word[j], (unsigned)k_of_joint[j][0],
               (unsigned)k_of_joint[j][1], (unsigned)w->ftri[0][j], w->ftri[0][j] ? 100.0 * w->ffold[0][j] / w->ftri[0][j] : 0.0, w->fstretch[0][j],
               (unsigned)w->ftri[1][j], w->ftri[1][j] ? 100.0 * w->ffold[1][j] / w->ftri[1][j] : 0.0, w->fstretch[1][j]);
    }
}


/* ---- the real path (1.0.0-beta1b2): the measures in the triangle soup sa1_character_render hands the host, at every rate's in-between frames ------------
 * The skin's parts are the render's last triangles, part by part in the tree's order, each part's triangles as sk_stitch_tris decodes them (the emitter's
 * rules). MET: every met group's corners bit-equal. RIM: each rim point's corner against its held place K p carried by the transform the renderer itself
 * drew the piece it is held to with (fitted to that piece's own unchanged points in the soup). JOINT: the near pairs' opening in the soup. Wearers: the stitch
 * as a create leaves it (sk), NO_RIMS (snr), NO_STITCH (sr) */
#define OF_GAP_PAIRS 96u        /* fix-weld: drawn piece pairs measured */
#define OF_GAP_PTS 24u          /* ... point pairs a piece pair */

typedef struct of_real {
    int ready;
    /* fix-weld (v-weld 2026-11-22: "green on a body whose limbs do not bend"): pairs of DRAWN pieces whose points lie within 0.25 of each other at rest,
       the largest opening of those point pairs in the soup (posed distance minus rest) per wearer: sk, snr, sr */
    uint32_t ngap, gap_pa[OF_GAP_PAIRS], gap_pb[OF_GAP_PAIRS], gap_n[OF_GAP_PAIRS], gap_va[OF_GAP_PAIRS][OF_GAP_PTS], gap_vb[OF_GAP_PAIRS][OF_GAP_PTS];
    double gap_rest[OF_GAP_PAIRS][OF_GAP_PTS], gap_open[3][OF_GAP_PAIRS];
    /* fix-weld: a fourth wearer, STITCH_HALF (v-weld 2026-11-22: halfway, the frame's rims stayed on the lerp): its met groups and rims as wearer 0's */
    double rim_pair_h, rim_mid_h;
    uint32_t met_bad_h, met_looked_h;
    double rim_rate[2][7];              /* fix-weld: RIM between pairs per rate (60, 75, 100, 120, 144, 165 Hz, U): the stitch, halfway */
    uint32_t rate;                      /* the rate of the renders being measured */
    uint32_t follow_bad, follow_looked;
    uint32_t ntris, *tri0, **cmap;      /* the skin's triangles; per part its first; per part and point its first corner (-1: none) */
    uint8_t **fixed;                    /* per part and point: 1 when the stitch never moves it (fits the drawn transform) */
    double rim_pair, rim_mid, met_mid_dummy;
    uint32_t met_bad, met_looked, frames, frames_pair, mismatch;
    double jopen[3][OF_J];              /* sk, snr, sr */
    uint32_t rate_frames[7];
} of_real;

static of_real g_or;

static void of_real_setup(void)
{
    const of_w *w = &g_ow;
    const sk_tree *t = w->t;
    of_real *o = &g_or;
    uint32_t p, i, c, g, q;
    memset(o, 0, sizeof *o);
    if (!w->ready) {
        return;
    }
    o->tri0 = (uint32_t *)calloc(t->num_parts + 1u, sizeof *o->tri0);
    o->cmap = (uint32_t **)calloc(t->num_parts + 1u, sizeof *o->cmap);
    o->fixed = (uint8_t **)calloc(t->num_parts + 1u, sizeof *o->fixed);
    for (p = 0; p < t->num_parts; p++) {
        o->tri0[p] = o->ntris;
        o->ntris += w->ntri[p];
        o->cmap[p] = (uint32_t *)malloc(4u * (t->part_np[p] + 1u));
        o->fixed[p] = (uint8_t *)malloc(t->part_np[p] + 1u);
        memset(o->cmap[p], 0xFF, 4u * (t->part_np[p] + 1u));
        memset(o->fixed[p], 1, t->part_np[p] + 1u);
        for (i = 0; w->tri[p] != NULL && i < 3u * w->ntri[p]; i++) {
            uint32_t v = w->tri[p][i];
            if (v < t->part_np[p] && o->cmap[p][v] == 0xFFFFFFFFu) {
                o->cmap[p][v] = 3u * o->tri0[p] + i;
            }
        }
    }
    for (g = 0; g < t->st.ngroups; g++) {
        for (q = t->st.gfirst[g]; q < t->st.gfirst[g + 1u]; q++) {
            o->fixed[t->st.mem[q][0]][t->st.mem[q][1]] = 0;
        }
    }
    for (q = 0; q < t->st.nrims; q++) {
        o->fixed[t->st.rim[q][0]][t->st.rim[q][1]] = 0;
    }
    (void)c;
    /* fix-weld: the drawn piece pairs near each other at rest (each point of the smaller piece and its nearest of the other within 0.25, the closest
       OF_GAP_PTS of them; every point used by a triangle; pieces at one node and points of one group left out) */
    {
        uint32_t pa, pb;
        for (pa = 0; pa < t->num_parts && o->ngap < OF_GAP_PAIRS; pa++) {
            for (pb = pa + 1u; pb < t->num_parts && o->ngap < OF_GAP_PAIRS; pb++) {
                uint32_t a = pa, b = pb, va, k, n = 0;
                double bd[OF_GAP_PTS];
                uint32_t bva[OF_GAP_PTS], bvb[OF_GAP_PTS];
                if (w->ntri[pa] == 0u || w->ntri[pb] == 0u || t->part_node[pa] == t->part_node[pb]) {
                    continue;
                }
                if (t->part_np[b] < t->part_np[a]) {
                    a = pb;
                    b = pa;
                }
                for (va = 0; va < t->part_np[a]; va++) {
                    double xa[3], best = 0.25;
                    uint32_t vb, bestv = 0xFFFFFFFFu;
                    if (o->cmap[a][va] == 0xFFFFFFFFu) {
                        continue;
                    }
                    of_pt(t->st_in.rest[a], t->part_pts[a] + 12u * va, xa);
                    for (vb = 0; vb < t->part_np[b]; vb++) {
                        double xb[3], d;
                        if (o->cmap[b][vb] == 0xFFFFFFFFu) {
                            continue;
                        }
                        of_pt(t->st_in.rest[b], t->part_pts[b] + 12u * vb, xb);
                        d = of_d(xa, xb);
                        if (d < best) {
                            best = d;
                            bestv = vb;
                        }
                    }
                    if (bestv == 0xFFFFFFFFu) {
                        continue;
                    }
                    {
                        /* two members of one group are bit-equal by the seal: no gap to measure */
                        uint32_t qa, qb, same = 0;
                        for (qa = t->st.pfirst != NULL ? t->st.pfirst[a] : 0u; t->st.pfirst != NULL && qa < t->st.pfirst[a + 1u] && !same; qa++) {
                            uint32_t ma = t->st.pmem[qa];
                            if (t->st.mem[ma][1] != va) {
                                continue;
                            }
                            for (qb = t->st.pfirst[b]; qb < t->st.pfirst[b + 1u]; qb++) {
                                uint32_t mb = t->st.pmem[qb];
                                same |= t->st.mem[mb][1] == bestv && t->st.mgroup[mb] == t->st.mgroup[ma];
                            }
                        }
                        if (same) {
                            continue;
                        }
                    }
                    /* keep the closest OF_GAP_PTS */
                    if (n < OF_GAP_PTS) {
                        k = n++;
                    } else {
                        uint32_t far = 0, q;
                        for (q = 1; q < n; q++) {
                            far = bd[q] > bd[far] ? q : far;
                        }
                        if (!(best < bd[far])) {
                            continue;
                        }
                        k = far;
                    }
                    bd[k] = best;
                    bva[k] = va;
                    bvb[k] = bestv;
                }
                if (n == 0u) {
                    continue;
                }
                o->gap_pa[o->ngap] = a;
                o->gap_pb[o->ngap] = b;
                o->gap_n[o->ngap] = n;
                for (k = 0; k < n; k++) {
                    o->gap_va[o->ngap][k] = bva[k];
                    o->gap_vb[o->ngap][k] = bvb[k];
                    o->gap_rest[o->ngap][k] = bd[k];
                }
                o->ngap++;
            }
        }
    }
    o->ready = 1;
}

/* the affine map of local points to soup positions of piece p (least squares over up to 48 fixed points); 0: too few */
static int of_fit(const of_w *w, const sa1_render *r, uint32_t first, uint32_t p, double M[12])
{
    const sk_tree *t = w->t;
    const of_real *o = &g_or;
    double A[4][4], B[3][4];
    uint32_t v, n = 0, i, j, k, step = t->part_np[p] / 48u + 1u;
    memset(A, 0, sizeof A);
    memset(B, 0, sizeof B);
    for (v = 0; v < t->part_np[p]; v += step) {
        double q[4];
        const float *y;
        if (!o->fixed[p][v] || o->cmap[p][v] == 0xFFFFFFFFu) {
            continue;
        }
        q[0] = sa1_rdf32(t->part_pts[p] + 12u * v);
        q[1] = sa1_rdf32(t->part_pts[p] + 12u * v + 4u);
        q[2] = sa1_rdf32(t->part_pts[p] + 12u * v + 8u);
        q[3] = 1.0;
        y = r->positions + 3u * (size_t)(3u * first + o->cmap[p][v]);
        for (i = 0; i < 4u; i++) {
            for (j = 0; j < 4u; j++) {
                A[i][j] += q[i] * q[j];
            }
            for (k = 0; k < 3u; k++) {
                B[k][i] += q[i] * (double)y[k];
            }
        }
        n++;
    }
    if (n < 4u) {
        return 0;
    }
    /* solve A x = B[k] for each row k (Gauss-Jordan with partial pivots) */
    for (k = 0; k < 3u; k++) {
        double a[4][5];
        for (i = 0; i < 4u; i++) {
            for (j = 0; j < 4u; j++) {
                a[i][j] = A[i][j];
            }
            a[i][4] = B[k][i];
        }
        for (i = 0; i < 4u; i++) {
            uint32_t piv = i;
            double best = fabs(a[i][i]);
            for (j = i + 1u; j < 4u; j++) {
                if (fabs(a[j][i]) > best) {
                    best = fabs(a[j][i]);
                    piv = j;
                }
            }
            if (!(best > 1e-12)) {
                return 0;
            }
            if (piv != i) {
                for (j = 0; j < 5u; j++) {
                    double x = a[i][j];
                    a[i][j] = a[piv][j];
                    a[piv][j] = x;
                }
            }
            for (j = 0; j < 4u; j++) {
                uint32_t c;
                double f;
                if (j == i) {
                    continue;
                }
                f = a[j][i] / a[i][i];
                for (c = i; c < 5u; c++) {
                    a[j][c] -= f * a[i][c];
                }
            }
        }
        for (i = 0; i < 4u; i++) {
            M[4u * k + i] = a[i][4] / a[i][i];
        }
    }
    return 1;
}

/* (b1b2-finish) per wearer: its last pair drew the BODY (sa1_character_skin_frame), and the pair before; the real-path frames left out for that */
static int g_or_wbody[4], g_or_wbody_prev[4];
static uint32_t g_or_wskip;

/* one render of wearer `which` (0 sk, 1 snr, 2 sr, 3 the stitch halfway) at alpha `al` (pair: al == 0) */
static void of_real_frame(const sa1_render *r, uint32_t which, int pair)
{
    of_w *w = &g_ow;
    of_real *o = &g_or;
    const sk_tree *t;
    uint32_t first, j, q, g;
    uint32_t tail = 0;
    t = w->t;
    /* (b1b2-finish: jit-final's LOW 3) the HEAD file is drawn after the body's parts for a body without a head mesh (sk_file_append): the soup's tail */
    if (w->f != NULL && w->f->have_tree[SK_TREE_HEAD] && w->f->tree[SK_TREE_HEAD].num_parts != 0u && t != NULL && t->num_nodes > 22u) {
        tail = w->f->tree[SK_TREE_HEAD].triangles;
    }
    if (!o->ready || r == NULL || r->positions == NULL || r->num_triangles < o->ntris + tail) {
        return;
    }
    first = r->num_triangles - o->ntris - tail;
    /* the skin as built? the first met group's corners must be in the soup (a ball or curled pair draws other triangles) */
    if (which == 0u || which == 3u) {
        double *rp = which == 0u ? &o->rim_pair : &o->rim_pair_h, *rm = which == 0u ? &o->rim_mid : &o->rim_mid_h;
        uint32_t *ml = which == 0u ? &o->met_looked : &o->met_looked_h, *mb = which == 0u ? &o->met_bad : &o->met_bad_h;
        if (which == 0u) {
            o->frames++;
            o->frames_pair += pair;
        }
        for (g = 0; g < t->st.ngroups; g++) {
            uint32_t m0 = t->st.gfirst[g], cs0 = o->cmap[t->st.mem[m0][0]][t->st.mem[m0][1]];
            for (q = m0 + 1u; q < t->st.gfirst[g + 1u]; q++) {
                uint32_t cd = o->cmap[t->st.mem[q][0]][t->st.mem[q][1]];
                if (cs0 == 0xFFFFFFFFu || cd == 0xFFFFFFFFu || t->st.mem[q][0] == t->st.mem[m0][0]) {
                    continue;
                }
                (*ml)++;
                *mb += memcmp(r->positions + 3u * (size_t)(3u * first + cs0), r->positions + 3u * (size_t)(3u * first + cd), 12u) != 0;
            }
        }
        /* RIM: each held piece's drawn transform fitted from the soup */
        {
            static double fit[256][12];
            static uint8_t have[256];
            memset(have, 0, sizeof have);
            for (q = 0; q < t->st.nrims; q++) {
                uint32_t own = t->st.rim[q][0], pt = t->st.rim[q][1], to = t->st.rim_to[q], c = o->cmap[own][pt];
                double kp[3], h[3], d;
                const float *y;
                if (to >= 256u || c == 0xFFFFFFFFu) {
                    continue;
                }
                if (!have[to]) {
                    have[to] = of_fit(w, r, first, to, fit[to]) ? 1u : 2u;
                }
                if (have[to] != 1u) {
                    continue;
                }
                of_pt(t->st.K[t->st.rim_k[q]], t->part_pts[own] + 12u * pt, kp);
                h[0] = fit[to][0] * kp[0] + fit[to][1] * kp[1] + fit[to][2] * kp[2] + fit[to][3];
                h[1] = fit[to][4] * kp[0] + fit[to][5] * kp[1] + fit[to][6] * kp[2] + fit[to][7];
                h[2] = fit[to][8] * kp[0] + fit[to][9] * kp[1] + fit[to][10] * kp[2] + fit[to][11];
                y = r->positions + 3u * (size_t)(3u * first + c);
                d = sqrt(((double)y[0] - h[0]) * ((double)y[0] - h[0]) + ((double)y[1] - h[1]) * ((double)y[1] - h[1]) + ((double)y[2] - h[2]) * ((double)y[2] - h[2])) / 4.0;
                if (pair) {
                    *rp = d > *rp ? d : *rp;
                } else {
                    double *rr = &o->rim_rate[which == 0u ? 0 : 1][o->rate < 7u ? o->rate : 6u];
                    *rm = d > *rm ? d : *rm;
                    *rr = d > *rr ? d : *rr;
                }
            }
        }
    }
    if (which > 2u) {
        return;
    }
    /* fix-weld: the drawn piece pairs' openings in the soup */
    for (j = 0; j < o->ngap; j++) {
        uint32_t a = o->gap_pa[j], b = o->gap_pb[j];
        for (q = 0; q < o->gap_n[j]; q++) {
            const float *ya = r->positions + 3u * (size_t)(3u * first + o->cmap[a][o->gap_va[j][q]]);
            const float *yb = r->positions + 3u * (size_t)(3u * first + o->cmap[b][o->gap_vb[j][q]]);
            double d = sqrt(((double)ya[0] - yb[0]) * ((double)ya[0] - yb[0]) + ((double)ya[1] - yb[1]) * ((double)ya[1] - yb[1]) +
                            ((double)ya[2] - yb[2]) * ((double)ya[2] - yb[2])) / 4.0 - o->gap_rest[j][q];
            if (d > o->gap_open[which][j]) {
                o->gap_open[which][j] = d;
            }
        }
    }
    /* JOINT in the soup */
    for (j = 0; j < OF_J; j++) {
        for (q = w->jfirst[j]; q < w->jfirst[j + 1u]; q++) {
            const of_np *e = &w->np[q];
            uint32_t ca = o->cmap[e->dp][e->dv], cb = o->cmap[e->sp][e->sv];
            const float *a, *b;
            double d;
            if (ca == 0xFFFFFFFFu || cb == 0xFFFFFFFFu) {
                continue;
            }
            a = r->positions + 3u * (size_t)(3u * first + ca);
            b = r->positions + 3u * (size_t)(3u * first + cb);
            d = sqrt(((double)a[0] - b[0]) * ((double)a[0] - b[0]) + ((double)a[1] - b[1]) * ((double)a[1] - b[1]) + ((double)a[2] - b[2]) * ((double)a[2] - b[2])) / 4.0 -
                e->rest;
            if (d > o->jopen[which][j]) {
                o->jopen[which][j] = d;
            }
        }
    }
}

static void of_real_report(void)
{
    const of_real *o = &g_or;
    uint32_t j;
    if (!o->ready) {
        return;
    }
    printf("OF beta1b2 REAL PATH (sa1_character_render's soup, %u renders of the stitched wearer, %u of them pairs; every rate 60-165 Hz and U in turn): GW1 met "
           "groups %u member corners looked at, %u not bit-equal; GW2 RIM at pairs %.5f, between pairs %.5f; renders left out (a wearer's pair not the BODY) %u\n",
           (unsigned)o->frames, (unsigned)o->frames_pair, (unsigned)o->met_looked, (unsigned)o->met_bad, o->rim_pair, o->rim_mid, (unsigned)g_or_wskip);
    printf("  OF fix-weld the stitch halfway (STITCH_HALF), the same renders: GW1 met groups %u member corners looked at, %u not bit-equal; GW2 RIM at pairs "
           "%.5f, between pairs %.5f\n", (unsigned)o->met_looked_h, (unsigned)o->met_bad_h, o->rim_pair_h, o->rim_mid_h);
    printf("  OF fix-weld GW2 RIM between pairs by rate (60 / 75 / 100 / 120 / 144 / 165 Hz / U): the stitch %.5f %.5f %.5f %.5f %.5f %.5f %.5f; halfway %.5f %.5f "
           "%.5f %.5f %.5f %.5f %.5f\n", o->rim_rate[0][0], o->rim_rate[0][1], o->rim_rate[0][2], o->rim_rate[0][3], o->rim_rate[0][4], o->rim_rate[0][5],
           o->rim_rate[0][6], o->rim_rate[1][0], o->rim_rate[1][1], o->rim_rate[1][2], o->rim_rate[1][3], o->rim_rate[1][4], o->rim_rate[1][5], o->rim_rate[1][6]);
    if (o->met_looked == 0u && g_ow.t != NULL && g_ow.t->st.ngroups > 0u) {
        printf("  OF WARN GW1 looked at no corner: none of the %u met groups has two drawn members (their sources are bare pieces, or not drawn): GW1 says "
               "nothing of how these joints look; read the DRAWN GAPS below\n", (unsigned)g_ow.t->st.ngroups);
    }
    {
        /* fix-weld: the drawn piece pairs, the 16 that open the most with NO_STITCH (largest first) */
        uint8_t done[OF_GAP_PAIRS];
        uint32_t shown = 0;
        memset(done, 0, sizeof done);
        printf("OF fix-weld DRAWN GAPS (pairs of drawn pieces with points within 0.25 at rest, the closest %u point pairs each; the largest opening in the soup over "
               "the run: stitched / NO_RIMS / NO_STITCH; %u pairs):\n", (unsigned)OF_GAP_PTS, (unsigned)o->ngap);
        while (shown < 16u) {
            uint32_t best = 0xFFFFFFFFu;
            for (j = 0; j < o->ngap; j++) {
                if (!done[j] && (best == 0xFFFFFFFFu || o->gap_open[2][j] > o->gap_open[2][best])) {
                    best = j;
                }
            }
            if (best == 0xFFFFFFFFu) {
                break;
            }
            done[best] = 1;
            printf("  OF GAP nodes %2u~%-2u (%2u point pairs): %.3f / %.3f / %.3f\n", (unsigned)g_ow.t->part_node[o->gap_pa[best]],
                   (unsigned)g_ow.t->part_node[o->gap_pb[best]], (unsigned)o->gap_n[best], o->gap_open[0][best], o->gap_open[1][best], o->gap_open[2][best]);
            shown++;
        }
    }
    for (j = 0; j < OF_J; j++) {
        if (g_ow.jfirst[j + 1u] == g_ow.jfirst[j]) {
            continue;
        }
        printf("  OF REAL JOINT %-14s %2u>%-2u: stitched %.3f / NO_RIMS %.3f / NO_STITCH %.3f\n", k_of_word[j], (unsigned)k_of_joint[j][0], (unsigned)k_of_joint[j][1],
               o->jopen[0][j], o->jopen[1][j], o->jopen[2][j]);
    }
}

static const char *const k_role[SA1_SKIN_ROLES] = { "body", "curled", "ball", "ring", "shoes", "super body", "super ball", "head", "aura", "ring pickup", "shoes pickup",
                                                     "other" };
static const char *const k_told[3] = { "by measure", "by the data INI's items", "by file order" };

/* ---- OF, 1.0.0-beta2 (lane b2-1c-lib; build/research/plan100b2/1c/section.md 4.1 step 5): beta 1c's numbers of the folder, numbers only -------------------
 * The kept extra trees (gsa1_100_skins.md 3.12, 3.15; D-1c-5), the Super counts and whether it turns Super, the upgrade fits (R-U1 / R-U2), the aura file, the
 * quills' load check; then, in a second context loaded with SA1_LOAD_SUPER_FORMS, a scripted Super run (the transformation in a jump, a stand, a run, a jump, the
 * order back) of a General world wearing the skin beside a plain General Sonic in lockstep (the same input: the world is the same): per drawn row the skin's lowest
 * point and height against the game's Super body's; and a plain world with the upgrades' flags and the quills bit, a charged spin dash: what the frame read-out
 * says of the upgrades shown, the aura passes and the quills. No NaN; nothing written; no program file opened */
static void flags_on(sa1_character_id id)
{
    static const uint32_t fl[2] = { 0x8Du, 0x8Eu };     /* the upgrades' flags (tests/skinfile_test.c flags_on) */
    struct sa1g_world *w = sa1_character_world(g_ctx, id);
    int k;
    for (k = 0; w != NULL && k < 2; k++) {
        uint32_t a = 0x8C799920u + fl[k], word = a & ~3u, v = 0, sh = 8u * (a & 3u);
        sa1g_world_rd32(w, word, &v);
        v = (v & ~(0xFFu << sh)) | (1u << sh);
        sa1g_world_wr32(w, word, v);
    }
}

static sa1_status of_create_super(const sa1_skin_desc *skin, sa1_character_id *id)
{
    sa1_character_desc d;
    memset(&d, 0, sizeof d);
    d.struct_size = sizeof d;
    d.kind = SA1_CHAR_SONIC;
    d.flags = SA1_CREATE_WORLD | SA1_CREATE_SUPER_CAPABLE | SA1_CREATE_SUPER | SA1_CREATE_START_RINGS | (skin != NULL ? SA1_CREATE_SKIN : 0u);
    d.super_flags = SA1_SUPER_GENERAL;
    d.start_rings = 50;
    d.position[2] = 40.0f;
    d.skin = skin;
    *id = 0;
    return sa1_character_create_ex(g_ctx, &d, id);
}

static void of_1c(const char *gdi, const sa1_skin_desc *d, const sa1_skin_report *rep)
{
    static const char *const k_xt[SK_XTREES] = { "super body", "super ball", "aura", "ring", "right shoe", "left shoe", "head" };
    static const char *const k_upg[4] = { "none", "partial", "full", "auto" };
    static const char *const k_piece[4] = { "plain", "its own (hide part)", "its own (file)", "the game's" };
    const sk_file *f = sa1k_test_file_of(g_ctx, d->id);
    sa1_context *ctx1 = g_ctx, *ctx2 = NULL;
    sa1_host h;
    sa1_load_options lo;
    sa1_coords co;
    sk_parts_info pi;
    uint32_t k, nan = 0;
    if (f == NULL) {
        printf("OF beta 1c: the skin is not loaded\n");
        return;
    }
    printf("OF beta 1c: extra trees kept (window %u of %u bytes; dropped %u):", (unsigned)f->block_size, (unsigned)SK_FILE_WINDOW_SIZE, (unsigned)f->xtrees_dropped);
    for (k = 0; k < SK_XTREES; k++) {
        if (f->have_xtree[k]) {
            printf(" %s (file %u, %u parts)", k_xt[k], (unsigned)f->xtree[k].file, (unsigned)f->xtree[k].num_parts);
        }
    }
    printf("\n");
    printf("OF beta 1c Super: body %u parts, %u points, %u triangles, ball %u triangles; the disc's heads rise %.1f (Sonic) and %.1f (Super); it %s; super_glow %s\n",
           (unsigned)rep->super_parts, (unsigned)rep->super_points, (unsigned)rep->super_triangles, (unsigned)rep->super_ball_triangles, (double)rep->disc_head_rise[0],
           (double)rep->disc_head_rise[1], sk_super_capable(f) ? "turns Super" : "does not turn Super", f->have_super_glow ? "given" : "not given");
    sk_parts_get_info(f->px, &pi);
    printf("OF beta 1c upgrades: the word %s, drawn as %s; own %X, fits %X; distances ring %.3f, right shoe %.3f, left shoe %.3f; swaps that agree %u\n",
           k_upg[f->upgrades & 3u], k_upg[rep->upgrades_drawn & 3u], (unsigned)rep->upg_own, (unsigned)rep->upg_fit, (double)rep->upg_dist[0], (double)rep->upg_dist[1],
           (double)rep->upg_dist[2], (unsigned)pi.swaps_ok);
    for (k = 0; k < SK_PARTS_SWAPS; k++) {
        sk_parts_swap sw;
        if (f->px != NULL && sk_parts_test_swap(f->px, k, &sw)) {
            uint32_t c = sk_parts_choice(&sw, f->upgrades, 0u);
            printf("  swap %u: agrees %d, point %d, first %d (%u indices), hide node %d, file tree %d, fits %d (%.3f units, %.1f %%): %s\n", (unsigned)k, sw.ok, sw.point,
                   sw.first, (unsigned)sw.count, sw.hide_node, sw.file_tree, sw.fits, sw.dist, 100.0 * sw.share, c < 4u ? k_piece[c] : "?");
        }
    }
    printf("OF beta 1c aura: told %u parts, %u triangles; drawn in a pass %u parts, %u triangles (0: the shells)\n", (unsigned)rep->aura_parts, (unsigned)rep->aura_triangles,
           (unsigned)pi.aura_parts, (unsigned)pi.aura_triangles);
    printf("OF beta 1c quills: head %u points, %u behind the game's line (%.1f %%), reach %.3f against Sonic's %.3f, the load check %s\n", (unsigned)pi.quills_points,
           (unsigned)pi.quills_moved, 100.0 * (double)pi.quills_share, (double)pi.quills_reach, (double)pi.quills_reach_sonic, pi.quills_ok ? "passed" : "not passed");
    /* the second context, with the Super forms */
    sa1_host_defaults(&h);
    h.log = log_cb;
    h.log_level = SA1_LOG_WARN;
    if (sa1_init(&h, &ctx2) != SA1_OK) {
        printf("OF beta 1c: a second context could not be made\n");
        return;
    }
    g_ctx = ctx2;
    memset(&co, 0, sizeof co);
    co.struct_size = sizeof co;
    sa1_coords_preset(SA1_COORDS_PRESET_SOURCE, &co);
    sa1_set_coords(g_ctx, &co);
    memset(&lo, 0, sizeof lo);
    lo.struct_size = sizeof lo;
    lo.characters = 1u << SA1_CHAR_SONIC;
    lo.flags = SA1_LOAD_DEFAULT | SA1_LOAD_SUPER_FORMS;
    if (SA1_FAILED(sa1_load_disc(g_ctx, gdi, &lo)) || scene_flat() != 0) {
        printf("OF beta 1c: the Super forms' load: %s\n", sa1_last_error(g_ctx));
    } else {
        sa1_character_id ss = 0, sp = 0, sq = 0;
        sa1_status st = of_create_super(d, &ss);
        if (st != SA1_OK) {
            printf("OF beta 1c Super run: the skin's General world is refused: %s (%s)\n", sa1_status_string(st), sa1_last_error(g_ctx));
        } else if (of_create_super(NULL, &sp) != SA1_OK) {
            printf("OF beta 1c Super run: the plain General world: %s\n", sa1_last_error(g_ctx));
        } else {
            enum { OF_ROWS = 160 };
            static uint32_t rn[OF_ROWS];
            static double rd[OF_ROWS], rdmax[OF_ROWS], rh[OF_ROWS];
            uint32_t arch = 0, super_pairs = 0, super_tris_max = 0, pairs_super_world = 0;
            int p;
            memset(rn, 0, sizeof rn);
            memset(rd, 0, sizeof rd);
            memset(rdmax, 0, sizeof rdmax);
            memset(rh, 0, sizeof rh);
            sa1_character_skin_archive(g_ctx, ss, &arch);
            sa1_character_set_option(g_ctx, ss, SA1_COPT_SKIN_ANIM, (int32_t)(SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_GLOW_GAME));
            for (p = 0; p < 460; p++) {
                float sy = (p >= 150 && p < 300) ? 1.0f : 0.0f;
                uint32_t b = ((p >= 40 && p < 48) || (p >= 300 && p < 308)) ? SA1_BUTTON_JUMP : 0u;
                const sa1_render *rs = NULL, *rp = NULL;
                double ls, hs, lp, hp;
                sa1_state_ex xs;
                sa1_skin_frame_info fi;
                if (p == 44) {
                    sa1_character_order(g_ctx, ss, SA1_ORDER_SUPER);
                    sa1_character_order(g_ctx, sp, SA1_ORDER_SUPER);
                }
                if (p == 400) {
                    sa1_character_order(g_ctx, ss, SA1_ORDER_NORMAL);
                    sa1_character_order(g_ctx, sp, SA1_ORDER_NORMAL);
                }
                tick(ss, sy, b);
                tick(sp, sy, b);
                memset(&xs, 0, sizeof xs);
                xs.struct_size = sizeof xs;
                sa1_character_state_ex(g_ctx, ss, &xs);
                pairs_super_world += (xs.flags & SA1_STATE_SUPER) != 0u;
                memset(&fi, 0, sizeof fi);
                fi.struct_size = sizeof fi;
                if (sa1_character_skin_frame(g_ctx, ss, &fi) == SA1_OK && fi.super_pair) {
                    super_pairs++;
                    if (fi.triangles > super_tris_max) {
                        super_tris_max = fi.triangles;
                    }
                }
                sa1_character_render(g_ctx, ss, 1.0f, &rs);
                sa1_character_render(g_ctx, sp, 1.0f, &rp);
                z_range(rs, (int32_t)arch, &ls, &hs, &nan);
                z_range(rp, -1, &lp, &hp, &nan);
                if (ls < 1e29 && lp < 1e29 && hs > ls && hp > lp && xs.action >= 0 && xs.action < OF_ROWS) {
                    double dd = ls - lp;
                    rn[xs.action]++;
                    rd[xs.action] += dd;
                    if (fabs(dd) > rdmax[xs.action]) {
                        rdmax[xs.action] = fabs(dd);
                    }
                    rh[xs.action] += (hs - ls) / (hp - lp);
                }
            }
            printf("OF beta 1c Super run (460 pairs: the order in a jump, a stand, a run, a jump, the order back): %u pairs Super in the world, %u Super pairs drawn "
                   "by the skin (up to %u of its triangles a pair)\n", (unsigned)pairs_super_world, (unsigned)super_pairs, (unsigned)super_tris_max);
            for (k = 0; k < OF_ROWS; k++) {
                if (rn[k] != 0u) {
                    printf("  row %u: %u pairs; the skin's lowest point against the game's own %+.3f on average (at most %.3f); its height %.3f of the game's\n",
                           (unsigned)k, (unsigned)rn[k], rd[k] / rn[k], rdmax[k], rh[k] / rn[k]);
                }
            }
            sa1_character_destroy(g_ctx, ss);
            sa1_character_destroy(g_ctx, sp);
        }
        /* a plain world with the upgrades' flags and the quills bit: a charged spin dash, a run, a jump */
        if (create(d, &sq) == SA1_OK) {
            uint32_t up_shown = 0, up_own = 0, up_game = 0, up_plain = 0, au_passes = 0, au_parts = 0, q_found = 0, q_moved = 0;
            float q_far = 0.0f;
            int p;
            flags_on(sq);
            sa1_character_set_option(g_ctx, sq, SA1_COPT_SKIN_ANIM, (int32_t)(SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_GLOW_GAME | SA1_SKIN_ANIM_QUILLS));
            for (p = 0; p < 360; p++) {
                float sy = (p >= 150 && p < 330) ? 1.0f : 0.0f;
                uint32_t b = (p >= 30 && p < 140) ? SA1_BUTTON_ACTION : (((p >= 300 && p < 308)) ? SA1_BUTTON_JUMP : 0u);
                sa1_skin_frame_info fi;
                const sa1_render *rq = NULL;
                double l, hh;
                tick(sq, sy, b);
                memset(&fi, 0, sizeof fi);
                fi.struct_size = sizeof fi;
                if (sa1_character_skin_frame(g_ctx, sq, &fi) == SA1_OK) {
                    up_shown |= fi.upg_shown;
                    up_own |= fi.upg_own_drawn;
                    up_game |= fi.upg_game_drawn;
                    up_plain |= fi.upg_plain;
                    au_passes = fi.aura_passes > au_passes ? fi.aura_passes : au_passes;
                    au_parts = fi.aura_parts > au_parts ? fi.aura_parts : au_parts;
                    q_found += fi.quills_found != 0u;
                    q_moved = fi.quills_moved > q_moved ? fi.quills_moved : q_moved;
                    q_far = fi.quills_largest > q_far ? fi.quills_largest : q_far;
                }
                sa1_character_render(g_ctx, sq, 1.0f, &rq);
                z_range(rq, -2, &l, &hh, &nan);
            }
            printf("OF beta 1c plain world with the upgrades' flags and the quills bit (360 pairs, a charged spin dash): upgrades shown %X, as own pieces %X, as the game's "
                   "%X, plain %X; aura passes up to %u, aura parts up to %u; the head step found in %u pairs, up to %u points moved, the largest by %.3f units\n",
                   (unsigned)up_shown, (unsigned)up_own, (unsigned)up_game, (unsigned)up_plain, (unsigned)au_passes, (unsigned)au_parts, (unsigned)q_found,
                   (unsigned)q_moved, (double)q_far);
            sa1_character_destroy(g_ctx, sq);
        }
    }
    sa1_skin_release(g_ctx, d->id);
    sa1_shutdown(ctx2);
    g_ctx = ctx1;
    printf("OF beta 1c: non-finite coordinates %u\n", (unsigned)nan);
}

int main(int argc, char **argv)
{
    const char *folder = NULL, *gdi = NULL;
    sa1_host h;
    sa1_load_options lo;
    sa1_coords co;
    sa1_skin_desc d;
    sa1_skin_file_desc fd;
    sa1_skin_file files[64];
    sa1_skin_report *rep = (sa1_skin_report *)calloc(1, sizeof *rep);
    sa1_character_id sk = 0, so = 0, sr = 0, snr = 0, shf = 0;
    int body_prev = 0;
    uint32_t i, nan = 0, frames = 0, sealed_max = 0, arch;
    int a, p;
    double low_d = 0.0, low_d_run = 0.0, height_f = 0.0, height_s = 0.0, open_rigid = 0.0;
    sa1_status st;
    for (a = 1; a < argc; a++) {
        if (strcmp(argv[a], "--folder") == 0 && a + 1 < argc) {
            folder = argv[++a];
        } else {
            gdi = argv[a];
        }
    }
    if (gdi == NULL || rep == NULL) {
        printf("usage: skin_folder_check --folder DIR GDI (no default folder)\n");
        return 2;
    }
    if (folder == NULL) {
        /* (the gate's run: the tool is built and starts; it reads a skin folder only when one is named) */
        printf("OF: no --folder named: nothing read (usage: skin_folder_check --folder DIR GDI; the folder is read in place, numbers only)\n");
        printf("program files opened: 0\n");
        free(rep);
        return 0;
    }
    walk(folder, "", 0);
    qsort(g_files, g_nfiles, sizeof g_files[0], cmp_file);
    printf("OF: %u model files (.sa1mdl) under the folder, %u program files seen (never opened)\n", (unsigned)g_nfiles, (unsigned)g_program_seen);
    if (read_all(folder) != 0) {
        printf("a file could not be read\n");
        return 1;
    }
    sa1_host_defaults(&h);
    h.log = log_cb;
    h.log_level = SA1_LOG_INFO;
    if (sa1_init(&h, &g_ctx) != SA1_OK) {
        return 1;
    }
    memset(&co, 0, sizeof co);
    co.struct_size = sizeof co;
    sa1_coords_preset(SA1_COORDS_PRESET_SOURCE, &co);
    sa1_set_coords(g_ctx, &co);
    memset(&lo, 0, sizeof lo);
    lo.struct_size = sizeof lo;
    lo.characters = 1u << SA1_CHAR_SONIC;
    lo.flags = SA1_LOAD_DEFAULT;
    if (SA1_FAILED(sa1_load_disc(g_ctx, gdi, &lo)) || scene_flat() != 0) {
        printf("load: %s\n", sa1_last_error(g_ctx));
        return 1;
    }
    memset(&d, 0, sizeof d);
    memset(&fd, 0, sizeof fd);
    d.struct_size = sizeof d;
    d.id = "ofcheck";
    d.base_kind = SA1_CHAR_SONIC;
    d.glow_inflate = 0.30f;
    d.file = &fd;
    fd.struct_size = sizeof fd;
    fd.files = files;
    fd.upgrades = SA1_SKIN_UPGRADES_AUTO;
    for (i = 0; i < g_nfiles && i < SA1_SKIN_FILE_MAX_FILES; i++) {
        files[i].role = SA1_SKIN_ROLE_AUTO;
        files[i].bytes = g_files[i].bytes;
        files[i].size = g_files[i].size;
        files[i].name = g_files[i].rel;
    }
    fd.num_files = i;
    rep->struct_size = sizeof *rep;
    st = sa1_skin_check(g_ctx, &d, rep);
    printf("OF sa1_skin_check: %s, fault %u%s%s\n", sa1_status_string(st), (unsigned)rep->fault, rep->reason[0] ? ": " : "", rep->reason);
    for (i = 0; i < rep->num_files && i < SA1_SKIN_FILE_MAX_FILES; i++) {
        const sa1_skin_file_info *fi = &rep->file[i];
        printf("  file %u %s: %s (%s%s), %u bytes, SA1MDL v%u, %u nodes (depth %u, shape %08X), %u models, %u vertices, %u triangles, %u textures; hidden %u, "
               "flattened %u, vcolors %u, unit_over %u; head rise %.1f, rest height %.3f; stitch %u points at %u joins (left %u, nearest %.4f)\n",
               (unsigned)i, g_files[i].rel, fi->role < SA1_SKIN_ROLES ? k_role[fi->role] : "refused", fi->told < 3u ? k_told[fi->told] : "?",
               fi->told_agrees == 1 ? ", the items agree" : (fi->told_agrees == 0 ? ", the items disagree" : ""), (unsigned)fi->bytes, (unsigned)fi->version,
               (unsigned)fi->nodes, (unsigned)fi->depth, (unsigned)fi->shape, (unsigned)fi->models, (unsigned)fi->points, (unsigned)fi->triangles,
               (unsigned)fi->textures, (unsigned)fi->hidden, (unsigned)fi->flattened, (unsigned)fi->vcolors, (unsigned)fi->unit_over, (double)fi->head_rise,
               (double)fi->rest_height, (unsigned)fi->stitch_points, (unsigned)fi->stitch_joins, (unsigned)fi->stitch_left, (double)fi->stitch_margin);
#if defined(SA1_API_SKIN_SMOOTH)
        printf("  file %u beta1b2 stitch: %u exact, %u near, %u by the game's own welds at %u joints, %u rims at %u joins, %u open-edge points left near a joint "
               "(the farthest %.4f)\n", (unsigned)i, (unsigned)fi->stitch_exact, (unsigned)fi->stitch_near, (unsigned)fi->stitch_game,
               (unsigned)fi->stitch_game_joints, (unsigned)fi->stitch_rims, (unsigned)fi->stitch_rim_joins, (unsigned)fi->stitch_open, (double)fi->stitch_open_far);
#endif
    }
    printf("OF the skin: body %u parts, %u points, %u triangles; ball %u triangles; curled %u parts (%u triangles); super body %u parts, %u triangles, super ball %u "
           "triangles (drawn while Super: OF beta 1c below); aura %u parts, %u triangles (its passes: OF beta 1c below); head file used %u; the most drawn points in "
           "one 0.02-unit cell %u; roles drawn %X, "
           "unused %X; the disc's own head rise %.1f\n", (unsigned)rep->parts, (unsigned)rep->points, (unsigned)rep->triangles, (unsigned)rep->ball_triangles,
           (unsigned)rep->curled_parts, (unsigned)rep->curled_triangles, (unsigned)rep->super_parts, (unsigned)rep->super_triangles,
           (unsigned)rep->super_ball_triangles, (unsigned)rep->aura_parts, (unsigned)rep->aura_triangles, (unsigned)rep->head_used, (unsigned)rep->cell_points,
           (unsigned)rep->roles_drawn, (unsigned)rep->roles_unused, (double)rep->disc_head_rise[0]);
    for (i = 0; i < 16u && rep->stitch_join[i][2] != 0u; i++) {
        printf("  stitch join %u: node %u to node %u, %u points\n", (unsigned)i, (unsigned)rep->stitch_join[i][0], (unsigned)rep->stitch_join[i][1],
               (unsigned)rep->stitch_join[i][2]);
    }
#if defined(SA1_API_SKIN_SMOOTH)
    for (i = 0; i < 16u && rep->stitch_rim_join[i][2] != 0u; i++) {
        printf("  stitch held join %u: node %u to node %u, %u rim points\n", (unsigned)i, (unsigned)rep->stitch_rim_join[i][0], (unsigned)rep->stitch_rim_join[i][1],
               (unsigned)rep->stitch_rim_join[i][2]);
    }
#endif
    if (st != SA1_OK) {
        printf("files opened: %u (.sa1mdl: %u); program files refused: %u\n", (unsigned)g_opened, (unsigned)g_opened_model, (unsigned)g_program_refused);
        printf("program files opened: %u\n", (unsigned)g_program_opened);
        return 1;
    }
    st = sa1_skin_preload(g_ctx, &d, rep);
    printf("OF sa1_skin_preload: %s, slot %u, archive %u, %u picture positions, bytes held %u\n", sa1_status_string(st), (unsigned)rep->slot, (unsigned)rep->archive,
           (unsigned)rep->num_pics, (unsigned)rep->bytes_held);
    arch = rep->archive;
    if (create(&d, &sk) != SA1_OK || create(&d, &sr) != SA1_OK || create(NULL, &so) != SA1_OK || create(&d, &snr) != SA1_OK || create(&d, &shf) != SA1_OK) {
        printf("the worlds: %s\n", sa1_last_error(g_ctx));
        return 1;
    }
    sa1_character_set_option(g_ctx, sk, SA1_COPT_SKIN_ANIM, (int32_t)(SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_GLOW_GAME));
    {
        const sk_file *f0 = sa1k_test_file(sa1k_char_of(g_ctx, sk));
        if (f0 != NULL && f0->have_tree[SK_TREE_BODY]) {
            of_setup(g_ctx, f0);
            of_real_setup();
        }
    }
#if defined(SA1_SKIN_ANIM_NO_RIMS)
    sa1_character_set_option(g_ctx, snr, SA1_COPT_SKIN_ANIM, (int32_t)(SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_GLOW_GAME | SA1_SKIN_ANIM_NO_RIMS));
#endif
    sa1_character_set_option(g_ctx, sr, SA1_COPT_SKIN_ANIM, (int32_t)(SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_GLOW_GAME | SA1_SKIN_ANIM_NO_STITCH));
    sa1_character_set_option(g_ctx, shf, SA1_COPT_SKIN_ANIM, (int32_t)(SA1_SKIN_ANIM_GLOW | SA1_SKIN_ANIM_GLOW_GAME | SA1_SKIN_ANIM_STITCH_HALF));
    for (p = 0; p < 600; p++) {
        float sy = 0.0f;
        uint32_t b = 0u;
        const sa1_render *rk = NULL, *ro = NULL;
        double lk, hk, lo_, ho;
        sa1_skin_frame_info fi;
        int sub;
        if (p >= 30 && p < 110) {
            b |= SA1_BUTTON_ACTION;
        }
        if (p >= 150 && p < 450) {
            sy = p < 270 ? (float)(p - 150) / 120.0f : 1.0f;
        }
        if (p >= 300 && p < 380) {
            speed_of(sk, 5.6f);
            speed_of(sr, 5.6f);
            speed_of(so, 5.6f);
            speed_of(snr, 5.6f);
            speed_of(shf, 5.6f);
        }
        if ((p >= 470 && p < 478) || (p >= 520 && p < 528)) {
            b |= SA1_BUTTON_JUMP;
        }
        tick(sk, sy, b);
        tick(sr, sy, b);
        tick(so, sy, b);
        tick(snr, sy, b);
        tick(shf, sy, b);
        {
            static double DK[256][12];
            int body = sa1k_test_file_pose(g_ctx, sa1k_char_of(g_ctx, sk), DK, 256u) == (int32_t)SK_TREE_BODY;
            if (body) {
                of_pair(g_ctx, (const double(*)[12])DK);
            } else {
                g_ow.have_prev = 0;
            }
            /* the real path: the three wearers' soups at the pair (alpha 0 draws the pair before) and at this pair's rate's in-between frames (the rates
               60, 75, 100, 120, 144, 165 Hz and U in turn), when both pairs drew the BODY */
            if (body && body_prev && g_or.ready) {
                static const double rates[6] = { 60.0, 75.0, 100.0, 120.0, 144.0, 165.0 };
                static uint32_t lcg = 777u;
                double al[8];
                uint32_t na = 0, ri = (uint32_t)p % 7u, k, wv;
                al[na++] = 0.0;
                if (ri < 6u) {
                    double per = rates[ri] / 30.0;
                    for (k = 1; (double)k < per && na < 8u; k++) {
                        al[na++] = (double)k / per;
                    }
                } else {
                    for (k = 0; k < 3u; k++) {
                        lcg = lcg * 1664525u + 1013904223u;
                        al[na++] = 0.02 + 0.96 * (double)(lcg >> 8) / 16777216.0;
                    }
                }
                g_or.rate = ri;
                /* (b1b2-finish: jit-final's LOW 3) each wearer's own last two pairs must have drawn the BODY: a curled or ball pair draws other triangles, and a CURLED file
                   with fewer triangles than the body would be read as a slice of it */
                for (wv = 0; wv < 4u; wv++) {
                    sa1_skin_frame_info wfi;
                    memset(&wfi, 0, sizeof wfi);
                    wfi.struct_size = sizeof wfi;
                    g_or_wbody[wv] = sa1_character_skin_frame(g_ctx, wv == 0u ? sk : (wv == 1u ? snr : (wv == 2u ? sr : shf)), &wfi) == SA1_OK && wfi.parts != 0u &&
                                     !wfi.curled && !wfi.ball;
                }
                for (k = 0; k < na; k++) {
                    for (wv = 0; wv < 4u; wv++) {
                        const sa1_render *rr = NULL;
                        sa1_character_render(g_ctx, wv == 0u ? sk : (wv == 1u ? snr : (wv == 2u ? sr : shf)), (float)al[k], &rr);
                        if (g_or_wbody[wv] && g_or_wbody_prev[wv]) {
                            of_real_frame(rr, wv, k == 0u);
                        } else {
                            g_or_wskip++;
                        }
                    }
                }
                g_or.rate_frames[ri]++;
            }
            body_prev = body;
            {
                /* (b1b2-finish) each wearer's BODY pair, for the next pair's real-path frames */
                uint32_t wq;
                for (wq = 0; wq < 4u; wq++) {
                    sa1_skin_frame_info wfi;
                    memset(&wfi, 0, sizeof wfi);
                    wfi.struct_size = sizeof wfi;
                    g_or_wbody_prev[wq] = sa1_character_skin_frame(g_ctx, wq == 0u ? sk : (wq == 1u ? snr : (wq == 2u ? sr : shf)), &wfi) == SA1_OK && wfi.parts != 0u &&
                                          !wfi.curled && !wfi.ball;
                }
            }
        }
        sa1_character_render(g_ctx, sk, 1.0f, &rk);
        z_range(rk, (int32_t)arch, &lk, &hk, &nan);
        sa1_character_render(g_ctx, so, 1.0f, &ro);
        z_range(ro, -1, &lo_, &ho, &nan);
        if (lk < 1e29 && lo_ < 1e29 && hk > lk && ho > lo_) {
            double dd = fabs(lk - lo_);
            if (p < 30 && dd > low_d) {
                low_d = dd;
            }
            if (p >= 150 && p < 450 && dd > low_d_run) {
                low_d_run = dd;
            }
            if (p == 20) {
                height_f = hk - lk;
                height_s = ho - lo_;
            }
        }
        /* the rigid wearer's openings between met points (the stitch's groups at this pair's pose) */
        {
            static double D[SK_FILE_NODES_MAX][12];
            const sk_file *f = sa1k_test_file(sa1k_char_of(g_ctx, sr));
            int32_t tree = sa1k_test_file_pose(g_ctx, sa1k_char_of(g_ctx, sr), D, SK_FILE_NODES_MAX);
            if (f != NULL && tree >= 0 && f->tree[tree].st_ok) {
                const sk_tree *t = &f->tree[tree];
                uint32_t g, m;
                for (g = 0; g < t->st.ngroups; g++) {
                    double w0[3] = { 0, 0, 0 };
                    for (m = t->st.gfirst[g]; m < t->st.gfirst[g + 1u]; m++) {
                        uint32_t piece = t->st.mem[m][0], pt = t->st.mem[m][1];
                        double q[3], w[3];
                        const double *mm = D[t->part_node[piece]];
                        q[0] = (double)sa1_rdf32(t->part_pts[piece] + 12u * pt);
                        q[1] = (double)sa1_rdf32(t->part_pts[piece] + 12u * pt + 4u);
                        q[2] = (double)sa1_rdf32(t->part_pts[piece] + 12u * pt + 8u);
                        w[0] = mm[0] * q[0] + mm[1] * q[1] + mm[2] * q[2] + mm[3];
                        w[1] = mm[4] * q[0] + mm[5] * q[1] + mm[6] * q[2] + mm[7];
                        w[2] = mm[8] * q[0] + mm[9] * q[1] + mm[10] * q[2] + mm[11];
                        if (m == t->st.gfirst[g]) {
                            memcpy(w0, w, sizeof w0);
                        } else {
                            double o = sqrt((w[0] - w0[0]) * (w[0] - w0[0]) + (w[1] - w0[1]) * (w[1] - w0[1]) + (w[2] - w0[2]) * (w[2] - w0[2]));
                            if (o > open_rigid) {
                                open_rigid = o;
                            }
                        }
                    }
                }
            }
        }
        memset(&fi, 0, sizeof fi);
        fi.struct_size = sizeof fi;
        if (sa1_character_skin_frame(g_ctx, sk, &fi) == SA1_OK && fi.stitch_sealed > sealed_max) {
            sealed_max = fi.stitch_sealed;
        }
        for (sub = 1; sub < 4; sub++) {
            const sa1_render *rm = NULL;
            double l1, h1;
            sa1_character_render(g_ctx, sk, 0.25f * (float)sub, &rm);
            z_range(rm, (int32_t)arch, &l1, &h1, &nan);
            frames++;
        }
    }
    printf("OF the 600-pair run (stand, a spin dash, a run up to a sprint, two jumps), 60 Hz frames between pairs %u: its lowest point against plain Sonic's own "
           "drawn lowest point: at a stand %.3f units, in the run at most %.3f; its height at a stand %.3f against his %.3f (%+.1f %%); met points open up to %.3f "
           "units drawn rigid, the stitch seals up to %u points a pair; non-finite coordinates %u\n", (unsigned)frames, low_d, low_d_run, height_f, height_s,
           height_s > 0.0 ? 100.0 * (height_f - height_s) / height_s : 0.0, open_rigid, (unsigned)sealed_max, (unsigned)nan);
    of_report();
    of_real_report();
    of_1c(gdi, &d, rep);    /* 1.0.0-beta2 (lane b2-1c-lib) */
    sa1_character_destroy(g_ctx, sk);
    sa1_character_destroy(g_ctx, sr);
    sa1_character_destroy(g_ctx, so);
    sa1_character_destroy(g_ctx, snr);
    sa1_character_destroy(g_ctx, shf);
    sa1_skin_release(g_ctx, d.id);
    printf("files opened: %u (.sa1mdl: %u); program files refused: %u\n", (unsigned)g_opened, (unsigned)g_opened_model, (unsigned)g_program_refused);
    printf("program files opened: %u\n", (unsigned)g_program_opened);
    for (i = 0; i < g_nfiles; i++) {
        free(g_files[i].bytes);
    }
    sa1_shutdown(g_ctx);
    free(rep);
    return 0;
}
