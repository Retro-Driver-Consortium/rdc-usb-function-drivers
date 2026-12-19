# The serial core's engine, on the build host

Readings of design record 0013, section 16: the port engine and the class table (`src/class/serial/rdcusrpt.c`, `rdcusrcl.c`), on fake serial devices, the fake lower edge and the fake host; the pure part's S2 and S4; the correspondence map. No device, no guest and no driver: every reading is the build host's and single; the tests are deterministic, one thread, virtual time.

## What was run

- **This repository:** branch `wt/usbcom2`, the commit that adds this record.
- **rdc-usb-core:** `src/include/rdcutypes.h` for the engine's suite, and the arrival tools, at the pinned commit of `scripts/core.commit`.
- **Compilers:** MSVC 6.0, Open Watcom 2 (x86), WDK 7.1 (amd64), as in [serial-pure-part.md](serial-pure-part.md).
- **The test:** `rdcusrte`, by `scripts/test-serial.ps1 -Compiler msvc6,ow,wdk64`: attach on CDC-ACM with one and two functions, a data alternate, a device shared out, FTDI, PL2303 and CP210x, and its failures with nothing left; reads in flight, held and purged; one OUT, its purge and its refusal; halts reset three times and left; operations in call order, the full queue, settings held back, the 1200-baud touch; notifications with endpoints of 8, 10, 16 and 64 bytes, split, cut short, foreign and malformed; the FTDI wait for a status, the CP210x poll, the PL2303 H's resets; sleep, resume and a device reset with its failed restore; the sessions of section 5.1; detach with a port open, closing, with a kept transfer, and begun with a deferred run asked (draft 0.3); each pipe opened at the descriptor's interval; a submit prepared before a suspend or a device reset and not yet returned, waited for before the cancels and inside the reset's first step (the other processor's submit stood for by a count and its return by the stall); the port let go whole by Detach; every service in its allowed context and lock state, the fakes recording none forbidden. From the fake host's executor (record 0002, section 12), with a budget of 0 so that every wait parks: the close of a port whose run is in progress elsewhere, and Detach.

## The results

| | MSVC 6.0 | Open Watcom 2 | WDK 7.1 amd64 |
|---|---|---|---|
| `rdcusrte` | 1,205 checks, 0 failures | 1,205, 0 | 1,205, 0 |
| `rdcusrtv`, `rdcusrth`, `rdcusrtn`, `rdcusrto` | as [serial-pure-part.md](serial-pure-part.md), 0 failures | the same | the same |
| The eight files alone, the compiler's most warnings | 0 warnings | 0 | 0 |
| Altered copies caught, the pure part's with them, as the script then stood | 60 of 60 | 60 of 60 | 60 of 60 |

Four altered copies were not caught, or not built, at a first run, and the suite changed for each: two whose fragment or fault was unseen (a run that makes what was owed after its session closed; a run begun beside another), one that offered a full session its bytes again (its count was taken too late), and one whose fragment the new walk had moved. Two others made the suite wait without end and now fail.

`serial_arrival.py check` (`--core` at the pin, `--source-repo` usb-wdm-free at `8f8ad83`): the candidate, both range maps (73 edits in the first, 5 in the test map) and the correspondence map, 161 functions, 0 failures; its self-test 0 failures. The suite's fake lower edge is still the copy `scripts/test-serial.ps1` derives (record 0013, section 16.4), its six fragments each found once in the fake of the contract's draft 0.3. Read on the merge of dev at `a6d4023`. `scripts/build.ps1` was not run on this branch: whole builds are run for a batch of branches; the text check (556 files) and the lists check passed.

## The no-thread cases

`TestNoThread` enters a work entry of the fake host's executor with a budget of 0, so that every wait of the entry parks, and writes between two calls what another processor does. It reads the close of a port whose run is in progress elsewhere: the wait parks, looks again while the run goes on and ends when the run ends between two calls; with the instance's detach begun while the close is parked, its wait ends cancelled, the stall the code takes for a cancelled wait counted, and it is not parked again. It reads Detach as the same executor's entry: the close of each of the port's three pipes parks for the time the operation takes, and the wait for a submit on its way is stalled for with the suite's stub. The fake host's call limit bounds a mistake in what the test writes between calls.

Read with gcc, 32-bit, `-std=c89 -pedantic -Wall -Wextra`, no warning: `rdcusrte` 1,318 checks, 0 failures; the same build with `-fsanitize=address,undefined`: 1,318 checks, 0 failures, nothing reported but its own warning that its support of makecontext and swapcontext is incomplete. The MSVC 6.0, Open Watcom 2 and WDK 7.1 readings in the table are of the suite before these cases and were not taken again. gcc's `-m64` was not built: `rdcutypes.h` stops an LP64 build by design, and the amd64 suite is WDK 7.1's.

`scripts/test-serial.ps1` lists 63 altered copies now: the 60 above and three added with these cases. Each of the three compiles with gcc and fails the suite: `close-waits-once`, a close that looks at the run in progress no more than once (5 checks failing); `detach-no-going-wait`, Detach not waiting for a submit on its way (1); and `detach-no-pipes`, a port's pipes left open by Detach (142). The 60 were not rebuilt for this reading.

## Not read

Two processors or threads: a run in progress elsewhere is simulated by its mark, and a submit on its way by its count, so the orders of section 5.1 are read as the code takes them under the lock, not as they race. An entry that reaches the lock after Detach has let its port go (the let-go mark read again under the lock) and the order of what Detach writes as it lets a port go: the suite has one thread, so neither is read, and no altered copy of either is caught. The adapter over rdc-usb-core under this core, and the URB adapter (not written). Any simulator with a driver, guest, device or driver binary.

## Session and bridge corrections

The fake lower edge held a CDC OUT across close. It saw no close control
request before successful OUT completion. A held OUT was cancelled at
167 ms for five bytes at 300 baud in 8N1, and the longer case reached the
one-second cap. The vectors also read a line-coding rejection, a raw coding
update, break restored after resume, and CDC halt clearing before bulk IN.

The CP210x test passed all communication error bits through the state
callback with modem state. The pure vectors read the short-control fallback
writes for CP210x and PL2303, the FTDI four-millisecond latency request,
and flow characters behind a full receive queue. The restricted CH34x test
read the NUL on bulk OUT and the later divisor restore. It also exercised
cancellation and restore when the NUL transfer did not complete.

Before correction, the full-queue vectors failed twice and the engine
failed six close and CP210x checks. The restricted-break vector failed four
checks before the pulse was implemented. The final fast runs passed on two
x86 builds and one amd64 build, each with 200,710 pure checks and 2,231
engine checks and zero build warnings. These were build-host readings.

## SIO output and reset cases

The fake lower edge received SIO writes of 4, 63, 64 and 200 payload
bytes in transfers of 5, 64, 66 and 204 bytes. For 200 payload bytes
the packet sizes were 64, 64, 64 and 12. The upper side received
payload counts on full completions and on short completions ending
after the header or inside the payload. The baseline before the fix
failed the framing and completion checks. The pure baseline failed
the CP2110 exclusion and six FTDI HP factory id checks.

The fast serial run passed with 200,730 pure checks and 2,709 engine
checks on each of the three host builds, with zero build warnings.
Ten altered copies failed their host vectors. They cover the reset
generation check, an eight-transfer IN halt, notification fragments
and reset limits, stale modem state, ring preservation, the PL2303TB
probe and divisor, and a failed CDC break-on.

## Receive flow and restricted CH34x cancellation

On the build host, `scripts/test-serial.ps1 -NoMutants` passed 2,753
engine checks on MSVC 6.0, Open Watcom 2 and WDK 7.1 amd64, with zero
build warnings. The baseline failed to release a held write when XON
arrived behind a full head span. It also reapplied XOFF when that span
was retried after SET_XON. The corrected run sent the write before a
read and drained the retained data in order without reapplying XOFF.

The original timeout restored the divisor while cancellation was
pending. The corrected run held cancellation pending and observed no
restore until completion. A separate run let the NUL complete
successfully before cancellation was serviced. This exposed a missed
timer wake during development. The corrected run restored the divisor
when the successful NUL's pulse interval expired.
