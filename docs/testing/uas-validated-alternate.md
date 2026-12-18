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
refused. A SuperSpeed companion after an unrelated descriptor is refused,
as are MaxStreams values 17 and 31; 16 is accepted as 65,536 streams. At a
simulated host checkpoint the descriptor storage is invalidated, once for
departure and once for a replacement with a different live generation.
Continuation returns stale before touching it, keeps the scan offset and
stays stale on later calls. Attach rejects a departed
generation, a replaced generation and changes to the configuration
pointer or length before selecting an interface. The stream refusal,
REPORT LUNS timeout and unopenable pipe scenarios also run through the new
entry: each leaves the result cleared, no pipe open, the interface at
alternate 0 and no memory held.

The build-host run of scripts/test-uas.ps1 exited 0. The engine ran
6,511 checks with zero failures and zero build warnings on each of
MSVC 6.0 and Open Watcom. Each compiler caught all 206 altered engine
copies, including the ten for this change. The UAS arrival check and
its self-test exited 0.

The WDM image build passed for x86 and amd64, including the import
checks against both Windows 98 floors for x86 and the amd64 import list.
The x86 I/O Supervisor port driver passed its LE and export checks.

DOS integration and the PIT timing reading are owed by the DOS host.
