# 0092 - MIDI and audio capture removal on Windows 98 SE and ME

Records the removal sequence of the standalone MIDI front end (task 7.9) and
of `rdcuaud` on the VMM kernel, and what it does and does not achieve. The
file name keeps the number's first title.

## Status

- Windows ME: unplugging a standalone MIDI device with its input and output
  ports open returns from PortCls and leaves the guest responsive (guest
  readings on the model, see [issue 0003](../issues/0003-midi-98se-removal-open-ports.md)).
- Windows 98 SE: unplugging with the MIDI input open still stalls inside
  PortCls. This is a documented limit of release 1. The workaround is to
  close MIDI programs before unplugging. The cause is described below; the
  planned remedy is a native MIDI input path with no PortCls pin on Windows
  9x (release 2 roadmap, task 7.9).
- Closing the streams first, or an open output pin alone, is clean on both.

## Fault

On the VMM kernel PortCls is not told of a surprise removal. A MIDI capture
pin holds a queued read that PortCls retires only on a service request or a
client close, neither of which comes once the device has gone. On ME the
pin's KS state change and KS reset retire it. On 98 SE PortCls remove does
not return even after both.

## Sequence

On Windows 9x (VMM kernel only; NT paths are unchanged), when the remove
request arrives:

1. Close admission of new creates.
2. Stop the MIDI glue (or the audio glue). With the transport still alive
   the connection-state request of step 4 did not return on 98 SE.
3. Request D0 if the registered adapter was last powered down.
4. For each live capture pin, set the connection state through a kernel-mode
   `IOCTL_KS_PROPERTY` to PAUSE if the pin is running, then to STOP.
5. Send `KSRESET_BEGIN` and `KSRESET_END` to the same pin.
6. Pass the remove to PortCls.
7. On the first miniport release at PASSIVE on that thread, take the
   release hold if the device is in D0, had no surprise removal and
   has streams, open files or dispatches left. Keep the FDO referenced
   and its accounting linked until PortCls returns.

Capture reads are not rejected at any point and a capture read after the glue
stop returns success with zero bytes (decision 779, unchanged). A terminal
read status was tried: on 98 SE the client then re-submitted the read at
once, about a million times, and the removal thread never ran again.

Normal operation uses kernel timed waits. On VMM, an owning glue switches
its WDM host and bound URB adapter to iteration-bounded stalls when it
starts stopping, so thread joins and URB drains work with a frozen
interrupt clock. The common removal entry closes create admission and
invokes the FDO's shutdown before any D0 request or pin reset. A shared
MIDI child only closes its own gate. Ordinary power transitions leave the
wait mode alone.

A standalone MIDI open at PASSIVE on VMM gives the previous close up to
200 steps of a 10 ms relative delay to finish, leaving as soon as the
closing slot is free and reading no clock. The wait must yield: the
deferred destroy worker that clears the slot runs on the same single
processor, and a busy stall wait here kept it from running, so every
reopen during a close spun for 2 s and then failed with 80000011
(STATUS_DEVICE_BUSY). The NT open path is unchanged.

The release hold retains the 10 ms relative delay from the earlier
hold. It exits after 25 consecutive quiet steps or 500 steps total, without
reading a clock. A step is quiet when no published stream awaits destruction
and no file dispatch is active or ran during the delay.

On ME every unplug with ports open ran the hold to its 500-step cap (hold
end 000001f4, G HOLD ms 5.5 to 6.4 s), never to the 25-step quiet exit: the
quiet run is not reached while PortCls still has the opened pins' streams
and dispatches in flight, so the cost of an ME unplug with ports open is
about 5 s. The cause of the missing quiet exit is not identified; the cap
is what ends the hold. On 98 SE the output-only hold ended on the
25-quiet-step exit (hold end 00000019) after about 1.6 s.

The delay is a sleep and needs a running timer; only the count bounds it. A
stalled 98 SE capture removal never reaches the hold (PortCls does not return
before the first miniport release there), so the dead clock of that hang is
not something the hold can wait on.

A Windows 98 SE guest run with only the output pin open stalled in the
output file's close after the release hold was removed. The queued stream
destruction completed, and PortCls remove did not return. With the earlier
hold, PortCls returned after the hold ended. Closing streams before unplug
was clean in both runs.

## Readings

Final package, model device on UHCI, headless guest runs. Each leg's G lines
and the guest-side trace were read; the queue's exit code is 1 on every leg
because of model-side checks that do not apply on 9x.

Windows 98 SE. Output-only unplug: G STOP PASS with marked=1 and the close
about 2039 ms, G HOLD PASS (hold end 00000019, the 25-quiet-step exit),
remove PortCls out, no create refused with 80000011. Closed-first unplug:
G STOP PASS with marked=1 and the close about 2033 ms, no create refused
with 80000011. Its verdict is judged from the debugcon remove trace, which
has both lines:

    rdcumidi: remove PortCls in c1401c08 00000000 00000000 00000000
    rdcumidi: remove PortCls out c1401c08 00000000 00000000 00000000

The closed-first leg's "G HOLD FAIL" (gone=0, how=quiet, ms about 120000) is
a rig artefact by construction: the guest's closefirst mode is a quiet mode
that only sleeps and never polls for the device, so it cannot report gone.
Every 98 SE leg also prints "G DEVICE absent", "G WAIT installed=0" and
"E0 EXIT install 1" from the first boot, where the device appears only on
the next boot; that is the rig's install pattern, not the driver's, and the
G STOP and G HOLD lines come from the later boot.

ME. Default unplug with both pins open, twice, and output-only once: each
G HOLD PASS (gone=1; the hold ran to its cap, hold end 000001f4, ms 5.6 to
5.8 s), G POWER PASS, G STOP PASS with marked=1 and the close about 2030 to
2040 ms, remove PortCls out, G END, and no create refused with 80000011.

Earlier packages: with stall waits on for the whole binding the 98 SE close
took 5.3 to 5.5 s and failed G STOP; with the stall wait in the MIDI reopen
two of the three ME runs of that package (output-only and the first default
run) refused 29 creates each with 80000011 and lost the boundary marker
(marked=0), while the second default run had none and marked=1. Both are
gone in the final package. The guest's G STOP now fails when marked=0.

The rig is `tests/guests/midi` on the `wt/midireal` branch at commit
c8f8eef3 (its hold modes `closefirst` and `outonly` and that marked gate);
the guest program of the final package is built from it. The 98 SE unplug
with the input pin open remains the documented limit.

## Pin identification

PortCls hands the driver no list of pins. The create dispatch wrapper
reserves a file entry per create. A successful `Mini::NewStream` reports its
direction to the innermost active create of the same device and thread; the
KS pin name gives a fallback. A pin of unknown direction that has proved it
can take a request is reset after the capture pins; known render pins are
not. On 98 SE the pin name carried no usable pin id, so correlation with
`NewStream` is what identifies the capture pin there. `rdcuaud` shares the
accounting (`rdcumdfo.h`) for its MIDI children and its WaveCyclic capture
pin.

## Dispatch wrappers

Create, cleanup, close, read and `IOCTL_KS_READ_STREAM` are wrapped on the
VMM kernel. Create, close and cleanup pass to PortCls on the caller's IRP
frame. Only the teardown of the one file a reset is working on waits for
that reset pair. Teardown that unlinks a tracked file counts as a dispatch
until the PortCls call returns. Removal drains dispatches again after the
reset pass. The last dispatch queues the continuation. Once PortCls is
entered, cleanup and close still count through the return of their dispatch
frames, including closes of files already unlinked by cleanup. They can
finish after the hold runs out and look up the accounting by the referenced
FDO. Removal unlinks the accounting and frees remaining entries after
PortCls returns.

## Trace

`scripts/build-midi.ps1 -LogE9` (and the audio build's trace switch) send
stage lines to QEMU's debug console on port 0xE9: `pnp remove in`, `wg stop
in/out`, `create in/out`, `create name`, `create classify`, `new stream
file`, `remove pins n`, `remove pin`, `remove state pause|stop`, `reset
ioctl in/out`, `remove PortCls in/out`. Ordinary builds contain none of it.

## Checks

Host: `scripts/test-urbad.ps1` (normal VMM timed waits, a yielding
count-bounded MIDI reopen wait with a closer that completes while the opener
waits, glue stop with a frozen interrupt clock,
file accounting, the sequence and the read after the stop, with altered
copies), `scripts/test-aufw.ps1` and
`scripts/test-aufe.ps1` (audio, including capture shutdown with a frozen
interrupt clock). PortCls and KS timing need a guest: ME and 98 SE model
runs of `tests/guests/midi/run_midig.py` (the `closefirst` and `outonly`
hold modes must stay clean) and the audio rig step `unplug-while-recording`
(`tests/guests/audio/run_audg.py`).

## Not done

- Windows 98 SE with an open MIDI input at removal (above).
- `rdcuaud` unplugged while recording has host tests only, no guest reading.
- A real device (Roland UM-ONE) with the changed driver.
