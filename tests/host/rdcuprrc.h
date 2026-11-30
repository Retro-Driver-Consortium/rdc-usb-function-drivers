/*
 * rdcuprrc.h - the threads of the host test of the printer Windows 98 front
 * end (tests/host/rdcuprwt.c includes it once, before its small kernel;
 * src/class/printer/rdcuprwd.c; design record 0040, section 10.3), in the
 * manner of the video core's race test (tests/host/rdcuvdrc.h).
 *
 * While RaceOn is set, the small kernel of rdcuprwt.c runs on real threads
 * of the build host: a work item runs on a thread of its own, a canceller
 * calls the cancel routine from another, and the test's own thread is the
 * engine and the dispatcher. A spin lock is then a real lock (taken under
 * the race's mutex, waited for by the other threads), the cancel spin lock
 * too; an event wait waits; the interlocked functions and
 * IoSetCancelRoutine are atomic; and each thread has its own IRQL and its
 * own count of spin locks held, found by RaceSelf. Each race fixes its order
 * by gates (RaceGate, RaceOpen), so the interleaving is the same on every
 * run; a gate or a wait that is never opened gives up after RACE_GIVE_UP_MS
 * and is a failure, so a broken copy fails and does not hang.
 *
 * The threads and the mutex are the build host's: _beginthreadex and a
 * Win32 mutex (MSVC 6.0 with -MT, Open Watcom 2 with -bm) or POSIX threads
 * (gcc with -pthread). Test code.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUPRRC_H
#define RDCUPRRC_H

#define RACE_SLOTS      8           /* threads with an IRQL of their own, the test's at 0 */
#define RACE_GIVE_UP_MS 5000        /* a gate or a wait never opened: a failure */
#define RACE_WORKERS    16          /* work item threads of one race */

typedef struct _RACE_JOB { void (*Fn)(void *); void *Arg; } RACE_JOB;

#if defined(_WIN32)
#include <process.h>
__declspec(dllimport) void __stdcall Sleep(unsigned long Ms);
__declspec(dllimport) unsigned long __stdcall WaitForSingleObject(void *Handle, unsigned long Ms);
__declspec(dllimport) int __stdcall CloseHandle(void *Handle);
__declspec(dllimport) void * __stdcall CreateMutexA(void *Attributes, int Owner, const char *Name);
__declspec(dllimport) int __stdcall ReleaseMutex(void *Mutex);
__declspec(dllimport) unsigned long __stdcall GetCurrentThreadId(void);
typedef unsigned long RACE_THREAD;
typedef unsigned long RACE_ID;
static void *RaceMx[2];             /* 0: the kernel's state; 1: the test's counters and notes */
static RACE_ID RaceMe(void) { return GetCurrentThreadId(); }
static int RaceSame(RACE_ID a, RACE_ID b) { return a == b; }
static unsigned __stdcall RaceEntry(void *Arg);
static int RaceStart(RACE_THREAD *T, RACE_JOB *J)
{
    *T = _beginthreadex(NULL, 0, RaceEntry, J, 0, NULL);
    return *T != 0;
}
static void RaceWaitThread(RACE_THREAD T) { WaitForSingleObject((void *)T, 0xFFFFFFFFUL); CloseHandle((void *)T); }
static void RacePause(void) { Sleep(1); }
static int RaceMxOpen(void)
{
    RaceMx[0] = CreateMutexA(NULL, 0, NULL);
    RaceMx[1] = CreateMutexA(NULL, 0, NULL);
    return RaceMx[0] != NULL && RaceMx[1] != NULL;
}
static void RaceMxClose(void)
{
    if (RaceMx[0] != NULL) CloseHandle(RaceMx[0]);
    if (RaceMx[1] != NULL) CloseHandle(RaceMx[1]);
    RaceMx[0] = RaceMx[1] = NULL;
}
static void RaceLock(int M) { WaitForSingleObject(RaceMx[M], 0xFFFFFFFFUL); }
static void RaceUnlock(int M) { ReleaseMutex(RaceMx[M]); }
#else
#include <pthread.h>
#include <time.h>
typedef pthread_t RACE_THREAD;
typedef pthread_t RACE_ID;
static pthread_mutex_t RaceMx[2] = { PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER };
static RACE_ID RaceMe(void) { return pthread_self(); }
static int RaceSame(RACE_ID a, RACE_ID b) { return pthread_equal(a, b) != 0; }
static void *RaceEntry(void *Arg);
static int RaceStart(RACE_THREAD *T, RACE_JOB *J) { return pthread_create(T, NULL, RaceEntry, J) == 0; }
static void RaceWaitThread(RACE_THREAD T) { pthread_join(T, NULL); }
static void RacePause(void)
{
    struct timespec ts;
    ts.tv_sec = 0;
    ts.tv_nsec = 1000000L;
    nanosleep(&ts, NULL);
}
static int RaceMxOpen(void) { return 1; }
static void RaceMxClose(void) { }
static void RaceLock(int M) { pthread_mutex_lock(&RaceMx[M]); }
static void RaceUnlock(int M) { pthread_mutex_unlock(&RaceMx[M]); }
#endif

static int RaceOn;                  /* the small kernel runs on threads */
static RACE_ID RaceIds[RACE_SLOTS]; /* each slot's thread, under RaceMx[0] */
static int RaceUsed[RACE_SLOTS];
static int RaceGates[16];           /* opened gates, under RaceMx[0] */
static int RaceGaveUp;              /* a gate or a wait was never opened */
static RACE_JOB RaceWorkJobs[RACE_WORKERS];
static RACE_THREAD RaceWorkThreads[RACE_WORKERS];
static int RaceWorkCount;

/* The slot of the calling thread: 0 for the test's own thread, and for
   every thread while no race runs. */
static int RaceSelf(void)
{
    int i;
    int at = 0;

    if (!RaceOn) {
        return 0;
    }
    RaceLock(0);
    for (i = 1; i < RACE_SLOTS; i++) {
        if (RaceUsed[i] && RaceSame(RaceIds[i], RaceMe())) {
            at = i;
            break;
        }
    }
    RaceUnlock(0);
    return at;
}

/* A thread of the race takes a slot of its own before it runs its job. */
#if defined(_WIN32)
static unsigned __stdcall RaceEntry(void *Arg)
#else
static void *RaceEntry(void *Arg)
#endif
{
    RACE_JOB *j = (RACE_JOB *)Arg;
    int i;

    RaceLock(0);
    for (i = 1; i < RACE_SLOTS; i++) {
        if (!RaceUsed[i]) {
            RaceUsed[i] = 1;
            RaceIds[i] = RaceMe();
            break;
        }
    }
    RaceUnlock(0);
    j->Fn(j->Arg);
    RaceLock(0);
    for (i = 1; i < RACE_SLOTS; i++) {
        if (RaceUsed[i] && RaceSame(RaceIds[i], RaceMe())) {
            RaceUsed[i] = 0;
            break;
        }
    }
    RaceUnlock(0);
#if defined(_WIN32)
    return 0;
#else
    return NULL;
#endif
}

static int RaceSpawn(RACE_THREAD *T, RACE_JOB *J, void (*Fn)(void *), void *Arg)
{
    J->Fn = Fn;
    J->Arg = Arg;
    return RaceStart(T, J);
}

static void RaceOpen(int G)
{
    RaceLock(0);
    RaceGates[G] = 1;
    RaceUnlock(0);
}

static int RaceIsOpen(int G)
{
    int v;

    RaceLock(0);
    v = RaceGates[G];
    RaceUnlock(0);
    return v;
}

/* A gate, a wait or a lock never opened: the test stops at once with a
   failure, since a thread left waiting could keep it from ending. */
static void RaceAbort(const char *what)
{
    printf("FAIL: race: %s; the test stops\n", what);
    fflush(stdout);
    exit(3);
}

/* Waits until gate G is opened; the test stops when it never is. */
static int RaceGate(int G)
{
    long waited = 0;

    while (!RaceIsOpen(G)) {
        if (waited++ >= RACE_GIVE_UP_MS) {
            RaceLock(0);
            RaceGaveUp = 1;
            RaceUnlock(0);
            RaceAbort("a gate never opened");
        }
        RacePause();
    }
    return 1;
}

/* A race begins: the gates closed, the test's thread slot 0. */
static int RaceBegin(void)
{
    int i;

    if (!RaceMxOpen()) {
        return 0;
    }
    for (i = 0; i < 16; i++) {
        RaceGates[i] = 0;
    }
    for (i = 0; i < RACE_SLOTS; i++) {
        RaceUsed[i] = 0;
    }
    RaceUsed[0] = 1;
    RaceIds[0] = RaceMe();
    RaceGaveUp = 0;
    RaceWorkCount = 0;
    RaceOn = 1;
    return 1;
}

/* Every work item thread of the race joined. */
static void RaceDrainWork(void)
{
    int n;
    int i = 0;

    for (;;) {
        RaceLock(0);
        n = RaceWorkCount;
        RaceUnlock(0);
        if (i >= n) {
            break;
        }
        RaceWaitThread(RaceWorkThreads[i]);
        i++;
    }
    RaceLock(0);
    RaceWorkCount = 0;
    RaceUnlock(0);
}

static void RaceEnd(void)
{
    RaceDrainWork();
    RaceOn = 0;
    RaceMxClose();
}

#endif /* RDCUPRRC_H */
