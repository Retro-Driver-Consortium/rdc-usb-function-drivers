# scripts/arrival-pads

The arrival of usb-wdm-free's `xpad98` as the game pad driver (design record 0018, section 3; roadmap task 11.1), by the method of `scripts/arrival-test-uac1`: the unadapted candidate `candidate/usb-wdm-free/hid`, and the files made from it.

| File | What it is |
|---|---|
| `pads-files.json` | The plan of the candidate: the 25 files of record 0018, section 2, at usb-wdm-free's commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`, each with its line count and the SHA-256 of its blob |
| `candidate-rewrites.json` | The 12 lines of the candidate rewritten on arrival (a date), each with its line, the SHA-1 of the source line, the line as it arrives and its reason |
| `pads-ranges.json` | The range map: every line of every candidate file once, in a file under `src/manufacturer/gamepad/rdcupad`, `tests/host`, `tests/pads` or `scripts`, or left out with its class and place; 31 renames; 83 edits, each pinned and with its reason |
| `pads_arrival.py` | The check and the two makers; Python's standard library only |

From the repository's root, with a clone of usb-wdm-free beside it (or named by `--source-repo` or `RDCU_WDMFREE`), which is only read, with git at the commit:

```
python scripts/arrival-pads/pads_arrival.py self-test
python scripts/arrival-pads/pads_arrival.py check
python scripts/arrival-pads/pads_arrival.py report
python scripts/arrival-pads/pads_arrival.py make
python scripts/arrival-pads/pads_arrival.py make-src
```

A change to a file it makes is made by an edit of the map and `make-src`. The provenance rows are in `docs/legal-provenance.md`.
