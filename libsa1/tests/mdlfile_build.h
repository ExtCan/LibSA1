/*
 * tests/mdlfile_build.h - builds .sa1mdl model files from numbers for libsa1's tests (lane r1b-fmt, 1.0.0-beta1b; sadc docs/research/gsa1_100_skins.md 3.2,
 * sadc build/research/plan100s/fmt/section.md 5 T1, plan100s2/dxfmt/section.md 5.4). FROZEN at the marker r1b-fmt-header.done: other lanes' tests may build
 * their files with it. No byte of a game or mod file is in it or in what it makes: every number comes from the caller or from the kits below, every label
 * is the caller's (the kits use two-letter names of their own).
 *
 * Layout (SA Tools' order, little-endian, pointers as file offsets): the 16-byte header (24 for version 1); then, for each model in index order that a node
 * holds: its points, its normals, then for each meshset its polygon list (padded to 4 bytes with zeros), attributes, polygon normals, colours and UVs, then
 * the meshset array, the materials, the model; then the objects in reverse depth-first order (children and later siblings first, the root last); then the
 * metadata: versions 2 and 3 the chunks LABL (labels), the caller's extra chunks, DESC, END; version 1 the label table (its pointer at 0x14) and its strings;
 * version 0 none. The nodes must be listed depth first, child before sibling (the parser's order); mb_build refuses any other order.
 *
 * Use: mb_figure f = {0}; fill it (or a kit); mb_file out; if (mb_build(&f, &out) != 0) fail; ... use out.data / out.size and the expected numbers ...;
 * mb_file_free(&out). Single-threaded per call; no static state.
 */
#ifndef SA1_TEST_MDLFILE_BUILD_H
#define SA1_TEST_MDLFILE_BUILD_H

#include <stddef.h>
#include <stdint.h>

#define MB_USE_TEXTURE 0x00200000u   /* SA1_MAT_USE_TEXTURE */
#define MB_USE_ENV     0x00400000u   /* SA1_MAT_USE_ENV */
#define MB_USE_ALPHA   0x00100000u   /* SA1_MAT_USE_ALPHA */

typedef struct mb_material {
    uint32_t diffuse, specular;      /* ARGB */
    float    exponent;
    uint32_t texid;                  /* the whole attr_texId word (the texture number is & 0x3FFFFFFF) */
    uint32_t attr;                   /* attrflags (SA1_MAT_*) */
} mb_material;

typedef struct mb_meshset {
    uint32_t        type;            /* 0 triangles, 1 quads, 2 N-gons, 3 strips (bits 14-15 of type_matId) */
    uint32_t        material;        /* bits 0-13 of type_matId */
    uint32_t        num_polys;       /* nbMesh */
    const uint16_t *heads;           /* types 2, 3: num_polys headers (count | 0x8000 for the reversed winding); types 0, 1: NULL */
    const uint16_t *idx;             /* every corner's vertex index in polygon order */
    uint32_t        num_corners;     /* entries of idx (types 0, 1: 3 or 4 x num_polys; 2, 3: the sum of the headers' counts) */
    const int16_t  *uv;              /* 2 per corner, or NULL: no UV array */
    const uint32_t *vcolor;          /* 1 per corner, or NULL: no colour array */
    uint32_t        attrs;           /* 1: a per-polygon attribute array (zeros) */
    uint32_t        cnormals;        /* 1: a polygon normals array, one (0, 1, 0) per polygon (the Ninja layout SA Tools writes; 1.0.0-beta1b2);
                                        2: one per corner instead (longer than the reader claims: its tail is not model data) */
} mb_meshset;

typedef struct mb_model {
    uint32_t          num_points;    /* written as nbPoint */
    const float      *points;        /* 3 per point */
    const float      *normals;       /* 3 per point, or NULL: no normals array */
    uint32_t          num_meshsets;
    const mb_meshset *meshsets;
    uint32_t          num_mats;
    const mb_material *mats;
    float             centre[3], radius;
} mb_model;

typedef struct mb_node {
    int32_t  parent;                 /* index of an earlier node; -1: the root level (node 0 is the root; later -1 nodes are its siblings) */
    uint32_t flags;                  /* eval flags */
    int32_t  model;                  /* index into the figure's models; -1: none (nodes may share a model) */
    float    pos[3];
    int32_t  ang[3];                 /* BAMS */
    float    scl[3];
} mb_node;

#define MB_LABEL_NODE  0u            /* the address of node `index` */
#define MB_LABEL_MODEL 1u            /* the address of model `index` (a model no node holds is not written: such a label gets address 0) */
#define MB_LABEL_ADDR  2u            /* the raw address `index` */
typedef struct mb_label {
    uint32_t    what;                /* MB_LABEL_* */
    uint32_t    index;
    const char *text;                /* written with its NUL */
    uint32_t    len;                 /* bytes of text (0: strlen) */
} mb_label;

typedef struct mb_chunk {            /* an extra metadata chunk (versions 2, 3), written after the LABL chunks */
    uint32_t       type;             /* e.g. 0x48545541 AUTH */
    uint32_t       size;
    const uint8_t *data;             /* size bytes (NULL: zeros) */
} mb_chunk;

typedef struct mb_figure {
    uint32_t          version;       /* 0..3 */
    uint32_t          dx;            /* 1: the PC game's in-memory layout: 28-byte meshsets (a zero buffer word after the UVs) and 44-byte models */
    uint32_t          num_nodes;
    const mb_node    *nodes;
    uint32_t          num_models;
    const mb_model   *models;
    uint32_t          num_labels;
    const mb_label   *labels;
    uint32_t          labels_per_chunk;   /* versions 2, 3: split the labels into LABL chunks of this many (0: one chunk) */
    uint32_t          num_chunks;
    const mb_chunk   *chunks;
    const char       *desc;          /* the DESC chunk's text; NULL: no DESC */
    uint32_t          no_end;        /* 1: no END chunk */
} mb_figure;

typedef struct mb_ptr {              /* a pointer field the builder wrote */
    uint32_t off;                    /* its file offset */
    uint32_t value;                  /* the value written (a file offset; 0: none) */
} mb_ptr;

typedef struct mb_file {
    uint8_t  *data;                  /* the file, size bytes (malloc'd) */
    uint32_t  size;
    uint32_t  region;                /* 0x10, or 0x18 for version 1 */
    uint32_t  root;                  /* the root object's offset */
    uint32_t  model_end;             /* the end of the model data (what the parser's size must be) */
    uint32_t  meta;                  /* the word at 0x0C (versions 2, 3: the chunk list; 0: none) */
    uint32_t  label_table;           /* version 1: the word at 0x14; versions 2, 3: the first LABL chunk's offset; 0: none */
    uint32_t *node_off;              /* num_nodes: each object's offset */
    uint32_t *model_off;             /* the figure's num_models: each model's offset; 0: held by no node, not written */
    uint32_t *meshsets_off;          /* the figure's num_models: each model's meshset array (0: none) */
    uint32_t *mats_off;              /* the figure's num_models: each model's materials (0: none) */
    uint32_t *label_entry;           /* num_labels: each label's entry offset (address word; the string word follows) */
    uint32_t *label_str;             /* num_labels: each label's string offset in the file */
    uint32_t  num_ptrs;
    mb_ptr   *ptrs;                  /* every pointer field of every object, model and meshset written, zero ones included */
    /* the expected numbers, computed here from the figure (never by parsing) */
    uint32_t  nodes, depth, shape, models;   /* models: distinct models held by a node */
    uint32_t  draw_points, draw_tris;        /* per use */
    uint32_t *model_tris;            /* the figure's num_models: triangles by libsa1's rules (0 for a model not written) */
    uint32_t  num_texids;            /* distinct numbers 0..255 of textured materials of written models */
    uint32_t  texbits[8];
    uint32_t  tex_over;              /* textured materials of written models with a number of 256 or more */
    uint32_t  chunks;                /* metadata chunks written, END included (versions 2, 3) */
    uint32_t  meshsets, materials;   /* of the written models */
    uint32_t  hidden, flattened, vcolors, vcolor_nonwhite, unit_over;   /* as sa1m_file defines them */
} mb_file;

/* 0 on success; -1 (and *out zeroed) on a figure it cannot write (nodes not depth first, a parent after its child, a model index out of range, the
 * file past 64 MiB, out of memory) */
int  mb_build(const mb_figure *fig, mb_file *out);
void mb_file_free(mb_file *f);
uint32_t mb_rd32(const uint8_t *p);
void mb_wr32(uint8_t *p, uint32_t v);
void mb_wr16(uint8_t *p, uint16_t v);

/* ---- kits: ready-made figures (their arrays live in the kit; mb_kit_free frees them) --------------------------------------------------------------------
 * cube      (fmt 5 T1): 3 nodes (the root holds the cube; node 1 below it holds nothing; node 2 below node 1 holds the cube again), 8 points with normals,
 *           one strip of 14 corners (12 triangles), one textured material of number 0, UVs; labels "aa" "ab" "ac" for the nodes and "ad" for the model;
 *           DESC "test"; any version 0..3.
 * modloader (dxfmt 5.4): version 3 with LABL, DESC, END; two models: a body of 3 meshsets (strips of odd and even corner counts, so two-byte pads follow
 *           odd lists), per-corner colours on every meshset (all FFFFFFFF; nonwhite 1: one word 7FFFFFFF), a textured environment-mapped meshset with no
 *           UV array, a UV value of 256, normals 0.70 long; a head of one meshset at a node with flags 0xD7 on the root; 5 nodes.
 * curled    a 74-node tree (one root above a made-up 73-node skeleton, depth 8) whose nodes 11, 18 and 22 set UNIT_POS / UNIT_ANG over stored offsets
 *           and angles (unit_over 3), one small model at 20 nodes; version 3, labels "c0".."c9" on the first ten nodes.
 * dx        (fmt 4.4 F13): one model in the PC game's layout (28-byte meshsets, 44-byte model) of num_meshsets (1 or 2) strip meshsets.
 * packed    (1.0.0-beta1b2, lane jit-load; the layouts of newer Mod Loader packs, made from this kit's own numbers): version 3, 2 nodes; the root's
 *           model: 10 points with normals, 3 meshsets (strips 4/5/6, strips 4/4, two triangles: 15 triangles), each with a polygon normals array (one per
 *           polygon) followed by its UVs, 3 textured materials 1..3; node 1's model: 6 points with normals, no meshsets, no materials. The caller may
 *           point that model's meshset and material pointers at the model itself after mb_build (the empty lists as those packs store them). */
typedef struct mb_kit {
    mb_figure   fig;
    mb_node    *nodes;
    mb_model   *models;
    mb_meshset *meshsets;
    mb_material *mats;
    mb_label   *labels;
    float      *floats;
    uint16_t   *u16s;
    int16_t    *s16s;
    uint32_t   *u32s;
    char       *text;
} mb_kit;

int  mb_kit_cube(mb_kit *k, uint32_t version);
int  mb_kit_modloader(mb_kit *k, int nonwhite);
int  mb_kit_curled(mb_kit *k);
int  mb_kit_dx(mb_kit *k, uint32_t num_meshsets);
int  mb_kit_packed(mb_kit *k);
void mb_kit_free(mb_kit *k);

#endif /* SA1_TEST_MDLFILE_BUILD_H */
