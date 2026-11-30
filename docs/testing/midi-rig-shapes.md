# MIDI rig shapes and leg definitions

Record 0050, section 20 (section 14 step 7); task 7.12 remains open.
This piece edits the rig and its tests only. No build, compiler, Python
suite, guest, controller or device was run here. No guest reading is
claimed; the final round supplies the readings of section 9.

The fixtures are combo's AC/AS/MS collection and PCM alternate, and ump's
legacy and USB MIDI 2.0 alternates, GTBs and UMP stream replies. The fake
connection cases pin descriptor bytes, per-interface alternate state,
GTB requests and bounds, discovery filters, function block replies,
protocol reporting, split messages, note echo, STOP cancellation and the
power/STOP boundaries. The existing lone and captured umtab cases stay.
The checker cases cover both driver names on 98 SE, ME, 2000, XP and XP
x64, wrong services and images, and missing UMP setting/discovery evidence.
The leg self-test covers package selection, commands and definition cells.
The guest helper's new registry command and dynamic service query require
its later build and guest readings; Python cases do not test Win32 calls.

Run from the repository root, single runs, Python 3 on the build host:

```
python tests/guests/midi/test_mididev.py
python tests/guests/midi/test_midicheck.py
python tests/guests/midi/run_midig.py selftest
python tests/guests/midi/run_midig.py definitions
```

| Command | Checks | Failures | Altered copies caught |
|---|---|---|---|
| test_mididev.py | 83 PASS lines | 0 | not applicable |
| test_midicheck.py | 212 PASS lines | 0 | its altered inputs are among its PASS lines |
| run_midig.py selftest | 483 PASS lines | 0 | includes the two suites above |
| run_midig.py definitions | 176 leg definitions, 64 runnable and 112 marked blocked until rdc-winwdm's wave and MIDI driver for programs is merged | none started | not applicable |

The self-test starts no guest. It includes both standalone Python suites,
so its check count must not be added to theirs as independent coverage.
The optional selftest --windows form checks the imported backend over
fakes, but is not required by this piece. The definition command creates
no installed base and starts no model or QEMU. The 95 and NT cells are
blocked on rdc-winwdm's program driver, as section 4.5 requires; native
cells express the existing rig only. Audio-only QEMU usb-audio, real
UM-ONE and X4 readings, rollback and further systems/controllers remain
the final round's work; a MIDI reading of combo is not an audio reading.
