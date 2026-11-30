/*
 * rdcumsns.c - the slot layer for the storage upper side on Windows NT 3.1
 * to 4.0 (design record 0029, section 11; roadmap task 5.2): rdcumssl.c,
 * included whole and unchanged, with its calls of the unit core renamed
 * to the side's (rdcumsnp.h), which make each on the executor of the
 * instance it names, and its three notices renamed so that the image's
 * notices stay the front end's (rdcumswd.c), which passes them to the
 * side; and the services the slot layer calls, by its own names.
 *
 * Built for NT 3.1 to 4.0 alone: USB_WDM is not defined, so the slot layer
 * is WINUSB 1.4's for those systems (the placeholder medium, removable
 * media kept removable). No kit header: the slot layer's own headers,
 * rdcumssc.h and rdcumssn.h, which it includes in place of the interim
 * seam's usbnt.h (design record 0008, section 19), are its types, and the
 * seam's services the slot layer calls are rdcumssv.c's, by the slot
 * layer's own names. Their form over the seam, defined here when
 * RDCU_ON_CONTRACT was not, was removed with the seam (rdc-usb-core's
 * record 0056, step 11).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#if defined(USB_WDM)
#error the slot layer of the NT side is built for NT 3.1 to 4.0, without USB_WDM
#endif

#define RdcuMsUnitInfo          RdcuMsNtUnitInfo
#define RdcuMsExecute           RdcuMsNtExecute
#define RdcuMsFlush             RdcuMsNtFlush
#define RdcuMsPrepare           RdcuMsNtPrepare
#define RdcuMsRemove            RdcuMsNtRemove
#define RdcuMsSetPoll           RdcuMsNtSetPoll
#define RdcuMsSetAttention      RdcuMsNtSetAttention
#define RdcuMsKeepSense         RdcuMsNtKeepSense
#define RdcuMsUnitWork          RdcuMsNtUnitWork
#define RdcuMsUnitArrived       RdcuMsNsArrived
#define RdcuMsUnitLeft          RdcuMsNsLeft
#define RdcuMsMediumChanged     RdcuMsNsChanged

#include "rdcumssl.c"

#include "rdcumsnp.h"
#include "rdcuclsv.h"
#include "rdcuclut.h"

/* The slot layer's services by its own names (rdcumssn.h; design record
   0008, section 19), rdcumssv.c's, and its setting: every setting the
   slot layer reads (RdcUsbStorageMaxDisks) is its default on this side,
   no installation file writing one yet, and a value read is written by
   one and documented (AGENTS.md; question 659) */
#include "rdcumssv.c"

ULONG RdcuMsSlConfig(const char *Name, ULONG Default)
{
    (void)Name;
    return Default;
}

int RdcuMsNsSlot(RDCUMS_UNIT *Unit)
{
    ULONG i;
    for (i = 0; i < UsbScsiSlotCount; ++i)
        if (Slots[i].Unit == Unit) return (int)i;
    return -1;
}
