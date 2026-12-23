# 0114 - The HID reset's bounded wait, and the contract's ownership clauses

**State.** Proposed under the blanket agreement, review pending. Roadmap tasks 1.6 and 1.7, which the maintainers agreed as record 0112 proposed them (record 0112, sections 5.1, 5.3 and 7, I1 and I4). This record is the design each task asks for before its behaviour or the contract changes (`AGENTS.md`, "How work is done"), and records what was made.

## 1. What changes and what stays

- **Task 1.6 (I1).** `HidClResetBegin` in `src/basic/hid/rdcuhdco.c` waits for the instance's `PipeUsers` to reach 0 with no bound. On a host with no thread a holder can be suspended beneath the reset on the same stack, and the wait never ends (record 0112, section 3.4). The wait gets a bound, and every holder and every arm path is made safe against the reset it crossed.
- **Task 1.7 (I4).** The contract's transfer ownership paragraph and drain rule (`src/include/rdcuclle.h`) state two rules record 0112 already relies on: ownership of each submission returns to the core at the entry of its Complete, and what an adapter that copies every transfer keeps on RDCUCL_E_KEPT.
- **What stays.** The HID core's ordinary reset, with no holder or with a holder that settles while the wait runs, behaves as before: the same requests, the same close, the same arm at the end. The storage core, the CD command set, the transfer helper and every adapter of `src/adapt` are unchanged. `RDCUCL_CONTRACT_DRAFT` stays 1, so the contract text changes without a change of its version (`rdcuclle.h`, header). The kept exception of the drain rule and `RdcuClXferCancel`'s own reuse rule stay as written.

## 2. The HID reset (task 1.6)

### 2.1 The holders

`PipeUsers` counts a call on the interrupt pipe made outside the lock:

- `HidClWork` around `RdcuClPipeReset`, after a stall. The call may wait.
- `HidArm2` around `RdcuClXferSubmit`, whoever called it: Work, Attach, a successful ResetEnd, or the completion `HidDone` re-arming the pipe, which may itself run inside a lower-edge wait of any work entry. The call never waits.

Each holder takes the pipe and the reset count `ResetGen` in the same hold of the lock that raises `PipeUsers`. That hold also sees no pause, and a reset's begin moves the count under the lock.

### 2.2 The bounded wait

`HidClResetBegin` waits in turns of `HID_RESET_TURN_MS` (1 ms) of requested sleep, up to `HID_RESET_WAIT_MS` (2000 ms). That is the figure of the storage core's `MSC_RESET_WAIT_MS`.

- A turn counts whether its sleep answered ELAPSED or CANCELLED; a CANCELLED turn also stalls 100 microseconds, as before.
- So the wait ends after at most 2000 turns, also once the detach has begun and every sleep answers at once.
- The bound is requested sleep, not a wall-clock or V86 slice bound: a sleep promises at least its request (`rdcuclsv.h`).
- The wait ends earlier when `PipeUsers` reaches 0.

### 2.3 Stale holders

A wait that reaches its bound with `PipeUsers` still held sets `Stale` under the lock. Every holder left was taken before this reset. While `Stale` is set no new holder is taken, so `Stale` set means that every holder is stale. The rules:

1. **Nothing is armed while a stale holder is unsettled.**
   - `HidArm2` refuses (RDCUCL_OK, nothing armed; from a completion it lets go of `Active`).
   - Work returns RDCUCL_WORK_IDLE at once.
   - A minidriver's queued requests are not taken: `HidPassRun` takes the reset count when it begins and, under the lock as it takes each request, checks the pause, `Stale` and that count. So a reset that begins while one request runs stops the loop, whether that reset is still running or has ended by then, and the rest wait for the next Work, which the reset's end asks for.
   - ResetEnd's own arm is therefore refused. That refused arm is the arm the restored instance owes, and `Stale` is the record of it. ResetEnd still wakes Work.
2. **Each holder settles through `HidUserDone`.** Under the lock, it lowers `PipeUsers`, clears `Stale` when `PipeUsers` reaches 0, and reports whether `ResetGen` moved since the holder took the pipe.
3. **A Work holder whose pipe reset crossed a reset** discards that call's result. Its `RDCUCL_E_KEPT` is not stored: the reset's own close reports a keep it finds (`HidCloseIn`), as the adapter guarantee below requires. It sends no LED request, arms nothing, wakes Work and returns. The next Work runs on the restored instance.
4. **A `HidArm2` holder whose submit crossed a reset** clears the `Active` it set itself, wakes Work and returns RDCUCL_OK.
   - No restored arm can have set `Active` meanwhile (rule 1).
   - A transfer the submit placed on the old pipe before the reset was drained by the reset's close, and its completion saw the pause.
   - Without the clear, the `Active` the stale holder left would make every later arm answer RDCUCL_OK with nothing armed.
5. **A later reset while `Stale` is set does not wait again.** The stale holders hold only a pipe that an earlier reset closed, never the one this reset closes.
6. **The owed arm.** When the last stale holder settles it wakes Work. Work, with the pause lifted, arms the restored pipe once. If the reset failed, the instance stays paused, as before.

A holder that settles while the wait still runs also sees the moved count. Rules 3 and 4 apply to it, and they are harmless there because the instance is paused. It is not stale, and the reset's end arms as before.

### 2.4 Hosts with a thread

- **On the WDM host the bound changes nothing.** The WDM host (`src/adapt/rdcuclwh.c`) binds one class instance to one function. It registers that instance's reset entries with the adapter only after Attach (`RdcuClAwSetReset`, `rdcuclwh.c:1770`). The adapter runs those entries only inside `RdcuClDevReset` of that same function (`rdcuclaw.c`, `AwEntry` and `RdcuClDevReset`). The host makes no reset of its own, and the HID core calls no `RdcuClDevReset` (`src/basic/hid`, `src/basic/standin`). So on WDM no reset of the HID instance's function is ever begun, the reset entries are never entered, and neither the old wait nor the new bound is reached.
- **Elsewhere.** A host with a thread whose adapter does run a reset beside a work entry (a peer bound on the same function) can see a holder outlast the bound only where the lower edge's own call lasts longer than 2000 ms. On the WDM adapter that would be `RdcuClPipeReset`: a drain, then RESET_PIPE with the adapter's bound of 5000 ms (`AW_REQ_MS`), with no fence against a close and restore once it has passed the gate. Such a host needs the same guarantee as the host with no thread (section 2.5) before it binds HID beside a peer that resets. The HID core's side is the same on both: the late result is a crossed holder (rule 3).
- **The submit** never waits on any host here, so it settles well inside the bound.
- **Detach** is never entered while the instance's Work runs (`rdcuclen.h`, one work entry at a time), so a Work holder past the bound has settled before Detach.

### 2.5 What the lower edge must give

These are record 0112, I1 (2). The HID core relies on them; rdc-usb-dos owes them for its first link, or shows the states unreachable (I1 (1)).

- A call parked on a pipe has no effect on the new pipe after a nested `RdcuClPipeClose` of that pipe:
  - the stale handle answers RDCUCL_E_PARAM;
  - a submit on it is refused and never accepted onto the new pipe;
  - a clear-halt already under way is fenced or settled before the endpoint is restored;
  - no clear-halt and no completion reaches the restored endpoint;
  - no completion runs twice.
- A close that finds a kept transfer reports RDCUCL_E_KEPT, even if the parked call saw the keep first.

The test's fake lower edge gives exactly these. One altered copy (section 4) is caught only by a fake that breaks them: a late RDCUCL_OK with nothing queued. That case shows that the clear of rule 4 does not rest on the guarantee.

## 3. The contract clauses (task 1.7)

Written into `src/include/rdcuclle.h`:

- **Ownership at the entry of Complete** (the transfer description's ownership paragraph). From an accepted submit until its Complete is entered, the transfer, its `Lower[]` and its buffer are the layer below's; from that entry they are the core's again. So the layer below:
  - finishes all its bookkeeping of the submission before the call: its slot, the copy into the core's buffer for an IN transfer, its count of the pipe's transfers, and every reference to the descriptor or `Lower[]`;
  - touches nothing of the descriptor after Complete returns, when the descriptor may already hold a new accepted submission;
  - accepts a new submit of the same descriptor from inside Complete.

  This closes the gap that "once Complete has returned" left during Complete. The HID core's re-arm from `HidDone` falls into that gap (record 0112, section 5.1). The kept exception and `RdcuClXferCancel`'s reuse rule stand beside it.
- **An adapter that copies** (the drain rule, after the kept transfers). Such a layer moves every transfer's data through storage of its own and never lets its controller reach the core's buffer, and it says so in the design record of its binding. On RDCUCL_E_KEPT it:
  - keeps only its own storage, its copy and its transfer slot;
  - returns the core's descriptor, `Lower[]`, `Context`, buffer and the memory they are part of at the entry of the kept transfer's Complete;
  - never reads, writes or copies into them again, the late end of the kept request included.

  The pipe stays kept, and the drains still answer RDCUCL_E_KEPT. A core cannot tell such a layer from another, so it still keeps its instance memory. What the clause allows is the reuse, after a keep, of buffers outside that memory: the slot layer's `SlBuf`, the CD core's `small`, a request's data (record 0112, section 5.3 (i)).

The clause names what the layer below must finish before Complete: the transfer's slot, its data, its place in the count `RDCUCL_PIPE_CAPS.Transfers` limits, and every reference to it. The layer's own record that a callback is running, which a drain waits on, is not the transfer's and may end after the callback returns. On a host with no thread a drain cannot wait for a callback suspended beneath it on its own stack: a reset begun from inside a completion's re-arm, where the adapter's submit parks. The clause says the drain does not wait for that callback, whose transfer was the core's from the callback's entry; the callback returns after the drain, as a crossed holder (rule 4). Since that callback still uses the instance, the host enters no Detach of it, and the binding keeps the host valid, until the callback has returned; a detach due meanwhile waits, as one due during a reset does (`rdcuclen.h`). The WDM adapter meets the clause as written: before Complete it frees the slot, clears the slot's reference and retires the transfer from the admission count (`RdcuClAuRetire`); after it, it lowers only `Pending`, the drain's count of callbacks still running (`rdcuclaw.c`, `AwFinish` and the drain's kept path). The general kept paragraph is qualified by the copying clause. `RdcuClXferCancel`'s own reuse rule, stricter than the general one, now says so. The second clause binds only a layer that says so, and none of `src/adapt` does. rdc-usb-dos, which builds the cores, takes the header with its next pin of this repository. Its first link already works to these two rules by record 0112.

## 4. Tests

`tests/host/rdcuhdts.c` tests `RdcuHidClass`, a boot keyboard, and `RdcuHidPassClass` once. It runs on a fake lower edge and a fake host with no thread, both its own. The fake's `RdcuClPipeReset` and `RdcuClXferSubmit` run the instance's three reset entries before they return, so the holder is parked beneath the reset. Every open gives a new handle. The fake's sleep has a harness limit of its own (1,000,000 sleeps), so a wait with no bound fails the test instead of holding it.

The cases, as task 1.6 names them:

- **(a)** Work parked in the pipe reset. The fake's pipe reset drains, parks while the reset runs, and on resume finds its handle closed and sends no clear-halt.
  - The pipe safely restored, with the late result RDCUCL_E_PARAM or RDCUCL_E_KEPT. Nothing is armed before the holder settles. There is no LED request and no clear-halt on either pipe. The holder's settling asks a wake, and the woken Work arms the new pipe once.
  - A late RDCUCL_E_KEPT that the reset's close also reports: `Kept` is set by the close; the reset's close reports the keep, so, as `RdcuClDevReset` does, ResetRestore is not entered and ResetEnd is given RDCUCL_E_KEPT; End closes and arms nothing.
  - A genuine keep with Work parked in the pipe reset cannot be reached under the contract. The pipe reset follows a stall completion, which ended the one transfer HID keeps in flight (`Transfers` 1). A pipe that already holds a keep answers RDCUCL_E_KEPT before Work could park there. So the genuine keep is tested with Work parked in its LED request while the reset's close keeps the armed transfer: the reset's close reports the keep, so, as `RdcuClDevReset` does, ResetRestore is not entered and ResetEnd is given RDCUCL_E_KEPT; End closes and arms nothing, nothing is submitted again, the buffer is untouched after Detach, and the instance's memory is left.
- **(b)** The completion's re-arm parked in the submit, refused RDCUCL_E_PARAM or RDCUCL_E_REFUSED; Work's own arm parked; a minidriver's pump parked and refused.
  - The reset's close finds the old pipe's callback suspended beneath it and does not wait for it (`rdcuclle.h`, the ownership paragraph).
  - An accepted submit that parks is excluded, because the guarantee of section 2.5 rules it out. A late RDCUCL_OK with nothing queued is a fault injection outside the contract, kept to show that the clear of rule 4 does not rest on the guarantee.
  - Each case checks the pipe `h->Xfer` names, that nothing is armed before the holder settles, and one arm after it.
- **(c)** The bound with the holder held: 2000 turns and 2000 ms requested. Where the detach begins during the wait and later sleeps answer CANCELLED, a stall of 100 microseconds is counted for each cancelled turn only.
- **(d)** Ordinary resets:
  - with no holder: no sleep, and the end arms the restored pipe;
  - a holder resuming beside the wait at turn 5 (a second fiber): 5 turns, not stale, and the end arms;
  - a second reset while stale: no sleep;
  - a minidriver's second queued request is not sent in the same pass after a reset that began inside the first, whether that reset is still running or has ended; the next Work sends it.
- Throughout: no call out with the lock held, and every allocation given back where nothing was kept.

The test runs in `scripts/test-hid.ps1` with all four compilers and in `scripts/test-hidmini.ps1`, which adds its optimized and amd64 legs and its altered copies. The altered copies of `rdcuhdco.c` the test fails:

- the unbounded wait;
- a turn not counted on CANCELLED (these two end at the harness limit, not at the script's timeout);
- the stale submit leaving `Active` set;
- the stale pipe reset's keep stored;
- the stale Work going on to its LED request;
- `Stale` not gating the arm;
- a second reset waiting while stale;
- `Stale` never cleared;
- a minidriver's queue taken past a reset, running or ended.

Readings: `docs/testing/hid-reset-no-thread.md`.

## 5. Definition of done

1. The code of section 2 and the clauses of section 3 are made, with the test of section 4 passing on every leg and every altered copy caught.
2. An independent review finds nothing to change. The record is then agreed under the blanket decision, and tasks 1.6 and 1.7 are ticked when merged.
3. Not done here: rdc-usb-dos's side of I1, the guarantee of section 2.5 or the proof that the states cannot be reached, and its pin move.
