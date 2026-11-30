# Printer upper routes on the older systems

Design record 0058, on the source based at fb9636e1. These are build-host
checks and emulator transport readings, not readings of printed output.

## Build-host checks

scripts/test-printer.ps1 passed on both x86 compiler legs, with no warnings:
95 pure-part checks, 1025 engine checks and 11675 front-end checks per leg.
Each leg caught all 51 altered engine copies and all 36 altered front-end
copies. Copies that deliberately leave a request waiting were stopped at
the suite's 20-second bound and counted as caught; the unaltered suites
completed normally.

scripts/test-prnmon.ps1 passed on both legs without warnings: 147 checks
of the monitor's pure part, 45 checks of the actual gateway wrapper, and
the guest probe's success, status-failure and missing-device paths. All
eight altered copies of the monitor pure part were caught on each leg.
The wrapper checks direct and gateway opens, access bits, malformed and
failed version replies, failed opens, allocation failures, private output
storage, the 64 KB cap, reads, writes, timeouts and resource release.
The probe test exercises the actual probe.c over an answering transport
and a broken one; it starts no guest.

The front-end additions include buffered data directions and overlap,
length and output-capacity refusal, zero progress, partial progress before
cancellation, the NT start-order port, failed-link cleanup and reservation
reuse, NT timeout/error mapping, and applying default and changed limits
on bind and rebind. The existing suite covers removal, sleep, cancellation
and concurrent completions on host threads.

The simulated printer and guest adapter self-tests pass, including the
negative evidence cases and the Windows 95 serial-instance fixture.
Text, roadmap lists, lane fragments, settings, suite inclusion and printer
arrival checks pass. The suite-inclusion check's 37 synthetic cases pass.

## Recorded core inputs

The ordinary sibling checkout is at e195c778440b45eae70fee5d396bdab183ffe565,
which the broad core-pin check refuses against this branch's recorded
commit e83c301f1f6c9d9a67bf50791630c83a7eea4b4f. No pin was changed.
The recorded commit's include files were extracted into scratch and the
printer suites repeated against them: 95 pure checks and 1025 engine
checks on each leg, with 11696 and 11675 front-end checks respectively,
all passing without warnings. Host race interleavings affect the count.
Only rdcutypes.h of the core is included by these printer build units;
its difference from the recorded header is comment text only.

The pinned-header driver repeat also passes its header and import checks.
Its .text, .rdata, .data, INIT and .reloc sections are byte-for-byte equal
to the final driver listed below. Its whole-image SHA-256 is
0429a5a11fee5b654994bca06c0929ddc555f1598d13bf02f61da0a8b63db843.
The broad check on the advanced sibling still reports its pin mismatch;
these pinned-input feature checks do not change that checkout.

## Images

scripts/build-prn.ps1 and scripts/build-prnmon.ps1 built the final images.
The driver imports fit their list, both Windows 98 floors and the older
host surface (with its existing ZwWaitForSingleObject exception). The
monitor imports fit its own list. The images are x86, subsystem 4.00,
native for the driver and GUI for the DLL.

| Image | Bytes | SHA-256 |
|---|---|---|
| rdcuprn.sys | 43072 | f2158e3b903ed519614ed590d79af0c2d99602c7cfa84377de32cca0d0e73723 |
| rdcuprmn.dll | 24576 | 4c8efb3d76c59826420af0f3600a2ea2d089359178308c824a5b86356073a6ee |

## Emulator transport readings

The emulator's device-help list has no USB printer class device. The
reading uses tests/guests/printer/model.py, a simulated class 07/01/02
printer, through the existing redirected-device framing. Its bulk IN echo
is a test device behavior, not a printer language interpreter. No physical
printer is attached.

The shared queue ran the first NT 4.0 reading under WDMHOST.SYS on xHCI.
The image preceded the NT inactivity-default addition (SHA-256
72afebfadd15431783f4869e21c09f210b0ddfcce5e96ff18a0d770b94938257).
All seven rig outcomes passed: the harness ended, the probe reported zero
failures, GET_DEVICE_ID, GET_PORT_STATUS and SOFT_RESET each completed on
the device model, and both bulk directions moved data. The probe wrote
28 bytes and read the same bytes back. The wire capture independently
records 54 device-id bytes, status 18h, reset success and identical bulk
payload hashes. This is a single emulator transport reading.

The first Windows 95 OSR2 attempt enumerated the simulated printer with
serial instance 1. The inherited serial fixture seeded an address-qualified
instance instead, so it did not bind the printer image. That attempt was
stopped through the queue after the mismatch was observed. The fixture now
seeds the observed serial instance and its host self-test checks that key.
It is not a successful printer reading.

The corrected Windows 95 OSR2 reading and final-image NT 4.0 reading are
released to the shared queue. Their results are not yet recorded here.

## Readings still owed

A successful spooler job on either route, physical output, the Windows 95
first release and NT 3.1, 3.5 and 3.51 runtime readings, and unplug or sleep
during a spooler job are not read. The monitor DLL's spooler callbacks are
built but are not a system-spooler reading. The NT local monitor's custom
port creation and Retry behavior are not established by a direct transport
probe. Installation and update/uninstall through rdc-usb-windows's final
printer package are a follow-up in that repository.
