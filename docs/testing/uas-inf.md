# The UAS driver's INF: what was read

`src/basic/uas/rdcuas.inf` (record 0052, section 2; roadmap task 4.3, question 1178): its text, its model sections and every section it references, checked on the build host by `scripts/check-uasinf.py`. No file of Windows is read at check time.

## What was run

- `python -B scripts/check-uasinf.py --self-test`: 51 checks on the INF, no failures; 19 altered copies of it, all 19 caught. Single reading. The check is a step of `scripts/build.ps1`.

## What the check holds the INF to

- **Text:** ASCII with CRLF, no control byte other than TAB, CR and LF.
- **Models:** one `[Manufacturer]` line, `%Provider%=UasModels,NTamd64`; `[UasModels]` and `[UasModels.NTamd64]` each the one line binding `Uas.Dev` to `USB\Class_08&SubClass_06&Prot_62` (the maintainers' decision, record 0052, section 2); no other id of any form: no hardware id, no Bulk-Only class id, no class id without a protocol, no bare class, no `USB\COMPOSITE`.
- **Sections:** every install section and its `.HW` and `.Services` sections exist; every member of each `AddReg` and `CopyFiles` list names an existing section, and each `AddService` its service-install section (the third field) and its event-log section where it has one; each `.HW` section names exactly its settings section: `Uas.Param98.AddReg` on 98 and ME, `Uas.ParamNt.AddReg` on x86 and amd64 NT.
- **Settings:** `RdcUsbUasNoAtaPassThrough` and `RdcUsbUasFastReset` at 0 in both settings sections, each with the flag that keeps a value already set (`0x00000003` on 98 and ME, `0x00010003` on NT).
- **Strings:** every `%key%` used is in `[Strings]`.

The altered copies: a Bulk-Only line, a class line with no protocol and a bare class line added; a hardware id added; the class line removed from the amd64 section; its protocol changed to 50h; a decoration added to `[Manufacturer]`; a setting written as 1; each no-clobber bit dropped; an LF with no CR and a CR with no LF; a byte of 0x80; a `%key%` not in `[Strings]`; a `.Services` section removed; a `.HW` section routed to the wrong settings section; a missing section in a `CopyFiles` list and in an `AddReg` list; an `AddService` with its third field removed.

## Not read

The INF on a running system by this check (the emulator reading of Windows XP SP3 is in `docs/testing/uas-front-end.md`).
