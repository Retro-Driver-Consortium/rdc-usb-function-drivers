# The test set's uac1: known issues

As usb-wdm-free records them for `uac1` 0.1.2.0 on Windows 98 SE, at commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b` (its `README.md`, `docs/status.md` and `docs/design/uac2.md`, sections 26.10 to 26.12; record 0015, section 5.7). **None of 1 to 8 has been read here** (`docs/testing/uac1-test-driver.md` for the build host's readings); issues 10 to 12 below were found in the readings on Windows 98 SE in QEMU (`docs/testing/uac1-test-driver-w98se.md`). State of each: open, as read at its source.

| # | What usb-wdm-free observed | On what |
|---|---|---|
| 1 | The first plug of a boot may freeze Windows 98 SE, with Windows' own `usbaudio.sys` alike (4 of 10) | Under 98 SE's own USB 1.1 driver |
| 2 | Unplugging while it plays can stop Windows (2 of 5 unplugs), `uac2` the same, with Windows' own driver too | The real Logi USB Headset `046D:0A64` |
| 3 | A recording can stay stuck after an unplug, the program not responding until a restart; `uac2` and Windows' own driver too | Windows 98 SE |
| 4 | Not run: MaxPacketsOnly recording from an asynchronous device, or in 8-bit, A-law or mu-law. Such a device loads with no sound device and no hang; a function with no alternate it runs, and a MIDI-only function, starts as a null function | By its layout |
| 5 | When feedback stops on an asynchronous sink, the stream ends at the feedback watch's deadline (`uacwatch.h`) | As for USB Audio 2.0 |
| 6 | The first WDM sound device on 98 SE makes Windows set up its own audio components once and may ask for the Windows 98 Second Edition CD | Windows 98 SE |
| 7 | Read under xHCI98 (a real Sound Blaster Play! 2 `041E:323D` on a real PC; a real Logi headset and simulated devices in QEMU); under NUSB's EHCI in QEMU install, list and mixer only. Under rdc-usb-windows's drivers: nothing. The device's speed comes from `USB_BUS_INTERFACE_USBDI_V1` where the bus driver answers it, else from the descriptors; whether rdc-usb-windows's drivers answer it is not read | |
| 8 | A real Play! 2 passed through QEMU needed `usb-host`'s `isobsize=1` | QEMU |

Found at the arrival, on the build host:

| # | What was observed | State |
|---|---|---|
| 9 | `uac1test.c`'s vectors do not tell three altered copies from the driver: an asynchronous sink with no feedback endpoint accepted (`uac1desc.c`), no frame over nominal asked for an asynchronous endpoint in `UacFmtNeed` (`uacfmt.c`), and the synch value of `UacConvFf` not rounded at Full Speed (`uacconv.c`) | Open: the test arrived with no vector added; a vector for each is a change of its own |

Found in the readings on Windows 98 SE in QEMU, under rdc-usb-windows's xHCI driver with QEMU's `usb-audio` (`docs/testing/uac1-test-driver-w98se.md`; emulator readings, single):

| # | What was observed | State |
|---|---|---|
| 10 | The first play after the install, before a restart, finds no sound device ("Sound Recorder cannot record or play back because a sound device is not installed"); after the restart every play works. The same came with Windows' own `usbaudio.sys` in rdc-usb-windows's issue 0019 | Open: read once here; why the device is not there before the restart was not read |
| 11 | Each stream begins with a hole of silence 20 to 33 ms in, 14.0 ms long in 9 of 13 tone and chime streams, 10.0 ms in one and 18.0 ms in three; the sound goes on after it with its phase moved by the hole's length, so at the start silence was put in and nothing was lost there. The upstream binary's reading found 14.0 ms every time | Open: whether it is QEMU's device or audio back end, the first requests' timing or the driver's queue (`RdcUsbAudioQueueMs`, 20 in the INF) was not read |
| 12 | A tone's last 0.0 to 11.0 ms are missing from the capture (first start 3.7 to 11.0 ms, second start 0.0 to 3.0 ms); the upstream binary's spans, read in 5 ms blocks, are consistent with it and do not show it | Open: whether the stop of the stream cancels what is queued, or the capture ends early, was not read |
