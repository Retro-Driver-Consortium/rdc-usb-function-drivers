/*
 * rdcusrnt.c - the serial upper side on Windows NT 3.1 to 4.0, its WDM
 * part (design record 0038, sections 3 to 5; record 0013, section 7;
 * roadmap task 9.2): a COM port device for each port of the serial core,
 * \Device\RdcuSerial<n> with the link \DosDevices\COM<m> and its value
 * under HARDWARE\DEVICEMAP\SERIALCOMM, serving the requests of NT's
 * serial.sys (reads and writes under SERIAL_TIMEOUTS, the IOCTL_SERIAL_*
 * set) through the core's upper edge (rdcusrif.h). In the x86 image,
 * hosted on NT 3.1 to 4.0 by rdc-winwdm's WDMHOST.SYS (question 708), and
 * on Windows 2000 and later with native Plug and Play children
 * (rdcusrvw.c); in the amd64 image, for XP x64 and 7 x64, with those
 * children alone (record 0038, section 13). Its part with no system
 * header is rdcusrnp.c.
 *
 * WINUSB 1.4's src/nt/src/ntserial.c is the correspondence model (record
 * 0014, question 211): the device and link names (Publish, 584-608), the
 * request set (NtSerialIoctl, 994-1213), the defaults of an open (846-907).
 * Written here: the core's edge, the ledger of the pull in flight, the
 * cancel handover, the gates, and the port's life against the front end's
 * Leaving and Left (record 0038, sections 2 and 5).
 *
 * Locks: one spin lock per port (Lock) over everything of the port that a
 * callback or the DPC touches; the core's entries called with it released,
 * through the port's admission gate (NtEnter, NtExit); settings and line
 * changes one at a time under CtlGate, at PASSIVE_LEVEL. Requests are
 * completed with no lock held.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <ntddk.h>
#include <ntddser.h>
#include "rdcuclwh.h"
#include "rdcuclaw.h"
#include "rdcuclsv.h"
#include "rdcuclut.h"
#include "rdcusrwd.h"
#include "rdcusrid.h"
#include "rdcusrnp.h"
#include "rdcusrch.h"

#if !RDCUSR_HAS_NT_SIDE
#error the NT side is built into an image that has it alone (rdcusrwd.h)
#endif

/* The part with no system header holds ntddser.h's values and layouts as
   facts: each held equal here, at compile time. */
#define NT_SAME3(c, l) typedef char NtSame##l[(c) ? 1 : -1]
#define NT_SAME2(c, l) NT_SAME3(c, l)
#define NT_SAME(a, b) NT_SAME2((a) == (b), __LINE__)
NT_SAME(sizeof(SERIAL_TIMEOUTS), sizeof(RDCUSR_NT_TIMEOUTS));
NT_SAME(sizeof(SERIAL_LINE_CONTROL), sizeof(RDCUSR_NT_LINE));
NT_SAME(sizeof(SERIAL_CHARS), sizeof(RDCUSR_NT_CHARS));
NT_SAME(sizeof(SERIAL_HANDFLOW), sizeof(RDCUSR_NT_HANDFLOW));
NT_SAME(sizeof(SERIAL_STATUS), sizeof(RDCUSR_NT_STATUS));
NT_SAME(sizeof(SERIAL_COMMPROP), sizeof(RDCUSR_NT_COMMPROP));
NT_SAME(FIELD_OFFSET(SERIAL_COMMPROP, SettableData), FIELD_OFFSET(RDCUSR_NT_COMMPROP, SettableData));
NT_SAME(FIELD_OFFSET(SERIAL_COMMPROP, ProvChar), FIELD_OFFSET(RDCUSR_NT_COMMPROP, ProvChar));
NT_SAME(FIELD_OFFSET(SERIAL_STATUS, EofReceived), FIELD_OFFSET(RDCUSR_NT_STATUS, EofReceived));
NT_SAME(FIELD_OFFSET(SERIAL_HANDFLOW, XoffLimit), FIELD_OFFSET(RDCUSR_NT_HANDFLOW, XoffLimit));
NT_SAME(FIELD_OFFSET(SERIAL_CHARS, XoffChar), FIELD_OFFSET(RDCUSR_NT_CHARS, XoffChar));
NT_SAME(FIELD_OFFSET(SERIAL_LINE_CONTROL, WordLength), FIELD_OFFSET(RDCUSR_NT_LINE, WordLength));
NT_SAME(STOP_BIT_1, RDCUSR_NT_STOP_BIT_1);
NT_SAME(STOP_BITS_2, RDCUSR_NT_STOP_BITS_2);
NT_SAME(SPACE_PARITY, RDCUSR_NT_SPACE_PARITY);
NT_SAME(SERIAL_DTR_MASK, RDCUSR_NT_DTR_MASK);
NT_SAME(SERIAL_DTR_CONTROL, RDCUSR_NT_DTR_CONTROL);
NT_SAME(SERIAL_DTR_HANDSHAKE, RDCUSR_NT_DTR_HANDSHAKE);
NT_SAME(SERIAL_CTS_HANDSHAKE, RDCUSR_NT_CTS_HANDSHAKE);
NT_SAME(SERIAL_DSR_HANDSHAKE, RDCUSR_NT_DSR_HANDSHAKE);
NT_SAME(SERIAL_DSR_SENSITIVITY, RDCUSR_NT_DSR_SENSITIVITY);
NT_SAME(SERIAL_ERROR_ABORT, RDCUSR_NT_ERROR_ABORT);
NT_SAME(SERIAL_CONTROL_INVALID, RDCUSR_NT_CONTROL_INVALID);
NT_SAME(SERIAL_AUTO_TRANSMIT, RDCUSR_NT_AUTO_TRANSMIT);
NT_SAME(SERIAL_AUTO_RECEIVE, RDCUSR_NT_AUTO_RECEIVE);
NT_SAME(SERIAL_ERROR_CHAR, RDCUSR_NT_ERROR_CHAR);
NT_SAME(SERIAL_NULL_STRIPPING, RDCUSR_NT_NULL_STRIPPING);
NT_SAME(SERIAL_BREAK_CHAR, RDCUSR_NT_BREAK_CHAR);
NT_SAME(SERIAL_RTS_MASK, RDCUSR_NT_RTS_MASK);
NT_SAME(SERIAL_RTS_CONTROL, RDCUSR_NT_RTS_CONTROL);
NT_SAME(SERIAL_RTS_HANDSHAKE, RDCUSR_NT_RTS_HANDSHAKE);
NT_SAME(SERIAL_TRANSMIT_TOGGLE, RDCUSR_NT_TRANSMIT_TOGGLE);
NT_SAME(SERIAL_XOFF_CONTINUE, RDCUSR_NT_XOFF_CONTINUE);
NT_SAME(SERIAL_FLOW_INVALID, RDCUSR_NT_FLOW_INVALID);
NT_SAME(SERIAL_TX_WAITING_FOR_CTS, RDCUSR_NT_TX_WAITING_FOR_CTS);
NT_SAME(SERIAL_TX_WAITING_FOR_XON, RDCUSR_NT_TX_WAITING_FOR_XON);
NT_SAME(SERIAL_TX_WAITING_XOFF_SENT, RDCUSR_NT_TX_WAITING_XOFF_SENT);
NT_SAME(SERIAL_ERROR_BREAK, RDCUSR_NT_ERROR_BREAK);
NT_SAME(SERIAL_ERROR_FRAMING, RDCUSR_NT_ERROR_FRAMING);
NT_SAME(SERIAL_ERROR_OVERRUN, RDCUSR_NT_ERROR_OVERRUN);
NT_SAME(SERIAL_ERROR_QUEUEOVERRUN, RDCUSR_NT_ERROR_QUEUEOVERRUN);
NT_SAME(SERIAL_ERROR_PARITY, RDCUSR_NT_ERROR_PARITY);
NT_SAME(SERIAL_DTR_STATE, RDCUSR_NT_DTR_STATE);
NT_SAME(SERIAL_RTS_STATE, RDCUSR_NT_RTS_STATE);
NT_SAME(SERIAL_PURGE_TXABORT, RDCUSR_NT_PURGE_TXABORT);
NT_SAME(SERIAL_PURGE_RXABORT, RDCUSR_NT_PURGE_RXABORT);
NT_SAME(SERIAL_PURGE_TXCLEAR, RDCUSR_NT_PURGE_TXCLEAR);
NT_SAME(SERIAL_PURGE_RXCLEAR, RDCUSR_NT_PURGE_RXCLEAR);
NT_SAME(SERIAL_SP_SERIALCOMM, RDCUSR_NT_SP_SERIALCOMM);
NT_SAME(SERIAL_SP_RS232, RDCUSR_NT_SP_RS232);
NT_SAME(SERIAL_PCF_DTRDSR, RDCUSR_NT_PCF_DTRDSR);
NT_SAME(SERIAL_PCF_RTSCTS, RDCUSR_NT_PCF_RTSCTS);
NT_SAME(SERIAL_PCF_CD, RDCUSR_NT_PCF_CD);
NT_SAME(SERIAL_PCF_PARITY_CHECK, RDCUSR_NT_PCF_PARITY_CHECK);
NT_SAME(SERIAL_PCF_XONXOFF, RDCUSR_NT_PCF_XONXOFF);
NT_SAME(SERIAL_PCF_SETXCHAR, RDCUSR_NT_PCF_SETXCHAR);
NT_SAME(SERIAL_PCF_TOTALTIMEOUTS, RDCUSR_NT_PCF_TOTALTIMEOUTS);
NT_SAME(SERIAL_PCF_INTTIMEOUTS, RDCUSR_NT_PCF_INTTIMEOUTS);
NT_SAME(SERIAL_SP_PARITY, RDCUSR_NT_SP_PARITY);
NT_SAME(SERIAL_SP_BAUD, RDCUSR_NT_SP_BAUD);
NT_SAME(SERIAL_SP_DATABITS, RDCUSR_NT_SP_DATABITS);
NT_SAME(SERIAL_SP_STOPBITS, RDCUSR_NT_SP_STOPBITS);
NT_SAME(SERIAL_SP_HANDSHAKING, RDCUSR_NT_SP_HANDSHAKING);
NT_SAME(SERIAL_SP_PARITY_CHECK, RDCUSR_NT_SP_PARITY_CHECK);
NT_SAME(SERIAL_SP_CARRIER_DETECT, RDCUSR_NT_SP_CARRIER_DETECT);
NT_SAME(SERIAL_BAUD_USER, RDCUSR_NT_BAUD_USER);
NT_SAME(SERIAL_BAUD_075, 0x00000001UL);
NT_SAME(SERIAL_BAUD_134_5, 0x00000004UL);
NT_SAME(SERIAL_BAUD_56K, 0x00008000UL);
NT_SAME(SERIAL_BAUD_128K, 0x00010000UL);
NT_SAME(SERIAL_BAUD_115200, 0x00020000UL);
NT_SAME(SERIAL_BAUD_57600, 0x00040000UL);
NT_SAME(SERIAL_DATABITS_5, RDCUSR_NT_DATABITS_5);
NT_SAME(SERIAL_STOPBITS_10, RDCUSR_NT_STOPBITS_10);
NT_SAME(SERIAL_PARITY_NONE, RDCUSR_NT_PARITY_NONE);
NT_SAME(SERIAL_EV_RXCHAR, AC_EV_RXCHAR);
NT_SAME(SERIAL_EV_RXFLAG, AC_EV_RXFLAG);
NT_SAME(SERIAL_EV_TXEMPTY, AC_EV_TXEMPTY);
NT_SAME(SERIAL_EV_CTS, AC_EV_CTS);
NT_SAME(SERIAL_EV_DSR, AC_EV_DSR);
NT_SAME(SERIAL_EV_RLSD, AC_EV_RLSD);
NT_SAME(SERIAL_EV_BREAK, AC_EV_BREAK);
NT_SAME(SERIAL_EV_PERR, RDCUSR_NT_EV_PERR);
NT_SAME(SERIAL_EV_ERR, AC_EV_ERR);
NT_SAME(SERIAL_EV_RING, AC_EV_RING);
NT_SAME(SERIAL_CTS_STATE, AC_MSR_CTS);
NT_SAME(SERIAL_DSR_STATE, AC_MSR_DSR);
NT_SAME(SERIAL_RI_STATE, AC_MSR_RI);
NT_SAME(SERIAL_DCD_STATE, AC_MSR_DCD);

/* WOW64 (record 0038, section 13): no buffer of a request this side takes
   holds a pointer or a field of a pointer's size, so a 32-bit program on
   XP x64 or 7 x64 sends the bytes a 64-bit one sends, and the side reads
   each buffer as it is, with no IoIs32bitProcess. Each size is held here,
   in both images, to the one the 32-bit kit gives (ntddser.h). */
NT_SAME(sizeof(SERIAL_BAUD_RATE), 4);
NT_SAME(sizeof(SERIAL_LINE_CONTROL), 3);
NT_SAME(sizeof(SERIAL_HANDFLOW), 16);
NT_SAME(sizeof(SERIAL_CHARS), 6);
NT_SAME(sizeof(SERIAL_TIMEOUTS), 20);
NT_SAME(sizeof(SERIAL_STATUS), 20);
NT_SAME(sizeof(SERIAL_COMMPROP), 64);
NT_SAME(sizeof(SERIALPERF_STATS), 24);
NT_SAME(sizeof(SERIAL_XOFF_COUNTER), 12);

/* The host kernel header supplies only the statuses used by its stubs. */
#ifndef STATUS_NOT_SUPPORTED
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BBL)
#endif

#define NT_COMMON_EVENTS (AC_EV_RXCHAR | AC_EV_RXFLAG | AC_EV_TXEMPTY | AC_EV_CTS | AC_EV_DSR | \
                          AC_EV_RLSD | AC_EV_BREAK | AC_EV_ERR | AC_EV_RING)

#define NT_TAG          0x746E7352UL    /* 'Rsnt' */
#define NT_DEVICES_MAX  256             /* \Device\RdcuSerial0 to 255 */
#define NT_NAME_CHARS   32
#define NT_STEP_MS      10              /* a wait's step: the open's and a full queue's */
#define NT_OPEN_STEPS   200             /* two seconds (record 0038, section 5.4) */
#define NT_CTL_STEPS    100             /* one second */
#define NT_MODEM_EVENTS (AC_EV_CTS | AC_EV_DSR | AC_EV_RLSD | AC_EV_RING | AC_EV_RingTe)
#define NT_XOFF_QUEUED 1
#define NT_XOFF_PULLED 2
#define NT_XOFF_COUNTING 3
#define NT_TIMER_MIN_MS 10              /* the timer's resolution (section 5.3) */

#define NT_ADMIT_NONE   0               /* no port, or the port has left */
#define NT_ADMIT_OPEN   1               /* entries admitted */
#define NT_ADMIT_SHUT   2               /* from Leaving to Left */
#define NT_ADMIT_START  3               /* publication in progress */

/* The request's own fields while it is queued: the bytes taken (a read) or
   credited (a write); the write's bytes pulled; a write's lost OUT. */
#define NT_DONE(i)      ((i)->Tail.Overlay.DriverContext[0])
#define NT_PULLED(i)    ((i)->Tail.Overlay.DriverContext[1])
#define NT_FAILED(i)    ((i)->Tail.Overlay.DriverContext[2])
#define NT_ULONG(p)     ((ULONG)(ULONG_PTR)(p))
#define NT_PTR(u)       ((PVOID)(ULONG_PTR)(u))

#define NT_TRACE_CODES 32
#define NT_TRACE_REQUESTS 12
#define NT_TRACE_SETTINGS 24
#define NT_TRACE_WAITS 24
#define NT_TRACE_PURGES 24
/* The queue keeps its port in slot 3. Data requests share slot 2 between
   the trace COM number and the receive count or write failure flag. */
#define NT_CONTROL_TRACE(i) NT_DONE(i)
#define NT_RW_TRACE(i)      (NT_ULONG(NT_FAILED(i)) >> 24)
#define NT_RW_DETAIL(i)     (NT_ULONG(NT_FAILED(i)) & 0xFFFFFFUL)
#define NT_SET_RW_DETAIL(i, detail) \
    (NT_FAILED(i) = NT_PTR((NT_RW_TRACE(i) << 24) | (detail)))

typedef char NtTraceRingFits[(RDCUSR_NT_RXRING <= 0xFFFFFFUL) ? 1 : -1];

typedef struct NtIoctlTrace {
    ULONG Code, Com, In, Out, Size;
    BOOLEAN Unsupported;
    UCHAR Input[sizeof(SERIAL_TIMEOUTS)];
} NT_IOCTL_TRACE;

enum {
    NT_READ_COUNT, NT_READ_IMMEDIATE, NT_READ_FIRST_BYTE,
    NT_READ_FIRST_TIMEOUT, NT_READ_TOTAL, NT_READ_INTERVAL
};

typedef struct NtPort {
    PDEVICE_OBJECT      Self;
    PDEVICE_OBJECT      Fdo;            /* PnP endpoint while a binding or handle holds it */
    struct NtPort      *Next;           /* every device of the side, NtList */
    KSPIN_LOCK          Lock;

    /* the port, from Arrived; kept past Left while a session holds it */
    RDCUSR_PORT        *Core;
    BOOLEAN             InUse;          /* a port's device, from Arrived to the end of its last session */
    BOOLEAN             Open;           /* a handle open */
    BOOLEAN             Cleaned;        /* the open file no longer admits pending I/O */
    BOOLEAN             Session;        /* a session of the core open */
    BOOLEAN             Gone;           /* the core's Gone came */
    ULONG               Admit;
    ULONG Queries;                      /* accepted child PnP queries */
    LONG                Active;         /* entries admitted and not returned */
    KEVENT              Drained;        /* notification: Active 0 while shut */
    KEVENT              LeftEv;         /* notification: Left has come */
    ULONG               Caps;
    UCIF_LIMITS         Limits;
    UCIF_FLOW_REQUEUE        Cb;

    /* names */
    BOOLEAN             Linked;
    BOOLEAN             Mapped;
    BOOLEAN             LinkCollision;
    UCHAR               Pad1;
    ULONG               PortIndex;
    ULONG               Com;
    WCHAR               DevName[NT_NAME_CHARS];
    WCHAR               LinkName[NT_NAME_CHARS];
    WCHAR               Identity[RDCUSR_ID_CHARS];
    NT_IOCTL_TRACE      IoctlTrace[NT_TRACE_CODES];
    ULONG               IoctlTraceCount;
    ULONG               ReadTraceCount, WriteTraceCount, WaitTraceCount;
    ULONG               SettingTraceCount, CommStatusTraceCount, PurgeTraceCount;
    ULONG               OpenRxBytes, OpenReadBytes;

    /* the settings */
    KEVENT              CtlGate;        /* synchronization: one SET or line change at a time */
    AC_DCB              Dcb;
    RDCUSR_NT_HANDFLOW  Hf;
    RDCUSR_NT_CHARS     Chars;
    RDCUSR_NT_TIMEOUTS  To;
    BOOLEAN             Break;
    BOOLEAN             CtsKnown;
    UCHAR               Msr;
    UCHAR               Pad2;

    /* the state */
    AC_FLOW             Flow;
    ULONG               State;          /* the last SERIAL_STATE */
    ULONG               Errors;         /* AC_CE_* not yet read */
    ULONG               WaitMask, Events;
    PIRP                WaitIrp;
    PIRP                XoffIrp;
    ULONG               XoffLeft, XoffTimeout, XoffStart;
    UCHAR               XoffPhase, XoffIndex;
    UCHAR               Escape;
    BOOLEAN             PacketStatus, CharacterStatus;
    AC_U16              PacketState;
    ULONG               RxStat, TxStat;
    ULONG               FrameStat, OverrunStat, ParityStat;
    ULONG               Kicks;          /* UCK_* owed, made by the DPC */
    ULONG               FlowSerial;
    ULONG               Gen;            /* the port's binding: raised at each Arrived */
    ULONG               Epoch;          /* the session: raised at each open and close */
    LONG                KickActive;     /* the DPC's kicks admitted and not returned */
    BOOLEAN             KickOpen;       /* the DPC's kicks admitted: from the open to its close */
    UCHAR               Pad4[3];

    /* the receive ring, an AC_QUEUE over the side's memory */
    AC_UPTR             RxAddr;
    AC_U32              RxSize, RxCount, RxGet, RxPut;
    AC_QUEUE            RxQ;
    /* the empty queue AcTxPull is given for the flow and immediate bytes */
    AC_UPTR             TxAddr;
    AC_U32              TxSize, TxCount, TxGet, TxPut;
    AC_QUEUE            TxNone;

    /* the queues and their heads */
    LIST_ENTRY          ReadQ, WriteQ;
    PIRP                RdHead;
    RDCUSR_NT_PLAN      RdPlan;
    ULONG               RdStart, RdLast;
    PIRP                WrHead;
    ULONG               WrStart, WrTotal;

    /* the pull in flight (one bulk OUT, record 0013, section 6) */
    BOOLEAN             PullOut, PullOrphan;
    UCHAR               Pad3[2];
    ULONG               PullPrefix, PullData;
    PIRP                PullIrp;

    KTIMER              Timer;
    KDPC                Dpc;
    UCHAR               Rx[RDCUSR_NT_RXRING];
} NT_PORT;

static PDRIVER_OBJECT NtDriver;
static KSPIN_LOCK NtListLock;
static NT_PORT *NtList;
static KEVENT NtNumberLock;
static WCHAR NtPortTable[255 + sizeof(L"\\RdcUsbSerialPorts") / sizeof(WCHAR)];

#define NtAcquireNumber() RdcuClAwWaitSignal(&NtNumberLock)
#define NtReleaseNumber() ((void)KeSetEvent(&NtNumberLock, IO_NO_INCREMENT, FALSE))

static void NtDpc(PKDPC Dpc, PVOID Ctx, PVOID A1, PVOID A2);

/* ------------------------------------------------------------------ */
/* Small helpers                                                      */
/* ------------------------------------------------------------------ */

static void NtZero(void *d, ULONG n)
{
    UCHAR *b = (UCHAR *)d;
    while (n-- != 0) {
        *b++ = 0;
    }
}

static void NtCopy(void *d, const void *s, ULONG n)
{
    UCHAR *a = (UCHAR *)d;
    const UCHAR *b = (const UCHAR *)s;
    while (n-- != 0) {
        *a++ = *b++;
    }
}

/* pfx followed by n in decimal, terminated. */
static void NtName(WCHAR *d, const WCHAR *pfx, ULONG n)
{
    WCHAR tmp[12];
    int k = 0;

    while (*pfx != 0) {
        *d++ = *pfx++;
    }
    do {
        tmp[k++] = (WCHAR)(L'0' + n % 10);
        n /= 10;
    } while (n != 0 && k < 11);
    while (k != 0) {
        *d++ = tmp[--k];
    }
    *d = 0;
}

static ULONG NtWcsLen(const WCHAR *s)
{
    ULONG n = 0;
    while (s[n] != 0) {
        n++;
    }
    return n;
}

static void NtTraceTimeouts(ULONG com, const char *what, ULONG len, ULONG ring,
                            const RDCUSR_NT_TIMEOUTS *t)
{
    RdcuClUtLog(RDCUCL_UT_INFO,
                "rdcusrnt: COM%u: %s length=%lu ring=%lu ReadIntervalTimeout=%lu ReadTotalTimeoutMultiplier=%lu "
                "ReadTotalTimeoutConstant=%lu WriteTotalTimeoutMultiplier=%lu WriteTotalTimeoutConstant=%lu",
                (unsigned)com, what, (unsigned long)len, (unsigned long)ring, t->ReadIntervalTimeout,
                t->ReadTotalTimeoutMultiplier, t->ReadTotalTimeoutConstant,
                t->WriteTotalTimeoutMultiplier, t->WriteTotalTimeoutConstant);
}

static void NtTraceIoctl(const NT_IOCTL_TRACE *t, NTSTATUS status, ULONG_PTR info)
{
    static const char hex[] = "0123456789abcdef";
    char data[3 * 16];
    ULONG n = t->Size < 16 ? t->Size : 16;
    ULONG i, at = 0;
    const UCHAR *b = t->Input;
    unsigned com = (unsigned)t->Com;

    for (i = 0; i < n; i++) {
        if (i != 0)
            data[at++] = ' ';
        data[at++] = hex[b[i] >> 4];
        data[at++] = hex[b[i] & 15];
    }
    data[at] = 0;
    RdcuClUtLog(RDCUCL_UT_INFO,
                "rdcusrnt: COM%u: IOCTL 0x%08lX in=%lu out=%lu status=0x%08lX info=%lu data=%s",
                com, (unsigned long)t->Code, (unsigned long)t->In, (unsigned long)t->Out,
                (unsigned long)(ULONG)status, (unsigned long)info, data);
}

static void NtTraceSetting(ULONG com, ULONG code, const UCHAR *b, ULONG size)
{
    if (code == IOCTL_SERIAL_SET_TIMEOUTS && size >= sizeof(SERIAL_TIMEOUTS)) {
        RdcuClUtLog(RDCUCL_UT_INFO,
                    "rdcusrnt: COM%u: SET_TIMEOUTS ReadIntervalTimeout=%lu ReadTotalTimeoutMultiplier=%lu "
                    "ReadTotalTimeoutConstant=%lu WriteTotalTimeoutMultiplier=%lu WriteTotalTimeoutConstant=%lu",
                    com, (unsigned long)RdcuClUtGet32(b), (unsigned long)RdcuClUtGet32(b + 4),
                    (unsigned long)RdcuClUtGet32(b + 8), (unsigned long)RdcuClUtGet32(b + 12),
                    (unsigned long)RdcuClUtGet32(b + 16));
    } else if (code == IOCTL_SERIAL_SET_WAIT_MASK && size >= sizeof(ULONG)) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrnt: COM%u: SET_WAIT_MASK mask=0x%08lX",
                    com, (unsigned long)RdcuClUtGet32(b));
    } else if (code == IOCTL_SERIAL_SET_HANDFLOW && size >= sizeof(SERIAL_HANDFLOW)) {
        RdcuClUtLog(RDCUCL_UT_INFO,
                    "rdcusrnt: COM%u: SET_HANDFLOW ControlHandShake=0x%08lX FlowReplace=0x%08lX "
                    "XonLimit=%ld XoffLimit=%ld",
                    com, (unsigned long)RdcuClUtGet32(b), (unsigned long)RdcuClUtGet32(b + 4),
                    (long)(LONG)RdcuClUtGet32(b + 8), (long)(LONG)RdcuClUtGet32(b + 12));
    } else if (code == IOCTL_SERIAL_SET_CHARS && size >= sizeof(SERIAL_CHARS)) {
        RdcuClUtLog(RDCUCL_UT_INFO,
                    "rdcusrnt: COM%u: SET_CHARS EofChar=0x%02X ErrorChar=0x%02X BreakChar=0x%02X "
                    "EventChar=0x%02X XonChar=0x%02X XoffChar=0x%02X",
                    com, (unsigned)b[0], (unsigned)b[1], (unsigned)b[2],
                    (unsigned)b[3], (unsigned)b[4], (unsigned)b[5]);
    } else if (code == IOCTL_SERIAL_SET_LINE_CONTROL && size >= sizeof(SERIAL_LINE_CONTROL)) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrnt: COM%u: SET_LINE_CONTROL StopBits=%u Parity=%u WordLength=%u",
                    com, (unsigned)b[0], (unsigned)b[1], (unsigned)b[2]);
    } else if (code == IOCTL_SERIAL_SET_BAUD_RATE && size >= sizeof(SERIAL_BAUD_RATE)) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrnt: COM%u: SET_BAUD_RATE BaudRate=%lu",
                    com, (unsigned long)RdcuClUtGet32(b));
    } else if (code == IOCTL_SERIAL_PURGE && size >= sizeof(ULONG)) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrnt: COM%u: PURGE mask=0x%08lX",
                    com, (unsigned long)RdcuClUtGet32(b));
    } else {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrnt: COM%u: IOCTL 0x%08lX short input length=%lu",
                    com, (unsigned long)code, (unsigned long)size);
    }
}

/* The host logger queues a line at up to DISPATCH_LEVEL. The completing
   path owns the IRP here and has released the port and cancel locks. */
static void NtTraceComplete(PIRP Irp, NTSTATUS status, ULONG_PTR info)
{
    static const char *const reasons[] = {
        "count reached", "immediate timeout mode", "first byte received",
        "first-byte timeout", "total timeout", "interval timeout"
    };
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(Irp);
    unsigned com;

    if (sl->MajorFunction == IRP_MJ_DEVICE_CONTROL) {
        if (NT_CONTROL_TRACE(Irp) != NULL)
            NtTraceIoctl((const NT_IOCTL_TRACE *)NT_CONTROL_TRACE(Irp), status, info);
        if (sl->Parameters.DeviceIoControl.IoControlCode == IOCTL_SERIAL_WAIT_ON_MASK &&
            NT_PULLED(Irp) != NULL) {
            ULONG events = info == sizeof(ULONG) ? *(ULONG *)Irp->AssociatedIrp.SystemBuffer : 0;
            RdcuClUtLog(RDCUCL_UT_INFO,
                        "rdcusrnt: COM%u: WAIT_ON_MASK completed mask=0x%08lX status=0x%08lX events=0x%08lX",
                        (unsigned)NT_ULONG(NT_PULLED(Irp)), (unsigned long)NT_ULONG(NT_FAILED(Irp)),
                        (unsigned long)(ULONG)status, (unsigned long)events);
        }
        return;
    }

    if ((sl->MajorFunction != IRP_MJ_READ && sl->MajorFunction != IRP_MJ_WRITE) ||
        NT_RW_TRACE(Irp) == 0)
        return;
    com = (unsigned)NT_RW_TRACE(Irp);
    if (sl->MajorFunction == IRP_MJ_READ) {
        const char *reason = status == STATUS_CANCELLED ? "cancel" :
            status == STATUS_NO_SUCH_DEVICE ? "device gone" :
            reasons[NT_ULONG(NT_PULLED(Irp))];
        if (info == 0)
            RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrnt: COM%u: read completed status=0x%08lX bytes=0 ring=%lu reason=%s",
                        com, (unsigned long)(ULONG)status, (unsigned long)NT_RW_DETAIL(Irp), reason);
        else
            RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrnt: COM%u: read completed status=0x%08lX bytes=%lu reason=%s",
                        com, (unsigned long)(ULONG)status, (unsigned long)info, reason);
    } else {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrnt: COM%u: write completed status=0x%08lX bytes=%lu",
                    com, (unsigned long)(ULONG)status, (unsigned long)info);
    }
}

static NTSTATUS NtDone(PIRP Irp, NTSTATUS s, ULONG_PTR info)
{
    NtTraceComplete(Irp, s, info);
    Irp->IoStatus.Status = s;
    Irp->IoStatus.Information = info;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return s;
}

static void NtCompleteServed(PIRP irp)
{
    NtTraceComplete(irp, irp->IoStatus.Status, irp->IoStatus.Information);
    IoCompleteRequest(irp, IO_SERIAL_INCREMENT);
}

static void NtCompleteList(LIST_ENTRY *Done)
{
    PLIST_ENTRY e;
    PIRP irp;

    /* RemoveHeadList is a statement in the kits of NT 4.0 and 2000 */
    while (!IsListEmpty(Done)) {
        e = RemoveHeadList(Done);
        irp = CONTAINING_RECORD(e, IRP, Tail.Overlay.ListEntry);
        NtCompleteServed(irp);
    }
}

/* A wait of ms at PASSIVE_LEVEL. */
static void NtSleep(ULONG ms)
{
    LARGE_INTEGER due;

    due.QuadPart = -(LONGLONG)ms * 10000;
    (void)KeDelayExecutionThread(KernelMode, FALSE, &due);
}

static NT_PORT *NtOf(PDEVICE_OBJECT Dev)
{
    NT_PORT *p;
    KIRQL irql;

    KeAcquireSpinLock(&NtListLock, &irql);
    for (p = NtList; p != NULL && p->Self != Dev && p->Fdo != Dev; p = p->Next) {
    }
    KeReleaseSpinLock(&NtListLock, irql);
    return p;
}

static NT_PORT *NtOfCore(RDCUSR_PORT *Core)
{
    NT_PORT *p;
    KIRQL irql;

    KeAcquireSpinLock(&NtListLock, &irql);
    for (p = NtList; p != NULL && !(p->InUse && p->Core == Core); p = p->Next) {
    }
    KeReleaseSpinLock(&NtListLock, irql);
    return p;
}

/* ------------------------------------------------------------------ */
/* Admission (record 0038, section 2)                                 */
/* ------------------------------------------------------------------ */

static BOOLEAN NtEnter(NT_PORT *p)
{
    KIRQL irql;
    BOOLEAN ok;

    KeAcquireSpinLock(&p->Lock, &irql);
    ok = (BOOLEAN)(p->Admit == NT_ADMIT_OPEN && p->Core != NULL);
    if (ok) {
        p->Active++;
    }
    KeReleaseSpinLock(&p->Lock, irql);
    return ok;
}

/* The DPC's kicks: admitted only for the binding and the session it read
   them in (a late DPC asks nothing of a later session or a reused device's
   new port), and counted apart, so that a close waits for them. */
static BOOLEAN NtEnterKick(NT_PORT *p, ULONG gen, ULONG epoch)
{
    KIRQL irql;
    BOOLEAN ok;

    KeAcquireSpinLock(&p->Lock, &irql);
    ok = (BOOLEAN)(p->Admit == NT_ADMIT_OPEN && p->Core != NULL && p->Session && p->KickOpen && gen == p->Gen &&
                   epoch == p->Epoch);
    if (ok) {
        p->Active++;
        p->KickActive++;
    }
    KeReleaseSpinLock(&p->Lock, irql);
    return ok;
}

static void NtExitKick(NT_PORT *p)
{
    KIRQL irql;

    KeAcquireSpinLock(&p->Lock, &irql);
    p->KickActive--;
    KeReleaseSpinLock(&p->Lock, irql);
}

static void NtExit(NT_PORT *p)
{
    KIRQL irql;

    KeAcquireSpinLock(&p->Lock, &irql);
    if (--p->Active == 0 && p->Admit == NT_ADMIT_SHUT) {
        (void)KeSetEvent(&p->Drained, IO_NO_INCREMENT, FALSE);
    }
    KeReleaseSpinLock(&p->Lock, irql);
}

/* ------------------------------------------------------------------ */
/* Queued requests and the cancel handover (section 5.4)              */
/* ------------------------------------------------------------------ */

/* The request is the ender's when its cancel routine is taken back;
   otherwise the cancel routine has it. Port lock held. */
static BOOLEAN NtTake(PIRP Irp)
{
    return (BOOLEAN)(IoSetCancelRoutine(Irp, NULL) != NULL);
}

/* A write taken off the head before its end: no byte of it pulled again,
   and a pull of it in flight orphaned and purged. Port lock held. */
static void NtWriteOff(NT_PORT *p, PIRP Irp)
{
    if (p->PullOut && p->PullIrp == Irp) {
        p->PullOrphan = TRUE;
        p->PullIrp = NULL;
        p->Kicks |= UCK_PURGE_TX;
    }
    if (p->WrHead == Irp) {
        p->WrHead = NULL;
    }
}

/* Port lock held. A pulled byte may already be on the wire. */
static void NtClearXoff(NT_PORT *p)
{
    p->XoffIrp = NULL;
    p->XoffPhase = 0;
}

static void NtEndXoff(NT_PORT *p, NTSTATUS s, LIST_ENTRY *Done)
{
    PIRP irp = p->XoffIrp;

    if (irp == NULL || !NtTake(irp))
        return;
    NtClearXoff(p);
    irp->IoStatus.Status = s;
    irp->IoStatus.Information = 0;
    InsertTailList(Done, &irp->Tail.Overlay.ListEntry);
}

/* Port lock held. Sample at least once per half clock cycle, so the
   longest legal timeout can cross the millisecond clock's wrap. */
static ULONG NtXoffDue(NT_PORT *p, ULONG now, LIST_ENTRY *Done)
{
    ULONG elapsed;

    if (p->XoffPhase == NT_XOFF_COUNTING && p->XoffLeft == 0) {
        NtEndXoff(p, STATUS_SUCCESS, Done);
        return RDCUSR_NT_MAXULONG;
    }
    if (p->XoffPhase != NT_XOFF_COUNTING || p->XoffTimeout == 0)
        return RDCUSR_NT_MAXULONG;
    elapsed = (now - p->XoffStart) & 0xFFFFFFFFUL;
    if (elapsed >= p->XoffTimeout) {
        NtEndXoff(p, STATUS_SERIAL_COUNTER_TIMEOUT, Done);
        return RDCUSR_NT_MAXULONG;
    }
    p->XoffStart = now;
    p->XoffTimeout -= elapsed;
    return p->XoffTimeout > 0x7FFFFFFFUL ? 0x7FFFFFFFUL : p->XoffTimeout;
}

static VOID NtCancel(PDEVICE_OBJECT Dev, PIRP Irp)
{
    NT_PORT *p = (NT_PORT *)Irp->Tail.Overlay.DriverContext[3];
    KIRQL irql;
    ULONG_PTR info = 0;

    (void)Dev;
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    KeAcquireSpinLock(&p->Lock, &irql);
    if (p->WaitIrp == Irp) {
        p->WaitIrp = NULL;
    } else if (p->XoffIrp == Irp) {
        NtClearXoff(p);
    } else {
        /* still on its list: no ender took it (NtTake) */
        RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
        if (IoGetCurrentIrpStackLocation(Irp)->MajorFunction != IRP_MJ_DEVICE_CONTROL)
            info = (ULONG_PTR)NT_DONE(Irp);
        if (IoGetCurrentIrpStackLocation(Irp)->MajorFunction == IRP_MJ_READ)
            NT_SET_RW_DETAIL(Irp, p->RxCount);
        if (p->RdHead == Irp) {
            p->RdHead = NULL;
        }
        NtWriteOff(p, Irp);
    }
    KeReleaseSpinLock(&p->Lock, irql);
    (void)NtDone(Irp, STATUS_CANCELLED, info);
    (void)KeInsertQueueDpc(&p->Dpc, NULL, NULL);
}

/* Queues a request with its cancel routine: FALSE when it was cancelled
   already and is the caller's to complete as cancelled. Marked pending
   first. Port lock held. */
static BOOLEAN NtQueue(NT_PORT *p, PIRP Irp, LIST_ENTRY *List)
{
    Irp->Tail.Overlay.DriverContext[3] = p;
    IoMarkIrpPending(Irp);
    (void)IoSetCancelRoutine(Irp, NtCancel);
    if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL) != NULL) {
        return FALSE;
    }
    if (List != NULL) {
        InsertTailList(List, &Irp->Tail.Overlay.ListEntry);
    }
    return TRUE;
}

/* Ends one queued request with s, onto Done when taken. Port lock held. */
static void NtEndOne(NT_PORT *p, PIRP Irp, NTSTATUS s, LIST_ENTRY *Done)
{
    if (!NtTake(Irp)) {
        return;
    }
    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    if (p->RdHead == Irp) {
        p->RdHead = NULL;
    }
    NtWriteOff(p, Irp);
    Irp->IoStatus.Status = s;
    Irp->IoStatus.Information = IoGetCurrentIrpStackLocation(Irp)->MajorFunction == IRP_MJ_DEVICE_CONTROL ?
        0 : (ULONG_PTR)NT_DONE(Irp);
    if (IoGetCurrentIrpStackLocation(Irp)->MajorFunction == IRP_MJ_READ)
        NT_SET_RW_DETAIL(Irp, p->RxCount);
    InsertTailList(Done, &Irp->Tail.Overlay.ListEntry);
}

/* Ends every request of a list with s (those the cancel routine has stay
   for it). Port lock held. */
static void NtEndList(NT_PORT *p, LIST_ENTRY *List, NTSTATUS s, LIST_ENTRY *Done)
{
    PLIST_ENTRY e = List->Flink;

    while (e != List) {
        PIRP irp = CONTAINING_RECORD(e, IRP, Tail.Overlay.ListEntry);
        e = e->Flink;
        NtEndOne(p, irp, s, Done);
    }
}

/* The wait on a mask ended with what it returns. Port lock held. */
static void NtEndWait(NT_PORT *p, ULONG events, NTSTATUS s, LIST_ENTRY *Done)
{
    PIRP w = p->WaitIrp;

    if (w == NULL || !NtTake(w)) {
        return;
    }
    p->WaitIrp = NULL;
    *(ULONG *)w->AssociatedIrp.SystemBuffer = events;
    w->IoStatus.Status = s;
    w->IoStatus.Information = (s == STATUS_SUCCESS) ? sizeof(ULONG) : 0;
    InsertTailList(Done, &w->Tail.Overlay.ListEntry);
}

/* Every waiting request ended with s. Port lock held. */
static void NtEndAll(NT_PORT *p, NTSTATUS s, LIST_ENTRY *Done)
{
    NtEndList(p, &p->ReadQ, s, Done);
    NtEndList(p, &p->WriteQ, s, Done);
    NtEndWait(p, 0, s, Done);
    NtEndXoff(p, s, Done);
}

/* ------------------------------------------------------------------ */
/* Serving the queues (sections 5.2 and 5.3)                          */
/* ------------------------------------------------------------------ */

/* The CTS hold worked out again; a release owes a pull. Port lock held. */
static void NtCtsHold(NT_PORT *p)
{
    ULONG was = p->Flow.Status & AC_fCtsHold;

    if (RdcuSrNtCtsHold(p->Caps, p->Dcb.BitMask, p->State, p->CtsKnown)) {
        p->Flow.Status |= AC_fCtsHold;
    } else {
        p->Flow.Status &= ~(AC_U32)AC_fCtsHold;
        if (was) {
            p->Kicks |= UCK_TX;
        }
    }
}

/* Feed a read from the ring and record its result when done. Port lock held. */
static int NtServeRead(NT_PORT *p, PIRP irp, const RDCUSR_NT_PLAN *plan,
                       ULONG want, ULONG now, ULONG start, ULONG *last)
{
    ULONG got = NT_ULONG(NT_DONE(irp));
    ULONG act = 0;
    ULONG n = AcRxGet(&p->RxQ, &p->Dcb, &p->Flow,
                      (AC_U8 *)irp->AssociatedIrp.SystemBuffer + got, want - got, &act);
    int r;

    if (n != 0) {
        got += n;
        p->OpenReadBytes += n;
        *last = now;
        p->Kicks |= UCK_RX;
        NT_DONE(irp) = NT_PTR(got);
    }
    if (act & AC_RX_KICK_TX)
        p->Kicks |= UCK_TX;

    r = RdcuSrNtReadDone(plan, want, got, now, start, *last);
    if (r == RDCUSR_NT_WAIT)
        return r;

    irp->IoStatus.Status = (r == RDCUSR_NT_DONE) ? STATUS_SUCCESS : STATUS_TIMEOUT;
    irp->IoStatus.Information = got;
    NT_SET_RW_DETAIL(irp, p->RxCount);
    if (NT_RW_TRACE(irp) != 0 && got < want) {
        unsigned reason;
        if (plan->Mode == RDCUSR_NT_RD_NOW)
            reason = NT_READ_IMMEDIATE;
        else if (plan->Mode == RDCUSR_NT_RD_FIRST)
            reason = r == RDCUSR_NT_DONE ? NT_READ_FIRST_BYTE : NT_READ_FIRST_TIMEOUT;
        else if (plan->Total != 0 && ((now - start) & 0xFFFFFFFFUL) >= plan->Total)
            reason = NT_READ_TOTAL;
        else
            reason = NT_READ_INTERVAL;
        NT_PULLED(irp) = NT_PTR(reason);
    }
    return r;
}

/* Everything that may have become due: the head read fed from the ring
   and ended when done, the head write begun or ended, the wait on a mask
   answered. Returns the ms to the nearest deadline (RDCUSR_NT_MAXULONG
   for none). Port lock held. */
static ULONG NtServe(NT_PORT *p, LIST_ENTRY *Done, ULONG now)
{
    ULONG due = RDCUSR_NT_MAXULONG;
    ULONG d;

    while (!IsListEmpty(&p->ReadQ)) {
        PIRP irp = CONTAINING_RECORD(p->ReadQ.Flink, IRP, Tail.Overlay.ListEntry);
        ULONG want = IoGetCurrentIrpStackLocation(irp)->Parameters.Read.Length;

        if (p->RdHead != irp) {
            p->RdHead = irp;
            RdcuSrNtReadPlan(&p->To, want, &p->RdPlan);
            p->RdStart = now;
            p->RdLast = now;
            NT_DONE(irp) = NT_PTR(0);
        }
        if (NtServeRead(p, irp, &p->RdPlan, want, now, p->RdStart, &p->RdLast) == RDCUSR_NT_WAIT) {
            d = RdcuSrNtReadDue(&p->RdPlan, NT_ULONG(NT_DONE(irp)), now, p->RdStart, p->RdLast);
            if (d < due) {
                due = d;
            }
            break;
        }
        if (!NtTake(irp)) {
            break;                      /* the cancel routine has it */
        }
        RemoveEntryList(&irp->Tail.Overlay.ListEntry);
        p->RdHead = NULL;
        InsertTailList(Done, &irp->Tail.Overlay.ListEntry);
    }

    while (!IsListEmpty(&p->WriteQ)) {
        PIRP irp = CONTAINING_RECORD(p->WriteQ.Flink, IRP, Tail.Overlay.ListEntry);
        PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
        ULONG len;
        ULONG sent;
        NTSTATUS s;

        if (p->XoffPhase == NT_XOFF_COUNTING) {
            (void)NtXoffDue(p, now, Done);
            NtEndXoff(p, STATUS_SERIAL_MORE_WRITES, Done);
        }
        /* A counter owns transmission until its byte is credited. */
        if (p->XoffIrp != NULL)
            break;
        if (sl->MajorFunction == IRP_MJ_DEVICE_CONTROL) {
            const SERIAL_XOFF_COUNTER *xc =
                (const SERIAL_XOFF_COUNTER *)irp->AssociatedIrp.SystemBuffer;

            if (p->PullOut || (p->Flow.Status & AC_fTximmed))
                break;
            RemoveEntryList(&irp->Tail.Overlay.ListEntry);
            p->XoffIrp = irp;
            p->XoffLeft = (ULONG)xc->Counter;
            p->XoffTimeout = xc->Timeout;
            p->XoffPhase = NT_XOFF_QUEUED;
            break;
        }
        len = sl->Parameters.Write.Length;
        if (p->WrHead != irp) {
            if (p->PullOut) {
                break;                  /* an orphaned pull is still on its way */
            }
            p->WrHead = irp;
            p->WrStart = now;
            p->WrTotal = RdcuSrNtWriteTotal(&p->To, len);
            NT_DONE(irp) = NT_PTR(0);
            NT_PULLED(irp) = NT_PTR(0);
            NT_SET_RW_DETAIL(irp, 0);
        }
        sent = NT_ULONG(NT_DONE(irp));
        if (sent >= len) {
            s = STATUS_SUCCESS;
        } else if (NT_RW_DETAIL(irp) != 0) {
            s = STATUS_IO_DEVICE_ERROR;
        } else if (p->WrTotal != 0 && ((now - p->WrStart) & 0xFFFFFFFFUL) >= p->WrTotal) {
            s = STATUS_TIMEOUT;
        } else {
            if (!p->PullOut && NT_ULONG(NT_PULLED(irp)) < len) {
                p->Kicks |= UCK_TX;
            }
            if (p->WrTotal != 0) {
                d = p->WrTotal - ((now - p->WrStart) & 0xFFFFFFFFUL);
                if (d < due) {
                    due = d;
                }
            }
            break;
        }
        if (!NtTake(irp)) {
            break;
        }
        RemoveEntryList(&irp->Tail.Overlay.ListEntry);
        NtWriteOff(p, irp);
        irp->IoStatus.Status = s;
        irp->IoStatus.Information = sent;
        InsertTailList(Done, &irp->Tail.Overlay.ListEntry);
        if (s == STATUS_SUCCESS && IsListEmpty(&p->WriteQ) && !p->PullOut) {
            p->Events |= AC_EV_TXEMPTY & p->WaitMask;
        }
    }

    if (due != RDCUSR_NT_MAXULONG && due < NT_TIMER_MIN_MS)
        due = NT_TIMER_MIN_MS;
    d = NtXoffDue(p, now, Done);
    if (d < due)
        due = d;
    if (p->Flow.FlowPending || (p->Flow.Status & AC_fTximmed) ||
        p->XoffPhase == NT_XOFF_QUEUED) {
        p->Kicks |= UCK_TX;
    }
    if ((p->Events & p->WaitMask) != 0) {
        ULONG ev = p->Events & p->WaitMask;
        if (p->WaitIrp != NULL && NtTake(p->WaitIrp)) {
            PIRP w = p->WaitIrp;
            p->WaitIrp = NULL;
            p->Events = 0;
            *(ULONG *)w->AssociatedIrp.SystemBuffer = ev;
            w->IoStatus.Status = STATUS_SUCCESS;
            w->IoStatus.Information = sizeof(ULONG);
            InsertTailList(Done, &w->Tail.Overlay.ListEntry);
        }
    }
    return due;
}

/* The DPC: the queues served, the timer set for the nearest deadline,
   the kicks owed made through the gate. Also the timer's. */
static void NtDpc(PKDPC Dpc, PVOID Ctx, PVOID A1, PVOID A2)
{
    NT_PORT *p = (NT_PORT *)Ctx;
    LIST_ENTRY done;
    LARGE_INTEGER t;
    ULONG due, kicks, gen, epoch, serial;
    KIRQL irql;

    (void)Dpc;
    (void)A1;
    (void)A2;
    InitializeListHead(&done);
    KeAcquireSpinLock(&p->Lock, &irql);
    if (p->Core == NULL) {
        KeReleaseSpinLock(&p->Lock, irql);
        return;
    }
    due = NtServe(p, &done, RdcuClClockMs());
    kicks = p->Kicks;
    serial = p->FlowSerial;
    p->Kicks = 0;
    gen = p->Gen;
    epoch = p->Epoch;
    if (due != RDCUSR_NT_MAXULONG && p->Admit == NT_ADMIT_OPEN) {
        t.QuadPart = -(LONGLONG)due * 10000;
        (void)KeSetTimer(&p->Timer, t, &p->Dpc);
    } else if (due == RDCUSR_NT_MAXULONG) {
        (void)KeCancelTimer(&p->Timer);
    }
    KeReleaseSpinLock(&p->Lock, irql);
    NtCompleteList(&done);
    if (kicks != 0 && NtEnterKick(p, gen, epoch)) {
        (void)RdcuSrKickOrdered(p->Core, kicks, serial);
        NtExit(p);
        NtExitKick(p);
    }
}

static void NtPoke(NT_PORT *p)
{
    (void)KeInsertQueueDpc(&p->Dpc, NULL, NULL);
}

/* ------------------------------------------------------------------ */
/* The core's callbacks (rdcusrif.h; record 0013, section 5)          */
/* ------------------------------------------------------------------ */

/* Port lock held. The DPC owns counter completion and timer changes. */
static void NtXoffReceive(NT_PORT *p, ULONG bytes)
{
    if (p->XoffPhase == NT_XOFF_COUNTING &&
        (p->XoffTimeout == 0 ||
         ((RdcuClClockMs() - p->XoffStart) & 0xFFFFFFFFUL) < p->XoffTimeout)) {
        if (bytes >= p->XoffLeft)
            p->XoffLeft = 0;
        else
            p->XoffLeft -= bytes;
    }
}

/* The filter runs once even when delivery has to wait for ring space. */
static unsigned long NtRxFilterSpan(NT_PORT *p, AC_U16 state, UCHAR *data, ULONG len)
{
    AC_U32 actions = 0, before, changed, serial = 0;
    KIRQL irql;

    KeAcquireSpinLock(&p->Lock, &irql);
    before = p->Flow.Status;
    /* An errored byte will be quoted as data, even if it equals XON or XOFF. */
    if (p->Escape == 0 || !(state & (AC_SS_PARITY | AC_SS_FRAMING |
                                    (p->CharacterStatus ? AC_SS_BREAK : 0))))
        len = AcRxFilter(&p->Dcb, &p->Flow, data, len, &actions);
    NtXoffReceive(p, len);
    if (actions & AC_RX_KICK_TX)
        p->Kicks |= UCK_TX;
    changed = (before ^ p->Flow.Status) & AC_fXoffHold;
    before = p->Flow.Status;
    if (changed) {
        serial = ++p->FlowSerial;
        p->Kicks &= ~(UCK_TX_HOLD | UCK_TX_RESUME);
    }
    KeReleaseSpinLock(&p->Lock, irql);
    if (changed)
        (void)RdcuSrKickOrdered(p->Core, (before & AC_fXoffHold) ? UCK_TX_HOLD : UCK_TX_RESUME, serial);
    NtPoke(p);
    return len;
}

static unsigned long NtRxFilter(void *ctx, unsigned long run, unsigned char *data,
                                unsigned long len)
{
    (void)run;
    return NtRxFilterSpan((NT_PORT *)ctx, 0, data, len);
}

static unsigned long NtFilterPacket(void *ctx, unsigned long run, unsigned short state,
                                    unsigned char *data, unsigned long len)
{
    (void)run;
    return NtRxFilterSpan((NT_PORT *)ctx, state, data, len);
}

/* Port lock held. Keep escape records intact across wrap and backpressure. */
static void NtRxEvents(NT_PORT *p, AC_U32 before, AC_U32 ev)
{
    AC_U32 threshold = p->RxSize * 4 / 5;

    p->OpenRxBytes += p->RxCount - before;
    if (before <= threshold && p->RxCount > threshold) {
        ev |= RDCUSR_NT_EV_RX80FULL;
    }
    p->Events |= ev & p->WaitMask;
}

static void NtRxRaw(NT_PORT *p, const UCHAR *data, AC_U32 len, AC_U32 *ev)
{
    (void)AcTxPut(&p->RxQ, data, len);
    *ev |= AC_EV_RXCHAR;
    if ((p->Dcb.BitMask & AC_fInX) && !(p->Flow.Status & AC_fXoffSent) &&
        p->RxSize - p->RxCount < p->Dcb.XoffLim) {
        p->Flow.FlowChar = (UCHAR)p->Dcb.XoffChar;
        p->Flow.FlowPending = 1;
        p->Flow.Status |= AC_fXoffSent;
        p->Kicks |= UCK_TX;
    }
}

static AC_U32 NtRxPayload(NT_PORT *p, const UCHAR *data, AC_U32 len, AC_U32 *ev)
{
    AC_U32 act = 0, n = 0;

    while (n < len) {
        AC_U32 before = p->RxCount;
        AC_U32 span = len - n;
        AC_U32 used;

        if (p->Escape != 0) {
            const UCHAR *start = data + n;
            for (span = 0; n + span < len && start[span] != p->Escape; span++)
                ;
            if (span == 0) {
                UCHAR escaped[2];
                if (p->RxSize - p->RxCount < sizeof(escaped))
                    break;
                escaped[0] = p->Escape;
                escaped[1] = SERIAL_LSRMST_ESCAPE;
                NtRxRaw(p, escaped, sizeof(escaped), ev);
                NtXoffReceive(p, 1); /* the original byte was counted by the filter */
                if (p->Escape == (UCHAR)p->Dcb.EvtChar1)
                    *ev |= AC_EV_RXFLAG;
                p->RxStat++;
                n++;
                continue;
            }
        }
        used = AcRxPutFiltered(&p->RxQ, &p->Dcb, &p->Flow, data + n, span, ev, &act);
        p->RxStat += p->RxCount - before;
        n += used;
        if (used < span)
            break;
    }
    if (act & AC_RX_KICK_TX)
        p->Kicks |= UCK_TX;
    return n;
}

static unsigned long NtRxData(void *ctx, unsigned long run, const unsigned char *data, unsigned long len)
{
    NT_PORT *p = (NT_PORT *)ctx;
    AC_U32 ev = 0, n, before;
    KIRQL irql;

    (void)run;
    KeAcquireSpinLock(&p->Lock, &irql);
    before = p->RxCount;
    n = NtRxPayload(p, data, len, &ev);
    NtRxEvents(p, before, ev & NT_COMMON_EVENTS);
    KeReleaseSpinLock(&p->Lock, irql);
    NtPoke(p);
    return n;
}

/* 16550 LSR bits (serial sample, isr.c). Packet status is placed at the
   start of its payload. Standalone notifications have no associated byte. */
static int NtInsertStatus(NT_PORT *p, BOOLEAN modem, UCHAR msr, AC_U16 state,
                          const UCHAR *data, AC_U32 len, AC_U32 *ev)
{
    UCHAR seq[7], lsr = 0;
    AC_U32 n = 0;

    if (p->Escape == 0)
        return 0;
    if (modem) {
        seq[n++] = p->Escape;
        seq[n++] = SERIAL_LSRMST_MST;
        seq[n++] = msr;
    }
    if (state & AC_SS_OVERRUN) lsr |= 0x02;
    if (state & AC_SS_PARITY)  lsr |= 0x04;
    if (state & AC_SS_FRAMING) lsr |= 0x08;
    if (state & AC_SS_BREAK)   lsr |= 0x10;
    if (lsr != 0) {
        seq[n++] = p->Escape;
        seq[n++] = (UCHAR)(len ? SERIAL_LSRMST_LSR_DATA : SERIAL_LSRMST_LSR_NODATA);
        seq[n++] = (UCHAR)(lsr | (len ? 1 : 0));
        if (len)
            seq[n++] = *data;
    }
    if (p->RxSize - p->RxCount < n)
        return -1;
    if (n != 0) {
        NtRxRaw(p, seq, n, ev);
        NtXoffReceive(p, n - (len && lsr != 0));
    }
    if (len && lsr != 0) {
        if (*data == (UCHAR)p->Dcb.EvtChar1)
            *ev |= AC_EV_RXFLAG;
        p->RxStat++;
        return 1;
    }
    return 0;
}

static long NtRxPacket(void *ctx, unsigned long run, unsigned short state,
                       int first, const unsigned char *data, unsigned long len)
{
    NT_PORT *p = (NT_PORT *)ctx;
    AC_U32 ev = 0, before, n = 0;
    AC_U16 errors = (AC_U16)(state & (AC_SS_PARITY | AC_SS_FRAMING | AC_SS_BREAK));
    KIRQL irql;

    (void)run;
    KeAcquireSpinLock(&p->Lock, &irql);
    before = p->RxCount;
    if (first) {
        AC_U32 changes = 0, ce = 0;
        UCHAR msr = AcStateToMsr(p->PacketState, state, &changes, &ce);
        AC_U16 separate = (AC_U16)(state & AC_SS_OVERRUN);
        if (len == 0)
            separate |= errors;
        if (NtInsertStatus(p, (BOOLEAN)(!p->CharacterStatus && (changes & NT_MODEM_EVENTS) != 0),
                           msr, separate, NULL, 0, &ev) < 0) {
            KeReleaseSpinLock(&p->Lock, irql);
            return -1;
        }
        p->PacketState = state;
    }
    if (p->Escape == 0 || errors == 0) {
        n = NtRxPayload(p, data, len, &ev);
    } else {
        /* The FTDI reports parity and framing by packet. BREAK belongs
           to the final NUL of the packet (ftdi_process_packet). */
        while (n < len) {
            AC_U16 error = errors;
            if (!p->CharacterStatus && (n + 1 != len || data[n] != 0))
                error &= (AC_U16)~AC_SS_BREAK;
            if (error == 0) {
                if (NtRxPayload(p, data + n, 1, &ev) == 0)
                    break;
            } else if (NtInsertStatus(p, FALSE, 0, error, data + n, 1, &ev) < 0) {
                break;
            }
            n++;
        }
    }
    NtRxEvents(p, before, ev & NT_COMMON_EVENTS);
    KeReleaseSpinLock(&p->Lock, irql);
    NtPoke(p);
    return (long)n;
}

/* Session callback, with the upper port lock acquired here. */
static int NtFlowPull(void *ctx, unsigned long run, unsigned char *byte)
{
    NT_PORT *p = (NT_PORT *)ctx;
    KIRQL irql;
    int have;

    (void)run;
    KeAcquireSpinLock(&p->Lock, &irql);
    have = AcTxFlow(&p->Flow, byte);
    KeReleaseSpinLock(&p->Lock, irql);
    return have;
}

/* Session callback, with the upper port lock acquired here. */
static void NtFlowRequeue(void *ctx, unsigned long run, unsigned char byte)
{
    NT_PORT *p = (NT_PORT *)ctx;
    KIRQL irql;

    (void)run;
    KeAcquireSpinLock(&p->Lock, &irql);
    AcTxFlowRequeue(&p->Flow, byte);
    KeReleaseSpinLock(&p->Lock, irql);
}

static unsigned long NtTxPull(void *ctx, unsigned long run, unsigned char *buf, unsigned long max)
{
    NT_PORT *p = (NT_PORT *)ctx;
    ULONG prefix, data = 0, len, at;
    PIRP w;
    KIRQL irql;

    (void)run;
    KeAcquireSpinLock(&p->Lock, &irql);
    if (p->PullOut) {
        KeReleaseSpinLock(&p->Lock, irql);
        return 0;
    }
    prefix = (p->Caps & UCIF_CAP_FLOW_TX) ? AcTxData(&p->TxNone, &p->Flow, buf, max)
                                         : AcTxPull(&p->TxNone, &p->Flow, buf, max);
    if (p->XoffPhase == NT_XOFF_QUEUED && prefix < max) {
        const SERIAL_XOFF_COUNTER *xc =
            (const SERIAL_XOFF_COUNTER *)p->XoffIrp->AssociatedIrp.SystemBuffer;

        p->XoffIndex = (UCHAR)prefix;
        buf[prefix++] = xc->XoffChar;
        p->XoffPhase = NT_XOFF_PULLED;
    }
    w = p->WrHead;
    if (w != NULL && !(p->Flow.Status & (AC_fXoffHold | AC_fCtsHold))) {
        len = IoGetCurrentIrpStackLocation(w)->Parameters.Write.Length;
        at = NT_ULONG(NT_PULLED(w));
        data = len - at;
        if (data > max - prefix) {
            data = max - prefix;
        }
        NtCopy(buf + prefix, (const UCHAR *)w->AssociatedIrp.SystemBuffer + at, data);
        NT_PULLED(w) = NT_PTR(at + data);
    }
    if (prefix + data != 0) {
        p->PullOut = TRUE;
        p->PullOrphan = FALSE;
        p->PullPrefix = prefix;
        p->PullData = data;
        p->PullIrp = (data != 0) ? w : NULL;
    }
    KeReleaseSpinLock(&p->Lock, irql);
    return prefix + data;
}

static void NtTxDone(void *ctx, unsigned long run, unsigned long sent, unsigned long idle)
{
    NT_PORT *p = (NT_PORT *)ctx;
    ULONG credit;
    KIRQL irql;
    LIST_ENTRY done;

    (void)run;
    (void)idle;
    InitializeListHead(&done);
    KeAcquireSpinLock(&p->Lock, &irql);
    if (p->XoffPhase == NT_XOFF_PULLED) {
        if (sent <= p->XoffIndex)
            NtEndXoff(p, STATUS_IO_DEVICE_ERROR, &done);
        else {
            p->XoffStart = RdcuClClockMs();
            p->XoffPhase = NT_XOFF_COUNTING;
        }
    }
    if (p->PullOut) {
        credit = RdcuSrNtTxCredit(p->PullPrefix, p->PullData, sent);
        if (!p->PullOrphan && p->PullIrp != NULL && p->PullIrp == p->WrHead) {
            NT_DONE(p->WrHead) = NT_PTR(NT_ULONG(NT_DONE(p->WrHead)) + credit);
            if (sent < p->PullPrefix + p->PullData) {
                NT_SET_RW_DETAIL(p->WrHead, 1);
            }
        }
        p->TxStat += credit;
        p->PullOut = FALSE;
        p->PullOrphan = FALSE;
        p->PullIrp = NULL;
    }
    KeReleaseSpinLock(&p->Lock, irql);
    NtCompleteList(&done);
    NtPoke(p);
}

static void NtSerialState(void *ctx, unsigned long run, unsigned short state)
{
    NT_PORT *p = (NT_PORT *)ctx;
    AC_U32 ev = 0, ce = 0;
    KIRQL irql;

    (void)run;
    KeAcquireSpinLock(&p->Lock, &irql);
    p->Msr = AcStateToMsr((AC_U16)p->State, state, &ev, &ce);
    if (!p->PacketStatus || (state & UCIF_SS_RX_LOST)) {
        AC_U32 before = p->RxCount;
        /* FTDI packet callbacks own modem and line insertion. Fintek
           character callbacks own line insertion; modem status is separate. */
        AC_U16 insert = (AC_U16)(p->PacketStatus ? AC_SS_OVERRUN : state);
        if (p->CharacterStatus && !(state & UCIF_SS_RX_LOST))
            insert = 0;
        if (NtInsertStatus(p, (BOOLEAN)(!p->PacketStatus && (ev & NT_MODEM_EVENTS)),
                           p->Msr, insert, NULL, 0, &ev) < 0) {
            p->Errors |= AC_CE_RXOVER;
            ev |= AC_EV_ERR;
        }
        NtRxEvents(p, before, 0);
    }
    p->State = state & ~UCIF_SS_RX_LOST;
    p->CtsKnown = TRUE;
    p->Errors |= ce;
    p->FrameStat += (ce & AC_CE_FRAME) != 0;
    p->OverrunStat += (ce & AC_CE_OVERRUN) != 0;
    p->ParityStat += (ce & AC_CE_RXPARITY) != 0;
    /* The Win16 modem level bits overlap unrelated NT events. */
    ev &= NT_COMMON_EVENTS;
    p->Events |= ev & p->WaitMask;
    NtCtsHold(p);
    KeReleaseSpinLock(&p->Lock, irql);
    NtPoke(p);
}

static void NtGone(void *ctx, unsigned long run)
{
    NT_PORT *p = (NT_PORT *)ctx;
    LIST_ENTRY done;
    KIRQL irql;

    (void)run;
    InitializeListHead(&done);
    KeAcquireSpinLock(&p->Lock, &irql);
    p->Gone = TRUE;
    NtEndAll(p, STATUS_NO_SUCH_DEVICE, &done);
    KeReleaseSpinLock(&p->Lock, irql);
    NtCompleteList(&done);
}

/* ------------------------------------------------------------------ */
/* Settings and lines (section 5.4)                                   */
/* ------------------------------------------------------------------ */

/* The core's answer as a request's status. AC_IE_DEFAULT and RDCUCL_E_GONE
   are both -5, so -5 is a refused setting unless the core said Gone. */
static NTSTATUS NtStatusOf(NT_PORT *p, long rc)
{
    if (rc == 0) {
        return STATUS_SUCCESS;
    }
    if (rc == RDCUCL_E_NOT_SUPPLIED)
        return STATUS_NOT_SUPPORTED;
    if (rc == RDCUCL_E_GONE && p->Gone) {
        return STATUS_NO_SUCH_DEVICE;
    }
    if (rc == AC_IE_DEFAULT || rc == AC_IE_BYTESIZE || rc == AC_IE_BAUDRATE || rc == AC_IE_INVALIDPARAM ||
        rc == AC_IE_EXTINVALID) {
        return STATUS_INVALID_PARAMETER;
    }
    return STATUS_UNSUCCESSFUL;
}

#define NT_SET_BAUD     1
#define NT_SET_LINE     2
#define NT_SET_CHARS    3
#define NT_SET_FLOW     4
#define NT_SET_ALL      5

/* A SET: a candidate copy of the settings changed by the pure part, given
   to the core, and made the port's only when the core takes it. Under
   CtlGate. PASSIVE_LEVEL. */
static NTSTATUS NtSet(NT_PORT *p, ULONG what, const void *in)
{
    AC_DCB cand;
    unsigned long mask = 0;
    long rc = 0;
    NTSTATUS s;
    KIRQL irql;
    UCHAR escape;

    (void)KeWaitForSingleObject(&p->CtlGate, Executive, KernelMode, FALSE, NULL);
    KeAcquireSpinLock(&p->Lock, &irql);
    cand = p->Dcb;
    escape = p->Escape;
    KeReleaseSpinLock(&p->Lock, irql);
    switch (what) {
    case NT_SET_BAUD:
        rc = RdcuSrNtSetBaud(&cand, &mask, ((const SERIAL_BAUD_RATE *)in)->BaudRate);
        break;
    case NT_SET_LINE:
        rc = RdcuSrNtSetLine(&cand, &mask, (const RDCUSR_NT_LINE *)in);
        break;
    case NT_SET_CHARS:
        rc = RdcuSrNtSetChars(&cand, &mask, (const RDCUSR_NT_CHARS *)in);
        if (escape && (escape == cand.XonChar || escape == cand.XoffChar))
            rc = AC_IE_DEFAULT;
        break;
    case NT_SET_FLOW:
        rc = RdcuSrNtSetHandflow(&cand, &mask, (const RDCUSR_NT_HANDFLOW *)in);
        if (escape && (((const RDCUSR_NT_HANDFLOW *)in)->FlowReplace & SERIAL_ERROR_CHAR))
            rc = AC_IE_DEFAULT;
        break;
    default:
        mask = AC_mBaudRate | AC_mBitMask | AC_mXonLim | AC_mXoffLim | AC_mByteSize | AC_mParity | AC_mStopBits |
               AC_mXonChar | AC_mXoffChar | AC_mErrorChar | AC_mEofChar | AC_mEvtChar1 | AC_mEvtChar2;
        break;
    }
    if (rc != 0) {
        s = STATUS_INVALID_PARAMETER;
    } else if (NtEnter(p)) {
        rc = RdcuSrSetState(p->Core, &cand, mask);
        NtExit(p);
        s = NtStatusOf(p, rc);
    } else {
        s = STATUS_NO_SUCH_DEVICE;
    }
    if (NT_SUCCESS(s)) {
        KeAcquireSpinLock(&p->Lock, &irql);
        p->Dcb = cand;
        if (what == NT_SET_FLOW) {
            p->Hf = *(const RDCUSR_NT_HANDFLOW *)in;
        } else if (what == NT_SET_CHARS) {
            p->Chars = *(const RDCUSR_NT_CHARS *)in;
        }
        NtCtsHold(p);
        KeReleaseSpinLock(&p->Lock, irql);
        NtPoke(p);
    }
    (void)KeSetEvent(&p->CtlGate, IO_NO_INCREMENT, FALSE);
    return s;
}

/* One control operation, in call order: a full queue waited out with the
   gate held. A single-line change checks the current handflow under the
   same gate and keeps the other line at its current level. PASSIVE_LEVEL. */
static NTSTATUS NtControl(NT_PORT *p, ULONG op, ULONG value, ULONG manualLine)
{
    UCIF_OP o;
    long rc = RDCUSR_E_FULL;
    ULONG i;
    KIRQL irql;

    NtZero(&o, sizeof(o));
    o.Op = op;
    (void)KeWaitForSingleObject(&p->CtlGate, Executive, KernelMode, FALSE, NULL);
    if (op == UCOP_CONTROL) {
        ULONG rts;

        KeAcquireSpinLock(&p->Lock, &irql);
        rts = p->Hf.FlowReplace & SERIAL_RTS_MASK;

        if ((manualLine == SERIAL_DTR_STATE && (p->Hf.ControlHandShake & SERIAL_DTR_MASK) == SERIAL_DTR_HANDSHAKE) ||
            (manualLine == SERIAL_RTS_STATE && (rts == SERIAL_RTS_HANDSHAKE || rts == SERIAL_TRANSMIT_TOGGLE))) {
            KeReleaseSpinLock(&p->Lock, irql);
            (void)KeSetEvent(&p->CtlGate, IO_NO_INCREMENT, FALSE);
            return STATUS_INVALID_PARAMETER;
        }
        if (manualLine) {
            value |= RdcuSrNtLines(&p->Dcb) & ~manualLine;
        }
        KeReleaseSpinLock(&p->Lock, irql);
    }
    o.Value = value;
    for (i = 0; i < NT_CTL_STEPS; i++) {
        if (!NtEnter(p)) {
            rc = RDCUCL_E_GONE;
            break;
        }
        rc = RdcuSrControl(p->Core, &o);
        NtExit(p);
        if (rc != RDCUSR_E_FULL) {
            break;
        }
        NtSleep(NT_STEP_MS);
    }
    if (rc == 0) {
        KeAcquireSpinLock(&p->Lock, &irql);
        if (op == UCOP_CONTROL) {
            RdcuSrNtSetLines(&p->Dcb, value);
        } else if (op == UCOP_BREAK) {
            p->Break = (BOOLEAN)(value != 0);
        }
        KeReleaseSpinLock(&p->Lock, irql);
    }
    (void)KeSetEvent(&p->CtlGate, IO_NO_INCREMENT, FALSE);
    if (rc == RDCUSR_E_FULL) {
        return STATUS_DEVICE_BUSY;
    }
    if (rc == RDCUCL_E_GONE) {
        return STATUS_NO_SUCH_DEVICE;
    }
    return rc == 0 ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}

/* ------------------------------------------------------------------ */
/* Open, cleanup, close                                               */
/* ------------------------------------------------------------------ */

/* A new session's state: settings as serial.sys's defaults (WINUSB 1.4,
   NtSerialCreate 1247-1257 and the open, 857-865), queues empty. Port lock
   held. */
static void NtFresh(NT_PORT *p)
{
    AC_U32 ev = 0, ce = 0;

    p->FlowSerial = 0;
    AcDefaultDcb(&p->Dcb, RDCUSR_NT_RXRING);
    p->Hf.ControlHandShake = SERIAL_DTR_CONTROL;
    p->Hf.FlowReplace = SERIAL_RTS_CONTROL;
    p->Hf.XonLimit = (LONG)p->Dcb.XonLim;
    p->Hf.XoffLimit = (LONG)p->Dcb.XoffLim;
    NtZero(&p->Chars, sizeof(p->Chars));
    p->Chars.XonChar = 0x11;
    p->Chars.XoffChar = 0x13;
    NtZero(&p->To, sizeof(p->To));
    NtZero(&p->Flow, sizeof(p->Flow));
    p->Break = FALSE;
    p->Escape = 0;
    p->PacketState = 0;
    p->CtsKnown = FALSE;
    p->State = 0;
    /* the lines of a SERIAL_STATE of 0 until the core gives one: CTS on
       unless a module says it is off (rdcusrac.h, AC_SS_NOCTS) */
    p->Msr = (UCHAR)(AcStateToMsr(0, 0, &ev, &ce) & 0xF0);
    p->Errors = 0;
    p->WaitMask = 0;
    p->Events = 0;
    p->Kicks = 0;
    p->Epoch++;
    p->KickOpen = FALSE;
    p->Cleaned = FALSE;
    p->Gone = FALSE;
    AcQueueClear(&p->RxQ);
    p->RdHead = NULL;
    p->WrHead = NULL;
    p->PullOut = FALSE;
    p->PullOrphan = FALSE;
    p->PullIrp = NULL;
}

/* The device back on the free list: no port, no handle. Port lock held. */
static void NtFree(NT_PORT *p)
{
    p->Core = NULL;
    p->Fdo = NULL;
    p->InUse = FALSE;
    p->Session = FALSE;
    p->Open = FALSE;
}

static NTSTATUS NtCreate(NT_PORT *p, PDEVICE_OBJECT Dev, PIRP Irp)
{
    KIRQL irql;
    NTSTATUS s;
    long rc = RDCUSR_E_BUSY;
    ULONG i, gen;

    KeAcquireSpinLock(&p->Lock, &irql);
    if ((p->Self != Dev && p->Fdo != Dev) || !p->InUse || p->Admit != NT_ADMIT_OPEN || p->Queries) {
        KeReleaseSpinLock(&p->Lock, irql);
        return NtDone(Irp, STATUS_NO_SUCH_DEVICE, 0);
    }
    if (p->Open) {
        KeReleaseSpinLock(&p->Lock, irql);
        return NtDone(Irp, STATUS_ACCESS_DENIED, 0);  /* serial ports are exclusive */
    }
    p->Open = TRUE;
    p->IoctlTraceCount = 0;
    p->ReadTraceCount = 0;
    p->WriteTraceCount = 0;
    p->WaitTraceCount = 0;
    p->SettingTraceCount = 0;
    p->CommStatusTraceCount = 0;
    p->PurgeTraceCount = 0;
    p->OpenRxBytes = 0;
    p->OpenReadBytes = 0;
    gen = p->Gen;
    NtFresh(p);
    KeReleaseSpinLock(&p->Lock, irql);

    for (i = 0; i < NT_OPEN_STEPS; i++) {
        /* Open still reserves the slot while a retry sleeps. Only the
           binding that accepted this CREATE can supply its session. */
        KeAcquireSpinLock(&p->Lock, &irql);
        if (p->Admit != NT_ADMIT_OPEN || p->Core == NULL || gen != p->Gen) {
            KeReleaseSpinLock(&p->Lock, irql);
            rc = RDCUCL_E_GONE;
            break;
        }
        p->Active++;
        KeReleaseSpinLock(&p->Lock, irql);
        rc = RdcuSrOpen(p->Core, &p->Cb.Tx.Rx.Rx.Base);
        if (rc == 0) {
            /* before the admission is let go: a Left after it sees the
               session and keeps the block for this open's close */
            KeAcquireSpinLock(&p->Lock, &irql);
            p->Session = TRUE;
            p->KickOpen = TRUE;
            NtCtsHold(p);
            KeReleaseSpinLock(&p->Lock, irql);
        }
        NtExit(p);
        if (rc != RDCUSR_E_BUSY) {
            break;
        }
        NtSleep(NT_STEP_MS);
    }
    if (rc != 0) {
        KeAcquireSpinLock(&p->Lock, &irql);
        p->Open = FALSE;
        if (p->Admit == NT_ADMIT_NONE) {
            NtFree(p);                  /* the port left while the open waited */
        }
        KeReleaseSpinLock(&p->Lock, irql);
        return NtDone(Irp, rc == RDCUSR_E_BUSY ? STATUS_DEVICE_BUSY : STATUS_NO_SUCH_DEVICE, 0);
    }
    /* the whole default settings, DTR and RTS on, as WINUSB 1.4's open
       (863); a refusal is logged and the port stays open */
    s = NtSet(p, NT_SET_ALL, NULL);
    if (!NT_SUCCESS(s)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrnt: COM%u: the default settings were not taken, %08lx\n",
                    (unsigned)p->Com, (unsigned long)s);
    }
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrnt: COM%u: open",
                (unsigned)p->Com);
    return NtDone(Irp, STATUS_SUCCESS, 0);
}

static NTSTATUS NtCleanup(NT_PORT *p, PIRP Irp)
{
    LIST_ENTRY done;
    KIRQL irql;

    InitializeListHead(&done);
    KeAcquireSpinLock(&p->Lock, &irql);
    p->Cleaned = TRUE;
    NtEndAll(p, STATUS_CANCELLED, &done);
    KeReleaseSpinLock(&p->Lock, irql);
    NtCompleteList(&done);
    NtPoke(p);
    return NtDone(Irp, STATUS_SUCCESS, 0);
}

static NTSTATUS NtClose(NT_PORT *p, PIRP Irp)
{
    KIRQL irql;
    ULONG a, com, received, read;
    BOOLEAN entered = FALSE, session, brk;

    /* a close during the detach waits for Left (record 0038, section 2) */
    for (;;) {
        KeAcquireSpinLock(&p->Lock, &irql);
        a = p->Admit;
        if (a == NT_ADMIT_OPEN && p->Core != NULL && p->Session) {
            p->Active++;
            entered = TRUE;
        }
        session = p->Session;
        brk = p->Break;
        if (a != NT_ADMIT_SHUT) {
            /* no kick of this session is admitted from here */
            p->KickOpen = FALSE;
            p->Epoch++;
            p->Kicks = 0;
        }
        KeReleaseSpinLock(&p->Lock, irql);
        if (a != NT_ADMIT_SHUT) {
            break;
        }
        (void)KeWaitForSingleObject(&p->LeftEv, Executive, KernelMode, FALSE, NULL);
    }
    /* the kicks admitted before the epoch moved on end before the core's
       session does */
    while (p->KickActive != 0) {
        NtSleep(1);
    }
    if (session && p->Core != NULL) {
        if (entered && brk) {
            UCIF_OP o;
            NtZero(&o, sizeof(o));
            o.Op = UCOP_BREAK;
            (void)RdcuSrControl(p->Core, &o);   /* best effort: break off before the close */
        }
        (void)RdcuSrClose(p->Core, RDCUSR_RUN_NONE);
    }
    KeAcquireSpinLock(&p->Lock, &irql);
    com = p->Com;
    received = p->OpenRxBytes;
    read = p->OpenReadBytes;
    p->Session = FALSE;
    p->Open = FALSE;
    if (p->Admit == NT_ADMIT_NONE) {
        NtFree(p);                      /* the port has left: the device is free again */
    }
    KeReleaseSpinLock(&p->Lock, irql);
    if (entered) {
        NtExit(p);
    }
    if (session)
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrnt: COM%u: close received=%lu read=%lu",
                    (unsigned)com, (unsigned long)received, (unsigned long)read);
    return NtDone(Irp, STATUS_SUCCESS, 0);
}

/* ------------------------------------------------------------------ */
/* Reads and writes                                                   */
/* ------------------------------------------------------------------ */

/* XOFF counters can still be in WriteQ or already owned by the DPC. */
static BOOLEAN NtCounterPending(const NT_PORT *p)
{
    PLIST_ENTRY e;

    if (p->XoffIrp != NULL)
        return TRUE;
    for (e = p->WriteQ.Flink; e != &p->WriteQ; e = e->Flink) {
        PIRP irp = CONTAINING_RECORD(e, IRP, Tail.Overlay.ListEntry);
        if (IoGetCurrentIrpStackLocation(irp)->MajorFunction == IRP_MJ_DEVICE_CONTROL)
            return TRUE;
    }
    return FALSE;
}

static NTSTATUS NtReadWrite(NT_PORT *p, PIRP Irp, BOOLEAN rd)
{
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(Irp);
    ULONG len = rd ? sl->Parameters.Read.Length : sl->Parameters.Write.Length;
    KIRQL irql;
    BOOLEAN queued;
    ULONG com = 0, ring = 0;
    ULONG *count = rd ? &p->ReadTraceCount : &p->WriteTraceCount;
    RDCUSR_NT_TIMEOUTS timeouts;

    NT_DONE(Irp) = NT_PTR(0);
    NT_PULLED(Irp) = NT_PTR(NT_READ_COUNT);
    NT_FAILED(Irp) = NT_PTR(0);
    KeAcquireSpinLock(&p->Lock, &irql);
    if (rd) {
        ring = p->RxCount;
        NT_FAILED(Irp) = NT_PTR(ring);
    }
    if (RdcuClUtLevel >= RDCUCL_UT_INFO && p->Open && p->Com != 0 &&
        *count < NT_TRACE_REQUESTS) {
        (*count)++;
        com = p->Com;
        NT_FAILED(Irp) = NT_PTR((com << 24) | ring);
        timeouts = p->To;
    }
    if (len == 0 || !p->Session || p->Gone || p->Cleaned) {
        NTSTATUS status = len == 0 ? STATUS_SUCCESS :
            (!p->Session || p->Gone ? STATUS_NO_SUCH_DEVICE : STATUS_CANCELLED);
        KeReleaseSpinLock(&p->Lock, irql);
        return NtDone(Irp, status, 0);
    }
    if (rd && IsListEmpty(&p->ReadQ) && !Irp->Cancel) {
        RDCUSR_NT_PLAN plan;
        ULONG now = RdcuClClockMs(), last = now;

        RdcuSrNtReadPlan(&p->To, len, &plan);
        if (RdcuSrNtReadDone(&plan, len, ring, now, now, now) == RDCUSR_NT_DONE &&
            !NtCounterPending(p)) {
            BOOLEAN kick;

            (void)NtServeRead(p, Irp, &plan, len, now, now, &last);
            kick = (BOOLEAN)(p->Kicks != 0);
            KeReleaseSpinLock(&p->Lock, irql);
            if (com != 0)
                NtTraceTimeouts(com, "read inline", len, ring, &timeouts);
            if (kick)
                NtPoke(p);
            NtCompleteServed(Irp);
            return STATUS_SUCCESS;
        }
    }
    queued = NtQueue(p, Irp, rd ? &p->ReadQ : &p->WriteQ);
    KeReleaseSpinLock(&p->Lock, irql);
    if (queued && com != 0)
        NtTraceTimeouts(com, rd ? "read queued" : "write queued", len, ring, &timeouts);
    if (!queued)
        (void)NtDone(Irp, STATUS_CANCELLED, 0);
    NtPoke(p);
    return STATUS_PENDING;
}

/* ------------------------------------------------------------------ */
/* Device controls (section 5.5)                                      */
/* ------------------------------------------------------------------ */

/* A request that only reads the port's settings or state. */
static BOOLEAN NtReads(ULONG code)
{
    switch (code) {
    case IOCTL_SERIAL_GET_BAUD_RATE:
    case IOCTL_SERIAL_GET_LINE_CONTROL:
    case IOCTL_SERIAL_GET_HANDFLOW:
    case IOCTL_SERIAL_GET_CHARS:
    case IOCTL_SERIAL_GET_TIMEOUTS:
    case IOCTL_SERIAL_GET_DTRRTS:
    case IOCTL_SERIAL_GET_MODEM_CONTROL:
    case IOCTL_SERIAL_GET_MODEMSTATUS:
    case IOCTL_SERIAL_GET_COMMSTATUS:
    case IOCTL_SERIAL_GET_WAIT_MASK:
    case IOCTL_SERIAL_GET_PROPERTIES:
    case IOCTL_SERIAL_GET_STATS:
    case IOCTL_SERIAL_CONFIG_SIZE:
        return TRUE;
    default:
        return FALSE;
    }
}

/* Claim the first occurrence before the buffered IOCTL can write its
   answer. The file holds the binding while a traced IRP is outstanding. */
static void NtRememberIoctl(NT_PORT *p, PIRP Irp, ULONG code, ULONG inLen, ULONG outLen)
{
    ULONG at, com = 0, limit = code == IOCTL_SERIAL_SET_TIMEOUTS ? sizeof(SERIAL_TIMEOUTS) : 16;
    KIRQL irql;
    const void *buf = Irp->AssociatedIrp.SystemBuffer;

    NT_CONTROL_TRACE(Irp) = NULL;
    if (RdcuClUtLevel < RDCUCL_UT_INFO)
        return;
    KeAcquireSpinLock(&p->Lock, &irql);
    if (p->Open && p->Com != 0) {
        switch (code) {
        case IOCTL_SERIAL_SET_TIMEOUTS:
        case IOCTL_SERIAL_SET_WAIT_MASK:
        case IOCTL_SERIAL_SET_HANDFLOW:
        case IOCTL_SERIAL_SET_CHARS:
        case IOCTL_SERIAL_SET_LINE_CONTROL:
        case IOCTL_SERIAL_SET_BAUD_RATE:
            if (p->SettingTraceCount < NT_TRACE_SETTINGS) {
                p->SettingTraceCount++;
                com = p->Com;
            }
            break;
        case IOCTL_SERIAL_PURGE:
            if (p->PurgeTraceCount < NT_TRACE_PURGES) {
                p->PurgeTraceCount++;
                com = p->Com;
            }
            break;
        }
    }
    for (at = 0; at < p->IoctlTraceCount; at++) {
        if (p->IoctlTrace[at].Code == code)
            break;
    }
    if (at == p->IoctlTraceCount && at < NT_TRACE_CODES && p->Open && p->Com != 0) {
        NT_IOCTL_TRACE *t = &p->IoctlTrace[p->IoctlTraceCount++];
        t->Code = code;
        t->Com = p->Com;
        t->In = inLen;
        t->Out = outLen;
        t->Unsupported = FALSE;
        t->Size = buf != NULL && (code & 3) != METHOD_NEITHER ? inLen : 0;
        if (t->Size > limit)
            t->Size = limit;
        NtCopy(t->Input, buf, t->Size);
        NT_CONTROL_TRACE(Irp) = t;
    }
    KeReleaseSpinLock(&p->Lock, irql);
    if (com != 0)
        NtTraceSetting(com, code, (const UCHAR *)buf, buf != NULL ? inLen : 0);
}

static void NtLogUnsupported(NT_PORT *p, ULONG code)
{
    KIRQL irql;
    ULONG at, com = 0;

    if (RdcuClUtLevel < RDCUCL_UT_INFO)
        return;
    KeAcquireSpinLock(&p->Lock, &irql);
    for (at = 0; at < p->IoctlTraceCount; at++) {
        NT_IOCTL_TRACE *t = &p->IoctlTrace[at];
        if (t->Code == code) {
            if (!t->Unsupported && p->Session && p->Admit == NT_ADMIT_OPEN) {
                t->Unsupported = TRUE;
                com = t->Com;
            }
            break;
        }
    }
    KeReleaseSpinLock(&p->Lock, irql);
    if (com != 0)
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrnt: COM%u: unsupported IOCTL 0x%08lX",
                    (unsigned)com, (unsigned long)code);
}

static NTSTATUS NtIoctlSettingDone(NT_PORT *p, PIRP Irp, ULONG code, NTSTATUS status)
{
    if (status == STATUS_NOT_SUPPORTED)
        NtLogUnsupported(p, code);
    return NtDone(Irp, status, 0);
}

static NTSTATUS NtIoctl(NT_PORT *p, PIRP Irp)
{
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(Irp);
    ULONG code = sl->Parameters.DeviceIoControl.IoControlCode;
    ULONG inLen = sl->Parameters.DeviceIoControl.InputBufferLength;
    ULONG outLen = sl->Parameters.DeviceIoControl.OutputBufferLength;
    void *buf = Irp->AssociatedIrp.SystemBuffer;
    LIST_ENTRY done;
    KIRQL irql;
    ULONG v, waitCom, waitMask;

    NT_PULLED(Irp) = NULL;              /* the wait trace's COM number */
    NT_FAILED(Irp) = NULL;              /* the wait trace's mask */
    NtRememberIoctl(p, Irp, code, inLen, outLen);

#define NEED_IN(n)  if (inLen < (n)) return NtDone(Irp, STATUS_BUFFER_TOO_SMALL, 0)
#define NEED_OUT(n) if (outLen < (n)) return NtDone(Irp, STATUS_BUFFER_TOO_SMALL, 0)
    if (!p->Session) {
        return NtDone(Irp, STATUS_NO_SUCH_DEVICE, 0);
    }
    /* after Gone a request that would change the port is refused; those
       that read it are answered (record 0038, section 5.4) */
    if (p->Gone && !NtReads(code)) {
        return NtDone(Irp, STATUS_NO_SUCH_DEVICE, 0);
    }
    switch (code) {
    case IOCTL_SERIAL_SET_BAUD_RATE:
        NEED_IN(sizeof(SERIAL_BAUD_RATE));
        return NtIoctlSettingDone(p, Irp, code, NtSet(p, NT_SET_BAUD, buf));
    case IOCTL_SERIAL_GET_BAUD_RATE:
        NEED_OUT(sizeof(SERIAL_BAUD_RATE));
        KeAcquireSpinLock(&p->Lock, &irql);
        ((SERIAL_BAUD_RATE *)buf)->BaudRate = p->Dcb.BaudRate;
        KeReleaseSpinLock(&p->Lock, irql);
        return NtDone(Irp, STATUS_SUCCESS, sizeof(SERIAL_BAUD_RATE));
    case IOCTL_SERIAL_SET_LINE_CONTROL:
        NEED_IN(sizeof(SERIAL_LINE_CONTROL));
        return NtIoctlSettingDone(p, Irp, code, NtSet(p, NT_SET_LINE, buf));
    case IOCTL_SERIAL_GET_LINE_CONTROL:
        NEED_OUT(sizeof(SERIAL_LINE_CONTROL));
        KeAcquireSpinLock(&p->Lock, &irql);
        RdcuSrNtGetLine(&p->Dcb, (RDCUSR_NT_LINE *)buf);
        KeReleaseSpinLock(&p->Lock, irql);
        return NtDone(Irp, STATUS_SUCCESS, sizeof(SERIAL_LINE_CONTROL));
    case IOCTL_SERIAL_SET_HANDFLOW:
        NEED_IN(sizeof(SERIAL_HANDFLOW));
        return NtIoctlSettingDone(p, Irp, code, NtSet(p, NT_SET_FLOW, buf));
    case IOCTL_SERIAL_GET_HANDFLOW:
        NEED_OUT(sizeof(SERIAL_HANDFLOW));
        KeAcquireSpinLock(&p->Lock, &irql);
        *(RDCUSR_NT_HANDFLOW *)buf = p->Hf;
        KeReleaseSpinLock(&p->Lock, irql);
        return NtDone(Irp, STATUS_SUCCESS, sizeof(SERIAL_HANDFLOW));
    case IOCTL_SERIAL_SET_CHARS:
        NEED_IN(sizeof(SERIAL_CHARS));
        return NtIoctlSettingDone(p, Irp, code, NtSet(p, NT_SET_CHARS, buf));
    case IOCTL_SERIAL_GET_CHARS:
        NEED_OUT(sizeof(SERIAL_CHARS));
        KeAcquireSpinLock(&p->Lock, &irql);
        *(RDCUSR_NT_CHARS *)buf = p->Chars;
        KeReleaseSpinLock(&p->Lock, irql);
        return NtDone(Irp, STATUS_SUCCESS, sizeof(SERIAL_CHARS));
    case IOCTL_SERIAL_SET_TIMEOUTS:
        NEED_IN(sizeof(SERIAL_TIMEOUTS));
        if (!RdcuSrNtTimeoutsValid((const RDCUSR_NT_TIMEOUTS *)buf)) {
            return NtDone(Irp, STATUS_INVALID_PARAMETER, 0);
        }
        KeAcquireSpinLock(&p->Lock, &irql);
        p->To = *(const RDCUSR_NT_TIMEOUTS *)buf;
        KeReleaseSpinLock(&p->Lock, irql);
        return NtDone(Irp, STATUS_SUCCESS, 0);
    case IOCTL_SERIAL_GET_TIMEOUTS:
        NEED_OUT(sizeof(SERIAL_TIMEOUTS));
        KeAcquireSpinLock(&p->Lock, &irql);
        *(RDCUSR_NT_TIMEOUTS *)buf = p->To;
        KeReleaseSpinLock(&p->Lock, irql);
        return NtDone(Irp, STATUS_SUCCESS, sizeof(SERIAL_TIMEOUTS));
    case IOCTL_SERIAL_SET_DTR:
    case IOCTL_SERIAL_CLR_DTR:
    case IOCTL_SERIAL_SET_RTS:
    case IOCTL_SERIAL_CLR_RTS:
        if (code == IOCTL_SERIAL_SET_DTR) {
            return NtDone(Irp, NtControl(p, UCOP_CONTROL, SERIAL_DTR_STATE, SERIAL_DTR_STATE), 0);
        }
        if (code == IOCTL_SERIAL_CLR_DTR) {
            return NtDone(Irp, NtControl(p, UCOP_CONTROL, 0, SERIAL_DTR_STATE), 0);
        }
        if (code == IOCTL_SERIAL_SET_RTS) {
            return NtDone(Irp, NtControl(p, UCOP_CONTROL, SERIAL_RTS_STATE, SERIAL_RTS_STATE), 0);
        }
        return NtDone(Irp, NtControl(p, UCOP_CONTROL, 0, SERIAL_RTS_STATE), 0);
    case IOCTL_SERIAL_SET_MODEM_CONTROL:
        NEED_IN(sizeof(ULONG));
        return NtDone(Irp, NtControl(p, UCOP_CONTROL, *(ULONG *)buf & 3, 0), 0);
    case IOCTL_SERIAL_GET_DTRRTS:
    case IOCTL_SERIAL_GET_MODEM_CONTROL:
        NEED_OUT(sizeof(ULONG));
        KeAcquireSpinLock(&p->Lock, &irql);
        v = RdcuSrNtLines(&p->Dcb);
        KeReleaseSpinLock(&p->Lock, irql);
        *(ULONG *)buf = (code == IOCTL_SERIAL_GET_DTRRTS) ? v : (v | 0x08);    /* MCR: OUT2, as WINUSB 1.4 */
        return NtDone(Irp, STATUS_SUCCESS, sizeof(ULONG));
    case IOCTL_SERIAL_SET_BREAK_ON:
    case IOCTL_SERIAL_SET_BREAK_OFF:
        return NtDone(Irp, NtControl(p, UCOP_BREAK, code == IOCTL_SERIAL_SET_BREAK_ON ? 0xFFFFUL : 0UL, 0), 0);
    case IOCTL_SERIAL_GET_MODEMSTATUS:
        NEED_OUT(sizeof(ULONG));
        KeAcquireSpinLock(&p->Lock, &irql);
        *(ULONG *)buf = (ULONG)(p->Msr & 0xF0);
        KeReleaseSpinLock(&p->Lock, irql);
        return NtDone(Irp, STATUS_SUCCESS, sizeof(ULONG));
    case IOCTL_SERIAL_GET_COMMSTATUS: {
        RDCUSR_NT_STATUS *st = (RDCUSR_NT_STATUS *)buf;
        PLIST_ENTRY e;
        ULONG com = 0;
        NEED_OUT(sizeof(SERIAL_STATUS));
        NtZero(st, sizeof(*st));
        KeAcquireSpinLock(&p->Lock, &irql);
        st->Errors = RdcuSrNtErrors(p->Errors);
        p->Errors = 0;
        st->HoldReasons = RdcuSrNtHolds(p->Flow.Status, (p->Flow.Status & AC_fCtsHold) != 0);
        st->AmountInInQueue = p->RxCount;
        for (e = p->WriteQ.Flink; e != &p->WriteQ; e = e->Flink) {
            PIRP w = CONTAINING_RECORD(e, IRP, Tail.Overlay.ListEntry);
            PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(w);
            st->AmountInOutQueue += sl->MajorFunction == IRP_MJ_DEVICE_CONTROL ? 1 :
                                   sl->Parameters.Write.Length -
                                   (w == p->WrHead ? NT_ULONG(NT_DONE(w)) : 0);
        }
        st->EofReceived = (UCHAR)((p->Flow.Status & AC_fEof) != 0);
        st->WaitForImmediate = (UCHAR)((p->Flow.Status & AC_fTximmed) != 0);
        if (RdcuClUtLevel >= RDCUCL_UT_INFO && p->Com != 0 &&
            p->CommStatusTraceCount < NT_TRACE_REQUESTS) {
            p->CommStatusTraceCount++;
            com = p->Com;
        }
        KeReleaseSpinLock(&p->Lock, irql);
        if (com != 0)
            RdcuClUtLog(RDCUCL_UT_INFO,
                        "rdcusrnt: COM%u: GET_COMMSTATUS AmountInInQueue=%lu AmountInOutQueue=%lu HoldReasons=0x%08lX",
                        (unsigned)com, (unsigned long)st->AmountInInQueue,
                        (unsigned long)st->AmountInOutQueue, (unsigned long)st->HoldReasons);
        return NtDone(Irp, STATUS_SUCCESS, sizeof(SERIAL_STATUS));
    }
    case IOCTL_SERIAL_IMMEDIATE_CHAR:
        NEED_IN(sizeof(UCHAR));
        KeAcquireSpinLock(&p->Lock, &irql);
        if (p->Flow.Status & AC_fTximmed) {
            KeReleaseSpinLock(&p->Lock, irql);
            return NtDone(Irp, STATUS_INVALID_PARAMETER, 0);
        }
        p->Flow.Immediate = *(UCHAR *)buf;
        p->Flow.Status |= AC_fTximmed;
        p->Kicks |= UCK_TX;
        KeReleaseSpinLock(&p->Lock, irql);
        NtPoke(p);
        return NtDone(Irp, STATUS_SUCCESS, 0);
    case IOCTL_SERIAL_PURGE:
        NEED_IN(sizeof(ULONG));
        v = *(ULONG *)buf;
        InitializeListHead(&done);
        KeAcquireSpinLock(&p->Lock, &irql);
        if (v & SERIAL_PURGE_RXABORT) {
            NtEndList(p, &p->ReadQ, STATUS_CANCELLED, &done);
        }
        if (v & SERIAL_PURGE_TXABORT) {
            NtEndList(p, &p->WriteQ, STATUS_CANCELLED, &done);
            NtEndXoff(p, STATUS_CANCELLED, &done);
            p->Kicks |= UCK_PURGE_TX;
        }
        if (v & SERIAL_PURGE_RXCLEAR) {
            AcQueueClear(&p->RxQ);
            p->Kicks |= UCK_PURGE_RX | UCK_RX;
        }
        KeReleaseSpinLock(&p->Lock, irql);
        NtCompleteList(&done);
        NtPoke(p);
        return NtDone(Irp, STATUS_SUCCESS, 0);
    case IOCTL_SERIAL_GET_WAIT_MASK:
        NEED_OUT(sizeof(ULONG));
        KeAcquireSpinLock(&p->Lock, &irql);
        *(ULONG *)buf = p->WaitMask;
        KeReleaseSpinLock(&p->Lock, irql);
        return NtDone(Irp, STATUS_SUCCESS, sizeof(ULONG));
    case IOCTL_SERIAL_SET_WAIT_MASK:
        NEED_IN(sizeof(ULONG));
        v = *(ULONG *)buf;
        if (v & ~RDCUSR_NT_WAIT_MASK) {
            return NtDone(Irp, STATUS_INVALID_PARAMETER, 0);
        }
        InitializeListHead(&done);
        KeAcquireSpinLock(&p->Lock, &irql);
        NtEndWait(p, 0, STATUS_SUCCESS, &done);
        p->WaitMask = v;
        p->Events = 0;
        KeReleaseSpinLock(&p->Lock, irql);
        NtCompleteList(&done);
        return NtDone(Irp, STATUS_SUCCESS, 0);
    case IOCTL_SERIAL_WAIT_ON_MASK:
        KeAcquireSpinLock(&p->Lock, &irql);
        waitCom = 0;
        waitMask = p->WaitMask;
        if (RdcuClUtLevel >= RDCUCL_UT_INFO && p->WaitTraceCount < NT_TRACE_WAITS) {
            p->WaitTraceCount++;
            waitCom = p->Com;
            NT_PULLED(Irp) = NT_PTR(waitCom);
            NT_FAILED(Irp) = NT_PTR(waitMask);
        }
        if (outLen < sizeof(ULONG)) {
            KeReleaseSpinLock(&p->Lock, irql);
            return NtDone(Irp, STATUS_BUFFER_TOO_SMALL, 0);
        }
        if (p->Cleaned) {
            KeReleaseSpinLock(&p->Lock, irql);
            return NtDone(Irp, STATUS_CANCELLED, 0);
        }
        if (p->WaitIrp != NULL || p->WaitMask == 0 || p->Gone) {
            KeReleaseSpinLock(&p->Lock, irql);
            return NtDone(Irp, p->Gone ? STATUS_NO_SUCH_DEVICE : STATUS_INVALID_PARAMETER, 0);
        }
        if (!NtQueue(p, Irp, NULL)) {
            KeReleaseSpinLock(&p->Lock, irql);
            (void)NtDone(Irp, STATUS_CANCELLED, 0);
            return STATUS_PENDING;
        }
        p->WaitIrp = Irp;
        KeReleaseSpinLock(&p->Lock, irql);
        if (waitCom != 0)
            RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrnt: COM%u: WAIT_ON_MASK queued mask=0x%08lX",
                        (unsigned)waitCom, (unsigned long)waitMask);
        NtPoke(p);
        return STATUS_PENDING;
    case IOCTL_SERIAL_GET_PROPERTIES:
        NEED_OUT(sizeof(SERIAL_COMMPROP));
        RdcuSrNtProps(&p->Limits, p->Caps, (RDCUSR_NT_COMMPROP *)buf);
        return NtDone(Irp, STATUS_SUCCESS, sizeof(SERIAL_COMMPROP));
    case IOCTL_SERIAL_GET_STATS: {
        SERIALPERF_STATS *ps = (SERIALPERF_STATS *)buf;
        NEED_OUT(sizeof(SERIALPERF_STATS));
        NtZero(ps, sizeof(*ps));
        KeAcquireSpinLock(&p->Lock, &irql);
        ps->ReceivedCount = p->RxStat;
        ps->TransmittedCount = p->TxStat;
        ps->FrameErrorCount = p->FrameStat;
        ps->SerialOverrunErrorCount = p->OverrunStat;
        ps->ParityErrorCount = p->ParityStat;
        KeReleaseSpinLock(&p->Lock, irql);
        return NtDone(Irp, STATUS_SUCCESS, sizeof(SERIALPERF_STATS));
    }
    case IOCTL_SERIAL_CLEAR_STATS:
        KeAcquireSpinLock(&p->Lock, &irql);
        p->RxStat = 0;
        p->TxStat = 0;
        p->FrameStat = 0;
        p->OverrunStat = 0;
        p->ParityStat = 0;
        KeReleaseSpinLock(&p->Lock, irql);
        return NtDone(Irp, STATUS_SUCCESS, 0);
    case IOCTL_SERIAL_CONFIG_SIZE:
        NEED_OUT(sizeof(ULONG));
        *(ULONG *)buf = 0;
        return NtDone(Irp, STATUS_SUCCESS, sizeof(ULONG));
    case IOCTL_SERIAL_SET_XOFF:
    case IOCTL_SERIAL_SET_XON:
    {
        ULONG gen, epoch, serial, kick;

        KeAcquireSpinLock(&p->Lock, &irql);
        if (code == IOCTL_SERIAL_SET_XOFF) {
            p->Flow.Status |= AC_fXoffHold;
            kick = UCK_TX_HOLD;
        } else {
            p->Flow.Status &= ~(AC_U32)AC_fXoffHold;
            kick = UCK_TX | UCK_TX_RESUME;
        }
        serial = ++p->FlowSerial;
        gen = p->Gen;
        epoch = p->Epoch;
        KeReleaseSpinLock(&p->Lock, irql);
        if (NtEnterKick(p, gen, epoch)) {
            (void)RdcuSrKickOrdered(p->Core, kick, serial);
            NtExit(p);
            NtExitKick(p);
        }
        return NtDone(Irp, STATUS_SUCCESS, 0);
    }
    case IOCTL_SERIAL_LSRMST_INSERT:
    {
        NTSTATUS s = STATUS_SUCCESS;

        NEED_IN(sizeof(UCHAR));
        (void)KeWaitForSingleObject(&p->CtlGate, Executive, KernelMode, FALSE, NULL);
        KeAcquireSpinLock(&p->Lock, &irql);
        v = *(UCHAR *)buf;
        if (p->Gone)
            s = STATUS_NO_SUCH_DEVICE;
        else if (v && (v == p->Chars.XonChar || v == p->Chars.XoffChar ||
                       (p->Hf.FlowReplace & SERIAL_ERROR_CHAR)))
            s = STATUS_INVALID_PARAMETER;
        else
            p->Escape = (UCHAR)v;
        KeReleaseSpinLock(&p->Lock, irql);
        KeSetEvent(&p->CtlGate, IO_NO_INCREMENT, FALSE);
        return NtDone(Irp, s, 0);
    }
    case IOCTL_SERIAL_XOFF_COUNTER:
    {
        const SERIAL_XOFF_COUNTER *xc = (const SERIAL_XOFF_COUNTER *)buf;
        NTSTATUS s;

        NEED_IN(sizeof(*xc));
        if (xc->Counter <= 0)
            return NtDone(Irp, STATUS_INVALID_PARAMETER, 0);
        KeAcquireSpinLock(&p->Lock, &irql);
        if (p->Cleaned) {
            KeReleaseSpinLock(&p->Lock, irql);
            return NtDone(Irp, STATUS_CANCELLED, 0);
        }
        if (!p->Session || p->Gone || p->Admit != NT_ADMIT_OPEN)
            s = STATUS_NO_SUCH_DEVICE;
        else
            s = NtQueue(p, Irp, &p->WriteQ) ? STATUS_PENDING : STATUS_CANCELLED;
        KeReleaseSpinLock(&p->Lock, irql);
        if (s == STATUS_PENDING) {
            NtPoke(p);
            return s;
        }
        (void)NtDone(Irp, s, 0);
        return s == STATUS_CANCELLED ? STATUS_PENDING : s;
    }
    case IOCTL_SERIAL_SET_QUEUE_SIZE:
    case IOCTL_SERIAL_RESET_DEVICE:
    case IOCTL_SERIAL_SET_FIFO_CONTROL:
        NtLogUnsupported(p, code);
        return NtDone(Irp, STATUS_SUCCESS, 0);  /* as WINUSB 1.4 (1100-1106, 1118-1119) */
    default:
        NtLogUnsupported(p, code);
        return NtDone(Irp, STATUS_INVALID_PARAMETER, 0);
    }
#undef NEED_IN
#undef NEED_OUT
}

/* ------------------------------------------------------------------ */
/* The side table (rdcusrwd.h)                                        */
/* ------------------------------------------------------------------ */

static BOOLEAN NtMissingKey(NTSTATUS status)
{
    return (BOOLEAN)(status == STATUS_OBJECT_NAME_NOT_FOUND ||
                     status == STATUS_OBJECT_PATH_NOT_FOUND);
}

static WCHAR NtUpper(WCHAR c)
{
    return (WCHAR)(c >= L'a' && c <= L'z' ? c - (L'a' - L'A') : c);
}

static long NtBegin(void *Driver, const void *RegistryPath)
{
    const UNICODE_STRING *path = (const UNICODE_STRING *)RegistryPath;
    static const WCHAR host[] = L"WDMHOST";
    static const WCHAR suffix[] = L"\\RdcUsbSerialPorts";
    const WCHAR *service = NULL;
    ULONG chars = 0, start = 0, end, i;

    if (path != NULL && path->Buffer != NULL) {
        chars = path->Length / sizeof(WCHAR);
        service = path->Buffer;
        for (end = 0; end < chars; end++) {
            if (service[end] != L'\\')
                continue;
            if (end - start == sizeof(host) / sizeof(WCHAR) - 1) {
                for (i = 0; i < end - start && NtUpper(service[start + i]) == host[i]; i++) {
                }
                if (i == end - start) {
                    service = host;
                    chars = i;
                    start = 0;
                    break;
                }
            }
            start = end + 1;
        }
    }
    NtPortTable[0] = 0;
    if (chars > start && chars - start <= 255) {
        chars -= start;
        NtCopy(NtPortTable, service + start, chars * sizeof(WCHAR));
        NtCopy(NtPortTable + chars, suffix, sizeof(suffix));
    }

    NtDriver = (PDRIVER_OBJECT)Driver;
    KeInitializeSpinLock(&NtListLock);
    KeInitializeEvent(&NtNumberLock, SynchronizationEvent, TRUE);
    NtList = NULL;
    return 0;
}

static int NtRequest(void *Device, void *Irp, long *Status)
{
    NT_PORT *p = NtOf((PDEVICE_OBJECT)Device);
    PIRP irp = (PIRP)Irp;

    if (p == NULL) {
        return 0;
    }
    switch (IoGetCurrentIrpStackLocation(irp)->MajorFunction) {
    case IRP_MJ_CREATE:
        *Status = NtCreate(p, (PDEVICE_OBJECT)Device, irp);
        break;
    case IRP_MJ_CLEANUP:
        *Status = NtCleanup(p, irp);
        break;
    case IRP_MJ_CLOSE:
        *Status = NtClose(p, irp);
        break;
    case IRP_MJ_READ:
        *Status = NtReadWrite(p, irp, TRUE);
        break;
    case IRP_MJ_WRITE:
        *Status = NtReadWrite(p, irp, FALSE);
        break;
    case IRP_MJ_DEVICE_CONTROL:
        *Status = NtIoctl(p, irp);
        break;
    default:
        *Status = NtDone(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
        break;
    }
    return 1;
}

/* A device for a port: one from the free list, else a new one at the
   first free number (question 709). NULL when none can be made. */
static NT_PORT *NtGetDevice(BOOLEAN native)
{
    NT_PORT *p;
    PDEVICE_OBJECT dev = NULL;
    UNICODE_STRING name;
    WCHAR nm[NT_NAME_CHARS];
    NTSTATUS st = STATUS_OBJECT_NAME_COLLISION;
    KIRQL irql;
    ULONG n;

    KeAcquireSpinLock(&NtListLock, &irql);
    for (p = NtList; p != NULL; p = p->Next) {
        BOOLEAN taken = FALSE;
        KeAcquireSpinLockAtDpcLevel(&p->Lock);
        if (!p->InUse && !p->Open && (p->Self == NULL) == native) {
            p->InUse = TRUE;
            taken = TRUE;
        }
        KeReleaseSpinLockFromDpcLevel(&p->Lock);
        if (taken) {
            break;
        }
    }
    KeReleaseSpinLock(&NtListLock, irql);
    if (p != NULL) {
        return p;
    }
    if (native) {
        /* Timers and an outstanding file can outlive PnP removal.
           Keep the queue state on the side's reusable list. */
        p = (NT_PORT *)ExAllocatePoolWithTag(NonPagedPool, sizeof(*p), 0x4e727352UL);
        if (!p)
            return NULL;
    } else {
        for (n = 0; n < NT_DEVICES_MAX && st == STATUS_OBJECT_NAME_COLLISION; n++) {
            NtName(nm, L"\\Device\\RdcuSerial", n);
            RtlInitUnicodeString(&name, nm);
            st = IoCreateDevice(NtDriver, sizeof(NT_PORT), &name, FILE_DEVICE_SERIAL_PORT, 0, TRUE, &dev);
        }
        if (!NT_SUCCESS(st)) {
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrnt: no port device was made, %08lx\n", (unsigned long)st);
            return NULL;
        }
        p = (NT_PORT *)dev->DeviceExtension;
    }
    NtZero(p, sizeof(*p));
    p->Self = dev;
    if (dev)
        NtCopy(p->DevName, nm, (NtWcsLen(nm) + 1) * sizeof(WCHAR));
    KeInitializeSpinLock(&p->Lock);
    KeInitializeEvent(&p->Drained, NotificationEvent, FALSE);
    KeInitializeEvent(&p->LeftEv, NotificationEvent, FALSE);
    KeInitializeEvent(&p->CtlGate, SynchronizationEvent, TRUE);
    InitializeListHead(&p->ReadQ);
    InitializeListHead(&p->WriteQ);
    KeInitializeTimer(&p->Timer);
    KeInitializeDpc(&p->Dpc, NtDpc, p);
    p->RxAddr = (AC_UPTR)p->Rx;
    p->RxSize = RDCUSR_NT_RXRING;
    p->RxQ.Addr = &p->RxAddr;
    p->RxQ.Size = &p->RxSize;
    p->RxQ.Count = &p->RxCount;
    p->RxQ.Get = &p->RxGet;
    p->RxQ.Put = &p->RxPut;
    p->TxAddr = (AC_UPTR)p->Rx;     /* never read: its count stays 0 */
    p->TxSize = 1;
    p->TxNone.Addr = &p->TxAddr;
    p->TxNone.Size = &p->TxSize;
    p->TxNone.Count = &p->TxCount;
    p->TxNone.Get = &p->TxGet;
    p->TxNone.Put = &p->TxPut;
    p->Cb.Tx.Rx.Rx.Base.Size = sizeof(p->Cb);
    p->Cb.Tx.Rx.Rx.Base.Context = p;
    p->Cb.Tx.Rx.Rx.Base.RxData = NtRxData;
    p->Cb.Tx.Rx.Rx.Filter = NtRxFilter;
    p->Cb.Tx.Rx.Packet = NtRxPacket;
    p->Cb.Tx.Rx.FilterPacket = NtFilterPacket;
    p->Cb.Tx.Rx.Rx.Base.TxPull = NtTxPull;
    p->Cb.Tx.FlowPull = NtFlowPull;
    p->Cb.FlowRequeue = NtFlowRequeue;
    p->Cb.Tx.Rx.Rx.Base.TxDone = NtTxDone;
    p->Cb.Tx.Rx.Rx.Base.SerialState = NtSerialState;
    p->Cb.Tx.Rx.Rx.Base.Gone = NtGone;
    p->InUse = TRUE;
    if (dev) {
        dev->Flags |= DO_BUFFERED_IO;
        dev->Flags &= ~DO_DEVICE_INITIALIZING;
    }
    KeAcquireSpinLock(&NtListLock, &irql);
    p->Next = NtList;
    NtList = p;
    KeReleaseSpinLock(&NtListLock, irql);
    return p;
}

/* Registry value names are case insensitive. */
static BOOLEAN NtSameName(const WCHAR *left, const WCHAR *right)
{
    while (*left && NtUpper(*left) == NtUpper(*right)) {
        left++;
        right++;
    }
    return (BOOLEAN)(*left == *right);
}

/* NtNumberLock keeps identity claims intact. NtListLock protects the list
   while it is searched, including devices being created by other arrivals. */
static void NtClaimIdentity(NT_PORT *p)
{
    static const WCHAR hex[] = L"0123456789ABCDEF";
    ULONG suffix = 0;
    NT_PORT *other;
    KIRQL irql;

    KeAcquireSpinLock(&NtListLock, &irql);
    for (other = NtList; other != NULL; ) {
        if (other != p && NtSameName(p->Identity, other->Identity)) {
            ULONG i, value = ++suffix;
            for (i = RDCUSR_ID_CHARS - 1; i > RDCUSR_ID_BASE; value >>= 4)
                p->Identity[--i] = hex[value & 15];
            p->Identity[RDCUSR_ID_CHARS - 1] = 0;
            other = NtList;
        } else {
            other = other->Next;
        }
    }
    KeReleaseSpinLock(&NtListLock, irql);
}

typedef struct NtNumberScan {
    AC_PORT_CHOICE Choice;
    WCHAR Identity[RDCUSR_ID_CHARS];
    BOOLEAN KeepScan;
    BOOLEAN LiveScan;
    BOOLEAN Mapped;
    BOOLEAN Collided;
    const WCHAR *DeviceName;
} NT_NUMBER_SCAN;

static NTSTATUS NTAPI NtScanNumber(PWSTR name, ULONG type, PVOID data, ULONG bytes,
                                  PVOID context, PVOID entry)
{
    NT_NUMBER_SCAN *scan;
    const WCHAR *wide;
    char com[AC_COM_NAME_BYTES];
    ULONG i, chars;

    if (name == NULL || type != REG_SZ)
        return STATUS_SUCCESS;
    scan = (NT_NUMBER_SCAN *)context;
    wide = (const WCHAR *)data;
    (void)entry;
    /* This value will be overwritten when this device is published.
       The symbolic link still guards a name that is in use. */
    if (scan->DeviceName != NULL && NtSameName(scan->DeviceName, name))
        return STATUS_SUCCESS;
    if (bytes % sizeof(WCHAR) || bytes > sizeof(com) * sizeof(WCHAR))
        return STATUS_SUCCESS;
    chars = bytes / sizeof(WCHAR);
    if (chars < 5 || wide[chars - 1] != 0)
        return STATUS_SUCCESS;
    for (i = 0; i + 1 < chars; i++) {
        if (wide[i] == 0 || wide[i] > 127)
            return STATUS_SUCCESS;
        com[i] = (char)wide[i];
    }
    com[i] = 0;
    if (scan->DeviceName == NULL && scan->Identity[0] != 0 && NtSameName(scan->Identity, name))
        scan->Choice.Kept = AcParsePortName(com, chars);
    else
        AcNotePortName(&scan->Choice, com, chars, 0);
    return STATUS_SUCCESS;
}

static BOOLEAN NtScanTable(ULONG root, PWSTR path, PRTL_QUERY_REGISTRY_TABLE query,
                           NT_NUMBER_SCAN *scan)
{
    NTSTATUS status = RtlQueryRegistryValues(root, path, query, scan, NULL);

    if (NT_SUCCESS(status) || NtMissingKey(status))
        return TRUE;
    RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrnt: COM registry scan %lu failed, status %08lx\n",
                root, (ULONG)status);
    return FALSE;
}

static void NtLogArrival(const WCHAR *id, ULONG kept, ULONG chosen, BOOLEAN collided,
                         const RDCUSR_ID_TRACE *trace)
{
    char identity[RDCUSR_ID_CHARS];
    char line[4 * RDCUSR_ID_TEXT + RDCUCL_UT_LINE];
    ULONG i;

    if (RdcuClUtLevel < RDCUCL_UT_INFO)
        return;
    for (i = 0; id[i] != 0; i++)
        identity[i] = (char)id[i];
    identity[i] = 0;
    RdcuClUtFormat(line, sizeof(line),
                   "rdcusrnt: identity \"%s\", kept %u, chosen %u, link collision %s, "
                   "source %s, LocationInformation \"%s\", instance \"%s\", hashed instance \"%s\", serial \"%s\"",
                   identity, (unsigned)kept, (unsigned)chosen, collided ? "yes" : "no",
                   trace->Source, trace->Location[0] ? trace->Location : "none",
                   trace->Instance[0] ? trace->Instance : "none",
                   trace->Route[0] ? trace->Route : "none",
                   trace->Serial[0] ? trace->Serial : "none");
    (void)RdcuClLogLine(line);
}

/* The number lock covers the claim and both scans through publication. */
static void NtScanArrival(NT_PORT *p, NT_NUMBER_SCAN *scan)
{
    RTL_QUERY_REGISTRY_TABLE query[2];

    NtCopy(p->Identity, scan->Identity, (NtWcsLen(scan->Identity) + 1) * sizeof(WCHAR));
    if (p->Identity[0] != 0)
        NtClaimIdentity(p);
    NtCopy(scan->Identity, p->Identity, (NtWcsLen(p->Identity) + 1) * sizeof(WCHAR));
    NtZero(query, sizeof(query));
    query[0].QueryRoutine = NtScanNumber;
    query[0].Flags = RTL_QUERY_REGISTRY_NOEXPAND;
    scan->KeepScan = (BOOLEAN)(NtPortTable[0] != 0 &&
        NtScanTable(RTL_REGISTRY_SERVICES, NtPortTable, query, scan));
    scan->DeviceName = p->DevName;
    scan->LiveScan = NtScanTable(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM", query, scan);
}

/* Publish the COM link and the live map. PASSIVE_LEVEL. */
static NTSTATUS NtPublish(NT_PORT *p, AC_PORT_CHOICE *choice, ULONG *number)
{
    UNICODE_STRING link, dev;
    WCHAR com[AC_COM_NAME_BYTES];
    NTSTATUS st = STATUS_OBJECT_NAME_COLLISION;
    ULONG m, previousCom;
    KIRQL irql;

    p->LinkCollision = FALSE;
    RtlInitUnicodeString(&dev, p->DevName);
    while ((m = AcChoosePort(choice)) != 0) {
        NtName(p->LinkName, L"\\DosDevices\\COM", m);
        RtlInitUnicodeString(&link, p->LinkName);
        KeAcquireSpinLock(&p->Lock, &irql);
        previousCom = p->Com;
        p->Com = m;
        KeReleaseSpinLock(&p->Lock, irql);
        st = IoCreateSymbolicLink(&link, &dev);
        if (NT_SUCCESS(st))
            break;
        KeAcquireSpinLock(&p->Lock, &irql);
        p->Com = previousCom;
        KeReleaseSpinLock(&p->Lock, irql);
        if (st != STATUS_OBJECT_NAME_COLLISION)
            break;
        p->LinkCollision = TRUE;
        AcNotePortNumber(choice, m, 0);
        if (p->Fdo != NULL)
            choice->Kept = 0;
    }
    if (!NT_SUCCESS(st)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrnt: no free COM name from COM%u\n", (unsigned)choice->Minimum);
        return st;
    }
    p->Linked = TRUE;
    NtName(com, L"COM", m);
    st = RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM", p->DevName, REG_SZ, com,
                               (NtWcsLen(com) + 1) * sizeof(WCHAR));
    p->Mapped = (BOOLEAN)(NT_SUCCESS(st) != 0);
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrnt: COM%u: SERIALCOMM write status %08lx\n",
                (unsigned)m, (unsigned long)st);
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrnt: COM%u serves serial channel %lu\n",
                (unsigned)m, (unsigned long)p->PortIndex);
    *number = m;
    return STATUS_SUCCESS;
}

static void NtUnpublish(NT_PORT *p)
{
    UNICODE_STRING link;

    NtAcquireNumber();
    p->Identity[0] = 0;
    if (!p->Linked) {
        NtReleaseNumber();
        return;
    }
    RtlInitUnicodeString(&link, p->LinkName);
    (void)IoDeleteSymbolicLink(&link);
    if (p->Mapped) {
        NTSTATUS status = RtlDeleteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM", p->DevName);
        if (!NT_SUCCESS(status) && !NtMissingKey(status))
            RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrnt: COM%u: SERIALCOMM delete status %08lx\n",
                        (unsigned)p->Com, (unsigned long)status);
        p->Mapped = FALSE;
    }
    p->Linked = FALSE;
    NtReleaseNumber();
}

static NTSTATUS NtActivate(const RDCUSR_PORT_INFO *Info, AC_PORT_CHOICE *Choice,
                           PDEVICE_OBJECT Fdo, const WCHAR *Name, ULONG *Number,
                           NT_NUMBER_SCAN *Scan)
{
    NT_PORT *p;
    KIRQL irql = 0;
    NTSTATUS status;

    p = Fdo == NULL ? NULL : NtOf(Fdo);
    if (p != NULL) {
        KeAcquireSpinLock(&p->Lock, &irql);
        if (p->Fdo != Fdo) {
            KeReleaseSpinLock(&p->Lock, irql);
            p = NULL;                   /* the retired file just closed */
        } else if (p->Admit != NT_ADMIT_NONE || p->Core != NULL) {
            KeReleaseSpinLock(&p->Lock, irql);
            return STATUS_DEVICE_BUSY;
        }
    }
    if (p == NULL) {
        p = NtGetDevice((BOOLEAN)(Fdo != NULL));
        if (p == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        KeAcquireSpinLock(&p->Lock, &irql);
    }
    /* An outstanding retired file holds the exclusive open, but has no
       session. Republish the FDO now and let CLOSE release the open. */
    p->Fdo = Fdo;
    if (Name != NULL)
        NtCopy(p->DevName, Name, (NtWcsLen(Name) + 1) * sizeof(WCHAR));
    p->Core = Info->Port;
    p->PortIndex = Info->PortIndex;
    p->Gen++;
    p->Kicks = 0;
    p->Caps = Info->Caps;
    p->PacketStatus = (BOOLEAN)(Info->Family == AC_FAM_FTDI);
    p->CharacterStatus = (BOOLEAN)(Info->Family == AC_FAM_FINTEK);
    p->Limits = Info->Limits;
    p->Admit = NT_ADMIT_START;
    p->Queries = 0;
    p->Active = 0;
    p->Gone = FALSE;
    p->Session = FALSE;
    KeReleaseSpinLock(&p->Lock, irql);
    if (Scan != NULL)
        NtScanArrival(p, Scan);
    status = NtPublish(p, Choice, Number);
    if (Scan != NULL) {
        Scan->Mapped = p->Mapped;
        Scan->Collided = p->LinkCollision;
        if (!NT_SUCCESS(status))
            p->Identity[0] = 0;
    }
    KeAcquireSpinLock(&p->Lock, &irql);
    if (NT_SUCCESS(status)) {
        /* Native children still have to persist PortName. */
        if (Fdo == NULL)
            p->Admit = NT_ADMIT_OPEN;
    } else {
        p->Admit = NT_ADMIT_NONE;
        p->Core = NULL;
        if (!p->Open)
            NtFree(p);
    }
    KeReleaseSpinLock(&p->Lock, irql);
    return status;
}

static void NtArrived(void *Fe, const RDCUSR_PORT_INFO *Info, unsigned long MinPort)
{
    PDEVICE_OBJECT parent, lower;
    RDCUCL_DEV *dev;
    RDCUSR_ID_TRACE trace;
    NT_NUMBER_SCAN scan;
    WCHAR com[AC_COM_NAME_BYTES];
    ULONG number = 0;
    NTSTATUS status;
    int mosChannels;

    NtZero(&scan, sizeof(scan));
    dev = RdcuSrWdIdentityContext(Fe, &parent, &lower, Info, &mosChannels);
    if (!RdcuSrIdentity(parent, lower, dev, Info, mosChannels, 1, scan.Identity, &trace))
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrnt: no stable identity for interface %lu\n", Info->Interface);

    scan.Choice.Minimum = MinPort;
    NtAcquireNumber();
    status = NtActivate(Info, &scan.Choice, NULL, NULL, &number, &scan);
    NtLogArrival(scan.Identity, scan.Choice.Kept, number, scan.Collided, &trace);
    if (NT_SUCCESS(status) && scan.Mapped && scan.Identity[0] != 0 && scan.KeepScan && scan.LiveScan) {
        NtName(com, L"COM", number);
        status = RtlWriteRegistryValue(RTL_REGISTRY_SERVICES, NtPortTable, scan.Identity, REG_SZ, com,
                                       (NtWcsLen(com) + 1) * sizeof(WCHAR));
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrnt: kept entry %s, status %08lx\n",
                    NT_SUCCESS(status) ? "written" : "not written", (unsigned long)status);
    } else if (scan.DeviceName == NULL) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrnt: kept entry not written (no port device)\n");
    } else {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrnt: kept entry not written (no write attempted)\n");
    }
    NtReleaseNumber();
}

static void NtLeaving(void *Fe, RDCUSR_PORT *Port)
{
    NT_PORT *p = NtOfCore(Port);
    KIRQL irql;
    BOOLEAN idle;

    (void)Fe;
    if (p == NULL) {
        return;
    }
    /* the names go before the core's Gone ends the waiting requests: a
       program whose read has ended finds no COM name left (record 0038,
       section 5.4) */
    KeAcquireSpinLock(&p->Lock, &irql);
    p->Admit = NT_ADMIT_SHUT;
    KeClearEvent(&p->LeftEv);
    KeClearEvent(&p->Drained);
    idle = (BOOLEAN)(p->Active == 0);
    KeReleaseSpinLock(&p->Lock, irql);
    NtUnpublish(p);
    (void)KeCancelTimer(&p->Timer);
    if (!idle) {
        (void)KeWaitForSingleObject(&p->Drained, Executive, KernelMode, FALSE, NULL);
    }
}

static void NtLeft(void *Fe, RDCUSR_PORT *Port)
{
    NT_PORT *p = NtOfCore(Port);
    KIRQL irql;

    (void)Fe;
    if (p == NULL) {
        return;
    }
    NtUnpublish(p);                     /* nothing left after Leaving's */
    KeAcquireSpinLock(&p->Lock, &irql);
    p->Admit = NT_ADMIT_NONE;
    if (!p->Session) {
        /* no session holds the block: nothing of it is named again; a
           handle still open (its open refused) frees the device at close */
        p->Core = NULL;
        if (!p->Open) {
            NtFree(p);
        }
    }
    (void)KeSetEvent(&p->LeftEv, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&p->Lock, irql);
}

NTSTATUS RdcuSrNtChildStart(const RDCUSR_PORT_INFO *Info, AC_PORT_CHOICE *Choice,
                             PDEVICE_OBJECT Fdo, const WCHAR *Name, ULONG *Number)
{
    return NtActivate(Info, Choice, Fdo, Name, Number, NULL);
}

/* PASSIVE_LEVEL, under the child number lock after a successful start
   preparation and hardware key write. */
void RdcuSrNtChildCommit(RDCUSR_PORT *Port)
{
    NT_PORT *p = NtOfCore(Port);
    KIRQL irql;

    KeAcquireSpinLock(&p->Lock, &irql);
    p->Admit = NT_ADMIT_OPEN;
    KeReleaseSpinLock(&p->Lock, irql);
}

int RdcuSrNtChildQuery(RDCUSR_PORT *Port, int Stop, int Query)
{
    NT_PORT *p = NtOfCore(Port);
    KIRQL irql;
    ULONG bit = Stop ? 1UL : 2UL;
    BOOLEAN allowed;

    if (!p)
        return 1;
    KeAcquireSpinLock(&p->Lock, &irql);
    allowed = (BOOLEAN)(!Query || !p->Open);
    if (allowed) {
        if (Query)
            p->Queries |= bit;
        else
            p->Queries &= ~bit;
    }
    KeReleaseSpinLock(&p->Lock, irql);
    return allowed;
}

void RdcuSrNtChildStop(RDCUSR_PORT *Port)
{
    NT_PORT *p = NtOfCore(Port);
    KIRQL irql;

    if (!p)
        return;
    /* The parent and its other UARTs remain bound. Close this session here.
       NtClose waits on LeftEv once Leaving has shut its admission. */
    NtLeaving(NULL, Port);
    NtGone(p, 0);
    if (p->Session)
        (void)RdcuSrClose(Port, RDCUSR_RUN_NONE);
    KeAcquireSpinLock(&p->Lock, &irql);
    p->Session = FALSE;
    p->Core = NULL;
    p->Admit = NT_ADMIT_NONE;
    if (!p->Open)
        NtFree(p);
    (void)KeSetEvent(&p->LeftEv, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&p->Lock, irql);
}

const RDCUSR_WD_SIDE RdcuSrNtSide = { "nt", NtBegin, NtRequest, NtArrived, NtLeaving, NtLeft, 1 };
