/*
 * rdcuipwd.h - WDM snapshot service, included by rdcuclwh.c.
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#define WH_PERF_STOP_FAILURE_LIMIT 3

static const WCHAR WhPerfRoot[] = L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\RdcUsb";
static IP_COUNTS WhPerf;
static IP_CADENCE WhPerfCadence;
static RDCU_IOTICK WhPerfLimits[5];
static KEVENT WhPerfIdle;
static RDCUCL_HOST *WhPerfExecutors;
static volatile BOOLEAN WhPerfActive, WhPerfCountEvents;
static BOOLEAN WhPerfWriting, WhPerfStopping;
static ULONG WhPerfSeq, WhPerfHosts, WhPerfStopFailures;
static BOOLEAN WhPerfFlushing;
static BOOLEAN WhPerfSettle;    /* a piece ended after the stop request */
static LONG WhPerfPending[RDCU_IP_EVENTS];
#ifdef RDCU_IP_STACK
static RDCU_IP_STACK_SCOPE *WhPerfStack;

/* These scopes run at DISPATCH_LEVEL on the single-processor VMM. A
   nested Inline IOS turn can share a send with its enclosing adapter run. */
void RdcuIoPerfStackBegin(RDCU_IP_STACK_SCOPE *scope, ULONG kind, ULONG top)
{
    scope->Top = 0;
    if (!WhPerfActive || top == 0) {
        return;
    }
#ifndef RDCU_IOT_PERF_TEST
    if (!RdcuPlatIsVmm()) {
        return;
    }
#endif
    scope->Outer = WhPerfStack;
    scope->Kind = kind;
    scope->Top = top;
    WhPerfStack = scope;
}

void RdcuIoPerfStackEnd(RDCU_IP_STACK_SCOPE *scope)
{
    if (scope->Top != 0) {
        WhPerfStack = scope->Outer;
    }
}

void RdcuIoPerfStackSend(ULONG esp)
{
    RDCU_IP_STACK_SCOPE *scope;
    KIRQL irql;

    if (WhPerfStack == NULL || esp == 0 || KeGetCurrentIrql() != DISPATCH_LEVEL) {
        return;
    }
    KeAcquireSpinLock(&WhIoLock, &irql);
    for (scope = WhPerfStack; scope != NULL; scope = scope->Outer) {
        if (esp <= scope->Top) {
            ULONG bytes = scope->Top - esp;
            ULONG kind = scope->Kind;

            WhPerf.StackSamples[kind]++;
            if (bytes > WhPerf.StackMax[kind]) {
                WhPerf.StackMax[kind] = bytes;
            }
            WhPerfCadence.Changed = 1;
        }
    }
    KeReleaseSpinLock(&WhIoLock, irql);
}
#endif

/* Reuse each executor's Wake so Cancel, Wake and the idle timer fit
   within THREAD_WAIT_OBJECTS. WhIoLock holds the hosts on the list.
   At or below DISPATCH_LEVEL. WhIoLock, then HostLock, never the reverse. */
static void WhPerfWakeExecutors(void)
{
    RDCUCL_HOST *host;
    KIRQL irql;

    for (host = WhPerfExecutors; host != NULL; host = host->PerfNext) {
        if (host->UseRelief) {
            KeAcquireSpinLock(&host->HostLock, &irql);
            WhWakeRelief(host);
            KeReleaseSpinLock(&host->HostLock, irql);
        }
        (void)KeSetEvent(&host->Wake, IO_NO_INCREMENT, FALSE);
    }
}

/* Context: PASSIVE_LEVEL, no lock held. */
static void WhPerfUnlink(RDCUCL_HOST *host)
{
    RDCUCL_HOST **link;
    KIRQL irql;

    KeAcquireSpinLock(&WhIoLock, &irql);
    for (link = &WhPerfExecutors; *link != NULL; link = &(*link)->PerfNext) {
        if (*link == host) {
            *link = host->PerfNext;
            break;
        }
    }
    KeReleaseSpinLock(&WhIoLock, irql);
}

/* Called with WhIoLock held. The note sends no wake. The executor's
   usual idle wait of at most 100 ms brings it here without one. */
static void WhPerfPromoteStopNote(void)
{
    if (WhIoStopNoted && !WhPerfStopping) {
        WhPerfStopping = TRUE;
        WhPerfFlushing = TRUE;
    }
}

int RdcuIoPerfActive(void)
{
    return WhPerfActive != FALSE;
}

void RdcuIoPerfEvent(ULONG event)
{
    KIRQL irql;

    if (!WhPerfCountEvents) {
        return;
    }
    /* The raw IOS publisher can reach these two with interrupts off. */
    if (!WhPerfActive || event == RDCU_IP_KICK || event == RDCU_IP_RELAY) {
        (void)InterlockedIncrement(&WhPerfPending[event]);
        return;
    }
    KeAcquireSpinLock(&WhIoLock, &irql);
    WhPerf.Event[event]++;
    WhPerfCadence.Changed = 1;
    KeReleaseSpinLock(&WhIoLock, irql);
}

void RdcuIoPerfAdapter(ULONG slots)
{
    KIRQL irql;

    if (!WhPerfActive) {
        return;
    }
    KeAcquireSpinLock(&WhIoLock, &irql);
    WhPerf.Event[RDCU_IP_ADAPTER]++;
    WhPerf.Event[RDCU_IP_SLOTS] += slots;
    if (slots > WhPerf.Event[RDCU_IP_SLOT_MAX]) {
        WhPerf.Event[RDCU_IP_SLOT_MAX] = slots;
    }
    WhPerfCadence.Changed = 1;
    KeReleaseSpinLock(&WhIoLock, irql);
}

void RdcuIoPerfPiece(int write, ULONG bytes)
{
    KIRQL irql;

    if (WhPerfActive) {
        KeAcquireSpinLock(&WhIoLock, &irql);
        IpPiece(&WhPerf.Dir[write], bytes);
        WhPerfCadence.Outstanding++;
        IpActivity(&WhPerfCadence, RdcuClClockMs());
        KeReleaseSpinLock(&WhIoLock, irql);
    }
}

void RdcuIoPerfPieceDone(int write, ULONG urbs, const RDCU_IOT_SPLIT *split)
{
    KIRQL irql;
    ULONG i;

    if (WhPerfActive) {
        KeAcquireSpinLock(&WhIoLock, &irql);
        IpUrbs(&WhPerf.Dir[write], urbs);
        if (WhPerfCadence.Outstanding != 0) {
            WhPerfCadence.Outstanding--;
        }
        WhPerfPromoteStopNote();
        if (WhPerfStopping && WhPerfStopFailures < WH_PERF_STOP_FAILURE_LIMIT) {
            WhPerfSettle = TRUE;
            WhPerfWakeExecutors();
        }
        for (i = 0; i < 4; i++) {
            if (split->Mask & (1UL << i)) {
                IoTrAdd(&WhIoPhase[RDCU_IOT_SUBMIT_SEND + i], split->Ticks[i]);
            }
        }
        IpActivity(&WhPerfCadence, RdcuClClockMs());
        KeReleaseSpinLock(&WhIoLock, irql);
    }
}

/* At or below DISPATCH_LEVEL, takes WhIoLock. */
void RdcuIoPerfUrb(ULONG kind, RDCU_IOTICK sent, RDCU_IOTICK irp,
                   RDCU_IOTICK retired, int inlineRetire)
{
#ifdef IP_UAS_STAMPS
    KIRQL irql;

    if (!WhPerfActive) {
        return;
    }
    KeAcquireSpinLock(&WhIoLock, &irql);
    IpUrb(&WhPerf.Urb[kind], sent, irp, retired, inlineRetire);
    WhPerfCadence.Changed = 1;
    KeReleaseSpinLock(&WhIoLock, irql);
#else
    (void)kind;
    (void)sent;
    (void)irp;
    (void)retired;
    (void)inlineRetire;
#endif
}

/* At or below DISPATCH_LEVEL, takes WhIoLock for a valid gap. */
void RdcuIoPerfNext(RDCU_IOTICK previous, RDCU_IOTICK sent)
{
#ifdef IP_UAS_STAMPS
    KIRQL irql;

    if (WhPerfActive && previous != 0 && sent >= previous &&
        sent - previous < (RDCU_IOTICK)WhIoHz * RDCU_IOT_GAP_MS / 1000UL) {
        KeAcquireSpinLock(&WhIoLock, &irql);
        IoTrAdd(&WhPerf.Next, sent - previous);
        WhPerfCadence.Changed = 1;
        KeReleaseSpinLock(&WhIoLock, irql);
    }
#else
    (void)previous;
    (void)sent;
#endif
}

#ifdef IP_UAS_STAMPS
/* Called after the calldown dispatch loop, with neither side nor device lock held. */
void RdcuIoPerfPreamble(const RDCU_IOT_PREAMBLE *turn)
{
    KIRQL irql;

    if (!WhPerfActive || turn->Kind >= RDCU_IP_PRE_KINDS || turn->Start == 0 ||
        turn->RegisterStart < turn->Start ||
        turn->Registered < turn->RegisterStart || turn->Watched < turn->Registered ||
        turn->Stopped < turn->Watched || turn->End < turn->Stopped) {
        return;
    }
    KeAcquireSpinLock(&WhIoLock, &irql);
    IpPreamble(&WhPerf, turn);
    WhPerfCadence.Changed = 1;
    KeReleaseSpinLock(&WhIoLock, irql);
}
#endif

void RdcuIoPerfLeg(RDCU_IOTICK ticks)
{
    KIRQL irql;

    if (!WhPerfActive) {
        return;
    }
    KeAcquireSpinLock(&WhIoLock, &irql);
    IpLeg(&WhPerf, ticks, WhPerfLimits);
    WhPerfCadence.Changed = 1;
    KeReleaseSpinLock(&WhIoLock, irql);
}

void RdcuIoPerfAccumulate(RDCU_IOT_SPLIT *split, const RDCU_IOT_ROUTE *route, RDCU_IOTICK end)
{
    if (route->Start == 0) {
        return;
    }
    if (route->First >= route->Start) {
        split->Ticks[0] += route->First - route->Start;
        split->Mask |= 1;
    }
    if (route->DataSamples != 0) {
        split->Ticks[1] += route->DataTicks;
        split->Mask |= 2;
    }
    if (route->QueueSamples != 0) {
        split->Ticks[2] += route->QueueTicks;
        split->Mask |= 4;
    }
    if (route->LastDpc != 0 && end >= route->LastDpc) {
        split->Ticks[3] += end - route->LastDpc;
        split->Mask |= 8;
    }
}

static BOOLEAN WhPerfReadSwitch(void)
{
    OBJECT_ATTRIBUTES attr;
    UNICODE_STRING name;
    HANDLE key;
    ULONG got, info[4];
    PKEY_VALUE_PARTIAL_INFORMATION v = (PKEY_VALUE_PARTIAL_INFORMATION)info;
    BOOLEAN on = FALSE;

    RtlInitUnicodeString(&name, WhPerfRoot);
    InitializeObjectAttributes(&attr, &name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwOpenKey(&key, KEY_QUERY_VALUE, &attr))) {
        RtlInitUnicodeString(&name, L"RdcUsbUasPerf");
        if (NT_SUCCESS(ZwQueryValueKey(key, &name, KeyValuePartialInformation,
                      v, sizeof(info), &got)) && got >= sizeof(info) &&
            (v->Type == REG_DWORD || v->Type == REG_BINARY) && v->DataLength == sizeof(ULONG)) {
            on = (BOOLEAN)(info[3] != 0);
        }
        (void)ZwClose(key);
    }
    return on;
}

static NTSTATUS WhPerfCreate(HANDLE parent, const WCHAR *path, ACCESS_MASK access,
                             HANDLE *key)
{
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES attr;
    ULONG disposition;

    RtlInitUnicodeString(&name, path);
    InitializeObjectAttributes(&attr, &name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, parent, NULL);
    return ZwCreateKey(key, access, &attr, 0, NULL, REG_OPTION_NON_VOLATILE, &disposition);
}

static HANDLE WhPerfOpen(void)
{
    HANDLE root, common, key = NULL;

    if (NT_SUCCESS(WhPerfCreate(NULL, WhPerfRoot, KEY_CREATE_SUB_KEY, &root))) {
        if (NT_SUCCESS(WhPerfCreate(root, L"UasPerf", KEY_CREATE_SUB_KEY, &common))) {
#ifdef RDCUMS_IB_UAS
            const WCHAR *child = L"Uas";
#else
            const WCHAR *child = L"Storage";
#endif
            if (!NT_SUCCESS(WhPerfCreate(common, child, KEY_SET_VALUE, &key))) {
                key = NULL;
            }
            (void)ZwClose(common);
        }
        (void)ZwClose(root);
    }
    return key;
}

static int WhPerfSet(HANDLE key, const WCHAR *name, ULONG type, PVOID data, ULONG size)
{
    UNICODE_STRING n;

    RtlInitUnicodeString(&n, name);
    return NT_SUCCESS(ZwSetValueKey(key, &n, 0, type, data, size));
}

/* The executor, relief thread and passive unload can claim a snapshot.
   WhPerfWriting under WhIoLock admits one writer at a time. Registry I/O
   and log output occur with no spin lock held. The final snapshot waits
   for the drain (no executor, no piece outstanding). A late piece ending
   makes a settle snapshot due once the pieces drain. A failed stop flush,
   settle write or final write stays due for the next timed executor turn.
   Passive unload can also retry a due final write. Three failed writes
   after the stop request end all snapshot writes, including at unload,
   and produce one log line. Ordinary shutdown and restart wake the
   executor. Critical shutdown only sets a lock-free flag for the next
   executor turn, without a wake. */
static void WhPerfReport(void)
{
    IP_COUNTS snapshot;
    HANDLE key;
    KIRQL irql;
    ULONG seq, i, j, zero = 0, version = IP_VERSION;
    RDCU_IOTICK hz;
    char line[IP_LINE];
    WCHAR value[IP_LINE];
    WCHAR name[] = L"Line00";
    int stopping, final, settle, stopFlush, gaveUp = 0, ok = 0;

    if (!WhPerfActive || KeGetCurrentIrql() != PASSIVE_LEVEL) {
        return;
    }
    KeAcquireSpinLock(&WhIoLock, &irql);
    WhPerfPromoteStopNote();
    final = WhPerfStopping && WhPerfHosts == 0 && WhPerfCadence.Outstanding == 0;
    settle = WhPerfStopping && WhPerfSettle && WhPerfCadence.Outstanding == 0;
    if (WhPerfWriting || WhPerfStopFailures >= WH_PERF_STOP_FAILURE_LIMIT ||
        !IpDue(&WhPerfCadence, RdcuClClockMs(), final || settle, WhPerfFlushing)) {
        KeReleaseSpinLock(&WhIoLock, irql);
        return;
    }
    stopping = WhPerfStopping;
    stopFlush = stopping && WhPerfFlushing;
    WhPerfWriting = TRUE;
    WhPerfFlushing = FALSE;
    WhPerfSettle = FALSE;
    KeClearEvent(&WhPerfIdle);
    if (++WhPerfSeq == 0) {
        ++WhPerfSeq;
    }
    seq = WhPerfSeq;
    hz = WhIoHz;
    for (i = 0; i < RDCU_IP_EVENTS; i++) {
        WhPerf.Event[i] += (ULONG)InterlockedExchange(&WhPerfPending[i], 0);
    }
    RdcuMemCopy(&snapshot, &WhPerf, sizeof(snapshot));
    RdcuMemCopy(snapshot.Phase, WhIoPhase, sizeof(WhIoPhase));
    KeReleaseSpinLock(&WhIoLock, irql);

    key = WhPerfOpen();
    if (key != NULL) {
        ok = WhPerfSet(key, L"Seq", REG_DWORD, &zero, sizeof(zero)) &&
             WhPerfSet(key, L"Version", REG_DWORD, &version, sizeof(version));
    } else {
        snapshot.Event[RDCU_IP_OPEN_FAIL]++;
        RdcuIoPerfEvent(RDCU_IP_OPEN_FAIL);
    }
    for (i = 0; i < IP_TOTAL_LINES; i++) {
        IpSnapshotLine(line, i, &snapshot, hz, seq,
#ifdef RDCUMS_IB_UAS
                     1
#else
                     0
#endif
                     );
        if (ok) {
            name[4] = (WCHAR)(L'0' + (i + 1) / 10);
            name[5] = (WCHAR)(L'0' + (i + 1) % 10);
            for (j = 0; (value[j] = (WCHAR)line[j]) != 0; j++) {
            }
            ok = WhPerfSet(key, name, REG_SZ, value, (j + 1) * sizeof(*value));
        }
        (void)RdcuClLogLine(line);
    }
    if (key != NULL) {
        ok = ok && WhPerfSet(key, L"Seq", REG_DWORD, &seq, sizeof(seq));
        if (!ok) {
            RdcuIoPerfEvent(RDCU_IP_WRITE_FAIL);
        }
        (void)ZwClose(key);
    }

    KeAcquireSpinLock(&WhIoLock, &irql);
    if (final && ok) {
        WhPerfCadence.Finished = 1;
    }
    if (!ok && stopping && ++WhPerfStopFailures == WH_PERF_STOP_FAILURE_LIMIT) {
        gaveUp = 1;
        WhPerfFlushing = WhPerfSettle = FALSE;
    }
    if (WhPerfStopFailures < WH_PERF_STOP_FAILURE_LIMIT) {
        /* A different executor can take the event while this write is busy.
           Re-arm failed writes after this check so they do not wake it. */
        if (WhPerfFlushing || (WhPerfSettle && WhPerfCadence.Outstanding == 0)) {
            WhPerfWakeExecutors();
        }
        if (stopFlush && !ok && !final) {
            WhPerfFlushing = TRUE;
        }
        if (settle && !ok) {
            WhPerfSettle = TRUE;
        }
    }
    WhPerfWriting = FALSE;
    (void)KeSetEvent(&WhPerfIdle, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&WhIoLock, irql);
    if (gaveUp) {
        (void)RdcuClLogLine("uasperf: giving up shutdown snapshots");
    }
}

/* The last executor has one final chance to publish before it leaves.
   A subsequent device can restart the normal active/idle cadence. */
static int WhPerfHost(int entering)
{
    KIRQL irql;
    int last = 0;

    if (WhPerfActive) {
        KeAcquireSpinLock(&WhIoLock, &irql);
        if (entering) {
            if (WhPerfHosts == 0) {
                WhPerfCadence.Active = WhPerfCadence.IdleWritten = 0;
                WhPerfCadence.LastWrite = RdcuClClockMs();
            }
            WhPerfHosts++;
            if (!WhPerfStopping) {
                WhPerfFlushing = FALSE;
            }
        } else if (--WhPerfHosts == 0 && WhPerfStopFailures < WH_PERF_STOP_FAILURE_LIMIT) {
            WhPerfFlushing = TRUE;
            last = 1;
        }
        KeReleaseSpinLock(&WhIoLock, irql);
    }
    return last;
}

void RdcuIoPerfStopRequest(void)
{
    KIRQL irql;

    if (WhPerfActive) {
        WhIoQuiet();
        KeAcquireSpinLock(&WhIoLock, &irql);
        if (!WhPerfStopping) {
            WhPerfStopping = TRUE;
            WhPerfFlushing = TRUE;
            WhPerfWakeExecutors();
        }
        KeReleaseSpinLock(&WhIoLock, irql);
    }
}
