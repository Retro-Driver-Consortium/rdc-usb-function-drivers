# src/manufacturer/gamepad

`rdcupad`: the game pad driver, usb-wdm-free's `xpad98` taken whole (design record 0018; roadmap task 11.1). A WDM HID minidriver that starts an Xbox-protocol pad and gives `hidclass.sys` a game controller. It serves Xbox 360-protocol wired pads and the wireless receiver on Windows 98 SE, ME and 2000, and Xbox One and Series pads on all of those and on XP and Vista, x86 and x64, by the ids of its INFs.

| File | What it is |
|---|---|
| `rdcupdmd.c`, `rdcupdmd.h` | The minidriver: PnP, power, the HID requests, the settings |
| `rdcupdub.c` | The USB side, over URBs |
| `rdcupdxu.c`, `rdcupdgi.c` | The packets of the 360-protocol pads and of the Xbox One and Series pads, adapted from Linux `xpad.c`, its notice kept |
| `rdcupddt.c` | The device table, rows of Linux `xpad.c`, its notice kept |
| `rdcupdcf.c`, `rdcupdrp.c`, `rdcupdco.h` | The configuration descriptor walk; the options, report descriptor and reports; their header |
| `rdcupad.rc`, `rdcupad9.inf`, `rdcupad2.inf`, `rdcupadx.inf` | Version resource and INFs |

The five files of the middle rows and their header include no system's header and are what the host tests build. A change to a file here is made by an edit of `scripts/arrival-pads/pads-ranges.json`. "gamepad.md" and "design 5.1" in the files are usb-wdm-free's `docs/design/gamepad.md` and its sections, read at commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`, not a document of this repository.

Built by `scripts/build-pads.ps1` (x86 and amd64); tested by `scripts/test-pads.ps1`; the simulator and the guest tools are in `tests/pads`. Settings: `docs/using/game-pad-driver.md`. Known issues: `docs/issues/game-pad-known-issues.md`. Names and strings: record 0018, section 4, accepted by the maintainers (roadmap question 332).
