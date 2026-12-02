# 0086 - Late handback of kept UAS transfers

The NT UAS binding opts in to late handback. At the drain deadline the
adapter still reports that the transfer is kept. For an opted-in binding
it identifies the report as provisional. The adapter queues a separate
handback only after the lower completion and after the provisional
callback has returned. The handback reports no bytes and distinguishes
device loss. A lower request that never returns retains its storage.
Other bindings, including Windows 9x, keep the existing contract.

UAS retires the command from the active count and retains its request and
tag while any provisional transfer of that tag is outstanding. It
completes the request once, after the last handback, with the recorded
failure or NO_DEVICE on teardown or device loss. A tag also quarantined
for an unanswered device task remains held until safe. A TMF transport
slot has a waiter and no SRB of its own. An internal SCSI command has a
bounded waiter and uses its existing abandonment and completion path.
A binding that reports a permanent keep retains the old ownership rules.

The adapter holds the WDM host through the last handback. The engine
keeps a reference through each provisional transfer and releases its
owner reference on detach. An admitted NT SRB or pass-through holds
references to its PDO and FDO through completion. The callback uses the
saved FDO because unlink can clear the PDO's back-pointer. The adapter
reclaims returned IRP and URB storage and releases the closed pipe and
binding when their last retained slot returns after unbind.

The engine suite checks a late read and write, duplicate provisional
notifications, retention without a handback, and teardown before
handback. The adapter suite covers a lower return during the provisional
callback and after unbind. The front-end suite completes an SRB after
the unit's parent pointer is cleared. The WDM build checks the shared
NT and Windows 9x image.
