/*
 * rdcumsib.h - the bridge between the port driver file rdcumsio.pdr and
 * the storage upper side to the I/O Supervisor in the WDM image (design
 * record 0034, section 2.12; roadmap question 885, the maintainers'
 * choice; questions 886 to 889): how the port driver asks the image for
 * the side's table, the table, the port driver's answers while it has no
 * table, and the ids of the child devnode the side makes for each unit.
 *
 * Pure: no header of any system, no lock, no allocation. Built into the
 * port driver, into the x86 image and into the host test alike.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUMSIB_H
#define RDCUMSIB_H

#ifdef __cplusplus
extern "C" {
#endif

/* The names the side's second build, in the UAS image, may not share with
   the storage image's (design record 0047, section 7; question 1053),
   each written once, from one build define: RDCUMS_IB_UAS for the UAS
   image and its port driver file rdcuasio.pdr, none for the storage
   image and rdcumsio.pdr. The image's named device, which stands for the
   session (rdcumsiv.c's holding device), narrow for the port driver and
   wide for the image; the port name each of the side's DCBs carries, 8
   characters space padded (rdcumsip.c, rdcumsiv.c); the prefix of a
   unit's child device's name (rdcumsiv.c); the child's two device ids
   (RdcuMsIbChildId); the port driver file's module and DDB name, 8
   characters, and its DRP's file name, 16 with its zeros (rdcumsio.c);
   the binary value under the front end's devnode's hardware key that
   holds the answer under WINWDM.386 (section 2.16, question 1122), narrow
   for the port driver and wide for the image. */
#if defined(RDCUMS_IB_UAS)
#define RDCUMS_IB_DEVICE_NAME   "\\Device\\RdcuUasIos"
#define RDCUMS_IB_DEVICE_NAMEW  L"\\Device\\RdcuUasIos"
#define RDCUMS_IB_PORT_NAME     "RDCUUAS "
#define RDCUMS_IB_CHILD_PREFIXW L"\\Device\\RdcuUasU"
#define RDCUMS_IB_ID_DISK_NAME  "RDCUUAS\\IosDisk"
#define RDCUMS_IB_ID_CD_NAME    "RDCUUAS\\IosCdRom"
#define RDCUMS_IB_MODULE        'R', 'D', 'C', 'U', 'A', 'S', 'I', 'O'
#define RDCUMS_IB_DRP_NAME      'R', 'D', 'C', 'U', 'A', 'S', 'I', 'O', '.', 'P', 'D', 'R', 0, 0, 0, 0
#define RDCUMS_IB_VALUE_NAME    "RdcUsbUasSide"
#define RDCUMS_IB_VALUE_NAMEW   L"RdcUsbUasSide"
#else
#define RDCUMS_IB_DEVICE_NAME   "\\Device\\RdcuMscIos"
#define RDCUMS_IB_DEVICE_NAMEW  L"\\Device\\RdcuMscIos"
#define RDCUMS_IB_PORT_NAME     "RDCUMSC "
#define RDCUMS_IB_CHILD_PREFIXW L"\\Device\\RdcuMsU"
#define RDCUMS_IB_ID_DISK_NAME  "RDCUMS\\GenDisk"
#define RDCUMS_IB_ID_CD_NAME    "RDCUMS\\GenCdRom"
#define RDCUMS_IB_MODULE        'R', 'D', 'C', 'U', 'M', 'S', 'I', 'O'
#define RDCUMS_IB_DRP_NAME      'R', 'D', 'C', 'U', 'M', 'S', 'I', 'O', '.', 'P', 'D', 'R', 0, 0, 0, 0
#define RDCUMS_IB_VALUE_NAME    "RdcUsbStorageSide"
#define RDCUMS_IB_VALUE_NAMEW   L"RdcUsbStorageSide"
#endif

/* The control code the port driver sends the image's named device at its
   first AEP_INITIALIZE, through NTKERN, for the side's table (question
   886): CTL_CODE(FILE_DEVICE_UNKNOWN, 8D0h, METHOD_BUFFERED,
   FILE_ANY_ACCESS), its answer an RDCUMS_IB_VALUE in the output buffer.
   The device's name is written with no suffix, since the port driver
   pushes it in its assembly. */
#define RDCUMS_IB_IOCTL         0x00222340
#define RDCUMS_IB_MAGIC         0x42534D52UL    /* 'RMSB' */
#define RDCUMS_IB_VERSION       1UL

/* The calling convention both sides of the bridge use: the C one, which
   the I/O Supervisor uses for its own entries. */
#if defined(_MSC_VER) || defined(__WATCOMC__)
#define RDCUMS_IB_CALL __cdecl
#else
#define RDCUMS_IB_CALL
#endif

/* The side's table, a constant of the image's that stands for the
   session (the image is held, record 0034, section 2.3). Aer is given
   every event the I/O Supervisor sends the port driver, the AEP as the
   I/O Supervisor gave it, and the port driver's ILB, which the I/O
   Supervisor filled at the port driver's registration; it writes the AEP's
   result (and at AEP_INITIALIZE its DDB) itself. */
typedef struct RdcuMsIbSide {
    unsigned long   Magic;          /* RDCUMS_IB_MAGIC */
    unsigned long   Version;        /* RDCUMS_IB_VERSION */
    unsigned long   Size;           /* sizeof(RDCUMS_IB_SIDE) */
    void (RDCUMS_IB_CALL *Aer)(void *Aep, void *Ilb);
} RDCUMS_IB_SIDE;

#if defined(RDCUMS_WD_BOOT) || defined(RDCUMS_PDR_BOOT)
#include "rdcumsbr.h"

/* Private extension for the paired storage images. After Publish, the
   PDR owns the route. A matched IOP dequeued after Publish uses the
   resident route, while ordinary AERs still use the base side table
   until the critical-shutdown AEP. */
typedef void (RDCUMS_IB_CALL *RDCUMS_IB_REQUEST)(void *);
typedef struct RdcuMsIbBoot {
    RDCUMS_IB_REQUEST Entry;
    void (RDCUMS_IB_CALL *Attach)(void *, RDCUMS_IB_REQUEST);
    void (RDCUMS_IB_CALL *Hold)(int);
    int (RDCUMS_IB_CALL *Idle)(void);
    void (RDCUMS_IB_CALL *Publish)(const RDCUMS_BR *, const RDCU_MSBV_LINK *,
                                  RDCU_MSBV_SERVICE, void *);
} RDCUMS_IB_BOOT;
/* A larger output buffer opts in. The reply still contains only the
   ordinary value, so either generation can talk to the other. */
#define RDCUMS_IB_BOOT_ROOM (sizeof(RDCUMS_IB_VALUE) + sizeof(unsigned long))
typedef struct RdcuMsIbBootSide {
    RDCUMS_IB_SIDE Base;
    void (RDCUMS_IB_CALL *Install)(const RDCUMS_IB_BOOT *);
} RDCUMS_IB_BOOT_SIDE;
#endif

/* The answer's bytes. */
typedef struct RdcuMsIbValue {
    unsigned long   Magic;          /* RDCUMS_IB_MAGIC */
    unsigned long   Version;        /* RDCUMS_IB_VERSION */
    const RDCUMS_IB_SIDE *Side;
} RDCUMS_IB_VALUE;

/* The answer given for a table. */
void RdcuMsIbValue(const RDCUMS_IB_SIDE *Side, RDCUMS_IB_VALUE *Value);

/* The table an answer names, or NULL: its length, its magic and
   version, and the table's own magic, version and size all checked. */
const RDCUMS_IB_SIDE *RdcuMsIbCheck(const void *Value, unsigned long Length);

/* The port driver's answer to an event while no table is known (question
   887): AEP_INITIALIZE failure (the devnode not taken), AEP_DEVICE_INQUIRY
   no more devices, AEP_IOP_TIMEOUT failure, a request for an answer
   (AEP_ASSOCIATE_DCB and every number past AEP_POWER_MESSAGE but the
   notices) failure, every notice success. The same numbers as rdcumsis.h's. */
unsigned int RdcuMsIbDefault(unsigned int Func);

/* The ids of a unit's child devnode (question 888), for IRP_MN_QUERY_ID:
   Which 0 the device id, 1 the hardware ids, 2 the compatible ids, 3 the
   instance id. Kind is rdcumsip.h's RDCUMS_IP_DISK or RDCUMS_IP_CD, Number
   the unit's number (0 to 15). The characters, with their terminating
   zeros (two for the lists), are written to Out as far as Room holds them
   (Room 0 and Out NULL to ask the count); the count of characters with
   the zeros is returned, 0 for an id the child has not (the compatible
   ids, an unknown kind, a number past 99 or another Which). */
#define RDCUMS_IB_ID_DEVICE     0U
#define RDCUMS_IB_ID_HARDWARE   1U
#define RDCUMS_IB_ID_COMPATIBLE 2U
#define RDCUMS_IB_ID_INSTANCE   3U
unsigned int RdcuMsIbChildId(unsigned int Kind, unsigned int Number, unsigned int Which,
                             unsigned short *Out, unsigned int Room);

/* Section 2.16, the side under WINWDM.386, which gives no NTKERN
   service (questions 1120 to 1122). */

/* Which loader a software key names: Value the bytes of its DevLoader
   value as read (a REG_SZ, its zero included or not), Length their count.
   "*NTKERN" NTKERN, "*WDMKIT" WINWDM.386, in any case, nothing but zeros
   after the name; anything else, an empty value or none, NONE (question
   1120). */
#define RDCUMS_IB_HOST_NONE     0U
#define RDCUMS_IB_HOST_NTKERN   1U
#define RDCUMS_IB_HOST_WINWDM   2U
unsigned int RdcuMsIbHost(const char *Value, unsigned long Length);

/* The registry path DriverEntry is given (UTF-16, Bytes its length in
   bytes, as a UNICODE_STRING holds it) in ASCII with its zero, for VMM's
   registry services: 1 if every character is 01h to 7Fh, the path is not
   empty and it fits in Room bytes with its zero, else 0 and Out[0] zero
   where Room allows. */
int RdcuMsIbPathAnsi(const unsigned short *Path, unsigned long Bytes, char *Out, unsigned long Room);

/* Whether a child's driver key name (UTF-16, as IoGetDeviceProperty gives
   DevicePropertyDriverKeyName, WideBytes its bytes) and a devnode's Driver
   value (ASCII, as CONFIGMG reads it, AnsiBytes its bytes) are the same
   name (question 1121): each taken to its first zero or its end, neither
   empty, every character 01h to 7Fh, the same length and the same letters
   in any case. */
int RdcuMsIbSameKey(const unsigned short *Wide, unsigned long WideBytes, const char *Ansi, unsigned long AnsiBytes);

/* The port driver's route at an AEP_INITIALIZE (question 1122): Parent
   the loader the devnode's parent's software key names (RdcuMsIbHost),
   Kept the loader whose table the port driver keeps, NONE while it keeps
   none. With none kept, NTKERN asked as section 2.12 has it for an NTKERN
   parent, the value read for a WINWDM.386 parent; with one kept, the event
   passed to it for a parent of the same loader; anything else refused, the
   devnode not taken. */
#define RDCUMS_IB_ROUTE_REFUSE  0U
#define RDCUMS_IB_ROUTE_NTKERN  1U
#define RDCUMS_IB_ROUTE_VALUE   2U
#define RDCUMS_IB_ROUTE_KEPT    3U
unsigned int RdcuMsIbRoute(unsigned int Parent, unsigned int Kept);

/* Whether Bytes bytes from Address lie in the system arena, C0000000h and
   above, with no wrap past 4 GB and Bytes not 0: the port driver's check
   of a table address read from the registry before it reads the table
   (question 1122). */
#define RDCUMS_IB_SYSTEM_ARENA  0xC0000000UL
int RdcuMsIbInSystem(unsigned long Address, unsigned long Bytes);

#ifdef __cplusplus
}
#endif

#endif
