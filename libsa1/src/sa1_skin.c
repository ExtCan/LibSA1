/*
 * sa1_skin.c - a worn skin: Metal Sonic over Sonic's world (SA1_API_SKIN, round 0.9.9f; sadc docs/research/metal099e.md 3.2, 4.3, 4.4 with its review RM.1-16).
 *
 * HOST DEVIATIONS, all in the render step and all off unless a host asks (metal099e.md 4.1): D1 the parts table and the scale, D2 running rows drawn with another row's motion, D4 the spin ball's
 * texture. No game logic: the world under him is kind 0, Sonic's decompiled code. The figure is rigid: 25 parts, each turned by the world-space change of one of Sonic's nodes against his rest:
 *
 *     R(i)   = R(W(j)) * transpose(R(W0(j))) * A(i) * G
 *     pos(0) = position of W(the torso's mesh node)
 *     pos(i) = pos(parent) + R(parent) * scale * offset(i)
 *
 * W is the world's drawn matrix of Sonic's mesh node (the only matrix a draw carries); in a flown row the joint node of a private evaluation of the flown row's own tree (RM.3: the Super tree's mesh nodes
 * rest elsewhere: the head would turn 173 degrees). W0 is always Sonic's own body at rest. G turns the figure's axes to Sonic's, A(i) lays its bone along his, from the two skeletons, at load.
 *
 * Round 0.9.9g. THE WAY BETWEEN A WALK AND A RUN (the owner: "uses Sonic's animation instead of Super Sonic's"; MEASURED sadc build/research/r099g/build/notes.md): a fade in never mixes in Sonic's row of the
 * pair, which is his speedwalk under the game's own blend: it starts from the pose he last showed, held against his root (held_r, h), and that is his walk; through the game's links (mtnmode 2) a flight goes on, up to 5 pairs;
 * the top of a walking row, faster than any held walk (anim_fast), flies. A fade out ends on the row he then is in, once the game's link is over. HOST DEVIATION D5.
 * THE GLOW: where the game draws Sonic's aura (func_8C0B4F00: its three passes, read off the capture with their colours, so its pulse is the game's), the parts again, offset along their normals at load. HOST DEVIATION D6.
 *
 * Round 1.0.0-beta1 (SA1_API_SKIN 3; sadc docs/research/gsa1_100_select.md 4.3.1, 4.3.2). MANY SKINS: the loaded skins are a list from ctx->skin (the first loaded; each state's `next`), at most
 * SA1_SKINS_MAX, known by their identity (sa1_skin_desc.id, else the model file, its root and the texture file); slot k draws from archive SA1_ARCHIVE_SKIN_FIRST + k. Every wearer points at its own
 * state. THE TRAILS: a skin with a trail colour keeps the four Light Speed charge textures of Sonic's SON_EFF (lcharge01-04) in its hue, value and saturation kept (the gold variant's method,
 * sa1_texture.c), made at its load: sa1_texture_variant_get's SA1_TEXTURE_VARIANT_SKIN_FIRST + k. HOST DEVIATION D8 of select 5; the capture marks the draws (SA1_DRAW_SKIN_TRAIL).
 * Round 1.0.0-beta1, the owner's answer 17 (Mecha Sonic "runs instead of flies ... he uses the Jog"; gsa1_100_select.md 4.2.1). A DRAWN ROW OF SONIC'S OWN TREE (his body's object: Mecha's
 * rows 12 and 13 drawn as row 11) is posed by the mesh nodes Sonic's own drawing uses (s_flown), so it is the live row's pose, part for part; between two speed loops of that tree (mtnmode 9 or 10)
 * the drawn phase runs k = (racio(drawn) / racio(world row)) x (frames(world row) / frames(drawn)) times the world row's rate (sa1k_step): the game's own step of the drawn row at the same speed.
 * THE PLANT (HOST DEVIATION D9): a skin that never leaves Sonic's own tree (every row of its tables in his body's tree, lift 0) moves along his up axis each pair so that its lowest point is Sonic's
 * own lowest point in the pose it was drawn from (his plain models' points, no weld): Mecha's shorter legs and long shoe fronts then never sink into the floor. Metal Sonic's rows are all in
 * the Super tree: neither change reaches him.
 * Round 1.0.0-beta1a (lane b1a-mecha; the owner on beta 1: "Mecha Sonic is floating. Not to mention, I think his run animation has stuttering and it animates far too fast"; sadc
 * build/research/b1a/b1a-mecha: probe2.c and its floor_frames_*.txt, jog_phase_frames_*.txt). D9 ON HIS FEET: Sonic's own lowest point stands off the floor (+0.42 at a stand, up to +1.3 in his jog, +2.1 in his run, MEASURED): in Sonic's rows on
 * his feet the lowest point is never above the floor through the drawn root (sa1k_append); SA1_SKIN_ANIM_NO_PLANT turns D9 off. 1.0.0-beta1b2 (lane jit-plant, sadc docs/research/gsa1_100_jitter.md
 * 4.1-4.3 with its Review): that is the target of the pair; the shift that moves him follows it smoothly (sk_plant_follow, sa1_skin_file.h), and between two pairs nothing pushes him (beta 1a-1b's
 * sa1k_frame put his lowest point on the line between the two pairs' at every frame: the shaking the owner saw). fix-plant (the owner's answer 45: on the floor at each step, smooth between
 * steps, never worse than plain Sonic's feet): the follower's floor style (sk_plant SK_PLANT_STYLE_FLOOR): his drawn height goes on smoothly and his lowest point stays at every pair (but
 * the 8 after an event) within 0.30 over and 0.35 under the floor rule's place (MEASURED, skin_test JS2: at pairs p95 +0.32, max +0.44; the lane's first follower left p95 0.45-0.50 and max 0.82).
 * D10 THE JOG (s_own_step): it goes on from the world's own row 11, never faster than Sonic's own fastest jog (SA1_SKIN_ANIM_PACE), its pace only going down while he slows down, back to the world's
 * row 11 when the phases meet, stepping on through a fade out. Between two pairs his parts are render_interp's, as plain Sonic's (1.0.0-beta1b2: beta 1a-1b posed the jog again at the phase between
 * them, MEASURED rougher in the parts' turns; kept behind sa1k_test_tune for the tests). Metal Sonic: nothing of it.
 */
#include "sa1_skin.h"
#include "sa1_skin_file.h"     /* round 1.0.0-beta1b: skins from files */
#include "sa1_api_world.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define SK_PI 3.14159265358979323846

typedef struct sk_part {
    int32_t parent, joint, mesh, depth;
    uint32_t model;         /* guest address, 0: none */
    double off[3];          /* from the parent, the figure's own units */
    double ag[9];           /* A(i) * G */
    double align_deg;
} sk_part;

typedef struct sk_lookup {
    uint32_t model;         /* physical */
    int32_t node;
} sk_lookup;

typedef struct sa1k_state {
    sa1_charset set;        /* archives[0]: the kept textures, by position */
    uint8_t *model;         /* the bytes first .. end of the file's image */
    uint32_t first, size, root;
    uint16_t keep[64];
    uint32_t alpha[64];
    uint32_t num_keep;
    int32_t ball_pos;       /* position of ball_texture in keep, -1: none */
    double scale, lift;
    sk_part parts[SA1K_PARTS_MAX];
    uint32_t num_parts;
    uint16_t anim[16][2], anim_walk[8][2];
    uint32_t num_anim, num_anim_walk;
    /* Sonic's body at rest (model space) */
    uint32_t body_nodes;
    double rest_r[SA1K_NODES][9];
    /* models that are always the node they are: the plain body (RM.1: one draw of row 0 in 122 has the plain head), the curled body by index - 1 (metal099e.md section 2) */
    sk_lookup statics[2u * SA1K_NODES];
    uint32_t num_statics;
    uint32_t ball_model;    /* physical; the spin ball's model, 0: none */
    /* round 0.9.9g */
    uint16_t anim_fast[8][2];
    uint32_t num_anim_fast;
    double fast_on, fast_off;
    double glow_rgb[3];
    int32_t glow;           /* the shells are built */
    uint8_t *glow_block;    /* the shells' points and the material, in one block */
    uint32_t glow_bytes;
    const uint8_t *glow_pts[SA1K_PARTS_MAX];    /* 3 shells of np points, 12 bytes each */
    const uint8_t *glow_nrm[SA1K_PARTS_MAX];    /* the part's normals, unit length */
    uint32_t glow_np[SA1K_PARTS_MAX], glow_nmat[SA1K_PARTS_MAX];
    const uint8_t *glow_mats;                   /* the same material, as many as a part asks */
    uint32_t glow_no_normals;
    /* round 1.0.0-beta1: the slot (archive SA1_ARCHIVE_SKIN_FIRST + slot), the identity, the next skin loaded, the trails */
    uint32_t slot;
    char ident[256];
    struct sa1k_state *next;
    int32_t trail;                              /* the four variants are made */
    double trail_hue;                           /* degrees, of trail_rgb */
    uint32_t trail_arc;                         /* Sonic's SON_EFF archive */
    uint32_t trail_tex[4];                      /* lcharge01-04 in it */
    uint8_t *trail_rgba[4];
    /* round 1.0.0-beta1, the owner's answer 17: the plant (the top of this file) */
    int32_t plant;                              /* every row of its tables is in Sonic's own tree, lift 0 */
    const uint8_t *part_pts[SA1K_PARTS_MAX];    /* each part's points in `model`, part_np of them */
    uint32_t part_np[SA1K_PARTS_MAX];
    int32_t body_model[SA1K_NODES];             /* the model (sa1_charset.models) each drawn node of Sonic's body holds, -1: none */
    /* round 1.0.0-beta1b (lane r1b-lib): a skin from files (NULL: a disc skin; every export below that a file skin reaches begins with it, sa1_skin_file.h); a
       released file skin's slot (its state kept, its ident empty, taken again by the next load with generation + 1) */
    struct sk_file *file;
    int32_t released;
    uint32_t generation;
    /* 1.0.0-beta2 (lane b2-1c-lib): a file skin with a kept SUPER_BODY: the base's Super body's models (the charset's, physical) by node, tagged Super in the note */
    sk_lookup sstatics[SA1K_NODES];
    uint32_t num_sstatics;
} sa1k_state;

/* round 1.0.0-beta1a: an append, for the 60 Hz frames (sa1k_frame): the buffer and its vertex count after it, whether the pair showed the drawn row on its own (w 1, no fade), its row, phase, root (SA1),
   the plant's shift and Sonic's up axis that pair (have_up: the pair had a drawn root; SA1 space) */
typedef struct sk_frame_rec {
    const sa1_meshbuf *buf;
    uint32_t nv;
    int32_t jog, row, have_up;
    double phase, root[12], shift, up[3];
    double step;            /* 1.0.0-beta1b2 (F3a): the drawn phase's step of that pair (its rate, a pair), -1: not known */
} sk_frame_rec;

struct sa1k_char {
    const sa1k_state *q;
    uint32_t anim;          /* SA1_SKIN_ANIM_* */
    /* the last emit's table */
    uint8_t have[SA1K_NODES];
    double mtx[SA1K_NODES][12];
    sa1_draw_state ds;
    int32_t have_ds;
    /* the world's tree: the live model of each node, the live rest where it is not the plain body's */
    sk_lookup live[SA1K_NODES];
    uint32_t num_live;
    uint8_t has_fix[SA1K_NODES];
    double fix[SA1K_NODES][9];
    /* the fades (4.4, RM.7) */
    sa1k_drive drive;
    float w, x, w_was;
    int32_t cur, prev;      /* the flown row, the one x fades from; -1: none */
    double phase, rate;     /* through the flown motion, 0 .. 1; per pair */
    int32_t phase_have;     /* 0 none yet, 1 the last pair was a steady one of last_row, 2 it was not */
    double last_ph;
    int32_t last_row;
    sa1_instance inst;      /* the private evaluation of a flown row */
    int32_t inst_ok;
    /* the way between a walk and a run (the top of this file) */
    int32_t fast_on, rising, hold_take, last_src_ok, link_held;
    float h;                /* the held pose against Sonic's own row of the pair, in what a flight fades from */
    double held_r[SA1K_PARTS_MAX][9], held_p0[3];       /* against the root */
    double last_src_r[SA1K_PARTS_MAX][9], last_src_p0[3];
    /* the game's aura this pair: a, r, g, b of each pass */
    float glow_cmat[3][4];
    int32_t glow_n;
    /* the last append, for the tests */
    int32_t drew;
    double out_r[SA1K_PARTS_MAX][9], out_p[SA1K_PARTS_MAX][3], fly_root[12];
    float out_live;
    int32_t out_have_flown;
    double out_flown[SA1K_PARTS_MAX][9];
    /* round 1.0.0-beta1: the world row `rate` was measured in (-1: none), the plant's last shift along the up axis */
    int32_t rate_row;
    double out_shift;
    /* round 1.0.0-beta1a (lane b1a-mecha), a skin of Sonic's own tree (q->plant): the world's row at its last steady pair (its phase, its step there, -1: none, the pairs since), the drawn phase's step,
       the floor rule's share (cw, moving to 1 in Sonic's rows on his feet), the last append's floor and target, the tests' tallies */
    int32_t wrow, wage;
    double wph, wrate, step;
    double own_spd;         /* |playerwk.spd.x| of the pair before (the pace holds in rows 12-13 while he is not slowing) */
    float cw;
    double out_floor, out_target, out_top;
    int32_t locks, starts;
    /* the last two appends (fr_n counts them), the 60 Hz evaluation's own instance, the tests' tallies of sa1k_frame */
    sk_frame_rec fr[2];
    uint32_t fr_n;
    sa1_instance finst;
    int32_t finst_ok;
    int32_t frames_posed, frames_planted;
    /* the self-check lines (the host's log, SA1_LOG_INFO): the render option last said, whether the 60 Hz frames were said */
    uint32_t said_anim;
    int32_t said, said_frames, said_age;
    /* round 1.0.0-beta1b: a file skin's wearer (sa1_skin_file.h), NULL for a disc skin */
    struct sk_fchar *fc;
    /* 1.0.0-beta1b2 (lane jit-plant; gsa1_100_jitter.md 4.2, 4.3): D9 smoothed (sa1_skin_file.h sk_plant), whether the last append drew his body, its target T;
       the 60 Hz frames' re-pose (0 none: render_interp's chords, as plain Sonic's, libsa1's: MEASURED smoother, JS1; tests: 1 the jog posed again at a monotone cubic
       phase, 2 at beta 1b's line through the two phases); its line said; the floor rule's share of the last append (a landing: it comes back at once) */
    sk_plant pl;
    int32_t pl_body_last;
    float pl_cw;
    double out_plant_t;
    int32_t tune_repose;
    int32_t said_smooth;
    double out_frame_ph;    /* the phase of the last frame posed again (the tests' JS4) */
    /* 1.0.0-beta2 (lane b2-1c-lib, plan100b2/1c D-1c-6): a file skin's pair for beta 1c's hooks (sk_view's new members): the live model at each node of the plain
       walk, the Super tree's walk (validated against the charset's Super object) and the tag of each drawn node, the pair's capture and gold, each aura pass's
       first draw. Filled for a file skin only (a disc skin's note is beta 1b2's) */
    uint32_t live_model[SA1K_NODES];
    uint8_t super_node[SA1K_NODES];
    sk_lookup slive[SA1K_NODES];
    uint32_t num_slive;
    sa1_capture *cap;
    int32_t super_gold;
    double glow_m[3][12];
    uint32_t glow_model[3];
    int32_t glow_take;
};

/* ---- small maths --------------------------------------------------------------------------------------------------------------------------------- */
static void m3_mul(const double a[9], const double b[9], double o[9])
{
    double t[9];
    int r, c;
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) {
            t[3 * r + c] = a[3 * r] * b[c] + a[3 * r + 1] * b[3 + c] + a[3 * r + 2] * b[6 + c];
        }
    }
    memcpy(o, t, sizeof t);
}

static void m3_mul_t(const double a[9], const double b[9], double o[9])     /* a * transpose(b) */
{
    double t[9];
    int r, c;
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) {
            t[3 * r + c] = a[3 * r] * b[3 * c] + a[3 * r + 1] * b[3 * c + 1] + a[3 * r + 2] * b[3 * c + 2];
        }
    }
    memcpy(o, t, sizeof t);
}

static void m3_t_mul(const double a[9], const double b[9], double o[9])     /* transpose(a) * b */
{
    double t[9];
    int r, c;
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) {
            t[3 * r + c] = a[r] * b[c] + a[3 + r] * b[3 + c] + a[6 + r] * b[6 + c];
        }
    }
    memcpy(o, t, sizeof t);
}

static void m3_ident(double o[9])
{
    memset(o, 0, 9 * sizeof(double));
    o[0] = o[4] = o[8] = 1.0;
}

/* the 3x3 of a 3x4 */
static void m3_of(const double m[12], double o[9])
{
    o[0] = m[0]; o[1] = m[1]; o[2] = m[2];
    o[3] = m[4]; o[4] = m[5]; o[5] = m[6];
    o[6] = m[8]; o[7] = m[9]; o[8] = m[10];
}

/* the rotation of a matrix that may carry a scale (RM.13: the display's squash, the scale keys of ten rows). Identity when it has none: nothing here divides by a bad matrix */
static int m3_rot(const double a[9], double q[9])
{
    if (sa1_pose_polar3(a, q)) {
        return 1;
    }
    m3_ident(q);
    return 0;
}

/* the rotation that takes the direction a to the direction b (none when they are opposite or nothing) */
static void rot_between(const double a0[3], const double b0[3], double o[9])
{
    double la = sqrt(a0[0] * a0[0] + a0[1] * a0[1] + a0[2] * a0[2]), lb = sqrt(b0[0] * b0[0] + b0[1] * b0[1] + b0[2] * b0[2]);
    double a[3], b[3], v[3], c, s, k;
    m3_ident(o);
    if (!(la > 1e-9) || !(lb > 1e-9)) {
        return;
    }
    a[0] = a0[0] / la; a[1] = a0[1] / la; a[2] = a0[2] / la;
    b[0] = b0[0] / lb; b[1] = b0[1] / lb; b[2] = b0[2] / lb;
    v[0] = a[1] * b[2] - a[2] * b[1];
    v[1] = a[2] * b[0] - a[0] * b[2];
    v[2] = a[0] * b[1] - a[1] * b[0];
    c = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    s = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (s < 1e-9) {
        return;
    }
    k = (1.0 - c) / (s * s);
    o[0] = 1.0 + k * (-v[2] * v[2] - v[1] * v[1]);
    o[1] = -v[2] + k * v[0] * v[1];
    o[2] = v[1] + k * v[0] * v[2];
    o[3] = v[2] + k * v[0] * v[1];
    o[4] = 1.0 + k * (-v[2] * v[2] - v[0] * v[0]);
    o[5] = -v[0] + k * v[1] * v[2];
    o[6] = -v[1] + k * v[0] * v[2];
    o[7] = v[0] + k * v[1] * v[2];
    o[8] = 1.0 + k * (-v[1] * v[1] - v[0] * v[0]);
}

static void q_of(const double m[9], double q[4])
{
    double tr = m[0] + m[4] + m[8], s;
    if (tr > 0.0) {
        s = sqrt(tr + 1.0) * 2.0;
        q[3] = 0.25 * s;
        q[0] = (m[7] - m[5]) / s;
        q[1] = (m[2] - m[6]) / s;
        q[2] = (m[3] - m[1]) / s;
    } else if (m[0] > m[4] && m[0] > m[8]) {
        s = sqrt(1.0 + m[0] - m[4] - m[8]) * 2.0;
        q[3] = (m[7] - m[5]) / s;
        q[0] = 0.25 * s;
        q[1] = (m[1] + m[3]) / s;
        q[2] = (m[2] + m[6]) / s;
    } else if (m[4] > m[8]) {
        s = sqrt(1.0 + m[4] - m[0] - m[8]) * 2.0;
        q[3] = (m[2] - m[6]) / s;
        q[0] = (m[1] + m[3]) / s;
        q[1] = 0.25 * s;
        q[2] = (m[5] + m[7]) / s;
    } else {
        s = sqrt(1.0 + m[8] - m[0] - m[4]) * 2.0;
        q[3] = (m[3] - m[1]) / s;
        q[0] = (m[2] + m[6]) / s;
        q[1] = (m[5] + m[7]) / s;
        q[2] = 0.25 * s;
    }
}

static void m3_of_q(const double q[4], double m[9])
{
    double x = q[0], y = q[1], z = q[2], w = q[3];
    m[0] = 1.0 - 2.0 * (y * y + z * z);
    m[1] = 2.0 * (x * y - z * w);
    m[2] = 2.0 * (x * z + y * w);
    m[3] = 2.0 * (x * y + z * w);
    m[4] = 1.0 - 2.0 * (x * x + z * z);
    m[5] = 2.0 * (y * z - x * w);
    m[6] = 2.0 * (x * z - y * w);
    m[7] = 2.0 * (y * z + x * w);
    m[8] = 1.0 - 2.0 * (x * x + y * y);
}

/* a -> b by t, the shorter way */
static void m3_slerp(const double a[9], const double b[9], double t, double o[9])
{
    double qa[4], qb[4], q[4], d, s0, s1, l;
    int i;
    if (t <= 0.0) {
        memmove(o, a, 9 * sizeof(double));
        return;
    }
    if (t >= 1.0) {
        memmove(o, b, 9 * sizeof(double));
        return;
    }
    q_of(a, qa);
    q_of(b, qb);
    d = qa[0] * qb[0] + qa[1] * qb[1] + qa[2] * qb[2] + qa[3] * qb[3];
    if (d < 0.0) {
        d = -d;
        for (i = 0; i < 4; i++) {
            qb[i] = -qb[i];
        }
    }
    if (d > 0.9995) {
        s0 = 1.0 - t;
        s1 = t;
    } else {
        double th = acos(d), st = sin(th);
        s0 = sin((1.0 - t) * th) / st;
        s1 = sin(t * th) / st;
    }
    for (i = 0; i < 4; i++) {
        q[i] = s0 * qa[i] + s1 * qb[i];
    }
    l = sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (i = 0; i < 4; i++) {
        q[i] /= l;
    }
    m3_of_q(q, o);
}

/* ---- the load -------------------------------------------------------------------------------------------------------------------------------------- */
static const uint8_t *s_read(void *user, uint32_t g, uint32_t n)
{
    const sa1k_state *q = (const sa1k_state *)user;
    uint32_t off = (g & 0x1FFFFFFFu) - q->first;
    if (off > q->size || n > q->size - off) {
        return NULL;
    }
    return q->model + off;
}

static int32_t s_keep_pos(const sa1k_state *q, uint32_t id)
{
    uint32_t i;
    for (i = 0; i < q->num_keep; i++) {
        if (q->keep[i] == id) {
            return (int32_t)i;
        }
    }
    return -1;
}

static int32_t s_resolve(void *user, uint32_t texlist, uint32_t id, int32_t *archive)
{
    const sa1k_state *q = (const sa1k_state *)user;
    (void)texlist;
    *archive = (int32_t)(SA1_ARCHIVE_SKIN_FIRST + q->slot);     /* round 1.0.0-beta1: the slot's own archive */
    return s_keep_pos(q, id);
}

/* RM.9: the skin's own archive: textures 97 and 98 have alpha */
static uint32_t s_alpha(void *user, int32_t archive, int32_t index)
{
    const sa1k_state *q = (const sa1k_state *)user;
    (void)archive;
    return index >= 0 && (uint32_t)index < q->num_keep ? q->alpha[index] : SA1_TEXALPHA_NONE;
}

/* the figure's tree, depth first, child before sibling: the table's node order (metal099e.md section 2) */
static int s_walk(sa1k_state *q, const sa1_skin_desc *d, uint32_t addr, int32_t parent, int32_t depth, uint32_t *n)
{
    while (addr != 0u) {
        const uint8_t *o = s_read(q, addr, 52u);
        uint32_t i = *n;
        sk_part *p;
        if (o == NULL || i >= d->num_parts || i >= SA1K_PARTS_MAX) {
            return 0;
        }
        p = &q->parts[i];
        p->parent = parent;
        p->depth = depth;
        p->joint = d->parts[i].joint_node;
        p->mesh = d->parts[i].mesh_node;
        p->model = sa1_rd32(o + 4);
        p->off[0] = sa1_rdf32(o + 8);
        p->off[1] = sa1_rdf32(o + 12);
        p->off[2] = sa1_rdf32(o + 16);
        (*n)++;
        if (!s_walk(q, d, sa1_rd32(o + 0x2C), (int32_t)i, depth + 1, n)) {
            return 0;
        }
        addr = sa1_rd32(o + 0x30);
        /* (the root has no sibling on the disc; a walk past the table stops above) */
    }
    return 1;
}

/* A(i) * G from the two skeletons (3.2): the figure's bone, in Sonic's axes, on Sonic's bone at rest */
static void s_align(sa1k_state *q, const sa1_skin_desc *d, const float *rest_mtx)
{
    static const double g_minus_z[9] = { 0, 0, 1, 0, 1, 0, -1, 0, 0 };
    double g[9], zero[SA1K_PARTS_MAX][3];
    uint32_t i;
    if (d->turn == SA1_SKIN_TURN_MINUS_Z) {
        memcpy(g, g_minus_z, sizeof g);
    } else {
        m3_ident(g);
    }
    for (i = 0; i < q->num_parts; i++) {
        const sk_part *p = &q->parts[i];
        int k;
        for (k = 0; k < 3; k++) {
            zero[i][k] = p->parent < 0 ? 0.0 : zero[p->parent][k] + p->off[k];
        }
    }
    for (i = 0; i < q->num_parts; i++) {
        sk_part *p = &q->parts[i];
        double a[9], bm[3], bg[3], bs[3];
        int be = d->parts[i].bone_end, se = d->parts[i].driver_bone_end;
        m3_ident(a);
        if (be >= 0 && (uint32_t)be < q->num_parts && se >= 0 && (uint32_t)se < q->body_nodes && p->joint >= 0) {
            int k;
            for (k = 0; k < 3; k++) {
                bm[k] = zero[be][k] - zero[i][k];
            }
            bg[0] = g[0] * bm[0] + g[1] * bm[1] + g[2] * bm[2];
            bg[1] = g[3] * bm[0] + g[4] * bm[1] + g[5] * bm[2];
            bg[2] = g[6] * bm[0] + g[7] * bm[1] + g[8] * bm[2];
            bs[0] = (double)rest_mtx[12u * (uint32_t)se + 3u] - (double)rest_mtx[12u * (uint32_t)p->joint + 3u];
            bs[1] = (double)rest_mtx[12u * (uint32_t)se + 7u] - (double)rest_mtx[12u * (uint32_t)p->joint + 7u];
            bs[2] = (double)rest_mtx[12u * (uint32_t)se + 11u] - (double)rest_mtx[12u * (uint32_t)p->joint + 11u];
            rot_between(bg, bs, a);
        }
        {
            double tr = a[0] + a[4] + a[8], c = 0.5 * (tr - 1.0);
            p->align_deg = acos(c > 1.0 ? 1.0 : (c < -1.0 ? -1.0 : c)) * 180.0 / SK_PI;
        }
        m3_mul(a, g, p->ag);
    }
}

/* Sonic's rest, the statics and the ball, from the charset */
static sa1_status s_from_body(sa1_context *ctx, sa1k_state *q, const sa1_charset *cs, const sa1_skin_desc *d)
{
    sa1_instance inst;
    const sa1_object *o;
    sa1_status st;
    uint32_t i;
    if (cs->main_object < 0 || (uint32_t)cs->main_object >= cs->objects.count) {
        return sa1_fail(ctx, SA1_ERR_NOT_LOADED, "SA1_CREATE_SKIN: Sonic's body is not loaded");
    }
    o = &SA1_VEC(cs->objects, sa1_object)[cs->main_object];
    if (o->num_nodes > SA1K_NODES) {
        return sa1_fail(ctx, SA1_ERR_NOT_LOADED, "SA1_CREATE_SKIN: Sonic's body has %u nodes", (unsigned)o->num_nodes);
    }
    memset(&inst, 0, sizeof inst);
    inst.kind = SA1_CHAR_SONIC;
    st = sa1_instance_alloc(ctx, cs, &inst);
    if (st != SA1_OK) {
        return st;
    }
    st = sa1_pose_evaluate(ctx, cs, &inst, cs->main_object, -1, 0.0f, SA1_POSE_MODEL_SPACE | SA1_POSE_NO_WELD);
    if (st == SA1_OK) {
        q->body_nodes = o->num_nodes;
        for (i = 0; i < o->num_nodes; i++) {
            const float *m = inst.node_mtx + 12u * i;
            double a[9];
            a[0] = m[0]; a[1] = m[1]; a[2] = m[2];
            a[3] = m[4]; a[4] = m[5]; a[5] = m[6];
            a[6] = m[8]; a[7] = m[9]; a[8] = m[10];
            m3_rot(a, q->rest_r[i]);
            if (o->nodes[i].model >= 0 && q->num_statics < 2u * SA1K_NODES) {
                q->statics[q->num_statics].model = SA1_VEC(cs->models, sa1_model)[o->nodes[i].model].addr & 0x1FFFFFFFu;
                q->statics[q->num_statics++].node = (int32_t)i;
            }
        }
        s_align(q, d, inst.node_mtx);
    }
    sa1_instance_free(ctx, &inst);
    if (st != SA1_OK) {
        return st;
    }
    /* the curled body: exactly the body plus one extra node at index 1, its own 28 models (metal099e.md section 2) */
    if (cs->num_actions > 14u && cs->actions[14].status == SA1_ACTION_OK) {
        const sa1_object *co = &SA1_VEC(cs->objects, sa1_object)[cs->actions[14].object];
        if (co->num_nodes == q->body_nodes + 1u && cs->actions[14].object != cs->main_object) {
            for (i = 1; i < co->num_nodes; i++) {
                if (co->nodes[i].model >= 0 && q->num_statics < 2u * SA1K_NODES) {
                    q->statics[q->num_statics].model = SA1_VEC(cs->models, sa1_model)[co->nodes[i].model].addr & 0x1FFFFFFFu;
                    q->statics[q->num_statics++].node = (int32_t)i - 1;
                }
            }
        }
    }
    /* the spin ball, row 32's only model */
    if (cs->num_actions > 32u && cs->actions[32].status == SA1_ACTION_OK) {
        const sa1_object *bo = &SA1_VEC(cs->objects, sa1_object)[cs->actions[32].object];
        for (i = 0; i < bo->num_nodes; i++) {
            if (bo->nodes[i].model >= 0) {
                q->ball_model = SA1_VEC(cs->models, sa1_model)[bo->nodes[i].model].addr & 0x1FFFFFFFu;
                break;
            }
        }
    }
    return SA1_OK;
}

/* The shells. Each part's points are moved along its own vertex normals once, here: a third, two thirds and all of glow_inflate (SA1 units; the figure's own units by its scale). A vertex with no normal
   moves away from the part's middle. The meshsets stay the part's. Nothing here touches the parts' own bytes */
static void wr_f32(uint8_t *p, float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    p[0] = (uint8_t)u; p[1] = (uint8_t)(u >> 8); p[2] = (uint8_t)(u >> 16); p[3] = (uint8_t)(u >> 24);
}

static sa1_status s_glow_build(sa1_context *ctx, sa1k_state *q, const sa1_skin_desc *d)
{
    enum { SHELLS = 3 };
    uint32_t i, total = 0, max_mat = 1, off;
    uint8_t *m;
    q->glow_rgb[0] = (double)d->glow_rgb[0];
    q->glow_rgb[1] = (double)d->glow_rgb[1];
    q->glow_rgb[2] = (double)d->glow_rgb[2];
    for (i = 0; i < q->num_parts; i++) {
        const uint8_t *mp;
        int32_t np;
        if (q->parts[i].model == 0u) {
            continue;
        }
        mp = s_read(q, q->parts[i].model, 0x28u);
        if (mp == NULL) {
            return sa1_fail(ctx, SA1_ERR_NOT_LOADED, "SA1_CREATE_SKIN: part %u's model is outside the file", (unsigned)i);
        }
        np = sa1_rds32(mp + 8);
        if (np < 0 || (uint32_t)np > SA1_MAX_POINTS) {
            return sa1_fail(ctx, SA1_ERR_NOT_LOADED, "SA1_CREATE_SKIN: part %u has %d points", (unsigned)i, (int)np);
        }
        q->glow_np[i] = (uint32_t)np;
        q->glow_nmat[i] = sa1_rd16(mp + 22);
        if (q->glow_nmat[i] > max_mat) {
            max_mat = q->glow_nmat[i];
        }
        total += (uint32_t)np * 12u * (SHELLS + 1u);
    }
    q->glow_bytes = total + 20u * max_mat;
    q->glow_block = (uint8_t *)sa1_mem_alloc(ctx, q->glow_bytes);
    if (q->glow_block == NULL) {
        return SA1_ERR_OUT_OF_MEMORY;
    }
    /* the aura's material as the disc's S_MOT has it (lightspeed_visuals.md 3.2): diffuse FF000000, attr 26182400: ONE / ONE, unlit, no texture */
    m = q->glow_block + total;
    for (i = 0; i < max_mat; i++) {
        memset(m + 20u * i, 0, 20u);
        m[20u * i + 3u] = 0xFFu;
        m[20u * i + 16u] = 0x00u;
        m[20u * i + 17u] = 0x24u;
        m[20u * i + 18u] = 0x18u;
        m[20u * i + 19u] = 0x26u;
    }
    q->glow_mats = m;
    off = 0;
    for (i = 0; i < q->num_parts; i++) {
        const uint8_t *mp, *pts, *nrm = NULL;
        uint8_t *out, *nout;
        double mid[3] = { 0.0, 0.0, 0.0 };
        uint32_t np = q->glow_np[i], v;
        int k;
        if (q->parts[i].model == 0u || np == 0u) {
            continue;
        }
        mp = s_read(q, q->parts[i].model, 0x28u);
        pts = s_read(q, sa1_rd32(mp), 12u * np);
        if (sa1_rd32(mp + 4) != 0u) {
            nrm = s_read(q, sa1_rd32(mp + 4), 12u * np);
        }
        if (pts == NULL) {
            return sa1_fail(ctx, SA1_ERR_NOT_LOADED, "SA1_CREATE_SKIN: part %u's points are outside the file", (unsigned)i);
        }
        out = q->glow_block + off;
        nout = out + 12u * np * SHELLS;
        off += 12u * np * (SHELLS + 1u);
        q->glow_pts[i] = out;
        q->glow_nrm[i] = nout;
        for (v = 0; v < np; v++) {
            for (k = 0; k < 3; k++) {
                mid[k] += (double)sa1_rdf32(pts + 12u * v + 4u * (uint32_t)k) / (double)np;
            }
        }
        for (v = 0; v < np; v++) {
            double pt[3], n[3], l;
            int shell;
            for (k = 0; k < 3; k++) {
                pt[k] = (double)sa1_rdf32(pts + 12u * v + 4u * (uint32_t)k);
                n[k] = nrm != NULL ? (double)sa1_rdf32(nrm + 12u * v + 4u * (uint32_t)k) : 0.0;
            }
            l = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (!(l > 1e-6)) {
                q->glow_no_normals++;
                for (k = 0; k < 3; k++) {
                    n[k] = pt[k] - mid[k];
                }
                l = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                if (!(l > 1e-6)) {
                    n[0] = 0.0; n[1] = 1.0; n[2] = 0.0;
                    l = 1.0;
                }
            }
            for (k = 0; k < 3; k++) {
                n[k] /= l;
                wr_f32(nout + 12u * v + 4u * (uint32_t)k, (float)n[k]);
            }
            for (shell = 0; shell < SHELLS; shell++) {
                double o = (double)d->glow_inflate * (double)(shell + 1) / (double)SHELLS / q->scale;
                for (k = 0; k < 3; k++) {
                    wr_f32(out + 12u * np * (uint32_t)shell + 12u * v + 4u * (uint32_t)k, (float)(pt[k] + o * n[k]));
                }
            }
        }
    }
    q->glow = 1;
    return SA1_OK;
}

/* ---- round 1.0.0-beta1: many skins, the trails ---------------------------------------------------------------------------------------------------- */
static int sk_name_is(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a, y = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
        if (x != y) {
            return 0;
        }
    }
    return *a == *b;
}

/* the identity a description names (select 4.3.1); 0: too long */
static int sk_ident(const sa1_skin_desc *d, char *out, size_t cap)
{
    int n;
    if (d->struct_size >= offsetof(sa1_skin_desc, id) + sizeof d->id && d->id != NULL && d->id[0] != '\0') {
        n = snprintf(out, cap, "id:%s", d->id);
    } else {
        n = snprintf(out, cap, "disc:%s:%08X:%s", d->model_file, (unsigned)d->model_root, d->tex_file);
    }
    return n > 0 && (size_t)n < cap;
}

static uint8_t sk_byte(double v)
{
    if (!(v > 0.0)) {
        return 0;
    }
    return v >= 255.0 ? 255 : (uint8_t)(v + 0.5);
}

/* the gold variant's texel (sa1_texture.c sa1_texture_gold_texel) with the hue a parameter: HSV value and saturation kept, alpha kept */
static void sk_hue_texel(const uint8_t in[4], uint8_t out[4], double hue)
{
    double mx = in[0], mn = in[0], h = hue / 60.0, f, q, t;
    int i;
    if (in[1] > mx) mx = in[1];
    if (in[2] > mx) mx = in[2];
    if (in[1] < mn) mn = in[1];
    if (in[2] < mn) mn = in[2];
    i = (int)h;
    if (i < 0 || i > 5) {
        i = 0;
    }
    f = h - (double)i;
    q = mx - (mx - mn) * f;
    t = mn + (mx - mn) * f;
    switch (i) {
    case 0:  out[0] = sk_byte(mx); out[1] = sk_byte(t);  out[2] = sk_byte(mn); break;
    case 1:  out[0] = sk_byte(q);  out[1] = sk_byte(mx); out[2] = sk_byte(mn); break;
    case 2:  out[0] = sk_byte(mn); out[1] = sk_byte(mx); out[2] = sk_byte(t);  break;
    case 3:  out[0] = sk_byte(mn); out[1] = sk_byte(q);  out[2] = sk_byte(mx); break;
    case 4:  out[0] = sk_byte(t);  out[1] = sk_byte(mn); out[2] = sk_byte(mx); break;
    default: out[0] = sk_byte(mx); out[1] = sk_byte(mn); out[2] = sk_byte(q);  break;
    }
    out[3] = in[3];
}

/* the hue of an RGB colour, degrees in [0, 360) */
static double sk_hue_of(const float rgb[3])
{
    double r = rgb[0], g = rgb[1], b = rgb[2], mx = r, mn = r, h;
    if (g > mx) mx = g;
    if (b > mx) mx = b;
    if (g < mn) mn = g;
    if (b < mn) mn = b;
    if (!(mx > mn)) {
        return 0.0;
    }
    if (mx == r) {
        h = 60.0 * (g - b) / (mx - mn);
    } else if (mx == g) {
        h = 60.0 * (b - r) / (mx - mn) + 120.0;
    } else {
        h = 60.0 * (r - g) / (mx - mn) + 240.0;
    }
    while (h < 0.0) {
        h += 360.0;
    }
    while (h >= 360.0) {
        h -= 360.0;
    }
    return h;
}

/* lcharge01-04 of Sonic's SON_EFF in the skin's hue (found by the archive's and the textures' names, as the gold variant). Without them: no trail (q->trail 0) */
static sa1_status sk_trail_build(sa1_context *ctx, sa1k_state *q, const sa1_skin_desc *d)
{
    static const char *const k_names[4] = { "lcharge01", "lcharge02", "lcharge03", "lcharge04" };
    const sa1_charset *cs = &ctx->chars[SA1_CHAR_SONIC];
    uint32_t a, i, k, found = 0;
    if (!(d->trail_rgb[0] > 0.0f || d->trail_rgb[1] > 0.0f || d->trail_rgb[2] > 0.0f)) {
        return SA1_OK;
    }
    q->trail_hue = sk_hue_of(d->trail_rgb);
    for (a = 0; a < cs->num_archives && !sk_name_is(cs->archives[a].name, "SON_EFF"); a++)
        ;
    if (a == cs->num_archives) {
        sa1_log(ctx, SA1_LOG_WARN, "skin %s: Sonic's SON_EFF archive is not loaded: the trails keep the game's colour", q->ident);
        return SA1_OK;
    }
    q->trail_arc = a;
    for (k = 0; k < 4u; k++) {
        const sa1_archive *ar = &cs->archives[a];
        for (i = 0; i < ar->num_textures && !sk_name_is(ar->tex[i].name, k_names[k]); i++)
            ;
        if (i < ar->num_textures && ar->tex[i].rgba != NULL && ar->tex[i].width != 0u && ar->tex[i].height != 0u) {
            size_t np = (size_t)ar->tex[i].width * ar->tex[i].height, p;
            q->trail_tex[k] = i;
            q->trail_rgba[k] = (uint8_t *)sa1_mem_alloc(ctx, 4u * np);
            if (q->trail_rgba[k] == NULL) {
                return SA1_ERR_OUT_OF_MEMORY;
            }
            for (p = 0; p < np; p++) {
                sk_hue_texel(ar->tex[i].rgba + 4u * p, q->trail_rgba[k] + 4u * p, q->trail_hue);
            }
            found++;
        } else {
            q->trail_tex[k] = 0xFFFFFFFFu;
        }
    }
    q->trail = found != 0u;
    return SA1_OK;
}

static void sk_state_free(sa1_context *ctx, sa1k_state *q)
{
    uint32_t k;
    sk_file_free(ctx, q->file);         /* round 1.0.0-beta1b */
    for (k = 0; k < 4u; k++) {
        sa1_mem_free(ctx, q->trail_rgba[k]);
    }
    sa1_mem_free(ctx, q->glow_block);
    sa1_charset_free(ctx, &q->set);
    sa1_mem_free(ctx, q->model);
    sa1_mem_free(ctx, q);
}

/* ---- round 1.0.0-beta1, the owner's answer 17: Sonic's own tree, the plant (the top of this file) ------------------------------------------------------ */
static int s_row_ok(const sa1_charset *cs, int32_t row);

/* 1: the row's object is Sonic's own body (the tree his live rows draw) */
static int s_own_tree(const sa1_charset *cs, int32_t row)
{
    return s_row_ok(cs, row) && cs->actions[row].object == cs->main_object;
}

/* whether the skin plants (every row of its tables in Sonic's own tree, lift 0); each part's points; the model of each drawn node of Sonic's body */
static void s_plant_init(sa1k_state *q, const sa1_charset *cs)
{
    uint32_t i;
    int own = q->lift == 0.0;
    for (i = 0; i < q->num_anim; i++) {
        own = own && s_own_tree(cs, (int32_t)q->anim[i][1]);
    }
    for (i = 0; i < q->num_anim_walk; i++) {
        own = own && s_own_tree(cs, (int32_t)q->anim_walk[i][1]);
    }
    for (i = 0; i < q->num_anim_fast; i++) {
        own = own && s_own_tree(cs, (int32_t)q->anim_fast[i][1]);
    }
    for (i = 0; i < SA1K_NODES; i++) {
        q->body_model[i] = -1;
    }
    if (cs->main_object >= 0 && (uint32_t)cs->main_object < cs->objects.count) {
        const sa1_object *o = &SA1_VEC(cs->objects, sa1_object)[cs->main_object];
        for (i = 0; i < o->num_nodes && i < SA1K_NODES; i++) {
            if (o->nodes[i].model >= 0 && (uint32_t)o->nodes[i].model < cs->models.count && o->nodes[i].drawn) {
                q->body_model[i] = o->nodes[i].model;
            }
        }
    }
    for (i = 0; i < q->num_parts; i++) {
        const uint8_t *mp = q->parts[i].model != 0u ? s_read(q, q->parts[i].model, 0x28u) : NULL;
        int32_t np = mp != NULL ? sa1_rds32(mp + 8) : 0;
        q->part_pts[i] = (np > 0 && (uint32_t)np <= SA1_MAX_POINTS) ? s_read(q, sa1_rd32(mp), 12u * (uint32_t)np) : NULL;
        q->part_np[i] = q->part_pts[i] != NULL ? (uint32_t)np : 0u;
    }
    q->plant = own;
}

/* the least of up . (R v + t) over Sonic's plain model `model` (the charset's points); R, t of a node's 3x4 matrix m (row major) */
static double s_model_low(const sa1_charset *cs, int32_t model, const double m[12], const double up[3], double low)
{
    const sa1_model *md = &SA1_VEC(cs->models, sa1_model)[model];
    double a0 = up[0] * m[0] + up[1] * m[4] + up[2] * m[8];
    double a1 = up[0] * m[1] + up[1] * m[5] + up[2] * m[9];
    double a2 = up[0] * m[2] + up[1] * m[6] + up[2] * m[10];
    double b = up[0] * m[3] + up[1] * m[7] + up[2] * m[11];
    uint32_t v;
    if (md->points == NULL) {
        return low;
    }
    for (v = 0; v < md->num_points; v++) {
        const float *p = md->points + 3u * v;
        double h = a0 * (double)p[0] + a1 * (double)p[1] + a2 * (double)p[2] + b;
        if (h < low) {
            low = h;
        }
    }
    return low;
}

/* ---- round 1.0.0-beta1b (lane r1b-lib): skins from files, the list's side (the skin itself: sa1_skin_file.c) --------------------------------------------- */
static void s_fly_root(const sa1k_drive *d, double lift, double m[12]);

/* the lowest released slot, NULL: none (only a file skin is ever released) */
static sa1k_state *sk_tomb(const sa1_context *ctx)
{
    sa1k_state *q, *best = NULL;
    for (q = ctx->skin; q != NULL; q = q->next) {
        if (q->released && (best == NULL || q->slot < best->slot)) {
            best = q;
        }
    }
    return best;
}

/* puts q into the list: in a released slot's place (that state freed), else at the end after last */
static void sk_link(sa1_context *ctx, sa1k_state *q, sa1k_state *last)
{
    sa1k_state *tb = sk_tomb(ctx), **pp;
    if (tb != NULL && tb->slot == q->slot) {
        for (pp = &ctx->skin; *pp != NULL && *pp != tb; pp = &(*pp)->next)
            ;
        if (*pp == tb) {
            q->next = tb->next;
            *pp = q;
            tb->next = NULL;
            sk_state_free(ctx, tb);
            return;
        }
    }
    if (last != NULL) {
        last->next = q;
    } else {
        ctx->skin = q;
    }
}

/* the loaded skin of identity `ident`, NULL: none */
static sa1k_state *sk_find(const sa1_context *ctx, const char *ident)
{
    sa1k_state *e;
    for (e = ctx->skin; e != NULL; e = e->next) {
        if (!e->released && strcmp(e->ident, ident) == 0) {
            return e;
        }
    }
    return NULL;
}

/* sa1k_load's file branch (and sa1_skin_preload's): the loaded skin of this id, else a new one in the lowest free slot */
/* 1.0.0-beta2 (lane b2-1c-lib): a file skin keeping a SUPER_BODY: the charset's Super body (sk_file.super_obj; Sonic's parent list, gsa1_100_skins.md 3.12.3) by
   node, so a draw of one of its models is its node's, tagged Super (s_lookup) */
static void s_super_statics(sa1k_state *q, const sa1_charset *cs)
{
    const sk_file *f = q->file;
    const sa1_object *o;
    uint32_t i;
    q->num_sstatics = 0;
    if (f == NULL || f->super_obj < 0 || !f->have_xtree[SK_XT_SUPER_BODY] || (uint32_t)f->super_obj >= cs->objects.count) {
        return;
    }
    o = &SA1_VEC(cs->objects, sa1_object)[f->super_obj];
    if (o->num_nodes != q->body_nodes || o->num_nodes > SA1K_NODES) {
        return;
    }
    for (i = 0; i < o->num_nodes; i++) {
        if (o->nodes[i].model >= 0 && (uint32_t)o->nodes[i].model < cs->models.count) {
            q->sstatics[q->num_sstatics].model = SA1_VEC(cs->models, sa1_model)[o->nodes[i].model].addr & 0x1FFFFFFFu;
            q->sstatics[q->num_sstatics++].node = (int32_t)i;
        }
    }
}

/* ... and each pair the world's own Super tree (0x0C909D2C, its models swapped or not), walked as RM.1 walks the body, taken only when every object of the walk
   is the charset's Super object's node of the same index (so a world without the Super forms in its memory gives nothing) */
#define S_SUPER_TREE 0x0C909D2Cu
static void s_walk_super(sa1k_char *sc, sa1_capture *c, const sa1_charset *cs)
{
    const sk_file *f = sc->q->file;
    const sa1_object *o;
    uint32_t stack[SA1K_NODES + 2u], addr = S_SUPER_TREE, sp = 0, node = 0;
    sc->num_slive = 0;
    if (f == NULL || f->super_obj < 0 || (uint32_t)f->super_obj >= cs->objects.count) {
        return;
    }
    o = &SA1_VEC(cs->objects, sa1_object)[f->super_obj];
    while (node < SA1K_NODES) {
        const uint8_t *r;
        uint32_t model, child, sib;
        if (addr == 0u) {
            if (sp == 0u) {
                break;
            }
            addr = stack[--sp];
            continue;
        }
        if (node >= o->num_nodes || (o->nodes[node].addr & 0x1FFFFFFFu) != (addr & 0x1FFFFFFFu)) {
            sc->num_slive = 0;
            return;         /* not the Super tree: nothing of it this pair */
        }
        r = sa1_capture_read(c, addr, 52u);
        if (r == NULL) {
            sc->num_slive = 0;
            return;
        }
        model = sa1_rd32(r + 4) & 0x1FFFFFFFu;
        if (model != 0u && sc->num_slive < SA1K_NODES) {
            sc->slive[sc->num_slive].model = model;
            sc->slive[sc->num_slive++].node = (int32_t)node;
        }
        child = sa1_rd32(r + 0x2C);
        sib = sa1_rd32(r + 0x30);
        node++;
        if (child != 0u) {
            if (sib != 0u && sp < SA1K_NODES) {
                stack[sp++] = sib;
            }
            addr = child;
        } else {
            addr = sib;
        }
    }
    if (node != o->num_nodes) {
        sc->num_slive = 0;
    }
}

static sa1_status sk_load_file(sa1_context *ctx, const sa1_skin_desc *d, sa1k_state **out, sa1_skin_report *rep)
{
    sa1k_state *q, *e, *last = NULL, *tb;
    sk_file *f = NULL;
    uint32_t count = 0, slot;
    sa1_status st;
    char ident[256];
    if (d->struct_size < offsetof(sa1_skin_desc, id) + sizeof d->id || d->id == NULL || d->id[0] == '\0' || strlen(d->id) > SA1_SKIN_ID_MAX ||
        !sk_ident(d, ident, sizeof ident)) {
        if (rep != NULL) {
            rep->fault = SA1_SKIN_FAULT_HOST;
        }
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "SA1_CREATE_SKIN: a skin from files needs an id of 1 to %u bytes", (unsigned)SA1_SKIN_ID_MAX);
    }
    q = sk_find(ctx, ident);
    if (q != NULL) {
        if (out != NULL) {
            *out = q;
        }
        if (rep != NULL && q->file != NULL) {
            uint32_t ss = rep->struct_size;
            memcpy(rep, &q->file->rep, ss < sizeof *rep ? ss : sizeof *rep);
            rep->struct_size = ss;
            rep->slot = q->slot;
            rep->archive = SA1_ARCHIVE_SKIN_FIRST + q->slot;
            rep->generation = q->generation;
        }
        return SA1_OK;
    }
    if (d->file->num_files == 0u) {
        if (rep != NULL) {
            rep->fault = SA1_SKIN_FAULT_HOST;
        }
        return sa1_fail(ctx, SA1_ERR_NOT_LOADED, "SA1_CREATE_SKIN: skin %s is not loaded and no files were handed", ident);
    }
    for (e = ctx->skin; e != NULL; e = e->next) {
        last = e;
        count++;
    }
    tb = sk_tomb(ctx);
    if (tb == NULL && count >= SA1_SKINS_MAX) {
        if (rep != NULL) {
            rep->fault = SA1_SKIN_FAULT_NOT_NOW;
            snprintf(rep->reason, sizeof rep->reason, "%u skins are loaded (SA1_SKINS_MAX)", (unsigned)count);
        }
        return sa1_fail(ctx, SA1_ERR_LIMIT, "SA1_CREATE_SKIN: %u skins are loaded (SA1_SKINS_MAX): %s would be one more", (unsigned)count, ident);
    }
    slot = tb != NULL ? tb->slot : count;
    st = sk_file_load(ctx, d, slot, 1, rep, &f);
    if (st != SA1_OK) {
        return st;
    }
    q = (sa1k_state *)sa1_mem_alloc(ctx, sizeof *q);
    if (q == NULL) {
        sk_file_free(ctx, f);
        return SA1_ERR_OUT_OF_MEMORY;
    }
    q->slot = slot;
    q->generation = tb != NULL ? tb->generation + 1u : 0u;
    memcpy(q->ident, ident, sizeof q->ident);
    q->file = f;
    f->generation = q->generation;
    f->rep.generation = q->generation;
    q->scale = f->scale;
    q->ball_pos = -1;
    st = s_from_body(ctx, q, &ctx->chars[SA1_CHAR_SONIC], d);     /* Sonic's rest, the statics (the body's and the curled body's models), the ball */
    if (st == SA1_OK && d->struct_size >= offsetof(sa1_skin_desc, trail_rgb) + sizeof d->trail_rgb) {
        st = sk_trail_build(ctx, q, d);
    }
    if (st == SA1_OK) {
        s_super_statics(q, &ctx->chars[SA1_CHAR_SONIC]);           /* 1.0.0-beta2: the Super body's models, for a skin with a SUPER_BODY */
    }
    if (st != SA1_OK) {
        sk_state_free(ctx, q);
        return st;
    }
    if (rep != NULL) {
        rep->generation = q->generation;
    }
    sk_link(ctx, q, last);
    if (out != NULL) {
        *out = q;
    }
    return SA1_OK;
}

/* a file skin wearer's view of this pair (sa1_skin_file.h) */
static void sk_view_of(const sa1k_char *sc, sk_view *v)
{
    memset(v, 0, sizeof *v);
    v->have = sc->have;
    v->mtx = (const double (*)[12])sc->mtx;
    v->has_fix = sc->has_fix;
    v->fix = (const double (*)[9])sc->fix;
    v->ds = &sc->ds;
    v->have_ds = sc->have_ds;
    v->drive = &sc->drive;
    v->glow_cmat = (const float (*)[4])sc->glow_cmat;
    v->glow_n = sc->glow_n;
    v->anim = sc->anim;
    v->slot = sc->q->slot;
    v->ident = sc->q->ident;
    v->up[0] = 0.0;
    v->up[1] = 1.0;
    v->up[2] = 0.0;
    if (sc->drive.have_root) {
        double ub[12];
        s_fly_root(&sc->drive, 0.0, ub);
        v->up[0] = ub[1];
        v->up[1] = ub[5];
        v->up[2] = ub[9];
        v->have_up = 1;
    }
    /* 1.0.0-beta2 (lane b2-1c-lib, D-1c-6): beta 1c's members (glow_how 0, glow_rgb NULL: beta 1b2's colours) */
    v->cap = sc->cap;
    v->live_model = sc->live_model;
    v->super_node = sc->super_node;
    v->super_torso = sc->have[10] && sc->super_node[10];
    v->super_ball = sc->fc != NULL && sc->fc->super_ball_have;
    v->super_gold = sc->super_gold;
    v->player = 0u;
    v->glow_m = (const double (*)[12])sc->glow_m;
    v->glow_model = sc->glow_model;
}

sa1_status sa1k_load(sa1_context *ctx, const sa1_skin_desc *d, sa1k_state **out)
{
    const sa1_api_ext *x = sa1_api_ext_of(ctx);
    const sa1_file_desc *fm, *ft;
    sa1k_state *q, *last = NULL, *e;
    uint8_t *overlay = NULL;
    uint32_t overlay_size = 0, first, i, n = 0, count = 0;
    sa1_status st;
    char ident[256];
    if (out != NULL) {
        *out = NULL;
    }
    if (d != NULL && d->struct_size >= offsetof(sa1_skin_desc, file) + sizeof d->file && d->file != NULL) {
        return sk_load_file(ctx, d, out, NULL);     /* round 1.0.0-beta1b: a skin from files */
    }
    if (d == NULL || d->struct_size < offsetof(sa1_skin_desc, anim_fast) || d->model_file == NULL || d->tex_file == NULL || d->parts == NULL || d->tex_keep == NULL ||
        d->num_parts == 0u || d->num_parts > SA1K_PARTS_MAX || d->num_tex_keep == 0u || d->num_tex_keep > 64u || d->num_anim > 16u || d->num_anim_walk > 8u ||
        !(d->scale > 0.0f) || d->model_end <= d->model_first) {
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "SA1_CREATE_SKIN: the skin's description is not whole");
    }
    /* round 1.0.0-beta1: the skin by its identity; a loaded one is the same skin (the one-skin refusal of 0.9.9f is gone) */
    if (d->struct_size >= offsetof(sa1_skin_desc, base_kind) + sizeof d->base_kind && d->base_kind != SA1_CHAR_SONIC) {
        return sa1_fail(ctx, SA1_ERR_UNSUPPORTED, "SA1_CREATE_SKIN: base_kind %d: a skin is worn over Sonic (kind 0) only in this version", (int)d->base_kind);
    }
    if (!sk_ident(d, ident, sizeof ident)) {
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "SA1_CREATE_SKIN: the skin's id or file names are too long");
    }
    for (e = ctx->skin; e != NULL; e = e->next) {
        if (!e->released && strcmp(e->ident, ident) == 0) {
            if (out != NULL) {
                *out = e;
            }
            return SA1_OK;
        }
        last = e;
        count++;
    }
    if (count >= SA1_SKINS_MAX && sk_tomb(ctx) == NULL) {
        return sa1_fail(ctx, SA1_ERR_LIMIT, "SA1_CREATE_SKIN: %u skins are loaded (SA1_SKINS_MAX): %s would be one more", (unsigned)count, ident);
    }
    if (!ctx->disc_loaded || x == NULL || !x->gdi[0]) {
        return sa1_fail(ctx, SA1_ERR_NOT_LOADED, "SA1_CREATE_SKIN: no disc is loaded");
    }
    if (!ctx->chars[SA1_CHAR_SONIC].loaded) {
        return sa1_fail(ctx, SA1_ERR_NOT_LOADED, "SA1_CREATE_SKIN: Sonic is not loaded");
    }
    fm = sa1_manifest_file(d->model_file);
    ft = sa1_manifest_file(d->tex_file);
    if (fm == NULL || d->model_sha1 == NULL || strcmp(fm->sha1, d->model_sha1) != 0) {
        return sa1_fail(ctx, SA1_ERR_NOT_LOADED, "SA1_CREATE_SKIN: %s: the skin names another file than the disc's (SHA-1)", d->model_file);
    }
    if (ft == NULL || d->tex_sha1 == NULL || strcmp(ft->sha1, d->tex_sha1) != 0) {
        return sa1_fail(ctx, SA1_ERR_NOT_LOADED, "SA1_CREATE_SKIN: %s: the skin names another file than the disc's (SHA-1)", d->tex_file);
    }
    q = (sa1k_state *)sa1_mem_alloc(ctx, sizeof *q);
    if (q == NULL) {
        return SA1_ERR_OUT_OF_MEMORY;
    }
    q->slot = count;
    if (sk_tomb(ctx) != NULL) {
        /* round 1.0.0-beta1b: the lowest released slot (a file skin's), generation + 1; the new state takes its place in the list */
        sa1k_state *tb = sk_tomb(ctx);
        q->slot = tb->slot;
        q->generation = tb->generation + 1u;
    }
    memcpy(q->ident, ident, sizeof q->ident);
    q->first = d->model_first & 0x1FFFFFFFu;
    q->size = d->model_end - d->model_first;
    q->root = d->model_root;
    q->scale = (double)d->scale;
    q->lift = (double)d->lift;
    q->num_keep = d->num_tex_keep;
    q->ball_pos = -1;
    for (i = 0; i < d->num_tex_keep; i++) {
        q->keep[i] = d->tex_keep[i];
        if ((int32_t)d->tex_keep[i] == d->ball_texture) {
            q->ball_pos = (int32_t)i;
        }
    }
    q->num_anim = d->num_anim;
    for (i = 0; i < d->num_anim; i++) {
        q->anim[i][0] = d->anim[i][0];
        q->anim[i][1] = d->anim[i][1];
    }
    q->num_anim_walk = d->num_anim_walk;
    for (i = 0; i < d->num_anim_walk; i++) {
        q->anim_walk[i][0] = d->anim_walk[i][0];
        q->anim_walk[i][1] = d->anim_walk[i][1];
    }
    if (d->struct_size >= offsetof(sa1_skin_desc, fast_off) + sizeof d->fast_off && d->anim_fast != NULL) {     /* (1.0.0-beta1b: the struct grew past it) */
        q->num_anim_fast = d->num_anim_fast > 8u ? 8u : d->num_anim_fast;
        for (i = 0; i < q->num_anim_fast; i++) {
            q->anim_fast[i][0] = d->anim_fast[i][0];
            q->anim_fast[i][1] = d->anim_fast[i][1];
        }
        q->fast_on = (double)d->fast_on;
        q->fast_off = (double)d->fast_off;
    }
    st = sa1_loader_skin(ctx, x->gdi, &q->set, d->model_file, &overlay, &overlay_size, d->tex_file, d->tex_keep, d->num_tex_keep);
    first = (d->model_first & 0x1FFFFFFFu) - (d->model_load & 0x1FFFFFFFu);
    if (st == SA1_OK && (overlay_size < first || overlay_size - first < q->size)) {
        st = sa1_fail(ctx, SA1_ERR_NOT_LOADED, "SA1_CREATE_SKIN: %s is %u bytes, the model ends at %u", d->model_file, (unsigned)overlay_size, (unsigned)(first + q->size));
    }
    if (st == SA1_OK) {
        q->model = (uint8_t *)sa1_mem_alloc(ctx, q->size);
        if (q->model == NULL) {
            st = SA1_ERR_OUT_OF_MEMORY;
        }
    }
    if (st == SA1_OK) {
        memcpy(q->model, overlay + first, q->size);
    }
    sa1_mem_free(ctx, overlay);
    if (st == SA1_OK) {
        if (!s_walk(q, d, d->model_root, -1, 0, &n) || n != d->num_parts) {
            st = sa1_fail(ctx, SA1_ERR_NOT_LOADED, "SA1_CREATE_SKIN: %s: the tree at 0x%08X is not the %u parts the skin names (%u)", d->model_file, (unsigned)d->model_root,
                          (unsigned)d->num_parts, (unsigned)n);
        }
        q->num_parts = n;
    }
    if (st == SA1_OK) {
        st = s_from_body(ctx, q, &ctx->chars[SA1_CHAR_SONIC], d);
    }
    if (st == SA1_OK) {
        s_plant_init(q, &ctx->chars[SA1_CHAR_SONIC]);      /* round 1.0.0-beta1 */
    }
    if (st == SA1_OK && d->struct_size >= offsetof(sa1_skin_desc, glow_inflate) + sizeof d->glow_inflate && (d->glow_rgb[0] > 0.0f || d->glow_rgb[1] > 0.0f || d->glow_rgb[2] > 0.0f)) {
        st = s_glow_build(ctx, q, d);
    }
    if (st == SA1_OK && d->struct_size >= offsetof(sa1_skin_desc, trail_rgb) + sizeof d->trail_rgb) {
        st = sk_trail_build(ctx, q, d);     /* round 1.0.0-beta1 */
    }
    if (st != SA1_OK) {
        sk_state_free(ctx, q);
        return st;
    }
    for (i = 0; i < q->num_keep; i++) {
        const sa1_texture *t = &q->set.archives[0].tex[i];
        q->alpha[i] = t->rgba != NULL ? sa1_texture_alpha_kind(t->rgba, t->width, t->height) : SA1_TEXALPHA_NONE;
    }
    sk_link(ctx, q, last);
    if (out != NULL) {
        *out = q;
    }
    return SA1_OK;
}

void sa1k_free(sa1_context *ctx)
{
    sa1k_state *q = ctx->skin;
    ctx->skin = NULL;
    while (q != NULL) {
        sa1k_state *nx = q->next;
        sk_state_free(ctx, q);
        q = nx;
    }
}

/* the state of slot k, NULL: none */
static const sa1k_state *sk_slot(const sa1_context *ctx, uint32_t k)
{
    const sa1k_state *q;
    for (q = ctx->skin; q != NULL && (q->slot != k || q->released); q = q->next)
        ;
    return q;
}

const sa1_archive *sa1k_archive(const sa1_context *ctx, uint32_t archive)
{
    const sa1k_state *q = NULL;
    if (archive == SA1_ARCHIVE_SKIN) {
        q = sk_slot(ctx, 0u);       /* "the first skin loaded", for this version only */
    } else if (archive >= SA1_ARCHIVE_SKIN_FIRST && archive <= SA1_ARCHIVE_SKIN_LAST) {
        q = sk_slot(ctx, archive - SA1_ARCHIVE_SKIN_FIRST);
    }
    if (q != NULL && q->file != NULL) {
        return sk_file_archive(q->file);    /* round 1.0.0-beta1b */
    }
    return q != NULL ? &q->set.archives[0] : NULL;
}

const uint8_t *sa1k_trail_rgba(const sa1_context *ctx, uint32_t slot, uint32_t archive, uint32_t index)
{
    const sa1k_state *q = sk_slot(ctx, slot);
    uint32_t k;
    if (q == NULL || !q->trail || archive != q->trail_arc) {
        return NULL;
    }
    for (k = 0; k < 4u; k++) {
        if (q->trail_tex[k] == index && q->trail_rgba[k] != NULL) {
            return q->trail_rgba[k];
        }
    }
    return NULL;
}

uint32_t sa1k_char_archive(const sa1k_char *sc)
{
    return SA1_ARCHIVE_SKIN_FIRST + sc->q->slot;
}

int sa1k_trail_on(const sa1k_char *sc)
{
    /* 1.0.0-beta2 (D-1c-4): no SA1_DRAW_SKIN_TRAIL while a file skin is Super (from its last captured pair: the switch needs a jump, a charge a stand, so the
       one pair's lag never meets a charge); its trail_color is its normal form's */
    return sc != NULL && sc->q->trail && (sc->anim & SA1_SKIN_ANIM_TRAIL) != 0u && !(sc->fc != NULL && sc->fc->super_last);
}

const sa1k_state *sa1k_char_state(const sa1k_char *sc)
{
    return sc != NULL ? sc->q : NULL;
}

/* 1.0.0-beta2 (lane b2-1c-lib, sa1_skin.h) */
const struct sk_file *sa1k_state_file(const sa1k_state *q)
{
    return q != NULL ? q->file : NULL;
}

sa1_status sa1_character_skin_archive(sa1_context *ctx, sa1_character_id id, uint32_t *archive)
{
    sa1k_char *sc;
    if (archive != NULL) {
        *archive = 0u;
    }
    if (ctx == NULL || archive == NULL) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    if (sa1w_character_peek(ctx, id, NULL, NULL, NULL) != SA1_OK) {
        return SA1_ERR_NOT_FOUND;
    }
    sc = sa1k_char_of(ctx, id);
    if (sc == NULL) {
        return sa1_refuse(ctx, SA1_ERR_UNSUPPORTED, SA1_LOG_DEBUG, "sa1_character_skin_archive: character %d wears no skin", (int)id);
    }
    *archive = sa1k_char_archive(sc);
    return SA1_OK;
}

/* ---- per character --------------------------------------------------------------------------------------------------------------------------------- */
sa1_status sa1k_char_new(sa1_context *ctx, const sa1k_state *q, uint32_t anim, sa1k_char **out)
{
    sa1k_char *sc;
    if (q == NULL) {
        return SA1_ERR_NOT_LOADED;
    }
    sc = (sa1k_char *)sa1_mem_alloc(ctx, sizeof *sc);
    if (sc == NULL) {
        return SA1_ERR_OUT_OF_MEMORY;
    }
    sc->q = q;
    sc->anim = anim;
    if (q->file != NULL) {
        /* round 1.0.0-beta1b: a file skin's wearer, counted for sa1_skin_release */
        sa1_status st = sk_fchar_new(ctx, q->file, &sc->fc);
        if (st != SA1_OK) {
            sa1_mem_free(ctx, sc);
            return st;
        }
        q->file->wearers++;
    }
    sc->cur = sc->prev = sc->last_row = -1;
    sc->rate_row = -1;
    sc->drive.row = -1;     /* (Character Select never steps: no row is known there) */
    sc->x = 1.0f;
    sc->wrow = -1;          /* round 1.0.0-beta1a */
    sc->wrate = -1.0;
    sc->step = -1.0;
    *out = sc;
    return SA1_OK;
}

void sa1k_char_free(sa1_context *ctx, sa1k_char *sc)
{
    if (sc != NULL) {
        if (sc->inst_ok) {
            sa1_instance_free(ctx, &sc->inst);
        }
        if (sc->finst_ok) {
            sa1_instance_free(ctx, &sc->finst);     /* round 1.0.0-beta1a */
        }
        if (sc->fc != NULL) {
            sk_fchar_free(ctx, sc->fc);             /* round 1.0.0-beta1b */
            if (sc->q->file != NULL && sc->q->file->wearers > 0u) {
                sc->q->file->wearers--;
            }
        }
        sa1_mem_free(ctx, sc);
    }
}

void sa1k_set_anim(sa1k_char *sc, uint32_t anim)
{
    sc->anim = anim;
}

/* ---- the note ------------------------------------------------------------------------------------------------------------------------------------- */
void sa1k_note_begin(sa1k_char *sc, sa1_capture *c, const sa1_charset *cs)
{
    const sa1_object *plain = NULL;
    uint32_t stack[SA1K_NODES + 2u], addr = cs->main_object_addr;
    uint32_t sp = 0, node = 0;
    memset(sc->have, 0, sizeof sc->have);
    memset(sc->has_fix, 0, sizeof sc->has_fix);
    sc->have_ds = 0;
    sc->num_live = 0;
    sc->glow_n = 0;
    if (sc->fc != NULL) {
        sk_file_note_begin(sc->fc);     /* round 1.0.0-beta1b */
        /* 1.0.0-beta2 (b2-1c-lib): beta 1c's pair */
        memset(sc->live_model, 0, sizeof sc->live_model);
        memset(sc->super_node, 0, sizeof sc->super_node);
        memset(sc->glow_model, 0, sizeof sc->glow_model);
        sc->num_slive = 0;
        sc->glow_take = 0;
        sc->cap = c;
        {
            sa1_capture_stats cst;
            memset(&cst, 0, sizeof cst);
            sa1_capture_get_stats(c, &cst);
            sc->super_gold = cst.super_gold != 0u;
        }
        if (sc->q->num_sstatics != 0u) {
            s_walk_super(sc, c, cs);
        }
    }
    if (cs->main_object >= 0 && (uint32_t)cs->main_object < cs->objects.count) {
        plain = &SA1_VEC(cs->objects, sa1_object)[cs->main_object];
    }
    /* RM.1, RM.2: the world's own tree: the head's morph copy, the worn shoes and ring, row 13's toes, today and whatever else the game swaps. Reads only */
    while (node < SA1K_NODES) {
        const uint8_t *o;
        uint32_t model, child, sib;
        if (addr == 0u) {
            if (sp == 0u) {
                break;
            }
            addr = stack[--sp];
            continue;
        }
        o = sa1_capture_read(c, addr, 52u);
        if (o == NULL) {
            break;
        }
        model = sa1_rd32(o + 4) & 0x1FFFFFFFu;
        if (model != 0u) {
            sc->live[sc->num_live].model = model;
            sc->live[sc->num_live++].node = (int32_t)node;
            if (sc->fc != NULL) {
                sc->live_model[node] = model;   /* 1.0.0-beta2: R-U1's question (the worn ring's and shoes' models at their indices) */
            }
        }
        /* RM.2: where the live object rests otherwise than the plain body (the worn feet: flags 05, angle Z -16384), the rotation between the two, for a row with no key on that node */
        if (plain != NULL && node < plain->num_nodes) {
            uint32_t fl = sa1_rd32(o);
            int32_t ang[3];
            const sa1_node *nd = &plain->nodes[node];
            ang[0] = (int32_t)sa1_rd32(o + 20);
            ang[1] = (int32_t)sa1_rd32(o + 24);
            ang[2] = (int32_t)sa1_rd32(o + 28);
            if ((fl & (SA1_EVAL_UNIT_ANG | SA1_EVAL_ZXY_ANG)) != (nd->flags & (SA1_EVAL_UNIT_ANG | SA1_EVAL_ZXY_ANG)) ||
                (!(fl & SA1_EVAL_UNIT_ANG) && (ang[0] != nd->ang[0] || ang[1] != nd->ang[1] || ang[2] != nd->ang[2]))) {
                double live[9], pl[9], lt[9];
                sa1_pose_rest_rotation(fl, ang, live);
                sa1_pose_rest_rotation(nd->flags, nd->ang, pl);
                /* W' = W * transpose(live) * plain */
                lt[0] = live[0]; lt[1] = live[3]; lt[2] = live[6];
                lt[3] = live[1]; lt[4] = live[4]; lt[5] = live[7];
                lt[6] = live[2]; lt[7] = live[5]; lt[8] = live[8];
                m3_mul(lt, pl, sc->fix[node]);
                sc->has_fix[node] = 1;
            }
        }
        child = sa1_rd32(o + 0x2C);
        sib = sa1_rd32(o + 0x30);
        node++;
        if (child != 0u) {
            if (sib != 0u && sp < SA1K_NODES) {
                stack[sp++] = sib;
            }
            addr = child;
        } else {
            addr = sib;
        }
    }
}

/* 1.0.0-beta2: *super 1 when the model is one of the world's Super tree (its walk this pair, or the charset's Super body: a file skin with a SUPER_BODY only) */
static int32_t s_lookup(const sa1k_char *sc, uint32_t model, int *super)
{
    uint32_t i, m = model & 0x1FFFFFFFu;
    *super = 0;
    for (i = 0; i < sc->num_live; i++) {
        if (sc->live[i].model == m) {
            return sc->live[i].node;
        }
    }
    for (i = 0; i < sc->q->num_statics; i++) {
        if (sc->q->statics[i].model == m) {
            return sc->q->statics[i].node;
        }
    }
    for (i = 0; i < sc->num_slive; i++) {
        if (sc->slive[i].model == m) {
            *super = 1;
            return sc->slive[i].node;
        }
    }
    for (i = 0; i < sc->q->num_sstatics; i++) {
        if (sc->q->sstatics[i].model == m) {
            *super = 1;
            return sc->q->sstatics[i].node;
        }
    }
    return -1;
}

void sa1k_note_glow(sa1k_char *sc, const sa1_draw_state *ds)
{
    /* three passes of 20 models each: a new pass by its colour */
    if (sc->glow_n > 0 && memcmp(sc->glow_cmat[sc->glow_n - 1], ds->cmat, sizeof ds->cmat) == 0) {
        return;
    }
    if (sc->glow_n < 3) {
        memcpy(sc->glow_cmat[sc->glow_n++], ds->cmat, sizeof ds->cmat);
        sc->glow_take = 1;      /* 1.0.0-beta2: the pass's first draw's matrix, at its sa1k_note_draw (a file skin's) */
    }
}

int sa1k_note_ball(const sa1k_char *sc, uint32_t model)
{
    if (sc->q->file != NULL) {
        int base = sk_file_note_ball(sc->q->file, model, sc->q->ball_model);     /* round 1.0.0-beta1b */
        if (base && sc->fc != NULL) {
            sc->fc->base_ball = 1;      /* (b1b2-finish) the base's own ball, for a skin without its own (sk_fchar.base_ball) */
        }
        return base;
    }
    return sc->q->ball_model != 0u && (model & 0x1FFFFFFFu) == sc->q->ball_model;
}

void sa1k_note_draw(sa1k_char *sc, uint32_t model, const double m[12], const sa1_draw_state *ds)
{
    int32_t node;
    int super = 0;
    if (sc->fc != NULL && sc->glow_take) {
        /* 1.0.0-beta2 (b2-1c-lib): an aura pass's first draw (sa1k_note_glow just counted the pass), for D16's E_p */
        if (sc->glow_n > 0 && sc->glow_n <= 3) {
            memcpy(sc->glow_m[sc->glow_n - 1], m, sizeof sc->glow_m[0]);
            sc->glow_model[sc->glow_n - 1] = model & 0x1FFFFFFFu;
        }
        sc->glow_take = 0;
    }
    if (sc->fc != NULL && sk_file_note_draw(sc->q->file, sc->fc, model, sc->q->ball_model, m, ds)) {
        return;             /* round 1.0.0-beta1b: the world's ball, for a file skin's BALL */
    }
    if (ds->material < 0 && ds->cmat[0] < 0.0f) {
        return;             /* a fading copy: no pose of his */
    }
    node = s_lookup(sc, model, &super);
    if (node < 0 || (uint32_t)node >= SA1K_NODES) {
        return;
    }
    memcpy(sc->mtx[node], m, 12u * sizeof(double));
    sc->have[node] = 1;
    if (sc->fc != NULL) {
        sc->super_node[node] = (uint8_t)super;     /* 1.0.0-beta2 */
    }
    if (!sc->have_ds || node == sc->q->parts[0].mesh) {
        sc->ds = *ds;
        sc->have_ds = 1;
    }
}

static const uint8_t *ball_read(void *user, uint32_t g, uint32_t n)
{
    return sa1_capture_read(((const sa1k_ball_ctx *)user)->cap, g, n);
}

static int32_t ball_resolve(void *user, uint32_t texlist, uint32_t id, int32_t *archive)
{
    (void)texlist;
    (void)id;
    *archive = (int32_t)(SA1_ARCHIVE_SKIN_FIRST + ((const sa1k_ball_ctx *)user)->q->slot);
    return ((const sa1k_ball_ctx *)user)->q->ball_pos;
}

static uint32_t ball_alpha(void *user, int32_t archive, int32_t index)
{
    return s_alpha((void *)(uintptr_t)((const sa1k_ball_ctx *)user)->q, archive, index);
}

void sa1k_ball_info(const sa1k_char *sc, sa1_capture *c, sa1k_ball_ctx *bc, sa1_emit_info *ei)
{
    if (sc->q->file != NULL) {
        return;             /* round 1.0.0-beta1b: a file skin without a BALL: the base's own ball, its own texture, as the capture set it up */
    }
    bc->cap = c;
    bc->q = sc->q;
    ei->reader = ball_read;
    ei->user = bc;
    ei->resolve = ball_resolve;
    ei->tex_alpha = ball_alpha;
    ei->cs = NULL;
}

void sa1k_note_pose(sa1k_char *sc, const sa1_charset *cs, int32_t object, const float *node_mtx, const float t[3])
{
    const sa1_object *o;
    uint32_t i, base = 0u;
    memset(sc->have, 0, sizeof sc->have);
    sc->have_ds = 0;
    if (sc->fc != NULL) {
        sk_file_note_pose(sc->q->file, sc->fc, cs, object, node_mtx, t);    /* round 1.0.0-beta1b: the ball, a curled pair */
        /* 1.0.0-beta2 (b2-1c-lib): the CPU pose of the base's Super body (sa1_character.c hands general_drawn's object) tags its nodes Super */
        memset(sc->super_node, 0, sizeof sc->super_node);
        if (object >= 0 && object == sc->q->file->super_obj && sc->q->num_sstatics != 0u) {
            memset(sc->super_node, 1, sizeof sc->super_node);
        }
    }
    if (object < 0 || (uint32_t)object >= cs->objects.count) {
        return;
    }
    o = &SA1_VEC(cs->objects, sa1_object)[object];
    if (o->num_nodes == sc->q->body_nodes + 1u) {
        base = 1u;          /* the curled body */
    } else if (o->num_nodes != sc->q->body_nodes) {
        return;
    }
    for (i = base; i < o->num_nodes && i - base < SA1K_NODES; i++) {
        const float *m = node_mtx + 12u * i;
        double *w = sc->mtx[i - base];
        int k;
        for (k = 0; k < 12; k++) {
            w[k] = (double)m[k];
        }
        w[3] += (double)t[0];
        w[7] += (double)t[1];
        w[11] += (double)t[2];
        sc->have[i - base] = 1;
    }
}

/* ---- the fades (4.4, RM.7) --------------------------------------------------------------------------------------------------------------------------- */
static int s_row_ok(const sa1_charset *cs, int32_t row)
{
    return row >= 0 && (uint32_t)row < cs->num_actions && cs->actions[row].status == SA1_ACTION_OK && cs->actions[row].motion >= 0;
}

static uint32_t s_frames(const sa1_charset *cs, int32_t row)
{
    if (!s_row_ok(cs, row)) {
        return 0u;
    }
    return SA1_VEC(cs->motions, sa1_motion)[cs->actions[row].motion].num_frames;
}

/* round 1.0.0-beta1 (gsa1_100_select.md 4.2.1 change 2): a speed loop (mtnmode 9 or 10) advances racio x speed frames a step (PSetMotion, code_8C079476.c:117-136), so the drawn row of Sonic's own
   tree steps k times the world row's phase: k = (racio(drawn) / racio(world)) x (frames(world) / frames(drawn)); 1 for any other pair (a flown row of another tree: Metal Sonic's) */
static double s_rate_k(const sa1_charset *cs, int32_t drawn, int32_t world)
{
    const sa1_action *a, *b;
    uint32_t fa, fb;
    if (drawn < 0 || world < 0 || drawn == world || !s_own_tree(cs, drawn) || !s_own_tree(cs, world)) {
        return 1.0;
    }
    a = &cs->actions[drawn];
    b = &cs->actions[world];
    fa = s_frames(cs, drawn);
    fb = s_frames(cs, world);
    if ((a->mode != 9 && a->mode != 10) || (b->mode != 9 && b->mode != 10) || !(a->speed > 0.0f) || !(b->speed > 0.0f) || fa == 0u || fb == 0u) {
        return 1.0;
    }
    return ((double)a->speed / (double)b->speed) * ((double)fb / (double)fa);
}

/* ---- round 1.0.0-beta1a (lane b1a-mecha): a skin of Sonic's own tree (q->plant: Mecha Sonic), HOST DEVIATION D10 (libsa1.h "A SKIN OF SONIC'S OWN TREE") -------------------------------------
 * The owner on beta 1: "his run animation has stuttering and it animates far too fast". MEASURED (sadc build/research/b1a/b1a-mecha, probe2.c: Mecha, plain Sonic and Metal in lockstep, every 60 Hz
 * frame): at the switch from row 11 to 12 the jog froze for two pairs (no rate yet), then went on from the world's row-12 frame, not from where row 11 was, and faded in for 8 pairs from Sonic's own
 * row 12 (his arms behind his back); back in row 11 it faded out for 8 pairs into the world's row 11 at another phase; k x the world row's rate grows with the speed, to 2.1 times Sonic's own
 * fastest jog at spd.x 5.6. Now:
 *   (1) from the world's own drawn row (row 11 steady at most two pairs ago, or the game's link out of it) the jog goes on from the world's phase and step, shown at once: the pose is the one he showed;
 *   (2) back in the drawn row it stays his own until its phase meets the world's (half the gap a pair, at most 30 % of the step), then he is the world's row again, nothing to fade; through the
 *       game's links between rows it goes on, up to 5 pairs;
 *   (3) in rows 12 and 13: k x the world row's rate (the game's own step of row 11 at this speed), never above the top (SA1_SKIN_ANIM_PACE, by default Sonic's own fastest jog, SK_OWN_TOP_FRAMES);
 *       the step changes by at most 15 % a pair;
 *   (4) a fade out to another row takes 4 pairs. A start from another row (a landing) is at once after a pair that drew nothing of him (the ball), else the fade in from the pose he showed;
 *   (5) (the fix run of the lane, after its verifier) in rows 12 and 13 the step only goes down while he slows down: the game's own row 12 starts slow, which dipped the pace 15 % for a pair
 *       just after the switch;
 *   (6) (the same) a fade out keeps the jog stepping at its last step: on a stop his legs no longer stall for the fade's 4 pairs. */
#define SK_OWN_TOP_FRAMES 4.2853        /* Sonic's own jog (row 11) at its fastest: frames a pair of its last steady pair before the game switches to row 12 (MEASURED: probe2, the stick full from a stand
                                           4.2853 at spd.x 2.15; ramps of 4 and 10 s: 4.2620, 4.2520) */
#define SK_OWN_SLEW       0.15          /* the drawn step changes by at most this share a pair */
#define SK_OWN_LOCK_GAIN  0.5           /* back in the drawn row: the share of the gap to the world's phase closed a pair ... */
#define SK_OWN_LOCK_MAX   0.3           /* ... at most this share of the step */
#define SK_OWN_LOCK_EPS   0.01          /* of the loop (a third of a frame of row 11): the world's row again */
#define SK_OWN_FADE       0.25f         /* a fade out to another row: 4 pairs (the game's own links between these rows: 2) */
#define SK_OWN_GROUND     0.25f         /* the floor rule (sa1k_append) comes at once (a landing stands on the floor), goes in 4 pairs */
#define SK_OWN_SPD_EPS    0.005         /* (5): |spd.x| down by less than this a pair is not slowing down */

/* 1: one of Sonic's rows on his feet: standing, idling, walking, running (0-13), the brake (20) and the turn after it (30); MEASURED on the ground in every pair of probe2's runs but the spawn's first
   pairs in row 0 (he is created 10 units up) */
static int s_on_foot(int32_t row)
{
    return (row >= 0 && row <= 13) || row == 20 || row == 30;
}

/* the top of the drawn step, a pair, in the drawn row's phase: SA1_SKIN_ANIM_PACE hundredths of SK_OWN_TOP_FRAMES (0: 100); 0: no top */
static double s_pace_top(const sa1k_char *sc, const sa1_charset *cs, int32_t drawn)
{
    uint32_t h = (sc->anim & SA1_SKIN_ANIM_PACE_MASK) >> SA1_SKIN_ANIM_PACE_SHIFT, nf = s_frames(cs, drawn);
    if (h == SA1_SKIN_ANIM_PACE_FREE || nf == 0u) {
        return 0.0;
    }
    return (h == 0u ? 1.0 : (double)h / 100.0) * SK_OWN_TOP_FRAMES / (double)nf;
}

/* into (-0.5, 0.5] */
static double s_wrap(double e)
{
    e = fmod(e, 1.0);
    if (e > 0.5) {
        e -= 1.0;
    } else if (e <= -0.5) {
        e += 1.0;
    }
    return e;
}

static void s_own_step(sa1k_char *sc, const sa1_charset *cs, const sa1k_drive *d)
{
    const sa1k_state *q = sc->q;
    int32_t row = d->row, target = -1, drawn_here = 0, sticky = 0, start = 0, held = 0;
    uint32_t i, nf = s_frames(cs, row);
    float w0 = sc->w;
    sc->drive = *d;
    /* the world's row: its phase at each steady pair, its step between two steady pairs of one row */
    sc->wage++;
    if (row >= 0 && d->steady && nf > 0u && sa1_finite(d->frame)) {
        double ph = fmod((double)d->frame / (double)nf, 1.0);
        if (ph < 0.0) {
            ph += 1.0;
        }
        if (sc->wrow == row && sc->wage == 1) {
            double dr = ph - sc->wph;
            sc->wrate = dr < 0.0 ? dr + 1.0 : dr;
        } else if (sc->wrow != row) {
            sc->wrate = -1.0;
        }
        sc->wph = ph;
        sc->wrow = row;
        sc->wage = 0;
        sc->rate = sc->wrate > 0.0 ? sc->wrate : 0.0;      /* (the tests' world rate) */
        sc->rate_row = row;
    }
    /* the row drawn for this one (FLY: the entry's rows), and whether the world's row is itself one that is drawn */
    if (row >= 0 && (sc->anim & SA1_SKIN_ANIM_FLY)) {
        for (i = 0; i < q->num_anim; i++) {
            if ((int32_t)q->anim[i][0] == row) {
                target = (int32_t)q->anim[i][1];
            }
            if ((int32_t)q->anim[i][1] == row) {
                drawn_here = 1;
            }
        }
    }
    if (target >= 0 && !s_row_ok(cs, target)) {
        target = -1;
    }
    /* (2) shown on his own, back in the drawn row: so until his phase meets the world's; through the game's links up to 5 pairs */
    if (target < 0 && sc->cur >= 0 && sc->w >= 1.0f && row >= 0 && (sc->anim & SA1_SKIN_ANIM_FLY)) {
        if (row == sc->cur) {
            target = sc->cur;
            sticky = 1;
        } else if (d->linking && sc->link_held < 5) {
            target = sc->cur;
            held = 1;
        }
    }
    sc->link_held = held ? sc->link_held + 1 : 0;
    /* (1) the start */
    if (sc->cur < 0) {
        int from_world = drawn_here && sc->wrow == row && sc->wage <= 2 && sc->wrate > 0.0;
        if (target < 0 && d->linking && from_world) {
            target = row;           /* the game's link out of the drawn row: not shown, the jog goes on */
        }
        if (target >= 0) {
            sc->cur = target;
            sc->prev = -1;
            sc->x = 1.0f;
            if (sc->wrow == target && sc->wage <= 2 && sc->wrate > 0.0) {
                sc->phase = fmod(sc->wph + sc->wrate * (double)sc->wage, 1.0);
                sc->step = sc->wrate;
                start = 1;
                sc->starts++;
            } else {
                /* from another row: the world row's own phase; at once when nothing of him was drawn the pair before (the ball), else the fade in from the pose he showed */
                sc->phase = (sc->wrow == row && sc->wage == 0) ? sc->wph : 0.0;
                sc->step = -1.0;
                start = !sc->last_src_ok;
            }
            if (start) {
                sc->rising = 0;
                sc->hold_take = 0;
                sc->h = 0.0f;
            }
        }
    } else if (target >= 0) {
        sc->cur = target;           /* (one drawn row in a table of this kind: nothing to fade between) */
    }
    /* the drawn phase */
    if (target >= 0 && !start) {
        double b = -1.0, top = s_pace_top(sc, cs, sc->cur);
        sc->out_top = top;
        if (row == sc->cur) {
            if (sc->wrow == row && sc->wage == 0 && sc->wrate > 0.0) {
                b = sc->wrate;                                  /* the world's own drawn row: its own step */
            }
        } else if (sc->wrow == row && sc->wrate > 0.0) {
            b = s_rate_k(cs, sc->cur, row) * sc->wrate;         /* the game's own step of the drawn row at this speed */
            /* (5) round 1.0.0-beta1a fix: the game's own row 12 starts slow (its frames 0.25, 0.75, 1.40 in its first steady pairs, MEASURED by v-mecha) while he still speeds up: the pace
               only goes down while he slows down (the top below still holds) */
            if (sc->step > 0.0 && b < sc->step && fabs((double)d->speed) >= sc->own_spd - SK_OWN_SPD_EPS) {
                b = sc->step;
            }
            if (top > 0.0 && b > top) {
                b = top;
            }
        }
        if (b < 0.0) {
            b = sc->step > 0.0 ? sc->step : 0.0;                /* a link, a pair with no step known yet: the last one */
        } else if (sc->step > 0.0) {
            double lo = sc->step * (1.0 - SK_OWN_SLEW), hi = sc->step * (1.0 + SK_OWN_SLEW);
            b = b < lo ? lo : (b > hi ? hi : b);
        }
        sc->step = b;
        if (sticky && d->steady && sc->wrow == row && sc->wage == 0) {
            double c = SK_OWN_LOCK_GAIN * s_wrap(sc->wph - (sc->phase + b)), cm = SK_OWN_LOCK_MAX * b;
            c = c < -cm ? -cm : (c > cm ? cm : c);
            sc->phase = fmod(sc->phase + b + c, 1.0);
            if (fabs(s_wrap(sc->wph - sc->phase)) < SK_OWN_LOCK_EPS) {
                target = -1;                                    /* the world's row again: the pose the world draws, nothing to fade */
                sc->w = 0.0f;
                sc->locks++;
            }
        } else {
            sc->phase = fmod(sc->phase + b, 1.0);
        }
        if (sc->phase < 0.0) {
            sc->phase += 1.0;
        }
    } else if (target < 0 && sc->cur >= 0 && sc->w > 0.0f && sc->step > 0.0) {
        /* (6) round 1.0.0-beta1a fix: a fade out keeps the jog stepping at its last step (on a stop his legs stalled for its 4 pairs, MEASURED by v-mecha: phase 0.56478 over 4 pairs) */
        sc->phase = fmod(sc->phase + sc->step, 1.0);
    }
    sc->own_spd = fabs((double)d->speed);
    /* the fades (a fade in from the pose he last showed, held against his root: the top of this file) */
    if (target >= 0) {
        if (!start && !sc->rising && sc->w < 1.0f) {
            sc->rising = 1;
            sc->hold_take = 1;
        }
    } else {
        sc->rising = 0;
    }
    sc->w_was = w0;
    if (target >= 0) {
        sc->w = start ? 1.0f : sc->w + 0.125f;
    } else if (sc->w > 0.0f) {
        sc->w -= SK_OWN_FADE;
    }
    if (sc->w > 1.0f) {
        sc->w = 1.0f;
    }
    if (sc->w < 0.0f) {
        sc->w = 0.0f;
    }
    if (sc->w >= 1.0f) {
        sc->rising = 0;
        sc->h = 0.0f;
    } else if (!sc->rising && sc->h > 0.0f) {
        sc->h = sc->h > 0.125f ? sc->h - 0.125f : 0.0f;
    }
    if (sc->w <= 0.0f && target < 0) {
        sc->cur = sc->prev = -1;
        sc->x = 1.0f;
        sc->phase_have = 0;
        sc->step = -1.0;
    }
    /* the floor rule's share (sa1k_append): 1 at once in Sonic's rows on his feet (and after a pair that drew nothing of him), to 0 elsewhere in 4 pairs */
    {
        float g = s_on_foot(row) ? 1.0f : 0.0f;
        if (!sc->last_src_ok || sc->cw < g) {
            sc->cw = g;
        } else if (sc->cw > g) {
            sc->cw = sc->cw - SK_OWN_GROUND < g ? g : sc->cw - SK_OWN_GROUND;
        }
    }
}

void sa1k_step(sa1k_char *sc, const sa1_charset *cs, const sa1k_drive *d)
{
    const sa1k_state *q = sc->q;
    int32_t target = -1;
    uint32_t i, nf;
    if (q->file != NULL) {
        sk_view v;
        sc->drive = *d;
        sk_view_of(sc, &v);
        sk_file_step(sc->fc, &v);       /* round 1.0.0-beta1b */
        return;
    }
    if (q->plant) {
        s_own_step(sc, cs, d);      /* round 1.0.0-beta1a: a skin of Sonic's own tree (Mecha Sonic); every other skin as before */
        return;
    }
    sc->drive = *d;
    if (d->row >= 0) {
        if (sc->anim & SA1_SKIN_ANIM_FLY) {
            for (i = 0; i < q->num_anim; i++) {
                if ((int32_t)q->anim[i][0] == d->row) {
                    target = (int32_t)q->anim[i][1];
                }
            }
        }
        /* the top of a walking row: faster than any held walk (MEASURED: a stick up to 0.8 holds at most 0.205; at 0.85 and over he only passes through): the way to a run or from it. A slow walk stays Sonic's */
        if (sc->anim & SA1_SKIN_ANIM_FLY) {
            int32_t fast = 0;
            for (i = 0; i < q->num_anim_fast; i++) {
                if ((int32_t)q->anim_fast[i][0] == d->row) {
                    double v = fabs((double)d->speed);
                    fast = 1;
                    sc->fast_on = v >= (sc->fast_on ? q->fast_off : q->fast_on);
                    if (sc->fast_on) {
                        target = (int32_t)q->anim_fast[i][1];
                    }
                }
            }
            if (!fast) {
                sc->fast_on = target >= 0;
            }
        }
        if ((sc->anim & SA1_SKIN_ANIM_WALK) && (sc->anim & SA1_SKIN_ANIM_FLY)) {
            for (i = 0; i < q->num_anim_walk; i++) {
                if ((int32_t)q->anim_walk[i][0] == d->row) {
                    target = (int32_t)q->anim_walk[i][1];
                }
            }
        }
    }
    if (target >= 0 && !s_row_ok(cs, target)) {
        target = -1;
    }
    /* the game's own blend between two of Sonic's rows is no reason to show it: a flight goes on through it, then fades to the row it ends on. At most 5 pairs: a link between running rows takes 2 (RM.7, 4 steps), the stop's chain from row 10 through the walk's top takes 5 before the long one;
       the one from a walk to the stand takes 12 (MEASURED), and he should not hang in the air for all of it */
    if (target >= 0 || !d->linking) {
        sc->link_held = 0;
    } else if ((sc->anim & SA1_SKIN_ANIM_FLY) && sc->cur >= 0 && (sc->w >= 1.0f || sc->rising) && sc->link_held < 5) {
        target = sc->cur;
        sc->link_held++;
    }
    /* a fade in starts from what he last showed, held against his root, and not from Sonic's row of the pair (sa1k_append) */
    if (target >= 0) {
        if (!sc->rising && sc->w < 1.0f) {
            sc->rising = 1;
            sc->hold_take = 1;
        }
    } else {
        sc->rising = 0;
    }
    if (target >= 0) {
        if (sc->cur < 0) {
            sc->cur = target;
            sc->prev = -1;
            sc->x = 1.0f;
        } else if (target != sc->cur) {
            /* (133 and 134 are one motion: no fade) */
            if (cs->actions[target].motion == cs->actions[sc->cur].motion && cs->actions[target].object == cs->actions[sc->cur].object) {
                sc->cur = target;
            } else {
                sc->prev = sc->cur;
                sc->cur = target;
                sc->x = 0.0f;
            }
        }
    }
    /* The flown motion's phase goes on by itself at the rate the world's row runs, and starts where that row is. It never snaps to the row's frame: under mtnmode 2 nframe counts the blend, not the row;
       a new row starts at its own frame, which would pop the 8-frame flown motion by up to half its loop (MEASURED: 27.5 degrees a pair at row 10 to 11); on the way out the world's row has no flown row
       to name (RM.7). Nothing stands on this loop's frame: he flies, no foot touches. */
    nf = s_frames(cs, d->row);
    if (target >= 0 && d->steady && nf > 0u && sa1_finite(d->frame)) {
        double ph = fmod((double)d->frame / (double)nf, 1.0);
        if (ph < 0.0) {
            ph += 1.0;
        }
        if (sc->phase_have == 1 && sc->last_row == d->row) {
            double dr = ph - sc->last_ph;
            sc->rate = dr < 0.0 ? dr + 1.0 : dr;
            sc->rate_row = d->row;
        } else if (sc->phase_have == 0) {
            sc->phase = ph;
        }
        sc->last_ph = ph;
        sc->last_row = d->row;
        sc->phase_have = 1;
    } else if (sc->phase_have == 1) {
        sc->phase_have = 2;     /* the row's frame says nothing now: the next steady pair only reads a new rate from the pair after it */
    }
    if (sc->phase_have == 2 && target >= 0 && d->steady) {
        sc->phase_have = 1;
    }
    /* round 1.0.0-beta1 (the owner's answer 17): a drawn speed loop of Sonic's own tree steps as the game steps it at this speed (k, the top of this file); any other row at the world row's rate */
    {
        double k = s_rate_k(cs, sc->cur, sc->rate_row);
        sc->phase = fmod(sc->phase + (k != 1.0 ? sc->rate * k : sc->rate), 1.0);
    }
    sc->w_was = sc->w;
    sc->w += target >= 0 ? 0.125f : -0.125f;
    if (sc->w > 1.0f) {
        sc->w = 1.0f;
    }
    if (sc->w < 0.0f) {
        sc->w = 0.0f;
    }
    sc->x += 0.125f;
    if (sc->x >= 1.0f) {
        sc->x = 1.0f;
        sc->prev = -1;
    }
    /* the source's way back from the held pose to the row he is in, when a fade in turns round half way */
    if (sc->w >= 1.0f) {
        sc->rising = 0;
        sc->h = 0.0f;
    } else if (!sc->rising && sc->h > 0.0f) {
        sc->h = sc->h > 0.125f ? sc->h - 0.125f : 0.0f;
    }
    if (sc->w <= 0.0f && target < 0) {
        sc->cur = sc->prev = -1;
        sc->x = 1.0f;
        sc->phase_have = 0;
        sc->rate = 0.0;
        sc->rate_row = -1;
    }
}

int32_t sa1k_flying(const sa1k_char *sc)
{
    if (sc->q->file != NULL) {
        return 0;           /* round 1.0.0-beta1b: a file skin never flies */
    }
    return sc->w > 0.0f || sc->w_was > 0.0f;
}

int32_t sa1k_part_mesh(const sa1k_char *sc, uint32_t model)
{
    const sa1k_state *q = sc->q;
    uint32_t i, m = model & 0x1FFFFFFFu;
    if (q->file != NULL) {
        return sk_file_part_mesh(q->file, model);   /* round 1.0.0-beta1b */
    }
    if (m < q->first || m - q->first >= q->size) {
        return -1;
    }
    for (i = 0; i < q->num_parts; i++) {
        if ((q->parts[i].model & 0x1FFFFFFFu) == m) {
            return q->parts[i].mesh;
        }
    }
    return -1;
}

/* the display's root from the world's drawn step (func_8C0AE17A:118-121, func_8C0AE110's centre): T(centre) Rz Rx Ry(0x8000 - y) */
static void s_fly_root(const sa1k_drive *d, double lift, double m[12])
{
    double th, c, s, rz[9], rx[9], ry[9], t[9];
    double up[3];
    th = (double)(d->ang[2] & 0xFFFFu) * (SK_PI / 32768.0);
    c = cos(th);
    s = sin(th);
    rz[0] = c; rz[1] = -s; rz[2] = 0; rz[3] = s; rz[4] = c; rz[5] = 0; rz[6] = 0; rz[7] = 0; rz[8] = 1;
    th = (double)(d->ang[0] & 0xFFFFu) * (SK_PI / 32768.0);
    c = cos(th);
    s = sin(th);
    rx[0] = 1; rx[1] = 0; rx[2] = 0; rx[3] = 0; rx[4] = c; rx[5] = -s; rx[6] = 0; rx[7] = s; rx[8] = c;
    th = (double)((0x8000u - d->ang[1]) & 0xFFFFu) * (SK_PI / 32768.0);
    c = cos(th);
    s = sin(th);
    ry[0] = c; ry[1] = 0; ry[2] = s; ry[3] = 0; ry[4] = 1; ry[5] = 0; ry[6] = -s; ry[7] = 0; ry[8] = c;
    m3_mul(rz, rx, t);
    up[0] = t[1];
    up[1] = t[4];
    up[2] = t[7];
    m3_mul(t, ry, t);
    m[0] = t[0]; m[1] = t[1]; m[2] = t[2];
    m[4] = t[3]; m[5] = t[4]; m[6] = t[5];
    m[8] = t[6]; m[9] = t[7]; m[10] = t[8];
    m[3] = (double)d->pos[0] + up[0] * ((double)d->center_height + lift);
    m[7] = (double)d->pos[1] + up[1] * ((double)d->center_height + lift);
    m[11] = (double)d->pos[2] + up[2] * ((double)d->center_height + lift);
}

/* each part's rotation and the torso's place in a flown row: the joint column of a private evaluation of that row's own tree (RM.3). Round 1.0.0-beta1 (the owner's answer 17): a row of Sonic's
   own tree by the mesh column instead, the nodes his own drawing turns each part by (sa1k_append's live pose), so the row is drawn as Sonic's live row would be; *low: with the plant, the least
   of Sonic's own body along up in that pose (the plant's reference), else 1e30 */
static sa1_status s_flown_at(sa1_context *ctx, const sa1k_state *q, sa1_instance *inst, double phase, const sa1_charset *cs, int32_t row, const double root[12], const double up[3], double r[][9],
                             double p0[3], double *low)
{
    const sa1_action *ac = &cs->actions[row];
    const sa1_motion *mo = &SA1_VEC(cs->motions, sa1_motion)[ac->motion];
    double rr[9], f = phase * (double)mo->num_frames;
    uint32_t i;
    sa1_status st = sa1_pose_evaluate(ctx, cs, inst, ac->object, ac->motion, (float)f, SA1_POSE_MODEL_SPACE | SA1_POSE_NO_WELD);
    const float *t0;
    int own = ac->object == cs->main_object;
    *low = 1e30;
    if (st != SA1_OK) {
        return st;
    }
    m3_of(root, rr);
    for (i = 0; i < q->num_parts; i++) {
        const sk_part *pt = &q->parts[i];
        int32_t n = (own && pt->mesh >= 0 && (uint32_t)pt->mesh < q->body_nodes) ? pt->mesh : pt->joint;
        const float *m = inst->node_mtx + 12u * (uint32_t)n;
        double a[9], b[9];
        a[0] = m[0]; a[1] = m[1]; a[2] = m[2];
        a[3] = m[4]; a[4] = m[5]; a[5] = m[6];
        a[6] = m[8]; a[7] = m[9]; a[8] = m[10];
        m3_rot(a, b);
        m3_mul(rr, b, a);
        m3_mul_t(a, q->rest_r[n], b);
        m3_mul(b, pt->ag, r[i]);
    }
    t0 = inst->node_mtx + 12u * (uint32_t)((own && q->parts[0].mesh >= 0 && (uint32_t)q->parts[0].mesh < q->body_nodes) ? q->parts[0].mesh : q->parts[0].joint);
    p0[0] = root[0] * t0[3] + root[1] * t0[7] + root[2] * t0[11] + root[3];
    p0[1] = root[4] * t0[3] + root[5] * t0[7] + root[6] * t0[11] + root[7];
    p0[2] = root[8] * t0[3] + root[9] * t0[7] + root[10] * t0[11] + root[11];
    if (own && q->plant) {
        double l = 1e30;
        for (i = 0; i < q->body_nodes && i < SA1K_NODES; i++) {
            const float *m = inst->node_mtx + 12u * i;
            double w[12];
            int k;
            if (q->body_model[i] < 0) {
                continue;
            }
            /* root * node (model space) */
            for (k = 0; k < 3; k++) {
                const double *rk = root + 4 * k;
                w[4 * k + 0] = rk[0] * m[0] + rk[1] * m[4] + rk[2] * m[8];
                w[4 * k + 1] = rk[0] * m[1] + rk[1] * m[5] + rk[2] * m[9];
                w[4 * k + 2] = rk[0] * m[2] + rk[1] * m[6] + rk[2] * m[10];
                w[4 * k + 3] = rk[0] * m[3] + rk[1] * m[7] + rk[2] * m[11] + rk[3];
            }
            l = s_model_low(cs, q->body_model[i], w, up, l);
        }
        *low = l;
    }
    return SA1_OK;
}

static sa1_status s_flown(sa1_context *ctx, sa1k_char *sc, const sa1_charset *cs, int32_t row, const double root[12], const double up[3], double r[][9], double p0[3], double *low)
{
    return s_flown_at(ctx, sc->q, &sc->inst, sc->phase, cs, row, root, up, r, p0, low);
}

/* ---- the append ------------------------------------------------------------------------------------------------------------------------------------ */
/* round 1.0.0-beta1a: this append, for sa1k_frame. jog: the pair showed a drawn row on its own (w 1, no fade); else, for a skin that plants, the world's own drawn row steady and shown live
   (Sonic's row 11 itself: the same pose part for part, at the world's phase) */
static void s_frame_note(sa1k_char *sc, const sa1_meshbuf *b, int jog)
{
    const sa1k_state *q = sc->q;
    sk_frame_rec *f = &sc->fr[sc->fr_n & 1u];
    uint32_t i;
    f->buf = b;
    f->nv = b->nv;
    f->jog = 0;
    f->row = -1;
    f->have_up = 0;
    if (sc->drive.have_root) {
        /* Sonic's up this pair (the plant's up, sa1k_append): sa1k_frame's (2) measures and moves along it, so a slope's frames are on the slope (the fix run: v-mecha MEASURED +0.73 over a 12 degree
           slope between pairs when (2) went along the host's up) */
        double ub[12];
        s_fly_root(&sc->drive, 0.0, ub);
        f->up[0] = ub[1];
        f->up[1] = ub[5];
        f->up[2] = ub[9];
        f->have_up = 1;
    }
    f->step = -1.0;
    if (jog && sc->drive.have_root) {
        f->jog = 1;
        f->row = sc->cur;
        f->phase = sc->phase;
        f->step = sc->step;             /* 1.0.0-beta1b2: the step s_own_step made this pair */
    } else if (q->plant && sc->drive.have_root && sc->w <= 0.0f && sc->w_was <= 0.0f && sc->out_live >= 1.0f && sc->drew && sc->drive.steady && sc->wrow == sc->drive.row && sc->wage == 0) {
        for (i = 0; i < q->num_anim; i++) {
            if ((int32_t)q->anim[i][1] == sc->drive.row) {
                f->jog = 1;
            }
        }
        f->row = sc->drive.row;
        f->phase = sc->wph;
        f->step = sc->wrate;            /* the world's own step of its row (-1: not known yet) */
    }
    if (f->jog) {
        s_fly_root(&sc->drive, q->lift, f->root);
    }
    f->shift = sc->out_shift;
    sc->fr_n++;
}

sa1_status sa1k_append(sa1_context *ctx, sa1k_char *sc, const sa1_charset *cs, sa1_meshbuf *b)
{
    const sa1k_state *q = sc->q;
    double turn[SA1K_PARTS_MAX][9], r[SA1K_PARTS_MAX][9], fr[SA1K_PARTS_MAX][9], fo[SA1K_PARTS_MAX][9], p0[3], pos[SA1K_PARTS_MAX][3];
    double up[3] = { 0.0, 1.0, 0.0 }, low_live = 1e30, low_fly = 1e30;      /* round 1.0.0-beta1: the plant */
    const sa1_motion *mo = NULL;
    sa1_emit_info ei;
    sa1_draw_state ds;
    uint32_t i;
    sa1_status st;
    int torso = q->parts[0].mesh;
    int plant = q->plant && !(sc->anim & SA1_SKIN_ANIM_NO_PLANT);       /* round 1.0.0-beta1a: D9 has its option */
    if (q->file != NULL) {
        sk_view v;
        sk_view_of(sc, &v);
        return sk_file_append(ctx, q->file, sc->fc, &v, cs, b);     /* round 1.0.0-beta1b */
    }
    sc->drew = 0;
    sc->out_live = 1.0f;
    sc->out_have_flown = 0;
    /* round 1.0.0-beta1a: the self-check line, once a character and when its render option changed (at most once a second: a slider being dragged; a stepped character: not Character Select) */
    sc->said_age++;
    if (q->plant && sc->drive.row >= 0 && (!sc->said || (sc->said_anim != sc->anim && sc->said_age >= 30))) {
        uint32_t h = (sc->anim & SA1_SKIN_ANIM_PACE_MASK) >> SA1_SKIN_ANIM_PACE_SHIFT;
        double m = h == 0u ? 1.0 : (double)h / 100.0;
        char pace[128];
        if (h == SA1_SKIN_ANIM_PACE_FREE) {
            snprintf(pace, sizeof pace, "no top (1.0.0-beta1's 1.6 / 1.65 x the world row's rate)");
        } else {
            snprintf(pace, sizeof pace, "%.2f x Sonic's own fastest jog (%.4f frames of row 11 a pair)", m, m * SK_OWN_TOP_FRAMES);
        }
        sa1_log(ctx, SA1_LOG_INFO, "skin %s: on his feet (D9) %s, the jog's top (D10) %s", q->ident, plant ? "on" : "off", pace);
        sc->said = 1;
        sc->said_anim = sc->anim;
        sc->said_age = 0;
    }
    if (torso < 0 || !sc->have[torso]) {
        sc->last_src_ok = 0;
        sc->pl_body_last = 0;       /* 1.0.0-beta1b2: the next pair with his body takes the plant's target at once */
        s_frame_note(sc, b, 0);     /* round 1.0.0-beta1a */
        return SA1_OK;      /* the world drew no body this pair: the hit blink blinks him too, the spin ball replaces him */
    }
    if (s_row_ok(cs, sc->drive.row)) {
        mo = &SA1_VEC(cs->motions, sa1_motion)[cs->actions[sc->drive.row].motion];
    }
    /* the world's pose: Sonic's mesh node against its rest; a node the world did not draw keeps its parent's turn */
    for (i = 0; i < q->num_parts; i++) {
        const sk_part *p = &q->parts[i];
        int32_t n = p->mesh;
        if (n >= 0 && (uint32_t)n < SA1K_NODES && sc->have[n]) {
            double a[9], rw[9];
            m3_of(sc->mtx[n], a);
            if (!m3_rot(a, rw)) {
                if (p->parent >= 0) {
                    memcpy(turn[i], turn[p->parent], sizeof turn[i]);
                } else {
                    m3_ident(turn[i]);
                }
            } else {
                /* RM.2: the worn feet rest 90 degrees from the plain ones; the motions' keys replace that in 124 of the 125 body rows. Row 47 has no keys there: the plain rest in its place */
                if (sc->has_fix[n] && mo != NULL && (uint32_t)n < mo->num_nodes && mo->nodes[n].num_ang == 0u) {
                    m3_mul(rw, sc->fix[n], rw);
                }
                m3_mul_t(rw, q->rest_r[n], turn[i]);
            }
        } else if (p->parent >= 0) {
            memcpy(turn[i], turn[p->parent], sizeof turn[i]);
        } else {
            m3_ident(turn[i]);
        }
        m3_mul(turn[i], p->ag, r[i]);
    }
    p0[0] = sc->mtx[torso][3];
    p0[1] = sc->mtx[torso][7];
    p0[2] = sc->mtx[torso][11];
    /* what a flight fades from: Sonic's row of the pair, but for a fade in: the pose of the pair before it started, held against his root (the top of this file) */
    if (sc->drive.have_root) {
        double base[12], rt[9], cen[3], d0[3];
        s_fly_root(&sc->drive, 0.0, base);
        m3_of(base, rt);
        cen[0] = base[3];
        cen[1] = base[7];
        cen[2] = base[11];
        if (sc->hold_take) {
            if (sc->last_src_ok) {
                memcpy(sc->held_r, sc->last_src_r, q->num_parts * sizeof sc->held_r[0]);
                memcpy(sc->held_p0, sc->last_src_p0, sizeof sc->held_p0);
            } else {
                /* nothing drawn before it (a landing out of the ball): this pair's pose, no pop to mind */
                for (i = 0; i < q->num_parts; i++) {
                    m3_t_mul(rt, r[i], sc->held_r[i]);
                }
                d0[0] = p0[0] - cen[0];
                d0[1] = p0[1] - cen[1];
                d0[2] = p0[2] - cen[2];
                sc->held_p0[0] = rt[0] * d0[0] + rt[3] * d0[1] + rt[6] * d0[2];
                sc->held_p0[1] = rt[1] * d0[0] + rt[4] * d0[1] + rt[7] * d0[2];
                sc->held_p0[2] = rt[2] * d0[0] + rt[5] * d0[1] + rt[8] * d0[2];
            }
            sc->hold_take = 0;
            sc->h = 1.0f;
        }
        if (sc->h > 0.0f) {
            double hp[3];
            for (i = 0; i < q->num_parts; i++) {
                double a[9];
                m3_mul(rt, sc->held_r[i], a);
                m3_slerp(r[i], a, (double)sc->h, r[i]);
            }
            hp[0] = cen[0] + rt[0] * sc->held_p0[0] + rt[1] * sc->held_p0[1] + rt[2] * sc->held_p0[2];
            hp[1] = cen[1] + rt[3] * sc->held_p0[0] + rt[4] * sc->held_p0[1] + rt[5] * sc->held_p0[2];
            hp[2] = cen[2] + rt[6] * sc->held_p0[0] + rt[7] * sc->held_p0[1] + rt[8] * sc->held_p0[2];
            p0[0] += (double)sc->h * (hp[0] - p0[0]);
            p0[1] += (double)sc->h * (hp[1] - p0[1]);
            p0[2] += (double)sc->h * (hp[2] - p0[2]);
            sc->out_live = 1.0f - sc->h;
        }
        for (i = 0; i < q->num_parts; i++) {
            m3_t_mul(rt, r[i], sc->last_src_r[i]);
        }
        d0[0] = p0[0] - cen[0];
        d0[1] = p0[1] - cen[1];
        d0[2] = p0[2] - cen[2];
        sc->last_src_p0[0] = rt[0] * d0[0] + rt[3] * d0[1] + rt[6] * d0[2];
        sc->last_src_p0[1] = rt[1] * d0[0] + rt[4] * d0[1] + rt[7] * d0[2];
        sc->last_src_p0[2] = rt[2] * d0[0] + rt[5] * d0[1] + rt[8] * d0[2];
        sc->last_src_ok = 1;
    }
    /* round 1.0.0-beta1, the plant (the top of this file): Sonic's up axis, and his own lowest point in the pose the world drew */
    if (plant) {
        if (sc->drive.have_root) {
            double ub[12];
            s_fly_root(&sc->drive, 0.0, ub);
            up[0] = ub[1];
            up[1] = ub[5];
            up[2] = ub[9];
        }
        for (i = 0; i < q->body_nodes && i < SA1K_NODES; i++) {
            if (sc->have[i] && q->body_model[i] >= 0) {
                low_live = s_model_low(cs, q->body_model[i], sc->mtx[i], up, low_live);
            }
        }
    }
    /* the flying (4.4) */
    if (sc->w > 0.0f && sc->cur >= 0 && sc->drive.have_root) {
        double root[12], pf[3], po[3], lf = 1e30, lo = 1e30;
        if (!sc->inst_ok) {
            memset(&sc->inst, 0, sizeof sc->inst);
            sc->inst.kind = SA1_CHAR_SONIC;
            st = sa1_instance_alloc(ctx, cs, &sc->inst);
            if (st != SA1_OK) {
                return st;
            }
            sc->inst_ok = 1;
        }
        s_fly_root(&sc->drive, q->lift, root);
        memcpy(sc->fly_root, root, sizeof root);
        st = s_flown(ctx, sc, cs, sc->cur, root, up, fr, pf, &lf);
        if (st != SA1_OK) {
            return st;
        }
        if (sc->prev >= 0 && sc->x < 1.0f && s_row_ok(cs, sc->prev)) {
            st = s_flown(ctx, sc, cs, sc->prev, root, up, fo, po, &lo);
            if (st != SA1_OK) {
                return st;
            }
            for (i = 0; i < q->num_parts; i++) {
                m3_slerp(fo[i], fr[i], (double)sc->x, fr[i]);
            }
            pf[0] = po[0] + (double)sc->x * (pf[0] - po[0]);
            pf[1] = po[1] + (double)sc->x * (pf[1] - po[1]);
            pf[2] = po[2] + (double)sc->x * (pf[2] - po[2]);
            if (lf < 1e29 && lo < 1e29) {
                lf = lo + (double)sc->x * (lf - lo);
            }
        }
        low_fly = lf;
        memcpy(sc->out_flown, fr, q->num_parts * sizeof fr[0]);
        sc->out_have_flown = 1;
        sc->out_live *= 1.0f - sc->w;
        for (i = 0; i < q->num_parts; i++) {
            m3_slerp(r[i], fr[i], (double)sc->w, r[i]);
        }
        p0[0] += (double)sc->w * (pf[0] - p0[0]);
        p0[1] += (double)sc->w * (pf[1] - p0[1]);
        p0[2] += (double)sc->w * (pf[2] - p0[2]);
    }
    /* the places: each part starts where its parent says: joints can never come apart */
    pos[0][0] = p0[0];
    pos[0][1] = p0[1];
    pos[0][2] = p0[2];
    for (i = 1; i < q->num_parts; i++) {
        const sk_part *p = &q->parts[i];
        const double *pr = r[p->parent], *pp = pos[p->parent];
        pos[i][0] = pp[0] + q->scale * (pr[0] * p->off[0] + pr[1] * p->off[1] + pr[2] * p->off[2]);
        pos[i][1] = pp[1] + q->scale * (pr[3] * p->off[0] + pr[4] * p->off[1] + pr[5] * p->off[2]);
        pos[i][2] = pp[2] + q->scale * (pr[6] * p->off[0] + pr[7] * p->off[1] + pr[8] * p->off[2]);
    }
    /* round 1.0.0-beta1, the plant: the figure along up, its lowest point on Sonic's own lowest point of the pose it shows (a flight's share by w). 1.0.0-beta1b2 (F2,
       gsa1_100_jitter.md 4.2): that is the target T of the pair; the shift S that moves him follows it smoothly (sk_plant_follow, the floor style: fix-plant), taking it at
       once only on his first drawn pair, a pair after one without his body (the world's ball) and the drawn root jumping over 4 units; at a landing it eases on from his
       last shift */
    sc->out_shift = 0.0;
    sc->out_floor = 0.0;
    sc->out_target = 1e30;
    sc->out_plant_t = 0.0;
    if (!plant) {
        sk_plant_clear(&sc->pl);
    }
    if (plant) {
        double ls = low_live, lm = 1e30;
        if (sc->out_have_flown && low_fly < 1e29) {
            ls = ls < 1e29 ? ls + (double)sc->w * (low_fly - ls) : low_fly;
        }
        /* round 1.0.0-beta1a (lane b1a-mecha; the owner: "Mecha Sonic is floating"): Sonic's own lowest point stands off the floor in most of his poses (MEASURED, probe2: +0.42 at a stand, up to
           +1.3 in his jog, +2.1 in his run): in Sonic's rows on his feet the lowest point is never above the floor through the drawn root (the plane along up through taskwk.pos, on the floor there:
           MEASURED within 0.026), so it is on the floor, or as deep as Sonic's own toes dip under it; its share cw comes and goes in 4 pairs (s_own_step) */
        if (ls < 1e29 && sc->drive.have_root && sc->cw > 0.0f) {
            double hf = up[0] * (double)sc->drive.pos[0] + up[1] * (double)sc->drive.pos[1] + up[2] * (double)sc->drive.pos[2];
            /* the fix run: in a fade (a held pose or a flight shown in part) the blend of two lowest points is no pose's own, so it is no dip of Sonic's toes either: on the floor (MEASURED by
               v-mecha's probe: a brake's fade out of the jog went 0.077 under the floor, where 1.0.0-beta1 never went under it) */
            int mixed = sc->h > 0.0f || (sc->out_have_flown && sc->w < 1.0f);
            sc->out_floor = hf;
            if (hf < ls || mixed) {
                ls += (double)sc->cw * (hf - ls);
            }
        }
        sc->out_target = ls;
        {
            double zsum = 0.0;
            uint32_t zn = 0;
            for (i = 0; i < q->num_parts; i++) {
                const uint8_t *pts = q->part_pts[i];
                double a0, a1, a2, bb;
                uint32_t v;
                if (pts == NULL) {
                    continue;
                }
                a0 = q->scale * (up[0] * r[i][0] + up[1] * r[i][3] + up[2] * r[i][6]);
                a1 = q->scale * (up[0] * r[i][1] + up[1] * r[i][4] + up[2] * r[i][7]);
                a2 = q->scale * (up[0] * r[i][2] + up[1] * r[i][5] + up[2] * r[i][8]);
                bb = up[0] * pos[i][0] + up[1] * pos[i][1] + up[2] * pos[i][2];
                for (v = 0; v < q->part_np[i]; v++) {
                    double hgt = a0 * (double)sa1_rdf32(pts + 12u * v) + a1 * (double)sa1_rdf32(pts + 12u * v + 4u) + a2 * (double)sa1_rdf32(pts + 12u * v + 8u) + bb;
                    if (hgt < lm) {
                        lm = hgt;
                    }
                    zsum += hgt;
                    zn++;
                }
            }
            sc->pl.zc = zn > 0u ? zsum / (double)zn : 0.0;
            sc->pl.zc_ok = zn > 0u && sa1_finite((float)sc->pl.zc);
            sc->pl.style = SK_PLANT_STYLE_FLOOR;    /* fix-plant: Mecha's feet on the floor at each step, smooth between (the owner's answer 45) */
        }
        if (ls < 1e29 && lm < 1e29) {
            /* the events: the first drawn pair, a pair after one without his body, a landing (the floor rule's share back at once) */
            /* the events (sk_plant_follow; his first drawn pair and a jump of the root take T at once there): after a pair without his body (the world's ball is
               drawn as the world puts it: on from no shift) and at a landing (on from his last shift), the event's gain */
            int ev = !sc->pl_body_last ? SK_PLANT_EV_HARD : ((sc->cw >= 1.0f && sc->pl_cw < 1.0f) ? SK_PLANT_EV_SOFT : SK_PLANT_EV_NONE);
            double tg = ls - lm, s;
            sc->pl.from = sc->pl.s;
            s = sk_plant_follow(&sc->pl, tg, sc->drive.have_root ? sc->drive.pos : NULL, ev);
            for (i = 0; i < q->num_parts; i++) {
                pos[i][0] += s * up[0];
                pos[i][1] += s * up[1];
                pos[i][2] += s * up[2];
            }
            sc->out_shift = s;
            sc->out_plant_t = tg;
        } else {
            sk_plant_clear(&sc->pl);
        }
    }
    sc->pl_body_last = 1;
    sc->pl_cw = sc->cw;
    memcpy(sc->out_r, r, q->num_parts * sizeof r[0]);
    memcpy(sc->out_p, pos, q->num_parts * sizeof pos[0]);
    /* the torso's draw state (so a palette or a flash is the same); a hidden pair's: the renderer's plain one */
    if (sc->have_ds) {
        ds = sc->ds;
    } else {
        memset(&ds, 0, sizeof ds);
        ds.hand = 1;
        ds.cmat[0] = ds.cmat[1] = ds.cmat[2] = ds.cmat[3] = 1.0f;
    }
    memset(&ei, 0, sizeof ei);
    ei.reader = s_read;
    ei.user = (void *)(uintptr_t)q;
    ei.ds = &ds;
    ei.ctx = ctx;
    ei.resolve = s_resolve;
    ei.texlist = q->root;       /* one constant for all parts: the anchor test compares it (RM.8) */
    ei.textured = 1;
    ei.source = SA1_SOURCE_CHARACTER;
    ei.tex_alpha = s_alpha;
    for (i = 0; i < q->num_parts; i++) {
        const sk_part *p = &q->parts[i];
        double m[12];
        if (p->model == 0u) {
            continue;
        }
        m[0] = q->scale * r[i][0]; m[1] = q->scale * r[i][1]; m[2] = q->scale * r[i][2]; m[3] = pos[i][0];
        m[4] = q->scale * r[i][3]; m[5] = q->scale * r[i][4]; m[6] = q->scale * r[i][5]; m[7] = pos[i][1];
        m[8] = q->scale * r[i][6]; m[9] = q->scale * r[i][7]; m[10] = q->scale * r[i][8]; m[11] = pos[i][2];
        ei.depth = p->depth + 1;
        st = sa1_pose_emit_model_ex(ctx, b, &ei, p->model, m);
        if (st != SA1_OK) {
            return st;
        }
    }
    sc->drew = 1;
    /* the glow: the parts again, one shell for each pass the game drew of Sonic's aura. Its colour: the entry's where the game's is blue, the game's green over the rest, so the pulse is the game's; shared out by the three passes'
       blue (1 + 1 + 0.3 = 2.3) so that shells over shells add up to the colour once: Sonic's blue can saturate and stay blue, a colour with two channels would turn white */
    if ((sc->anim & SA1_SKIN_ANIM_GLOW) && q->glow && sc->glow_n > 0) {
        int32_t pass;
        for (pass = 0; pass < sc->glow_n; pass++) {
            const float *c = sc->glow_cmat[pass];
            double gg = c[2] > 0.0f ? (double)c[2] : 0.0, bb = c[3] > 0.0f ? (double)c[3] : 0.0;
            sa1_emit_info gi;
            sa1_draw_state gs;
            memset(&gs, 0, sizeof gs);
            gs.material = 1;
            gs.cmat[0] = 1.0f;
            gs.cmat[1] = (float)((q->glow_rgb[0] * bb + (1.0 - q->glow_rgb[0]) * gg) / 2.3);
            gs.cmat[2] = (float)((q->glow_rgb[1] * bb + (1.0 - q->glow_rgb[1]) * gg) / 2.3);
            gs.cmat[3] = (float)((q->glow_rgb[2] * bb + (1.0 - q->glow_rgb[2]) * gg) / 2.3);
            memset(&gi, 0, sizeof gi);
            gi.reader = s_read;
            gi.user = (void *)(uintptr_t)q;
            gi.ds = &gs;
            gi.ctx = ctx;
            gi.texlist = q->root;
            gi.source = SA1_SOURCE_MODEL;
            gi.snap = 1;
            gi.snap_mats = q->glow_mats;
            for (i = 0; i < q->num_parts; i++) {
                const sk_part *p = &q->parts[i];
                uint32_t nn0 = b->nn, k;
                double m[12];
                if (p->model == 0u) {
                    continue;
                }
                m[0] = q->scale * r[i][0]; m[1] = q->scale * r[i][1]; m[2] = q->scale * r[i][2]; m[3] = pos[i][0];
                m[4] = q->scale * r[i][3]; m[5] = q->scale * r[i][4]; m[6] = q->scale * r[i][5]; m[7] = pos[i][1];
                m[8] = q->scale * r[i][6]; m[9] = q->scale * r[i][7]; m[10] = q->scale * r[i][8]; m[11] = pos[i][2];
                gi.depth = p->depth + 1;
                gi.snap_np = q->glow_np[i];
                gi.snap_pts = q->glow_pts[i] + 12u * q->glow_np[i] * (uint32_t)pass;
                gi.snap_nrm = q->glow_nrm[i];
                gi.snap_nmat = q->glow_nmat[i];
                st = sa1_pose_emit_model_ex(ctx, b, &gi, p->model, m);
                if (st != SA1_OK) {
                    return st;
                }
                for (k = nn0; k < b->nn; k++) {
                    b->node_fl[k] |= (uint8_t)SA1_NODE_SKIN_GLOW;
                }
            }
        }
    }
    s_frame_note(sc, b, sc->w >= 1.0f && sc->prev < 0 && sc->cur >= 0 && sc->out_have_flown);     /* round 1.0.0-beta1a */
    return SA1_OK;
}

/* ---- round 1.0.0-beta1a (lane b1a-mecha): THE 60 Hz FRAMES (sa1_skin.h) --------------------------------------------------------------------------------------
 * Garry's Mod draws at 60 Hz and faster, most of its frames between two pairs, where sa1_character.c's render_interp moves each drawn part along the chord between its two places (no motion hint
 * in a drawn row: the world's hint is another row's). MEASURED (beta 1a's probe2, the drawn phase fitted to the rendered parts frame by frame): between two pairs of the drawn jog the parts showed
 * no pose of the jog (up to 0.2 units off any) and read as phases from 0.2 to 0.75 of the way, so the jog went in uneven 30 Hz steps. So, for a skin that plants: between two pairs that both showed
 * the drawn row on its own (w 1, no fade) the parts are posed again: the drawn row at the phase between the two, on the root between the two pairs' roots, the shift between their two shifts; every
 * vertex from its model-local point (the meshbuf's lpos) through the part's matrix. 1.0.0-beta1b2 (F3a, gsa1_100_jitter.md 4.3): the phase between them is a monotone cubic (Hermite with the
 * Fritsch-Carlson limit) through the two pairs' phases with the two pairs' own steps as its slopes, so the jog's pace runs on without a corner at each pair (beta 1b's straight line between the two
 * phases made the pace a step function of the pairs); at alpha 0 and 1 it is the pairs' own phase.
 * 1.0.0-beta1b2 (F1, gsa1_100_jitter.md 4.1): NO PUSH any more. Beta 1a-1b then moved the parts along his up so that their lowest point lay on the line between the two pairs' lowest points; the
 * lowest point jumps from one foot to the other, so the whole figure jerked at the pair rate (MEASURED 3-6 times plain Sonic's height jerk at 60-144 Hz: the owner's "jittery"). The plant's
 * smoothed shift is in each part's matrix of a pair, so render_interp (or the re-pose above, from the two pairs' shifts) carries it.
 * Nothing for a skin that does not plant, or with SA1_SKIN_ANIM_NO_PLANT. The world's own instance is not touched (finst is this step's own). */
/* the part a drawn model is, -1: none */
static int32_t s_part_of(const sa1k_state *q, uint32_t model)
{
    uint32_t i, m = model & 0x1FFFFFFFu;
    if (m < q->first || m - q->first >= q->size) {
        return -1;
    }
    for (i = 0; i < q->num_parts; i++) {
        if (q->parts[i].model != 0u && (q->parts[i].model & 0x1FFFFFFFu) == m) {
            return (int32_t)i;
        }
    }
    return -1;
}

/* (1): 1 when the parts were posed again */
static int s_frame_pose(sa1_context *ctx, sa1k_char *sc, const sk_frame_rec *f0, const sk_frame_rec *f1, const sa1_meshbuf *cur, float alpha, float *vpos, float *vnrm)
{
    const sa1k_state *q = sc->q;
    const sa1_charset *cs = &ctx->chars[SA1_CHAR_SONIC];
    double r0[9], r1[9], rr[9], root[12], up[3], fr[SA1K_PARTS_MAX][9], pf[3], pos[SA1K_PARTS_MAX][3], low, ph, a = (double)alpha, shift;
    uint32_t i, k, v;
    if (sc->tune_repose == 0 || !f0->jog || !f1->jog || f0->row != f1->row || f1->row < 0 || !s_row_ok(cs, f1->row) || cur->lpos == NULL || cur->node_fl == NULL) {
        return 0;
    }
    if (!sc->finst_ok) {
        memset(&sc->finst, 0, sizeof sc->finst);
        sc->finst.kind = SA1_CHAR_SONIC;
        if (sa1_instance_alloc(ctx, cs, &sc->finst) != SA1_OK) {
            return 0;
        }
        sc->finst_ok = 1;
    }
    /* the phase between the two (the drawn step is always forward and under half the loop), the root between the two roots. 1.0.0-beta1b2 (F3a): a monotone cubic through
       (0, p0) and (1, p0 + d) with the two pairs' steps as its slopes (Fritsch-Carlson: alpha^2 + beta^2 <= 9); the line when d <= 0 or a step is not known */
    ph = s_wrap(f1->phase - f0->phase);
    if (sc->tune_repose == 1 && ph > 0.0 && f0->step > 0.0 && f1->step > 0.0 && f0->step < 0.5 && f1->step < 0.5) {
        double m0 = f0->step, m1 = f1->step, al = m0 / ph, be = m1 / ph, r2 = al * al + be * be, a2 = a * a, a3 = a2 * a;
        if (r2 > 9.0) {
            double tau = 3.0 / sqrt(r2);
            m0 = tau * al * ph;
            m1 = tau * be * ph;
        }
        ph = (a3 - 2.0 * a2 + a) * m0 + (3.0 * a2 - 2.0 * a3) * ph + (a3 - a2) * m1;
    } else {
        ph = a * ph;
    }
    sc->out_frame_ph = fmod(f0->phase + ph + 1.0, 1.0);
    ph = sc->out_frame_ph;
    m3_of(f0->root, r0);
    m3_of(f1->root, r1);
    m3_slerp(r0, r1, a, rr);
    root[0] = rr[0]; root[1] = rr[1]; root[2] = rr[2];
    root[4] = rr[3]; root[5] = rr[4]; root[6] = rr[5];
    root[8] = rr[6]; root[9] = rr[7]; root[10] = rr[8];
    root[3] = f0->root[3] + a * (f1->root[3] - f0->root[3]);
    root[7] = f0->root[7] + a * (f1->root[7] - f0->root[7]);
    root[11] = f0->root[11] + a * (f1->root[11] - f0->root[11]);
    up[0] = rr[1];
    up[1] = rr[4];
    up[2] = rr[7];
    if (s_flown_at(ctx, q, &sc->finst, ph, cs, f1->row, root, up, fr, pf, &low) != SA1_OK) {
        return 0;
    }
    shift = f0->shift + a * (f1->shift - f0->shift);
    pos[0][0] = pf[0] + shift * (f0->up[0] + a * (f1->up[0] - f0->up[0]));
    pos[0][1] = pf[1] + shift * (f0->up[1] + a * (f1->up[1] - f0->up[1]));
    pos[0][2] = pf[2] + shift * (f0->up[2] + a * (f1->up[2] - f0->up[2]));
    for (i = 1; i < q->num_parts; i++) {
        const sk_part *p = &q->parts[i];
        const double *pr = fr[p->parent], *pp = pos[p->parent];
        pos[i][0] = pp[0] + q->scale * (pr[0] * p->off[0] + pr[1] * p->off[1] + pr[2] * p->off[2]);
        pos[i][1] = pp[1] + q->scale * (pr[3] * p->off[0] + pr[4] * p->off[1] + pr[5] * p->off[2]);
        pos[i][2] = pp[2] + q->scale * (pr[6] * p->off[0] + pr[7] * p->off[1] + pr[8] * p->off[2]);
    }
    for (k = 0; k < cur->nn; k++) {
        uint32_t v0 = cur->node_v[2u * k], n = cur->node_v[2u * k + 1u];
        int32_t pi = s_part_of(q, cur->node_model[k]);
        const double *m;
        if (pi < 0 || v0 > cur->nv || n > cur->nv - v0) {
            continue;
        }
        m = fr[pi];
        for (v = v0; v < v0 + n; v++) {
            const float *lp = cur->lpos + 3u * v;
            float w[3];
            w[0] = (float)(pos[pi][0] + q->scale * (m[0] * lp[0] + m[1] * lp[1] + m[2] * lp[2]));
            w[1] = (float)(pos[pi][1] + q->scale * (m[3] * lp[0] + m[4] * lp[1] + m[5] * lp[2]));
            w[2] = (float)(pos[pi][2] + q->scale * (m[6] * lp[0] + m[7] * lp[1] + m[8] * lp[2]));
            sa1_to_host_point(ctx, w, vpos + 3u * v);
            if (vnrm != NULL && cur->lnrm != NULL && (cur->node_fl[k] & SA1_NODE_NORMALS)) {
                const float *ln = cur->lnrm + 3u * v;
                double ox = m[0] * ln[0] + m[1] * ln[1] + m[2] * ln[2], oy = m[3] * ln[0] + m[4] * ln[1] + m[5] * ln[2], oz = m[6] * ln[0] + m[7] * ln[1] + m[8] * ln[2];
                double l = sqrt(ox * ox + oy * oy + oz * oz);
                if (l > 1e-20 && l == l) {
                    float nw[3];
                    nw[0] = (float)(ox / l);
                    nw[1] = (float)(oy / l);
                    nw[2] = (float)(oz / l);
                    sa1_to_host_dir(ctx, nw, vnrm + 3u * v);
                }
            }
        }
    }
    return 1;
}

void sa1k_frame(sa1_context *ctx, sa1k_char *sc, const sa1_meshbuf *prev, const sa1_meshbuf *cur, float alpha, float *vpos, float *vnrm)
{
    const sk_frame_rec *f0, *f1;
    int ours;
    if (sc != NULL && sc->q->file != NULL) {
        sk_file_frame(ctx, sc->q->file, sc->fc, sc->anim, sc->q->ident, prev, cur, alpha, vpos, vnrm);     /* round 1.0.0-beta1b */
        return;
    }
    if (ctx == NULL || sc == NULL || prev == NULL || cur == NULL || vpos == NULL || !sc->q->plant || (sc->anim & SA1_SKIN_ANIM_NO_PLANT) || !(alpha > 0.0f) || !(alpha < 1.0f) ||
        cur->node_v == NULL || cur->node_model == NULL || cur->node_fl == NULL) {
        return;
    }
    /* the two appends of these two buffers */
    f1 = &sc->fr[(sc->fr_n + 1u) & 1u];
    f0 = &sc->fr[sc->fr_n & 1u];
    ours = sc->fr_n >= 2u && f1->buf == cur && f1->nv == cur->nv && f0->buf == prev && f0->nv == prev->nv;
    if (ours && s_frame_pose(ctx, sc, f0, f1, cur, alpha, vpos, vnrm)) {
        sc->frames_posed++;
    }
    if (ours && !sc->said_smooth) {
        /* the self-check line, once a character (gsa1_100_jitter.md 9): this render path calls sa1k_frame (sa1_character.c's render_build), and it no longer pushes him */
        sa1_log(ctx, SA1_LOG_INFO, "skin %s: the 60 Hz frames between two pairs: %s; no push: his feet follow each pair's smoothed floor", sc->q->ident,
                sc->tune_repose == 0 ? "each part between its two pairs, as plain Sonic's (smooth)" : "his jog posed again at the phase between them");
        sc->said_smooth = 1;
        sc->said_frames = 1;
    }
}
/* ---- tests ------------------------------------------------------------------------------------------------------------------------------------------ */
void sa1k_test_get(const sa1k_char *sc, sa1k_test_info *out)
{
    const sa1k_state *q = sc->q;
    uint32_t i;
    memset(out, 0, sizeof *out);
    out->num_parts = q->num_parts;
    out->drew = sc->drew;
    out->w = sc->w;
    out->x = sc->x;
    out->cur = sc->cur;
    out->prev = sc->prev;
    out->phase = sc->phase;
    out->rate = sc->rate;
    memcpy(out->r, sc->out_r, sizeof out->r);
    memcpy(out->p, sc->out_p, sizeof out->p);
    out->scale = q->scale;
    for (i = 0; i < q->num_parts; i++) {
        out->align_deg[i] = q->parts[i].align_deg;
    }
    memcpy(out->have, sc->have, sizeof out->have);
    memcpy(out->mtx, sc->mtx, sizeof out->mtx);
    memcpy(out->rest, q->rest_r, sizeof out->rest);
    memcpy(out->fly_root, sc->fly_root, sizeof out->fly_root);
    out->lookups = sc->num_live + q->num_statics;
    out->model_bytes = q->size;
    out->drive_row = sc->drive.row;
    out->has_fix52 = sc->has_fix[52];
    out->live_mix = sc->out_live;
    out->have_flown = sc->out_have_flown;
    memcpy(out->flown_r, sc->out_flown, sizeof out->flown_r);
    memcpy(out->src_r, sc->last_src_r, sizeof out->src_r);
    out->glow_passes = sc->glow_n;
    /* round 1.0.0-beta1a */
    out->plant = q->plant && !(sc->anim & SA1_SKIN_ANIM_NO_PLANT);
    out->step = sc->step;
    out->pace_top = sc->out_top;
    out->ground = (double)sc->cw;
    out->floor_h = sc->out_floor;
    out->target_low = sc->out_target;
    out->shift = sc->out_shift;
    out->locks = sc->locks;
    out->starts = sc->starts;
    out->frames_posed = sc->frames_posed;
    out->frames_planted = sc->frames_planted;
    /* 1.0.0-beta1b2 (lane jit-plant) */
    out->plant_t = sc->out_plant_t;
    out->plant_s = sc->out_shift;
    out->plant_resets = sc->pl.resets;
    out->plant_reset_last = sc->pl.reset_last;
    out->frame_ph = sc->out_frame_ph;
    out->buf = sc->fr_n > 0u ? sc->fr[(sc->fr_n - 1u) & 1u].buf : NULL;
    if (sc->fc != NULL) {
        /* round 1.0.0-beta1b */
        out->stitch_sealed = sc->fc->frame.stitch_sealed;
        out->stitch_frames = sc->fc->frames_sealed;
        out->file_frames_planted = sc->fc->frames_planted;
        out->file_pairs = sc->fc->pairs;
        out->plant_t = sc->fc->last_target;
        out->plant_s = sc->fc->last_shift;
        out->plant_resets = sc->fc->pl.resets;
        out->plant_reset_last = sc->fc->pl.reset_last;
        out->buf = sc->fc->fr_n > 0u ? sc->fc->fr_buf[(sc->fc->fr_n - 1u) & 1u] : NULL;
        out->rims_held = sc->fc->frame.rims_held;
    }
}

void sa1k_test_tune(sa1k_char *sc, double gain, int32_t target_mode, int32_t repose)
{
    if (sc == NULL) {
        return;
    }
    sc->pl.gain = gain;
    sc->pl.mode = target_mode;
    sc->tune_repose = repose;
    if (sc->fc != NULL) {
        sc->fc->pl.gain = gain;
        sc->fc->pl.mode = target_mode;
    }
}

void sa1k_test_tune_band(sa1k_char *sc, int32_t on, double lo, double hi)
{
    if (sc == NULL) {
        return;
    }
    sc->pl.tune_band = on;
    sc->pl.tune_lo = lo;
    sc->pl.tune_hi = hi;
    if (sc->fc != NULL) {
        sc->fc->pl.tune_band = on;
        sc->fc->pl.tune_lo = lo;
        sc->fc->pl.tune_hi = hi;
    }
}

void sa1k_test_tune_still(sa1k_char *sc, double g)
{
    if (sc == NULL) {
        return;
    }
    sc->pl.tune_still = g;
    if (sc->fc != NULL) {
        sc->fc->pl.tune_still = g;
    }
}

void sa1k_test_tune_z(sa1k_char *sc, double d, double k)
{
    if (sc == NULL) {
        return;
    }
    sc->pl.zd = d;
    sc->pl.zk = k;
    if (sc->fc != NULL) {
        sc->fc->pl.zd = d;
        sc->fc->pl.zk = k;
    }
}

uint32_t sa1k_test_glow_bytes(const sa1k_char *sc)
{
    if (sc->q->file != NULL) {
        /* round 1.0.0-beta1b (r1b-fix-lib): a file skin's shells live in its trees (sa1_skin_file.c sk_glow_build), not in q->glow_block */
        uint32_t t, n = 0;
        for (t = 0; t < SK_TREES; t++) {
            if (sc->q->file->have_tree[t]) {
                n += sc->q->file->tree[t].glow_bytes;
            }
        }
        return n;
    }
    return sc->q->glow_bytes;
}

/* ---- round 1.0.0-beta1b (lane r1b-lib): skins from files, the public calls (libsa1.h "skins from files"; the skin's state and pose: sa1_skin_file.c) ------------ */
static int sk_rep_ok(const sa1_skin_report *out)
{
    return out == NULL || out->struct_size >= offsetof(sa1_skin_report, reason) + sizeof out->reason;
}

static int sk_is_file(const sa1_skin_desc *d)
{
    return d != NULL && d->struct_size >= offsetof(sa1_skin_desc, file) + sizeof d->file && d->file != NULL;
}

static void sk_rep_clear(sa1_skin_report *out)
{
    if (out != NULL) {
        uint32_t ss = out->struct_size;
        memset(out, 0, ss < sizeof *out ? ss : sizeof *out);
        out->struct_size = ss;
        out->slot = out->archive = 0xFFFFFFFFu;
    }
}

sa1_status sa1_skin_check(sa1_context *ctx, const sa1_skin_desc *skin, sa1_skin_report *out)
{
    char ident[256];
    sa1k_state *q;
    if (ctx == NULL || skin == NULL || !sk_rep_ok(out)) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    sk_rep_clear(out);
    if (sk_is_file(skin)) {
        return sk_file_load(ctx, skin, 0u, 0, out, NULL);
    }
    /* a disc skin answers its slot if it is loaded */
    if (!sk_ident(skin, ident, sizeof ident)) {
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "sa1_skin_check: the skin's id or file names are too long");
    }
    q = sk_find(ctx, ident);
    if (q == NULL) {
        if (out != NULL) {
            out->fault = SA1_SKIN_FAULT_NOT_NOW;
        }
        return sa1_refuse(ctx, SA1_ERR_NOT_LOADED, SA1_LOG_DEBUG, "sa1_skin_check: %s is not loaded", ident);
    }
    if (out != NULL) {
        out->slot = q->slot;
        out->archive = SA1_ARCHIVE_SKIN_FIRST + q->slot;
        out->generation = q->generation;
    }
    return SA1_OK;
}

sa1_status sa1_skin_preload(sa1_context *ctx, const sa1_skin_desc *skin, sa1_skin_report *out)
{
    sa1k_state *q = NULL;
    sa1_status st;
    if (ctx == NULL || skin == NULL || !sk_rep_ok(out)) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    sk_rep_clear(out);
    if (sk_is_file(skin)) {
        return sk_load_file(ctx, skin, &q, out);
    }
    st = sa1k_load(ctx, skin, &q);
    if (st == SA1_OK && q != NULL && out != NULL) {
        out->slot = q->slot;
        out->archive = SA1_ARCHIVE_SKIN_FIRST + q->slot;
        out->generation = q->generation;
    } else if (st != SA1_OK && out != NULL) {
        out->fault = st == SA1_ERR_LIMIT || st == SA1_ERR_NOT_LOADED ? SA1_SKIN_FAULT_NOT_NOW : SA1_SKIN_FAULT_HOST;
        snprintf(out->reason, sizeof out->reason, "%s", sa1_last_error(ctx));
    }
    return st;
}

sa1_status sa1_skin_release(sa1_context *ctx, const char *id)
{
    char ident[256];
    sa1k_state *q;
    uint32_t k;
    int n;
    if (ctx == NULL || id == NULL || id[0] == '\0') {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    n = snprintf(ident, sizeof ident, "id:%s", id);
    if (n <= 0 || (size_t)n >= sizeof ident) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    q = sk_find(ctx, ident);
    if (q == NULL) {
        return sa1_refuse(ctx, SA1_ERR_NOT_FOUND, SA1_LOG_DEBUG, "sa1_skin_release: no skin %s is loaded", ident);
    }
    if (q->file == NULL) {
        return sa1_refuse(ctx, SA1_ERR_UNSUPPORTED, SA1_LOG_DEBUG, "sa1_skin_release: %s is a disc skin: it stays until the disc is unloaded", ident);
    }
    if (q->file->wearers != 0u) {
        return sa1_refuse(ctx, SA1_ERR_UNSUPPORTED, SA1_LOG_DEBUG, "sa1_skin_release: %s is worn by %u", ident, (unsigned)q->file->wearers);
    }
    /* the slot is kept as released: the next load takes it with generation + 1 */
    sk_file_free(ctx, q->file);
    q->file = NULL;
    for (k = 0; k < 4u; k++) {
        sa1_mem_free(ctx, q->trail_rgba[k]);
        q->trail_rgba[k] = NULL;
    }
    q->trail = 0;
    q->released = 1;
    q->ident[0] = '\0';
    sa1_log(ctx, SA1_LOG_INFO, "skin %s released: slot %u (archive %u) is free", ident, (unsigned)q->slot, (unsigned)(SA1_ARCHIVE_SKIN_FIRST + q->slot));
    return SA1_OK;
}

sa1_status sa1_skin_pictures(sa1_context *ctx, const sa1_skin_desc *skin, sa1_skin_report *out)
{
    char ident[256];
    sa1k_state *q;
    sa1_skin_report *rep;
    sa1_status st;
    if (ctx == NULL || !sk_is_file(skin) || !sk_rep_ok(out) || skin->struct_size < offsetof(sa1_skin_desc, id) + sizeof skin->id || skin->id == NULL ||
        !sk_ident(skin, ident, sizeof ident)) {
        return ctx != NULL ? sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "sa1_skin_pictures: a skin from files with its id") : SA1_ERR_INVALID_ARGUMENT;
    }
    sk_rep_clear(out);
    q = sk_find(ctx, ident);
    if (q == NULL || q->file == NULL) {
        if (out != NULL) {
            out->fault = SA1_SKIN_FAULT_HOST;
        }
        return sa1_fail(ctx, SA1_ERR_NOT_LOADED, "sa1_skin_pictures: skin %s is not loaded", ident);
    }
    rep = (sa1_skin_report *)sa1_mem_alloc(ctx, sizeof *rep);
    if (rep == NULL) {
        return SA1_ERR_OUT_OF_MEMORY;
    }
    memcpy(rep, &q->file->rep, sizeof *rep);
    st = sk_file_pictures(ctx, q->file, skin, rep);
    if (st == SA1_OK) {
        q->generation = q->file->generation;
        rep->generation = q->generation;
        memcpy(&q->file->rep, rep, sizeof *rep);
        sa1_log(ctx, SA1_LOG_INFO, "skin %s: pictures made again: %u positions, generation %u", ident, (unsigned)rep->num_pics, (unsigned)q->generation);
    }
    if (out != NULL) {
        uint32_t ss = out->struct_size;
        memcpy(out, rep, ss < sizeof *rep ? ss : sizeof *rep);
        out->struct_size = ss;
    }
    sa1_mem_free(ctx, rep);
    return st;
}

sa1_status sa1_character_skin_frame(sa1_context *ctx, sa1_character_id id, sa1_skin_frame_info *out)
{
    sa1k_char *sc;
    if (ctx == NULL || out == NULL || out->struct_size < 2u * sizeof(uint32_t)) {
        return SA1_ERR_INVALID_ARGUMENT;
    }
    if (sa1w_character_peek(ctx, id, NULL, NULL, NULL) != SA1_OK) {
        return SA1_ERR_NOT_FOUND;
    }
    sc = sa1k_char_of(ctx, id);
    if (sc == NULL || sc->fc == NULL) {
        return sa1_refuse(ctx, SA1_ERR_UNSUPPORTED, SA1_LOG_DEBUG, "sa1_character_skin_frame: character %d wears no skin from files", (int)id);
    }
    if (sc->fc->fr_n == 0u) {
        return sa1_refuse(ctx, SA1_ERR_NOT_FOUND, SA1_LOG_DEBUG, "sa1_character_skin_frame: character %d has drawn no pair yet", (int)id);
    }
    sk_file_frame_info(sc->fc, out);
    return SA1_OK;
}

/* ---- tests (sa1_skin_file.h) ---- */
const sk_file *sa1k_test_file(const sa1k_char *sc)
{
    return sc != NULL ? sc->q->file : NULL;
}

sk_fchar *sa1k_test_fchar(const sa1k_char *sc)
{
    return sc != NULL ? sc->fc : NULL;
}

const sk_file *sa1k_test_file_of(const sa1_context *ctx, const char *id)
{
    char ident[256];
    const sa1k_state *q;
    int n = snprintf(ident, sizeof ident, "id:%s", id != NULL ? id : "");
    if (n <= 0 || (size_t)n >= sizeof ident) {
        return NULL;
    }
    q = sk_find(ctx, ident);
    return q != NULL ? q->file : NULL;
}

int32_t sa1k_test_file_pose(sa1_context *ctx, const sa1k_char *sc, double (*D)[12], uint32_t max_nodes)
{
    sk_view v;
    if (sc == NULL || sc->fc == NULL) {
        return -1;
    }
    sk_view_of(sc, &v);
    return sk_file_test_pose(ctx, sc->q->file, sc->fc, &v, &ctx->chars[SA1_CHAR_SONIC], D, max_nodes);
}
