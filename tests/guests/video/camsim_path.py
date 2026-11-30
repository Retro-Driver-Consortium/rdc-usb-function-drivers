# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""Locate the candidate camera model from a viewer rig script."""

from pathlib import Path


def candidate_path(wrapper):
    relative = "candidate/usb-wdm-free/uvc98/uvcsim.py"
    rig = Path(wrapper).resolve().parent
    if rig.parts[-3:-1] == ("tests", "guests"):
        return rig.parents[2] / relative
    return rig.parent / relative
