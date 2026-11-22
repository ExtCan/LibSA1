/*
 * sa1_skin_pics.h - a file skin's pictures (lane r1b-pics of 1.0.0-beta1b; sadc docs/research/gsa1_100_skins.md 3.7 T1-T11 with Review 2
 * RS2.3, RS2.4, RS2.6, RS2.8; the specification is sadc/build/research/plan100s2/tex/section.md T1-T11). Internal: not part of the public API.
 *
 * FROZEN at the marker r1b-pics-header.done (2026-11-09). r1b-lib's sa1_skin_file.c calls these. A later need is a new function, never an edit.
 *
 * What it does. libsa1 decodes every picture of a file skin (the entries of a PVMX or PVM, PRS-packed allowed; single PNG, JPEG, DDS and PVR
 * pictures) into RGBA8 positions of the skin's own archive (SA1_ARCHIVE_SKIN_FIRST + slot), which sa1_texture_get / gsa1.Texture give as runs and
 * cl_textures.lua paints as every game texture (T1). A number a drawable part uses that has no picture is a fill: by default a 64 x 64 magenta
 * (FF00FF) and black checkerboard of 8 x 8 squares, alpha 255, one archive position per missing (set, number) (T2, the owner's answer 31).
 *
 * Sets (T3): BASE (Sonic's SONIC archive on the disc: BODY, CURLED, BALL, HEAD, own upgrade pieces), SUPER (SUPERSONIC: SUPER_BODY, SUPER_BALL;
 * with no Super source of its own the Super roles use BASE's positions), HUD (the base's lives icon, CON_REGULAR texture 12: one picture).
 * Which source serves a set, in this order: (1) named: sa1_skin_pic_src.set given by the host (the Mod Loader's name rule, or the owner's choice:
 * reported "named" when the source's file stem is the set's disc archive name, else "chosen"); (2) by measure: a source's score for a set is the
 * number of its global indexes found among that set's disc archive's (its entry name stems when it has none), a candidate with at least half its
 * entries and more than for any other model set; (3) of two or more candidates the pick by colour (RS2.3: at sa1k_pics_make only; BASE nearest
 * the disc set's mean colours, then SUPER among the candidates sharing BASE's pick's longest file-name prefix that ends at a word separator
 * (_ - . or a space; case-insensitive, the folder left out; all of them when none shares one); ties and "no comparable entry": the host's order,
 * with a line); (4) none: every number of the set missing (SUPER: BASE's positions). The HUD picture: a source of set HUD (a single; an archive's
 * entry with the lives icon's global index, else its entry 12), else the first entry across all sources whose global index is the base's lives
 * icon's.
 *
 * Positions (T4): dense, in this order: BASE's used numbers ascending (SUPER's merged in when SUPER has no source of its own), then SUPER's (only
 * when need->super_drawn and SUPER has a source), then HUD's one (only when asked and a HUD picture source exists); at most SA1_SKIN_TEX_MAX
 * (past it: no position, the part draws untextured, a line: note N5). A number of 256 or more never has a position (note N4 is r1b-fmt's).
 * Each position's sa1_texture: name "s<set>n<number>" plus "_missing", "_white" or "_sonic" for a fill; gbix as the source gave it (0xFFFFFFFF none);
 * pixel_format / data_format the PVR's for a PVR picture, else 0xFF; width / height as held (powers of two, at most pic_max: T7).
 *
 * Bounds (T5, T6, RS2.6, RS2.8): every read of a source is bounded by its `size`; validity by `file_size`. A picture 8 MiB, an archive 32 MiB
 * (a PRS unpacked at most 16 MiB), all picture bytes of a skin 64 MiB, 32 archives and 512 singles, a side 1..4096 and at most 16,777,216 pixels
 * read from the header before any inflate or scan (2,048 a side for Adam7 PNG and progressive JPEG, 1,024 for a PVR), all held RGBA 32 MiB,
 * at most SA1_SKIN_PIC_BUDGET source pixels decoded by one make (the colour pick's included), SA1_SKIN_CHECK_PRS_MAX of PRS output by one check,
 * a JPEG at most 64 scans, an inflate stream at most 16 + need / 1024 blocks and exactly `need` bytes. A picture's fault never fails a skin: it is
 * a missing number with its status and why (and one libsa1 log line, numbers and the host's file names only; never an entry name or a texel).
 *
 * Threads: the game thread (sa1_skin_check, sa1_skin_preload, sa1_skin_pictures), between ticks. No process state but the decoders' constant tables.
 * Integer-only and deterministic: x86 = x64, every run.
 */
#ifndef SA1_SKIN_PICS_H
#define SA1_SKIN_PICS_H

#include "sa1_internal.h"

/* sa1_skin_pic_info.status (one per position) */
#define SA1K_PIC_OK          0u   /* the picture (at the check: its header read, or not yet known) */
#define SA1K_PIC_NO_SOURCE   1u   /* no source serves the set */
#define SA1K_PIC_NO_ENTRY    2u   /* the source has no entry or line at that number, or the line's file is not there */
#define SA1K_PIC_REFUSED     3u   /* the entry or file was refused (why says which rule) */
#define SA1K_PIC_OVER        4u   /* over the skin's held bytes, the call's pixel budget, or the total bytes handed */

/* sa1_skin_pic_info.why: the reason in one code; sa1k_pics_why gives the words (the log line carries them with the numbers) */
#define SA1K_WHY_NONE           0u
#define SA1K_WHY_NO_SOURCE      1u   /* no pictures for the set */
#define SA1K_WHY_NO_ENTRY       2u   /* the pack has fewer entries */
#define SA1K_WHY_NOT_THERE      3u   /* its index.txt line names a file that is not there (a single of size 0) */
#define SA1K_WHY_NOT_PICTURE    4u   /* not a picture libsa1 reads (unknown first bytes) */
#define SA1K_WHY_KIND           5u   /* a picture of a kind not read (BMP, TGA, GIF, a GameCube archive, ...) */
#define SA1K_WHY_PNG            6u   /* a PNG that breaks a rule (the log says which) */
#define SA1K_WHY_PNG_CRC        7u   /* a PNG with a bad CRC in a critical chunk */
#define SA1K_WHY_INFLATE        8u   /* its compressed data is broken, or longer or shorter than the picture */
#define SA1K_WHY_JPEG           9u   /* a JPEG that breaks a rule */
#define SA1K_WHY_JPEG_KIND     10u   /* a JPEG of a kind not read (arithmetic, lossless, hierarchical, 12-bit, CMYK) */
#define SA1K_WHY_DDS           11u   /* a DDS that breaks a rule, or short of its blocks */
#define SA1K_WHY_DDS_KIND      12u   /* a DDS of a kind not read (DX10 header, cube, volume, another format) */
#define SA1K_WHY_PVR           13u   /* a PVR (PVM entry) LIB's reader refuses */
#define SA1K_WHY_PVR_KIND      14u   /* a palettised or bump PVR: needs a palette file */
#define SA1K_WHY_SIZE          15u   /* its sides or pixels are over the caps */
#define SA1K_WHY_FILE_BIG      16u   /* the picture file or entry is over 8 MiB */
#define SA1K_WHY_ARCHIVE       17u   /* its archive (PVMX, PVM, PRS) was refused */
#define SA1K_WHY_HELD          18u   /* over the skin's 32 MiB of pictures */
#define SA1K_WHY_BUDGET        19u   /* over the call's budget of decoded pixels */
#define SA1K_WHY_TOTAL         20u   /* over the 64 MiB of picture bytes a skin hands over */
#define SA1K_WHY_PARTIAL       21u   /* the bytes handed are not the whole file (first use needs the whole file) */
#define SA1K_WHY_MEMORY        22u   /* out of memory */
#define SA1K_WHY_COUNT         23u
const char *sa1k_pics_why(uint32_t why);

/* sa1_skin_src_info.how */
#define SA1K_HOW_NAMED       0u   /* the host named the set and the file stem is the set's disc archive's name */
#define SA1K_HOW_CHOSEN      1u   /* the host named the set (the owner's choice) */
#define SA1K_HOW_MEASURE     2u   /* the only candidate by measure */
#define SA1K_HOW_CANDIDATE   3u   /* a candidate not chosen (at the check: every candidate of a set with two or more, until the pick) */
#define SA1K_HOW_NONE        4u   /* matched no model set */
#define SA1K_HOW_COLOUR      5u   /* picked by colour among candidates (RS2.3) */

/* sa1_skin_pic_info.format */
#define SA1K_FMT_NONE        0u
#define SA1K_FMT_PNG         1u
#define SA1K_FMT_JPEG        2u
#define SA1K_FMT_DDS         3u
#define SA1K_FMT_PVR         4u

/* T11: decodes libsa1's own sample files (sa1_picture_samples.h, made by tests/make_pictures.py from numbers: no game byte, no mod byte) and
 * compares each RGBA's CRC-32; SA1_OK and "PNG ok, JPEG ok, DDS ok, PVMX ok, PVM ok, PRS ok, checkerboard ok", or SA1_ERR_BAD_FORMAT and the
 * first failure ("PNG failed (adam7)"). Any thread. sa1_skin_pics.c also defines the public sa1_skin_pictures_selftest (libsa1.h) with it, once
 * libsa1.h has SA1_API_SKIN_FILE: r1b-lib does not define it. */
sa1_status sa1k_pics_selftest(char *line, uint32_t line_size);

#if defined(SA1_API_SKIN_FILE)

/* What the skin draws: r1b-lib fills it from the roles (3.4) and the pieces 3.15.1 may add; a part never drawn does not count (T4) */
typedef struct sa1k_pics_need {
    uint8_t  used[SA1_SKIN_SETS][32];   /* bit (n & 7) of byte n >> 3: number n (0..255) of that set is used. used[SA1_SKIN_SET_HUD] bit 0: the
                                           skin asks for its lives icon (a skin.ini's use_life_icon, or a Mod Loader skin); its other bits are
                                           ignored */
    uint32_t super_drawn;               /* 1: the skin's Super roles are drawn, so SUPER is decoded and picked (beta 1b: 0; SUPER is told and listed) */
} sa1k_pics_need;

typedef struct sa1k_pics sa1k_pics;     /* a made set of pictures: the archive, its positions, their alpha kinds */

/* The host's picture fields of fd (kinds, sets, numbers, sizes against file_size, names at most SA1_SKIN_NAME_MAX, missing, pic_max, the
 * counts): SA1_OK, or SA1_ERR_INVALID_ARGUMENT through sa1_fail with the reason (the skin's fault HOST). sa1k_pics_check and _make call it
 * first; r1b-lib may call it before any model is parsed */
sa1_status sa1k_pics_validate(sa1_context *ctx, const sa1_skin_file_desc *fd);

/* sa1_skin_check's part: every source told (named, chosen, by measure; candidates listed), the used numbers, each position's status from headers
 * and indexes only; no picture decoded, at most SA1_SKIN_CHECK_PRS_MAX of PRS unpacked. Fills rep->num_pics, rep->pic[], rep->num_srcs (the
 * true count), rep->src[] (at most SA1_SKIN_SRC_INFO_MAX rows), rep->pics_bytes_held 0, rep->pics_ms 0; nothing else of rep. base_kind: 0 (Sonic,
 * loaded: SA1_ERR_NOT_LOADED otherwise; another kind SA1_ERR_UNSUPPORTED). A picture's fault is never an error: SA1_OK unless fd is bad
 * (SA1_ERR_INVALID_ARGUMENT) or memory runs out */
sa1_status sa1k_pics_check(sa1_context *ctx, int32_t base_kind, const sa1_skin_file_desc *fd, const sa1k_pics_need *need,
                           sa1_skin_report *rep);

/* sa1_skin_preload's and sa1_skin_pictures' part: as sa1k_pics_check, with whole files, then the colour pick (RS2.3) and the decode of every
 * position (T5, T7, T8) into a new set *out (the old one, if any, is the caller's to free after it has swapped; nothing shared). Also fills
 * rep->pics_bytes_held and rep->pics_ms, and each src[].colour (0xFFFF: not measured). SA1_OK with *out, else *out NULL and the status */
sa1_status sa1k_pics_make(sa1_context *ctx, int32_t base_kind, const sa1_skin_file_desc *fd, const sa1k_pics_need *need,
                          sa1_skin_report *rep, sa1k_pics **out);
void sa1k_pics_free(sa1_context *ctx, sa1k_pics *p);

/* what sa1k_archive answers for the file skin's archive (num_textures = the positions; valid until sa1k_pics_free) */
const sa1_archive *sa1k_pics_archive(const sa1k_pics *p);
/* the resolve (T4): the position of (set, number), -1: untextured (no position, number >= 256, a set with no positions). SUPER without a source
 * of its own answers BASE's position */
int32_t sa1k_pics_position(const sa1k_pics *p, uint32_t set, uint32_t number);
/* SA1_TEXALPHA_* of a position's held pixels (sa1_texture_alpha_kind), SA1_TEXALPHA_NONE for -1 */
uint32_t sa1k_pics_alpha(const sa1k_pics *p, int32_t position);
/* the RGBA bytes held */
uint32_t sa1k_pics_held(const sa1k_pics *p);

#endif /* SA1_API_SKIN_FILE */

#endif /* SA1_SKIN_PICS_H */
