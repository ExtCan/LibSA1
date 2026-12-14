#!/usr/bin/env python3
"""gen_emote_names.py - the emote catalogue's table of names and numbers (round 0.9.4a, 094a-lib-emote; sadc
docs/research/faces_wheel_plan.md 4.5 / 5.3 / 6.3 task 1 with its Review R.2 and R.9, emote_wheel_lib.md 3). Round
1.0.0-beta2 (b2-gen; emotes_ev.md 16.2.3, the carry item C5 of sadc build/research/plan100b2/r2/section.md 3): Dr. Eggman
(kind 1) and Tikal (kind 4) from their own TSVs (step E), and NO SA Tools label: every entry's label is written as ""
(the field is kept, so sa1em_entry and sa1_emote_info keep their shape; the internal names stay, as review RX.10 ruled).

Reads the research TSVs (emote_actions_{sonic,tails,knuckles,amy,gamma,big,eggman,tikal,supersonic}.tsv: names,
classes, numbers and addresses - no game data; a TSV's label column, where it has one, is not read) and writes
src/sa1_emote_names.c: for every (kind, form) the OFFERED entries of the emote catalogue, in list order (the table rows in
row order, then the validated extra motions in TSV order):

    source      SA1_EMOTE_ROW / SA1_EMOTE_EXTRA
    index       the action row, or the extra's index among the kind's offered extras
    name        the internal name (the developers' motion file name)
    label       "" (C5: no SA Tools label ships)
    class       SA1_EMOTE_CLASS_*
    flags       SA1_EMOTE_F_* (NEEDS_PROP from `needs`, HOLD from `play`, SUPER_ONLY 130-141, BOARD, OTHER_OBJECT from
                the drawn object, EXTRA) and, for an extra whose `play` is loop (round 0.9.9a: the middle of a begin / loop /
                end triple, Knuckles' k_taiki1: played once it is a twitch and a freeze), SA1EM_F_LOOP (src/sa1_emote.h)
    dup_of      the list position of the first entry with the same DRAWN object and motion (kind 8: the substituted
                Super body / ball; the General form: GT's objects) - never the name: names are not unique (review R.9;
                Sonic's s_spin0 is four rows)
    frames      extras only: NJS_MOTION.nbFrame (review R.2: no extra motion is left to read without a world); rows take
                their frames and play modes from the loaded character set (sa1_action_info_get)
    motion      extras only: the DC address of the motion (the body object is the kind's main object, sa1_manifest_char)

Objects are compared as the TSV's `object` column gives them, without naming any: a kind's main object is the object of
its row 0; for the two Super lists Sonic's main body, his curled body (row 14's object) and his jump ball (row 32's object)
are the ones the Super forms substitute (emote_actions_supersonic.tsv).

Step E's gate (emotes_ev.md 16.2.3 step 3, 16.2.4): the generated sa1em_list_of gives kinds 1 and 4 only while
SA1EM_EGGTIK_LISTED is 1 - never until src/sa1_emote.h defines SA1EM_EGGTIK_BUILT (their runtime: the cutscene loader's
bodies, the refusals, em_gated), then in the -O0 build at once and in the optimised archives once SA1EM_EGGTIK_BUILT is 1
(set once L7 passes). sa1em_list_all gives every list (tests/emote_test.c E1).

    py -3.12 tools/gen_emote_names.py [TSV_DIR] [--out FILE] [--check]

TSV_DIR defaults to ../sadc/docs/research next to LIB. --check regenerates in memory and exits 1 when the file differs.
"""
import argparse
import os
import sys

LIB = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_TSV = os.path.normpath(os.path.join(LIB, "..", "sadc", "docs", "research"))
DEFAULT_OUT = os.path.join(LIB, "src", "sa1_emote_names.c")

# SA1_EMOTE_CLASS_* (include/libsa1.h, faces_wheel_plan.md 5.3)
CLASSES = {"stand": 0, "idle": 1, "pose": 2, "move": 3, "air": 4, "brake": 5, "ball": 6, "attack": 7, "carry": 8,
           "setpiece": 9, "hurt": 10, "fish": 11, "swim": 12, "board": 13, "super": 14}
F_NEEDS_PROP, F_HOLD, F_SUPER_ONLY, F_BOARD, F_OTHER_OBJECT, F_EXTRA, F_LOOP = 0x1, 0x2, 0x4, 0x8, 0x10, 0x20, 0x40

# (TSV, kind) in the table's order; kinds 1 and 4 behind step E's gate (the docstring)
CHARS = [
    ("sonic", 0),
    ("tails", 2),
    ("knuckles", 3),
    ("amy", 5),
    ("gamma", 6),
    ("big", 7),
    ("eggman", 1),
    ("tikal", 4),
]
GATED_KINDS = (1, 4)
# the rows of Sonic's table whose objects the Super forms use (emote_actions_sonic.tsv, never by name): his curled body
# (row 14) and jump ball (row 32), which they substitute, and B_CHAOS7's Super body (row 130) and Super ball (row 141)
SONIC_CURLED_ROW, SONIC_BALL_ROW, SUPER_BODY_ROW, SUPER_BALL_ROW = 14, 32, 130, 141
SPIN_BALL_MOTION = "8C232E80"       # action 141's motion (the spin jump ball): GT's curled-body rows draw it


def read_tsv(path):
    rows = []
    hdr = None
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\r\n")
            if not line or line.startswith("#"):
                continue
            cells = line.split("\t")
            if hdr is None:
                hdr = cells
                continue
            cells += [""] * (len(hdr) - len(cells))
            rows.append(dict(zip(hdr, cells)))
    if hdr is None:
        raise SystemExit("%s: no header" % path)
    return rows


def c_str(s):
    if any(ord(ch) < 32 or ord(ch) > 126 for ch in s):
        raise SystemExit("non-ASCII name %r" % s)
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def needs_prop(needs):
    n = needs.lower()
    return ("held object" in n or "stage object" in n or "fishing tasks" in n or n.startswith("water"))


def row_flags(r, drawn_obj, main_obj, super_only):
    f = 0
    if needs_prop(r.get("needs", "")):
        f |= F_NEEDS_PROP
    if r.get("play") == "hold":
        f |= F_HOLD
    if super_only:
        f |= F_SUPER_ONLY
    if r.get("class") == "board":
        f |= F_BOARD
    if drawn_obj != main_obj:
        f |= F_OTHER_OBJECT
    return f


def assign_dups(entries):
    """dup_of = the list position of the first entry with the same drawn (object, motion)"""
    first = {}
    for i, e in enumerate(entries):
        key = (e["obj"], e["motion"].upper())
        if key in first:
            e["dup"] = first[key]
        else:
            e["dup"] = -1
            first[key] = i


def main_object(rows, name):
    r0 = [r for r in rows if r["action"] == "0"]
    if not r0 or not r0[0]["object"]:
        raise SystemExit("%s: no row 0 with an object (the main body)" % name)
    return r0[0]["object"]


def build(tsv_dir):
    lists = []          # (symbol, kind, form, entries)
    sonic_rows = None
    for name, kind in CHARS:
        rows = read_tsv(os.path.join(tsv_dir, "emote_actions_%s.tsv" % name))
        main = main_object(rows, name)
        if name == "sonic":
            sonic_rows = rows
        entries = []
        for r in rows:
            if r["action"] == "-" or r["wheel"] != "yes":
                continue
            row = int(r["action"])
            cls = r["class"]
            if cls not in CLASSES:
                raise SystemExit("%s row %d: class %r" % (name, row, cls))
            entries.append({"source": 0, "index": row, "name": r["internal_name"],
                            "cls": CLASSES[cls], "flags": row_flags(r, r["object"], main, False),
                            "frames": 0, "motion": r["motion_addr"], "maddr": 0, "obj": r["object"]})
        nx = 0
        for r in rows:
            if r["action"] != "-" or r["wheel"] != "yes":
                continue
            cls = r["class"]
            if not cls.startswith("extra:") or cls[6:] not in CLASSES:
                raise SystemExit("%s extra %s: class %r" % (name, r["internal_name"], cls))
            f = F_EXTRA
            if needs_prop(r.get("needs", "")) or cls[6:] in ("carry", "setpiece", "fish", "swim"):
                f |= F_NEEDS_PROP
            if r.get("play") == "hold":
                f |= F_HOLD
            if r.get("play") == "loop":
                f |= F_LOOP
            entries.append({"source": 1, "index": nx, "name": r["internal_name"],
                            "cls": CLASSES[cls[6:]], "flags": f, "frames": int(r["frames"]),
                            "motion": r["motion_addr"], "maddr": int(r["motion_addr"], 16), "obj": main})
            nx += 1
        assign_dups(entries)
        lists.append(("k_%s" % name, kind, 0, entries))

    # Super Sonic: Sonic's table as the two Super Sonics play it (emote_actions_supersonic.tsv kind8 / general columns)
    srows = read_tsv(os.path.join(tsv_dir, "emote_actions_supersonic.tsv"))
    by_row = {int(r["action"]): r for r in sonic_rows if r["action"] != "-"}
    s_body, s_curled, s_ball = by_row[0]["object"], by_row[SONIC_CURLED_ROW]["object"], by_row[SONIC_BALL_ROW]["object"]
    SUPER_BODY, SUPER_BALL = by_row[SUPER_BODY_ROW]["object"], by_row[SUPER_BALL_ROW]["object"]
    if len({s_body, s_curled, s_ball, SUPER_BODY, SUPER_BALL}) != 5 or not all((s_body, s_curled, s_ball, SUPER_BODY, SUPER_BALL)):
        raise SystemExit("emote_actions_sonic.tsv: rows 0, %d, %d, %d and %d do not name five objects" % (
            SONIC_CURLED_ROW, SONIC_BALL_ROW, SUPER_BODY_ROW, SUPER_BALL_ROW))
    for col, sym, kind, form in (("general", "k_sonic_super", 0, 1), ("kind8", "k_supersonic", 8, 0)):
        entries = []
        for s in srows:
            row = int(s["action"])
            if s[col].startswith("no"):
                continue
            r = by_row[row]
            obj, motion = r["object"], r["motion_addr"]
            if obj == s_body:
                obj = SUPER_BODY
            elif obj == s_ball:
                obj = SUPER_BALL
            elif obj == s_curled:
                if col != "general":
                    raise SystemExit("kind 8 offers a curled-body row %d" % row)
                obj, motion = SUPER_BALL, SPIN_BALL_MOTION      # GT: {Super ball, the spin jump ball's motion}
            cls = s["class"]
            if cls not in CLASSES:
                raise SystemExit("supersonic row %d: class %r" % (row, cls))
            entries.append({"source": 0, "index": row, "name": s["internal_name"],
                            "cls": CLASSES[cls], "flags": row_flags(r, obj, SUPER_BODY, 130 <= row <= 141),
                            "frames": 0, "motion": motion, "maddr": 0, "obj": obj})
        assign_dups(entries)
        lists.append((sym, kind, form, entries))
    return lists


def render(lists, tsv_dir):
    out = []
    w = out.append
    w("/*")
    w(" * sa1_emote_names.c - GENERATED by tools/gen_emote_names.py from sadc docs/research/emote_actions_*.tsv: names and")
    w(" * numbers only (no game data, no SA Tools label: every label is \"\", carry item C5). Do not edit: run")
    w(" * \"py -3.12 tools/gen_emote_names.py\" (--check compares).")
    w(" *")
    w(" * The emote catalogue (round 0.9.4a, sadc docs/research/faces_wheel_plan.md 4.5 / 5.3 with its Review R.2, R.9): per")
    w(" * character kind and form the offered entries in list order - the action rows in row order, then the validated extra")
    w(" * motions. Fields: sa1em_entry in src/sa1_emote.h. dup_of compares the DRAWN object and the motion (kind 8: the")
    w(" * substituted Super body / ball; the General form: GT's objects), never the internal name (names are not unique).")
    w(" * Rows' frames and play modes come from the loaded character set (sa1_action_info_get); extras carry theirs here.")
    w(" *")
    w(" * Step E (round 1.0.0-beta2, sadc docs/research/emotes_ev.md 16.2.3-16.2.4): Dr. Eggman's (kind 1) and Tikal's (kind 4)")
    w(" * lists are in this table, but sa1em_list_of gives them only while SA1EM_EGGTIK_LISTED is 1: never until src/sa1_emote.h")
    w(" * defines SA1EM_EGGTIK_BUILT (their runtime: the cutscene loader's bodies, the refusals, em_gated), then in the -O0")
    w(" * build at once and in the optimised archives once SA1EM_EGGTIK_BUILT is 1 (set once L7 passes; until then their lists")
    w(" * stay empty and their wheels never show, 16.2.4). sa1em_list_all gives every list (tests/emote_test.c E1).")
    w(" */")
    w('#include "sa1_emote.h"')
    w("")
    w("#if !defined(SA1EM_EGGTIK_BUILT)")
    w("#define SA1EM_EGGTIK_LISTED 0")
    w("#elif SA1EM_EGGTIK_BUILT || !defined(__OPTIMIZE__)")
    w("#define SA1EM_EGGTIK_LISTED 1")
    w("#else")
    w("#define SA1EM_EGGTIK_LISTED 0")
    w("#endif")
    w("")
    for sym, kind, form, entries in lists:
        w("static const sa1em_entry %s[%d] = {" % (sym, len(entries)))
        for i, e in enumerate(entries):
            w("    /* %3d */ { %du, %2du, 0x%02Xu, %3du, %3d, %3du, 0x%08Xu, %s, \"\" }," % (
                i, e["source"], e["cls"], e["flags"], e["index"], e["dup"], e["frames"], e["maddr"], c_str(e["name"])))
        w("};")
        w("")
    w("static const sa1em_list k_lists[%d] = {" % len(lists))
    for sym, kind, form, entries in lists:
        w("    { %d, %du, %du, %s }," % (kind, form, len(entries), sym))
    w("};")
    w("")
    w("const sa1em_list *sa1em_list_all(int32_t kind, uint32_t form);")
    w("")
    w("/* every list, step E's gate ignored */")
    w("const sa1em_list *sa1em_list_all(int32_t kind, uint32_t form)")
    w("{")
    w("    uint32_t i;")
    w("    if (kind == 8) {")
    w("        form = 0u;                  /* kind 8 is always Super: one list */")
    w("    }")
    w("    for (i = 0; i < (uint32_t)(sizeof k_lists / sizeof k_lists[0]); i++) {")
    w("        if (k_lists[i].kind == kind && k_lists[i].form == form) {")
    w("            return &k_lists[i];")
    w("        }")
    w("    }")
    w("    return NULL;")
    w("}")
    w("")
    w("const sa1em_list *sa1em_list_of(int32_t kind, uint32_t form)")
    w("{")
    w("    if (!SA1EM_EGGTIK_LISTED && (%s)) {" % " || ".join("kind == %d" % k for k in GATED_KINDS))
    w("        return NULL;                /* step E: not listed yet (the comment at the top) */")
    w("    }")
    w("    return sa1em_list_all(kind, form);")
    w("}")
    return "\n".join(out) + "\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("tsv_dir", nargs="?", default=DEFAULT_TSV)
    ap.add_argument("--out", default=DEFAULT_OUT)
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    lists = build(a.tsv_dir)
    text = render(lists, a.tsv_dir)
    sizes = ", ".join("%s %d" % (sym[2:], len(e)) for sym, _, _, e in lists)
    if a.check:
        try:
            cur = open(a.out, encoding="utf-8", newline="").read()
        except OSError:
            cur = None
        if cur != text:
            print("gen_emote_names: %s differs from the TSVs in %s (run without --check)" % (a.out, a.tsv_dir))
            sys.exit(1)
        print("gen_emote_names: %s equals the TSVs (%s)" % (a.out, sizes))
        return
    with open(a.out, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print("gen_emote_names: wrote %s (%s)" % (a.out, sizes))


if __name__ == "__main__":
    main()
