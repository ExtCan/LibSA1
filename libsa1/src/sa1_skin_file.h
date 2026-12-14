/*
 * sa1_skin_file.h - a skin from files: its state, its trees, and the hooks beta 1c fills (lane r1b-lib of 1.0.0-beta1b; sadc docs/research/gsa1_100_skins.md 3.3-3.8,
 * 3.11 with Review 2, and the owner's answers 37-42 of rounds plan 14.1br). Internal: not part of the public API (libsa1.h "skins from files" is).
 *
 * FROZEN at the marker r1b-lib-internal.done (2026-11-09). A later need is a new function or a member at the end of a struct, never an edit of what is here.
 *
 * Who calls what. sa1_skin.c keeps the list of loaded skins, the slots and the archives (sa1k_state, one per skin, disc or file) and the wearers (sa1k_char);
 * for a file skin its sa1k_state carries a `struct sk_file` and every wearer a `struct sk_fchar`, and each export of sa1_skin.h that a file skin reaches either
 * begins with `if (q->file)` and goes to its sk_file_* twin below, or reads only fields a file skin fills (gsa1_100_skins.md 3.3 [RS.1]). sa1_skin_file.c
 * parses through sa1_mdlfile.h (lane r1b-fmt), resolves the pictures through sa1_skin_pics.h (r1b-pics) and stitches through sa1_skin_stitch.h (r1b-stitch).
 *
 * THE ADDRESS WINDOWS (SK3 as fixed by RS.3). Every file a skin keeps is relocated (sa1m_relocate) into its slot's window of 8 MiB, in guest segments no world
 * maps: 0x10, 0x11, 0x12, 0x14, 0x15, 0x16, 0x17, 0x19 (two halves each), inside s_read's 0x1FFFFFFF mask and outside the Dreamcast's RAM (segment 0x0C) where
 * every world model, Metal's and Mecha's live, the collision segments 0x08-0x0B, 0x13 (SA1G_SEG_NEGTRAP), 0x18 (SA1G_SEG_EXT), 0x1D (SA1G_SEG_STACK) and the
 * host function images at 0x1F000000. So no part of two skins, and no world model, ever share a masked address: the 60 Hz interpolation (sa1k_part_mesh) and
 * the stitch tell them apart by it.
 *
 * WHAT BETA 1B DRAWS: the BODY (or the CURLED file with meshes in the world's curled rows, else the BODY there), the HEAD at node 22 only for a BODY without a head
 * mesh, the BALL in place of the world's spin ball (none: the base's own ball, as the game draws it), the glow shells of the drawn parts (D6), the stitch (D13),
 * the plant (D9). THE HOOKS BETA 1C FILLS are sk_file_hooks below: every member NULL in beta 1b (sk_file_hooks_none), so a file skin's pair is never Super, its
 * upgrades show as its plain parts, its AURA file is not drawn and its quills stay as the model has them. Each hook's place in the pair is named at its member.
 *
 * Threads: sk_file_load / _check / _pictures on the game thread (sa1_skin_check, sa1_skin_preload, sa1_skin_pictures, the first wear); a loaded sk_file is
 * read only afterwards, so any number of wearers (characters, followers, Character Select) run sk_file_step / _append / _frame on their own threads, each with
 * its own sk_fchar.
 */
#ifndef SA1_SKIN_FILE_H
#define SA1_SKIN_FILE_H

#include "sa1_internal.h"
#include "sa1_capture.h"
#include "sa1_skin.h"
#include "sa1_skin_stitch.h"

#define SK_FILE_WINDOW_SIZE  0x00800000u    /* SA1_SKIN_FILE_MAX_TOTAL */
#define SK_FILE_NODES_MAX    256u           /* a tree's nodes (the parser's ceiling) */
/* the window of slot 0..15: 16 windows of 8 MiB in segments 0x10, 0x11, 0x12, 0x14, 0x15, 0x16, 0x17, 0x19 (two halves each). SF12 checks them */
uint32_t sk_file_base(uint32_t slot);
#define SA1K_FILE_BASE(slot) sk_file_base(slot)

/* the trees a file skin keeps (beta 1b: the drawn roles; the Super, upgrade and aura trees are told and reported, and kept from beta 1c) */
#define SK_TREE_BODY    0u
#define SK_TREE_CURLED  1u      /* the CURLED file when it has meshes */
#define SK_TREE_BALL    2u
#define SK_TREE_HEAD    3u      /* the HEAD file, kept only for a BODY without a head mesh */
#define SK_TREES        4u
/* (added after the freeze; 1.0.0-beta2 lane b2-1c-lib, plan100b2/1c D-1c-5 / D-1c-6) the extra trees a file skin keeps from beta 1c (sk_file.xtree, have_xtree):
   relocated into the slot's window after the beta 1b trees, each with its glow shells; SUPER_BODY with its own stitch tables (beta 1b2's rules). The HEAD file is
   kept here always (the quills' original), besides SK_TREE_HEAD's copy for a BODY without a head mesh. A record of the 60 Hz frames names an extra tree as
   SK_FR_XTREE(x) */
#define SK_XT_SUPER_BODY 0u
#define SK_XT_SUPER_BALL 1u
#define SK_XT_AURA       2u
#define SK_XT_RING       3u
#define SK_XT_SHOE_R     4u
#define SK_XT_SHOE_L     5u
#define SK_XT_HEAD       6u
#define SK_XTREES        7u
#define SK_FR_XTREE(x)   ((int32_t)SK_TREES + (int32_t)(x))

typedef struct sk_node {
    int32_t parent;             /* -1: the root */
    uint32_t depth;
    uint32_t flags;             /* SA1_EVAL_* as stored; UNIT_POS, UNIT_ANG and UNIT_SCL are never read (0.3 item 1) */
    double off[3];              /* every stored offset */
    int32_t ang[3];             /* BAMS, every stored angle */
    double scl[3];              /* every stored scale (an axis under 1e-6 counts as zero: 3.5 rule 6) */
    uint32_t model;             /* relocated guest address of its model, 0: none */
    uint8_t drawn;              /* 3.5 rule 5: a model, no HIDE, no zero scale axis here or above, no BREAK above (and not left out by a cap) */
    uint8_t why;                /* SK_NODE_* when it has a model and is not drawn */
    uint16_t part;              /* its index among the tree's drawn parts, 0xFFFF: none */
} sk_node;
#define SK_NODE_HIDE     1u
#define SK_NODE_ZERO     2u     /* a zero scale axis here or above */
#define SK_NODE_BREAK    3u     /* under a BREAK node */
#define SK_NODE_CELL     4u     /* [RS2.7] more than SA1_SKIN_CELL_POINTS_MAX drawn points in one 0.02-unit cell */
#define SK_NODE_FAR      5u     /* [RS2.12] its rest reaches past 10,000 units */

typedef struct sk_tree {
    uint32_t role;              /* SA1_SKIN_ROLE_* */
    uint32_t file;              /* the host's file index */
    uint32_t num_nodes;
    sk_node *nodes;
    double (*rest_r)[9];        /* rot(W0_F(i)): the product of the nodes' own rotations from their BAMS angles down the tree, scales left out (3.5 rule 5) */
    double (*rest_s)[3];        /* the scale it carries: the product of the scales down the tree, axis by axis */
    double (*rest_m)[12];       /* the rest model-space matrix it is drawn with (rotation, scale, every offset), for the stitch and the measures */
    uint32_t num_parts;         /* drawn parts, in node order */
    uint16_t *part_node;
    const uint8_t **part_pts;   /* per part: its points in the block (12 bytes each), part_np of them; its normals (NULL: none) */
    const uint8_t **part_nrm;
    uint32_t *part_np;
    uint32_t points, triangles; /* as drawn */
    /* the glow shells (D6): per part three shells of its points, then its unit normals, in one block */
    uint8_t *glow;
    const uint8_t **glow_pts;   /* per part: 3 x np x 12 bytes */
    const uint8_t **glow_nrm;
    uint8_t *glow_mats;         /* the aura's material (sa1_skin.c's), as many as the largest part asks */
    uint32_t glow_bytes;
    /* the stitch (D13): built at load, read by every wearer */
    sk_stitch_in st_in;
    sk_stitch st;
    int32_t st_ok;
    /* (members added after the freeze, at the end) the stitch input's own arrays: the parent list as int16, each part's rest matrix; the glow shells' input */
    int16_t *st_parent;
    double (*st_rest)[12];
    sk_stitch_in st_glow[3];
    uint32_t block_off;             /* where its file's image sits in sk_file.block */
    const uint8_t **st_glow_pts;    /* the shells' input: shell s, part p at [s * num_parts + p] */
} sk_tree;

/* A base tree (the disc's own, read from the charset at load): the body (SK_BT_BODY) or the curled body (SK_BT_CURLED, 74 nodes for Sonic) */
#define SK_BT_BODY      0u
#define SK_BT_CURLED    1u
#define SK_BTREES       2u
#define SK_BT_NODES     (SA1K_NODES + 1u)
typedef struct sk_btree {
    int32_t obj;                            /* charset object, -1: none */
    uint32_t n;                             /* its nodes */
    uint32_t shape;                         /* sa1m_shape of its parent list */
    int32_t parent[SK_BT_NODES];
    int32_t view[SK_BT_NODES];              /* the view's node holding this node's drawn matrix (the body: itself; the curled body: node - 1), -1: none */
    int32_t model[SK_BT_NODES];             /* its model (sa1_charset.models), -1: none */
    double rest_r[SK_BT_NODES][9];          /* rot(W0_S(n)), model space */
    double rest_t[SK_BT_NODES][3];
    double off[SK_BT_NODES][3];             /* its stored offsets */
    /* 3.5 1 (a), the frame table: the drawn node whose frame this node always has (no node between them is ever angle- or scale-keyed by a loaded row of the
       tree), -1: none; 1 (b): the nearest meshed node below it, -1: none */
    int32_t frame_of[SK_BT_NODES];
    int32_t below[SK_BT_NODES];
    uint8_t keyed[SK_BT_NODES];             /* angle- or scale-keyed by a loaded row of the tree */
    int32_t anchor, anchor_parent;          /* its shallowest meshed node (Sonic's body: 10) and that node's parent (1) */
    uint32_t meshed;                        /* nodes with a model (Sonic's body: 28) */
} sk_btree;

/* What a pair of the world showed, as sa1_skin.c's note gave it (a view into the wearer's sa1k_char, valid for the call) */
typedef struct sk_view {
    const uint8_t *have;            /* SA1K_NODES: the node's matrix was drawn this pair (or posed by the CPU pose) */
    const double (*mtx)[12];        /* SA1K_NODES: the world's drawn matrix of Sonic's node (SA1 space) */
    const uint8_t *has_fix;         /* RM.2's rest fix (the worn shoes), per node */
    const double (*fix)[9];
    const sa1_draw_state *ds;       /* the torso's draw state; have_ds 0: the renderer's plain one */
    int32_t have_ds;
    const sa1k_drive *drive;        /* what the display drew (row -1: nothing known) */
    const float (*glow_cmat)[4];    /* the game's aura passes this pair, glow_n of them */
    int32_t glow_n;
    uint32_t anim;                  /* SA1_COPT_SKIN_ANIM */
    uint32_t slot;
    const char *ident;
    double up[3];                   /* Sonic's up axis this pair (SA1 space; the drawn root's, else 0, 1, 0) */
    int32_t have_up;                /* 1: from the drawn root */
    /* (members added after the freeze, at the end; 1.0.0-beta2 lane b2-1c-lib, plan100b2/1c D-1c-6) what beta 1c's hooks read; all valid for the call only.
       sk_view_of fills them for every file skin; a hook may pass its own copy of the view (its own mtx / have table, glow_how, glow_rgb) to the functions at
       the end of this header */
    sa1_capture *cap;               /* the pair's capture, reads only (sa1_capture_read, sa1_capture_get_stats); NULL: none yet (the CPU pose before any pair) */
    const uint32_t *live_model;     /* SA1K_NODES: the world's live model (physical) at each node of Sonic's body tree this pair (RM.1's walk), 0: none */
    const uint8_t *super_node;      /* SA1K_NODES: 1: the node's matrix in mtx came from a model of the world's Super tree (0x0C909D2C) or the CPU pose of the
                                       base's Super object (sk_file.super_obj) */
    int32_t super_torso;            /* node 10 (the torso) was drawn from the Super tree this pair: a Super pair (gsa1_100_skins.md 3.12.4) */
    int32_t super_ball;             /* the ball noted this pair (sk_fchar.ball_m, ball_ds) is the world's Super ball (0x0C90BD04), the skin keeping a SUPER_BALL */
    int32_t super_gold;             /* sa1_capture_stats.super_gold of the pair: the golden Light Speed charge (the General look with SA1_SUPOPT_LSD_GOLD) */
    uint32_t player;                /* the wearer's player number in its world (0: every wearer's world has its character as player 0) */
    const double (*glow_m)[12];     /* glow_n entries: the matrix of each game aura pass's first draw this pair (D16: E_p = m_p(n) * m_0(n)^-1), SA1 space */
    const uint32_t *glow_model;     /* glow_n entries: that draw's model (physical), 0: none */
    uint32_t glow_how;              /* SK_GLOW_* for the shells and the aura file's passes (D-1c-4); sk_view_of: 0 (beta 1b2's colours) */
    const double *glow_rgb;         /* 3 values 0..1 in place of the skin's glow_rgb (a Super pair's super_glow, the owner's answer 52); NULL: the skin's */
} sk_view;

/* THE HOOKS BETA 1C FILLS (1.0.0-beta1c, lanes r1c-super and r1c-parts; gsa1_100_skins.md 3.12, 3.15). Every member is NULL in beta 1b (sk_file_hooks_none):
 * the place each is called from is fixed here so beta 1c adds its file and points sk_file.hooks at its table, editing nothing of beta 1b's code. */
struct sk_file;
struct sk_fchar;
typedef struct sk_file_hooks {
    /* 3.12.4: called at the top of each append; nonzero: this pair's torso was drawn from the world's Super tree, and the hook drew the SUPER_BODY / SUPER_BALL
       (or a fallback) into b itself. NULL (beta 1b): never a Super pair (a file skin's world is never Super capable) */
    int (*super_pair)(sa1_context *ctx, const struct sk_file *f, struct sk_fchar *fc, const sk_view *v, const sa1_charset *cs, sa1_meshbuf *b);
    /* 3.15.1 R-U1 / R-U2: called after the BODY's pose, before its parts are emitted; may replace parts at the upgrades' swap points (shown[] per part:
       0 plain, 1 its own piece, 2 the game's). NULL (beta 1b): the plain parts, whatever the world shows.
       (r1b-fix-lib) Called from sk_file_append, BODY pairs only, after the plant and before sk_emit_tree, with shown[] (num_parts of the BODY) zeroed; its
       answer is the frame read-out's upg_shown. sk_emit_tree leaves out every part whose shown[] is not 0 (and the stitch treats it as not drawn); the
       pieces that take their place are drawn by `pieces` (the member at this table's end) */
    uint32_t (*upgrades)(const struct sk_file *f, struct sk_fchar *fc, const sk_view *v, uint8_t *shown);
    /* 3.15.2 D16: in the game's aura passes, the AURA file in place of the shells; returns 1 when it drew. NULL (beta 1b): the shells (D6) */
    int (*aura)(sa1_context *ctx, const struct sk_file *f, struct sk_fchar *fc, const sk_view *v, sa1_meshbuf *b);
    /* 3.15.3 D17 (SA1_SKIN_ANIM_QUILLS, off by default: the owner's answer 38): the head copy's points this pair. NULL (beta 1b): the head as the model has it.
       (r1b-fix-lib) Called from sk_emit_tree for the BODY's part at node 22 and from sk_file_append for the HEAD file (the head copy is the HEAD file, else
       node 22): an answer that is not NULL with *np equal to the part's point count holds np points then np normals (12 bytes each, the part's own model
       space) and is drawn in place of the model's, not stitched (the seal after it still closes the neck); NULL or another count: the model's points */
    const uint8_t *(*quills)(const struct sk_file *f, struct sk_fchar *fc, const sk_view *v, uint32_t *np);
    /* (member added after the freeze, at the end; r1b-fix-lib) 3.15.1 R-U2's pieces: called from sk_file_append right after the BODY's parts (and before
       the HEAD file and the BALL), with the BODY's draw matrices D (per node, the plant included) and the shown[] the upgrades hook filled, to draw the
       pieces in place of the parts it left out. NULL (beta 1b; and while upgrades is NULL it is never called) */
    sa1_status (*pieces)(sa1_context *ctx, const struct sk_file *f, struct sk_fchar *fc, const sk_view *v, const double (*D)[12], const uint8_t *shown,
                         const sa1_draw_state *ds, sa1_meshbuf *b);
} sk_file_hooks;
extern const sk_file_hooks sk_file_hooks_none;

/* One loaded file skin (sk_file_load's), held by its sa1k_state */
typedef struct sk_file {
    uint32_t slot, base;            /* the slot's window (SA1K_FILE_BASE) */
    uint8_t *block;                 /* every kept file's relocated image, at base + off */
    uint32_t block_size;
    double scale;                   /* sa1_skin_desc.scale (0: 1) */
    double glow_rgb[3], glow_inflate;
    sk_tree tree[SK_TREES];
    int32_t have_tree[SK_TREES];
    sk_btree bt[SK_BTREES];                 /* the base's body and curled body, as the disc has them */
    double ball_rest_inv[12];               /* inv(W0) of the base's ball model (Sonic's: the identity) */
    int32_t ball_obj;                       /* the base's ball object (charset index), -1: none */
    uint32_t curled_models[SA1K_NODES + 1u];    /* the base's curled body's models (physical): a draw of one makes a curled pair */
    uint32_t num_curled_models;
    struct sa1k_pics *pics;                 /* the pictures (sa1_skin_pics.h), NULL: none made yet (every number untextured) */
    uint32_t generation;
    const sk_file_hooks *hooks;             /* &sk_file_hooks_none in beta 1b */
    sa1_skin_report rep;                    /* the load's report, kept for a later sa1_skin_preload of the same id (and the frame read-out's counts) */
    uint32_t wearers;                       /* characters, followers and Character Select slots wearing it (sa1_skin_release) */
    /* (members added after the freeze, at the end) the texture numbers the drawn parts use, per set (sa1k_pics_need.used without the HUD bit), for a re-make */
    uint8_t pic_used[SA1_SKIN_SETS][32];
    /* (members added after the freeze, at the end; 1.0.0-beta2 lane b2-1c-lib, plan100b2/1c D-1c-5 / D-1c-6) the extra trees (SK_XT_*; none kept when they would
       pass the window: xtrees_dropped, the skin wearable and never Super), the two lanes' load answers, the base's Super parts from the charset */
    sk_tree xtree[SK_XTREES];
    int32_t have_xtree[SK_XTREES];
    struct sk_super *sx;            /* b2-1c-super's load answer (sa1_skin_super.h), NULL: none */
    struct sk_parts *px;            /* b2-1c-parts' load answer (sa1_skin_parts.h), NULL: none */
    int32_t super_obj;              /* the base's Super body object (charset index; the world's tree at 0x0C909D2C), -1: not loaded (no SA1_LOAD_SUPER_FORMS) */
    int32_t super_ball_obj;         /* the base's Super ball object (0x0C90BD04), -1: none */
    uint32_t super_ball_model;      /* its model (physical), 0: none */
    uint32_t upgrades;              /* sa1_skin_file_desc.upgrades as handed (SA1_SKIN_UPGRADES_*) */
    double super_glow_rgb[3];       /* the owner's answer 52 (skin.ini super_glow, sa1_skin_file_desc.super_glow_rgb), 0..1: the glow while Super */
    int32_t have_super_glow;        /* 1: handed (a value above 0); 0: the Super form's own glow (the default) */
    uint32_t xtrees_dropped;        /* 1: D-1c-5's extra trees would have passed the slot's window: none kept (one line) */
} sk_file;

/* (added after the freeze, 1.0.0-beta1b2 lane jit-plant, repaired by fix-plant; sadc docs/research/gsa1_100_jitter.md 4.2 with its Review R.3 HIGH 1-2 and the owner's
   answers 44-45) D9 SMOOTHED: the shift S along up of one wearer (a file skin's sk_fchar and Mecha Sonic's sa1k_char each hold one), once a pair, toward the pair's
   target T. Events (never |T - S| in a steady row: the Review's HIGH 2):
   - SK_PLANT_EV_HARD: S takes T at once: the wearer's first drawn pair, and the drawn root leaving its own course by more than SK_PLANT_JUMP units in one pair
     (the distance from where its last step would have put it: a respawn, a teleport; Sonic at a sprint moves 11 units a pair); (b1b2-finish) and a file skin without
     a BALL of its own coming out of the base's own ball standing (sk_fchar.base_ball_last, SK_PLANT_COME_STILL): nothing of the skin was drawn in the ball;
   - SK_PLANT_EV_SOFT: S is this pair exactly the shift the figure was last drawn with (sk_plant.from, set by the caller: a file skin's ball carries the body's
     last shift and eases it to 0 over its pairs, sk_fchar.ball_s; Mecha's last shift at his landing), and from the next pair on follows T (SK_PLANT_EVENT_PAIRS
     pairs at SK_PLANT_EVENT_GAIN, the floor style, or SK_PLANT_SOFT_GAIN_SKIN, without the band, which would be a step): a file skin's pair after one without the
     body (the ball, the hit blink), a change of tree, a landing of a floor mode (the floor rule's share back at once). So neither the body going into the ball nor
     coming out of it takes a step of the plant's own (beta1b2's first follower took T at once there: the made long legs' z 1.4-1.9 x NO_PLANT in a jump and a spin
     dash, MEASURED by skinfile_test JF1). Mecha Sonic's pair after one without his body (the world's ball, drawn as the world puts it) takes T at once: his
     spin dash's end was rougher eased (MEASURED, skin_test JS1).
   Otherwise, by the caller's style (sk_plant.style):
   - SK_PLANT_STYLE_SKIN (a file skin's default, the owner's answer 44: feet like Sonic's own, never snapped to the floor, the size corrected only): two first-order
     stages A += g (T - A); S += g (A - S) (g = SK_PLANT_GAIN moving, SK_PLANT_STILL_GAIN_SKIN at a stand), so a step h in T reaches S with no step of its own;
     then S within SK_PLANT_BAND_SKIN of T (the plan's "smoothness wins up to max 0.75" of GC: a guard only, no shape the plant can follow meets it);
   - SK_PLANT_STYLE_FLOOR (Mecha Sonic, and a file skin with SA1_SKIN_ANIM_PLANT_FLOOR; the owner's answer 45: on the floor at each step, smooth between steps,
     never worse than plain Sonic's feet): the same two stages at SK_PLANT_GAIN_FLOOR (SK_PLANT_STILL_GAIN at a stand) are an anchor; S makes the drawn height
     zc + S go on as the last two pairs' did (damped by SK_PLANT_HYB_D) and is pulled the share SK_PLANT_HYB_K of the way to the anchor (all of it at a stand);
     then S within [T - SK_PLANT_BAND_SINK, T + SK_PLANT_BAND_FLOAT] (the lowest point at every step at most that far under / over the floor rule's place).
   MEASURED (skin_test JS1 / JS2, skinfile_test JF1 / JF2, 60-165 Hz and U; fix-plant's notes): the lane's two stages alone at g 0.4 left Mecha 0.45-0.50 over the
   floor (p95 at the steps, max 0.82) and floating +0.47 after a stop; a band on them alone made a walk 1.2-1.7 x NO_PLANT's height jerk; the floor style keeps every
   moving row at most 1.05 x NO_PLANT's with the lowest point in the band at every step. Deterministic: no clock, no rand; the character's own thread */
#define SK_PLANT_GAIN   0.4         /* g, a pair, of each stage, SK_PLANT_STYLE_SKIN moving (gsa1_100_jitter.md 4.2: tuned in [0.25, 0.6] by skinfile_test JF1 / JF2) */
#define SK_PLANT_STILL_GAIN_SKIN 0.25   /* ... at a stand (and as the root starts: a made body's stand-to-walk change of T, 1.1 units in 4 pairs, made its walk
                                           1.12 x NO_PLANT through Garry's Mod's LuaJIT at 0.4 and 1.02 at 0.25, MEASURED by fix-plant's probe) */
#define SK_PLANT_GAIN_FLOOR  0.3    /* g of the floor style's anchor while moving (skin_test JS1 / JS2: in [0.25, 0.6]) */
#define SK_PLANT_STILL_GAIN  0.6    /* ... at a stand (the drawn root still): a stop settles on the floor in a few pairs */
#define SK_PLANT_STILL  0.02        /* units of the drawn root a pair: under it the root stands (stillness 1) */
#define SK_PLANT_MOVING 0.15        /* ... from it the root moves (stillness 0; a walk is 0.2 a pair); a smoothstep between */
#define SK_PLANT_HYB_D  0.5         /* the floor style: the share of the drawn height's last step it goes on with */
#define SK_PLANT_HYB_K  0.35        /* the floor style: the share of the way to the anchor each pair while moving (1 at a stand) */
#define SK_PLANT_BAND_SKIN   0.75   /* SK_PLANT_STYLE_SKIN: |S - T| at most this at every pair (GC's fallback max) */
#define SK_PLANT_BAND_FLOAT  0.30   /* the floor style: the lowest point at most this over the floor rule's place at a step (GC: p95 0.35, max 0.60) */
#define SK_PLANT_BAND_SINK   0.35   /* ... and at most this under it */
#define SK_PLANT_STYLE_SKIN  0
#define SK_PLANT_STYLE_FLOOR 1
#define SK_PLANT_EV_NONE     0
#define SK_PLANT_EV_SOFT     1
#define SK_PLANT_EV_HARD     2
#define SK_PLANT_JUMP   4.0         /* units of the drawn root off its course in one pair */
#define SK_PLANT_EVENT_GAIN  0.5    /* g of the floor style for the SK_PLANT_EVENT_PAIRS pairs after an event (a landing settling into a stand): the event's own motion masks
                                       it, and no float stays behind it (JS2: back on the floor within 6 pairs; 0.8 kinked a spin dash's end, MEASURED) */
#define SK_PLANT_SOFT_GAIN_SKIN 0.5  /* ... and of SK_PLANT_STYLE_SKIN after SK_PLANT_EV_SOFT (the body out of the ball: from the ball's shift on; 0.4 left a 0.9-unit size correction
                                       0.11 off on average through a landing, 0.6 made a spin dash's end 1.13 x NO_PLANT, skinfile_test JF1 / JF2) */
#define SK_PLANT_EVENT_PAIRS 8u
#define SK_PLANT_EV_BAND_DECAY 0.5  /* (b1b2-finish) sk_plant.ev_ex's share kept each pair after an event */
#define SK_PLANT_COME_STILL 0.075   /* (b1b2-finish) units a game step (playerwk.spd.x): under it a file skin without its own BALL comes out of the base's ball standing,
                                       and takes T at once (its lowest point on Sonic's own at once: MEASURED on the real path, eased from the shift before the jump it
                                       rose 0.47-0.60 units over 6 pairs after every landing; nothing of the skin was drawn in the ball, so no step is seen). Half of
                                       SK_PLANT_MOVING, which is a pair's */
#define SK_PLANT_ENV    16u         /* tests only (mode 2): the pairs of the envelope target's window */
typedef struct sk_plant {
    double a, s;                    /* the two stages' first, and S (the shift of every style) */
    int32_t have;                   /* 0: the next pair takes its target at once */
    int32_t root_have;              /* the roots known: 0, 1 (root), 2 (root and step) */
    double root[3];                 /* the last pair's drawn root (SA1 space) */
    double step[3];                 /* the last pair's step of it */
    uint32_t resets;                /* pairs that took their target at once (SK_PLANT_EV_HARD; the tests count them by row) */
    int32_t reset_last;             /* 1: the last pair did */
    double gain;                    /* tests: 0 is libsa1's (mode 1: 0.2) */
    int32_t mode;                   /* tests: 0 libsa1's (the caller's style); 1 an alpha-beta tracker (S + V predicted, r = T - S - V; S = S + V + g r, V += g^2 / (2 - g) r);
                                       2 the envelope (the largest of the last SK_PLANT_ENV targets: contact once a stride, the Review's R.3 HIGH 1 alternative), then
                                       the two stages; 3 the lane's first follower (the two stages at SK_PLANT_GAIN alone: no band, no floor style, T at once on
                                       every event) */
    double env[SK_PLANT_ENV];
    uint32_t env_n;
    double v;                       /* mode 1: the target's step, a pair */
    uint32_t after;                 /* pairs left at SK_PLANT_EVENT_GAIN after the last event */
    /* (fix-plant) */
    int32_t style;                  /* the caller's, before the call: SK_PLANT_STYLE_* */
    double zc;                      /* the caller's, before the call: the pose's height this pair (its points' mean along up) before the shift */
    int32_t zc_ok;
    double from;                    /* the caller's, before an SK_PLANT_EV_SOFT call: the shift the figure was last drawn with */
    double z1, z2;                  /* the drawn height (zc + S) of the last two pairs */
    double lp;                      /* the two stages' own S (the floor style's anchor) */
    double still;                   /* this pair's stillness, 0 to 1 */
    uint32_t clips;                 /* pairs the band moved S */
    uint32_t softs;                 /* SK_PLANT_EV_SOFT events */
    int32_t tune_band;              /* tests: 1 tune_lo / tune_hi replace libsa1's band */
    double tune_lo, tune_hi;
    double zd, zk;                  /* tests: the floor style's SK_PLANT_HYB_D / _K (0: libsa1's) */
    double tune_still;              /* tests: the stand's gain (0: libsa1's) */
    /* (b1b2-finish) a file skin's floor style (PLANT_FLOOR) keeps the band in an event's pairs (SK_PLANT_EVENT_PAIRS), widened by ev_ex: how far the event's
       shift lay outside the band, halved each pair (SK_PLANT_EV_BAND_DECAY), so no clamp is a step and no float stays behind a landing (MEASURED on the real path:
       the band off for 8 pairs after a short drop let the lowest point stand +0.79..+0.97 over the floor at a game step). 0 (Mecha Sonic, every other caller):
       the band off in an event's pairs, as fix-plant had it */
    int32_t ev_band;
    double ev_ex;
} sk_plant;
/* one pair: target t; root the drawn root (NULL: the pair had none); ev: the caller's event (SK_PLANT_EV_*; a jump of the root makes it HARD). Returns S */
double sk_plant_follow(sk_plant *pl, double t, const float *root, int ev);
/* the shift is not applied this pair (NO_PLANT, nothing to measure): the next pair that plants takes its target at once */
void sk_plant_clear(sk_plant *pl);

/* One wearer of a file skin (sa1k_char's) */
typedef struct sk_fchar {
    sa1_instance inst;              /* the private evaluation of the drawn row (3.5 1 (b)) */
    int32_t inst_ok;
    int32_t ball_have;              /* the world's ball was drawn this pair: its matrix, its draw state */
    double ball_m[12];
    sa1_draw_state ball_ds;
    double rel[SA1K_NODES][9];      /* the last steady pair's relative turns of the (b) joints, for a link (D12) */
    int32_t rel_ref[SA1K_NODES];
    int32_t rel_have;
    float cw;                       /* beta 1a's floor rule's share (D9) */
    int32_t last_drew;
    uint8_t *scratch;               /* the stitch's per-wearer copy */
    uint32_t scratch_bytes;
    /* the last pair, for sa1_character_skin_frame and the 60 Hz frames */
    sa1_skin_frame_info frame;
    uint32_t pairs;
    const sa1_meshbuf *fr_buf[2];
    uint32_t fr_nv[2], fr_n;
    uint32_t fr_v0[2][SK_TREES][256];       /* per tree and part: the first vertex emitted this pair, SK_STITCH_NOT_DRAWN: not */
    int32_t fr_tree[2];                     /* the tree drawn (SK_TREE_*), -1: none */
    int32_t said_stitch, said_frames, said_drawn;
    int32_t curled_pair;            /* the world drew its curled body this pair (a curled model noted, or the CPU pose of the curled object) */
    int32_t eval_obj, eval_mot;     /* the private evaluation's object and motion this pair (-1: none) */
    float eval_frame;
    uint32_t bad_pairs;             /* [RS2.12] parts left out of a pair for a non-finite or far pose */
    int32_t said_bad;
    /* (members added after the freeze, at the end) the 60 Hz frames: each record's up axis (SA1 space) and whether its pair had one; frames sealed and planted */
    double fr_up[2][3];
    int32_t fr_have_up[2];
    uint32_t frames_sealed, frames_planted;
    uint32_t fr_parts[2];           /* parts of the tree drawn in that record */
    double last_shift;
    int32_t last_row, last_steady, last_linking;    /* the drive of the last step (for the tests) */
    const sk_btree *rel_bt;         /* (unused: superseded by eval_bt) */
    int32_t eval_used;              /* the last pose: 1 the private evaluation agreed with the world's draw, 2 a link fitted between eval_old and eval_new, 0 neither */
    /* D12: the last agreeing pair's evaluated turns (model space) of every node of eval_bt, the new row's, the link's share */
    double eval_old[SK_BT_NODES][9], eval_new[SK_BT_NODES][9];
    int32_t eval_have;
    const sk_btree *eval_bt;
    double link_t;
    /* the pose's and the emit's scratch, here and not on the stack (a wearer's calls run on its character's thread, one at a time) */
    double sc_r[SK_BT_NODES][9], sc_d[SK_FILE_NODES_MAX][12], sc_dp[SK_FILE_NODES_MAX][12], sc_pos[SK_FILE_NODES_MAX][3], sc_rf[SK_FILE_NODES_MAX][9];
    uint8_t sc_known[SK_BT_NODES], sc_onp[SK_FILE_NODES_MAX], sc_drawn[SK_FILE_NODES_MAX];
    uint32_t sc_v0[SK_FILE_NODES_MAX], sc_gv0[SK_FILE_NODES_MAX];
    /* (members added after the freeze, at the end; r1b-fix-lib) D12's last agreeing pose kept per base tree (SK_BT_*): the body's is never lost to a curled or
       a ball pair, so a link after a jump is fitted from the body's own last pose (r1b-verify-lib V1). eval_old / eval_have / eval_bt above stay the last
       agreeing pose of either tree, for the tests' read-out */
    double eval_keep[SK_BTREES][SK_BT_NODES][9];
    int32_t eval_keep_have[SK_BTREES];
    uint8_t sc_shown[SK_FILE_NODES_MAX];    /* the upgrades hook's shown[] (beta 1c; all 0 in beta 1b) */
    uint32_t test_nan_part;                 /* tests only (SF3, RS2.12): part p + 1 has a NaN put into its first posed point; 0: none */
    /* (members added after the freeze, at the end; 1.0.0-beta1b2 lane jit-plant) D9 smoothed (sk_plant above): its state, the last pair's target T, whether the
       last append drew the body or the curled file (the tree, -1: neither); the 60 Hz frames' self-check line said */
    sk_plant pl;
    double last_target;
    int32_t pl_tree;
    int32_t said_frames_plant;
    float pl_cw;                            /* the floor rule's share at the last append (PLANT_FLOOR: a landing brings it back at once) */
    uint32_t frame_rims;                    /* (fix-plant) rim points the 60 Hz frames put on their held places (sk_stitch_rims_frame), for the tests */
    double ball_a, ball_s;                  /* (fix-plant) the shift the BALL is drawn with: the body's last, eased to 0 in two stages over the ball's pairs (SK_PLANT_EV_SOFT) */
    int32_t ball_from_body;                 /* 1: the last append drew the body (the ball's next pair starts from its shift) */
    int32_t ball_last;                      /* 1: the last append drew the ball and not the body (the body's next pair goes on from ball_s) */
    /* (b1b2-finish) a skin without its own BALL: the world drew the base's own ball this pair (sa1k_note_ball), and the last append drew none of the skin while it did */
    int32_t base_ball, base_ball_last;
    /* (members added after the freeze, at the end; 1.0.0-beta2 lane b2-1c-lib, plan100b2/1c D-1c-6) the two lanes' per-wearer state; the Super pair's marks; the
       60 Hz record of an extra tree (fr_tree SK_FR_XTREE(x): its parts' first vertices) */
    struct sk_super_char *sxc;      /* b2-1c-super's (sa1_skin_super.h), NULL: none */
    struct sk_parts_char *pxc;      /* b2-1c-parts' (sa1_skin_parts.h), NULL: none */
    int32_t super_last;             /* 1: the last append was a Super pair (sa1k_trail_on answers 0 from it: D-1c-4) */
    int32_t super_ball_have;        /* the ball noted this pair (ball_m, ball_ds) is the world's Super ball */
    uint32_t fr_xv0[2][256];
    int32_t aura_drew;              /* the aura hook drew this append's aura passes (then no shell of the HEAD file either) */
} sk_fchar;

/* ---- the load (sa1_skin_file.c) ---- */
/* sa1_skin_check (keep 0: nothing kept, *out NULL) and the load of sa1k_load / sa1_skin_preload (keep 1: *out the new skin for `slot`). rep may be NULL.
   Every refusal goes through sa1_fail with the reason (numbers and the host's file names only) and rep->fault */
sa1_status sk_file_load(sa1_context *ctx, const sa1_skin_desc *d, uint32_t slot, int keep, sa1_skin_report *rep, sk_file **out);
void sk_file_free(sa1_context *ctx, sk_file *f);
/* T10: the pictures again from d->file's pics (num_files 0), in place */
sa1_status sk_file_pictures(sa1_context *ctx, sk_file *f, const sa1_skin_desc *d, sa1_skin_report *rep);
/* what sa1k_archive answers for the skin's archive; the resolve and alpha of its parts */
const sa1_archive *sk_file_archive(const sk_file *f);

/* ---- the wearer (sa1_skin_file.c; called from sa1_skin.c's exports) ---- */
sa1_status sk_fchar_new(sa1_context *ctx, const sk_file *f, sk_fchar **out);
void sk_fchar_free(sa1_context *ctx, sk_fchar *fc);
/* sa1k_note_ball: 0 for a skin with a BALL (the capture then notes the world's ball through sa1k_note_draw and drops it), else the base's ball test */
int sk_file_note_ball(const sk_file *f, uint32_t model, uint32_t base_ball);
/* sa1k_note_draw: the world's ball model (the base's) noted: its matrix and draw state for the BALL (1: taken, the caller notes nothing else) */
int sk_file_note_draw(const sk_file *f, sk_fchar *fc, uint32_t model, uint32_t base_ball, const double m[12], const sa1_draw_state *ds);
/* sa1k_note_begin's start of a pair */
void sk_file_note_begin(sk_fchar *fc);
/* 1: model is one of the base's curled body's models */
int sk_file_curled_model(const sk_file *f, uint32_t model);
/* a hidden pair or the time before the first pair: the CPU pose of `object` (node_mtx, plus t): the ball's matrix when it is the ball object; a curled pair
   when it is the curled object (sa1k_note_pose fills the body's table as for a disc skin) */
void sk_file_note_pose(const sk_file *f, sk_fchar *fc, const sa1_charset *cs, int32_t object, const float *node_mtx, const float t[3]);
/* once per captured pair */
void sk_file_step(sk_fchar *fc, const sk_view *v);
/* the parts of the pair into b */
sa1_status sk_file_append(sa1_context *ctx, const sk_file *f, sk_fchar *fc, const sk_view *v, const sa1_charset *cs, sa1_meshbuf *b);
/* the interpolation's question: Sonic's mesh node a part follows, -1: not a part of this skin */
int32_t sk_file_part_mesh(const sk_file *f, uint32_t model);
/* the 60 Hz frames: the stitch's seal between two pairs (sa1k_frame's twin; 1.0.0-beta1b2: no push of the plant any more) */
void sk_file_frame(sa1_context *ctx, const sk_file *f, sk_fchar *fc, uint32_t anim, const char *ident, const sa1_meshbuf *prev, const sa1_meshbuf *cur,
                   float alpha, float *vpos, float *vnrm);
/* sa1_character_skin_frame */
void sk_file_frame_info(const sk_fchar *fc, sa1_skin_frame_info *out);

/* ---- tests (tests/skinfile_test.c; sa1_skin.c) ---- */
const sk_file *sa1k_test_file(const sa1k_char *sc);
sk_fchar *sa1k_test_fchar(const sa1k_char *sc);
const sk_file *sa1k_test_file_of(const sa1_context *ctx, const char *id);
/* the last pair's draw matrices of the tree drawn (the plant left out): D[i] per file node (SA1 space); returns the tree (SK_TREE_*), -1: nothing drawn */
int32_t sa1k_test_file_pose(sa1_context *ctx, const sa1k_char *sc, double (*D)[12], uint32_t max_nodes);
int32_t sk_file_test_pose(sa1_context *ctx, const sk_file *f, sk_fchar *fc, const sk_view *v, const sa1_charset *cs, double (*D)[12], uint32_t max_nodes);

/* ==== 1.0.0-beta2: beta 1c's part (lane b2-1c-lib; sadc docs/research/gsa1_100_b2.md 4.3, build/research/plan100b2/1c/section.md D-1c-4 .. D-1c-6, gsa1_100_skins.md
 * 3.12, 3.15). New functions only (sa1_skin_file.c). b2-1c-super (sa1_skin_super.c) and b2-1c-parts (sa1_skin_parts.c) draw their pairs and pieces through these, so a
 * Super body, an aura file or a piece is posed, planted, stitched, shelled and coloured exactly as the BODY is. Each runs on the wearer's thread inside its append (the
 * hooks' calls); fc's scratch (sc_r, sc_known, sc_d, sc_dp, sc_drawn, sc_v0, sc_gv0, scratch) is theirs for the call: in a Super pair (the super_pair hook answered
 * nonzero) sk_file_append poses nothing of its own. The hooks may write fc->frame's beta 1c fields (upg_own_drawn, upg_game_drawn, upg_plain, aura_parts,
 * quills_*); sk_file_append clears fc->frame at the top of each append and sets super_pair itself. ==== */
#define SK_GLOW_GAME 1u     /* sk_view.glow_how: the passes' own colours, whatever the skin's glow_rgb or v->glow_rgb say (a Super pair without super_glow) */
#define SK_GLOW_GOLD 2u     /* ... then the capture's golden T2 (cap_gold_complement, sa1_capture.c) on the shells' corner colours (v->super_gold) */
/* the pose (3.5) of file tree t on base tree bi (SK_BT_*) from v's matrices (a hook's own copy of the view: b2-1c-super's Sonic-equivalent Super matrices; the
   Super body has Sonic's parent list, so its tree is posed against SK_BT_BODY). D: per node of t (SK_FILE_NODES_MAX rows; fc->sc_d may be passed). 0: nothing to
   draw (the anchor not drawn this pair, or t past SK_FILE_NODES_MAX nodes). Uses fc->sc_r / sc_known and D12's last pose of tree bi */
int sk_file_pose(sa1_context *ctx, const sk_file *f, sk_fchar *fc, const sk_tree *t, uint32_t bi, const sk_view *v, const sa1_charset *cs, double (*D)[12]);
/* the least of up . (W p) over charset object `object`'s models at v's matrices (node i at v->mtx[i]; the welds' destinations left out as sk_low_live does); object -1:
   base tree bi's own (the BODY's rule). 1e30: no model drawn */
double sk_file_low_live(const sk_file *f, uint32_t bi, int32_t object, const sk_view *v, const sa1_charset *cs);
/* D9 on D (the BODY's rule, sk_file_append's): T = live_low - the lowest point of t at D as the stitch draws it; floor 1: SA1_SKIN_ANIM_PLANT_FLOOR's floor rule may
   lower T in Sonic's rows on his feet (a Super pair in rows 130-134: 0); tree_id the tree drawn (SK_TREE_*, SK_FR_XTREE(x)): a change of it is D9's soft event (the
   Super switch). Moves every row of D along v->up, sets fc->last_shift / last_target / pl_cw and fc->frame.plant_*. Returns 1 when a shift was applied (NO_PLANT, no
   live_low or no point: 0, the follower cleared) */
int sk_file_plant(const sk_file *f, sk_fchar *fc, const sk_tree *t, int32_t tree_id, const sk_view *v, double live_low, int floor, double (*D)[12]);
/* the parts of t at D into b as sk_file_append draws the BODY's (sk_emit_tree): [RS2.12] left out when not finite, stitched (D13), the quills hook at node 22 of
   SK_TREE_BODY only, then the shells (D6) or the aura hook in the game's passes. set: SA1_SKIN_SET_BASE or _SUPER (the pictures); tree_id: the 60 Hz frames' record
   (fc->fr_tree of this append); shown: the upgrades hook's (NULL: none) */
sa1_status sk_file_emit(sa1_context *ctx, const sk_file *f, sk_fchar *fc, const sk_tree *t, int32_t tree_id, const double (*D)[12], const sk_view *v,
                        const sa1_draw_state *ds, uint32_t set, const uint8_t *shown, sa1_meshbuf *b);
/* one part p of t at m into b (sk_emit_part): snap_pts / snap_nrm its points and normals (NULL: the model's); glow 1: a shell (untextured, SA1_NODE_SKIN_GLOW;
   no gold here: sk_file_glow_gold); *v0 its first vertex (SK_STITCH_NOT_DRAWN: none); *tris += its triangles (tris NULL: not counted) */
sa1_status sk_file_emit_part(sa1_context *ctx, const sk_file *f, const sk_tree *t, uint32_t p, const double m[12], const sa1_draw_state *ds, uint32_t set,
                             sa1_meshbuf *b, const uint8_t *snap_pts, const uint8_t *snap_nrm, int glow, uint32_t *v0, uint32_t *tris);
/* the draw state of a shell (or an aura file part) in the game's aura pass `pass` (D6: v->glow_rgb, else the skin's glow_rgb, remapped from the pass's colours;
   SK_GLOW_GAME, GLOW_GAME or no colour: the pass's own); the gold T2 on b's triangles [t0, t1) when v->glow_how has SK_GLOW_GOLD (else nothing) */
void sk_file_glow_state(const sk_file *f, const sk_view *v, uint32_t pass, sa1_draw_state *gs);
void sk_file_glow_gold(const sk_view *v, sa1_meshbuf *b, uint32_t t0, uint32_t t1);
/* [RS2.12] 1: the np points at m are all finite and within 1e6 units; a part, shell, head or ball left out of the pair: counted, one line a wearer */
int sk_file_pts_ok(const double m[12], const uint8_t *pts, uint32_t np);
void sk_file_left_out(sa1_context *ctx, sk_fchar *fc, const sk_view *v, uint32_t n);

#endif /* SA1_SKIN_FILE_H */
