/*
 * rdcuhcnp.c - the keyboard and pointer port devices of Windows NT 3.1 to
 * 4.0 inside the HID class stand-in, the part with no system header
 * (design record 0032, section 4; rdcuhcnp.h).
 *
 * Carried from rdc-usb-windows, src/nt/ntinput.c: Deliver, Queue,
 * OsKbdInput, OsMouseInput, NtInputRetry, Connect, KbdIoctl and MouIoctl,
 * with the system's calls taken out to the host (RDCUNT_HOST) and these
 * changes (record 0032, section 4.6): the keys lent to another keyboard's
 * class connection, the Windows 2000 and XP branches and the log lines
 * not carried; the connect's check made under the lock; on Windows NT
 * before Windows 2000, as WINUSB 1.4-pre has it (src/nt/src/ntinput.c
 * 668-699, 744-747, 935-941), the buttons 4 and 5 not given to the class
 * driver and the attributes saying three buttons, and before NT 4.0 the
 * wheel not given and the attributes saying a mouse without one; the
 * lights and the typematic passed down in the order they were set; the
 * attributes' queue lengths the queues' own, in bytes.
 *
 * No copyright line: the files it was carried from carry none
 * (docs/legal-provenance.md).
 */

#define RDCUHC_INQ_FUNCTIONS
#include "rdcuhcnp.h"

/* a key break may not be lost while a make can be: a lost break leaves the
   key held. Any context; no lock needed (reads the record alone). */
static int KbdKeep(const void *Record)
{
    return (((const RDCUNT_KBD_REC *)Record)->Flags & RDCUNT_KEY_BREAK) != 0;
}

/* a button or wheel change may not be lost while a movement alone can be.
   Any context; no lock needed (reads the record alone). */
static int MouKeep(const void *Record)
{
    return ((const RDCUNT_MOU_REC *)Record)->ButtonFlags != 0;
}

#define RDCUNT_APPLY_LEDS       0x01
#define RDCUNT_APPLY_TYPEMATIC  0x02

/* Passes the lights or the typematic last set down to every keyboard, in
   the order they were set: one request at a time applies, outside the
   lock, and goes on while another has set a newer value meanwhile, so the
   keyboards end with the value a query answers (record 0032, section
   4.6). No lock held: it takes the input lock, and calls the host with it
   released. */
static void Apply(RDCUNT_INPUT *In, UCHAR What)
{
    const RDCUNT_HOST *h = In->Host;
    RDCUNT_TYPEMATIC t;
    ULONG leds;
    UCHAR todo;
    ULONG lk;

    lk = h->Lock(h->Context);
    In->Pending = (UCHAR)(In->Pending | What);
    if (In->Applying) {
        h->Unlock(h->Context, lk);
        return;
    }
    In->Applying = 1;
    for (;;) {
        todo = In->Pending;
        In->Pending = 0;
        if (todo == 0) {
            In->Applying = 0;
            h->Unlock(h->Context, lk);
            return;
        }
        leds = In->Indicators.LedFlags;
        t = In->Typematic;
        h->Unlock(h->Context, lk);
        if (todo & RDCUNT_APPLY_LEDS) {
            h->SetLeds(h->Context, leds);
        }
        if (todo & RDCUNT_APPLY_TYPEMATIC) {
            h->SetTypematic(h->Context, t.Delay, t.Rate);
        }
        lk = h->Lock(h->Context);
    }
}

static void Zero(void *P, ULONG N)
{
    UCHAR *p = (UCHAR *)P;

    while (N-- != 0) {
        *p++ = 0;
    }
}

void RdcuNtInit(RDCUNT_INPUT *In, const RDCUNT_HOST *Host, ULONG OsVersion)
{
    Zero(In, sizeof(*In));
    In->Host = Host;
    In->OsVersion = OsVersion;
    RdcuHcInqInit(&In->Kbd.Q, In->KbdRecords, sizeof(RDCUNT_KBD_REC), RDCUNT_KBD_QUEUE, KbdKeep);
    RdcuHcInqInit(&In->Mou.Q, In->MouRecords, sizeof(RDCUNT_MOU_REC), RDCUNT_MOU_QUEUE, MouKeep);
    In->Typematic.Rate = 30;
    In->Typematic.Delay = 500;
}

void RdcuNtPointerWheel(RDCUNT_INPUT *In, int Wheel)
{
    In->Wheel = (UCHAR)(Wheel != 0);
}

/* Offers the port's queued records to its class driver, up to
   RDCUNT_CHUNK at a time, and keeps those it did not take, in order, for
   the next offer. One deliverer at a time per port: one that finds
   records in flight leaves its own queued for the deliverer at work,
   which goes on while the class driver takes records and more are queued;
   what is left is offered again at the next input or by the worker
   (RdcuNtRetry). No lock held: it takes the input lock, and calls the
   class service callback raised to DISPATCH_LEVEL with no lock held. */
static void Deliver(RDCUNT_INPUT *In, RDCUNT_PORT *P)
{
    union {
        RDCUNT_KBD_REC k[RDCUNT_CHUNK];
        RDCUNT_MOU_REC m[RDCUNT_CHUNK];
    } out;
    const RDCUNT_HOST *h = In->Host;
    ULONG raised;
    ULONG lk;
    int more;
    ULONG consumed;
    ULONG n;
    RDCUNT_SERVICE svc;
    void *cls;

    raised = h->Raise(h->Context);
    do {
        lk = h->Lock(h->Context);
        svc = P->Service;
        cls = P->ClassDevice;
        n = 0;
        if (svc != 0 && cls != 0 && P->Enabled > 0) {
            n = RdcuHcInqOffer(&P->Q, &out, RDCUNT_CHUNK);
        }
        h->Unlock(h->Context, lk);
        if (n == 0) {
            break;
        }
        consumed = 0;
        svc(cls, &out, (UCHAR *)&out + n * P->Q.Rec, &consumed);
        lk = h->Lock(h->Context);
        more = RdcuHcInqTaken(&P->Q, consumed) != 0 && P->Q.Count != 0;
        h->Unlock(h->Context, lk);
    } while (more);
    h->Lower(h->Context, raised);
}

/* Puts a record in the port's queue while its class driver is connected
   and has enabled it; nothing is kept for a port no class driver reads.
   The caller holds the input lock. */
static void Queue(RDCUNT_PORT *P, const void *Record)
{
    if (P->Service != 0 && P->ClassDevice != 0 && P->Enabled > 0) {
        RdcuHcInqPut(&P->Q, Record);
    }
}

void RdcuNtKeys(RDCUNT_INPUT *In, RDCUNT_KBD_STATE *S, const USB_KEY_EVENT *Events, ULONG Count)
{
    RDCUNT_KBD_REC data[RDCUNT_KEY_MAX_OUT];
    const RDCUNT_HOST *h = In->Host;
    ULONG lk;
    ULONG i;
    ULONG k;
    ULONG n;

    lk = h->Lock(h->Context);
    for (i = 0; i < Count; i++) {
        n = RdcuNtKeyToSet1(S, &Events[i], &data[0]);
        for (k = 0; k < n; k++) {
            Queue(&In->Kbd, &data[k]);
        }
    }
    h->Unlock(h->Context, lk);
    Deliver(In, &In->Kbd);
}

/* The wheel is in the record alone (WINUSB 1.4's WheelMode 1), its
   channel for a user-mode helper not carried; the horizontal wheel (Pan)
   has no field in the record and is not given. */
void RdcuNtPointer(RDCUNT_INPUT *In, const USB_MOUSE_EVENT *E)
{
    const RDCUNT_HOST *h = In->Host;
    RDCUNT_MOU_REC d;
    USHORT allowed = RDCUNT_MOUSE_BUTTONS_1_3;
    USHORT flags;
    ULONG lk;

    /* NT 3.1 to 4.0 know no buttons 4 and 5, and NT before 4.0 no wheel:
       their window manager turns a button flag it does not know into a
       virtual key (WINUSB 1.4-pre, src/nt/src/ntinput.c 668-673) */
    if (In->OsVersion >= 0x400) {
        allowed = (USHORT)(allowed | RDCUNT_MOUSE_WHEEL);
    }
    flags = (USHORT)(E->ButtonFlags & allowed);
    Zero(&d, sizeof(d));
    if (flags & RDCUNT_MOUSE_WHEEL) {
        d.ButtonData = (USHORT)(SHORT)(E->Wheel * RDCUNT_WHEEL_DELTA);
    }
    d.UnitId = 0;
    d.Flags = (USHORT)(E->Absolute ? RDCUNT_MOUSE_MOVE_ABSOLUTE : RDCUNT_MOUSE_MOVE_RELATIVE);
    d.ButtonFlags = flags;
    d.LastX = E->X;
    d.LastY = E->Y;
    if (flags != 0 || E->X != 0 || E->Y != 0 || E->Absolute) {
        lk = h->Lock(h->Context);
        Queue(&In->Mou, &d);
        h->Unlock(h->Context, lk);
        Deliver(In, &In->Mou);
    }
}

ULONG RdcuNtRetry(RDCUNT_INPUT *In, ULONG Port)
{
    const RDCUNT_HOST *h = In->Host;
    RDCUNT_PORT *p = (Port == RDCUNT_PORT_KEYBOARD) ? &In->Kbd : &In->Mou;
    ULONG dropped;
    ULONG lk;

    Deliver(In, p);
    lk = h->Lock(h->Context);
    dropped = p->Q.Dropped;
    h->Unlock(h->Context, lk);
    return dropped;
}

/* IOCTL_INTERNAL_*_CONNECT: the class device and its service callback;
   one class driver per port, as NT's own port drivers have it */
static ULONG Connect(RDCUNT_INPUT *In, RDCUNT_PORT *P, void *Type3, ULONG InLength)
{
    const RDCUNT_HOST *h = In->Host;
    RDCUNT_CONNECT *cd = (RDCUNT_CONNECT *)Type3;
    ULONG st = RDCUNT_STATUS_SUCCESS;
    ULONG lk;

    if (InLength < sizeof(RDCUNT_CONNECT) || cd == 0) {
        return RDCUNT_STATUS_INVALID_PARAMETER;
    }
    lk = h->Lock(h->Context);
    if (P->Service != 0) {
        st = RDCUNT_STATUS_SHARING_VIOLATION;
    } else {
        P->ClassDevice = cd->ClassDeviceObject;
        P->Service = cd->ClassService;
    }
    h->Unlock(h->Context, lk);
    return st;
}

static void Enable(RDCUNT_INPUT *In, RDCUNT_PORT *P, int On)
{
    const RDCUNT_HOST *h = In->Host;
    ULONG lk;

    lk = h->Lock(h->Context);
    if (On) {
        P->Enabled++;
    } else if (P->Enabled > 0) {
        P->Enabled--;
    }
    h->Unlock(h->Context, lk);
}

static ULONG KbdRequest(RDCUNT_INPUT *In, ULONG Code, void *Type3, void *Buffer, ULONG InLength,
                        ULONG OutLength, ULONG *Information)
{
    const RDCUNT_HOST *h = In->Host;
    ULONG lk;

    switch (Code) {
    case RDCUNT_IOCTL_KBD_CONNECT:
        return Connect(In, &In->Kbd, Type3, InLength);
    case RDCUNT_IOCTL_KBD_DISCONNECT:
        return RDCUNT_STATUS_NOT_IMPLEMENTED;
    case RDCUNT_IOCTL_KBD_ENABLE:
        Enable(In, &In->Kbd, 1);
        return RDCUNT_STATUS_SUCCESS;
    case RDCUNT_IOCTL_KBD_DISABLE:
        Enable(In, &In->Kbd, 0);
        return RDCUNT_STATUS_SUCCESS;
    case RDCUNT_IOCTL_KBD_ATTRIBUTES: {
        RDCUNT_KBD_ATTR *a = (RDCUNT_KBD_ATTR *)Buffer;
        if (OutLength < sizeof(RDCUNT_KBD_ATTR)) {
            return RDCUNT_STATUS_BUFFER_TOO_SMALL;
        }
        Zero(a, sizeof(*a));
        a->Type = 4;
        a->Subtype = 0;
        a->KeyboardMode = 1;
        a->NumberOfFunctionKeys = 12;
        a->NumberOfIndicators = 3;
        a->NumberOfKeysTotal = 101;
        a->InputDataQueueLength = sizeof(In->KbdRecords);     /* bytes, as ntddkbd.h has it */
        a->KeyRepeatMinimum.UnitId = 0;
        a->KeyRepeatMinimum.Rate = 2;
        a->KeyRepeatMinimum.Delay = 250;
        a->KeyRepeatMaximum.UnitId = 0;
        a->KeyRepeatMaximum.Rate = 30;
        a->KeyRepeatMaximum.Delay = 1000;
        *Information = sizeof(RDCUNT_KBD_ATTR);
        return RDCUNT_STATUS_SUCCESS;
    }
    case RDCUNT_IOCTL_KBD_TYPEMATIC:
        if (OutLength < sizeof(RDCUNT_TYPEMATIC)) {
            return RDCUNT_STATUS_BUFFER_TOO_SMALL;
        }
        lk = h->Lock(h->Context);
        *(RDCUNT_TYPEMATIC *)Buffer = In->Typematic;
        h->Unlock(h->Context, lk);
        *Information = sizeof(RDCUNT_TYPEMATIC);
        return RDCUNT_STATUS_SUCCESS;
    case RDCUNT_IOCTL_KBD_SET_TYPEMATIC: {
        RDCUNT_TYPEMATIC t;
        if (InLength < sizeof(RDCUNT_TYPEMATIC)) {
            return RDCUNT_STATUS_BUFFER_TOO_SMALL;
        }
        t = *(const RDCUNT_TYPEMATIC *)Buffer;
        lk = h->Lock(h->Context);
        In->Typematic = t;
        h->Unlock(h->Context, lk);
        Apply(In, RDCUNT_APPLY_TYPEMATIC);
        return RDCUNT_STATUS_SUCCESS;
    }
    case RDCUNT_IOCTL_KBD_INDICATORS:
        if (OutLength < sizeof(RDCUNT_INDICATORS)) {
            return RDCUNT_STATUS_BUFFER_TOO_SMALL;
        }
        lk = h->Lock(h->Context);
        *(RDCUNT_INDICATORS *)Buffer = In->Indicators;
        h->Unlock(h->Context, lk);
        *Information = sizeof(RDCUNT_INDICATORS);
        return RDCUNT_STATUS_SUCCESS;
    case RDCUNT_IOCTL_KBD_SET_INDICATORS: {
        RDCUNT_INDICATORS t;
        if (InLength < sizeof(RDCUNT_INDICATORS)) {
            return RDCUNT_STATUS_BUFFER_TOO_SMALL;
        }
        t = *(const RDCUNT_INDICATORS *)Buffer;
        lk = h->Lock(h->Context);
        In->Indicators = t;
        h->Unlock(h->Context, lk);
        Apply(In, RDCUNT_APPLY_LEDS);
        return RDCUNT_STATUS_SUCCESS;
    }
    case RDCUNT_IOCTL_KBD_TRANSLATION: {
        /* KEYBOARD_INDICATOR_TRANSLATION: its count, then the list */
        USHORT *t = (USHORT *)Buffer;
        if (OutLength < RDCUNT_TRANSLATION_BYTES) {
            return RDCUNT_STATUS_BUFFER_TOO_SMALL;
        }
        t[0] = 3;
        t[1] = 0x3A;
        t[2] = RDCUNT_CAPS_LOCK_ON;
        t[3] = 0x45;
        t[4] = RDCUNT_NUM_LOCK_ON;
        t[5] = 0x46;
        t[6] = RDCUNT_SCROLL_LOCK_ON;
        *Information = RDCUNT_TRANSLATION_BYTES;
        return RDCUNT_STATUS_SUCCESS;
    }
    default:
        return RDCUNT_STATUS_INVALID_REQUEST;
    }
}

static ULONG MouRequest(RDCUNT_INPUT *In, ULONG Code, void *Type3, void *Buffer, ULONG InLength,
                        ULONG OutLength, ULONG *Information)
{
    switch (Code) {
    case RDCUNT_IOCTL_MOU_CONNECT:
        return Connect(In, &In->Mou, Type3, InLength);
    case RDCUNT_IOCTL_MOU_DISCONNECT:
        return RDCUNT_STATUS_NOT_IMPLEMENTED;
    case RDCUNT_IOCTL_MOU_ENABLE:
        Enable(In, &In->Mou, 1);
        return RDCUNT_STATUS_SUCCESS;
    case RDCUNT_IOCTL_MOU_DISABLE:
        Enable(In, &In->Mou, 0);
        return RDCUNT_STATUS_SUCCESS;
    case RDCUNT_IOCTL_MOU_ATTRIBUTES: {
        RDCUNT_MOU_ATTR *a = (RDCUNT_MOU_ATTR *)Buffer;
        if (OutLength < sizeof(RDCUNT_MOU_ATTR)) {
            return RDCUNT_STATUS_BUFFER_TOO_SMALL;
        }
        Zero(a, sizeof(*a));
        a->MouseIdentifier = (USHORT)((In->Wheel && In->OsVersion >= 0x400) ? RDCUNT_WHEELMOUSE_I8042
                                                                           : RDCUNT_MOUSE_I8042);
        a->NumberOfButtons = 3;             /* 4 and 5 are not given (RdcuNtPointer) */
        a->SampleRate = 100;
        a->InputDataQueueLength = sizeof(In->MouRecords);     /* bytes, as ntddmou.h has it */
        *Information = sizeof(RDCUNT_MOU_ATTR);
        return RDCUNT_STATUS_SUCCESS;
    }
    default:
        return RDCUNT_STATUS_INVALID_REQUEST;
    }
}

ULONG RdcuNtRequest(RDCUNT_INPUT *In, ULONG Port, ULONG Code, void *Type3, void *Buffer,
                    ULONG InLength, ULONG OutLength, ULONG *Information)
{
    *Information = 0;
    if (Port == RDCUNT_PORT_KEYBOARD) {
        return KbdRequest(In, Code, Type3, Buffer, InLength, OutLength, Information);
    }
    return MouRequest(In, Code, Type3, Buffer, InLength, OutLength, Information);
}
