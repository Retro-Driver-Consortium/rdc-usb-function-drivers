# The MIDI 1.0 core on the captured set umtab, on the build host

Open Watcom commands recorded without -we are from earlier runs. Current host-test scripts use `-we`.

Readings of design record 0020, section 5.1: the MIDI 1.0 core (`src/class/midi`) on the captured set `umtab`, a Roland UM-ONE mk2's own descriptors (`tests/host/captured`; record 0017, section 5.1), over the contract's fake lower edge bound to the fake host. Host tests only: no controller, no system, no device. Host-only; not visible in a guest: no code a guest runs is changed, only a host test, the fake lower edge of the host tests, a test script and documents.

## What was run

- **This repository:** branch `wt/midihost`, the commit that adds this record.
- **rdc-usb-core:** at commit `ff006f817e1d980ae860318822c56687e2487492` (`scripts/core.commit`), a clone.
- **The set:** `tests/host/captured/umtab-config0.hex` (101 bytes, SHA-256 `0b56db383a01a7814a84778e104b2a19045bc6e69d79651f824ebd7391a1b8c9`) and `umtab-device.hex` (18 bytes, SHA-256 `f6575633acdd26f261ea172d00c67ad2c6d9f29679db1be25346ec2bf922a329`), the values `docs/legal-provenance.md` records. `python scripts/arrival-audio/audio_arrival.py check`, with a clone of usb-wdm-free: captured sets 15 files, 9,145 bytes, 0 differences; audio arrival 0 failures.
- **The tests:** `scripts/test-midi.ps1 -Rebuild`, which now builds `tests/host/rdcumdtu.c` beside `rdcumdtp` and `rdcumdte` and runs it with the folder `tests/host/captured`, and builds the altered copies its list `$UmtabCatch` names into it as well. The change to the script is this branch's.
- **The fake lower edge:** `tests/host/rdcuclfl.c` and `rdcuclfl.h` take the configuration and the device descriptor a suite gives (`FakeLe.Config`, `FakeLe.ConfigLength`, `FakeLe.Device`; question 513), their own when none is given. `scripts/test-contract.ps1 -Rebuild`, whose suites build the fake, was run again with it: see below.
- **Compilers:** MSVC 6.0 (`cl -W3`); Open Watcom 2 (`wcl386 -w3 -bt=nt`). Both x86. While writing, gcc under WSL, 32-bit, with the address and undefined-behaviour sanitizers.

## The host tests

| Compiler | `rdcumdtu` checks | `rdcumdtp` checks | `rdcumdte` checks | Failures | Build warnings | Altered copies caught | Of them, in `rdcumdtu` |
|---|---|---|---|---|---|---|---|
| MSVC 6.0 | 6,826 | 461,436 | 8,783 | 0 | 0 | 103 of 103 | 28 of 28 |
| Open Watcom 2 | 6,826 | 461,436 | 8,783 | 0 | 0 | 103 of 103 | 28 of 28 |

Single readings; the tests are deterministic, on virtual time, with no bus timing and no device. The script's run took 469 seconds for both compilers. `rdcumdtu` built with gcc and both sanitizers: 6,826 checks, 0 failures, nothing reported.

The cases are record 0020, section 5.1's. What they found while being written: a cut of the configuration is refused whenever its wTotalLength still says 101, as the parser holds the blob to its wTotalLength (`rdcumdds.c`, `Bounded`); the cuts that parse, at 87 and 96 bytes with the OUT endpoint alone, are those whose wTotalLength is made the cut's length. Both forms are cases now.

## The altered copies

Each of the 103 copies of `scripts/test-midi.ps1` (one rule of `rdcumden.c`, `rdcumdpk.c` or `rdcumdds.c` broken) was first built into `rdcumdtu` with gcc under WSL: 28 were caught, 75 not. The 75 break rules of cases this suite does not run (failures again and again and the pipe given up, refused submits, stop and pause, kept transfers, suspend, the input ring full, several cables, a submission on its way beside another entry, the reset's alternate, names a device gives, and parts of the codec and the parser that `rdcumdtp` reads); they stay with `rdcumdte` and `rdcumdtp`, which catch all 103. The 28 are the list `$UmtabCatch`: the two WINUSB 1.4-pre pins of the stalled input and the full output ring (`w-stalled-in`, `w-stalled-in-halt`, `w-out-ring-drop`), the cable mask, the input's second transfer and its resubmission, the halt and the stall's pace, the output's stall, bus error, loss count and time (the bus error a case of its own), a write to a pipe that ended, RUN of a device that left, the detach and the attach's memory, alternate 0 selected, a notification and a submit with the lock held (which the fake lower edge refuses), an interval given for a bulk pipe (which it refuses), three of the codec and three of the parser. With MSVC 6.0 and Open Watcom 2 each of the 28 is caught in `rdcumdtu` too.

## The contract's suites

`scripts/test-contract.ps1 -Rebuild` with the changed fake, MSVC 6.0 and Open Watcom 2 alike: `rdcuclct` 1,497 checks, `rdcuclnt` 1,647, `rdcuclth` 953, `rdcucltl` 318, 0 failures, 0 build warnings; 192 of 192 altered copies caught with each compiler; 397 seconds. Single readings.

## Not read

The text of the UM-ONE's strings, which the set does not hold: the names read are of a device that answers no string and of one that answers one made-up text to every request (question 514). Any timing of a bus. The device itself under a driver of this repository: a session with it passed through to a guest under Windows XP's own drivers found its descriptors equal, byte for byte, to the set (`umone-passthrough.md`). Any host of a system: the WDM front end is not written (record 0020, section 6).
