# USB serial bridge host readings

Design record 0013, section 18, lists the devices and interface sources.

| Family | Control and status vectors |
|---|---|
| MCT U232 | All four IDs, normal and coded baud divisors at 300 and 115200 baud, 9600 fallback, both companion baud requests, 7E2 and 8N1, open-time MSR read, DTR and RTS, break start and end, close and interrupt MSR/LSR. |
| Belkin and Peracom | All six IDs, divisors at 4, 9600 and 230400 baud, parity and character size, stop bits, DTR and RTS, early firmware without automatic RTS, break start and end, close and short or complete status notifications. |
| ARK3116 | Both IDs, the IrDA setup writes, the open-time UART reads, divisors at 75, 460800, 921600 and 3000000 baud, the high-rate register, recovery after a failed divisor-latch write, parity and stop bits, flow, modem control, break start and end, close and modem interrupts. |
| OTi6858 | ID, open and periodic status reads, 92, 115200 and 3000000 baud, line packet fields, modem control, active-high modem inputs, line drop at close and the absence of a break request. |

The OTi6858 ID comes from the Linux device table macros. The supplied
reference does not include the header defining their numeric values.

The engine's fake U232-P25 used the first interrupt IN pipe for status and
the second for data. A 17-byte write went out as 16 bytes and one byte. With handshake
enabled, the fake observed RTS drop while the receive queue was full and
rise when the upper side accepted data again.

The MCT fixture delivered payloads of two and three bytes on the data
endpoint and kept the modem status on the other endpoint. A failed RTS
request on each edge was followed by a successful retry without a new
receive transition. ARK3116 fault injection covered DMA disable, normal
LCR restore and recovery LCR restore. Failure of the recovery write stopped
the session before it could accept another control request.

The fake OTi6858 advertised two bytes of input before it received a bulk IN
request. The engine waited for the device's transmit-buffer check before
submitting OUT. A denial retained the staged packet for the next status
notification. Inactive CTS held staged output when CTS flow was enabled.
The next successful check granted the write and completion counted the
payload. A newer poll revoked an interrupt's transmit grant when CTS went
inactive. A received XOFF held staged bytes and XON allowed a fresh grant.
Old line status, a short buffer-check reply and a failed buffer check held
output. A matching line echo and a successful check admitted it. Purge,
close and reopen, and peer reset were exercised while the buffer check
was waiting. The surviving sessions each observed one discarded-pull
completion. The four input pins were toggled individually to check the
active-high interpretation used by Linux tiocmget.

The fixture-first run with the four modules absent failed 183 assertions.
The completed module suite passed 201081 control and pure checks and
2880 engine checks per build. The serial upper-side host checks passed.
The altered copies were caught, 129 of 129 for the serial suite and 4 of 4
for its upper-side checks.

The x86 image was 89248 bytes and passed the import checks for both
editions of Windows 98. The amd64 image was 79360 bytes and passed its
import check. Guest and physical adapters were outside this reading.

## Fintek, MosChip and Exar

Design record 0013, section 19, lists the IDs and interface sources.

| Family | Host vectors |
|---|---|
| Fintek F81232 | FIFO and interrupt setup, clock and divisor writes at 2, 921600 and 1500000 baud, unsupported-rate fallback, DTR and RTS, break on and off, close, modem status and bulk line status framing. ID lookup excludes the F81534A UART and global control tables. |
| MosChip MCS7840 and MCS7820 | Both IDs, port-one initialization, open and close, and clock selection and divisors at 50, 9600 and 3145728 baud. |
| MosChip MCS7720 and MCS7715 | Both IDs, serial open and close, divisors at 50, 134, 9600 and 115200 baud, line coding, DTR and RTS, paired hardware handshake, break on and off, modem and line reads. The MCS7715 selects the second bulk pair. |
| Exar | All eleven IDs, FIFO reset and enable order, fractional rates at 46 and 48000000 baud, CDC line coding, vendor request types and register blocks, paired hardware flow, DTR and RTS, break on and off, close, active-low modem status. The fake engine accepts a CDC Union and refuses a vendor interface with only a bulk pair. |

The Fintek engine fixture delivers two bytes from a framed bulk transfer.
An interrupt triggers a deferred MSR read before the periodic timer.

The fixture-first MSVC 6.0 run with the modules absent failed 101
assertions. It compiled the vectors and reached the module lookup and
request assertions. These readings use host fakes. Guest and physical
adapter readings remain open.

The completed host suite passed 201596 control and pure checks and 2927
engine checks on each of its three compiler legs. The NT and VCOMM test
programs passed 134, 2225 and 3924 checks per build.

The serial suite caught 139 of 139 altered copies, including the ten
Fintek, MosChip and Exar cases. The upper-side suite caught 4 of 4.

The x86 image was 94656 bytes and passed the import checks for both
editions of Windows 98. The amd64 image was 86528 bytes and passed its
import check.

The endpoint and latch vectors failed on the earlier implementation.
The flow and line-format vectors also failed before their fixes. The
final fixture-first run found missing bulk resets on the MCS7840 and
MCS7820, inverted OTi6858 modem inputs and CTS admission, and the loss of
both XON and XOFF when transmit purge ran inside the flow pull. All these
vectors passed with the fixes. The host suite passed 201893 control and
pure checks and 4897 engine checks on each compiler leg. The NT and VCOMM
programs passed 134, 2290 and 4086 checks per build. Both INF checker
regressions failed on the earlier checker and passed with the independent
ID list and duplicate detection in place. The serial suite caught 174 of
174 altered copies, and its upper-side checks caught 4 of 4.

The x86 image was 98144 bytes and passed the Windows 98 first edition and
Second Edition import checks. The amd64 image was 88576 bytes and passed
its import check.

## MosChip channels on one USB interface

Design record 0013, section 20.

| Host vector | Build-host reading |
|---|---|
| `MosChannelList` | Four product layouts, distinct channel selectors, shared notify metadata, interleaved endpoint directions, the MCS7820 remap and packet sizes, and MCS7715 parallel exclusion. Rejects short output, duplicate endpoints, a missing bulk endpoint and a nonzero alternate in place of alternate zero. |
| `MosChannelRegisters` | MCS78 UART control, DCR, ZLP and baud bank offsets and divisor-bank selection on all four physical UARTs. The accompanying request vectors cover shared and per-UART init and the MCS77 shared SP read/modify/write. |
| `MosSharedNotify` | The lead channel closed on MCS7720, independent IIR status, MCS7715 serial status, per-UART modem and line status on MCS7840, malformed MCS77 frames and one-reader halt recovery. |
| `MosSharedControlAndClose` | Two opens queued at once, whole UART operations, the live sibling through close, and a completion after last-close retirement followed by reopen. The existing bank and reset vectors exercise DLAB recovery and replay. |
| `MosCloseDuringControl` | A close during the first MCS7720 SP read preserves both UARTs' flow bits with both bulk outputs queued. |
| `MosLostState` | Shared initialization once, physical UART 3's ZLP register on the MCS7820, two distinct baud rates replayed and a single rearmed reader. |
| `MosPortPublication` | The existing NT named-object path publishes four ports from one parent, skips an occupied COM number, and preserves independent sessions through parent removal. The shim fake advertises WDM 1.10 and supplies a hosted driver key. |

Before the layout change, the new finder vector compiled and failed 27
assertions. Before the register and shared reader changes, the register
vectors failed 12 assertions on non-lead UARTs. The engine vectors found
the missing reader with channel zero closed and a transfer still queued
after last close.

The pure suite passed 201940 checks and the engine passed 5076 checks
on each of the three compiler legs. Each of the twelve altered copies
for discovery, UART registers, shared status and shared control
caused a host vector to fail. The full altered suite caught 185 of 185
core copies and 4 of 4 upper-side copies. The NT and VCOMM host
programs passed with the existing publication paths. The x86 build passed
the import checks for both editions of Windows 98 and the amd64 build
passed its own import check.

The MCS7840 host device also presents its four UARTs on a nonzero USB
interface. Each port reports the adapter's VID, PID and serial descriptor
index with its own channel index. The altered copies that substitute the
common interface for the channel or omit the serial index on siblings
both fail this vector.

The NT PnP fake reports four children under one parent and starts a
serial FDO on each. One child reuses its saved COM number and another
replaces a saved number occupied by a live link. Stopping one child
withdraws its link while the siblings stay open. The native NT parent
vetoes query-stop while a child is started and named. With the children
stopped, parent stop and restart reclaim the same PDOs without a child
START. Surprise removal still withdraws the children and the subsequent
remove leaves the shared stop count at one. The serial-numbered adapter
returns on a different socket with the same per-channel keys and
the USB serial string is read once per binding. The VCOMM fake covers
same-socket replug and its own per-channel keys. Both front ends also
publish and start a single-port child with the serial-less location ID
when a stall or empty descriptor persists across the retry.

No guest has a MosChip device. Windows child enumeration and COM
publication were read on the host fakes only.

Before the Windows publication change, the new host vectors observed
the shared interface in place of the sibling suffixes and no native
NT serial children.

## MosChip bindings and VCOMM upgrade

The layout vector covers MCS7843's three descriptor-ordered pairs, the
ATEN UC2324's four MCS7840 pairs, and the ATEN UC2322 and Moxa UPort
2210 with the MCS7820 remap. It checks family lookup, selectors, endpoint
addresses and packet sizes for all four IDs. Each ID has an altered
copy that drops its binding or changes its layout.

The VCOMM upgrade vector computes the pre-upgrade instance ID from
fixed serial bytes and the interface number, then seeds that hardware
key. A single-channel FTDI bridge keeps COM2. A single-channel MosChip
bridge keeps COM42 and uses the interface number for channel zero.
The altered copy that mixes VID/PID into these serial hashes fails
the ID check. Repeated Ports PDO allocation failures leave the channels
unpublished, log each failure and make zero registration calls. The
altered registration path returns without adding a port, and the
call count catches it. Stock Windows 98 SE and ME upgrade readings
remain owed.

Native NT and VCOMM both start adapters with no usable location,
with or without an unreadable serial string. The host vectors cover
sequential and simultaneous adapters, final removal without a saved
session PortName, and a stale PortName ignored by VCOMM. With the uptime, counter and
parent address repeated across simulated boots, different absolute
times distinguish the session IDs. The counter distinguishes two
allocations with equal absolute times for the same parent. Both
front ends skip an exact match with a persistent instance key. The
uptime-only copy and the copy that skips the registry probe fail their
respective checks.

The pure suite passed 202016 checks on each of its three compiler legs,
and the engine passed 5370 on each. All four targeted layout copies
failed. The x86 driver passed the first edition and Second Edition
Windows 98 import checks, and the amd64 driver passed its import check.
