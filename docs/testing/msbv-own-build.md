# The early-owner VxD build

The Own build and its host suite moved to rdc-usb-windows (its record 0085).

Design record [0049, section 13](../design/0049-windows-9x-from-a-usb-disk.md#13-the-firmwares-int-13h-under-windows-and-the-early-owner-questions-1140-to-1145),
step 2a. This is a build record, not an emulator reading. The ownership walk,
controller start, enumeration, capacity reads and BPB logging have no guest
reading. The image is not staged. Its hook still passes every call on;
there is no INT 13h serving or hand-over.

## Build and checks

The core is given to `build-msbv-own.ps1` by `-CoreDir`, read without
modification: rdc-usb-core `071261317850e7d4d52f7e13863fa22da8f0842c`
(contract 0.25, with its record 0075: the xHCI core enumerating its root
ports from its start for a host of the contract alone, which this VxD is).
The repository's own pin, `scripts/core.commit` (contract 0.18), stays for
the other drivers until it moves; the VxD's source builds against both
(`RDCU_START.Firmware`, of 0.25, set only where the contract has it).
The build commands, with local kit paths supplied through their arguments:

```
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build-msbv-own.ps1 -Msvc <kit> -CoreDir <core>
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build-msbv.ps1 -Msvc <kit>
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/check-text.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/check-lists.ps1
```

The own build supplies the compiler's include directory for `stdarg.h`,
as the other driver builds do, and the core's common include directory.
No runtime library is linked. The unused-local warning is suppressed only
for the pinned core's `xhci_hubctl.c`, through a generated forced header;
other warnings remain errors. The link uses a response file. The header
check invokes the linker's dumper entry directly because the separate
launcher did not finish in this environment.

The image's LE header has no imported module and exports its DDB alone.
The probe image is 16,149 bytes, SHA-256
`e1aa25a3578f8e1a2ff17bf19c2e7430dcbb0f8bb3cb04974d4d4e6df38133bf`;
it includes the probe's own later fixes, merged into this branch.

The own image is 448,757 bytes, SHA-256
`0788c9b421060d476a6ba523016d37d8695f9801b7b57e35f058dd8e732071ee`.
Its LE object virtual size is 429,753 bytes; the page-rounded locked image
is 430,080 bytes. Runtime heap and DMA memory are additional.

The text check reported 1,085 files, all ASCII with CRLF. The lists check
reported 57 ticked tasks and each task number present once.

## Host suites

`scripts/test-msbq.ps1`, the ownership suite: MSVC 6.0 unoptimized and
`/O2`, Open Watcom and the WDK 7.1 amd64 compiler each 74 checks with no
failure; 15 of 15 altered copies caught. Its test is built under a
filename distinct from the unit's. The cases cover the service names,
named and native PCI location strings, class-key truncation, traversal and
output bounds, the PCI configuration address, and diagnostic FAT walks
over a superfloppy, MBR primaries, extended partitions and GPT, with
failed reads and bounds.

`scripts/test-msbv.ps1`, the probe's suite, on this branch: each of the
four legs 96 checks with no failure; 56 of 56 altered copies caught.

No roadmap task is ticked on this work.

## Limits still owed

- Matching and serving (plan steps D to G). After the drain the scan's
  BIOS drives and the units present are matched (`rdcumsbm.c`), each boot
  sector read through the unit core with a per-stage bound of 1 s; the
  3 s budget is checked before each read, not inside one. A read to a
  device that answers nothing takes Bulk-Only's fixed 5 s command stage,
  its data and status stages (1 s each, a status retried once) and a
  REQUEST SENSE of the same stages, about 15 s, so `Device_Init` may run
  past its 10 s window and 3 s drain by that much per read in progress; a
  served call's stages are bounded at 5 s each: a 127-block request's
  command, its two data transfers and its status, then a REQUEST SENSE's
  three stages, about 35 s on a silent device before any reset recovery. A served drive is bound by its slot, the device's identity and
  the medium generation, checked afresh before every call after one pass
  of the work entries; a unit gone or replaced, or a transfer kept, makes
  the drive answer 80h from then on. One call is served at a time; a
  nested one is answered AAh. The serving of one call is a pure part
  (`rdcumsbs.c`) over the host's pass, transfer and V86 memory.

- The clock (design record 0049, question 1146) is the PIT sampled inside
  each polled span with VMM's system time across the gaps (a pure part in
  `rdcumsbq.c`, host-tested); its resolution is the system time's step
  measured over 100 ms at `Device_Init`, and with no step or one above
  16 ms no controller is taken. Read on Windows 95 OSR2 in an emulator
  and, for the step alone (1 ms), on 98 SE and ME.

- Each started controller's work entry runs on a 16 KB stack of its own
  from the VMM heap, allocated before the controller is created; a
  controller without one is not started. One presentation to the class
  binding runs at a time (design record 0049, section 13.4), and the
  class's service runs only while none does. A wait inside it, with no lock held, polls for at
  most 2 ms of the call (a test figure, as the DOS host's) and then parks
  back to the pass, which serves the other controllers and resumes the
  entry at the wait's end, on a wake, on the wait's event or on the cancel
  word. Waits outside the work entry (start, create, the class binding's
  service) are served inline. The window closes admission only (no new
  presentation to the class); the work already admitted goes on, passes
  running for at most 3 s more while a work entry is parked or a
  presentation runs; an inline wait outside a work entry may run past
  that by its own bound. The cancel word is set only by a stop or a
  removal, never by the window. An interrupt taken while a work stack
  runs uses that stack; no guest has read the stacks' depth or VMM's
  behaviour on a stack of the VxD's own.

- `RDCU_DEV_INFO` of the pinned contract has no USB address field. The
  device log says the address is unavailable and records VID:PID, speed,
  root port, route and every interface's class, subclass and protocol.
  Exposing the address needs a core-contract change and its design record;
  private controller layouts are not read here.
- The host's interrupt-masking sections keep the interrupt flag the
  outermost one found, so an entry with interrupts masked (the hook may be
  entered so) never leaves with them enabled; the work stack's switch
  carries EFLAGS through unchanged.
- The ten-second window covers controller starts and the enumeration
  work loop after identification. It closes admission and stops further
  diagnostic reads; it cancels nothing. A core's non-waiting reset/stall path cannot be
  preempted by this host; no guest has measured the wall-clock bound.
- Native instance strings are devfn paths back through PCI bridges, not
  bus numbers. The interface facts are documented in the
  [instance-format description](https://raw.githubusercontent.com/pciutils/pciutils/master/lib/win32-cfgmgr32.c),
  around the comment beginning "Device Instance Id for PCI devices";
  no source body was copied. Named instances are formed by the loader's
  `src/kernel/vxd_tree31.c`, `function`. The native root terminator and
  bridge-path comparison still need guest readings beside the named form.
- An EHCI and its same-slot companions are taken only if every member is
  positively ours; an unreadable member refuses the group. EHCI starts
  first. More complicated companion routing needs evidence before any
  wider grouping is admitted.
- BPBs are diagnostic candidates, never used here to mount or match a
  disk. GPT metadata and boot sectors above the 32-bit LBA range, more
  than 4,096 GPT entries, and non-integral entry packing are reported as
  incomplete. A failed diagnostic read keeps its buffer for the session,
  since the slot interface does not distinguish a retained transfer from
  an ordinary read error.
- Locked image memory is calculated from each LE object's virtual size,
  rounded separately to 4,096-byte VMM pages. Runtime heap and contiguous
  DMA allocations are additional and cannot be measured without a guest
  reading. The build prints both virtual and page-rounded image sizes.

## Retained scan records

Record 0049, section 13.9: the scan's host suite passed 159 checks with
zero failures on each of its four legs: unoptimized x86, optimized x86,
the second x86 compiler and amd64. All 110 altered copies were caught.
The cases include each standard DDT BPB field, absent FAT32 fields,
register and raw-buffer retention, serving and matching copies, eight
DOS drives, 26 tables, exact termination, segment-alias loops and failed
reads. The FAT32 extension remains absent because the local material
does not confirm its layout in DOS 7.1's DDT; such a volume is unknown
to the match.

Both images built with no imported module or runtime library. The
ownership build's preprocessed scan check passed: no sector-zero read
through 02h or 42h remains in it. The probe retains those reads. The
resident accessors are `RdcuMsBvDriveCount` and `RdcuMsBvDrive`, declared
in `rdcumsbp.h`; the indexed accessor returns a const record or zero.
This is host and build evidence only; no guest scan reading is claimed.
