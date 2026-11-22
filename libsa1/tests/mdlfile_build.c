/*
 * tests/mdlfile_build.c - builds .sa1mdl model files from numbers (see mdlfile_build.h). Lane r1b-fmt, 1.0.0-beta1b. Every number, point, index and label
 * here is this file's own or the caller's; nothing is read from any game or mod file.
 */
#include "mdlfile_build.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MB_MAX_FILE (64u << 20)

typedef struct mb_buf {
    uint8_t *p;
    uint32_t n, cap;
    int bad;
} mb_buf;

uint32_t mb_rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void mb_wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

void mb_wr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void mb_wrf(uint8_t *p, float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    mb_wr32(p, u);
}

/* n new zero bytes at the end; returns their offset */
static uint32_t mb_take(mb_buf *b, uint32_t n)
{
    uint32_t at = b->n;
    if (b->bad)
        return 0;
    if ((uint64_t)b->n + n > MB_MAX_FILE) {
        b->bad = 1;
        return 0;
    }
    if (b->n + n > b->cap) {
        uint32_t cap = b->cap ? b->cap : 4096u;
        uint8_t *q;
        while (cap < b->n + n)
            cap = cap > MB_MAX_FILE / 2u ? MB_MAX_FILE : cap * 2u;
        q = (uint8_t *)realloc(b->p, cap);
        if (q == NULL) {
            b->bad = 1;
            return 0;
        }
        memset(q + b->cap, 0, cap - b->cap);
        b->p = q;
        b->cap = cap;
    }
    b->n += n;
    return at;
}

static void mb_align(mb_buf *b, uint32_t a)
{
    while (!b->bad && (b->n % a) != 0u)
        (void)mb_take(b, 1);
}

typedef struct mb_ptrs {
    mb_ptr *p;
    uint32_t n, cap;
    int bad;
} mb_ptrs;

static void mb_ptr_add(mb_ptrs *v, uint32_t off, uint32_t value)
{
    if (v->bad)
        return;
    if (v->n == v->cap) {
        uint32_t cap = v->cap ? 2u * v->cap : 256u;
        mb_ptr *q = (mb_ptr *)realloc(v->p, cap * sizeof(mb_ptr));
        if (q == NULL) {
            v->bad = 1;
            return;
        }
        v->p = q;
        v->cap = cap;
    }
    v->p[v->n].off = off;
    v->p[v->n].value = value;
    v->n++;
}

static uint32_t mb_fnv_parents(const mb_figure *fig)
{
    uint32_t h = 0x811C9DC5u, i;
    for (i = 0; i < fig->num_nodes; i++) {
        uint32_t v = (uint32_t)fig->nodes[i].parent & 0xFFFFu;
        h = (h ^ (v & 0xFFu)) * 0x01000193u;
        h = (h ^ (v >> 8)) * 0x01000193u;
    }
    return h;
}

/* triangles of one meshset by libsa1's rules (computed here independently of the parser) */
static uint32_t mb_ms_tris(const mb_meshset *ms)
{
    uint32_t t = 0, i, k = 0;
    if (ms->num_polys == 0u)
        return 0;
    if (ms->type == 0u)
        return ms->num_polys;
    if (ms->type == 1u)
        return 2u * ms->num_polys;
    for (i = 0; i < ms->num_polys; i++) {
        uint32_t n = ms->heads[i] & 0x7FFFu, j;
        for (j = 2; j < n; j++) {
            uint16_t a = ms->idx[k + j - 2u], b = ms->idx[k + j - 1u], c = ms->idx[k + j];
            if (a != b && b != c && a != c)
                t++;
        }
        k += n;
    }
    return t;
}

void mb_file_free(mb_file *f)
{
    if (f == NULL)
        return;
    free(f->data);
    free(f->node_off);
    free(f->model_off);
    free(f->meshsets_off);
    free(f->mats_off);
    free(f->label_entry);
    free(f->label_str);
    free(f->ptrs);
    free(f->model_tris);
    memset(f, 0, sizeof *f);
}

/* the pre-order check: the depth-first, child-before-sibling walk of the links made from the parents must visit 0, 1, 2, ... */
static int mb_check_order(const mb_figure *fig, int32_t *child, int32_t *sib, uint32_t *depth)
{
    uint32_t n = fig->num_nodes, i, visit = 0, sp = 0;
    int32_t *stack, cur;
    for (i = 0; i < n; i++) {
        child[i] = -1;
        sib[i] = -1;
    }
    for (i = 0; i < n; i++) {
        int32_t p = fig->nodes[i].parent;
        uint32_t j;
        if (p >= (int32_t)i || (i == 0u && p != -1) || p < -1)
            return -1;
        depth[i] = p < 0 ? 0u : depth[p] + 1u;
        if (p >= 0 && child[p] < 0)
            child[p] = (int32_t)i;
        for (j = i + 1u; j < n; j++) {
            if (fig->nodes[j].parent == p) {
                sib[i] = (int32_t)j;
                break;
            }
        }
    }
    stack = (int32_t *)malloc((n + 1u) * sizeof(int32_t));
    if (stack == NULL)
        return -1;
    cur = 0;
    for (;;) {
        if (cur >= 0) {
            if ((uint32_t)cur != visit) {
                free(stack);
                return -1;
            }
            visit++;
            stack[sp++] = sib[cur];
            cur = child[cur];
        } else {
            if (sp == 0u)
                break;
            cur = stack[--sp];
        }
    }
    free(stack);
    return visit == n ? 0 : -1;
}

int mb_build(const mb_figure *fig, mb_file *out)
{
    mb_buf b;
    mb_ptrs P;
    uint32_t n, nm, i, k, region, *used = NULL, *depth = NULL;
    int32_t *child = NULL, *sib = NULL;
    memset(out, 0, sizeof *out);
    memset(&b, 0, sizeof b);
    memset(&P, 0, sizeof P);
    if (fig == NULL || fig->num_nodes == 0u || fig->nodes == NULL || fig->version > 3u)
        return -1;
    n = fig->num_nodes;
    nm = fig->num_models;
    child = (int32_t *)calloc(n, sizeof(int32_t));
    sib = (int32_t *)calloc(n, sizeof(int32_t));
    depth = (uint32_t *)calloc(n, sizeof(uint32_t));
    used = (uint32_t *)calloc(nm ? nm : 1u, sizeof(uint32_t));
    out->node_off = (uint32_t *)calloc(n, sizeof(uint32_t));
    out->model_off = (uint32_t *)calloc(nm ? nm : 1u, sizeof(uint32_t));
    out->meshsets_off = (uint32_t *)calloc(nm ? nm : 1u, sizeof(uint32_t));
    out->mats_off = (uint32_t *)calloc(nm ? nm : 1u, sizeof(uint32_t));
    out->model_tris = (uint32_t *)calloc(nm ? nm : 1u, sizeof(uint32_t));
    out->label_entry = (uint32_t *)calloc(fig->num_labels ? fig->num_labels : 1u, sizeof(uint32_t));
    out->label_str = (uint32_t *)calloc(fig->num_labels ? fig->num_labels : 1u, sizeof(uint32_t));
    if (!child || !sib || !depth || !used || !out->node_off || !out->model_off || !out->meshsets_off || !out->mats_off || !out->model_tris ||
        !out->label_entry || !out->label_str || mb_check_order(fig, child, sib, depth) != 0)
        goto fail;
    for (i = 0; i < n; i++) {
        int32_t m = fig->nodes[i].model;
        if (m >= (int32_t)nm || m < -1)
            goto fail;
        if (m >= 0)
            used[m] = 1;
    }
    /* the header */
    region = fig->version == 1u ? 0x18u : 0x10u;
    (void)mb_take(&b, region);
    if (b.bad)
        goto fail;
    memcpy(b.p, "SA1MDL", 6);
    b.p[6] = 0;
    b.p[7] = (uint8_t)fig->version;
    out->region = region;
    /* the models */
    for (k = 0; k < nm; k++) {
        const mb_model *md = &fig->models[k];
        uint32_t pts = 0, nrm = 0, msa = 0, mats = 0, mo, s, j, *ms_poly = NULL, *ms_arr = NULL;
        uint32_t stride = fig->dx ? 28u : 24u;
        if (!used[k])
            continue;
        ms_poly = (uint32_t *)calloc(5u * (md->num_meshsets ? md->num_meshsets : 1u), sizeof(uint32_t));
        ms_arr = ms_poly;
        if (ms_poly == NULL)
            goto fail;
        mb_align(&b, 4);
        if (md->num_points > 0u && md->points != NULL) {
            pts = mb_take(&b, 12u * md->num_points);
            for (j = 0; !b.bad && j < 3u * md->num_points; j++)
                mb_wrf(b.p + pts + 4u * j, md->points[j]);
        }
        if (md->num_points > 0u && md->normals != NULL) {
            nrm = mb_take(&b, 12u * md->num_points);
            for (j = 0; !b.bad && j < 3u * md->num_points; j++)
                mb_wrf(b.p + nrm + 4u * j, md->normals[j]);
        }
        for (s = 0; s < md->num_meshsets; s++) {
            const mb_meshset *ms = &md->meshsets[s];
            uint32_t poly = 0, at = 0, cn = 0, col = 0, uv = 0, o;
            if (ms->num_polys > 0u) {
                mb_align(&b, 4);
                if (ms->type < 2u) {
                    poly = mb_take(&b, 2u * ms->num_corners);
                    for (j = 0; !b.bad && j < ms->num_corners; j++)
                        mb_wr16(b.p + poly + 2u * j, ms->idx[j]);
                } else {
                    uint32_t c = 0, h;
                    poly = b.n;
                    for (h = 0; !b.bad && h < ms->num_polys; h++) {
                        uint32_t cnt = ms->heads[h] & 0x7FFFu, q;
                        o = mb_take(&b, 2u + 2u * cnt);
                        if (b.bad)
                            break;
                        mb_wr16(b.p + o, ms->heads[h]);
                        for (q = 0; q < cnt && c + q < ms->num_corners; q++)
                            mb_wr16(b.p + o + 2u + 2u * q, ms->idx[c + q]);
                        c += cnt;
                    }
                }
                mb_align(&b, 4);       /* SA Tools' two-byte pad after an odd list */
                if (ms->attrs)
                    at = mb_take(&b, 4u * ms->num_polys);
                if (ms->cnormals && ms->num_corners > 0u) {
                    uint32_t nn = ms->cnormals == 2u ? ms->num_corners : ms->num_polys;
                    cn = mb_take(&b, 12u * nn);
                    for (j = 0; !b.bad && j < nn; j++)
                        mb_wrf(b.p + cn + 12u * j + 4u, 1.0f);
                }
                if (ms->vcolor != NULL && ms->num_corners > 0u) {
                    col = mb_take(&b, 4u * ms->num_corners);
                    for (j = 0; !b.bad && j < ms->num_corners; j++)
                        mb_wr32(b.p + col + 4u * j, ms->vcolor[j]);
                }
                if (ms->uv != NULL && ms->num_corners > 0u) {
                    uv = mb_take(&b, 4u * ms->num_corners);
                    for (j = 0; !b.bad && j < 2u * ms->num_corners; j++)
                        mb_wr16(b.p + uv + 2u * j, (uint16_t)ms->uv[j]);
                }
            }
            ms_arr[5u * s + 0u] = poly;
            ms_arr[5u * s + 1u] = at;
            ms_arr[5u * s + 2u] = cn;
            ms_arr[5u * s + 3u] = col;
            ms_arr[5u * s + 4u] = uv;
        }
        mb_align(&b, 4);
        if (md->num_meshsets > 0u) {
            msa = mb_take(&b, stride * md->num_meshsets);
            for (s = 0; !b.bad && s < md->num_meshsets; s++) {
                const mb_meshset *ms = &md->meshsets[s];
                uint8_t *e = b.p + msa + stride * s;
                mb_wr16(e, (uint16_t)(((ms->type & 3u) << 14) | (ms->material & 0x3FFFu)));
                mb_wr16(e + 2, (uint16_t)ms->num_polys);
                for (j = 0; j < 5u; j++) {
                    mb_wr32(e + 4u + 4u * j, ms_arr[5u * s + j]);
                    mb_ptr_add(&P, msa + stride * s + 4u + 4u * j, ms_arr[5u * s + j]);
                }
            }
        }
        free(ms_poly);
        if (md->num_mats > 0u) {
            mats = mb_take(&b, 20u * md->num_mats);
            for (j = 0; !b.bad && j < md->num_mats; j++) {
                uint8_t *e = b.p + mats + 20u * j;
                mb_wr32(e, md->mats[j].diffuse);
                mb_wr32(e + 4, md->mats[j].specular);
                mb_wrf(e + 8, md->mats[j].exponent);
                mb_wr32(e + 12, md->mats[j].texid);
                mb_wr32(e + 16, md->mats[j].attr);
            }
        }
        mo = mb_take(&b, fig->dx ? 0x2Cu : 0x28u);
        if (b.bad)
            goto fail;
        mb_wr32(b.p + mo, pts);
        mb_wr32(b.p + mo + 4, nrm);
        mb_wr32(b.p + mo + 8, md->num_points);
        mb_wr32(b.p + mo + 12, msa);
        mb_wr32(b.p + mo + 16, mats);
        mb_wr16(b.p + mo + 20, (uint16_t)md->num_meshsets);
        mb_wr16(b.p + mo + 22, (uint16_t)md->num_mats);
        mb_wrf(b.p + mo + 24, md->centre[0]);
        mb_wrf(b.p + mo + 28, md->centre[1]);
        mb_wrf(b.p + mo + 32, md->centre[2]);
        mb_wrf(b.p + mo + 36, md->radius);
        mb_ptr_add(&P, mo, pts);
        mb_ptr_add(&P, mo + 4, nrm);
        mb_ptr_add(&P, mo + 12, msa);
        mb_ptr_add(&P, mo + 16, mats);
        out->model_off[k] = mo;
        out->meshsets_off[k] = msa;
        out->mats_off[k] = mats;
    }
    /* the objects: reverse depth-first order, the root last */
    for (i = n; i-- > 0u;) {
        const mb_node *nd = &fig->nodes[i];
        uint32_t o, mo = nd->model >= 0 ? out->model_off[nd->model] : 0u;
        uint32_t ch = child[i] >= 0 ? out->node_off[child[i]] : 0u, sb = sib[i] >= 0 ? out->node_off[sib[i]] : 0u;
        mb_align(&b, 4);
        o = mb_take(&b, 0x34u);
        if (b.bad)
            goto fail;
        mb_wr32(b.p + o, nd->flags);
        mb_wr32(b.p + o + 4, mo);
        for (k = 0; k < 3u; k++) {
            mb_wrf(b.p + o + 8u + 4u * k, nd->pos[k]);
            mb_wr32(b.p + o + 0x14u + 4u * k, (uint32_t)nd->ang[k]);
            mb_wrf(b.p + o + 0x20u + 4u * k, nd->scl[k]);
        }
        mb_wr32(b.p + o + 0x2C, ch);
        mb_wr32(b.p + o + 0x30, sb);
        mb_ptr_add(&P, o + 4, mo);
        mb_ptr_add(&P, o + 0x2C, ch);
        mb_ptr_add(&P, o + 0x30, sb);
        out->node_off[i] = o;
    }
    out->root = out->node_off[0];
    mb_wr32(b.p + 8, out->root);
    out->model_end = b.n;
    /* the metadata */
    if (fig->version >= 2u) {
        uint32_t per = fig->labels_per_chunk ? fig->labels_per_chunk : (fig->num_labels ? fig->num_labels : 1u), first, c;
        int any = fig->num_labels > 0u || fig->num_chunks > 0u || fig->desc != NULL || !fig->no_end;
        if (any) {
            mb_align(&b, 4);
            out->meta = b.n;
            mb_wr32(b.p + 0x0C, out->meta);
        }
        for (first = 0; first < fig->num_labels; first += per) {
            uint32_t cnt = fig->num_labels - first < per ? fig->num_labels - first : per, ch = mb_take(&b, 8u), data = b.n, ent, j;
            if (b.bad)
                goto fail;
            if (out->label_table == 0u)
                out->label_table = ch;
            mb_wr32(b.p + ch, 0x4C42414Cu);
            ent = mb_take(&b, 8u * (cnt + 1u));
            if (b.bad)
                goto fail;
            memset(b.p + ent + 8u * cnt, 0xFF, 8);
            for (j = 0; j < cnt; j++) {
                const mb_label *lb = &fig->labels[first + j];
                uint32_t len = lb->len ? lb->len : (uint32_t)strlen(lb->text), s, addr;
                addr = lb->what == MB_LABEL_NODE ? (lb->index < n ? out->node_off[lb->index] : 0u)
                     : lb->what == MB_LABEL_MODEL ? (lb->index < nm ? out->model_off[lb->index] : 0u) : lb->index;
                s = mb_take(&b, len + 1u);
                if (b.bad)
                    goto fail;
                memcpy(b.p + s, lb->text, len);
                mb_align(&b, 4);
                mb_wr32(b.p + ent + 8u * j, addr);
                mb_wr32(b.p + ent + 8u * j + 4u, fig->version == 3u ? s - data : s);
                out->label_entry[first + j] = ent + 8u * j;
                out->label_str[first + j] = s;
            }
            mb_wr32(b.p + ch + 4, b.n - data);
            out->chunks++;
        }
        for (c = 0; c < fig->num_chunks; c++) {
            uint32_t ch = mb_take(&b, 8u + fig->num_chunks * 0u), d;
            if (b.bad)
                goto fail;
            mb_wr32(b.p + ch, fig->chunks[c].type);
            mb_wr32(b.p + ch + 4, fig->chunks[c].size);
            d = mb_take(&b, fig->chunks[c].size);
            if (b.bad)
                goto fail;
            if (fig->chunks[c].data && fig->chunks[c].size)
                memcpy(b.p + d, fig->chunks[c].data, fig->chunks[c].size);
            out->chunks++;
        }
        if (fig->desc != NULL) {
            uint32_t len = (uint32_t)strlen(fig->desc), ch = mb_take(&b, 8u), d;
            d = mb_take(&b, len + 1u);
            mb_align(&b, 4);
            if (b.bad)
                goto fail;
            mb_wr32(b.p + ch, 0x43534544u);
            mb_wr32(b.p + ch + 4, b.n - d);
            memcpy(b.p + d, fig->desc, len);
            out->chunks++;
        }
        if (!fig->no_end) {
            uint32_t ch = mb_take(&b, 8u);
            if (b.bad)
                goto fail;
            mb_wr32(b.p + ch, 0x00444E45u);
            out->chunks++;
        }
    } else if (fig->version == 1u && fig->num_labels > 0u) {
        uint32_t ent, j;
        mb_align(&b, 4);
        ent = mb_take(&b, 8u * (fig->num_labels + 1u));
        if (b.bad)
            goto fail;
        out->label_table = ent;
        mb_wr32(b.p + 0x14, ent);
        mb_wr32(b.p + ent + 8u * fig->num_labels, 0xFFFFFFFFu);
        mb_wr32(b.p + ent + 8u * fig->num_labels + 4u, 0xFFFFFFFFu);
        for (j = 0; j < fig->num_labels; j++) {
            const mb_label *lb = &fig->labels[j];
            uint32_t len = lb->len ? lb->len : (uint32_t)strlen(lb->text), s, addr;
            addr = lb->what == MB_LABEL_NODE ? (lb->index < n ? out->node_off[lb->index] : 0u)
                 : lb->what == MB_LABEL_MODEL ? (lb->index < nm ? out->model_off[lb->index] : 0u) : lb->index;
            s = mb_take(&b, len + 1u);
            if (b.bad)
                goto fail;
            memcpy(b.p + s, lb->text, len);
            mb_align(&b, 4);
            mb_wr32(b.p + ent + 8u * j, addr);
            mb_wr32(b.p + ent + 8u * j + 4u, s);
            out->label_entry[j] = ent + 8u * j;
            out->label_str[j] = s;
        }
    }
    if (b.bad || P.bad)
        goto fail;
    out->data = b.p;
    out->size = b.n;
    out->ptrs = P.p;
    out->num_ptrs = P.n;
    /* the expected numbers */
    out->nodes = n;
    out->shape = mb_fnv_parents(fig);
    for (i = 0; i < n; i++) {
        const mb_node *nd = &fig->nodes[i];
        int any = 0;
        if (depth[i] > out->depth)
            out->depth = depth[i];
        if (nd->model >= 0) {
            if (nd->flags & 0x08u)
                out->hidden++;
            if (fabsf(nd->scl[0]) < 1e-6f || fabsf(nd->scl[1]) < 1e-6f || fabsf(nd->scl[2]) < 1e-6f)
                out->flattened++;
        }
        /* sa1m_file.unit_over's rule: an offset beyond 1e-4, an angle that is not a whole turn, a scale more than 1e-4 from 1 */
        if ((nd->flags & 1u) && (fabs(nd->pos[0]) > 1e-4 || fabs(nd->pos[1]) > 1e-4 || fabs(nd->pos[2]) > 1e-4))
            any = 1;
        if ((nd->flags & 2u) && ((nd->ang[0] & 0xFFFF) != 0 || (nd->ang[1] & 0xFFFF) != 0 || (nd->ang[2] & 0xFFFF) != 0))
            any = 1;
        if ((nd->flags & 4u) && (fabs(nd->scl[0] - 1.0) > 1e-4 || fabs(nd->scl[1] - 1.0) > 1e-4 || fabs(nd->scl[2] - 1.0) > 1e-4))
            any = 1;
        out->unit_over += (uint32_t)any;
    }
    for (k = 0; k < nm; k++) {
        const mb_model *md = &fig->models[k];
        uint32_t s, j;
        if (!used[k])
            continue;
        out->models++;
        out->meshsets += md->num_meshsets;
        out->materials += md->num_mats;
        for (s = 0; s < md->num_meshsets; s++) {
            const mb_meshset *ms = &md->meshsets[s];
            out->model_tris[k] += mb_ms_tris(ms);
            if (ms->num_polys > 0u && ms->vcolor != NULL && ms->num_corners > 0u) {
                uint32_t white = 1;
                out->vcolors++;
                for (j = 0; j < ms->num_corners; j++)
                    if (ms->vcolor[j] != 0xFFFFFFFFu)
                        white = 0;
                out->vcolor_nonwhite += !white;
            }
        }
        for (j = 0; j < md->num_mats; j++) {
            uint32_t num = md->mats[j].texid & 0x3FFFFFFFu;
            if (!(md->mats[j].attr & MB_USE_TEXTURE))
                continue;
            if (num < 256u)
                out->texbits[num >> 5] |= 1u << (num & 31u);
            else
                out->tex_over++;
        }
    }
    for (i = 0; i < 256u; i++)
        out->num_texids += (out->texbits[i >> 5] >> (i & 31u)) & 1u;
    for (i = 0; i < n; i++) {
        if (fig->nodes[i].model >= 0) {
            out->draw_points += fig->models[fig->nodes[i].model].num_points;
            out->draw_tris += out->model_tris[fig->nodes[i].model];
        }
    }
    free(child);
    free(sib);
    free(depth);
    free(used);
    return 0;
fail:
    free(b.p);
    free(P.p);
    free(child);
    free(sib);
    free(depth);
    free(used);
    mb_file_free(out);
    return -1;
}

/* ---- kits ---------------------------------------------------------------------------------------------------------------------------------------- */
void mb_kit_free(mb_kit *k)
{
    if (k == NULL)
        return;
    free(k->nodes);
    free(k->models);
    free(k->meshsets);
    free(k->mats);
    free(k->labels);
    free(k->floats);
    free(k->u16s);
    free(k->s16s);
    free(k->u32s);
    free(k->text);
    memset(k, 0, sizeof *k);
}

static int mb_kit_alloc(mb_kit *k, uint32_t nodes, uint32_t models, uint32_t meshsets, uint32_t mats, uint32_t labels, uint32_t floats,
                        uint32_t u16s, uint32_t s16s, uint32_t u32s, uint32_t text)
{
    memset(k, 0, sizeof *k);
    k->nodes = (mb_node *)calloc(nodes ? nodes : 1u, sizeof(mb_node));
    k->models = (mb_model *)calloc(models ? models : 1u, sizeof(mb_model));
    k->meshsets = (mb_meshset *)calloc(meshsets ? meshsets : 1u, sizeof(mb_meshset));
    k->mats = (mb_material *)calloc(mats ? mats : 1u, sizeof(mb_material));
    k->labels = (mb_label *)calloc(labels ? labels : 1u, sizeof(mb_label));
    k->floats = (float *)calloc(floats ? floats : 1u, sizeof(float));
    k->u16s = (uint16_t *)calloc(u16s ? u16s : 1u, sizeof(uint16_t));
    k->s16s = (int16_t *)calloc(s16s ? s16s : 1u, sizeof(int16_t));
    k->u32s = (uint32_t *)calloc(u32s ? u32s : 1u, sizeof(uint32_t));
    k->text = (char *)calloc(text ? text : 1u, 1);
    if (!k->nodes || !k->models || !k->meshsets || !k->mats || !k->labels || !k->floats || !k->u16s || !k->s16s || !k->u32s || !k->text) {
        mb_kit_free(k);
        return -1;
    }
    k->fig.nodes = k->nodes;
    k->fig.models = k->models;
    k->fig.labels = k->labels;
    return 0;
}

static void mb_node_set(mb_node *nd, int32_t parent, int32_t model, uint32_t flags, float x, float y, float z)
{
    nd->parent = parent;
    nd->model = model;
    nd->flags = flags;
    nd->pos[0] = x;
    nd->pos[1] = y;
    nd->pos[2] = z;
    nd->scl[0] = nd->scl[1] = nd->scl[2] = 1.0f;
}

int mb_kit_cube(mb_kit *k, uint32_t version)
{
    static const uint16_t strip[14] = { 3, 2, 6, 7, 4, 2, 0, 3, 1, 6, 5, 4, 1, 0 };
    uint32_t i;
    float *pts, *nrm;
    int16_t *uv;
    mb_meshset *ms;
    mb_model *md;
    if (mb_kit_alloc(k, 3, 1, 1, 1, 4, 48, 15, 28, 1, 16) != 0)
        return -1;
    pts = k->floats;
    nrm = k->floats + 24;
    for (i = 0; i < 8u; i++) {
        pts[3u * i + 0u] = (i & 1u) ? 1.0f : -1.0f;
        pts[3u * i + 1u] = (i & 2u) ? 1.0f : -1.0f;
        pts[3u * i + 2u] = (i & 4u) ? 1.0f : -1.0f;
        nrm[3u * i + 0u] = pts[3u * i + 0u] * 0.57735027f;
        nrm[3u * i + 1u] = pts[3u * i + 1u] * 0.57735027f;
        nrm[3u * i + 2u] = pts[3u * i + 2u] * 0.57735027f;
    }
    k->u16s[0] = 14;
    memcpy(k->u16s + 1, strip, sizeof strip);
    uv = k->s16s;
    for (i = 0; i < 14u; i++) {
        uv[2u * i] = (int16_t)((i * 37u) % 256u);
        uv[2u * i + 1u] = (int16_t)((i * 91u) % 256u);
    }
    ms = k->meshsets;
    ms->type = 3;
    ms->material = 0;
    ms->num_polys = 1;
    ms->heads = k->u16s;
    ms->idx = k->u16s + 1;
    ms->num_corners = 14;
    ms->uv = uv;
    k->mats[0].diffuse = 0xFFFFFFFFu;
    k->mats[0].exponent = 11.0f;
    k->mats[0].texid = 0;
    k->mats[0].attr = MB_USE_TEXTURE;
    md = k->models;
    md->num_points = 8;
    md->points = pts;
    md->normals = nrm;
    md->num_meshsets = 1;
    md->meshsets = ms;
    md->num_mats = 1;
    md->mats = k->mats;
    md->radius = 1.7320508f;
    mb_node_set(&k->nodes[0], -1, 0, 0, 0.0f, 0.0f, 0.0f);
    mb_node_set(&k->nodes[1], 0, -1, 0, 0.0f, 2.0f, 0.0f);
    mb_node_set(&k->nodes[2], 1, 0, 0, 0.0f, 1.0f, 0.0f);
    k->nodes[2].ang[1] = 0x4000;
    memcpy(k->text, "aa\0ab\0ac\0ad\0", 12);
    for (i = 0; i < 4u; i++) {
        k->labels[i].what = i < 3u ? MB_LABEL_NODE : MB_LABEL_MODEL;
        k->labels[i].index = i < 3u ? i : 0u;
        k->labels[i].text = k->text + 3u * i;
    }
    k->fig.version = version;
    k->fig.num_nodes = 3;
    k->fig.num_models = 1;
    k->fig.num_labels = version >= 1u ? 4u : 0u;
    k->fig.desc = version >= 2u ? "test" : NULL;
    return 0;
}

int mb_kit_modloader(mb_kit *k, int nonwhite)
{
    /* body: 12 points; ms0 a strip of 4 (an odd list: head + 4 = 5 u16, padded), colours, UVs with a 256; ms1 a strip of 6 (head + 6 = 7 u16, padded),
       colours, textured and environment-mapped with no UV array; ms2 two triangles, colours, UVs. head: 5 points, a strip of 5 */
    static const uint16_t s0[5] = { 4, 0, 1, 2, 3 }, s1[7] = { 6, 4, 5, 6, 7, 8, 9 }, t2[6] = { 0, 10, 11, 2, 11, 10 }, h0[6] = { 5, 0, 1, 2, 3, 4 };
    uint32_t i, j;
    float *bp, *bn, *hp, *hn;
    int16_t *uv0, *uv2, *uvh;
    uint32_t *c0, *c1, *c2, *ch;
    mb_meshset *ms;
    if (mb_kit_alloc(k, 5, 2, 4, 4, 7, 2u * 36u + 2u * 15u, 24, 2u * (4u + 6u + 5u), 4u + 6u + 6u + 5u, 32) != 0)
        return -1;
    bp = k->floats;
    bn = bp + 36;
    hp = bn + 36;
    hn = hp + 15;
    for (i = 0; i < 12u; i++) {
        float a = (float)i * 0.5f;
        bp[3u * i] = cosf(a) * 2.0f;
        bp[3u * i + 1u] = (float)i * 0.25f;
        bp[3u * i + 2u] = sinf(a) * 2.0f;
        bn[3u * i] = cosf(a) * 0.70f;
        bn[3u * i + 1u] = 0.0f;
        bn[3u * i + 2u] = sinf(a) * 0.70f;
    }
    for (i = 0; i < 5u; i++) {
        hp[3u * i] = (float)i * 0.3f;
        hp[3u * i + 1u] = 4.0f + (float)(i & 1u);
        hp[3u * i + 2u] = 0.1f * (float)i;
        hn[3u * i + 1u] = 1.0f;
    }
    memcpy(k->u16s, s0, sizeof s0);
    memcpy(k->u16s + 5, s1, sizeof s1);
    memcpy(k->u16s + 12, t2, sizeof t2);
    memcpy(k->u16s + 18, h0, sizeof h0);
    uv0 = k->s16s;
    uv2 = uv0 + 8;
    uvh = uv2 + 12;
    for (i = 0; i < 8u; i++)
        uv0[i] = (int16_t)(i * 30u);
    uv0[3] = 256;
    for (i = 0; i < 12u; i++)
        uv2[i] = (int16_t)(255u - i * 20u);
    for (i = 0; i < 10u; i++)
        uvh[i] = (int16_t)(i * 25u);
    c0 = k->u32s;
    c1 = c0 + 4;
    c2 = c1 + 6;
    ch = c2 + 6;
    for (j = 0; j < 21u; j++)
        c0[j] = 0xFFFFFFFFu;
    if (nonwhite)
        c1[2] = 0x7FFFFFFFu;
    ms = k->meshsets;
    ms[0].type = 3; ms[0].material = 0; ms[0].num_polys = 1; ms[0].heads = k->u16s; ms[0].idx = k->u16s + 1; ms[0].num_corners = 4;
    ms[0].uv = uv0; ms[0].vcolor = c0;
    ms[1].type = 3; ms[1].material = 1; ms[1].num_polys = 1; ms[1].heads = k->u16s + 5; ms[1].idx = k->u16s + 6; ms[1].num_corners = 6;
    ms[1].uv = NULL; ms[1].vcolor = c1;
    ms[2].type = 0; ms[2].material = 2; ms[2].num_polys = 2; ms[2].idx = k->u16s + 12; ms[2].num_corners = 6; ms[2].uv = uv2; ms[2].vcolor = c2;
    ms[3].type = 3; ms[3].material = 0; ms[3].num_polys = 1; ms[3].heads = k->u16s + 18; ms[3].idx = k->u16s + 19; ms[3].num_corners = 5;
    ms[3].uv = uvh; ms[3].vcolor = ch;
    for (i = 0; i < 4u; i++) {
        k->mats[i].diffuse = 0xFFB2B2B2u;
        k->mats[i].exponent = 11.0f;
        k->mats[i].attr = MB_USE_TEXTURE | (i == 1u ? MB_USE_ENV : 0u);
        k->mats[i].texid = i == 3u ? 0u : i + 1u;
    }
    k->models[0].num_points = 12; k->models[0].points = bp; k->models[0].normals = bn; k->models[0].num_meshsets = 3; k->models[0].meshsets = ms;
    k->models[0].num_mats = 3; k->models[0].mats = k->mats; k->models[0].radius = 3.5f;
    k->models[1].num_points = 5; k->models[1].points = hp; k->models[1].normals = hn; k->models[1].num_meshsets = 1; k->models[1].meshsets = ms + 3;
    k->models[1].num_mats = 1; k->models[1].mats = k->mats + 3; k->models[1].centre[1] = 4.5f; k->models[1].radius = 1.5f;
    mb_node_set(&k->nodes[0], -1, 1, 0xD7u, 0.0f, 0.0f, 0.0f);
    mb_node_set(&k->nodes[1], 0, 0, 0, 0.0f, 1.0f, 0.0f);
    mb_node_set(&k->nodes[2], 1, -1, 0x08u, 0.5f, 0.0f, 0.0f);
    mb_node_set(&k->nodes[3], 1, -1, 0, -0.5f, 0.0f, 0.0f);
    mb_node_set(&k->nodes[4], 3, -1, 0x10u, 0.0f, -1.0f, 0.0f);
    memcpy(k->text, "ma\0mb\0mc\0md\0me\0mf\0mg\0", 21);
    for (i = 0; i < 7u; i++) {
        k->labels[i].what = i < 5u ? MB_LABEL_NODE : MB_LABEL_MODEL;
        k->labels[i].index = i < 5u ? i : i - 5u;
        k->labels[i].text = k->text + 3u * i;
    }
    k->fig.version = 3;
    k->fig.num_nodes = 5;
    k->fig.num_models = 2;
    k->fig.num_labels = 7;
    k->fig.desc = "test";
    return 0;
}

int mb_kit_curled(mb_kit *k)
{
    /* 74 nodes: the root, a skeleton root (node 1), ten limbs of seven nodes each in a chain below node 1, two leaves of node 1 (depth 8) */
    uint32_t i, limb, c, n = 0;
    float *pts;
    mb_meshset *ms;
    if (mb_kit_alloc(k, 74, 1, 1, 1, 10, 12, 5, 8, 1, 32) != 0)
        return -1;
    mb_node_set(&k->nodes[n++], -1, -1, 0, 0.0f, 0.0f, 0.0f);
    mb_node_set(&k->nodes[n++], 0, -1, 0, 0.0f, 0.5f, 0.0f);
    for (limb = 0; limb < 10u; limb++)
        for (c = 0; c < 7u; c++, n++)
            mb_node_set(&k->nodes[n], c == 0u ? 1 : (int32_t)n - 1, -1, 0, 0.1f * (float)(limb + 1u), c == 0u ? 0.0f : 0.4f, 0.01f * (float)c);
    mb_node_set(&k->nodes[n], 1, -1, 0, 0.0f, 1.0f, 0.0f);
    n++;
    mb_node_set(&k->nodes[n], 1, -1, 0, 0.0f, -1.0f, 0.0f);
    n++;
    for (i = 2; i < 62u; i += 3u)
        k->nodes[i].model = 0;
    k->nodes[11].flags = 0x01u;                     /* UNIT_POS over a stored offset */
    k->nodes[18].flags = 0x03u;                     /* UNIT_POS and UNIT_ANG over stored values */
    k->nodes[18].ang[0] = 0x0800;
    k->nodes[22].flags = 0x03u;
    k->nodes[22].ang[2] = -0x0400;
    k->nodes[30].flags = 0x01u;                     /* UNIT_POS over a zero offset: not counted */
    k->nodes[30].pos[0] = k->nodes[30].pos[1] = k->nodes[30].pos[2] = 0.0f;
    k->nodes[37].flags = 0x05u;                     /* UNIT_POS over the 1e-6 SA Tools writes for zero, UNIT_SCL over 1: not counted */
    k->nodes[37].pos[0] = 1e-6f;
    k->nodes[37].pos[1] = k->nodes[37].pos[2] = 0.0f;
    k->nodes[44].flags = 0x02u;                     /* UNIT_ANG over a whole turn (65536 BAMS): not counted */
    k->nodes[44].ang[1] = 0x10000;
    pts = k->floats;
    for (i = 0; i < 4u; i++) {
        pts[3u * i] = (i & 1u) ? 0.1f : -0.1f;
        pts[3u * i + 1u] = (i & 2u) ? 0.2f : 0.0f;
        pts[3u * i + 2u] = 0.05f;
    }
    k->u16s[0] = 4;
    k->u16s[1] = 0; k->u16s[2] = 1; k->u16s[3] = 2; k->u16s[4] = 3;
    for (i = 0; i < 8u; i++)
        k->s16s[i] = (int16_t)(i * 31u);
    ms = k->meshsets;
    ms->type = 3; ms->num_polys = 1; ms->heads = k->u16s; ms->idx = k->u16s + 1; ms->num_corners = 4; ms->uv = k->s16s;
    k->mats[0].diffuse = 0xFFFFFFFFu;
    k->mats[0].exponent = 33.0f;
    k->mats[0].texid = 5;
    k->mats[0].attr = MB_USE_TEXTURE;
    k->models[0].num_points = 4; k->models[0].points = pts; k->models[0].num_meshsets = 1; k->models[0].meshsets = ms;
    k->models[0].num_mats = 1; k->models[0].mats = k->mats; k->models[0].radius = 0.3f;
    for (i = 0; i < 10u; i++) {
        k->text[3u * i] = 'c';
        k->text[3u * i + 1u] = (char)('0' + i);
        k->labels[i].what = MB_LABEL_NODE;
        k->labels[i].index = i;
        k->labels[i].text = k->text + 3u * i;
    }
    k->fig.version = 3;
    k->fig.num_nodes = 74;
    k->fig.num_models = 1;
    k->fig.num_labels = 10;
    k->fig.desc = "test";
    return 0;
}

int mb_kit_dx(mb_kit *k, uint32_t num_meshsets)
{
    uint32_t i;
    if (num_meshsets < 1u || num_meshsets > 2u)
        return -1;
    if (mb_kit_alloc(k, 1, 1, 2, 2, 0, 18, 10, 16, 1, 1) != 0)
        return -1;
    for (i = 0; i < 6u; i++) {
        k->floats[3u * i] = (float)(i % 3u);
        k->floats[3u * i + 1u] = (float)(i / 3u);
        k->floats[3u * i + 2u] = 0.25f * (float)i;
    }
    k->u16s[0] = 4; k->u16s[1] = 0; k->u16s[2] = 1; k->u16s[3] = 3; k->u16s[4] = 4;
    k->u16s[5] = 4; k->u16s[6] = 1; k->u16s[7] = 2; k->u16s[8] = 4; k->u16s[9] = 5;
    for (i = 0; i < 16u; i++)
        k->s16s[i] = (int16_t)(i * 15u);
    for (i = 0; i < 2u; i++) {
        mb_meshset *ms = &k->meshsets[i];
        ms->type = 3;
        ms->material = i;
        ms->num_polys = 1;
        ms->heads = k->u16s + 5u * i;
        ms->idx = k->u16s + 5u * i + 1u;
        ms->num_corners = 4;
        ms->uv = k->s16s + 8u * i;
        k->mats[i].diffuse = 0xFFFFFFFFu;
        k->mats[i].exponent = 11.0f;
        k->mats[i].texid = i;
        k->mats[i].attr = MB_USE_TEXTURE;
    }
    k->models[0].num_points = 6; k->models[0].points = k->floats; k->models[0].num_meshsets = num_meshsets; k->models[0].meshsets = k->meshsets;
    k->models[0].num_mats = 2; k->models[0].mats = k->mats; k->models[0].radius = 3.0f;
    mb_node_set(&k->nodes[0], -1, 0, 0, 0.0f, 0.0f, 0.0f);
    k->fig.version = 3;
    k->fig.dx = 1;
    k->fig.num_nodes = 1;
    k->fig.num_models = 1;
    k->fig.desc = "test";
    return 0;
}

int mb_kit_packed(mb_kit *k)
{
    /* model 0: 10 points on a small tube; ms0 three strips (4, 5, 6 corners: 2 + 3 + 4 triangles), ms1 two strips of 4 (2 + 2), ms2 two triangles;
       every meshset has a polygon normals array (one per polygon) and UVs, so each normals array is followed at once by its UVs: the layout that
       beta 1b's per-corner claim refused. model 1: 6 points, no meshsets, no materials (a piece of points only) */
    static const uint16_t h0[3] = { 4, 5, 6 }, i0[15] = { 0, 1, 2, 3, 2, 3, 4, 5, 6, 4, 5, 6, 7, 8, 9 };
    static const uint16_t h1[2] = { 4, 4 }, i1[8] = { 0, 2, 4, 6, 1, 3, 5, 7 }, i2[6] = { 0, 1, 9, 9, 8, 0 };
    uint32_t i;
    float *p0, *n0, *p1, *n1;
    int16_t *uv;
    mb_meshset *ms;
    if (mb_kit_alloc(k, 2, 2, 3, 3, 0, 96, 34, 58, 1, 1) != 0)
        return -1;
    p0 = k->floats;
    n0 = p0 + 30;
    p1 = n0 + 30;
    n1 = p1 + 18;
    for (i = 0; i < 10u; i++) {
        float a = (float)i * 0.6283185f;
        p0[3u * i] = cosf(a) * 0.5f;
        p0[3u * i + 1u] = (float)(i & 1u) * 0.75f;
        p0[3u * i + 2u] = sinf(a) * 0.5f;
        n0[3u * i] = cosf(a);
        n0[3u * i + 2u] = sinf(a);
    }
    for (i = 0; i < 6u; i++) {
        p1[3u * i] = 0.1f * (float)i;
        p1[3u * i + 1u] = -0.5f;
        p1[3u * i + 2u] = 0.05f * (float)(i % 3u);
        n1[3u * i + 1u] = -1.0f;
    }
    memcpy(k->u16s, h0, sizeof h0);
    memcpy(k->u16s + 3, i0, sizeof i0);
    memcpy(k->u16s + 18, h1, sizeof h1);
    memcpy(k->u16s + 20, i1, sizeof i1);
    memcpy(k->u16s + 28, i2, sizeof i2);
    uv = k->s16s;
    for (i = 0; i < 58u; i++)
        uv[i] = (int16_t)((i * 53u) % 256u);
    ms = k->meshsets;
    ms[0].type = 3; ms[0].material = 0; ms[0].num_polys = 3; ms[0].heads = k->u16s; ms[0].idx = k->u16s + 3; ms[0].num_corners = 15;
    ms[0].uv = uv; ms[0].cnormals = 1;
    ms[1].type = 3; ms[1].material = 1; ms[1].num_polys = 2; ms[1].heads = k->u16s + 18; ms[1].idx = k->u16s + 20; ms[1].num_corners = 8;
    ms[1].uv = uv + 30; ms[1].cnormals = 1;
    ms[2].type = 0; ms[2].material = 2; ms[2].num_polys = 2; ms[2].idx = k->u16s + 28; ms[2].num_corners = 6; ms[2].uv = uv + 46; ms[2].cnormals = 1;
    for (i = 0; i < 3u; i++) {
        k->mats[i].diffuse = 0xFFFFFFFFu;
        k->mats[i].exponent = 11.0f;
        k->mats[i].texid = i + 1u;
        k->mats[i].attr = MB_USE_TEXTURE;
    }
    k->models[0].num_points = 10; k->models[0].points = p0; k->models[0].normals = n0; k->models[0].num_meshsets = 3; k->models[0].meshsets = ms;
    k->models[0].num_mats = 3; k->models[0].mats = k->mats; k->models[0].centre[1] = 0.375f; k->models[0].radius = 0.7f;
    k->models[1].num_points = 6; k->models[1].points = p1; k->models[1].normals = n1; k->models[1].radius = 0.6f;
    mb_node_set(&k->nodes[0], -1, 0, 0, 0.0f, 0.0f, 0.0f);
    mb_node_set(&k->nodes[1], 0, 1, 0, 0.0f, 1.0f, 0.0f);
    k->fig.version = 3;
    k->fig.num_nodes = 2;
    k->fig.num_models = 2;
    k->fig.desc = "test";
    return 0;
}
