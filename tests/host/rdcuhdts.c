/*
 * rdcuhdts.c - host test of the HID core's device reset on a host with no
 * thread (design records 0112, section 7, I1, and 0114; roadmap task
 * 1.6): the reset entries of RdcuHidClass, and of RdcuHidPassClass, run
 * beneath or beside a holder of the instance's pipe, on a fake lower edge
 * and a fake host of this file's own, one thread, each transfer completed
 * by hand. The fake's RdcuClPipeReset, RdcuClXferSubmit and
 * RdcuClDevControl can run a device reset of the instance (ResetBegin,
 * ResetRestore and ResetEnd, as the adapter does inside RdcuClDevReset)
 * before they return: the caller parked beneath the reset on the same
 * stack. Each RdcuClPipeOpen gives a new handle; a call on a closed handle
 * answers RDCUCL_E_PARAM and a submit on one is refused and never queued;
 * a close drains its transfer, completing it cancelled, or keeps it,
 * completing it RDCUCL_E_KEPT with Actual 0 and answering RDCUCL_E_KEPT;
 * RdcuClPipeReset drains, then sends its clear-halt only if its handle is
 * still open when it comes to it (the fence of record 0114, section 2.5).
 * No completion runs inside the submit that queued it (rdcuclle.h). A
 * close that finds a completion of its pipe in progress, suspended
 * beneath it on the same stack (a reset begun from inside that callback,
 * where the submit parks), does not wait for it and records that it
 * skipped it: on a host with no thread that callback's transfer is the
 * core's from the callback's entry, and the callback returns after the
 * close (rdcuclle.h, the ownership paragraph of RDCUCL_XFER; record 0114).
 * The fake host enters no Detach while a work entry of the instance runs
 * or a callback a drain passed over has not returned; a detach due
 * meanwhile is made after it (rdcuclle.h). A reset follows RdcuClDevReset's
 * steps: a transfer kept by the drains of its begin sends it to the end
 * with RDCUCL_E_KEPT, the restore not run. The fake host marks a wake
 * pending, and each Work that follows a reset runs only on one. It checks:
 *
 *   - (a) a Work entry parked in RdcuClPipeReset after a stall, between
 *     its drain and its clear-halt: the reset's wait ends at its limit,
 *     the holder left stale; nothing armed by the reset's end; the
 *     clear-halt fenced, none reaching the new pipe; the late status
 *     (RDCUCL_E_PARAM, or RDCUCL_E_KEPT that the close did not report)
 *     discarded, no LED request and no arm made from that pass; the
 *     holder's settling wakes Work, which arms the restored pipe once,
 *     with no second completion on the old pipe; and a late RDCUCL_E_KEPT
 *     that the reset's close also reports (the pipe holding a keep the
 *     parked call saw first): Kept set by the close, no restore, the end
 *     given RDCUCL_E_KEPT closing and arming nothing, and the detach
 *     leaves the instance's memory;
 *   - a genuine keep of a transfer in flight: a keep with Work parked in
 *     RdcuClPipeReset is unreachable under the contract (the pipe reset
 *     follows a stall completion, which ended the one transfer the HID
 *     core keeps in flight, RDCUCL_PIPE_CAPS.Transfers 1; a pipe already
 *     holding a keep answers RDCUCL_E_KEPT before Work could be parked,
 *     and Kept is then set), so task 1.6 (a)'s keep is run with Work
 *     parked in its LED request while a reset runs beside it, the armed
 *     transfer kept by the reset's close (its one completion
 *     RDCUCL_E_KEPT, Actual 0): no restore, the end given RDCUCL_E_KEPT
 *     closing and arming nothing, a restore asked directly answering kept,
 *     the transfer not given again, its buffer not written, and the detach
 *     leaves the instance's memory;
 *   - (b) a submit parked: the completion's resubmission refused
 *     (RDCUCL_E_PARAM, RDCUCL_E_REFUSED) on the handle the reset closed;
 *     Work's own arm parked; a minidriver's resubmission parked after its
 *     report, the next read asked from inside the report's call (in
 *     these two the reset's close skips the completion suspended beneath
 *     it, which returns after the close; a detach due during the wait, or
 *     during a second park of the re-arm after the reset returned, is made
 *     only once that completion has returned): each
 *     names the old pipe in h->Xfer, arms nothing before the holder
 *     settles, and the restored pipe is then armed exactly once (so Active
 *     was cleared). A submit accepted on the old pipe and then parked is
 *     not run: the reset's close would have to complete it inside that
 *     submit, which rdcuclle.h forbids and the adapter guarantee (record
 *     0114, section 2.5; record 0112, I1 (2)) rules out. One case is a
 *     fault injection outside the contract: a late RDCUCL_OK with nothing
 *     queued, which shows that the clear of Active does not rest on the
 *     guarantee;
 *   - (c) the wait's bound with the holder still held: 2000 turns of 1 ms
 *     asked, the sleeps answering ELAPSED, or the detach beginning during
 *     the wait and every later sleep answering CANCELLED, a stall of
 *     100 us counted for each of those turns alone; a harness limit of its
 *     own (1,000,000 sleeps) ends a wait that has none with a failure;
 *   - (d) an ordinary reset unchanged: with no holder it makes no sleep and
 *     arms the restored pipe at its end; a holder that settles beside the
 *     wait (Work parked on a second fiber, resumed by the fake's sleep at
 *     turn N) ends it at N turns, not stale, its clear-halt sent to the old
 *     pipe before the close; a second reset while the holder is stale
 *     makes no sleep;
 *   - a minidriver's requests: a reset begun beside the first (from inside
 *     its control request) leaves the second unsent while paused, and a
 *     reset begun and ended there leaves it unsent in that same pass; the
 *     Work the reset's end asks for sends it;
 *   - no call out made with the lock held, the lock let go, every
 *     allocation given back where nothing was kept.
 *
 * A host test's code: it uses the C library, and the Win32 fibers where
 * MSVC or Open Watcom builds it for Windows (the beside case of (d) is
 * not run elsewhere). Its descriptors are written here from HID 1.11
 * (6.2.1, appendix B.1); none is a device's.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define RDCUHID_CONTRACT_ONLY
#include "rdcuhdin.h"
#include "rdcuclut.h"

#if (defined(_MSC_VER) || defined(__WATCOMC__)) && (defined(_WIN32) || defined(__NT__))
/* The fibers of kernel32, declared here as rdcunopt.h declares its call: no windows.h */
#define TS_FIBERS
typedef void (__stdcall *TS_FIBER_START)(void *Param);
__declspec(dllimport) void * __stdcall ConvertThreadToFiber(void *Param);
__declspec(dllimport) void * __stdcall CreateFiber(size_t Stack, TS_FIBER_START Start, void *Param);
__declspec(dllimport) void __stdcall SwitchToFiber(void *Fiber);
__declspec(dllimport) void __stdcall DeleteFiber(void *Fiber);
#endif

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
static int HeldCalls;           /* a call out (the lower edge, a sleep, a report) with it held */
static ULONG Now = 1000;
static int Wakes;
static int WakePending;         /* a wake asked and not yet answered by a Work */
static int Allocs, Frees;

static void Out(void)
{
    if (Held) {
        HeldCalls++;
    }
}

PVOID RdcuClMemAlloc(ULONG size)
{
    void *p = calloc(1, size);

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

/* The sleeps and stalls of a reset's wait: counted. From the sleep of count CancelFrom on
   (0: never) the detach has begun and every sleep answers CANCELLED at once; before it each
   answers ELAPSED. A wait with no bound of its own ends at the harness limit with a failure,
   so that it cannot hold the suite */
#define SLEEP_LIMIT 1000000L
static long CancelFrom;
static int DetachBegun;
static int DetachDue;               /* a detach due, made by HostMaybeDetach when it may be */
static void HostMaybeDetach(void);
static long Sleeps, SleepMs, Stalls, StallUs;
static long SleepHookAt;            /* the sleep of that count runs SleepHook */
static void (*SleepHook)(void);

void RdcuClStall(ULONG us)
{
    Out();
    Stalls++;
    StallUs += (long)us;
}

ULONG RdcuClSleep(RDCUCL_HOST *host, ULONG ms)
{
    MUST(host == &Host, "the sleep: its own host's");
    Out();
    Sleeps++;
    if (CancelFrom != 0 && Sleeps >= CancelFrom) {
        if (!DetachBegun) {
            DetachDue = 1;
        }
        DetachBegun = 1;
    }
    if (Sleeps >= SLEEP_LIMIT) {
        Check(0, "the reset's wait ended within the harness limit of 1,000,000 sleeps", __LINE__);
        printf("rdcuhdts: %d checks, %d failures\n", Checks, Fails);
        exit(1);
    }
    SleepMs += (long)ms;
    if (SleepHook != NULL && Sleeps == SleepHookAt) {
        void (*f)(void) = SleepHook;
        SleepHook = NULL;
        f();
    }
    if (DetachBegun) {
        return RDCUCL_WAIT_CANCELLED;
    }
    Now += ms;
    return RDCUCL_WAIT_ELAPSED;
}

void RdcuClWakeWork(RDCUCL_HOST *host)
{
    MUST(host == &Host, "the wake: its own host's");
    Wakes++;
    WakePending = 1;
}

void RdcuClTimerAt(RDCUCL_HOST *host, ULONG ms)
{
    (void)host;
    (void)ms;
}

RDCUCL_STATUS RdcuClConfigGet(RDCUCL_HOST *host, ULONG setting, ULONG *value)
{
    (void)host;
    (void)setting;
    (void)value;
    return RDCUCL_E_PARAM;
}

BOOLEAN RdcuClLogLine(const char *text)
{
    (void)text;
    return TRUE;
}

/* ---- the HID host's calls ---- */

void RdcuHidKeys(RDCUCL_HOST *host, const USB_KEY_EVENT *events, ULONG count)
{
    (void)host;
    (void)events;
    (void)count;
    Out();
}

void RdcuHidPointer(RDCUCL_HOST *host, const USB_MOUSE_EVENT *event)
{
    (void)host;
    (void)event;
    Out();
}

BOOLEAN RdcuHidPadAllowed(RDCUCL_HOST *host)
{
    (void)host;
    return TRUE;
}

void RdcuHidRepeatBegins(RDCUCL_HOST *host)
{
    (void)host;
}

BOOLEAN RdcuHidRepeatAllowed(RDCUCL_HOST *host)
{
    (void)host;
    return TRUE;
}

/* ---- the fake lower edge ---- */

struct RdcuClDev {
    RDCUCL_DEV_INFO Info;
};
/* A pipe handle: each open a new one; a closed one is stale */
struct RdcuClPipe {
    int Open;
    RDCUCL_XFER *Pending;       /* the transfer it holds */
    int Submits;                /* transfers it accepted */
    int Resets;                 /* RdcuClPipeReset calls on it while open */
    int ClearHalts;             /* clear-halts sent to its endpoint */
    int Completions;            /* completions it ran */
    int InCallback;             /* completions of it entered and not returned */
    int Skipped;                /* a close of it skipped a callback in progress */
};
#define NPIPE 8
static RDCUCL_DEV Dev;
static RDCUCL_PIPE Pipes[NPIPE];
static int NPipes;
static RDCUCL_PIPE_CAPS Caps;
static int Accepted;            /* transfers accepted on any pipe */
static int StaleCalls;          /* calls on a closed handle */
static int Fenced;              /* pipe resets whose handle was closed before their clear-halt */
static int KeepsReported;       /* closes that answered RDCUCL_E_KEPT */
static int CloseKeeps;          /* the next close keeps its transfer and answers RDCUCL_E_KEPT;
                                   2: the pipe holds a keep already and the close reports it */
static RDCUCL_XFER *KeptXfer;   /* the transfer it kept */
static int OpenAfterKeep;       /* a pipe opened after a keep was reported */
static int Closes;              /* closes of an open pipe */
static int SkippedCallbacks;    /* callbacks in progress a close did not wait for */
static int ReturnedAfterClose;  /* of those, the callbacks that returned after their close */
static int HostDetached;        /* Detach entered by the fake host */
static int DetachedAtReturn;    /* HostDetached when the last passed-over callback returned */
static int FreesAtReturn;       /* Frees then */

/* each submit: its transfer, the pipe it named, accepted or not */
#define NSUB 64
static RDCUCL_XFER *SubXfer[NSUB];
static RDCUCL_PIPE *SubPipe[NSUB];
static int SubOk[NSUB];
static int NSub;

/* the class requests sent; the SET_REPORT of count CtlHookAt runs CtlHook before it answers */
static int NSetReport, NSetProtocol, NSetIdle;
static int CtlHookAt;
static void (*CtlHook)(void);
static const UCHAR *RepDesc;    /* what GET_DESCRIPTOR of the report descriptor answers */
static ULONG RepLen;

/* The parks: RdcuClPipeReset runs ResetHook between its drain and its clear-halt and, the
   hook run, answers ResetLate; RdcuClXferSubmit, in the mode SubmitPark, runs ParkHook */
#define PARK_NONE       0
#define PARK_REFUSE     1   /* the hook first; the handle it closed then answers SubmitLate */
#define PARK_LATE_OK    2   /* the hook first; then RDCUCL_OK with nothing queued: a fault
                               injected outside the contract, which only the core's own clear
                               of Active lets the restored pipe survive */
static void (*ResetHook)(void);
static RDCUCL_STATUS ResetLate;
static int SubmitPark;
static void (*ParkHook)(void);
static RDCUCL_STATUS SubmitLate;
static int InSubmit;            /* the depth of RdcuClXferSubmit calls */

static int IsOpen(const RDCUCL_PIPE *p)
{
    int i;

    for (i = 0; i < NPipes; i++) {
        if (p == &Pipes[i]) {
            return Pipes[i].Open;
        }
    }
    return 0;
}

static int Queued(const RDCUCL_XFER *x)
{
    int i;

    for (i = 0; i < NPipes; i++) {
        if (Pipes[i].Pending == x) {
            return 1;
        }
    }
    return 0;
}

/* A transfer's completion, never inside the submit that queued it (rdcuclle.h) */
static void Complete(RDCUCL_PIPE *p, RDCUCL_XFER *x, RDCUCL_STATUS Status)
{
    MUST(InSubmit == 0, "no completion inside a submit");
    x->Status = Status;
    p->Completions++;
    p->InCallback++;
    x->Complete(x);
    p->InCallback--;
    if (p->Skipped && p->InCallback == 0) {
        p->Skipped = 0;
        DetachedAtReturn = HostDetached;
        FreesAtReturn = Frees;
        ReturnedAfterClose++;
        HostMaybeDetach();
    }
}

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
    if (name != RDCUCL_Q_MAX_CONTROL) {
        return RDCUCL_E_NOT_SUPPLIED;
    }
    *value = 4096;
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
    if (setup[0] == 0x81 && setup[1] == 0x06 && setup[3] == 0x22) {
        n = RepLen < w ? RepLen : w;
        memcpy(buffer, RepDesc, n);
        *bytes = n;
        return RDCUCL_OK;
    }
    if (setup[0] == 0x21 && setup[1] == 0x09) {
        NSetReport++;
        if (CtlHook != NULL && NSetReport == CtlHookAt) {
            void (*f)(void) = CtlHook;
            CtlHook = NULL;
            f();
        }
        *bytes = w;
    } else if (setup[0] == 0x21 && setup[1] == 0x0B) {
        NSetProtocol++;
    } else if (setup[0] == 0x21 && setup[1] == 0x0A) {
        NSetIdle++;
    }
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClPipeOpen(RDCUCL_DEV *dev, const UCHAR *endpoint, const RDCUCL_PIPE_CAPS *caps, RDCUCL_PIPE **pipe)
{
    RDCUCL_PIPE *p;

    MUST(dev == &Dev && endpoint != NULL, "the open: the attach's device, an endpoint");
    Out();
    MUST(NPipes < NPIPE, "the open: within the fake's handles");
    if (NPipes >= NPIPE) {
        return RDCUCL_E_NOMEM;
    }
    if (KeepsReported != 0) {
        OpenAfterKeep++;
    }
    p = &Pipes[NPipes++];
    memset(p, 0, sizeof(*p));
    p->Open = 1;
    Caps = *caps;
    *pipe = p;
    return RDCUCL_OK;
}

/* The transfer a pipe holds ended by hand, its bytes copied into its buffer first */
static void Finish(RDCUCL_PIPE *p, RDCUCL_STATUS Status, const UCHAR *Data, ULONG Len)
{
    RDCUCL_XFER *x = p->Pending;

    MUST(x != NULL, "a transfer to end");
    if (x == NULL) {
        return;
    }
    p->Pending = NULL;
    MUST(Len <= x->Length, "the bytes within the transfer's length");
    if (Data != NULL && Len <= x->Length) {
        memcpy(x->Buffer, Data, Len);
    }
    x->Actual = Status == RDCUCL_OK ? Len : 0;
    Complete(p, x, Status);
}

RDCUCL_STATUS RdcuClPipeClose(RDCUCL_PIPE *p)
{
    RDCUCL_XFER *x;

    Out();
    MUST(IsOpen(p), "a close: of an open pipe");
    if (!IsOpen(p)) {
        StaleCalls++;
        return RDCUCL_E_PARAM;
    }
    Closes++;
    x = p->Pending;
    p->Pending = NULL;
    p->Open = 0;            /* a resubmission from the drain's completion is refused */
    if (p->InCallback != 0) {
        /* a callback of this pipe suspended beneath the close on its own stack: not waited
           for, its transfer the core's from the callback's entry (rdcuclle.h) */
        SkippedCallbacks++;
        p->Skipped = 1;
    }
    if (CloseKeeps == 2) {
        /* the pipe already holds a keep, which the parked call saw first: reported here too */
        CloseKeeps = 0;
        KeepsReported++;
        MUST(x == NULL, "a pipe holding a keep holds no other transfer");
        return RDCUCL_E_KEPT;
    }
    if (CloseKeeps && x != NULL) {
        /* the drain rule: its completion entered, kept, ownership not given back */
        CloseKeeps = 0;
        KeepsReported++;
        KeptXfer = x;
        x->Actual = 0;
        Complete(p, x, RDCUCL_E_KEPT);
        return RDCUCL_E_KEPT;
    }
    if (x != NULL) {
        x->Actual = 0;
        Complete(p, x, RDCUCL_E_CANCELLED);
    }
    return RDCUCL_OK;
}

/* The pipe's reset: its drain, then the clear-halt of its endpoint, fenced when the handle
   was closed while the call was parked between the two */
RDCUCL_STATUS RdcuClPipeReset(RDCUCL_PIPE *p)
{
    void (*hook)(void) = ResetHook;
    RDCUCL_XFER *x;

    Out();
    if (!IsOpen(p)) {
        StaleCalls++;
        return RDCUCL_E_PARAM;
    }
    p->Resets++;
    x = p->Pending;
    if (x != NULL) {
        p->Pending = NULL;
        x->Actual = 0;
        Complete(p, x, RDCUCL_E_CANCELLED);
    }
    if (hook != NULL) {
        ResetHook = NULL;
        hook();
    }
    if (!IsOpen(p)) {
        Fenced++;
        return hook != NULL ? ResetLate : RDCUCL_E_PARAM;
    }
    p->ClearHalts++;
    return hook != NULL ? ResetLate : RDCUCL_OK;
}

RDCUCL_STATUS RdcuClXferSubmit(RDCUCL_XFER *x)
{
    RDCUCL_PIPE *p = x->Pipe;
    int mode = SubmitPark;
    void (*hook)(void) = ParkHook;
    int ok;

    Out();
    MUST(KeptXfer == NULL || x != KeptXfer, "a kept transfer not given again");
    if (mode != PARK_NONE) {
        SubmitPark = PARK_NONE;
        ParkHook = NULL;
        hook();
    }
    ok = IsOpen(p);
    if (NSub < NSUB) {
        SubXfer[NSub] = x;
        SubPipe[NSub] = p;
        SubOk[NSub] = ok;
        NSub++;
    }
    if (!ok) {
        StaleCalls++;
        if (mode == PARK_LATE_OK) {
            return RDCUCL_OK;
        }
        return mode == PARK_REFUSE ? SubmitLate : RDCUCL_E_PARAM;
    }
    InSubmit++;
    MUST(p->Pending == NULL, "one transfer at a time on a pipe");
    MUST(!Queued(x), "a transfer on one pipe at a time");
    MUST(x->Length <= Caps.MaxLength, "a transfer within its stated length");
    p->Pending = x;
    p->Submits++;
    Accepted++;
    InSubmit--;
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

static const UCHAR DevDesc[18] = {
    18, 1, 0x00, 0x02, 0, 0, 0, 8, 0x34, 0x12, 0x78, 0x56, 0x21, 0x03, 1, 2, 0, 1
};

/* A configuration of one HID interface of the class, subclass and protocol given: a HID
   descriptor naming a report descriptor of RLen bytes, an interrupt IN endpoint of 8 bytes */
static UCHAR Cfg[64];

static void MakeCfg(UCHAR Sub, UCHAR Proto, ULONG RLen)
{
    UCHAR *p = Cfg;

    memset(Cfg, 0, sizeof(Cfg));
    p[0] = 9; p[1] = 2; p[4] = 1; p[5] = 1; p[7] = 0x80; p[8] = 50;
    p += 9;
    p[0] = 9; p[1] = 4; p[2] = 0; p[3] = 0; p[4] = 1; p[5] = 3; p[6] = Sub; p[7] = Proto;
    p += 9;
    p[0] = 9; p[1] = 0x21; p[2] = 0x11; p[3] = 0x01; p[4] = 0; p[5] = 1; p[6] = 0x22;
    p[7] = (UCHAR)(RLen & 0xFF); p[8] = (UCHAR)(RLen >> 8);
    p += 9;
    p[0] = 7; p[1] = 5; p[2] = 0x81; p[3] = 3; p[4] = 8; p[5] = 0; p[6] = 10;
    p += 7;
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

/* ---- the instance and its reset ---- */

static const RDCUCL_CLASS *Cls;
static RDCUCL_INST *Inst;
static int NResets;                 /* device resets run */
static RDCUCL_STATUS RestoreAnswer;
static int EndArms;                 /* transfers accepted inside a reset's end */
static int WakesAfterEnd;           /* the wakes counted once the last reset's end returned */

/* A device reset of the instance, as the adapter runs it inside RdcuClDevReset. The wake
   baseline is taken after its end, so a holder's own wake is told apart from the end's */
static int RestoreRan;               /* the last reset ran its restore */
static RDCUCL_STATUS EndResult;     /* the result the last reset's end was given */
static int EndCloses;               /* closes made inside a reset's end */
static int InWork;                  /* the depth of Work calls */

static void NestedReset(void)
{
    int a0, c0;
    int k0 = KeepsReported;

    NResets++;
    Cls->ResetBegin(Inst);
    if (KeepsReported != k0) {
        /* RdcuClDevReset, step 1: a transfer kept by the drains goes to step 3, the restores
           not run */
        RestoreRan = 0;
        EndResult = RDCUCL_E_KEPT;
    } else {
        RestoreRan = 1;
        RestoreAnswer = Cls->ResetRestore(Inst);
        EndResult = RestoreAnswer;
    }
    a0 = Accepted;
    c0 = Closes;
    Cls->ResetEnd(Inst, EndResult);
    EndArms += Accepted - a0;
    EndCloses += Closes - c0;
    WakesAfterEnd = Wakes;
    WakePending = 0;
    HostMaybeDetach();
}

/* The host's detach due: entered only with no work entry of the instance running and every
   callback a drain passed over returned (rdcuclle.h); the host stays valid until then */
static void HostMaybeDetach(void)
{
    if (!DetachDue || InWork != 0 || SkippedCallbacks != ReturnedAfterClose || Inst == NULL) {
        return;
    }
    DetachDue = 0;
    HostDetached++;
    Cls->Detach(Inst);
    Inst = NULL;
}

/* The completion's re-arm parked again after the nested reset returned: the detach falls
   due during that second park and must wait for the callback to unwind */
static int DetachedInSecondPark;

static void ResetThenDue(void)
{
    NestedReset();
    DetachDue = 1;
    HostMaybeDetach();
    DetachedInSecondPark = HostDetached;
}

/* The reset's close keeps the transfer it finds */
static void NestedKeep(void)
{
    CloseKeeps = 1;
    NestedReset();
}

/* The reset's close finds the pipe holding a keep already */
static void NestedKeepSeen(void)
{
    CloseKeeps = 2;
    NestedReset();
}

/* A peer's reset begun and ended beside a minidriver's request, its end's wake left pending */
static void FullReset(void)
{
    NResets++;
    Cls->ResetBegin(Inst);
    RestoreAnswer = Cls->ResetRestore(Inst);
    Cls->ResetEnd(Inst, RestoreAnswer);
}

/* A peer's reset that begins beside a minidriver's request; its restore and end come later */
static void BeginOnly(void)
{
    NResets++;
    Cls->ResetBegin(Inst);
}

/* Two resets one after the other, the holder still parked: the second's wait counted apart */
static long SecondSleeps;

static void DoubleReset(void)
{
    long s0;

    NestedReset();
    s0 = Sleeps;
    NestedReset();
    SecondSleeps = Sleeps - s0;
}

static void Fresh(void)
{
    memset(Pipes, 0, sizeof(Pipes));
    NPipes = 0;
    Accepted = StaleCalls = Fenced = KeepsReported = CloseKeeps = OpenAfterKeep = 0;
    SkippedCallbacks = ReturnedAfterClose = 0;
    Closes = EndCloses = InWork = 0;
    DetachDue = HostDetached = DetachedAtReturn = DetachedInSecondPark = 0;
    FreesAtReturn = -1;
    RestoreRan = -1;
    EndResult = RDCUCL_E_FAILED;
    KeptXfer = NULL;
    NSub = 0;
    NSetReport = NSetProtocol = NSetIdle = 0;
    CtlHook = NULL;
    CtlHookAt = 0;
    ResetHook = NULL;
    ResetLate = RDCUCL_OK;
    SubmitPark = PARK_NONE;
    ParkHook = NULL;
    SubmitLate = RDCUCL_E_PARAM;
    InSubmit = 0;
    CancelFrom = 0;
    DetachBegun = 0;
    Sleeps = SleepMs = Stalls = StallUs = 0;
    SleepHook = NULL;
    SleepHookAt = 0;
    NResets = 0;
    RestoreAnswer = RDCUCL_E_FAILED;
    EndArms = 0;
    WakesAfterEnd = -1;
    WakePending = 0;
    SecondSleeps = -1;
    Inst = NULL;
}

static ULONG Work(void)
{
    ULONG nb = 0;
    ULONG r;

    InWork++;
    r = Cls->Work(Inst, &nb);
    InWork--;
    HostMaybeDetach();
    return r;
}

/* Work run only because a wake is pending, as the host runs it */
static ULONG Woken(int Line)
{
    Check(WakePending, "a wake pending for this Work", Line);
    if (!WakePending) {
        return 0xFFFFFFFFUL;
    }
    WakePending = 0;
    return Work();
}

/* A boot keyboard of RdcuHidClass attached, its pipe armed, its first Work run (the lights
   sent once) */
static int AttachKbd(void)
{
    RDCUCL_STATUS r;

    Fresh();
    Cls = &RdcuHidClass;
    MakeCfg(1, 1, sizeof(DescKbd));
    RepDesc = DescKbd;
    RepLen = sizeof(DescKbd);
    r = Cls->Attach(&Host, &Dev, 0, &Inst);
    EQ(r, RDCUCL_OK, "the keyboard's attach");
    if (r != RDCUCL_OK) {
        return 0;
    }
    EQ(NPipes, 1, "the attach: one pipe opened");
    EQ(Pipes[0].Submits, 1, "the attach armed its pipe");
    EQ(Woken(__LINE__), RDCUCL_WORK_IDLE, "the first Work");
    EQ(NSetReport, 1, "the first Work sends the lights");
    EQ(Pipes[0].Submits, 1, "the first Work arms nothing more");
    return 1;
}

/* A minidriver's instance of RdcuHidPassClass attached: its pipe open, nothing armed */
static int AttachPass(void)
{
    RDCUCL_STATUS r;

    Fresh();
    Cls = &RdcuHidPassClass;
    MakeCfg(0, 0, sizeof(DescKbd));
    RepDesc = DescKbd;
    RepLen = sizeof(DescKbd);
    r = Cls->Attach(&Host, &Dev, 0, &Inst);
    EQ(r, RDCUCL_OK, "a minidriver's attach");
    return r == RDCUCL_OK;
}

static void Detach(void)
{
    Cls->Detach(Inst);
    Inst = NULL;
}

static const UCHAR Zero[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };

/* ---- (a) and (c): Work parked in the pipe's reset ---- */

/* Cancel: 0, every sleep ELAPSED; else the detach begins at that sleep, and the instance is
   detached once the reset has returned, as the host does with a detach due meanwhile */
static void TestWorkParked(RDCUCL_STATUS Late, long Cancel)
{
    RDCUCL_PIPE *p1 = &Pipes[0];
    RDCUCL_PIPE *p2 = &Pipes[1];
    int a0 = Allocs, f0 = Frees;
    int rep0, s0;

    if (!AttachKbd()) {
        return;
    }
    Finish(p1, RDCUCL_E_STALL, NULL, 0);
    CHECK(p1->Pending == NULL, "the stall: nothing on the pipe");
    CancelFrom = Cancel;
    ResetHook = NestedReset;
    ResetLate = Late;
    rep0 = NSetReport;
    s0 = NSub;
    EQ(Woken(__LINE__), RDCUCL_WORK_IDLE, "Work parked across a reset: idle");
    EQ(NResets, 1, "the reset ran beneath the pipe's reset");
    EQ(p1->Resets, 1, "the old pipe's reset: the one parked");
    EQ(Sleeps, 2000, "the reset's wait: 2000 turns");
    EQ(SleepMs, 2000, "the reset's wait: 2000 ms asked");
    EQ(Stalls, Cancel == 0 ? 0 : 2001 - Cancel, "a stall for each turn whose sleep was cancelled, and no other");
    EQ(StallUs, Cancel == 0 ? 0 : (2001 - Cancel) * 100L, "each stall of 100 us");
    CHECK(!p1->Open, "the old handle closed by the reset");
    EQ(NPipes, 2, "the restore opened a new pipe");
    CHECK(p2->Open || HostDetached, "the new pipe open (until a detach due)");
    EQ(RestoreAnswer, RDCUCL_OK, "the restore");
    EQ(Fenced, 1, "the parked clear-halt fenced by the close");
    EQ(p1->ClearHalts, 0, "no clear-halt sent to the old endpoint after its close");
    EQ(p2->ClearHalts, 0, "no clear-halt reaches the new pipe");
    EQ(EndArms, 0, "the reset's end arms nothing while the holder is unsettled");
    EQ(p2->Submits, 0, "nothing armed before the stale Work settled");
    EQ(NSub, s0, "the stale Work gives nothing to the layer below");
    EQ(NSetReport, rep0, "the stale Work sends no LED request");
    EQ(p2->Resets, 0, "the stale Work resets nothing on the new pipe");
    EQ(p1->Completions, 1, "the old pipe: its one completion, the stall");
    EQ(SkippedCallbacks, 0, "no callback in progress at the reset's close");
    CHECK(Wakes > WakesAfterEnd, "the stale holder's settling wakes Work for the arm owed");
    if (Cancel != 0) {
        EQ(HostDetached, 1, "the detach due made by the host once Work returned");
        EQ(p2->Submits, 0, "a detach due: the restored pipe never armed");
        EQ(p1->Completions + p2->Completions, 1, "no completion but the stall");
        EQ(Allocs - a0, Frees - f0, "every allocation given back");
        return;
    }
    EQ(Woken(__LINE__), RDCUCL_WORK_IDLE, "the woken Work");
    EQ(NSetReport, rep0 + 1, "the woken Work sends the lights the restore asks for");
    EQ(p2->Submits, 1, "the restored pipe armed once");
    CHECK(NSub == s0 + 1 && SubPipe[s0] == p2 && SubOk[s0], "the arm: on the new pipe");
    CHECK(p2->Pending != NULL && p2->Pending->Pipe == p2, "h->Xfer names the new pipe");
    EQ(Work(), RDCUCL_WORK_IDLE, "Work again");
    EQ(p2->Submits, 1, "the restored pipe armed exactly once");
    Finish(p2, RDCUCL_OK, Zero, 8);
    EQ(p2->Submits, 2, "a completion on the restored pipe gives it again");
    EQ(p2->ClearHalts + p2->Resets, 0, "no halt cleared on the new pipe");
    EQ(p1->Completions, 1, "no second completion on the old pipe");
    EQ(StaleCalls, 0, "no call on the closed handle");
    EQ(KeepsReported, 0, "no keep");
    Detach();
    EQ(p2->Completions, 2, "the detach drains the restored pipe");
    EQ(Allocs - a0, Frees - f0, "every allocation given back");
}

/* A late RDCUCL_E_KEPT of the parked pipe reset that the reset's close also reports: the
   two agree, Kept is set by the close, nothing is armed again */
static void TestWorkParkedKeptLate(void)
{
    RDCUCL_PIPE *p1 = &Pipes[0];
    int a0 = Allocs, f0 = Frees;
    int s0;

    if (!AttachKbd()) {
        return;
    }
    Finish(p1, RDCUCL_E_STALL, NULL, 0);
    ResetHook = NestedKeepSeen;
    ResetLate = RDCUCL_E_KEPT;
    s0 = NSub;
    EQ(Woken(__LINE__), RDCUCL_WORK_IDLE, "Work parked across a reset whose close reports a keep");
    EQ(Sleeps, 2000, "the reset's wait: 2000 turns");
    EQ(KeepsReported, 1, "the reset's close reported the keep too");
    EQ(Fenced, 1, "the parked clear-halt fenced");
    EQ(RestoreRan, 0, "a keep in the drains: no restore (RdcuClDevReset, step 1)");
    EQ(EndResult, RDCUCL_E_KEPT, "the end given RDCUCL_E_KEPT");
    EQ(EndCloses, 0, "the end closes nothing more");
    EQ(OpenAfterKeep, 0, "no pipe opened after the keep");
    EQ(EndArms, 0, "nothing armed by the reset's end");
    EQ(Work(), RDCUCL_WORK_IDLE, "Work after the keep");
    EQ(Work(), RDCUCL_WORK_IDLE, "Work again");
    EQ(NSub, s0, "nothing given to the layer below after the keep");
    /* a direct call, outside the reset's steps: Kept is set */
    EQ(Cls->ResetRestore(Inst), RDCUCL_E_KEPT, "a direct restore of the kept instance answers kept");
    EQ(OpenAfterKeep, 0, "the direct restore opens nothing");
    Detach();
    EQ((Allocs - a0) - (Frees - f0), 2, "a keep: the instance and its buffer kept");
}

/* A genuine keep of a transfer in flight. With Work parked in RdcuClPipeReset it is
   unreachable under the contract: the pipe reset follows a stall completion, which ended
   the one transfer the HID core keeps in flight (RDCUCL_PIPE_CAPS.Transfers 1), and a pipe
   already holding a keep answers RDCUCL_E_KEPT before Work could be parked, Kept then set.
   So task 1.6 (a)'s keep is run here instead: Work parked in its LED request while a reset
   runs beside it, whose close keeps the armed transfer. (Nor can a holder be stale with a
   transfer queued: a submit's own transfer cannot be drained inside it) */
static void TestKept(void)
{
    RDCUCL_PIPE *p1 = &Pipes[0];
    RDCUCL_XFER *x;
    UCHAR mark[8];
    int a0 = Allocs, f0 = Frees;
    int s0;

    if (!AttachKbd()) {
        return;
    }
    x = p1->Pending;
    CHECK(x != NULL && x->Length == 8, "the attach's transfer on the pipe, of 8 bytes");
    if (x == NULL || x->Length != 8) {
        Detach();
        return;
    }
    /* the buffer is the layer below's while the transfer is: marked, to see the core leave it */
    memset(mark, 0xA5, sizeof(mark));
    memcpy(x->Buffer, mark, sizeof(mark));
    RdcuHidSetLeds(Inst, ULED_CAPS);
    CtlHook = NestedKeep;
    CtlHookAt = NSetReport + 1;
    s0 = NSub;
    EQ(Woken(__LINE__), RDCUCL_WORK_IDLE, "Work, a reset begun inside its LED request: idle");
    EQ(NResets, 1, "the reset ran beside the LED request");
    EQ(Sleeps, 0, "no holder of the pipe: no wait");
    EQ(KeepsReported, 1, "the reset's close kept the transfer");
    CHECK(KeptXfer == x, "the transfer kept: h->Xfer");
    EQ(x->Status, RDCUCL_E_KEPT, "its one completion: kept");
    EQ(x->Actual, 0, "its one completion: Actual 0");
    EQ(p1->Completions, 1, "one completion for the kept transfer");
    EQ(RestoreRan, 0, "a keep in the drains: no restore (RdcuClDevReset, step 1)");
    EQ(EndResult, RDCUCL_E_KEPT, "the end given RDCUCL_E_KEPT");
    EQ(EndCloses, 0, "the end closes nothing more");
    EQ(OpenAfterKeep, 0, "no pipe opened after the keep");
    EQ(EndArms, 0, "nothing armed by the reset's end");
    EQ(Work(), RDCUCL_WORK_IDLE, "Work after the keep");
    EQ(Work(), RDCUCL_WORK_IDLE, "Work again");
    EQ(NSub, s0, "the kept transfer not given again, nor any");
    /* a direct call, outside the reset's steps: Kept is set */
    EQ(Cls->ResetRestore(Inst), RDCUCL_E_KEPT, "a direct restore of the kept instance answers kept");
    EQ(OpenAfterKeep, 0, "the direct restore opens nothing");
    CHECK(memcmp(x->Buffer, mark, sizeof(mark)) == 0, "the kept buffer not written by the core");
    Detach();
    CHECK(memcmp(x->Buffer, mark, sizeof(mark)) == 0, "the kept buffer left as it was by the detach");
    /* the instance and its buffer stay the layer below's */
    EQ((Allocs - a0) - (Frees - f0), 2, "a kept transfer: the instance and its buffer kept");
}

/* (d) a second reset while the holder is stale: no wait; the pipe of the first never armed */
static void TestTwoResets(void)
{
    RDCUCL_PIPE *p1 = &Pipes[0];
    int a0 = Allocs, f0 = Frees;

    if (!AttachKbd()) {
        return;
    }
    Finish(p1, RDCUCL_E_STALL, NULL, 0);
    ResetHook = DoubleReset;
    ResetLate = RDCUCL_E_PARAM;
    EQ(Woken(__LINE__), RDCUCL_WORK_IDLE, "Work parked across two resets");
    EQ(NResets, 2, "two resets");
    EQ(Sleeps, 2000, "the first reset's wait alone");
    EQ(SecondSleeps, 0, "a reset while the holder is stale makes no sleep");
    EQ(NPipes, 3, "each restore opened a pipe");
    CHECK(!Pipes[1].Open && Pipes[1].Submits == 0, "the first restore's pipe closed, never armed");
    EQ(EndArms, 0, "neither end arms");
    EQ(Pipes[2].Submits, 0, "nothing armed before the holder settled");
    EQ(Pipes[1].ClearHalts + Pipes[2].ClearHalts, 0, "no clear-halt reaches a restored pipe");
    CHECK(Wakes > WakesAfterEnd, "the stale holder's settling wakes Work");
    EQ(Woken(__LINE__), RDCUCL_WORK_IDLE, "the woken Work");
    EQ(Pipes[2].Submits, 1, "the last pipe armed once");
    EQ(Work(), RDCUCL_WORK_IDLE, "Work again");
    EQ(Pipes[2].Submits, 1, "armed exactly once");
    EQ(StaleCalls, 0, "no call on a closed handle");
    Detach();
    EQ(Allocs - a0, Frees - f0, "every allocation given back");
}

/* ---- (b): a submit parked ---- */

static void TestDoneParked(int Mode, RDCUCL_STATUS Late, long Cancel)
{
    RDCUCL_PIPE *p1 = &Pipes[0];
    RDCUCL_PIPE *p2 = &Pipes[1];
    RDCUCL_XFER *x;
    int a0 = Allocs, f0 = Frees;
    int s0, fb;

    if (!AttachKbd()) {
        return;
    }
    x = p1->Pending;
    CHECK(x != NULL && x->Pipe == p1, "the attach's transfer on the first pipe");
    if (x == NULL) {
        Detach();
        return;
    }
    SubmitPark = Mode;
    ParkHook = NestedReset;
    SubmitLate = Late;
    CancelFrom = Cancel;
    s0 = NSub;
    fb = Frees;
    Finish(p1, RDCUCL_OK, Zero, 8);
    EQ(NResets, 1, "the reset ran beneath the completion's resubmission");
    EQ(NSub, s0 + 1, "the completion gave its transfer again once");
    CHECK(SubXfer[s0] == x && SubPipe[s0] == p1, "the resubmission: h->Xfer, naming the old pipe");
    EQ(SubOk[s0], 0, "the resubmission not queued: its handle closed under it");
    EQ(Sleeps, 2000, "the reset's wait: 2000 turns");
    EQ(Stalls, Cancel == 0 ? 0 : 2001 - Cancel, "a stall for each turn whose sleep was cancelled, and no other");
    CHECK(!p1->Open && (p2->Open || HostDetached), "the old handle closed, the new pipe open (until a detach due)");
    EQ(p1->Completions, 1, "the old pipe: the report alone");
    EQ(SkippedCallbacks, 1, "the reset's close did not wait for the completion suspended beneath it");
    EQ(ReturnedAfterClose, 1, "that completion returned after the close");
    EQ(EndArms, 0, "the reset's end arms nothing while the holder is unsettled");
    EQ(p2->Submits, 0, "nothing armed on the restored pipe before the stale submit settled");
    CHECK(Wakes > WakesAfterEnd, "the stale submit's settling wakes Work for the arm owed");
    if (Cancel != 0) {
        /* the detach fell due during the wait, beneath the completion: the instance is gone
           now, so x is not read */
        EQ(HostDetached, 1, "the detach due made once the passed-over completion returned");
        EQ(DetachedAtReturn, 0, "Detach not entered before that completion returned");
        EQ(FreesAtReturn, fb, "the instance's memory valid until that completion returned");
        EQ(p2->Submits, 0, "a detach due: the restored pipe never armed");
        EQ(Allocs - a0, Frees - f0, "every allocation given back");
        return;
    }
    CHECK(x->Pipe == p1, "h->Xfer still names the old pipe until the arm owed");
    EQ(Woken(__LINE__), RDCUCL_WORK_IDLE, "the woken Work");
    /* Active left set would make this arm answer OK with nothing armed */
    EQ(p2->Submits, 1, "the arm owed: once, on the restored pipe (Active was cleared)");
    CHECK(p2->Pending == x && x->Pipe == p2, "h->Xfer now names the new pipe");
    EQ(Work(), RDCUCL_WORK_IDLE, "Work again");
    EQ(p2->Submits, 1, "the restored pipe armed exactly once");
    Finish(p2, RDCUCL_OK, Zero, 8);
    EQ(p2->Submits, 2, "a completion on the restored pipe gives it again");
    EQ(p1->Completions, 1, "no further completion on the old pipe");
    EQ(KeepsReported, 0, "no keep");
    Detach();
    EQ(Allocs - a0, Frees - f0, "every allocation given back");
}

/* The completion's re-arm parked beneath the reset, then parked again after the reset
   returned, the detach falling due then: Detach waits for the completion to unwind */
static void TestDetachSecondPark(void)
{
    RDCUCL_PIPE *p1 = &Pipes[0];
    int a0 = Allocs, f0 = Frees;
    int fb;

    if (!AttachKbd()) {
        return;
    }
    SubmitPark = PARK_REFUSE;
    ParkHook = ResetThenDue;
    SubmitLate = RDCUCL_E_PARAM;
    fb = Frees;
    Finish(p1, RDCUCL_OK, Zero, 8);
    EQ(NResets, 1, "the reset ran beneath the completion's resubmission");
    EQ(RestoreAnswer, RDCUCL_OK, "the restore");
    EQ(SkippedCallbacks, 1, "the reset's close passed over the completion");
    EQ(DetachedInSecondPark, 0, "no Detach while the re-arm is parked again beneath the completion");
    EQ(DetachedAtReturn, 0, "Detach not entered before the completion returned");
    EQ(FreesAtReturn, fb, "the instance's memory valid until the completion returned");
    EQ(HostDetached, 1, "the detach made once the completion unwound");
    EQ(Pipes[1].Submits, 0, "the restored pipe never armed");
    EQ(Allocs - a0, Frees - f0, "every allocation given back");
}

/* Work's own arm parked, after a failed transfer */
static void TestWorkArmParked(void)
{
    RDCUCL_PIPE *p1 = &Pipes[0];
    RDCUCL_PIPE *p2 = &Pipes[1];
    int a0 = Allocs, f0 = Frees;
    int s0;

    if (!AttachKbd()) {
        return;
    }
    Finish(p1, RDCUCL_E_IO, NULL, 0);
    CHECK(p1->Pending == NULL, "a failed transfer: not given again from its completion");
    SubmitPark = PARK_REFUSE;
    ParkHook = NestedReset;
    SubmitLate = RDCUCL_E_PARAM;
    s0 = NSub;
    EQ(Woken(__LINE__), RDCUCL_WORK_IDLE, "Work, its arm parked across a reset: idle");
    EQ(NResets, 1, "the reset ran beneath Work's arm");
    CHECK(NSub == s0 + 1 && SubPipe[s0] == p1 && !SubOk[s0], "Work's arm: the old pipe, refused");
    EQ(EndArms, 0, "the reset's end arms nothing while the holder is unsettled");
    EQ(p2->Submits, 0, "nothing armed before Work's arm settled");
    CHECK(Wakes > WakesAfterEnd, "Work's stale arm wakes Work again");
    EQ(Woken(__LINE__), RDCUCL_WORK_IDLE, "the woken Work");
    EQ(p2->Submits, 1, "the restored pipe armed once");
    EQ(Work(), RDCUCL_WORK_IDLE, "Work again");
    EQ(p2->Submits, 1, "armed exactly once");
    Detach();
    EQ(Allocs - a0, Frees - f0, "every allocation given back");
}

/* A minidriver's resubmission parked: its transfer completed by hand after the read's submit
   returned, the next read asked from inside the report's call, the pump's submit parked */
static int NGot;
static int Ctx1;
static int AskAgain;
static RDCUCL_STATUS AgainAnswer;

static void Done(void *Ctx, const UCHAR *Data, ULONG Len)
{
    (void)Data;
    (void)Len;
    Out();
    NGot++;
    if (AskAgain) {
        AskAgain = 0;
        AgainAnswer = RdcuHidPassRead(Inst, Done, Ctx);
    }
}

static void TestPassParked(void)
{
    RDCUCL_PIPE *p1 = &Pipes[0];
    RDCUCL_PIPE *p2 = &Pipes[1];
    RDCUCL_XFER *x;
    int a0 = Allocs, f0 = Frees;
    int s0;

    if (!AttachPass()) {
        return;
    }
    NGot = 0;
    EQ(RdcuHidPassRead(Inst, Done, &Ctx1), RDCUCL_OK, "a read");
    x = p1->Pending;
    CHECK(x != NULL, "the read armed the pipe");
    if (x == NULL) {
        Detach();
        return;
    }
    AskAgain = 1;
    AgainAnswer = RDCUCL_E_FAILED;
    SubmitPark = PARK_REFUSE;
    ParkHook = NestedReset;
    SubmitLate = RDCUCL_E_PARAM;
    s0 = NSub;
    Finish(p1, RDCUCL_OK, Zero, 8);
    EQ(NGot, 1, "the report given");
    EQ(AgainAnswer, RDCUCL_OK, "the next read asked from inside the report's call");
    EQ(NResets, 1, "the reset ran beneath the pump's resubmission");
    CHECK(NSub == s0 + 1 && SubXfer[s0] == x && SubPipe[s0] == p1 && !SubOk[s0],
          "the resubmission: h->Xfer, the old pipe, refused");
    EQ(Sleeps, 2000, "the reset's wait: 2000 turns");
    EQ(SkippedCallbacks, 1, "the reset's close did not wait for the completion suspended beneath it");
    EQ(ReturnedAfterClose, 1, "that completion returned after the close");
    EQ(EndArms, 0, "the reset's end arms nothing while the holder is unsettled");
    EQ(p2->Submits, 0, "nothing armed before the resubmission settled");
    CHECK(Wakes > WakesAfterEnd, "the stale resubmission wakes Work for the arm owed");
    EQ(Woken(__LINE__), RDCUCL_WORK_IDLE, "the woken Work");
    EQ(p2->Submits, 1, "the restored pipe armed once for the read asked");
    EQ(Work(), RDCUCL_WORK_IDLE, "Work again");
    EQ(p2->Submits, 1, "armed exactly once");
    Finish(p2, RDCUCL_OK, Zero, 8);
    EQ(NGot, 2, "the read given its report from the restored pipe");
    EQ(p2->Submits, 1, "no read asked: nothing armed again");
    Detach();
    EQ(Allocs - a0, Frees - f0, "every allocation given back");
}

/* A minidriver's requests with a reset begun beside the first */
static RDCUHID_PASS_REQ *DoneOrder[4];
static int NDone;

static void ReqDone(RDCUHID_PASS_REQ *Req)
{
    Out();
    if (NDone < 4) {
        DoneOrder[NDone] = Req;
    }
    NDone++;
}

/* Full: the reset begins and ends inside the first request; else it only begins there */
static void TestPassRequests(int Full)
{
    static UCHAR led1[1] = { 0x01 };
    static UCHAR led2[1] = { 0x02 };
    RDCUHID_PASS_REQ r1, r2;
    int a0 = Allocs, f0 = Frees;

    if (!AttachPass()) {
        return;
    }
    memset(&r1, 0, sizeof(r1));
    memset(&r2, 0, sizeof(r2));
    r1.Kind = r2.Kind = RDCUHID_PR_OUTPUT;
    r1.Data = led1;
    r2.Data = led2;
    r1.Len = r2.Len = 1;
    r1.Done = r2.Done = ReqDone;
    NDone = 0;
    EQ(RdcuHidPassRequest(Inst, &r1), RDCUCL_OK, "a first request queued");
    EQ(RdcuHidPassRequest(Inst, &r2), RDCUCL_OK, "a second queued");
    CtlHook = Full ? FullReset : BeginOnly;
    CtlHookAt = 1;
    EQ(Woken(__LINE__), RDCUCL_WORK_IDLE, "Work, a reset begun beside its first request");
    if (Full) {
        EQ(NResets, 1, "the reset began and ended inside the first request");
        EQ(RestoreAnswer, RDCUCL_OK, "the restore");
        EQ(NSetReport, 1, "the second request not sent in the pass the reset crossed");
        EQ(NDone, 1, "the first done");
        CHECK(WakePending, "the reset's end asks for Work");
        EQ(Woken(__LINE__), RDCUCL_WORK_IDLE, "the Work the reset's end asked for");
        EQ(NSetReport, 2, "the second request sent by the next Work");
        EQ(NDone, 2, "the second done");
        CHECK(DoneOrder[1] == &r2 && r2.Status == RDCUCL_OK, "the second: sent, done OK");
        Detach();
        EQ(Allocs - a0, Frees - f0, "every allocation given back");
        return;
    }
    EQ(NResets, 1, "the reset began inside the first request");
    EQ(NSetReport, 1, "the second request not sent while the reset runs");
    EQ(NDone, 1, "the first done");
    CHECK(DoneOrder[0] == &r1 && r1.Status == RDCUCL_OK, "the first: sent, done OK");
    RestoreAnswer = Cls->ResetRestore(Inst);
    EQ(RestoreAnswer, RDCUCL_OK, "the restore");
    EQ(NSetReport, 1, "nothing sent by the restore's requests but its own");
    Cls->ResetEnd(Inst, RestoreAnswer);
    EQ(Woken(__LINE__), RDCUCL_WORK_IDLE, "the Work after the reset's end");
    EQ(NSetReport, 2, "the second request sent after the reset");
    EQ(NDone, 2, "the second done");
    CHECK(DoneOrder[1] == &r2 && r2.Status == RDCUCL_OK, "the second: sent, done OK");
    Detach();
    EQ(NDone, 2, "nothing left at the detach");
    EQ(Allocs - a0, Frees - f0, "every allocation given back");
}

/* ---- (d): ordinary resets ---- */

static void TestNoHolder(void)
{
    RDCUCL_PIPE *p1 = &Pipes[0];
    int a0 = Allocs, f0 = Frees;

    if (!AttachKbd()) {
        return;
    }
    NestedReset();
    EQ(Sleeps, 0, "a reset with no holder makes no sleep");
    EQ(Stalls, 0, "nor any stall");
    EQ(p1->Completions, 1, "the reset's close drains the armed transfer");
    EQ(RestoreAnswer, RDCUCL_OK, "the restore");
    EQ(EndArms, 1, "the reset's end arms the restored pipe");
    EQ(Pipes[1].Submits, 1, "the restored pipe armed once");
    EQ(Work(), RDCUCL_WORK_IDLE, "Work after the reset");
    EQ(Pipes[1].Submits, 1, "armed exactly once");
    Detach();
    EQ(Allocs - a0, Frees - f0, "every allocation given back");
}

#ifdef TS_FIBERS
/* Work on a fiber of its own, parked in the pipe's reset while the reset runs beside it on
   the main fiber, resumed by the reset's sleep at turn N */
static void *MainFiber;
static void *WorkFiber;
static ULONG FiberWork;
static int FiberDone;
static int OpenAtResume;

static void __stdcall WorkFiberMain(void *Param)
{
    (void)Param;
    for (;;) {
        FiberWork = Work();
        FiberDone = 1;
        SwitchToFiber(MainFiber);
    }
}

static void ParkBeside(void)
{
    SwitchToFiber(MainFiber);
    OpenAtResume = Pipes[0].Open;
}

static void ResumeWork(void)
{
    SwitchToFiber(WorkFiber);
}

static void TestBeside(long N)
{
    RDCUCL_PIPE *p1 = &Pipes[0];
    int a0 = Allocs, f0 = Frees;

    if (!AttachKbd()) {
        return;
    }
    Finish(p1, RDCUCL_E_STALL, NULL, 0);
    ResetHook = ParkBeside;
    ResetLate = RDCUCL_OK;
    FiberDone = 0;
    OpenAtResume = -1;
    WakePending = 0;
    SwitchToFiber(WorkFiber);
    CHECK(!FiberDone && p1->Resets == 1, "Work parked in the pipe's reset");
    SleepHook = ResumeWork;
    SleepHookAt = N;
    NestedReset();
    CHECK(FiberDone, "Work settled beside the reset's wait");
    EQ(FiberWork, RDCUCL_WORK_IDLE, "Work across the reset: idle");
    EQ(OpenAtResume, 1, "the pipe's reset resumed before the close");
    EQ(p1->ClearHalts, 1, "its clear-halt sent to the old pipe before the close");
    EQ(Fenced, 0, "nothing fenced");
    EQ(Sleeps, N, "the wait ended when the holder settled");
    EQ(Stalls, 0, "no stall");
    EQ(RestoreAnswer, RDCUCL_OK, "the restore");
    EQ(EndArms, 1, "not stale: the reset's end arms the restored pipe");
    EQ(Pipes[1].Submits, 1, "the restored pipe armed once");
    EQ(Pipes[1].ClearHalts + Pipes[1].Resets, 0, "no halt cleared on the new pipe");
    EQ(Work(), RDCUCL_WORK_IDLE, "Work after the reset");
    EQ(Pipes[1].Submits, 1, "armed exactly once");
    EQ(StaleCalls, 0, "no call on the closed handle");
    Detach();
    EQ(Allocs - a0, Frees - f0, "every allocation given back");
}
#endif

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuhdtsBody)
{
    /* each line out at once, so that a run ended at its bound still shows its failures */
    setvbuf(stdout, NULL, _IONBF, 0);
    RdcuClUtLevel = 0;
    TestNoHolder();
    TestWorkParked(RDCUCL_E_PARAM, 0);
    TestWorkParked(RDCUCL_E_KEPT, 0);
    TestWorkParked(RDCUCL_E_PARAM, 700);
    TestWorkParkedKeptLate();
    TestKept();
    TestTwoResets();
    TestDoneParked(PARK_REFUSE, RDCUCL_E_PARAM, 0);
    TestDoneParked(PARK_REFUSE, RDCUCL_E_REFUSED, 0);
    TestDoneParked(PARK_REFUSE, RDCUCL_E_REFUSED, 1500);
    TestDoneParked(PARK_LATE_OK, RDCUCL_OK, 0);
    TestDetachSecondPark();
    TestWorkArmParked();
    TestPassParked();
    TestPassRequests(0);
    TestPassRequests(1);
#ifdef TS_FIBERS
    MainFiber = ConvertThreadToFiber(NULL);
    WorkFiber = MainFiber != NULL ? CreateFiber(65536, WorkFiberMain, NULL) : NULL;
    CHECK(MainFiber != NULL && WorkFiber != NULL, "the fibers of the beside case");
    if (WorkFiber != NULL) {
        TestBeside(5);
        DeleteFiber(WorkFiber);
    }
#else
    printf("rdcuhdts: the beside case not run (no fibers in this build)\n");
#endif
    EQ(HeldCalls, 0, "no call out made with the lock held");
    EQ(Held, 0, "the lock let go");
    printf("rdcuhdts: %d checks, %d failures\n", Checks, Fails);
    return Fails ? 1 : 0;
}
