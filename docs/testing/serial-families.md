# USB serial bridge host readings

Design record 0013, section 18, lists the devices and interface sources.

| Family | Control and status vectors |
|---|---|
| MCT U232 | All four IDs, normal and coded baud divisors at 300 and 115200 baud, 9600 fallback, both companion baud requests, 7E2 and 8N1, open-time MSR read, DTR and RTS, break start and end, close and interrupt MSR/LSR. |
| Belkin and Peracom | All six IDs, divisors at 4, 9600 and 230400 baud, parity and character size, stop bits, DTR and RTS, early firmware without automatic RTS, break start and end, close and short or complete status notifications. |
| ARK3116 | Both IDs, the IrDA setup writes, the open-time UART reads, divisors at 75, 921600 and 3000000 baud, the high-rate register, recovery after a failed divisor-latch write, parity and stop bits, flow, modem control, break start and end, close and modem interrupts. |
| OTi6858 | ID, open and periodic status reads, 92, 115200 and 3000000 baud, line packet fields, modem control, active-low modem inputs, line drop at close and the absence of a break request. |

The engine's fake U232-P25 used separate interrupt IN pipes for data and
status. A 17-byte write went out as 16 bytes and one byte. With handshake
enabled, the fake observed RTS drop while the receive queue was full and
rise when the upper side accepted data again.

The fake OTi6858 advertised two bytes of input before it received a bulk IN
request. The engine waited for the device's transmit-buffer check before
submitting OUT. A denial retained the staged packet for the next status
notification. Inactive CTS held staged output when CTS flow was enabled.
The next successful check granted the write and completion counted the
payload. A purge discarded a staged write.

The fixture-first run with the four modules absent failed 183 assertions.
The completed module suite passed 201081 control and pure checks and
2880 engine checks per build. The serial upper-side host checks passed.
The altered copies were caught, 129 of 129 for the serial suite and 4 of 4
for its upper-side checks.

The x86 image was 89248 bytes and passed the import checks for both
editions of Windows 98. The amd64 image was 79360 bytes and passed its
import check. Guest and physical adapters were outside this reading.
