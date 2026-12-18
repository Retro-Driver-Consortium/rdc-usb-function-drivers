# Dispatcher waits that take any return as an end

**Open.** Found by reading the source for Windows 98 and ME. No
occurrence has been observed on a machine or in an emulator.

Record 0031, section 18, describes an untimed dispatcher wait returning
before any object is satisfied. The game pad driver issues its own
waits. The following calls proceed as though the wait succeeded.

| File | Function | What proceeds after the wait |
|---|---|---|
| `src/manufacturer/gamepad/rdcupad/rdcupdmd.c` | `ForwardSync` | Reads the lower driver's IRP status and returns from the frame that holds the completion event. |
| `src/manufacturer/gamepad/rdcupad/rdcupdub.c` | `SyncUrb` | Reads the IRP result and frees the IRP after cancellation. |
| `src/manufacturer/gamepad/rdcupad/rdcupdub.c` | `XpUsbStop` | Proceeds with pipe and device teardown after waiting for I/O to drain. |
| `src/manufacturer/gamepad/rdcupad/rdcupdub.c` | `XpUsbPowerDown` | Forwards the power IRP after waiting for outstanding transfers to drain. |

The CDC-ECM miniport also has a direct untimed wait in `TnWaitLate`
(`src/class/net/rdcutnet/rdcutnet.c`). It rechecks `TnLate` under `TnSyncLock` after every return. Unload can proceed only once that count
reaches zero, so an early return alone does not bypass the drain.

The Windows 98 SE `uac1` test driver uses the shared test audio code below.
The untimed calls in these functions proceed as though the wait succeeded
unless the row describes a recheck.

| File | Function | What proceeds or is rechecked |
|---|---|---|
| `src/test/audio/common/uacusb.c` | `CallAndDrain` | After cancelling a timed-out request, reads the IRP status and frees the IRP. |
| Same | `LockDev` | With the gate inactive, reports that the device mutex was acquired. With the gate active, checks failure and retries timed waits until one succeeds. |
| Same | `ReleasePath`, `UacUsbCreate`, `UacUsbDestroy` | Their mutex paths update the device's claims or stream count. |
| Same | `StopLocked` | Takes the worker's `Exited` event as its end. On NT it also joins the thread. |
| Same | `UacUsbStart` | Reads the thread-creation job's status and then waits for `Ready`. It checks gate failure after `Ready` and checks acquisition in the gate-active timed operation-mutex loop. |
| Same | `UacUsbStop` | Stops the stream after the operation-mutex wait. |
| `src/test/audio/common/uacwdm.cpp` | `Wave::TakeOperation` | With the gate inactive, reports that the mutex was acquired. The gate-active path tests the timed wait for success and rechecks gate failure. |
| Same | `Wave::Halt`, `Wave::Close`, `Wave::UnitTaken`, `Wave::AddPeer`, `Wave::Shutdown`, `Wave::PowerChangeState`, `Wave::PowerLocal` | Use the operation mutex to drain, inspect or change Wave state. |
| Same | `Descriptor` | Uses the lower driver's completion status and descriptor buffer. |
| Same | `NotifierMain` | Rechecks exit, failure and completion state on every pass after a wake. |
| Same | `StartNotifier`, `StopNotifier` | Take `NotifierReady` or `NotifierExited` as the worker's readiness or exit. Stop then waits for the thread object. |

These waits with a time-out take every status except the time-out as the
completion of their request: both in `UasWdmPolicy`
(`src/basic/uas/rdcuasbw.c`), both in `FdTeleSend`
(`src/basic/uas/rdcuasfd.c`), the first in `SyncUrb` and the one in
`XpUsbStop` (`src/manufacturer/gamepad/rdcupad/rdcupdub.c`), and the
first in `CallAndDrain` (`src/test/audio/common/uacusb.c`). Early
returns are described for untimed waits alone, so these are named for
completeness: such a return there would go on while the request is still
below.

Release 0.1.8.0 has the same unchecked untimed waits in the WDM host, the
URB adapter and their front ends as well. Record 0031, section 18, gives
the change there.
