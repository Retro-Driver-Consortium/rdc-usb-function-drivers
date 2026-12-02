/*
 * rdcuasbr.c - the bus's two records of the UAS WDM front end (see
 * rdcuasbr.h; design record 0037, section 17.5; roadmap question 1096),
 * after xHCI98 3.6.0.0's uasTeleBuild, uasFailBuild and uasTeleDone
 * (uas_xport.c 1265-1402), written here over the UAS core's upward
 * interface: the telemetry from RdcuUasStats, each failure from
 * RdcuUasFailures packed by UasFailPack (rdcuasdc.c, arrived), and xHCI98's
 * turns, so that telemetry that changes every second under sustained I/O
 * does not starve the failures.
 *
 * Context: pure, any; no lock taken, none needed but the caller's
 * serialisation of the calls on one UAS_BR.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuasbr.h"
#include "rdcuasdc.h"

/* The sizes the bus checks (rdcu_xfer.h's sizeof of each record), and the
   counts the records carry as the core gives them. */
typedef char UasBrCheck[(UAS_BR_TELE_WORDS * 4 == 164 && UAS_BR_FAIL_TOTAL_WORDS * 4 == 144 &&
                         UAS_BR_FAIL_TOTAL_WORDS2 * 4 == 180 &&
                         UAS_BR_FAIL_RECORDS == RDCUUAS_FAIL_RECORDS &&
                         UAS_BR_TELE_DEPTH_HIST - UAS_BR_TELE_HIST == RDCUUAS_TELE_BUCKETS &&
                         UAS_BR_TELE_COUNTERS - UAS_BR_TELE_DEPTH_HIST == RDCUUAS_TELE_DEPTHS &&
                         UAS_BR_TELE_UNSUPPORTED - UAS_BR_TELE_COUNTERS == RDCUUAS_CTRS &&
                         RDCUUAS_FAIL_X_DATA_POSTED == 0x20UL && RDCUUAS_FAIL_E_GIVEN_UP == 10UL &&
                         RDCUUAS_FAIL_O_INTERNAL == 2UL) ? 1 : -1];

static void brZero(ULONG *w, ULONG n)
{
    ULONG i;

    for (i = 0; i < n; i++) {
        w[i] = 0;
    }
}

void UasBrInit(UAS_BR *br)
{
    brZero(br->Last, UAS_BR_TELE_WORDS);
    brZero(br->Rec, UAS_BR_WORDS);
    br->Kind = UAS_BR_NONE;
    br->Bytes = 0;
    br->Sequence = 0;
    br->CommandBytes = 0;
    br->PolicySource = UAS_BR_TELE_SRC_UNASKED;
    br->PolicyUnsupported = br->PolicyMalformed = br->PolicyTransport = 0;
    br->FailSent = 0;
    br->FailOwed = TRUE;
    br->FailTurn = FALSE;
    br->FailV1 = FALSE;
    br->FailOff = FALSE;
    br->TeleOff = FALSE;
    br->Reserved[0] = 0;
    br->Reserved[1] = 0;
    br->Reserved[2] = 0;
}

void UasBrBind(UAS_BR *br)
{
    brZero(br->Last, UAS_BR_TELE_WORDS);
    br->Kind = UAS_BR_NONE;
    br->Bytes = 0;
    br->FailSent = 0;
    br->FailOwed = TRUE;
    br->FailTurn = FALSE;
}

/* The failure record into Rec, version 2 unless the bus refused it: the
   entries the core noted (an entry not yet written, its event 0, left 0,
   as xHCI98's ring starts zeroed; by its event, not by the count, so that
   a count that has wrapped still sends the eight it holds), their seconds, and each unit's refusal bits at its
   unit number (LUNs 0 to 15), from the core's bits by place. FALSE when
   none is owed. */
static BOOLEAN brFails(UAS_BR *br, const RDCUUAS_STATS *s, const RDCUUAS_FAILS *f,
                       const RDCUUAS_LUN_INFO *li)
{
    const RDCUUAS_FAIL *e;
    ULONG *w;
    ULONG ata;
    ULONG i;

    if (br->FailOff || (!br->FailOwed && f->Count == br->FailSent)) {
        return FALSE;
    }
    w = br->Rec;
    brZero(w, UAS_BR_WORDS);
    w[UAS_BR_FAIL_SIG] = UAS_BR_FAIL_SIGNATURE;
    w[UAS_BR_FAIL_VER] = br->FailV1 ? UAS_BR_FAIL_VERSION : UAS_BR_FAIL_VERSION2;
    br->Bytes = (br->FailV1 ? UAS_BR_FAIL_TOTAL_WORDS : UAS_BR_FAIL_TOTAL_WORDS2) * 4UL;
    w[UAS_BR_FAIL_SIZE] = br->Bytes;
    w[UAS_BR_FAIL_COUNT] = f->Count;
    for (i = 0; i < UAS_BR_FAIL_RECORDS; i++) {
        e = &f->Entry[i];
        if (e->Event == 0) {
            continue;
        }
        UasFailPack(w + UAS_BR_FAIL_AT + i * UAS_BR_FAIL_WORDS, e->Event, e->Origin, e->Tag, e->Opcode,
                    e->SrbStatus, e->ScsiStatus, e->Sense, e->SenseLength, e->SlotState, e->Xfers,
                    e->TimeoutS, e->Length);
        if (!br->FailV1) {
            w[UAS_BR_FAIL_TIMES_AT + i] = e->At;
        }
    }
    if (!br->FailV1) {
        ata = 0;
        for (i = 0; i < li->Count && i < RDCUUAS_MAX_LUNS; i++) {
            if (li->Lun[i] < 16) {
                ata |= ((s->AtaRefused >> (2 * i)) & 3UL) << (2 * li->Lun[i]);
            }
        }
        w[UAS_BR_FAIL_ATA_AT] = ata;
    }
    br->FailTurn = FALSE;
    br->Kind = UAS_BR_FAILS;
    return TRUE;
}

ULONG UasBrBuild(UAS_BR *br, const RDCUUAS_STATS *s, const RDCUUAS_FAILS *f,
                 const RDCUUAS_LUN_INFO *li)
{
    ULONG *w;
    ULONG i;

    br->Kind = UAS_BR_NONE;
    br->Bytes = 0;
    if (br->TeleOff) {
        return UAS_BR_NONE;
    }
    /* the failures' turn first, after a telemetry the bus was sent */
    if (br->FailTurn && brFails(br, s, f, li)) {
        return UAS_BR_FAILS;
    }
    w = br->Rec;
    brZero(w, UAS_BR_WORDS);
    w[UAS_BR_TELE_SIG] = UAS_BR_TELE_SIGNATURE;
    w[UAS_BR_TELE_VER] = UAS_BR_TELE_VERSION;
    w[UAS_BR_TELE_SIZE] = UAS_BR_TELE_WORDS * 4UL;
    w[UAS_BR_TELE_COMMAND_BYTES] = br->CommandBytes ? br->CommandBytes : s->CommandBytes;
    w[UAS_BR_TELE_POLICY_SOURCE] = br->PolicySource;
    w[UAS_BR_TELE_UNSUPPORTED] = br->PolicyUnsupported;
    w[UAS_BR_TELE_MALFORMED] = br->PolicyMalformed;
    w[UAS_BR_TELE_TRANSPORT] = br->PolicyTransport;
    w[UAS_BR_TELE_STREAMED] = s->Streamed ? 1UL : 0UL;
    w[UAS_BR_TELE_QUEUE_DEPTH] = s->QueueDepth;
    w[UAS_BR_TELE_ACTIVE] = s->Active;
    w[UAS_BR_TELE_ACTIVE_MAX] = s->ActiveMax;
    w[UAS_BR_TELE_COMMANDS] = s->Counters[RDCUUAS_CTR_COMMANDS];
    w[UAS_BR_TELE_DATA_COMMANDS] = s->DataCommands;
    w[UAS_BR_TELE_DATA_LO] = s->DataLo;
    w[UAS_BR_TELE_DATA_HI] = s->DataHi;
    w[UAS_BR_TELE_LENGTH_MAX] = s->LengthMax;
    for (i = 0; i < RDCUUAS_TELE_BUCKETS; i++) {
        w[UAS_BR_TELE_HIST + i] = s->Hist[i];
    }
    for (i = 0; i < RDCUUAS_TELE_DEPTHS; i++) {
        w[UAS_BR_TELE_DEPTH_HIST + i] = s->DepthHist[i];
    }
    for (i = 0; i < RDCUUAS_CTRS; i++) {
        w[UAS_BR_TELE_COUNTERS + i] = s->Counters[i];
    }
    /* the sequence is the one word that moves at every send: 0 on both
       sides of the compare */
    for (i = 0; i < UAS_BR_TELE_WORDS; i++) {
        if (w[i] != br->Last[i]) {
            break;
        }
    }
    if (i == UAS_BR_TELE_WORDS) {
        /* nothing new in the telemetry: the failures, when owed */
        return brFails(br, s, f, li) ? UAS_BR_FAILS : UAS_BR_NONE;
    }
    br->FailTurn = TRUE;
    br->Sequence++;
    w[UAS_BR_TELE_SEQUENCE] = br->Sequence;
    br->Bytes = UAS_BR_TELE_WORDS * 4UL;
    br->Kind = UAS_BR_TELE;
    return UAS_BR_TELE;
}

void UasBrDone(UAS_BR *br, ULONG answer)
{
    ULONG i;

    if (br->Kind == UAS_BR_FAILS) {
        /* a bus that knows version 1 only refuses version 2 as malformed:
           version 1 next; a second refusal, or a bus that knows neither,
           ends the failures */
        if (answer == UAS_BR_ANS_REFUSED && !br->FailV1) {
            br->FailV1 = TRUE;
        } else if (answer == UAS_BR_ANS_REFUSED || answer == UAS_BR_ANS_UNKNOWN) {
            br->FailOff = TRUE;
        } else if (answer == UAS_BR_ANS_OK) {
            br->FailSent = br->Rec[UAS_BR_FAIL_COUNT];
            br->FailOwed = FALSE;
        }
    } else if (br->Kind == UAS_BR_TELE) {
        if (answer == UAS_BR_ANS_UNKNOWN) {
            br->TeleOff = TRUE;
        } else if (answer == UAS_BR_ANS_OK) {
            for (i = 0; i < UAS_BR_TELE_WORDS; i++) {
                br->Last[i] = br->Rec[i];
            }
            br->Last[UAS_BR_TELE_SEQUENCE] = 0;
        }
    }
    br->Kind = UAS_BR_NONE;
}
