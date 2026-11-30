# The URB adapter's pure part, on the build host

What was run for design record 0031, section 3 (task 1.4, step 1), on the build host: no guest, no machine, no emulator, no device. Host-only; not visible in a guest: no driver links the part yet. Sources: this branch at `812f0b9`, at the working files' bytes (CRLF):

| File | SHA-256 |
|---|---|
| `src/adapt/rdcuclau.h` | `c421225f12a54bce2c16404486401ed237ca53c9b779758b5f75ab230cd078a3` |
| `src/adapt/rdcuclau.c` | `654964c04dd7f28025b563bedc336084324087ef1ea61bc73d0deebd1580e346` |
| `tests/host/rdcuclwt.c` | `38c67074082a4501e4c9ef30f386c78eec57abf2a1c1950bb05a820c14a9e763` |
| `scripts/test-urbad.ps1` | `853eb6512bef5474984b6f8d2515a1d3c3d2738369e5e7d4a1684c7d4c260058` |

`scripts/test-urbad.ps1`, one run, every leg built at the run, on a second build host with the same kits (MSVC 6.0, Open Watcom 2, WDK 7.1), `rdcutypes.h` from an rdc-usb-core checkout at `ef1986f`:

| Leg | Result |
|---|---|
| MSVC 6.0 x86, C `/W4 /WX /Za /Od` | 561 checks, 0 failures |
| the same, C `/Za /O2` | 561 checks, 0 failures |
| the same, C++ `/TP /O2` | 561 checks, 0 failures |
| Open Watcom 2 `wcl386 -w3 -we -ox` | 561 checks, 0 failures |
| WDK 7.1 amd64 `/W4 /WX /O2` | 561 checks, 0 failures |
| altered copies of `rdcuclau.c` (67) and of `rdcuclau.h`'s numbers (7), each built with MSVC 6.0 `/Za /Od` | 74 of 74 caught |

What the checks read, by group of `rdcuclwt.c`, each expectation from a table of the test's own written from record 0031 and the kits' headers, not from `rdcuclau.h`:

- **The kits' numbers:** all 89 of `rdcuclau.h` (URB functions, transfer flags, USBD status, NTSTATUS, the stream flags and statuses), each against the value read from the kit's own header by the kit's name (98 `usbdi.h` where it names it, else WDK 7.1 `usb.h`; WDK 7.1 `ntstatus.h`; rdc-usb-windows's `rdcu_streams.h`; the two stream functions from rdc-usb-windows record 0011's table), and the contract's `HC_FLAGGED` equal to no Windows bit.
- **The status map:** 50 rows of an NTSTATUS, a USBD status and the adapter's own timeout: success (`STATUS_TIMEOUT` a success code among it), the timer's ending first, 98's cancel and canceling codes with no state bit (with the IRP cancelled, successful and unsuccessful), WDK 7.1's cancel and a code of the error state, the iso code that is not a cancel, every code section 3.1 names, the NTSTATUS beside a code that says no more, a URB left pending.
- **Control transfers:** 46 SETUP packets, each with its function, flags and fields (and the descriptor's type, index and language for the standard descriptor requests): every recipient of class and vendor, every standard request in and out of its form, the three refused, and a class or vendor request of the same number not refused; the refusals with nothing written (no setup, no answer, a timeout of 0, `wLength` above the length, a data stage with no buffer), `wLength` 65,535.
- **The pipe:** the capacity's bounds by type and speed (`Transfers`, `MaxLength` at 64 KB, `MaxPackets`, `Interval` at 255 and 16), a control endpoint, a short descriptor, a packet size of 0, the high-bandwidth bits masked, a refused open writing nothing; the admission in its order (each refusing state before an argument's fault, the stream ids, the packets and their form, a malformed isochronous transfer refused while draining and a parameter while open with nothing counted, `Transfers` across streams), the count and the retire stopping at 0.
- **The transfer's form:** IN flags, the zero-length packet on each length (a whole number of packets, not, 0, an IN), the short IN with and without `RDCUCL_XF_SHORT_OK`, more than asked held at the length, a zero-length packet's failure, the data's failure first.
- **Isochronous:** flags in, out and as soon as possible; a gap, a packet short of the next, the last short of or past the length, a packet of 0, out of order, above `MaxPackets`, none, an offset past the buffer, one packet, a leading gap; each packet's answer in and out, held at its room, failed.
- **The configuration:** a configuration of the test's own (a Bulk-Only and a UAS alternate with companions and pipe usage descriptors, an interrupt interface with a class descriptor, an unknown descriptor) walked: each alternate's endpoints, each endpoint's place, each endpoint's streams (none, 2^5, 2^16, a reserved 17, an interrupt endpoint, a companion cut off or of another type); malformed copies (a `bLength` of 1, a descriptor past the end, an interface of 8, an endpoint of 6 and a companion of 2 bytes, fewer or more endpoints than stated, not a configuration) and what lies past the alternate not read.
- **The speed:** companions, no endpoint, a refused walk, a companion of two bytes, a whole companion followed by a bad descriptor, and one endpoint of each type at each limit of section 3.4.
- **Streams:** the limit at its three bounds, every row of the mapping both ways with the bits no row names, the acknowledgment from its own bit alone, every stream status.

The altered copies each change one rule of the part: the 98 cancel codes, the timer, the code read as the whole value, the error state, the NTSTATUS fallback, seven codes and three NTSTATUS values dropped from the map, two of the three refused requests and the type they are refused for, the IN flag, `GET_STATUS`'s and `GET_CONFIGURATION`'s forms, a clear sent as a set, the vendor other function, the descriptor's language, the buffer and timeout refusals, the capacity's bounds, the speed of the interval, the packet size's mask, a shut pipe admitted, stream 0, `Transfers` off by one, the retire below 0, the zero-length packet on 0 and on any length, the short not judged, the bytes not held, the zero-length packet's status lost, six isochronous rules, five walk rules, the walk read past its alternate, the companion's type, the reserved stream count, a stream count on any type, five speed rules, the stream limit's two bounds, the acknowledgment from the flag, the flag passed through, a stream status dropped; the isochronous form not judged in the admission, SuperSpeed answered before the walk ends, a short companion taken; and seven of the header's numbers (a URB function, the stream open function, a transfer flag, 98's canceling code, an NTSTATUS, a stream flag, the largest transfer).

Earlier runs: builds with gcc under WSL while writing (`-m32 -std=c89 -pedantic -Wall -Wextra -Werror`, and the altered copies by a loop of the scratch folder's), not kept as readings; then two on the second build host: at `08ddc4f` the MSVC C legs, Open Watcom 2 and WDK 7.1 at 486 checks, 0 failures, the C++ leg not built (the part compared pointers with `rdcutypes.h`'s `NULL`, `((void *)0)`, which C++ refuses without a cast) and the altered copies not run; the part was changed to write null pointers 0, and at `8962335` the five legs at 486 checks, 0 failures, and 62 of 64 altered copies caught, the two others (`no-buffer-sent`, `timeout-zero-sent`) not built, each leaving a parameter unused, which `/W4 /WX` refuses; both were changed to keep it read; and at `781be14` the five legs at 486 checks, 0 failures, and 64 of 64 altered copies caught. An independent review then found that the isochronous form was judged before the drain rule's refusal, that the speed answered SuperSpeed from a malformed companion before the walk had ended, and that the tests did not pin every number of the header; each was changed, with the cases and altered copies above.

**Not read:** any system, any stack's answer, any URB sent (the kernel part is record 0031's step 2); the readings section 6 of the record lists for a guest.
