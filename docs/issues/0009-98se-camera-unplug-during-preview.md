# Issue 0009. Windows 98 SE does not finish shutting down after a camera is unplugged while the viewer previews

**Status** Open. Not a change of this release: the same behaviour is read
with 0.1.8.0's `rdcuvdu.sys`. Cause not found.

## Observations

All readings are QEMU guests (Windows 98 SE, `w98se-nonusb.qcow2`, TCG,
RDC EHCI) with the simulated isochronous UVC camera (alternate 1, no bulk
endpoint). The viewer ran `/test` with a frame count it never reaches, the
rig removed the camera with `device_del` while the preview ran, then asked
for power-off.

| Driver | SHA-256 of `rdcuvdu.sys` read in the guest | Reached the unplug step | Hung at power-off | Hung earlier |
|---|---|---|---|---|
| Release 0.1.9.0 | `48ba232cc4bb6ac1f4fedb8b4d3ad4abd1b6fd3f568d6b7c842cccd2840a7eb1` | 7 | 7 | 1 (no camera yet) |
| 0.1.8.0 | `3f3cafe9608e85c857e1e1611973d012fd73a70375aedf86a677319df38ab2d8` | 6 | 6 | 1 (no camera yet) |

In each counted hang the model's trace ends with `stream_stop` (why
`disconnected`) and `disconnected`, with no further request. The viewer
window stays open showing "Preview=on; frames observed=0", ignores
`WM_CLOSE`, and Windows does not finish shutting down. A sample of the
release run's CPU showed ring 0, interrupts off, at `C00036D0` in the VMM
image, inside a linked-list walk (a compare of a word at offset 0x18, a
load of the link at offset -4 and a test of a flag at offset 8). It is
not in the driver's range; one sample cannot show whose list it walks.

Windows 98 SE also hangs at power-off without any camera: two runs of this
series (one per driver) stopped at the first boot, before any camera was
plugged. [Issue on the shutdown spin](windows-98-se-qemu-shutdown-spin.md)
records the same class of hang without the viewer or RDC drivers, and its
VMM samples include `C000A881` and `C00036D0`. Part of the hangs counted
here may therefore be that environment issue; the series cannot separate
them, since no run with the camera left plugged and the viewer closed hung
(viewer closed, viewer killed and shutdown with the preview running all
powered off by themselves on the release file).

## Likely places, not a cause

- The viewer's pending read or its stream thread when the camera goes away.
- `rdcuvdu.sys`'s remove with a read or stream request still pending.
- The Windows 98 SE stream class and Video for Windows mapper, which hold
  the open capture handle.

## Not read

A real camera; the same unplug on Windows Me; a run with a debugger or the
driver's debug lines at remove; whether a closed viewer before the unplug
always avoids the hang (one scenario run, not counted as a series).
