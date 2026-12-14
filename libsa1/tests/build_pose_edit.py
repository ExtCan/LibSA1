#!/usr/bin/env python3
"""Build and run tests/pose_edit_test.c (1.0.0-beta2 lane b2-pose: the pose edit layer, SA1_API_POSE_EDIT; sadc docs/research/gsa1_100_photo.md
4.14, 6.9, 10 PE1-PE7) against a snapshot of build/<target>/libsa1.a and its headers - the same options and rules as tests/build_board.py (whose
code it uses):

    py -3.12 tests/build_pose_edit.py [--target x86_64-windows|x86-windows|x86_64-linux|windows|all] [--run] [--gdi GDI] [--debug] [--no-snapshot]
                                      [--timeout S] [-- --only PE1,PE3,...]

The "DETERMINISM" lines of the two Windows targets must be equal. PE8 (the whole figure turns) came with the repair fix-b2-pose;
PE9 (the parts drawn in a node's place turn with that node) with the fourth relaunch of b2-pose; PE10 (the parts in a node's place
through the writer, a begin's failed allocations) with the second repair fix-b2-pose.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_board  # noqa: E402

if __name__ == "__main__":
    sys.exit(build_board.main("pose_edit_test"))