#!/usr/bin/env python3
"""Build and run tests/skin_folder_check.c, OF (1.0.0-beta1b lane r1b-lib; sadc docs/research/gsa1_100_skins.md 6 "OF, OFP, OFM"): the skins-from-files check of a
skin folder read in place (as bytes, nothing written, program files never opened). There is no default folder:

    py -3.12 tests/build_skin_folder.py --run --gdi GDI [--target x86_64-windows] -- --folder DIR

It builds against a snapshot of build/<target>/libsa1.a as tests/build_board.py does (whose code it uses). What it prints is evidence, never an expected value.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_board  # noqa: E402

if __name__ == "__main__":
    sys.exit(build_board.main("skin_folder_check"))
