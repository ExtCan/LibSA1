#!/usr/bin/env python3
"""Build and run tests/sethost_test.c (1.0.0-beta2, lane b2-o-host: the SET host state - the checkpoint store and the switch
flags across re-made worlds, libsa1.h's section "SET host state", SA1_API_SET_HOST; sadc docs/research/gsa1_100_b2.md 4.1,
gsa1_100_plan.md 3.3 with its Review R100.10, R100.12) against a snapshot of build/<target>/libsa1.a taken under
build/.build.lock (a build running at the same time never hands over a half-written archive). Built like the other LIB test
scripts: LIB's own headers (include/, src/, src/world/) with the archive of the same tree.

    py -3.12 tests/build_sethost.py [--target x86_64-windows|x86-windows|x86_64-linux|windows|all] [--run]
                                    [--gdi FILE] [--only NAME[,NAME]] [--verbose] [--sadc DIR] [--orig]

Run it from LIB after `py -3.12 build.py --target <target>` (or --target all). The default target is "windows"
(x86_64-windows and x86-windows). --run runs build/sethost/<target>/sethost_test [GDI] with the user's GD-ROM dump (--gdi,
default $SA1_TEST_GDI; never copied; without it the test only reports that it needs the disc) and, when more than one target
ran, compares their "DETERMINISM_SETHOST ..." lines (x86 and x64 must give the same).

--orig (with --run): the original's checkpoint store against libsa1's. It runs sadc's SH-4 harness (harness/build/sa1h.exe,
the stock interpreter: the original game code) on the reference savept_ec1 (an O Save Point touched by Sonic at step 90,
harness/tests/sim/savept_ec1.txt) with --dump-ram-at N, and libsa1's strict replay of the same reference
(build/<target>/replay_test --trace savept_ec1 --dump-ram N, the replay's V6 world), takes the 36 bytes of B_8C78C590 from
each RAM image (run-time files under build/sethost/orig, removed once read: never kept, never in a repository) and compares
them: "orig store: ... libsa1 replay store: ... equal". Without the harness, the reference or the replay it says why and
fails (never a pass). sethost_test itself checks that the store its SET-path world reports (sa1_set_checkpoint_get) is the
world's own B_8C78C590 after the touch, byte for byte.
"""
import argparse
import os
import platform
import shutil
import subprocess
import sys
import time

LIB = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TARGETS = {"x86_64-windows": "x86_64-windows-gnu", "x86-windows": "x86-windows-gnu", "x86_64-linux": "x86_64-linux-gnu"}
STORE = 0x8C78C590
STORE_BYTES = 36


def runnable(key):
    if key.endswith("windows"):
        return platform.system() == "Windows"
    return platform.system() == "Linux" and platform.machine().lower() in ("x86_64", "amd64")


def locked_copy(src, dst):
    """copy src to dst while holding build/.build.lock (LIB's build.py holds it for a whole build and its tests, --clean
    included); False: src does not exist while the lock is held (nothing copied)"""
    lockp = os.path.join(LIB, "build", ".build.lock")
    os.makedirs(os.path.dirname(lockp), exist_ok=True)
    f = open(lockp, "a+")
    try:
        if os.name == "nt":
            import msvcrt
            while True:
                try:
                    f.seek(0)
                    msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, 1)
                    break
                except OSError:
                    time.sleep(1.0)
        else:
            import fcntl
            fcntl.flock(f.fileno(), fcntl.LOCK_EX)
        if not os.path.exists(src):
            return False
        shutil.copyfile(src, dst)
        return True
    finally:
        try:
            if os.name == "nt":
                import msvcrt
                f.seek(0)
                msvcrt.locking(f.fileno(), msvcrt.LK_UNLCK, 1)
        finally:
            f.close()


def build(key, sadc, lib_override=None):
    triple = TARGETS[key]
    lib = lib_override or os.path.join(LIB, "build", key, "libsa1.a")
    if not os.path.exists(lib):
        raise SystemExit("%s missing: run py -3.12 build.py --target %s first" % (lib, key))
    out = os.path.join(LIB, "build", "sethost", key)
    os.makedirs(out, exist_ok=True)
    snap = os.path.join(out, "libsa1_snapshot.a")
    if not locked_copy(lib, snap):
        raise SystemExit("%s missing: run py -3.12 build.py --target %s first" % (lib, key))
    flags = ["-target", triple, "-std=gnu11", "-Iinclude", "-Isrc", "-Isrc/world", "-Itests",
             "-I" + os.path.join(sadc, "include"), "-Wall", "-Wextra", "-Wshadow", "-Wstrict-prototypes", "-Wundef",
             "-ffp-contract=off", "-frounding-math", "-fno-builtin", "-O2", "-g", "-DSA1_STATIC"]
    if key.startswith("x86-"):
        flags += ["-msse2", "-mfpmath=sse"]
    if not key.endswith("windows"):
        flags += ["-fPIC"]
    libs = [] if key.endswith("windows") else ["-lm", "-lpthread"]
    exe = os.path.join(out, "sethost_test" + (".exe" if key.endswith("windows") else ""))
    cmd = [sys.executable, "-m", "ziglang", "cc", *flags, os.path.join("tests", "sethost_test.c"), snap, "-o", exe, *libs]
    r = None
    for attempt in range(2):
        r = subprocess.run(cmd, cwd=LIB, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
        # the zig cache flake (sadc docs/research/zig_cache_flake.md): one retry
        if r.returncode == 0 or "file_open Unexpected" not in r.stdout and "CacheCheckFailed" not in r.stdout:
            break
        print("[%s] zig cache flake, retrying once" % key)
    if r.stdout.strip():
        print(r.stdout.rstrip())
    if r.returncode != 0:
        raise SystemExit("FAILED: " + " ".join(cmd))
    print("[%s] built %s" % (key, exe))
    return exe


def read_script_args(path):
    """the `# args:` line of a harness reference script"""
    with open(path, "r", encoding="utf-8") as f:
        for line in f:
            if line.startswith("# args:"):
                return line[len("# args:"):].split()
    return None


def store_of_ram(path):
    """the 36 bytes of B_8C78C590 in a 16 MB guest RAM image (0x8C000000 at offset 0) as hex"""
    with open(path, "rb") as f:
        f.seek(STORE - 0x8C000000)
        b = f.read(STORE_BYTES)
    return b.hex() if len(b) == STORE_BYTES else None


def orig_store(sadc, gdi, step):
    """the original's store before logic step `step` of savept_ec1 (the stock SH-4 interpreter); None with the reason"""
    exe = os.path.join(sadc, "harness", "build", "sa1h.exe")
    script = os.path.join(sadc, "harness", "tests", "sim", "savept_ec1.txt")
    if not os.path.exists(exe):
        return None, "no harness %s (sadc: py -3.12 harness/build.py)" % exe
    args = read_script_args(script) if os.path.exists(script) else None
    if args is None:
        return None, "no reference script %s" % script
    out = os.path.join(LIB, "build", "sethost", "orig")
    os.makedirs(out, exist_ok=True)
    prefix = os.path.join(out, "savept_ec1")
    ram = "%s.step%d.ram" % (prefix, step)
    if os.path.exists(ram):
        os.remove(ram)
    # as sadc harness/tests/sim/regress.py runs a reference: trace --input @script --print 0 <the script's args> --out PREFIX
    cmd = [exe, "trace", "--input", "@" + script, "--print", "0", *args, "--out", prefix, "--dump-ram-at", str(step)]
    r = subprocess.run(cmd, cwd=sadc, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
    if r.returncode != 0 or not os.path.exists(ram):
        return None, "harness exit %d, no RAM image %s (%s)" % (r.returncode, ram, r.stdout.strip()[-400:])
    hexs = store_of_ram(ram)
    os.remove(ram)                  # 16 MB of the original's RAM: read, never kept
    for ext in (".bin", ".csv", ".obj.bin"):
        if os.path.exists(prefix + ext):
            os.remove(prefix + ext)  # the run's trace outputs: not needed here
    return hexs, "harness %s, savept_ec1 before step %d" % (os.path.basename(exe), step)


def lib_store(key, sadc, gdi, step):
    """libsa1's store before logic step `step` of its strict replay of savept_ec1 (replay_test --dump-ram); None with the
    reason"""
    built = os.path.join(LIB, "build", key, "replay_test" + (".exe" if key.endswith("windows") else ""))
    out = os.path.join(LIB, "build", "sethost", "orig", "lib_" + key)
    os.makedirs(out, exist_ok=True)
    # a copy taken under build/.build.lock (replay_test links libsa1.a statically): the run never holds the build's own file
    # open while another LIB build rewrites it, and a build in progress (a --clean one empties build/<target>) is waited for
    exe = os.path.join(out, os.path.basename(built))
    if not locked_copy(built, exe):
        return None, "no %s (py -3.12 build.py --target %s --test, or tests/build_replay.py --target %s)" % (built, key, key)
    ram = os.path.join(out, "savept_ec1.step%d.world.ram" % step)
    if os.path.exists(ram):
        os.remove(ram)
    cmd = [exe, "--out", out, "--trace", "savept_ec1", "--dump-ram", str(step), sadc]
    if gdi:
        cmd.append(gdi)
    r = subprocess.run(cmd, cwd=LIB, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
    if not os.path.exists(ram):
        return None, "replay_test exit %d, no RAM image %s (%s)" % (r.returncode, ram, r.stdout.strip()[-600:])
    hexs = store_of_ram(ram)
    os.remove(ram)
    return hexs, "replay_test %s, savept_ec1 before step %d (exit %d)" % (key, step, r.returncode)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--target", default="windows", choices=sorted(TARGETS) + ["windows", "all"])
    ap.add_argument("--sadc", default=os.path.join(os.path.dirname(LIB), "sadc"))
    ap.add_argument("--gdi", default=os.environ.get("SA1_TEST_GDI", ""))
    ap.add_argument("--run", action="store_true")
    ap.add_argument("--only", help="run only these cases (comma-separated names; sethost_test --list prints them)")
    ap.add_argument("--lib", help="link this libsa1.a instead of build/<target>/libsa1.a (one target only)")
    ap.add_argument("--verbose", action="store_true")
    ap.add_argument("--orig", action="store_true", help="also compare the store with the original's (see above)")
    ap.add_argument("--orig-step", type=int, default=92, help="--orig: the logic step before which RAM is taken (the touch "
                    "is at step 90)")
    a = ap.parse_args()
    if a.target == "all":
        keys = sorted(TARGETS)
    elif a.target == "windows":
        keys = ["x86_64-windows", "x86-windows"]
    else:
        keys = [a.target]
    if a.lib and len(keys) != 1:
        raise SystemExit("--lib needs one --target")
    rc = 0
    if a.run and a.orig:
        orig, why = orig_store(a.sadc, a.gdi, a.orig_step)
        print("orig store: %s (%s)" % (orig if orig else "none", why))
        for k in keys:
            if not runnable(k):
                continue
            mine, why2 = lib_store(k, a.sadc, a.gdi, a.orig_step)
            print("[%s] libsa1 replay store: %s (%s)" % (k, mine if mine else "none", why2))
            ok = orig is not None and mine is not None and orig == mine
            verdict = "equal" if ok else ("NOT EQUAL" if orig is not None and mine is not None else
                                          "NOT COMPARED (no store from %s: see above; never a pass)" %
                                          ("either" if orig is None and mine is None else
                                           "the original" if orig is None else "libsa1"))
            print("[%s] the store after the touch, the original's and libsa1's: %s" % (k, verdict))
            rc |= not ok
    det = {}
    for k in keys:
        exe = build(k, a.sadc, a.lib)
        if not (a.run and runnable(k)):
            continue
        cmd = [exe]
        if a.only:
            cmd += ["--only", a.only]
        if a.verbose:
            cmd.append("--verbose")
        if a.gdi:
            cmd.append(a.gdi)
        r = subprocess.run(cmd, cwd=LIB, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
        sys.stdout.write(r.stdout)
        print("[%s] sethost_test exit %d" % (k, r.returncode))
        rc |= r.returncode != 0
        for line in r.stdout.splitlines():
            if line.startswith("DETERMINISM_SETHOST"):
                det.setdefault(k, []).extend(line.split())
    if len(det) > 1:
        vals = list(det.values())
        same = all(v == vals[0] for v in vals)
        print("determinism across targets (%s): %s %s" % (", ".join(sorted(det)), "identical" if same else "DIFFERENT",
                                                         "; ".join("%s %s" % (k, " ".join(v)) for k, v in sorted(det.items()))))
        rc |= not same
    sys.exit(1 if rc else 0)


main()
