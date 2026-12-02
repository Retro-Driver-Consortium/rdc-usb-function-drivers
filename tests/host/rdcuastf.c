/*
 * rdcuastf.c - host test of the UAS WDM front end's field map
 * (src/basic/uas/rdcuasfm.c; design record 0037, sections 5 and 11): an
 * SRB through the storage front end's SRB part (rdcumsfs.c) with the UAS
 * core's direction table (UasCdbDataDirection) into the UAS core's
 * request, every field; the answer back, the kept number among the
 * statuses; both status maps an IRP completes by, every row; the data's
 * place inside an MDL. Built and run by scripts/test-uasfe.ps1 with
 * MSVC 6.0, Open Watcom 2 and GCC, linked with rdcuasfm.c, rdcumsfs.c and
 * rdcuasiu.c, beside deliberately broken copies of rdcuasfm.c that it must
 * fail.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "../../src/basic/uas/rdcuasfm.h"
#include "rdcuasth.h"

static void srb_init(RDCUMS_FS_SRB *s, const UCHAR *cdb, unsigned char len)
{
    memset(s, 0, sizeof(*s));
    s->Function = RDCUMS_FS_FN_EXECUTE_SCSI;
    s->Cdb = cdb;
    s->CdbLength = len;
    s->SenseInfoBufferLength = 18;
    s->HasSense = 1;
}

static void req_init(RDCUUAS_REQ *r)
{
    memset(r, 0xA5, sizeof(*r));
    r->Lun = 3;
    r->Buffer = (PVOID)r;
    r->Complete = NULL;
    r->Context = (PVOID)&r->Context;
}

static unsigned long plan_of(const RDCUMS_FS_SRB *s, RDCUMS_FS_PLAN *p)
{
    return RdcuMsFsPlan(s, (unsigned int)RDCUUAS_FM_SENSE,
                        UasCdbDataDirection, p);
}

static void test_request(void)
{
    static const UCHAR read10[10] = { 0x28, 0, 0, 0, 0, 8, 0, 0, 1, 0 };
    static const UCHAR write10[10] = { 0x2A, 0, 0, 0, 0, 9, 0, 0, 2, 0 };
    static const UCHAR tur[6] = { 0 };
    static const UCHAR read16[16] = { 0x88, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
    UCHAR sense[RDCUUAS_FM_SENSE];
    RDCUMS_FS_SRB s;
    RDCUMS_FS_PLAN p;
    RDCUUAS_REQ r;
    ULONG i;

    srb_init(&s, read10, 10);
    s.SrbFlags = RDCUMS_FS_FL_DATA_IN;
    s.DataTransferLength = 4096;
    s.HasData = 1;
    s.TimeOutValue = 10;
    CHECK_EQ(plan_of(&s, &p), RDCUMS_FS_GO, "READ (10) planned");
    req_init(&r);
    RdcuUasFmRequest(&p, s.SrbFlags, sense, &r);
    CHECK(memcmp(r.Cdb, read10, 10) == 0, "the CDB copied");
    for (i = 10; i < RDCUUAS_CDB_MAX && r.Cdb[i] == 0; i++) {
    }
    CHECK_EQ(i, RDCUUAS_CDB_MAX, "the CDB's bytes past its length 0");
    CHECK_EQ(r.CdbLength, 10, "the CDB's length");
    CHECK_EQ(r.Direction, UAS_DIR_IN, "in");
    CHECK_EQ(r.Length, 4096, "the length");
    CHECK_EQ(r.Attribute, UAS_TASK_SIMPLE, "no queue action: simple");
    CHECK_EQ(r.TimeoutS, 10, "the seconds unchanged");
    CHECK_EQ(r.Flags, 0, "sense wanted");
    CHECK(r.Sense == sense, "the front end's sense room");
    CHECK_EQ(r.SenseRoom, RDCUUAS_FM_SENSE, "252 bytes of room");
    CHECK_EQ(r.SrbStatus, 0, "the answer cleared: status");
    CHECK_EQ(r.ScsiStatus, 0, "the answer cleared: SCSI status");
    CHECK_EQ(r.SenseLength, 0, "the answer cleared: sense length");
    CHECK_EQ(r.Transferred, 0, "the answer cleared: bytes");
    CHECK_EQ(r.Lun, 3, "the unit left as the caller set it");
    CHECK(r.Buffer == (PVOID)&r && r.Context == (PVOID)&r.Context && r.Complete == NULL,
          "the buffer, the completion and the context left as the caller set them");

    srb_init(&s, write10, 10);
    s.SrbFlags = RDCUMS_FS_FL_DATA_OUT | RDCUMS_FS_FL_NO_AUTOSENSE | RDCUMS_FS_FL_QUEUE_ACTION;
    s.QueueAction = RDCUMS_FS_Q_HEAD;
    s.DataTransferLength = 512;
    s.HasData = 1;
    s.TimeOutValue = 0xFFFFFFFFUL;
    CHECK_EQ(plan_of(&s, &p), RDCUMS_FS_GO, "WRITE (10) planned");
    req_init(&r);
    RdcuUasFmRequest(&p, s.SrbFlags, sense, &r);
    CHECK_EQ(r.Direction, UAS_DIR_OUT, "out");
    CHECK_EQ(r.Attribute, UAS_TASK_HEAD_OF_QUEUE, "21h: head of queue");
    CHECK_EQ(r.Flags, RDCUUAS_RF_NO_SENSE, "autosense off: no sense");
    CHECK_EQ(r.TimeoutS, 0xFFFFFFFFUL, "the seconds unchanged, the core holds them");

    s.QueueAction = RDCUMS_FS_Q_ORDERED;
    (void)plan_of(&s, &p);
    RdcuUasFmRequest(&p, s.SrbFlags, sense, &r);
    CHECK_EQ(r.Attribute, UAS_TASK_ORDERED, "22h: ordered");
    s.QueueAction = RDCUMS_FS_Q_SIMPLE;
    (void)plan_of(&s, &p);
    RdcuUasFmRequest(&p, s.SrbFlags, sense, &r);
    CHECK_EQ(r.Attribute, UAS_TASK_SIMPLE, "20h: simple");
    s.QueueAction = RDCUMS_FS_Q_ORDERED;
    s.SrbFlags &= ~RDCUMS_FS_FL_QUEUE_ACTION;
    (void)plan_of(&s, &p);
    RdcuUasFmRequest(&p, s.SrbFlags, sense, &r);
    CHECK_EQ(r.Attribute, UAS_TASK_SIMPLE, "22h with the flag off: simple");

    /* the bypass of a locked queue: past the engine's hold (record 0046,
       section 2), beside the sense flag */
    s.SrbFlags |= RDCUMS_FS_FL_BYPASS_LOCKED;
    (void)plan_of(&s, &p);
    RdcuUasFmRequest(&p, s.SrbFlags, sense, &r);
    CHECK_EQ(r.Flags, RDCUUAS_RF_NO_SENSE | RDCUUAS_RF_PAST_HOLD, "the bypass: past the hold, no sense kept");
    s.SrbFlags &= ~RDCUMS_FS_FL_NO_AUTOSENSE;
    (void)plan_of(&s, &p);
    RdcuUasFmRequest(&p, s.SrbFlags, sense, &r);
    CHECK_EQ(r.Flags, RDCUUAS_RF_PAST_HOLD, "the bypass alone: past the hold");
    s.SrbFlags &= ~RDCUMS_FS_FL_BYPASS_LOCKED;
    (void)plan_of(&s, &p);
    RdcuUasFmRequest(&p, s.SrbFlags, sense, &r);
    CHECK_EQ(r.Flags, 0, "no bypass: not past the hold");

    /* both bits: the direction from the UAS core's table */
    srb_init(&s, read10, 10);
    s.SrbFlags = RDCUMS_FS_FL_DATA_IN | RDCUMS_FS_FL_DATA_OUT;
    s.DataTransferLength = 1024;
    s.HasData = 1;
    CHECK_EQ(plan_of(&s, &p), RDCUMS_FS_GO, "unspecified direction planned by the table");
    RdcuUasFmRequest(&p, s.SrbFlags, sense, &r);
    CHECK_EQ(r.Direction, UAS_DIR_IN, "READ (10) in by the table");

    srb_init(&s, tur, 6);
    CHECK_EQ(plan_of(&s, &p), RDCUMS_FS_GO, "TEST UNIT READY planned");
    RdcuUasFmRequest(&p, s.SrbFlags, sense, &r);
    CHECK_EQ(r.Direction, UAS_DIR_NONE, "no data: none");
    CHECK_EQ(r.Length, 0, "no data: length 0");
    CHECK_EQ(r.TimeoutS, 0, "no timeout: 0, the core's own");

    srb_init(&s, read16, 16);
    s.SrbFlags = RDCUMS_FS_FL_DATA_IN;
    s.DataTransferLength = 1;
    s.HasData = 1;
    (void)plan_of(&s, &p);
    RdcuUasFmRequest(&p, s.SrbFlags, sense, &r);
    CHECK(memcmp(r.Cdb, read16, 16) == 0 && r.CdbLength == 16, "a CDB of 16 bytes whole");
}

static void test_answer(void)
{
    static const UCHAR read10[10] = { 0x28, 0, 0, 0, 0, 8, 0, 0, 1, 0 };
    UCHAR sense[RDCUUAS_FM_SENSE];
    RDCUMS_FS_SRB s;
    RDCUMS_FS_PLAN p;
    RDCUMS_FS_ANSWER a;
    RDCUUAS_REQ r;

    srb_init(&s, read10, 10);
    s.SrbFlags = RDCUMS_FS_FL_DATA_IN;
    s.DataTransferLength = 4096;
    s.HasData = 1;
    (void)plan_of(&s, &p);
    req_init(&r);
    RdcuUasFmRequest(&p, s.SrbFlags, sense, &r);

    r.SrbStatus = RDCUUAS_SRB_SUCCESS;
    r.ScsiStatus = 0;
    r.SenseLength = 0;
    r.Transferred = 4096;
    RdcuUasFmAnswer(&s, &p, &r, &a);
    CHECK_EQ(a.SrbStatus, RDCUUAS_SRB_SUCCESS, "success passed");
    CHECK_EQ(a.DataTransferLength, 4096, "the bytes moved");
    CHECK_EQ(a.Kept, 0, "not kept");

    r.SrbStatus = RDCUUAS_SRB_ERROR | RDCUUAS_SRB_AUTOSENSE_VALID;
    r.ScsiStatus = 2;
    r.SenseLength = 30;
    r.Transferred = 100;
    RdcuUasFmAnswer(&s, &p, &r, &a);
    CHECK_EQ(a.SrbStatus, RDCUUAS_SRB_ERROR | RDCUUAS_SRB_AUTOSENSE_VALID,
             "an error with sense, the sense copied into the SRB's 18 bytes");
    CHECK_EQ(a.ScsiStatus, 2, "CHECK CONDITION passed");
    CHECK_EQ(a.SenseCopy, 18, "the sense copied no further than the SRB's buffer");
    CHECK_EQ(a.DataTransferLength, 100, "the bytes of a failed command");

    r.SrbStatus = RDCUUAS_SRB_DATA_OVERRUN;
    r.SenseLength = 0;
    r.Transferred = 5000;
    RdcuUasFmAnswer(&s, &p, &r, &a);
    CHECK_EQ(a.SrbStatus, RDCUUAS_SRB_DATA_OVERRUN, "the core's short answer passed unchanged");
    CHECK_EQ(a.DataTransferLength, 4096, "the bytes held to what was asked");

    r.SrbStatus = RDCUUAS_SRB_KEPT;
    r.Transferred = 0;
    RdcuUasFmAnswer(&s, &p, &r, &a);
    CHECK_EQ(a.Kept, 1, "KEPT: the request and the SRB's data kept");
    r.SrbStatus = RDCUUAS_SRB_KEPT | RDCUUAS_SRB_AUTOSENSE_VALID;
    RdcuUasFmAnswer(&s, &p, &r, &a);
    CHECK_EQ(a.Kept, 1, "KEPT with the sense bit: kept");
    r.SrbStatus = 0x3F;
    RdcuUasFmAnswer(&s, &p, &r, &a);
    CHECK_EQ(a.Kept, 0, "the unit core's kept number is not the UAS core's");
}

static void test_status_maps(void)
{
    ULONG st;

    CHECK_EQ(RdcuUasFmAtOnce(RDCUUAS_SRB_SUCCESS), RDCUUAS_FM_ST_SUCCESS, "at once: success");
    CHECK_EQ(RdcuUasFmAtOnce(RDCUUAS_SRB_BUSY), RDCUUAS_FM_ST_DEVICE_BUSY, "at once: busy");
    CHECK_EQ(RdcuUasFmAtOnce(RDCUUAS_SRB_NO_DEVICE), RDCUUAS_FM_ST_NO_SUCH_DEVICE, "at once: no device");
    CHECK_EQ(RdcuUasFmAtOnce(RDCUUAS_SRB_INVALID_REQUEST), RDCUUAS_FM_ST_INVALID_REQUEST,
             "at once: invalid request");
    CHECK_EQ(RdcuUasFmAtOnce(RDCUUAS_SRB_ABORT_FAILED), RDCUUAS_FM_ST_INVALID_REQUEST,
             "at once: any other, as uasSrbDone");

    CHECK_EQ(RdcuUasFmDone(RDCUUAS_SRB_SUCCESS), RDCUUAS_FM_ST_SUCCESS, "done: success");
    CHECK_EQ(RdcuUasFmDone(RDCUUAS_SRB_SUCCESS | RDCUUAS_SRB_AUTOSENSE_VALID), RDCUUAS_FM_ST_SUCCESS,
             "done: the sense bit masked");
    CHECK_EQ(RdcuUasFmDone(RDCUUAS_SRB_DATA_OVERRUN), RDCUUAS_FM_ST_SUCCESS, "done: a short transfer");
    CHECK_EQ(RdcuUasFmDone(RDCUUAS_SRB_BUSY), RDCUUAS_FM_ST_DEVICE_BUSY, "done: busy");
    CHECK_EQ(RdcuUasFmDone(RDCUUAS_SRB_NO_DEVICE), RDCUUAS_FM_ST_NO_SUCH_DEVICE, "done: no device");
    CHECK_EQ(RdcuUasFmDone(RDCUUAS_SRB_ABORTED), RDCUUAS_FM_ST_CANCELLED, "done: aborted");
    CHECK_EQ(RdcuUasFmDone(RDCUUAS_SRB_REQUEST_FLUSHED), RDCUUAS_FM_ST_CANCELLED, "done: flushed");
    CHECK_EQ(RdcuUasFmDone(RDCUUAS_SRB_TIMEOUT), RDCUUAS_FM_ST_IO_TIMEOUT, "done: timeout");
    CHECK_EQ(RdcuUasFmDone(RDCUUAS_SRB_INVALID_REQUEST), RDCUUAS_FM_ST_INVALID_REQUEST,
             "done: invalid request");
    CHECK_EQ(RdcuUasFmDone(RDCUUAS_SRB_ERROR | RDCUUAS_SRB_AUTOSENSE_VALID), RDCUUAS_FM_ST_IO_DEVICE_ERROR,
             "done: an error, with sense");
    CHECK_EQ(RdcuUasFmDone(RDCUUAS_SRB_BUS_RESET), RDCUUAS_FM_ST_IO_DEVICE_ERROR, "done: a bus reset");
    CHECK_EQ(RdcuUasFmDone(RDCUUAS_SRB_INVALID_LUN), RDCUUAS_FM_ST_IO_DEVICE_ERROR, "done: an invalid unit");
    CHECK_EQ(RdcuUasFmDone(RDCUUAS_SRB_ABORT_FAILED), RDCUUAS_FM_ST_IO_DEVICE_ERROR, "done: abort failed");
    /* the queue frozen bit (40h) masked too */
    st = RDCUUAS_SRB_TIMEOUT | 0x40UL;
    CHECK_EQ(RdcuUasFmDone(st), RDCUUAS_FM_ST_IO_TIMEOUT, "done: the frozen bit masked");
}

static void test_in_mdl(void)
{
    CHECK(RdcuUasFmInMdl(8192, 0, 8192), "the whole MDL");
    CHECK(RdcuUasFmInMdl(8192, 4096, 4096), "its second half");
    CHECK(RdcuUasFmInMdl(8192, 8192, 0), "nothing at its end");
    CHECK(!RdcuUasFmInMdl(8192, 4096, 4097), "one byte past its end");
    CHECK(!RdcuUasFmInMdl(8192, 8193, 0), "an offset past its end");
    CHECK(!RdcuUasFmInMdl(8192, 0xFFFFF000UL, 0x2000UL), "a sum that would wrap");
    CHECK(!RdcuUasFmInMdl(0, 0, 1), "an empty MDL");
}

static void test_mapper_policy(void)
{
    static const struct {
        UCHAR Opcode;
        ULONG Timeout;
        BOOLEAN Resumed;
        ULONG Active;
        ULONG Total;
    } budgets[] = {
        { 0x28, 0, FALSE, 20, 40 },
        { 0x28, 7, FALSE, 7, 40 },
        { 0x28, 120, FALSE, 20, 40 },
        { 0x1B, 0, FALSE, 55, 75 },
        { 0x28, 0, TRUE, 55, 75 },
        { 0x1B, 30, TRUE, 30, 75 },
        { 0x35, 0, TRUE, 60, 80 },
        { 0x91, 120, FALSE, 60, 80 },
        { 0x91, 30, FALSE, 30, 80 }
    };
    UCHAR inquiry[2] = { 0x00, 0x00 };
    unsigned int i;
    ULONG total;
    ULONG active;

    for (i = 0; i < sizeof(budgets) / sizeof(budgets[0]); i++) {
        active = RdcuUasFmBudget(budgets[i].Opcode, budgets[i].Timeout, budgets[i].Resumed, &total);
        CHECK_EQ(active, budgets[i].Active, "mapper active seconds");
        CHECK_EQ(total, budgets[i].Total, "mapper total seconds");
    }
    CHECK(UasFeMapperPublishes(inquiry), "direct-access fixed disk");
    inquiry[0] = 0x0E;
    CHECK(UasFeMapperPublishes(inquiry), "simplified direct-access fixed disk");
    inquiry[1] = 0x80;
    CHECK(!UasFeMapperPublishes(inquiry), "removable disk omitted");
    inquiry[1] = 0;
    inquiry[0] = 0x20;
    CHECK(!UasFeMapperPublishes(inquiry), "nonzero qualifier omitted");
    inquiry[0] = 0x05;
    CHECK(!UasFeMapperPublishes(inquiry), "optical omitted");
    CHECK(!UasFeMapperPublishes(NULL), "unread inquiry omitted");
    CHECK_EQ(RdcuUasFmTransfer(TRUE, 131072), 65536, "mapper advertisement clamped");
    CHECK_EQ(RdcuUasFmTransfer(TRUE, 32768), 32768, "smaller engine limit kept");
    CHECK_EQ(RdcuUasFmTransfer(TRUE, 0), 65536, "no engine limit uses fallback");
    CHECK_EQ(RdcuUasFmTransfer(FALSE, 131072), 131072, "NT advertisement kept");
    CHECK_EQ(RdcuUasFmPipeCeiling(TRUE, 2097152), 262144, "mapper command cap");
    CHECK_EQ(RdcuUasFmPipeCeiling(TRUE, 131072), 131072, "smaller mapper pipe limit");
    CHECK_EQ(RdcuUasFmPipeCeiling(FALSE, 65536), 65536, "own-IOS ceiling preserved");
    CHECK_EQ(RdcuUasFmPipeCeiling(FALSE, 2097152), 2097152, "NT ceiling preserved");
    CHECK_EQ(RdcuUasFmAdmit(TRUE, 262144, 65536), RDCUUAS_FM_ADMIT, "advertised mapper size");
    CHECK_EQ(RdcuUasFmAdmit(TRUE, 262144, 66048), RDCUUAS_FM_ADMIT_LARGE, "one block above advertisement");
    CHECK_EQ(RdcuUasFmAdmit(TRUE, 262144, 262144), RDCUUAS_FM_ADMIT_LARGE, "at mapper engine limit");
    CHECK_EQ(RdcuUasFmAdmit(TRUE, 262144, 262656), RDCUUAS_FM_REFUSE_SIZE, "one block above mapper engine limit");
    CHECK_EQ(RdcuUasFmAdmit(TRUE, 65536, 66048), RDCUUAS_FM_REFUSE_SIZE, "smaller device limit");
    CHECK_EQ(RdcuUasFmAdmit(TRUE, 32768, 33280), RDCUUAS_FM_REFUSE_SIZE, "pipe limit below advertisement");
    CHECK_EQ(RdcuUasFmAdmit(FALSE, 65536, 262656), RDCUUAS_FM_ADMIT, "legacy admission is left to the engine");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuastfBody)
{
    test_request();
    test_answer();
    test_status_maps();
    test_in_mdl();
    test_mapper_policy();

    printf("\n%d checks, %d failures\n", checks, failures);
    return failures;
}
