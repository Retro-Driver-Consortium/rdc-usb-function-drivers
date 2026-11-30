# src/include

The class-driver contract: what a core asks of the layer below and of its host, and the calls made into a core (design record 0002, proposed). This folder also holds the Windows 98 SE and ME boot storage ABI (record 0049, section 14).

**A draft.** Record 0002 is agreed under the maintainers' blanket decision (maintainers: "Existing and future"), and roadmap questions 14 (the shape of the lower edge), 17 (compilers and widths), 18 (where host tests live) and 19 (how the cores wait) are answered, the maintainers' answers recorded in the roadmap and in record 0002, section 7. The three headers carry one draft mark, `RDCUCL_CONTRACT_DRAFT` in `rdcuclle.h`, until the lower edge's draft 0.2 (record 0008, section 6) and the first proof of the contract (roadmap task 2.4) (roadmap question 140, decided under the maintainers' standing instruction, pending an independent review); while it stands they may change without counting as a change of the contract. No core includes these headers yet.

| File | Holds |
|---|---|
| `rdcumsbl.h` | The x86 boot storage link, PDO identity and preflight descriptor |
| `rdcutypes.h` | This repository's base types, shared with hosts that build both repositories (record 0051) |
| `rdcuclle.h` | The lower edge, draft 0.3: the device and pipe operations, the transfer, and the stream operations beside them (roadmap question 38), as record 0002, section 10, lists them, with record 0008, section 6's items but its second (roadmap question 190) and the cancel of one transfer, `RdcuClXferCancel` (record 0012, section 4.4; roadmap questions 120 and 192), and the interval of an interrupt endpoint (record 0016, section 6, step 1; roadmap questions 305 and 410). Defined by an adapter: over the bus driver's URBs in a WDM front end (record 0002, section 9) |
| `rdcuclsv.h` | The beside edge: the host's services (memory, transfer memory, the instance's lock, the clock and stall, the waits and events, the wake of the work entry, the deferred entry at a time, a setting by index, the log), with the instance's handle, as record 0002, section 11, lists them (roadmap questions 135 to 137 and 141). Defined by the host a core is built into |
| `rdcuclen.h` | The entries into a core: one constant class table for each core with its match rows, its settings and its entries, and the work entry's result (record 0002, section 11; roadmap questions 138 and 139). Defined by each core, called by its host |

The base types are this repository's `rdcutypes.h`, copied from rdc-usb-core and kept equal for hosts that build both (record 0051).

Tested on the build host by `tests/host/rdcucltl.c` on the fake lower edge `tests/host/rdcuclfl.c` (`docs/testing/contract-lower-edge.md`), and by `tests/host/rdcuclth.c` on the fake host `tests/host/rdcuclfh.c` (`docs/testing/contract-beside-edge.md`), both by `scripts/test-contract.ps1`.
