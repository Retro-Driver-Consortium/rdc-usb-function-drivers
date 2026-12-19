# The serial core: defects of the arrived code

Found by reading usb-wdm-free's `usbcom` at commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b` as it arrived (record 0013, section 15.4, S2 and S3; roadmap question 373). Nothing was run to show either on a device; no field report is known.

- **An XON limit of 0 never sends XON.** `AcRxGet` (`acmcore.c` 556; `src/class/serial/rdcusrac.c`) owes the XON when the receive queue's count is below `XonLim`. With `XonLim` 0 that is never so, and a sender stopped by an XOFF of ours stays stopped. WINUSB 1.4-pre does not solve it: it has no XON and XOFF of its own for a port whose chip has none (`serchip.h`, `sc_set_flow`; `ntserial.c` 1101-1106). State: fixed in `src/class/serial/rdcusrac.c` (record 0013, section 16.3): an empty queue owes the XON; the rule for a queue of exactly the limit not read in the 98 DDK's and NT's documents.
- **A CDC-ACM notification as long as its endpoint's packet is not delivered when it comes.** `ucio.c` (495-500, in the candidate) reads the interrupt endpoint with a 64-byte transfer, but a PL2303's with one packet. A `SERIAL_STATE` of 10 bytes on an endpoint of 10 ends with no short packet, so the transfer waits for more, and the seventh packet does not fit in what is left of it. WINUSB 1.4-pre solves it in part: one packet a transfer (`ntserial.c` 524, `userial.c` 492), but a notification split over two packets of an 8-byte endpoint is then dropped (`serchip.h`, `sc_int_status`), which the arrived code reads. State: fixed in `src/class/serial/rdcusrpt.c` (record 0013, section 16.3): one packet a transfer, a notification's packets joined; read on the fake lower edge with endpoints of 8, 10, 16 and 64 bytes, on no device.
- **No room for a state.** `AcChipRx` (`chipcore.c` 763-766; S9) given `max` 0 on an FTDI reads and writes the state before the first. No caller does. WINUSB 1.4-pre is not affected: `sc_rx_strip` keeps no list. State: fixed in `src/manufacturer/serial/ftdi/rdcusrft.c`, with its vector in `tests/host/rdcusrth.c`.

- **CP210x receive errors and breaks (S5).** The existing modem poll now also
  reads the 19-byte communication status response (request 10h). Its first
  word supplies break, framing, parity, and UART and queue overrun flags.
  The engine reports those flags with modem state through the serial-state
  callback. This word provides aggregate errors and does not identify affected
  bytes. A failed response or one shorter than four bytes supplies no error
  flags. The fake device was read with all five bits set and the pure vectors
  include an answer shorter than the error word.
  No physical adapter was read for this correction.
