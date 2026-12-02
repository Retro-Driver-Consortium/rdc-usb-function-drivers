# IOS storage recovery

[Record 0079](../design/0079-ios-storage-recovery.md) covers the IOS side
linked by both storage front ends. The driver build used dfd224c7.
The native link test runner's compiler fallback comes from 0.1.2.0
commit 0aa36991.

## IOS host suite

The test uses a fake I/O Supervisor and unit core. The before reading
at 94178b25 used the original driver code. Every leg failed the same
five checks; see record 0079, section 6.

| Compiler leg | Before | After |
|---|---:|---:|
| MSVC 6.0 C | 493 checks, 5 failures | 641 checks, 0 failures |
| MSVC 6.0 optimized boot | 533 checks, 5 failures | 682 checks, 0 failures |
| MSVC 6.0 boot C | 533 checks, 5 failures | 682 checks, 0 failures |
| Open Watcom 2 boot | 533 checks, 5 failures | 682 checks, 0 failures |
| WDK 7.1 amd64 | 493 checks, 5 failures | 641 checks, 0 failures |

The final suite caught 162 of 162 altered copies. The cases cover
steady-state reserve reuse, FIFO order, work-context allocation and
replacement, early and expired IOS events, late completions, stable
write data and CDBs, recovery limits, immediate permanent answers, and
the diagnostics counters. The fake also exercises timeout during retry
backoff and the previous retry policy on the WINWDM IOS route.

## Storage regressions

The build-host suites for the storage WDM front end, native NT
side and link resolver, boot side and bridge, SRB planner, UAS unit
transport, CD and DVD, SCSI commands, card readers, and the shared
URB adapter including its Bulk-Only proof passed with zero build
warnings. The NT suite caught 235 of 235 altered copies and its link
resolver caught 9 of 9. The SRB and front-end suites caught all 30,
112, 8 and 6 altered copies in their respective groups. The shared
adapter caught all 99, 135, 15 and 16 altered copies in its groups.

The UAS engine suite reported 3,595 checks and zero failures on MSVC 6.0
and Open Watcom 2. Each compiler caught 133 engine altered copies and
36 decision altered copies. Both also built the information-unit and
resume suites with zero warnings. The UAS front-end suite passed on both
MSVC 6.0 x86 legs, Open Watcom 2 and WDK 7.1 amd64. It caught 225 of 225
altered copies with no timeouts.

The first MSFE, MSNT, UAS and UAS front-end runs hit MSVC 6.0
intermediate-file errors in the shared temporary directory. The
isolated reruns completed with zero compiler warnings. The repository
text, lists, provenance, import, kit, version, settings, INF, catalog,
suite and source-arrival checks passed.

## Images

The storage and UAS build scripts each linked the x86 and amd64 SYS and
the x86 PDR in both the ordinary and LogE9 configurations. All builds
finished with zero warnings. The SYS imports met both Windows 98
export lists on x86 and their own lists on amd64. Bulk-Only also passed
the WINWDM.386 import check. The UAS x86 image adds the listed
ExQueueWorkItem import.

These image checks ran on the build host.

## CD acknowledgement and IOP departure

The tests added at 7af2a02a ran against the previous IOS side. On all
five compiler legs, the two CD acknowledgement checks failed: one with
both data blocks busy, and one with a data block busy and another kept
pending replacement. The departure and FIFO timeout cases passed.

With the dedicated CD header in fc311f74 and the final host tests,
the IOS suite reported 711 checks each on MSVC 6.0 C and WDK 7.1
amd64, and 752 each on MSVC 6.0 optimized, MSVC 6.0 boot C and
Open Watcom 2. All legs reported zero failures and zero build
warnings. The suite caught all 162 altered copies.

The zero-data CD REQUEST SENSE callback ran immediately in both
data-block cases. The host fake also read an occupied header, a kept
header awaiting refill, a refused sense clear and departure with the
private command outstanding. Departure with FIFO waiters and during
a retry pause answered each IOP once with IORS_NO_DEVICE. At 90,001 ms
the expired FIFO tail received IORS_TIME_OUT once. The surviving
waiters completed in order.

The storage resolver and WDM and IOS front-end suites, the UAS
engine and front-end suites, and the repository checks passed. Each
storage and UAS front end built with zero warnings in ordinary and
LogE9 configurations. The four builds passed the SYS import, PDR
export and image version checks. These were build-host readings.

## Overlapping CD sense acknowledgements and the FIFO bound

The tests at 5a70702e used the prior IOS side. All five compiler
legs failed four checks: the second acknowledgement for two failed
reads, the acknowledgement with a kept header, the acknowledgement
with a missing header, and the missing arrival log. The FIFO cases
passed before the acknowledgement change.

With the fix, both CD reads fail with no media and each IOS sense
IOP gets one immediate success. Only one private sense clear follows
both reads. A kept header is replaced in work, and a header that
could not be allocated at arrival produces a log and is refilled
in work after the first acknowledgement. The refill leaves newer
sense alone. The fake also checks completion and departure without
extra callbacks or a leaked reserve.

For a FIFO head, middle and tail waiter, the IOS timer was re-armed
at 89,999 ms and the waiter answered once with IORS_TIME_OUT at
90,000 ms. The surviving waiters and a newly appended waiter
completed in order. Departure with three waiters also gave each
IOP one answer.

The final IOS suite reported 796 checks each on MSVC 6.0 C and
WDK 7.1 amd64, and 837 each on MSVC 6.0 optimized, MSVC 6.0 boot C
and Open Watcom 2. Each leg reported zero failures. All 179 altered
copies were caught, including 17 additions covering dedicated header
ownership and refill, FIFO age, timer writes and retry decisions.
The source and image readings were made on the build host.

## Windows 98 SE emulator readings

These readings used QEMU with a single CPU on the lane's test box.
The shipped baseline was the genuine 0.1.1.0 package. The diagnostic
and fix readings used the image substitutions identified below.

| Package or unchanged bus driver | SHA-256 |
|---|---|
| Genuine 0.1.1.0 package | `0eb34916d63ac771760bbc887beb4ae937c661ec022339acaea21bd6ec4b2d6d` |
| `rdcuxhci.sys` | `f3c856b676dad5c5157e843b2d894409d72005e17fbb164f17bdcd6f811da785` |
| `rdcuehci.sys` | `8aa15144f789af523e60393b17b991e74d70c71a64111c0d2a2eb1bd9b0b3565` |

### UAS write load over xHCI

A single diagnostic emulator reading used the genuine package with
`rdcuas.sys` from branch `wt/uasbsod-diag` at 31a5fc31. That LogE9
image used the 0.1.2.0 I/O Supervisor side. Under a 400 MB sequential
write load, 298 write IOPs received IORS_MEMORY_ERROR (1Dh) 0-10 ms
after a nonpaged allocation failed in the I/O Supervisor calldown DPC.
The 4 KB retry failed too. The trace showed no IOS timeout, unit-core
error or device error. Two "Disk Write Error" screens followed.

Under the 400 MB load, shipped `rdcuas.sys` in the genuine 0.1.1.0
package showed three "Disk Write Error" screens in a single emulator
reading. The fix2 LogE9 image completed a single buffered 400 MB run
with verified data and no error screen. The rig cut the next run
before a verdict.

| UAS image or package | SHA-256 |
|---|---|
| Shipped `rdcuas.sys` | `69341399c1b6d8754ab51007d8c1fb58d4e86f4043d7ef6dfb1d4235a9579212` |
| Diagnostic LogE9 `rdcuas.sys` | `5d5e60ebb991024fe2d2098473e3bbe7a1dcf07ccc2a0314a7b23da81eb417d3` |
| Package with diagnostic LogE9 image | `70061f08ae0eb113cda87cd944fdb07edaefa6f36035c4fe6d53227bbbbf0fc3` |
| fix2 LogE9 `rdcuas.sys` | `0c855fcdf089754770861b65d897c974aefa6272ec3adb4ec6cc50a8b9fc7040` |
| Package used for the fix2 LogE9 reading | `842a8f1273b319e6339205198c19b6271a5e1f055c42b0b37da0a54188f058d4` |
| fix3 LogE9 `rdcuas.sys` | `d376e0575c9378c301b60090dc4bbfa2cf149c70981a33ad6a7ab2ce588cab6e` |
| Package used for the fix3 LogE9 reading | `6cb561294840818084beed74384e4fae0aa729acb5908463a7a073c4795eca95` |
| `rdcuasio.pdr` in every UAS reading | `5c3a7955580bc94fa6345a79e8437749fea8f7eb4dd623953df578778e4b082b` |

In a single emulator reading with the fix3 LogE9 image, a single
1 MiB write was held for about 100 s below the I/O Supervisor side.
The side answered IORS_TIME_OUT past its 90 s bound and Windows showed
"Disk Write Error". No unit-core or engine line appeared during the
hold. This case remains open and undiagnosed.

### Bulk-Only first writes after a fresh plug

On the STOR1W rig, the shipped EHCI leg failed 6 of 32 counted
first-write cycles, counted per stick. The six failures came from
three two-stick plug cycles with "Disk Write Error" screens and an
unreadable or mismatching read-back on the first stick. The fix3
ordinary images were built before the rebase from the same branch
source now recorded at 9fc57f23. With those images, 52 of 52 counted
first-write cycles passed with matching read-back and no error screen
(20 on EHCI and 32 on xHCI). Two fix legs and the shipped xHCI baseline
leg ended at the rig's 120 s guest-clock stop. The totals exclude cycles
without a verdict. There is no shipped xHCI baseline count.

| Bulk-Only image or package | SHA-256 |
|---|---|
| Shipped `rdcumsc.sys` | `848310c18240de27f0fd9050d270fa3a30cc5a877aeab33ea271b18b701cd5ad` |
| Shipped `rdcumsio.pdr` | `05a3441b1ab9ba097deb7324e63c7136c76f8bb9baa8a5291829b2b8ddc3cf7e` |
| fix3 ordinary `rdcumsc.sys` | `270c097fb2ae808c3a5eed353944771cb568145db64d291fe36ed7475208b466` |
| fix3 ordinary `rdcumsio.pdr` | `9c5a3456038b379b08d6747ff9da806f9b99be5c965807237d0cf86c1bbdb1c8` |
| Package with fix3 ordinary storage images | `9a9ed4b6b6d597c0bf7112c25045ea1b085b8ae2391bc0cee7dda6c3c10ac2d9` |

### Readings still owed

- Bulk-Only on the fixed rig needs 28 more EHCI and 16 more xHCI
  first-write cycles to reach 48 per controller.
- UAS needs the full three-run load proof and a CrystalDiskMark 2.2
  reading.
- Windows ME has no install medium for this reading. The XP control
  remains owed.

The maintainers decided to merge this branch on the readings above
and finish the proof afterwards (maintainers). For 0.1.2.0 they adopted
a 40 s deadline per IOP in place of the 90 s bound (maintainers).
That timing change is separate and still owed.
