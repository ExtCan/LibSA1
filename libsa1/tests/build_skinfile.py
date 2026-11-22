#!/usr/bin/env python3
"""Build and run tests/skinfile_test.c (1.0.0-beta1b lane r1b-lib: skins from files, SA1_API_SKIN_FILE; sadc docs/research/gsa1_100_skins.md 6 SF1-SF13, SP2, LIB-K)
against a snapshot of build/<target>/libsa1.a and its headers - the same options and rules as tests/build_board.py (whose code it uses). The test includes
tests/mdlfile_build.c (lane r1b-fmt's builder of model files from numbers):

    py -3.12 tests/build_skinfile.py [--target x86_64-windows|x86-windows|x86_64-linux|windows|all] [--run] [--gdi GDI] [--debug] [--no-snapshot] [--timeout S]

The "DETERMINISM" lines of the two Windows targets must be equal. LIB/build.py --test does not run it (gsa1_100_skins.md SK7): name it in a gate.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_board  # noqa: E402

if __name__ == "__main__":
    sys.exit(build_board.main("skinfile_test"))
