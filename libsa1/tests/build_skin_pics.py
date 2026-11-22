#!/usr/bin/env python3
"""OFP (lane r1b-pics of 1.0.0-beta1b; sadc docs/research/gsa1_100_skins.md section 6 row OFP): a skin folder's pictures, read in place outside
the game. Builds tests/skin_pics_check.c against a SNAPSHOT of build/<target>/libsa1.a (as tests/build_render_tests.py) and runs it:

    py -3.12 tests/build_skin_pics.py --folder DIR --gdi GDI [--target x86_64-windows] [--life-icon 0|1] [--no-snapshot]

There is NO default folder. Nothing is written: not the folder, not a picture, not a digest. The tool prints numbers, the folder's own file
names and libsa1's telling of the sets; its per-entry digests ("E" lines) are read here from its stdout, never printed or saved, and compared in
memory with tests/make_pictures.py's independent decode of the same entries (PNG by zlib): only the counts are printed.
"""
import argparse
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_render_tests as brt  # noqa: E402
import make_pictures  # noqa: E402

LIB = brt.LIB


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--folder", required=True)
    ap.add_argument("--gdi", required=True)
    ap.add_argument("--target", default="x86_64-windows", choices=sorted(brt.TRIPLES))
    ap.add_argument("--sadc", default=os.path.join(os.path.dirname(LIB), "sadc"))
    ap.add_argument("--life-icon", default="")
    ap.add_argument("--no-snapshot", action="store_true")
    a = ap.parse_args()
    out = os.path.join(LIB, "build", "skin_pics_check", a.target)
    os.makedirs(out, exist_ok=True)
    snap = os.path.join(out, "snap")
    if not a.no_snapshot:
        brt.snapshot(a.target, snap)
    lib = os.path.join(snap, "libsa1.a")
    exe = os.path.join(out, "skin_pics_check" + (".exe" if "windows" in a.target else ""))
    flags = ["-target", brt.TRIPLES[a.target], "-std=gnu11", "-I" + os.path.join(snap, "include"), "-I" + os.path.join(snap, "src"),
             "-I" + os.path.join(snap, "src", "world"), "-I" + os.path.join(a.sadc, "include"), "-Wall", "-Wextra", "-O2", "-g", "-DSA1_STATIC"]
    if a.target.startswith("x86-"):
        flags += ["-msse2", "-mfpmath=sse"]
    cmd = [sys.executable, "-m", "ziglang", "cc", *flags, os.path.join(LIB, "tests", "skin_pics_check.c"), lib, "-o", exe]
    if "linux" in a.target:
        cmd += ["-lm", "-lpthread"]
    r = subprocess.run(cmd, cwd=LIB, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
    if r.returncode != 0:
        print(r.stdout)
        raise SystemExit("FAILED to build skin_pics_check")
    args = [exe, "--folder", os.path.abspath(a.folder), "--gdi", a.gdi]
    if a.life_icon != "":
        args += ["--life-icon", a.life_icon]
    p = subprocess.run(args, cwd=LIB, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
    elines = []
    for line in p.stdout.splitlines():
        if line.startswith("E\t"):
            elines.append(line)
        else:
            print(line)
    equal, different, skipped = make_pictures.compare_lines(elines)
    print("OFP independent decode (tests/make_pictures.py, PNG by zlib): %d of %d entries equal, %d different, %d not decoded there (not PNG)" %
          (equal, len(elines), different, skipped))
    sys.exit(1 if (p.returncode != 0 or different) else 0)


if __name__ == "__main__":
    main()
