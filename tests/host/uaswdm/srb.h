/* srb.h - the SCSI request block for the host test of the UAS WDM front
 * end's small kernel (tests/host/uaswdm/wdm.h): the fields and numbers
 * src/basic/uas/rdcuaspd.c reads, at the values srb.h of the Windows 2000
 * DDK gives them (record 0029, section "What was read"); the layout is not
 * Windows'.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef UASWDM_SRB_H
#define UASWDM_SRB_H

typedef struct _SCSI_REQUEST_BLOCK {
    USHORT Length;
    UCHAR Function, SrbStatus, ScsiStatus, PathId, TargetId, Lun, QueueTag, QueueAction, CdbLength,
          SenseInfoBufferLength;
    ULONG SrbFlags, DataTransferLength, TimeOutValue;
    PVOID DataBuffer, SenseInfoBuffer;
    struct _SCSI_REQUEST_BLOCK *NextSrb;
    UCHAR Cdb[16];
} SCSI_REQUEST_BLOCK, *PSCSI_REQUEST_BLOCK;

#define SRB_FUNCTION_EXECUTE_SCSI 0x00
#define SRB_FUNCTION_CLAIM_DEVICE 0x01
#define SRB_FUNCTION_IO_CONTROL 0x02
#define SRB_FUNCTION_RELEASE_QUEUE 0x04
#define SRB_FUNCTION_RELEASE_DEVICE 0x06
#define SRB_FUNCTION_SHUTDOWN 0x07
#define SRB_FUNCTION_FLUSH 0x08
#define SRB_FUNCTION_ABORT_COMMAND 0x10
#define SRB_FUNCTION_RESET_BUS 0x12
#define SRB_FUNCTION_RESET_DEVICE 0x13
#define SRB_FUNCTION_FLUSH_QUEUE 0x15
#define SRB_FUNCTION_LOCK_QUEUE 0x18
#define SRB_FUNCTION_UNLOCK_QUEUE 0x19

#define SRB_STATUS_PENDING 0x00
#define SRB_STATUS_ABORT_FAILED 0x03
#define SRB_STATUS_REQUEST_FLUSHED 0x16

#define SRB_FLAGS_QUEUE_ACTION_ENABLE 0x00000002UL
#define SRB_FLAGS_DISABLE_AUTOSENSE 0x00000020UL
#define SRB_FLAGS_DATA_IN 0x00000040UL
#define SRB_FLAGS_DATA_OUT 0x00000080UL
#define SRB_FLAGS_BYPASS_LOCKED_QUEUE 0x00080000UL

#endif
