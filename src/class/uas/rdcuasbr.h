/*
 * rdcuasbr.h - the bus's two records of the UAS WDM front end (rdcuasbr.c;
 * design record 0037, section 17.5; roadmap question 1096): the telemetry
 * and the last failures that rdc-usb-windows's bus takes by
 * IOCTL_RDCU_TELEMETRY for its snapshot, built from the UAS core's
 * RdcuUasStats and RdcuUasFailures, and which of them to send next.
 *
 * The bus's layout is its src/include/rdcu_xfer.h's (RDCU_TELEMETRY,
 * RDCU_FAILURES and RDCU_FAILURES2), held here as numbers, since the class
 * build reaches no header of rdc-usb-windows; the record and its rules are
 * xHCI98 3.6.0.0's (uas_xport.c, uasTeleBuild 1341-1402, uasFailBuild
 * 1305-1337, uasTeleDone 1265-1299). Pure: no system header, no lock, no
 * call out; the caller serialises the calls on one UAS_BR.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUASBR_H
#define RDCUASBR_H

#include "rdcuasif.h"

#include "rdcuasbp.h"

/* IOCTL_RDCU_TELEMETRY: CTL_CODE(22h, F9Bh, METHOD_NEITHER,
   FILE_ANY_ACCESS), internal, Argument1 the record. */
#define UAS_BR_IOCTL                0x00223E6FUL

/* The telemetry (RDCU_TELE_*): 41 words. */
#define UAS_BR_TELE_SIGNATURE       0x54383958UL    /* 'X98T' */
#define UAS_BR_TELE_VERSION         1UL
#define UAS_BR_TELE_WORDS           41
#define UAS_BR_TELE_SIG             0
#define UAS_BR_TELE_VER             1
#define UAS_BR_TELE_SIZE            2
#define UAS_BR_TELE_SEQUENCE        3
#define UAS_BR_TELE_COMMAND_BYTES   4
#define UAS_BR_TELE_POLICY_SOURCE   5
#define UAS_BR_TELE_STREAMED        6
#define UAS_BR_TELE_QUEUE_DEPTH     7
#define UAS_BR_TELE_ACTIVE          8
#define UAS_BR_TELE_ACTIVE_MAX      9
#define UAS_BR_TELE_COMMANDS        10
#define UAS_BR_TELE_DATA_COMMANDS   11
#define UAS_BR_TELE_DATA_LO         12
#define UAS_BR_TELE_DATA_HI         13
#define UAS_BR_TELE_LENGTH_MAX      14
#define UAS_BR_TELE_HIST            15      /* 9 words */
#define UAS_BR_TELE_DEPTH_HIST      24      /* 6 words */
#define UAS_BR_TELE_COUNTERS        30      /* 8 words, RDCUUAS_CTR_* */
#define UAS_BR_TELE_UNSUPPORTED     38
#define UAS_BR_TELE_MALFORMED       39
#define UAS_BR_TELE_TRANSPORT       40
#define UAS_BR_TELE_SRC_UNASKED     0UL     /* the transfer policy not asked (question 1020) */

/* The failures (RDCU_FAIL_*): version 1 36 words, version 2 45. */
#define UAS_BR_FAIL_SIGNATURE       0x46383958UL    /* 'X98F' */
#define UAS_BR_FAIL_VERSION         1UL
#define UAS_BR_FAIL_VERSION2        2UL
#define UAS_BR_FAIL_RECORDS         8
#define UAS_BR_FAIL_WORDS           4
#define UAS_BR_FAIL_SIG             0
#define UAS_BR_FAIL_VER             1
#define UAS_BR_FAIL_SIZE            2
#define UAS_BR_FAIL_COUNT           3
#define UAS_BR_FAIL_AT              4
#define UAS_BR_FAIL_TOTAL_WORDS     (UAS_BR_FAIL_AT + UAS_BR_FAIL_RECORDS * UAS_BR_FAIL_WORDS)
#define UAS_BR_FAIL_TIMES_AT        UAS_BR_FAIL_TOTAL_WORDS
#define UAS_BR_FAIL_ATA_AT          (UAS_BR_FAIL_TIMES_AT + UAS_BR_FAIL_RECORDS)
#define UAS_BR_FAIL_TOTAL_WORDS2    (UAS_BR_FAIL_ATA_AT + 1)

#define UAS_BR_WORDS                UAS_BR_FAIL_TOTAL_WORDS2    /* the larger record */

/* What UasBrBuild built. */
#define UAS_BR_NONE                 0UL
#define UAS_BR_TELE                 1UL
#define UAS_BR_FAILS                2UL

/* How the bus answered, as the front end folds its status. */
#define UAS_BR_ANS_OK               0UL     /* NT_SUCCESS */
#define UAS_BR_ANS_UNKNOWN          1UL     /* STATUS_NOT_SUPPORTED, STATUS_INVALID_DEVICE_REQUEST: not this project's bus */
#define UAS_BR_ANS_REFUSED          2UL     /* STATUS_INVALID_PARAMETER: a record it does not know */
#define UAS_BR_ANS_OTHER            3UL     /* anything else (STATUS_DEVICE_BUSY before the telemetry, a cancel): tried again */

typedef struct UasBr {
    ULONG           Last[UAS_BR_TELE_WORDS];    /* the telemetry the bus last took, its sequence 0 */
    ULONG           Rec[UAS_BR_WORDS];          /* the record built, until UasBrDone */
    ULONG           CommandBytes;
    ULONG           PolicySource;
    ULONG           PolicyUnsupported, PolicyMalformed, PolicyTransport;
    ULONG           Kind;                       /* UAS_BR_* of Rec */
    ULONG           Bytes;                      /* its size */
    ULONG           Sequence;                   /* the telemetry's, from 1 */
    ULONG           FailSent;                   /* the failures' count the bus last took */
    BOOLEAN         FailOwed;                   /* a bind's first ring owed whatever its count */
    BOOLEAN         FailTurn;                   /* the failures' turn, after a telemetry send */
    BOOLEAN         FailV1;                     /* version 2 refused: version 1 */
    BOOLEAN         FailOff;                    /* version 1 refused too, or not known: no failures */
    BOOLEAN         TeleOff;                    /* not this project's bus: nothing sent */
    UCHAR           Reserved[3];
} UAS_BR;

/* The function device's life: nothing taken, nothing refused. */
void UasBrInit(UAS_BR *br);

/* A new bind of the engine: the last telemetry and the turn forgotten, the
   new instance's ring owed once whatever its count (question 1099); the
   refusals kept, the bus being the same. */
void UasBrBind(UAS_BR *br);

/* The record to send now into br->Rec, br->Bytes its size: UAS_BR_TELE
   when a word but the sequence differs from the last the bus took (the
   failures' turn next), else UAS_BR_FAILS when new failures are owed (on
   their turn first), else UAS_BR_NONE. li gives the units' numbers for
   the refusal bits. */
ULONG UasBrBuild(UAS_BR *br, const RDCUUAS_STATS *s, const RDCUUAS_FAILS *f,
                 const RDCUUAS_LUN_INFO *li);

/* The bus's answer to the record built (answer UAS_BR_ANS_*). */
void UasBrDone(UAS_BR *br, ULONG answer);

#endif /* RDCUASBR_H */
