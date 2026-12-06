# 0094. IOS callback logging and trace heartbeat teardown

The maintainers requested that ordinary timed IOPs log their callback age
and IOR/SRB status only for slow callbacks (1000 ms or more), failed
answers, or stop, fence and timeout paths. The ordinary submit path omits
its two per-piece timing lines. Explicit trace builds keep their output.
The IOR and SRB answers and callback order stay as before.

Stop the E9 heartbeat on IOS session shutdown and WDM unload. Cancel
the timer after closing its re-arm path, and remove a queued DPC.
A DPC that reaches the handler after stop checks the stop state first.
A per-device removal can leave the IOS session in use by another device.

The fake IOS test reads the quiet success, the age threshold and the
failed answer. The WDM host test uses a fake counter, timer and E9 sink
to read cancellation and the late DPC. Altered copies restore the old
logging or break the stop path and must fail their checks.
