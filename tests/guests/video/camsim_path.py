# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""Locate the camera simulator for a checkout or a staged viewer rig."""

from pathlib import Path
import sys


def simulator_path(wrapper):
    relative = "candidate/usb-wdm-free/uvc98/uvcsim.py"
    rig = Path(wrapper).resolve().parent
    if rig.parts[-3:-1] == ("tests", "guests"):
        history = rig.parents[2] / "scripts" / "arrival"
        if (history / "candidate_history.py").is_file():
            sys.dont_write_bytecode = True
            if str(history) not in sys.path:
                sys.path.insert(0, str(history))
            from candidate_history import simulator_file
            return simulator_file(relative)
    staged = rig.parent / "UVCSIM.PY"
    if staged.is_file():
        return staged
    # Older staged rigs may already have the model in their package layout.
    legacy_root = rig.parents[2] if rig.parts[-3:-1] == ("tests", "guests") else rig.parent
    legacy = legacy_root / relative
    return legacy if legacy.is_file() else staged
