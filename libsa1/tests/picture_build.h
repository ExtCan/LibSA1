/*
 * tests/picture_build.h - the C side of the test pictures (lane r1b-pics, 1.0.0-beta1b; sadc docs/research/gsa1_100_skins.md section 6 P1):
 * pictures made in memory from numbers for the caps (P4), the timed work bombs (P5, RS2.6) and the archives tests/picture_test.c builds itself.
 * tests/make_pictures.py makes the exact-content cases (P2, P3, P6) and the self-test samples. No game byte, no mod byte.
 */
#ifndef PICTURE_BUILD_H
#define PICTURE_BUILD_H

#include <stddef.h>
#include <stdint.h>

typedef struct pb_buf {
    uint8_t *p;
    size_t n, cap;
} pb_buf;

void pb_init(pb_buf *b);
void pb_free(pb_buf *b);
void pb_bytes(pb_buf *b, const void *p, size_t n);
void pb_u8(pb_buf *b, uint32_t v);
void pb_be32(pb_buf *b, uint32_t v);
void pb_le16(pb_buf *b, uint32_t v);
void pb_le32(pb_buf *b, uint32_t v);
void pb_le64(pb_buf *b, uint64_t v);
void pb_zero(pb_buf *b, size_t n);

uint32_t pb_crc32(uint32_t crc, const uint8_t *p, size_t n);
uint32_t pb_adler32(uint32_t a, const uint8_t *p, size_t n);

/* deflate kinds for pb_png */
#define PB_Z_STORED 0   /* stored blocks of at most 65,535 bytes */
#define PB_Z_ZEROS  1   /* fixed Huffman: a literal 0 then copies of 258 at distance 1 (the raw data must be all zero) */
/* a PNG of w x h whose every sample is 0 (filter bytes 0), colour type and depth as given; extra: bytes the zlib stream makes past the need
 * (+1: one byte more, -1: one less); pad_to: an ancillary chunk makes the file exactly this long (0: none) */
void pb_png(pb_buf *out, uint32_t w, uint32_t h, uint32_t ctype, uint32_t depth, uint32_t interlace, int zkind, int extra, size_t pad_to);
/* a progressive grey JPEG of w x h (sides multiples of 8): a DC first scan of zeros, then `ac` != 0: an AC first scan (band 1-63, Al 1) putting 1
 * into every coefficient, then `refines` scans: DC refinements (ac 0) or AC refinements of band 1-63 (Ah 1, Al 0) whose bits are all 0 */
void pb_jpeg_prog(pb_buf *out, uint32_t w, uint32_t h, int ac, uint32_t refines);
/* a JPEG frame header only (SOI, SOF0 or SOF2, EOI) of w x h, one component */
void pb_jpeg_frame(pb_buf *out, uint32_t w, uint32_t h, int progressive);
/* a DDS DXT1 of w x h, blocks of 0 */
void pb_dds_dxt1(pb_buf *out, uint32_t w, uint32_t h);
/* a PVRT chunk of w x h, ARGB1555 rectangle (data format 9), texels 0 */
void pb_pvrt(pb_buf *out, uint32_t w, uint32_t h);
/* a PVMX of n entries, each `entry` (n_bytes), global index gbix0 + i (gbix0 0xFFFFFFFF: none), names of name_len bytes ('n'), dims as given */
void pb_pvmx(pb_buf *out, uint32_t n, const uint8_t *entry, size_t n_bytes, uint32_t gbix0, uint32_t name_len);
/* a PVMX whose entry i is entries[i] (lens[i] bytes), with global index gbix[i] (0xFFFFFFFF: none) */
void pb_pvmx_list(pb_buf *out, uint32_t n, const uint8_t *const *entries, const size_t *lens, const uint32_t *gbix);
/* a PVM (PVMH, flags 0x0F) of PVRT chunks given whole, with names (NULL: "tex%03u") and global indexes (NULL: none) */
void pb_pvm(pb_buf *out, uint32_t n, const uint8_t *const *chunks, const size_t *lens, const char *const *names, const uint32_t *gbix);
/* a PRS stream of the bytes as literals (and short copies of runs) */
void pb_prs(pb_buf *out, const uint8_t *p, size_t n);
/* a flat w x h RGBA8 PNG of one colour (stored blocks) */
void pb_png_flat(pb_buf *out, uint32_t w, uint32_t h, const uint8_t rgba[4]);

#endif /* PICTURE_BUILD_H */
