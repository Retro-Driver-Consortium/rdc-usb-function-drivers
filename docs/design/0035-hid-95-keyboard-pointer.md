# 0035 - The HID upper side on Windows 95: the keyboard to VKD and the pointer to VMOUSE, inside the HID class stand-in

**Status: Agreed under the maintainers' decision on design records used by shipped code (roadmap, "Decided"). The independent review asked for by that decision checked the design and agrees. The record was written before its code.** Eight questions, roadmap 676 to 683, each decided under the maintainers' standing instruction by its recommended option, recorded as delegated and not as the maintainers' pick. Steps 1 and 2 made (section 4): the part with no system header and its host test, the VxD calls and the WDM side, built in `HIDCLASS.SYS` (`docs/testing/hid-95-port.md`). V4 (relative USB middle) and V5 (USB tablet) were read on Windows 95 RTM and OSR2 (section 2.9).

**Roadmap:** task 6.4, its Windows 95 half, which record 0032 leaves to a record of its own (its section 7, step 5); record 0023, section 2.4 (the upper sides in `HIDCLASS.SYS`, chosen by the platform helper) and its step 5; record 0023, question 640, whose "no upper side until step 5" this record ends on Windows 95; rdc-usb-windows's task 25.5, which reads keyboard and mouse on these systems.

## Decided

- **Both upper sides are in `HIDCLASS.SYS`,** chosen by the platform helper from the first registering minidriver's registry path (question 503); **the file is loaded on Windows 95 by `WINWDM.386` from its own folder alone** (question 504; rdc-winwdm record 0020, section 3.3).
- **Windows 95:** rdc-winwdm's `WINWDM.386` loads the WDM drivers on every release, the USB supplement's `NTKERN.VXD` bypassed (maintainers: "Bypass: own loader (Recommended)"; rdc-winwdm question 40).
- **What an upper side is given** (record 0023, section 2.4): the HID core's events (`RdcuHidKeys`, `RdcuHidPointer`), delivered separately for each keyboard by the stand-in, which shares the lights, the typematic and the repeat among them, and the calls that send the lights and the typematic down (`RdcuHcSetLeds`, `RdcuHcSetTypematic`; record 0023, section 9).
- **On Windows 95, starting from WINUSB's code** (task 6.4's line; record 0023, section 2.4).
- **A stand-in holds no device-kind logic** (`AGENTS.md`, "The rules that define this repository"): the reports are read by the HID core; the translation of a key and the rules below are the upper side's.
- **Devices that are not USB** (PS/2 among them): "Left out of the RDC USB repositories" (maintainers).
- **New assembly needs a design record** (`AGENTS.md`, "Coding style"): this record is it for the inline `int 20h` sites and the event and application-time entries and two VMOUSE hook entries of section 2.1.

### What was read

- **WINUSB 1.4-pre**, by reading, taken as it stands with no commit (roadmap question 214): `src/vxd/platvxd.c` (SHA-256 `afb3af6d186087f304cbdada994c013d70381ca426dfe39fa324df5ab69685df`) 196-262 (`plat_key`, `mouse_event`, `plat_mouse`, `plat_mouse_abs`), 412-451 (`keys_ready`, `vxd_event`), 468-517 (`vxd_vmevent`), 2219-2232 (`plat_kbd_leds`); `src/vxd/vxdent.asm` (`be73461f261fad904b90827886b7496f52c6c60722561b4f310a310f6a70e840`) 13-16 (`VMMCALL`), 591-599 (`vmm_init_state`, service `00010111h`), 801-836 (the global and System VM events), 1202-1222 (`VKD_Force_Keys`, `VKD_Get_Kbd_Owner`); `src/inc/vxdsvc.inc` (`04fd037296b32a7a2203e98ee9ec348c6a638d9f432b28bfa83c8d19de474e26`) 115-153 and 422-423; `src/core/hid.c` (`e0489ceb2b22007602bc318d1c26e01b3e8a8b17e098b8213051c6cff643c6d4`) 5-30 (the usage table), 71-135 (the repeat's times, `emit`, the shared modifier count, `kbd_report`); `src/win/winmouse.asm` (`2dcdaddc227797a984c4bfee03c4cd83557b1d5283e1abf6a5009846e0fc2324`) 148-262 (`Inquire`, `Enable`), 286-334 (`bios_ps2_enable`), 837-962 (`deliver`); `src/vxd/ps2.c` (`517e422df4af0fe99fcc5c860a5173655686981ece61bccba22163be166d797a`) 1-9; `src/inf/WINMOU.INF` (`743b204cea67ae12e2af2ebacad674c4aafd835d94ad171519ccbe3d99f3fd72`) 91-100; `MANUAL.md` (`906096e1b62d1b85173a3848491272240eb3367efcfc82df72b1ef86e123c12f`) 1723. The whole tree searched for `VKD_`, `VMD_`, `Force_Keys`, `Post_Pointer`, `mouse.drv`, `kbdhid`, `mouhid`.
- **WINUSB 1.2** (commit `931b07fed072d1234be0c9c70c0760d43a746722`): `src/vxd/platvxd.c` (`cbf5dcfd9e2673c0134620a9127cf9a9a3f02561c815f88f616dd844eaf49677`), the same keyboard and mouse paths as 1.4-pre but for `plat_key`'s lock key record and `plat_kbd_leds`'s write of the PS/2 keyboard's lights for 1.5 s after a USB lock key, which 1.4-pre took out (section 1); `src/core/hid.c` and `src/win/winmouse.asm` the same bytes as 1.4-pre's.
- **The Windows 95 DDK**, as interface documentation, nothing copied: `Microsoft Windows 95 DDK.iso` (SHA-256 `fe7b728bf6d15116622cbb00e24452a0592fcc4a72132267234f1d00987b24fe`), its `INC32\VKD.INC` (`dbee4135c18ccb384ac94faa32cbfa2cfb6d8ced4a191dcd438b03a8a20b5b46`: `VKD_Force_Keys` the eighth service, `VKD_Get_Kbd_Owner` the ninth, the six "new for Windows 4.0" after them), `INC32\VMD.INC` (`2bf52d33a54a5d816ed48fb4d245b693f6490028e0ac7a0e7facc5ec7d3228d3`: the twelve `VMOUSE` services, `Mouse_Instance`, `MIF_*`, `VMD_Type_*`), `INC32\VMM.INC` (`ea693fa43c663dc4b3b8d02e162e15e6484402991bc6dbcdec49573fb586c3f1`: the service numbers of section 2.1 counted from its `VMM_Service` lines, `CB_VM_Status` and `CB_High_Linear`, `VMSTAT_CREATING` and `VMSTAT_NOT_EXECUTEABLE`, `SYSSTATE_PREINITCOMPLETE`, `PEF_WAIT_FOR_STI`, `PEF_WAIT_NOT_CRIT`, `PEF_ALWAYS_SCHED`, `PEF_WAIT_NOT_NESTED_EXEC` and `Client_Reg_Struc`), `DOCS\DESGUIDE\MOUSE.DOC` (`ba0298d26e2ac0415357350c865aa3fdfa5b30dc921228c9c9d10fe9bcb6c3f1`: the chapters "Virtual Mouse Device" and "Mouse Minidrivers", the services' registers and the button status byte), `DOCS\DESGUIDE\KEYCNT.DOC` (`2b368c7863b6568d30818ce1dc00f6ec08e5d56ec1822e63194302098dc318dd`: `VKD_Force_Keys`, `VKD_Get_Kbd_Owner`, `VKD_Get_Shift_State`, `VKD_Put_Byte`, `VKD_Filter_Keyboard_Input`), `MOUSE\SAMPLES\SERMOU\SERIAL.ASM` (`75c57401637768c12abdc9e288725d0c1df1ab755c3895b3d532630fa2cd6812`) 185-237 (the button status byte as a minidriver builds and posts it). The text of the two documents read from their printable bytes.
- **Windows 95 DDK application time and nested execution:** `DOCS\KERNEL\KERNEL.DOC` (SHA-256 `d483b856a83c8e5f1b4cc07fd00fa9b493b6cd69efa661b258f9e2635aba5444`), Virtual Shell Device, "Application Time Events"; `INC32\SHELL.INC` (`6679a97db2c8acf12c53ae9daf514397e240d75d83e402ddcf54a0e235c7b7c3`), the Windows 95 service table, with application time at slot 0Eh and library load, free and export lookup at 15h through 17h; `BASE\SAMPLES\VPOSTD\VPOSTD.ASM` (`c1ae32c50405cd756c2e6c430649e9faa03346ac5bd27e6d44e92a1eb4140dcb`), the client-state and nested execution order at lines 484-520.
- **Windows 95 VMOUSE and USER**, examined as data. From each installed base's `WINDOWS\SYSTEM`, extract VMOUSE with `patcher9x --vxd-extract VMM32.VXD VMOUSE`. The extracted VMOUSE SHA-256 is `f5919031aa99d7535962f80a16dd5a90e341cd2316a8d3809f2cbd097a97095d` on RTM and `54cc45da8f3e17fd6ba76ce50079e600d82dacdbc5293183e5be04cd67e0da85` on OSR2. The images differ only at file offset 0109h. Their absolute path stores AL at file offset 1111h and loads it into a cleared EAX at 3DFEh. `USER.EXE` SHA-256 is `95972e03a99f173fb6979deb229edec6cf80938be4640eb3436407fabc4d91b8` on RTM and `ff3fe561ac8e8224908e31c7765e7acf7b7e3af578d0865fc19dfd9f92c0736b` on OSR2. In both first NE segments (file offset 3760h), MOUSE_EVENT tests AL bit 0 at segment offset 05D5h and AX's sign at 05EAh.
- **The Windows 98 DDK's** `VMD.INC` (`80f607419e58e6a2b9545fbbaa08e9252bbe8ec847052a6c2d633bb5d6e2760e`) and `VKD.INC` (`46795c56566b51396555ff9508e8e21b14e0186135f5b8435988a4ca3b3ef846`): the same twelve `VMOUSE` services; VKD's table with three more, `VKD_Send_Data`, `VKD_Set_LEDs` and `VKD_Set_Key_Rate`, "New for Windows 98 (VKD version 0300h)" (a fourth, `VKD_Get_Key_Rate`, commented out).
- **Windows 98 Second Edition's install files**, as data (the media are listed in rdc-usb-windows `docs/media-and-kits.md`): `msmouse.inf` (`96d8ebbc9bcb4a256a645558b6a86a3517f9d73aa1d25ed391483cc1985942c4`) 712-727 (`[HIDMouse]`: `mouhid.vxd` the `NTMPDriver`); `mouhid.vxd` (`2d4a7bd32c51f249c72f1e5fb943da10f75548169895214f2eda7777ea5ed307`) and `kbdhid.vxd` (`f0cbf866675a655904cc3e1c457f92327d8f86b63ef1e319ae5401cd9664cf43`), read only for the VxD services they name: every `int 20h` site's service dword, found by a scan of the file's bytes (nothing disassembled, nothing copied). `mouhid.vxd`'s VMOUSE services are `VMD_Get_Version`, `VMD_Post_Pointer_Message`, `VMD_Set_Mouse_Data` and `VMD_Post_Absolute_Pointer_Message`, and among its VMM services `Get_Sys_VM_Handle` and `Call_Restricted_Event`; `kbdhid.vxd`'s VKD services are `VKD_Get_Version`, `VKD_Force_Keys`, `VKD_Filter_Keyboard_Input` and a service 18h that the 98 DDK's table does not list, and among its VMM services `Hook_Device_Service`. What either does with them is not read.
- **rdc-winwdm** at `a88f866` (`dev`): `docs/design/0004-vmm-stage-2.md` (`35981143eedf53390a909590322d3ebd827db2b6e0f93c11d8772936fe52d25d`), sections 3.2 (the dispatch pass a VMM global event; DPC and timer routines in the pass, work items in WINWDM threads; IRQL a variable, a spin lock the raise; nothing preempts ring-0 code but interrupts) and 3.15 (R1 to R3); `docs/design/0020-vmm-module-lookup.md` (`cdf3a5e867d15efb7ed532cd648b8b1d69d3f16e82df8b0c6de66bc5762d1dfb`), sections 3.3 (a library from `WINWDM.386`'s own folder alone) and 3.9 (R1 to R3 hold for a library unchanged; "nothing more is asked of the loader for them"); `src/kernel/vxd_sched.c` (`a18716aac9ab251ed16c0782b3d5bab785606196a24ee52a00d535d3e56b0635`) 233 and 1065 (`KeInsertQueueDpc`, in its export table); `docs/testing/wdm-10-surface/coverage.csv` (the file's bytes as git gives them, SHA-256 `e96fcf5ce3ec53ea2c76aff034f8d28b77c3f11951bb781d8e89bae0d16027b0`, the same as at the commit record 0023 read), whose column `WINWDM.386 stage 2` has `KeInsertQueueDpc` as given. The repository searched for `VKD`, `VMD`, `8042`, `kbdclass`, `mouclass`, `KeyboardPort` and `PointerPort`: nothing on the 95 side touches the keyboard or the mouse.
- **rdc-usb-dos** at `402a797` (`dev`): `docs/design/0010-enhanced-mode-driver.md` (`1d9458b1c9960a375c5406de14486455decc1d495a57e5912fe1036d6777e996`), sections 1 (line 39: the Windows 3.1 kit's `VMD.INC` has three services, none of which gives motion), 7 (the keyboard through VKD), 8 (the mouse to `RDCUMOUS.DRV`) and 15 (item 11 carried open: VKD's forced keys from a global event, hot keys, the shift byte).
- **This repository** at `f5748fb` (`wt/clsnext19`): records 0021, 0023 (sections 2.4, 9 and 10), 0032 (sections 4 and 11) and, at `d6139c6` (`wt/clsnext22`), record 0034 (its section 1, the table of what Windows 95 under `WINWDM.386` gives, and question 670, the inline `int 20h` of one file behind a table); `src/basic/standin/hidclass` (`rdcuhcwd.c`, `rdcuhcsp.h`, `rdcuhcnk.c`, `rdcuhcnp.h`); `src/basic/hid/rdcuhdin.h` (`USB_KEY_EVENT`, `USB_MOUSE_EVENT`, `RDCUHID_INFO`); `scripts/imports/hidclass.imports`; `scripts/build-hidclass.ps1`.

**Not read:** VKD's internals, VMOUSE's handling of simultaneous USB and PS/2 button holds (V3), and whether Windows 95's `MOUSE.DRV` shows a pointer on a system with no mouse of its own when VMOUSE is told of a mouse after Windows has started (section 2.6, V2). The V4 observations are in section 2.5. No code of a system is copied; the record states no legal conclusion.

## 1. What there is

**WINUSB's Windows 95 side is a VxD of its own,** `WINUSB.VXD` (NASM and C), calling VMM, VKD and VPICD by `int 20h` with the service dword after it (`vxdent.asm` 13-16); its WDM bridge, `WINUSBW.SYS`, has no input path.

- **Keys:** the core turns a HID usage into scan code set 1 (`hid.c` 5-30 and 73-94): an E0 prefix for the extended keys, Print Screen as `E0 2A E0 37` and its break `E0 B7 E0 AA`, Pause as `E1 1D 45 E1 9D C5` with no break, and neither repeated; the modifiers counted across keyboards (104-120). `plat_key` (`platvxd.c` 196-208) queues a whole key sequence or nothing in a ring of 256 bytes and schedules a global event; the event (`vxd_event`, 426-451) gives up to 64 bytes to `VKD_Force_Keys` (ESI the bytes, ECX their count; carry set when VKD's buffer is full, ECX the bytes left), and puts what was left back for the next event. `keys_ready` (412-425) holds the keys until `VMM_GetSystemInitState` reaches `20000000h` on VMM 4.0 and while `VKD_Get_Kbd_Owner`'s VM has `VMSTAT_CREATING` or `VMSTAT_NOT_EXECUTEABLE`: "Windows would end a starting MS-DOS box as 'must run in MS-DOS mode'". The core repeats keys itself (500 ms, then every 33 ms; `hid.c` 71).
- **The lights:** `plat_kbd_leds` (2219-2232) reads the focus VM's BIOS shift byte (`0:0417h` at the VM's `CB_High_Linear`, the system VM's when the focus VM is being created) and gives its Num, Caps and Scroll bits to the USB keyboards alone: "only the USB keyboards follow the lock state: the PS/2 keyboard is VKD's. A command of ours to it (ED, LEDs) answered behind VKD's back left VKD with the keyboard interrupt masked, and so it stayed in DOS after Windows (a dead keyboard)" (WINUSB 1.2 wrote the PS/2 lights after a USB lock key; `MANUAL.md` 1723 records the fix).
- **The pointer** goes to WINUSB's own Windows mouse driver, `WINMOUSE.DRV`, which replaces `MOUSE.DRV` (`WINMOU.INF` 91-100): `mouse_event` (`platvxd.c` 213-232) adds up every mouse's motion and queues each change of the buttons (16 entries, so a click between two deliveries is not lost), then schedules a System VM event (`Call_Priority_VM_Event`, `High_Pri_Device_Boost`, `PEF_Wait_For_STI` and `PEF_Always_Sched`), in which `vxd_vmevent` (468-517) calls the driver's registered callback by nested execution; the driver gives USER's mouse event procedure the motion and buttons 1 to 3 (`deliver`, `winmouse.asm` 837-962), and the wheel, the tilt and buttons 4 and 5 to its helper program `WINWHEEL.EXE` or as keys. VMD is reached once, by the driver's real-mode call that names a PS/2 mouse on vector 74h (`bios_ps2_enable`, 286-334); no `VMD_Post_*` service is called anywhere in the tree. The PS/2 keyboard stays VKD's (`ps2.c` 1-9); the PS/2 mouse is driven by WINUSB's VxD itself (`ps2.c`).

**What a WDM image under `WINWDM.386` has** (rdc-winwdm records 0004 and 0020; this repository's record 0034, section 1): no DDB, so no protected-mode entry a 16-bit driver could find and no VxD service of its own; `int 20h` sites in its own code, which the VMM rewrites in place on their first call (R2, for a library as for an image); its image kept for the session (R3); its DPC and timer routines run in the dispatch pass, a VMM global event, and its work items in WINWDM threads inside the same pass, IRQL a variable and a spin lock no mask of interrupts; and nothing of rdc-winwdm that touches VKD or VMD.

**What Windows 95 offers** (the Windows 95 DDK): VKD's `VKD_Force_Keys`, which "forces scan codes into the keyboard buffer just as if they had been typed on the physical keyboard", "processed in the context of the focus virtual machine" (`KEYCNT.DOC`); and VMOUSE, "a nonreplaceable virtual device", whose mouse minidrivers post events with `VMD_Post_Pointer_Message` (ESI and EDI the motion in mickeys, AL the buttons, EDX a `Mouse_Instance`) and `VMD_Post_Absolute_Pointer_Message` (ESI and EDI the position, AL the buttons; "VMOUSE simply passes the information to the Windows USER module through the Mouse_Event callback function. This service does nothing if called from a non-system VM"), and tell it of their mouse with `VMD_Set_Mouse_Data` ("VMOUSE stores information for only one mouse at a time"; it uses it "to respond to various Interrupt 33H functions") (`MOUSE.DOC`). VMOUSE gives a relative event to USER while the system VM has the mouse and to a DOS program's INT 33h callback otherwise. The button status is "0 0 b1 b3 b2 b4 0 0", bit 5 button 1 down, bit 4 button 3, bit 3 button 2, bit 2 button 4 (`SERIAL.ASM` 231; `MOUSE.DOC`'s table); the serial sample puts its packet's left and right buttons in bits 5 and 4 (`SERIAL.ASM` 185-213), so button 3 is the right and button 2 the middle (inferred from the sample and the Microsoft serial packet, not read in VMOUSE). "VMOUSE does not automatically support the middle mouse button": a minidriver hooks `VMD_Set_Middle_Button` for it. Windows 3.1's VMD has none of the posts (rdc-usb-dos record 0010, line 39); the 98 DDK has the same twelve services as 95's.

**Windows 98 SE's own HID keyboard and mouse** are VxDs that call the same services: `mouhid.vxd` the posts, `VMD_Set_Mouse_Data` and `Call_Restricted_Event`; `kbdhid.vxd` `VKD_Force_Keys` and `VKD_Filter_Keyboard_Input` ("What was read"; their use of them not read).

## 2. The design

### 2.1 How the side reaches VKD and VMOUSE (question 676)

One C file, `src/basic/standin/hidclass/rdcuhc9v.c`, x86 alone, holds every VxD call of the image as an `int 20h` site in MSVC inline assembly, in the form the DDK's `VxDCall` emits (the two bytes `CD 20` and the service dword), with the numbers written as numbers, not the DDK's headers, as record 0034, question 670, has it for the storage side: VMM `Get_VMM_Version` (`00010000h`), `Get_Sys_VM_Handle` (`00010003h`), `Call_Priority_VM_Event` (`00010014h`), `Hook_Device_Service` (`00010090h`), `VMM_GetSystemInitState` (`00010111h`); VKD `VKD_Force_Keys` (`000D0007h`) and `VKD_Get_Kbd_Owner` (`000D0008h`); VMOUSE `VMD_Get_Version` (`000C0000h`), `VMD_Post_Pointer_Message` (`000C0003h`), `VMD_Set_Mouse_Data` (`000C0006h`), `VMD_Get_Mouse_Data` (`000C0007h`). The absolute path adds VMOUSE's owner query, the SHELL application-time services and the VMM nested execution services (section 2.5). Each C-callable wrapper keeps EBX, ESI, EDI and EBP. The SHELL sites guard these registers individually, and the nested-execution sequence keeps the VM handle and client pointer across its services. The VMM enters the System VM event's callback (section 2.5), a naked prologue that keeps every register (`pushad`, `popad`, as WINUSB's `thk_vmevent`, `vxdent.asm` 309-318), clears the direction flag and calls a C function. The other two VMM entries hook `VMD_Manipulate_Pointer_Message` (`000C0008h`) and `VMD_Set_Middle_Button` (`000C0009h`). The side's part with no system header reaches the file only through a table, `RDCU95_VXD`, so that the host test puts a fake of VKD and VMOUSE in its place; the file is entered only where the platform check has said VMM (record 0021) and `Get_VMM_Version` has answered 4.00 or later (section 2.7). None of the calls is an import of the image. `WINWDM.386` is asked for nothing new: R2 and R3 hold for a library (rdc-winwdm record 0020, section 3.9), and the side's other needs are rows it already gives (section 2.8).

### 2.2 The keys (question 677)

The keys go to VKD as WINUSB gives them, through the NT side's translation:

- **Translation:** each event becomes records by `RdcuNtKeyToSet1` (`rdcuhcnk.c`, record 0032, section 4.4: WINUSB 1.4's tables, the E0 keys, Pause and Ctrl+Pause as Break, Alt+Print Screen as SysRq, each keyboard's own modifiers, question 611), and each record becomes bytes: `E1` where the record has the E1 flag, `E0` where it has the E0 flag, then the make code, with bit 7 set for a break. Print Screen alone (`E0 37`) is given as WINUSB's 9x core gives it, `E0 2A E0 37` and its break `E0 B7 E0 AA` (`hid.c` 77-81). So the bytes for every key WINUSB's 9x core maps are its bytes but for SysRq and Break, which its 9x core does not give and its NT line does; and the NT translation maps keys WINUSB's 9x core does not, F13 to F24 (usages 68h to 73h), the keypad comma (85h, `7E`) and usage 8Ch (`5C`), which reach VKD as their set-1 bytes.
- **The modifiers, merged:** the stand-in gives each keyboard's events apart (`rdcuhcsp.c`, the upper side's `Keys` with the device's handle) and merges only the lights, the typematic and the repeat (record 0023, section 9), so the side counts each modifier across the keyboards, as WINUSB's `hid.c` 104-120 does: a modifier's make is given when the first keyboard presses it and its break when the last lets it go; each keyboard's own modifiers still decide Pause and Print Screen (question 611). A modifier's make and break are the side's, not one keyboard's: a count of the keyboards holding it, and its break owed once (the next item) from the queued first make until the count falls to 0, given then by whichever keyboard lets it go last; a keyboard pressing it while the count is above 0 is counted with no bytes, and one whose first make did not fit (the count 0) is not counted, so its break gives nothing. A keyboard that leaves lets every key it has given down go, a modifier in the count.
- **The queue:** a ring of 256 bytes, a key's whole sequence or nothing, as `plat_key`. The breaks of the keys given down are owed room: for each, as many bytes as its longest break (4 for Print Screen, 0 for Pause, whose sequence holds its own break, 2 for every other key), kept as one sum. A make, or a repeat of a key down, is queued only where its bytes and the sum, with its own break counted once, fit in the ring; a break of a key given down then always fits, and a break whose make was not queued is not given, a modifier's last break excepted as the item above has it. Each keyboard keeps which keys it has given down. A make or a repeat that does not fit is counted as lost, the count logged when it grows; the gate shut or VKD full, the queue fills to the sum and the breaks still find room.
- **Delivery:** from a DPC of the side's own, which runs in the dispatch pass, a global event (rdc-winwdm record 0004, section 3.2), as WINUSB's `vxd_event` is one: up to 64 bytes to `VKD_Force_Keys`, the bytes VKD did not take put back at the head of the queue in order. The DPC is queued at each key's arrival and by the side's timer (section 2.3) while bytes are left.
- **The gate:** WINUSB's `keys_ready`, carried: no byte is given while `VMM_GetSystemInitState` answers below `SYSSTATE_PREINITCOMPLETE` (`20000000h`), nor while `VKD_Get_Kbd_Owner`'s VM has `VMSTAT_CREATING` or `VMSTAT_NOT_EXECUTEABLE` in its `CB_VM_Status`; the bytes wait in the queue.
- **The repeat** is the HID core's, as on NT (record 0023, section 2.2): a repeated key arrives as a further make. Pause and Print Screen are not repeated by the core.

### 2.3 The lights and the typematic (question 678)

- **The lights** follow the focus VM's BIOS shift byte, as WINUSB's `plat_kbd_leds`: bits 4, 5 and 6 of the byte at `0:0417h` in `VKD_Get_Kbd_Owner`'s VM (its `CB_High_Linear` plus `417h`), Scroll, Num and Caps Lock; the system VM's (`Get_Sys_VM_Handle`) before the gate opens and while the focus VM is being created or cannot run. The side's timer reads it every 50 ms while a keyboard is served and, when it differs from the value last given, gives it to every keyboard by `RdcuHcSetLeds` (record 0023, section 9), the HID core's `ULED_*` bits. WINUSB reads it at each run of its 10 ms poll; 50 ms is this side's own, a lock key's light then following within a twentieth of a second.
- **No command to the PS/2 keyboard,** whose lights stay VKD's: WINUSB 1.4-pre's finding (section 1), so WINUSB 1.2's write of them is not carried.
- **The typematic:** the stand-in's own, 500 ms and 30 a second (record 0023, section 9), the HID core repeating; nothing on Windows 95 asks the stand-in for another (VKD keeps the PS/2 keyboard's own; whether Control Panel's keyboard speed reaches it is not read).

### 2.4 The pointer's route (question 679)

Relative events use `VMD_Post_Pointer_Message`, so VMOUSE's sensitivity and acceleration apply and a DOS program with the mouse gets its events through INT 33h. Absolute positioning uses the USER callback described below, with button changes through VMOUSE. Not WINUSB's route: `WINMOUSE.DRV` finds WINUSB's VxD by its protected-mode entry (`Enable`, `winmouse.asm` 181-262), which a WDM image has none of, and is a 16-bit driver in place of `MOUSE.DRV` with a helper program, neither of which this repository carries; and the posts keep Windows 95's own mouse driver and VMOUSE in their places.

### 2.5 Where the posts are made, and the buttons (questions 679 and 681)

- **The events, gathered:** each USB pointer's buttons are kept from its events' `UMOU_*_DOWN` and `_UP` flags, and the buttons given are those any USB pointer holds (a count for each button, as WINUSB's modifier count, `hid.c` 104-120), so that one pointer's release does not let go of a button another holds. Relative motion is added up, held to the post's 32-bit registers' range; the last absolute position is kept with a flag. Each change of the given buttons is queued in order, 16 entries, the newest queued replaced when full, as WINUSB's `mouse_event` (`platvxd.c` 219).
- **The posts** are made in a System VM event, scheduled from the pointer's event (in the pass: a DPC or a WINWDM thread) by `Call_Priority_VM_Event` (`Get_Sys_VM_Handle`'s VM, `High_Pri_Device_Boost`, `PEF_WAIT_FOR_STI`, `PEF_WAIT_NOT_CRIT`, `PEF_ALWAYS_SCHED`, `PEF_WAIT_NOT_NESTED_EXEC` and `Client_Reg_Struc`), at most one scheduled at a time, as WINUSB schedules its delivery (section 1); so the absolute post, which "does nothing if called from a non-system VM", is made from the system VM. The event's callback gives each queued change of the buttons in its own post, the motion added up with the first, then a post with the motion left; an absolute position is posted first, once with each queued change or, with none, with the buttons given then, so that every post carries the buttons all the pointers hold at that change and the last post the buttons held now. The side's state crosses from the pass to the event under the side's lock, which on Windows 95 is the processor's interrupt flag cleared (`pushfd`, `cli`; `popfd`), since the event's callback runs outside the pass and its IRQL; no VxD call is made with it held.
- **The button status:** button 1 (left) in bit 5, the right button in bit 4 and the middle in bit 3 (section 1). The relative path gives middle to USER through the two service hooks below (question 681, revised after V4).
- **The `Mouse_Instance`** named in EDX by a relative post is one of the side's own, static, its `MI_Flags` `MIF_Alloc`, `MIF_Active` and `MIF_Detected` and `MIF_OTHERMOUSE`, every other field 0; what VMOUSE reads of it is not read (V3).
- **Not given:** buttons 4 and 5, the wheel and the horizontal wheel. Windows 95 has no wheel message of its own, and its USER takes no fourth or fifth button through VMOUSE's byte (bit 2, "button 4", is BallPoint's in the DDK's sample; what VMOUSE does with it is not read); WINUSB gives them to its helper program, which this repository does not carry, as record 0032, question 609, leaves them out on NT before Windows 2000 for the same reason.

#### Relative middle button on retail Windows 95

The V4 no-hook reading reached VMOUSE with the USB middle bit set but
Windows received neither middle transition. RTM and OSR2's retail
MSMOUSE.VXD installs a VMD_Manipulate_Pointer_Message hook whose
mapped status carries only the left and right buttons (Windows 95
DDK MOUSE.DOC, "VMD_Manipulate_Pointer_Message", and the two retail
MSMOUSE.VXD images, SHA-256
7a9791c333d65b0ba2a85d0b6b8248c8ed5d808439c22a533eeeb7094b2b7538,
first object's offsets 0030h and 029Ah). VMOUSE calls this hook in its
queued relative-event worker before calling VMD_Set_Middle_Button.
That service's BH result participates in VMOUSE's transition detection,
including the flags sent to USER. The native PS/2 mouse uses the same
mapper; its two-button result is the comparison for the USB reading.

The hosted side installs both DDK service hooks while the VMOUSE side
is being set up. The mapper hook takes the raw middle bit only from the
stand-in's Mouse_Instance, calls the existing mapper, and publishes
that sampled middle status just for the translation of that event.
VMD_Set_Middle_Button consumes the sample and returns BH=4 or BH=0.
With another mouse instance the hooks pass through to the existing
handlers. The sample is keyed to the matching relative worker's stack
position and service return address. In the VMOUSE images extracted from the two staged systems (see "What
was read"),
the two service calls enter at equal stack depth and return at offsets
0A11h and 0B94h in object 3. A middle call at another address or depth
chains and leaves the sample for the matching call. The mapper must see
the raw status before MSMOUSE's boot-time mapper. A later outer hook
could remove the bit before this mapper sees it. Boot with a USB pointer
already attached and different mouse minidrivers remain untested.

The VMM's standard HOOK_PROC prefix links each handler to its predecessor.
The installer validates the prefix and relocated chain-cell address for
both entries before it hooks either service. Hook entries and cells
live in ordinary code and data, mapped in locked pages for the session
by the WINWDM library loader (rdc-winwdm record 0020, sections 3.6 and
3.9). The stand-in registers no unload callback. PnP removal of a USB
pointer or its minidriver does not unload the library. The ordinary
pointer path remains available if installation fails. If only the
middle hook installs, it remains a pass-through until shutdown.

VMOUSE also gives USER its shared mouse button count in DX. Retail
USER.EXE's MOUSE_EVENT entry (ordinal 299, first segment offsets
05A7h through 05CFh in RTM) skips the third transition with a count
of two. When a relative USB report first carries middle down, the
hosted side reads VMD_Get_Mouse_Data and raises a registered count
below three with VMD_Set_Mouse_Data. It preserves the registered type,
IRQ and port, and writes back the BallPoint identifier reported in ECX,
setting the support flag when the identifier is nonzero. The getter
exposes no separate flag. Keeping the shared count for the session lets USER process the matching release,
including a release on unplug. A larger count is preserved. This
augments the existing mouse data in section 2.6 for relative posts. A
position-only tablet post does not raise the count. Tablet button changes use this path.


The x86 host check uses a mapper that removes bit 3 and leaves mapped
motion and the other buttons. It checks USB press and release, held
USB motion, foreign-instance chaining, an unrelated middle service call,
the prefix and chain address, and the count and posting gate. V4 on
each retail guest records the relative USB middle down/up pair and
left/right controls through USER.


#### Absolute delivery on Windows 95

Windows 95 RTM and OSR2's VMOUSE absolute service queues ESI and EDI
and copies only AL into the AX of the registered USER mouse callback.
In the two bases the service is slot 11, and its delivery uses the same
client-state worker as the relative service. The callback (USER ordinal
299, also returned by ordinal 337) tests bit 0 of AX to move and bit 15
to scale BX and CX as unsigned 0..65535 coordinates. Raw VMOUSE button
state does not provide the movement and transition flags, and the
absolute flag cannot pass through the byte. The two retail bases therefore
need the direct callback for absolute motion.

On the first pending absolute position the System VM event requests SHELL
application time. While the request is outstanding, it retains that
position and coalesces later positions. Buttons and relative motion
drain without waiting for SHELL. The callback schedules a System VM
event if motion is waiting and no event already owns the queue. After
lookup, the first deferred position precedes the latest one. If SHELL
refuses the request or cannot resolve the export, the event consumes
the saved position and uses tablet position differences as relative
motion. The first sample seeds this fallback if there is no prior
position. A later absolute report can retry the lookup.

Windows 95 DDK KERNEL.DOC, "Application Time Events", and SHELL.INC
describe the services used to resolve the resident USER.EXE MOUSE_EVENT
export. The SHELL callback clears DF on entry. For absolute movement
the event uses the VMM client-state and nested execution services
(VMM.INC and the DDK VPOSTD sample) to call the export with AX=8001h,
BX=X and CX=Y, restoring the full Client_Reg_Struc afterwards. The
priority event uses PEF_WAIT_FOR_STI, PEF_WAIT_NOT_CRIT, PEF_ALWAYS_SCHED
and PEF_WAIT_NOT_NESTED_EXEC (4Bh in VMM.INC). The critical-section
and nested-execution guards augment WINUSB 1.4-pre's flags (09h) for
the direct USER call.

VMOUSE's Get_Mouse_Owner gates tablet motion to Windows. Button
changes still go through the shared relative VMOUSE service with
zero motion when another VM owns the pointer, so a press in Windows
can be released across a focus change. A turn posts one absolute
button change before rescheduling later changes or relative motion,
so VMOUSE can consume its pending message. There is no absolute
DOS INT 33h emulation.

### 2.6 VMOUSE told of a mouse (question 680)

At the first USB pointer's arrival, `VMD_Get_Mouse_Data`; where its type is `VMD_Type_Undefined` (0), so that VMOUSE has no mouse, `VMD_Set_Mouse_Data` with `VMD_Type_PS2` (4), IRQ 0, the buttons the pointer gives (2, or 3 where `RdcuHidInfo` says three or more) and port 0: IRQ 0 is what INT 33h function 24h answers for a PS/2 mouse, and VMOUSE takes the call as information for INT 33h, not as a device to drive (`MOUSE.DOC`). Never where VMOUSE already has a mouse (a PS/2 one), whose data are left as they are on arrival. Section 2.5 describes the later relative middle-button count raise. Whether Windows 95's `MOUSE.DRV`, which asks VMOUSE at Windows' start, then shows a pointer on a system with no mouse of its own is not read (V2).

### 2.7 Where the side runs (question 682)

At the first registration, where the platform helper answers VMM (record 0021) and `Get_VMM_Version` answers 4.00 or later: the keyboard side always; the pointer side where `VMD_Get_Version` answers (the one VMOUSE service the DDK says does not fail when VMOUSE is not loaded), else the pointer's events dropped with one log line. Below VMM 4.00 (rdc-winwdm's Windows 3.x edition, release 2), no upper side, as question 640 has it, one log line: VMD there has no post (section 1), and enhanced-mode input is rdc-usb-dos's Phase 7. The stand-in is never staged on 98 or ME (question 504), where `NTKERN` loads the system's own `hidclass.sys`.

### 2.8 The WDM side

In the stand-in's WDM file (`rdcuhcwd.c`): at that registration, the side's init, its DPC (`KeInitializeDpc`, `KeInsertQueueDpc`) and its timer (`KeInitializeTimer`, `KeSetTimer`, set again from its own DPC every 50 ms while a keyboard is served or bytes are left, and set elsewhere only where it is not set already, so that keys arriving faster never push the lights' reading out); `RDCUHC_UP` made of the side's arrive, leave, keys and pointer calls, each keyboard's `RDCUNT_KBD_STATE` and each pointer's buttons in the device's upper-side record; the lights given by `RdcuHcSetLeds`. One import more than the image has, `KeInsertQueueDpc`, in both Windows 98 lists and among the names both of rdc-winwdm's loaders give (`coverage.csv`, `vxd_sched.c` 1065); checked by `scripts/build-hidclass.ps1` as record 0023, step 3, has it. The image is kept for the session by WINWDM (R3). The VMM retains the two hook entries for the session and holds the event entry's address while an event is scheduled.

### 2.9 PS/2 beside it (question 683), and what is read in a guest

The PS/2 keyboard stays VKD's and the PS/2 mouse VMOUSE's; the side sends neither a command. The USB keys are forced into the buffer VKD fills from the PS/2 keyboard, so both type into the focus VM. The USB buttons are merged with each other, not with a PS/2 mouse's, which VMOUSE keeps: a post carries the whole button state, so a button held on the PS/2 mouse while a USB pointer posts may read as let go, unless VMOUSE keeps the buttons for each `Mouse_Instance` (V3); WINUSB, which drives the PS/2 mouse itself, keeps the two apart (`platvxd.c` 213-232), a way this side, which does not, has not.

Read in a guest, on Windows 95 OSR2 and the first release under `WINWDM.386`, emulator readings, as jobs of the shared guest queue: **V1,** the keys typed into Notepad and into a DOS box, windowed and full screen, the E0 keys, Pause and Ctrl+Pause, Print Screen and Alt+Print Screen, a held key's repeat, Ctrl+Alt+Del and the hot keys Alt+Tab and Ctrl+Esc through forced keys (rdc-usb-dos record 0010, section 15, item 11, open there too), the lights followed after a lock key on either keyboard, a PS/2 keyboard typing beside it, no key before the gate; **V2,** the pointer with the PS/2 mouse left in Device Manager and with it removed, whether a pointer is shown when VMOUSE is told of a mouse at a USB mouse's arrival; **V3,** the buttons with both mice held across each other; **V4,** relative USB middle down/up reaching USER with a native PS/2 mouse present and left/right as controls; **V5,** a tablet's absolute position with a DOS box windowed, full screen and in the background; **V6,** the `int 20h` sites of a library rewritten as R2 says, read in the side's first call. V4 and V5 passed on RTM and OSR2 in xHCI emulator readings (`docs/testing/hid-95-port.md`). V3 is the simultaneous mouse hold reading, distinct from V4's left/right controls.

## 3. How it is checked

| Step | Tests | Altered copies |
|---|---|---|
| 1 | The side's part with no system header, `rdcuhc9p.c` and its interface `rdcuhc9p.h`, over a fake of `RDCU95_VXD` and `rdcuhcnk.c`, in a host test `tests/host/rdcuhc9t.c` run by `scripts/test-95port.ps1` (MSVC 6.0 at `/Za /Od` and `/Za /O2` and as C++, Open Watcom 2, the WDK 7.1 for amd64; the WSL gcc while iterating): the bytes of letters, E0 keys, Pause with and without Ctrl, Print Screen with and without Alt, modifiers; a sequence whole or not at all; F13 and the keypad comma; a modifier held on two keyboards given once and let go by the last, in either order and with a keyboard leaving, and a refused first make not counted; more keys down than 32 bytes of breaks, the gate shut and VKD full, every break still given and the makes refused counted; a break whose make was refused not given; a repeat refused where it would take a break's room; the gate shut at each of its three causes and the bytes kept; VKD taking fewer than offered and the rest given first next; 64 at most at a time; the lights read from the system VM before the gate and the focus VM after, given only on a change; two pointers' buttons merged and let go; changes queued in order and the queue full; motion summed and held to its range; an absolute position posted before its button change, with separate turns for later changes and motion; relative input drains during lookup, the callback queues at most one event, and the first deferred position precedes the latest; VMOUSE told only where it has no mouse, with 2 or 3 buttons; the pointer side off where VMOUSE does not answer; the side off below VMM 4.00 | Each of the copies of `rdcuhc9p.c`, each with one rule broken, must fail the test by failed checks |
| 2 | `rdcuhc9v.c` and the WDM side, built in `HIDCLASS.SYS` by `scripts/build-hidclass.ps1`: its headers, its one export, its imports against `hidclass.imports`, both Windows 98 lists, the Windows 98 DDK's import libraries and `winwdm-surface.exports`. The MSVC 6 x86 `msvc6-hooks` leg of `scripts/test-95port.ps1` executes `tests/host/rdcuhc9x.c`: linked hook prefixes, hook bodies with fake chains, paired and unrelated calls, the count and posting gate, SHELL refusal and missing export, fallback and retry, owner-change button release, USER register arguments, event flags and the full client-frame restore. The fixture emulates the services at their call sites. VMM installation, the retail SHELL and VMOUSE behavior, and the WDM setup need guest readings | Altered copies cover these rules and the relative middle hook, call-site match, prefix validation and port retention |
| 3 | V1 to V6 (section 2.9), emulator readings, jobs of the shared guest queue for a later release (roadmap question 1343). They need record 0023, step 4 (this project's HID minidriver), for a USB keyboard or mouse to reach the stand-in at all | - |

## 4. The steps

| Step | What | After |
|---|---|---|
| 1 | The part with no system header and its host test (section 3) | Record 0032, step 1 (`rdcuhcnk.c`) |
| 2 | `rdcuhc9v.c` and the WDM side, in `HIDCLASS.SYS` | 1; record 0023, step 3 |
| 3 | The readings of section 2.9 | 2; record 0023, step 4 |

## 5. What changes, what stays

Changes: `src/basic/standin/hidclass` (`rdcuhc9p.c`, `rdcuhc9p.h`, `rdcuhc9v.c` new; `rdcuhcwd.c`'s choice of the upper side and its 95 side; `README.md`), `scripts/build-hidclass.ps1` (the two files more), `scripts/imports/hidclass.imports` (`KeInsertQueueDpc`), `tests/host/rdcuhc9t.c` and `scripts/test-95port.ps1`, a test record, task 6.4's line and questions 676 to 683 of `docs/roadmap.md`, record 0032's pointer to this record, the indexes. Stays: the HID core and every answer it gives; the NT side and `rdcuhcnk.c`; the stand-in's own part; record 0023's design, of which this is step 5; rdc-winwdm, asked for nothing.

## 6. Questions

Each is also a numbered question of `docs/roadmap.md`, decided not by the maintainers' own choice but under their standing instruction, by its recommended option.

- **676. How the side reaches VKD and VMOUSE** (section 2.1). (a) One C file, x86 alone, with every VxD call an inline `int 20h` site, numbers written as numbers, and one naked event entry, behind a table the host test replaces, entered only after the platform check and VMM 4.00; (b) a VxD of this project's own beside the stand-in, fed by it; (c) rdc-winwdm asked for an export that makes VxD calls for an image. **Recommended: (a)**: one image and no assembler, R2 and R3 already hold for a library, and record 0034 makes the storage side's calls the same way; (b) adds a binary and a channel between it and a WDM image, which has no DDB to be found by; (c) is an import `WDMHOST.SYS` does not give, which would stop the image's load on NT. Decided: (a).
- **677. The keys** (section 2.2). (a) The NT side's translation, its records written as set-1 bytes, Print Screen with WINUSB 9x's fake shifts; a ring of 256 bytes, whole sequences, room owed to the breaks of the keys given down, the modifiers counted across keyboards, each one's break owed once and given by the last to let it go; `VKD_Force_Keys` from the side's DPC in the dispatch pass behind WINUSB's gate, the bytes not taken put back first; the HID core's repeat; (b) WINUSB 9x's own table and `emit` carried as a second translation (no SysRq, no Break and no F13 to F24, two tables to keep); (c) the queue of the NT side, records rather than bytes. **Recommended: (a)**: one translation for both sides, and WINUSB's 9x delivery and gate as they stand; a byte queue is what VKD takes. Decided: (a).
- **678. The lights and the typematic** (section 2.3). (a) The focus VM's BIOS shift byte, as WINUSB 1.4-pre, read every 50 ms and given to every keyboard on a change; nothing sent to the PS/2 keyboard; the stand-in's typematic; (b) `VKD_Get_Shift_State` of the focus VM; (c) the lights not followed. **Recommended: (a)**: WINUSB's way on 95, with its dead-keyboard finding kept; (b) is a service whose answer for the system VM this record has not read; (c) leaves a USB keyboard's Caps Lock dark. Decided: (a).
- **679. The pointer's route** (sections 2.4 and 2.5). (a) VMOUSE's posts, relative and absolute, made in a System VM event scheduled from the pass; (b) WINUSB's `WINMOUSE.DRV` with its helper (a 16-bit driver in place of `MOUSE.DRV`, found through a protected-mode entry of a VxD); (c) the posts made from the DPC itself. **Recommended: (a)**: Windows 95's own mouse driver and VMOUSE stay in their places, DOS programs get the mouse through VMOUSE, and the absolute post is made from the system VM it asks for; (b) needs a DDB the image has not and two programs this repository does not carry; (c) makes the absolute post from whatever VM the pass runs in. Decided: (a).
- **680. VMOUSE told of a mouse** (section 2.6). (a) At the first USB pointer's arrival, only where `VMD_Get_Mouse_Data` says no mouse: `VMD_Set_Mouse_Data`, PS/2, IRQ 0, 2 or 3 buttons; (b) never; (c) always, at each arrival. **Recommended: (a)**: a system with no mouse of its own tells DOS programs it has one, and a PS/2 mouse's data are never overwritten, VMOUSE storing one mouse; (b) leaves INT 33h saying no mouse with only a USB one; (c) overwrites the PS/2 mouse's. Decided: (a).
- **681. The buttons and what is not given** (section 2.5). (a) The USB pointers' buttons merged, each change posted in order; left, right and middle in VMOUSE's bits 5, 4 and 3, no hook of `VMD_Set_Middle_Button`; buttons 4 and 5, the wheel and the horizontal wheel not given; (b) as (a) with the hook installed now; (c) the wheel given as keys. **Recommended: (a)**: the middle bit costs nothing and V4 shows whether it needs the hook, which is a callback of the image's own in VMOUSE's chain; Windows 95 has no wheel message, and (c) types keys a program did not ask for, as record 0032, question 609, found on NT 3.x. **Initially decided: (a). Revised under the maintainers' direction after V4: (b), with the mapper hook and shared count described in section 2.5.**
- **682. Where the side runs** (section 2.7). (a) Where the platform helper answers VMM and VMM is 4.00 or later: the keyboard always, the pointer where VMOUSE answers; below 4.00 no upper side; (b) the keyboard on VMM 3.x too (VKD's `VKD_Force_Keys` is there). **Recommended: (a)**: Windows 3.x is release 2, its input rdc-usb-dos's Phase 7, and a keyboard with no mouse there would be half an upper side never read. Decided: (a).
- **683. PS/2 beside it** (section 2.9). (a) Both PS/2 devices left to VKD and VMOUSE, nothing sent to them, the USB buttons merged with each other alone; (b) WINUSB 1.2's PS/2 lights after a USB lock key; (c) the PS/2 mouse driven by the side, as WINUSB's `ps2.c`. **Recommended: (a)**: (b) is the dead keyboard WINUSB 1.4-pre took out, and (c) is a device that is not USB, which is left out of the RDC USB repositories (maintainers). Decided: (a).

## 7. Amendment to sections 2.7 to 2.9, 3 and 4

**Status: Agreed** (maintainers: "Agree").

Steps 1 and 2 are built into `HIDCLASS.SYS`. The WDM file selects
the side on VMM 4.00 or later, where the keyboard goes through VKD
and the pointer goes through VMOUSE if its version call answers.
Below VMM 4.00 the stand-in gives no upper side. Windows 3.x remains
in release 2, Phase 12. Questions 640 and 682 originally brought Windows 95 keyboard and pointer support into release 1. The [current scope](../roadmap.md#decided) puts the side and its readings in release 2 (question 1345).

Read the merged driver first on Windows 95's first release and OSR2
under WINWDM.386 on RDC xHCI. Use the final package for the release 2
readings in tasks 6.3-R and 6.4-R. Confirm the stand-in loads and VMM
rewrites the service sites (V6), the USB INF binds the minidriver, and
input from the emulated USB keyboard reaches Windows. Read keys and
hotkeys, the VKD gate, LED reports, and input with Windows and DOS
focus (V1). Read motion with and without the PS/2 mouse (V2),
simultaneous USB and PS/2 button holds (V3), and absolute tablet
positions with a DOS box windowed, full screen and in the background
(V5). The recorded V4 relative-middle and V5 tablet readings passed
on both releases. Repeat them with the final binary and check left
and right buttons as controls for V4.

Verify the screen transitions, boot and device binding before changing
the driver. Require visible input and a working control for each
reading. For reproduced pointer failures, check interleaved PS/2 and
USB holds, callback retention, relative motion and button delivery
during delayed tablet lookup, and button release on disconnect on
the build host. Recheck the minidriver and the stand-in's imports and
exports after any change.
