/*
 * rdcumsin.c - host test of the names of the storage upper side to the I/O
 * Supervisor that its second build, in the UAS image, may not share with
 * the storage image's (design record 0047, section 7; question 1053):
 * rdcumsib.h's names, the child ids of src/basic/storage/rdcumsib.c and
 * the port name in the DCB fields of rdcumsip.c, built twice, without
 * RDCUMS_IB_UAS (the storage image's) and with it (the UAS image's), each
 * set checked against the record's list, written here and not taken from
 * the header: the named device, narrow and wide; the port name; the child
 * devices' prefix; the disk's and the CD's ids, the device id with one
 * zero and the hardware ids with two; the port driver file's module and
 * its DRP's file name.
 *
 * Built and run by scripts/test-msxp.ps1. A host test's code: it uses the
 * C library.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcumsib.h"
#include "rdcumsip.h"

#if defined(RDCUMS_IB_UAS)
#define WANT_SET        "the UAS image's"
#define WANT_DEVICE     "\\Device\\RdcuUasIos"
#define WANT_PORT       "RDCUUAS "
#define WANT_PREFIX     "\\Device\\RdcuUasU"
#define WANT_DISK       "RDCUUAS\\IosDisk"
#define WANT_CD         "RDCUUAS\\IosCdRom"
#define WANT_MODULE     "RDCUASIO"
#else
#define WANT_SET        "the storage image's"
#define WANT_DEVICE     "\\Device\\RdcuMscIos"
#define WANT_PORT       "RDCUMSC "
#define WANT_PREFIX     "\\Device\\RdcuMsU"
#define WANT_DISK       "RDCUMS\\GenDisk"
#define WANT_CD         "RDCUMS\\GenCdRom"
#define WANT_MODULE     "RDCUMSIO"
#endif

static int Checks;
static int Failures;

static void Check(int ok, const char *what)
{
    Checks++;
    if (!ok) {
        Failures++;
        printf("FAIL: %s (%s)\n", what, WANT_SET);
    }
}

/* A wide string equal to an ASCII one, its zero included. */
static int SameWide(const unsigned short *w, const char *a)
{
    size_t i;

    for (i = 0; a[i] != 0; i++) {
        if (w[i] != (unsigned short)(unsigned char)a[i]) {
            return 0;
        }
    }
    return w[i] == 0;
}

/* An id as RdcuMsIbChildId writes it: its characters, then Zeros zeros. */
static int SameId(unsigned int kind, unsigned int which, const char *want, unsigned int zeros)
{
    unsigned short id[64];
    unsigned int n = (unsigned int)strlen(want);
    unsigned int i;

    memset(id, 0x55, sizeof(id));
    if (RdcuMsIbChildId(kind, 0, which, id, 64) != n + zeros) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        if (id[i] != (unsigned short)(unsigned char)want[i]) {
            return 0;
        }
    }
    for (i = n; i < n + zeros; i++) {
        if (id[i] != 0) {
            return 0;
        }
    }
    return id[n + zeros] == 0x5555;
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcumsinBody)
{
    static const unsigned short wideDevice[] = RDCUMS_IB_DEVICE_NAMEW;
    static const unsigned short widePrefix[] = RDCUMS_IB_CHILD_PREFIXW;
    static const char module[8] = { RDCUMS_IB_MODULE };
    static const char drp[16] = { RDCUMS_IB_DRP_NAME };
    char wantDrp[16];
    RDCUMS_UNIT_INFO u;
    RDCUMS_IP_DCB d;

    Check(strcmp(RDCUMS_IB_DEVICE_NAME, WANT_DEVICE) == 0, "the named device, narrow");
    Check(SameWide(wideDevice, WANT_DEVICE), "the named device, wide");
    Check(sizeof(RDCUMS_IB_PORT_NAME) == 9 && memcmp(RDCUMS_IB_PORT_NAME, WANT_PORT, 9) == 0,
          "the port name, 8 characters");
    Check(SameWide(widePrefix, WANT_PREFIX), "the child devices' prefix");
    Check(SameId(RDCUMS_IP_DISK, RDCUMS_IB_ID_DEVICE, WANT_DISK, 1), "the disk child's device id");
    Check(SameId(RDCUMS_IP_DISK, RDCUMS_IB_ID_HARDWARE, WANT_DISK, 2), "the disk child's hardware ids");
    Check(SameId(RDCUMS_IP_CD, RDCUMS_IB_ID_DEVICE, WANT_CD, 1), "the CD child's device id");
    Check(SameId(RDCUMS_IP_CD, RDCUMS_IB_ID_HARDWARE, WANT_CD, 2), "the CD child's hardware ids");
    Check(memcmp(module, WANT_MODULE, 8) == 0, "the port driver file's module and DDB name");
    memset(wantDrp, 0, sizeof(wantDrp));
    memcpy(wantDrp, WANT_MODULE, 8);
    memcpy(wantDrp + 8, ".PDR", 4);
    Check(memcmp(drp, wantDrp, 16) == 0, "its DRP's file name, its zeros after it");
    memset(&u, 0, sizeof(u));
    memset(u.Inquiry, ' ', sizeof(u.Inquiry));
    u.BlockSize = 512;
    u.LastLba = 99;
    u.LastLbaLow = 99;
    u.MediumReady = 1;
    memset(&d, 0, sizeof(d));
    RdcuMsIpDcb(&u, RDCUMS_IP_DISK, &d);
    Check(memcmp(d.PortName, WANT_PORT, 8) == 0, "the port name in the DCB fields");
    printf("rdcumsin (%s names): %d checks, %d failures\n", WANT_SET, Checks, Failures);
    return Failures != 0;
}
