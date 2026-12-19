/*
 * rdcusrvp.h - the serial upper side on Windows 95, 98 and ME (VCOMM), its
 * part with no system header (design record 0038, section 10; record 0013,
 * section 7.1; roadmap tasks 9.1 and 9.2): the ports' names added to
 * VCOMM, the port functions VCOMM calls, the global event that alone calls
 * the core's entries outside PortOpen and PortClose, the core's callbacks,
 * and the decision whether the side serves a device.
 *
 * The constants and layouts are those of the Windows 98 DDK's vcomm.h,
 * taken as facts and written here with RDCUSR_VX_ names; rdcusrvx.c holds
 * each equal to the kit's by a compile-time check. VMM and VCOMM are
 * reached through rdcusrvh.h alone, so the host test builds this part with
 * no kit.
 *
 * Includes rdcusrac.h and rdcusrvh.h only.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUSRVP_H
#define RDCUSRVP_H

#include "rdcusrac.h"
#include "rdcusrvh.h"

/* The registry hand-over (record 0038, section 11.2). */
#define RDCUSR_VX_ENTRY_MAGIC   0x45565352UL /* 'RSVE' */
#define RDCUSR_VX_ENTRY_VERSION 2UL
#define RDCUSR_VX_ENTRY_KEY     "RdcUsbSerial"
#define RDCUSR_VX_ENTRY_BACKUP  "Software\\Retro Driver Consortium\\RdcUsbSerial"
#define RDCUSR_VX_ENTRY_VALUE   "DriverControl"
#define RDCUSR_VX_BOOT_VALUE    "BootTag"

typedef struct RDCUSR_VX_ENTRY {
    AC_U32 Magic, Version, Size;
    AC_U32 DriverControl, ImageBase, ImageLength, BootTag;
    AC_U32 CodeRva, CodeLength, IdentityRva;
} RDCUSR_VX_ENTRY;

/* Stable diagnostic numbers. A, B and C are the operands of the refusal.
   A null output is allowed. On success only Reason is defined, as zero. */
typedef struct RDCUSR_VX_WHY {
    AC_U32 Reason, A, B, C;
} RDCUSR_VX_WHY;

enum {
    RDCUSR_VP_ENTRY_SIZE = 1,
    RDCUSR_VP_MAGIC = 2,
    RDCUSR_VP_VERSION = 3,
    RDCUSR_VP_TAG = 4,
    RDCUSR_VP_IMAGE_BASE = 5,
    RDCUSR_VP_IMAGE_LENGTH = 6,
    RDCUSR_VP_IMAGE_WRAP = 7,
    RDCUSR_VP_CONTROL_RANGE = 8,
    RDCUSR_VP_IDENTITY_BASE = 9,
    RDCUSR_VP_BYTE_RANGE = 10,
    RDCUSR_VP_PAGE = 11,
    RDCUSR_VP_MZ = 12,
    RDCUSR_VP_PE = 13,
    RDCUSR_VP_MACHINE = 14,
    RDCUSR_VP_OPTIONAL_MAGIC = 15,
    RDCUSR_VP_IMAGE_SIZE = 16,
    RDCUSR_VP_HEADERS_SIZE = 17,
    RDCUSR_VP_OPTIONAL_RANGE = 18,
    RDCUSR_VP_SECTION_COUNT = 19,
    RDCUSR_VP_SECTION_FLAGS = 20,
    RDCUSR_VP_NO_CODE = 21,
    RDCUSR_VP_CODE_RVA = 22,
    RDCUSR_VP_CODE_LENGTH = 23,
    RDCUSR_VP_IDENTITY_MAGIC = 24,
    RDCUSR_VP_IDENTITY_CONTROL = 25,
    RDCUSR_VP_FIND_PAGE = 26,
    RDCUSR_VP_FIND_HEADER = 27,
    RDCUSR_VP_FIND_RANGE = 28
};

int RdcuVpFormatEntry(RDCUSR_VX_ENTRY *entry, AC_U32 control, AC_U32 base,
                      AC_U32 length, AC_U32 tag, RDCUSR_VX_WHY *why);
int RdcuVpCheckEntry(const RDCUSR_VX_ENTRY *entry, AC_U32 bytes, AC_U32 tag, RDCUSR_VX_WHY *why);
typedef int (RDCUSR_VXCC *RDCUSR_VX_PAGE_QUERY)(unsigned long page);
/* Synchronous at VCOMM Begin; range outputs are written only on success. */
int RdcuVpFindImage(AC_U32 control, AC_U32 hintBase, AC_U32 hintLength,
                    RDCUSR_VX_PAGE_QUERY present, AC_U32 *base, AC_U32 *length,
                    RDCUSR_VX_WHY *why);
/* Refusal diagnostics at VCOMM Begin. A zero count means no lowest page. */
AC_U32 RdcuVpPresentRun(AC_U32 control, RDCUSR_VX_PAGE_QUERY present, AC_U32 *lowest);
int RdcuVpPageHex(AC_U32 page, RDCUSR_VX_PAGE_QUERY present, char hex[33]);
int RDCUSR_VXCC RdcuVpPrepareImage(RDCUSR_VX_ENTRY *entry, AC_U32 identity, RDCUSR_VX_PAGE_QUERY present, RDCUSR_VX_WHY *why);
int RdcuVpCheckImage(const RDCUSR_VX_ENTRY *entry, RDCUSR_VX_PAGE_QUERY present, RDCUSR_VX_WHY *why);

/* WDM error log, callable by the int 20h wrapper. */
void RDCUSR_VXCC RdcuVwLogRefusal(const char *stage, const RDCUSR_VX_WHY *why);
void RDCUSR_VXCC RdcuVwLogRegistry(const char *step, AC_U32 result);

/* ---- The side's sizes ------------------------------------------------ */

#define RDCUSR_VX_NAMES        16           /* concurrent ports and sessions (usbcomv.c UV_NAMES) */
#define RDCUSR_VX_OPS          UCIF_VXD_OPS /* operations kept for the event */
#define RDCUSR_VX_RX_DEFAULT   16384UL      /* the side's own queues (usbcomv.c 289-291) */
#define RDCUSR_VX_TX_DEFAULT   65536UL
#define RDCUSR_VX_TX_MIN       65536UL      /* VCOMM's WriteFile takes one PortWrite */
#define RDCUSR_VX_W32DCB       28UL         /* sizeof the Win32 DCB */
#define RDCUSR_VX_SET_ALL      0x0001FFFFUL /* every AC_m* bit */
#define RDCUSR_VX_RETRY_MS     20UL         /* a full queue of the core tried again */
#define RDCUSR_VX_STEP_MS      10UL         /* a wait's step: the open's, the close's, Leaving's */
#define RDCUSR_VX_OPEN_STEPS   200UL        /* two seconds (record 0013, section 5) */
#define RDCUSR_VX_MAGIC        0x56585352UL /* 'RSXV' */
#define RDCUSR_VX_NOTIFY_OFF   0xFFFFFFFFUL /* a trigger that never fires */

/* An operation of the side's queue that is the settings, not a control
   operation: Value holds the AC_m* mask; the copy given is the port's at
   the moment the event hands it over. */
#define RDCUSR_VX_OP_STATE     0x100UL

/* ---- vcomm.h's values, as facts --------------------------------------- */

#define RDCUSR_VX_IE_BADID          (-1L)
#define RDCUSR_VX_IE_OPEN           (-2L)
#define RDCUSR_VX_IE_MEMORY         (-4L)
#define RDCUSR_VX_IE_DEFAULT        (-5L)
#define RDCUSR_VX_IE_INVALIDSERVICE (-6L)
#define RDCUSR_VX_IE_HARDWARE       (-10L)
#define RDCUSR_VX_IE_BYTESIZE       (-11L)
#define RDCUSR_VX_IE_BAUDRATE       (-12L)
#define RDCUSR_VX_IE_EXTINVALID     (-20L)
#define RDCUSR_VX_IE_INVALIDPARAM   (-21L)
#define RDCUSR_VX_IE_TRANSMITCHARFAILED (-30L)

#define RDCUSR_VX_CN_RECEIVE   1UL
#define RDCUSR_VX_CN_TRANSMIT  2UL
#define RDCUSR_VX_CN_EVENT     4UL

#define RDCUSR_VX_DC_INITIALIZE 0UL

/* PortEscapeFunction's functions */
#define RDCUSR_VX_SETXOFF          1UL
#define RDCUSR_VX_SETXON           2UL
#define RDCUSR_VX_SETRTS           3UL
#define RDCUSR_VX_CLRRTS           4UL
#define RDCUSR_VX_SETDTR           5UL
#define RDCUSR_VX_CLRDTR           6UL
#define RDCUSR_VX_RESETDEV         7UL
#define RDCUSR_VX_GETMAXCOM        9UL
#define RDCUSR_VX_GETCOMBASEIRQ    10UL
#define RDCUSR_VX_GETCOMBASEIRQ1   11UL
#define RDCUSR_VX_SETBREAK         12UL
#define RDCUSR_VX_CLEARBREAK       13UL
#define RDCUSR_VX_CLRTIMERLOGIC    16UL
#define RDCUSR_VX_SETUPDATETIMEADDR 19UL
#define RDCUSR_VX_IGNOREERRORONREADS 20UL
#define RDCUSR_VX_ENABLETIMERLOGIC 21UL
#define RDCUSR_VX_PEEKCHAR         200UL

/* _COMMPROP's values */
#define RDCUSR_VX_SP_SERIALCOMM    0x00000001UL
#define RDCUSR_VX_PST_RS232        0x00000001UL
#define RDCUSR_VX_PCF_DTRDSR       0x0001UL
#define RDCUSR_VX_PCF_RTSCTS       0x0002UL
#define RDCUSR_VX_PCF_RLSD         0x0004UL
#define RDCUSR_VX_PCF_PARITY_CHECK 0x0008UL
#define RDCUSR_VX_PCF_XONXOFF      0x0010UL
#define RDCUSR_VX_PCF_SETXCHAR     0x0020UL
#define RDCUSR_VX_PCF_TOTALTIMEOUTS 0x0040UL
#define RDCUSR_VX_PCF_INTTIMEOUTS  0x0080UL
#define RDCUSR_VX_PCF_SPECIALCHARS 0x0100UL
#define RDCUSR_VX_SP_PARITY        0x0001UL
#define RDCUSR_VX_SP_BAUD          0x0002UL
#define RDCUSR_VX_SP_DATABITS      0x0004UL
#define RDCUSR_VX_SP_STOPBITS      0x0008UL
#define RDCUSR_VX_SP_HANDSHAKING   0x0010UL
#define RDCUSR_VX_SP_PARITY_CHECK  0x0020UL
#define RDCUSR_VX_SP_RLSD          0x0040UL
#define RDCUSR_VX_BAUD_115200      0x00020000UL
#define RDCUSR_VX_BAUD_57600       0x00040000UL
#define RDCUSR_VX_BAUD_USER        0x10000000UL
#define RDCUSR_VX_CE_TXFULL        0x00000100UL
#define RDCUSR_VX_DATABITS_5       0x0001U
#define RDCUSR_VX_DATABITS_6       0x0002U
#define RDCUSR_VX_DATABITS_7       0x0004U
#define RDCUSR_VX_DATABITS_8       0x0008U
#define RDCUSR_VX_DATABITS_16      0x0010U
#define RDCUSR_VX_STOPBITS_10      0x0001U
#define RDCUSR_VX_STOPBITS_15      0x0002U
#define RDCUSR_VX_STOPBITS_20      0x0004U
#define RDCUSR_VX_PARITY_NONE      0x0100U
#define RDCUSR_VX_PARITY_ODD       0x0200U
#define RDCUSR_VX_PARITY_EVEN      0x0400U
#define RDCUSR_VX_PARITY_MARK      0x0800U
#define RDCUSR_VX_PARITY_SPACE     0x1000U

/* ---- vcomm.h's layouts, as facts (packed as vcomm.h packs them) -------- */

typedef struct RdcuSrVxPort RDCUSR_VX_PORT;

#pragma pack(1)

typedef struct RDCUSR_VX_TIMEOUTS {         /* COMMTIMEOUTS */
    AC_U32 ReadIntervalTimeout;
    AC_U32 ReadTotalTimeoutMultiplier;
    AC_U32 ReadTotalTimeoutConstant;
    AC_U32 WriteTotalTimeoutMultiplier;
    AC_U32 WriteTotalTimeoutConstant;
} RDCUSR_VX_TIMEOUTS;

typedef struct RDCUSR_VX_COMSTAT {          /* _COMSTAT */
    AC_U32 BitMask;
    AC_U32 cbInque;
    AC_U32 cbOutque;
} RDCUSR_VX_COMSTAT;

typedef struct RDCUSR_VX_COMMPROP {         /* _COMMPROP */
    AC_U16 wPacketLength;
    AC_U16 wPacketVersion;
    AC_U32 dwServiceMask;
    AC_U32 dwReserved1;
    AC_U32 dwMaxTxQueue;
    AC_U32 dwMaxRxQueue;
    AC_U32 dwMaxBaud;
    AC_U32 dwProvSubType;
    AC_U32 dwProvCapabilities;
    AC_U32 dwSettableParams;
    AC_U32 dwSettableBaud;
    AC_U16 wSettableData;
    AC_U16 wSettableStopParity;
    AC_U32 dwCurrentTxQueue;
    AC_U32 dwCurrentRxQueue;
    AC_U32 dwProvSpec1;
    AC_U32 dwProvSpec2;
    AC_U16 wcProvChar[1];
    AC_U16 filler;
} RDCUSR_VX_COMMPROP;

/* A notification procedure a client gives (C convention). */
typedef void (RDCUSR_VXCC *RDCUSR_VX_NOTIFY)(AC_U32 port, AC_U32 ref, AC_U32 event, AC_U32 sub);

typedef struct RDCUSR_VX_FUNCS {            /* PortFunctions, in its order */
    int (RDCUSR_VXCC *SetCommState)(RDCUSR_VX_PORT *p, AC_DCB *dcb, AC_U32 mask);
    int (RDCUSR_VXCC *GetCommState)(RDCUSR_VX_PORT *p, AC_DCB *dcb);
    int (RDCUSR_VXCC *Setup)(RDCUSR_VX_PORT *p, AC_U8 *rx, AC_U32 cbRx, AC_U8 *tx, AC_U32 cbTx);
    int (RDCUSR_VXCC *TransmitChar)(RDCUSR_VX_PORT *p, AC_U32 ch);
    int (RDCUSR_VXCC *Close)(RDCUSR_VX_PORT *p);
    int (RDCUSR_VXCC *GetQueueStatus)(RDCUSR_VX_PORT *p, RDCUSR_VX_COMSTAT *cs);
    int (RDCUSR_VXCC *ClearError)(RDCUSR_VX_PORT *p, RDCUSR_VX_COMSTAT *cs, AC_U32 *errs);
    int (RDCUSR_VXCC *SetModemStatusShadow)(RDCUSR_VX_PORT *p, AC_U32 mask, AC_U8 *msr);
    int (RDCUSR_VXCC *GetProperties)(RDCUSR_VX_PORT *p, RDCUSR_VX_COMMPROP *cp);
    int (RDCUSR_VXCC *EscapeFunction)(RDCUSR_VX_PORT *p, AC_U32 fn, AC_U32 in, AC_U32 *out);
    int (RDCUSR_VXCC *Purge)(RDCUSR_VX_PORT *p, AC_U32 which);
    int (RDCUSR_VXCC *SetEventMask)(RDCUSR_VX_PORT *p, AC_U32 mask, AC_U32 *events);
    int (RDCUSR_VXCC *GetEventMask)(RDCUSR_VX_PORT *p, AC_U32 mask, AC_U32 *events);
    int (RDCUSR_VXCC *Write)(RDCUSR_VX_PORT *p, AC_U8 *buf, AC_U32 n, AC_U32 *written);
    int (RDCUSR_VXCC *Read)(RDCUSR_VX_PORT *p, AC_U8 *buf, AC_U32 n, AC_U32 *got);
    int (RDCUSR_VXCC *EnableNotification)(RDCUSR_VX_PORT *p, RDCUSR_VX_NOTIFY fn, AC_U32 ref);
    int (RDCUSR_VXCC *SetReadCallBack)(RDCUSR_VX_PORT *p, AC_U32 trigger, RDCUSR_VX_NOTIFY fn, AC_U32 ref);
    int (RDCUSR_VXCC *SetWriteCallBack)(RDCUSR_VX_PORT *p, AC_U32 trigger, RDCUSR_VX_NOTIFY fn, AC_U32 ref);
    int (RDCUSR_VXCC *GetModemStatus)(RDCUSR_VX_PORT *p, AC_U32 *ms);
    int (RDCUSR_VXCC *GetCommConfig)(RDCUSR_VX_PORT *p, AC_U8 *buf, AC_U32 *size);
    int (RDCUSR_VXCC *SetCommConfig)(RDCUSR_VX_PORT *p, AC_U8 *buf, AC_U32 size);
    int (RDCUSR_VXCC *GetError)(RDCUSR_VX_PORT *p, AC_U32 *err);
    int (RDCUSR_VXCC *DeviceIOCtl)(RDCUSR_VX_PORT *p);
} RDCUSR_VX_FUNCS;

typedef struct RDCUSR_VX_PD {               /* PortData */
    AC_U16 PDLength;
    AC_U16 PDVersion;
    const RDCUSR_VX_FUNCS *PDfunctions;
    AC_U32 PDNumFunctions;
    AC_U32 dwLastError;
    AC_U32 dwClientEventMask;
    AC_U32 lpClientEventNotify;
    AC_U32 lpClientReadNotify;
    AC_U32 lpClientWriteNotify;
    AC_U32 dwClientRefData;
    AC_U32 dwWin31Req;
    AC_U32 dwClientEvent;
    AC_U32 dwCallerVMId;
    AC_U32 dwDetectedEvents;
    AC_U32 dwCommError;
    AC_U8  bMSRShadow;
    AC_U16 wFlags;
    AC_U8  LossByte;
    AC_UPTR QInAddr;
    AC_U32 QInSize;
    AC_UPTR QOutAddr;
    AC_U32 QOutSize;
    AC_U32 QInCount;
    AC_U32 QInGet;
    AC_U32 QInPut;
    AC_U32 QOutCount;
    AC_U32 QOutGet;
    AC_U32 QOutPut;
    AC_U32 ValidPortData;
    AC_U32 lpLoadHandle;
    RDCUSR_VX_TIMEOUTS cmto;
    AC_U32 lpReadRequestQueue;
    AC_U32 lpWriteRequestQueue;
    AC_U32 dwLastReceiveTime;
    AC_U32 dwReserved1;
    AC_U32 dwReserved2;
} RDCUSR_VX_PD;

#pragma pack()

/* The table VCOMM is given in each port's PortData. */
extern const RDCUSR_VX_FUNCS RdcuSrVxFuncs;

/* ---- Whether the side serves a device (record 0013, section 7.1) ----- */

#define RDCUSR_VX_OFF_UNSURE   0   /* the platform is neither surely VMM nor surely NT */
#define RDCUSR_VX_ON           1   /* VMM, RdcUsbSerialVcomm 1 */
#define RDCUSR_VX_OFF_ABSENT   2   /* VMM, no RdcUsbSerialVcomm */
#define RDCUSR_VX_OFF_VALUE    3   /* VMM, RdcUsbSerialVcomm not 1 */
#define RDCUSR_VX_OFF_NT       4   /* NT: the value ignored, whatever it holds */

/* The answer from the platform helper's two answers (rdcuplat.h) and the
   value read from the device's driver key at its start (present nonzero
   when a value of the setting's form was read). Pure. */
int RdcuSrVxDecide(int vmm, int nt, int present, unsigned long value);

/* ---- The side's entries (rdcusrvw.c's side table calls them) ---------- */

/* Passive. Returns the chosen number, or 0. The slot stays closed
   until the PDO publishes its name. DriverControl then binds the devnode. */
AC_U32 RdcuSrVpReserve(const RDCUSR_PORT_INFO *info, const AC_PORT_CHOICE *choice);
/* No entry of the port admitted from now; returns once those admitted
   have returned. Passive. */
void RdcuSrVpLeaving(RDCUSR_PORT *port);

/* Query/cancel removal and child disappearance. Neither waits for a
   session. Parent Leaving still drains admitted calls before Detach. */
int RdcuSrVpQueryPnp(RDCUSR_PORT *port, int stop, int query);
void RdcuSrVpChildGone(RDCUSR_PORT *port);
void RdcuSrVpChildStarted(RDCUSR_PORT *port);
void RdcuSrVpChildStopped(RDCUSR_PORT *port, int removing);
void *RdcuSrVwControlChild(unsigned long devnode, RDCUSR_PORT **port);
int RdcuSrVwRename(void *child, unsigned long number);
void RdcuSrVwControlDone(void);
/* The core detached: the name stays with VCOMM, with no port behind it;
   a close deferred before detach goes on. Passive. */
void RdcuSrVpLeft(RDCUSR_PORT *port);

/* A wait of ms, passive, outside interrupt time (rdcusrvw.c). */
void RdcuSrVwSleep(unsigned long ms);

/* ---- For the log and the host test ------------------------------------ */

/* The name of slot n ("" for none) and whether a port is behind it. */
const char *RdcuSrVpName(unsigned long n, int *bound);

#endif /* RDCUSRVP_H */
