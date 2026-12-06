/* ntdddisk.h - the disk class control used by the NT storage host test.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef MSNTK_NTDDDISK_H
#define MSNTK_NTDDDISK_H

/* Disk device type, read access, function 0206h, method buffered. */
#define IOCTL_DISK_FIND_NEW_DEVICES 0x00074818UL

#define IOCTL_DISK_GET_DRIVE_GEOMETRY 0x00070000UL
#define IOCTL_DISK_GET_DRIVE_LAYOUT 0x0007400CUL
#define IOCTL_DISK_GET_PARTITION_INFO 0x00074004UL
#define PARTITION_ENTRY_UNUSED 0x00
#define PARTITION_FAT_12 0x01
#define PARTITION_FAT_16 0x04
#define PARTITION_HUGE   0x06
#define PARTITION_IFS    0x07
#define IsContainerPartition(Type) ((Type) == 0x05 || (Type) == 0x0F)

typedef struct {
    LARGE_INTEGER Cylinders;
    ULONG MediaType, TracksPerCylinder, SectorsPerTrack, BytesPerSector;
} DISK_GEOMETRY;

typedef struct {
    LARGE_INTEGER StartingOffset, PartitionLength;
    ULONG HiddenSectors, PartitionNumber;
    UCHAR PartitionType;
    BOOLEAN BootIndicator, RecognizedPartition, RewritePartition;
} PARTITION_INFORMATION, *PPARTITION_INFORMATION;

typedef struct {
    ULONG PartitionCount, Signature;
    PARTITION_INFORMATION PartitionEntry[1];
} DRIVE_LAYOUT_INFORMATION, *PDRIVE_LAYOUT_INFORMATION;

#endif
