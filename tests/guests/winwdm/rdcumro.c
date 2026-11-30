/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * NT 5 rig probe for the storage driver's virtual SCSI port (record 0068).
 */
#include <windows.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define SCSI_PASS_THROUGH 0x0004D004UL
#define DATA_IN 1
#define DATA_NONE 2

typedef struct {
    USHORT Length;
    UCHAR Status, Path, Target, Lun, CdbLength, SenseLength, Direction;
    ULONG Bytes, Timeout, DataOffset, SenseOffset;
    UCHAR Cdb[16];
} SPT32;

typedef struct {
    SPT32 Spt;
    UCHAR Sense[32];
    UCHAR Data[8192];
} REPLY;

static REPLY Reply;

static ULONG Be32(const UCHAR *data)
{
    return ((ULONG)data[0] << 24) | ((ULONG)data[1] << 16) |
           ((ULONG)data[2] << 8) | data[3];
}

static int ReadCmd(HANDLE port, int target, UCHAR op, UCHAR detail, UCHAR cdbLength,
                   ULONG bytes, int allocationByte, UCHAR allocation)
{
    DWORD got;

    ZeroMemory(&Reply, sizeof(Reply));
    Reply.Spt.Length = sizeof(SPT32);
    Reply.Spt.Target = (UCHAR)target;
    Reply.Spt.CdbLength = cdbLength;
    Reply.Spt.SenseLength = sizeof(Reply.Sense);
    Reply.Spt.Direction = bytes ? DATA_IN : DATA_NONE;
    Reply.Spt.Bytes = bytes;
    Reply.Spt.Timeout = 15;
    Reply.Spt.DataOffset = offsetof(REPLY, Data);
    Reply.Spt.SenseOffset = offsetof(REPLY, Sense);
    Reply.Spt.Cdb[0] = op;
    Reply.Spt.Cdb[1] = detail;
    Reply.Spt.Cdb[allocationByte] = allocation;

    return DeviceIoControl(port, SCSI_PASS_THROUGH, &Reply, sizeof(Reply),
                           &Reply, sizeof(Reply), &got, NULL) &&
           got >= sizeof(SPT32) && Reply.Spt.Status == 0 &&
           Reply.Spt.Bytes <= bytes &&
           (!bytes || got >= offsetof(REPLY, Data) + Reply.Spt.Bytes);
}

static int NoMedium(void)
{
    unsigned int response = Reply.Sense[0] & 0x7f;
    if (Reply.Spt.Status != 2) {
        return 0;
    }
    if (response == 0x70 || response == 0x71) {
        return (Reply.Sense[2] & 15) == 2 && Reply.Sense[12] == 0x3a;
    }
    return (response == 0x72 || response == 0x73) &&
           (Reply.Sense[1] & 15) == 2 && Reply.Sense[2] == 0x3a;
}

static void ReadUnit(HANDLE port, int target)
{
    unsigned int type;
    ULONG last, high = 0, size;
    UCHAR blocks;

    /* rdcumssl.c's SlotInquiry supplies this identity for an empty slot. */
    if (!ReadCmd(port, target, 0x12, 0, 6, 36, 4, 36) || Reply.Spt.Bytes < 36 ||
        (Reply.Data[0] & 0xe0) != 0 ||
        memcmp(Reply.Data + 8, "USB     Removable Disk  1.0 ", 28) == 0) {
        return;
    }
    type = Reply.Data[0] & 31;
    printf("RO inquiry %d %02x\n", target, type);
    if (type != 0 && type != 5) {
        return;
    }
    if (!ReadCmd(port, target, 0x25, 0, 10, 8, 9, 0) || Reply.Spt.Bytes != 8) {
        if (type == 5 && NoMedium()) {
            printf("RO no-medium %d\n", target);
        }
        return;
    }
    last = Be32(Reply.Data);
    size = Be32(Reply.Data + 4);
    if (last == 0xffffffffUL) {
        if (!ReadCmd(port, target, 0x9e, 0x10, 16, 32, 13, 32) || Reply.Spt.Bytes < 12) {
            return;
        }
        high = Be32(Reply.Data);
        last = Be32(Reply.Data + 4);
        size = Be32(Reply.Data + 8);
    }
    printf("RO capacity %d %08lx%08lx %lu\n", target, high, last, size);

    blocks = (UCHAR)((last || high) ? 2 : 1);
    if (size && size <= sizeof(Reply.Data) / blocks &&
        ReadCmd(port, target, 0x28, 0, 10, size * blocks, 8, blocks) &&
        Reply.Spt.Bytes == size * blocks) {
        printf("RO read %d %u %lu\n", target, (unsigned int)blocks, Reply.Spt.Bytes);
    }
    if (type == 5 && ReadCmd(port, target, 0x43, 0, 10, 64, 8, 64) &&
        Reply.Spt.Bytes >= 4) {
        printf("RO toc %d %u %u %lu\n", target, (unsigned int)Reply.Data[2],
               (unsigned int)Reply.Data[3], Reply.Spt.Bytes);
    }
}

int main(void)
{
    HANDLE port;
    int target;

    /* The buffered IOCTL requires both access rights. Each CDB is a read
       and the probe driver checks it again before dispatch. */
    port = CreateFileA("\\\\.\\RdcMsProbe0:", GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (port == INVALID_HANDLE_VALUE) {
        return 1;
    }
    for (target = 0; target < 2; target++) {
        ReadUnit(port, target);
    }
    CloseHandle(port);
    return 0;
}
