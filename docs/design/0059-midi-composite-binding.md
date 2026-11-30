# 0059 - The real UM-ONE grouped MIDI function

Status: agreed under the blanket decision, an independent review agreeing;
question 1310; task 7.9 and its reading task 7.9-R.

## Evidence and scope

This ports finding F1 from the retired class repository's final MIDI
binding merge. Its existing log inspection records the real UM-ONE mk2
in class-compliant TAB mode, 0582:0168, on Windows 2000/OHCI and XP/UHCI:
AudioControl interface 0 collects MIDIStreaming interface 1, enumerated
as one USB\VID_0582&PID_0168&MI_00 child with no separate MI_01 child.
The USB\Class_01&SubClass_03&Prot_00 search finds nothing. The captured
configuration is tests/host/captured/umtab-config0.hex. A descriptor's
interface number does not establish a separate Windows device node.
98 SE/ME enumeration was not measured; their grouping remains conditional.
These are inherited observations, not a new guest reading in FD.

F5 remains unresolved: rdcumidi.sys installed by hand on MI_00 reports
problem 10 and started=0, including after reboot; its service is loaded.
The logs do not establish the failing Start NTSTATUS, the configuration
returned by the function PDO, or whether selection or PortCls failed.
A guest trace of those stages and pipe handles is still required.

## Smallest port into function-drivers

FD already has src/manufacturer/inf/rdcumidm.inf and already lists the
correct MI_00 id. Record 0050 moved its installation body to rdcuaud.sys,
which serves the whole function and its MIDI. Retain that decision and
the existing row; do not add the retired repository's rdcummid.inf or
retarget the FD package to rdcumidi.sys. The manufacturer INF's XP and
amd64 model sections stay empty, preserving FD's existing selection policy.
The standalone MIDI class INF retains its exact 01/03/00 class line and
manual-only decorated sections. No broad AudioControl, whole-device or
vendor-mode 0582:012A claim is added to the manufacturer INF.

Extend scripts/check-midinf.py to require the known UM-ONE row exactly,
with altered copies for MI_01, vendor mode and a missing row. Its existing
checks preserve shared audio installation sections, decorated policy and
exclusion of broad class and whole-device ids. build-aufe.ps1 already
stamps and copies this INF beside the x86 audio image; build-midi.ps1 must
not copy an INF that installs another image. Correct its stale output
comment. No driver, framework or import changes are needed.

## Host verification

The existing tests/host/rdcumdwt.c already tests captured AC0+MS1, one port
each way, both interfaces selected, input requests, output and cleanup,
including packed and partially filled bus answers. Reuse those cases;
add only the missing AC-only returned-configuration rejection and cleanup.
This fake bus does not emulate Windows' composite parent or PortCls.

Port only the real-device replug selftest from the retired repository's
preceding merge into run_midig.py. Its guard already exists in FD. Mock
time, QMP and threads. Across boots, a second request at 299.999 s waits
until 301 s to plug, and a request at exactly 300 s plugs immediately.
Both attaches update `last_real_plug`. No QEMU or physical USB device
is used by this selftest.

Run ordinary test-midi.ps1 and test-urbad.ps1 suites, check-midinf.py with
its self-test, run_midig.py selftest, INF/catalog and DriverVer checks
where applicable, text and list checks. Record actual results and limits
in docs/testing/midi-composite-binding.md; do not claim F5 is fixed.

## Real-device attach delay

In final.realdev.wxp-umone-ehcic-r5, the cold boot requested its attach
282 s after the provisioning attach. The 300 s guard aborted the boot.
Keep the minimum separation across boots. An early request waits until
301 s after the last attach, with COM1, QEMU exit and the silence stop
checked during the wait. A request at or after 300 s can attach at once.
The real-device cold boot allows time for the host delay before it reads
the function. Exercise both boundary cases and cancellation in the
host-only rig selftest, and run the MIDI host suite.
