#!/usr/bin/env python3
"""gen_emote_lines.py - the catalogue of the cutscenes' lines (G-SA1 1.0.0-beta2, lane b2-ev2-lib; sadc
docs/research/emotes_ev.md 16.3 and 16.6 with its reviews RX.6 and RY.7; include/libsa1.h "cutscene lines").

Reads the developer's own SADC: the event overlays' generated asm (asm/overlays/evxxxx/text/*.src) and their images
(baserom/overlays/EVxxxx.BIN, the disc's EVxxxx.PRS unpacked), and imports tools/gen_emote_events.py (read only) for the
catalogue's entries and their cutscenes, so the rows here are that catalogue's by construction. Writes
src/sa1_emote_lines_table.c: NUMBERS AND SHA-1 ONLY. No byte or line of the game's text is written, printed or kept by this
tool: per cutscene with lines (every one of the disc, 177; the catalogue's among them) its file's size and SHA-1 and its
image's size (overlays.json's, the numbers src/sa1_emote_events.c holds for the catalogue's), its line table's address, its
line count, the bytes its four languages take in UTF-8 and the SHA-1 of them; per EVENT entry the line said beside it in
each cutscene that plays it and how it was found.

THE LINES (MEASURED by the research, emotes_ev.md 16.3.1): every cutscene with lines holds one table of five pointers
(Japanese, English, French, Spanish, German), each to that language's array of line pointers; the code shows line k as
table[*B_8C754BFC][k] through the message calls 8C049B00 (R4 the line), 8C049B80 (R4 frames, R5 the line), 8C049BB2 /
8C049C40 (formatted: the string on the stack; R4 frames for the second). A cutscene's line count is its code's highest line
number + 1. The text (16.3.4): the first byte is the message window's layout byte 0x07 or 0x09; 0x0A breaks a row. Here and
in src/sa1_emote_lines.c (the same rules, byte for byte; the load checks the SHA-1 this tool writes): 0x07 and 0x09 are
dropped wherever they are, 0x0A becomes "\\n", printable ASCII stays; English: a byte 0x80-0xFF leads a two-byte code (the
game's font rows for English), of which 0x8163 is U+2026, 0x8149 "!" and 0x8148 "?" (Shift-JIS, a public standard); French,
Spanish, German: Windows-1252 (a public standard) for 0x80-0xFF; every other byte is dropped and counted. The SHA-1 of a
cutscene: its English lines, then French, Spanish, German, each line in UTF-8 followed by one 0 byte.

THE LINE BESIDE AN ANIMATION (16.3.3): in each function of the cutscene's code that queues the animation (8C04A120 with its
NJS_ACTION, or 8C04A142 with its motion) and for each such call: (1) "said as it starts" (SA1_LINE_AS_STARTS): the last line
shown before the call in that function with no close (8C049CA8, 8C049CD4) between; (2) "said next" (SA1_LINE_NEXT): else the
first line shown after it in that function; (3) "said before it" (SA1_LINE_BEFORE): else the line before it, closed since;
of all such calls the best by that order (the first in the code on a tie); (4) "the cutscene's first line" (SA1_LINE_FIRST):
line 0, when no such call finds one and the cutscene has lines; (5) none (SA1_LINE_NONE, line -1): the cutscene has no lines.
An entry's binding in a cutscene is the lowest NJS_ACTION there with its keys (the catalogue's own rule for the home).

THE REGISTER TRACKER (a rewrite for this tool of the research's evidence script plan100b/plan-anim-b/tools/ev_lines.py,
which is not shipped): each function is read in program order; a register holds a known value (a pool literal: a symbol or a
number; an immediate), the game's language (loaded through _B_8C754BFC), the language times 4, the address of a language's
pointer in a table, a language's line array (plus a byte offset) or one line (table, k); every other write makes it unknown;
a call (JSR / BSR) forgets R0-R7 after it, its delay slot runs before it; MOV.L Rm,@-R15 pushes, ADD #n,R15 / MOV.L @R15+
pop, for the formatted calls' string.

    py -3.12 tools/gen_emote_lines.py [--sadc DIR] [--out FILE] [--check] [--stats]

--check regenerates in memory and exits 1 when the file differs, when src/sa1_emote_events.c is not what
gen_emote_events.py makes now (run that first), or when src/sa1_emote_lines.c's Windows-1252 table is not the standard's.
--stats prints the counts of 16.3.3 (per kind and in all) and the layout bytes' places: numbers only.
"""
import argparse
import codecs
import collections
import hashlib
import json
import os
import re
import struct
import sys

LIB = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(LIB, "tools"))
import gen_emote_events as GE      # noqa: E402  (read only: build(), scan(), its constants)

DEFAULT_SADC = GE.DEFAULT_SADC
DEFAULT_OUT = os.path.join(LIB, "src", "sa1_emote_lines_table.c")
EVENTS_C = os.path.join(LIB, "src", "sa1_emote_events.c")
LINES_C = os.path.join(LIB, "src", "sa1_emote_lines.c")
EV_LOAD = GE.EV_LOAD
LANGS = (1, 2, 3, 4)                # SA1_LINES_ENGLISH .. _GERMAN (0 Japanese is not read)
LINE_CAP = 160                      # a line with its end byte (MEASURED longest 79: emotes_ev.md 16.3.5)
MAX_LINES = 64                      # per cutscene (MEASURED at most 29)
MAX_CUTS = 256                      # SA1EL_MAX_CUTS in src/sa1_emote_lines.c
LANG_SYM = 0x8C754BFC
MSG_LINE = {0x8C049B00: "r4", 0x8C049B80: "r5", 0x8C049BB2: "s0", 0x8C049C40: "s0"}
CLOSES = {0x8C049CA8, 0x8C049CD4}
SET_ACTION, SET_MOTION = 0x8C04A120, 0x8C04A142
SJIS = {0x8163: "\u2026", 0x8149: "!", 0x8148: "?"}     # the ellipsis, a full-width "!", a full-width "?"
NONE, AS_STARTS, NEXT, BEFORE, FIRST = 0, 1, 2, 3, 4      # SA1_LINE_*
HOW_WORD = {NONE: "none", AS_STARTS: "as it starts", NEXT: "next", BEFORE: "before it", FIRST: "first line"}

REG = re.compile(r"^R(1[0-5]|[0-9])$")
SYM_ADDR = re.compile(r"([0-9A-F]{8})$")


# ---- the asm --------------------------------------------------------------------------------------------------------
def sym_addr(name):
    m = SYM_ADDR.search(name)
    return int(m.group(1), 16) if m else None


def number(t):
    t = t.strip()
    neg = t.startswith("-")
    t = t.lstrip("-")
    v = int(t[2:], 16) if t.startswith("H'") else int(t, 0)
    return -v if neg else v


def operands(s):
    out, depth, cur = [], 0, ""
    for ch in s:
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
        if ch == "," and depth == 0:
            out.append(cur)
            cur = ""
        else:
            cur += ch
    if cur:
        out.append(cur)
    return out


def read_src(path):
    """(pool, program): pool label -> ('sym', name) / ('num', value); program: ('fn', name) and ('op', mnemonic, [operands])"""
    lines = open(path, encoding="latin-1").read().splitlines()
    pool, prog, pending = {}, [], []
    for raw in lines:
        body = raw.split(";", 1)[0].strip()
        if not body:
            continue
        if body.endswith(":") and " " not in body:
            name = body[:-1]
            if name.startswith("_"):
                prog.append(("fn", name))
                pending = []
            else:
                pending.append(name)
            continue
        if body.startswith("."):
            m = re.match(r"^\.DATA\.([LW])\s+(\S+)$", body)
            if m and pending:
                v = m.group(2)
                if v.startswith("H'") or re.match(r"^-?[0-9]", v):
                    n = number(v)
                    if m.group(1) == "W":
                        n &= 0xFFFF
                        n = n - 0x10000 if n >= 0x8000 else n
                    val = ("num", n)
                else:
                    val = ("sym", v)
                for lab in pending:
                    pool[lab] = val
            pending = []
            continue
        pending = []
        parts = body.split(None, 1)
        prog.append(("op", parts[0].upper(), operands(parts[1].replace(" ", "")) if len(parts) > 1 else []))
    return pool, prog


class Tracker:
    """one overlay's calls in program order: (function, kind, value); kind 'msg' (table, k) or None, 'close', 'act', 'mot'"""

    def __init__(self):
        self.calls = []

    def run(self, pool, prog):
        R, stack, fn = {}, [], None
        i = 0
        while i < len(prog):
            item = prog[i]
            if item[0] == "fn":
                R, stack, fn = {}, [], item[1]
                i += 1
                continue
            op, args = item[1], item[2]
            if op in ("JSR", "BSR", "JMP", "BRA", "BSRF", "BRAF"):
                if op in ("JSR", "JMP"):
                    m = re.match(r"^@R(1[0-5]|[0-9])$", args[0]) if args else None
                    v = R.get(int(m.group(1))) if m else None
                    target = sym_addr(v[1]) if v and v[0] == "sym" else None
                elif op in ("BSR", "BRA"):
                    target = sym_addr(args[0]) if args and args[0].startswith("_") else None
                else:
                    target = None
                if i + 1 < len(prog) and prog[i + 1][0] == "op":      # the delay slot runs first
                    self.step(R, stack, pool, prog[i + 1][1], prog[i + 1][2])
                    i += 1
                if op in ("JSR", "BSR", "JMP") and target is not None:
                    self.call(fn, target, R, stack)
                if op in ("JSR", "BSR", "BSRF"):
                    for r in range(8):
                        R.pop(r, None)
                i += 1
                continue
            self.step(R, stack, pool, op, args)
            i += 1

    def call(self, fn, target, R, stack):
        if target in MSG_LINE:
            spec = MSG_LINE[target]
            v = R.get(4) if spec == "r4" else R.get(5) if spec == "r5" else (stack[-1] if stack else None)
            self.calls.append((fn, "msg", (v[1], v[2]) if v and v[0] == "line" else None))
        elif target in CLOSES:
            self.calls.append((fn, "close", None))
        elif target == SET_ACTION:
            v = R.get(5)
            self.calls.append((fn, "act", sym_addr(v[1]) if v and v[0] == "sym" else None))
        elif target == SET_MOTION:
            v = R.get(6)
            self.calls.append((fn, "mot", sym_addr(v[1]) if v and v[0] == "sym" else None))

    @staticmethod
    def step(R, stack, pool, op, a):
        def reg(t):
            m = REG.match(t)
            return int(m.group(1)) if m else None

        n = len(a)
        dst = reg(a[-1]) if n else None
        if op in ("MOV.L", "MOV.W") and n == 2 and a[0] in pool and dst is not None:
            v = pool[a[0]]
            R[dst] = v if op == "MOV.L" else (("num", v[1]) if v[0] == "num" else None)
            return
        if op == "MOV" and n == 2 and a[0].startswith("#") and dst is not None:
            R[dst] = ("num", number(a[0][1:]))
            return
        if op == "MOV" and n == 2 and reg(a[0]) is not None and dst is not None:
            R[dst] = R.get(reg(a[0]))
            return
        if op == "MOV.L" and n == 2 and a[1] == "@-R15" and reg(a[0]) is not None:
            stack.append(R.get(reg(a[0])))
            return
        if op == "MOV.L" and n == 2 and a[0] == "@R15+" and dst is not None:
            if stack:
                stack.pop()
            R[dst] = None
            return
        if op == "ADD" and n == 2 and a[1] == "R15" and a[0].startswith("#"):
            for _ in range(max(number(a[0][1:]) // 4, 0)):
                if stack:
                    stack.pop()
            return
        if op == "MOV.L" and n == 2 and dst is not None:
            m = re.match(r"^@R(1[0-5]|[0-9])$", a[0])
            if m:
                v = R.get(int(m.group(1)))
                if v and v[0] == "sym" and sym_addr(v[1]) == LANG_SYM:
                    R[dst] = ("lang",)
                elif v and v[0] == "lptr":
                    R[dst] = ("larr", v[1], 0)
                elif v and v[0] == "larr" and v[2] % 4 == 0:
                    R[dst] = ("line", v[1], v[2] // 4)
                else:
                    R[dst] = None
                return
            m = re.match(r"^@\((\d+),R(1[0-5]|[0-9])\)$", a[0])
            if m:
                v = R.get(int(m.group(2)))
                d = int(m.group(1))
                R[dst] = ("line", v[1], (v[2] + d) // 4) if v and v[0] == "larr" and (v[2] + d) % 4 == 0 else None
                return
            m = re.match(r"^@\(R0,R(1[0-5]|[0-9])\)$", a[0])
            if m:
                x, y = R.get(0), R.get(int(m.group(1)))
                t = None
                for p, q in ((x, y), (y, x)):
                    if p and p[0] == "sym" and q == ("lang4",):
                        t = ("larr", sym_addr(p[1]), 0)
                    elif p and p[0] == "larr" and q and q[0] == "num" and (p[2] + q[1]) % 4 == 0:
                        t = ("line", p[1], (p[2] + q[1]) // 4)
                R[dst] = t
                return
        if op == "SHLL2" and n == 1 and dst is not None:
            v = R.get(dst)
            R[dst] = ("lang4",) if v == ("lang",) else (("num", v[1] << 2) if v and v[0] == "num" else None)
            return
        if op in ("SHLL", "SHLL8", "SHLL16") and n == 1 and dst is not None:
            v = R.get(dst)
            R[dst] = ("num", v[1] << {"SHLL": 1, "SHLL8": 8, "SHLL16": 16}[op]) if v and v[0] == "num" else None
            return
        if op == "ADD" and n == 2 and a[0].startswith("#") and dst is not None:
            v, k = R.get(dst), number(a[0][1:])
            R[dst] = ("larr", v[1], v[2] + k) if v and v[0] == "larr" else (("num", v[1] + k) if v and v[0] == "num" else None)
            return
        if op == "ADD" and n == 2 and reg(a[0]) is not None and dst is not None:
            x, y = R.get(reg(a[0])), R.get(dst)
            t = None
            for p, q in ((x, y), (y, x)):
                if p and p[0] == "sym" and q == ("lang4",):
                    t = ("lptr", sym_addr(p[1]))
                elif p and p[0] == "larr" and q and q[0] == "num":
                    t = ("larr", p[1], p[2] + q[1])
            if t is None and x and y and x[0] == "num" and y[0] == "num":
                t = ("num", x[1] + y[1])
            R[dst] = t
            return
        if op.startswith("CMP/") or op in ("TST", "TST.B") or (n and a[-1].startswith("@")):
            if n and re.match(r"^@R(1[0-5]|[0-9])\+$", a[0]) and reg(a[0][1:-1]) is not None:
                R[reg(a[0][1:-1])] = None       # a post-increment load moves its base register
            return
        if dst is not None:
            R[dst] = None
        for t in a:                             # @Rn+ / @-Rn change the base register
            m = re.match(r"^@-?R(1[0-5]|[0-9])\+?$", t)
            if m and ("+" in t or "-" in t) and int(m.group(1)) != 15:
                R[int(m.group(1))] = None


def scan_calls(sadc, overlay):
    tr = Tracker()
    d = os.path.join(sadc, "asm", "overlays", overlay.lower(), "text")
    if not os.path.isdir(d):
        raise SystemExit("%s: no generated asm (%s): run SADC's configure.py --split" % (overlay, d))
    for fn in sorted(os.listdir(d)):
        if fn.endswith(".src"):
            pool, prog = read_src(os.path.join(d, fn))
            tr.run(pool, prog)
    return tr.calls


# ---- the images --------------------------------------------------------------------------------------------------------
def utf8_of(raw, lang):
    """the line's UTF-8 (as src/sa1_emote_lines.c el_convert) and the bytes dropped"""
    out, drop, i = bytearray(), 0, 0
    while i < len(raw):
        b = raw[i]
        if b in (0x07, 0x09):
            i += 1
        elif b == 0x0A:
            out += b"\n"
            i += 1
        elif 0x20 <= b <= 0x7E:
            out.append(b)
            i += 1
        elif b >= 0x80 and lang == 1:
            if i + 1 < len(raw):
                u = SJIS.get((b << 8) | raw[i + 1])
                if u is None:
                    drop += 2
                else:
                    out += u.encode("utf-8")
                i += 2
            else:
                drop += 1
                i += 1
        elif b >= 0x80:
            try:
                out += bytes([b]).decode("cp1252").encode("utf-8")
            except UnicodeDecodeError:
                drop += 1
            i += 1
        else:
            drop += 1
            i += 1
    return bytes(out), drop


class Img:
    def __init__(self, data):
        self.d = data

    def inside(self, a, n=1, align=True):
        p, b = a & 0x1FFFFFFF, EV_LOAD & 0x1FFFFFFF
        return a != 0 and (not align or (a & 3) == 0) and b <= p and p - b + n <= len(self.d)

    def u32(self, a):
        return struct.unpack_from("<I", self.d, (a & 0x1FFFFFFF) - (EV_LOAD & 0x1FFFFFFF))[0]

    def line(self, a):
        o = (a & 0x1FFFFFFF) - (EV_LOAD & 0x1FFFFFFF)
        e = self.d.find(b"\0", o, min(o + LINE_CAP, len(self.d)))
        return None if e < 0 else self.d[o:e]


def read_lines(img, overlay, table, count, stats):
    """the cutscene's four languages in UTF-8 (lists of bytes), their dropped bytes; stops on what the loader refuses"""
    if not img.inside(table, 20):
        raise SystemExit("%s: the line table %08X is outside the image" % (overlay, table))
    ptr = [img.u32(table + 4 * L) for L in range(5)]
    if not all(img.inside(p, 4) for p in ptr):
        raise SystemExit("%s: a language pointer of the table %08X is outside the image" % (overlay, table))
    langs, drops = {}, {}
    for L in LANGS:
        if not img.inside(ptr[L], 4 * count):
            raise SystemExit("%s: language %d's array is outside the image" % (overlay, L))
        out, drop = [], 0
        for k in range(count):
            q = img.u32(ptr[L] + 4 * k)
            s = img.line(q) if img.inside(q, 1, align=False) else None
            if s is None or len(s) == 0 or s[0] not in (0x07, 0x09):
                raise SystemExit("%s: line %d of language %d fails the loader's checks" % (overlay, k, L))
            u, d = utf8_of(s, L)
            out.append(u)
            drop += d
            if stats is not None:       # the layout bytes' places, numbers only
                for j in range(1, len(s)):
                    if s[j] in (0x07, 0x09):
                        stats["inner %#04x after %s" % (s[j], "a row break" if s[j - 1] == 0x0A else
                                                        "the line's end" if j == len(s) - 1 else "a letter")] += 1
                stats["lines ending in a row break"] += s.endswith(b"\n")
        langs[L], drops[L] = out, drop
    return langs, drops


# ---- the catalogue -------------------------------------------------------------------------------------------------------
def beside(calls, count, action, motion):
    """(line, how) of one binding (the docstring's rule)"""
    best = None
    fns = collections.OrderedDict()
    for c in calls:
        fns.setdefault(c[0], []).append(c)
    for fn, cs in fns.items():
        for i, c in enumerate(cs):
            if not ((c[1] == "act" and c[2] == action) or (c[1] == "mot" and c[2] == motion)):
                continue
            cand, closed = None, False
            for j in range(i - 1, -1, -1):
                if cs[j][1] == "close":
                    closed = True
                elif cs[j][1] == "msg" and cs[j][2] is not None:
                    cand = (cs[j][2][1], BEFORE if closed else AS_STARTS)
                    break
            if cand is None or cand[1] == BEFORE:
                for j in range(i + 1, len(cs)):
                    if cs[j][1] == "msg" and cs[j][2] is not None:
                        cand = (cs[j][2][1], NEXT)
                        break
            if cand is None:
                continue
            rank = {AS_STARTS: 0, NEXT: 1, BEFORE: 2}[cand[1]]
            if best is None or rank < best[2]:
                best = (cand[0], cand[1], rank)
    if best is not None:
        return best[0], best[1]
    return (0, FIRST) if count else (-1, NONE)


def build(sadc, stats=None):
    """(kinds, cuts, lists, frows): every cutscene with lines of the disc (sa1el_cuts: 177 on the US 1.005 disc, so the
    loader's checks and the dropped-byte count cover all of them), and per kind of the catalogue the line beside each entry"""
    lists, frows = GE.build(sadc, GE.EVIDENCE)
    files, binds = GE.scan(sadc)
    ovs = {o["name"]: o for o in json.load(open(os.path.join(sadc, "baserom", "overlays.json"), encoding="utf-8"))}
    events = sorted(int(n[2:], 16) for n in ovs if re.match(r"^EV[0-9A-F]{4}$", n))
    cuts, calls_of, count_of = [], {}, {}
    for ev in events:
        name = "EV%04X" % ev
        if int(ovs[name]["load_addr"], 16) != EV_LOAD or ovs[name]["size"] > GE.MAX_IMAGE:
            raise SystemExit("%s: loads at %s, %d bytes" % (name, ovs[name]["load_addr"], ovs[name]["size"]))
        calls = scan_calls(sadc, name)
        calls_of[ev] = calls
        tabs = collections.defaultdict(set)
        for c in calls:
            if c[1] == "msg" and c[2] is not None:
                tabs[c[2][0]].add(c[2][1])
        if len(tabs) > 1:
            raise SystemExit("%s: %d line tables (the research found one per cutscene)" % (name, len(tabs)))
        if not tabs:
            count_of[ev] = 0
            continue
        table, ks = next(iter(tabs.items()))
        count = max(ks) + 1
        if count > MAX_LINES:
            raise SystemExit("%s: %d lines (at most %d)" % (name, count, MAX_LINES))
        data = open(os.path.join(sadc, ovs[name]["bin_path"]), "rb").read()
        if len(data) != ovs[name]["size"] or hashlib.sha1(data).hexdigest() != ovs[name]["sha1_bin"]:
            raise SystemExit("%s: the image is not overlays.json's" % name)
        langs, drops = read_lines(Img(data), name, table, count, stats)
        blob = b"".join(u + b"\0" for L in LANGS for u in langs[L])
        if len(blob) > 0xFFFF:
            raise SystemExit("%s: %d bytes of lines (the table's field holds 65535)" % (name, len(blob)))
        cuts.append({"event": ev, "table": table, "count": count, "bytes": len(blob), "sha1": hashlib.sha1(blob).hexdigest(),
                     "prs_size": ovs[name]["prs_size"], "image_size": ovs[name]["size"], "file_sha1": ovs[name]["sha1_prs"],
                     "drops": drops, "unshown": count - len(ks)})
        count_of[ev] = count
    for f in frows:     # the catalogue's file rows agree with overlays.json (the two tables check the same file)
        name = "EV%04X" % f["event"]
        if (f["prs_size"], f["image_size"], f["sha1"]) != (ovs[name]["prs_size"], ovs[name]["size"], ovs[name]["sha1_prs"]):
            raise SystemExit("%s: src/sa1_emote_events.c's file row is not overlays.json's" % name)
    if len(cuts) > MAX_CUTS:
        raise SystemExit("%d cutscenes with lines (SA1EL_MAX_CUTS %d)" % (len(cuts), MAX_CUTS))
    # every binding of every entry, by cutscene: the lowest NJS_ACTION with its keys there
    bind_at = {}
    for b in binds:
        key = (b["kind"], b["obj"], b["hash"], b["event"])
        if key not in bind_at or b["action"] < bind_at[key]["action"]:
            bind_at[key] = b
    kinds = []
    for kind, name, ents in lists:
        rows = []
        for e in ents:
            per = []
            for ev in e["events"]:
                b = bind_at.get((kind, e["obj"], e["hash"], ev))
                if b is None:
                    raise SystemExit("%s %s: no binding in EV%04X" % (name, e["name"], ev))
                line, how = beside(calls_of[ev], count_of[ev], b["action"], b["motion"])
                per.append((ev, line, how))
            home = [p for p in per if p[0] == e["event"]]
            if len(home) != 1 or (kind, e["obj"], e["hash"], e["event"]) not in bind_at or \
                    bind_at[(kind, e["obj"], e["hash"], e["event"])]["action"] != e["action"]:
                raise SystemExit("%s %s: the home binding is not the catalogue's" % (name, e["name"]))
            rows.append({"name": e["name"], "event": e["event"], "home": home[0], "per": per})
        kinds.append((kind, name, rows))
    return kinds, cuts, lists, frows


# ---- the C file -----------------------------------------------------------------------------------------------------------
def render(kinds, cuts):
    out = []
    w = out.append
    w("/*")
    w(" * sa1_emote_lines_table.c - GENERATED by tools/gen_emote_lines.py from the developer's SADC (asm/overlays/ev*, baserom)")
    w(" * and tools/gen_emote_events.py's catalogue: NUMBERS AND SHA-1 ONLY, no byte or line of the game's text (sadc")
    w(" * docs/research/emotes_ev.md 16.3.5). Do not edit: run \"py -3.12 tools/gen_emote_lines.py\" (--check compares).")
    w(" *")
    w(" * The cutscene lines (SA1_API_EMOTE_LINES): per cutscene with lines (sa1el_cuts, by number) its line count, the bytes of")
    w(" * its English, French, Spanish and German lines in UTF-8 with an end byte each, its line table's address in the image")
    w(" * (loaded at 0x0CB80000), the file's size, the image's size, the file's SHA-1 and the lines' SHA-1 (src/sa1_emote_lines.c")
    w(" * checks both at every load); per kind, in the order of")
    w(" * src/sa1_emote_events.c's entries, the line beside each EVENT entry in its home cutscene and in each cutscene of its")
    w(" * `events` list (line -1 with SA1_LINE_NONE: the cutscene has no lines; how SA1_LINE_*).")
    w(" */")
    w("#define SA1_EMOTE_LINES_DECLARATIONS_ONLY 1   /* the types and declarations of src/sa1_emote_lines.c, not its code */")
    w('#include "sa1_emote_lines.c"')
    w("")
    w("typedef char sa1el_cuts_fit[%d <= SA1EL_MAX_CUTS ? 1 : -1];" % len(cuts))
    w("")
    w("const sa1el_cut sa1el_cuts[%d] = {" % len(cuts))
    for i, c in enumerate(cuts):
        w("    /* %3d */ { 0x%04Xu, %2du, %5du, 0x%08Xu, %6du, %6du," % (i, c["event"], c["count"], c["bytes"], c["table"],
                                                                     c["prs_size"], c["image_size"]))
        w("                \"%s\", \"%s\" }," % (c["file_sha1"], c["sha1"]))
    w("};")
    w("const uint32_t sa1el_num_cuts = %du;" % len(cuts))
    w("")
    at = []
    for kind, name, rows in kinds:
        for r in rows:
            r["at"] = len(at)
            at.extend(r["per"])
    w("const sa1el_at sa1el_ats[%d] = {" % len(at))
    for i in range(0, len(at), 6):
        w("    " + " ".join("{ 0x%04Xu, %2d, %du }," % a for a in at[i:i + 6]))
    w("};")
    w("")
    for kind, name, rows in kinds:
        w("static const sa1el_entry k_%s[%d] = {" % (name, len(rows)))
        for i in range(0, len(rows), 4):
            w("    " + " ".join("{ 0x%04Xu, %2d, %du, %2du, %4du }," % (r["event"], r["home"][1], r["home"][2], len(r["per"]), r["at"])
                                for r in rows[i:i + 4]))
        w("};")
        w("")
    w("const sa1el_kind sa1el_kinds[%d] = {" % len(kinds))
    for kind, name, rows in kinds:
        w("    { %d, %du, k_%s }," % (kind, len(rows), name))
    w("};")
    w("const uint32_t sa1el_num_kinds = %du;" % len(kinds))
    return "\n".join(out) + "\n"


def check_cp1252(path):
    """src/sa1_emote_lines.c's table k_cp1252 (code points of 0x80-0xFF, 0 = none) against Python's codec"""
    try:
        text = open(path, encoding="utf-8").read()
    except OSError:
        return "no %s" % path
    m = re.search(r"k_cp1252\[128\]\s*=\s*\{(.*?)\};", text, re.S)
    if not m:
        return "no k_cp1252[128] in %s" % path
    got = [int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]+)", m.group(1))]
    want = []
    for b in range(0x80, 0x100):
        try:
            want.append(ord(bytes([b]).decode("cp1252")))
        except UnicodeDecodeError:
            want.append(0)
    if got != want:
        bad = [i + 0x80 for i in range(min(len(got), 128)) if i >= len(got) or got[i] != want[i]]
        return "k_cp1252 differs from Windows-1252 (%d values, first at byte %s)" % (len(got), "%#04x" % bad[0] if bad else "?")
    return None


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--sadc", default=DEFAULT_SADC)
    ap.add_argument("--out", default=DEFAULT_OUT)
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--stats", action="store_true")
    ap.add_argument("--lines-c", default=LINES_C, help="the source whose k_cp1252 --check compares (default src/sa1_emote_lines.c)")
    a = ap.parse_args()
    stats = collections.Counter() if a.stats else None
    kinds, cuts, lists, frows = build(a.sadc, stats)
    text = render(kinds, cuts)
    n_ent = sum(len(r) for _, _, r in kinds)
    sizes = ", ".join("%s %d" % (name, len(r)) for _, name, r in kinds)
    lines = sum(c["count"] for c in cuts)
    fev = set(f["event"] for f in frows)
    summary = "%d cutscenes with lines (%d of the catalogue's %d), %d lines a language, %d bytes in UTF-8; %d entries: %s" % (
        len(cuts), sum(1 for c in cuts if c["event"] in fev), len(frows), lines, sum(c["bytes"] for c in cuts), n_ent, sizes)
    if a.stats:
        how = collections.Counter()
        for kind, name, rows in kinds:
            k = collections.Counter(r["home"][2] for r in rows)
            how.update(k)
            print("  %-8s %3d  %s" % (name, len(rows), ", ".join("%s %d" % (HOW_WORD[h], k[h]) for h in sorted(k))))
        print("  all      %3d  %s" % (n_ent, ", ".join("%s %d" % (HOW_WORD[h], how[h]) for h in sorted(how))))
        per = collections.Counter(p[2] for _, _, rows in kinds for r in rows for p in r["per"])
        print("  every (entry, cutscene) %d: %s" % (sum(per.values()), ", ".join("%s %d" % (HOW_WORD[h], per[h]) for h in sorted(per))))
        drops = collections.Counter()
        for c in cuts:
            drops.update(c["drops"])
        print("  bytes dropped: %s (in %d cutscenes)" % (", ".join("language %d: %d" % (L, drops[L]) for L in LANGS),
                                                       sum(1 for c in cuts if sum(c["drops"].values()))))
        print("  lines in the data the code never shows: %d" % sum(c["unshown"] for c in cuts))
        for k in sorted(stats):
            print("  %s: %d" % (k, stats[k]))
        print("  largest cutscene: %d lines, %d bytes" % (max(c["count"] for c in cuts), max(c["bytes"] for c in cuts)))
    if a.check:
        bad = []
        ev_text = GE.render(lists, frows)
        try:
            cur_ev = open(EVENTS_C, encoding="utf-8", newline="").read()
        except OSError:
            cur_ev = None
        if cur_ev != ev_text:
            bad.append("%s is not what tools/gen_emote_events.py makes now (run it first)" % EVENTS_C)
        cp = check_cp1252(a.lines_c)
        if cp:
            bad.append(cp)
        try:
            cur = open(a.out, encoding="utf-8", newline="").read()
        except OSError:
            cur = None
        if cur != text:
            bad.append("%s differs from SADC + the catalogue (run without --check)" % a.out)
        if bad:
            for b in bad:
                print("gen_emote_lines: " + b)
            sys.exit(1)
        print("gen_emote_lines: %s equals SADC + the catalogue (%s); the catalogue's entries agree per kind" % (a.out, summary))
        return
    with open(a.out, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print("gen_emote_lines: wrote %s (%s)" % (a.out, summary))


if __name__ == "__main__":
    main()
