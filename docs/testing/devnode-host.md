# Generic device leg checks

The host checks for design record 0055 ran:

```
python -B tests/guests/devleg/run_devleg.py selftest
python -B tests/guests/signing/rigsign.py selftest
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/check-text.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/check-lists.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/check-lists.ps1 -Lint -Strict
```

At the recorded devnode head (3d3b121e), the device leg reported 256 checks
and zero failures. The follow-up host run reported 274 checks and zero
failures. The shared signing helper reported seven checks and zero failures.
The text, lists, strict lint and diff whitespace checks passed.

The device leg self-test covers split-boot readings, incomplete inventories,
missing initial tree rows, missing unrelated nodes in the final tree, absent
or mismatched services, a cleared DN_STARTED bit, failed tree queries and the
resumed E0 END marker. It checks the bridge files and noninteractive 9x INF
copies. On Windows it runs the generated DEVQ.VBS through cscript with a
fixed NT inventory and tree. It checks exit 0 with two matching started
nodes, and exit 1 when the inventory is empty or one match is missing from
the tree, stopped or bound to the wrong service.

Earlier offline checks returned the expected status on four saved host
fixtures. Four altered copies of the checker also failed self-tests when they
ignored DN_STARTED, accepted an empty service, dropped a missing instance or
accepted a failed initial snapshot for removal.

## Passing guest readings

These are single emulator readings. The four device-cycle legs used QEMU
UHCI with a bulk-only usb-storage stick, serial R1FDDN and hardware ID
USB\VID_46F4&PID_0001. Each had one plug boot. Each staged successfully,
reported problem 0 with DN_STARTED set, had host confirmations of the plug
and unplug, omitted the matched instance from a successful final tree, and
reached E0 END.

| Guest queue ID | System | Binding and start evidence | Service state |
|---|---|---|---|
| `r1fd-dn-98se-r8` | Windows 98 SE | PASS. USB mass storage (bulk-only) (RDC), status `19806AEE`. The package staged `rdcumsc.inf`, `rdcumsc.sys`, `rdcumsio.inf` and `RDCUMSIO.PDR`. | NOT READ by design |
| `r1fd-dn-me-r7` | Windows ME | PASS. Inbox USB Mass Storage Device, status `19806AEE`. | NOT READ by design |
| `r1fd-dn-2000-r5` | Windows 2000 | PASS. Inbox USB Mass Storage Device, status `0180600A`. | `USBSTOR`, state 4 (running) |
| `r1fd-dn-xp-r7` | Windows XP | PASS. Inbox USB Mass Storage Device, status `0180600A`. | `USBSTOR`, state 4 (running) |

The two signing legs used QEMU EHCI with an emulated UAS disk. Both added
the test certificate to Root and TrustedPublisher, confirmed test signing
after restart, and confirmed publication of the staged OEM INF. After the
next cold start with the UAS device present, Plug and Play started the
demand-start rdcuas service. Its query returned 0 and showed state 4. The
installed driver file compared equal to the staged signed image.

| Guest queue ID | System | Signed load | Unsigned control |
|---|---|---|---|
| `r1fd-dn-vista64-r7` | Windows Vista x64 | PASS. UAS node started, image comparison exit 0. | Staging exit 1, kernel start refused with 577. |
| `r1fd-dn-764-r6` | Windows 7 x64 | PASS. UAS node started, image comparison exit 0. | Staging exit -536870337, kernel start refused with 577. |

Every applicable check passed. The per-run VM disks were reclaimed.

## Earlier attempts

Initial launch attempts supplied no guest evidence. The wrapper was missing
on the first machine before staging, and the first package lacked the E0
screen watcher's `rig98` module. The next device runs reached the guest but
QMP rejected the string value of `removable`. Those runs recorded the target
checks as NOT READ. The corrected argument is a QMP boolean.

### Device binding, start and removal

The earlier device fixture used the x86 storage build recorded in
[the storage rig record](class-guest-rig.md#the-storage-cases), with a test
RDCUMST.INF model and no I/O Supervisor bridge.

| Guest queue ID | Verdict | Evidence |
|---|---|---|
| `r1fd-dn-98se-r3` | TIMEOUT | Staging exited 0 and QMP confirmed the plug. Screen `b2-w009-message.png` shows fatal exception 0E at `0028:C14BB89B`. The guest emitted no initial tree, service or removal evidence after hotplug. |
| `r1fd-dn-me-r3` | TIMEOUT | Staging exited 0 and QMP confirmed the plug. Screen `b2-w002-message.png` shows error 0E at `0028:C14E5617` after hotplug. The guest emitted no initial tree, service or removal evidence. |
| `r1fd-dn-2000-r4` | FAIL | `USB\VID_46F4&PID_0001\R1FDDN` appeared with status `0180600A`, problem 0 and service `USBSTOR`. Start and removal passed. Expected RDC binding and service checks failed. |
| `r1fd-dn-xp-r4` | FAIL | The same instance appeared with status `0180600A`, problem 0 and service `USBSTOR`. Start and removal passed. Expected RDC binding and service checks failed. |

The first Windows 2000 snapshot (`r1fd-dn-2000-r3`) contained the stick at
problem 1 and the WMI inventory returned no matching node. The corresponding
XP run (`r1fd-dn-xp-r3`) selected `USBSTOR`. The retry added the package's
local source folder to the driver search path before plugging the stick.
Both NT retries completed the cycle with the inbox driver. The 9x timeouts
left binding, start and removal NOT READ. No cause was isolated for the 9x
messages.

### x64 signing control

| Guest queue ID | Test mode | Unsigned control | Signed package |
|---|---|---|---|
| `r1fd-dn-vista64-r2` | Root and TrustedPublisher added, boot setting confirmed before and after restart | Staging exit 0, kernel start exit 577 | Staging exit 0, publication check failed, service created, start exit 1058 |
| `r1fd-dn-764-r2` | Root and TrustedPublisher added, boot setting confirmed before and after restart | Staging exit 0, kernel start exit 577 | Staging exit 0, publication check passed, service created, start exit 1058 |

Both earlier signing jobs returned FAIL. The screen watcher accepted the
unsigned staging prompt, and kernel start still refused the unsigned image.
The later cold-start readings passed the signed load and unsigned control.

The two 9x timeout runs were reclaimed through separate queue jobs after
termination.
