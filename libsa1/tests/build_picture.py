#!/usr/bin/env python3
"""Build and run tests/picture_test.c (with tests/picture_build.c): libsa1's picture decoders and a file skin's pictures (lane r1b-pics of
1.0.0-beta1b; sadc docs/research/gsa1_100_skins.md section 6 rows P1-P7 and SP1) against a SNAPSHOT of build/<target>/libsa1.a and its headers,
taken under libsa1's build lock, as tests/build_render_tests.py does.

    py -3.12 tests/build_picture.py [--target x86_64-windows|x86-windows|x86_64-linux|windows|all] [--run] [--gdi GDI]
                                    [--fuzz N] [--seed S] [--only P2,P5,...] [--no-snapshot] [--debug]

First tests/make_pictures.py --corpus build/picture_test/corpus writes the cases (every picture made from numbers; no game byte, no mod byte).
--run runs picture_test with GDI (default $SA1_TEST_GDI; without one SP1 is skipped and the run says so: SP1 reads the disc's SONIC, SUPERSONIC
and CON_REGULAR in memory). --fuzz N: mutants per family (default 200,000). When more than one target ran, their "DETERMINISM" lines must be equal.
`build.py --test` does not run this test (gsa1_100_skins.md SK7): it is a gate by name.
"""
import argparse
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_render_tests as brt  # noqa: E402  the snapshot and the build lock

LIB = brt.LIB


def build(target, out, snap, sadc, debug):
    lib = os.path.join(snap, "libsa1.a")
    flags = ["-target", brt.TRIPLES[target], "-std=gnu11",
             "-I" + os.path.join(snap, "include"), "-I" + os.path.join(snap, "src"), "-I" + os.path.join(snap, "src", "world"),
             "-I" + os.path.join(sadc, "include"), "-Wall", "-Wextra", "-Wno-unused-function",
             "-ffp-contract=off", "-frounding-math", "-fno-builtin", "-O0" if debug else "-O2", "-g", "-DSA1_STATIC"]
    if target.startswith("x86-"):
        flags += ["-msse2", "-mfpmath=sse"]
    exe = os.path.join(out, "picture_test" + (".exe" if "windows" in target else ""))
    srcs = [os.path.join(LIB, "tests", "picture_test.c"), os.path.join(LIB, "tests", "picture_build.c")]
    cmd = [sys.executable, "-m", "ziglang", "cc", *flags, *srcs, lib, "-o", exe]
    if "linux" in target:
        cmd += ["-lm", "-lpthread"]
    r = subprocess.run(cmd, cwd=LIB, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
    if r.stdout.strip():
        print(r.stdout.rstrip())
    if r.returncode != 0:
        raise SystemExit("FAILED: " + " ".join(cmd))
    print("built %s" % exe)
    return exe


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--target", default="x86_64-windows", choices=sorted(brt.TRIPLES) + ["windows", "all"])
    ap.add_argument("--sadc", default=os.path.join(os.path.dirname(LIB), "sadc"))
    ap.add_argument("--gdi", default=os.environ.get("SA1_TEST_GDI", ""))
    ap.add_argument("--run", action="store_true")
    ap.add_argument("--no-snapshot", action="store_true")
    ap.add_argument("--debug", action="store_true", help="build/<target>-debug/libsa1.a (build.py --debug: -O0 with UBSan traps)")
    ap.add_argument("--fuzz", type=int, default=200000)
    ap.add_argument("--seed", default="")
    ap.add_argument("--only", default="")
    a = ap.parse_args()
    targets = {"windows": ["x86_64-windows", "x86-windows"], "all": ["x86_64-windows", "x86-windows", "x86_64-linux"]}.get(a.target, [a.target])
    corpus = os.path.join(LIB, "build", "picture_test", "corpus")
    r = subprocess.run([sys.executable, "-I", os.path.join(LIB, "tests", "make_pictures.py"), "--corpus", corpus])
    if r.returncode != 0:
        raise SystemExit("make_pictures.py failed")
    rc = 0
    lines = {}
    for t in targets:
        lib_target = t + ("-debug" if a.debug else "")
        out = os.path.join(LIB, "build", "picture_test", lib_target)
        os.makedirs(out, exist_ok=True)
        snap = os.path.join(out, "snap")
        if not a.no_snapshot:
            brt.snapshot(lib_target, snap)
        exe = build(t, out, snap, a.sadc, a.debug)
        if a.run:
            if ("windows" in t) != (os.name == "nt"):
                print("%s: not runnable here" % t)
                continue
            args = [exe, "--corpus", corpus, "--fuzz", str(a.fuzz)]
            if a.seed:
                args += ["--seed", a.seed]
            if a.only:
                args += ["--only", a.only]
            if a.gdi:
                args.append(a.gdi)
            else:
                print("no GDI (--gdi or SA1_TEST_GDI): SP1 is skipped")
            print("==== picture_test %s" % t, flush=True)
            # while the owner plays (gmod.exe), the test runs at idle priority: its timings then say so (memory builds_during_play)
            flags = 0
            if os.name == "nt":
                q = subprocess.run(["tasklist", "/FI", "IMAGENAME eq gmod.exe"], stdout=subprocess.PIPE, text=True, errors="replace")
                if "gmod.exe" in q.stdout:
                    flags = 0x00000040
                    print("gmod.exe runs: picture_test at idle priority (timings may be slower because of it)")
            p = subprocess.run(args, cwd=LIB, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace", creationflags=flags)
            sys.stdout.write(p.stdout)
            print("==== picture_test %s exit %d" % (t, p.returncode), flush=True)
            lines[t] = [ln for ln in p.stdout.splitlines() if ln.startswith("DETERMINISM")]
            if p.returncode != 0 and rc == 0:
                rc = p.returncode
    if len(lines) > 1:
        vals = list(lines.values())
        same = all(v == vals[0] for v in vals)
        print("determinism: %s" % ("identical" if same else "DIFFERENT"))
        if not same and rc == 0:
            rc = 1
    sys.exit(rc)


if __name__ == "__main__":
    main()
