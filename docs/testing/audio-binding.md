# The audio binding, on the build host

The binding of record 0050, section 14, step 3 (section 18): `rdcuaud.inf`'s 1.0 class line `USB\Class_01&SubClass_01&Prot_00` and its `[Models.NTx86.6.0]` and `[Models.NTamd64.6.0]` decorations, `scripts/check-midinf.py` over `rdcumidi.inf`, `rdcuaud.inf` and `rdcumidm.inf`, and `rdcumidm.inf`'s row moved to `rdcuaud.sys` (record 0050, sections 4.3, 4.4 and 10; questions 1210 to 1214).

- `scripts/check-midinf.py --self-test` over the three INFs: 51 checks, no failures, and 22 of 22 altered copies caught (the MIDI INF's three, the audio INF's six, the maker INF's thirteen).
- The three INFs and the other files of the change held to the text rule, ASCII with CRLF and no control byte other than TAB, by `check-text.ps1`.
- `check-lists.ps1` passes; `build-midi.ps1` and `build-aufe.ps1` build both images within their import lists and the Windows 98 first edition and Second Edition lists, `build-aufe.ps1` copying `rdcumidm.inf` beside the x86 image and stamping the DriverVer date of each INF it copies, as `build-midi.ps1` stamps `rdcumidi.inf`.

Host checks and the builds only; not read in a guest (task 7.12-R).

At the time of the merge with the UMP and storage work, the audio INFs wrote the no-clobber `RdcUsbMidiUmp` DWORD 0 in the shared `[AudioSupport]` section. The merge had these build-host readings:

- `python scripts/check-midinf.py --self-test`: 57 checks, no failures; 30 of 30 altered copies caught, including both MIDI default copies, both audio default copies and a missing `[AudioSupport]` reference in each of the four audio install sections.
- `python scripts/check-settings.py --self-test`: `check-settings self-test: ok`; the repository settings check also exits 0.
- `check-text.ps1`: 1113 files, all ASCII with CRLF. `check-lists.ps1`: 64 ticked tasks, every summary sentence agrees, each roadmap task number once.
- `python scripts/check-msinf.py --self-test`: 33 checks, no failures; 18 of 18 altered copies caught.

Then `scripts/test-urbad.ps1` (the URB adapter suites with the step 6 altered copy that never selects an unfilled interface again, record 0050, section 19): 97 of 97, 116 of 116, 12 of 12 and 16 of 16 altered copies caught, the step 6 copy among the MIDI front end glue's 16; and `build-aufe.ps1` and `build-midi.ps1` again: both images within their import lists and both Windows 98 floors, every copied INF stamped with the placeholder DriverVer date. Single runs; host checks and the builds only; not read in a guest.

The three driver INFs now write the zero default for `RdcUsbMidiUmp` in `[Settings9x]` as four zero bytes and in `[SettingsNT]` as a DWORD. Each install references its system's section (record 0050, section 18.2).

- `python scripts/check-midinf.py --self-test` and the equivalent isolated `build.ps1` step each passed 99 checks and caught all 47 altered copies.
- `build-aufe.ps1` built x86 and amd64 within their import lists, with the x86 image also passing both Windows 98 import floors. The stamped x86 `rdcumidm.inf` matched its template with the DriverVer date substituted.
