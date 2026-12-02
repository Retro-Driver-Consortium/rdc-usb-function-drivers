# 0073 - Direct shared-file edits and arrival evidence

**Status. Decided by the maintainers.**

## Shared files

The maintainers retired the fragment workflow. Branches edit the shared
files directly. The eight outstanding fragments were gathered into the six
shared files first. The lists check reads the shared files.

## Arrival checks

The WINUSB 1.4, WINUSB 1.2, NT-line, WINusb and xHCI98 arrivals use a named
snapshot and each arrived file's SHA-256 and Git blob ID
(maintainers: "Snapshot + hashes everywhere"; "Only our own lineage").
No public upstream commit is pinned for those arrivals. The candidate,
HID and CD/DVD manifest checks read files in this tree. The HID and CD/DVD
manifests record the current checkout SHA-256 and normalized Git blob ID.
Update both values with any change to a file they list. The per-file arrival
evidence records the original arrived bytes using local Git blobs. The
snapshot checker also checks the historical row count for each source
snapshot. Update the inventory count when adding historical rows.
After a release squash, verify each recorded arrival path and blob in
the ancestry of the retained candidate snapshot. The build guide lists
the required Git objects. Check a squashed checkout with and without
the retained history.
The live range and correspondence checks use local candidates. The storage, HID, touchpad and
CD/DVD source comparisons are retired. Third-party pins and arrival
checks follow dev. Record 0051 still governs repository independence.

The source-only WINUSB audio vectors are historical. The usb-wdm-free
capture, headset and level replays use the pinned inputs.

## Checks

Run the lists and suites checks, the snapshot and local arrival checks,
their self-tests and the build where the kits are available. Change a
listed HID or CD/DVD file in a scratch copy and verify that the manifest
check rejects the change. Search for upstream pins and retired source
and fragment dependencies.

[Build-host readings](../testing/direct-shared-edits-and-arrival-evidence.md).
