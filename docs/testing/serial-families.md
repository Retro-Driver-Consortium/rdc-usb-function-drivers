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
