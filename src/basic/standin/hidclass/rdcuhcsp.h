/*
 * rdcuhcsp.h - the HID class stand-in's own part (design record 0023,
 * section 2.7, step 2): what HIDCLASS.SYS does for a minidriver and each
 * of its devices, the registration, the start, the reads, the reports
 * sent down, the stop and the removal, as a machine with no system
 * header over a small interface its WDM file gives it (RDCUHC_SYS), and
 * the host of the HID core's report half (rdcuhdin.h) for each device.
 *
 * It includes no operating system's header and calls no operating
 * system. The WDM file (record 0023, step 3) makes the device objects and
 * the requests, holds the lock, runs the work entry and the timer, and
 * gives the contract's services (rdcuclsv.h) over the handle defined
 * here, each device's: RdcuHcSysOf gives it the device's own context.
 * The kinds of the devices are the HID core's: the stand-in reads no
 * report and holds no device-kind logic (record 0023, question 501).
 *
 * The status values are NTSTATUS values, stated by value from the
 * Windows Driver Kit 7.1's inc/api/ntstatus.h, so that no kit header is
 * included; the requests are named here and mapped to the kit's request
 * codes by the WDM file (hidport.h 192-200, hidclass.h 87-92).
 *
 * Names are drafts (roadmap task 0.7): rdcu, hc for the HID class
 * stand-in, sp for the stand-in's own part.
 *
 * C89, ASCII.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUHCSP_H
#define RDCUHCSP_H

#ifndef RDCUHID_CONTRACT_ONLY
#define RDCUHID_CONTRACT_ONLY
#endif
#include "rdcuhdin.h"

/* ------------------------------------------------------------------ */
/* Values                                                             */
/* ------------------------------------------------------------------ */

/* NTSTATUS values (ntstatus.h), by value */
#define RDCUHC_S_OK                 0x00000000L     /* STATUS_SUCCESS */
#define RDCUHC_E_PARAM              ((LONG)0xC000000DL) /* STATUS_INVALID_PARAMETER */
#define RDCUHC_E_COLLISION          ((LONG)0xC0000035L) /* STATUS_OBJECT_NAME_COLLISION */
#define RDCUHC_E_REVISION           ((LONG)0xC0000059L) /* STATUS_REVISION_MISMATCH */
#define RDCUHC_E_NO_MEMORY          ((LONG)0xC000009AL) /* STATUS_INSUFFICIENT_RESOURCES */
#define RDCUHC_E_DEVICE_DATA        ((LONG)0xC000009CL) /* STATUS_DEVICE_DATA_ERROR */
#define RDCUHC_E_NOT_CONNECTED      ((LONG)0xC000009DL) /* STATUS_DEVICE_NOT_CONNECTED */
#define RDCUHC_E_TIMEOUT            ((LONG)0xC00000B5L) /* STATUS_IO_TIMEOUT */
#define RDCUHC_E_NOT_SUPPORTED      ((LONG)0xC00000BBL) /* STATUS_NOT_SUPPORTED */
#define RDCUHC_E_CANCELLED          ((LONG)0xC0000120L) /* STATUS_CANCELLED */
#define RDCUHC_E_DEVICE_STATE       ((LONG)0xC0000184L) /* STATUS_INVALID_DEVICE_STATE */
#define RDCUHC_OK(s)                ((LONG)(s) >= 0)

#define RDCUHC_REVISION             1UL     /* HID_REVISION, hidclass.h 58 */

/* The minidriver's entries the registration keeps (record 0023, section 2.1), by place */
#define RDCUHC_EN_IOCTL             0       /* internal device control */
#define RDCUHC_EN_PNP               1       /* Plug and Play */
#define RDCUHC_EN_POWER             2       /* power: passed by the WDM file, never called here */
#define RDCUHC_EN_ADD               3       /* AddDevice */
#define RDCUHC_ENTRIES              4

/* What RDCUHC_SYS.Mini is asked to run: the minidriver's AddDevice, or its Plug and Play
   entry with the request the WDM file is serving */
#define RDCUHC_MO_ADD               1UL
#define RDCUHC_MO_START             2UL
#define RDCUHC_MO_STOP              3UL
#define RDCUHC_MO_REMOVE            4UL

/* The requests sent to the minidriver's internal device control entry */
#define RDCUHC_RQ_DEVICE_DESC       1UL     /* IOCTL_HID_GET_DEVICE_DESCRIPTOR: the HID descriptor */
#define RDCUHC_RQ_ATTRIBUTES        2UL     /* IOCTL_HID_GET_DEVICE_ATTRIBUTES */
#define RDCUHC_RQ_REPORT_DESC       3UL     /* IOCTL_HID_GET_REPORT_DESCRIPTOR */
#define RDCUHC_RQ_READ              4UL     /* IOCTL_HID_READ_REPORT */
#define RDCUHC_RQ_WRITE             5UL     /* IOCTL_HID_WRITE_REPORT, with a HID_XFER_PACKET */
#define RDCUHC_RQ_GET_FEATURE       6UL     /* IOCTL_HID_GET_FEATURE, with a HID_XFER_PACKET */
#define RDCUHC_RQ_SET_FEATURE       7UL     /* IOCTL_HID_SET_FEATURE, with a HID_XFER_PACKET */

/* The layouts the start reads, by offset (hidport.h 118-153; HID_DESCRIPTOR is packed) */
#define RDCUHC_HIDDESC_LEN          9UL     /* HID_DESCRIPTOR with one entry of its list */
#define RDCUHC_HIDDESC_NUM          5       /* bNumDescriptors */
#define RDCUHC_HIDDESC_TYPE         6       /* DescriptorList[0].bReportType */
#define RDCUHC_HIDDESC_RLEN         7       /* DescriptorList[0].wReportLength, little-endian */
#define RDCUHC_REPORT_TYPE          0x22    /* a report descriptor (HID 1.11, 7.1) */
#define RDCUHC_ATTR_LEN             32UL    /* HID_DEVICE_ATTRIBUTES */
#define RDCUHC_ATTR_MIN             8UL     /* through ProductID */
#define RDCUHC_ATTR_VID             4
#define RDCUHC_ATTR_PID             6

/* The machine's constants (record 0023, section 9) */
#define RDCUHC_MAX_MINI             8       /* minidrivers registered at once */
#define RDCUHC_MAX_DEVS             16      /* started devices given the lights and the typematic */
#define RDCUHC_PUMP_RUN             32      /* reads a pump sends in one run before it asks for the next */
#define RDCUHC_RETRY_MS             250UL   /* the pause before a failed read is sent again */
#define RDCUHC_SYNC_MS              5000UL  /* a request the stand-in waits for, before it is cancelled */
#define RDCUHC_CANCEL_MS            1000UL  /* and the wait after the cancel, before it is left to end alone */
#define RDCUHC_POLL_DEFAULT         10UL    /* RdcUsbHidPollMs (approved name): its default, */
#define RDCUHC_POLL_MIN             1UL     /* its least */
#define RDCUHC_POLL_MAX             1000UL  /* and its most, in ms */

/* RDCUHC_SYS.Wait's events, each a synchronization event of the device, and its answers */
#define RDCUHC_EV_SYNC              0UL     /* a request waited for has ended */
#define RDCUHC_EV_DRAIN             1UL     /* the last reference of a stopping device let go */
#define RDCUHC_WAIT_FOREVER         0xFFFFFFFFUL
#define RDCUHC_W_SIGNALLED          0UL
#define RDCUHC_W_TIMED_OUT          1UL

/* ------------------------------------------------------------------ */
/* Types                                                              */
/* ------------------------------------------------------------------ */

typedef struct RdcuClHost RDCUHC_DEV;       /* one device of a minidriver: the report half's host */
typedef struct RdcuHcS RDCUHC;              /* the stand-in, one for the image */

/* One registration */
typedef struct RdcuHcMiniS {
    RDCUHC     *Hc;
    void       *DriverObject;               /* the minidriver's, opaque here */
    const void *Entry[RDCUHC_ENTRIES];      /* its entries as it filled them, opaque here */
    ULONG       ExtSize;                    /* DeviceExtensionSize */
    BOOLEAN     Polled;                     /* DevicesArePolled */
} RDCUHC_MINI;

/* One request to the minidriver. The WDM file reads Op, Id, Buf and Len, sends it to the
   entry given and calls RdcuHcDone once when it ends; Sys is its own */
typedef struct RdcuHcReqS {
    ULONG       Op;                         /* RDCUHC_RQ_* */
    UCHAR       Id;                         /* the report ID of a written or feature report */
    UCHAR      *Buf;                        /* the buffer the minidriver fills or reads */
    ULONG       Len;                        /* its room, or the bytes to send */
    void       *Sys;                        /* the WDM file's */
    /* the stand-in's */
    RDCUHC_DEV *Dev;
    LONG        Status;
    ULONG       Info;                       /* the bytes the minidriver gave */
    UCHAR       Kind;
    UCHAR       Done;
    UCHAR       Owners;                     /* the sender's wait and the completion, for a request waited for */
    UCHAR       Pad;
} RDCUHC_REQ;

/* What the WDM file gives. Lock and Unlock: the stand-in's one spin lock, any context; with it
   held the stand-in calls nothing of this table but Unlock, Signal and Wake. Mini: work, the lock
   not held; it runs Entry with the request of that kind and waits for it, answering its status.
   Send: deferred or work, the lock not held; RdcuHcDone is called once for Req, in any context,
   inside Send or after it. Cancel: deferred or work, the lock not held; the request may already
   have ended, and one not yet given to the minidriver ends cancelled when it is. Wake: any
   context; RdcuHcWork of the device run in work context once Ms have passed (0: soon), the
   earliest asked kept, never two runs of one device at once, a wake asked while it runs bringing
   another run after it. Flush: work, the lock not held; once it returns no RdcuHcWork and no
   RdcuHcTimer of the device runs or is to come.
   Signal: any context; Wait: work, the lock not held */
typedef struct RdcuHcSysS {
    RDCUCL_TOKEN (*Lock)(void *Ctx);
    void    (*Unlock)(void *Ctx, RDCUCL_TOKEN Token);
    LONG    (*Mini)(void *DevSys, const void *Entry, ULONG Op);
    void    (*Send)(void *DevSys, const void *Entry, RDCUHC_REQ *Req);
    void    (*Cancel)(void *DevSys, RDCUHC_REQ *Req);
    void    (*Wake)(void *DevSys, ULONG Ms);
    void    (*Flush)(void *DevSys);
    void    (*Signal)(void *DevSys, ULONG Which);
    ULONG   (*Wait)(void *DevSys, ULONG Which, ULONG Ms);
} RDCUHC_SYS;

/* The upper side the WDM file links in (record 0023, section 2.4; record 0032 on NT). Arrive and
   Leave: work, the lock not held; Arrive answers the upper side's handle of the device, NULL to
   give it nothing. Keys and Pointer: the HID core's event contexts (deferred or work), no lock of
   the stand-in held */
typedef struct RdcuHcUpS {
    void   *(*Arrive)(void *Ctx, RDCUHC_DEV *Dev, const RDCUHID_INFO *Took, ULONG NTook);
    void    (*Leave)(void *Ctx, void *Up);
    void    (*Keys)(void *Ctx, void *Up, const USB_KEY_EVENT *Events, ULONG Count);
    void    (*Pointer)(void *Ctx, void *Up, const USB_MOUSE_EVENT *Event);
} RDCUHC_UP;

struct RdcuHcS {
    const RDCUHC_SYS *Sys;
    void       *SysCtx;
    const RDCUHC_UP *Up;
    void       *UpCtx;
    ULONG       PollMs;
    ULONG       NMini;
    RDCUHC_MINI Mini[RDCUHC_MAX_MINI];
    RDCUHC_DEV *Devs[RDCUHC_MAX_DEVS];      /* the started devices with a report half, under the lock */
    RDCUHC_DEV *Repeats;                    /* the keyboard whose key repeats, under the lock */
    ULONG       Leds;                       /* the lights and the typematic last set, under the lock */
    ULONG       TypeDelay;
    ULONG       TypeRate;
};

/* ------------------------------------------------------------------ */
/* The calls                                                          */
/* ------------------------------------------------------------------ */

/* Work. The stand-in empty; PollMs is RdcUsbHidPollMs as the WDM file read it, 0 or outside
   RDCUHC_POLL_MIN..RDCUHC_POLL_MAX taken as RDCUHC_POLL_DEFAULT */
void    RdcuHcInit(RDCUHC *Hc, const RDCUHC_SYS *Sys, void *SysCtx, const RDCUHC_UP *Up, void *UpCtx,
                   ULONG PollMs);

/* Work, HidRegisterMinidriver's: RDCUHC_E_REVISION for a revision not RDCUHC_REVISION and
   RDCUHC_E_PARAM for no driver object, nothing kept, so that the WDM file changes nothing in the
   driver object; RDCUHC_E_COLLISION for a driver object registered already; RDCUHC_E_NO_MEMORY
   for a table full. Else Entries kept in *Mini, and the WDM file puts the stand-in's own entries
   in their place */
LONG    RdcuHcRegister(RDCUHC *Hc, ULONG Revision, void *DriverObject, const void *const *Entries,
                       ULONG ExtSize, BOOLEAN Polled, RDCUHC_MINI **Mini);
RDCUHC_MINI *RdcuHcMiniOf(RDCUHC *Hc, void *DriverObject);     /* any context; NULL if not registered */
const void *RdcuHcEntry(const RDCUHC_MINI *Mini, ULONG Which);  /* any context: a kept entry */

/* Work, the stand-in's AddDevice, after the WDM file made the device with its extension: the
   device's state, then the minidriver's AddDevice; its failure answered, nothing kept */
LONG    RdcuHcAdd(RDCUHC_MINI *Mini, void *DevSys, RDCUHC_DEV **Dev);
/* Work, a start: the minidriver's start first; then the HID descriptor, the attributes and the
   report descriptor; one report half of the whole descriptor; the upper side told; the reads and
   the modes begun on the work entry. A failure answered, the device left as added */
LONG    RdcuHcStart(RDCUHC_DEV *Dev);
/* Work: no read sent from now, the read and a request waited for cancelled and waited for, keys
   and buttons let go, the upper side told; then the minidriver's stop */
void    RdcuHcStop(RDCUHC_DEV *Dev);
/* Work: as a stop when started, but the minidriver's removal in place of its stop; the device's
   state given back. Dev is not used after it */
void    RdcuHcRemove(RDCUHC_DEV *Dev);

void    RdcuHcDone(RDCUHC_REQ *Req, LONG Status, ULONG Info);   /* any context: a request ended */
void    RdcuHcWork(RDCUHC_DEV *Dev);    /* work: the modes, the lights, the pump */
void    RdcuHcTimer(RDCUHC_DEV *Dev);   /* deferred: the run the report half asked by RdcuClTimerAt */
void   *RdcuHcSysOf(RDCUHC_DEV *Dev);   /* any context: the device's context of the WDM file */

/* Work or deferred, from the upper side: every keyboard's lights (ULED_*), sent by each device's
   work entry, and its typematic */
void    RdcuHcSetLeds(RDCUHC *Hc, ULONG Indicators);
void    RdcuHcSetTypematic(RDCUHC *Hc, ULONG DelayMs, ULONG RateCps);

#endif /* RDCUHCSP_H */
