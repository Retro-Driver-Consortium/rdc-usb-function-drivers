# scripts/arrival-uvc98

The arrival of the unadapted candidate `candidate/usb-wdm-free/uvc98` (record 0003, section 3.1; record 0017, section 2; roadmap task 8.2): usb-wdm-free's `src/video/uvc98` at commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`.

| File | What it is |
|---|---|
| `uvc98-files.json` | The plan of the candidate: the 51 files that come, each with its path in the source folder, its line count and the SHA-256 of its blob; what is not brought, and why |
| `comment-rewrites.json` | The seven comment lines that carried a date, each with its line, the SHA-1 of its source line and its reason; `pin` sets the SHA-1s from the source, so none is typed by hand |
| `uvc98_arrival.py` | The maker and the check; Python's standard library only |
| `flow-ranges.json` | The range map of the webcam front end's request policy (record 0044, sections 14 and 15): `uvcown.h`, `uvcflow.h`, `uvcown.c` and `uvcflow.c` into `src/class/video/rdcuvdfl.h` and `rdcuvdfl.c`, and `owntest.c` and `flowtest.c` into `tests/host/rdcuvdto.c` and `rdcuvdtr.c`; every line placed, each edit pinned and with its reason |
| `uvc98_flow.py` | That map's pin, maker, check, report and self-test, on `scripts/arrival-test-uac1/uac1_arrival.py`'s map code; its check also holds the policy to no include but `rdcuvdfl.h` and no call of the C library |

From the repository's root, with a clone of usb-wdm-free (`--source-repo` or the environment variable `RDCU_WDMFREE`), which is only read:

```
python scripts/arrival-uvc98/uvc98_arrival.py survey   --source-repo <usb-wdm-free>
python scripts/arrival-uvc98/uvc98_arrival.py plan     --source-repo <usb-wdm-free>
python scripts/arrival-uvc98/uvc98_arrival.py pin      --source-repo <usb-wdm-free>
python scripts/arrival-uvc98/uvc98_arrival.py make     --source-repo <usb-wdm-free>
python scripts/arrival-uvc98/uvc98_arrival.py check    --source-repo <usb-wdm-free>
python scripts/arrival-uvc98/uvc98_arrival.py self-test
python scripts/arrival-uvc98/uvc98_arrival.py show <file> <first line> <last line>
python scripts/arrival-uvc98/uvc98_arrival.py crlf <file>...
```

`survey` prints every file of the source folder with its line count, SHA-256 and notices, and the lines that carry a date or a byte outside ASCII, for the plan. `plan` writes the plan of the files record 0003, section 3.1, brings and this repository does not write anew. `make` writes each file with CRLF and the listed lines rewritten, and writes `ARRIVAL.tsv`; `check` compares every file with its source blob less the listed lines and holds the manifest to the plan. `self-test` runs the maker's cases on text held in memory, among them a rewrite whose pin does not match, and `crlf` keeps the arrival's own text files at CRLF where an editor wrote LF. The check also holds the CamCheck arrival commit's blob to the pinned source blob (record 0075). A change to a candidate file is made by an entry of `comment-rewrites.json` and again `make`; a change to the set of files is a change of `is_brought` in the maker, then `plan` and `make`. The candidate's README and this file are kept at CRLF by `crlf`.

The request policy's map, from the repository's root, with no source clone needed (it reads the candidate):

```
python scripts/arrival-uvc98/uvc98_flow.py check
python scripts/arrival-uvc98/uvc98_flow.py self-test
python scripts/arrival-uvc98/uvc98_flow.py report
python scripts/arrival-uvc98/uvc98_flow.py pin
python scripts/arrival-uvc98/uvc98_flow.py make-src
```

A change to `rdcuvdfl.c`, `rdcuvdfl.h`, `rdcuvdto.c` or `rdcuvdtr.c` is made as an edit of `flow-ranges.json`, then `pin` (which sets each pin from the candidate, so none is typed by hand) and `make-src`.
