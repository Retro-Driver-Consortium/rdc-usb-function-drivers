/* ntddscsi.h - the SCSI address for the host test of the UAS WDM front
 * end's small kernel (tests/host/uaswdm/wdm.h), by its documented meaning;
 * the layout is not Windows'.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef UASWDM_NTDDSCSI_H
#define UASWDM_NTDDSCSI_H

#define IOCTL_SCSI_GET_ADDRESS 0x00041018UL
#define IOCTL_SCSI_PASS_THROUGH 0x0004D004UL
#define IOCTL_SCSI_MINIPORT 0x0004D008UL
#define IOCTL_SCSI_PASS_THROUGH_DIRECT 0x0004D014UL

typedef struct { ULONG Length; UCHAR PortNumber, PathId, TargetId, Lun; } SCSI_ADDRESS, *PSCSI_ADDRESS;

#endif
