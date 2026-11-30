# 0070. The Run dialog in the NT 3.51 system disk reading

Status: proposed.

Roadmap task 5.8. This builds on record 0056's installed-system USB
reading and its host checks in ../testing/nt-boot-controller-rig.md.
The active title bar, Program Manager caption and menu band, and edit
field colors are based on NT 3.51 screens saved by the class rig.

The installed-system USB rig waits a fixed time after logon, sends
Alt+F and R, and types the command without checking which window has
the keyboard. A bare desktop can remain unchanged while Program
Manager starts. If its menu did not open, the command can go to the
desktop and invoke Windows NT Setup.

On NT 3.51, wait for the active Program Manager screen to stay the
same across three samples, including a caption at the top screen
edge. Then request File Run and check for the active Run dialog,
using the English caption and a wide edit-field border above a
white interior. Search below the caption across its width, allowing
the field to move within the dialog. Type only after the screen
check succeeds. The desktop and dialog waits, polling intervals and
stability interval use the NT 3.51 time scale. Log each attempt, keep
the sampled desktop and dialog frames, and save the attempt's final
screen. Send Escape if the attempt fails while the guest is running,
and try again up to three attempts in all. An exhausted attempt
leaves the command unread. Keep the other systems' logon and command steps.

The host selftest feeds images through the screen checks and
exercises delayed desktop, a missed Run dialog, recovery and
exhaustion. Its positive Run-dialog images are made-up fixtures.
Confirmation of the field geometry against an actual Run-dialog
capture is owed in task 5.8-R, with one NT 3.51 write across restart
each behind QEMU OHCI and UHCI. A stop or restart before the Run
step is a separate observation.
