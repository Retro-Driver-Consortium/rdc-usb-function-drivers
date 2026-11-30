/*
 * rdcuclwm.h - which interface of a bound function a class core is
 * attached to when its WDM front end does not know the number: the first
 * interface of the function's set that a row of the core's table matches,
 * at alternate 0 first, then at non-zero alternates (design record 0029,
 * sections 9.1 and 9.8; questions 630 and 1177). Used by the WDM host (rdcuclwh.c) for
 * RDCUCL_WH_IF_MATCH.
 *
 * Pure: no header of any system, no lock, no allocation; it reads the
 * class table and the function's copy of the descriptors (RdcuClDevInfo)
 * and nothing else. It knows no device kind: what matches is the core's
 * own table (rdcuclen.h, RDCUCL_MATCH).
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUCLWM_H
#define RDCUCLWM_H

#include "rdcuclen.h"

/* The first interface descriptor of info->Config, in the order the
   configuration lists them, at bAlternateSetting 0, whose number is
   in info->InterfaceMask, and that a row of cls->Match matches: each field
   the row's Fields names compared (Class, SubClass and Protocol with the
   interface's bInterfaceClass, bInterfaceSubClass and bInterfaceProtocol,
   USB 2.0 9.6.5; Vendor and Product with the device descriptor's idVendor
   and idProduct, 9.6.1), the others ignored. A table with no rows matches
   every interface of the set. Only if that pass finds nothing, repeat
   for non-zero alternates in configuration order, with the same rules
   and malformed-descriptor boundary (record 0029, section 9.8).
   RDCUCL_OK with *interface_number;
   RDCUCL_E_PARAM: no interface matches, or a descriptor runs past
   ConfigLength or has a bLength under 2 before one is found (nothing past
   such a descriptor is read). Context: any. */
RDCUCL_STATUS RdcuClWmMatch(const RDCUCL_CLASS *cls, const RDCUCL_DEV_INFO *info,
                            ULONG *interface_number);

#endif /* RDCUCLWM_H */
