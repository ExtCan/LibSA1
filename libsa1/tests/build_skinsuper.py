#!/usr/bin/env python3
"""Build and run tests/skinsuper_test.c (1.0.0-beta2's beta 1c part, lane b2-1c-super: Super Sonic on a skin from files; sadc
build/research/plan100b2/1c/section.md 7 SS1-SS8, docs/research/gsa1_100_skins.md 3.12) against a snapshot of build/<target>/libsa1.a and its headers,
with the same options and rules as tests/build_board.py (whose code it uses). The test includes tests/mdlfile_build.c (models built from numbers and from
Sonic's own Dreamcast models read out of a world's memory at run time, in memory only):

    py -3.12 tests/build_skinsuper.py [--target x86_64-windows|x86-windows|x86_64-linux|windows|all] [--run] [--gdi GDI] [--debug] [--no-snapshot] [--timeout S]

The "DETERMINISM" lines of the two Windows targets must be equal (x86 = x64). SKINSUPER_ONLY=ss0,ss6,run,rulea,hidden,ss5 runs a part. LIB/build.py --test does
not run it (gsa1_100_skins.md SK7): name it in a gate.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_board  # noqa: E402

if __name__ == "__main__":
    sys.exit(build_board.main("skinsuper_test"))