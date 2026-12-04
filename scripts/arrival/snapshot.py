"""Verify checkout manifests and the local Git blobs of historical arrivals.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""
from collections import Counter
import csv
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys

sys.dont_write_bytecode = True
from candidate_history import SNAPSHOT, candidate_blobs, candidate_bytes, git

ROOT = Path(__file__).resolve().parents[2]
CANDIDATE_ROOTS = ("candidate/usbnt", "candidate/winusb-1.4-pre", "candidate/xhci98")
CORE_MANIFESTS = ("src/basic/cdrom/ARRIVAL-cdrom.tsv", "src/basic/hid/ARRIVAL-hid.tsv")
# Inventory of historical source-to-destination rows, including candidate arrivals.
HISTORICAL_ROW_COUNTS = {
    "WINUSB 1.2": 4,
    "WINUSB 1.4 NT line (1.3 snapshot)": 13,
    "WINUSB 1.4-pre": 41,
    "xHCI98 3.6.0.0": 17,
    "usb-wdm-free 0.1.12": 1,
}


def blob_id(raw):
    return hashlib.sha1(b"blob %d\0" % len(raw) + raw).hexdigest()


def rows(path):
    name = path.relative_to(ROOT).as_posix()
    if name.startswith("candidate/"):
        lines = candidate_bytes(name).decode("ascii").splitlines()
        return list(csv.DictReader(lines, delimiter="\t"))
    with path.open(encoding="ascii", newline="") as stream:
        return list(csv.DictReader(stream, delimiter="\t"))


def evidence_fields(row):
    for key, size in (("source_blob_sha1", 40), ("source_sha256", 64)):
        for digest in row[key].split("; "):
            if digest != "-" and not re.fullmatch("[0-9a-f]{%d}" % size, digest):
                raise ValueError("invalid " + key)
    if not row["source_snapshot"] or re.search(r"\b[0-9a-f]{40}\b|https?://", row["source_snapshot"]):
        raise ValueError("expected a snapshot name")


def check_manifest(path, expected=None, *, blob_column="arrived_blob_sha1"):
    entries = rows(path)
    seen = set()
    for row in entries:
        name = row["file_here"]
        if name in seen:
            raise ValueError("duplicate entry: " + name)
        seen.add(name)
        evidence_fields(row)
        if expected is not None:
            item = expected[name]
            if (row["source_snapshot"], row["source_path"]) != item[:2]:
                raise ValueError("source differs from plan: " + name)
            if item[2] and row["source_sha256"] != item[2]:
                raise ValueError("source SHA-256 differs from plan: " + name)
        historical = name.startswith("candidate/")
        raw = (candidate_bytes(name, row[blob_column]) if historical
               else (ROOT / name).read_bytes())
        location = "historical" if historical else "checkout"
        if hashlib.sha256(raw).hexdigest() != row["sha256_here"]:
            raise ValueError(location + " SHA-256 differs: " + name)
        lf = raw.replace(b"\r\n", b"\n")
        if blob_id(lf) != row[blob_column]:
            raise ValueError(location + " blob differs: " + name)
        if historical:
            for original in {raw, lf}:
                sha = hashlib.sha256(original).hexdigest()
                blob = blob_id(original)
                if sha == row["source_sha256"] or blob == row["source_blob_sha1"]:
                    if (sha, blob) != (row["source_sha256"], row["source_blob_sha1"]):
                        raise ValueError("original digests disagree: " + name)
                    break
    if not seen or expected is not None and seen != expected.keys():
        raise ValueError("manifest coverage differs: " + str(path.relative_to(ROOT)))
    print("snapshot manifest: %s, %d files" % (path.relative_to(ROOT), len(seen)))
    return seen


def check_plan(path):
    try:
        plan = json.loads(Path(path).read_text(encoding="ascii"))
        expected = {
            plan["dest"] + "/" + item.get("dest", item.get("name", item["source"])):
            (plan["source_snapshot"], plan.get("source_prefix", "") + item["source"], item.get("sha256"))
            for item in plan["files"]
        }
        if len(expected) != plan.get("count", len(plan["files"])):
            raise ValueError("duplicate or missing plan paths")
        check_manifest(ROOT / plan["manifest"], expected)
    except (ValueError, OSError, KeyError, subprocess.CalledProcessError) as error:
        print("FAIL " + str(error))
        return 1
    return 0


def check_historical(name, sha256, blob):
    if not re.fullmatch(r"[0-9a-f]{40}", blob):
        raise ValueError("invalid arrived blob: " + name)
    raw = subprocess.check_output(
        ["git", "--no-lazy-fetch", "cat-file", "blob", blob], cwd=ROOT)
    raw_crlf = raw.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
    if hashlib.sha256(raw_crlf).hexdigest() != sha256 or blob_id(raw) != blob:
        raise ValueError("historical SHA-256 or blob differs: " + name)


# The pre-squash history that the historical arrivals were committed in. A
# clone of the squashed release does not carry it; the maintainers keep it on
# this ref (git fetch <repository> refs/arrival/fd-history:refs/arrival/fd-history).
ARRIVAL_HISTORY_REF = "refs/arrival/fd-history"


def historical_paths(paths):
    # Check the original snapshot, the arrivals committed after it (on the
    # history ref) and the current tree.
    try:
        subprocess.check_output(["git", "--no-lazy-fetch", "rev-parse", "--verify", "-q",
                                 ARRIVAL_HISTORY_REF + "^{commit}"], cwd=ROOT)
    except subprocess.CalledProcessError:
        raise ValueError("the arrival history ref %s is missing from this clone. Fetch it: "
                         "git fetch <repository> %s:%s"
                         % (ARRIVAL_HISTORY_REF, ARRIVAL_HISTORY_REF, ARRIVAL_HISTORY_REF)) from None
    changes = git(SNAPSHOT, "log", "-m", "--format=", "--raw", "--no-abbrev",
                  "--no-renames", SNAPSHOT, "HEAD", ARRIVAL_HISTORY_REF, "--", *sorted(paths))
    return {(name, blob) for line in changes.decode("ascii").splitlines() if line
            for info, name in [line.split("\t", 1)] for blob in info.split()[2:4]}


def main():
    try:
        prefixes = tuple(root + "/" for root in CANDIDATE_ROOTS)
        files = sorted(name for name in candidate_blobs() if name.startswith(prefixes))
        candidates = set()
        for name in files:
            if Path(name).name == "ARRIVAL.tsv":
                names = check_manifest(ROOT / name)
                if candidates & names:
                    raise ValueError("candidate listed in two manifests: " + name)
                candidates.update(names)
        tracked = {name for name in files
                   if Path(name).name not in {"README.md", "ARRIVAL.tsv", "HELD.tsv"}}
        if candidates != tracked:
            raise ValueError("candidate manifest coverage differs: " +
                             ", ".join(sorted(candidates ^ tracked)))
        for path in CORE_MANIFESTS:
            check_manifest(ROOT / path, blob_column="blob_sha1_here")
        evidence = rows(ROOT / "docs" / "arrival-evidence.tsv")
        counts = Counter(row["source_snapshot"] for row in evidence)
        for snapshot in sorted(counts.keys() | HISTORICAL_ROW_COUNTS.keys()):
            expected = HISTORICAL_ROW_COUNTS.get(snapshot, 0)
            if counts[snapshot] != expected:
                raise ValueError("%s: expected %d historical rows, found %d" %
                                 (snapshot, expected, counts[snapshot]))
        paths = historical_paths({row["arrival_path"] for row in evidence})
        seen = set()
        for row in evidence:
            evidence_fields(row)
            key = (row["source_snapshot"], row["source_path"], row["destination"],
                   row["arrived_blob_sha1"])
            if key in seen:
                raise ValueError("duplicate arrival evidence: " + str(key))
            seen.add(key)
            if (row["arrival_path"], row["arrived_blob_sha1"]) not in paths:
                raise ValueError("blob not found at arrival path %s in local arrival history. "
                                 "Check that the full snapshot history is available."
                                 % row["arrival_path"])
            check_historical(row["arrival_path"], row["arrived_crlf_sha256"], row["arrived_blob_sha1"])
        print("local historical arrivals: %d rows" % len(evidence))
    except (ValueError, KeyError, OSError, subprocess.CalledProcessError) as error:
        print("FAIL " + str(error))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
