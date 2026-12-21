/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcusrtv.c - the vectors of the serial core's pure part and of the bridges'
 * modules (rdcusrac.c, rdcusrch.c, rdcusrft.c, rdcusrfb.c, rdcusrpl.c,
 * rdcusrcp.c, rdcusrcx.c), built with rdcusrtm.c, which lists the four
 * modules, by
 * scripts/test-serial.ps1 as a Win32 console program (design record 0013,
 * section 11). usb-wdm-free's src/serial/usbcom/acmhost.c (commit 8f8ad83) by
 * the range map scripts/arrival-serial/serial-test-ranges.json; "serial.md" is
 * usb-wdm-free's docs/design/serial.md.
 *
 * The descriptors below are written by hand for these tests from the
 * CDC 1.2 layouts; they imitate the shapes named in serial.md 5.2 and 6.1
 * (an Uno R3-like single CDC device, a Pico-like IAD composite, TinyUSB-like
 * dual CDC) and are not copied from any device or other project.
 * Every descriptor walk also runs with its buffer ending exactly at a
 * PAGE_NOACCESS page, so any read past the given length faults the test.
 *
 * Copyright (C) 2026 Yeo Kheng Meng
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "rdcusrac.h"
#include "rdcusrch.h"
#include "rdcusrmd.h"

static int g_fail, g_checks;

#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; \
    printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- guarded buffers ------------------------------------------------ */

static unsigned char *g_page;

static void GuardInit(void)
{
    DWORD old;
    g_page = (unsigned char *)VirtualAlloc(NULL, 2 * 65536, MEM_COMMIT | MEM_RESERVE,
                                           PAGE_READWRITE);
    if (!g_page || !VirtualProtect(g_page + 65536, 65536, PAGE_NOACCESS, &old)) {
        printf("FAIL: guard page setup\n");
        ExitProcess(2);
    }
}

/* Copies data so that it ends at the no-access page. */
static const unsigned char *Guard(const unsigned char *d, unsigned long len)
{
    unsigned char *p = g_page + 65536 - len;
    memcpy(p, d, len);
    return p;
}

static int Find(const unsigned char *d, unsigned long len, unsigned long q,
                AC_FUNC *f, int max)
{
    return AcFindFunctions(Guard(d, len), len, q, f, max);
}

/* ---- descriptor builder ------------------------------------------- */

typedef struct B { unsigned char b[1024]; unsigned long n; } B;

static void Put(B *b, const unsigned char *d, unsigned long n)
{
    memcpy(b->b + b->n, d, n);
    b->n += n;
}
static void Cfg(B *b, unsigned char numIf)
{
    unsigned char d[9] = { 9, 2, 0, 0, 0, 1, 0, 0x80, 50 };
    d[4] = numIf;
    b->n = 0;
    Put(b, d, 9);
}
static void Fix(B *b) { b->b[2] = (unsigned char)b->n; b->b[3] = (unsigned char)(b->n >> 8); }
static void Iad(B *b, unsigned char first, unsigned char count)
{
    unsigned char d[8] = { 8, 0x0B, 0, 0, 2, 2, 0, 0 };
    d[2] = first; d[3] = count;
    Put(b, d, 8);
}
static void If(B *b, unsigned char num, unsigned char alt, unsigned char eps,
               unsigned char cls, unsigned char sub, unsigned char prot)
{
    unsigned char d[9] = { 9, 4, 0, 0, 0, 0, 0, 0, 0 };
    d[2] = num; d[3] = alt; d[4] = eps; d[5] = cls; d[6] = sub; d[7] = prot;
    Put(b, d, 9);
}
static void Ep(B *b, unsigned char addr, unsigned char attr, unsigned short max,
               unsigned char ival)
{
    unsigned char d[7] = { 7, 5, 0, 0, 0, 0, 0 };
    d[2] = addr; d[3] = attr; d[4] = (unsigned char)max;
    d[5] = (unsigned char)(max >> 8); d[6] = ival;
    Put(b, d, 7);
}
static void Header(B *b) { unsigned char d[5] = { 5, 0x24, 0x00, 0x10, 0x01 }; Put(b, d, 5); }
static void CallMgmt(B *b, unsigned char data)
{
    unsigned char d[5] = { 5, 0x24, 0x01, 0x00, 0 };
    d[4] = data;
    Put(b, d, 5);
}
static void Acm(B *b, unsigned char caps) { unsigned char d[4] = { 4, 0x24, 0x02, 0 }; d[3] = caps; Put(b, d, 4); }
static void Union(B *b, unsigned char ctl, unsigned char sub)
{
    unsigned char d[5] = { 5, 0x24, 0x06, 0, 0 };
    d[3] = ctl; d[4] = sub;
    Put(b, d, 5);
}

/* A CDC-ACM pair: comm `c` with notify `nep`, data `c+1` with bulk eps. */
static void Pair(B *b, unsigned char c, unsigned char nep, unsigned char in,
                 unsigned char out)
{
    If(b, c, 0, 1, 2, 2, 1);
    Header(b); CallMgmt(b, (unsigned char)(c + 1)); Acm(b, 0x06);
    Union(b, c, (unsigned char)(c + 1));
    Ep(b, nep, 3, 8, 16);
    If(b, (unsigned char)(c + 1), 0, 2, 0x0A, 0, 0);
    Ep(b, out, 2, 64, 0);
    Ep(b, in, 2, 64, 0);
}

static void TestDescriptors(void)
{
    B b;
    AC_FUNC f[AC_MAX_FUNCS];
    AC_IFACE ifs[16];
    int n;

    /* Uno R3-like: one pair. */
    Cfg(&b, 2); Pair(&b, 0, 0x82, 0x83, 0x04); Fix(&b);
    n = Find(b.b, b.n, 0, f, AC_MAX_FUNCS);
    CHECK(n == 1);
    CHECK(f[0].CommIf == 0 && f[0].DataIf == 1 && f[0].DataAlt == 0);
    CHECK(f[0].NotifyEp == 0x82 && f[0].NotifyMax == 8 && f[0].NotifyInterval == 16);
    CHECK(f[0].BulkIn == 0x83 && f[0].BulkOut == 0x04 && f[0].InMax == 64 && f[0].OutMax == 64);
    CHECK(f[0].Caps == 0x06 && f[0].Flags == AC_F_UNION);
    CHECK(AcListInterfaces(b.b, b.n, ifs, 16) == 2 && ifs[1].Class == 0x0A);

    /* Pico-like composite: IAD, pair, then a vendor reset interface. */
    Cfg(&b, 3); Iad(&b, 0, 2); Pair(&b, 0, 0x81, 0x82, 0x02);
    If(&b, 2, 0, 0, 0xFF, 0, 1); Fix(&b);
    n = Find(b.b, b.n, 0, f, AC_MAX_FUNCS);
    CHECK(n == 1 && f[0].CommIf == 0 && f[0].DataIf == 1);
    CHECK(AcListInterfaces(b.b, b.n, ifs, 16) == 3);

    /* Function PDO view (xHCI98 / usbccgp): only interfaces 2 and 3. */
    Cfg(&b, 2); Pair(&b, 2, 0x83, 0x84, 0x04); Fix(&b);
    n = Find(b.b, b.n, 0, f, AC_MAX_FUNCS);
    CHECK(n == 1 && f[0].CommIf == 2 && f[0].DataIf == 3);

    /* Dual CDC (TinyUSB-like): two ports. */
    Cfg(&b, 4); Iad(&b, 0, 2); Pair(&b, 0, 0x81, 0x82, 0x02);
    Iad(&b, 2, 2); Pair(&b, 2, 0x83, 0x84, 0x04); Fix(&b);
    n = Find(b.b, b.n, 0, f, AC_MAX_FUNCS);
    CHECK(n == 2 && f[0].DataIf == 1 && f[1].CommIf == 2 && f[1].DataIf == 3);
    CHECK(f[1].BulkIn == 0x84 && f[1].BulkOut == 0x04);
    CHECK(Find(b.b, b.n, 0, f, 1) == 1);

    /* Union reversed (names data as control): swap. */
    Cfg(&b, 2);
    If(&b, 0, 0, 1, 2, 2, 1); Header(&b); Acm(&b, 2); Union(&b, 1, 0);
    Ep(&b, 0x81, 3, 16, 10);
    If(&b, 1, 0, 2, 0x0A, 0, 0); Ep(&b, 0x82, 2, 64, 0); Ep(&b, 0x02, 2, 64, 0);
    Fix(&b);
    n = Find(b.b, b.n, 0, f, AC_MAX_FUNCS);
    CHECK(n == 1 && f[0].DataIf == 1 && f[0].Flags == (AC_F_UNION | AC_F_SWAPPED));

    /* No Union: Call Management names interface 2; interface 1 is HID. */
    Cfg(&b, 3);
    If(&b, 0, 0, 1, 2, 2, 1); Header(&b); CallMgmt(&b, 2); Acm(&b, 2);
    Ep(&b, 0x81, 3, 8, 10);
    If(&b, 1, 0, 1, 3, 0, 0); Ep(&b, 0x85, 3, 8, 10);
    If(&b, 2, 0, 2, 0x0A, 0, 0); Ep(&b, 0x82, 2, 64, 0); Ep(&b, 0x02, 2, 64, 0);
    Fix(&b);
    n = Find(b.b, b.n, 0, f, AC_MAX_FUNCS);
    CHECK(n == 1 && f[0].DataIf == 2 && f[0].Flags == AC_F_CALLMGMT);

    /* Neither: the next interface. Data at alt 1 only. */
    Cfg(&b, 2);
    If(&b, 0, 0, 1, 2, 2, 0); Header(&b); Ep(&b, 0x81, 3, 8, 10);
    If(&b, 1, 0, 0, 0x0A, 0, 0);
    If(&b, 1, 1, 2, 0x0A, 0, 0); Ep(&b, 0x82, 2, 512, 0); Ep(&b, 0x01, 2, 512, 0);
    Fix(&b);
    n = Find(b.b, b.n, 0, f, AC_MAX_FUNCS);
    CHECK(n == 1 && f[0].DataIf == 1 && f[0].DataAlt == 1 && f[0].Flags == AC_F_NEXT);
    CHECK(f[0].InMax == 512 && f[0].Caps == 0);

    /* Combined control and data in one interface. */
    Cfg(&b, 1);
    If(&b, 0, 0, 3, 2, 2, 1); Header(&b); Acm(&b, 2);
    Ep(&b, 0x81, 3, 8, 10); Ep(&b, 0x82, 2, 64, 0); Ep(&b, 0x03, 2, 64, 0);
    Fix(&b);
    n = Find(b.b, b.n, 0, f, AC_MAX_FUNCS);
    CHECK(n == 1 && f[0].DataIf == 0 && f[0].Flags == AC_F_COMBINED);
    CHECK(f[0].BulkIn == 0x82 && f[0].BulkOut == 0x03 && f[0].NotifyEp == 0x81);

    /* Union names an interface that is not this one; quirk ignores Union. */
    Cfg(&b, 3);
    If(&b, 0, 0, 1, 2, 2, 1); Header(&b); CallMgmt(&b, 2); Union(&b, 0, 1);
    Ep(&b, 0x81, 3, 8, 10);
    If(&b, 1, 0, 0, 0x0A, 0, 0);
    If(&b, 2, 0, 2, 0x0A, 0, 0); Ep(&b, 0x82, 2, 64, 0); Ep(&b, 0x02, 2, 64, 0);
    Fix(&b);
    n = Find(b.b, b.n, AC_Q_NO_UNION_NORMAL, f, AC_MAX_FUNCS);
    CHECK(n == 1 && f[0].DataIf == 2 && f[0].Flags == AC_F_CALLMGMT);
    /* Without the quirk the Union's interface 1 has no endpoints: combined
       is impossible (no bulk in comm), so the function is dropped. */
    n = Find(b.b, b.n, 0, f, AC_MAX_FUNCS);
    CHECK(n == 0);
    CHECK(Find(b.b, b.n, AC_Q_IGNORE_DEVICE, f, AC_MAX_FUNCS) == 0);

    /* NO_CAP_LINE clears D1. */
    Cfg(&b, 2); Pair(&b, 0, 0x82, 0x83, 0x04); Fix(&b);
    n = Find(b.b, b.n, AC_Q_NO_CAP_LINE, f, AC_MAX_FUNCS);
    CHECK(n == 1 && f[0].Caps == 0x04);

    /* CDC-ECM (subclass 06) is not a serial port. */
    Cfg(&b, 2);
    If(&b, 0, 0, 1, 2, 6, 0); Header(&b); Union(&b, 0, 1); Ep(&b, 0x81, 3, 16, 10);
    If(&b, 1, 0, 0, 0x0A, 0, 0);
    If(&b, 1, 1, 2, 0x0A, 0, 0); Ep(&b, 0x82, 2, 64, 0); Ep(&b, 0x02, 2, 64, 0);
    Fix(&b);
    CHECK(Find(b.b, b.n, 0, f, AC_MAX_FUNCS) == 0);

    /* A vendor's ACM port, protocol FF, with no association: the Nokia 6120
       classic's PC Suite channel (0421:002F), control 02/02/FF at interface
       10 with a Union to data 11 (0A), an interrupt IN and a bulk pair.
       Served: no class line of the INFs names it, so it is here by a user's
       choice (design record 0101). Legacy RNDIS with no association has the
       same descriptors and is kept off by the INFs alone. */
    Cfg(&b, 2);
    If(&b, 10, 0, 1, 2, 2, 0xFF); Header(&b); Union(&b, 10, 11);
    Ep(&b, 0x87, 3, 8, 8);
    If(&b, 11, 0, 2, 0x0A, 0, 0); Ep(&b, 0x88, 2, 64, 0); Ep(&b, 0x09, 2, 64, 0);
    Fix(&b);
    n = Find(b.b, b.n, 0, f, AC_MAX_FUNCS);
    CHECK(n == 1 && f[0].CommIf == 10 && f[0].DataIf == 11 && f[0].Flags == AC_F_UNION);
    CHECK(f[0].BulkIn == 0x88 && f[0].BulkOut == 0x09 && f[0].NotifyEp == 0x87);
    /* RNDIS grouped by its association, E0/01/03 (a phone's tethering) or
       EF/04/01 (RNDIS over Ethernet): control 02/02/FF with the Header, Call
       Management, ACM (no capabilities) and Union an ACM port has, data 0A.
       Not a serial port, alone or combined in one interface. */
    {
        static const unsigned char rndis[2][3] = { { 0xE0, 0x01, 0x03 }, { 0xEF, 0x04, 0x01 } };
        int t;
        for (t = 0; t < 2; t++) {
            unsigned char iad[8] = { 8, 0x0B, 0, 2, 0, 0, 0, 0 };
            iad[4] = rndis[t][0]; iad[5] = rndis[t][1]; iad[6] = rndis[t][2];
            Cfg(&b, 2); Put(&b, iad, 8);
            If(&b, 0, 0, 1, 2, 2, 0xFF); Header(&b); CallMgmt(&b, 1); Acm(&b, 0);
            Union(&b, 0, 1); Ep(&b, 0x81, 3, 8, 32);
            If(&b, 1, 0, 2, 0x0A, 0, 0); Ep(&b, 0x82, 2, 64, 0); Ep(&b, 0x02, 2, 64, 0);
            Fix(&b);
            CHECK(Find(b.b, b.n, 0, f, AC_MAX_FUNCS) == 0);
            iad[3] = 1;
            Cfg(&b, 1); Put(&b, iad, 8);
            If(&b, 0, 0, 3, 2, 2, 0xFF); Header(&b); Acm(&b, 0);
            Ep(&b, 0x81, 3, 8, 10); Ep(&b, 0x82, 2, 64, 0); Ep(&b, 0x03, 2, 64, 0);
            Fix(&b);
            CHECK(Find(b.b, b.n, 0, f, AC_MAX_FUNCS) == 0);
            /* RNDIS first, an ACM port after it: the port alone. */
            iad[3] = 2;
            Cfg(&b, 4); Put(&b, iad, 8);
            If(&b, 0, 0, 1, 2, 2, 0xFF); Header(&b); CallMgmt(&b, 1); Acm(&b, 0);
            Union(&b, 0, 1); Ep(&b, 0x81, 3, 8, 32);
            If(&b, 1, 0, 2, 0x0A, 0, 0); Ep(&b, 0x82, 2, 64, 0); Ep(&b, 0x02, 2, 64, 0);
            Iad(&b, 2, 2); Pair(&b, 2, 0x83, 0x84, 0x04); Fix(&b);
            n = Find(b.b, b.n, 0, f, AC_MAX_FUNCS);
            CHECK(n == 1 && f[0].CommIf == 2 && f[0].DataIf == 3 && f[0].BulkIn == 0x84);
            /* The association covers interfaces 0 and 1 only: a vendor's
               port at 2 and 3 beside it is served. */
            Cfg(&b, 4); Put(&b, iad, 8);
            If(&b, 0, 0, 1, 2, 2, 0xFF); Header(&b); CallMgmt(&b, 1); Acm(&b, 0);
            Union(&b, 0, 1); Ep(&b, 0x81, 3, 8, 32);
            If(&b, 1, 0, 2, 0x0A, 0, 0); Ep(&b, 0x82, 2, 64, 0); Ep(&b, 0x02, 2, 64, 0);
            If(&b, 2, 0, 1, 2, 2, 0xFF); Header(&b); Union(&b, 2, 3); Ep(&b, 0x83, 3, 8, 8);
            If(&b, 3, 0, 2, 0x0A, 0, 0); Ep(&b, 0x84, 2, 64, 0); Ep(&b, 0x04, 2, 64, 0);
            Fix(&b);
            n = Find(b.b, b.n, 0, f, AC_MAX_FUNCS);
            CHECK(n == 1 && f[0].CommIf == 2 && f[0].DataIf == 3);
        }
    }
    /* An ACM association (02/02/00) around a protocol FF port is no RNDIS
       sign: served. */
    Cfg(&b, 2); Iad(&b, 0, 2);
    If(&b, 0, 0, 1, 2, 2, 0xFF); Header(&b); Union(&b, 0, 1); Ep(&b, 0x81, 3, 8, 8);
    If(&b, 1, 0, 2, 0x0A, 0, 0); Ep(&b, 0x82, 2, 64, 0); Ep(&b, 0x02, 2, 64, 0);
    Fix(&b);
    CHECK(Find(b.b, b.n, 0, f, AC_MAX_FUNCS) == 1);
    /* An ACM port first and RNDIS (EF/04/01 at interfaces 2 and 3) after it:
       the port alone. An RNDIS association around an ACM interface of
       protocol 01 (Pair's), and an association of a near class (E0/01/00) around a
       protocol FF one, are no refusal. */
    {
        static const unsigned char after[8] = { 8, 0x0B, 2, 2, 0xEF, 0x04, 0x01, 0 };
        static const unsigned char acm0[8] = { 8, 0x0B, 0, 2, 0xE0, 0x01, 0x03, 0 };
        static const unsigned char nearby[8] = { 8, 0x0B, 0, 2, 0xE0, 0x01, 0x00, 0 };
        Cfg(&b, 4); Iad(&b, 0, 2); Pair(&b, 0, 0x81, 0x82, 0x02);
        Put(&b, after, 8);
        If(&b, 2, 0, 1, 2, 2, 0xFF); Header(&b); CallMgmt(&b, 3); Acm(&b, 0);
        Union(&b, 2, 3); Ep(&b, 0x83, 3, 8, 32);
        If(&b, 3, 0, 2, 0x0A, 0, 0); Ep(&b, 0x84, 2, 64, 0); Ep(&b, 0x04, 2, 64, 0);
        Fix(&b);
        n = Find(b.b, b.n, 0, f, AC_MAX_FUNCS);
        CHECK(n == 1 && f[0].CommIf == 0 && f[0].DataIf == 1);
        Cfg(&b, 2); Put(&b, acm0, 8); Pair(&b, 0, 0x81, 0x82, 0x02); Fix(&b);
        CHECK(Find(b.b, b.n, 0, f, AC_MAX_FUNCS) == 1);
        Cfg(&b, 2); Put(&b, nearby, 8);
        If(&b, 0, 0, 1, 2, 2, 0xFF); Header(&b); Union(&b, 0, 1); Ep(&b, 0x81, 3, 8, 8);
        If(&b, 1, 0, 2, 0x0A, 0, 0); Ep(&b, 0x82, 2, 64, 0); Ep(&b, 0x02, 2, 64, 0);
        Fix(&b);
        CHECK(Find(b.b, b.n, 0, f, AC_MAX_FUNCS) == 1);
    }
    /* An RNDIS association that is not sound refuses nothing: 7 bytes, a
       count of 0, a range past interface 255, or a range naming an
       interface the configuration lacks. The protocol FF port is served. */
    {
        static const unsigned char bad[4][8] = {
            { 7, 0x0B, 0, 2, 0xE0, 0x01, 0x03, 0 },
            { 8, 0x0B, 0, 0, 0xE0, 0x01, 0x03, 0 },
            { 8, 0x0B, 0xFE, 3, 0xEF, 0x04, 0x01, 0 },
            { 8, 0x0B, 0, 3, 0xE0, 0x01, 0x03, 0 } };
        int t;
        for (t = 0; t < 4; t++) {
            unsigned char c0 = (unsigned char)(t == 2 ? 0xFE : 0);
            Cfg(&b, 2); Put(&b, bad[t], bad[t][0]);
            If(&b, c0, 0, 1, 2, 2, 0xFF); Header(&b);
            Union(&b, c0, (unsigned char)(c0 + 1)); Ep(&b, 0x81, 3, 8, 8);
            If(&b, (unsigned char)(c0 + 1), 0, 2, 0x0A, 0, 0); Ep(&b, 0x82, 2, 64, 0);
            Ep(&b, 0x02, 2, 64, 0);
            Fix(&b);
            n = Find(b.b, b.n, 0, f, AC_MAX_FUNCS);
            CHECK(n == 1 && f[0].CommIf == c0 && f[0].DataIf == c0 + 1);
        }
        /* The same sound association, 8 bytes over interfaces 0 and 1 that
           exist, refuses. */
        Cfg(&b, 2); Put(&b, bad[3], 8); b.b[9 + 3] = 2;
        If(&b, 0, 0, 1, 2, 2, 0xFF); Header(&b); Union(&b, 0, 1); Ep(&b, 0x81, 3, 8, 8);
        If(&b, 1, 0, 2, 0x0A, 0, 0); Ep(&b, 0x82, 2, 64, 0); Ep(&b, 0x02, 2, 64, 0);
        Fix(&b);
        CHECK(Find(b.b, b.n, 0, f, AC_MAX_FUNCS) == 0);
        /* A range naming interfaces 0 to 2 where 1, a middle one, is
           absent: served. */
        Cfg(&b, 2); Put(&b, bad[3], 8);
        If(&b, 0, 0, 1, 2, 2, 0xFF); Header(&b); Union(&b, 0, 2); Ep(&b, 0x81, 3, 8, 8);
        If(&b, 2, 0, 2, 0x0A, 0, 0); Ep(&b, 0x82, 2, 64, 0); Ep(&b, 0x02, 2, 64, 0);
        Fix(&b);
        n = Find(b.b, b.n, 0, f, AC_MAX_FUNCS);
        CHECK(n == 1 && f[0].CommIf == 0 && f[0].DataIf == 2);
        /* A sound association ending at interface 255 (FFh, count 1) over a
           combined protocol FF interface FFh: refused. */
        Cfg(&b, 1); Put(&b, bad[3], 8); b.b[9 + 2] = 0xFF; b.b[9 + 3] = 1;
        If(&b, 0xFF, 0, 3, 2, 2, 0xFF); Header(&b);
        Ep(&b, 0x81, 3, 8, 8); Ep(&b, 0x82, 2, 64, 0); Ep(&b, 0x02, 2, 64, 0);
        Fix(&b);
        CHECK(Find(b.b, b.n, 0, f, AC_MAX_FUNCS) == 0);
    }
    /* CDC-NCM (0D) and the RNDIS interface classes E0/01/03 and EF/04/01
       are not ACM. */
    {
        static const unsigned char other[3][3] = {
            { 0x02, 0x0D, 0x00 }, { 0xE0, 0x01, 0x03 }, { 0xEF, 0x04, 0x01 } };
        int t;
        for (t = 0; t < 3; t++) {
            Cfg(&b, 2);
            If(&b, 0, 0, 1, other[t][0], other[t][1], other[t][2]);
            Header(&b); Union(&b, 0, 1); Ep(&b, 0x81, 3, 8, 32);
            If(&b, 1, 0, 2, 0x0A, 0, 0); Ep(&b, 0x82, 2, 64, 0);
            Ep(&b, 0x02, 2, 64, 0);
            Fix(&b);
            CHECK(Find(b.b, b.n, 0, f, AC_MAX_FUNCS) == 0);
        }
    }
    /* ACM under every protocol the INFs name is a port: none (00), the AT
       command sets (01 to 06), an external protocol (FE) with its Command
       Set descriptor (WMC 1.1, 8.1.2.2: 22 bytes, subtype 16h,
       iCommandSet, bcdVersion and a 16-byte UUID). */
    {
        static const unsigned char prot[8] = { 0, 1, 2, 3, 4, 5, 6, 0xFE };
        static const unsigned char cmdset[22] = { 22, 0x24, 0x16, 0, 0x00, 0x01 };
        int t;
        for (t = 0; t < 8; t++) {
            Cfg(&b, 2);
            If(&b, 0, 0, 1, 2, 2, prot[t]); Header(&b); CallMgmt(&b, 1);
            Acm(&b, 0x02); Union(&b, 0, 1);
            if (prot[t] == 0xFE)
                Put(&b, cmdset, 22);
            Ep(&b, 0x81, 3, 8, 16);
            If(&b, 1, 0, 2, 0x0A, 0, 0); Ep(&b, 0x82, 2, 64, 0);
            Ep(&b, 0x02, 2, 64, 0);
            Fix(&b);
            n = Find(b.b, b.n, 0, f, AC_MAX_FUNCS);
            CHECK(n == 1 && f[0].CommIf == 0 && f[0].DataIf == 1 && f[0].Flags == AC_F_UNION);
        }
    }

    /* Malformed. */
    Cfg(&b, 2); Pair(&b, 0, 0x82, 0x83, 0x04); Fix(&b);
    CHECK(Find(b.b, b.n - 1, 0, f, AC_MAX_FUNCS) == -1);     /* total > len */
    b.b[9] = 0;                                                  /* bLength 0 */
    CHECK(Find(b.b, b.n, 0, f, AC_MAX_FUNCS) == -1);
    b.b[9] = 200;                                                /* overruns */
    CHECK(Find(b.b, b.n, 0, f, AC_MAX_FUNCS) == -1);
    CHECK(AcFindFunctions(NULL, 0, 0, f, 1) == -1);
    {
        unsigned char tiny[9] = { 9, 2, 9, 0, 0, 1, 0, 0x80, 50 };
        CHECK(Find(tiny, 9, 0, f, AC_MAX_FUNCS) == 0);
        tiny[2] = 8;
        CHECK(Find(tiny, 9, 0, f, AC_MAX_FUNCS) == -1);
        CHECK(Find(tiny, 8, 0, f, AC_MAX_FUNCS) == -1);
    }
}

/* Random mutations: no fault (guard page), sane results. */
static void TestFuzz(void)
{
    B base;
    unsigned long seed = 12345, i;
    AC_FUNC f[AC_MAX_FUNCS];
    AC_IFACE ifs[64];

    Cfg(&base, 4); Iad(&base, 0, 2); Pair(&base, 0, 0x81, 0x82, 0x02);
    Iad(&base, 2, 2); Pair(&base, 2, 0x83, 0x84, 0x04); Fix(&base);
    for (i = 0; i < 200000; i++) {
        unsigned char m[1024];
        unsigned long len = base.n, k, edits;
        int n, j;
        memcpy(m, base.b, base.n);
        seed = seed * 1103515245 + 12345;
        edits = 1 + (seed >> 16) % 4;
        for (k = 0; k < edits; k++) {
            seed = seed * 1103515245 + 12345;
            m[(seed >> 8) % base.n] = (unsigned char)(seed >> 20);
        }
        seed = seed * 1103515245 + 12345;
        if ((seed >> 16) % 4 == 0)
            len = 1 + (seed >> 4) % base.n;
        n = Find(m, len, 0, f, AC_MAX_FUNCS);
        g_checks++;
        if (n < -1 || n > AC_MAX_FUNCS) { g_fail++; printf("FAIL fuzz count %d\n", n); }
        for (j = 0; j < n; j++) {
            if (!(f[j].BulkIn & 0x80) || (f[j].BulkOut & 0x80) ||
                f[j].InMax == 0 || f[j].OutMax == 0) {
                g_fail++;
                printf("FAIL fuzz endpoints at %lu\n", i);
            }
        }
        (void)AcListInterfaces(Guard(m, len), len, ifs, 64);
    }
}

static void TestLine(void)
{
    AC_U8 lc[7];
    AC_DCB d, r;
    AC_LINE line;
    size_t dcbSize = sizeof(d);

    AcEncodeLineCoding(115200, 0, 0, 8, lc);
    CHECK(lc[0] == 0x00 && lc[1] == 0xC2 && lc[2] == 0x01 && lc[3] == 0x00);
    CHECK(lc[4] == 0 && lc[5] == 0 && lc[6] == 8);
    AcEncodeLineCoding(3000000, 2, 4, 7, lc);
    CHECK(lc[0] == 0xC0 && lc[1] == 0xC6 && lc[2] == 0x2D && lc[4] == 2 && lc[5] == 4 && lc[6] == 7);

    CHECK(AcMapBaud(0xFF10) == 110 && AcMapBaud(0xFF16) == 9600);
    CHECK(AcMapBaud(0xFF1B) == 38400 && AcMapBaud(0xFF1F) == 56000);
    CHECK(AcMapBaud(0xFF23) == 128000 && AcMapBaud(0xFF27) == 256000);
    CHECK(AcMapBaud(0xFF19) == 0 && AcMapBaud(0xFF1A) == 0);
    CHECK(AcMapBaud(1200) == 1200 && AcMapBaud(921600) == 921600 && AcMapBaud(0) == 0);
    CHECK(dcbSize == 48);

    AcDefaultDcb(&d, 4096);
    AcDcbToLine(&d, &line);
    CHECK(line.Rate == 9600 && line.DataBits == 8 && line.Dtr == 1 && line.Rts == 1);
    CHECK(d.XoffLim == 1024 && d.XonChar == 0x11 && d.XoffChar == 0x13);

    r = d;
    r.BaudRate = 0xFF13; r.ByteSize = 7; r.Parity = 2; r.StopBits = 2;
    r.BitMask = AC_fBinary | AC_fDTRDisable;
    CHECK(AcApplyDcb(&d, &r, AC_mBaudRate | AC_mByteSize | AC_mParity | AC_mStopBits | AC_mBitMask) == 0);
    AcDcbToLine(&d, &line);
    CHECK(line.Rate == 1200 && line.DataBits == 7 && line.Parity == 2 && line.StopBits == 2);
    CHECK(line.Dtr == 0 && line.Rts == 1);

    r.BaudRate = 0xFF19;
    CHECK(AcApplyDcb(&d, &r, AC_mBaudRate) == AC_IE_BAUDRATE && d.BaudRate == 0xFF13);
    r.BaudRate = 0;
    CHECK(AcApplyDcb(&d, &r, AC_mBaudRate) == AC_IE_BAUDRATE);
    r.BaudRate = 9600; r.ByteSize = 4;
    CHECK(AcApplyDcb(&d, &r, AC_mBaudRate | AC_mByteSize) == AC_IE_BYTESIZE && d.BaudRate == 0xFF13);
    r.ByteSize = 16;
    CHECK(AcApplyDcb(&d, &r, AC_mByteSize) == 0 && d.ByteSize == 16);
    r.Parity = 5;
    CHECK(AcApplyDcb(&d, &r, AC_mParity) == AC_IE_DEFAULT);
    r.StopBits = 3;
    CHECK(AcApplyDcb(&d, &r, AC_mStopBits) == AC_IE_DEFAULT);
    r.BaudRate = 57600; r.ByteSize = 99;            /* unselected field ignored */
    CHECK(AcApplyDcb(&d, &r, AC_mBaudRate) == 0 && d.BaudRate == 57600 && d.ByteSize == 16);
}

static void TestNotify(void)
{
    AC_U8 n[32] = {
        0xA1, 0x20, 0, 0, 0, 0, 2, 0, 0x03, 0x00,       /* SERIAL_STATE if 0: DCD|DSR */
        0xA1, 0x00, 1, 0, 0, 0, 0, 0,                   /* NETWORK_CONNECTION */
        0xA1, 0x20, 0, 0, 2, 0, 2, 0, 0x08, 0x00        /* SERIAL_STATE if 2 */
    };
    AC_U16 st = 0xFFFF;
    AC_U32 ev = 0, er = 0;
    AC_U8 msr;

    CHECK(AcParseNotify(n, 28, 0, &st) == 1 && st == 0x0003);
    CHECK(AcParseNotify(n, 28, 2, &st) == 1 && st == 0x0008);
    {
        AC_U32 off = 0;
        AC_U8 two[20] = { 0xA1, 0x20, 0, 0, 0, 0, 2, 0, 0x10, 0,
                          0xA1, 0x20, 0, 0, 0, 0, 2, 0, 0x01, 0 };
        CHECK(AcNextNotify(two, 20, &off, 0, &st) == 1 && st == 0x10 && off == 10);
        CHECK(AcNextNotify(two, 20, &off, 0, &st) == 1 && st == 0x01 && off == 20);
        CHECK(AcNextNotify(two, 20, &off, 0, &st) == 0);
        off = 0;
        CHECK(AcNextNotify(two, 19, &off, 0, &st) == 1 && AcNextNotify(two, 19, &off, 0, &st) == 0);
    }
    CHECK(AcParseNotify(n, 9, 0, &st) == 0);             /* truncated */
    CHECK(AcParseNotify(n, 7, 0, &st) == 0);
    n[0] = 0x21;
    CHECK(AcParseNotify(n, 28, 2, &st) == 0);            /* stops at garbage */
    n[0] = 0xA1; n[6] = 0xFF; n[7] = 0xFF;
    CHECK(AcParseNotify(n, 28, 0, &st) == 0);            /* huge wLength */

    msr = AcStateToMsr(0, AC_SS_DCD | AC_SS_DSR, &ev, &er);
    CHECK(msr == (AC_MSR_CTS | AC_MSR_DSR | AC_MSR_DCD | AC_MSR_DDSR | AC_MSR_DDCD));
    CHECK((ev & (AC_EV_DSR | AC_EV_RLSD | AC_EV_DSRS | AC_EV_RLSDS | AC_EV_CTSS)) ==
          (AC_EV_DSR | AC_EV_RLSD | AC_EV_DSRS | AC_EV_RLSDS | AC_EV_CTSS) && er == 0);
    ev = er = 0;
    msr = AcStateToMsr(AC_SS_DCD | AC_SS_DSR, AC_SS_DCD | AC_SS_DSR | AC_SS_RING, &ev, &er);
    CHECK(msr == (AC_MSR_CTS | AC_MSR_DSR | AC_MSR_DCD | AC_MSR_RI) && ev == AC_EV_RING);
    ev = er = 0;
    msr = AcStateToMsr(AC_SS_RING, 0, &ev, &er);
    CHECK(msr == (AC_MSR_CTS | AC_MSR_TERI) && ev == AC_EV_RingTe);
    ev = er = 0;
    msr = AcStateToMsr(0, AC_SS_BREAK | AC_SS_FRAMING | AC_SS_PARITY | AC_SS_OVERRUN, &ev, &er);
    CHECK(msr == AC_MSR_CTS && ev == (AC_EV_BREAK | AC_EV_ERR));
    CHECK(er == (AC_CE_BREAK | AC_CE_FRAME | AC_CE_RXPARITY | AC_CE_OVERRUN));
    CHECK(AcMsrToModemStatus(AC_MSR_CTS | AC_MSR_DCD | AC_MSR_DDCD) == (AC_MS_CTS_ON | AC_MS_RLSD_ON));
    CHECK(AcMsrToModemStatus(AC_MSR_DSR | AC_MSR_RI) == (AC_MS_DSR_ON | AC_MS_RING_ON));
}

typedef struct QS { AC_UPTR addr; AC_U32 size, count, get, put; AC_QUEUE q; AC_U8 buf[16]; } QS;

static void QInit(QS *s, AC_U32 size)
{
    s->addr = (AC_UPTR)s->buf; s->size = size; s->count = s->get = s->put = 0;
    s->q.Addr = &s->addr; s->q.Size = &s->size; s->q.Count = &s->count;
    s->q.Get = &s->get; s->q.Put = &s->put;
}

static void TestQueues(void)
{
    QS rx, tx;
    AC_DCB d, req;
    AC_FLOW fl;
    AC_U32 ev, act, n;
    AC_U8 out[32];
    const AC_U8 data[] = "ABCDEFGHIJ";

    memset(&fl, 0, sizeof(fl));
    AcDefaultDcb(&d, 8);
    QInit(&rx, 8);
    ev = act = 0;
    n = AcRxPut(&rx.q, &d, &fl, data, 10, &ev, &act);
    CHECK(n == 8 && rx.count == 8 && rx.put == 0 && ev == AC_EV_RXCHAR && act == 0);
    n = AcRxGet(&rx.q, &d, &fl, out, 3, &act);
    CHECK(n == 3 && memcmp(out, "ABC", 3) == 0 && rx.count == 5 && rx.get == 3);
    n = AcRxPut(&rx.q, &d, &fl, data + 8, 2, &ev, &act);   /* wraps */
    CHECK(n == 2 && rx.put == 2 && rx.count == 7);
    n = AcRxGet(&rx.q, &d, &fl, out, 32, &act);
    CHECK(n == 7 && memcmp(out, "DEFGHIJ", 7) == 0 && rx.count == 0);
    CHECK(AcQueuePeek(&rx.q, out) == 0);

    /* Event char, null strip. */
    d.EvtChar1 = 'X'; d.BitMask |= AC_fNullStrip;
    ev = 0;
    n = AcRxPut(&rx.q, &d, &fl, (const AC_U8 *)"a\0X", 3, &ev, &act);
    CHECK(n == 3 && rx.count == 2 && (ev & AC_EV_RXFLAG));
    CHECK(AcQueuePeek(&rx.q, out) == 1 && out[0] == 'a');
    AcQueueClear(&rx.q);
    CHECK(rx.count == 0 && rx.get == 0 && rx.put == 0);

    /* Output XON/XOFF: XOFF holds the queue, XON releases and asks for TX. */
    d.BitMask = AC_fBinary | AC_fOutX;
    QInit(&tx, 16);
    CHECK(AcTxPut(&tx.q, (const AC_U8 *)"hello", 5) == 5);
    ev = act = 0;
    n = AcRxPut(&rx.q, &d, &fl, (const AC_U8 *)"\x13z", 2, &ev, &act);
    CHECK(n == 2 && rx.count == 1 && (fl.Status & AC_fXoffHold));
    CHECK(AcTxPull(&tx.q, &fl, out, 32) == 0 && tx.count == 5);
    fl.Immediate = '!'; fl.Status |= AC_fTximmed;
    CHECK(AcTxPull(&tx.q, &fl, out, 32) == 1 && out[0] == '!');   /* immediate ignores hold */
    n = AcRxPut(&rx.q, &d, &fl, (const AC_U8 *)"\x11", 1, &ev, &act);
    CHECK(n == 1 && !(fl.Status & AC_fXoffHold) && (act & AC_RX_KICK_TX));
    n = AcTxPull(&tx.q, &fl, out, 3);
    CHECK(n == 3 && memcmp(out, "hel", 3) == 0);
    CHECK(AcTxPull(&tx.q, &fl, out, 0) == 0);
    n = AcTxPull(&tx.q, &fl, out, 32);
    CHECK(n == 2 && memcmp(out, "lo", 2) == 0 && tx.count == 0);

    QInit(&rx, 1);
    CHECK(AcRxPut(&rx.q, &d, &fl, data, 1, &ev, &act) == 1);
    act = 0;
    CHECK(AcRxPut(&rx.q, &d, &fl, (const AC_U8 *)"z\x11\x13", 3, &ev, &act) == 0);
    CHECK((fl.Status & AC_fXoffHold) && act == 0);
    CHECK(AcRxPut(&rx.q, &d, &fl, (const AC_U8 *)"z\x13\x11", 3, &ev, &act) == 0);
    CHECK(!(fl.Status & AC_fXoffHold) && (act & AC_RX_KICK_TX));

    QInit(&rx, 8);

    /* Input XON/XOFF: XOFF owed when free space < XoffLim, XON when count < XonLim. */
    AcQueueClear(&rx.q);
    memset(&fl, 0, sizeof(fl));
    d.BitMask = AC_fBinary | AC_fInX; d.XoffLim = 3; d.XonLim = 2;
    act = 0;
    AcRxPut(&rx.q, &d, &fl, (const AC_U8 *)"12345", 5, &ev, &act);
    CHECK(!(fl.Status & AC_fXoffSent) && act == 0);           /* 3 free: not < 3 */
    AcRxPut(&rx.q, &d, &fl, (const AC_U8 *)"6", 1, &ev, &act);
    CHECK((fl.Status & AC_fXoffSent) && fl.FlowPending && fl.FlowChar == 0x13 && (act & AC_RX_KICK_TX));
    CHECK(AcTxPut(&tx.q, (const AC_U8 *)"q", 1) == 1);
    fl.Immediate = '!'; fl.Status |= AC_fTximmed;
    n = AcTxPull(&tx.q, &fl, out, 32);
    CHECK(n == 3 && out[0] == 0x13 && out[1] == '!' && out[2] == 'q' && !fl.FlowPending);
    act = 0;
    AcRxGet(&rx.q, &d, &fl, out, 4, &act);                    /* 2 left: not < 2 */
    CHECK((fl.Status & AC_fXoffSent) && act == 0);
    AcRxGet(&rx.q, &d, &fl, out, 1, &act);
    CHECK(!(fl.Status & AC_fXoffSent) && fl.FlowPending && fl.FlowChar == 0x11 && (act & AC_RX_KICK_TX));

    req = d;
    req.XonLim = 9; req.XoffLim = 8;
    CHECK(AcApplyDcbForQueue(&d, &req, AC_mXonLim | AC_mXoffLim, rx.size) == AC_IE_INVALIDPARAM);
    CHECK(d.XonLim == 2 && d.XoffLim == 3);
    req.XonLim = 8; req.XoffLim = 9;
    CHECK(AcApplyDcbForQueue(&d, &req, AC_mXonLim | AC_mXoffLim, rx.size) == AC_IE_INVALIDPARAM);
    req.XoffLim = 8;
    CHECK(AcApplyDcbForQueue(&d, &req, AC_mXonLim | AC_mXoffLim, rx.size) == 0 &&
          d.XonLim == 8 && d.XoffLim == 8);

    /* A bad queue is refused, not written. */
    rx.addr = 0;
    CHECK(AcRxPut(&rx.q, &d, &fl, data, 3, &ev, &act) == 0);
    rx.addr = (AC_UPTR)rx.buf; rx.get = 99;
    CHECK(AcRxGet(&rx.q, &d, &fl, out, 3, &act) == 0 && AcTxPut(&rx.q, data, 1) == 0);
}

static void TestPortNames(void)
{
    AC_PORT_CHOICE choice;
    char s[8];

    CHECK(AcParsePortName("COM3", 5) == 3 && AcParsePortName("com255", 7) == 255);
    CHECK(AcParsePortName("Com12", 6) == 12);
    CHECK(AcParsePortName("COM0", 5) == 0 && AcParsePortName("COM03", 6) == 3);
    CHECK(AcParsePortName("COM256", 7) == 0 && AcParsePortName("LPT1", 5) == 0);
    CHECK(AcParsePortName("COM", 4) == 0 && AcParsePortName("COM1x", 6) == 0);
    CHECK(AcParsePortName("COM1000", 8) == 0);
    CHECK(AcParsePortName("COM0001", 8) == 1);
    CHECK(AcParsePortName("COM00001", 9) == 0);
    CHECK(AcParsePortName("COM000012", 10) == 0);
    CHECK(AcParsePortName("COM3", 4) == 0);
    CHECK(AcParsePortName("COM+3", 6) == 0);
    CHECK(AcFormatPortName(3, s) == 4 && strcmp(s, "COM3") == 0);
    CHECK(AcFormatPortName(42, s) == 5 && strcmp(s, "COM42") == 0);
    CHECK(AcFormatPortName(255, s) == 6 && strcmp(s, "COM255") == 0);
    CHECK(AcFormatPortName(100, s) == 6 && strcmp(s, "COM100") == 0);

    memset(&choice, 0, sizeof(choice));
    choice.Minimum = 3;
    AcNotePortName(&choice, "COM3", 5, 0);     /* modem hardware key */
    AcNotePortName(&choice, "LPT4", 5, 0);
    CHECK(AcChoosePort(&choice) == 4);
    AcNotePortName(&choice, "COM4", 5, 0);     /* first arrival reserved it */
    CHECK(AcChoosePort(&choice) == 5);
    choice.Kept = 2;                          /* kept below the minimum */
    AcNotePortName(&choice, "COM2", 5, 1);     /* stale value of this child */
    CHECK(AcChoosePort(&choice) == 2);
    choice.Kept = 3;
    AcNotePortName(&choice, "COM3", 5, 1);     /* own value and foreign claim */
    CHECK(AcChoosePort(&choice) == 5);
    choice.Kept = 300;
    AcNotePortName(&choice, "COM5", 5, 1);
    CHECK(AcChoosePort(&choice) == 6);
    memset(choice.Foreign, 0xff, sizeof(choice.Foreign));
    CHECK(AcChoosePort(&choice) == 0);
    choice.Foreign[31] &= 0x7f;
    choice.Minimum = 255;
    CHECK(AcChoosePort(&choice) == 255);
    choice.Minimum = 256;
    CHECK(AcChoosePort(&choice) == 0);
    choice.Kept = 255;
    CHECK(AcChoosePort(&choice) == 255);
}

/* ---- chip modules (chipcore.c, design 6.3) ------------------------------ */

/*
 * The expected requests below are written by hand from the facts design
 * 6.3 lists (Linux v6.12 drivers/usb/serial; facts only). The FTDI divisor
 * values are the ones the FTDI divisor rule gives (3 MHz / divisor with
 * eighths; 12 MHz for H parts with bit 17).
 */

static void Dev(AC_U8 d[18], AC_U16 vid, AC_U16 pid, AC_U16 bcdUsb, AC_U16 bcdDev,
                AC_U8 cls, AC_U8 mp0, AC_U8 serial)
{
    memset(d, 0, 18);
    d[0] = 18; d[1] = 1;
    d[2] = (AC_U8)bcdUsb; d[3] = (AC_U8)(bcdUsb >> 8);
    d[4] = cls; d[7] = mp0;
    d[8] = (AC_U8)vid; d[9] = (AC_U8)(vid >> 8);
    d[10] = (AC_U8)pid; d[11] = (AC_U8)(pid >> 8);
    d[12] = (AC_U8)bcdDev; d[13] = (AC_U8)(bcdDev >> 8);
    d[16] = serial;
}

/* AcChipRx with the newest state of the transfer (the tests of one change). */
static AC_U32 Rx1(AC_CHIP *c, AC_U8 *b, AC_U32 n, AC_U16 *st, int *rep)
{
    AC_U16 states[64];
    int ns;
    AC_U32 r = AcChipRx(c, b, n, states, &ns, 64);
    *rep = ns;
    *st = (AC_U16)(ns ? states[ns - 1] : 0);
    return r;
}

/* Runs one step; returns the result and checks nothing. */
static int Step(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *data, AC_U32 *step,
                int ok, const AC_U8 *in, AC_U32 inLen, AC_SETUP *s, AC_U16 *st)
{
    memset(s, 0xCC, sizeof(*s));
    return AcChipStep(c, op, value, data, step, ok, in, inLen, s, st);
}

static int Is(const AC_SETUP *s, AC_U8 type, AC_U8 req, AC_U16 value, AC_U16 index, AC_U16 len)
{
    return s->Type == type && s->Request == req && s->Value == value && s->Index == index &&
           s->Length == len;
}

static void Lc7(AC_U8 lc[8], AC_U32 rate, AC_U8 stop, AC_U8 par, AC_U8 bits)
{
    memset(lc, 0, 8);
    AcEncodeLineCoding(rate, stop, par, bits, lc);
}

static void TestChipIds(void)
{
    CHECK(AcChipFamily(0x0403, 0x6015) == AC_FAM_FTDI);
    CHECK(AcChipFamily(0x0403, 0x6011) == AC_FAM_FTDI);
    CHECK(AcChipFamily(0x0403, 0x6001) == AC_FAM_FTDI);
    CHECK(AcChipFamily(0x067B, 0x2303) == AC_FAM_PL2303);
    CHECK(AcChipFamily(0x067B, 0x23F3) == AC_FAM_PL2303);
    CHECK(AcChipFamily(0x10C4, 0xEA70) == AC_FAM_CP210X);
    CHECK(AcChipFamily(0x10C4, 0xEA71) == AC_FAM_CP210X);
    CHECK(AcChipFamily(0x0403, 0x6006) == AC_FAM_FTDI);
    CHECK(AcChipFamily(0x0403, 0x6048) == AC_FAM_FTDI);
    CHECK(AcChipFamily(0x0403, 0x8372) == AC_FAM_FTDI);
    CHECK(AcChipFamily(0x067B, 0xAAA0) == AC_FAM_PL2303);
    CHECK(AcChipFamily(0x0557, 0x2008) == AC_FAM_PL2303);
    CHECK(AcChipFamily(0x04BB, 0x0A03) == AC_FAM_PL2303);
    CHECK(AcChipFamily(0x0731, 0x0528) == AC_FAM_PL2303);
    CHECK(AcChipFamily(0x05AD, 0x0FBA) == AC_FAM_PL2303);
    CHECK(AcChipFamily(0x10C4, 0xEA61) == AC_FAM_CP210X);
    CHECK(AcChipFamily(0x10C4, 0xEA63) == AC_FAM_CP210X);
    CHECK(AcChipFamily(0x10C4, 0xEA7A) == AC_FAM_CP210X);
    CHECK(AcChipFamily(0x10C4, 0xEA7B) == AC_FAM_CP210X);
    CHECK(AcChipFamily(0x10C4, 0xEA80) == AC_FAM_CDC);
    CHECK(AcChipFamily(0x1A86, 0x7523) == AC_FAM_CH341);
    CHECK(AcChipFamily(0x1A86, 0x5523) == AC_FAM_CH341);
    CHECK(AcChipFamily(0x4348, 0x5523) == AC_FAM_CH341);
    CHECK(AcChipFamily(0x1A86, 0x7524) == AC_FAM_CDC);
    CHECK(AcChipFamily(0x2341, 0x0043) == AC_FAM_CDC);
    CHECK(AcChipFamily(0x0403, 0x6016) == AC_FAM_CDC);
}

static void TestFtdiRevisions(void)
{
    static const AC_U16 high[] = { 0x2800, 0x2900, 0x3000, 0x3100, 0x3200, 0x3300, 0x3600 };
    static const AC_U32 rates[] = { 300, 600, 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200 };
    static const AC_U16 ids[] = { 0x6040, 0x6041, 0x6042, 0x6043, 0x6044, 0x6045, 0x6048 };
    AC_CHIP c;
    AC_SETUP s;
    AC_U8 d[18], lc[8];
    AC_U32 i, step;
    AC_U16 state = 0;

    for (i = 0; i < sizeof(high) / sizeof(high[0]); i++) {
        CHECK(AcChipFamily(0x0403, ids[i]) == AC_FAM_FTDI);
        Dev(d, 0x0403, ids[i], 0x0200, high[i], 0, 64, 0);
        AcChipSetup(&c, AC_FAM_FTDI, d, 0, 512);
        CHECK(c.Channel == 1 && c.Limits.MaxBaud == 12000000);
        AcChipSetup(&c, AC_FAM_FTDI, d, 1, 512);
        Lc7(lc, 115200, 0, 0, 8);
        step = 1;
        CHECK(Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &state) == AC_STEP_SEND);
        CHECK(Is(&s, 0x40, 3, 0xC068, 0x0202, 0));
    }

    Dev(d, 0x0403, 0x8372, 0x0110, 0x0100, 0, 8, 0);
    AcChipSetup(&c, AC_FAM_FTDI, d, 0, 64);
    CHECK(c.Channel == 0 && c.Limits.MinBaud == 300 && c.Limits.MaxBaud == 115200);
    CHECK(c.Limits.DataBits == ((1UL << 7) | (1UL << 8)));
    for (i = 0; i < sizeof(rates) / sizeof(rates[0]); i++) {
        Lc7(lc, rates[i], 0, 0, 7);
        step = 0;
        CHECK(Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &state) == AC_STEP_SEND);
        CHECK(Is(&s, 0x40, 4, 7, 0, 0));
        step = 1;
        CHECK(Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &state) == AC_STEP_SEND);
        CHECK(Is(&s, 0x40, 3, (AC_U16)i, 0, 0));
    }
    CHECK(AcFtdiDivisor(&c, 299) == 0 && AcFtdiDivisor(&c, 115201) == 9);
    CHECK(AcFtdiDivisor(&c, 7200) == 5);
}

static void TestFtdi(void)
{
    AC_CHIP c;
    AC_SETUP s;
    AC_U8 d[18], lc[8], rx[200];
    AC_U32 step, n, i;
    AC_U16 st = 0;
    int r, rep;

    /* Divisors: 3 MHz / (n + eighths), the sub-divisor codes, the two
       special values; the H parts' 12 MHz form with bit 17. */
    CHECK(AcFtdi232bmDivisor(9600, 48000000) == 0x4138);       /* 312.5 */
    CHECK(AcFtdi232bmDivisor(115200, 48000000) == 0x001A);     /* 26 */
    CHECK(AcFtdi232bmDivisor(300, 48000000) == 0x2710);        /* 10000 */
    CHECK(AcFtdi232bmDivisor(3000000, 48000000) == 0);
    CHECK(AcFtdi232bmDivisor(2000000, 48000000) == 1);
    CHECK(AcFtdi232bmDivisor(57600, 48000000) == 0xC034);      /* 52.125 */
    CHECK(AcFtdi232bmDivisor(38400, 48000000) == 0xC04E);      /* 78.125 */
    CHECK(AcFtdi2232hDivisor(115200, 120000000) == 0x2C068);   /* 104.125, 12 MHz */
    CHECK(AcFtdi2232hDivisor(12000000, 120000000) == 0x20000);
    CHECK(AcFtdi232amDivisor(9600, 48000000) == 0x4138);       /* .5 is 0x4000 on the AM */

    /* SIO and AM have no latency timer. */
    Dev(d, 0x0403, 0x8372, 0x0110, 0x0100, 0, 64, 0);
    AcChipSetup(&c, AC_FAM_FTDI, d, 0, 64);
    step = 1;
    CHECK(c.Part == AC_FT_SIO &&
          Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    Dev(d, 0x0403, 0x6001, 0x0110, 0x0200, 0, 64, 0);
    AcChipSetup(&c, AC_FAM_FTDI, d, 0, 64);
    step = 1;
    CHECK(c.Part == AC_FT_AM &&
          Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);

    /* FT-X, one port: channel 1. */
    Dev(d, 0x0403, 0x6015, 0x0200, 0x1000, 0, 64, 3);
    AcChipSetup(&c, AC_FAM_FTDI, d, 0, 64);
    CHECK(c.Part == AC_FT_X && c.Channel == 1);
    CHECK(c.Limits.MaxBaud == 3000000 && c.Limits.MinBaud == 184);
    CHECK(c.Limits.DataBits == ((1UL << 7) | (1UL << 8)) && c.Limits.StopBits == 0x05);
    step = 0;
    CHECK(Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    step = 0;
    r = Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0, 0, 1, 0));
    step = 1;
    CHECK(Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_SEND &&
          Is(&s, 0x40, 9, 4, 1, 0));
    Lc7(lc, 9600, 0, 0, 8);
    step = 0;
    r = Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 4, 0x0008, 1, 0));
    step = 1;
    r = Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 3, 0x4138, 0x0001, 0));
    step = 2;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    Lc7(lc, 19200, 2, 2, 7);                         /* 7E2 */
    step = 0;
    Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 4, 0x1207, 1, 0));
    step = 0;
    r = Step(&c, UCOP_CONTROL, 3, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 1, 0x0303, 1, 0));
    step = 0;
    Step(&c, UCOP_CONTROL, 1, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 1, 0x0301, 1, 0));
    step = 0;
    Step(&c, UCOP_BREAK, 0xFFFF, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 4, 0x5207, 1, 0));            /* 7E2 + break */
    step = 0;
    Step(&c, UCOP_BREAK, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 4, 0x1207, 1, 0));
    /* Flow: one mode for both directions. */
    step = 0;
    Step(&c, UCOP_FLOW, UCIF_FLOW_CTS | UCIF_FLOW_RTS, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 2, 0, 0x0101, 0));
    step = 0;
    Step(&c, UCOP_FLOW, UCIF_FLOW_CTS, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 2, 0, 0x0001, 0));
    step = 1;                                        /* off: the lines again */
    Step(&c, UCOP_FLOW, UCIF_FLOW_CTS, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 1, 0x0301, 1, 0));
    step = 2;
    CHECK(Step(&c, UCOP_FLOW, UCIF_FLOW_CTS, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    step = 0;
    Step(&c, UCOP_FLOW, UCIF_FLOW_CTS | UCIF_FLOW_RTS, NULL, &step, 1, NULL, 0, &s, &st);
    step = 1;                                        /* on: the chip drives RTS */
    CHECK(Step(&c, UCOP_FLOW, 3, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    /* Close: flow off, DTR and RTS low, no break. */
    step = 0;
    Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 2, 0, 1, 0));
    step = 1;
    Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 1, 0x0300, 1, 0));
    step = 2;
    Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 4, 0x1207, 1, 0));
    step = 3;
    CHECK(Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);

    /* FT4232H, third interface: channel 3; the H divisor's high bits. */
    Dev(d, 0x0403, 0x6011, 0x0200, 0x0800, 0, 64, 0);
    AcChipSetup(&c, AC_FAM_FTDI, d, 2, 512);
    CHECK(c.Part == AC_FT_4232H && c.Channel == 3 && c.Limits.MaxBaud == 12000000);
    Lc7(lc, 115200, 0, 0, 8);
    step = 1;
    Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 3, 0xC068, 0x0203, 0));
    Lc7(lc, 300, 0, 0, 8);                           /* below 1200: the 3 MHz form */
    step = 1;
    Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 3, 0x2710, 0x0003, 0));

    /* FT232BM (QEMU's model): channel 0, the divisor's high bits alone. */
    Dev(d, 0x0403, 0x6001, 0x0200, 0x0400, 0, 8, 0);
    AcChipSetup(&c, AC_FAM_FTDI, d, 0, 64);
    CHECK(c.Part == AC_FT_BM && c.Channel == 0);
    Lc7(lc, 38400, 0, 0, 8);
    step = 1;
    Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 3, 0xC04E, 0x0000, 0));
    /* 0x0200 without a serial number: the latency timer decides. */
    Dev(d, 0x0403, 0x6001, 0x0200, 0x0200, 0, 8, 0);
    AcChipSetup(&c, AC_FAM_FTDI, d, 0, 64);
    CHECK(c.Part == AC_FT_AM);
    step = 0;
    CHECK(Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_SEND &&
          Is(&s, 0xC0, 0x0A, 0, 0, 1));
    rx[0] = 16;
    step = 1;
    CHECK(Step(&c, AC_OP_INIT, 0, NULL, &step, 1, rx, 1, &s, &st) == AC_STEP_DONE && c.Part == AC_FT_BM);
    AcChipSetup(&c, AC_FAM_FTDI, d, 0, 64);
    step = 1;
    Step(&c, AC_OP_INIT, 0, NULL, &step, 0, NULL, 0, &s, &st);
    CHECK(c.Part == AC_FT_AM);
    Dev(d, 0x0403, 0x6001, 0x0200, 0x0200, 0, 8, 3);  /* with a serial number: AM */
    AcChipSetup(&c, AC_FAM_FTDI, d, 0, 64);
    step = 0;
    CHECK(Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE && c.Part == AC_FT_AM);

    /* Receive framing: two status bytes per 64-byte packet stripped. */
    Dev(d, 0x0403, 0x6015, 0x0200, 0x1000, 0, 64, 3);
    AcChipSetup(&c, AC_FAM_FTDI, d, 0, 64);
    rx[0] = 0x31; rx[1] = 0x60;                      /* CTS, DSR */
    for (i = 0; i < 62; i++) rx[2 + i] = (AC_U8)('a' + i % 26);
    rx[64] = 0x31; rx[65] = 0x60; rx[66] = 'Z';
    n = Rx1(&c, rx, 67, &st, &rep);
    CHECK(n == 63 && rx[0] == 'a' && rx[61] == (AC_U8)('a' + 61 % 26) && rx[62] == 'Z');
    CHECK(rep && st == AC_SS_DSR);
    rx[0] = 0x31; rx[1] = 0x60; rx[2] = 'q';
    n = Rx1(&c, rx, 3, &st, &rep);
    CHECK(n == 1 && rx[0] == 'q' && !rep);          /* no change */
    rx[0] = 0x01; rx[1] = 0x60;                      /* status only, CTS and DSR off */
    n = Rx1(&c, rx, 2, &st, &rep);
    CHECK(n == 0 && rep && st == AC_SS_NOCTS);
    rx[0] = 0x91; rx[1] = 0x6C; rx[2] = 'x';          /* CTS DCD; parity, framing */
    n = Rx1(&c, rx, 3, &st, &rep);
    CHECK(n == 1 && rep && st == (AC_SS_DCD | AC_SS_PARITY | AC_SS_FRAMING));
    rx[0] = 0x91; rx[1] = 0x72; rx[2] = 0;            /* break with its NUL, overrun */
    n = Rx1(&c, rx, 3, &st, &rep);
    CHECK(n == 1 && rep && st == (AC_SS_DCD | AC_SS_BREAK | AC_SS_OVERRUN));
    rx[0] = 0x91; rx[1] = 0x70; rx[2] = 'y';          /* BI without a NUL: no break */
    n = Rx1(&c, rx, 3, &st, &rep);
    CHECK(n == 1 && !rep);
    rx[0] = 0x91; rx[1] = 0x7E;                       /* errors in a status-only packet */
    n = Rx1(&c, rx, 2, &st, &rep);
    CHECK(n == 0 && !rep);
    rx[0] = 0x91;                                     /* a 1-byte packet is dropped */
    n = Rx1(&c, rx, 1, &st, &rep);
    CHECK(n == 0 && !rep);
    /* A fall and rise of CTS within one transfer: both passed on, in order. */
    {
        AC_U16 states[4];
        int ns;
        rx[0] = 0x91; rx[1] = 0x60; rx[2] = 'a';
        for (i = 3; i < 64; i++) rx[i] = 'b';
        rx[64] = 0x81; rx[65] = 0x60; rx[66] = 'c';             /* CTS off */
        rx[67] = 0x91; rx[68] = 0x60;                             /* the next packet, CTS on */
        n = AcChipRx(&c, rx, 64, states, &ns, 4);
        n = AcChipRx(&c, rx + 64, 3, states, &ns, 4);
        CHECK(ns == 1 && states[0] == (AC_SS_DCD | AC_SS_NOCTS));
        rx[0] = 0x81; rx[1] = 0x60; rx[2] = 'x';
        for (i = 3; i < 64; i++) rx[i] = 'y';
        rx[64] = 0x91; rx[65] = 0x60; rx[66] = 'z';
        rx[67] = 0x81; rx[68] = 0x60; rx[69] = 'w';
        AcChipSetup(&c, AC_FAM_FTDI, d, 0, 64);
        n = AcChipRx(&c, rx, 64 + 3, states, &ns, 4);
        CHECK(ns == 2 && states[0] == (AC_SS_DCD | AC_SS_NOCTS) && states[1] == AC_SS_DCD && n == 63);
        /* More changes than room: the last slot holds the newest. */
        AcChipSetup(&c, AC_FAM_FTDI, d, 0, 3);
        rx[0] = 0x91; rx[1] = 0x60; rx[2] = 'q';
        n = AcChipRx(&c, rx, 3, states, &ns, 1);
        CHECK(ns == 1 && states[0] == AC_SS_DCD && n == 1);
        rx[0] = 0x81; rx[1] = 0x60; rx[2] = 'a'; rx[3] = 0x91; rx[4] = 0x60; rx[5] = 'b';
        rx[6] = 0x81; rx[7] = 0x60; rx[8] = 'c';
        n = AcChipRx(&c, rx, 9, states, &ns, 1);
        CHECK(ns == 1 && states[0] == (AC_SS_DCD | AC_SS_NOCTS) && n == 3);
    }
    /* Stripping alone leaves the state untouched. */
    AcChipSetup(&c, AC_FAM_FTDI, d, 0, 64);
    {
        AC_U16 last = c.LastState;
        AC_U8 fl = c.Flags;
        rx[0] = 0x01; rx[1] = 0x60; rx[2] = 'k'; rx[3] = 'l';
        n = AcChipStrip(&c, rx, 4);
        CHECK(n == 2 && rx[0] == 'k' && rx[1] == 'l' && c.LastState == last && c.Flags == fl);
    }
    /* High Speed: 512-byte packets. */
    AcChipSetup(&c, AC_FAM_FTDI, d, 0, 512);
    memset(rx, 0, sizeof(rx));
    rx[0] = 0x11; rx[1] = 0x60;
    for (i = 2; i < 100; i++) rx[i] = (AC_U8)i;
    n = Rx1(&c, rx, 100, &st, &rep);
    CHECK(n == 98 && rx[0] == 2 && rx[97] == 99);
}

static void TestPl2303Revisions(void)
{
    static const AC_U16 g[] = { 0x0905, 0x1005 };
    AC_CHIP c;
    AC_SETUP s;
    AC_U8 d[18], answer = 0;
    AC_U32 i, step;
    AC_U16 state = 0;

    for (i = 0; i < sizeof(g) / sizeof(g[0]); i++) {
        Dev(d, 0x067B, 0x2303, 0x0200, g[i], 0, 64, 0);
        AcChipSetup(&c, AC_FAM_PL2303, d, 0, 64);
        step = 0;
        CHECK(c.Part == AC_PL_G && c.Limits.MaxBaud == 12000000);
        CHECK(Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &state) == AC_STEP_DONE);
    }

    Dev(d, 0x067B, 0x2303, 0x0200, 0x1234, 0, 64, 0);
    for (i = 0; i < 2; i++) {
        AcChipSetup(&c, AC_FAM_PL2303, d, 0, 64);
        step = 0;
        CHECK(Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &state) == AC_STEP_SEND);
        CHECK(Is(&s, 0xC0, 1, 0x8080, 0, 1));
        step++;
        if (i == 0) {
            CHECK(Step(&c, AC_OP_INIT, 0, NULL, &step, 0, NULL, 0, &s, &state) == AC_STEP_DONE);
            CHECK(c.Part == AC_PL_G && c.Limits.MaxBaud == 12000000);
        } else {
            CHECK(Step(&c, AC_OP_INIT, 0, NULL, &step, 1, &answer, 1, &s, &state) == AC_STEP_SEND);
            CHECK(c.Part == AC_PL_HX && c.Limits.MaxBaud == 6000000);
            CHECK(Is(&s, 0xC0, 1, 0x8484, 0, 1));
            step++;
            CHECK(Step(&c, AC_OP_INIT, 0, NULL, &step, 1, &answer, 1, &s, &state) == AC_STEP_SEND);
            CHECK(Is(&s, 0x40, 1, 0x0404, 0, 0));
        }
    }
}

static void TestPl2303Tb(void)
{
    AC_CHIP c;
    AC_SETUP s;
    AC_U8 d[18], lc[8], answer = 0;
    AC_U32 step = 0;
    AC_U16 state = 0;

    Dev(d, 0x067B, 0x2303, 0x0200, 0x0500, 0, 64, 0);
    AcChipSetup(&c, AC_FAM_PL2303, d, 0, 64);
    CHECK(Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &state) == AC_STEP_SEND);
    CHECK(Is(&s, 0xC0, 1, 0x8080, 0, 1));
    step++;
    CHECK(Step(&c, AC_OP_INIT, 0, NULL, &step, 1, &answer, 1, &s, &state) == AC_STEP_SEND);
    CHECK(c.Part == AC_PL_TB && c.Limits.MaxBaud == 12000000);
    CHECK(Is(&s, 0xC0, 1, 0x8484, 0, 1));
    Lc7(lc, 100000, 0, 0, 8);
    step = 0;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &state) == AC_STEP_SEND);
    CHECK(Is(&s, 0x21, 0x20, 0, 0, 7));
    CHECK(s.Data[0] == 0x80 && s.Data[1] == 0x07 && s.Data[2] == 0x01 && s.Data[3] == 0x80);
}

static void TestCdcFailedBreak(void)
{
    AC_CHIP c;
    AC_SETUP s;
    AC_U32 step = 0;
    AC_U16 state = 0;

    AC_U8 d[18];

    Dev(d, 0x2341, 0x0043, 0x0200, 0, 0, 64, 0);
    AcChipSetup(&c, AC_FAM_CDC, d, 0, 64);
    CHECK(Step(&c, UCOP_BREAK, 0xFFFF, NULL, &step, 1, NULL, 0, &s, &state) == AC_STEP_SEND);
    CHECK(Is(&s, 0x21, 0x23, 0xFFFF, 0, 0));
    step++;
    CHECK(Step(&c, UCOP_BREAK, 0xFFFF, NULL, &step, 0, NULL, 0, &s, &state) == AC_STEP_DONE);
    step = 0;
    CHECK(Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, NULL, 0, &s, &state) == AC_STEP_SEND);
    CHECK(Is(&s, 0x21, 0x22, 0, 0, 0));
}

static void TestPl2303(void)
{
    AC_CHIP c;
    AC_SETUP s;
    AC_U8 d[18], lc[8], in[2], buf[10];
    AC_U32 step, off;
    AC_U16 st = 0;
    int r, i;

    /* HX (USB 1.1, 0x0300): the eleven-step start; wValue register, wIndex value. */
    Dev(d, 0x067B, 0x2303, 0x0110, 0x0300, 0, 64, 0);
    AcChipSetup(&c, AC_FAM_PL2303, d, 0, 64);
    CHECK(c.Part == AC_PL_HX && c.Limits.MaxBaud == 6000000);
    CHECK(c.Limits.StopBits == 0x07 && c.Limits.DataBits == 0x1E0);
    step = 0;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && step == 1 && Is(&s, 0xC0, 0x01, 0x8484, 0, 1));
    {
        /* The whole start sequence (Linux pl2303_startup): reads as
           (0xC0, 0x01, register, 0, 1), writes as (0x40, 0x01, register, value). */
        static const unsigned short seq[11][3] = {
            { 0xC0, 0x8484, 0 }, { 0x40, 0x0404, 0 }, { 0xC0, 0x8484, 0 }, { 0xC0, 0x8383, 0 },
            { 0xC0, 0x8484, 0 }, { 0x40, 0x0404, 1 }, { 0xC0, 0x8484, 0 }, { 0xC0, 0x8383, 0 },
            { 0x40, 0x0000, 1 }, { 0x40, 0x0001, 0 }, { 0x40, 0x0002, 0x44 } };
        for (i = 1; i <= 11; i++) {
            step = (AC_U32)i;
            r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, in, 1, &s, &st);
            CHECK(r == AC_STEP_SEND && step == (AC_U32)i);
            CHECK(Is(&s, (AC_U8)seq[i - 1][0], 0x01, seq[i - 1][1], seq[i - 1][2],
                     (AC_U16)(seq[i - 1][0] == 0xC0 ? 1 : 0)));
        }
    }
    step = 12;
    CHECK(Step(&c, AC_OP_INIT, 0, NULL, &step, 1, in, 1, &s, &st) == AC_STEP_DONE);
    step = 0;
    Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 0x01, 8, 0, 0));
    step = 1;
    Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 0x01, 9, 0, 0));
    /* Line: the CDC layout, a direct rate and a divisor one. */
    Lc7(lc, 9600, 1, 3, 7);
    step = 0;
    Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x21, 0x20, 0, 0, 7) && s.Data[0] == 0x80 && s.Data[1] == 0x25 && s.Data[2] == 0 &&
          s.Data[3] == 0 && s.Data[4] == 1 && s.Data[5] == 3 && s.Data[6] == 7);
    Lc7(lc, 100000, 0, 0, 8);
    step = 0;
    Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
    CHECK(s.Data[0] == 240 && s.Data[1] == 4 && s.Data[2] == 0 && s.Data[3] == 0x80);
    step = 0;
    Step(&c, UCOP_CONTROL, 2, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x21, 0x22, 2, 0, 0));
    step = 0;
    Step(&c, UCOP_BREAK, 0xFFFF, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x21, 0x23, 0xFFFF, 0, 0));
    /* Flow: read register 0 as 0x80, write it back with 0x60. */
    step = 0;
    Step(&c, UCOP_FLOW, UCIF_FLOW_CTS | UCIF_FLOW_RTS, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0xC0, 0x01, 0x80, 0, 1));
    in[0] = 0x01;
    step = 1;
    Step(&c, UCOP_FLOW, UCIF_FLOW_CTS | UCIF_FLOW_RTS, NULL, &step, 1, in, 1, &s, &st);
    CHECK(Is(&s, 0x40, 0x01, 0, 0x61, 0));
    in[0] = 0x61;                                    /* one direction only: off */
    step = 0;
    Step(&c, UCOP_FLOW, UCIF_FLOW_CTS, NULL, &step, 1, NULL, 0, &s, &st);
    step = 1;
    Step(&c, UCOP_FLOW, UCIF_FLOW_CTS, NULL, &step, 1, in, 1, &s, &st);
    CHECK(Is(&s, 0x40, 0x01, 0, 0x01, 0));
    step = 1;                                        /* a failed read writes once */
    CHECK(Step(&c, UCOP_FLOW, UCIF_FLOW_CTS, NULL, &step, 0, NULL, 0, &s, &st) == AC_STEP_SEND &&
          Is(&s, 0x21, 0x22, 2, 0, 0));
    step++;
    CHECK(Step(&c, UCOP_FLOW, UCIF_FLOW_CTS, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    step = 0;
    Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x21, 0x23, 0, 0, 0));
    step = 1;
    Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x21, 0x22, 0, 0, 0));
    step = 2;
    CHECK(Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    CHECK(!AcChipResetsPipes(&c) && !AcChipPolls(&c) && AcChipBreak(&c));
    /* The class requests go to wIndex 0 even when the bulk endpoints are
       on interface 1 (the endpoint hack layout). */
    AcChipSetup(&c, AC_FAM_PL2303, d, 1, 64);
    Lc7(lc, 9600, 0, 0, 8);
    step = 0;
    Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, NULL, 0, &s, &st);
    step = 0;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st) == AC_STEP_SEND &&
          Is(&s, 0x21, 0x20, 0, 0, 7));
    step = 1;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    /* The same line again is not sent (the part loses bytes on a rewrite),
       nor a rate that encodes the same; a new open sends it afresh. */
    step = 0;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    Lc7(lc, 100100, 0, 0, 8);
    step = 0;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st) == AC_STEP_SEND);
    step = 1;
    Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
    Lc7(lc, 100200, 0, 0, 8);
    step = 0;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    Lc7(lc, 100200, 0, 0, 7);
    step = 0;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st) == AC_STEP_SEND);
    step = 1;                                        /* a failed write is not remembered */
    Step(&c, UCOP_LINE_CODING, 0, lc, &step, 0, NULL, 0, &s, &st);
    step = 0;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st) == AC_STEP_SEND);
    step = 0;
    Step(&c, UCOP_CONTROL, 3, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x21, 0x22, 3, 0, 0));
    step = 0;
    Step(&c, UCOP_BREAK, 1, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x21, 0x23, 0xFFFF, 0, 0));
    /* The rate field: every rate the part might be given decodes back
       within 3 % (the divisor's step at the top of its range). */
    {
        AC_U32 r, dec, m, e;
        AC_U8 f[4];
        int bad = 0;
        for (r = 75; r <= 6000000 && !bad; r += r / 97 + 1) {
            AcPl2303Rate(&c, r, f);
            if (!(f[3] & 0x80)) {
                dec = f[0] | ((AC_U32)f[1] << 8) | ((AC_U32)f[2] << 16);
            } else {
                m = f[0] | ((AC_U32)(f[1] & 1) << 8);
                e = (f[1] >> 1) & 7;
                dec = (384000000UL / m) >> (2 * e);
            }
            if (dec * 100 < r * 97 || dec * 100 > r * 103) { bad = 1; printf("  PL2303 rate %lu -> %lu\n", r, dec); }
        }
        CHECK(!bad);
    }
    /* The interrupt transfer's UART state. */
    memset(buf, 0, sizeof(buf));
    buf[0] = 0xA1; buf[1] = 0x20; buf[8] = 0x83;      /* DCD DSR CTS */
    off = 0;
    CHECK(AcChipNotify(&c, buf, 10, &off, &st) == 1 && st == (AC_SS_DCD | AC_SS_DSR));
    CHECK(AcChipNotify(&c, buf, 10, &off, &st) == 0);
    buf[8] = 0x14;                                    /* break, framing; CTS off */
    off = 0;
    CHECK(AcChipNotify(&c, buf, 10, &off, &st) == 1 && st == (AC_SS_BREAK | AC_SS_FRAMING | AC_SS_NOCTS));
    off = 0;
    CHECK(AcChipNotify(&c, buf, 8, &off, &st) == 0);

    /* TA (USB 2.0, 0x0300, register 0x8080 reads): the other divisor form. */
    Dev(d, 0x067B, 0x2303, 0x0200, 0x0300, 0, 64, 0);
    AcChipSetup(&c, AC_FAM_PL2303, d, 0, 64);
    CHECK(c.Part == AC_PL_PROBE);
    step = 0;
    Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(step == 0 && Is(&s, 0xC0, 0x01, 0x8080, 0, 1));
    step = 1;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, in, 1, &s, &st);
    CHECK(c.Part == AC_PL_TA && r == AC_STEP_SEND && Is(&s, 0xC0, 0x01, 0x8484, 0, 1));
    {
        AC_U32 r, dec, m, e;
        AC_U8 f[4];
        int bad = 0;
        for (r = 46; r <= 6000000 && !bad; r += r / 89 + 1) {
            AcPl2303Rate(&c, r, f);
            if (f[3] & 0x80) {
                m = f[0] | ((AC_U32)(f[1] & 7) << 8);
                e = ((f[1] >> 4) & 0x0E) | (f[2] & 1);
                dec = (384000000UL / m) >> e;
                if (dec * 100 < r * 98 || dec * 100 > r * 102) { bad = 1; printf("  TA rate %lu -> %lu\n", r, dec); }
            }
        }
        CHECK(!bad);
    }
    Lc7(lc, 100000, 0, 0, 8);
    step = 0;
    Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
    CHECK(s.Data[0] == 0x80 && s.Data[1] == 0x07 && s.Data[2] == 1 && s.Data[3] == 0x80);
    /* The same part whose 0x8080 read fails is a G (GT). */
    AcChipSetup(&c, AC_FAM_PL2303, d, 0, 64);
    step = 1;
    CHECK(Step(&c, AC_OP_INIT, 0, NULL, &step, 0, NULL, 0, &s, &st) == AC_STEP_DONE && c.Part == AC_PL_G);

    /* G series (GC): no start sequence, requests 0x80/0x81, direct rates. */
    Dev(d, 0x067B, 0x23A3, 0x0200, 0x0100, 0, 64, 0);
    AcChipSetup(&c, AC_FAM_PL2303, d, 0, 64);
    CHECK(c.Part == AC_PL_G && c.Limits.MaxBaud == 12000000);
    step = 0;
    CHECK(Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    step = 0;
    Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 0x80, 7, 3, 0));
    step = 1;
    CHECK(Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    Lc7(lc, 100000, 0, 0, 8);
    step = 0;
    Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
    CHECK(s.Data[0] == 0xA0 && s.Data[1] == 0x86 && s.Data[2] == 0x01 && s.Data[3] == 0);
    step = 0;
    Step(&c, UCOP_FLOW, UCIF_FLOW_CTS | UCIF_FLOW_RTS, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0xC0, 0x81, 0x0A, 0, 1));
    in[0] = 0x1C;
    step = 1;
    Step(&c, UCOP_FLOW, UCIF_FLOW_CTS | UCIF_FLOW_RTS, NULL, &step, 1, in, 1, &s, &st);
    CHECK(Is(&s, 0x40, 0x80, 0x0A, 0x18, 0));

    /* The H (class 02 or an 8-byte EP0): the pipes are reset at open. */
    Dev(d, 0x067B, 0x2303, 0x0110, 0x0202, 0, 8, 0);
    AcChipSetup(&c, AC_FAM_PL2303, d, 0, 64);
    CHECK(c.Part == AC_PL_H && c.Limits.MaxBaud == 1228800 && AcChipResetsPipes(&c));
    step = 11;
    Step(&c, AC_OP_INIT, 0, NULL, &step, 1, in, 1, &s, &st);
    CHECK(Is(&s, 0x40, 0x01, 0x0002, 0x24, 0));
    step = 0;
    CHECK(Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
}

static void TestCp210x(void)
{
    AC_CHIP c;
    AC_SETUP s;
    AC_U8 d[18], lc[8], in[16];
    AC_U32 step;
    AC_U16 st = 0;
    int r;

    Dev(d, 0x10C4, 0xEA70, 0x0200, 0x0100, 0, 64, 0);
    /* CP2105, second interface: 8N1 / N-O-E from 2400 to 921600, no break. */
    AcChipSetup(&c, AC_FAM_CP210X, d, 1, 64);
    step = 0;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0xC0, 0xFF, 0x370B, 1, 1));
    in[0] = AC_CP_2105;
    step = 1;
    CHECK(Step(&c, AC_OP_INIT, 0, NULL, &step, 1, in, 1, &s, &st) == AC_STEP_DONE);
    CHECK(c.Part == AC_CP_2105 && c.Limits.MinBaud == 2400 && c.Limits.MaxBaud == 921600);
    CHECK(c.Limits.DataBits == (1UL << 8) && c.Limits.StopBits == 1 && c.Limits.Parity == 7);
    CHECK(!AcChipBreak(&c) && AcChipPolls(&c));
    CHECK(AcChipRate(&c, 300) == 2400);
    CHECK(AcCheckLine(&c.Limits, 9600, 7, 0, 0) == AC_IE_BYTESIZE);
    CHECK(AcCheckLine(&c.Limits, 9600, 8, 3, 0) == AC_IE_DEFAULT);
    CHECK(AcCheckLine(&c.Limits, 1200, 8, 0, 0) == AC_IE_BAUDRATE);
    CHECK(AcCheckLine(&c.Limits, 115200, 8, 2, 0) == 0);

    /* CP2105, first interface: the actual-rate rule, 5/6 bits to 921600. */
    AcChipSetup(&c, AC_FAM_CP210X, d, 0, 64);
    step = 1;
    Step(&c, AC_OP_INIT, 0, NULL, &step, 1, in, 1, &s, &st);
    CHECK(c.Limits.MaxBaud == 2000000 && c.Limits.Max56Baud == 921600 && AcChipBreak(&c));
    CHECK(AcCheckLine(&c.Limits, 1000000, 6, 0, 0) == AC_IE_BAUDRATE);
    CHECK(AcCheckLine(&c.Limits, 921600, 5, 0, 2) == 0);
    CHECK(AcCheckLine(&c.Limits, 1000000, 8, 0, 0) == 0);
    CHECK(AcCheckLine(&c.Limits, 9600, 8, 0, 1) == AC_IE_DEFAULT);   /* 1.5 refused */
    step = 0;
    r = Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x41, 0x00, 1, 0, 0));
    Lc7(lc, 115200, 2, 1, 7);
    step = 0;
    Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x41, 0x1E, 0, 0, 4) && s.Data[0] == 0xB8 && s.Data[1] == 0xC2 && s.Data[2] == 0x01 &&
          s.Data[3] == 0);                           /* 48 MHz / (2 * 208) = 115384 */
    step = 1;
    Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x41, 0x03, 0x0712, 0, 0));
    step = 0;
    Step(&c, UCOP_CONTROL, 3, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x41, 0x07, 0x0303, 0, 0));
    step = 1;
    CHECK(Step(&c, UCOP_CONTROL, 3, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    step = 0;
    Step(&c, UCOP_BREAK, 0xFFFF, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x41, 0x05, 1, 0, 0));
    /* Flow: the two directions in their own fields of the 16-byte block. */
    memset(in, 0, sizeof(in));
    in[0] = 0x51; in[4] = 0x43;                      /* DTR active + DSR bits; RTS active + auto Tx/Rx */
    step = 0;
    Step(&c, UCOP_FLOW, UCIF_FLOW_CTS, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0xC1, 0x14, 0, 0, 16));
    step = 1;
    Step(&c, UCOP_FLOW, UCIF_FLOW_CTS, NULL, &step, 1, in, 16, &s, &st);
    CHECK(Is(&s, 0x41, 0x13, 0, 0, 16) && s.Data[0] == 0x09 && s.Data[4] == 0x40);
    step = 0;
    Step(&c, UCOP_FLOW, UCIF_FLOW_CTS | UCIF_FLOW_RTS, NULL, &step, 1, NULL, 0, &s, &st);
    step = 1;
    Step(&c, UCOP_FLOW, UCIF_FLOW_CTS | UCIF_FLOW_RTS, NULL, &step, 1, in, 16, &s, &st);
    CHECK(s.Data[0] == 0x09 && s.Data[4] == 0x80);
    step = 0;
    Step(&c, UCOP_FLOW, UCIF_FLOW_RTS, NULL, &step, 1, NULL, 0, &s, &st);
    step = 1;
    Step(&c, UCOP_FLOW, UCIF_FLOW_RTS, NULL, &step, 1, in, 16, &s, &st);
    CHECK(s.Data[0] == 0x01 && s.Data[4] == 0x80);
    /* With RTS in flow mode the control lines go through SET_FLOW. */
    step = 0;
    Step(&c, UCOP_CONTROL, 1, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0xC1, 0x14, 0, 0, 16));
    in[0] = 0x09; in[4] = 0x80;
    step = 1;
    Step(&c, UCOP_CONTROL, 1, NULL, &step, 1, in, 16, &s, &st);
    CHECK(Is(&s, 0x41, 0x13, 0, 0, 16) && s.Data[0] == 0x09 && s.Data[4] == 0x00);   /* RTS low */
    step = 1;
    CHECK(Step(&c, UCOP_CONTROL, 1, NULL, &step, 0, NULL, 0, &s, &st) == AC_STEP_SEND &&
          Is(&s, 0x41, 0x07, 0x0301, 0, 0));
    /* Close: DTR and RTS inactive, no handshake (through the flow block),
       purge, disable; then poll. */
    in[0] = 0x09; in[4] = 0x83;
    step = 0;
    Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0xC1, 0x14, 0, 0, 16));
    step = 1;
    Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, in, 16, &s, &st);
    CHECK(Is(&s, 0x41, 0x13, 0, 0, 16) && s.Data[0] == 0x00 && s.Data[4] == 0x00);
    step = 2;
    Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(step == 2 && Is(&s, 0x41, 0x12, 0x000F, 0, 0));
    step = 1;                                        /* failed GET_FLOW: try SET_MHS first */
    CHECK(Step(&c, AC_OP_CLOSE, 0, NULL, &step, 0, NULL, 0, &s, &st) == AC_STEP_SEND &&
          step == 1 && Is(&s, 0x41, 0x07, 0x0300, 0, 0));
    step = 3;
    Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x41, 0x00, 0, 0, 0));
    step = 4;
    CHECK(Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    step = 0;
    Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, NULL, 0, &s, &st);   /* forgets the last state */
    step = 0;
    Step(&c, AC_OP_POLL, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0xC1, 0x08, 0, 0, 1));
    in[0] = 0xB3;                                    /* DCD DSR CTS, DTR RTS */
    step = 1;
    CHECK(Step(&c, AC_OP_POLL, 0, NULL, &step, 1, in, 1, &s, &st) == AC_STEP_SEND &&
          Is(&s, 0xC1, 0x10, 0, 0, 19));
    step = 2;
    CHECK(Step(&c, AC_OP_POLL, 0, NULL, &step, 0, NULL, 0, &s, &st) == AC_STEP_STATE &&
          st == (AC_SS_DCD | AC_SS_DSR));
    in[0] = 0x40;                                    /* RI, CTS off */
    step = 1;
    CHECK(Step(&c, AC_OP_POLL, 0, NULL, &step, 1, in, 1, &s, &st) == AC_STEP_SEND);
    memset(in, 0, sizeof(in));
    in[0] = 0x11;
    step = 2;
    CHECK(Step(&c, AC_OP_POLL, 0, NULL, &step, 1, in, 4, &s, &st) == AC_STEP_STATE &&
          st == (AC_SS_RING | AC_SS_NOCTS | AC_SS_BREAK | AC_SS_PARITY));
    step = 1;
    CHECK(Step(&c, AC_OP_POLL, 0, NULL, &step, 0, NULL, 0, &s, &st) == AC_STEP_SEND);
    step = 2;
    CHECK(Step(&c, AC_OP_POLL, 0, NULL, &step, 1, in, 3, &s, &st) == AC_STEP_DONE);

    step = 1;
    Step(&c, AC_OP_POLL, 0, NULL, &step, 1, in, 1, &s, &st);
    memset(in, 0, sizeof(in));
    in[0] = 0x08;
    step = 2;
    CHECK(Step(&c, AC_OP_POLL, 0, NULL, &step, 1, in, 19, &s, &st) == AC_STEP_STATE &&
          (st & AC_SS_OVERRUN));

    /* CP2108: the AN205 table below 1 Mbit/s. */
    Dev(d, 0x10C4, 0xEA71, 0x0200, 0x0100, 0, 64, 0);
    AcChipSetup(&c, AC_FAM_CP210X, d, 3, 64);
    in[0] = AC_CP_2108;
    step = 1;
    Step(&c, AC_OP_INIT, 0, NULL, &step, 1, in, 1, &s, &st);
    CHECK(c.Limits.MaxBaud == 2000000 && c.Limits.MinBaud == 300 && c.Limits.Max56Baud == 0);
    CHECK(AcChipRate(&c, 115200) == 115200 && AcChipRate(&c, 117029) == 128000);
    CHECK(AcChipRate(&c, 4801) == 4800 && AcChipRate(&c, 1500000) == 1500000);
    CHECK(AcChipRate(&c, 921599) == 921600 && AcChipRate(&c, 3000000) == 2000000);
    Lc7(lc, 9600, 0, 0, 8);
    step = 1;
    Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x41, 0x03, 0x0800, 3, 0));
    /* A part number that does not read: the general limits. */
    AcChipSetup(&c, AC_FAM_CP210X, d, 0, 64);
    step = 1;
    Step(&c, AC_OP_INIT, 0, NULL, &step, 0, NULL, 0, &s, &st);
    CHECK(c.Part == 0 && c.Limits.MaxBaud == 2000000);
}

static void TestCh341(void)
{
    /* The divisor and prescaler at every standard rate (ch_divisor). */
    static const struct { AC_U32 Rate; AC_U16 Div; } g_Div[] = {
        {      50, 0x1600 }, {      75, 0x6400 }, {     110, 0x2B04 },
        {     134, 0x5104 }, {     150, 0xB200 }, {     200, 0x8B04 },
        {     300, 0xD900 }, {     600, 0x6401 }, {    1200, 0xB201 },
        {    1800, 0xCC01 }, {    2400, 0xD901 }, {    4800, 0x6402 },
        {    7200, 0x9802 }, {    9600, 0xB202 }, {   14400, 0xCC02 },
        {   19200, 0xD902 }, {   28800, 0x3003 }, {   38400, 0x6403 },
        {   57600, 0x9803 }, {  115200, 0xCC03 }, {  128000, 0xD103 },
        {  230400, 0xE603 }, {  256000, 0xD107 }, {  460800, 0xF303 },
        {  500000, 0xF403 }, {  576000, 0xEB07 }, {  921600, 0xF307 },
        { 1000000, 0xFA03 }, { 1500000, 0xFC03 }, { 2000000, 0xFD03 },
        { 3000000, 0xFE03 }
    };
    AC_CHIP c;
    AC_SETUP s;
    AC_U8 d[18], lc[8], in[2], buf[8];
    AC_U32 step, off, i;
    AC_U16 st = 0;
    int r, bits, par, stop;

    for (i = 0; i < sizeof(g_Div) / sizeof(g_Div[0]); i++)
        CHECK(AcCh341Divisor(g_Div[i].Rate) == g_Div[i].Div);
    CHECK(AcCh341Divisor(0) == 0x0100 && AcCh341Divisor(45) == 0x0100);   /* 46 baud */
    CHECK(AcCh341Divisor(4000000) == AcCh341Divisor(3000000));

    /* CH340, version 0x30: the version, the serial init, 9600 8N1, both
       lines off; every step's request and wValue. */
    Dev(d, 0x1A86, 0x7523, 0x0110, 0x0100, 0, 64, 0);
    AcChipSetup(&c, AC_FAM_CH341, d, 0, 64);
    CHECK(c.Part == 0 && c.Limits.MinBaud == 46 && c.Limits.MaxBaud == 3000000);
    CHECK(c.Limits.DataBits == DB_5_TO_8 && c.Limits.StopBits == (SB_1 | SB_2) &&
          c.Limits.Parity == PAR_ALL);
    step = 0;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && step == 0 && Is(&s, 0xC0, 0x5F, 0, 0, 2));
    in[0] = 0x30; in[1] = 0;
    step = 1;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, in, 2, &s, &st);
    CHECK(c.Part == 0x30 && r == AC_STEP_SEND && Is(&s, 0xC0, 0x95, 0x0005, 0, 2));
    step = 2;                                         /* the BREAK register answered */
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, in, 2, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0xA1, 0, 0, 0) && !(c.Flags & AC_CF_CHLIMIT));
    step = 3;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0x9A, 0x1312, 0xB282, 0));
    step = 4;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0x9A, 0x2518, 0xC3, 0));
    step = 5;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0xA4, 0xFFFF, 0, 0));
    step = 6;
    CHECK(Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    CHECK(!AcChipPolls(&c) && !AcChipResetsPipes(&c) && AcChipFlowCaps(&c) == 0 && AcChipBreak(&c));

    /* Each open configures the part again, less the version read. */
    step = 0;
    r = Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0xA1, 0, 0, 0));
    step = 1;
    r = Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0x9A, 0x1312, 0xB282, 0));
    step = 2;
    r = Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0x9A, 0x2518, 0xC3, 0));
    step = 3;
    r = Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0xA4, 0xFFFF, 0, 0));
    step = 4;                                         /* the modem lines read */
    r = Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0xC0, 0x95, 0x0706, 0, 2));
    in[0] = 0xF5; in[1] = 0xEE;                       /* CTS off, DSR and DCD on, RI off */
    st = 0;
    step = 5;
    r = Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, in, 2, &s, &st);
    CHECK(r == (AC_STEP_DONE | AC_STEP_STATE) && st == (AC_SS_NOCTS | AC_SS_DSR | AC_SS_DCD));
    step = 5;                                         /* a failed or short read: no state */
    CHECK(Step(&c, AC_OP_OPEN, 0, NULL, &step, 0, in, 2, &s, &st) == AC_STEP_DONE);
    step = 5;
    CHECK(Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, in, 1, &s, &st) == AC_STEP_DONE);

    /* The line coding's rate and LCR: 5 to 8 data bits, every parity, 1
       and 2 stop bits. */
    Lc7(lc, 115200, 0, 0, 8);
    step = 0;
    r = Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0x9A, 0x1312, 0xCC83, 0));
    for (bits = 5; bits <= 8; bits++) {
        for (par = 0; par <= 4; par++) {
            for (stop = 0; stop <= 2; stop += 2) {
                AC_U8 want = 0xC0;               /* receive and transmit on */
                if (bits == 6) want |= 0x01;
                else if (bits == 7) want |= 0x02;
                else if (bits == 8) want |= 0x03;
                if (par != 0) {
                    want |= 0x08;
                    if (par == 2 || par == 4) want |= 0x10;
                    if (par == 3 || par == 4) want |= 0x20;
                }
                if (stop == 2) want |= 0x04;
                Lc7(lc, 9600, (AC_U8)stop, (AC_U8)par, (AC_U8)bits);
                step = 0;
                Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
                CHECK(Is(&s, 0x40, 0x9A, 0x1312, 0xB282, 0));
                step = 1;
                r = Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
                CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0x9A, 0x2518, want, 0));
                step = 2;
                CHECK(Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
            }
        }
    }

    /* Break: read LCR and BREAK, clear BREAK and the transmitter, write
       both; off sets them again. A failed read writes nothing. */
    in[0] = 0xC3; in[1] = 0x40;
    step = 0;
    r = Step(&c, UCOP_BREAK, 0xFFFF, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0xC0, 0x95, 0x1805, 0, 2));
    step = 1;
    r = Step(&c, UCOP_BREAK, 0xFFFF, NULL, &step, 1, in, 2, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0x9A, 0x1805, 0x00C2, 0));
    in[0] = 0xC2; in[1] = 0x00;
    step = 0;
    Step(&c, UCOP_BREAK, 0, NULL, &step, 1, NULL, 0, &s, &st);
    step = 1;
    r = Step(&c, UCOP_BREAK, 0, NULL, &step, 1, in, 2, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0x9A, 0x1805, 0x40C3, 0));
    step = 1;
    CHECK(Step(&c, UCOP_BREAK, 0xFFFF, NULL, &step, 0, NULL, 0, &s, &st) == AC_STEP_DONE);

    /* Close: DTR and RTS off, then BREAK and the transmitter released from
       what the read gives (a break left on: 0x00 and 0x83). A failed or
       short read writes nothing. */
    step = 0;
    r = Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0xA4, 0xFFFF, 0, 0));
    step = 1;
    r = Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0xC0, 0x95, 0x1805, 0, 2));
    in[0] = 0x00; in[1] = 0x83;
    step = 2;
    r = Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, in, 2, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0x9A, 0x1805, 0xC301, 0));
    in[0] = 0xC2; in[1] = 0x00;
    step = 2;
    r = Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, in, 2, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0x9A, 0x1805, 0x40C3, 0));
    step = 3;
    CHECK(Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    step = 2;
    CHECK(Step(&c, AC_OP_CLOSE, 0, NULL, &step, 0, NULL, 0, &s, &st) == AC_STEP_DONE);
    step = 2;
    CHECK(Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, in, 1, &s, &st) == AC_STEP_DONE);

    /* DTR and RTS, active low. */
    step = 0;
    Step(&c, UCOP_CONTROL, 3, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 0xA4, 0xFF9F, 0, 0));
    step = 0;
    Step(&c, UCOP_CONTROL, 1, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 0xA4, 0xFFDF, 0, 0));
    step = 0;
    Step(&c, UCOP_CONTROL, 2, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 0xA4, 0xFFBF, 0, 0));
    step = 0;
    Step(&c, UCOP_CONTROL, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 0xA4, 0xFFFF, 0, 0));

    /* The status packet's byte 2, the modem lines inverted. */
    buf[0] = 0xC0; buf[1] = 0; buf[2] = 0xF3; buf[3] = 0;
    off = 0;
    CHECK(AcChipNotify(&c, buf, 4, &off, &st) == 1 &&
          st == (AC_SS_NOCTS | AC_SS_RING | AC_SS_DCD));
    CHECK(AcChipNotify(&c, buf, 4, &off, &st) == 0);
    buf[2] = 0xFC;                                    /* CTS and DSR on */
    off = 0;
    CHECK(AcChipNotify(&c, buf, 4, &off, &st) == 1 && st == AC_SS_DSR);
    off = 0;
    CHECK(AcChipNotify(&c, buf, 3, &off, &st) == 0);

    /* Version 0x28: bit 7 of the divisor is set, the line control is not. */
    Dev(d, 0x1A86, 0x7523, 0x0110, 0x0100, 0, 64, 0);
    AcChipSetup(&c, AC_FAM_CH341, d, 0, 64);
    in[0] = 0x28; in[1] = 0;
    step = 0;
    Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st);
    step = 1;
    Step(&c, AC_OP_INIT, 0, NULL, &step, 1, in, 2, &s, &st);
    CHECK(c.Part == 0x28 && c.Limits.DataBits == DB(8) && c.Limits.StopBits == SB_1 &&
          c.Limits.Parity == 0x01);
    CHECK(AcCheckLine(&c.Limits, 9600, 8, 0, 0) == 0);
    CHECK(AcCheckLine(&c.Limits, 9600, 7, 0, 0) == AC_IE_BYTESIZE);
    CHECK(AcCheckLine(&c.Limits, 9600, 8, 1, 0) == AC_IE_DEFAULT);
    step = 2;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, in, 2, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0xA1, 0, 0, 0));
    step = 3;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0x9A, 0x1312, 0xB282, 0));
    step = 4;                                         /* no LCR: the modem control */
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0xA4, 0xFFFF, 0, 0));
    step = 5;
    CHECK(Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    Lc7(lc, 9600, 0, 0, 8);
    step = 0;
    Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
    step = 1;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);

    /* Version 0x27: no bit 7 either. */
    in[0] = 0x27;
    step = 1;
    Step(&c, AC_OP_INIT, 0, NULL, &step, 1, in, 2, &s, &st);
    CHECK(c.Part == 0x27 && c.Limits.DataBits == DB(8));
    step = 3;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0x9A, 0x1312, 0xB202, 0));

    /* A restricted part: its BREAK register read stalls (Linux's
       ch341_detect_quirks). No BREAK is offered, and below prescaler 3 the
       divisor takes no factor: 110, 134 and 200 baud, 0x2B04, 0x5104 and
       0x8B04 on a part that reads, are 0x9500, 0xA900 and 0xC500; rates at
       prescaler 3 are as before. */
    Dev(d, 0x1A86, 0x7523, 0x0110, 0x0100, 0, 64, 0);
    AcChipSetup(&c, AC_FAM_CH341, d, 0, 64);
    in[0] = 0x31; in[1] = 0;
    step = 1;
    Step(&c, AC_OP_INIT, 0, NULL, &step, 1, in, 2, &s, &st);
    step = 2;
    c.Stalled = 1;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 0, NULL, 0, &s, &st);
    c.Stalled = 0;
    CHECK(r == AC_STEP_SEND && step == 2 && Is(&s, 0x40, 0xA1, 0, 0, 0) &&
          (c.Flags & AC_CF_CHLIMIT));
    CHECK(AcChipBreak(&c));
    CHECK(AcCh341DivisorLimited(110) == 0x9500 && AcCh341DivisorLimited(134) == 0xA900 &&
          AcCh341DivisorLimited(200) == 0xC500);
    CHECK(AcCh341DivisorLimited(9600) == AcCh341Divisor(9600) &&
          AcCh341DivisorLimited(115200) == AcCh341Divisor(115200) &&
          AcCh341DivisorLimited(1000000) == AcCh341Divisor(1000000));
    Lc7(lc, 110, 0, 0, 8);
    step = 0;
    r = Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0x9A, 0x1312, 0x9580, 0));
    /* the restriction kept across an open, and a part that reads again clears it */
    step = 1;
    Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x40, 0x9A, 0x1312, 0xB282, 0) && (c.Flags & AC_CF_CHLIMIT));
    step = 2;
    Step(&c, AC_OP_INIT, 0, NULL, &step, 1, in, 2, &s, &st);
    CHECK(AcChipBreak(&c));

    CHECK(!(c.Flags & AC_CF_CHLIMIT));

    /* A version read that fails or comes back short is asked again, three
       times in all; then the part is not set up (the port is not started),
       never taken for version 0. One that answers the second time goes on. */
    Dev(d, 0x1A86, 0x7523, 0x0110, 0x0100, 0, 64, 0);
    AcChipSetup(&c, AC_FAM_CH341, d, 0, 64);
    step = 0;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0xC0, 0x5F, 0, 0, 2));
    step = 1;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 0, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && step == 0 && Is(&s, 0xC0, 0x5F, 0, 0, 2));
    step = 1;
    in[0] = 0x30;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, in, 1, &s, &st);
    CHECK(r == AC_STEP_SEND && step == 0 && Is(&s, 0xC0, 0x5F, 0, 0, 2));
    step = 1;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 0, NULL, 0, &s, &st);
    CHECK(r == (AC_STEP_DONE | AC_STEP_FAIL) && c.Part == 0);
    step = 0;
    Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st);
    step = 1;
    Step(&c, AC_OP_INIT, 0, NULL, &step, 0, NULL, 0, &s, &st);
    step = 1;
    in[0] = 0x31; in[1] = 0;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, in, 2, &s, &st);
    CHECK(r == AC_STEP_SEND && c.Part == 0x31 && Is(&s, 0xC0, 0x95, 0x0005, 0, 2));

    /* A failed NUL write still restores the working divisor. */
    c.Flags |= AC_CF_CHLIMIT;
    Lc7(lc, 110, 0, 0, 8);
    step = 2;
    r = Step(&c, UCOP_BREAK, 0xFFFF, lc, &step, 0, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && step == 3 &&
          Is(&s, 0x40, 0x9A, 0x1312, (AC_U16)(AcCh341DivisorLimited(110) | 0x80), 0));

    /* Only a STALL of the BREAK read marks a restricted part. One that fails
       otherwise (a timeout) or comes back short is read again, three times in
       all, then the part is not set up; two bytes clear the restriction. */
    c.Flags |= AC_CF_CHLIMIT;
    step = 2;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 0, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && step == 1 && Is(&s, 0xC0, 0x95, 0x0005, 0, 2) &&
          (c.Flags & AC_CF_CHLIMIT));
    step = 2;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, in, 1, &s, &st);
    CHECK(r == AC_STEP_SEND && step == 1 && Is(&s, 0xC0, 0x95, 0x0005, 0, 2));
    step = 2;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 0, NULL, 0, &s, &st);
    CHECK(r == (AC_STEP_DONE | AC_STEP_FAIL));
    step = 0;
    Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st);
    step = 1;
    Step(&c, AC_OP_INIT, 0, NULL, &step, 1, in, 2, &s, &st);
    step = 2;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, in, 1, &s, &st);
    CHECK(r == AC_STEP_SEND && step == 1 && (c.Flags & AC_CF_CHLIMIT));
    step = 2;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, in, 2, &s, &st);
    CHECK(r == AC_STEP_SEND && step == 2 && Is(&s, 0x40, 0xA1, 0, 0, 0) &&
          !(c.Flags & AC_CF_CHLIMIT));

    /* A configuration write that fails is sent again, three times in all.
       At the init the part is then not set up; a line coding stops at a
       divisor that still fails, its line control not sent; an open stops
       at the write that still fails. */
    step = 3;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 0, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && step == 2 && Is(&s, 0x40, 0xA1, 0, 0, 0));
    step = 3;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && step == 3 && Is(&s, 0x40, 0x9A, 0x1312, 0xB282, 0));
    step = 4;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 0, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && step == 3 && Is(&s, 0x40, 0x9A, 0x1312, 0xB282, 0));
    step = 4;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 0, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && step == 3);
    step = 4;
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 0, NULL, 0, &s, &st);
    CHECK(r == (AC_STEP_DONE | AC_STEP_FAIL));
    step = 6;                                         /* the modem write, the last */
    r = Step(&c, AC_OP_INIT, 0, NULL, &step, 0, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && step == 5 && Is(&s, 0x40, 0xA4, 0xFFFF, 0, 0));
    step = 6;
    CHECK(Step(&c, AC_OP_INIT, 0, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);

    Lc7(lc, 115200, 0, 0, 8);
    step = 0;
    r = Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0x9A, 0x1312, 0xCC83, 0));
    step = 1;
    r = Step(&c, UCOP_LINE_CODING, 0, lc, &step, 0, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && step == 0 && Is(&s, 0x40, 0x9A, 0x1312, 0xCC83, 0));
    step = 1;
    r = Step(&c, UCOP_LINE_CODING, 0, lc, &step, 0, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && step == 0);
    step = 1;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, lc, &step, 0, NULL, 0, &s, &st) == AC_STEP_DONE);
    step = 0;
    Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
    step = 1;
    r = Step(&c, UCOP_LINE_CODING, 0, lc, &step, 0, NULL, 0, &s, &st);
    step = 1;
    r = Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && step == 1 && Is(&s, 0x40, 0x9A, 0x2518, 0xC3, 0));
    step = 2;
    r = Step(&c, UCOP_LINE_CODING, 0, lc, &step, 0, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && step == 1 && Is(&s, 0x40, 0x9A, 0x2518, 0xC3, 0));
    step = 2;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);

    step = 0;
    r = Step(&c, AC_OP_OPEN, 0, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && Is(&s, 0x40, 0xA1, 0, 0, 0));
    step = 1;
    r = Step(&c, AC_OP_OPEN, 0, NULL, &step, 0, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && step == 0 && Is(&s, 0x40, 0xA1, 0, 0, 0));
    step = 1;
    r = Step(&c, AC_OP_OPEN, 0, NULL, &step, 0, NULL, 0, &s, &st);
    CHECK(r == AC_STEP_SEND && step == 0);
    step = 1;
    CHECK(Step(&c, AC_OP_OPEN, 0, NULL, &step, 0, NULL, 0, &s, &st) == AC_STEP_DONE);
}

static void TestCdcSteps(void)
{
    AC_CHIP c;
    AC_SETUP s;
    AC_U8 d[18], lc[8], buf[16];
    AC_U32 step, off;
    AC_U16 st = 0, i;
    int rep;

    Dev(d, 0x2341, 0x0043, 0x0110, 0x0001, 2, 8, 0);
    AcChipSetup(&c, AC_FAM_CDC, d, 2, 64);
    CHECK(c.Limits.MinBaud == 1 && c.Limits.MaxBaud == 0xFFFFFFFFUL && (c.Limits.DataBits & (1UL << 16)));
    CHECK(AcCheckLine(&c.Limits, 300, 5, 4, 1) == 0 && AcCheckLine(&c.Limits, 300, 9, 0, 0) == AC_IE_BYTESIZE);
    Lc7(lc, 115200, 0, 0, 8);
    step = 0;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st) == AC_STEP_SEND &&
          Is(&s, 0x21, 0x20, 0, 2, 7) && memcmp(s.Data, lc, 7) == 0);
    step = 1;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, lc, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    step = 0;
    Step(&c, UCOP_CONTROL, 7, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x21, 0x22, 3, 2, 0));
    step = 0;
    Step(&c, UCOP_BREAK, 0xFFFF, NULL, &step, 1, NULL, 0, &s, &st);
    CHECK(Is(&s, 0x21, 0x23, 0xFFFF, 2, 0));
    step = 1;
    CHECK(Step(&c, UCOP_BREAK, 0xFFFF, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    step = 0;
    CHECK(Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_SEND &&
          Is(&s, 0x21, 0x23, 0, 2, 0));
    step = 1;
    CHECK(Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_SEND &&
          Is(&s, 0x21, 0x22, 0, 2, 0));
    step = 2;
    CHECK(Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    for (i = 0; i < 4; i++) {
        static const AC_U32 ops[4] = { UCOP_FLOW, AC_OP_INIT, AC_OP_OPEN, AC_OP_POLL };
        step = 0;
        CHECK(Step(&c, ops[i], 3, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    }
    c.Flags |= AC_CF_CDC_NO_CONTROL;
    step = 0;
    CHECK(Step(&c, UCOP_CONTROL, 3, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    CHECK(Step(&c, AC_OP_CLOSE, 0, NULL, &step, 1, NULL, 0, &s, &st) == AC_STEP_DONE);
    CHECK(!AcChipPolls(&c) && !AcChipResetsPipes(&c) && AcChipBreak(&c));
    CHECK(Rx1(&c, buf, 16, &st, &rep) == 16 && !rep);
    /* A device's SERIAL_STATE is masked to D0-D6: bit 15 is the chips'. */
    memset(buf, 0, sizeof(buf));
    buf[0] = 0xA1; buf[1] = 0x20; buf[4] = 2; buf[6] = 2; buf[8] = 0x03; buf[9] = 0x80;
    off = 0;
    CHECK(AcChipNotify(&c, buf, 10, &off, &st) == 1 && st == 0x0003);
}

static void TestVendorPorts(void)
{
    B b;
    AC_FUNC f[AC_MAX_FUNCS];
    int n;

    /* FT4232H-like: four vendor interfaces, one bulk pair each. */
    Cfg(&b, 4);
    for (n = 0; n < 4; n++) {
        If(&b, (unsigned char)n, 0, 2, 0xFF, 0xFF, 0xFF);
        Ep(&b, (unsigned char)(0x81 + 2 * n), 2, 512, 0);
        Ep(&b, (unsigned char)(0x02 + 2 * n), 2, 512, 0);
    }
    Fix(&b);
    n = AcFindVendorPorts(Guard(b.b, b.n), b.n, 0, f, AC_MAX_FUNCS);
    CHECK(n == 4 && f[3].CommIf == 3 && f[3].DataIf == 3 && f[3].BulkIn == 0x87 && f[3].BulkOut == 0x08);
    CHECK(f[0].InMax == 512 && f[0].NotifyEp == 0 && f[0].Flags == AC_F_COMBINED);
    CHECK(f[0].Caps == (AC_CAP_LINE | AC_CAP_BREAK));
    CHECK(AcChipFindPorts(AC_FAM_FTDI, 0x6010, Guard(b.b, b.n), b.n, f, 2) == 2);
    /* The filtered configuration of one split function (xHCI98 &MI_02). */
    Cfg(&b, 1);
    If(&b, 2, 0, 2, 0xFF, 0xFF, 0xFF);
    Ep(&b, 0x85, 2, 512, 0);
    Ep(&b, 0x06, 2, 512, 0);
    Fix(&b);
    n = AcFindVendorPorts(Guard(b.b, b.n), b.n, 0, f, AC_MAX_FUNCS);
    CHECK(n == 1 && f[0].CommIf == 2);
    /* PL2303: interrupt, bulk OUT, bulk IN in one interface. */
    Cfg(&b, 1);
    If(&b, 0, 0, 3, 0xFF, 0, 0);
    Ep(&b, 0x81, 3, 10, 1);
    Ep(&b, 0x02, 2, 64, 0);
    Ep(&b, 0x83, 2, 64, 0);
    Fix(&b);
    n = AcFindVendorPorts(Guard(b.b, b.n), b.n, 1, f, AC_MAX_FUNCS);
    CHECK(n == 1 && f[0].NotifyEp == 0x81 && f[0].NotifyMax == 10 && f[0].BulkIn == 0x83);
    /* The endpoint hack: the interrupt endpoint in interface 0, bulk in 1. */
    Cfg(&b, 2);
    If(&b, 0, 0, 1, 0xFF, 0, 0);
    Ep(&b, 0x81, 3, 10, 1);
    If(&b, 1, 0, 2, 0xFF, 0, 0);
    Ep(&b, 0x02, 2, 64, 0);
    Ep(&b, 0x83, 2, 64, 0);
    Fix(&b);
    n = AcFindVendorPorts(Guard(b.b, b.n), b.n, 1, f, AC_MAX_FUNCS);
    CHECK(n == 1 && f[0].CommIf == 1 && f[0].NotifyEp == 0x81);
    n = AcFindVendorPorts(Guard(b.b, b.n), b.n, 0, f, AC_MAX_FUNCS);
    CHECK(n == 1 && f[0].NotifyEp == 0);
    /* No bulk pair: no port; malformed: -1. */
    Cfg(&b, 1);
    If(&b, 0, 0, 1, 0xFF, 0, 0);
    Ep(&b, 0x81, 2, 64, 0);
    Fix(&b);
    CHECK(AcFindVendorPorts(Guard(b.b, b.n), b.n, 0, f, AC_MAX_FUNCS) == 0);
    b.b[2] = (unsigned char)(b.n + 1);
    CHECK(AcFindVendorPorts(Guard(b.b, b.n), b.n, 0, f, AC_MAX_FUNCS) == -1);
}

static void TestCtsBits(void)
{
    AC_U32 ev = 0, err = 0;
    AC_U8 msr;
    AC_DCB dcb;

    msr = AcStateToMsr(0, AC_SS_NOCTS | AC_SS_DSR, &ev, &err);
    CHECK(!(msr & AC_MSR_CTS) && (msr & AC_MSR_DCTS) && (msr & AC_MSR_DSR) && (ev & AC_EV_CTS));
    ev = 0;
    msr = AcStateToMsr(AC_SS_NOCTS, 0, &ev, &err);
    CHECK((msr & AC_MSR_CTS) && (msr & AC_MSR_DCTS) && (ev & AC_EV_CTS));
    ev = 0;
    msr = AcStateToMsr(AC_SS_DSR, AC_SS_DSR, &ev, &err);
    CHECK((msr & AC_MSR_CTS) && !(msr & AC_MSR_DCTS) && !(ev & AC_EV_CTS));
    /* The state events follow the lines: CTS off with a DSR change, and
       CTS rising alone. */
    ev = 0;
    AcStateToMsr(AC_SS_NOCTS, AC_SS_NOCTS | AC_SS_DSR, &ev, &err);
    CHECK((ev & AC_EV_DSRS) && !(ev & AC_EV_CTSS));
    ev = 0;
    AcStateToMsr(AC_SS_NOCTS, 0, &ev, &err);
    CHECK((ev & AC_EV_CTSS) && (ev & AC_EV_CTS) && !(ev & AC_EV_DSRS));
    AcDefaultDcb(&dcb, 4096);
    CHECK(AcDcbFlow(&dcb) == 0);
    dcb.BitMask |= AC_fOutXCTSFlow;
    CHECK(AcDcbFlow(&dcb) == UCIF_FLOW_CTS);
    dcb.BitMask |= AC_fRTSFlow;
    CHECK(AcDcbFlow(&dcb) == (UCIF_FLOW_CTS | UCIF_FLOW_RTS));
    /* A CTS hold holds XON/XOFF and TransmitCommChar bytes too. */
    {
        QS tx;
        AC_FLOW fl;
        AC_U8 out[8];
        memset(&fl, 0, sizeof(fl));
        QInit(&tx, 8);
        AcTxPut(&tx.q, (const AC_U8 *)"ab", 2);
        fl.FlowPending = 1; fl.FlowChar = 0x13;
        fl.Immediate = 'Z'; fl.Status = AC_fTximmed | AC_fCtsHold;
        CHECK(AcTxPull(&tx.q, &fl, out, 8) == 0 && fl.FlowPending && (fl.Status & AC_fTximmed));
        fl.Status &= ~AC_fCtsHold;
        CHECK(AcTxPull(&tx.q, &fl, out, 8) == 4 && out[0] == 0x13 && out[1] == 'Z' && out[2] == 'a');
    }
}

typedef struct NEW_STEP {
    AC_U8 Type, Request;
    AC_U16 Value, Index, Length;
    AC_U8 Data[8];
} NEW_STEP;

#define W(req, value, index) { 0x40, req, value, index, 0, { 0 } }
#define R(req, index, size) { 0xC0, req, 0, index, size, { 0 } }

static void NewSteps(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *line,
                     const NEW_STEP *v, unsigned count, const AC_U8 *in, unsigned inLen)
{
    AC_U32 step = 0;
    AC_SETUP s;
    AC_U16 state;
    unsigned i;
    int r;

    for (i = 0; i < count; i++, step++) {
        r = Step(c, op, value, line, &step, 1, in, inLen, &s, &state);
        CHECK(r & AC_STEP_SEND);
        CHECK(Is(&s, v[i].Type, v[i].Request, v[i].Value, v[i].Index, v[i].Length));
        if (!(v[i].Type & 0x80))
            CHECK(memcmp(s.Data, v[i].Data, v[i].Length) == 0);
    }
    r = Step(c, op, value, line, &step, 1, in, inLen, &s, &state);
    CHECK(!(r & (AC_STEP_SEND | AC_STEP_FAIL)));
}

static void TestNewFamilies(void)
{
    static const AC_U16 ids[][3] = {
        { 0x0711, 0x0210, 5 }, { 0x0711, 0x0230, 5 }, { 0x0711, 0x0200, 5 }, { 0x050D, 0x0109, 5 },
        { 0x050D, 0x0103, 6 }, { 0x056C, 0x8007, 6 }, { 0x0565, 0x0001, 6 },
        { 0x0921, 0x1000, 6 }, { 0x0921, 0x1200, 6 }, { 0x050D, 0x1203, 6 },
        { 0x6547, 0x0232, 7 }, { 0x18EC, 0x3118, 7 }, { 0x0EA0, 0x6858, 8 }
    };
    static const NEW_STEP mctOpen[] = {
        { 0x40, 10, 0, 0, 1, { 11 } }, { 0x40, 7, 0, 0, 1, { 3 } }, R(2, 0, 1)
    };
    static const NEW_STEP mctLine[] = {
        { 0x40, 5, 0, 0, 4, { 0x80, 1 } }, { 0x40, 11, 0, 0, 1, { 0 } },
        { 0x40, 12, 0, 0, 1, { 0 } }, { 0x40, 7, 0, 0, 1, { 0x1E } }
    };
    static const NEW_STEP mctCode[] = {
        { 0x40, 5, 0, 0, 4, { 12 } }, { 0x40, 11, 0, 0, 1, { 0 } },
        { 0x40, 12, 0, 0, 1, { 0 } }, { 0x40, 7, 0, 0, 1, { 3 } }
    };
    static const NEW_STEP mctDefault[] = {
        { 0x40, 5, 0, 0, 4, { 12 } }, { 0x40, 11, 0, 0, 1, { 0 } },
        { 0x40, 12, 0, 0, 1, { 0 } }, { 0x40, 7, 0, 0, 1, { 3 } }
    };
    static const NEW_STEP mctBreak[] = { { 0x40, 7, 0, 0, 1, { 0x5E } } };
    static const NEW_STEP mctUnbreak[] = { { 0x40, 7, 0, 0, 1, { 0x1E } } };
    static const NEW_STEP mctFlow[] = {
        { 0x40, 5, 0, 0, 4, { 0x80, 1 } }, { 0x40, 11, 0, 0, 1, { 0 } },
        { 0x40, 12, 0, 0, 1, { 1 } }
    };
    static const NEW_STEP mctCtl[] = { { 0x40, 10, 0, 0, 1, { 9 } } };
    static const NEW_STEP mctClose[] = { { 0x40, 7, 0, 0, 1, { 0x1E } } };
    static const NEW_STEP belLine[] = { W(0, 24, 0), W(3, 1, 0), W(2, 2, 0), W(1, 1, 0) };
    static const NEW_STEP belFast[] = { W(0, 1, 0), W(3, 0, 0), W(2, 3, 0), W(1, 0, 0) };
    static const NEW_STEP belSlow[] = { W(0, 57600, 0), W(3, 2, 0), W(2, 0, 0), W(1, 0, 0) };
    static const NEW_STEP belCtl[] = { W(10, 1, 0), W(11, 0, 0) };
    static const NEW_STEP belFlow[] = { W(16, 1, 0) };
    static const NEW_STEP belNewFlow[] = { W(16, 17, 0) };
    static const NEW_STEP belBreak[] = { W(12, 1, 0) };
    static const NEW_STEP belUnbreak[] = { W(12, 0, 0) };
    static const NEW_STEP arkInit[] = {
        W(0xFE, 0, 1), W(0xFE, 0, 2), W(0xFE, 0, 8), W(0xFE, 0, 4),
        W(0xFE, 1, 11), W(0xFE, 0, 12), W(0xFE, 0x41, 13), W(0xFE, 1, 10),
        W(0xFE, 0x80, 3), W(0xFE, 0x39, 0), W(0xFE, 1, 1), W(0xFE, 3, 3),
        W(0xFE, 0, 14), W(0xFE, 0, 9)
    };
    static const NEW_STEP arkOpen[] = {
        R(0xFE, 0, 1), R(0xFE, 6, 1), R(0xFE, 5, 1), W(0xFE, 12, 1), W(0xFE, 8, 2)
    };
    static const NEW_STEP arkFast[] = {
        W(0xFE, 0, 2), W(0xFE, 0x83, 3), W(0xFE, 3, 0), W(0xFE, 0, 1),
        W(0xFE, 3, 3), W(0xFE, 2, 14), W(0xFE, 8, 2)
    };
    static const NEW_STEP arkMax[] = {
        W(0xFE, 0, 2), W(0xFE, 0x83, 3), W(0xFE, 1, 0), W(0xFE, 0, 1),
        W(0xFE, 3, 3), W(0xFE, 0, 14), W(0xFE, 8, 2)
    };
    static const NEW_STEP arkSlow[] = {
        W(0xFE, 0, 2), W(0xFE, 0xBC, 3), W(0xFE, 0x40, 0), W(0xFE, 0x9C, 1),
        W(0xFE, 0x3C, 3), W(0xFE, 0, 14), W(0xFE, 8, 2)
    };
    static const NEW_STEP arkCtl[] = { W(0xFE, 2, 4) };
    static const NEW_STEP arkFlow[] = { W(0xFE, 3, 8) };
    static const NEW_STEP arkBreak[] = { W(0xFE, 0x7C, 3) };
    static const NEW_STEP arkUnbreak[] = { W(0xFE, 0x3C, 3) };
    static const NEW_STEP arkClose[] = { W(0xFE, 0, 2), W(0xFE, 0, 1), W(0xFE, 0x3C, 3) };
    static const NEW_STEP otiOpen[] = { R(1, 0, 8) };
    static const NEW_STEP otiLine[] = {
        R(1, 0, 8), { 0x40, 0, 0, 0, 8, { 2, 0, 0x58, 0x43, 0x4C, 9, 0x0A, 0 } }
    };
    static const NEW_STEP otiMid[] = {
        R(1, 0, 8), { 0x40, 0, 0, 0, 8, { 52, 0, 3, 0x43, 0x4C, 9, 0x0A, 0 } }
    };
    static const NEW_STEP otiSlow[] = {
        R(1, 0, 8), { 0x40, 0, 0, 0, 8, { 0xC1, 0xFE, 0, 0x43, 0x4C, 9, 0x0A, 0 } }
    };
    static const NEW_STEP otiCtl[] = {
        R(1, 0, 8), { 0x40, 0, 0, 0, 8, { 0xC1, 0xFE, 0, 0x43, 0x48, 9, 0x0A, 0 } }
    };
    static const NEW_STEP otiClose[] = {
        R(1, 0, 8), { 0x40, 0, 0, 0, 8, { 0xC1, 0xFE, 0, 0x43, 0x40, 9, 0x0A, 0 } }
    };
    AC_CHIP c;
    AC_U8 dev[18], line[8], msr = 0xB0, mct[] = { 0xA0, 0x08 };
    AC_U8 bel[] = { 0, 0, 0x02, 0x50 }, ark[] = { 0xE8, 0, 0, 0x90 };
    AC_U8 oti[] = { 0x9C, 0, 3, 0x43, 0x4C, 9, 0x0A, 0 };
    AC_U32 off, step;
    AC_U16 state;
    AC_SETUP setup;
    unsigned i;
    B b;
    AC_FUNC port;
    static const AC_U8 otiPins[] = { 0x10, 0x08, 0x02, 0x01 };
    static const AC_U16 otiBits[] = { AC_SS_NOCTS, AC_SS_DSR, AC_SS_RING, AC_SS_DCD };
    static const NEW_STEP arkMid[] = {
        W(0xFE, 0, 2), W(0xFE, 0x83, 3), W(0xFE, 7, 0), W(0xFE, 0, 1),
        W(0xFE, 3, 3), W(0xFE, 1, 14), W(0xFE, 8, 2)
    };
#define VECTOR(op, value, data, v, buf, len) NewSteps(&c, op, value, data, v, sizeof(v) / sizeof(*(v)), buf, len)
#define SETUP(vid, pid, rev) Dev(dev, vid, pid, 0x0110, rev, 0, 8, 0); AcChipSetup(&c, AcChipFamily(vid, pid), dev, 0, 64)
    for (i = 0; i < sizeof(ids) / sizeof(*ids); i++)
        CHECK(AcChipFamily(ids[i][0], ids[i][1]) == ids[i][2]);

    SETUP(0x0711, 0x0210, 0x0102);
    VECTOR(AC_OP_OPEN, 0, 0, mctOpen, &msr, 1);
    step = 3;
    CHECK(Step(&c, AC_OP_OPEN, 0, 0, &step, 1, &msr, 1, &setup, &state) == AC_STEP_STATE &&
          state == (AC_SS_DCD | AC_SS_DSR));
    Lc7(line, 50000, 0, 0, 8);
    VECTOR(UCOP_LINE_CODING, 0, line, mctDefault, 0, 0);
    Lc7(line, 300, 2, 2, 7);
    VECTOR(UCOP_LINE_CODING, 0, line, mctLine, 0, 0);
    VECTOR(UCOP_CONTROL, 1, 0, mctCtl, 0, 0);
    VECTOR(UCOP_FLOW, 1, 0, mctFlow, 0, 0);
    VECTOR(UCOP_BREAK, 1, 0, mctBreak, 0, 0);
    VECTOR(UCOP_BREAK, 0, 0, mctUnbreak, 0, 0);
    VECTOR(AC_OP_CLOSE, 0, 0, mctClose, 0, 0);
    CHECK(AcChipRate(&c, 50000) == 9600);
    off = 0;
    CHECK(AcChipNotify(&c, mct, 2, &off, &state) && state == (AC_SS_NOCTS | 0x13));
    Lc7(line, 115200, 0, 0, 8);
    step = 0;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, line, &step, 1, 0, 0, &setup, &state) == AC_STEP_SEND &&
          setup.Data[0] == 1 && setup.Data[1] == 0);
    SETUP(0x050D, 0x0109, 0x0102);
    Lc7(line, 4800, 0, 0, 8);
    step = 0;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, line, &step, 1, 0, 0, &setup, &state) == AC_STEP_SEND &&
          setup.Data[0] == 6 && setup.Data[1] == 0);
    SETUP(0x0711, 0x0230, 0x0102);
    Lc7(line, 300, 0, 0, 8);
    step = 0;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, line, &step, 1, 0, 0, &setup, &state) == AC_STEP_SEND &&
          setup.Data[0] == 1 && setup.Data[1] == 0);
    Lc7(line, 50000, 0, 0, 8);
    step = 0;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, line, &step, 1, 0, 0, &setup, &state) == AC_STEP_SEND &&
          setup.Data[0] == 8 && setup.Data[1] == 0);
    Lc7(line, 115200, 0, 0, 8);
    VECTOR(UCOP_LINE_CODING, 0, line, mctCode, 0, 0);
    Cfg(&b, 1); If(&b, 0, 0, 3, 0, 0, 0);
    Ep(&b, 0x83, 3, 2, 2); Ep(&b, 1, 2, 32, 0); Ep(&b, 0x81, 3, 64, 2);
    Fix(&b);
    CHECK(AcChipFindPorts(c.Family, c.Pid, b.b, b.n, &port, 1) == 1 &&
          port.BulkIn == 0x81 && port.NotifyEp == 0x83);

    SETUP(0x050D, 0x0103, 0x0206);
    NewSteps(&c, AC_OP_OPEN, 0, 0, 0, 0, 0, 0);
    Lc7(line, 9600, 2, 2, 7);
    VECTOR(UCOP_LINE_CODING, 0, line, belLine, 0, 0);
    Lc7(line, 230400, 0, 0, 8);
    VECTOR(UCOP_LINE_CODING, 0, line, belFast, 0, 0);
    Lc7(line, 4, 0, 1, 5);
    VECTOR(UCOP_LINE_CODING, 0, line, belSlow, 0, 0);
    VECTOR(UCOP_CONTROL, 1, 0, belCtl, 0, 0);
    VECTOR(UCOP_FLOW, 3, 0, belFlow, 0, 0);
    VECTOR(UCOP_BREAK, 1, 0, belBreak, 0, 0);
    VECTOR(UCOP_BREAK, 0, 0, belUnbreak, 0, 0);
    VECTOR(AC_OP_CLOSE, 0, 0, belUnbreak, 0, 0);
    off = 0;
    CHECK(!AcChipNotify(&c, bel, 3, &off, &state));
    off = 0;
    CHECK(AcChipNotify(&c, bel, 4, &off, &state) && state == 0x48);
    SETUP(0x050D, 0x0103, 0x0207);
    VECTOR(UCOP_FLOW, 3, 0, belNewFlow, 0, 0);

    SETUP(0x18EC, 0x3118, 0x0100);
    VECTOR(AC_OP_INIT, 0, 0, arkInit, 0, 0);
    VECTOR(AC_OP_OPEN, 0, 0, arkOpen, &msr, 1);
    step = 1; /* RX, MSR and LSR replies belong to distinct steps. */
    CHECK(Step(&c, AC_OP_OPEN, 0, 0, &step, 1, ark, 1, &setup, &state) == AC_STEP_SEND);
    step = 2;
    CHECK(Step(&c, AC_OP_OPEN, 0, 0, &step, 1, &msr, 1, &setup, &state) ==
          (AC_STEP_SEND | AC_STEP_STATE) && state == (AC_SS_DCD | AC_SS_DSR));
    step = 3;
    CHECK(Step(&c, AC_OP_OPEN, 0, 0, &step, 1, mct + 1, 1, &setup, &state) == AC_STEP_SEND);
    Lc7(line, 460800, 0, 0, 8);
    VECTOR(UCOP_LINE_CODING, 0, line, arkMid, 0, 0);
    Lc7(line, 921600, 0, 0, 8);
    VECTOR(UCOP_LINE_CODING, 0, line, arkFast, 0, 0);
    Lc7(line, 3000000, 0, 0, 8);
    VECTOR(UCOP_LINE_CODING, 0, line, arkMax, 0, 0);
    step = 2;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, line, &step, 0, 0, 0, &setup, &state) == AC_STEP_SEND &&
          Is(&setup, 0x40, 0xFE, 3, 3, 0));
    step = 1; /* DMA disable failed: never select the divisor bank. */
    CHECK(Step(&c, UCOP_LINE_CODING, 0, line, &step, 0, 0, 0, &setup, &state) == AC_STEP_SEND &&
          step == 9 && Is(&setup, 0x40, 0xFE, 8, 2, 0));
    step = 5; /* The normal LCR write failed: try restoring LCR again. */
    CHECK(Step(&c, UCOP_LINE_CODING, 0, line, &step, 0, 0, 0, &setup, &state) == AC_STEP_SEND &&
          step == 8 && Is(&setup, 0x40, 0xFE, 3, 3, 0));
    step = 9; /* The recovery LCR write failed: the port must stop. */
    CHECK(Step(&c, UCOP_LINE_CODING, 0, line, &step, 0, 0, 0, &setup, &state) & AC_STEP_FAIL);
    Lc7(line, 75, 1, 4, 5);
    VECTOR(UCOP_LINE_CODING, 0, line, arkSlow, 0, 0);
    VECTOR(UCOP_CONTROL, 2, 0, arkCtl, 0, 0);
    VECTOR(UCOP_FLOW, 3, 0, arkFlow, 0, 0);
    VECTOR(UCOP_BREAK, 1, 0, arkBreak, 0, 0);
    VECTOR(UCOP_BREAK, 0, 0, arkUnbreak, 0, 0);
    VECTOR(AC_OP_CLOSE, 0, 0, arkClose, 0, 0);
    off = 0;
    CHECK(AcChipNotify(&c, ark, 4, &off, &state) && state == AC_SS_DCD);
    ark[1] = 6; ark[2] = 8; ark[3] = 0x20;
    off = 0;
    CHECK(AcChipNotify(&c, ark, 4, &off, &state) && state == (AC_SS_DCD | AC_SS_FRAMING));

    SETUP(0x0EA0, 0x6858, 0x0100);
    CHECK(AcChipPolls(&c) && !AcChipBreak(&c));
    VECTOR(AC_OP_OPEN, 0, 0, otiOpen, oti, 8);
    step = 1;
    CHECK(Step(&c, AC_OP_OPEN, 0, 0, &step, 1, oti, 8, &setup, &state) == AC_STEP_STATE &&
          state == (AC_SS_NOCTS | AC_SS_DSR | AC_SS_RING));
    VECTOR(AC_OP_POLL, 0, 0, otiOpen, oti, 8);
    Lc7(line, 115200, 0, 0, 8);
    VECTOR(UCOP_LINE_CODING, 0, line, otiMid, oti, 8);
    Lc7(line, 3000000, 1, 2, 5);
    VECTOR(UCOP_LINE_CODING, 0, line, otiLine, oti, 8);
    Lc7(line, 92, 0, 0, 5);
    VECTOR(UCOP_LINE_CODING, 0, line, otiSlow, oti, 8);
    VECTOR(UCOP_CONTROL, 1, 0, otiCtl, oti, 8);
    VECTOR(AC_OP_CLOSE, 0, 0, otiClose, oti, 8);
    oti[6] = 0;
    off = 0;
    CHECK(AcChipNotify(&c, oti, 8, &off, &state) && state == AC_SS_NOCTS);
    for (i = 0; i < sizeof(otiPins); i++) {
        oti[6] ^= otiPins[i];
        off = 0;
        CHECK(AcChipNotify(&c, oti, 8, &off, &state) && state == (AC_SS_NOCTS ^ otiBits[i]));
        oti[6] ^= otiPins[i];
        off = 0;
        CHECK(AcChipNotify(&c, oti, 8, &off, &state) && state == AC_SS_NOCTS);
    }
#undef VECTOR
#undef SETUP
}

/* Register transactions from the interface sources in record 0013, section 19. */
static void TestLaterBridges(void)
{
    static const AC_U16 ids[][3] = {
        { 0x1934, 0x0706, 9 }, { 0x9710, 0x7840, 10 }, { 0x9710, 0x7820, 10 },
        { 0x9710, 0x7720, 11 }, { 0x9710, 0x7715, 13 },
        { 0x04E2, 0x1400, 12 }, { 0x04E2, 0x1401, 12 }, { 0x04E2, 0x1402, 12 },
        { 0x04E2, 0x1403, 12 }, { 0x04E2, 0x1410, 12 }, { 0x04E2, 0x1411, 12 },
        { 0x04E2, 0x1412, 12 }, { 0x04E2, 0x1414, 12 }, { 0x04E2, 0x1420, 12 },
        { 0x04E2, 0x1422, 12 }, { 0x04E2, 0x1424, 12 }
    };
    static const NEW_STEP finOpen[] = {
        { 0x40, 0xA0, 0x122, 0, 1, { 0x87 } },
        { 0x40, 0xA0, 0x121, 0, 1, { 8 } },
        { 0xC0, 0xA0, 0x126, 0, 1, { 0 } }
    };
    static const NEW_STEP finFast[] = {
        { 0xC0, 0xA0, 0x106, 0, 1, { 0 } },
        { 0x40, 0xA0, 0x106, 0, 1, { 0xA2 } },
        { 0x40, 0xA0, 0x123, 0, 1, { 0x83 } },
        { 0x40, 0xA0, 0x120, 0, 1, { 1 } },
        { 0x40, 0xA0, 0x121, 0, 1, { 0 } },
        { 0x40, 0xA0, 0x123, 0, 1, { 3 } }
    };
    static const NEW_STEP finMid[] = {
        { 0xC0, 0xA0, 0x106, 0, 1, { 0 } },
        { 0x40, 0xA0, 0x106, 0, 1, { 0xA3 } },
        { 0x40, 0xA0, 0x123, 0, 1, { 0x83 } },
        { 0x40, 0xA0, 0x120, 0, 1, { 1 } },
        { 0x40, 0xA0, 0x121, 0, 1, { 0 } },
        { 0x40, 0xA0, 0x123, 0, 1, { 3 } }
    };
    static const NEW_STEP finSlow[] = {
        { 0xC0, 0xA0, 0x106, 0, 1, { 0 } },
        { 0x40, 0xA0, 0x106, 0, 1, { 0xA0 } },
        { 0x40, 0xA0, 0x123, 0, 1, { 0x83 } },
        { 0x40, 0xA0, 0x120, 0, 1, { 0 } },
        { 0x40, 0xA0, 0x121, 0, 1, { 0xE1 } },
        { 0x40, 0xA0, 0x123, 0, 1, { 0x1E } }
    };
    static const NEW_STEP finCtl[] = { { 0x40, 0xA0, 0x124, 0, 1, { 9 } } };
    static const NEW_STEP finBreak[] = { { 0x40, 0xA0, 0x123, 0, 1, { 0x5E } } };
    static const NEW_STEP finUnbreak[] = { { 0x40, 0xA0, 0x123, 0, 1, { 0x1E } } };
    static const NEW_STEP finClose[] = { { 0x40, 0xA0, 0x121, 0, 1, { 0 } } };
    static const NEW_STEP mosOpen[] = {
        { 0xC0, 0x0D, 0x200, 5, 1, { 0 } }, W(0x0E, 2, 1),
        W(0x0E, 0x200, 1), W(0x0E, 0x200, 2), W(0x0E, 0x2CF, 2),
        W(0x0E, 0x203, 3), W(0x0E, 0x20B, 4),
        R(0x0D, 8, 1), W(0x0E, 0xA1, 8),
        W(0x0E, 0x283, 3), W(0x0E, 0x20C, 0), W(0x0E, 0x200, 1),
        W(0x0E, 0x203, 3), W(0x0E, 0x20C, 1)
    };
    static const NEW_STEP mos72Open[] = {
        { 0xC0, 0x0D, 0x200, 5, 1, { 0 } }, W(0x0E, 2, 1),
        W(0x0E, 0x200, 1), W(0x0E, 0x200, 2), W(0x0E, 0x2CF, 2),
        W(0x0E, 0x203, 3), W(0x0E, 0x20B, 4),
        R(0x0D, 8, 1), W(0x0E, 0xA1, 8),
        W(0x0E, 0x283, 3), W(0x0E, 0x20C, 0), W(0x0E, 0x200, 1),
        W(0x0E, 0x203, 3), W(0x0E, 0x20C, 1)
    };
    static const NEW_STEP mos78Init[] = {
        R(0x0D, 1, 1), W(0x0E, 0xAC, 1),
        W(0x0E, 1, 4), W(0x0E, 5, 5), W(0x0E, 0x24, 6),
        W(0x0E, 0x100, 7),
        W(0x0E, 0xFF, 0x3A)
    };
    static const NEW_STEP mos78SharedInit[] = {
        W(0x0E, 0x0F, 0x3E), W(0x0E, 0, 3), W(0x0E, 0x20, 2)
    };
    static const NEW_STEP mos78Open[] = {
        R(0x0D, 0, 1), W(0x0E, 0xA0, 0), W(0x0E, 0x20, 0),
        R(0x0D, 1, 1), W(0x0E, 0xAC, 1), W(0x0E, 0x100, 1),
        W(0x0E, 0x100, 2), W(0x0E, 0x1CF, 2), W(0x0E, 0x103, 3),
        W(0x0E, 0x10B, 4), W(0x0E, 0x183, 3), W(0x0E, 0x10C, 0),
        W(0x0E, 0x100, 1), W(0x0E, 0x103, 3), R(0x0D, 0, 1), W(0x0E, 0xAC, 0),
        W(0x0E, 0xA0, 0), W(0x0E, 0x10C, 1), W(0x0E, 0x9C, 1)
    };
    static const NEW_STEP mos78Close[] = { W(0x0E, 0x100, 4), W(0x0E, 0x100, 1) };
    static const NEW_STEP mosFast[] = {
        R(0x0D, 0, 1), W(0x0E, 0xF0, 0), W(0x0E, 0x183, 3),
        W(0x0E, 0x101, 0), W(0x0E, 0x100, 1), W(0x0E, 0x103, 3)
    };
    static const NEW_STEP mos78Mid[] = {
        R(0x0D, 0, 1), W(0x0E, 0x80, 0), W(0x0E, 0x183, 3),
        W(0x0E, 0x10C, 0), W(0x0E, 0x100, 1), W(0x0E, 0x103, 3)
    };
    static const NEW_STEP mos78Slow[] = {
        R(0x0D, 0, 1), W(0x0E, 0x80, 0), W(0x0E, 0x183, 3),
        W(0x0E, 0x100, 0), W(0x0E, 0x109, 1), W(0x0E, 0x103, 3)
    };
    static const NEW_STEP mos76[] = {
        W(0x0E, 0x283, 3), W(0x0E, 0x2D8, 0), W(0x0E, 0x20B, 1), W(0x0E, 0x203, 3)
    };
    static const NEW_STEP mos115199[] = {
        W(0x0E, 0x283, 3), W(0x0E, 0x202, 0), W(0x0E, 0x200, 1), W(0x0E, 0x203, 3)
    };
    static const NEW_STEP mos77Fast[] = {
        W(0x0E, 0x283, 3), W(0x0E, 0x201, 0), W(0x0E, 0x200, 1), W(0x0E, 0x203, 3)
    };
    static const NEW_STEP mos77Mid[] = {
        W(0x0E, 0x283, 3), W(0x0E, 0x20C, 0), W(0x0E, 0x200, 1), W(0x0E, 0x203, 3)
    };
    static const NEW_STEP mos77Rate134[] = {
        W(0x0E, 0x283, 3), W(0x0E, 0x259, 0), W(0x0E, 0x203, 1), W(0x0E, 0x203, 3)
    };
    static const NEW_STEP mosSlow[] = {
        W(0x0E, 0x2BC, 3), W(0x0E, 0x200, 0),
        W(0x0E, 0x209, 1), W(0x0E, 0x23C, 3)
    };
    static const NEW_STEP mosCtl[] = { W(0x0E, 0x20A, 4) };
    static const NEW_STEP mosFlow[] = { W(0x0E, 0x22A, 4), R(0x0D, 8, 1), W(0x0E, 0xA2, 8) };
    static const NEW_STEP mosBreak[] = { W(0x0E, 0x27C, 3) };
    static const NEW_STEP mosUnbreak[] = { W(0x0E, 0x23C, 3) };
    static const NEW_STEP mosClose[] = { W(0x0E, 0x200, 4), W(0x0E, 0x200, 1) };
    static const NEW_STEP xrVInit[] = {
        W(0, 0, 0x11A), W(0, 0x28, 0x11B), W(0, 0x28, 0x11D)
    };
    static const NEW_STEP xr142Init[] = {
        { 0x41, 0, 1, 0x260, 0, { 0 } }, { 0x41, 0, 0x300, 0x20C, 0, { 0 } },
        { 0x41, 0, 0x28, 0x20D, 0, { 0 } }, { 0x41, 0, 0x28, 0x20E, 0, { 0 } }
    };
    static const NEW_STEP xr141Init[] = {
        W(0, 1, 0x20D), W(0, 0, 0xE0C), W(0, 0x28, 0xE0D), W(0, 0x28, 0xE0E)
    };
    static const NEW_STEP xr228Init[] = {
        W(5, 1, 0x281), W(5, 0, 0x24C), W(5, 0x28, 0x24D), W(5, 0x28, 0x24E)
    };
    static const NEW_STEP xr142Open[] = {
        { 0x41, 0, 1, 0x240, 0, { 0 } }, { 0x41, 0, 1, 0x243, 0, { 0 } },
        { 0x41, 0, 3, 0x200, 0, { 0 } }
    };
    static const NEW_STEP xr141Open[] = { W(0, 1, 0xE80), W(0, 1, 0xEC0), W(0, 3, 0xE00) };
    static const NEW_STEP xr228Open[] = { W(5, 1, 0x260), W(5, 1, 0x263), W(5, 3, 0x240) };
    static const NEW_STEP xr141Cdc[] = {
        W(0, 0, 0xE00), { 0x21, 0x20, 0, 2, 7, { 0, 0xC2, 1, 0, 2, 2, 7 } }, W(0, 3, 0xE00)
    };
    static const NEW_STEP xr228Cdc[] = {
        W(5, 0, 0x240), { 0x21, 0x20, 0, 2, 7, { 0, 0xC2, 1, 0, 2, 2, 7 } }, W(5, 3, 0x240)
    };
    static const NEW_STEP xrOpen[] = {
        W(0, 1, 0x41D), W(0, 1, 0x419), W(0, 1, 0x411),
        W(0, 3, 0x103), W(0, 3, 0x411)
    };
    static const NEW_STEP xrFast[] = {
        W(0, 0, 0x103), W(0, 0, 0x411),
        W(0, 1, 0x104), W(0, 0, 0x105), W(0, 0, 0x106),
        W(0, 0, 0x107), W(0, 0, 0x108), W(0, 0, 0x109),
        W(0, 0, 0x10A), W(0, 8, 0x10B),
        W(0, 1, 0x411), W(0, 3, 0x103), W(0, 3, 0x411)
    };
    static const NEW_STEP xrSlow[] = {
        W(0, 0, 0x103), W(0, 0, 0x411),
        W(0, 0x16, 0x104), W(0, 0xEC, 0x105), W(0, 0x0F, 0x106),
        W(0, 0x44, 0x107), W(0, 0x04, 0x108), W(0, 0x10, 0x109),
        W(0, 0x01, 0x10A), W(0, 0xA7, 0x10B),
        W(0, 1, 0x411), W(0, 3, 0x103), W(0, 3, 0x411)
    };
    static const NEW_STEP xrCdc[] = {
        { 0x41, 0, 0, 0x200, 0, { 0 } }, { 0x21, 0x20, 0, 2, 7, { 0x80, 0x25, 0, 0, 0, 0, 5 } },
        { 0x41, 0, 3, 0x200, 0, { 0 } }
    };
    static const NEW_STEP xrCtl[] = {
        { 0x41, 0, 8, 0x20F, 0, { 0 } }, { 0x41, 0, 0x20, 0x20E, 0, { 0 } }
    };
    static const NEW_STEP xrFlow[] = {
        { 0x41, 0, 0, 0x200, 0, { 0 } }, { 0x41, 0, 1, 0x206, 0, { 0 } },
        { 0x41, 0, 0x301, 0x20C, 0, { 0 } }, { 0x41, 0, 3, 0x200, 0, { 0 } }
    };
    static const NEW_STEP xrClose[] = { W(0, 0, 0x103), W(0, 0, 0x411) };
    static const NEW_STEP xrBreak[] = { { 0x41, 0, 0xFFFF, 0x020A, 0, { 0 } } };
    static const NEW_STEP xrUnbreak[] = { { 0x41, 0, 0, 0x020A, 0, { 0 } } };
    static const NEW_STEP xrB1411[] = { W(0, 0xFFF, 0xE0A) };
    static const NEW_STEP xr2280[] = { W(5, 0xFFFF, 0x24A) };
    AC_U8 dev[18], line[8], status = 0xA0, note = 0;
    AC_U8 bytes[] = { 4, 'a', 0, 'b' };
    AC_U8 multi[] = { 0, 'c', 0, 'd', 0, 'e', 0, 'f', 0 };
    AC_U16 states[2], state;
    AC_U32 step, off;
    AC_CHIP c;
    AC_SETUP s;
    AC_FUNC port;
    B b;
    unsigned i;
    int count;
#define SETUP(vid, pid, iface) Dev(dev, vid, pid, 0x0200, 0x0100, 0, 8, 0); AcChipSetup(&c, AcChipFamily(vid, pid), dev, iface, 64)
#define VECTOR(op, value, data, v) NewSteps(&c, op, value, data, v, sizeof(v) / sizeof(*(v)), &status, 1)
    for (i = 0; i < sizeof(ids) / sizeof(*ids); i++)
        CHECK(AcChipFamily(ids[i][0], ids[i][1]) == ids[i][2]);
    CHECK(AcChipFamily(0x2C42, 0x1602) == AC_FAM_CDC);
    CHECK(AcChipFamily(0x2C42, 0x16F8) == AC_FAM_CDC);

    SETUP(0x1934, 0x0706, 0);
    VECTOR(AC_OP_OPEN, 0, 0, finOpen);
    Lc7(line, 1500000, 0, 0, 8);
    VECTOR(UCOP_LINE_CODING, 0, line, finFast);
    CHECK(AcChipRx(&c, bytes, 4, states, &count, 2) == 2 &&
          bytes[0] == 'a' && bytes[1] == 'b' && count == 1 &&
          states[0] == (AC_SS_PARITY | AC_SS_DCD | AC_SS_DSR | AC_SS_NOCTS));
    CHECK(AcChipStrip(&c, bytes, 1) == 0);
    c.InMax = 4;
    CHECK(AcChipStrip(&c, multi, 6) == 3 && memcmp(multi, "cde", 3) == 0);
    CHECK(AcChipStrip(&c, multi + 6, 3) == 0);
    c.InMax = 64;
    Lc7(line, 921600, 0, 0, 8);
    VECTOR(UCOP_LINE_CODING, 0, line, finMid);
    Lc7(line, 2, 2, 2, 7);
    VECTOR(UCOP_LINE_CODING, 0, line, finSlow);
    CHECK(AcChipRate(&c, 123456) == 2);
    VECTOR(UCOP_CONTROL, 1, 0, finCtl);
    VECTOR(UCOP_BREAK, 1, 0, finBreak);
    VECTOR(UCOP_BREAK, 0, 0, finUnbreak);
    VECTOR(AC_OP_CLOSE, 0, 0, finClose);
    off = 0;
    CHECK(AcChipNotify(&c, &note, 1, &off, &state) == 2 && off == 1);
    CHECK(!AcChipNotify(&c, &note, 1, &off, &state));
    step = 1;
    CHECK(Step(&c, AC_OP_POLL, 0, 0, &step, 1, &status, 1, &s, &state) == AC_STEP_STATE &&
          state == (AC_SS_DCD | AC_SS_DSR | AC_SS_NOCTS));

    SETUP(0x9710, 0x7840, 0);
    VECTOR(AC_OP_INIT_SHARED, 0, 0, mos78SharedInit);
    VECTOR(AC_OP_INIT, 0, 0, mos78Init);
    VECTOR(AC_OP_OPEN, 0, 0, mos78Open);
    SETUP(0x9710, 0x7820, 0);
    VECTOR(AC_OP_OPEN, 0, 0, mos78Open);
    Lc7(line, 3145728, 0, 0, 8);
    VECTOR(UCOP_LINE_CODING, 0, line, mosFast);
    Lc7(line, 9600, 0, 0, 8);
    VECTOR(UCOP_LINE_CODING, 0, line, mos78Mid);
    Lc7(line, 50, 0, 0, 8);
    VECTOR(UCOP_LINE_CODING, 0, line, mos78Slow);
    VECTOR(AC_OP_CLOSE, 0, 0, mos78Close);
    SETUP(0x9710, 0x7715, 0);
    VECTOR(AC_OP_OPEN, 0, 0, mosOpen);
    SETUP(0x9710, 0x7720, 0);
    VECTOR(AC_OP_OPEN, 0, 0, mos72Open);
    CHECK(AcCheckLine(&c.Limits, 50, 8, 0, 0) == 0);
    CHECK(AcCheckLine(&c.Limits, 51, 8, 0, 0) == AC_IE_BAUDRATE);
    CHECK(AcCheckLine(&c.Limits, 75, 8, 0, 0) == AC_IE_BAUDRATE);
    Lc7(line, 51, 0, 0, 8);
    NewSteps(&c, UCOP_LINE_CODING, 0, line, 0, 0, 0, 0);
    Lc7(line, 75, 0, 0, 8);
    NewSteps(&c, UCOP_LINE_CODING, 0, line, 0, 0, 0, 0);
    Lc7(line, 76, 0, 0, 8);
    VECTOR(UCOP_LINE_CODING, 0, line, mos76);
    Lc7(line, 115199, 0, 0, 8);
    VECTOR(UCOP_LINE_CODING, 0, line, mos115199);
    Lc7(line, 115200, 0, 0, 8);
    VECTOR(UCOP_LINE_CODING, 0, line, mos77Fast);
    Lc7(line, 9600, 0, 0, 8);
    VECTOR(UCOP_LINE_CODING, 0, line, mos77Mid);
    Lc7(line, 134, 0, 0, 8);
    VECTOR(UCOP_LINE_CODING, 0, line, mos77Rate134);
    Lc7(line, 50, 1, 4, 5);
    VECTOR(UCOP_LINE_CODING, 0, line, mosSlow);
    VECTOR(UCOP_CONTROL, 2, 0, mosCtl);
    VECTOR(UCOP_FLOW, 3, 0, mosFlow);
    VECTOR(UCOP_BREAK, 1, 0, mosBreak);
    VECTOR(UCOP_BREAK, 0, 0, mosUnbreak);
    VECTOR(AC_OP_CLOSE, 0, 0, mosClose);
    step = 1;
    CHECK(Step(&c, AC_OP_POLL, 0, 0, &step, 1, &status, 1, &s, &state) == AC_STEP_SEND &&
          Is(&s, 0xC0, 0x0D, 0x200, 5, 1));
    step++;
    note = 2;
    CHECK(Step(&c, AC_OP_POLL, 0, 0, &step, 1, &note, 1, &s, &state) == AC_STEP_STATE &&
          state == (AC_SS_OVERRUN | AC_SS_DSR | AC_SS_DCD | AC_SS_NOCTS));
    SETUP(0x9710, 0x7715, 0);
    Cfg(&b, 1); If(&b, 0, 0, 5, 0xFF, 0, 0);
    Ep(&b, 0x81, 2, 64, 0); Ep(&b, 1, 2, 64, 0);
    Ep(&b, 0x82, 2, 64, 0); Ep(&b, 2, 2, 64, 0);
    Ep(&b, 0x83, 3, 4, 8);
    Fix(&b);
    CHECK(AcChipFindPorts(c.Family, c.Pid, b.b, b.n, &port, 1) == 1 &&
          port.BulkIn == 0x82 && port.BulkOut == 2);

    SETUP(0x04E2, 0x1412, 2);
    VECTOR(AC_OP_INIT, 0, 0, xrVInit);
    VECTOR(AC_OP_OPEN, 0, 0, xrOpen);
    step = 0;
    CHECK(Step(&c, AC_OP_POLL, 0, 0, &step, 1, 0, 0, &s, &state) == AC_STEP_SEND &&
          Is(&s, 0xC0, 1, 0, 0x11F, 1));
    CHECK(AcCheckLine(&c.Limits, 9600, 5, 0, 0) == AC_IE_BYTESIZE);
    CHECK(AcCheckLine(&c.Limits, 9600, 6, 0, 0) == AC_IE_BYTESIZE);
    /* Row 21 has different even and odd RX masks. */
    Lc7(line, 115200, 0, 0, 8);
    step = 7;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, line, &step, 1, 0, 0, &s, &state) == AC_STEP_SEND &&
          Is(&s, 0x40, 0, 0x6A, 0x109, 0));
    Lc7(line, 114924, 0, 0, 8);
    step = 7;
    CHECK(Step(&c, UCOP_LINE_CODING, 0, line, &step, 1, 0, 0, &s, &state) == AC_STEP_SEND &&
          Is(&s, 0x40, 0, 0xB6, 0x109, 0));
    Lc7(line, 48000000, 0, 0, 8);
    VECTOR(UCOP_LINE_CODING, 0, line, xrFast);
    Lc7(line, 46, 2, 2, 7);
    VECTOR(UCOP_LINE_CODING, 0, line, xrSlow);
    VECTOR(AC_OP_CLOSE, 0, 0, xrClose);
    SETUP(0x04E2, 0x1422, 2);
    VECTOR(AC_OP_INIT, 0, 0, xr142Init);
    VECTOR(AC_OP_OPEN, 0, 0, xr142Open);
    CHECK(AcCheckLine(&c.Limits, 9600, 5, 0, 0) == 0);
    CHECK(AcCheckLine(&c.Limits, 9600, 6, 0, 0) == 0);
    Lc7(line, 9600, 0, 0, 5);
    VECTOR(UCOP_LINE_CODING, 0, line, xrCdc);
    VECTOR(UCOP_CONTROL, 1, 0, xrCtl);
    VECTOR(UCOP_FLOW, 3, 0, xrFlow);
    VECTOR(UCOP_BREAK, 1, 0, xrBreak);
    VECTOR(UCOP_BREAK, 0, 0, xrUnbreak);
    step = 0;
    CHECK(Step(&c, AC_OP_POLL, 0, 0, &step, 1, 0, 0, &s, &state) == AC_STEP_SEND &&
          Is(&s, 0xC1, 0, 0, 0x210, 2));
    step++;
    bytes[0] = 0x15;
    CHECK(Step(&c, AC_OP_POLL, 0, 0, &step, 1, bytes, 2, &s, &state) == AC_STEP_STATE &&
          state == (AC_SS_DCD | AC_SS_NOCTS));
    SETUP(0x04E2, 0x1411, 2);
    VECTOR(AC_OP_INIT, 0, 0, xr141Init);
    VECTOR(AC_OP_OPEN, 0, 0, xr141Open);
    Lc7(line, 115200, 2, 2, 7);
    VECTOR(UCOP_LINE_CODING, 0, line, xr141Cdc);
    CHECK(AcCheckLine(&c.Limits, 9600, 5, 0, 0) == AC_IE_BYTESIZE);
    CHECK(AcCheckLine(&c.Limits, 9600, 6, 0, 0) == AC_IE_BYTESIZE);
    step = 0;
    CHECK(Step(&c, AC_OP_POLL, 0, 0, &step, 1, 0, 0, &s, &state) == AC_STEP_SEND &&
          Is(&s, 0xC0, 1, 0, 0xE10, 2));
    VECTOR(UCOP_BREAK, 1, 0, xrB1411);
    SETUP(0x04E2, 0x1403, 2);
    VECTOR(AC_OP_INIT, 0, 0, xr228Init);
    VECTOR(AC_OP_OPEN, 0, 0, xr228Open);
    VECTOR(UCOP_LINE_CODING, 0, line, xr228Cdc);
    CHECK(AcCheckLine(&c.Limits, 9600, 5, 0, 0) == AC_IE_BYTESIZE);
    CHECK(AcCheckLine(&c.Limits, 9600, 6, 0, 0) == AC_IE_BYTESIZE);
    step = 0;
    CHECK(Step(&c, AC_OP_POLL, 0, 0, &step, 1, 0, 0, &s, &state) == AC_STEP_SEND &&
          Is(&s, 0xC0, 5, 0, 0x250, 2));
    VECTOR(UCOP_BREAK, 1, 0, xr2280);
    off = 0;
    CHECK(!AcChipNotify(&c, bytes, 2, &off, &state));
#undef VECTOR
#undef SETUP
}
#undef W
#undef R


static void MosChannelRegisters(void)
{
    static const AC_U8 sp[] = { 0, 8, 0x0A, 0x0C };
    static const AC_U8 control[] = { 1, 9, 0x0B, 0x0D };
    static const AC_U8 dcr[] = { 4, 0x16, 0x19, 0x1C };
    static const AC_U8 zlp[] = { 0x3A, 0x3B, 0x3C, 0x3D };
    AC_U8 dev[18], line[7], reply = 0;
    AC_CHIP c;
    AC_SETUP s;
    AC_U16 state;
    AC_U32 step;
    int i;

    memset(dev, 0, sizeof(dev));
    Lc7(line, 3145728, 0, 0, 8);
    for (i = 0; i < 4; i++) {
        AcChipSetup(&c, AC_FAM_MCS78, dev, 0, 64);
        c.Channel = (AC_U8)(i + 1);
        step = 0;
        CHECK(Step(&c, AC_OP_INIT, 0, 0, &step, 1, 0, 0, &s, &state) == AC_STEP_SEND &&
              Is(&s, 0xC0, 0x0D, 0, control[i], 1));
        step = 2;
        CHECK(Step(&c, AC_OP_INIT, 0, 0, &step, 1, 0, 0, &s, &state) == AC_STEP_SEND &&
              Is(&s, 0x40, 0x0E, 1, dcr[i], 0));
        step = 6;
        CHECK(Step(&c, AC_OP_INIT, 0, 0, &step, 1, 0, 0, &s, &state) == AC_STEP_SEND &&
              Is(&s, 0x40, 0x0E, 0xFF, zlp[i], 0));
        step = 0;
        CHECK(Step(&c, UCOP_LINE_CODING, 0, line, &step, 1, 0, 0, &s, &state) == AC_STEP_SEND &&
              Is(&s, 0xC0, 0x0D, 0, sp[i], 1));
        step = 2;
        CHECK(Step(&c, UCOP_LINE_CODING, 0, line, &step, 1, &reply, 1, &s, &state) == AC_STEP_SEND &&
              Is(&s, 0x40, 0x0E, (AC_U16)(((i + 1) << 8) | 0x83), 3, 0));
    }
    for (i = 0; i < 2; i++) {
        AcChipSetup(&c, AC_FAM_MCS77, dev, 0, 64);
        c.Channel = (AC_U8)(i + 2);
        reply = 0xA0;
        step = 0;
        CHECK(Step(&c, UCOP_FLOW, UCIF_FLOW_CTS | UCIF_FLOW_RTS, 0,
                   &step, 1, 0, 0, &s, &state) == AC_STEP_SEND);
        step = 1;
        CHECK(Step(&c, UCOP_FLOW, 0, 0, &step, 1, 0, 0, &s, &state) == AC_STEP_SEND &&
              Is(&s, 0xC0, 0x0D, 0, 8, 1));
        step = 2;
        CHECK(Step(&c, UCOP_FLOW, 0, 0, &step, 1, &reply, 1, &s, &state) == AC_STEP_SEND &&
              Is(&s, 0x40, 0x0E, (AC_U16)(i ? 0xA1 : 0xA2), 8, 0));
    }
}

static void MosChannelList(void)
{
    static const struct {
        AC_U16 Vendor, Product;
        int Family, Pairs, Count;
        AC_U8 Selectors[4];
    } models[] = {
        { 0x9710, 0x7840, AC_FAM_MCS78, 4, 4, { 1, 2, 3, 4 } },
        { 0x9710, 0x7820, AC_FAM_MCS78, 4, 2, { 1, 3 } },
        { 0x9710, 0x7720, AC_FAM_MCS77, 2, 2, { 2, 3 } },
        { 0x9710, 0x7715, AC_FAM_MCS7715, 2, 1, { 2 } },
        { 0x9710, 0x7843, AC_FAM_MCS78, 3, 3, { 1, 2, 3 } },
        { 0x0557, 0x2011, AC_FAM_MCS78, 4, 4, { 1, 2, 3, 4 } },
        { 0x0557, 0x7820, AC_FAM_MCS78, 4, 2, { 1, 3 } },
        { 0x110A, 0x2210, AC_FAM_MCS78, 4, 2, { 1, 3 } }
    };
    AC_FUNC f[4];
    B b;
    int i, j, pairs, pair, family;
    AC_PORT_LAYOUT layout;

    for (i = 0; i < (int)(sizeof(models) / sizeof(models[0])); i++) {
        int remap = models[i].Count == 2 && models[i].Family == AC_FAM_MCS78;

        family = AcChipFamily(models[i].Vendor, models[i].Product);
        CHECK(family == models[i].Family);
        pairs = models[i].Pairs;
        Cfg(&b, 1);
        If(&b, 0, 0, (AC_U8)(2 * pairs + 1), 0xFF, 0, 0);
        for (j = 0; j < pairs; j++) {
            Ep(&b, (AC_U8)(j + 1), 2, (AC_U16)(32 + j), 0);
            Ep(&b, (AC_U8)(0x81 + j), 2, (AC_U16)(64 + j), 0);
        }
        Ep(&b, 0x85, 3, 8, 4);
        Fix(&b);
        memset(f, 0, sizeof(f));
        CHECK(AcChipFindPorts(family, models[i].Product, b.b, b.n, f, 4) == models[i].Count);
        for (j = 0; j < models[i].Count; j++) {
            pair = remap && j == 1 ? 3 : family == AC_FAM_MCS7715 ? 1 : j;
            CHECK(f[j].BulkIn == 0x81 + pair && f[j].BulkOut == 1 + pair &&
                  f[j].InMax == 64 + pair && f[j].OutMax == 32 + pair);
            CHECK(f[j].CommIf == 0 && f[j].DataIf == 0 && f[j].NotifyEp == 0x85 &&
                  f[j].NotifyMax == 8 && f[j].NotifyInterval == 4 &&
                  (f[j].Flags & AC_F_SHARED_NOTIFY) && f[j].PortIndex == j &&
                  f[j].UartSelector == models[i].Selectors[j]);
        }
        CHECK(AcChipFindPorts(family, models[i].Product, b.b, b.n, f, models[i].Count - 1) == -1);
        b.b[9 + 3] = 1;
        CHECK(AcChipFindPorts(family, models[i].Product, b.b, b.n, f, 4) == -1);
        b.b[9 + 3] = 0;
        b.b[18 + 14 + 2] = b.b[18 + 2];
        CHECK(AcChipFindPorts(family, models[i].Product, b.b, b.n, f, 4) == -1);
        b.b[18 + 14 + 2] = 2;
        if (remap) {
            b.b[18 + 7 * 7 + 2] = 0x86;
            CHECK(AcReadPortLayout(b.b, b.n, &layout) == 0 &&
                  layout.NumIn == 4 && layout.In[1].Address == 0x82);
            CHECK(AcChipFindPorts(family, models[i].Product, b.b, b.n, f, 4) == -1);
            b.b[18 + 7 * 7 + 2] = 0x84;
            b.b[18 + 7 * 6 + 2] = 6;
            CHECK(AcReadPortLayout(b.b, b.n, &layout) == 0 &&
                  layout.NumOut == 4 && layout.Out[1].Address == 2);
            CHECK(AcChipFindPorts(family, models[i].Product, b.b, b.n, f, 4) == -1);
        }
    }
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcusrtvBody)
{
    GuardInit();
    TestDescriptors();
    TestFuzz();
    TestLine();
    TestNotify();
    TestQueues();
    TestPortNames();
    TestChipIds();
    TestNewFamilies();
    TestLaterBridges();
    TestFtdi();
    TestFtdiRevisions();
    TestPl2303();
    TestPl2303Revisions();
    TestPl2303Tb();
    TestCdcFailedBreak();
    TestCp210x();
    TestCh341();
    TestCdcSteps();
    TestVendorPorts();
    MosChannelList();
    MosChannelRegisters();
    TestCtsBits();
    printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "PASS", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
