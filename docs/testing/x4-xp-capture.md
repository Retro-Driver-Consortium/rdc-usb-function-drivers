# X4 capture over EHCI and xHCI on XP SP3 and over xHCI98 on Windows 98 SE

These are emulator readings with the real Creative Sound Blaster X4
passed through QEMU's usb-host. Windows XP SP3 used its own EHCI driver
and the RDC xHCI driver in separate readings. Windows 98 SE used xHCI98
with usb-wdm-free's UAC 2.0 driver.
[Design record 0063](../design/0063-audio-urb-image-init.md) describes the
driver and its opt-in probe. Roadmap task 7.2-R tracks the guest reading.

## Capture payload stalls (finding F6)

### Initial d5 and r11 readings

final.realdev.wxp-x4-ehci-d5 records 5 s and then plays a 5 s 1 kHz tone
on the real X4 behind the guest's EHCI. The recording reads
`G REC ... done=0 bytes=397440 expected=960000 ms=50031` (serial-b2.log
line 4962), and the tone passes, with 960000 bytes in 5563 ms (lines 4965 and 4967).
The capture-only reading final.realdev.wxp-x4-ehci-rec-r11, from the same
package, completed 960000 bytes in 10266 ms.

The E9 trace of the two runs is identical from start through the end of
recording. Capture interface 5 selects alternate 1, and the stream starts
at 48 kHz (debugcon-b2.log lines 66 and 67, `stream start direction terminal hz status 00000001 00000006
0000bb80 00000000`). It then returns to alternate 0 (line 69), with no
error line in between. In the usb-host capture (usbhost-b2.pcap), both runs send the
same UAC2 clock and SET_INTERFACE requests before streaming. Neither run
sends a control request, endpoint reset or interface change while the
guest is recording.

The guest polls isochronous IN endpoint 81 throughout the d5 recording at
roughly 2000 packets per second (1666 to 2008 per second) for 50 seconds.
During the first 2.7 s, every packet carries 96 bytes, one 0.5 ms interval
of stereo 16-bit 48 kHz audio. After that, each group of about 32 packets
contains a run of about 10 zero-length packets with status 0. Thirty-two
is QEMU usb-host's default number of packets in each isochronous transfer.
From 5.75 s until the guest closes the stream, every packet is zero-length.
The per-second byte counts at the usb-host boundary are 184892, 191808,
186112, 121144, 105972, 5688 and then 0 for 44 seconds. r11 delivers about
192000 bytes per second for its full 10 s, with 131 zero-length packets
out of 20156.

The guest kept requesting data at the bus rate with an unchanged stream,
but payload delivery at the guest's usb-host boundary fell to zero. QEMU
usb-host returns the same zero-length packet when its completed queue is
empty or when the completed host packet has zero length. The guest
capture cannot distinguish those cases, so the cause remains open.
d5 shared the build host with another TCG guest,
final.realdev.w2k-umone-uhci-d5, which sent no isochronous traffic. The
QEMU error stream contains only `libusb_kernel_driver_active` notices.
Rerun with no other guest on the host and collect host-side transfer and
packet completion statuses and lengths alongside the guest capture.
The usb-host `isobufs` property keeps more host transfers in flight and
is a rig option to try if the shortfall recurs. `isobsize=1` stays out: record
0017, section 5.1, rule 3, forbids it on a high-speed isochronous OUT
endpoint by passthrough, and the X4 legs open its render endpoint in the
same device binding.

Both runs also show the half-speed capture that record 0017, section 5.1
(its table of real devices, the X4 row), already notes from usb-wdm-free's
X4 readings on XP ("capture on XP at half speed as with the simulator").
In each run WinMM received half of the capture bytes that crossed the usb-host boundary
while the stream was open: 397440 of 795616 in d5 and 960000 of about
1926600 in r11. Because r11's 5 s recording took 10.3 s, the result is
not caused by the stall. Render ran at the bus rate in the same d5 boot.
Whether the cause lies in this driver, in XP's stack or in QEMU's EHCI is
not read here; it needs its own investigation and host reproduction.
A rerun of d5, with no other guest on the host, must show the recording
completed (`done=1`, 960000 bytes) with sustained payload delivery at the
usb-host boundary and no prolonged zero-length run. Isolated zero-length
packets occurred in the completed r11 capture. A completion in about 5 s
would also answer the half-rate question.

### Host completion reading

In decisions.wxp-x4-ehci-rec-writeback, 94403 of the 94467 empty polls
on endpoint 81 consumed a ready, successful libusb packet descriptor
with actual_length zero. Only 64 found the copy queue empty. All 3043
host transfers completed successfully with 32 packet descriptors each
and no packet errors. Of these, 2945 transfers contained no payload.
The other 98 contained 2855 nonempty packets and 275564 bytes, all of
which reached the usb-host capture. Payload arrived in two bursts, at
0.049 to 0.171 s and 21.403 to 23.108 s after the first poll. Polling
continued to 50.326 s.

In QEMU's hw/usb/host-libusb.c (84f07211cc5b4fc6a371559bf8a5de4fb068e648),
usb_host_req_complete_iso queues the completed transfer (lines 522 to
543). usb_host_iso_data_copy takes the IN length from actual_length
(lines 647 to 671). usb_host_iso_data_in releases each buffer for
resubmission after the guest consumes its last descriptor (lines 685
to 710). The empty lengths are present when the callback receives
them. The successful stream start selects interface 5 alternate 1,
and the capture polls continue without a guest control, reset or
alternate change until capture ends. The PCM data in the nonempty
packets is zero in this reading with the input unconnected. F6 is the
loss of payload length, which is separate from the sample values.

The host device uses libusbK. In libusb 1.0.30,
libusb/os/windows_winusb.c lines 3307 to 3343 submit that backend's
IsoReadPipe with StartFrame zero (as soon as possible). Lines 3628 to
3641 copy the isochronous lengths and statuses from its packet context.
The trace does not say what was scheduled on the physical bus or whether
the X4 returned empty packets there. The refill dependency leaves host
scheduling sensitive to guest polling. Compare four and sixteen
usb-host transfers with 32 packets each, on the same idle host with
the same device, stream and input. Read the host completion runs and
inflight-queue stop and start events alongside the guest capture.
If needed, compare with a continuously resubmitted host capture and
observe the physical bus. The cause and correction remain open.

### Host buffer depth

Two XP SP3 EHCI emulator readings with the real X4 used the same
controller build and 32 packet descriptors per host transfer. With
four buffers, 70824 of 78734 endpoint 81 polls consumed completed,
successful zero-length descriptors. With sixteen, 25900 of 37052
did so. Another 66 and 52 polls, respectively, found the completed
buffer queue empty. The paired trace and capture agree on every
poll's address, status and length. Host callbacks accounted for all
755508 and 1064820 bytes at the emulator boundary, respectively.
WinMM received 378240 and 528000 of 960000 bytes in 50016 ms each.

There were 2211 all-empty callbacks out of 2462 at depth four, and
825 out of 1172 at depth sixteen. All callbacks completed successfully
with zero reported packet errors. In 2195 and 821 of the all-empty
callbacks, respectively, the capture ring had just drained its
in-flight list. This event is distinct from a guest poll finding
the completed buffer queue empty. The host capture resumes after
a 16.640 s payload gap at depth four. At depth sixteen the longest
gap between payloads was 0.048 s, followed by empty polls from
5.840 to 19.609 s after polling began. The deeper run's empty share
was lower, and neither run sustained delivery. Their polling spans
differ and each depth has one reading. Seven other emulator processes
were present at admission to each run. The host logs show that the
jobs' attachments to the same X4 overlapped. The endpoint 81 poll
windows in their captures are disjoint, with 37.291 s between the
last poll at depth four and the first at depth sixteen. Repeat the
comparison one guest at a time on an idle host with exclusive use
of the X4 before attributing the difference to depth.

The empty lengths enter at the host callback. Their association
with draining the in-flight list, and the change with depth, make
the guest-paced refill and host isochronous scheduling relevant.
The readings contain no physical USB transaction schedule or X4
responses on that bus. A host-side capture that keeps requests
submitted, with a simultaneous USB bus trace, is owed. If the
requests miss service, the Windows host libusbK and USB stack
maintainers need the scheduling trace. If requests reach the X4
and it returns empty data, the X4 firmware maintainer needs the
bus trace. The correction remains open.

### Four-buffer confirmation

The XP SP3 EHCI emulator run decisions.wxp-x4-ehci-f6-b4-confirm
used the real X4 with four host buffers. WinMM timed out at 65280 of
960000 bytes in 50015 ms. The host callbacks and capture both account
for 133836 bytes. Of 34212 endpoint 81 polls, 32746 consumed a
ready, successful descriptor with zero length, 64 found no completed
descriptor, and 1402 returned payload. The trace and capture agree
on each poll's address, status and length. Payload ended at 0.820 s
and polling continued through 18.652 s by the capture clock.

All 1071 host callbacks completed successfully with no packet errors.
Of the 1027 all-empty callbacks, 1021 drained the in-flight list.
Seven other emulator processes were present at admission, so this
reading did not provide the idle-host comparison. The queue held
decisions.wxp-x4-ehci-f6-b16-confirm after the four-buffer recording
check failed. There is no new sixteen-buffer reading.

F6 is a loss of payload already present in the host transfer results,
before XP or the RDC audio driver sees the packets. The results put
host refill and isochronous scheduling under suspicion, with no
physical-bus evidence to distinguish missed service in the host path
from empty packets returned by the X4. A continuously submitted
host-only X4 capture with a simultaneous physical USB trace is still
owed to distinguish those owners. The readings establish no F6
product fault in this repository. The
[traced RDC xHCI capture](#traced-capture-through-rdc-xhci) confirms
the same host callback origin on the separate xHCI path.

## Half-rate capture (finding F9)

### Initial byte counts

In three XP SP3 readings of the real X4 behind the guest's EHCI, WinMM
received half of the capture bytes that crossed usb-host on endpoint 81:
960000 of 1926612 in final.realdev.wxp-x4-ehci-rec-r11 (a 5 s recording
that took 10266 ms), 397440 of 795616 in final.realdev.wxp-x4-ehci-d5 and
182400 of 366540 in final.realdev.wxp-x4-ehci-d5b, a ratio of 2.00 to
2.01. The ratio holds in d5, where the bytes on the wire fell away after
2.7 s (finding F6), so the loss is in proportion to the bytes that
arrived, not to the time the stream ran. All three used XP's own EHCI
driver; the capture alternate is interface 5 alternate 1, stereo 16-bit at
48 kHz, endpoint 81 asynchronous with bInterval 3 (a poll every four
microframes), 96 bytes a packet at 2000 packets a second.

An earlier comparison suggested the loss was below the ring. usb-wdm-free's reading of the same function on XP SP3 under XP's
own EHCI with its X4 simulator (its testing record of the uac2 simulator
profiles, the XP section) counted 385632 capture bytes delivered by its
driver in 1070 transfers for a 2 s recording that took about 4.2 s, and
the simulator's 1 kHz tone arrived with every sample of one sign and no
zero crossing. A 1 kHz sine read 0.5 ms in every 1 ms is the same half
cycle each time, so both observations fit delivery of one of the two 0.5 ms polls of
each 1 ms frame on this endpoint.
Record 0017, section 5.1, says of usb-wdm-free's driver only that the X4
captured at half speed on XP, as with the simulator, and that the X4 and
the X1 played and recorded on XP x64 under xHCI98. Those readings did not count
what this driver's ring received, so they did not separate a loss
below the ring from one in PortCls.

### The URB boundary

The XP SP3 EHCI probe reading final.realdev.wxp-x4-ehci-rec-d5t
encountered the payload stall of F6. Its matching usb-host capture still
has 123 nonempty completions on endpoint 81 (11316 bytes). There are 61
pairs with the same EHCI descriptor address and different payloads, and
one nonempty completion paired with an empty one. The engine delivered
61 packets (5612 bytes), all 92 bytes, with at most four nonempty
packets per transfer.
WinMM reported 3840 bytes at the timeout. The engine retired about 250
transfers a second with eight requested packets, and reported a final
frame step of four. This reading places a byte shortfall before the
ring, even with both polls per frame present at the emulator boundary.
It does not give the lengths and statuses that XP returned for the
individual packets.

The adapter host test submits eight IN packets with the X4 capture
interval and gives the adapter both polls' lengths, including different
lengths in a pair. The adapter must return all eight and their sum. A
second transfer gives it a zero length on every second poll. The
adapter must pass through those zeros and return the sum of the other
four. This checks the completion mapping and makes the missing lengths
distinguishable from a lost transfer or a ring error. The adapter's
kernel host suite passed 612 checks in each of its four builds.

A separate x86 build of the kernel host suite enables
`RDCUAU_START_TRACE` and substitutes a counting trace sink. It reads the
raw header and eight packet lines for each of the first four eligible
completions. The fifth eligible completion and the empty, seven-packet,
OUT and failed cases emit no lines. Each case checks the returned packet
and transfer results. The trace build passed 817 checks with no failures.

### XP probe reading

The single XP SP3 emulator run decisions.wxp-x4-ehci-rec-f9 used the
real X4. WinMM timed out with 3840 of 960000 bytes after 50063 ms by the
guest clock, the same byte count as rec-d5t before the raw URB probe.
The four sampled capture URBs each had eight offsets from 0x000 to
0x700 in steps of 0x100. All 32 packet statuses were success and each
URB's error count was zero. The first URB had 92 bytes at index 6.
Each of the other three had 92 bytes at indices 0, 2, 4 and 6. Every
odd index was zero. The header totals were 92, 368, 368 and 368 bytes,
equal to the sums of the packet lengths.

In the matching capture, endpoint 81 had 1604 completions with status
zero. There were 61 pairs of different 92-byte payloads, each pair
sharing an iTD address, and 1482 empty completions. The 11224 bytes
at usb-host became 5612 bytes (61 packets) in both the audio engine
and the ring. The ring reports 3864 bytes copied on four calls with
zero refusals. XP's returned URB fields already show the alternating
zeros before the adapter maps them. The engine and ring preserve the
bytes delivered to them. The final reported frame step was four.

In QEMU 11.1.0 (84f07211cc5b4fc6a371559bf8a5de4fb068e648), the
usb-host capture records the synchronous USB result inside
usb_handle_packet, before ehci_process_itd sets the IN transaction
word's length from actual_length and clears Active. ehci_state_fetchitd
then writes the descriptor to guest memory. The capture gives the
iTD address but omits the microframe index, buffer address and
transaction word written back. The source uses a separate word for
each active slot and defers IOC delivery. This reading locates the
loss between QEMU's USB packet result and the completed XP URB. It
cannot tell whether both transaction words and data buffers reached
guest memory as scheduled or how XP retired the words it received.

This run also lost payload at the usb-host boundary. All the payload
arrived in the first 0.43 s of endpoint polling by the capture clock.
The last poll was at 2.71 s, and interface 5 stayed at alternate 1
for 3.91 s by that clock. The engine counted 392 transfers against
12478 in rec-d5t. The earlier run also delivered about 11 KB at
usb-host before going empty, without the new URB lines, but continued
polling for 50 s. The loss of host payload therefore reproduces F6.
The short poll span and the difference between the capture and guest
clocks are additional observations. The runs used the same XP base,
TCG configuration, EHCI and X4. The probe run was admitted with six
other guest processes present and opened a render alternate before
the recording. Their effects on the capture timing are unmeasured.
There is no evidence that the bounded URB trace caused the payload
collapse.

### iTD writeback and microframe timing

In decisions.wxp-x4-ehci-rec-writeback, all 97322 endpoint 81 completions
match the ordered iTD trace by address, status and length. All 52418
iTD writeback checks read back without a mismatch. For StartFrame
0x60513, four iTDs have eight 92-byte results, with distinct DMA
destinations at the XP offsets from 0x000 to 0x700. XP reports
[92, 0, 92, 0, 92, 0, 92, 0] with zero errors. Slot 0 accounts for
137736 bytes, the engine and ring totals. Slot 4 accounts for another
137828 bytes at the emulator boundary. The readback checks transaction
words.

The model services both slots at microframe 0 and requests slot 4's
IOC four microframes early, contrary to EHCI 1.0 section 4.7.1.
QEMU commit 6672e40fd6ef1727467e77c09ca7a18c266ad94a corrects this
timing defect. In hw/usb/hcd-ehci.c, ehci_state_fetchitd selects the slot
from FRINDEX, ehci_process_itd writes that word before raising IOC, and
ehci_work_bh commits interrupts after each periodic advance subject
to the interrupt threshold.

In decisions.wxp-x4-ehci-rec-itdtime with that correction, XP still
returns zero at all 16 odd indices in the four sampled capture URBs.
The even indices total 368, 368, 368 and 184 bytes per URB, with zero
packet errors. In the first 100 ms the capture has 27 nonempty same-iTD
pairs of [92, 92]. Across the run, the first and second members of
same-iTD pairs total 338148 and 339176 bytes respectively. Another
780 bytes are in single completions, for 678104 bytes at usb-host.
The engine and ring each receive 338048 bytes. WinMM gets 337920 of
960000 bytes in 50016 ms. After 29.425 s, all remaining polls through
54.033 s are empty.

The timing change corrects the model's early service. The alternating
URB loss persists between the emulator completion and XP's returned
packet lengths, so the cause of F9 remains open. Trace the timing
build's transaction-word writeback and XP's retirement of the
corresponding slots, including FRINDEX and IRQ delivery. Keep the
bounded raw URB trace in the opt-in x86 probe for that reading.
Release builds exclude it.

### IRQ trace on the timing build

In decisions.wxp-x4-ehci-f9-timing-trace, endpoint 81 delivered
123 nonempty packets and 11316 bytes. There were 59 iTD pairs
with two nonempty packets. Payload ran from 0.030 to 0.175 s by
the capture clock and polling continued through 41.159 s.
The engine and ring each received 5520 bytes. WinMM returned
3840 of 960000 bytes after 50031 ms by the guest clock.

For StartFrames 0x61c18 and 0x61c1c, XP returned 92 bytes at
each even index and zero at each odd index, with every packet
status successful. Of the other two sampled URBs in this
stream, one has a packet error at even index 4. One descriptor
line at odd index 1 in the other was interleaved with a ring
trace line. All fifteen readable odd indices returned zero.
The EHCI trace records iTD visits and interrupt state, including
USBINT assertions at microframe 4, and reports no DMA errors.
It records neither the transaction words read by the guest
nor the instruction that read them. iTD addresses and frame
indices recur, so these visits and IRQs alone cannot establish
XP's retirement sequence.

A CPU memory read trace can distinguish reading slot 4 before
writeback, reading it after writeback and discarding its length,
and retiring without reading it. Match the instruction address,
loaded value and physical iTD address to the capture and IRQ
trace, then compare with the returned URB. The raw URB still
places the loss before the class adapter. A model or driver
correction and a sustained capture remain owed.

### Retirement reading held

The four-buffer confirmation also reproduces the alternating zero
lengths. For StartFrame 0x52d40 the writeback trace has four iTDs with
92 bytes each in slots 0 and 4, with distinct DMA destinations. The
first slot 4 word changed from 0x81008900 to 0x005c8900 at FRINDEX
0x2a00. The model's readback agrees with its write, and all 19715
writeback checks in the run have zero mismatches. XP returned
[92, 0, 92, 0, 92, 0, 92, 0] in that URB with zero errors. The
four-buffer run used the original timing with writeback tracing, so
the readback value is the model's observation, with no CPU load traced.

The queue held decisions.wxp-x4-ehci-f9-retire because its prerequisite,
the sixteen-buffer run, was itself held. The retirement probe never
ran. Whether XP reads the slot 4 word and what it sees remain unknown.
The existing timing correction fixes the early model service, but the
loss persists with the correction. Neither the model's own memory
readback on the original timing nor the IRQ trace on the corrected
build settles whether the remaining loss is in the model or in XP's
retirement. The loss is visible in the completed URB before the adapter.
The readings establish no F9 product fault in this repository.

Run the retirement probe on the timing build and match the slot words
and CPU reads to the same nonempty capture pairs and returned URBs.
The probe remains opt-in, and the regular x86 and amd64 audio images
exclude the raw URB trace.

### Retirement reading on the timing build

In the single XP SP3 emulator reading
decisions.wxp-x4-ehci-f9-retire-r2, the CPU probe's exit callback
reports zero samples in the EHCI log. This confirms that the probe
loaded. Its filter required a 112-byte maximum in the iTD. All 249
endpoint 81 iTD addresses from the USB capture appear in the EHCI log
with a 256-byte maximum. Some of those addresses also appear with a
112-byte maximum. The filter cannot recognize a capture iTD with the
256-byte maximum, so the zero count leaves XP's loads of slots 0 and 4
unknown.

The USB capture has 122 nonempty completions of 92 bytes, for 11224
bytes. It has 60 adjacent same-address pairs with two nonempty results.
For StartFrame 0x82936, XP returned [92, 0, 92, 0, 92, 0, 92, 0] with
zero errors. Two other sampled URBs have the same lengths and statuses.
The audio engine and ring each counted 5612 bytes. WinMM returned 3840
of 960000 bytes after 50016 ms by the guest clock.

Repeat the retirement reading with the 256-byte filter. Match slot 0
and slot 4 CPU values and instruction addresses to the same physical
iTDs, frame and IRQ events, and returned URBs. The model and XP are
still possible owners of the loss. The returned URBs contain the
alternating zeros before the class adapter maps them. The reading
establishes no F9 product fault in this repository.

### Retirement probe startup on the timing build

In the single XP SP3 emulator attempt
decisions.wxp-x4-ehci-f9-retire-r3-rq, XP staged the audio package and
shut down. The emulator exited at the start of the probe-enabled boot
with host exception 0xc06d007e. The host crash report lists the probe
library among the mapped modules. The corrected-filter library lacked
the delayed-import hook that resolves its emulator calls to the
running executable. The EHCI and guest logs for that boot are empty.
There is no probe exit count, transaction-word read, USB packet capture
or returned audio URB from this attempt.

The probe linked with the hook initialized and emitted its exit count
in a host test with stub callbacks. The XP reading is still owed.
Ownership of F9 remains open between the EHCI model and XP's EHCI
driver. The prior readings place the loss before the class adapter and
establish no F9 product fault in this repository.

### Linked retirement probe on the timing build

In the single XP SP3 emulator reading
decisions.wxp-x4-ehci-f9-retire-r3-linked, XP read slot 0 once at
PC 0xf7affb61 for each of the 156 capture iTDs. The trace shows no
slot-4 read at the retirement PCs.

At StartFrame 0x88087, the four iTDs at 0x063e9700 through 0x063e9a00
each had two successful 92-byte endpoint 81 payloads in the USB
capture. An interrupt with USBINT set was asserted at FRINDEX 0x0454,
slot 4 of the last frame. XP then read slot 0 of iTD 0x063e9700 at
PC 0xf7affb61, obtaining 0x005c0000. The same sample's snapshot showed
slot 4 at 0x005c8100. All four iTDs have a completed 92-byte word in
each of the two slots at retirement. The four iTDs for StartFrame
0x8808b show the same sequence. Both returned URBs have
[92, 0, 92, 0, 92, 0, 92, 0] with zero errors, before adapter mapping.

In the XP SP3 reference `usbehci.sys` version 5.1.2600.5512, SHA-256
`90eba8baf45932b453d905edf2bdddf3a432bfd50b9f7df58cdeae98d11c2e2f`,
the observed slot-0 load maps to RVA 0x0b61 at base 0xf7aff000.

Both captured configurations (`sbx4-config0.hex` and `sbx4-xpconf.hex`)
give interface 5 two capture alternates on endpoint 81. Both have
bInterval 3, so choosing the other alternate preserves the four-
microframe period. A shorter URB still uses two packets per frame.
The documented URB fields provide no transaction-slot selection.
These checks leave the X4 with no class-driver request that can
recover the missing result on XP EHCI.

The USB capture contained 11224 bytes, with 60 pairs of two 92-byte
payloads. The engine and ring counted 5520 bytes each. WinMM returned
3840 of 960000 bytes in 50016 ms by the guest clock, and the queue
recorded exit 1 on the recording check. F9 is in XP SP3's `usbehci.sys`
retirement, outside this product. Task 7.2-R remains open.

### Slot-1 retirement confirmation

The single XP SP3 emulator reading decisions.wxp-x4-ehci-f9-slot1
used the corrected EHCI timing build and the real X4. The probe
recorded 4096 samples. At PC 0xf7affb61, XP loaded slot 0 followed
by slot 1 for each of the 158 capture iTDs observed at that PC.
No slot-4 load appears for those iTDs at the retirement PCs
0xf7affb61, 0xf7affbe0 or 0xf7affc27.

The USB capture and controller trace match four iTDs to each
returned URB by StartFrame and frame order. StartFrames 0x6ba58,
0x6ba5c and 0x6ba60 use iTDs 0x06413800 through 0x06413b00,
0x06413c00 through 0x06413f00 and 0x06414000 through 0x06414300,
respectively. Each iTD had two successful 92-byte endpoint 81
payloads. For example, XP loaded 0x005c0000 from slot 0 of
iTD 0x06413800, then loaded 0x00000000 from slot 1 at the same PC.
The snapshot at each load showed 0x005c8100 in slot 4. On all
twelve matched iTDs, the slot-1 load returned zero while the slot-4
snapshot held a completed 92-byte result. All three URBs returned
[92, 0, 92, 0, 92, 0, 92, 0] with zero errors before adapter mapping.

WinMM returned 3840 of 960000 bytes in 50047 ms by the guest clock.
The queue recorded exit 1 on the recording check. Task 7.2-R remains
open.

## The xHCI capture repeats

xHCI98's run 47, section 9, records Windows 98 SE with usb-wdm-free's
UAC 2.0 driver and the real X4 in Sound Recorder. Recording ended at
the unplug 10 s into each trial and the shell answered in two trials on
xHCI98 3.4.1.0 and three on the later test image. That record gives no
byte count. A separate [98 SE passthrough reading](x4-passthrough.md)
with the RDC xHCI test driver and the same audio control completed
144,000 frames at 48 kHz stereo 16-bit (576,000 bytes) in 94,630 ms.

The two capture-only repeats in record 0063 use the real X4 by
passthrough on QEMU xHCI, with the RDC host and audio drivers on XP SP3
and xHCI98 3.4.1.0 with usb-wdm-free UAC 2.0 on Windows 98 SE. The
USB host trace and pcap were kept for both. WinMM counts and timing
were recorded on XP SP3. The initial Windows 98 SE attempts stopped
before WinMM ran. The [completed 98 SE capture](#windows-98-se-completed-capture)
is recorded below.

In a single XP SP3 emulator attempt, the PCI devnode started on
rdcuxhci. SetupAPI matched the RDC root hub with its INF but blocked
the unsigned automatic install (E358 and E122, error 1168). The rig
cancelled the follow-up wizard and checked only the controller before
the plug. The host opened the X4 and QEMU put it on port 1 at 480 Mb/s.
The controller logged a port-status event. Its root hub PDO never
received START_DEVICE, the bus addressed no devices, and the capture
contains only its file header. The host's configuration trace is
from opening the physical X4. The guest did not read that
configuration or reach the IAD split, and MI_03 did not appear.

The XP rig now checks the root hub before plugging and the X4
composite parent before the class install, with Have Disk for
either unsigned devnode that needs binding.

### XP SP3 with the RDC xHCI driver

In a single emulator reading with the real X4, the RDC root hub,
composite parent and audio function started. WinMM listed one RDC input
and one output. Recording returned 28,800 of 960,000 bytes in 50,016 ms.

The endpoint 81 capture at the emulator's USB device boundary contains
17,896 successful completions, of which 17,590 are empty. The other 306
carry 28,960 bytes, in three bursts with a gap of nearly three seconds.
Before the playback alternate was first set, the host trace records
142 starts and 142 drains of the endpoint 1 isochronous ring. The audio
engine counted 2,237 eight-packet transfers and 28,960 bytes, with zero
errors. The capture ring counted the same bytes.

F6's empty-packet symptom occurs on RDC xHCI. The payload is already
short at the emulator's USB device boundary. The stock trace records
the host ring draining but has no callback packet lengths. It leaves
open how many zero-length completions consumed an empty host descriptor
and how many found no descriptor ready. The physical bus has yet to be
read. F9 applies to the separate EHCI retirement path.

### Windows 98 SE with xHCI98

In a single emulator reading with the real X4, xHCI98's controller and
root hub started and usb-wdm-free's UAC 2.0 driver registered active
capture and render interfaces. The setup-dialog wait expired while
the host was still walking the hardware wizards. The rig skipped the
WinMM call and the restart. The USB packet capture shows no stream
alternate selected and no isochronous packets.

The earlier RDC xHCI test-driver reading used the same clean base and
UAC 2.0 image. Its first plug and install exposed only a capture input
with a zero format mask. After unplugging and restarting, the next
plug exposed both directions and the recording completed.

### Traced XP SP3 repeat

In a single emulator attempt with the real X4, the controller, root
hub, composite parent and RDC audio function started, with the same
staged image hashes as the earlier capture. Wave and Topology
subdevice registration and both physical connections succeeded.
AudioSrv was running and the Drivers32 wave entry named wdmaud.drv.
RDC capture and render interfaces were active. SysAudio's virtual
interface and the software enumerator's WDMAud interface were
absent at both stack snapshots. Both were active after the wave
wait in the earlier capture. The earlier SetupAPI log also records
copying sysaudio.sys from the inbox cabinet and processing its
service section.

WinMM returned zero input and output devices on all thirteen
listings. The capture open found no device. The USB capture has
158 records, with one SET_INTERFACE request for alternate zero
on interface 3 and no isochronous traffic. The host trace has no
isochronous callback or slot event. The audio driver logged no stream start.
The initial controller diagnostics show zero isochronous packet and
missed-service errors. This reading stopped at system audio
publication, before any capture could exercise the transfer path.
The cause of the missing software interfaces remains open. The
earlier reading still shows F6's empty-packet symptom on RDC xHCI.
The [later traced capture](#traced-capture-through-rdc-xhci)
separates completed empty host descriptors from polls with no
descriptor ready.

### Windows 98 SE with the restart request

In a single emulator attempt, xHCI98 and the usb-wdm-free audio
driver started, with active capture and render interfaces.
The setup-dialog wait returned ready after 286 seconds. SysAudio
and KMixer still had no started devnodes when the rig asked for a
restart with the X4 attached. The install boot timed out after
300 seconds and the host ended it. No new boot ran the WinMM
probe. The 150 USB capture records contain no interface alternate
selection and no isochronous traffic.

The earlier completed recording used the same base, stock
emulator and UAC 2.0 control image, with the RDC xHCI test image
and a standalone WinMM probe. It checked WinMM on the first plug,
unplugged before asking the guest shell to restart, and checked
WinMM again after reattaching on the next boot. That order yielded two
outputs and one input, then playback and a completed recording.
The scratch wrapper `x4t-launch.py` checks that the X4 is detached
before invoking the same shell restart command and keeps the restarted
boot's capture and diagnostics.

### Traced capture through RDC xHCI

In a single XP SP3 emulator reading with the real X4, `x4t-launch.py`
detached the device before restarting and reattached it on the next
boot. The RDC controller, root hub, composite parent and audio driver
started.
WinMM listed one RDC input and one output. Capture on endpoint 81,
interface 5 alternate 1, returned 180480 of 960000 bytes in 50063 ms.
The recording check failed.

All 534 host libusb callbacks completed successfully, with 32 packet
descriptors apiece and no packet errors. In 443 callbacks every
descriptor was empty. The callbacks held 1874 nonempty descriptors
and 181008 bytes. Of 17016 endpoint 81 polls, 15107 consumed a ready,
successful zero-length descriptor, 35 found no descriptor ready, and
1874 carried payload. The last payload was at 1.564 s and polling
continued to 8.993 s by the capture clock, measured from the first
poll.

The scratch wrapper `x4t-launch.py` enabled `usb_xhci_queue_event`.
The slot trace, USB packet capture and xHCI transfer events agree on
all 17016 addresses and lengths. The 32 sampled URB lengths agree
with the corresponding packet capture in order, and the engine and
ring each counted 181008 bytes across 2127 eight-packet transfers
with zero reported errors. Capture through RDC xHCI bypasses XP's
EHCI retirement path (F9), with no alternating payload loss from the
controller events to the audio engine. F6 is already present in the
Windows host's libusb completion results, before the emulator copies
them. The host ring drained 490 times. The trace has no physical-bus
timing to distinguish the effect of guest-paced host refill, missed
service on the Windows host, and empty X4 responses.

### Windows 98 SE setup wait argument

In a single emulator attempt, xHCI98 and the usb-wdm-free audio driver
started and published active capture and render interfaces. The
batch generated by `x4t-launch.py` passed 420 seconds to the `wait9x`
helper, which accepts 1 through 300 seconds. The helper returned
argument error 2 before printing a wait result. The batch took its
setup-dialog exit and printed G END. There was no restart request,
next boot or G WAVE line. All 144 USB capture records were control
transfers. The scratch wrapper `x4u-launch.py` calls `wait9x` again
for another 300 seconds only if the first 300-second wait times out.

### Windows 98 SE completed capture

In the single emulator reading decisions.x4y-98se-xhci98, the
`x4p/x4y` scratch rig staged the drivers and xHCI98 started. The rig
confirmed the X4 was detached before requesting a shell restart
through the serial helper, as in the earlier passing `realx4/s1`
setup. The guest acknowledged the restart over COM2 and exited.
The rig reattached the real X4 on the next boot.

Setup settled and `uac2wdm.sys` started. WinMM listed two outputs
and one input for Sound Blaster X4 (wdm-free). The capture returned
960000 of 960000 bytes at 48 kHz stereo with `done=1`. The 5 s
of audio took 162492 ms by the emulator guest's clock. The input
was unconnected, so the samples were not judged. The run exited
with status 0. The F6 capture shortfall was not seen in this reading.
