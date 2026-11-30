# The test set's rdcuuac1.sys on Windows 98 SE in QEMU

Readings of design record 0015, section 6, on the test set's driver: `rdcuuac1.sys`, built here by `scripts/build-test.ps1` from `src/test/audio` (usb-wdm-free's `uac1`, record 0015, section 5), installed on Windows 98 Second Edition in QEMU for QEMU's `usb-audio` under rdc-usb-windows's xHCI driver, `rdcuxhci.sys`, and played. It is the reading rdc-usb-windows made with usb-wdm-free's own binary (its `docs/testing/uac1-w98se-qemu-audio.md` and issue 0019, "How audio is read on Windows 98 SE"), made again with the binary built here, to the same method. Every reading here is an emulator reading, in QEMU, under TCG, on one overlay of one installed image, each start read once; nothing was read on a real machine or with a real audio device.

## Answer

**With `rdcuuac1.sys` bound to the audio function, Windows 98 SE played every sound it was given, each tone to within its last 0 to 11 ms in the capture, and did not stop.** Two cold starts played files: seven plays in the first (`b4`: three of a 7.9 s tone, two of a 3.0 s tone, two of `CHIMES.WAV`) and, in the second (`b5`), a Notepad control, four plays and a mixer test of five more, besides the logon, program-start and shutdown sounds. In the captured WAV each tone is there for its whole length but its last few milliseconds, with no sound missing inside it; the desktop answered after every play; each start ended with the controller halted. The trace holds no reset of a pipe (function 0x1E), no request answered with an invalid pipe handle and no fault; every failure, refusal and missed-service counter read 0 but one count of the bus's unanswered QueryInterface requests (below). **The reading agrees with the upstream binary's in the points of its record**, with these differences:

1. **The hole near the start of each stream is not always 14 ms.** The upstream reading found 14.0 ms in every play. Here the hole in a stream's first 33 ms is 14.0 ms in 9 of 13 tone and chime streams, 10.0 ms in one and 18.0 ms in three (tables below). A hole of the same kind is in each stream of the tones and of `CHIMES.WAV`. Silence was put in and no sound was lost at the start: the tone's phase after the hole is the source's moved by the hole's length, to within the fit. Where the holes come from (QEMU's device or its audio back end at a stream's start, the timing of the stream's first requests, or the driver's queue) was not read.
2. **The tone's end is short by up to 11 ms.** The capture holds the source's length less 0.0 to 11.0 ms: in the first start 6.7, 4.7, 11.0, 3.7 and 4.0 ms, in the second 0.0, 0.0, 0.0, 3.0 and 0.0 ms. The upstream reading's spans (7.907 s for a 7.900 s source with a hole of 14 ms) are consistent with the same shortfall, but that record read in 5 ms blocks, one or two of which cover it, so it does not show one. Where the end goes, and whether the driver or the capture loses it (the stop of the stream with a few milliseconds queued, or the capture's own end) was not read.
3. **A volume and mute reading and a QueryInterface count are new** (below).

What is as the upstream record has it: the first play after the install, before a restart, found no sound device ("Sound Recorder cannot record or play back because a sound device is not installed"); after the restart every play worked; each play begins with a short quiet sound of Windows' own (0.148 s, peak 463; Notepad started from Start, Run made it alone); the tone's peak in the capture is half the source's (7,962 of 16,000, 7,961 for the 1 kHz tone); the two channels of a tone are the same, sample for sample; `USBAUDIO.SYS` is on the disk (40,272 bytes, the CD's) and is not the audio function's driver.

**Not read**, so task 0.12 stays open: **recording** (Sound Recorder's record button was reached neither by its keyboard focus nor by the host's mouse control in the time this reading had, and QEMU's `wav` back end has no input), and **the return to Windows' own driver** (`usbaudio.sys` stops Windows on this device, rdc-usb-windows issue 0019, and was not tried).

## What was read

This repository at `dev` commit `ccaeab1`, branch `wt/uac1rd2`. The driver built here, from the files of `src/test/audio` as they are at that commit:

| File | Bytes | SHA-256 |
|---|---|---|
| `rdcuuac1.sys` | 68,672 | `54391fa325bde6b208263eef1257e110a7e0a26f4dabf2bd7bf2d1ba2ef3e0b4` |
| `rdcuuac1.inf` | 4,659 | `57bbb6bd92ccbc9263e1666031e4cdebec416f3fad0fc71b9579e9e489d27687` |

`scripts/build-test.ps1` passed every check (nine counted strings, the import check against the Windows 98 first edition and Second Edition lists, the PE header); the linker stamps the time of the link into the image, so another build has another hash. It used MSVC 6.0 (`cl` 12.00.8804) and the Windows 2000 DDK 5.00.2195.

The xHCI driver, rdc-usb-windows `dev` at `8e2a026`, the test build (`scripts\build-wdm.ps1 -Arch x86 -Flavour qemu`) with the Windows 2000 DDK and WDK 7.1; the folders of rdc-usb-core it stages from are those of the commit its `src/wdm/core.commit` names (`f32a14bff4abfdbef71220867274ce038e2408e4`), which a later checkout of rdc-usb-core held, as the build checked:

| File | Bytes | SHA-256 |
|---|---|---|
| `rdcuxhci.sys` | 611,727 | `c6a6224a45018189e8320726d90b32c6252d631933a1b0529cdc314a50a83aec` |
| `rdcuxhci.inf` | 49,195 | `6b5d0d76b46de04915ce75650a5daa95f47040c722ac83c613ef23ddd8a63734` |
| `rdcuhlpr.sys` | 13,952 | `a618ea5c1e63d612ed3ddbb36149580be1fc78c19a0d9996fd063f602e5c26f7` |

The guest: QEMU 11.1.0 (commit e470268ff4), TCG, one virtual processor, `-machine pc -cpu pentium3 -m 256`, standard VGA, no network, a new qcow2 overlay of xHCI98's `win98-clean.qcow2` (Windows 98 4.10.2222 A with NUSB 3.3; SHA-256 `827f89f593c70f0cc310dd3a73b8c8f5c4ddebfb45c2ed5aed4fb876150d56ee`, only read; the overlay deleted after), the medium (QEMU's `vvfat` over a folder, `snapshot=on`) on IDE 0 slave, the Windows 98 SE CD (SHA-256 `c048c31e414e3fe4fec1cdbba42c62452f7df5e9f3afd62464823de4def7f584`) read-only on IDE 1 master, `-device qemu-xhci,p2=4,p3=0`, port 0xE9 to a file, started with rdc-usb-windows's `tests/guests/rdcu-9x/vm9x.py`. The audio: `-audiodev wav,id=snd0,path=<file>`, one file per start, and `usb-audio` on root port 4 with `audiodev=snd0` (hot plugged for the install, on the command line after). The captured file is 44,100 Hz, 16-bit stereo, the back end's own format; its RIFF and data sizes stay 0 when the guest switches the machine off, so it was read with its 44-byte header skipped.

The files played: two tones made for this reading, 16-bit stereo sines at a peak of 16,000, the same in both channels: `T44.WAV`, 440 Hz at 44,100 Hz for 7.9 s (1,393,604 bytes, SHA-256 `c551b60319e853781bbc980dd0189831a3b16b43a0a17b1cb97ff354c33eb110`) and `T48.WAV`, 1 kHz at 48,000 Hz for 3.0 s (576,044 bytes, `5a972fcb534d578a9d6944e1b80d77b840e75ebf00b2b313596f4a345fede1ff`); and Windows' own `C:\WINDOWS\MEDIA\CHIMES.WAV`. Each played with `sndrec32 /play /close <file>` from Start, Run.

How the capture was read: the left channel in 5 ms blocks, the amplitude of 440 Hz and of 1 kHz in each (Goertzel), a tone's burst where the amplitude stays above 1,500; then, sample by sample, the first sample over 300 in magnitude, every run of 20 samples or more at or under 300 (a hole), the tone's last sample before a run of 100 such samples, the content as the burst less its first hole, against the source's length; every 1 ms window of a tone for a maximum under 4,000 (under half the tone); the left channel against the right; and, for the phase, the source's sine fitted by correlation to the 1,000 samples starting 400 samples after the hole, over offsets of -200 to 900 samples. The driver's counter block (`xhci_counters.h`, its address the trace's "counters VA low") was read from the running guest with QEMU's `memsave` after the last play of each start and decoded field by field (328 fields in 1,464 bytes).

## The install and the starts

Start `b1`: the Add New Hardware wizard for "PCI Universal Serial Bus", `D:\RDCU`, "USB 3 Controller (Red Hat QEMU xHCI) (RDC)", Windows' CD for `usbd.sys` (`E:\WIN98`), the restart.

Start `b2`: `usb-audio` plugged on root port 4 with `device_add`. The wizard for "USB Audio Device", "Specify a location" `D:\UAC1`: "Windows has found an updated driver for this device, and also some other drivers that should work with this device", the updated driver "USB Audio 1.0 for testing (RDC)", recommended, taken. No file was asked for during the copy; after Finish Windows asked for its CD once, for `ks.sys`, answered `E:\WIN98`, and asked nothing more. A play then, before any restart: "a sound device is not installed". `RDSNAP` was run, then the restart.

What the device had after the install (`RDSNAP` in start `b3`): the function `USB\VID_46F4&PID_0002&MI_00`, compatible ids `USB\CLASS_01&SUBCLASS_01&PROT_00,USB\CLASS_01&SUBCLASS_01,USB\CLASS_01`, `DeviceDesc` "USB Audio 1.0 for testing (RDC)", `Mfg` "Retro Driver Consortium", class `MEDIA`, problem 0; `SYSTEM32\DRIVERS` holds `RDCUUAC1.SYS`, `KS.SYS`, `SYSAUDIO.SYS` and `USBAUDIO.SYS`. A speaker icon is in the taskbar from the first start after the restart.

Start `b3` was void as a reading of the plays: the script that typed the play commands gave `sndrec32` a path with a stray character, so it answered "Cannot open" seven times and played nothing; its capture holds only Windows' own sounds for the error boxes and the program starts, and it is not counted among the plays. Its counters and trace are kept and agree with the others. Starts `b4` and `b5` are the two cold starts of the plays.

## The plays

Start `b4` (cold, the device plugged from the start), in the order played; times are in the capture. "Hole" is the first run of silence of 20 samples or more inside the sound, 20 to 33 ms after it starts; "content" is the sound's length less that hole, against the source's.

| # | Sound | Starts at | Hole | Content against the source | Windows after it |
|---|---|---|---|---|---|
| - | Logon sound | 0.4 s | not read (music) | - | desktop |
| 1 | `T44.WAV` | 9.046 s | 9.98 ms, 29.3 ms in | -6.71 ms | desktop, Sound Recorder closed |
| 2 | `T44.WAV` | 17.847 s | 13.99 ms, 29.3 ms in | -4.72 ms | the same |
| 3 | `T48.WAV` | 26.656 s | 14.01 ms, 30.0 ms in | -11.02 ms | the same |
| 4 | `CHIMES.WAV` | 30.568 s | 14.0 ms, 20.7 ms in | not read | the same |
| 5 | `T44.WAV` | 32.114 s | 13.97 ms, 29.3 ms in | -3.67 ms | the same |
| 6 | `T48.WAV` | 40.925 s | 14.01 ms, 30.0 ms in | -4.01 ms | the same |
| 7 | `CHIMES.WAV` | 44.847 s | 14.0 ms, 20.7 ms in | not read | the same |

Start `b5` (cold, the same): the Notepad control, four plays, then the mixer test.

| # | Sound | Starts at | Hole | Content against the source | Windows after it |
|---|---|---|---|---|---|
| - | Logon sound | 0.4 s | not read | - | desktop |
| - | Notepad started (the control) | - | the program-start sound alone | - | Notepad, closed |
| 1 | `T44.WAV` | 9.730 s | 13.99 ms, 29.3 ms in | -0.02 ms | desktop, Sound Recorder closed |
| 2 | `T48.WAV` | 18.647 s | 14.01 ms, 30.0 ms in | -0.02 ms | the same |
| 3 | `CHIMES.WAV` | 22.593 s | 18.0 ms, 20.6 ms in | not read | the same |
| 4 | `T44.WAV` | 24.227 s | 17.98 ms, 29.3 ms in | -0.02 ms | the same |
| 5 | `T48.WAV`, Wave muted | - | no tone in the capture | - | the same |
| 6 | `T48.WAV`, Wave still muted | - | no tone in the capture | - | the same |
| 7 | `T48.WAV`, Wave unmuted | 42.224 s | 14.01 ms, 30.0 ms in | -3.02 ms | the same |
| 8 | `T48.WAV`, Wave volume at the bottom of its slider | - | no sound in the capture, the program-start sound included | - | the same |
| 9 | `T48.WAV`, Wave volume raised by four Page Up steps from the bottom | 50.079 s | 18.00 ms, 30.0 ms in | -0.02 ms | the same |

Notes. Every tone read 7,962 (440 Hz) or 7,961 (1 kHz) in peak, except play 9 of `b5`; the channels are the same, sample for sample, over the source's whole length (0 of 348,390 and of 132,300 samples differ); no 1 ms window of a tone fell under half its level but those of the hole. The phase after the hole, in the 10 tones fitted (5 of `b4`, 5 of `b5`), was the source's moved by the hole's length modulo a period (one period of 440 Hz is 100.2 samples): a hole of 617 samples gave an offset of 15 samples (617 less six periods), one of 793 samples gave 191 (793 less six periods), so the silence was put in and no stretch was lost. `CHIMES.WAV` was not fitted: its capture is a burst of 0.52 s and a second of 0.49 s after it, the first with a 14.0 or 18.0 ms hole about 21 ms in.

The mixer test was read with Volume Control (`sndvol32`), whose status line read "QEMU USB Audio test (RDC)", in its Wave strip. Wave muted: the capture holds no tone (play 5). The second play (6) was a slip: the key that clears the mute went to a window that had lost the focus, so Wave was still muted and again no tone came; the mute was then cleared with the window active (checked on the screen) and play 7 read as an unmuted play. Wave's slider at its bottom (set with Page Down): nothing in the capture, the program-start sound too (play 8). Raised with Page Up four steps (play 9): the tone's peak was 12,615, 1.58 times the 7,961 of the plays before; the slider ended above where it began (screen), so the level is "above where it began", not a number of decibels. The mixer plays a sound at each step of a slider, which the capture holds as bursts of 0.52 s peaking 4,660 before play 9. `sndrec32` closed itself after each play and the next Start, Run worked.

## The driver's trace

Each stream, the same in all three starts: the streaming interface's alternate setting 1 selected ("interface selected, number/alt=00000101", "endpoint mask=00000004"), the bandwidth counted ("iso budget counted=00000047"), isochronous URBs answered until the stream ends, then the endpoint stopped (Stopped event, completion code 0x1A), the queued transfers cancelled, and alternate setting 0 selected ("number/alt=00000100", "iso budget counted=00000000"). The streams, by their selections of alternate setting 1: 17 in `b3`, 17 in `b4` and 24 in `b5`, each with its alternate setting 0 at the end. Every selection's URB ended with success ("thread URB done, function/status=01000000"; the one other, 00000000, is the configuration's). Of the first 32 transfer events the test build prints, `b3` / `b4` / `b5`: success (code 0x01) 16 / 16 / 16; short packet (0x0D) 6 / 6 / 6; Ring Underrun (0x0E, at the end of a stream, with no request queued behind the last) 5 / 4 / 4; Stopped (0x1A) 5 / 6 / 6. "stopped dequeue not read, slot << 8 | dci=00000102" came 5, 4 and 5 times, with nothing after it but the cancellation and the selection. No pipe was reset (no function 0x1E among the functions the trace names), no request was answered with an invalid pipe handle, no line names a fault.

The counter block after the last play of each start:

| Counter | `b3` (void plays) | `b4` | `b5` |
|---|---|---|---|
| endpoints opened, select endpoints requested | 16, 16 | 15, 15 | 22, 22 |
| transfers submitted, completed, cancelled | 5,657, 5,543, 114 | 11,548, 11,443, 105 | 13,760, 13,611, 149 |
| iso packets answered | 22,135 | 45,732 | 54,420 |
| iso packet errors, iso missed service errors | 0, 0 | 0, 0 | 0, 0 |
| URBs refused as malformed, selects failed | 0, 0 | 0, 0 | 0, 0 |
| the other 44 of the 49 counters named for a failure, refusal, error, miss, drop, malformed request, rollback or lateness, the timers' lateness arrays (next row) not among them | 0 | 0 | 0 |
| `TimerLateMax[4]`, ms; timer 4's bin "later than 50 ms" | 7; 0 | 55; 1 | 110; 1 |
| `PdoQiUnanswered` | 65 | 62 | 82 |

`PdoQiUnanswered` counts the QueryInterface requests the bus's child device did not answer (`rdcu_hcd_pdo.c`); it is the one counter of that kind above 0, in all three starts, and which interfaces were asked was not read. usb-wdm-free's known issue 7 (the speed from `USB_BUS_INTERFACE_USBDI_V1`, whether rdc-usb-windows's drivers answer it) is the question it touches (`docs/issues/test-uac1-known-issues.md`).

## Compared with the upstream binary's reading

Same machine, image, medium and method, a different binary of the same source (usb-wdm-free `uac1`, here the build of `src/test/audio`, there its committed `uac1wdm.sys`), a different build of `rdcuxhci.sys` (`dev` `8e2a026` here, `59ffb08` there).

| Point | Upstream binary | Here |
|---|---|---|
| install, files asked for | `ks.sys` once, from the CD | the same |
| a play before the restart | "sound device is not installed" | the same |
| each play | played to the end; desktop answered; Sound Recorder closed itself | the same |
| hole near the start | 14.0 ms in every tone play, 29 to 33 ms in | 14.0 ms in 9 of 13 streams, 10.0 ms in one and 18.0 ms in three, 20 to 33 ms in |
| phase after the hole | the source delayed by the hole, 4 plays fitted | the same, 10 fitted |
| tone length | spans of 7.907 and 3.004 to 3.020 s (5 ms blocks) | content short of the source by 0.0 to 11.0 ms |
| program-start sound | 0.15 s near 800 Hz, a third of the tone's level | 0.148 s, peak 463 (a seventeenth of the tone's peak), before each play |
| trace | no pipe reset, no invalid handle, no fault; one selection per stream | the same |
| counters | every counter of a failure, refusal, miss or time-out 0 | the same but `PdoQiUnanswered`, which that record did not print |
| iso packets answered, one start | 45,117 (7 plays, 17 streams) | 45,732 (7 plays, 17 streams, `b4`) |

The only point that is not the upstream's is the hole's length. Whether the 18 ms and 10 ms holes are the driver's queue (`RdcUsbAudioQueueMs`, 20 in the INF) or the back end's was not read.

## Not read

- Recording; the return to Windows' own driver (above).
- A real audio device, on this driver or any other, and a real machine.
- Where the holes and the tone's missing end come from (QEMU's device, its back end, the first requests' timing, the driver's queue).
- Windows' own UHCI stack, and Windows ME, with this driver; an unplug while playing.
- The mixer's other controls and its capture side; volume in decibels.
- The installer's handling of the test set (rdc-usb-windows's task, its record 0012, section 11.10): the folder was copied by hand.
