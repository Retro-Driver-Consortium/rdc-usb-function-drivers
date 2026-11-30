# scripts/arrival-test-uac1

The arrival of usb-wdm-free's `uac1` into the test set (design record 0015, section 5; roadmap task 0.12): the unadapted candidate `candidate/usb-wdm-free/audio`, and the driver and its host test made from it.

| File | What it is |
|---|---|
| `uac1-files.json` | The plan of the candidate: the 35 files of record 0015, section 5.2, at usb-wdm-free's commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`, each with its line count and the SHA-256 of its blob, as the record gives them |
| `candidate-rewrites.json` | The 17 lines of the candidate rewritten on arrival (a date; roadmap question 250), each with its line, the SHA-1 of the source line, the line as it arrives and its reason |
| `uac1-ranges.json` | The range map: every line of every candidate file once, in a file under `src/test/audio` or in `tests/host/rdcuuac1t.c`, or left out with its class and place (`uac1/build.cmd`, `uac1/test.cmd`); two renames, applied by word (the settings' names, the output's); 73 edits, each pinned and with its reason |
| `uac1_arrival.py` | The check and the two makers; Python's standard library only, none of rdc-usb-core's tools: the files are C, C++, an INF, a resource script and command scripts, so a destination must equal the text the map builds line for line, comments included |

From the repository's root, with a clone of usb-wdm-free beside it (or named by `--source-repo` or the environment variable `RDCU_WDMFREE`), which is only read, with git at the commit:

```
python scripts/arrival-test-uac1/uac1_arrival.py self-test
python scripts/arrival-test-uac1/uac1_arrival.py check
python scripts/arrival-test-uac1/uac1_arrival.py report
python scripts/arrival-test-uac1/uac1_arrival.py make
python scripts/arrival-test-uac1/uac1_arrival.py make-src
```

`check` compares the candidate with its source blobs (their SHA-256, line counts and every line, CRLF read as LF and the listed lines rewritten), runs the range map (every line placed once, every pin matching) and compares each destination with the text the map builds. `make` writes the candidate and its manifest, `make-src` every destination. A change to a file of `src/test/audio` is made by an edit of the map and `make-src`. The provenance rows are in `docs/legal-provenance.md`.
