# 0102 - Worker joins on Windows 9x and NT

**Status:** Proposed under the maintainers' blanket agreement for records
that pass an independent review (maintainers: "Existing and future";
`AGENTS.md`, "Agreement under a blanket decision").

This is a correction to the worker joins in tasks 1.4, 4.3, 5.1 and
8.2. Their existing roadmap entries identify the components. No separate
completion is recorded on the roadmap while the change is unmerged.

## 1. Thread-object joins

Require both `RdcuPlatIsNt()` and `IoIsWdmVersionAvailable(1, 0x10)`.
Record 0021 and `src/common/rdcuplat.h` derive the kernel family from the
registry path form and the code selector. WKW120 can raise the reported
WDM level on 9x while the kernel remains VMM. A wait on a system thread's
object can fault in VWIN32 on Windows 98 SE and Me (rdc-usb-windows issue
0023, `docs/testing/w95-wdm600-shared-page.md`, and the comment at the
controller join in `src/wdm/rdcu_hcd_ctl.c`).

The four decisions are in `src/adapt/rdcuclwh.c`,
`src/basic/storage/rdcumswd.c`, `src/basic/uas/rdcuasfd.c`, and
`src/class/video/rdcuvdsm.c`. The shared WDM host, storage power worker,
and UAS keep their existing event joins and pause on 9x. NT keeps the
1.10 threshold, including NT under WDMHOST. Each image that links a site
must link `rdcuplat.c` and call `RdcuPlatInit` with the entry's registry
path before the site can run. An uninitialized probe cannot select the
NT join. The NDIS 5 site is in rdc-usb-windows and is outside this change.

## 2. The plain-98 video handle join

Issue 0023 brackets the same removal fault around
`ZwWaitForSingleObject` on a kept thread handle. The stock SE and Me
exports also give the Zw name the Ke wait entry. Keeping the old handle
join on 9x would still leave video exposed, including at native WDM
levels. When the platform probe does not identify NT, clear both saved
thread fields before closing the creation handle. On both normal exit
and failed start, the x86 stack chains the kernel calls: KeSetEvent
signals Exited first and returns directly into PsTerminateSystemThread,
which does not return. No instruction of the video image runs after
the signal, so the worker join needs only Exited and no timed pause.
This follows the sequence described at HcdThreadEnd9x. The caller
still waits for the join work item's Done event. Keep the handle join
on NT below 1.10 and where the NT reference fails. Keep the join work
item in the system process.

## 3. Image and call-site audit

The x86 and amd64 builds of storage (`build-msfe.ps1`), UAS
(`build-uasfe.ps1`), audio (`build-aufe.ps1`), MIDI (`build-midi.ps1`),
serial (`build-srfe.ps1`) and the URB link check (`build-urbad.ps1`)
share their platform source input between architectures. HID mini
(`build-hidmini.ps1`), the printer driver (`build-prn.ps1`) and video
(`build-video.ps1`) link it in their x86 build. The video rebuild input
list also names it. The storage and UAS upper-side companions and the
printer port monitor link none of the join sites.

The matching entries are in `rdcumswd.c`, `rdcuasfd.c`, `rdcuauwd.cpp`,
`rdcumdwd.cpp`, `rdcusrwd.c`, `tests/wdm/rdcuclwk.c`, `rdcuhdmw.c`,
`rdcuprwd.c` and `rdcuvdsm.c`, respectively. They initialize from the
entry's registry path before registering or starting the driver. The URB
check image initializes too and returns a failure status by design.

The source scan covered `src`, `tests` and `scripts`. This checkout
has no `candidate` directory. Search for calls to
`IoIsWdmVersionAvailable` at minor 0x10 or 16, then trace operands of
`KeWaitForSingleObject`, `ZwWaitForSingleObject` and
`ObReferenceObjectByHandle` back to the worker creation or reference.

| Site | What 9x reaches |
|---|---|
| `rdcuclwh.c`, WhThread and WhJoin | The reference is still taken when available and released after the event and pause. The object and handle waits require NT and WDM 1.10. |
| `rdcumswd.c`, WdPowerStart and WdPowerEnd | The reference and release remain. The join takes the event and pause without waiting on the thread. |
| `rdcuasfd.c`, thread creation and FdThreadEnd | The reference and release remain. The event and pause cover both a successful reference and a kept handle. |
| `rdcuvdsm.c`, VsBootBody and VsJoinBody | Neither a thread reference nor a thread wait. The creation handle is closed and Exited is enough. |
| `src/test/audio/common/uacusb.c`, Worker and the stream stop | The object reference and wait are already guarded by `RdcuPlatIsNt()`. |
| `src/test/audio/common/uacwdm.cpp`, StartNotifier and StopNotifier | The notifier is created only through a gate enabled on NT. StopNotifier has no notifier object to wait for on 9x. |
| `src/basic/storage/rdcumsnp.c`, native NT storage side | Its worker handles are closed and its shutdown waits use events. Its calls to ObReferenceObjectByHandle reference symbolic links or files. |
| `tests/vcomm-probe/rdcuvpw.c` | Prints the WDM 1.10 answer as a diagnostic. It selects no thread wait. |
| `tests/host` and `scripts` | Fake kernel waits, declarations, import names and altered-copy anchors exercise or describe the above paths. The game-pad and platform suites use a bare level comparison in altered copies they expect to reject. |

## 4. Readings

Compile the four assignments with the real platform probe and exercise
each on NT and 9x at WDM 1.0 and 1.10. Verify the image source lists and
entry calls. Exercise video startup failure and normal detach with the
fake kernel, including altered copies that leave a stale object or handle
for the 9x join. The host and emulator readings are in [join-platform.md](../testing/join-platform.md).
