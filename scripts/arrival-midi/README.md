# scripts/arrival-midi

The arrival of usb-wdm-free's `usbmidi` pure parts as the MIDI 1.0 core (design record 0020, section 2; roadmap task 7.9): the unadapted candidate `candidate/usb-wdm-free/midi`, and the files made from it.

| File | What it is |
|---|---|
| `midi-files.json` | The plan of the candidate: nine files at usb-wdm-free's commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`, each with its line count and the SHA-256 of its blob; the last three, `usbmidi.cpp`, `usbmidi.rc` and `usbmidi.inf`, the WDM front end's (record 0020, section 7.1) |
| `candidate-rewrites.json` | The fourteen lines rewritten on arrival, each with its line, the SHA-1 of the source line, the line as it arrives and its reason |
| `midi-ranges.json` | The range map: every line of every candidate file once, in `src/class/midi` or `tests/host/rdcumdtp.c`, or left out with its class and place; four renames; the edits, each pinned and with its reason |
| `midi_arrival.py` | The check and the two makers, the method and code of `scripts/arrival-test-uac1/uac1_arrival.py` on these files; Python's standard library only |

From the repository's root, with a clone of usb-wdm-free beside it (or named by `--source-repo` or the environment variable `RDCU_WDMFREE`), which is only read, with git at the commit:

```
python scripts/arrival-midi/midi_arrival.py self-test
python scripts/arrival-midi/midi_arrival.py check
python scripts/arrival-midi/midi_arrival.py report
python scripts/arrival-midi/midi_arrival.py make
python scripts/arrival-midi/midi_arrival.py make-src
```

A change to `rdcumdco.h`, `rdcumdpk.c`, `rdcumdds.c` or `rdcumdtp.c` is made as an edit of the map, then `make-src`. The engine (`rdcumden.c`, `rdcumden.h`) and its test are written here and are not in the map, nor is the WDM front end (`rdcumdwd.cpp`, `rdcumdwg.c` and `.h`, `rdcumidi.rc`, `rdcumidi.inf`), written after the candidate's last three files.

## USB MIDI 2.0 from WINUSB 1.4-pre

ump-ranges.json and ump_arrival.py place only the UMP source ranges of
record 0050, section 16. ARRIVAL.tsv under candidate/winusb-1.4-pre/midi
pins the original paths and hashes, the ranges taken and candidate hashes.
The complete candidate coverage and the codec's renames and edits use
midi_arrival.py's Map. Each engine body is a pinned replacement region;
its reason records the contract, ring, bounds or ownership adaptation.
Support regions written here are checked too. No MIDI 1.0 path arrives.

```
python scripts/arrival-midi/ump_arrival.py check
python scripts/arrival-midi/ump_arrival.py self-test
```

The check verifies the local candidate hashes and destinations. The self-test alters every destination in memory and must catch
each one. Keep edits in ump-ranges.json consistent with their destination;
the check refuses an unmapped difference.
