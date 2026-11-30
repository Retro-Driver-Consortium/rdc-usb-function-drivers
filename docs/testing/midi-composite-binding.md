# MIDI composite binding and replug guard in FD

Design record 0059; question 1310; task 7.9. These are host checks and
builds, with inherited real-device evidence from the retired class
repository. No new guest or physical-device reading was performed.

## Evidence and resulting change

The retired repository's final F1 inspection names serial-b2.log and
serial-b3.log under final.realdev.wxp-umone-uhci/run/xp and
final.realdev.w2k-umone-ohci/run/2000. The real 0582:0168 UM-ONE is one
MI_00 audio function containing AC0+MS1; no separate MI_01 node or
01/03/00 class search match appears. The physical configuration agrees
with tests/host/captured/umtab-config0.hex. Enumeration on 98 SE/ME
remains unmeasured. These observations are inherited, not rerun here.

FD already has the correct MI_00 model in rdcumidm.inf, installing
rdcuaud.sys under record 0050. No new INF and no model-line correction
are needed. The port adds an evidence comment and exact scope checks,
with altered copies for MI_01, vendor mode 0582:012A and the missing row.
Existing checks keep the audio installation body shared, decorated
manufacturer models empty and generic MIDI models unchanged. The audio
build already stages this INF beside its x86 image; the MIDI build's
stale output comment was corrected to reflect its actual output.

Existing rdcumdwt.c cases already cover the captured AC0+MS1 function,
ports, selected interfaces, pending input, output, stop cleanup and packed
or partially filled bus answers. The new case returns AC0 alone and
checks STATUS_NO_SUCH_DEVICE and complete cleanup. This is a diagnostic
hypothesis, not an observed Windows composite-parent response.

The ported run_midig.py selftest mocks QMP, time and threads. It confirms
that a boot change does not reset the 300 s real-device guard: the second
plug at 299.999 s makes no QMP call and keeps the first timestamp; at
exactly 300 s a second call is allowed. The production guard was already
present, so no real-device behavior changed.

## Commands and results

Run in the FD worktree with output under ignored out/j4. Toolchain inputs
were read in place: MSVC 6.0, Open Watcom 2 and WDK 7.1; image builds also
used the Windows 2000 DDK and Windows 98 DDK import libraries.

- test-midi.ps1 -NoMutants -Out out/j4/midi: exit 0 with no build warnings
  for MSVC 6.0, MSVC 6.0 /O2, Open Watcom 2 and WDK 7.1 amd64. Per
  compiler: codec/parser 461436, engine 8857, captured UM-ONE 6826 and
  MIDI 2.0 1303 checks, all with zero failures.
- test-urbad.ps1 -NoMutants -Out out/j4/urbad: exit 0. The MIDI glue has
  619 checks and zero failures on MSVC C, optimized MSVC C, Open Watcom
  and WDK amd64. Pure adapter 777, kernel/host 510 and Bulk-Only 653
  checks also pass on their applicable compiler legs. Mutation suites
  were not run; these are the ordinary host suites.
- python -B scripts/check-midinf.py --self-test: 58 checks pass and all
  34 altered copies are caught.
- python -B scripts/check-infcat.py --self-test: 24 files pass; all seven
  altered copies are caught.
- python -B tests/guests/midi/run_midig.py selftest: exit 0, zero failures,
  including both real-device replug boundary checks and the model and
  result-evaluator suites. No Windows checkout or QEMU is needed.
- build-midi.ps1 -Out out/j4/midi-wdm and build-aufe.ps1 -Out
  out/j4/audio-wdm, with the kits above passed explicitly: x86 and amd64
  images built, PE/header checks, import lists, both Windows 98 import
  floors and DDK declarations passed. The audio build stages the existing
  manufacturer INF beside x86 rdcuaud.sys.
- check-driverver.ps1 -Source: 21 source INFs with the required token.
  The staged MIDI and audio output folders: five INFs, one stamped value,
  no source token left.
- check-text.ps1, check-lists.ps1 and git diff --check pass. Text is
  ASCII/CRLF; each roadmap task is held once across the two roadmap files.

## The real device's leg on Windows 2000

The real UM-ONE's first plug on 2000 is taken by Windows' own
usbaudio.sys install, which stops the guest
(docs/issues/midi-real-device-function.md). run_midig.py's real-device
leg on 2000 now takes the umtab shape whatever --standalone says:
rdcuaud.sys and rdcuaud.inf with rdcumidm.inf, rdcumidm.inf alone staged
by midiinst.exe in phase 1, before the plug of phase 2, and rdcuaud.inf
kept out of the INF folder so its class line cannot match the function's
compatible id, every G STAGE line required ok=1, no install by hand
after it, the class line and the device tree still shown, and the checks
expecting the rdcuaud service, the started devnode and its ports. The
service name alone cannot identify which INF bound the function. XP
keeps lone with --standalone and umtab without, each installed by hand.
run_midig.py selftest, with an rdc-usb-windows checkout: exit 0, zero
failures, its new cases reading the 2000 leg with and without
--standalone (rdcumidm.inf alone staged before the first plug, rdcuaud.sys,
no install by hand, the package list) and the XP choices unchanged. No
guest run is claimed.

## Still owed

F5 remains unresolved: the real UM-ONE with rdcumidi.sys installed by
hand on MI_00 reports problem 10 and started=0 after reboot, even though
the service is loaded. A trace must establish the returned function
configuration, select results and pipe handles, Start NTSTATUS and
PortCls registration. Host success on a fake bus proves none of those
real Windows stages. No F5 fix or 98 SE/ME enumeration result is claimed.
