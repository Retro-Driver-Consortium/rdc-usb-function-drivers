/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#include <assert.h>
#include <setjmp.h>

#define _WIN32_WINNT 0x0400
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static BOOL WINAPI fake_ioctl(HANDLE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
static DWORD WINAPI fake_wait(HANDLE, DWORD);
static BOOL WINAPI fake_result(HANDLE, LPOVERLAPPED, LPDWORD, BOOL);
static BOOL WINAPI fake_cancel(HANDLE);
static DWORD WINAPI fake_ticks(void);
static void WINAPI fake_exit(UINT);

#define DeviceIoControl fake_ioctl
#define WaitForSingleObject fake_wait
#define GetOverlappedResult fake_result
#define CancelIo fake_cancel
#define GetTickCount fake_ticks
#define ExitProcess fake_exit
#define main writer_main
#include "rdcubrn.c"
#undef main
#undef WaitForSingleObject

static DWORD tick, deadline, reply, waits, cancels;
static int stuck, synchronous, missed;
static DWORD cancel_delay;
static HANDLE in_ioctl, release_ioctl, sync_worker;
static DWORD issuer;
static jmp_buf stopped;

static BOOL WINAPI fake_ioctl(HANDLE file, DWORD code, LPVOID in, DWORD in_size,
                              LPVOID out, DWORD out_size, LPDWORD got, LPOVERLAPPED ov)
{
    Packet *p = in;
    assert(file == writer && code == SPT_DIRECT);
    assert(in == out && in_size == sizeof(*p) && out_size == in_size);
    assert(p->cdb[0] == 0x5b && p->cdb[2] == 1 && p->timeout == 480);
    if (synchronous) {
        assert(!ov && GetCurrentThreadId() != issuer);
        assert(SetEvent(in_ioctl));
        assert(WaitForSingleObject(release_ioctl, 5000) == WAIT_OBJECT_0);
        *got = p->length;
        SetLastError(reply);
        return reply == 0;
    }
    assert(ov && ov->hEvent == event);
    *got = 0;
    SetLastError(ERROR_IO_PENDING);
    return FALSE;
}

static DWORD WINAPI fake_wait(HANDLE handle, DWORD ms)
{
    if (synchronous) {
        switch (waits++) {
        case 0:
            assert(ms == deadline);
            return WaitForSingleObject(handle, 5000);
        case 1:
            assert(ms == deadline);
            sync_worker = handle;
            assert(WaitForSingleObject(in_ioctl, 5000) == WAIT_OBJECT_0);
            tick += ms;
            return WAIT_TIMEOUT;
        default:
            assert(handle == sync_worker);
            assert(ms == (cancel_delay < CANCEL_HANDBACK_MS ?
                          CANCEL_HANDBACK_MS - cancel_delay : CANCEL_HANDBACK_MS));
            return WaitForSingleObject(handle, 5000);
        }
    }
    assert(handle == event);
    assert(ms == (waits++ ? 30000 : deadline));
    if (stuck || (reply == ERROR_OPERATION_ABORTED && waits == 1)) {
        tick += ms;
        return WAIT_TIMEOUT;
    }
    tick += 2000;
    return WAIT_OBJECT_0;
}

static BOOL WINAPI fake_result(HANDLE file, LPOVERLAPPED ov, LPDWORD got, BOOL wait)
{
    assert(!wait && file == writer && ov->hEvent == event && *got == 0);
    SetLastError(reply);
    return FALSE;
}

static BOOL WINAPI fake_cancel(HANDLE file)
{
    assert(file == writer && reply == ERROR_OPERATION_ABORTED);
    ++cancels;
    return TRUE;
}

static BOOL WINAPI fake_cancel_sync(HANDLE thread)
{
    assert(thread == sync_worker && GetCurrentThreadId() == issuer);
    ++cancels;
    tick += cancel_delay;
    assert(SetEvent(release_ioctl));
    SetLastError(missed ? 1168 : 0);
    return !missed;
}

static DWORD WINAPI fake_ticks(void)
{
    return tick;
}

static void WINAPI fake_exit(UINT code)
{
    assert(stuck && code == 1);
    longjmp(stopped, 1);
}

int main(void)
{
    unsigned i;
    writer = (HANDLE)1;
    event = (HANDLE)2;
    deadline = 60000;
    reply = ERROR_DEVICE_NOT_CONNECTED;
    /* The removal wait has its own mode and must never issue CancelIo. */
    assert(!delayed("unplug-close", 0x5b, 0, 1, 480, (DWORD)-1));
    assert(last_ms == 2000 && error == reply && waits == 1 && cancels == 0);
    stuck = 1;
    waits = 0;
    if (!setjmp(stopped)) {
        delayed("unplug-close", 0x5b, 0, 1, 480, (DWORD)-1);
        assert(0);
    }
    assert(waits == 1 && cancels == 0 && tick == 62000);

    stuck = 0;
    waits = 0;
    deadline = 10000;
    reply = ERROR_OPERATION_ABORTED;
    assert(delayed("close-track", 0x5b, 0, 1, 480, 10));
    assert(last_ms == 12000 && waits == 2 && cancels == 1);
    cancel_sync = fake_cancel_sync;
    synchronous = 1;
    issuer = GetCurrentThreadId();
    in_ioctl = CreateEvent(NULL, FALSE, FALSE, NULL);
    release_ioctl = CreateEvent(NULL, FALSE, FALSE, NULL);
    assert(in_ioctl && release_ioctl);
    for (i = 0; i < 4; ++i) {
        waits = 0;
        missed = i == 1;
        cancel_delay = i < 2 ? 200 : 190000;
        reply = i == 1 ? ERROR_ACCESS_DENIED : i == 2 ? 0 : ERROR_OPERATION_ABORTED;
        assert(delayed("close-track", 0x5b, 0, 1, 480, 10) == (i == 0 || i == 2));
        assert(last_ms == 10000 + cancel_delay && error == reply && waits == 3 && cancels == i + 2);
    }
    CloseHandle(in_ioctl);
    CloseHandle(release_ioctl);
    puts("UAS writer handback fixtures passed");
    return 0;
}
