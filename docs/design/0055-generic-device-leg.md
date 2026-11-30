# 0055: Generic device leg

Status: proposed; agreement waits for an independent review.

The devnode case accepts one device argument, a hardware-id substring, an
expected service and description text. The host supplies the bus, port and id,
and rejects malformed properties and attempts to override them. Existing cases
and controllers keep their behavior.

On x64 a separate first start runs the shared signing phase before staging.
The next start stages all flat package INFs, plugs the device, waits at most
420 seconds, and records the tree, matching hardware ids, service and problem
codes. NT queries use the device inventory; 98 SE and ME read hardware and compatible
ids from the enumeration registry for the nodes in the tree. The 98 SE and ME batch
stages on its first start and plugs on its next. A 98 SE or ME package
containing RDCUMSC.SYS must also contain the files rdcumsio.inf and RDCUMSIO.PDR
for the RDCUMS\GenDisk child. The rig refuses an incomplete package before boot.
INF copies during staging overwrite existing copies without prompting.
Service query evidence that a system cannot supply remains NOT READ. No
service is stopped forcibly.

Each matched inventory instance must have a row in the successful initial
snapshot. Binding checks its expected description and, on NT, service. Start
requires a readable status with DN_STARTED set and problem code zero. NT service
state is read only for the service attached to every matched node. Missing or
malformed evidence yields NOT READ.

The host confirms hotplug and removal through QMP. After unplug the guest
waits at most 120 seconds and records the tree again. To pass removal, the
initial snapshot must be successful and cover the full matched instance set.
The successful final tree must retain every initial node outside the matched
subtrees and must omit the matched instances or show their started bits cleared.
Binding, start, service and removal evidence must come from one plug boot. A
reading spread across plug boots yields NOT READ for those checks. The saved
reading preserves the guest profile, match arguments and host confirmations for
an offline check. The offline checker requires a supported devnode profile
before choosing the checks for that guest.

The emulated USB storage model can use the E0 rig's per-run FAT disk. Host
self-tests cover incomplete inventories, missing tree rows, unstarted nodes,
wrong and empty services, failed initial snapshots, argument validation,
generated scripts and cold-start ordering.

Host fixtures check bridge refusal when either bridge file is missing or is a
directory, and acceptance when both files are present. Offline fixtures cover
missing and unsupported profiles and missing signing logs for a valid x64
profile. The NT query fixture runs the generated
VBScript against a fixed inventory and tree, including matching instances
that have yet to appear in the tree or to start.
