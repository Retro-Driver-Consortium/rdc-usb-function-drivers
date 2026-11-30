/*
 * rdcucdmc.h - the MMC commands of the CD and DVD command set written in
 * this repository (rdcucdmc.c; design record 0007, sections 5 and 10):
 * READ(12), READ TOC/PMA/ATIP in each of its formats, GET CONFIGURATION,
 * the capabilities page of MODE SENSE, the sense data's decoding, the
 * drive's set-up, and of the audio commands READ SUB-CHANNEL in any form
 * with the parsers of its data, PLAY AUDIO (10) and PLAY AUDIO (12).
 * Included by rdcucdif.h after the drive's structure; not included on its
 * own.
 *
 * Every layout is taken from the command's description in SCSI Multimedia
 * Commands (MMC-6, T10/1836-D) and, for the sense data, SCSI Primary
 * Commands (SPC-4, T10/1731-D), named at each place it is used; for the
 * audio commands, which MMC-6 leaves to MMC-4 (its Annex E.7), SCSI
 * Multimedia Commands - 4 (MMC-4, T10/1545-D), by clause name.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUCDMC_H
#define RDCUCDMC_H

/* What a check condition means for the drive's user (RdcuCdSenseClass) */
#define RDCU_CD_SENSE_NONE              0   /* NO SENSE, RECOVERED ERROR */
#define RDCU_CD_SENSE_NO_MEDIUM         1   /* NOT READY, 3Ah: medium not present */
#define RDCU_CD_SENSE_TRAY_OPEN         2   /* NOT READY, 3Ah/02h: medium not present, tray open */
#define RDCU_CD_SENSE_BECOMING_READY    3   /* NOT READY, 04h/01h: becoming ready */
#define RDCU_CD_SENSE_NOT_READY         4   /* any other NOT READY */
#define RDCU_CD_SENSE_MEDIUM_CHANGED    5   /* UNIT ATTENTION, 28h: not ready to ready change, medium may have changed */
#define RDCU_CD_SENSE_RESET             6   /* UNIT ATTENTION, 29h: power on, reset or bus device reset */
#define RDCU_CD_SENSE_ATTENTION         7   /* any other UNIT ATTENTION */
#define RDCU_CD_SENSE_MEDIUM_ERROR      8   /* MEDIUM ERROR */
#define RDCU_CD_SENSE_INCOMPATIBLE      9   /* 30h: incompatible medium installed, whatever the key */
#define RDCU_CD_SENSE_RANGE             10  /* ILLEGAL REQUEST, 21h: logical block address out of range */
#define RDCU_CD_SENSE_PROTECTED         11  /* ILLEGAL REQUEST, 6Fh: copy protection key exchange failure */
#define RDCU_CD_SENSE_ILLEGAL           12  /* any other ILLEGAL REQUEST */
#define RDCU_CD_SENSE_HARDWARE          13  /* HARDWARE ERROR */
#define RDCU_CD_SENSE_RETRY             14  /* ABORTED COMMAND: worth sending again */
#define RDCU_CD_SENSE_BLANK             15  /* BLANK CHECK */
#define RDCU_CD_SENSE_OTHER             16

/* READ TOC/PMA/ATIP, the Format field (MMC-6, READ TOC/PMA/ATIP, 43h) */
#define RDCU_CD_TOC_TOC         0
#define RDCU_CD_TOC_SESSION     1
#define RDCU_CD_TOC_FULL        2
#define RDCU_CD_TOC_PMA         3
#define RDCU_CD_TOC_ATIP        4
#define RDCU_CD_TOC_CDTEXT      5

#define RDCU_CD_LEADOUT         0xAA    /* the lead-out's track number in a TOC */

/* GET CONFIGURATION, the RT field (MMC-6, GET CONFIGURATION, 46h) */
#define RDCU_CD_RT_ALL          0
#define RDCU_CD_RT_CURRENT      1
#define RDCU_CD_RT_ONE          2

/* What kind of medium a profile is (RdcuCdProfileMedium) */
#define RDCU_CD_MEDIUM_NONE     0       /* profile 0000h: no current profile */
#define RDCU_CD_MEDIUM_CD       1       /* 0008h to 000Ah */
#define RDCU_CD_MEDIUM_DVD      2       /* 0010h to 002Bh */
#define RDCU_CD_MEDIUM_BD       3       /* 0040h to 0043h */
#define RDCU_CD_MEDIUM_HDDVD    4       /* 0050h to 005Ah */
#define RDCU_CD_MEDIUM_OTHER    5

/* READ SUB-CHANNEL, the sub-channel parameter list codes (MMC-4, READ
   SUB-CHANNEL, 42h, its sub-channel data formats) */
#define RDCU_CD_SUBQ_POSITION   1       /* CD current position */
#define RDCU_CD_SUBQ_CATALOG    2       /* media catalogue number (UPC/EAN) */
#define RDCU_CD_SUBQ_ISRC       3       /* track international standard recording code */

/* The audio status of the sub-channel data header (MMC-4, READ SUB-CHANNEL,
   the audio status codes) */
#define RDCU_CD_AUDIO_INVALID   0x00    /* not supported or not valid */
#define RDCU_CD_AUDIO_PLAYING   0x11    /* play operation in progress */
#define RDCU_CD_AUDIO_PAUSED    0x12    /* play operation paused */
#define RDCU_CD_AUDIO_COMPLETED 0x13    /* play operation completed, reported once */
#define RDCU_CD_AUDIO_ERROR     0x14    /* play operation stopped by an error, reported once */
#define RDCU_CD_AUDIO_NONE      0x15    /* no current audio status to return */

/* PLAY AUDIO (10) and (12): the starting LBA that means the current optical
   position (MMC-4, PLAY AUDIO (10), PLAY AUDIO (12)); in the play state, a
   start and end the core does not know */
#define RDCU_CD_PLAY_CURRENT    0xFFFFFFFFUL

/* One track of a TOC in format 0 */
typedef struct _RDCU_CD_TRACK {
    UCHAR   Track;          /* 1 to 99, or RDCU_CD_LEADOUT */
    UCHAR   Adr;            /* the Q sub-channel's ADR */
    UCHAR   Control;        /* its CONTROL: bit 2 set for a data track */
    ULONG   Address;        /* the start: an LBA, or with MSF minute << 16 | second << 8 | frame */
} RDCU_CD_TRACK;

/* The session information of format 1 */
typedef struct _RDCU_CD_SESSION {
    UCHAR   First;          /* first complete session */
    UCHAR   Last;           /* last complete session */
    UCHAR   Track;          /* first track of the last complete session */
    UCHAR   Adr;
    UCHAR   Control;
    ULONG   Address;        /* that track's start, as in RDCU_CD_TRACK */
} RDCU_CD_SESSION;

/* The ATIP of format 4: recordable and rewritable discs only */
typedef struct _RDCU_CD_ATIP {
    UCHAR   Rewritable;     /* Disc Type: 1 CD-RW, 0 CD-R */
    UCHAR   SubType;        /* Disc Sub-Type */
    ULONG   LeadIn;         /* ATIP start time of lead-in, minute << 16 | second << 8 | frame */
    ULONG   LeadOut;        /* ATIP last possible start time of lead-out, the same */
} RDCU_CD_ATIP;

/* The CD current position of READ SUB-CHANNEL, format 1 */
typedef struct _RDCU_CD_POSITION {
    UCHAR   AudioStatus;    /* RDCU_CD_AUDIO_* */
    UCHAR   Adr;            /* the Q sub-channel's ADR */
    UCHAR   Control;        /* its CONTROL: bit 2 set for a data track */
    UCHAR   Track;
    UCHAR   Index;
    ULONG   Absolute;       /* on the disc: an LBA (signed: negative in the lead-in), or with MSF minute << 16 | second << 8 | frame */
    ULONG   Relative;       /* in the track, the same (an LBA negative in the pregap, index 0) */
} RDCU_CD_POSITION;

/* The CD/DVD capabilities and mechanical status page, 2Ah */
typedef struct _RDCU_CD_CAPS {
    UCHAR   ReadCdR;
    UCHAR   ReadCdRw;
    UCHAR   ReadDvdRom;
    UCHAR   ReadDvdR;
    UCHAR   ReadDvdRam;
    UCHAR   AudioPlay;
    UCHAR   CddaCommands;   /* CD-DA commands supported (READ CD of audio sectors) */
    UCHAR   Lock;           /* PREVENT ALLOW MEDIUM REMOVAL locks the medium */
    UCHAR   Locked;         /* and it is locked now */
    UCHAR   Eject;          /* START STOP UNIT can eject */
    UCHAR   Loading;        /* loading mechanism type: 0 caddy, 1 tray, 2 pop-up, 4 and 5 changers */
    ULONG   MaxReadKBs;     /* maximum read speed in kB/s where the page carries it, else 0 */
    ULONG   BufferKB;       /* buffer size in KB where the page carries it, else 0 */
} RDCU_CD_CAPS;

void  RdcuCdFill(void *p, int v, ULONG n);
void  RdcuCdCopy(void *d, const void *s, ULONG n);
void  RdcuCdInit(RDCU_CD *cd, RDCU_CD_PACKET packet, RDCU_CD_CLOCK clock, void *priv, UCHAR *small, int hotplug);
int   RdcuCdMediaChanged(RDCU_CD *cd);

int   RdcuCdSenseParse(const UCHAR *s, ULONG n, UCHAR *key, UCHAR *asc, UCHAR *ascq);
int   RdcuCdSenseClass(UCHAR key, UCHAR asc, UCHAR ascq);
int   RdcuCdLastSense(RDCU_CD *cd);

int   RdcuCdRead12(RDCU_CD *cd, ULONG lba, ULONG n, UCHAR *buf);

int   RdcuCdReadToc(RDCU_CD *cd, UCHAR format, int msf, UCHAR number, UCHAR *buf, ULONG len);
int   RdcuCdTocTrack(const UCHAR *toc, int n, UCHAR track, RDCU_CD_TRACK *t);
int   RdcuCdTocSession(const UCHAR *toc, int n, RDCU_CD_SESSION *s);
int   RdcuCdFullTocCount(const UCHAR *toc, int n);
int   RdcuCdFullTocFind(const UCHAR *toc, int n, UCHAR session, UCHAR point);
int   RdcuCdTocAtip(const UCHAR *toc, int n, RDCU_CD_ATIP *a);

int   RdcuCdGetConfiguration(RDCU_CD *cd, UCHAR rt, ULONG start, UCHAR *buf, ULONG len);
int   RdcuCdCurrentProfile(const UCHAR *cfg, int n);
int   RdcuCdFindFeature(const UCHAR *cfg, int n, ULONG code, int *current);
int   RdcuCdProfileMedium(int profile);

int   RdcuCdModeSenseCaps(RDCU_CD *cd, UCHAR *buf, ULONG len, RDCU_CD_CAPS *caps);
int   RdcuCdParseCaps(const UCHAR *ms, int n, RDCU_CD_CAPS *caps);

int   RdcuCdReadSubChannel(RDCU_CD *cd, UCHAR format, int msf, UCHAR track, UCHAR *buf, ULONG len);
int   RdcuCdSubQPosition(const UCHAR *q, int n, RDCU_CD_POSITION *p);
int   RdcuCdSubQCatalog(const UCHAR *q, int n, char *mcn);
int   RdcuCdSubQIsrc(const UCHAR *q, int n, char *isrc);
int   RdcuCdPlayAudio10(RDCU_CD *cd, ULONG lba, ULONG n);
int   RdcuCdPlayAudio12(RDCU_CD *cd, ULONG lba, ULONG n);

#endif
