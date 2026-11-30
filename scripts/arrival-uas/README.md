# uas arrival

From the repository root, run
`python scripts/arrival-uas/uas_arrival.py check` to verify the local
arrival. Use `self-test` for the checker's self-test. Use `make-src` to write map destinations and `report` to show placement.

The range check uses the tracked xHCI98 candidate and the shared `scripts/arrival-usbnt/ranges.py` helper. The engine correspondence is also checked.

[Legal provenance](../../docs/legal-provenance.md) explains the snapshot
and per-file evidence.
