# The serial installation files

This record covers the build-host checks for the serial installation files in `src/class/serial` (design records 0013 and 0038, roadmap task 9.2). The original checks were run at `5875634`.

| File | What it installs |
|---|---|
| `rdcuser9.inf` | `rdcuser.sys` on Windows 98 first edition, Second Edition and ME: the boards' CDC ids, the CDC class match and the manual model, the bridges' INF-marked ids, and `RdcUsbSerialVcomm` 1 with the three settings at their defaults |
| `rdcuser2.inf` | `rdcuser.sys` on Windows 2000 and XP x86. MultiPortSerial bridge models for manual selection and four MosChip-family IDs, with the three NT settings. |
| `rdcuserc.inf` | `RDCUSER\PORT` on Windows 2000 and XP x86. The Ports child binds to the same `rdcuser` service. |

## Windows 2000 and XP bridge and port packages

The serial INF check passed with 173 board IDs and 74 bridge IDs in the
Windows 9x INF and the two expected NT classes and model sets. The 25
self-test cases passed, including altered classes, a child model in the
parent INF, a wrong child hardware ID and a missing associated service flag.
The x86 and amd64 driver builds passed their import checks. The x86 output
has three stamped serial INFs and the native case fixtures passed for both
target systems. The split awaits a Windows 2000 and XP guest reading.

## Original checks

**Where the original lists came from.** The module tables `src/manufacturer/serial/{ftdi/rdcusrft.c, pl2303/rdcusrpl.c, cp210x/rdcusrcp.c}` hold 13 rows marked INF and 3 marked manual only (FTDI `0403:6001` and `0403:6010`, CP210x `10C4:EA60`); `candidate/usb-wdm-free/usbcom/boardids.txt` holds 170 rows, 158 composite and 12 single; with the Uno's two ids (single) and the Pico (composite) that is 173 board ids. `src/class/inf/rdcucdc.inf`'s `[Models]` holds the 14 single-function boards whole and 79 of the 159 composite boards by their CDC-ACM function (`&MI_00`), those whose descriptors fix that function at interface 0; the 80 arduino-esp32 composite boards, whose descriptors compose the interfaces at run time, are listed by neither. `src/manufacturer/inf/rdcucdcm.inf` holds the 159 composite boards whole, on Windows 2000 alone by its undecorated `[Models]` and the empty `[Models.NTx86.5.1]` and `[Models.NTamd64]` sections its `[Manufacturer]` line names (record 0011, section 1.1; task 0.11). `rdcuser9.inf` lists those 173 board ids whole and the 13 INF-marked ids; `rdcuser2.inf` lists none of them, its `[Models]` and `[Models.NTx86]` carrying the manual model `RDCUSER\MANUAL_SERIAL` alone, as `USBCOM\MANUAL_CDC_ACM` is that file's; no device reports either.

**The original checks.** `scripts/check-serinf.py` reads both files and those sources: every model section's ids exactly, the NT file's `[Models]` and `[Models.NTx86]` the manual model alone, no manual-only id listed automatically, no bridge id, board, class or 9x switch in the NT file and no amd64 section, every section and `%key%`, the settings' lines at their defaults, and ASCII with CRLF. It also holds the split: `rdcucdc.inf`'s `[Models]` the single boards whole and a composite board by `&MI_00` only where `boardids.txt`'s source column is not `arduino-esp32` (so the 80 arduino-esp32 boards are listed by neither), and `rdcucdcm.inf`'s `[Manufacturer]` line base `Models` with the decorations `NTx86.5.1` and `NTamd64`, its `[Models]` the composite boards whole and the decorated sections empty, each against `boardids.txt`'s marks. The original run:

```
PASS check-serinf: rdcuser9 173 board ids, 13 bridge ids and the class and manual models; rdcuser2 the manual model alone
```

Sixteen runs on copies of the tree: the tree as committed exits 0, and 15 altered copies each exit 1. The copies add a bridge id to the NT file's `[Models]`, add one to `[Models.NTx86]`, drop the NT file's `[Models]`, drop `[Models.NTx86]`, add an amd64 section, empty `[Models.NTx86]`, drop a board line, add a manual-only bridge id to the 9x file, change `RdcUsbSerialMinPort`'s bytes, change the 9x `Signature`, drop the `RdcUsbSerialVcomm` line, remove `[RDCUSER.NT.Services]`, make one id repeat, drop the class line, and drop a `[Strings]` entry.

Four further runs on copies hold the split: the tree as committed exits 0, and three altered copies each exit 1: `rdcucdc.inf` with an arduino-esp32 board's `&MI_00` binding put back, `rdcucdcm.inf` with its `[Manufacturer]` undecorated and its models in `[Models]`, and `rdcucdcm.inf` with a binding in `[Models.NTx86.5.1]`. The self-test (`--selftest`) runs seventeen cases with 0 failures: the seven `%key%` cases, the split's six classification cases and its four model-section cases.

**What could not be run.** The PowerShell checks could not be run here: `scripts/check-text.ps1` and `scripts/check-lists.ps1` were refused as nested PowerShell runs and were not retried. A Python scan of the bytes `scripts/check-text.ps1` would read found 1,065 files, each ASCII with CRLF and no control byte but TAB, CR and LF, 0 faults. `scripts/arrival-serial/serial_arrival.py self-test` passed (its two lines, 0 failures each), and its `check` could not run: no clone of usb-wdm-free is beside the tree, which the check reads, and no arriving file is changed.

## Additional bridge bindings

The current build-host check passed with 34 bridge ids and 173 board ids
in `rdcuser9.inf`, plus the class and manual models. The bridge count
includes the six FTDI HP factory ids and excludes the CP2110 HID bridge.
All bridge ids are INF-marked. Both model sections of `rdcuser2.inf`
accepted the manual model alone. The CDC board split
passed with the existing board list. An altered copy with
`USB\VID_0403&PID_8372` removed failed with that id reported missing.
The files were checked on the build host.
