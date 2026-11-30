# scripts/arrival-prn

The arrival of usb-wdm-free's `usbprn` pure parts as the printer core's first files (design record 0040, section 2; roadmap task 11.1): the unadapted candidate `candidate/usb-wdm-free/usbprn`, and the files made from it.

| File | What it is |
|---|---|
| `prn-files.json` | The plan of the candidate: six files at usb-wdm-free's commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`, each with its line count, the SHA-256 of its blob and its notices |
| `candidate-rewrites.json` | The comment lines rewritten on arrival: none |
| `prn-ranges.json` | The range map: every line of every candidate file once, in `src/class/printer` or `tests/host/rdcuprtp.c`, or left out with its class and place; four renames; the edits, each pinned and with its reason |
| `prn_arrival.py` | The check and the two makers, the method and code of `scripts/arrival-midi/midi_arrival.py` on these files; Python's standard library only |

From the repository's root, with a clone of usb-wdm-free beside it (or named by `--source-repo` or the environment variable `RDCU_WDMFREE`), which is only read, with git at the commit:

```
python scripts/arrival-prn/prn_arrival.py self-test
python scripts/arrival-prn/prn_arrival.py check
python scripts/arrival-prn/prn_arrival.py report
python scripts/arrival-prn/prn_arrival.py make
python scripts/arrival-prn/prn_arrival.py make-src
```

A change to `rdcuprco.h`, `rdcuprco.c` or `rdcuprtp.c` is made as an edit of the map, then `make-src`.
