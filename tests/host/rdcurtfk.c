/*
 * rdcurtfk.c - the fake Realtek USB card reader and the small contract
 * under it (rdcurtfk.h says what it models). The register numbers and
 * values are those rdcurtsx.c names (its source, WINUSB 1.4-pre's
 * rtsxusb.c, takes them from the reader's programming model); the SD
 * commands and their answers are the SD Physical Layer Simplified
 * Specification's (its sections 4.7 and 5: the commands, the card status,
 * the OCR, CID and CSD registers, CMD6's switch status).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcurtfk.h"

struct FakeRtState FakeRt;

struct RdcuClDev { int Unused; };
struct RdcuClHost { int Unused; };
struct RdcuClPipe { int InUse; UCHAR Address; };

static struct RdcuClDev FakeDevice;
static struct RdcuClHost FakeHostObj;
RDCUCL_DEV *FakeRtDev = &FakeDevice;
RDCUCL_HOST *FakeRtHost = &FakeHostObj;
static struct RdcuClPipe Pipes[4];

/* registers (rdcurtsx.c) */
#define R_CFG_MODE_1        0xFC0F
#define R_CARD_SHARE_MODE   0xFD51
#define R_CARD_EXIST        0xFD6F
#define R_OCPSTAT           0xFD83
#define R_SD_CFG2           0xFDA1
#define R_SD_STAT1          0xFDA3
#define R_SD_CMD0           0xFDA9
#define R_SD_BYTE_CNT_L     0xFDAF
#define R_SD_BYTE_CNT_H     0xFDB0
#define R_SD_BLOCK_CNT_L    0xFDB1
#define R_SD_BLOCK_CNT_H    0xFDB2
#define R_SD_TRANSFER       0xFDB3
#define R_MC_DMA_TC0        0xFF11
#define R_PPBUF             0xFA00

static const UCHAR Config[32] = {
    9, 2, 32, 0, 1, 1, 0, 0x80, 50,
    9, 4, 0, 0, 2, 0xFF, 0x06, 0x50, 0,
    7, 5, 0x02, 2, 0x00, 0x02, 0,
    7, 5, 0x81, 2, 0x00, 0x02, 0
};

static UCHAR RspBuf[1024];
static ULONG RspLen;

/* ------------------------------------------------------------------ */
/* the card                                                             */
/* ------------------------------------------------------------------ */

UCHAR FakeRtByte(ULONG lba, ULONG i)
{
    ULONG k;
    for (k = 0; k < FakeRt.WrittenCount; k++) {
        if (FakeRt.WrittenLba[k] == lba) {
            return FakeRt.Written[k][i];
        }
    }
    return (UCHAR)((lba * 7UL + (lba >> 8) * 13UL + i + FakeRt.Ident) & 0xFF);
}

static void CardWrite(ULONG lba, const UCHAR *data)
{
    ULONG k;
    for (k = 0; k < FakeRt.WrittenCount; k++) {
        if (FakeRt.WrittenLba[k] == lba) {
            memcpy(FakeRt.Written[k], data, 512);
            return;
        }
    }
    if (FakeRt.WrittenCount < FAKE_RT_WRITTEN) {
        FakeRt.WrittenLba[FakeRt.WrittenCount] = lba;
        memcpy(FakeRt.Written[FakeRt.WrittenCount], data, 512);
        FakeRt.WrittenCount++;
    }
}

/* bits [hi:lo] of a 128 bit register held MSB first in 16 bytes */
static void SetBits(UCHAR *r, int hi, int lo, ULONG v)
{
    int b;
    for (b = lo; b <= hi; b++) {
        int byte = 15 - b / 8, bit = b % 8;
        if ((v >> (b - lo)) & 1) {
            r[byte] = (UCHAR)(r[byte] | (1 << bit));
        } else {
            r[byte] = (UCHAR)(r[byte] & ~(1 << bit));
        }
    }
}

#define ST_READY_FOR_DATA   (1UL << 8)
#define ST_TRAN             (4UL << 9)
#define ST_APP_CMD          (1UL << 5)

/* One command: 0 answered (resp, or r2 for R2, or data for CMD6), -1 no
   answer (no card, or a command the card does not know). */
static int CardCommand(UCHAR cmd, ULONG arg, ULONG *resp, UCHAR *r2, UCHAR *data)
{
    int app = FakeRt.AppCmd;

    FakeRt.AppCmd = 0;
    *resp = 0;
    if (!FakeRt.Present) {
        return -1;
    }
    switch (cmd) {
    case 0:
        FakeRt.Selected = 0;
        FakeRt.Acmd41 = 0;
        return 0;
    case 8:
        if ((arg & 0xFFF) != 0x1AA) {
            return -1;
        }
        *resp = 0x1AA;
        return 0;
    case 55:
        FakeRt.AppCmd = 1;
        *resp = ST_APP_CMD;
        return 0;
    case 41:
        if (!app) {
            return -1;
        }
        FakeRt.Acmd41++;
        *resp = 0x00FF8000UL | (FakeRt.HighCap ? 0x40000000UL : 0);
        if (FakeRt.Acmd41 > FakeRt.BusyPolls) {
            *resp |= 0x80000000UL;
        }
        return 0;
    case 2:
        memset(r2, 0, 16);
        r2[0] = 0x03;
        r2[1] = 'R'; r2[2] = 'D';
        r2[3] = 'F'; r2[4] = 'A'; r2[5] = 'K'; r2[6] = 'E'; r2[7] = FakeRt.Ident;
        FakeRt.Inits++;
        return 0;
    case 3:
        FakeRt.Rca = 0x1234;
        *resp = FakeRt.Rca << 16;
        return 0;
    case 9:
        memset(r2, 0, 16);
        if (FakeRt.HighCap) {
            SetBits(r2, 127, 126, 1);
            SetBits(r2, 69, 48, FakeRt.CSize);
        } else {
            /* CSD 1.0: (C_SIZE + 1) << (C_SIZE_MULT + 2) blocks of 2^READ_BL_LEN bytes */
            SetBits(r2, 83, 80, 9);
            SetBits(r2, 73, 62, FakeRt.CSize);
            SetBits(r2, 49, 47, 7);
        }
        return 0;
    case 7:
        FakeRt.Selected = (arg >> 16) == FakeRt.Rca;
        *resp = ST_READY_FOR_DATA;
        return 0;
    case 16:
    case 42:
        *resp = ST_READY_FOR_DATA | ST_TRAN;
        return 0;
    case 6:
        if (app) {
            *resp = ST_READY_FOR_DATA | ST_TRAN;    /* ACMD6: the bus width */
            return 0;
        }
        memset(data, 0, 64);
        data[13] = 0x02;                            /* high speed supported */
        if (arg & 0x80000000UL) {
            data[16] = 0x01;                        /* switched to it */
        }
        *resp = ST_READY_FOR_DATA | ST_TRAN;
        return 0;
    case 13:
        *resp = ST_READY_FOR_DATA | ST_TRAN;
        return 0;
    case 12:
        FakeRt.Cmd12s++;
        *resp = ST_READY_FOR_DATA | ST_TRAN;
        return 0;
    case 17: case 18: case 24: case 25:
        if (!FakeRt.Selected) {
            return -1;
        }
        FakeRt.DataLba = FakeRt.HighCap ? arg : arg / 512;
        FakeRt.DataWrite = (cmd == 24 || cmd == 25);
        if (FakeRt.DataWrite) {
            FakeRt.WriteCmds++;
        } else {
            FakeRt.ReadCmds++;
        }
        *resp = ST_READY_FOR_DATA | ST_TRAN;
        return 0;
    default:
        return -1;
    }
}

/* ------------------------------------------------------------------ */
/* the reader                                                           */
/* ------------------------------------------------------------------ */

static UCHAR ReadReg(ULONG reg)
{
    if (reg == R_CARD_EXIST) {
        FakeRt.StatusReads++;
        return (UCHAR)((FakeRt.Present ? 0x04 : 0) | (FakeRt.Present && FakeRt.WriteProtect ? 0x20 : 0));
    }
    if (reg == R_OCPSTAT) {
        return 0;
    }
    return FakeRt.Regs[reg & 0xFFFF];
}

/* SD_TRANSFER written with its start bit: the transfer it names, run now */
static void Transfer(UCHAR mode)
{
    UCHAR cmd = (UCHAR)(FakeRt.Regs[R_SD_CMD0] & 0x3F);
    ULONG arg = ((ULONG)FakeRt.Regs[R_SD_CMD0 + 1] << 24) | ((ULONG)FakeRt.Regs[R_SD_CMD0 + 2] << 16) |
                ((ULONG)FakeRt.Regs[R_SD_CMD0 + 3] << 8) | FakeRt.Regs[R_SD_CMD0 + 4];
    ULONG resp = 0;
    UCHAR r2[16], data[64];
    int st, i;

    FakeRt.Regs[R_SD_STAT1] = 0;
    switch (mode & 0x0F) {
    case 0x08:                                      /* SD_TM_CMD_RSP */
        st = CardCommand(cmd, arg, &resp, r2, data);
        if (st != 0) {
            FakeRt.Regs[R_SD_TRANSFER] = 0x40 | 0x20 | 0x10;
            return;
        }
        if (FakeRt.Regs[R_SD_CFG2] == 0x02) {       /* R2 */
            FakeRt.Regs[R_PPBUF] = 0x3F;
            for (i = 0; i < 15; i++) {
                FakeRt.Regs[R_PPBUF + 1 + i] = r2[i];
            }
        } else {
            FakeRt.Regs[R_SD_CMD0] = (UCHAR)(FakeRt.Regs[R_SD_CFG2] == 0x05 ? 0x3F : cmd);
            FakeRt.Regs[R_SD_CMD0 + 1] = (UCHAR)(resp >> 24);
            FakeRt.Regs[R_SD_CMD0 + 2] = (UCHAR)(resp >> 16);
            FakeRt.Regs[R_SD_CMD0 + 3] = (UCHAR)(resp >> 8);
            FakeRt.Regs[R_SD_CMD0 + 4] = (UCHAR)resp;
        }
        FakeRt.Regs[R_SD_TRANSFER] = 0x40 | 0x20;
        return;
    case 0x0C: {                                    /* SD_TM_NORMAL_READ: a short block */
        ULONG cnt = FakeRt.Regs[R_SD_BYTE_CNT_L] | ((ULONG)FakeRt.Regs[R_SD_BYTE_CNT_H] << 8);
        st = CardCommand(cmd, arg, &resp, r2, data);
        if (st != 0 || cnt > 64) {
            FakeRt.Regs[R_SD_TRANSFER] = 0x40 | 0x10;
            return;
        }
        for (i = 0; i < (int)cnt; i++) {
            FakeRt.Regs[R_PPBUF + i] = data[i];
        }
        FakeRt.Regs[R_SD_CMD0 + 1] = (UCHAR)(resp >> 24);
        FakeRt.Regs[R_SD_CMD0 + 2] = (UCHAR)(resp >> 16);
        FakeRt.Regs[R_SD_CMD0 + 3] = (UCHAR)(resp >> 8);
        FakeRt.Regs[R_SD_CMD0 + 4] = (UCHAR)resp;
        FakeRt.Regs[R_SD_TRANSFER] = 0x40 | 0x20;
        return;
    }
    case 0x05:                                      /* SD_TM_AUTO_READ_3 */
    case 0x01: {                                    /* SD_TM_AUTO_WRITE_3 */
        ULONG blocks = FakeRt.Regs[R_SD_BLOCK_CNT_L] | ((ULONG)FakeRt.Regs[R_SD_BLOCK_CNT_H] << 8);
        FakeRt.LastMultiBlocks = blocks;
        if (blocks > FakeRt.MaxMultiBlocks) {
            FakeRt.MaxMultiBlocks = blocks;
        }
        FakeRt.DataBlocks = blocks;
        FakeRt.DataPending = 1;
        FakeRt.Regs[R_SD_TRANSFER] = (UCHAR)(FakeRt.Present ? 0x40 : 0x40 | 0x10);
        return;
    }
    default:
        FakeRt.Regs[R_SD_TRANSFER] = 0x40 | 0x10;
        return;
    }
}

static void WriteReg(ULONG reg, UCHAR mask, UCHAR data)
{
    reg &= 0xFFFF;
    FakeRt.Regs[reg] = (UCHAR)((FakeRt.Regs[reg] & ~mask) | (data & mask));
    if (reg == R_SD_TRANSFER && (data & mask & 0x80)) {
        Transfer(data);
    }
}

static void Packet(const UCHAR *p, ULONG len)
{
    ULONG n, i;

    if (len < 8 || p[0] != 'R' || p[1] != 'T' || p[2] != 'C' || p[3] != 'R') {
        return;
    }
    FakeRt.Packets++;
    RspLen = 0;
    if (p[4] == 1) {                                /* SEQ_READ */
        ULONG addr = ((ULONG)p[8] << 8) | p[9];
        n = ((ULONG)p[5] << 8) | p[6];
        for (i = 0; i < n && RspLen < sizeof(RspBuf); i++) {
            RspBuf[RspLen++] = ReadReg(addr + i);
        }
        return;
    }
    if (p[4] != 0) {
        return;
    }
    n = ((ULONG)p[5] << 8) | p[6];
    for (i = 0; i < n && 8 + i * 4 + 3 < len; i++) {
        const UCHAR *c = p + 8 + i * 4;
        ULONG reg = ((ULONG)(c[0] & 0x3F) << 8) | c[1];
        UCHAR type = (UCHAR)(c[0] >> 6);
        reg |= 0xC000;                              /* the register space's top bits */
        if (type == 1) {
            WriteReg(reg, c[2], c[3]);
        } else if (RspLen < sizeof(RspBuf)) {
            RspBuf[RspLen++] = ReadReg(reg);        /* a read, or a check: its value */
        }
    }
}

/* the ring buffer's data stage */
static RDCUCL_STATUS DataStage(UCHAR *buf, ULONG len, int in, ULONG *actual)
{
    ULONG b, i;

    *actual = 0;
    FakeRt.DataPending = 0;
    FakeRt.DataStages++;
    if (FakeRt.PullAtStage != 0 && FakeRt.DataStages == FakeRt.PullAtStage) {
        FakeRt.Present = 0;
        FakeRt.Selected = 0;
    }
    if (!FakeRt.Present || (FakeRt.DataStagesMax != 0 && FakeRt.DataStages > FakeRt.DataStagesMax) ||
        len != FakeRt.DataBlocks * 512 || (in != 0) == (FakeRt.DataWrite != 0)) {
        FakeRt.Regs[R_SD_TRANSFER] = 0x40 | 0x10;
        RspLen = 1;
        RspBuf[0] = FakeRt.Regs[R_SD_TRANSFER];
        return RDCUCL_E_TIMEOUT;
    }
    for (b = 0; b < FakeRt.DataBlocks; b++) {
        if (in) {
            for (i = 0; i < 512; i++) {
                buf[b * 512 + i] = FakeRtByte(FakeRt.DataLba + b, i);
            }
        } else {
            CardWrite(FakeRt.DataLba + b, buf + b * 512);
        }
    }
    *actual = len;
    return RDCUCL_OK;
}

void FakeRtReset(USHORT product, ULONG csize, int present)
{
    int verbose = FakeRt.Verbose;

    memset(&FakeRt, 0, sizeof(FakeRt));
    FakeRt.Verbose = verbose;
    memset(Pipes, 0, sizeof(Pipes));
    RspLen = 0;
    FakeRt.Product = product;
    FakeRt.CSize = csize;
    FakeRt.HighCap = 1;
    FakeRt.Present = present;
    FakeRt.BusyPolls = 2;
    FakeRt.Now = 1000;
    FakeRt.Regs[R_CFG_MODE_1] = (UCHAR)(product == 0x0140 ? 0x02 : 0);
    FakeRt.Regs[R_CARD_SHARE_MODE] = 0;
}

void FakeRtInsert(UCHAR ident)
{
    FakeRt.Present = 1;
    FakeRt.Selected = 0;
    FakeRt.Ident = ident;
    FakeRt.WrittenCount = 0;
}

void FakeRtPull(void)
{
    FakeRt.Present = 0;
    FakeRt.Selected = 0;
}

/* ------------------------------------------------------------------ */
/* the lower edge (rdcuclle.h)                                          */
/* ------------------------------------------------------------------ */

ULONG RdcuClVersion(void)
{
    return RDCUCL_CONTRACT_VERSION;
}

RDCUCL_STATUS RdcuClDevInfo(RDCUCL_DEV *dev, RDCUCL_DEV_INFO *info)
{
    (void)dev;
    memset(info, 0, sizeof(*info));
    info->Speed = RDCUCL_SPEED_HIGH;
    info->Device[0] = 18;
    info->Device[1] = 1;
    info->Device[8] = 0xDA;
    info->Device[9] = 0x0B;
    info->Device[10] = (UCHAR)FakeRt.Product;
    info->Device[11] = (UCHAR)(FakeRt.Product >> 8);
    info->Device[16] = (UCHAR)(FakeRt.Serial ? 3 : 0);
    info->Device[17] = 1;
    info->Config = Config;
    info->ConfigLength = sizeof(Config);
    info->FirstInterface = 0;
    info->InterfaceCount = 1;
    info->InterfaceMask[0] = 1;
    return FakeRt.Gone ? RDCUCL_E_GONE : RDCUCL_OK;
}

RDCUCL_STATUS RdcuClDevControl(RDCUCL_DEV *dev, const UCHAR *setup, PVOID buffer, ULONG length,
                               ULONG timeout_ms, ULONG *bytes)
{
    UCHAR *b = (UCHAR *)buffer;
    (void)dev;
    *bytes = 0;
    if (timeout_ms == 0) {
        return RDCUCL_E_PARAM;
    }
    if (FakeRt.Gone) {
        return RDCUCL_E_GONE;
    }
    if (setup[0] == 0x40 && setup[1] == 0) {        /* a register written on endpoint 0 */
        ULONG v = setup[2] | ((ULONG)setup[3] << 8);
        ULONG reg = ((v & 0xFF) << 8) | (v >> 8);
        FakeRt.Ep0Writes++;
        WriteReg(reg, setup[4], setup[5]);
        return RDCUCL_OK;
    }
    if (setup[0] == 0x80 && setup[1] == 6 && setup[3] == 3 && setup[2] == 3 && FakeRt.Serial != 0 && length >= 4) {
        b[0] = 4;
        b[1] = 3;
        b[2] = FakeRt.Serial;
        b[3] = 0;
        *bytes = 4;
        return RDCUCL_OK;
    }
    return RDCUCL_E_STALL;
}

RDCUCL_STATUS RdcuClIfSelect(RDCUCL_DEV *dev, ULONG interface_number, ULONG alternate)
{
    (void)dev;
    (void)interface_number;
    (void)alternate;
    return FakeRt.Gone ? RDCUCL_E_GONE : RDCUCL_OK;
}

RDCUCL_STATUS RdcuClPipeOpen(RDCUCL_DEV *dev, const UCHAR *endpoint, const RDCUCL_PIPE_CAPS *caps,
                             RDCUCL_PIPE **pipe)
{
    int i;
    (void)dev;
    *pipe = NULL;
    if (FakeRt.OpenFailAt != 0 && FakeRt.Opens + 1 == FakeRt.OpenFailAt) {
        FakeRt.OpenFailAt = 0;
        return RDCUCL_E_IO;
    }
    if (FakeRt.Gone) {
        return RDCUCL_E_GONE;
    }
    if (endpoint < Config || endpoint >= Config + sizeof(Config) || endpoint[1] != 5 || caps == NULL ||
        caps->Transfers < 1 || caps->MaxLength < 1) {
        return RDCUCL_E_PARAM;
    }
    for (i = 0; i < 4; i++) {
        if (!Pipes[i].InUse) {
            Pipes[i].InUse = 1;
            Pipes[i].Address = endpoint[2];
            FakeRt.PipesOpen++;
            FakeRt.Opens++;
            *pipe = &Pipes[i];
            return RDCUCL_OK;
        }
    }
    return RDCUCL_E_NOMEM;
}

RDCUCL_STATUS RdcuClPipeClose(RDCUCL_PIPE *pipe)
{
    if (pipe == NULL || !pipe->InUse) {
        return RDCUCL_E_PARAM;
    }
    pipe->InUse = 0;
    FakeRt.PipesOpen--;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClXferSubmit(RDCUCL_XFER *x)
{
    UCHAR *buf = (UCHAR *)x->Buffer;
    ULONG n;

    if (x->Pipe == NULL || !x->Pipe->InUse) {
        return RDCUCL_E_PARAM;
    }
    if (FakeRt.Gone) {
        return RDCUCL_E_GONE;
    }
    if (FakeRt.HookAt != 0 && FakeRt.Submits + 1 == FakeRt.HookAt && FakeRt.Hook != NULL) {
        FakeRt.HookAt = 0;
        FakeRt.Hook();
    }
    if (FakeRt.Gated) {
        return RDCUCL_E_REFUSED;                    /* rdcuclle.h, RdcuClDevReset, steps 1 and 2 */
    }
    FakeRt.Submits++;
    if (FakeRt.KeepAt != 0 && FakeRt.Submits == FakeRt.KeepAt) {
        FakeRt.KeptBuf = buf;
        FakeRt.KeptLen = x->Length < sizeof(FakeRt.KeptCopy) ? x->Length : sizeof(FakeRt.KeptCopy);
        memcpy(FakeRt.KeptCopy, buf, FakeRt.KeptLen);
        x->Actual = 0;
        x->Status = RDCUCL_E_KEPT;
        x->Complete(x);
        return RDCUCL_OK;
    }
    x->Actual = 0;
    x->Status = RDCUCL_OK;
    if (x->Pipe->Address & 0x80) {
        if (FakeRt.DataPending && !FakeRt.DataWrite) {
            x->Status = DataStage(buf, x->Length, 1, &x->Actual);
        } else {
            n = RspLen < x->Length ? RspLen : x->Length;
            FakeRt.Responses++;
            if (FakeRt.ShortAt != 0 && FakeRt.Responses == FakeRt.ShortAt) {
                n = 0;                              /* an answer cut short */
            }
            memcpy(buf, RspBuf, n);
            x->Actual = n;
            RspLen = 0;
            if (n < x->Length && !(x->Flags & RDCUCL_XF_SHORT_OK)) {
                x->Status = RDCUCL_E_SHORT;
            }
        }
    } else if (FakeRt.DataPending && FakeRt.DataWrite) {
        x->Status = DataStage(buf, x->Length, 0, &x->Actual);
    } else {
        Packet(buf, x->Length);
        x->Actual = x->Length;
    }
    x->Complete(x);
    return RDCUCL_OK;
}

void RdcuClXferCancel(RDCUCL_XFER *xfer)
{
    (void)xfer;
}

RDCUCL_STATUS RdcuClPipeCancel(RDCUCL_PIPE *pipe)
{
    (void)pipe;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClPipeReset(RDCUCL_PIPE *pipe)
{
    (void)pipe;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClDevReset(RDCUCL_DEV *dev, ULONG kind)
{
    (void)dev;
    (void)kind;
    return RDCUCL_E_NOT_SUPPLIED;
}

RDCUCL_STATUS RdcuClDevQuery(RDCUCL_DEV *dev, ULONG name, ULONG *value)
{
    (void)dev;
    (void)name;
    *value = 0;
    return RDCUCL_E_NOT_SUPPLIED;
}

/* ------------------------------------------------------------------ */
/* the services (rdcuclsv.h)                                            */
/* ------------------------------------------------------------------ */

PVOID RdcuClMemAlloc(ULONG size)
{
    PVOID p;
    FakeRt.AllocTries++;
    if (FakeRt.FailAllocAt != 0 && FakeRt.AllocTries == FakeRt.FailAllocAt) {
        return NULL;
    }
    p = calloc(1, size);
    if (p != NULL) {
        FakeRt.Allocs++;
    }
    return p;
}

void RdcuClMemFree(PVOID p)
{
    if (p != NULL) {
        FakeRt.Frees++;
        if (p == (PVOID)FakeRt.KeptBuf) {
            FakeRt.KeptFreed++;
            return;                                 /* the layer below's: never freed by the test either */
        }
    }
    free(p);
}

PVOID RdcuClDmaAlloc(RDCUCL_HOST *host, ULONG size, ULONG align, ULONG *devaddr)
{
    (void)host;
    (void)align;
    *devaddr = 0;
    return calloc(1, size);
}

void RdcuClDmaFree(RDCUCL_HOST *host, PVOID p, ULONG size)
{
    (void)host;
    (void)size;
    free(p);
}

RDCUCL_TOKEN RdcuClLock(RDCUCL_HOST *host)
{
    (void)host;
    if (FakeRt.LockHeld) {
        FakeRt.LockTwice++;
    }
    FakeRt.LockHeld = 1;
    return (RDCUCL_TOKEN)&FakeRt;
}

void RdcuClUnlock(RDCUCL_HOST *host, RDCUCL_TOKEN token)
{
    (void)host;
    (void)token;
    FakeRt.LockHeld = 0;
}

ULONG RdcuClClockMs(void)
{
    return FakeRt.Now;
}

void RdcuClStall(ULONG us)
{
    (void)us;
}

ULONG RdcuClSleep(RDCUCL_HOST *host, ULONG ms)
{
    (void)host;
    FakeRt.Now += ms;
    return RDCUCL_WAIT_ELAPSED;
}

void RdcuClEventInit(RDCUCL_HOST *host, RDCUCL_EVENT *ev, ULONG kind)
{
    (void)host;
    ev->Storage[0] = NULL;
    ev->Storage[1] = (PVOID)(kind == RDCUCL_EVENT_SYNCHRONIZATION ? &FakeRt : NULL);
}

void RdcuClEventSet(RDCUCL_HOST *host, RDCUCL_EVENT *ev)
{
    (void)host;
    ev->Storage[0] = (PVOID)&FakeRt;
}

void RdcuClEventReset(RDCUCL_HOST *host, RDCUCL_EVENT *ev)
{
    (void)host;
    ev->Storage[0] = NULL;
}

ULONG RdcuClEventWait(RDCUCL_HOST *host, RDCUCL_EVENT *ev, ULONG ms)
{
    (void)host;
    if (ev->Storage[0] != NULL) {
        if (ev->Storage[1] != NULL) {
            ev->Storage[0] = NULL;
        }
        return RDCUCL_WAIT_SIGNALLED;
    }
    FakeRt.Now += ms;
    return RDCUCL_WAIT_TIMED_OUT;
}

void RdcuClWakeWork(RDCUCL_HOST *host)
{
    (void)host;
    FakeRt.Wakes++;
}

void RdcuClTimerAt(RDCUCL_HOST *host, ULONG ms)
{
    (void)host;
    (void)ms;
}

RDCUCL_STATUS RdcuClConfigGet(RDCUCL_HOST *host, ULONG setting, ULONG *value)
{
    (void)host;
    (void)setting;
    (void)value;
    return RDCUCL_E_PARAM;
}

BOOLEAN RdcuClLogLine(const char *text)
{
    if (FakeRt.Verbose) {
        printf("log: %s", text);
    }
    return TRUE;
}
