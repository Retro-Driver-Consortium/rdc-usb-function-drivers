# UAS surprise removal leaves outstanding I/O

**State.** Fixed in the UAS engine at c3b70132. The
[engine test record](../testing/uas-engine.md#surprise-removal-during-io)
has the host tests and one QEMU removal rerun each on Windows 2000 SP4
and Windows XP over EHCI.

**Observation.** QEMU presented a streamless UAS device with two logical
units. When the host removed it during a write loop, Windows 2000 stopped
reporting progress after WRITE READY and the engine logged WRITE(10)
submits refused with `RDCUCL_E_GONE`. No drive-removal marker, post-cut
device tree or `E0 END` followed. XP also stopped reporting progress
after the cut, with its desktop still displayed. Its trace did not show
the same refused-write sequence.

**Cause found in the engine.** Before the fix, removal failed queued and
recovery requests but could leave an active slot waiting for Detach.
The disk class could wait for the outstanding SRB before allowing PnP
to reach Detach. Removal now asks for an engine recovery pass that aborts
active slots, cancels outstanding transfers and drains queued requests.
A command waits for its transfers to return before ending. A removal
reported during an existing recovery action may wait for that action to
return or reach its existing deadline.

**Reruns.** Both guests reported their drives gone after the cut, had
no started UAS device or unit in the post-cut tree, and reached
`E0 END`. Both rigs exited 1 on the image-unloaded row. Service state was
unread on Windows 2000 because its base lacked `sc.exe`. XP reported
`RUNNING`, consistent with the adapter's session-long image hold in
[record 0031](../design/0031-adapter-over-urbs.md), section 14.
