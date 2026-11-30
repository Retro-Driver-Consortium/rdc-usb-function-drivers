# scripts/arrival-serial

The arrival of usb-wdm-free's `usbcom` (design record 0013, sections 2 and 15): the unadapted candidate `candidate/usb-wdm-free/usbcom`, and its pure part, bridge modules and vectors taken into `src/class/serial`, `src/manufacturer/serial` and `tests/host`.

| File | What it is |
|---|---|
| `candidate-usbcom.json` | The plan of the candidate: the 19 files at commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`, each with its line count, the SHA-256 of its blob and its notices |
| `comment-rewrites.json` | The 22 comment and docstring lines of the candidate rewritten on arrival (a date), each with its line, the SHA-1 of the source line, the line as it arrives and its reason (the source line itself is not repeated) |
| `serial-ranges.json` | The range map of `acmcore.c`, `acmcore.h`, `chipcore.c`, `chipcore.h`, `ftdibaud.c` and `ucif.h`: every line in a file under `src` or left out with its class and place; the edits, each pinned and with its reason |
| `serial-test-ranges.json` | The range map of `acmhost.c` into `tests/host/rdcusrtv.c`, a map of its own (record 0013, section 15.1) |
| `serial-engine-map.json` | The correspondence map: every function of `ucio.c`, `usbcom.c` and `usbcomv.c` placed once, as what carries it here (record 0013, section 16) |
| `renames-serial.json` | The rename map, empty |
| `serial_arrival.py` | The check: loads this repository's shared tools from `scripts/arrival` and `scripts/arrival-usbnt` (record 0051) |

From the repository's root, with a read-only clone of usb-wdm-free beside it (or named by `--source-repo` or `RDCU_WDMFREE`):

```
python scripts/arrival-serial/serial_arrival.py self-test
python scripts/arrival-serial/serial_arrival.py check
python scripts/arrival-serial/serial_arrival.py report
python scripts/arrival-serial/serial_arrival.py make
python scripts/arrival-serial/serial_arrival.py make-src src/class/serial/rdcusrch.c
```

`check` compares the candidate's lines with the source's but for the listed rewrites, and its C files' code tokens; runs the source part of both maps (every line placed once, every pin and edit matching); and compares each destination by C tokens with comments removed, holding it to the text rule (ASCII, CRLF). `make` writes the candidate and its manifest; `make-src` writes a destination from the maps, its comments and its spacing then free to change and its code tokens not. The provenance rows are in `docs/legal-provenance.md`.
