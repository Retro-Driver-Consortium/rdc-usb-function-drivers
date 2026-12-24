/*
 * rdcuhdth.c - host test of the HID core's report half (design record 0023,
 * section 2.2, step 1): the core made from a report descriptor and fed
 * reports by hand, with no USB below it, on a fake host of this file's own
 * that gives the contract's services (rdcuclsv.h) and the HID host's calls
 * (rdcuhdin.h) and answers the report half's way down (RDCUHID_DOWN). It
 * checks, as record 0023, section 5, step 1, lists:
 *
 *   - the lights asked of the host as an output report, unnumbered and
 *     with a report ID;
 *   - a digitizer's Device Mode read whole, changed and written back with
 *     the report's other bytes kept, its ID put back where the device left
 *     it out; a short read, a refused read, a cancel and a refused write
 *     each leaving the device as it is;
 *   - a touchpad's modes written with every feature read refused, no read
 *     asked;
 *   - one descriptor with a keyboard and a pointer: both taken, or the
 *     pointer alone with RDCUHID_K_ONE (the USB half's choice);
 *   - a keyboard and a pointer with fields in one report, unnumbered and
 *     of a shared report ID other than 0, both read; in reports of their
 *     own, each read by its own;
 *   - fields taken and fields not taken in one report, unnumbered and of
 *     a shared ID, the taken read; a report with no field taken dropped;
 *   - a transfer of several reports split at the lengths of the
 *     descriptor's input reports, whatever was taken: two of a keyboard
 *     alone, one of a collection not taken before the keyboard's, two of a
 *     touchpad; an ID of no input report ending the walk;
 *   - a descriptor past the report half's limit refused, one at it read;
 *   - keys let go at a reset and at the close, the repeat at its time,
 *     memory given back, no allocation failure leaking, no host call made
 *     and no way down taken with the lock held, nothing of the lower edge
 *     called.
 *
 * A host test's code: it uses the C library. Its descriptors are written
 * here from HID 1.11 (6.2.2, appendix B) and the HID Usage Tables (the
 * Keyboard/Keypad, Button, Consumer and Digitizers pages); none is a
 * device's. The touchpad's is the touchpad suite's Desc5 (tests/host/rdcuhdtg.c,
 * removed with the interim seam).
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define RDCUHID_CONTRACT_ONLY
#include "rdcuhdin.h"
#include "rdcuclut.h"

static int Checks;
static int Fails;

static void Check(int Ok, const char *What, int Line)
{
    Checks++;
    if (!Ok) {
        Fails++;
        printf("FAIL line %d: %s\n", Line, What);
    }
}
#define EQ(g, w, what) Check((long)(g) == (long)(w), (what), __LINE__)
#define CHECK(c, what) Check((c) ? 1 : 0, (what), __LINE__)
/* a rule held on every call: only a break of it is counted */
#define MUST(c, what) do { if (!(c)) Check(0, (what), __LINE__); } while (0)

/* ---- the fake host: the services ---- */

struct RdcuClHost {
    int Id;
};
static RDCUCL_HOST Host;
static int Held;                /* the lock held */
static int HeldCalls;           /* a host call or a way down taken with it held */
static int LowerCalls;          /* a call of the lower edge, or a wait: none is the report half's */
static ULONG Now = 1000;
static int TimerAsked;
static ULONG TimerDue;
static int Allocs, Frees, FailAt;

PVOID RdcuClMemAlloc(ULONG size)
{
    void *p;

    if (FailAt != 0 && --FailAt == 0) {
        return NULL;
    }
    p = calloc(1, size);
    if (p != NULL) {
        Allocs++;
    }
    return p;
}

void RdcuClMemFree(PVOID p)
{
    if (p != NULL) {
        Frees++;
    }
    free(p);
}

RDCUCL_TOKEN RdcuClLock(RDCUCL_HOST *host)
{
    MUST(host == &Host && !Held, "the lock: its own host's, not held twice");
    Held = 1;
    return (RDCUCL_TOKEN)&Held;
}

void RdcuClUnlock(RDCUCL_HOST *host, RDCUCL_TOKEN token)
{
    MUST(host == &Host && Held && token == (RDCUCL_TOKEN)&Held, "the unlock: held, its token");
    Held = 0;
}

ULONG RdcuClClockMs(void)
{
    return Now;
}

void RdcuClStall(ULONG us)
{
    (void)us;
    LowerCalls++;
}

ULONG RdcuClSleep(RDCUCL_HOST *host, ULONG ms)
{
    (void)host;
    (void)ms;
    LowerCalls++;
    return RDCUCL_WAIT_ELAPSED;
}

void RdcuClWakeWork(RDCUCL_HOST *host)
{
    (void)host;
    LowerCalls++;
}

void RdcuClTimerAt(RDCUCL_HOST *host, ULONG ms)
{
    MUST(host == &Host, "the timer: its own host's");
    if (!TimerAsked || (LONG)(Now + ms - TimerDue) < 0) {
        TimerDue = Now + ms;
    }
    TimerAsked = 1;
}

RDCUCL_STATUS RdcuClConfigGet(RDCUCL_HOST *host, ULONG setting, ULONG *value)
{
    (void)host;
    if (Held) {
        HeldCalls++;
    }
    if (setting == 1) {
        *value = 900;
        return RDCUCL_OK;
    }
    if (setting == 0) {
        *value = 0;
        return RDCUCL_OK;
    }
    return RDCUCL_E_PARAM;
}

BOOLEAN RdcuClLogLine(const char *text)
{
    (void)text;
    return TRUE;
}

/* ---- the lower edge: never the report half's ---- */

RDCUCL_STATUS RdcuClDevInfo(RDCUCL_DEV *dev, RDCUCL_DEV_INFO *info)
{
    (void)dev;
    (void)info;
    LowerCalls++;
    return RDCUCL_E_PARAM;
}

RDCUCL_STATUS RdcuClDevControl(RDCUCL_DEV *dev, const UCHAR *setup, PVOID buffer, ULONG length, ULONG timeout_ms,
                               ULONG *bytes)
{
    (void)dev;
    (void)setup;
    (void)buffer;
    (void)length;
    (void)timeout_ms;
    (void)bytes;
    LowerCalls++;
    return RDCUCL_E_PARAM;
}

RDCUCL_STATUS RdcuClDevQuery(RDCUCL_DEV *dev, ULONG name, ULONG *value)
{
    (void)dev;
    (void)name;
    (void)value;
    LowerCalls++;
    return RDCUCL_E_PARAM;
}

RDCUCL_STATUS RdcuClPipeOpen(RDCUCL_DEV *dev, const UCHAR *endpoint, const RDCUCL_PIPE_CAPS *caps, RDCUCL_PIPE **pipe)
{
    (void)dev;
    (void)endpoint;
    (void)caps;
    (void)pipe;
    LowerCalls++;
    return RDCUCL_E_PARAM;
}

RDCUCL_STATUS RdcuClPipeClose(RDCUCL_PIPE *pipe)
{
    (void)pipe;
    LowerCalls++;
    return RDCUCL_E_PARAM;
}

RDCUCL_STATUS RdcuClPipeReset(RDCUCL_PIPE *pipe)
{
    (void)pipe;
    LowerCalls++;
    return RDCUCL_E_PARAM;
}

RDCUCL_STATUS RdcuClXferSubmit(RDCUCL_XFER *xfer)
{
    (void)xfer;
    LowerCalls++;
    return RDCUCL_E_PARAM;
}

/* ---- the HID host's calls ---- */

static USB_KEY_EVENT Key[64];
static int NKey;
static USB_MOUSE_EVENT Mou[64];
static int NMou;

void RdcuHidKeys(RDCUCL_HOST *host, const USB_KEY_EVENT *events, ULONG count)
{
    ULONG i;

    MUST(host == &Host, "keys: its own host's");
    if (Held) {
        HeldCalls++;
    }
    for (i = 0; i < count && NKey < 64; i++) {
        Key[NKey++] = events[i];
    }
}

void RdcuHidPointer(RDCUCL_HOST *host, const USB_MOUSE_EVENT *event)
{
    MUST(host == &Host, "pointer: its own host's");
    if (Held) {
        HeldCalls++;
    }
    if (NMou < 64) {
        Mou[NMou++] = *event;
    }
}

BOOLEAN RdcuHidPadAllowed(RDCUCL_HOST *host)
{
    (void)host;
    if (Held) {
        HeldCalls++;
    }
    return TRUE;
}

void RdcuHidRepeatBegins(RDCUCL_HOST *host)
{
    (void)host;
    if (Held) {
        HeldCalls++;
    }
}

BOOLEAN RdcuHidRepeatAllowed(RDCUCL_HOST *host)
{
    (void)host;
    if (Held) {
        HeldCalls++;
    }
    return TRUE;
}

/* ---- the way down, as a host gives it ---- */

static struct {
    int Kind;                   /* 1 output, 2 feature get, 3 feature set */
    UCHAR Id;
    ULONG Len;
    UCHAR Data[32];
} Down[16];
static int NDown;
static RDCUCL_STATUS GetStatus;     /* FeatureGet's answer */
static RDCUCL_STATUS SetStatus;     /* FeatureSet's */
static UCHAR GetData[32];           /* the bytes FeatureGet gives */
static ULONG GetGot;                /* and their count */
static int DownCtx;

static void DownLog(int Kind, UCHAR Id, const UCHAR *Data, ULONG Len)
{
    if (Held) {
        HeldCalls++;
    }
    if (NDown < 16) {
        Down[NDown].Kind = Kind;
        Down[NDown].Id = Id;
        Down[NDown].Len = Len;
        memset(Down[NDown].Data, 0, sizeof(Down[NDown].Data));
        if (Data != NULL) {
            memcpy(Down[NDown].Data, Data, Len < 32 ? Len : 32);
        }
        NDown++;
    }
}

static RDCUCL_STATUS DnOutput(void *Ctx, UCHAR Id, const UCHAR *Data, ULONG Len)
{
    MUST(Ctx == &DownCtx, "output: the context given at the open");
    DownLog(1, Id, Data, Len);
    return RDCUCL_OK;
}

static RDCUCL_STATUS DnFeatureGet(void *Ctx, UCHAR Id, UCHAR *Data, ULONG Room, ULONG *Got)
{
    ULONG n = GetGot < Room ? GetGot : Room;

    MUST(Ctx == &DownCtx, "feature read: the context given at the open");
    DownLog(2, Id, NULL, Room);
    if (GetStatus == RDCUCL_OK) {
        memcpy(Data, GetData, n);
        *Got = n;
    } else {
        *Got = 0;
    }
    return GetStatus;
}

static RDCUCL_STATUS DnFeatureSet(void *Ctx, UCHAR Id, const UCHAR *Data, ULONG Len)
{
    MUST(Ctx == &DownCtx, "feature write: the context given at the open");
    DownLog(3, Id, Data, Len);
    return SetStatus;
}

static const RDCUHID_DOWN Dn = { DnOutput, DnFeatureGet, DnFeatureSet };

static void Clear(void)
{
    NKey = NMou = NDown = 0;
    TimerAsked = 0;
}

static RDCUHID_INFO Took[2];
static ULONG NTook;

static RDCUHID_RP *Open(const UCHAR *Desc, ULONG Len, ULONG Kinds)
{
    RDCUHID_RP *rp = NULL;
    RDCUCL_STATUS r;

    Clear();
    memset(Took, 0, sizeof(Took));
    NTook = 0;
    r = RdcuHidRpOpen(&Host, Desc, Len, 0x1234, 0x5678, Kinds, &Dn, &DownCtx, Took, &NTook, &rp);
    if (r != RDCUCL_OK) {
        return NULL;
    }
    return rp;
}

static int HasKey(USHORT Usage, USHORT Flags)
{
    int i;

    for (i = 0; i < NKey; i++) {
        if (Key[i].Usage == Usage && Key[i].Flags == Flags) {
            return 1;
        }
    }
    return 0;
}

/* ---- descriptors ---- */

/* A keyboard (HID 1.11, appendix B.1, in report protocol): 8 modifier bits, a
   reserved byte, 5 lights and 3 bits of padding out, 6 keys of 8 bits in.
   ID, when not 0, its report ID. */
#define KBD(id) \
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, id, \
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02, \
    0x95, 0x01, 0x75, 0x08, 0x81, 0x01, \
    0x95, 0x05, 0x75, 0x01, 0x05, 0x08, 0x19, 0x01, 0x29, 0x05, 0x91, 0x02, \
    0x95, 0x01, 0x75, 0x03, 0x91, 0x01, \
    0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00, \
    0xC0
#define KBD0 \
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, \
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02, \
    0x95, 0x01, 0x75, 0x08, 0x81, 0x01, \
    0x95, 0x05, 0x75, 0x01, 0x05, 0x08, 0x19, 0x01, 0x29, 0x05, 0x91, 0x02, \
    0x95, 0x01, 0x75, 0x03, 0x91, 0x01, \
    0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00, \
    0xC0
/* A mouse: 3 buttons, 5 bits of padding, X and Y relative in 8 bits each */
#define MOUSE_BODY \
    0x09, 0x01, 0xA1, 0x00, \
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02, \
    0x95, 0x01, 0x75, 0x05, 0x81, 0x01, \
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06, \
    0xC0, 0xC0
#define MOUSE(id) 0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, id, MOUSE_BODY
#define MOUSE0 0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, MOUSE_BODY
/* A consumer control: one usage of 16 bits (the Consumer page), a collection the core does
   not take */
#define CONS_BODY \
    0x15, 0x00, 0x26, 0xFF, 0x03, 0x19, 0x00, 0x2A, 0xFF, 0x03, 0x75, 0x10, 0x95, 0x01, 0x81, 0x00, 0xC0
#define CONS(id) 0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, id, CONS_BODY
#define CONS0 0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, CONS_BODY

static const UCHAR DescKbd0[] = { KBD0 };
static const UCHAR DescKbd2[] = { KBD(2) };
static const UCHAR DescKbdMouse0[] = { KBD0, MOUSE0 };      /* one unnumbered report of both */
static const UCHAR DescKbdMouse2[] = { KBD(2), MOUSE(2) };  /* one report of ID 2 of both */
static const UCHAR DescKbdMouse12[] = { KBD(1), MOUSE(2) }; /* a report of each */
static const UCHAR DescKbdCons0[] = { KBD0, CONS0 };
static const UCHAR DescKbdCons3[] = { KBD(3), CONS(3) };
static const UCHAR DescKbdCons34[] = { KBD(3), CONS(4) };

/* A multi-touch screen, report 1, with a Device Configuration collection, feature report 3:
   Device Mode and Device Identifier, 0..10 in 8 bits each (the absolute
   pointers' suite's, tests/host/rdcuhdta.c, removed with the interim seam) */
#define FINGER \
    0x09, 0x22, 0xA1, 0x02, \
    0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, \
    0x09, 0x47, 0x81, 0x02, 0x95, 0x06, 0x81, 0x03, \
    0x09, 0x51, 0x25, 0x0F, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02, \
    0x05, 0x01, 0x26, 0xFF, 0x0F, 0x75, 0x10, 0x09, 0x30, 0x81, 0x02, 0x09, 0x31, 0x81, 0x02, \
    0x05, 0x0D, 0xC0
static const UCHAR DescMt[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x85, 0x01,
    FINGER, FINGER,
    0x09, 0x54, 0x15, 0x00, 0x25, 0x0A, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0xC0,
    0x05, 0x0D, 0x09, 0x0E, 0xA1, 0x01, 0x85, 0x03, 0x09, 0x23, 0xA1, 0x02,
    0x09, 0x52, 0x09, 0x53, 0x15, 0x00, 0x25, 0x0A, 0x75, 0x08, 0x95, 0x02, 0xB1, 0x02,
    0xC0, 0xC0
};

/* A precision touchpad of five fingers with its configuration collection: Input Mode in
   feature report 3, Surface and Button Switch in feature report 4 (the touchpad
   suite's Desc5) */
#undef FINGER
#define FINGER \
    0x09, 0x22, 0xA1, 0x02, \
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, \
    0x09, 0x47, 0x81, 0x02, \
    0x09, 0x42, 0x81, 0x02, \
    0x95, 0x06, 0x81, 0x03, \
    0x75, 0x08, 0x95, 0x01, 0x25, 0x0F, 0x09, 0x51, 0x81, 0x02, \
    0x05, 0x01, 0x15, 0x00, 0x26, 0xE8, 0x03, 0x75, 0x10, 0x95, 0x01, \
    0x55, 0x0E, 0x65, 0x11, 0x35, 0x00, 0x46, 0xE8, 0x03, 0x09, 0x30, 0x81, 0x02, \
    0x26, 0x58, 0x02, 0x46, 0x58, 0x02, 0x09, 0x31, 0x81, 0x02, \
    0x05, 0x0D, 0xC0
static const UCHAR DescPtp[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x05, 0x09, 0x01, 0xA1, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x02, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x95, 0x06, 0x81, 0x03,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06,
    0xC0, 0xC0,
    0x05, 0x0D, 0x09, 0x05, 0xA1, 0x01, 0x85, 0x01,
    FINGER, FINGER, FINGER, FINGER, FINGER,
    0x55, 0x0C, 0x66, 0x01, 0x10, 0x47, 0xFF, 0xFF, 0x00, 0x00, 0x27, 0xFF, 0xFF, 0x00, 0x00,
    0x75, 0x10, 0x95, 0x01, 0x09, 0x56, 0x81, 0x02,
    0x09, 0x54, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0x05, 0x09, 0x09, 0x01, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02,
    0x95, 0x07, 0x81, 0x03,
    0x05, 0x0D, 0x85, 0x02, 0x09, 0x55, 0x25, 0x05, 0x75, 0x08, 0x95, 0x01, 0xB1, 0x02,
    0xC0,
    0x05, 0x0D, 0x09, 0x0E, 0xA1, 0x01,
    0x85, 0x03, 0x09, 0x22, 0xA1, 0x02,
    0x09, 0x52, 0x15, 0x00, 0x25, 0x0A, 0x75, 0x08, 0x95, 0x01, 0xB1, 0x02, 0xC0,
    0x09, 0x22, 0xA1, 0x00, 0x85, 0x04,
    0x09, 0x57, 0x09, 0x58, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0xB1, 0x02,
    0x95, 0x06, 0xB1, 0x03, 0xC0,
    0xC0
};

/* An absolute pointer on report 1, with a two-byte logical maximum of 32767. */
static const UCHAR DescAbs32767[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x01, 0x09, 0x01, 0xA1, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x03, 0x81, 0x02,
    0x75, 0x05, 0x95, 0x01, 0x81, 0x03,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x00, 0x26, 0xFF, 0x7F, 0x75, 0x10, 0x95, 0x02, 0x81, 0x02,
    0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x01, 0x81, 0x06,
    0x05, 0x0C, 0x0A, 0x38, 0x02, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x01, 0x81, 0x06,
    0xC0, 0xC0
};

/* A digitizer of HID application 0D/App, report ID Id: one finger or pen with its tip
   switch, X and Y */
#define DIGI(app, id) \
    0x05, 0x0D, 0x09, app, 0xA1, 0x01, 0x85, id, 0x09, 0x22, 0xA1, 0x02, \
    0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, \
    0x95, 0x07, 0x81, 0x03, \
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x26, 0xFF, 0x0F, 0x75, 0x10, 0x95, 0x02, 0x81, 0x02, \
    0xC0, 0xC0

static const UCHAR DescScreen[] = { DIGI(0x04, 1) };
static const UCHAR DescPen[] = { DIGI(0x02, 1) };
static const UCHAR DescTablet[] = { DIGI(0x01, 1) };
static const UCHAR DescMouseScreen[] = { MOUSE(2), DIGI(0x04, 1) };
static const UCHAR DescKbdScreen[] = { KBD(2), DIGI(0x04, 1) };
/* X of a touch screen and Y of a pen under one report ID: a pointer of neither */
static const UCHAR DescMouseTwoApps[] = {
    MOUSE(2),
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x85, 0x08,
    0x05, 0x01, 0x15, 0x00, 0x26, 0xFF, 0x0F, 0x75, 0x10, 0x95, 0x01, 0x09, 0x30, 0x81, 0x02,
    0xC0,
    0x05, 0x0D, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x08,
    0x05, 0x01, 0x09, 0x31, 0x81, 0x02,
    0xC0
};
/* a pen with In Range and no tip switch */
static const UCHAR DescMousePenNoTip[] = {
    MOUSE(2),
    0x05, 0x0D, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x07, 0x09, 0x20, 0xA1, 0x00,
    0x09, 0x32, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x95, 0x07, 0x81, 0x03,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x26, 0xFF, 0x0F, 0x75, 0x10, 0x95, 0x02, 0x81, 0x02,
    0xC0, 0xC0
};
/* a touch screen application with X in one report and Y in another: no pointer of it */
static const UCHAR DescMouseSplit[] = {
    MOUSE(2),
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01,
    0x05, 0x01, 0x15, 0x00, 0x26, 0xFF, 0x0F, 0x75, 0x10, 0x95, 0x01,
    0x85, 0x08, 0x09, 0x30, 0x81, 0x02,
    0x85, 0x09, 0x09, 0x31, 0x81, 0x02,
    0xC0
};
/* three tablet reports fill the digitizer slots before the screen's */
static const UCHAR DescMouseTabletsScreen[] = { MOUSE(2), DIGI(0x01, 3), DIGI(0x01, 4), DIGI(0x01, 5), DIGI(0x04, 6) };

/* ---- the tests ---- */

static void ScreenOf(const UCHAR *Desc, ULONG Len, int Screen, ULONG N, const char *What)
{
    RDCUHID_RP *rp = Open(Desc, Len, RDCUHID_K_ALL);

    CHECK(rp != NULL, What);
    if (rp != NULL) {
        EQ(NTook, N, What);
        EQ((Took[0].Flags & RDCUHID_F_SCREEN) != 0, Screen, What);
        RdcuHidRpClose(rp);
    }
}

static void TestScreen(void)
{
    ScreenOf(DescScreen, sizeof(DescScreen), 1, 1, "a touch screen: marked a screen");
    ScreenOf(DescPen, sizeof(DescPen), 1, 1, "a pen: marked a screen");
    ScreenOf(DescMt, sizeof(DescMt), 1, 1, "a touch screen of two contacts: marked a screen");
    ScreenOf(DescMouseScreen, sizeof(DescMouseScreen), 1, 1, "a touch screen beside a mouse collection: marked");
    ScreenOf(DescKbdScreen, sizeof(DescKbdScreen), 1, 2, "a touch screen and a keyboard: marked, both taken");
    ScreenOf(DescMouseTabletsScreen, sizeof(DescMouseTabletsScreen), 1, 1, "a screen behind three tablet reports: marked");
    ScreenOf(DescMousePenNoTip, sizeof(DescMousePenNoTip), 1, 1, "a pen with no tip switch: marked");
    ScreenOf(DescMouseSplit, sizeof(DescMouseSplit), 0, 1, "X and Y in two reports: no screen");
    ScreenOf(DescMouseTwoApps, sizeof(DescMouseTwoApps), 0, 1, "X and Y in two applications: no screen");
    ScreenOf(DescTablet, sizeof(DescTablet), 0, 1, "a digitizer tablet: no screen");
    ScreenOf(DescAbs32767, sizeof(DescAbs32767), 0, 1, "an absolute mouse: no screen");
    ScreenOf(DescPtp, sizeof(DescPtp), 0, 1, "a touch pad: no screen");
    ScreenOf(DescKbd0, sizeof(DescKbd0), 0, 1, "a keyboard: no screen");
    EQ(Allocs, Frees, "screens: every allocation given back");
}


static void TestKinds(void)
{
    RDCUHID_RP *rp;

    rp = Open(DescKbdMouse0, sizeof(DescKbdMouse0), RDCUHID_K_ALL);
    CHECK(rp != NULL, "keyboard and pointer: opened");
    EQ(NTook, 2, "keyboard and pointer: both taken");
    EQ(Took[0].Kind, RDCUHID_POINTER, "keyboard and pointer: the pointer first");
    EQ(Took[0].Buttons, 3, "keyboard and pointer: its three buttons");
    EQ(Took[1].Kind, RDCUHID_KEYBOARD, "keyboard and pointer: then the keyboard");
    if (rp != NULL) {
        RdcuHidRpClose(rp);
    }
    rp = Open(DescKbdMouse0, sizeof(DescKbdMouse0), RDCUHID_K_ALL | RDCUHID_K_ONE);
    CHECK(rp != NULL && NTook == 1 && Took[0].Kind == RDCUHID_POINTER,
          "keyboard and pointer, one kind (the USB half's): the pointer alone");
    if (rp != NULL) {
        RdcuHidRpClose(rp);
    }
    rp = Open(DescKbdMouse0, sizeof(DescKbdMouse0), RDCUHID_K_KEYBOARD);
    CHECK(rp != NULL && NTook == 1 && Took[0].Kind == RDCUHID_KEYBOARD, "keyboard and pointer, keyboard asked: it alone");
    if (rp != NULL) {
        RdcuHidRpClose(rp);
    }
    rp = Open(DescKbdCons0, sizeof(DescKbdCons0), RDCUHID_K_ALL);
    CHECK(rp != NULL && NTook == 1 && Took[0].Kind == RDCUHID_KEYBOARD, "keyboard and consumer control: the keyboard alone");
    if (rp != NULL) {
        RdcuHidRpClose(rp);
    }
    rp = Open(DescKbd0, sizeof(DescKbd0), RDCUHID_K_POINTER | RDCUHID_K_TOUCHPAD);
    CHECK(rp == NULL, "a keyboard, no keyboard asked: nothing taken, refused");
    rp = Open(DescPtp, sizeof(DescPtp), RDCUHID_K_ALL);
    CHECK(rp != NULL && NTook == 1 && Took[0].Kind == RDCUHID_TOUCHPAD, "a touchpad: taken as one, its mouse collection not");
    if (rp != NULL) {
        RdcuHidRpClose(rp);
    }
    EQ(Allocs, Frees, "kinds: every allocation given back");
}

/* a keyboard's report in report protocol: shift held, a and b down */
static void KbdBytes(UCHAR *p)
{
    memset(p, 0, 8);
    p[0] = 0x02;
    p[2] = 0x04;
    p[3] = 0x05;
}

static void TestShared(void)
{
    UCHAR r[16];
    RDCUHID_RP *rp;

    /* unnumbered: the keyboard's eight bytes, then the mouse's three */
    rp = Open(DescKbdMouse0, sizeof(DescKbdMouse0), RDCUHID_K_ALL);
    if (rp == NULL) {
        CHECK(0, "unnumbered keyboard and pointer: opened");
        return;
    }
    KbdBytes(r);
    r[8] = 0x01;
    r[9] = 0x05;
    r[10] = 0xFB;
    RdcuHidRpInput(rp, r, 11);
    CHECK(HasKey(0xE1, UKEY_MAKE) && HasKey(0x04, UKEY_MAKE) && HasKey(0x05, UKEY_MAKE),
          "one unnumbered report: the keyboard's keys read");
    CHECK(NMou == 1 && Mou[0].X == 5 && Mou[0].Y == -5 && (Mou[0].ButtonFlags & UMOU_LEFT_DOWN),
          "one unnumbered report: the pointer's motion and button read");
    RdcuHidRpClose(rp);

    /* one report of ID 2 for both */
    rp = Open(DescKbdMouse2, sizeof(DescKbdMouse2), RDCUHID_K_ALL);
    if (rp == NULL) {
        CHECK(0, "keyboard and pointer of report 2: opened");
        return;
    }
    r[0] = 2;
    KbdBytes(r + 1);
    r[9] = 0x02;
    r[10] = 0xFE;
    r[11] = 0x03;
    RdcuHidRpInput(rp, r, 12);
    CHECK(HasKey(0xE1, UKEY_MAKE) && HasKey(0x04, UKEY_MAKE), "a shared report 2: the keyboard's keys read");
    CHECK(NMou == 1 && Mou[0].X == -2 && Mou[0].Y == 3 && (Mou[0].ButtonFlags & UMOU_RIGHT_DOWN),
          "a shared report 2: the pointer's motion and button read");
    Clear();
    r[0] = 7;
    RdcuHidRpInput(rp, r, 12);
    CHECK(NKey == 0 && NMou == 0, "a report of an ID of no collection: dropped");
    RdcuHidRpClose(rp);

    /* a report of each: each read by its own */
    rp = Open(DescKbdMouse12, sizeof(DescKbdMouse12), RDCUHID_K_ALL);
    if (rp == NULL) {
        CHECK(0, "keyboard 1 and pointer 2: opened");
        return;
    }
    r[0] = 1;
    KbdBytes(r + 1);
    RdcuHidRpInput(rp, r, 9);
    CHECK(HasKey(0x04, UKEY_MAKE) && NMou == 0, "report 1: the keyboard's, the pointer given nothing");
    Clear();
    r[0] = 2;
    r[1] = 0x04;
    r[2] = 0x01;
    r[3] = 0x01;
    RdcuHidRpInput(rp, r, 4);
    CHECK(NKey == 0 && NMou == 1 && (Mou[0].ButtonFlags & UMOU_MIDDLE_DOWN), "report 2: the pointer's, no key");
    Clear();
    /* both in one transfer: split at their lengths, each read */
    r[0] = 1;
    memset(r + 1, 0, 8);
    r[9] = 2;
    r[10] = 0;
    r[11] = 0x10;
    r[12] = 0;
    RdcuHidRpInput(rp, r, 13);
    CHECK(HasKey(0x04, UKEY_BREAK) && NMou == 1 && Mou[0].X == 16, "a transfer of both reports: each read");
    RdcuHidRpClose(rp);
    EQ(Allocs, Frees, "shared reports: every allocation given back");
}

static void TestNotTaken(void)
{
    UCHAR r[16];
    RDCUHID_RP *rp;

    rp = Open(DescKbdCons0, sizeof(DescKbdCons0), RDCUHID_K_ALL);
    if (rp == NULL) {
        CHECK(0, "keyboard and consumer control, unnumbered: opened");
        return;
    }
    KbdBytes(r);
    r[8] = 0xE9;
    r[9] = 0x00;
    RdcuHidRpInput(rp, r, 10);
    CHECK(HasKey(0x04, UKEY_MAKE) && HasKey(0x05, UKEY_MAKE) && NKey == 3 && NMou == 0,
          "unnumbered, a field not taken beside: the keys alone read");
    RdcuHidRpClose(rp);

    rp = Open(DescKbdCons3, sizeof(DescKbdCons3), RDCUHID_K_ALL);
    if (rp == NULL) {
        CHECK(0, "keyboard and consumer control of report 3: opened");
        return;
    }
    r[0] = 3;
    KbdBytes(r + 1);
    r[9] = 0xE9;
    r[10] = 0x00;
    RdcuHidRpInput(rp, r, 11);
    CHECK(HasKey(0x04, UKEY_MAKE) && NKey == 3 && NMou == 0, "a shared report 3: the keys alone read");
    RdcuHidRpClose(rp);

    rp = Open(DescKbdCons34, sizeof(DescKbdCons34), RDCUHID_K_ALL);
    if (rp == NULL) {
        CHECK(0, "keyboard 3 and consumer control 4: opened");
        return;
    }
    r[0] = 4;
    r[1] = 0xE9;
    r[2] = 0x00;
    RdcuHidRpInput(rp, r, 3);
    CHECK(NKey == 0 && NMou == 0, "a report with no field taken: dropped");
    RdcuHidRpClose(rp);
    EQ(Allocs, Frees, "fields not taken: every allocation given back");
}

/* one finger of the touchpad, slot 0, touching and confident at X, the scan time Scan */
static void PadReport(UCHAR *r, int X, int Scan)
{
    memset(r, 0, 35);
    r[0] = 1;
    r[1] = 0x03;
    r[2] = 1;
    r[3] = (UCHAR)(X & 0xFF);
    r[4] = (UCHAR)(X >> 8);
    r[5] = 200;
    r[31] = (UCHAR)(Scan & 0xFF);
    r[32] = (UCHAR)(Scan >> 8);
    r[33] = 1;
}

/* a transfer of several reports, split at the lengths of the descriptor's input reports
   whatever was taken (record 0023, section 8) */
static void TestTransfers(void)
{
    UCHAR r[80];
    RDCUHID_RP *rp;
    int i, moved = 0;

    rp = Open(DescKbd2, sizeof(DescKbd2), RDCUHID_K_ALL);
    if (rp == NULL) {
        CHECK(0, "a keyboard of report 2: opened");
        return;
    }
    memset(r, 0, sizeof(r));
    r[0] = 2;
    r[3] = 0x04;
    r[9] = 2;
    RdcuHidRpInput(rp, r, 18);
    CHECK(HasKey(0x04, UKEY_MAKE) && HasKey(0x04, UKEY_BREAK), "a keyboard alone, two reports in one transfer: the make, then the break");
    Clear();
    Now += 600;
    RdcuHidRpTimer(rp);
    EQ(NKey, 0, "and no repeat after the break");
    RdcuHidRpClose(rp);

    rp = Open(DescKbdCons34, sizeof(DescKbdCons34), RDCUHID_K_ALL);
    if (rp == NULL) {
        CHECK(0, "keyboard 3 and consumer control 4: opened");
        return;
    }
    memset(r, 0, sizeof(r));
    r[0] = 4;
    r[1] = 0xE9;
    r[3] = 3;
    r[6] = 0x05;
    RdcuHidRpInput(rp, r, 12);
    CHECK(NKey == 1 && HasKey(0x05, UKEY_MAKE), "a report of no field taken, then the keyboard's, in one transfer: the key read");
    Clear();
    r[0] = 9;
    RdcuHidRpInput(rp, r, 12);
    EQ(NKey, 0, "an ID of no input report first: the walk ends");
    RdcuHidRpClose(rp);

    rp = Open(DescPtp, sizeof(DescPtp), RDCUHID_K_ALL);
    if (rp == NULL) {
        CHECK(0, "a touchpad: opened");
        return;
    }
    PadReport(r, 300, 100);
    RdcuHidRpInput(rp, r, 35);
    Clear();
    PadReport(r, 400, 200);
    PadReport(r + 35, 500, 300);
    RdcuHidRpInput(rp, r, 70);
    for (i = 0; i < NMou; i++) {
        if (!Mou[i].Absolute && Mou[i].X > 0) {
            moved++;
        }
    }
    CHECK(moved == 2, "a touchpad, two reports in one transfer: each read, two motions to the right");
    RdcuHidRpClose(rp);
    EQ(Allocs, Frees, "transfers: every allocation given back");
}

static void TestAbsRange(void)
{
    static const struct {
        USHORT RawX, RawY;
        LONG X, Y;
    } cases[] = {
        { 32767, 32767, 65535, 65535 },
        { 16384, 16384, 32768, 32768 },
        {     0,     0,     0,     0 },
        { 32767,     0, 65535,     0 },
        {     0, 32767,     0, 65535 },
        { 32768, 32768, 65535, 65535 }
    };
    UCHAR r[8] = { 1, 0, 0, 0, 0, 0, 0, 0 };
    RDCUHID_RP *rp;
    unsigned int i;

    rp = Open(DescAbs32767, sizeof(DescAbs32767), RDCUHID_K_ALL);
    CHECK(rp != NULL, "absolute pointer of report 1: opened");
    if (rp != NULL) {
        EQ(NTook, 1, "absolute pointer of report 1: one kind taken");
        EQ(Took[0].Kind, RDCUHID_POINTER, "absolute pointer of report 1: taken as a pointer");
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            RdcuClUtPut16(r + 2, cases[i].RawX);
            RdcuClUtPut16(r + 4, cases[i].RawY);
            Clear();
            RdcuHidRpInput(rp, r, sizeof(r));
            EQ(NMou, 1, "absolute pointer of report 1: one event");
            if (NMou == 1) {
                CHECK(Mou[0].Absolute, "absolute pointer of report 1: absolute event");
                EQ(Mou[0].X, cases[i].X, "absolute pointer of report 1: scaled X");
                EQ(Mou[0].Y, cases[i].Y, "absolute pointer of report 1: scaled Y");
            }
        }
        RdcuHidRpClose(rp);
    }
    EQ(Allocs, Frees, "absolute pointer of report 1: every allocation given back");
}

static void TestLeds(void)
{
    RDCUHID_RP *rp;

    rp = Open(DescKbd0, sizeof(DescKbd0), RDCUHID_K_ALL);
    if (rp == NULL) {
        CHECK(0, "a keyboard: opened");
        return;
    }
    RdcuHidRpSetLeds(rp, ULED_NUM | ULED_CAPS);
    CHECK(NDown == 1 && Down[0].Kind == 1 && Down[0].Id == 0 && Down[0].Len == 1 && Down[0].Data[0] == 0x03,
          "unnumbered: the lights as one byte, Num Lock and Caps Lock");
    Clear();
    RdcuHidRpSetLeds(rp, ULED_SCROLL);
    CHECK(NDown == 1 && Down[0].Kind == 1 && Down[0].Data[0] == 0x04, "unnumbered: Scroll Lock");
    RdcuHidRpClose(rp);

    rp = Open(DescKbd2, sizeof(DescKbd2), RDCUHID_K_ALL);
    if (rp == NULL) {
        CHECK(0, "a keyboard of report 2: opened");
        return;
    }
    RdcuHidRpSetLeds(rp, ULED_CAPS);
    CHECK(NDown == 1 && Down[0].Kind == 1 && Down[0].Id == 2 && Down[0].Len == 2 && Down[0].Data[0] == 2 &&
          Down[0].Data[1] == 0x02, "report 2: its ID, then Caps Lock");
    RdcuHidRpClose(rp);

    rp = Open(DescKbdMouse12, sizeof(DescKbdMouse12), RDCUHID_K_ALL);
    if (rp != NULL) {
        RdcuHidRpSetLeds(rp, ULED_NUM);
        CHECK(NDown == 1 && Down[0].Id == 1 && Down[0].Data[1] == 0x01, "a keyboard beside a pointer: its lights");
        RdcuHidRpClose(rp);
    }
    rp = Open(DescKbdMouse0, sizeof(DescKbdMouse0), RDCUHID_K_POINTER);
    if (rp != NULL) {
        RdcuHidRpSetLeds(rp, ULED_NUM);
        EQ(NDown, 0, "a pointer alone: no lights");
        RdcuHidRpClose(rp);
    }
}

static void DevModeSetup(RDCUCL_STATUS Get, ULONG Got, RDCUCL_STATUS Set)
{
    Clear();
    GetStatus = Get;
    GetGot = Got;
    SetStatus = Set;
    GetData[0] = 0x03;
    GetData[1] = 0x00;
    GetData[2] = 0x55;
}

static void TestDevMode(void)
{
    RDCUHID_RP *rp;

    rp = Open(DescMt, sizeof(DescMt), RDCUHID_K_ALL);
    if (rp == NULL) {
        CHECK(0, "a touch screen with a Device Mode: opened");
        return;
    }
    EQ(NDown, 0, "the open sends nothing down");
    DevModeSetup(RDCUCL_OK, 3, RDCUCL_OK);
    RdcuHidRpModes(rp);
    CHECK(NDown == 2 && Down[0].Kind == 2 && Down[0].Id == 3 && Down[0].Len == 3, "Device Mode: read first, report 3 whole");
    CHECK(NDown == 2 && Down[1].Kind == 3 && Down[1].Id == 3 && Down[1].Len == 3 && Down[1].Data[0] == 3 &&
          Down[1].Data[1] == 2 && Down[1].Data[2] == 0x55,
          "Device Mode: written back, multi-input, the Device Identifier kept");
    DevModeSetup(RDCUCL_OK, 3, RDCUCL_OK);
    GetData[0] = 0x00;
    RdcuHidRpModes(rp);
    CHECK(NDown == 2 && Down[1].Kind == 3 && Down[1].Data[0] == 3, "Device Mode: its ID put back where the answer left it out");
    DevModeSetup(RDCUCL_OK, 2, RDCUCL_OK);
    RdcuHidRpModes(rp);
    CHECK(NDown == 1 && Down[0].Kind == 2, "a short read: nothing written");
    DevModeSetup(RDCUCL_E_STALL, 0, RDCUCL_OK);
    RdcuHidRpModes(rp);
    CHECK(NDown == 1 && Down[0].Kind == 2, "a refused read: nothing written");
    DevModeSetup(RDCUCL_E_CANCELLED, 0, RDCUCL_OK);
    RdcuHidRpModes(rp);
    CHECK(NDown == 1 && Down[0].Kind == 2, "a cancelled read: nothing written");
    DevModeSetup(RDCUCL_OK, 3, RDCUCL_E_STALL);
    RdcuHidRpModes(rp);
    CHECK(NDown == 2 && Down[1].Kind == 3, "a refused write: written once, nothing more");
    RdcuHidRpClose(rp);
    EQ(Allocs, Frees, "Device Mode: every allocation given back");
}

static void TestPtpModes(void)
{
    RDCUHID_RP *rp;
    int i, sets = 0, gets = 0;

    rp = Open(DescPtp, sizeof(DescPtp), RDCUHID_K_ALL);
    if (rp == NULL) {
        CHECK(0, "a touchpad: opened");
        return;
    }
    DevModeSetup(RDCUCL_E_STALL, 0, RDCUCL_OK);
    RdcuHidRpModes(rp);
    for (i = 0; i < NDown; i++) {
        if (Down[i].Kind == 2) gets++;
        if (Down[i].Kind == 3) sets++;
    }
    EQ(gets, 0, "a touchpad: no feature read asked");
    CHECK(sets >= 2 && Down[0].Kind == 3 && Down[0].Id == 3 && Down[0].Len == 2 && Down[0].Data[0] == 3 &&
          Down[0].Data[1] == 3, "a touchpad: Input Mode 3 written first, report 3, with every read refused");
    CHECK(sets >= 2 && Down[1].Kind == 3 && Down[1].Id == 4 && Down[1].Data[0] == 4 && (Down[1].Data[1] & 3) == 3,
          "a touchpad: then the surface and the button reported, report 4");
    RdcuHidRpClose(rp);
}

static void TestLimit(void)
{
    static UCHAR big[RDCUHID_RP_MAX_DESC + 1];
    RDCUHID_RP *rp;

    memset(big, 0, sizeof(big));
    memcpy(big, DescKbd0, sizeof(DescKbd0));
    rp = Open(big, RDCUHID_RP_MAX_DESC + 1, RDCUHID_K_ALL);
    CHECK(rp == NULL, "a descriptor of the limit and one byte: refused");
    rp = Open(big, RDCUHID_RP_MAX_DESC, RDCUHID_K_ALL);
    CHECK(rp != NULL && NTook == 1 && Took[0].Kind == RDCUHID_KEYBOARD, "a descriptor at the limit: read");
    if (rp != NULL) {
        RdcuHidRpClose(rp);
    }
    rp = Open(DescKbd0, 0, RDCUHID_K_ALL);
    CHECK(rp == NULL, "an empty descriptor: refused");

    /* the touchpad's descriptor with an output report of 8,192 bytes after it: the touchpad's
       parser reads no output item and takes it, the walk of every report refuses a report
       past 65,535 bits; so its input reports, by which its transfers are split, are not
       known, and it is not opened */
    memset(big, 0, sizeof(big));
    memcpy(big, DescPtp, sizeof(DescPtp));
    {
        static const UCHAR out8k[] = { 0x85, 0x09, 0x75, 0x08, 0x96, 0x00, 0x20, 0x91, 0x02 };
        memcpy(big + sizeof(DescPtp), out8k, sizeof(out8k));
        rp = Open(big, sizeof(DescPtp) + sizeof(out8k), RDCUHID_K_ALL);
    }
    CHECK(rp == NULL, "a descriptor its kind's parser takes and the walk refuses: refused");
    if (rp != NULL) {
        RdcuHidRpClose(rp);
    }
    EQ(Allocs, Frees, "the limit: every allocation given back");
}

static void TestResetRepeatClose(void)
{
    UCHAR r[16];
    RDCUHID_RP *rp;

    rp = Open(DescKbdMouse0, sizeof(DescKbdMouse0), RDCUHID_K_ALL);
    if (rp == NULL) {
        CHECK(0, "reset: opened");
        return;
    }
    RdcuHidSetTypematic(rp, 300, 20);
    memset(r, 0, sizeof(r));
    r[2] = 0x04;
    r[8] = 0x01;
    RdcuHidRpInput(rp, r, 11);
    CHECK(HasKey(0x04, UKEY_MAKE) && TimerAsked && TimerDue == Now + 300, "a key down: the repeat asked at its delay");
    Clear();
    Now += 300;
    RdcuHidRpTimer(rp);
    CHECK(NKey == 1 && HasKey(0x04, UKEY_MAKE) && TimerAsked && TimerDue == Now + 50, "the repeat at its time, the next at the rate");
    Clear();
    RdcuHidRpReset(rp);
    CHECK(HasKey(0x04, UKEY_BREAK), "a reset: the key let go");
    CHECK(NMou == 1 && (Mou[0].ButtonFlags & UMOU_LEFT_UP), "a reset: the button let go");
    Clear();
    Now += 50;
    RdcuHidRpTimer(rp);
    EQ(NKey, 0, "after the reset: no repeat");
    r[2] = 0x05;
    RdcuHidRpInput(rp, r, 11);
    Clear();
    RdcuHidRpClose(rp);
    CHECK(HasKey(0x05, UKEY_BREAK) && NMou == 1 && (Mou[0].ButtonFlags & UMOU_LEFT_UP), "the close: key and button let go");
    EQ(Allocs, Frees, "the close: every allocation given back");
}

static void TestNoMemory(void)
{
    RDCUHID_RP *rp = NULL;
    RDCUCL_STATUS r = RDCUCL_E_NOMEM;
    int n, nomem = 0;
    const UCHAR *descs[3];
    ULONG lens[3];
    int d;

    descs[0] = DescKbdMouse0;
    lens[0] = sizeof(DescKbdMouse0);
    descs[1] = DescMt;
    lens[1] = sizeof(DescMt);
    descs[2] = DescPtp;
    lens[2] = sizeof(DescPtp);
    for (d = 0; d < 3; d++) {
        for (n = 1; n < 20; n++) {
            Allocs = Frees = 0;
            FailAt = n;
            r = RdcuHidRpOpen(&Host, descs[d], lens[d], 1, 2, RDCUHID_K_ALL, &Dn, &DownCtx, Took, &NTook, &rp);
            FailAt = 0;
            if (r == RDCUCL_OK) {
                RdcuHidRpClose(rp);
                break;
            }
            if (r == RDCUCL_E_NOMEM && rp == NULL && Allocs == Frees) {
                nomem++;
            } else {
                CHECK(0, "no memory: answered RDCUCL_E_NOMEM, nothing kept");
            }
        }
        CHECK(r == RDCUCL_OK && n > 1, "no memory: opened once every allocation was given");
        EQ(Allocs, Frees, "no memory: every allocation given back");
    }
    CHECK(nomem >= 3, "no memory: each allocation's failure answered");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuhdthBody)
{
    RdcuClUtLevel = 0;
    TestKinds();
    TestShared();
    TestNotTaken();
    TestTransfers();
    TestAbsRange();
    TestScreen();
    TestLeds();
    TestDevMode();
    TestPtpModes();
    TestLimit();
    TestResetRepeatClose();
    TestNoMemory();
    EQ(HeldCalls, 0, "no host call and no way down taken with the lock held");
    EQ(Held, 0, "the lock let go");
    EQ(LowerCalls, 0, "nothing of the lower edge, no wait and no wake called");
    printf("rdcuhdth: %d checks, %d failures\n", Checks, Fails);
    return Fails ? 1 : 0;
}
