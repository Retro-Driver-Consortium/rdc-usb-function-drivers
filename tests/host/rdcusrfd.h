/*
 * rdcusrfd.h - fake serial devices on the fake lower edge (rdcuclfl.h): a
 * device and configuration given by the test and the answers to its control
 * requests (design record 0013, sections 11 and 16.4; roadmap questions 179
 * and 374). scripts/test-serial.ps1 derives the copy of the fake lower edge
 * that asks these in place of its own device; everything else of it, the
 * contract's rules, is the shared fake's. A host test's code.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUSRFD_H
#define RDCUSRFD_H

#include "rdcuclfb.h"

extern UCHAR  FakeSrDevice[18];
extern UCHAR  FakeSrConfig[1024];
extern ULONG  FakeSrConfigLength;

#define FSR_LOG 256
typedef struct FakeSrReq {
    UCHAR   Setup[8];
    UCHAR   Data[16];
} FAKE_SR_REQ;

typedef struct FakeSrState {
    FAKE_SR_REQ     Log[FSR_LOG];
    ULONG           Count;          /* control requests sent, all */
    ULONG           FailAt;         /* the Nth from now STALLs, 0 none */
    BOOLEAN         FailAll;
    ULONG           FailAgain;      /* requests after the first injected failure */
    ULONG           DelayAt;        /* requests until a control waits */
    BOOLEAN         ArkDma;
    UCHAR           MosSp;
    UCHAR MosMsr[5], MosLsr[5];
    UCHAR           PartNum;        /* CP210x GET_PARTNUM */
    UCHAR           CommErrors;     /* CP210x GET_COMM_STATUS error word low byte */
    UCHAR           ModemStatus;    /* CP210x GET_MDMSTS */
    UCHAR           ChVersion;      /* CH341 READ_VERSION */
    UCHAR           ChBreak;        /* CH341 register 0x05, bit 0 clear: BREAK on */
    UCHAR           ChLcr;          /* CH341 register 0x18, bit 6: transmitter on */
    BOOLEAN         ChNoBreak;      /* CH341: a restricted part, its BREAK register reads stall */
    UCHAR           ChVersionFails; /* CH341: so many READ_VERSIONs stall first */
    UCHAR           ChStatus;       /* CH341 register 0706h, the modem lines active low */
    UCHAR           ChProbeTimeouts; /* CH341: so many BREAK register probes (0005h) time out first */
    UCHAR           ChProbeShort;   /* CH341: so many of them answer one byte first */
    UCHAR           OtiStatus[8];
    UCHAR           OtiDeny;
    BOOLEAN         OtiDelayEcho;
    BOOLEAN         OtiShortCheck, FinShortClock;
    UCHAR           ChDivisorFails; /* CH341: so many divisor writes time out first */
} FAKE_SR;

extern FAKE_SR FakeSr;
extern void (*FakeSrOnControl)(const UCHAR *setup);

/* The profiles. Each fills the device and the configuration and the
   interfaces given to the core (FakeLe.IfMask); after FakeLeReset. */
void FakeSrCdc(ULONG functions, UCHAR data_alt, USHORT notify_max);
void FakeSrFtdi(USHORT bcd);
void FakeSrFtdiDual(USHORT bcd);
void FakeSrPl2303(USHORT bcd_usb, USHORT bcd, UCHAR cls);
void FakeSrCp210x(UCHAR part, UCHAR interfaces);
void FakeSrCh34x(UCHAR version);
void FakeSrOti(void);
void FakeSrMos(USHORT pid);
void FakeSrMosAt(USHORT pid, UCHAR iface, UCHAR serialIndex);
void FakeSrMct(void);

/* The derived fake lower edge's hook: a control transfer is being sent. */
void FakeSrControl(const UCHAR *setup, const void *buffer, ULONG length);

/* Whether request n of the log is these, its wLength included. */
BOOLEAN FakeSrIs(ULONG n, ULONG type, ULONG req, ULONG value, ULONG index, ULONG length);

/* An open pipe by endpoint address, or NULL. */
RDCUCL_PIPE *FakeSrPipe(ULONG address);

/* The oldest transfer on an endpoint completed with these bytes. */
BOOLEAN FakeSrIn(ULONG address, const void *data, ULONG length);

#endif /* RDCUSRFD_H */
