# 0111 - Validated UAS alternate at attach

This amends record 0012, section 4.1, for the DOS host's bounded
presentation worker. The host already walks the configuration and ranks
alternates. It can pass the selected result to the engine without a
configuration-size allocation, descriptor copy or endpoint search.

The host supplies the original configuration, its byte length, the offset
of an interface descriptor reached in its configuration walk, and a nonzero
generation identifying the live device and configuration. The pure UAS
validator checks the configuration header and walks that alternate one
descriptor per call. The host can advance the validator as part of its
existing batched walk. It checks liveness before each batch and supplies
the current generation at each continuation. It holds the descriptor
storage live for each call made with that generation. Zero means departure. A stale
continuation is rejected before it reads descriptor memory. The validator
calls no host service and takes no class lock.

The interface and endpoint layouts follow USB 2.0 sections 9.6.5 and 9.6.6,
and the SuperSpeed companion follows USB 3.2 section 9.6.7. The UAS class
triple, Pipe Usage descriptor and role directions follow the configuration
walk recorded in 0006 and 0012. The validator requires each of the four
roles once, on a distinct bulk endpoint of the proper direction. Each
endpoint must receive its Pipe Usage descriptor before the next endpoint
or the alternate's end, so the alternate has exactly four endpoints and
none without a role. A companion must directly follow its endpoint, and
a companion on any endpoint requires a companion on every endpoint in
that alternate. A MaxStreams value above 16 is reserved for bulk endpoints
and rejects the alternate. The lower edge reports zero streams for those
values. The validator rejects short or overrun descriptors, mismatched
endpoint counts, and duplicate endpoint addresses or pipe usages. At the
next interface or
configuration end it publishes the parsed fields and the four original
descriptor references. The host keeps successful results only, preserves
their contents and passes the chosen result to attach.

The new UAS entry compares the supplied live generation with the result
and checks configuration pointer and length against the lower edge before
using its endpoint references. The host must keep that configuration immutable and
pinned for the lifetime promised by RdcuClDevInfo, and serialize departure
and configuration replacement against admission to attach. A generation
must change when a device or configuration is replaced, including reuse
of the same storage. The existing high-speed limit and common alternate
selection, pipe opening, discovery and cleanup apply. The descriptor
scan has no operating speed. A host that knows the link speed excludes a
companion-free alternate when ranking candidates at SuperSpeed or faster.
The validated attach entry checks the speed from RdcuClDevInfo and
refuses such an alternate before allocating an instance or selecting an
interface. At High Speed a companion-free alternate is valid. The legacy
class table continues to use its existing parser and endpoint lookup. The
class contract tables and version do not change.

Host tests cover a near-64 KiB configuration, malformed boundaries and
endpoint descriptors, wrong directions, duplicate usages, an endpoint
without a usage, a misplaced companion, a partial set of companions,
reserved MaxStreams values, a companion-free alternate on a SuperSpeed
link, exact command pipe open and close counts when status pipe open fails,
departure and replacement at a host checkpoint, stale attach admission
and the attach failure paths through the new entry, alongside the legacy
tests.
The DOS pin and a full presentation-turn reading with the 386/PIT are
follow-on work in the DOS repository.
