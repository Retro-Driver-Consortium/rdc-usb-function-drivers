/*
 * rdcumsft.c - the host test of rdcumsfs.c (design record 0029, section
 * 4): an SRB put into a storage request and the answer put back, for the
 * storage and UAS WDM front ends and the upper sides that take SRBs.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcumsfs.h"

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

static unsigned char cdb[16];
static RDCUMS_FS_SRB srb;
static RDCUMS_FS_PLAN plan;
static RDCUMS_FS_ANSWER ans;

/* A kind's direction function of the test's: what it answers, and what it
   was asked. */
static unsigned long dirAnswer;
static unsigned int dirCalls;
static const unsigned char *dirCdb;
static unsigned long dirLength;

static unsigned long DirOfTest(const unsigned char *Cdb, unsigned long CdbLength)
{
    dirCalls++;
    dirCdb = Cdb;
    dirLength = CdbLength;
    return dirAnswer;
}

/* A function of UasCdbDataDirection's types (rdcuasiu.h 179, with
   rdc-usb-core's UCHAR and ULONG, unsigned char and unsigned long): given
   to the part with no cast, which a compiler refuses if the types differ. */
typedef unsigned char TEST_UCHAR;
typedef unsigned long TEST_ULONG;

static TEST_ULONG UasShaped(const TEST_UCHAR *cdb, TEST_ULONG cdbLength)
{
    return (cdbLength >= 10 && cdb[0] == 0x28) ? 1UL : 0UL;
}

static const RDCUMS_FS_CDBDIR uasShaped = UasShaped;

/* An INQUIRY of 36 bytes in, with autosense, as a disk class driver sends
   it. */
static void Inquiry(void)
{
    memset(cdb, 0, sizeof(cdb));
    cdb[0] = 0x12;
    cdb[4] = 36;
    memset(&srb, 0, sizeof(srb));
    srb.Function = RDCUMS_FS_FN_EXECUTE_SCSI;
    srb.CdbLength = 6;
    srb.Cdb = cdb;
    srb.SrbFlags = RDCUMS_FS_FL_DATA_IN;
    srb.DataTransferLength = 36;
    srb.TimeOutValue = 10;
    srb.HasData = 1;
    srb.HasSense = 1;
    srb.SenseInfoBufferLength = 18;
    dirAnswer = RDCUMS_FS_DIR_UNKNOWN;
    dirCalls = 0;
}

static unsigned int Plan(unsigned int room)
{
    memset(&plan, 0xA5, sizeof(plan));
    return RdcuMsFsPlan(&srb, room, 0, &plan);
}

static int PlanCleared(void)
{
    unsigned int i;

    for (i = 0; i < sizeof(plan.Cdb); i++) {
        if (plan.Cdb[i] != 0) {
            return 0;
        }
    }
    return plan.CdbLength == 0 && plan.Direction == RDCUMS_FS_DIR_NONE && plan.DataLength == 0 &&
           plan.SenseRoom == 0 && plan.TimeoutMs == 0 && plan.QueueAction == 0 && plan.PastHold == 0;
}

static void Answer(unsigned int status, unsigned int scsi, unsigned int sense,
                   unsigned long moved, unsigned int kept)
{
    memset(&ans, 0xA5, sizeof(ans));
    RdcuMsFsAnswer(&srb, &plan, status, scsi, sense, moved, kept, &ans);
}

static void TestFunctions(void)
{
    static const unsigned char others[] = { 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09,
                                            0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18,
                                            0x19, 0x20, 0x21, 0x22, 0xFF };
    unsigned int i;
    int allRefused = 1;
    int allCleared = 1;

    Inquiry();
    check(Plan(18) == RDCUMS_FS_GO, "an INQUIRY goes");
    for (i = 0; i < sizeof(others); i++) {
        Inquiry();
        srb.Function = others[i];
        if (Plan(18) != RDCUMS_FS_ST_INVALID_REQUEST) {
            allRefused = 0;
        }
        if (!PlanCleared()) {
            allCleared = 0;
        }
    }
    check(allRefused, "every function but EXECUTE_SCSI refused INVALID_REQUEST (the front end's own)");
    check(allCleared, "a refused SRB leaves a cleared plan");
}

static void TestCdb(void)
{
    unsigned int i;
    int same = 1;

    Inquiry();
    srb.Cdb = 0;
    check(Plan(18) == RDCUMS_FS_ST_INVALID_REQUEST, "no CDB refused");
    Inquiry();
    srb.CdbLength = 0;
    check(Plan(18) == RDCUMS_FS_ST_INVALID_REQUEST, "a CDB of 0 bytes refused");
    Inquiry();
    srb.CdbLength = 17;
    check(Plan(18) == RDCUMS_FS_ST_INVALID_REQUEST, "a CDB of 17 bytes refused");
    check(PlanCleared(), "the plan of a long CDB cleared");

    Inquiry();
    for (i = 0; i < 16; i++) {
        cdb[i] = (unsigned char)(0x80 + i);
    }
    srb.CdbLength = 16;
    check(Plan(18) == RDCUMS_FS_GO && plan.CdbLength == 16, "a CDB of 16 bytes goes");
    for (i = 0; i < 16; i++) {
        if (plan.Cdb[i] != (unsigned char)(0x80 + i)) {
            same = 0;
        }
    }
    check(same, "the 16 bytes copied");

    Inquiry();
    for (i = 0; i < 16; i++) {
        cdb[i] = 0xEE;
    }
    cdb[0] = 0x12;
    srb.CdbLength = 6;
    check(Plan(18) == RDCUMS_FS_GO && plan.CdbLength == 6 && plan.Cdb[0] == 0x12 && plan.Cdb[5] == 0xEE,
          "a CDB of 6 bytes copied");
    same = 1;
    for (i = 6; i < 16; i++) {
        if (plan.Cdb[i] != 0) {
            same = 0;
        }
    }
    check(same, "past the CDB's length the plan holds zeros, not the SRB's bytes");
}

static void TestSenseRoom(void)
{
    Inquiry();
    check(Plan(17) == RDCUMS_FS_ST_INVALID_REQUEST, "a sense room of 17 refused (the unit core's 18)");
    Inquiry();
    check(Plan(253) == RDCUMS_FS_ST_INVALID_REQUEST, "a sense room of 253 refused");
    Inquiry();
    check(Plan(18) == RDCUMS_FS_GO && plan.SenseRoom == 18, "a sense room of 18 kept");
    Inquiry();
    check(Plan(252) == RDCUMS_FS_GO && plan.SenseRoom == 252, "a sense room of 252 kept (UAS_SENSE_MAX)");
}

static void TestDirection(void)
{
    unsigned int r;

    Inquiry();
    check(Plan(18) == RDCUMS_FS_GO && plan.Direction == RDCUMS_FS_DIR_IN && plan.DataLength == 36,
          "DATA_IN: in, its length");
    Inquiry();
    cdb[0] = 0x2A;
    srb.CdbLength = 10;
    srb.SrbFlags = RDCUMS_FS_FL_DATA_OUT;
    srb.DataTransferLength = 4096;
    check(Plan(18) == RDCUMS_FS_GO && plan.Direction == RDCUMS_FS_DIR_OUT && plan.DataLength == 4096,
          "DATA_OUT: out, its length");
    Inquiry();
    srb.SrbFlags = RDCUMS_FS_FL_DATA_IN | RDCUMS_FS_FL_NO_AUTOSENSE | RDCUMS_FS_FL_QUEUE_ACTION;
    check(Plan(18) == RDCUMS_FS_GO && plan.Direction == RDCUMS_FS_DIR_IN, "other flags leave the direction");

    Inquiry();
    srb.DataTransferLength = 0;
    cdb[0] = 0x00;
    check(Plan(18) == RDCUMS_FS_GO && plan.Direction == RDCUMS_FS_DIR_NONE && plan.DataLength == 0,
          "no data: none, whatever the flags say");
    Inquiry();
    srb.DataTransferLength = 0;
    srb.HasData = 0;
    check(Plan(18) == RDCUMS_FS_GO && plan.Direction == RDCUMS_FS_DIR_NONE, "no data needs no address");

    Inquiry();
    srb.HasData = 0;
    check(Plan(18) == RDCUMS_FS_ST_INVALID_REQUEST, "data with no address refused");

    Inquiry();
    srb.SrbFlags = RDCUMS_FS_FL_DATA_IN | RDCUMS_FS_FL_DATA_OUT;
    check(Plan(18) == RDCUMS_FS_ST_INVALID_REQUEST, "unspecified, no direction function: refused");
    Inquiry();
    srb.SrbFlags = 0;
    check(Plan(18) == RDCUMS_FS_ST_INVALID_REQUEST, "neither bit with data, no direction function: refused");

    Inquiry();
    srb.SrbFlags = RDCUMS_FS_FL_DATA_IN | RDCUMS_FS_FL_DATA_OUT;
    dirAnswer = RDCUMS_FS_DIR_IN;
    memset(&plan, 0, sizeof(plan));
    r = RdcuMsFsPlan(&srb, 18, DirOfTest, &plan);
    check(r == RDCUMS_FS_GO && plan.Direction == RDCUMS_FS_DIR_IN, "unspecified: the kind's in");
    check(dirCalls == 1 && dirCdb == cdb && dirLength == 6, "the kind's function asked once, with the CDB");
    Inquiry();
    srb.SrbFlags = 0;
    dirAnswer = RDCUMS_FS_DIR_OUT;
    r = RdcuMsFsPlan(&srb, 18, DirOfTest, &plan);
    check(r == RDCUMS_FS_GO && plan.Direction == RDCUMS_FS_DIR_OUT && plan.DataLength == 36,
          "neither bit: the kind's out");
    Inquiry();
    srb.SrbFlags = RDCUMS_FS_FL_DATA_IN | RDCUMS_FS_FL_DATA_OUT;
    dirAnswer = RDCUMS_FS_DIR_UNKNOWN;
    check(RdcuMsFsPlan(&srb, 18, DirOfTest, &plan) == RDCUMS_FS_ST_INVALID_REQUEST,
          "unspecified, the kind not knowing: refused");
    Inquiry();
    srb.SrbFlags = RDCUMS_FS_FL_DATA_IN | RDCUMS_FS_FL_DATA_OUT;
    dirAnswer = RDCUMS_FS_DIR_NONE;
    check(RdcuMsFsPlan(&srb, 18, DirOfTest, &plan) == RDCUMS_FS_ST_INVALID_REQUEST,
          "unspecified with data, the kind saying none: refused");

    Inquiry();
    cdb[0] = 0x28;
    srb.CdbLength = 10;
    srb.SrbFlags = 0;
    check(RdcuMsFsPlan(&srb, 18, uasShaped, &plan) == RDCUMS_FS_GO && plan.Direction == RDCUMS_FS_DIR_IN,
          "a function of the UAS core's types given as it is: READ(10) in");
    cdb[0] = 0x42;
    check(RdcuMsFsPlan(&srb, 18, uasShaped, &plan) == RDCUMS_FS_ST_INVALID_REQUEST,
          "its none for a command it cannot tell (42h) refused");

    Inquiry();
    dirAnswer = RDCUMS_FS_DIR_OUT;
    r = RdcuMsFsPlan(&srb, 18, DirOfTest, &plan);
    check(r == RDCUMS_FS_GO && plan.Direction == RDCUMS_FS_DIR_IN && dirCalls == 0,
          "a direction the flags say is not asked of the kind");
}

static void TestTimeout(void)
{
    Inquiry();
    srb.TimeOutValue = 0;
    check(Plan(18) == RDCUMS_FS_GO && plan.TimeoutMs == 0 && plan.TimeOutValue == 0, "no timeout: the core's own");
    Inquiry();
    srb.TimeOutValue = 10;
    check(Plan(18) == RDCUMS_FS_GO && plan.TimeoutMs == 10000UL && plan.TimeOutValue == 10,
          "10 s: 10,000 ms, the seconds kept");
    Inquiry();
    srb.TimeOutValue = 4294967UL;
    check(Plan(18) == RDCUMS_FS_GO && plan.TimeoutMs == 4294967000UL, "the largest that fits");
    Inquiry();
    srb.TimeOutValue = 4294968UL;
    check(Plan(18) == RDCUMS_FS_GO && plan.TimeoutMs == 4294967000UL && plan.TimeOutValue == 4294968UL,
          "one second more held, not wrapped");
    Inquiry();
    srb.TimeOutValue = 0xFFFFFFFFUL;
    check(Plan(18) == RDCUMS_FS_GO && plan.TimeoutMs == 4294967000UL, "FFFFFFFFh held");
}

static void TestQueueAction(void)
{
    Inquiry();
    srb.QueueAction = RDCUMS_FS_Q_HEAD;
    check(Plan(18) == RDCUMS_FS_GO && plan.QueueAction == 0, "a queue action without its flag: none");
    Inquiry();
    srb.QueueAction = RDCUMS_FS_Q_HEAD;
    srb.SrbFlags |= RDCUMS_FS_FL_QUEUE_ACTION;
    check(Plan(18) == RDCUMS_FS_GO && plan.QueueAction == RDCUMS_FS_Q_HEAD, "head of queue carried");
    Inquiry();
    srb.QueueAction = RDCUMS_FS_Q_ORDERED;
    srb.SrbFlags |= RDCUMS_FS_FL_QUEUE_ACTION;
    check(Plan(18) == RDCUMS_FS_GO && plan.QueueAction == RDCUMS_FS_Q_ORDERED, "ordered carried");
    Inquiry();
    srb.QueueAction = RDCUMS_FS_Q_SIMPLE;
    srb.SrbFlags |= RDCUMS_FS_FL_QUEUE_ACTION;
    check(Plan(18) == RDCUMS_FS_GO && plan.QueueAction == RDCUMS_FS_Q_SIMPLE, "simple carried");
}

static void TestPastHold(void)
{
    Inquiry();
    check(Plan(18) == RDCUMS_FS_GO && plan.PastHold == 0, "no bypass flag: the request waits behind a hold");
    Inquiry();
    srb.SrbFlags |= RDCUMS_FS_FL_BYPASS_LOCKED;
    check(Plan(18) == RDCUMS_FS_GO && plan.PastHold == 1, "BYPASS_LOCKED_QUEUE: the request passes a hold");
    Inquiry();
    srb.SrbFlags |= 0x10UL;
    check(Plan(18) == RDCUMS_FS_GO && plan.PastHold == 0, "BYPASS_FROZEN_QUEUE (10h) is not the hold's bypass");
    Inquiry();
    srb.SrbFlags |= RDCUMS_FS_FL_BYPASS_LOCKED;
    srb.CdbLength = 0;
    check(Plan(18) == RDCUMS_FS_ST_INVALID_REQUEST && plan.PastHold == 0, "a refused SRB passes nothing");
}

static void TestStatus(void)
{
    static const unsigned char through[] = { 0x01, 0x02, 0x04, 0x05, 0x06, 0x08, 0x09, 0x0A, 0x0E,
                                             0x12, 0x16, 0x20, 0x38, 0x3F };
    unsigned int i;
    int same = 1;

    Inquiry();
    Plan(18);
    Answer(0x01, 0x00, 0, 36, 0);
    check(ans.SrbStatus == 0x01 && ans.ScsiStatus == 0 && ans.DataTransferLength == 36 && ans.Kept == 0 &&
          ans.SenseCopy == 0 && ans.SenseInfoBufferLength == 0, "success, every byte");
    Answer(0x01, 0x00, 0, 5, 0);
    check(ans.SrbStatus == 0x01 && ans.DataTransferLength == 5, "success short: the status unchanged, 5 bytes");
    Answer(0x12, 0x00, 0, 5, 0);
    check(ans.SrbStatus == 0x12 && ans.DataTransferLength == 5, "DATA_OVERRUN short (the UAS core's) unchanged");
    Answer(0x01, 0x00, 0, 4096, 0);
    check(ans.DataTransferLength == 36, "more than asked: held to what was asked");

    for (i = 0; i < sizeof(through); i++) {
        Answer(through[i], 0x02, 0, 0, 0);
        if (ans.SrbStatus != through[i] || ans.ScsiStatus != 0x02) {
            same = 0;
        }
    }
    check(same, "ABORTED, BUSY, NO_DEVICE, TIMEOUT, SELECTION_TIMEOUT, BUS_RESET, REQUEST_FLUSHED, INVALID_LUN, "
                "38h and 3Fh passed as their SRB numbers, the SCSI status with them");
    Answer(0x48, 0x00, 0, 0, 0);
    check(ans.SrbStatus == 0x08, "a queue frozen bit from below not passed (the front end freezes no queue)");
    Answer(0x00, 0x00, 0, 0, 0);
    check(ans.SrbStatus == RDCUMS_FS_ST_ERROR && ans.Kept == 0, "a completion answered pending is an error");

    Answer(0x3F, 0x00, 0, 0, 0x3F);
    check(ans.Kept == 1 && ans.SrbStatus == 0x3F, "the unit core's kept status: kept");
    Answer(0x38, 0x00, 0, 0, 0x38);
    check(ans.Kept == 1 && ans.SrbStatus == 0x38, "the UAS core's kept status 38h: kept");
    Answer(0x38, 0x00, 0, 0, 0x3F);
    check(ans.Kept == 0, "another core's number is not kept");
    Answer(0x3F, 0x00, 0, 0, 0);
    check(ans.Kept == 0, "no kept number given: never kept");
    Answer(0xBF, 0x02, 18, 0, 0x3F);
    check(ans.Kept == 1, "kept with the sense bit set");

    Inquiry();
    srb.DataTransferLength = 0;
    Plan(18);
    Answer(0x01, 0x00, 0, 12, 0);
    check(ans.DataTransferLength == 0, "no data: 0 bytes, whatever the core says");
}

static void TestSense(void)
{
    Inquiry();
    Plan(18);
    Answer(0x84, 0x02, 18, 0, 0);
    check(ans.SrbStatus == 0x84 && ans.SenseCopy == 18 && ans.SenseInfoBufferLength == 18 && ans.ScsiStatus == 0x02,
          "check condition with 18 bytes of sense: copied, autosense valid");
    Answer(0x04, 0x02, 18, 0, 0);
    check(ans.SrbStatus == 0x04 && ans.SenseCopy == 0 && ans.SenseInfoBufferLength == 0,
          "no sense valid bit: nothing copied, the length 0");
    Answer(0x84, 0x02, 0, 0, 0);
    check(ans.SrbStatus == 0x04 && ans.SenseCopy == 0, "the bit with no bytes: nothing, no autosense bit");

    Inquiry();
    srb.SenseInfoBufferLength = 14;
    Plan(18);
    Answer(0x84, 0x02, 18, 0, 0);
    check(ans.SenseCopy == 14 && ans.SenseInfoBufferLength == 14 && ans.SrbStatus == 0x84,
          "a 14-byte SRB buffer: 14 copied");
    Inquiry();
    srb.SenseInfoBufferLength = 0;
    Plan(18);
    Answer(0x84, 0x02, 18, 0, 0);
    check(ans.SenseCopy == 0 && ans.SrbStatus == 0x04, "an SRB buffer of 0 bytes: nothing");
    Inquiry();
    srb.HasSense = 0;
    Plan(18);
    Answer(0x84, 0x02, 18, 0, 0);
    check(ans.SenseCopy == 0 && ans.SrbStatus == 0x04 && ans.SenseInfoBufferLength == 0, "no SRB buffer: nothing");
    Inquiry();
    srb.SrbFlags |= RDCUMS_FS_FL_NO_AUTOSENSE;
    Plan(18);
    Answer(0x84, 0x02, 18, 0, 0);
    check(ans.SenseCopy == 0 && ans.SrbStatus == 0x04, "autosense disabled: nothing");

    Inquiry();
    srb.SenseInfoBufferLength = 255;
    Plan(252);
    Answer(0x84, 0x02, 252, 0, 0);
    check(ans.SenseCopy == 252 && ans.SenseInfoBufferLength == 252, "252 bytes of the UAS core's sense copied");
    Inquiry();
    srb.SenseInfoBufferLength = 255;
    Plan(18);
    Answer(0x84, 0x02, 32, 0, 0);
    check(ans.SenseCopy == 18, "never past the caller's own sense room");
    Inquiry();
    srb.SenseInfoBufferLength = 96;
    Plan(252);
    Answer(0x84, 0x02, 32, 0, 0);
    check(ans.SenseCopy == 32 && ans.SenseInfoBufferLength == 32, "the core's length when it is the least");
    Inquiry();
    Plan(18);
    Answer(0x81, 0x00, 18, 36, 0);
    check(ans.SrbStatus == 0x81 && ans.SenseCopy == 18 && ans.DataTransferLength == 36,
          "sense with a success (a kept REQUEST SENSE's) copied as given");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcumsftBody)
{
    TestFunctions();
    TestCdb();
    TestSenseRoom();
    TestDirection();
    TestTimeout();
    TestQueueAction();
    TestPastHold();
    TestStatus();
    TestSense();
    printf("rdcumsft: %d checks, %d failures\n", checks, failures);
    return failures != 0 ? 1 : 0;
}
