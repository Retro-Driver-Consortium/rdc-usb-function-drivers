/* ntddscsi.h - the SCSI port's device controls in the test's small kernel
 * (tests/host/msntk/ntddk.h): the requests and structures
 * src/basic/storage/rdcumsnp.c answers, the control codes with the values
 * of the Windows 2000 DDK's ntddscsi.h as facts (CTL_CODE of
 * FILE_DEVICE_CONTROLLER, 0401h to 0407h, METHOD_BUFFERED). Not the kit's
 * header and no text of it; the layouts are not Windows'.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef MSNTK_NTDDSCSI_H
#define MSNTK_NTDDSCSI_H

#define IOCTL_SCSI_PASS_THROUGH         0x0004D004UL
#define IOCTL_SCSI_MINIPORT             0x0004D008UL
#define IOCTL_SCSI_GET_INQUIRY_DATA     0x0004100CUL
#define IOCTL_SCSI_GET_CAPABILITIES     0x00041010UL
#define IOCTL_SCSI_PASS_THROUGH_DIRECT  0x0004D014UL
#define IOCTL_SCSI_GET_ADDRESS          0x00041018UL
#define IOCTL_SCSI_RESCAN_BUS           0x0004101CUL

#define SCSI_IOCTL_DATA_OUT             0
#define SCSI_IOCTL_DATA_IN              1
#define SCSI_IOCTL_DATA_UNSPECIFIED     2

typedef struct _IO_SCSI_CAPABILITIES {
    ULONG Length;
    ULONG MaximumTransferLength;
    ULONG MaximumPhysicalPages;
    ULONG SupportedAsynchronousEvents;
    ULONG AlignmentMask;
    BOOLEAN TaggedQueuing;
    BOOLEAN AdapterScansDown;
    BOOLEAN AdapterUsesPio;
} IO_SCSI_CAPABILITIES, *PIO_SCSI_CAPABILITIES;

typedef struct _SCSI_BUS_DATA {
    UCHAR NumberOfLogicalUnits;
    UCHAR InitiatorBusId;
    ULONG InquiryDataOffset;
} SCSI_BUS_DATA;

typedef struct _SCSI_ADAPTER_BUS_INFO {
    UCHAR NumberOfBuses;
    SCSI_BUS_DATA BusData[1];
} SCSI_ADAPTER_BUS_INFO, *PSCSI_ADAPTER_BUS_INFO;

typedef struct _SCSI_INQUIRY_DATA {
    UCHAR PathId;
    UCHAR TargetId;
    UCHAR Lun;
    BOOLEAN DeviceClaimed;
    ULONG InquiryDataLength;
    ULONG NextInquiryDataOffset;
    UCHAR InquiryData[1];
} SCSI_INQUIRY_DATA, *PSCSI_INQUIRY_DATA;

typedef struct _SCSI_ADDRESS {
    ULONG Length;
    UCHAR PortNumber;
    UCHAR PathId;
    UCHAR TargetId;
    UCHAR Lun;
} SCSI_ADDRESS, *PSCSI_ADDRESS;

typedef struct _SCSI_PASS_THROUGH {
    USHORT Length;
    UCHAR ScsiStatus;
    UCHAR PathId;
    UCHAR TargetId;
    UCHAR Lun;
    UCHAR CdbLength;
    UCHAR SenseInfoLength;
    UCHAR DataIn;
    ULONG DataTransferLength;
    ULONG TimeOutValue;
    ULONG_PTR DataBufferOffset;
    ULONG SenseInfoOffset;
    UCHAR Cdb[16];
} SCSI_PASS_THROUGH, *PSCSI_PASS_THROUGH;

#endif
