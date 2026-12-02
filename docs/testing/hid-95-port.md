# The Windows 95 keyboard and pointer upper side: its part with no system header and the image

Readings of design record 0035, steps 1 and 2 (roadmap task 6.4, its Windows 95 half): the side's part with no system header, `src/basic/standin/hidclass/rdcuhc9p.c`, on a fake of its table of VxD calls; and `HIDCLASS.SYS` built with the side's VxD calls (`rdcuhc9v.c`) and its branch in the WDM file. The host suites and earlier image builds are recorded below. The V4 and V5 emulator readings use the HID minidriver from record 0023, step 4, to reach the stand-in.

## Original build-host readings

- **This repository:** branch `wt/clsnext23`: the host test at `90e310e` (`src/basic/standin/hidclass/rdcuhc9p.c`, `rdcuhc9p.h`, `rdcuhcnk.c`, `rdcuhcnp.h`, `rdcuhcnq.h`, `tests/host/rdcuhc9t.c`, `scripts/test-95port.ps1`); the image at `e59c952`, which changes from `90e310e` only `rdcuhc9v.c` (EBP kept across each site), `rdcuhcwd.c` (the timer set by a key only where it is not set already) and documents.
- **rdc-usb-core:** its `src/include/rdcutypes.h` alone, from a clone at `ef1986f`, given as `-CoreDir`.
- **Compilers,** by `scripts/test-95port.ps1` on the second build host: MSVC 6.0, x86, `/W4 /WX`, as C with `/Za /Od` and `/Za /O2` and as C++ (`/TP /O2`); Open Watcom 2's `wcl386`, x86, `-w3 -we`; the WDK 7.1's amd64 compiler, `/W4 /WX /O2`. The run exited 0.
- **While iterating,** on this build host: the GCC under WSL, `-m32 -std=c89 -pedantic -Wall -Wextra -Werror` with the address and undefined-behaviour sanitizers, and as C++ (`-x c++ -O2`): 281 checks and 0 failures each; the altered copies of the script built with the same GCC: 31 of 31 caught.
- **The image,** by `scripts/build-hidclass.ps1` on the second build host with MSVC 6.0, the Windows 2000 DDK's `wdm.h` and `wdm.lib`, and the Windows 98 DDK's import libraries; `rdcuhc9v.obj` disassembled by MSVC 6.0's `DUMPBIN /disasm`.
- `scripts/test-ntport.ps1`, without its altered copies, at `97cccf1` (the NT side and `rdcuhcnk.c` unchanged by this branch): 266 checks and 0 failures on each of its five legs, the layout check compiled for x86 and amd64, 2 of 2 altered headers refused.

### The original host test

`tests/host/rdcuhc9t.c` over a fake of `RDCU95_VXD`: VMM's init state, the system and the focus VM and each one's `CB_VM_Status` and BIOS shift byte; `VKD_Force_Keys` taking as many bytes as a check asks and recording each byte it took and the most offered at once; the lights given; the DPC and the System VM event asked for; VMOUSE's mouse type, `VMD_Set_Mouse_Data` and its posts. The fake's lock counts a second take and a release not held, and every other call of the table made with the lock held.

- **The bytes:** a letter's make and break, an E0 key's, Pause's six bytes at its make and nothing at its break, Ctrl+Pause as Break (E0 46 E0 C6), Print Screen with WINUSB 9x's fake shifts (E0 2A E0 37, E0 B7 E0 AA), Alt+Print Screen as SysRq (54, D4), the right Ctrl and the left Shift, F13, F24, the keypad comma (7E) and usage 8Ch (5C), a usage with no code and one above a byte giving nothing; a repeat as a further make with one break and no more room owed; Pause's records as bytes by `Rdcu95KeyBytes` directly.
- **Whole sequences:** the ring filled to three bytes free behind a shut gate, Print Screen's make lost and counted, none of its bytes given, and its break not given.
- **The room owed to breaks:** 95 keys pressed behind a shut gate, more than 32 bytes of breaks owed, some makes refused and counted; the gate opened with VKD taking nothing, every key let go with no break lost and nothing owed after; every make given or counted lost, a break for every make given, none without its make. Then the ring filled to exactly the room owed to one key's break: its repeat refused, a new make refused, its break given last.
- **The modifiers:** Shift on two keyboards given once and let go by the last, in both orders, the room freed once; a break of a modifier not down giving nothing; Alt on one keyboard leaving Print Screen on the other as Print Screen; a first make of Shift that does not fit not counted, the other keyboard's make then given, the refused keyboard's break giving nothing and the counted one's the break; a keyboard leaving while the other holds Shift giving nothing, the last leaving letting its letter and its Shift go; a keyboard arriving again empty.
- **The gate:** nothing given before `SYSSTATE_PREINITCOMPLETE`, nor while the focus VM is being created or cannot run, the bytes kept and given once it opens; no focus VM, the gate open.
- **Delivery:** VKD taking ten of a hundred bytes, 64 offered at once, the rest given first and in order in two more calls, never more than 64.
- **The lights:** none read with no keyboard; the system VM's byte before the gate, the focus VM's after it, the system VM's while the focus VM is being created or cannot run and with no focus VM; Caps, Num and Scroll Lock from bits 6, 5 and 4, the other bits ignored; given only on a change; the timer told to stop when the last keyboard leaves.
- **Where the side runs:** nothing below VMM 4.00 (3.00, 3.10), the keys alone where VMOUSE does not answer, both on 4.00 and later; with nothing chosen, no key, turn, light or VMOUSE call.
- **The pointer:** with the pointer side off, VMOUSE neither asked nor posted to and the keys still given; VMOUSE with no mouse told once, at the first pointer, as a PS/2 mouse on IRQ 0, with 3 buttons for a pointer of three, 2 for one of two and 3 for one of five; VMOUSE with a mouse of its own not told; two pointers' left button held across each other and let go by the last; the right and middle in bits 4 and 3, buttons 4 and 5 and the wheel not given; a pointer leaving letting its buttons go; each change its own post in order, the motion with the first; motion alone in one post with the buttons held then; nothing gathered, nothing posted; sixteen changes kept, the newest replaced in the last place; motion held to the 32-bit range; one System VM event for two changes; a tablet's position posted with each change of the merged buttons and the last post with both pointers' buttons held, a move alone posted with the buttons held, a position and relative motion in that order.
- **The context rules,** over the whole run: the lock taken once at a time and released, no call of the table made with it held, nothing left held.

| Leg | Result | Build warnings |
|---|---|---|
| MSVC 6.0, C, `/Za /Od` | 281 checks, 0 failures | 0 |
| MSVC 6.0, C, `/Za /O2` | 281 checks, 0 failures | 0 |
| MSVC 6.0, C++, `/O2` | 281 checks, 0 failures | 0 |
| Open Watcom 2 | 281 checks, 0 failures | 0 |
| WDK 7.1, amd64 | 281 checks, 0 failures | 0 |

The suite is a step of `scripts/build.ps1` (`docs/build-and-test.md`, "Building"), so every build runs these legs on the build host.

### Original altered copies

31 copies of the part, each with one rule broken, built with MSVC 6.0 (`/Za /Od`), the whole part copied beside the altered file: 31 caught, each by failed checks (exit 1, a `FAIL:` line and the summary with failures). In `rdcuhc9p.c` (30): the room owed to other keys' breaks ignored; Pause owing room; a second keyboard's modifier given again; a modifier's break given at the first release; a break whose make was refused given; a repeat owing room again; a leaving keyboard's keys made instead of let go; a leaving keyboard's modifiers kept; the bytes VKD did not take dropped; VKD called with the lock held; the gate's init state ignored; the gate's "being created" ignored; the lights' focus VM read before the gate; the lights' "being created" ignored; the lights given at every turn; Caps Lock given as Num Lock; Print Screen's break with the make's fake shift; E1 written as E0; the break bit lost; a button held by two pointers not given; the newest change replacing the oldest; motion not held to its range; every absolute post with the first change's buttons; an absolute move alone posted with no buttons; the motion dropped from the first post; a second System VM event asked while one is scheduled; VMOUSE told though it has a mouse; two buttons told as three; VMM 3.00 taken; the pointer side chosen though VMOUSE does not answer. In `rdcuhc9p.h` (1): 32 bytes offered at once instead of 64.

### Original image

`scripts/build-hidclass.ps1` at `e59c952`, exit 0: `x86\hidclass.sys`, 52,224 bytes, SHA-256 `8a5d4b38bce50ba612f638b0d75872616782f845e4cee204bee5f97dc9d42f5e`; its headers, its one export and its imports checked as `docs/testing/hid-standin-wdm.md` describes, the import check "1 binaries within their lists and both Windows 98 floors"; 41 imports, the 40 of that record and `ntoskrnl.exe!KeInsertQueueDpc`, which is in both Windows 98 lists and in `winwdm-surface.exports`. Earlier builds at `97cccf1` (52,128 bytes) and `0e8a820` (52,160 bytes, the 41 imports listed by `DUMPBIN /imports`) passed the same checks. The disassembly below is of `rdcuhc9v.obj` at `0e8a820`, the file unchanged since.

`DUMPBIN /disasm` of `rdcuhc9v.obj` shows eleven sites, each the two bytes `CD 20` followed by its service dword as record 0035, section 2.1, lists it, and the event entry as `pushad`, `cld`, the reference data pushed, the call, `popad`, `ret`. That the VMM rewrites the sites of an image `WINWDM.386` loads, and what VKD and VMOUSE do with the calls, is not read here (record 0035, section 2.9, V1 to V6).

## What this does not read

The build-host test follows what the part asks of the table (record 0035, sections 2.1 to 2.8), not VMM's, VKD's or VMOUSE's behaviour. The WDM side (`rdcuhcwd.c`'s Windows 95 branch: the DPC, the timer, the table filled, the upper-side calls) is compiled into the image and has no host test of its own, as the rest of that file.

## V4 relative USB middle on Windows 95

G20 ran once per release in QEMU with xHCI and WINWDM.386, with a
relative USB pointer and the stock PS/2 mouse installed. Each run opened
the message probe's window and injected the left, right and middle
buttons in sequence. The baseline with the stock mapper and no HIDCLASS
hooks had no middle down/up pair from USB or native PS/2. On RTM the
stock control delivered native left down/up and Win32-injected middle
down/up to the same probe. With the two hooks and the count raise, both
Windows 95 RTM and OSR2 delivered all three USB pairs to USER. At the
third mark the trace gave `HT BD M k=10`, `HT BTN m=1`, `HT BU M k=00`
and `HT BTN m=0` in that order.

The passing image was built at `e2bdbb16`, 55,168 bytes, SHA-256
`8cf864a9853506673e4b490115dbc9d56d47c489021ec36551a7c0c88fc487cf`.
Both runs passed after the media preflight. Absolute tablet middle,
a cold boot with USB attached and other mouse minidrivers remain open.

## V5 absolute USB tablet on Windows 95

G20 ran once each on RTM and OSR2 in QEMU with xHCI and WINWDM.386.
Both runs recorded tablet positions (160,120) and (479,240), left
down/up at (320,240), position (191,143) while a windowed DOS box had
focus, and (255,335) after focus returned. Both entered full-screen
DOS without an observed Windows pointer position in that phase. No
INT 33h position or simultaneous hold across two USB devices was sampled.
The media preflight also read the first position on each base.

The image at `f3b5dd2b` was 56,096 bytes, SHA-256
`99b27f38b7cd7e0f5a335315c45009f67cb87a06b8504dd0c8884d7656048e3e`.
Its host suite recorded 297 checks per portable leg, 35 x86 service
checks and 39 of 39 altered copies caught.

## Host readings for lookup recovery and focus changes

`scripts/test-95port.ps1` passed 319 checks per portable leg (MSVC 6.0
C `/Za /Od`, C `/Za /O2`, C++ `/O2`, Open Watcom 2 x86 and WDK 7.1
amd64) and 75 checks in the MSVC 6.0 x86 service fixture. It caught all
47 altered copies with failed checks. The portable test reads mixed
buttons and motion while SHELL is pending, replay of the first deferred
tablet position before the latest, and one event on resumption. With
the preceding implementation, the expanded tests failed on input
draining, first-position replay, lookup recovery and the owner change.

The x86 fixture runs the linked VMOUSE hooks against fake chains and
emulates the SHELL, VMOUSE and VMM services at their call sites. It
checks application-time refusal, missing export, relative fallback
motion, retry, DF at callback entry, nonvolatile registers across the
SHELL and VMM calls, the System VM event flags, release across an owner
change and the full 108-byte client-frame save and restore. The axes
are checked as dwords, including both endpoints, and the extra USER
arguments are checked for zero. Guest readings exercise the retail
service tables and their calling conventions.

`scripts/build-hidclass.ps1` passed the x86 Native 4.00 image, single
export and import checks. The 56,576-byte staged image has SHA-256
`1d07213059558169731153eabe4f4b8d0d867ecd085c04178a0ec3f09cdc3b8b`.
The rebuild from the final source differs only in the COFF timestamp,
the export directory timestamp and the PE checksum.

## V4 and V5 after lookup recovery

One shared preflight checked the staged xHCI media for the relative
mouse and read the first tablet position (160,120) on both 95 bases.
Four QEMU xHCI readings then used the 56,576-byte image above, one
reading per case and release. RTM and OSR2 each passed all 18 V5
assertions and all 14 V4 assertions. Each tablet run repeated the
positions and left-button pair in the earlier V5 readings and
observed eight tablet interrupt-IN completions. Each relative run
read USER's left, right and middle down/up pairs in sequence. The
full-screen DOS and simultaneous-hold sampling limits remain as
described above.
