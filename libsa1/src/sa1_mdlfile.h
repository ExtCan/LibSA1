/*
 * sa1_mdlfile.h - the safe reader of SA Tools model files (.sa1mdl: Ninja Basic models in the Dreamcast layout; a Sonic Adventure DX Mod Loader mod's
 * "basicdxmodel" files are the same files) for skins from files (SA1_API_SKIN_FILE, 1.0.0-beta1b; sadc docs/research/gsa1_100_skins.md 3.2, with the lane
 * sections it adopts: sadc build/research/plan100s/fmt/section.md 4 and plan100s2/dxfmt/section.md 5.2-5.4, plan100s2/modloader/section.md 5.3, 10.1).
 * Internal: not part of the public API. Lane r1b-fmt; FROZEN at the marker r1b-fmt-header.done (other lanes build on it).
 *
 * The file is untrusted: anyone may drop one into a skin folder. Every read is bounded by the buffer the host handed in (computed in 64 bits), every count has a
 * ceiling, the tree walk is a loop with a depth limit, a byte may belong to one kind of structure only, and nothing is kept but the result. The parser never
 * asserts or aborts: a refused file gives one line `skin model <name>: refused: <reason>` through sa1_fail (so it is also sa1_last_error(ctx)) with numbers
 * and offsets only, and a status the host can sort by (SA1_ERR_BAD_FORMAT, SA1_ERR_UNSUPPORTED, SA1_ERR_LIMIT, SA1_ERR_OUT_OF_MEMORY,
 * SA1_ERR_INVALID_ARGUMENT). It touches no world, no game state, no static state and no floating-point mode; any thread that owns ctx; two contexts may parse
 * at once. libsa1 opens no path for a skin: the host reads the file and hands its bytes in; nothing here keeps a pointer into them after a call.
 *
 * The metadata (labels, description, author, any chunk) is walked for its extent only and never read, kept, logged or returned, with ONE exception:
 * sa1m_labels_find compares the strings of LABL entries with the labels of a Mod Loader data INI's items that the host hands in, during that call only; a
 * label is never kept, logged, hashed or returned (only file and node numbers come back).
 *
 * Decisions this header carries (each settled in the lane notes, sadc build/research/r100/r1b-fmt/notes.md):
 *   - Texture numbers 0..255 are read (gsa1_100_skins.md 3.2 [14.1bp], T4). A textured material whose number is 256 or more (attr_texId & 0x3FFFFFFF) gets
 *     note N4 and its SA1_MAT_USE_TEXTURE bit CLEARED in the image, so every reader draws it untextured and no number past 255 ever reaches a set, a shift
 *     or an archive position. The first design's cap of 64 distinct numbers is gone (a 256-number set cannot overflow); no file is refused for its count.
 *   - The image holds only model structures: every byte of [0, size) that no model structure claims (the header, metadata, pads, unclaimed gaps) is zero.
 *     A pointer field the parser did not bound because its count is 0 (a model's points / normals with nbPoint 0, its meshsets with nbMeshset 0, its
 *     materials with nbMat 0 (N7, 1.0.0-beta1b2), every pointer of a meshset with nbMesh 0) is written 0 in the image (RS.6), so every non-zero pointer
 *     in the image is one the parser bounded.
 *   - A meshset's normals (NJS_MESHSET +0x0C) are one 12-byte vector per polygon (nbMesh), the Ninja layout and SA Tools' reading (1.0.0-beta1b2,
 *     lane jit-load; beta 1b took 12 bytes a corner and refused files whose next array follows them). libsa1's readers never read them.
 *   - Arrays shared on purpose (SA Tools reuses one array for two meshsets by its label) are read: claims of one kind that overlap at a whole element
 *     are one structure; two kinds on one byte stay F14.
 *   - The PC game's in-memory layout (28-byte meshsets) is refused (F13) when a model of two or more meshsets fails as 24-byte meshsets but reads as 28-byte
 *     ones with a zero last word, or reads both ways but the 28-byte reading finds more non-empty meshsets (a 2-meshset DX array read at 24 bytes sees an
 *     empty second meshset and would otherwise pass, drawing half the model). One meshset reads the same bytes either way and is accepted. The probes run
 *     after every model's main reading, in model order, on what that reading left of SA1M_MAX_STREAM (a probe that meets its end gives up: no F13), so a
 *     file decodes at most SA1M_MAX_STREAM entries in all, whatever its number of models.
 *   - F17 (a rest pose reaching more than 10,000 units, 3.5 rule 6) and the drawn-tree caps of RS2.7 are r1b-lib's (they need the drawn rule).
 *
 * Failures (the line after "refused: "): F1 the length (16 to 4194304 bytes); F2 not SA1MDL; F3 a Chunk / GameCube / XJ model; F4 a version above 3; F5 the
 * root; F6 a pointer outside the model data; F7 a pointer off its boundary; F8 an object reached twice; F9 a ceiling (LIMIT); F10 a float not finite or out
 * of range; F11 a polygon index or list; F12 a material index (beta 1b also refused a materials pointer with no materials: now N7); F13 the PC layout;
 * F14 two kinds of structure on one byte; F15 out of memory; F16 no context / buffer / out (no line). Notes (the file is read): N1 metadata unreadable;
 * N2 no END chunk; N3 no models; N4 a texture number of 256 or more; N5 per-corner colours that are not opaque white; N6 ignore bits over stored values;
 * N7 a materials pointer with no materials (nbMat 0): not read, written 0, its meshsets drawn untextured. Labels: L1 a LABL chunk of more
 * than 4096 entries (not compared); L2 entries not compared (a string outside its chunk or with no end within 256 bytes); L3 the skin's files pass 16384
 * entries (the items dropped).
 */
#ifndef SA1_MDLFILE_H
#define SA1_MDLFILE_H

#include "sa1_internal.h"

/* ---- ceilings (fmt 4.2 / 4.7) ------------------------------------------------------------------------------------------------------------------------ */
#define SA1M_MIN_FILE           16u
#define SA1M_MAX_FILE           (4u << 20)   /* 4,194,304 bytes a file */
#define SA1M_MAX_NODES          256u         /* objects a file */
#define SA1M_MAX_DEPTH          32u          /* the root level is depth 0 */
#define SA1M_MAX_MODELS         256u         /* distinct NJS_MODELs */
#define SA1M_MAX_MODEL_POINTS   65535u       /* nbPoint (u16 indices) */
#define SA1M_MAX_MODEL_MESHSETS 256u         /* nbMeshset */
#define SA1M_MAX_MODEL_MATS     256u         /* nbMat */
#define SA1M_MAX_MESHSETS       4096u        /* meshsets of the distinct models, counted per model */
#define SA1M_MAX_CORNERS        (1u << 20)   /* corners a meshset (= SA1_MAX_CORNERS) */
#define SA1M_MAX_STREAM         (4u << 20)   /* polygons + corners decoded in a file, F13's probes included: the work bound */
#define SA1M_MAX_DRAW_POINTS    131072u      /* points drawn, a model counted once per node holding it */
#define SA1M_MAX_DRAW_TRIS      262144u      /* triangles drawn, the same way */
#define SA1M_TEX_NUMBERS        256u         /* texture numbers 0..255 are read; 256 and more: N4 */
#define SA1M_MAX_CHUNKS         64u          /* metadata chunks walked */
#define SA1M_MAX_COORD          1.0e4f       /* |position|, |point|, |normal|, |centre|, radius */
#define SA1M_MAX_SCALE          1.0e3f       /* |scale|; 0 allowed (files in use have it) */
#define SA1M_NAME_LOG           96u          /* a log line keeps the last 96 bytes of the host's name after "..." */
/* the labels (gsa1_100_skins.md 3.2 [14.1bq] [RS2.5], 3.13.4) */
#define SA1M_MAX_ITEMS          4096u        /* = SA1_SKIN_ITEMS_MAX */
#define SA1M_LABEL_MAX          255u         /* = SA1_SKIN_LABEL_MAX: a label is 1..255 bytes; a LABL string ends with a NUL within 256 bytes */
#define SA1M_MAX_CHUNK_LABELS   4096u        /* entries a LABL chunk (or a version 1 label table); more: L1, not compared */
#define SA1M_MAX_LABELS         16384u       /* = SA1_SKIN_LABELS_MAX: LABL entries over all of a skin's files; more: L3, the items dropped */

/* sa1m_file.meta: what metadata is present (none of it is read) */
#define SA1M_META_LABELS        1u           /* a LABL chunk (v2, v3) or a label table (v1) */
#define SA1M_META_DESC          2u
#define SA1M_META_AUTHOR        4u
#define SA1M_META_OTHER         8u           /* any other chunk, or a version 0 / 1 animation list */
#define SA1M_META_BROKEN        16u          /* N1 or N2: the walk stopped where it broke */

typedef struct sa1m_node {
    uint32_t off;            /* the NJS_OBJECT's address in the image: its file offset + sa1m_file.base */
    int32_t  parent;         /* node index; -1 at the root level (the root and any siblings of it) */
    int32_t  child, sibling; /* node index of the first child / of the next sibling; -1: none */
    uint32_t depth;          /* the root level is 0 */
    uint32_t flags;          /* eval flags as stored (SA1_EVAL_*; bits above 0x20 kept as they are) */
    uint32_t model;          /* the NJS_MODEL's address in the image; 0: none */
    int32_t  model_index;    /* index into sa1m_file.models; -1: none */
    float    pos[3];         /* as stored: finite, each |v| <= SA1M_MAX_COORD */
    int32_t  ang[3];         /* BAMS, as stored */
    float    scl[3];         /* as stored: finite, each |v| <= SA1M_MAX_SCALE, 0 allowed */
} sa1m_node;

typedef struct sa1m_model {
    uint32_t off;            /* the NJS_MODEL's address in the image */
    uint32_t first_node;     /* the first node (depth-first order) holding it */
    uint32_t uses;           /* nodes holding it */
    uint32_t points;         /* nbPoint */
    uint32_t has_normals;    /* 1: a normals array */
    uint32_t meshsets;       /* nbMeshset */
    uint32_t materials;      /* nbMat */
    uint32_t corners;        /* of all its meshsets */
    uint32_t triangles;      /* as libsa1's two model readers make them: triangles 1, quads 2, strips and N-gons n - 2 each with the degenerate dropped */
    uint32_t triangles_textured;   /* of meshsets whose material (index < nbMat) has SA1_MAT_USE_TEXTURE in the image (after N4) */
    uint32_t nonempty;       /* meshsets with nbMesh > 0 */
    uint32_t vcolors;        /* meshsets with per-corner colours */
    uint32_t texbits[8];     /* the texture numbers 0..255 its meshsets draw with (bit n of texbits[n >> 5]); textured materials only */
    float    centre[3], radius;
} sa1m_model;

typedef struct sa1m_file {
    uint8_t    *image;       /* libsa1's own copy of bytes [0, size) of the file: model structures only, every other byte zero (above) */
    uint32_t    size;        /* the end of the last model structure */
    uint32_t    bytes;       /* the length the host handed over (the success line's "read % bytes") */
    uint32_t    base;        /* image byte i is guest address base + i: 0 after sa1m_parse, then sa1m_relocate's */
    uint32_t    region;      /* the first byte model data may use: 0x10 (versions 0, 2, 3) or 0x18 (version 1); the image is zero below it */
    uint32_t    version;     /* 0..3 */
    uint32_t    root;        /* the root object's address in the image */
    uint32_t    num_nodes, max_depth;
    sa1m_node  *nodes;       /* depth first, child before sibling: the order of sa1_ninja_object (sa1_ninja.c:312) and s_walk; NJS_MOTION's node order */
    uint32_t    num_models;
    sa1m_model *models;      /* in the order nodes first hold them */
    uint32_t    num_meshsets, num_materials;   /* of the distinct models */
    uint32_t    draw_points, draw_tris;        /* per use (a model counted once per node holding it): the success line's vertices, triangles */
    uint32_t    num_texids;
    uint16_t    texids[SA1M_TEX_NUMBERS];      /* the distinct numbers 0..255 of the textured materials (used by a meshset or not), ascending */
    uint32_t    texbits[8];                     /* the same as a set */
    uint32_t    tex_over;    /* textured materials (of the distinct models) whose number is 256 or more: N4, drawn untextured */
    uint32_t    shape;       /* FNV-1a 32 of the parent list (sa1m_shape): a skeleton fingerprint; Sonic's body on the disc is 0xECA11E56 */
    uint32_t    meta;        /* SA1M_META_* */
    uint32_t    chunks;      /* metadata chunks walked, END included (versions 2, 3; 0 for versions 0, 1) */
    uint32_t    hidden;      /* meshed nodes with SA1_EVAL_HIDE */
    uint32_t    flattened;   /* meshed nodes with a scale axis whose magnitude is below 1e-6 (gsa1_100_skins.md 3.5 rule 6 counts it as zero) */
    uint32_t    vcolors;     /* meshsets (of the distinct models) with per-corner colours */
    uint32_t    vcolor_nonwhite;   /* of those, the ones with a word other than 0xFFFFFFFF: N5 */
    uint32_t    unit_over;   /* nodes with UNIT_POS over an offset beyond 1e-4 units, UNIT_ANG over an angle that is not a whole turn (16-bit BAMS) or
                                UNIT_SCL over a scale more than 1e-4 from 1: N6 (SA Tools writes "zero" offsets as 1e-6 and less) */
    uint32_t    num_fixups;
    uint32_t   *fixups;      /* the image offsets of every non-zero pointer field, ascending, each once (what sa1m_relocate moves) */
} sa1m_file;

/* Parses buf[0, len). name: the host's relative path, for log lines only (NULL: "(unnamed)"; the last SA1M_NAME_LOG bytes after "...", printable ASCII and
 * the space kept, any other byte '?'). SA1_OK and *out (free it with sa1m_free); the success line `skin model <name>: read % bytes, SA1MDL v%, % nodes
 * (depth %, shape %08X), % models, % vertices, % triangles, % textures, % metadata chunks (not read)` at SA1_LOG_INFO and the notes. Else *out = NULL, the
 * refusal line, nothing kept and the allocator balanced. buf may be freed or changed after the call. */
sa1_status sa1m_parse(sa1_context *ctx, const uint8_t *buf, size_t len, const char *name, sa1m_file **out);
void       sa1m_free(sa1_context *ctx, sa1m_file *f);

/* Moves the image to guest address `base`: every fixup, every node's off and model, every model's off and root become file offset + base (zero stays
 * zero); repeatable (each call moves from the current base). base must be 16-byte aligned (else SA1_ERR_INVALID_ARGUMENT) and base + size must not pass
 * `limit`, the first address past the caller's window (0: the 32-bit address space) (else SA1_ERR_LIMIT); nothing changes on an error. No line. */
sa1_status sa1m_relocate(sa1m_file *f, uint32_t base, uint32_t limit);

/* A bounded reader over the image (an sa1_guest_read_fn: user = the sa1m_file): n bytes at guest address g, masked with 0x1FFFFFFF as s_read and
 * sa1_view_get mask; NULL below `region` (address 0 included) or past `size`. */
const uint8_t *sa1m_read(void *user, uint32_t g, uint32_t n);

/* FNV-1a 32 (offset basis 0x811C9DC5, prime 0x01000193) over a parent list in depth-first order, each entry two bytes little-endian (-1 as 0xFFFF): the
 * same number sa1m_file.shape holds, for the host's trees too (the disc's body, curled body, ball) */
uint32_t   sa1m_shape(const int32_t *parents, uint32_t n);

/* The host's name as a log line shows it (out at least SA1M_NAME_LOG + 4 bytes; always NUL-terminated) */
void       sa1m_log_name(const char *name, char *out, size_t size);

/* ---- the labels of a Mod Loader data INI (gsa1_100_skins.md 3.2 [14.1bq] [RS2.5], 3.13.4) -------------------------------------------------------------
 * Field for field the same as libsa1.h's sa1_skin_item / sa1_skin_item_info and their constants (gsa1_100_skins.md 3.3), so the caller may hand
 * desc->items and items_out over as they are (tests/mdlfile_test.c checks the layouts at compile time once libsa1.h has SA1_API_SKIN_FILE; the library
 * itself does not, so a header in flight never breaks another lane's build). */
#define SA1M_ITEM_OBJECT        0u           /* an item writing an object entry (modelarray): names a node */
#define SA1M_ITEM_ACTION        1u           /* an animation's object (actionarray, Field=object): names a node */
#define SA1M_ITEM_ATTACH        2u           /* an attach entry (modelsarray): names a model */
#define SA1M_FOUND_NONE         0u           /* in no file compared so far */
#define SA1M_FOUND_NODE         1u           /* node `node` of file `file` */
#define SA1M_FOUND_ATTACH       2u           /* the model of node `node` (the first node holding it) */
#define SA1M_FOUND_OTHER        3u           /* another address: not the start of an object or a model (node SA1M_NONE) */
#define SA1M_FOUND_KIND         4u           /* an object or action item naming a model, or an attach item naming an object (node: the one it names) */
#define SA1M_NONE               0xFFFFFFFFu  /* sa1m_item_info.file / .node: none */

typedef struct sa1m_item {
    uint32_t    kind;        /* SA1M_ITEM_* */
    uint32_t    index;       /* the PC array's index: never used here */
    const char *label;       /* label_len bytes, 1..SA1M_LABEL_MAX, as written (any bytes; compared byte for byte, case-sensitive, as the Mod Loader's map) */
    uint32_t    label_len;
} sa1m_item;

typedef struct sa1m_item_info {
    uint32_t file;           /* the host's file index the label was first found in (the host's order); SA1M_NONE: not found */
    uint32_t found;          /* SA1M_FOUND_* */
    uint32_t node;           /* see SA1M_FOUND_*; SA1M_NONE for NONE / OTHER */
    uint32_t also;           /* how many later files define the label too (the first file wins) */
} sa1m_item_info;

/* One per sa1_skin_check / sa1_skin_preload call: the items sorted once (an index array of at most 4,096 entries, 16 KiB; no hash of any label is made),
 * then sa1m_labels_find per file in the host's order, then sa1m_items_end (frees everything before the call returns). The counters are for the caller's
 * report and log lines. */
typedef struct sa1m_items {
    const sa1m_item *items;
    sa1m_item_info  *out;
    uint32_t         n;
    uint32_t        *order;  /* n indices sorted by label bytes, then index */
    uint8_t         *mark;   /* n bytes: the item was met in the file being compared */
    uint32_t         entries;   /* LABL entries walked over the files so far */
    uint32_t         found;     /* items answered (out[i].file != SA1M_NONE) */
    uint32_t         bad;       /* entries not compared (L2) */
    uint32_t         skipped;   /* chunks of more than 4,096 entries not compared (L1) */
    uint32_t         dropped;   /* 1: the files passed SA1M_MAX_LABELS entries: every answer cleared, no more compared (L3, logged once) */
    uint32_t         files;     /* sa1m_labels_find calls that walked a file */
} sa1m_items;

/* Checks the items (n at most SA1M_MAX_ITEMS; each kind 0..2, label non-NULL, 1..255 bytes; out non-NULL when n > 0), else SA1_ERR_INVALID_ARGUMENT with
 * one line naming the item's index and the fault (never its label), before any file is compared. Sets every out[i] to { SA1M_NONE, SA1M_FOUND_NONE,
 * SA1M_NONE, 0 }. n 0 is valid and allocates nothing. The items and out must stay valid until sa1m_items_end. */
sa1_status sa1m_items_begin(sa1_context *ctx, sa1m_items *s, const sa1m_item *items, uint32_t n, sa1m_item_info *out);
/* Answers the items from the LABL chunks (version 1: the label table at 0x14) of the file f was parsed from: buf / len must be that file's bytes as handed
 * to sa1m_parse (len == f->bytes, the same magic and version; else SA1_ERR_INVALID_ARGUMENT and nothing changes). file_index: the host's index of the file;
 * call in the host's order: the first file defining a label wins, a later one adds to `also`. An entry's address is the file offset of the structure it names
 * (an object: NODE; a model: ATTACH; else OTHER), its string at an offset from the chunk's data (version 3), from the file (version 2: still inside the
 * chunk) or a file pointer (version 1), ended by a NUL within 256 bytes. Bounded: 64 chunks, 4,096 entries a chunk (L1 past it), SA1M_MAX_LABELS entries
 * over all calls (L3: every answer cleared, s->dropped 1, SA1_OK), each entry at most 14 comparisons of at most 255 bytes (a binary search over at most
 * 4,096 sorted items; items of one label are answered together, once a file). Returns SA1_OK. */
sa1_status sa1m_labels_find(sa1_context *ctx, sa1m_items *s, const sa1m_file *f, const uint8_t *buf, size_t len, uint32_t file_index, const char *name);
void       sa1m_items_end(sa1_context *ctx, sa1m_items *s);

#endif /* SA1_MDLFILE_H */
