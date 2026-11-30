/*
 * rdcurtst.c - the host test of the Realtek USB card readers (design record
 * 0022, sections 7, 11 and 14; roadmap task 13.1): the class table of
 * src/manufacturer/storage/rtsxusb (rdcurtsx.c, its SD card rdcusdcd.c) on
 * the fake reader of tests/host/rdcurtfk.c, its card a target unit of the
 * storage unit core (src/basic/storage/rdcumsco.c), every request made
 * through the unit core as a host makes it.
 *
 * What it reads: the reader's attach, its name and identity and the unit
 * it makes (a target unit, a card reader's, removable); a card's set-up; a
 * read and a write and their data; a read split at 128 blocks; READ and
 * WRITE (6), (10), (12) and (16); a card addressed by bytes (SDSC); the
 * length check of 2^23 blocks into one block's buffer, refused with no data
 * stage and nothing written past the buffer; a buffer a byte short; a
 * block past the last; a count of 0; write protection; a card pulled and
 * put in, each a change told once (06h/28h) and no medium (02h/3Ah)
 * between; two requests queued before a change both refused; a card pulled
 * during a write answered no medium; a device reset, its end a change
 * whether it succeeded or not; an empty slot at attach; the device gone;
 * the detach, a queued request answered as a device gone, the instance
 * gone for good; a reset's gate refusing transfers, the card set up by the
 * work after it; a transfer kept, its buffer not written again or freed;
 * every allocation of the attach failing in turn; a register's answer cut
 * short; a target of the test's own whose bound is below one block; a
 * request queued as a card comes, before a due poll; and a card
 * exchanged between two polls of the switch, which is not seen (the
 * source's limit, read as it stands). Each check is
 * printed when it fails, and the last line counts them.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcurtfk.h"
#include "rdcusdcd.h"

static int checks;
static int failures;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", what);
    }
}

/* ------------------------------------------------------------------ */
/* the host's notices (rdcumsun.h)                                      */
/* ------------------------------------------------------------------ */

static RDCUMS_UNIT *Unit;
static int Arrived, Left, Changed;

void RdcuMsUnitArrived(RDCUCL_HOST *Host, RDCUMS_UNIT *u)
{
    check(Host == FakeRtHost, "a notice to the reader's host");
    Unit = u;
    Arrived++;
    /* the media work made by the target's work (RdcuMsTargetWork) */
    RdcuMsSetPoll(u, 0, RDCUMS_POLL_WORK);
}

void RdcuMsUnitLeft(RDCUCL_HOST *Host, RDCUMS_UNIT *u)
{
    (void)Host;
    check(u == Unit, "the unit that arrived leaves");
    Left++;
    Unit = NULL;
}

void RdcuMsMediumChanged(RDCUCL_HOST *Host, RDCUMS_UNIT *u)
{
    (void)Host;
    (void)u;
    Changed++;
}

/* ------------------------------------------------------------------ */
/* helpers                                                              */
/* ------------------------------------------------------------------ */

static RDCUCL_INST *Inst;
static UCHAR Sense[18];
static UCHAR Buf[0x30000];
static UCHAR Pattern[0x10000];

static void Put32(UCHAR *p, ULONG v)
{
    p[0] = (UCHAR)(v >> 24);
    p[1] = (UCHAR)(v >> 16);
    p[2] = (UCHAR)(v >> 8);
    p[3] = (UCHAR)v;
}

/* the unit's information, all 0 when no unit stands */
static void UnitInfo(RDCUMS_UNIT_INFO *info)
{
    memset(info, 0, sizeof(*info));
    check(Unit != NULL, "a unit stands");
    if (Unit != NULL) {
        RdcuMsUnitInfo(Unit, info);
    }
}

static RDCUCL_STATUS Attach(void)
{
    Unit = NULL;
    Arrived = Left = Changed = 0;
    Inst = NULL;
    return RdcuRtsxClass.Attach(FakeRtHost, FakeRtDev, 0, &Inst);
}

static void Work(void)
{
    ULONG nb = 0;
    if (Inst != NULL) {
        check(RdcuRtsxClass.Work(Inst, &nb) == RDCUCL_WORK_PASS_DONE, "the reader's work asks to be called again");
        check((LONG)(nb - FakeRt.Now) <= 500, "its next pass no later than the next poll");
        check((LONG)(nb - FakeRt.Now) > 0, "and not at once");
    }
}

/* a poll's time passed, then the work */
static void PollWork(void)
{
    FakeRt.Now += 600;
    Work();
}

static void Request(RDCUMS_REQ *r, UCHAR op, ULONG lba, ULONG count, void *data, ULONG len)
{
    memset(r, 0, sizeof(*r));
    r->Unit = Unit;
    r->Cdb[0] = op;
    switch (op) {
    case 0x08: case 0x0A:
        r->Cdb[1] = (UCHAR)((lba >> 16) & 0x1F);
        r->Cdb[2] = (UCHAR)(lba >> 8);
        r->Cdb[3] = (UCHAR)lba;
        r->Cdb[4] = (UCHAR)count;
        r->CdbLength = 6;
        break;
    case 0x28: case 0x2A:
        Put32(r->Cdb + 2, lba);
        r->Cdb[7] = (UCHAR)(count >> 8);
        r->Cdb[8] = (UCHAR)count;
        r->CdbLength = 10;
        break;
    case 0xA8: case 0xAA:
        Put32(r->Cdb + 2, lba);
        Put32(r->Cdb + 6, count);
        r->CdbLength = 12;
        break;
    case 0x88: case 0x8A:
        Put32(r->Cdb + 6, lba);
        Put32(r->Cdb + 10, count);
        r->CdbLength = 16;
        break;
    default:
        r->CdbLength = 6;
        break;
    }
    r->Direction = (UCHAR)((op & 0x02) && op != 0x12 && op != 0x5A && op != 0x1A ? RDCUMS_DIR_OUT :
                           (len != 0 ? RDCUMS_DIR_IN : RDCUMS_DIR_NONE));
    r->Data = data;
    r->DataLength = len;
    r->Sense = Sense;
    r->SenseRoom = sizeof(Sense);
}

static RDCUMS_REQ Rq;

/* one request run now, through the unit core; its sense key and code */
static UCHAR Run(UCHAR op, ULONG lba, ULONG count, void *data, ULONG len, UCHAR *asc)
{
    RDCUMS_UNIT_INFO info;
    Request(&Rq, op, lba, count, data, len);
    memset(Sense, 0, sizeof(Sense));
    if (Unit == NULL) {
        *asc = 0xFF;
        return 0xFF;
    }
    UnitInfo(&info);
    RdcuMsExecute(info.Inst, &Rq);
    *asc = 0;
    if (Rq.Status == (RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID)) {
        *asc = Sense[12];
        return (UCHAR)(Sense[2] & 0x0F);
    }
    return 0;
}

static int SameAsCard(const UCHAR *d, ULONG lba, ULONG blocks)
{
    ULONG b, i;
    for (b = 0; b < blocks; b++) {
        for (i = 0; i < 512; i++) {
            if (d[b * 512 + i] != FakeRtByte(lba + b, i)) {
                return 0;
            }
        }
    }
    return 1;
}

#define CSIZE_8G    16383UL         /* (16383 + 1) * 1024 blocks: 2^24, 8 GB */

static void Fresh(USHORT product, ULONG csize, int present)
{
    FakeRtReset(product, csize, present);
    check(Attach() == RDCUCL_OK, "the reader attaches");
    check(Inst != NULL && Arrived == 1 && Unit != NULL, "its unit arrives once");
}

static void Gone(void)
{
    if (Inst != NULL) {
        RdcuRtsxClass.Detach(Inst);
        Inst = NULL;
    }
}

/* ------------------------------------------------------------------ */
/* the tests                                                            */
/* ------------------------------------------------------------------ */

static void TestTable(void)
{
    ULONG i;
    check(RdcuRtsxClass.Version == RDCUCL_CONTRACT_VERSION, "the class table's version");
    check(strcmp(RdcuRtsxClass.Name, "card reader") == 0, "its name");
    check(RdcuRtsxClass.MatchCount == 3, "three ids");
    for (i = 0; i < RdcuRtsxClass.MatchCount; i++) {
        const RDCUCL_MATCH *m = &RdcuRtsxClass.Match[i];
        check(m->Fields == (RDCUCL_MATCH_CLASS | RDCUCL_MATCH_VENDOR | RDCUCL_MATCH_PRODUCT) && m->Class == 0xFF &&
              m->Vendor == 0x0BDA, "each the vendor-specific interface of 0BDA");
    }
    check(RdcuRtsxClass.Match[0].Product == 0x0129 && RdcuRtsxClass.Match[1].Product == 0x0139 &&
          RdcuRtsxClass.Match[2].Product == 0x0140, "0129, 0139 and 0140");
    check(RdcuRtsxClass.Detach != NULL && RdcuRtsxClass.Work != NULL && RdcuRtsxClass.ResetBegin != NULL &&
          RdcuRtsxClass.ResetRestore != NULL && RdcuRtsxClass.ResetEnd != NULL, "its entries");
}

static void TestAttach(void)
{
    RDCUMS_UNIT_INFO info;
    UCHAR asc;

    Fresh(0x0129, CSIZE_8G, 1);
    UnitInfo(&info);
    check(info.Protocol == RDCUMS_PROTOCOL_TARGET, "a target unit");
    check(info.Reader == 1, "a card reader's unit, never shown as fixed");
    check(info.Removable == 0x80 && info.Type == 0, "a removable disk");
    check(info.MediumReady == 1 && info.BlockSize == 512, "its card ready, 512-byte blocks");
    check(info.LastLba == (CSIZE_8G + 1) * 1024 - 1 && info.LastLbaHigh == 0, "the card's last block from its CSD");
    check(info.MaxXfer == 0x10000, "64 KB a command");
    check(info.Identity == ((0x0129UL << 12) ^ 0x0BDAUL), "the identity of an id with no serial number");
    check(memcmp(info.Inquiry + 8, "SD/MMC  ", 8) == 0 && memcmp(info.Inquiry + 16, "Realtek RTS5129", 15) == 0,
          "the unit's INQUIRY, the reader's name");
    check(FakeRt.Inits == 1, "the card set up once at attach");
    check(FakeRt.PipesOpen == 2, "the bulk pair open");
    check((FakeRt.Regs[0xFDA0] & 0x03) == 0x01, "the card's 4-bit bus");
    check(Run(0x00, 0, 0, NULL, 0, &asc) == 0 && Rq.Status == RDCUMS_S_SUCCESS, "TEST UNIT READY");
    check(Run(0x25, 0, 0, Buf, 8, &asc) == 0 && Buf[4] == 0 && Buf[6] == 2 && Buf[7] == 0, "READ CAPACITY(10)");
    check(FakeRt.LockTwice == 0, "the lock never taken twice");
    Gone();
    check(Left == 1 && FakeRt.PipesOpen == 0, "the detach: the unit leaves, the pipes closed");

    FakeRtReset(0x0140, CSIZE_8G, 1);
    FakeRt.Serial = 'A';
    check(Attach() == RDCUCL_OK && Unit != NULL, "an RTS5179 attaches");
    UnitInfo(&info);
    check(memcmp(info.Inquiry + 16, "Realtek RTS5179", 15) == 0, "its name");
    check(info.Identity == (((0x0140UL << 12) ^ ((ULONG)'A' << 20) ^ 0x0BDAUL) & 0x0FFFFFFFUL),
          "the serial number's first character in the identity");
    Gone();

    FakeRtReset(0x0139, CSIZE_8G, 1);
    check(Attach() == RDCUCL_OK && Unit != NULL, "an RTS5139 attaches");
    UnitInfo(&info);
    check(memcmp(info.Inquiry + 16, "Realtek RTS5139", 15) == 0, "its name");
    Gone();

    FakeRtReset(0x0129, CSIZE_8G, 1);
    FakeRt.Product = 0x0130;
    check(Attach() == RDCUCL_E_PARAM && Inst == NULL && Arrived == 0, "another product refused");
}

static void TestReadWrite(void)
{
    UCHAR asc;
    ULONG i, before;

    Fresh(0x0129, CSIZE_8G, 1);
    check(Run(0x28, 100, 8, Buf, 8 * 512, &asc) == 0 && Rq.Transferred == 4096, "READ(10) of 8 blocks");
    check(SameAsCard(Buf, 100, 8), "its data the card's");
    for (i = 0; i < 16 * 512; i++) {
        Pattern[i] = (UCHAR)(i * 3 + 1);
    }
    before = FakeRt.WriteCmds;
    check(Run(0x2A, 2000, 16, Pattern, 16 * 512, &asc) == 0 && Rq.Transferred == 8192, "WRITE(10) of 16 blocks");
    check(FakeRt.WriteCmds == before + 1, "one write command");
    check(FakeRtByte(2000, 0) == Pattern[0] && FakeRtByte(2015, 511) == Pattern[16 * 512 - 1], "on the card");
    memset(Buf, 0, 16 * 512);
    check(Run(0x28, 2000, 16, Buf, 16 * 512, &asc) == 0 && memcmp(Buf, Pattern, 16 * 512) == 0, "read back");

    before = FakeRt.ReadCmds;
    FakeRt.MaxMultiBlocks = 0;
    check(Run(0x28, 0, 200, Buf, 200 * 512, &asc) == 0 && Rq.Transferred == 200 * 512, "READ(10) of 200 blocks");
    check(SameAsCard(Buf, 0, 200), "its data");
    check(FakeRt.ReadCmds == before + 2 && FakeRt.MaxMultiBlocks == 128 && FakeRt.LastMultiBlocks == 72,
          "split at 128 blocks");

    check(Run(0x08, 0x1F0, 0, Buf, 256 * 512, &asc) == 0 && SameAsCard(Buf, 0x1F0, 256),
          "READ(6) of 0 blocks is 256");
    check(Run(0xA8, 0x7FFFFF, 3, Buf, 3 * 512, &asc) == 0 && SameAsCard(Buf, 0x7FFFFF, 3), "READ(12)");
    check(Run(0x88, 0xFFFFF0, 16, Buf, 16 * 512, &asc) == 0 && SameAsCard(Buf, 0xFFFFF0, 16), "READ(16)");
    check(Run(0x8A, 50, 1, Pattern, 512, &asc) == 0 && FakeRtByte(50, 7) == Pattern[7], "WRITE(16)");
    check(Run(0xAA, 51, 1, Pattern + 512, 512, &asc) == 0 && FakeRtByte(51, 9) == Pattern[521], "WRITE(12)");
    check(Run(0x0A, 52, 1, Pattern + 1024, 512, &asc) == 0 && FakeRtByte(52, 3) == Pattern[1027], "WRITE(6)");

    before = FakeRt.DataStages;
    check(Run(0x28, 10, 0, Buf, 0, &asc) == 0 && FakeRt.DataStages == before, "a count of 0: nothing moved");
    check(Run(0x28, (CSIZE_8G + 1) * 1024, 1, Buf, 512, &asc) == 5 && asc == 0x21, "past the last block: 21h");
    check(Run(0x28, (CSIZE_8G + 1) * 1024 - 2, 3, Buf, 3 * 512, &asc) == 5 && asc == 0x21,
          "a run past the last block: 21h");
    check(Run(0x28, (CSIZE_8G + 1) * 1024 - 1, 1, Buf, 512, &asc) == 0 &&
          SameAsCard(Buf, (CSIZE_8G + 1) * 1024 - 1, 1), "the last block read");
    before = FakeRt.DataStages;
    check(Run(0x28, 0, 3, Buf, 3 * 512 - 1, &asc) == 5 && asc == 0x24 && FakeRt.DataStages == before,
          "a buffer a byte short: 24h, nothing moved");
    Gone();

    /* an SDSC card: addressed by bytes */
    FakeRtReset(0x0129, 4095, 1);
    FakeRt.HighCap = 0;
    check(Attach() == RDCUCL_OK && Unit != NULL, "an SDSC card's reader attaches");
    check(Run(0x28, 5, 2, Buf, 1024, &asc) == 0 && SameAsCard(Buf, 5, 2), "an SDSC card read by byte address");
    Gone();
}

/* The fix of WINUSB 1.4-pre's SdScsi: "Len < cnt * 512" wraps at 2^23
   blocks, and a read of 2^23 blocks into one block's buffer passed it */
static void TestLengthCheck(void)
{
    UCHAR asc;
    ULONG before, i;
    int kept = 1;

    Fresh(0x0129, CSIZE_8G, 1);
    before = FakeRt.DataStages;
    /* a wrong copy that passes the old test moves one chunk, then stops */
    FakeRt.DataStagesMax = before + 1;
    memset(Buf, 0xA5, sizeof(Buf));
    check(Run(0xA8, 0, 0x800000UL, Buf, 512, &asc) == 5 && asc == 0x24, "2^23 blocks into 512 bytes: 24h");
    check(FakeRt.DataStages == before, "no data stage");
    for (i = 512; i < sizeof(Buf); i++) {
        if (Buf[i] != 0xA5) {
            kept = 0;
            break;
        }
    }
    check(kept, "nothing written past the buffer");
    check(Run(0xA8, 0, 0x800001UL, Buf, 512, &asc) == 5 && asc == 0x24 && FakeRt.DataStages == before,
          "2^23 + 1 blocks into 512 bytes: 24h");
    check(Run(0x88, 0, 0x800000UL, Buf, 1024, &asc) == 5 && asc == 0x24 && FakeRt.DataStages == before,
          "READ(16) of 2^23 blocks into 1,024 bytes: 24h");
    check(Run(0xAA, 0, 0x800000UL, Buf, 512, &asc) == 5 && asc == 0x24 && FakeRt.DataStages == before,
          "WRITE(12) of 2^23 blocks from 512 bytes: 24h");
    FakeRt.DataStagesMax = 0;
    check(Run(0xA8, 0x800000UL, 2, Buf, 1024, &asc) == 0 && SameAsCard(Buf, 0x800000UL, 2),
          "a read past 2^23 blocks on the card, its buffer whole");
    Gone();
}

static void TestProtect(void)
{
    UCHAR asc;
    RDCUMS_UNIT_INFO info;

    FakeRtReset(0x0129, CSIZE_8G, 1);
    FakeRt.WriteProtect = 1;
    check(Attach() == RDCUCL_OK && Unit != NULL, "a protected card's reader attaches");
    UnitInfo(&info);
    check(info.WriteProtect == 1, "the unit protected (MODE SENSE)");
    check(Run(0x2A, 0, 1, Pattern, 512, &asc) == 7 && asc == 0x27, "a write: DATA PROTECT 27h");
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 0, "a read goes");
    Gone();
}

static void Done(RDCUMS_REQ *r);

static void TestChange(void)
{
    UCHAR asc;
    RDCUMS_UNIT_INFO info;
    RDCUMS_REQ q;
    int c0;

    Fresh(0x0129, CSIZE_8G, 1);
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 0, "a read before the change");
    c0 = Changed;
    FakeRtPull();
    PollWork();
    UnitInfo(&info);
    check(info.MediumReady == 0 && Changed == c0 + 1, "the card pulled: no medium, the host told");
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 6 && asc == 0x28, "the next request: 06h/28h");
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 2 && asc == 0x3A, "then 02h/3Ah, no medium");
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 2 && asc == 0x3A, "and again, told once");

    FakeRtInsert(0x55);
    PollWork();
    UnitInfo(&info);
    check(info.MediumReady == 1 && FakeRt.Inits == 2, "the card put in: set up, read again");
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 6 && asc == 0x28, "the next request: 06h/28h");
    check(Run(0x28, 0, 4, Buf, 2048, &asc) == 0 && SameAsCard(Buf, 0, 4), "then the new card's blocks");
    check(Run(0x28, 4, 1, Buf, 512, &asc) == 0 && SameAsCard(Buf, 4, 1), "and again: the card's coming told once");
    check(FakeRt.LockTwice == 0, "the lock never taken twice");

    /* a host's own poll due as the card comes: its coming told once */
    RdcuMsSetPoll(Unit, 100, RDCUMS_POLL_WORK);
    FakeRtPull();
    PollWork();
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 6 && asc == 0x28, "a pull told");
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 2 && asc == 0x3A, "then no medium");
    FakeRtInsert(0x57);
    Request(&q, 0x28, 0, 1, Buf, 512);
    q.Complete = Done;
    UnitInfo(&info);
    check(RdcuMsSubmit(info.Inst, &q) == RDCUCL_OK, "a request queued as the card comes");
    PollWork();
    check(q.Status == (RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID) && q.Sense[2] == 6 && q.Sense[12] == 0x28,
          "the card's coming told to it, before the due poll");
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 0, "once: the due poll counts no second change");
    RdcuMsSetPoll(Unit, 0, RDCUMS_POLL_WORK);

    /* a card exchanged between two polls of the switch is not seen: the
       source's limit, read here as it stands (record 0022, section 11,
       risk 8) */
    c0 = Changed;
    FakeRtPull();
    FakeRtInsert(0x56);
    PollWork();
    check(Changed == c0, "a card exchanged between two polls: the host not told");
    check(Run(0x28, 0, 1, Buf, 512, &asc) != 6, "nor the next request (the limit as it stands)");
    Gone();
}

static int Completions;
static void Done(RDCUMS_REQ *r)
{
    (void)r;
    Completions++;
}

static void TestQueue(void)
{
    UCHAR asc;
    RDCUMS_UNIT_INFO info;
    RDCUMS_REQ q1, q2, q3;
    ULONG writes;

    Fresh(0x0129, CSIZE_8G, 1);
    UnitInfo(&info);
    Completions = 0;
    Request(&q1, 0x28, 0, 1, Buf, 512);
    Request(&q2, 0x2A, 7, 1, Pattern, 512);
    q1.Complete = Done;
    q2.Complete = Done;
    check(RdcuMsSubmit(info.Inst, &q1) == RDCUCL_OK && RdcuMsSubmit(info.Inst, &q2) == RDCUCL_OK,
          "two requests queued for the first card");
    writes = FakeRt.WriteCmds;
    FakeRtPull();
    /* the work's poll sees the pull, then runs the queue */
    PollWork();
    check(Completions == 2, "both completed by the work");
    check(q1.Status == (RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID) && q1.Sense[2] == 6 && q1.Sense[12] == 0x28,
          "the first refused 06h/28h");
    check(q2.Status == (RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID) && q2.Sense[2] == 6 && q2.Sense[12] == 0x28,
          "the second refused 06h/28h, every one and not only the first");
    check(FakeRt.WriteCmds == writes, "the queued write not run");
    FakeRtInsert(0x66);
    PollWork();
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 6 && asc == 0x28, "the card's coming told at the next request");
    Request(&q3, 0x28, 0, 2, Buf, 1024);
    q3.Complete = Done;
    check(RdcuMsSubmit(info.Inst, &q3) == RDCUCL_OK, "a request queued after the change");
    Work();
    check(Completions == 3 && q3.Status == RDCUMS_S_SUCCESS && SameAsCard(Buf, 0, 2), "runs on the new card");
    Gone();
}

static void TestPullDuringWrite(void)
{
    UCHAR asc;
    RDCUMS_UNIT_INFO info;
    ULONG i;

    Fresh(0x0129, CSIZE_8G, 1);
    for (i = 0; i < 8 * 512; i++) {
        Pattern[i] = (UCHAR)i;
    }
    FakeRt.PullAtStage = FakeRt.DataStages + 1;
    check(Run(0x2A, 300, 8, Pattern, 8 * 512, &asc) == 2 && asc == 0x3A,
          "a card pulled during a write: 02h/3Ah, no medium");
    UnitInfo(&info);
    check(info.MediumReady == 0, "the unit's medium not ready");
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 2 && asc == 0x3A, "the next request: no medium");
    FakeRtInsert(0x77);
    PollWork();
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 6 && asc == 0x28, "a card put in after it: 06h/28h");
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 0 && SameAsCard(Buf, 0, 1), "then read");
    Gone();
}

/* the fake's hook: a peer's reset begins beside the work */
static void PeerResetBegins(void)
{
    FakeRt.Gated = 1;
    RdcuRtsxClass.ResetBegin(Inst);
}

static void TestReset(void)
{
    UCHAR asc;
    int inits;
    ULONG opens, wakes;

    Fresh(0x0129, CSIZE_8G, 1);
    if (Inst == NULL) {
        return;
    }
    inits = FakeRt.Inits;
    opens = FakeRt.Opens;
    /* the gate: every transfer refused from the begin to the end */
    FakeRt.Gated = 1;
    RdcuRtsxClass.ResetBegin(Inst);
    check(FakeRt.PipesOpen == 0, "a reset's begin closes the pipes");
    check(RdcuRtsxClass.ResetRestore(Inst) == RDCUCL_OK, "the restore, sending no transfer");
    check(FakeRt.PipesOpen == 2 && FakeRt.Opens == opens + 2, "the pipes opened again");
    check(FakeRt.Inits == inits, "the card not set up while gated");
    FakeRt.Gated = 0;
    wakes = FakeRt.Wakes;
    RdcuRtsxClass.ResetEnd(Inst, RDCUCL_OK);
    check(FakeRt.Wakes == wakes + 1, "the end asks for the work");
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 2 && asc == 0x04, "before the work: not ready, becoming ready");
    Work();
    check(FakeRt.Inits == inits + 1, "the work sets the card up again");
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 6 && asc == 0x28, "a reset's end a change: 06h/28h");
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 0 && SameAsCard(Buf, 0, 1), "then read");
    check(Run(0x28, 1, 1, Buf, 512, &asc) == 0 && SameAsCard(Buf, 1, 1), "and again: the change told once");

    FakeRt.Gated = 1;
    RdcuRtsxClass.ResetBegin(Inst);
    FakeRt.OpenFailAt = FakeRt.Opens + 2;           /* the second of the pair */
    check(RdcuRtsxClass.ResetRestore(Inst) != RDCUCL_OK, "a restore that fails");
    FakeRt.Gated = 0;
    RdcuRtsxClass.ResetEnd(Inst, RDCUCL_E_IO);
    check(FakeRt.PipesOpen == 0, "a failed reset's end closes what was opened");
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 6 && asc == 0x28, "a failed reset's end a change too: 06h/28h");
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 2 && asc == 0x04, "then not ready, the reader still resetting");
    FakeRt.Now += 2000;
    Work();                                         /* its next pass not at once, no poll made */
    Gone();

    /* a peer's reset begun while the work sets the card up after an
       earlier one: the earlier set-up not told to the card */
    Fresh(0x0129, CSIZE_8G, 1);
    if (Inst == NULL) {
        return;
    }
    FakeRt.Gated = 1;
    RdcuRtsxClass.ResetBegin(Inst);
    check(RdcuRtsxClass.ResetRestore(Inst) == RDCUCL_OK, "a first reset's restore");
    FakeRt.Gated = 0;
    RdcuRtsxClass.ResetEnd(Inst, RDCUCL_OK);
    FakeRt.Hook = PeerResetBegins;
    FakeRt.HookAt = FakeRt.Submits + 3;            /* inside the work's set-up */
    Work();
    check(FakeRt.HookAt == 0, "a second reset begun inside the set-up");
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 2 && asc == 0x04, "the card still resetting: the first set-up not told");
    check(RdcuRtsxClass.ResetRestore(Inst) == RDCUCL_OK, "the second reset's restore");
    FakeRt.Gated = 0;
    RdcuRtsxClass.ResetEnd(Inst, RDCUCL_OK);
    Work();
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 6 && asc == 0x28, "its own set-up told: 06h/28h");
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 0 && SameAsCard(Buf, 0, 1), "then read");
    Gone();
}

static void TestEmptyAndGone(void)
{
    UCHAR asc;
    RDCUMS_UNIT_INFO info;
    RDCUMS_REQ q;

    Fresh(0x0129, CSIZE_8G, 0);
    UnitInfo(&info);
    check(info.MediumReady == 0 && info.Reader == 1, "an empty slot at attach: a unit, a reader's");
    check(FakeRt.Inits == 0, "no card set up");
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 2 && asc == 0x3A, "a read: 02h/3Ah");
    FakeRtInsert(0x11);
    PollWork();
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 6 && asc == 0x28, "a card put in: 06h/28h");
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 0 && SameAsCard(Buf, 0, 1), "then read");

    UnitInfo(&info);
    Request(&q, 0x28, 0, 1, Buf, 512);
    q.Complete = Done;
    Completions = 0;
    check(RdcuMsSubmit(info.Inst, &q) == RDCUCL_OK, "a request queued before the detach");
    Gone();
    check(Completions == 1 && q.Status == RDCUMS_S_NO_DEVICE, "answered as a device gone at the detach");
    check(Left == 1, "the unit left");

    Fresh(0x0129, CSIZE_8G, 1);
    FakeRt.Gone = 1;
    Run(0x28, 0, 1, Buf, 512, &asc);
    check(Rq.Status == RDCUMS_S_NO_DEVICE, "the device gone: a request answered so");
    UnitInfo(&info);
    check(info.Gone == 1, "the instance gone for good");
    Run(0x12, 0, 0, Buf, 36, &asc);
    check(Rq.Status == RDCUMS_S_NO_DEVICE, "an INQUIRY after it answered as a device gone too");
    Request(&q, 0x28, 0, 1, Buf, 512);
    q.Complete = Done;
    check(RdcuMsSubmit(info.Inst, &q) == RDCUCL_E_REFUSED, "a request refused by the gone instance");
    Gone();
}

/* a target of the test's own, its bound below one block */
static ULONG OwnReads;
static int OwnCommand(void *Context, const UCHAR *Cdb, UCHAR CdbLength, UCHAR Direction, ULONG Length,
                      UCHAR *Data, ULONG *Done, UCHAR *Sense)
{
    UCHAR b[36];
    ULONG n;
    (void)Context;
    (void)CdbLength;
    (void)Direction;
    memset(b, 0, sizeof(b));
    *Done = 0;
    switch (Cdb[0]) {
    case 0x12:
        b[1] = 0x80;
        b[4] = 31;
        n = 36;
        break;
    case 0x00:
        return RDCUMS_TG_OK;
    case 0x25:
        Put32(b, 999);
        Put32(b + 4, 512);
        n = 8;
        break;
    case 0x1A: case 0x5A:
        n = 8;
        break;
    case 0x28: case 0x2A:
        OwnReads++;
        *Done = Length;
        return RDCUMS_TG_OK;
    default:
        RdcuMsTargetSense(Sense, 0x05, 0x20, 0);
        return RDCUMS_TG_FAILED;
    }
    n = n < Length ? n : Length;
    if (Data != NULL) {
        memcpy(Data, b, n);
    }
    *Done = n;
    return RDCUMS_TG_OK;
}

static const RDCUMS_TARGET_OPS OwnOps = { OwnCommand };

/* a transfer the layer below keeps: its buffer never written again or freed */
static void TestKept(void)
{
    UCHAR asc;
    RDCUMS_UNIT_INFO info;
    ULONG k;
    int clean = 1, kept = 0;

    Fresh(0x0129, CSIZE_8G, 1);
    /* a read's fifth transfer: the data command's packet (the card's
       presence read and the read command go before it), a stop to follow */
    FakeRt.KeepAt = FakeRt.Submits + 5;
    Run(0x28, 0, 8, Buf, 8 * 512, &asc);
    check(FakeRt.KeptBuf != NULL, "a transfer kept");
    check(Rq.Status == RDCUMS_S_NO_DEVICE, "the read answered as a device gone");
    check(FakeRt.KeptBuf != NULL && FakeRt.KeptLen != 0 &&
          memcmp(FakeRt.KeptBuf, FakeRt.KeptCopy, FakeRt.KeptLen) == 0,
          "the kept buffer not written again");
    UnitInfo(&info);
    check(info.Gone == 1, "the instance gone");
    PollWork();
    check(FakeRt.KeptBuf != NULL && FakeRt.KeptLen != 0 &&
          memcmp(FakeRt.KeptBuf, FakeRt.KeptCopy, FakeRt.KeptLen) == 0,
          "nor by the work's poll");
    Gone();
    check(FakeRt.KeptFreed == 0, "nor freed at the detach");
    check(Left == 1, "the unit left");

    /* each transfer of a read kept in turn (the presence read, the command,
       the data command, the data, its answer, the stop, the FIFO's flush),
       and each of an attach (the chip's set-up, the card's, the unit's) */
    for (k = 1; k <= 12; k++) {
        Fresh(0x0129, CSIZE_8G, 1);
        FakeRt.KeepAt = FakeRt.Submits + k;
        Run(0x28, 0, 8, Buf, 8 * 512, &asc);
        PollWork();
        if (FakeRt.KeptBuf != NULL) {
            kept++;
            if (memcmp(FakeRt.KeptBuf, FakeRt.KeptCopy, FakeRt.KeptLen) != 0) {
                clean = 0;
            }
        }
        Gone();
        if (FakeRt.KeptFreed != 0) {
            clean = 0;
        }
    }
    for (k = 1; k <= 60; k++) {
        FakeRtReset(0x0129, CSIZE_8G, 1);
        FakeRt.KeepAt = k;
        Inst = NULL;
        Unit = NULL;
        Arrived = Left = 0;
        if (RdcuRtsxClass.Attach(FakeRtHost, FakeRtDev, 0, &Inst) == RDCUCL_OK) {
            if (FakeRt.KeptBuf != NULL) {
                clean = 0;                          /* an attach that kept a transfer stands */
            }
            Gone();
            continue;
        }
        if (FakeRt.KeptBuf != NULL) {
            kept++;
            if (memcmp(FakeRt.KeptBuf, FakeRt.KeptCopy, FakeRt.KeptLen) != 0 || FakeRt.KeptFreed != 0 ||
                Arrived != Left) {
                clean = 0;
            }
        }
    }
    check(kept >= 20, "transfers kept at every step of a read and of an attach");
    check(clean, "no kept buffer written again or freed, no attach standing on one");
}

/* every allocation of the attach failing in turn: the attach fails and
   keeps nothing; then one that succeeds */
static void TestAllocations(void)
{
    ULONG n;
    int ok = 0;

    for (n = 1; n < 40 && !ok; n++) {
        FakeRtReset(0x0129, CSIZE_8G, 1);
        FakeRt.FailAllocAt = n;
        Unit = NULL;
        Arrived = Left = Changed = 0;
        Inst = NULL;
        if (RdcuRtsxClass.Attach(FakeRtHost, FakeRtDev, 0, &Inst) == RDCUCL_OK) {
            ok = 1;
            check(n > 7, "the reader's, the card's and the unit's memory each taken before");
            check(Unit != NULL, "the attach that succeeds has its unit");
            Gone();
            check(FakeRt.Allocs == FakeRt.Frees, "and the detach gives it all back");
        } else {
            check(Inst == NULL && FakeRt.Allocs == FakeRt.Frees && FakeRt.PipesOpen == 0,
                  "an allocation refused: the attach fails, keeping nothing");
            check(Arrived == Left, "no unit left standing");
        }
    }
    check(ok, "the attach succeeds once memory is there");

    for (n = 1; n <= 4; n++) {
        /* the chip's four register reads: its version, its package, its
           model and its clock mode */
        FakeRtReset(0x0129, CSIZE_8G, 1);
        FakeRt.ShortAt = n;
        Inst = NULL;
        check(RdcuRtsxClass.Attach(FakeRtHost, FakeRtDev, 0, &Inst) != RDCUCL_OK && Inst == NULL,
              "a register's answer cut short: the chip's set-up fails");
        check(FakeRt.Allocs == FakeRt.Frees && FakeRt.PipesOpen == 0, "keeping nothing");
    }
}

static void TestOwnTarget(void)
{
    UCHAR asc;
    RDCUMS_UNIT *u;
    RDCUMS_UNIT_INFO info;

    FakeRtReset(0x0129, CSIZE_8G, 1);
    Unit = NULL;
    Arrived = Left = 0;
    u = RdcuMsTargetAttach(FakeRtHost, "own", 7, 256, &OwnOps, NULL);
    check(u != NULL && Unit == u && Arrived == 1, "a target of 256 bytes a command attaches");
    if (u == NULL) {
        return;
    }
    UnitInfo(&info);
    check(info.MaxXfer == 256 && info.BlockSize == 512 && info.Identity == 7, "its bound, block and identity");
    OwnReads = 0;
    check(Run(0x28, 0, 1, Buf, 512, &asc) == 5 && asc == 0x24, "a block larger than its bound: 24h");
    check(OwnReads == 0, "nothing sent past its bound");
    RdcuMsTargetChanged(u);
    check(Run(0x00, 0, 0, NULL, 0, &asc) == 6 && asc == 0x28, "its module's change told");
    check(Run(0x00, 0, 0, NULL, 0, &asc) == 0, "then ready");
    check(Run(0x00, 0, 0, NULL, 0, &asc) == 0, "once: the medium's coming at a command no second change");
    RdcuMsTargetDetach(u);
    check(Left == 1, "it leaves");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_ARGS(rdcurtstBody)
{
    FakeRt.Verbose = (argc > 1 && strcmp(argv[1], "-v") == 0);
    (void)argv;
    TestTable();
    TestAttach();
    TestReadWrite();
    TestLengthCheck();
    TestProtect();
    TestChange();
    TestQueue();
    TestPullDuringWrite();
    TestReset();
    TestEmptyAndGone();
    TestOwnTarget();
    TestKept();
    TestAllocations();
    printf("rdcurtst: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
