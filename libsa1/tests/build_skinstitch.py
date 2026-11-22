#!/usr/bin/env python3
"""Build and run tests/skinstitch_test.c (round 1.0.0-beta1b, lane r1b-stitch: the stitch of a file skin, src/sa1_skin_stitch.c; sadc
docs/research/gsa1_100_skins.md 3.14 and 6 "ST1-ST5") against a snapshot of build/<target>/libsa1.a and its headers, as tests/build_skin.py does
(tests/build_board.py's snapshot, lock and run):

    py -3.12 tests/build_skinstitch.py [--target x86_64-windows|x86-windows|x86_64-linux|windows|all] [--run] [--gdi GDI] [--debug]
                                       [--no-snapshot] [--timeout S] [--with-src] [-- --no-world]

ST4 (the file skin's world at 60 Hz) is compiled in when tests/skinstitch_world.inc and tests/mdlfile_build.c exist (-DST_WORLD, with
tests/mdlfile_build.c, lane r1b-fmt's model builder). --with-src compiles src/sa1_skin_stitch.c into the test as well (the archive's copy is then
not pulled: for a run while another lane's file stops libsa1's build). The "DETERMINISM" lines of the targets must be equal (x86 = x64).
"""
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_board  # noqa: E402

LIB = build_board.LIB
NAME = "skinstitch_test"


def build(target, out, snap, sadc, with_src):
    lib = os.path.join(snap, "libsa1.a")
    if not os.path.exists(lib):
        raise SystemExit("no library at %s: run without --no-snapshot" % lib)
    flags = ["-target", build_board.TRIPLES[target], "-std=gnu11",
             "-I" + os.path.join(snap, "include"), "-I" + os.path.join(snap, "src"),
             "-I" + os.path.join(snap, "src", "world"), "-I" + os.path.join(sadc, "include"),
             "-I" + os.path.join(LIB, "tests"), "-Wall", "-Wextra", "-Wno-unused-function", "-Wno-unused-parameter",
             "-ffp-contract=off", "-frounding-math", "-fno-builtin", "-O2", "-g", "-DSA1_STATIC"]
    if target.startswith("x86-"):
        flags += ["-msse2", "-mfpmath=sse"]
    if "linux" in target:
        flags += ["-fPIC"]
    srcs = [os.path.join(LIB, "tests", NAME + ".c")]
    world = [os.path.join(LIB, "tests", "skinstitch_world.inc"), os.path.join(LIB, "tests", "mdlfile_build.c")]
    if all(os.path.exists(p) for p in world):
        flags.append("-DST_WORLD")
        srcs.append(world[1])
    else:
        print("[%s] ST4 not compiled in: %s missing" % (target, ", ".join(os.path.basename(p) for p in world if not os.path.exists(p))))
    if with_src:
        srcs.append(os.path.join(LIB, "src", "sa1_skin_stitch.c"))
    exe = os.path.join(out, NAME + (".exe" if "windows" in target else ""))
    cmd = [sys.executable, "-m", "ziglang", "cc", *flags, *srcs, lib, "-o", exe]
    if "linux" in target:
        cmd += ["-lm", "-lpthread"]
    r = subprocess.run(cmd, cwd=LIB, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
    if r.stdout.strip():
        print(r.stdout.rstrip())
    if r.returncode != 0:
        raise SystemExit("FAILED: " + " ".join(cmd))
    print("[%s] built %s" % (target, exe))
    return exe


def main():
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("--target", default="windows", choices=sorted(build_board.TRIPLES) + ["windows", "all"])
    ap.add_argument("--sadc", default=os.path.join(os.path.dirname(LIB), "sadc"))
    ap.add_argument("--gdi", default=os.environ.get("SA1_TEST_GDI", ""))
    ap.add_argument("--run", action="store_true")
    ap.add_argument("--debug", action="store_true", help="snapshot build/<target>-debug (build.py --debug)")
    ap.add_argument("--no-snapshot", action="store_true")
    ap.add_argument("--with-src", action="store_true", help="compile src/sa1_skin_stitch.c into the test")
    ap.add_argument("--timeout", type=int, default=1800)
    argv = sys.argv[1:]
    rest = argv[argv.index("--") + 1:] if "--" in argv else []
    a = ap.parse_args(argv[:argv.index("--")] if "--" in argv else argv)
    keys = sorted(build_board.TRIPLES) if a.target == "all" else (["x86_64-windows", "x86-windows"] if a.target == "windows" else [a.target])
    rc = 0
    det = {}
    for k in keys:
        out = os.path.join(LIB, "build", NAME, k)
        os.makedirs(out, exist_ok=True)
        snap = os.path.join(out, "snap")
        if not a.no_snapshot:
            build_board.snapshot(k, snap, a.debug)
        exe = build(k, out, snap, a.sadc, a.with_src)
        if a.run and build_board.runnable(k):
            if not a.gdi:
                raise SystemExit("--run needs --gdi or SA1_TEST_GDI")
            code, text = build_board.run_one(NAME, k, exe, rest + [a.gdi], dict(os.environ), a.timeout)
            rc |= code != 0
            for line in text.splitlines():
                if line.startswith("DETERMINISM"):
                    det.setdefault(k, []).append(line.strip())
    if len(det) > 1:
        vals = [tuple(v) for v in det.values()]
        same = len(set(vals)) == 1
        print("determinism: %s (%s)" % ("identical" if same else "DIFFERENT",
                                         "; ".join("%s: %s" % (k, " ".join(v)) for k, v in sorted(det.items()))))
        rc |= not same
    return 1 if rc else 0


if __name__ == "__main__":
    sys.exit(main())
