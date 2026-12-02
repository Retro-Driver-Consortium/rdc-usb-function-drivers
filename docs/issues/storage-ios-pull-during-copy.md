# IOS exception after a USB disk is pulled during a copy

A USB stick using the RDC IOS port on Windows 98 SE was pulled
during a large copy. Windows displayed Disk Write Error and then
exception 0E in IOS(01)+146E from VFAT(01)+9F4B, exception 0E in
VMM, or a black screen with an hourglass. The copy and the guest
did not recover. The issue predates 0.1.2.0 and was seen in a
0.1.1.0 control. A Windows ME control hung after write errors.

[Record 0084](../design/0084-ios-surprise-removal.md) records the IOS
and VFAT lifetime reading and the change. The guest comparisons
and replug reading are owed under task 5.9-R.
