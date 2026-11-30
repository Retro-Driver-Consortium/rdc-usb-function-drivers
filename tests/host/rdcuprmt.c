/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcuprmt.c - host tests of rdcuprmp.c, the port monitor's part with no
 * system header (design record 0040, section 4.2): the port set, the write
 * limit from the spooler's two timeouts, and the error a short write
 * reports. Built and run by scripts/test-prnmon.ps1 with MSVC 6.0 and Open
 * Watcom 2.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include "rdcuprmp.h"
#include "rdcuprdi.h"    /* the monitor's copy of the device interface */
#include "rdcuprwd.h"    /* the front end's copy of the same interface */

static int g_Checks, g_Fails;

#define CHECK(c) do { g_Checks++; if (!(c)) { g_Fails++; \
    printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static void TestPortSet(void)
{
    unsigned char used[RDCUPR_PORT_MAX / 8 + 1];
    unsigned long n;

    RdcuPmClear(used);
    CHECK(RdcuPmCount(used) == 0);
    CHECK(!RdcuPmUsed(used, 1));
    CHECK(RdcuPrLowestFree(used) == 1);

    /* bit n of used[n >> 3], the printer core's own reading of the set */
    RdcuPmMark(used, 1);
    CHECK(used[0] == 0x02);
    CHECK(RdcuPmUsed(used, 1));
    CHECK(!RdcuPmUsed(used, 0));
    CHECK(RdcuPrLowestFree(used) == 2);
    RdcuPmMark(used, 7);
    CHECK(RdcuPrLowestFree(used) == 2);         /* ports 2 to 6 are still free */
    RdcuPmMark(used, 8);
    CHECK(used[1] == 0x01);
    CHECK(RdcuPmUsed(used, 8) && !RdcuPmUsed(used, 9));
    CHECK(RdcuPrLowestFree(used) == 2);
    CHECK(RdcuPmCount(used) == 3);

    /* outside 1 to RDCUPR_PORT_MAX: ignored, not a byte of its own */
    RdcuPmMark(used, 0);
    RdcuPmMark(used, RDCUPR_PORT_MAX + 1);
    RdcuPmMark(used, 0xFFFFFFFFUL);
    CHECK(used[0] == 0x82);
    CHECK(used[8] == 0);
    CHECK(RdcuPmCount(used) == 3);
    CHECK(!RdcuPmUsed(used, 0));
    CHECK(!RdcuPmUsed(used, RDCUPR_PORT_MAX + 1));

    RdcuPmMark(used, RDCUPR_PORT_MAX);
    CHECK(used[RDCUPR_PORT_MAX >> 3] == 0x01);
    CHECK(RdcuPmUsed(used, RDCUPR_PORT_MAX));
    CHECK(RdcuPmCount(used) == 4);

    /* marking one port twice counts it once */
    RdcuPmMark(used, RDCUPR_PORT_MAX);
    CHECK(RdcuPmCount(used) == 4);

    /* every port: no number left */
    RdcuPmClear(used);
    for (n = 1; n <= RDCUPR_PORT_MAX; n++)
        RdcuPmMark(used, n);
    CHECK(RdcuPmCount(used) == RDCUPR_PORT_MAX);
    CHECK(RdcuPrLowestFree(used) == 0);
    for (n = 1; n <= RDCUPR_PORT_MAX; n++)
        CHECK(RdcuPmUsed(used, n));
}

static void TestRetryMs(void)
{
    CHECK(RdcuPmRetryMs(0) == 0);
    CHECK(RdcuPmRetryMs(1) == 1000);                /* seconds, as documented */
    CHECK(RdcuPmRetryMs(45) == 45000);
    CHECK(RdcuPmRetryMs(999) == 999000);
    CHECK(RdcuPmRetryMs(3600) == 3600000);          /* the largest second value */
    CHECK(RdcuPmRetryMs(3601) == 3601);             /* milliseconds */
    CHECK(RdcuPmRetryMs(45000) == 45000);
    CHECK(RdcuPmRetryMs(999999) == 999999);
    CHECK(RdcuPmRetryMs(1000000) == 1000);          /* the larger unit's first */
    CHECK(RdcuPmRetryMs(3600001) == 3600);
    CHECK(RdcuPmRetryMs(45000000) == 45000);        /* 98 SE's 45 seconds */
    CHECK(RdcuPmRetryMs(4294967295UL) == 0);        /* 4.29e6 ms, past 1 hour */
    CHECK(RdcuPmRetryMs(3600000000UL) == 3600000);  /* 3.6e9 / 1000 ms, at 1 hour */
    CHECK(RdcuPmRetryMs(2000000) == 2000);
}

static void TestTimeouts(void)
{
    /* the printer's own value first */
    CHECK(RdcuPmWriteMs(45000, 0) == 45000);
    CHECK(RdcuPmWriteMs(1234, 5000) == 1234);
    /* else the spooler's, when it is 1 s to 1 hour in ms */
    CHECK(RdcuPmWriteMs(0, 45000) == 45000);
    CHECK(RdcuPmWriteMs(0, 1000) == 1000);
    CHECK(RdcuPmWriteMs(0, 3600000) == 3600000);
    /* else 45 s */
    CHECK(RdcuPmWriteMs(0, 0) == RDCUPM_WRITE_DEFAULT_MS);
    CHECK(RdcuPmWriteMs(0, 999) == RDCUPM_WRITE_DEFAULT_MS);
    CHECK(RdcuPmWriteMs(0, 3600001) == RDCUPM_WRITE_DEFAULT_MS);

    CHECK(RdcuPmReadMs(0) == RDCUPM_READ_DEFAULT_MS);
    CHECK(RdcuPmReadMs(500) == 500);
    CHECK(RdcuPmReadMs(4000000) == 4000000);        /* no bound, as usbprn */
}

static void TestError(void)
{
    CHECK(RdcuPmError(RDCUPR_ERR_PAPER) == 28);     /* ERROR_OUT_OF_PAPER */
    CHECK(RdcuPmError(RDCUPR_ERR_NONE) == 21);      /* ERROR_NOT_READY */
    CHECK(RdcuPmError(RDCUPR_ERR_OFFLINE) == 21);
    CHECK(RdcuPmError(RDCUPR_ERR_FAULT) == 21);
    CHECK(RdcuPmError(RDCUPR_ERR_TIMEOUT) == 21);
    CHECK(RdcuPmError(RDCUPR_ERR_GONE) == 21);
    CHECK(RdcuPmError(99) == 21);
}

/* The values compared are constants: read through a function so that no compiler calls a check
   unreachable. */
static unsigned long V(unsigned long x) { return x; }
#define VEQ(a, b) (V((unsigned long)(a)) == (unsigned long)(b))

/* The two headers of the device interface, the monitor's (rdcuprdi.h) and the front end's (rdcuprwd.h),
   are one interface written twice: every code, flag and field is the same. */
static void TestHeadersAgree(void)
{
    CHECK(VEQ(RDCUPR_IOCTL_GET_LPT_STATUS, IOCTL_USBPRINT_GET_LPT_STATUS));
    CHECK(VEQ(RDCUPR_IOCTL_GET_1284_ID, IOCTL_USBPRINT_GET_1284_ID));
    CHECK(VEQ(RDCUPR_IOCTL_VENDOR_SET_COMMAND, IOCTL_USBPRINT_VENDOR_SET_COMMAND));
    CHECK(VEQ(RDCUPR_IOCTL_VENDOR_GET_COMMAND, IOCTL_USBPRINT_VENDOR_GET_COMMAND));
    CHECK(VEQ(RDCUPR_IOCTL_SOFT_RESET, IOCTL_USBPRINT_SOFT_RESET));
    CHECK(VEQ(RDCUPR_IOCTL_SET_TIMEOUTS, IOCTL_USBPRN_SET_TIMEOUTS));
    CHECK(VEQ(RDCUPR_IOCTL_GET_INFO, IOCTL_USBPRN_GET_INFO));
    CHECK(VEQ(RDCUPR_INFO_VERSION, UP_INFO_VERSION));
    CHECK(VEQ(RDCUPR_F_PRESENT, UP_F_PRESENT) && VEQ(RDCUPR_F_BIDI, UP_F_BIDI));
    CHECK(VEQ(RDCUPR_F_1284_4, UP_F_1284_4) && VEQ(RDCUPR_F_STATUS_VALID, UP_F_STATUS_VALID));
    CHECK(VEQ(RDCUPR_F_WRITE_SHORT, UP_F_WRITE_SHORT) && VEQ(RDCUPR_F_RESET_OTHER, UP_F_RESET_OTHER));
    CHECK(VEQ(sizeof(RDCUPR_TIMEOUTS), sizeof(UP_TIMEOUTS)));
    CHECK(VEQ(offsetof(RDCUPR_TIMEOUTS, WriteMs), offsetof(UP_TIMEOUTS, WriteMs)));
    CHECK(VEQ(offsetof(RDCUPR_TIMEOUTS, ReadMs), offsetof(UP_TIMEOUTS, ReadMs)));
    CHECK(VEQ(sizeof(RDCUPR_INFO), sizeof(UP_INFO)));
    CHECK(VEQ(offsetof(RDCUPR_INFO, Version), offsetof(UP_INFO, Version)));
    CHECK(VEQ(offsetof(RDCUPR_INFO, Flags), offsetof(UP_INFO, Flags)));
    CHECK(VEQ(offsetof(RDCUPR_INFO, Vid), offsetof(UP_INFO, Vid)));
    CHECK(VEQ(offsetof(RDCUPR_INFO, Pid), offsetof(UP_INFO, Pid)));
    CHECK(VEQ(offsetof(RDCUPR_INFO, Interface), offsetof(UP_INFO, Interface)));
    CHECK(VEQ(offsetof(RDCUPR_INFO, Alternate), offsetof(UP_INFO, Alternate)));
    CHECK(VEQ(offsetof(RDCUPR_INFO, Protocol), offsetof(UP_INFO, Protocol)));
    CHECK(VEQ(offsetof(RDCUPR_INFO, LastStatus), offsetof(UP_INFO, LastStatus)));
    CHECK(VEQ(offsetof(RDCUPR_INFO, PortNumber), offsetof(UP_INFO, PortNumber)));
    CHECK(VEQ(offsetof(RDCUPR_INFO, LastWriteBytes), offsetof(UP_INFO, LastWriteBytes)));
    CHECK(VEQ(offsetof(RDCUPR_INFO, WriteMs), offsetof(UP_INFO, WriteMs)));
    CHECK(VEQ(offsetof(RDCUPR_INFO, ReadMs), offsetof(UP_INFO, ReadMs)));
    CHECK(VEQ(offsetof(RDCUPR_INFO, Description), offsetof(UP_INFO, Description)));
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuprmtBody)
{
    TestPortSet();
    TestRetryMs();
    TestTimeouts();
    TestError();
    TestHeadersAgree();
    printf("%d checks, %d failed\n", g_Checks, g_Fails);
    return g_Fails ? 1 : 0;
}
