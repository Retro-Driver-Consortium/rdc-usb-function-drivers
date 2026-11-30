/*
 * rdcucdco.c - the CD and DVD command set: SCSI MMC commands and the
 * medium's state of a CD or DVD drive, reached only through the packet
 * function its host gives it (design record 0007).
 *
 * Arrived from src/core/cdrom.c in the WINUSB 1.2 snapshot, drawn by responsibility
 * (roadmap question 12): its MMC commands and its medium tracking, lines
 * 1-6, 58-181, 265-305 and 325-370 of it, and its audio commands, 371-423
 * and the STOP PLAY/SCAN of its DOS stop request, 669-674 (the audio step,
 * record 0007, section 10). The DOS unit slots, the block device and the
 * requests of the DOS CD-ROM device driver interface that MSCDEX uses stay
 * with the DOS body in rdc-usb-dos (record 0007, section 2). Every line of
 * the source
 * is placed by scripts/arrival-cdrom/cdrom-ranges.json, whose edits, each
 * pinned with its reason, are the only changes of the code: the names here
 * (renames-cdrom.json, the rdcu prefix), the host's clock and packet
 * function in place of WINUSB's seam, sense data a transport took itself
 * (change C1), the READ TOC length kept within the bytes read (change
 * C2), the bytes a command moved given back by the packet function and no
 * answer parsed beyond them (change C3), no read or play count the command
 * block cannot carry (change C4), and the play state set by the audio
 * commands the drive accepted (change C5). The commands written here are in
 * rdcucdmc.c.
 *
 * Operating-system independent: no header of a system and no C library.
 * The return values are WINUSB's: 0 ok, 1 check condition (the sense in
 * cd->key, cd->asc, cd->ascq), -1 a transport error, -2 no medium.
 */

#include "rdcucdif.h"

ULONG RdcuCdBe32(const UCHAR *p)
{
    return ((ULONG)p[0] << 24) | ((ULONG)p[1] << 16) | ((ULONG)p[2] << 8) | p[3];
}

void RdcuCdPutBe32(UCHAR *p, ULONG v)
{
    p[0] = (UCHAR)(v >> 24);
    p[1] = (UCHAR)(v >> 16);
    p[2] = (UCHAR)(v >> 8);
    p[3] = (UCHAR)v;
}

/* one command; a check condition fetches the sense data, unless the transport took it
   itself and answered 2 with it in cd->small. 0 ok, 1 check condition, -1 error */
int RdcuCdCmd(struct RdcuCd *cd, const UCHAR *cdb, void *buf, ULONG len, ULONG ms)
{
    UCHAR rs[12];
    ULONG sg;
    int r;
    cd->got = 0;
    r = cd->packet(cd->priv, cdb, buf, len, ms, cd->small, &cd->got);
    if (r != 1 && r != 2) return r;
    RdcuCdFill(rs, 0, sizeof(rs));
    rs[0] = 0x03;               /* REQUEST SENSE */
    rs[4] = 18;
    if (r == 1) RdcuCdFill(cd->small, 0, 18);
    if (r == 2 || (cd->packet(cd->priv, rs, cd->small, 18, 2000, NULL, &sg) == 0 && sg >= 3)) {
        cd->key = cd->small[2] & 0x0F;
        cd->asc = cd->small[12];
        cd->ascq = cd->small[13];
    } else {
        cd->key = 0x02;         /* unknown: not ready */
        cd->asc = cd->ascq = 0;
    }
    if (cd->key == 0x06) {      /* unit attention: medium changed or drive reset */
        cd->changed = 1;
        cd->gen++;
        cd->media = 0;
        cd->paused = 0;         /* the play state was the previous disc's (question 48) */
        cd->pstart = cd->pend = 0;
    }
    return 1;
}

int RdcuCdReadCapacity(struct RdcuCd *cd)
{
    UCHAR c[12];
    RdcuCdFill(c, 0, sizeof(c));
    c[0] = 0x25;
    if (RdcuCdCmd(cd, c, cd->small, 8, 5000)) return -1;
    if (cd->got < 8) return -1;
    cd->blocks = RdcuCdBe32(cd->small) + 1;
    return 0;
}

/* medium state; 0 = ready */
int RdcuCdReady(struct RdcuCd *cd, int force)
{
    UCHAR c[12];
    int i, r = -1;
    ULONG now = cd->clock(cd->priv);
    if (!force && cd->media && now - cd->checked < 1000) return 0;
    /* no medium: asked again within half a second (Windows asks every drive at once when a
       folder opens, and the media check of the I/O Supervisor follows), the same answer */
    if (!force && !cd->media && cd->checked && now - cd->checked < 500) return -2;
    cd->checked = now;
    RdcuCdFill(c, 0, sizeof(c));
    for (i = 0; i < 4; i++) {
        r = RdcuCdCmd(cd, c, NULL, 0, 5000);        /* TEST UNIT READY */
        if (r != 1 || cd->key != 0x06) break;
    }
    if (r) {
        /* a medium is gone when the drive says so (NOT READY, medium not present) or after a
           few failures in a row: a drive busy with audio (CD players poll while the disc
           plays) or becoming ready answers BUSY / NOT READY now and then, and the disc must
           not vanish and come back for that */
        if (cd->media && !(r == 1 && cd->key == 0x02 && cd->asc == 0x3A) && ++cd->fails < 3) return 0;
        if (cd->media) {
            cd->changed = 1;
            cd->gen++;
        }
        cd->fails = 0;
        cd->media = 0;
        cd->paused = 0;
        cd->pstart = cd->pend = 0;
        return -2;
    }
    cd->fails = 0;
    if (!cd->media) {
        if (RdcuCdReadCapacity(cd)) return -2;
        cd->media = 1;
    }
    return 0;
}

/* cooked (2048) or raw (2352) sectors into buf, which the packet function can reach */
int RdcuCdReadSectors(struct RdcuCd *cd, ULONG lba, ULONG n, UCHAR *buf, int raw)
{
    UCHAR c[12];
    /* no more sectors than the command block's count carries (READ(10) 16 bits), and a
       length below bit 31, which is RDCU_CD_OUT */
    if (n == 0 || n > (raw ? 0x7FFFFFFFUL / RDCU_CD_RAWSECT : 0xFFFFUL)) return -1;
    RdcuCdFill(c, 0, sizeof(c));
    if (raw) {
        c[0] = 0xBE;            /* READ CD: any sector type, sync + headers + user data + EDC/ECC */
        RdcuCdPutBe32(c + 2, lba);
        c[6] = (UCHAR)(n >> 16);
        c[7] = (UCHAR)(n >> 8);
        c[8] = (UCHAR)n;
        c[9] = 0xF8;
    } else {
        c[0] = 0x28;            /* READ(10) */
        RdcuCdPutBe32(c + 2, lba);
        c[7] = (UCHAR)(n >> 8);
        c[8] = (UCHAR)n;
    }
    {
        /* GOOD with fewer bytes than the sectors is a failed read */
        int r = RdcuCdCmd(cd, c, buf, n * (raw ? RDCU_CD_RAWSECT : 2048), 20000);
        if (r == 0 && cd->got != n * (raw ? RDCU_CD_RAWSECT : 2048)) r = -1;
        return r;
    }
}

/* count cooked sectors from lba into buf, the medium checked first; a read is tried
   three times, and ends with -2 when a unit attention took the medium away */
int RdcuCdReadBlocks(struct RdcuCd *cd, ULONG lba, ULONG cnt, void *buf)
{
    int i, r = -1;
    if (RdcuCdReady(cd, 0)) return -2;
    for (i = 0; i < 3 && r; i++) {
        r = RdcuCdReadSectors(cd, (ULONG)lba, cnt, buf, 0);
        if (r == 1 && cd->key == 0x06 && !cd->media) return -2;
    }
    return r ? -1 : 0;
}

/* the Windows 9x port driver's query: the drive's medium. Bit 0: a medium is there,
   bits 8-15: count of medium changes */
int RdcuCdMedia(struct RdcuCd *cd)
{
    RdcuCdReady(cd, 0);
    return (cd->media ? 1 : 0) | ((int)cd->gen << 8);
}

/* the Windows 9x port driver's pass-through: one command the client built (len |
   RDCU_CD_OUT: data out; buf where the packet function can reach it, the host's to
   arrange). 0 ok, 1 check condition (18 bytes of sense data in sense), -1 error */
int RdcuCdPassThrough(struct RdcuCd *cd, const UCHAR *cdb, void *buf, ULONG len, UCHAR *sense)
{
    ULONG out = len & RDCU_CD_OUT;
    int r;
    len &= ~RDCU_CD_OUT;
    r = RdcuCdCmd(cd, cdb, len ? buf : NULL, len | out, 20000);
    if (r == 1 && sense) {
        RdcuCdFill(sense, 0, 18);
        sense[0] = 0x70;
        sense[2] = cd->key;
        sense[7] = 10;
        sense[12] = cd->asc;
        sense[13] = cd->ascq;
    }
    if (cdb[0] == 0x1B && r == 0 && (cdb[4] & 3) == 2) {
        cd->media = 0;          /* ejected */
        cd->gen++;
        cd->paused = 0;
        cd->pstart = cd->pend = 0;
    }
    return r;
}

/* Red Book (frame | second << 8 | minute << 16) <-> HSG (LBA) */
ULONG RdcuCdMsfToLba(ULONG a)
{
    return ((a >> 16) & 0xFF) * 4500UL + ((a >> 8) & 0xFF) * 75UL + (a & 0xFF) - 150;
}

ULONG RdcuCdLbaToMsf(ULONG l)
{
    l += 150;
    return ((l / 4500) << 16) | (((l / 75) % 60) << 8) | (l % 75);
}

int RdcuCdStartStop(struct RdcuCd *cd, UCHAR how)
{
    UCHAR c[12];
    RdcuCdFill(c, 0, sizeof(c));
    c[0] = 0x1B;
    c[1] = 1;                   /* immediate */
    c[4] = how;                 /* 2 = eject, 3 = load */
    return RdcuCdCmd(cd, c, NULL, 0, 10000);
}

int RdcuCdLockDoor(struct RdcuCd *cd, int lock)
{
    UCHAR c[12];
    RdcuCdFill(c, 0, sizeof(c));
    c[0] = 0x1E;
    c[4] = (UCHAR)(lock ? 1 : 0);
    if (RdcuCdCmd(cd, c, NULL, 0, 5000)) return -1;
    cd->locked = (UCHAR)lock;
    return 0;
}

/* READ TOC (MSF) into cd->small; returns the number of bytes received and within the
   answer's own length (at most 252), or -1 */
int RdcuCdReadTocMsf(struct RdcuCd *cd, UCHAR track)
{
    UCHAR c[12];
    int n;
    RdcuCdFill(c, 0, sizeof(c));
    c[0] = 0x43;
    c[1] = 0x02;                /* MSF */
    c[6] = track;
    c[8] = 252;
    RdcuCdFill(cd->small, 0, 252);
    if (RdcuCdCmd(cd, c, cd->small, 252, 5000)) return -1;
    if (cd->got < 4) return -1;
    n = ((cd->small[0] << 8) | cd->small[1]) + 2;
    if (n < 4) return -1;
    if (n > (int)cd->got) n = (int)cd->got;
    return n < 252 ? n : 252;
}


/* READ SUB-CHANNEL (MSF) into cd->small: format 1 current position, 2 media catalog number;
   returns the audio status (11h playing, 12h paused, 13h completed, ...) when the header
   and the format's data came, or -1 */
int RdcuCdSubQ(struct RdcuCd *cd, UCHAR format)
{
    UCHAR c[12];
    ULONG n;
    RdcuCdFill(c, 0, sizeof(c));
    c[0] = 0x42;
    c[1] = 0x02;                /* MSF */
    c[2] = 0x40;                /* Q sub-channel data */
    c[3] = format;
    c[8] = 24;
    RdcuCdFill(cd->small, 0, 24);
    if (RdcuCdCmd(cd, c, cd->small, 24, 5000)) return -1;
    /* the header and the format's data, received and within the answer's own length */
    n = format == 1 ? 16 : format == 2 || format == 3 ? 24 : 4;
    if (cd->got < n || (((ULONG)cd->small[2] << 8) | cd->small[3]) + 4 < n) return -1;
    return cd->small[1];
}

/* an audio play is going on (busy bit of the requests) */
int RdcuCdAudioBusy(struct RdcuCd *cd)
{
    return cd->media && !cd->paused && cd->pend && RdcuCdSubQ(cd, 1) == 0x11;
}

/* PLAY AUDIO MSF from start for n sectors (HSG); the play state set when the drive
   accepts it */
int RdcuCdPlay(struct RdcuCd *cd, ULONG start, ULONG n)
{
    UCHAR c[12];
    ULONG a = RdcuCdLbaToMsf(start), b = RdcuCdLbaToMsf(start + n);
    /* no play of no sectors, and no end past 255:59:74, the most the minute's byte carries */
    if (n == 0 || start + n < start || start + n > 256UL * 4500 - 151) return -1;
    RdcuCdFill(c, 0, sizeof(c));
    c[0] = 0x47;
    c[3] = (UCHAR)(a >> 16);
    c[4] = (UCHAR)(a >> 8);
    c[5] = (UCHAR)a;
    c[6] = (UCHAR)(b >> 16);
    c[7] = (UCHAR)(b >> 8);
    c[8] = (UCHAR)b;
    {
        int r = RdcuCdCmd(cd, c, NULL, 0, 10000);
        if (r == 0) {
            cd->pstart = start;
            cd->pend = start + n;
            cd->paused = 0;
        }
        return r;
    }
}

/* PAUSE / RESUME; paused follows what the drive accepted */
int RdcuCdPauseResume(struct RdcuCd *cd, int resume)
{
    UCHAR c[12];
    RdcuCdFill(c, 0, sizeof(c));
    c[0] = 0x4B;
    c[8] = (UCHAR)(resume ? 1 : 0);
    {
        int r = RdcuCdCmd(cd, c, NULL, 0, 5000);
        if (r == 0) cd->paused = (UCHAR)(resume ? 0 : 1);
        return r;
    }
}

/* a 4-byte address of a TOC or the sub-channel in MSF (0, minute, second, frame) */
ULONG RdcuCdMsf(const UCHAR *p)
{
    return ((ULONG)p[1] << 16) | ((ULONG)p[2] << 8) | p[3];
}

/* STOP PLAY/SCAN; the play state cleared whatever the answer, as WINUSB's stop request did */
int RdcuCdStopPlay(struct RdcuCd *cd)
{
    UCHAR c[12];
    int r;
    RdcuCdFill(c, 0, sizeof(c));
    c[0] = 0x4E;                /* STOP PLAY / SCAN */
    r = RdcuCdCmd(cd, c, NULL, 0, 5000);
    cd->paused = 0;
    cd->pstart = cd->pend = 0;
    return r;
}
