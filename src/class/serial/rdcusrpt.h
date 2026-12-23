/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcusrpt.h - the serial core's port engine, its own header (design record
 * 0013, sections 3 to 6 and 16). Private to rdcusrpt.c, rdcusrcl.c and their
 * test; an upper side includes rdcusrif.h.
 *
 * Structured after usb-wdm-free's src/serial/usbcom ucio.c and usbcom.h
 * (commit 8f8ad83), function by function as
 * scripts/arrival-serial/serial-engine-map.json places them.
 *
 * Copyright (C) 2026 Yeo Kheng Meng
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUSRPT_H
#define RDCUSRPT_H

#include "rdcuclen.h"
#include "rdcusrch.h"

#define UC_IN_MAX       16       /* the most bulk IN transfers (RdcUsbSerialRxTransfers) */
#define UC_OUT_SIZE     4096
#define UC_NOTIFY_SIZE  64
#define UC_NOTE_JOIN    128      /* a notification being joined from its packets */
#define UC_OPS          64       /* control operations queued per port */
/* Of them, kept for a session's end: a close's flush (UCIF_CLOSE_OPS), the
   close and a status poll. */
#define UC_OPS_RESERVED (UCIF_CLOSE_OPS + 2)
#define UC_STATES       64       /* states owed to a session */
#define UC_DRAIN_MS     1000     /* bound even for a stalled UART or a low baud rate */
#define UC_CONTROL_DATA 19       /* CP210x communication status report */
#define UC_CONTROL_MS   1000     /* one control transfer */

/* Resume restores the line state outside the queue, in this order, from the
   operations last sent; repeated resumes coalesce. */
#define UC_RS_OPEN      0x01
#define UC_RS_LINE      0x02
#define UC_RS_FLOW      0x04
#define UC_RS_CONTROL   0x08
#define UC_RS_BREAK     0x10
#define UC_RESET_TRIES  3        /* pipe resets before a pipe is left halted */
#define UC_POLL_MS      100      /* CP210x modem status poll while open */
#define UC_STATUS_TICKS 2        /* FTDI: whole poll periods after the opens with no status
                                    report before bulk OUT goes anyway */

typedef struct UC_RX_PACKET {
    AC_U16 Bytes;
    AC_U16 State;
    BOOLEAN HasState, Reported;
} UC_RX_PACKET;

typedef struct UC_XFER {
    RDCUCL_XFER     X;
    RDCUSR_PORT    *Port;
    PUCHAR          Buffer;
    ULONG           Length;         /* valid bytes (IN: received) */
    ULONG           Offset;         /* IN: bytes already delivered */
    UCHAR           Busy;           /* the layer below's, or on its way there */
    UCHAR           Going;          /* on its way: the submit has not returned */
    UCHAR           CancelOwed;     /* cancelled while on its way */
    UCHAR           Filtered;       /* this held IN span has passed the flow filter */
    UC_RX_PACKET   *Packets;
    ULONG           PacketCount, PacketAt;
    UCHAR           Held;           /* IN: completed, not yet all delivered */
    UCHAR           Drop;           /* IN: purged or closed while being delivered */
    UCHAR           FlowByte;       /* automatic XON/XOFF transfer */
    UCHAR           Internal;       /* a simulated break byte, outside the upper queue */
    UCHAR           Kept;           /* completed RDCUCL_E_KEPT: never ours again */
    UCHAR           Index;
    UCHAR           Kind;           /* UC_X_* */
    ULONG           Gen;            /* IN: the port's RxGen when it was submitted */
} UC_XFER;

#define UC_X_IN      1
#define UC_X_OUT     2
#define UC_X_NOTIFY  3

struct RdcuSrPort {
    RDCUCL_HOST    *Host;
    RDCUCL_INST    *Inst;           /* 0 once Detach has let the port go */
    ULONG           Index;
    AC_FUNC         Func;
    AC_CHIP         Chip;
    ULONG           TxHeaderSize;
    ULONG           Caps;           /* UCIF_CAP_* */
    UCIF_LIMITS Limits;                  /* capabilities published at attach */
    ULONG           Quirks;
    RDCUCL_PIPE    *InPipe, *OutPipe, *NotifyPipe;
    ULONG           RxTransfers, RxSize, NotifySize, RxPacketStride;
    ULONG           Refs;           /* the instance's and the open session's */
    BOOLEAN         Dead;           /* Detach has let it go: no host, no lock */
    BOOLEAN         KeepMem;        /* a transfer kept: never freed */

    /* Everything below under the instance's lock. */
    BOOLEAN         Gone;           /* the device is leaving (Detach, or the layer below said so) */
    BOOLEAN         GoneOwed;       /* the open session's Gone, not yet made */
    BOOLEAN         Suspended;      /* asleep, or in a device reset */
    BOOLEAN         Open;           /* a session is open (or closing) */
    BOOLEAN         Closing;
    BOOLEAN         DrainingOut;
    ULONG           DrainAt;
    BOOLEAN         PulseWaiting;
    BOOLEAN         PulseCancelling;
    ULONG           PulseAt, PulseMs;
    BOOLEAN         RunActive, Pulling;
    BOOLEAN         Pumping, PumpAgain; /* one context submits; another asks it to look again */
    ULONG           Run;            /* the token of the run in progress, or of the last */
    ULONG           Calls;          /* entries in progress, waited for by Detach */
    ULONG           Goings;         /* submits and pipe resets holding pipe handles */
    ULONG           ClosesLeft;     /* closes still queued or running */
    UCIF_CALLBACKS  Cb;
    int (*FlowPull)(void *, unsigned long, unsigned char *);
    void (*FlowRequeue)(void *, unsigned long, unsigned char);
    UCIF_RX_FILTER  RxFilter;
    unsigned long (*RxFilterPacket)(void *, unsigned long, unsigned short, unsigned char *, unsigned long);
    long (*RxPacket)(void *, unsigned long, unsigned short, int, const unsigned char *, unsigned long);

    BOOLEAN         RxHalted, TxHalted, NotifyHalted;
    BOOLEAN         HaveLine, HaveControl, HaveFlow;
    BOOLEAN         ResendPending;  /* resume: restore the line state when idle */
    BOOLEAN         AwaitStatus;    /* FTDI: no bulk OUT before a fresh status after the open */
    ULONG           RestoreMask;    /* UC_RS_*: restore operations still to run */
    ULONG           CurRestore;     /* the UC_RS_* in progress, 0 if the head is the queue's */
    UCIF_OP         SentLine, SentControl, SentFlow, SentBreak;
    ULONG           RxResets, TxResets, NotifyResets;

    /* Owed to the session. */
    AC_U16          LastLines;      /* modem lines for errors generated by the engine */
    AC_U16          States[UC_STATES];
    ULONG           StHead, StCount;
    ULONG           DoneCount;      /* OUT transfers ended, TxDone not yet made */
    ULONG           DoneSent;
    BOOLEAN         TxWant;         /* ask TxPull again */
    BOOLEAN         RxFull;         /* Rx took less: wait for UCK_RX */
    ULONG           RxKicks;        /* UCK_RX so far, so one during Rx is not lost */

    /* IN completions in arrival order (indexes into In[]). */
    UCHAR           RxOrder[UC_IN_MAX];
    ULONG           RxHead, RxCount;
    UC_XFER        *RxInUse;        /* being delivered */
    UC_XFER         In[UC_IN_MAX];
    UC_XFER         Out;
    UC_XFER         Notify;
    UCHAR           Note[UC_NOTE_JOIN]; /* a notification's packets joined */
    ULONG           NoteLen;

    int             IoGrant;        /* status gives one RX or TX opportunity */
    BOOLEAN         TxFlow;
    UCHAR           TxFlowByte, TxFlowWire;
    ULONG           TxStaged;       /* bytes waiting for device admission */
    ULONG           TxEpoch;        /* invalidates an admission in flight */
    BOOLEAN         TxChecking;
    BOOLEAN         TxHeld;        /* software XOFF covers a staged pull too */
    ULONG TxFlowSerial;
    BOOLEAN         DrivenIo;
    BOOLEAN         SoftRts;
    BOOLEAN         RxFlowActive;  /* a one-request receive throttle is in flight */
    BOOLEAN         RxFlowValue;   /* the last confirmed receive throttle */
    BOOLEAN         RxFlowTarget;
    BOOLEAN         RxFlowRetry;
    ULONG           RxFlowRetryAt;
    BOOLEAN         CtlBusy;        /* a control transfer is running (Work) */
    UCHAR           CtlData[UC_CONTROL_DATA];
    ULONG           CtlLen;         /* IN bytes the last step returned */
    BOOLEAN         CtlOk;          /* the last step succeeded */
    UCHAR           PollReasons;     /* shared interrupt hints pending for this session */
    BOOLEAN         PollArmed;
    BOOLEAN         PollDue;        /* a status poll is owed */
    ULONG           PollAt;         /* the clock the armed poll is due at */
    ULONG           StatusTicks;
    BOOLEAN         OpenPending;    /* chip: no bulk transfer until its opens have run */
    BOOLEAN         RestoreOpenOwed;
    ULONG           OpensLeft;
    ULONG           RxGen;          /* bumped at open and suspend: older INs carry no status */
    ULONG           OpenGen;        /* the session's number; its open carries it in Value */
    ULONG           RestoreGen;
    UCIF_OP         Ops[UC_OPS];
    ULONG           OpHead, OpCount;
    ULONG           OpStep;         /* step of the head operation */

    /* The session's settings and what of them is owed to the queue. */
    AC_DCB          Dcb;
    BOOLEAN         LineKnown, LineDirty, CtlKnown, CtlDirty;
    BOOLEAN         RawBaud;        /* raw line coding uses literal baud even in the CBR range */
    AC_U8           WireDtr, WireRts;
    ULONG           WantFlow, HwFlow;
};

struct RdcuClInst {
    RDCUCL_HOST    *Host;
    RDCUCL_DEV     *Dev;
    RDCUCL_DEV_INFO Info;
    ULONG           Quirks;
    int             Family;
    ULONG           NumPorts;
    RDCUSR_PORT    *Ports[AC_MAX_FUNCS];
    RDCUCL_PIPE    *SharedPipe;
    RDCUCL_XFER     SharedXfer;
    UCHAR           SharedBuffer[UC_NOTIFY_SIZE];
    ULONG           SharedGeneration, SharedSubmitted;
    ULONG           SharedSessions[AC_MAX_FUNCS], SharedReaders;
    ULONG           SharedResets;
    BOOLEAN         SharedBusy, SharedRetire, SharedClosing, SharedHalted, SharedKept;
    BOOLEAN         SharedHandback, SharedDetached, SharedDisabled;
};

/* A bridge other than the FTDI reads RdcUsbSerialRxSize bytes a request, not
   one packet, and its receive slots are sized for that: set by the host
   before the first attach (rdcusrpt.c, UcRxOnePacket; record 0013, section 21). */
extern BOOLEAN RdcuSrLongBridgeRx;

/* rdcusrpt.c. Contexts are rdcuclle.h's words; "lock not held" for all. */
RDCUCL_STATUS UcPortCreate(RDCUCL_INST *inst, ULONG index, const AC_FUNC *f,
                           ULONG rx_transfers, ULONG rx_size, RDCUSR_PORT **out);   /* work */
RDCUCL_STATUS UcPortOpenPipes(RDCUSR_PORT *p);      /* work; nothing open on a failure */
RDCUCL_STATUS UcPortClosePipes(RDCUSR_PORT *p);     /* work; RDCUCL_OK or RDCUCL_E_KEPT */
RDCUCL_STATUS UcPortInit(RDCUSR_PORT *p, ULONG op);           /* work: the chip's AC_OP_INIT */
void          UcPortFree(RDCUSR_PORT *p);           /* work, deferred */
void          UcPortStop(RDCUSR_PORT *p);           /* work: Gone, and the end of everything */
BOOLEAN       UcPortRelease(RDCUSR_PORT *p);        /* work: Detach's last touch; FALSE, try again */
void          UcPortSuspend(RDCUSR_PORT *p);        /* work */
void          UcPortSettle(RDCUSR_PORT *p);         /* work: no submit on its way, after a suspend */
void          UcPortQuiet(RDCUSR_PORT *p);          /* work: the pipes cancelled, after a suspend */
void          UcPortResume(RDCUSR_PORT *p);         /* work */
void          UcPortWork(RDCUSR_PORT *p);           /* work */
void          UcPortTick(RDCUSR_PORT *p);           /* deferred */

/* Instance worker and quiesced instance lifecycle, lock not held. */
RDCUCL_STATUS UcSharedOpen(RDCUCL_INST *inst);
void          UcSharedDrain(RDCUCL_INST *inst, BOOLEAN close);
void          UcSharedWork(RDCUCL_INST *inst);

#endif /* RDCUSRPT_H */
