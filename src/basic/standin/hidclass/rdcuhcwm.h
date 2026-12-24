/*
 * rdcuhcwm.h - the HID class stand-in's WDM file, its part with no system
 * header (design record 0023, section 10, step 3): what the WDM file
 * (rdcuhcwd.c) decides that a host test can read without a kernel.
 *
 *   - the layouts and request codes of the HID minidriver interface the
 *     WDM file uses, stated by value from the Windows Driver Kit 7.1's
 *     inc/ddk/hidport.h and inc/ddk/hidclass.h, so that the file needs
 *     no header the Windows 2000 DDK lacks (it has no hidport.h);
 *     tests/host/rdcuhcwl.c holds each to the kit's;
 *   - a request of the stand-in's own part (RDCUHC_REQ) as the internal
 *     device control request the minidriver is sent: its code, its
 *     lengths, its buffer, a HID_XFER_PACKET where it takes one;
 *   - a Plug and Play request as what the stand-in's part is asked;
 *   - the work entry's and the timer's runs for one device: when the WDM
 *     file sets its timer or queues its work item, never two runs at
 *     once, a wake during a run bringing one more, nothing after a flush;
 *   - a setting's value from what the registry gave, and the NT version
 *     from the registry's CurrentVersion text;
 *   - a line of the contract's log as the debugger is given it, with its
 *     line end;
 *   - the entries of a minidriver's driver object the stand-in takes, and
 *     where each device's request goes (record 0023, section 13);
 *   - the status record (rdcuhcsr.h; record 0023, section 13): filled once
 *     at the registration that makes the stand-in, shown at the first
 *     registration taken, never written once shown, and its request.
 *
 * Every call here is pure or works on the caller's structure alone, under
 * the lock the caller names; none waits.
 *
 * Names are drafts (roadmap task 0.7): rdcu, hc for the HID class
 * stand-in, wm for its WDM file's part with no system header.
 *
 * C89, ASCII.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUHCWM_H
#define RDCUHCWM_H

#include "rdcuhcsp.h"
#include "rdcuhcsr.h"

/* ------------------------------------------------------------------ */
/* The minidriver interface, by value                                 */
/* ------------------------------------------------------------------ */

/* CTL_CODE (devioctl.h) of FILE_DEVICE_KEYBOARD with FILE_ANY_ACCESS, as hidclass.h's
   HID_CTL_CODE (METHOD_NEITHER), HID_IN_CTL_CODE (METHOD_IN_DIRECT) and HID_OUT_CTL_CODE
   (METHOD_OUT_DIRECT) make them */
#define RDCUHC_CTL(Function, Method)    ((0x000BUL << 16) | ((ULONG)(Function) << 2) | (ULONG)(Method))
#define RDCUHC_M_NEITHER            3
#define RDCUHC_M_IN_DIRECT          1
#define RDCUHC_M_OUT_DIRECT         2

#define RDCUHC_IOCTL_DEVICE_DESC    RDCUHC_CTL(0, RDCUHC_M_NEITHER)     /* IOCTL_HID_GET_DEVICE_DESCRIPTOR */
#define RDCUHC_IOCTL_REPORT_DESC    RDCUHC_CTL(1, RDCUHC_M_NEITHER)     /* IOCTL_HID_GET_REPORT_DESCRIPTOR */
#define RDCUHC_IOCTL_READ           RDCUHC_CTL(2, RDCUHC_M_NEITHER)     /* IOCTL_HID_READ_REPORT */
#define RDCUHC_IOCTL_WRITE          RDCUHC_CTL(3, RDCUHC_M_NEITHER)     /* IOCTL_HID_WRITE_REPORT */
#define RDCUHC_IOCTL_ATTRIBUTES     RDCUHC_CTL(9, RDCUHC_M_NEITHER)     /* IOCTL_HID_GET_DEVICE_ATTRIBUTES */
#define RDCUHC_IOCTL_SET_FEATURE    RDCUHC_CTL(100, RDCUHC_M_IN_DIRECT) /* IOCTL_HID_SET_FEATURE */
#define RDCUHC_IOCTL_GET_FEATURE    RDCUHC_CTL(100, RDCUHC_M_OUT_DIRECT) /* IOCTL_HID_GET_FEATURE */

/* HID_MINIDRIVER_REGISTRATION (hidport.h 39-74) */
typedef struct RdcuHcHidRegS {
    ULONG   Revision;
    void   *DriverObject;
    void   *RegistryPath;                   /* a PUNICODE_STRING */
    ULONG   DeviceExtensionSize;
    BOOLEAN DevicesArePolled;
    UCHAR   Reserved[3];
} RDCUHC_HIDREG;

/* HID_DEVICE_EXTENSION (hidport.h 81-116): the head of every function device's extension */
typedef struct RdcuHcHidExtS {
    void   *PhysicalDeviceObject;
    void   *NextDeviceObject;
    void   *MiniDeviceExtension;
} RDCUHC_HIDEXT;

/* HID_XFER_PACKET (hidclass.h 118-122) */
typedef struct RdcuHcXferS {
    UCHAR  *reportBuffer;
    ULONG   reportBufferLen;
    UCHAR   reportId;
} RDCUHC_XFER;

/* ------------------------------------------------------------------ */
/* A request of the part as the minidriver's request                  */
/* ------------------------------------------------------------------ */

/* What the WDM file puts in the minidriver's stack location and in the IRP: the control code,
   Parameters.DeviceIoControl's lengths, Irp->UserBuffer; Packet is filled and UserBuffer points
   at it where the request takes a HID_XFER_PACKET */
typedef struct RdcuHcFormS {
    ULONG   Code;
    ULONG   InLength;
    ULONG   OutLength;
    void   *UserBuffer;
} RDCUHC_FORM;

/* Any context. 1 with Form (and Packet) filled; 0 for an Op it does not know, nothing written
   to Form. The descriptors, the attributes and a read: the buffer itself as UserBuffer, its room
   as the output length. A written report and a feature report: a packet of the request's buffer,
   its length and its report ID, the data as the report half gives it (its ID first where the ID
   is not 0; record 0023, section 8), the packet's size as the input length (written, set) or the
   output length (got) */
int     RdcuHcFormOf(const RDCUHC_REQ *Req, RDCUHC_XFER *Packet, RDCUHC_FORM *Form);

/* ------------------------------------------------------------------ */
/* Plug and Play                                                      */
/* ------------------------------------------------------------------ */

/* IRP_MN_* (wdm.h), by value */
#define RDCUHC_MN_START             0x00
#define RDCUHC_MN_QUERY_REMOVE      0x01
#define RDCUHC_MN_REMOVE            0x02
#define RDCUHC_MN_CANCEL_REMOVE     0x03
#define RDCUHC_MN_STOP              0x04
#define RDCUHC_MN_QUERY_STOP        0x05
#define RDCUHC_MN_CANCEL_STOP       0x06
#define RDCUHC_MN_SURPRISE_REMOVAL  0x17

/* What a Plug and Play request of a function device asks of the part */
#define RDCUHC_PA_PASS              0       /* passed to the minidriver's entry, nothing of the part */
#define RDCUHC_PA_START             1       /* RdcuHcStart, then the request completed with its status */
#define RDCUHC_PA_STOP              2       /* RdcuHcStop: the minidriver given this request in place of its stop */
#define RDCUHC_PA_REMOVE            3       /* RdcuHcRemove, then the device detached and deleted */

/* Any context. Stopped: the part has been stopped by this device's earlier stop or surprise
   removal and not started again. A stop or a surprise removal of a device already stopped
   passes to the minidriver alone */
ULONG   RdcuHcPnpAction(UCHAR Minor, int Stopped);

/* ------------------------------------------------------------------ */
/* The work entry's and the timer's runs, for one device              */
/* ------------------------------------------------------------------ */

/* Each call is made under the WDM file's lock of the device's runs; Now is RdcuClClockMs's */
typedef struct RdcuHcRunS {
    UCHAR   Armed;      /* the timer is set */
    UCHAR   Queued;     /* the work item is queued, or the timer's deferred call is due to run */
    UCHAR   Running;    /* a run is in progress */
    UCHAR   Again;      /* a wake asked while it runs; for the timer, a deferred run asked, due at Due */
    UCHAR   Flushed;    /* nothing runs from now */
    UCHAR   Pad[3];
    ULONG   Due;        /* RdcuClClockMs when the armed (or, for the timer, the asked) run is due */
} RDCUHC_RUN;

/* What the WDM file does after a call */
#define RDCUHC_RN_NONE              0
#define RDCUHC_RN_ARM               1       /* set the timer, which is not set, to *Ms from now */
#define RDCUHC_RN_QUEUE             2       /* queue the work item */
#define RDCUHC_RN_RUN               3       /* make the run now (RdcuHcWork, RdcuHcTimer) */
#define RDCUHC_RN_REARM             4       /* the timer is set for later: cancel it and, where the
                                               cancel takes it before it fires, set it to *Ms from
                                               now; where it has fired, its call is due at once and
                                               nothing is set */

/* Armed is 1 from a setting of the timer until its deferred call runs or a cancel takes it, so
   that exactly one deferred call is to come while it is 1: the timer is set only where Armed was
   0, or after a cancel that took it */

/* The work entry (RDCUHC_SYS.Wake): asked Ms from now, 0 soon. Answers ARM or REARM (with *Ms), QUEUE
   or NONE: the earliest asked is kept, a later ask never delays an earlier; while a run is in
   progress an ask of 0 marks one more run after it */
ULONG   RdcuHcWkAsk(RDCUHC_RUN *R, ULONG Now, ULONG Ms, ULONG *ArmMs);
/* The work entry's timer has fired (its deferred call): QUEUE or NONE */
ULONG   RdcuHcWkFired(RDCUHC_RUN *R);
/* The work item runs: RUN, or NONE after a flush */
ULONG   RdcuHcWkBegin(RDCUHC_RUN *R);
/* A run has ended: QUEUE when one more was asked during it, else NONE */
ULONG   RdcuHcWkEnd(RDCUHC_RUN *R);

/* The report half's deferred entry (RdcuClTimerAt): ARM or REARM with *Ms, or NONE, the earliest
   kept. While its call runs nothing is armed: the earliest asked is kept (Again, Due) and armed
   when the run ends, so that two calls never run at once and a flush waits for the one there is */
ULONG   RdcuHcTmAt(RDCUHC_RUN *R, ULONG Now, ULONG Ms, ULONG *ArmMs);
/* Its timer's deferred call: RUN, or NONE after a flush */
ULONG   RdcuHcTmBegin(RDCUHC_RUN *R);
/* Its run has ended: ARM with *Ms (the time left, 0 when past) where one was asked during it and
   no flush came, else NONE */
ULONG   RdcuHcTmEnd(RDCUHC_RUN *R, ULONG Now, ULONG *ArmMs);

/* A flush: nothing more is queued, armed or run. The WDM file cancels its timer and, where the
   cancel took it before it fired, calls RdcuHcRunCancelled; it then waits until RdcuHcRunIdle */
void    RdcuHcRunFlush(RDCUHC_RUN *R);
void    RdcuHcRunCancelled(RDCUHC_RUN *R);
int     RdcuHcRunIdle(const RDCUHC_RUN *R);

/* ------------------------------------------------------------------ */
/* What the registry gives                                            */
/* ------------------------------------------------------------------ */

#define RDCUHC_REG_BINARY           3       /* REG_BINARY: Windows 98's and 95's form of a number */
#define RDCUHC_REG_DWORD            4       /* REG_DWORD */

/* A number read from a value: 1 and *Value for a REG_DWORD of four bytes or a REG_BINARY of
   four bytes (little-endian); 0 for anything else */
int     RdcuHcRegNumber(ULONG Type, const UCHAR *Data, ULONG Length, ULONG *Value);

/* A setting of the core's table (RDCUCL_SETTING): the value read where it was read and lies
   within Min and Max, else the Default */
ULONG   RdcuHcSettingOf(const RDCUCL_SETTING *S, int Have, ULONG Value);

/* The NT version from CurrentVersion's text (UTF-16, Bytes long, not necessarily terminated):
   major << 8 | minor, the minor as two decimal digits ("3.1" 0x030A, "3.5" 0x0332, "3.51"
   0x0333, "4.0" 0x0400); 0 for any other text */
ULONG   RdcuHcNtVersion(const USHORT *Text, ULONG Bytes);

/* ------------------------------------------------------------------ */
/* The log                                                            */
/* ------------------------------------------------------------------ */

/* The contract's log takes a finished line without its end (rdcuclsv.h, RdcuClLogLine; the
   helpers' RdcuClUtLog takes the end off), and its host gives each line its end, as the
   adapters' rings do (src/adapt): Text and one line end ('\n') in Buf of Size bytes, Text cut
   where it does not fit so that the end is always there, then the terminator. The characters
   written, the terminator not counted; 0 when Text is NULL or Size is below 2, Buf then empty
   where Size is not 0 */
ULONG   RdcuHcLogText(char *Buf, ULONG Size, const char *Text);

/* ------------------------------------------------------------------ */
/* The entries of a driver object the stand-in takes                  */
/* ------------------------------------------------------------------ */

/* IRP_MJ_* (wdm.h), by value */
#define RDCUHC_MJ_CREATE            0x00
#define RDCUHC_MJ_CLOSE             0x02
#define RDCUHC_MJ_DEVICE_CONTROL    0x0E
#define RDCUHC_MJ_INTERNAL_CONTROL  0x0F
#define RDCUHC_MJ_CLEANUP           0x12
#define RDCUHC_MJ_POWER             0x16
#define RDCUHC_MJ_PNP               0x1B
#define RDCUHC_MJ_COUNT             0x1C    /* IRP_MJ_MAXIMUM_FUNCTION + 1 */

/* Any context. Where a device of the stand-in's own (a port, the status device) is made on a
   minidriver's driver object, every entry of that object is taken (record 0023, section 13), so
   that no request for that device reaches the minidriver: Entries the object's MajorFunction,
   Self the stand-in's entry. Each entry not Self is kept in Prev and Self put in its place; an
   entry already Self (the registration's three) keeps a NULL in Prev, so that the stand-in never
   calls itself. Made once for an object */
void    RdcuHcTake(const void *Entries[], const void *Prev[], const void *Self);

/* What a device's request is given */
#define RDCUHC_DV_PORT              1       /* an NT port device */
#define RDCUHC_DV_STATUS            2       /* the status device */
#define RDCUHC_DV_FDO               3       /* a function device the stand-in made */
#define RDCUHC_DV_OWN               4       /* a device the minidriver made itself */

#define RDCUHC_RT_PORT              1       /* the port part's */
#define RDCUHC_RT_STATUS            2       /* the status device's */
#define RDCUHC_RT_FDO_PNP           3       /* the stand-in's Plug and Play */
#define RDCUHC_RT_FDO_POWER         4       /* passed to the minidriver's kept power entry */
#define RDCUHC_RT_MINI              5       /* the minidriver's kept entry of the registration */
#define RDCUHC_RT_PREV              6       /* the entry the stand-in took from the object */
#define RDCUHC_RT_REFUSE            7       /* STATUS_INVALID_DEVICE_REQUEST */

/* Any context. Kind RDCUHC_DV_*, Major the request's */
ULONG   RdcuHcRoute(ULONG Kind, UCHAR Major);

/* ------------------------------------------------------------------ */
/* The status record (record 0023, section 13)                        */
/* ------------------------------------------------------------------ */

#define RDCUHC_E_INVALID_REQUEST    ((LONG)0xC0000010L) /* STATUS_INVALID_DEVICE_REQUEST */
#define RDCUHC_E_SMALL              ((LONG)0xC0000023L) /* STATUS_BUFFER_TOO_SMALL */

/* What the stand-in keeps for the record. The registrations come one at a time, at
   PASSIVE_LEVEL (each a minidriver's DriverEntry), and every call but RdcuHcStAnswer is made
   from one; RdcuHcStAnswer reads Rec with no lock, so Rec is never written once Shown is 1 */
typedef struct RdcuHcStKeepS {
    RDCUHC_STATUS   Rec;
    UCHAR           Set;        /* Rec filled, by the registration that made the stand-in */
    UCHAR           Shown;      /* the device's making begun: Rec can be read, never written */
    UCHAR           Pad[2];
} RDCUHC_STKEEP;

/* At the registration that makes the stand-in, after RdcuHcInit: Path and PathBytes the
   registry path given (Path may be NULL), Flags RDCUHC_STF_KEY and RDCUHC_STF_READ as the key
   was opened and the value read (any other bit is not taken), StoredMs the number read,
   AppliedMs the stand-in's interval (RDCUHC.PollMs). 1 with Rec filled; 0 where it was filled
   already, nothing changed */
int     RdcuHcStSet(RDCUHC_STKEEP *K, const USHORT *Path, ULONG PathBytes, ULONG Flags, ULONG StoredMs,
                    ULONG AppliedMs);

/* After a registration's answer: Making 1 for the registration that made the stand-in, Taken 1
   where it was taken. 1 where the WDM file is to make the device now (the record filled, this
   registration the first taken), Shown then 1; else 0. Once only: where the device cannot be
   made, no record is answered this session. RDCUHC_STF_REGISTERED is set where the registration
   that made the stand-in is the one taken, before the record is shown */
int     RdcuHcStAfter(RDCUHC_STKEEP *K, int Making, int Taken);

/* Any context. The device's control request: Code its control code, Out and OutLength its
   buffered output. RDCUHC_S_OK with *Info the bytes copied, as much of Rec as OutLength holds;
   RDCUHC_E_INVALID_REQUEST for another code or a record not shown; RDCUHC_E_SMALL for an output
   below RDCUHC_ST_HEAD bytes; *Info 0 and nothing written on a refusal */
LONG    RdcuHcStAnswer(const RDCUHC_STKEEP *K, ULONG Code, void *Out, ULONG OutLength, ULONG *Info);

/* ------------------------------------------------------------------ */
/* The marks Setup of other packages reads                            */
/* ------------------------------------------------------------------ */

#define RDCUHC_MARK_NONE            0UL
#define RDCUHC_MARK_PAD             1UL     /* RdcUsbHidTouchPad */
#define RDCUHC_MARK_SCREEN          2UL     /* RdcUsbHidTouchScreen */

/* Any context. Which mark a device gets by what the HID core took of it, and in *Value the
   number to write: 1 for a touch pad or a touch screen alone, 0 for one with a keyboard */
ULONG   RdcuHcMarkOf(const RDCUHID_INFO *Took, ULONG NTook, ULONG *Value);

#endif /* RDCUHCWM_H */
