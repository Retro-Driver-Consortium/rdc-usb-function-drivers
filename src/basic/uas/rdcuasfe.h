/*
 * rdcuasfe.h - what the UAS WDM front end's two files share (design record
 * 0030; record 0037): the function device (rdcuasfd.c) and a unit's device
 * (rdcuaspd.c), their extensions, the record of one request and the calls
 * between the two files. Included after the kit's wdm.h and srb.h; not a
 * header of the class-driver contract.
 *
 * Locking: one spin lock a function device (UAS_FDO.Lock) over its units'
 * list, each unit's flags and lists, the engine's instance as admitted,
 * the count of calls into the engine, the thread's list and the power
 * state (PowerDown, PowerLow, Asleep, ResumeCheck). It is never
 * held over a call into the engine, the WDM host or the kernel's I/O
 * manager.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUASFE_H
#define RDCUASFE_H

#include "rdcuclwh.h"
#include "rdcuasif.h"
#include "rdcuasfm.h"
#include "rdcuaswp.h"
#include "rdcuasmu.h"
#include "rdcuasbw.h"

#define UAS_FE_KIND_FDO     0x46554153UL    /* 'SAUF' */
#define UAS_FE_KIND_PDO     0x50554153UL    /* 'SAUP' */
#define UAS_FE_KIND_PORT    0x52554153UL    /* 'SAUR' */
#define UAS_PORTS_MAX       64UL            /* port numbers tried for a free name (question 926) */
#define UAS_FE_LOW_SYSTEM   0x00000001UL    /* the system state set below working (question 965) */
#define UAS_FE_LOW_DEVICE   0x00000002UL    /* the device state set below D0 */
#define UAS_SERIAL_MAX      128             /* the serial's room, its zero included (xHCI98's Serial) */

/* What a request's record carries to the engine (record 0037, sections 5
   and 6). */
#define UAS_CMD_EXECUTE     1UL     /* SRB_FUNCTION_EXECUTE_SCSI: RdcuUasSubmit */
#define UAS_CMD_ABORT       2UL     /* RdcuUasAbort, Victim the request aborted */
#define UAS_CMD_RESET_LUN   3UL     /* RdcuUasResetLun */
#define UAS_CMD_RESET_DEV   4UL     /* RdcuUasResetDevice */
#define UAS_CMD_FLUSH       5UL     /* RdcuUasFlush */
#define UAS_CMD_PT          6UL     /* a program's SCSI or ATA pass-through: RdcuUasSubmit (record 0046, section 6) */
#define UAS_CMD_SMART       7UL     /* a SMART request of IOCTL_SCSI_MINIPORT: RdcuUasSubmit */
#define UAS_CMD_PT_ABORT    8UL     /* optical SPTI abort, no control IRP */
#define UAS_PD_NAMES_MAX    64UL    /* names tried for a unit's device (question 1024) */

typedef struct UasFdo UAS_FDO;
typedef struct UasPdo UAS_PDO;
typedef struct UasCmd UAS_CMD;

/* One SRB's record, from its dispatch until its IRP completes; for ever
   when the engine answers it KEPT (record 0037, question 704). */
struct UasCmd {
    UAS_FDO            *Fdo;            /* stable through late handback */
    BOOLEAN             DeviceRefs;     /* references on the parent and unit */
    RDCUUAS_REQ         Req;            /* the engine's while it holds it */
    UCHAR               Sense[RDCUUAS_FM_SENSE];
    RDCUMS_FS_SRB       Fs;
    RDCUMS_FS_PLAN      Plan;
    ULONG               Kind;           /* UAS_CMD_* */
    PIRP                Irp;
    PSCSI_REQUEST_BLOCK Srb;
    UAS_PDO            *Pdo;
    UAS_CMD            *Next;           /* on its unit's list, or the thread's */
    UAS_CMD            *Victim;         /* UAS_CMD_ABORT: a reference held */
    /* UAS_CMD_PT and UAS_CMD_SMART (Srb NULL): the plan, the direct form's
       pages locked, SMART's data, the buffer's lengths */
    UAS_PT_PLAN         PtPlan;
    UAS_SMART_PLAN      Smart;
    PMDL                UserMdl;
    PUCHAR              Data;
    ULONG               OutLength;
    ULONG               Room;
    LONG                Refs;           /* 1 for the request, 1 an abort that names it */
    BOOLEAN             InEngine;       /* on its unit's Active list */
    BOOLEAN             Kept;
    BOOLEAN             MapperSubmitted; /* published after the submit call returns */
    LONG                OpticalAbortQueued; /* one control across cancel and teardown */
    UAS_CMD            *PassAbort;      /* reserved control, under cancel spin lock */
    BOOLEAN             PassReady;      /* submit returned successfully enough to abort */
    BOOLEAN             PassCancelled;  /* under cancel spin lock */
    BOOLEAN             PassComplete;   /* under cancel spin lock */
    BOOLEAN             OpticalLong;    /* NT optical policy, before admission */
    KEVENT              OpticalDone;    /* the selected rundown victim left Active */
    BOOLEAN             MapperAborted;  /* the deadline abort was issued */
    ULONGLONG           AdmitTick;
    ULONG               MapperTotal;
    RDCUUAS_REQ         MapperAbort;    /* owns a reference until engine handback */
};

/* A unit's device (record 0037, sections 3 and 8). */
struct UasPdo {
    ULONG               Kind;           /* UAS_FE_KIND_PDO */
    PDEVICE_OBJECT      Self;
    UAS_FDO            *Fdo;            /* NULL once unlinked */
    ULONG               Lun;
    UCHAR               Inquiry[RDCUUAS_INQUIRY_LENGTH];
    BOOLEAN             ProbedOptical;  /* latest successful INQUIRY, under FDO Lock */
    char                Serial[UAS_SERIAL_MAX];  /* the device's serial when this unit was made, or
                                                    empty: its ids and uniqueness for its life
                                                    (record 0046, section 5) */
    BOOLEAN             Present;        /* listed by the last attach */
    BOOLEAN             Started;
    BOOLEAN             Removed;        /* its removal seen */
    BOOLEAN             Claimed;
    BOOLEAN             Kept;           /* a kept request reaches it: never deleted */
    BOOLEAN             Open;           /* admits requests: from its making or start until its close */
    BOOLEAN             Gone;           /* surprise-removed: no request but close and cleanup */
    LONG                Busy;           /* 1 for itself, 1 a dispatch inside */
    LONG                Unlinking;      /* closes dispatch before its parent is cleared */
    KEVENT              Idle;           /* notification: Busy reached 0 */
    UAS_CMD            *Active;         /* requests the engine holds, its hold's among them */
    ULONG               MapperIoctls;  /* refused IOCTL bits, under the FDO lock */
    ULONG               MapperSrbs;    /* bounded MDL diagnostic count, under the FDO lock */
    ULONG               MapperLarge;   /* bounded count above the advertisement */
    ULONG               MapperRefused; /* bounded count above the engine limit */
    ULONG               MapperOutstanding; /* execute SRBs from admission to handback */
    ULONG               MapperCompletions;  /* cancellation diagnostics, under the FDO lock */
    ULONG               MapperAborts;       /* ABORT_COMMAND diagnostics, under the FDO lock */
    ULONG               MapperUnknown;      /* unknown IOCTL diagnostics, under the FDO lock */
    ULONG               MapperDeadlines;    /* deadline diagnostics, under the FDO lock */
    LONG                Refusals;       /* requests it refused, logged up to UAS_REFUSALS_LOGGED (question 929) */
};

#define UAS_REFUSALS_LOGGED 64L

/* The device that holds a function device's SCSI port number on NT,
   \Device\ScsiPortN (record 0037, section 13; question 926): no request of
   it is taken. */
typedef struct UasPort {
    ULONG               Kind;           /* UAS_FE_KIND_PORT */
    ULONG               Number;
} UAS_PORT;

/* The function device (record 0037, sections 2, 6 and 8). */
struct UasFdo {
    ULONG               Kind;           /* UAS_FE_KIND_FDO */
    PDEVICE_OBJECT      Self;
    PDEVICE_OBJECT      Pdo;            /* the bus's */
    PDEVICE_OBJECT      Lower;
    KSPIN_LOCK          Lock;
    RDCUCL_HOST        *Host;           /* while the engine is bound */
    RDCUCL_INST        *Inst;           /* while calls into the engine are admitted */
    LONG                Users;          /* calls into the engine in flight */
    BOOLEAN             Stopping;       /* Users' end is waited for */
    BOOLEAN             Removed;
    BOOLEAN             Kept;           /* a kept request reaches it: never deleted */
    BOOLEAN             Streamed;
    BOOLEAN             Mapper;
    BOOLEAN             MapperLatched;
    BOOLEAN             MapperAfterResume; /* next admitted execute SRB, under Lock */
    ULONG               MapperValue;
    KEVENT              NoUsers;        /* notification: Users reached 0 while Stopping */
    LONG                Holds;          /* 1 for the device itself, 1 a request in flight */
    KEVENT              NoHolds;
    ULONG               MaxTransfer;
    char                Serial[UAS_SERIAL_MAX];  /* read at the last start, or empty (question 1021) */
    ULONG               UnitCount;
    UAS_PDO            *Units[RDCUUAS_MAX_LUNS];
    /* the front end's thread (question 700) */
    PVOID               ThreadObj;
    HANDLE              ThreadHandle;
    BOOLEAN             ThreadRuns;
    BOOLEAN             Ending;
    BOOLEAN             JoinThread;     /* WDM 1.10 answered: the join waits on the thread (question 1003) */
    UCHAR               Reserved[1];
    KEVENT              Wake;           /* synchronization: work on the list, or the end */
    KEVENT              Ended;          /* notification: the thread's last act */
    UAS_CMD            *WorkHead;
    UAS_CMD            *WorkTail;
    /* power (record 0037, section 15): a set-power below the working state
       waits for the thread, which suspends the engine and passes it down;
       a set-power back to the working state, completed below, has the
       thread resume it once neither state is below working */
    PIRP                PowerDown[2];   /* by type: [0] system, [1] device */
    BOOLEAN             OpticalStopping; /* NT optical removal admission gate */
    ULONG               OpticalActive; /* long requests until engine handback */
    ULONG               OpticalQuery;  /* downward power query hold, under Lock */
    ULONG               PowerLow;       /* UAS_FE_LOW_*: the states last set below working */
    RDCUCL_WH_POWER     BusPower;       /* the power worker owns the declaration */
    BOOLEAN             Asleep;         /* the engine's Suspend made, its Resume not yet */
    BOOLEAN             ResumeCheck;    /* a set-power to working completed below: the thread to look */
    UCHAR               PowerReserved[2];
    UAS_FDO            *Next;           /* the driver's list of function devices */
    /* its SCSI port number on NT, from its first start to its removal
       (question 926); PortDev NULL when it has none */
    PDEVICE_OBJECT      PortDev;
    ULONG               PortNumber;
    /* the device's vendor and product, read with the serial, for the log */
    USHORT              Vendor;
    USHORT              Product;
    /* on 98 and ME with the I/O Supervisor side (rdcuasfv.c, record
       0047): the unit core's host while it stands, published on the
       device under rdcuasfv.c's lock, the engine as its transport */
    RDCUCL_HOST        *MsHost;
    UAS_FDO            *FvNext;
    RDCUUAS_MU          Mu;
    RDCUMS_XPORT        Xport;
    /* the bus's records (record 0037, sections 17.5 and 17.6), the
       thread's alone: their state for the device's life, the send's block
       from the thread's making to its end (NULL: none, or given up), the
       interrupt time of the last pass, and what the pass reads */
    UAS_BR              Br;
    UAS_TELE           *Tele;
    ULONGLONG           TeleAt;
    RDCUUAS_STATS       TeleStats;
    RDCUUAS_FAILS       TeleFails;
    RDCUUAS_LUN_INFO    TeleLuns;
};

/* rdcuasfd.c, for rdcuaspd.c. */
extern PDRIVER_OBJECT UasFeDriver;
RDCUCL_INST *UasFeEnter(UAS_FDO *fdo);          /* a call into the engine admitted, or NULL */
void UasFeLeave(UAS_FDO *fdo);
BOOLEAN UasFeQueueWork(UAS_FDO *fdo, UAS_CMD *cmd);  /* to the thread; FALSE when it takes none */
NTSTATUS UasFeComplete(PIRP irp, NTSTATUS status, ULONG_PTR information);
void UasFeWaitSignal(PKEVENT event);          /* PASSIVE_LEVEL, until signalled */
USHORT UasFeName(WCHAR *buf, const char *base, ULONG n);  /* base and n's digits, 32 WCHARs; the length */

/* rdcuaspd.c, for rdcuasfd.c. */
NTSTATUS UasPdCreate(UAS_FDO *fdo, ULONG lun, const UCHAR *inquiry, UAS_PDO **made);
NTSTATUS UasPdDispatch(UAS_PDO *pdo, PIRP irp);
/* Work context, outside the FDO lock. A selected victim is referenced for
   the wait. A returned control owns its own reference. */
UAS_CMD *UasPdOpticalAbort(UAS_FDO *fdo, BOOLEAN takeQueued, UAS_CMD **victim);
void UasPdWork(UAS_FDO *fdo, UAS_CMD *cmd, RDCUCL_INST *inst);  /* on the thread */
void UasPdRundown(UAS_PDO *pdo);                               /* PASSIVE_LEVEL */
void UasPdCmdPut(UAS_CMD *cmd);               /* release a retained command reference */
void UasPdEndCmd(UAS_CMD *cmd, ULONG srbStatus);  /* a request ended at once */

/* rdcuasfv.c, for rdcuasfd.c (x86 alone; record 0047): the side taken at
   DriverEntry under VMM, after the dispatch table; the side's own devices'
   requests, asked before any extension is read; the unit core bound over
   the engine once the engine's instance is published, and stopped after
   the engine's stop; the side's children added to the bus relations
   (FALSE: no memory); the side's children deleted at the removal. Each
   does nothing when the side was not taken. */
#if !defined(_WIN64)
void UasFvBegin(PDRIVER_OBJECT driver, PUNICODE_STRING path);
BOOLEAN UasFvOn(void);
BOOLEAN UasFvNative(void);
BOOLEAN UasFvRequest(PDEVICE_OBJECT dev, PIRP irp, NTSTATUS *status);
void UasFvBind(UAS_FDO *fdo, const RDCUUAS_LUN_INFO *info, ULONG pieceKB);
void UasFvUnbind(UAS_FDO *fdo);
BOOLEAN UasFvRelations(UAS_FDO *fdo, PIRP irp);
void UasFvGone(UAS_FDO *fdo);
#endif

#endif /* RDCUASFE_H */
