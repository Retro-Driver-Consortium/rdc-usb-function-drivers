# The URB adapter's kernel part and the WDM host, on the build host

What was run for design record 0031, step 2 (sections 10 to 12; task 1.4), on the build host: no guest, no machine, no emulator, no device. Host-only for now, not read yet in a guest: no front end links the two files until record 0029's or 0030's front end step. Sources: this branch at `6867020`, at the working files' bytes (CRLF); after it only comments and the stated context of `RdcuClWhStop` changed in `rdcuclwh.c` and `.h`:

| File | SHA-256 |
|---|---|
| `src/adapt/rdcuclaw.c` | `911fd57c2bda5755a42c79c0fe39d09b0819401c1a72e8168f3a5da1403fc93c` |
| `src/adapt/rdcuclaw.h` | `fcfef456415aea0a9132ca7269ae5fe37a1ee36219c67a2f7001c0f184bd38c6` |
| `src/adapt/rdcuclwh.c` | `a5d80f81af634359d05fb7ae7bcc942288a300b4286a37feed9672b7a06b8e60` |
| `src/adapt/rdcuclwh.h` | `83247c23826e5a7ae8abf5fd01a31ba7452ba7bbd77c7122df769621c740367f` |
| `src/adapt/rdcuclau.c` | `654964c04dd7f28025b563bedc336084324087ef1ea61bc73d0deebd1580e346` |
| `src/adapt/rdcuclau.h` | `c421225f12a54bce2c16404486401ed237ca53c9b779758b5f75ab230cd078a3` |
| `tests/host/rdcuclwx.c` | `6eaf4cf6b5f278a574cac803043fa50cfdfcbf2b962e79ab9b6ab2be80364588` |
| `tests/host/urbwdm/wdm.h` | `1ae6da28f7e028a5e1bb9888922c19b74edeb682d83649f346613abfc1b4e2df` |
| `tests/host/urbwdm/usbdi.h` | `cab754b049b16f44589d947ef135a302cf5fdfea358003e2b6c955468bfa750b` |
| `tests/host/urbwdm/usbioctl.h` | `aab2e57550cb881ec58d5e51ebbefe16f15e1c814698a3a40e43d1f4300de91e` |
| `tests/wdm/rdcuclwk.c` | `93ddf0b3f5753ab58a77519e3bdf7070ee3b15468d6688a4c68609b05a3bb95f` |
| `scripts/test-urbad.ps1` | `b10acd5654967f3e8b35973f191b047bcf0ed7e121335c441acb4ecfafbbddcb` |
| `scripts/build-urbad.ps1` | `05f19b3a6ed27e046aee26040a97dd5af52d7dc7b66cf74779deff4a42adc23c` |
| `scripts/imports/rdcuclwk.imports` | `67ddf5738ae434f2f5a2a7c6bb704b406573e3953c518574a6b7f9d78f2f9c62` |
| `scripts/imports/rdcuclwk.amd64.imports` | `3d6613bdc44a918050d4ac9bdacbb499be2d07a171695da85d0d01127210f62e` |

`scripts/test-urbad.ps1`, one run, every leg built at the run, on a second build host with the same kits (MSVC 6.0, Open Watcom 2, WDK 7.1), `rdcutypes.h` from an rdc-usb-core checkout at `ef1986f`, exit 0:

| Leg | Result |
|---|---|
| step 1's test `rdcuclwt.c`, its five legs as `adapter-over-urbs-pure.md` has them | 561 checks, 0 failures each |
| step 1's altered copies | 74 of 74 caught |
| `rdcuclwx.c`, MSVC 6.0 x86, C `/W4 /WX /Za /Od` | 236 checks, 0 failures |
| the same, C `/W4 /WX /Za /O2` | 236 checks, 0 failures |
| Open Watcom 2 `wcl386 -w3 -we -ox` | 236 checks, 0 failures |
| WDK 7.1 amd64 `/W4 /WX /O2` | 236 checks, 0 failures |
| altered copies of `rdcuclaw.c` (35) and `rdcuclwh.c` (11), each built with MSVC 6.0 `/W4 /WX /Za /Od` | 46 of 46 caught |

`scripts/build-urbad.ps1`, one run on the same host, the Windows 2000 DDK and the Windows 98 DDK's import libraries from its kits, exit 0:

| Step | Result |
|---|---|
| x86: the four files with MSVC 6.0 `/W3 /WX` and the Windows 2000 DDK, linked with its `wdm.lib` and `ntoskrnl.lib` into `rdcuclwk.sys` (18,368 bytes) | built; machine 14C, subsystem native 4.00 |
| x86 imports | 30 rows, within `rdcuclwk.imports` and both Windows 98 lists ("OK: import check: 1 binaries within their lists and both Windows 98 floors"); each row declared by the Windows 98 DDK's `LIB_I386_FREE_WDM.LIB`, `_HAL.LIB` or `_NTOSKRNL.LIB` |
| amd64: the same with WDK 7.1 `/W3 /WX`, `rdcuclwk.sys` (24,064 bytes) | built; machine 8664, subsystem native 5.02 |
| amd64 imports | 28 rows, within `rdcuclwk.amd64.imports` ("OK: import check: 1 amd64 binaries within their lists") |
| altered copies: four of `rdcuclau.h`'s numbers on x86 (`RESET_PIPE`, 98's `CANCELED`, `STATUS_CANCELLED`, `SHORT_TRANSFER_OK`), three on amd64 (`DEVICE_GONE`, WDK 7.1's `CANCELED`, `BULK_OR_INTERRUPT`), the bus interface's layout with a field left out on amd64 | 8 of 8 failed their compile at a number check (C2118) |

The images' SHA-256 are not given: each link stamps its time, so they differ at every build.

What the checks of `rdcuclwx.c` read, by case, each expectation written from record 0031 and the published USBDI interface, not from the adapter:

- **The bind:** the device descriptor, the configuration's head and the whole read; the bus's interface asked once and let go; `SELECT_CONFIGURATION` with each interface of the set at alternate 0, in the configuration's order, each `USBD_INTERFACE_INFORMATION` of its size and pipe count, `MaximumTransferSize` 64 KB on every pipe; the set given or every interface, a member the configuration lacks and an empty set refused with nothing selected; a second bind of one device object refused with no request sent and the first's selection kept, another device object bound beside it; a stalled descriptor and a failed select mapped; each of the bind's eight allocations failed in turn, a failed bind leaving nothing (the speed query's going on to the configuration's answer); `RdcuClDevInfo`'s fields.
- **The speed.** A High Speed bus answer takes precedence over the companions. The adapter drops them and fits bulk endpoints before selection. A negative answer preserves SuperSpeed from companions and otherwise means Full Speed. With no answer, the configuration gives the speed (companions, 512-byte or 64-byte bulk). See record 0052, section 7.
- **Pipes:** the handle taken by the endpoint's address with the bus giving `Pipes[]` in the reverse of the descriptors' order; the same endpoint twice, an alternate not selected, a pointer not at a descriptor, `Transfers` above 32, `MaxLength` above 64 KB, more than 1,024 packets refused; an allocation failed; a closed handle refused for a close and a submit (its record kept, closed, until the unbind; the test's pool frees at once); nothing left of a failed open, the two closed pipes' records alone until the unbind.
- **Bulk and interrupt:** the URB's function, size, flags (IN with `USBD_SHORT_TRANSFER_OK`), handle, length and buffer; the completion by the DPC, never inside the bus's completion, the submit or the cancel, and never with a lock held; a short IN with and without `RDCUCL_XF_SHORT_OK`, more bytes than asked held, a stall, an error with a device gone; `Transfers` refusing a third with `RDCUCL_E_BUSY`, a resubmit from the completion accepted and sent; a stack that completes inside `IoCallDriver` with the DPC run at once on another processor.
- **The zero-length packet:** a second URB of length 0 after a whole number of packets, the transfer completed once after both with the data's bytes, its failure the transfer's, none after a short last packet or a failed data URB.
- **The cancel of one transfer:** the transfer's own IRP cancelled and not the other's, a second cancel and a cancel after the completion doing nothing, 98's `CANCELED` with `STATUS_CANCELLED` mapped; the bus ending the IRP inside `IoCancelIrp` with the DPC run at once, the completion after the cancel lets go and the slot free again; a cancel asked while the submit's `IoCallDriver` runs, made once by the sender; a cancel asked once `IoCallDriver` has returned, in the gap after the sender's look at the lock (the test's kernel runs it at the sender's first let-go of the lock, as on another processor), made once by the canceller; before and during the zero-length packet; of a transfer never submitted or naming another's storage.
- **Drains:** a pipe cancel's `ABORT_PIPE` on the endpoint's handle, every transfer completed cancelled before it returns, a resubmit from a completion refused `RDCUCL_E_REFUSED`, another pipe untouched, the pipe accepting again; two aborts not answered and the abort sent again each slice until the third ends it; nothing sent with nothing accepted; the pipe reset's drain then `RESET_PIPE` on the handle; the close's drain, memory freed, the handle invalid.
- **The select:** the interface's pipes drained first, another interface's untouched, `SELECT_INTERFACE` of its size and pipes with the configuration handle and 64 KB, the old handle invalid, the new alternate's endpoint opening and the old one's not; `NO_BANDWIDTH` answered `RDCUCL_E_NOBW` with the alternate kept; an interface outside the set and an alternate it lacks refused.
- **Control transfers:** a string descriptor, a class interface IN, a vendor device OUT, `GET_STATUS` of an endpoint, `CLEAR_FEATURE(ENDPOINT_HALT)`, `GET_CONFIGURATION`, `GET_INTERFACE`, each in its function with its fields; `SYNCH_FRAME` in `CONTROL_TRANSFER` with no handle, the default pipe's flag and the SETUP packet whole; the three refused requests and a `wLength` above the length with nothing sent; the bytes held at `wLength`; a stall; a request the bus does not answer ended `RDCUCL_E_TIMEOUT` at the timeout asked, its IRP cancelled and waited for.
- **The device reset:** a restore without an end refused; begin, restore and end once each; a submit refused and another operation `RDCUCL_E_BUSY` inside the begin, the function's own pipe cancel passing, a reset from an entry refused; every transfer completed first; `IOCTL_INTERNAL_USB_RESET_PORT`, the configuration selected again, the restore's select and open, its pipe refusing until the end and accepting after, with the new selection's handle; the old pipe invalid and never the restored one; a restore's failure, the port gone (`STATUS_NO_SUCH_DEVICE`, `RDCUCL_E_GONE`, no restore); a cycle sent as `IOCTL_INTERNAL_USB_CYCLE_PORT` with no restore and its end told; another kind refused; a reset with no entries.
- **Isochronous:** `ISOCH_TRANSFER` of its packets' size, IN with `SHORT_TRANSFER_OK` and `START_ISO_TRANSFER_ASAP`, the offsets, no start frame with ASAP and the start frame without it; each packet's answer and the bytes summed; packets not back to back refused with nothing sent; the unbind draining it.
- **Streams and values:** 0 streams with no flag, the open not supplied, the close refused, an empty set refused; the two values and the resume state not supplied; the version.
- **The unbind:** every transfer completed, nothing left, no DPC queued.
- **The WDM host's services:** a table of another version, without `Work`, with a restore and no end, or with settings and no table refused; a setting as read and copied at the make, one outside its bounds read as its default, an index past the table refused; the lock a spin lock, a wake and a timer asked with it held; an event's wait timed out at its time, signalled, a synchronization event consumed, a notification event staying set until reset; a sleep, a stall, the clock in milliseconds; memory zeroed; transfer memory contiguous, page aligned, zeroed, its device address the physical address of its start, given back as contiguous memory, an alignment not a power of two or above a page refused, sizes past the bound refused with nothing allocated; a line queued and not given to the sink inside the call, a line with no room dropped; `RdcuClWhStart` with no thread answering `RDCUCL_E_NOMEM` after binding and unbinding, and a failed bind sending one request and making no thread; nothing left.
- **The whole run:** no memory left, no lock held, no DPC queued, no thread's end run.

The altered copies each change one rule: `MaximumTransferSize`, the bind's alternate, the handle by index, the bus's speed ignored, the bus's interface kept, the transfer's flags, the zero-length packet sent after a cancel, its status lost and a dropped one answered as success, the sender's and the cancel's holds, the sender's hold let go apart from its look (the code before the fix below), a cancel during the send made twice, a cancel of a queued transfer lost and a second cancel made, the drain's slice, the abort's handle, a pipe cancel that leaves the pipe open, `RESET_PIPE`'s function, the select's handles and its drain, the default pipe's flag, the control transfer's cancel at the timeout and its bytes held, the reset's gate, its select again, a restored pipe open before the end and gated after it, a cycle sent as a reset, two functions on one device object, the isochronous start frame and offsets, the unbind's drain, the bind's set unchecked; and of the WDM host, the settings' bounds and copy, the signalled wait, the alignment, the start's unbind, the clock, the sleep, the memory's zeroing, the transfer memory's device address and its contiguous allocation, the log's bound, and a closed handle taken as valid.

Earlier runs, not kept as readings: builds with gcc under WSL while writing (`-m32 -std=c89 -pedantic -Wall -Wextra -Werror`, one with AddressSanitizer and UndefinedBehaviorSanitizer, 228 then 229 checks, 0 failures), the altered copies by a loop of the scratch folder's (one, a slot count halved, not caught: it showed the second slot a transfer that the design first had was never used, and it was taken out); the legs without the altered copies on the first build host (230 checks, 0 failures on each of the four, after a WDK 7.1 leg had refused a line it found unreachable); and on the second build host at `8d08a08`, every leg passing and 35 of 42 kernel altered copies caught, the seven others not built because `/W4 /WX` refused a constant condition, an unreferenced parameter or an unreferenced function in them; each was written again at `51812ba`, and there every leg passed at 230 checks with 42 of 42 caught and the WDM build passed (24 x86 and 22 amd64 import rows). An independent review then found that the host's threads were waited for by events set before their end, that a `Deferred` admitted could be entered after the detach began, that a refused second bind first selected the configuration again, that the transfer memory did not meet `rdcuclsv.h` (contiguous, below 4 GB, its device address) and its bound could wrap, that the log called its sink inside the call, that the first thread's process context was not stated, and that a closed handle was read after it was freed, the test's pool hiding it; each was changed, with the cases and altered copies above, at `636a13a`, where every leg passed at 236 checks, 45 of 45 caught, and the WDM build passed (29 x86, 27 amd64 rows). Further inspection found that a thread whose object could not be referenced was not waited for, that a handle checked on its list could still be freed by a close before it was read and that a later pipe could take a closed one's memory, and that a line queued while the executor waited with nothing due could wait unbounded; each was changed at `6867020`, the run above (a closed pipe's record kept until the unbind, a thread's handle kept and waited on where its object cannot be referenced, the log drained at every turn with no executor wait above 100 ms). At `636a13a` a run built with gcc and AddressSanitizer under WSL read 236 checks, 0 failures; a plain build at first failed the reset case's old-handle check where the pool gave the old pipe's memory to the restored pipe, two handles of one address; with the closed records kept since `6867020` that cannot happen, and the check reads both that the handles differ and that the old one is refused.

**The sender's gap.** An independent review found that the sender read `CancelAsked` under the lock, let the lock go and took it again to let its hold go: a cancel asked between the two, on another processor, found the sender still holding and left the cancel to it, and the sender, having looked, did not cancel; the transfer stayed sent and every later cancel of it did nothing. The sender now lets its hold go in the same hold of the lock as its look (record 0031, section 10), and the case above reads it. `scripts/test-urbad.ps1` at the commit that made the change, one run on the build host, `rdcutypes.h` from an rdc-usb-core checkout at the commit of `scripts/core.commit`, exit 0: `rdcuclwt.c` 561 checks, 0 failures, on each of its five legs, 74 of 74 altered copies caught; `rdcuclwx.c` 240 checks, 0 failures, on each of its four legs; 47 of 47 kernel altered copies caught, among them the code before the change, which fails the new case. The adapter is written here, not drawn from a parent project, and the same pattern was looked for in the parents' code that cancels its own IRPs. WINUSB 1.4-pre has none: `IoCancelIrp` appears in its sources only in a comment of `src/nt/src/usbdi.c` (SHA-256 `f3a5fb43ebaee4361449ea809d1e299f3049785162a2fda62a875fd89a738043`), whose IRPs are received, not sent, and are queued by setting the cancel routine and then reading `Irp->Cancel` under its lock (`Queue`, 697-736), with no hold left to another context. xHCI98 at `044021d0178de83f8c6b0818bc3aa1ecc10cc2f5`, `src/uas/uas_xport.c` (`ee52caf6021e3d2ab4063d15660075474867f9ae8a5462341c0034a602f9953b`): a cancel is marked under the lock (`uasActCancel`, 161-189) and its `IoCancelIrp` always made by the context that marked it (`uasActRun`, 371-410); no cancel is left to a sender, so the gap cannot occur there.

**Not read:** any system, any stack's answer, any URB on a bus; the executor and the deferred thread of the WDM host (the test's kernel makes no thread), the timer's runs and a stop; record 0031, section 6's readings and section 12's beside them (the threads on 98, 2000 and XP, a thread object or handle waited on at its end on 98, a stop with a `Deferred` admitted, the log given to `DbgPrint`; `SELECT_CONFIGURATION` with a subset of interfaces; the default pipe's flag on 98's stack; the bus interface's version 1 on XP and not on 98, ME or 2000); whether 98's `RESET_PIPE` clears the device's halt.

## The front end's calls

What was run for the WDM host's call for a front end (`RdcuClWhCall`, `RdcuClWhSuspend`, `RdcuClWhResume`; record 0031, section 13; questions 775 and 776), on the build host: no guest, no machine, no emulator, no device. Host-only; not read yet in a guest. Single readings.

**What changed in the test.** `tests/host/rdcuclwx.c` made no thread (above, "Not read"). It now makes the host's threads, for the new cases only, as threads of the build host (Win32 threads with MSVC 6.0, Open Watcom 2 and WDK 7.1; POSIX threads under gcc) of which one runs at a time: the turn passes only inside a wait of the test's kernel, to the next thread in order, and the test's time passes only when every thread has found nothing to do, to the earliest time one of them waits for (its due time, or a timer among its objects that is set). A thread's object is a notification event of the kernel's, signalled at `PsTerminateSystemThread`, referenced by `ObReferenceObjectByHandle` or, when the test refuses that, waited on by `ZwWaitForSingleObject` on its handle. The cases above the new ones run with no thread, as before; the whole run checks that every thread made has ended and that its object and handle were let go.

**The cases** (`TestHostCall`), with a core of the test's whose `Work` can wait a time the test sets: a call before the start, with no host and with no function; the start (two threads, `Attach` on the executor); a call with the executor idle; a call made while a `Work` waits 50 ms, run after that `Work` returns and not beside it, on the executor; two calls queued behind a `Work`, one from a thread of the test's, run in the order made; `Suspend` and `Resume` while a `Work` waits, and a table without them (nothing run); a call waiting behind a `Work` of 500 ms when the stop comes, and one asked by a thread that first runs after the detach began, both answered `RDCUCL_E_CANCELLED` and not run, the `Work`'s wait answered cancelled, `Detach` on the executor; calls after the stop; a restart with every thread's end waited for on its handle; an `Attach` that fails, then calls; the deferred thread refused, the instance detached, then calls; nothing left.

**Altered copies** of `rdcuclwh.c`, each of which must fail the run (`scripts/test-urbad.ps1`, its kernel list): `wh-call-beside` (the function run on the caller's thread), `wh-call-in-detach` (the detach's flag not looked at), `wh-call-before-attach` (the attach's not looked at), `wh-call-unanswered` (a waiting call left at the detach), `wh-call-run-at-detach` (run there instead), `wh-call-result` (the result lost), `wh-call-lifo` (the last call made taken first), `wh-suspend-direct` and `wh-resume-direct` (run on the caller's thread).

Later readings of the power calls in record 0033, section 4, are in
`uas-front-end.md`, under "The WDM bus resume requests". They include the
`wh-resume-drop-keep`, `wh-resume-stale-epoch` and
`wh-resume-drop-answer` altered copies.

**The run.** `scripts/test-urbad.ps1 -CoreDir <an rdc-usb-core checkout>` on the build host, on this branch's working files at `0c4f90d` (two runs before it, at the files of `bda622d`, gave the same counts but for the glue's: 329 checks and 12 of 12 altered copies; the first of them also failed `k-wdk71-amd64`, below), `rdcutypes.h` from an rdc-usb-core checkout at `5ebca1e` (not the commit of `scripts/core.commit`; single reading, stated), the kits found under the worktree's `tools` folder, exit 0:

| Leg | Result |
|---|---|
| `rdcuclwt.c`: `msvc6-c`, `msvc6-o2`, `msvc6-cpp`, `ow`, `wdk71-amd64` | 561 checks, 0 failures, each |
| `rdcuclwx.c`: `k-msvc6-c`, `k-msvc6-o2`, `k-ow`, `k-wdk71-amd64` | 271 checks, 0 failures, each |
| `rdcumsbw.c`: `b-msvc6-c`, `b-msvc6-o2`, `b-ow`, `b-wdk71-amd64` | 387 checks, 0 failures, each |
| `rdcumdwt.c` (record 0020, section 7.4): `w-msvc6-c`, `w-msvc6-o2`, `w-ow`, `w-wdk71-amd64` | 330 checks, 0 failures, each |
| Altered copies of `rdcuclau.c` and `rdcuclau.h` | 74 of 74 caught |
| Altered copies of the kernel part and the WDM host | 56 of 56 caught (the 47 above and the 9 of this section) |
| The Bulk-Only proof's altered copies | 8 of 8 caught |
| The MIDI glue's altered copies | 13 of 13 caught |

`rdcumsbw.c` and `rdcumdwt.c` each run `rdcuclwx.c`'s cases first (271 of their checks). A first run of the same script, before this run, failed one leg: `k-wdk71-amd64` refused a line of the test's thread start that WDK 7.1 found unreachable (C4702, at `/W4 /WX`); the test's thread routine was changed so that it may return, and the run above followed.

Earlier, not kept as readings: builds with gcc under WSL while writing (`-m32`, AddressSanitizer and UndefinedBehaviorSanitizer, POSIX threads), 271 checks, 0 failures, and the nine altered copies, each caught, by a loop of the scratch folder's.

**Not read:** two processors truly at once (the threads run one at a time, in an order the test's kernel chooses); the kernel's own scheduling and its waits; a front end's power requests on a system. A guest reading of the MIDI front end's state changes and power requests is a job of the shared guest queue (record 0020, section 7.7), not read yet in a guest.

## A stick's pull: the threads' ends on 98 and the bounded waits

What was run for record 0031, section 14 (questions 930 to 933, 936 and 937), on the build host, after a merge of `dev` into the branch: no guest, no machine, no emulator, no device. Host-only here; the guest readings are in `docs/testing/storage-probe-98-me.md`. Single readings.

**What changed in the test.** A wait with a zero time looks at its objects only, nothing run and no time passing, as the kernel's own. The test's kernel answers `IoIsWdmVersionAvailable` as XP (1.20 and below) or, in a 98 run, 1.00 alone, and in a 98 run never signals a thread's object at its end, so that a wait on it is the test's "a wait that never ends", which stops the run; `KeDelayExecutionThread` lets the other threads run and the test's time pass, and counts its calls. Its bus has a deaf mode: every IRP it is given kept, a cancel and an abort ending none, until the test ends them. The whole run's count of memory left allows the blocks the adapter keeps for the run by design (8, below).

**The cases.** `rdcuclwx.c`, `TestDeaf`: a transfer held through its cancel's drain, kept once the abort had been left (about 6.05 s of the test's time: the abort's 5 s and 1 s, then a slice), completed once `RDCUCL_E_KEPT` with no bytes, outside every lock; one abort sent, held; every pipe of the function refusing after; the pipe held (`RdcuClPipeCancel` and `RdcuClPipeReset` answering `RDCUCL_E_KEPT`); a control transfer and another pipe's reset answered `RDCUCL_E_GONE` with nothing sent; a select over the kept transfer answering `RDCUCL_E_KEPT`; the unbind; the stack's late ends completing nothing again, the abort's block freed by its own completion, 8 blocks kept (the function and its configuration, the pipe's record, its slot array, two IRPs and two URBs). A control transfer held: gone after its 1 s and the cancel's 1 s (2.0 s), no bytes, one cancel; what the stack writes after that landing in the request's block, the core's buffer unchanged; a select of the dead function gone with nothing sent; its block freed by the late completion. A bind the stack does not answer: gone after 6 s, nothing bound, the block freed late, the device object bound again after. An abort answered after 4.9 s that ends nothing, the stack deaf after it: the drain kept its transfer within 6.15 s of the test's time, the second abort waiting only what was left of the drain's 5 s and then its cancel's 1 s (the code before that change waits the second abort's whole 5 s and 1 s, about 11 s). An abort the deaf stack takes 4.9 s to return pending from `IoCallDriver`: the drain kept its transfer within 6.15 s, the time in `IoCallDriver` counted in the abort's bound (the code before that change waits a further 5 s, about 11 s in all). An abort taking 6 s in `IoCallDriver`, past the drain's whole bound: answered there, the wait (a zero time, which the test's kernel answers by looking only) finds it ended, no cancel, nothing kept; held there, the cancel at once and its 1 s, the transfer kept at about 7 s. A `RESET_PIPE` on a pipe with nothing to drain, the stack deaf: gone after the adapter's 5 s and the cancel's 1 s, its block freed by the late completion. `TestHostCall` (WDM 1.10 answered): the version asked as (1, 0x10), no pause in the whole case. `TestHostJoin98`: a start and a stop with every thread's end by its event and a pause of 10 ms (two pauses, `-100000` in 100 ns), with the object referenced and again with the handle kept (not waited on), and an `Attach` that fails (one pause); every thread ended and its object and handle let go; nothing left. `rdcumsbw.c`, `TestPull`: a READ(10) good, then the stack deaf: the next READ(10) answered `RDCUMS_S_KEPT` with no bytes after about 11.05 s (the wrapper's 5 s, then the cancel's drain), a READ(10) and a TEST UNIT READY after it answered `RDCUMS_S_NO_DEVICE` with no time passing and nothing sent, the detach and unbind with no lock or DPC left, the late ends completing nothing.

**Altered copies** added (`scripts/test-urbad.ps1`, its kernel list): `aw-request-unbounded`, `aw-cancel-unbounded`, `aw-left-not-dead`, `aw-left-not-left`, `aw-done-frees-not`, `aw-data-not-bounced`, `aw-data-not-back`, `aw-dead-sends`, `aw-dead-admits`, `aw-drain-unbounded`, `aw-kept-status`, `aw-kept-slots-freed`, `aw-kept-function-freed`, `aw-held-answer`, `wh-join-object-98`, `wh-join-version`, `wh-def-exited-lost`, `wh-join-no-pause`, `aw-drain-abort-full` (a drain's abort given the adapter's whole 5 s), `aw-request-call-not-counted` (a request's bound started after `IoCallDriver` returns); `aw-drain-unbounded` written again for the drain's changed text. Four existing copies were written again for the changed text (`select-no-drain`, `control-timeout-cancel`, `cycle-as-reset`, `unbind-leaves-pipes`). A first run had four of the new copies fail to build at `/W4 /WX` (a function or variable left unused, a constant condition), counted as not caught; they were written so that they build, and the run below followed.

**The run.** `scripts/test-urbad.ps1` on the build host, the kits under the worktree's `tools` folder, `rdcutypes.h` from the rdc-usb-core checkout beside the worktrees, exit 0:

| Leg | Result |
|---|---|
| `rdcuclwt.c`: `msvc6-c`, `msvc6-o2`, `msvc6-cpp`, `ow`, `wdk71-amd64` | 561 checks, 0 failures, each |
| `rdcuclwx.c`: `k-msvc6-c`, `k-msvc6-o2`, `k-ow`, `k-wdk71-amd64` | 319 checks, 0 failures, each |
| `rdcumsbw.c`: `b-msvc6-c`, `b-msvc6-o2`, `b-ow`, `b-wdk71-amd64` | 444 checks, 0 failures, each |
| `rdcumdwt.c`: `w-msvc6-c`, `w-msvc6-o2`, `w-ow`, `w-wdk71-amd64` | 378 checks, 0 failures, each |
| Altered copies of `rdcuclau.c` and `rdcuclau.h` | 74 of 74 caught |
| Altered copies of the kernel part and the WDM host | 76 of 76 caught |
| The Bulk-Only proof's altered copies | 8 of 8 caught |
| The MIDI glue's altered copies | 13 of 13 caught |

`rdcumsbw.c` and `rdcumdwt.c` each run `rdcuclwx.c`'s cases first (319 of their checks). Earlier, not kept as readings: gcc under WSL while writing (`-m32`, AddressSanitizer and UndefinedBehaviorSanitizer, POSIX threads), the same counts, and every altered copy of the kernel list, each caught, by a loop of the scratch folder's.

**Not read:** a stack that ends a kept transfer after the image is unloaded (record 0031, section 14, item 4; question 933, open at this run and since decided, next section); a thread held after its event for longer than the pause (question 930, the same); an `IoCallDriver` or `IoCancelIrp` that does not return, which no bound here covers; 98's thread objects themselves (the test's kernel stands for them as reading 13 has them); what the stacks of 98 SE and ME do after a pull.

## The image's hold (questions 930, 933 and 977)

What was run for record 0031, section 14, item 4 (questions 930 and 933, decided by the maintainers: "hold images"; question 977, the image held for the session from the first request of its first bind), on the build host: no guest, no machine, no emulator, no device. Host-only; what a guest could show is in the record's "How it is checked". Single readings.

**What changed in the test.** The test's kernel has `IoCreateDevice` and `IoDeleteDevice`: each stops the run when called with a lock held, inside a completion routine or inside a DPC; a second device while one stands is refused as a name taken; a count of refusals can be set; the device's driver object, name, type, extension and the bus's descriptor count at its making are kept for the checks. Its `wdm.h` defines `RDCUCL_AW_TEST_HOOKS`, which builds the adapter's test hook `RdcuClAwTestUnhold` (the device deleted) into the test alone, so that one run reads the device's making more than once; no image is built with it.

**The cases.** `rdcuclwx.c`, `TestNoImage` (run first): a bind with no driver object given refused `RDCUCL_E_PARAM`, nothing sent and no device made; a NULL driver object changing nothing. `TestHold` (after `TestDeaf`): the device made once in the run, by its first bind, and standing since; then, the hook having deleted it: a bind making it before its first request (descriptor count 0), on the driver object given, named `\Device\RdcuClHold` and the driver object's address, `FILE_DEVICE_UNKNOWN`, no extension; a second function on the second device object sharing it; both unbinds and a later bind and unbind deleting nothing and making nothing; a bind whose second descriptor stalls making it before its first request and leaving it standing; a device that cannot be made, the bind answering `RDCUCL_E_NOMEM`, nothing sent or left, the next bind making it; a kept slot, its abort left and a control transfer of the dead function, the unbind, then the stack's late completions running with the device standing, nothing completed again. After `TestHostCall` (WDM 1.10 answered): the device standing. `TestHostJoin98` (1.00 answered): the hook having deleted it, a start whose device cannot be made refused `RDCUCL_E_NOMEM`, no Attach, nothing sent, no device, no thread; then the device made before the bind's first request and standing after the stop, after the host's deletion and after a later bind and unbind. Each front end's host test: its `DriverEntry` gives the adapter its own driver object (`rdcumswt.c`, `rdcusrwt.c`, `rdcuhmwt.c`, `rdcuaswt.c`).

**Altered copies** added: `scripts/test-urbad.ps1`, its kernel list: `aw-hold-not-taken`, `aw-hold-failure-ignored`, `aw-hold-without-image`, `aw-hold-not-made-binds`, `aw-hold-made-again`, `aw-hold-one-name`; `image-not-given` in `test-mswd.ps1`, `test-hidmini.ps1` and `test-srnt.ps1`, `fd-image-not-given` in `test-uasfe.ps1`. Two earlier forms of the hold, each with its own copies, were run and reviewed before this one (a hold let go at the unbind and in a completion routine; then a session's hold from a request left or a slot kept), and replaced as question 977 records; a first run of this form had `aw-hold-not-taken` fail to build at `/W4 /WX` (a function left unused), counted as not caught; it was written so that it builds, and the run below followed. `test-hidmini.ps1` and `test-uasfe.ps1` now find the WDK 7.1 under `tools\WinDDK71` when `RDCU_WDK71` is not set, as `test-mswd.ps1` does; their first runs here had that leg not run.

**The runs**, the kits under the worktree's `tools` folder, `rdcutypes.h` from the rdc-usb-core checkout beside the worktrees, each exit 0:

| Script | Result |
|---|---|
| `test-urbad.ps1` | `rdcuclwt.c` 561 checks, `rdcuclwx.c` 340, `rdcumsbw.c` 465, `rdcumdwt.c` 399, 0 failures each, with MSVC 6.0 (each of its forms), Open Watcom 2 and WDK 7.1 amd64; altered copies 74 of 74, the kernel list's 82 of 82, the Bulk-Only proof's 8 of 8, the MIDI glue's 13 of 13 caught |
| `test-mswd.ps1` | `rdcumswt.c` 1098 checks (MSVC 6.0, Open Watcom 2) and 1019 (WDK 7.1 amd64), 0 failures; 68 of 68 altered copies caught |
| `test-srnt.ps1` | `rdcusrtn.c` 132, `rdcusrvt.c` 2036, `rdcusrwt.c` 2272 checks, 0 failures, MSVC 6.0 and Open Watcom 2 (the script has no WDK 7.1 leg); 73 of 73 altered copies caught |
| `test-hidmini.ps1` | `rdcuhmwt.c` 192, `rdcuhdtm.c` 276 checks, 0 failures, MSVC 6.0, Open Watcom 2 and WDK 7.1 amd64; 36 of 36 altered copies caught |
| `test-uasfe.ps1` | `rdcuastf.c` 70, `rdcuaswt.c` 866 checks, 0 failures, MSVC 6.0, Open Watcom 2 and WDK 7.1 amd64; 58 of 58 altered copies caught |

The four front-end suites ran at the first form of the hold; what changed after it is in `src/adapt`, which those suites do not link (each stands its own WDM host and adapter in), and in the tests above. The images built at this form, each held to its own lists and to both Windows 98 lists (an amd64 image to its own list alone), each run printing "OK: import check": `build-urbad.ps1` (`rdcuclwk.sys`, x86 and amd64; its altered numbers failing at their checks), `build-msfe.ps1` with rdc-winwdm's checkout given (`rdcumsc.sys`, x86 and amd64, and `rdcumsio.pdr`; "WINWDM.386 supplies the 49 imports of rdcumsc.imports"), `build-srfe.ps1` (`rdcuser.sys`), `build-uasfe.ps1` (`rdcuas.sys`), `build-midi.ps1` (`rdcumidi.sys`), `build-hidmini.ps1` (`rdcuhdu.sys`, x86). Earlier, not kept as readings: gcc under WSL (`-m32`, POSIX threads; once with AddressSanitizer and UndefinedBehaviorSanitizer, the leak check off since the adapter keeps blocks by design, at the first form), `rdcuclwx.c` 340 checks, 0 failures at this form.

**Not read:** the hold on any system: whether a named device object with `DO_DEVICE_INITIALIZING` left set keeps an image loaded under NTKERN on 98 and ME and under the PnP manager of 2000 and later (inferred: record 0013, question 183, read that a named device kept the serial image on 98 first edition, 98 SE and ME, with that flag cleared); that no request reaches it; two processors at once.

## High Speed companion removal (record 0052, section 7)

The pure-part cases remove two companions and preserve the order and bytes
of the other descriptors. The compacted length crosses below 256 bytes, so
both bytes of `wTotalLength` must change. A short header, a descriptor with
`bLength` below 2 and a descriptor that runs past the supplied length fail
without changing the configuration. The two altered copies accept an invalid
descriptor length or retain the old high byte of `wTotalLength`.

| Script | Result |
|---|---|
| `scripts/test-urbad.ps1` | MSVC 6.0 (C, optimized C and C++ as applicable), Open Watcom 2 and WDK 7.1 amd64: `rdcuclwt` 792, `rdcuclwx` 576, `rdcumsbw` 709 and `rdcumdwt` 675 checks on each applicable leg, all 0 failures. Altered copies caught: 99 of 99 pure, including both new copies, 124 of 124 kernel, 12 of 12 Bulk-Only proof and 16 of 16 MIDI glue. Exit 0. |

## Borrowed executor (issue 0103)

The build-host tests use the fake WDM kernel. No guest was used
for these readings.

| Rule | Reading in `rdcuclwx` | Altered copy in `test-urbad.ps1` |
|---|---|---|
| T1 | Work and an upward call own the turn through their entry. The executor's idle wait starts with TurnFree signalled. Work stays serialized through transfer completion and handback. | `work-releases-turn-early` |
| T2 | The watchdog ages pending work. A scheduler checkpoint returns the idle executor just before relief tries to admit Work. The executor takes that Work. The Windows 95 and NT cases keep a single executor. | `watchdog-ages-idle`, `relief-admits-after-handback`, `relief-starts-on-95` |
| T3 | The fake kernel reenters a call from a bounded wait on each turn owner. The call answers busy without entering its callback. A wake on the owner brings forward the next Work. A nested disk request while Work owns the turn waits to the modelled timeout. | `turn-owner-queues-call` |
| T4 | The fake kernel reenters a call on the idle executor. Relief serves it and the caller gets its answer before the watchdog would take over. | `relief-no-nested-call` |
| T5 | The fake dispatcher checks the runner's waits for a bound and checks for a held lock at every wait. Deferred yields only through the test scheduler checkpoint. | `turn-makes-unbounded-wait` |
| T6 | Stop publishes Cancel with admission closed, rejects queued calls and cancels both a ready transfer wait and a transfer result which the dispatcher selected just before Stop. Detach runs once, on the executor, after the last turn and both thread ends. | `stop-cancel-after-call-answers`, `stop-wait-returns-selected-transfer`, `stop-wait-consumes-synchronization-event`, `relief-stop-answers-queued-call-ok`, `detach-skips-deferred-end` |

The Deferred checkpoint preempts an admitted Deferred while relief
owns a turn. Stop cancels that turn, and the scheduler resumes
Deferred when the executor reaches its end fence. The altered
copy that moves the join after Detach fails the exit-order check.

The `test-urbad.ps1` source check catches an altered `WhTakeTurn`
annotation that claims PASSIVE_LEVEL while HostLock is held.
The audio glue suite checks that a failed halt post marks the running
stream ended and that the next RUN stops it before starting a second
format. It also checks that a busy restart preserves the old stream and
that RUN with a second format keeps the old callback state while a posted
stop still waits for its turn.

Earlier borrowed-executor runs also covered the class contract, XP and
NT storage, and the Realtek reader.

## Early dispatcher returns (issue 0103)

The fake kernel returns early from the idle executor's bounded wait or
from the caller's wait inside `RdcuClWhCall` as the host switches to stall
waits and the model stops delivering timer signals. The retry stalls
for 1 ms and Stop joins every thread. Restoring a timer-backed retry
in either path hits the check for a delay that cannot finish. A separate
zero-bound poll receives an unnamed status and answers `STATUS_TIMEOUT`.

The finite wait retains its bound after an unnamed result, and the
deferred thread still delivers a later timer request. The front-end
suites read the audio Idle fence, the printer port assignment gate,
printer and serial NoHolds, and the video JobReady and Exited waits.
They also read the lower start waits of storage and HID and the end
wait of the UAS worker.

### Build-host runs for both issue 0103 sections

Every unaltered leg below reported zero failures. Each named altered copy
exited 1 at its expected check.

| Suite | Toolchains | Checks | Altered copies caught | Early-wait altered copies | Exit |
|---|---|---|---|---|---|
| `scripts/test-urbad.ps1 -AlterJobs 10` | MSVC 6.0, Open Watcom 2, WDK 7.1 amd64 | `rdcuclwt` 798, `rdcuclwx` 2168 (plain), 1664 (inline-off), 2380 (iso-trace), 2177 (heartbeat), 6123 (x86 ticks), 11359 (MSVC and Watcom perf), 10855 (perf-inline-off), 11363 (perf-loge9), 6121 (amd64 ticks), `rdcumsbw` 1355, `rdcumdwt` 1399 | 102 of 102 pure, 276 of 276 kernel, 15 of 15 Bulk-Only proof, 27 of 27 MIDI glue | `aw-idle-retry-timer`, `wh-call-retry-timer`, `aw-zero-returns-unnamed-result`, `aw-stall-accepts-unnamed-result` | 0 |
| `scripts/test-aufw.ps1` | MSVC 6.0, Open Watcom 2, WDK 7.1 amd64 | `rdcuaufw` 1388, `rdcuaups` 21 | 30 of 30 | `early-idle-wait` | 0 |
| `scripts/test-printer.ps1` | MSVC 6.0, Open Watcom 2 | `rdcuprtp` 95, `rdcuprte` 1046, `rdcuprwt` 11903 | 53 of 53 engine per compiler, 40 of 40 front end per compiler | `early-assign-wait`, `early-noholds-wait` | 0 |
| `scripts/test-srnt.ps1` | MSVC 6.0, Open Watcom 2 | `rdcusrtn` 132, `rdcusrvt` 2167, `rdcusrwt` 2303 | 82 of 82 | `early-noholds-wait` | 0 |
| `scripts/test-serial.ps1` | MSVC 6.0, Open Watcom 2, WDK 7.1 amd64 | `rdcusrtv` 200597, `rdcusrth` 88 (msvc6/ow), 89 (wdk64), `rdcusrtn` 32 (msvc6/ow), 33 (wdk64), `rdcusrto` 35 (msvc6/ow), 36 (wdk64), `rdcusrte` 1664 | 98 of 98 per compiler | - | 0 |
| `scripts/test-videosm.ps1` | MSVC 6.0, Open Watcom 2 | `rdcuvdtw` 585, 2000 DDK compile and 59 externals checked | 61 of 61 per compiler | `early-job-wait`, `early-exit-wait` | 0 |
| `scripts/test-uasfe.ps1 -AlterJobs 6` | MSVC 6.0, Open Watcom 2, WDK 7.1 amd64 | `rdcuomct` 379, `rdcuastw` 422, `rdcuastf` 112, `rdcuaswt` 19290 (msvc6-c/msvc6-o2/ow), 19283 (msvc6-inline-off), 16976 (wdk71-amd64), `rdcuastb` 81 | 326 of 326 | - | 0 |
| `scripts/test-msfe.ps1` including `test-mswd.ps1` | MSVC 6.0, Open Watcom 2, WDK 7.1 amd64 | `rdcumsft` 68, `rdcumswt` 4190 (msvc6-c), 9979 (msvc6-o2/msvc6-boot-c/ow), 1250 (wdk71-amd64), IOS Direct modes 0, 1 and 2 and the IOS route checks | 30 of 30 pure front end, 113 of 113 WDM, 23 of 23 IOS-side, 6 of 6 IOS routes | - | 0 |
| `scripts/test-hidmini.ps1` | MSVC 6.0, Open Watcom 2, WDK 7.1 amd64 | `rdcuhmwt` 193, `rdcuhdtm` 276, `rdcuhdth` 97 | 38 of 38 | - | 0 |

The serial core's existing run-beside-run altered copies that did not
terminate were stopped after at least 60 seconds. The unaltered legs
finished under their own control.

The 13 arrival checks exited 0. The snapshot check verified 76 historical
evidence rows, and the UAS check placed all 192 functions in the engine map.
The provenance and text checks also exited 0.

## Pipe reset overlapping device reset

A fake bus held a pipe reset while the device entered ResetBegin.
The entry let the older reset finish, then tried to submit on the old
pipe. Before the fix the submit was accepted. After the fix the submit
returned RDCUCL_E_REFUSED and both resets completed successfully.
The adapter host suite passed in all fast configurations.
