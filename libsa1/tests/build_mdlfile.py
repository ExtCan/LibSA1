#!/usr/bin/env python3
"""Build and run tests/mdlfile_test.c with tests/mdlfile_build.c (1.0.0-beta1b, lane r1b-fmt: the safe .sa1mdl reader src/sa1_mdlfile.c, T1-T9; sadc
docs/research/gsa1_100_skins.md 3.2 and 6) against a SNAPSHOT of build/<target>/libsa1.a and its headers - the same options and rules as tests/build_board.py
(whose lock and snapshot it uses):

    py -3.12 tests/build_mdlfile.py [--target x86_64-windows|x86-windows|x86_64-linux|windows|all] [--run] [--debug] [--no-snapshot]
                                    [--timeout S] [--fuzz N] [--guard-alloc] [--skins-dir DIR] [-- ARGS]

build.py --test does not run it (gsa1_100_skins.md SK7): the lane, its verifier and r1b-final run it by name. No disc is needed (every file is built by the
test from numbers). --skins-dir DIR is T7 (opt-in, never a gate, no default): every *.sa1mdl under DIR is read in place and its lines printed; nothing is
written and no other file is opened. --guard-alloc runs libsa1's own allocations on tests/guard_alloc.c's page heap too. When more than one target ran, their
"DETERMINISM" lines must be equal (x86 = x64). The default target "windows" is x86_64-windows and x86-windows.
"""
import argparse
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_board  # noqa: E402

LIB = build_board.LIB
NAME = "mdlfile_test"


def build(target, out, snap, sadc):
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
    exe = os.path.join(out, NAME + (".exe" if "windows" in target else ""))
    cmd = [sys.executable, "-m", "ziglang", "cc", *flags, os.path.join(LIB, "tests", NAME + ".c"),
           os.path.join(LIB, "tests", "mdlfile_build.c"), lib, "-o", exe]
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
    ap = argparse.ArgumentParser()
    ap.add_argument("--target", default="windows", choices=sorted(build_board.TRIPLES) + ["windows", "all"])
    ap.add_argument("--sadc", default=os.path.join(os.path.dirname(LIB), "sadc"))
    ap.add_argument("--run", action="store_true")
    ap.add_argument("--debug", action="store_true", help="snapshot build/<target>-debug (build.py --debug)")
    ap.add_argument("--no-snapshot", action="store_true")
    ap.add_argument("--timeout", type=int, default=1800)
    ap.add_argument("--fuzz", type=int, default=None, help="T5's mutant count (default the test's 200,000)")
    ap.add_argument("--guard-alloc", action="store_true")
    ap.add_argument("--skins-dir", default="", help="T7: a folder of model files to read in place (prints only; no default)")
    argv = sys.argv[1:]
    rest = argv[argv.index("--") + 1:] if "--" in argv else []
    a = ap.parse_args(argv[:argv.index("--")] if "--" in argv else argv)
    if a.target == "all":
        keys = sorted(build_board.TRIPLES)
    elif a.target == "windows":
        keys = ["x86_64-windows", "x86-windows"]
    else:
        keys = [a.target]
    args = list(rest)
    if a.fuzz is not None:
        args += ["--fuzz", str(a.fuzz)]
    if a.guard_alloc:
        args += ["--guard-alloc"]
    if a.skins_dir:
        args += ["--skins-dir", a.skins_dir]
    rc = 0
    det = {}
    env = dict(os.environ)
    env.pop("SA1_TEST_SKINS_DIR", None)          # T7 only when asked on this command line
    for k in keys:
        out = os.path.join(LIB, "build", NAME, k)
        os.makedirs(out, exist_ok=True)
        snap = os.path.join(out, "snap")
        if not a.no_snapshot:
            build_board.snapshot(k, snap, a.debug)
        exe = build(k, out, snap, a.sadc)
        if a.run and build_board.runnable(k):
            code, text = build_board.run_one(NAME, k, exe, args, env, a.timeout)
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
