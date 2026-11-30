# The CDC-ECM test miniport, on the build host

What was run for design record 0039, section 7 (the test miniport `rdcutnet.sys`, `src/test/net/rdcutnet`; roadmap tasks 10.2 and 10.3, questions 722 to 726), on the build host: no guest, no machine, no emulator, no device. **Not read yet in a guest:** the readings of record 0039, section 6, are written as jobs for the shared guest queue and none has run. Sources: this branch at `86cb21c`, at the working files' bytes (CRLF):

| File | SHA-256 |
|---|---|
| `src/test/net/rdcutnet/rdcutnep.h` | `82d6dd48b5b1b74bf428cf609da419a98ff031065daa59e4c133c50dfa4ef5bc` |
| `src/test/net/rdcutnet/rdcutnep.c` | `b6b348744de7e8bcce30d5df38b848194074c2de10b96d0876f6e14ec250cb25` |
| `src/test/net/rdcutnet/rdcutnet.c` | `a5fc84dd2b1198ceac352fa6683a9333dd626ab88f0deb85545dd554f47e228f` |
| `src/test/net/rdcutnet/rdcutnet.inf` | `5d040f6428191020215a4acffde36d0918407862887f7f2b5b250b98f2ad7855` |
| `tests/host/rdcutnpt.c` | `adb31e876241d24752118667e28df85bd98d77c7e872850ab13a22a2b801568e` |
| `scripts/test-tnet.ps1` | `297300fc0dd7173531abb2459703401e4788eb1206b2edade70c954f08cc861c` |
| `scripts/build-tnet.ps1` | `672183569e0ce7acbd8bec2a2aa1f9720665698465b214465ba658f01eb8c6ab` |
| `scripts/imports/rdcutnet.imports` | `dd6e6e07546af352653bedf881b951c59bbfb9a3d33b930c0f02a7c81710296b` |
| `scripts/imports/usbndis5.measure` | `c7382efc22eced68223a4754bc0b5ce07c25a1bb1bb8199b56c9c5d8aab3f6d8` |

## The host test

`scripts/test-tnet.ps1`, one run, every leg built at the run, on a second build host with the same kits (MSVC 6.0, Open Watcom 2), `rdcutypes.h` from an rdc-usb-core checkout at `ef1986f`:

| Leg | Result |
|---|---|
| MSVC 6.0 x86, C `/W4 /WX /Za /Od` | 107 checks, 0 failures |
| the same, C `/Za /O2` | 107 checks, 0 failures |
| the same, C++ `/TP /O2` | 107 checks, 0 failures |
| Open Watcom 2 `wcl386 -w3 -we` | 107 checks, 0 failures |
| altered copies of `rdcutnep.c` (23), each built with MSVC 6.0 `/Za /Od` | 23 of 23 caught |

The suite is a step of `scripts/build.ps1` (`docs/build-and-test.md`, "Building"), so every build runs these legs on the build host. The WDK 7.1 amd64 leg the suite gains with that step (`RDCU_WDK71`, else `tools\WinDDK71`) has no reading yet.

The same test was also built while iterating with gcc (`-m32 -std=c89 -pedantic -Wall -Wextra -Werror`, and as C++), 107 checks, 0 failures, and the 23 altered copies each caught; those runs are not the record's legs.

What the checks read, by group of `rdcutnpt.c`:

- **The function's walk:** QEMU's `usb-net` CDC Ethernet configuration, as its `hw/usb/dev-network.c` builds it, read whole (configuration value 1, the communications interface 0 with one endpoint, notification endpoint 81h of 16 bytes, data interface 1 with no endpoint at alternate 0 and bulk 82h and 02h of 64 bytes at alternate 1, MAC string 3, segment 1514); its RNDIS configuration refused as not ECM with nothing written; lengths (a short header, a total past the data, a total ending inside a descriptor, below the header, descriptors of length 0 and 1, data past the total ignored); the communications interface's class, subclass and alternate; the union missing or of another interface, or naming an interface absent; the Ethernet descriptor missing, with no MAC string, its segment read little-endian, of 12 bytes; the notification endpoint as bulk or OUT; the data interface's alternates of another class, two bulk OUT, an IN as interrupt, a size of 0, a size with the high-bandwidth bits masked to 11 bits.
- **The MAC string:** QEMU's form read, both cases, a group and an all-zero address refused with nothing written, a digit that is not hexadecimal, eleven digits, a buffer shorter than its length, not a string descriptor, a character above FFh, a longer string's first twelve digits.
- **The notifications:** QEMU's `NETWORK_CONNECTION` taken, the same again no change, disconnect, `wValue`'s high byte, not a notification, seven bytes, another code ignored; `CONNECTION_SPEED_CHANGE` taken, the same rate again, short, of `wLength` 4 not taken, a rate of 0 not taken; the speed NDIS is told, 10 Mbit/s until a rate is given.
- **Frames:** the zero-length packet after a frame of a whole number of packets (1024 on 64 and 512, 64 on 64) and not otherwise, none with no frame or no packet size; a received frame's bounds, 14 to the segment, 1514 when the descriptor says 0.

## The build

`scripts/build-tnet.ps1`, one run at `86cb21c`, on the same second build host (MSVC 6.0 and the Windows 2000 DDK):

- `rdcutnet.sys` built, 7904 bytes, its headers x86, subsystem 4.00, native; 23 imports, equal row for row to `scripts/imports/rdcutnet.imports`: 15 of `ndis.sys`, every one in RLTKLAN's build's set in `usbndis5.measure`, and 8 of `ntoskrnl.exe`; no `hal.dll` and no `usbd.sys` import. The image's SHA-256 differs between builds of the same sources (the linker's time stamp in its header); the run's was `95f8cbafc040efd3ba405160e257371f510be5c33036dd421930c5d0a97c88b9`; no import by ordinal.
- An earlier build at `7674b0f` imported `NDIS_BUFFER_TO_SPAN_PAGES` and `NdisQueryBufferOffset`, from the DDK's `NdisQueryPacket` macro, which RLTKLAN's build does not import; `rdcutnet.c` reads a packet's first buffer from its head since.

Not run: the driver in any guest; `NdisMEthIndicateReceive` from the miniport timer, the transfers, the removal and the requests are read only by the readings of record 0039, section 6. The glue's teardown (the IRPs held while cancelled, the completions' count, the timer's drain; record 0039, section 7.2, item 8) has no host test: it is read by those readings only.
