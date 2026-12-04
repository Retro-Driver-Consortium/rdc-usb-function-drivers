/*
 * rdcuclfh.h - the fake host of the class-driver contract's beside edge
 * (src/include/rdcuclsv.h; design record 0002, sections 8 and 11; roadmap
 * task 2.1): what a test sets and reads of rdcuclfh.c, which defines
 * every RdcuCl service of rdcuclsv.h on the build host. DRAFT, as the
 * contract is. Modelled on rdc-usb-core's fake host (its
 * tests/host/fakehost.c, the fake of its rdcuhost.h).
 *
 * The context check. A test states the context it calls the core in
 * (ClFhSetContext: work, deferred, interrupt, or none, outside every
 * entry); the fake tracks the instances' locks itself, through its own
 * RdcuClLock and RdcuClUnlock, with the instance that holds each. Each
 * service is checked on entry against the fake's table of rdcuclsv.h's
 * rules: the contexts it may be called in (work and deferred at most: a
 * class core has no interrupt entry, roadmap question 136) and whether it
 * may be called with an instance's lock held (question 137). A call the
 * contract forbids is recorded as a violation, the service and the
 * reason, and then carried out as if allowed, so that the code under test
 * runs on; the test asserts that no violation was recorded, or the one it
 * expects. Beside the table, each service checks what its own comment
 * rules out: an unlock of a lock not held, held by another instance or
 * given another token, refused with the lock left held; a handle the
 * fake did not initialize; an event not initialized or of no kind; an
 * alignment that is not a power of two; a free of what was not given.
 *
 * Time is virtual: RdcuClStall and the waits advance it, RdcuClClockMs
 * reads it. A wait advances a millisecond at a time and runs the test's
 * hook at each, in deferred context, as a host with no thread runs the
 * instance's deferred entry inside a wait.
 *
 * A host with no thread: the executor below (ClFhExecCall), whose work
 * entries run on a stack of their own that a wait parks once the call's
 * budget is spent, as rdc-usb-core's record 0007 has it (roadmap question
 * 19). Off it, as in a suite that makes no executor, every wait is served
 * inline.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUCLFH_H
#define RDCUCLFH_H

#include "rdcuclen.h"

/* ---- Contexts (rdcuclle.h's words) ----------------------------------- */

#define CLFH_CTX_NONE       0   /* outside every entry: every service refused */
#define CLFH_CTX_WORK       1
#define CLFH_CTX_DEFERRED   2
#define CLFH_CTX_INTERRUPT  3   /* a class core is never here: every service refused */

void ClFhSetContext(int ctx);
int ClFhContext(void);

/* ---- The services, by number ----------------------------------------- */

#define CLFH_SVC_MEM_ALLOC      0
#define CLFH_SVC_MEM_FREE       1
#define CLFH_SVC_DMA_ALLOC      2
#define CLFH_SVC_DMA_FREE       3
#define CLFH_SVC_LOCK           4
#define CLFH_SVC_UNLOCK         5
#define CLFH_SVC_CLOCK_MS       6
#define CLFH_SVC_STALL          7
#define CLFH_SVC_SLEEP          8
#define CLFH_SVC_EVENT_INIT     9
#define CLFH_SVC_EVENT_SET      10
#define CLFH_SVC_EVENT_RESET    11
#define CLFH_SVC_EVENT_WAIT     12
#define CLFH_SVC_WAKE_WORK      13
#define CLFH_SVC_TIMER_AT       14
#define CLFH_SVC_CONFIG_GET     15
#define CLFH_SVC_LOG_LINE       16
#define CLFH_SVC_COUNT          17

/* The entries of rdcuclen.h, as the host runs them (ClFhEnter), and the
   lower edge's RdcuClDevReset as far as it runs them (ClFhDevResetBegin):
   numbered apart from the services, for the record of violations. */
#define CLFH_ENT_ATTACH         100
#define CLFH_ENT_DETACH         101
#define CLFH_ENT_WORK           102
#define CLFH_ENT_DEFERRED       103
#define CLFH_ENT_RESET_BEGIN    104
#define CLFH_ENT_RESET_RESTORE  105
#define CLFH_ENT_RESET_END      106
#define CLFH_ENT_SUSPEND        107
#define CLFH_ENT_RESUME         108
#define CLFH_ENT_DEV_RESET      109
#define CLFH_ENT_COUNT          10

const char *ClFhServiceName(int svc);           /* a service's or an entry's name */

/* ---- Violations ------------------------------------------------------ */

#define CLFH_WHY_CONTEXT    1   /* a context the service may not be called in */
#define CLFH_WHY_LOCK_HELD  2   /* an instance's lock held; the service not in the lock's list */
#define CLFH_WHY_NOT_HELD   3   /* an unlock of a lock not held, or held by another instance */
#define CLFH_WHY_TOKEN      4   /* an unlock given another token */
#define CLFH_WHY_ARG        5   /* an argument or handle the contract rules out */
#define CLFH_WHY_ENTRY      6   /* an entry entered, or left, where the executor's rules do not allow */

const char *ClFhWhyName(int why);

#define CLFH_VIOLATIONS_KEPT 64

int ClFhViolations(void);                       /* recorded since ClFhReset */
int ClFhViolationAt(int i, int *svc, int *why); /* 0 when i is past the record */

/* ---- An instance's handle -------------------------------------------- */

/* Run by RdcuClSleep and RdcuClEventWait at each virtual millisecond, in
   deferred context. */
typedef void (*CLFH_WAIT_HOOK)(RDCUCL_HOST *host, PVOID context);

#define CLFH_HOST_MAGIC     0x43484F53UL
#define CLFH_SETTINGS_MAX   16

struct RdcuClHost {
    ULONG                   Magic;          /* CLFH_HOST_MAGIC once ClFhHostInit ran */
    BOOLEAN                 Cancelled;      /* the host has begun the detach: waits answer cancelled */
    BOOLEAN                 InReset;        /* its ResetBegin entered, its ResetEnd not yet left */
    BOOLEAN                 Detached;       /* its Detach entered */
    UCHAR                   Reserved[1];
    ULONG                   CancelledAt;    /* the last reset number given when its detach began */

    /* what the core asked */
    ULONG                   Wakes;
    ULONG                   TimerAsks;
    BOOLEAN                 TimerPending;
    ULONG                   TimerDue;       /* an RdcuClClockMs value, the earliest asked */
    ULONG                   Sleeps;
    ULONG                   Waits;
    ULONG                   Locks;          /* RdcuClLock calls taken */
    ULONG                   SetsLocked;     /* RdcuClEventSet calls made with this instance's lock held */

    ULONG                   Generation;     /* this ClFhHostInit's, no other's */

    /* the entries running (ClFhEnter), of this generation */
    BOOLEAN                 Attaching;      /* Attach runs, or is parked */
    BOOLEAN                 AttachFailed;
    int                     WorkDepth;      /* work entries, more than 1 only in a reset or a fault */
    int                     DeferredDepth;

    /* the settings: the core's table and the host's store */
    const RDCUCL_SETTING   *Settings;
    ULONG                   SettingCount;
    ULONG                   Store[CLFH_SETTINGS_MAX];
    BOOLEAN                 StoreHas[CLFH_SETTINGS_MAX];

    CLFH_WAIT_HOOK          WaitHook;
    PVOID                   WaitHookContext;
};

/* Every field zeroed, then the magic, the settings table and a generation
   given. An entry counts in its host as it was made when the entry began:
   one left or dropped after its host was made again counts nothing there.
   A generation is never 0 nor one that an entry running or parked holds. */
void ClFhHostInit(RDCUCL_HOST *host, const RDCUCL_SETTING *settings,
                  ULONG count);

/* The generations go on from last, for a test of their wrap. */
void ClFhSetGeneration(ULONG last);

/* The host begins to detach the instance (rdcuclen.h): its waits answer
   cancelled, its timer is dropped, and a Deferred entered after it, or
   still running when Detach is entered, is recorded (CLFH_WHY_ENTRY).
   Entering Detach begins it too, for a test that did not. */
void ClFhDetachBegin(RDCUCL_HOST *host);

/* The instance's Attach has returned another status than RDCUCL_OK: its
   timer is dropped and a Deferred entered for it is recorded. One entered
   while Attach runs, or is parked, is recorded by itself. */
void ClFhAttachFailed(RDCUCL_HOST *host);

/* A value in the host's store for a setting (as if read from the
   registry or a configuration file). */
void ClFhConfigStore(RDCUCL_HOST *host, ULONG setting, ULONG value);

/* The fake's own state back to its start: context none, no lock held, the
   clock at 0, no violation, the counts zeroed and the memory still held
   given back. A host's own fields are ClFhHostInit's. */
void ClFhReset(void);

/* ---- A host with no thread ------------------------------------------- */

/* The executor of one controller's work sequence (record 0008, P13): the
   work entries of every instance given to it run on its one stack, one at
   a time, a parked one finished before the next begins; a reset entry runs
   nested on the stack of the entry that asked the reset. The test is the
   host: it calls and resumes from outside every entry (context none), and
   between the two advances the clock, runs deferred entries (ClFhEnter)
   and completes transfers. Several executors may be parked at once. */
#define CLFH_EXEC_IDLE      0       /* nothing on the stack */
#define CLFH_EXEC_RUNNING   1
#define CLFH_EXEC_PARKED    2

/* ClFhExecCall's and ClFhExecResume's answer beside RDCUCL_WORK_*: refused,
   nothing run, recorded. */
#define CLFH_EXEC_REFUSED   0xFFFFFFFFUL

/* An entry's body: calls one entry of a core. Its answer and *not_before
   are Work's; a body of another entry answers RDCUCL_WORK_IDLE. */
typedef ULONG (*CLFH_BODY)(PVOID context, ULONG *not_before);

#define CLFH_EXEC_NEST  8

typedef struct ClFhExec {
    void           *Stack;          /* rdcuclfw.h; NULL: not initialized */
    int             State;          /* CLFH_EXEC_* */
    ULONG           BudgetMs;       /* virtual ms a call may take before its next wait parks; 0: every wait parks */
    ULONG           ServiceWaitMs;  /* what RdcuClDmaAlloc, RdcuClDmaFree and RdcuClConfigGet wait each */
    RDCUCL_HOST    *Host;           /* of the entry on the stack */
    int             Entry;
    CLFH_BODY       Body;
    PVOID           Context;
    ULONG           Result;
    ULONG           NotBefore;

    /* the parked wait */
    ULONG           WaitStart;      /* the clock when the wait began */
    ULONG           WaitMs;         /* its length: any, since rdcuclsv.h bounds no wait */
    RDCUCL_EVENT   *Event;          /* waited for, NULL a sleep */
    RDCUCL_HOST    *WaitHost;       /* whose cancel ends it, NULL none */
    ULONG           WakesSeen;      /* Host->Wakes when the last call began */

    /* what the fake saw */
    ULONG           Parks;
    ULONG           Calls;          /* calls and resumes */
    ULONG           CallStart;      /* the clock at the call's start */
    ULONG           CallMsMax;      /* the longest call, virtual ms */
    ULONG           Stretch;        /* services and operations since the call began */
    ULONG           StretchMax;

    /* the fake's state of the entry, kept aside while parked */
    int             NestBase;
    int             NestKept;
    int             KeptCtx[CLFH_EXEC_NEST];
    int             KeptEntry[CLFH_EXEC_NEST];
    RDCUCL_HOST    *KeptHost[CLFH_EXEC_NEST];
    ULONG           KeptGen[CLFH_EXEC_NEST];
    int             Ctx;
    RDCUCL_HOST    *Reset;
    ULONG           ResetNo;
} CLFH_EXEC;

/* An executor with an empty stack; 0 when the stack cannot be made. A
   second init of it gives the stack back, the entries parked on it dropped
   and entered no more (their hosts must still be there); from inside an
   executor it is refused and recorded (CLFH_WHY_ENTRY). ClFhReset drops
   what is parked too, the hosts' fields left to ClFhHostInit. The storage
   lasts until ClFhReset. */
#define CLFH_EXECS_MAX  4
int ClFhExecInit(CLFH_EXEC *x, ULONG budget_ms);

/* Enters a work entry of host's instance on x's stack and runs body there
   until it ends (its answer) or parks (RDCUCL_WORK_PARKED, *not_before the
   time the wait ends by itself, a clock value that wraps: for a wait of
   2^31 ms or more it cannot be told from one past, and ClFhExecReady is
   what says). Refused, with a violation CLFH_WHY_ENTRY
   of that entry: x running or parked, called from inside any entry or with
   a lock held, the entry not one a host enters by itself on this stack
   (Deferred, the reset entries). A body that ends with a lock held is
   recorded (the entry, CLFH_WHY_LOCK_HELD). */
ULONG ClFhExecCall(CLFH_EXEC *x, RDCUCL_HOST *host, int entry,
                   CLFH_BODY body, PVOID context, ULONG *not_before);

/* Goes on with the parked entry: the wait looks again and ends, or parks
   again with the same *not_before. Refused when x is not parked, or from
   inside any entry or with a lock held. */
ULONG ClFhExecResume(CLFH_EXEC *x, ULONG *not_before);

/* Whether the host has a reason to resume: the parked wait's time has
   come, its event is set, its instance is being detached, or the entry's
   instance asked for its work entry since the last call began. */
int ClFhExecReady(const CLFH_EXEC *x);

/* For the binding to the fake lower edge (rdcuclfb.c): a wait of the layer
   below, on the executor running or inline with none, for the instance of
   the innermost entry (in a peer's reset entry the peer's, rdcuclen.h), in
   an entry off every executor too: its hook run, TRUE when cut short by its
   detach; outside every entry the clock alone; a call counted in the stretch. */
BOOLEAN ClFhLowerWait(ULONG ms, BOOLEAN cancellable);
void ClFhCountCall(void);

/* Virtual time. */
void ClFhAdvance(ULONG ms);                 /* the clock alone, between two calls */
void ClFhSetClock(ULONG ms);
extern ULONG ClFhNowUs;                     /* microseconds past the millisecond, below 1,000 */
extern int ClFhStepOnly;                    /* nonzero: every wait steps a millisecond at a time, as the jump of WaitAhead must land */
extern ULONG ClFhWaitJumps;                 /* the jumps of WaitAhead taken, never reset */
extern ULONG ClFhStalls;                    /* RdcuClStall calls since ClFhReset */
/* Run by RdcuClStall after its clock, when set; ClFhReset clears it. For a
   test of code that stalls for what another processor would do: the hook
   does it, so that the stall ends on a host of one thread. */
extern void (*ClFhStallHook)(void);
extern void (*ClFhBeforeLock)(void); /* observes a context switch before the lock is taken */
extern void (*ClFhAfterUnlock)(void); /* observes a context switch after the lock is released */

/* Memory. */
extern ULONG ClFhCallLimit;                 /* services called in the whole run, beyond which it exits 3; 0 none */
extern ULONG ClFhCallCount;                 /* services called in the whole run, never reset */
extern int ClFhMemLive;                     /* RdcuClMemAlloc blocks not given back */
extern int ClFhMemFailAt;                   /* the Nth allocation from now fails; 0 none */
extern int ClFhDmaLive;
extern int ClFhDmaFailAt;
extern ULONG ClFhDmaNext;                   /* where the next device address is placed from */

/* The log. */
extern int ClFhLogLines;                    /* kept */
extern int ClFhLogDropped;
extern BOOLEAN ClFhLogDrop;                 /* drop every line from now */
extern char ClFhLogLast[256];
extern void (*ClFhLogHook)(const char *text);

/* The locks, as the fake tracks them: how many are held now (more than 1
   only after a nesting the fake recorded), and the instance that took the
   innermost, NULL when none. */
int ClFhLocksHeld(void);
RDCUCL_HOST *ClFhLockOwner(void);

/* The entries (rdcuclen.h, "Contexts"). The test calls ClFhEnter before a
   class table's entry and ClFhLeave after it, as a host would; the fake
   sets the entry's context and restores the caller's at the leave, and
   records (CLFH_WHY_ENTRY, or CLFH_WHY_LOCK_HELD for an entry entered
   with a lock held): a work entry entered while another of the same
   instance runs; a Deferred inside the same instance's Deferred; a reset
   entry outside an RdcuClDevReset; a leave that is not of the innermost
   entry; and the rule of a detach beside a reset (record 0002, section
   11; roadmap question 1030): a Detach entered while a reset runs on its
   stack or while the instance is inside a reset (its ResetBegin entered,
   its ResetEnd not yet left), a ResetBegin entered once its detach has
   begun, unless that reset was under way when it began, on the running
   stack or parked on an executor (one under way enters the
   instance's entries to its end), any reset entry once its Detach was
   entered. The reset entries of any instance are allowed inside an
   RdcuClDevReset, the initiating instance's nested in its own work entry
   on the same thread, a peer's beside whatever that peer runs.
   ClFhDevResetBegin and ClFhDevResetEnd bracket the reset as a fake
   adapter's RdcuClDevReset would: begun only from a work entry of the
   instance, in work context, with no lock held and no reset running
   (nonzero: begun); a nested reset is recorded and refused, as the adapter
   answers it RDCUCL_E_BUSY. */
void ClFhEnter(RDCUCL_HOST *host, int entry);
void ClFhLeave(RDCUCL_HOST *host, int entry);
int ClFhDevResetBegin(RDCUCL_HOST *host);
void ClFhDevResetEnd(RDCUCL_HOST *host);

#endif /* RDCUCLFH_H */
