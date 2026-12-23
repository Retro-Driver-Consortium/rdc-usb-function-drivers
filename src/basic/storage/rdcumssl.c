/*
 * rdcumssl.c (WINUSB 1.4's usbmsc.c) - the slot layer: the removable disk slots presented to
 * the operating system as SCSI targets, made of the storage unit core's calls (rdcumsun.h).
 *
 * Its interface is rdcumssc.h, as it was before the split: SCSI_REQ,
 * SCSI_SLOT_INFO, the UsbScsi* entries, OsScsiMediaChange and the storage
 * class's entries MscAttach, MscDetach and MscService, which a host of the
 * interim seam registers, made since design record 0016's step 6 by the
 * glue, rdcumssg.c, with this layer's calls around the unit core's (section
 * 18). One executor for the image enters it (design record 0016, section
 * 5, question 307): on the seam, its worker; its queue is taken under the
 * host's hooks, RdcuMsSlLock and RdcuMsSlUnlock.
 */

/*
 * Changed on arrival in rdc-usb-function-drivers: the slots from src/usbmsc.c in the
 * WINUSB 1.4 NT-line snapshot as it stood at 1.3 (design record 0016, section 6, step 5; section 18): the
 * table of targets and its reuse by identity, the placeholder medium of NT
 * 3.x and 4.0, Windows 2000 / XP's fixed-medium mode, the partition count
 * and disk signature, the answers of an empty slot, the snapshot, the
 * request queue and the service. Every line of the source is placed by
 * scripts/arrival/storage-ranges.json, here or in rdcumsco.c, with the
 * edits that make a slot reach its unit through rdcumsun.h; the unchanged
 * file is candidate/usbnt/storage/usbmsc.c.
 *
 * What a slot held of its logical unit (its medium, protection, capacity,
 * kept sense and pending attention, whether it was made ready for removal)
 * is the unit's; a slot holds the unit, what the system was shown (its
 * type, the fixed medium, the partitions, the placeholder), its own sense
 * data while it is empty and what it keeps of an earlier device (identity,
 * the medium possibly mounted). The notices of the unit core mark a slot;
 * what needs a command, the partition count, is made after the core's call
 * returns: at the end of the attach for each unit in the order it arrived,
 * at the end of each unit's media work, so that the requests sent and the
 * system's notices keep WINUSB 1.4's order for each slot.
 *
 * Changed for the CD class's late load (design record 0029, section 11.3,
 * roadmap task 5.11): a host may split the slots (UsbScsiSplitSlots, the
 * side for NT 3.1 to 4.0 alone); the targets past the disk slots
 * (UsbScsiDiskSlotCount) are then slots for the units that are not disks,
 * which never take a disk slot. A disk slot that is empty answers as a removable
 * disk and is claimed by the disk class at its scan, so a unit of another
 * kind there would share its target with the disk class's device; a slot for
 * other units that has never held one answers that no unit is there
 * (peripheral qualifier 3, type 1Fh), so no class claims it, and keeps the
 * type of its first unit from then on. WINUSB 1.4 put a unit of any kind in
 * the first free slot and, after the first inquiry, no unit but a disk in a
 * slot whose type was not fixed; so does a host that does not split them.
 */

#include "rdcumssc.h"
#include "rdcumsun.h"
#include "rdcuscmd.h"

#define SCSIOP_TEST_UNIT_READY  0x00
#define SCSIOP_REQUEST_SENSE    0x03
#define SCSIOP_READ6            0x08
#define SCSIOP_WRITE6           0x0A
#define SCSIOP_INQUIRY          0x12
#define SCSIOP_MODE_SENSE6      0x1A
#define SCSIOP_START_STOP       0x1B
#define SCSIOP_MEDIUM_REMOVAL   0x1E
#define SCSIOP_READ_CAPACITY    0x25
#define SCSIOP_READ10           0x28
#define SCSIOP_WRITE10          0x2A
#define SCSIOP_VERIFY10         0x2F
#define SCSIOP_SYNC_CACHE       0x35
#define SCSIOP_MODE_SENSE10     0x5A
#define SCSIOP_READ12           0xA8
#define SCSIOP_WRITE12          0xAA
#define SCSIOP_READ16           0x88    /* SBC-3, 5.13 */
#define SCSIOP_WRITE16          0x8A    /* SBC-3, 5.36 */

#define SENSE_NOT_READY         0x02
#define SENSE_ILLEGAL_REQUEST   0x05
#define SENSE_UNIT_ATTENTION    0x06
#define SENSE_DATA_PROTECT      0x07

#define SL_BUF_SIZE             0x4000  /* the partition reads: four blocks of 4,096 bytes */

typedef struct _SCSI_SLOT {
    RDCUMS_UNIT *Unit;          /* the logical unit in the slot, NULL = none */
    UCHAR       Present;
    UCHAR       Type;           /* type reported to the OS */
    UCHAR       TypeFixed;
    UCHAR       Used;           /* has held a device since boot */
    UCHAR       MaybeMounted;   /* media was accessed since the last eject, kept from the unit when it left */
    UCHAR       SenseValid;     /* the slot's own sense data, while it holds no unit */
    UCHAR       Ph;             /* NT 3.x / 4.0: empty disk slot may serve its synthetic table */
    UCHAR       PhSeen;         /* a class driver might still hold synthetic geometry or extents */
    UCHAR       PhAttention;    /* the next ready medium must announce the exchange */
    UCHAR       PhDeferred;     /* ready media arrived before the class read either layout */
    UCHAR       Parts;          /* partitions on the medium (MBR primary and logical, GPT), 0 = none */
    UCHAR       Fixed;          /* reported to the OS as a fixed medium (RMB 0) */
    UCHAR       Changed;        /* RdcuMsMediumChanged: count its partitions again */
    UCHAR       Left;           /* RdcuMsUnitLeft: its removal to be told */
    UCHAR       Pad;
    ULONG       MediaGen;       /* changes with every new medium */
    ULONG       Identity;
    UCHAR       Sense[18];
} SCSI_SLOT;

ULONG UsbScsiSlotCount = 4;
ULONG UsbScsiDiskSlotCount;     /* 0 = not split; else slots 0 to this less one take disks, the rest other units */
ULONG UsbScsiFixedMode;         /* Windows 2000 / XP: RemovableAsFixed */
ULONG UsbScsiPollMs;            /* removable units polled at this interval, 0 = not (record 0009, change S1) */
static ULONG PhParts;           /* NT 3.x / 4.0: partition devices prepared per slot, 0 = none */
static ULONG FreezeMs;
static SCSI_SLOT Slots[SCSI_MAX_SLOTS];
static SCSI_REQ *QueueHead;
static SCSI_REQ *QueueTail;
static UCHAR Frozen;
static UCHAR SlBuf[SL_BUF_SIZE];
static UCHAR SlArrivals[SCSI_MAX_SLOTS];    /* the slots of the units arrived in this attach, in order */
static ULONG SlArrivalCount;

/* ------------------------------------------------------------------ */
/* Slots                                                                */
/* ------------------------------------------------------------------ */

static void SetSense(UCHAR *Sense, UCHAR Key, UCHAR Asc, UCHAR Ascq)
{
    UsbMemSet(Sense, 0, 18);
    Sense[0] = 0x70;
    Sense[2] = Key;
    Sense[7] = 10;
    Sense[12] = Asc;
    Sense[13] = Ascq;
}

/* A check condition the slot answers itself: its sense data kept for the
   slot's next REQUEST SENSE, by its unit when it holds one */
static void ReqCheck(SCSI_REQ *r, SCSI_SLOT *s, UCHAR Key, UCHAR Asc, UCHAR Ascq)
{
    SetSense(r->Sense, Key, Asc, Ascq);
    r->SenseLength = 18;
    r->ScsiStatus = SCSIST_CHECK_CONDITION;
    r->SrbStatus = SRBST_ERROR | SRBST_AUTOSENSE_VALID;
    r->Transferred = 0;
    if (s != NULL) {
        if (s->Unit != NULL) {
            RdcuMsKeepSense(s->Unit, r->Sense);
        } else {
            UsbMemCpy(s->Sense, r->Sense, 18);
            s->SenseValid = 1;
        }
    }
}

static void ReqData(SCSI_REQ *r, const void *Data, ULONG Len)
{
    if (Len > r->DataLength) {
        Len = r->DataLength;
    }
    if (Len != 0 && r->Data != NULL) {
        UsbMemCpy(r->Data, Data, Len);
    }
    r->Transferred = Len;
    r->ScsiStatus = SCSIST_GOOD;
    r->SrbStatus = SRBST_SUCCESS;
}

static BOOLEAN IsDiskType(UCHAR t)
{
    return (BOOLEAN)(t == 0x00 || t == 0x07 || t == 0x0E);
}

/* A slot for the units that are not disks (the slots split) */
static BOOLEAN SlotNotDisk(const SCSI_SLOT *s)
{
    return (BOOLEAN)(UsbScsiDiskSlotCount != 0 && (ULONG)(s - Slots) >= UsbScsiDiskSlotCount);
}

/* Such a slot, which no unit has held yet: no unit there for the class
   drivers, its type not yet given */
static BOOLEAN SlotUnused(const SCSI_SLOT *s)
{
    return (BOOLEAN)(SlotNotDisk(s) && !s->TypeFixed);
}

static void SlotInquiry(SCSI_SLOT *s, UCHAR *Out)
{
    static const char vendor[8] = { 'U', 'S', 'B', ' ', ' ', ' ', ' ', ' ' };
    static const char prod[16] = { 'R', 'e', 'm', 'o', 'v', 'a', 'b', 'l', 'e', ' ', 'D', 'i', 's', 'k', ' ', ' ' };

    UsbMemSet(Out, 0, 36);
    if (s->Present && s->Unit != NULL) {
        RDCUMS_UNIT_INFO ui;
        RdcuMsUnitInfo(s->Unit, &ui);
        UsbMemCpy(Out, ui.Inquiry, 36);
    } else {
        UsbMemCpy(Out + 8, vendor, 8);
        UsbMemCpy(Out + 16, prod, 16);
        Out[32] = '1';
        Out[33] = '.';
        Out[34] = '0';
        Out[35] = ' ';
    }
    /* peripheral qualifier 3, device type 1Fh: no unit is there */
    Out[0] = (UCHAR)(SlotUnused(s) ? 0x7F : s->Type);
    Out[1] = (UCHAR)(s->Fixed ? 0x00 : 0x80);
    Out[2] = 2;
    Out[3] = 2;
    Out[4] = 31;
}

static ULONG RwCount(const UCHAR *Cdb)
{
    if (Cdb[0] == SCSIOP_READ16 || Cdb[0] == SCSIOP_WRITE16) {
        return GETBE32(Cdb + 10);
    }
    return (Cdb[0] == SCSIOP_READ12 || Cdb[0] == SCSIOP_WRITE12) ? GETBE32(Cdb + 6) : GETBE16(Cdb + 7);
}

#define MEDIA_POLL_MS   1000

/* The unit's poll as the slot has it (design record 0016, section 18): for
   Windows 2000 / XP a fixed reported or ejected slot every MEDIA_POLL_MS,
   for a host that sets UsbScsiPollMs every removable unit at that interval,
   the sooner of the two; a medium shown as fixed, and the attention the
   host's own poll keeps. Given again before each request and each media
   pass, where WINUSB 1.4 read the settings and the slot at each. */
static void SlPoll(SCSI_SLOT *s)
{
    RDCUMS_UNIT_INFO ui;
    ULONG ms = UsbScsiPollMs;
    ULONG flags = 0;

    if (s->Unit == NULL) {
        return;
    }
    RdcuMsUnitInfo(s->Unit, &ui);
    if (UsbScsiFixedMode != 0 && (s->Fixed || ui.Prepared) && (ms == 0 || ms > MEDIA_POLL_MS)) {
        ms = MEDIA_POLL_MS;
    }
    if (PhParts != 0 && IsDiskType(s->Type) && !ui.MediumReady && (ms == 0 || ms > MEDIA_POLL_MS)) {
        ms = MEDIA_POLL_MS;
    }
    if (s->Fixed) {
        flags |= RDCUMS_POLL_FIXED;
    }
    if (UsbScsiPollMs != 0) {
        flags |= RDCUMS_POLL_ATTENTION;
    }
    RdcuMsSetPoll(s->Unit, ms, flags);
}

/* A request to the slot's unit, run by the unit core and answered with
   today's values: a device gone is SRBST_SELECTION_TIMEOUT. Its page list
   is not used: the unit core takes the address alone, and a request with
   a page list and no address is refused (record 0016, section 4) */
static BOOLEAN SlotToUnit(SCSI_REQ *r, SCSI_SLOT *s)
{
    RDCUMS_REQ q;
    RDCUMS_UNIT_INFO ui;
    UCHAR op = r->Cdb[0];

    SlPoll(s);
    RdcuMsUnitInfo(s->Unit, &ui);
    UsbMemSet(&q, 0, sizeof(q));
    q.Unit = s->Unit;
    UsbMemCpy(q.Cdb, r->Cdb, 16);
    q.CdbLength = r->CdbLength;
    q.Direction = r->Direction;
    q.Data = r->Data;
    q.DataLength = r->DataLength;
    q.Sense = r->Sense;
    q.SenseRoom = (UCHAR)sizeof(r->Sense);
    RdcuMsExecute(ui.Inst, &q);
    /* The NT virtual SCSI port receives an ordinary error on a keep.
       The URB still refers to the request's data buffer, which the port
       can release on completion (issue 0006). */
    r->SrbStatus = (UCHAR)((q.Status == RDCUMS_S_NO_DEVICE) ? SRBST_SELECTION_TIMEOUT :
                           (q.Status == RDCUMS_S_KEPT) ? SRBST_ERROR : q.Status);
    r->ScsiStatus = q.ScsiStatus;
    r->SenseLength = q.SenseLength;
    r->Transferred = q.Transferred;
    if (s->PhDeferred && q.Transferred != 0 &&
        (op == SCSIOP_READ_CAPACITY || op == SCSIOP_READ6 || op == SCSIOP_READ10 ||
         op == SCSIOP_READ12 || op == SCSIOP_READ16)) {
        s->PhDeferred = 0;       /* the class can now build its layout from this medium */
    }
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* Partitions                                                           */
/*                                                                      */
/* The disk drivers of NT treat a removable medium as one volume:       */
/*                                                                      */
/* - Windows 2000 / XP show only its first partition.  A medium with    */
/*   several partitions (RemovableAsFixed 1, also a device that is a    */
/*   fixed disk itself) or every medium (2) is reported as fixed; the   */
/*   bus side (wdmbus.c) makes it a new Plug and Play disk for every    */
/*   medium, and a fixed reported slot of a device with removable media */
/*   (card reader) is polled, so that a medium that goes away or is     */
/*   swapped is noticed.                                                */
/* - NT 3.x / 4.0 create the partition devices of a disk once, when the */
/*   disk driver starts. A removable disk keeps them and maps the n-th */
/*   device to the n-th partition of the current medium. An empty slot */
/*   or a reader without a card offers MaxPartitions; ready media at   */
/*   the first scan supplies its own table and limits later media to   */
/*   the number of partition devices created from that table.          */
/*   A fixed disk's partitions and size are read only once on these    */
/*   systems, and NT 3.1 cannot make partition devices later at all.   */
/* ------------------------------------------------------------------ */

#define PH_STEP     2048        /* placeholder: partition k at block PH_STEP * k, 1024 blocks */
#define PH_TIMEOUT  60000       /* placeholder at most this long after the disk driver started */

static BOOLEAN IsContainer(UCHAR t)
{
    return (BOOLEAN)(t == 0x05 || t == 0x0F || t == 0x85);
}

/* Count blocks from Lba into Buf: a request of the slot's own, which
   changes nothing of the unit (RDCUMS_RQ_QUIET), as WINUSB 1.4's partition
   reads changed nothing of the slot */
static BOOLEAN ReadBlocks(SCSI_SLOT *s, ULONG Lba, ULONG Count, ULONG Bs, UCHAR *Buf)
{
    RDCUMS_REQ q;
    RDCUMS_UNIT_INFO ui;
    UCHAR sense[18];

    UsbMemSet(&q, 0, sizeof(q));
    q.Unit = s->Unit;
    /* built by the SCSI command helpers (design record 0025, section 7): a
       count READ(10) cannot carry is refused and read as a failed read, where
       it was cut to its low 16 bits */
    if (RdcuScmdReadWrite(q.Cdb, RDCU_SCMD_READ, 10, 0, Lba, Count) == 0) {
        return FALSE;
    }
    q.CdbLength = 10;
    q.Direction = SCSI_DIR_IN;
    q.Flags = RDCUMS_RQ_QUIET;
    q.Data = Buf;
    q.DataLength = Count * Bs;
    q.Sense = sense;
    q.SenseRoom = (UCHAR)sizeof(sense);
    RdcuMsUnitInfo(s->Unit, &ui);
    RdcuMsExecute(ui.Inst, &q);
    return (BOOLEAN)(q.Status == RDCUMS_S_SUCCESS && q.Transferred == Count * Bs);
}

/* an MBR or EBR: the entries look like a partition table (an unpartitioned medium
   has the boot code of its file system there) */
static BOOLEAN TableOk(const UCHAR *b, ULONG Blocks)
{
    int i;

    if (b[510] != 0x55 || b[511] != 0xAA) {
        return FALSE;
    }
    for (i = 0; i < 4; i++) {
        const UCHAR *e = b + 446 + 16 * i;
        if (e[0] != 0x00 && e[0] != 0x80) {
            return FALSE;
        }
        if (e[4] != 0 && (GET32(e + 8) == 0 || GET32(e + 12) == 0 || GET32(e + 8) >= Blocks)) {
            return FALSE;
        }
    }
    return TRUE;
}

/* GPT: the used entries of the partition array (1 if the header is not valid) */
static ULONG GptParts(PART_READ Read, void *Ctx, UCHAR *B, ULONG BufSize, ULONG Bs, ULONG Blocks)
{
    static const UCHAR sig[8] = { 'E', 'F', 'I', ' ', 'P', 'A', 'R', 'T' };
    ULONG lba, cnt, esz, per = BufSize / Bs, done = 0, n = 0;

    if (!Read(Ctx, 1, 1, B) || UsbMemCmp(B, sig, 8) != 0 || GET32(B + 76) != 0) {
        return 1;
    }
    lba = GET32(B + 72);
    cnt = GET32(B + 80);
    esz = GET32(B + 84);
    if (esz < 128 || esz > 1024 || (esz & (esz - 1)) != 0 || cnt == 0 || cnt > 1024 || lba < 2 || lba >= Blocks ||
        per == 0) {
        return 1;
    }
    while (done < cnt) {
        ULONG blocks = ((cnt - done) * esz + Bs - 1) / Bs, i, k;
        if (blocks > per) {
            blocks = per;
        }
        if (!Read(Ctx, lba, blocks, B)) {
            break;
        }
        for (i = 0; i < blocks * Bs / esz && done < cnt; i++, done++) {
            for (k = 0; k < 16 && B[i * esz + k] == 0; k++) {
            }
            n += (k < 16);
        }
        lba += blocks;
    }
    return n;
}

/* sector 0 is an MBR with a disk signature (or a GPT disk's protective MBR, which needs none):
   Windows 2000 / XP mount no volume of a fixed disk without one */
BOOLEAN UsbSignedDisk(PART_READ Read, void *Ctx, UCHAR *Buf)
{
    ULONG i;

    if (!Read(Ctx, 0, 1, Buf) || Buf[510] != 0x55 || Buf[511] != 0xAA) {
        return FALSE;
    }
    for (i = 0; i < 4; i++) {
        if (Buf[446 + 16 * i + 4] == 0xEE) {
            return TRUE;
        }
    }
    return (BOOLEAN)((Buf[440] | Buf[441] | Buf[442] | Buf[443]) != 0);
}

/* partitions of a medium: MBR primary and logical ones, or GPT; 0 for a medium without a
   partition table.  Buf: BufSize bytes (at least 4 blocks) for the reads. */
UCHAR UsbCountPartitions(PART_READ Read, void *Ctx, UCHAR *Buf, ULONG BufSize, ULONG Bs, ULONG Blocks)
{
    UCHAR *b = Buf;
    ULONG ext = 0, n = 0, cur, i, guard;

    if (Bs < 512 || Bs > 4096 || Blocks < 2 || BufSize < Bs || !Read(Ctx, 0, 1, b) || !TableOk(b, Blocks)) {
        return 0;
    }
    for (i = 0; i < 4; i++) {
        if (b[446 + 16 * i + 4] == 0xEE) {
            n = GptParts(Read, Ctx, Buf, BufSize, Bs, Blocks);
            return (UCHAR)(n > 255 ? 255 : n);
        }
    }
    for (i = 0; i < 4; i++) {
        const UCHAR *e = b + 446 + 16 * i;
        if (IsContainer(e[4])) {
            if (ext == 0) {
                ext = GET32(e + 8);
            }
        } else if (e[4] != 0) {
            n++;
        }
    }
    /* the chain of extended boot records: one logical partition and the link to the next each */
    for (cur = ext, guard = 0; cur != 0 && guard < 128; guard++) {
        ULONG next = 0;
        if (cur >= Blocks || !Read(Ctx, cur, 1, b) || !TableOk(b, Blocks)) {
            break;
        }
        for (i = 0; i < 4; i++) {
            const UCHAR *e = b + 446 + 16 * i;
            if (IsContainer(e[4])) {
                if (next == 0) {
                    next = ext + GET32(e + 8);
                }
            } else if (e[4] != 0) {
                n++;
            }
        }
        cur = (next == cur) ? 0 : next;
    }
    return (UCHAR)(n > 255 ? 255 : n);
}

typedef struct _SLOT_READ {
    SCSI_SLOT  *S;
    ULONG       Bs;
} SLOT_READ;

static BOOLEAN SlotRead(void *Ctx, ULONG Lba, ULONG Count, UCHAR *Buf)
{
    SLOT_READ *r = (SLOT_READ *)Ctx;

    return ReadBlocks(r->S, Lba, Count, r->Bs, Buf);
}

/* worker: the medium of the slot is (or may be) new - its partitions, and whether the OS gets
   it as a fixed medium; after the unit core's call that told of it has returned */
static void SlotScan(SCSI_SLOT *s)
{
    RDCUMS_UNIT_INFO ui;
    UCHAR fixed = 0;

    s->Changed = 0;
    s->Parts = 0;
    UsbMemSet(&ui, 0, sizeof(ui));
    if (s->Unit != NULL) {
        RdcuMsUnitInfo(s->Unit, &ui);
    }
    if (s->Unit != NULL && !ui.Gone && IsDiskType(s->Type) && ui.MediumReady && ui.BlockSize != 0) {
        SLOT_READ rd;
        rd.S = s;
        rd.Bs = ui.BlockSize;
        /* the block count held to FFFFFFFFh at or past 2 TB, all that a 32-bit
           partition entry can address; LastLba + 1 wrapped to 0 there (record
           0009, change S6) */
        s->Parts = UsbCountPartitions(SlotRead, &rd, SlBuf, SL_BUF_SIZE, ui.BlockSize,
                                      (ui.LastLba == 0xFFFFFFFFUL) ? 0xFFFFFFFFUL : ui.LastLba + 1);
        /* a card reader's unit is never reported fixed, whatever the setting:
           Windows 2000 / XP would not look at a card in it again (design
           record 0022, section 5; roadmap questions 456 and 849) */
        fixed = (UCHAR)(!ui.Reader &&
                        (UsbScsiFixedMode >= 2 || (UsbScsiFixedMode == 1 && (s->Parts > 1 || !ui.Removable))));
        if (fixed && UsbScsiFixedMode == 1 && !UsbSignedDisk(SlotRead, &rd, SlBuf)) {
            /* Windows 2000 / XP mount no volume of a fixed disk without a disk signature (it waits
               for Disk Management to write one): such a disk stays removable (first partition) */
            UsbLog(LOG_INFO, "slot %d: no disk signature in the MBR, stays a removable medium\n", (int)(s - Slots));
            fixed = 0;
        }
    }
    if (fixed != s->Fixed || s->Parts > 1) {
        UsbLog(LOG_INFO, "slot %d: %u partition(s), %s medium\n", (int)(s - Slots), s->Parts,
               fixed ? "reported as a fixed" : "a removable");
    }
    s->Fixed = fixed;
    SlPoll(s);
}

static BOOLEAN SlReadyDisk(SCSI_SLOT *s)
{
    RDCUMS_UNIT_INFO ui;

    if (s->Unit == NULL || !IsDiskType(s->Type)) {
        return FALSE;
    }
    RdcuMsUnitInfo(s->Unit, &ui);
    return (BOOLEAN)(ui.MediumReady && !ui.Gone);
}

static void SlRestorePlaceholder(SCSI_SLOT *s)
{
    if (s->PhDeferred) {
        s->Ph = 1;
        s->PhDeferred = 0;
    }
}

/* The notice itself is inside the unit core. Finish the exchange after
   the core returns, before the class's scan can take the gate. */
static void SlReadyMedium(SCSI_SLOT *s, BOOLEAN Ready)
{
    if (!Ready && IsDiskType(s->Type)) {
        SlRestorePlaceholder(s);
        return;
    }
    if (s->Ph) {
        s->PhDeferred = (UCHAR)Ready;
        s->Ph = 0;
    }
    if (Frozen && (s->MaybeMounted || s->PhAttention)) {
        RdcuMsSetAttention(s->Unit);
        s->PhAttention = 0;
    }
    s->MaybeMounted = 0;
}

/* NT 3.x / 4.0: empty slots can supply a placeholder with Parts partitions
   when the disk driver first scans the port. */
void UsbScsiPlaceholder(ULONG Parts)
{
    ULONG i;

    if (Parts < 2) {
        return;
    }
    PhParts = Parts > 24 ? 24 : Parts;
    for (i = 0; i < SCSI_MAX_SLOTS; i++) {
        BOOLEAN ready = SlReadyDisk(&Slots[i]);

        /* only a disk slot shows a disk while it is empty */
        Slots[i].Ph = (UCHAR)(!ready && !SlotNotDisk(&Slots[i]));
        Slots[i].PhDeferred = (UCHAR)ready;
        Slots[i].PhSeen = 0;
        Slots[i].PhAttention = 0;
    }
}

/* partitions 1 .. PhPrimary() are primary, the others logical (always at least one: the
   placeholder ends when the last extended boot record has been read) */
static ULONG PhPrimary(void)
{
    return PhParts - 1 < 3 ? PhParts - 1 : 3;
}

static ULONG PhEbr(ULONG k)
{
    return PH_STEP * k - 32;
}

static void PhEntry(UCHAR *e, UCHAR Type, ULONG Start, ULONG Count)
{
    ULONG end = Start + Count - 1;

    e[0] = 0;
    e[1] = (UCHAR)((Start / 32) % 64);          /* CHS with 64 heads, 32 sectors */
    e[2] = (UCHAR)(((Start / 2048) >> 2 & 0xC0) | (Start % 32 + 1));
    e[3] = (UCHAR)(Start / 2048);
    e[4] = Type;
    e[5] = (UCHAR)((end / 32) % 64);
    e[6] = (UCHAR)(((end / 2048) >> 2 & 0xC0) | (end % 32 + 1));
    e[7] = (UCHAR)(end / 2048);
    e[8] = (UCHAR)Start;
    e[9] = (UCHAR)(Start >> 8);
    e[10] = (UCHAR)(Start >> 16);
    e[11] = (UCHAR)(Start >> 24);
    e[12] = (UCHAR)Count;
    e[13] = (UCHAR)(Count >> 8);
    e[14] = (UCHAR)(Count >> 16);
    e[15] = (UCHAR)(Count >> 24);
}

/* one 512 byte block of the placeholder; returns 1 for a partition table, 2 for the last one */
static int PhBlock(ULONG Lba, UCHAR *B)
{
    ULONG p = PhPrimary(), ext = PhEbr(p + 1), k;

    UsbMemSet(B, 0, 512);
    if (Lba == 0) {
        for (k = 1; k <= p; k++) {
            PhEntry(B + 446 + 16 * (k - 1), 0x06, PH_STEP * k, 1024);
        }
        PhEntry(B + 446 + 16 * p, 0x05, ext, PH_STEP * (PhParts + 1) - ext);
        B[510] = 0x55;
        B[511] = 0xAA;
        return 1;
    }
    for (k = p + 1; k <= PhParts; k++) {
        if (Lba == PhEbr(k)) {
            PhEntry(B + 446, 0x06, 32, 1024);
            if (k < PhParts) {
                PhEntry(B + 462, 0x05, PhEbr(k + 1) - ext, PH_STEP);
            }
            B[510] = 0x55;
            B[511] = 0xAA;
            return k == PhParts ? 2 : 1;
        }
    }
    return 0;
}

static void PhEnd(SCSI_SLOT *s, const char *Why)
{
    s->Ph = 0;
    if (Why == NULL) {
        return;                                 /* not a disk slot */
    }
    UsbLog(LOG_INFO, "slot %d: placeholder done (%s), %u partition devices\n", (int)(s - Slots), Why, PhParts);
}

static BOOLEAN PhExecute(SCSI_REQ *r, SCSI_SLOT *s)
{
    UCHAR op = r->Cdb[0];

    switch (op) {
    case SCSIOP_TEST_UNIT_READY:
    case SCSIOP_START_STOP:
    case SCSIOP_MEDIUM_REMOVAL:
    case SCSIOP_SYNC_CACHE:
    case SCSIOP_VERIFY10:
        r->ScsiStatus = SCSIST_GOOD;
        r->SrbStatus = SRBST_SUCCESS;
        return TRUE;
    case SCSIOP_READ_CAPACITY: {
        UCHAR cap[8];
        PUTBE32(cap, PH_STEP * (PhParts + 1) - 1);
        PUTBE32(cap + 4, 512);
        ReqData(r, cap, 8);
        return TRUE;
    }
    case SCSIOP_MODE_SENSE6:
    case SCSIOP_MODE_SENSE10: {
        UCHAR hdr[8];
        UsbMemSet(hdr, 0, sizeof(hdr));
        if (op == SCSIOP_MODE_SENSE10) {
            hdr[1] = 6;
            hdr[3] = 0x80;                      /* write protected */
            ReqData(r, hdr, 8);
        } else {
            hdr[0] = 3;
            hdr[2] = 0x80;
            ReqData(r, hdr, 4);
        }
        return TRUE;
    }
    case SCSIOP_READ6:
    case SCSIOP_READ10:
    case SCSIOP_READ12: {
        ULONG lba, cnt, i;
        int kind, last = 0, data = 0;
        if (op == SCSIOP_READ6) {
            lba = ((ULONG)(r->Cdb[1] & 0x1F) << 16) | ((ULONG)r->Cdb[2] << 8) | r->Cdb[3];
            cnt = r->Cdb[4] ? r->Cdb[4] : 256;
        } else {
            lba = GETBE32(r->Cdb + 2);
            cnt = RwCount(r->Cdb);
        }
        if (r->Data == NULL || r->DataLength < cnt * 512) {
            ReqCheck(r, s, SENSE_ILLEGAL_REQUEST, 0x24, 0);
            return TRUE;
        }
        for (i = 0; i < cnt; i++) {
            kind = PhBlock(lba + i, (UCHAR *)r->Data + 512 * i);
            last |= (kind == 2);
            data |= (kind == 0);
        }
        r->Transferred = cnt * 512;
        r->ScsiStatus = SCSIST_GOOD;
        r->SrbStatus = SRBST_SUCCESS;
        if (last || data) {
            PhEnd(s, last ? "partition table read" : "data read");
        }
        return TRUE;
    }
    case SCSIOP_WRITE6:
    case SCSIOP_WRITE10:
    case SCSIOP_WRITE12:
        PhEnd(s, "write");
        ReqCheck(r, s, SENSE_DATA_PROTECT, 0x27, 0);
        return TRUE;
    default:
        ReqCheck(r, s, SENSE_ILLEGAL_REQUEST, 0x20, 0);
        return TRUE;
    }
}

/* Returns FALSE when the request completes later */
static BOOLEAN ExecuteOnSlot(SCSI_REQ *r, SCSI_SLOT *s)
{
    UCHAR op = r->Cdb[0];

    if (s->Unit != NULL) {
        RDCUMS_UNIT_INFO ui;
        RdcuMsUnitInfo(s->Unit, &ui);
        if (ui.Resetting) {
            ReqCheck(r, s, SENSE_NOT_READY, 0x04, 0x02);
            return TRUE;
        }
    }

    switch (op) {
    case SCSIOP_INQUIRY:
        if (r->Cdb[1] & 1) {
            ReqCheck(r, s, SENSE_ILLEGAL_REQUEST, 0x24, 0);
        } else {
            UCHAR inq[36];
            ULONG alloc = r->Cdb[4];
            SlotInquiry(s, inq);
            if (alloc > 36) {
                alloc = 36;
            }
            ReqData(r, inq, alloc);
        }
        return TRUE;
    case SCSIOP_REQUEST_SENSE:
        if (s->Unit != NULL) {
            return SlotToUnit(r, s);            /* its kept sense data, or its medium's state */
        }
        if (s->SenseValid) {
            ReqData(r, s->Sense, r->Cdb[4] < 18 ? r->Cdb[4] : 18);
            s->SenseValid = 0;
        } else {
            UCHAR sense[18];
            SetSense(sense, SENSE_NOT_READY, 0x3A, 0);
            ReqData(r, sense, r->Cdb[4] < 18 ? r->Cdb[4] : 18);
        }
        return TRUE;
    default:
        break;
    }

    /* the placeholder is there from the moment the class drivers asked for the slots (UsbScsiFreeze) */
    if (s->Ph && Frozen) {
        if (PhParts == 0 || !IsDiskType(s->Type)) {
            PhEnd(s, NULL);
        } else if (Frozen && OsTimeMs() - FreezeMs > PH_TIMEOUT) {
            PhEnd(s, "time");
        } else {
            s->PhSeen = 1;
            s->PhAttention = 1;
            return PhExecute(r, s);
        }
    }
    if (!s->Present || s->Unit == NULL) {
        ReqCheck(r, s, SENSE_NOT_READY, 0x3A, 0);
        return TRUE;
    }
    /* the unit's: a unit ready for removal, its pending attention, the command */
    return SlotToUnit(r, s);
}

BOOLEAN UsbScsiExecute(SCSI_REQ *r)
{
    SCSI_SLOT *s;
    BOOLEAN done;
    RDCU_SCMD_SENSE sd;

    r->Transferred = 0;
    r->SenseLength = 0;
    r->ScsiStatus = SCSIST_GOOD;
    if (r->Target >= UsbScsiSlotCount || r->Lun != 0) {
        r->SrbStatus = SRBST_SELECTION_TIMEOUT;
        return TRUE;
    }
    s = &Slots[r->Target];
    if (r->Internal == 4) {
        /* a snapshot of the slots (record 0004, section 11): taken here,
           where the core's service runs and where a device's detach frees
           what a slot points at, so that a host reads copies and never the
           slots themselves from its own thread. Nothing is sent to a
           device and nothing of a slot changes, its kept sense data and
           pending attention included, so it is answered at once, also while a
           device resets */
        SCSI_SLOT_INFO si;
        ULONG n = 0;
        if (r->Data != NULL) {
            while (n < UsbScsiSlotCount && (n + 1) * sizeof(si) <= r->DataLength) {
                UsbScsiGetSlot((int)n, &si);
                UsbMemCpy((UCHAR *)r->Data + n * sizeof(si), &si, sizeof(si));
                n++;
            }
        }
        r->Transferred = n * sizeof(si);
        r->SrbStatus = (UCHAR)((n != 0) ? SRBST_SUCCESS : SRBST_INVALID_REQUEST);
        return TRUE;
    }
    if (r->Internal == 1 || r->Internal == 2 || r->Internal == 3) {
        /* a departure from WINUSB 1.4, which reported success whatever the
           device had answered; 3, safe removal, from record 0009, change S4 */
        int e = (r->Internal == 1) ? UsbScsiEject(r->Target) :
                (r->Internal == 2) ? UsbScsiSync(r->Target) : UsbScsiRemove(r->Target);
        r->SrbStatus = (UCHAR)((e == USB_OK) ? SRBST_SUCCESS :
                               (e == USB_ERR_NODEV) ? SRBST_SELECTION_TIMEOUT : SRBST_ERROR);
        return TRUE;
    }
    done = ExecuteOnSlot(r, s);
    if (done) {
        /* the sense key and code by the SCSI command helpers (design record
           0025, section 7), both 0 where the request holds no sense data */
        (void)RdcuScmdSense(r->Sense, (r->SrbStatus & SRBST_AUTOSENSE_VALID) ? r->SenseLength : 0, &sd);
        UsbLog(LOG_TRACE, "scsi t%u op %02x len %u -> srb %02x scsi %02x sense %x/%02x xfer %u\n", r->Target,
               r->Cdb[0], r->DataLength, r->SrbStatus, r->ScsiStatus, sd.Key, sd.Asc, r->Transferred);
    }
    return done;
}

void UsbScsiQueue(SCSI_REQ *Req)
{
    void *tok;

    Req->Next = NULL;
    tok = RdcuMsSlLock();
    if (QueueTail != NULL) {
        QueueTail->Next = Req;
    } else {
        QueueHead = Req;
    }
    QueueTail = Req;
    RdcuMsSlUnlock(tok);
    RdcuMsSlWake();
}

/* worker, nothing queued: slots whose medium may be new are looked at again (a fixed reported
   medium that changed is a new disk to Windows 2000 / XP); each unit's media work made by the
   unit core in the order of the slots, the partitions counted after it returns */
static void MscMediaService(void)
{
    ULONG i;

    for (i = 0; i < UsbScsiSlotCount; i++) {
        SCSI_SLOT *s = &Slots[i];
        RDCUMS_UNIT_INFO ui;
        UCHAR fixed;
        if (!s->Present || s->Unit == NULL) {
            continue;
        }
        SlPoll(s);
        s->Changed = 0;
        RdcuMsUnitWork(s->Unit);
        if (!s->Changed) {
            continue;
        }
        RdcuMsUnitInfo(s->Unit, &ui);
        SlReadyMedium(s, (BOOLEAN)(ui.MediumReady && !ui.Gone && IsDiskType(s->Type)));
        fixed = s->Fixed;
        SlotScan(s);
        if (s->Fixed != fixed) {
            OsScsiMediaChange((int)i);
        }
        UsbNotifyChange();
        UsbLog(LOG_INFO, "slot %u: medium %s\n", i, ui.MediumReady ? "in" : "out");
    }
}

void RdcuMsSlService(void)
{
    for (;;) {
        void *tok = RdcuMsSlLock();
        SCSI_REQ *r = QueueHead;
        if (r != NULL) {
            QueueHead = r->Next;
            if (QueueHead == NULL) {
                QueueTail = NULL;
            }
        }
        RdcuMsSlUnlock(tok);
        if (r == NULL) {
            break;
        }
        if (UsbScsiExecute(r) && r->Complete != NULL) {
            r->Complete(r);
        }
    }
    if (QueueHead == NULL) {
        MscMediaService();
    }
}

void UsbScsiInit(void)
{
#ifdef USB_WDM
    /* Windows 2000 / XP make a disk for a slot only while it is used: room for a multi slot card
       reader (four or more LUNs) next to other USB disks */
    ULONG n = OsGetConfig("RdcUsbStorageMaxDisks", SCSI_MAX_SLOTS);
#else
    ULONG n = OsGetConfig("RdcUsbStorageMaxDisks", 4);
#endif

    if (n < 1) {
        n = 1;
    }
    if (n > SCSI_MAX_SLOTS) {
        n = SCSI_MAX_SLOTS;
    }
    UsbScsiSlotCount = n;
    UsbScsiDiskSlotCount = 0;
}

void UsbScsiSplitSlots(void)
{
    UsbScsiDiskSlotCount = UsbScsiSlotCount;
    UsbScsiSlotCount = SCSI_MAX_SLOTS;
}

void UsbScsiFreeze(void)
{
    if (!Frozen) {
        ULONG i;

        FreezeMs = OsTimeMs();
        /* The freeze fixes the type of every slot a unit already holds, as the
           system's own class drivers saw it at their scan, so a later unit of
           the same kind may take it (issue 0015: a CD that took its slot before
           the freeze left that slot unfixed, and a replug with a new serial was
           refused it as a device that is not a disk). */
        for (i = 0; i < UsbScsiSlotCount; i++) {
            if (Slots[i].Unit != NULL) {
                Slots[i].TypeFixed = 1;
            }
        }
    }
    Frozen = 1;
}

void UsbScsiGetSlot(int Slot, SCSI_SLOT_INFO *Info)
{
    SCSI_SLOT *s = &Slots[Slot];
    RDCUMS_UNIT_INFO ui;

    UsbMemSet(Info, 0, sizeof(*Info));
    UsbMemSet(&ui, 0, sizeof(ui));
    if (s->Unit != NULL) {
        RdcuMsUnitInfo(s->Unit, &ui);
    }
    Info->Present = (UCHAR)(s->Present && !ui.Prepared);
    Info->PlaceholderSeen = s->PhSeen;
    Info->DeviceType = (UCHAR)(SlotUnused(s) ? 0x1F : s->Type);
    SlotInquiry(s, Info->Inquiry);
    Info->DevIndex = 0xFF;
    if (s->Present && s->Unit != NULL) {
        Info->DevIndex = RdcuMsSlDevice(ui.Host);
        Info->Lun = ui.Number;
        Info->Protocol = ui.Protocol;
        Info->MediaReady = ui.MediumReady;
        Info->WriteProtect = ui.WriteProtect;
        Info->LastLba = ui.LastLba;
        Info->LastLbaLow = ui.LastLbaLow;
        Info->LastLbaHigh = ui.LastLbaHigh;
        Info->BlockSize = ui.BlockSize;
        Info->MaxXfer = ui.MaxXfer;
        Info->Identity = s->Identity;
        Info->Fixed = s->Fixed;
        Info->Parts = s->Parts;
        Info->MediaGen = s->MediaGen;
    }
}

struct _RDCUMS_UNIT *UsbScsiSlotUnit(int Slot)
{
    if (Slot < 0 || (ULONG)Slot >= UsbScsiSlotCount || !Slots[Slot].Present) {
        return NULL;
    }
    return Slots[Slot].Unit;
}

int UsbScsiSlotPresent(int Slot)
{
    RDCUMS_UNIT_INFO ui;

    if (Slot < 0 || (ULONG)Slot >= UsbScsiSlotCount) {
        return 0;
    }
    if (!Slots[Slot].Present || Slots[Slot].Unit == NULL) {
        return 0;
    }
    RdcuMsUnitInfo(Slots[Slot].Unit, &ui);
    return !ui.Prepared;
}

/* The unit core's answer as the seam's: RDCUCL_OK, RDCUCL_E_GONE, else a
   failure of the device (rdcumsun.h) */
static int SlUsb(RDCUCL_STATUS St)
{
    return (St == RDCUCL_OK) ? USB_OK : (St == RDCUCL_E_GONE) ? USB_ERR_NODEV : USB_ERR_IO;
}

/* SYNCHRONIZE CACHE(10) to the slot's device, and its answer: the unit
   core's RdcuMsFlush; USB_ERR_NODEV with no device in the slot. Worker
   context, nothing else running on the device. */
int UsbScsiSync(int Slot)
{
    SCSI_SLOT *s;

    if (Slot < 0 || (ULONG)Slot >= UsbScsiSlotCount) {
        return USB_ERR_PARAM;
    }
    s = &Slots[Slot];
    if (!s->Present || s->Unit == NULL) {
        return USB_ERR_NODEV;
    }
    return SlUsb(RdcuMsFlush(s->Unit));
}

/* Makes the slot ready for removal once the device has flushed its cache
   (UsbScsiSync), and returns that result: after a failed flush the slot is
   left as it was, since data the device has not written may be lost when
   it is taken out (a departure from WINUSB 1.4, which made the slot ready
   whatever the device answered); the unit core's RdcuMsPrepare. Worker
   context. */
int UsbScsiEject(int Slot)
{
    SCSI_SLOT *s;
    RDCUMS_UNIT_INFO ui;
    int st;

    if (Slot < 0 || (ULONG)Slot >= UsbScsiSlotCount) {
        return USB_ERR_PARAM;
    }
    s = &Slots[Slot];
    if (!s->Present || s->Unit == NULL) {
        return USB_ERR_NODEV;
    }
    RdcuMsUnitInfo(s->Unit, &ui);
    if (ui.Prepared) {
        return USB_OK;
    }
    st = SlUsb(RdcuMsPrepare(s->Unit));
    if (st != USB_OK) {
        return st;
    }
    OsScsiMediaChange(Slot);
    UsbNotifyChange();
    UsbLog(LOG_INFO, "slot %d: ready for removal\n", Slot);
    return USB_OK;
}

/* Safe removal, as WINUSB's msc_eject (msc.c 529-558), by the unit core's
   RdcuMsRemove: the flush, the medium's removal allowed, its eject, then the
   slot made ready for removal as UsbScsiEject makes it (record 0009,
   change S4). Worker context, nothing else running on the device. */
int UsbScsiRemove(int Slot)
{
    SCSI_SLOT *s;
    RDCUMS_UNIT_INFO ui;
    int st;

    if (Slot < 0 || (ULONG)Slot >= UsbScsiSlotCount) {
        return USB_ERR_PARAM;
    }
    s = &Slots[Slot];
    if (!s->Present || s->Unit == NULL) {
        return USB_ERR_NODEV;
    }
    RdcuMsUnitInfo(s->Unit, &ui);
    if (ui.Prepared) {
        return USB_OK;
    }
    st = SlUsb(RdcuMsRemove(s->Unit));
    if (st != USB_OK) {
        return st;
    }
    OsScsiMediaChange(Slot);
    UsbNotifyChange();
    UsbLog(LOG_INFO, "slot %d: removed safely\n", Slot);
    return USB_OK;
}

/* ------------------------------------------------------------------ */
/* The unit core's notices, and the attach's and detach's ends          */
/* ------------------------------------------------------------------ */

/* Whether a free slot may take a unit of type Want. The slots split: a
   disk takes a disk slot, another unit a slot for the units that are not
   disks, which keeps the type of its first (design record 0029, section
   11.3). Not split: any slot until the class drivers have looked, then one
   whose type they saw agrees. */
static BOOLEAN SlotTakes(const SCSI_SLOT *c, UCHAR Want)
{
    if (UsbScsiDiskSlotCount != 0) {
        if (IsDiskType(Want)) {
            return (BOOLEAN)!SlotNotDisk(c);
        }
        return (BOOLEAN)(SlotNotDisk(c) && !(c->TypeFixed && c->Type != Want));
    }
    if (!Frozen) {
        return TRUE;
    }
    if (IsDiskType(Want)) {
        return (BOOLEAN)(!c->TypeFixed || IsDiskType(c->Type));
    }
    return (BOOLEAN)(c->TypeFixed && c->Type == Want);
}

/* A unit stands: placed into a slot, the one it held before by its
   identity or a free one; nothing is sent from here (its partitions are
   counted when the attach returns, RdcuMsSlAttachEnd) */
void RdcuMsUnitArrived(RDCUCL_HOST *Host, RDCUMS_UNIT *Unit)
{
    RDCUMS_UNIT_INFO ui;
    SCSI_SLOT *s = NULL;
    int i;

    (void)Host;
    RdcuMsUnitInfo(Unit, &ui);
    for (i = 0; i < (int)UsbScsiSlotCount; i++) {
        if (!Slots[i].Present && Slots[i].Used && Slots[i].Identity == ui.Identity &&
            (UsbScsiDiskSlotCount == 0 || SlotTakes(&Slots[i], ui.Type))) {
            s = &Slots[i];
            break;
        }
    }
    for (i = 0; s == NULL && i < (int)UsbScsiSlotCount; i++) {
        if (!Slots[i].Present && SlotTakes(&Slots[i], ui.Type)) {
            s = &Slots[i];
        }
    }
    if (s == NULL) {
        if (UsbScsiDiskSlotCount == 0 || IsDiskType(ui.Type)) {
            UsbLog(LOG_ERR, "msc %u lun %u: no free disk slot (RdcUsbStorageMaxDisks=%u)\n", RdcuMsSlDevice(Host),
                   ui.Number, UsbScsiDiskSlotCount != 0 ? UsbScsiDiskSlotCount : UsbScsiSlotCount);
        } else {
            UsbLog(LOG_ERR, "msc %u lun %u: no free slot for a unit of type %u (%u slots for units that are not disks)\n",
                   RdcuMsSlDevice(Host), ui.Number, (ULONG)ui.Type, UsbScsiSlotCount - UsbScsiDiskSlotCount);
        }
        return;
    }

    s->Unit = Unit;
    s->Identity = ui.Identity;
    s->Used = 1;
    s->SenseValid = 0;
    if (!s->TypeFixed) {
        s->Type = ui.Type;
        if (Frozen || SlotNotDisk(s)) {
            s->TypeFixed = 1;
        }
    }
    s->MediaGen++;
    s->Fixed = 0;
    s->Present = 1;
    SlPoll(s);
    SlArrivals[SlArrivalCount++] = (UCHAR)(s - Slots);
}

/* A unit leaves: its slot let go, with what the slot keeps of it, its
   removal told when the detach returns (RdcuMsSlDetachEnd); no pointer to it kept */
void RdcuMsUnitLeft(RDCUCL_HOST *Host, RDCUMS_UNIT *Unit)
{
    RDCUMS_UNIT_INFO ui;
    int i;

    (void)Host;
    RdcuMsUnitInfo(Unit, &ui);
    for (i = 0; i < SCSI_MAX_SLOTS; i++) {
        SCSI_SLOT *s = &Slots[i];
        if (s->Unit != Unit) {
            continue;
        }
        s->Present = 0;
        s->Unit = NULL;
        s->MaybeMounted = ui.Accessed;
        UsbMemCpy(s->Sense, ui.Sense, 18);
        s->SenseValid = ui.SenseValid;
        SlRestorePlaceholder(s);
        s->Left = 1;
    }
}

/* A unit's medium may be new: its partitions counted when the unit core's
   media work returns (MscMediaService) */
void RdcuMsMediumChanged(RDCUCL_HOST *Host, RDCUMS_UNIT *Unit)
{
    int i;

    (void)Host;
    for (i = 0; i < SCSI_MAX_SLOTS; i++) {
        if (Slots[i].Unit == Unit) {
            Slots[i].MediaGen++;
            Slots[i].Changed = 1;
        }
    }
}

/* What a unit's arrival needs of commands, after the unit core's attach
   has returned: each slot's partitions counted, the system told, in the
   order the units arrived */
static void SlFinishArrivals(void)
{
    ULONG k;

    for (k = 0; k < SlArrivalCount; k++) {
        SCSI_SLOT *s = &Slots[SlArrivals[k]];
        RDCUMS_UNIT_INFO ui;
        if (s->Unit == NULL) {
            continue;
        }
        SlReadyMedium(s, SlReadyDisk(s));
        SlotScan(s);
        if (Frozen) {
            OsScsiMediaChange((int)(s - Slots));
        }
        UsbNotifyChange();
        RdcuMsUnitInfo(s->Unit, &ui);
        UsbLog(LOG_INFO, "msc %u lun %u: slot %u, type %u, '%c%c%c%c%c%c%c%c %c%c%c%c%c%c%c%c%c%c%c%c%c%c%c%c'%s\n",
               RdcuMsSlDevice(ui.Host), ui.Number, (ULONG)(s - Slots), s->Type,
               ui.Inquiry[8], ui.Inquiry[9], ui.Inquiry[10], ui.Inquiry[11], ui.Inquiry[12], ui.Inquiry[13],
               ui.Inquiry[14], ui.Inquiry[15], ui.Inquiry[16], ui.Inquiry[17], ui.Inquiry[18], ui.Inquiry[19],
               ui.Inquiry[20], ui.Inquiry[21], ui.Inquiry[22], ui.Inquiry[23], ui.Inquiry[24], ui.Inquiry[25],
               ui.Inquiry[26], ui.Inquiry[27], ui.Inquiry[28], ui.Inquiry[29], ui.Inquiry[30], ui.Inquiry[31],
               ui.WriteProtect ? " write protected" : "");
    }
    SlArrivalCount = 0;
}

/* Each slot a detach let go, told: its line and the system's notice */
static void SlFinishDepartures(void)
{
    int i;

    for (i = 0; i < SCSI_MAX_SLOTS; i++) {
        if (Slots[i].Left) {
            Slots[i].Left = 0;
            UsbLog(LOG_INFO, "slot %d: device removed\n", i);
            OsScsiMediaChange(i);
        }
    }
}

/* The storage class's attach and detach are the glue's (rdcumssg.c, record
   0016, section 19): around the unit core's attach it calls these, so that
   the requests sent and the system's notices keep WINUSB 1.4's order for
   each slot; an attach that fails after units arrived (the device gone
   during it) tells of their leaving as a detach does */
void RdcuMsSlAttachBegin(void)
{
    SlArrivalCount = 0;
}

void RdcuMsSlAttachEnd(void)
{
    SlFinishArrivals();
    SlFinishDepartures();
}

void RdcuMsSlDetachEnd(void)
{
    SlFinishDepartures();
}
