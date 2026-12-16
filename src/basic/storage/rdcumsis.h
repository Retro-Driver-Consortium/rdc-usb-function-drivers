/*
 * rdcumsis.h - the storage upper side to the I/O Supervisor (design record
 * 0034; record 0027): one side for Windows 95 under rdc-winwdm's
 * WINWDM.386 and for Windows 98 and ME, entered when the platform helper
 * says VMM (question 666). For each unit the unit core passes up it has a
 * child devnode made, for which the I/O Supervisor loads the port driver
 * file rdcumsio.pdr, which passes the I/O Supervisor's events for it to
 * the side (section 2.12, questions 885 to 889, which replace the side's
 * own registration of section 2.11); the side answers the unit at
 * AEP_DEVICE_INQUIRY, inserts its calldown at AEP_CONFIG_DCB, puts the I/O
 * Supervisor's requests into the unit core's requests and the answers back
 * (sections 2.4 and 2.5), runs each unit's medium watch (section 2.6), and
 * at a unit's removal has its child reported gone, the I/O Supervisor
 * ending the DCB with the devnode (section 2.12, replacing section 2.7's
 * ISP_DESTROY_DCB).
 *
 * It holds no device-kind logic and includes no header of any system:
 * every call into the kernel, VMM, SHELL or the I/O Supervisor is made
 * through the table RDCUMS_IS_ENV, which the VxD part (rdcumsiv.c, x86
 * alone) fills over the kernel and int 20h and the host test fills with a
 * fake (question 670). What the VxD part reads of an IOP it puts in the
 * side's part of the IOP, RDCUMS_IS_IO, and writes back from it.
 *
 * Contexts, in the words of the contract and of rdcumsun.h: the notices
 * (RdcuMsIsSide's entries) in work context; RdcuMsIsDpc at DISPATCH_LEVEL
 * in the side's DPC; RdcuMsIsRequest in whatever context the I/O
 * Supervisor calls the request routine in, any IRQL, the side's lock not
 * taken there; RdcuMsIsAer in the I/O Supervisor's event context;
 * RdcuMsIsChildGone at PASSIVE_LEVEL, in the child's removal. The side's
 * lock (Env->Lock) is taken only in the DPC, in work context, in
 * RdcuMsIsChildGone and in RdcuMsIsAer (whose
 * events came at IRQL 0 in the system VM on 98 SE and ME, the AEP for a
 * critical shutdown alone with interrupts off, which takes no lock:
 * docs/testing/storage-probe-98-me.md, U4), and never held across a call
 * of the I/O Supervisor or a callback.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUMSIS_H
#define RDCUMSIS_H

#include "rdcumsun.h"
#include "rdcumswd.h"
#include "rdcumsfs.h"
#include "rdcumsip.h"
#include "rdcumscw.h"
#include "rdcuiotr.h"

#ifdef __cplusplus
extern "C" {
#endif

/* AEP functions and results (Windows 95 DDK, INC32\AEP.H; the Windows 98
   DDK's AEP.H for 22 to 29). */
#define RDCUMS_IS_AEP_INITIALIZE        0U
#define RDCUMS_IS_AEP_SYSTEM_CRIT_SHUTDOWN 1U
#define RDCUMS_IS_AEP_BOOT_COMPLETE     2U
#define RDCUMS_IS_AEP_CONFIG_DCB        3U
#define RDCUMS_IS_AEP_UNCONFIG_DCB      4U
#define RDCUMS_IS_AEP_IOP_TIMEOUT       5U
#define RDCUMS_IS_AEP_DEVICE_INQUIRY    6U
#define RDCUMS_IS_AEP_HALF_SEC          7U
#define RDCUMS_IS_AEP_4_SECS            10U
#define RDCUMS_IS_AEP_REAL_MODE_HANDOFF 13U
#define RDCUMS_IS_AEP_SYSTEM_SHUTDOWN   14U
#define RDCUMS_IS_AEP_UNINITIALIZE      15U
#define RDCUMS_IS_AEP_DCB_LOCK          16U
#define RDCUMS_IS_AEP_MOUNT_NOTIFY      17U
#define RDCUMS_IS_AEP_CREATE_VRP        18U
#define RDCUMS_IS_AEP_DESTROY_VRP       19U
#define RDCUMS_IS_AEP_REFRESH_DRIVE     20U
#define RDCUMS_IS_AEP_PEND_UNCONFIG_DCB 21U
#define RDCUMS_IS_AEP_1E_VEC_UPDATE     22U
#define RDCUMS_IS_AEP_SYSTEM_REBOOT     26U
#define RDCUMS_IS_AEP_POWER_MESSAGE     28U
#define RDCUMS_IS_AEP_SUCCESS           0U
#define RDCUMS_IS_AEP_NO_MORE_DEVICES   2U
#define RDCUMS_IS_AEP_FAILURE           0xFFFFU

/* The SRB status of a function the side has nothing to do for (winpdr.c's
   do_srb answers them so). */
#define RDCUMS_IS_SRB_SUCCESS           0x01U

typedef struct _RDCUMS_IS_REC RDCUMS_IS_REC;
typedef struct _RDCUMS_IS_IO RDCUMS_IS_IO;
typedef struct _IS_BRIDGE IS_BRIDGE;

/* The side's own block for a request given to the unit core (question
   706): the request, its sense and, after the block, Room bytes for its
   data, so that nothing the controller may reach is the I/O Supervisor's.
   A timed out or removed IOP leaves the block with the core, Io then
   NULL. A kept completion retires the block for the session. */
typedef struct _RDCUMS_IS_BLK {
    RDCUMS_REQ      Req;
    RDCUMS_IS_IO   *Io;
    RDCUMS_IS_REC  *Record;
    struct _RDCUMS_IS_BLK *Next;
#if defined(RDCUMS_WD_BOOT)
    int             BootTracked;
#endif
    long            DispatchClaim;
    long            LadderClaims; /* single recovery ladder across this IOP */
    volatile long   Launched;
    volatile long   DispatchClosed;
    long            Refs;          /* reserve/worker reference and transport notices */
    int             ReturnKept;
    int             ReserveRetired; /* counted as missing while private ownership remains */
    int             TransportKept;
    struct _RDCUMS_IS_BLK *HandbackNext;
    struct _RDCUMS_IS_BLK *AsyncNext;
    unsigned long   AsyncDue;
    int             AsyncAction;
    int             BridgeWaiting;
    int             BudgetCharged;
    IS_BRIDGE      *Bridge;
    int             AsyncNoRetry;
#ifdef RDCU_IOTR
    RDCU_IOTICK     TraceDone;
#endif
    unsigned long   Room;
    unsigned char   Sense[18];
    unsigned char   Pad[2];
} RDCUMS_IS_BLK;

/* The side's part of an IOP, in the room the calldown's expansion length
   asks for. The VxD part fills Link to SrbSense at the request routine; the
   side fills the rest and answers IorStatus and Answer. */
struct _RDCUMS_IS_IO {
    void           *Link[2];        /* the ingress list's entry: the VxD part's */
    void           *Iop;            /* the VxD part's */
    RDCUMS_IS_REC  *Rec;            /* from the DCB's port-specific word */
    RDCUMS_IP_IOR   Ior;
    int             HasSrb;         /* the IOR carries a valid SRB */
    RDCUMS_FS_SRB   Srb;            /* its fields */
    unsigned char  *SrbData;        /* its data buffer, or NULL */
    /* the side's */
    RDCUMS_IS_IO   *Next;
    RDCUMS_IS_IO   *GivenNext;      /* its record's list of IOPs given to the unit core */
    unsigned long   Stamp;          /* the snapshot at ingress (section 2.6) */
    unsigned long   ToldGen;        /* a CHANGED's generation */
    unsigned long   ToldSeq;        /* a CHANGED's sequence number, 0 for none */
    RDCUMS_IP_CUR   Cur;
    unsigned long   PieceBytes;
    unsigned long   PieceStarted;
    unsigned long   AcceptedMs;
#ifdef RDCU_IOTR
    RDCU_IOTICK     TraceAccepted;
    RDCU_IOTICK     TraceWaiting;
    RDCU_IOTICK     TracePreviousDone;
    RDCU_IOTICK     TraceScatterEnd;
    RDCU_IOTICK     TraceTurnFrom;  /* its record's last callback start, taken at ingress */
    int             TraceRefill;
#endif
#ifdef RDCUCL_LOG_E9
    unsigned long   IngressBlock;
    unsigned long   IngressMax;
    unsigned long   IngressDemands;
    unsigned char   IngressSg;
    unsigned char   IngressTraced;
    unsigned long   IngressPieces;
#endif
    unsigned long   Attempt;
    unsigned long   DeadlineMs;
    unsigned long   ActiveMs;
    unsigned long   RetryCredit;
    unsigned long   ReserveSince;
    unsigned long   WakeGeneration;
    unsigned char   ReserveWait;
    unsigned long   PortUntil;
    unsigned char   PortWait;
    unsigned long   TimingId;      /* assigned at DPC registration; zero on the legacy route */
    unsigned char   Replayed;
    unsigned char   PieceRetried;
    unsigned char   GivenOnce;     /* a device launch won before a continuation */
    unsigned char   SrbScatter;
    unsigned char   Retries;
    unsigned char   MediumRetried;
    unsigned char   Recovered;
    RDCUMS_FS_PLAN  Plan;
    RDCUMS_REQ      Req;            /* the request as built, Data the IOP's own address;
                                       given to the core as a copy in Blk */
    RDCUMS_IS_BLK  *Blk;            /* the side's block, or NULL */
    unsigned char   Sense[18];
    unsigned char   Pad[2];
    /* the answer */
    unsigned int    IorStatus;
    RDCUMS_FS_ANSWER Answer;        /* with HasSrb; SenseCopy bytes of Sense to copy */
};

/* What the side asks of the system: the VxD part's, or the test's. */
typedef struct _RDCUMS_IS_ENV {
    /* the side's spin lock (DPC, work, appy time) */
    void          (*Lock)(void);
    void          (*Unlock)(void);
    /* Interlocked ingress, any IRQL. A timed live push writes AcceptedMs
       immediately before publishing the IOP. */
    void          (*Push)(RDCUMS_IS_IO *Io, int Stopped, int Timed);
    RDCUMS_IS_IO *(*Pop)(RDCUMS_IS_REC *Rec); /* NULL takes a committed stopped reply */
    void          (*Kick)(void);
    /* interlocked counts, any IRQL: the new value */
    long          (*Inc)(long *P);
    long          (*Dec)(long *P);
    /* Nonpaged memory: allocate in work, free at DISPATCH_LEVEL or below. */
    void         *(*Alloc)(unsigned long Bytes);
    void          (*Free)(void *P);
    /* a short wait in work context */
    void          (*Pause)(void);
    /* the unit's child devnode asked of the system (section 2.12): a child
       device of Fe's for Rec, of the kind (rdcumsip.h) and number given,
       made and the system told; 0 when done. Rec is the child's from then
       until RdcuMsIsChildGone is called for it. Work context. */
    int           (*Child)(RDCUMS_IS_REC *Rec, void *Fe, unsigned int Kind, unsigned int Number);
    /* the system told Rec's child is gone; nothing when it has none, Rec
       not read. Work context. */
    void          (*Unchild)(RDCUMS_IS_REC *Rec);
    /* ISP_CREATE_DDB for the devnode given: the DDB or NULL */
    void         *(*CreateDdb)(unsigned long DevNode);
    /* writes the fields into the inquiry DCB of AEP_DEVICE_INQUIRY, its
       port name and its port-specific word Rec, the I/O Supervisor's unit
       number left as it is */
    void          (*FillDcb)(void *Dcb, const RDCUMS_IP_DCB *F, RDCUMS_IS_REC *Rec);
    /* the medium's size and protection into a DCB */
    void          (*SizeDcb)(void *Dcb, unsigned long Low, unsigned long High, int Writeable);
    /* ISP_INSERT_CALLDOWN of the request routine on the DCB with the DDB
       and load group given, unless its calldown list holds the routine
       already: 0 when it holds it */
    int           (*Insert)(void *Dcb, void *Ddb, unsigned int Lgn);
    /* 1 when a DCB of the real mode mapper is the unit's (section 2.8) */
    int           (*BiosDisk)(const RDCUMS_UNIT_INFO *U);
    /* writes Io's answer into its IOP and calls the IOP's callback */
    void          (*Done)(RDCUMS_IS_IO *Io);
    /* a line of the log */
    void          (*Log)(const char *What, unsigned long A, unsigned long B);
    /* a line of the probe or E9 build (questions 807 and 1437) */
    void          (*Trace)(const char *What, unsigned long A, unsigned long B);
    /* Monotonic milliseconds. Callable at any IRQL without the side
       lock at ingress, and at DISPATCH_LEVEL with the side lock. */
    unsigned long (*Now)(void);
    /* Restore the owned IOP's timer, DISPATCH_LEVEL or below, the lock held. */
    void          (*Rearm)(void *Iop);
    /* Schedule reserve work without waiting, DISPATCH_LEVEL or below, lock held. */
    void          (*QueueWork)(void);
    /* Delay a retry in work context, the lock not held. */
    void          (*RetryPause)(unsigned long Ms);
    /* Associated drive letters and the non-forced IFSMgr removal query.
       IOS event context, no side lock held. */
    unsigned long (*Drives)(const void *Dcb);
    long          (*QueryVolume)(unsigned int Drive);
    /* Timed raw ingress publication after the last call pin drops.
       A calldown acknowledges it before its interlocked raw scan. */
    void          (*KickRaw)(void);
    void          (*ScanRaw)(void);
    /* An async disk DONE published while no calldown scan owns it, from
       the engine's completion, no lock held: run the calldown turn here
       when the caller is a DPC and no turn is running, reserved or
       paused, and return 1; else return 0 and the side kicks (record
       0089, section 17). NULL: the side always kicks. */
    int           (*Inline)(void);
    /* After live timed ingress is visible and the call pin has dropped,
       return 1 if this request ran a turn. NULL or refusal uses KickRaw.
       StackTop is the request entry's ESP in an x86 performance build. */
    int           (*Direct)(ULONG StackTop);
#ifdef RDCUMS_PROBE
    /* the probe build alone (design record 0049, section 8, U2): VMM's
       VMM_GetSystemInitState, for the inquiry's line */
    unsigned long (*InitState)(void);
#endif
} RDCUMS_IS_ENV;

/* An event of the I/O Supervisor as the VxD part reads it. */
typedef struct _RDCUMS_IS_AEP {
    unsigned int    Func;
    unsigned int    Lgn;            /* AEP_lgn */
    unsigned int    Unit;           /* AEP_DEVICE_INQUIRY: the inquiry DCB's DCB_unit_on_ctl */
    void           *Ddb;            /* in: AEP_ddb; out, at AEP_INITIALIZE: the DDB made */
    void           *Dcb;            /* the DCB of a DCB event and of AEP_DEVICE_INQUIRY */
    unsigned long   DevNode;        /* AEP_INITIALIZE: its devnode */
    void           *Iop;            /* AEP_IOP_TIMEOUT: the IOP that timed out (AEP_i_t_o_iop) */
    RDCUMS_IS_REC  *Rec;            /* the port-specific word of a physical DCB of the
                                       side's port name, or at AEP_INITIALIZE the record
                                       whose child the devnode is, else NULL: checked by
                                       the side */
} RDCUMS_IS_AEP;

#define RDCUMS_IS_IOR_STATUSES (RDCUMS_IP_S_WRITE_PROTECT + 1U)

typedef struct _RDCUMS_IS_COUNTS {
    long Iops;
    long Retries;
    long Recovered;
    long Errors[RDCUMS_IS_IOR_STATUSES];
    long SrbErrors;
    long TimerRearms;
    long TimeoutRearms;
    long Timeouts;
    long BlockWaits;
    long KeptBlocks;
} RDCUMS_IS_COUNTS;

/* A unit's record. */
struct _RDCUMS_IS_REC {
    RDCUMS_IS_REC  *Next;
    RDCUMS_UNIT    *Unit;           /* until RdcuMsUnitLeft returns */
    RDCUMS_INST    *Inst;
    void           *Fe;
    void           *Dcb;
    unsigned int    Kind;
    unsigned char   Number;
    volatile unsigned char Closed;
    volatile unsigned char Draining; /* the DCB is being removed */
    unsigned char   State;          /* RDCUMS_IS_ST_* */
    unsigned char   Served;         /* medium ready and of the kind's block size */
    unsigned char   Writeable;
    unsigned char   Warned;         /* a medium of another block size logged */
    unsigned char   Bios;           /* found a BIOS drive at its inquiry (section 2.8) */
    unsigned char   Child;          /* its child device stands (section 2.12) */
    void           *Ddb;            /* the DDB made at its devnode's AEP_INITIALIZE */
    void           *InqDcb;         /* the inquiry DCB its fields were written into */
    unsigned long   SizeLow;
    unsigned long   SizeHigh;
    unsigned long   Gen;            /* the unit's generation, from its notices */
    unsigned long   Snapshot;       /* the generation delivered (section 2.6) */
    unsigned long   Seq;            /* the last CHANGED's sequence number */
    unsigned long   PublishedSeq;
    RDCUMS_CW       Watch;
    long            Calls;          /* calls of IOS into the side for it */
    void           *Ingress[2];     /* the VxD part's interlocked list head */
    long            DrainAnswers;   /* 17h answers while Draining */
    long            Outstanding;    /* IOPs not yet called back */
#if defined(RDCUMS_WD_BOOT)
    long            Transport;      /* blocks left to asynchronous completion */
    unsigned char   Kept;
    unsigned char   BootPin;        /* calibrated DCB may outlive NTKERN */
#endif
    /* The CD acknowledgement reserve, under the side's lock. A busy
       header pins the record until the private sense clear completes. */
    RDCUMS_IS_BLK  *AckBlock;
    int             AckBusy;      /* the current header is borrowed */
    int             AckInUse;     /* all borrowed headers pin the record */
    int             AckRefill;
    RDCUMS_IS_BLK  *FreeBlocks;
    IS_BRIDGE      *FreeBridge;
    unsigned int    BridgeBlocks;  /* free plus live blocks, excluding retired */
    int             BridgeRefill;
    RDCUMS_IS_IO   *WaitHead;
    RDCUMS_IS_IO   *WaitTail;
    unsigned long   BounceRoom;   /* fixed before the DCB can be published */
    unsigned long   DiskPieceMax;
    unsigned int    Blocks;
    unsigned int    InUse;
    int             Refill;
    long            Submitting;     /* submissions in progress */
    unsigned long   WakeReserved;
    unsigned long   HoldingIo;      /* timed predecessor through callback, side lock */
    unsigned long   FenceGen;    /* device qualification generation, side lock */
    unsigned long   FenceStamp;  /* medium at the time admission closed */
    int             FenceStarted;
    int             FenceUnsafe;
    RDCUMS_IS_IO   *Given;          /* IOPs given to the unit core and not come back, under the
                                       side's lock: answered by the side itself at their time-out
                                       or the unit's leaving (questions 934 and 935) */
    RDCUMS_IS_COUNTS Counts;
    RDCUMS_IP_DCB   Fields;
    RDCUMS_UNIT_INFO Info;          /* at the arrival */
#ifdef RDCU_IOTR
    RDCU_IOTICK     TraceLastDone;  /* the last async disk piece's engine completion, until
                                       the next piece's submit takes it; side lock */
    RDCU_IOTICK     TraceCbStart;   /* the last timed READ or WRITE callback's start, until
                                       the next such IOP's ingress takes it */
#endif
};

#define RDCUMS_IS_ST_NEW        0U  /* its child asked; no AEP_INITIALIZE for it, or its devnode uninitialized with its unit standing */
#define RDCUMS_IS_ST_LIVE       1U  /* its DCB configured, its calldown inserted */
#define RDCUMS_IS_ST_ENDED      3U  /* no DCB, or its DCB unconfigured: may be freed */
#define RDCUMS_IS_ST_KEPT       4U  /* the I/O Supervisor may hold its address: kept */
#define RDCUMS_IS_ST_ASKED      5U  /* its inquiry answered, its DCB not configured yet */
#define RDCUMS_IS_ST_BOUND      6U  /* a DDB made at its devnode's AEP_INITIALIZE */

/* The side's table for the front end (rdcumswd.h). */
extern const RDCUMS_WD_SIDE RdcuMsIsSide;

/* Once, before the side is chosen. DiskRetry is for the NTKERN route. */
void RdcuMsIsInit(const RDCUMS_IS_ENV *Env, int DiskRetry);

/* Before accepting requests, lock not held. The NTKERN route supplies a
   one-shot timer. Program is called from DPC or work with the side lock
   held. A delay of zero disarms it. */
void RdcuMsIsEnableTiming(void (*Program)(unsigned long DelayMs, RDCU_IOT_TIMER_STAMPS *Timer));
void RdcuMsIsEnableIngressTimer(void (*Program)(int Active));

/* Timer DPC, side lock not held. Never runs the calldown body. */
void RdcuMsIsWatchdog(void);
#ifdef RDCUCL_LOG_E9
/* Diagnostic timer DPC. */
void RdcuMsIsTraceWindow(void);
#endif

/* The request routine's work, Io filled by the VxD part (section 2.4). */
void RdcuMsIsRequest(RDCUMS_IS_IO *Io);

/* The side's DPC. */
/* Nonzero requests a later turn. */
#ifdef RDCU_IP_PREAMBLE
int RdcuMsIsTimedDpc(ULONG Kind);
#else
int RdcuMsIsDpc(void);
#endif

/* Replenish the nonpaged reserve in work context. Takes the side's lock. */
void RdcuMsIsWork(void);

/* An event of the I/O Supervisor for the side, passed by the port driver
   file (section 2.12). The AEP result. */
unsigned int RdcuMsIsAer(RDCUMS_IS_AEP *A);

/* Rec's child device deleted (section 2.12): the record no longer the
   child's. */
void RdcuMsIsChildGone(RDCUMS_IS_REC *Rec);

/* The VxD part's (rdcumsiv.c, x86 alone): fills the environment over the
   kernel and int 20h, calls RdcuMsIsInit, holds the image with a named
   device object of Driver (a PDRIVER_OBJECT) and gives RdcuMsIsSide; NULL,
   nothing else done, when that device cannot be made or the kernel that
   loaded the image is neither NTKERN nor WINWDM.386, told by the DevLoader
   value of the driver key DriverEntry was given (Path, UTF-16, Bytes its
   length in bytes, as a UNICODE_STRING holds them; section 2.16, question
   1120). Called once, from the front end's DriverEntry, when the platform
   helper says VMM. The start's first phase (question
   1060): the holding device is left marked initializing
   (DO_DEVICE_INITIALIZING), not ready to be opened; the table's Begin, the second phase, opens it, and the
   caller calls Begin once it has published the table and its dispatch
   stands. */
#if defined(RDCUMS_WD_BOOT)
#include "rdcumsib.h"
int RdcuMsIsBootUnitReady(void *Fe, const RDCUMS_UNIT *Unit);
int RdcuMsIsBootIdle(RDCUMS_IS_REC *Rec);
int RdcuMsWdBootKeep(const RDCUMS_IS_REC *Rec);
int RdcuMsWdBootDcb(RDCUMS_IS_REC *Rec, const RDCUMS_IB_BOOT *Boot);
const RDCU_MSBV_MATCH *RdcuMsWdBootMatch(const RDCUMS_IS_REC *Rec);
void RdcuMsWdBootVolume(const RDCUMS_IS_REC *Rec, const void *Physical,
                       const void *Logical, const void *Owner,
                       unsigned int Drive, unsigned int Designator, ULONG Partition);
#endif

/* The boot PDO relay is confined to the NTKERN IOS side. */
void RdcuMsIsEnableAsyncDisk(void);
int RdcuMsIvIsBootSide(const RDCUMS_WD_SIDE *Side);

const RDCUMS_WD_SIDE *RdcuMsIvSide(void *Driver, const unsigned short *Path, unsigned int Bytes);

/* For the host test: whether a record stands, and how many. */
unsigned long RdcuMsIsRecords(void);

/* For the host test: the blocks kept for the session (question 706). */
unsigned long RdcuMsIsKept(void);

#ifdef __cplusplus
}
#endif

#endif
