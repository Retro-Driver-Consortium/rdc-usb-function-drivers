/*
 * rdcuclct.c - the host test of the helpers of src/common (rdcuclut.h,
 * rdcuclsx.h; design record 0016, sections 8 and 16; roadmap task 2.2):
 * the small helpers against the seam's (rdc-usb-core's usbutil.c and
 * usbxfer.c, as they read) on the same bytes, and the transfer waited for
 * on the fake host with no thread and the fake lower edge bound to it
 * (rdcuclfb.h). A host test's code: it uses the C library.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcuclfb.h"
#include "rdcuclut.h"
#include "rdcuclsx.h"

static int Fails;
static int Checks;
static const char *Case = "";

#define CHECK(cond, what) Check_((cond) ? 1 : 0, (what), __LINE__)
#define EQ(a, b, what) Check_((long)(a) == (long)(b) ? 1 : 0, (what), __LINE__)

static void Check_(int ok, const char *what, int line)
{
    Checks++;
    if (!ok) {
        printf("FAIL %s: %s (line %d)\n", Case, what, line);
        Fails++;
    }
}

/* ---- the small helpers ------------------------------------------------- */

/* The reference descriptor walk follows UsbNextDesc and UsbFindDesc in
   rdc-usb-core src/common/usbxfer.c (maintainers: "Accept (Recommended)").
   SHA-256 of the Git blob: 12a99010ab88e1f48c204faedaf6f3739e53c97baa9605c88cc061cf4cad6a68
   Git blob ID: 455b54dd75dfba373efbe399bf6bda01df8f19b1.
   The test compares both walks on the same bytes, with an exception
   for bounds the seam does not check (below). */
static const UCHAR *SeamNext(const UCHAR *cur, const UCHAR *end)
{
    if (cur == NULL || cur >= end || cur[0] < 2) {
        return NULL;
    }
    cur += cur[0];
    if (cur + 2 > end || cur[0] < 2 || cur + cur[0] > end) {
        return NULL;
    }
    return cur;
}

static const UCHAR *SeamFind(const UCHAR *start, const UCHAR *end, UCHAR type)
{
    const UCHAR *d = start;

    while (d != NULL) {
        d = SeamNext(d, end);
        if (d == NULL) {
            return NULL;
        }
        if (d[1] == type) {
            return d;
        }
        if (d[1] == 4 && type != 4) {
            return NULL;
        }
    }
    return NULL;
}

static const UCHAR Cfg[] = {
    9, 2, 41, 0, 2, 1, 0, 0x80, 50,
    9, 4, 0, 0, 2, 8, 6, 0x50, 0,
    7, 5, 0x81, 2, 0, 2, 0,
    7, 5, 0x02, 2, 0, 2, 0,
    9, 4, 1, 0, 0, 3, 0, 0, 0
};

static void TestDesc(void)
{
    UCHAR b[64];
    const UCHAR *end;
    ULONG n, cut;
    int t;

    Case = "descriptors";
    for (cut = 0; cut <= sizeof(Cfg); cut++) {
        end = Cfg + cut;
        for (n = 0; n < cut; n++) {
            CHECK(RdcuClUtNextDesc(Cfg + n, end) == (cut >= 2 ? SeamNext(Cfg + n, end) : NULL) ||
                  SeamNext(Cfg + n, end) == NULL, "as the seam's");
        }
        for (t = 1; t <= 5; t++) {
            if (cut >= 2) {
                EQ(RdcuClUtFindDesc(Cfg, end, (UCHAR)t), SeamFind(Cfg, end, (UCHAR)t), "found as the seam finds");
                EQ(RdcuClUtFindDesc(Cfg + 9, end, (UCHAR)t), SeamFind(Cfg + 9, end, (UCHAR)t), "from an interface");
            }
        }
    }
    CHECK(RdcuClUtNextDesc(Cfg, Cfg + sizeof(Cfg)) == Cfg + 9, "the next");
    CHECK(RdcuClUtFindDesc(Cfg + 9, Cfg + sizeof(Cfg), 5) == Cfg + 18, "an endpoint of the interface");
    CHECK(RdcuClUtFindDesc(Cfg + 18, Cfg + sizeof(Cfg), 5) == Cfg + 25, "the next endpoint");
    CHECK(RdcuClUtFindDesc(Cfg + 25, Cfg + sizeof(Cfg), 5) == NULL, "not past the interface");
    CHECK(RdcuClUtFindDesc(Cfg, Cfg + sizeof(Cfg), 4) == Cfg + 9, "an interface");
    CHECK(RdcuClUtFindDesc(Cfg + 9, Cfg + sizeof(Cfg), 4) == Cfg + 32, "the next interface past endpoints");
    CHECK(RdcuClUtNextDesc(NULL, Cfg) == NULL, "none");
    CHECK(RdcuClUtNextDesc(Cfg + 41, Cfg + 41) == NULL, "at the end");
    /* where the seam reads past the end: a descriptor whose first byte is
       the end's last */
    memset(b, 0xEE, sizeof(b));
    b[0] = 3;
    b[1] = 9;
    b[2] = 0;
    b[3] = 2;
    CHECK(RdcuClUtNextDesc(b, b + 4) == NULL, "one byte of the next before the end");
    b[3] = 7;
    CHECK(RdcuClUtNextDesc(b, b + 4) == NULL, "nor a length that runs past it");
    b[4] = 0;
    CHECK(RdcuClUtNextDesc(b, b + 5) == NULL, "and two of a length below 2");
    b[0] = 0;
    CHECK(RdcuClUtNextDesc(b, b + 5) == NULL, "and the first's length below 2");
    b[0] = 1;
    b[1] = 2;
    b[2] = 9;
    b[3] = 4;
    CHECK(RdcuClUtNextDesc(b, b + 12) == NULL, "a length of 1 not walked over");
    b[0] = 0xFF;
    CHECK(RdcuClUtNextDesc(b, b + 5) == NULL, "or past the end");
}

static int Fmt(char *buf, int size, const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = RdcuClUtFormatV(buf, size, fmt, ap);
    va_end(ap);
    return n;
}

static void Same(const char *want, const char *got, const char *what)
{
    CHECK(strcmp(want, got) == 0, what);
    if (strcmp(want, got) != 0) {
        printf("  want [%s] got [%s]\n", want, got);
    }
}

static void TestFormat(void)
{
    char b[64];
    char want[64];
    int n;

    Case = "format";
    n = Fmt(b, sizeof(b), "a%db%uc%xd%Xe%%", -5, 7UL, 0xABCUL, 0xABCUL);
    Same("a-5b7cabcdABCe%", b, "the conversions");
    EQ(n, 15, "its length");
    Fmt(b, sizeof(b), "[%5d|%05d|%3s|%c|%2c|%-]", 42, -42, "x", 'q', 'r');
    Same("[   42|-0042|  x|q| r|?]", b, "widths and the zero flag, a flag not taken");
    Fmt(b, sizeof(b), "%lu %ld %lx", 4294967295UL, (long)-2147483647L - 1, 0xFFFFFFFFUL);
    Same("4294967295 -2147483648 ffffffff", b, "the full range, l passed over");
    Fmt(b, sizeof(b), "%u %x %d", 0UL, 0UL, 0);
    Same("0 0 0", b, "zero");
    Fmt(b, sizeof(b), "%s|%s", "abc", (const char *)NULL);
    Same("abc|(null)", b, "strings");
    Fmt(b, sizeof(b), "%p", (void *)(size_t)0x1234);
    sprintf(want, "%0*lx", (int)(sizeof(void *) * 2), 0x1234UL);
    Same(want, b, "a pointer at its width");
    Fmt(b, sizeof(b), "%q%", 1);
    Same("?", b, "an unknown conversion, and a format cut short");
    n = Fmt(b, 6, "abcdefgh");
    Same("abcde", b, "cut to the room");
    EQ(n, 5, "what was written");
    n = Fmt(b, 1, "abc");
    EQ(n, 0, "room for the end alone");
    EQ(b[0], 0, "ended");
    b[0] = 'z';
    EQ(Fmt(b, 0, "abc"), 0, "no room");
    EQ(b[0], 'z', "nothing written");
    Fmt(b, sizeof(b), "%99999999999d.", 1);
    EQ(strlen(b), 63, "a width past the room cut");
    n = RdcuClUtFormat(b, sizeof(b), "%u-%u", 1UL, 2UL);
    Same("1-2", b, "by the variadic form");
}

static void TestBytes(void)
{
    UCHAR b[12], c[12];

    Case = "bytes";
    memset(b, 0, sizeof(b));
    RdcuClUtPut16(b + 1, 0x1234);
    RdcuClUtPut32(b + 3, 0x89ABCDEFUL);
    CHECK(b[1] == 0x34 && b[2] == 0x12 && b[3] == 0xEF && b[6] == 0x89, "little-endian");
    EQ(RdcuClUtGet16(b + 1), 0x1234, "read back");
    EQ(RdcuClUtGet32(b + 3), 0x89ABCDEFUL, "read back");
    RdcuClUtPutBe16(b + 7, 0x1234);
    RdcuClUtPutBe32(b + 8, 0x89ABCDEFUL);
    CHECK(b[7] == 0x12 && b[8] == 0x89 && b[11] == 0xEF, "big-endian");
    EQ(RdcuClUtGetBe32(b + 8), 0x89ABCDEFUL, "read back");
    RdcuClUtPutBe16(b, 0xFEDC);
    EQ(RdcuClUtGetBe16(b), 0xFEDC, "read back");
    RdcuClUtSet(c, 0xA5, sizeof(c));
    CHECK(c[0] == 0xA5 && c[11] == 0xA5, "set");
    RdcuClUtSet(c, 0, 0);
    EQ(c[0], 0xA5, "of no bytes");
    RdcuClUtCopy(c + 1, b + 1, 10);
    CHECK(memcmp(c + 1, b + 1, 10) == 0 && c[0] == 0xA5 && c[11] == 0xA5, "copied, from an odd address, no more");
    EQ(RdcuClUtCompare(b, c + 0, 0), 0, "nothing compared");
    EQ(RdcuClUtCompare(b + 1, c + 1, 10), 0, "the same");
    c[5] = 0xFF;
    b[5] = 0x01;
    CHECK(RdcuClUtCompare(b + 1, c + 1, 10) < 0, "below, as unsigned bytes");
    CHECK(RdcuClUtCompare(c + 1, b + 1, 10) > 0, "above");
}

static RDCUCL_HOST LogHost;

static void TestLog(void)
{
    char longer[400];

    Case = "log";
    ClFhReset();
    ClFhHostInit(&LogHost, NULL, 0);
    ClFhSetContext(CLFH_CTX_DEFERRED);
    RdcuClUtLog(RDCUCL_UT_INFO, "dev %u: %s\n", 3UL, "up");
    EQ(ClFhLogLines, 1, "a line");
    Same("dev 3: up", ClFhLogLast, "its line end dropped");
    RdcuClUtLog(RDCUCL_UT_DBG, "not this");
    EQ(ClFhLogLines, 1, "above the level");
    RdcuClUtLevel = RDCUCL_UT_TRACE;
    RdcuClUtLog(RDCUCL_UT_TRACE, "this");
    EQ(ClFhLogLines, 2, "at the level");
    RdcuClUtLevel = RDCUCL_UT_INFO;
    memset(longer, 'y', sizeof(longer) - 1);
    longer[sizeof(longer) - 1] = 0;
    RdcuClUtLog(RDCUCL_UT_ERR, "%s", longer);
    EQ(strlen(ClFhLogLast), RDCUCL_UT_LINE - 1, "cut to a line");
    (void)RdcuClLock(&LogHost);
    RdcuClUtLog(RDCUCL_UT_ERR, "held");
    EQ(ClFhLogLines, 4, "with the lock held");
    EQ(ClFhViolations(), 0, "no violation");
    ClFhReset();
}

/* ---- the transfer waited for ------------------------------------------- */

static RDCUCL_HOST Host;
static CLFH_EXEC X;
static RDCUCL_SYNC Ctx;
static RDCUCL_PIPE *In;
static RDCUCL_PIPE *Out;
static UCHAR Buf[8192];
static PVOID BufArg;
static ULONG Moved;
static RDCUCL_STATUS St;
static ULONG Len;
static ULONG Flags;
static ULONG Ms;
static RDCUCL_PIPE *Pipe;
static int Runs;
static ULONG Nb;

static const RDCUCL_PIPE_CAPS Caps = { 1, 2048, 0, 0 };

static void Fresh(const char *name, ULONG max)
{
    Case = name;
    ClFhReset();
    ClFhHostInit(&Host, NULL, 0);
    FakeLeReset();
    ClFbBind();
    CHECK(ClFhExecInit(&X, 0) == 1, "an executor");
    ClFhSetContext(CLFH_CTX_WORK);
    EQ(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &Caps, &In), RDCUCL_OK, "IN");
    EQ(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_OUT, &Caps, &Out), RDCUCL_OK, "OUT");
    RdcuClSyncInit(&Ctx, &Host, max);
    ClFhSetContext(CLFH_CTX_NONE);
    Moved = 99;
    St = 99;
    Runs = 0;
    BufArg = Buf;
    Pipe = In;
    Len = 4096;
    Flags = 0;
    Ms = 100;
}

static ULONG Body(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    St = RdcuClSyncTransfer(&Ctx, Pipe, BufArg, Len, Flags, Ms, &Moved);
    Runs++;
    return RDCUCL_WORK_IDLE;
}

static ULONG Call(void)
{
    return ClFhExecCall(&X, &Host, CLFH_ENT_WORK, Body, NULL, &Nb);
}

static ULONG Resume(void)
{
    return ClFhExecResume(&X, &Nb);
}

/* The transfer queued on pipe ended by the device. */
static void End(RDCUCL_PIPE *pipe, RDCUCL_STATUS status, ULONG actual)
{
    CHECK(FakeLeComplete(pipe, status, actual), "a transfer to end");
}

/* What a peer's reset on another executor does while the helper stalls:
   after a hundred stalls its drain ends the part (rdcuclfh.h). */
static int HookStalls;

static void DrainHook(void)
{
    if (++HookStalls == 100) {
        FakeLe.ResetPhase = FAKE_RESET_NONE;
        End(In, RDCUCL_E_CANCELLED, 0);
    }
}

static void TestSync(void)
{
    ULONG n;

    Fresh("one part", 2048);
    Len = 2000;
    CHECK(Call() == RDCUCL_WORK_PARKED, "waits for it");
    EQ(FakeLe.Pipes[0].Queued, 1, "one transfer");
    EQ(In->Head->Length, 2000, "the whole of it");
    End(In, RDCUCL_OK, 2000);
    CHECK(ClFhExecReady(&X), "its completion a reason to go on");
    CHECK(Resume() == RDCUCL_WORK_IDLE, "ended");
    CHECK(St == RDCUCL_OK && Moved == 2000, "moved");
    EQ(ClFhViolations(), 0, "no violation");
    EQ(FakeLe.Violations, 0, "of either fake");

    Fresh("split at MaxLength", 2048);
    Len = 5000;
    Flags = RDCUCL_XF_ZERO_PACKET;
    (void)Call();
    EQ(In->Head->Length, 2048, "the first part");
    EQ(In->Head->Flags, 0, "no zero-length packet but the last");
    CHECK(In->Head->Buffer == Buf, "from the start");
    End(In, RDCUCL_OK, 2048);
    CHECK(Resume() == RDCUCL_WORK_PARKED, "the second part");
    EQ(In->Head->Length, 2048, "of MaxLength");
    CHECK(In->Head->Buffer == Buf + 2048, "after the first");
    End(In, RDCUCL_OK, 2048);
    CHECK(Resume() == RDCUCL_WORK_PARKED, "the last");
    EQ(In->Head->Length, 904, "the rest");
    EQ(In->Head->Flags, RDCUCL_XF_ZERO_PACKET, "with the flag");
    End(In, RDCUCL_OK, 904);
    CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_OK && Moved == 5000, "all of it");

    Fresh("a short part", 2048);
    Len = 5000;
    Flags = RDCUCL_XF_SHORT_OK;
    (void)Call();
    End(In, RDCUCL_OK, 2048);
    (void)Resume();
    End(In, RDCUCL_OK, 100);
    CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_OK && Moved == 2148, "ends it, OK");
    EQ(FakeLe.Pipes[0].Queued, 0, "no part after it");
    Fresh("a short part without the flag", 2048);
    Len = 5000;
    (void)Call();
    End(In, RDCUCL_OK, 2048);
    (void)Resume();
    End(In, RDCUCL_OK, 100);
    CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_E_SHORT && Moved == 2148, "SHORT, what moved");
    EQ(FakeLe.Pipes[0].Queued, 0, "no part after it");

    Fresh("a failed part", 2048);
    Len = 5000;
    (void)Call();
    End(In, RDCUCL_OK, 2048);
    (void)Resume();
    End(In, RDCUCL_E_STALL, 512);
    CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_E_STALL && Moved == 2560, "its status, what moved");
    EQ(FakeLe.Pipes[0].Queued, 0, "no part after it");

    Fresh("a time-out", 2048);
    Ms = 50;
    (void)Call();
    EQ(Nb, 50, "its deadline");
    ClFhAdvance(50);
    CHECK(ClFhExecReady(&X), "its time");
    CHECK(Resume() == RDCUCL_WORK_IDLE, "ended in the same call");
    CHECK(St == RDCUCL_E_TIMEOUT && Moved == 0, "TIMEOUT");
    EQ(FakeLe.Pipes[0].Queued, 0, "the part cancelled before the return");
    EQ(FakeLe.Pipes[0].Accepted, 0, "nothing left in flight");
    EQ(ClFhViolations(), 0, "no violation");
    Fresh("a time-out after a first part", 2048);
    Len = 3000;
    (void)Call();
    End(In, RDCUCL_OK, 2048);
    (void)Resume();
    ClFhAdvance(100);
    CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_E_TIMEOUT && Moved == 2048, "what moved");

    Fresh("a part that ends as its time passes", 2048);
    Ms = 50;
    (void)Call();
    ClFhAdvance(50);
    End(In, RDCUCL_OK, 2048);
    CHECK(Resume() == RDCUCL_WORK_PARKED, "its own success stands: the next part");
    End(In, RDCUCL_OK, 2048);
    CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_OK && Moved == 4096, "all of it");

    Fresh("the detach", 2048);
    Len = 5000;
    (void)Call();
    End(In, RDCUCL_OK, 2048);
    (void)Resume();
    Host.Cancelled = TRUE;
    CHECK(ClFhExecReady(&X), "a reason to go on");
    CHECK(Resume() == RDCUCL_WORK_IDLE, "ended");
    CHECK(St == RDCUCL_E_CANCELLED && Moved == 2048 && Ctx.Detached, "CANCELLED, Detached");
    EQ(FakeLe.Pipes[0].Queued, 0, "the part cancelled");
    n = FakeLe.Generation;
    CHECK(Call() == RDCUCL_WORK_IDLE && St == RDCUCL_E_CANCELLED && Moved == 0, "every later call at once");
    EQ(FakeLe.Generation, n, "nothing submitted");
    EQ(FakeLe.Pipes[0].Queued, 0, "nothing sent");

    Fresh("a part that ends as the detach begins", 2048);
    Len = 5000;
    (void)Call();
    End(In, RDCUCL_OK, 2048);
    Host.Cancelled = TRUE;
    CHECK(Resume() == RDCUCL_WORK_IDLE, "ended");
    CHECK(St == RDCUCL_E_CANCELLED && Moved == 2048 && Ctx.Detached, "no part after it");
    EQ(FakeLe.Generation, 1, "one submitted");
    EQ(FakeLe.Pipes[0].Queued, 0, "none sent");

    /* question 471: the transfer's own status stands */
    Fresh("the last part ends as the detach begins", 2048);
    (void)Call();
    End(In, RDCUCL_OK, 2048);
    CHECK(Resume() == RDCUCL_WORK_PARKED, "the last part");
    End(In, RDCUCL_OK, 2048);
    Host.Cancelled = TRUE;
    CHECK(Resume() == RDCUCL_WORK_IDLE, "ended");
    CHECK(St == RDCUCL_OK && Moved == 4096 && Ctx.Detached, "OK, Detached");
    EQ(FakeLe.Pipes[0].Queued, 0, "nothing cancelled");
    CHECK(Call() == RDCUCL_WORK_IDLE && St == RDCUCL_E_CANCELLED && Moved == 0, "every later call at once");
    EQ(FakeLe.Generation, 2, "nothing more submitted");
    Fresh("a short part ends as the detach begins", 2048);
    Len = 5000;
    Flags = RDCUCL_XF_SHORT_OK;
    (void)Call();
    End(In, RDCUCL_OK, 2048);
    (void)Resume();
    End(In, RDCUCL_OK, 100);
    Host.Cancelled = TRUE;
    CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_OK && Moved == 2148 && Ctx.Detached, "OK, Detached");
    Fresh("length 0 ends as the detach begins", 2048);
    Len = 0;
    Pipe = Out;
    (void)Call();
    End(Out, RDCUCL_OK, 0);
    Host.Cancelled = TRUE;
    CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_OK && Moved == 0 && Ctx.Detached, "OK, Detached");

    /* question 470: the completion's two writes in one hold of the lock,
       Done read under it */
    Fresh("the lock", 2048);
    Len = 2000;
    (void)Call();
    End(In, RDCUCL_OK, 2000);
    CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_OK, "ended");
    EQ(Host.SetsLocked, 1, "the event set with the lock held");
    EQ(Host.Locks, 2, "the completion's hold and the waiter's");
    EQ(ClFhViolations(), 0, "no violation");
    EQ(FakeLe.Violations, 0, "of either fake");

    Fresh("a cancel the reset's gate refuses", 2048);
    Ms = 50;
    ClFhStallHook = DrainHook;
    HookStalls = 0;
    (void)Call();
    FakeLe.ResetPhase = FAKE_RESET_RESTORE; /* a peer's reset on another executor: the cancel answers busy */
    ClFhAdvance(50);
    CHECK(Resume() == RDCUCL_WORK_PARKED, "the drain waited for by the host's wait");
    EQ(ClFhStalls, 0, "no stall");
    EQ(FakeLe.Pipes[0].Queued, 1, "the part still the layer below's");
    FakeLe.ResetPhase = FAKE_RESET_NONE;
    End(In, RDCUCL_E_CANCELLED, 0);
    CHECK(Resume() == RDCUCL_WORK_IDLE, "ended by the reset's drain");
    CHECK(St == RDCUCL_E_TIMEOUT && Moved == 0 && !Ctx.Detached, "TIMEOUT");
    EQ(ClFhViolations(), 0, "no violation");
    Fresh("the reset's gate as the detach begins", 2048);
    ClFhStallHook = DrainHook;
    HookStalls = 0;
    (void)Call();
    FakeLe.ResetPhase = FAKE_RESET_RESTORE;
    Host.Cancelled = TRUE;
    CHECK(Resume() == RDCUCL_WORK_IDLE, "ended by the reset's drain");
    CHECK(St == RDCUCL_E_CANCELLED && Moved == 0 && Ctx.Detached, "CANCELLED, Detached");
    EQ(HookStalls, 100, "stalled until it, the waits answering at once");
    EQ(FakeLe.Pipes[0].Queued, 0, "nothing in flight");
    ClFhStallHook = 0;

    Fresh("another's cancel", 2048);
    (void)Call();
    ClFhSetContext(CLFH_CTX_WORK);
    (void)RdcuClPipeCancel(In);
    ClFhSetContext(CLFH_CTX_NONE);
    CHECK(Resume() == RDCUCL_WORK_IDLE, "ended");
    CHECK(St == RDCUCL_E_CANCELLED && !Ctx.Detached, "an ordinary failure");
    CHECK(Call() == RDCUCL_WORK_PARKED, "the next call goes on");

    Fresh("a kept transfer", 2048);
    (void)Call();
    CHECK(FakeLeKeep(In), "kept");
    ClFhAdvance(100);
    CHECK(Resume() == RDCUCL_WORK_IDLE, "ended");
    CHECK(St == RDCUCL_E_KEPT && Ctx.Kept, "KEPT");
    CHECK(Call() == RDCUCL_WORK_IDLE && St == RDCUCL_E_KEPT, "and every later call");

    Fresh("a refused submit", 2048);
    FakeLe.RefuseNext = RDCUCL_E_GONE;
    CHECK(Call() == RDCUCL_WORK_IDLE && St == RDCUCL_E_GONE && Moved == 0, "its status");
    CHECK(!Ctx.Detached, "not the detach");

    Fresh("length 0", 2048);
    Len = 0;
    Pipe = Out;
    (void)Call();
    EQ(Out->Head->Length, 0, "one transfer of nothing");
    End(Out, RDCUCL_OK, 0);
    CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_OK && Moved == 0, "OK");

    Fresh("length 0, no buffer", 2048);
    Len = 0;
    BufArg = NULL;
    Pipe = Out;
    (void)Call();
    EQ(Out->Head->Length, 0, "one transfer of nothing");
    End(Out, RDCUCL_OK, 0);
    CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_OK && Moved == 0, "OK");

    Fresh("refused calls", 2048);
    Flags = RDCUCL_XF_ISO_ASAP;
    CHECK(Call() == RDCUCL_WORK_IDLE && St == RDCUCL_E_PARAM, "another flag");
    Flags = 0;
    Fresh("refused calls", 1000);
    CHECK(Call() == RDCUCL_WORK_IDLE && St == RDCUCL_E_PARAM, "a MaxLength not of whole 1,024");
    Fresh("refused calls", 0);
    CHECK(Call() == RDCUCL_WORK_IDLE && St == RDCUCL_E_PARAM, "none");
    EQ(FakeLe.Pipes[0].Queued, 0, "nothing sent");

    Fresh("a device reset during a part", 2048);
    (void)Call();
    ClFhSetContext(CLFH_CTX_WORK);
    (void)RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT);
    ClFhSetContext(CLFH_CTX_NONE);
    CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_E_CANCELLED && !Ctx.Detached, "a peer's reset: an ordinary failure");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuclctBody)
{
    TestDesc();
    TestFormat();
    TestBytes();
    TestLog();
    TestSync();
    ClFhReset();
    printf("rdcuclct: %d checks, %d failures\n", Checks, Fails);
    return Fails != 0;
}
