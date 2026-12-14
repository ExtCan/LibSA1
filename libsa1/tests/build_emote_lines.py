#!/usr/bin/env python3
"""Build and run tests/emote_lines_test.c (G-SA1 1.0.0-beta2, lane b2-ev2-lib: the cutscenes' lines, include/libsa1.h
"cutscene lines", SA1_API_EMOTE_LINES; sadc docs/research/emotes_ev.md 16.3 and 16.6 H1-H4) against a SNAPSHOT of
build/<target>/libsa1.a and its headers (as tests/build_emote.py).

    py -3.12 tests/build_emote_lines.py [--target x86_64-windows|x86-windows|x86_64-linux|windows|all] [--run] [--gdi GDI]
                                        [--no-snapshot] [--no-guard] [--no-check] [--timeout S] [-- ARGS]

First tools/gen_emote_lines.py --check (src/sa1_emote_lines_table.c equals the developer's SADC and the animations' catalogue;
src/sa1_emote_events.c is what gen_emote_events.py makes; the Windows-1252 table of src/sa1_emote_lines.c is the standard's)
and the table's privacy check (its only string literals are 40-digit SHA-1s: no text). The archive and the headers it was
built with (include/, src/*.h, src/world/*.h) and src/sa1_emote_lines.c (its declarations, for the test) are copied under
libsa1's build lock (build/.build.lock) into build/emote_lines_test/<target>/snap/. --run runs emote_lines_test with GDI
(default $SA1_TEST_GDI) and ARGS under a time limit (--timeout, default 900 s), then again with SA1_GUARD_ALLOC=1 (every
libsa1 heap block against a guard page; --no-guard skips it). When more than one target ran, their "DETERMINISM" lines must
be equal (x86 = x64). The default target "windows" is x86_64-windows and x86-windows. The test prints numbers and hashes only.
"""
import argparse
import glob
import os
import platform
import re
import shutil
import subprocess
import sys
import time

LIB = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TRIPLES = {"x86_64-windows": "x86_64-windows-gnu", "x86-windows": "x86-windows-gnu", "x86_64-linux": "x86_64-linux-gnu"}
TABLE = os.path.join(LIB, "src", "sa1_emote_lines_table.c")

sys.path.insert(0, os.path.join(LIB, "tests"))
from build_emote import LibLock, runnable      # noqa: E402  (the same lock and host test as the emote tests)


def table_is_numbers(path):
    """the generated table's string literals are 40-digit lower-case SHA-1s only (emotes_ev.md 16.3.5: no game text)"""
    text = open(path, encoding="utf-8").read()
    body = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    strs = re.findall(r'"((?:[^"\\\n]|\\.)*)"', body)
    bad = [s for s in strs if not re.fullmatch(r"[0-9a-f]{40}", s) and s != "sa1_emote_lines.c"]
    return len(strs), len(bad)


def snapshot(target, snap):
    if os.path.isdir(snap):
        shutil.rmtree(snap)
    for d in ("include", "src", os.path.join("src", "world")):
        os.makedirs(os.path.join(snap, d), exist_ok=True)
    with LibLock():
        lib = os.path.join(LIB, "build", target, "libsa1.a")
        if not os.path.exists(lib):
            raise SystemExit("no %s: run build.py --target %s first" % (lib, target))
        shutil.copy2(lib, os.path.join(snap, "libsa1.a"))
        for pat, d in (("include/*.h", "include"), ("src/*.h", "src"), ("src/world/*.h", os.path.join("src", "world")),
                       ("src/sa1_emote_lines.c", "src")):
            for h in glob.glob(os.path.join(LIB, pat)):
                shutil.copy2(h, os.path.join(snap, d, os.path.basename(h)))
    a = os.path.join(snap, "libsa1.a")
    print("[%s] snapshot: libsa1.a %d bytes (LIB build of %s)" % (
        target, os.path.getsize(a), time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(os.path.getmtime(a)))))


def build(target, out, snap):
    lib = os.path.join(snap, "libsa1.a")
    if not os.path.exists(lib):
        raise SystemExit("no library at %s: run without --no-snapshot" % lib)
    flags = ["-target", TRIPLES[target], "-std=gnu11",
             "-I" + os.path.join(snap, "include"), "-I" + os.path.join(snap, "src"),
             "-I" + os.path.join(snap, "src", "world"), "-I" + os.path.join(LIB, "tests"), "-Wall", "-Wextra",
             "-Wno-unused-function", "-O2", "-g", "-DSA1_STATIC"]
    if target.startswith("x86-"):
        flags += ["-msse2", "-mfpmath=sse"]
    if "linux" in target:
        flags += ["-fPIC"]
    exe = os.path.join(out, "emote_lines_test" + (".exe" if "windows" in target else ""))
    cmd = [sys.executable, "-m", "ziglang", "cc", *flags, os.path.join(LIB, "tests", "emote_lines_test.c"), lib, "-o", exe]
    if "linux" in target:
        cmd += ["-lm", "-lpthread"]
    elif "windows" in target:
        cmd += ["-ldbghelp"]
    r = subprocess.run(cmd, cwd=LIB, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
    if r.stdout.strip():
        print(r.stdout.rstrip())
    if r.returncode != 0:
        raise SystemExit("FAILED: " + " ".join(cmd))
    print("[%s] built %s" % (target, exe))
    return exe


def run_one(k, exe, args, env, timeout, label):
    print("==== [%s] emote_lines_test%s" % (k, label), flush=True)
    t0 = time.time()
    try:
        r = subprocess.run([exe] + args, cwd=LIB, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                           errors="replace", env=env, timeout=timeout)
        out, rc = r.stdout, r.returncode
    except subprocess.TimeoutExpired as e:
        out = (e.stdout or b"").decode("utf-8", "replace") if isinstance(e.stdout, bytes) else (e.stdout or "")
        out += "\nTIME LIMIT: emote_lines_test ran longer than %d s\n" % timeout
        rc = 124
    sys.stdout.write(out)
    print("==== [%s] emote_lines_test%s exit %d (%.0f s)" % (k, label, rc, time.time() - t0), flush=True)
    return rc, out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--target", default="windows", choices=sorted(TRIPLES) + ["windows", "all"])
    ap.add_argument("--gdi", default=os.environ.get("SA1_TEST_GDI", ""))
    ap.add_argument("--run", action="store_true")
    ap.add_argument("--no-snapshot", action="store_true")
    ap.add_argument("--no-guard", action="store_true")
    ap.add_argument("--no-check", action="store_true", help="skip gen_emote_lines.py --check (it needs the developer's SADC)")
    ap.add_argument("--timeout", type=int, default=900)
    argv = sys.argv[1:]
    rest = argv[argv.index("--") + 1:] if "--" in argv else []
    a = ap.parse_args(argv[:argv.index("--")] if "--" in argv else argv)
    if not a.no_check:
        r = subprocess.run([sys.executable, os.path.join(LIB, "tools", "gen_emote_lines.py"), "--check"], cwd=LIB)
        if r.returncode != 0:
            raise SystemExit("gen_emote_lines.py --check failed")
    n, bad = table_is_numbers(TABLE)
    print("the table's privacy check: %d string literals, %d not a SHA-1 (%s)" % (n, bad, "ok" if bad == 0 else "FAILED"))
    if bad:
        raise SystemExit(1)
    if a.target == "all":
        keys = sorted(TRIPLES)
    elif a.target == "windows":
        keys = ["x86_64-windows", "x86-windows"]
    else:
        keys = [a.target]
    rc = 0
    det = {}
    for k in keys:
        out = os.path.join(LIB, "build", "emote_lines_test", k)
        os.makedirs(out, exist_ok=True)
        snap = os.path.join(out, "snap")
        if not a.no_snapshot:
            snapshot(k, snap)
        exe = build(k, out, snap)
        if a.run and runnable(k):
            if not a.gdi:
                raise SystemExit("--run needs --gdi or SA1_TEST_GDI")
            env = dict(os.environ)
            env.pop("SA1_GUARD_ALLOC", None)
            code, text = run_one(k, exe, rest + [a.gdi], env, a.timeout, "")
            rc |= code != 0
            for line in text.splitlines():
                if line.startswith("DETERMINISM"):
                    det.setdefault(k, []).append(line.strip())
            if not a.no_guard and "--only" not in rest:
                env["SA1_GUARD_ALLOC"] = "1"
                code, _ = run_one(k, exe, [a.gdi], env, a.timeout, " (SA1_GUARD_ALLOC=1)")
                rc |= code != 0
    if len(det) > 1:
        vals = [tuple(v) for v in det.values()]
        same = len(set(vals)) == 1
        print("determinism: %s (%s)" % ("identical" if same else "DIFFERENT",
                                         "; ".join("%s: %s" % (k, " ".join(v)) for k, v in sorted(det.items()))))
        rc |= not same
    sys.exit(1 if rc else 0)


if __name__ == "__main__":
    main()
