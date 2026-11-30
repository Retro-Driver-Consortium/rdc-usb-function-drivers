/*
 * rdcuprmp.c - the port monitor's part with no system header (design record
 * 0040, section 4.2; rdcuprmp.h). Pure: no header of any system, no
 * allocation, no call into the front end. usb-wdm-free's usbprnmn.c has the
 * same decisions inside its Windows part (commit 8f8ad83).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuprmp.h"

#if RDCUPR_PORT_MAX < 1 || RDCUPR_PORT_MAX > 255
#error "RDCUPR_PORT_MAX outside the port set's one-byte bit map"
#endif

static int PmInRange(unsigned long n)
{
    return n >= 1 && n <= RDCUPR_PORT_MAX;
}

void RdcuPmClear(unsigned char *used)
{
    unsigned long i;

    for (i = 0; i <= (RDCUPR_PORT_MAX >> 3); i++)
        used[i] = 0;
}

void RdcuPmMark(unsigned char *used, unsigned long n)
{
    if (PmInRange(n))
        used[n >> 3] |= (unsigned char)(1u << (n & 7));
}

int RdcuPmUsed(const unsigned char *used, unsigned long n)
{
    if (!PmInRange(n))
        return 0;
    return (used[n >> 3] & (unsigned char)(1u << (n & 7))) != 0;
}

unsigned long RdcuPmCount(const unsigned char *used)
{
    unsigned long n, count = 0;

    for (n = 1; n <= RDCUPR_PORT_MAX; n++)
        if (RdcuPmUsed(used, n))
            count++;
    return count;
}

unsigned long RdcuPmRetryMs(unsigned long v)
{
    unsigned long ms;

    if (v == 0)
        return 0;
    if (v <= RDCUPM_TIMEOUT_MAX_MS / 1000)     /* 1 to 3600: seconds, as documented */
        ms = v * 1000;
    else if (v < 1000000)                       /* 3601 to 999999: milliseconds */
        ms = v;
    else                                        /* 1000000 and up: as 98 SE gave it */
        ms = v / 1000;
    if (ms < RDCUPM_TIMEOUT_MIN_MS || ms > RDCUPM_TIMEOUT_MAX_MS)
        return 0;
    return ms;
}

unsigned long RdcuPmWriteMs(unsigned long retryMs, unsigned long ctoWriteMs)
{
    if (retryMs)
        return retryMs;
    if (ctoWriteMs >= RDCUPM_TIMEOUT_MIN_MS && ctoWriteMs <= RDCUPM_TIMEOUT_MAX_MS)
        return ctoWriteMs;
    return RDCUPM_WRITE_DEFAULT_MS;
}

unsigned long RdcuPmReadMs(unsigned long ctoReadMs)
{
    return ctoReadMs ? ctoReadMs : RDCUPM_READ_DEFAULT_MS;
}

unsigned long RdcuPmError(int coreStatus)
{
    return coreStatus == RDCUPR_ERR_PAPER ? RDCUPM_ERR_PAPER : RDCUPM_ERR_NOT_READY;
}
