/*
 * rdcutnpt.c - host test of the CDC-ECM test miniport's part with no system
 * header (src/class/net/rdcutnet/rdcutnep.c; design record 0039, section
 * 7.2): QEMU's usb-net configurations as dev-network.c builds them (lines
 * 115 to 291), and altered descriptors, MAC strings and notifications.
 *
 * Built and run by scripts/test-tnet.ps1. Prints each failed check as
 * "FAIL: ..." and ends with "N checks, M failures"; exit 0 only when M
 * is 0.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>

#include "rdcutnep.h"

static unsigned long Checks;
static unsigned long Failures;

static void Check(long Got, long Want, const char *What)
{
    Checks++;
    if (Got != Want) {
        Failures++;
        printf("FAIL: %s (got %ld, want %ld)\n", What, Got, Want);
    }
}

#define EQ(Got, Want, What) Check((long)(Got), (long)(Want), (What))

/* QEMU usb-net's CDC Ethernet configuration (value 1): the communications
   interface 0 with its header, union and Ethernet descriptors and its
   interrupt IN 81h of 16 bytes; the data interface 1, alternate 0 with no
   endpoint and alternate 1 with bulk IN 82h and bulk OUT 02h of 64 bytes. */
static const UCHAR QemuCdc[] = {
    9, 2, 80, 0, 2, 1, 7, 0xC0, 0x32,
    9, 4, 0, 0, 1, 2, 6, 0, 5,
    5, 0x24, 0x00, 0x10, 0x01,
    5, 0x24, 0x06, 0, 1,
    13, 0x24, 0x0F, 3, 0, 0, 0, 0, 0xEA, 0x05, 0, 0, 0,
    7, 5, 0x81, 3, 16, 0, 32,
    9, 4, 1, 0, 0, 0x0A, 0, 0, 0,
    9, 4, 1, 1, 2, 0x0A, 0, 0, 4,
    7, 5, 0x82, 2, 64, 0, 0,
    7, 5, 0x02, 2, 64, 0, 0
};

/* QEMU usb-net's RNDIS configuration (value 2): communications class with
   the ACM subclass and vendor protocol, then a data interface. */
static const UCHAR QemuRndis[] = {
    9, 2, 67, 0, 2, 2, 9, 0xC0, 0x32,
    9, 4, 0, 0, 1, 2, 2, 0xFF, 6,
    5, 0x24, 0x00, 0x10, 0x01,
    5, 0x24, 0x01, 0, 1,
    4, 0x24, 0x02, 0,
    5, 0x24, 0x06, 0, 1,
    7, 5, 0x81, 3, 16, 0, 32,
    9, 4, 1, 0, 2, 0x0A, 0, 0, 4,
    7, 5, 0x82, 2, 64, 0, 0,
    7, 5, 0x02, 2, 64, 0, 0
};

static UCHAR Buf[256];

static int FindIn(const UCHAR *Src, ULONG Len, RDCUTN_FUNC *F)
{
    memcpy(Buf, Src, Len);
    return RdcuTnFindEcm(Buf, Len, F);
}

/* A copy of the CDC configuration with byte At set to Value */
static int FindAltered(ULONG At, UCHAR Value, RDCUTN_FUNC *F)
{
    memcpy(Buf, QemuCdc, sizeof(QemuCdc));
    Buf[At] = Value;
    return RdcuTnFindEcm(Buf, sizeof(QemuCdc), F);
}

static void TestFind(void)
{
    RDCUTN_FUNC f;
    UCHAR big[sizeof(QemuCdc) + 9];

    memset(&f, 0x5A, sizeof(f));
    EQ(FindIn(QemuCdc, sizeof(QemuCdc), &f), RDCUTN_OK, "qemu cdc: found");
    EQ(f.ConfigValue, 1, "qemu cdc: configuration value");
    EQ(f.CommIf, 0, "qemu cdc: communications interface");
    EQ(f.CommEndpoints, 1, "qemu cdc: its endpoints");
    EQ(f.NotifyEp, 0x81, "qemu cdc: notification endpoint");
    EQ(f.NotifyMax, 16, "qemu cdc: notification size");
    EQ(f.DataIf, 1, "qemu cdc: data interface");
    EQ(f.DataIdleEndpoints, 0, "qemu cdc: data alternate 0 endpoints");
    EQ(f.DataAlt, 1, "qemu cdc: data alternate");
    EQ(f.DataEndpoints, 2, "qemu cdc: data alternate endpoints");
    EQ(f.BulkIn, 0x82, "qemu cdc: bulk in");
    EQ(f.BulkOut, 0x02, "qemu cdc: bulk out");
    EQ(f.BulkInMax, 64, "qemu cdc: bulk in size");
    EQ(f.BulkOutMax, 64, "qemu cdc: bulk out size");
    EQ(f.MacString, 3, "qemu cdc: MAC string");
    EQ(f.MaxSegment, 1514, "qemu cdc: maximum segment");

    memset(&f, 0x5A, sizeof(f));
    EQ(FindIn(QemuRndis, sizeof(QemuRndis), &f), RDCUTN_E_NO_ECM, "qemu rndis: not ECM");
    EQ(f.ConfigValue, 0x5A, "qemu rndis: nothing filled");

    /* lengths */
    EQ(RdcuTnFindEcm(QemuCdc, 8, &f), RDCUTN_E_BAD, "short header");
    EQ(RdcuTnFindEcm(QemuCdc, sizeof(QemuCdc) - 1, &f), RDCUTN_E_BAD, "total past the data");
    EQ(FindAltered(2, 79, &f), RDCUTN_E_BAD, "total ends inside a descriptor");
    EQ(FindAltered(2, 8, &f), RDCUTN_E_BAD, "total below the header");
    EQ(FindAltered(9, 1, &f), RDCUTN_E_BAD, "descriptor of length 1");
    EQ(FindAltered(9, 0, &f), RDCUTN_E_BAD, "descriptor of length 0");
    EQ(FindAltered(1, 1, &f), RDCUTN_E_BAD, "not a configuration descriptor");
    EQ(RdcuTnFindEcm(0, 10, &f), RDCUTN_E_BAD, "no data");
    EQ(RdcuTnFindEcm(QemuCdc, sizeof(QemuCdc), 0), RDCUTN_E_BAD, "no answer");
    /* a total shorter than the data: the walk stops at the total */
    memcpy(big, QemuCdc, sizeof(QemuCdc));
    memset(big + sizeof(QemuCdc), 0, 9);
    EQ(RdcuTnFindEcm(big, sizeof(big), &f), RDCUTN_OK, "data past the total ignored");

    /* the communications interface */
    EQ(FindAltered(15, 0x07, &f), RDCUTN_E_NO_ECM, "subclass not Ethernet");
    EQ(FindAltered(14, 0x03, &f), RDCUTN_E_NO_ECM, "class not communications");
    EQ(FindAltered(12, 1, &f), RDCUTN_E_NO_ECM, "communications interface only as alternate 1");
    /* the union */
    EQ(FindAltered(25, 0x07, &f), RDCUTN_E_NO_FUNC, "no union");
    EQ(FindAltered(26, 3, &f), RDCUTN_E_NO_FUNC, "union of another interface");
    EQ(FindAltered(27, 2, &f), RDCUTN_E_NO_DATA, "union names an interface absent");
    /* the Ethernet descriptor */
    EQ(FindAltered(30, 0x0E, &f), RDCUTN_E_NO_FUNC, "no Ethernet descriptor");
    EQ(FindAltered(31, 0, &f), RDCUTN_E_NO_FUNC, "no MAC string");
    EQ(FindAltered(36, 0xDC, &f), RDCUTN_OK, "segment low byte");
    EQ(f.MaxSegment, 0x05DC, "segment read little-endian");
    EQ(FindAltered(28, 12, &f), RDCUTN_E_BAD, "Ethernet descriptor of 12: the chain breaks");
    /* the notification endpoint */
    EQ(FindAltered(44, 2, &f), RDCUTN_E_NO_NOTIFY, "notification endpoint bulk");
    EQ(FindAltered(43, 0x01, &f), RDCUTN_E_NO_NOTIFY, "notification endpoint OUT");
    /* the data interface */
    EQ(FindAltered(53, 0x08, &f), RDCUTN_OK, "data alternate 0 of another class");
    EQ(FindAltered(62, 0x08, &f), RDCUTN_E_NO_DATA, "data alternate 1 of another class");
    EQ(FindAltered(68, 0x02, &f), RDCUTN_E_NO_DATA, "two bulk OUT");
    EQ(FindAltered(69, 3, &f), RDCUTN_E_NO_DATA, "bulk IN as interrupt");
    EQ(FindAltered(70, 0, &f), RDCUTN_E_NO_DATA, "bulk IN of size 0");
    EQ(FindAltered(75, 0x82, &f), RDCUTN_E_NO_DATA, "bulk OUT as IN");
    /* The selected alternate also has an interrupt OUT endpoint. */
    memcpy(big, QemuCdc, sizeof(QemuCdc));
    memcpy(big + sizeof(QemuCdc), QemuCdc + 73, 7);
    big[2] = 87;
    big[61] = 3;
    big[82] = 0x03;
    big[83] = 3;
    EQ(RdcuTnFindEcm(big, 87, &f), RDCUTN_OK, "data alternate with a third endpoint");
    EQ(f.DataEndpoints, 3, "selected alternate declares three endpoints");
    /* a high-speed size with the high-bandwidth bits */
    memcpy(Buf, QemuCdc, sizeof(QemuCdc));
    Buf[70] = 0x00; Buf[71] = 0x1A;
    EQ(RdcuTnFindEcm(Buf, sizeof(QemuCdc), &f), RDCUTN_OK, "bulk IN 0x1A00");
    EQ(f.BulkInMax, 0x0200, "size masked to 11 bits");
}

/* A string descriptor of the twelve characters Text */
static ULONG MakeString(UCHAR *Out, const char *Text)
{
    ULONG n = (ULONG)strlen(Text), i;
    Out[0] = (UCHAR)(2 + 2 * n);
    Out[1] = 3;
    for (i = 0; i < n; i++) {
        Out[2 + 2 * i] = (UCHAR)Text[i];
        Out[3 + 2 * i] = 0;
    }
    return 2 + 2 * n;
}

static void TestMac(void)
{
    UCHAR s[64], mac[6];
    ULONG n;

    n = MakeString(s, "525400123456");
    EQ(RdcuTnParseMac(s, n, mac), 1, "qemu MAC read");
    EQ(mac[0], 0x52, "MAC byte 0");
    EQ(mac[2], 0x00, "MAC byte 2");
    EQ(mac[5], 0x56, "MAC byte 5");
    n = MakeString(s, "02aBcDeF0a1B");
    EQ(RdcuTnParseMac(s, n, mac), 1, "mixed case read");
    EQ(mac[1], 0xAB, "lower and upper case");
    EQ(mac[5], 0x1B, "last byte");
    memset(mac, 0x77, sizeof(mac));
    n = MakeString(s, "01005E000001");
    EQ(RdcuTnParseMac(s, n, mac), 0, "group address refused");
    EQ(mac[0], 0x77, "nothing written when refused");
    n = MakeString(s, "000000000000");
    EQ(RdcuTnParseMac(s, n, mac), 0, "zero address refused");
    n = MakeString(s, "52540012345G");
    EQ(RdcuTnParseMac(s, n, mac), 0, "not hexadecimal");
    n = MakeString(s, "52540012345");
    EQ(RdcuTnParseMac(s, n, mac), 0, "eleven digits");
    n = MakeString(s, "525400123456");
    EQ(RdcuTnParseMac(s, n - 1, mac), 0, "buffer shorter than its length");
    s[1] = 2;
    EQ(RdcuTnParseMac(s, n, mac), 0, "not a string descriptor");
    s[1] = 3;
    s[3] = 1;
    EQ(RdcuTnParseMac(s, n, mac), 0, "a character above 0xFF");
    n = MakeString(s, "5254001234567");
    EQ(RdcuTnParseMac(s, n, mac), 1, "a longer string: its first twelve");
    EQ(RdcuTnParseMac(0, n, mac), 0, "no string");
}

static void TestNotify(void)
{
    RDCUTN_LINK l;
    UCHAR q[8] = { 0xA1, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00 };
    UCHAR sp[16] = { 0xA1, 0x2A, 0, 0, 0, 0, 8, 0, 0x00, 0xE1, 0xF5, 0x05, 0x00, 0xE1, 0xF5, 0x05 };

    memset(&l, 0, sizeof(l));
    EQ(RdcuTnLinkSpeed(&l), 100000, "speed before any: 10 Mbit/s");
    EQ(RdcuTnNotify(q, 8, &l), RDCUTN_N_LINK, "qemu connect");
    EQ(l.Connected, 1, "connected");
    EQ(RdcuTnNotify(q, 8, &l), RDCUTN_N_NONE, "the same again: no change");
    q[2] = 0;
    EQ(RdcuTnNotify(q, 8, &l), RDCUTN_N_LINK, "disconnect");
    EQ(l.Connected, 0, "not connected");
    q[2] = 0; q[3] = 1;
    EQ(RdcuTnNotify(q, 8, &l), RDCUTN_N_LINK, "wValue's high byte counts");
    EQ(l.Connected, 1, "connected by 0100h");
    q[3] = 0;
    q[0] = 0x21;
    EQ(RdcuTnNotify(q, 8, &l), RDCUTN_N_NONE, "not a notification");
    q[0] = 0xA1;
    EQ(RdcuTnNotify(q, 7, &l), RDCUTN_N_NONE, "seven bytes");
    q[1] = 0x01;
    EQ(RdcuTnNotify(q, 8, &l), RDCUTN_N_NONE, "another notification");
    EQ(l.Connected, 1, "left alone");

    EQ(RdcuTnNotify(sp, 16, &l), RDCUTN_N_SPEED, "speed change");
    EQ(l.DownBits, 100000000UL, "downstream 100 Mbit/s");
    EQ(RdcuTnLinkSpeed(&l), 1000000, "in units of 100 bit/s");
    EQ(RdcuTnNotify(sp, 16, &l), RDCUTN_N_NONE, "same speed");
    EQ(RdcuTnNotify(sp, 15, &l), RDCUTN_N_NONE, "speed change short");
    sp[9] = 0xC2;
    sp[6] = 4;
    EQ(RdcuTnNotify(sp, 16, &l), RDCUTN_N_NONE, "a new speed of wLength 4");
    EQ(l.DownBits, 100000000UL, "not taken");
    sp[6] = 8;
    EQ(RdcuTnNotify(sp, 16, &l), RDCUTN_N_SPEED, "the new speed of wLength 8");
    EQ(l.DownBits, 0x05F5C200UL, "taken");
    sp[8] = sp[9] = sp[10] = sp[11] = 0;
    EQ(RdcuTnNotify(sp, 16, &l), RDCUTN_N_NONE, "speed 0 not taken");
    EQ(l.DownBits, 0x05F5C200UL, "kept");
    l.DownBits = 99;
    EQ(RdcuTnLinkSpeed(&l), 100000, "below 100 bit/s: the default");
    EQ(RdcuTnLinkSpeed(0), 100000, "no link: the default");
    EQ(RdcuTnNotify(0, 8, &l), RDCUTN_N_NONE, "no buffer");
}

static void TestFrames(void)
{
    EQ(RdcuTnNeedZlp(1024, 64), 1, "1024 on 64: zero-length packet");
    EQ(RdcuTnNeedZlp(1023, 64), 0, "1023 on 64: none");
    EQ(RdcuTnNeedZlp(64, 64), 1, "one whole packet");
    EQ(RdcuTnNeedZlp(60, 64), 0, "shorter than a packet");
    EQ(RdcuTnNeedZlp(1024, 512), 1, "1024 on 512");
    EQ(RdcuTnNeedZlp(1514, 512), 0, "1514 on 512");
    EQ(RdcuTnNeedZlp(0, 64), 0, "no frame");
    EQ(RdcuTnNeedZlp(64, 0), 0, "no packet size");
    EQ(RdcuTnFrameOk(13, 1514), 0, "13 bytes dropped");
    EQ(RdcuTnFrameOk(14, 1514), 1, "a header alone passed");
    EQ(RdcuTnFrameOk(1514, 1514), 1, "1514 passed");
    EQ(RdcuTnFrameOk(1515, 1514), 0, "1515 dropped");
    EQ(RdcuTnFrameOk(1515, 0), 0, "segment 0 means 1514");
    EQ(RdcuTnFrameOk(1514, 0), 1, "1514 with segment 0");
    EQ(RdcuTnFrameOk(1600, 1600), 1, "a larger segment");
    EQ(RdcuTnFrameOk(600, 500), 0, "a smaller segment");
}

static void TestNotifyLength(void)
{
    EQ(RdcuTnNotifyLength(0), 16, "unknown notification packet size");
    EQ(RdcuTnNotifyLength(8), 16, "two packets for the speed change");
    EQ(RdcuTnNotifyLength(6), 18, "round up the notification to whole packets");
    EQ(RdcuTnNotifyLength(9), 18, "nine byte packets: two");
    EQ(RdcuTnNotifyLength(12), 24, "twelve byte packets: two");
    EQ(RdcuTnNotifyLength(15), 30, "fifteen byte packets: two");
    EQ(RdcuTnNotifyLength(16), 16, "one speed change packet");
    EQ(RdcuTnNotifyLength(17), 17, "one packet just above the minimum");
    EQ(RdcuTnNotifyLength(32), 32, "notification packet larger than its payload");
    EQ(RdcuTnNotifyLength(64), 64, "notification packet fills the buffer");
    EQ(RdcuTnNotifyLength(65), 64, "notification buffer caps the request");
    EQ(RdcuTnNotifyLength(0xFFFF), 64, "largest input still fits the buffer");
}

static void TestRetryStop(void)
{
    static const ULONG gone[] = { 0xC000009DUL, 0xC00002B6UL, 0xC000000EUL, 0xC0000056UL };
    RDCUTN_RETRY r = { 0, 0 };
    ULONG delay, i;

    for (i = 0; i < sizeof(gone) / sizeof(gone[0]); i++) {
        EQ(RdcuTnStatusGone(gone[i], 0), 1, "NT removal status");
        EQ(RdcuTnRetryFailure(&r, gone[i], 0, 0, &delay), RDCUTN_RETRY_STOP, "NT removal stops retry");
        EQ(delay, 0, "NT removal schedules no delay");
    }
    EQ(RdcuTnStatusGone(0, 0xC0007000UL), 1, "USB removal status");
    EQ(RdcuTnRetryFailure(&r, 0, 0xC0007000UL, 0, &delay), RDCUTN_RETRY_STOP, "USB removal stops retry");
    EQ(delay, 0, "USB removal schedules no delay");
    EQ(RdcuTnRetryFailure(&r, 0, 0xC0000004UL, 1, &delay), RDCUTN_RETRY_STOP, "stopping overrides stall");
    EQ(delay, 0, "stopping schedules no delay");
    EQ(r.Rounds, 0, "stop never counts a round");
    EQ(r.Armed, 0, "stop never arms a round");
}

static void TestRetryTransient(void)
{
    RDCUTN_RETRY r = { 0, 0 };
    ULONG delay, i;

    EQ(RdcuTnStatusGone(0xC0000120UL, 0), 0, "NT cancellation alone is retryable");
    EQ(RdcuTnStatusGone(0, 0xC0010000UL), 0, "USB cancellation alone is retryable");
    EQ(RdcuTnRetryFailure(&r, 0xC0000120UL, 0xC0010000UL, 0, &delay), RDCUTN_RETRY_WAIT, "cancellation starts a retry round");
    EQ(delay, 10, "first round delay");
    EQ(r.Rounds, 1, "first round counted");
    EQ(r.Armed, 1, "first round armed");
    RdcuTnRetryFired(&r);
    EQ(r.Armed, 0, "timer opened the next round");
    EQ(r.Rounds, 1, "timer kept the consecutive failure count");
    RdcuTnRetrySuccess(&r);
    EQ(r.Rounds, 0, "success clears a transient failure");

    EQ(RdcuTnRetryFailure(&r, 0, 0xC0000004UL, 0, &delay), RDCUTN_RETRY_WAIT, "first stalled receive arms the timer");
    EQ(delay, 10, "first delay starts over after success");
    for (i = 0; i < 3; i++) {
        delay = 10;
        EQ(RdcuTnRetryFailure(&r, 0, 0xC0000004UL, 0, &delay), RDCUTN_RETRY_JOIN, "other stalled receive joins the round");
        EQ(delay, 0, "joiner schedules no delay");
    }
    EQ(r.Rounds, 1, "four failed receives count as one round");
    EQ(RdcuTnRetryFailure(&r, 0xC0000056UL, 0, 0, &delay), RDCUTN_RETRY_STOP, "removal takes priority over joining");
    EQ(RdcuTnRetryFailure(&r, 0, 0xC0000004UL, 1, &delay), RDCUTN_RETRY_STOP, "shutdown takes priority over joining");
    RdcuTnRetrySuccess(&r);
    EQ(r.Rounds, 0, "success clears the count with a timer pending");
    EQ(r.Armed, 1, "success preserves the pending retry");
    EQ(RdcuTnRetryFailure(&r, 0, 0xC0000004UL, 0, &delay), RDCUTN_RETRY_JOIN, "another receive can still join after success");
    RdcuTnRetryFired(&r);
    EQ(RdcuTnRetryFailure(&r, 0, 0xC0000004UL, 0, &delay), RDCUTN_RETRY_WAIT, "failure after the timer fires arms a new round");
    EQ(delay, 10, "new round starts at the first delay");
}

static void TestRetryBackoff(void)
{
    static const ULONG delays[] = {
        10, 20, 40, 80, 160, 320, 640, 1000,
        1000, 1000, 1000, 1000, 1000, 1000, 1000, 1000
    };
    RDCUTN_RETRY r = { 0, 0 };
    ULONG delay, i;

    EQ(RDCUTN_RETRY_ROUNDS, 16, "retry round limit");
    EQ(RDCUTN_RETRY_HANG_ROUNDS, 4, "hang threshold");
    EQ(RdcuTnHung(&r), 0, "fresh state is not hung");
    for (i = 0; i < sizeof(delays) / sizeof(delays[0]); i++) {
        EQ(RdcuTnRetryFailure(&r, 0, 0xC0000012UL, 0, &delay), RDCUTN_RETRY_WAIT, "babble arms a retry round");
        EQ(delay, delays[i], "retry backoff delay");
        EQ(r.Rounds, i + 1, "one round counted per arm");
        EQ(RdcuTnHung(&r), i >= 3, "hung from the fourth failed round");
        if (i == 15) {
            EQ(RdcuTnRetryFailure(&r, 0, 0xC0000012UL, 0, &delay), RDCUTN_RETRY_JOIN, "other receives can join the last round");
        }
        RdcuTnRetryFired(&r);
    }
    delay = 10;
    EQ(RdcuTnRetryFailure(&r, 0, 0xC0000012UL, 0, &delay), RDCUTN_RETRY_DEAD, "no retry after sixteen rounds");
    EQ(delay, 0, "dead state schedules no delay");
    EQ(r.Rounds, 16, "dead state preserves the exhausted count");
    EQ(r.Armed, 0, "dead state leaves the timer idle");

    /* Reset can also happen while NDIS is waiting for an armed round. */
    r.Rounds = 4;
    r.Armed = 1;
    RdcuTnRetryReset(&r);
    EQ(r.Rounds, 0, "reset clears consecutive failures");
    EQ(r.Armed, 0, "reset clears the pending round");
    EQ(RdcuTnHung(&r), 0, "reset clears the hang");
    EQ(RdcuTnRetryFailure(&r, 0, 0xC0000012UL, 0, &delay), RDCUTN_RETRY_WAIT, "failure after reset can arm a new round");
    EQ(delay, 10, "reset restores the first delay");
}

static void TestResetAttempts(void)
{
    RDCUTN_RESETS r = { 0 };
    int i;

    EQ(RDCUTN_RESET_MAX, 4, "full reset limit");
    for (i = 0; i < 4; i++) {
        EQ(RdcuTnResetGaveUp(&r), 0, "self reset budget remains");
        EQ(RdcuTnResetBegin(&r, 0), 1, "self reset allowed within budget");
        EQ(r.Fails, i + 1, "allowed self reset spends one attempt");
    }
    EQ(RdcuTnResetGaveUp(&r), 1, "four resets spend the budget");
    EQ(RdcuTnResetBegin(&r, 0), 0, "fifth self reset refused");
    EQ(r.Fails, 4, "refused reset spends no attempt");
    EQ(RdcuTnResetBegin(&r, -1), 1, "any nonzero host request can reset at the limit");
    EQ(r.Fails, 5, "allowed host reset also spends an attempt");
    EQ(RdcuTnResetGaveUp(&r), 1, "self reset budget stays spent above the limit");
    EQ(RdcuTnResetBegin(&r, 0), 0, "self reset still refused above the limit");

    r.Fails = 254;
    EQ(RdcuTnResetBegin(&r, 1), 1, "host reset reaches saturation");
    EQ(r.Fails, 255, "reset count reaches 255");
    EQ(RdcuTnResetBegin(&r, 1), 1, "host reset allowed at saturation");
    EQ(r.Fails, 255, "reset count does not wrap");
    RdcuTnResetGood(&r);
    EQ(r.Fails, 0, "good input clears the reset count");
    EQ(RdcuTnResetGaveUp(&r), 0, "good input restores the reset budget");
    EQ(RdcuTnResetBegin(&r, 0), 1, "self reset allowed again after good input");
}

static void TestRetryNoMem(void)
{
    RDCUTN_RETRY r = { 0, 0 };
    ULONG delay = 17;
    int i;

    EQ(RDCUTN_NOMEM_MS, 1000, "allocation retry delay");
    EQ(RdcuTnRetryNoMem(&r, 1, &delay), RDCUTN_RETRY_STOP, "shutdown stops allocation retries");
    EQ(delay, 0, "allocation stop clears the delay");
    EQ(r.Armed, 0, "allocation stop leaves an idle timer idle");
    EQ(r.Rounds, 0, "allocation stop spends no device round");

    for (i = 0; i <= RDCUTN_RETRY_ROUNDS; i++) {
        EQ(RdcuTnRetryNoMem(&r, 0, &delay), RDCUTN_RETRY_WAIT, "allocation failure arms a timer");
        EQ(delay, 1000, "allocation retry always waits one second");
        EQ(r.Rounds, 0, "allocation retry spends no device round");
        RdcuTnRetryFired(&r);
    }
    EQ(RdcuTnHung(&r), 0, "repeated allocation failures cannot cause a hang");

    r.Rounds = RDCUTN_RETRY_ROUNDS;
    EQ(RdcuTnRetryNoMem(&r, 0, &delay), RDCUTN_RETRY_WAIT, "allocation retry works with no device rounds left");
    EQ(r.Armed, 1, "allocation retry leaves the timer armed");
    EQ(r.Rounds, RDCUTN_RETRY_ROUNDS, "allocation wait preserves the exhausted count");
    EQ(RdcuTnRetryNoMem(&r, 0, &delay), RDCUTN_RETRY_JOIN, "allocation failure joins the pending timer");
    EQ(delay, 0, "allocation join clears the delay");
    EQ(r.Armed, 1, "allocation join leaves the timer armed");
    EQ(r.Rounds, RDCUTN_RETRY_ROUNDS, "allocation join preserves the exhausted count");
    delay = 17;
    EQ(RdcuTnRetryNoMem(&r, -1, &delay), RDCUTN_RETRY_STOP, "shutdown takes priority over joining");
    EQ(delay, 0, "allocation stop clears the delay with a pending timer");
    EQ(r.Armed, 1, "allocation stop preserves a pending timer");
    EQ(r.Rounds, RDCUTN_RETRY_ROUNDS, "allocation stop preserves the exhausted count");
}

static void TestNoResponse(void)
{
    EQ(RdcuTnStatusNoResponse(0xC0000001UL, 0xC0000005UL), 1, "USB device did not respond");
    EQ(RdcuTnStatusNoResponse(0, 0xC0000005UL), 1, "USB no response with NT success");
    EQ(RdcuTnStatusNoResponse(0xC0000001UL, 0xC0007000UL), 0, "USB device gone");
    EQ(RdcuTnStatusNoResponse(0xC0000001UL, 0xC0000004UL), 0, "USB stall");
    EQ(RdcuTnStatusNoResponse(0, 0), 0, "successful statuses");
    EQ(RdcuTnStatusNoResponse(0xC0000001UL, 0), 0, "NT failure alone");
    EQ(RdcuTnStatusNoResponse(0xC0000005UL, 0), 0, "same code on the NT edge");
    EQ(RdcuTnStatusNoResponse(0xC000009DUL, 0), 0, "NT device gone alone");
}

static void TestWatch(void)
{
    RDCUTN_WATCH w = { 0, 0, 0 };
    const ULONG maxMs = ~(ULONG)0;

    EQ(RDCUTN_STUCK_MS, 6000, "watchdog cancel threshold");
    EQ(RDCUTN_GIVEUP_MS, 12000, "watchdog give-up threshold");
    EQ(RdcuTnWatch(&w, 0, 12000), RDCUTN_WATCH_NONE, "idle watch ignores elapsed time");
    EQ(w.Ms, 0, "idle watch stays at zero");
    EQ(RdcuTnWatch(&w, 7, 12000), RDCUTN_WATCH_NONE, "first sighting starts a new step");
    EQ(w.Seq, 7, "watch stores the submit sequence");
    EQ(w.Ms, 0, "new step ignores elapsed time");
    EQ(RdcuTnWatch(&w, 7, 5999), RDCUTN_WATCH_NONE, "no cancel before 6000 ms");
    EQ(w.Ms, 5999, "same step accumulates elapsed time");
    EQ(RdcuTnWatch(&w, 7, 1), RDCUTN_WATCH_CANCEL, "cancel at exactly 6000 ms");
    EQ(w.Cancelled, 1, "watch records cancellation");
    EQ(RdcuTnWatch(&w, 7, 5999), RDCUTN_WATCH_NONE, "cancel does not repeat before give-up");
    EQ(w.Ms, 11999, "same step keeps accumulating after cancel");
    EQ(RdcuTnWatch(&w, 7, 1), RDCUTN_WATCH_GIVEUP, "give up at exactly 12000 ms");
    EQ(RdcuTnWatch(&w, 7, 0), RDCUTN_WATCH_GIVEUP, "give-up persists without more time");
    EQ(RdcuTnWatch(&w, 7, 1), RDCUTN_WATCH_GIVEUP, "give-up persists above the threshold");

    EQ(RdcuTnWatch(&w, 8, 12000), RDCUTN_WATCH_NONE, "new sequence clears an overdue step");
    EQ(w.Seq, 8, "watch stores the new sequence");
    EQ(w.Ms, 0, "new sequence starts fresh");
    EQ(w.Cancelled, 0, "new sequence can be cancelled again");
    EQ(RdcuTnWatch(&w, 8, 6000), RDCUTN_WATCH_CANCEL, "new sequence gets its own cancel");
    EQ(RdcuTnWatch(&w, 0, 12000), RDCUTN_WATCH_NONE, "idle clears the pending step");
    EQ(w.Seq, 0, "idle clears the sequence");
    EQ(w.Ms, 0, "idle clears elapsed time");
    EQ(w.Cancelled, 0, "idle clears cancellation");

    EQ(RdcuTnWatch(&w, 9, 0), RDCUTN_WATCH_NONE, "another step starts the watch");
    EQ(RdcuTnWatch(&w, 9, 1), RDCUTN_WATCH_NONE, "watch starts below the thresholds");
    EQ(RdcuTnWatch(&w, 9, maxMs), RDCUTN_WATCH_GIVEUP, "a large tick gives up before cancelling");
    EQ(w.Ms == maxMs, 1, "elapsed time saturates instead of wrapping");
    EQ(w.Cancelled, 0, "give-up does not report a cancel");
    EQ(RdcuTnWatch(&w, 9, 1), RDCUTN_WATCH_GIVEUP, "saturated watch keeps giving up");
    EQ(w.Ms == maxMs, 1, "elapsed time stays saturated");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcutnptBody)
{
    TestFind();
    TestMac();
    TestNotify();
    TestFrames();
    TestNotifyLength();
    TestRetryStop();
    TestRetryTransient();
    TestRetryBackoff();
    TestResetAttempts();
    TestRetryNoMem();
    TestNoResponse();
    TestWatch();
    printf("%lu checks, %lu failures\n", Checks, Failures);
    return Failures == 0 ? 0 : 1;
}
