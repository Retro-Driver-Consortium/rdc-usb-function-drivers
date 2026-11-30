/*
 * rdcuhdtm.c - host test of the HID core's USB half for a minidriver
 * (design record 0036, sections 2.1 to 2.3): RdcuHidPassClass and its calls
 * RdcuHidPassDescs, RdcuHidPassRead and RdcuHidPassRequest, on a fake lower
 * edge and a fake host of this file's own, one thread, the transfer
 * completed by hand. It checks, as record 0036, section 3, lists:
 *
 *   - the attach: the report descriptor read whole with GET_DESCRIPTOR to
 *     the interface and kept, the HID descriptor and the device's ids and
 *     version kept, SET_PROTOCOL (report) to a boot interface alone,
 *     SET_IDLE 0, the pipe opened at the buffer's size, no transfer; the
 *     refusals (no HID descriptor, none naming a report descriptor, no
 *     descriptor of that length, one past the control limit, a short read,
 *     a failed read, no interrupt IN endpoint, a pipe not opened, no
 *     memory at each allocation), each leaving nothing;
 *   - the reads: no transfer before a read is asked, one at a time, a
 *     second read refused busy, the read ended before its report is given;
 *     a transfer of several reports given one a read, with mixed IDs, a
 *     short first report given as it is, a later one cut off dropped, an
 *     ID of no input report ending it, no transfer armed while one is left
 *     (Work run too); a read asked with a report left given inside the
 *     call, one asked from inside the report's call given after it; a
 *     descriptor with no input report, a transfer given whole; a transfer
 *     of no bytes, a failed one and a stalled one leaving the read asked,
 *     the stall's pipe reset by Work;
 *   - the requests: run by Work alone, in order, as SET_REPORT and
 *     GET_REPORT to the interface with the report's type and ID in wValue,
 *     their bytes and statuses given back; the refusals of a request with
 *     no kind, no Done, no data or a length past 65,535;
 *   - the detach: the transfer in flight ended with no report given, the
 *     requests still queued done cancelled, a request asked from inside
 *     that refused, every allocation given back;
 *   - the class table: every HID interface, no settings, no Deferred; no
 *     event given to the host, no timer asked, no setting read, no call
 *     out made with the lock held.
 *
 * A host test's code: it uses the C library. Its descriptors are written
 * here from HID 1.11 (6.2.1, 6.2.2, appendix B) and the HID Usage Tables;
 * none is a device's.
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
static int HeldCalls;           /* a call out (the lower edge, a report, a request's Done) with it held */
static ULONG Now = 1000;
static int Wakes;
static int TimerAsks;
static int ConfigReads;
static int Events;
static int Allocs, Frees, FailAt;

static void Out(void)
{
    if (Held) {
        HeldCalls++;
    }
}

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

static int UnlockAt;             /* counts down the unlocks; the one that reaches 0 runs UnlockHook */
static void (*UnlockHook)(void);    /* another thread's work, between two holds of the lock */

void RdcuClUnlock(RDCUCL_HOST *host, RDCUCL_TOKEN token)
{
    MUST(host == &Host && Held && token == (RDCUCL_TOKEN)&Held, "the unlock: held, its token");
    Held = 0;
    if (UnlockAt != 0 && --UnlockAt == 0 && UnlockHook != NULL) {
        void (*h)(void) = UnlockHook;
        UnlockHook = NULL;
        h();
    }
}

ULONG RdcuClClockMs(void)
{
    return Now;
}

void RdcuClStall(ULONG us)
{
    (void)us;
    Out();
}

ULONG RdcuClSleep(RDCUCL_HOST *host, ULONG ms)
{
    (void)host;
    Now += ms;
    Out();
    return RDCUCL_WAIT_ELAPSED;
}

void RdcuClWakeWork(RDCUCL_HOST *host)
{
    MUST(host == &Host, "the wake: its own host's");
    Wakes++;
}

void RdcuClTimerAt(RDCUCL_HOST *host, ULONG ms)
{
    (void)host;
    (void)ms;
    TimerAsks++;
}

RDCUCL_STATUS RdcuClConfigGet(RDCUCL_HOST *host, ULONG setting, ULONG *value)
{
    (void)host;
    (void)setting;
    (void)value;
    ConfigReads++;
    return RDCUCL_E_PARAM;
}

BOOLEAN RdcuClLogLine(const char *text)
{
    (void)text;
    return TRUE;
}

/* ---- the HID host's calls: none is a minidriver instance's ---- */

void RdcuHidKeys(RDCUCL_HOST *host, const USB_KEY_EVENT *events, ULONG count)
{
    (void)host;
    (void)events;
    (void)count;
    Events++;
}

void RdcuHidPointer(RDCUCL_HOST *host, const USB_MOUSE_EVENT *event)
{
    (void)host;
    (void)event;
    Events++;
}

BOOLEAN RdcuHidPadAllowed(RDCUCL_HOST *host)
{
    (void)host;
    Events++;
    return TRUE;
}

void RdcuHidRepeatBegins(RDCUCL_HOST *host)
{
    (void)host;
    Events++;
}

BOOLEAN RdcuHidRepeatAllowed(RDCUCL_HOST *host)
{
    (void)host;
    Events++;
    return TRUE;
}

/* ---- the fake lower edge ---- */

struct RdcuClDev {
    RDCUCL_DEV_INFO Info;
};
struct RdcuClPipe {
    int Open;
};
static RDCUCL_DEV Dev;
static RDCUCL_PIPE Pipe;
static RDCUCL_XFER *Pending;    /* the transfer the pipe holds */
static int Submits;
static int PipeOpens, PipeCloses, PipeResets;
static RDCUCL_PIPE_CAPS Caps;
static const UCHAR *OpenedEp;
static RDCUCL_STATUS PipeOpenAnswer;
static RDCUCL_STATUS CloseAnswer;
static ULONG MaxControl = 4096;
static int MaxControlRefused;

/* each control transfer: its SETUP packet and its OUT data */
static struct {
    UCHAR Setup[8];
    ULONG Len;
    UCHAR Data[16];
} Ctl[32];
static int NCtl;
static const UCHAR *RepDesc;    /* what GET_DESCRIPTOR of the report descriptor answers */
static ULONG RepAnswer;         /* its bytes, at most wLength */
static RDCUCL_STATUS RepStatus;
static UCHAR FeatData[16];      /* what GET_REPORT answers, FeatGot bytes */
static ULONG FeatGot;
static RDCUCL_STATUS ReqStatus; /* the class requests' answer (SET_REPORT, GET_REPORT) */

RDCUCL_STATUS RdcuClDevInfo(RDCUCL_DEV *dev, RDCUCL_DEV_INFO *info)
{
    MUST(dev == &Dev, "the device: the attach's");
    *info = dev->Info;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClDevQuery(RDCUCL_DEV *dev, ULONG name, ULONG *value)
{
    MUST(dev == &Dev, "the query: the attach's device");
    Out();
    if (name != RDCUCL_Q_MAX_CONTROL || MaxControlRefused) {
        return RDCUCL_E_NOT_SUPPLIED;
    }
    *value = MaxControl;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClDevControl(RDCUCL_DEV *dev, const UCHAR *setup, PVOID buffer, ULONG length, ULONG timeout_ms,
                               ULONG *bytes)
{
    ULONG w = (ULONG)setup[6] | ((ULONG)setup[7] << 8);
    ULONG n;

    MUST(dev == &Dev, "the control transfer: the attach's device");
    MUST(timeout_ms != 0 && w <= length, "the control transfer: a timeout, wLength within the buffer");
    Out();
    *bytes = 0;
    if (NCtl < 32) {
        memcpy(Ctl[NCtl].Setup, setup, 8);
        Ctl[NCtl].Len = w;
        memset(Ctl[NCtl].Data, 0, sizeof(Ctl[NCtl].Data));
        if (!(setup[0] & 0x80) && buffer != NULL) {
            memcpy(Ctl[NCtl].Data, buffer, w < 16 ? w : 16);
        }
        NCtl++;
    }
    if (setup[0] == 0x81 && setup[1] == 0x06 && setup[3] == 0x22) {
        if (RepStatus != RDCUCL_OK) {
            return RepStatus;
        }
        n = RepAnswer < w ? RepAnswer : w;
        memcpy(buffer, RepDesc, n);
        *bytes = n;
        return RDCUCL_OK;
    }
    if (setup[0] == 0xA1 && setup[1] == 0x01) {
        if (ReqStatus != RDCUCL_OK) {
            return ReqStatus;
        }
        n = FeatGot < w ? FeatGot : w;
        memcpy(buffer, FeatData, n);
        *bytes = n;
        return RDCUCL_OK;
    }
    if (setup[0] == 0x21 && setup[1] == 0x09) {
        if (ReqStatus != RDCUCL_OK) {
            return ReqStatus;
        }
        *bytes = w;
    }
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClPipeOpen(RDCUCL_DEV *dev, const UCHAR *endpoint, const RDCUCL_PIPE_CAPS *caps, RDCUCL_PIPE **pipe)
{
    MUST(dev == &Dev, "the open: the attach's device");
    Out();
    PipeOpens++;
    if (PipeOpenAnswer != RDCUCL_OK) {
        return PipeOpenAnswer;
    }
    Caps = *caps;
    OpenedEp = endpoint;
    Pipe.Open = 1;
    *pipe = &Pipe;
    return RDCUCL_OK;
}

/* A transfer the pipe holds ended by hand, its bytes copied into its buffer first */
static void Finish(RDCUCL_STATUS Status, const UCHAR *Data, ULONG Len)
{
    RDCUCL_XFER *x = Pending;

    MUST(x != NULL, "a transfer to end");
    if (x == NULL) {
        return;
    }
    Pending = NULL;
    MUST(Len <= x->Length, "the bytes within the transfer's length");
    if (Data != NULL && Len <= x->Length) {
        memcpy(x->Buffer, Data, Len);
    }
    x->Status = Status;
    x->Actual = Status == RDCUCL_OK ? Len : 0;
    x->Complete(x);
}

RDCUCL_STATUS RdcuClPipeClose(RDCUCL_PIPE *pipe)
{
    MUST(pipe == &Pipe && Pipe.Open, "the close: an open pipe");
    Out();
    PipeCloses++;
    if (Pending != NULL) {
        Finish(RDCUCL_E_CANCELLED, NULL, 0);
    }
    Pipe.Open = 0;
    return CloseAnswer;
}

RDCUCL_STATUS RdcuClPipeReset(RDCUCL_PIPE *pipe)
{
    MUST(pipe == &Pipe && Pipe.Open, "the reset: an open pipe");
    Out();
    PipeResets++;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClXferSubmit(RDCUCL_XFER *xfer)
{
    MUST(xfer->Pipe == &Pipe && Pipe.Open, "a submit: to the open pipe");
    MUST(Pending == NULL, "one transfer at a time");
    MUST(xfer->Length <= Caps.MaxLength, "a transfer within its stated length");
    Out();
    Submits++;
    Pending = xfer;
    return RDCUCL_OK;
}

/* ---- descriptors ---- */

/* A keyboard (HID 1.11, appendix B.1, in report protocol), unnumbered: 8 modifier bits, a
   reserved byte, 5 lights and 3 bits of padding out, 6 keys of 8 bits in: 8 bytes in */
static const UCHAR DescKbd[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01,
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x08, 0x81, 0x01,
    0x95, 0x05, 0x75, 0x01, 0x05, 0x08, 0x19, 0x01, 0x29, 0x05, 0x91, 0x02,
    0x95, 0x01, 0x75, 0x03, 0x91, 0x01,
    0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00,
    0xC0
};

/* A mouse of report ID 1 (3 buttons, 5 bits of padding, X and Y of 8 bits: 4 bytes with its
   ID) and a consumer control of report ID 2 (one usage of 16 bits: 3 bytes with its ID) */
static const UCHAR DescTwo[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x01,
    0x09, 0x01, 0xA1, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x05, 0x81, 0x01,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06,
    0xC0, 0xC0,
    0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x02,
    0x19, 0x00, 0x2A, 0xFF, 0x03, 0x15, 0x00, 0x26, 0xFF, 0x03, 0x75, 0x10, 0x95, 0x01, 0x81, 0x00,
    0xC0
};

/* A vendor collection with a feature report of 4 bytes and no input report */
static const UCHAR DescFeat[] = {
    0x06, 0x00, 0xFF, 0x09, 0x01, 0xA1, 0x01,
    0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x04, 0x09, 0x01, 0xB1, 0x02,
    0xC0
};

static const UCHAR DevDesc[18] = {
    18, 1, 0x00, 0x02, 0, 0, 0, 8, 0x34, 0x12, 0x78, 0x56, 0x21, 0x03, 1, 2, 0, 1
};

/* A configuration of one interface: its class, subclass and protocol; a HID descriptor (Hid
   0: none; 1: naming a report descriptor of RLen bytes; 2: naming a physical descriptor
   alone; 3: of no class descriptor); an interrupt IN endpoint of packet size Mps (In 0: an
   interrupt OUT endpoint alone) */
static UCHAR Cfg[64];
static UCHAR EpLen = 7;

static void MakeCfg(UCHAR Sub, UCHAR Proto, int Hid, ULONG RLen, int In, USHORT Mps)
{
    UCHAR *p = Cfg;

    memset(Cfg, 0, sizeof(Cfg));
    p[0] = 9; p[1] = 2; p[4] = 1; p[5] = 1; p[7] = 0x80; p[8] = 50;
    p += 9;
    p[0] = 9; p[1] = 4; p[2] = 0; p[3] = 0; p[4] = 1; p[5] = 3; p[6] = Sub; p[7] = Proto;
    p += 9;
    if (Hid != 0) {
        p[0] = 9; p[1] = 0x21; p[2] = 0x11; p[3] = 0x01; p[4] = 0;
        p[5] = (UCHAR)(Hid == 3 ? 0 : 1);
        p[6] = (UCHAR)(Hid == 2 ? 0x23 : 0x22);
        p[7] = (UCHAR)(RLen & 0xFF); p[8] = (UCHAR)(RLen >> 8);
        p += 9;
    }
    /* the endpoint of EpLen bytes, ending the configuration: what lies past them is not its */
    memset(p, 0xEE, 7);
    p[0] = EpLen; p[1] = 5;
    if (EpLen > 2) p[2] = (UCHAR)(In ? 0x81 : 0x01);
    if (EpLen > 3) p[3] = 3;
    if (EpLen > 4) p[4] = (UCHAR)(Mps & 0xFF);
    if (EpLen > 5) p[5] = (UCHAR)(Mps >> 8);
    if (EpLen > 6) p[6] = 10;
    p += EpLen;
    Cfg[2] = (UCHAR)(p - Cfg);
    memset(&Dev, 0, sizeof(Dev));
    Dev.Info.Speed = RDCUCL_SPEED_FULL;
    memcpy(Dev.Info.Device, DevDesc, 18);
    Dev.Info.Config = Cfg;
    Dev.Info.ConfigLength = (ULONG)(p - Cfg);
    Dev.Info.FirstInterface = 0;
    Dev.Info.InterfaceCount = 1;
    Dev.Info.InterfaceMask[0] = 1;
}

static void Clear(void)
{
    NCtl = 0;
    Submits = PipeOpens = PipeCloses = PipeResets = 0;
    Pending = NULL;
    Pipe.Open = 0;
    PipeOpenAnswer = RDCUCL_OK;
    CloseAnswer = RDCUCL_OK;
    RepStatus = RDCUCL_OK;
    ReqStatus = RDCUCL_OK;
    MaxControl = 4096;
    MaxControlRefused = 0;
    FailAt = 0;
}

static RDCUCL_INST *Attach(const UCHAR *Desc, ULONG Len, UCHAR Sub, UCHAR Proto, USHORT Mps)
{
    RDCUCL_INST *inst = NULL;
    RDCUCL_STATUS r;

    Clear();
    MakeCfg(Sub, Proto, 1, Len, 1, Mps);
    RepDesc = Desc;
    RepAnswer = Len;
    r = RdcuHidPassClass.Attach(&Host, &Dev, 0, &inst);
    EQ(r, RDCUCL_OK, "the attach");
    return r == RDCUCL_OK ? inst : NULL;
}

static void Detach(RDCUCL_INST *Inst)
{
    RdcuHidPassClass.Detach(Inst);
}

static ULONG Work(RDCUCL_INST *Inst)
{
    ULONG nb = 0;

    return RdcuHidPassClass.Work(Inst, &nb);
}

/* ---- the reads ---- */

static struct {
    void *Ctx;
    ULONG Len;
    UCHAR Data[16];
} Got[16];
static int NGot;
static RDCUCL_INST *Again;      /* a read asked again from inside the report's call */
static RDCUCL_STATUS AgainAnswer;

static void Done(void *Ctx, const UCHAR *Data, ULONG Len)
{
    Out();
    if (NGot < 16) {
        Got[NGot].Ctx = Ctx;
        Got[NGot].Len = Len;
        memset(Got[NGot].Data, 0, sizeof(Got[NGot].Data));
        memcpy(Got[NGot].Data, Data, Len < 16 ? Len : 16);
        NGot++;
    }
    if (Again != NULL) {
        AgainAnswer = RdcuHidPassRead(Again, Done, Ctx);
    }
}

static int Ctx1;

/* ---- the requests ---- */

static RDCUHID_PASS_REQ *DoneOrder[8];
static int NDone;
static RDCUCL_INST *ReqAgain;   /* a request asked from inside a Done */
static RDCUCL_STATUS ReqAgainAnswer;

static void ReqDone(RDCUHID_PASS_REQ *Req)
{
    static RDCUHID_PASS_REQ later;

    Out();
    if (NDone < 8) {
        DoneOrder[NDone++] = Req;
    }
    if (ReqAgain != NULL) {
        memset(&later, 0, sizeof(later));
        later.Kind = RDCUHID_PR_OUTPUT;
        later.Done = ReqDone;
        ReqAgainAnswer = RdcuHidPassRequest(ReqAgain, &later);
        ReqAgain = NULL;
    }
}

/* ---- the tests ---- */

static void TestTable(void)
{
    EQ(RdcuHidPassClass.Version, RDCUCL_CONTRACT_VERSION, "the table: the contract's version");
    EQ(RdcuHidPassClass.MatchCount, 1, "the table: one row");
    EQ(RdcuHidPassClass.Match[0].Fields, RDCUCL_MATCH_CLASS, "the table: by class");
    EQ(RdcuHidPassClass.Match[0].Class, 3, "the table: HID");
    EQ(RdcuHidPassClass.SettingCount, 0, "the table: no settings");
    CHECK(RdcuHidPassClass.Deferred == NULL, "the table: no Deferred");
    CHECK(RdcuHidPassClass.ResetRestore != NULL && RdcuHidPassClass.ResetEnd != NULL, "the table: the reset entries");
}

static void TestAttach(void)
{
    RDCUCL_INST *inst;
    RDCUHID_PASS_DESCS d;
    int a0 = Allocs, f0 = Frees;

    /* a boot keyboard: SET_PROTOCOL (report) first, then SET_IDLE, the descriptor before both */
    inst = Attach(DescKbd, sizeof(DescKbd), 1, 1, 8);
    if (inst == NULL) {
        return;
    }
    EQ(NCtl, 3, "a boot keyboard: three control transfers");
    EQ(Ctl[0].Setup[0], 0x81, "the descriptor: standard, to the interface, in");
    EQ(Ctl[0].Setup[1], 0x06, "the descriptor: GET_DESCRIPTOR");
    EQ(Ctl[0].Setup[3], 0x22, "the descriptor: the report descriptor");
    EQ(Ctl[0].Setup[2], 0, "the descriptor: index 0");
    EQ(Ctl[0].Setup[4], 0, "the descriptor: the interface");
    EQ(Ctl[0].Len, sizeof(DescKbd), "the descriptor: its length from the HID descriptor");
    EQ(Ctl[1].Setup[0], 0x21, "SET_PROTOCOL: class, to the interface");
    EQ(Ctl[1].Setup[1], 0x0B, "SET_PROTOCOL");
    EQ(Ctl[1].Setup[2], 1, "SET_PROTOCOL: report");
    EQ(Ctl[2].Setup[1], 0x0A, "SET_IDLE");
    EQ(Ctl[2].Setup[2] | Ctl[2].Setup[3], 0, "SET_IDLE: 0, every report");
    EQ(PipeOpens, 1, "the pipe opened");
    CHECK(OpenedEp == Cfg + 27, "the pipe: the interrupt IN endpoint in the configuration");
    EQ(Caps.Transfers, 1, "the pipe: one transfer");
    EQ(Caps.MaxLength, 8, "the pipe: the packet size, the longest report fitting it");
    EQ(Caps.Interval, 0, "the pipe: the descriptor's interval");
    EQ(Submits, 0, "no transfer before a read");
    RdcuHidPassDescs(inst, &d);
    EQ(d.HidLen, 9, "the HID descriptor's length");
    CHECK(d.Hid != NULL && memcmp(d.Hid, Cfg + 18, 9) == 0, "the HID descriptor as the configuration has it");
    EQ(d.ReportLen, sizeof(DescKbd), "the report descriptor's length");
    CHECK(d.Report != NULL && memcmp(d.Report, DescKbd, sizeof(DescKbd)) == 0, "the report descriptor kept");
    EQ(d.Vendor, 0x1234, "the vendor");
    EQ(d.Product, 0x5678, "the product");
    EQ(d.Version, 0x0321, "the version, bcdDevice");
    EQ(Work(inst), RDCUCL_WORK_IDLE, "Work with nothing asked: idle");
    EQ(Submits, 0, "Work arms no transfer with no read asked");
    Detach(inst);
    EQ(PipeCloses, 1, "the detach closes the pipe");
    EQ(Allocs - a0, Frees - f0, "the detach gives every allocation back");

    /* an interface of no boot subclass: no SET_PROTOCOL */
    inst = Attach(DescTwo, sizeof(DescTwo), 0, 0, 8);
    if (inst != NULL) {
        EQ(NCtl, 2, "no boot subclass: two control transfers");
        EQ(Ctl[1].Setup[1], 0x0A, "no boot subclass: SET_IDLE alone after the descriptor");
        Detach(inst);
    }

    /* SET_PROTOCOL and SET_IDLE refused: the attach stands */
    Clear();
    MakeCfg(1, 2, 1, sizeof(DescTwo), 1, 8);
    RepDesc = DescTwo;
    RepAnswer = sizeof(DescTwo);
    inst = NULL;
    {
        RDCUCL_STATUS r;
        /* the class requests' answer is ReqStatus: refuse both */
        ReqStatus = RDCUCL_E_STALL;
        r = RdcuHidPassClass.Attach(&Host, &Dev, 0, &inst);
        EQ(r, RDCUCL_OK, "SET_PROTOCOL and SET_IDLE stalled: the attach stands");
        if (inst != NULL) {
            Detach(inst);
        }
    }

    /* a longest report past the packet: the buffer in whole packets */
    inst = Attach(DescTwo, sizeof(DescTwo), 0, 0, 3);
    if (inst != NULL) {
        EQ(RdcuHidPassRead(inst, Done, &Ctx1), RDCUCL_OK, "a read, packets of 3");
        CHECK(Pending != NULL && Pending->Length == 6, "a longest report of 4 bytes, packets of 3: two packets");
        Detach(inst);
    }
    EQ(Allocs - a0, Frees - f0, "every attach given back");
    EQ(Events, 0, "no event given to the host");
}

static void Refused(const char *What, RDCUCL_STATUS Want, int Line)
{
    RDCUCL_INST *inst = (RDCUCL_INST *)&Host;
    RDCUCL_STATUS r;
    int a0 = Allocs, f0 = Frees;

    r = RdcuHidPassClass.Attach(&Host, &Dev, 0, &inst);
    Check(r == Want, What, Line);
    Check(inst == NULL, "a refused attach: no instance", Line);
    Check(Allocs - a0 == Frees - f0, "a refused attach: every allocation given back", Line);
    Check(!Pipe.Open, "a refused attach: no pipe left open", Line);
    Check(Submits == 0, "a refused attach: no transfer", Line);
}

static void TestRefused(void)
{
    int i;

    Clear();
    RepDesc = DescKbd;
    RepAnswer = sizeof(DescKbd);
    MakeCfg(0, 0, 0, 0, 1, 8);
    Refused("no HID descriptor", RDCUCL_E_PARAM, __LINE__);
    MakeCfg(0, 0, 2, sizeof(DescKbd), 1, 8);
    Refused("a HID descriptor naming no report descriptor", RDCUCL_E_PARAM, __LINE__);
    MakeCfg(0, 0, 3, sizeof(DescKbd), 1, 8);
    Refused("a HID descriptor of no class descriptor", RDCUCL_E_PARAM, __LINE__);
    MakeCfg(0, 0, 1, 0, 1, 8);
    Refused("a report descriptor of 0 bytes", RDCUCL_E_PARAM, __LINE__);
    MakeCfg(0, 0, 1, sizeof(DescKbd), 0, 8);
    Refused("no interrupt IN endpoint", RDCUCL_E_PARAM, __LINE__);
    for (i = 2; i <= 6; i++) {
        /* an endpoint shorter than seven bytes, ending the configuration */
        EpLen = (UCHAR)i;
        MakeCfg(0, 0, 1, sizeof(DescKbd), 1, 8);
        Refused("a short endpoint descriptor", RDCUCL_E_PARAM, __LINE__);
    }
    EpLen = 7;
    MakeCfg(0, 0, 1, sizeof(DescKbd), 1, 8);
    MaxControl = sizeof(DescKbd) - 1;
    Refused("a report descriptor past the control limit", RDCUCL_E_PARAM, __LINE__);
    EQ(NCtl, 0, "past the control limit: nothing sent");
    MaxControl = sizeof(DescKbd);
    {
        RDCUCL_INST *inst = NULL;
        EQ(RdcuHidPassClass.Attach(&Host, &Dev, 0, &inst), RDCUCL_OK, "a report descriptor at the control limit");
        if (inst != NULL) {
            Detach(inst);
        }
    }
    MaxControl = 4096;
    RepAnswer = sizeof(DescKbd) - 1;
    Refused("a report descriptor read short", RDCUCL_E_SHORT, __LINE__);
    RepAnswer = sizeof(DescKbd);
    RepStatus = RDCUCL_E_STALL;
    Refused("a report descriptor read refused", RDCUCL_E_STALL, __LINE__);
    RepStatus = RDCUCL_OK;
    PipeOpenAnswer = RDCUCL_E_NOBW;
    Refused("a pipe not opened", RDCUCL_E_NOBW, __LINE__);
    PipeOpenAnswer = RDCUCL_OK;
    for (i = 1; i <= 4; i++) {
        FailAt = i;
        Refused("no memory", RDCUCL_E_NOMEM, __LINE__);
        FailAt = 0;
    }
    {
        RDCUCL_INST *inst = NULL;
        FailAt = 5;
        EQ(RdcuHidPassClass.Attach(&Host, &Dev, 0, &inst), RDCUCL_OK, "four allocations: the fifth not made");
        FailAt = 0;
        if (inst != NULL) {
            Detach(inst);
        }
    }
}

static void TestReads(void)
{
    static const UCHAR k1[8] = { 0x02, 0, 0x04, 0, 0, 0, 0, 0 };
    static const UCHAR k2[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
    RDCUCL_INST *inst;
    int a0 = Allocs, f0 = Frees;
    int w0;

    inst = Attach(DescKbd, sizeof(DescKbd), 1, 1, 8);
    if (inst == NULL) {
        return;
    }
    NGot = 0;
    w0 = Wakes;
    EQ(RdcuHidPassRead(inst, Done, &Ctx1), RDCUCL_OK, "a read asked");
    EQ(Submits, 1, "a read asked: the transfer armed");
    CHECK(Pending != NULL && Pending->Length == 8, "the transfer: the buffer's 8 bytes");
    EQ(Wakes, w0, "a read armed at once: no wake");
    EQ(RdcuHidPassRead(inst, Done, &Ctx1), RDCUCL_E_BUSY, "a second read refused busy");
    EQ(RdcuHidPassRead(inst, NULL, &Ctx1), RDCUCL_E_PARAM, "a read with no Done refused");
    EQ(Submits, 1, "still one transfer");
    Finish(RDCUCL_OK, k1, 8);
    EQ(NGot, 1, "the report given");
    CHECK(Got[0].Ctx == &Ctx1 && Got[0].Len == 8 && memcmp(Got[0].Data, k1, 8) == 0, "the report whole, with its context");
    EQ(Submits, 1, "no transfer armed after the report with no read asked");
    CHECK(Pending == NULL, "the pipe holds nothing");
    EQ(Work(inst), RDCUCL_WORK_IDLE, "Work: idle");
    EQ(Submits, 1, "Work arms nothing with no read asked");

    /* a read asked from inside the report's call */
    EQ(RdcuHidPassRead(inst, Done, &Ctx1), RDCUCL_OK, "a read asked again");
    Again = inst;
    AgainAnswer = RDCUCL_E_FAILED;
    Finish(RDCUCL_OK, k2, 8);
    Again = NULL;
    EQ(AgainAnswer, RDCUCL_OK, "a read asked from inside the report's call: accepted");
    EQ(NGot, 2, "the second report");
    EQ(Submits, 3, "the transfer armed again after the report's call");

    /* a transfer of no bytes leaves the read asked and arms again */
    Finish(RDCUCL_OK, NULL, 0);
    EQ(NGot, 2, "no bytes: no report");
    EQ(Submits, 4, "no bytes: armed again");
    /* a failed transfer leaves the read asked; Work arms it again */
    Finish(RDCUCL_E_IO, NULL, 0);
    EQ(NGot, 2, "a failed transfer: no report");
    CHECK(Pending == NULL, "a failed transfer: not armed from its completion");
    EQ(Work(inst), RDCUCL_WORK_IDLE, "Work after the failure");
    EQ(Submits, 5, "Work arms the read again");
    /* a stall: Work resets the pipe, then arms */
    Finish(RDCUCL_E_STALL, NULL, 0);
    EQ(Work(inst), RDCUCL_WORK_IDLE, "Work after the stall");
    EQ(PipeResets, 1, "the stall: the pipe reset");
    EQ(Submits, 6, "the stall: armed again");
    Finish(RDCUCL_OK, k1, 8);
    EQ(NGot, 3, "the read asked through the errors given its report");

    /* the detach with a read asked and its transfer in flight */
    EQ(RdcuHidPassRead(inst, Done, &Ctx1), RDCUCL_OK, "a read asked before the detach");
    EQ(Submits, 7, "armed");
    Detach(inst);
    EQ(NGot, 3, "the detach: the transfer ended with no report given");
    EQ(Allocs - a0, Frees - f0, "the detach gives every allocation back");
    EQ(Events, 0, "no event given to the host");
}

static void TestSplit(void)
{
    static const UCHAR two[7] = { 0x01, 0x01, 0x05, 0xFB, 0x02, 0xE9, 0x00 };
    static const UCHAR cut[6] = { 0x01, 0x00, 0x01, 0x01, 0x02, 0xEA };
    static const UCHAR unknown[8] = { 0x01, 0x04, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00 };
    static const UCHAR shortone[2] = { 0x01, 0x02 };
    static const UCHAR three[6] = { 0x02, 0xCD, 0x00, 0x02, 0xB5, 0x00 };
    static const UCHAR feat[5] = { 1, 2, 3, 4, 5 };
    RDCUCL_INST *inst;
    int a0 = Allocs, f0 = Frees;

    inst = Attach(DescTwo, sizeof(DescTwo), 0, 0, 8);
    if (inst == NULL) {
        return;
    }
    NGot = 0;
    /* two reports in one transfer, one a read */
    EQ(RdcuHidPassRead(inst, Done, &Ctx1), RDCUCL_OK, "a read");
    Finish(RDCUCL_OK, two, 7);
    EQ(NGot, 1, "two reports: the first given alone");
    CHECK(Got[0].Len == 4 && memcmp(Got[0].Data, two, 4) == 0, "the first report: ID 1, 4 bytes");
    EQ(Submits, 1, "a report left: nothing armed");
    EQ(Work(inst), RDCUCL_WORK_IDLE, "Work with a report left");
    EQ(Submits, 1, "Work arms nothing while a report is left");
    EQ(RdcuHidPassRead(inst, Done, &Ctx1), RDCUCL_OK, "a read with a report left");
    EQ(NGot, 2, "the report left given inside the call");
    CHECK(Got[1].Len == 3 && memcmp(Got[1].Data, two + 4, 3) == 0, "the second report: ID 2, 3 bytes");
    EQ(Submits, 1, "the last report given: nothing armed with no read asked");
    EQ(RdcuHidPassRead(inst, Done, &Ctx1), RDCUCL_OK, "a read with nothing left");
    EQ(Submits, 2, "nothing left: armed");

    /* a later report cut off at the end: dropped */
    Finish(RDCUCL_OK, cut, 6);
    EQ(NGot, 3, "a cut transfer: its first report");
    EQ(RdcuHidPassRead(inst, Done, &Ctx1), RDCUCL_OK, "a read after a cut report");
    EQ(NGot, 3, "the report cut off dropped");
    EQ(Submits, 3, "the cut report dropped: armed");

    /* an ID of no input report ends the walk */
    Finish(RDCUCL_OK, unknown, 8);
    EQ(NGot, 4, "an unknown ID after a report: the report given");
    EQ(RdcuHidPassRead(inst, Done, &Ctx1), RDCUCL_OK, "a read after it");
    EQ(NGot, 4, "the unknown ID ends the walk");
    EQ(Submits, 4, "the walk ended: armed");

    /* a short first report given as it is */
    Finish(RDCUCL_OK, shortone, 2);
    EQ(NGot, 5, "a short first report given");
    EQ(Got[4].Len, 2, "as it is: 2 bytes");

    /* two reports, each read asked from inside the report's call: given in order, then armed */
    EQ(RdcuHidPassRead(inst, Done, &Ctx1), RDCUCL_OK, "a read");
    EQ(Submits, 5, "armed");
    Again = inst;
    Finish(RDCUCL_OK, three, 6);
    Again = NULL;
    EQ(NGot, 7, "two reports, the next read asked from inside each: both given");
    CHECK(Got[5].Len == 3 && memcmp(Got[5].Data, three, 3) == 0, "the first in order");
    CHECK(Got[6].Len == 3 && memcmp(Got[6].Data, three + 3, 3) == 0, "the second in order");
    EQ(Submits, 6, "the read asked after the last report: armed");
    Detach(inst);

    /* a descriptor with no input report: a transfer given whole */
    inst = Attach(DescFeat, sizeof(DescFeat), 0, 0, 8);
    if (inst != NULL) {
        NGot = 0;
        EQ(RdcuHidPassRead(inst, Done, &Ctx1), RDCUCL_OK, "a read, no input report known");
        Finish(RDCUCL_OK, feat, 5);
        EQ(NGot, 1, "no input report known: one report");
        EQ(Got[0].Len, 5, "the transfer whole");
        Detach(inst);
    }
    EQ(Allocs - a0, Frees - f0, "every allocation given back");
}

static void TestRequests(void)
{
    static UCHAR led[1] = { 0x02 };
    static UCHAR fbuf[4];
    static UCHAR fset[3] = { 0x03, 0x02, 0x00 };
    RDCUHID_PASS_REQ r1, r2, r3, bad;
    RDCUCL_INST *inst;
    int a0 = Allocs, f0 = Frees;
    int w0;

    inst = Attach(DescKbd, sizeof(DescKbd), 1, 1, 8);
    if (inst == NULL) {
        return;
    }
    NCtl = 0;
    NDone = 0;
    memset(&r1, 0, sizeof(r1));
    memset(&r2, 0, sizeof(r2));
    memset(&r3, 0, sizeof(r3));
    r1.Kind = RDCUHID_PR_OUTPUT;
    r1.Id = 0;
    r1.Data = led;
    r1.Len = 1;
    r1.Done = ReqDone;
    r2.Kind = RDCUHID_PR_FEATURE_GET;
    r2.Id = 3;
    r2.Data = fbuf;
    r2.Len = 4;
    r2.Done = ReqDone;
    r3.Kind = RDCUHID_PR_FEATURE_SET;
    r3.Id = 3;
    r3.Data = fset;
    r3.Len = 3;
    r3.Done = ReqDone;
    FeatData[0] = 0x03;
    FeatData[1] = 0x00;
    FeatData[2] = 0x7F;
    FeatGot = 3;
    w0 = Wakes;
    EQ(RdcuHidPassRequest(inst, &r1), RDCUCL_OK, "an output report queued");
    EQ(RdcuHidPassRequest(inst, &r2), RDCUCL_OK, "a feature read queued");
    EQ(RdcuHidPassRequest(inst, &r3), RDCUCL_OK, "a feature write queued");
    EQ(Wakes - w0, 3, "each request wakes Work");
    EQ(NCtl, 0, "nothing sent outside Work");
    EQ(NDone, 0, "nothing done outside Work");
    EQ(Work(inst), RDCUCL_WORK_IDLE, "Work runs the requests");
    EQ(NCtl, 3, "three requests sent");
    EQ(NDone, 3, "three done");
    CHECK(DoneOrder[0] == &r1 && DoneOrder[1] == &r2 && DoneOrder[2] == &r3, "done in order");
    EQ(Ctl[0].Setup[0], 0x21, "the output report: class, to the interface, out");
    EQ(Ctl[0].Setup[1], 0x09, "the output report: SET_REPORT");
    EQ(Ctl[0].Setup[2], 0x00, "the output report: ID 0");
    EQ(Ctl[0].Setup[3], 0x02, "the output report: type output");
    EQ(Ctl[0].Setup[4], 0x00, "the output report: the interface");
    EQ(Ctl[0].Len, 1, "the output report: its byte");
    EQ(Ctl[0].Data[0], 0x02, "the output report: the lights");
    EQ(Ctl[1].Setup[0], 0xA1, "the feature read: class, to the interface, in");
    EQ(Ctl[1].Setup[1], 0x01, "the feature read: GET_REPORT");
    EQ(Ctl[1].Setup[2], 0x03, "the feature read: ID 3");
    EQ(Ctl[1].Setup[3], 0x03, "the feature read: type feature");
    EQ(Ctl[1].Len, 4, "the feature read: its room");
    EQ(r2.Got, 3, "the feature read: the bytes read");
    CHECK(fbuf[0] == 0x03 && fbuf[2] == 0x7F, "the feature read: into its buffer");
    EQ(Ctl[2].Setup[1], 0x09, "the feature write: SET_REPORT");
    EQ(Ctl[2].Setup[2], 0x03, "the feature write: ID 3");
    EQ(Ctl[2].Setup[3], 0x03, "the feature write: type feature");
    EQ(Ctl[2].Len, 3, "the feature write: its bytes");
    CHECK(Ctl[2].Data[0] == 0x03 && Ctl[2].Data[1] == 0x02, "the feature write: its data, the ID first");
    EQ(r1.Status, RDCUCL_OK, "the output report: done OK");
    EQ(r2.Status, RDCUCL_OK, "the feature read: done OK");
    EQ(r3.Status, RDCUCL_OK, "the feature write: done OK");

    /* a refused request: its status given back */
    NDone = 0;
    ReqStatus = RDCUCL_E_STALL;
    EQ(RdcuHidPassRequest(inst, &r2), RDCUCL_OK, "a feature read queued again");
    (void)Work(inst);
    ReqStatus = RDCUCL_OK;
    EQ(NDone, 1, "the stalled read done");
    EQ(r2.Status, RDCUCL_E_STALL, "the stall given back");
    EQ(r2.Got, 0, "no bytes read");

    /* the requests refused at the call */
    memset(&bad, 0, sizeof(bad));
    bad.Kind = 9;
    bad.Done = ReqDone;
    EQ(RdcuHidPassRequest(inst, &bad), RDCUCL_E_PARAM, "a request of no kind refused");
    bad.Kind = RDCUHID_PR_OUTPUT;
    bad.Done = NULL;
    EQ(RdcuHidPassRequest(inst, &bad), RDCUCL_E_PARAM, "a request with no Done refused");
    bad.Done = ReqDone;
    bad.Len = 2;
    bad.Data = NULL;
    EQ(RdcuHidPassRequest(inst, &bad), RDCUCL_E_PARAM, "a request with bytes and no data refused");
    bad.Data = fbuf;
    bad.Len = 0x10000UL;
    EQ(RdcuHidPassRequest(inst, &bad), RDCUCL_E_PARAM, "a request past 65,535 bytes refused");
    (void)Work(inst);
    EQ(NDone, 1, "nothing refused at the call is done");

    /* requests still queued at the detach: done cancelled; one asked from inside refused */
    NDone = 0;
    r1.Status = r3.Status = RDCUCL_OK;
    EQ(RdcuHidPassRequest(inst, &r1), RDCUCL_OK, "a request queued before the detach");
    EQ(RdcuHidPassRequest(inst, &r3), RDCUCL_OK, "a second");
    ReqAgain = inst;
    ReqAgainAnswer = RDCUCL_OK;
    NCtl = 0;
    Detach(inst);
    EQ(NDone, 2, "both done at the detach");
    CHECK(DoneOrder[0] == &r1 && DoneOrder[1] == &r3, "in order");
    EQ(r1.Status, RDCUCL_E_CANCELLED, "cancelled");
    EQ(r3.Status, RDCUCL_E_CANCELLED, "cancelled");
    EQ(ReqAgainAnswer, RDCUCL_E_REFUSED, "a request asked during the detach refused");
    EQ(NCtl, 0, "nothing sent at the detach");
    EQ(Allocs - a0, Frees - f0, "every allocation given back");
}

static RDCUCL_INST *ResetInst;

static void ResetNow(void)
{
    RdcuHidPassClass.ResetBegin(ResetInst);
}

/* A reset of the device begun by a peer between the completion's look and its taking of the
   transfer's reports: they are dropped, as the reset's begin drops what is left; the restore
   and the end open the pipe again and arm the read still asked */
static void TestReset(void)
{
    static const UCHAR two[7] = { 0x01, 0x01, 0x05, 0xFB, 0x02, 0xE9, 0x00 };
    RDCUCL_INST *inst;
    int a0 = Allocs, f0 = Frees;
    int n0, s0;

    inst = Attach(DescTwo, sizeof(DescTwo), 0, 0, 8);
    if (inst == NULL) {
        return;
    }
    NGot = 0;
    EQ(RdcuHidPassRead(inst, Done, &Ctx1), RDCUCL_OK, "a read");
    ResetInst = inst;
    UnlockHook = ResetNow;
    UnlockAt = 1;                   /* after the completion's first hold */
    Finish(RDCUCL_OK, two, 7);
    UnlockAt = 0;
    UnlockHook = NULL;
    EQ(NGot, 0, "a transfer completed across a reset's begin: no report given");
    EQ(PipeCloses, 1, "the reset's begin closed the pipe");
    s0 = Submits;
    EQ(RdcuHidPassClass.ResetRestore(inst), RDCUCL_OK, "the restore");
    RdcuHidPassClass.ResetEnd(inst, RDCUCL_OK);
    EQ(Submits, s0 + 1, "the read still asked armed after the end");
    n0 = NGot;
    EQ(RdcuHidPassRead(inst, Done, &Ctx1), RDCUCL_E_BUSY, "the read still asked");
    Finish(RDCUCL_OK, two, 7);
    EQ(NGot, n0 + 1, "a report after the reset");
    EQ(RdcuHidPassRead(inst, Done, &Ctx1), RDCUCL_OK, "a read for the report left");
    EQ(NGot, n0 + 2, "the transfer's second report, of after the reset");
    Detach(inst);
    EQ(Allocs - a0, Frees - f0, "every allocation given back");
}

static void TestKept(void)
{
    RDCUCL_INST *inst;
    int a0 = Allocs, f0 = Frees;

    inst = Attach(DescKbd, sizeof(DescKbd), 1, 1, 8);
    if (inst == NULL) {
        return;
    }
    EQ(RdcuHidPassRead(inst, Done, &Ctx1), RDCUCL_OK, "a read before a close that keeps");
    CloseAnswer = RDCUCL_E_KEPT;
    Detach(inst);
    CloseAnswer = RDCUCL_OK;
    /* the instance and its buffer stay the layer below's; its descriptors are given back */
    EQ((Allocs - a0) - (Frees - f0), 2, "a kept transfer: the instance and its buffer kept, the rest given back");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuhdtmBody)
{
    /* each line out at once, so that a run ended at its bound still shows its failures */
    setvbuf(stdout, NULL, _IONBF, 0);
    RdcuClUtLevel = 0;
    TestTable();
    TestAttach();
    TestRefused();
    TestReads();
    TestSplit();
    TestRequests();
    TestReset();
    TestKept();
    EQ(HeldCalls, 0, "no call out made with the lock held");
    EQ(Held, 0, "the lock let go");
    EQ(Events, 0, "no event given to the host");
    EQ(TimerAsks, 0, "no timer asked");
    EQ(ConfigReads, 0, "no setting read");
    printf("rdcuhdtm: %d checks, %d failures\n", Checks, Fails);
    return Fails ? 1 : 0;
}
