# The NT keyboard and pointer port devices: their part with no system header

Readings of design record 0032, step 1 (roadmap task 6.4, its NT half): the part of the HID class stand-in's keyboard and pointer port devices for Windows NT 3.1 to 4.0 that includes no system header, `src/basic/standin/hidclass`. Build-host readings; no emulator and no machine; nothing of it runs on a system yet, and nothing a guest can show was changed (no image is built from it).

## What was run

- **This repository:** branch `wt/clsnext14` at `ba667d0`: `src/basic/standin/hidclass/rdcuhcnp.c`, `rdcuhcnp.h`, `rdcuhcnk.c`, `rdcuhcnq.h`, `tests/host/rdcuhcnt.c`, `tests/host/rdcuhcnl.c`, `scripts/test-ntport.ps1`.
- **rdc-usb-core:** its `src/include/rdcutypes.h` alone, from a clone at `ef1986f`, given as `-CoreDir`.
- **Compilers,** by `scripts/test-ntport.ps1`: MSVC 6.0, x86, `/W4 /WX`, as C with `/Za /Od` and `/Za /O2` and as C++ (`/TP /O2`); Open Watcom 2's `wcl386`, x86, `-w3 -we`; the WDK 7.1's amd64 compiler, `/W4 /WX /O2`; and, for the layout check alone, the WDK 7.1's x86 and amd64 compilers with its kernel headers (`inc/ddk`, `inc/api`, `inc/crt`), compile only.
- The whole run took 7 s and exited 0 (an earlier run of this record's first form, at `a0fbbe4`, 243 checks and 44 copies, is superseded).

## The test

`tests/host/rdcuhcnt.c` over a fake host (the input lock, which counts a second take or a release not held; the raise, which counts a lower not raised; the lights and the typematic passed down, which count a call made with the lock held) and a fake class service callback (which takes as many records as a check asks, counts a call made unraised or with the lock held, and can feed one more key from inside itself):

- **The layouts and codes:** the sizes and offsets of the records, attributes, typematic and indicator structures, the translation's length, and the values of twelve of the request codes (the layout check holds all fifteen to the kit's).
- **Keys** (`rdcuhcnk.c`): letters, Enter, F12 and F24, the E0 keys made and let go, International1, the keypad comma and International6, usages the table does not map, a usage past page 7's byte whose low byte is a key's, seven of the eight modifiers' make codes (left Alt's state read through SysRq, its code not asserted), and the right GUI's let go, Pause as its four records and its break as none, Pause with the left or the right Ctrl as Break, Print Screen and, with the left or the right Alt, SysRq made and let go; two keyboards' modifiers kept apart (question 611).
- **The queue alone:** offered in part and in order, nothing offered while records are in flight, the oldest make giving way to a break when full, a new break lost when every record is in flight, a count above what was offered taken as all.
- **The keyboard port:** nothing offered or kept before a connect or before an enable; the connect refused short and without a buffer, a second refused, the disconnect not implemented and the connection kept; enables counted and disables stopping at 0; a record kept while enabled and then disabled not offered until enabled again; a class driver taking one record at a time, all reaching it in order; one taking none and a retry; a key fed from inside the callback, the callback not entered again and both records reaching it in order; forty records in two offers of at most 32; a full queue whose oldest make gives way to a new break, the loss counted.
- **The keyboard requests:** the attributes (the queue's length 1536 bytes) and each refused short; the typematic at start, set (refused short with nothing passed down), passed down as the delay and then the rate, read back; the indicators the same, passed down as NT's bits; two requests at once, a second setting the lights after the first has kept its own and before it passes them down, and a second setting them while the first's are being passed down: the keyboards end with the second's, passed after the first's and not from inside it, and a query answers the second's; the typematic the same for the first case; the translation of the three lock keys and its refusal short; a pointer request and `IOCTL_KEYBOARD_INSERT_DATA` refused, with `Information` 0.
- **The pointer port:** a relative record and its fields; no record for nothing, or for the horizontal wheel alone; absolute at 0,0 and at 65535, 32768; on NT 4.0 the wheel in 120ths both ways, buttons 4 and 5 taken out with and without other changes; on NT 3.51 and NT 3.1 (3.10) the wheel taken out; the attributes refused short, the queue's length 1536 bytes, a mouse with three buttons, a wheel mouse only on NT 4.0 with a wheel told; a keyboard request refused; disabled, nothing offered or kept; a button's record kept when the queue overflowed with motion.
- **The context rules,** counted over the whole run and asked at its end (and at points within it): the callback always ran raised with no lock held, the lock was taken once at a time and released, the raise lowered in pairs, the host's calls made with the lock not held, nothing left held or raised.

| Leg | Result | Build warnings |
|---|---|---|
| MSVC 6.0, C, `/Za /Od` | 266 checks, 0 failures | 0 |
| MSVC 6.0, C, `/Za /O2` | 266 checks, 0 failures | 0 |
| MSVC 6.0, C++, `/O2` | 266 checks, 0 failures | 0 |
| Open Watcom 2 | 266 checks, 0 failures | 0 |
| WDK 7.1, amd64 | 266 checks, 0 failures | 0 |
| Layout check, WDK 7.1 x86 headers | compiled, exit 0 | 0 |
| Layout check, WDK 7.1 amd64 headers | compiled, exit 0 | 0 |

`tests/host/rdcuhcnl.c` holds the size and the offset of every field of `KEYBOARD_INPUT_DATA`, `MOUSE_INPUT_DATA`, `KEYBOARD_TYPEMATIC_PARAMETERS`, `KEYBOARD_INDICATOR_PARAMETERS`, `KEYBOARD_ATTRIBUTES`, `INDICATOR_LIST`, `MOUSE_ATTRIBUTES` and `CONNECT_DATA` as `rdcuhcnp.h` states them, the translation's length, the fifteen request codes, `KEY_MAKE`, `KEY_BREAK`, `KEY_E0`, `KEY_E1`, the three lock flags, the two move flags, `MOUSE_WHEEL`, the buttons 1 to 3 mask, the two mouse identifiers and the six `STATUS_*` values the part answers, to the kit's; and five of the HID core's `UMOU_*` flags (`LEFT_DOWN`, `MIDDLE_UP`, `B4_DOWN`, `B5_UP`, `WHEEL`) to `MOUSE_*`'s, as the head comment of `rdcuhdin.h` says its flag values match the NT ones. The wheel's 120 is not held: the kernel headers do not define it.

## Altered copies

48 copies of the part, each with one rule broken, built with MSVC 6.0 (`/Za /Od`), the whole part copied beside the altered file so that a quoted include finds the copy: 48 caught, each by failed checks (exit 1, a `FAIL:` line and the summary with failures; the script counts a fault or a run without its summary as not caught, and keeps each copy's output).

| File | Copies | The rules broken |
|---|---|---|
| `rdcuhcnp.c` | 33 | a record kept with no class driver; one offered while disabled; every record offered taken as taken; one offer alone; the callback not raised; the callback called with the lock held; 16 offered at once instead of 32; the wheel given on NT 3.x; buttons 4 and 5 given; the wheel not in 120ths; an absolute report at 0,0 dropped; an absolute report told relative; motion kept over a button; a make kept over a break; a second connect taken; a short connect taken; a disable taken below 0; a disconnect that drops the class driver; the typematic passed down rate first; the typematic not kept; the lights not passed down; the lights passed down from inside another request's; the lights passed down as the request's own copy, not in the order set; a value set while another is passed down never passed; the keyboard queue's length given in records; a short set of the indicators taken; five buttons said; a wheel mouse said on NT 3.x; short attributes taken; a short translation taken; Caps Lock's light said Num Lock's; the ports' requests swapped; a typematic delay of 250 ms at start |
| `rdcuhcnk.c` | 10 | the E0 prefix lost; a break told a make; a modifier let go kept down; the right Ctrl not read for Break; Pause's break given; Pause's E1 lost; the right Alt not read for SysRq; the table ending one usage early; usages past page 7's byte read by their low byte; International1 mapped wrong |
| `rdcuhcnq.h` | 5 | a new break dropping a record in flight; the rule of which record gives way ignored; a second offer while records are in flight; a count taken past what was offered; a loss not counted |

Two copies of `rdcuhcnp.h`, one with the connect's request code made buffered and one with the pointer record's `ButtonFlags` and `ButtonData` swapped, were each refused by the layout check with the WDK 7.1's x86 headers (2 of 2).

## What this does not read

No image is built from this part, and nothing runs on Windows NT: the WDM side, the stand-in's image and the readings on NT 4.0, 3.51 and 3.1 under `WDMHOST.SYS` are later steps of record 0032 (its sections 5 to 7); the guest readings they need are listed for a later round, not run. Nothing here reads `kbdclass` or `mouclass`. The test's fake host and callback follow what the part asks of them (record 0032, section 4.1), not a system's.
