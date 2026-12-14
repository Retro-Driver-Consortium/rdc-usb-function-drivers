/*
 * rdcumsco.c (WINUSB 1.4's usbmsc.c) - USB mass storage (Bulk-Only and CBI transports) and its
 * logical units: the storage unit core (design record 0016, section 5), its interface rdcumsun.h.
 *
 * Bulk-Only and CBI commands run synchronously in work context, one command
 * at a time, each stage a transfer waited for (src/common/rdcuclsx.h).
 */

/*
 * Changed on arrival in rdc-usb-function-drivers: src/usbmsc.c in the
 * WINUSB 1.4 NT-line snapshot as it stood at 1.3, with the virtual block
 * targets (usbblk.h: SD card readers and NVMe) left out and three setting
 * names renamed (design record 0004, section 2); the virtual block target
 * itself has since come in as the target unit (design record 0022, section
 * 14), its slots, usbtree's queries and usbblk.h still left out. Every line of the source is placed by
 * scripts/arrival/storage-ranges.json, the names by renames-storage.json;
 * the unchanged file is candidate/usbnt/storage/usbmsc.c. The file's name
 * takes the rdcu prefix (roadmap question 31).
 * WINUSB 1.4's UAS transport is left out by the same map (design record
 * 0016, section 6, step 4; roadmap question 302): a UAS device is the UAS
 * core's (task 3.7), and an interface whose protocol is not Bulk-Only or
 * CBI is refused here, a UAS alternate beside it not looked for.
 * Since design record 0047 an instance may also be attached over an engine
 * its host gives (RdcuMsAttachOver, MSC_PROTO_UAS): in the UAS image on
 * Windows 98 and ME the UAS core's engine, each command given to it and
 * its answer read (XpCommand), so that the units' media work, the watch,
 * the poll and the notices serve the UAS units as they serve a Bulk-Only
 * drive's; the command path's two transports are unchanged.
 *
 * The slots are not here (design record 0016, section 6, step 5;
 * section 18): WINUSB 1.4's table of targets, its placeholder medium,
 * fixed-medium mode, partition count, request queue and the storage
 * class's attach, detach and service entries are the slot layer's,
 * rdcumssl.c, placed there by the same map. What a slot held of its
 * logical unit is the unit's here (RDCUMS_UNIT, one for each logical unit
 * of the instance), and a request reaches it as an RDCUMS_REQ.
 *
 * On the class-driver contract (design record 0016, section 6, step 6;
 * section 19): the lower edge (src/include/rdcuclle.h), the services
 * (rdcuclsv.h) and the entries (rdcuclen.h, the class table RdcuMsClass),
 * with no header of rdc-usb-core's interim seam; a stage is a transfer of
 * the helper of src/common (rdcuclsx.h), its data the request's own
 * address, the core's own memory for the command block, the status and its
 * own commands' answers; the queued Bulk-Only form and the page lists are
 * left out (roadmap questions 303 and 306). A host of the seam reaches it
 * through the glue, rdcumssg.c.
 *
 * On the SCSI command helpers (design record 0025, section 7): every
 * command block the core builds of its own is written by src/common's
 * rdcuscmd.c, and every sense data it reads is decoded by RdcuScmdSense
 * (SyncSense and SenseKey). The values the core gives a builder are its
 * own constants or are bounded where they are made, so no builder here
 * refuses one, and the length a builder returns is not read. A host's own
 * command block is sent as the host made it; READ(6) and WRITE(6), MODE
 * SENSE(6) to a device that is not a disk, and a READ or WRITE past block
 * FFFFFFFFh are built anew by the helpers, the host's fields that the
 * builder does not take copied in after. CBI's Command Block Reset is the
 * transport's own block, not a SCSI command, and is built here.
 *
 * The medium change watch (design record 0022, sections 4 and 13): each
 * unit keeps the watch of rdcumscw.h over its generation, MediaGen, which
 * moves at every sign that the medium may not be the one the system was
 * told of: a unit attention for a medium change (06h/28h) at any command
 * of the unit's, the core's own and a host's quiet ones included, and on a
 * unit whose device reports a removable medium a unit attention for a
 * reset (06h/29h) and the end of every device reset; a medium found gone
 * or come; a change a host says (RdcuMsSetAttention). A request stamped
 * before its unit's generation moved is answered UNIT ATTENTION 06h/28h,
 * not sent; the slot's pending attention of WINUSB 1.4 is this.
 */

#include "rdcumsun.h"
#include "rdcuclut.h"
#include "rdcuclsx.h"
#include "rdcuscmd.h"
#include "rdcumscw.h"

#define MSC_BUF_SIZE        0x200  /* the core's own commands' answers: at most 259 bytes */
#define MSC_CMD_MAX         0x10000 /* the data of one command at most (record 0016, section 4) */
#define MSC_PIPE_MAX        0x8000  /* RDCUCL_PIPE_CAPS.MaxLength of a bulk pipe (question 306) */
#define MSC_INT_MAX         0x400   /* of the interrupt pipe (question 506) */
#define MSC_RESET_WAIT_MS   2000    /* a reset's begin waits so long for a command beside it to leave */
#define MSC_STAGE_MS        20000UL /* the data and status stages' own bound */

#define MSC_PROTO_CBI_INT   0x00
#define MSC_PROTO_CBI       0x01
#define MSC_PROTO_BOT       0x50
#define MSC_PROTO_UAS       RDCUMS_PROTOCOL_UAS    /* an engine the host gives: the UAS engine (design record 0047, section 2) */
#define MSC_PROTO_VIRT      0xFE    /* a target unit, RDCUMS_PROTOCOL_TARGET: its module answers its commands */

#define MSC_OK              0
#define MSC_FAILED          1
#define MSC_ERROR           2
#define MSC_NODEV           3
#define MSC_ISOLATED        6       /* private transport work still outstanding */
#define MSC_TIMEOUT         5       /* scoped send gate or command expired */
#define MSC_KEPT            4       /* a transfer of the instance kept by the layer below */
#define MSC_CB_DISPATCHED   0x01    /* the command was handed to the transport */
#define MSC_CB_MOVED        0x02    /* data may have moved, whatever the residue says */

#define CBW_SIGNATURE       0x43425355
#define CSW_SIGNATURE       0x53425355

#define SCSI_DIR_NONE           0       /* RDCUMS_DIR_*, as rdcumssc.h has them */
#define SCSI_DIR_IN             1
#define SCSI_DIR_OUT            2
#define SCSIST_GOOD             0x00
#define SCSIST_CHECK_CONDITION  0x02

/* bmRequestType (USB 2.0 9.3.1) */
#define MSC_RT_CLASS_OUT    0x21    /* host to device, class, interface */
#define MSC_RT_CLASS_IN     0xA1    /* device to host, class, interface */
#define MSC_RT_STD_IN       0x80    /* device to host, standard, device */
#define MSC_DT_STRING       0x03
#define MSC_DT_INTERFACE    0x04
#define MSC_DT_ENDPOINT     0x05
#define MSC_EP_BULK         2
#define MSC_EP_INTERRUPT    3
#define MSC_CLASS_MSC       0x08
#define MSC_SET_MAXKB       0       /* RdcuMsSettings[0] */


#define SCSIOP_TEST_UNIT_READY  0x00
#define SCSIOP_REQUEST_SENSE    0x03
#define SCSIOP_FORMAT_UNIT      0x04
#define SCSIOP_READ6            0x08
#define SCSIOP_WRITE6           0x0A
#define SCSIOP_INQUIRY          0x12
#define SCSIOP_MODE_SELECT6     0x15
#define SCSIOP_MODE_SENSE6      0x1A
#define SCSIOP_START_STOP       0x1B
#define SCSIOP_SEND_DIAGNOSTIC  0x1D    /* Command Block Reset (CBI 1.1, section 2.2) */
#define SCSIOP_MEDIUM_REMOVAL   0x1E
#define SCSIOP_READ_CAPACITY    0x25
#define SCSIOP_READ10           0x28
#define SCSIOP_WRITE10          0x2A
#define SCSIOP_VERIFY10         0x2F
#define SCSIOP_SYNC_CACHE       0x35
#define SCSIOP_MODE_SELECT10    0x55
#define SCSIOP_MODE_SENSE10     0x5A
#define SCSIOP_READ12           0xA8
#define SCSIOP_WRITE12          0xAA
#define SCSIOP_READ16           0x88    /* SBC-3, 5.13 */
#define SCSIOP_WRITE16          0x8A    /* SBC-3, 5.36 */
#define SCSIOP_SERVICE_IN16     0x9E    /* SERVICE ACTION IN(16), SBC-3, 5.16 */
#define SA_READ_CAPACITY16      0x10    /* its service action READ CAPACITY(16) */

#define SENSE_NOT_READY         0x02
#define SENSE_ILLEGAL_REQUEST   0x05
#define SENSE_UNIT_ATTENTION    0x06
#define SENSE_DATA_PROTECT      0x07

typedef struct RdcuClInst MSC_DEV;

#define MSC_COMMAND_IDLE     0
#define MSC_COMMAND_WORKER   1
#define MSC_COMMAND_ASYNC    2
#define MSC_WORK_TURN_MS     30UL
#define MSC_WORK_REST_MS     10UL

#define MSC_MAX_LUNS        16      /* GET MAX LUN answers at most 15 (Bulk-Only 1.0, 3.2) */

/* A logical unit: what WINUSB 1.4's slot held of it (design record 0016,
   section 18); the slot's own fields are the slot layer's */
struct _RDCUMS_UNIT {
    MSC_DEV    *Msc;
    UCHAR       Lun;
    UCHAR       Standing;       /* from RdcuMsUnitArrived until RdcuMsUnitLeft */
    UCHAR       CommandOwner;  /* MSC_COMMAND_*, under the host lock */
    UCHAR       NoMedium;       /* no medium at the arrival (NOT READY, 3Ah): a card reader's slot */
    UCHAR       Ejected;        /* made ready for removal */
    UCHAR       Type;           /* the device's type, 0 for every disk type */
    UCHAR       WriteProtect;
    UCHAR       Accessed;       /* a read or write succeeded since the arrival or the last removal */
    UCHAR       Dirty;          /* set when a WRITE-class command is issued, unless cleanly refused */
    UCHAR       MediaReady;
    UCHAR       SenseValid;
    UCHAR       DevRmb;         /* the device's own RMB bit */
    UCHAR       Rescan;         /* the medium may be new: read it again */
    UCHAR       PollGone;       /* media poll: no medium seen since the unit was made ready for removal */
    UCHAR       PollFlags;      /* RDCUMS_POLL_*, the host's (RdcuMsSetPoll) */
    ULONG       PollEvery;      /* the media poll's interval, 0 = none (RdcuMsSetPoll) */
    ULONG       QualifyMediaGen; /* before device qualification, serialized work */
    ULONG       MediaGen;       /* the generation: moved at every sign of a new medium */
    RDCUMS_CW   Watch;          /* the generation the system was told of (design record 0022,
                                   section 4), under the instance's lock */
    ULONG       PollMs;         /* last media poll */
    ULONG       Identity;
    ULONG       LastLba;        /* FFFFFFFFh at or past 2 TB, as READ CAPACITY(10) answers */
    ULONG       LastLbaLow;     /* the last block's full address, low and high halves */
    ULONG       LastLbaHigh;    /* (record 0009, change S6) */
    ULONG       BlockSize;
    ULONG       XferCeiling;   /* upper-side capacity, fixed at publication */
    UCHAR       Inquiry[36];
    UCHAR       Sense[18];
};

struct RdcuClInst {
    RDCUCL_HOST *Host;
    RDCUCL_DEV *Dev;
    UCHAR       Iface;
    UCHAR       Alt;
    UCHAR       SubClass;
    UCHAR       Proto;
    UCHAR       MaxLun;
    UCHAR       Gone;           /* detached, the device gone or a wait cancelled; under the lock, never cleared */
    UCHAR       Resetting;     /* failed restore remains gated until retry */
    UCHAR       InCmd;          /* commands in hand (MscCommandD), under the lock */
    UCHAR       CmdBits;        /* MSC_CB_* for the last MscCommandD, read by its caller at once.
                                   BotCheckCsw, XpResult and the native proof OR in MSC_CB_MOVED.
                                   XpResult clears MSC_CB_DISPATCHED for a proved pre-send refusal.
                                   MscCommandD clears it when the native command's first stage was not submitted. */
    ULONG       ResetGen;       /* device resets begun, under the lock */
    ULONG       CmdGen;         /* ResetGen when the command in hand began */
    UCHAR       CdbPad12;
    UCHAR       IgnoreResidue;  /* the CSW data residue is garbage (many card readers): data moved counts */
    UCHAR       Recover;        /* CBI: recovery to run again */
    UCHAR       SenseValid;
    UCHAR       SenseLun;
    UCHAR       SenseLen;       /* bytes of the sense data last read or kept, at most 18 */
    UCHAR       Kept;           /* a transfer kept by the layer below: nothing more is sent (record 0016,
                                   section 4); under the lock, never cleared */
    USHORT      Vendor;         /* for the log (record 0016, section 2) */
    USHORT      Product;
    UCHAR       DevDesc[18];
    ULONG       Tag;
    ULONG       Identity;
    ULONG       MaxXfer;        /* bytes per device command */
    const RDCUST_TIMING *Timing;  /* serial work only, during a scoped execution */
    RDCUST_PROOF Proof;
    ULONG       ScopedSends;
    UCHAR       ScopedStatus;
    UCHAR       ScopedScsi;
#ifdef RDCU_IOS_PERF
    RDCU_IOT_ROUTE *PerfRoute;
    RDCUMS_REQ *PerfUas;
    int PerfData;
#endif
    BOOLEAN     NativeTimed;
    BOOLEAN     NativeSent;     /* the command submitted its own CBW or ADSC */
    BOOLEAN     NativeRecovering;
    BOOLEAN     NativeResetProved;
    BOOLEAN     NativeDrainFailed;
    RDCUMS_CONTROL_EX ControlEx;
    BOOLEAN     NativeTaskEnded;
    BOOLEAN     NativeNoData;    /* validated BOT failure before a data transfer */
    ULONG       NativeUntil;
    ULONG       QualifyGeneration; /* admission gate, under the host lock */
    void      (*Qualified)(RDCUMS_INST *, ULONG);
    ULONG       QualifyRound;   /* serialized work; zero until transport proof */
    ULONG       QualifyStart;
    ULONG       QualifyResetGen;
    ULONG       ProbeGeneration;
    ULONG       ProbeUntil;
    BOOLEAN     QualifyFailed;
    ULONG       StageMs;        /* the data and status stages' bound of the command running */
    RDCUCL_PIPE *In;            /* BOT/CBI bulk pipes */
    RDCUCL_PIPE *Out;
    RDCUCL_PIPE *Intr;
    RDCUCL_SYNC Sync;           /* the bulk pipes' transfers */
    RDCUCL_SYNC SyncInt;        /* the interrupt pipe's */
    UCHAR      *Cbw;            /* CBW at 0, CSW at 32, CBI status at 48 */
    UCHAR      *Buf;
    UCHAR       Sense[18];      /* CBI with no interrupt: sense of the last failed command */
    RDCUMS_REQ *QHead;          /* RdcuMsSubmit's queue, under the lock */
    RDCUMS_REQ *QTail;
    BOOLEAN     WorkerWaiting; /* work pass found the async owner, under the lock */
    BOOLEAN     Attaching;     /* probes and publication share the command state */
    ULONG       WorkerTurnUntil;
    RDCUMS_UNIT Units[MSC_MAX_LUNS];
    RDCUMS_XPORT Xport;         /* MSC_PROTO_UAS: the host's transport, copied (design record 0047) */
    /* a target unit's (design record 0022, section 14): its module's commands
       in place of a device's; no Dev, no pipe */
    const RDCUMS_TARGET_OPS *VOps;
    void       *VCtx;
    UCHAR       VSense[18];     /* the sense data of the module's last check condition */
    UCHAR       VSenseValid;
    char        VName[24];      /* for the log */
};

/* ------------------------------------------------------------------ */
/* The lower edge                                                       */
/* ------------------------------------------------------------------ */

/* What an operation's status says of the instance (record 0016, section
   4): a kept transfer makes it dead; the device gone, or a wait cancelled
   by the detach's beginning, makes it gone; both under the lock, never
   cleared, and every caller reads them (MscOff) after a status that is not
   RDCUCL_OK. A transfer cancelled with the wait not cancelled is a peer's
   reset: an ordinary failure. */
static RDCUCL_STATUS MscSeen(MSC_DEV *m, RDCUCL_STATUS s, BOOLEAN Detached)
{
    RDCUCL_TOKEN tok;

    if (s == RDCUCL_E_KEPT || s == RDCUCL_E_GONE || Detached) {
        tok = RdcuClLock(m->Host);
        if (s == RDCUCL_E_KEPT) {
            m->Kept = 1;
        } else {
            m->Gone = 1;
        }
        RdcuClUnlock(m->Host, tok);
    }
    return s;
}

/* Nothing more is sent: gone or dead */
static BOOLEAN MscOff(MSC_DEV *m)
{
    return (BOOLEAN)(m->Gone || m->Kept);
}

/* Resetting, or a reset the command in hand has crossed, though it has
   ended (record 0016, section 19): read under the lock, a reset running
   beside a command (rdcuclen.h). A command that crossed one sends nothing
   more: its pipes are not the ones it began on, its device not as it left
   it. */
static BOOLEAN MscResetting(MSC_DEV *m)
{
    RDCUCL_TOKEN tok = RdcuClLock(m->Host);
    BOOLEAN r = (BOOLEAN)(m->Resetting != 0 || (m->InCmd != 0 && m->CmdGen != m->ResetGen));

    RdcuClUnlock(m->Host, tok);
    return r;
}

/* Serialized command work, no lock held. Native command stages share
   one absolute cutoff so data, status and sense cannot renew the cap. */
static ULONG MscStageLeft(MSC_DEV *m, ULONG Ms)
{
    LONG left;

    if (!m->NativeTimed) {
        return Ms;
    }
    left = RDCUST_LEFT(RdcuClClockMs(), m->NativeUntil);
    if (left <= 0) {
        if (!m->NativeRecovering) {
            m->ScopedStatus = RDCUMS_S_TIMEOUT;
        }
        return 0;
    }
    return (Ms == 0 || (ULONG)left < Ms) ? (ULONG)left : Ms;
}

/* Serialized command work, no lock held. Native recovery owns a separate
   reserve, still within the same IOP deadline. */
static void MscNativeRecovery(MSC_DEV *m)
{
    ULONG now;
    LONG left;

    if (!m->NativeTimed || m->NativeRecovering) {
        return;
    }
    if (m->ProbeGeneration != 0) {
        m->NativeRecovering = TRUE;
        return;                 /* a probe cannot extend the detached round */
    }
    now = RdcuClClockMs();
    if (RDCUST_LEFT(now, m->NativeUntil) <= 0) {
        m->ScopedStatus = RDCUMS_S_TIMEOUT;
    }
    left = RDCUST_LEFT(now, m->Timing->DeadlineMs - 2000UL);
    m->NativeUntil = now;
    if (left > 0) {
        m->NativeUntil += (ULONG)left < 10000UL ? (ULONG)left : 10000UL;
    }
    m->NativeRecovering = TRUE;
}

/* Serialized work, lock not held. The pipe and stage time were checked.
   An IN transfer may be short. */
static RDCUCL_STATUS MscSubmitXfer(MSC_DEV *m, RDCUCL_PIPE *p, UCHAR *Buf, ULONG Len, ULONG Ms, ULONG *Got, BOOLEAN *Submitted)
{
    RDCUCL_SYNC *ctx = (p != NULL && p == m->Intr) ? &m->SyncInt : &m->Sync;
    ULONG got = 0;
    RDCUCL_STATUS s;

#ifdef RDCU_IOS_PERF
    if (m->PerfRoute != NULL) {
        ctx->PerfRoute = m->PerfRoute;
        ctx->PerfData = m->PerfData;
    }
#endif
    s = RdcuClSyncTransferEx(ctx, p, Buf, Len, (p == m->Out) ? 0 : RDCUCL_XF_SHORT_OK, Ms, &got, Submitted);
#ifdef RDCU_IOS_PERF
    if (m->PerfRoute != NULL) {
        ctx->PerfRoute = NULL;
    }
#endif
    *Got = got;
    return MscSeen(m, s, ctx->Detached);
}

static RDCUCL_STATUS MscXfer(MSC_DEV *m, RDCUCL_PIPE *p, UCHAR *Buf, ULONG Len, ULONG Ms,
                            ULONG *Got, BOOLEAN *Submitted)
{
    *Got = 0;
    if (Submitted != NULL) {
        *Submitted = FALSE;
    }
    if (p == NULL) {
        return RDCUCL_E_PARAM;
    }
    Ms = MscStageLeft(m, Ms);
    if (m->NativeTimed && Ms == 0) {
        return RDCUCL_E_TIMEOUT;
    }
    return MscSubmitXfer(m, p, Buf, Len, Ms, Got, Submitted);
}

/* Serialized work, lock not held. */
static RDCUCL_STATUS MscCtl(MSC_DEV *m, UCHAR Type, UCHAR Req, USHORT Value, USHORT Index, USHORT Len,
                            void *Data, ULONG Ms, ULONG *Got, BOOLEAN *Submitted)
{
    UCHAR setup[8];
    ULONG got = 0;
    RDCUCL_STATUS s;

    setup[0] = Type;
    setup[1] = Req;
    RdcuClUtPut16(setup + 2, Value);
    RdcuClUtPut16(setup + 4, Index);
    RdcuClUtPut16(setup + 6, Len);
#ifdef RDCU_IOS_PERF
    if (m->PerfRoute != NULL) {
        s = RdcuIoPerfControl(m->Dev, setup, Data, Len, Ms, &got, m->PerfRoute, Submitted);
    } else
#endif
    if (Submitted != NULL && m->ControlEx != NULL) {
        s = m->ControlEx(m->Dev, setup, Data, Len, Ms, &got, Submitted);
    } else {
        /* The legacy control call offers no submission evidence. */
        if (Submitted != NULL) {
            *Submitted = TRUE;
        }
        s = RdcuClDevControl(m->Dev, setup, Data, Len, Ms, &got);
    }
    if (Got != NULL) {
        *Got = got;
    }
    return MscSeen(m, s, FALSE);
}

/* The pipe operations, their kept answer read; a pipe not open is nothing */
static RDCUCL_STATUS MscCancel(MSC_DEV *m, RDCUCL_PIPE *p)
{
    return (p == NULL) ? RDCUCL_OK : MscSeen(m, RdcuClPipeCancel(p), FALSE);
}

static RDCUCL_STATUS MscClearHalt(MSC_DEV *m, RDCUCL_PIPE *p)
{
    return (p == NULL) ? RDCUCL_E_PARAM : MscSeen(m, RdcuClPipeReset(p), FALSE);
}

/* Serialized command work, no lock held. Peer reset and detach use
   the unscoped helpers so a timed IOP cannot suppress their cleanup. */
static RDCUCL_STATUS MscCommandCtl(MSC_DEV *m, UCHAR Type, UCHAR Req, USHORT Value, USHORT Index,
                                   USHORT Len, void *Data, ULONG Ms, ULONG *Got)
{
    Ms = MscStageLeft(m, Ms);
    if (m->NativeTimed && Ms == 0) {
        if (Got != NULL) {
            *Got = 0;
        }
        return RDCUCL_E_TIMEOUT;
    }
    return MscCtl(m, Type, Req, Value, Index, Len, Data, Ms, Got, NULL);
}

/* Serialized command work, no lock held. */
static RDCUCL_STATUS MscCommandCancel(MSC_DEV *m, RDCUCL_PIPE *p)
{
    if (p != NULL && MscStageLeft(m, 1UL) == 0) {
        return RDCUCL_E_TIMEOUT;
    }
    return MscCancel(m, p);
}

/* Serialized command work, no lock held. */
static RDCUCL_STATUS MscCommandClear(MSC_DEV *m, RDCUCL_PIPE *p)
{
    if (MscStageLeft(m, 1UL) == 0) {
        return RDCUCL_E_TIMEOUT;
    }
    return MscClearHalt(m, p);
}

/* ------------------------------------------------------------------ */
/* Data movement                                                        */
/* ------------------------------------------------------------------ */

/* Moves Len bytes through a bulk pipe from or to the command's own address;
   the layer below copies or maps (record 0016, section 4). In parts of the
   pipe's MaxLength, each a transfer waited for, a reset the command crossed
   read before each (record 0016, section 19): no part is given to a pipe
   the reset has closed. An IN part short ends the stage. */
static RDCUCL_STATUS MscMove(MSC_DEV *m, RDCUCL_PIPE *p, UCHAR *Data, ULONG Len, ULONG *Moved)
{
    RDCUCL_STATUS s = RDCUCL_OK;
    ULONG part;
    ULONG got;

    *Moved = 0;
    if (Len == 0) {
        return RDCUCL_OK;
    }
    if (Data == NULL) {
        return RDCUCL_E_PARAM;
    }
    while (*Moved < Len) {
        if (*Moved != 0 && MscResetting(m)) {
            return RDCUCL_E_CANCELLED;
        }
        part = Len - *Moved;
        if (part > MSC_PIPE_MAX) {
            part = MSC_PIPE_MAX;
        }
        got = 0;
#ifdef RDCU_IOS_PERF
        if (m->PerfRoute != NULL) {
            m->PerfData = 1;
        }
#endif
        s = MscXfer(m, p, Data + *Moved, part, m->StageMs, &got, NULL);
#ifdef RDCU_IOS_PERF
        if (m->PerfRoute != NULL) {
            m->PerfData = 0;
        }
#endif
        *Moved += got;
        if (s != RDCUCL_OK || got < part) {
            break;
        }
    }
    return s;
}

/* ------------------------------------------------------------------ */
/* Bulk-Only transport                                                  */
/* ------------------------------------------------------------------ */

/* Serialized work, lock not held. Failed steps cannot prove task
   end for a scoped request even if later pipe clears succeed. */
static void BotResetRecovery(MSC_DEV *m)
{
    RDCUCL_STATUS r;
    RDCUCL_STATUS in;
    RDCUCL_STATUS out = RDCUCL_E_GONE;
    BOOLEAN drained;

    if (MscOff(m)) {
        return;
    }
    RdcuClUtLog(RDCUCL_UT_DBG, "msc %04x:%04x interface %u: reset recovery\n", m->Vendor, m->Product, m->Iface);
    /* each operation's answer read before the next: the device gone or a
       transfer kept sends nothing more (record 0016, section 4) */
    MscNativeRecovery(m);
    drained = (BOOLEAN)(MscCommandCancel(m, m->In) == RDCUCL_OK);
    if (!MscOff(m) && MscCommandCancel(m, m->Out) != RDCUCL_OK) {
        drained = FALSE;
    }
    if (MscOff(m)) {
        return;
    }
    if (m->NativeTimed && !drained) {
        m->NativeDrainFailed = TRUE;
        return;
    }
    r = MscCommandCtl(m, MSC_RT_CLASS_OUT, 0xFF, 0, m->Iface, 0, NULL, 2000, NULL);
    if (r == RDCUCL_E_GONE || MscOff(m) || MscResetting(m)) {
        return;
    }
    in = MscCommandClear(m, m->In);
    if (!MscOff(m)) {
        out = MscCommandClear(m, m->Out);
    }
    if (m->NativeTimed) {
        m->NativeResetProved = (BOOLEAN)(drained && r == RDCUCL_OK &&
                               in == RDCUCL_OK && out == RDCUCL_OK &&
                               MscStageLeft(m, 1UL) != 0);
    }
}

/* A stage that did not end well: the device gone, a reset of the device
   begun (a peer's, beside the command: no recovery, rdcuclen.h), else
   reset recovery */
static int BotStageError(MSC_DEV *m, RDCUCL_STATUS r)
{
    if (r == RDCUCL_E_GONE || MscOff(m)) {
        return MSC_NODEV;
    }
    if (MscResetting(m)) {
        return MSC_ERROR;
    }
    BotResetRecovery(m);
    return MscOff(m) ? MSC_NODEV : MSC_ERROR;
}

static void BuildCbw(MSC_DEV *m, UCHAR Lun, const UCHAR *Cdb, UCHAR CdbLen, UCHAR Dir, ULONG Len)
{
    UCHAR *cbw = m->Cbw;

    m->Tag++;
    RdcuClUtSet(cbw, 0, 31);
    RdcuClUtPut32(cbw, CBW_SIGNATURE);
    RdcuClUtPut32(cbw + 4, m->Tag);
    RdcuClUtPut32(cbw + 8, Len);
    cbw[12] = (UCHAR)((Dir == SCSI_DIR_IN) ? 0x80 : 0x00);
    cbw[13] = Lun;
    cbw[14] = CdbLen;
    RdcuClUtCopy(cbw + 15, Cdb, CdbLen);
    RdcuClUtSet(m->Cbw + 32, 0, 13);
}

/* Reads the CSW after the data stage; retries once after a stall */
static RDCUCL_STATUS BotReadCsw(MSC_DEV *m, ULONG *Got)
{
    RDCUCL_STATUS r = RDCUCL_E_IO;
    int tries;

    for (tries = 0; tries < 2; tries++) {
        r = MscXfer(m, m->In, m->Cbw + 32, 13, m->StageMs, Got, NULL);
        if (r == RDCUCL_E_STALL) {
            if (MscResetting(m)) {
                break;
            }
            if (MscCommandClear(m, m->In) != RDCUCL_OK || MscOff(m)) {
                break;      /* a halt not cleared: recovery, not another read */
            }
            continue;
        }
        break;
    }
    return r;
}

static int BotCheckCsw(MSC_DEV *m, RDCUCL_STATUS r, ULONG Got, ULONG Len, ULONG Moved, ULONG *Done)
{
    UCHAR *csw = m->Cbw + 32;
    ULONG residue;

    if (Moved != 0) {
        m->CmdBits |= MSC_CB_MOVED;     /* before the residue can hide it */
    }
    if (r != RDCUCL_OK || Got < 13 || RdcuClUtGet32(csw) != CSW_SIGNATURE || RdcuClUtGet32(csw + 4) != m->Tag) {
        if (r == RDCUCL_E_GONE || MscOff(m)) {
            return MSC_NODEV;
        }
        RdcuClUtLog(RDCUCL_UT_DBG, "msc %04x:%04x interface %u: bad CSW (r=%d got=%u)\n", m->Vendor, m->Product,
                    m->Iface, (int)r, Got);
        return BotStageError(m, r);
    }
    residue = RdcuClUtGet32(csw + 8);
    if (csw[12] == 1 && residue < Len) {
        m->CmdBits |= MSC_CB_MOVED;     /* the device says part of it was processed */
    }
    if (m->NativeTimed && csw[12] > 1) {
        return BotStageError(m, RDCUCL_E_IO);
    }
    if (csw[12] == 2) {
        return BotStageError(m, RDCUCL_E_IO);
    }
    /* a full INQUIRY (36) or READ CAPACITY (8) with a residue: the device's residues are bogus,
       which many card readers and cheap sticks have (Linux finds them the same way); trusting
       them turned complete inquiries into "inquiry failed" and full reads into short ones */
    if (residue != 0 && !m->IgnoreResidue && csw[12] == 0 && Moved == Len &&
        ((m->Cbw[15] == SCSIOP_INQUIRY && Len == 36) || (m->Cbw[15] == SCSIOP_READ_CAPACITY && Len == 8))) {
        m->IgnoreResidue = 1;
        RdcuClUtLog(RDCUCL_UT_INFO, "msc %04x:%04x interface %u: bogus CSW data residue (%u for %u bytes): ignored from now on\n",
                    m->Vendor, m->Product, m->Iface, residue, Len);
    }
    /* A full residue can hide bytes already moved on the wire. */
    m->NativeTaskEnded = TRUE;
    m->NativeNoData = (BOOLEAN)(csw[12] == 1 && Moved == 0 &&
        residue == Len && (Len == 0 || !m->IgnoreResidue));
    if (m->IgnoreResidue) {
        residue = 0;
    }
    if (residue <= Len && Len - residue < Moved) {
        Moved = Len - residue;
    }
    *Done = Moved;
    return (csw[12] == 0) ? MSC_OK : MSC_FAILED;
}

/* Only acceptance of this command's CBW counts as sending it. */
static int BotCommand(MSC_DEV *m, UCHAR Lun, const UCHAR *Cdb, UCHAR CdbLen, UCHAR Dir, ULONG Len,
                      UCHAR *Data, ULONG *Done)
{
    ULONG got = 0;
    ULONG moved = 0;
    RDCUCL_STATUS r;

    *Done = 0;
    BuildCbw(m, Lun, Cdb, CdbLen, Dir, Len);
    r = MscXfer(m, m->Out, m->Cbw, 31, 5000, &got, &m->NativeSent);
    if (r != RDCUCL_OK || got != 31) {
        return BotStageError(m, r);
    }
    if (Len != 0 && Dir != SCSI_DIR_NONE) {
        RDCUCL_PIPE *p;
        if (MscResetting(m)) {
            return MSC_ERROR;
        }
        p = (Dir == SCSI_DIR_IN) ? m->In : m->Out;
        r = MscMove(m, p, Data, Len, &moved);
        if (r == RDCUCL_E_STALL && !MscResetting(m)) {
            if (MscCommandClear(m, p) != RDCUCL_OK) {
                return BotStageError(m, RDCUCL_E_IO);  /* a halt not cleared: recovery */
            }
        } else if (r != RDCUCL_OK) {
            return BotStageError(m, r);
        }
    }
    if (MscOff(m) || MscResetting(m)) {
        return MscOff(m) ? MSC_NODEV : MSC_ERROR;
    }
    r = BotReadCsw(m, &got);
    return BotCheckCsw(m, r, got, Len, moved, Done);
}

/* What sense data says of a failed SYNCHRONIZE CACHE: its sense key, and its
   additional sense code with the qualifier in the low byte. Fixed format
   (response code 70h; a response code that is not one of SPC-4's four is
   read as fixed) and descriptor format (72h), in which a UAS device may
   send its sense data (SPC-4, 4.5). Len bytes were received; a code or a
   qualifier past them, or past what the fixed format's additional sense
   length says, was not given and reads as FFh. FALSE for a deferred error
   (71h, 73h) or when no sense key was received. Decoded by RdcuScmdSense (design record 0025, section 7), the FFh
   written where its mark says a field was not given. */
static BOOLEAN SyncSense(const UCHAR *Sense, ULONG Len, UCHAR *Key, USHORT *Code)
{
    RDCU_SCMD_SENSE d;
    ULONG asc, ascq;

    (void)RdcuScmdSense(Sense, Len, &d);
    if ((d.Given & RDCU_SCMD_GIVEN_KEY) == 0) {
        return FALSE;       /* truncated: no key to read, so no verdict */
    }
    asc = (d.Given & RDCU_SCMD_GIVEN_ASC) ? (ULONG)d.Asc : 0xFFUL;
    ascq = (d.Given & RDCU_SCMD_GIVEN_ASCQ) ? (ULONG)d.Ascq : 0xFFUL;
    *Key = (UCHAR)d.Key;
    *Code = (USHORT)((asc << 8) | ascq);
    return (BOOLEAN)(d.Deferred == 0);
}

/* The sense key of the sense data a failed command left (Len bytes
   received), and in *Asc, where Asc is not NULL, its additional sense
   code: decoded by RdcuScmdSense in either format, fixed or descriptor
   (SPC-4, 4.5), the code bounded by the fixed format's additional sense
   length and 0 where the device did not give it, which no code compared
   here is (design record 0025, section 7). A deferred error is read as
   any other, as before. */
static UCHAR SenseKey(const UCHAR *Sense, ULONG Len, UCHAR *Asc)
{
    RDCU_SCMD_SENSE d;

    (void)RdcuScmdSense(Sense, Len, &d);
    if (Asc != NULL) {
        *Asc = (UCHAR)d.Asc;
    }
    return (UCHAR)d.Key;
}

/* The sense data of a device that does not know SYNCHRONIZE CACHE: ILLEGAL
   REQUEST with INVALID COMMAND OPERATION CODE (20h, 00h), or with INVALID
   FIELD IN CDB (24h, 00h) to a command block whose other bytes are all zero
   (CdbLen bytes of Cdb): in another block the device may refuse a field of a
   command it knows. No other ILLEGAL REQUEST says so: LOGICAL UNIT NOT
   SUPPORTED (25h), for one, says that the command reached no unit (record
   0004, section 13). */
static BOOLEAN SyncNotKnown(const UCHAR *Sense, ULONG Len, const UCHAR *Cdb, UCHAR CdbLen)
{
    UCHAR key;
    USHORT code;
    UCHAR i;

    if (!SyncSense(Sense, Len, &key, &code) || key != SENSE_ILLEGAL_REQUEST) {
        return FALSE;
    }
    if (code == 0x2400) {
        for (i = 1; i < CdbLen && i < 16; i++) {
            if (Cdb[i] != 0) {
                return FALSE;
            }
        }
        return TRUE;
    }
    return (BOOLEAN)(code == 0x2000);
}

/* ------------------------------------------------------------------ */
/* CBI transport                                                        */
/* ------------------------------------------------------------------ */

#define CBI_RESET_MS        5000    /* Command Block Reset's completion waited for, at most */

/* An endpoint whose halt could not be cleared has a state and a toggle the
   host does not know: nothing more is sent until recovery has cleared it */
static void CbiClear(MSC_DEV *m, RDCUCL_PIPE *p)
{
    if (MscCommandClear(m, p) != RDCUCL_OK) {
        m->Recover = 1;
    }
}

/* The end of a Command Block Reset the device has accepted: accepting it is
   not completing it (CBI 1.1, section 2.3.2.1), and the endpoints are cleared
   once it has completed (section 2.2). With the completion interrupt, the
   reset's own status (section 2.3.2.2); where the interrupt endpoint does not
   answer, and with no completion interrupt, for which the specification has
   no sign of a command that passed, the whole time. CBI_RESET_MS at most,
   no sleep past it. RDCUCL_E_GONE where the status transfer finds the device
   gone or a sleep is cancelled by the detach, so that its endpoints are not
   cleared; RDCUCL_OK otherwise. */
static RDCUCL_STATUS CbiResetWait(MSC_DEV *m)
{
    ULONG start = RdcuClClockMs();
    ULONG got = 0;
    ULONG spent;
    ULONG pause;
    RDCUCL_STATUS r;

    if (m->Proto == MSC_PROTO_CBI_INT && m->Intr != NULL) {
        r = MscXfer(m, m->Intr, m->Cbw + 48, 2, CBI_RESET_MS, &got, NULL);
        if (r == RDCUCL_OK || r == RDCUCL_E_GONE) {
            if (m->NativeTimed && r == RDCUCL_OK &&
                (got != 2 || m->Cbw[48] != 0 || m->Cbw[49] != 0)) {
                return RDCUCL_E_IO;
            }
            return r;
        }
        if (m->NativeTimed) {
            return r;
        }
    }
    while (!MscOff(m)) {
        spent = RdcuClClockMs() - start;    /* read once a turn: the clock moves between reads */
        if (spent >= CBI_RESET_MS) {
            break;
        }
        pause = MscStageLeft(m, CBI_RESET_MS - spent < 100 ? CBI_RESET_MS - spent : 100);
        if (pause == 0) {
            return RDCUCL_E_TIMEOUT;
        }
        if (RdcuClSleep(m->Host, pause) == RDCUCL_WAIT_CANCELLED) {
            MscSeen(m, RDCUCL_E_CANCELLED, TRUE);
            return RDCUCL_E_GONE;
        }
    }
    return MscOff(m) ? RDCUCL_E_GONE : RDCUCL_OK;
}

/* Command Block Reset, its completion, and the endpoints cleared (CBI 1.1,
   section 2.2), after a phase error, a transfer error or a timeout (record
   0004, section 12). The bulk endpoints' stall conditions and data toggles
   are undefined after it, so both are cleared whether or not the device took
   the reset; the interrupt endpoint too, where there is one, so that a toggle
   the reset restarted does not lose the next status. Where one cannot be
   cleared m->Recover stays set, and the next command begins here.
   RDCUCL_E_GONE where the device is gone, RDCUCL_OK otherwise. */
static RDCUCL_STATUS CbiResetRecovery(MSC_DEV *m)
{
    UCHAR cmd[12];
    RDCUCL_STATUS r;
    BOOLEAN drained;

    if (MscOff(m)) {
        return RDCUCL_E_GONE;
    }
    RdcuClUtLog(RDCUCL_UT_DBG, "msc %04x:%04x interface %u: command block reset\n", m->Vendor, m->Product, m->Iface);
    MscNativeRecovery(m);
    drained = (BOOLEAN)(MscCommandCancel(m, m->In) == RDCUCL_OK);
    if (MscCommandCancel(m, m->Out) != RDCUCL_OK) {
        drained = FALSE;
    }
    if (MscCommandCancel(m, m->Intr) != RDCUCL_OK) {
        drained = FALSE;
    }
    if (m->NativeTimed && !drained) {
        m->NativeDrainFailed = TRUE;
        m->Recover = 1;
        return MscOff(m) ? RDCUCL_E_GONE : RDCUCL_E_TIMEOUT;
    }
    m->Recover = 0;
    RdcuClUtSet(cmd, 0xFF, sizeof(cmd));
    cmd[0] = SCSIOP_SEND_DIAGNOSTIC;
    cmd[1] = 0x04;
    r = MscCommandCtl(m, MSC_RT_CLASS_OUT, 0, 0, m->Iface, 12, cmd, 5000, NULL);
    if (r == RDCUCL_OK) {
        r = CbiResetWait(m);
    }
    if (r == RDCUCL_E_GONE || MscOff(m)) {
        return RDCUCL_E_GONE;
    }
    if (MscResetting(m)) {
        return RDCUCL_E_CANCELLED;      /* a reset crossed: its own restore made the pipes */
    }
    /* each clear's answer read before the next (record 0016, section 4) */
    CbiClear(m, m->In);
    if (!MscOff(m)) {
        CbiClear(m, m->Out);
    }
    if (m->Intr != NULL && !MscOff(m)) {
        CbiClear(m, m->Intr);
    }
    if (m->NativeTimed) {
        if (r != RDCUCL_OK) {
            m->Recover = 1;
            return r;
        }
        m->NativeResetProved = (BOOLEAN)(drained &&
             m->Recover == 0 && m->Proto == MSC_PROTO_CBI_INT && m->Intr != NULL &&
             MscStageLeft(m, 1UL) != 0);
    }
    return MscOff(m) ? RDCUCL_E_GONE : RDCUCL_OK;
}

/* The result of a transfer that ended neither well nor with a stall; a
   reset of the device begun beside the command ends it with no recovery */
static int CbiError(MSC_DEV *m, RDCUCL_STATUS r)
{
    if (r == RDCUCL_E_GONE || MscOff(m)) {
        return MSC_NODEV;
    }
    if (MscResetting(m)) {
        return MSC_ERROR;
    }
    if (CbiResetRecovery(m) == RDCUCL_E_GONE || MscOff(m)) {
        return MSC_NODEV;
    }
    return MSC_ERROR;
}

/* The status of a command on a device with no completion interrupt, from its
   sense data: the host is to issue REQUEST SENSE after every command (UFI
   1.0, section 4.11), since a device may stall the bulk endpoint after the
   last data (CBI 1.1, section 2.4.3.1.3), where no transfer of the command
   sees it. A stall the last command left on the bulk IN endpoint is cleared
   and the sense asked once more. The device takes a unit attention and a
   persistent failure back with the sense read, so it is kept in m->Sense for
   MscRequestSense. Read into m->Cbw: m->Buf may hold the command's data. */
static int CbiSenseStatus(MSC_DEV *m, UCHAR Op)
{
    UCHAR cmd[12];
    UCHAR key;
    USHORT code;
    ULONG got = 0;
    RDCUCL_STATUS r = RDCUCL_E_IO;
    int tries;

    for (tries = 0; tries < 2 && !m->Recover; tries++) {
        RdcuClUtSet(cmd, 0, sizeof(cmd));       /* the block sent as 12 bytes (UFI 1.0, 4.11) */
        (void)RdcuScmdRequestSense(cmd, 18, 0);
        r = MscCommandCtl(m, MSC_RT_CLASS_OUT, 0, 0, m->Iface, 12, cmd, 5000, NULL);
        if (MscResetting(m)) {
            return MSC_ERROR;
        }
        if (r == RDCUCL_OK) {
            r = MscXfer(m, m->In, m->Cbw, 18, m->StageMs, &got, NULL);
        }
        if (r != RDCUCL_E_STALL || MscResetting(m)) {
            break;
        }
        CbiClear(m, m->In);
    }
    if (r != RDCUCL_OK) {
        return CbiError(m, r);
    }
    if (got < 8) {
        return MSC_ERROR;
    }
    if (Op == SCSIOP_SYNC_CACHE) {
        /* a flush that did not happen must not read as one that did: either
           format, and a deferred error a failure (section 13) */
        if (SyncSense(m->Cbw, got, &key, &code) && key <= 0x01) {
            return MSC_OK;
        }
    } else if (SenseKey(m->Cbw, got, NULL) <= 0x01) {
        return MSC_OK;              /* NO SENSE, RECOVERED ERROR: the command completed */
    }
    RdcuClUtSet(m->Sense, 0, sizeof(m->Sense));
    RdcuClUtCopy(m->Sense, m->Cbw, got > 18 ? 18 : got);
    m->SenseLen = (UCHAR)(got > 18 ? 18 : got);
    m->SenseValid = 1;
    m->SenseLun = 0;
    m->NativeTaskEnded = TRUE;
    return MSC_FAILED;
}

static int CbiCommand(MSC_DEV *m, const UCHAR *Cdb, UCHAR CdbLen, UCHAR Dir, ULONG Len,
                      UCHAR *Data, ULONG *Done)
{
    UCHAR cmd[12];
    UCHAR keeps;
    RDCUCL_PIPE *p = NULL;
    ULONG moved = 0;
    ULONG got = 0;
    ULONG ms;
    RDCUCL_STATUS r;
    int st;

    *Done = 0;
    m->SenseValid = 0;
    if (m->Recover) {
        if (CbiResetRecovery(m) == RDCUCL_E_GONE || MscOff(m)) {
            return MSC_NODEV;
        }
        if (m->Recover || MscResetting(m)) {
            return MSC_ERROR;
        }
    }
    RdcuClUtSet(cmd, 0, sizeof(cmd));
    RdcuClUtCopy(cmd, Cdb, CdbLen > 12 ? 12 : CdbLen);
    /* REQUEST SENSE and INQUIRY leave the last command's failure as it is and
       are taken while it stands (UFI 1.0, sections 3.5 and 4.11) */
    keeps = (UCHAR)(cmd[0] == SCSIOP_REQUEST_SENSE || cmd[0] == SCSIOP_INQUIRY);
    ms = MscStageLeft(m, 5000);
    if (ms == 0) {
        return CbiError(m, RDCUCL_E_TIMEOUT);
    }
    r = MscCtl(m, MSC_RT_CLASS_OUT, 0, 0, m->Iface, 12, cmd, ms, NULL, &m->NativeSent);
    if (r == RDCUCL_E_STALL) {
        m->NativeTaskEnded = TRUE;
        m->NativeNoData = TRUE;
        return MSC_FAILED;
    }
    if (r != RDCUCL_OK) {
        return CbiError(m, r);
    }
    /* a reset crossed: no stage more (MscResetting) */
    if (MscResetting(m)) {
        return MSC_ERROR;
    }
    if (Len != 0 && Dir != SCSI_DIR_NONE) {
        p = (Dir == SCSI_DIR_IN) ? m->In : m->Out;
        r = MscMove(m, p, Data, Len, &moved);
        if (r == RDCUCL_E_STALL) {
            if (MscResetting(m)) {
                return MSC_ERROR;
            }
            CbiClear(m, p);
            *Done = moved;
            return MSC_FAILED;
        }
        if (r != RDCUCL_OK) {
            return CbiError(m, r);
        }
    }
    *Done = moved;
    if (MscResetting(m)) {
        return MSC_ERROR;
    }
    if (m->Proto == MSC_PROTO_CBI_INT && m->Intr != NULL) {
        UCHAR *st = m->Cbw + 48;
        BOOLEAN ok;
        r = MscXfer(m, m->Intr, st, 2, m->StageMs, &got, NULL);
        if (r == RDCUCL_E_STALL) {
            if (MscResetting(m)) {
                return MSC_ERROR;
            }
            CbiClear(m, m->Intr);       /* a stalled pipe is a failure (CBI 1.1, section 2.3.2) */
            if (MscOff(m)) {
                return MSC_NODEV;
            }
            ok = FALSE;
        } else if (r != RDCUCL_OK || got < 2) {
            return CbiError(m, r);
        } else if (m->SubClass == 0x04) {
            m->NativeTaskEnded = TRUE;
            /* bASC and bASCQ: the last command's still, where this one keeps them */
            ok = (BOOLEAN)(keeps || (st[0] == 0 && st[1] == 0));
        } else if ((st[1] & 3) == 2) {
            return CbiError(m, RDCUCL_E_IO);    /* phase error (CBI 1.1, section 3.4.3.1.1) */
        } else {
            m->NativeTaskEnded = (BOOLEAN)((st[1] & 3) <= 1);
            ok = (BOOLEAN)((st[1] & 3) == 0);
        }
        if (!ok && p != NULL && !MscResetting(m)) {
            CbiClear(m, p);             /* it may have stalled after the last data (section 2.4.3.1.3) */
            if (MscOff(m)) {
                return MSC_NODEV;
            }
        }
        return ok ? MSC_OK : MSC_FAILED;
    }
    if (keeps) {
        return MSC_OK;
    }
    st = CbiSenseStatus(m, cmd[0]);
    if (st == MSC_FAILED && p != NULL && !MscResetting(m)) {
        CbiClear(m, p);                 /* as above */
        if (MscOff(m)) {
            return MSC_NODEV;
        }
    }
    return st;
}

/* ------------------------------------------------------------------ */
/* Transport selection                                                  */
/* ------------------------------------------------------------------ */

/* ------------------------------------------------------------------ */
/* Virtual targets (usbblk.h)                                           */
/* ------------------------------------------------------------------ */

/* WINUSB 1.4's BlkSense, a target's sense data (rdcumsun.h) */
void RdcuMsTargetSense(UCHAR *Sense, UCHAR Key, UCHAR Asc, UCHAR Ascq)
{
    RdcuClUtSet(Sense, 0, 18);
    Sense[0] = 0x70;
    Sense[2] = Key;
    Sense[7] = 10;
    Sense[12] = Asc;
    Sense[13] = Ascq;
}

/* A target unit's transport (design record 0022, section 14): the module's
   function answers the command, and its check condition's sense data is
   kept for the REQUEST SENSE the core sends after it (MscRequestSense), as
   a device keeps it */
static int VirtCommand(MSC_DEV *m, const UCHAR *Cdb, UCHAR CdbLen, UCHAR Dir, ULONG Len, UCHAR *Data,
                       ULONG *Done)
{
    int r;

    *Done = 0;
    if (Cdb[0] == 0x03) {                                   /* REQUEST SENSE: the stored sense */
        ULONG n = Len < 18 ? Len : 18;
        if (!m->VSenseValid) {
            RdcuMsTargetSense(m->VSense, 0, 0, 0);
        }
        if (Data != NULL && n != 0) {
            RdcuClUtCopy(Data, m->VSense, n);
        }
        m->VSenseValid = 0;
        *Done = n;
        return MSC_OK;
    }
    if (Len != 0 && Data == NULL) {
        return MSC_ERROR;
    }
    r = m->VOps->Command(m->VCtx, Cdb, CdbLen, Dir, Len, Data, Done, m->VSense);
    switch (r) {
    case RDCUMS_TG_OK:
        return MSC_OK;
    case RDCUMS_TG_FAILED:
        m->VSenseValid = 1;
        return MSC_FAILED;
    case RDCUMS_TG_NODEV:
        MscSeen(m, RDCUCL_E_GONE, FALSE);   /* gone for good, as a USB transport's device */
        return MSC_NODEV;
    default:
        return MSC_ERROR;
    }
}

/* An engine the host gives (design record 0047, sections 2 and 3): the
   command given to the host's transport, which answers it before it
   returns, and the answer read. The status without its flags; GOOD with
   fewer bytes moved a short transfer, as a Bulk-Only residue is; CHECK
   CONDITION a failure, the sense given kept for the unit's next
   MscRequestSense as CBI keeps it, so that the device is not asked again;
   the device gone, or a transfer kept, marking the instance as the lower
   edge's answers mark it; any other an error. */
static void XpBuild(MSC_DEV *m, UCHAR Lun, const UCHAR *Cdb, UCHAR CdbLen,
                    UCHAR Dir, ULONG Len, UCHAR *Data, RDCUMS_XCMD *x)
{
    LONG left;

    m->SenseValid = 0;
    RdcuClUtSet(x, 0, sizeof(*x));
    x->Unit = Lun;
    x->CdbLength = (UCHAR)(CdbLen > 16 ? 16 : CdbLen);
    RdcuClUtCopy(x->Cdb, Cdb, x->CdbLength);
    x->Direction = (UCHAR)(Len != 0 ? Dir : SCSI_DIR_NONE);
    x->Data = (Len != 0) ? Data : NULL;
    x->DataLength = Len;
    x->TimeoutMs = m->StageMs;
    x->ProbeGeneration = m->ProbeGeneration;
    x->ProbeUntil = m->ProbeUntil;
    if (m->Timing != NULL) {
        x->Timed = TRUE;
        x->Timing = *m->Timing;
        x->Timing.ActiveMs = m->StageMs;
        left = RDCUST_LEFT(RdcuClClockMs(), x->Timing.DeadlineMs - RDCUST_RESERVE(&x->Timing));
        if (left >= 0 && (ULONG)left < x->TimeoutMs) {
            x->TimeoutMs = (ULONG)left;
        }
    }
}

/* Work or deferred completion, no lock held. Serialized by the unit's
   CommandOwner for async commands or by the worker for sync commands.
   A refusal needs handback, no-start proof and no evidence of movement.
   A CHECK CONDITION can prove refusal only if the engine answered locally. */
static BOOLEAN XpNeverSent(const RDCUMS_XCMD *x, BOOLEAN Moved)
{
    UCHAR st = (UCHAR)(x->Status & 0x3F);

    return (BOOLEAN)(!Moved &&
        (x->Proof.Flags & (RDCUST_NEVER_STARTED | RDCUST_HANDBACK)) ==
            (RDCUST_NEVER_STARTED | RDCUST_HANDBACK) &&
        (st == RDCUMS_S_RESOURCE || st == RDCUMS_S_INVALID_REQUEST || st == RDCUMS_S_TIMEOUT ||
         st == RDCUMS_S_ABORTED || st == RDCUMS_S_REQUEST_FLUSHED || st == RDCUMS_S_BUSY ||
         (st == RDCUMS_S_ERROR && (x->ScsiStatus == 0 || x->ScsiStatus == 0x08 ||
          (x->ScsiStatus == SCSIST_CHECK_CONDITION && (x->Proof.Flags & RDCUST_ENGINE_LOCAL) != 0)))));
}

static int XpResult(MSC_DEV *m, UCHAR Lun, ULONG Len, ULONG *Done, const RDCUMS_XCMD *x)
{
    ULONG n;
    BOOLEAN moved = (BOOLEAN)(x->Transferred != 0 ||
        (x->Proof.Flags & (RDCUST_PROGRESS | RDCUST_UNCERTAIN)) != 0);

    *Done = 0;
    if (moved) {
        m->CmdBits |= MSC_CB_MOVED;
    }
    if (XpNeverSent(x, moved)) {
        m->CmdBits &= (UCHAR)~MSC_CB_DISPATCHED;
    }
    if (x->Timed) {
        if (m->ScopedSends++ == 0) {
            m->Proof = x->Proof;
            m->ScopedScsi = x->ScsiStatus;
        } else {
            /* A later subcommand cannot prove the whole request was refused
               before starting. Handback requires every command to return. */
            m->Proof.Flags = (m->Proof.Flags & x->Proof.Flags & RDCUST_HANDBACK) |
                ((m->Proof.Flags | x->Proof.Flags) & (RDCUST_UNCERTAIN | RDCUST_PROGRESS));
        }
        if ((x->Status & 0x3F) == RDCUMS_S_TIMEOUT) {
            m->ScopedStatus = RDCUMS_S_TIMEOUT;
            return MSC_TIMEOUT;
        }
        if ((x->Status & 0x3F) == RDCUMS_S_ISOLATED) {
            m->ScopedStatus = RDCUMS_S_ISOLATED;
            return MSC_ISOLATED;
        }
    }
    switch (x->Status & 0x3F) {
    case RDCUMS_S_SUCCESS:
    case RDCUMS_XS_OVERRUN:
        *Done = (x->Transferred < Len) ? x->Transferred : Len;
        return MSC_OK;
    case RDCUMS_S_ERROR:
        if (x->ScsiStatus != SCSIST_CHECK_CONDITION) {
            return MSC_ERROR;
        }
        /* A failed write can still leave data for the cache to flush, so the
           transport's count is kept here as evidence of movement. The callers
           answer the request with no bytes, and UnitRestoreDirty reads it. */
        *Done = (x->Transferred < Len) ? x->Transferred : Len;
        n = (x->SenseLength < 18) ? x->SenseLength : 18;
        if (n != 0) {
            RdcuClUtSet(m->Sense, 0, sizeof(m->Sense));
            RdcuClUtCopy(m->Sense, x->Sense, n);
            m->SenseLen = (UCHAR)n;
            m->SenseLun = Lun;
            m->SenseValid = 1;
        }
        return MSC_FAILED;
    case RDCUMS_S_NO_DEVICE:
        (void)MscSeen(m, RDCUCL_E_GONE, FALSE);
        return MSC_NODEV;
    case RDCUMS_S_KEPT:
        (void)MscSeen(m, RDCUCL_E_KEPT, FALSE);
        return MSC_KEPT;
    default:
        return MSC_ERROR;
    }
}

#ifdef RDCU_IOS_PERF
/* Host tests count the counting work done with the switch off and on. */
#ifdef RDCUMS_PERF_PROBE
extern ULONG RdcuMsPerfProbe;
#define MS_PERF_PROBE() (RdcuMsPerfProbe++)
#else
#define MS_PERF_PROBE() ((void)0)
#endif

/* Only for a request the snapshots track (TraceDisk set, which happens
   only with the switch on). */
static void UnitPerfMerge(RDCUMS_REQ *r, const RDCUMS_XCMD *x)
{
    ULONG i;

    MS_PERF_PROBE();
    r->TraceUrbs += x->TraceUrbs;
    r->TraceSplit.Mask |= x->TraceSplit.Mask;
    for (i = 0; i < 4; i++) {
        r->TraceSplit.Ticks[i] += x->TraceSplit.Ticks[i];
    }
}
#endif

static int XpCommand(MSC_DEV *m, UCHAR Lun, const UCHAR *Cdb, UCHAR CdbLen, UCHAR Dir, ULONG Len,
                     UCHAR *Data, ULONG *Done)
{
    RDCUMS_XCMD x;

    XpBuild(m, Lun, Cdb, CdbLen, Dir, Len, Data, &x);
#ifdef RDCU_IOS_PERF
    x.TracePiece = m->PerfUas != NULL;
    x.TraceDisk = x.TracePiece;
#endif
    m->Xport.Command(m->Xport.Context, &x);
#ifdef RDCU_IOS_PERF
    if (m->PerfUas != NULL) {
        m->PerfUas->TraceEngineDone = x.TraceEngineDone;
        UnitPerfMerge(m->PerfUas, &x);
    }
#endif
    return XpResult(m, Lun, Len, Done, &x);
}

#if defined(RDCUMS_READ_ONLY_PROBE)
#include "rdcumsro.h"

static void ProbeRefused(void)
{
    RdcuClUtLog(RDCUCL_UT_INFO, "msc: BOT read-only probe refused a command\n");
}
#endif

/* Serialized unit work, instance lock held. */
static ULONG MscNativeProof(MSC_DEV *m, int st, UCHAR Dir, ULONG Done)
{
    ULONG proof = 0;
    BOOLEAN same = (BOOLEAN)(m->CmdGen == m->ResetGen && !m->Resetting);
    BOOLEAN ended = (BOOLEAN)(same && !m->NativeDrainFailed &&
        (st == MSC_OK || (m->NativeTaskEnded && !m->Recover) || m->NativeResetProved));

    if (ended) {
        proof |= RDCUST_TASK_ENDED;
    }
    if (Done != 0) {
        proof |= RDCUST_PROGRESS;
    }
    if (m->NativeDrainFailed || (st == MSC_FAILED && (!ended ||
        (!m->NativeNoData && (m->Proto == MSC_PROTO_BOT || Dir == SCSI_DIR_OUT)))) ||
        (st == MSC_ERROR && Dir == SCSI_DIR_OUT && !m->NativeNoData)) {
        proof |= RDCUST_UNCERTAIN;
    }
    return proof;
}

/* Serialized unit work, lock not held. */
static int MscCommandD(MSC_DEV *m, UCHAR Lun, const UCHAR *Cdb, UCHAR CdbLen, UCHAR Dir, ULONG Len,
                       UCHAR *Data, ULONG *Done)
{
    UCHAR cdb[16];
    RDCUCL_TOKEN tok;
    int st;
    ULONG now;
    ULONG cap = 0;
    ULONG proof = 0;
    LONG left;
    BOOLEAN native = (BOOLEAN)(m->Proto != MSC_PROTO_UAS && m->Proto != MSC_PROTO_VIRT);

    *Done = 0;
    m->CmdBits = 0;
#if defined(RDCUMS_READ_ONLY_PROBE)
    if (!RdcuMsProbeReadOnly(Cdb, CdbLen, Dir, Len)) {
        ProbeRefused();
        return MSC_ERROR;
    }
#endif
    if (MscOff(m)) {
        return MSC_NODEV;
    }
    if (Dir == SCSI_DIR_NONE) {
        Len = 0;
    }
    RdcuClUtSet(cdb, 0, sizeof(cdb));
    RdcuClUtCopy(cdb, Cdb, CdbLen > 16 ? 16 : CdbLen);
    if (m->CdbPad12 && CdbLen < 12) {
        CdbLen = 12;
    }
    /* the command counted while in hand, the resets begun noted, under the
       lock: a reset's begin waits for it, and it reads a reset it crosses */
    /* Anchor timed native stages at command ownership. A worker can
       be descheduled before it acquires this lock. */
    tok = RdcuClLock(m->Host);
    now = m->Timing != NULL ? RdcuClClockMs() : 0;
    if (m->Resetting || m->QualifyGeneration != m->ProbeGeneration) {
        if (!m->Resetting && m->Timing != NULL && m->ScopedSends == 0) {
            m->ScopedScsi = 0x08;   /* BUSY while private qualification owns admission */
            m->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
        }
        RdcuClUnlock(m->Host, tok);
        return MSC_ERROR;
    }
    if (m->Timing != NULL) {
        left = RDCUST_LEFT(now, m->Timing->DeadlineMs - RDCUST_RESERVE(m->Timing));
        if (left < (LONG)RDCUST_MIN_ACTIVE_MS || m->StageMs < RDCUST_MIN_ACTIVE_MS) {
            if (m->ScopedSends == 0) {
                m->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
            }
            m->ScopedStatus = RDCUMS_S_TIMEOUT;
            RdcuClUnlock(m->Host, tok);
            return MSC_TIMEOUT;
        }
        if (m->Proto != MSC_PROTO_UAS && m->Timing->TryDispatch != NULL &&
            !m->Timing->TryDispatch(m->Timing->Context)) {
            if (m->ScopedSends == 0) {
                m->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
            }
            m->ScopedStatus = RDCUMS_S_TIMEOUT;
            RdcuClUnlock(m->Host, tok);
            return MSC_TIMEOUT;
        }
        cap = (ULONG)left < m->StageMs ? (ULONG)left : m->StageMs;
    }
    if (native) {
        m->NativeSent = FALSE;
        m->NativeResetProved = FALSE;
        m->NativeDrainFailed = FALSE;
        m->NativeTaskEnded = FALSE;
        m->NativeNoData = FALSE;
        if (m->Timing != NULL || m->ProbeGeneration != 0) {
            m->NativeTimed = TRUE;
            m->NativeRecovering = FALSE;
            m->NativeUntil = m->ProbeGeneration != 0 ? m->ProbeUntil : now + cap;
        }
    }
    if (m->InCmd++ == 0) {
        m->CmdGen = m->ResetGen;
    }
    RdcuClUnlock(m->Host, tok);
    m->CmdBits |= MSC_CB_DISPATCHED;
    switch (m->Proto) {
    case MSC_PROTO_VIRT:
        st = VirtCommand(m, cdb, CdbLen, Dir, Len, Data, Done);
        break;
    case MSC_PROTO_BOT:
        st = BotCommand(m, Lun, cdb, CdbLen, Dir, Len, Data, Done);
        break;
    case MSC_PROTO_UAS:
        st = XpCommand(m, Lun, cdb, CdbLen, Dir, Len, Data, Done);
        break;
    default:
        st = CbiCommand(m, cdb, CdbLen, Dir, Len, Data, Done);
        break;
    }
    tok = RdcuClLock(m->Host);
    if (native) {
        proof = MscNativeProof(m, st, Dir, *Done);
        if ((proof & (RDCUST_PROGRESS | RDCUST_UNCERTAIN)) != 0) {
            m->CmdBits |= MSC_CB_MOVED;
        }
        if (!m->NativeSent) {
            m->CmdBits &= (UCHAR)~MSC_CB_DISPATCHED;
        }
    }
    if (m->NativeTimed) {
        proof |= RDCUST_DISPATCHED;
        if (!MscOff(m) && !m->NativeDrainFailed) {
            proof |= RDCUST_HANDBACK;
        }
        if (m->NativeDrainFailed) {
            m->ScopedStatus = RDCUMS_S_ISOLATED;
            st = MSC_ISOLATED;
        }
        if (m->Timing != NULL && m->ScopedSends++ == 0) {
            m->Proof.Flags = m->NativeSent ? proof : (RDCUST_NEVER_STARTED | (proof & RDCUST_HANDBACK));
            m->Proof.DispatchMs = now;
            m->Proof.ActiveMs = cap;
            m->Proof.Generation = m->CmdGen;
        } else if (m->Timing != NULL) {
            m->Proof.Flags = (m->Proof.Flags & proof & RDCUST_HANDBACK) |
                ((m->Proof.Flags | proof) & (RDCUST_UNCERTAIN | RDCUST_PROGRESS));
        }
        m->NativeTimed = FALSE;
    }
    m->InCmd--;
    RdcuClUnlock(m->Host, tok);
    /* a transfer kept: the request in hand is answered so, every later one
       finds the instance dead (record 0016, section 4) */
    return m->Kept ? MSC_KEPT : st;
}

/* Command whose data lives in the core's own buffer */
static int MscCommand(MSC_DEV *m, UCHAR Lun, const UCHAR *Cdb, UCHAR CdbLen, UCHAR Dir, ULONG Len, ULONG *Done)
{
    if (Len > MSC_BUF_SIZE) {
        return MSC_ERROR;
    }
    return MscCommandD(m, Lun, Cdb, CdbLen, Dir, Len, m->Buf, Done);
}

/* Serialized unit work, no lock held. Current sense with the full
   additional code can establish pre-execution rejection (record 0079,
   section 9.3). Deferred or truncated sense cannot establish it. */
static BOOLEAN MscCurrentSense(const UCHAR *sense, ULONG length, RDCU_SCMD_SENSE *out)
{
    unsigned int format = RdcuScmdSense(sense, length, out);

    return (BOOLEAN)(length >= 8 && (format == RDCU_SCMD_SENSE_FIXED ||
                      format == RDCU_SCMD_SENSE_DESCRIPTOR) && !out->Deferred &&
                     (out->Given & (RDCU_SCMD_GIVEN_ASC | RDCU_SCMD_GIVEN_ASCQ)) ==
                                   (RDCU_SCMD_GIVEN_ASC | RDCU_SCMD_GIVEN_ASCQ));
}

/* Serialized unit work, no lock held. The auto-sense transfer can
   affect handback, but cannot replace the failed command's evidence. */
static int MscRequestSense(MSC_DEV *m, UCHAR Lun, UCHAR *Sense)
{
    UCHAR cdb[6];
    ULONG got = 0;
    int r;
    RDCUST_PROOF proof = m->Proof;
    UCHAR status = m->ScopedStatus;
    BOOLEAN nativeCheck = (BOOLEAN)(m->Timing != NULL && m->Proto != MSC_PROTO_UAS &&
        m->Proto != MSC_PROTO_VIRT && m->ScopedSends == 1);

    if (MscOff(m)) {
        return MSC_NODEV;
    }
    if (m->SenseValid && m->SenseLun == Lun) {  /* CBI with no interrupt (record 0004, section 12) */
        RdcuClUtCopy(Sense, m->Sense, 18);
        m->SenseValid = 0;
        r = MSC_OK;
    } else {
        (void)RdcuScmdRequestSense(cdb, 18, 0);
        r = MscCommand(m, Lun, cdb, 6, SCSI_DIR_IN, 18, &got);
        if (r == MSC_OK && got >= 8) {
            RdcuClUtSet(Sense, 0, 18);
            RdcuClUtCopy(Sense, m->Buf, got > 18 ? 18 : got);
            m->SenseLen = (UCHAR)(got > 18 ? 18 : got);
        } else if (r == MSC_OK) {
            r = MSC_ERROR;
        }
    }
    if (m->Timing != NULL) {
        /* Sense bytes do not establish progress of the failed command. */
        m->Proof.Flags = (m->Proof.Flags & ~RDCUST_PROGRESS) |
                         (proof.Flags & RDCUST_PROGRESS);
    }
    if (nativeCheck) {
        RDCU_SCMD_SENSE d;
        BOOLEAN early = (BOOLEAN)(r == MSC_OK &&
            MscCurrentSense(Sense, m->SenseLen, &d) &&
            ((d.Key == SENSE_UNIT_ATTENTION && d.Asc != 0x28) ||
             (d.Key == SENSE_NOT_READY && d.Asc == 4 && d.Ascq == 1)));
        RDCUCL_TOKEN tok = RdcuClLock(m->Host);

        proof.Flags &= m->Proof.Flags | ~RDCUST_HANDBACK;
        proof.Flags |= m->Proof.Flags & RDCUST_UNCERTAIN;
        if (m->Resetting || m->ResetGen != proof.Generation || m->Recover) {
            proof.Flags |= RDCUST_UNCERTAIN;
        }
        if (early && (proof.Flags & (RDCUST_TASK_ENDED | RDCUST_HANDBACK |
                                     RDCUST_PROGRESS | RDCUST_UNCERTAIN)) ==
                                    (RDCUST_TASK_ENDED | RDCUST_HANDBACK)) {
            proof.Flags |= RDCUST_NEVER_STARTED;
        }
        m->Proof = proof;
        if (m->ScopedStatus != RDCUMS_S_ISOLATED) {
            m->ScopedStatus = status;
        }
        RdcuClUnlock(m->Host, tok);
    }
    return r;
}

/* ------------------------------------------------------------------ */
/* Units                                                                */
/* ------------------------------------------------------------------ */

static void UnitSense(UCHAR *Sense, UCHAR Key, UCHAR Asc, UCHAR Ascq)
{
    RdcuClUtSet(Sense, 0, 18);
    Sense[0] = 0x70;
    Sense[2] = Key;
    Sense[7] = 10;
    Sense[12] = Asc;
    Sense[13] = Ascq;
}

static void UnitCheck(RDCUMS_REQ *r, RDCUMS_UNIT *s, UCHAR Key, UCHAR Asc, UCHAR Ascq)
{
    UnitSense(r->Sense, Key, Asc, Ascq);
    r->SenseLength = 18;
    r->ScsiStatus = SCSIST_CHECK_CONDITION;
    r->Status = RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID;
    r->Transferred = 0;
    if (s != NULL) {
        RdcuClUtCopy(s->Sense, r->Sense, 18);
        s->SenseValid = 1;
    }
}

/* A sign that the unit's medium may not be the one its system was told of
   (design record 0022, sections 2 and 13): its generation moved, and its
   medium read again by its media work. Before the unit stands the attach
   reads the medium itself, and its system has been told of none. */
static void UnitChanged(RDCUMS_UNIT *s)
{
    if (!s->Standing) {
        return;
    }
    s->MediaGen++;
    s->Rescan = 1;
}

/* The unit made ready for removal: its system has let its volume go, and a
   change not yet told is told by that, as the pending attention was
   dropped before (record 0022, section 13) */
static void UnitLetGo(RDCUMS_UNIT *s)
{
    RDCUCL_TOKEN tok = RdcuClLock(s->Msc->Host);

    RdcuMsCwTell(&s->Watch, s->MediaGen);
    RdcuClUnlock(s->Msc->Host, tok);
}

/* The sense data a command of the unit was answered with (Len bytes), its
   sign counted (RdcuMsCwSign: 06h/28h, and 06h/29h on a unit whose device
   reports a removable medium); TRUE when it was one */
static BOOLEAN UnitSign(RDCUMS_UNIT *s, const UCHAR *Sense, ULONG Len)
{
    UCHAR asc = 0;
    UCHAR key = SenseKey(Sense, Len, &asc);

    if (!RdcuMsCwSign(key, asc, s->DevRmb != 0)) {
        return FALSE;
    }
    UnitChanged(s);
    return TRUE;
}

static void UnitData(RDCUMS_REQ *r, const void *Data, ULONG Len)
{
    if (Len > r->DataLength) {
        Len = r->DataLength;
    }
    if (Len != 0 && r->Data != NULL) {
        RdcuClUtCopy(r->Data, Data, Len);
    }
    r->Transferred = Len;
    r->ScsiStatus = SCSIST_GOOD;
    r->Status = RDCUMS_S_SUCCESS;
}

static BOOLEAN UnitDisk(UCHAR t)
{
    return (BOOLEAN)(t == 0x00 || t == 0x07 || t == 0x0E);
}

/* Status of a request from a transport result; data was already moved */
static void CompleteFromDevice(RDCUMS_REQ *r, RDCUMS_UNIT *s, int st, ULONG Done, BOOLEAN ShortIsError)
{
    MSC_DEV *m = s->Msc;
    UCHAR key, asc;

    if (st == MSC_OK) {
        r->Transferred = Done;
        r->ScsiStatus = SCSIST_GOOD;
        if (Done < r->DataLength && ShortIsError) {
            r->Status = RDCUMS_S_ERROR;
        } else {
            r->Status = RDCUMS_S_SUCCESS;
        }
        switch (r->Cdb[0]) {
        case SCSIOP_TEST_UNIT_READY:
        case SCSIOP_READ_CAPACITY:
        case SCSIOP_READ6:
        case SCSIOP_READ10:
        case SCSIOP_READ12:
        case SCSIOP_WRITE6:
        case SCSIOP_WRITE10:
        case SCSIOP_WRITE12:
        case SCSIOP_READ16:
        case SCSIOP_WRITE16:
            /* (not every command needs the medium: PREVENT ALLOW MEDIUM REMOVAL does not) */
            if (!s->MediaReady) {
                /* a medium came (card reader); a target unit's module tells its own
                   (RdcuMsTargetChanged; design record 0022, section 14) */
                if (m == NULL || m->Proto != MSC_PROTO_VIRT) {
                    UnitChanged(s);
                }
            }
            s->MediaReady = 1;
            break;
        default:
            break;
        }
        return;
    }
    if (st == MSC_FAILED) {
        r->Transferred = 0;
        r->ScsiStatus = SCSIST_CHECK_CONDITION;
        if (m != NULL && MscRequestSense(m, s->Lun, r->Sense) == MSC_OK) {
            r->SenseLength = 18;
            r->Status = RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID;
        } else {
            /* its sense data not read: a transfer kept, or the device gone */
            r->Status = (m != NULL && m->Kept) ? RDCUMS_S_KEPT :
                        (m != NULL && MscOff(m)) ? RDCUMS_S_NO_DEVICE : RDCUMS_S_ERROR;
            return;
        }
        RdcuClUtCopy(s->Sense, r->Sense, 18);
        s->SenseValid = 1;
        key = SenseKey(r->Sense, m->SenseLen, &asc);
        if (key == SENSE_DATA_PROTECT) {
            s->WriteProtect = 1;
        }
        if (key == SENSE_NOT_READY && asc == 0x3A) {
            /* a medium the system was shown as fixed is a change when it goes,
               ready or not (the host's RDCUMS_POLL_FIXED, a slot reported
               fixed; record 0016, section 18) */
            if (s->MediaReady || (s->PollFlags & RDCUMS_POLL_FIXED)) {
                UnitChanged(s);                 /* the medium went away */
            }
            s->MediaReady = 0;
        }
        /* another medium (28h), or a reset that may have hidden one (29h) */
        (void)UnitSign(s, r->Sense, m->SenseLen);
        return;
    }
    r->Transferred = 0;
    r->ScsiStatus = m != NULL && m->Timing != NULL ? m->ScopedScsi : SCSIST_GOOD;
    r->Status = (st == MSC_KEPT) ? RDCUMS_S_KEPT :
                (st == MSC_NODEV) ? RDCUMS_S_NO_DEVICE :
                (st == MSC_TIMEOUT) ? RDCUMS_S_TIMEOUT :
                (st == MSC_ISOLATED) ? RDCUMS_S_ISOLATED : RDCUMS_S_ERROR;
}

static BOOLEAN UnitWriteClass(UCHAR Op)
{
    switch (Op) {
    case SCSIOP_WRITE6:
    case SCSIOP_WRITE10:
    case SCSIOP_WRITE12:
    case SCSIOP_WRITE16:
    case 0x2E:                       /* WRITE AND VERIFY(10) */
    case 0xAE:                       /* WRITE AND VERIFY(12) */
    case 0x8E:                       /* WRITE AND VERIFY(16) */
    case 0x41:                       /* WRITE SAME(10) */
    case 0x93:                       /* WRITE SAME(16) */
    case 0x42:                       /* UNMAP */
    case 0x07:                       /* REASSIGN BLOCKS */
    case 0x3F:                       /* WRITE LONG(10) */
    case 0x2C:                       /* ERASE(10) */
    case 0x48:                       /* SANITIZE */
    case SCSIOP_FORMAT_UNIT:
        return TRUE;
    default:
        return FALSE;
    }
}

/* The SAT protocol and direction are in the CDB. Only inspect fields
   present in the supplied CDB. */
static BOOLEAN UnitWriteClassCdb(const UCHAR *Cdb, UCHAR Len)
{
    UCHAR protocol;

    if (Len == 0) {
        return FALSE;
    }
    switch (Cdb[0]) {
    case 0x89:                       /* COMPARE AND WRITE */
        return TRUE;
    case 0x9F:                       /* SERVICE ACTION OUT(16) */
        return (BOOLEAN)(Len >= 2 && (Cdb[1] & 0x1F) == 0x11);  /* WRITE LONG(16) */
    case 0xA1:                       /* ATA PASS-THROUGH(12) */
    case 0x85:                       /* ATA PASS-THROUGH(16) */
        if (Len < 2 || (Len >= 3 && (Cdb[2] & 0x08) != 0)) {
            return FALSE;
        }
        protocol = (UCHAR)((Cdb[1] >> 1) & 0x0F);
        return (BOOLEAN)(protocol == 5 || protocol == 6 || protocol == 11 || protocol == 12);
    default:
        return UnitWriteClass(Cdb[0]);
    }
}

/* Work or deferred completion, no lock held. Serialized by the unit's
   CommandOwner for async commands or by the worker for sync commands.
   A command never handed to the transport wrote nothing. Complete, current
   DATA PROTECT sense 27h/00h through 27h/02h proves a clean refusal only
   when there is no evidence of data movement, regardless of the residue.
   Earlier writes still need a flush. */
static void UnitRestoreDirty(RDCUMS_REQ *r, RDCUMS_UNIT *s, int st, BOOLEAN Moved, UCHAR WasDirty, UCHAR Bits)
{
    RDCU_SCMD_SENSE sense;

    if (WasDirty) {
        return;
    }
    if ((Bits & MSC_CB_DISPATCHED) == 0) {
        s->Dirty = WasDirty;
        return;
    }
    if (st == MSC_FAILED && !Moved && (Bits & MSC_CB_MOVED) == 0 &&
        (r->Status & RDCUMS_S_SENSE_VALID) != 0 &&
        MscCurrentSense(r->Sense, s->Msc->SenseLen, &sense) &&
        sense.Key == SENSE_DATA_PROTECT && sense.Asc == 0x27 && sense.Ascq <= 0x02) {
        s->Dirty = WasDirty;
    }
}

/* These forms can change the medium regardless of the caller's buffer. */
static BOOLEAN UnitWriteNoDataCdb(const UCHAR *Cdb, UCHAR Len)
{
    if (Len == 0) {
        return FALSE;
    }
    switch (Cdb[0]) {
    case SCSIOP_FORMAT_UNIT:
        return (BOOLEAN)(Len < 2 || (Cdb[1] & 0x10) == 0);  /* FMTDATA */
    case 0x41:                       /* WRITE SAME(10): UNMAP or ANCHOR */
        return (BOOLEAN)(Len >= 2 && (Cdb[1] & 0x18) != 0);
    case 0x93:                       /* WRITE SAME(16): also NDOB */
        return (BOOLEAN)(Len >= 2 && (Cdb[1] & 0x19) != 0);
    case 0x3F:                       /* WRITE LONG(10): WR_UNCOR */
        return (BOOLEAN)(Len >= 2 && (Cdb[1] & 0x40) != 0);
    case 0x9F:                       /* WRITE LONG(16): WR_UNCOR */
        return (BOOLEAN)(Len >= 2 && (Cdb[1] & 0x5F) == 0x51);
    case 0x48:                       /* SANITIZE: OVERWRITE carries a parameter list */
        return (BOOLEAN)(Len < 2 || (Cdb[1] & 0x1F) != 0x01);
    case 0x2C:                       /* ERASE(10) */
        return TRUE;
    default:
        return FALSE;
    }
}

static UCHAR UnitPassBits(const MSC_DEV *m, const RDCUMS_REQ *r,
                          const UCHAR *Cdb, UCHAR CdbLen, BOOLEAN Write)
{
    UCHAR bits = m->CmdBits;

    if (Write && m->Proto != MSC_PROTO_VIRT &&
        (r->Direction != SCSI_DIR_OUT || r->DataLength == 0 || UnitWriteNoDataCdb(Cdb, CdbLen))) {
        bits |= MSC_CB_MOVED;
    }
    return bits;
}

/* Sends a command whose data lives in the request buffer */
static int SlotPassThrough(RDCUMS_REQ *r, RDCUMS_UNIT *s, const UCHAR *Cdb, UCHAR CdbLen, BOOLEAN ShortIsError)
{
    MSC_DEV *m = s->Msc;
    ULONG done = 0;
    UCHAR wasDirty = 1;
    UCHAR bits;
    int st;
    BOOLEAN write = UnitWriteClassCdb(Cdb, CdbLen);

    if (write) {
        wasDirty = s->Dirty;
        s->Dirty = 1;
    }
    st = MscCommandD(m, s->Lun, Cdb, CdbLen, r->Direction, r->DataLength, (UCHAR *)r->Data, &done);
    bits = UnitPassBits(m, r, Cdb, CdbLen, write);
    CompleteFromDevice(r, s, st, done, ShortIsError);
    UnitRestoreDirty(r, s, st, (BOOLEAN)(done != 0), wasDirty, bits);
    return st;
}

static ULONG UnitRwCount(const UCHAR *Cdb)
{
    if (Cdb[0] == SCSIOP_READ16 || Cdb[0] == SCSIOP_WRITE16) {
        return RdcuClUtGetBe32(Cdb + 10);
    }
    return (Cdb[0] == SCSIOP_READ12 || Cdb[0] == SCSIOP_WRITE12) ? RdcuClUtGetBe32(Cdb + 6) : RdcuClUtGetBe16(Cdb + 7);
}

static void RwSetCount(UCHAR *Cdb, ULONG N)
{
    if (Cdb[0] == SCSIOP_READ16 || Cdb[0] == SCSIOP_WRITE16) {
        RdcuClUtPutBe32(Cdb + 10, N);
    } else if (Cdb[0] == SCSIOP_READ12 || Cdb[0] == SCSIOP_WRITE12) {
        RdcuClUtPutBe32(Cdb + 6, N);
    } else {
        RdcuClUtPutBe16(Cdb + 7, (USHORT)N);
    }
}

/* The last block's address in the unit: the full 64 bits, and LastLba as
   READ CAPACITY(10) gives it, FFFFFFFFh for a medium at or past 2 TB, so that
   a host that reads LastLba alone sees what it saw (record 0009, change S6) */
static void SlotSetLast(RDCUMS_UNIT *s, ULONG Low, ULONG High)
{
    s->LastLbaLow = Low;
    s->LastLbaHigh = High;
    s->LastLba = (High != 0) ? 0xFFFFFFFFUL : Low;
}

/*
 * READ / WRITE (10 or 12). Requests larger than what the device takes in
 * one command are split. Each completes before it returns, so it returns
 * TRUE; with the UAS path gone no request completes later.
 */
static BOOLEAN SlotReadWrite(RDCUMS_REQ *r, RDCUMS_UNIT *s, UCHAR *Cdb, UCHAR CdbLen)
{
    MSC_DEV *m = s->Msc;
    UCHAR *d = (UCHAR *)r->Data;
    ULONG limit = s->XferCeiling != 0 ? s->XferCeiling : m->MaxXfer;
    ULONG blocks = UnitRwCount(Cdb);
    ULONG lba = RdcuClUtGetBe32(Cdb + (CdbLen == 16 ? 6 : 2));
    ULONG lbaHigh = (CdbLen == 16) ? RdcuClUtGetBe32(Cdb + 2) : 0;
    ULONG bs;
    ULONG doneBlocks = 0;
    ULONG doneBytes = 0;
    UCHAR wasDirty = 1;
    UCHAR bits = 0;
    int st = MSC_OK;
#ifdef RDCU_IOS_PERF
    /* With the switch off nothing below touches the route. */
    int perf = r->TraceDisk != 0;
    RDCU_IOT_ROUTE trace;

    if (perf) {
        MS_PERF_PROBE();
        RdcuClUtSet(&trace, 0, sizeof(trace));
    }
#endif

    /* The legacy transports keep their command cap. UAS uses the
       transport's negotiated size (record 0046, section 4). */
    if (m->Proto != MSC_PROTO_UAS && limit > MSC_CMD_MAX) {
        limit = MSC_CMD_MAX;
    }

    if (blocks == 0 || r->DataLength == 0 || r->DataLength % blocks != 0) {
        SlotPassThrough(r, s, Cdb, CdbLen, TRUE);
        return TRUE;
    }
    bs = r->DataLength / blocks;
    while (doneBlocks < blocks) {
        UCHAR cdb[16];
        ULONG per = limit / bs;
        ULONG n;
        ULONG moved = 0;
        ULONG lo, hi;
        UCHAR len = CdbLen;
        if (per == 0) {
            if (m->Proto == MSC_PROTO_VIRT || m->Proto == MSC_PROTO_UAS) {
                /* a target's bound below one block: refused, never exceeded */
                UnitCheck(r, s, SENSE_ILLEGAL_REQUEST, 0x24, 0);
                return TRUE;
            }
            per = 1;
        }
        n = blocks - doneBlocks;
        if (n > per) {
            n = per;
        }
        lo = lba + doneBlocks;
        hi = lbaHigh + (lo < lba ? 1 : 0);
        RdcuClUtCopy(cdb, Cdb, 16);
        if (len == 16) {
            RdcuClUtPutBe32(cdb + 2, hi);
            RdcuClUtPutBe32(cdb + 6, lo);
        } else if (hi != 0) {
            /* past block FFFFFFFFh, which the ten- and twelve-byte forms cannot
               address: READ(16) or WRITE(16), byte 1's flags, the group number
               and the control byte kept (SBC-3, 5.13 and 5.36; record 0009,
               change S6) */
            (void)RdcuScmdReadWrite(cdb, (Cdb[0] == SCSIOP_READ10 || Cdb[0] == SCSIOP_READ12) ?
                                    RDCU_SCMD_READ : RDCU_SCMD_WRITE, 16, hi, lo, n);
            cdb[1] = Cdb[1];
            cdb[14] = (UCHAR)(Cdb[CdbLen == 12 ? 10 : 6] & 0x1F);  /* the group number, bits 4-0 */
            cdb[15] = Cdb[CdbLen - 1];
            len = 16;
        } else {
            if (lo != 0 && n > 0 - lo) {
                n = 0 - lo;     /* up to block FFFFFFFFh; the rest by the sixteen-byte form */
            }
            RdcuClUtPutBe32(cdb + 2, lo);
        }
        RwSetCount(cdb, n);
#ifdef RDCU_IOS_PERF
        if (perf) {
            if (m->Proto == MSC_PROTO_UAS) {
                m->PerfUas = r;
            } else if (m->Proto != MSC_PROTO_VIRT) {
                if (trace.Start == 0) {
                    trace.Start = RdcuIoTrNow();
                }
                m->PerfRoute = &trace;
            }
        }
#endif
        if (UnitWriteClass(cdb[0])) {
            wasDirty = s->Dirty;
            s->Dirty = 1;
        }
        st = MscCommandD(m, s->Lun, cdb, len, r->Direction, n * bs, d + doneBlocks * bs, &moved);
        bits = m->CmdBits;
#ifdef RDCU_IOS_PERF
        if (perf) {
            m->PerfRoute = NULL;
            m->PerfUas = NULL;
        }
#endif
        if ((bits & MSC_CB_DISPATCHED) != 0 && m->Proto != MSC_PROTO_UAS &&
            st == MSC_ERROR && n * bs > 0x10000 && !MscOff(m) &&
            (m->Timing == NULL || r->Direction != RDCUMS_DIR_OUT)) {
            RdcuClUtLog(RDCUCL_UT_INFO, "msc %04x:%04x interface %u: %u byte commands fail, using 64 KB\n",
                        m->Vendor, m->Product, m->Iface, n * bs);
            m->MaxXfer = 0x10000;
            limit = 0x10000;
            continue;
        }
        doneBytes += moved;
        if (st != MSC_OK || moved < n * bs) {
            break;
        }
        doneBlocks += n;
    }
#ifdef RDCU_IOS_PERF
    if (perf) {
        r->TraceUrbs += trace.Urbs;
        /* A protocol URB may be the only send before an error. */
        if (trace.First != 0) {
            r->TraceEngineDone = RdcuIoTrNow();
            RdcuIoTrSpan(RDCU_IOT_ENGINE, trace.Start, r->TraceEngineDone);
            RdcuIoPerfAccumulate(&r->TraceSplit, &trace, r->TraceEngineDone);
        }
    }
#endif
    CompleteFromDevice(r, s, st, doneBytes, TRUE);
    UnitRestoreDirty(r, s, st, (BOOLEAN)(doneBytes != 0), wasDirty, bits);
    if (st != MSC_OK) {
        /* the commands that completed before the one that failed moved their
           data: the host is told so, the sense data the failed one's (record
           0009, change S6) */
        r->Transferred = doneBlocks * bs;
    }
    if (r->Status == RDCUMS_S_SUCCESS) {
        s->Accessed = 1;
    }
    return TRUE;
}

static void ModeSenseDisk(RDCUMS_REQ *r, RDCUMS_UNIT *s, BOOLEAN Ten)
{
    UCHAR hdr[8];

    RdcuClUtSet(hdr, 0, sizeof(hdr));
    if (Ten) {
        hdr[1] = 6;
        hdr[3] = (UCHAR)(s->WriteProtect ? 0x80 : 0);
        UnitData(r, hdr, 8);
    } else {
        hdr[0] = 3;
        hdr[2] = (UCHAR)(s->WriteProtect ? 0x80 : 0);
        UnitData(r, hdr, 4);
    }
}

/* MODE SENSE(6) for CD style devices, sent as MODE SENSE(10) */
static void ModeSense6As10(RDCUMS_REQ *r, RDCUMS_UNIT *s)
{
    MSC_DEV *m = s->Msc;
    UCHAR cdb[10];
    ULONG want = r->DataLength + 4;
    ULONG done = 0;
    int st;

    if (want > 255 + 4) {
        want = 255 + 4;
    }
    /* the host's DBD, page control and page; its block's other fields are
       MODE SENSE(6)'s alone, and its subpage is not carried, as before */
    (void)RdcuScmdModeSense10(cdb, r->Cdb[1] & 0x08, (unsigned int)(r->Cdb[2] >> 6),
                              (unsigned int)(r->Cdb[2] & 0x3F), 0, want);
    st = MscCommand(m, s->Lun, cdb, 10, SCSI_DIR_IN, want, &done);
    if (st == MSC_OK && done >= 8) {
        UCHAR out[260];
        ULONG bdl = RdcuClUtGetBe16(m->Buf + 6);
        ULONG len = RdcuClUtGetBe16(m->Buf) + 2;
        ULONG n;
        if (len > done) {
            len = done;
        }
        n = (len > 8) ? len - 8 : 0;
        if (n > sizeof(out) - 4) {
            n = sizeof(out) - 4;
        }
        out[0] = (UCHAR)(n + 3);
        out[1] = m->Buf[2];
        out[2] = m->Buf[3];
        out[3] = (UCHAR)(bdl > 255 ? 0 : bdl);
        RdcuClUtCopy(out + 4, m->Buf + 8, n);
        UnitData(r, out, n + 4);
        return;
    }
    CompleteFromDevice(r, s, st, 0, FALSE);
}

/* The host's own command (RDCUMS_RQ_QUIET): sent as it is, as WINUSB 1.4's
   partition reads were (ReadBlocks), the sense data of a failure read into
   the request. The unit tracks a possible write (record 0103) and counts
   a sign of a medium's change. The watch is not asked (record 0016,
   section 18, and record 0022, section 13). */
static void UnitQuiet(RDCUMS_REQ *r, RDCUMS_UNIT *s)
{
    MSC_DEV *m = s->Msc;
    ULONG done = 0;
    UCHAR wasDirty = 1;
    UCHAR bits;
    int st;
    BOOLEAN write = UnitWriteClassCdb(r->Cdb, r->CdbLength);

    if (write) {
        wasDirty = s->Dirty;
        s->Dirty = 1;
    }
    st = MscCommandD(m, s->Lun, r->Cdb, r->CdbLength, r->Direction, r->DataLength, (UCHAR *)r->Data, &done);
    bits = UnitPassBits(m, r, r->Cdb, r->CdbLength, write);
    if (st == MSC_OK) {
        r->Transferred = done;
        r->Status = RDCUMS_S_SUCCESS;
    } else if (st == MSC_FAILED) {
        r->ScsiStatus = SCSIST_CHECK_CONDITION;
        r->Status = RDCUMS_S_ERROR;
        if (MscRequestSense(m, s->Lun, r->Sense) == MSC_OK) {
            r->SenseLength = 18;
            r->Status |= RDCUMS_S_SENSE_VALID;
            /* a change it was answered is counted, not lost (design record
               0022, section 13) */
            (void)UnitSign(s, r->Sense, m->SenseLen);
        } else if (m->Kept) {
            r->Status = RDCUMS_S_KEPT;
        } else if (MscOff(m)) {
            r->Status = RDCUMS_S_NO_DEVICE;
        }
    } else {
        r->Status = (st == MSC_KEPT) ? RDCUMS_S_KEPT : (st == MSC_NODEV) ? RDCUMS_S_NO_DEVICE : RDCUMS_S_ERROR;
    }
    UnitRestoreDirty(r, s, st, (BOOLEAN)(done != 0), wasDirty, bits);
}

/* The watch asked for a request about to run (record 0022, sections 4 and
   13), under the instance's lock, which RdcuMsSubmit's stamp is taken
   under: TRUE when it is answered CHANGED and not run. A stamp of the
   host's that is the unit's generation is a change the host had delivered
   to its system before it made the request (roadmap question 850). */
static BOOLEAN UnitWatch(RDCUMS_REQ *r, RDCUMS_UNIT *s)
{
    RDCUCL_TOKEN tok = RdcuClLock(s->Msc->Host);
    unsigned int a;

    if ((r->Flags & RDCUMS_RQ_STAMPED) && r->Stamp == s->MediaGen) {
        RdcuMsCwTell(&s->Watch, s->MediaGen);
    }
    a = RdcuMsCwAsk(&s->Watch, s->MediaGen, r->Stamp, RdcuMsCwKindOf(r->Cdb[0]));
    RdcuClUnlock(s->Msc->Host, tok);
    return (BOOLEAN)(a == RDCUMS_CW_CHANGED);
}

/* After a request has run: an answer given to the system that its medium
   changed (UNIT ATTENTION 06h/28h) or is not there (NOT READY 02h/3Ah),
   the device's own or the core's, tells the change as a CHANGED does, so
   that it is told once and a medium put in after it is a change of its
   own; and the request answered with the generation told */
static void UnitTold(RDCUMS_REQ *r, RDCUMS_UNIT *s)
{
    RDCUCL_TOKEN tok = RdcuClLock(s->Msc->Host);
    UCHAR asc = 0;
    UCHAR key = 0;

    if (!(r->Flags & RDCUMS_RQ_QUIET) && r->Status == (RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID)) {
        key = SenseKey(r->Sense, r->SenseLength, &asc);
    }
    if ((key == SENSE_UNIT_ATTENTION && asc == 0x28) || (key == SENSE_NOT_READY && asc == 0x3A)) {
        RdcuMsCwTell(&s->Watch, s->MediaGen);
    }
    r->Told = s->Watch.Told;
    RdcuClUnlock(s->Msc->Host, tok);
}

/* Returns FALSE when the request completes later */
static BOOLEAN UnitExecute(RDCUMS_REQ *r, RDCUMS_UNIT *s)
{
    UCHAR op = r->Cdb[0];
    UCHAR cdb[16];
    int st;

    if (s->Msc != NULL && MscResetting(s->Msc)) {
        UnitCheck(r, s, SENSE_NOT_READY, 0x04, 0x02);
        return TRUE;
    }

    switch (op) {
    case SCSIOP_INQUIRY:
        /* the unit's own: the device's answer at the arrival, RMB set (a
           host that shows the unit as something else answers INQUIRY
           itself, as the slot layer does) */
        if (r->Cdb[1] & 1) {
            UnitCheck(r, s, SENSE_ILLEGAL_REQUEST, 0x24, 0);
        } else {
            /* as far as the allocation length asks; a length of 0 moves
               none (SPC-4, 6.4) */
            ULONG alloc = r->Cdb[4];
            if (alloc > 36) {
                alloc = 36;
            }
            UnitData(r, s->Inquiry, alloc);
        }
        return TRUE;
    case SCSIOP_REQUEST_SENSE:
        /* the sense data as far as the allocation length asks; a length of
           0 moves none (SPC-4, 6.27), the sense data cleared all the same */
        if (s->SenseValid) {
            UnitData(r, s->Sense, r->Cdb[4] < 18 ? r->Cdb[4] : 18);
            s->SenseValid = 0;
        } else {
            UCHAR sense[18];
            if (s->Ejected) {
                UnitSense(sense, SENSE_NOT_READY, 0x3A, 0);
            } else {
                UnitSense(sense, 0, 0, 0);
            }
            UnitData(r, sense, r->Cdb[4] < 18 ? r->Cdb[4] : 18);
        }
        return TRUE;
    default:
        break;
    }

    if (s->Ejected) {
        UnitCheck(r, s, SENSE_NOT_READY, 0x3A, 0);
        return TRUE;
    }
    /* the watch (record 0022, sections 4 and 13): a request stamped before
       the unit's medium changed is answered as the device answers a medium
       change, its command not sent, every one and not only the first */
    if (UnitWatch(r, s)) {
        UnitCheck(r, s, SENSE_UNIT_ATTENTION, 0x28, 0);
        return TRUE;
    }

    RdcuClUtSet(cdb, 0, sizeof(cdb));
    RdcuClUtCopy(cdb, r->Cdb, r->CdbLength > 16 ? 16 : r->CdbLength);

    switch (op) {
    case SCSIOP_READ6:
    case SCSIOP_WRITE6: {
        ULONG lba = ((ULONG)(r->Cdb[1] & 0x1F) << 16) | ((ULONG)r->Cdb[2] << 8) | r->Cdb[3];
        USHORT cnt = r->Cdb[4] ? r->Cdb[4] : 256;
        /* an address of 21 bits and a count of at most 256: both fit READ(10);
           the builder writes the block's 10 bytes over the host's, and 10 are sent */
        (void)RdcuScmdReadWrite(cdb, (op == SCSIOP_READ6) ? RDCU_SCMD_READ : RDCU_SCMD_WRITE, 10, 0, lba, cnt);
        return SlotReadWrite(r, s, cdb, 10);
    }
    case SCSIOP_READ10:
    case SCSIOP_WRITE10:
        return SlotReadWrite(r, s, cdb, 10);
    case SCSIOP_READ12:
    case SCSIOP_WRITE12:
        return SlotReadWrite(r, s, cdb, 12);
    case SCSIOP_READ16:
    case SCSIOP_WRITE16:
        return SlotReadWrite(r, s, cdb, 16);
    case SCSIOP_READ_CAPACITY:
        SlotPassThrough(r, s, cdb, 10, FALSE);
        if (r->Status == RDCUMS_S_SUCCESS && r->Transferred >= 8 && r->Data != NULL) {
            /* FFFFFFFFh again: the full address READ CAPACITY(16) gave is kept */
            if (RdcuClUtGetBe32((UCHAR *)r->Data) != 0xFFFFFFFFUL || s->LastLba != 0xFFFFFFFFUL) {
                SlotSetLast(s, RdcuClUtGetBe32((UCHAR *)r->Data), 0);
            }
            s->BlockSize = RdcuClUtGetBe32((UCHAR *)r->Data + 4);
        }
        return TRUE;
    case SCSIOP_MODE_SENSE6:
        if (UnitDisk(s->Type)) {
            ModeSenseDisk(r, s, FALSE);
        } else {
            ModeSense6As10(r, s);
        }
        return TRUE;
    case SCSIOP_MODE_SENSE10:
        if (UnitDisk(s->Type)) {
            ModeSenseDisk(r, s, TRUE);
        } else {
            SlotPassThrough(r, s, cdb, 10, FALSE);
        }
        return TRUE;
    case SCSIOP_MODE_SELECT6:
        if (UnitDisk(s->Type)) {
            r->Transferred = r->DataLength;
            r->ScsiStatus = SCSIST_GOOD;
            r->Status = RDCUMS_S_SUCCESS;
        } else {
            SlotPassThrough(r, s, cdb, 6, FALSE);
        }
        return TRUE;
    case SCSIOP_START_STOP:
    case SCSIOP_MEDIUM_REMOVAL:
    case SCSIOP_SYNC_CACHE:
    case SCSIOP_VERIFY10:
        st = SlotPassThrough(r, s, cdb, r->CdbLength, FALSE);
        /* a CD drive's refusal of the lock or of the eject reaches the caller, with its
           sense data, as other failures do (a departure from WINUSB 1.4, which answered it as
           success for every slot; record 0004, section 10); a disk's refusal is still
           answered as success, which the hosts' disk paths rely on. SYNCHRONIZE CACHE is
           answered as success only for a device that does not know it, as UsbScsiSync takes
           it, and any other refusal reaches the caller (record 0004, section 13) */
        if (st == MSC_FAILED && r->Status == (RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID) &&
            ((op == SCSIOP_SYNC_CACHE) ?
             (r->SenseLength >= 18 && SyncNotKnown(r->Sense, s->Msc->SenseLen, r->Cdb, r->CdbLength)) :
             (SenseKey(r->Sense, s->Msc->SenseLen, NULL) == SENSE_ILLEGAL_REQUEST &&
              !(s->Type == 0x05 && (op == SCSIOP_START_STOP || op == SCSIOP_MEDIUM_REMOVAL))))) {
            r->ScsiStatus = SCSIST_GOOD;
            r->Status = RDCUMS_S_SUCCESS;
            r->SenseLength = 0;
            s->SenseValid = 0;
        }
        return TRUE;
    default:
        SlotPassThrough(r, s, cdb, r->CdbLength, FALSE);
        return TRUE;
    }
}

/* Serialized unit work, lock not held. UnitRun has published no read
   bytes to IOS. A write requires independent no-start proof. */
static void UnitScopedReplay(RDCUMS_REQ *r, const RDCUMS_UNIT *s)
{
    UCHAR op = r->Cdb[0];
    ULONG proof = r->Proof.Flags;

    if ((proof & (RDCUST_TASK_ENDED | RDCUST_HANDBACK)) !=
                 (RDCUST_TASK_ENDED | RDCUST_HANDBACK) ||
        (r->Flags & RDCUMS_RQ_STAMPED) == 0 || r->Stamp != s->MediaGen ||
        (r->Status & 0x3FU) != RDCUMS_S_ERROR || !UnitDisk(s->Type)) {
        return;
    }
    if (op == SCSIOP_READ6 || op == SCSIOP_READ10 ||
        op == SCSIOP_READ12 || op == SCSIOP_READ16) {
        r->Proof.Flags |= RDCUST_REPLAY_SAFE;
    }
}

/* Serialized work, lock not held. Keep the scoped execution on this
   request only, including any subcommands and automatic sense fetch. */
static void UnitRun(MSC_DEV *Inst, RDCUMS_REQ *r)
{
    RDCUMS_UNIT *s = r->Unit;

#ifdef RDCU_IOS_PERF
    r->TraceEngineDone = 0;
#endif
    r->Transferred = 0;
    r->SenseLength = 0;
    r->ScsiStatus = SCSIST_GOOD;
    RdcuClUtSet(&r->Proof, 0, sizeof(r->Proof));
    /* a unit of another instance, one that does not stand, a host's sense
       buffer too small, data to move with no address (a page list alone is
       no address; record 0016, section 4): sent nowhere */
    if (s == NULL || Inst == NULL || s->Msc != Inst || !s->Standing || r->Sense == NULL ||
        r->SenseRoom < 18 || (r->Direction != SCSI_DIR_NONE && r->DataLength != 0 && r->Data == NULL)) {
        r->Status = RDCUMS_S_INVALID_REQUEST;
        return;
    }
    /* gone, or a transfer kept: every request answered so, those the core
       answers of its own too (record 0016, section 4) */
    if (MscOff(Inst)) {
        r->Status = RDCUMS_S_NO_DEVICE;
        return;
    }
#if defined(RDCUMS_READ_ONLY_PROBE)
    /* This also covers commands the normal unit path emulates as GOOD. */
    if (RdcuMsProbeLocalStartStop(r->Cdb, r->CdbLength, r->Direction, r->DataLength)) {
        r->Status = RDCUMS_S_SUCCESS;
        return;
    }
    if (!RdcuMsProbeReadOnly(r->Cdb, r->CdbLength, r->Direction, r->DataLength)) {
        ProbeRefused();
        UnitCheck(r, s, SENSE_ILLEGAL_REQUEST, 0x20, 0);
        return;
    }
#endif
    Inst->StageMs = (r->TimeoutMs != 0) ? r->TimeoutMs : MSC_STAGE_MS;
    if ((r->Flags & RDCUMS_RQ_TIMED) != 0) {
        Inst->Timing = &r->Timing;
        Inst->ScopedSends = 0;
        Inst->ScopedStatus = 0;
        Inst->ScopedScsi = 0;
        RdcuClUtSet(&Inst->Proof, 0, sizeof(Inst->Proof));
        Inst->StageMs = r->Timing.ActiveMs;
        if (r->TimeoutMs != 0 && r->TimeoutMs < Inst->StageMs) {
            Inst->StageMs = r->TimeoutMs;
        }
    }
    if (r->Flags & RDCUMS_RQ_QUIET) {
        UnitQuiet(r, s);
    } else {
        (void)UnitExecute(r, s);
    }
    if (Inst->Timing != NULL) {
        r->Proof = Inst->Proof;
        if (Inst->ScopedStatus != 0 &&
            r->Status != RDCUMS_S_KEPT && r->Status != RDCUMS_S_NO_DEVICE) {
            r->Status = Inst->ScopedStatus;
            r->SenseLength = 0;
            r->Transferred = 0;
        }
        UnitScopedReplay(r, s);
        Inst->Timing = NULL;
    }
    Inst->StageMs = MSC_STAGE_MS;
    UnitTold(r, s);
}

/* The stamp of a request the host did not stamp: the generation told when
   it is given (record 0022, section 13), under the instance's lock */
static void UnitStamp(RDCUMS_INST *Inst, RDCUMS_REQ *r)
{
    RDCUCL_TOKEN tok;

    if ((r->Flags & RDCUMS_RQ_STAMPED) || r->Unit == NULL || r->Unit->Msc != Inst) {
        return;
    }
    tok = RdcuClLock(Inst->Host);
    r->Stamp = RdcuMsCwStamp(&r->Unit->Watch);
    RdcuClUnlock(Inst->Host, tok);
}

void RdcuMsExecute(RDCUMS_INST *Inst, RDCUMS_REQ *r)
{
    if (Inst != NULL && r != NULL) {
        UnitStamp(Inst, r);
    }
    UnitRun(Inst, r);
}

/* Host lock held. The transport scratch state is shared across LUNs. */
static BOOLEAN MscCommandOwned(const MSC_DEV *m)
{
    int i;

    for (i = 0; i < MSC_MAX_LUNS; i++) {
        if (m->Units[i].CommandOwner != MSC_COMMAND_IDLE) {
            return TRUE;
        }
    }
    return FALSE;
}

/* Deferred, no lock held. Only the asynchronous owner uses the shared
   transport state until its last answer (including autosense) is read. */
static void UnitAsyncDone(RDCUMS_REQ *r)
{
    RDCUMS_UNIT *s = r->Unit;
    MSC_DEV *m = s->Msc;
    RDCUCL_TOKEN tok;

    r->Proof = m->Proof;
    if (m->ScopedStatus != 0 && r->Status != RDCUMS_S_KEPT &&
        r->Status != RDCUMS_S_NO_DEVICE) {
        r->Status = m->ScopedStatus;
        r->SenseLength = 0;
        r->Transferred = 0;
    }
    UnitScopedReplay(r, s);
    UnitTold(r, s);
    m->Timing = NULL;
    m->StageMs = MSC_STAGE_MS;
    tok = RdcuClLock(m->Host);
    if (r->Status == RDCUMS_S_SUCCESS) {
        s->Accessed = 1;
    }
    s->CommandOwner = MSC_COMMAND_IDLE;
    if (m->WorkerWaiting) {
        m->WorkerTurnUntil = RdcuClClockMs() + MSC_WORK_TURN_MS;
        RdcuClWakeWork(m->Host);
    }
    RdcuClUnlock(m->Host, tok);
    r->Complete(r);
}

/* Deferred or work, no lock held. The sense command contributes handback
   but cannot prove the data command was never started. */
static void UnitAsyncSense(const RDCUMS_XCMD *x, void *Context)
{
    RDCUMS_REQ *r = (RDCUMS_REQ *)Context;
    RDCUMS_UNIT *s = r->Unit;
    MSC_DEV *m = s->Msc;
    ULONG progress = m->Proof.Flags & RDCUST_PROGRESS;
    ULONG got;
    int st = XpResult(m, s->Lun, 18, &got, x);

    m->Proof.Flags = (m->Proof.Flags & ~RDCUST_PROGRESS) | progress;
    if (st == MSC_OK && got >= 8) {
        RdcuClUtSet(m->Sense, 0, sizeof(m->Sense));
        RdcuClUtCopy(m->Sense, m->Buf, got);
        m->SenseLen = (UCHAR)got;
        m->SenseLun = s->Lun;
        m->SenseValid = 1;
        CompleteFromDevice(r, s, MSC_FAILED, 0, TRUE);
        UnitRestoreDirty(r, s, MSC_FAILED, r->AsyncDataMoved, r->AsyncWasDirty, MSC_CB_DISPATCHED);
    } else {
        r->Status = st == MSC_KEPT ? RDCUMS_S_KEPT :
                    st == MSC_NODEV ? RDCUMS_S_NO_DEVICE : RDCUMS_S_ERROR;
        r->ScsiStatus = SCSIST_CHECK_CONDITION;
    }
    UnitAsyncDone(r);
}

/* Deferred or work, no lock held. Use the same completion mapping as
   SlotReadWrite. Only the fallback sense fetch needs another submit. */
static void UnitAsyncData(const RDCUMS_XCMD *x, void *Context)
{
    RDCUMS_REQ *r = (RDCUMS_REQ *)Context;
    RDCUMS_UNIT *s = r->Unit;
    MSC_DEV *m = s->Msc;
    ULONG got;
    int st = XpResult(m, s->Lun, r->DataLength, &got, x);
    BOOLEAN moved = (BOOLEAN)(x->Transferred != 0 ||
        (x->Proof.Flags & (RDCUST_PROGRESS | RDCUST_UNCERTAIN)) != 0);
    UCHAR bits = (UCHAR)(XpNeverSent(x, moved) ? 0 : MSC_CB_DISPATCHED);

#ifdef RDCU_IOTR
    r->TraceEngineDone = x->TraceEngineDone;
#endif
#ifdef RDCU_IOS_PERF
    if (r->TraceDisk != 0) {
        UnitPerfMerge(r, x);
    }
#endif
    if (st == MSC_FAILED && !m->SenseValid && !MscOff(m)) {
        RDCUMS_XCMD sense;
        UCHAR cdb[6];

        (void)RdcuScmdRequestSense(cdb, 18, 0);
        XpBuild(m, s->Lun, cdb, 6, SCSI_DIR_IN, 18, m->Buf, &sense);
        /* XpBuild leaves SharedData clear. Sense has its own DMA scratch
           and cannot overwrite the piece's WRITE snapshot. */
        sense.AsyncPrivate = r->AsyncPrivate;
        sense.PrivateContext = r->Context;
        r->AsyncDataMoved = moved;
        m->Xport.Submit(m->Xport.Context, &sense, UnitAsyncSense, r);
        return;
    }
    CompleteFromDevice(r, s, st, got, TRUE);
    UnitRestoreDirty(r, s, st, moved, r->AsyncWasDirty, bits);
    if (x->Status == RDCUMS_S_RESOURCE) {
        r->Status = x->Status;
    }
    UnitAsyncDone(r);
}

/* Deferred, no lock held. Only the IOS piece planner
   marks requests for this entry. It already splits them at MaxXfer. */
static RDCUCL_STATUS UnitAsyncSubmit(MSC_DEV *m, RDCUMS_REQ *r)
{
    RDCUMS_UNIT *s = r->Unit;
    RDCUCL_TOKEN tok;
    RDCUMS_XCMD x;
    UCHAR cdb[16];
    UCHAR len = r->CdbLength;
    UCHAR op = r->Cdb[0];
#if defined(RDCUMS_READ_ONLY_PROBE)
    if (!RdcuMsProbeReadOnly(r->Cdb, len, r->Direction, r->DataLength)) {
        ProbeRefused();
        return RDCUCL_E_PARAM;
    }
#endif
    if (m->Xport.Submit == NULL || s == NULL || s->Msc != m || !UnitDisk(s->Type) ||
        (r->Flags & RDCUMS_RQ_TIMED) == 0 || r->Data == NULL || r->DataLength == 0 ||
        r->DataLength > m->MaxXfer || r->Sense == NULL || r->SenseRoom < 18 ||
        !((len == 6 && (op == SCSIOP_READ6 || op == SCSIOP_WRITE6)) ||
          (len == 10 && (op == SCSIOP_READ10 || op == SCSIOP_WRITE10)) ||
          (len == 12 && (op == SCSIOP_READ12 || op == SCSIOP_WRITE12)) ||
          (len == 16 && (op == SCSIOP_READ16 || op == SCSIOP_WRITE16)))) {
        return RDCUCL_E_PARAM;
    }
    tok = RdcuClLock(m->Host);
    if (m->Attaching) {
        RdcuClUnlock(m->Host, tok);
        return RDCUCL_E_BUSY;
    }
    if (!s->Standing || MscOff(m)) {
        RdcuClUnlock(m->Host, tok);
        return RDCUCL_E_REFUSED;
    }
    if (s->XferCeiling != 0 && r->DataLength > s->XferCeiling) {
        RdcuClUnlock(m->Host, tok);
        return RDCUCL_E_PARAM;
    }
    if (MscCommandOwned(m) || (m->WorkerWaiting &&
        RDCUST_LEFT(RdcuClClockMs(), m->WorkerTurnUntil) > 0)) {
        RdcuClUnlock(m->Host, tok);
        return RDCUCL_E_BUSY;
    }
    m->WorkerWaiting = FALSE;
    s->CommandOwner = MSC_COMMAND_ASYNC;
    RdcuClUnlock(m->Host, tok);

#ifdef RDCU_IOTR
    r->TraceEngineDone = 0;
#endif
    r->Transferred = 0;
    r->SenseLength = 0;
    r->ScsiStatus = SCSIST_GOOD;
    m->ScopedSends = 0;
    m->ScopedStatus = 0;
    m->ScopedScsi = 0;
    RdcuClUtSet(&m->Proof, 0, sizeof(m->Proof));
    m->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
    m->Timing = &r->Timing;
    m->StageMs = r->Timing.ActiveMs;
    if (r->TimeoutMs != 0 && r->TimeoutMs < m->StageMs) {
        m->StageMs = r->TimeoutMs;
    }
    if (MscResetting(m)) {
        UnitCheck(r, s, SENSE_NOT_READY, 0x04, 0x02);
    } else if (s->Ejected) {
        UnitCheck(r, s, SENSE_NOT_READY, 0x3A, 0);
    } else if (UnitWatch(r, s)) {
        UnitCheck(r, s, SENSE_UNIT_ATTENTION, 0x28, 0);
    } else {
        tok = RdcuClLock(m->Host);
        if (m->QualifyGeneration != 0) {
            RdcuClUnlock(m->Host, tok);
            r->Status = RDCUMS_S_ERROR;
            r->ScsiStatus = 0x08;
            UnitAsyncDone(r);
            return RDCUCL_OK;
        }
        RdcuClUnlock(m->Host, tok);
        if (m->StageMs < RDCUST_MIN_ACTIVE_MS ||
            RDCUST_LEFT(RdcuClClockMs(), r->Timing.DeadlineMs - RDCUST_RESERVE(&r->Timing)) <
                (LONG)RDCUST_MIN_ACTIVE_MS) {
            r->Status = RDCUMS_S_TIMEOUT;
        } else {
            if (len == 6) {
                ULONG lba = ((ULONG)(r->Cdb[1] & 0x1F) << 16) |
                            ((ULONG)r->Cdb[2] << 8) | r->Cdb[3];
                ULONG count = r->Cdb[4] != 0 ? r->Cdb[4] : 256UL;

                len = (UCHAR)RdcuScmdReadWrite(cdb, op == SCSIOP_READ6 ? RDCU_SCMD_READ :
                                               RDCU_SCMD_WRITE, 10, 0, lba, count);
                XpBuild(m, s->Lun, cdb, len, r->Direction, r->DataLength, r->Data, &x);
            } else {
                XpBuild(m, s->Lun, r->Cdb, len, r->Direction, r->DataLength, r->Data, &x);
            }
#ifdef RDCU_IOTR
            x.TracePiece = 1;
#ifdef RDCU_IOS_PERF
            x.TraceDisk = r->TraceDisk;
#endif
            x.TraceGather = r->TraceGather;
            x.TracePreviousDone = r->TracePreviousDone;
            r->TraceGather = r->TracePreviousDone = 0;
#endif
            x.AsyncPrivate = r->AsyncPrivate;
            x.SharedData = (BOOLEAN)(r->AsyncPrivate != NULL);
            x.PrivateContext = r->Context;
            r->AsyncWasDirty = 1;
            r->AsyncDataMoved = 0;
            if (UnitWriteClass(op)) {
                r->AsyncWasDirty = s->Dirty;
                s->Dirty = 1;
            }
            m->Xport.Submit(m->Xport.Context, &x, UnitAsyncData, r);
            return RDCUCL_OK;
        }
    }
    UnitAsyncDone(r);
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuMsSubmit(RDCUMS_INST *m, RDCUMS_REQ *r)
{
    RDCUCL_TOKEN tok;

    if (m == NULL || r == NULL || r->Complete == NULL) {
        return RDCUCL_E_PARAM;
    }
    if ((r->Flags & RDCUMS_RQ_ASYNC_DISK) != 0) {
        return UnitAsyncSubmit(m, r);
    }
    tok = RdcuClLock(m->Host);
    if (MscOff(m)) {
        RdcuClUnlock(m->Host, tok);
        return RDCUCL_E_REFUSED;
    }
    /* stamped as it is queued: a request made for the earlier medium and
       run after its change is refused (record 0022, section 13) */
    if (!(r->Flags & RDCUMS_RQ_STAMPED) && r->Unit != NULL && r->Unit->Msc == m) {
        r->Stamp = RdcuMsCwStamp(&r->Unit->Watch);
    }
    if ((r->Flags & RDCUMS_RQ_CONTINUE_IO) != 0) {
        /* Its host has already waited for the first piece of this I/O. */
        r->Next = m->QHead;
        m->QHead = r;
        if (m->QTail == NULL) {
            m->QTail = r;
        }
    } else {
        r->Next = NULL;
        if (m->QTail != NULL) {
            m->QTail->Next = r;
        } else {
            m->QHead = r;
        }
        m->QTail = r;
    }
    RdcuClWakeWork(m->Host);
    RdcuClUnlock(m->Host, tok);
    return RDCUCL_OK;
}

/* The next queued request, under the lock */
static RDCUMS_REQ *MscDequeue(MSC_DEV *m)
{
    RDCUCL_TOKEN tok = RdcuClLock(m->Host);
    RDCUMS_REQ *r = m->QHead;

    if (r != NULL) {
        m->QHead = r->Next;
        if (m->QHead == NULL) {
            m->QTail = NULL;
        }
        r->Next = NULL;
    }
    RdcuClUnlock(m->Host, tok);
    return r;
}

/* DPC or work, lock not held. The side pins the unit and the
   transport query takes its own short engine reference. */
ULONG RdcuMsUnitWakeGeneration(RDCUMS_UNIT *s)
{
    MSC_DEV *m = s->Msc;

    if (m->Proto != MSC_PROTO_UAS || m->Xport.WakeGeneration == NULL) {
        return 0;
    }
    return m->Xport.WakeGeneration(m->Xport.Context, s->Lun);
}

void RdcuMsUnitInfo(RDCUMS_UNIT *s, RDCUMS_UNIT_INFO *Info)
{
    MSC_DEV *m = s->Msc;
    RDCUCL_TOKEN tok = 0;

    RdcuClUtSet(Info, 0, sizeof(*Info));
    if (m != NULL) {
        tok = RdcuClLock(m->Host);
    }
    Info->Inst = m;
    Info->Number = s->Lun;
    Info->Type = s->Type;
    Info->Removable = s->DevRmb;
    Info->MediumReady = s->MediaReady;
    Info->WriteProtect = s->WriteProtect;
    Info->Prepared = s->Ejected;
    Info->Accessed = s->Accessed;
    Info->SenseValid = s->SenseValid;
    Info->BlockSize = s->BlockSize;
    Info->LastLba = s->LastLba;
    Info->LastLbaLow = s->LastLbaLow;
    Info->LastLbaHigh = s->LastLbaHigh;
    Info->MediumGen = s->MediaGen;
    Info->Identity = s->Identity;
    RdcuClUtCopy(Info->Inquiry, s->Inquiry, 36);
    RdcuClUtCopy(Info->Sense, s->Sense, 18);
    if (m != NULL) {
        Info->Host = m->Host;
        Info->Resetting = m->Resetting;
        Info->Gone = (UCHAR)(m->Gone || m->Kept);
        Info->Protocol = m->Proto;
        Info->MaxXfer = s->XferCeiling != 0 ? s->XferCeiling : m->MaxXfer;
        Info->IosBridgeHeader = m->Xport.IosBridgeHeader;
        Info->IosPieceBytes = m->Xport.IosPieceBytes;
        /* a card reader's unit (roadmap questions 456, 849 and 854) */
        Info->Reader = (UCHAR)(m->MaxLun != 0 || s->NoMedium || m->Proto == MSC_PROTO_VIRT);
        RdcuClUnlock(m->Host, tok);
    }
}

void RdcuMsUnitLimitXfer(RDCUMS_UNIT *s, ULONG Bytes)
{
    MSC_DEV *m = s->Msc;
    RDCUCL_TOKEN tok = RdcuClLock(m->Host);

    if (Bytes != 0 && Bytes < m->MaxXfer) {
        s->XferCeiling = Bytes;
    }
    RdcuClUnlock(m->Host, tok);
}

void RdcuMsSetPoll(RDCUMS_UNIT *s, ULONG Ms, ULONG Flags)
{
    s->PollEvery = Ms;
    s->PollFlags = (UCHAR)Flags;
    /* a poll by Work begun or brought forward: Work runs to see it */
    if ((Flags & RDCUMS_POLL_WORK) && s->Msc != NULL) {
        RdcuClWakeWork(s->Msc->Host);
    }
}

/* The host's word that the unit's medium may have changed: its generation
   moved, told at its next request, the medium not read again (record 0022,
   section 13) */
void RdcuMsSetAttention(RDCUMS_UNIT *s)
{
    s->MediaGen++;
}

void RdcuMsKeepSense(RDCUMS_UNIT *s, const UCHAR *Sense)
{
    RdcuClUtCopy(s->Sense, Sense, 18);
    s->SenseValid = 1;
}

/* The answer of READ CAPACITY(10) in m->Buf taken into the unit. A last block
   of FFFFFFFFh is a medium at or past 2 TB, whose full address READ
   CAPACITY(16) gives (SBC-3, 5.15 and 5.16), as WINUSB's msc.c reads it
   (226-236). A device that refuses it as unsupported (ILLEGAL REQUEST
   with ASC 20h, an invalid command operation code, or 24h, an invalid
   field in the CDB; SPC-4, 4.5.6) keeps FFFFFFFFh, the first 2 TB; any
   other failure (no medium, another ILLEGAL REQUEST such as LOGICAL UNIT
   NOT SUPPORTED, 25h, the device gone) leaves the medium not ready, as a capacity that cannot be read (record 0009,
   change S6) */
static void SlotCapacityRead(RDCUMS_UNIT *s)
{
    MSC_DEV *m = s->Msc;
    UCHAR cdb[16], sense[18], asc;
    ULONG done = 0;
    int st;

    SlotSetLast(s, RdcuClUtGetBe32(m->Buf), 0);
    s->BlockSize = RdcuClUtGetBe32(m->Buf + 4);
    s->MediaReady = 1;
    if (s->LastLba != 0xFFFFFFFFUL) {
        return;
    }
    (void)RdcuScmdReadCapacity16(cdb, 32);
    st = MscCommand(m, s->Lun, cdb, 16, SCSI_DIR_IN, 32, &done);
    if (st == MSC_OK && done >= 12) {
        SlotSetLast(s, RdcuClUtGetBe32(m->Buf + 4), RdcuClUtGetBe32(m->Buf));
        s->BlockSize = RdcuClUtGetBe32(m->Buf + 8);
        return;
    }
    if (st == MSC_FAILED && MscRequestSense(m, s->Lun, sense) == MSC_OK) {
        if (SenseKey(sense, m->SenseLen, &asc) == SENSE_ILLEGAL_REQUEST && (asc == 0x20 || asc == 0x24)) {
            return;
        }
        (void)UnitSign(s, sense, m->SenseLen);     /* a change it took counted (record 0022, section 13) */
    }
    s->MediaReady = 0;
    SlotSetLast(s, 0, 0);
    s->BlockSize = 0;
}

/* READ CAPACITY of a unit's medium (worker, nothing else running on the device) */
static void SlotCapacity(RDCUMS_UNIT *s)
{
    MSC_DEV *m = s->Msc;
    UCHAR cdb[10], sense[18];
    ULONG done = 0;
    int st;

    (void)RdcuScmdReadCapacity10(cdb);
    st = MscCommand(m, s->Lun, cdb, 10, SCSI_DIR_IN, 8, &done);
    if (st == MSC_OK && done >= 8) {
        SlotCapacityRead(s);
        return;
    }
    if (st == MSC_FAILED && MscRequestSense(m, s->Lun, sense) == MSC_OK &&
        SenseKey(sense, m->SenseLen, NULL) == SENSE_UNIT_ATTENTION) {
        UCHAR again = s->Rescan;
        /* a change it took counted (record 0022, section 13); the capacity
           read once more is the new medium's, so it asks for no reading */
        (void)UnitSign(s, sense, m->SenseLen);
        st = MscCommand(m, s->Lun, cdb, 10, SCSI_DIR_IN, 8, &done);      /* once more after the attention */
        if (st == MSC_OK && done >= 8) {
            s->Rescan = again;
            SlotCapacityRead(s);
            return;
        }
        if (st == MSC_FAILED && MscRequestSense(m, s->Lun, sense) == MSC_OK) {
            (void)UnitSign(s, sense, m->SenseLen);
        }
    }
    s->MediaReady = 0;
    SlotSetLast(s, 0, 0);
    s->BlockSize = 0;
}

/* The medium's write protection: the WP bit (bit 7) of the device-specific
   parameter in the mode parameter header (SBC-3, 6.4.1), from MODE SENSE(10)
   of every page, and from MODE SENSE(6) where the device refuses the ten-byte
   form, as WINUSB's msc.c reads it (lun_capacity). Read at attach and at each
   new medium, since a card reader's next card has a lock switch of its own
   (a departure from WINUSB 1.4, which read it once, at attach, by MODE SENSE(10)
   alone; design record 0009, change S3). TRUE when the device answered
   either form with a sign of a medium change (06h/28h, or 06h/29h on a unit
   whose medium is removable, RdcuMsCwSign; design record 0022, section 13),
   which the caller counts: the medium
   may have changed after its capacity was read, the protection is not
   known, and the caller reads the medium again. Worker, nothing else
   running on the device. */
static BOOLEAN SlotWriteProtect(RDCUMS_UNIT *s)
{
    MSC_DEV *m = s->Msc;
    UCHAR cdb[10], sense[18], asc, key;
    ULONG done = 0;
    int st;

    s->WriteProtect = 0;
    (void)RdcuScmdModeSense10(cdb, 0, 0, 0x3F, 0, 192);     /* current values, every page */
    st = MscCommand(m, s->Lun, cdb, 10, SCSI_DIR_IN, 192, &done);
    if (st == MSC_OK && done >= 4) {
        s->WriteProtect = (UCHAR)((m->Buf[3] & 0x80) ? 1 : 0);
        return FALSE;
    }
    if (st != MSC_FAILED) {
        return FALSE;
    }
    if (MscRequestSense(m, s->Lun, sense) == MSC_OK &&
        (key = SenseKey(sense, m->SenseLen, &asc), RdcuMsCwSign(key, asc, s->DevRmb != 0))) {
        return TRUE;
    }
    (void)RdcuScmdModeSense6(cdb, 0, 0, 0x3F, 0, 192);
    st = MscCommand(m, s->Lun, cdb, 6, SCSI_DIR_IN, 192, &done);
    if (st == MSC_OK && done >= 4) {
        s->WriteProtect = (UCHAR)((m->Buf[2] & 0x80) ? 1 : 0);
    } else if (st == MSC_FAILED && MscRequestSense(m, s->Lun, sense) == MSC_OK &&
               (key = SenseKey(sense, m->SenseLen, &asc), RdcuMsCwSign(key, asc, s->DevRmb != 0))) {
        return TRUE;
    }
    return FALSE;
}

/* TEST UNIT READY on a unit the host polls (RdcuMsSetPoll): for Windows
   2000 / XP a fixed reported slot of a device with removable media (nobody
   else asks a fixed disk whether its medium is still there) and an ejected
   one, which comes back with the next medium put in */
static void SlotPoll(RDCUMS_UNIT *s)
{
    MSC_DEV *m = s->Msc;
    UCHAR cdb[6], sense[18], key, asc;
    ULONG done = 0;
    int st;

    (void)RdcuScmdTestUnitReady(cdb);
    st = MscCommand(m, s->Lun, cdb, 6, SCSI_DIR_NONE, 0, &done);
    if (st == MSC_OK) {
        if (s->Ejected && s->PollGone) {
            RdcuClUtLog(RDCUCL_UT_INFO, "msc %04x:%04x interface %u lun %u: new medium after the removal\n",
                        m->Vendor, m->Product, m->Iface, s->Lun);
            s->Ejected = 0;
            s->PollGone = 0;
            s->MediaReady = 0;
            if (m->Proto != MSC_PROTO_VIRT) {
                UnitChanged(s);         /* a target unit's module tells its own */
            }
        } else if (!s->Ejected && !s->MediaReady) {
            if (m->Proto != MSC_PROTO_VIRT) {
                UnitChanged(s);         /* a target unit's module tells its own */
            }
        }
        return;
    }
    if (st != MSC_FAILED || MscRequestSense(m, s->Lun, sense) != MSC_OK) {
        return;
    }
    key = SenseKey(sense, m->SenseLen, &asc);
    if (key == SENSE_NOT_READY && asc == 0x3A) {
        if (s->Ejected) {
            s->PollGone = 1;
        } else if (s->MediaReady || (s->PollFlags & RDCUMS_POLL_FIXED)) {
            s->MediaReady = 0;
            UnitChanged(s);
        }
    } else if (key == SENSE_UNIT_ATTENTION && asc == 0x28 && s->Ejected) {
        s->PollGone = 1;
    } else if (!s->Ejected) {
        /* the attention the poll took from the device moves the generation,
           told at the unit's next request whoever took it, in every mode
           (record 0022, sections 2.1 and 13; record 0009, change S1, kept it
           only under UsbScsiPollMs, by the host's RDCUMS_POLL_ATTENTION,
           which is read no more); 29h too, the poll's units being removable */
        (void)UnitSign(s, sense, m->SenseLen);
    }
}

/* worker, nothing queued: a unit whose medium may be new is looked at again
   (a fixed reported medium that changed is a new disk to Windows 2000 /
   XP); the host learns of it by RdcuMsMediumChanged and reads the medium's
   partitions after this returns (record 0016, section 18) */
void RdcuMsUnitWork(RDCUMS_UNIT *s)
{
    MSC_DEV *m = s->Msc;
    ULONG now = RdcuClClockMs();

    if (!s->Standing || m == NULL || MscOff(m) || MscResetting(m) || !UnitDisk(s->Type)) {
        return;
    }
    /* a host that sends nothing to a slot without a medium (rdc-usb-dos's)
       sets UsbScsiPollMs, and every removable unit is polled at that
       interval, as WINUSB's msc_tick polls its removable units (record
       0009, change S1); the interval is the host's (RdcuMsSetPoll) */
    if (s->DevRmb &&
        s->PollEvery != 0 && now - s->PollMs >= s->PollEvery) {
        s->PollMs = now;
        SlotPoll(s);
    }
    if (!s->Rescan || s->Ejected) {
        return;
    }
    {
        /* each new medium's own write protection (record 0009, change S3); a
           medium change the device reports while it is read was taken by the
           core, not by the host: the medium is read again from its capacity,
           the change counted, told at the unit's next request, and a medium
           still changing after three readings is read again at the next
           pass. The reading itself moves the generation no more: the sign
           that asked for it did (record 0022, section 13) */
        BOOLEAN changed = FALSE;
        int n;
        for (n = 0; n < 3; n++) {
            /* a sign this reading takes asks for the next (UnitChanged) */
            s->Rescan = 0;
            SlotCapacity(s);
            if (!s->MediaReady) {
                s->WriteProtect = 0;
                changed = FALSE;
                break;
            }
            changed = SlotWriteProtect(s);
            if (!changed) {
                break;
            }
            UnitChanged(s);
        }
        s->SenseValid = 0;
    }
    s->PollMs = now;
    RdcuMsMediumChanged(m->Host, s);
}

/* SYNCHRONIZE CACHE(10) to the unit's device, and its answer (a departure
   from WINUSB 1.4, which sent the command and did not read the answer): RDCUCL_OK
   when the device took the command, when it does not know it (ILLEGAL
   REQUEST with INVALID COMMAND OPERATION CODE or INVALID FIELD IN CDB, as
   SyncSense reads it: a device with no cache to flush; any other ILLEGAL
   REQUEST is a failure, record 0004, section 13), when it has no medium,
   when it reports DATA PROTECT with ASC 27h and ASCQ 00h, 01h or 02h
   and the unit is clean, and for a clean unit already made ready for
   removal. Dirty is set before a WRITE-class command and restored when
   it was never dispatched or was refused as write-protected without
   evidence of data movement.
   Other DATA PROTECT sense stays a failure. RDCUCL_E_GONE with the
   device gone, also when it goes during the command or its sense;
   RDCUCL_E_IO otherwise. A unit attention ends the command
   before the device runs it (SPC-4, 5.14), so the command is sent once
   more after one, as WINUSB's msc.c does (msc_flush), and an attention for
   a medium change marks the medium to be read again (record 0009, change
   S5). RDCUCL_OK clears the unit's Dirty flag. A failure whose sense
   data has the sense key NO SENSE is RDCUCL_OK too, with a line in the log:
   the device reports no condition, so no data waits in a cache (record
   0009, change S7). RECOVERED ERROR is RDCUCL_OK as well: the command
   completed (record 0004, section 13). A failure that says nothing about the cache (a phase
   error, a stall, a timeout, sense that cannot be read) stays RDCUCL_E_IO,
   as record 0004, section 9, has it. Worker context, nothing else running
   on the device. */
RDCUCL_STATUS RdcuMsFlush(RDCUMS_UNIT *s)
{
    UCHAR cdb[10];
    UCHAR sense[18];
    UCHAR key;
    USHORT code;
    ULONG done;
    int st;
    int r;
    int tries;

    if (s->Msc == NULL || !s->Standing) {
        return RDCUCL_E_GONE;
    }
    if (s->Ejected && !s->Dirty) {
        return RDCUCL_OK;       /* a write after the eject is flushed like any other */
    }
    (void)RdcuScmdSyncCache10(cdb, 0, 0, 0);       /* every block, IMMED 0 */
    for (tries = 0; tries < 2; tries++) {
        st = MscCommand(s->Msc, s->Lun, cdb, 10, SCSI_DIR_NONE, 0, &done);
        if (st == MSC_KEPT || (st == MSC_ERROR && MscOff(s->Msc))) {
            st = MSC_NODEV;             /* gone during the command or its recovery */
            break;
        }
        if (st != MSC_FAILED) {
            break;
        }
        /* the sense data says why; reading it also takes it from the device,
           which keeps it for the command that follows a failed one */
        r = MscRequestSense(s->Msc, s->Lun, sense);
        if (r != MSC_OK) {
            if (r == MSC_NODEV || r == MSC_KEPT || MscOff(s->Msc)) {
                st = MSC_NODEV;     /* gone, also during the sense's own recovery */
            }
            break;
        }
        if (!SyncSense(sense, s->Msc->SenseLen, &key, &code)) {
            break;
        }
        if (key == 0x00) {                      /* NO SENSE: no condition to report (S7) */
            RdcuClUtLog(RDCUCL_UT_INFO, "msc %04x:%04x interface %u lun %u: SYNCHRONIZE CACHE failed with NO SENSE: no write cache\n",
                        s->Msc->Vendor, s->Msc->Product, s->Msc->Iface, s->Lun);
            st = MSC_OK;
            break;
        }
        if (key == 0x01) {                      /* RECOVERED ERROR: the command completed */
            RdcuClUtLog(RDCUCL_UT_INFO, "msc %04x:%04x interface %u lun %u: SYNCHRONIZE CACHE completed with a recovered error (%x)\n",
                        s->Msc->Vendor, s->Msc->Product, s->Msc->Iface, s->Lun, code);
            st = MSC_OK;
            break;
        }
        if (SyncNotKnown(sense, s->Msc->SenseLen, cdb, 10) || (key == SENSE_NOT_READY && (code >> 8) == 0x3A)) {
            RdcuClUtLog(RDCUCL_UT_INFO, "msc %04x:%04x interface %u lun %u: SYNCHRONIZE CACHE refused (%x/%x): nothing to flush\n",
                        s->Msc->Vendor, s->Msc->Product, s->Msc->Iface, s->Lun, key, code);
            st = MSC_OK;
            break;
        }
        if (key == SENSE_DATA_PROTECT && (code >> 8) == 0x27 &&
            (code & 0xFF) <= 0x02 && !s->Dirty) {
            RdcuClUtLog(RDCUCL_UT_INFO, "msc %04x:%04x interface %u lun %u: SYNCHRONIZE CACHE refused (%x/%x): write-protected, nothing to flush\n",
                        s->Msc->Vendor, s->Msc->Product, s->Msc->Iface, s->Lun, key, code);
            st = MSC_OK;
            break;
        }
        if (key != SENSE_UNIT_ATTENTION) {
            RdcuClUtLog(RDCUCL_UT_ERR, "msc %04x:%04x interface %u lun %u: SYNCHRONIZE CACHE failed, sense %x/%x\n",
                        s->Msc->Vendor, s->Msc->Product, s->Msc->Iface, s->Lun, key, code);
            break;
        }
        /* 28h, or 29h on a removable unit: a change counted (record 0022,
           section 13) */
        (void)UnitSign(s, sense, s->Msc->SenseLen);
    }
    if (st == MSC_OK) {
        s->Dirty = 0;
        return RDCUCL_OK;
    }
    RdcuClUtLog(st == MSC_NODEV ? RDCUCL_UT_INFO : RDCUCL_UT_ERR,
                "msc %04x:%04x interface %u lun %u: the device did not flush its cache (%d)\n",
                s->Msc->Vendor, s->Msc->Product, s->Msc->Iface, s->Lun, st);
    return (st == MSC_NODEV) ? RDCUCL_E_GONE : RDCUCL_E_IO;
}

/* Makes the unit ready for removal once the device has flushed its cache
   (RdcuMsFlush), and returns that result: after a failed flush the unit is
   left as it was, since data the device has not written may be lost when
   it is taken out (a departure from WINUSB 1.4, which made the slot ready
   whatever the device answered). Worker context. */
RDCUCL_STATUS RdcuMsPrepare(RDCUMS_UNIT *s)
{
    RDCUCL_STATUS st;

    if (s->Msc == NULL || !s->Standing) {
        return RDCUCL_E_GONE;
    }
    if (s->Ejected) {
        /* a write that reached the unit after the eject is flushed first */
        return s->Dirty ? RdcuMsFlush(s) : RDCUCL_OK;
    }
    st = RdcuMsFlush(s);
    if (st != RDCUCL_OK) {
        return st;
    }
    s->Ejected = 1;
    UnitLetGo(s);
    s->Accessed = 0;
    return RDCUCL_OK;
}

/* Safe removal, as WINUSB's msc_eject (msc.c 529-558): the device's cache
   flushed (RdcuMsFlush), then, only after a flush that succeeded, PREVENT
   ALLOW MEDIUM REMOVAL with removal allowed (SPC-4, 6.13) and, for a device
   that reports a removable medium, START STOP UNIT with Start 0 and LoEj 1
   (SBC-3, 5.25); then the unit is made ready for removal as RdcuMsPrepare
   makes it. A refusal of either command with ILLEGAL REQUEST follows the
   rule UnitExecute keeps for a host's own lock and eject (record 0004,
   section 10): a disk that cannot unlock or eject is still safe to take out
   once flushed, while a CD drive's refusal ends the removal with
   RDCUCL_E_IO, the unit flushed but not marked, the sense data kept for the
   unit's next REQUEST SENSE. No medium (NOT READY, 3Ah) leaves nothing to
   unlock or eject, as RdcuMsFlush takes it. Any other failure ends the
   removal on every unit. RdcuMsPrepare keeps its meaning, the flush alone
   (record 0009, change S4). Worker context, nothing else running on the
   device. */
RDCUCL_STATUS RdcuMsRemove(RDCUMS_UNIT *s)
{
    UCHAR cdb[6];
    UCHAR sense[18];
    UCHAR key, asc;
    ULONG done;
    RDCUCL_STATUS fl;
    int st;
    int step;

    if (s->Msc == NULL || !s->Standing) {
        return RDCUCL_E_GONE;
    }
    if (s->Ejected) {
        return s->Dirty ? RdcuMsFlush(s) : RDCUCL_OK;
    }
    fl = RdcuMsFlush(s);
    if (fl != RDCUCL_OK) {
        return fl;
    }
    for (step = 0; step < 2; step++) {
        if (step == 0) {
            (void)RdcuScmdPreventAllow(cdb, 0);         /* Prevent 0: removal allowed */
        } else if (s->DevRmb) {
            (void)RdcuScmdStartStop(cdb, 0, 1, 0);      /* LoEj 1, Start 0: stop and eject */
        } else {
            break;
        }
        done = 0;
        st = MscCommand(s->Msc, s->Lun, cdb, 6, SCSI_DIR_NONE, 0, &done);
        if (st == MSC_OK) {
            continue;
        }
        if (st == MSC_FAILED && MscRequestSense(s->Msc, s->Lun, sense) == MSC_OK) {
            (void)UnitSign(s, sense, s->Msc->SenseLen);     /* a change it took counted */
            key = SenseKey(sense, s->Msc->SenseLen, &asc);
            if ((key == SENSE_ILLEGAL_REQUEST && s->Type != 0x05) ||
                (key == SENSE_NOT_READY && asc == 0x3A)) {
                continue;
            }
            RdcuClUtCopy(s->Sense, sense, 18);
            s->SenseValid = 1;
        }
        RdcuClUtLog(RDCUCL_UT_ERR, "msc %04x:%04x interface %u lun %u: the device refused the removal (%02x, %d)\n",
                    s->Msc->Vendor, s->Msc->Product, s->Msc->Iface, s->Lun, cdb[0], st);
        return (st == MSC_NODEV || st == MSC_KEPT || MscOff(s->Msc)) ? RDCUCL_E_GONE : RDCUCL_E_IO;
    }
    s->Ejected = 1;
    UnitLetGo(s);
    s->Accessed = 0;
    return RDCUCL_OK;
}

/* ------------------------------------------------------------------ */
/* Attach / detach                                                      */
/* ------------------------------------------------------------------ */

/* Spin up a LUN and make it a unit, which the host is told of */
static void MscAttachLun(MSC_DEV *m, UCHAR Lun)
{
    UCHAR cdb[12];
    UCHAR inq[36];
    UCHAR sense[18];
    UCHAR asc;
    ULONG done = 0;
    int st;
    int i;
    ULONG start;
    RDCUMS_UNIT *s;
    ULONG id = m->Identity ^ ((ULONG)Lun << 28);
    UCHAR ready = 0;
    UCHAR changed = 0;
    UCHAR nomedium = 0;

    RdcuClUtSet(cdb, 0, sizeof(cdb));
    (void)RdcuScmdInquiry(cdb, 0, 0, 36);      /* the standard data */
    st = MSC_ERROR;
    for (i = 0; i < 3 && st != MSC_OK; i++) {
        st = MscCommand(m, Lun, cdb, 6, SCSI_DIR_IN, 36, &done);
        if (st == MSC_NODEV || st == MSC_KEPT) {
            return;
        }
        if (st == MSC_FAILED) {
            MscRequestSense(m, Lun, sense);
        }
    }
    if (st != MSC_OK || done < 5) {
        RdcuClUtLog(RDCUCL_UT_ERR, "msc %04x:%04x interface %u lun %u: inquiry failed\n", m->Vendor, m->Product,
                    m->Iface, Lun);
        return;
    }
    RdcuClUtSet(inq, ' ', sizeof(inq));
    RdcuClUtCopy(inq, m->Buf, done > 36 ? 36 : done);
    if ((inq[0] & 0xE0) != 0 || (inq[0] & 0x1F) == 0x1F) {
        return;
    }

    /* wait up to 5 s for the unit to become ready; card readers without media stay not ready */
    start = RdcuClClockMs();
    for (;;) {
        (void)RdcuScmdTestUnitReady(cdb);  /* over INQUIRY's 6 bytes; the 6 past them still 0 */
        st = MscCommand(m, Lun, cdb, 6, SCSI_DIR_NONE, 0, &done);
        if (st == MSC_OK) {
            ready = 1;
            break;
        }
        if (st == MSC_NODEV || st == MSC_KEPT) {
            break;
        }
        if (st == MSC_FAILED) {
            if (MscRequestSense(m, Lun, sense) == MSC_OK && SenseKey(sense, m->SenseLen, &asc) == SENSE_NOT_READY &&
                (asc == 0x3A)) {
                nomedium = 1;       /* a card reader's empty slot (roadmap question 849) */
                break;
            }
        }
        if (RdcuClClockMs() - start > 5000) {
            break;
        }
        /* a sleep the detach cancels leaves the attach (record 0016, section 4) */
        if (RdcuClSleep(m->Host, 100) == RDCUCL_WAIT_CANCELLED) {
            MscSeen(m, RDCUCL_E_CANCELLED, TRUE);
            st = MSC_NODEV;
            break;
        }
    }
    if (st == MSC_NODEV || st == MSC_KEPT || MscOff(m)) {
        return;
    }

    s = &m->Units[Lun];
    RdcuClUtSet(s, 0, sizeof(*s));
    s->Msc = m;
    s->Lun = Lun;
    s->Identity = id;
    s->Ejected = 0;
    s->WriteProtect = 0;
    s->SenseValid = 0;
    s->MediaReady = ready;
    s->NoMedium = nomedium;
    SlotSetLast(s, 0, 0);
    s->BlockSize = 0;
    RdcuClUtCopy(s->Inquiry, inq, 36);
    s->DevRmb = (UCHAR)(inq[1] & 0x80);
    s->Inquiry[1] |= 0x80;
    s->Type = UnitDisk((UCHAR)(inq[0] & 0x1F)) ? 0 : (UCHAR)(inq[0] & 0x1F);
    s->Inquiry[0] = s->Type;

    /* a medium change reported while the protection is read: read it once
       more; the capacity is read after it, and attach gives the host the new
       medium itself; a second change leaves the protection unknown, and the
       medium is left for the media service to read again (below) */
    if (UnitDisk(s->Type) && SlotWriteProtect(s)) {
        changed = (UCHAR)(SlotWriteProtect(s) ? 1 : 0);
    }
    /* READ CAPACITY once more after a unit attention, and a medium whose
       capacity cannot be read is not ready, for the media service to read it
       again at its next sign (a departure from WINUSB 1.4, which left the medium
       ready with a capacity of 0, never read again; design record 0009,
       change S2) */
    if (ready) {
        SlotCapacity(s);
    }

    s->MediaGen++;
    s->PollGone = 0;
    s->PollMs = RdcuClClockMs();
    /* the medium there when the system is first shown the unit is no change
       to it (record 0022, section 4) */
    RdcuMsCwInit(&s->Watch, s->MediaGen);

    if (changed) {
        /* the medium changed twice while its protection was read (record 0009,
           change S3): read again at the media service's next pass, the
           change the core took counted, told at the unit's next request
           (record 0022, section 13) */
        s->Rescan = 1;
        s->MediaGen++;
    }
    if (MscOff(m)) {
        return;
    }
    s->Standing = 1;
    RdcuMsUnitArrived(m->Host, s);
}

/* The identity of the device whose descriptor is Dd: at the attach the
   device's, at a reset's restore the one now at the port */
static ULONG ReadIdentity(MSC_DEV *m, const UCHAR *dd)
{
    ULONG h = ((ULONG)RdcuClUtGet16(dd + 8) << 16) ^ RdcuClUtGet16(dd + 10) ^ ((ULONG)RdcuClUtGet16(dd + 12) << 8);
    UCHAR buf[64];
    ULONG got = 0;
    ULONG i;

    if (dd[16] != 0 && !MscOff(m) &&
        MscCtl(m, MSC_RT_STD_IN, 6, (USHORT)((MSC_DT_STRING << 8) | dd[16]), 0x0409, (USHORT)sizeof(buf), buf, 1000, &got, NULL) == RDCUCL_OK) {
        for (i = 2; i < got; i++) {
            h = (h << 5) ^ (h >> 27) ^ buf[i];
        }
    }
    return h & 0x0FFFFFFF;
}

/* The pipes closed: each drains first, every completion run (rdcuclle.h);
   a transfer the layer below keeps makes the instance dead */
static void MscClosePipes(MSC_DEV *m)
{
    if (m->In != NULL) {
        MscSeen(m, RdcuClPipeClose(m->In), FALSE);
        m->In = NULL;
    }
    if (m->Out != NULL) {
        MscSeen(m, RdcuClPipeClose(m->Out), FALSE);
        m->Out = NULL;
    }
    if (m->Intr != NULL) {
        MscSeen(m, RdcuClPipeClose(m->Intr), FALSE);
        m->Intr = NULL;
    }
}

static RDCUCL_STATUS MscOpen(MSC_DEV *m, const UCHAR *Ep, ULONG MaxLength, RDCUCL_PIPE **Pipe)
{
    RDCUCL_PIPE_CAPS caps;

    caps.Transfers = 1;
    caps.MaxLength = MaxLength;
    caps.MaxPackets = 0;
    caps.Interval = 0;
    return RdcuClPipeOpen(m->Dev, Ep, &caps, Pipe);
}

static RDCUCL_STATUS BotCbiSetup(MSC_DEV *m, const UCHAR *If, const UCHAR *End)
{
    const UCHAR *ep = If;
    const UCHAR *epIn = NULL;
    const UCHAR *epOut = NULL;
    const UCHAR *epInt = NULL;
    RDCUCL_STATUS r;

    while ((ep = RdcuClUtFindDesc(ep, End, MSC_DT_ENDPOINT)) != NULL) {
        UCHAR type = (UCHAR)(ep[3] & 3);
        if (type == MSC_EP_BULK && (ep[2] & 0x80) && epIn == NULL) {
            epIn = ep;
        } else if (type == MSC_EP_BULK && !(ep[2] & 0x80) && epOut == NULL) {
            epOut = ep;
        } else if (type == MSC_EP_INTERRUPT && (ep[2] & 0x80) && epInt == NULL) {
            epInt = ep;
        }
    }
    if (epIn == NULL || epOut == NULL) {
        return RDCUCL_E_PARAM;
    }
    r = MscOpen(m, epIn, MSC_PIPE_MAX, &m->In);
    if (r == RDCUCL_OK) {
        r = MscOpen(m, epOut, MSC_PIPE_MAX, &m->Out);
    }
    if (r == RDCUCL_OK && m->Proto == MSC_PROTO_CBI_INT && epInt != NULL) {
        r = MscOpen(m, epInt, MSC_INT_MAX, &m->Intr);
    }
    return r;
}

/* The interface's descriptor at its alternate in the configuration */
static const UCHAR *MscFindIf(const RDCUCL_DEV_INFO *Info, ULONG Ifn, ULONG Alt)
{
    const UCHAR *end = Info->Config + Info->ConfigLength;
    const UCHAR *d;

    if (Info->Config == NULL || Info->ConfigLength < 9 || Info->Config[0] < 2 || Info->Config[0] > Info->ConfigLength) {
        return NULL;
    }
    for (d = Info->Config; d != NULL; d = RdcuClUtNextDesc(d, end)) {
        if (d[0] >= 9 && d[1] == MSC_DT_INTERFACE && d[2] == Ifn && d[3] == Alt) {
            return d;
        }
    }
    return NULL;
}

/* Every unit's host told it leaves (RdcuMsUnitLeft), the queue's requests
   answered NO_DEVICE, the pipes closed; the memory freed unless a transfer
   of it is kept (record 0016, section 4) */
static void MscFree(MSC_DEV *m)
{
    RDCUMS_REQ *r;
    int i;

    MscClosePipes(m);
    for (i = 0; i < MSC_MAX_LUNS; i++) {
        if (m->Units[i].Standing) {
            RdcuMsUnitLeft(m->Host, &m->Units[i]);
            m->Units[i].Standing = 0;
        }
    }
    while ((r = MscDequeue(m)) != NULL) {
        r->Transferred = 0;
        r->SenseLength = 0;
        r->ScsiStatus = SCSIST_GOOD;
        r->Status = RDCUMS_S_NO_DEVICE;
        r->Complete(r);
    }
    if (m->Kept) {
        return;
    }
    RdcuClMemFree(m->Cbw);
    RdcuClMemFree(m->Buf);
    RdcuClMemFree(m);
}

/* The storage class's attach (rdcuclen.h): every logical unit made a unit
   and its host told (RdcuMsUnitArrived) */
static RDCUCL_STATUS MsClAttach(RDCUCL_HOST *Host, RDCUCL_DEV *Dev, ULONG Ifn, RDCUCL_INST **Inst)
{
    MSC_DEV *m;
    RDCUCL_DEV_INFO info;
    const UCHAR *If;
    const UCHAR *End;
    UCHAR proto;
    ULONG kb = 0;
    UCHAR lun;
    RDCUCL_STATUS r = RDCUCL_E_PARAM;
    RDCUCL_TOKEN tok;

    *Inst = NULL;
    if (RdcuClDevInfo(Dev, &info) != RDCUCL_OK || (If = MscFindIf(&info, Ifn, 0)) == NULL) {
        return RDCUCL_E_PARAM;
    }
    End = info.Config + info.ConfigLength;
    proto = If[7];
    if (proto != MSC_PROTO_BOT && proto != MSC_PROTO_CBI && proto != MSC_PROTO_CBI_INT) {
        RdcuClUtLog(RDCUCL_UT_INFO, "msc %04x:%04x interface %u: mass storage protocol %02x not supported\n",
                    RdcuClUtGet16(info.Device + 8), RdcuClUtGet16(info.Device + 10), If[2], proto);
        return RDCUCL_E_PARAM;
    }
    m = (MSC_DEV *)RdcuClMemAlloc(sizeof(MSC_DEV));
    if (m == NULL) {
        return RDCUCL_E_NOMEM;
    }
    RdcuClUtSet(m->Units, 0, sizeof(m->Units));
    m->Host = Host;
    m->Dev = Dev;
    m->Iface = If[2];
    m->SubClass = If[6];
    m->Proto = proto;
    RdcuClUtCopy(m->DevDesc, info.Device, 18);
    m->Vendor = RdcuClUtGet16(info.Device + 8);
    m->Product = RdcuClUtGet16(info.Device + 10);
    m->StageMs = MSC_STAGE_MS;
    RdcuClSyncInit(&m->Sync, Host, MSC_PIPE_MAX);
    RdcuClSyncInit(&m->SyncInt, Host, MSC_INT_MAX);
    m->Cbw = (UCHAR *)RdcuClMemAlloc(64);
    m->Buf = (UCHAR *)RdcuClMemAlloc(MSC_BUF_SIZE);
    if (m->Cbw == NULL || m->Buf == NULL) {
        RdcuClMemFree(m->Cbw);
        RdcuClMemFree(m->Buf);
        RdcuClMemFree(m);
        return RDCUCL_E_NOMEM;
    }
    m->Alt = If[3];

    r = BotCbiSetup(m, If, End);
    if (r != RDCUCL_OK) {
        MscFree(m);
        return r;
    }
    m->CdbPad12 = (UCHAR)(m->SubClass == 0x02 || m->SubClass == 0x04 || m->SubClass == 0x05 ||
                          m->Proto != MSC_PROTO_BOT);

    if (RdcuClConfigGet(Host, MSC_SET_MAXKB, &kb) != RDCUCL_OK) {
        kb = 0;
    }
    if (kb != 0) {
        m->MaxXfer = kb * 1024;
    } else if (info.Speed == RDCUCL_SPEED_SUPER) {
        m->MaxXfer = 0x100000;
    } else if (info.Speed == RDCUCL_SPEED_HIGH) {
        m->MaxXfer = 240 * 512;
    } else {
        m->MaxXfer = 0x10000;
    }
    if (m->MaxXfer < 0x1000) {
        m->MaxXfer = 0x1000;
    }

    m->MaxLun = 0;
    if (m->Proto == MSC_PROTO_BOT) {
        UCHAR maxlun = 0;
        ULONG got = 0;
        r = MscCtl(m, MSC_RT_CLASS_IN, 0xFE, 0, m->Iface, 1, &maxlun, 1000, &got, NULL);
        if (r == RDCUCL_OK && got == 1 && maxlun < 16) {
            m->MaxLun = maxlun;
        }
    }
    m->Identity = ReadIdentity(m, m->DevDesc);
    RdcuClUtLog(RDCUCL_UT_INFO, "msc %04x:%04x interface %u: mass storage, subclass %02x protocol %02x, %u LUN(s), %u KB per command\n",
                m->Vendor, m->Product, m->Iface, m->SubClass, m->Proto, m->MaxLun + 1, m->MaxXfer / 1024);

    for (lun = 0; lun <= m->MaxLun && !MscOff(m); lun++) {
        MscAttachLun(m, lun);
    }
    /* the detach begun, or a transfer kept, during the units' probe: the
       attach fails, the units already shown leaving again (record 0016,
       section 4) */
    tok = RdcuClLock(Host);
    r = m->Kept ? RDCUCL_E_FAILED : m->Gone ? RDCUCL_E_GONE : RDCUCL_OK;
    RdcuClUnlock(Host, tok);
    if (r != RDCUCL_OK) {
        MscFree(m);
        return r;
    }
    *Inst = m;
    return RDCUCL_OK;
}

/* Work, no lock held on entry. Arm the device gate once after side
   retirement has accounted for every prior owner on this interface. */
BOOLEAN RdcuMsStartQualification(RDCUMS_INST *m, ULONG Generation,
                                 void (*Released)(RDCUMS_INST *, ULONG))
{
    RDCUCL_TOKEN tok;
    BOOLEAN armed = FALSE;

    if (m == NULL || Generation == 0 || Released == NULL) {
        return FALSE;
    }
    tok = RdcuClLock(m->Host);
    if (!m->Gone && !m->Kept && !m->Resetting && m->QualifyGeneration == 0) {
        m->QualifyGeneration = Generation;
        m->QualifyRound = 0;
        m->QualifyFailed = FALSE;
        m->Qualified = Released;
        RdcuClWakeWork(m->Host);
        armed = TRUE;
    }
    RdcuClUnlock(m->Host, tok);
    return armed;
}

#define MSC_QUAL_FAILED 0
#define MSC_QUAL_RETRY  1
#define MSC_QUAL_READY  2

/* Serialized work, no lock held. The native reset must prove both
   task accounting and the restore, independently of probe results. */
static BOOLEAN MscQualifyTransport(MSC_DEV *m, ULONG gen)
{
    RDCUCL_TOKEN tok;
    BOOLEAN proved;

    if (m->Proto == MSC_PROTO_UAS) {
        return (BOOLEAN)(m->Xport.Qualification != NULL &&
                         m->Xport.Qualification(m->Xport.Context, gen, FALSE));
    }
    if (m->Proto != MSC_PROTO_BOT && m->Proto != MSC_PROTO_CBI_INT) {
        return FALSE;   /* no reset completion to prove on interrupt-free CBI */
    }
    tok = RdcuClLock(m->Host);
    if (m->Gone || m->Kept || m->Resetting || m->InCmd != 0) {
        RdcuClUnlock(m->Host, tok);
        return FALSE;
    }
    m->InCmd++;
    m->CmdGen = m->ResetGen;
    RdcuClUnlock(m->Host, tok);
    m->NativeTimed = TRUE;
    m->NativeRecovering = TRUE;
    m->NativeResetProved = FALSE;
    m->NativeDrainFailed = FALSE;
    m->NativeUntil = RdcuClClockMs() + 10000UL;
    if (m->Proto == MSC_PROTO_BOT) {
        BotResetRecovery(m);
    } else {
        (void)CbiResetRecovery(m);
    }
    m->NativeTimed = FALSE;
    m->NativeRecovering = FALSE;
    tok = RdcuClLock(m->Host);
    proved = (BOOLEAN)(m->NativeResetProved && m->CmdGen == m->ResetGen &&
                       !m->Gone && !m->Kept && !m->Resetting);
    m->InCmd--;
    RdcuClUnlock(m->Host, tok);
    return proved;
}

/* Serialized work, no lock held on entry. A peer reset changes the
   generation even when its restoration finishes successfully. */
static BOOLEAN MscQualifyCurrent(MSC_DEV *m, ULONG gen, ULONG until)
{
    RDCUCL_TOKEN tok = RdcuClLock(m->Host);
    BOOLEAN current = (BOOLEAN)(!m->Gone && !m->Kept && !m->Resetting &&
        m->QualifyGeneration == gen && m->ResetGen == m->QualifyResetGen &&
        RDCUST_LEFT(RdcuClClockMs(), until) > 0);

    RdcuClUnlock(m->Host, tok);
    return current;
}

/* Serialized work, no lock held. A reset can leave a unit attention
   pending even when the device is ready. Consume it once per probe
   before using a scheduled round. The same generation and time limit
   apply to both sends (record 0079, section 9.3). */
static int MscQualifyCommand(RDCUMS_UNIT *s, UCHAR *cdb, UCHAR cdbLen,
                             ULONG length, ULONG *got)
{
    MSC_DEV *m = s->Msc;
    UCHAR sense[18];
    RDCU_SCMD_SENSE d;
    int attempt;
    int st;

    for (attempt = 0; attempt < 2; attempt++) {
        if (s->MediaGen != s->QualifyMediaGen ||
            !MscQualifyCurrent(m, m->ProbeGeneration, m->ProbeUntil)) {
            return MSC_QUAL_FAILED;
        }
        st = MscCommand(m, s->Lun, cdb, cdbLen, (UCHAR)(length != 0 ? SCSI_DIR_IN : SCSI_DIR_NONE),
                        length, got);
        if (s->MediaGen != s->QualifyMediaGen ||
            !MscQualifyCurrent(m, m->ProbeGeneration, m->ProbeUntil)) {
            return MSC_QUAL_FAILED;
        }
        if (st == MSC_OK) {
            return MSC_QUAL_READY;
        }
        if (st != MSC_FAILED || MscRequestSense(m, s->Lun, sense) != MSC_OK ||
            !MscQualifyCurrent(m, m->ProbeGeneration, m->ProbeUntil) ||
            !MscCurrentSense(sense, m->SenseLen, &d)) {
            return MSC_QUAL_FAILED;
        }
        if (d.Key == SENSE_UNIT_ATTENTION && d.Asc == 0x29) {
            continue;
        }
        if (d.Key == SENSE_NOT_READY && d.Asc == 0x04 &&
            (d.Ascq == 0x01 || d.Ascq == 0x07 || d.Ascq == 0x04)) {
            return MSC_QUAL_RETRY;
        }
        (void)UnitSign(s, sense, m->SenseLen);
        return MSC_QUAL_FAILED;
    }
    return MSC_QUAL_RETRY;
}

/* Serialized work, no lock held. Probe fixed media against the last
   published capacity. Removable media with no positive identity
   cannot be qualified by an equal capacity. */
static int MscQualifyUnit(RDCUMS_UNIT *s)
{
    MSC_DEV *m = s->Msc;
    UCHAR cdb[16];
    ULONG got;
    ULONG low;
    ULONG high = 0;
    ULONG block;
    int result;

    if (s->DevRmb || !s->MediaReady || s->Rescan || s->Ejected) {
        return MSC_QUAL_FAILED;
    }
    (void)RdcuScmdTestUnitReady(cdb);
    result = MscQualifyCommand(s, cdb, 6, 0, &got);
    if (result != MSC_QUAL_READY || (!UnitDisk(s->Type) && s->Type != 5)) {
        return result;
    }
    (void)RdcuScmdReadCapacity10(cdb);
    result = MscQualifyCommand(s, cdb, 10, 8, &got);
    if (result != MSC_QUAL_READY || got < 8) {
        return result == MSC_QUAL_RETRY ? result : MSC_QUAL_FAILED;
    }
    low = RdcuClUtGetBe32(m->Buf);
    block = RdcuClUtGetBe32(m->Buf + 4);
    if (low == 0xFFFFFFFFUL) {
        (void)RdcuScmdReadCapacity16(cdb, 32);
        result = MscQualifyCommand(s, cdb, 16, 32, &got);
        if (result != MSC_QUAL_READY || got < 12) {
            return result == MSC_QUAL_RETRY ? result : MSC_QUAL_FAILED;
        }
        high = RdcuClUtGetBe32(m->Buf);
        low = RdcuClUtGetBe32(m->Buf + 4);
        block = RdcuClUtGetBe32(m->Buf + 8);
    }
    return (low == s->LastLbaLow && high == s->LastLbaHigh &&
            block == s->BlockSize) ? MSC_QUAL_READY : MSC_QUAL_FAILED;
}

/* Serialized work, no lock held on entry. Schedule offsets are from
   transport proof, never from the IOP or the last probe's completion. */
static ULONG MscQualifyWork(MSC_DEV *m, ULONG gen, ULONG *NotBefore)
{
    static const ULONG offset[] = { 0, 1000, 5000, 15000, 30000, 60000 };
    const ULONG rounds = sizeof(offset) / sizeof(offset[0]);
    RDCUCL_TOKEN tok;
    ULONG now;
    ULONG due;
    ULONG end;
    ULONG roundUntil;
    void (*released)(RDCUMS_INST *, ULONG);
    int i;
    int result = MSC_QUAL_READY;
    BOOLEAN current;

    if (m->QualifyFailed || MscOff(m)) {
        return RDCUCL_WORK_IDLE;
    }
    if (m->QualifyRound == 0) {
        tok = RdcuClLock(m->Host);
        m->QualifyResetGen = m->ResetGen;
        RdcuClUnlock(m->Host, tok);
        for (i = 0; i < MSC_MAX_LUNS; i++) {
            m->Units[i].QualifyMediaGen = m->Units[i].MediaGen;
        }
        if (!MscQualifyTransport(m, gen)) {
            m->QualifyFailed = TRUE;
            return RDCUCL_WORK_IDLE;
        }
        m->QualifyStart = RdcuClClockMs();
        m->QualifyRound = 1;
    }
    now = RdcuClClockMs();
    due = m->QualifyStart + offset[m->QualifyRound - 1];
    end = m->QualifyStart + 65000UL;
    if (!MscQualifyCurrent(m, gen, end)) {
        m->QualifyFailed = TRUE;
        return RDCUCL_WORK_IDLE;
    }
    if (RDCUST_LEFT(now, due) > 0) {
        *NotBefore = due;
        return RDCUCL_WORK_PASS_DONE;
    }
    m->ProbeGeneration = gen;
    roundUntil = RDCUST_LEFT(now, end) < 5000 ? end : now + 5000UL;
    m->ProbeUntil = roundUntil;
    m->StageMs = 5000UL;
    for (i = 0; i < MSC_MAX_LUNS && result == MSC_QUAL_READY; i++) {
        if (m->Units[i].Standing) {
            result = MscQualifyUnit(&m->Units[i]);
        }
    }
    m->ProbeGeneration = 0;
    m->ProbeUntil = 0;
    m->StageMs = MSC_STAGE_MS;
    now = RdcuClClockMs();
    for (i = 0; i < MSC_MAX_LUNS; i++) {
        if (m->Units[i].MediaGen != m->Units[i].QualifyMediaGen) {
            result = MSC_QUAL_FAILED;
        }
    }
    if (result == MSC_QUAL_RETRY && MscQualifyCurrent(m, gen, end)) {
        while (m->QualifyRound < rounds) {
            due = m->QualifyStart + offset[m->QualifyRound++];
            if (RDCUST_LEFT(now, due) >= 0) {
                *NotBefore = due;
                return RDCUCL_WORK_PASS_DONE;
            }
        }
    } else if (result == MSC_QUAL_READY &&
               MscQualifyCurrent(m, gen, roundUntil) &&
               (m->Proto != MSC_PROTO_UAS ||
                m->Xport.Qualification(m->Xport.Context, gen, TRUE))) {
        tok = RdcuClLock(m->Host);
        current = (BOOLEAN)(!m->Gone && !m->Kept && !m->Resetting &&
                  m->ResetGen == m->QualifyResetGen && m->QualifyGeneration == gen);
        released = m->Qualified;
        if (current) {
            m->QualifyGeneration = 0;
        }
        RdcuClUnlock(m->Host, tok);
        if (current) {
            released(m, gen);
            return RDCUCL_WORK_IDLE;
        }
    }
    m->QualifyFailed = TRUE;
    return RDCUCL_WORK_IDLE;
}

/* The work entry (rdcuclen.h): the queued requests (RdcuMsSubmit), each
   completed once it has run; then the media work of each unit whose host
   asked for it here (RDCUMS_POLL_WORK), and the next poll's time (roadmap
   question 509) */
static ULONG MsWorkPass(RDCUCL_INST *m, ULONG *NotBefore, BOOLEAN Bounded)
{
    RDCUMS_REQ *r;
    BOOLEAN timed = FALSE;
    ULONG next = 0;
    ULONG gen;
    RDCUCL_TOKEN tok;
    int i;

    while ((r = MscDequeue(m)) != NULL) {
        UnitRun(m, r);
        r->Complete(r);
        if (Bounded) {
            break;
        }
    }
    tok = RdcuClLock(m->Host);
    gen = m->QualifyGeneration;
    RdcuClUnlock(m->Host, tok);
    if (gen != 0) {
        return MscQualifyWork(m, gen, NotBefore);
    }
    for (i = 0; i < MSC_MAX_LUNS; i++) {
        RDCUMS_UNIT *s = &m->Units[i];
        ULONG due;
        if (!s->Standing || !(s->PollFlags & RDCUMS_POLL_WORK)) {
            continue;
        }
        RdcuMsUnitWork(s);
        if (s->PollEvery == 0 || !s->DevRmb || !UnitDisk(s->Type)) {
            continue;
        }
        due = s->PollMs + s->PollEvery;
        if (!timed || (LONG)(due - next) < 0) {
            next = due;
            timed = TRUE;
        }
    }
    if (timed && !MscOff(m)) {
        *NotBefore = next;
        return RDCUCL_WORK_PASS_DONE;
    }
    return RDCUCL_WORK_IDLE;
}

/* Work, no lock held. Polling and qualification share the command
   state with queued worker requests, so the gate covers the whole pass. */
static ULONG MsClWork(RDCUCL_INST *m, ULONG *NotBefore)
{
    RDCUCL_TOKEN tok;
    ULONG result;
    int i;

    if (m->Xport.Submit == NULL) {
        return MsWorkPass(m, NotBefore, FALSE);
    }
    tok = RdcuClLock(m->Host);
    if (m->Attaching || MscCommandOwned(m)) {
        m->WorkerWaiting = TRUE;
        RdcuClUnlock(m->Host, tok);
        return RDCUCL_WORK_IDLE;
    }
    m->WorkerWaiting = FALSE;
    for (i = 0; i < MSC_MAX_LUNS; i++) {
        m->Units[i].CommandOwner = MSC_COMMAND_WORKER;
    }
    RdcuClUnlock(m->Host, tok);
    result = MsWorkPass(m, NotBefore, TRUE);
    tok = RdcuClLock(m->Host);
    for (i = 0; i < MSC_MAX_LUNS; i++) {
        m->Units[i].CommandOwner = MSC_COMMAND_IDLE;
    }
    if (m->QHead != NULL) {
        ULONG due = RdcuClClockMs() + MSC_WORK_REST_MS;

        if (result == RDCUCL_WORK_IDLE || RDCUST_LEFT(due, *NotBefore) > 0) {
            *NotBefore = due;
            result = RDCUCL_WORK_PASS_DONE;
        }
    }
    RdcuClUnlock(m->Host, tok);
    return result;
}

/* A device reset (record 0008, section 3.8; record 0016, sections 4 and
   19): the instance gated and its pipes closed; the logical units and their
   media kept. A reset runs from a work entry or beside one (rdcuclen.h):
   the gate is read under the lock. The reset itself leaves queued
   requests with their original medium stamps. At the end of the reset,
   MediaGen advances for each removable unit. The medium watch answers
   stale queued media requests with UNIT ATTENTION
   (sense key 06h, ASC 28h). A command in hand has its transfer cancelled,
   so that its wait ends, and sends nothing more, the reset's number
   changed. On a host with threads it then leaves the pipes,
   waited for up to MSC_RESET_WAIT_MS before they close; on one with no
   thread it is parked beneath this call and leaves after it, touching no
   pipe. */
static void MsClResetBegin(RDCUCL_INST *m)
{
    RDCUCL_TOKEN tok = RdcuClLock(m->Host);
    BOOLEAN busy;
    ULONG waited;

    m->Resetting = 1;
    m->ResetGen++;
    busy = (BOOLEAN)(m->InCmd != 0);
    RdcuClUnlock(m->Host, tok);
    if (busy) {
        MscCancel(m, m->In);
        MscCancel(m, m->Out);
        MscCancel(m, m->Intr);
    }
    for (waited = 0; busy && waited < MSC_RESET_WAIT_MS; waited += 10) {
        if (RdcuClSleep(m->Host, 10) != RDCUCL_WAIT_ELAPSED) {
            break;
        }
        tok = RdcuClLock(m->Host);
        busy = (BOOLEAN)(m->InCmd != 0);
        RdcuClUnlock(m->Host, tok);
    }
    MscClosePipes(m);
}

static RDCUCL_STATUS MsClResetRestore(RDCUCL_INST *m)
{
    RDCUCL_DEV_INFO info;
    const UCHAR *d;
    RDCUCL_STATUS r;

    if (m->Kept) return RDCUCL_E_KEPT;
    if (m->Gone || !m->Resetting) return RDCUCL_E_GONE;
    if (RdcuClDevInfo(m->Dev, &info) != RDCUCL_OK) return RDCUCL_E_GONE;
    if (ReadIdentity(m, info.Device) != m->Identity) return RDCUCL_E_GONE;
    d = MscFindIf(&info, m->Iface, m->Alt);
    if (d == NULL || d[5] != MSC_CLASS_MSC || d[6] != m->SubClass || d[7] != m->Proto) return RDCUCL_E_GONE;
    if (m->Alt != 0) {
        r = RdcuClIfSelect(m->Dev, m->Iface, m->Alt);
        if (r != RDCUCL_OK) return MscSeen(m, r, FALSE);
    }
    return MscSeen(m, BotCbiSetup(m, d, info.Config + info.ConfigLength), FALSE);
}

static void MsClResetEnd(RDCUCL_INST *m, RDCUCL_STATUS Result)
{
    RDCUCL_TOKEN tok;
    int i;

    /* every reset's end, done or failed, a change of each unit whose medium
       is removable: a card may have been exchanged while the reader reset
       (record 0022, sections 2 and 13; roadmap question 451) */
    for (i = 0; i < MSC_MAX_LUNS; i++) {
        if (m->Units[i].DevRmb) {
            UnitChanged(&m->Units[i]);
        }
    }
    if (Result != RDCUCL_OK) {
        MscClosePipes(m);
        return;
    }
    m->Recover = 0;
    tok = RdcuClLock(m->Host);
    m->Resetting = 0;
    RdcuClWakeWork(m->Host);
    RdcuClUnlock(m->Host, tok);
}

/* The storage class's detach (rdcuclen.h): every unit's host told
   (RdcuMsUnitLeft) before its memory goes; no Deferred to wait for, and
   the pipes' closes run every completion before they return */
static void MsClDetach(RDCUCL_INST *m)
{
    RDCUCL_TOKEN tok = RdcuClLock(m->Host);

    m->Gone = 1;
    RdcuClUnlock(m->Host, tok);
    MscFree(m);
}

/* The attach over a host's transport (design record 0047, section 4), from
   inside the Attach of the host's own class table: no pipe opened and no
   descriptor read; the units the transport's list, each attached by
   MscAttachLun as a Bulk-Only unit is, its number its place; the largest
   command the transport's; the detach begun or a transfer kept during the
   units' probe failing the attach as MsClAttach's does. */
RDCUCL_STATUS RdcuMsAttachOver(RDCUCL_HOST *Host, const RDCUMS_XPORT *Xport, RDCUMS_INST **Inst)
{
    MSC_DEV *m;
    UCHAR lun;
    RDCUCL_STATUS r;
    RDCUCL_TOKEN tok;

    if (Inst == NULL) {
        return RDCUCL_E_PARAM;
    }
    *Inst = NULL;
    if (Host == NULL || Xport == NULL || Xport->Command == NULL || Xport->Units > RDCUMS_XPORT_UNITS ||
        Xport->MaxXfer == 0) {
        return RDCUCL_E_PARAM;
    }
    m = (MSC_DEV *)RdcuClMemAlloc(sizeof(MSC_DEV));
    if (m == NULL) {
        return RDCUCL_E_NOMEM;
    }
    RdcuClUtSet(m, 0, sizeof(MSC_DEV));
    m->Host = Host;
    m->Proto = MSC_PROTO_UAS;
    m->SubClass = 0x06;
    m->Xport = *Xport;
    m->Attaching = TRUE;
    m->Vendor = Xport->Vendor;
    m->Product = Xport->Product;
    m->StageMs = MSC_STAGE_MS;
    m->MaxXfer = Xport->MaxXfer;
    m->MaxLun = (UCHAR)(Xport->Units != 0 ? Xport->Units - 1 : 0);
    m->Buf = (UCHAR *)RdcuClMemAlloc(MSC_BUF_SIZE);
    if (m->Buf == NULL) {
        RdcuClMemFree(m);
        return RDCUCL_E_NOMEM;
    }
    RdcuClUtLog(RDCUCL_UT_INFO, "msc %04x:%04x: mass storage over the host's engine, %u unit(s), %u KB per command\n",
                m->Vendor, m->Product, Xport->Units, m->MaxXfer / 1024);
    for (lun = 0; lun < Xport->Units && !MscOff(m); lun++) {
        MscAttachLun(m, lun);
    }
    tok = RdcuClLock(Host);
    r = m->Kept ? RDCUCL_E_FAILED : m->Gone ? RDCUCL_E_GONE : RDCUCL_OK;
    if (r == RDCUCL_OK) {
        *Inst = m;
        m->Attaching = FALSE;
        if (m->WorkerWaiting) {
            m->WorkerWaiting = FALSE;
            RdcuClWakeWork(Host);
        }
    }
    RdcuClUnlock(Host, tok);
    if (r != RDCUCL_OK) {
        MscFree(m);
        return r;
    }
    return RDCUCL_OK;
}

/* The setting, by its place (MSC_SET_*): read as RdcuClConfigGet gives it,
   the whole range, the core keeping its own floor of 4 KB */
static const RDCUCL_SETTING RdcuMsSettings[1] = {
    { "RdcUsbStorageMaxTransferKB", 0, 0, 0xFFFFFFFFUL }
};

static const RDCUCL_MATCH RdcuMsMatch[1] = {
    { RDCUCL_MATCH_CLASS, MSC_CLASS_MSC, 0, 0, 0, 0, 0 }
};

void RdcuMsSetControlEx(RDCUMS_UNIT *Unit, RDCUMS_CONTROL_EX Control)
{
    MSC_DEV *m = Unit->Msc;

    if (m->Proto == MSC_PROTO_CBI || m->Proto == MSC_PROTO_CBI_INT) {
        m->ControlEx = Control;
    }
}

/* The class table (rdcuclen.h): every mass storage interface, an instance each */
const RDCUCL_CLASS RdcuMsClass = {
    RDCUCL_CONTRACT_VERSION, "storage", RdcuMsMatch, 1, RdcuMsSettings, 1,
    MsClAttach, MsClDetach, MsClWork, NULL,
    MsClResetBegin, MsClResetRestore, MsClResetEnd, NULL, NULL
};

/* ------------------------------------------------------------------ */
/* Virtual target attach / detach                                       */
/* ------------------------------------------------------------------ */

/* A target unit's instance (design record 0022, section 14; rdcumsun.h):
   WINUSB 1.4's MscVirtAttach, with no slot, no stand-in device and no
   usbtree number; the unit made as an interface's logical unit 0 is
   (MscAttachLun), its host told, and none made when the module's INQUIRY
   fails. The largest command is the core's own, 64 KB, where WINUSB 1.4's
   was sixteen of its buffers */
RDCUMS_UNIT *RdcuMsTargetAttach(RDCUCL_HOST *Host, const char *Name, ULONG Identity, ULONG MaxXfer,
                                const RDCUMS_TARGET_OPS *Ops, void *Ctx)
{
    MSC_DEV *m;
    int i;

    if (Host == NULL || Ops == NULL || Ops->Command == NULL) {
        return NULL;
    }
    m = (MSC_DEV *)RdcuClMemAlloc(sizeof(MSC_DEV));
    if (m == NULL) {
        return NULL;
    }
    m->Buf = (UCHAR *)RdcuClMemAlloc(MSC_BUF_SIZE);
    if (m->Buf == NULL) {
        RdcuClMemFree(m);
        return NULL;
    }
    m->Host = Host;
    m->Proto = MSC_PROTO_VIRT;
    m->VOps = Ops;
    m->VCtx = Ctx;
    m->StageMs = MSC_STAGE_MS;
    m->Identity = Identity & 0x0FFFFFFF;
    m->MaxXfer = MaxXfer ? MaxXfer : 0x10000;
    if (m->MaxXfer > MSC_CMD_MAX) {
        m->MaxXfer = MSC_CMD_MAX;
    }
    for (i = 0; Name != NULL && i < (int)sizeof(m->VName) - 1 && Name[i]; i++) {
        m->VName[i] = Name[i];
    }
    RdcuClUtLog(RDCUCL_UT_INFO, "%s: block device\n", m->VName);
    MscAttachLun(m, 0);
    if (!m->Units[0].Standing) {
        MscFree(m);
        return NULL;
    }
    return &m->Units[0];
}

/* WINUSB 1.4's MscVirtDetach: the slots' part is the slot layer's, told by
   the unit's leaving (MscFree) */
void RdcuMsTargetDetach(RDCUMS_UNIT *s)
{
    MSC_DEV *m;
    RDCUCL_TOKEN tok;

    if (s == NULL || s->Msc == NULL) {
        return;
    }
    m = s->Msc;
    tok = RdcuClLock(m->Host);
    m->Gone = 1;
    RdcuClUnlock(m->Host, tok);
    MscFree(m);
}

/* WINUSB 1.4's MscVirtMediaChange: the medium not ready, its sense dropped
   and the unit shown again, as there; the generation moved always, where
   WINUSB 1.4 set the slot's attention only when it might be mounted and
   the slots were frozen (design record 0022, section 2.2), and the medium
   read again by the media work in place of READ CAPACITY at once */
void RdcuMsTargetChanged(RDCUMS_UNIT *s)
{
    if (s == NULL || s->Msc == NULL || !s->Standing) {
        return;
    }
    s->MediaReady = 0;
    s->SenseValid = 0;
    s->Ejected = 0;
    s->PollGone = 0;
    UnitChanged(s);
    RdcuClWakeWork(s->Msc->Host);
}

/* The target's queue and media work, from its module's work entry
   (roadmap question 996) */
ULONG RdcuMsTargetWork(RDCUMS_UNIT *s, ULONG *NotBefore)
{
    if (s == NULL || s->Msc == NULL) {
        return RDCUCL_WORK_IDLE;
    }
    return MsClWork(s->Msc, NotBefore);
}
