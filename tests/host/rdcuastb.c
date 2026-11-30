/*
 * rdcuastb.c - host vectors for the bus's two records of the UAS WDM front
 * end (src/class/uas/rdcuasbr.c; design record 0037, section 17.5;
 * roadmap question 1096), linked with rdcuasdc.c (UasFailPack) and
 * rdcuasiu.c: the words of the telemetry and of the failure record against
 * the bus's layout (rdc-usb-windows src/include/rdcu_xfer.h), the turns
 * (a telemetry that changes at every send still lets each new failure
 * through on the next), the versions, the refusals and a new bind. Built
 * and run by scripts/test-uasfe.ps1, beside altered copies of rdcuasbr.c
 * that it must fail.
 *
 * A host test's code: it uses the C library.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcuasbr.h"

static int checks;
static int failures;

static void Check(int ok, const char *what, int line)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL line %d: %s\n", line, what);
    }
}
#define CHECK(x) Check((x) != 0, #x, __LINE__)

static UAS_BR Br;
static RDCUUAS_STATS S;
static RDCUUAS_FAILS F;
static RDCUUAS_LUN_INFO Li;

/* One failure noted as the engine notes it: a CHECK CONDITION's fixed
   sense (ILLEGAL REQUEST, 24h/00h) on tag 3, at second at. */
static void Note(ULONG event, ULONG at)
{
    RDCUUAS_FAIL *e = &F.Entry[F.Count % RDCUUAS_FAIL_RECORDS];

    memset(e, 0, sizeof(*e));
    e->Event = event;
    e->Origin = RDCUUAS_FAIL_O_PROGRAM;
    e->Tag = 3;
    e->Opcode = 0x85;
    e->SrbStatus = 0x04;
    e->ScsiStatus = 0x02;
    e->SlotState = 2;
    e->Xfers = RDCUUAS_FAIL_X_FINAL;
    e->TimeoutS = 30;
    e->Length = 512;
    e->At = at;
    e->Sense[0] = 0x70;
    e->Sense[2] = 0x05;
    e->Sense[7] = 10;
    e->Sense[12] = 0x24;
    e->SenseLength = 18;
    F.Count++;
}

static ULONG Build(void)
{
    return UasBrBuild(&Br, &S, &F, &Li);
}

static void Fresh(void)
{
    memset(&S, 0, sizeof(S));
    memset(&F, 0, sizeof(F));
    memset(&Li, 0, sizeof(Li));
    UasBrInit(&Br);
    UasBrBind(&Br);
    S.CommandBytes = 0x100000UL;
    S.QueueDepth = 1;
    Li.Count = 2;
    Li.Lun[0] = 0;
    Li.Lun[1] = 5;
}

static void TestTelemetry(void)
{
    ULONG *w = Br.Rec;
    ULONG i;

    Fresh();
    S.Streamed = TRUE;
    S.Active = 2;
    S.ActiveMax = 3;
    S.DataCommands = 7;
    S.DataLo = 0xFFFFFFF0UL;
    S.DataHi = 1;
    S.LengthMax = 65536;
    for (i = 0; i < RDCUUAS_TELE_BUCKETS; i++)
        S.Hist[i] = 100 + i;
    for (i = 0; i < RDCUUAS_TELE_DEPTHS; i++)
        S.DepthHist[i] = 200 + i;
    for (i = 0; i < RDCUUAS_CTRS; i++)
        S.Counters[i] = 300 + i;
    CHECK(Build() == UAS_BR_TELE && Br.Bytes == 164);
    CHECK(w[0] == 0x54383958UL && w[1] == 1 && w[2] == 164 && w[3] == 1);
    CHECK(w[4] == 0x100000UL && w[5] == 0 && w[6] == 1 && w[7] == 1 && w[8] == 2 && w[9] == 3);
    CHECK(w[10] == 300 && w[11] == 7 && w[12] == 0xFFFFFFF0UL && w[13] == 1 && w[14] == 65536);
    CHECK(w[15] == 100 && w[23] == 108 && w[24] == 200 && w[29] == 205);
    CHECK(w[30] == 300 && w[37] == 307 && w[38] == 0 && w[39] == 0 && w[40] == 0);
    UasBrDone(&Br, UAS_BR_ANS_OK);
    /* the same again: nothing, no failure owed but the bind's first */
    CHECK(Build() == UAS_BR_FAILS);
    UasBrDone(&Br, UAS_BR_ANS_OK);
    CHECK(Build() == UAS_BR_NONE);
    /* a counter that moves alone is sent, with the next sequence */
    S.Counters[RDCUUAS_CTR_TIMEOUTS]++;
    CHECK(Build() == UAS_BR_TELE && w[3] == 2 && w[33] == 304);
    /* a send that failed leaves the last taken as it was: sent again */
    UasBrDone(&Br, UAS_BR_ANS_OTHER);
    CHECK(Build() == UAS_BR_TELE && w[3] == 3);
    UasBrDone(&Br, UAS_BR_ANS_OTHER);
    CHECK(Build() == UAS_BR_TELE && w[3] == 4);
    UasBrDone(&Br, UAS_BR_ANS_OK);
    /* not this project's bus: nothing sent again */
    S.Counters[0]++;
    CHECK(Build() == UAS_BR_TELE);
    UasBrDone(&Br, UAS_BR_ANS_UNKNOWN);
    S.Counters[0]++;
    Note(RDCUUAS_FAIL_E_SENSE, 1);
    CHECK(Build() == UAS_BR_NONE && Br.TeleOff);
}

static void TestFailures(void)
{
    ULONG *w = Br.Rec;
    ULONG i;

    Fresh();
    CHECK(Build() == UAS_BR_TELE);
    UasBrDone(&Br, UAS_BR_ANS_OK);
    /* the bind's first ring, empty, sent once: it replaces an earlier
       instance's entries on the bus */
    CHECK(Build() == UAS_BR_FAILS && Br.Bytes == 180);
    CHECK(w[0] == 0x46383958UL && w[1] == 2 && w[2] == 180 && w[3] == 0);
    for (i = 4; i < 45; i++)
        if (w[i] != 0)
            break;
    CHECK(i == 45);
    UasBrDone(&Br, UAS_BR_ANS_OK);
    CHECK(Build() == UAS_BR_NONE);
    /* one failure: its four words as UasFailPack lays them out, its second,
       the refusal bits of the unit at place 1 at its number, 5 */
    Note(RDCUUAS_FAIL_E_SENSE, 77);
    S.AtaRefused = 0x3UL << 2;
    CHECK(Build() == UAS_BR_FAILS && w[3] == 1);
    CHECK(w[4] == 0x01010385UL);
    CHECK(w[5] == 0x04022400UL);
    CHECK(w[6] == 0x0502101EUL);
    CHECK(w[7] == 512);
    CHECK(w[8] == 0 && w[35] == 0);
    CHECK(w[36] == 77 && w[37] == 0);
    CHECK(w[44] == (0x3UL << 10));
    UasBrDone(&Br, UAS_BR_ANS_OK);
    CHECK(Build() == UAS_BR_NONE);
    /* nine more: the ring as the core holds it, the count ten */
    for (i = 0; i < 9; i++)
        Note(RDCUUAS_FAIL_E_TIMEOUT, 100 + i);
    CHECK(Build() == UAS_BR_FAILS && w[3] == 10);
    CHECK((w[4 + 4 * 1] >> 24) == RDCUUAS_FAIL_E_TIMEOUT && w[36 + 1] == 108);
    CHECK(w[36 + 2] == 101);
    /* a send the bus answered busy (no telemetry yet): owed still */
    UasBrDone(&Br, UAS_BR_ANS_OTHER);
    CHECK(Build() == UAS_BR_FAILS);
    UasBrDone(&Br, UAS_BR_ANS_OK);
    CHECK(Build() == UAS_BR_NONE);
    /* the count wrapping past 0xFFFFFFFF: the eight entries held still
       sent, with their seconds */
    F.Count = 0xFFFFFFF8UL;
    for (i = 0; i < 8; i++)
        Note(RDCUUAS_FAIL_E_SENSE, 200 + i);
    CHECK(F.Count == 0 && Build() == UAS_BR_FAILS && w[3] == 0);
    for (i = 0; i < 8; i++)
        if ((w[4 + 4 * i] >> 24) != RDCUUAS_FAIL_E_SENSE || w[36 + i] != 200 + i)
            break;
    CHECK(i == 8);
    UasBrDone(&Br, UAS_BR_ANS_OK);
    Note(RDCUUAS_FAIL_E_TIMEOUT, 300);
    CHECK(Build() == UAS_BR_FAILS && w[3] == 1 && (w[4] >> 24) == RDCUUAS_FAIL_E_TIMEOUT && w[36] == 300 &&
          (w[8] >> 24) == RDCUUAS_FAIL_E_SENSE && w[37] == 201);
}

/* Telemetry that changes at every send does not starve the failures:
   each new failure goes on the failures' turn, the send after a
   telemetry: at once when the turn is theirs (the note at 4), after one
   telemetry when the failures were just sent (the note at 5). */
static void TestTurns(void)
{
    int k;
    int fails = 0;
    int tele = 0;
    ULONG kind;

    Fresh();
    for (k = 0; k < 20; k++) {
        S.Active = (ULONG)k;            /* moves every second */
        if (k == 4 || k == 5)
            Note(RDCUUAS_FAIL_E_SENSE, (ULONG)k);
        kind = Build();
        if (kind == UAS_BR_FAILS) {
            fails++;
            CHECK(k == 1 || k == 4 || k == 6);
        } else {
            CHECK(kind == UAS_BR_TELE);
            tele++;
        }
        UasBrDone(&Br, UAS_BR_ANS_OK);
    }
    CHECK(fails == 3 && tele == 17);
    CHECK(Br.FailSent == 2);
}

static void TestVersions(void)
{
    ULONG *w = Br.Rec;

    /* version 2 refused: version 1, 144 bytes, no times or bits */
    Fresh();
    CHECK(Build() == UAS_BR_TELE);
    UasBrDone(&Br, UAS_BR_ANS_OK);
    Note(RDCUUAS_FAIL_E_SENSE, 9);
    S.AtaRefused = 1;
    CHECK(Build() == UAS_BR_FAILS && w[1] == 2);
    UasBrDone(&Br, UAS_BR_ANS_REFUSED);
    CHECK(!Br.FailOff && Br.FailV1);
    CHECK(Build() == UAS_BR_FAILS && w[1] == 1 && w[2] == 144 && Br.Bytes == 144);
    CHECK(w[36] == 0 && w[44] == 0 && w[4] == 0x01010385UL);
    /* version 1 refused too: no failures again, the telemetry still */
    UasBrDone(&Br, UAS_BR_ANS_REFUSED);
    CHECK(Br.FailOff);
    Note(RDCUUAS_FAIL_E_SENSE, 10);
    CHECK(Build() == UAS_BR_NONE);
    S.Counters[0]++;
    CHECK(Build() == UAS_BR_TELE);
    UasBrDone(&Br, UAS_BR_ANS_OK);
    CHECK(Build() == UAS_BR_NONE);

    /* a bus that does not know the record: no failures again */
    Fresh();
    CHECK(Build() == UAS_BR_TELE);
    UasBrDone(&Br, UAS_BR_ANS_OK);
    CHECK(Build() == UAS_BR_FAILS);
    UasBrDone(&Br, UAS_BR_ANS_UNKNOWN);
    CHECK(Br.FailOff && !Br.TeleOff);

    /* a telemetry refused as malformed is tried again, not turned off */
    Fresh();
    CHECK(Build() == UAS_BR_TELE);
    UasBrDone(&Br, UAS_BR_ANS_REFUSED);
    CHECK(!Br.TeleOff);
    CHECK(Build() == UAS_BR_FAILS);
    UasBrDone(&Br, UAS_BR_ANS_OTHER);
    CHECK(Build() == UAS_BR_TELE && w[3] == 2);
}

/* A new bind: the telemetry sent again in full, the new ring owed once
   even while empty and its count from 0; the refusals kept. */
static void TestBind(void)
{
    ULONG *w = Br.Rec;

    Fresh();
    CHECK(Build() == UAS_BR_TELE);
    UasBrDone(&Br, UAS_BR_ANS_OK);
    Note(RDCUUAS_FAIL_E_SENSE, 1);
    Note(RDCUUAS_FAIL_E_SENSE, 2);
    CHECK(Build() == UAS_BR_FAILS && w[3] == 2);
    UasBrDone(&Br, UAS_BR_ANS_REFUSED);       /* version 1 from now on */
    CHECK(Build() == UAS_BR_FAILS && w[1] == 1);
    UasBrDone(&Br, UAS_BR_ANS_OK);
    CHECK(Build() == UAS_BR_NONE);
    UasBrBind(&Br);
    memset(&F, 0, sizeof(F));
    CHECK(Build() == UAS_BR_TELE && w[3] == 2);
    UasBrDone(&Br, UAS_BR_ANS_OK);
    CHECK(Build() == UAS_BR_FAILS && w[1] == 1 && w[3] == 0 && w[4] == 0);
    UasBrDone(&Br, UAS_BR_ANS_OK);
    CHECK(Build() == UAS_BR_NONE);
    Note(RDCUUAS_FAIL_E_SENSE, 3);
    CHECK(Build() == UAS_BR_FAILS && w[3] == 1);
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuastbBody)
{
    TestTelemetry();
    TestFailures();
    TestTurns();
    TestVersions();
    TestBind();
    printf("rdcuastb: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
