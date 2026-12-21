/*
 * rdcusrnp.c - the serial upper side on Windows NT 3.1 to 4.0, its part
 * with no system header (design record 0038, section 5; roadmap task 9.2).
 * What each function answers is in rdcusrnp.h. The read cases are those of
 * serial.sys as WINUSB 1.4 reads them (ntserial.c, NtSerialReadWrite and
 * ServeReads, 218-252 and 909-965), with the totals held below MAXULONG
 * instead of wrapping (question 712).
 *
 * Includes rdcusrnp.h only; no kit header.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcusrnp.h"

/* ---- Timeouts --------------------------------------------------------- */

int RdcuSrNtTimeoutsValid(const RDCUSR_NT_TIMEOUTS *t)
{
    return !(t->ReadIntervalTimeout == RDCUSR_NT_MAXULONG &&
             t->ReadTotalTimeoutMultiplier == RDCUSR_NT_MAXULONG &&
             t->ReadTotalTimeoutConstant == RDCUSR_NT_MAXULONG);
}

/* The ms from then to now on a 32-bit clock that wraps, whatever the
   width of unsigned long. */
#define NP_SINCE(now, then) (((now) - (then)) & 0xFFFFFFFFUL)

/* m * n + c, held at RDCUSR_NT_TOTAL_MAX. */
static unsigned long NpTotal(unsigned long m, unsigned long n, unsigned long c)
{
    unsigned long p;

    if (m != 0 && n > RDCUSR_NT_TOTAL_MAX / m) {
        return RDCUSR_NT_TOTAL_MAX;
    }
    p = m * n;
    if (c > RDCUSR_NT_TOTAL_MAX - p) {
        return RDCUSR_NT_TOTAL_MAX;
    }
    return p + c;
}

void RdcuSrNtReadPlan(const RDCUSR_NT_TIMEOUTS *t, unsigned long len, RDCUSR_NT_PLAN *plan)
{
    unsigned long iv = t->ReadIntervalTimeout;
    unsigned long m = t->ReadTotalTimeoutMultiplier;
    unsigned long c = t->ReadTotalTimeoutConstant;

    plan->Mode = RDCUSR_NT_RD_NORMAL;
    plan->Total = 0;
    plan->Interval = 0;
    if (iv == RDCUSR_NT_MAXULONG && m == 0 && c == 0) {
        plan->Mode = RDCUSR_NT_RD_NOW;
        return;
    }
    if (iv == RDCUSR_NT_MAXULONG && m == RDCUSR_NT_MAXULONG && c != 0 && c != RDCUSR_NT_MAXULONG) {
        plan->Mode = RDCUSR_NT_RD_FIRST;
        plan->Total = c;
        return;
    }
    if (m != 0 || c != 0) {
        plan->Total = NpTotal(m, len, c);
    }
    if (iv != 0 && iv != RDCUSR_NT_MAXULONG) {
        plan->Interval = iv;
    }
}

unsigned long RdcuSrNtWriteTotal(const RDCUSR_NT_TIMEOUTS *t, unsigned long len)
{
    if (t->WriteTotalTimeoutMultiplier == 0 && t->WriteTotalTimeoutConstant == 0) {
        return 0;
    }
    return NpTotal(t->WriteTotalTimeoutMultiplier, len, t->WriteTotalTimeoutConstant);
}

int RdcuSrNtReadDone(const RDCUSR_NT_PLAN *plan, unsigned long want, unsigned long got,
                     unsigned long now, unsigned long start, unsigned long last)
{
    if (got >= want) {
        return RDCUSR_NT_DONE;
    }
    if (plan->Mode == RDCUSR_NT_RD_NOW) {
        return RDCUSR_NT_DONE;
    }
    if (plan->Mode == RDCUSR_NT_RD_FIRST && got != 0) {
        return RDCUSR_NT_DONE;
    }
    if (plan->Total != 0 && NP_SINCE(now, start) >= plan->Total) {
        return RDCUSR_NT_TIMEOUT;
    }
    if (plan->Interval != 0 && got != 0 && NP_SINCE(now, last) >= plan->Interval) {
        return RDCUSR_NT_TIMEOUT;
    }
    return RDCUSR_NT_WAIT;
}

unsigned long RdcuSrNtReadDue(const RDCUSR_NT_PLAN *plan, unsigned long got,
                              unsigned long now, unsigned long start, unsigned long last)
{
    unsigned long due = RDCUSR_NT_MAXULONG;
    unsigned long e;

    if (plan->Mode == RDCUSR_NT_RD_NOW) {
        return 0;
    }
    if (plan->Total != 0) {
        e = NP_SINCE(now, start);
        due = e >= plan->Total ? 0 : plan->Total - e;
    }
    if (plan->Interval != 0 && got != 0) {
        e = NP_SINCE(now, last);
        e = e >= plan->Interval ? 0 : plan->Interval - e;
        if (e < due) {
            due = e;
        }
    }
    return due;
}

/* ---- Settings ---------------------------------------------------------- */

long RdcuSrNtSetBaud(AC_DCB *dcb, unsigned long *mask, unsigned long baud)
{
    if (baud == 0) {
        return AC_IE_BAUDRATE;
    }
    dcb->BaudRate = baud;
    *mask |= AC_mBaudRate;
    return 0;
}

long RdcuSrNtSetLine(AC_DCB *dcb, unsigned long *mask, const RDCUSR_NT_LINE *line)
{
    if (line->WordLength < 5 || line->WordLength > 8 || line->Parity > RDCUSR_NT_SPACE_PARITY ||
        line->StopBits > RDCUSR_NT_STOP_BITS_2) {
        return AC_IE_INVALIDPARAM;
    }
    /* NT's stop and parity values are the DCB's (ntddser.h STOP_BIT_1 0,
       STOP_BITS_1_5 1, STOP_BITS_2 2; NO_PARITY 0 to SPACE_PARITY 4) */
    dcb->ByteSize = line->WordLength;
    dcb->Parity = line->Parity;
    dcb->StopBits = line->StopBits;
    *mask |= AC_mByteSize | AC_mParity | AC_mStopBits;
    return 0;
}

void RdcuSrNtGetLine(const AC_DCB *dcb, RDCUSR_NT_LINE *line)
{
    line->WordLength = dcb->ByteSize;
    line->Parity = dcb->Parity;
    line->StopBits = dcb->StopBits;
}

long RdcuSrNtSetChars(AC_DCB *dcb, unsigned long *mask, const RDCUSR_NT_CHARS *chars)
{
    /* ntddser.h, above SERIAL_CHARS: "the driver will return an error if
       xonchar == xoffchar" */
    if (chars->XonChar == chars->XoffChar) {
        return AC_IE_INVALIDPARAM;
    }
    dcb->EofChar = (char)chars->EofChar;
    dcb->ErrorChar = (char)chars->ErrorChar;
    dcb->EvtChar1 = (char)chars->EventChar;
    dcb->XonChar = (char)chars->XonChar;
    dcb->XoffChar = (char)chars->XoffChar;
    *mask |= AC_mEofChar | AC_mErrorChar | AC_mEvtChar1 | AC_mXonChar | AC_mXoffChar;
    return 0;
}

/* The DCB bits SERIAL_HANDFLOW governs; the others (fBinary, fParity) are
   kept as they are. */
#define NP_HF_BITS (AC_fDTRDisable | AC_fDtrEnable | AC_fDTRFlow | AC_fOutXCTSFlow | AC_fOutXDSRFlow | \
                    AC_fOutX | AC_fInX | AC_fNullStrip | AC_fRTSDisable | AC_fRTSEnable | AC_fRTSFlow | \
                    AC_fRTSToggle)

long RdcuSrNtSetHandflow(AC_DCB *dcb, unsigned long *mask, const RDCUSR_NT_HANDFLOW *hf)
{
    unsigned long ctl = hf->ControlHandShake;
    unsigned long flow = hf->FlowReplace;
    unsigned long bits;

    if ((ctl & RDCUSR_NT_CONTROL_INVALID) != 0 || (flow & RDCUSR_NT_FLOW_INVALID) != 0 ||
        (ctl & RDCUSR_NT_DTR_MASK) == RDCUSR_NT_DTR_MASK ||
        (unsigned long)hf->XonLimit > RDCUSR_NT_RXRING || (unsigned long)hf->XoffLimit > RDCUSR_NT_RXRING) {
        return AC_IE_INVALIDPARAM;
    }
    bits = dcb->BitMask & ~(AC_U32)NP_HF_BITS;
    switch (ctl & RDCUSR_NT_DTR_MASK) {
    case RDCUSR_NT_DTR_CONTROL:
        bits |= AC_fDtrEnable;
        break;
    case RDCUSR_NT_DTR_HANDSHAKE:
        bits |= AC_fDTRFlow;
        break;
    default:
        bits |= AC_fDTRDisable;
        break;
    }
    if (ctl & RDCUSR_NT_CTS_HANDSHAKE) {
        bits |= AC_fOutXCTSFlow;
    }
    if (ctl & RDCUSR_NT_DSR_HANDSHAKE) {
        bits |= AC_fOutXDSRFlow;
    }
    if (flow & RDCUSR_NT_AUTO_TRANSMIT) {
        bits |= AC_fOutX;
    }
    if (flow & RDCUSR_NT_AUTO_RECEIVE) {
        bits |= AC_fInX;
    }
    if (flow & RDCUSR_NT_NULL_STRIPPING) {
        bits |= AC_fNullStrip;
    }
    switch (flow & RDCUSR_NT_RTS_MASK) {
    case RDCUSR_NT_RTS_CONTROL:
        bits |= AC_fRTSEnable;
        break;
    case RDCUSR_NT_RTS_HANDSHAKE:
        bits |= AC_fRTSFlow;
        break;
    case RDCUSR_NT_TRANSMIT_TOGGLE:
        bits |= AC_fRTSToggle;
        break;
    default:
        bits |= AC_fRTSDisable;
        break;
    }
    dcb->BitMask = bits;
    dcb->XonLim = (AC_U32)hf->XonLimit;
    dcb->XoffLim = (AC_U32)hf->XoffLimit;
    *mask |= AC_mBitMask | AC_mXonLim | AC_mXoffLim;
    return 0;
}

unsigned long RdcuSrNtLines(const AC_DCB *dcb)
{
    return ((dcb->BitMask & AC_fDTRDisable) ? 0UL : 1UL) | ((dcb->BitMask & AC_fRTSDisable) ? 0UL : 2UL);
}

void RdcuSrNtSetLines(AC_DCB *dcb, unsigned long lines)
{
    if (lines & 1) {
        dcb->BitMask &= ~(AC_U32)AC_fDTRDisable;
    } else {
        dcb->BitMask |= AC_fDTRDisable;
    }
    if (lines & 2) {
        dcb->BitMask &= ~(AC_U32)AC_fRTSDisable;
    } else {
        dcb->BitMask |= AC_fRTSDisable;
    }
}

/* ---- The transmit side ------------------------------------------------- */

unsigned long RdcuSrNtTxCredit(unsigned long prefix, unsigned long data, unsigned long sent)
{
    if (sent <= prefix) {
        return 0;
    }
    sent -= prefix;
    return sent < data ? sent : data;
}

int RdcuSrNtCtsHold(unsigned long caps, unsigned long bitMask, unsigned long state, int ctsKnown)
{
    /* the side watches CTS only for a chip with RTS and CTS flow that does
       not hold its transmitter by CTS itself, and not when RTS flow is on
       a chip of one mode for both, which then holds it (usbcomv.c 466-477) */
    if (!(caps & UCIF_CAP_FLOW) || (caps & UCIF_CAP_CTSFLOW) || !(bitMask & AC_fOutXCTSFlow) ||
        ((caps & UCIF_CAP_PAIRFLOW) && (bitMask & AC_fRTSFlow))) {
        return 0;
    }
    return (state & AC_SS_NOCTS) != 0 || ((caps & UCIF_CAP_CTSNOW) && !ctsKnown);
}

/* ---- State ------------------------------------------------------------- */

unsigned long RdcuSrNtErrors(unsigned long ce)
{
    unsigned long e = 0;

    if (ce & AC_CE_RXOVER) {
        e |= RDCUSR_NT_ERROR_QUEUEOVERRUN;
    }
    if (ce & AC_CE_OVERRUN) {
        e |= RDCUSR_NT_ERROR_OVERRUN;
    }
    if (ce & AC_CE_RXPARITY) {
        e |= RDCUSR_NT_ERROR_PARITY;
    }
    if (ce & AC_CE_FRAME) {
        e |= RDCUSR_NT_ERROR_FRAMING;
    }
    if (ce & AC_CE_BREAK) {
        e |= RDCUSR_NT_ERROR_BREAK;
    }
    return e;
}

unsigned long RdcuSrNtHolds(unsigned long flowStatus, int ctsHold)
{
    unsigned long h = 0;

    if (flowStatus & AC_fXoffHold) {
        h |= RDCUSR_NT_TX_WAITING_FOR_XON;
    }
    if (flowStatus & AC_fXoffSent) {
        h |= RDCUSR_NT_TX_WAITING_XOFF_SENT;
    }
    if (ctsHold) {
        h |= RDCUSR_NT_TX_WAITING_FOR_CTS;
    }
    return h;
}

/* The standard rates and their SERIAL_BAUD_* bits (ntddser.h). */
static const unsigned long NpRates[][2] = {
    { 75, 0x00000001UL }, { 110, 0x00000002UL }, { 150, 0x00000008UL }, { 300, 0x00000010UL },
    { 600, 0x00000020UL }, { 1200, 0x00000040UL }, { 1800, 0x00000080UL }, { 2400, 0x00000100UL },
    { 4800, 0x00000200UL }, { 7200, 0x00000400UL }, { 9600, 0x00000800UL }, { 14400, 0x00001000UL },
    { 19200, 0x00002000UL }, { 38400, 0x00004000UL }, { 56000, 0x00008000UL }, { 57600, 0x00040000UL },
    { 115200, 0x00020000UL }, { 128000, 0x00010000UL }
};

void RdcuSrNtProps(const UCIF_LIMITS *l, unsigned long caps, RDCUSR_NT_COMMPROP *cp)
{
    unsigned char *b = (unsigned char *)cp;
    unsigned long i;

    for (i = 0; i < sizeof(*cp); i++) {
        b[i] = 0;
    }
    cp->PacketLength = (unsigned short)sizeof(*cp);
    cp->PacketVersion = 2;
    cp->ServiceMask = RDCUSR_NT_SP_SERIALCOMM;
    cp->MaxTxQueue = RDCUSR_NT_TXMAX;
    cp->MaxRxQueue = RDCUSR_NT_RXRING;
    cp->MaxBaud = RDCUSR_NT_BAUD_USER;
    cp->ProvSubType = RDCUSR_NT_SP_RS232;
    cp->ProvCapabilities = RDCUSR_NT_PCF_DTRDSR | RDCUSR_NT_PCF_CD | RDCUSR_NT_PCF_PARITY_CHECK |
                           RDCUSR_NT_PCF_XONXOFF | RDCUSR_NT_PCF_SETXCHAR | RDCUSR_NT_PCF_TOTALTIMEOUTS |
                           RDCUSR_NT_PCF_INTTIMEOUTS;
    if ((caps & (UCIF_CAP_FLOW | UCIF_CAP_NORTS)) == UCIF_CAP_FLOW) {
        cp->ProvCapabilities |= RDCUSR_NT_PCF_RTSCTS;
    }
    cp->SettableParams = RDCUSR_NT_SP_PARITY | RDCUSR_NT_SP_BAUD | RDCUSR_NT_SP_DATABITS |
                         RDCUSR_NT_SP_STOPBITS | RDCUSR_NT_SP_HANDSHAKING | RDCUSR_NT_SP_PARITY_CHECK |
                         RDCUSR_NT_SP_CARRIER_DETECT;
    cp->SettableBaud = RDCUSR_NT_BAUD_USER;
    for (i = 0; i < sizeof(NpRates) / sizeof(NpRates[0]); i++) {
        if (NpRates[i][0] >= l->MinBaud && NpRates[i][0] <= l->MaxBaud) {
            cp->SettableBaud |= NpRates[i][1];
        }
    }
    /* UCIF_LIMITS: bit n of DataBits for n data bits; bit v of StopBits and
       Parity for each DCB value (rdcusrif.h). SERIAL_DATABITS_5 is bit 0,
       SERIAL_STOPBITS_10 bit 0 and SERIAL_PARITY_NONE bit 8 (ntddser.h). */
    for (i = 5; i <= 8; i++) {
        if (l->DataBits & (1UL << i)) {
            cp->SettableData = (unsigned short)(cp->SettableData | (RDCUSR_NT_DATABITS_5 << (i - 5)));
        }
    }
    for (i = 0; i <= 2; i++) {
        if (l->StopBits & (1UL << i)) {
            cp->SettableStopParity = (unsigned short)(cp->SettableStopParity | (RDCUSR_NT_STOPBITS_10 << i));
        }
    }
    for (i = 0; i <= 4; i++) {
        if (l->Parity & (1UL << i)) {
            cp->SettableStopParity = (unsigned short)(cp->SettableStopParity | (RDCUSR_NT_PARITY_NONE << i));
        }
    }
    cp->CurrentTxQueue = RDCUSR_NT_TXMAX;
    cp->CurrentRxQueue = RDCUSR_NT_RXRING;
}
