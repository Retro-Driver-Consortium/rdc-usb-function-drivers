/*
 * rdcuclfw.c - the work stacks of the fake host with no thread
 * (rdcuclfw.h): Windows fibers, or the ucontext calls where a suite is
 * iterated on with gcc. DRAFT, as the contract is. A host test's code.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdlib.h>
#include "rdcuclfw.h"

#define CLFW_STACK  65536

#ifdef _WIN32

/* Only the work-stack imports; no Windows types or headers. */
__declspec(dllimport) void * __stdcall ConvertThreadToFiber(void *);
__declspec(dllimport) void * __stdcall CreateFiber(size_t,
    void (__stdcall *)(void *), void *);
__declspec(dllimport) void __stdcall SwitchToFiber(void *);
__declspec(dllimport) void __stdcall DeleteFiber(void *);

typedef struct ClFw {
    void       *Fiber;
    CLFW_BODY   Body;
    void       *Context;
} CLFW;

/* One sequence runs at a time and none inside another (rdcuclfh.c refuses
   it), so the stack entered from is always the first one. */
static void *MainFiber;

static void __stdcall ClFwStart(void *p)
{
    CLFW *w = (CLFW *)p;

    w->Body(w->Context);
}

void *ClFwCreate(CLFW_BODY body, void *context)
{
    CLFW *w;

    if (MainFiber == NULL)
        MainFiber = ConvertThreadToFiber(NULL);
    if (MainFiber == NULL)
        return NULL;
    w = (CLFW *)calloc(1, sizeof(*w));
    if (w == NULL)
        return NULL;
    w->Body = body;
    w->Context = context;
    w->Fiber = CreateFiber(CLFW_STACK, ClFwStart, w);
    if (w->Fiber == NULL) {
        free(w);
        return NULL;
    }
    return w;
}

void ClFwEnter(void *p)
{
    SwitchToFiber(((CLFW *)p)->Fiber);
}

void ClFwLeave(void *p)
{
    (void)p;
    SwitchToFiber(MainFiber);
}

void ClFwDestroy(void *p)
{
    CLFW *w = (CLFW *)p;

    if (w == NULL)
        return;
    DeleteFiber(w->Fiber);
    free(w);
}

#else

#include <ucontext.h>

typedef struct ClFw {
    ucontext_t  Own;
    ucontext_t  Back;
    void       *Stack;
    CLFW_BODY   Body;
    void       *Context;
} CLFW;

static CLFW *Starting;

static void ClFwStart(void)
{
    CLFW *w = Starting;

    w->Body(w->Context);
}

void *ClFwCreate(CLFW_BODY body, void *context)
{
    CLFW *w = (CLFW *)calloc(1, sizeof(*w));

    if (w == NULL)
        return NULL;
    w->Stack = malloc(CLFW_STACK * 4);
    if (w->Stack == NULL || getcontext(&w->Own) != 0) {
        free(w->Stack);
        free(w);
        return NULL;
    }
    w->Own.uc_stack.ss_sp = w->Stack;
    w->Own.uc_stack.ss_size = CLFW_STACK * 4;
    w->Own.uc_link = NULL;
    w->Body = body;
    w->Context = context;
    makecontext(&w->Own, ClFwStart, 0);
    return w;
}

void ClFwEnter(void *p)
{
    CLFW *w = (CLFW *)p;

    Starting = w;
    swapcontext(&w->Back, &w->Own);
}

void ClFwLeave(void *p)
{
    CLFW *w = (CLFW *)p;

    swapcontext(&w->Own, &w->Back);
}

void ClFwDestroy(void *p)
{
    CLFW *w = (CLFW *)p;

    if (w == NULL)
        return;
    free(w->Stack);
    free(w);
}

#endif
