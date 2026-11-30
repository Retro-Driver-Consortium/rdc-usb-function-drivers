/*
 * rdcucdmc.c - the MMC commands of the CD and DVD command set that WINUSB's
 * cdrom.c did not have, written in this repository (design record 0007,
 * sections 5 and 10): the drive's set-up, READ(12), READ TOC/PMA/ATIP in
 * each of its formats with the parsers of their answers, GET CONFIGURATION
 * with the current profile and the feature descriptors, the capabilities
 * page of MODE SENSE, the sense data's decoding, and of the audio commands
 * READ SUB-CHANNEL in any form with the parsers of its current position,
 * media catalogue number and ISRC, PLAY AUDIO (10) and PLAY AUDIO (12),
 * which keep the play state as the arrived commands do. Each command goes
 * through RdcuCdCmd (rdcucdco.c), so its check condition fetches the sense
 * data and a unit attention marks the medium changed, as every command of
 * the set.
 *
 * Operating-system independent: no header of a system and no C library;
 * the drive's state and its 256-byte buffer are the host's (rdcucdif.h).
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcucdif.h"

void RdcuCdFill(void *p, int v, ULONG n)
{
    UCHAR *b = (UCHAR *)p;
    while (n--) *b++ = (UCHAR)v;
}

void RdcuCdCopy(void *d, const void *s, ULONG n)
{
    UCHAR *o = (UCHAR *)d;
    const UCHAR *i = (const UCHAR *)s;
    while (n--) *o++ = *i++;
}

static ULONG be16(const UCHAR *p)
{
    return ((ULONG)p[0] << 8) | p[1];
}

static ULONG msf3(const UCHAR *p)
{
    return ((ULONG)p[0] << 16) | ((ULONG)p[1] << 8) | p[2];
}

/* The bytes of an answer that can be parsed: no more than its own length says
   (adv, the whole answer), than the packet function moved (got) and than were
   asked for (len); -1 when the header (hdr bytes) did not all arrive, or the
   answer says it is shorter than its header. A GOOD status alone says nothing of
   how many bytes came (record 0007, section 4, change C3). */
static int answer_len(ULONG adv, ULONG got, ULONG len, ULONG hdr)
{
    ULONG n = adv;
    if (got < hdr || adv < hdr) return -1;
    if (n > got) n = got;
    if (n > len) n = len;
    return (int)n;
}

/* The state WINUSB's cd_register set (cdrom.c 203-222) without the DOS unit
   slot and the block device, which are the body's: the drive's medium is
   read at once, and a drive that arrives after the system started (USB)
   reports a medium change, so that a DOS client that asked before asks
   again. small: 256 bytes the packet function can reach. */
void RdcuCdInit(RDCU_CD *cd, RDCU_CD_PACKET packet, RDCU_CD_CLOCK clock, void *priv, UCHAR *small, int hotplug)
{
    RdcuCdFill(cd, 0, sizeof(*cd));
    cd->packet = packet;
    cd->clock = clock;
    cd->priv = priv;
    cd->small = small;
    RdcuCdReady(cd, 1);
    cd->changed = (UCHAR)(hotplug ? 1 : 0);
}

/* The medium changed since the last call: the drive asked now, as WINUSB's
   IOCTL input 9 does (cdrom.c 455-459), and the mark taken. */
int RdcuCdMediaChanged(RDCU_CD *cd)
{
    int c;
    RdcuCdReady(cd, 1);
    c = cd->changed;
    cd->changed = 0;
    return c;
}

/* ---------------------------------------------------------------- sense */

/* The sense key, ASC and ASCQ of sense data in either format (SPC-4,
   "Sense data": the response codes 70h and 71h, fixed format, key in byte
   2, ASC and ASCQ in bytes 12 and 13; 72h and 73h, descriptor format, key,
   ASC and ASCQ in bytes 1 to 3). An ASC beyond the data given reads as 0.
   0, or -1 when it is not sense data. */
int RdcuCdSenseParse(const UCHAR *s, ULONG n, UCHAR *key, UCHAR *asc, UCHAR *ascq)
{
    UCHAR code;
    if (!s || n < 3) return -1;
    code = (UCHAR)(s[0] & 0x7F);
    *asc = *ascq = 0;
    if (code == 0x70 || code == 0x71) {
        *key = (UCHAR)(s[2] & 0x0F);
        if (n >= 13) *asc = s[12];
        if (n >= 14) *ascq = s[13];
        return 0;
    }
    if (code == 0x72 || code == 0x73) {
        *key = (UCHAR)(s[1] & 0x0F);
        *asc = s[2];
        if (n >= 4) *ascq = s[3];
        return 0;
    }
    return -1;
}

/* What a check condition means (the keys: SPC-4, "Sense key descriptions";
   the ASC and ASCQ values: its table of them, and MMC-6's error reporting
   annex for the ones a multimedia drive gives). Incompatible medium (30h) is
   reported with NOT READY by some drives and with ILLEGAL REQUEST or MEDIUM
   ERROR by others, so it is decided by the ASC before the key. */
int RdcuCdSenseClass(UCHAR key, UCHAR asc, UCHAR ascq)
{
    if (asc == 0x30 && key != 0x00 && key != 0x01 && key != 0x06) return RDCU_CD_SENSE_INCOMPATIBLE;
    switch (key) {
    case 0x00:
    case 0x01:
        return RDCU_CD_SENSE_NONE;
    case 0x02:
        if (asc == 0x3A) return ascq == 0x02 ? RDCU_CD_SENSE_TRAY_OPEN : RDCU_CD_SENSE_NO_MEDIUM;
        if (asc == 0x04 && ascq == 0x01) return RDCU_CD_SENSE_BECOMING_READY;
        return RDCU_CD_SENSE_NOT_READY;
    case 0x03:
        return RDCU_CD_SENSE_MEDIUM_ERROR;
    case 0x04:
        return RDCU_CD_SENSE_HARDWARE;
    case 0x05:
        if (asc == 0x21) return RDCU_CD_SENSE_RANGE;
        if (asc == 0x6F) return RDCU_CD_SENSE_PROTECTED;
        return RDCU_CD_SENSE_ILLEGAL;
    case 0x06:
        if (asc == 0x28) return RDCU_CD_SENSE_MEDIUM_CHANGED;
        if (asc == 0x29) return RDCU_CD_SENSE_RESET;
        return RDCU_CD_SENSE_ATTENTION;
    case 0x08:
        return RDCU_CD_SENSE_BLANK;
    case 0x0B:
        return RDCU_CD_SENSE_RETRY;
    }
    return RDCU_CD_SENSE_OTHER;
}

/* The meaning of the drive's last check condition */
int RdcuCdLastSense(RDCU_CD *cd)
{
    return RdcuCdSenseClass(cd->key, cd->asc, cd->ascq);
}

/* ---------------------------------------------------------------- READ(12) */

/* n cooked sectors from lba (MMC-6, READ (12), A8h: the LBA in bytes 2 to
   5, the transfer length in blocks in bytes 6 to 9). As RdcuCdCmd: 0 ok, 1
   check condition, -1 error; -1 with nothing sent for a count of 0 or one whose
   length would reach bit 31 (RDCU_CD_OUT), and -1 for GOOD with fewer bytes than
   the sectors (record 0007, section 4, changes C3 and C4). */
int RdcuCdRead12(RDCU_CD *cd, ULONG lba, ULONG n, UCHAR *buf)
{
    UCHAR c[12];
    int r;
    if (n == 0 || n > 0x7FFFFFFFUL / RDCU_CD_SECTOR) return -1;
    RdcuCdFill(c, 0, sizeof(c));
    c[0] = 0xA8;
    RdcuCdPutBe32(c + 2, lba);
    RdcuCdPutBe32(c + 6, n);
    r = RdcuCdCmd(cd, c, buf, n * RDCU_CD_SECTOR, 20000);
    if (r == 0 && cd->got != n * RDCU_CD_SECTOR) r = -1;
    return r;
}

/* ---------------------------------------------------------------- READ TOC/PMA/ATIP */

/* READ TOC/PMA/ATIP (MMC-6, 43h): the MSF bit in byte 1 (bit 1), the Format
   in byte 2 (bits 3 to 0), the track or session number in byte 6, the
   allocation length in bytes 7 and 8. The answer begins with its data
   length (bytes 0 and 1, the bytes after them). Returns the bytes of the
   answer in buf that arrived and lie within its length (no more than len),
   or -1: a failed command, or an answer shorter than its 4-byte header. */
int RdcuCdReadToc(RDCU_CD *cd, UCHAR format, int msf, UCHAR number, UCHAR *buf, ULONG len)
{
    UCHAR c[12];
    if (len < 4 || len > 0xFFFF) return -1;
    RdcuCdFill(c, 0, sizeof(c));
    RdcuCdFill(buf, 0, len);
    c[0] = 0x43;
    c[1] = (UCHAR)(msf ? 0x02 : 0x00);
    c[2] = (UCHAR)(format & 0x0F);
    c[6] = number;
    c[7] = (UCHAR)(len >> 8);
    c[8] = (UCHAR)len;
    if (RdcuCdCmd(cd, c, buf, len, 5000)) return -1;
    return answer_len(be16(buf) + 2, cd->got, len, 4);
}

/* A track of a format 0 answer (n bytes): the TOC track descriptors of 8
   bytes after the header, byte 1 ADR (high nibble) and CONTROL (low), byte
   2 the track number, bytes 4 to 7 the start. 0, or -1 when the track is
   not there. */
int RdcuCdTocTrack(const UCHAR *toc, int n, UCHAR track, RDCU_CD_TRACK *t)
{
    int i;
    for (i = 4; i + 8 <= n; i += 8) {
        if (toc[i + 2] != track) continue;
        t->Track = track;
        t->Adr = (UCHAR)(toc[i + 1] >> 4);
        t->Control = (UCHAR)(toc[i + 1] & 0x0F);
        t->Address = RdcuCdBe32(toc + i + 4);
        return 0;
    }
    return -1;
}

/* The session information of a format 1 answer: bytes 2 and 3 the first
   and last complete session, then one descriptor of 8 bytes for the first
   track of the last complete session. 0, or -1 when the answer is short. */
int RdcuCdTocSession(const UCHAR *toc, int n, RDCU_CD_SESSION *s)
{
    if (n < 12) return -1;
    s->First = toc[2];
    s->Last = toc[3];
    s->Adr = (UCHAR)(toc[5] >> 4);
    s->Control = (UCHAR)(toc[5] & 0x0F);
    s->Track = toc[6];
    s->Address = RdcuCdBe32(toc + 8);
    return 0;
}

/* The descriptors of a format 2 (full TOC) or format 3 (PMA) answer: 11
   bytes each after the header (session, ADR and CONTROL, TNO, POINT, MIN,
   SEC, FRAME, ZERO, PMIN, PSEC, PFRAME). */
int RdcuCdFullTocCount(const UCHAR *toc, int n)
{
    return !toc || n < 4 ? 0 : (n - 4) / 11;
}

/* The offset in toc of the full TOC descriptor of session (0: any) with
   POINT point (a track number, or A0h first track, A1h last track, A2h the
   lead-out's start in PMIN, PSEC, PFRAME, B0h and C0h for multi-session
   discs), or -1. */
int RdcuCdFullTocFind(const UCHAR *toc, int n, UCHAR session, UCHAR point)
{
    int i;
    for (i = 4; i + 11 <= n; i += 11)
        if (toc[i + 3] == point && (!session || toc[i] == session)) return i;
    return -1;
}

/* The ATIP of a format 4 answer: the ATIP descriptor after the header,
   its byte 2 (answer byte 6) with the Disc Type in bit 6 and the Disc
   Sub-Type in bits 5 to 3, the start time of lead-in in answer bytes 8 to
   10 and the last possible start time of lead-out in 12 to 14, each as
   minute, second, frame. 0, or -1 when the answer is short (a pressed
   disc has no ATIP, and its drive answers with a header alone). */
int RdcuCdTocAtip(const UCHAR *toc, int n, RDCU_CD_ATIP *a)
{
    if (n < 15) return -1;
    a->Rewritable = (UCHAR)((toc[6] >> 6) & 1);
    a->SubType = (UCHAR)((toc[6] >> 3) & 7);
    a->LeadIn = msf3(toc + 8);
    a->LeadOut = msf3(toc + 12);
    return 0;
}

/* ---------------------------------------------------------------- GET CONFIGURATION */

/* GET CONFIGURATION (MMC-6, 46h): RT in byte 1 (bits 1 and 0), the
   starting feature number in bytes 2 and 3, the allocation length in bytes
   7 and 8. The answer's feature header: the data length in bytes 0 to 3
   (the bytes after them), the current profile in bytes 6 and 7. Returns
   the bytes of the answer in buf (no more than len), or -1: a failed
   command (a drive older than MMC-2 does not know it), or an answer
   shorter than the 8-byte header. */
int RdcuCdGetConfiguration(RDCU_CD *cd, UCHAR rt, ULONG start, UCHAR *buf, ULONG len)
{
    UCHAR c[12];
    ULONG n;
    if (len < 8 || len > 0xFFFF) return -1;
    RdcuCdFill(c, 0, sizeof(c));
    RdcuCdFill(buf, 0, len);
    c[0] = 0x46;
    c[1] = (UCHAR)(rt & 3);
    c[2] = (UCHAR)(start >> 8);
    c[3] = (UCHAR)start;
    c[7] = (UCHAR)(len >> 8);
    c[8] = (UCHAR)len;
    if (RdcuCdCmd(cd, c, buf, len, 5000)) return -1;
    n = RdcuCdBe32(buf);
    return answer_len(n > 0xFFFFUL ? 0x10003UL : n + 4, cd->got, len, 8);
}

/* The current profile of an answer (0 when the drive has no medium it can
   use), or -1 when the answer is short. */
int RdcuCdCurrentProfile(const UCHAR *cfg, int n)
{
    if (n < 8) return -1;
    return (int)be16(cfg + 6);
}

/* The offset of the feature descriptor with code in an answer, or -1. Each
   descriptor: the feature code in bytes 0 and 1, byte 2 with the Current
   bit in bit 0, the additional length in byte 3; 4 + that length bytes in
   all. *current (when not NULL) gets the Current bit. A descriptor that
   runs past the answer ends the walk. */
int RdcuCdFindFeature(const UCHAR *cfg, int n, ULONG code, int *current)
{
    int i = 8;
    while (i + 4 <= n) {
        int len = 4 + cfg[i + 3];
        if (i + len > n) break;
        if (be16(cfg + i) == code) {
            if (current) *current = cfg[i + 2] & 1;
            return i;
        }
        i += len;
    }
    return -1;
}

/* The kind of medium of a profile number (MMC-6, the profile list) */
int RdcuCdProfileMedium(int profile)
{
    if (profile == 0) return RDCU_CD_MEDIUM_NONE;
    if (profile >= 0x08 && profile <= 0x0A) return RDCU_CD_MEDIUM_CD;
    if (profile >= 0x10 && profile <= 0x2B) return RDCU_CD_MEDIUM_DVD;
    if (profile >= 0x40 && profile <= 0x43) return RDCU_CD_MEDIUM_BD;
    if (profile >= 0x50 && profile <= 0x5A) return RDCU_CD_MEDIUM_HDDVD;
    return RDCU_CD_MEDIUM_OTHER;
}

/* ---------------------------------------------------------------- MODE SENSE, page 2Ah */

/* MODE SENSE (10) of the CD/DVD capabilities and mechanical status page
   (MMC-6, MODE SENSE (10), 5Ah, and the page's description): DBD set in
   byte 1, the page code 2Ah with the current values in byte 2, the
   allocation length in bytes 7 and 8; the answer into buf (len bytes, 8 of
   header and at least 16 of the page) and parsed into caps. 0, or -1: a
   failed command or an answer that is not the page. */
int RdcuCdModeSenseCaps(RDCU_CD *cd, UCHAR *buf, ULONG len, RDCU_CD_CAPS *caps)
{
    UCHAR c[12];
    int k;
    if (len < 24 || len > 0xFFFF) return -1;
    RdcuCdFill(c, 0, sizeof(c));
    RdcuCdFill(buf, 0, len);
    c[0] = 0x5A;
    c[1] = 0x08;
    c[2] = 0x2A;
    c[7] = (UCHAR)(len >> 8);
    c[8] = (UCHAR)len;
    RdcuCdFill(caps, 0, sizeof(*caps));
    if (RdcuCdCmd(cd, c, buf, len, 5000)) return -1;
    k = answer_len(be16(buf) + 2, cd->got, len, 8);
    if (k < 0) return -1;
    return RdcuCdParseCaps(buf, k, caps);
}

/* The page in a MODE SENSE (10) answer of n bytes: the mode parameter
   header of 8 bytes (the block descriptor length in bytes 6 and 7, skipped
   though DBD asked for none), then the page: byte 0 its code, byte 1 its
   length; byte 2 the read bits (CD-R 0, CD-RW 1, DVD-ROM 3, DVD-R 4,
   DVD-RAM 5), byte 4 bit 0 audio play, byte 5 bit 0 CD-DA commands, byte 6
   lock (0), lock state (1), eject (3) and the loading mechanism type (bits
   7 to 5), bytes 8 and 9 the maximum read speed, bytes 12 and 13 the buffer
   size. 0, or -1 when the page is not there or shorter than its bytes 0 to
   7. */
int RdcuCdParseCaps(const UCHAR *ms, int n, RDCU_CD_CAPS *caps)
{
    int p, plen;
    RdcuCdFill(caps, 0, sizeof(*caps));
    if (n < 8) return -1;
    p = 8 + (int)be16(ms + 6);
    if (p + 8 > n || (ms[p] & 0x3F) != 0x2A) return -1;
    plen = 2 + ms[p + 1];
    if (plen < 8) return -1;
    if (p + plen < n) n = p + plen;
    caps->ReadCdR = (UCHAR)(ms[p + 2] & 1);
    caps->ReadCdRw = (UCHAR)((ms[p + 2] >> 1) & 1);
    caps->ReadDvdRom = (UCHAR)((ms[p + 2] >> 3) & 1);
    caps->ReadDvdR = (UCHAR)((ms[p + 2] >> 4) & 1);
    caps->ReadDvdRam = (UCHAR)((ms[p + 2] >> 5) & 1);
    caps->AudioPlay = (UCHAR)(ms[p + 4] & 1);
    caps->CddaCommands = (UCHAR)(ms[p + 5] & 1);
    caps->Lock = (UCHAR)(ms[p + 6] & 1);
    caps->Locked = (UCHAR)((ms[p + 6] >> 1) & 1);
    caps->Eject = (UCHAR)((ms[p + 6] >> 3) & 1);
    caps->Loading = (UCHAR)(ms[p + 6] >> 5);
    if (p + 10 <= n) caps->MaxReadKBs = be16(ms + p + 8);
    if (p + 14 <= n) caps->BufferKB = be16(ms + p + 12);
    return 0;
}

/* ---------------------------------------------------------------- READ SUB-CHANNEL */

/* READ SUB-CHANNEL (MMC-4, READ SUB-CHANNEL, 42h) in any form: the MSF bit
   in byte 1 (bit 1), SubQ in byte 2 (bit 6, set: the sub-channel data and
   not the header alone), the sub-channel parameter list code in byte 3
   (RDCU_CD_SUBQ_*), the track number in byte 6 (read for the ISRC), the
   allocation length in bytes 7 and 8. The answer: the sub-channel data
   header (byte 1 the audio status, bytes 2 and 3 the sub-channel data
   length, the bytes after the header), then the data of the format.
   Returns the bytes of the answer in buf that arrived and lie within its
   length (no more than len), or -1: a failed command, or a header that did
   not all arrive or says it is shorter than itself (record 0007, section
   10, C3). RdcuCdSubQ (rdcucdco.c) is WINUSB's form of it, into the
   drive's buffer. */
int RdcuCdReadSubChannel(RDCU_CD *cd, UCHAR format, int msf, UCHAR track, UCHAR *buf, ULONG len)
{
    UCHAR c[12];
    if (len < 4 || len > 0xFFFF) return -1;
    RdcuCdFill(c, 0, sizeof(c));
    RdcuCdFill(buf, 0, len);
    c[0] = 0x42;
    c[1] = (UCHAR)(msf ? 0x02 : 0x00);
    c[2] = 0x40;
    c[3] = format;
    c[6] = track;
    c[7] = (UCHAR)(len >> 8);
    c[8] = (UCHAR)len;
    if (RdcuCdCmd(cd, c, buf, len, 5000)) return -1;
    return answer_len(be16(buf + 2) + 4, cd->got, len, 4);
}

/* The CD current position (MMC-4, READ SUB-CHANNEL, the CD current
   position data format, 01h) of an answer of n bytes: byte 4 the format
   code, byte 5 ADR (high nibble) and CONTROL (low), byte 6 the track
   number, byte 7 the index number, bytes 8 to 11 the absolute CD address,
   bytes 12 to 15 the track relative CD address, each an LBA or, with MSF,
   0, minute, second, frame. An LBA is a signed 32-bit number, kept as its
   bits in the ULONG: the absolute address is negative in the lead-in before
   LBA 0, the relative one in a track's pregap (index 0), counting up to 0
   at the track's start; a host reads it as a long. 0, or -1 when the answer
   is short or of another format. */
int RdcuCdSubQPosition(const UCHAR *q, int n, RDCU_CD_POSITION *p)
{
    if (!q || n < 16 || q[4] != RDCU_CD_SUBQ_POSITION) return -1;
    p->AudioStatus = q[1];
    p->Adr = (UCHAR)(q[5] >> 4);
    p->Control = (UCHAR)(q[5] & 0x0F);
    p->Track = q[6];
    p->Index = q[7];
    p->Absolute = RdcuCdBe32(q + 8);
    p->Relative = RdcuCdBe32(q + 12);
    return 0;
}

/* The media catalogue number (MMC-4, READ SUB-CHANNEL, the media catalogue
   number data format, 02h) of an answer of n bytes: byte 8
   bit 7 MCVal, bytes 9 to 21 the 13 digits as characters. mcn: 14 bytes,
   the digits and a NUL; empty when there is none. 0 a number, 1 the disc
   has none (MCVal clear), -1 the answer short of its 24 bytes or of another
   format. */
int RdcuCdSubQCatalog(const UCHAR *q, int n, char *mcn)
{
    int i;
    if (!q || n < 24 || q[4] != RDCU_CD_SUBQ_CATALOG) return -1;
    mcn[0] = 0;
    if (!(q[8] & 0x80)) return 1;
    for (i = 0; i < 13; i++) mcn[i] = (char)q[9 + i];
    mcn[13] = 0;
    return 0;
}

/* The track ISRC (MMC-4, READ SUB-CHANNEL, the track international standard
   recording code data format, 03h) of an answer of n bytes: byte 6 the track,
   byte 8 bit 7 TCVal, bytes 9 to 20 the 12 characters (country, owner,
   year, serial number). isrc: 13 bytes, the characters and a NUL; empty
   when there is none. 0 a code, 1 the track has none (TCVal clear), -1 the
   answer short of its 24 bytes or of another format. */
int RdcuCdSubQIsrc(const UCHAR *q, int n, char *isrc)
{
    int i;
    if (!q || n < 24 || q[4] != RDCU_CD_SUBQ_ISRC) return -1;
    isrc[0] = 0;
    if (!(q[8] & 0x80)) return 1;
    for (i = 0; i < 12; i++) isrc[i] = (char)q[9 + i];
    isrc[12] = 0;
    return 0;
}

/* ---------------------------------------------------------------- PLAY AUDIO (10), (12) */

/* PLAY AUDIO (10) (MMC-4, PLAY AUDIO (10), 45h: the starting LBA in bytes
   2 to 5, the play length in blocks in bytes 7 and 8) or PLAY AUDIO (12)
   (MMC-4, PLAY AUDIO (12), A5h: the play length in bytes 6 to 9). A
   starting LBA of FFFFFFFFh (RDCU_CD_PLAY_CURRENT) asks the drive to play
   from its current optical position; it is sent as it is, and since the
   core does not know that position the play state records the start and
   the end as RDCU_CD_PLAY_CURRENT, unknown, the host reading the position
   with READ SUB-CHANNEL. As RdcuCdPlay (rdcucdco.c): -1 with nothing sent
   for a count of 0 (question 47), one past the command's field, or an LBA
   and count that wrap (C4); the play state set when the drive accepted the
   play (C5; question 46). */
static int play_lba(RDCU_CD *cd, UCHAR op, ULONG lba, ULONG n)
{
    UCHAR c[12];
    int r;
    if (n == 0 || (op == 0x45 && n > 0xFFFFUL)) return -1;
    if (lba != RDCU_CD_PLAY_CURRENT && lba + n < lba) return -1;
    RdcuCdFill(c, 0, sizeof(c));
    c[0] = op;
    RdcuCdPutBe32(c + 2, lba);
    if (op == 0x45) {
        c[7] = (UCHAR)(n >> 8);
        c[8] = (UCHAR)n;
    } else {
        RdcuCdPutBe32(c + 6, n);
    }
    r = RdcuCdCmd(cd, c, NULL, 0, 10000);
    if (r == 0) {
        cd->pstart = lba;
        cd->pend = lba == RDCU_CD_PLAY_CURRENT ? RDCU_CD_PLAY_CURRENT : lba + n;
        cd->paused = 0;
    }
    return r;
}

int RdcuCdPlayAudio10(RDCU_CD *cd, ULONG lba, ULONG n)
{
    return play_lba(cd, 0x45, lba, n);
}

int RdcuCdPlayAudio12(RDCU_CD *cd, ULONG lba, ULONG n)
{
    return play_lba(cd, 0xA5, lba, n);
}
