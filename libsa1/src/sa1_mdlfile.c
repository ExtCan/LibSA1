/*
 * sa1_mdlfile.c - the safe reader of SA Tools model files (.sa1mdl) for skins from files (SA1_API_SKIN_FILE, 1.0.0-beta1b). See sa1_mdlfile.h: the
 * contract, the failures F1-F16, the notes N1-N6 and L1-L3. Lane r1b-fmt; design sadc docs/research/gsa1_100_skins.md 3.2, sadc build/research/plan100s/
 * fmt/section.md 4 (the specification of every field's bound, 4.4) and plan100s2/dxfmt/section.md 5.2, plan100s2/modloader/section.md 5.3 / 10.1.
 *
 * The format (fmt 2, stated in this project's own words from measurement and from the Ninja layouts libsa1 already reads, sa1_ninja.c:5-29; no SA Tools
 * code or text copied: its repository names no licence): a 16-byte header (magic "SA1MDL\0", a version byte, the root object's file offset at 0x08, at
 * 0x0C the metadata chunk list (versions 2, 3) or an animation-name list (0, 1); version 1 also a label table at 0x14), the model data (Ninja Basic, the
 * Dreamcast layout: NJS_OBJECT 0x34, NJS_MODEL 0x28, NJS_MESHSET 0x18, NJS_MATERIAL 0x14, u16 polygon lists, s16 UVs, u32 colours), then the chunks
 * (u32 type, u32 size, the data; END last). Pointers are file offsets; 0 is none (offset 0 is the header).
 *
 * Order of work (fmt 4.3; each step stops at its first failure): the header; the metadata extents (never fatal: N1, N2); the tree (an explicit stack of
 * SA1M_MAX_DEPTH + 1 entries); the models' headers (counts, pointers, the per-use points budget before any array is read); their arrays and meshsets (every
 * polygon list decoded under the bounds); the F13 discriminator's probes, in model order, on what the main reading left of the one work budget (so a file
 * decodes at most SA1M_MAX_STREAM entries in all); the triangles budget; the overlap sweep of every claimed structure (F14); the image.
 * Arithmetic: offsets are u32 from the file compared with the length in 64 bits; no pointer is formed before its bound check; no VLA, no alloca, no
 * recursion; allocations are sized from counts already under their ceilings.
 */
#include "sa1_mdlfile.h"

#include <stdio.h>

/* ---- the kinds of structure (claims) -------------------------------------------------------------------------------------------------------------- */
/* K_PNORMALS: a meshset's normals (NJS_MESHSET +0x0C) are one vector per polygon (nbMesh of them), the Ninja layout and the count SA Tools reads them
   with (jit-load, 1.0.0-beta1b2: MEASURED on the owner's newer Mod Loader packs, numbers only, sadc build/research/jitfix/jit-load/NOTES.md: their
   meshsets' arrays lie back to back at 12 x nbMesh bytes each, then the UVs). Beta 1b claimed 12 bytes per corner and refused those files as "a corner
   normals array and a UV array overlap". No libsa1 reader reads them (sa1_pose.c and sa1_ninja.c take the model's per-point normals): they are bounded,
   claimed and kept in the image only. */
enum {
    K_HEADER, K_META, K_OBJECT, K_MODEL, K_MESHSETS, K_MATERIALS, K_POINTS, K_NORMALS, K_POLY, K_UV, K_COLOURS, K_ATTRS, K_PNORMALS, K_KINDS
};
static const uint32_t k_elem[K_KINDS] = { 1u, 1u, 0x34u, 0x28u, 24u, 20u, 12u, 12u, 2u, 4u, 4u, 4u, 12u };
static const char *const k_name[K_KINDS] = {
    "header", "metadata chunk", "object", "model", "meshset array", "material array", "points array", "normals array", "polygon list", "UV array",
    "colour array", "attribute array", "polygon normals array"
};

#define MF_MAX_CLAIMS (1u + 2u + SA1M_MAX_CHUNKS + SA1M_MAX_NODES + 5u * SA1M_MAX_MODELS + 5u * SA1M_MAX_MESHSETS)
#define MF_MAX_PTRS   (3u * SA1M_MAX_NODES + 4u * SA1M_MAX_MODELS + 5u * SA1M_MAX_MESHSETS)

#define MF_CHUNK_LABL 0x4C42414Cu
#define MF_CHUNK_DESC 0x43534544u
#define MF_CHUNK_AUTH 0x48545541u
#define MF_CHUNK_END  0x00444E45u

typedef struct mf_claim {
    uint32_t off, len, kind, pad;
} mf_claim;

typedef struct mf_model {
    uint32_t off;                       /* file offset */
    uint32_t pts, nrm, msp, matp;       /* the pointer words */
    uint32_t np, nms, nmat;
} mf_model;

typedef struct mf_ms {                  /* one meshset as read */
    uint32_t type, mat, nmesh, corners, tris, bytes;
    uint32_t polys, attrs, pnrm, cols, uvs;
    uint32_t work;                      /* the entries its decoding was allowed so far (each after its budget check): on success nmesh + corners */
} mf_ms;

typedef struct mf {
    sa1_context   *ctx;
    const uint8_t *buf;
    uint32_t       len, region, version;
    char           name[SA1M_NAME_LOG + 8u];
    sa1_status     err;
    char           why[320];
    char           meta_note[160];
    int32_t        meta_level;
    sa1m_node      nodes[SA1M_MAX_NODES];
    uint32_t       num_nodes, max_depth;
    sa1m_model     models[SA1M_MAX_MODELS];
    mf_model       mm[SA1M_MAX_MODELS];
    uint32_t       num_models;
    mf_claim      *claims;
    uint32_t       num_claims;
    uint32_t      *ptrs;
    uint32_t       num_ptrs;
    uint32_t      *zaps;
    uint32_t       num_zaps;
    uint32_t       stream, num_meshsets, num_materials;
    uint32_t       probe_work;          /* entries the F13 probes decoded: stream + probe_work <= SA1M_MAX_STREAM, the file's one work budget */
    uint8_t        probe[SA1M_MAX_MODELS];   /* F13's probe of each model: 0 none, 1 the 24-byte reading failed, 2 it passed (mf_run) */
    uint64_t       draw_points, draw_tris;
    uint32_t       texbits[8];
    uint32_t       tex_over, over_model, over_mat, over_num;
    uint32_t       meta, chunks;
    uint32_t       hidden, flattened, vcolors, vcolor_nonwhite, unit_over, ms_total;
    uint8_t        mat_unread[SA1M_MAX_MODELS];   /* N7: 1 = the model's materials pointer is set with nbMat 0 (not read, written 0) */
    uint32_t       num_mat_unread, mat_unread_ms;  /* N7's models, and their meshsets that draw (untextured, as with no pointer) */
} mf;

/* ---- small helpers -------------------------------------------------------------------------------------------------------------------------------- */
static sa1_status mf_err(mf *m, sa1_status st, const char *fmt, ...) SA1_PRINTF(3, 4);
static sa1_status mf_err(mf *m, sa1_status st, const char *fmt, ...)
{
    va_list ap;
    if (m->err == SA1_OK) {
        va_start(ap, fmt);
        vsnprintf(m->why, sizeof m->why, fmt, ap);
        va_end(ap);
        m->err = st;
    }
    return st;
}

static void mf_meta_note(mf *m, int32_t level, const char *fmt, ...) SA1_PRINTF(3, 4);
static void mf_meta_note(mf *m, int32_t level, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m->meta_note, sizeof m->meta_note, fmt, ap);
    va_end(ap);
    m->meta_level = level;
    m->meta |= SA1M_META_BROKEN;
}

/* o .. o + n inside the model region of the file (fmt 4.4's inside(o, n)), in 64 bits */
static int mf_inside(const mf *m, uint32_t o, uint64_t n)
{
    return o >= m->region && o <= m->len && n <= (uint64_t)(m->len - o);
}

static int mf_good(float v, float lim)
{
    return sa1_finite(v) && fabsf(v) <= lim;
}

static int mf_good3(const uint8_t *p, float lim)
{
    return mf_good(sa1_rdf32(p), lim) && mf_good(sa1_rdf32(p + 4), lim) && mf_good(sa1_rdf32(p + 8), lim);
}

static void mf_wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static sa1_status mf_claim_add(mf *m, uint32_t kind, uint32_t off, uint64_t len)
{
    mf_claim *c;
    if (len == 0u)
        return SA1_OK;
    if (m->num_claims >= MF_MAX_CLAIMS)
        return mf_err(m, SA1_ERR_LIMIT, "more than %u structures", (unsigned)MF_MAX_CLAIMS);
    c = &m->claims[m->num_claims++];
    c->off = off;
    c->len = (uint32_t)len;
    c->kind = kind;
    c->pad = 0;
    return SA1_OK;
}

/* a pointer field at `field` holding the non-zero `value` the parser bounded: relocated by sa1m_relocate */
static sa1_status mf_ptr(mf *m, uint32_t field, uint32_t value)
{
    if (value == 0u)
        return SA1_OK;
    if (m->num_ptrs >= MF_MAX_PTRS)
        return mf_err(m, SA1_ERR_LIMIT, "more than %u pointers", (unsigned)MF_MAX_PTRS);
    m->ptrs[m->num_ptrs++] = field;
    return SA1_OK;
}

/* a pointer field the parser did not bound (its count is 0): written 0 in the image (RS.6) */
static sa1_status mf_zap(mf *m, uint32_t field, uint32_t value)
{
    if (value == 0u)
        return SA1_OK;
    if (m->num_zaps >= MF_MAX_PTRS)
        return mf_err(m, SA1_ERR_LIMIT, "more than %u pointers", (unsigned)MF_MAX_PTRS);
    m->zaps[m->num_zaps++] = field;
    return SA1_OK;
}

static int mf_claim_less(const mf_claim *a, const mf_claim *b)
{
    if (a->off != b->off)
        return a->off < b->off;
    if (a->kind != b->kind)
        return a->kind < b->kind;
    return a->len < b->len;
}

/* heap sorts (no recursion, no extra memory) */
static void mf_sift_claims(mf_claim *c, uint32_t root, uint32_t n)
{
    for (;;) {
        uint32_t big = root, l = 2u * root + 1u, r = l + 1u;
        mf_claim t;
        if (l < n && mf_claim_less(&c[big], &c[l]))
            big = l;
        if (r < n && mf_claim_less(&c[big], &c[r]))
            big = r;
        if (big == root)
            return;
        t = c[root];
        c[root] = c[big];
        c[big] = t;
        root = big;
    }
}

static void mf_sort_claims(mf_claim *c, uint32_t n)
{
    uint32_t i;
    if (n < 2u)
        return;
    for (i = n / 2u; i-- > 0u;)
        mf_sift_claims(c, i, n);
    for (i = n - 1u; i > 0u; i--) {
        mf_claim t = c[0];
        c[0] = c[i];
        c[i] = t;
        mf_sift_claims(c, 0, i);
    }
}

static void mf_sift_u32(uint32_t *a, uint32_t root, uint32_t n)
{
    for (;;) {
        uint32_t big = root, l = 2u * root + 1u, r = l + 1u, t;
        if (l < n && a[big] < a[l])
            big = l;
        if (r < n && a[big] < a[r])
            big = r;
        if (big == root)
            return;
        t = a[root];
        a[root] = a[big];
        a[big] = t;
        root = big;
    }
}

/* sorts a[0, n) ascending and removes repeats; returns the new count */
static uint32_t mf_sort_unique(uint32_t *a, uint32_t n)
{
    uint32_t i, k;
    if (n < 2u)
        return n;
    for (i = n / 2u; i-- > 0u;)
        mf_sift_u32(a, i, n);
    for (i = n - 1u; i > 0u; i--) {
        uint32_t t = a[0];
        a[0] = a[i];
        a[i] = t;
        mf_sift_u32(a, 0, i);
    }
    for (i = 1u, k = 1u; i < n; i++)
        if (a[i] != a[k - 1u])
            a[k++] = a[i];
    return k;
}

uint32_t sa1m_shape(const int32_t *parents, uint32_t n)
{
    uint32_t h = 0x811C9DC5u, i;
    for (i = 0; parents != NULL && i < n; i++) {
        uint32_t v = (uint32_t)parents[i] & 0xFFFFu;
        h = (h ^ (v & 0xFFu)) * 0x01000193u;
        h = (h ^ (v >> 8)) * 0x01000193u;
    }
    return h;
}

void sa1m_log_name(const char *name, char *out, size_t size)
{
    static const char unnamed[] = "(unnamed)";
    size_t n = 0, i, start, o = 0;
    if (out == NULL || size == 0u)
        return;
    if (name == NULL)
        name = unnamed;
    while (n < 4096u && name[n] != 0)
        n++;
    start = n > SA1M_NAME_LOG ? n - SA1M_NAME_LOG : 0u;
    if (start > 0u) {
        for (i = 0; i < 3u && o + 1u < size; i++)
            out[o++] = '.';
    }
    for (i = start; i < n && o + 1u < size; i++) {
        unsigned char ch = (unsigned char)name[i];
        out[o++] = (char)((ch >= 0x20u && ch < 0x7Fu) ? ch : '?');
    }
    out[o] = 0;
}

/* ---- the metadata extents (fmt 4.3 step 2; never fatal) ------------------------------------------------------------------------------------------- */
static sa1_status mf_meta(mf *m)
{
    const uint8_t *b = m->buf;
    sa1_status st = SA1_OK;
    if (m->version >= 2u) {
        uint32_t c = sa1_rd32(b + 0x0C);
        if (c == 0u)
            return SA1_OK;
        if ((c & 3u) != 0u || !mf_inside(m, c, 0)) {
            mf_meta_note(m, SA1_LOG_WARN, "metadata from 0x%X unreadable (%s): ignored", (unsigned)c,
                         (c & 3u) != 0u ? "not on a 4-byte boundary" : "outside the file");
            return SA1_OK;
        }
        for (;;) {
            uint32_t type, size;
            if (m->chunks >= SA1M_MAX_CHUNKS) {
                mf_meta_note(m, SA1_LOG_WARN, "metadata from 0x%X unreadable (more than %u chunks): ignored", (unsigned)c,
                             (unsigned)SA1M_MAX_CHUNKS);
                break;
            }
            if (c == m->len) {
                mf_meta_note(m, SA1_LOG_WARN, "no END chunk: metadata ignored past 0x%X", (unsigned)c);
                break;
            }
            if (!mf_inside(m, c, 8)) {
                mf_meta_note(m, SA1_LOG_WARN, "metadata from 0x%X unreadable (a chunk header runs past the end of the file): ignored", (unsigned)c);
                break;
            }
            type = sa1_rd32(b + c);
            size = sa1_rd32(b + c + 4u);
            if ((uint64_t)size > (uint64_t)m->len - c - 8u) {
                mf_meta_note(m, SA1_LOG_WARN, "metadata from 0x%X unreadable (a chunk of %u bytes runs past the end of the file): ignored",
                             (unsigned)c, (unsigned)size);
                break;
            }
            st = mf_claim_add(m, K_META, c, 8u + (uint64_t)size);
            if (st != SA1_OK)
                return st;
            m->chunks++;
            if (type == MF_CHUNK_END)
                break;
            m->meta |= type == MF_CHUNK_LABL ? SA1M_META_LABELS : type == MF_CHUNK_DESC ? SA1M_META_DESC :
                       type == MF_CHUNK_AUTH ? SA1M_META_AUTHOR : SA1M_META_OTHER;
            c = c + 8u + size;
        }
        return SA1_OK;
    }
    /* versions 0, 1: an animation-name list at 0x0C (pointers ended by -1); version 1: a label table at 0x14 (8-byte entries ended by address -1) */
    {
        uint32_t t, which;
        for (which = 0; which < (m->version == 1u ? 2u : 1u); which++) {
            uint32_t ent = which == 0u ? 4u : 8u, cnt = 0, ok = 1;
            t = sa1_rd32(b + (which == 0u ? 0x0Cu : 0x14u));
            if (t == 0u)
                continue;
            if ((t & 3u) != 0u || !mf_inside(m, t, ent)) {
                mf_meta_note(m, SA1_LOG_WARN, "metadata from 0x%X unreadable (%s): ignored", (unsigned)t,
                             (t & 3u) != 0u ? "not on a 4-byte boundary" : "outside the file");
                continue;
            }
            for (;;) {
                if (!mf_inside(m, t, (uint64_t)ent * (cnt + 1u))) {
                    mf_meta_note(m, SA1_LOG_WARN, "metadata from 0x%X unreadable (its list runs past the end of the file): ignored", (unsigned)t);
                    ok = 0;
                    break;
                }
                if (sa1_rd32(b + t + ent * cnt) == 0xFFFFFFFFu)
                    break;
                if (++cnt > SA1M_MAX_CHUNK_LABELS) {
                    mf_meta_note(m, SA1_LOG_WARN, "metadata from 0x%X unreadable (a list of more than %u entries): ignored", (unsigned)t,
                                 (unsigned)SA1M_MAX_CHUNK_LABELS);
                    ok = 0;
                    break;
                }
            }
            if (!ok)
                continue;
            st = mf_claim_add(m, K_META, t, (uint64_t)ent * (cnt + 1u));
            if (st != SA1_OK)
                return st;
            m->meta |= which == 0u ? SA1M_META_OTHER : SA1M_META_LABELS;
        }
    }
    return SA1_OK;
}

/* ---- the tree (fmt 4.5) --------------------------------------------------------------------------------------------------------------------------- */
typedef struct mf_pend {
    uint32_t addr;
    int32_t  parent, prev;
    uint32_t depth;
} mf_pend;

/* the object pointer `v` of node n's field `what`: 0, or aligned and inside (F7, F6) */
static sa1_status mf_obj_ptr(mf *m, uint32_t n, const char *what, uint32_t v, uint32_t size)
{
    if (v == 0u)
        return SA1_OK;
    if ((v & 3u) != 0u)
        return mf_err(m, SA1_ERR_BAD_FORMAT, "node %u: its %s at 0x%X is not on a 4-byte boundary", (unsigned)n, what, (unsigned)v);
    if (!mf_inside(m, v, size))
        return mf_err(m, SA1_ERR_BAD_FORMAT, "node %u: its %s at 0x%X is outside the model data", (unsigned)n, what, (unsigned)v);
    return SA1_OK;
}

static int32_t mf_model_of(mf *m, uint32_t off, uint32_t node)
{
    uint32_t k;
    for (k = 0; k < m->num_models; k++) {
        if (m->mm[k].off == off) {
            m->models[k].uses++;
            return (int32_t)k;
        }
    }
    if (m->num_models >= SA1M_MAX_MODELS) {
        mf_err(m, SA1_ERR_LIMIT, "more than %u models", (unsigned)SA1M_MAX_MODELS);
        return -1;
    }
    k = m->num_models++;
    memset(&m->mm[k], 0, sizeof m->mm[k]);
    memset(&m->models[k], 0, sizeof m->models[k]);
    m->mm[k].off = off;
    m->models[k].off = off;
    m->models[k].first_node = node;
    m->models[k].uses = 1;
    return (int32_t)k;
}

static sa1_status mf_tree(mf *m, uint32_t root)
{
    mf_pend stack[SA1M_MAX_DEPTH + 1u], cur;
    uint32_t sp = 0, i, k;
    sa1_status st;
    cur.addr = root;
    cur.parent = -1;
    cur.prev = -1;
    cur.depth = 0;
    for (;;) {
        if (cur.addr != 0u) {
            uint32_t n = m->num_nodes, a = cur.addr, mp, ch, sib, any;
            const uint8_t *p;
            sa1m_node *nd;
            if (n >= SA1M_MAX_NODES)
                return mf_err(m, SA1_ERR_LIMIT, "more than %u nodes", (unsigned)SA1M_MAX_NODES);
            if (cur.depth > SA1M_MAX_DEPTH)
                return mf_err(m, SA1_ERR_LIMIT, "deeper than %u", (unsigned)SA1M_MAX_DEPTH);
            for (i = 0; i < n; i++)
                if (m->nodes[i].off == a)
                    return mf_err(m, SA1_ERR_BAD_FORMAT, "node %u: the object at 0x%X is reached twice (a loop or a shared object)",
                                  (unsigned)n, (unsigned)a);
            /* a is aligned and inside: its pointer was checked when it was read (the root: F5) */
            st = mf_claim_add(m, K_OBJECT, a, 0x34u);
            if (st != SA1_OK)
                return st;
            p = m->buf + a;
            nd = &m->nodes[n];
            memset(nd, 0, sizeof *nd);
            nd->off = a;
            nd->parent = cur.parent;
            nd->child = -1;
            nd->sibling = -1;
            nd->depth = cur.depth;
            nd->flags = sa1_rd32(p);
            nd->model_index = -1;
            for (k = 0; k < 3u; k++) {
                nd->pos[k] = sa1_rdf32(p + 8u + 4u * k);
                nd->ang[k] = sa1_rds32(p + 0x14u + 4u * k);
                nd->scl[k] = sa1_rdf32(p + 0x20u + 4u * k);
            }
            if (!mf_good(nd->pos[0], SA1M_MAX_COORD) || !mf_good(nd->pos[1], SA1M_MAX_COORD) || !mf_good(nd->pos[2], SA1M_MAX_COORD))
                return mf_err(m, SA1_ERR_BAD_FORMAT, "node %u: its position is not a finite number or is beyond 10000", (unsigned)n);
            if (!mf_good(nd->scl[0], SA1M_MAX_SCALE) || !mf_good(nd->scl[1], SA1M_MAX_SCALE) || !mf_good(nd->scl[2], SA1M_MAX_SCALE))
                return mf_err(m, SA1_ERR_BAD_FORMAT, "node %u: its scale is not a finite number or is beyond 1000", (unsigned)n);
            mp = sa1_rd32(p + 4u);
            ch = sa1_rd32(p + 0x2Cu);
            sib = sa1_rd32(p + 0x30u);
            st = mf_obj_ptr(m, n, "model", mp, 0x28u);
            if (st == SA1_OK)
                st = mf_obj_ptr(m, n, "child", ch, 0x34u);
            if (st == SA1_OK)
                st = mf_obj_ptr(m, n, "sibling", sib, 0x34u);
            if (st != SA1_OK)
                return st;
            if (mp != 0u) {
                nd->model_index = mf_model_of(m, mp, n);
                if (nd->model_index < 0)
                    return m->err;
                nd->model = mp;
            }
            st = mf_ptr(m, a + 4u, mp);
            if (st == SA1_OK)
                st = mf_ptr(m, a + 0x2Cu, ch);
            if (st == SA1_OK)
                st = mf_ptr(m, a + 0x30u, sib);
            if (st != SA1_OK)
                return st;
            if (cur.prev >= 0)
                m->nodes[cur.prev].sibling = (int32_t)n;
            else if (cur.parent >= 0)
                m->nodes[cur.parent].child = (int32_t)n;
            if (cur.depth > m->max_depth)
                m->max_depth = cur.depth;
            if (mp != 0u) {
                if (nd->flags & SA1_EVAL_HIDE)
                    m->hidden++;
                if (fabsf(nd->scl[0]) < 1e-6f || fabsf(nd->scl[1]) < 1e-6f || fabsf(nd->scl[2]) < 1e-6f)
                    m->flattened++;
            }
            /* N6: an ignore bit over a stored value that changes the figure: an offset beyond 1e-4 units (SA Tools writes "zero" offsets as values of
               1e-6 and less: MEASURED on the owner's files, numbers only, r100/r1b-fmt notes), an angle that is not a whole turn, a scale more than
               1e-4 from 1 */
            any = 0;
            if ((nd->flags & SA1_EVAL_UNIT_POS) && (fabsf(nd->pos[0]) > 1e-4f || fabsf(nd->pos[1]) > 1e-4f || fabsf(nd->pos[2]) > 1e-4f))
                any = 1;
            if ((nd->flags & SA1_EVAL_UNIT_ANG) && (((uint32_t)nd->ang[0] & 0xFFFFu) != 0u || ((uint32_t)nd->ang[1] & 0xFFFFu) != 0u ||
                                                    ((uint32_t)nd->ang[2] & 0xFFFFu) != 0u))
                any = 1;
            if ((nd->flags & SA1_EVAL_UNIT_SCL) && (fabsf(nd->scl[0] - 1.0f) > 1e-4f || fabsf(nd->scl[1] - 1.0f) > 1e-4f || fabsf(nd->scl[2] - 1.0f) > 1e-4f))
                any = 1;
            m->unit_over += any;
            m->num_nodes = n + 1u;
            if (sp > SA1M_MAX_DEPTH)
                return mf_err(m, SA1_ERR_LIMIT, "deeper than %u", (unsigned)SA1M_MAX_DEPTH);
            stack[sp].addr = sib;       /* the sibling continues after the child's subtree */
            stack[sp].parent = cur.parent;
            stack[sp].prev = (int32_t)n;
            stack[sp].depth = cur.depth;
            sp++;
            cur.addr = ch;
            cur.parent = (int32_t)n;
            cur.prev = -1;
            cur.depth = cur.depth + 1u;
        } else {
            if (sp == 0u)
                break;
            cur = stack[--sp];
        }
    }
    return SA1_OK;
}

/* ---- the models (fmt 4.4) ------------------------------------------------------------------------------------------------------------------------- */
/* a model's array `what` at v: 0 when not required (none), else aligned and inside (F7, F6) */
static sa1_status mf_model_array(mf *m, uint32_t moff, const char *what, uint32_t v, uint32_t align, uint64_t bytes, int required)
{
    if (v == 0u && !required)
        return SA1_OK;
    if ((v % align) != 0u)
        return mf_err(m, SA1_ERR_BAD_FORMAT, "the model at 0x%X: its %s at 0x%X is not on a %u-byte boundary", (unsigned)moff, what, (unsigned)v,
                      (unsigned)align);
    if (!mf_inside(m, v, bytes))
        return mf_err(m, SA1_ERR_BAD_FORMAT, "the model at 0x%X: its %s (0x%X, %u bytes) is outside the model data", (unsigned)moff, what,
                      (unsigned)v, (unsigned)bytes);
    return SA1_OK;
}

/* the counts, pointers and bounds of every distinct model, and the per-use points budget, before any array is read */
static sa1_status mf_model_heads(mf *m)
{
    uint64_t pts = 0;
    uint32_t k, j;
    sa1_status st;
    for (k = 0; k < m->num_models; k++) {
        mf_model *mm = &m->mm[k];
        sa1m_model *md = &m->models[k];
        const uint8_t *p = m->buf + mm->off;
        int32_t snp = sa1_rds32(p + 8u);
        int good = 1;
        if (snp < 0 || (uint32_t)snp > SA1M_MAX_MODEL_POINTS)
            return mf_err(m, SA1_ERR_LIMIT, "the model at 0x%X: %d vertices (at most %u)", (unsigned)mm->off, (int)snp,
                          (unsigned)SA1M_MAX_MODEL_POINTS);
        mm->np = (uint32_t)snp;
        mm->nms = sa1_rd16(p + 0x14u);
        mm->nmat = sa1_rd16(p + 0x16u);
        if (mm->nms > SA1M_MAX_MODEL_MESHSETS)
            return mf_err(m, SA1_ERR_LIMIT, "the model at 0x%X: %u meshsets (at most %u)", (unsigned)mm->off, (unsigned)mm->nms,
                          (unsigned)SA1M_MAX_MODEL_MESHSETS);
        if (mm->nmat > SA1M_MAX_MODEL_MATS)
            return mf_err(m, SA1_ERR_LIMIT, "the model at 0x%X: %u materials (at most %u)", (unsigned)mm->off, (unsigned)mm->nmat,
                          (unsigned)SA1M_MAX_MODEL_MATS);
        for (j = 0; j < 3u; j++) {
            md->centre[j] = sa1_rdf32(p + 0x18u + 4u * j);
            good &= mf_good(md->centre[j], SA1M_MAX_COORD);
        }
        md->radius = sa1_rdf32(p + 0x24u);
        if (!good || !mf_good(md->radius, SA1M_MAX_COORD) || md->radius < 0.0f)
            return mf_err(m, SA1_ERR_BAD_FORMAT, "the model at 0x%X: its centre or radius is not a finite number, is beyond 10000 or is below 0",
                          (unsigned)mm->off);
        mm->pts = sa1_rd32(p);
        mm->nrm = sa1_rd32(p + 4u);
        mm->msp = sa1_rd32(p + 0x0Cu);
        mm->matp = sa1_rd32(p + 0x10u);
        md->points = mm->np;
        md->meshsets = mm->nms;
        md->materials = mm->nmat;
        if (mm->np > 0u) {
            st = mf_model_array(m, mm->off, "points array", mm->pts, 4u, 12ull * mm->np, 1);
            if (st == SA1_OK)
                st = mf_model_array(m, mm->off, "normals array", mm->nrm, 4u, 12ull * mm->np, 0);
            if (st == SA1_OK)
                st = mf_ptr(m, mm->off, mm->pts);
            if (st == SA1_OK)
                st = mf_ptr(m, mm->off + 4u, mm->nrm);
            md->has_normals = mm->nrm != 0u;
        } else {
            st = mf_zap(m, mm->off, mm->pts);
            if (st == SA1_OK)
                st = mf_zap(m, mm->off + 4u, mm->nrm);
            mm->pts = mm->nrm = 0;
        }
        if (st != SA1_OK)
            return st;
        if (mm->nms > 0u) {
            st = mf_model_array(m, mm->off, "meshset array", mm->msp, 4u, 24ull * mm->nms, 1);
            if (st == SA1_OK)
                st = mf_ptr(m, mm->off + 0x0Cu, mm->msp);
        } else {
            st = mf_zap(m, mm->off + 0x0Cu, mm->msp);
            mm->msp = 0;
        }
        if (st != SA1_OK)
            return st;
        if (mm->nmat > 0u) {
            st = mf_model_array(m, mm->off, "material array", mm->matp, 4u, 20ull * mm->nmat, 1);
            if (st == SA1_OK)
                st = mf_ptr(m, mm->off + 0x10u, mm->matp);
            if (st != SA1_OK)
                return st;
        } else if (mm->matp != 0u) {
            /* N7 (jit-load, 1.0.0-beta1b2): nbMat 0 with the pointer set. A count of 0 reads no materials, whatever the pointer holds: SA Tools reads
               it so, and the owner's newer Mod Loader packs carry it (MEASURED, numbers only: models of points only, no meshsets, the meshset and
               material pointers both the model's own address). Like every pointer whose count is 0 (RS.6) it is never followed and is written 0 in
               the image, so a file does not get the game's read past nbMat (sa1_pose.c:1274-1278: the game's Light Speed aura relies on it) and its
               meshsets draw untextured, exactly as with no pointer. Beta 1b refused the file (F12). */
            st = mf_zap(m, mm->off + 0x10u, mm->matp);
            if (st != SA1_OK)
                return st;
            mm->matp = 0;
            m->mat_unread[k] = 1;
            m->num_mat_unread++;
        }
        st = mf_claim_add(m, K_MODEL, mm->off, 0x28u);
        if (st != SA1_OK)
            return st;
        m->num_meshsets += mm->nms;
        if (m->num_meshsets > SA1M_MAX_MESHSETS)
            return mf_err(m, SA1_ERR_LIMIT, "more than %u meshsets", (unsigned)SA1M_MAX_MESHSETS);
        m->num_materials += mm->nmat;
        pts += (uint64_t)md->uses * mm->np;
    }
    if (pts > SA1M_MAX_DRAW_POINTS)
        return mf_err(m, SA1_ERR_LIMIT, "the figure draws %u vertices (at most %u)", (unsigned)(pts > 0xFFFFFFFFu ? 0xFFFFFFFFu : pts),
                      (unsigned)SA1M_MAX_DRAW_POINTS);
    m->draw_points = pts;
    return SA1_OK;
}

#define MS_FAIL(st, ...) return probe ? (st) : mf_err(m, (st), __VA_ARGS__)

/* an optional array of meshset `index` of the model at moff */
static sa1_status mf_ms_array(mf *m, int probe, uint32_t moff, uint32_t index, const char *what, uint32_t v, uint32_t align, uint64_t bytes)
{
    if (v == 0u)
        return SA1_OK;
    if ((v % align) != 0u)
        MS_FAIL(SA1_ERR_BAD_FORMAT, "the model at 0x%X, meshset %u: its %s at 0x%X is not on a %u-byte boundary", (unsigned)moff, (unsigned)index,
                what, (unsigned)v, (unsigned)align);
    if (!mf_inside(m, v, bytes))
        MS_FAIL(SA1_ERR_BAD_FORMAT, "the model at 0x%X, meshset %u: its %s (0x%X, %u bytes) is outside the model data", (unsigned)moff,
                (unsigned)index, what, (unsigned)v, (unsigned)bytes);
    return SA1_OK;
}

/* reads meshset `index` of model k at file offset ms (its first 24 bytes) under the bounds; *stream counts polygons + corners (added on success; on a
   failure r->work holds the entries decoded up to it, for the caller to charge). probe 1 (the F13 discriminator): no line, nothing recorded */
static sa1_status mf_ms_read(mf *m, uint32_t k, uint32_t index, uint32_t ms, int probe, uint32_t *stream, mf_ms *r)
{
    const mf_model *mm = &m->mm[k];
    const uint8_t *p = m->buf + ms;
    uint32_t tm = sa1_rd16(p), i, pos = 0, corners = 0, tris = 0;
    sa1_status st;
    memset(r, 0, sizeof *r);
    r->type = tm >> 14;
    r->mat = tm & 0x3FFFu;
    r->nmesh = sa1_rd16(p + 2u);
    r->polys = sa1_rd32(p + 4u);
    r->attrs = sa1_rd32(p + 8u);
    r->pnrm = sa1_rd32(p + 12u);
    r->cols = sa1_rd32(p + 16u);
    r->uvs = sa1_rd32(p + 20u);
    if (mm->nmat > 0u && r->mat >= mm->nmat)
        MS_FAIL(SA1_ERR_BAD_FORMAT, "the model at 0x%X, meshset %u: material %u of %u", (unsigned)mm->off, (unsigned)index, (unsigned)r->mat,
                (unsigned)mm->nmat);
    if (r->nmesh == 0u)
        return SA1_OK;
    if ((r->polys & 1u) != 0u)
        MS_FAIL(SA1_ERR_BAD_FORMAT, "the model at 0x%X, meshset %u: its polygon list at 0x%X is not on a 2-byte boundary", (unsigned)mm->off,
                (unsigned)index, (unsigned)r->polys);
    if (!mf_inside(m, r->polys, 2u))
        MS_FAIL(SA1_ERR_BAD_FORMAT, "the model at 0x%X, meshset %u: its polygon list at 0x%X is outside the model data", (unsigned)mm->off,
                (unsigned)index, (unsigned)r->polys);
    if (r->type < 2u) {
        uint32_t per = r->type == 0u ? 3u : 4u;
        corners = r->nmesh * per;
        if (!mf_inside(m, r->polys, 2ull * corners))
            MS_FAIL(SA1_ERR_BAD_FORMAT, "the model at 0x%X, meshset %u: its polygon list runs past the model data", (unsigned)mm->off,
                    (unsigned)index);
        if ((uint64_t)*stream + r->nmesh + corners > SA1M_MAX_STREAM)
            MS_FAIL(SA1_ERR_LIMIT, "the polygon lists hold more than %u entries", (unsigned)SA1M_MAX_STREAM);
        r->work = r->nmesh + corners;
        for (i = 0; i < corners; i++) {
            uint32_t vi = sa1_rd16(m->buf + r->polys + 2u * i);
            if (vi >= mm->np)
                MS_FAIL(SA1_ERR_BAD_FORMAT, "the model at 0x%X, meshset %u, polygon %u: vertex %u of %u", (unsigned)mm->off, (unsigned)index,
                        (unsigned)(i / per), (unsigned)vi, (unsigned)mm->np);
        }
        tris = r->type == 0u ? r->nmesh : 2u * r->nmesh;
        pos = 2u * corners;
    } else {
        uint32_t poly;
        for (poly = 0; poly < r->nmesh; poly++) {
            uint32_t n, j, a = 0, b = 0;
            if (!mf_inside(m, r->polys, (uint64_t)pos + 2u))
                MS_FAIL(SA1_ERR_BAD_FORMAT, "the model at 0x%X, meshset %u: its polygon list runs past the model data", (unsigned)mm->off,
                        (unsigned)index);
            n = sa1_rd16(m->buf + r->polys + pos) & 0x7FFFu;
            pos += 2u;
            if ((uint64_t)corners + n > SA1M_MAX_CORNERS)
                MS_FAIL(SA1_ERR_LIMIT, "meshset %u of the model at 0x%X: more than %u corners", (unsigned)index, (unsigned)mm->off,
                        (unsigned)SA1M_MAX_CORNERS);
            if ((uint64_t)*stream + poly + 1u + corners + n > SA1M_MAX_STREAM)
                MS_FAIL(SA1_ERR_LIMIT, "the polygon lists hold more than %u entries", (unsigned)SA1M_MAX_STREAM);
            r->work = poly + 1u + corners + n;
            if (!mf_inside(m, r->polys, (uint64_t)pos + 2ull * n))
                MS_FAIL(SA1_ERR_BAD_FORMAT, "the model at 0x%X, meshset %u: its polygon list runs past the model data", (unsigned)mm->off,
                        (unsigned)index);
            for (j = 0; j < n; j++) {
                uint32_t vi = sa1_rd16(m->buf + r->polys + pos + 2u * j);
                if (vi >= mm->np)
                    MS_FAIL(SA1_ERR_BAD_FORMAT, "the model at 0x%X, meshset %u, polygon %u: vertex %u of %u", (unsigned)mm->off, (unsigned)index,
                            (unsigned)poly, (unsigned)vi, (unsigned)mm->np);
                /* libsa1's strip rule (sa1_ninja.c load_meshset, sa1_pose.c decode_meshset): a triangle of corners j - 2, j - 1, j, dropped when two
                   of its vertices are the same */
                if (j >= 2u && a != b && b != vi && a != vi)
                    tris++;
                a = b;
                b = vi;
            }
            pos += 2u * n;
            corners += n;
        }
    }
    r->corners = corners;
    r->tris = tris;
    r->bytes = pos;
    st = mf_ms_array(m, probe, mm->off, index, "attribute array", r->attrs, 4u, 4ull * r->nmesh);
    /* one normal per polygon (K_PNORMALS); with no corners nothing draws and the pointer is written 0 (mf_ms_commit), as the corner arrays' */
    if (st == SA1_OK)
        st = mf_ms_array(m, probe, mm->off, index, "polygon normals array", r->pnrm, 4u, corners > 0u ? 12ull * r->nmesh : 0u);
    if (st == SA1_OK)
        st = mf_ms_array(m, probe, mm->off, index, "colour array", r->cols, 4u, 4ull * corners);
    if (st == SA1_OK)
        st = mf_ms_array(m, probe, mm->off, index, "UV array", r->uvs, 2u, 4ull * corners);
    if (st != SA1_OK)
        return st;
    *stream += r->nmesh + corners;
    return SA1_OK;
}

/* records a meshset read by mf_ms_read: its claims, pointers, counts */
static sa1_status mf_ms_commit(mf *m, uint32_t k, uint32_t ms, const mf_ms *r)
{
    sa1m_model *md = &m->models[k];
    const mf_model *mm = &m->mm[k];
    sa1_status st = SA1_OK;
    uint32_t i;
    m->ms_total++;
    if (r->nmesh == 0u) {
        for (i = 0; i < 5u && st == SA1_OK; i++)
            st = mf_zap(m, ms + 4u + 4u * i, sa1_rd32(m->buf + ms + 4u + 4u * i));
        return st;
    }
    st = mf_claim_add(m, K_POLY, r->polys, r->bytes);
    if (st == SA1_OK && r->attrs)
        st = mf_claim_add(m, K_ATTRS, r->attrs, 4ull * r->nmesh);
    if (st == SA1_OK && r->pnrm && r->corners > 0u)
        st = mf_claim_add(m, K_PNORMALS, r->pnrm, 12ull * r->nmesh);
    if (st == SA1_OK && r->cols)
        st = mf_claim_add(m, K_COLOURS, r->cols, 4ull * r->corners);
    if (st == SA1_OK && r->uvs)
        st = mf_claim_add(m, K_UV, r->uvs, 4ull * r->corners);
    for (i = 0; i < 5u && st == SA1_OK; i++) {
        uint32_t field = ms + 4u + 4u * i, v = sa1_rd32(m->buf + field);
        /* the corner arrays of a meshset with no corners (strips of count 0) are empty: written 0, never relocated */
        st = (i >= 2u && r->corners == 0u) ? mf_zap(m, field, v) : mf_ptr(m, field, v);
    }
    if (st != SA1_OK)
        return st;
    md->corners += r->corners;
    md->triangles += r->tris;
    md->nonempty++;
    if (m->mat_unread[k] && r->tris > 0u)
        m->mat_unread_ms++;
    if (r->cols != 0u && r->corners > 0u) {
        const uint8_t *c = m->buf + r->cols;
        uint32_t white = 1;
        md->vcolors++;
        m->vcolors++;
        for (i = 0; i < r->corners; i++) {
            if (sa1_rd32(c + 4u * i) != 0xFFFFFFFFu) {
                white = 0;
                break;
            }
        }
        m->vcolor_nonwhite += !white;
    }
    if (r->mat < mm->nmat) {
        const uint8_t *e = m->buf + mm->matp + 20u * r->mat;
        uint32_t attr = sa1_rd32(e + 16u), num = sa1_rd32(e + 12u) & 0x3FFFFFFFu;
        if ((attr & SA1_MAT_USE_TEXTURE) && num < SA1M_TEX_NUMBERS) {
            md->triangles_textured += r->tris;
            md->texbits[num >> 5] |= 1u << (num & 31u);
        }
    }
    return SA1_OK;
}

/* the F13 discriminator (fmt 4.4, dxfmt 5.1): the meshsets read as the PC game's 28-byte ones, each with a zero last word. 1: they all read (*nonempty:
   how many hold polygons); 0: they do not, or the budget ran out first. The probes run after every model's main reading (mf_run) and decode on what is left
   of the file's one budget: every entry a probe was allowed is charged to m->probe_work, a failed reading's too, so the main reading and all the probes
   together decode at most SA1M_MAX_STREAM entries, however many models a file holds (0.3 item 19, K33; r1b-verify-fmt's finding) */
static int mf_probe_dx(mf *m, uint32_t k, uint32_t *nonempty)
{
    const mf_model *mm = &m->mm[k];
    uint32_t i, ne = 0, used = m->stream + m->probe_work;
    int ok = 1;
    mf_ms r;
    if (!mf_inside(m, mm->msp, 28ull * mm->nms))
        return 0;
    for (i = 0; i < mm->nms; i++)
        if (sa1_rd32(m->buf + mm->msp + 28u * i + 24u) != 0u)
            return 0;
    for (i = 0; i < mm->nms && ok; i++) {
        if (mf_ms_read(m, k, i, mm->msp + 28u * i, 1, &used, &r) != SA1_OK) {
            used += r.work;
            ok = 0;
        } else {
            ne += r.nmesh != 0u;
        }
    }
    m->probe_work = used - m->stream;
    *nonempty = ne;
    return ok;
}

static sa1_status mf_model_arrays(mf *m, uint32_t k)
{
    mf_model *mm = &m->mm[k];
    const uint8_t *b = m->buf;
    uint32_t i;
    sa1_status st = SA1_OK;
    mf_ms r;
    if (mm->np > 0u) {
        st = mf_claim_add(m, K_POINTS, mm->pts, 12ull * mm->np);
        if (st != SA1_OK)
            return st;
        for (i = 0; i < mm->np; i++)
            if (!mf_good3(b + mm->pts + 12u * i, SA1M_MAX_COORD))
                return mf_err(m, SA1_ERR_BAD_FORMAT, "the model at 0x%X: vertex %u is not a finite number or is beyond 10000", (unsigned)mm->off,
                              (unsigned)i);
        if (mm->nrm != 0u) {
            st = mf_claim_add(m, K_NORMALS, mm->nrm, 12ull * mm->np);
            if (st != SA1_OK)
                return st;
            for (i = 0; i < mm->np; i++)
                if (!mf_good3(b + mm->nrm + 12u * i, SA1M_MAX_COORD))
                    return mf_err(m, SA1_ERR_BAD_FORMAT, "the model at 0x%X: normal %u is not a finite number or is beyond 10000",
                                  (unsigned)mm->off, (unsigned)i);
        }
    }
    if (mm->nmat > 0u) {
        st = mf_claim_add(m, K_MATERIALS, mm->matp, 20ull * mm->nmat);
        if (st != SA1_OK)
            return st;
        for (i = 0; i < mm->nmat; i++) {
            const uint8_t *e = b + mm->matp + 20u * i;
            uint32_t attr = sa1_rd32(e + 16u), num = sa1_rd32(e + 12u) & 0x3FFFFFFFu;
            if (!sa1_finite(sa1_rdf32(e + 8u)))
                return mf_err(m, SA1_ERR_BAD_FORMAT, "the model at 0x%X: material %u: its exponent is not a finite number", (unsigned)mm->off,
                              (unsigned)i);
            if (attr & SA1_MAT_USE_TEXTURE) {
                if (num < SA1M_TEX_NUMBERS) {
                    m->texbits[num >> 5] |= 1u << (num & 31u);
                } else {
                    if (m->tex_over == 0u) {
                        m->over_model = mm->off;
                        m->over_mat = i;
                        m->over_num = num;
                    }
                    m->tex_over++;
                }
            }
        }
    }
    if (mm->nms == 0u)
        return SA1_OK;
    st = mf_claim_add(m, K_MESHSETS, mm->msp, 24ull * mm->nms);
    if (st != SA1_OK)
        return st;
    for (i = 0; i < mm->nms && st == SA1_OK; i++) {
        st = mf_ms_read(m, k, i, mm->msp + 24u * i, 0, &m->stream, &r);
        if (st != SA1_OK)
            m->stream += r.work;            /* a failed reading's decoding counts too: a probe that follows gets only the rest */
        else
            st = mf_ms_commit(m, k, mm->msp + 24u * i, &r);
    }
    /* F13's probe of this model runs in mf_run, after the main reading: 1 if this reading failed (F13 when the 28-byte one reads), 2 if it read (F13 when
       the 28-byte one finds more non-empty meshsets) */
    if (mm->nms >= 2u && (st == SA1_OK || st == SA1_ERR_BAD_FORMAT))
        m->probe[k] = st == SA1_OK ? 2u : 1u;
    return st;
}

/* F13 (fmt 4.4, dxfmt 5.1) over models 0 .. n - 1 in model order, once the main reading has stopped (every model read, or model n - 1 failed): the first
   model whose 28-byte reading tells it apart is refused, before a later model's failure, as when each probe ran right after its own model */
static sa1_status mf_probe_models(mf *m, uint32_t n)
{
    uint32_t k;
    for (k = 0; k < n; k++) {
        uint32_t ne = 0;
        if (m->probe[k] != 0u && mf_probe_dx(m, k, &ne) && (m->probe[k] == 1u || ne > m->models[k].nonempty)) {
            m->err = SA1_OK;
            return mf_err(m, SA1_ERR_UNSUPPORTED, "the model at 0x%X: the PC game's in-memory layout (28-byte meshsets), which SA Tools never writes"
                          " into a model file; save it again as SA1MDL in SA Tools", (unsigned)m->mm[k].off);
        }
    }
    return SA1_OK;
}

/* ---- overlaps (fmt 4.6): a byte may belong to one kind of structure only ------------------------------------------------------------------------ */
static sa1_status mf_sweep(mf *m)
{
    uint32_t i, reach_end = 0;
    int32_t reach = -1;
    mf_sort_claims(m->claims, m->num_claims);
    for (i = 0; i < m->num_claims; i++) {
        const mf_claim *c = &m->claims[i];
        if (reach >= 0 && c->off < reach_end) {
            const mf_claim *r = &m->claims[reach];
            if (c->kind != r->kind || (c->off - r->off) % k_elem[c->kind] != 0u)
                return mf_err(m, SA1_ERR_BAD_FORMAT, "a %s and a %s overlap at 0x%X", k_name[r->kind], k_name[c->kind], (unsigned)c->off);
        }
        if ((uint64_t)c->off + c->len > reach_end) {
            reach_end = c->off + c->len;
            reach = (int32_t)i;
        }
    }
    return SA1_OK;
}

/* ---- the parse ------------------------------------------------------------------------------------------------------------------------------------ */
static void mf_free_state(sa1_context *ctx, mf *m)
{
    if (m == NULL)
        return;
    sa1_mem_free(ctx, m->claims);
    sa1_mem_free(ctx, m->ptrs);
    sa1_mem_free(ctx, m->zaps);
    sa1_mem_free(ctx, m);
}

/* the result: the image (model structures only), the tables */
static sa1_status mf_result(mf *m, sa1m_file **out)
{
    sa1_context *ctx = m->ctx;
    uint32_t i, k, j, size = 0, nfix;
    size_t bytes;
    uint8_t *img, *blk;
    sa1m_file *f;
    int32_t parents[SA1M_MAX_NODES];
    for (i = 0; i < m->num_claims; i++) {
        const mf_claim *c = &m->claims[i];
        if (c->kind >= K_OBJECT && c->off + c->len > size)
            size = c->off + c->len;
    }
    img = (uint8_t *)sa1_mem_alloc(ctx, size ? size : 1u);
    if (img == NULL)
        return mf_err(m, SA1_ERR_OUT_OF_MEMORY, "out of memory (%u bytes)", (unsigned)size);
    for (i = 0; i < m->num_claims; i++) {
        const mf_claim *c = &m->claims[i];
        if (c->kind >= K_OBJECT)
            memcpy(img + c->off, m->buf + c->off, c->len);
    }
    for (i = 0; i < m->num_zaps; i++)
        mf_wr32(img + m->zaps[i], 0);
    /* N4: a textured material of number 256 or more is drawn untextured by every reader */
    for (k = 0; k < m->num_models; k++) {
        const mf_model *mm = &m->mm[k];
        for (j = 0; j < mm->nmat; j++) {
            uint8_t *e = img + mm->matp + 20u * j;
            uint32_t attr = sa1_rd32(e + 16u);
            if ((attr & SA1_MAT_USE_TEXTURE) && (sa1_rd32(e + 12u) & 0x3FFFFFFFu) >= SA1M_TEX_NUMBERS)
                mf_wr32(e + 16u, attr & ~(uint32_t)SA1_MAT_USE_TEXTURE);
        }
    }
    nfix = mf_sort_unique(m->ptrs, m->num_ptrs);
    bytes = sizeof(sa1m_file) + (size_t)m->num_nodes * sizeof(sa1m_node) + (size_t)m->num_models * sizeof(sa1m_model) + (size_t)nfix * 4u;
    blk = (uint8_t *)sa1_mem_alloc(ctx, bytes);
    if (blk == NULL) {
        sa1_mem_free(ctx, img);
        return mf_err(m, SA1_ERR_OUT_OF_MEMORY, "out of memory (%u bytes)", (unsigned)bytes);
    }
    f = (sa1m_file *)blk;
    f->nodes = (sa1m_node *)(blk + sizeof(sa1m_file));
    f->models = (sa1m_model *)(blk + sizeof(sa1m_file) + (size_t)m->num_nodes * sizeof(sa1m_node));
    f->fixups = (uint32_t *)(blk + sizeof(sa1m_file) + (size_t)m->num_nodes * sizeof(sa1m_node) + (size_t)m->num_models * sizeof(sa1m_model));
    f->image = img;
    f->size = size;
    f->bytes = m->len;
    f->base = 0;
    f->region = m->region;
    f->version = m->version;
    f->root = sa1_rd32(m->buf + 8u);
    f->num_nodes = m->num_nodes;
    f->max_depth = m->max_depth;
    memcpy(f->nodes, m->nodes, (size_t)m->num_nodes * sizeof(sa1m_node));
    f->num_models = m->num_models;
    memcpy(f->models, m->models, (size_t)m->num_models * sizeof(sa1m_model));
    f->num_meshsets = m->num_meshsets;
    f->num_materials = m->num_materials;
    f->draw_points = (uint32_t)m->draw_points;
    f->draw_tris = (uint32_t)m->draw_tris;
    memcpy(f->texbits, m->texbits, sizeof f->texbits);
    f->num_texids = 0;
    for (i = 0; i < SA1M_TEX_NUMBERS; i++)
        if (m->texbits[i >> 5] & (1u << (i & 31u)))
            f->texids[f->num_texids++] = (uint16_t)i;
    f->tex_over = m->tex_over;
    for (i = 0; i < m->num_nodes; i++)
        parents[i] = m->nodes[i].parent;
    f->shape = sa1m_shape(parents, m->num_nodes);
    f->meta = m->meta;
    f->chunks = m->chunks;
    f->hidden = m->hidden;
    f->flattened = m->flattened;
    f->vcolors = m->vcolors;
    f->vcolor_nonwhite = m->vcolor_nonwhite;
    f->unit_over = m->unit_over;
    f->num_fixups = nfix;
    memcpy(f->fixups, m->ptrs, (size_t)nfix * 4u);
    *out = f;
    return SA1_OK;
}

static sa1_status mf_run(mf *m)
{
    const uint8_t *b = m->buf;
    uint32_t root, k;
    uint64_t tris = 0;
    sa1_status st;
    st = mf_claim_add(m, K_HEADER, 0, m->region);
    if (st != SA1_OK)
        return st;
    st = mf_meta(m);
    if (st != SA1_OK)
        return st;
    root = sa1_rd32(b + 8u);
    if (root == 0u || !mf_inside(m, root, 0x34u))
        return mf_err(m, SA1_ERR_BAD_FORMAT, "the root object at 0x%X is outside the model data", (unsigned)root);
    if ((root & 3u) != 0u)
        return mf_err(m, SA1_ERR_BAD_FORMAT, "the root object at 0x%X is not on a 4-byte boundary", (unsigned)root);
    st = mf_tree(m, root);
    if (st != SA1_OK)
        return st;
    st = mf_model_heads(m);
    if (st != SA1_OK)
        return st;
    for (k = 0; k < m->num_models; k++) {
        st = mf_model_arrays(m, k);
        if (st != SA1_OK) {
            sa1_status f13 = mf_probe_models(m, k + 1u);
            return f13 != SA1_OK ? f13 : st;
        }
    }
    st = mf_probe_models(m, m->num_models);
    if (st != SA1_OK)
        return st;
    for (k = 0; k < m->num_models; k++)
        tris += (uint64_t)m->models[k].uses * m->models[k].triangles;
    if (tris > SA1M_MAX_DRAW_TRIS)
        return mf_err(m, SA1_ERR_LIMIT, "the figure draws %u triangles (at most %u)", (unsigned)(tris > 0xFFFFFFFFu ? 0xFFFFFFFFu : tris),
                      (unsigned)SA1M_MAX_DRAW_TRIS);
    m->draw_tris = tris;
    return mf_sweep(m);
}

sa1_status sa1m_parse(sa1_context *ctx, const uint8_t *buf, size_t len, const char *name, sa1m_file **out)
{
    char nm[SA1M_NAME_LOG + 8u];
    sa1m_file *f = NULL;
    sa1_status st;
    uint32_t version;
    mf *m;
    if (out != NULL)
        *out = NULL;
    if (ctx == NULL || buf == NULL || out == NULL)
        return SA1_ERR_INVALID_ARGUMENT;    /* F16: no line */
    sa1m_log_name(name, nm, sizeof nm);
    if (len < SA1M_MIN_FILE || len > SA1M_MAX_FILE)
        return sa1_fail(ctx, len < SA1M_MIN_FILE ? SA1_ERR_BAD_FORMAT : SA1_ERR_LIMIT,
                        "skin model %s: refused: the file is %u bytes; a model file is %u to %u bytes", nm,
                        (unsigned)((uint64_t)len > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)len), (unsigned)SA1M_MIN_FILE, (unsigned)SA1M_MAX_FILE);
    if (memcmp(buf, "SA1MDL", 6) != 0 || buf[6] != 0) {
        if (memcmp(buf, "SA2BMDL", 7) == 0)
            return sa1_fail(ctx, SA1_ERR_UNSUPPORTED, "skin model %s: refused: a GameCube model (.sa2bmdl); this version reads .sa1mdl models only", nm);
        if (memcmp(buf, "SA2MDL", 6) == 0)
            return sa1_fail(ctx, SA1_ERR_UNSUPPORTED, "skin model %s: refused: a Chunk model (.sa2mdl, the Sonic Adventure 2 kind); this version reads"
                            " .sa1mdl models only (Chunk models come with 2.0)", nm);
        if (memcmp(buf, "XJMDL", 5) == 0)
            return sa1_fail(ctx, SA1_ERR_UNSUPPORTED, "skin model %s: refused: an XJ model; this version reads .sa1mdl models only", nm);
        return sa1_fail(ctx, SA1_ERR_BAD_FORMAT, "skin model %s: refused: not a .sa1mdl file (it does not start with SA1MDL)", nm);
    }
    version = buf[7];
    if (version > 3u)
        return sa1_fail(ctx, SA1_ERR_UNSUPPORTED, "skin model %s: refused: version %u; versions 0 to 3 are read", nm, (unsigned)version);
    if (version == 1u && len < 0x18u)       /* version 1's header holds the label table's pointer at 0x14 (found by the fuzz, T5) */
        return sa1_fail(ctx, SA1_ERR_BAD_FORMAT, "skin model %s: refused: the file is %u bytes; a version 1 model file is 24 to %u bytes", nm,
                        (unsigned)len, (unsigned)SA1M_MAX_FILE);
    m = (mf *)sa1_mem_alloc(ctx, sizeof *m);
    if (m != NULL) {
        m->claims = (mf_claim *)sa1_mem_array(ctx, MF_MAX_CLAIMS, sizeof(mf_claim));
        m->ptrs = (uint32_t *)sa1_mem_array(ctx, MF_MAX_PTRS, sizeof(uint32_t));
        m->zaps = (uint32_t *)sa1_mem_array(ctx, MF_MAX_PTRS, sizeof(uint32_t));
    }
    if (m == NULL || m->claims == NULL || m->ptrs == NULL || m->zaps == NULL) {
        size_t need = sizeof *m + MF_MAX_CLAIMS * sizeof(mf_claim) + 2u * MF_MAX_PTRS * sizeof(uint32_t);
        mf_free_state(ctx, m);
        return sa1_fail(ctx, SA1_ERR_OUT_OF_MEMORY, "skin model %s: refused: out of memory (%u bytes)", nm, (unsigned)need);
    }
    m->ctx = ctx;
    m->buf = buf;
    m->len = (uint32_t)len;
    m->version = version;
    m->region = version == 1u ? 0x18u : 0x10u;
    m->meta_level = -1;
    memcpy(m->name, nm, sizeof nm);
    st = mf_run(m);
    if (st == SA1_OK)
        st = mf_result(m, &f);
    if (st != SA1_OK) {
        if (m->err == SA1_OK)
            mf_err(m, st, "an internal limit");
        st = sa1_fail(ctx, m->err, "skin model %s: refused: %s", nm, m->why);
        mf_free_state(ctx, m);
        return st;
    }
    sa1_log(ctx, SA1_LOG_INFO, "skin model %s: read %u bytes, SA1MDL v%u, %u nodes (depth %u, shape %08X), %u models, %u vertices, %u triangles,"
            " %u textures, %u metadata chunks (not read)", nm, (unsigned)f->bytes, (unsigned)f->version, (unsigned)f->num_nodes,
            (unsigned)f->max_depth, (unsigned)f->shape, (unsigned)f->num_models, (unsigned)f->draw_points, (unsigned)f->draw_tris,
            (unsigned)f->num_texids, (unsigned)f->chunks);
    if (m->meta_level >= 0)
        sa1_log(ctx, m->meta_level, "skin model %s: note: %s", nm, m->meta_note);
    if (f->num_models == 0u)
        sa1_log(ctx, SA1_LOG_INFO, "skin model %s: note: no models: it draws nothing", nm);
    if (f->tex_over > 0u)
        sa1_log(ctx, SA1_LOG_INFO, "skin model %s: note: material %u of the model at 0x%X uses texture number %u; numbers 0 to 255 are read (%u such"
                " materials, drawn untextured)", nm, (unsigned)m->over_mat, (unsigned)m->over_model, (unsigned)m->over_num, (unsigned)f->tex_over);
    if (f->vcolor_nonwhite > 0u)
        sa1_log(ctx, SA1_LOG_INFO, "skin model %s: note: %u of %u meshsets carry per-corner colours that are not opaque white; the game's character"
                " renderer lights the figure white instead, so they do not show", nm, (unsigned)f->vcolor_nonwhite, (unsigned)m->ms_total);
    if (f->unit_over > 0u)
        sa1_log(ctx, SA1_LOG_INFO, "skin model %s: note: %u nodes set an ignore bit over a stored offset, angle or scale; the stored values are used",
                nm, (unsigned)f->unit_over);
    if (m->num_mat_unread > 0u)
        sa1_log(ctx, SA1_LOG_INFO, "skin model %s: note: %u model%s a materials pointer but no materials; it is not read (%u of %s meshsets"
                " draw, untextured)", nm, (unsigned)m->num_mat_unread, m->num_mat_unread == 1u ? " has" : "s have", (unsigned)m->mat_unread_ms,
                m->num_mat_unread == 1u ? "its" : "their");     /* (b1b2-finish: v-load's LOW 5, "1 models have") */
    mf_free_state(ctx, m);
    *out = f;
    return SA1_OK;
}

void sa1m_free(sa1_context *ctx, sa1m_file *f)
{
    if (f == NULL)
        return;
    sa1_mem_free(ctx, f->image);
    sa1_mem_free(ctx, f);
}

sa1_status sa1m_relocate(sa1m_file *f, uint32_t base, uint32_t limit)
{
    uint32_t delta, i;
    uint64_t end = (uint64_t)base + (f != NULL ? f->size : 0u);
    if (f == NULL || f->image == NULL || (base & 15u) != 0u)
        return SA1_ERR_INVALID_ARGUMENT;
    if (end > (limit != 0u ? (uint64_t)limit : 0x100000000ull))
        return SA1_ERR_LIMIT;
    delta = base - f->base;
    for (i = 0; i < f->num_fixups; i++) {
        uint8_t *p = f->image + f->fixups[i];
        mf_wr32(p, sa1_rd32(p) + delta);
    }
    for (i = 0; i < f->num_nodes; i++) {
        f->nodes[i].off += delta;
        if (f->nodes[i].model != 0u)
            f->nodes[i].model += delta;
    }
    for (i = 0; i < f->num_models; i++)
        f->models[i].off += delta;
    f->root += delta;
    f->base = base;
    return SA1_OK;
}

const uint8_t *sa1m_read(void *user, uint32_t g, uint32_t n)
{
    const sa1m_file *f = (const sa1m_file *)user;
    uint32_t off;
    if (f == NULL || f->image == NULL)
        return NULL;
    off = (g & 0x1FFFFFFFu) - (f->base & 0x1FFFFFFFu);
    if (off < f->region || off > f->size || n > f->size - off)
        return NULL;
    return f->image + off;
}

/* ---- the labels (gsa1_100_skins.md 3.2 [14.1bq] [RS2.5]; modloader 5.3, 10.1) --------------------------------------------------------------------
 * No hash of any label is made (RS2.5: the mod's author chooses both the data INI's labels and the LABL strings, so an unkeyed hash could be flooded): the
 * items are sorted once a call by their bytes and each LABL entry is found by binary search. A label is compared during the call only; never kept, logged,
 * hashed or returned. */
static int lb_cmp(const char *a, uint32_t al, const uint8_t *b, uint32_t bl)
{
    uint32_t n = al < bl ? al : bl;
    int c = n ? memcmp(a, b, n) : 0;
    if (c != 0)
        return c < 0 ? -1 : 1;
    return al < bl ? -1 : (al > bl ? 1 : 0);
}

static int lb_item_less(const sa1m_items *s, uint32_t x, uint32_t y)
{
    const sa1m_item *a = &s->items[x], *b = &s->items[y];
    int c = lb_cmp(a->label, a->label_len, (const uint8_t *)b->label, b->label_len);
    return c != 0 ? c < 0 : x < y;
}

static void lb_sift(const sa1m_items *s, uint32_t *a, uint32_t root, uint32_t n)
{
    for (;;) {
        uint32_t big = root, l = 2u * root + 1u, r = l + 1u, t;
        if (l < n && lb_item_less(s, a[big], a[l]))
            big = l;
        if (r < n && lb_item_less(s, a[big], a[r]))
            big = r;
        if (big == root)
            return;
        t = a[root];
        a[root] = a[big];
        a[big] = t;
        root = big;
    }
}

static const sa1m_item_info lb_none = { SA1M_NONE, SA1M_FOUND_NONE, SA1M_NONE, 0u };

sa1_status sa1m_items_begin(sa1_context *ctx, sa1m_items *s, const sa1m_item *items, uint32_t n, sa1m_item_info *out)
{
    uint32_t i, *ord;
    if (s == NULL)
        return SA1_ERR_INVALID_ARGUMENT;
    memset(s, 0, sizeof *s);
    if (ctx == NULL)
        return SA1_ERR_INVALID_ARGUMENT;
    if (n == 0u)
        return SA1_OK;
    if (n > SA1M_MAX_ITEMS)
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin items: %u items (at most %u)", (unsigned)n, (unsigned)SA1M_MAX_ITEMS);
    if (items == NULL || out == NULL)
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin items: %u items but no %s", (unsigned)n, items == NULL ? "item list" : "answer list");
    for (i = 0; i < n; i++) {
        if (items[i].kind > SA1M_ITEM_ATTACH)
            return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin items: item %u has kind %u (0 to 2)", (unsigned)i, (unsigned)items[i].kind);
        if (items[i].label == NULL)
            return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin items: item %u has no label", (unsigned)i);
        if (items[i].label_len == 0u || items[i].label_len > SA1M_LABEL_MAX)
            return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin items: item %u has a label of %u bytes (1 to %u)", (unsigned)i,
                            (unsigned)items[i].label_len, (unsigned)SA1M_LABEL_MAX);
    }
    /* order[0, n): the items sorted; order[n + p]: the first position past the run of labels equal to position p's */
    ord = (uint32_t *)sa1_mem_array(ctx, 2u * (size_t)n, sizeof(uint32_t));
    s->mark = (uint8_t *)sa1_mem_alloc(ctx, n);
    if (ord == NULL || s->mark == NULL) {
        sa1_mem_free(ctx, ord);
        sa1_mem_free(ctx, s->mark);
        s->mark = NULL;
        return sa1_fail(ctx, SA1_ERR_OUT_OF_MEMORY, "skin items: out of memory (%u bytes)", (unsigned)(9u * n));
    }
    s->items = items;
    s->out = out;
    s->n = n;
    s->order = ord;
    for (i = 0; i < n; i++) {
        ord[i] = i;
        out[i] = lb_none;
    }
    for (i = n / 2u; i-- > 0u;)
        lb_sift(s, ord, i, n);
    for (i = n - 1u; i > 0u; i--) {
        uint32_t t = ord[0];
        ord[0] = ord[i];
        ord[i] = t;
        lb_sift(s, ord, 0, i);
    }
    ord[n + n - 1u] = n;
    for (i = n - 1u; i-- > 0u;) {
        const sa1m_item *a = &items[ord[i]], *b = &items[ord[i + 1u]];
        ord[n + i] = lb_cmp(a->label, a->label_len, (const uint8_t *)b->label, b->label_len) == 0 ? ord[n + i + 1u] : i + 1u;
    }
    return SA1_OK;
}

void sa1m_items_end(sa1_context *ctx, sa1m_items *s)
{
    if (s == NULL)
        return;
    sa1_mem_free(ctx, s->order);
    sa1_mem_free(ctx, s->mark);
    s->order = NULL;
    s->mark = NULL;
}

typedef struct lb_addr {
    uint32_t off, idx;
} lb_addr;

typedef struct lb_ctx {
    sa1m_items       *s;
    const sa1m_file  *f;
    sa1_context      *ctx;
    const char       *nm;
    uint32_t          file_index, nn, nmod, bad;
    lb_addr           nodes[SA1M_MAX_NODES], models[SA1M_MAX_MODELS];
} lb_ctx;

static void lb_sort_addr(lb_addr *a, uint32_t n)
{
    uint32_t i, j;
    for (i = 1; i < n; i++) {
        lb_addr t = a[i];
        for (j = i; j > 0u && a[j - 1u].off > t.off; j--)
            a[j] = a[j - 1u];
        a[j] = t;
    }
}

static int32_t lb_find_addr(const lb_addr *a, uint32_t n, uint32_t off)
{
    uint32_t lo = 0, hi = n;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        if (a[mid].off < off)
            lo = mid + 1u;
        else
            hi = mid;
    }
    return (lo < n && a[lo].off == off) ? (int32_t)a[lo].idx : -1;
}

static void lb_drop(lb_ctx *L)
{
    sa1m_items *s = L->s;
    uint32_t i;
    for (i = 0; i < s->n; i++)
        s->out[i] = lb_none;
    s->found = 0;
    s->dropped = 1;
    sa1_log(L->ctx, SA1_LOG_WARN, "skin model %s: note: the skin's model files hold more than %u label entries (this file passes it): the data INI's"
            " items are not used; the measure and the file order decide", L->nm, (unsigned)SA1M_MAX_LABELS);
}

/* one entry: the structure at file offset addr, its label str[0, slen) */
static void lb_entry(lb_ctx *L, uint32_t addr, const uint8_t *str, uint32_t slen)
{
    sa1m_items *s = L->s;
    const sa1m_item *it;
    uint32_t lo = 0, hi = s->n, end, j, t;
    int32_t ni, mi = -1;
    if (slen == 0u)
        return;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        it = &s->items[s->order[mid]];
        if (lb_cmp(it->label, it->label_len, str, slen) < 0)
            lo = mid + 1u;
        else
            hi = mid;
    }
    if (lo >= s->n)
        return;
    it = &s->items[s->order[lo]];
    if (lb_cmp(it->label, it->label_len, str, slen) != 0 || s->mark[lo])
        return;                         /* not an item's label, or met in this file already (the first entry wins) */
    s->mark[lo] = 1;
    end = s->order[s->n + lo];
    t = addr + L->f->base;
    ni = addr != 0u ? lb_find_addr(L->nodes, L->nn, t) : -1;
    if (ni < 0 && addr != 0u)
        mi = lb_find_addr(L->models, L->nmod, t);
    for (j = lo; j < end; j++) {
        uint32_t i = s->order[j];
        sa1m_item_info *o = &s->out[i];
        if (o->file != SA1M_NONE) {
            o->also++;
            continue;
        }
        o->file = L->file_index;
        if (ni >= 0) {
            o->found = s->items[i].kind == SA1M_ITEM_ATTACH ? SA1M_FOUND_KIND : SA1M_FOUND_NODE;
            o->node = (uint32_t)ni;
        } else if (mi >= 0) {
            o->found = s->items[i].kind == SA1M_ITEM_ATTACH ? SA1M_FOUND_ATTACH : SA1M_FOUND_KIND;
            o->node = L->f->models[mi].first_node;
        } else {
            o->found = SA1M_FOUND_OTHER;
            o->node = SA1M_NONE;
        }
        s->found++;
    }
}

/* the entries at [tab, tab_end) (8 bytes each: address, string offset; ended by address -1); a string at str_base + offset must lie in [lo, hi) with
   its NUL within 256 bytes and before hi. Returns -1 when the skin's entries pass SA1M_MAX_LABELS (dropped) */
static int lb_table(lb_ctx *L, const uint8_t *buf, uint32_t tab, uint32_t tab_end, uint32_t str_base, uint32_t lo, uint32_t hi)
{
    sa1m_items *s = L->s;
    uint32_t cnt = 0, k;
    while ((uint64_t)tab + 8ull * (cnt + 1u) <= tab_end) {
        if (sa1_rd32(buf + tab + 8u * cnt) == 0xFFFFFFFFu)
            break;
        if (++cnt > SA1M_MAX_CHUNK_LABELS)
            break;
    }
    if (cnt > SA1M_MAX_CHUNK_LABELS) {
        s->skipped++;
        sa1_log(L->ctx, SA1_LOG_INFO, "skin model %s: note: the label table at 0x%X holds more than %u entries: its labels are not compared", L->nm,
                (unsigned)tab, (unsigned)SA1M_MAX_CHUNK_LABELS);
        return 0;
    }
    if (s->entries + cnt > SA1M_MAX_LABELS) {
        lb_drop(L);
        return -1;
    }
    s->entries += cnt;
    for (k = 0; k < cnt; k++) {
        const uint8_t *e = buf + tab + 8u * k;
        uint32_t addr = sa1_rd32(e), lim, n;
        uint64_t p = (uint64_t)str_base + sa1_rd32(e + 4u);
        if (p < lo || p >= hi) {
            L->bad++;
            continue;
        }
        lim = hi - (uint32_t)p;
        if (lim > SA1M_LABEL_MAX + 1u)
            lim = SA1M_LABEL_MAX + 1u;
        for (n = 0; n < lim && buf[p + n] != 0; n++)
            ;
        if (n == lim) {
            L->bad++;
            continue;
        }
        lb_entry(L, addr, buf + p, n);
    }
    return 0;
}

sa1_status sa1m_labels_find(sa1_context *ctx, sa1m_items *s, const sa1m_file *f, const uint8_t *buf, size_t len, uint32_t file_index, const char *name)
{
    char nm[SA1M_NAME_LOG + 8u];
    lb_ctx *L;
    uint32_t i, n32;
    if (ctx == NULL || s == NULL)
        return SA1_ERR_INVALID_ARGUMENT;
    if (s->n == 0u || s->dropped)
        return SA1_OK;
    sa1m_log_name(name, nm, sizeof nm);
    if (f == NULL || buf == NULL || len != f->bytes || len < SA1M_MIN_FILE || memcmp(buf, "SA1MDL", 6) != 0 || buf[6] != 0 || buf[7] != f->version)
        return sa1_fail(ctx, SA1_ERR_INVALID_ARGUMENT, "skin model %s: labels: these bytes are not the file it was read from", nm);
    L = (lb_ctx *)sa1_mem_alloc(ctx, sizeof *L);
    if (L == NULL)
        return sa1_fail(ctx, SA1_ERR_OUT_OF_MEMORY, "skin model %s: labels: out of memory (%u bytes)", nm, (unsigned)sizeof *L);
    n32 = (uint32_t)len;
    L->s = s;
    L->f = f;
    L->ctx = ctx;
    L->nm = nm;
    L->file_index = file_index;
    for (i = 0; i < f->num_nodes && i < SA1M_MAX_NODES; i++) {
        L->nodes[i].off = f->nodes[i].off;
        L->nodes[i].idx = i;
    }
    L->nn = i;
    for (i = 0; i < f->num_models && i < SA1M_MAX_MODELS; i++) {
        L->models[i].off = f->models[i].off;
        L->models[i].idx = i;
    }
    L->nmod = i;
    lb_sort_addr(L->nodes, L->nn);
    lb_sort_addr(L->models, L->nmod);
    memset(s->mark, 0, s->n);
    s->files++;
    if (f->version == 1u && n32 >= 0x18u) {
        uint32_t t = sa1_rd32(buf + 0x14u);
        if (t != 0u && (t & 3u) == 0u && t >= f->region && t < n32)
            (void)lb_table(L, buf, t, n32, 0u, 0u, n32);
    } else if (f->version >= 2u) {
        uint32_t c = sa1_rd32(buf + 0x0Cu), chunks = 0;
        if (c != 0u && (c & 3u) == 0u) {
            while (chunks < SA1M_MAX_CHUNKS && c >= f->region && (uint64_t)c + 8u <= n32) {
                uint32_t type = sa1_rd32(buf + c), size = sa1_rd32(buf + c + 4u), data = c + 8u;
                if ((uint64_t)size > (uint64_t)n32 - data)
                    break;
                chunks++;
                if (type == MF_CHUNK_END)
                    break;
                if (type == MF_CHUNK_LABL && lb_table(L, buf, data, data + size, f->version == 3u ? data : 0u, data, data + size) < 0)
                    break;
                c = data + size;
            }
        }
    }
    if (L->bad > 0u && !s->dropped) {
        s->bad += L->bad;
        sa1_log(ctx, SA1_LOG_INFO, "skin model %s: note: %u label entries not compared (a string outside its chunk or with no end within 256 bytes)",
                nm, (unsigned)L->bad);
    }
    sa1_mem_free(ctx, L);
    return SA1_OK;
}
