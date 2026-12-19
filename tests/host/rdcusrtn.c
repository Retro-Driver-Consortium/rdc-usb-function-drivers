/*
 * rdcusrtn.c - the host test of the serial NT side's part with no system
 * header, src/class/serial/rdcusrnp.c (design record 0038, section 7;
 * question 716), with the core's pure part rdcusrac.c, by
 * scripts/test-srnt.ps1. Plain C; no kit header, no system call but
 * printf.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <stdio.h>
#include <string.h>
#include "rdcusrnp.h"

static int g_fail, g_checks;

static void Check(int ok, const char *file, int line, const char *what)
{
    g_checks++;
    if (!ok) {
        g_fail++;
        printf("FAIL: %s:%d: %s\n", file, line, what);
    }
}

#define CHECK(c) Check((c) != 0, __FILE__, __LINE__, #c)

#define MAXU RDCUSR_NT_MAXULONG

static RDCUSR_NT_TIMEOUTS To(unsigned long iv, unsigned long m, unsigned long c,
                             unsigned long wm, unsigned long wc)
{
    RDCUSR_NT_TIMEOUTS t;
    t.ReadIntervalTimeout = iv;
    t.ReadTotalTimeoutMultiplier = m;
    t.ReadTotalTimeoutConstant = c;
    t.WriteTotalTimeoutMultiplier = wm;
    t.WriteTotalTimeoutConstant = wc;
    return t;
}

static void TestTimeouts(void)
{
    RDCUSR_NT_TIMEOUTS t;
    RDCUSR_NT_PLAN p;

    /* validity: all three read values MAXULONG refused, any other taken */
    t = To(MAXU, MAXU, MAXU, 0, 0);
    CHECK(!RdcuSrNtTimeoutsValid(&t));
    t = To(MAXU, MAXU, MAXU - 1, 0, 0);
    CHECK(RdcuSrNtTimeoutsValid(&t));
    t = To(0, 0, 0, 0, 0);
    CHECK(RdcuSrNtTimeoutsValid(&t));

    /* what is there at once */
    t = To(MAXU, 0, 0, 0, 0);
    RdcuSrNtReadPlan(&t, 10, &p);
    CHECK(p.Mode == RDCUSR_NT_RD_NOW && p.Total == 0 && p.Interval == 0);
    CHECK(RdcuSrNtReadDone(&p, 10, 0, 0, 0, 0) == RDCUSR_NT_DONE);
    CHECK(RdcuSrNtReadDue(&p, 0, 5, 0, 0) == 0);

    /* the first byte ends it */
    t = To(MAXU, MAXU, 500, 0, 0);
    RdcuSrNtReadPlan(&t, 10, &p);
    CHECK(p.Mode == RDCUSR_NT_RD_FIRST && p.Total == 500 && p.Interval == 0);
    CHECK(RdcuSrNtReadDone(&p, 10, 0, 100, 0, 0) == RDCUSR_NT_WAIT);
    CHECK(RdcuSrNtReadDone(&p, 10, 1, 100, 0, 100) == RDCUSR_NT_DONE);
    CHECK(RdcuSrNtReadDone(&p, 10, 0, 499, 0, 0) == RDCUSR_NT_WAIT);
    CHECK(RdcuSrNtReadDone(&p, 10, 0, 500, 0, 0) == RDCUSR_NT_TIMEOUT);
    CHECK(RdcuSrNtReadDue(&p, 0, 100, 0, 0) == 400);
    /* the constant MAXULONG is not the first-byte case: a total of
       MAXULONG * len + MAXULONG held */
    t = To(MAXU, MAXU, MAXU - 1, 0, 0);
    RdcuSrNtReadPlan(&t, 10, &p);
    CHECK(p.Mode == RDCUSR_NT_RD_FIRST && p.Total == MAXU - 1);
    t = To(MAXU, MAXU, MAXU, 0, 0);                     /* refused when set; planned as a total */
    RdcuSrNtReadPlan(&t, 10, &p);
    CHECK(p.Mode == RDCUSR_NT_RD_NORMAL && p.Total == RDCUSR_NT_TOTAL_MAX);
    t = To(MAXU, MAXU, 0, 0, 0);
    RdcuSrNtReadPlan(&t, 10, &p);
    CHECK(p.Mode == RDCUSR_NT_RD_NORMAL && p.Total == RDCUSR_NT_TOTAL_MAX && p.Interval == 0);

    /* a total, no interval */
    t = To(0, 10, 100, 0, 0);
    RdcuSrNtReadPlan(&t, 5, &p);
    CHECK(p.Mode == RDCUSR_NT_RD_NORMAL && p.Total == 150 && p.Interval == 0);
    CHECK(RdcuSrNtReadDone(&p, 5, 4, 149, 0, 10) == RDCUSR_NT_WAIT);
    CHECK(RdcuSrNtReadDone(&p, 5, 4, 150, 0, 10) == RDCUSR_NT_TIMEOUT);
    CHECK(RdcuSrNtReadDone(&p, 5, 5, 10, 0, 10) == RDCUSR_NT_DONE);
    CHECK(RdcuSrNtReadDone(&p, 5, 6, 10, 0, 10) == RDCUSR_NT_DONE);

    /* the total held, not wrapped */
    t = To(0, 0x10000, 5, 0, 0);
    RdcuSrNtReadPlan(&t, 0x10000, &p);
    CHECK(p.Total == RDCUSR_NT_TOTAL_MAX);
    t = To(0, 1, MAXU - 1, 0, 0);
    RdcuSrNtReadPlan(&t, 1, &p);
    CHECK(p.Total == RDCUSR_NT_TOTAL_MAX);
    t = To(0, 1, MAXU - 3, 0, 0);
    RdcuSrNtReadPlan(&t, 1, &p);
    CHECK(p.Total == MAXU - 2);
    t = To(0, 0, MAXU, 0, 0);
    RdcuSrNtReadPlan(&t, 1, &p);
    CHECK(p.Total == RDCUSR_NT_TOTAL_MAX);

    /* an interval alone: nothing until a byte, then from the last byte */
    t = To(50, 0, 0, 0, 0);
    RdcuSrNtReadPlan(&t, 8, &p);
    CHECK(p.Mode == RDCUSR_NT_RD_NORMAL && p.Total == 0 && p.Interval == 50);
    CHECK(RdcuSrNtReadDone(&p, 8, 0, 100000, 0, 0) == RDCUSR_NT_WAIT);
    CHECK(RdcuSrNtReadDue(&p, 0, 100000, 0, 0) == MAXU);
    CHECK(RdcuSrNtReadDone(&p, 8, 3, 149, 0, 100) == RDCUSR_NT_WAIT);
    CHECK(RdcuSrNtReadDone(&p, 8, 3, 150, 0, 100) == RDCUSR_NT_TIMEOUT);
    CHECK(RdcuSrNtReadDue(&p, 3, 120, 0, 100) == 30);

    /* an interval and a total: the nearer deadline */
    t = To(50, 0, 80, 0, 0);
    RdcuSrNtReadPlan(&t, 8, &p);
    CHECK(p.Total == 80 && p.Interval == 50);
    CHECK(RdcuSrNtReadDue(&p, 1, 40, 0, 20) == 30);
    CHECK(RdcuSrNtReadDue(&p, 1, 70, 0, 60) == 10);
    CHECK(RdcuSrNtReadDue(&p, 1, 90, 0, 60) == 0);

    /* times compared by difference across the wrap */
    t = To(0, 0, 100, 0, 0);
    RdcuSrNtReadPlan(&t, 4, &p);
    CHECK(RdcuSrNtReadDone(&p, 4, 0, 50, MAXU - 30, 0) == RDCUSR_NT_WAIT);
    CHECK(RdcuSrNtReadDone(&p, 4, 0, 70, MAXU - 30, 0) == RDCUSR_NT_TIMEOUT);

    /* an interval of MAXULONG with a total is no interval */
    t = To(MAXU, 0, 100, 0, 0);
    RdcuSrNtReadPlan(&t, 4, &p);
    CHECK(p.Mode == RDCUSR_NT_RD_NORMAL && p.Total == 100 && p.Interval == 0);

    /* no time-outs at all: waits for the whole length */
    t = To(0, 0, 0, 0, 0);
    RdcuSrNtReadPlan(&t, 4, &p);
    CHECK(p.Mode == RDCUSR_NT_RD_NORMAL && p.Total == 0 && p.Interval == 0);
    CHECK(RdcuSrNtReadDone(&p, 4, 3, 1000000, 0, 0) == RDCUSR_NT_WAIT);
    CHECK(RdcuSrNtReadDue(&p, 3, 5, 0, 0) == MAXU);

    /* the write's total */
    t = To(0, 0, 0, 0, 0);
    CHECK(RdcuSrNtWriteTotal(&t, 100) == 0);
    t = To(0, 0, 0, 2, 10);
    CHECK(RdcuSrNtWriteTotal(&t, 100) == 210);
    t = To(0, 0, 0, 0, 10);
    CHECK(RdcuSrNtWriteTotal(&t, 100) == 10);
    t = To(0, 0, 0, MAXU, MAXU);
    CHECK(RdcuSrNtWriteTotal(&t, 2) == RDCUSR_NT_TOTAL_MAX);
}

static void TestSettings(void)
{
    AC_DCB d, keep;
    unsigned long mask;
    RDCUSR_NT_LINE l;
    RDCUSR_NT_CHARS c;
    RDCUSR_NT_HANDFLOW h;

    AcDefaultDcb(&d, RDCUSR_NT_RXRING);
    CHECK(RdcuSrNtLines(&d) == 3);

    /* the rate */
    mask = 0;
    CHECK(RdcuSrNtSetBaud(&d, &mask, 0) == AC_IE_BAUDRATE && mask == 0 && d.BaudRate == 9600);
    CHECK(RdcuSrNtSetBaud(&d, &mask, 115200) == 0 && mask == AC_mBaudRate && d.BaudRate == 115200);

    /* the line */
    l.WordLength = 7;
    l.Parity = 2;
    l.StopBits = 2;
    mask = 0;
    CHECK(RdcuSrNtSetLine(&d, &mask, &l) == 0);
    CHECK(d.ByteSize == 7 && d.Parity == 2 && d.StopBits == 2);
    CHECK(mask == (AC_mByteSize | AC_mParity | AC_mStopBits));
    keep = d;
    l.WordLength = 4;
    mask = 0;
    CHECK(RdcuSrNtSetLine(&d, &mask, &l) == AC_IE_INVALIDPARAM && mask == 0 && memcmp(&d, &keep, sizeof(d)) == 0);
    l.WordLength = 9;
    CHECK(RdcuSrNtSetLine(&d, &mask, &l) == AC_IE_INVALIDPARAM);
    l.WordLength = 5;
    l.Parity = 5;
    CHECK(RdcuSrNtSetLine(&d, &mask, &l) == AC_IE_INVALIDPARAM);
    l.Parity = 4;
    l.StopBits = 3;
    CHECK(RdcuSrNtSetLine(&d, &mask, &l) == AC_IE_INVALIDPARAM);
    l.StopBits = 1;
    CHECK(RdcuSrNtSetLine(&d, &mask, &l) == 0 && d.ByteSize == 5 && d.Parity == 4 && d.StopBits == 1);
    memset(&l, 0x55, sizeof(l));
    RdcuSrNtGetLine(&d, &l);
    CHECK(l.WordLength == 5 && l.Parity == 4 && l.StopBits == 1);
    /* the core takes what the side gives */
    keep = d;
    CHECK(AcApplyDcb(&keep, &d, mask | AC_mBaudRate) == 0);

    /* the characters */
    c.EofChar = 0x1A;
    c.ErrorChar = 0x3F;
    c.BreakChar = 0x00;
    c.EventChar = 0x0D;
    c.XonChar = 0x11;
    c.XoffChar = 0x13;
    mask = 0;
    CHECK(RdcuSrNtSetChars(&d, &mask, &c) == 0);
    CHECK(d.EofChar == 0x1A && d.ErrorChar == 0x3F && d.EvtChar1 == 0x0D && d.XonChar == 0x11 && d.XoffChar == 0x13);
    CHECK(mask == (AC_mEofChar | AC_mErrorChar | AC_mEvtChar1 | AC_mXonChar | AC_mXoffChar));
    keep = d;
    c.XoffChar = 0x11;
    mask = 0;
    CHECK(RdcuSrNtSetChars(&d, &mask, &c) == AC_IE_INVALIDPARAM && mask == 0 && memcmp(&d, &keep, sizeof(d)) == 0);

    /* the handflow: serial.sys's defaults, DTR and RTS control */
    AcDefaultDcb(&d, RDCUSR_NT_RXRING);
    d.BitMask |= AC_fParity;
    h.ControlHandShake = RDCUSR_NT_DTR_CONTROL;
    h.FlowReplace = RDCUSR_NT_RTS_CONTROL;
    h.XonLimit = 2048;
    h.XoffLimit = 512;
    mask = 0;
    CHECK(RdcuSrNtSetHandflow(&d, &mask, &h) == 0);
    CHECK(d.BitMask == (AC_fBinary | AC_fParity | AC_fDtrEnable | AC_fRTSEnable));
    CHECK(d.XonLim == 2048 && d.XoffLim == 512);
    CHECK(mask == (AC_mBitMask | AC_mXonLim | AC_mXoffLim));
    CHECK(RdcuSrNtLines(&d) == 3);
    CHECK(AcDcbFlow(&d) == 0);

    /* hardware handshake both ways */
    h.ControlHandShake = RDCUSR_NT_DTR_HANDSHAKE | RDCUSR_NT_CTS_HANDSHAKE | RDCUSR_NT_DSR_HANDSHAKE;
    h.FlowReplace = RDCUSR_NT_RTS_HANDSHAKE;
    CHECK(RdcuSrNtSetHandflow(&d, &mask, &h) == 0);
    CHECK(d.BitMask == (AC_fBinary | AC_fParity | AC_fDTRFlow | AC_fOutXCTSFlow | AC_fOutXDSRFlow | AC_fRTSFlow));
    CHECK(AcDcbFlow(&d) == (UCIF_FLOW_CTS | UCIF_FLOW_RTS));
    CHECK(RdcuSrNtLines(&d) == 3);

    /* XON and XOFF, null stripping, the lines off, transmit toggle */
    h.ControlHandShake = 0;
    h.FlowReplace = RDCUSR_NT_AUTO_TRANSMIT | RDCUSR_NT_AUTO_RECEIVE | RDCUSR_NT_NULL_STRIPPING;
    CHECK(RdcuSrNtSetHandflow(&d, &mask, &h) == 0);
    CHECK(d.BitMask == (AC_fBinary | AC_fParity | AC_fDTRDisable | AC_fOutX | AC_fInX | AC_fNullStrip | AC_fRTSDisable));
    CHECK(RdcuSrNtLines(&d) == 0);
    h.FlowReplace = RDCUSR_NT_TRANSMIT_TOGGLE;
    CHECK(RdcuSrNtSetHandflow(&d, &mask, &h) == 0);
    CHECK((d.BitMask & (AC_fRTSToggle | AC_fRTSDisable | AC_fRTSEnable | AC_fRTSFlow)) == AC_fRTSToggle);

    /* the bits kept and acting on nothing */
    h.ControlHandShake = RDCUSR_NT_DTR_CONTROL | RDCUSR_NT_DSR_SENSITIVITY | RDCUSR_NT_ERROR_ABORT;
    h.FlowReplace = RDCUSR_NT_ERROR_CHAR | RDCUSR_NT_BREAK_CHAR | RDCUSR_NT_XOFF_CONTINUE | RDCUSR_NT_RTS_CONTROL;
    CHECK(RdcuSrNtSetHandflow(&d, &mask, &h) == 0);
    CHECK(d.BitMask == (AC_fBinary | AC_fParity | AC_fDtrEnable | AC_fRTSEnable));

    /* refused: invalid bits, both DTR bits, a negative limit */
    keep = d;
    h.ControlHandShake = 0x04;
    h.FlowReplace = 0;
    mask = 0;
    CHECK(RdcuSrNtSetHandflow(&d, &mask, &h) == AC_IE_INVALIDPARAM);
    h.ControlHandShake = RDCUSR_NT_DTR_MASK;
    CHECK(RdcuSrNtSetHandflow(&d, &mask, &h) == AC_IE_INVALIDPARAM);
    h.ControlHandShake = 0;
    h.FlowReplace = 0x20;
    CHECK(RdcuSrNtSetHandflow(&d, &mask, &h) == AC_IE_INVALIDPARAM);
    h.FlowReplace = 0;
    h.XonLimit = -1;
    CHECK(RdcuSrNtSetHandflow(&d, &mask, &h) == AC_IE_INVALIDPARAM);
    h.XonLimit = 0;
    h.XoffLimit = -1;
    CHECK(RdcuSrNtSetHandflow(&d, &mask, &h) == AC_IE_INVALIDPARAM);
    h.XoffLimit = RDCUSR_NT_RXRING + 1;
    CHECK(RdcuSrNtSetHandflow(&d, &mask, &h) == AC_IE_INVALIDPARAM);
    h.XoffLimit = RDCUSR_NT_RXRING;
    h.XonLimit = RDCUSR_NT_RXRING + 1;
    CHECK(RdcuSrNtSetHandflow(&d, &mask, &h) == AC_IE_INVALIDPARAM);
    CHECK(mask == 0 && memcmp(&d, &keep, sizeof(d)) == 0);

    /* the lines set and read back */
    RdcuSrNtSetLines(&d, 1);
    CHECK(RdcuSrNtLines(&d) == 1 && (d.BitMask & AC_fRTSDisable) && !(d.BitMask & AC_fDTRDisable));
    RdcuSrNtSetLines(&d, 2);
    CHECK(RdcuSrNtLines(&d) == 2);
    RdcuSrNtSetLines(&d, 0);
    CHECK(RdcuSrNtLines(&d) == 0);
    RdcuSrNtSetLines(&d, 3);
    CHECK(RdcuSrNtLines(&d) == 3);
}

static void TestState(void)
{
    UCIF_LIMITS l;
    RDCUSR_NT_COMMPROP cp;

    CHECK(RdcuSrNtErrors(0) == 0);
    CHECK(RdcuSrNtErrors(AC_CE_RXOVER) == RDCUSR_NT_ERROR_QUEUEOVERRUN);
    CHECK(RdcuSrNtErrors(AC_CE_OVERRUN) == RDCUSR_NT_ERROR_OVERRUN);
    CHECK(RdcuSrNtErrors(AC_CE_RXPARITY) == RDCUSR_NT_ERROR_PARITY);
    CHECK(RdcuSrNtErrors(AC_CE_FRAME) == RDCUSR_NT_ERROR_FRAMING);
    CHECK(RdcuSrNtErrors(AC_CE_BREAK) == RDCUSR_NT_ERROR_BREAK);
    CHECK(RdcuSrNtErrors(0x1F) == 0x1F);

    CHECK(RdcuSrNtHolds(0, 0) == 0);
    CHECK(RdcuSrNtHolds(AC_fXoffHold, 0) == RDCUSR_NT_TX_WAITING_FOR_XON);
    CHECK(RdcuSrNtHolds(AC_fXoffSent, 0) == RDCUSR_NT_TX_WAITING_XOFF_SENT);
    CHECK(RdcuSrNtHolds(AC_fEof | AC_fTximmed, 1) == RDCUSR_NT_TX_WAITING_FOR_CTS);

    /* an FTDI-like port: 300 to 115200, 7 and 8 bits, 1 and 2 stop bits,
       none, odd and even parity */
    l.MinBaud = 300;
    l.MaxBaud = 115200;
    l.DataBits = (1UL << 7) | (1UL << 8);
    l.StopBits = (1UL << 0) | (1UL << 2);
    l.Parity = 0x07;
    l.Max56Baud = 0;
    memset(&cp, 0x55, sizeof(cp));
    RdcuSrNtProps(&l, UCIF_CAP_FLOW, &cp);
    CHECK(cp.PacketLength == sizeof(cp) && cp.PacketVersion == 2);
    CHECK(cp.ServiceMask == RDCUSR_NT_SP_SERIALCOMM && cp.Reserved1 == 0);
    CHECK(cp.MaxTxQueue == RDCUSR_NT_TXMAX && cp.MaxRxQueue == RDCUSR_NT_RXRING);
    CHECK(cp.CurrentTxQueue == RDCUSR_NT_TXMAX && cp.CurrentRxQueue == RDCUSR_NT_RXRING);
    CHECK(cp.MaxBaud == RDCUSR_NT_BAUD_USER && cp.ProvSubType == RDCUSR_NT_SP_RS232);
    CHECK(cp.ProvCapabilities & RDCUSR_NT_PCF_RTSCTS);
    CHECK(cp.ProvCapabilities & RDCUSR_NT_PCF_TOTALTIMEOUTS);
    /* 300 (0x10) to 115200 (0x20000), not 75, 110, 150 or 128000 */
    CHECK(cp.SettableBaud == (RDCUSR_NT_BAUD_USER | 0x10UL | 0x20UL | 0x40UL | 0x80UL | 0x100UL | 0x200UL |
                              0x400UL | 0x800UL | 0x1000UL | 0x2000UL | 0x4000UL | 0x8000UL | 0x40000UL |
                              0x20000UL));
    CHECK(cp.SettableData == 0x000C);
    CHECK(cp.SettableStopParity == (0x0001 | 0x0004 | 0x0100 | 0x0200 | 0x0400));
    CHECK(cp.ProvSpec1 == 0 && cp.ProvSpec2 == 0 && cp.ProvChar[0] == 0);

    /* a CDC port: no RTS and CTS capability, every rate up to 128000 */
    l.MinBaud = 1;
    l.MaxBaud = 4000000;
    l.DataBits = (1UL << 5) | (1UL << 6) | (1UL << 7) | (1UL << 8);
    l.StopBits = 0x07;
    l.Parity = 0x1F;
    RdcuSrNtProps(&l, UCIF_CAP_LINE | UCIF_CAP_BREAK, &cp);
    CHECK(!(cp.ProvCapabilities & RDCUSR_NT_PCF_RTSCTS));
    CHECK(cp.SettableBaud == (RDCUSR_NT_BAUD_USER | 0x7FFFBUL));      /* all but 134.5 (0x4) */
    CHECK(cp.SettableData == 0x000F);
    CHECK(cp.SettableStopParity == 0x1F07);
}

static void TestTransmit(void)
{
    unsigned long pf = UCIF_CAP_FLOW | UCIF_CAP_CTSNOW | UCIF_CAP_PAIRFLOW;     /* FTDI-like */

    /* the credit: the prefix first, then the write's, never more than the write gave */
    CHECK(RdcuSrNtTxCredit(0, 10, 10) == 10);
    CHECK(RdcuSrNtTxCredit(0, 10, 4) == 4);
    CHECK(RdcuSrNtTxCredit(2, 10, 12) == 10);
    CHECK(RdcuSrNtTxCredit(2, 10, 2) == 0);
    CHECK(RdcuSrNtTxCredit(2, 10, 1) == 0);
    CHECK(RdcuSrNtTxCredit(2, 10, 5) == 3);
    CHECK(RdcuSrNtTxCredit(1, 0, 1) == 0);
    CHECK(RdcuSrNtTxCredit(0, 10, 0) == 0);
    CHECK(RdcuSrNtTxCredit(1, 10, 20) == 10);

    /* the CTS hold */
    CHECK(RdcuSrNtCtsHold(pf, AC_fOutXCTSFlow, AC_SS_NOCTS, 1) == 1);
    CHECK(RdcuSrNtCtsHold(pf, AC_fOutXCTSFlow, 0, 1) == 0);
    CHECK(RdcuSrNtCtsHold(pf, AC_fOutXCTSFlow, 0, 0) == 1);                 /* not reported yet */
    CHECK(RdcuSrNtCtsHold(pf, AC_fOutXCTSFlow | AC_fRTSFlow, AC_SS_NOCTS, 1) == 0); /* the chip's */
    CHECK(RdcuSrNtCtsHold(pf, 0, AC_SS_NOCTS, 1) == 0);                     /* no CTS flow asked */
    CHECK(RdcuSrNtCtsHold(UCIF_CAP_FLOW, AC_fOutXCTSFlow, 0, 0) == 0);      /* no CTSNOW: not held before a report */
    CHECK(RdcuSrNtCtsHold(UCIF_CAP_FLOW, AC_fOutXCTSFlow | AC_fRTSFlow, AC_SS_NOCTS, 1) == 1); /* two modes: the side's */
    CHECK(RdcuSrNtCtsHold(UCIF_CAP_FLOW | UCIF_CAP_CTSFLOW, AC_fOutXCTSFlow, AC_SS_NOCTS, 1) == 0); /* CP210x */
    CHECK(RdcuSrNtCtsHold(UCIF_CAP_LINE | UCIF_CAP_BREAK, AC_fOutXCTSFlow, AC_SS_NOCTS, 1) == 0);    /* CDC */
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcusrtnBody)
{
    TestTimeouts();
    TestSettings();
    TestState();
    TestTransmit();
    printf("rdcusrtn: %d checks, %d failures\n", g_checks, g_fail);
    return g_fail != 0;
}
