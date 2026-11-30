# src/manufacturer/serial

The bridge modules of the serial core (`src/class/serial`; design record 0013, section 3; record 0011, question 83), each on the hook of `rdcusrmd.h`, bound by vendor and product ids. FTDI, PL2303 and CP210x come from usb-wdm-free's `usbcom` by the range map `scripts/arrival-serial/serial-ranges.json`; CH340 and CH341 are written here from WINUSB 1.4-pre's `serchip.h` (question 211; record 0014, section 5):

| Folder | Module | Parts |
|---|---|---|
| `ftdi` | `rdcusrft.c` (`RdcuSrFtdi`), with the divisors `rdcusrfb.c`, adapted from Linux's `ftdi_sio.c` with its notices | FT232AM, BM, R, FT2232, FT4232H, FT232H, FT-X |
| `pl2303` | `rdcusrpl.c` (`RdcuSrPl2303`) | PL2303 H to HXD, TA, TB, the G series |
| `cp210x` | `rdcusrcp.c` (`RdcuSrCp210x`) | CP2101 to CP2105, CP2108, CP2102N |
| `ch34x` | `rdcusrcx.c` (`RdcuSrCh34x`) | CH340, CH340K, CH341, CH330 |

Which modules a binary has is its build's choice; which ids a system's INF lists is the INF's (record 0013, sections 1 and 7).
