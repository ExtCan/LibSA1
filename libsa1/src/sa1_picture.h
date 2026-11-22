/*
 * sa1_picture.h - libsa1's picture decoders and the picture pipeline (lane r1b-pics of 1.0.0-beta1b; sadc docs/research/gsa1_100_skins.md 3.7
 * T5-T8 with RS2.6, RS2.8; plan100s2/tex/section.md T5-T7). Internal: not part of the public API.
 *
 * Clean-room, from the public specifications only (no third-party code; their licences are recorded in the lane's notes, sadc/build/research/
 * r100/r1b-pics/notes.md): RFC 1950 / 1951 (zlib, deflate: sa1_inflate.c), the W3C PNG specification (sa1_picture.c), ITU-T T.81 with JFIF and
 * the Adobe APP14 transform flag (sa1_jpeg.c), Microsoft Learn's DDS header pages and "Block Compression (Direct3D 10)" (sa1_picture.c), the SADX
 * Mod Loader's PVMX layout as gsa1_100_skins.md 3.7 describes it (sa1_picture.c). PVM and PVR go through LIB's own sa1_pvm_parse / sa1_pvr_decode,
 * PRS through sa1_prs_decompress, as they are.
 *
 * Every decoder reads files anyone can drop in: every offset, count, size, length and depth is bounded before it is used; a picture's sides and
 * pixels are read from its header and checked before any inflate or scan; inflate's output is exactly the size the picture needs; every loop is
 * bounded by the input or the output. Integer-only and deterministic (x86 = x64). Memory through the host's allocator (sa1_host_mem_alloc);
 * no process state but constant tables. A failure gives a reason code (SA1K_WHY_*, sa1_skin_pics.h) and a line of plain words with numbers.
 */
#ifndef SA1_PICTURE_H
#define SA1_PICTURE_H

#include "sa1_internal.h"
#include "sa1_skin_pics.h"

#define SA1P_SIDE_MAX         4096u        /* a picture's side (RS2.6) */
#define SA1P_SIDE_MAX_WHOLE   2048u        /* Adam7 PNG and progressive JPEG, which decode whole */
#define SA1P_PVR_SIDE_MAX     1024u        /* LIB's PVR reader (SA1_MAX_TEX_DIM) */
#define SA1P_PIXELS_MAX       (16u << 20)  /* one picture's source pixels */
#define SA1P_FILE_MAX         (8u << 20)   /* a picture file, or an archive's entry */
#define SA1P_JPEG_SCANS_MAX   64u
#define SA1P_PVMX_ENTRIES_MAX 4096u
#define SA1P_PVMX_NAME_MAX    255u
#define SA1P_CHECKER_SIDE     64u          /* T2: 64 x 64, squares of 8 x 8, FF00FF where i + j is even, 000000 otherwise, alpha 255 */

/* kinds, by the first bytes */
#define SA1P_KIND_UNKNOWN  0u
#define SA1P_KIND_PNG      1u   /* = SA1K_FMT_PNG */
#define SA1P_KIND_JPEG     2u   /* = SA1K_FMT_JPEG */
#define SA1P_KIND_DDS      3u   /* = SA1K_FMT_DDS */
#define SA1P_KIND_PVR      4u   /* = SA1K_FMT_PVR: a PVRT chunk, a GBIX chunk before it allowed */
#define SA1P_KIND_PVMX     5u
#define SA1P_KIND_PVM      6u
#define SA1P_KIND_GVM      7u   /* a GameCube archive: not read */
#define SA1P_KIND_OTHER    8u   /* a picture of another kind (BMP, GIF, ...): not read */

typedef struct sa1p_error {
    uint32_t why;       /* SA1K_WHY_* */
    char     text[112]; /* the rule, numbers only: "a PNG with a bad CRC in IDAT (offset 4038 + 61)" */
} sa1p_error;

typedef struct sa1p_head {
    uint32_t kind;          /* SA1P_KIND_* */
    uint32_t w, h;          /* the picture's own size */
    uint32_t whole;         /* 1: decoded whole (Adam7, progressive JPEG): the smaller side cap */
    uint32_t pvr_pf, pvr_df;/* a PVR's pixel and data formats, else 0xFFFFFFFF */
    uint32_t gbix;          /* a PVR's GBIX chunk, else 0xFFFFFFFF */
} sa1p_head;

typedef struct sa1p_image {
    uint32_t w, h;
    uint8_t *rgba;          /* w * h * 4, sa1_host_mem_alloc of the host given to the decoder */
} sa1p_image;

uint32_t sa1p_sniff(const uint8_t *b, uint32_t n);
const char *sa1p_kind_name(uint32_t kind);

/* The header of a single picture (PNG, JPEG, DDS, PVR) from the first n bytes: SA1_OK with *hd (its caps checked); SA1_ERR_NOT_FOUND: the header
 * lies past n (known at first use only, RS2.8); else the refusal with *e */
sa1_status sa1p_header(const uint8_t *b, uint32_t n, sa1p_head *hd, sa1p_error *e);

/* Decodes a whole single picture to RGBA8 (*out; free its rgba with sa1_host_mem_free(mh, ...)). *budget: source pixels left for this call;
 * the picture's w * h is taken from it before the decode (SA1_ERR_LIMIT with SA1K_WHY_BUDGET when it does not fit). */
sa1_status sa1p_decode(const sa1_host *mh, const uint8_t *b, uint32_t n, uint64_t *budget, sa1p_image *out, sa1p_error *e);
void sa1p_image_free(const sa1_host *mh, sa1p_image *im);

/* the formats one by one (sa1p_decode sniffs and calls these; the tests call them directly) */
sa1_status sa1p_png_decode(const sa1_host *mh, const uint8_t *b, uint32_t n, uint64_t *budget, sa1p_image *out, sa1p_error *e);
sa1_status sa1p_png_header(const uint8_t *b, uint32_t n, sa1p_head *hd, sa1p_error *e);
sa1_status sa1p_jpeg_decode(const sa1_host *mh, const uint8_t *b, uint32_t n, uint64_t *budget, sa1p_image *out, sa1p_error *e);
sa1_status sa1p_jpeg_header(const uint8_t *b, uint32_t n, sa1p_head *hd, sa1p_error *e);
sa1_status sa1p_dds_decode(const sa1_host *mh, const uint8_t *b, uint32_t n, uint64_t *budget, sa1p_image *out, sa1p_error *e);
sa1_status sa1p_dds_header(const uint8_t *b, uint32_t n, sa1p_head *hd, sa1p_error *e);
sa1_status sa1p_pvr_decode1(const sa1_host *mh, const uint8_t *b, uint32_t n, uint64_t *budget, sa1p_image *out, sa1p_error *e);
sa1_status sa1p_pvr_header1(const uint8_t *b, uint32_t n, sa1p_head *hd, sa1p_error *e);

/* inflate (RFC 1950 zlib stream around RFC 1951 deflate): exactly `need` bytes out, in order, through sink (called with contiguous pieces of at
 * most 32,768 bytes); the Adler-32 checked; at most 16 + need / 1024 blocks; bytes after the Adler-32 ignored. SA1_ERR_BAD_FORMAT with
 * SA1K_WHY_INFLATE; a sink's own status is passed through */
typedef sa1_status (*sa1p_sink)(void *user, const uint8_t *p, uint32_t n);
sa1_status sa1p_inflate(const sa1_host *mh, const uint8_t *in, uint32_t in_len, uint64_t need, sa1p_sink sink, void *user, sa1p_error *e);

/* CRC-32 (ISO 3309 / PNG; reflected 0xEDB88320), from crc (0 at the start) */
uint32_t sa1p_crc32(uint32_t crc, const uint8_t *p, size_t n);

/* PVMX (the SADX Mod Loader's texture pack; gsa1_100_skins.md 3.7 "What a PVMX holds"): the bytes "PVMX", version 1, then entries of typed fields
 * (1 the global index u32, 2 a name up to a zero byte, 3 the dimensions u32 u32; 0 ends the fields; each type at most once an entry), each
 * followed by a u64 offset and a u64 size; a 0 where an entry would begin ends the index. The index is read within n bytes; offset + size must
 * lie within file_size (64-bit sums). *complete 0: the index runs past n (n < file_size: known at first use). A name is never kept: only its
 * place in the buffer, for the measure by names (compared in memory) */
typedef struct sa1p_pvmx_entry {
    uint32_t gbix;          /* 0xFFFFFFFF: no field 1 */
    uint32_t name_at, name_len;   /* the name field's place in the buffer (name_len 0: none) */
    uint32_t dim_w, dim_h;  /* the dimensions field (read and ignored: the picture's own size wins) */
    uint64_t offset, size;
} sa1p_pvmx_entry;
sa1_status sa1p_pvmx_parse(const uint8_t *b, uint32_t n, uint64_t file_size, sa1p_pvmx_entry *ents, uint32_t max_ents, uint32_t *count,
                           uint32_t *complete, sa1p_error *e);

/* The pipeline (T7). sa1p_reduce: while a side is over max_side, alpha-weighted 2 x 2 averages (a side of 1 stays 1; an odd side's last texel
 * pairs with itself): RGB = sum(c * a) / sum(a) rounded (the plain average when sum(a) is 0), alpha = the average rounded; *halvings counted.
 * sa1p_pow2: a side that is not a power of two is resampled to the next power of two by bilinear filtering with texel centres aligned and edges
 * clamped, in 16.16 fixed point; *resampled 1 when it did. Both replace im->rgba (the old freed) */
sa1_status sa1p_reduce(const sa1_host *mh, sa1p_image *im, uint32_t max_side, uint32_t *halvings);
sa1_status sa1p_pow2(const sa1_host *mh, sa1p_image *im, uint32_t *resampled);
uint32_t sa1p_next_pow2(uint32_t v);
/* the checkerboard (T2) and the white fill into rgba (64 * 64 * 4 / 8 * 8 * 4 bytes) */
void sa1p_checker(uint8_t *rgba);
void sa1p_white(uint8_t *rgba);

/* the self-test over a table of sa1p_sample (sa1_picture_samples.h): sa1k_pics_selftest runs it on libsa1's own table; tests run it on a changed
 * copy to see it fail with the right word */
sa1_status sa1p_selftest_samples(const void *samples, uint32_t num, char *line, uint32_t line_size);
/* a picture's own size against the caps (a side 1..side_max, at most SA1P_PIXELS_MAX pixels); what names it in the line */
sa1_status sa1p_caps(uint32_t w, uint32_t h, uint32_t side_max, const char *what, sa1p_error *e);
/* error helper */
sa1_status sa1p_err(sa1p_error *e, sa1_status st, uint32_t why, const char *fmt, ...) SA1_PRINTF(4, 5);

#endif /* SA1_PICTURE_H */
