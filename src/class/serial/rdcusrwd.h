/*
 * rdcusrwd.h - the serial WDM front end's side table (design record 0038,
 * section 2; roadmap tasks 9.1 and 9.2): what the front end, rdcusrwd.c,
 * gives the upper side the platform check chose: the NT COM port side on
 * NT (rdcusrnt.c, both images), the VCOMM side under VMM (record 0013, section
 * 7.1; record 0038, step 2), or the log side, which names each port in
 * the log and does nothing else.
 *
 * Includes rdcusrif.h only; no kit header (the side's device and request
 * are passed as opaque pointers, a DEVICE_OBJECT and an IRP).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUSRWD_H
#define RDCUSRWD_H

#include "rdcusrif.h"

/* What each image holds (record 0038, section 13): the x86 image has the
   NT side, the VCOMM side (95, 98 and ME) and the NT 3.1 to 4.0 parts
   that are hosted by rdc-winwdm's WDMHOST.SYS; the amd64 image (XP x64
   and 7 x64) has the NT side alone, with native Plug and Play children.
   The files test these names, not the processor. */
#if defined(_X86_)
#define RDCUSR_HAS_NT_SIDE  1
#define RDCUSR_HAS_VCOMM    1
#define RDCUSR_HAS_WDMHOST  1
#elif defined(_AMD64_)
#define RDCUSR_HAS_NT_SIDE  1
#define RDCUSR_HAS_VCOMM    0   /* no VMM on a 64-bit system */
#define RDCUSR_HAS_WDMHOST  0   /* WDMHOST.SYS is x86 alone */
#else
#error rdcuser.sys is built for x86 and amd64 alone
#endif

/* The most ports of one function the front end passes up: the core's
   AC_MAX_FUNCS (rdcusrac.h). */
#define RDCUSR_WD_PORTS     4

typedef struct RdcuSrWdSide {
    const char *Name;
    /* DriverEntry, once, the dispatch table set: the side's own setup; a
       status other than 0 (STATUS_SUCCESS) fails DriverEntry with it.
       PASSIVE_LEVEL. NULL: nothing to do. */
    long (*Begin)(void *Driver, const void *RegistryPath);
    /* Asked first by every dispatch routine: nonzero when the request is
       on a device of the side's own and the side has taken it, *Status its
       answer. Any dispatch IRQL. NULL: takes none. */
    int (*Request)(void *Device, void *Irp, long *Status);
    /* A port of a started function, after the core's Attach, in port
       order; MinPort is the setting RdcUsbSerialMinPort. PASSIVE_LEVEL, in
       the start request. */
    void (*Arrived)(void *Fe, const RDCUSR_PORT_INFO *Info, unsigned long MinPort);
    /* Before the host is stopped: the side admits no entry of the port from
       now and returns once those it admitted have returned (record 0013,
       section 16.2). PASSIVE_LEVEL. */
    void (*Leaving)(void *Fe, RDCUSR_PORT *Port);
    /* After the host is stopped (Detach returned): the port block is valid
       only while a session holds it. PASSIVE_LEVEL. */
    void (*Left)(void *Fe, RDCUSR_PORT *Port);
    /* Nonzero: DriverUnload is cleared once Begin has succeeded. */
    int Pinned;
} RDCUSR_WD_SIDE;

/* The side the front end chose at DriverEntry (for the log and the host
   test). Context: any, after DriverEntry. */
const RDCUSR_WD_SIDE *RdcuSrWdSide(void);

/* The NT side (rdcusrnt.c), in both images. */
extern const RDCUSR_WD_SIDE RdcuSrNtSide;

/* The VCOMM side (rdcusrvw.c, rdcusrvp.c, rdcusrvx.c), in the x86 image:
   chosen at DriverEntry under VMM, and serving a device only when its
   driver key holds RdcUsbSerialVcomm 1 at its start (record 0013,
   section 7.1; record 0038, section 10). */
extern const RDCUSR_WD_SIDE RdcuSrVxSide;

struct _DEVICE_OBJECT;
struct _IRP;
struct RdcuClDev;

/* The bound function's identity inputs, valid during its Arrived call. */
struct RdcuClDev *RdcuSrWdIdentityContext(void *Fe, struct _DEVICE_OBJECT **Pdo,
                                        struct _DEVICE_OBJECT **Lower, const RDCUSR_PORT_INFO *Info,
                                        int *MosChannels);

void RdcuSrVwInit(void);
int RdcuSrVwRequest(void *Device, void *Request, long *Status);
int RdcuSrVwIsNtChild(struct _DEVICE_OBJECT *Pdo);
long RdcuSrVwAddChild(struct _DRIVER_OBJECT *Driver, struct _DEVICE_OBJECT *Pdo);
struct AC_PORT_CHOICE;
long RdcuSrNtChildStart(const RDCUSR_PORT_INFO *Info, struct AC_PORT_CHOICE *Choice,
                        struct _DEVICE_OBJECT *Fdo, const unsigned short *Name, unsigned long *Number);
void RdcuSrNtChildCommit(RDCUSR_PORT *Port);
int RdcuSrNtChildQuery(RDCUSR_PORT *Port, int Stop, int Query);
void RdcuSrNtChildStop(RDCUSR_PORT *Port);

/* PASSIVE_LEVEL, from the USB parent's start and unbind. */
#define RDCUSR_WD_SESSION_ID L'S'
#define RDCUSR_WD_ADAPTER_ID_CHARS 42
void RdcuSrVwIdentity(struct _DEVICE_OBJECT *Pdo, struct _DEVICE_OBJECT *Lower,
                      struct RdcuClDev *Dev, const RDCUSR_PORT_INFO *Info, int MosChannels, int Nt, unsigned short *Id);
long RdcuSrVwArrived(void *Fe, struct _DEVICE_OBJECT *Fdo, struct _DEVICE_OBJECT *Pdo,
                     const unsigned short *AdapterId, const RDCUSR_PORT_INFO *Info, int MosChannels,
                     unsigned long MinPort, int Nt);
void RdcuSrVwGone(void *Fe, struct _DEVICE_OBJECT *Pdo, int stopping);

/* PASSIVE_LEVEL, when all the native NT children are ready. */
void RdcuSrVwPublishNt(void *Fe, struct _DEVICE_OBJECT *Pdo);

/* PASSIVE_LEVEL, on the native NT parent's query-stop. */
int RdcuSrVwNtChildStarted(void *Fe);

/* PASSIVE_LEVEL, before passing the parent's BusRelations request down. */
long RdcuSrVwRelations(void *Fe, struct _IRP *Irp);

#endif /* RDCUSRWD_H */
