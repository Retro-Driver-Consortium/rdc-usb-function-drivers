# Issue 0001. Windows 9x faults during piece16 UAS stress

**Status** OPEN for 0.1.3.0.

## Emulator observations

The piece16 stress runs set `RdcUsbUasMaxPieceKB=16` on the UAS own-IOS
path. Two Windows 98 SE runs displayed
"A fatal exception 06 has occurred at 0000:00000017". The V86 invalid
opcode fault was in the first KiB, which holds the real-mode interrupt
vector table. Vector 5 occupies offsets 0x14 through 0x17. One report
was from fxs1 (fixgap raise-IRQL build) and one from nqa2 (noirql build).
The it3 run (speed branch before fixgap) showed a flat ring-3 stall
with CS=003B and EIP=0x204.

On Windows ME, clm1 (cli build) displayed "Error 0E : 017F : BFF8E64B",
in the KERNEL32 range. The nqm1 run showed a V86 fault with CS=0000.

## Evidence and open questions

Two Windows 98 SE runs of the raise-IRQL and noirql variants crashed with
the 0000:00000017 fault. The mode 2 default and its control show it on
neither Windows 98 SE arm.
Every piece16 run showed the rig's 30-second helper-silence flag.
Where an E9 log was available, it showed ring 0 still active.
Ownership of 0000:0017 and any involvement of the driver remain unknown.

Earlier unrelated reports also recorded exception 0E in the KERNEL32
range. See the `uasbsod/HANDOFF.txt` r6p bot-root entry
(`0177:BFF87164`, 0.1.2.0-era build) and the P14s NVMe cold-boot report
in the project roadmap notes (`AFTER-CUT-TODO.txt`, field issue 2,
"fatal exception 0E at 01A7:BFF72170"). These are pointers to earlier
reports of the symptom.

The Windows ME control run ctq3 (0.1.3.0 head without the fixgap commits)
showed "Error: 06 : A2C0 : 00000432", the same invalid-opcode class as the
Windows 98 SE 0000:00000017 faults. The fault therefore predates the
fixgap commits and the mode 2 default. The "blue screen" count of control
run ctr2 in the testing record is a Disk Write Error dialog, not a crash.

## Guest run record

The tags, arms and outcomes for every piece16 run of the mode 2 default
and its control are in `docs/testing/uas-own-ios-async.md`, section
"Piece16 and default-size guest runs of the mode 2 default". Summary:

- Windows 98 SE piece16: 13 cli runs and 10 control runs, no crash, I/O
  error or mismatch. Few passes completed in either arm (the rig ended the
  step at its 30-second silence flag).
- Windows ME piece16 is unstable in both arms. cli: 6 valid runs, one
  crash (clm1, Error 0E at 017F:BFF8E64B), four ended at the 4200 s limit,
  one at the silence flag. Control: 6 valid runs, one crash (ctq3, the same Error 06 code, at
  A2C0:00000432), one Disk Write Error (ctr2, which also ended at the 4200 s
  limit) with a verification mismatch (see issue 0002), one other 4200 s
  limit (ctq2), three silence flags (ctq4, ctp1, ctr1). Three runs of each arm were INFRA.
- Default size, cli: Windows 98 SE cdd1 and cdd2 passed. Windows ME cde1 and
  cde2 passed every row but the rig recorded STEP 8 FAIL for plug-dialog
  error screens before the load.

## Next reading

Run piece16 stress with the `wt/uasme-trap` branch's `trap-build` images
until the instrumentation catches the writer. The trap build has a
low-pointer copy guard, an interrupt vector table (IVT) watch,
IRQL/IF/ESP counters, a callback range guard and a direction-flag check.

## Workaround

Default-size runs are clean and need no workaround.

## A fault on the fixgap head (idd5), and the Bulk-Only control

Control leg idd5 (Windows ME, piece16, the ordinary fixgap build of the function drivers with no debug-port trace, UAS, 39 396 UAS
commands) stopped in run 1, buffered, at a write about 735 s into the leg with the system-modal screen "Error: 06 : A480 :
00000002" (invalid opcode at a low address: the same class as the "06 : A2C0 : 00000432" of ctq3 above and the "06 : 0000 :
00000017" on 98 SE). So the fault of this issue still occurs on the fixgap head without the trace; the fixgap commits fix the
lost-IOP timeout (issue 0002) and not this fault. Counting the five idd legs that ran: two completed all six rows (idd1, idd6; guestq records idd1 as step 8 FAIL for one error screen outside a run, idd6 as a pass),
two froze in a ring-0 VMM spin (idd3, idd4; issue 0074 in the Windows repository), one showed this fault (idd5); idd2 did not run.

Control C (idc1 to idc6: the same load with Bulk-Only forced). Bulk-Only was in use: the trace file of the emulated drive
(storejet-hubs-retry.trace in each leg's me/ folder, also summarised as storejet_transport_commands in the leg's result.json)
has 111 618 to 111 745 usb_msd_cmd_submit events (the Bulk-Only path) and no usb_uas_command event in all six legs. All six legs
ended as guestq step 8 FAIL, for guest error-screen counts the rig made: idc1 two screens inside run 1 buffered and two outside
a run, idc2 two inside run 1 buffered and three outside, idc3 two, idc4 four, idc5 one, idc6 four, all outside a run. I looked
at one of these screens (idc1, "New Hardware Found: USB Disk"); the others were not viewed, so I do not call them benign.
All 36 UASLOAD rows pass (0 errors, 0 verify failures), and no spin, fault or freeze occurred. The load ended after about
1200 s against 4000 s for the UAS legs and sent a tenth of the commands (the Bulk-Only path is about ten times faster), so
the exposure is not equal. Zero faults in six Bulk-Only legs against one fault and two spins in five ordinary UAS legs is
consistent with the fault being tied to the UAS path, but six short legs do not establish it.
