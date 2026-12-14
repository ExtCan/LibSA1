#!/usr/bin/env python3
"""Build and run tests/motion_test.c (libsa1 0.7, lane b2-p1 of sadc docs/research/gsa1_100_b2.md 4.2: host motions SA1_API_MOTION,
the longer queue SA1_API_EMOTE_EX, step E; gsa1_100_photo.md 10 L1-L11, emotes_ev.md 16.6 E2-E4) against a SNAPSHOT of
build/<target>/libsa1.a (or build/<target>-debug/libsa1.a with --debug: the -O0 archive, where step E's gate is open before
SA1EM_EGGTIK_BUILT is 1) and its headers, as tests/build_emote.py.

    py -3.12 tests/build_motion.py [--target x86_64-windows|x86-windows|x86_64-linux|windows|all] [--run] [--debug] [--gdi GDI]
                                   [--sadc DIR] [--no-snapshot] [--timeout S] [-- ARGS]

The archive and the headers it was built with (include/, src/*.h, src/world/*.h) are copied under libsa1's build lock
(build/.build.lock) into build/motion_test/<target>[-debug]/snap/. L12 (the render hint of a MOTION step) is compiled in
(-DMOTION_TEST_CHAR=1) only when src/sa1_character.c, read under the same lock, holds b2-p1's note "char" (sa1mo_world_drawn).
--run runs motion_test with GDI (default $SA1_TEST_GDI) and ARGS under a time limit (--timeout, default 3600 s). When more than
one target ran, their "DETERMINISM" lines must be equal (x86 = x64). The default target "windows" is x86_64-windows and
x86-windows.
"""
import argparse
import glob
import os
import platform
import shutil
import subprocess
import sys
import time

LIB = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TRIPLES = {"x86_64-windows": "x86_64-windows-gnu", "x86-windows": "x86-windows-gnu", "x86_64-linux": "x86_64-linux-gnu"}


class LibLock:
    """build.py serialises its builds with an exclusive lock on byte 0 of build/.build.lock."""

    def __init__(self, timeout=3600.0):
        self.timeout = timeout
        self.f = None

    def __enter__(self):
        path = os.path.join(LIB, "build", ".build.lock")
        os.makedirs(os.path.dirname(path), exist_ok=True)
        self.f = open(path, "a+")
        t0 = time.time()
        said = False
        while True:
            try:
                if os.name == "nt":
                    import msvcrt
                    self.f.seek(0)
                    msvcrt.locking(self.f.fileno(), msvcrt.LK_NBLCK, 1)
                else:
                    import fcntl
                    fcntl.flock(self.f.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
                return self
            except OSError:
                if time.time() - t0 > self.timeout:
                    raise TimeoutError("libsa1's build lock is held")
                if not said:
                    print("waiting for libsa1's build lock (a libsa1 build is running) ...", flush=True)
                    said = True
                time.sleep(2.0)

    def __exit__(self, *exc):
        if self.f:
            try:
                if os.name == "nt":
                    import msvcrt
                    self.f.seek(0)
                    msvcrt.locking(self.f.fileno(), msvcrt.LK_UNLCK, 1)
                else:
                    import fcntl
                    fcntl.flock(self.f.fileno(), fcntl.LOCK_UN)
            finally:
                self.f.close()


def runnable(key):
    if key.endswith("windows"):
        return platform.system() == "Windows"
    return platform.system() == "Linux" and platform.machine().lower() in ("x86_64", "amd64")


def snapshot(target, snap, debug):
    if os.path.isdir(snap):
        shutil.rmtree(snap)
    for d in ("include", "src", os.path.join("src", "world")):
        os.makedirs(os.path.join(snap, d), exist_ok=True)
    with LibLock():
        lib = os.path.join(LIB, "build", target + ("-debug" if debug else ""), "libsa1.a")
        if not os.path.exists(lib):
            raise SystemExit("no %s: run build.py --target %s%s first" % (lib, target, " --debug" if debug else ""))
        shutil.copy2(lib, os.path.join(snap, "libsa1.a"))
        for pat, d in (("include/*.h", "include"), ("src/*.h", "src"), ("src/world/*.h", os.path.join("src", "world"))):
            for h in glob.glob(os.path.join(LIB, pat)):
                shutil.copy2(h, os.path.join(snap, d, os.path.basename(h)))
        src = os.path.join(LIB, "src", "sa1_character.c")
        with open(src, "rb") as f:
            char = b"sa1mo_world_drawn" in f.read()
        # the archive must be newer than the source that holds the note (else it may be the build before the note)
        char = char and os.path.getmtime(lib) >= os.path.getmtime(src)
        with open(os.path.join(snap, "char.txt"), "w") as f:
            f.write("1" if char else "0")
    a = os.path.join(snap, "libsa1.a")
    print("[%s] snapshot: %s libsa1.a %d bytes (LIB build of %s); sa1_character.c with b2-p1's \"char\" note: %s" % (
        target, "-O0 (debug)" if debug else "optimised", os.path.getsize(a),
        time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(os.path.getmtime(a))), "yes" if char else "no"))


def build(target, out, snap, sadc):
    lib = os.path.join(snap, "libsa1.a")
    if not os.path.exists(lib):
        raise SystemExit("no library at %s: run without --no-snapshot" % lib)
    char = open(os.path.join(snap, "char.txt")).read().strip() == "1" if os.path.exists(os.path.join(snap, "char.txt")) else False
    flags = ["-target", TRIPLES[target], "-std=gnu11",
             "-I" + os.path.join(snap, "include"), "-I" + os.path.join(snap, "src"),
             "-I" + os.path.join(snap, "src", "world"), "-I" + os.path.join(sadc, "include"),
             "-I" + os.path.join(LIB, "tests"), "-Wall", "-Wextra", "-Wno-unused-function",
             "-ffp-contract=off", "-frounding-math", "-fno-builtin", "-O2", "-g", "-DSA1_STATIC",
             "-DMOTION_TEST_CHAR=%d" % (1 if char else 0)]
    if target.startswith("x86-"):
        flags += ["-msse2", "-mfpmath=sse"]
    if "linux" in target:
        flags += ["-fPIC"]
    exe = os.path.join(out, "motion_test" + (".exe" if "windows" in target else ""))
    cmd = [sys.executable, "-m", "ziglang", "cc", *flags, os.path.join(LIB, "tests", "motion_test.c"), lib, "-o", exe]
    if "linux" in target:
        cmd += ["-lm", "-lpthread"]
    r = subprocess.run(cmd, cwd=LIB, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
    if r.stdout.strip():
        print(r.stdout.rstrip())
    if r.returncode != 0:
        raise SystemExit("FAILED: " + " ".join(cmd))
    print("[%s] built %s (L12 %s)" % (target, exe, "compiled in" if char else "not run: no \"char\" note in this snapshot"))
    return exe


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--target", default="windows", choices=sorted(TRIPLES) + ["windows", "all"])
    ap.add_argument("--sadc", default=os.path.join(os.path.dirname(LIB), "sadc"))
    ap.add_argument("--gdi", default=os.environ.get("SA1_TEST_GDI", ""))
    ap.add_argument("--run", action="store_true")
    ap.add_argument("--debug", action="store_true", help="the -O0 archive (build.py --debug): step E's gate open")
    ap.add_argument("--no-snapshot", action="store_true")
    ap.add_argument("--timeout", type=int, default=3600)
    argv = sys.argv[1:]
    rest = argv[argv.index("--") + 1:] if "--" in argv else []
    a = ap.parse_args(argv[:argv.index("--")] if "--" in argv else argv)
    if a.target == "all":
        keys = sorted(TRIPLES)
    elif a.target == "windows":
        keys = ["x86_64-windows", "x86-windows"]
    else:
        keys = [a.target]
    rc = 0
    det = {}
    for k in keys:
        out = os.path.join(LIB, "build", "motion_test", k + ("-debug" if a.debug else ""))
        os.makedirs(out, exist_ok=True)
        snap = os.path.join(out, "snap")
        if not a.no_snapshot:
            snapshot(k, snap, a.debug)
        exe = build(k, out, snap, a.sadc)
        if a.run and runnable(k):
            if not a.gdi:
                raise SystemExit("--run needs --gdi or SA1_TEST_GDI")
            print("==== [%s] motion_test" % k, flush=True)
            t0 = time.time()
            try:
                r = subprocess.run([exe] + rest + [a.gdi], cwd=LIB, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                                   errors="replace", timeout=a.timeout)
                text, code = r.stdout, r.returncode
            except subprocess.TimeoutExpired as e:
                text = (e.stdout or b"").decode("utf-8", "replace") if isinstance(e.stdout, bytes) else (e.stdout or "")
                text += "\nTIME LIMIT: motion_test ran longer than %d s\n" % a.timeout
                code = 124
            sys.stdout.write(text)
            print("==== [%s] motion_test exit %d (%.0f s)" % (k, code, time.time() - t0), flush=True)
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
    sys.exit(1 if rc else 0)


if __name__ == "__main__":
    main()