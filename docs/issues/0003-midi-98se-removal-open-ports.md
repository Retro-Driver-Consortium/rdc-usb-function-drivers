# Issue 0003. Windows 98 SE stalls on removal of a MIDI device with its input open

**Status** Fixed on Windows ME. OPEN on Windows 98 SE as a documented limit
of release 1: unplugging with a MIDI input open stalls the guest. Close MIDI
programs before unplugging the device. The remedy planned for the next
release is a native MIDI input path with no PortCls pin on Windows 9x, as
WINUSB 1.4 has it ([release 2 roadmap](../roadmap-release-2.md), task 7.9).
The sequence the drivers use now is in [record 0092](../design/0092-midi-9x-remove-hold.md).

## Observations

Rig: `tests/guests/midi/run_midig.py leg --system 98se` (or `--system me`),
the standalone `rdcumidi.sys` with the rig's loopback model, QEMU removing
the device with `device_del` while `midigd.exe hold` has the input and output
ports open.

- With 0.1.2.0's driver and with the first fix (a timer-based hold) the guest
  showed a fatal exception 0E in `ks(05)+00004C17`, or froze with the clock
  stopped and no fault screen.
- Splits on 98 SE: streams closed before the unplug, clean; output pin only
  open, clean; both pins open with the client making no WinMM call after the
  request, stalled. So the stall needs the open input pin with its queued
  read.
- The driver's trace shows the PnP remove, the glue stop, and the call into
  PortCls remove; PortCls does not return and no miniport release follows.
  The guest's processor sits in VMM ring 0 with interrupts enabled.
- A client `midiInReset` before the unplug lets PortCls reach the first
  miniport release; the driver cannot make winmm's reset happen.
- A final `IPortMidi::Notify` also reached the release; a terminal capture
  read status with the notify ended in a fatal 0E in VWIN32.
- The real Roland UM-ONE (0582:0168) showed the same stall with the old
  driver.

## What the current drivers do

Record 0092: glue stop, pin STOP, `KSRESET_BEGIN`/`END`, then PortCls. Model
readings:

- Windows ME, both pins open, unplug: PortCls remove returns, the guest stays
  responsive.
- Windows 98 SE: the same sequence completes every step (all return success)
  and the PortCls remove still does not return. It does not produce the 0E
  fault in the readings; it stalls as a clean hang.
- Variants tried on 98 SE that did not help: failing capture reads at once
  (the client re-submits them in a tight loop, a million times, starving the
  removal thread); a final `Notify`; stopping the glue after the pin pass
  (the pin's STOP request then never returns); sending only the reset begin.
- In a Windows 98 SE output-only unplug, the sequence without the release
  hold reached PortCls, completed cleanup and destroyed the queued stream,
  but the close and PortCls remove never returned. The old hold let PortCls
  return in the output-only case. Closing streams before unplug was clean
  with either build. Guest readings of the final package (record 0092,
  Readings): the 98 SE output-only unplug and the closed-first unplug return
  from PortCls, and the ME default unplug with both pins open returns too.
  The 98 SE unplug with the input pin open stays the documented limit.

## Cause (not proven)

The internal wait in 98 SE's PortCls or KS for the capture pin is not
identified. The layer that owns a capture queue has to retire it: WINUSB
1.4-pre's native 9x path owns the MIDI input queue itself (its poll answers
a gone device, a client reset returns the queued buffers), and no PortCls
MIDI driver read, usb-wdm-free's `usbmidi` included, is known to unplug
cleanly with an open input on 98 SE. The interrupt clock stopped advancing
in the capture stall. The restored release hold uses an iteration cap.

## Other drivers read

WINUSB 1.4-pre: native path as above, NT `AudioDetach` drains and notifies
the client. usb-wdm-free: `usbmidi` stopped `Read` returns success with zero
bytes, no final `Notify`. xHCI98: releases held isochronous URBs on a
departed PDO, which does not cover this bulk case.

## `rdcuaud`

Its MIDI children and its WaveCyclic capture pin use the same sequence and
release hold. Host tests cover the hold. Unplug while recording still
awaits a guest reading.

## Rig finding

98 SE and ME runs sometimes end during set-up ("modal not recognised", the
desktop gate) under host load. That is a rig result, not a driver result;
resubmit.
