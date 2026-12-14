/*
 * rdcuasfk.h - the fake UAS device: a USB Attached SCSI target on the fake
 * lower edge (rdcuclfl.c) bound to the fake host (rdcuclfh.c), for the
 * host suite of the UAS core's engine (tests/host/rdcuastx.c; design
 * record 0012, section 12). A host test's code.
 *
 * The device has interface 0 with a Bulk-Only alternate 0 and a UAS
 * alternate 1, its four endpoints with their Pipe Usage descriptors
 * (UAS 1.0, section 5.3.3): 0x01 command, 0x82 status, 0x83 data in, 0x04
 * data out. FkReset gives the fake lower edge this configuration at High
 * Speed (streamless), or with SuperSpeed companions at SuperSpeed.
 *
 * It runs as the device would (FkStep): it takes COMMAND and TASK
 * MANAGEMENT IUs from the command pipe, answers streamless on the status
 * pipe with READ READY or WRITE READY ahead of the data phase and the
 * SENSE or RESPONSE IU after it, moves the data, and runs the fake lower
 * edge's cancel work. Streamed (Fk.Streamed, set by FkReset at
 * SuperSpeed), each IU goes to the status read posted on the stream of
 * its tag and each command's data to the data transfer on that stream,
 * with no READY unless Fk.StreamReady asks for one; every IU on the
 * command pipe is taken before any is answered, so the commands are live
 * together; a command's answer waits until its stream has a transfer,
 * and with Fk.StreamDataLast the
 * newest command's data moves first, so the streams are answered out of
 * the order the commands came in. Each command takes the next of a script of
 * behaviours (Fk.Script), the ordinary answer when the script is spent.
 * FkStep runs from the fake host's wait hook, at each virtual millisecond
 * of the core's waits, and from the test.
 *
 * The IUs are written and read here by their layouts in UAS 1.0 (section
 * 6.2) and T10's UAS, not by the core's code.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUASFK_H
#define RDCUASFK_H

#include "rdcuclfb.h"

/* What the device does with one command. */
#define FK_ACT_NORMAL       0UL     /* the ordinary answer */
#define FK_ACT_SILENT       1UL     /* takes the IU, never answers: a timeout */
#define FK_ACT_CHECK        2UL     /* CHECK CONDITION with sense, before any READY */
#define FK_ACT_CHECK_READY  3UL     /* READY, then CHECK CONDITION with no data moved */
#define FK_ACT_REFUSE       4UL     /* a RESPONSE IU, Fk.RefuseCode */
#define FK_ACT_SHORT        5UL     /* data in, Fk.ShortBy bytes fewer */
#define FK_ACT_STALL        6UL     /* the data transfer ends RDCUCL_E_STALL */
#define FK_ACT_WRONG_READY  7UL     /* the other READY than the direction's */
#define FK_ACT_DATA_HANG    8UL     /* READY, then the data never moved */
#define FK_ACT_ATTENTION    9UL     /* CHECK CONDITION, UNIT ATTENTION (sense key 6, ASC 29h):
                                       a unit's first answers after a port reset */
#define FK_ACT_BAD_OPCODE  10UL    /* CHECK CONDITION, INVALID COMMAND OPERATION CODE (5/20/00),
                                       before any READY */
#define FK_ACT_CLEAN_REFUSAL 14UL   /* Fk.RefuseStatus before any READY */

/* What the device does with a task management function. */
#define FK_TMF_ANSWER       0UL     /* RESPONSE, TMF COMPLETE, the task(s) ended */
#define FK_TMF_SILENT       1UL     /* never answered */
#define FK_TMF_FAIL         2UL     /* RESPONSE, TMF FAILED, nothing ended */

#define FK_TASKS            32      /* streamed: a tag per stream, at most 31 */
#define FK_STATQ            40
#define FK_SCRIPT           16
#define FK_LUNS             8
/* An hour of the core's waits in one scenario, which none takes (the
   longest takes about half a minute): a broken copy of the engine that
   waits for ever in steps ends the program here (exit 3), as the fake
   host's limit of calls ends one that loops calling (rdcuclfh.c). */
#define FK_LOOK_LIMIT       3600000UL

typedef struct FkTask {
    BOOLEAN         Live;           /* the device holds the task */
    BOOLEAN         Tmf;
    BOOLEAN         Ready;          /* its READY delivered */
    UCHAR           Reserved;
    ULONG           Tag;
    ULONG           Lun;
    UCHAR           Cdb[16];
    ULONG           Due;            /* final answer withheld until this clock time */
    ULONG           Act;
    ULONG           Phase;          /* 0 new, 1 waiting for its data, 2 answered */
    ULONG           Length;         /* the data phase the CDB asks, 0 none */
    BOOLEAN         In;
    UCHAR           Pad[3];
} FK_TASK;

typedef struct FkIu {
    ULONG           Length;
    ULONG           Tag;            /* the task it ends, 0: none ended */
    UCHAR           Bytes[40];
} FK_IU;

typedef struct FkDev {
    /* what the test sets */
    UCHAR           Pdt[FK_LUNS];   /* standard INQUIRY type by LUN-list index */
    ULONG           RefuseUntil;    /* clean TUR refusals on logical unit 1 */
    UCHAR           RefuseStatus;
    UCHAR           CurrentProfile;
    UCHAR           DiscStatus;
    UCHAR           PersistenceEvent;
    UCHAR           DeferredCode;
    BOOLEAN         RejectBlankImmed;
    BOOLEAN         HoldDataOut;
    BOOLEAN         VerifySharedLimit;
    UCHAR           FormatData[12];
    ULONG           LunCount;       /* REPORT LUNS lists these */
    ULONG           LunList[FK_LUNS];
    UCHAR           Qualifier[FK_LUNS]; /* INQUIRY byte 0's peripheral qualifier */
    ULONG           Script[FK_SCRIPT];
    ULONG           ScriptLength;
    ULONG           ScriptAt;
    ULONG           TmfAbort;       /* FK_TMF_* for ABORT TASK */
    ULONG           TmfLunReset;    /* FK_TMF_* for LOGICAL UNIT RESET */
    ULONG           RefuseCode;     /* FK_ACT_REFUSE's response code */
    ULONG           ShortBy;
    BOOLEAN         DelayFinalOnly;
    ULONG           DelayMs;        /* final status delay for DelayOpcode */
    UCHAR           DelayOpcode;
    UCHAR           ProgressAscq;   /* TUR ASC 04h with this qualifier */
    ULONG           ReportFails;    /* REPORT LUNS answered CHECK CONDITION this many times */
    BOOLEAN         TickInHook;     /* the hook runs the core's tick when due */
    BOOLEAN         Off;            /* the hook does nothing */
    BOOLEAN         NoCancelWork;   /* the fake lower edge's cancel work not run */
    BOOLEAN         KeepTmfIu;      /* a TASK MANAGEMENT IU read and answered, its transfer
                                       left queued and marked kept (FakeLeKeep) */
    BOOLEAN         HoldCommandIu; /* read a COMMAND IU before its transfer completes */
    ULONG           HeldGen;        /* the submission of the IU so left, 0 none */
    ULONG           EpCommand;      /* the endpoints the device runs on: 0x01, 0x82, */
    ULONG           EpStatus;       /* 0x83 and 0x04 after FkReset; those of interface */
    ULONG           EpIn;           /* 1 of FkConfigTwo are 0x05, 0x86, 0x87 and 0x08 */
    ULONG           EpOut;
    BOOLEAN         InquirySilent;  /* INQUIRY taken and never answered */
    BOOLEAN         Streamed;       /* answers on the tag's stream (FkReset: at SuperSpeed) */
    BOOLEAN         StreamReady;    /* streamed, a READY sent ahead of the data all the same */
    BOOLEAN         StreamDataLast; /* streamed, the commands' data moved newest first */
    UCHAR           Reserved[2];
    ULONG           ResetAttention; /* the UNIT ATTENTIONs each unit answers after a port
                                       reset, before its scripted answer (FkReset: 1) */
    /* Each unit's identity, as the power entries read it: INQUIRY's vital
       product data pages 0x00, 0x80 (a serial naming the unit and IdGen)
       and 0x83 (one NAA designator), and READ CAPACITY (10) (the last
       block LastLba plus the unit's number, 512-byte blocks). These
       commands, START STOP UNIT and SYNCHRONIZE CACHE (10) take no step
       of the script; SYNCHRONIZE CACHE is answered by SyncAct. */
    ULONG           IdGen;          /* changed: another medium, or another drive */
    ULONG           LastLba;        /* FkReset: 0x0001FFFF */
    BOOLEAN         Removable;
    BOOLEAN         NoMedium;
    BOOLEAN         NoPage80;
    BOOLEAN         NoPage83;
    BOOLEAN         Blank80;
    UCHAR           Page80Reserved;
    BOOLEAN         EmptyDesignator;
    UCHAR           FailVpd;
    UCHAR           AttentionOp;
    UCHAR           AttentionAsc;
    UCHAR           NotReadyAscq;   /* ASC 04h on READ CAPACITY until START UNIT */
    ULONG           BlockLength;    /* zero selects the normal 512 bytes */
    ULONG           ReadAct;
    ULONG           ChangedLun;     /* one plus the LUN with changed LBA 0 */
    ULONG           FirstRead;
    ULONG           FirstSync;
    BOOLEAN         NoVpd;          /* INQUIRY with EVPD answered ILLEGAL REQUEST */
    UCHAR           Reserved2[3];
    ULONG           SyncAct;        /* FK_ACT_NORMAL, _CHECK or _SILENT */

    /* what the device saw */
    ULONG           Commands;
    ULONG           Tmfs;
    ULONG           AbortTasks;
    ULONG           LunResets;
    ULONG           Overlaps;       /* an IU whose tag the device still held */
    ULONG           LiveMax;        /* commands live at once, at most */
    ULONG           BadIus;
    ULONG           LastTag;
    UCHAR           LastCdb[16];
    ULONG           LastCdb0;
    UCHAR           WriteData[512];
    ULONG           WriteLength;
    ULONG           Ticks;          /* the core's ticks the hook ran */
    ULONG           PortResets;     /* port resets the device has seen: each ends every task
                                       and every IU not yet delivered */
    ULONG           SeenResets;     /* the fake lower edge's DevResets when last looked at */
    ULONG           Attention[FK_LUNS]; /* by LunList's place: UNIT ATTENTIONs still owed */
    ULONG           Turs;           /* TEST UNIT READY commands taken */
    ULONG           Syncs;          /* SYNCHRONIZE CACHE (10) commands taken */
    ULONG           Starts;         /* START STOP UNIT with START set, LOEJ clear */
    ULONG           CapReads;       /* READ CAPACITY (10) commands taken */
    ULONG           VpdReads;       /* INQUIRY commands with EVPD taken */
    ULONG           Looks;          /* the hook's runs since FkReset: one per virtual ms of the
                                       core's waits; past FK_LOOK_LIMIT the program ends itself */

    FK_TASK         Task[FK_TASKS];
    FK_IU           StatQ[FK_STATQ];
    ULONG           StatCount;
} FK_DEV;

extern FK_DEV Fk;

/* The fake host and the fake lower edge made afresh and bound, the
   device's configuration given (superSpeed: with companions, the speed
   SuperSpeed; else High Speed), the device reset to two LUNs, 0 and 1,
   answering. host is initialised with the wait hook and the UAS core's
   table of settings (RdcuUasClass.Settings), its store empty. */
void FkReset(RDCUCL_HOST *host, BOOLEAN superSpeed);

/* The instance the hook's tick runs, once Attach has returned. */
void FkSetInstance(RDCUCL_INST *inst);

/* The fake lower edge's pipe of an endpoint address, NULL when not open. */
RDCUCL_PIPE *FkPipe(ULONG address);

/* The device runs until it has nothing more to do now. */
void FkStep(void);

/* Tasks the device holds. */
ULONG FkLive(void);

/* The configuration without its UAS alternate, for a refused attach; and
   one with two interfaces, each with a Bulk-Only alternate 0 and a UAS
   alternate 1 (High Speed). */
extern const UCHAR FkConfigBotOnly[];
extern const ULONG FkConfigBotOnlyLength;
extern const UCHAR FkConfigTwo[];
extern const ULONG FkConfigTwoLength;

#endif /* RDCUASFK_H */
