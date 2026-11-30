/*
 * rdcuvdtx.c - threads that take turns (rdcuvdtx.h), on the host's own
 * threads and semaphores: Windows' with MSVC 6.0 and Open Watcom 2, POSIX
 * threads elsewhere. One turn: whoever holds it runs, everyone else waits
 * on their own semaphore. A host test's code: it uses the C library.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <stdio.h>
#include <stdlib.h>
#include "rdcuvdtx.h"

#if defined(_WIN32)
#include <windows.h>
typedef HANDLE TX_SEM;
static void SemMake(TX_SEM *s) { *s = CreateSemaphore(NULL, 0, 1, NULL); }
static void SemPost(TX_SEM *s) { ReleaseSemaphore(*s, 1, NULL); }
static void SemWait(TX_SEM *s) { WaitForSingleObject(*s, INFINITE); }
#else
#include <pthread.h>
#include <semaphore.h>
typedef sem_t TX_SEM;
static void SemMake(TX_SEM *s) { sem_init(s, 0, 0); }
static void SemPost(TX_SEM *s) { sem_post(s); }
static void SemWait(TX_SEM *s) { while (sem_wait(s) != 0) { } }
#endif

typedef struct {
    TX_SEM Sem;
    void (*Fn)(void *);
    void *Arg;
    int Ended;
} TX_THREAD;

static TX_THREAD Tx[TX_MAX];
static int TxUsed = 1;
static int TxCur;
static int TxReady;

static void TxInit(void)
{
    if (!TxReady) {
        SemMake(&Tx[0].Sem);
        TxReady = 1;
    }
}

#if defined(_WIN32)
static DWORD WINAPI TxEntry(LPVOID p)
#else
static void *TxEntry(void *p)
#endif
{
    TX_THREAD *t = (TX_THREAD *)p;
    SemWait(&t->Sem);
    t->Fn(t->Arg);
    TxExit();
    return 0;
}

int TxStart(void (*fn)(void *), void *arg)
{
    int id;
    TxInit();
    if (TxUsed >= TX_MAX) return 0;
    id = TxUsed++;
    SemMake(&Tx[id].Sem);
    Tx[id].Fn = fn;
    Tx[id].Arg = arg;
    Tx[id].Ended = 0;
    {
#if defined(_WIN32)
        DWORD tid;
        HANDLE h = CreateThread(NULL, 0, TxEntry, &Tx[id], 0, &tid);
        if (h == NULL) {
            printf("FATAL: no host thread\n");
            exit(2);
        }
        CloseHandle(h);
#else
        pthread_t th;
        if (pthread_create(&th, NULL, TxEntry, &Tx[id]) != 0) {
            printf("FATAL: no host thread\n");
            exit(2);
        }
        pthread_detach(th);
#endif
    }
    return id;
}

void TxRun(int id)
{
    if (id <= 0 || id >= TxUsed || Tx[id].Ended || TxCur != 0) return;
    TxCur = id;
    SemPost(&Tx[id].Sem);
    SemWait(&Tx[0].Sem);
    TxCur = 0;
}

void TxYield(void)
{
    int id = TxCur;
    if (id == 0) return;
    SemPost(&Tx[0].Sem);
    SemWait(&Tx[id].Sem);
}

void TxExit(void)
{
    int id = TxCur;
    if (id == 0) return;
    Tx[id].Ended = 1;
    SemPost(&Tx[0].Sem);
#if defined(_WIN32)
    ExitThread(0);
#else
    pthread_exit(NULL);
#endif
}

int TxCurrent(void)
{
    return TxCur;
}
