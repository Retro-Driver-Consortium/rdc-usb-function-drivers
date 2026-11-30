# 0067. StoreJet guest setup on Windows 2000 and Windows 7

Status: proposed. The scope is Windows 2000 EHCI setup and the
Windows 7 x86 StoreJet legs. The [release 1 EHCI readings](../testing/storejet-release-1.md#streamless-uas-over-usb-20)
passed. The [maintainers' StoreJet decision](../roadmap.md#storejet-release-1-acceptance)
closed the physical-drive item for release 1 and deferred streamed
SuperSpeed UAS to [release 2 task 4.8](../roadmap-release-2.md#phase-4---uas).

On the Windows 2000 clean base, QEMU's EHCI controller can start the
inbox USB 2.0 installation during setup. Its EHCI INF does not copy
usbd.sys, which usbhub20.sys imports. A restart then stops before the
poller. The controller repository's Windows 2000 high-speed stick
record identifies the same stop and the repair from the guest's own
SP4 driver cache.

Keep EHCI out of the setup boot on Windows 2000, for both model and
StoreJet legs. Before reporting setup success, ensure that the overlay
has usbd.sys, using the guest's SP4 cabinet if necessary. Report
ehci-usbd PASS or FAIL on COM1. Present EHCI from the install boot
onwards and let the inbox controller stack bind. Keep the physical
drive absent until class staging succeeds.

On Windows 7 x86, use the existing NT6 elevated setup and highest
privilege logon task. Launch setup from Start search with
Ctrl+Shift+Enter, and answer English UAC consent with Alt+Y. Keep
the shared drive-letter and keyboard-layout fallback. Type the setup
path and argument in lowercase and space the keystrokes out under TCG.
Capture the search field before submitting each attempt. Following
the NT6 rigs' timed consent retries, repeat Alt+Y every 15 seconds for
up to one minute after the first answer. Pass each launch a sequence
number and echo it in both terminal E0 SETUP replies from the staged
batch. Stop retrying only on the current launch's reply, including when
an earlier launch's reply arrives late. The model legs use the shared
launcher with one consent answer.
Alternate the QWERTY and Dvorak key positions on retries because
the secure desktop can use a different layout from Start search.
The NT6 screen watcher handles the separate unsigned-package question.
Test signing is an AMD64 step in record 0053 and in
rdc-usb-windows's tests/guests/matrix/guest/MLEG.CMD.

Keep both inbox storage packages in place. Their class matches can
win even with a device-specific match because Windows ranks the
package's signature ahead of its identifier match.
[Microsoft's driver package ranking](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/how-windows-ranks-driver-packages)

Add the StoreJet hardware ID only to the staged medium's rdcuas.inf.
Before attaching the drive, stage the package with elevated pnputil -a.
After attach, if rdcuas has yet to start, use the matrix's RDCUDEV
update command for that hardware ID. It calls
UpdateDriverForPlugAndPlayDevices with INSTALLFLAG_FORCE. The rig
stages the x86 RDCUDEV.EXE from --rdcudev or from beside E0CM.EXE.
The update can replace an initial USBSTOR or UASPStor binding without
changing either installed package. Honor a requested restart once
and require the StoreJet to show service rdcuas and problem 0 with
status started before testing the drive. Keep inbox EHCI and the
existing controller package path for xHCI.
[Microsoft's forced update API](https://learn.microsoft.com/en-us/windows/win32/api/newdev/nf-newdev-updatedriverforplugandplaydevicesa)

A failed Windows 7 StoreJet install emits E0 EXIT install 1 and E0 END
at b1. This ends the reading without rerunning the failed phase or
attaching the physical drive. Other systems keep their existing
install retry behavior.

The Windows 7 x86 EHCI attempt with consent retries stopped before
launching the batch. The Dvorak D: attempt reported a missing drive,
as in the matrix's successful run on the same win7-base. The Dvorak
E: attempt showed a corrupted command in the file-not-found dialog.
The QWERTY attempts left Explorer search open, and COM1 was empty.
In the matrix run the Dvorak E: attempt reached consent and returned
E0 SETUP OK nt. Rig commit `006af336` fixed the launch typing.
Host tests cover the setup command and timing, the generated batch,
consent retries with earlier replies on COM1, staging and binding
gates, and boot arguments.

The Windows 2000 and Windows 7 x86 real-drive EHCI legs each passed a
single guest reading (`final.realdev.w2k-ehci-uas-sj4` and
`final.realdev.w7-ehci-uas-sj6`). Both installed, bound UAS streamless,
started one unit, and passed the drive write and read at 480 Mb/s.
See [the StoreJet readings](../testing/uas-front-end.md#real-drive-high-speed-passes).
The StoreJet's forced Bulk-Only xHCI readings passed under record 0071,
and [the release 1 StoreJet test record](../testing/storejet-release-1.md)
documents those passes.
Release 2 task 4.8 tracks the remaining real-drive xHCI readings.
The streamed SuperSpeed UAS readings remain untested on
Windows XP SP3, Windows 2000, and Windows 7 x86, including `uas` and `uasf2` on XP
and 2000. Those readings are scheduled to follow the transfer of the
host-controller code into rdc-usb-core (rdc-usb-windows's roadmap task 2.11, "The split of the arrived `src/wdm` files").
