# scripts/arrival-audio

The arrivals of the merged audio core (design record 0017, sections 4, 5 and 10; roadmap tasks 7.1, 7.3, 7.4, 7.6 and 7.8).

| File | What it is |
|---|---|
| `captured-sets.json` | The captured descriptor sets that come in (question 356): each blob of usb-wdm-free at `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b` with its size, its SHA-256 and its hex file under `tests/host/captured` |
| `audio-files.json` | The plan of the candidate `candidate/usb-wdm-free/audio-tests`: seven host tests, each with its line count and the SHA-256 of its blob |
| `candidate-rewrites.json` | The one line of that candidate rewritten on arrival (a date) |
| `audio-ranges.json` | The range map of the core's files and their tests: every line of every candidate file it names, once, placed or left out with its class and place; the renames; the edits, each pinned and with its reason |
| `engine-files.json` | The plan of the candidate `candidate/winusb-1.4-pre/audio`: WINUSB 1.4-pre's engine and synthesizer, each file with its path there, its line count and its SHA-256, and the ranges of `aeng.c` that question 213 holds, each with the SHA-1 of its text |
| `engine-ranges.json` | The second range map: that candidate into `src/class/audio` (`rdcuauen.c`, `rdcuauen.h`, `rdcuausy.c`, `rdcuaust.h`, `rdcuausr.h`), in the first map's form |
| `usbwin13/arrival.json` | USBWIN 1.3's sound bridge consumer and wire declarations in `usbwin13`, with source and candidate hashes, blob IDs and range pins (record 0105, section 9) |
| `HELD.tsv` | The current held ranges after the consumer arrival. The original held rows and engine candidate remain pinned in local Git history. |
| `audio_arrival.py` | The makers and the checks; it imports `scripts/arrival-test-uac1/uac1_arrival.py`'s own pins, ranges, edits and renames |

From the repository's root, with a clone of usb-wdm-free (`--source-repo` or `RDCU_WDMFREE`), only read, with git at the commit: `make`, `make-src`, `check`, `report`, `self-test`. The WINUSB 1.4-pre engine is checked against its local snapshot manifest.

The first map also has `fact_comparison` (record 0050, section 17): the
WINUSB 1.4-pre 3.0 and BADD ranges, each with its comparison and pin, and
contiguous pinned regions of the authored `rdcuaud3.c`, `rdcuaud3.h` and
`rdcuauv3.c`. No source body is reproduced. `check` holds every region to
its SHA-1 and coverage. The original WINUSB hashes remain in the map.
`make-src` leaves these authored files alone. The self-test checks altered authored bytes,
missing coverage, overlapping regions and a region without its reason.
