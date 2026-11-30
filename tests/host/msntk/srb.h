/* srb.h - the SCSI request block of the test's small kernel
 * (tests/host/msntk/ntddk.h): the fields src/basic/storage/rdcumsnp.c
 * reads and writes, with the function, status and flag values of the
 * Windows 2000 DDK's srb.h as facts (the values rdcumsfs.h states). Not
 * the kit's header and no text of it; the layout is not Windows'.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef MSNTK_SRB_H
#define MSNTK_SRB_H

typedef struct _SCSI_REQUEST_BLOCK {
    USHORT Length;
    UCHAR Function;
    UCHAR SrbStatus;
    UCHAR ScsiStatus;
    UCHAR PathId;
    UCHAR TargetId;
    UCHAR Lun;
    UCHAR QueueTag;
    UCHAR QueueAction;
    UCHAR CdbLength;
    UCHAR SenseInfoBufferLength;
    ULONG SrbFlags;
    ULONG DataTransferLength;
    ULONG TimeOutValue;
    PVOID DataBuffer;
    PVOID SenseInfoBuffer;
    UCHAR Cdb[16];
} SCSI_REQUEST_BLOCK, *PSCSI_REQUEST_BLOCK;

#define SRB_FUNCTION_EXECUTE_SCSI       0x00
#define SRB_FUNCTION_CLAIM_DEVICE       0x01
#define SRB_FUNCTION_IO_CONTROL         0x02
#define SRB_FUNCTION_RECEIVE_EVENT      0x03
#define SRB_FUNCTION_RELEASE_QUEUE      0x04
#define SRB_FUNCTION_ATTACH_DEVICE      0x05
#define SRB_FUNCTION_RELEASE_DEVICE     0x06
#define SRB_FUNCTION_SHUTDOWN           0x07
#define SRB_FUNCTION_FLUSH              0x08
#define SRB_FUNCTION_ABORT_COMMAND      0x10
#define SRB_FUNCTION_RELEASE_RECOVERY   0x11
#define SRB_FUNCTION_RESET_BUS          0x12
#define SRB_FUNCTION_RESET_DEVICE       0x13
#define SRB_FUNCTION_TERMINATE_IO       0x14
#define SRB_FUNCTION_FLUSH_QUEUE        0x15
#define SRB_FUNCTION_REMOVE_DEVICE      0x16

#define SRB_STATUS_PENDING              0x00
#define SRB_STATUS_SUCCESS              0x01
#define SRB_STATUS_ABORTED              0x02
#define SRB_STATUS_ERROR                0x04
#define SRB_STATUS_BUSY                 0x05
#define SRB_STATUS_INVALID_REQUEST      0x06
#define SRB_STATUS_NO_DEVICE            0x08
#define SRB_STATUS_TIMEOUT              0x09
#define SRB_STATUS_SELECTION_TIMEOUT    0x0A
#define SRB_STATUS_DATA_OVERRUN         0x12
#define SRB_STATUS_AUTOSENSE_VALID      0x80

#define SRB_FLAGS_DISABLE_AUTOSENSE     0x00000020
#define SRB_FLAGS_DATA_IN               0x00000040
#define SRB_FLAGS_DATA_OUT              0x00000080

#endif
