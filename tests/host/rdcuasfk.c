/*
 * rdcuasfk.c - the fake UAS device (rdcuasfk.h). A host test's code: it
 * uses the C library.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcuasfk.h"
#include "rdcuasif.h"

FK_DEV Fk;

static RDCUCL_INST *FkInst;

/* High Speed: interface 0, Bulk-Only at alternate 0, UAS at alternate 1,
   each UAS endpoint followed by its Pipe Usage descriptor (UAS 1.0,
   section 5.3.3; bLength 4, type 24h, the pipe id, reserved). */
static const UCHAR FkConfigHigh[] = {
    9, 2, 85, 0, 1, 1, 0, 0x80, 50,
    9, 4, 0, 0, 2, 0x08, 0x06, 0x50, 0,
    7, 5, 0x81, 2, 0x00, 0x02, 0,
    7, 5, 0x02, 2, 0x00, 0x02, 0,
    9, 4, 0, 1, 4, 0x08, 0x06, 0x62, 0,
    7, 5, 0x01, 2, 0x00, 0x02, 0,   4, 0x24, 1, 0,
    7, 5, 0x82, 2, 0x00, 0x02, 0,   4, 0x24, 2, 0,
    7, 5, 0x83, 2, 0x00, 0x02, 0,   4, 0x24, 3, 0,
    7, 5, 0x04, 2, 0x00, 0x02, 0,   4, 0x24, 4, 0
};

/* SuperSpeed: the same with each endpoint's companion (32 streams on the
   status and data pipes) before its Pipe Usage descriptor. */
static const UCHAR FkConfigSuper[] = {
    9, 2, 121, 0, 1, 1, 0, 0x80, 50,
    9, 4, 0, 0, 2, 0x08, 0x06, 0x50, 0,
    7, 5, 0x81, 2, 0x00, 0x04, 0,   6, 0x30, 0, 0, 0, 0,
    7, 5, 0x02, 2, 0x00, 0x04, 0,   6, 0x30, 0, 0, 0, 0,
    9, 4, 0, 1, 4, 0x08, 0x06, 0x62, 0,
    7, 5, 0x01, 2, 0x00, 0x04, 0,   6, 0x30, 0, 0, 0, 0,   4, 0x24, 1, 0,
    7, 5, 0x82, 2, 0x00, 0x04, 0,   6, 0x30, 0, 5, 0, 0,   4, 0x24, 2, 0,
    7, 5, 0x83, 2, 0x00, 0x04, 0,   6, 0x30, 0, 5, 0, 0,   4, 0x24, 3, 0,
    7, 5, 0x04, 2, 0x00, 0x04, 0,   6, 0x30, 0, 5, 0, 0,   4, 0x24, 4, 0
};

const UCHAR FkConfigBotOnly[] = {
    9, 2, 32, 0, 1, 1, 0, 0x80, 50,
    9, 4, 0, 0, 2, 0x08, 0x06, 0x50, 0,
    7, 5, 0x81, 2, 0x00, 0x02, 0,
    7, 5, 0x02, 2, 0x00, 0x02, 0
};
const ULONG FkConfigBotOnlyLength = sizeof(FkConfigBotOnly);

const UCHAR FkConfigTwo[] = {
    9, 2, 161, 0, 2, 1, 0, 0x80, 50,
    9, 4, 0, 0, 2, 0x08, 0x06, 0x50, 0,
    7, 5, 0x81, 2, 0x00, 0x02, 0,
    7, 5, 0x02, 2, 0x00, 0x02, 0,
    9, 4, 0, 1, 4, 0x08, 0x06, 0x62, 0,
    7, 5, 0x01, 2, 0x00, 0x02, 0,   4, 0x24, 1, 0,
    7, 5, 0x82, 2, 0x00, 0x02, 0,   4, 0x24, 2, 0,
    7, 5, 0x83, 2, 0x00, 0x02, 0,   4, 0x24, 3, 0,
    7, 5, 0x04, 2, 0x00, 0x02, 0,   4, 0x24, 4, 0,
    9, 4, 1, 0, 2, 0x08, 0x06, 0x50, 0,
    7, 5, 0x84, 2, 0x00, 0x02, 0,
    7, 5, 0x03, 2, 0x00, 0x02, 0,
    9, 4, 1, 1, 4, 0x08, 0x06, 0x62, 0,
    7, 5, 0x05, 2, 0x00, 0x02, 0,   4, 0x24, 1, 0,
    7, 5, 0x86, 2, 0x00, 0x02, 0,   4, 0x24, 2, 0,
    7, 5, 0x87, 2, 0x00, 0x02, 0,   4, 0x24, 3, 0,
    7, 5, 0x08, 2, 0x00, 0x02, 0,   4, 0x24, 4, 0
};
const ULONG FkConfigTwoLength = sizeof(FkConfigTwo);

static ULONG Get16(const UCHAR *p)
{
    return ((ULONG)p[0] << 8) | p[1];
}

static void Put16(UCHAR *p, ULONG v)
{
    p[0] = (UCHAR)(v >> 8);
    p[1] = (UCHAR)v;
}

static void FkHook(RDCUCL_HOST *host, PVOID context);

void FkReset(RDCUCL_HOST *host, BOOLEAN superSpeed)
{
    FakeLeReset();
    ClFhReset();
    ClFbBind();
    ClFhHostInit(host, RdcuUasClass.Settings, RdcuUasClass.SettingCount);
    host->WaitHook = FkHook;
    host->WaitHookContext = NULL;
    FkInst = NULL;
    if (superSpeed) {
        FakeLe.Config = FkConfigSuper;
        FakeLe.ConfigLength = sizeof(FkConfigSuper);
        FakeLe.Dev.Speed = RDCUCL_SPEED_SUPER;
    } else {
        FakeLe.Config = FkConfigHigh;
        FakeLe.ConfigLength = sizeof(FkConfigHigh);
        FakeLe.Dev.Speed = RDCUCL_SPEED_HIGH;
    }
    FakeLe.IfMask = 1;
    memset(&Fk, 0, sizeof(Fk));
    Fk.Streamed = superSpeed;
    Fk.LunCount = 2;
    Fk.LunList[0] = 0;
    Fk.LunList[1] = 1;
    Fk.RefuseCode = 0x02;           /* INVALID INFORMATION UNIT */
    Fk.EpCommand = 0x01;
    Fk.EpStatus = 0x82;
    Fk.EpIn = 0x83;
    Fk.EpOut = 0x04;
    Fk.ResetAttention = 1;
    Fk.LastLba = 0x0001FFFFUL;
    Fk.SyncAct = FK_ACT_NORMAL;
}

void FkSetInstance(RDCUCL_INST *inst)
{
    FkInst = inst;
}

RDCUCL_PIPE *FkPipe(ULONG address)
{
    ULONG i;

    for (i = 0; i < FAKE_PIPES; i++)
        if (FakeLe.Pipes[i].InUse && FakeLe.Pipes[i].Address == address)
            return &FakeLe.Pipes[i];
    return NULL;
}

ULONG FkLive(void)
{
    ULONG i, n = 0;

    for (i = 0; i < FK_TASKS; i++)
        if (Fk.Task[i].Live)
            n++;
    return n;
}

/* ---- What the device answers ------------------------------------------ */

static void FkQueue(const UCHAR *iu, ULONG length, ULONG endsTag)
{
    FK_IU *q;

    if (Fk.StatCount >= FK_STATQ) {
        Fk.BadIus++;
        return;
    }
    q = &Fk.StatQ[Fk.StatCount++];
    memset(q, 0, sizeof(*q));
    memcpy(q->Bytes, iu, length);
    q->Length = length;
    q->Tag = endsTag;
}

/* SENSE IU (UAS 1.0, 6.2.5): id 03h, tag, status qualifier, status at
   byte 6, sense length at 14, sense from 16. */
static void FkSense(FK_TASK *t, UCHAR status, BOOLEAN withSense)
{
    UCHAR iu[40];
    ULONG n = 16;

    memset(iu, 0, sizeof(iu));
    iu[0] = 0x03;
    Put16(iu + 2, t->Tag);
    iu[6] = status;
    if (withSense) {
        /* fixed format, ILLEGAL REQUEST, INVALID FIELD IN CDB */
        iu[16] = 0x70;
        iu[18] = 0x05;
        iu[23] = 10;
        iu[28] = 0x24;
        Put16(iu + 14, 18);
        n = 16 + 18;
    }
    FkQueue(iu, n, t->Tag);
    t->Phase = 2;
}

/* CHECK CONDITION, UNIT ATTENTION, POWER ON, RESET, OR BUS DEVICE RESET
   OCCURRED (fixed format, sense key 6, ASC 29h). */
#define FK_ACT_PROBE_ATTENTION 11UL
#define FK_ACT_NO_MEDIUM       12UL
#define FK_ACT_NOT_READY       13UL
#define FK_ACT_CLEAN_REFUSAL   14UL

static void FkSpecialSense(FK_TASK *t, UCHAR key, UCHAR asc, UCHAR ascq)
{
    UCHAR iu[40];

    memset(iu, 0, sizeof(iu));
    iu[0] = 0x03;
    Put16(iu + 2, t->Tag);
    iu[6] = 0x02;
    iu[16] = 0x70;
    iu[18] = key;
    iu[23] = 10;
    iu[28] = asc;
    iu[29] = ascq;
    Put16(iu + 14, 18);
    FkQueue(iu, 16 + 18, t->Tag);
    t->Phase = 2;
}

/* CHECK CONDITION, ILLEGAL REQUEST, INVALID COMMAND OPERATION CODE (fixed
   format, sense key 5, ASC 20h, ASCQ 00h): a drive's refusal of a command
   it does not take, as one refuses ATA PASS-THROUGH. */
static void FkBadOpcode(FK_TASK *t)
{
    UCHAR iu[40];

    memset(iu, 0, sizeof(iu));
    iu[0] = 0x03;
    Put16(iu + 2, t->Tag);
    iu[6] = 0x02;
    iu[16] = 0x70;
    iu[18] = 0x05;
    iu[23] = 10;
    iu[28] = 0x20;
    Put16(iu + 14, 18);
    FkQueue(iu, 16 + 18, t->Tag);
    t->Phase = 2;
}

/* RESPONSE IU (6.2.6): id 04h, tag, additional information, the code at
   byte 7. */
static void FkResponse(ULONG tag, UCHAR code, ULONG endsTag)
{
    UCHAR iu[8];

    memset(iu, 0, sizeof(iu));
    iu[0] = 0x04;
    Put16(iu + 2, tag);
    iu[7] = code;
    FkQueue(iu, 8, endsTag);
}

/* READ READY 06h, WRITE READY 07h (6.2.7, 6.2.8): id and tag. */
static void FkReady(FK_TASK *t, BOOLEAN in)
{
    UCHAR iu[4];

    memset(iu, 0, sizeof(iu));
    iu[0] = (UCHAR)(in ? 0x06 : 0x07);
    Put16(iu + 2, t->Tag);
    FkQueue(iu, 4, 0);
    t->Phase = 1;
}

/* The data phase a CDB asks, as this device knows its commands. */
static void FkDataOf(FK_TASK *t)
{
    const UCHAR *c = t->Cdb;

    t->Length = 0;
    t->In = FALSE;
    switch (c[0]) {
    case 0x04:                      /* MMC FORMAT UNIT with one format descriptor */
        if ((c[1] & 0x1F) == 0x11)
            t->Length = sizeof(Fk.FormatData);
        break;
    case 0x12:                      /* INQUIRY */
        t->Length = ((ULONG)c[3] << 8) | c[4];
        t->In = TRUE;
        break;
    case 0x23:                      /* MMC READ FORMAT CAPACITIES */
    case 0x46:                      /* MMC GET CONFIGURATION */
    case 0x4A:                      /* MMC GET EVENT STATUS NOTIFICATION */
    case 0x51:                      /* MMC READ DISC INFORMATION */
        t->Length = Get16(c + 7);
        t->In = TRUE;
        break;
    case 0x25:                      /* READ CAPACITY (10) */
        t->Length = 8;
        t->In = TRUE;
        break;
    case 0xA0:                      /* REPORT LUNS */
        t->Length = ((ULONG)c[6] << 24) | ((ULONG)c[7] << 16) | ((ULONG)c[8] << 8) | c[9];
        t->In = TRUE;
        break;
    case 0x28:                      /* READ (10), 512-byte blocks */
        t->Length = Get16(c + 7) * (Fk.BlockLength ? Fk.BlockLength : 512UL);
        t->In = TRUE;
        break;
    case 0x2A:                      /* WRITE (10) */
        t->Length = Get16(c + 7) * 512UL;
        break;
    default:                        /* TEST UNIT READY and the rest: none */
        break;
    }
}

/* What a data-in transfer of the task gets, into buf (room bytes). */
static ULONG FkFill(FK_TASK *t, UCHAR *buf, ULONG room)
{
    ULONG n = 0, i;

    switch (t->Cdb[0]) {
    case 0x12:
        if ((t->Cdb[1] & 0x01) != 0) {
            /* SPC-4 7.8: page 0x00, the pages supported; 0x80, the unit
               serial number; 0x83, one NAA designator (code set 1, binary;
               type 3, NAA; 8 bytes). */
            UCHAR page[32];
            ULONG len;

            memset(page, 0, sizeof(page));
            page[1] = t->Cdb[2];
            if (t->Cdb[2] == 0x00) {
                len = 5;
                if (!Fk.NoPage80)
                    page[len++] = 0x80;
                if (!Fk.NoPage83)
                    page[len++] = 0x83;
                page[3] = (UCHAR)(len - 4);
            } else if (t->Cdb[2] == 0x80) {
                memcpy(page + 4, "FKSER-L?-G????", 14);
                page[11] = (UCHAR)('0' + t->Lun);
                page[14] = (UCHAR)('0' + ((Fk.IdGen >> 12) & 0xF));
                page[15] = (UCHAR)('0' + ((Fk.IdGen >> 8) & 0xF));
                page[16] = (UCHAR)('0' + ((Fk.IdGen >> 4) & 0xF));
                page[17] = (UCHAR)('0' + (Fk.IdGen & 0xF));
                if (Fk.Blank80)
                    memset(page + 4, ' ', 14);
                page[2] = Fk.Page80Reserved;
                page[3] = 14;
                len = 18;
            } else {
                page[3] = 12;
                page[4] = 0x01;
                page[5] = 0x03;
                page[7] = 8;
                page[8] = 0x50;
                page[13] = (UCHAR)(Fk.IdGen >> 8);
                page[14] = (UCHAR)Fk.IdGen;
                page[15] = (UCHAR)t->Lun;
                len = 16;
                if (Fk.EmptyDesignator) {
                    /* A zero-length designator can precede a usable NAA. */
                    memmove(page + 8, page + 4, 12);
                    memset(page + 4, 0, 4);
                    page[4] = 1;
                    page[5] = 3;
                    page[3] += 4;
                    len += 4;
                }
            }
            n = room < len ? room : len;
            memcpy(buf, page, n);
            break;
        } else {
        UCHAR inq[36];
        ULONG k;

        memset(inq, 0, sizeof(inq));
        for (k = 0; k < Fk.LunCount; k++)
            if (Fk.LunList[k] == t->Lun)
                inq[0] = (UCHAR)((Fk.Qualifier[k] << 5) | Fk.Pdt[k]);
        inq[1] = Fk.Removable ? 0x80 : 0;
        inq[2] = 6;
        inq[4] = 31;
        memcpy(inq + 8, "RDC     FAKE UAS        0001", 28);
        n = room < 36 ? room : 36;
        memcpy(buf, inq, n);
        break;
        }
    case 0x23: {
        UCHAR data[12] = { 0, 0, 0, 8 };

        data[8] = Fk.DiscStatus;
        n = room < sizeof(data) ? room : sizeof(data);
        memcpy(buf, data, n);
        break;
    }
    case 0x46: {
        UCHAR data[8] = { 0, 0, 0, 4, 0, 0, 0, 0 };

        data[7] = Fk.CurrentProfile;
        n = room < sizeof(data) ? room : sizeof(data);
        memcpy(buf, data, n);
        break;
    }
    case 0x4A: {
        UCHAR data[8] = { 0, 6, 1, 2 };

        data[4] = Fk.PersistenceEvent;
        n = room < sizeof(data) ? room : sizeof(data);
        memcpy(buf, data, n);
        break;
    }
    case 0x51: {
        UCHAR data[4] = { 0, 2, 0, 0 };

        data[2] = Fk.DiscStatus;
        n = room < sizeof(data) ? room : sizeof(data);
        memcpy(buf, data, n);
        break;
    }
    case 0x25: {                    /* SBC-3 5.15: the last LBA, the block length */
        UCHAR cap[8];
        ULONG last = Fk.LastLba + t->Lun;
        ULONG block = Fk.BlockLength ? Fk.BlockLength : 512UL;

        cap[0] = (UCHAR)(last >> 24);
        cap[1] = (UCHAR)(last >> 16);
        cap[2] = (UCHAR)(last >> 8);
        cap[3] = (UCHAR)last;
        cap[4] = (UCHAR)(block >> 24);
        cap[5] = (UCHAR)(block >> 16);
        cap[6] = (UCHAR)(block >> 8);
        cap[7] = (UCHAR)block;
        n = room < 8 ? room : 8;
        memcpy(buf, cap, n);
        break;
    }
    case 0xA0: {
        UCHAR list[8 + 8 * FK_LUNS];
        ULONG k;

        memset(list, 0, sizeof(list));
        list[3] = (UCHAR)(8 * Fk.LunCount);
        for (k = 0; k < Fk.LunCount; k++)
            list[8 + 8 * k + 1] = (UCHAR)Fk.LunList[k];
        n = 8 + 8 * Fk.LunCount;
        if (n > room)
            n = room;
        memcpy(buf, list, n);
        break;
    }
    default:
        n = room;
        for (i = 0; i < n; i++)
            buf[i] = (UCHAR)(i ^ (t->Lun * 0x11));
        if (n && t->Cdb[0] == 0x28 && Fk.ChangedLun == t->Lun + 1)
            buf[n - 1] ^= 1;
        break;
    }
    return n;
}

static FK_TASK *FkTaskOf(ULONG tag)
{
    ULONG i;

    for (i = 0; i < FK_TASKS; i++)
        if (Fk.Task[i].Live && Fk.Task[i].Tag == tag)
            return &Fk.Task[i];
    return NULL;
}

/* One IU from the command pipe. COMMAND IU (6.2.2): id 01h, tag at 2,
   attribute at 4, LUN at 8 (peripheral form: byte 9), CDB from 16. TASK
   MANAGEMENT IU (6.2.3): id 05h, tag, function at 4, the task's tag at 6,
   LUN at 8. */
/* The fake can read its elapsed clock outside driver code. */
static ULONG FkNow(void)
{
    int context = ClFhContext();
    ULONG now;

    ClFhSetContext(CLFH_CTX_WORK);
    now = RdcuClClockMs();
    ClFhSetContext(context);
    return now;
}

static void FkTakeIu(const UCHAR *iu, ULONG length)
{
    FK_TASK *t = NULL, *v;
    ULONG i, tag, live;

    if (length < 16) {
        Fk.BadIus++;
        return;
    }
    tag = Get16(iu + 2);
    if (FkTaskOf(tag) != NULL) {
        Fk.Overlaps++;
        FkResponse(tag, 0x0A, 0);   /* OVERLAPPED TAG ATTEMPTED */
        return;
    }
    for (i = 0; i < FK_TASKS && t == NULL; i++)
        if (!Fk.Task[i].Live)
            t = &Fk.Task[i];
    if (t == NULL) {
        Fk.BadIus++;
        return;
    }
    memset(t, 0, sizeof(*t));
    t->Tag = tag;
    t->Lun = iu[9];
    Fk.LastTag = tag;
    if (iu[0] == 0x01 && length >= 32) {
        memcpy(t->Cdb, iu + 16, 16);
        memcpy(Fk.LastCdb, t->Cdb, sizeof(Fk.LastCdb));
        Fk.LastCdb0 = t->Cdb[0];
        if (Fk.DelayMs != 0 && Fk.DelayOpcode == t->Cdb[0]) {
            t->Due = FkNow() + Fk.DelayMs;
        }
        Fk.Commands++;
        t->Live = TRUE;
        t->Act = FK_ACT_NORMAL;
        if (t->Cdb[0] == 0x00)
            Fk.Turs++;
        for (i = 0; i < Fk.LunCount; i++)
            if (Fk.LunList[i] == t->Lun && Fk.Attention[i] != 0)
                break;
        if (i < Fk.LunCount) {
            Fk.Attention[i]--;
            t->Act = FK_ACT_ATTENTION;
        } else if (t->Cdb[0] == 0xA0 && Fk.ReportFails != 0) {
            Fk.ReportFails--;
            t->Act = FK_ACT_CHECK;
        } else if (t->Cdb[0] == 0x12 && Fk.InquirySilent) {
            t->Act = FK_ACT_SILENT;
        } else if (t->Cdb[0] == 0x12 && (t->Cdb[1] & 0x01) != 0) {
            Fk.VpdReads++;
            if (Fk.NoVpd || (Fk.FailVpd && Fk.FailVpd == t->Cdb[2]) ||
                (t->Cdb[2] != 0x00 && t->Cdb[2] != 0x80 &&
                             t->Cdb[2] != 0x83))
                t->Act = FK_ACT_CHECK;  /* ILLEGAL REQUEST, INVALID FIELD IN CDB */
        } else if (t->Cdb[0] == 0 && t->Lun == 1 && Fk.RefuseStatus != 0 &&
                   (LONG)(Fk.RefuseUntil - FkNow()) > 0) {
            t->Act = FK_ACT_CLEAN_REFUSAL;
        } else if (t->Cdb[0] == 0x35) {
            Fk.Syncs++;
            if (!Fk.FirstSync)
                Fk.FirstSync = Fk.Commands;
            t->Act = Fk.SyncAct;
        } else if (t->Cdb[0] == 0x25) {
            Fk.CapReads++;
            if (Fk.NotReadyAscq)
                t->Act = FK_ACT_NOT_READY;
            else if (Fk.NoMedium)
                t->Act = FK_ACT_NO_MEDIUM;
        } else if (t->Cdb[0] == 0x28 && Fk.ReadAct) {
            t->Act = Fk.ReadAct;
        } else if (t->Cdb[0] == 0x1B) {
            if (t->Cdb[4] == 0x01) {
                Fk.Starts++;
                Fk.NotReadyAscq = 0;
            }
        } else if (t->Cdb[0] != 0xA0 && t->Cdb[0] != 0x12 &&
                   Fk.ScriptAt < Fk.ScriptLength) {
            t->Act = Fk.Script[Fk.ScriptAt++];
        }
        if (t->Cdb[0] == 0x28 && !Fk.FirstRead)
            Fk.FirstRead = Fk.Commands;
        if (Fk.AttentionOp && Fk.AttentionOp == t->Cdb[0]) {
            Fk.AttentionOp = 0;
            t->Act = FK_ACT_PROBE_ATTENTION;
        }
        FkDataOf(t);
        for (i = 0, live = 0; i < FK_TASKS; i++)
            if (Fk.Task[i].Live && !Fk.Task[i].Tmf)
                live++;
        if (live > Fk.LiveMax)
            Fk.LiveMax = live;
        return;
    }
    if (iu[0] == 0x05) {
        ULONG how;

        Fk.Tmfs++;
        t->Tmf = TRUE;
        t->Live = TRUE;
        if (iu[4] == 0x01) {
            Fk.AbortTasks++;
            how = Fk.TmfAbort;
        } else if (iu[4] == 0x08) {
            Fk.LunResets++;
            how = Fk.TmfLunReset;
        } else {
            how = FK_TMF_FAIL;
        }
        if (how == FK_TMF_SILENT)
            return;                 /* the device keeps the function's tag */
        if (how == FK_TMF_ANSWER) {
            for (i = 0; i < FK_TASKS; i++) {
                v = &Fk.Task[i];
                if (!v->Live || v->Tmf)
                    continue;
                if ((iu[4] == 0x01 && v->Tag == Get16(iu + 6)) ||
                    (iu[4] == 0x08 && v->Lun == iu[9]))
                    v->Live = FALSE;
            }
            FkResponse(tag, 0x00, tag);
        } else {
            FkResponse(tag, 0x05, tag);
        }
        return;
    }
    Fk.BadIus++;
}

/* A task's next step of its own, before its data. */
static BOOLEAN FkAdvance(FK_TASK *t)
{
    if (!t->Live || t->Tmf)
        return FALSE;
    if (t->Phase == 3 && (LONG)(FkNow() - t->Due) >= 0) {
        FkSense(t, 0, FALSE);
        return TRUE;
    }
    if (t->Phase != 0)
        return FALSE;
    if (!Fk.DelayFinalOnly && Fk.DelayMs != 0 && Fk.DelayOpcode == t->Cdb[0] &&
        !(t->Cdb[0] == 0xA1 && (t->Cdb[1] & 0x10) != 0) &&
        !(t->Cdb[0] == 0x5B && (t->Cdb[1] & 0x01) != 0) &&
        !(t->Cdb[0] == 0x35 && (t->Cdb[1] & 0x02) != 0) &&
        (LONG)(FkNow() - t->Due) < 0)
        return FALSE;
    if ((t->Cdb[0] == 0xA1 && (t->Cdb[1] & 0x10) != 0 && Fk.RejectBlankImmed) ||
        (t->Cdb[0] == 0 && t->Lun == 0 && Fk.DeferredCode != 0)) {
        FK_IU *q;

        FkSense(t, 2, TRUE);
        q = &Fk.StatQ[Fk.StatCount - 1];
        if (t->Cdb[0] == 0xA1) {
            q->Bytes[31] = 0xCC; /* SKSV, C/D, BPV, bit 4 of CDB byte 1 */
            q->Bytes[33] = 1;
        } else {
            q->Bytes[16] = Fk.DeferredCode;
            if (Fk.DeferredCode == 0x73) {
                q->Length = 24;
                Put16(q->Bytes + 14, 8);
                memset(q->Bytes + 17, 0, 7);
                q->Bytes[17] = 3;
                q->Bytes[18] = 0x0C;
            }
        }
        return TRUE;
    }
    if (t->Cdb[0] == 0 && Fk.ProgressAscq != 0) {
        FkSpecialSense(t, 2, 4, Fk.ProgressAscq);
        return TRUE;
    }
    switch (t->Act) {
    case FK_ACT_SILENT:
        return FALSE;
    case FK_ACT_CHECK:
        FkSense(t, 0x02, TRUE);
        return TRUE;
    case FK_ACT_ATTENTION:
        FkSpecialSense(t, 6, 0x29, 0);
        return TRUE;
    case FK_ACT_PROBE_ATTENTION:
        FkSpecialSense(t, 6, Fk.AttentionAsc, 0);
        return TRUE;
    case FK_ACT_NO_MEDIUM:
        FkSpecialSense(t, 2, 0x3A, 0);
        return TRUE;
    case FK_ACT_NOT_READY:
        FkSpecialSense(t, 2, 0x04, Fk.NotReadyAscq);
        return TRUE;
    case FK_ACT_CLEAN_REFUSAL:
        FkSense(t, Fk.RefuseStatus, FALSE);
        return 1;
    case FK_ACT_BAD_OPCODE:
        FkBadOpcode(t);
        return TRUE;
    case FK_ACT_REFUSE:
        FkResponse(t->Tag, (UCHAR)Fk.RefuseCode, t->Tag);
        t->Phase = 2;
        return TRUE;
    case FK_ACT_WRONG_READY:
        FkReady(t, (BOOLEAN)!t->In);
        return TRUE;
    default:
        if (t->Length == 0) {
            FkSense(t, 0x00, FALSE);
            return TRUE;
        }
        if (Fk.Streamed && !Fk.StreamReady) {
            /* the data transfer went out with the command */
            t->Phase = 1;
            t->Ready = TRUE;
            return TRUE;
        }
        FkReady(t, t->In);
        return TRUE;
    }
}

/* A task whose READY was delivered, with its data transfer posted. */
static BOOLEAN FkData(FK_TASK *t)
{
    RDCUCL_PIPE *p;
    RDCUCL_XFER *x;
    ULONG n;

    if (!t->Live || t->Tmf || t->Phase != 1 || !t->Ready)
        return FALSE;
    if (t->Act == FK_ACT_CHECK_READY) {
        FkSense(t, 0x02, TRUE);
        return TRUE;
    }
    if (t->Act == FK_ACT_DATA_HANG || (!t->In && Fk.HoldDataOut))
        return FALSE;
    p = FkPipe(t->In ? Fk.EpIn : Fk.EpOut);
    if (p == NULL || p->Held)
        return FALSE;
    x = Fk.Streamed ? FakeLeQueuedOn(p, t->Tag) : p->Head;
    if (x == NULL)
        return FALSE;
    if (t->Act == FK_ACT_STALL) {
        t->Act = FK_ACT_SILENT;
        t->Phase = 0;
        FakeLeCompleteStream(p, Fk.Streamed ? t->Tag : 0, RDCUCL_E_STALL, 0);
        return TRUE;
    }
    if (t->In) {
        n = FkFill(t, (UCHAR *)x->Buffer, x->Length < t->Length ? x->Length : t->Length);
        if (t->Act == FK_ACT_SHORT)
            n = n > Fk.ShortBy ? n - Fk.ShortBy : 0;
    } else {
        n = x->Length;
        Fk.WriteLength = n < sizeof(Fk.WriteData) ? n : sizeof(Fk.WriteData);
        memcpy(Fk.WriteData, x->Buffer, Fk.WriteLength);
        if (t->Cdb[0] == 0x04 && n >= sizeof(Fk.FormatData))
            memcpy(Fk.FormatData, x->Buffer, sizeof(Fk.FormatData));
    }
    t->Phase = 2;
    FakeLeCompleteStream(p, Fk.Streamed ? t->Tag : 0, RDCUCL_OK, n);
    if (Fk.DelayFinalOnly && Fk.DelayMs != 0 && Fk.DelayOpcode == t->Cdb[0] &&
        (LONG)(FkNow() - t->Due) < 0) {
        t->Phase = 3;
    } else {
        FkSense(t, 0x00, FALSE);
    }
    return TRUE;
}

/* The oldest IU waiting for the status pipe, delivered into its read. */
static BOOLEAN FkDeliver(void)
{
    RDCUCL_PIPE *p = FkPipe(Fk.EpStatus);
    RDCUCL_XFER *x;
    FK_TASK *t;
    FK_IU iu;
    ULONG n, i, stream = 0;

    if (Fk.StatCount == 0 || p == NULL || p->Head == NULL || p->Held)
        return FALSE;
    /* Streamless, the oldest IU into the one read; streamed, the oldest
       IU whose tag's stream has a read posted. */
    x = NULL;
    for (i = 0; i < Fk.StatCount && x == NULL; i++) {
        stream = Fk.Streamed ? Get16(Fk.StatQ[i].Bytes + 2) : 0;
        x = FakeLeQueuedOn(p, stream);
    }
    if (x == NULL)
        return FALSE;
    i--;
    iu = Fk.StatQ[i];
    memmove(&Fk.StatQ[i], &Fk.StatQ[i + 1], (Fk.StatCount - 1 - i) * sizeof(FK_IU));
    Fk.StatCount--;
    n = iu.Length < x->Length ? iu.Length : x->Length;
    memcpy(x->Buffer, iu.Bytes, n);
    t = FkTaskOf(Get16(iu.Bytes + 2));
    if (t != NULL && (iu.Bytes[0] == 0x06 || iu.Bytes[0] == 0x07))
        t->Ready = TRUE;
    if (iu.Tag != 0 && (t = FkTaskOf(iu.Tag)) != NULL)
        t->Live = FALSE;            /* its final IU: the device ended it */
    FakeLeCompleteStream(p, stream, RDCUCL_OK, n);
    return TRUE;
}

void FkStep(void)
{
    RDCUCL_PIPE *cmd;
    RDCUCL_XFER *x;
    UCHAR iu[32];
    ULONG n, i;
    BOOLEAN more = TRUE;

    /* A port reset (or a cycle) ends every task and every IU the device
       had not delivered; each unit then owes its UNIT ATTENTIONs. */
    if (FakeLe.DevResets != Fk.SeenResets) {
        Fk.SeenResets = FakeLe.DevResets;
        Fk.PortResets++;
        for (i = 0; i < FK_TASKS; i++)
            Fk.Task[i].Live = FALSE;
        Fk.StatCount = 0;
        Fk.HeldGen = 0;
        for (i = 0; i < Fk.LunCount && i < FK_LUNS; i++)
            Fk.Attention[i] = Fk.ResetAttention;
    }
    while (more) {
        more = FALSE;
        if (!Fk.NoCancelWork && FakeLeCancelsPending() != 0) {
            FakeLeCancelWork();
            more = TRUE;
        }
        cmd = FkPipe(Fk.EpCommand);
        if (cmd != NULL && cmd->Head != NULL &&
            (ULONG)(size_t)cmd->Head->Lower[1] != Fk.HeldGen) {
            x = cmd->Head;
            n = x->Length < sizeof(iu) ? x->Length : sizeof(iu);
            memcpy(iu, x->Buffer, n);
            if (Fk.KeepTmfIu && iu[0] == 0x05) {
                /* read and answered, its transfer left with the layer
                   below, which cannot end it */
                Fk.HeldGen = (ULONG)(size_t)x->Lower[1];
                FakeLeKeep(cmd);
            } else if (Fk.HoldCommandIu && iu[0] == UAS_IU_COMMAND) {
                Fk.HeldGen = (ULONG)(size_t)x->Lower[1];
            } else {
                FakeLeComplete(cmd, RDCUCL_OK, x->Length);
            }
            FkTakeIu(iu, n);
            more = TRUE;
            /* Streamed, every IU on the command pipe is taken before any
               is answered, so the commands are live together. */
            if (Fk.Streamed)
                continue;
        }
        if (Fk.StreamDataLast) {
            /* every task advanced first, then the data moved from the
               newest task's slot down */
            for (i = 0; i < FK_TASKS; i++)
                if (FkAdvance(&Fk.Task[i]))
                    more = TRUE;
            for (i = FK_TASKS; i-- > 0;)
                if (FkData(&Fk.Task[i]))
                    more = TRUE;
        } else {
            for (i = 0; i < FK_TASKS; i++) {
                if (FkAdvance(&Fk.Task[i]))
                    more = TRUE;
                if (FkData(&Fk.Task[i]))
                    more = TRUE;
            }
        }
        if (FkDeliver())
            more = TRUE;
    }
}

/* At each virtual millisecond of the core's waits, in deferred context:
   the device, and the core's tick when it is due and asked for. */
static void FkHook(RDCUCL_HOST *host, PVOID context)
{
    (void)context;
    if (++Fk.Looks > FK_LOOK_LIMIT) {
        printf("fake device: an hour of waits in one scenario: a wait for ever\n");
        fflush(stdout);
        exit(3);
    }
    if (Fk.Off)
        return;
    FkStep();
    if (Fk.TickInHook && FkInst != NULL && host->TimerPending &&
        (LONG)(RdcuClClockMs() - host->TimerDue) >= 0) {
        host->TimerPending = FALSE;
        Fk.Ticks++;
        ClFhEnter(host, CLFH_ENT_DEFERRED);
        RdcuUasClass.Deferred(FkInst);
        ClFhLeave(host, CLFH_ENT_DEFERRED);
    }
}
