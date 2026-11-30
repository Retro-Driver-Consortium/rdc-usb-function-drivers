/*
 * rdcucdtf.c - a fake MMC drive for the host test of the CD and DVD
 * command set (tests/host/rdcucdtm.c; design record 0007, section 6).
 *
 * A model, written from the commands' descriptions in MMC-6 and SPC-4 (the
 * audio commands from MMC-4), of
 * what a drive answers: TEST UNIT READY, REQUEST SENSE, READ CAPACITY,
 * READ(10), READ(12), READ CD, READ TOC/PMA/ATIP in formats 0 to 5, GET
 * CONFIGURATION, MODE SENSE(10) of page 2Ah, START STOP UNIT and PREVENT
 * ALLOW MEDIUM REMOVAL, and the audio commands (READ SUB-CHANNEL in formats
 * 1 to 3, PLAY AUDIO (10), (12) and MSF, PAUSE/RESUME, STOP PLAY/SCAN, with
 * the audio status of each), with a unit attention after a new medium, NOT
 * READY with no medium or the tray open, and the faults a test asks for. It
 * is test code, built with each compiler's C library.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdlib.h>
#include <string.h>
#include "rdcucdtf.h"

static int Saved;               /* the medium taken out by an eject */

static void put16(UCHAR *p, ULONG v)
{
    p[0] = (UCHAR)(v >> 8);
    p[1] = (UCHAR)v;
}

static void put32(UCHAR *p, ULONG v)
{
    p[0] = (UCHAR)(v >> 24);
    p[1] = (UCHAR)(v >> 16);
    p[2] = (UCHAR)(v >> 8);
    p[3] = (UCHAR)v;
}

static ULONG get32(const UCHAR *p)
{
    return ((ULONG)p[0] << 24) | ((ULONG)p[1] << 16) | ((ULONG)p[2] << 8) | p[3];
}

static void msf(UCHAR *p, ULONG lba)
{
    lba += 150;
    p[0] = (UCHAR)(lba / 4500);
    p[1] = (UCHAR)((lba / 75) % 60);
    p[2] = (UCHAR)(lba % 75);
}

/* a time in a track, from its start: no lead-in to add */
static void msf_rel(UCHAR *p, ULONG n)
{
    p[0] = (UCHAR)(n / 4500);
    p[1] = (UCHAR)((n / 75) % 60);
    p[2] = (UCHAR)(n % 75);
}

UCHAR FakeByte(ULONG lba, ULONG off)
{
    return (UCHAR)(lba * 7 + off * 13 + (off >> 8));
}

static void setup(FAKE_DRIVE *f, int medium)
{
    f->Medium = medium;
    f->TrayOpen = 0;
    f->Audio = 0x15;
    f->Pos = 0;
    f->PlayEnd = 0;
    switch (medium) {
    case FAKE_CDROM: f->Blocks = 30000; f->Tracks = 4; break;
    case FAKE_AUDIO: f->Blocks = 40000; f->Tracks = 4; break;
    case FAKE_CDRW:  f->Blocks = 20000; f->Tracks = 2; break;
    case FAKE_DVD:   f->Blocks = 2000000; f->Tracks = 1; break;
    default:         f->Blocks = 0; f->Tracks = 0; break;
    }
}

void FakeReset(FAKE_DRIVE *f, int medium)
{
    memset(f, 0, sizeof(*f));
    f->Transfer = -1;
    f->LenField = -1;
    f->Sense[0] = 0x70;
    f->Sense[7] = 10;
    setup(f, medium);
    Saved = FAKE_NONE;
}

void FakeInsert(FAKE_DRIVE *f, int medium)
{
    setup(f, medium);
    f->Attention = 0x28;
}

ULONG FakeClock(void *priv)
{
    return ((FAKE_DRIVE *)priv)->Now;
}

static int check(FAKE_DRIVE *f, UCHAR key, UCHAR asc, UCHAR ascq, UCHAR *sense)
{
    memset(f->Sense, 0, sizeof(f->Sense));
    f->Sense[0] = 0x70;
    f->Sense[2] = key;
    f->Sense[7] = 10;
    f->Sense[12] = asc;
    f->Sense[13] = ascq;
    if (f->Autosense && sense) {
        memcpy(sense, f->Sense, 18);
        memset(f->Sense, 0, sizeof(f->Sense));
        f->Sense[0] = 0x70;
        f->Sense[7] = 10;
        return 2;
    }
    return 1;
}

static ULONG answer(UCHAR *buf, ULONG len, const UCHAR *a, ULONG n)
{
    if (n > len) n = len;
    if (buf && n) memcpy(buf, a, n);
    return n;
}

static ULONG track_start(FAKE_DRIVE *f, int k)
{
    return (ULONG)(k - 1) * (f->Blocks / (ULONG)f->Tracks);
}

/* the track of an LBA on the medium */
static int track_of(FAKE_DRIVE *f, ULONG lba)
{
    int k = (int)(lba / (f->Blocks / (ULONG)f->Tracks)) + 1;
    return k > f->Tracks ? f->Tracks : k;
}

/* CONTROL of the medium's tracks: an audio track (0h, two channels, no
   pre-emphasis) on the audio CD, a data track (4h) on any other */
static UCHAR control(FAKE_DRIVE *f)
{
    return (UCHAR)(f->Medium == FAKE_AUDIO ? 0x10 : 0x14);
}

static void addr(UCHAR *p, ULONG lba, int m, int rel)
{
    if (!m) {
        put32(p, lba);
    } else {
        p[0] = 0;
        if (rel) msf_rel(p + 1, lba); else msf(p + 1, lba);
    }
}

/* READ SUB-CHANNEL (MMC-4, READ SUB-CHANNEL): -1 the request's fields are
   wrong. A completed or failed play is reported once, then no current
   status (the audio status codes). Each track from the second has a pregap
   (index 0) of 150 sectors before its start, in which the track relative
   address counts up to 0 (negative as an LBA); before LBA 0 is the first
   track's pregap. */
static int subchannel(FAKE_DRIVE *f, const UCHAR *cdb, UCHAR *a, ULONG *n)
{
    int m = (cdb[1] & 2) != 0, k, idx;
    ULONG len = 0;
    a[1] = f->Audio;
    if (cdb[2] & 0x40) {
        switch (cdb[3]) {
        case 1:
            if ((long)f->Pos < 0) {
                k = 1;
                idx = 0;
            } else {
                k = track_of(f, f->Pos);
                idx = 1;
                if (k < f->Tracks && f->Pos + 150 >= track_start(f, k + 1)) {
                    k++;
                    idx = 0;
                }
            }
            a[4] = 1;
            a[5] = control(f);
            a[6] = (UCHAR)k;
            a[7] = (UCHAR)idx;
            addr(a + 8, f->Pos, m, 0);
            if (idx || !m) addr(a + 12, f->Pos - track_start(f, k), m, 1);
            else addr(a + 12, track_start(f, k) - f->Pos, m, 1);    /* the time left in the pregap */
            len = 12;
            break;
        case 2:
            a[4] = 2;
            if (f->Medium == FAKE_AUDIO) {
                a[8] = 0x80;
                memcpy(a + 9, "0123456789012", 13);
            }
            len = 20;
            break;
        case 3:
            if (cdb[6] < 1 || cdb[6] > f->Tracks) return -1;
            a[4] = 3;
            a[5] = control(f);
            a[6] = cdb[6];
            if (f->Medium == FAKE_AUDIO) {
                a[8] = 0x80;
                memcpy(a + 9, "USRC1760783", 11);
                a[20] = (UCHAR)('0' + cdb[6]);
            }
            len = 20;
            break;
        default:
            return -1;
        }
    }
    put16(a + 2, len);
    *n = 4 + len;
    if (f->Audio == 0x13 || f->Audio == 0x14) f->Audio = 0x15;
    return 0;
}

/* a play from lba to end (exclusive) asked by a PLAY AUDIO command */
static int play(FAKE_DRIVE *f, ULONG lba, ULONG end, UCHAR *sense)
{
    if (end > f->Blocks || lba > f->Blocks) return check(f, 0x05, 0x21, 0x00, sense);
    if (lba == end) return 0;   /* no play, not an error */
    if (f->Medium != FAKE_AUDIO) return check(f, 0x05, 0x64, 0x00, sense);
    f->Audio = 0x11;
    f->Pos = lba;
    f->PlayEnd = end;
    return 0;
}

/* READ TOC/PMA/ATIP; -1: the request's fields are wrong */
static int toc(FAKE_DRIVE *f, const UCHAR *cdb, UCHAR *a, ULONG *n)
{
    int m = (cdb[1] & 2) != 0, fmt = cdb[2] & 0x0F, k, start = cdb[6], i = 4;
    switch (fmt) {
    case 0:
        if (start > f->Tracks && start != 0xAA) return -1;
        for (k = start == 0xAA ? f->Tracks + 1 : (start ? start : 1); k <= f->Tracks + 1; k++) {
            ULONG at = k > f->Tracks ? f->Blocks : track_start(f, k);
            a[i + 1] = control(f);
            a[i + 2] = (UCHAR)(k > f->Tracks ? 0xAA : k);
            if (m) {
                a[i + 4] = 0;
                msf(a + i + 5, at);
            } else {
                put32(a + i + 4, at);
            }
            i += 8;
        }
        a[2] = 1;
        a[3] = (UCHAR)f->Tracks;
        break;
    case 1:
        a[2] = 1;
        a[3] = 1;
        a[5] = 0x14;
        a[6] = 1;
        if (m) msf(a + 9, 0); else put32(a + 8, 0);
        i = 12;
        break;
    case 2:
    case 3:
        if (fmt == 3 && f->Medium != FAKE_CDRW) break;
        for (k = -3; k <= f->Tracks; k++) {
            UCHAR *d = a + i;
            if (fmt == 3 && k <= 0) continue;
            d[0] = (UCHAR)(fmt == 2 ? 1 : 0);
            d[1] = 0x14;
            if (k == -3) { d[3] = 0xA0; d[8] = 1; }
            else if (k == -2) { d[3] = 0xA1; d[8] = (UCHAR)f->Tracks; }
            else if (k == -1) { d[3] = 0xA2; msf(d + 8, f->Blocks); }
            else if (k == 0) continue;
            else { d[3] = (UCHAR)k; msf(d + 8, track_start(f, k)); }
            i += 11;
        }
        if (fmt == 2) { a[2] = 1; a[3] = 1; }
        break;
    case 4:
        if (f->Medium == FAKE_DVD) return -1;
        if (f->Medium != FAKE_CDRW) break;
        a[4] = 0x84;
        a[6] = (UCHAR)(0x80 | 0x40 | (1 << 3));
        a[8] = 97; a[9] = 26; a[10] = 66;
        msf(a + 12, f->Blocks);
        i = 28;
        break;
    case 5:
        break;
    default:
        return -1;
    }
    put16(a, (ULONG)i - 2);
    *n = (ULONG)i;
    return 0;
}

static int profile(FAKE_DRIVE *f)
{
    if (f->TrayOpen) return 0;
    switch (f->Medium) {
    case FAKE_CDROM: return 0x08;
    case FAKE_AUDIO: return 0x08;
    case FAKE_CDRW: return 0x0A;
    case FAKE_DVD: return 0x10;
    }
    return 0;
}

static void feature(UCHAR *a, ULONG *i, ULONG code, int cur, const UCHAR *data, int n, int rt, ULONG start)
{
    if (code < start) return;
    if (rt == 1 && !cur) return;
    if (rt == 2 && code != start) return;
    put16(a + *i, code);
    a[*i + 2] = (UCHAR)(0x02 | (cur ? 1 : 0));
    a[*i + 3] = (UCHAR)n;
    memcpy(a + *i + 4, data, (size_t)n);
    *i += 4 + (ULONG)n;
}

static ULONG config(FAKE_DRIVE *f, const UCHAR *cdb, UCHAR *a)
{
    int p = profile(f), rt = cdb[1] & 3;
    ULONG start = ((ULONG)cdb[2] << 8) | cdb[3], i = 8;
    UCHAR plist[12], core[8], four[4];
    memset(plist, 0, sizeof(plist));
    put16(plist, 0x10); plist[2] = (UCHAR)(p == 0x10);
    put16(plist + 4, 0x0A); plist[6] = (UCHAR)(p == 0x0A);
    put16(plist + 8, 0x08); plist[10] = (UCHAR)(p == 0x08);
    memset(core, 0, sizeof(core));
    put32(core, 8);             /* physical interface standard: USB */
    memset(four, 0, sizeof(four));
    feature(a, &i, 0x0000, 1, plist, 12, rt, start);
    feature(a, &i, 0x0001, 1, core, 8, rt, start);
    feature(a, &i, 0x001E, p == 0x08 || p == 0x0A, four, 4, rt, start);
    feature(a, &i, 0x001F, p == 0x10, four, 4, rt, start);
    put32(a, i - 4);
    put16(a + 6, (ULONG)p);
    return i;
}

static ULONG caps(FAKE_DRIVE *f, UCHAR *a)
{
    ULONG p = f->BlockDesc ? 16 : 8;
    int plen = f->PageLen ? f->PageLen : 0x1C;
    if (f->BlockDesc) put16(a + 6, 8);
    a[p] = 0x2A;
    a[p + 1] = (UCHAR)plen;
    a[p + 2] = 0x0F;            /* CD-R, CD-RW, method 2, DVD-ROM */
    a[p + 4] = 0x71;            /* audio play, mode 2 forms, multi-session */
    a[p + 5] = 0x01;            /* CD-DA commands */
    a[p + 6] = (UCHAR)(0x01 | (f->Locked ? 0x02 : 0) | 0x08 | (1 << 5));
    put16(a + p + 8, 7056);
    put16(a + p + 12, 2048);
    put16(a + p + 14, 7056);
    put16(a, p + 2 + (ULONG)plen - 2);
    return p + 2 + (ULONG)plen;
}

/* the answer's own length field, as a test sets it apart from the bytes sent */
static void lenfield(FAKE_DRIVE *f, UCHAR op, UCHAR *a)
{
    if (f->LenField < 0) return;
    if (op == 0x46) put32(a, (ULONG)f->LenField);
    else if (op == 0x42) put16(a + 2, (ULONG)f->LenField);
    else put16(a, (ULONG)f->LenField);
}

static int run(FAKE_DRIVE *f, const UCHAR *cdb, void *buf, ULONG len, ULONG ms, UCHAR *sense, ULONG *moved)
{
    UCHAR op = cdb[0];
    static UCHAR a[2048];
    ULONG n = 0, lba, cnt, ss;

    f->Count[op]++;
    f->Commands++;
    if (op != 0x03) {           /* the command a test looks at, not the sense fetch after it */
        memcpy(f->LastCdb, cdb, 12);
        f->LastLen = len;
        f->LastMs = ms;
        f->LastBuf = buf;
    }
    len &= ~RDCU_CD_OUT;

    if (op == 0x03) {           /* REQUEST SENSE: it does not report the unit attention (SPC-4) */
        if (f->SenseFails > 0) { f->SenseFails--; return -1; }
        *moved = answer((UCHAR *)buf, len, f->Sense, 18);
        memset(f->Sense, 0, sizeof(f->Sense));
        f->Sense[0] = 0x70;
        f->Sense[7] = 10;
        return 0;
    }
    if (f->TransportFails > 0) { f->TransportFails--; return -1; }
    if (f->Attention) {
        UCHAR asc = f->Attention;
        f->Attention = 0;
        return check(f, 0x06, asc, 0x00, sense);
    }
    if (f->FailCount > 0 && op == f->FailOp) {
        f->FailCount--;
        return check(f, f->FailKey, f->FailAsc, f->FailAscq, sense);
    }
    switch (op) {
    case 0x00: case 0x25: case 0x28: case 0xA8: case 0xBE: case 0x43:
    case 0x42: case 0x45: case 0x47: case 0xA5: case 0x4B: case 0x4E:
        if (f->TrayOpen) return check(f, 0x02, 0x3A, 0x02, sense);
        if (f->Medium == FAKE_NONE) return check(f, 0x02, 0x3A, 0x01, sense);
        if (f->Busy > 0) { f->Busy--; return check(f, 0x02, 0x04, 0x01, sense); }
        break;
    }
    memset(a, 0, sizeof(a));
    switch (op) {
    case 0x00:
        return 0;
    case 0x25:
        put32(a, f->Blocks - 1);
        put32(a + 4, 2048);
        *moved = answer((UCHAR *)buf, len, a, 8);
        return 0;
    case 0x28: case 0xA8: case 0xBE:
        lba = get32(cdb + 2);
        if (op == 0x28) cnt = ((ULONG)cdb[7] << 8) | cdb[8];
        else if (op == 0xA8) cnt = get32(cdb + 6);
        else cnt = ((ULONG)cdb[6] << 16) | ((ULONG)cdb[7] << 8) | cdb[8];
        ss = op == 0xBE ? 2352 : 2048;
        if (lba + cnt > f->Blocks) return check(f, 0x05, 0x21, 0x00, sense);
        if (len != cnt * ss || !buf) return -1;
        for (n = 0; n < cnt; n++) {
            UCHAR *s = (UCHAR *)buf + n * ss;
            ULONG k;
            if (op == 0xBE) {
                memset(s, 0xEE, 2352);
                for (k = 0; k < 2048; k++) s[16 + k] = FakeByte(lba + n, k);
            } else {
                for (k = 0; k < 2048; k++) s[k] = FakeByte(lba + n, k);
            }
        }
        *moved = cnt * ss;
        return 0;
    case 0x43:
        if (toc(f, cdb, a, &n)) return check(f, 0x05, 0x24, 0x00, sense);
        lenfield(f, op, a);
        *moved = answer((UCHAR *)buf, len, a, n);
        return 0;
    case 0x46:
        if (f->NoGetConfig) return check(f, 0x05, 0x20, 0x00, sense);
        n = config(f, cdb, a);
        lenfield(f, op, a);
        *moved = answer((UCHAR *)buf, len, a, n);
        return 0;
    case 0x5A:
        if ((cdb[2] & 0x3F) != 0x2A) return check(f, 0x05, 0x24, 0x00, sense);
        n = caps(f, a);
        lenfield(f, op, a);
        *moved = answer((UCHAR *)buf, len, a, n);
        return 0;
    case 0x1B:
        if ((cdb[4] & 3) == 2) {
            if (f->Locked) return check(f, 0x05, 0x53, 0x02, sense);
            if (!f->TrayOpen) Saved = f->Medium;
            f->TrayOpen = 1;
            f->Medium = FAKE_NONE;
        } else if ((cdb[4] & 3) == 3) {
            if (f->TrayOpen) {
                setup(f, Saved);
                if (f->Medium != FAKE_NONE) f->Attention = 0x28;
            }
        }
        return 0;
    case 0x1E:
        f->Locked = cdb[4] & 1;
        return 0;
    case 0x42:
        if (subchannel(f, cdb, a, &n)) return check(f, 0x05, 0x24, 0x00, sense);
        lenfield(f, op, a);
        cnt = ((ULONG)cdb[7] << 8) | cdb[8];
        *moved = answer((UCHAR *)buf, len < cnt ? len : cnt, a, n);
        return 0;
    case 0x47:                  /* PLAY AUDIO MSF: an end before the start is an error */
        lba = (ULONG)cdb[3] * 4500 + (ULONG)cdb[4] * 75 + cdb[5] - 150;
        cnt = (ULONG)cdb[6] * 4500 + (ULONG)cdb[7] * 75 + cdb[8] - 150;
        if (cnt < lba) return check(f, 0x05, 0x24, 0x00, sense);
        return play(f, lba, cnt, sense);
    case 0x45:                  /* PLAY AUDIO (10), (12): FFFFFFFFh, the current position */
        lba = get32(cdb + 2);
        if (lba == 0xFFFFFFFFUL) lba = f->Pos;
        return play(f, lba, lba + (((ULONG)cdb[7] << 8) | cdb[8]), sense);
    case 0xA5:
        lba = get32(cdb + 2);
        if (lba == 0xFFFFFFFFUL) lba = f->Pos;
        return play(f, lba, lba + get32(cdb + 6), sense);
    case 0x4B:                  /* PAUSE/RESUME: out of a play, a command sequence error */
        if (cdb[8] & 1) {
            if (f->Audio != 0x11 && f->Audio != 0x12) return check(f, 0x05, 0x2C, 0x00, sense);
            f->Audio = 0x11;
        } else {
            if (f->Audio != 0x11 && f->Audio != 0x12) return check(f, 0x05, 0x2C, 0x00, sense);
            f->Audio = 0x12;
        }
        return 0;
    case 0x4E:
        f->Audio = 0x15;
        f->PlayEnd = 0;
        return 0;
    }
    return check(f, 0x05, 0x20, 0x00, sense);
}

/* The packet function: the model's answer, of which no more than Transfer bytes
   (when it is not negative) reach buf; the bytes beyond are left as they were,
   as bytes a transport did not receive */
int FakePacket(void *priv, const UCHAR *cdb, void *buf, ULONG len, ULONG ms, UCHAR *sense, ULONG *done)
{
    FAKE_DRIVE *f = (FAKE_DRIVE *)priv;
    ULONG n = len & ~RDCU_CD_OUT, moved = 0;
    UCHAR *keep = NULL;
    int r;
    int cut = f->Transfer >= 0 && (!f->TransferOp || f->TransferOp == cdb[0]);
    if (cut && buf && n && !(len & RDCU_CD_OUT)) {
        keep = (UCHAR *)malloc(n);
        if (keep) memcpy(keep, buf, n);
    }
    r = run(f, cdb, buf, len, ms, sense, &moved);
    if (cut && moved > (ULONG)f->Transfer) {
        moved = (ULONG)f->Transfer;
        if (keep) memcpy((UCHAR *)buf + moved, keep + moved, n - moved);
    }
    free(keep);
    f->LastDone = moved;
    if (done) *done = moved;
    return r;
}
