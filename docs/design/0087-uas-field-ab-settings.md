# 0087. UAS field A/B settings

Agreed for field diagnosis by the maintainer request. The baseline is
rdc-usb-function-drivers 0.1.2.0, commit `f3bf9808`. The P14s report
concerns Windows 98 SE, Intel xHCI 8086:02ED and the ASMedia 174C:5106
bridge. Its post-reboot counts show rotating streamed I/O with a peak
of one command. They leave depth, stream reuse and piece geometry to
be tested at the freeze.

Read each of the three values through the class settings table. Check
the drive's hardware key first (on NT, its Device Parameters key).
When the value is absent there, read it directly under
HKLM\SYSTEM\CurrentControlSet\Services\RdcUsb. Use the same
RtlQueryRegistryValues services-relative lookup that rdcuxhci uses
for RdcUsbForceBulkOnly on 9x and NT. A present value of the wrong
type or length takes the zero default and blocks fallback. Accept
four-byte little-endian REG_BINARY and REG_DWORD in either key.
Write the zero defaults to the machine key with no-clobber AddReg,
using four-byte binary on 9x and DWORD on NT. Existing device values
remain overrides, including zero. Keep the existing startup decisions
when neither key supplies a value.

Cap normal admission by RdcUsbUasMaxCommands after negotiating streams.
RdcUsbUasFixedTag=1 selects normal tag 1 and depth one, including when
the requested depth is zero or greater than one. WINUSB 1.4 uses one
synchronous command and tag/stream 1 (GPL-2.0-or-later, WINUSB 1.4-pre
Desktop snapshot, `src/core/msc.c:96-158`). Use the existing tag
ownership and handback rules before reusing tag 1. Keep the full grant
and allocate task-management tags outside tag 1 in fixed-tag mode.

Apply RdcUsbUasMaxPieceKB at the own-IOS command ceiling. Keep zero as
the 64 KiB ceiling. Clamp a nonzero value to 4 through 64 KiB and round
down to a multiple of 4 KiB. The existing IOS splitter rounds to whole
blocks. Mapper, NT and other hosts keep their command-size policies.
Record the source of each value in the front end's startup setting log.
Record the effective settings and any forced depth or adjusted piece
value through the existing diagnostic log.

On the build host, queue 16 reads against a streamed fake device at
depth one. Repeat with fixed tag 1, check the command, status and data
IDs, and abort an active command with a distinct management tag. Check
that the 16 KiB own-IOS ceiling divides a larger read into aligned
pieces with the same total. Check hardware-key precedence, including
zero, independent machine-key fallback and built-in defaults in the
front-end host suite. Run the existing UAS and front-end suites
with defaults, then build the ordinary and port-E9 x86 images.
