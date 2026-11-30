/*
 * rdcutnpt.c - host test of the CDC-ECM test miniport's part with no system
 * header (src/test/net/rdcutnet/rdcutnep.c; design record 0039, section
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

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcutnptBody)
{
    TestFind();
    TestMac();
    TestNotify();
    TestFrames();
    printf("%lu checks, %lu failures\n", Checks, Failures);
    return Failures == 0 ? 0 : 1;
}
