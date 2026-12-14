#!/usr/bin/env python3
"""Build and run tests/skinparts_test.c (1.0.0-beta2's beta 1c part, lane b2-1c-parts: the upgrade pieces, the aura file and the quills on a skin from files,
src/sa1_skin_parts.h; sadc build/research/plan100b2/1c/section.md 7 SF14-SF16) against a snapshot of build/<target>/libsa1.a and its headers - the same
options and rules as tests/build_board.py (whose code it uses). The test includes tests/mdlfile_build.c (lane r1b-fmt's builder of model files from numbers):

    py -3.12 tests/build_skinparts.py [--target x86_64-windows|x86-windows|x86_64-linux|windows|all] [--run] [--gdi GDI] [--debug] [--no-snapshot] [--timeout S]
                                      [-- --part-a]

"-- --part-a" runs only part A (the load and the game's own output, no worn skin). The "DETERMINISM" lines of the two Windows targets must be equal.
LIB/build.py --test does not run it: name it in a gate.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_board  # noqa: E402

if __name__ == "__main__":
    sys.exit(build_board.main("skinparts_test"))
