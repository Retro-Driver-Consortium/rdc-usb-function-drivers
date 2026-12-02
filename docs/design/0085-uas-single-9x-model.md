# 0085 - One UAS model on Windows 98 and ME

Status: taken under the overnight rule, checked by a second opinion;
maintainers to confirm.

## Cause

On a fresh Windows 98 SE UAS install, the treefreeze pkg4 package went
straight to Ready to install. With pkg5, the hardware wizard showed
"Windows has found an updated driver" and offered other drivers that
should work. The `USBDRV/uas/98-me/rdcuas.inf` in pkg4 had one
`[UasModels]` entry. The same file in pkg5 had a second entry for
`USB\Class_08&SubClass_06&Prot_62`, added by commit `afe73930` for
[record 0082](0082-uas-mapper-mode-9x.md). Both entries match the fresh
device, giving the wizard two models to offer. The newer `DriverVer`
stamp matters when comparing against an installed driver. Both models
in pkg5 share the same stamp.

## Release and lab binding

For 0.1.2.0, ship only the own-IOS `Uas.Dev` model in `[UasModels]`.
xHCI98 uses the same single-model approach with its `Uas.Dev` line
at `src/uas/xhciuas.inf:46`. Keep `[Uas.MapDev]`, `[Uas.MapDev.HW]`,
`[Uas.Map.HW.AddReg]` and `UasMapDesc` for lab binding.

Windows Map setup is deferred in 0.1.2.0 (rdc-usb-windows record 0142).
Setup uses own-IOS. The installer groundwork recognizes the installed
section by the name `Uas.MapDev`, and its host fixtures use a separate
INF. The lab-only source template is
`src/basic/uas/lab/rdcuasmp.inf`. Its single model in `[UasModels]`
binds the UAS class ID to `Uas.MapDev`. `[UasModels.NTamd64]` is
empty. The other sections match `rdcuas.inf`. Setup and release
packages stage UAS files by name and omit the lab INF.

Set `RDCU_DRIVERVER_DATE` to the date in the matching build's
`rdcuas.inf` and stamp the lab copy with `Copy-InfStamped` from
`scripts/driverver.ps1`. Put the stamped `rdcuasmp.inf` beside the
matching x86 `rdcuas.sys`. On a qualified Windows 98 or ME stack,
point Have Disk to `rdcuasmp.inf` and select
"USB Attached SCSI Storage, Windows Map (RDC)".

## Checks

The build-host INF check requires one own-IOS model in each shipped
models section, one Windows Map model in the lab `[UasModels]` and
an empty lab `[UasModels.NTamd64]`. It checks the common install
sections and compares the shared content of both INFs. Its altered
copies exercise extra and missing models, wrong model targets and
drift in the shared sections. Run the UAS host suites as a regression
check. A fresh Windows 98 SE install with the rebuilt package would
verify the wizard goes straight to Ready to install.
