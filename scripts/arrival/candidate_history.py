"""Read the candidate files retained in local Git history.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""
from functools import lru_cache
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[2]
# The tree immediately before the candidate removal.
SNAPSHOT = "39f5a0cf1a979ec1a4601d70a5a31a2d3022bd1e"


def git(object_name, *args):
    try:
        return subprocess.check_output(["git", "--no-lazy-fetch", *args],
                                       cwd=ROOT, stderr=subprocess.PIPE)
    except subprocess.CalledProcessError:
        raise SystemExit("Cannot read candidate history at %s. "
                         "Use a checkout with the local Git history and blobs for %s."
                         % (object_name, SNAPSHOT)) from None


@lru_cache(maxsize=1)
def candidate_blobs():
    records = git(SNAPSHOT + "^{tree}", "ls-tree", "-r", "-z",
                  SNAPSHOT, "--", "candidate").split(b"\0")
    entries = {}
    for record in filter(None, records):
        info, name = record.decode("ascii").split("\t", 1)
        entries[name] = info.split()[2]
    return entries


def blob_at(name, expected_blob=None):
    blob = candidate_blobs().get(name)
    if blob is None:
        raise FileNotFoundError("candidate path missing from historical tree: " + name)
    if expected_blob is not None and blob != expected_blob:
        raise ValueError("candidate blob differs from arrival manifest: " + name)
    return blob


def candidate_bytes(name, expected_blob=None):
    raw = git(SNAPSHOT + ":" + name, "cat-file", "blob", blob_at(name, expected_blob))
    # Existing checkout digests and range checks use the CRLF representation.
    return raw.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")


def simulator_file(name):
    """Materialize a simulator for callers that run it as a separate process."""
    path = ROOT / "out" / "arrival" / SNAPSHOT / name.split("/", 1)[1]
    raw = candidate_bytes(name)
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.is_file() and path.read_bytes() == raw:
        return path
    with TemporaryDirectory(dir=path.parent) as temp:
        pending = Path(temp) / path.name
        pending.write_bytes(raw)
        try:
            os.replace(pending, path)
        except PermissionError:
            # Another rig may have installed the same bytes and opened the file.
            if not path.is_file() or path.read_bytes() != raw:
                raise
    return path
