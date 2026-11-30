/*
 * rdcuhcnp.h - the keyboard and pointer port devices of Windows NT 3.1 to
 * 4.0, which kbdclass and mouclass connect to, inside the HID class
 * stand-in (design record 0032; roadmap task 6.4): the part with no system
 * header. The HID core's events become the class drivers' input records,
 * queued and offered to the class service callback; the connect, enable
 * and disable requests and the attribute, typematic and indicator requests
 * are answered here. The stand-in's WDM file (record 0023, step 3) creates
 * the devices, holds the lock, raises to DISPATCH_LEVEL and maps the
 * request's buffers; it calls nothing else of the system on this part's
 * behalf.
 *
 * Carried from rdc-usb-windows's src/nt/ntinput.c (its port devices, as
 * that repository adapted them from WINUSB 1.4, its design record 0006),
 * with WINUSB 1.4-pre's later rules for the buttons and the wheel on
 * Windows NT before Windows 2000 (src/nt/src/ntinput.c 668-699, 744-747,
 * 935-941; record 0032, section 4.5). The record layouts, request codes
 * and status values are the DDK's (ntddkbd.h, ntddmou.h, kbdmou.h,
 * devioctl.h, ntstatus.h), stated here by value so that no kit header is
 * included; tests/host/rdcuhcnl.c holds them to the kit's.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUHCNP_H
#define RDCUHCNP_H

#ifndef RDCUHID_CONTRACT_ONLY
#define RDCUHID_CONTRACT_ONLY
#endif
#include "rdcuhdin.h"
#include "rdcuhcnq.h"

/* KEYBOARD_INPUT_DATA (ntddkbd.h): 12 bytes */
typedef struct RdcuNtKbdRecS {
    USHORT UnitId;
    USHORT MakeCode;
    USHORT Flags;
    USHORT Reserved;
    ULONG  ExtraInformation;
} RDCUNT_KBD_REC;

/* MOUSE_INPUT_DATA (ntddmou.h): 24 bytes; ButtonFlags and ButtonData are
   the two halves of the DDK's union with Buttons */
typedef struct RdcuNtMouRecS {
    USHORT UnitId;
    USHORT Flags;
    USHORT ButtonFlags;
    USHORT ButtonData;
    ULONG  RawButtons;
    LONG   LastX;
    LONG   LastY;
    ULONG  ExtraInformation;
} RDCUNT_MOU_REC;

/* KEYBOARD_TYPEMATIC_PARAMETERS, KEYBOARD_INDICATOR_PARAMETERS,
   KEYBOARD_ATTRIBUTES, INDICATOR_LIST (ntddkbd.h), MOUSE_ATTRIBUTES
   (ntddmou.h); CONNECT_DATA below, after the callback's type */
typedef struct RdcuNtTypematicS {
    USHORT UnitId;
    USHORT Rate;
    USHORT Delay;
} RDCUNT_TYPEMATIC;

typedef struct RdcuNtIndicatorsS {
    USHORT UnitId;
    USHORT LedFlags;
} RDCUNT_INDICATORS;

typedef struct RdcuNtKbdAttrS {
    UCHAR  Type;                    /* KEYBOARD_ID */
    UCHAR  Subtype;
    USHORT KeyboardMode;
    USHORT NumberOfFunctionKeys;
    USHORT NumberOfIndicators;
    USHORT NumberOfKeysTotal;
    ULONG  InputDataQueueLength;
    RDCUNT_TYPEMATIC KeyRepeatMinimum;
    RDCUNT_TYPEMATIC KeyRepeatMaximum;
} RDCUNT_KBD_ATTR;

typedef struct RdcuNtIndicatorListS {
    USHORT MakeCode;
    USHORT IndicatorFlags;
} RDCUNT_INDICATOR_LIST;

typedef struct RdcuNtMouAttrS {
    USHORT MouseIdentifier;
    USHORT NumberOfButtons;
    USHORT SampleRate;
    ULONG  InputDataQueueLength;
} RDCUNT_MOU_ATTR;

/* KEYBOARD_INDICATOR_TRANSLATION with three entries: its count, then the
   list at offset 2 */
#define RDCUNT_TRANSLATION_BYTES    (2UL + 3UL * sizeof(RDCUNT_INDICATOR_LIST))

#define RDCUNT_KEY_MAKE             0x0000
#define RDCUNT_KEY_BREAK            0x0001
#define RDCUNT_KEY_E0               0x0002
#define RDCUNT_KEY_E1               0x0004

#define RDCUNT_SCROLL_LOCK_ON       0x0001
#define RDCUNT_NUM_LOCK_ON          0x0002
#define RDCUNT_CAPS_LOCK_ON         0x0004

#define RDCUNT_MOUSE_MOVE_RELATIVE  0x0000
#define RDCUNT_MOUSE_MOVE_ABSOLUTE  0x0001
#define RDCUNT_MOUSE_BUTTONS_1_3    0x003F  /* left, right, middle, down and up */
#define RDCUNT_MOUSE_WHEEL          0x0400
#define RDCUNT_WHEEL_DELTA          120
#define RDCUNT_MOUSE_I8042          0x0002  /* MOUSE_I8042_HARDWARE */
#define RDCUNT_WHEELMOUSE_I8042     0x0020  /* WHEELMOUSE_I8042_HARDWARE */

/* CTL_CODE (devioctl.h) with FILE_ANY_ACCESS */
#define RDCUNT_CTL(Type, Function, Method)  (((ULONG)(Type) << 16) | ((ULONG)(Function) << 2) | (ULONG)(Method))
#define RDCUNT_DEVICE_KEYBOARD      0x000B
#define RDCUNT_DEVICE_MOUSE         0x000F
#define RDCUNT_METHOD_BUFFERED      0
#define RDCUNT_METHOD_NEITHER       3

#define RDCUNT_IOCTL_KBD_CONNECT        RDCUNT_CTL(RDCUNT_DEVICE_KEYBOARD, 0x0080, RDCUNT_METHOD_NEITHER)
#define RDCUNT_IOCTL_KBD_DISCONNECT     RDCUNT_CTL(RDCUNT_DEVICE_KEYBOARD, 0x0100, RDCUNT_METHOD_NEITHER)
#define RDCUNT_IOCTL_KBD_ENABLE         RDCUNT_CTL(RDCUNT_DEVICE_KEYBOARD, 0x0200, RDCUNT_METHOD_NEITHER)
#define RDCUNT_IOCTL_KBD_DISABLE        RDCUNT_CTL(RDCUNT_DEVICE_KEYBOARD, 0x0400, RDCUNT_METHOD_NEITHER)
#define RDCUNT_IOCTL_KBD_ATTRIBUTES     RDCUNT_CTL(RDCUNT_DEVICE_KEYBOARD, 0x0000, RDCUNT_METHOD_BUFFERED)
#define RDCUNT_IOCTL_KBD_SET_TYPEMATIC  RDCUNT_CTL(RDCUNT_DEVICE_KEYBOARD, 0x0001, RDCUNT_METHOD_BUFFERED)
#define RDCUNT_IOCTL_KBD_SET_INDICATORS RDCUNT_CTL(RDCUNT_DEVICE_KEYBOARD, 0x0002, RDCUNT_METHOD_BUFFERED)
#define RDCUNT_IOCTL_KBD_TYPEMATIC      RDCUNT_CTL(RDCUNT_DEVICE_KEYBOARD, 0x0008, RDCUNT_METHOD_BUFFERED)
#define RDCUNT_IOCTL_KBD_INDICATORS     RDCUNT_CTL(RDCUNT_DEVICE_KEYBOARD, 0x0010, RDCUNT_METHOD_BUFFERED)
#define RDCUNT_IOCTL_KBD_TRANSLATION    RDCUNT_CTL(RDCUNT_DEVICE_KEYBOARD, 0x0020, RDCUNT_METHOD_BUFFERED)
#define RDCUNT_IOCTL_MOU_CONNECT        RDCUNT_CTL(RDCUNT_DEVICE_MOUSE, 0x0080, RDCUNT_METHOD_NEITHER)
#define RDCUNT_IOCTL_MOU_DISCONNECT     RDCUNT_CTL(RDCUNT_DEVICE_MOUSE, 0x0100, RDCUNT_METHOD_NEITHER)
#define RDCUNT_IOCTL_MOU_ENABLE         RDCUNT_CTL(RDCUNT_DEVICE_MOUSE, 0x0200, RDCUNT_METHOD_NEITHER)
#define RDCUNT_IOCTL_MOU_DISABLE        RDCUNT_CTL(RDCUNT_DEVICE_MOUSE, 0x0400, RDCUNT_METHOD_NEITHER)
#define RDCUNT_IOCTL_MOU_ATTRIBUTES     RDCUNT_CTL(RDCUNT_DEVICE_MOUSE, 0x0000, RDCUNT_METHOD_BUFFERED)

/* NTSTATUS values (ntstatus.h) the requests answer */
#define RDCUNT_STATUS_SUCCESS           0x00000000UL
#define RDCUNT_STATUS_NOT_IMPLEMENTED   0xC0000002UL
#define RDCUNT_STATUS_INVALID_PARAMETER 0xC000000DUL
#define RDCUNT_STATUS_INVALID_REQUEST   0xC0000010UL   /* STATUS_INVALID_DEVICE_REQUEST */
#define RDCUNT_STATUS_BUFFER_TOO_SMALL  0xC0000023UL
#define RDCUNT_STATUS_SHARING_VIOLATION 0xC0000043UL

/* The records a port keeps for its class driver until it has taken them,
   the most offered at once, and the most records one key event gives
   (Pause: four) */
#define RDCUNT_KBD_QUEUE    128
#define RDCUNT_MOU_QUEUE    64
#define RDCUNT_CHUNK        32
#define RDCUNT_KEY_MAX_OUT  4

#define RDCUNT_PORT_KEYBOARD    0
#define RDCUNT_PORT_POINTER     1

/* The class service callback (kbdmou.h's PSERVICE_CALLBACK_ROUTINE as the
   class drivers give it): the class device, the first record, one past
   the last, and how many it took. Called at DISPATCH_LEVEL with no lock
   of this part held. */
typedef void (*RDCUNT_SERVICE)(void *ClassDevice, void *Start, void *End, ULONG *Consumed);

/* CONNECT_DATA (kbdmou.h): the class device and its service callback, two
   pointers */
typedef struct RdcuNtConnectS {
    void           *ClassDeviceObject;
    RDCUNT_SERVICE  ClassService;
} RDCUNT_CONNECT;

/* What the stand-in's WDM file gives this part. Lock and Unlock: the
   input lock (a spin lock); Raise and Lower: DISPATCH_LEVEL around a
   delivery; SetLeds and SetTypematic: the request passed to every
   keyboard (RdcuHidSetLeds, RdcuHidSetTypematic on each instance), called
   with no lock of this part held. */
typedef struct RdcuNtHostS {
    void  *Context;
    ULONG (*Lock)(void *Context);
    void  (*Unlock)(void *Context, ULONG Saved);
    ULONG (*Raise)(void *Context);
    void  (*Lower)(void *Context, ULONG Saved);
    void  (*SetLeds)(void *Context, ULONG NtIndicators);
    void  (*SetTypematic)(void *Context, ULONG DelayMs, ULONG RateCps);
} RDCUNT_HOST;

typedef struct RdcuNtPortS {
    void           *ClassDevice;
    RDCUNT_SERVICE  Service;
    LONG            Enabled;
    RDCUHC_INQ      Q;              /* under the input lock */
} RDCUNT_PORT;

/* One keyboard's modifiers that are down, bit n for usage 0xE0 + n (record
   0032, section 4.4): kept by the stand-in for each keyboard it serves */
typedef struct RdcuNtKbdStateS {
    UCHAR ModsDown;
} RDCUNT_KBD_STATE;

typedef struct RdcuNtInputS {
    const RDCUNT_HOST *Host;
    ULONG              OsVersion;  /* major << 8 | minor; 3.10 where the system has no PsGetVersion */
    UCHAR              Wheel;      /* a pointer the stand-in serves has a wheel */
    RDCUNT_PORT        Kbd;
    RDCUNT_PORT        Mou;
    RDCUNT_TYPEMATIC   Typematic;  /* under the input lock */
    RDCUNT_INDICATORS  Indicators; /* under the input lock */
    UCHAR              Pending;    /* under the input lock: RDCUNT_APPLY_* not yet passed down */
    UCHAR              Applying;   /* under the input lock: a request is passing them down */
    RDCUNT_KBD_REC     KbdRecords[RDCUNT_KBD_QUEUE];
    RDCUNT_MOU_REC     MouRecords[RDCUNT_MOU_QUEUE];
} RDCUNT_INPUT;

/* Work, before the port devices are created: the state, both queues
   empty, no class driver connected; typematic 500 ms and 30 per second,
   no lights. */
void  RdcuNtInit(RDCUNT_INPUT *In, const RDCUNT_HOST *Host, ULONG OsVersion);

/* Any context, no lock held: whether a pointer the stand-in serves has a
   wheel (RdcuHidInfo's RDCUHID_F_WHEEL of any pointer), for the pointer
   port's attributes. */
void  RdcuNtPointerWheel(RDCUNT_INPUT *In, int Wheel);

/* One key event of the HID core as the keyboard class driver's records:
   none for a usage the table does not map, one for a key, two or four for
   Pause; Out has room for RDCUNT_KEY_MAX_OUT. S is the keyboard's own
   modifier state. Any context; the caller keeps S to one caller at a
   time (RdcuNtKeys holds the input lock). (rdcuhcnk.c) */
ULONG RdcuNtKeyToSet1(RDCUNT_KBD_STATE *S, const USB_KEY_EVENT *E, RDCUNT_KBD_REC *Out);

/* The HID core's key events of one keyboard (RdcuHidKeys) and pointer
   events (RdcuHidPointer): queued for the class driver while it is
   connected and has enabled the port, then offered. Deferred or work
   (the contexts the HID core gives its events), no lock held. */
void  RdcuNtKeys(RDCUNT_INPUT *In, RDCUNT_KBD_STATE *S, const USB_KEY_EVENT *Events, ULONG Count);
void  RdcuNtPointer(RDCUNT_INPUT *In, const USB_MOUSE_EVENT *E);

/* Work (the stand-in's worker, at each turn): records the class drivers
   did not take at the last offer offered again. Returns the records lost
   to a full queue on that port since the port was made, for a log line
   when it grows. */
ULONG RdcuNtRetry(RDCUNT_INPUT *In, ULONG Port);

/* An internal or regular device control request to a port: Code, the
   connect's Type3InputBuffer (Type3), the system buffer (Buffer) and the
   lengths. Answers the request's status and its Information; the buffer
   is written only on success. Work or deferred (the I/O manager's caller,
   at PASSIVE_LEVEL or DISPATCH_LEVEL), no lock held. */
ULONG RdcuNtRequest(RDCUNT_INPUT *In, ULONG Port, ULONG Code, void *Type3, void *Buffer,
                    ULONG InLength, ULONG OutLength, ULONG *Information);

#endif
