/*
 * rdcumsib.c - the bridge's pure part (rdcumsib.h; design record 0034,
 * sections 2.12 and 2.16): the value the image writes and the port
 * driver checks, the port driver's answers while it has no table, the
 * child devnode's ids, and under WINWDM.386 the host by its loader, the
 * driver key names' match and the table address's extent.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcumsib.h"

/* AEP numbers and results (Windows 95 DDK, INC32\AEP.H; the Windows 98
   DDK's AEP.H for 22 to 28): as rdcumsis.h has them. */
#define IB_AEP_INITIALIZE       0U
#define IB_AEP_CONFIG_DCB       3U
#define IB_AEP_IOP_TIMEOUT      5U
#define IB_AEP_DEVICE_INQUIRY   6U
#define IB_AEP_SUCCESS          0U
#define IB_AEP_NO_MORE_DEVICES  2U
#define IB_AEP_FAILURE          0xFFFFU

/* The kinds (rdcumsip.h). */
#define IB_DISK                 1U
#define IB_CD                   2U

void RdcuMsIbValue(const RDCUMS_IB_SIDE *Side, RDCUMS_IB_VALUE *Value)
{
    Value->Magic = RDCUMS_IB_MAGIC;
    Value->Version = RDCUMS_IB_VERSION;
    Value->Side = Side;
}

const RDCUMS_IB_SIDE *RdcuMsIbCheck(const void *Value, unsigned long Length)
{
    const RDCUMS_IB_VALUE *v = (const RDCUMS_IB_VALUE *)Value;
    const RDCUMS_IB_SIDE *s;
    unsigned long size = sizeof(RDCUMS_IB_SIDE);

    if (v == 0 || Length != (unsigned long)sizeof(RDCUMS_IB_VALUE)) {
        return 0;
    }
    if (v->Magic != RDCUMS_IB_MAGIC || v->Version != RDCUMS_IB_VERSION || v->Side == 0) {
        return 0;
    }
    s = v->Side;
#if defined(RDCUMS_WD_BOOT) || defined(RDCUMS_PDR_BOOT)
    if (s->Size == sizeof(RDCUMS_IB_BOOT_SIDE)) {
        size = sizeof(RDCUMS_IB_BOOT_SIDE);
    }
#endif
    if (s->Magic != RDCUMS_IB_MAGIC || s->Version != RDCUMS_IB_VERSION ||
        s->Size != size || s->Aer == 0) {
        return 0;
    }
    return s;
}

unsigned int RdcuMsIbDefault(unsigned int Func)
{
    switch (Func) {
    case IB_AEP_INITIALIZE:
    case IB_AEP_IOP_TIMEOUT:
        return IB_AEP_FAILURE;
    case IB_AEP_DEVICE_INQUIRY:
        return IB_AEP_NO_MORE_DEVICES;
    case 1U:    /* AEP_SYSTEM_CRIT_SHUTDOWN */
    case 2U:    /* AEP_BOOT_COMPLETE */
    case IB_AEP_CONFIG_DCB:     /* another's DCB, left as it is */
    case 4U:    /* AEP_UNCONFIG_DCB */
    case 7U:    /* the timer events, AEP_HALF_SEC to AEP_4_SECS */
    case 8U:
    case 9U:
    case 10U:
    case 13U:   /* AEP_REAL_MODE_HANDOFF */
    case 14U:   /* AEP_SYSTEM_SHUTDOWN */
    case 15U:   /* AEP_UNINITIALIZE */
    case 16U:   /* AEP_DCB_LOCK */
    case 17U:   /* AEP_MOUNT_NOTIFY */
    case 18U:   /* AEP_CREATE_VRP */
    case 19U:   /* AEP_DESTROY_VRP */
    case 20U:   /* AEP_REFRESH_DRIVE */
    case 21U:   /* AEP_PEND_UNCONFIG_DCB */
    case 22U:   /* AEP_1E_VEC_UPDATE */
    case 26U:   /* AEP_SYSTEM_REBOOT */
    case 28U:   /* AEP_POWER_MESSAGE */
        return IB_AEP_SUCCESS;
    default:
        return IB_AEP_FAILURE;
    }
}

/* Appends the ASCII of s to Out at *n, counting what does not fit. */
static void IbPut(const char *s, unsigned short *Out, unsigned int Room, unsigned int *n)
{
    while (*s != 0) {
        if (*n < Room) {
            Out[*n] = (unsigned short)(unsigned char)*s;
        }
        (*n)++;
        s++;
    }
}

unsigned int RdcuMsIbChildId(unsigned int Kind, unsigned int Number, unsigned int Which,
                             unsigned short *Out, unsigned int Room)
{
    const char *id;
    char num[4];
    unsigned int n = 0;
    unsigned int zeros;

    if (Kind == IB_DISK) {
        id = RDCUMS_IB_ID_DISK_NAME;
    } else if (Kind == IB_CD) {
        id = RDCUMS_IB_ID_CD_NAME;
    } else {
        return 0;
    }
    switch (Which) {
    case RDCUMS_IB_ID_DEVICE:
        IbPut(id, Out, Room, &n);
        zeros = 1;
        break;
    case RDCUMS_IB_ID_HARDWARE:
        IbPut(id, Out, Room, &n);
        zeros = 2;
        break;
    case RDCUMS_IB_ID_INSTANCE:
        if (Number > 99U) {
            return 0;
        }
        if (Number >= 10U) {
            num[0] = (char)('0' + Number / 10U);
            num[1] = (char)('0' + Number % 10U);
            num[2] = 0;
        } else {
            num[0] = (char)('0' + Number);
            num[1] = 0;
        }
        IbPut(num, Out, Room, &n);
        zeros = 1;
        break;
    default:
        return 0;
    }
    while (zeros-- != 0) {
        if (n < Room) {
            Out[n] = 0;
        }
        n++;
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* Section 2.16: the side under WINWDM.386                            */
/* ------------------------------------------------------------------ */

static unsigned int IbUpper(unsigned int c)
{
    return (c >= 'a' && c <= 'z') ? c - ('a' - 'A') : c;
}

/* Whether Value (Length bytes) is Name in any case, followed by nothing
   but zeros. */
static int IbIsName(const char *Value, unsigned long Length, const char *Name)
{
    unsigned long i;

    for (i = 0; Name[i] != 0; i++) {
        if (i >= Length || IbUpper((unsigned char)Value[i]) != IbUpper((unsigned char)Name[i])) {
            return 0;
        }
    }
    for (; i < Length; i++) {
        if (Value[i] != 0) {
            return 0;
        }
    }
    return 1;
}

unsigned int RdcuMsIbHost(const char *Value, unsigned long Length)
{
    if (Value == 0 || Length == 0) {
        return RDCUMS_IB_HOST_NONE;
    }
    if (IbIsName(Value, Length, "*NTKERN")) {
        return RDCUMS_IB_HOST_NTKERN;
    }
    if (IbIsName(Value, Length, "*WDMKIT")) {
        return RDCUMS_IB_HOST_WINWDM;
    }
    return RDCUMS_IB_HOST_NONE;
}

int RdcuMsIbPathAnsi(const unsigned short *Path, unsigned long Bytes, char *Out, unsigned long Room)
{
    unsigned long n = Bytes / 2UL;
    unsigned long i;

    if (Out == 0 || Room == 0) {
        return 0;
    }
    Out[0] = 0;
    if (Path == 0 || n == 0 || n >= Room) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        if (Path[i] == 0 || Path[i] > 0x7FU) {
            Out[0] = 0;
            return 0;
        }
        Out[i] = (char)Path[i];
    }
    Out[n] = 0;
    return 1;
}

int RdcuMsIbSameKey(const unsigned short *Wide, unsigned long WideBytes, const char *Ansi, unsigned long AnsiBytes)
{
    unsigned long nw = 0;
    unsigned long na = 0;
    unsigned long i;

    if (Wide == 0 || Ansi == 0) {
        return 0;
    }
    while (nw < WideBytes / 2UL && Wide[nw] != 0) {
        nw++;
    }
    while (na < AnsiBytes && Ansi[na] != 0) {
        na++;
    }
    if (nw == 0 || nw != na) {
        return 0;
    }
    for (i = 0; i < nw; i++) {
        unsigned int a = (unsigned char)Ansi[i];

        if (Wide[i] > 0x7FU || a > 0x7FU || IbUpper(Wide[i]) != IbUpper(a)) {
            return 0;
        }
    }
    return 1;
}

int RdcuMsIbInSystem(unsigned long Address, unsigned long Bytes)
{
    if (Bytes == 0 || Address < RDCUMS_IB_SYSTEM_ARENA) {
        return 0;
    }
    return (0xFFFFFFFFUL - Address) >= (Bytes - 1UL);
}

unsigned int RdcuMsIbRoute(unsigned int Parent, unsigned int Kept)
{
    if (Parent != RDCUMS_IB_HOST_NTKERN && Parent != RDCUMS_IB_HOST_WINWDM) {
        return RDCUMS_IB_ROUTE_REFUSE;
    }
    if (Kept == RDCUMS_IB_HOST_NONE) {
        return Parent == RDCUMS_IB_HOST_NTKERN ? RDCUMS_IB_ROUTE_NTKERN : RDCUMS_IB_ROUTE_VALUE;
    }
    return Kept == Parent ? RDCUMS_IB_ROUTE_KEPT : RDCUMS_IB_ROUTE_REFUSE;
}
