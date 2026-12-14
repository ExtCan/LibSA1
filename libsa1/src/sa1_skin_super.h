/*
 * sa1_skin_super.h - Super Sonic on a skin from files (1.0.0-beta2's beta 1c part, lane b2-1c-super; sadc docs/research/gsa1_100_b2.md 4.3,
 * build/research/plan100b2/1c/section.md 3 (D-1c-1 .. D-1c-4, D-1c-10), 4.2, 7 (SS1-SS8), docs/research/gsa1_100_skins.md 3.12 and
 * build/research/plan100s2/super/section.md 5 (the pose rule, the hover, the Super ball). Internal: not part of the public API.
 *
 * WHO CALLS WHAT. sa1_skin_file.c (lane b2-1c-lib) keeps a loaded file skin (sk_file) and its wearers (sk_fchar); at the end of a load that kept the
 * SUPER_BODY tree it calls sk_super_load and keeps the answer (sk_file.sx), and each wearer calls sk_super_char_new (sk_fchar.sxc); its hooks table
 * (sk_file_hooks.super_pair) points at sk_super_pair, called at the top of each append (the hook's frozen signature, sa1_skin_file.h:144-147).
 * sa1_character.c's create rule (the keeper's, from this lane's handover) asks sk_super_capable after sa1k_load: a file skin without a Super Sonic body is
 * never worn in a Super-capable world (the owner's answer 39, D-1c-1: SA1_ERR_UNSUPPORTED).
 *
 * WHAT A SUPER PAIR DRAWS (D13, render step only; the world is the General world byte for byte, D-1c-3):
 *   - the pair's torso (node 10) was drawn from the world's Super tree (0x0C909D2C): the SUPER_BODY, posed as the BODY is (gsa1_100_skins.md 3.5) on
 *     the Super tree's drawn matrices made Sonic-equivalent at every node the drawn row does not key whose Super local rest turns from Sonic's, and at
 *     every node below one: W'(n) = W'(parent) * L_S(n), Sonic's own local matrix (today the head 22 and the face 23: 173.2 degrees). The set is taken
 *     at load from the two trees in the charset; "not keyed" from the drawn row's keys when the row is known, else the union over the charset's rows.
 *     The Super tree's drawn matrices as they are (rule A, a test switch only) turn the head 173 degrees: refused.
 *   - the hover (D9): the plant's target from the drawn Super body's own lowest point (its own models at its own drawn matrices), never the floor rule
 *     while the world draws a General Super pose (GA's rows; the drive's row is Sonic's own row there, sa1_world_tick.c:552, sa1_world_super.c:617-631);
 *   - the Super ball drawn (GA / GT's ball and curled rows): the SUPER_BALL at the drawn ball matrix with nothing taken off (super section 5.4); a skin
 *     without a SUPER_BALL lets the game's Super ball pass (D-1c-2, the owner's answer 50: the default);
 *   - no upgrade piece (D-1c-10), no SA1_DRAW_SKIN_TRAIL (D-1c-4, sa1k_trail_on's rule in sa1_skin.c), the shells in the aura passes' own colours (gold
 *     with SA1_SUPOPT_LSD_GOLD), or in the skin's super_glow colour when its skin.ini gives one (the owner's answer 52; glow_color / trail_color stay the
 *     normal form's) and the pair's anim has no SA1_SKIN_ANIM_GLOW_GAME (G-SA1's own colours switched off: the Super form's own).
 *
 * Threads: sk_super_load on the game thread (inside sk_file_load); a loaded sk_super is read only afterwards; sk_super_pair runs on the wearer's own
 * thread with its own sk_super_char. No process static, no FP state, no world byte written.
 */
#ifndef SA1_SKIN_SUPER_H
#define SA1_SKIN_SUPER_H

/* sa1_internal.h only (sa1_context, sa1_charset), so that sa1_character.c's create rule can ask sk_super_capable without the skin files' own
   headers; the skin types by their struct tags (the same types as sa1_skin_file.h's typedefs) */
#include "sa1_internal.h"

struct sk_file;         /* sa1_skin_file.h */
struct sk_fchar;
struct sk_view;
struct sa1_meshbuf;    /* sa1_capture.h */
struct sk_super;        /* one loaded file skin's Super part (sk_super_load's), kept by its sk_file */
struct sk_super_char;   /* one wearer's (sk_super_char_new's), kept by its sk_fchar */

/* the load, after sk_file_load kept the extra trees (cs: Sonic's charset, the one sk_file_load measured against). NULL: the skin does not turn Super (no
   SUPER_BODY kept, a Super tree the charset does not hold, or no memory; one line through sa1_log says which), and it stays wearable */
struct sk_super *sk_super_load(sa1_context *ctx, const struct sk_file *f, const sa1_charset *cs);
void sk_super_free(sa1_context *ctx, struct sk_super *sx);
/* one wearer's state (NULL: the skin does not turn Super, or no memory: its pairs are then never Super pairs, the plain path draws them) */
struct sk_super_char *sk_super_char_new(sa1_context *ctx, const struct sk_file *f);
void sk_super_char_free(sa1_context *ctx, struct sk_super_char *sxc);
/* 1: f (NULL: a disc skin) has a kept SUPER_BODY and its Super part loaded, so it may be worn in a General world (answer 39: else never) */
int sk_super_capable(const struct sk_file *f);
/* sk_file_hooks.super_pair (sa1_skin_file.h:145-147, frozen): nonzero when this pair is a Super pair, the SUPER_BODY / SUPER_BALL (or nothing, the
   game's Super ball passing) drawn into b by the hook itself */
int sk_super_pair(sa1_context *ctx, const struct sk_file *f, struct sk_fchar *fc, const struct sk_view *v, const sa1_charset *cs, struct sa1_meshbuf *b);

/* ---- tests (tests/skinsuper_test.c) ---------------------------------------------------------------------------------------------------------------------- */
#define SK_SUPER_NODES        81u     /* sa1_skin_file.h SK_BT_NODES (checked in sa1_skin_super.c) */
#define SK_SUPER_RULE_TAKEN   0       /* the pose rule above */
#define SK_SUPER_RULE_A       1       /* tests only: the Super tree's drawn matrices as they are (the head 173 degrees off: refused) */
#define SK_SUPER_KIND_NONE    0       /* sk_super_test_info.last_kind: not a Super pair */
#define SK_SUPER_KIND_BODY    1       /* the SUPER_BODY drawn */
#define SK_SUPER_KIND_BALL    2       /* the SUPER_BALL drawn, no torso */
#define SK_SUPER_KIND_PASS    3       /* nothing of the figure while Super (the game's Super ball passing, a blink) */
#define SK_SUPER_EVAL_NONE    0       /* sk_super_test_info.eval_kind: no evaluation agreed (a link): sk_file_pose's own (b) and D12 */
#define SK_SUPER_EVAL_ROW     1       /* the drawn row's own motion (GT: the Super poses off) */
#define SK_SUPER_EVAL_GA      2       /* the row's General Super pose (GA, sa1w_super_anims_row: 130-134) */
typedef struct sk_super_test_info {
    uint32_t struct_size;
    uint32_t pairs, super_pairs, ball_pairs, passed_pairs;    /* the hook's calls; SUPER_BODY pairs; SUPER_BALL draws; Super pairs that drew nothing */
    int32_t last_super, last_kind, form, rule, drew;          /* the last call */
    int32_t row, steady, linking, eval_used, row_known, floor; /* the last SUPER_BODY pair's drive, sk_file_pose's evaluation, the floor argument */
    int32_t eval_kind;                                        /* SK_SUPER_EVAL_* of the last SUPER_BODY pair */
    double eval_worst;                                        /* its last candidate's worst turn against the drawn table, degrees */
    float frame;
    uint32_t swapped, swap_fail;                              /* nodes drawn Sonic-equivalent in the last pair; nodes whose parent frame was not known (all pairs) */
    uint8_t swap[SK_SUPER_NODES];                             /* the last pair's set */
    double low_live, target, shift;                           /* the drawn Super body's own lowest point, D9's target and shift */
} sk_super_test_info;
void sk_super_test_rule(struct sk_fchar *fc, int32_t rule);
void sk_super_test_get(const struct sk_fchar *fc, sk_super_test_info *out);
/* the last SUPER_BODY pair's draw matrices (the plant's shift included), at most max_nodes; returns the rows written, 0: none */
uint32_t sk_super_test_pose(const struct sk_fchar *fc, double (*D)[12], uint32_t max_nodes);
/* the load's table: per node the Super local rest turns from Sonic's (differs, its angle in degrees) and keyed by any row of either tree; returns the nodes */
uint32_t sk_super_test_load(const struct sk_file *f, uint8_t *differs, float *deg, uint8_t *keyed_any, uint32_t max_nodes);

#endif /* SA1_SKIN_SUPER_H */

