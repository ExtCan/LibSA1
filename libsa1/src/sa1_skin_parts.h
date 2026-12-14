/*
 * sa1_skin_parts.h - the upgrade pieces, the aura file and the quills on a skin from files (1.0.0-beta2's beta 1c part, lane b2-1c-parts; sadc
 * docs/research/gsa1_100_b2.md 4.3, build/research/plan100b2/1c/section.md 3 (D-1c-4, D-1c-9, D-1c-10), 4.3, 7 (SF14-SF16), docs/research/gsa1_100_skins.md
 * 3.15 and build/research/plan100s2/parts/section.md 2-4). Internal: not part of the public API.
 *
 * WHO CALLS WHAT. sa1_skin_file.c (lane b2-1c-lib) keeps a loaded file skin (sk_file) and its wearers (sk_fchar). In a load (and a check, for the report),
 * once the BODY and the extra trees are kept and before the pictures are made, it calls sk_parts_load, which fills the report's upgrade and quill numbers and
 * answers the skin's parts state (kept in sk_file.px; NULL: nothing of this file is ever drawn for it, the plain parts and D6's shells stay), and ORs
 * the own pieces' picture numbers into the pictures' need (sa1_skin_file.c does it with the parser's per-model sets, by sk_parts_need's rule; the tests
 * check sk_parts_need); each wearer calls sk_parts_char_new (sk_fchar.pxc) after f->px is set. Its hooks table (sk_file_hooks,
 * sa1_skin_file.h:140-166, frozen signatures) points `upgrades`, `pieces`, `aura` and `quills` at the four hooks at the end of this header. Every hook answers
 * "nothing" (the plain parts, no piece, the shells, the model's head) when px or pxc is NULL, so a skin beta 1b2 drew is drawn the same.
 *
 * WHAT IS DRAWN (render step only, host deviations D14-D17 of gsa1_100_skins.md 3.11 / 3.15; the world is never written, no rand(), the task list and the
 * live tree are only read through sa1_capture_read):
 *   R-U1 (3.15.1) an upgrade is SHOWN in a pair when the world's live model at the first index its swap replaces is the worn object's model: so the skin
 *        follows exactly what the game drew (the real bit, game option 5's shown set, Character Select's circle, followers). playerwk.equipment is never read.
 *        The indices are found at load from the loaded body (Sonic's in the charset) by the code map below; a walk that disagrees drops that swap with one line.
 *        A pair the world drew no worn piece in (a hidden pair: the CPU pose) and a curled pair (the world's curled body carries no swap) show none.
 *   R-U2 the piece of a shown upgrade, the first that applies: (1) the BODY's own meshed HIDE node at the swap point (partial, full, auto), drawn as a part
 *        added, nothing replaced; (2) its own RING / SHOES file at the replaced indices (partial, full, auto), the BODY's parts there left out; (3) the game's
 *        worn model (full, auto; only when every node of the swap is within 10 % of Sonic's offset length, 0.02 units below 0.2), read through the capture
 *        (the draw's own snapshot: the vertices the game welded) at the world's rotation of that draw, placed from the swap point's parent (the file's
 *        own pose there) by the worn chain's own offsets, as the world places it, textured from the base's own archive (a file piece (2) the same with its
 *        own offsets); (4) else the plain parts, with one line a skin and upgrade. SA1_SKIN_ANIM_UPG field: 1 never (3), 2 none at all. None in a Super pair
 *        (D-1c-10: the game's Super tree is never swapped).
 *   D16  (3.15.2) an AURA file in each of the game's aura passes the capture noted, posed by the body's rule on its own tree, moved by E_p = m_p(n) * m_0(n)^-1
 *        (the pass's 1.05^p about the root, from an aura node the world drew in pass 0 and pass p), in each pass's noted state with D6's colour remap
 *        (glow_rgb, SA1_SKIN_ANIM_GLOW_GAME) and D-1c-4's gold (the capture's super_gold: the complement T2 of the game's glow); SA1_SKIN_ANIM_AURA_SHELLS gives
 *        D6's shells; no AURA file: the shells as before. Drawn only with SA1_SKIN_ANIM_GLOW, in body pairs (never curled, never Super).
 *   D17  (3.15.3) ONLY with the positive bit SA1_SKIN_ANIM_QUILLS (the owner's answer 38: built, off by default): the world's head task found as
 *        sf_face_task finds the face task (src/world/sa1_world_face.c:710-735, read only): a top-level task of the 8 lists whose exec is SK_PARTS_HEAD_EXEC
 *        and whose taskwk counter.b[0] is the wearer's player; its mode and angles read through sa1_capture_read; the game's three passes
 *        (code_8C0B2338.c:174-229) transcribed on a per-wearer copy of the head (the HEAD file, else the BODY's node 22), in the file head's own frame. A load
 *        check: 15-60 % of the head's points behind the line x < -1.2 and the reach within 25 % of Sonic's head, else the quills stay still with one line.
 *
 * Threads: sk_parts_load on the game thread (inside sk_file_load); a loaded sk_parts is read only afterwards; the hooks run on the wearer's own thread with
 * its own sk_parts_char. No process static (the code map is const), no FP state.
 */
#ifndef SA1_SKIN_PARTS_H
#define SA1_SKIN_PARTS_H

#include "sa1_skin_file.h"

/* ---- R-U1: SonicMain's three swaps as a code map (numbers only, like sadc include/sa1/upgdisp.h; code_8C0A77BC.c:948-960) ------------------------------
 * After PSetMotion, while !(twp->flag & 0x100), each step: point->sibling = SA1_UPG_SHOWN(equipment) & bit ? &worn : &plain. The live tree keeps 73 nodes and
 * the body's parent list either way (MEASURED plan100s2/parts 2.1): the ring replaces the cuff 29 only (linking back to the hand 30), each shoe its shoe and
 * toe (52-53, 62-63). The order is the report's upg_dist[] order (Sonic: the ring, the right shoe, the left shoe). */
#define SK_PARTS_SWAPS          3u
#define SK_PARTS_SWAP_RING      0u
#define SK_PARTS_SWAP_SHOE_R    1u
#define SK_PARTS_SWAP_SHOE_L    2u
typedef struct sk_parts_swap_def {
    uint32_t point;             /* the swap point's object (its sibling link is rewritten): D_8C1CAD20 node 28, D_8C1C8CA4 node 51, D_8C1C7D70 node 61 */
    uint32_t worn;              /* the worn object linked while shown: the worn Crystal Ring 0x8C1E12AC, the right / left worn shoe 0x8C1E0EB0 / 0x8C1E0550 */
    uint32_t plain;             /* the plain object linked otherwise: D_8C1CACEC (29), D_8C1C8888 (52), D_8C1C7938 (62) */
    uint32_t bit;               /* the SA1_UPGRADE_* bit the line tests */
} sk_parts_swap_def;
extern const sk_parts_swap_def sk_parts_swap_table[SK_PARTS_SWAPS];
#define SK_PARTS_CHAIN_MAX      4u      /* indices one swap may replace (Sonic: 1 and 2) */
#define SK_PARTS_FIT_SHARE      0.10    /* R-U2 (3): every node of the swap within 10 % of Sonic's offset length ... */
#define SK_PARTS_FIT_SHORT      0.20    /* ... and within SK_PARTS_FIT_ABS units when Sonic's offset is shorter than this */
#define SK_PARTS_FIT_ABS        0.02

/* what one swap is in a loaded skin (sk_parts_load's; the tests read it through sk_parts_test_swap) */
typedef struct sk_parts_swap {
    int32_t ok;                 /* 1: the loaded body's walk agreed (the swap point, the plain object as its sibling, the chain inside the body) */
    int32_t point, parent;      /* the swap point's index in Sonic's body and its parent's */
    int32_t first;              /* the first index the chain replaces (the plain object's) */
    uint32_t count;             /* the indices the chain occupies (the plain object and its descendants) */
    int32_t relink;             /* the index the chain links back to (the plain object's sibling), -1: none */
    int32_t hide_node;          /* R-U2 (1): the BODY's meshed HIDE node at the swap point, -1: none */
    int32_t file_tree;          /* R-U2 (2): the kept extra tree (sa1_skin_file.h SK_XT_RING / _SHOE_R / _SHOE_L) with this chain's shape, -1: none */
    int32_t fits;               /* R-U2 (3): every node of the swap within the fit */
    double dist, share;         /* the largest offset distance from Sonic's (units, the file's own) and that against Sonic's offset length */
    uint16_t part[SK_PARTS_CHAIN_MAX];  /* the BODY's part at each replaced index (0xFFFF: none) */
} sk_parts_swap;

/* R-U2's choice for one shown upgrade (the frame read-out: upg_own_drawn for 1 and 2, upg_game_drawn for 3, upg_plain for 4) */
#define SK_PARTS_PIECE_PLAIN    0u
#define SK_PARTS_PIECE_HIDE     1u
#define SK_PARTS_PIECE_FILE     2u
#define SK_PARTS_PIECE_GAME     3u
/* the choice of swap s by the skin's word (SA1_SKIN_UPGRADES_*) and the UPG field (0 the word, 1 never the game's, 2 none); pure, for the tests */
uint32_t sk_parts_choice(const sk_parts_swap *s, uint32_t word, uint32_t upg_field);

/* ---- D16: the aura passes (code_8C0B4F00.c:70-116: one object drawn three times while twp->flag & 0x200, njScale(1.05) before passes 1 and 2) ---------- */
#define SK_PARTS_AURA_PASSES    3u
#define SK_PARTS_AURA_MATS      0x0CC00000u     /* the aura's material list: its records' models point there (sa1_capture.c cap_aura_rec, CAP_GLOW_MATS) */
/* E_p of pass p from the capture's aura records of the last pair: the world matrices (model -> SA1 world) of the first aura model drawn in pass 0 and in pass
   p; 1 when found (E[0] is the identity), else 0 */
int sk_parts_aura_pass(const sa1_capture *cap, uint32_t pass, double E[12]);

/* ---- D17: the head task and the three quill passes (code_8C0B2338.c: func_8C0B2376, made by SonicMain mode 0 with counter.b[0] = the player) ---------- */
#define SK_PARTS_HEAD_EXEC      0x8C0B2376u     /* the head morph task's exec */
#define SK_PARTS_TASK_LISTS     0x8C79F04Cu     /* task *B_8C79F04C[8] (src/world/sa1_world.h SA1G_ADDR_TASK_LISTS) */
#define SK_PARTS_TASK_LEVELS    8u
#define SK_PARTS_TASK_STEPS     0x1000u         /* at most this many tasks a list (sf_face_task's guard) */
#define SK_PARTS_TASK_NEXT      0x00u           /* task.next */
#define SK_PARTS_TASK_EXEC      0x10u           /* task.exec */
#define SK_PARTS_TASK_TWP       0x20u           /* task.twp */
#define SK_PARTS_TWP_MODE       0x00u           /* taskwk.mode (Sint8): 1 the head step runs */
#define SK_PARTS_TWP_PLAYER     0x08u           /* taskwk.counter.b[0]: the player number */
#define SK_PARTS_TWP_ANG        0x14u           /* taskwk.ang: three Angle (Sint32, BAMS) */
#define SK_PARTS_Q1_X           (-2.0f)         /* pass 1: points with x < -2.0, by Y ang.y and Z ang.x + ang.z */
#define SK_PARTS_Q2_X           (-1.19999996f)  /* pass 2: points with x < -1.2, by the half angles (it overwrites every point of pass 1) */
#define SK_PARTS_Q3_X           (-0.59999998f)  /* pass 3: the normals with x < -0.6, by the quarter angles, with the points' +2 / -2 pivot (the Dreamcast's
                                                   quirk: its point array runs on into the normals) */
#define SK_PARTS_Q_PIVOT        2.0f            /* about (0, -2, 0) of the head's own frame */
#define SK_PARTS_Q_SHARE_LO     0.15            /* the load check: the share of the head's points behind the line x < -1.2 ... */
#define SK_PARTS_Q_SHARE_HI     0.60
#define SK_PARTS_Q_REACH        0.25            /* ... and the largest reach of those from the pivot within 25 % of Sonic's head's */
/* the world's head task of player `player` through `read` (sa1_capture_read over the wearer's capture); `cache` is the last answer (0: none), re-checked
   first. 0: none */
uint32_t sk_parts_head_task(const uint8_t *(*read)(void *user, uint32_t g, uint32_t n), void *user, uint32_t player, uint32_t cache);
/* the three passes, transcribed: the copy (n points, then n normals when nrm_in is not NULL) rebuilt from the original by angles ang (taskwk.ang: x, y, z);
   points and normals no pass selects keep the copy's own values (the game's). Returns the points moved by pass 2 (every point of pass 1 is one of them) */
uint32_t sk_parts_quill_passes(const float *pts_in, const float *nrm_in, uint32_t n, const int32_t ang[3], float *pts_out, float *nrm_out);

/* ---- the load and the wearers -------------------------------------------------------------------------------------------------------------------------------- */
struct sk_parts;            /* one loaded file skin's (sk_parts_load's), kept by its sk_file (sk_file.px) */
struct sk_parts_char;       /* one wearer's (sk_parts_char_new's), kept by its sk_fchar (sk_fchar.pxc) */
/* what the load answers, also written into the report (sa1_skin_report upg_own, upg_fit, upgrades_drawn, upg_dist[], quills_points, quills_moved) */
typedef struct sk_parts_info {
    uint32_t upg_own;           /* SA1_UPGRADE_* bits with a piece of the skin's own (R-U2 1 or 2; the shoes: both shoes) */
    uint32_t upg_fit;           /* ... whose game piece fits the BODY (R-U2 3; the shoes: both) */
    uint32_t upgrades_drawn;    /* SA1_SKIN_UPGRADES_* the skin draws with: its word, or AUTO's measure (FULL: every upgrade a piece, PARTIAL: some, NONE) */
    float upg_dist[4];          /* per swap of the base (ring, right shoe, left shoe), the largest offset distance from Sonic's, units */
    uint32_t swaps_ok;          /* swaps whose walk agreed (3 on Sonic's disc) */
    uint32_t aura_parts, aura_triangles;    /* the AURA file as it is drawn in a pass (0: none kept: the shells) */
    uint32_t quills_points;     /* the head the passes would run on (its points), 0: no head (the report's quills_points is this only with quills_ok, else 0) */
    uint32_t quills_moved;      /* of them behind the line x < -1.2 (what pass 2 moves) */
    int32_t quills_ok;          /* 1: the load check passed (the bit SA1_SKIN_ANIM_QUILLS can sway it) */
    float quills_share, quills_reach, quills_reach_sonic;   /* the check's numbers */
} sk_parts_info;
/* the load (cs: Sonic's charset, the one sk_file_load measured against; upgrades: the desc's SA1_SKIN_UPGRADES_*; ident: for log lines). rep (may be NULL)
   gets the numbers above whatever the answer. NULL: no part of this file is drawn (stub, no memory) */
struct sk_parts *sk_parts_load(sa1_context *ctx, const sk_file *f, const sa1_charset *cs, uint32_t upgrades, const char *ident, sa1_skin_report *rep);
void sk_parts_free(sa1_context *ctx, struct sk_parts *px);
/* the load's answer again (px NULL: all zero, upgrades_drawn NONE) */
void sk_parts_get_info(const struct sk_parts *px, sk_parts_info *out);
/* the texture numbers (set BASE; sa1k_pics_need.used[SA1_SKIN_SET_BASE]'s layout, bit n & 7 of byte n >> 3) of the own pieces the skin's word lets be drawn:
   the BODY's hidden piece at a swap point (not a drawn part, so the BODY's own count misses it) and the RING / SHOES files' parts. ORed into the need before
   the pictures are made (skins2-tex: a skin.ini skin's band is number 5, used with partial or full only); px NULL: nothing */
void sk_parts_need(const struct sk_parts *px, const sk_file *f, uint8_t used[32]);
/* one wearer's state (the head copy, the cached head task, the lines said). NULL: px is NULL, or no memory: the hooks then answer "nothing" */
struct sk_parts_char *sk_parts_char_new(sa1_context *ctx, const sk_file *f);
void sk_parts_char_free(sa1_context *ctx, struct sk_parts_char *pxc);

/* ---- the hooks (sa1_skin_file.h sk_file_hooks, the frozen signatures; b2-1c-lib's table points at them) ---------------------------------------------------- */
/* `upgrades`: BODY pairs only, after the plant, shown[] (num_parts of the BODY) zeroed: marks the parts a piece replaces (1 its own file's, 2 the game's);
   answers the SA1_UPGRADE_* bits shown this pair (R-U1), and fills the frame read-out's upg_own_drawn / upg_game_drawn / upg_plain */
uint32_t sk_parts_upgrades(const struct sk_file *f, struct sk_fchar *fc, const sk_view *v, uint8_t *shown);
/* `pieces`: right after the BODY's parts, with its draw matrices D (per node, the plant included): the pieces of the shown upgrades */
sa1_status sk_parts_pieces(sa1_context *ctx, const struct sk_file *f, struct sk_fchar *fc, const sk_view *v, const double (*D)[12], const uint8_t *shown,
                           const sa1_draw_state *ds, sa1_meshbuf *b);
/* `aura`: in the game's aura passes, the AURA file in place of the shells; 1 when it drew (frame read-out aura_parts) */
int sk_parts_aura(sa1_context *ctx, const struct sk_file *f, struct sk_fchar *fc, const sk_view *v, sa1_meshbuf *b);
/* `quills`: the head copy this pair (*np points then *np normals, the head's own model space), NULL: the model's head (no QUILLS bit, the check failed, no
   head task, mode not 1). Fills the frame read-out's quills_found / _moved / _largest / _ang */
const uint8_t *sk_parts_quills(const struct sk_file *f, struct sk_fchar *fc, const sk_view *v, uint32_t *np);

/* ---- tests (tests/skinparts_test.c) ---------------------------------------------------------------------------------------------------------------------------- */
/* swap s of a loaded skin (0: none, px NULL) */
int sk_parts_test_swap(const struct sk_parts *px, uint32_t s, sk_parts_swap *out);
/* the last pair's choice per swap (SK_PARTS_PIECE_*) and the head copy (NULL: none); the wearer's head task (0: none) */
void sk_parts_test_char(const struct sk_parts_char *pxc, uint32_t choice[SK_PARTS_SWAPS], const uint8_t **copy, uint32_t *np, uint32_t *task);

#endif /* SA1_SKIN_PARTS_H */
