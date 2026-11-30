/*
 * Windows 9x IOS DCB and request layouts shared by the two storage images.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUMSIL_H
#define RDCUMSIL_H

#include "rdcutypes.h"

#pragma pack(push, 1)
typedef struct IvCd {               /* DCB_cd_entry */
    void  *IoAddress;
    ULONG  Flags;
    ULONG  Ddb;
    ULONG  Next;
    USHORT ExpanOff;
    UCHAR  LayerFlags;
    UCHAR  Lgn;
} IV_CD;
typedef struct IvDcb {              /* DCB: DCB_COMMON, the physical fields, DCB_BLOCKDEV */
    ULONG  PhysicalDcb, ExpansionLength, PtrCd, NextDcb, NextLogicalDcb;
    UCHAR  DriveLttrEquiv, UnitNumber;
    USHORT TsdFlags;
    ULONG  VrpPtr, DmdFlags, DeviceFlags, DeviceFlags2, PartitionStart, TrackTablePtr, BdsPtr, Rsv1, Rsv2;
    UCHAR  ApparentBlkShift, PartitionType;
    USHORT Sig;
    UCHAR  DeviceType;
    ULONG  ExclusiveVm;
    UCHAR  DiskBpbFlags, CAssoc, SstorHost;
    USHORT UserDrvlet, Rsv3;
    ULONG  Rsv4;                    /* end of DCB_COMMON, 80 bytes (DCB.INC) */
    ULONG  MaxXferLen;
    ULONG  ActualSectorCnt[2];
    ULONG  ActualBlkSize, ActualHeadCnt, ActualCylCnt, ActualSpt;
    ULONG  NextDdbDcb, DevNode;
    UCHAR  BusType, BusNumber, QueueFreeze, MaxSgElements, IoPendCount, LockCount;
    USHORT ScsiVsdFlags;
    UCHAR  ScsiTargetId, ScsiLun, ScsiHba, MaxSenseDataLen;
    USHORT SrbExtSize;
    UCHAR  InquiryFlags[8];
    char   VendorId[8], ProductId[16], RevLevel[4], PortName[8];
    UCHAR  CurrentUnit;
    ULONG  BlockedIop, VolUnlockTimer;
    UCHAR  AccessTimer, VolFlags, QAlgo, UnitOnCtl;
    ULONG  PortSpecific, SpindownTimer;
    ULONG  BddNext;                 /* DCB_BLOCKDEV */
    UCHAR  BddMajor, BddMinor, BddSubtype, BddInt13;
    ULONG  BddFlags, BddNamePtr;
    ULONG  ApparentSectorCnt[2];
    ULONG  ApparentBlkSize, ApparentHeadCnt, ApparentCylCnt, ApparentSpt;
    ULONG  BddSyncCmdProc, BddCommandProc, BddHwIntProc;
    ULONG  BdpQueueAsc, BdpQueueDesc, BdpCurrentFlags, BdpInt13ParamPtr, BdpCurrentCommand;
    ULONG  BdpCurrentPosition[2];
    ULONG  BdpReserved[5];
    ULONG  FastdiskBdd;
} IV_DCB;
typedef struct IvIor {
    ULONG  Next;
    USHORT Func, Status;
    ULONG  Flags, Callback, StartAddr[2], XferCount, BufferPtr, PrivateClient, PrivateIos, PrivatePort;
    ULONG  RequestorUsage[5];
    ULONG  ReqReqHandle, ReqVolHandle, SgdLinPhys;
    UCHAR  NumSgds, VolDesigntr;
    USHORT IosPrivate1;
    ULONG  Rsv[2];
} IV_IOR;
typedef struct IvIop {
    ULONG  Physical, PhysicalDcb, OriginalDcb;
    USHORT Timer, TimerOrig;
    ULONG  CalldownPtr, CallbackPtr, VoltrkPrivate, ThreadHandle, Srb, Rsv[2];
    ULONG  CallbackTable[12];
    UCHAR  FormatHead, FormatXferRate;
    USHORT FormatTrack;
    ULONG  FormatNumSectors;
    IV_IOR Ior;
} IV_IOP;
#pragma pack(pop)

#endif
