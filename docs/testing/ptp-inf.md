# The Windows ME PTP camera INF: what was read

`src/class/inf/rdcuptpm.inf` (record 0045, sections 3, 4 and 7; roadmap task 11.2): its text and every section it references, checked on the build host by `scripts/check-ptpinf.py`. The reading is the build host's only; the INF is not read in a guest, and no file of Windows is read at check time.

## What was run

- `python -B scripts/check-ptpinf.py --self-test`: 110 checks on the INF, no failures; 38 altered copies of it, all 38 caught. The check is a step of `scripts/build.ps1`, and it runs the same cases.
- The tree's text check (`scripts/check-text.ps1`) was not run here; the INF's bytes are checked by `check-ptpinf.py` itself, and the build runs the text check over the tree.

## What the check holds the INF to

- **Text:** ASCII with CRLF, no control byte other than TAB; a head comment of three lines or more that names PTP and ME; the file begins with that comment.
- **The whole file's sections:** its own seven and no others (`[Version]`, `[Manufacturer]`, `[Models]`, `[RdcuPtpM]`, `[RdcuPtpM.DeviceData]`, `[RdcuPtpM.Events]`, `[Strings]`), so no `.Services`, `.HW`, `.AddReg`, `.Files` or NT-decorated section.
- **[Version]:** signature `$CHICAGO$`, class `Image` with its class GUID, provider `%Provider%`, `LayoutFile` as ME's, `DriverVer` with the placeholder date and 0.1.0.0 (question 75).
- **One model, the class id alone:** `USB\Class_06&SubClass_01&Prot_01`, once, with no vendor or product id anywhere.
- **[RdcuPtpM]:** `Include=sti.inf` and `Needs=STI.PTPUSBSection`, `SubClass=StillImage`, `DeviceType=2`, `Capabilities=0x35`, and `DeviceData` and `Events` naming its own sections; no file of its own (`CopyFiles`, `SourceDisksFiles`) and no registry value of its own (`AddReg`).
- **The sections it references:** `Needs` names `STI.PTPUSBSection`, one of the sections record 0045 names in ME's `sti.inf`; the `DeviceData` and `Events` targets exist in the INF; `STI.USBSection.Services`, which the record names as absent from ME's `sti.inf`, is named nowhere.
- **The device's values:** `[RdcuPtpM.DeviceData]` holds the values of ME's `[STI.PTPUSBDeviceData]` (`Model=PIMA15740`, `Server=local`, `UI DLL=sti.dll`, its UI Class ID and `ptpusb.dll`'s `TransportCLSID`), and `[RdcuPtpM.Events]` the Connected and Disconnected GUIDs of ME's `[STI.PTPUSBDeviceEvents]`.
- **The strings:** provider `Retro Driver Consortium`, the display name `Digital still camera (PTP) (RDC)`, quoted event names, and every `%string%` used defined and every one defined used.

The sections and values the check carries are the read recorded in record 0045, sections 1 and 4, from ME's `sti.inf`, SHA-256 `e3b413f0796a11c482ab26e1e8ca514e9b4ecd93f5b3e8151acfa3795d260f64`. No Microsoft file is read by the check, and none is tracked.

## The altered copies

Each copy differs from the INF in one respect, and each must fail: the model id's class, protocol or form changed, or a vendor id used; `Needs` changed to `STI.USBSection`; a `.Services` section or a `Services` value added; `AddReg` or `CopyFiles` added with its section; a second model or a vendor model added; an unknown section added; the class, class GUID, provider, signature, `LayoutFile` or `DriverVer` changed; the display name changed; a `[RdcuPtpM.DeviceData]` value changed, added or removed; an event GUID changed or an event line removed; an event name left undefined; `Events` naming a missing section; `Capabilities`, `SubClass` or `DeviceType` changed; the head comment removed; one byte of 0x80 or above, one LF with no CR, and one CR with no LF. All 38 were caught.

## What was not read

A guest: no PTP camera model was read for the emulator, so `rdcuptpm.inf` is not installed or tried anywhere (record 0045, section 7); the release notes say so. A camera: whether a given camera works with ME's `ptpusd.dll` is not read. The INF's values are held to the read of ME's `sti.inf` that record 0045 records, not re-read from the media here.
