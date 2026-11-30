/*
 * rdcucdtf.h - a fake MMC drive for the host test of the CD and DVD
 * command set (tests/host/rdcucdtm.c; design record 0007, section 6): the
 * packet function and the clock a host gives the core, answering from a
 * model of a drive and its medium.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUCDTF_H
#define RDCUCDTF_H

#include "rdcucdif.h"

#define FAKE_NONE       0       /* no medium; the tray closed */
#define FAKE_CDROM      1       /* a pressed CD: profile 0008h */
#define FAKE_CDRW       2       /* a CD-RW: profile 000Ah, with a PMA and an ATIP */
#define FAKE_DVD        3       /* a DVD-ROM: profile 0010h */
#define FAKE_AUDIO      4       /* an audio CD: profile 0008h, audio tracks with a catalog number and ISRCs */

typedef struct _FAKE_DRIVE {
    int     Medium;             /* FAKE_* */
    int     TrayOpen;
    int     Locked;
    ULONG   Blocks;             /* the medium's sectors */
    int     Tracks;             /* data tracks on a CD; each Blocks / Tracks long */
    int     Autosense;          /* answer a check condition with 2 and the sense */
    int     NoGetConfig;        /* an older drive: GET CONFIGURATION unknown */
    int     BlockDesc;          /* MODE SENSE answers with an 8-byte block descriptor */
    int     PageLen;            /* MODE SENSE's page length (byte 1); 0: 1Ch */
    int     SenseFails;         /* REQUEST SENSE fails this many times */
    int     TransportFails;     /* this many commands fail with -1 */
    int     Busy;               /* this many medium commands answer NOT READY, becoming ready */
    UCHAR   Attention;          /* an ASC to report as UNIT ATTENTION before the next command, 0 none */
    UCHAR   FailOp;             /* fail commands with this operation code ... */
    int     FailCount;          /* ... this many times ... */
    UCHAR   FailKey, FailAsc, FailAscq; /* ... with this sense */
    UCHAR   Sense[18];          /* what REQUEST SENSE returns next */
    long    Transfer;           /* no more than this many bytes reach buf; -1: all */
    UCHAR   TransferOp;         /* ... for commands of this operation code only; 0: every command */
    long    LenField;           /* the length field a TOC, configuration or mode answer gives; -1: its own */
    ULONG   Now;                /* the clock, in milliseconds */
    UCHAR   Audio;              /* the audio status READ SUB-CHANNEL reports (11h to 15h) */
    ULONG   Pos;                /* the current position, an LBA */
    ULONG   PlayEnd;            /* the end of the play, exclusive */
    /* what the core sent */
    int     Count[256];         /* commands by operation code */
    int     Commands;
    UCHAR   LastCdb[12];
    ULONG   LastLen;
    ULONG   LastMs;
    void   *LastBuf;
    ULONG   LastDone;           /* the bytes the last command moved, as given back */
} FAKE_DRIVE;

void  FakeReset(FAKE_DRIVE *f, int medium);
void  FakeInsert(FAKE_DRIVE *f, int medium);
int   FakePacket(void *priv, const UCHAR *cdb, void *buf, ULONG len, ULONG ms, UCHAR *sense, ULONG *done);
ULONG FakeClock(void *priv);
UCHAR FakeByte(ULONG lba, ULONG off);   /* the byte at off in the cooked sector lba */

#endif
