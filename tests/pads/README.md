# tests/pads

The game pad driver's simulator and guest tools (design record 0018, section 6), from usb-wdm-free's `xpad98` by `scripts/arrival-pads`. The guest readings made with them are in `docs/testing/game-pad-driver-guests.md`.

| File | What it is |
|---|---|
| `rdcupdem.py` | A pad over usbredir, for a QEMU guest: profiles `x360`, `xone`, `series`, `receiver`, and two HID reference pads that Windows' own `hidusb.sys` serves (`hidpad`, `hidxpad`); `--speed full` or `high`; its log says what the driver sent. `python rdcupdem.py --port <port> --log <new file> --profile xone`, QEMU joined to it by a `usb-redir` device on a socket character device at `127.0.0.1:<port>` |
| `rdcupdsm.py` | The simulator's host test, against the driver's own parsers (run by `scripts/test-pads.ps1`) |
| `joytest.c` | `JOYTEST.EXE`: polls every WinMM joystick and says whether every button, axis end and POV direction of the simulator's pattern was seen |
| `hidtest.c` | `HIDTEST.EXE`: what the guest's HID parser makes of the pad |

`scripts/build-pads.ps1 -Tools` builds the two programs (Win32, MSVC 6.0); `-Trace` builds the driver with a trace to QEMU's debug console, for readings only.
