# 0048 - The class guest rig's two Windows 95 input programs: rdcuhit.c and rdcuh16.asm

**Status: Agreed under the maintainers' decision on design records used by shipped code (roadmap, "Decided"). The independent review asked for by that decision checked the design and agrees. The record was written after its code.** The two programs of section 1 are made in `tests/guests/winwdm` and built by `build-rdcuhit.cmd`; this record states their design and why their assembly is theirs alone, the record `AGENTS.md`, "Coding style", asks for new assembly.

**Roadmap:** questions 737 to 740, which decided the rig; record 0035, section 2.9, whose Windows 95 readings V1 to V5 these two programs serve; record 0035, section 2.1, whose design-record note covers only the stand-in's own `int 20h` sites and event entry, not these programs.

## 1. What the two programs are

The rig reads the keyboard and the pointer on Windows 95 through two guest programs that write to the debug console what the system gives them, so that every reading is a line of port 0xE9's log, whatever path the key or the pointer took. The drivers and the stand-in are not changed by them; each is test code, never staged or shipped, and each writes nothing but port 0xE9.

- `rdcuhit.c`, built as `rdcuhit.exe`: a Win32 program, no C run time, one window over the whole screen, started at the shell's start by the registry's Run key. It writes what Windows gives it to port 0xE9, one line at a time, each line starting `HT `: key downs and ups with the virtual key, the scan code and the extended bit, characters, the lock states, button messages with their `MK_` flags, the buttons USER holds, the pointer's position, activation, a bitmap on the clipboard, and Ctrl+Alt+F11 as the rig's mark between its steps (`HT MARK n=N`). Windows 95 only: the `out` instruction faults on Windows NT.
- `rdcuh16.asm`, built as `rdcuh16.com`: an MS-DOS .COM program, assembled with NASM, run by the rig in a Windows 95 MS-DOS box. It writes what the box's BIOS and mouse driver give it to port 0xE9, each line starting `HD `: `k`, each key INT 16h function 10h gives, with INT 16h function 12h's shift flags, until Esc; `m`, INT 33h functions 0 and 24h, then function 3's buttons and position and function 0Bh's motion sums at each change, with the keys of INT 16h functions 11h and 10h beside them, until Esc.

## 2. Why the assembly is there and nowhere else

- `rdcuh16.asm` is assembly from start to end because it is a real-mode, 16-bit .COM program: the BIOS services (INT 16h, INT 33h), the DOS calls (INT 21h) and the port write (`out dx, al`) have no C form, and the rig's toolchain has no 16-bit C compiler (MSVC 6.0, which builds `rdcuhit.exe`, is 32-bit). The program exists only to report those services, so NASM, the assembler `build-rdcuhit.cmd` already carries for the .COM, is the whole of it.
- `rdcuhit.c` needs assembly in one function alone, `E9`: writing a port is the `out` instruction, which C cannot express, so that one function is inline assembly and the rest of the program is C. The program is otherwise an ordinary Win32 program with no C run time.
- Nowhere else: the rig's other guest programs are C (`rdcusrss.c`, the storage leg's scripts), and the drivers' own inline assembly (the `int 20h` sites and port copies of the upper sides and the stand-in, records 0034, 0035 and 0038) is recorded by its own records. The assembly this record covers is these two guest programs alone.

## 3. What each touches

Neither program reads the drivers or the stand-in, and neither makes a USB request nor shares memory with them. Each reads only what the system gives it (the BIOS and the DOS services; the Win32 window messages) and writes only port 0xE9, the debug console QEMU captures; `rdcuh16.asm` also gives the time slice back with INT 2Fh function 1680h. The rig reads the programs' lines from the console log, not from the programs.

## 4. How they are tested

- Built by `build-rdcuhit.cmd`: MSVC 6.0 with no C run time for the .exe (`WinMainCRTStartup`, subsystem 4.0), NASM `-f bin` for the .com.
- The rig's `selftest` (`run_clswdm.py selftest`) reads the programs' lines from logs made up for each case, `HT ` and `HD ` lines among them, and each check over them passes; each line taken away and each contrary line fails a check, as for the other cases.
- `rig_alter.py` runs the selftest of sixteen altered copies of `run_clswdm.py`, each with one rule of a new check broken; each must fail.
- The guest readings V1 to V5 (record 0035, section 2.9) run the programs in a Windows 95 guest and read their lines. The Windows 95 readings move to a later release (roadmap question 1343).
- No host test of the programs' own logic: they are the rig's guest-side eyes, not drivers, and their correctness is the rig's checks over their lines, so a host test would read the rig's own reading of its logs, not the programs.

## 5. What changes, what stays

- **Changes:** this record, its row in `docs/design/README.md`, and the pointers to it in `tests/guests/winwdm/README.md` and the two programs' head comments.
- **Stays:** the two programs and their build, the rig, record 0035 and its readings V1 to V5, which these programs serve.
