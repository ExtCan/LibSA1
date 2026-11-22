#!/usr/bin/env python3
"""tests/make_pictures.py - libsa1's own test pictures, made from numbers (lane r1b-pics of 1.0.0-beta1b; sadc docs/research/gsa1_100_skins.md
3.7 T11 and section 6 P1-P7). Python's standard zlib, struct and hashlib only: no game byte, no mod byte, no third-party code.

    py -3.12 tests/make_pictures.py --samples src/sa1_picture_samples.h   T11's samples for sa1_skin_pictures_selftest (bytes + CRC-32 of the
                                                                          expected RGBA, every expected value computed here, independently)
    py -3.12 tests/make_pictures.py --corpus DIR                          P2-P4 and P6 cases for tests/picture_test.c: DIR/cases.txt and, per
                                                                          case, DIR/<name>.bin (the file) and DIR/<name>.rgba (u32 w, u32 h, RGBA)
    py -3.12 tests/make_pictures.py --compare                             OFP's independent side (tests/build_skin_pics.py): reads "E" lines
                                                                          (file path, entry, kind, the native decode's SHA-256) on stdin, decodes
                                                                          each entry here (PNG by zlib; the PVMX index by its own reader) and
                                                                          prints only counts: equal / different / not decoded here

The expected RGBA of every case is computed by this file's own models: the PNG conversion rules, the JPEG integer IDCT (the same 13-bit
constants and roundings libsa1's sa1_jpeg.c states; each sample within 1 of the float IDCT, asserted here), the DXT rules, the PVR texel
formats and twiddle order, the pipeline (2 x 2 alpha-weighted halving, 16.16 bilinear power-of-two resample) and the checkerboard.
"""
import argparse
import hashlib
import math
import os
import struct
import sys
import zlib


class Rng:
    """xorshift32, so every run makes the same pictures"""

    def __init__(self, seed):
        self.s = seed & 0xFFFFFFFF or 1

    def next(self):
        s = self.s
        s ^= (s << 13) & 0xFFFFFFFF
        s ^= s >> 17
        s ^= (s << 5) & 0xFFFFFFFF
        self.s = s
        return s

    def below(self, n):
        return self.next() % n


# ---------------------------------------------------------------------------------------------------------------------------------
# PNG
# ---------------------------------------------------------------------------------------------------------------------------------
PNG_SIG = b"\x89PNG\r\n\x1a\n"
A7 = [(0, 0, 8, 8), (4, 0, 8, 8), (0, 4, 4, 8), (2, 0, 4, 4), (0, 2, 2, 4), (1, 0, 2, 2), (0, 1, 1, 2)]
CHANNELS = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}


def chunk(t, data):
    return struct.pack(">I", len(data)) + t + data + struct.pack(">I", zlib.crc32(t + data) & 0xFFFFFFFF)


def pack_row(samples, depth):
    if depth == 8:
        return bytes(samples)
    if depth == 16:
        return b"".join(struct.pack(">H", v) for v in samples)
    out, acc, nb = bytearray(), 0, 0
    for v in samples:
        acc = (acc << depth) | v
        nb += depth
        if nb == 8:
            out.append(acc)
            acc, nb = 0, 0
    if nb:
        out.append(acc << (8 - nb))
    return bytes(out)


def paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    return b if pb <= pc else c


def filter_row(ft, raw, prev, bpp):
    out = bytearray([ft])
    for i, x in enumerate(raw):
        a = raw[i - bpp] if i >= bpp else 0
        b = prev[i]
        c = prev[i - bpp] if i >= bpp else 0
        pred = [0, a, b, (a + b) >> 1, paeth(a, b, c)][ft]
        out.append((x - pred) & 255)
    return out


def png_raw(w, h, ctype, depth, sample, interlace, filters):
    """the filtered scanlines (the zlib payload)"""
    ch = CHANNELS[ctype]
    bpp = max(1, ch * depth // 8)
    passes = A7 if interlace else [(0, 0, 1, 1)]
    out = bytearray()
    row_no = 0
    for (x0, y0, dx, dy) in passes:
        pw = (w - x0 + dx - 1) // dx if w > x0 else 0
        ph = (h - y0 + dy - 1) // dy if h > y0 else 0
        if pw == 0 or ph == 0:
            continue
        rb = (pw * ch * depth + 7) // 8
        prev = bytes(rb)
        for py in range(ph):
            samples = []
            for px in range(pw):
                samples.extend(sample(x0 + px * dx, y0 + py * dy))
            raw = pack_row(samples, depth)
            ft = filters[row_no % len(filters)]
            row_no += 1
            out += filter_row(ft, raw, prev, bpp)
            prev = raw
    return bytes(out)


def to8(v16):
    return (v16 * 255 + 32767) // 65535


def png_expect(w, h, ctype, depth, sample, plte=None, trns=None):
    out = bytearray()
    mx = (1 << depth) - 1
    for y in range(h):
        for x in range(w):
            s = sample(x, y)
            if ctype == 0:
                g = to8(s[0]) if depth == 16 else s[0] * 255 // mx
                a = 0 if (trns is not None and s[0] == trns[0]) else 255
                out += bytes([g, g, g, a])
            elif ctype == 2:
                rgb = [to8(v) for v in s] if depth == 16 else list(s)
                a = 0 if (trns is not None and tuple(s) == tuple(trns)) else 255
                out += bytes(rgb + [a])
            elif ctype == 3:
                r, g, b = plte[s[0]]
                a = trns[s[0]] if (trns is not None and s[0] < len(trns)) else 255
                out += bytes([r, g, b, a])
            elif ctype == 4:
                g, a = (to8(s[0]), to8(s[1])) if depth == 16 else (s[0], s[1])
                out += bytes([g, g, g, a])
            else:
                out += bytes([to8(v) for v in s] if depth == 16 else list(s))
    return bytes(out)


def png_file(w, h, ctype, depth, sample, interlace=0, plte=None, trns=None, level=6, strategy=zlib.Z_DEFAULT_STRATEGY, filters=(0,),
             idat_split=0, extra=(), raw_override=None, zlib_override=None):
    raw = raw_override if raw_override is not None else png_raw(w, h, ctype, depth, sample, interlace, list(filters))
    if zlib_override is not None:
        z = zlib_override
    else:
        co = zlib.compressobj(level, zlib.DEFLATED, 15, 9, strategy)
        z = co.compress(raw) + co.flush()
    out = PNG_SIG + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, depth, ctype, 0, 0, interlace))
    for t, d in extra:
        out += chunk(t, d)
    if plte is not None:
        out += chunk(b"PLTE", b"".join(bytes(c) for c in plte))
    if trns is not None:
        if ctype == 3:
            out += chunk(b"tRNS", bytes(trns))
        elif ctype == 0:
            out += chunk(b"tRNS", struct.pack(">H", trns[0]))
        else:
            out += chunk(b"tRNS", struct.pack(">HHH", *trns))
    if idat_split and len(z) > idat_split:
        for i in range(0, len(z), idat_split):
            out += chunk(b"IDAT", z[i:i + idat_split])
    else:
        out += chunk(b"IDAT", z)
    out += chunk(b"IEND", b"")
    return out


def png_decode(b):
    """an independent PNG decode (for OFP): RGBA8 bytes, w, h; raises ValueError"""
    if b[:8] != PNG_SIG:
        raise ValueError("signature")
    pos, ihdr, plte, trns, idat = 8, None, None, None, bytearray()
    while pos + 12 <= len(b):
        n = struct.unpack(">I", b[pos:pos + 4])[0]
        t = b[pos + 4:pos + 8]
        d = b[pos + 8:pos + 8 + n]
        if t == b"IHDR":
            ihdr = struct.unpack(">IIBBBBB", d)
        elif t == b"PLTE":
            plte = [tuple(d[i:i + 3]) for i in range(0, len(d), 3)]
        elif t == b"tRNS":
            trns = d
        elif t == b"IDAT":
            idat += d
        elif t == b"IEND":
            break
        pos += 12 + n
    w, h, depth, ctype, _, _, interlace = ihdr
    raw = zlib.decompress(bytes(idat))
    ch = CHANNELS[ctype]
    bpp = max(1, ch * depth // 8)
    img = [None] * (w * h)
    passes = A7 if interlace else [(0, 0, 1, 1)]
    p = 0
    for (x0, y0, dx, dy) in passes:
        pw = (w - x0 + dx - 1) // dx if w > x0 else 0
        ph = (h - y0 + dy - 1) // dy if h > y0 else 0
        if pw == 0 or ph == 0:
            continue
        rb = (pw * ch * depth + 7) // 8
        prev = bytearray(rb)
        for py in range(ph):
            ft = raw[p]
            cur = bytearray(raw[p + 1:p + 1 + rb])
            p += 1 + rb
            for i in range(rb):
                a = cur[i - bpp] if i >= bpp else 0
                bb = prev[i]
                c = prev[i - bpp] if i >= bpp else 0
                pred = [0, a, bb, (a + bb) >> 1, paeth(a, bb, c)][ft]
                cur[i] = (cur[i] + pred) & 255
            for px in range(pw):
                s = []
                for k in range(ch):
                    idx = px * ch + k
                    if depth == 16:
                        s.append((cur[2 * idx] << 8) | cur[2 * idx + 1])
                    elif depth == 8:
                        s.append(cur[idx])
                    else:
                        bit = idx * depth
                        s.append((cur[bit >> 3] >> (8 - depth - (bit & 7))) & ((1 << depth) - 1))
                img[(y0 + py * dy) * w + x0 + px * dx] = s
            prev = cur
    key = None
    if trns is not None and ctype in (0, 2):
        key = [struct.unpack(">H", trns[i:i + 2])[0] for i in range(0, len(trns), 2)]
    pal_a = list(trns) if (trns is not None and ctype == 3) else None
    smp = lambda x, y: img[y * w + x]
    return png_expect(w, h, ctype, depth, smp, plte, (key if ctype in (0, 2) else pal_a)), w, h


# ---------------------------------------------------------------------------------------------------------------------------------
# raw deflate, bit by bit (for crafted streams the zlib module will not write)
# ---------------------------------------------------------------------------------------------------------------------------------
class DeflateBits:
    def __init__(self):
        self.out = bytearray()
        self.acc = 0
        self.n = 0

    def bits(self, v, n):
        self.acc |= v << self.n
        self.n += n
        while self.n >= 8:
            self.out.append(self.acc & 255)
            self.acc >>= 8
            self.n -= 8

    def huff(self, code, length):
        r = 0
        for i in range(length):
            r = (r << 1) | ((code >> i) & 1)
        self.bits(r, length)

    def align(self):
        if self.n:
            self.out.append(self.acc & 255)
            self.acc = 0
            self.n = 0

    def done(self):
        self.align()
        return bytes(self.out)


def fixed_code(sym):
    if sym < 144:
        return 0x30 + sym, 8
    if sym < 256:
        return 0x190 + sym - 144, 9
    if sym < 280:
        return sym - 256, 7
    return 0xC0 + sym - 280, 8


def zwrap(deflate, payload_for_adler):
    return b"\x78\x01" + deflate + struct.pack(">I", zlib.adler32(payload_for_adler) & 0xFFFFFFFF)


# ---------------------------------------------------------------------------------------------------------------------------------
# JPEG: an encoder from chosen quantised coefficients, and libsa1's integer model of the decode
# ---------------------------------------------------------------------------------------------------------------------------------
ZZ = [0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28, 35, 42, 49,
      56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63]
IDCT = [[int(round(8192 * ((1 / math.sqrt(2)) if k == 0 else 1.0) / 2 * math.cos((2 * n + 1) * k * math.pi / 16))) for k in range(8)]
        for n in range(8)]


def clamp16(v):
    return -32768 if v < -32768 else 32767 if v > 32767 else v


def idct_int(F):
    """libsa1's integer IDCT (sa1_jpeg.c j_idct): F natural order, dequantised; 64 samples"""
    t1 = [0] * 64
    for u in range(8):
        for n in range(8):
            s = sum(IDCT[n][v] * F[v * 8 + u] for v in range(8))
            t1[n * 8 + u] = (s + 512) >> 10
    out = [0] * 64
    for n in range(8):
        for x in range(8):
            s = sum(IDCT[x][u] * t1[n * 8 + u] for u in range(8))
            o = ((s + 32768) >> 16) + 128
            out[n * 8 + x] = 0 if o < 0 else 255 if o > 255 else o
    return out


def idct_float(F):
    out = [0] * 64
    for y in range(8):
        for x in range(8):
            s = 0.0
            for v in range(8):
                for u in range(8):
                    cu = 1 / math.sqrt(2) if u == 0 else 1.0
                    cv = 1 / math.sqrt(2) if v == 0 else 1.0
                    s += cu * cv * F[v * 8 + u] * math.cos((2 * x + 1) * u * math.pi / 16) * math.cos((2 * y + 1) * v * math.pi / 16)
            o = int(math.floor(s / 4 + 128 + 0.5))
            out[y * 8 + x] = 0 if o < 0 else 255 if o > 255 else o
    return out


def ycc_rgb(y, cb, cr):
    cb -= 128
    cr -= 128
    c = lambda v: 0 if v < 0 else 255 if v > 255 else v
    return c(y + ((91881 * cr + 32768) >> 16)), c(y + ((-22554 * cb - 46802 * cr + 32768) >> 16)), c(y + ((116130 * cb + 32768) >> 16))


class JBits:
    def __init__(self):
        self.out = bytearray()
        self.acc = 0
        self.n = 0

    def put(self, v, n):
        for i in range(n - 1, -1, -1):
            self.acc = (self.acc << 1) | ((v >> i) & 1)
            self.n += 1
            if self.n == 8:
                self.out.append(self.acc)
                if self.acc == 0xFF:
                    self.out.append(0)
                self.acc = 0
                self.n = 0

    def flush(self):
        if self.n:
            self.put((1 << (8 - self.n)) - 1, 8 - self.n)
        return bytes(self.out)


def huff_lengths(freq):
    """T.81 K.2 (Figures K.1 and K.3): code lengths of at most 16 bits, symbol 256 reserved so no code is all ones"""
    freq = dict(freq)
    freq[256] = 1
    syms = sorted(freq)
    f = {s: freq[s] for s in syms}
    size = {s: 0 for s in syms}
    others = {s: None for s in syms}
    live = dict(f)
    while len(live) > 1:
        v1 = min(live, key=lambda s: (live[s], -s))
        a = live.pop(v1)
        v2 = min(live, key=lambda s: (live[s], -s))
        live[v2] += a
        s = v2
        size[s] += 1
        while others[s] is not None:
            s = others[s]
            size[s] += 1
        others[s] = v1
        s = v1
        size[s] += 1
        while others[s] is not None:
            s = others[s]
            size[s] += 1
    bits = [0] * 33
    for s in syms:
        if size[s]:
            bits[size[s]] += 1
    i = 32
    while i > 16:
        while bits[i] > 0:
            j = i - 2
            while bits[j] == 0:
                j -= 1
            bits[i] -= 2
            bits[i - 1] += 1
            bits[j + 1] += 2
            bits[j] -= 1
        i -= 1
    while bits[i] == 0:
        i -= 1
    bits[i] -= 1
    order = sorted([s for s in syms if s != 256], key=lambda s: (size[s], s))
    lens = []
    for L in range(1, 17):
        lens += [L] * bits[L]
    table = {}
    code = 0
    k = 0
    vals = []
    for L in range(1, 17):
        for _ in range(bits[L]):
            s = order[k]
            table[s] = (code, L)
            vals.append(s)
            code += 1
            k += 1
        code <<= 1
    return bits[1:17], vals, table


def dht(tc, th, bits, vals):
    return bytes([tc << 4 | th]) + bytes(bits) + bytes(vals)


def seg(m, data):
    return bytes([0xFF, m]) + struct.pack(">H", len(data) + 2) + data


def category(v):
    a = abs(v)
    n = 0
    while a:
        n += 1
        a >>= 1
    return n


def vbits(v, n):
    return v if v >= 0 else v + (1 << n) - 1


class JpegSpec:
    """components [(id, h, v, tq)], width, height, quant tables {tq: 64 natural-order values}, coefficient blocks per component (natural
    order, quantised) of the MCU-padded grid"""

    def __init__(self, w, h, comps, qt, rng, density=0.25, mag=12, dc_only=False):
        self.w, self.h, self.comps, self.qt = w, h, comps, qt
        self.hmax = max(c[1] for c in comps)
        self.vmax = max(c[2] for c in comps)
        if len(comps) == 1:
            self.comps = [(comps[0][0], 1, 1, comps[0][3])]
            self.hmax = self.vmax = 1
        self.mcux = (w + 8 * self.hmax - 1) // (8 * self.hmax)
        self.mcuy = (h + 8 * self.vmax - 1) // (8 * self.vmax)
        self.blocks = []
        for (cid, ch, cv, tq) in self.comps:
            bw, bh = self.mcux * ch, self.mcuy * cv
            grid = []
            for _ in range(bw * bh):
                blk = [0] * 64
                blk[0] = rng.below(2 * 60 + 1) - 60
                if not dc_only:
                    for k in range(1, 64):
                        if rng.below(1000) < density * 1000 * (1.0 if k < 10 else 0.3):
                            blk[ZZ[k]] = rng.below(2 * mag + 1) - mag
                grid.append(blk)
            self.blocks.append((bw, bh, grid))

    def nb(self, ci):
        cid, ch, cv, tq = self.comps[ci]
        cw = (self.w * ch + self.hmax - 1) // self.hmax
        chh = (self.h * cv + self.vmax - 1) // self.vmax
        return (cw + 7) // 8, (chh + 7) // 8

    def expect(self, adobe_rgb=False, check_float=True):
        planes = []
        for ci, (cid, ch, cv, tq) in enumerate(self.comps):
            bw, bh, grid = self.blocks[ci]
            q = self.qt[tq]
            pl = bytearray(bw * 8 * bh * 8)
            for by in range(bh):
                for bx in range(bw):
                    F = [clamp16(grid[by * bw + bx][i] * q[i]) for i in range(64)]
                    s = idct_int(F)
                    if check_float:
                        fl = idct_float(F)
                        assert max(abs(a - b) for a, b in zip(s, fl)) <= 1, "integer IDCT more than 1 from the float one"
                    for y in range(8):
                        for x in range(8):
                            pl[(by * 8 + y) * bw * 8 + bx * 8 + x] = s[y * 8 + x]
            planes.append((bw * 8, pl, ch, cv))
        out = bytearray()
        for y in range(self.h):
            for x in range(self.w):
                s = []
                for (stride, pl, ch, cv) in planes:
                    s.append(pl[(y * cv // self.vmax) * stride + x * ch // self.hmax])
                if len(s) == 1:
                    out += bytes([s[0]] * 3 + [255])
                elif adobe_rgb:
                    out += bytes(s + [255])
                else:
                    out += bytes(list(ycc_rgb(*s)) + [255])
        return bytes(out)


def jpeg_header(spec, sof, restart=0, adobe=None, qt16=False):
    out = b"\xFF\xD8" + seg(0xE0, b"JFIF\x00\x01\x01\x00\x00\x01\x00\x01\x00\x00")
    if adobe is not None:
        out += seg(0xEE, b"Adobe" + struct.pack(">HHHB", 100, 0, 0, adobe))
    for tq, q in sorted(spec.qt.items()):
        if qt16:
            out += seg(0xDB, bytes([0x10 | tq]) + b"".join(struct.pack(">H", q[ZZ[k]]) for k in range(64)))
        else:
            out += seg(0xDB, bytes([tq]) + bytes(q[ZZ[k]] for k in range(64)))
    sofd = bytes([8]) + struct.pack(">HH", spec.h, spec.w) + bytes([len(spec.comps)])
    for (cid, ch, cv, tq) in spec.comps:
        sofd += bytes([cid, ch << 4 | cv, tq])
    out += seg(sof, sofd)
    if restart:
        out += seg(0xDD, struct.pack(">H", restart))
    return out


def scan_units(spec, cis):
    """the blocks of a scan in order: [(ci, bx, by)] per MCU"""
    units = []
    if len(cis) > 1:
        for my in range(spec.mcuy):
            for mx in range(spec.mcux):
                mcu = []
                for ci in cis:
                    _, ch, cv, _ = spec.comps[ci]
                    for y in range(cv):
                        for x in range(ch):
                            mcu.append((ci, mx * ch + x, my * cv + y))
                units.append(mcu)
    else:
        ci = cis[0]
        nbw, nbh = spec.nb(ci)
        for by in range(nbh):
            for bx in range(nbw):
                units.append([(ci, bx, by)])
    return units


def coef(spec, ci, bx, by):
    bw, bh, grid = spec.blocks[ci]
    return grid[by * bw + bx]


def jpeg_sequential(spec, sof=0xC0, restart=0, adobe=None, qt16=False, separate_scans=False):
    """baseline / extended: one interleaved scan (or one scan per component)"""
    out = jpeg_header(spec, sof, restart, adobe, qt16)
    groups = [[i] for i in range(len(spec.comps))] if separate_scans else [list(range(len(spec.comps)))]
    for cis in groups:
        units = scan_units(spec, cis)
        # frequencies
        fdc, fac = {}, {}
        pred = {ci: 0 for ci in cis}
        syms = []
        for mi, mcu in enumerate(units):
            if restart and mi and mi % restart == 0:
                pred = {ci: 0 for ci in cis}
                syms.append(("RST", (mi // restart - 1) & 7))
            for (ci, bx, by) in mcu:
                c = coef(spec, ci, bx, by)
                d = c[0] - pred[ci]
                pred[ci] = c[0]
                n = category(d)
                fdc[n] = fdc.get(n, 0) + 1
                syms.append(("DC", ci, n, vbits(d, n)))
                run = 0
                for k in range(1, 64):
                    v = c[ZZ[k]]
                    if v == 0:
                        run += 1
                        continue
                    while run > 15:
                        fac[0xF0] = fac.get(0xF0, 0) + 1
                        syms.append(("AC", ci, 0xF0, 0, 0))
                        run -= 16
                    n = category(v)
                    s = (run << 4) | n
                    fac[s] = fac.get(s, 0) + 1
                    syms.append(("AC", ci, s, vbits(v, n), n))
                    run = 0
                if run:
                    fac[0] = fac.get(0, 0) + 1
                    syms.append(("AC", ci, 0, 0, 0))
        bdc, vdc, tdc = huff_lengths(fdc)
        bac, vac, tac = huff_lengths(fac or {0: 1})
        out += seg(0xC4, dht(0, 0, bdc, vdc) + dht(1, 0, bac, vac))
        sos = bytes([len(cis)])
        for ci in cis:
            sos += bytes([spec.comps[ci][0], 0x00])
        sos += bytes([0, 63, 0])
        out += seg(0xDA, sos)
        bw = JBits()
        for s in syms:
            if s[0] == "RST":
                out += bw.flush() + bytes([0xFF, 0xD0 + s[1]])
                bw = JBits()
            elif s[0] == "DC":
                code, L = tdc[s[2]]
                bw.put(code, L)
                bw.put(s[3], s[2])
            else:
                code, L = tac[s[2]]
                bw.put(code, L)
                if s[4]:
                    bw.put(s[3], s[4])
        out += bw.flush()
    return out + b"\xFF\xD9"


def jpeg_progressive(spec, restart=0):
    """a progressive script: DC first (Al 1) interleaved, DC refine, per component AC 1-5 first (Al 1), AC 6-63 first (Al 0),
    AC 1-5 refine (Al 0)"""
    out = jpeg_header(spec, 0xC2, restart)
    cis_all = list(range(len(spec.comps)))
    script = [("dc", cis_all, 0, 0, 0, 1), ("dc", cis_all, 0, 0, 1, 0)]
    for ci in cis_all:
        script += [("ac", [ci], 1, 5, 0, 1), ("ac", [ci], 6, 63, 0, 0)]
    for ci in cis_all:
        script.append(("ac", [ci], 1, 5, 1, 0))
    for (kind, cis, ss, se, ah, al) in script:
        units = scan_units(spec, cis)
        ops = []          # ("H", sym) huffman symbol, ("B", value, nbits) raw bits, ("RST", n)
        if kind == "dc":
            pred = {ci: 0 for ci in cis}
            for mi, mcu in enumerate(units):
                if restart and mi and mi % restart == 0:
                    pred = {ci: 0 for ci in cis}
                    ops.append(("RST", (mi // restart - 1) & 7))
                for (ci, bx, by) in mcu:
                    v = coef(spec, ci, bx, by)[0]
                    if ah == 0:
                        t = v >> al
                        d = t - pred[ci]
                        pred[ci] = t
                        n = category(d)
                        ops.append(("H", n))
                        ops.append(("B", vbits(d, n), n))
                    else:
                        ops.append(("B", (v >> al) & 1, 1))
        else:
            eobrun = 0
            be = []        # buffered correction bits (refine)

            def flush_eob(ops_, eobrun_, be_):
                if eobrun_ == 0:
                    return
                r = eobrun_.bit_length() - 1
                ops_.append(("H", r << 4))
                if r:
                    ops_.append(("B", eobrun_ - (1 << r), r))
                for b in be_:
                    ops_.append(("B", b, 1))
                be_.clear()

            for mi, mcu in enumerate(units):
                if restart and mi and mi % restart == 0:
                    flush_eob(ops, eobrun, be)
                    eobrun = 0
                    ops.append(("RST", (mi // restart - 1) & 7))
                (ci, bx, by) = mcu[0]
                c = coef(spec, ci, bx, by)
                if ah == 0:
                    run = 0
                    last = 0
                    for k in range(ss, se + 1):
                        if (abs(c[ZZ[k]]) >> al) != 0:
                            last = k
                    if last == 0:
                        eobrun += 1
                        if eobrun == 0x7FFF:
                            flush_eob(ops, eobrun, be)
                            eobrun = 0
                        continue
                    flush_eob(ops, eobrun, be)
                    eobrun = 0
                    for k in range(ss, se + 1):
                        v = c[ZZ[k]]
                        t = (abs(v) >> al)
                        if t == 0:
                            run += 1
                            continue
                        while run > 15:
                            ops.append(("H", 0xF0))
                            run -= 16
                        tv = t if v > 0 else -t
                        n = category(tv)
                        ops.append(("H", (run << 4) | n))
                        ops.append(("B", vbits(tv, n), n))
                        run = 0
                    if run:
                        eobrun += 1
                        if eobrun == 0x7FFF:
                            flush_eob(ops, eobrun, be)
                            eobrun = 0
                else:
                    # successive approximation refinement (T.81 G.1.2.3, encoder side)
                    absv = [abs(c[ZZ[k]]) >> al for k in range(64)]
                    eob = 0
                    for k in range(ss, se + 1):
                        if absv[k] == 1:
                            eob = k
                    run = 0
                    br = []        # correction bits since the last symbol
                    for k in range(ss, se + 1):
                        t = absv[k]
                        if t == 0:
                            run += 1
                            continue
                        while run > 15 and k <= eob:
                            flush_eob(ops, eobrun, be)
                            eobrun = 0
                            ops.append(("H", 0xF0))
                            run -= 16
                            for b in br:
                                ops.append(("B", b, 1))
                            br = []
                        if t > 1:
                            br.append(t & 1)
                            continue
                        flush_eob(ops, eobrun, be)
                        eobrun = 0
                        ops.append(("H", (run << 4) | 1))
                        ops.append(("B", 1 if c[ZZ[k]] > 0 else 0, 1))
                        for b in br:
                            ops.append(("B", b, 1))
                        br = []
                        run = 0
                    if run > 0 or br:
                        eobrun += 1
                        be.extend(br)
                        if eobrun == 0x7FFF or len(be) > 937:
                            flush_eob(ops, eobrun, be)
                            eobrun = 0
            flush_eob(ops, eobrun, be)
        freq = {}
        for o in ops:
            if o[0] == "H":
                freq[o[1]] = freq.get(o[1], 0) + 1
        sos = bytes([len(cis)])
        if freq:
            bits, vals, table = huff_lengths(freq)
            out += seg(0xC4, dht(0 if kind == "dc" else 1, 0, bits, vals))
        else:
            table = {}
        for ci in cis:
            sos += bytes([spec.comps[ci][0], 0x00])
        sos += bytes([ss, se, ah << 4 | al])
        out += seg(0xDA, sos)
        bw = JBits()
        for o in ops:
            if o[0] == "RST":
                out += bw.flush() + bytes([0xFF, 0xD0 + o[1]])
                bw = JBits()
            elif o[0] == "H":
                code, L = table[o[1]]
                bw.put(code, L)
            elif o[2]:
                bw.put(o[1], o[2])
        out += bw.flush()
    return out + b"\xFF\xD9"


# ---------------------------------------------------------------------------------------------------------------------------------
# DDS
# ---------------------------------------------------------------------------------------------------------------------------------
def dds_header(w, h, pf_flags, fourcc=0, bits=0, masks=(0, 0, 0, 0), caps2=0, extra_flags=0, depth=0):
    hd = struct.pack("<4sIIIIIII", b"DDS ", 124, 0x1007 | extra_flags, h, w, 0, depth, 0) + bytes(44)
    hd += struct.pack("<IIIIIIII", 32, pf_flags, fourcc, bits, *masks)
    hd += struct.pack("<IIIII", 0x1000, caps2, 0, 0, 0)
    assert len(hd) == 128
    return hd


def expand565(v):
    r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
    return [(r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)]


def dxt_colour_expect(blk, four):
    c0, c1, idx = struct.unpack("<HHI", blk)
    a, b = expand565(c0), expand565(c1)
    if four or c0 > c1:
        pal = [a + [255], b + [255], [(2 * a[i] + b[i] + 1) // 3 for i in range(3)] + [255], [(a[i] + 2 * b[i] + 1) // 3 for i in range(3)] + [255]]
    else:
        pal = [a + [255], b + [255], [(a[i] + b[i]) // 2 for i in range(3)] + [255], [0, 0, 0, 0]]
    return [list(pal[(idx >> (2 * i)) & 3]) for i in range(16)]


def dds_dxt(w, h, kind, rng, fourcc=None):
    bw, bh = (w + 3) // 4, (h + 3) // 4
    data = bytearray()
    px = [[0, 0, 0, 0] for _ in range(bw * 4 * bh * 4)]
    for by in range(bh):
        for bx in range(bw):
            c0, c1 = rng.below(65536), rng.below(65536)
            if kind == 1 and (bx + by) % 2 == 1:
                c0, c1 = min(c0, c1), max(c0, c1)       # three-colour mode with transparent black
            idx = rng.next()
            cblk = struct.pack("<HHI", c0, c1, idx)
            if kind == 1:
                cols = dxt_colour_expect(cblk, False)
                data += cblk
            elif kind == 3:
                ab = bytes(rng.below(256) for _ in range(8))
                cols = dxt_colour_expect(cblk, True)
                for i in range(16):
                    cols[i][3] = ((ab[i >> 1] >> ((i & 1) * 4)) & 15) * 17
                data += ab + cblk
            else:
                a0, a1 = rng.below(256), rng.below(256)
                if (bx + by) % 2 == 1:
                    a0, a1 = min(a0, a1), max(a0, a1)
                abits = rng.next() | (rng.below(65536) << 32)
                al = [a0, a1]
                if a0 > a1:
                    al += [((7 - k) * a0 + k * a1 + 3) // 7 for k in range(1, 7)]
                else:
                    al += [((5 - k) * a0 + k * a1 + 2) // 5 for k in range(1, 5)] + [0, 255]
                cols = dxt_colour_expect(cblk, True)
                for i in range(16):
                    cols[i][3] = al[(abits >> (3 * i)) & 7]
                data += bytes([a0, a1]) + abits.to_bytes(6, "little") + cblk
            for i in range(16):
                px[(by * 4 + (i >> 2)) * bw * 4 + bx * 4 + (i & 3)] = cols[i]
    fc = fourcc or {1: b"DXT1", 3: b"DXT3", 5: b"DXT5"}[kind]
    hd = dds_header(w, h, 0x4, struct.unpack("<I", fc)[0])
    exp = bytearray()
    for y in range(h):
        for x in range(w):
            exp += bytes(px[y * bw * 4 + x])
    return hd + bytes(data), bytes(exp)


def dds_masks(w, h, bits, masks, pf_flags, rng):
    def sh_w(m):
        if m == 0:
            return 0, 0
        s = (m & -m).bit_length() - 1
        return s, bin(m >> s).count("1")

    data = bytearray()
    exp = bytearray()
    lum = pf_flags & 0x20000
    alpha_only = not (pf_flags & (0x40 | 0x20000))
    has_a = pf_flags & (0x1 | 0x2)
    for _ in range(w * h):
        v = rng.next() & ((1 << bits) - 1 if bits < 32 else 0xFFFFFFFF)
        data += v.to_bytes(bits // 8, "little")
        c = []
        for i, m in enumerate(masks):
            if (alpha_only and i < 3) or (lum and i in (1, 2)) or (i == 3 and not has_a):
                c.append(None)
                continue
            s, wd = sh_w(m)
            x = (v & m) >> s
            c.append(0 if wd == 0 else (x if wd == 8 else (x * 255 + ((1 << wd) - 1) // 2) // ((1 << wd) - 1)))
        r = c[0] or 0
        g = r if lum else (c[1] or 0)
        b = r if lum else (c[2] or 0)
        a = c[3] if (c[3] is not None and masks[3]) else 255
        exp += bytes([r, g, b, a])
    return dds_header(w, h, pf_flags, 0, bits, masks) + bytes(data), bytes(exp)


# ---------------------------------------------------------------------------------------------------------------------------------
# PVR, PVM, PRS, PVMX
# ---------------------------------------------------------------------------------------------------------------------------------
def twiddle(x, y):
    r = 0
    for b in range(11):
        r |= ((y >> b) & 1) << (2 * b)
        r |= ((x >> b) & 1) << (2 * b + 1)
    return r


def twiddled_index(x, y, w, h):
    s = min(w, h)
    return (x // s + y // s) * s * s + twiddle(x % s, y % s)


def pvr_colour(pf, v):
    if pf == 0:
        return [((v >> 10) & 31) * 255 // 31, ((v >> 5) & 31) * 255 // 31, (v & 31) * 255 // 31, 255 if v & 0x8000 else 0]
    if pf == 1:
        return [((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31, 255]
    return [((v >> 8) & 15) * 17, ((v >> 4) & 15) * 17, (v & 15) * 17, ((v >> 12) & 15) * 17]


def pvrt(w, h, pf, df, rng, gbix=None):
    """a PVRT chunk (data formats 1 twiddled, 9 rectangle, 3 VQ) and its expected RGBA"""
    exp = bytearray(w * h * 4)
    if df in (1, 9):
        body = bytearray(w * h * 2)
        for y in range(h):
            for x in range(w):
                v = rng.below(65536)
                i = twiddled_index(x, y, w, h) if df == 1 else y * w + x
                body[2 * i:2 * i + 2] = struct.pack("<H", v)
                exp[4 * (y * w + x):4 * (y * w + x) + 4] = bytes(pvr_colour(pf, v))
    else:
        book = [[rng.below(65536) for _ in range(4)] for _ in range(256)]
        body = bytearray(b"".join(struct.pack("<4H", *e) for e in book))
        bw, bh = w // 2, h // 2
        idx = bytearray(bw * bh)
        for by in range(bh):
            for bx in range(bw):
                code = rng.below(256)
                idx[twiddled_index(bx, by, bw, bh)] = code
                for t in range(4):
                    px, py = 2 * bx + (t >> 1), 2 * by + (t & 1)
                    exp[4 * (py * w + px):4 * (py * w + px) + 4] = bytes(pvr_colour(pf, book[code][t]))
        body += idx
    data = struct.pack("<BBHHH", pf, df, 0, w, h) + bytes(body)
    while (len(data) + 8) % 32:
        data += b"\x00"
    out = b"PVRT" + struct.pack("<I", len(data)) + data
    if gbix is not None:
        out = b"GBIX" + struct.pack("<II", 8, gbix) + bytes(4) + out
    return out, bytes(exp)


def pvm(entries, names=None, gbixes=None):
    """a PVMH archive of PVRT chunks (each given without GBIX), flags 0x0F (names, formats, dims, gbix)"""
    n = len(entries)
    flags = 0x0F
    esize = 2 + 28 + 2 + 2 + 4
    table = bytearray()
    for i in range(n):
        nm = (names[i] if names else "tex%03d" % i).encode("ascii")[:28]
        table += struct.pack("<H", i) + nm + bytes(28 - len(nm)) + struct.pack("<HHI", 0, 0, gbixes[i] if gbixes else 0xFFFFFFFF)
    hsize = 4 + esize * n
    while (8 + hsize) % 16:
        hsize += 1
    body = struct.pack("<HH", flags, n) + bytes(table)
    body += bytes(hsize - len(body))
    out = b"PVMH" + struct.pack("<I", hsize) + body
    for e in entries:
        out += e
    return out


def prs_literal(data):
    """a PRS stream of literals and short copies (sa1_prs.c's bitstream: control bits fetched lazily, LSB first)"""
    out = bytearray()
    st = {"ctrl": -1, "bit": 8}

    def bit(b):
        if st["bit"] == 8:
            st["ctrl"] = len(out)
            out.append(0)
            st["bit"] = 0
        if b:
            out[st["ctrl"]] |= 1 << st["bit"]
        st["bit"] += 1

    i = 0
    while i < len(data):
        # a short copy of a run (distance 1, 2..5 bytes) when the byte repeats
        if i > 0 and i + 1 < len(data) and data[i] == data[i - 1] and data[i + 1] == data[i - 1]:
            run = 2
            while run < 5 and i + run < len(data) and data[i + run] == data[i - 1]:
                run += 1
            bit(0)
            bit(0)
            size = run - 2
            bit((size >> 1) & 1)
            bit(size & 1)
            out.append(256 - 1)
            i += run
            continue
        bit(1)
        out.append(data[i])
        i += 1
    bit(0)
    bit(1)
    out += b"\x00\x00"
    return bytes(out)


def pvmx(entries, order=(1, 2, 3), names=None):
    """entries: [(gbix or None, bytes, (w, h) or None)]; field order as given; data after the index"""
    idx = bytearray(b"PVMX\x01")
    fields = []
    for i, (g, data, dims) in enumerate(entries):
        f = bytearray()
        for t in order:
            if t == 1 and g is not None:
                f += b"\x01" + struct.pack("<I", g)
            elif t == 2:
                nm = names[i] if names else ("p%d.png" % i).encode()
                f += b"\x02" + nm + b"\x00"
            elif t == 3 and dims is not None:
                f += b"\x03" + struct.pack("<II", *dims)
        fields.append(bytes(f))
    head = len(idx) + sum(len(f) + 1 + 16 for f in fields) + 1
    off = head
    for f, (g, data, dims) in zip(fields, entries):
        idx += f + b"\x00" + struct.pack("<QQ", off, len(data))
        off += len(data)
    idx += b"\x00"
    assert len(idx) == head
    return bytes(idx) + b"".join(e[1] for e in entries)


def pvmx_index(b):
    """OFP's own reader of a PVMX index: [(gbix, offset, size)]"""
    if b[:5] != b"PVMX\x01":
        raise ValueError("not PVMX 1")
    p, out = 5, []
    while b[p] != 0:
        g = None
        while True:
            t = b[p]
            p += 1
            if t == 0:
                break
            if t == 1:
                g = struct.unpack("<I", b[p:p + 4])[0]
                p += 4
            elif t == 2:
                p = b.index(0, p) + 1
            elif t == 3:
                p += 8
            else:
                raise ValueError("field %d" % t)
        off, size = struct.unpack("<QQ", b[p:p + 16])
        p += 16
        out.append((g, off, size))
    return out


# ---------------------------------------------------------------------------------------------------------------------------------
# the pipeline and the checkerboard (sa1_picture.c's rules)
# ---------------------------------------------------------------------------------------------------------------------------------
def reduce_model(w, h, rgba, max_side):
    while w > max_side or h > max_side:
        nw, nh = (w + 1) // 2 if w > 1 else 1, (h + 1) // 2 if h > 1 else 1
        o = bytearray(nw * nh * 4)
        for y in range(nh):
            for x in range(nw):
                xs = [min(2 * x, w - 1), min(2 * x + 1, w - 1) if 2 * x + 1 < w else min(2 * x, w - 1)]
                ys = [min(2 * y, h - 1), min(2 * y + 1, h - 1) if 2 * y + 1 < h else min(2 * y, h - 1)]
                sa, sc, pc = 0, [0, 0, 0], [0, 0, 0]
                for yy in ys:
                    for xx in xs:
                        s = rgba[4 * (yy * w + xx):4 * (yy * w + xx) + 4]
                        sa += s[3]
                        for c in range(3):
                            sc[c] += s[c] * s[3]
                            pc[c] += s[c]
                d = [((sc[c] + sa // 2) // sa) if sa else ((pc[c] + 2) // 4) for c in range(3)] + [(sa + 2) // 4]
                o[4 * (y * nw + x):4 * (y * nw + x) + 4] = bytes(d)
        w, h, rgba = nw, nh, bytes(o)
    return w, h, rgba


def next_pow2(v):
    p = 1
    while p < v:
        p <<= 1
    return p


def pow2_model(w, h, rgba):
    W, H = next_pow2(w), next_pow2(h)
    if (W, H) == (w, h):
        return w, h, rgba

    def axis(x, src, dst):
        s = ((2 * x + 1) * src * 65536) // (2 * dst) - 32768
        s = max(0, min(s, (src - 1) << 16))
        i0 = s >> 16
        return i0, min(i0 + 1, src - 1), s & 0xFFFF

    o = bytearray(W * H * 4)
    for y in range(H):
        y0, y1, fy = axis(y, h, H)
        for x in range(W):
            x0, x1, fx = axis(x, w, W)
            for c in range(4):
                p = lambda xx, yy: rgba[4 * (yy * w + xx) + c]
                top = p(x0, y0) * (65536 - fx) + p(x1, y0) * fx
                bot = p(x0, y1) * (65536 - fx) + p(x1, y1) * fx
                o[4 * (y * W + x) + c] = (top * (65536 - fy) + bot * fy + 0x80000000) >> 32
    return W, H, bytes(o)


def checker():
    out = bytearray()
    for y in range(64):
        for x in range(64):
            m = ((x >> 3) + (y >> 3)) % 2 == 0
            out += bytes([255, 0, 255, 255] if m else [0, 0, 0, 255])
    return bytes(out)


# ---------------------------------------------------------------------------------------------------------------------------------
# the samples (T11) and the corpus
# ---------------------------------------------------------------------------------------------------------------------------------
def smp(seed, ch, depth):
    r = Rng(seed)
    cache = {}

    def f(x, y):
        k = (x, y)
        if k not in cache:
            cache[k] = tuple(r.below(1 << depth) for _ in range(ch))
        return cache[k]

    return f


def make_samples():
    s = []
    f = smp(11, 3, 8)
    b = png_file(8, 8, 2, 8, f, strategy=zlib.Z_FIXED, filters=(0, 1, 2, 3, 4))
    s.append(("PNG", "fixed", 0, b, png_expect(8, 8, 2, 8, f)))
    f = smp(12, 4, 8)
    b = png_file(8, 8, 6, 8, f, level=9, filters=(4, 3, 2, 1, 0))
    s.append(("PNG", "dynamic", 0, b, png_expect(8, 8, 6, 8, f)))
    pl = [(i * 17 % 256, i * 41 % 256, i * 73 % 256) for i in range(16)]
    tr = [i * 16 for i in range(10)]
    f = smp(13, 1, 4)
    b = png_file(8, 8, 3, 4, f, plte=pl, trns=tr, filters=(1,))
    s.append(("PNG", "palette", 0, b, png_expect(8, 8, 3, 4, f, pl, tr)))
    f = smp(14, 2, 8)
    b = png_file(9, 7, 4, 8, f, interlace=1, filters=(2, 4))
    s.append(("PNG", "adam7", 0, b, png_expect(9, 7, 4, 8, f)))
    f = smp(15, 4, 16)
    b = png_file(4, 4, 6, 16, f, filters=(3,))
    s.append(("PNG", "16-bit", 0, b, png_expect(4, 4, 6, 16, f)))
    q = {0: [1 + (i % 7) for i in range(64)], 1: [2 + (i % 5) for i in range(64)]}
    sp = JpegSpec(16, 16, [(1, 2, 2, 0), (2, 1, 1, 1), (3, 1, 1, 1)], q, Rng(16), density=0.15, mag=6)
    s.append(("JPEG", "baseline 4:2:0", 0, jpeg_sequential(sp), sp.expect()))
    sp = JpegSpec(16, 16, [(1, 1, 1, 0), (2, 1, 1, 1), (3, 1, 1, 1)], q, Rng(17), density=0.15, mag=6)
    s.append(("JPEG", "progressive", 0, jpeg_progressive(sp), sp.expect()))
    b, e = dds_dxt(8, 8, 1, Rng(18))
    s.append(("DDS", "DXT1", 0, b, e))
    b, e = dds_dxt(8, 8, 5, Rng(19))
    s.append(("DDS", "DXT5", 0, b, e))
    b, e = dds_masks(4, 4, 32, (0xFF0000, 0xFF00, 0xFF, 0xFF000000), 0x41, Rng(20))
    s.append(("DDS", "A8R8G8B8", 0, b, e))
    f1, f2 = smp(21, 4, 8), smp(22, 3, 8)
    p1, p2 = png_file(4, 4, 6, 8, f1), png_file(4, 4, 2, 8, f2)
    b = pvmx([(1000, p1, (4, 4)), (1001, p2, (4, 4))])
    s.append(("PVMX", "two PNG entries", 1, b, png_expect(4, 4, 6, 8, f1) + png_expect(4, 4, 2, 8, f2)))
    c1, e1 = pvrt(8, 8, 0, 1, Rng(23))
    c2, e2 = pvrt(8, 8, 1, 3, Rng(24))
    v = pvm([c1, c2])
    s.append(("PVM", "twiddled ARGB1555 and VQ", 2, v, e1 + e2))
    s.append(("PRS", "the PVM PRS-packed", 3, prs_literal(v), e1 + e2))
    s.append(("checkerboard", "64 x 64", 4, b"", checker()))
    return s


def c_bytes(name, b):
    lines = ["static const uint8_t %s[%d] = {" % (name, max(1, len(b)))]
    if not b:
        lines.append("    0")
    for i in range(0, len(b), 24):
        lines.append("    " + ", ".join("0x%02X" % x for x in b[i:i + 24]) + ",")
    lines.append("};")
    return "\n".join(lines)


def write_samples(path):
    s = make_samples()
    out = ["/* src/sa1_picture_samples.h - libsa1's own sample pictures for sa1_skin_pictures_selftest (T11). WRITTEN BY tests/make_pictures.py",
           " * --samples from numbers (no game byte, no mod byte): each sample's bytes and the CRC-32 of the RGBA that file's own models expect.",
           " * Do not edit by hand. */",
           "#ifndef SA1_PICTURE_SAMPLES_H", "#define SA1_PICTURE_SAMPLES_H", "",
           "#define SA1P_SAMPLE_SINGLE  0u   /* one picture */",
           "#define SA1P_SAMPLE_PVMX    1u   /* every entry of a PVMX, in order */",
           "#define SA1P_SAMPLE_PVM     2u   /* every entry of a PVM */",
           "#define SA1P_SAMPLE_PRS     3u   /* a PRS-packed PVM */",
           "#define SA1P_SAMPLE_CHECKER 4u   /* sa1p_checker's output */",
           "typedef struct sa1p_sample {", "    const char *family, *label;", "    uint32_t form;", "    const uint8_t *bytes;",
           "    uint32_t len, crc;", "} sa1p_sample;", ""]
    total = 0
    for i, (fam, label, form, b, e) in enumerate(s):
        out.append(c_bytes("k_sa1p_s%d" % i, b))
        total += len(b)
    out.append("")
    out.append("static const sa1p_sample k_sa1p_samples[%d] = {" % len(s))
    for i, (fam, label, form, b, e) in enumerate(s):
        out.append('    { "%s", "%s", %du, k_sa1p_s%d, %du, 0x%08Xu },' % (fam, label, form, i, len(b), zlib.crc32(e) & 0xFFFFFFFF))
    out.append("};")
    out.append("")
    out.append("#endif /* SA1_PICTURE_SAMPLES_H */")
    with open(path, "w", newline="\n") as f:
        f.write("\n".join(out) + "\n")
    print("wrote %s: %d samples, %d bytes" % (path, len(s), total))


def rgba_file(w, h, rgba):
    return struct.pack("<II", w, h) + rgba


def corpus(d):
    os.makedirs(d, exist_ok=True)
    cases = []

    def add(name, data, w=None, h=None, rgba=None, expect="ok", why="-", tol=0):
        with open(os.path.join(d, name + ".bin"), "wb") as f:
            f.write(data)
        if rgba is not None:
            with open(os.path.join(d, name + ".rgba"), "wb") as f:
                f.write(rgba_file(w, h, rgba))
        cases.append("%s %s %s %d" % (name, expect, why, tol))

    seed = 100
    # ---- PNG: every colour type and depth, both interlaces, the filters, the block kinds, split IDATs ----
    kinds = [(0, 1), (0, 2), (0, 4), (0, 8), (0, 16), (2, 8), (2, 16), (3, 1), (3, 2), (3, 4), (3, 8), (4, 8), (4, 16), (6, 8), (6, 16)]
    sizes = [(1, 1), (13, 7), (33, 17)]
    for (ct, dp) in kinds:
        for il in (0, 1):
            for (w, h) in sizes:
                seed += 1
                ch = CHANNELS[ct]
                f = smp(seed, ch, dp)
                pl = tr = None
                if ct == 3:
                    n = min(1 << dp, 256)
                    pl = [((i * 37) & 255, (i * 91) & 255, (i * 13) & 255) for i in range(n)]
                    tr = [(i * 29) & 255 for i in range(n // 2)] if seed % 2 else None
                elif ct in (0, 2) and seed % 3 == 0:
                    tr = f(0, 0)
                lvl, stg = [(0, 0), (1, 0), (9, 0), (6, zlib.Z_FIXED)][seed % 4]
                b = png_file(w, h, ct, dp, f, il, pl, tr, lvl, stg, filters=(seed % 5, (seed + 1) % 5, (seed + 3) % 5), idat_split=7 if seed % 2 else 0)
                add("png_t%d_d%d_i%d_%dx%d" % (ct, dp, il, w, h), b, w, h, png_expect(w, h, ct, dp, f, pl, tr))
    # ancillary chunks ignored, data after IEND ignored, no IEND accepted
    f = smp(7, 3, 8)
    b = png_file(5, 5, 2, 8, f, extra=[(b"gAMA", struct.pack(">I", 45455)), (b"iCCP", b"x\x00\x00" + zlib.compress(b"x")), (b"pHYs", bytes(9)),
                                     (b"zzZz", b"private")])
    add("png_ancillary", b + b"garbage after IEND", 5, 5, png_expect(5, 5, 2, 8, f))
    b2 = png_file(5, 5, 2, 8, f)
    add("png_no_iend", b2[:-12], 5, 5, png_expect(5, 5, 2, 8, f))
    # refusals
    good = png_file(6, 6, 2, 8, f)
    bad = bytearray(good)
    bad[-20] ^= 1
    add("png_bad_crc_idat", bytes(bad), expect="refuse", why="7")
    bad = bytearray(good)
    bad[20] ^= 0x40
    add("png_bad_crc_ihdr", bytes(bad), expect="refuse", why="7")
    add("png_unknown_critical", PNG_SIG + chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 2, 8, 2, 0, 0, 0)) + chunk(b"ZZZZ", b"") + good[33:],
        expect="refuse", why="6")
    for (ct, dp) in [(0, 3), (2, 4), (3, 16), (4, 4), (6, 1), (5, 8), (1, 8)]:
        add("png_ihdr_t%d_d%d" % (ct, dp), PNG_SIG + chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 2, dp, ct, 0, 0, 0)) + chunk(b"IEND", b""),
            expect="refuse", why="6")
    add("png_ihdr_interlace2", PNG_SIG + chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 2, 8, 2, 0, 0, 2)), expect="refuse", why="6")
    add("png_ihdr_zero", PNG_SIG + chunk(b"IHDR", struct.pack(">IIBBBBB", 0, 2, 8, 2, 0, 0, 0)), expect="refuse", why="15")
    pl = [(1, 2, 3), (4, 5, 6)]
    fp = lambda x, y: (3 if (x, y) == (1, 1) else 0,)
    add("png_palette_index_past", png_file(2, 2, 3, 2, fp, plte=pl), expect="refuse", why="6")
    add("png_palette_no_plte", png_file(2, 2, 3, 2, lambda x, y: (0,)), expect="refuse", why="6")
    raw = b"\x05" + bytes(6) + b"\x00" + bytes(6)
    add("png_filter5", png_file(2, 2, 2, 8, f, raw_override=raw), expect="refuse", why="6")
    add("png_short", png_file(2, 2, 2, 8, f, raw_override=raw[:-1]), expect="refuse", why="8")
    add("png_long", png_file(2, 2, 2, 8, f, raw_override=b"\x00" * 15), expect="refuse", why="8")
    z = zlib.compress(bytes(7 * 2))
    add("png_idat_split_by_chunk", PNG_SIG + chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 2, 8, 2, 0, 0, 0)) + chunk(b"IDAT", z[:5]) +
        chunk(b"tEXt", b"a\x00b") + chunk(b"IDAT", z[5:]) + chunk(b"IEND", b""), expect="refuse", why="6")
    add("png_trns_length", png_file(2, 2, 2, 8, f, extra=[(b"tRNS", b"\x00\x01")]), expect="refuse", why="6")
    add("png_no_idat", PNG_SIG + chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 2, 8, 2, 0, 0, 0)) + chunk(b"IEND", b""), expect="refuse", why="6")
    # crafted deflate streams
    need = 2 * (1 + 6)
    payload = bytes(need)

    def png_z(zdata):
        return PNG_SIG + chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 2, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zdata) + chunk(b"IEND", b"")

    db = DeflateBits()
    db.bits(1, 1)
    db.bits(1, 2)
    c, L = fixed_code(0)
    db.huff(c, L)
    c, L = fixed_code(258)      # length 4
    db.huff(c, L)
    db.huff(0, 5)               # distance code 0 = 1
    for _ in range(need - 5):
        c, L = fixed_code(0)
        db.huff(c, L)
    c, L = fixed_code(256)
    db.huff(c, L)
    add("inflate_fixed_ok", png_z(zwrap(db.done(), payload)), 2, 2, bytes([0, 0, 0, 255] * 4))
    db = DeflateBits()
    db.bits(1, 1)
    db.bits(1, 2)
    c, L = fixed_code(258)
    db.huff(c, L)
    db.huff(3, 5)                # distance 4 with nothing before
    add("inflate_far_distance", png_z(zwrap(db.done(), payload)), expect="refuse", why="8")
    db = DeflateBits()
    db.bits(1, 1)
    db.bits(1, 2)
    c, L = fixed_code(0)
    db.huff(c, L)
    c, L = fixed_code(286)
    db.huff(c, L)
    add("inflate_len286", png_z(zwrap(db.done(), payload)), expect="refuse", why="8")
    db = DeflateBits()
    db.bits(1, 1)
    db.bits(1, 2)
    c, L = fixed_code(0)
    db.huff(c, L)
    c, L = fixed_code(257)
    db.huff(c, L)
    db.huff(30, 5)
    add("inflate_dist30", png_z(zwrap(db.done(), payload)), expect="refuse", why="8")
    db = DeflateBits()
    db.bits(1, 1)
    db.bits(3, 2)
    add("inflate_type3", png_z(zwrap(db.done(), payload)), expect="refuse", why="8")
    zbad = bytearray(zlib.compress(payload))
    zbad[-1] ^= 1
    add("inflate_adler", png_z(bytes(zbad)), expect="refuse", why="8")
    add("inflate_header", png_z(b"\x78\x02" + zlib.compress(payload)[2:]), expect="refuse", why="8")
    add("inflate_dict", png_z(b"\x78\xBB" + zlib.compress(payload)[2:]), expect="refuse", why="8")
    # dynamic headers: over-subscribed, incomplete, a repeat with nothing before, no end-of-block code, HLIT 287

    def dyn(hlit, hdist, clens, ops):
        db_ = DeflateBits()
        db_.bits(1, 1)
        db_.bits(2, 2)
        db_.bits(hlit - 257, 5)
        db_.bits(hdist - 1, 5)
        db_.bits(len(clens) - 4, 4)
        for v_ in clens:
            db_.bits(v_, 3)
        for (k_, v_, n_) in ops:
            if k_ == "h":
                db_.huff(v_, n_)
            else:
                db_.bits(v_, n_)
        return png_z(zwrap(db_.done(), payload))

    add("inflate_clen_over", dyn(257, 1, [1, 1, 1, 0], []), expect="refuse", why="8")
    add("inflate_clen_incomplete", dyn(257, 1, [0, 0, 0, 1], []), expect="refuse", why="8")
    # code-length code: symbols 16, 17, 18, 0 all of length 2: canonical codes by symbol value: 0 = 00, 16 = 01, 17 = 10, 18 = 11
    add("inflate_repeat_first", dyn(257, 1, [2, 2, 2, 2], [("h", 1, 2), ("b", 0, 2)]), expect="refuse", why="8")
    # all 258 lengths zero by two 18s (138 + 120 zeros): no end-of-block code
    add("inflate_no_eob", dyn(257, 1, [2, 2, 2, 2], [("h", 3, 2), ("b", 127, 7), ("h", 3, 2), ("b", 109, 7)]), expect="refuse", why="8")
    add("inflate_hlit287", dyn(287, 1, [2, 2, 2, 2], []), expect="refuse", why="8")
    # many empty stored blocks: past 16 + need / 1024
    db = DeflateBits()
    for _ in range(40):
        db.bits(0, 1)
        db.bits(0, 2)
        db.align()
        db.out += b"\x00\x00\xff\xff"
    db.bits(1, 1)
    db.bits(0, 2)
    db.align()
    db.out += struct.pack("<HH", need, need ^ 0xFFFF) + payload
    add("inflate_many_blocks", png_z(zwrap(bytes(db.out), payload)), expect="refuse", why="8")
    db = DeflateBits()
    for _ in range(10):
        db.bits(0, 1)
        db.bits(0, 2)
        db.align()
        db.out += b"\x00\x00\xff\xff"
    db.bits(1, 1)
    db.bits(0, 2)
    db.align()
    db.out += struct.pack("<HH", need, need ^ 0xFFFF) + payload
    add("inflate_some_empty_blocks", png_z(zwrap(bytes(db.out), payload)), 2, 2, bytes([0, 0, 0, 255] * 4))
    add("inflate_stored_nlen", png_z(zwrap(b"\x01" + struct.pack("<HH", need, need) + payload, payload)), expect="refuse", why="8")
    # ---- JPEG ----
    q8 = {0: [1 + (i * 3 % 9) for i in range(64)], 1: [2 + (i % 6) for i in range(64)]}
    for name, comps, w, h in [("444", [(1, 1, 1, 0), (2, 1, 1, 1), (3, 1, 1, 1)], 24, 16), ("422", [(1, 2, 1, 0), (2, 1, 1, 1), (3, 1, 1, 1)], 33, 17),
                              ("420", [(1, 2, 2, 0), (2, 1, 1, 1), (3, 1, 1, 1)], 31, 18), ("grey", [(1, 1, 1, 0)], 17, 9),
                              ("411", [(1, 4, 1, 0), (2, 1, 1, 1), (3, 1, 1, 1)], 40, 8)]:
        seed += 1
        sp = JpegSpec(w, h, comps, q8, Rng(seed))
        add("jpeg_base_%s" % name, jpeg_sequential(sp), w, h, sp.expect())
        add("jpeg_restart_%s" % name, jpeg_sequential(sp, restart=2), w, h, sp.expect())
        add("jpeg_prog_%s" % name, jpeg_progressive(sp), w, h, sp.expect())
        add("jpeg_prog_restart_%s" % name, jpeg_progressive(sp, restart=3), w, h, sp.expect())
    seed += 1
    sp = JpegSpec(20, 12, [(1, 1, 1, 0), (2, 1, 1, 1), (3, 1, 1, 1)], q8, Rng(seed))
    add("jpeg_adobe_rgb", jpeg_sequential(sp, adobe=0), 20, 12, sp.expect(adobe_rgb=True))
    add("jpeg_adobe_ycc", jpeg_sequential(sp, adobe=1), 20, 12, sp.expect())
    add("jpeg_sof1_q16", jpeg_sequential(sp, sof=0xC1, qt16=True), 20, 12, sp.expect())
    add("jpeg_separate_scans", jpeg_sequential(sp, separate_scans=True), 20, 12, sp.expect())
    qbig = {0: [40 + (i % 30) for i in range(64)], 1: [60] * 64}
    seed += 1
    sp = JpegSpec(16, 16, [(1, 1, 1, 0), (2, 1, 1, 1), (3, 1, 1, 1)], qbig, Rng(seed), density=0.4, mag=40)
    add("jpeg_clamps", jpeg_sequential(sp), 16, 16, sp.expect(check_float=False))
    seed += 1
    sp = JpegSpec(16, 8, [(1, 1, 1, 0)], q8, Rng(seed), dc_only=True)
    jb = jpeg_sequential(sp)
    add("jpeg_dc_only", jb, 16, 8, sp.expect())
    sof_at = jb.index(b"\xFF\xC0")
    for m, why in [(0xC3, "10"), (0xC9, "10"), (0xC5, "10"), (0xCA, "10")]:
        add("jpeg_sof%02x" % m, jb[:sof_at] + bytes([0xFF, m]) + jb[sof_at + 2:], expect="refuse", why=why)
    add("jpeg_12bit", jb[:sof_at + 4] + b"\x0c" + jb[sof_at + 5:], expect="refuse", why="10")
    add("jpeg_dnl", jb[:sof_at + 5] + b"\x00\x00" + jb[sof_at + 7:], expect="refuse", why="10")
    four = seg(0xC0, bytes([8]) + struct.pack(">HH", 8, 8) + bytes([4, 1, 0x11, 0, 2, 0x11, 0, 3, 0x11, 0, 4, 0x11, 0]))
    add("jpeg_cmyk", b"\xFF\xD8" + four + b"\xFF\xD9", expect="refuse", why="10")
    two = seg(0xC0, bytes([8]) + struct.pack(">HH", 8, 8) + bytes([2, 1, 0x11, 0, 2, 0x11, 0]))
    add("jpeg_two_components", b"\xFF\xD8" + two + b"\xFF\xD9", expect="refuse", why="10")
    sos_at = jb.index(b"\xFF\xDA")
    add("jpeg_scan_first", b"\xFF\xD8" + jb[sos_at:], expect="refuse", why="9")
    add("jpeg_two_frames", jb[:sos_at] + jb[sof_at:sof_at + 2 + struct.unpack(">H", jb[sof_at + 2:sof_at + 4])[0]] + jb[sos_at:], expect="refuse",
        why="9")
    dht_at = jb.index(b"\xFF\xC4")
    over = seg(0xC4, bytes([0x00]) + bytes([3] + [0] * 15) + bytes([0, 1, 2]))
    add("jpeg_huff_over", jb[:dht_at] + over + jb[dht_at:], expect="refuse", why="9")
    over255 = seg(0xC4, bytes([0x00]) + bytes([255] + [0] * 15) + bytes(range(255)))
    add("jpeg_huff_over255", jb[:dht_at] + over255 + jb[dht_at:], expect="refuse", why="9")
    over9 = seg(0xC4, bytes([0x10]) + bytes([0] * 6 + [200] + [0] * 9) + bytes(200))      # 200 codes of 7 bits: 128 fit
    add("jpeg_huff_over_len9", jb[:dht_at] + over9 + jb[dht_at:], expect="refuse", why="9")
    add("jpeg_undefined_table", jb[:sos_at + 6] + b"\x33" + jb[sos_at + 7:], expect="refuse", why="9")
    # corrupt entropy data: a code that is in no table (all-ones bytes, stuffed)
    end = jb.rindex(b"\xFF\xD9")
    body_at = sos_at + 2 + struct.unpack(">H", jb[sos_at + 2:sos_at + 4])[0]
    add("jpeg_bad_code", jb[:body_at] + b"\xFF\x00" * 8 + jb[end:], expect="refuse", why="9")
    # 64 scans read, 65 refused: a DC first scan and 63 DC refinements (Ah 1, Al 0) whose bits are all 0 (nothing changes)
    sp1 = JpegSpec(8, 8, [(1, 1, 1, 0)], q8, Rng(5), dc_only=True)
    one = jpeg_sequential(sp1)
    hdr_end = one.index(b"\xFF\xC4")
    head = one[:hdr_end].replace(b"\xFF\xC0", b"\xFF\xC2", 1)
    dc = sp1.blocks[0][2][0][0]
    nn = category(dc)
    bits_, vals_, tab_ = huff_lengths({nn: 1})
    jw = JBits()
    code_, L_ = tab_[nn]
    jw.put(code_, L_)
    jw.put(vbits(dc, nn), nn)
    first = seg(0xC4, dht(0, 0, bits_, vals_)) + seg(0xDA, bytes([1, 1, 0x00, 0, 0, 0x00])) + jw.flush()
    jr = JBits()
    jr.put(0, 1)
    refine = seg(0xDA, bytes([1, 1, 0x00, 0, 0, 0x10])) + jr.flush()
    add("jpeg_64_scans", head + first + refine * 63 + b"\xFF\xD9", 8, 8, sp1.expect())
    add("jpeg_65_scans", head + first + refine * 64 + b"\xFF\xD9", expect="refuse", why="9")    # ---- DDS ----
    for k in (1, 3, 5):
        for (w, h) in [(8, 8), (6, 5), (1, 1)]:
            seed += 1
            b, e = dds_dxt(w, h, k, Rng(seed))
            add("dds_dxt%d_%dx%d" % (k, w, h), b, w, h, e)
    seed += 1
    b, e = dds_dxt(8, 4, 3, Rng(seed), fourcc=b"DXT2")
    add("dds_dxt2", b, 8, 4, e)
    seed += 1
    b, e = dds_dxt(8, 4, 5, Rng(seed), fourcc=b"DXT4")
    add("dds_dxt4", b, 8, 4, e)
    for name, bits, masks, fl in [("a8r8g8b8", 32, (0xFF0000, 0xFF00, 0xFF, 0xFF000000), 0x41), ("x8r8g8b8", 32, (0xFF0000, 0xFF00, 0xFF, 0), 0x40),
                                  ("a8b8g8r8", 32, (0xFF, 0xFF00, 0xFF0000, 0xFF000000), 0x41), ("r8g8b8", 24, (0xFF0000, 0xFF00, 0xFF, 0), 0x40),
                                  ("r5g6b5", 16, (0xF800, 0x7E0, 0x1F, 0), 0x40), ("a1r5g5b5", 16, (0x7C00, 0x3E0, 0x1F, 0x8000), 0x41),
                                  ("x1r5g5b5", 16, (0x7C00, 0x3E0, 0x1F, 0), 0x40), ("a4r4g4b4", 16, (0xF00, 0xF0, 0xF, 0xF000), 0x41),
                                  ("l8", 8, (0xFF, 0, 0, 0), 0x20000), ("a8l8", 16, (0xFF, 0, 0, 0xFF00), 0x20001), ("a8", 8, (0, 0, 0, 0xFF), 0x2),
                                  ("a2r10g10b10", 32, (0x3FF00000, 0xFFC00, 0x3FF, 0xC0000000), 0x41)]:
        seed += 1
        b, e = dds_masks(5, 3, bits, masks, fl, Rng(seed))
        add("dds_%s" % name, b, 5, 3, e)
    add("dds_dx10", dds_header(4, 4, 0x4, struct.unpack("<I", b"DX10")[0]) + bytes(20 + 16), expect="refuse", why="12")
    add("dds_cube", dds_header(4, 4, 0x4, struct.unpack("<I", b"DXT1")[0], caps2=0xFE00) + bytes(8 * 6), expect="refuse", why="12")
    add("dds_volume", dds_header(4, 4, 0x4, struct.unpack("<I", b"DXT1")[0], caps2=0x200000, extra_flags=0x800000, depth=2) + bytes(16),
        expect="refuse", why="12")
    add("dds_fourcc_other", dds_header(4, 4, 0x4, 0x71) + bytes(64), expect="refuse", why="12")
    add("dds_yuv", dds_header(4, 4, 0x200, 0, 16) + bytes(32), expect="refuse", why="12")
    add("dds_short", dds_header(8, 8, 0x4, struct.unpack("<I", b"DXT1")[0]) + bytes(31), expect="refuse", why="11")
    add("dds_overlap", dds_header(2, 2, 0x41, 0, 32, (0xFF00, 0xFF00, 0xFF, 0)) + bytes(16), expect="refuse", why="12")
    add("dds_gap_mask", dds_header(2, 2, 0x40, 0, 32, (0xF0F0, 0, 0, 0)) + bytes(16), expect="refuse", why="12")
    bad = bytearray(dds_header(2, 2, 0x40, 0, 32, (0xFF, 0, 0, 0)) + bytes(16))
    bad[4] = 100
    add("dds_header_size", bytes(bad), expect="refuse", why="11")
    # ---- PVR singles ----
    seed += 1
    c, e = pvrt(16, 8, 0, 1, Rng(seed), gbix=12345)
    add("pvr_twiddled_1555_gbix", c, 16, 8, e)
    seed += 1
    c, e = pvrt(12, 6, 1, 9, Rng(seed))
    add("pvr_rect_565", c, 12, 6, e)
    seed += 1
    c, e = pvrt(16, 16, 2, 3, Rng(seed))
    add("pvr_vq_4444", c, 16, 16, e)
    c, e = pvrt(8, 8, 0, 1, Rng(1))
    bad = bytearray(c)
    bad[8] = 6
    add("pvr_palettised", bytes(bad), expect="refuse", why="14")
    add("pvr_short", c[:40], expect="refuse", why="13")
    bad = bytearray(c)
    bad[12:14] = struct.pack("<H", 1025)
    add("pvr_1025", bytes(bad), expect="refuse", why="13")
    # ---- unknown and other kinds ----
    add("unknown_bytes", b"hello, this is text and not a picture", expect="refuse", why="4")
    add("bmp", b"BM" + bytes(60), expect="refuse", why="5")
    add("gif", b"GIF89a" + bytes(60), expect="refuse", why="5")
    # ---- the pipeline (P6): reduce and pow2 against this file's models ----
    for (w, h, mx) in [(8, 8, 4), (9, 5, 4), (300, 7, 128), (5, 3, 1024), (3, 3, 2), (17, 1, 4)]:
        rr = Rng(w * 31 + h)
        src = bytes(rr.below(256) for _ in range(w * h * 4))
        add("pipe_src_%dx%d_%d" % (w, h, mx), src, w, h, None, expect="pipe", why=str(mx))
        rw, rh, rd = reduce_model(w, h, src, mx)
        pw, ph, pd = pow2_model(rw, rh, rd)
        with open(os.path.join(d, "pipe_src_%dx%d_%d.rgba" % (w, h, mx)), "wb") as f:
            f.write(rgba_file(pw, ph, pd))
        with open(os.path.join(d, "pipe_src_%dx%d_%d.dim" % (w, h, mx)), "w") as f:
            f.write("%d %d\n" % (w, h))
    with open(os.path.join(d, "checker.rgba"), "wb") as f:
        f.write(rgba_file(64, 64, checker()))
    # ---- PVMX and PVM ----
    f1, f2, f3 = smp(301, 4, 8), smp(302, 3, 8), smp(303, 1, 8)
    e1, e2, e3 = png_expect(4, 4, 6, 8, f1), png_expect(8, 2, 2, 8, f2), png_expect(3, 3, 0, 8, f3)
    ents = [(1000, png_file(4, 4, 6, 8, f1), (4, 4)), (None, png_file(8, 2, 2, 8, f2), (8, 2)), (77, png_file(3, 3, 0, 8, f3), None)]
    for order in [(1, 2, 3), (3, 2, 1), (2, 3, 1), (1, 3, 2)]:
        add("pvmx_order_%d%d%d" % order, pvmx(ents, order), 0, 0, None, expect="archive", why="-")
        with open(os.path.join(d, "pvmx_order_%d%d%d.rgba" % order), "wb") as f:
            f.write(e1 + e2 + e3)
    add("pvmx_names", pvmx(ents, (2,), names=[b"", b"n" * 255, b"x"]), 0, 0, None, expect="archive", why="-")
    with open(os.path.join(d, "pvmx_names.rgba"), "wb") as f:
        f.write(e1 + e2 + e3)
    add("pvmx_name256", pvmx(ents[:1], (2,), names=[b"n" * 256]), expect="refuse_archive", why="17")
    add("pvmx_version2", b"PVMX\x02" + pvmx(ents)[5:], expect="refuse_archive", why="17")
    bad = bytearray(pvmx(ents))
    bad[5] = 4
    add("pvmx_field4", bytes(bad), expect="refuse_archive", why="17")
    add("pvmx_repeat", b"PVMX\x01\x01" + struct.pack("<I", 1) + b"\x01" + struct.pack("<I", 2) + b"\x00" + struct.pack("<QQ", 0, 0) + b"\x00",
        expect="refuse_archive", why="17")
    add("pvmx_past", b"PVMX\x01\x01" + struct.pack("<I", 1) + b"\x00" + struct.pack("<QQ", 40, 100) + b"\x00", expect="refuse_archive", why="17")
    add("pvmx_cut", b"PVMX\x01\x01" + struct.pack("<I", 1) + b"\x00" + struct.pack("<Q", 40), expect="refuse_archive", why="17")
    c1, x1 = pvrt(8, 8, 0, 1, Rng(401))
    c2, x2 = pvrt(16, 8, 2, 9, Rng(402))
    c3, x3 = pvrt(8, 8, 1, 3, Rng(403))
    v = pvm([c1, c2, c3], gbixes=[5, 6, 7])
    add("pvm_three", v, 0, 0, None, expect="archive", why="-")
    with open(os.path.join(d, "pvm_three.rgba"), "wb") as f:
        f.write(x1 + x2 + x3)
    add("prs_pvm_three", prs_literal(v), 0, 0, None, expect="archive", why="-")
    with open(os.path.join(d, "prs_pvm_three.rgba"), "wb") as f:
        f.write(x1 + x2 + x3)
    with open(os.path.join(d, "cases.txt"), "w", newline="\n") as f:
        f.write("\n".join(cases) + "\n")
    print("wrote %d cases into %s" % (len(cases), d))


def compare():
    """OFP's independent side: lines "E <path> <entry|-> <sha256>" on stdin -> counts only"""
    equal, different, skipped = compare_lines(sys.stdin)
    print("independent decode: %d equal, %d different, %d not decoded here (not PNG)" % (equal, different, skipped))
    return 1 if different else 0


def compare_lines(lines):
    """the counts (equal, different, not decoded here) of tab-separated lines "E <path> <entry|-> <sha256 of u32 w, u32 h, RGBA>": each entry
    decoded here (PNG by zlib; a PVMX entry by this file's own index reader), compared in memory, nothing written"""
    equal = different = skipped = 0
    packs = {}
    for line in lines:
        parts = line.rstrip("\n").split("\t")
        if len(parts) != 4 or parts[0] != "E":
            continue
        _, path, entry, digest = parts
        try:
            with open(path, "rb") as f:
                data = f.read()
            if entry != "-":
                if path not in packs:
                    packs[path] = pvmx_index(data)
                g, off, size = packs[path][int(entry)]
                data = data[off:off + size]
            rgba, w, h = png_decode(data)
            mine = hashlib.sha256(struct.pack("<II", w, h) + rgba).hexdigest()
        except Exception:
            skipped += 1
            continue
        if mine == digest:
            equal += 1
        else:
            different += 1
    return equal, different, skipped


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--samples")
    ap.add_argument("--corpus")
    ap.add_argument("--compare", action="store_true")
    a = ap.parse_args()
    if a.samples:
        write_samples(a.samples)
    if a.corpus:
        corpus(a.corpus)
    if a.compare:
        sys.exit(compare())


if __name__ == "__main__":
    main()
