# 0093. UAS speed on Windows 98 SE and ME: what xHCI98's path does

Roadmap task 5.9 (rdc-usb-windows 0.1.4.0), issue 0079. This record is
the first step the maintainers decided (maintainers: "xHCI98 first, then
reuse (Recommended)"): xHCI98 3.6.0.0's UAS path read, read-only, before
any of this repository's speed work is taken over. Nothing of xHCI98 was
changed or copied. xHCI98: files named below are in its `src/uas`,
`src/xhci_xfer.c` and `docs/contributing/design/13-superspeed-hcd.md`.

## What xHCI98 does on Windows 98 SE and ME

1. **It is not a native IOS side.** `xhciuas.sys` is an ordinary NTKERN
   function driver above the bus. It builds one PDO per logical unit and
   Microsoft's own (NUSB's) mapping layer, `USBNTMAP.SYS` with
   `USBMPHLP.PDR` and IOS, sits above that (`uas.h`, "The stack"). IOS,
   the mapper and the disk class driver do the splitting of a program's
   request. xHCI98 never owns IOS, a scatter list or a payload.
2. **Command size is 64 KiB there too.** The adapter descriptor's
   `MaximumTransferLength` is 64 KiB until the bus answers, and on 98 SE
   and ME "nothing larger than 64 KiB is sent whatever it says
   (USBNTMAP)" (`uas_pdo.c`, `uasReadLimit`; record 13, section 16). So
   its 200 MB/s and more (about 0.33 ms a request) is reached with 64 KiB
   commands, not larger ones. Its published ATTO figures are 512 KB and
   larger transfers, direct I/O, 196 to 221 MB/s (README).
3. **No copy of the payload.** `UasDataMdl` makes a partial MDL over the
   caller's MDL (`IoBuildPartialMdl`) and the URB carries it as
   `TransferBufferMDL` (`uas_xport.c`). The bus turns the MDL's pages
   into TRBs, cutting only at the controller's boundaries
   (`xhci_xfer.c`, the emit loop). There is no bounce buffer, no pool
   allocation of the payload and no second copy in either direction.
4. **Queueing is the transport's, not a worker's.** A SuperSpeed UAS
   device runs up to the granted stream count of commands in flight, the
   command's tag being the stream id (`uas_streams.h`); High Speed
   (streamless) runs one. `uasPump` starts queued requests from whatever
   context the request arrives in or a command finishes in, at
   DISPATCH_LEVEL or below; no thread is scheduled in the path. Whether
   IOS and `USBNTMAP.SYS` ever hand it more than one 64 KiB command at a
   time on 98 SE was not found in its records: it keeps a depth histogram
   (`DepthHist`, `ActiveMax`) but no 98 reading of it is written down.
   This record does not claim xHCI98 runs deeper than one there.
5. **Per-request fixed work is small.** Per command: one slot (tag),
   one partial MDL, one command IU, no allocation of data memory, one
   spin lock per FDO that is never held across a call out. xHCI98's cost
   is bus time plus that.

## What this implies for this repository

| | xHCI98 on 98 SE and ME | this repository, 0.1.3.0 |
| --- | --- | --- |
| Where it sits | NTKERN driver under NUSB's mapper and IOS | own IOS side (PDR) and NTKERN bridge |
| Command size | 64 KiB (mapper) | 63 KiB to 64 KiB pieces of IOS's request |
| Payload | caller's pages mapped by the bus, zero copy | two copies (IOS buffer to side block to bridge DMA block) |
| Submission | from the arrival or completion context | from the calldown DPC, bounded turns, a nominal 1 ms continuation delay when a turn ends on a budget |
| In flight | stream count (SuperSpeed) | one |

Larger requests are therefore not what gives xHCI98 its speed; per
request cost and the gap between one command's completion and the next
command's submission are. The own-IOS side's two payload copies of 64 KiB
and any timer-paced continuation between commands are the candidates the
readings of task 5.9 have to separate (`wt/uasme-speed`'s `iotr phase` and
`iotr wait` counters measure exactly these: engine completion to next
submit, copies, calldown-to-callback). The 0075 safety argument (no worker
thread in the hot path; submission and completion from the calldown DPC;
bounded batches; the IOS deadline stamped at publication) is kept.

## Not established

- Real-hardware time per request of either driver: the 0.33 ms and 0.8 ms
  are the maintainers' reading of traces; this record read code only.
- Whether depth above one is reachable through IOS on 98 SE and ME.
