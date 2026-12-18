# Validated UAS alternate host readings

[Record 0111](../design/0111-uas-validated-alternate.md) adds a validated
attach entry. The fake lower edge is given a 65,535-byte configuration with
a usable UAS alternate before the chosen one. The validator locates the
four original descriptors in the chosen alternate and attach selects it
and opens all four pipes. The SuperSpeed vector also opens the streamed
alternate and reads its stream declaration.

The engine suite checks truncated and overrun descriptors, the
configuration length, a non-bulk endpoint, a duplicate endpoint address,
a wrong direction, an extra endpoint and a repeated pipe usage. A fifth
endpoint without a pipe usage, after the four pairs or before them, is
refused. The validator rejects a SuperSpeed companion after an unrelated
descriptor, a SuperSpeed alternate missing just the status endpoint's
companion, and MaxStreams values 17 and 31. It accepts 16 as 65,536 streams.
A companion-free alternate attaches at High Speed. On a SuperSpeed link,
the descriptor scan accepts the same bytes and the validated attach entry
refuses them before interface selection or pipe open. At a
simulated host checkpoint the descriptor storage is invalidated, once for
departure and once for a replacement with a different live generation.
Continuation returns stale before touching it, keeps the scan offset and
stays stale on later calls. Attach rejects a departed
generation, a replaced generation and changes to the configuration
pointer or length before selecting an interface. The stream refusal,
REPORT LUNS timeout and status pipe open failure also run through the new
entry. Each clears the result, leaves no pipe open, restores alternate 0
and releases all memory. With the fake transfer limit at 32 bytes, the
32-byte command pipe opens and the 288-byte status pipe fails. Both the
legacy and validated entry tests count one successful open and one
explicit close.

The engine ran 6,526 checks with zero failures and zero build warnings
on MSVC 6.0, Open Watcom and WDK 7.1 amd64. On each compiler, permitting
partial companions failed one assertion, admitting a companion-free
alternate at SuperSpeed failed two assertions, and forcing refusal of
the first pipe failed the open and close count assertion in both entry
tests. Each altered run exited 1. The standard UAS host suite exited 0,
with all 209 altered engine copies caught on MSVC 6.0 and Open Watcom.
The full front-end host suite exited 0 and caught all 326 altered copies.
The UAS arrival check and its self-test exited 0.

The WDM image build passed for x86 and amd64, including the import
checks against both Windows 98 floors for x86 and the amd64 import list.
The x86 I/O Supervisor port driver passed its LE and export checks.

DOS integration and the PIT timing reading are owed by the DOS host.

The Begin vectors cover generation zero with no accessible configuration,
a Bulk-Only interface, a non-interface descriptor and a short configuration
header. The Step vectors cover lengths zero and one, endpoint number zero,
each reserved endpoint address bit, zero maximum packet size, usage IDs
zero and five, usage before an endpoint, and a second companion. Removing
the Begin generation check fails the stale assertion. Removing the Step
length guard fails both short-descriptor assertions on the first step.
The engine suite ran 6,547 checks with zero failures and zero build
warnings on MSVC 6.0, Open Watcom and WDK 7.1 amd64. Both altered
copies exited 1 on all three toolchains.

## Windows repin smoke

No Windows readings are owed for this change itself. The new entries have
no Windows callers and the existing attach wrapper preserves its behaviour.
At the next rdc-usb-windows repin of this repository, run one UAS attach
and file copy on Windows 98 SE through `rdcuasio.pdr` and one on Windows 7
x64 at SuperSpeed.
