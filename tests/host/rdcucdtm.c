/*
 * rdcucdtm.c - host test of the CD and DVD command set (src/basic/cdrom; design
 * record 0007, section 6), against the fake MMC drive of rdcucdtf.c:
 *
 *   - the drive's set-up, TEST UNIT READY and READ CAPACITY, the medium's
 *     state with its throttles, a medium taken out, a drive becoming ready;
 *   - a unit attention: the medium marked changed and read again, and a
 *     read it interrupts;
 *   - READ(10) with its retries and its range, READ(12), READ CD;
 *   - READ TOC/PMA/ATIP in formats 0 to 5, LBA and MSF, and the format 0
 *     read of WINUSB kept within its buffer (change C2);
 *   - GET CONFIGURATION: the current profile, the features, an older drive;
 *   - MODE SENSE(10) of page 2Ah, with and without a block descriptor;
 *   - the sense data's decoding, a transport that takes the sense itself
 *     (change C1), a transport that fails, a REQUEST SENSE that fails;
 *   - eject, load and the lock, the Windows 9x port driver's medium and
 *     pass-through, Red Book and logical block addresses;
 *   - answers shorter than their length fields say (change C3), and read
 *     counts the command block cannot carry (change C4);
 *   - the audio commands (record 0007, section 10): READ SUB-CHANNEL with
 *     its position, catalog number and ISRC, PLAY AUDIO MSF, (10) and (12),
 *     PAUSE/RESUME, STOP PLAY/SCAN, the play state they keep (change C5),
 *     their short answers (C3) and the counts they cannot carry (C4).
 *
 * Test code, with each compiler's C library.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcucdif.h"
#include "rdcucdtf.h"

static int Fails;
static int Checks;
static FAKE_DRIVE F;
static RDCU_CD Cd;
static UCHAR Small[256];
static UCHAR Buf[8 * 2352];

static void Eq(long Got, long Want, const char *What, int Line)
{
    Checks++;
    if (Got != Want) {
        printf("FAIL line %d: %s: got %ld (0x%lX), expected %ld (0x%lX)\n",
               Line, What, Got, (unsigned long)Got, Want, (unsigned long)Want);
        Fails++;
    }
}
#define EQ(g, w, what) Eq((long)(g), (long)(w), (what), __LINE__)

static void Start(int medium, int hotplug)
{
    FakeReset(&F, medium);
    F.Now = 10000;
    RdcuCdInit(&Cd, FakePacket, FakeClock, &F, Small, hotplug);
}

static int Sectors(UCHAR *b, ULONG lba, ULONG n, ULONG ss, ULONG off)
{
    ULONG i, k;
    for (i = 0; i < n; i++)
        for (k = 0; k < 2048; k++)
            if (b[i * ss + off + k] != FakeByte(lba + i, k)) return 0;
    return 1;
}

static void TestSetUp(void)
{
    Start(FAKE_CDROM, 1);
    EQ(F.Count[0x00], 1, "set-up: one TEST UNIT READY");
    EQ(F.Count[0x25], 1, "set-up: one READ CAPACITY");
    EQ(Cd.media, 1, "set-up: medium present");
    EQ(Cd.blocks, 30000, "set-up: blocks from READ CAPACITY (last LBA + 1)");
    EQ(Cd.changed, 1, "set-up: a drive plugged in later reports a medium change");
    EQ(Cd.gen, 0, "set-up: no medium change counted");

    Start(FAKE_CDROM, 0);
    EQ(Cd.changed, 0, "set-up, present at start: no medium change");

    Start(FAKE_NONE, 0);
    EQ(Cd.media, 0, "set-up, no medium: none");
    EQ(F.Count[0x03], 1, "set-up, no medium: the sense fetched");
    EQ(Cd.key, 0x02, "set-up, no medium: NOT READY");
    EQ(Cd.asc, 0x3A, "set-up, no medium: medium not present");
    EQ(RdcuCdLastSense(&Cd), RDCU_CD_SENSE_NO_MEDIUM, "set-up, no medium: its meaning");
    EQ(F.Count[0x25], 0, "set-up, no medium: no READ CAPACITY");
}

static void TestReady(void)
{
    int c;
    Start(FAKE_CDROM, 0);
    c = F.Commands;
    EQ(RdcuCdReady(&Cd, 0), 0, "ready: medium");
    EQ(F.Commands, c, "ready within a second of the last: no command");
    F.Now += 999;
    EQ(RdcuCdReady(&Cd, 0), 0, "ready at 999 ms");
    EQ(F.Commands, c, "ready at 999 ms: no command");
    F.Now += 1;
    EQ(RdcuCdReady(&Cd, 0), 0, "ready at 1000 ms");
    EQ(F.Count[0x00], 2, "ready at 1000 ms: TEST UNIT READY sent");
    EQ(RdcuCdReady(&Cd, 1), 0, "ready forced");
    EQ(F.Count[0x00], 3, "ready forced: TEST UNIT READY sent at once");
    EQ(F.Count[0x25], 1, "ready: the capacity not read again while the medium stays");

    Start(FAKE_NONE, 0);
    c = F.Commands;
    F.Now += 499;
    EQ(RdcuCdReady(&Cd, 0), -2, "no medium: -2");
    EQ(F.Commands, c, "no medium asked again within half a second: the same answer, no command");
    F.Now += 1;
    EQ(RdcuCdReady(&Cd, 0), -2, "no medium at 500 ms: -2");
    EQ(F.Count[0x00], 2, "no medium at 500 ms: asked again");
    EQ(RdcuCdReadBlocks(&Cd, 0, 1, Buf), -2, "read with no medium: -2");
    EQ(F.Count[0x28], 0, "read with no medium: no READ sent");

    /* the medium arrives: a unit attention, then the medium read */
    FakeInsert(&F, FAKE_DVD);
    F.Now += 1000;
    EQ(RdcuCdReady(&Cd, 0), 0, "medium inserted: ready");
    EQ(F.Count[0x00], 4, "medium inserted: TEST UNIT READY again after the unit attention");
    EQ(Cd.media, 1, "medium inserted: present");
    EQ(Cd.blocks, 2000000, "medium inserted: its capacity");
    EQ(Cd.changed, 1, "medium inserted: changed");
    EQ(Cd.gen, 1, "medium inserted: counted");
    EQ(RdcuCdMediaChanged(&Cd), 1, "the change taken");
    EQ(RdcuCdMediaChanged(&Cd), 0, "and taken once");

    /* taken out: the drive says medium not present, at once */
    Start(FAKE_CDROM, 0);
    F.Medium = FAKE_NONE;
    EQ(RdcuCdReady(&Cd, 1), -2, "medium removed: -2 at the first answer");
    EQ(Cd.media, 0, "medium removed: gone");
    EQ(Cd.changed, 1, "medium removed: changed");
    EQ(Cd.gen, 1, "medium removed: counted");
    EQ(RdcuCdLastSense(&Cd), RDCU_CD_SENSE_NO_MEDIUM, "medium removed: its meaning");

    /* tray opened by hand */
    Start(FAKE_CDROM, 0);
    F.TrayOpen = 1;
    F.Medium = FAKE_NONE;
    EQ(RdcuCdReady(&Cd, 1), -2, "tray open: -2");
    EQ(RdcuCdLastSense(&Cd), RDCU_CD_SENSE_TRAY_OPEN, "tray open: its meaning");

    /* a drive answering becoming ready keeps its medium for two answers */
    Start(FAKE_CDROM, 0);
    F.Busy = 5;
    EQ(RdcuCdReady(&Cd, 1), 0, "becoming ready once: the medium kept");
    EQ(RdcuCdLastSense(&Cd), RDCU_CD_SENSE_BECOMING_READY, "becoming ready: its meaning");
    EQ(RdcuCdReady(&Cd, 1), 0, "becoming ready twice: the medium kept");
    EQ(Cd.media, 1, "becoming ready twice: present");
    EQ(RdcuCdReady(&Cd, 1), -2, "becoming ready three times: gone");
    EQ(Cd.media, 0, "becoming ready three times: not present");
    EQ(Cd.gen, 1, "becoming ready three times: counted as a change");
    F.Busy = 0;
    EQ(RdcuCdReady(&Cd, 1), 0, "ready again");
    EQ(Cd.media, 1, "ready again: present");
    EQ(Cd.fails, 0, "ready again: the failures counted from 0");

    /* the same with a transport that fails */
    Start(FAKE_CDROM, 0);
    F.TransportFails = 2;
    EQ(RdcuCdReady(&Cd, 1), 0, "transport fails once: the medium kept");
    EQ(F.Count[0x03], 0, "transport fails: no REQUEST SENSE");
    EQ(RdcuCdReady(&Cd, 1), 0, "transport fails twice: kept");
    EQ(RdcuCdReady(&Cd, 1), 0, "the transport back: ready");
    EQ(Cd.fails, 0, "the transport back: the failures counted from 0");
}

static void TestAttention(void)
{
    Start(FAKE_CDROM, 0);
    F.Attention = 0x29;         /* power on or reset */
    EQ(RdcuCdReady(&Cd, 1), 0, "reset: ready");
    EQ(F.Count[0x00], 3, "reset: TEST UNIT READY sent again after the unit attention");
    EQ(F.Count[0x25], 2, "reset: the capacity read again");
    EQ(Cd.changed, 1, "reset: the medium marked changed");
    EQ(Cd.gen, 1, "reset: counted");

    /* a unit attention that keeps coming: four tries, then the medium is taken as gone */
    Start(FAKE_CDROM, 0);
    F.FailOp = 0x00;
    F.FailCount = 4;
    F.FailKey = 0x06;
    F.FailAsc = 0x28;
    EQ(RdcuCdReady(&Cd, 1), -2, "unit attention four times: -2");
    EQ(F.Count[0x00], 5, "unit attention four times: TEST UNIT READY tried four times");

    /* a read interrupted by a new medium */
    Start(FAKE_CDROM, 0);
    FakeInsert(&F, FAKE_CDRW);
    EQ(RdcuCdReadBlocks(&Cd, 10, 2, Buf), -2, "read across a medium change: -2");
    EQ(F.Count[0x28], 1, "read across a medium change: not retried on the new medium");
    EQ(Cd.changed, 1, "read across a medium change: changed");
    EQ(RdcuCdLastSense(&Cd), RDCU_CD_SENSE_MEDIUM_CHANGED, "read across a medium change: its meaning");
    F.Now += 500;             /* past the half second in which no medium is answered again */
    EQ(RdcuCdReadBlocks(&Cd, 10, 2, Buf), 0, "read on the new medium");
    EQ(Cd.blocks, 20000, "read on the new medium: its capacity read");
}

static void TestRead(void)
{
    Start(FAKE_CDROM, 0);
    memset(Buf, 0, sizeof(Buf));
    EQ(RdcuCdReadBlocks(&Cd, 100, 3, Buf), 0, "READ(10): 3 sectors");
    EQ(Sectors(Buf, 100, 3, 2048, 0), 1, "READ(10): the data");
    EQ(F.LastCdb[0], 0x28, "READ(10): operation code");
    EQ(RdcuCdBe32(F.LastCdb + 2), 100, "READ(10): LBA in bytes 2 to 5");
    EQ(F.LastCdb[7] << 8 | F.LastCdb[8], 3, "READ(10): count in bytes 7 and 8");
    EQ(F.LastLen, 3 * 2048, "READ(10): length");

    EQ(RdcuCdReadBlocks(&Cd, 29999, 2, Buf), -1, "READ(10) past the end: -1");
    EQ(F.Count[0x28], 4, "READ(10) past the end: tried three times");
    EQ(RdcuCdLastSense(&Cd), RDCU_CD_SENSE_RANGE, "READ(10) past the end: its meaning");

    F.FailOp = 0x28;
    F.FailCount = 2;
    F.FailKey = 0x03;
    F.FailAsc = 0x11;           /* unrecovered read error */
    EQ(RdcuCdReadBlocks(&Cd, 5, 1, Buf), 0, "READ(10) failing twice: the third try reads");
    EQ(Sectors(Buf, 5, 1, 2048, 0), 1, "READ(10) failing twice: the data");

    memset(Buf, 0, sizeof(Buf));
    EQ(RdcuCdRead12(&Cd, 70000UL - 69000UL, 2, Buf), 0, "READ(12): 2 sectors");
    EQ(Sectors(Buf, 1000, 2, 2048, 0), 1, "READ(12): the data");
    EQ(F.LastCdb[0], 0xA8, "READ(12): operation code");
    EQ(RdcuCdBe32(F.LastCdb + 2), 1000, "READ(12): LBA");
    EQ(RdcuCdBe32(F.LastCdb + 6), 2, "READ(12): count in bytes 6 to 9");
    EQ(RdcuCdRead12(&Cd, 30000, 1, Buf), 1, "READ(12) past the end: check condition");
    EQ(RdcuCdLastSense(&Cd), RDCU_CD_SENSE_RANGE, "READ(12) past the end: its meaning");

    memset(Buf, 0, sizeof(Buf));
    EQ(RdcuCdReadSectors(&Cd, 200, 2, Buf, 1), 0, "READ CD: 2 raw sectors");
    EQ(Sectors(Buf, 200, 2, 2352, 16), 1, "READ CD: the user data at 16 of 2352");
    EQ(F.LastCdb[0], 0xBE, "READ CD: operation code");
    EQ(F.LastCdb[9], 0xF8, "READ CD: sync, headers, user data, EDC and ECC");
    EQ(F.LastLen, 2 * 2352, "READ CD: length");
}

static void TestToc(void)
{
    UCHAR t[1024];
    RDCU_CD_TRACK tr;
    RDCU_CD_SESSION se;
    RDCU_CD_ATIP at;
    int n, o;

    Start(FAKE_CDROM, 0);
    n = RdcuCdReadToc(&Cd, RDCU_CD_TOC_TOC, 0, 0, t, sizeof(t));
    EQ(n, 4 + 5 * 8, "TOC: header and 5 descriptors");
    EQ(F.LastCdb[0], 0x43, "TOC: operation code");
    EQ(F.LastCdb[1], 0x00, "TOC: LBA");
    EQ(F.LastCdb[2], 0x00, "TOC: format 0 in byte 2");
    EQ(F.LastCdb[7] << 8 | F.LastCdb[8], sizeof(t), "TOC: allocation length");
    EQ(t[2], 1, "TOC: first track");
    EQ(t[3], 4, "TOC: last track");
    EQ(RdcuCdTocTrack(t, n, 3, &tr), 0, "TOC: track 3");
    EQ(tr.Address, 15000, "TOC: track 3 start");
    EQ(tr.Adr, 1, "TOC: ADR");
    EQ(tr.Control, 4, "TOC: CONTROL, a data track");
    EQ(RdcuCdTocTrack(t, n, RDCU_CD_LEADOUT, &tr), 0, "TOC: lead-out");
    EQ(tr.Address, 30000, "TOC: lead-out start");
    EQ(RdcuCdTocTrack(t, n, 9, &tr), -1, "TOC: no track 9");

    n = RdcuCdReadToc(&Cd, RDCU_CD_TOC_TOC, 1, 2, t, sizeof(t));
    EQ(F.LastCdb[1], 0x02, "TOC MSF: the MSF bit");
    EQ(F.LastCdb[6], 2, "TOC MSF: starting track in byte 6");
    EQ(n, 4 + 4 * 8, "TOC MSF from track 2: 4 descriptors");
    EQ(RdcuCdTocTrack(t, n, 2, &tr), 0, "TOC MSF: track 2");
    EQ(tr.Address, RdcuCdLbaToMsf(7500), "TOC MSF: track 2 start as minute, second, frame");
    EQ(RdcuCdMsfToLba(tr.Address), 7500, "TOC MSF: and back");
    EQ(RdcuCdTocTrack(t, n, 1, &tr), -1, "TOC MSF from track 2: no track 1");

    n = RdcuCdReadToc(&Cd, RDCU_CD_TOC_TOC, 0, RDCU_CD_LEADOUT, t, sizeof(t));
    EQ(n, 12, "TOC of the lead-out alone");
    n = RdcuCdReadToc(&Cd, RDCU_CD_TOC_TOC, 0, 0, t, 20);
    EQ(n, 20, "TOC: an allocation length shorter than the TOC gives that much");
    EQ(RdcuCdTocTrack(t, n, 2, &tr), 0, "TOC truncated: track 2 within it");
    EQ(RdcuCdTocTrack(t, n, 3, &tr), -1, "TOC truncated: track 3 past it");
    EQ(RdcuCdReadToc(&Cd, RDCU_CD_TOC_TOC, 0, 7, t, sizeof(t)), -1, "TOC from a track not there: -1");
    EQ(RdcuCdLastSense(&Cd), RDCU_CD_SENSE_ILLEGAL, "TOC from a track not there: invalid field");

    n = RdcuCdReadToc(&Cd, RDCU_CD_TOC_SESSION, 0, 0, t, sizeof(t));
    EQ(F.LastCdb[2], 1, "session: format 1");
    EQ(n, 12, "session: 12 bytes");
    EQ(RdcuCdTocSession(t, n, &se), 0, "session: parsed");
    EQ(se.First, 1, "session: first");
    EQ(se.Last, 1, "session: last");
    EQ(se.Track, 1, "session: first track of the last session");
    EQ(se.Address, 0, "session: its start");
    EQ(RdcuCdTocSession(t, 8, &se), -1, "session: short");

    n = RdcuCdReadToc(&Cd, RDCU_CD_TOC_FULL, 1, 1, t, sizeof(t));
    EQ(F.LastCdb[2], 2, "full TOC: format 2");
    EQ(RdcuCdFullTocCount(t, n), 7, "full TOC: A0, A1, A2 and 4 tracks");
    o = RdcuCdFullTocFind(t, n, 1, 0xA0);
    EQ(o >= 0, 1, "full TOC: A0");
    if (o >= 0) EQ(t[o + 8], 1, "full TOC: A0 PMIN, the first track");
    o = RdcuCdFullTocFind(t, n, 0, 0xA1);
    if (o >= 0) EQ(t[o + 8], 4, "full TOC: A1 PMIN, the last track");
    o = RdcuCdFullTocFind(t, n, 1, 0xA2);
    EQ(o >= 0, 1, "full TOC: A2");
    if (o >= 0) EQ(RdcuCdMsfToLba(((ULONG)t[o + 8] << 16) | ((ULONG)t[o + 9] << 8) | t[o + 10]), 30000,
                   "full TOC: A2, the lead-out's start");
    EQ(RdcuCdFullTocFind(t, n, 2, 0xA0), -1, "full TOC: no session 2");

    n = RdcuCdReadToc(&Cd, RDCU_CD_TOC_PMA, 0, 0, t, sizeof(t));
    EQ(n, 4, "PMA of a pressed disc: the header alone");
    n = RdcuCdReadToc(&Cd, RDCU_CD_TOC_ATIP, 0, 0, t, sizeof(t));
    EQ(n, 4, "ATIP of a pressed disc: the header alone");
    EQ(RdcuCdTocAtip(t, n, &at), -1, "ATIP of a pressed disc: none");
    n = RdcuCdReadToc(&Cd, RDCU_CD_TOC_CDTEXT, 0, 0, t, sizeof(t));
    EQ(F.LastCdb[2], 5, "CD-TEXT: format 5");
    EQ(n, 4, "CD-TEXT, none on the disc: the header alone");

    Start(FAKE_CDRW, 0);
    n = RdcuCdReadToc(&Cd, RDCU_CD_TOC_PMA, 0, 0, t, sizeof(t));
    EQ(RdcuCdFullTocCount(t, n), 2, "PMA of a CD-RW: 2 descriptors");
    n = RdcuCdReadToc(&Cd, RDCU_CD_TOC_ATIP, 0, 0, t, sizeof(t));
    EQ(F.LastCdb[2], 4, "ATIP: format 4");
    EQ(RdcuCdTocAtip(t, n, &at), 0, "ATIP of a CD-RW");
    EQ(at.Rewritable, 1, "ATIP: rewritable");
    EQ(at.SubType, 1, "ATIP: sub-type");
    EQ(at.LeadIn, (97UL << 16) | (26 << 8) | 66, "ATIP: start of lead-in");
    EQ(RdcuCdMsfToLba(at.LeadOut), 20000, "ATIP: last start of lead-out");

    Start(FAKE_DVD, 0);
    EQ(RdcuCdReadToc(&Cd, RDCU_CD_TOC_ATIP, 0, 0, t, sizeof(t)), -1, "ATIP of a DVD: -1");
    n = RdcuCdReadToc(&Cd, RDCU_CD_TOC_TOC, 0, 0, t, sizeof(t));
    EQ(RdcuCdTocTrack(t, n, RDCU_CD_LEADOUT, &tr), 0, "TOC of a DVD: lead-out");
    EQ(tr.Address, 2000000, "TOC of a DVD: lead-out at the capacity");

    Start(FAKE_NONE, 0);
    EQ(RdcuCdReadToc(&Cd, RDCU_CD_TOC_TOC, 0, 0, t, sizeof(t)), -1, "TOC with no medium: -1");
    EQ(RdcuCdReadToc(&Cd, RDCU_CD_TOC_TOC, 0, 0, t, 3), -1, "TOC into 3 bytes: refused");

    /* WINUSB's format 0 read in MSF into the drive's buffer, kept within the bytes read */
    Start(FAKE_CDROM, 0);
    n = RdcuCdReadTocMsf(&Cd, 0);
    EQ(n, 44, "TOC into the drive's buffer: 4 tracks");
    EQ(F.LastCdb[1], 0x02, "TOC into the drive's buffer: MSF");
    EQ(F.LastCdb[8], 252, "TOC into the drive's buffer: 252 bytes asked");
    F.Tracks = 40;
    n = RdcuCdReadTocMsf(&Cd, 0);
    EQ(n, 252, "TOC of 40 tracks into the drive's buffer: the length of the bytes read (change C2)");
    EQ((Small[0] << 8 | Small[1]) + 2, 4 + 41 * 8, "TOC of 40 tracks: the drive's own length larger");
}

static void TestConfig(void)
{
    UCHAR c[512];
    int n, o, cur = -1;

    Start(FAKE_CDROM, 0);
    n = RdcuCdGetConfiguration(&Cd, RDCU_CD_RT_ALL, 0, c, sizeof(c));
    EQ(F.LastCdb[0], 0x46, "GET CONFIGURATION: operation code");
    EQ(F.LastCdb[1], 0, "GET CONFIGURATION: RT 0");
    EQ(F.LastCdb[7] << 8 | F.LastCdb[8], sizeof(c), "GET CONFIGURATION: allocation length");
    EQ(n, 8 + 16 + 12 + 8 + 8, "GET CONFIGURATION: header and 4 features");
    EQ(RdcuCdCurrentProfile(c, n), 0x08, "GET CONFIGURATION: CD-ROM");
    EQ(RdcuCdProfileMedium(RdcuCdCurrentProfile(c, n)), RDCU_CD_MEDIUM_CD, "CD-ROM: a CD");
    o = RdcuCdFindFeature(c, n, 0x1E, &cur);
    EQ(o, 8 + 16 + 12, "CD Read feature: found");
    EQ(cur, 1, "CD Read feature: current");
    o = RdcuCdFindFeature(c, n, 0x1F, &cur);
    EQ(o >= 0, 1, "DVD Read feature: found");
    EQ(cur, 0, "DVD Read feature: not current with a CD");
    EQ(RdcuCdFindFeature(c, n, 0x23, NULL), -1, "a feature the drive lacks");
    EQ(RdcuCdFindFeature(c, 30, 0x1E, NULL), -1, "a feature past the answer");

    n = RdcuCdGetConfiguration(&Cd, RDCU_CD_RT_ONE, 0x1F, c, sizeof(c));
    EQ(F.LastCdb[1], 2, "GET CONFIGURATION one feature: RT 2");
    EQ(F.LastCdb[2] << 8 | F.LastCdb[3], 0x1F, "GET CONFIGURATION one feature: starting feature");
    EQ(n, 8 + 8, "GET CONFIGURATION one feature: the header and it");
    EQ(RdcuCdFindFeature(c, n, 0x1F, NULL), 8, "GET CONFIGURATION one feature: it");

    n = RdcuCdGetConfiguration(&Cd, RDCU_CD_RT_CURRENT, 0, c, sizeof(c));
    EQ(RdcuCdFindFeature(c, n, 0x1F, NULL), -1, "current features: DVD Read not among them with a CD");
    EQ(RdcuCdFindFeature(c, n, 0x1E, NULL) > 0, 1, "current features: CD Read among them");

    n = RdcuCdGetConfiguration(&Cd, RDCU_CD_RT_ALL, 0, c, 8);
    EQ(n, 8, "GET CONFIGURATION into 8 bytes: the header");
    EQ(RdcuCdCurrentProfile(c, n), 0x08, "GET CONFIGURATION into 8 bytes: the profile");
    EQ(RdcuCdCurrentProfile(c, 6), -1, "a short answer: no profile");

    Start(FAKE_DVD, 0);
    n = RdcuCdGetConfiguration(&Cd, RDCU_CD_RT_ALL, 0, c, sizeof(c));
    EQ(RdcuCdCurrentProfile(c, n), 0x10, "GET CONFIGURATION: DVD-ROM");
    EQ(RdcuCdProfileMedium(0x10), RDCU_CD_MEDIUM_DVD, "DVD-ROM: a DVD");
    RdcuCdFindFeature(c, n, 0x1F, &cur);
    EQ(cur, 1, "DVD Read feature: current with a DVD");

    Start(FAKE_NONE, 0);
    n = RdcuCdGetConfiguration(&Cd, RDCU_CD_RT_ALL, 0, c, sizeof(c));
    EQ(RdcuCdCurrentProfile(c, n), 0, "GET CONFIGURATION, no medium: profile 0");
    EQ(RdcuCdProfileMedium(0), RDCU_CD_MEDIUM_NONE, "profile 0: no medium");

    Start(FAKE_CDROM, 0);
    F.NoGetConfig = 1;
    EQ(RdcuCdGetConfiguration(&Cd, RDCU_CD_RT_ALL, 0, c, sizeof(c)), -1, "an older drive: -1");
    EQ(RdcuCdLastSense(&Cd), RDCU_CD_SENSE_ILLEGAL, "an older drive: invalid command");

    EQ(RdcuCdProfileMedium(0x0A), RDCU_CD_MEDIUM_CD, "profile CD-RW");
    EQ(RdcuCdProfileMedium(0x1B), RDCU_CD_MEDIUM_DVD, "profile DVD+R");
    EQ(RdcuCdProfileMedium(0x2B), RDCU_CD_MEDIUM_DVD, "profile DVD+R DL");
    EQ(RdcuCdProfileMedium(0x40), RDCU_CD_MEDIUM_BD, "profile BD-ROM");
    EQ(RdcuCdProfileMedium(0x51), RDCU_CD_MEDIUM_HDDVD, "profile HD DVD-R");
    EQ(RdcuCdProfileMedium(0x02), RDCU_CD_MEDIUM_OTHER, "profile removable disk");
}

static void TestCaps(void)
{
    UCHAR m[64];
    RDCU_CD_CAPS k;

    Start(FAKE_CDROM, 0);
    EQ(RdcuCdModeSenseCaps(&Cd, m, sizeof(m), &k), 0, "MODE SENSE page 2Ah");
    EQ(F.LastCdb[0], 0x5A, "MODE SENSE(10): operation code");
    EQ(F.LastCdb[1], 0x08, "MODE SENSE(10): DBD");
    EQ(F.LastCdb[2], 0x2A, "MODE SENSE(10): page 2Ah, current values");
    EQ(F.LastCdb[7] << 8 | F.LastCdb[8], sizeof(m), "MODE SENSE(10): allocation length");
    EQ(k.ReadCdR, 1, "caps: CD-R read");
    EQ(k.ReadCdRw, 1, "caps: CD-RW read");
    EQ(k.ReadDvdRom, 1, "caps: DVD-ROM read");
    EQ(k.ReadDvdR, 0, "caps: no DVD-R read");
    EQ(k.ReadDvdRam, 0, "caps: no DVD-RAM read");
    EQ(k.AudioPlay, 1, "caps: audio play");
    EQ(k.CddaCommands, 1, "caps: CD-DA commands");
    EQ(k.Lock, 1, "caps: lock");
    EQ(k.Locked, 0, "caps: not locked");
    EQ(k.Eject, 1, "caps: eject");
    EQ(k.Loading, 1, "caps: tray");
    EQ(k.MaxReadKBs, 7056, "caps: maximum read speed");
    EQ(k.BufferKB, 2048, "caps: buffer");

    F.BlockDesc = 1;
    F.Locked = 1;
    EQ(RdcuCdModeSenseCaps(&Cd, m, sizeof(m), &k), 0, "MODE SENSE with a block descriptor");
    EQ(k.ReadDvdRom, 1, "caps after a block descriptor: DVD-ROM read");
    EQ(k.Locked, 1, "caps after a block descriptor: locked");
    EQ(k.MaxReadKBs, 7056, "caps after a block descriptor: speed");

    F.BlockDesc = 0;
    F.PageLen = 6;
    EQ(RdcuCdModeSenseCaps(&Cd, m, sizeof(m), &k), 0, "a short page of 8 bytes");
    EQ(k.Eject, 1, "a short page: eject");
    EQ(k.MaxReadKBs, 0, "a short page: no speed");
    F.PageLen = 4;
    EQ(RdcuCdModeSenseCaps(&Cd, m, sizeof(m), &k), -1, "a page shorter than 8 bytes: -1");
    F.PageLen = 0;
    EQ(RdcuCdModeSenseCaps(&Cd, m, 16, &k), -1, "an allocation length too small: refused");
    m[0] = 0; m[1] = 22; m[6] = 0; m[7] = 0; m[8] = 0x2B; m[9] = 22;
    EQ(RdcuCdParseCaps(m, 24, &k), -1, "another page: -1");
    EQ(RdcuCdParseCaps(m, 7, &k), -1, "a header short: -1");
}

static void TestSense(void)
{
    UCHAR s[18], key, asc, ascq;
    memset(s, 0, sizeof(s));
    s[0] = 0xF0; s[2] = 0x63; s[7] = 10; s[12] = 0x3A; s[13] = 0x02;
    EQ(RdcuCdSenseParse(s, 18, &key, &asc, &ascq), 0, "fixed sense, valid bit set");
    EQ(key, 3, "fixed sense: key from the low nibble");
    EQ(asc, 0x3A, "fixed sense: ASC");
    EQ(ascq, 0x02, "fixed sense: ASCQ");
    EQ(RdcuCdSenseParse(s, 13, &key, &asc, &ascq), 0, "fixed sense of 13 bytes");
    EQ(ascq, 0, "fixed sense of 13 bytes: no ASCQ");
    memset(s, 0, sizeof(s));
    s[0] = 0x72; s[1] = 0x06; s[2] = 0x28; s[3] = 0x00;
    EQ(RdcuCdSenseParse(s, 8, &key, &asc, &ascq), 0, "descriptor sense");
    EQ(key, 6, "descriptor sense: key");
    EQ(asc, 0x28, "descriptor sense: ASC");
    s[0] = 0x7F;
    EQ(RdcuCdSenseParse(s, 18, &key, &asc, &ascq), -1, "vendor response code: not sense data");
    EQ(RdcuCdSenseParse(s, 2, &key, &asc, &ascq), -1, "2 bytes: not sense data");
    EQ(RdcuCdSenseParse(NULL, 18, &key, &asc, &ascq), -1, "no data");

    EQ(RdcuCdSenseClass(0, 0, 0), RDCU_CD_SENSE_NONE, "NO SENSE");
    EQ(RdcuCdSenseClass(1, 0x17, 0), RDCU_CD_SENSE_NONE, "RECOVERED ERROR");
    EQ(RdcuCdSenseClass(2, 0x3A, 0), RDCU_CD_SENSE_NO_MEDIUM, "medium not present");
    EQ(RdcuCdSenseClass(2, 0x3A, 1), RDCU_CD_SENSE_NO_MEDIUM, "medium not present, tray closed");
    EQ(RdcuCdSenseClass(2, 0x3A, 2), RDCU_CD_SENSE_TRAY_OPEN, "medium not present, tray open");
    EQ(RdcuCdSenseClass(2, 0x04, 1), RDCU_CD_SENSE_BECOMING_READY, "becoming ready");
    EQ(RdcuCdSenseClass(2, 0x04, 2), RDCU_CD_SENSE_NOT_READY, "initializing command required");
    EQ(RdcuCdSenseClass(2, 0x30, 0), RDCU_CD_SENSE_INCOMPATIBLE, "incompatible medium, NOT READY");
    EQ(RdcuCdSenseClass(5, 0x30, 2), RDCU_CD_SENSE_INCOMPATIBLE, "incompatible medium, ILLEGAL REQUEST");
    EQ(RdcuCdSenseClass(3, 0x11, 0), RDCU_CD_SENSE_MEDIUM_ERROR, "unrecovered read error");
    EQ(RdcuCdSenseClass(4, 0x44, 0), RDCU_CD_SENSE_HARDWARE, "internal target failure");
    EQ(RdcuCdSenseClass(5, 0x21, 0), RDCU_CD_SENSE_RANGE, "LBA out of range");
    EQ(RdcuCdSenseClass(5, 0x6F, 3), RDCU_CD_SENSE_PROTECTED, "read of a scrambled sector without authentication");
    EQ(RdcuCdSenseClass(5, 0x24, 0), RDCU_CD_SENSE_ILLEGAL, "invalid field in CDB");
    EQ(RdcuCdSenseClass(5, 0x20, 0), RDCU_CD_SENSE_ILLEGAL, "invalid command operation code");
    EQ(RdcuCdSenseClass(6, 0x28, 0), RDCU_CD_SENSE_MEDIUM_CHANGED, "medium may have changed");
    EQ(RdcuCdSenseClass(6, 0x29, 0), RDCU_CD_SENSE_RESET, "power on or reset");
    EQ(RdcuCdSenseClass(6, 0x30, 0), RDCU_CD_SENSE_ATTENTION, "a unit attention with ASC 30h stays one");
    EQ(RdcuCdSenseClass(6, 0x5A, 1), RDCU_CD_SENSE_ATTENTION, "operator medium removal request");
    EQ(RdcuCdSenseClass(8, 0x00, 0), RDCU_CD_SENSE_BLANK, "BLANK CHECK");
    EQ(RdcuCdSenseClass(0x0B, 0x47, 0), RDCU_CD_SENSE_RETRY, "ABORTED COMMAND");
    EQ(RdcuCdSenseClass(0x0D, 0, 0), RDCU_CD_SENSE_OTHER, "VOLUME OVERFLOW");
}

static void TestTransport(void)
{
    UCHAR c[12];

    /* a transport that takes the sense itself (change C1) */
    FakeReset(&F, FAKE_NONE);
    F.Autosense = 1;
    RdcuCdInit(&Cd, FakePacket, FakeClock, &F, Small, 0);
    EQ(F.Count[0x03], 0, "autosense: no REQUEST SENSE sent");
    EQ(Cd.key, 2, "autosense: the key");
    EQ(Cd.asc, 0x3A, "autosense: the ASC");
    EQ(Cd.ascq, 0x01, "autosense: the ASCQ");
    FakeInsert(&F, FAKE_CDROM);
    EQ(RdcuCdReady(&Cd, 1), 0, "autosense: a medium after its unit attention");
    EQ(Cd.gen, 1, "autosense: the unit attention counted");
    EQ(F.Count[0x03], 0, "autosense: still no REQUEST SENSE");
    EQ(RdcuCdReadBlocks(&Cd, 29999, 2, Buf), -1, "autosense: a read past the end");
    EQ(RdcuCdLastSense(&Cd), RDCU_CD_SENSE_RANGE, "autosense: its meaning");

    /* a REQUEST SENSE that fails: taken as not ready */
    Start(FAKE_CDROM, 0);
    F.SenseFails = 1;
    F.FailOp = 0x28;
    F.FailCount = 1;
    F.FailKey = 5;
    F.FailAsc = 0x21;
    EQ(RdcuCdReadSectors(&Cd, 0, 1, Buf, 0), 1, "REQUEST SENSE failing: a check condition");
    EQ(Cd.key, 2, "REQUEST SENSE failing: taken as NOT READY");
    EQ(Cd.asc, 0, "REQUEST SENSE failing: no ASC");

    /* a transport error */
    Start(FAKE_CDROM, 0);
    F.TransportFails = 1;
    EQ(RdcuCdReadSectors(&Cd, 0, 1, Buf, 0), -1, "transport error: -1");
    EQ(F.Count[0x03], 0, "transport error: no REQUEST SENSE");

    /* the Windows 9x port driver's pass-through */
    Start(FAKE_CDROM, 0);
    memset(c, 0, sizeof(c));
    c[0] = 0x25;
    memset(Buf, 0, 8);
    EQ(RdcuCdPassThrough(&Cd, c, Buf, 8, Small + 128), 0, "pass-through: READ CAPACITY");
    EQ(RdcuCdBe32(Buf), 29999, "pass-through: the last LBA in the caller's buffer");
    EQ(F.LastBuf == (void *)Buf, 1, "pass-through: the caller's buffer given to the packet function");
    EQ(F.LastMs, 20000, "pass-through: 20 seconds");
    memset(c, 0, sizeof(c));
    c[0] = 0x28;
    c[2] = 0xFF;
    c[8] = 1;
    {
        UCHAR sense[18];
        memset(sense, 0xCC, sizeof(sense));
        EQ(RdcuCdPassThrough(&Cd, c, Buf, 2048, sense), 1, "pass-through past the end: check condition");
        EQ(sense[0], 0x70, "pass-through sense: fixed, current");
        EQ(sense[2], 5, "pass-through sense: ILLEGAL REQUEST");
        EQ(sense[7], 10, "pass-through sense: additional length");
        EQ(sense[12], 0x21, "pass-through sense: ASC");
        EQ(sense[17], 0, "pass-through sense: zero filled");
    }
    memset(c, 0, sizeof(c));
    c[0] = 0x2A;                /* WRITE(10): data out, unknown to the fake */
    F.Autosense = 1;            /* so that the last command the fake sees is this one */
    EQ(RdcuCdPassThrough(&Cd, c, Buf, 2048 | RDCU_CD_OUT, NULL), 1, "pass-through with data out: check condition");
    EQ(F.LastLen, 2048 | RDCU_CD_OUT, "pass-through with data out: the bit given to the packet function");
    F.Autosense = 0;
    EQ(RdcuCdMedia(&Cd), 1, "port driver medium: present, no change");
    memset(c, 0, sizeof(c));
    c[0] = 0x1B;
    c[4] = 2;
    EQ(RdcuCdPassThrough(&Cd, c, NULL, 0, NULL), 0, "pass-through eject");
    EQ(Cd.media, 0, "pass-through eject: no medium");
    EQ(RdcuCdMedia(&Cd) & 0xFF01, 0x0100, "port driver medium: none, one change");
}

static void TestDoor(void)
{
    Start(FAKE_CDROM, 0);
    EQ(RdcuCdLockDoor(&Cd, 1), 0, "lock");
    EQ(Cd.locked, 1, "lock: locked");
    EQ(F.LastCdb[0], 0x1E, "lock: PREVENT ALLOW MEDIUM REMOVAL");
    EQ(F.LastCdb[4], 1, "lock: prevent");
    EQ(RdcuCdStartStop(&Cd, 2), 1, "eject while locked: check condition");
    EQ(Cd.key, 5, "eject while locked: ILLEGAL REQUEST");
    EQ(Cd.asc, 0x53, "eject while locked: medium removal prevented");
    EQ(RdcuCdLockDoor(&Cd, 0), 0, "unlock");
    EQ(Cd.locked, 0, "unlock: unlocked");
    EQ(RdcuCdStartStop(&Cd, 2), 0, "eject");
    EQ(F.LastCdb[0], 0x1B, "eject: START STOP UNIT");
    EQ(F.LastCdb[1], 1, "eject: immediate");
    EQ(F.LastCdb[4], 2, "eject: LoEj, not Start");
    EQ(RdcuCdReady(&Cd, 1), -2, "after eject: no medium");
    EQ(RdcuCdLastSense(&Cd), RDCU_CD_SENSE_TRAY_OPEN, "after eject: the tray open");
    EQ(RdcuCdStartStop(&Cd, 3), 0, "load");
    EQ(RdcuCdReady(&Cd, 1), 0, "after load: ready");
    EQ(Cd.media, 1, "after load: medium");
    EQ(Cd.gen, 2, "after load: two changes counted");
}

static void TestAddress(void)
{
    EQ(RdcuCdLbaToMsf(0), 0x000200, "LBA 0 is 00:02:00");
    EQ(RdcuCdMsfToLba(0x000200), 0, "00:02:00 is LBA 0");
    EQ(RdcuCdLbaToMsf(16), 0x000210, "LBA 16 is 00:02:16");
    EQ(RdcuCdLbaToMsf(4350), 0x010000, "LBA 4350 is 01:00:00");
    EQ(RdcuCdMsfToLba(0x4F3B4A), 79UL * 4500 + 59 * 75 + 74 - 150, "79:59:74");
    EQ(RdcuCdMsfToLba(RdcuCdLbaToMsf(333333UL)), 333333UL, "an LBA there and back");
    EQ(RdcuCdBe32((const UCHAR *)"\x12\x34\x56\x78"), 0x12345678UL, "big-endian read");
}

/* Change C3: an answer is parsed no further than the bytes that arrived, whatever its
   length field says, and a header that did not all arrive is no answer */
static void TestShort(void)
{
    UCHAR t[256], m[64];
    RDCU_CD_TRACK tr;
    RDCU_CD_CAPS k;
    int n;

    Start(FAKE_CDROM, 0);
    F.LenField = 98;
    F.Transfer = 4;
    n = RdcuCdReadToc(&Cd, RDCU_CD_TOC_TOC, 0, 0, t, sizeof(t));
    EQ(n, 4, "TOC of 4 bytes claiming 100: the 4 that came");
    EQ(RdcuCdTocTrack(t, n, 1, &tr), -1, "TOC of 4 bytes: no track read from bytes not received");
    F.LenField = -1;
    F.Transfer = 20;
    EQ(RdcuCdReadToc(&Cd, RDCU_CD_TOC_TOC, 0, 0, t, sizeof(t)), 20, "TOC cut to 20 bytes: 20");
    F.Transfer = 3;
    EQ(RdcuCdReadToc(&Cd, RDCU_CD_TOC_TOC, 0, 0, t, sizeof(t)), -1, "TOC of 3 bytes: no header, -1");
    F.Transfer = -1;
    F.LenField = 1;
    EQ(RdcuCdReadToc(&Cd, RDCU_CD_TOC_TOC, 0, 0, t, sizeof(t)), -1, "TOC claiming fewer bytes than its header: -1");
    F.LenField = -1;

    /* the drive's buffer: nothing of an earlier answer left in it */
    F.Tracks = 40;
    EQ(RdcuCdReadTocMsf(&Cd, 0), 252, "TOC of 40 tracks into the drive's buffer");
    F.LenField = 98;
    F.Transfer = 4;
    EQ(RdcuCdReadTocMsf(&Cd, 0), 4, "then 4 bytes claiming 100: the 4 that came");
    EQ(Small[6], 0, "then 4 bytes: no descriptor of the earlier answer left in the buffer");
    F.Transfer = 2;
    EQ(RdcuCdReadTocMsf(&Cd, 0), -1, "TOC of 2 bytes into the drive's buffer: -1");
    F.Transfer = -1;
    F.LenField = 0;
    EQ(RdcuCdReadTocMsf(&Cd, 0), -1, "TOC into the drive's buffer claiming 2 bytes, 252 received: -1");
    F.LenField = 1;
    EQ(RdcuCdReadTocMsf(&Cd, 0), -1, "TOC into the drive's buffer claiming 3 bytes, 252 received: -1");
    F.LenField = 0;
    EQ(RdcuCdReadToc(&Cd, RDCU_CD_TOC_TOC, 1, 0, t, sizeof(t)), -1, "TOC claiming 2 bytes, 256 received: -1");
    F.Transfer = -1;
    F.LenField = -1;
    F.Tracks = 4;

    /* GET CONFIGURATION */
    n = RdcuCdGetConfiguration(&Cd, RDCU_CD_RT_ALL, 0, t, sizeof(t));
    EQ(n, 52, "GET CONFIGURATION in full: 52");
    F.Transfer = 8;
    n = RdcuCdGetConfiguration(&Cd, RDCU_CD_RT_ALL, 0, t, sizeof(t));
    EQ(n, 8, "GET CONFIGURATION cut to its header: 8");
    EQ(RdcuCdFindFeature(t, n, 0x1E, NULL), -1, "GET CONFIGURATION cut to its header: no feature from bytes not received");
    F.LenField = 196;
    F.Transfer = 24;
    EQ(RdcuCdGetConfiguration(&Cd, RDCU_CD_RT_ALL, 0, t, sizeof(t)), 24, "GET CONFIGURATION of 24 bytes claiming 200: 24");
    F.Transfer = 6;
    EQ(RdcuCdGetConfiguration(&Cd, RDCU_CD_RT_ALL, 0, t, sizeof(t)), -1, "GET CONFIGURATION of 6 bytes: -1");
    F.Transfer = -1;
    F.LenField = 0x7FFFFFFFL;
    EQ(RdcuCdGetConfiguration(&Cd, RDCU_CD_RT_ALL, 0, t, sizeof(t)), 52, "GET CONFIGURATION claiming 2 GB: the 52 bytes that came");
    F.LenField = -1;

    /* MODE SENSE page 2Ah */
    F.Transfer = 12;
    EQ(RdcuCdModeSenseCaps(&Cd, m, sizeof(m), &k), -1, "page 2Ah cut to 12 bytes: -1");
    EQ(k.Eject, 0, "page 2Ah cut to 12 bytes: nothing taken from bytes not received");
    F.Transfer = 7;
    EQ(RdcuCdModeSenseCaps(&Cd, m, sizeof(m), &k), -1, "page 2Ah of 7 bytes: no header, -1");
    F.Transfer = 18;
    EQ(RdcuCdModeSenseCaps(&Cd, m, sizeof(m), &k), 0, "page 2Ah cut after its byte 9: parsed");
    EQ(k.Eject, 1, "page 2Ah cut after byte 9: eject");
    EQ(k.MaxReadKBs, 7056, "page 2Ah cut after byte 9: speed");
    EQ(k.BufferKB, 0, "page 2Ah cut after byte 9: no buffer size from bytes not received");
    F.Transfer = -1;

    /* READ CAPACITY of a new medium cut short */
    FakeInsert(&F, FAKE_CDRW);
    F.Transfer = 2;
    F.TransferOp = 0x25;
    EQ(RdcuCdReady(&Cd, 1), -2, "READ CAPACITY of 2 bytes: no capacity, no medium");
    EQ(Cd.media, 0, "READ CAPACITY of 2 bytes: not present");
    F.Transfer = -1;
    F.TransferOp = 0;
    EQ(RdcuCdReady(&Cd, 1), 0, "READ CAPACITY whole: ready");
    EQ(Cd.blocks, 20000, "READ CAPACITY whole: the capacity");

    /* sense data without its key */
    F.FailOp = 0x28;
    F.FailCount = 1;
    F.FailKey = 3;
    F.FailAsc = 0x11;
    F.Transfer = 2;
    F.TransferOp = 0x03;
    EQ(RdcuCdReadSectors(&Cd, 0, 1, Buf, 0), 1, "REQUEST SENSE of 2 bytes: a check condition");
    EQ(Cd.key, 2, "REQUEST SENSE of 2 bytes: taken as NOT READY, not as no sense");
    F.Transfer = -1;
    F.TransferOp = 0;

    /* reads */
    F.Transfer = 2048;
    EQ(RdcuCdReadSectors(&Cd, 10, 2, Buf, 0), -1, "READ(10) of 2 sectors, 1 received: -1");
    EQ(RdcuCdRead12(&Cd, 10, 2, Buf), -1, "READ(12) of 2 sectors, 1 received: -1");
    EQ(RdcuCdReadSectors(&Cd, 10, 2, Buf, 1), -1, "READ CD of 2 raw sectors, under 1 received: -1");
    EQ(RdcuCdReadBlocks(&Cd, 10, 2, Buf), -1, "a read of 2 sectors, 1 received each try: -1");
    EQ(RdcuCdReadSectors(&Cd, 10, 1, Buf, 0), 0, "READ(10) of 1 sector, received: 0");
    EQ(Cd.got, 2048, "the bytes of the last command kept");
    F.Transfer = -1;
}

/* Change C4: no read count the command block cannot carry, and no length that
   reaches RDCU_CD_OUT */
static void TestCounts(void)
{
    int c;
    Start(FAKE_CDROM, 0);
    c = F.Commands;
    EQ(RdcuCdRead12(&Cd, 0, 0x100000UL, Buf), -1, "READ(12) of 100000h sectors: refused");
    EQ(RdcuCdRead12(&Cd, 0, 0x200001UL, Buf), -1, "READ(12) of 200001h sectors: refused");
    EQ(RdcuCdRead12(&Cd, 0, 0, Buf), -1, "READ(12) of 0 sectors: refused");
    EQ(RdcuCdReadSectors(&Cd, 0, 65536UL, Buf, 0), -1, "READ(10) of 65536 sectors: refused");
    EQ(RdcuCdReadSectors(&Cd, 0, 0, Buf, 0), -1, "READ(10) of 0 sectors: refused");
    EQ(RdcuCdReadSectors(&Cd, 0, 0x7FFFFFFFUL / 2352 + 1, Buf, 1), -1, "READ CD of 913046 sectors: refused");
    EQ(RdcuCdReadBlocks(&Cd, 0, 65536UL, Buf), -1, "a read of 65536 sectors: refused");
    EQ(F.Commands, c, "the refused counts: nothing sent");

    EQ(RdcuCdRead12(&Cd, 0, 0x7FFFFFFFUL / 2048, Buf), 1, "READ(12) of 0FFFFFh sectors: sent (past this disc's end)");
    EQ(RdcuCdBe32(F.LastCdb + 6), 0xFFFFFUL, "READ(12) of 0FFFFFh sectors: the count in the block");
    EQ(F.LastLen, 0xFFFFFUL * 2048, "READ(12) of 0FFFFFh sectors: the length, data in");
    EQ(RdcuCdReadSectors(&Cd, 0, 65535UL, Buf, 0), 1, "READ(10) of 65535 sectors: sent");
    EQ(F.LastCdb[7] << 8 | F.LastCdb[8], 0xFFFF, "READ(10) of 65535 sectors: the count in the block");
    EQ(RdcuCdReadSectors(&Cd, 0, 0x7FFFFFFFUL / 2352, Buf, 1), 1, "READ CD of 913045 sectors: sent");
    EQ((ULONG)F.LastCdb[6] << 16 | (ULONG)F.LastCdb[7] << 8 | F.LastCdb[8], 0x7FFFFFFFUL / 2352, "READ CD of 913045 sectors: the count in the block");
    EQ((F.LastLen & RDCU_CD_OUT) == 0, 1, "READ CD of 913045 sectors: data in");
}

/* The audio commands (record 0007, section 10): READ SUB-CHANNEL, PLAY AUDIO MSF,
   (10) and (12), PAUSE/RESUME, STOP PLAY/SCAN, and the play state they keep */
static void TestAudio(void)
{
    UCHAR q[64];
    RDCU_CD_POSITION pos;
    char num[16];
    int c, n;

    Start(FAKE_AUDIO, 0);
    c = F.Commands;
    EQ(RdcuCdAudioBusy(&Cd), 0, "no play: not busy");
    EQ(F.Commands, c, "no play: nothing asked of the drive");
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_POSITION), RDCU_CD_AUDIO_NONE, "sub-channel before a play: no current audio status");
    EQ(F.LastCdb[0], 0x42, "sub-channel: READ SUB-CHANNEL");
    EQ(F.LastCdb[1], 0x02, "sub-channel: MSF");
    EQ(F.LastCdb[2], 0x40, "sub-channel: SubQ");
    EQ(F.LastCdb[3], 1, "sub-channel: current position");
    EQ(F.LastCdb[7] << 8 | F.LastCdb[8], 24, "sub-channel: allocation length 24");
    EQ(F.LastLen, 24, "sub-channel: 24 bytes, data in");
    EQ(F.LastBuf == (void *)Small, 1, "sub-channel: into the drive's buffer");

    /* PLAY AUDIO MSF of track 2 */
    EQ(RdcuCdPlay(&Cd, 10000, 10000), 0, "play track 2");
    EQ(F.LastCdb[0], 0x47, "play: PLAY AUDIO MSF");
    EQ(F.LastCdb[3], 2, "play: start minute");
    EQ(F.LastCdb[4], 15, "play: start second");
    EQ(F.LastCdb[5], 25, "play: start frame");
    EQ(F.LastCdb[6], 4, "play: end minute");
    EQ(F.LastCdb[7], 28, "play: end second");
    EQ(F.LastCdb[8], 50, "play: end frame");
    EQ(F.LastCdb[1] | F.LastCdb[2] | F.LastCdb[9], 0, "play: the other bytes 0");
    EQ(F.LastLen, 0, "play: no data");
    EQ(Cd.pstart, 10000, "play: its start kept");
    EQ(Cd.pend, 20000, "play: its end kept");
    EQ(Cd.paused, 0, "play: not paused");
    EQ(RdcuCdAudioBusy(&Cd), 1, "playing: busy");
    EQ(F.LastCdb[0], 0x42, "playing: the drive asked");
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_POSITION), RDCU_CD_AUDIO_PLAYING, "playing: its audio status");
    EQ(RdcuCdSubQPosition(Small, 16, &pos), 0, "playing: the position parsed");
    EQ(pos.AudioStatus, 0x11, "position: the audio status");
    EQ(pos.Adr, 1, "position: ADR");
    EQ(pos.Control, 0, "position: CONTROL, an audio track");
    EQ(pos.Track, 2, "position: track 2");
    EQ(pos.Index, 1, "position: index 1");
    EQ(pos.Absolute, 0x020F19UL, "position: on the disc, 02:15:25");
    EQ(pos.Relative, 0, "position: in the track, 00:00:00");
    F.Pos = 10000 + 4500 + 75 + 1;
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_POSITION), RDCU_CD_AUDIO_PLAYING, "a minute on: playing");
    EQ(RdcuCdSubQPosition(Small, 16, &pos), 0, "a minute on: parsed");
    EQ(pos.Absolute, 0x03101AUL, "a minute on: on the disc, 03:16:26");
    EQ(pos.Relative, 0x010101UL, "a minute on: in the track, 01:01:01 (no lead-in in a track's time)");
    EQ(RdcuCdMsf(Small + 8), 0x03101AUL, "the address field read as MSF");
    n = RdcuCdReadSubChannel(&Cd, RDCU_CD_SUBQ_POSITION, 0, 0, q, sizeof(q));
    EQ(n, 16, "sub-channel in LBA: 16 bytes");
    EQ(F.LastCdb[1], 0, "sub-channel in LBA: MSF clear");
    EQ(F.LastCdb[7] << 8 | F.LastCdb[8], 64, "sub-channel in LBA: the allocation length given");
    EQ(RdcuCdSubQPosition(q, n, &pos), 0, "sub-channel in LBA: parsed");
    EQ(pos.Absolute, 14576, "sub-channel in LBA: on the disc");
    EQ(pos.Relative, 4576, "sub-channel in LBA: in the track");

    /* PAUSE and RESUME */
    EQ(RdcuCdPauseResume(&Cd, 0), 0, "pause");
    EQ(F.LastCdb[0], 0x4B, "pause: PAUSE/RESUME");
    EQ(F.LastCdb[8], 0, "pause: Resume clear");
    EQ(Cd.paused, 1, "pause: paused");
    EQ(F.Audio, 0x12, "pause: the drive paused");
    c = F.Commands;
    EQ(RdcuCdAudioBusy(&Cd), 0, "paused: not busy");
    EQ(F.Commands, c, "paused: nothing asked of the drive");
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_POSITION), RDCU_CD_AUDIO_PAUSED, "paused: its audio status");
    EQ(RdcuCdPauseResume(&Cd, 1), 0, "resume");
    EQ(F.LastCdb[8], 1, "resume: Resume set");
    EQ(Cd.paused, 0, "resume: not paused");
    EQ(RdcuCdAudioBusy(&Cd), 1, "resumed: busy");
    EQ(Cd.pstart == 10000 && Cd.pend == 20000, 1, "pause and resume: the range kept");

    /* the play completes */
    F.Audio = 0x13;
    EQ(RdcuCdAudioBusy(&Cd), 0, "completed: not busy");
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_POSITION), RDCU_CD_AUDIO_NONE, "completed: reported once");
    EQ(Cd.pend, 20000, "completed: the range kept for the host");

    /* PAUSE/RESUME out of a play: the state as it was */
    EQ(RdcuCdPauseResume(&Cd, 0), 1, "pause with no play: check condition");
    EQ(Cd.key, 5, "pause with no play: ILLEGAL REQUEST");
    EQ(Cd.asc, 0x2C, "pause with no play: command sequence error");
    EQ(Cd.paused, 0, "pause with no play: not paused");
    EQ(RdcuCdPlay(&Cd, 0, 100), 0, "play again");
    EQ(RdcuCdPauseResume(&Cd, 0), 0, "pause again");
    F.Audio = 0x14;
    EQ(RdcuCdPauseResume(&Cd, 1), 1, "resume after a play stopped by an error: check condition");
    EQ(Cd.paused, 1, "resume refused: still paused");

    /* STOP PLAY/SCAN */
    EQ(RdcuCdPlay(&Cd, 0, 100), 0, "play for stop");
    EQ(RdcuCdStopPlay(&Cd), 0, "stop");
    EQ(F.LastCdb[0], 0x4E, "stop: STOP PLAY/SCAN");
    EQ(F.LastLen, 0, "stop: no data");
    EQ(F.Audio, 0x15, "stop: the drive stopped");
    EQ(Cd.paused | Cd.pstart | Cd.pend, 0, "stop: the play state cleared");
    c = F.Commands;
    EQ(RdcuCdAudioBusy(&Cd), 0, "stopped: not busy");
    EQ(F.Commands, c, "stopped: nothing asked of the drive");
    EQ(RdcuCdPlay(&Cd, 0, 100), 0, "play for a failed stop");
    EQ(RdcuCdPauseResume(&Cd, 0), 0, "pause for a failed stop");
    F.FailOp = 0x4E;
    F.FailCount = 1;
    F.FailKey = 4;
    F.FailAsc = 0x44;
    EQ(RdcuCdStopPlay(&Cd), 1, "stop failing: check condition");
    EQ(RdcuCdLastSense(&Cd), RDCU_CD_SENSE_HARDWARE, "stop failing: its meaning");
    EQ(Cd.paused | Cd.pstart | Cd.pend, 0, "stop failing: the play state cleared all the same");

    /* plays the drive refuses: the state as it was */
    EQ(RdcuCdPlay(&Cd, 0, 100), 0, "play before a refused play");
    EQ(RdcuCdPlay(&Cd, 39990, 20), 1, "play past the medium's end: check condition");
    EQ(RdcuCdLastSense(&Cd), RDCU_CD_SENSE_RANGE, "play past the end: out of range");
    EQ(Cd.pstart == 0 && Cd.pend == 100, 1, "play past the end: the last play kept");
    Start(FAKE_CDROM, 0);
    EQ(RdcuCdPlay(&Cd, 0, 100), 1, "play of a data track: check condition");
    EQ(Cd.asc, 0x64, "play of a data track: illegal mode for this track");
    EQ(Cd.pend, 0, "play of a data track: no play kept");
    EQ(RdcuCdAudioBusy(&Cd), 0, "play of a data track: not busy");

    /* PLAY AUDIO (10) and (12) */
    Start(FAKE_AUDIO, 0);
    EQ(RdcuCdPlayAudio10(&Cd, 30000, 5000), 0, "PLAY AUDIO (10)");
    EQ(F.LastCdb[0], 0x45, "PLAY AUDIO (10): its code");
    EQ(RdcuCdBe32(F.LastCdb + 2), 30000, "PLAY AUDIO (10): the LBA");
    EQ(F.LastCdb[6], 0, "PLAY AUDIO (10): byte 6 0");
    EQ(F.LastCdb[7] << 8 | F.LastCdb[8], 5000, "PLAY AUDIO (10): the length");
    EQ(Cd.pstart == 30000 && Cd.pend == 35000 && !Cd.paused, 1, "PLAY AUDIO (10): the play state");
    EQ(RdcuCdAudioBusy(&Cd), 1, "PLAY AUDIO (10): busy");
    EQ(RdcuCdPauseResume(&Cd, 0), 0, "PLAY AUDIO (10) paused");
    EQ(RdcuCdPlayAudio12(&Cd, 20000, 1234), 0, "PLAY AUDIO (12)");
    EQ(F.LastCdb[0], 0xA5, "PLAY AUDIO (12): its code");
    EQ(RdcuCdBe32(F.LastCdb + 2), 20000, "PLAY AUDIO (12): the LBA");
    EQ(RdcuCdBe32(F.LastCdb + 6), 1234, "PLAY AUDIO (12): the length");
    EQ(Cd.pstart == 20000 && Cd.pend == 21234 && !Cd.paused, 1, "PLAY AUDIO (12): the play state, no longer paused");
    EQ(RdcuCdPlayAudio12(&Cd, 39000, 2000), 1, "PLAY AUDIO (12) past the end: check condition");
    EQ(Cd.pstart == 20000 && Cd.pend == 21234, 1, "PLAY AUDIO (12) refused: the last play kept");

    /* the media catalog number and the ISRC */
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_CATALOG), RDCU_CD_AUDIO_PLAYING, "catalog number: the audio status");
    EQ(F.LastCdb[3], 2, "catalog number: format 2");
    memset(num, 'x', sizeof(num));
    EQ(RdcuCdSubQCatalog(Small, 24, num), 0, "catalog number: there");
    EQ(strcmp(num, "0123456789012"), 0, "catalog number: its 13 digits");
    EQ(RdcuCdSubQPosition(Small, 24, &pos), -1, "a catalog answer is not a position");
    n = RdcuCdReadSubChannel(&Cd, RDCU_CD_SUBQ_ISRC, 1, 3, q, sizeof(q));
    EQ(n, 24, "ISRC: 24 bytes");
    EQ(F.LastCdb[3], 3, "ISRC: format 3");
    EQ(F.LastCdb[6], 3, "ISRC: the track");
    memset(num, 'x', sizeof(num));
    EQ(RdcuCdSubQIsrc(q, n, num), 0, "ISRC: there");
    EQ(strcmp(num, "USRC17607833"), 0, "ISRC: its 12 characters");
    EQ(RdcuCdSubQCatalog(q, n, num), -1, "an ISRC answer is not a catalog number");
    EQ(RdcuCdReadSubChannel(&Cd, RDCU_CD_SUBQ_ISRC, 1, 9, q, sizeof(q)), -1, "ISRC of a track not on the disc: -1");
    EQ(RdcuCdLastSense(&Cd), RDCU_CD_SENSE_ILLEGAL, "ISRC of a track not on the disc: illegal request");
    Start(FAKE_CDROM, 0);
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_CATALOG), RDCU_CD_AUDIO_NONE, "data CD's catalog number: answered");
    memset(num, 'x', sizeof(num));
    EQ(RdcuCdSubQCatalog(Small, 24, num), 1, "data CD: no catalog number");
    EQ(num[0], 0, "data CD: no catalog number, empty");
    n = RdcuCdReadSubChannel(&Cd, RDCU_CD_SUBQ_ISRC, 1, 1, q, sizeof(q));
    EQ(RdcuCdSubQIsrc(q, n, num), 1, "data CD: no ISRC");

    /* no medium, a unit attention in a play, a transport error, autosense */
    Start(FAKE_NONE, 0);
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_POSITION), -1, "sub-channel with no medium: -1");
    EQ(RdcuCdLastSense(&Cd), RDCU_CD_SENSE_NO_MEDIUM, "sub-channel with no medium: its meaning");
    EQ(RdcuCdPlay(&Cd, 0, 100), 1, "play with no medium: check condition");
    EQ(Cd.pend, 0, "play with no medium: no play kept");
    EQ(RdcuCdStopPlay(&Cd), 1, "stop with no medium: check condition");

    Start(FAKE_AUDIO, 0);
    EQ(RdcuCdPlay(&Cd, 0, 100), 0, "play before a medium change");
    FakeInsert(&F, FAKE_AUDIO);
    EQ(RdcuCdAudioBusy(&Cd), 0, "a unit attention in a play: not busy");
    EQ(Cd.media, 0, "a unit attention in a play: the medium to be read again");
    EQ(Cd.changed, 1, "a unit attention in a play: changed");
    c = F.Commands;
    EQ(RdcuCdAudioBusy(&Cd), 0, "after the unit attention: not busy");
    EQ(F.Commands, c, "after the unit attention: nothing asked of the drive");
    EQ(Cd.paused | Cd.pstart | Cd.pend, 0, "after the unit attention: the play state cleared (question 48)");

    Start(FAKE_AUDIO, 0);
    F.TransportFails = 1;
    EQ(RdcuCdPlay(&Cd, 0, 100), -1, "play, transport error: -1");
    EQ(Cd.pend, 0, "play, transport error: no play kept");
    EQ(RdcuCdPlay(&Cd, 0, 100), 0, "play after a transport error");
    F.TransportFails = 1;
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_POSITION), -1, "sub-channel, transport error: -1");
    EQ(RdcuCdAudioBusy(&Cd), 1, "sub-channel after a transport error: busy");
    F.TransportFails = 1;
    EQ(RdcuCdPauseResume(&Cd, 0), -1, "pause, transport error: -1");
    EQ(Cd.paused, 0, "pause, transport error: not paused");
    EQ(F.Count[0x03], 0, "transport errors: no REQUEST SENSE");

    FakeReset(&F, FAKE_AUDIO);
    F.Autosense = 1;
    RdcuCdInit(&Cd, FakePacket, FakeClock, &F, Small, 0);
    EQ(RdcuCdPauseResume(&Cd, 1), 1, "autosense: resume with nothing paused");
    EQ(Cd.asc, 0x2C, "autosense: the command sequence error");
    EQ(F.Count[0x03], 0, "autosense: no REQUEST SENSE");
}

/* The audio commands further: a play from the current position, positions in a pregap
   and before LBA 0, audio status 14h, PAUSE and RESUME repeated, a STOP that fails in a
   play, and a medium replaced, removed or ejected while paused (question 48) */
static void TestAudioMore(void)
{
    RDCU_CD_POSITION pos;
    UCHAR q[64];
    int n, c;

    /* PLAY AUDIO (10) and (12) from the current optical position (FFFFFFFFh) */
    Start(FAKE_AUDIO, 0);
    F.Pos = 25000;
    EQ(RdcuCdPlayAudio10(&Cd, RDCU_CD_PLAY_CURRENT, 300), 0, "PLAY AUDIO (10) from the current position");
    EQ(F.LastCdb[0], 0x45, "from the current position (10): PLAY AUDIO (10)");
    EQ(RdcuCdBe32(F.LastCdb + 2), 0xFFFFFFFFUL, "from the current position (10): the LBA sent as FFFFFFFFh");
    EQ(F.LastCdb[7] << 8 | F.LastCdb[8], 300, "from the current position (10): the length");
    EQ(F.Pos, 25000, "from the current position (10): the drive plays from where it was");
    EQ(F.PlayEnd, 25300, "from the current position (10): to there and the length");
    EQ(Cd.pstart, RDCU_CD_PLAY_CURRENT, "from the current position (10): the start recorded as unknown");
    EQ(Cd.pend, RDCU_CD_PLAY_CURRENT, "from the current position (10): the end recorded as unknown");
    EQ(Cd.paused, 0, "from the current position (10): not paused");
    EQ(RdcuCdAudioBusy(&Cd), 1, "from the current position (10): busy");
    F.Pos = 39000;
    EQ(RdcuCdPlayAudio12(&Cd, RDCU_CD_PLAY_CURRENT, 500), 0, "PLAY AUDIO (12) from the current position");
    EQ(F.LastCdb[0], 0xA5, "from the current position (12): PLAY AUDIO (12)");
    EQ(RdcuCdBe32(F.LastCdb + 2), 0xFFFFFFFFUL, "from the current position (12): the LBA sent as FFFFFFFFh");
    EQ(RdcuCdBe32(F.LastCdb + 6), 500, "from the current position (12): the length");
    EQ(F.Pos, 39000, "from the current position (12): the drive plays from where it was");
    EQ(F.PlayEnd, 39500, "from the current position (12): to there and the length");
    EQ(Cd.pstart == RDCU_CD_PLAY_CURRENT && Cd.pend == RDCU_CD_PLAY_CURRENT, 1, "from the current position (12): the range unknown");
    EQ(RdcuCdPlayAudio12(&Cd, RDCU_CD_PLAY_CURRENT, 2000), 1, "from the current position past the medium's end: check condition");
    EQ(RdcuCdLastSense(&Cd), RDCU_CD_SENSE_RANGE, "from the current position past the end: out of range");
    c = F.Commands;
    EQ(RdcuCdPlayAudio10(&Cd, RDCU_CD_PLAY_CURRENT, 0), -1, "from the current position, 0 sectors: refused");
    EQ(RdcuCdPlayAudio10(&Cd, RDCU_CD_PLAY_CURRENT, 0x10000UL), -1, "from the current position, 10000h sectors in PLAY AUDIO (10): refused");
    EQ(F.Commands, c, "from the current position, refused: nothing sent");

    /* a position in a pregap and before LBA 0: the LBAs read as signed */
    F.Pos = 10000 - 75;
    n = RdcuCdReadSubChannel(&Cd, RDCU_CD_SUBQ_POSITION, 0, 0, q, sizeof(q));
    EQ(RdcuCdSubQPosition(q, n, &pos), 0, "pregap, LBA: parsed");
    EQ(pos.Track, 2, "pregap: the next track");
    EQ(pos.Index, 0, "pregap: index 0");
    EQ(pos.Absolute, 9925, "pregap, LBA: on the disc");
    EQ((long)pos.Relative, -75, "pregap, LBA: in the track, -75 read as signed");
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_POSITION) >= 0, 1, "pregap, MSF: answered");
    EQ(RdcuCdSubQPosition(Small, 16, &pos), 0, "pregap, MSF: parsed");
    EQ(pos.Absolute, 0x020E19UL, "pregap, MSF: on the disc, 02:14:25");
    EQ(pos.Relative, 0x000100UL, "pregap, MSF: in the track, 00:01:00 left");
    F.Pos = (ULONG)-30L;
    n = RdcuCdReadSubChannel(&Cd, RDCU_CD_SUBQ_POSITION, 0, 0, q, sizeof(q));
    EQ(RdcuCdSubQPosition(q, n, &pos), 0, "before LBA 0, LBA: parsed");
    EQ(pos.Track == 1 && pos.Index == 0, 1, "before LBA 0: track 1, index 0");
    EQ((long)pos.Absolute, -30, "before LBA 0, LBA: on the disc, -30 read as signed");
    EQ((long)pos.Relative, -30, "before LBA 0, LBA: in the track, -30 read as signed");
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_POSITION) >= 0, 1, "before LBA 0, MSF: answered");
    EQ(RdcuCdSubQPosition(Small, 16, &pos), 0, "before LBA 0, MSF: parsed");
    EQ(pos.Absolute, 0x00012DUL, "before LBA 0, MSF: on the disc, 00:01:45");
    EQ(pos.Relative, 0x00001EUL, "before LBA 0, MSF: in the track, 00:00:30 left");

    /* audio status 14h, a play stopped by an error */
    Start(FAKE_AUDIO, 0);
    EQ(RdcuCdPlay(&Cd, 0, 100), 0, "status 14h: a play");
    F.Audio = 0x14;
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_POSITION), RDCU_CD_AUDIO_ERROR, "status 14h: returned");
    EQ(RdcuCdSubQPosition(Small, 16, &pos), 0, "status 14h: parsed");
    EQ(pos.AudioStatus, RDCU_CD_AUDIO_ERROR, "status 14h: in the position");
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_POSITION), RDCU_CD_AUDIO_NONE, "status 14h: reported once");
    EQ(RdcuCdAudioBusy(&Cd), 0, "after status 14h: not busy");

    /* PAUSE and RESUME repeated: not errors */
    EQ(RdcuCdPlay(&Cd, 0, 100), 0, "repeated: a play");
    EQ(RdcuCdPauseResume(&Cd, 0), 0, "repeated: pause");
    EQ(RdcuCdPauseResume(&Cd, 0), 0, "repeated: pause again, GOOD");
    EQ(Cd.paused, 1, "repeated: paused");
    EQ(F.Audio, 0x12, "repeated: the drive paused");
    EQ(RdcuCdPauseResume(&Cd, 1), 0, "repeated: resume");
    EQ(RdcuCdPauseResume(&Cd, 1), 0, "repeated: resume again, GOOD");
    EQ(Cd.paused, 0, "repeated: not paused");
    EQ(F.Audio, 0x11, "repeated: the drive playing");

    /* a STOP that fails while the drive plays: the state cleared, the drive still playing */
    F.FailOp = 0x4E;
    F.FailCount = 1;
    F.FailKey = 4;
    F.FailAsc = 0x44;
    EQ(RdcuCdStopPlay(&Cd), 1, "stop failing in a play: check condition");
    EQ(Cd.paused | Cd.pstart | Cd.pend, 0, "stop failing in a play: the play state cleared");
    EQ(F.Audio, 0x11, "stop failing in a play: the drive still plays");
    c = F.Commands;
    EQ(RdcuCdAudioBusy(&Cd), 0, "stop failing in a play: the state cannot show the play (question 46)");
    EQ(F.Commands, c, "stop failing in a play: nothing asked of the drive");
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_POSITION), RDCU_CD_AUDIO_PLAYING, "stop failing in a play: the drive says it plays");

    /* the medium replaced while paused, then ready again: the play state was the previous
       disc's and is cleared (question 48, answer (b)) */
    Start(FAKE_AUDIO, 0);
    EQ(RdcuCdPlay(&Cd, 10000, 500), 0, "replaced while paused: a play");
    EQ(RdcuCdPauseResume(&Cd, 0), 0, "replaced while paused: paused");
    FakeInsert(&F, FAKE_AUDIO);
    F.Now += 1000;
    EQ(RdcuCdReady(&Cd, 0), 0, "replaced while paused: ready again");
    EQ(Cd.changed, 1, "replaced while paused: changed");
    EQ(Cd.gen, 1, "replaced while paused: counted");
    EQ(Cd.paused, 0, "replaced while paused: the previous disc's pause cleared");
    EQ(Cd.pstart | Cd.pend, 0, "replaced while paused: the previous disc's range cleared");
    c = F.Commands;
    EQ(RdcuCdAudioBusy(&Cd), 0, "replaced while paused: not busy");
    EQ(F.Commands, c, "replaced while paused: nothing asked of the drive");
    EQ(RdcuCdPauseResume(&Cd, 1), 1, "replaced while paused: resume on the new disc, check condition");
    EQ(Cd.asc, 0x2C, "replaced while paused: resume, command sequence error");
    EQ(Cd.paused, 0, "replaced while paused: still not paused");
    EQ(RdcuCdStopPlay(&Cd), 0, "replaced while paused: stop");
    EQ(Cd.paused | Cd.pstart | Cd.pend, 0, "replaced while paused: stop, nothing to clear");

    /* the medium removed while paused: the play state cleared when the drive says the
       medium is not present (question 48, answer (b)) */
    Start(FAKE_AUDIO, 0);
    EQ(RdcuCdPlay(&Cd, 10000, 500), 0, "removed while paused: a play");
    EQ(RdcuCdPauseResume(&Cd, 0), 0, "removed while paused: paused");
    F.Medium = FAKE_NONE;
    EQ(RdcuCdReady(&Cd, 1), -2, "removed while paused: no medium");
    EQ(Cd.media, 0, "removed while paused: gone");
    EQ(Cd.gen, 1, "removed while paused: counted");
    EQ(Cd.paused | Cd.pstart | Cd.pend, 0, "removed while paused: the play state cleared");
    c = F.Commands;
    EQ(RdcuCdAudioBusy(&Cd), 0, "removed while paused: not busy");
    EQ(F.Commands, c, "removed while paused: nothing asked of the drive");

    /* a removal answered BUSY first: the state kept while the medium is still taken as there,
       cleared once the drive says it is gone */
    Start(FAKE_AUDIO, 0);
    EQ(RdcuCdPlay(&Cd, 10000, 500), 0, "removal after not ready: a play");
    EQ(RdcuCdPauseResume(&Cd, 0), 0, "removal after not ready: paused");
    F.Busy = 1;
    EQ(RdcuCdReady(&Cd, 1), 0, "removal after not ready: not ready once, the medium kept");
    EQ(Cd.paused == 1 && Cd.pstart == 10000 && Cd.pend == 10500, 1, "removal after not ready: the play state kept");
    F.Medium = FAKE_NONE;
    EQ(RdcuCdReady(&Cd, 1), -2, "removal after not ready: no medium");
    EQ(Cd.paused | Cd.pstart | Cd.pend, 0, "removal after not ready: the play state cleared");

    /* ejected by a pass-through command while paused (question 48, answer (b)) */
    Start(FAKE_AUDIO, 0);
    EQ(RdcuCdPlay(&Cd, 10000, 500), 0, "ejected while paused: a play");
    EQ(RdcuCdPauseResume(&Cd, 0), 0, "ejected while paused: paused");
    memset(q, 0, sizeof(q));
    q[0] = 0x1B;
    q[4] = 2;
    EQ(RdcuCdPassThrough(&Cd, q, NULL, 0, NULL), 0, "ejected while paused: START STOP UNIT passed through");
    EQ(Cd.media, 0, "ejected while paused: gone");
    EQ(Cd.paused | Cd.pstart | Cd.pend, 0, "ejected while paused: the play state cleared");

    /* an eject passed through that the drive refuses while paused (the door locked): the
       medium stays, and so does the play state */
    Start(FAKE_AUDIO, 0);
    EQ(RdcuCdPlay(&Cd, 10000, 500), 0, "eject refused while paused: a play");
    EQ(RdcuCdPauseResume(&Cd, 0), 0, "eject refused while paused: paused");
    EQ(RdcuCdLockDoor(&Cd, 1), 0, "eject refused while paused: the door locked");
    memset(q, 0, sizeof(q));
    q[0] = 0x1B;
    q[4] = 2;
    EQ(RdcuCdPassThrough(&Cd, q, NULL, 0, NULL), 1, "eject refused while paused: check condition");
    EQ(Cd.asc, 0x53, "eject refused while paused: medium removal prevented");
    EQ(Cd.media, 1, "eject refused while paused: the medium kept");
    EQ(Cd.paused, 1, "eject refused while paused: still paused");
    EQ(Cd.pstart == 10000 && Cd.pend == 10500, 1, "eject refused while paused: the range kept");
}

/* Change C3 for the audio commands: no sub-channel data read beyond the bytes that came */
static void TestAudioShort(void)
{
    UCHAR q[64];
    RDCU_CD_POSITION pos;
    char num[16];
    int n;

    Start(FAKE_AUDIO, 0);
    EQ(RdcuCdPlay(&Cd, 10000, 100), 0, "short: a play");
    F.TransferOp = 0x42;
    F.Transfer = 3;
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_POSITION), -1, "position of 3 bytes: no header, -1");
    F.Transfer = 15;
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_POSITION), -1, "position of 15 bytes: -1");
    EQ(RdcuCdAudioBusy(&Cd), 0, "position of 15 bytes: no play read from it");
    F.Transfer = 16;
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_POSITION), RDCU_CD_AUDIO_PLAYING, "position of 16 bytes: the status");
    EQ(RdcuCdAudioBusy(&Cd), 1, "position of 16 bytes: busy");
    F.Transfer = -1;
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_CATALOG), RDCU_CD_AUDIO_PLAYING, "catalog number whole");
    F.Transfer = 23;
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_CATALOG), -1, "catalog number of 23 bytes: -1");
    F.Transfer = 4;
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_POSITION), -1, "then a header alone: -1");
    EQ(Small[9], 0, "then a header alone: no digit of the earlier answer left in the buffer");
    F.Transfer = -1;

    /* the answer's own length set apart from the bytes moved */
    F.LenField = 0;
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_POSITION), -1, "position whose length says no data, 16 received: -1");
    EQ(RdcuCdAudioBusy(&Cd), 0, "position whose length says no data: not busy");
    F.LenField = 11;
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_POSITION), -1, "position whose length says 11 bytes: -1");
    F.LenField = 12;
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_POSITION), RDCU_CD_AUDIO_PLAYING, "position whose length says 12 bytes: the status");
    F.LenField = 19;
    EQ(RdcuCdSubQ(&Cd, RDCU_CD_SUBQ_CATALOG), -1, "catalog number whose length says 19 bytes: -1");

    /* READ SUB-CHANNEL into the host's buffer */
    F.LenField = 60;
    F.Transfer = 10;
    n = RdcuCdReadSubChannel(&Cd, RDCU_CD_SUBQ_POSITION, 1, 0, q, sizeof(q));
    EQ(n, 10, "sub-channel of 10 bytes claiming 64: the 10 that came");
    EQ(RdcuCdSubQPosition(q, n, &pos), -1, "sub-channel of 10 bytes: no position from bytes not received");
    F.Transfer = 3;
    EQ(RdcuCdReadSubChannel(&Cd, RDCU_CD_SUBQ_POSITION, 1, 0, q, sizeof(q)), -1, "sub-channel of 3 bytes: -1");
    F.Transfer = -1;
    F.LenField = 0;
    n = RdcuCdReadSubChannel(&Cd, RDCU_CD_SUBQ_POSITION, 1, 0, q, sizeof(q));
    EQ(n, 4, "sub-channel whose length says no data, 16 received: the header");
    EQ(RdcuCdSubQPosition(q, n, &pos), -1, "sub-channel whose length says no data: no position");
    F.LenField = 19;
    n = RdcuCdReadSubChannel(&Cd, RDCU_CD_SUBQ_ISRC, 1, 2, q, sizeof(q));
    EQ(n, 23, "ISRC whose length says 19 bytes: 23");
    EQ(RdcuCdSubQIsrc(q, n, num), -1, "ISRC of 23 bytes: -1");
    EQ(RdcuCdSubQCatalog(q, n, num), -1, "catalog number of 23 bytes: -1");
    F.LenField = -1;
}

/* Change C4 for the audio commands: no play count or allocation length the command
   block cannot carry */
static void TestAudioCounts(void)
{
    static UCHAR big[0xFFFF];
    int c;

    Start(FAKE_AUDIO, 0);
    c = F.Commands;
    EQ(RdcuCdPlay(&Cd, 100, 0), -1, "PLAY AUDIO MSF of 0 sectors: refused");
    EQ(RdcuCdPlay(&Cd, 0xFFFFFFF0UL, 0x20), -1, "PLAY AUDIO MSF wrapping: refused");
    EQ(RdcuCdPlay(&Cd, 0, 256UL * 4500 - 150), -1, "PLAY AUDIO MSF to minute 256: refused");
    EQ(RdcuCdPlay(&Cd, 1151000UL, 0x10000UL), -1, "PLAY AUDIO MSF past 255:59:74: refused");
    EQ(RdcuCdPlayAudio10(&Cd, 0, 0x10000UL), -1, "PLAY AUDIO (10) of 10000h sectors: refused");
    EQ(RdcuCdPlayAudio10(&Cd, 0, 0), -1, "PLAY AUDIO (10) of 0 sectors: refused");
    EQ(RdcuCdPlayAudio12(&Cd, 0, 0), -1, "PLAY AUDIO (12) of 0 sectors: refused");
    EQ(RdcuCdPlayAudio12(&Cd, 0xFFFFFFFEUL, 2), -1, "PLAY AUDIO (12) wrapping: refused");
    EQ(RdcuCdReadSubChannel(&Cd, 1, 1, 0, big, 0x10000UL), -1, "READ SUB-CHANNEL of 10000h bytes: refused");
    EQ(RdcuCdReadSubChannel(&Cd, 1, 1, 0, big, 3), -1, "READ SUB-CHANNEL of 3 bytes: refused");
    EQ(F.Commands, c, "the refused counts: nothing sent");
    EQ(Cd.pstart | Cd.pend | Cd.paused, 0, "the refused counts: no play state");

    EQ(RdcuCdPlay(&Cd, 0, 256UL * 4500 - 151), 1, "PLAY AUDIO MSF to 255:59:74: sent (past this disc's end)");
    EQ(F.LastCdb[6], 255, "PLAY AUDIO MSF to 255:59:74: the minute");
    EQ(F.LastCdb[7], 59, "PLAY AUDIO MSF to 255:59:74: the second");
    EQ(F.LastCdb[8], 74, "PLAY AUDIO MSF to 255:59:74: the frame");
    EQ(RdcuCdPlayAudio10(&Cd, 0, 0xFFFF), 1, "PLAY AUDIO (10) of FFFFh sectors: sent (past this disc's end)");
    EQ(F.LastCdb[7] << 8 | F.LastCdb[8], 0xFFFF, "PLAY AUDIO (10) of FFFFh sectors: the count in the block");
    EQ(RdcuCdPlayAudio12(&Cd, 0, 0x12345678UL), 1, "PLAY AUDIO (12) of 12345678h sectors: sent");
    EQ(RdcuCdBe32(F.LastCdb + 6), 0x12345678UL, "PLAY AUDIO (12): the count in the block");
    EQ(RdcuCdReadSubChannel(&Cd, 1, 1, 0, big, 0xFFFF), 16, "READ SUB-CHANNEL of FFFFh bytes: sent");
    EQ(F.LastCdb[7] << 8 | F.LastCdb[8], 0xFFFF, "READ SUB-CHANNEL of FFFFh bytes: the allocation length");
    EQ(F.LastLen, 0xFFFF, "READ SUB-CHANNEL of FFFFh bytes: the length, data in");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcucdtmBody)
{
    TestSetUp();
    TestReady();
    TestAttention();
    TestRead();
    TestToc();
    TestConfig();
    TestCaps();
    TestSense();
    TestTransport();
    TestDoor();
    TestAddress();
    TestShort();
    TestCounts();
    TestAudio();
    TestAudioMore();
    TestAudioShort();
    TestAudioCounts();
    printf("rdcucdtm: %d checks, %d failures\n", Checks, Fails);
    return Fails ? 1 : 0;
}
