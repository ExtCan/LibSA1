/*
 * sa1_skin_stitch.h - the stitch of a file skin (HOST DEVIATION D13, round 1.0.0-beta1b; sadc docs/research/gsa1_100_skins.md 3.14 and
 * build/research/plan100s2/stitch/section.md 4; widened in 1.0.0-beta1b2 by lane jit-weld: sadc docs/research/gsa1_100_jitter.md 4.5-4.8 with its
 * Review R.3 and the owner's answers 44-48, rounds plan 14.1bs; the contract for sa1_skin_file.c is build/research/jitfix/jit-weld/CONTRACT.md).
 * Internal: called by sa1_skin_file.c only. Render step only: nothing here reads or writes the world.
 *
 * THE EXACT RULE (beta 1b, unchanged for every pair of pieces): at load, two points of two drawn pieces of one tree MEET when, at the file's own rest
 * (every stored offset, angle and scale), they are within 1e-4 units of each other and the two pieces' nodes are at most 4 tree edges apart. Met points
 * form groups (union-find); a group of more than 8 points is left alone; in each group the SOURCE is the point of the shallowest piece (then the lower
 * node, then the lower piece, then the lower point); fix-weld: a point of a BARE piece (points and no triangle of its own, when sk_stitch_in.tri is
 * handed in: a weighted model's bone carrying a copy of its mesh's points) comes before every other, so the drawn mesh point follows the bone, and such a
 * group is type 2 in both stitch modes (sk_stitch.gfollow). Each pair, as the game's PJoinVertexes does for Sonic's own welds (sadc
 * src/1st_read/code_8C07A55C.c): type 2 (the default) puts every other piece's point of the group on the source's, carried through inv(D_dst) * D_src,
 * the normal the same way; type 1 (SK_STITCH_F_HALF, as Big's and Eggman's welds) puts every point of the group on the group's average, the normals on
 * their normalised sum. The pieces with a moved point are emitted from the wearer's scratch (sa1_emit_info.snap, as the capture hands a welded world
 * model); then sk_stitch_seal copies the reference point's emitted position and normal onto the others in the buffer, so the met points are bit-equal.
 *
 * 1.0.0-BETA1B2: ONLY AT THE JOINTS THE GAME ITSELF WELDS (the owner's answers 46 and 48: "only join the limbs that should be joined"). The joint table is
 * the node pairs of the disc's own weld list (PL_JOIN_VERTEX of the tree's base object, read at run time by sa1_skin_file.c: Sonic's elbows, wrists,
 * knees, toes and fingers), never a fixed table and never the overlap joints the game leaves open (shoulders, hips, neck, wrist to hand, ankles). A
 * pair is kept only when its source node is an ancestor of its destination node in the file's own parent list (else dropped, one line). At those joints:
 *   FW0  the game's own weld pairs by point index, wherever every pair of an entry fits the file (each pair's rest distance within the base model's own
 *        distance for it + SK_STITCH_GAME_TOL): a group of the source's point and the destination's (and the points with the same 12 stored bytes);
 *   FW1  near meets: a point on an OPEN EDGE of a destination piece (an edge of its own triangles used by one triangle, its points merged by their 12
 *        stored bytes first) and its nearest point of the source piece, within SK_STITCH_NEAR at rest and mutual nearest, neither in a group: a group;
 *   FW2  held rims: each open-edge loop of the destination's pieces of which at least SK_STITCH_LOOP of the points lie within SK_STITCH_RIM of the
 *        source's pieces at rest is held: every point of it in no group becomes a RIM point, written each pair as M p with M = inv(D_own) * D_to *
 *        K, K = inv(Rest_to) * Rest_own stored at load (its normal by M's 3x3), so it keeps its rest place relative to the piece it sits against. Only
 *        when no loop of the destination qualifies are the source's loops near the destination held to it instead (one direction per joint). The hold
 *        is BLENDED by distance, never switched (Review R.3 HIGH 3): with e the distance between the held place and the point's own place this pair,
 *        the point goes the share w(e) of the way, w = 1 up to SK_STITCH_RIM_PULL, then a smoothstep down to 0 at SK_STITCH_RIM_PULL +
 *        SK_STITCH_RIM_FADE. Rim points are never sealed (they have no partner); the glow shells' rims are held the same way with their inflated points.
 *        SK_STITCH_F_NO_RIMS (SA1_SKIN_ANIM_NO_RIMS) leaves every rim point where its own piece puts it; the met groups still apply.
 * All three are built only from what sa1_skin_file.c hands in (sk_stitch_in's members after np): with them zero / NULL the table is beta 1b's exactly.
 *
 * Never a refusal: a tree can only be left solid (`refused`), with one log line. Bounds (the private SK_STITCH_* of sa1_skin_stitch.c): at most 256
 * nodes, 256 pieces, 65,535 points a piece and SA1_SKIN_DRAWN_POINTS_MAX (32,768, Review 2 RS2.7) points a tree; a point not finite or beyond 1e6 units
 * never meets; at most 16 points looked at in each of the 27 cells around a point for the exact rule (cells of 2e-4 units), at most SK_STITCH_RIM_WALK
 * for the near, rim and margin searches (their own cells), each found by binary search or a forward sweep over the points sorted by cell (bottom-up
 * merge sorts: no hash a
 * file could flood); groups of at most 8 points; at most 4,096 points that take another's place and SK_STITCH_RIM_MAX (8,192) rim points a tree; at
 * most 64 joints. The search's arrays are freed before sk_stitch_build returns. Deterministic: no clock in a result, no rand(), no state outside a call.
 *
 * Threads: sk_stitch_build on the game thread (sa1_skin_check / sa1_skin_preload); a built table is read only, so any number of wearers call
 * sk_stitch_piece and sk_stitch_seal with their own scratch, each on its own character's thread.
 *
 * Matrices are 3x4, row-major, column vectors, as sa1_pose_emit_model_ex's m: p' = (m[0] x + m[1] y + m[2] z + m[3], m[4] x + ..., m[8] x + ...).
 */
#ifndef SA1_SKIN_STITCH_H
#define SA1_SKIN_STITCH_H

#include "sa1_internal.h"

#define SK_STITCH_NOT_DRAWN 0xFFFFFFFFu     /* sk_stitch_seal's v0[] for a piece not drawn this pair */
#define SK_STITCH_REFUSED_MAX   1u          /* sk_stitch.refused: more than 4,096 points would take another's place: drawn solid */
#define SK_STITCH_REFUSED_INPUT 2u          /* the tree is past a bound (nodes, pieces, points) or its parents loop: drawn solid */

/* sk_stitch_piece's and sk_stitch_seal's flags (beta 1b's `half` was 0 or 1: the same values still mean the same) */
#define SK_STITCH_F_HALF        1u          /* type 1 (SA1_SKIN_ANIM_STITCH_HALF): the met groups meet at their average */
#define SK_STITCH_F_NO_RIMS     2u          /* SA1_SKIN_ANIM_NO_RIMS: the rim points stay where their own piece puts them */

#define SK_STITCH_HAS_FOLLOW    1u          /* (fix-weld) sk_stitch.gfollow / follow_groups / follow_points exist: a bare piece's point is a group's source */

/* sk_stitch.jrep's columns */
#define SK_STITCH_JREP_SRC      0u
#define SK_STITCH_JREP_DST      1u
#define SK_STITCH_JREP_MET      2u          /* destination points met at this joint (FW0, exact and near) */
#define SK_STITCH_JREP_HELD     3u          /* rim points held at this joint (either direction) */
#define SK_STITCH_JREP_LEFT     4u          /* open-edge points of the joint's pieces within SK_STITCH_RIM of the other side, neither met nor held */

/* One entry of the game's own weld list for the tree's base object (FW0), by the tree's node numbers: PL_JOIN_VERTEX as sa1_ninja_welds reads it
   (sa1_weld), types 1-3 only. A BODY file shares Sonic's node numbering (gsa1_100_skins.md 3.5), so the disc's src_node / dst_node are the file's */
typedef struct sk_stitch_weld {
    uint16_t src_node, dst_node;            /* the game puts the destination's point on the source's (type 2) */
    uint32_t type;                          /* the game's type (Sonic's are all 2): FW0's groups follow the stitch mode as every met group does */
    uint32_t num_pairs;
    const uint16_t (*pairs)[2];             /* (source point, destination point): the models' own point indices, as the disc lists them */
    const float *base_dist;                 /* per pair: the two points' distance at the BASE model's own rest (Sonic's, model space, units); NULL:
                                               unknown, the pair then fits only within SK_STITCH_GAME_TOL */
} sk_stitch_weld;

/* One tree, as sa1_skin_file.c holds it: read during sk_stitch_build only (and pts / nrm / np again by sk_stitch_piece) */
typedef struct sk_stitch_in {
    const char *name;                       /* the host's relative path of the file, for log lines only (its last 96 bytes, printable ASCII, else '?') */
    uint32_t num_nodes;                     /* the file's nodes, at most 256 */
    const int16_t *parent;                  /* per node: its parent node, -1 for the root */
    uint32_t num_parts;                     /* the DRAWN pieces only (gsa1_100_skins.md 3.5 rule 5: no HIDE, no zero scale, no BREAK or zero-scale ancestor) */
    const uint16_t *part_node;              /* per piece: its node (two pieces may share one, as a HEAD file standing in at node 22) */
    const double (*rest)[12];               /* per piece: the matrix the file's own rest draws it with (model space; every offset, angle and scale as stored) */
    const uint8_t *const *pts;              /* per piece: its np points, 12 bytes each (little-endian floats), as the image holds them */
    const uint8_t *const *nrm;              /* per piece: its np normals, or NULL (the piece has none); the array itself may be NULL (no piece has any) */
    const uint32_t *np;                     /* per piece: its point count */
    /* ---- 1.0.0-beta1b2 (jit-weld). Read by sk_stitch_build ONLY: the caller may free them after the call (set the pointers NULL then; a copy of this
       struct for the glow shells may keep them as they are, sk_stitch_piece never reads them). All zero / NULL: beta 1b's exact stitch alone ---- */
    const uint32_t *const *tri;             /* per piece: its triangles, 3 x ntri[p] point indices into its np points (sk_stitch_tris makes them from the
                                               model); NULL (or a piece's NULL): no open edge known, so no near meet and no rim there */
    const uint32_t *ntri;                   /* per piece: its triangle count */
    const uint16_t (*joints)[2];            /* the joint table: (source node, destination node) of the joints the game welds, from the disc's weld list
                                               (its distinct node pairs, types 1-3, of the tree's base object); NULL: the distinct pairs of `welds` */
    uint32_t num_joints;
    const sk_stitch_weld *welds;            /* FW0: the disc's weld entries of the tree's base object; NULL: none */
    uint32_t num_welds;
} sk_stitch_in;

/* The table of one tree: built once at load, read by every wearer. All zero (sk_stitch_free'd or never built): nothing is stitched */
typedef struct sk_stitch {
    uint32_t num_parts;                     /* the pieces of the sk_stitch_in it was built from */
    uint32_t ngroups, nmembers;             /* group g: members gfirst[g] .. gfirst[g + 1] - 1, its source (type 2) / reference (the seal) first */
    uint32_t *gfirst;                       /* ngroups + 1 */
    uint16_t (*mem)[2];                     /* nmembers: (piece, point) */
    uint32_t *pfirst, *pmem;                /* per piece p: its members pmem[pfirst[p] .. pfirst[p + 1] - 1] (indices into mem); pfirst has num_parts + 1 */
    uint32_t *mgroup;                       /* per member: its group */
    uint8_t *has_nrm;                       /* per piece: 1 when it has normals */
    uint32_t ntouched;                      /* pieces with a member or a rim point: sk_stitch_piece may write their scratch */
    uint16_t *touched;                      /* in piece order */
    /* the report (sa1_skin_file_info.stitch_*, sa1_skin_report.stitch_join) */
    uint32_t dst_points;                    /* points that take another piece's place (type 2): the log's "<m> points met" (exact + game + near) */
    uint32_t joins;                         /* distinct (source node, destination node) pairs of the met points: "at <j> joins" */
    uint32_t left;                          /* points left out: not finite or beyond 1e6 units, or in a group of more than 8 */
    uint32_t cut;                           /* cells holding more than 16 points (a point there may not find all it meets) */
    uint32_t big_groups;                    /* groups of more than 8 points, left as they are */
    uint32_t scratch_points;                /* the most points of a touched piece: a wearer's scratch is 12 x this bytes of points and as many of normals */
    float margin;                           /* the closest two points of two drawn pieces that do not meet, if within 0.05 units (0: none; an exact
                                               contact of two pieces that do not meet, too far apart in the tree, is FLT_MIN, never 0). beta1b2: from a
                                               cell search (no comparison budget any more) */
    uint32_t margin_cut;                    /* beta1b2: cells of the margin's search holding more than SK_STITCH_RIM_WALK points (0: the margin is exact) */
    uint16_t join[16][3];                   /* the first 16 joins by (source node, destination node): source node, destination node, points */
    uint32_t refused;                       /* 0, or SK_STITCH_REFUSED_*: no group is applied, the tree is drawn solid */
    double build_ms;                        /* the time sk_stitch_build took */
    /* ---- 1.0.0-beta1b2 (jit-weld; gsa1_100_jitter.md 4.7 FW3): the counts (sa1_skin_file_info's new stitch_* members are these) ---- */
    uint32_t exact_points;                  /* of dst_points: met by the exact rule */
    uint32_t game_points;                   /* of dst_points: met by the game's own weld pairs (FW0) */
    uint32_t near_points;                   /* of dst_points: near meets (FW1) */
    uint32_t game_joints;                   /* weld entries applied: every pair fits ("game welds: <n> joints") */
    uint32_t game_entries;                  /* weld entries looked at (both pieces drawn) */
    uint32_t nrims;                         /* rim points (FW2): "<r> points ... held" */
    uint32_t rim_loops;                     /* open-edge loops held: "of <l> open edges" */
    uint32_t rim_joins;                     /* joints with a held loop: "at <h> joins" */
    uint32_t open_left;                     /* LEFT: open-edge points of a joint's pieces within SK_STITCH_RIM of the other side, neither met nor held */
    float open_far;                         /* the farthest of those from the other side at rest, units (0: none) */
    uint32_t open_points, open_loops;       /* the tree's open-edge points (merged by their bytes) and loops (rule 1) */
    uint32_t joints_used, joints_dropped;   /* table pairs kept / dropped (a node past the tree, or the source not an ancestor of the destination) */
    uint32_t joints_absent;                 /* kept pairs with no drawn piece on one side (nothing to join there) */
    uint32_t left_loop, left_bound;         /* of open_left: in a loop under the loop share; past SK_STITCH_RIM_MAX */
    uint32_t njrep;                         /* the joints reported in jrep (the first 16 kept pairs of the table, in its order) */
    uint16_t jrep[16][5];                   /* SK_STITCH_JREP_*: source node, destination node, met, held, left */
    uint16_t rim_join[16][3];               /* the first 16 joints with held rims: source node, destination node, points held (sa1_skin_report.stitch_rim_join) */
    /* the rims, read by sk_stitch_piece: rim r is point rim[r][1] of piece rim[r][0], held to piece rim_to[r] through K[rim_k[r]] */
    uint32_t nK;
    double (*K)[12];                        /* per held (to piece, own piece) pair: inv(Rest_to) * Rest_own */
    uint16_t (*rim)[2];
    uint16_t *rim_to;
    uint32_t *rim_k;
    uint32_t *rfirst, *rlist;               /* per piece p: its rims rlist[rfirst[p] .. rfirst[p + 1] - 1]; rfirst has num_parts + 1 (NULL: no rim) */
    /* (added after jit-weld-header.done, at the end) the rims between pairs (sk_stitch_rims_frame): per piece four of its points the table never moves
       (a tetrahedron, anchor_ok 1) and per rim the affine weights of its held place among the anchors of the piece it is held to (rim_beta) and of its own
       place among its own piece's anchors (rim_gamma), so a frame between two pairs puts it where that frame draws the piece it is held to */
    uint32_t (*anchor)[4];
    uint8_t *anchor_ok;                     /* per piece: 1 four such points (not all on one plane: affine weights), 3 only three (a flat set: the
                                               triangle, its plane's normal by the rest's side), 0 none (its rims keep the frame's own lerp); +1 (2, 4)
                                               when one is a met group's source (it stays only with type 2: halfway, its rims keep the frame's lerp).
                                               fix-weld: points of no group are taken first, a source only when a piece has not four such */
    double (*rim_beta)[4], (*rim_gamma)[4];
    double *anchor_len;                     /* per piece: its anchors' first edge at rest (a flat set's scale) */
    int8_t *anchor_sign;                    /* per piece: the sign of its rest matrix's determinant (a flat set's normal side) */
    /* (fix-weld, after jit-weld.done, at the end) a BARE piece (points and no triangle of its own: a weighted model's bone carrying a copy of its mesh's
       points, whose weights libsa1 does not read) is the source of every group it is in, so the drawn point follows the bone; such a group is type 2 in
       both stitch modes (gfollow). NULL / 0 without handed-in triangles (sk_stitch_in.tri) or without such a group */
    uint8_t *gfollow;                       /* per group: 1 when its source is a bare piece's point */
    uint32_t follow_groups, follow_points;  /* those groups, and their other points (in dst_points too) */
} sk_stitch;

/* What sk_stitch_piece_ex did to one piece this pair (added to: zero it once a pair) */
typedef struct sk_stitch_stats {
    uint32_t moved;                         /* met points written into the scratch */
    uint32_t rims;                          /* rim points held this pair (a share above 0 of the way) */
    uint32_t rims_eased;                    /* of those, held less than the whole way (their held place farther than SK_STITCH_RIM_PULL from their own) */
    uint32_t rims_free;                     /* rim points left where their own piece puts them (NO_RIMS, the share 0, or the other piece not drawn) */
    double largest;                         /* the farthest a met point went this pair (SA1 units) */
    double rim_largest;                     /* the farthest a rim point went */
    double rim_gap;                         /* the farthest a rim point stays from its held place (0 when every rim is held the whole way) */
} sk_stitch_stats;

/* The table of `in` into *out (zeroed first). SA1_ERR_OUT_OF_MEMORY only (nothing kept, *out all zero); every other outcome is SA1_OK: an empty table
   (no point meets), or a tree left solid (out->refused) with one line. Logs: the INFO line of 4.7 ("skin model <name>: stitch: <m> points met at <j>
   joins (...), <r> points of <l> open edges held at <h> joins; open edges left near their joint: <o> points (the farthest <w> units); game welds: <n>
   joints"), then, when the tree has a joint table, one INFO line with its joints ("<word> <s>><d>: met <n>, held <n>, left <n>; ..."); one WARN line
   per bound that cut it down and per dropped joint pair */
sa1_status sk_stitch_build(sa1_context *ctx, const sk_stitch_in *in, sk_stitch *out);
void sk_stitch_free(const sa1_context *ctx, sk_stitch *s);

/* 1: the table changes something (a group or a rim) and the tree is not left solid. sa1_skin_file.c's st_ok is this (beta 1b's test, ngroups != 0 &&
   !refused, leaves out a tree with rims only) */
int sk_stitch_active(const sk_stitch *s);

/* The triangles of a Ninja Basic model (NJS_MODEL at guest address `model`, read through reader / user: sa1_skin_file.c's sk_read) as sk_stitch_in.tri
   wants them: 3 point indices each, the emitter's rules (sa1_pose.c decode_meshset: triangles 1, quads 2, strips and N-gons n - 2 each, a triangle with
   two equal indices dropped). *tri (sa1_mem_array; free it with sa1_mem_free, NULL when there are none) and *ntri. A meshset the reader cannot reach or
   an index at or past np: SA1_ERR_BAD_FORMAT (nothing kept); at most SA1_MAX_CORNERS corners a meshset */
sa1_status sk_stitch_tris(const sa1_context *ctx, const uint8_t *(*reader)(void *user, uint32_t g, uint32_t n), void *user, uint32_t model, uint32_t np,
                          uint32_t **tri, uint32_t *ntri);

/* The scratch of piece `part` this pair. D: per piece of `in`, the matrix it is drawn with this pair (model -> SA1 world, the plant's shift included);
   drawn: per piece, nonzero when it is drawn this pair (NULL: all); flags: SK_STITCH_F_* (beta 1b's 0 / 1 `half` is 0 / SK_STITCH_F_HALF). A group is
   applied only when every one of its pieces is drawn and its D can be inverted; a rim only when its own piece and the piece it is held to are drawn.
   pts / nrm: np[part] x 12 bytes each (little-endian floats, for sa1_emit_info.snap_pts / snap_nrm); nrm may be NULL, and is not written when the
   piece has no normals (emit it with snap_nrm NULL then). `in` is the tree the table was built from, or its glow shells: the same pieces and counts
   with pts the shell's inflated points (nrm the part's). Returns 1 when it wrote the scratch (emit the piece from it), 0 when nothing of this piece
   moves this pair (emit it from the image). *largest (may be NULL) grows to the farthest a moved point (met or rim) went this pair (SA1 units) */
int sk_stitch_piece(const sk_stitch *s, const sk_stitch_in *in, uint32_t part, const double (*D)[12], const uint8_t *drawn, uint32_t flags,
                    uint8_t *pts, uint8_t *nrm, double *largest);
/* The same with the piece's read-out added into *st (may be NULL) */
int sk_stitch_piece_ex(const sk_stitch *s, const sk_stitch_in *in, uint32_t part, const double (*D)[12], const uint8_t *drawn, uint32_t flags,
                       uint8_t *pts, uint8_t *nrm, sk_stitch_stats *st);

/* The seal, after the pieces are emitted (also on render_build's 60 Hz frame, vpos / vnrm): each applied group's reference vertex (the source; with
   SK_STITCH_F_HALF its first member) copied onto its other members' vertices v0[piece] + point (the source's own piece left as it is with type 2;
   normals only between pieces that both have them; nrm may be NULL). Rim points are never sealed. v0: per piece of the table, its first vertex in pos /
   nrm, SK_STITCH_NOT_DRAWN when it was not drawn; nv: the buffer's vertex count (no write at or past it). Returns the points sealed */
uint32_t sk_stitch_seal(const sk_stitch *s, uint32_t flags, const uint32_t *v0, uint32_t nv, float *pos, float *nrm);

/* (added after jit-weld-header.done) The rims on a frame between two pairs (render_build's 60 Hz frame, with the seal: v0 / nv / pos as sk_stitch_seal's):
   each rim point's held place and own place are taken from the frame's own drawing of the piece it is held to and of its own piece (four anchor points
   each, affine weights fixed at load), and the point is put the share s_hold(e) of the way, as at a pair. So a held rim stays on its piece however the
   frame's interpolation moves the two pieces (beta1b2's GW2 between pairs, which the lerp of its local points alone misses at a pose jump). fix-weld:
   the anchors are points of no group where a piece has four (valid with SK_STITCH_F_HALF too), else a group's source may be one (type 2 only); when the
   rim's own piece has no anchors usable in the mode, its own place is the frame's own drawing of the rim point; a rim whose held-to piece has none is
   left as the frame drew it. flags:
   SK_STITCH_F_NO_RIMS (and NO_STITCH: not called) leaves every rim as the frame drew it. Positions in host units: ctx's coords scale turns them into SA1
   units for the share. Returns the rim points written */
uint32_t sk_stitch_rims_frame(const sa1_context *ctx, const sk_stitch *s, uint32_t flags, const uint32_t *v0, uint32_t nv, float *pos);

/* The self-check lines (sadc docs/research/gsa1_100_skins.md 5, self-checks 5 and 7; gsa1_100_jitter.md 9), INFO through the host's log: the caller
   says each once a wearer. ident: the skin's identity (sa1k_state.ident); points: what the first stitched append sealed; largest: sk_stitch_piece's
   *largest of that append; rims: the rim points held in that append (sk_stitch_stats.rims summed). sk_stitch_say_pair says the table's rims
   (nrims, 0 with SK_STITCH_F_NO_RIMS); _ex says `rims`. The frames' line: tail (NULL: none) is appended after "<n> met points sealed" ("; " first),
   for the plant's own words (sa1_skin_file.c's: "no push (the plant is smoothed per pair)") */
void sk_stitch_say_pair(const sa1_context *ctx, const char *ident, const sk_stitch *s, uint32_t flags, uint32_t points, double largest);
void sk_stitch_say_pair_ex(const sa1_context *ctx, const char *ident, const sk_stitch *s, uint32_t flags, uint32_t points, uint32_t rims, double largest);
void sk_stitch_say_frames(const sa1_context *ctx, const char *ident, uint32_t points);
void sk_stitch_say_frames_ex(const sa1_context *ctx, const char *ident, uint32_t points, const char *tail);

#endif /* SA1_SKIN_STITCH_H */
