/*
 * rdcusrfd.c - fake serial devices (rdcusrfd.h), written from the facts the
 * core's comments and vectors state. A host test's code.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <string.h>
#include "rdcusrfd.h"

UCHAR   FakeSrDevice[18];
UCHAR   FakeSrConfig[1024];
ULONG   FakeSrConfigLength;
FAKE_SR FakeSr;
void (*FakeSrOnControl)(const UCHAR *setup);

static void Dev(USHORT vid, USHORT pid, USHORT usb, USHORT bcd, UCHAR cls)
{
    memset(&FakeSr, 0, sizeof(FakeSr));
    memset(FakeSrDevice, 0, 18);
    FakeSrDevice[0] = 18; FakeSrDevice[1] = 1;
    FakeSrDevice[2] = (UCHAR)usb; FakeSrDevice[3] = (UCHAR)(usb >> 8);
    FakeSrDevice[4] = cls; FakeSrDevice[7] = 64;
    FakeSrDevice[8] = (UCHAR)vid; FakeSrDevice[9] = (UCHAR)(vid >> 8);
    FakeSrDevice[10] = (UCHAR)pid; FakeSrDevice[11] = (UCHAR)(pid >> 8);
    FakeSrDevice[12] = (UCHAR)bcd; FakeSrDevice[13] = (UCHAR)(bcd >> 8);
    FakeSrDevice[16] = 3;
    memset(FakeSrConfig, 0, sizeof(FakeSrConfig));
    FakeSrConfig[0] = 9; FakeSrConfig[1] = 2; FakeSrConfig[5] = 1;
    FakeSrConfig[7] = 0x80; FakeSrConfig[8] = 50;
    FakeSrConfigLength = 9;
    FakeLe.Config = FakeSrConfig;
    FakeLe.ConfigLength = FakeSrConfigLength;
    FakeLe.Dev.Speed = RDCUCL_SPEED_FULL;
    FakeLe.IfMask = 0;
}

static void Put(const UCHAR *d)
{
    memcpy(FakeSrConfig + FakeSrConfigLength, d, d[0]);
    FakeSrConfigLength += d[0];
    FakeSrConfig[2] = (UCHAR)FakeSrConfigLength;
    FakeSrConfig[3] = (UCHAR)(FakeSrConfigLength >> 8);
    FakeLe.ConfigLength = FakeSrConfigLength;
}

static void If(ULONG n, ULONG alt, ULONG eps, ULONG cls, ULONG sub)
{
    UCHAR d[9];
    memset(d, 0, 9);
    d[0] = 9; d[1] = 4; d[2] = (UCHAR)n; d[3] = (UCHAR)alt; d[4] = (UCHAR)eps;
    d[5] = (UCHAR)cls; d[6] = (UCHAR)sub;
    Put(d);
    FakeLe.IfMask |= 1UL << n;
    FakeSrConfig[4] = (UCHAR)(n + 1);
}

static void Ep(ULONG addr, ULONG attr, ULONG max, ULONG interval)
{
    UCHAR d[7];
    d[0] = 7; d[1] = 5; d[2] = (UCHAR)addr; d[3] = (UCHAR)attr;
    d[4] = (UCHAR)max; d[5] = (UCHAR)(max >> 8); d[6] = (UCHAR)interval;
    Put(d);
}

void FakeSrCdc(ULONG functions, UCHAR data_alt, USHORT notify_max)
{
    ULONG f;
    Dev(0x2341, 0x0043, 0x0200, 0x0100, 2);
    for (f = 0; f < functions; f++) {
        UCHAR acm[4], un[5];
        If(2 * f, 0, 1, 2, 2);
        acm[0] = 4; acm[1] = 0x24; acm[2] = 2; acm[3] = 6;
        Put(acm);
        un[0] = 5; un[1] = 0x24; un[2] = 6; un[3] = (UCHAR)(2 * f); un[4] = (UCHAR)(2 * f + 1);
        Put(un);
        Ep(0x83 + 4 * f, 3, notify_max, 10);
        if (data_alt)
            If(2 * f + 1, 0, 0, 0x0A, 0);
        If(2 * f + 1, data_alt, 2, 0x0A, 0);
        Ep(0x81 + 4 * f, 2, 64, 0);
        Ep(0x02 + 4 * f, 2, 64, 0);
    }
}

void FakeSrFtdi(USHORT bcd)
{
    Dev(0x0403, 0x6001, 0x0200, bcd, 0);
    If(0, 0, 2, 0xFF, 0xFF);
    Ep(0x81, 2, 64, 0);
    Ep(0x02, 2, 64, 0);
}

void FakeSrFtdiDual(USHORT bcd)
{
    FakeSrFtdi(bcd);
    FakeSrDevice[10] = 0x10;
    If(1, 0, 2, 0xFF, 0xFF);
    Ep(0x82, 2, 64, 0);
    Ep(0x03, 2, 64, 0);
}

void FakeSrPl2303(USHORT bcd_usb, USHORT bcd, UCHAR cls)
{
    Dev(0x067B, 0x2303, bcd_usb, bcd, cls);
    If(0, 0, 3, 0xFF, 0);
    Ep(0x81, 3, 10, 1);
    Ep(0x02, 2, 64, 0);
    Ep(0x83, 2, 64, 0);
}

void FakeSrCp210x(UCHAR part, UCHAR interfaces)
{
    UCHAR i;
    Dev(0x10C4, 0xEA70, 0x0200, 0x0100, 0);
    FakeSr.PartNum = part;
    FakeSr.ModemStatus = 0x30;
    for (i = 0; i < interfaces; i++) {
        If(i, 0, 2, 0xFF, 0);
        Ep(0x81 + i, 2, 64, 0);
        Ep(0x01 + i, 2, 64, 0);
    }
}

/* A CH340: one vendor interface, its interrupt endpoint 0x81 and bulk 0x82
   and 0x02; READ_REG and WRITE_REG of registers 0x05 and 0x18 kept. */
void FakeSrCh34x(UCHAR version)
{
    Dev(0x1A86, 0x7523, 0x0110, 0x0254, 0xFF);
    FakeSr.ChVersion = version;
    FakeSr.ChBreak = 0xFF;
    FakeSr.ChLcr = 0xC3;
    FakeSr.ChStatus = 0xFF;
    If(0, 0, 3, 0xFF, 0x01);
    Ep(0x82, 2, 32, 0);
    Ep(0x02, 2, 32, 0);
    Ep(0x81, 3, 8, 1);
}

void FakeSrOti(void)
{
    static const UCHAR status[] = { 0x9C, 0, 3, 0x43, 0x4C, 9, 0x1A, 0 };
    Dev(0x0EA0, 0x6858, 0x0110, 0x0100, 0);
    If(0, 0, 3, 0xFF, 0);
    Ep(0x81, 2, 64, 0);
    Ep(0x02, 2, 64, 0);
    Ep(0x83, 3, 8, 1);
    memcpy(FakeSr.OtiStatus, status, sizeof(status));
}

void FakeSrMosAt(USHORT pid, UCHAR iface, UCHAR serialIndex)
{
    static const UCHAR in[] = { 0x81, 0x84, 0x85, 0x86 };
    static const UCHAR out[] = { 0x02, 0x05, 0x06, 0x07 };
    int i, pairs = pid == 0x7820 || pid == 0x7840 ? 4 : 2;

    Dev(0x9710, pid, 0x0110, 0x0100, 0);
    FakeSrDevice[16] = serialIndex;
    If(iface, 0, (UCHAR)(2 * pairs + 1), 0xFF, 0);
    for (i = 0; i < pairs; i++) {
        Ep(in[i], 2, 64, 0);
        Ep(out[i], 2, 64, 0);
    }
    Ep(0x83, 3, 8, 1);
}

void FakeSrMos(USHORT pid)
{
    FakeSrMosAt(pid, 0, 0);
}

void FakeSrMct(void)
{
    Dev(0x0711, 0x0230, 0x0110, 0x0102, 0);
    If(0, 0, 3, 0, 0);
    Ep(0x83, 3, 2, 2);
    Ep(0x02, 2, 32, 0);
    Ep(0x81, 3, 64, 2);
}

static void FakeSrCh34xControl(const UCHAR *setup)
{
    USHORT value = (USHORT)(setup[2] | (setup[3] << 8));

    if (setup[0] == 0xC0 && setup[1] == 0x5F) {
        if (FakeSr.ChVersionFails) {
            FakeSr.ChVersionFails--;
            FakeLe.ControlStatus = RDCUCL_E_STALL;
            return;
        }
        FakeLe.ControlIn[0] = FakeSr.ChVersion;
    }
    if (setup[0] == 0xC0 && setup[1] == 0x95 && value == 0x0706) {
        FakeLe.ControlIn[0] = FakeSr.ChStatus;
        FakeLe.ControlIn[1] = 0xEE;
    }
    if (setup[0] == 0xC0 && setup[1] == 0x95 && value == 0x0005 && FakeSr.ChProbeTimeouts) {
        FakeSr.ChProbeTimeouts--;
        FakeLe.ControlStatus = RDCUCL_E_TIMEOUT;
        return;
    }
    if (setup[0] == 0xC0 && setup[1] == 0x95 && value == 0x0005 && FakeSr.ChProbeShort) {
        FakeSr.ChProbeShort--;
        if (FakeLe.ControlInLength > 1)
            FakeLe.ControlInLength = 1;
        return;
    }
    if (setup[0] == 0x40 && setup[1] == 0x9A && value == 0x1312 && FakeSr.ChDivisorFails) {
        FakeSr.ChDivisorFails--;
        FakeLe.ControlStatus = RDCUCL_E_TIMEOUT;
        return;
    }
    if (setup[0] == 0xC0 && setup[1] == 0x95 && (value & 0xFF) == 0x05 && FakeSr.ChNoBreak) {
        FakeLe.ControlStatus = RDCUCL_E_STALL;
        return;
    }
    if (setup[0] == 0xC0 && setup[1] == 0x95 && value == 0x1805) {
        FakeLe.ControlIn[0] = FakeSr.ChBreak;
        FakeLe.ControlIn[1] = FakeSr.ChLcr;
    }
    if (setup[0] == 0x40 && setup[1] == 0x9A && value == 0x1805) {
        FakeSr.ChBreak = setup[4];
        FakeSr.ChLcr = setup[5];
    }
    if (setup[0] == 0x40 && setup[1] == 0x9A && value == 0x2518)
        FakeSr.ChLcr = setup[4];
}

void FakeSrControl(const UCHAR *setup, const void *buffer, ULONG length)
{
    FAKE_SR_REQ *r = &FakeSr.Log[FakeSr.Count % FSR_LOG];

    memset(r, 0, sizeof(*r));
    memcpy(r->Setup, setup, 8);
    if ((setup[0] & 0x80) == 0 && length != 0)
        memcpy(r->Data, buffer, length < 16 ? length : 16);
    FakeSr.Count++;
    if (FakeSrOnControl != NULL)
        FakeSrOnControl(setup);
    FakeLe.ControlInLength = length < sizeof(FakeLe.ControlIn) ? length : sizeof(FakeLe.ControlIn);
    memset(FakeLe.ControlIn, 0, sizeof(FakeLe.ControlIn));
    if (setup[0] == 0xC0 && setup[1] == 0xFF)
        FakeLe.ControlIn[0] = FakeSr.PartNum;
    if (setup[0] == 0xC1 && setup[1] == 0x10) {
        FakeLe.ControlIn[0] = FakeSr.CommErrors;
        FakeSr.CommErrors = 0;
    }
    if (setup[0] == 0xC1 && setup[1] == 0x08)
        FakeLe.ControlIn[0] = FakeSr.ModemStatus;
    if (FakeSrDevice[8] == 0x86 && FakeSrDevice[9] == 0x1A)
        FakeSrCh34xControl(setup);
    if (FakeSrDevice[8] == 0xA0 && FakeSrDevice[9] == 0x0E) {
        if (setup[0] == 0xC0 && setup[1] == 1 && length == 8)
            memcpy(FakeLe.ControlIn, FakeSr.OtiStatus, 8);
        if (setup[0] == 0x40 && setup[1] == 0 && length == 8 && !FakeSr.OtiDelayEcho)
            memcpy(FakeSr.OtiStatus, buffer, 8);
        if (setup[0] == 0xC1 && setup[1] == 0 && length == 1) {
            FakeLe.ControlIn[0] = FakeSr.OtiDeny;
            if (FakeSr.OtiShortCheck)
                FakeLe.ControlInLength = 0;
        }
    }
    if (FakeSrDevice[8] == 0x10 && FakeSrDevice[9] == 0x97 && setup[4] == 8) {
        if (setup[0] == 0x40 && setup[1] == 0x0E)
            FakeSr.MosSp = setup[2];
        if (setup[0] == 0xC0 && setup[1] == 0x0D)
            FakeLe.ControlIn[0] = FakeSr.MosSp;
    }
    if (FakeSrDevice[8] == 0x10 && FakeSrDevice[9] == 0x97 &&
        setup[0] == 0xC0 && setup[1] == 0x0D && setup[3] != 0 && setup[3] <= 4) {
        if (setup[4] == 6)
            FakeLe.ControlIn[0] = FakeSr.MosMsr[setup[3]];
        if (setup[4] == 5)
            FakeLe.ControlIn[0] = FakeSr.MosLsr[setup[3]];
    }
    if (setup[0] == 0x40 && setup[1] == 0xFE && setup[4] == 2)
        FakeSr.ArkDma = (BOOLEAN)((setup[2] & 8) != 0);
    if (FakeSr.FinShortClock && setup[0] == 0xC0 && setup[1] == 0xA0 &&
        setup[2] == 6 && setup[3] == 1)
        FakeLe.ControlInLength = 0;
    if (FakeSr.DelayAt && --FakeSr.DelayAt == 0)
        FakeLe.ControlDelay = 1;
    if (FakeSr.FailAll || (FakeSr.FailAt != 0 && --FakeSr.FailAt == 0)) {
        FakeLe.ControlStatus = RDCUCL_E_STALL;
        FakeSr.FailAt = FakeSr.FailAgain;
        FakeSr.FailAgain = 0;
    }
}

BOOLEAN FakeSrIs(ULONG n, ULONG type, ULONG req, ULONG value, ULONG index, ULONG length)
{
    const UCHAR *s = FakeSr.Log[n % FSR_LOG].Setup;
    return (BOOLEAN)(n < FakeSr.Count && s[0] == type && s[1] == req &&
                     (s[2] | ((ULONG)s[3] << 8)) == value && (s[4] | ((ULONG)s[5] << 8)) == index &&
                     (s[6] | ((ULONG)s[7] << 8)) == length);
}

RDCUCL_PIPE *FakeSrPipe(ULONG address)
{
    int i;
    for (i = 0; i < FAKE_PIPES; i++)
        if (FakeLe.Pipes[i].InUse && FakeLe.Pipes[i].Address == address)
            return &FakeLe.Pipes[i];
    return NULL;
}

BOOLEAN FakeSrIn(ULONG address, const void *data, ULONG length)
{
    RDCUCL_PIPE *p = FakeSrPipe(address);
    if (p == NULL || p->Head == NULL || length > p->Head->Length)
        return FALSE;
    memcpy(p->Head->Buffer, data, length);
    return FakeLeComplete(p, RDCUCL_OK, length);
}
