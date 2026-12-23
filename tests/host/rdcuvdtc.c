/*
 * rdcuvdtc.c - host test of the video core (src/class/video/rdcuvdco.c; design record 0041,
 * sections 5 and 7; roadmap task 8.1) on the class-driver contract: the fake lower edge
 * (rdcuclfl.h) bound to the fake host (rdcuclfb.h), the camera this file's.
 *
 * What it holds the core to, with no device below it:
 *   formats    a configuration's formats and frames read by Attach: uncompressed by GUID,
 *              MJPEG, frame-based (a GUID of mjpg taken as MJPG), the frame-interval lists
 *              sorted, a continuous range as its minimum, default and maximum, a frame
 *              descriptor too short ignored; a camera with isochronous settings only
 *              attached (the layer below answers the start); the name and the host's id;
 *              a control interface not given, a streaming interface not given, refused;
 *   probe      the probe built from the camera's GET_DEF defaults (a refused one leaving the
 *              structure zero), set at 48, 34 and 26 bytes in turn but never longer than the
 *              version names, the length taken used by the GET_CUR and the commit, a camera
 *              that takes none or refuses the commit not started, a format the camera chose
 *              taken as it is;
 *   alternate  the smallest isochronous setting that carries the payload, the largest when
 *              none does, a bulk endpoint when there is no setting; the pipe's capabilities;
 *              each isochronous transfer's packets, back to back, and its start as soon as
 *              possible; fewer packets where the layer below's largest transfer is smaller;
 *              bulk transfers no longer than the layer below's, a short one not an error;
 *   frames     the payloads put together: whole frames, the header's error bit, a short
 *              frame, a lost packet, a new frame by the frame id with no end bit, a frame
 *              larger than the buffer, the newest frame given, a read cut short, a bulk
 *              payload that spans transfers with its end bit held to its last; the host told
 *              of each frame, in a completion's context with no lock held;
 *   DOS host   queue duration and limits, plan and refusal before submit, ordered completion
 *              and reset of a long queue, and piece reads that keep only good frames;
 *   stream     a refused resubmit tried again by Work, 10 ms on while refused; a kept
 *              transfer: no stream again, the memory kept at the detach; a close refused by a
 *              reset's gate leaving the pipe and the buffers; a device reset with the stream
 *              and a control given again, the transfers given by Work after it; a detach with
 *              transfers in flight.
 *
 * Every case ends with the fake lower edge's and the fake host's violations at zero, every
 * pipe closed and no memory left, but where the case says otherwise.
 *
 * A host test's code: it uses the C library.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcuclfb.h"
#include "rdcuclfw.h"
#include "rdcuvdco.h"
#include "rdcuvdfm.h"
#include "rdcuvdtx.h"

static int Checks, Fails;
#define CHECK(c, what) do { Checks++; if (!(c)) { Fails++; printf("FAIL: %s (line %d)\n", what, __LINE__); } } while (0)

static ULONG G16(const UCHAR *p) { return (ULONG)p[0] | ((ULONG)p[1] << 8); }
static ULONG G32(const UCHAR *p) { return G16(p) | (G16(p + 2) << 16); }
static void P32At(UCHAR *b, ULONG v) { b[0] = (UCHAR)v; b[1] = (UCHAR)(v >> 8); b[2] = (UCHAR)(v >> 16); b[3] = (UCHAR)(v >> 24); }

/* ------------------------------------------------------------------ */
/* the camera: the control transfers it answers                        */
/* ------------------------------------------------------------------ */
typedef struct _CALL {
    UCHAR  Type, Req;
    USHORT Value, Index, Len;
    UCHAR  Data[64];
    LONG   Result;
} CALL;

static CALL Log[64];
static int NLog;

/* The processing unit's other controls (record 0044, section 18): each selector's values, the
   GETs it refuses or answers short (bits: 1 CUR, 2 MIN, 4 MAX, 8 DEF, 16 RES, 32 INFO), a SET it
   refuses; a manual control's set refused with wrong state while its automatic control is on, as
   UVC 1.5 has it (4.2.2.3.4, .8, .13, .15). Brightness stays Cam's. */
typedef struct PUCTL {
    ULONG Cur, Min, Max, Def, Res, Info;
    int   Fail, Short, SetFail, Sets;
} PUCTL;
static PUCTL Pu[32];
static ULONG PuBits = 0x000003UL;   /* the processing unit's bmControls, three bytes */
static ULONG AutoOfSel(ULONG s)
{
    return s == 0x03 ? 0x13 : s == 0x06 ? 0x10 : s == 0x0A ? 0x0B : s == 0x0C ? 0x0D : 0;
}

static struct {
    int    DefFail;             /* GET_DEF refused, after the camera wrote garbage */
    int    SetMax;              /* the longest SET_CUR of the probe taken */
    int    CommitFail;
    int    CurFail;             /* GET_CUR refused */
    int    CurShort;            /* GET_CUR answered short */
    ULONG  CurInterval;         /* GET_CUR's interval, when Set */
    int    CurIntervalSet;
    ULONG  MaxFrame, Payload;   /* what the probe's GET_CUR says */
    UCHAR  ChooseFmt, ChooseFrame;      /* the camera changes the request */
    UCHAR  Def[48];             /* the camera's own defaults */
    UCHAR  Probe[48];           /* what the last SET_CUR of the probe gave */
    LONG   Bright;              /* the processing unit's brightness */
    int    PuFail;              /* bits of the GETs refused: 1 CUR, 2 MIN, 4 MAX, 8 DEF, 16 RES */
    int    PuShort;             /* bits of the GETs answered with one byte */
    int    PuSetFail;           /* the SET_CUR refused */
} Cam;

/* Run once, at the camera's next control transfer: something that happens while a call is in
   the middle of one (a peer's reset, a stop from another thread). */
static void (*OnControl)(void);
static void (*OnCommit)(void);

static RDCUCL_STATUS Answer(const UCHAR *setup, PVOID buffer, ULONG *n)
{
    UCHAR *d = (UCHAR *)buffer;
    UCHAR type = setup[0], req = setup[1];
    USHORT value = (USHORT)G16(setup + 2), index = (USHORT)G16(setup + 4), len = (USHORT)G16(setup + 6);
    CALL *c;
    USHORT k = len < 48 ? len : 48;
    RDCUCL_STATUS r = RDCUCL_OK;
    if (OnControl != NULL) {
        void (*f)(void) = OnControl;
        OnControl = NULL;
        f();
    }
    c = &Log[NLog < 64 ? NLog++ : 63];
    c->Type = type; c->Req = req; c->Value = value; c->Index = index; c->Len = len;
    memset(c->Data, 0, sizeof(c->Data));
    if (!(type & 0x80) && d) memcpy(c->Data, d, k);
    *n = len;
    if (index == 1 && type == 0xA1 && req == 0x87 && value == 0x0100) {
        /* a refused GET_DEF: a layer below need not write nothing on a refused read, so this
           camera is hostile and leaves garbage in the buffer before it refuses */
        if (Cam.DefFail) { memset(d, 0xEE, len); r = RDCUCL_E_STALL; }
        else memcpy(d, Cam.Def, k);
    } else if (index == 1 && type == 0x21 && req == 0x01 && value == 0x0100) {
        if (len > Cam.SetMax) r = len == 48 ? RDCUCL_E_STALL : len == 34 ? RDCUCL_E_IO : RDCUCL_E_TIMEOUT;
        else { memset(Cam.Probe, 0, sizeof(Cam.Probe)); memcpy(Cam.Probe, d, k); }
    } else if (index == 1 && type == 0xA1 && req == 0x81 && value == 0x0100) {
        UCHAR b[48];
        memcpy(b, Cam.Probe, sizeof(b));
        if (Cam.CurFail) { memset(d, 0xEE, len); r = RDCUCL_E_STALL; }
        else {
            if (Cam.ChooseFmt) b[2] = Cam.ChooseFmt;
            if (Cam.ChooseFrame) b[3] = Cam.ChooseFrame;
            if (Cam.CurIntervalSet) P32At(b + 4, Cam.CurInterval);
            P32At(b + 18, Cam.MaxFrame);
            P32At(b + 22, Cam.Payload);
            memcpy(d, b, k);
            if (Cam.CurShort) *n = (ULONG)(len - 1);
        }
    } else if (index == 1 && type == 0x21 && req == 0x01 && value == 0x0200) {
        if (Cam.CommitFail) r = RDCUCL_E_STALL;
        else if (OnCommit != NULL) OnCommit();
    } else if (index == 0x0200 && value == 0x0200 && type == 0x21 && req == 0x01) {
        if (Cam.PuSetFail) r = RDCUCL_E_STALL;
        else Cam.Bright = (LONG)G16(d);                         /* the processing unit (2) of interface 0 */
    } else if (index == 0x0200 && value == 0x0200 && type == 0xA1) {
        ULONG v = req == 0x81 ? (ULONG)Cam.Bright : req == 0x82 ? 0 : req == 0x83 ? 255 : req == 0x87 ? 128 : 1;
        int bit = req == 0x81 ? 1 : req == 0x82 ? 2 : req == 0x83 ? 4 : req == 0x87 ? 8 : 16;
        if (Cam.PuFail & bit) r = RDCUCL_E_STALL;
        else {
            d[0] = (UCHAR)v; d[1] = (UCHAR)(v >> 8);
            if (Cam.PuShort & bit) *n = 1;
        }
    } else if (index == 0x0200 && (value & 0xFF) == 0 && (value >> 8) < 32) {
        PUCTL *pk = &Pu[value >> 8];
        ULONG a = AutoOfSel((ULONG)(value >> 8));
        if (type == 0x21 && req == 0x01) {
            if (pk->SetFail || (a != 0 && Pu[a].Cur != 0)) r = RDCUCL_E_STALL;
            else {
                pk->Cur = len == 1 ? d[0] : len == 4 ? G32(d) : G16(d);
                pk->Sets++;
            }
        } else if (type == 0xA1) {
            int bit = req == 0x81 ? 1 : req == 0x82 ? 2 : req == 0x83 ? 4 : req == 0x87 ? 8 : req == 0x84 ? 16 :
                      req == 0x86 ? 32 : 0;
            ULONG v = bit == 1 ? pk->Cur : bit == 2 ? pk->Min : bit == 4 ? pk->Max : bit == 8 ? pk->Def :
                      bit == 16 ? pk->Res : pk->Info;
            int i;
            if (bit == 0 || (pk->Fail & bit)) r = RDCUCL_E_STALL;
            else {
                for (i = 0; i < len && i < 4; i++) d[i] = (UCHAR)(v >> (8 * i));
                if (pk->Short & bit) *n = (ULONG)len - 1;
            }
        } else r = RDCUCL_E_STALL;
    } else {
        r = RDCUCL_E_STALL;
    }
    if (r != RDCUCL_OK) *n = 0;
    c->Result = r;
    return r;
}

/* ------------------------------------------------------------------ */
/* a camera's configuration                                            */
/* ------------------------------------------------------------------ */
static UCHAR Cfg[1024];
static int CfgLen;
static const UCHAR DevDesc[18] = { 18, 1, 0x00, 0x02, 0xEF, 2, 1, 64, 0x34, 0x12, 0x78, 0x56, 0, 1, 1, 2, 0, 1 };

static void P8(int v) { Cfg[CfgLen++] = (UCHAR)v; }
static void P16(int v) { P8(v & 255); P8((v >> 8) & 255); }
static void P32(ULONG v) { P16((int)(v & 0xFFFFUL)); P16((int)(v >> 16)); }
static void Guid(const char *fcc)
{
    static const UCHAR tail[12] = { 0, 0, 0x10, 0, 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71 };
    int i;
    for (i = 0; i < 4; i++) P8(fcc[i]);
    for (i = 0; i < 12; i++) P8(tail[i]);
}
static void Format(int sub, int idx, int nfr, const char *fcc, int bits)
{
    if (sub == 6) {                     /* MJPEG */
        P8(11); P8(0x24); P8(6); P8(idx); P8(nfr); P8(1); P8(1); P8(0); P8(0); P8(0); P8(0);
    } else {                            /* uncompressed 4, frame based 0x10 */
        P8(sub == 4 ? 27 : 28); P8(0x24); P8(sub); P8(idx); P8(nfr); Guid(fcc); P8(bits);
        P8(1); P8(0); P8(0); P8(0); P8(0);
        if (sub != 4) P8(0);
    }
}
/* a frame of a discrete interval list (n of them), or continuous when n is 0 (min, max, step) */
static void Frame(int sub, int idx, int w, int h, ULONG maxframe, ULONG defint, int n, const ULONG *iv)
{
    int k;
    int len = 26 + (n ? 4 * n : 12);
    P8(len); P8(0x24); P8(sub); P8(idx); P8(0); P16(w); P16(h);
    P32(0); P32(0);
    if (sub == 0x11) { P32(defint); P8(n); P32(0); }            /* frame based: default interval first */
    else { P32(maxframe); P32(defint); P8(n); }
    if (n) for (k = 0; k < n; k++) P32(iv[k]);
    else { P32(iv[0]); P32(iv[1]); P32(iv[2]); }
}
static void Alt(int alt, int mps)
{
    P8(9); P8(4); P8(1); P8(alt); P8(1); P8(0x0E); P8(2); P8(0); P8(0);
    P8(7); P8(5); P8(0x81); P8(0x05); P16(mps); P8(1);
}

/* the camera of the tests: formats 1 YUY2 (frames 1 to 3), 2 MJPEG (frames 1 and 2), 3 frame
   based H264, 4 frame based with the GUID mjpg; alternates 128, 512 and 3 * 1024 bytes, or a
   bulk endpoint */
static void Build(USHORT bcd, int bulk)
{
    static const ULONG iv1[3] = { 666666UL, 333333UL, 1000000UL };
    static const ULONG iv2[3] = { 333333UL, 2000000UL, 111111UL };
    static const ULONG iv3[1] = { 333333UL };
    int headerAt;
    CfgLen = 0;
    memset(Cfg, 0, sizeof(Cfg));
    P8(9); P8(2); P16(0); P8(2); P8(1); P8(0); P8(0x80); P8(50);
    P8(9); P8(4); P8(0); P8(0); P8(0); P8(0x0E); P8(1); P8(0); P8(0);       /* the control interface */
    P8(13); P8(0x24); P8(1); P16(bcd); P16(0); P32(30000000UL); P8(1); P8(1);
    P8(11); P8(0x24); P8(5); P8(2); P8(1); P16(0); P8(3);                              /* the processing unit */
    P8((int)(PuBits & 0xFF)); P8((int)((PuBits >> 8) & 0xFF)); P8((int)((PuBits >> 16) & 0xFF));
    P8(9); P8(4); P8(1); P8(0); P8(bulk ? 1 : 0); P8(0x0E); P8(2); P8(0); P8(0);        /* the streaming interface */
    headerAt = CfgLen;
    P8(13); P8(0x24); P8(1); P8(4); P16(0); P8(bulk ? 0x82 : 0x81); P8(0); P8(0); P8(0); P8(0); P8(0); P8(0);
    Format(4, 1, 3, "YUY2", 16);
    Frame(5, 1, 640, 480, 614400UL, 666666UL, 3, iv1);
    Frame(5, 2, 320, 240, 153600UL, 666666UL, 0, iv2);
    Frame(5, 3, 4, 2, 16UL, 333333UL, 1, iv3);
    P8(10); P8(0x24); P8(5); P8(4); P8(0); P16(8); P16(8); P8(0);       /* a frame descriptor too short: ignored */
    Format(6, 2, 2, "MJPG", 0);
    Frame(7, 1, 1280, 720, 1843200UL, 333333UL, 1, iv3);
    Frame(7, 2, 8, 8, 0UL, 333333UL, 1, iv3);
    Format(0x10, 3, 1, "H264", 0);
    Frame(0x11, 1, 640, 360, 0UL, 333333UL, 1, iv3);
    Format(0x10, 4, 1, "mjpg", 0);
    Frame(0x11, 1, 320, 180, 0UL, 333333UL, 1, iv3);
    Cfg[headerAt + 4] = (UCHAR)(CfgLen - headerAt); Cfg[headerAt + 5] = (UCHAR)((CfgLen - headerAt) >> 8);
    if (bulk) { P8(7); P8(5); P8(0x82); P8(0x02); P16(512); P8(0); }
    if (!bulk) {
        Alt(1, 128);
        Alt(2, 512);
        Alt(3, 0x1400 | 1024);
    }
    Cfg[2] = (UCHAR)CfgLen; Cfg[3] = (UCHAR)(CfgLen >> 8);
    {                                   /* the descriptors chain to exactly the end */
        int at = 0;
        while (at < CfgLen && Cfg[at] >= 2) at += Cfg[at];
        if (at != CfgLen) { printf("rdcuvdtc: the descriptors of the test are cut wrongly\n"); exit(2); }
    }
}

/* ------------------------------------------------------------------ */
/* the host                                                            */
/* ------------------------------------------------------------------ */
static RDCUCL_HOST Host;
static RDCUCL_INST *Inst;
static ULONG NotBefore, WorkResult;
static int Readies, ReadyBad;

static void (*OnFrame)(void);

void RdcuVdFrameReady(RDCUCL_HOST *host)
{
    Readies++;
    if (host != &Host || ClFhContext() != CLFH_CTX_DEFERRED || ClFhLocksHeld() != 0) ReadyBad++;
    if (OnFrame != NULL) {
        void (*f)(void) = OnFrame;
        OnFrame = NULL;
        f();
    }
}

static RDCUCL_STATUS Attach(ULONG ifn)
{
    RDCUCL_STATUS st;
    ClFhEnter(&Host, CLFH_ENT_ATTACH);
    st = RdcuVdClass.Attach(&Host, FakeLeDev(), ifn, &Inst);
    ClFhLeave(&Host, CLFH_ENT_ATTACH);
    ClFhSetContext(CLFH_CTX_WORK);
    return st;
}

static void Work(void)
{
    NotBefore = 0;
    ClFhEnter(&Host, CLFH_ENT_WORK);
    WorkResult = RdcuVdClass.Work(Inst, &NotBefore);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    ClFhSetContext(CLFH_CTX_WORK);
}

static void Begin(int bulk)
{
    ClFhReset();
    ClFhHostInit(&Host, NULL, 0);
    FakeLeReset();
    ClFbBind();
    Build(0x0100, bulk);
    FakeLe.Config = Cfg;
    FakeLe.ConfigLength = (ULONG)CfgLen;
    FakeLe.Device = DevDesc;
    FakeLe.Dev.Speed = RDCUCL_SPEED_HIGH;
    FakeLe.IfMask = 3;
    FakeLe.Answer = Answer;
    Inst = NULL;
    memset(&Cam, 0, sizeof(Cam));
    memset(Cam.Def, 0xA5, sizeof(Cam.Def));
    Cam.SetMax = 48;
    Cam.MaxFrame = 16UL;
    Cam.Payload = 64UL;
    NLog = 0; Readies = 0; ReadyBad = 0;
    OnControl = NULL; OnCommit = NULL; OnFrame = NULL;
    ClFhSetContext(CLFH_CTX_WORK);
}

/* a camera of version bcd attached at interface 0 */
static int Setup(USHORT bcd, int bulk)
{
    Begin(bulk);
    Build(bcd, bulk);
    FakeLe.ConfigLength = (ULONG)CfgLen;
    return Attach(0) == RDCUCL_OK && Inst != NULL;
}

static ULONG PipesOpen(void)
{
    ULONG i, n = 0;
    for (i = 0; i < FAKE_PIPES; i++) if (FakeLe.Pipes[i].InUse) n++;
    return n;
}

static void Detach(void)
{
    if (Inst != NULL) {
        ClFhEnter(&Host, CLFH_ENT_DETACH);
        RdcuVdClass.Detach(Inst);
        ClFhLeave(&Host, CLFH_ENT_DETACH);
        ClFhSetContext(CLFH_CTX_WORK);
    }
    Inst = NULL;
}

/* the end of a case: memory as kept says (0 none left) */
static void Finish(int line, int kept)
{
    Detach();
    if (PipesOpen() != 0) { Fails++; printf("FAIL: a pipe left open (line %d)\n", line); }
    if (kept ? ClFhMemLive == 0 : ClFhMemLive != 0) { Fails++; printf("FAIL: memory left %d (line %d)\n", ClFhMemLive, line); }
    if (FakeLe.Violations != 0) { Fails++; printf("FAIL: %lu refused for context or lock, the last %s (line %d)\n", FakeLe.Violations, FakeLe.LastViolation, line); }
    if (ClFhViolations() != 0) { Fails++; printf("FAIL: %d services against their rules (line %d)\n", ClFhViolations(), line); }
    if (ReadyBad != 0) { Fails++; printf("FAIL: a frame told outside a completion or with a lock (line %d)\n", line); }
    Checks += 5;
}
#define Teardown() Finish(__LINE__, 0)

static WINUSB_CAMERA CamOf(void)
{
    WINUSB_CAMERA c;
    memset(&c, 0, sizeof(c));
    RdcuVdInfo(Inst, &c);
    return c;
}

/* the requests of the probe, as "request/control/length" in order */
static void Seq(char *out)
{
    int i;
    out[0] = 0;
    for (i = 0; i < NLog; i++) {
        char t[24];
        sprintf(t, "%02x/%03x/%d ", Log[i].Req, Log[i].Value, Log[i].Len);
        strcat(out, t);
    }
}

/* every request of the log went to the streaming interface */
static int AllToVs(void)
{
    int i;
    for (i = 0; i < NLog; i++) if (Log[i].Index != 1) return 0;
    return NLog > 0;
}

static RDCUCL_PIPE *PipeOf(UCHAR addr)
{
    ULONG i;
    for (i = 0; i < FAKE_PIPES; i++) if (FakeLe.Pipes[i].InUse && FakeLe.Pipes[i].Address == addr) return &FakeLe.Pipes[i];
    return NULL;
}

static ULONG Queued(void)
{
    RDCUCL_PIPE *p = PipeOf(0x81);
    if (p == NULL) p = PipeOf(0x82);
    return p ? p->Queued : 0;
}

static RDCUCL_XFER *Head(void)
{
    RDCUCL_PIPE *p = PipeOf(0x81);
    if (p == NULL) p = PipeOf(0x82);
    return p ? p->Head : NULL;
}

static int AltSelected(void) { return (int)FakeLe.Dev.Alt[1]; }

static RDCUCL_STATUS Start(ULONG fmt, ULONG frame, ULONG interval, WINUSB_VID_STATUS *st)
{
    WINUSB_VID_START in;
    in.Id = 0; in.Format = fmt; in.Frame = frame; in.Interval = interval;
    NLog = 0;
    return RdcuVdStart(Inst, &in, st);
}

/* ------------------------------------------------------------------ */
/* completing transfers                                                */
/* ------------------------------------------------------------------ */
typedef struct _PKT { UCHAR Data[130]; ULONG Len; LONG Status; } PKT;
static PKT Pk[40];
static int NPk;

static void Pay(int k, int fid, int eof, int err, const UCHAR *data, int n)
{
    Pk[k].Data[0] = 2;
    Pk[k].Data[1] = (UCHAR)((fid ? 1 : 0) | (eof ? 2 : 0) | (err ? 0x40 : 0));
    if (n) memcpy(Pk[k].Data + 2, data, n);
    Pk[k].Len = (ULONG)(n + 2);
    Pk[k].Status = RDCUCL_OK;
}
static void Lost(int k) { Pk[k].Len = 0; Pk[k].Status = RDCUCL_E_IO; }

/* the fake lower edge's hook: the packets of the transfer it completes */
static void IsoPackets(RDCUCL_XFER *x)
{
    ULONG i;
    for (i = 0; i < x->PacketCount; i++) {
        if ((int)i < NPk) {
            memcpy((UCHAR *)x->Buffer + x->Packets[i].Offset, Pk[i].Data, Pk[i].Len);
            x->Packets[i].Actual = Pk[i].Len;
            x->Packets[i].Status = Pk[i].Status;
        } else {
            x->Packets[i].Actual = 0;
            x->Packets[i].Status = RDCUCL_OK;
        }
    }
}

/* the oldest transfer completed with n packets */
static void DeliverIso(int n)
{
    RDCUCL_PIPE *p = PipeOf(0x81);
    NPk = n;
    FakeLe.IsoPackets = IsoPackets;
    CHECK(p != NULL && FakeLeComplete(p, RDCUCL_OK, 0), "a transfer to complete");
    FakeLe.IsoPackets = NULL;
}

static void CompleteBulk(const UCHAR *data, ULONG n, RDCUCL_STATUS status)
{
    RDCUCL_PIPE *p = PipeOf(0x82);
    if (p == NULL || p->Head == NULL || n > p->Head->Length) {
        CHECK(0, "a bulk transfer to complete with these bytes");
        return;
    }
    if (n) memcpy(p->Head->Buffer, data, n);
    CHECK(FakeLeComplete(p, status, n), "a bulk transfer completed");
}

static void DeliverBulk(const UCHAR *data, int n)
{
    CompleteBulk(data, (ULONG)n, RDCUCL_OK);
}

static UCHAR FrameBuf[80000];
static WINUSB_VID_FRAME_HDR *Hdr = (WINUSB_VID_FRAME_HDR *)FrameBuf;

static LONG Get(ULONG last, ULONG size)
{
    WINUSB_VID_GET g;
    g.Id = 0; g.LastSequence = last; g.TimeoutMs = 5000;
    memset(FrameBuf, 0xCC, sizeof(FrameBuf));
    return RdcuVdGetFrame(Inst, &g, FrameBuf, size);
}

static UCHAR Pat[64];

/* ------------------------------------------------------------------ */
/* the tests                                                           */
/* ------------------------------------------------------------------ */
static void TestFormats(void)
{
    WINUSB_CAMERA c;
    CHECK(Setup(0x0100, 0), "formats: the camera attaches");
    if (Inst == NULL) return;
    c = CamOf();
    CHECK(c.NumFormats == 4, "formats: four formats read");
    CHECK(c.UvcMinor == 0x00, "formats: the version's minor byte");
    CHECK(c.Controls == ((1UL << 2) | (1UL << 3)), "formats: the processing unit's controls as selectors");
    CHECK(strcmp(c.Name, "USB Camera 1234:5678") == 0, "formats: the name from the vendor and product");
    CHECK(c.Id == 0 && c.DevIndex == 0, "formats: the id and the device's number are the host's");
    CHECK(c.Format[0].FourCC == WINUSB_FCC_YUY2 && c.Format[0].BitsPerPixel == 16, "formats: uncompressed by its GUID");
    CHECK(c.Format[0].NumFrames == 3, "formats: three frames, the short descriptor ignored");
    CHECK(c.Format[0].Frame[0].Width == 640 && c.Format[0].Frame[0].Height == 480, "formats: a frame's size");
    CHECK(c.Format[0].Frame[0].MaxFrameSize == 614400UL, "formats: a frame's largest size from the descriptor");
    CHECK(c.Format[0].Frame[0].NumIntervals == 3 && c.Format[0].Frame[0].Interval[0] == 333333UL &&
          c.Format[0].Frame[0].Interval[1] == 666666UL && c.Format[0].Frame[0].Interval[2] == 1000000UL,
          "formats: a discrete interval list sorted, shortest first");
    CHECK(c.Format[0].Frame[1].NumIntervals == 3 && c.Format[0].Frame[1].Interval[0] == 333333UL &&
          c.Format[0].Frame[1].Interval[1] == 666666UL && c.Format[0].Frame[1].Interval[2] == 2000000UL,
          "formats: a continuous range as minimum, default and maximum");
    CHECK(c.Format[1].FourCC == WINUSB_FCC_MJPG && c.Format[1].BitsPerPixel == 0 && c.Format[1].NumFrames == 2,
          "formats: MJPEG");
    CHECK(c.Format[1].Frame[0].Width == 1280 && c.Format[1].Frame[1].Width == 8, "formats: MJPEG frames");
    CHECK(c.Format[2].FourCC == WINUSB_FOURCC('H', '2', '6', '4') && c.Format[2].BitsPerPixel == 0,
          "formats: frame based, its GUID's four characters");
    CHECK(c.Format[2].Frame[0].MaxFrameSize == 640UL * 360 * 2, "formats: a frame based frame's size is two bytes a pixel");
    CHECK(c.Format[3].FourCC == WINUSB_FCC_MJPG, "formats: a frame based GUID of mjpg is MJPG");
    CHECK(c.Streaming == 0, "formats: not streaming");
    CHECK(PipesOpen() == 0 && FakeLe.Controls == 0, "formats: the attach opens nothing and sends nothing");
    Teardown();

    Begin(0);
    CHECK(Attach(1) == RDCUCL_E_PARAM && Inst == NULL, "formats: the streaming interface is not a camera's control interface");
    Teardown();
    Begin(0);
    FakeLe.IfMask = 1;
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "formats: a streaming interface not given to the core is not taken");
    Teardown();
    Begin(0);
    FakeLe.IfMask = 2;
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "formats: a control interface not given to the core is not taken");
    Teardown();
}

/* Descriptors cut short (WINUSB 1.4-pre read past them): an uncompressed format of 21 bytes,
   whose bits per pixel is its byte 21; an MJPEG format of 3 bytes, whose index is its byte 3;
   a processing unit of 8 bytes whose bControlSize says 3. Each is refused or read only as far
   as it goes; the bytes after each are set so that a read past it would show. */
static void TestShort(void)
{
    static const ULONG iv[1] = { 333333UL };
    WINUSB_CAMERA c;
    int headerAt;
    Begin(1);
    CfgLen = 0;
    memset(Cfg, 0, sizeof(Cfg));
    P8(9); P8(2); P16(0); P8(2); P8(1); P8(0); P8(0x80); P8(50);
    P8(9); P8(4); P8(0); P8(0); P8(0); P8(0x0E); P8(1); P8(0); P8(0);
    P8(13); P8(0x24); P8(1); P16(0x0100); P16(0); P32(30000000UL); P8(1); P8(1);
    P8(8); P8(0x24); P8(5); P8(2); P8(1); P16(0); P8(3);                    /* bControlSize 3, no bitmap */
    P8(9); P8(4); P8(1); P8(0); P8(1); P8(0x0E); P8(2); P8(0); P8(0);       /* read past: 0x09 0x04 0x01 */
    headerAt = CfgLen;
    P8(13); P8(0x24); P8(1); P8(3); P16(0); P8(0x82); P8(0); P8(0); P8(0); P8(0); P8(0); P8(0);
    P8(21); P8(0x24); P8(4); P8(1); P8(1); Guid("YUY2");            /* 21 bytes: no bits per pixel */
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, iv);
    P8(3); P8(0x24); P8(6);                                                 /* 3 bytes */
    P8(11); P8(0x24); P8(6); P8(2); P8(1); P8(1); P8(1); P8(0); P8(0); P8(0); P8(0);
    Frame(7, 1, 8, 8, 0UL, 333333UL, 1, iv);
    Cfg[headerAt + 4] = (UCHAR)(CfgLen - headerAt); Cfg[headerAt + 5] = (UCHAR)((CfgLen - headerAt) >> 8);
    P8(7); P8(5); P8(0x82); P8(0x02); P16(512); P8(0);
    Cfg[2] = (UCHAR)CfgLen; Cfg[3] = (UCHAR)(CfgLen >> 8);
    FakeLe.ConfigLength = (ULONG)CfgLen;
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "short: the camera attaches");
    if (Inst == NULL) return;
    c = CamOf();
    CHECK(c.NumFormats == 1 && c.Format[0].FourCC == WINUSB_FCC_MJPG && c.Format[0].NumFrames == 1,
          "short: only the whole MJPEG format read, the cut ones refused");
    CHECK(c.Controls == 0, "short: no control read past the processing unit");
    Teardown();
}

/* A descriptor whose bLength runs past the configuration's end is not read: the walk ends at it, as
   RdcuClUtNextDesc (src/common/rdcuclut.c) refuses the step to it. The bytes after the end are set so
   that a read past it would show: a processing unit that claims 20
   bytes and has 8, at the end of the control interface; a format that claims 27 and has 5, at the end
   of the streaming interface. */
static void TestOverrun(void)
{
    static const ULONG iv[1] = { 333333UL };
    WINUSB_CAMERA c;
    int headerAt;

    Begin(1);
    CfgLen = 0;
    memset(Cfg, 0, sizeof(Cfg));
    P8(9); P8(2); P16(0); P8(2); P8(1); P8(0); P8(0x80); P8(50);
    P8(9); P8(4); P8(1); P8(0); P8(1); P8(0x0E); P8(2); P8(0); P8(0);       /* the streaming interface first */
    P8(7); P8(5); P8(0x82); P8(0x02); P16(512); P8(0);
    headerAt = CfgLen;
    P8(13); P8(0x24); P8(1); P8(1); P16(0); P8(0x82); P8(0); P8(0); P8(0); P8(0); P8(0); P8(0);
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, iv);
    Cfg[headerAt + 4] = (UCHAR)(CfgLen - headerAt); Cfg[headerAt + 5] = (UCHAR)((CfgLen - headerAt) >> 8);
    P8(9); P8(4); P8(0); P8(0); P8(0); P8(0x0E); P8(1); P8(0); P8(0);       /* the control interface last */
    P8(13); P8(0x24); P8(1); P16(0x0100); P16(0); P32(30000000UL); P8(1); P8(1);
    P8(20); P8(0x24); P8(5); P8(2); P8(1); P16(0); P8(3);                   /* claims 20 bytes, has 8 */
    memset(Cfg + CfgLen, 0x07, 64);
    Cfg[2] = (UCHAR)CfgLen; Cfg[3] = (UCHAR)(CfgLen >> 8);
    FakeLe.ConfigLength = (ULONG)CfgLen;
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "overrun: the camera attaches");
    if (Inst == NULL) return;
    c = CamOf();
    CHECK(c.NumFormats == 1 && c.Controls == 0, "overrun: a processing unit that runs past the end is not read, no control");
    Teardown();

    Begin(1);
    CfgLen = 0;
    memset(Cfg, 0, sizeof(Cfg));
    P8(9); P8(2); P16(0); P8(2); P8(1); P8(0); P8(0x80); P8(50);
    P8(9); P8(4); P8(0); P8(0); P8(0); P8(0x0E); P8(1); P8(0); P8(0);
    P8(13); P8(0x24); P8(1); P16(0x0100); P16(0); P32(30000000UL); P8(1); P8(1);
    P8(9); P8(4); P8(1); P8(0); P8(1); P8(0x0E); P8(2); P8(0); P8(0);
    P8(7); P8(5); P8(0x82); P8(0x02); P16(512); P8(0);
    headerAt = CfgLen;
    P8(13); P8(0x24); P8(1); P8(2); P16(0); P8(0x82); P8(0); P8(0); P8(0); P8(0); P8(0); P8(0);
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, iv);
    P8(27); P8(0x24); P8(4); P8(2); P8(1);                                  /* claims 27 bytes, has 5 */
    Cfg[headerAt + 4] = (UCHAR)(CfgLen - headerAt); Cfg[headerAt + 5] = (UCHAR)((CfgLen - headerAt) >> 8);
    memset(Cfg + CfgLen, 0x07, 64);
    Cfg[2] = (UCHAR)CfgLen; Cfg[3] = (UCHAR)(CfgLen >> 8);
    FakeLe.ConfigLength = (ULONG)CfgLen;
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "overrun: the second camera attaches");
    if (Inst == NULL) return;
    c = CamOf();
    CHECK(c.NumFormats == 1, "overrun: a format that runs past the end is not taken");
    Teardown();
}

static void TestProbe(void)
{
    char s[200];
    WINUSB_VID_STATUS st;
    RDCUCL_STATUS r;
    int i;

    Setup(0x0100, 0);
    r = Start(0, 2, 0, &st);
    Seq(s);
    CHECK(r == RDCUCL_OK, "probe: UVC 1.0 starts");
    CHECK(strcmp(s, "87/100/26 01/100/26 81/100/26 01/200/26 ") == 0, "probe: UVC 1.0: GET_DEF, SET_CUR, GET_CUR, commit, all 26 bytes");
    CHECK(AllToVs(), "probe: every request goes to the streaming interface");
    CHECK(Log[1].Data[0] == 1 && Log[1].Data[1] == 0, "probe: the hint is the frame interval");
    CHECK(Log[1].Data[2] == 1 && Log[1].Data[3] == 3, "probe: the format and frame indexes");
    CHECK(G32(Log[1].Data + 4) == 333333UL, "probe: the fastest interval when none is asked");
    for (i = 8; i < 26 && Log[1].Data[i] == 0xA5; i++) { }
    CHECK(i == 26, "probe: the camera's own defaults are what the request starts from");
    CHECK(st.Width == 4 && st.Height == 2 && st.FourCC == WINUSB_FCC_YUY2, "probe: the status names what runs");
    Teardown();

    Setup(0x0150, 0);
    Cam.SetMax = 26;
    r = Start(0, 2, 0, &st);
    Seq(s);
    CHECK(r == RDCUCL_OK && AllToVs(), "probe: a 1.5 camera that takes 26 bytes starts, every request to the streaming interface");
    CHECK(strcmp(s, "87/100/48 01/100/48 01/100/34 01/100/26 81/100/26 01/200/26 ") == 0,
          "probe: 48, 34 and 26 bytes in turn, then GET_CUR and the commit at the length taken");
    Teardown();

    Setup(0x0110, 0);
    Cam.SetMax = 34;
    r = Start(0, 2, 0, &st);
    Seq(s);
    CHECK(r == RDCUCL_OK && strcmp(s, "87/100/34 01/100/34 81/100/34 01/200/34 ") == 0,
          "probe: a 1.1 camera is never sent 48 bytes");
    Teardown();

    Setup(0x0150, 0);
    Cam.SetMax = 34;
    r = Start(0, 2, 0, &st);
    Seq(s);
    CHECK(r == RDCUCL_OK && strcmp(s, "87/100/48 01/100/48 01/100/34 81/100/34 01/200/34 ") == 0,
          "probe: a 1.5 camera that takes 34 bytes is not sent 26");
    Teardown();

    Setup(0x0150, 0);
    Cam.SetMax = 0;
    r = Start(0, 2, 0, &st);
    Seq(s);
    CHECK(r == RDCUCL_E_TIMEOUT, "probe: a camera that takes no length fails with the answer to its last try (26 bytes)");
    CHECK(strcmp(s, "87/100/48 01/100/48 01/100/34 01/100/26 ") == 0, "probe: all three lengths tried, nothing after");
    CHECK(AltSelected() == 0 && PipesOpen() == 0 && FakeLe.Generation == 0, "probe: nothing selected or submitted after a refused probe");
    CHECK(CamOf().Streaming == 0, "probe: not streaming after a refused probe");
    Teardown();

    Setup(0x0100, 0);
    Cam.CommitFail = 1;
    r = Start(0, 2, 0, &st);
    CHECK(r == RDCUCL_E_STALL && AltSelected() == 0 && FakeLe.Generation == 0, "probe: a refused commit starts nothing");
    Teardown();

    Setup(0x0100, 0);
    Cam.DefFail = 1;
    r = Start(0, 2, 0, &st);
    Seq(s);
    CHECK(r == RDCUCL_OK && strncmp(s, "87/100/26 01/100/26 ", 20) == 0, "probe: a refused GET_DEF does not stop the probe");
    for (i = 8; i < 26 && Log[1].Data[i] == 0; i++) { }
    CHECK(i == 26, "probe: a refused GET_DEF leaves the structure zero, not what the camera wrote");
    CHECK(Log[1].Data[2] == 1 && Log[1].Data[3] == 3 && G32(Log[1].Data + 4) == 333333UL, "probe: and the request is set after it");
    Teardown();

    Setup(0x0100, 0);
    r = Start(0, 1, 666666UL, &st);
    CHECK(r == RDCUCL_OK && G32(Log[1].Data + 4) == 666666UL && st.Interval == 666666UL, "probe: the interval asked for");
    Teardown();

    Setup(0x0100, 0);
    Cam.ChooseFmt = 2; Cam.ChooseFrame = 1;
    r = Start(0, 2, 0, &st);
    CHECK(r == RDCUCL_OK && st.FourCC == WINUSB_FCC_MJPG && st.Width == 1280 && st.Height == 720,
          "probe: a format the camera chose is taken as it is, with its size");
    Teardown();

    Setup(0x0100, 0);
    CHECK(Start(9, 0, 0, &st) == RDCUCL_E_PARAM, "probe: a format that is not there");
    CHECK(Start(0, 9, 0, &st) == RDCUCL_E_PARAM, "probe: a frame that is not there");
    CHECK(NLog == 0, "probe: no request sent for either");
    Teardown();
}

static void TestAlternate(void)
{
    WINUSB_VID_STATUS st;
    RDCUCL_STATUS r;
    RDCUCL_PIPE *p;
    RDCUCL_XFER *x;
    ULONG i, ok;

    Setup(0x0100, 0);
    Cam.MaxFrame = 614400UL; Cam.Payload = 64UL;
    r = Start(0, 0, 0, &st);
    p = PipeOf(0x81);
    CHECK(r == RDCUCL_OK && AltSelected() == 1, "alternate: payload 64 takes the 128 byte setting");
    CHECK(p != NULL && p->Endpoint != NULL && G16(p->Endpoint + 4) == 128, "alternate: its endpoint opened");
    CHECK(p != NULL && p->Caps.Transfers == 6 && p->Caps.MaxPackets == 32 && p->Caps.MaxLength == 32UL * 128 && p->Caps.Interval == 0,
          "alternate: the pipe stated with six transfers of 32 packets of that size");
    CHECK(Queued() == 6, "alternate: six transfers given");
    x = Head();
    ok = x != NULL && x->PacketCount == 32 && x->Length == 32UL * 128 && x->Packets != NULL;
    for (i = 0; ok && i < 32; i++) ok = x->Packets[i].Offset == i * 128 && x->Packets[i].Length == 128;
    CHECK(ok, "alternate: 32 packets back to back, one a service interval");
    CHECK(x != NULL && (x->Flags & RDCUCL_XF_ISO_ASAP) != 0 && FakeLe.LastStartFrame == 0xFFFFFFFFUL,
          "alternate: each transfer as soon as the layer below can, no frame asked");
    CHECK(CamOf().Streaming == 1, "alternate: streaming");
    Cam.Payload = 128UL;
    r = Start(0, 0, 0, &st);
    CHECK(r == RDCUCL_OK && AltSelected() == 1, "alternate: a payload of exactly a setting's size takes it");
    Cam.Payload = 500UL;
    r = Start(0, 0, 0, &st);
    CHECK(r == RDCUCL_OK && AltSelected() == 2, "alternate: payload 500 takes the 512 byte setting");
    Cam.Payload = 800UL;
    r = Start(0, 0, 0, &st);
    CHECK(r == RDCUCL_OK && AltSelected() == 3 && Head() != NULL && Head()->Length == 32UL * 3072, "alternate: payload 800 takes the 3 * 1024 byte setting");
    Cam.Payload = 5000UL;
    r = Start(0, 0, 0, &st);
    CHECK(r == RDCUCL_OK && AltSelected() == 3 && PipesOpen() == 1, "alternate: a payload larger than any setting takes the largest, one pipe open");
    r = RdcuVdStop(Inst);
    CHECK(r == RDCUCL_OK && CamOf().Streaming == 0 && PipesOpen() == 0, "alternate: a stop closes the pipe");
    CHECK(AltSelected() == 0, "alternate: the stop goes back to setting 0");
    CHECK(Get(0, 4000) == RDCUCL_E_PARAM, "alternate: nothing to read from a camera that does not stream");
    Teardown();

    /* the layer below's largest transfer: fewer packets */
    Setup(0x0100, 0);
    FakeLe.MaxTransfer = 4096;
    Cam.Payload = 500UL;
    r = Start(0, 0, 0, &st);
    p = PipeOf(0x81);
    CHECK(r == RDCUCL_OK && p != NULL && p->Caps.MaxPackets == 8 && p->Caps.MaxLength == 4096 && Head() != NULL &&
          Head()->PacketCount == 8, "alternate: 8 packets of 512 bytes where the layer below takes 4096 bytes at most");
    Teardown();

    /* a layer below with no isochronous route */
    Setup(0x0100, 0);
    FakeLe.RefuseNext = RDCUCL_E_NOT_SUPPLIED;
    r = Start(0, 0, 0, &st);
    CHECK(r == RDCUCL_E_NOT_SUPPLIED && PipesOpen() == 0 && AltSelected() == 0 && CamOf().Streaming == 0,
          "alternate: a transfer refused at the start ends it, everything closed");
    Teardown();

    Setup(0x0100, 1);
    FakeLe.MaxTransfer = 16;
    Cam.MaxFrame = 0UL; Cam.Payload = 32UL;
    r = Start(1, 1, 0, &st);
    p = PipeOf(0x82);
    CHECK(r == RDCUCL_OK && AltSelected() == 0 && p != NULL && G16(p->Endpoint + 4) == 512, "alternate: a camera with a bulk endpoint streams from it");
    CHECK(p != NULL && p->Caps.Transfers == 6 && p->Caps.MaxPackets == 0 && p->Caps.MaxLength == 16,
          "alternate: the bulk pipe stated with six transfers no longer than the layer below's");
    CHECK(Queued() == 6 && Head() != NULL && Head()->PacketCount == 0 && Head()->Length == 16 &&
          (Head()->Flags & RDCUCL_XF_SHORT_OK) != 0, "alternate: six bulk transfers given, a short one no error");
    Teardown();
}

static void TestFrames(void)
{
    WINUSB_VID_STATUS st;
    ULONG seq;
    LONG n;
    int i;

    for (i = 0; i < 64; i++) Pat[i] = (UCHAR)(i + 1);
    Setup(0x0100, 0);
    Cam.MaxFrame = 16UL; Cam.Payload = 64UL;
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "frames: start");
    CHECK(Get(0, 4000) == 0, "frames: no frame before any payload");

    Pay(0, 0, 0, 0, Pat, 8);
    Pay(1, 0, 1, 0, Pat + 8, 8);
    DeliverIso(2);
    CHECK(Readies == 1, "frames: the host told of the frame");
    CHECK(Queued() == 6, "frames: the transfer given again from its completion");
    n = Get(0, 4000);
    CHECK(n == (LONG)(sizeof(WINUSB_VID_FRAME_HDR) + 16), "frames: a whole frame is read with its header");
    CHECK(Hdr->Sequence == 1 && Hdr->Bytes == 16 && Hdr->Flags == 0, "frames: sequence 1, 16 bytes, no flags");
    CHECK(Hdr->FourCC == WINUSB_FCC_YUY2 && Hdr->Width == 4 && Hdr->Height == 2, "frames: the header names the format");
    CHECK(memcmp(FrameBuf + sizeof(*Hdr), Pat, 16) == 0, "frames: the image bytes are the payloads' data without their headers");
    seq = Hdr->Sequence;
    CHECK(Get(seq, 4000) == 0, "frames: no frame newer than the one read");

    Pay(0, 1, 0, 0, Pat, 8);
    Pay(1, 1, 1, 1, Pat + 8, 8);
    DeliverIso(2);
    n = Get(seq, 4000);
    CHECK(n > 0 && Hdr->Sequence == seq + 1 && Hdr->Bytes == 16 && (Hdr->Flags & 1), "frames: the header's error bit flags the frame");
    seq = Hdr->Sequence;

    Pay(0, 0, 1, 0, Pat, 8);
    DeliverIso(1);
    n = Get(seq, 4000);
    CHECK(n > 0 && Hdr->Bytes == 8 && (Hdr->Flags & 1), "frames: a short frame is flagged");
    seq = Hdr->Sequence;

    Pay(0, 1, 0, 0, Pat, 8);
    Lost(1);
    Pay(2, 1, 1, 0, Pat + 8, 8);
    DeliverIso(3);
    n = Get(seq, 4000);
    CHECK(n > 0 && Hdr->Bytes == 16 && (Hdr->Flags & 1), "frames: a lost packet flags the frame");
    seq = Hdr->Sequence;

    Pay(0, 0, 0, 0, Pat, 16);
    DeliverIso(1);
    CHECK(Get(seq, 4000) == 0, "frames: no end bit and no new frame id, no frame yet");
    Pay(0, 1, 1, 0, Pat + 16, 16);
    DeliverIso(1);
    n = Get(seq, 4000);
    CHECK(n > 0 && Hdr->Sequence == seq + 2 && Hdr->Bytes == 16 && Hdr->Flags == 0 &&
          memcmp(FrameBuf + sizeof(*Hdr), Pat + 16, 16) == 0,
          "frames: a new frame id ended the frame before it, and the end bit this one");
    seq = Hdr->Sequence;

    Pay(0, 0, 1, 0, Pat, 16);
    DeliverIso(1);
    Pay(0, 1, 1, 0, Pat + 16, 16);
    DeliverIso(1);
    n = Get(seq, 4000);
    CHECK(n > 0 && Hdr->Sequence == seq + 2 && memcmp(FrameBuf + sizeof(*Hdr), Pat + 16, 16) == 0, "frames: the newest frame is the one given");
    seq = Hdr->Sequence;

    Pay(0, 0, 1, 0, Pat, 16);
    DeliverIso(1);
    n = Get(seq, (ULONG)(sizeof(WINUSB_VID_FRAME_HDR) + 8));
    CHECK(n == (LONG)(sizeof(WINUSB_VID_FRAME_HDR) + 8) && Hdr->Bytes == 8 && (Hdr->Flags & 2), "frames: a read cut short is flagged");
    CHECK(Readies == 9, "frames: the host told of every frame, once each");

    /* a frame larger than its buffer, of a format with no size to hold it to (MJPEG, 8 by 8: the
       buffer is 65536 + 16 + 4096 bytes), cut at the last whole packet that fits and flagged */
    Cam.MaxFrame = 0UL;
    CHECK(Start(1, 1, 0, &st) == RDCUCL_OK, "frames: start of an MJPEG stream");
    for (i = 0; i < 32; i++) {
        int k;
        Pk[i].Data[0] = 2; Pk[i].Data[1] = 0;
        for (k = 0; k < 126; k++) Pk[i].Data[2 + k] = (UCHAR)i;
        Pk[i].Len = 128; Pk[i].Status = RDCUCL_OK;
    }
    for (i = 0; i < 18; i++) DeliverIso(32);
    Pk[0].Data[1] = 2;
    DeliverIso(1);
    n = Get(0, 80000);
    CHECK(n > 0 && Hdr->Bytes == 552UL * 126 && (Hdr->Flags & 1), "frames: a frame larger than the buffer is cut and flagged");
    CHECK(Hdr->FourCC == WINUSB_FCC_MJPG && Hdr->Width == 8, "frames: the MJPEG stream's header");
    CHECK(RdcuVdStop(Inst) == RDCUCL_OK, "frames: stop");
    CHECK(Get(0, 4000) == RDCUCL_E_PARAM, "frames: nothing to read from a camera that does not stream");
    Teardown();

    /* a bulk payload that spans two transfers: the end bit counts at its last byte */
    Setup(0x0100, 1);
    FakeLe.MaxTransfer = 16;
    Cam.MaxFrame = 0UL; Cam.Payload = 32UL;
    CHECK(Start(1, 1, 0, &st) == RDCUCL_OK, "bulk: start");
    {
        UCHAR t[16];
        t[0] = 2; t[1] = 0x02;
        memcpy(t + 2, Pat, 14);
        DeliverBulk(t, 16);
        CHECK(Get(0, 4000) == 0, "bulk: the end bit of a payload that goes on is held back");
        DeliverBulk(Pat + 14, 16);
        n = Get(0, 4000);
        CHECK(n == (LONG)(sizeof(WINUSB_VID_FRAME_HDR) + 30) && Hdr->Bytes == 30 && Hdr->Flags == 0, "bulk: the frame ends with the payload's last transfer");
        CHECK(memcmp(FrameBuf + sizeof(*Hdr), Pat, 14) == 0 && memcmp(FrameBuf + sizeof(*Hdr) + 14, Pat + 14, 16) == 0,
              "bulk: its data is both transfers' without the second's header");
        seq = Hdr->Sequence;
        t[0] = 2; t[1] = 0x03;
        memcpy(t + 2, Pat, 10);
        DeliverBulk(t, 12);
        n = Get(seq, 4000);
        CHECK(n > 0 && Hdr->Bytes == 10 && Hdr->Sequence == seq + 1 && Hdr->Flags == 0, "bulk: a short transfer is a whole payload");
        CHECK(Queued() == 6, "bulk: every transfer given again");
    }
    Teardown();
}

/* The MJPEG format has no fixed image size to expose missing bytes. */
static int StartLossBulk(ULONG payload, ULONG limit)
{
    WINUSB_VID_STATUS st;
    RDCUVD_HOSTCFG cfg;
    int ok = Setup(0x0100, 1);
    memset(&cfg, 0, sizeof(cfg));
    cfg.Pieces = 1;
    ok = ok && RdcuVdSetHost(Inst, &cfg) == RDCUCL_OK;
    Cam.MaxFrame = 0;
    Cam.Payload = payload;
    FakeLe.MaxTransfer = limit;
    ok = ok && Start(1, 1, 0, &st) == RDCUCL_OK && Head() != NULL &&
         Head()->Length == limit && G16(PipeOf(0x82)->Endpoint + 4) == 512;
    CHECK(ok, "loss: MJPEG bulk stream with 512-byte packets and the requested transfer limit");
    return ok;
}

static void BulkImage(int fid, int eof, const UCHAR *image, int n)
{
    Pay(0, fid, eof, 0, image, n);
    CompleteBulk(Pk[0].Data, Pk[0].Len, RDCUCL_OK);
}

static ULONG ReadLossFrame(ULONG last, int bad, const UCHAR *image, ULONG bytes, const char *what)
{
    LONG n = Get(last, sizeof(FrameBuf));
    CHECK(n == (LONG)(sizeof(*Hdr) + bytes) && Hdr->Bytes == bytes &&
          Hdr->Flags == (ULONG)bad &&
          memcmp(FrameBuf + sizeof(*Hdr), image, bytes) == 0, what);
    return n > 0 ? Hdr->Sequence : last;
}

ULONG RdcuVdTestErrors(RDCUCL_INST *u);

static const UCHAR LossJpeg[] = { 0xFF, 0xD8, 0x42, 0xFF, 0xD9 };

static void ReadLossPiece(const UCHAR *image, ULONG bytes, const char *what)
{
    WINUSB_VID_FRAME_HDR h;
    UCHAR out[1042];
    CHECK(RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == (LONG)bytes &&
          h.Bytes == bytes && h.Flags == 0 && memcmp(out, image, bytes) == 0, what);
}

static void RestartAfterBulkLoss(void)
{
    Work();
    CHECK(FakeLe.PipeResets == 1 && Queued() == 6, "bulk loss: Work clears the halt and restarts");
}

static void TestBulkMiddleLoss(RDCUCL_STATUS status)
{
    if (StartLossBulk(64, 64)) {
        BulkImage(0, 0, LossJpeg, 3);
        CompleteBulk(NULL, 0, status);
        CHECK(RdcuVdTestErrors(Inst) == 1 && Readies == 0, "bulk loss: damaged frame counted and withheld");
        RestartAfterBulkLoss();
        BulkImage(0, 0, LossJpeg + 3, 2);
        BulkImage(0, 1, LossJpeg, sizeof(LossJpeg));
        CHECK(Readies == 0, "bulk loss: short boundary and first FID are withheld");
        BulkImage(1, 1, LossJpeg, sizeof(LossJpeg));
        ReadLossPiece(LossJpeg, sizeof(LossJpeg), "bulk loss: next whole frame clean");
        CHECK(Queued() == 6, "bulk loss: the transfers are still resubmitted");
    }
    Teardown();
}

/* A camera payload emitted a packet at a time. A failed request can stop
   after fewer packets than it asked for, without consuming the rest. */
typedef struct _BULK_PAYLOAD {
    UCHAR Data[3 * 1024 + 18];
    ULONG Length, Cursor;
} BULK_PAYLOAD;

static void CameraBulk(BULK_PAYLOAD *payload, ULONG packets, RDCUCL_STATUS status)
{
    ULONG start = payload->Cursor, size = Head()->Length;
    while (packets && payload->Cursor < payload->Length && payload->Cursor - start < size) {
        ULONG n = payload->Length - payload->Cursor;
        if (n > 512) n = 512;
        payload->Cursor += n;
        packets--;
    }
    CompleteBulk(payload->Data + start, payload->Cursor - start, status);
}

static void TestBulkSplitLoss(int failed, int partial)
{
    BULK_PAYLOAD payload;
    int i;
    if (StartLossBulk(sizeof(payload.Data), 1024)) {
        memset(payload.Data, 0x5A, sizeof(payload.Data));
        payload.Length = sizeof(payload.Data);
        payload.Cursor = 0;
        payload.Data[0] = 2;
        payload.Data[1] = 0;
        /* Every continuation, including one displaced by a packet, looks
           like the end of the other frame if mistaken for a header. */
        for (i = 512; (ULONG)i < payload.Length; i += 512) {
            payload.Data[i] = 2;
            payload.Data[i + 1] = 3;
        }
        for (i = 0; payload.Cursor < payload.Length; i++) {
            CameraBulk(&payload, i == failed && partial ? 1 : 2,
                       i == failed ? RDCUCL_E_IO : RDCUCL_OK);
CHECK(Readies == 0, "split loss: no continuation published as a frame");
            if (i == failed) {
                CHECK(RdcuVdTestErrors(Inst) == 1, "split loss: interrupted payload counted");
                RestartAfterBulkLoss();
            }
        }
        if (failed == 3) BulkImage(0, 0, Pat, 8);
        BulkImage(0, 1, LossJpeg, sizeof(LossJpeg));
        CHECK(Readies == 0, "split loss: unfinished MJPEG frame withheld");
        BulkImage(1, 1, LossJpeg, sizeof(LossJpeg));
        ReadLossPiece(LossJpeg, sizeof(LossJpeg), "split loss: a later camera frame arrives whole and clean");

    }
    Teardown();
}

static void TestBulkShortCompletion(ULONG bytes)
{
    UCHAR data[1024];
    memset(data, 0xA5, sizeof(data));
    data[0] = 2; data[1] = 2;
    if (StartLossBulk(sizeof(data), sizeof(data))) {
        CompleteBulk(NULL, 0, RDCUCL_E_IO);
        RestartAfterBulkLoss();
        CompleteBulk(data, bytes, RDCUCL_OK);
        CHECK(Readies == 0, "skip: the short completion proves the boundary and is discarded");
        BulkImage(0, 1, LossJpeg, sizeof(LossJpeg));
        CHECK(Readies == 0, "skip: the first FID after the boundary is withheld");
        BulkImage(1, 1, LossJpeg, sizeof(LossJpeg));
        ReadLossPiece(LossJpeg, sizeof(LossJpeg), "skip: the following frame is clean");
    }
    Teardown();
}

static void TestBulkSkipUnaligned(void)
{
    BULK_PAYLOAD payload;
    UCHAR data[1024];
    int i;
    if (StartLossBulk(sizeof(data), sizeof(data))) {
        memset(payload.Data, 0xA5, sizeof(payload.Data));
        payload.Length = sizeof(data);
        payload.Cursor = 0;
        payload.Data[0] = 2; payload.Data[1] = 2;
        payload.Data[512] = 3; payload.Data[513] = 2;
        CameraBulk(&payload, 1, RDCUCL_E_IO);
        CHECK(payload.Cursor == 512, "unaligned skip: the failed transfer consumed one packet");
        RestartAfterBulkLoss();
        memcpy(data, payload.Data + 512, 512);
        memcpy(data + 512, payload.Data, 512);
        for (i = 0; i <= (65536 + 16 + 4096 + 1023) / 1024; i++) {
            data[1] = (UCHAR)(2 | (i & 1));
            data[513] = data[1] ^ 1;
            DeliverBulk(data, sizeof(data));
        }
        CHECK(Readies == 0, "unaligned skip: crossing a frame buffer does not prove alignment");
        DeliverBulk(data, 18);
        BulkImage(0, 1, LossJpeg, sizeof(LossJpeg));
        CHECK(Readies == 0, "unaligned skip: short end proves position but does not prove the first frame");
        BulkImage(1, 1, LossJpeg, sizeof(LossJpeg));
        ReadLossPiece(LossJpeg, sizeof(LossJpeg), "unaligned skip: clean delivery after proof");
    }
    Teardown();
}

static void *BulkSubmitStack;

static void HoldBulkSubmit(RDCUCL_XFER *xfer)
{
    (void)xfer;
    ClFwLeave(BulkSubmitStack);
}

static void RetryBulkSubmit(void *context)
{
    (void)context;
    Work();
    ClFwLeave(BulkSubmitStack);
}

static void StallBulkDuringStop(void)
{
    ClFhStallHook = NULL;
    CompleteBulk(NULL, 0, RDCUCL_E_STALL);
    ClFwEnter(BulkSubmitStack);
}

static void TestBulkStallDuringStop(void)
{
    if (StartLossBulk(64, 64)) {
        /* Work retries a refused resubmit. Park it inside the lower edge
           so the stop waits for it with another bulk transfer queued. */
        FakeLe.RefuseNext = RDCUCL_E_REFUSED;
        CompleteBulk(NULL, 0, RDCUCL_OK);
        BulkSubmitStack = ClFwCreate(RetryBulkSubmit, NULL);
        CHECK(BulkSubmitStack != NULL, "bulk stop stall: work stack");
        if (BulkSubmitStack != NULL) {
            FakeLe.SubmitHook = HoldBulkSubmit;
            ClFwEnter(BulkSubmitStack);
            CHECK(FakeLe.SubmitHook == NULL, "bulk stop stall: submit parked");
            ClFhStallHook = StallBulkDuringStop;
            CHECK(RdcuVdStop(Inst) == RDCUCL_OK && PipesOpen() == 0,
                  "bulk stop stall: stop answers done");
            CHECK(ClFhStallHook == NULL && FakeLe.PipeResets == 1,
                  "bulk stop stall: Stop clears the halt before closing");
            ClFhStallHook = NULL;
            FakeLe.SubmitHook = NULL;
            ClFwDestroy(BulkSubmitStack);
        }
    }
    Teardown();
}

static void TestBulkStopReset(void)
{
    WINUSB_VID_STATUS st;
    ULONG resets;
    if (StartLossBulk(64, 64)) {
        CompleteBulk(NULL, 0, RDCUCL_E_STALL);
        CompleteBulk(NULL, 0, RDCUCL_E_IO);
        CHECK(FakeLe.PipeResets == 0, "bulk stop reset: completion does not clear the halt");
        CHECK(RdcuVdStop(Inst) == RDCUCL_OK && PipesOpen() == 0 && FakeLe.PipeResets == 1,
              "bulk stop reset: one reset before the pipe closes");
        resets = FakeLe.PipeResets;
        if (Start(1, 1, 0, &st) == RDCUCL_OK) {
            BulkImage(0, 1, LossJpeg, sizeof(LossJpeg));
            BulkImage(0, 1, LossJpeg, sizeof(LossJpeg));
            BulkImage(1, 1, LossJpeg, sizeof(LossJpeg));
            ReadLossPiece(LossJpeg, sizeof(LossJpeg), "bulk stop reset: restart delivers a clean frame after proof");
            CHECK(RdcuVdStop(Inst) == RDCUCL_OK && PipesOpen() == 0 && FakeLe.PipeResets == resets + 1,
                  "bulk stop reset: each bulk stop clears the halt once");
        } else {
            CHECK(0, "bulk stop reset: restart");
        }
    }
    Teardown();

    if (StartLossBulk(64, 64)) {
        CompleteBulk(NULL, 0, RDCUCL_E_SHORT);
        Work();
        CHECK(FakeLe.PipeResets == 0 && Queued() == 6, "bulk stop reset: a short-transfer error does not restart");
        CHECK(RdcuVdStop(Inst) == RDCUCL_OK && PipesOpen() == 0 && FakeLe.PipeResets == 1,
              "bulk stop reset: the ordinary stop still clears the halt");
    }
    Teardown();

    if (StartLossBulk(64, 64)) {
        CompleteBulk(NULL, 0, RDCUCL_E_STALL);
        FakeLe.PipeResetStatus = RDCUCL_E_IO;
        CHECK(RdcuVdStop(Inst) == RDCUCL_OK && PipesOpen() == 0,
              "bulk stop reset: a refused reset leaves the close and stop answer intact");
        CHECK(FakeLe.PipeResetStatus == RDCUCL_OK && FakeLe.PipeResets == 0,
              "bulk stop reset: the fake refused the reset");
    }
    Teardown();

    if (StartLossBulk(64, 64)) {
        CompleteBulk(NULL, 0, RDCUCL_E_STALL);
        FakeLe.ResetPhase = FAKE_RESET_RESTORE;
        CHECK(RdcuVdStop(Inst) == RDCUCL_E_BUSY && PipesOpen() == 1 && FakeLe.PipeResets == 0,
              "bulk stop reset: the device reset gate refuses reset and close");
        FakeLe.ResetPhase = FAKE_RESET_NONE;
        CHECK(RdcuVdStop(Inst) == RDCUCL_OK && PipesOpen() == 0 && FakeLe.PipeResets == 1,
              "bulk stop reset: after the gate, retry clears the halt once and closes");
    }
    Teardown();
}

static void TestBulkSkipEnds(void)
{
    UCHAR data[1024];
    memset(data, 0xA5, sizeof(data));
    data[0] = 2; data[1] = 2;
    if (StartLossBulk(520, 520)) {
        CompleteBulk(NULL, 0, RDCUCL_E_IO);
        RestartAfterBulkLoss();
        DeliverBulk(data, 520);
        BulkImage(0, 1, LossJpeg, sizeof(LossJpeg));
        CHECK(Readies == 0, "skip: a full request ending short proves position and the first FID is withheld");
        BulkImage(1, 1, LossJpeg, sizeof(LossJpeg));
        ReadLossPiece(LossJpeg, sizeof(LossJpeg), "skip: full request ending short permits clean frames");
    }
    Teardown();

    if (StartLossBulk(sizeof(data), sizeof(data))) {
        int i;
        memcpy(data + 2, LossJpeg, 3);
        memcpy(data + sizeof(data) - 2, LossJpeg + 3, 2);
        CompleteBulk(NULL, 0, RDCUCL_E_IO);
        RestartAfterBulkLoss();
        for (i = 0; i <= (65536 + 16 + 4096 + 1023) / 1024; i++)
            DeliverBulk(data, sizeof(data));
        CHECK(Readies == 0, "skip: same-FID headers beyond the old discard bound are withheld");
        data[1] = 3;
        DeliverBulk(data, sizeof(data));
        ReadLossPiece(data + 2, 1022, "skip: a toggle at the committed spacing proves position without a short packet");
        data[1] = 2;
        DeliverBulk(data, sizeof(data));
        ReadLossPiece(data + 2, 1022, "skip: whole-packet frames remain clean");
    }
    Teardown();
}

static void TestVideoGap(void)
{
    WINUSB_VID_STATUS st;
    ULONG seq;
if (StartLossBulk(64, 64)) {
        BulkImage(0, 0, LossJpeg, 3);
        CompleteBulk(NULL, 0, RDCUCL_E_IO);
        CompleteBulk(NULL, 0, RDCUCL_E_IO);
        CHECK(Readies == 0 && RdcuVdTestErrors(Inst) == 1, "bulk gap: old-pipe failures coalesce");
        RestartAfterBulkLoss();
        BulkImage(1, 0, LossJpeg, 3);
        BulkImage(1, 1, LossJpeg, sizeof(LossJpeg));
        CHECK(Readies == 0, "bulk gap: frame across the gap and first FID after proof withheld");
        BulkImage(0, 1, LossJpeg, sizeof(LossJpeg));
        ReadLossPiece(LossJpeg, sizeof(LossJpeg), "bulk gap: the next frame is clean");
    }
    Teardown();

    Setup(0x0100, 0);
    CHECK(Start(1, 1, 0, &st) == RDCUCL_OK, "iso gap: start MJPEG");
    Pay(0, 0, 0, 0, Pat, 8);
    Lost(1);
    Lost(2);
    Pay(3, 1, 0, 0, Pat + 8, 8);
    DeliverIso(4);
    seq = ReadLossFrame(0, 1, Pat, 8, "iso gap: frame before the toggle flagged");
    Pay(0, 1, 1, 0, Pat + 16, 8);
    DeliverIso(1);
    seq = ReadLossFrame(seq, 1, Pat + 8, 16, "iso gap: frame after the toggle flagged");
    Pay(0, 0, 0, 0, Pat + 24, 8);
    Lost(1);
    Pay(2, 0, 1, 0, Pat + 32, 8);
    DeliverIso(3);
    seq = ReadLossFrame(seq, 1, Pat + 24, 16, "iso gap: a single lost packet flags its frame");
    Pay(0, 1, 1, 0, Pat + 40, 8);
    DeliverIso(1);
    ReadLossFrame(seq, 0, Pat + 40, 8, "iso gap: same-id header after the loss kept the next frame clean");
    CHECK(RdcuVdStop(Inst) == RDCUCL_OK && PipesOpen() == 0 && FakeLe.PipeResets == 0,
          "iso gap: stop closes without a pipe reset");
    Teardown();
}

static void TestBulkLostEnd(void)
{
    BULK_PAYLOAD p;
    WINUSB_VID_STATUS st;
    memset(p.Data, 0xA5, sizeof(p.Data));
    p.Data[0] = 2; p.Data[1] = 2;
    memcpy(p.Data + 2, LossJpeg, 3);
    if (StartLossBulk(1042, 1024)) {
        DeliverBulk(p.Data, 1024);
        CompleteBulk(NULL, 0, RDCUCL_E_IO);
        CHECK(Readies == 0 && RdcuVdTestErrors(Inst) == 1, "lost EOF: failed continuation withholds the frame");
        RestartAfterBulkLoss();
        BulkImage(1, 0, Pat, 8);
        BulkImage(1, 1, LossJpeg, sizeof(LossJpeg));
        p.Data[1] = 0;
        DeliverBulk(p.Data, 1024);
        DeliverBulk(p.Data + 1024, 18);
        CHECK(Readies == 0, "lost EOF: the new payload's continuation cannot take the old EOF");
        BulkImage(0, 1, LossJpeg + 3, 2);
        memcpy(p.Data + 1042, LossJpeg + 3, 2);
        ReadLossPiece(p.Data + 2, 1042, "lost EOF: the new frame ends at its own EOF");
    }
    Teardown();

    if (StartLossBulk(1042, 1024)) {
        p.Data[1] = 0;
        DeliverBulk(p.Data, 1024);
        CompleteBulk(p.Data + 1024, 18, RDCUCL_E_SHORT);
        BulkImage(0, 1, LossJpeg, sizeof(LossJpeg));
        CHECK(Readies == 0 && RdcuVdTestErrors(Inst) == 1 && FakeLe.PipeResets == 0,
              "short error: the next header is taken at once and the damaged FID is withheld");
        BulkImage(1, 1, LossJpeg, sizeof(LossJpeg));
        ReadLossPiece(LossJpeg, sizeof(LossJpeg), "short error: the following frame is clean");

        BulkImage(0, 0, Pat, 8);
        CompleteBulk(NULL, 0, RDCUCL_E_IO);
        CHECK(RdcuVdStop(Inst) == RDCUCL_OK && Start(1, 1, 0, &st) == RDCUCL_OK,
              "loss restart: stop and start");
        BulkImage(0, 0, Pat, 8);
        BulkImage(0, 1, LossJpeg, sizeof(LossJpeg));
        BulkImage(1, 1, LossJpeg, sizeof(LossJpeg));
        ReadLossPiece(LossJpeg, sizeof(LossJpeg), "loss restart: a whole clean frame follows proof");
    }
    Teardown();
}

/* the device reset as the fake lower edge runs it, each step in the core's entry */
static void ResetBegin(PVOID context)
{
    (void)context;
    ClFhEnter(&Host, CLFH_ENT_RESET_BEGIN);
    RdcuVdClass.ResetBegin(Inst);
    ClFhLeave(&Host, CLFH_ENT_RESET_BEGIN);
}

static RDCUCL_STATUS ResetRestore(PVOID context)
{
    RDCUCL_STATUS st;
    (void)context;
    ClFhEnter(&Host, CLFH_ENT_RESET_RESTORE);
    st = RdcuVdClass.ResetRestore(Inst);
    ClFhLeave(&Host, CLFH_ENT_RESET_RESTORE);
    return st;
}

static void ResetEnd(PVOID context, RDCUCL_STATUS result)
{
    (void)context;
    ClFhEnter(&Host, CLFH_ENT_RESET_END);
    RdcuVdClass.ResetEnd(Inst, result);
    ClFhLeave(&Host, CLFH_ENT_RESET_END);
}

static RDCUCL_STATUS DevResetFrom(RDCUCL_HOST *initiator)
{
    RDCUCL_STATUS st = RDCUCL_E_PARAM;
    FakeLe.ResetBegin = ResetBegin;
    FakeLe.ResetRestore = ResetRestore;
    FakeLe.ResetEnd = ResetEnd;
    ClFhEnter(initiator, CLFH_ENT_WORK);
    if (ClFhDevResetBegin(initiator)) {
        st = RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT);
        ClFhDevResetEnd(initiator);
    }
    ClFhLeave(initiator, CLFH_ENT_WORK);
    ClFhSetContext(CLFH_CTX_WORK);
    return st;
}

static RDCUCL_STATUS DevReset(void)
{
    return DevResetFrom(&Host);
}

static void ResetDuringPipeReset(RDCUCL_HOST *host, PVOID context)
{
    RDCUCL_HOST peer;
    (void)context;
    host->WaitHook = NULL;
    FakeLe.OpWait = 0;
    ClFhHostInit(&peer, NULL, 0);
    CHECK(DevResetFrom(&peer) == RDCUCL_OK && FakeLe.DevResets == 1,
          "bulk stop peer reset: device reset ran during the pipe reset wait");
}

static void TestDeviceResetDuringBulkStop(void)
{
    WINUSB_VID_STATUS st;
    if (StartLossBulk(64, 64)) {
        CompleteBulk(NULL, 0, RDCUCL_E_STALL);
        Host.WaitHook = ResetDuringPipeReset;
        FakeLe.OpWait = 1;
        ClFhEnter(&Host, CLFH_ENT_WORK);
        CHECK(RdcuVdStop(Inst) == RDCUCL_OK && PipesOpen() == 0 && CamOf().Streaming == 0,
              "bulk stop peer reset: stop answers done");
        ClFhLeave(&Host, CLFH_ENT_WORK);
        CHECK(!Host.WaitHook && FakeLe.PipeResets == 0,
              "bulk stop peer reset: the invalidated pipe was not reset");
        CHECK(FakeLe.Dev.Selected[1] && AltSelected() == 0 && FakeLe.InvalidPipeCloses == 0,
              "bulk stop peer reset: select alternate 0 by number without a dead handle");
        Host.WaitHook = NULL;
        FakeLe.OpWait = 0;
        CHECK(Start(1, 1, 0, &st) == RDCUCL_OK && CamOf().Streaming && Queued() != 0,
              "bulk stop peer reset: the next start streams");
    }
    Teardown();
}

/* Stop runs on a separate fake-host stack so its stall can let Work finish. */
static void *ScanStopStack;
static int ScanUnlocks, ScanStopDone;
static RDCUCL_STATUS ScanStopStatus;

static void ParkScanStop(void)
{
    ClFwLeave(ScanStopStack);
}

static void StopDuringScan(void *context)
{
    (void)context;
    ScanStopStatus = RdcuVdStop(Inst);
    ScanStopDone = 1;
    ClFwLeave(ScanStopStack);
}

static void RunScanStop(void)
{
    ClFhStallHook = ParkScanStop;
    ClFwEnter(ScanStopStack);
    ClFhStallHook = NULL;
}

static void StopAtScanUnlock(void)
{
    int live;

    if (--ScanUnlocks != 0) return;
    ClFhAfterUnlock = NULL;
    live = ClFhMemLive;
    RunScanStop();
    CHECK(!ScanStopDone, "Work scan: Stop waits before the first resubmit");
    CHECK(ClFhMemLive == live && PipesOpen() == 1, "Work scan: Stop leaves the table and pipe live while waiting");
    /* If Stop returned early, the scan's table may already be gone. */
    if (ScanStopDone) exit(1);
}

static int StartLossBulkDef(ULONG payload, ULONG limit)
{
    WINUSB_VID_STATUS st;
    int ok = Setup(0x0100, 1);
    Cam.MaxFrame = 0;
    Cam.Payload = payload;
    FakeLe.MaxTransfer = limit;
    ok = ok && Start(1, 1, 0, &st) == RDCUCL_OK && Head() != NULL &&
         Head()->Length == limit && G16(PipeOf(0x82)->Endpoint + 4) == 512;
    CHECK(ok, "loss: MJPEG bulk stream with 512-byte packets and the requested transfer limit");
    return ok;
}

static void TestBulkMiddleLossDef(RDCUCL_STATUS status)
{
    ULONG seq;
    if (StartLossBulkDef(64, 64)) {
        BulkImage(0, 0, Pat, 8);
        CompleteBulk(NULL, 0, status);
        BulkImage(0, 0, Pat + 8, 8);                 /* discarded at the short completion */
        BulkImage(0, 1, Pat + 16, 8);
        {
            UCHAR image[16];
            memcpy(image, Pat, 8);
            memcpy(image + 8, Pat + 16, 8);
            seq = ReadLossFrame(0, 1, image, sizeof(image), "bulk loss: damaged frame flagged");
        }
        BulkImage(1, 1, Pat + 24, 8);
        ReadLossFrame(seq, 0, Pat + 24, 8, "bulk loss: next whole frame clean");
        CHECK(Queued() == 6, "bulk loss: the transfers are still resubmitted");
    }
    Teardown();
}

static void TestBulkSplitLossDef(int failed, int partial)
{
    BULK_PAYLOAD payload;
    ULONG seq;
    int i;
    if (StartLossBulkDef(sizeof(payload.Data), 1024)) {
        memset(payload.Data, 0x5A, sizeof(payload.Data));
        payload.Length = sizeof(payload.Data);
        payload.Cursor = 0;
        payload.Data[0] = 2;
        payload.Data[1] = 0;
        /* Every continuation, including one displaced by a packet, looks
           like the end of the other frame if mistaken for a header. */
        for (i = 512; (ULONG)i < payload.Length; i += 512) {
            payload.Data[i] = 2;
            payload.Data[i + 1] = 3;
        }
        for (i = 0; payload.Cursor < payload.Length; i++) {
            CameraBulk(&payload, i == failed && partial ? 1 : 2,
                       i == failed ? RDCUCL_E_IO : RDCUCL_OK);
            CHECK(Get(0, sizeof(FrameBuf)) == 0, "split loss: no continuation published as a frame");
        }
        if (failed == 3) BulkImage(0, 0, Pat, 8);   /* first proved end after the failed tail */
        BulkImage(0, 1, Pat + 8, 8);
        {
            LONG n = Get(0, sizeof(FrameBuf));
            CHECK(n > 0 && (Hdr->Flags & 1), "split loss: unfinished MJPEG frame flagged");
            seq = n > 0 ? Hdr->Sequence : 0;
        }
        BulkImage(1, 1, Pat + 16, 8);
        ReadLossFrame(seq, 0, Pat + 16, 8, "split loss: a later camera frame arrives whole and clean");
    }
    Teardown();
}

static void TestBulkShortCompletionDef(ULONG bytes)
{
    UCHAR data[1024];
    ULONG seq;
    memset(data, 0xA5, sizeof(data));
    data[0] = 2; data[1] = 2;
    if (StartLossBulkDef(sizeof(data), sizeof(data))) {
        CompleteBulk(NULL, 0, RDCUCL_E_IO);
        CompleteBulk(data, bytes, RDCUCL_OK);
        CHECK(Get(0, sizeof(FrameBuf)) == 0, "skip: the short completion is discarded");
        DeliverBulk(data, sizeof(data));
        seq = ReadLossFrame(0, 1, data + 2, 1022, bytes ?
                            "skip: a 512-byte completion ends the discard" :
                            "skip: a zero-byte completion ends the discard");
        data[1] = 3;
        DeliverBulk(data, sizeof(data));
        ReadLossFrame(seq, 0, data + 2, 1022, "skip: the following whole-packet frame is clean");
    }
    Teardown();
}

static void TestBulkSkipUnalignedDef(void)
{
    BULK_PAYLOAD payload;
    UCHAR data[1024];
    ULONG seq;
    int i;
    if (StartLossBulkDef(sizeof(data), sizeof(data))) {
        memset(payload.Data, 0xA5, sizeof(payload.Data));
        payload.Length = sizeof(data);
        payload.Cursor = 0;
        payload.Data[0] = 2; payload.Data[1] = 2;
        payload.Data[512] = 2; payload.Data[513] = 2;
        CameraBulk(&payload, 1, RDCUCL_E_IO);
        CHECK(payload.Cursor == 512, "unaligned skip: the failed transfer consumed one packet");
        /* Each request now takes the tail of one payload and the start of
           the next, with no short packet. The tail mimics a header. */
        memcpy(data, payload.Data + 512, 512);
        memcpy(data + 512, payload.Data, 512);
        for (i = 0; i < (65536 + 16 + 4096 + 1023) / 1024; i++) {
            data[1] = (UCHAR)(2 | (i & 1));
            data[513] = data[1] ^ 1;
            DeliverBulk(data, sizeof(data));
        }
        CHECK(Get(0, sizeof(FrameBuf)) == 0, "unaligned skip: the completion at the bound is discarded");
        /* Frame delivery resumes. The payload starts inside the request,
           so these frames can be damaged regardless of the error flag. */
        DeliverBulk(data, sizeof(data));
        CHECK(Get(0, sizeof(FrameBuf)) > 0, "unaligned skip: frame delivery resumes at the bound");
        seq = Hdr->Sequence;
        data[1] ^= 1;
        data[513] ^= 1;
        DeliverBulk(data, sizeof(data));
        CHECK(Get(seq, sizeof(FrameBuf)) > 0, "unaligned skip: frames continue with no short packet");
    }
    Teardown();
}

static void TestBulkStallDuringStopDef(void)
{
    if (StartLossBulkDef(64, 64)) {
        /* Work retries a refused resubmit. Park it inside the lower edge
           so the stop waits for it with another bulk transfer queued. */
        FakeLe.RefuseNext = RDCUCL_E_REFUSED;
        CompleteBulk(NULL, 0, RDCUCL_OK);
        BulkSubmitStack = ClFwCreate(RetryBulkSubmit, NULL);
        CHECK(BulkSubmitStack != NULL, "bulk stop stall: work stack");
        if (BulkSubmitStack != NULL) {
            FakeLe.SubmitHook = HoldBulkSubmit;
            ClFwEnter(BulkSubmitStack);
            CHECK(FakeLe.SubmitHook == NULL, "bulk stop stall: submit parked");
            ClFhStallHook = StallBulkDuringStop;
            CHECK(RdcuVdStop(Inst) == RDCUCL_OK && PipesOpen() == 0,
                  "bulk stop stall: stop answers done");
            CHECK(ClFhStallHook == NULL && FakeLe.PipeResets == 1,
                  "bulk stop stall: clear the halt from the completion during the stop");
            ClFhStallHook = NULL;
            FakeLe.SubmitHook = NULL;
            ClFwDestroy(BulkSubmitStack);
        }
    }
    Teardown();
}

static void TestBulkStopResetDef(void)
{
    WINUSB_VID_STATUS st;
    ULONG resets;
    if (StartLossBulkDef(64, 64)) {
        CompleteBulk(NULL, 0, RDCUCL_E_STALL);
        CompleteBulk(NULL, 0, RDCUCL_E_IO);
        CHECK(FakeLe.PipeResets == 0, "bulk stop reset: no reset while streaming");
        CHECK(RdcuVdStop(Inst) == RDCUCL_OK && PipesOpen() == 0 && FakeLe.PipeResets == 1,
              "bulk stop reset: one reset before the pipe closes");
        resets = FakeLe.PipeResets;
        if (Start(1, 1, 0, &st) == RDCUCL_OK) {
            BulkImage(1, 1, Pat, 8);
            ReadLossFrame(0, 0, Pat, 8, "bulk stop reset: restart delivers a clean frame");
            CHECK(RdcuVdStop(Inst) == RDCUCL_OK && PipesOpen() == 0 && FakeLe.PipeResets == resets,
                  "bulk stop reset: no new reset without a new failure");
        } else {
            CHECK(0, "bulk stop reset: restart");
        }
    }
    Teardown();

    if (StartLossBulkDef(64, 64)) {
        CompleteBulk(NULL, 0, RDCUCL_E_SHORT);
        CHECK(RdcuVdStop(Inst) == RDCUCL_OK && PipesOpen() == 0 && FakeLe.PipeResets == 0,
              "bulk stop reset: a short-transfer error needs no reset");
    }
    Teardown();

    if (StartLossBulkDef(64, 64)) {
        CompleteBulk(NULL, 0, RDCUCL_E_STALL);
        FakeLe.PipeResetStatus = RDCUCL_E_IO;
        CHECK(RdcuVdStop(Inst) == RDCUCL_OK && PipesOpen() == 0,
              "bulk stop reset: a refused reset leaves the close and stop answer intact");
        CHECK(FakeLe.PipeResetStatus == RDCUCL_OK && FakeLe.PipeResets == 0,
              "bulk stop reset: the fake refused the reset");
    }
    Teardown();

    if (StartLossBulkDef(64, 64)) {
        CompleteBulk(NULL, 0, RDCUCL_E_STALL);
        FakeLe.ResetPhase = FAKE_RESET_RESTORE;
        CHECK(RdcuVdStop(Inst) == RDCUCL_E_BUSY && PipesOpen() == 1 && FakeLe.PipeResets == 0,
              "bulk stop reset: the device reset gate refuses reset and close");
        FakeLe.ResetPhase = FAKE_RESET_NONE;
        CHECK(RdcuVdStop(Inst) == RDCUCL_OK && PipesOpen() == 0 && FakeLe.PipeResets == 0,
              "bulk stop reset: after the gate, close without a second reset attempt");
    }
    Teardown();
}

static void TestBulkSkipEndsDef(void)
{
    UCHAR data[1024];
    ULONG seq;
    int i;
    memset(data, 0xA5, sizeof(data));
    data[0] = 2; data[1] = 2;
    if (StartLossBulkDef(520, 520)) {
        CompleteBulk(NULL, 0, RDCUCL_E_IO);
        data[1] = 3;
        DeliverBulk(data, 520);                     /* full request with a short packet */
        CHECK(Get(0, sizeof(FrameBuf)) == 0, "skip: the full completion ending at a short packet is discarded");
        data[1] = 2;
        DeliverBulk(data, 520);
        seq = ReadLossFrame(0, 1, data + 2, 518, "skip: the next full request is parsed");
        data[1] = 3;
        DeliverBulk(data, 520);
        ReadLossFrame(seq, 0, data + 2, 518, "skip: full requests give clean frames again");
    }
    Teardown();

    if (StartLossBulkDef(sizeof(data), sizeof(data))) {
        CompleteBulk(NULL, 0, RDCUCL_E_IO);
        /* The 8x8 MJPEG buffer is 65536 + 16 + 4096 bytes. */
        for (i = 0; i < (65536 + 16 + 4096 + 1023) / 1024; i++) {
            data[1] = (UCHAR)(2 | (i & 1));
            DeliverBulk(data, sizeof(data));
        }
        CHECK(Get(0, sizeof(FrameBuf)) == 0, "skip: the completion reaching the bound is still discarded");
        data[1] = (UCHAR)(2 | (i & 1));
        DeliverBulk(data, sizeof(data));
        seq = ReadLossFrame(0, 1, data + 2, 1022, "skip: frames resume at the bound without a short packet");
        data[1] ^= 1;
        DeliverBulk(data, sizeof(data));
        ReadLossFrame(seq, 0, data + 2, 1022, "skip: whole-packet frames are clean again");
    }
    Teardown();
}

static void TestVideoGapDef(void)
{
    WINUSB_VID_STATUS st;
    ULONG seq;
    if (StartLossBulkDef(64, 64)) {
        BulkImage(0, 0, Pat, 8);
        CompleteBulk(NULL, 0, RDCUCL_E_IO);          /* end of frame 0 */
        CompleteBulk(NULL, 0, RDCUCL_E_IO);          /* start of frame 1 */
        BulkImage(1, 0, Pat + 8, 8);                 /* the skip ends here */
        BulkImage(1, 0, Pat + 16, 8);
        seq = ReadLossFrame(0, 1, Pat, 8, "bulk gap: frame before the toggle flagged");
        BulkImage(1, 1, Pat + 24, 8);
        seq = ReadLossFrame(seq, 1, Pat + 16, 16, "bulk gap: frame after the toggle flagged");
        BulkImage(0, 1, Pat + 32, 8);
        ReadLossFrame(seq, 0, Pat + 32, 8, "bulk gap: the next frame is clean");
    }
    Teardown();

    Setup(0x0100, 0);
    CHECK(Start(1, 1, 0, &st) == RDCUCL_OK, "iso gap: start MJPEG");
    Pay(0, 0, 0, 0, Pat, 8);
    Lost(1);
    Lost(2);
    Pay(3, 1, 0, 0, Pat + 8, 8);
    DeliverIso(4);
    seq = ReadLossFrame(0, 1, Pat, 8, "iso gap: frame before the toggle flagged");
    Pay(0, 1, 1, 0, Pat + 16, 8);
    DeliverIso(1);
    seq = ReadLossFrame(seq, 1, Pat + 8, 16, "iso gap: frame after the toggle flagged");
    Pay(0, 0, 0, 0, Pat + 24, 8);
    Lost(1);
    Pay(2, 0, 1, 0, Pat + 32, 8);
    DeliverIso(3);
    seq = ReadLossFrame(seq, 1, Pat + 24, 16, "iso gap: a single lost packet flags its frame");
    Pay(0, 1, 1, 0, Pat + 40, 8);
    DeliverIso(1);
    ReadLossFrame(seq, 0, Pat + 40, 8, "iso gap: same-id header after the loss kept the next frame clean");
    CHECK(RdcuVdStop(Inst) == RDCUCL_OK && PipesOpen() == 0 && FakeLe.PipeResets == 0,
          "iso gap: stop closes without a pipe reset");
    Teardown();
}

static void TestBulkLostEndDef(void)
{
    BULK_PAYLOAD p;
    ULONG seq;
    WINUSB_VID_STATUS st;
    memset(p.Data, 0xA5, sizeof(p.Data));
    p.Data[0] = 2; p.Data[1] = 2;
    if (StartLossBulkDef(1042, 1024)) {
        DeliverBulk(p.Data, 1024);                  /* EOF deferred */
        CompleteBulk(NULL, 0, RDCUCL_E_IO);         /* the continuation failed */
        BulkImage(1, 0, Pat, 8);                    /* ends the skip */
        p.Data[1] = 1;
        DeliverBulk(p.Data, 1024);
        seq = ReadLossFrame(0, 1, p.Data + 2, 1022, "lost EOF: the frame ends at the next header's toggle");
        DeliverBulk(p.Data + 1024, 18);
        CHECK(Get(seq, sizeof(FrameBuf)) == 0, "lost EOF: the new payload's continuation cannot take the old EOF");
        BulkImage(1, 1, Pat, 8);
        CHECK(Get(seq, sizeof(FrameBuf)) > 0 && Hdr->Bytes == 1048 && (Hdr->Flags & 1),
              "lost EOF: the new frame ends at its own EOF");
    }
    Teardown();

    if (StartLossBulkDef(1042, 1024)) {
        p.Data[1] = 0;
        DeliverBulk(p.Data, 1024);                  /* payload bytes still owed */
        CompleteBulk(p.Data + 1024, 18, RDCUCL_E_SHORT);
        BulkImage(0, 1, Pat, 8);
        CHECK(Get(0, sizeof(FrameBuf)) > 0 && Hdr->Bytes == 1030 && Hdr->Flags == 1 &&
              memcmp(FrameBuf + sizeof(*Hdr) + 1022, Pat, 8) == 0,
              "short error: the next header is taken at once, with no bytes owed");
        seq = Hdr->Sequence;
        BulkImage(1, 1, Pat + 8, 8);
        ReadLossFrame(seq, 0, Pat + 8, 8, "short error: the following frame is clean");

        BulkImage(0, 0, Pat, 8);
        CompleteBulk(NULL, 0, RDCUCL_E_IO);
        CHECK(RdcuVdStop(Inst) == RDCUCL_OK && Start(1, 1, 0, &st) == RDCUCL_OK,
              "loss restart: stop and start");
        BulkImage(1, 1, Pat + 16, 8);
        ReadLossFrame(0, 0, Pat + 16, 8, "loss restart: the first frame is whole and clean");
    }
    Teardown();
}

static void TestDeviceResetDuringBulkStopDef(void)
{
    WINUSB_VID_STATUS st;
    if (StartLossBulkDef(64, 64)) {
        CompleteBulk(NULL, 0, RDCUCL_E_STALL);
        Host.WaitHook = ResetDuringPipeReset;
        FakeLe.OpWait = 1;
        ClFhEnter(&Host, CLFH_ENT_WORK);
        CHECK(RdcuVdStop(Inst) == RDCUCL_OK && PipesOpen() == 0 && CamOf().Streaming == 0,
              "bulk stop peer reset: stop answers done");
        ClFhLeave(&Host, CLFH_ENT_WORK);
        CHECK(!Host.WaitHook && FakeLe.PipeResets == 0,
              "bulk stop peer reset: the invalidated pipe was not reset");
        CHECK(FakeLe.Dev.Selected[1] && AltSelected() == 0 && FakeLe.InvalidPipeCloses == 0,
              "bulk stop peer reset: select alternate 0 by number without a dead handle");
        Host.WaitHook = NULL;
        FakeLe.OpWait = 0;
        CHECK(Start(1, 1, 0, &st) == RDCUCL_OK && CamOf().Streaming && Queued() != 0,
              "bulk stop peer reset: the next start streams");
    }
    Teardown();
}

static void TestStopDuringScan(void)
{
    WINUSB_VID_STATUS st;
    int attached = Setup(0x0100, 0);
    RDCUCL_STATUS started;
    ULONG wakes;

    CHECK(attached, "Work scan: attach");
    if (!attached) exit(1);
    started = Start(0, 2, 0, &st);
    CHECK(started == RDCUCL_OK && Queued() == 6, "Work scan: start");
    if (started != RDCUCL_OK) exit(1);
    wakes = Host.Wakes;
    FakeLe.RefuseNext = RDCUCL_E_BUSY;
    DeliverIso(0);
    CHECK(Queued() == 5 && Host.Wakes > wakes, "Work scan: refused resubmit asks for Work");

    ScanStopStack = ClFwCreate(StopDuringScan, NULL);
    CHECK(ScanStopStack != NULL, "Work scan: create Stop stack");
    if (ScanStopStack == NULL) exit(1);
    ScanStopDone = 0;
    /* The first unlock ends the recovery check. The second admits
       the retry scan, before Submit can raise its own count. */
    ScanUnlocks = 2;
    ClFhAfterUnlock = StopAtScanUnlock;
    Work();
    ClFhAfterUnlock = NULL;
    CHECK(ScanUnlocks == 0, "Work scan: Stop ran at scan admission");
    if (ScanUnlocks != 0) exit(1);
    RunScanStop();
    ClFwDestroy(ScanStopStack);
    CHECK(ScanStopDone, "Work scan: Stop returns after the scan instead of stalling again");
    if (!ScanStopDone) exit(1);
    CHECK(ScanStopStatus == RDCUCL_OK && PipesOpen() == 0 && AltSelected() == 0 &&
          ClFhMemLive == 1, "Work scan: Stop closes the pipe and frees the stream allocations");
    Teardown();
}

static void TestStream(void)
{
    WINUSB_VID_STATUS st;
    WINUSB_VID_CONTROL ctl;
    RDCUCL_PIPE *p;
    char s[200];
    int live;

    /* a resubmit refused: Work gives it again, 10 ms on while it is refused */
    Setup(0x0100, 0);
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK && Queued() == 6, "stream: start");
    FakeLe.RefuseNext = RDCUCL_E_BUSY;
    DeliverIso(0);
    CHECK(Queued() == 5 && Host.Wakes > 0, "stream: a refused resubmit asks for Work");
    FakeLe.RefuseNext = RDCUCL_E_BUSY;
    Work();
    CHECK(Queued() == 5 && WorkResult == RDCUCL_WORK_PASS_DONE && NotBefore == RdcuClClockMs() + 10UL,
          "stream: refused again, Work asks again 10 ms on");
    Work();
    CHECK(Queued() == 6 && WorkResult == RDCUCL_WORK_IDLE, "stream: then given again");
    Work();
    CHECK(Queued() == 6 && WorkResult == RDCUCL_WORK_IDLE, "stream: nothing more to do");
    Pay(0, 0, 1, 0, Pat, 16);
    DeliverIso(1);
    CHECK(Get(0, 4000) > 0 && Hdr->Bytes == 16, "stream: frames put together after the refused resubmits");
    {
        int k, before = Readies;
        for (k = 0; k < 8; k++) { Pay(0, k & 1, 1, 0, Pat, 16); DeliverIso(1); }
        CHECK(Readies == before + 8, "stream: every transfer's frame after them, none held for a place left empty");
    }
    Teardown();

    /* a detach with every transfer in flight */
    Setup(0x0100, 1);
    CHECK(Start(1, 1, 0, &st) == RDCUCL_OK && Queued() == 6, "stream: a bulk stream with six transfers in flight");
    Teardown();

    /* a kept transfer: the instance streams no more and keeps its memory */
    Setup(0x0100, 0);
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "kept: start");
    CHECK(FakeLeKeep(PipeOf(0x81)), "kept: a transfer the layer below cannot end");
    live = ClFhMemLive;
    CHECK(RdcuVdStop(Inst) == RDCUCL_E_KEPT && PipesOpen() == 0 && AltSelected() != 0,
          "kept: the stop closes the pipe and answers kept, not done, the streaming alternate still selected");
    CHECK(RdcuVdStop(Inst) == RDCUCL_E_KEPT && AltSelected() != 0, "kept: asked again, the same, never done");
    CHECK(RdcuVdSetHost(Inst, NULL) == RDCUCL_E_BUSY, "host: settings refused while a transfer is kept");
    CHECK(ClFhMemLive == live, "kept: the stop frees neither the transfer table nor a buffer");
    CHECK(Start(0, 2, 0, &st) == RDCUCL_E_KEPT && NLog == 0, "kept: no stream again, nothing sent");
    live = ClFhMemLive;
    Finish(__LINE__, 1);
    CHECK(live > 0 && ClFhMemLive == live, "kept: the detach frees nothing of it");

    /* a close refused by a device reset's gate leaves the pipe and its buffers */
    Setup(0x0100, 0);
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "gate: start");
    live = ClFhMemLive;
    FakeLe.ResetPhase = FAKE_RESET_RESTORE;
    CHECK(RdcuVdStop(Inst) == RDCUCL_E_BUSY, "gate: the stop answers busy, not done, while the gate refuses its close");
    CHECK(PipeOf(0x81) != NULL && ClFhMemLive == live && CamOf().Streaming == 0, "gate: the pipe and the buffers left as they were");
    CHECK(RdcuVdSetHost(Inst, NULL) == RDCUCL_E_BUSY, "host: settings refused while a stopped stream still has its pipe");
    FakeLe.ResetPhase = FAKE_RESET_NONE;
    CHECK(RdcuVdStop(Inst) == RDCUCL_OK && PipesOpen() == 0 && ClFhMemLive < live, "gate: the next stop closes and frees them");
    Teardown();

    /* a device reset while streaming: the control and the stream given again */
    Setup(0x0100, 0);
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_BRIGHTNESS; ctl.Set = 1; ctl.Value = 77;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && Cam.Bright == 77 && ctl.Value == 77 && ctl.Max == 255 && ctl.Def == 128,
          "reset: a control set and read");
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK && Queued() == 6, "reset: start");
    Cam.Bright = 0;
    NLog = 0;
    CHECK(DevReset() == RDCUCL_OK && FakeLe.DevResets == 1, "reset: the device reset");
    Seq(s);
    CHECK(Cam.Bright == 77 && strncmp(s, "01/200/2 ", 9) == 0, "reset: the control set again first");
    CHECK(strstr(s, "87/100/26 01/100/26 81/100/26 01/200/26 ") != NULL, "reset: the stream negotiated again");
    p = PipeOf(0x81);
    CHECK(p != NULL && AltSelected() == 1 && Queued() == 0 && CamOf().Streaming == 1, "reset: the pipe open again, no transfer given in the reset");
    Work();
    CHECK(Queued() == 6, "reset: Work gives the transfers after it");
    Pay(0, 0, 1, 0, Pat, 16);
    DeliverIso(1);
    CHECK(Get(0, 4000) > 0 && Hdr->Bytes == 16, "reset: frames again");
    Teardown();

    /* a device reset while not streaming: nothing started */
    Setup(0x0100, 0);
    NLog = 0;
    CHECK(DevReset() == RDCUCL_OK && NLog == 0 && PipesOpen() == 0, "reset: nothing streamed, nothing started");
    Work();
    CHECK(Queued() == 0 && WorkResult == RDCUCL_WORK_IDLE, "reset: Work has nothing to give");
    Teardown();

    /* a restore that fails: the stream stopped */
    Setup(0x0100, 0);
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "reset: start");
    Cam.CommitFail = 1;
    CHECK(DevReset() == RDCUCL_E_STALL && PipesOpen() == 0 && CamOf().Streaming == 0, "reset: a failed restore leaves no stream");
    Teardown();
}

/* the second transfer of the queue completed before the first: the fake completes the oldest,
   so the test puts the second first, as a layer below that ends them out of order would */
static void SwapHead(void)
{
    RDCUCL_PIPE *p = PipeOf(0x81);
    RDCUCL_XFER *a, *b;
    if (p == NULL || p->Head == NULL || p->Head->Lower[0] == NULL) { CHECK(0, "two transfers queued"); return; }
    a = p->Head;
    b = (RDCUCL_XFER *)a->Lower[0];
    a->Lower[0] = b->Lower[0];
    b->Lower[0] = a;
    p->Head = b;
    if (p->Tail == b) p->Tail = a;
}

static void PeerReset(void) { Cam.Bright = 0; CHECK(DevReset() == RDCUCL_OK, "a peer's reset during a call"); }

/* A stop that never ends is a failure, not a hang of the suite. */
static void StopBound(void)
{
    if (ClFhStalls > 5000) {
        printf("FAIL: a stop still waiting after %lu stalls\n", (unsigned long)ClFhStalls);
        exit(1);
    }
}

/* The reset the stop waits on ends, and a second one begins and ends whole,
   before the stop looks again. */
static int TwoResetsDone;
static void EndTwoResets(void)
{
    StopBound();
    if (TwoResetsDone) return;
    TwoResetsDone = 1;
    ResetEnd(NULL, RDCUCL_OK);
    ResetBegin(NULL);
    (void)ResetRestore(NULL);
    ResetEnd(NULL, RDCUCL_OK);
}

/* Work's recovery holds the stream: a reset begins under it, a stop comes
   while that reset runs, and the reset ends leaving the stream to Work. */
static RDCUCL_STATUS StopInRecovery;
static int RecoveryHooked;
static int RecoverySkip;            /* control transfers of the recovery let pass first */
static int RecoveryResetFails;     /* the reset under the recovery ends failed: Resetting stays set */
static int RecoveryResetEnded;
static void EndResetUnderWork(void)
{
    StopBound();
    if (RecoveryResetEnded) return;
    RecoveryResetEnded = 1;
    ResetEnd(NULL, RecoveryResetFails ? RDCUCL_E_GONE : RDCUCL_OK);
}
static void ResetUnderRecovery(void)
{
    if (RecoveryHooked) return;
    if (RecoverySkip > 0) {
        RecoverySkip--;
        OnControl = ResetUnderRecovery;
        return;
    }
    RecoveryHooked = 1;
    if (!ClFhDevResetBegin(&Host)) {
        StopInRecovery = RDCUCL_E_PARAM;
        return;
    }
    ResetBegin(NULL);
    (void)ResetRestore(NULL);
    RecoveryResetEnded = 0;
    ClFhStallHook = EndResetUnderWork;
    StopInRecovery = RdcuVdStop(Inst);
    ClFhStallHook = NULL;
    if (!RecoveryResetEnded) {
        StopInRecovery = RDCUCL_E_PARAM;    /* a stop that did not wait: the reset ended here, so the detach does not wait on it */
        EndResetUnderWork();
    }
    ClFhDevResetEnd(&Host);
}
static int StreamingAtResetEnd = -1;
static void EndTheReset(void)
{
    if (StreamingAtResetEnd >= 0) return;
    ResetEnd(NULL, RDCUCL_OK);
    StreamingAtResetEnd = (int)CamOf().Streaming;
}
static void GateEnds(void)
{
    CHECK(RdcuVdSetHost(Inst, NULL) == RDCUCL_E_GONE, "host: settings refused after detach begins");
    FakeLe.ResetPhase = FAKE_RESET_NONE;
}
static void NestedDone(void) { Pay(0, 1, 1, 0, Pat + 32, 8); DeliverIso(1); }

static void TestOrder(void)
{
    WINUSB_VID_STATUS st;
    WINUSB_VID_CONTROL ctl;
    int live;
    LONG n;

    /* reversed: the later transfer's payload waits for the earlier one's */
    Setup(0x0100, 0);
    Cam.MaxFrame = 16UL;
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "order: start");
    SwapHead();
    Pay(0, 0, 1, 0, Pat + 8, 8);
    DeliverIso(1);
    CHECK(Readies == 0, "order: a later transfer's end of frame waits for the earlier transfer");
    Pay(0, 0, 0, 0, Pat, 8);
    DeliverIso(1);
    n = Get(0, 4000);
    CHECK(n > 0 && Hdr->Bytes == 16 && memcmp(FrameBuf + sizeof(*Hdr), Pat, 16) == 0 && Readies == 1,
          "order: the frame put together in the order the transfers were given");
    CHECK(Queued() == 6, "order: both transfers given again");
    Teardown();

    /* a completion while another is put together: left to the one putting together */
    Setup(0x0100, 0);
    Cam.MaxFrame = 16UL;
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "nested: start");
    OnFrame = NestedDone;
    Pay(0, 0, 1, 0, Pat, 8);
    Pay(1, 1, 0, 0, Pat + 16, 8);
    NPk = 2;
    FakeLe.IsoPackets = IsoPackets;
    CHECK(FakeLeComplete(PipeOf(0x81), RDCUCL_OK, 0), "nested: the first transfer completed");
    FakeLe.IsoPackets = NULL;
    n = Get(0, 4000);
    CHECK(n > 0 && Hdr->Sequence == 2 && Hdr->Bytes == 16 && memcmp(FrameBuf + sizeof(*Hdr), Pat + 16, 8) == 0 &&
          memcmp(FrameBuf + sizeof(*Hdr) + 8, Pat + 32, 8) == 0, "nested: the second frame the first transfer's rest, then the nested one's");
    Teardown();

    /* a restart whose stop finds a kept transfer */
    Setup(0x0100, 0);
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "kept restart: start");
    CHECK(FakeLeKeep(PipeOf(0x81)), "kept restart: a transfer the layer below cannot end");
    live = ClFhMemLive;
    CHECK(Start(0, 2, 0, &st) == RDCUCL_E_KEPT && NLog == 0 && PipesOpen() == 0 && ClFhMemLive == live,
          "kept restart: nothing sent, opened, freed or allocated");
    Finish(__LINE__, 1);

    /* a stop taken while the reset's restore has restarted the stream, on
       the front end's thread while the reset is held before its end (a
       peer's reset on another processor): the stop waits for the reset's
       end, then answers, and the camera starts again at once */
    Setup(0x0100, 0);
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "reset stop: start");
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(ClFhDevResetBegin(&Host), "reset stop: the reset begun");
    ResetBegin(NULL);
    CHECK(RdcuVdSetHost(Inst, NULL) == RDCUCL_E_BUSY, "host: settings refused during a reset with no open pipe");
    ResetRestore(NULL);                 /* the camera restarted, the reset held before its end */
    StreamingAtResetEnd = -1;
    ClFhStallHook = EndTheReset;
    CHECK(RdcuVdStop(Inst) == RDCUCL_OK, "reset stop: the stop answered once the reset ended");
    CHECK(StreamingAtResetEnd == 0, "reset stop: the reset's end stopped what its restore started, before the stop took the stream");
    if (StreamingAtResetEnd < 0) {
        EndTheReset();      /* a stop that did not wait: the reset ended here, so the detach does not wait on it */
    }
    ClFhStallHook = NULL;
    ClFhDevResetEnd(&Host);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(ClFhStalls > 0 && PipesOpen() == 0 && CamOf().Streaming == 0, "reset stop: what the restore started is stopped, not left to stream");
    Work();
    CHECK(Queued() == 0 && WorkResult == RDCUCL_WORK_IDLE, "reset stop: Work gives nothing");
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK && CamOf().Streaming == 1 && Queued() == 6, "reset stop: the camera starts again at once");
    Teardown();

    /* a peer's reset while a call holds the stream (here a control transfer, as a call parked
       beneath the reset on a host with no thread): nothing waits, no transfer is given from
       the reset on, and Work, asked at the call's leave, sets the control again and starts the
       stream again */
    Setup(0x0100, 0);
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_BRIGHTNESS; ctl.Set = 1; ctl.Value = 77;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && Cam.Bright == 77, "held: a control set");
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK && Queued() == 6, "held: start");
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_BRIGHTNESS;
    OnControl = PeerReset;
    NLog = 0;
    live = (int)Host.Wakes;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && FakeLe.DevResets == 1, "held: the control answered across the reset");
    CHECK(PipesOpen() == 0 && Cam.Bright == 0 && (int)Host.Wakes > live, "held: nothing restored inside the call, Work asked");
    Cam.Bright = 0;
    CHECK(DevReset() == RDCUCL_OK && FakeLe.DevResets == 2, "held: a second reset before Work, not held up by the pipe the first marked");
    CHECK(Cam.Bright == 77 && PipesOpen() == 1 && Queued() == 6 && CamOf().Streaming == 1, "held: the second reset's end recovers the controls and the stream, its transfers given");
    NLog = 0;
    Work();
    CHECK(Queued() == 6 && PipesOpen() == 1 && NLog == 0,
          "held: ResetEnd consumed the mark and Work has nothing more to recover");
    Cam.Bright = 0;
    OnControl = PeerReset;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && FakeLe.DevResets == 3, "held: a third reset under a call");
    Work();
    CHECK(Cam.Bright == 77, "held: Work sets the control again");
    CHECK(PipesOpen() == 1 && Queued() == 6 && CamOf().Streaming == 1, "held: Work starts the stream again");
    Pay(0, 0, 1, 0, Pat, 16);
    DeliverIso(1);
    CHECK(Get(0, 4000) > 0 && Hdr->Bytes == 16, "held: frames again");
    Teardown();

    /* a detach whose close a reset's gate refuses waits for the gate */
    Setup(0x0100, 0);
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "detach gate: start");
    FakeLe.ResetPhase = FAKE_RESET_RESTORE;
    ClFhStallHook = GateEnds;
    Detach();
    CHECK(ClFhStalls > 0 && FakeLe.ResetPhase == FAKE_RESET_NONE, "detach gate: the detach waited for the gate");
    ClFhStallHook = NULL;
    Teardown();

    /* a stop taken during a reset, the reset it found ending and a whole
       second reset beginning and ending before the stop looks again: the
       stop ends, the camera stopped, and starts again at once */
    Setup(0x0100, 0);
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "two resets: start");
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(ClFhDevResetBegin(&Host), "two resets: the first reset begun");
    ResetBegin(NULL);
    (void)ResetRestore(NULL);
    TwoResetsDone = 0;
    ClFhStallHook = EndTwoResets;
    CHECK(RdcuVdStop(Inst) == RDCUCL_OK, "two resets: the stop answered once every reset begun had ended");
    ClFhStallHook = NULL;
    if (!TwoResetsDone) {
        EndTwoResets();     /* a stop that did not wait: the resets ended here, so the detach does not wait on them */
    }
    ClFhDevResetEnd(&Host);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(TwoResetsDone && PipesOpen() == 0 && CamOf().Streaming == 0, "two resets: the camera stopped, not left to stream");
    Work();
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK && CamOf().Streaming == 1, "two resets: the camera starts again at once");
    Teardown();

    /* a reset begun after the stop has taken the stream, its gate refusing
       the stop's close (the layer below's reset not yet told to the core):
       the stop answers busy, never done with the pipe standing; asked again
       once the gate is open it ends the pipe; then the camera starts again */
    Setup(0x0100, 0);
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "late reset: start");
    FakeLe.ResetPhase = FAKE_RESET_RESTORE;
    CHECK(RdcuVdStop(Inst) == RDCUCL_E_BUSY && PipeOf(0x81) != NULL,
          "late reset: the stop answers busy, not done, while the pipe stands");
    {
        ULONG q = Queued();
        int n = NLog;
        Work();
        CHECK(Queued() <= q && NLog == n, "late reset: Work starts nothing and gives nothing meanwhile");
    }
    FakeLe.ResetPhase = FAKE_RESET_NONE;
    CHECK(RdcuVdStop(Inst) == RDCUCL_OK && PipesOpen() == 0 && CamOf().Streaming == 0,
          "late reset: asked again once the gate is open, the stop ends the pipe and answers done");
    Work();
    CHECK(Queued() == 0, "late reset: Work gives nothing");
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK && CamOf().Streaming == 1, "late reset: the camera starts again at once");
    Teardown();

    /* the pipe closed but alternate 0 refused (the layer below out of
       memory for the request): the camera may still stream, so the stop
       answers that, not done; asked again it selects alternate 0 and
       answers done; then the camera starts again */
    Setup(0x0100, 0);
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK && AltSelected() != 0, "alternate refused: start");
    FakeLe.SelectFails = 1;
    CHECK(RdcuVdStop(Inst) == RDCUCL_E_NOMEM && PipesOpen() == 0 && AltSelected() != 0,
          "alternate refused: the stop answers the refusal, the alternate still streaming");
    CHECK(RdcuVdStop(Inst) == RDCUCL_OK && AltSelected() == 0 && CamOf().Streaming == 0,
          "alternate refused: asked again, the stop takes alternate 0 and answers done");
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK && CamOf().Streaming == 1, "alternate refused: the camera starts again at once");
    Teardown();

    /* Work's recovery holding the stream, a reset begun under it at each of
       its first four control transfers (before and after it reads Want), a
       stop coming while that reset runs, the reset ending, well or failed,
       and leaving the stream to Work: the stop answers busy, not done;
       asked again once Work has let the stream go, it stops the camera, and
       the camera starts again at once (after a failed reset, which leaves
       the reset's state set, a start answers busy and nothing streams) */
    {
        int k;
        int fails;
        char what[160];
        for (fails = 0; fails < 2; fails++)
        for (k = 0; k < 4; k++) {
            Setup(0x0100, 0);
            CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "stop in recovery: start");
            memset(&ctl, 0, sizeof(ctl));
            ctl.Selector = WINUSB_VCTL_BRIGHTNESS;
            OnControl = PeerReset;
            CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK, "stop in recovery: a reset under a call, the stream owed to Work");
            RecoveryHooked = 0;
            RecoverySkip = k;
            RecoveryResetFails = fails;
            StopInRecovery = RDCUCL_OK;
            OnControl = ResetUnderRecovery;
            Work();
            OnControl = NULL;
            sprintf(what, "stop in recovery %d/%d: the stop answered busy while Work's recovery held the stream", fails, k);
            CHECK(RecoveryHooked && StopInRecovery == RDCUCL_E_BUSY, what);
            sprintf(what, "stop in recovery %d/%d: asked again, the stop stops the camera", fails, k);
            CHECK(RdcuVdStop(Inst) == RDCUCL_OK && PipesOpen() == 0 && CamOf().Streaming == 0, what);
            Work();
            sprintf(what, "stop in recovery %d/%d: Work starts nothing after the stop", fails, k);
            CHECK(PipesOpen() == 0 && CamOf().Streaming == 0 && Queued() == 0, what);
            sprintf(what, "stop in recovery %d/%d: the camera starts again at once (after a failed reset, busy and stopped)", fails, k);
            CHECK(fails ? Start(0, 2, 0, &st) == RDCUCL_E_BUSY && CamOf().Streaming == 0
                        : Start(0, 2, 0, &st) == RDCUCL_OK && CamOf().Streaming == 1, what);
            Teardown();
        }
    }
}

/* A processing unit control through ControlNow: each of the five GETs must answer its whole value,
   a refused GET is refused with its status and a short one is an I/O error, never read as the
   camera's; a set the camera refuses is refused. */
static void TestControls(void)
{
    WINUSB_VID_CONTROL ctl;
    Setup(0x0100, 0);
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_BRIGHTNESS;
    Cam.Bright = 40;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && ctl.Value == 40 && ctl.Min == 0 && ctl.Max == 255 && ctl.Def == 128 && ctl.Res == 1,
          "controls: a read answers with the five values");
    Cam.PuFail = 2;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_BRIGHTNESS;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_E_STALL, "controls: a refused GET_MIN is refused, not read");
    Cam.PuFail = 0;
    Cam.PuShort = 4;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_BRIGHTNESS;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_E_IO, "controls: a short GET_MAX is refused, not read");
    Cam.PuShort = 0;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_BRIGHTNESS; ctl.Set = 1; ctl.Value = 33;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && Cam.Bright == 33, "controls: a set answers");
    Cam.PuSetFail = 1;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_BRIGHTNESS; ctl.Set = 1; ctl.Value = 44;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_E_STALL && Cam.Bright == 33, "controls: a refused set is refused");
    Cam.PuSetFail = 0;
    Teardown();
}

/* The processing unit's automatic controls, white balance component and power line frequency
   (record 0044, section 18; questions 1063 to 1066 and 1069). */
static void PuCamera(void)
{
    int k;
    memset(Pu, 0, sizeof(Pu));
    for (k = 0; k < 32; k++) {
        Pu[k].Cur = 10 + k; Pu[k].Min = 1; Pu[k].Max = 200; Pu[k].Def = 20 + k; Pu[k].Res = 1; Pu[k].Info = 0x03;
    }
    Pu[0x10].Cur = 0; Pu[0x0B].Cur = 0; Pu[0x0D].Cur = 0; Pu[0x13].Cur = 0;
    Pu[0x10].Def = 1; Pu[0x10].Info = 0x0B;
    Pu[0x05].Cur = 1; Pu[0x05].Min = 0; Pu[0x05].Max = 2; Pu[0x05].Def = 2;
    Pu[0x0C].Cur = 0x56781234UL; Pu[0x0C].Min = 0x00010002UL; Pu[0x0C].Max = 0x0FFF0EEEUL;
    Pu[0x0C].Def = 0x08000700UL; Pu[0x0C].Res = 0x00010001UL;
}

static int Has(const char *s, const char *what) { return strstr(s, what) != NULL; }

static void TestAuto(void)
{
    WINUSB_VID_CONTROL ctl;
    WINUSB_CAMERA c;
    char s[2048];

    /* the bitmap: bits 7, 11, 12, 13 and, from UVC 1.5, 18 */
    PuCamera();
    PuBits = 0x043CCFUL;    /* 0-3, 6, 7, 10-13, 18 */
    CHECK(Setup(0x0150, 0), "auto: a camera of UVC 1.5 attaches");
    if (Inst == NULL) { PuBits = 0x000003UL; return; }
    c = CamOf();
    CHECK(c.Controls == ((1UL << 2) | (1UL << 3) | (1UL << 6) | (1UL << 7) | (1UL << 0x0A) | (1UL << 0x0C) | (1UL << 5) |
                         (1UL << 0x10) | (1UL << 0x0B) | (1UL << 0x0D) | (1UL << 0x13)),
          "auto: the bits as selectors, contrast auto from a camera of 1.5");
    Teardown();
    CHECK(Setup(0x0110, 0), "auto: a camera of UVC 1.1 attaches");
    c = CamOf();
    CHECK((c.Controls & (1UL << 0x13)) == 0 && (c.Controls & (1UL << 0x10)) != 0,
          "auto: bit 18 not taken from a camera of 1.1, bit 11 taken");
    Teardown();

    /* an automatic control: GET_CUR, GET_DEF and GET_INFO alone, one byte each, 0 to 1 */
    PuCamera();
    Setup(0x0150, 0);
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_HUE_AUTO;
    NLog = 0;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && ctl.Value == 0 && ctl.Min == 0 && ctl.Max == 1 && ctl.Res == 1 &&
          ctl.Def == 1, "auto: hue auto read, its range 0 to 1");
    Seq(s);
    CHECK(strcmp(s, "81/1000/1 87/1000/1 86/1000/1 ") == 0, "auto: no GET_MIN, GET_MAX or GET_RES of it");
    CHECK(ctl.Info == (0x0BUL | WINUSB_VCTL_INFO_READ), "auto: its GET_INFO with the read bit");

    /* GET_INFO refused, or short: the call done, Info 0 */
    Pu[0x06].Fail = 32;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_HUE; ctl.Info = 0xFFFFUL;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && ctl.Info == 0 && ctl.Value == 16 && ctl.Max == 200,
          "auto: a refused GET_INFO leaves the read done, Info 0");
    Pu[0x06].Fail = 0; Pu[0x06].Short = 32;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_HUE; ctl.Info = 0xFFFFUL;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && ctl.Info == 0, "auto: a short GET_INFO the same");
    Pu[0x06].Short = 0;
    Pu[0x06].Fail = 2;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_HUE;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_E_STALL, "auto: a manual control's GET_MIN still mandatory");
    Pu[0x06].Fail = 0;

    /* power line frequency: one byte; the camera's range, else the version's */
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_POWERLINE;
    NLog = 0;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && ctl.Value == 1 && ctl.Min == 0 && ctl.Max == 2 && ctl.Def == 2 &&
          ctl.Res == 1, "power line: the camera's range");
    Seq(s);
    CHECK(strcmp(s, "81/500/1 82/500/1 83/500/1 87/500/1 86/500/1 ") == 0, "power line: one byte, no GET_RES");
    Pu[0x05].Fail = 4;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_POWERLINE;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && ctl.Min == 0 && ctl.Max == 3, "power line: GET_MAX refused, 0 to 3 for 1.5");
    Pu[0x05].Fail = 0; Pu[0x05].Min = 2; Pu[0x05].Max = 1;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_POWERLINE;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && ctl.Min == 0 && ctl.Max == 3, "power line: a reversed range not taken");
    Pu[0x05].Min = 0; Pu[0x05].Max = 3;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_POWERLINE;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && ctl.Max == 3, "power line: 3 taken from a camera of 1.5");

    /* white balance component: four bytes, blue low and red high */
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_WB_COMP;
    NLog = 0;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && (ULONG)ctl.Value == 0x56781234UL && (ULONG)ctl.Max == 0x0FFF0EEEUL &&
          (ULONG)ctl.Res == 0x00010001UL, "component: four bytes, one value");
    Seq(s);
    CHECK(strcmp(s, "81/c00/4 82/c00/4 83/c00/4 87/c00/4 84/c00/4 86/c00/1 ") == 0, "component: four bytes on the wire");
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_WB_COMP; ctl.Set = 1; ctl.Value = (LONG)0x01020304UL;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && Pu[0x0C].Cur == 0x01020304UL, "component: a set of both");

    /* a manual set with its automatic control on: turned off first; with it off: not set */
    Pu[0x10].Cur = 1;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_HUE; ctl.Set = 1; ctl.Value = -300;
    NLog = 0;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && Pu[0x10].Cur == 0 && Pu[0x06].Cur == 0xFED4UL,
          "manual: hue set, hue auto turned off first");
    Seq(s);
    CHECK(strncmp(s, "81/1000/1 01/1000/1 01/600/2 ", 29) == 0, "manual: the automatic control read, set to 0, then the value");
    Pu[0x0B].Cur = 0;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_WB_TEMP; ctl.Set = 1; ctl.Value = 4500;
    NLog = 0;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && Pu[0x0A].Cur == 4500 && Pu[0x0B].Sets == 0,
          "manual: white balance set, its automatic control off and not set");
    Seq(s);
    CHECK(strncmp(s, "81/b00/1 01/a00/2 ", 18) == 0, "manual: the automatic control read only");
    Pu[0x13].Cur = 1; Pu[0x13].SetFail = 1;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_CONTRAST; ctl.Set = 1; ctl.Value = 50;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_E_STALL && Pu[0x03].Sets == 0, "manual: a refused turn-off refuses the set, the value not sent");
    Pu[0x13].SetFail = 0;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_SATURATION; ctl.Set = 1; ctl.Value = 60;
    NLog = 0;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && NLog > 0 && Log[0].Req == 0x01, "manual: a control with no automatic control set at once");

    /* the restore after a reset: the automatic controls first, a control left while its
       automatic control is on, manual mode restored where it was set even with no transfer */
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_WB_COMP_AUTO; ctl.Set = 1; ctl.Value = 1;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && Pu[0x0D].Cur == 1, "restore: component auto set on");
    Pu[0x0B].Cur = 1; Pu[0x10].Cur = 1;        /* the reset gives the camera its automatic modes */
    NLog = 0;
    CHECK(DevReset() == RDCUCL_OK, "restore: the device reset");
    Seq(s);
    CHECK(Has(s, "01/b00/1 ") && Has(s, "01/1000/1 ") && Has(s, "01/d00/1 ") && Has(s, "01/600/2 ") && Has(s, "01/a00/2 ") &&
          Has(s, "01/700/2 ") && !Has(s, "01/c00/4 "), "restore: each set again, component left to its automatic control");
    CHECK(strstr(s, "01/b00/1 ") < strstr(s, "01/600/2 ") && strstr(s, "01/1000/1 ") < strstr(s, "01/600/2 ") &&
          strstr(s, "01/d00/1 ") < strstr(s, "01/600/2 ") && strstr(s, "01/b00/1 ") < strstr(s, "01/a00/2 "),
          "restore: the automatic controls before the others");
    CHECK(!Has(s, "81/") && Pu[0x0B].Cur == 0 && Pu[0x10].Cur == 0 && Pu[0x06].Cur == 0xFED4UL && Pu[0x0A].Cur == 4500,
          "restore: SET_CUR alone, manual mode back, the values back");
    Pu[0x0B].Cur = 1; Pu[0x0B].SetFail = 1;
    CHECK(DevReset() == RDCUCL_E_STALL, "restore: a refused turn-off fails the restore");
    Pu[0x0B].SetFail = 0;
    Teardown();

    /* a camera of 1.1: power line 0 to 2, and a range of 3 not taken */
    PuCamera();
    Setup(0x0110, 0);
    Pu[0x05].Fail = 2;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_POWERLINE;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && ctl.Min == 0 && ctl.Max == 2, "power line: GET_MIN refused, 0 to 2 for 1.1");
    Pu[0x05].Fail = 0; Pu[0x05].Max = 3;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_POWERLINE;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && ctl.Max == 2, "power line: 3 not taken from a camera of 1.1");
    Teardown();
    PuBits = 0x000003UL;
}

/* The signed controls (UVC 1.5, 4.2.2.3; question 1117): brightness and hue signed,
   the other two-byte controls unsigned, the step unsigned. */
static void TestSigned(void)
{
    WINUSB_VID_CONTROL ctl;
    PuCamera();
    PuBits = 0x3FUL;    /* brightness, contrast, hue, saturation, sharpness, gamma */
    Setup(0x0100, 0);
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_BRIGHTNESS;
    Cam.Bright = 0xFF00L;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && ctl.Value == -256, "signed: brightness 0xFF00 reads -256");
    Cam.Bright = 40;
    Pu[0x06].Cur = 0xFF00UL;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_HUE;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && ctl.Value == -256, "signed: hue 0xFF00 reads -256");
    Pu[0x03].Cur = 0xFF00UL;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_CONTRAST;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && ctl.Value == 65280, "signed: contrast 0xFF00 reads 65280");
    Pu[0x07].Cur = 0xFF00UL;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_SATURATION;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && ctl.Value == 65280, "signed: saturation 0xFF00 reads 65280");
    Pu[0x08].Cur = 0xFF00UL;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_SHARPNESS;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && ctl.Value == 65280, "signed: sharpness 0xFF00 reads 65280");
    Pu[0x09].Cur = 0xFF00UL;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_GAMMA;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && ctl.Value == 65280, "signed: gamma 0xFF00 reads 65280");
    Pu[0x03].Res = 0xFFFFUL;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_CONTRAST;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && ctl.Res == 65535, "signed: the step is unsigned");

    /* the signed controls' MIN, MAX and DEF are signed too */
    Pu[0x06].Cur = 0xFF00UL; Pu[0x06].Min = 0xFF00UL; Pu[0x06].Max = 0xFF01UL; Pu[0x06].Def = 0xFF02UL;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_HUE;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && ctl.Value == -256 && ctl.Min == -256 && ctl.Max == -255 &&
          ctl.Def == -254, "signed: hue's MIN, MAX and DEF 0xFF00 to 0xFF02 read signed");

    /* the unsigned controls' MIN, MAX, DEF and RES stay positive above 32767 */
    Pu[0x03].Cur = 0xFF00UL; Pu[0x03].Min = 0xFF00UL; Pu[0x03].Max = 0xFF01UL; Pu[0x03].Def = 0xFF02UL;
    Pu[0x03].Res = 0xFF03UL;
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_CONTRAST;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && ctl.Value == 65280 && ctl.Min == 65280 && ctl.Max == 65281 &&
          ctl.Def == 65282 && ctl.Res == 65283,
          "signed: contrast's MIN, MAX, DEF and RES 0xFF00 to 0xFF03 read unsigned");
    Teardown();
    PuBits = 0x000003UL;
}

/* The merge's descriptor checks (record 0044, section 22; questions 1110 to
   1115 and 1118): each adopted check with the bad element left out and its
   neighbours kept, an empty format removed and its slot reused, a camera with
   everything bad refused, the walk-breaking cases, M420's GUID and size, and
   the probe's negotiated answer. */
static int ChecksCam;

static void CheckStart(int bulk)
{
    CfgLen = 0;
    memset(Cfg, 0, sizeof(Cfg));
    P8(9); P8(2); P16(0); P8(2); P8(1); P8(0); P8(0x80); P8(50);
    P8(9); P8(4); P8(0); P8(0); P8(0); P8(0x0E); P8(1); P8(0); P8(0);
    P8(13); P8(0x24); P8(1); P16(0x0100); P16(0); P32(30000000UL); P8(1); P8(1);
    P8(11); P8(0x24); P8(5); P8(2); P8(1); P16(0); P8(3);
    P8((int)(PuBits & 0xFF)); P8((int)((PuBits >> 8) & 0xFF)); P8((int)((PuBits >> 16) & 0xFF));
    P8(9); P8(4); P8(1); P8(0); P8(bulk ? 1 : 0); P8(0x0E); P8(2); P8(0); P8(0);
    ChecksCam = CfgLen;
    P8(13); P8(0x24); P8(1); P8(1); P16(0); P8(bulk ? 0x82 : 0x81); P8(0); P8(0); P8(0); P8(0); P8(0); P8(0);
}
static void CheckBlock(void)
{
    Cfg[ChecksCam + 4] = (UCHAR)(CfgLen - ChecksCam);
    Cfg[ChecksCam + 5] = (UCHAR)((CfgLen - ChecksCam) >> 8);
}
static void CheckBulk(void) { P8(7); P8(5); P8(0x82); P8(0x02); P16(512); P8(0); }
static void AltAddr(int alt, int addr, int mps)
{
    P8(9); P8(4); P8(1); P8(alt); P8(1); P8(0x0E); P8(2); P8(0); P8(0);
    P8(7); P8(5); P8(addr); P8(0x05); P16(mps); P8(1);
}
static void CheckDone(void)
{
    int at = 0;
    Cfg[2] = (UCHAR)CfgLen; Cfg[3] = (UCHAR)(CfgLen >> 8);
    while (at < CfgLen && Cfg[at] >= 2) at += Cfg[at];
    if (at != CfgLen) { printf("rdcuvdtc: a check's descriptors are cut wrongly\n"); exit(2); }
    FakeLe.ConfigLength = (ULONG)CfgLen;
}

static int StartLive;
/* a negotiated answer refused: no commit sent, no pipe opened, nothing allocated */
static void Refused(RDCUCL_STATUS r, const char *s, const char *what)
{
    CHECK(r != RDCUCL_OK, what);
    CHECK(!Has(s, "01/200/"), "probe check: a refusal sends no commit");
    CHECK(PipesOpen() == 0, "probe check: a refusal opens no pipe");
    CHECK(ClFhMemLive == StartLive, "probe check: a refusal allocates nothing");
}

static void TestChecks(void)
{
    static const ULONG one[1] = { 333333UL };
    static const ULONG nine[9] = { 100, 200, 300, 400, 500, 600, 700, 800, 900 };
    WINUSB_CAMERA c;
    WINUSB_VID_STATUS st;
    RDCUCL_STATUS r;
    char s[200];

    /* M420's GUID: its four characters and 12 bits, its even size */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 1, "M420", 12);
    Frame(5, 1, 4, 2, 12UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: an M420 camera attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].FourCC == WINUSB_FCC_M420 && c.Format[0].BitsPerPixel == 12 && c.Format[0].NumFrames == 1,
              "checks: M420's four characters and 12 bits");
    }
    Teardown();

    /* a wrong bits-per-pixel pairing leaves the format out */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 1, "YUY2", 15);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "checks: a YUY2 of 15 bits is left out, the camera refused");
    Teardown();

    /* a format shorter than its fixed part, of a code the GUID rule keeps, is
       still left out by the length check */
    Begin(1);
    CheckStart(1);
    P8(21); P8(0x24); P8(4); P8(1); P8(1); Guid("ABCD");   /* 21 bytes: no bits per pixel */
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "checks: a 21-byte format is left out by its length");
    Teardown();

    /* an MJPEG format shorter than its 11-byte fixed part is left out */
    Begin(1);
    CheckStart(1);
    P8(8); P8(0x24); P8(6); P8(1); P8(1); P8(1); P8(1); P8(0);   /* 8 bytes: index 1, one frame */
    Frame(7, 1, 8, 8, 0UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "checks: a short MJPEG format is left out");
    Teardown();

    /* a 12-bit frame of odd sides is left out, its even neighbour kept */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 2, "NV12", 12);
    Frame(5, 1, 3, 2, 9UL, 333333UL, 1, one);
    Frame(5, 2, 4, 2, 12UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: an odd 12-bit frame still attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].NumFrames == 1 && c.Format[0].Frame[0].Width == 4,
              "checks: the odd 12-bit frame left out, its neighbour kept");
    }
    Teardown();

    /* a camera whose every frame is bad is refused */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 1, "NV12", 12);
    Frame(5, 1, 3, 2, 9UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "checks: a camera with only a bad frame is refused");
    Teardown();

    /* a frame above the size bound is left out at the parse */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 3000, 3000, 18000000UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "checks: a frame above the size bound is refused");
    Teardown();

    /* an empty MJPEG format is removed and its slot reused, its MJPEG flag cleared */
    Begin(1);
    CheckStart(1);
    Format(6, 1, 1, "MJPG", 0);
    Frame(7, 1, 0, 0, 0UL, 333333UL, 1, one);
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: an empty MJPEG then YUY2 attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.NumFormats == 1 && c.Format[0].FourCC == WINUSB_FCC_YUY2, "checks: the empty MJPEG is gone, YUY2 keeps the slot");
        Cam.MaxFrame = 16UL; Cam.Payload = 64UL;
        CHECK(Start(0, 0, 0, &st) == RDCUCL_OK && st.FourCC == WINUSB_FCC_YUY2 && st.MaxFrameSize == 16,
              "checks: the reused slot starts uncompressed, not as JPEG");
    }
    Teardown();

    /* an empty uncompressed format is removed and its slot reused by MJPEG,
       the compressed format's bits per pixel zero */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 0, 0, 16UL, 333333UL, 1, one);
    Format(6, 2, 1, "MJPG", 0);
    Frame(7, 1, 8, 8, 0UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: an empty YUY2 then MJPEG attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.NumFormats == 1 && c.Format[0].FourCC == WINUSB_FCC_MJPG && c.Format[0].BitsPerPixel == 0,
              "checks: the empty YUY2 is gone, MJPEG keeps the slot with 0 bits per pixel");
    }
    Teardown();

    /* a discrete frame whose default is the ninth value is kept, its public list the eight shortest */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 900UL, 9, nine);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: a ninth default attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].NumFrames == 1 && c.Format[0].Frame[0].NumIntervals == 8 &&
              c.Format[0].Frame[0].Interval[7] == 800,
              "checks: the ninth default keeps the frame, the public list the eight shortest");
    }
    Teardown();

    /* a discrete interval past the first eight is accepted by the negotiated answer */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 900UL, 9, nine);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: a ninth interval attaches");
    if (Inst != NULL) {
        Cam.MaxFrame = 16UL; Cam.Payload = 64UL;
        r = Start(0, 0, 900UL, &st);
        CHECK(r == RDCUCL_OK && st.Interval == 900UL, "checks: a discrete interval past the first eight is accepted");
    }
    Teardown();

    /* a frame whose descriptor runs past wTotalLength ends the walk; the frame
       before it stays, and the bulk endpoint before it keeps the camera */
    Begin(1);
    CheckStart(1);
    CheckBulk();
    Format(4, 1, 2, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    Frame(5, 2, 8, 4, 64UL, 333333UL, 1, one);
    Cfg[ChecksCam + 4] = (UCHAR)(13 + 27 + 30 + 10); /* header + format + frame 1 + 10 bytes of frame 2 */
    Cfg[ChecksCam + 5] = 0;
    CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: a crossing frame still attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.NumFormats == 1 && c.Format[0].NumFrames == 1,
              "checks: the frame before the crossing is kept, the crossing one not published");
    }
    Teardown();

    /* the endpoint checks: reserved address bits, endpoint 0, the reserved
       transaction encoding, each leave the endpoint out */
    Begin(0);
    CheckStart(0);
    Cfg[ChecksCam + 6] = 0xF1;
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    CheckBlock();
    AltAddr(1, 0xF1, 512);
    CheckDone();
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "checks: an endpoint with reserved address bits is refused");
    Teardown();

    Begin(0);
    CheckStart(0);
    Cfg[ChecksCam + 6] = 0x80;
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    CheckBlock();
    AltAddr(1, 0x80, 512);
    CheckDone();
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "checks: an endpoint 0 is refused");
    Teardown();

    Begin(0);
    CheckStart(0);
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    CheckBlock();
    AltAddr(1, 0x81, 0x1800 | 512);
    CheckDone();
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "checks: the reserved transaction encoding is refused");
    Teardown();

    /* the probe's negotiated answer: a refused or short GET_CUR, an unlisted
       frame, an interval 0 and a payload below 2 each fail before the commit,
       with no commit, no pipe and no allocation */
    Setup(0x0100, 0);
    Cam.CurFail = 1;
    NLog = 0;
    StartLive = ClFhMemLive;
    r = Start(0, 2, 0, &st);
    Seq(s);
    Refused(r, s, "probe check: a refused GET_CUR starts nothing");
    Teardown();

    Setup(0x0100, 0);
    Cam.CurShort = 1;
    StartLive = ClFhMemLive;
    r = Start(0, 2, 0, &st);
    Seq(s);
    Refused(r, s, "probe check: a short GET_CUR starts nothing");
    Teardown();

    Setup(0x0100, 0);
    Cam.ChooseFmt = 2; Cam.ChooseFrame = 9;
    StartLive = ClFhMemLive;
    r = Start(0, 2, 0, &st);
    Seq(s);
    Refused(r, s, "probe check: an unlisted frame starts nothing");
    Teardown();

    Setup(0x0100, 0);
    Cam.CurIntervalSet = 1; Cam.CurInterval = 0;
    StartLive = ClFhMemLive;
    r = Start(0, 2, 0, &st);
    Seq(s);
    Refused(r, s, "probe check: an interval 0 starts nothing");
    Teardown();

    Setup(0x0100, 0);
    Cam.Payload = 1;
    StartLive = ClFhMemLive;
    r = Start(0, 2, 0, &st);
    Seq(s);
    Refused(r, s, "probe check: a payload below 2 starts nothing");
    Teardown();
}

static void StillBit(int k) { Pk[k].Data[1] = (UCHAR)(Pk[k].Data[1] | 0x20); }

static void TestStill(void)
{
    WINUSB_VID_STATUS st;
    LONG n;
    ULONG seq;
    int i;
    for (i = 0; i < 64; i++) Pat[i] = (UCHAR)(i + 1);
    Setup(0x0100, 0);
    Cam.MaxFrame = 16UL; Cam.Payload = 64UL;
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "still: start");

    /* the still bit on the first payload */
    Pay(0, 0, 0, 0, Pat, 8);
    StillBit(0);
    Pay(1, 0, 1, 0, Pat + 8, 8);
    DeliverIso(2);
    n = Get(0, 4000);
    CHECK(n > 0 && Hdr->Bytes == 16 && (Hdr->Flags & WINUSB_VID_FRAME_HDR_STILL),
          "still: set on the first payload, published with the frame");
    seq = Hdr->Sequence;

    /* the still bit on only a later payload of the frame */
    Pay(0, 0, 0, 0, Pat, 8);
    Pay(1, 0, 1, 0, Pat + 8, 8);
    StillBit(1);
    DeliverIso(2);
    n = Get(seq, 4000);
    CHECK(n > 0 && (Hdr->Flags & WINUSB_VID_FRAME_HDR_STILL), "still: set only on a later payload still marks the frame");
    seq = Hdr->Sequence;

    /* a header-only still payload before an ordinary frame does not mark it */
    Pay(0, 0, 1, 0, Pat, 0);
    StillBit(0);
    DeliverIso(1);
    Pay(0, 0, 1, 0, Pat, 8);
    DeliverIso(1);
    n = Get(seq, 4000);
    CHECK(n > 0 && !(Hdr->Flags & WINUSB_VID_FRAME_HDR_STILL), "still: a header-only still payload does not mark the next frame");

    /* the error bit and the still bit stay separate */
    Pay(0, 1, 1, 1, Pat, 8);
    DeliverIso(1);
    n = Get(0, 4000);
    CHECK(n > 0 && (Hdr->Flags & 1) && !(Hdr->Flags & WINUSB_VID_FRAME_HDR_STILL),
          "still: the error bit is unchanged, no still bit");
    Teardown();
}

/* The merge's remaining descriptor checks (record 0044, section 22): the
   format and frame indices, the subtype mismatch, the malformed frame
   lengths, the reversed bit rates, the invalid continuous and discrete
   ranges, the missing and mismatched input headers, the two-byte walk break,
   the remaining endpoint checks, and a descriptor-fed M420 frame through the
   core, the formats and the conversion. */
static void TestChecksMore(void)
{
    static const ULONG one[1] = { 333333UL };
    static const ULONG ivc[3] = { 333333UL, 2000000UL, 111111UL };
    static const ULONG ivz[3] = { 0, 1000000UL, 333333UL };
    static const ULONG ivd[4] = { 333333UL, 0, 333333UL, 666666UL };
    static const ULONG ivna[2] = { 333333UL, 666666UL };
    static const ULONG late[9] = { 1000, 2000, 3000, 4000, 5000, 6000, 7000, 8000, 100 };
    static const ULONG ivrev[3] = { 1000000UL, 333333UL, 333333UL };
    static const ULONG ivzero[3] = { 333333UL, 1000000UL, 0 };
    static const ULONG ivrange[3] = { 333333UL, 1000000UL, 333333UL };
    WINUSB_CAMERA c;
    WINUSB_VID_STATUS st;
    RDCUVDFM t;
    LONG n;

    /* bFormatIndex 0 */
    Begin(1);
    CheckStart(1);
    Format(4, 0, 1, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "checks: a format index 0 is left out");
    Teardown();

    /* bFormatIndex seen before */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 8, 4, 64UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: a repeated format index attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.NumFormats == 1 && c.Format[0].Frame[0].Width == 4, "checks: the repeated format left out, the first kept");
    }
    Teardown();

    /* NV12, I420 and M420 of the wrong bits per pixel, each left out */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 1, "NV12", 16);
    Frame(5, 1, 4, 2, 12UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "checks: an NV12 of 16 bits is left out");
    Teardown();
    Begin(1);
    CheckStart(1);
    Format(4, 1, 1, "I420", 16);
    Frame(5, 1, 4, 2, 12UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "checks: an I420 of 16 bits is left out");
    Teardown();
    Begin(1);
    CheckStart(1);
    Format(4, 1, 1, "M420", 16);
    Frame(5, 1, 4, 2, 12UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "checks: an M420 of 16 bits is left out");
    Teardown();

    /* a frame index 0, above the count, and seen before, each left out */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 3, "YUY2", 16);
    Frame(5, 0, 4, 2, 16UL, 333333UL, 1, one);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    Frame(5, 1, 2, 2, 8UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: a camera of bad frame indices attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].NumFrames == 1 && c.Format[0].Frame[0].Width == 4,
              "checks: the frame index 0, the repeated and the count's frames left out, one kept");
    }
    Teardown();

    /* a frame index above the format's count is left out */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 2, 4, 2, 16UL, 333333UL, 1, one);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: a frame above the count attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].NumFrames == 1 && c.Format[0].Frame[0].Width == 4,
              "checks: the frame above the count left out, its neighbour kept");
    }
    Teardown();

    /* a frame under a format of another subtype is left out */
    Begin(1);
    CheckStart(1);
    Format(6, 1, 2, "MJPG", 0);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    Frame(7, 1, 8, 8, 0UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: a mismatched frame attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].FourCC == WINUSB_FCC_MJPG && c.Format[0].NumFrames == 1 &&
              c.Format[0].Frame[0].Width == 8,
              "checks: the uncompressed frame under MJPEG left out, the MJPEG frame kept");
    }
    Teardown();

    /* a frame whose length is not 26 + 4n or 38 is left out: a discrete frame
       of 38 bytes, which the length check holds to 26 + 4n */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 2, "YUY2", 16);
    P8(38); P8(0x24); P8(5); P8(1); P8(0); P16(4); P16(2); P32(0); P32(0); P32(16UL); P32(333333UL); P8(1); P32(333333UL); P32(0); P32(0);
    Frame(5, 2, 4, 2, 16UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: a malformed-length frame attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].NumFrames == 1 && c.Format[0].Frame[0].Width == 4,
              "checks: the malformed-length frame left out, its neighbour kept");
    }
    Teardown();

    /* dwMinBitRate above dwMaxBitRate is left out */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 2, "YUY2", 16);
    P8(30); P8(0x24); P8(5); P8(1); P8(0); P16(4); P16(2); P32(200); P32(100); P32(16UL); P32(333333UL); P8(1); P32(333333UL);
    Frame(5, 2, 4, 2, 16UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: a reversed bit rate attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].NumFrames == 1 && c.Format[0].Frame[0].Width == 4,
              "checks: the reversed bit rate left out, its neighbour kept");
    }
    Teardown();

    /* a continuous range whose minimum is 0 is left out */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 2, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 0, ivz);
    Frame(5, 2, 4, 2, 16UL, 333333UL, 0, ivc);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: a bad continuous range attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].NumFrames == 1 && c.Format[0].Frame[0].Width == 4,
              "checks: the continuous frame with a minimum of 0 left out, its neighbour kept");
    }
    Teardown();

    /* a continuous range whose maximum is below its minimum is left out */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 2, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 0, ivrev);
    Frame(5, 2, 4, 2, 16UL, 333333UL, 0, ivc);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: a reversed continuous range attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].NumFrames == 1 && c.Format[0].Frame[0].Width == 4,
              "checks: the continuous frame with its maximum below its minimum left out, its neighbour kept");
    }
    Teardown();

    /* a continuous range whose step is 0 is left out */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 2, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 0, ivzero);
    Frame(5, 2, 4, 2, 16UL, 333333UL, 0, ivc);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: a zero-step continuous range attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].NumFrames == 1 && c.Format[0].Frame[0].Width == 4,
              "checks: the continuous frame with a step of 0 left out, its neighbour kept");
    }
    Teardown();

    /* a continuous range whose default is below its minimum is left out */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 2, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 111111UL, 0, ivrange);
    Frame(5, 2, 4, 2, 16UL, 333333UL, 0, ivc);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: a default below its range attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].NumFrames == 1 && c.Format[0].Frame[0].Width == 4,
              "checks: the continuous frame whose default is below its range left out, its neighbour kept");
    }
    Teardown();

    /* a continuous range whose default is above its maximum is left out */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 2, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 1333332UL, 0, ivrange);
    Frame(5, 2, 4, 2, 16UL, 333333UL, 0, ivc);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: a default above its range attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].NumFrames == 1 && c.Format[0].Frame[0].Width == 4,
              "checks: the continuous frame whose default is above its range left out, its neighbour kept");
    }
    Teardown();

    /* a continuous range whose default is not a multiple of its step is left out */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 2, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 444444UL, 0, ivrange);
    Frame(5, 2, 4, 2, 16UL, 333333UL, 0, ivc);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: an off-step default attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].NumFrames == 1 && c.Format[0].Frame[0].Width == 4,
              "checks: the continuous frame whose default is off its step left out, its neighbour kept");
    }
    Teardown();

    /* zero values and duplicates dropped, the rest sorted */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 666666UL, 4, ivd);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: a discrete list with zeros and duplicates attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].Frame[0].NumIntervals == 2 && c.Format[0].Frame[0].Interval[0] == 333333UL &&
              c.Format[0].Frame[0].Interval[1] == 666666UL,
              "checks: the zeros and duplicates dropped, the rest sorted");
    }
    Teardown();

    /* a default absent from the kept values leaves the frame out */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 2, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 111111UL, 2, ivna);
    Frame(5, 2, 4, 2, 16UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: an absent default attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].NumFrames == 1 && c.Format[0].Frame[0].Width == 4,
              "checks: the frame whose default is not among its values left out");
    }
    Teardown();

    /* a shorter value found late pushes the longest out of the public eight */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 100UL, 9, late);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: a late shorter interval attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].Frame[0].NumIntervals == 8 && c.Format[0].Frame[0].Interval[0] == 100 &&
              c.Format[0].Frame[0].Interval[7] == 7000,
              "checks: a shorter interval found late pushes the longest out of the public eight");
    }
    Teardown();

    /* a missing and a mismatched input header are refused */
    Begin(1);
    CheckStart(1);
    Cfg[ChecksCam + 2] = 0;
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "checks: a streaming interface without an input header is refused");
    Teardown();
    Begin(1);
    CheckStart(1);
    Cfg[ChecksCam + 3] = 2;    /* bNumFormats 2 */
    Cfg[ChecksCam + 12] = 1;   /* bControlSize 1: 13 + 2 = 15, not the 13-byte header */
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "checks: a header whose length does not match its counts is refused");
    Teardown();

    /* a two-byte descriptor ends the walk, the earlier frame kept */
    Begin(1);
    CheckStart(1);
    CheckBulk();
    Format(4, 1, 2, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    P8(2); P8(0x24);
    Frame(5, 2, 8, 4, 64UL, 333333UL, 1, one);
    CheckBlock(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: a two-byte descriptor attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].NumFrames == 1 && c.Format[0].Frame[0].Width == 4,
              "checks: a two-byte descriptor ends the walk, the frame before it kept");
    }
    Teardown();

    /* a class frame starting beyond wTotalLength, after a standard endpoint,
       ends the walk and is not published */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 2, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    Cfg[ChecksCam + 4] = (UCHAR)(13 + 27 + 30);   /* the block ends with the first frame */
    Cfg[ChecksCam + 5] = 0;
    CheckBulk();
    Frame(5, 2, 8, 4, 64UL, 333333UL, 1, one);
    CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: a frame beyond the block attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].NumFrames == 1, "checks: the frame starting beyond the block is not published");
    }
    Teardown();

    /* the remaining endpoint checks, each leaving the endpoint out */
    Begin(0);
    CheckStart(0);
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    CheckBlock();
    AltAddr(0, 0x81, 512);
    CheckDone();
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "checks: an isochronous endpoint at alternate 0 is refused");
    Teardown();

    Begin(0);
    FakeLe.Dev.Speed = RDCUCL_SPEED_FULL;
    CheckStart(0);
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    CheckBlock();
    AltAddr(1, 0x81, 0x0800 | 512);
    CheckDone();
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "checks: a full-speed endpoint with two transactions is refused");
    Teardown();

    Begin(0);
    CheckStart(0);
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    CheckBlock();
    AltAddr(1, 0x81, 0x0800 | 512);
    CheckDone();
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "checks: an undersized high-bandwidth endpoint is refused");
    Teardown();

    Begin(0);
    CheckStart(0);
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    CheckBlock();
    AltAddr(1, 0x81, 0x2000 | 512);
    CheckDone();
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "checks: wMaxPacketSize's reserved bits are refused");
    Teardown();

    Begin(0);
    CheckStart(0);
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    CheckBlock();
    AltAddr(1, 0x82, 512);
    CheckDone();
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "checks: an endpoint the header does not name is refused");
    Teardown();

    Begin(0);
    CheckStart(0);
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 4, 2, 16UL, 333333UL, 1, one);
    CheckBlock();
    P8(9); P8(4); P8(1); P8(1); P8(1); P8(0x0E); P8(2); P8(0); P8(0);
    P8(7); P8(5); P8(0x81); P8(0x02); P16(512); P8(0);
    CheckDone();
    CHECK(Attach(0) == RDCUCL_E_PARAM && Inst == NULL, "checks: a bulk endpoint at an alternate other than 0 is refused");
    Teardown();

    /* a frame whose exact size overflows 32 bits is left out at the parse */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 2, "YUY2", 16);
    Frame(5, 1, 65535, 65535, 0UL, 333333UL, 1, one);
    Frame(5, 2, 4, 2, 16UL, 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: an overflowing frame still attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].NumFrames == 1 && c.Format[0].Frame[0].Width == 4,
              "checks: the overflowing frame left out, its neighbour kept");
    }
    Teardown();

    /* a frame of exactly MAX_FRAME_BYTES is kept and starts, the start's size
       check accepting it at the bound */
    Begin(1);
    CheckStart(1);
    Format(4, 1, 1, "YUY2", 16);
    Frame(5, 1, 4096, 2048, (16UL * 1024 * 1024), 333333UL, 1, one);
    CheckBlock(); CheckBulk(); CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: a frame at the exact size bound attaches");
    if (Inst != NULL) {
        c = CamOf();
        CHECK(c.Format[0].NumFrames == 1, "checks: the exact-bound frame kept at the parse");
        Cam.MaxFrame = 0UL; Cam.Payload = 64UL;
        CHECK(Start(0, 0, 0, &st) == RDCUCL_OK && st.MaxFrameSize == (16UL * 1024 * 1024),
              "checks: the exact-bound frame starts, its buffer the bound");
    }
    Teardown();

    /* a descriptor-fed M420 camera through the core, the formats and the conversion */
    Begin(0);
    CheckStart(0);
    Format(4, 1, 1, "M420", 12);
    Frame(5, 1, 4, 2, 12UL, 333333UL, 1, one);
    CheckBlock();
    Alt(1, 128);
    CheckDone();
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "checks: a descriptor-fed M420 camera attaches");
    if (Inst != NULL) {
        static const UCHAR m420[12] = { 81, 81, 41, 41,  81, 81, 41, 41,  90, 240,  240, 110 };
        UCHAR rgb[64];
        c = CamOf();
        CHECK(RdcuVdFmBuild(&c, 0xFFFFFFFFUL, &t) == 2 && t.Entry[0].FourCC == WINUSB_FCC_RGB24 &&
              t.Entry[1].FourCC == WINUSB_FCC_M420 && t.Entry[1].BitsPerPixel == 12,
              "checks: RGB24 and M420 built from the core's description");
        Cam.MaxFrame = 12UL; Cam.Payload = 64UL;
        CHECK(Start(0, 0, 0, &st) == RDCUCL_OK, "checks: the M420 camera started");
        Pay(0, 0, 1, 0, m420, 12);
        DeliverIso(1);
        n = Get(0, 4000);
        CHECK(n == (LONG)(sizeof(WINUSB_VID_FRAME_HDR) + 12) && Hdr->FourCC == WINUSB_FCC_M420,
              "checks: a whole M420 frame delivered");
        CHECK(memcmp(FrameBuf + sizeof(*Hdr), m420, 12) == 0, "checks: its bytes");
        memset(rgb, 0xCC, sizeof(rgb));
        CHECK(RdcuVdFmToRgb24(WINUSB_FCC_M420, m420, 12, rgb, sizeof(rgb), 4, 2) == 24,
              "checks: the M420 frame converted to RGB24");
    }
    Teardown();
}

/* The probe's negotiated answer beyond the refusals already covered (record
   0044, section 22.6): the 1.1 and 1.5 fields going to COMMIT byte for byte,
   an intermediate continuous interval accepted and an off-step one refused,
   a payload of 0, and the three dwMaxVideoFrameSize exceptions. */
static void TestProbeMore(void)
{
    WINUSB_VID_STATUS st;
    RDCUCL_STATUS r;
    char s[200];
    int i;

    /* the 1.5 fields go to COMMIT unchanged, byte for byte */
    Setup(0x0150, 0);
    for (i = 0; i < 48; i++) Cam.Def[i] = (UCHAR)(i + 1);
    r = Start(0, 2, 0, &st);
    CHECK(r == RDCUCL_OK, "probe: a 1.5 camera starts");
    CHECK(memcmp(Log[3].Data + 8, Cam.Def + 8, 10) == 0, "probe: the GET_DEF fields before the frame size reach COMMIT");
    CHECK(memcmp(Log[3].Data + 26, Cam.Def + 26, 22) == 0, "probe: the 1.5 fields beyond 26 bytes go to COMMIT byte for byte");
    CHECK(Log[3].Data[26] == 27 && Log[3].Data[47] == 48, "probe: the 1.5 fields' bytes");
    Teardown();

    /* the 1.1 fields the same, at 34 bytes */
    Setup(0x0110, 0);
    for (i = 0; i < 48; i++) Cam.Def[i] = (UCHAR)(i + 1);
    r = Start(0, 2, 0, &st);
    CHECK(r == RDCUCL_OK, "probe: a 1.1 camera starts");
    CHECK(memcmp(Log[3].Data + 26, Cam.Def + 26, 8) == 0, "probe: the 1.1 fields beyond 26 bytes go to COMMIT byte for byte");
    CHECK(Log[3].Data[26] == 27 && Log[3].Data[33] == 34, "probe: the 1.1 fields' bytes");
    Teardown();

    /* an intermediate continuous interval accepted, an off-step one refused */
    Setup(0x0100, 0);
    Cam.MaxFrame = 16UL; Cam.Payload = 64UL;
    Cam.CurIntervalSet = 1; Cam.CurInterval = 444444UL;
    r = Start(0, 1, 0, &st);
    CHECK(r == RDCUCL_OK && st.Interval == 444444UL, "probe: an intermediate continuous interval accepted");
    Teardown();
    Setup(0x0100, 0);
    Cam.MaxFrame = 16UL; Cam.Payload = 64UL;
    Cam.CurIntervalSet = 1; Cam.CurInterval = 400000UL;
    StartLive = ClFhMemLive;
    r = Start(0, 1, 0, &st);
    Seq(s);
    Refused(r, s, "probe: an off-step interval refused before anything opens");
    Teardown();

    /* a payload of 0 */
    Setup(0x0100, 0);
    Cam.Payload = 0;
    StartLive = ClFhMemLive;
    r = Start(0, 2, 0, &st);
    Seq(s);
    Refused(r, s, "probe: a payload of 0 starts nothing");
    Teardown();

    /* dwMaxVideoFrameSize: 0 and too small are sized by the core, larger
       within the bound sizes the buffer, above the bound is ignored */
    Setup(0x0100, 0);
    Cam.MaxFrame = 0UL; Cam.Payload = 64UL;
    r = Start(0, 2, 0, &st);
    CHECK(r == RDCUCL_OK && st.MaxFrameSize == 16, "probe: a frame size of 0 is sized by the core to the exact size");
    Teardown();
    Setup(0x0100, 0);
    Cam.MaxFrame = 24UL; Cam.Payload = 64UL;
    r = Start(0, 2, 0, &st);
    CHECK(r == RDCUCL_OK && st.MaxFrameSize == 24, "probe: a larger size within the bound sizes the buffer");
    for (i = 0; i < 64; i++) Pat[i] = (UCHAR)(i + 1);
    Pay(0, 0, 1, 0, Pat, 16);
    DeliverIso(1);
    CHECK(Get(0, 4000) > 0 && Hdr->Bytes == 16 && !(Hdr->Flags & 1),
          "probe: the frame's exact size still held against the larger buffer");
    Teardown();
    Setup(0x0100, 0);
    Cam.MaxFrame = 0x1000000UL + 1; Cam.Payload = 64UL;
    r = Start(0, 2, 0, &st);
    CHECK(r == RDCUCL_OK && st.MaxFrameSize == 16, "probe: a size above the bound is ignored");
    Teardown();
}

/* The still bit's remaining paths (record 0044, section 22.5): a frame ended
   by a frame id change, the truncation flag, a restart, a reset, and a
   deferred bulk end. */
static void TestStillMore(void)
{
    WINUSB_VID_STATUS st;
    LONG n;
    int i;
    for (i = 0; i < 64; i++) Pat[i] = (UCHAR)(i + 1);

    /* a frame ended by a frame id change keeps the still bit */
    Setup(0x0100, 0);
    Cam.MaxFrame = 16UL; Cam.Payload = 64UL;
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "still fid: start");
    Pay(0, 0, 0, 0, Pat, 8);
    DeliverIso(1);
    Pay(0, 0, 0, 0, Pat + 8, 8);
    StillBit(0);
    DeliverIso(1);
    Pay(0, 1, 0, 0, Pat, 8);
    DeliverIso(1);
    n = Get(0, 4000);
    CHECK(n > 0 && Hdr->Bytes == 16 && (Hdr->Flags & WINUSB_VID_FRAME_HDR_STILL),
          "still fid: a frame ended by a frame id change keeps the still bit");
    Teardown();

    /* the still bit and the truncation flag are separate */
    Setup(0x0100, 0);
    Cam.MaxFrame = 16UL; Cam.Payload = 64UL;
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "still truncation: start");
    Pay(0, 0, 1, 0, Pat, 16);
    StillBit(0);
    DeliverIso(1);
    n = Get(0, (ULONG)(sizeof(WINUSB_VID_FRAME_HDR) + 8));
    CHECK(n > 0 && (Hdr->Flags & WINUSB_VID_FRAME_HDR_STILL) && (Hdr->Flags & 2),
          "still truncation: the still bit and the truncation flag are separate");
    Teardown();

    /* a restart clears the still bit */
    Setup(0x0100, 0);
    Cam.MaxFrame = 16UL; Cam.Payload = 64UL;
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "still restart: start");
    Pay(0, 0, 0, 0, Pat, 8);
    StillBit(0);
    DeliverIso(1);
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "still restart: started again");
    Pay(0, 0, 1, 0, Pat, 8);
    DeliverIso(1);
    n = Get(0, 4000);
    CHECK(n > 0 && !(Hdr->Flags & WINUSB_VID_FRAME_HDR_STILL), "still restart: the still bit cleared by the restart");
    Teardown();

    /* a reset's restore clears the still bit */
    Setup(0x0100, 0);
    Cam.MaxFrame = 16UL; Cam.Payload = 64UL;
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "still reset: start");
    Pay(0, 0, 0, 0, Pat, 8);
    StillBit(0);
    DeliverIso(1);
    CHECK(DevReset() == RDCUCL_OK, "still reset: the device reset");
    Work();
    Pay(0, 0, 1, 0, Pat, 8);
    DeliverIso(1);
    n = Get(0, 4000);
    CHECK(n > 0 && !(Hdr->Flags & WINUSB_VID_FRAME_HDR_STILL), "still reset: the still bit cleared by the reset's restore");
    Teardown();

    /* a deferred bulk end publishes the still bit */
    Setup(0x0100, 1);
    FakeLe.MaxTransfer = 16;
    Cam.MaxFrame = 0UL; Cam.Payload = 32UL;
    CHECK(Start(1, 1, 0, &st) == RDCUCL_OK, "still bulk: start");
    {
        UCHAR t[16];
        t[0] = 2; t[1] = 0x22;
        memcpy(t + 2, Pat, 14);
        DeliverBulk(t, 16);
        CHECK(Get(0, 4000) == 0, "still bulk: the deferred end held");
        DeliverBulk(Pat + 14, 16);
        n = Get(0, 4000);
        CHECK(n > 0 && (Hdr->Flags & WINUSB_VID_FRAME_HDR_STILL), "still bulk: the deferred bulk end publishes the still bit");
    }
    Teardown();
}

/* The plan runs after the commit and allocations, while the pipe is still empty. */
typedef struct _PLAN_READING {
    RDCUVD_PLAN Plan;
    RDCUCL_STATUS Answer;
    int Calls;
} PLAN_READING;

static RDCUCL_STATUS HearPlan(PVOID context, const RDCUVD_PLAN *plan)
{
    PLAN_READING *seen = (PLAN_READING *)context;
    RDCUCL_PIPE *pipe = PipeOf((UCHAR)(plan->Iso ? 0x81 : 0x82));
    CHECK(ClFhContext() == CLFH_CTX_WORK && ClFhLocksHeld() == 0, "plan: work outside the lock");
    CHECK(NLog > 0 && Log[NLog - 1].Value == 0x0200 && Log[NLog - 1].Req == 1, "plan: commit sent");
    CHECK(pipe != NULL && plan->Pipe == pipe && pipe->Queued == 0 &&
          (ULONG)AltSelected() == plan->Alternate, "plan: selected pipe open, nothing submitted");
    CHECK((ULONG)ClFhMemLive == 1 + plan->Frames + plan->Transfers +
          (plan->Transfers > 6 || plan->Packets > 32),
          "plan: instance, frames, transfer buffers and a table for a larger queue");
    seen->Plan = *plan;
    seen->Calls++;
    return seen->Answer;
}

static void SetVideoHost(ULONG queueMs, ULONG pieces, PLAN_READING *seen)
{
    RDCUVD_HOSTCFG cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.QueueMs = queueMs;
    cfg.Pieces = pieces;
    cfg.Plan = seen != NULL ? HearPlan : NULL;
    cfg.Context = seen;
    CHECK(RdcuVdSetHost(Inst, &cfg) == RDCUCL_OK, "host: settings copied while stopped");
}

static void CheckQueue(ULONG transfers, ULONG packets, ULONG bytes)
{
    RDCUCL_PIPE *p = PipeOf((UCHAR)(packets ? 0x81 : 0x82));
    RDCUCL_XFER *x = Head();
    ULONG i;
    int rows = x != NULL;
    CHECK(p != NULL && p->Caps.Transfers == transfers && p->Caps.MaxPackets == packets &&
          p->Caps.MaxLength == bytes && p->Caps.Interval == 0, "queue: pipe capabilities");
    CHECK(Queued() == transfers, "queue: number of submits");
    for (i = 0; i < transfers && rows; i++, x = (RDCUCL_XFER *)x->Lower[0]) {
        ULONG k, packetBytes = packets ? bytes / packets : 0;
        if (x == NULL) { rows = 0; break; }
        rows = x->Length == bytes && x->PacketCount == packets && (!packets || x->Packets != NULL);
        for (k = 0; rows && k < packets; k++)
            rows = x->Packets[k].Offset == k * packetBytes && x->Packets[k].Length == packetBytes;
    }
    CHECK(rows && x == NULL, "queue: every submitted transfer has the planned length and packet rows");
}

static void TestHostQueue(void)
{
    static const struct {
        ULONG Speed, QueueMs, MaxTransfer, Transfers, Packets;
        UCHAR EpInterval;
    } cases[] = {
        { RDCUCL_SPEED_FULL,   0,    0,  6, 16, 1 },
        { RDCUCL_SPEED_HIGH,   0,    0,  6, 32, 1 },
        { RDCUCL_SPEED_HIGH,   0, 2048,  6, 16, 1 },
        { RDCUCL_SPEED_FULL, 150,    0, 10, 16, 1 },
        { RDCUCL_SPEED_HIGH, 150,    0, 16, 64, 1 },
        { RDCUCL_SPEED_HIGH, 150, 2048, 16, 16, 1 },
        { RDCUCL_SPEED_HIGH, 150, 4096, 16, 32, 1 },
        { RDCUCL_SPEED_HIGH, 150,    0, 10, 32, 3 },
        { RDCUCL_SPEED_HIGH, 150,    0, 16, 64, 0 },
        { RDCUCL_SPEED_FULL, 150,    0, 10, 16, 17 },
        { RDCUCL_SPEED_HIGH,   1,    0,  6, 32, 1 },
        { RDCUCL_SPEED_HIGH, 0xFFFFFFFFUL, 0, 16, 64, 1 }
    };
    WINUSB_VID_STATUS st;
    ULONG i;
    int d;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        Begin(0);
        FakeLe.Dev.Speed = cases[i].Speed;
        if (cases[i].MaxTransfer) FakeLe.MaxTransfer = cases[i].MaxTransfer;
        else FakeLe.NoMaxTransfer = TRUE;
        for (d = 0; d < CfgLen; d += Cfg[d])
            if (Cfg[d + 1] == 5) Cfg[d + 6] = cases[i].EpInterval;
        CHECK(Attach(0) == RDCUCL_OK, "queue: attach");
        if (cases[i].QueueMs) SetVideoHost(cases[i].QueueMs, 0, NULL);
        CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "queue: start");
        CheckQueue(cases[i].Transfers, cases[i].Packets, cases[i].Packets * 128);
        CHECK((ULONG)ClFhMemLive == 4 + cases[i].Transfers +
              (cases[i].Transfers > 6 || cases[i].Packets > 32),
              "queue: only a larger plan allocates a transfer table");
        Teardown();
    }
}

static void TestHostXferMax(void)
{
    static const struct {
        ULONG QueueMs, XferMax, Transfers;
    } cases[] = {
        { 320,  40, 40 },
        { 320,  16, 16 },
        { 320,   0, 16 },
        { 320, 200, 64 },
        { 100,  40, 39 },
        { 320,   2,  2 },
        {   0,   2,  2 }
    };
    WINUSB_VID_STATUS st;
    RDCUVD_HOSTCFG cfg;
    PLAN_READING seen;
    ULONG i;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        CHECK(Setup(0x0100, 0), "transfer limit: attach");
        Cam.Payload = 800;
        FakeLe.MaxTransfer = 21UL * 3072;
        memset(&cfg, 0, sizeof(cfg));
        memset(&seen, 0, sizeof(seen));
        cfg.QueueMs = cases[i].QueueMs;
        cfg.XferMax = cases[i].XferMax;
        cfg.Plan = HearPlan;
        cfg.Context = &seen;
        CHECK(RdcuVdSetHost(Inst, &cfg) == RDCUCL_OK, "transfer limit: configure host");
        CHECK(Start(0, 0, 0, &st) == RDCUCL_OK, "transfer limit: start");
        CheckQueue(cases[i].Transfers, 21, 21UL * 3072);
        CHECK(seen.Calls == 1 && seen.Plan.Iso && seen.Plan.Speed == RDCUCL_SPEED_HIGH &&
              seen.Plan.PacketBytes == 3072 && seen.Plan.EpInterval == 1 &&
              seen.Plan.Transfers == cases[i].Transfers && seen.Plan.Packets == 21 &&
              seen.Plan.QueuedUs == cases[i].Transfers * 21UL * 125,
              "transfer limit: plan reports the allocated queue at one microframe");
        Teardown();
    }
}

static void SawSubmit(RDCUCL_XFER *x) { (void)x; CHECK(0, "plan: refused before any submit"); }

static void TestPlan(void)
{
    WINUSB_VID_STATUS st;
    PLAN_READING seen;
    const RDCUVD_PLAN *p = &seen.Plan;
    int d;

    CHECK(Setup(0x0100, 0), "plan: attach");
    memset(&seen, 0, sizeof(seen));
    SetVideoHost(150, 1, &seen);
    Cam.ChooseFmt = 2; Cam.ChooseFrame = 2; Cam.Payload = 500;
    Cam.CurInterval = 333333; Cam.CurIntervalSet = 1;
    ClFhMemFailAt = 14;                         /* three frames, table, nine transfers, then failure */
    CHECK(Start(0, 0, 666666, &st) == RDCUCL_OK && seen.Calls == 1, "plan: start with a short allocation");
    CHECK(G32(Log[1].Data + 4) == 666666 && Log[1].Data[2] == 1 &&
          G32(Log[NLog - 1].Data + 22) == 500, "plan: camera changed format, interval and payload");
    CHECK(p->FourCC == WINUSB_FCC_MJPG && p->Width == 8 && p->Height == 8 && p->Interval == 333333,
          "plan: negotiated picture");
    CHECK(p->FrameBytes == 65552 && p->FrameAlloc == 69648 && p->Frames == 3, "plan: frame and allocation sizes");
    CHECK(p->Payload == 500 && p->Iso == 1 && p->Alternate == 2 && p->EpInterval == 1 && p->PacketBytes == 512,
          "plan: negotiated payload and endpoint");
    CHECK(p->Packets == 64 && p->Transfers == 9 && p->TransferBytes == 32768 &&
          p->QueuedUs == 72000 && p->Speed == RDCUCL_SPEED_HIGH && Queued() == 9, "plan: actual queue and device speed");
    CHECK(RdcuVdSetHost(Inst, NULL) == RDCUCL_E_BUSY, "host: a running stream keeps its settings");
    CHECK(RdcuVdStop(Inst) == RDCUCL_OK && ClFhMemLive == 1, "plan: partial allocation freed");
    CHECK(RdcuVdSetHost(Inst, NULL) == RDCUCL_OK, "host: NULL restores defaults");
    CHECK(Start(0, 0, 666666, &st) == RDCUCL_OK && seen.Calls == 1, "host: no plan after clearing the settings");
    CheckQueue(6, 32, 16384);
    Teardown();

    CHECK(Setup(0x0100, 0), "refusal: attach");
    memset(&seen, 0, sizeof(seen));
    seen.Answer = RDCUCL_E_NOBW;
    FakeLe.SubmitHook = SawSubmit;
    SetVideoHost(150, 0, &seen);
    ClFhMemFailAt = 4;                          /* three frames, then the table fails */
    CHECK(Start(0, 2, 0, &st) == RDCUCL_E_NOMEM && seen.Calls == 0, "table: allocation failure precedes the plan");
    CHECK(ClFhMemLive == 1 && AltSelected() == 0 && PipesOpen() == 0 &&
          FakeLe.SubmitHook == SawSubmit, "table: failure frees frames and closes the unused pipe");
    CHECK(Start(0, 2, 0, &st) == seen.Answer && seen.Calls == 1, "refusal: Start returns the host's status");
    CHECK(FakeLe.SubmitHook == SawSubmit && AltSelected() == 0 && PipesOpen() == 0 &&
          ClFhMemLive == 1 && !CamOf().Streaming, "refusal: no submits, pipe closed, alternate 0 and no buffers");
    FakeLe.SubmitHook = NULL;
    seen.Answer = RDCUCL_OK;
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK && seen.Calls == 2 && Queued() == 16, "refusal: a new start can succeed");
    Teardown();

    Begin(1);
    Cfg[CfgLen - 1] = 5;                           /* bulk bInterval is still part of the plan */
    CHECK(Attach(0) == RDCUCL_OK, "bulk plan: attach");
    memset(&seen, 0, sizeof(seen));
    SetVideoHost(150, 0, &seen);
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK && seen.Calls == 1, "bulk plan: start");
    CHECK(p->Payload == 64 && p->Iso == 0 && p->Alternate == 0 && p->EpInterval == 5 &&
          p->PacketBytes == 0 && p->Packets == 0 && p->Transfers == 6 && p->TransferBytes == 64 &&
          p->QueuedUs == 0, "bulk plan: queue time does not apply");
    CheckQueue(6, 0, 64);
    Teardown();

    Begin(0);
    FakeLe.Dev.Speed = RDCUCL_SPEED_FULL;
    for (d = 0; d < CfgLen; d += Cfg[d])
        if (Cfg[d + 1] == 5) Cfg[d + 6] = 16;
    CHECK(Attach(0) == RDCUCL_OK, "wide queue time: attach");
    memset(&seen, 0, sizeof(seen));
    SetVideoHost(0xFFFFFFFFUL, 0, &seen);
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK && seen.Calls == 1, "wide queue time: start");
    CHECK(p->Transfers == 16 && p->Packets == 64 && p->EpInterval == 16 &&
          p->QueuedUs == 0xFFFFFFFFUL, "wide queue time: saturation at the API field's bound");
    Teardown();
}

static void TestRestartPlan(void)
{
    WINUSB_VID_STATUS st;
    WINUSB_VID_CONTROL ctl;
    WINUSB_VID_FRAME_HDR hdr;
    PLAN_READING seen;
    int work;

    for (work = 0; work <= 1; work++) {
        CHECK(Setup(0x0100, 0), "restart plan: attach");
        memset(&ctl, 0, sizeof(ctl));
        ctl.Selector = WINUSB_VCTL_BRIGHTNESS;
        memset(&seen, 0, sizeof(seen));
        SetVideoHost(0, 1, &seen);
        CHECK(Start(0, 2, 0, &st) == RDCUCL_OK && seen.Calls == 1, "restart plan: initial start");
        seen.Answer = RDCUCL_E_NOBW;
        FakeLe.SubmitHook = SawSubmit;
        if (work) {
            OnControl = PeerReset;
            CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && seen.Calls == 1 && PipesOpen() == 0,
                  "restart plan: the reset under a call leaves recovery to Work");
        } else {
            CHECK(DevReset() == RDCUCL_OK && seen.Calls == 2, "restart plan: a refusal does not fail reset restore");
        }
        Work();
        CHECK(seen.Calls == 2 && FakeLe.SubmitHook == SawSubmit && !CamOf().Streaming &&
              PipesOpen() == 0 && AltSelected() == 0 && ClFhMemLive == 1,
              "restart plan: the refusal leaves the stream stopped and frees its allocations");
        CHECK(RdcuVdReadFrame(Inst, 0, NULL, 0, &hdr) == RDCUCL_E_PARAM &&
              RdcuVdControl(Inst, &ctl) == RDCUCL_OK, "restart plan: stopped reads and controls are available");

        seen.Answer = RDCUCL_OK;
        CHECK(DevReset() == RDCUCL_OK && seen.Calls == 2, "restart plan: a second reset does not try to restart");
        Work();
        CHECK(FakeLe.SubmitHook == SawSubmit && PipesOpen() == 0, "restart plan: no transfers after the second reset");
        FakeLe.SubmitHook = NULL;
        SetVideoHost(0, 1, &seen);
        CHECK(Start(0, 2, 0, &st) == RDCUCL_OK && seen.Calls == 3 && Queued() == 6,
              "restart plan: an explicit start succeeds");
        Teardown();
    }
}

static void TestLongQueueOrder(void)
{
    WINUSB_VID_STATUS st;
    RDCUCL_PIPE *p;
    RDCUCL_XFER *x;
    ULONG i;

    CHECK(Setup(0x0100, 0), "long queue: attach");
    SetVideoHost(150, 0, NULL);
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK && Queued() == 16, "long queue: start");
    p = PipeOf(0x81);
    if (p == NULL || p->Queued != 16) { Teardown(); return; }
    x = p->Head;
    while (x->Lower[0] != p->Tail) x = (RDCUCL_XFER *)x->Lower[0];
    /* Complete slot 15 first so it must wait past the original six slots. */
    x->Lower[0] = NULL;
    p->Tail->Lower[0] = p->Head;
    p->Head = p->Tail;
    p->Tail = x;
    Pay(0, 0, 1, 0, Pat + 8, 8);
    DeliverIso(1);
    for (i = 0; i < 14; i++) DeliverIso(0);
    CHECK(Readies == 0, "long queue: the last transfer waits for its predecessor");
    Pay(0, 0, 0, 0, Pat, 8);
    FakeLe.RefuseNext = RDCUCL_E_NOBW;
    DeliverIso(1);
    CHECK(Get(0, 4000) == sizeof(*Hdr) + 16 && memcmp(FrameBuf + sizeof(*Hdr), Pat, 16) == 0,
          "long queue: both halves assembled in submit order");
    CHECK(Queued() == 15, "long queue: refused resubmit in slot 14");
    Work();
    CHECK(Queued() == 16, "long queue: Work retries beyond the first six slots");
    CHECK(DevReset() == RDCUCL_OK && Queued() == 0, "long queue: reset drains the pipe");
    Work();
    CHECK(Queued() == 16, "long queue: reset restore resubmits all transfers");
    Teardown();
}

static void TestPieces(void)
{
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h, saved;
    UCHAR out[24];
    ULONG seq;

    CHECK(Setup(0x0100, 0), "pieces: attach");
    SetVideoHost(0, 1, NULL);
    CHECK(RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == RDCUCL_E_PARAM, "pieces: stopped");
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "pieces: start");
    CHECK(RdcuVdReadFrame(Inst, 0, out, 3, &h) == RDCUCL_E_BUSY &&
          RdcuVdReadFrame(Inst, 3, out, 5, NULL) == RDCUCL_E_BUSY, "pieces: no new frame and no hold");
    ClFhAdvance(50);
    Pay(0, 0, 1, 0, Pat, 16);
    StillBit(0);
    DeliverIso(1);
    CHECK(RdcuVdReadFrame(Inst, 0, out, 0, NULL) == RDCUCL_E_PARAM, "pieces: offset zero requires a header");
    CHECK(RdcuVdReadFrame(Inst, 0, NULL, 1, &h) == RDCUCL_E_PARAM, "pieces: a nonzero size requires output");
    CHECK(RdcuVdReadFrame(Inst, 0, out, 3, &h) == 3 && h.Bytes == 16 && h.Sequence == 1 &&
          h.FourCC == WINUSB_FCC_YUY2 && h.Width == 4 && h.Height == 2 &&
          h.TimeMs == RdcuClClockMs() && h.Flags == WINUSB_VID_FRAME_HDR_STILL,
          "pieces: first slice and whole frame header");
    saved = h;
    Pay(0, 1, 1, 0, Pat + 16, 16);
    Pay(1, 0, 1, 0, Pat + 32, 16);
    DeliverIso(2);
    CHECK(RdcuVdReadFrame(Inst, 3, NULL, 1, NULL) == RDCUCL_E_PARAM, "pieces: a later slice also requires output");
    CHECK(RdcuVdReadFrame(Inst, 3, NULL, 0, NULL) == 0, "pieces: a zero-length slice needs no output");
    CHECK(RdcuVdReadFrame(Inst, 17, out, 1, &h) == 0, "pieces: past the end copies zero");
    CHECK(RdcuVdReadFrame(Inst, 3, out + 3, 5, &h) == 5 &&
          RdcuVdReadFrame(Inst, 8, out + 8, 16, &h) == 8 && memcmp(out, Pat, 16) == 0,
          "pieces: the held frame survives two new frames");
    CHECK(h.Bytes == saved.Bytes && h.Sequence == saved.Sequence && h.Flags == saved.Flags &&
          h.TimeMs == saved.TimeMs, "pieces: nonzero offsets leave the header alone");
    CHECK(RdcuVdReadFrame(Inst, 8, out, 1, NULL) == RDCUCL_E_BUSY, "pieces: the last slice releases the hold");
    CHECK(RdcuVdReadFrame(Inst, 0, out, 5, &h) == 5 && h.Sequence == 3 &&
          memcmp(out, Pat + 32, 5) == 0, "pieces: the next reader takes the newest frame");
    CHECK(RdcuVdReadFrame(Inst, 0, out, 5, &h) == RDCUCL_E_BUSY &&
          RdcuVdReadFrame(Inst, 5, out, 1, NULL) == RDCUCL_E_BUSY, "pieces: a new offset zero drops an abandoned hold");

    Pay(0, 1, 1, 0, Pat, 16);
    Pay(1, 0, 1, 0, Pat + 16, 8);
    StillBit(1);
    DeliverIso(2);
    CHECK(Readies == 4, "pieces: a still frame of the wrong length did not notify the host");
    Pay(0, 1, 0, 0, Pat + 16, 8);
    Lost(1);
    Pay(2, 1, 1, 0, Pat + 24, 8);
    DeliverIso(3);
    CHECK(Readies == 4, "pieces: the frame with a lost packet did not notify the host");
    Lost(0);
    Pay(1, 0, 1, 0, Pat + 16, 16);
    DeliverIso(2);
    CHECK(Readies == 4, "pieces: a lost packet before the new FID still spoils the frame");
    CHECK(RdcuVdReadFrame(Inst, 0, out, 4, &h) == 4 && memcmp(out, Pat, 4) == 0 && h.Flags == 0,
          "pieces: the last good frame remains ready");
    seq = h.Sequence;
    CHECK(RdcuVdStop(Inst) == RDCUCL_OK &&
          RdcuVdReadFrame(Inst, 4, out, 4, NULL) == RDCUCL_E_PARAM, "pieces: stop during a hold");
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK &&
          RdcuVdReadFrame(Inst, 4, out, 4, NULL) == RDCUCL_E_BUSY, "pieces: restart has no old hold");
    Pay(0, 0, 1, 0, Pat, 16);
    DeliverIso(1);
    CHECK(RdcuVdReadFrame(Inst, 0, out, 16, &h) == 16 && h.Sequence > seq, "pieces: restart delivers a new frame");
    Teardown();
}

static void TestPieceJpeg(void)
{
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR jpeg[70], out[70];

    CHECK(Setup(0x0100, 0), "piece JPEG: attach");
    SetVideoHost(0, 1, NULL);
    CHECK(Start(1, 1, 0, &st) == RDCUCL_OK, "piece JPEG: start");
    memset(jpeg, 0x55, sizeof(jpeg));
    jpeg[6] = 0xFF; jpeg[7] = 0xD9;
    Pay(0, 0, 1, 0, jpeg, sizeof(jpeg));
    DeliverIso(1);
    CHECK(Readies == 0 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == RDCUCL_E_BUSY,
          "piece JPEG: missing SOI");
    jpeg[0] = 0xFF; jpeg[1] = 0xD8; jpeg[7] = 0x55;
    Pay(0, 1, 1, 0, jpeg, sizeof(jpeg));
    DeliverIso(1);
    CHECK(Readies == 0, "piece JPEG: missing EOI");
    jpeg[5] = 0xFF; jpeg[6] = 0xD9;
    Pay(0, 0, 1, 0, jpeg, sizeof(jpeg));
    DeliverIso(1);
    CHECK(Readies == 0, "piece JPEG: EOI starts just outside the last 64 bytes");
    jpeg[6] = 0xFF; jpeg[7] = 0xD9;
    Pay(0, 1, 1, 0, jpeg, sizeof(jpeg));
    DeliverIso(1);
    CHECK(Readies == 1 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 8 &&
          h.Bytes == 8 && h.Flags == 0 && memcmp(out, jpeg, 8) == 0, "piece JPEG: padding after EOI cut");
    Teardown();
}


static void TestBulkLoss(void)
{
    static const UCHAR sameFid[] = { 2, 1 };
    static const UCHAR good[] = { 2, 2, 0xFF, 0xD8, 0x33, 0xFF, 0xD9 };
    static const UCHAR next[] = { 2, 2, 0xFF, 0xD8, 0x44, 0xFF, 0xD9 };
    static const UCHAR tail[] = { 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0xFF, 0xD9 };
    static const RDCUCL_STATUS loss[] = { RDCUCL_E_IO, RDCUCL_E_SHORT };
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR first[16], out[24];
    ULONG i;
    int pieces;

    memset(first, 0x55, sizeof(first));
    first[0] = 2; first[1] = 3; first[2] = 0xFF; first[3] = 0xD8;
    for (i = 0; i < sizeof(loss) / sizeof(loss[0]); i++) {
        for (pieces = 0; pieces <= 1; pieces++) {
            if (pieces && loss[i] != RDCUCL_E_SHORT) continue;
            CHECK(Setup(0x0100, 1), "bulk loss: attach");
            if (pieces) SetVideoHost(0, 1, NULL);
            FakeLe.MaxTransfer = sizeof(first);
            Cam.Payload = 3 * sizeof(first);
            CHECK(Start(1, 1, 0, &st) == RDCUCL_OK, "bulk loss: start");
            DeliverBulk(good, sizeof(good));
            DeliverBulk(first, sizeof(first));
            CHECK(Readies == 1 && FakeLeComplete(PipeOf(0x82), loss[i], 0), "bulk loss: middle transfer failed");
            DeliverBulk(tail, sizeof(tail));
            if (pieces) {
                CHECK(Readies == 1 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 5 &&
                      h.Sequence == 1 && memcmp(out, good + 2, 5) == 0,
                      "bulk loss: only the previous good frame is ready");
                DeliverBulk(sameFid, sizeof(sameFid));
                DeliverBulk(next, sizeof(next));
                CHECK(Readies == 2 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 5 &&
                      h.Sequence == 2 && memcmp(out, next + 2, 5) == 0,
                      "bulk loss: a new FID and successful short payload resume delivery");
                DeliverBulk(first, sizeof(first));
                CHECK(FakeLeComplete(PipeOf(0x82), loss[i], 0), "bulk loss: failed transfer ended its payload");
                DeliverBulk(sameFid, sizeof(sameFid));
                DeliverBulk(next, sizeof(next));
                CHECK(Readies == 3 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 5 &&
                      h.Sequence == 3 && memcmp(out, next + 2, 5) == 0,
                      "bulk loss: the first header after failure is not taken as continuation data");
            } else {
                /* The default reader keeps issue 0008: the damaged frame is delivered flagged and
                   so is the frame after the failed transfer, whose start the loss may have taken. */
                CHECK(Readies == 1, "bulk loss: default reader holds back nothing before the next frame ID");
                DeliverBulk(next, sizeof(next));
                CHECK(Readies == 3 && RdcuVdTestErrors(Inst) == 2,
                      "bulk loss: default reader flags the damaged frame and the one after the gap");
                CHECK(Get(0, 4000) == (LONG)(sizeof(*Hdr) + 5) && Hdr->Flags == 1 && Hdr->Sequence == 3 &&
                      memcmp(FrameBuf + sizeof(*Hdr), next + 2, 5) == 0,
                      "bulk loss: default reader delivers the frame after the gap flagged");
            }
            Teardown();
        }
    }
}

static void TestBulkLossBoundary(void)
{
    static const UCHAR sameFid[] = { 2, 1 };
    static const UCHAR good[] = { 2, 2, 0xFF, 0xD8, 0x33, 0xFF, 0xD9 };
    static const UCHAR falseHeader[] = { 2, 2, 0xFF, 0xD8, 0x55, 0xFF, 0xD9 };
    static const UCHAR next[] = { 2, 2, 0xFF, 0xD8, 0x44, 0xFF, 0xD9 };
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR first[16], out[8];

    CHECK(Setup(0x0100, 1), "bulk resync: attach");
    SetVideoHost(0, 1, NULL);
    FakeLe.MaxTransfer = sizeof(first);
    Cam.Payload = 3 * sizeof(first);
    CHECK(Start(1, 1, 0, &st) == RDCUCL_OK, "bulk resync: start");

    memset(first, 0x55, sizeof(first));
    first[0] = 2; first[1] = 3; first[2] = 0xFF; first[3] = 0xD8;
    DeliverBulk(good, sizeof(good));
    DeliverBulk(first, sizeof(first));
    CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0), "bulk resync: middle transfer failed");
    DeliverBulk(falseHeader, sizeof(falseHeader));
    CHECK(Readies == 1 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 5 &&
          h.Sequence == 1 && memcmp(out, good + 2, 5) == 0,
          "bulk restart: header-shaped tail leaves the previous frame ready before Work");
    Work();
    CHECK(FakeLe.PipeResets == 1 && Queued() == 6, "bulk restart: short tail cannot prevent restart");
    DeliverBulk(falseHeader, sizeof(falseHeader));   /* the first short tail on the restarted pipe */
    DeliverBulk(sameFid, sizeof(sameFid));
    CHECK(Readies == 1, "bulk restart: first FID after proof is still lost");
    DeliverBulk(next, sizeof(next));
    CHECK(Readies == 2 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 5 &&
          h.Sequence == 2 && h.Flags == 0 && memcmp(out, next + 2, 5) == 0,
          "bulk restart: the next FID delivers a frame");
    Teardown();
}

static void TestBulkLossEmpty(void)
{
    static const UCHAR header[] = { 2, 0x21 };       /* still, FID 1, no frame bytes */
    static const UCHAR sameFid[] = { 2, 1 };
    static const UCHAR good[] = { 2, 2, 0xFF, 0xD8, 0x44, 0xFF, 0xD9 };
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR out[8];

    CHECK(Setup(0x0100, 1), "empty bulk loss: attach");
    SetVideoHost(0, 1, NULL);
    FakeLe.MaxTransfer = 16;
    Cam.Payload = 48;
    CHECK(Start(1, 1, 0, &st) == RDCUCL_OK, "empty bulk loss: start");

    DeliverBulk(header, sizeof(header));
    CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_SHORT, 0), "empty bulk loss: short error ends payload");
    DeliverBulk(sameFid, sizeof(sameFid));
    DeliverBulk(good, sizeof(good));
    CHECK(Readies == 1 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 5 &&
          h.Flags == 0 && memcmp(out, good + 2, 5) == 0,
          "empty bulk loss: the next FID delivers a clean frame");
    Teardown();
}

static void TestIsoLossEmptyEof(void)
{
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR out[16];

    CHECK(Setup(0x0100, 0), "empty iso EOF: attach");
    SetVideoHost(0, 1, NULL);
    CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "empty iso EOF: start");
    Pay(0, 0, 0, 0, NULL, 0);  /* establish FID before the loss */
    Lost(1);
    Lost(2);
    Pay(3, 0, 1, 0, NULL, 0);
    StillBit(3);
    DeliverIso(4);
    CHECK(Readies == 0, "empty iso EOF: no frame published");
    Pay(0, 1, 1, 0, Pat, sizeof(out));
    DeliverIso(1);
    CHECK(Readies == 1 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == sizeof(out) &&
          h.Sequence == 1 && h.Flags == 0 && memcmp(out, Pat, sizeof(out)) == 0,
          "empty iso EOF: the next FID delivers a clean frame");
    Teardown();
}

ULONG RdcuVdTestFlags(RDCUCL_INST *u);

#define TEST_PENDING_EOF 1UL
#define TEST_FID_VALID 2UL
#define TEST_LOSS_OPEN 4UL
#define TEST_RETRY_START 8UL
#define TEST_BULK_PACED 16UL
#define TEST_ALT_ERROR 32UL

static void TestLossAfterEof(int bulk)
{
    static const UCHAR good[] = { 2, 2, 0xFF, 0xD8, 0x33, 0xFF, 0xD9 };
    static const UCHAR soi[] = { 2, 1, 0xFF, 0xD8, 0x55 };
    static const UCHAR eoi[] = { 2, 3, 0xFF, 0xD9 };
    static const UCHAR next[] = { 2, 2, 0xFF, 0xD8, 0x44, 0xFF, 0xD9 };
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR out[8];

    CHECK(Setup(0x0100, bulk), "loss after EOF: attach");
    SetVideoHost(0, 1, NULL);
    CHECK(Start(1, 1, 0, &st) == RDCUCL_OK, "loss after EOF: start");
    if (bulk) {
        DeliverBulk(good, sizeof(good));
        CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_SHORT, 0), "loss after EOF: bulk transfer failed");
        DeliverBulk(soi, sizeof(soi));
        DeliverBulk(eoi, sizeof(eoi));
    } else {
        Pay(0, 0, 1, 0, good + 2, sizeof(good) - 2);
        Lost(1);
        Pay(2, 1, 0, 0, soi + 2, sizeof(soi) - 2);
        Pay(3, 1, 1, 0, eoi + 2, sizeof(eoi) - 2);
        DeliverIso(4);
    }
    CHECK(Readies == 1 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 5 &&
          h.Sequence == 1 && h.Flags == 0 && memcmp(out, good + 2, 5) == 0,
          bulk ? "loss after EOF: bulk keeps the previous good frame" :
                 "loss after EOF: iso keeps the previous good frame");
    CHECK(RdcuVdTestErrors(Inst) == 1, "loss after EOF: the lost frame counts once");
    /* The intact EOF ended the damaged frame, even when the FID stays. */
    if (bulk) {
        DeliverBulk(soi, sizeof(soi));
        DeliverBulk(eoi, sizeof(eoi));
    } else {
        Pay(0, 1, 0, 0, soi + 2, sizeof(soi) - 2);
        Pay(1, 1, 1, 0, eoi + 2, sizeof(eoi) - 2);
        DeliverIso(2);
    }
    CHECK(Readies == 2 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 5 &&
          h.Sequence == 2 && h.Flags == 0 && memcmp(out, soi + 2, 3) == 0 &&
          memcmp(out + 3, eoi + 2, 2) == 0,
          "loss after EOF: a complete frame with the same FID is clean");
    if (bulk) {
        DeliverBulk(next, sizeof(next));
    } else {
        Pay(0, 0, 1, 0, next + 2, sizeof(next) - 2);
        DeliverIso(1);
    }
    CHECK(Readies == 3 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 5 &&
          h.Sequence == 3 && h.Flags == 0 && memcmp(out, next + 2, 5) == 0,
          bulk ? "loss after EOF: bulk recovers on the following FID" :
                 "loss after EOF: iso recovers on the following FID");
    Teardown();
}

/* This camera uses FID 0 for every frame. */
static void FixedFidPayload(int bulk, int eof, int loss)
{
    UCHAR p[] = { 2, 0, 0x33 };
    p[1] = (UCHAR)(eof ? 2 : 0);
    if (bulk) {
        if (loss) CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_SHORT, 0), "fixed FID: bulk loss");
        else DeliverBulk(p, sizeof(p));
    } else {
        if (loss) Lost(0);
        else Pay(0, 0, eof, 0, p + 2, 1);
        DeliverIso(1);
    }
}

static void TestFixedFid(int bulk)
{
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR out[4];
    int cycle, where, clean = 0;
    static const int payloads = 3;

    CHECK(Setup(0x0100, bulk), "fixed FID: attach");
    SetVideoHost(0, 1, NULL);
    for (cycle = 0; cycle <= 1; cycle++) {
        CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "fixed FID: start");
        if (cycle && bulk) {
            FixedFidPayload(bulk, 0, 0);   /* proves the boundary */
            FixedFidPayload(bulk, 1, 0);   /* retires the uncertain FID */
        }
        FixedFidPayload(bulk, 1, 0);
        CHECK(Readies == ++clean, "fixed FID: frame after start");
        for (where = 0; where < payloads; where++) {
            int i;
            ULONG errors = RdcuVdTestErrors(Inst);
            for (i = 0; i < payloads; i++)
                FixedFidPayload(bulk, i == payloads - 1, i == where);
            if (where == payloads - 1) {
                /* The missing EOF leaves the loss open through the next frame. */
                FixedFidPayload(bulk, 0, 0);
                FixedFidPayload(bulk, 1, 0);
            }
            CHECK(Readies == clean && RdcuVdTestErrors(Inst) == errors + 1,
                  "fixed FID: damaged frame stays out and counts once");
            FixedFidPayload(bulk, 1, 0);
            CHECK(Readies == ++clean &&
                  RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 1 &&
                  h.Flags == 0 && out[0] == 0x33, "fixed FID: intact EOF restores delivery");
        }
        CHECK(RdcuVdStop(Inst) == RDCUCL_OK, "fixed FID: stop");
    }
    Teardown();
}

static void TestFrameBasedLoss(int bulk)
{
    static const UCHAR good[] = { 2, 2, 0x11 };
    static const UCHAR a[] = { 2, 1, 0x22 };
    static const UCHAR boundary[] = { 2, 1, 0x22 };
    static const UCHAR bTail[] = { 2, 0, 0x33 };
    static const UCHAR bEnd[] = { 2, 2, 0x44 };
    static const UCHAR next[] = { 2, 3, 0x55 };
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR out[8];

    CHECK(Setup(0x0100, bulk), "frame-based loss: attach");
    SetVideoHost(0, 1, NULL);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "frame-based loss: start H264");
    if (bulk) {
        DeliverBulk(good, sizeof(good));
        DeliverBulk(a, sizeof(a));
        CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0), "frame-based bulk loss: A's EOF missing");
        CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0), "frame-based bulk loss: B's start missing");
        DeliverBulk(boundary, sizeof(boundary));   /* ignored on the failed pipe */
    } else {
        Pay(0, 0, 1, 0, good + 2, sizeof(good) - 2);
        Pay(1, 1, 0, 0, a + 2, sizeof(a) - 2);
        Lost(2);    /* A's EOF */
        Lost(3);    /* B's first payload */
        Pay(4, 0, 0, 0, bTail + 2, sizeof(bTail) - 2);
        Pay(5, 0, 1, 0, bEnd + 2, sizeof(bEnd) - 2);
        DeliverIso(6);
    }
    CHECK(Readies == 1 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 1 &&
          h.Sequence == 1 && h.Flags == 0 && out[0] == good[2],
          bulk ? "frame-based bulk loss: incomplete B leaves the previous good frame ready" :
                 "frame-based iso loss: incomplete B leaves the previous good frame ready");
    if (bulk) {
        Work();
        DeliverBulk(boundary, sizeof(boundary));   /* short tail proves the payload end */
        DeliverBulk(bTail, sizeof(bTail));
        DeliverBulk(bEnd, sizeof(bEnd));
        CHECK(Readies == 1, "frame-based bulk loss: B's tail is not a frame");
        DeliverBulk(next, sizeof(next));
    } else {
        Pay(0, 1, 1, 0, next + 2, sizeof(next) - 2);
        DeliverIso(1);
    }
    CHECK(Readies == 2 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 1 &&
          h.Sequence == 2 && h.Flags == 0 && out[0] == next[2],
          bulk ? "frame-based bulk loss: the frame after B is clean" :
                 "frame-based iso loss: the frame after B is clean");
    Teardown();
}

static void TestFrameBasedLossWithinFid(void)
{
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR out[8];

    CHECK(Setup(0x0100, 0), "frame-based middle loss: attach");
    SetVideoHost(0, 1, NULL);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "frame-based middle loss: start H264");
    Pay(0, 0, 0, 0, Pat, 1);
    Lost(1);
    Pay(2, 0, 0, 0, Pat + 2, 1);
    Pay(3, 0, 1, 0, Pat + 3, 1);
    DeliverIso(4);
    CHECK(Readies == 0, "frame-based middle loss: A remains lost after intact A headers");
    Pay(0, 1, 1, 0, Pat + 4, 1);
    DeliverIso(1);
    CHECK(Readies == 1 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 1 &&
          h.Sequence == 1 && h.Flags == 0 && out[0] == Pat[4],
          "frame-based middle loss: B is delivered");
    Teardown();
}

static void ResetBeforePlan(const char *log)
{
    if (strstr(log, "setting ") == NULL) return;
    ClFhLogHook = NULL;
    CHECK(PipesOpen() == 1, "plan reset: pipe opened before reset");
    PeerReset();
}

static void TestResetBeforePlan(void)
{
    WINUSB_VID_STATUS st;
    PLAN_READING seen;

    CHECK(Setup(0x0100, 0), "plan reset: attach");
    memset(&seen, 0, sizeof(seen));
    SetVideoHost(0, 1, &seen);
    ClFhLogHook = ResetBeforePlan;
    CHECK(Start(0, 2, 0, &st) == RDCUCL_E_BUSY && FakeLe.DevResets == 1, "plan reset: overlapping start is busy");
    CHECK(seen.Calls == 0, "plan reset: lost pipe never reaches the plan");
    CHECK(PipesOpen() == 0 && AltSelected() == 0 && ClFhMemLive == 1 && !CamOf().Streaming,
          "plan reset: start unwinds");
    Work();
    CHECK(seen.Calls == 0 && Queued() == 0, "plan reset: failed start leaves no stream wanted");
    Teardown();
}

typedef struct _PLAN_SELECT_REFUSAL {
    PLAN_READING Seen;
    ULONG SelectFailures;
} PLAN_SELECT_REFUSAL;

static RDCUCL_STATUS RefusePlanAndSelect(PVOID context, const RDCUVD_PLAN *plan)
{
    PLAN_SELECT_REFUSAL *refusal = (PLAN_SELECT_REFUSAL *)context;
    FakeLe.SelectFails = refusal->SelectFailures;
    return HearPlan(&refusal->Seen, plan);
}

static void TestRetryAlternateZero(void)
{
    WINUSB_VID_STATUS st;
    PLAN_SELECT_REFUSAL refusal;
    RDCUVD_HOSTCFG cfg;
    ULONG failures;

    for (failures = 1; failures <= 2; failures++) {
        CHECK(Setup(0x0100, 0), "alternate retry: attach");
        memset(&refusal, 0, sizeof(refusal));
        refusal.Seen.Answer = RDCUCL_E_NOBW;
        refusal.SelectFailures = failures;
        memset(&cfg, 0, sizeof(cfg));
        cfg.Context = &refusal;
        cfg.Plan = RefusePlanAndSelect;           /* also exercises a host with Pieces 0 */
        CHECK(RdcuVdSetHost(Inst, &cfg) == RDCUCL_OK, "alternate retry: configure host");
        CHECK(Start(0, 2, 0, &st) == RDCUCL_E_NOBW && refusal.Seen.Calls == 1 && AltSelected() != 0 &&
              PipesOpen() == 0 && ClFhMemLive == 1, "alternate retry: plan refused and alternate 0 select failed");
        CHECK(Host.Wakes != 0, "alternate retry: start requests Work");
        Work();
        CHECK(WorkResult == RDCUCL_WORK_PASS_DONE && NotBefore == RdcuClClockMs() + 10UL &&
              FakeLe.SelectFails == failures - 1 && AltSelected() != 0,
              "alternate retry: an early Work pass does not consume the retry");
        ClFhSetClock(RdcuClClockMs() + 10UL);
        Work();
        if (failures == 2) {
            CHECK(WorkResult == RDCUCL_WORK_PASS_DONE && NotBefore == RdcuClClockMs() + 10UL &&
                  AltSelected() != 0, "alternate retry: continued refusal schedules a paced retry");
            ClFhSetClock(NotBefore);
            Work();
        }
        CHECK(AltSelected() == 0 && WorkResult == RDCUCL_WORK_IDLE && refusal.Seen.Calls == 1 && Queued() == 0,
              "alternate retry: Work selects alternate 0 without restarting");
        Teardown();
    }
}

static void RefuseOpenCleanup(void)
{
    static int unlocks;
    if (FakeLe.OpenStatus == RDCUCL_OK) {
        ClFhAfterUnlock = NULL;
        FakeLe.SelectFails = 1;
        unlocks = 0;
    } else if (++unlocks > 2) {
        ClFhAfterUnlock = NULL;
        unlocks = 0;
        CHECK(0, "open retry: expected the pipe open before cleanup");
    }
}

static void RefuseStreamOpen(void)
{
    FakeLe.OpenStatus = RDCUCL_E_NOBW;
    ClFhAfterUnlock = RefuseOpenCleanup;
}

static void TestRetryOpenCleanup(void)
{
    WINUSB_VID_STATUS st;
    RDCUVD_HOSTCFG cfg;
    ULONG wakes;
    int xferOnly;

    /* QueueMs alone, then XferMax alone, each enables the host settings */
    for (xferOnly = 0; xferOnly <= 1; xferOnly++) {
        CHECK(Setup(0x0100, 0), "open retry: attach");
        memset(&cfg, 0, sizeof(cfg));
        if (xferOnly) cfg.XferMax = RDCUVD_XFER_MAX;
        else cfg.QueueMs = 1;
        CHECK(RdcuVdSetHost(Inst, &cfg) == RDCUCL_OK, "open retry: configure host");
        OnCommit = RefuseStreamOpen;
        wakes = Host.Wakes;
        CHECK(Start(0, 2, 0, &st) == RDCUCL_E_NOBW && AltSelected() != 0 &&
              PipesOpen() == 0 && ClFhMemLive == 1 && Host.Wakes > wakes,
              "open retry: failed open and cleanup leave Work a retry");
        OnCommit = NULL;
        ClFhAfterUnlock = NULL;
        Work();
        CHECK(WorkResult == RDCUCL_WORK_PASS_DONE && NotBefore == RdcuClClockMs() + 10,
              "open retry: Work observes the deadline");
        ClFhSetClock(RdcuClClockMs() + 10);
        Work();
        CHECK(AltSelected() == 0 && Queued() == 0, "open retry: Work selects alternate 0");
        Teardown();
    }
}

/* Full payloads need a second header at the committed spacing, with the
   learned shape and a new FID. */
static void TestFullSplitBulkLoss(void)
{
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    PLAN_READING seen;
    UCHAR first[512], tail[512], falseHdr[512], out[1024];

    CHECK(Setup(0x0100, 1), "full split bulk: attach");
    memset(&seen, 0, sizeof(seen));
    SetVideoHost(0, 1, &seen);
    FakeLe.MaxTransfer = sizeof(first);
    Cam.Payload = 1024;
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK && seen.Plan.Payload == 1024 &&
          seen.Plan.TransferBytes == 512, "full split bulk: start H264");
    memset(first, 0x33, sizeof(first));
    memset(tail, 0x44, sizeof(tail));
    memset(falseHdr, 0x55, sizeof(falseHdr));
    first[0] = 7; first[1] = 0x86;               /* PTS with a padded header */
    falseHdr[0] = 6; falseHdr[1] = 0x87;         /* PTS, flipped FID, wrong learned length */
    DeliverBulk(first, sizeof(first));
    CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0), "full split bulk: failed continuation");
    DeliverBulk(first, sizeof(first));
    DeliverBulk(tail, sizeof(tail));
    CHECK(Readies == 0, "full split bulk: completions on the failed pipe are withheld");
    Work();
    CHECK(seen.Calls == 2 && Queued() == 6, "full split bulk: Work restarts the wanted stream");

    DeliverBulk(first, sizeof(first));
    first[1] ^= 1;
    DeliverBulk(first, sizeof(first));            /* otherwise matching header too early */
    DeliverBulk(falseHdr, sizeof(falseHdr));      /* right place, wrong length */
    DeliverBulk(tail, sizeof(tail));
    CHECK(Readies == 0, "full split bulk: early and wrong-length headers cannot prove alignment");

    DeliverBulk(first, sizeof(first));
    DeliverBulk(tail, sizeof(tail));
    DeliverBulk(first, sizeof(first));            /* same FID */
    DeliverBulk(tail, sizeof(tail));
    CHECK(Readies == 0, "full split bulk: matching same-FID headers are withheld");

    falseHdr[1] ^= 1;
    DeliverBulk(falseHdr, sizeof(falseHdr));      /* toggles FID, still has the wrong shape */
    DeliverBulk(tail, sizeof(tail));
    CHECK(Readies == 0, "full split bulk: same FID did not admit a wrong-shape toggle");
    DeliverBulk(first, sizeof(first));
    DeliverBulk(tail, sizeof(tail));
    first[1] ^= 1;
    DeliverBulk(first, sizeof(first));
    DeliverBulk(tail, sizeof(tail));
    CHECK(Readies == 1 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 1017 &&
          h.Sequence == 1 && h.Flags == 0 && memcmp(out, first + 7, 505) == 0 &&
          memcmp(out + 505, tail, 512) == 0, "full split bulk: intact new FID proves alignment");
    Teardown();
}

static void TestBulkUnlearnedHeader(void)
{
    WINUSB_VID_STATUS st;
    UCHAR full[512];

    CHECK(Setup(0x0100, 1), "unlearned bulk header: attach");
    SetVideoHost(0, 1, NULL);
    Cam.Payload = sizeof(full);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "unlearned bulk header: start");
    CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0), "unlearned bulk header: loss before a header");
    Work();

    memset(full, 0x55, sizeof(full));
    full[0] = 3; full[1] = 2;
    DeliverBulk(full, sizeof(full));
    full[1] ^= 1;
    DeliverBulk(full, sizeof(full));
    CHECK(Readies == 0, "unlearned bulk header: length must exactly match optional fields");

    full[0] = 2;
    DeliverBulk(full, sizeof(full));
    full[1] ^= 1;
    DeliverBulk(full, sizeof(full));
    CHECK(Readies == 1, "unlearned bulk header: two exact shapes with a toggle prove alignment");
    Teardown();
}

static void TestBulkPacketEnd(void)
{
    static const UCHAR a[] = { 2, 2, 0x11, 0x11 };
    static const UCHAR b[] = { 2, 3, 0x22, 0x22 };
    static const UCHAR c[] = { 2, 2, 0x33, 0x33 };
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR out[4];
    int shortError;

    for (shortError = 0; shortError <= 1; shortError++) {
        CHECK(Setup(0x0100, 1), "bulk packet end: attach");
        SetVideoHost(0, 1, NULL);
        Cam.Payload = sizeof(a);
        CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "bulk packet end: start");
        DeliverBulk(a, sizeof(a));
        CHECK(Readies == 1 && RdcuVdStop(Inst) == RDCUCL_OK &&
              Start(2, 0, 0, &st) == RDCUCL_OK, "bulk packet end: host restart");
        if (shortError)
            CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_SHORT, 0), "bulk packet end: short error proves end");
        else DeliverBulk(a, sizeof(a));          /* full transfer, short USB packet */
        DeliverBulk(b, sizeof(b));               /* first FID after proof is lost */
        CHECK(Readies == 1, "bulk packet end: no frame given during proof");
        DeliverBulk(c, sizeof(c));
        CHECK(Readies == 2 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 2 &&
              h.Flags == 0 && memcmp(out, c + 2, 2) == 0, "bulk packet end: clean FID after proof");
        Teardown();
    }
}

static void TestBulkSplitBoundaries(void)
{
    static const UCHAR sameFid[] = { 2, 0 };
    static const UCHAR frame[] = { 2, 3, 0x33 };
    static const UCHAR eof[] = { 2, 2, 0x44 };
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR data[513], out[1100];
    int which;

    for (which = 0; which < 4; which++) {
        CHECK(Setup(0x0100, 1), "split boundary: attach");
        SetVideoHost(0, 1, NULL);
        FakeLe.MaxTransfer = which == 2 ? 513 : 512;
        Cam.Payload = 1536;
        CHECK(Start(2, 0, 0, &st) == RDCUCL_OK && Head() != NULL &&
              Head()->Length == FakeLe.MaxTransfer, "split boundary: start");
        memset(data, 0x55, sizeof(data));
        data[0] = (UCHAR)(which == 1 ? 1 : 2);
        data[1] = 2;
        DeliverBulk(data, (int)FakeLe.MaxTransfer);
        switch (which) {
        case 0:
            CHECK((RdcuVdTestFlags(Inst) & 7) == (TEST_PENDING_EOF | TEST_FID_VALID),
                  "split boundary: EOF is held on a known FID");
            CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_SHORT, 0), "split boundary: short error");
            CHECK((RdcuVdTestFlags(Inst) & 7) == (TEST_FID_VALID | TEST_LOSS_OPEN),
                  "split boundary: short error drops the held EOF and opens a loss on its FID");
            DeliverBulk(sameFid, sizeof(sameFid));
            DeliverBulk(frame, sizeof(frame));
            CHECK(RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 1 && out[0] == frame[2],
                  "split boundary: a short error clears the remainder before the first header");
            break;
        case 1:
            DeliverBulk(eof, sizeof(eof));       /* short continuation looks like EOF */
            DeliverBulk(eof, sizeof(eof));       /* the actual EOF retires the lost frame */
            CHECK(Readies == 0 && RdcuVdTestErrors(Inst) == 1,
                  "split boundary: a malformed header keeps its continuation out of the parser");
            DeliverBulk(eof, sizeof(eof));
            CHECK(RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 1 && out[0] == eof[2],
                  "split boundary: an intact frame follows the lost split payload");
            break;
        case 2:
            CHECK(RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 511,
                  "split boundary: a full request with a short packet at its end finishes EOF");
            break;
        case 3: {
            /* Use the fake descriptor to end a full-size continuation on
               a short packet without ending the first transfer that way. */
            ULONG off = (ULONG)(PipeOf(0x82)->Endpoint - Cfg);
            CHECK(Readies == 0, "split boundary: EOF is held");
            Cfg[off + 5] = 4;                  /* 512-byte request, 1024-byte packet */
            DeliverBulk(data, 512);
            Cfg[off + 5] = 2;
            CHECK(RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 1022,
                  "split boundary: packet end releases a held EOF before the commitment");
            break;
        }
        }
        Teardown();
    }
}

static void TestLossMarksAtStart(void)
{
    static const UCHAR frame[] = { 2, 2, 0x33 };
    WINUSB_VID_STATUS st;

    CHECK(Setup(0x0100, 0), "loss marks: attach iso");
    SetVideoHost(0, 1, NULL);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "loss marks: iso start");
    Pay(0, 0, 0, 0, Pat, 1);
    Lost(1);
    DeliverIso(2);
    CHECK(RdcuVdStop(Inst) == RDCUCL_OK && Start(2, 0, 0, &st) == RDCUCL_OK,
          "loss marks: iso stop and start with a loss still open");
    CHECK(!(RdcuVdTestFlags(Inst) & TEST_LOSS_OPEN), "loss marks: start closes the old run");
    Pay(0, 0, 0, 0, Pat, 1);
    Pay(1, 1, 1, 0, Pat + 1, 1);
    DeliverIso(2);
    CHECK(Readies == 2 && RdcuVdTestErrors(Inst) == 0,
          "loss marks: a new stream clears the old open loss run");
    Teardown();

    CHECK(Setup(0x0100, 1), "loss marks: attach bulk");
    SetVideoHost(0, 1, NULL);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "loss marks: bulk start");
    CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0) && RdcuVdTestErrors(Inst) == 1,
          "loss marks: old bulk failure counted");
    CHECK(DevReset() == RDCUCL_OK, "loss marks: reset after bulk failure");
    Work();
    CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_SHORT, 0), "loss marks: new short error");
    DeliverBulk(frame, sizeof(frame));
    CHECK(Readies == 0 && RdcuVdTestErrors(Inst) == 2,
          "loss marks: a new stream clears the old error count mark");
    Teardown();
}

/* Model the wire independently of the host transfer queue. In particular,
   closing a pipe cannot discard bytes still on the camera's side. */
#define CAMERA_PACKET 512
#define CAMERA_TRANSFER (2 * CAMERA_PACKET)
#define CAMERA_PAYLOAD_UNEVEN (3 * CAMERA_PACKET)
#define CAMERA_PAYLOAD_MAX (3 * CAMERA_TRANSFER)
#define CAMERA_FRAMES 24
#define CAMERA_HEADER 6

static struct {
    UCHAR Payloads[CAMERA_FRAMES * 2][CAMERA_PAYLOAD_MAX];
    int Lengths[CAMERA_FRAMES * 2];
    int Payload, Offset;
    int Restarts, Short;
    ULONG HaltClears;
} Wire;

static void WireCommit(void)
{
    if (Wire.Restarts && FakeLe.PipeResets != Wire.HaltClears) {
        /* This camera reacts to a halt clear followed by a commit. */
        Wire.Payload += 2 - Wire.Payload % 2;
        Wire.Offset = 0;
    }
    Wire.HaltClears = FakeLe.PipeResets;
}

static void WireHeader(int i, int fid, int eof, int variable, int first)
{
    UCHAR *data = Wire.Payloads[i];
    data[0] = (UCHAR)(variable ? (first ? 12 : 2) : CAMERA_HEADER);
    data[1] = (UCHAR)(0x80 | (variable ? (first ? 0x0C : 0) : 4) | fid | (eof ? 2 : 0));
}

static void WireInit(int restarts, int payload, int shortEnd, int variable)
{
    int i, j, len;
    /* One grayscale pixel, with DC zero and an end-of-block AC code. */
    static const UCHAR jpeg[] = {
        0xFF, 0xD8, 0xFF, 0xDB, 0x00, 0x43, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01,
        0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01,
        0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01,
        0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01,
        0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01,
        0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0xFF,
        0xC0, 0x00, 0x0B, 0x08, 0x00, 0x01, 0x00, 0x01, 0x01, 0x01, 0x11, 0x00,
        0xFF, 0xC4, 0x00, 0x26, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x01,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0xFF, 0xDA, 0x00, 0x08, 0x01, 0x01, 0x00, 0x00,
        0x3F, 0x00, 0x3F, 0xFF, 0xD9
    };
    memset(&Wire, 0, sizeof(Wire));
    Wire.Restarts = restarts;
    Wire.Short = shortEnd && payload != CAMERA_PAYLOAD_UNEVEN;
    FakeLe.MaxTransfer = CAMERA_TRANSFER;
    Cam.Payload = payload;
    for (i = 0; i < CAMERA_FRAMES * 2; i++) {
        UCHAR *data = Wire.Payloads[i];
        int fid = (i / 2) & 1;
        if (payload == CAMERA_PAYLOAD_UNEVEN) {
            /* A full first payload spills into the last one every fourth frame. */
            len = i % 8 == 2 ? payload : CAMERA_TRANSFER - 17;
        } else {
            /* Alternate a nonzero short packet with a separate ZLP. */
            len = payload - (shortEnd && !(i & 1) ? 17 : 0);
        }
        Wire.Lengths[i] = len;
        memset(data, 0x30 + i, payload);
        WireHeader(i, fid, i & 1, variable, !(i & 1));
        for (j = CAMERA_PACKET; j < payload; j += CAMERA_PACKET) {
            int hl = payload == CAMERA_PAYLOAD_UNEVEN ? CAMERA_HEADER : 2;
            /* A changed FID and EOF in continuation bytes and an embedded
               JPEG. The uneven payloads even match the real header shape. */
            data[j] = (UCHAR)hl;
            data[j + 1] = (UCHAR)((hl == CAMERA_HEADER ? 0x86 : 0x82) | (fid ^ 1));
            memcpy(data + j + hl, jpeg, sizeof(jpeg));
        }
    }
    OnCommit = WireCommit;
}

static int WirePacket(UCHAR *out)
{
    int n;
    if (Wire.Payload >= CAMERA_FRAMES * 2) {
        CHECK(0, "camera model: payload supply exhausted");
        return 0;
    }
    n = Wire.Lengths[Wire.Payload] - Wire.Offset;
    if (n > CAMERA_PACKET) n = CAMERA_PACKET;
    if (n && out != NULL) memcpy(out, Wire.Payloads[Wire.Payload] + Wire.Offset, n);
    Wire.Offset += n;
    if (n < CAMERA_PACKET || (!Wire.Short && Wire.Offset == Wire.Lengths[Wire.Payload])) {
        Wire.Payload++;
        Wire.Offset = 0;
    }
    return n;
}

static void WireTransfer(RDCUCL_STATUS status, int packets)
{
    RDCUCL_XFER *x = Head();
    ULONG len = 0;
    int n;
    if (x == NULL) {
        CHECK(0, "camera model: expected a queued transfer");
        return;
    }
    while (packets-- > 0 && len < x->Length) {
        n = WirePacket((UCHAR *)x->Buffer + len);
        len += (ULONG)n;
        if (n < CAMERA_PACKET) break;
    }
    CHECK(FakeLeComplete(PipeOf(0x82), status, len), "camera model: transfer completes");
}

static int WireRead(void)
{
    WINUSB_VID_FRAME_HDR h;
    UCHAR out[CAMERA_PAYLOAD_MAX * 2];
    LONG n = RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h);
    int i, sent = Wire.Payload;
    if (sent < CAMERA_FRAMES * 2 && Wire.Offset == Wire.Lengths[sent]) sent++;
    if (n == RDCUCL_E_BUSY) return 0;
    CHECK(n > 0 && h.Flags == 0 && h.Bytes == (ULONG)n, "camera model: frame has clean metadata");
    for (i = 0; i < sent / 2 && i < CAMERA_FRAMES; i++) {
        const UCHAR *a = Wire.Payloads[2 * i], *b = Wire.Payloads[2 * i + 1];
        int first = Wire.Lengths[2 * i] - a[0];
        int last = Wire.Lengths[2 * i + 1] - b[0];
        if (n == first + last && memcmp(out, a + a[0], first) == 0 &&
            memcmp(out + first, b + b[0], last) == 0)
            return 1;
    }
    CHECK(0, "camera model: every byte belongs to one complete frame sent");
    return 0;
}

/* Honor host wakes and timed Work passes. An incidental call must not make
   a recovery test pass if the completion forgot to wake Work. */
static int WorkOnWake(ULONG *seen)
{
    if (Host.Wakes == *seen) return 0;
    *seen = Host.Wakes;
    Work();
    return 1;
}

static void TestWireCameraCase(int restarts, int payload, int shortEnd, int fault, int packets,
                               int hostStop, int variable)
{
    WINUSB_VID_STATUS st;
    ULONG wakes;
    int i, reads = 0, aligned;

    CHECK(Setup(0x0100, 1), "camera model: attach");
    WireInit(restarts, payload, shortEnd, variable);
    SetVideoHost(0, 1, NULL);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "camera model: start");
    while (Wire.Payload < 2 && Head() != NULL) {
        WireTransfer(RDCUCL_OK, 2);
        reads += WireRead();
    }
    CHECK(reads == 1, "camera model: initial start takes the first frame");
    for (i = 0; payload > CAMERA_TRANSFER && i < fault; i++) WireTransfer(RDCUCL_OK, 2);
    wakes = Host.Wakes;
    if (hostStop) {
        /* One packet on the wire in a transfer the host cancels. */
        WirePacket(NULL);
        CHECK(RdcuVdStop(Inst) == RDCUCL_OK && Start(2, 0, 0, &st) == RDCUCL_OK,
              "camera model: host stops mid-payload and starts again");
    } else {
        WireTransfer(RDCUCL_E_IO, packets);
        CHECK(Host.Wakes > wakes && Queued() == 5, "camera model: loss wakes Work without resubmitting");
        CHECK(WorkOnWake(&wakes) && Queued() == 6 && FakeLe.PipeResets == 1,
              "camera model: wake restarts the pipe");
    }
    aligned = Wire.Offset % CAMERA_TRANSFER == 0;
    reads = 0;
    for (i = 0; i < 24 && Head() != NULL; i++) {
        WireTransfer(RDCUCL_OK, 2);
        reads += WireRead();
    }
    if (variable && !shortEnd)
        CHECK(reads == 0, "camera model: varying headers and no short packet cannot prove alignment");
    else if (restarts || shortEnd || aligned)
        CHECK(reads > 0, "camera model: frames resume within 24 transfers");
    else
        CHECK(reads == 0, "camera model: offset full packets cannot prove alignment");

    if (hostStop) {
        Wire.Payload = 0;
        Wire.Offset = 0;
        Wire.HaltClears = FakeLe.PipeResets;
        CHECK(DevReset() == RDCUCL_OK && WorkOnWake(&wakes) && Queued() == 6,
              "camera model: reset restores the stream and queues transfer work");
        reads = 0;
        while (Wire.Payload < 2 && Head() != NULL) {
            WireTransfer(RDCUCL_OK, 2);
            reads += WireRead();
        }
        CHECK(reads == 1, "camera model: first start after a device reset takes the first frame");
    }
    Teardown();
}

/* The usb-uvc test camera's bulk stream as the DOS reading saw it: the probe gives a 32,768
   byte payload and each payload carries its own 12 byte header (EOH, SCR and PTS), so a frame
   is full payloads of exactly 32,768 bytes, which end on no short packet, and a last,
   shorter one with the end bit. Two frames: the test camera's first, 640 by 480 YUY2 (614,400
   bytes, 19 payloads), and the 160 by 120 mode the usb-uvc model offers (38,400 bytes, two
   payloads), the frame descriptor changed to it. The host's transfers are the payload's size
   or a layer below's smaller limit. */
#define UVC_PAYLOAD 32768UL
#define UVC_HDR 12UL
#define UVC_PAYLOADS_MAX 19
static UCHAR UvcData[UVC_PAYLOADS_MAX][UVC_PAYLOAD];
static ULONG UvcLen[UVC_PAYLOADS_MAX];
static int UvcPayload, UvcCount;
static ULONG UvcOffset;

static void UvcInit(ULONG frame)
{
    int i;
    ULONG left = frame;
    memset(UvcData, 0, sizeof(UvcData));
    UvcCount = (int)((frame + UVC_PAYLOAD - UVC_HDR - 1) / (UVC_PAYLOAD - UVC_HDR));
    for (i = 0; i < UvcCount; i++) {
        ULONG n = left > UVC_PAYLOAD - UVC_HDR ? UVC_PAYLOAD - UVC_HDR : left;
        UvcData[i][0] = (UCHAR)UVC_HDR;
        UvcData[i][1] = (UCHAR)(0x8C | 1 | (i == UvcCount - 1 ? 2 : 0));
        memset(UvcData[i] + UVC_HDR, 0x40 + i, n);
        UvcLen[i] = n + UVC_HDR;
        left -= n;
    }
    UvcPayload = 0;
    UvcOffset = 0;
}

static ULONG UvcFill(UCHAR *out, ULONG room)
{
    ULONG len = 0;
    while (len < room) {
        ULONG n = UvcLen[UvcPayload] - UvcOffset;
        if (n > CAMERA_PACKET) n = CAMERA_PACKET;
        if (n > room - len) break;
        memcpy(out + len, UvcData[UvcPayload] + UvcOffset, n);
        len += n;
        UvcOffset += n;
        if (UvcOffset == UvcLen[UvcPayload]) {
            int k;
            UvcOffset = 0;
            if (++UvcPayload == UvcCount) {
                UvcPayload = 0;
                for (k = 0; k < UvcCount; k++) UvcData[k][1] ^= 1;          /* the next frame's FID */
            }
        }
        if (n < CAMERA_PACKET) break;
    }
    return len;
}

/* the test camera with its first frame descriptor (640 by 480) changed to w by h, maxframe bytes */
static int UvcSetup(int w, int h, ULONG frame)
{
    int k, hit = 0;
    Begin(1);
    Build(0x0110, 1);
    for (k = 0; k + 22 < CfgLen; k++) {
        if (Cfg[k + 1] == 0x24 && Cfg[k + 2] == 5 && Cfg[k + 3] == 1 && Cfg[k + 5] == 0x80 && Cfg[k + 6] == 0x02 &&
            Cfg[k + 7] == 0xE0 && Cfg[k + 8] == 0x01) {
            Cfg[k + 5] = (UCHAR)w; Cfg[k + 6] = (UCHAR)(w >> 8);
            Cfg[k + 7] = (UCHAR)h; Cfg[k + 8] = (UCHAR)(h >> 8);
            Cfg[k + 17] = (UCHAR)frame; Cfg[k + 18] = (UCHAR)(frame >> 8);
            Cfg[k + 19] = (UCHAR)(frame >> 16); Cfg[k + 20] = (UCHAR)(frame >> 24);
            hit++;
        }
    }
    CHECK(hit == 1, "usb-uvc bulk: the first frame descriptor found");
    FakeLe.ConfigLength = (ULONG)CfgLen;
    return Attach(0) == RDCUCL_OK && Inst != NULL;
}

static void TestUvcBulkFrame(int w, int h, ULONG frame, ULONG limit)
{
    WINUSB_VID_STATUS st;
    int i, frames = 0;
    static UCHAR out[614400UL + 64];
    CHECK(UvcSetup(w, h, frame), "usb-uvc bulk: attach");
    UvcInit(frame);
    Cam.MaxFrame = frame;
    Cam.Payload = UVC_PAYLOAD;
    FakeLe.MaxTransfer = limit;
    SetVideoHost(0, 1, NULL);
    CHECK(Start(0, 0, 0, &st) == RDCUCL_OK, "usb-uvc bulk: start");
    for (i = 0; i < 1500 && Head() != NULL && frames < 3; i++) {
        RDCUCL_XFER *x = Head();
        ULONG len = UvcFill((UCHAR *)x->Buffer, x->Length);
        WINUSB_VID_FRAME_HDR hdr;
        LONG n;
        CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_OK, len), "usb-uvc bulk: transfer completes");
        n = RdcuVdReadFrame(Inst, 0, out, sizeof(out), &hdr);
        if (n > 0) {
            frames++;
            CHECK((ULONG)n == frame && out[0] == 0x40 && out[frame - 1] == 0x40 + UvcCount - 1,
                  "usb-uvc bulk: the frame is every payload's data without its header");
        }
    }
    CHECK(frames == 3, "usb-uvc bulk: frames of whole payloads arrive from the first start");
    Teardown();
}

static void TestWireCamera(void)
{
    static const int payloads[] = { CAMERA_TRANSFER, CAMERA_PAYLOAD_MAX, CAMERA_PAYLOAD_UNEVEN };
    int restarts, pi, shortEnd, fault, packets, variable;
    for (variable = 0; variable <= 1; variable++)
        for (restarts = 0; restarts <= 1; restarts++)
            for (pi = 0; pi < (int)(sizeof(payloads) / sizeof(payloads[0])); pi++)
                for (shortEnd = payloads[pi] == CAMERA_PAYLOAD_UNEVEN; shortEnd <= 1; shortEnd++) {
                    TestWireCameraCase(restarts, payloads[pi], shortEnd, 1, 0, 1, variable);
                    for (fault = 0; fault < 3; fault++)
                        for (packets = 0; packets <= 2; packets++)
                            TestWireCameraCase(restarts, payloads[pi], shortEnd, fault, packets, 0, variable);
                }
}

static void WireRefuseSecondSubmit(RDCUCL_XFER *x)
{
    CHECK(Head() == x && Queued() == 1, "camera model: first submit accepted");
    CHECK(WirePacket(NULL) == CAMERA_PACKET, "camera model: first transfer consumed a packet");
    FakeLe.RefuseNext = RDCUCL_E_BUSY;
}

static void TestWirePartialStart(void)
{
    WINUSB_VID_STATUS st;
    int i, reads = 0;

    CHECK(Setup(0x0100, 1), "camera model: attach for partial start");
    WireInit(0, CAMERA_TRANSFER, 1, 1);
    SetVideoHost(0, 1, NULL);
    FakeLe.AcceptedHook = WireRefuseSecondSubmit;
    CHECK(Start(2, 0, 0, &st) == RDCUCL_E_BUSY && Queued() == 0 && FakeLe.PipeResets == 1,
          "camera model: second submit refused and first drained");
    CHECK(Wire.Payload == 0 && Wire.Offset == CAMERA_PACKET &&
          Start(2, 0, 0, &st) == RDCUCL_OK, "camera model: start again mid-payload");
    WireTransfer(RDCUCL_OK, 2);
    CHECK(WireRead() == 0 && Readies == 0, "camera model: partial start requires alignment proof");
    for (i = 0; i < 8; i++) {
        WireTransfer(RDCUCL_OK, 2);
        reads += WireRead();
    }
    CHECK(reads > 0, "camera model: complete frames follow a partial start");
    Teardown();
}

static void TestWireFullPayloads(int payload)
{
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR out[4 * CAMERA_PAYLOAD_MAX];
    int i, before, frame = 0;
    LONG n;
    ULONG offset;

    CHECK(Setup(0x0100, 1), "camera model: attach for several full payloads");
    WireInit(0, payload, 0, 1);
    for (i = 0; i < 24; i++) {
        int last = i % 4 == 3;
        Wire.Lengths[i] = last ? CAMERA_PACKET - 17 : payload;
        WireHeader(i, (i / 4) & 1, last, 1, i % 4 == 0);
    }
    SetVideoHost(0, 1, NULL);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK && Head() != NULL &&
          Head()->Length == CAMERA_TRANSFER,
          "camera model: several full payloads use 1024-byte transfers");
    for (i = 0; i < 80 && Wire.Payload < 24 && Head() != NULL; i++) {
        before = Wire.Payload / 4;
        WireTransfer(RDCUCL_OK, 2);
        n = RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h);
        if (Wire.Payload / 4 == before) {
            CHECK(n == RDCUCL_E_BUSY && Readies == frame,
                  "camera model: no frame before the last short payload");
        } else {
            int j;
            offset = 0;
            CHECK(n == (LONG)(3 * payload + CAMERA_PACKET - 17 - 12 - 3 * 2) &&
                  h.Bytes == (ULONG)n && h.Flags == 0 && h.Sequence == (ULONG)(frame + 1),
                  "camera model: every frame is delivered in order with clean metadata");
            for (j = 4 * before; j < 4 * before + 4; j++) {
                const UCHAR *data = Wire.Payloads[j];
                int bytes = Wire.Lengths[j] - data[0];
                CHECK(n > 0 && (ULONG)n >= offset + bytes &&
                      memcmp(out + offset, data + data[0], bytes) == 0,
                      "camera model: all bytes of the payload are delivered");
                offset += bytes;
            }
            frame++;
        }
    }
    CHECK(frame == 6 && Readies == 6 && RdcuVdTestErrors(Inst) == 0,
          "camera model: six complete frames and no errors");
    Teardown();
}

static void TestWireOverrun(void)
{
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR data[CAMERA_TRANSFER], out[32];

    CHECK(Setup(0x0100, 1), "camera overrun: attach");
    Cam.Payload = CAMERA_PAYLOAD_UNEVEN;
    FakeLe.MaxTransfer = CAMERA_TRANSFER;
    SetVideoHost(0, 1, NULL);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "camera overrun: start");
    memset(data, 0x55, sizeof(data));
    data[0] = CAMERA_HEADER;
    data[1] = 0x84;
    DeliverBulk(data, sizeof(data));
    memset(data, 0x66, sizeof(data));
    /* The tail has a length that neither its flags nor the camera imply. */
    data[CAMERA_PACKET] = 3;
    data[CAMERA_PACKET + 1] = 0x83;
    DeliverBulk(data, CAMERA_PACKET + 7);
    CHECK(Readies == 0 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == RDCUCL_E_BUSY,
          "camera overrun: extra bytes do not give a frame the camera never sent");
    Teardown();
}

static void TestWireEofSpill(int shortEnd, int valid)
{
    WINUSB_VID_STATUS st;
    int i, reads = 0;

    CHECK(Setup(0x0100, 1), "camera model: attach for EOF spill");
    WireInit(0, CAMERA_PAYLOAD_UNEVEN, 1, valid == 1);
    Wire.Lengths[1] = CAMERA_PAYLOAD_UNEVEN;     /* held EOF */
    Wire.Lengths[2] = shortEnd ? CAMERA_PACKET - 17 : CAMERA_PAYLOAD_UNEVEN;
    Wire.Lengths[3] = shortEnd ? CAMERA_TRANSFER - 17 : CAMERA_PAYLOAD_UNEVEN;
    if (!valid) Wire.Payloads[2][0] = 7;        /* plausible padding, unknown length */
    if (valid == 2) Wire.Payloads[2][1] &= (UCHAR)~4;  /* learned length without PTS */
    /* At the rounded spacing, the continuation looks like a new FID. */
    if (!shortEnd) Wire.Payloads[3][CAMERA_TRANSFER + 1] = Wire.Payloads[3][1];
    SetVideoHost(0, 1, NULL);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "camera model: start for EOF spill");
    for (i = 0; i < 3; i++) {
        WireTransfer(RDCUCL_OK, 2);
        reads += WireRead();
    }
    CHECK(reads == 1 && Readies == 1, "camera model: held EOF gives the complete frame before the spill");
    for (i = 0; i < 5 && Wire.Payload < 4; i++) {
        WireTransfer(RDCUCL_OK, 2);
        reads += WireRead();
    }
    if (valid) {
        CHECK(Wire.Payload == 4 && reads == 2 && Readies == 2 &&
              RdcuVdTestErrors(Inst) == 0 && FakeLe.PipeResets == 0 && Queued() == 6,
              "camera model: the next frame follows a held EOF on the same pipe");
        Teardown();
        return;
    }
    CHECK(Wire.Payload >= 4 && reads == 1 && Readies == 1 && RdcuVdTestErrors(Inst) == 1,
          "camera model: spill loses the next frame once");
    for (i = 0; i < 8 && reads == 1; i++) {
        WireTransfer(RDCUCL_OK, 2);
        reads += WireRead();
    }
    CHECK(reads == 2 && Wire.Payload == (shortEnd ? 6 : 8) &&
          RdcuVdTestErrors(Inst) == 1 && FakeLe.PipeResets == 0 && Queued() == 6,
          "camera model: EOF spill recovers on the same pipe");
    Teardown();
}

static FAKE_LE_HOST ObservedLe;
static int StopWaits, HaltAtClose;
static BOOLEAN ObserveBulkStop(ULONG ms, BOOLEAN cancellable)
{
    (void)ms;
    (void)cancellable;
    StopWaits++;
    if (FakeLe.PipeResets) HaltAtClose++;
    return FALSE;
}

static BOOLEAN PeerDuringHaltClear(ULONG ms, BOOLEAN cancellable)
{
    (void)ms;
    (void)cancellable;
    if (++StopWaits == 1) PeerReset();
    return FALSE;
}

static void TestResetDuringHaltClear(void)
{
    WINUSB_VID_STATUS st;

    CHECK(Setup(0x0100, 1), "bulk halt clear and peer reset: attach");
    SetVideoHost(0, 1, NULL);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "bulk halt clear and peer reset: start");
    ObservedLe = *FakeLe.Host;
    ObservedLe.Wait = PeerDuringHaltClear;
    FakeLe.Host = &ObservedLe;
    FakeLe.OpWait = 1;
    StopWaits = 0;
    CHECK(RdcuVdStop(Inst) == RDCUCL_OK && FakeLe.DevResets == 1 &&
          FakeLe.PipeResets == 0 && PipesOpen() == 0 && Queued() == 0,
          "bulk halt clear and peer reset: the port reset invalidates the pipe");
    CHECK(FakeLe.Dev.Selected[1] && ClFhMemLive == 1,
          "bulk halt clear and peer reset: Stop selects alternate zero and frees stream buffers");
    Work();
    CHECK(PipesOpen() == 0, "bulk halt clear and peer reset: Work leaves the stream stopped");
    Teardown();
}

static BOOLEAN BulkFailureDuringStop(ULONG ms, BOOLEAN cancellable)
{
    ULONG wakes = Host.Wakes;
    (void)ms;
    (void)cancellable;
    if (++StopWaits == 1)
        CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0) && Queued() == 5 &&
              Host.Wakes == wakes && RdcuVdTestErrors(Inst) == 0,
              "bulk halt clear: failure while stopping neither resubmits nor asks for recovery");
    return FALSE;
}

static ULONG BulkControlWakes;
static void BulkLossDuringOwnedControl(void)
{
    ULONG locks, wakes = Host.Wakes;
    CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0) && Queued() == 4,
          "bulk Work scan: loss leaves the refused and failed slots vacant");
    locks = Host.Locks;
    CHECK(WorkOnWake(&wakes) && Host.Locks - locks == 2 && Queued() == 4,
          "bulk Work scan: an owned failed pipe admits neither recovery nor retry scan");
    BulkControlWakes = Host.Wakes;
}

static void TestBulkLostWorkScan(void)
{
    WINUSB_VID_STATUS st;
    WINUSB_VID_CONTROL ctl;
    ULONG wakes;
    CHECK(Setup(0x0100, 1), "bulk Work scan: attach");
    SetVideoHost(0, 1, NULL);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "bulk Work scan: start");
    FakeLe.RefuseNext = RDCUCL_E_BUSY;
    DeliverBulk((const UCHAR *)"", 0);
    CHECK(Queued() == 5, "bulk Work scan: one resubmit already owed");
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_BRIGHTNESS;
    OnControl = BulkLossDuringOwnedControl;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK, "bulk Work scan: the owning call returns");
    wakes = BulkControlWakes;
    CHECK(WorkOnWake(&wakes) && Queued() == 6, "bulk Work scan: Leave wakes Work again");
    Teardown();
}

static void TestBulkPipeReset(void)
{
    WINUSB_VID_STATUS st;
    int pieces, bulk;
    for (bulk = 0; bulk <= 1; bulk++) {
        for (pieces = 0; pieces <= 1; pieces++) {
            CHECK(Setup(0x0100, bulk), "bulk halt clear: attach");
            SetVideoHost(0, (ULONG)pieces, NULL);
            CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "bulk halt clear: start");
            CHECK(DevReset() == RDCUCL_OK && FakeLe.PipeResets == 0,
                  "bulk halt clear: device reset does not clear halt in its gate");
            Work();
            ObservedLe = *FakeLe.Host;
            ObservedLe.Wait = ObserveBulkStop;
            FakeLe.Host = &ObservedLe;
            FakeLe.OpWait = 1;
            StopWaits = HaltAtClose = 0;
            CHECK(RdcuVdStop(Inst) == RDCUCL_OK && FakeLe.PipeResets == (ULONG)(bulk && pieces) &&
                  PipesOpen() == 0, "bulk halt clear: only a piece-mode bulk stop clears halt before close");
            if (bulk)
                CHECK(StopWaits == 1 + pieces && HaltAtClose == pieces,
                      "bulk halt clear: at the close wait, the halt has already been cleared");
            Teardown();
        }
    }

    CHECK(Setup(0x0100, 1), "refused bulk halt clear: attach");
    SetVideoHost(0, 1, NULL);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "refused bulk halt clear: start");
    ObservedLe = *FakeLe.Host;
    ObservedLe.Wait = BulkFailureDuringStop;
    FakeLe.Host = &ObservedLe;
    FakeLe.OpWait = 1;
    StopWaits = 0;
    CHECK(RdcuVdStop(Inst) == RDCUCL_OK && FakeLe.PipeResets == 1 && PipesOpen() == 0,
          "bulk halt clear: Stop clears halt after a failure while stopping");
    FakeLe.OpWait = 0;
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "refused bulk halt clear: restart");
    FakeLe.PipeResetStatus = RDCUCL_E_IO;
    CHECK(RdcuVdStop(Inst) == RDCUCL_OK && FakeLe.PipeResetStatus == RDCUCL_OK &&
          FakeLe.PipeResets == 1 && PipesOpen() == 0,
          "refused bulk halt clear: refusal consumed and close still succeeds");
    Teardown();
}

#ifdef RDCUVD_HOST_TEST
static void TestBulkHostStartErrors(void)
{
    static const UCHAR frame[] = { 2, 2, 0x55 };
    WINUSB_VID_STATUS st;

    CHECK(Setup(0x0100, 1), "bulk host restart errors: attach");
    SetVideoHost(0, 1, NULL);
    ClFhSetClock(100);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK && RdcuVdStop(Inst) == RDCUCL_OK &&
          Start(2, 0, 0, &st) == RDCUCL_OK, "bulk host restart errors: start without proof");
    CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0) &&
          RdcuVdTestErrors(Inst) == 1, "bulk host restart errors: first failure counts");
    Work();
    CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0) &&
          RdcuVdTestErrors(Inst) == 1, "bulk host restart errors: second failure before proof does not count");
    ClFhSetClock(110);
    Work();
    DeliverBulk(frame, sizeof(frame));               /* short payload proves alignment */
    DeliverBulk(frame, sizeof(frame));               /* first FID may be incomplete */
    CHECK(Readies == 0 && RdcuVdTestErrors(Inst) == 1,
          "bulk host restart errors: withheld frame adds no error");
    CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0) &&
          RdcuVdTestErrors(Inst) == 2, "bulk host restart errors: failure after proof counts");
    Work();
    CHECK(RdcuVdStop(Inst) == RDCUCL_OK && Start(2, 0, 0, &st) == RDCUCL_OK &&
          FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0) &&
          RdcuVdTestErrors(Inst) == 3, "bulk host restart errors: explicit start clears an old counted failure");
    Teardown();
}

static void CheckBulkStartDeadline(RDCUCL_XFER *x)
{
    CHECK(Head() == x && !(RdcuVdTestFlags(Inst) & TEST_BULK_PACED),
          "bulk host restart deadline: clear when the first submit is accepted");
}

static void TestBulkHostStartDeadline(void)
{
    WINUSB_VID_STATUS st;

    CHECK(Setup(0x0100, 1), "bulk host restart deadline: attach");
    SetVideoHost(0, 1, NULL);
    ClFhSetClock(0xFFFFFFF0UL);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK &&
          FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0), "bulk host restart deadline: first stream fails");
    Work();
    CHECK(Queued() == 6 && (RdcuVdTestFlags(Inst) & TEST_BULK_PACED),
          "bulk host restart deadline: Work arms a retry");
    /* The signed clock difference can see the old deadline as future again. */
    ClFhSetClock(0x7FFFFFFAUL);
    FakeLe.AcceptedHook = CheckBulkStartDeadline;
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK && FakeLe.AcceptedHook == NULL,
          "bulk host restart deadline: explicit start submits a new stream");
    CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0), "bulk host restart deadline: new stream fails");
    Work();
    CHECK(Queued() == 6 && FakeLe.PipeResets == 3,
          "bulk host restart deadline: Work restarts without waiting for the old deadline");
    Teardown();
}

static void TestBulkPaceAndErrors(void)
{
    static const UCHAR header[] = { 2, 0, 0x11 };
    static const UCHAR next[] = { 2, 3, 0x22 };
    static const UCHAR last[] = { 2, 2, 0x33 };
    WINUSB_VID_STATUS st;
    PLAN_READING seen;
    UCHAR full[512];
    ULONG wakes;
    int fill;

    for (fill = 0; fill < 3; fill++) {
        CHECK(Setup(0x0100, 1), "bulk pace: attach");
        memset(&seen, 0, sizeof(seen));
        SetVideoHost(0, 1, &seen);
        FakeLe.MaxTransfer = sizeof(full);
        Cam.Payload = 1024;
        ClFhSetClock(100);
        CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "bulk pace: start");
        memset(full, 0x55, sizeof(full));
        full[0] = 2; full[1] = 2;
        if (fill == 1) DeliverBulk(header, sizeof(header));  /* nonempty frame */
        if (fill == 2) DeliverBulk(full, sizeof(full));      /* EOF held until payload ends */
        wakes = Host.Wakes;
        CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0) && Queued() == 5 &&
              RdcuVdTestErrors(Inst) == 1, "bulk pace: the failed transfer counts once and stays off queue");
        DeliverBulk(full, sizeof(full));
        CHECK(Readies == 0 && Queued() == 4 && RdcuVdTestErrors(Inst) == 1,
              "bulk pace: completions on the failed pipe neither count nor resubmit");
        CHECK(WorkOnWake(&wakes) && seen.Calls == 2, "bulk pace: first loss wakes an immediate restart");

        CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0) && RdcuVdTestErrors(Inst) == 1,
              "bulk pace: another failure before proof does not count again");
        CHECK(WorkOnWake(&wakes) && WorkResult == RDCUCL_WORK_PASS_DONE &&
              NotBefore == 110 && seen.Calls == 2, "bulk pace: second restart due in 10 ms");
        ClFhSetClock(109);
        Work();
        CHECK(WorkResult == RDCUCL_WORK_PASS_DONE && NotBefore == 110 && seen.Calls == 2,
              "bulk pace: an early timed pass keeps the restart deadline");
        ClFhSetClock(110);
        Work();
        CHECK(seen.Calls == 3 && FakeLe.PipeResets == 2, "bulk pace: restart at deadline");
        DeliverBulk(full, 0);
        DeliverBulk(next, sizeof(next));
        DeliverBulk(last, sizeof(last));
        CHECK(Readies == 1 && RdcuVdTestErrors(Inst) == 1, "bulk pace: discarded FID adds no errors");
        wakes = Host.Wakes;
        CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0) && WorkOnWake(&wakes) &&
              seen.Calls == 4 && RdcuVdTestErrors(Inst) == 2, "bulk pace: proof clears the deadline");
        CHECK(RdcuVdTestFlags(Inst) & TEST_BULK_PACED, "bulk pace: restart arms the next deadline");
        CHECK(DevReset() == RDCUCL_OK && !(RdcuVdTestFlags(Inst) & TEST_BULK_PACED),
              "bulk pace: device reset clears the old deadline");
        Work();
        CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0) &&
              RdcuVdTestErrors(Inst) == 3, "bulk pace: first loss after reset counts again");
        Work();
        CHECK(seen.Calls == 6 && Queued() == 6, "bulk pace: first failure after reset restarts at once");
        Teardown();
    }
}
#endif

/* The peer runs on its own thread. TxRun/TxYield hand off by semaphore,
   so the fake host and lower edge only run on one thread at a time. */
static RDCUCL_HOST PeerHost;
static int PeerThread, PeerDone, PeerWaited, PeerParkInBegin;
static RDCUCL_STATUS PeerResult;

static void PeerBegin(PVOID context)
{
    ResetBegin(context);
    if (PeerParkInBegin) TxYield();
}

static void PeerResetThread(void *context)
{
    (void)context;
    ClFhEnter(&PeerHost, CLFH_ENT_WORK);
    if (ClFhDevResetBegin(&PeerHost)) {
        PeerResult = RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT);
        ClFhDevResetEnd(&PeerHost);
    }
    ClFhLeave(&PeerHost, CLFH_ENT_WORK);
    PeerDone = 1;
}

static void StartPeerThread(int park)
{
    ClFhHostInit(&PeerHost, NULL, 0);
    FakeLe.ResetBegin = PeerBegin;
    FakeLe.ResetRestore = ResetRestore;
    FakeLe.ResetEnd = ResetEnd;
    PeerParkInBegin = park;
    PeerDone = 0;
    PeerWaited = 0;
    PeerResult = RDCUCL_E_PARAM;
    PeerThread = TxStart(PeerResetThread, NULL);
    CHECK(PeerThread != 0, "peer reset: thread created");
    if (PeerThread == 0) exit(1);
}

static void PeerAtStall(void)
{
    StopBound();
    if (TxCurrent() == PeerThread) {
        PeerWaited = 1;
        TxYield();
    } else if (!PeerDone) TxRun(PeerThread);
}

static RDCUCL_STATUS PlanWithPeer(PVOID context, const RDCUVD_PLAN *plan)
{
    RDCUCL_STATUS r = HearPlan(context, plan);
    TxRun(PeerThread);
    CHECK(PeerWaited && !PeerDone && PipesOpen() == 1 && PipeOf(0x82) == plan->Pipe,
          "plan lifetime: peer stalls and the same pipe is open when the plan returns");
    return r;
}

static void TestPlanLifetime(void)
{
    WINUSB_VID_STATUS st;
    RDCUVD_HOSTCFG cfg;
    PLAN_READING seen;
    RDCUCL_STATUS result;
    int refuse;
    for (refuse = 0; refuse <= 1; refuse++) {
        CHECK(Setup(0x0100, 1), "plan lifetime: attach");
        memset(&seen, 0, sizeof(seen));
        memset(&cfg, 0, sizeof(cfg));
        cfg.QueueMs = 0; cfg.Pieces = 1; cfg.Plan = PlanWithPeer; cfg.Context = &seen;
        CHECK(RdcuVdSetHost(Inst, &cfg) == RDCUCL_OK, "plan lifetime: set the plan");
        if (refuse) seen.Answer = RDCUCL_E_NOBW;
        StartPeerThread(0);
        ClFhStallHook = PeerAtStall;
        result = Start(2, 0, 0, &st);
        ClFhStallHook = NULL;
        CHECK(result == (refuse ? RDCUCL_E_NOBW : RDCUCL_E_BUSY),
              "plan lifetime: reset makes Start busy and preserves any plan refusal");
        CHECK(PeerDone && PeerResult == RDCUCL_OK && seen.Calls == 1 &&
              PipesOpen() == 0 && ClFhMemLive == 1 && !CamOf().Streaming,
              "plan lifetime: peer and Start unwind the pipe and allocations");
        if (!PeerDone) exit(1);                  /* an altered Start can leave the peer parked */
        Teardown();
    }
}

static int PeerControlSkip, PeerUnlocks, PeerControlHit;
static ULONG PeerWakes;

static void FinishPeerAtUnlock(void)
{
    if (--PeerUnlocks != 0) return;
    ClFhAfterUnlock = NULL;
    TxRun(PeerThread);
    PeerWakes = Host.Wakes;
}

static void PeerDuringControl(void)
{
    if (PeerControlSkip > 0) {
        PeerControlSkip--;
        OnControl = PeerDuringControl;
        return;
    }
    PeerControlHit = 1;
    TxRun(PeerThread);
    /* Hold the gate through the refused operation. The commit reaches the
       two opening-state locks before Recover handles the refusal. */
    ClFhAfterUnlock = FinishPeerAtUnlock;
}

static BOOLEAN PeerDuringOpen(ULONG ms, BOOLEAN cancellable)
{
    if (ms != 0 && cancellable) {
        FakeLe.OpWait = 0;
        TxRun(PeerThread);
        PeerControlHit = 1;
        ClFhAfterUnlock = FinishPeerAtUnlock;
        return TRUE;                             /* a peer reset interrupts the open */
    }
    return FALSE;
}

static void TestBulkRestartReset(void)
{
    static const UCHAR frame[] = { 2, 2, 0x33 };
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    PLAN_READING seen;
    UCHAR out[4];
    ULONG wakes;
    int where;

    /* The bulk path has no streaming alternate to select. The open case
       interrupts before the plan or any submit can use the new pipe. */
    for (where = 0; where < 7; where++) {
        CHECK(Setup(0x0100, 1), "bulk restart reset: attach");
        memset(&seen, 0, sizeof(seen));
        SetVideoHost(0, 1, &seen);
        CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "bulk restart reset: start");
        wakes = Host.Wakes;
        CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0), "bulk restart reset: loss");
        PeerControlHit = 0;
        if (where < 4 || where == 5) {
            StartPeerThread(1);
            PeerControlSkip = where == 5 ? 1 : where;
            PeerUnlocks = where == 3 ? 3 : 1;
            if (where == 5) FakeLe.PortResetStatus = RDCUCL_E_IO;
            OnControl = PeerDuringControl;
        } else if (where == 4) {
            StartPeerThread(1);
            ObservedLe = *FakeLe.Host;
            ObservedLe.Wait = PeerDuringOpen;
            FakeLe.Host = &ObservedLe;
            FakeLe.OpWait = 1;
            PeerUnlocks = 2;                     /* opening cleanup, then failed recovery */
            ClFhAfterUnlock = NULL;
        } else {
            seen.Answer = RDCUCL_E_NOBW;
        }
        ClFhStallHook = PeerAtStall;
        CHECK(WorkOnWake(&wakes), "bulk restart reset: loss starts recovery");
        ClFhStallHook = NULL;
        ClFhLogHook = NULL;
        ClFhAfterUnlock = NULL;
        OnControl = NULL;
        if (where < 6) {
            CHECK(PeerControlHit && PeerDone &&
                  PeerResult == (where == 5 ? RDCUCL_E_IO : RDCUCL_OK),
                  "bulk restart reset: peer reset overlapped the restart");
            if (!PeerDone && PeerControlHit) exit(1);
        }
        if (where < 5) {
            CHECK(Host.Wakes > PeerWakes, "bulk restart reset: Work wakes again after releasing ownership");
            CHECK(WorkOnWake(&wakes) && CamOf().Streaming && Queued() == 6,
                  "bulk restart reset: Work restores a still-wanted stream");
            DeliverBulk(frame, sizeof(frame));
            CHECK(RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 1 &&
                  h.Flags == 0 && out[0] == frame[2], "bulk restart reset: clean first frame after reset");
        } else {
            WorkOnWake(&wakes);
            CHECK(!CamOf().Streaming && PipesOpen() == 0 && RdcuVdStop(Inst) == RDCUCL_OK,
                  "bulk restart reset: failed reset or refused plan leaves a stoppable stream");
        }
        Teardown();
    }
}

static void PeerBeforeFirstSubmit(void)
{
    ClFhAfterUnlock = NULL;
    CHECK(PipesOpen() == 1 && Queued() == 0, "restart submit: pipe open and empty before reset");
    TxRun(PeerThread);
}

static RDCUCL_STATUS PlanBeforePeerSubmit(PVOID context, const RDCUVD_PLAN *plan)
{
    RDCUCL_STATUS r = HearPlan(context, plan);
    PLAN_READING *seen = (PLAN_READING *)context;
    /* Let the plan's final generation check finish before ResetBegin. */
    if (seen->Calls == 2) ClFhAfterUnlock = PeerBeforeFirstSubmit;
    return r;
}

static RDCUCL_STATUS PeerControlIo(const UCHAR *setup, PVOID buffer, ULONG *n)
{
    if (setup[1] != 0x81 || G16(setup + 2) != 0x0100)
        return Answer(setup, buffer, n);
    FakeLe.Answer = Answer;
    TxRun(PeerThread);
    PeerUnlocks = 1;
    ClFhAfterUnlock = FinishPeerAtUnlock;
    *n = 0;
    return RDCUCL_E_IO;
}

static void TestRestartFailureDuringReset(void)
{
    static const UCHAR frame[] = { 2, 2, 0x33 };
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    RDCUVD_HOSTCFG cfg;
    PLAN_READING seen;
    UCHAR out[4];
    ULONG wakes;
    int control;

    for (control = 0; control <= 1; control++) {
        CHECK(Setup(0x0100, 1), "restart failure during reset: attach");
        memset(&seen, 0, sizeof(seen));
        memset(&cfg, 0, sizeof(cfg));
        cfg.QueueMs = 0; cfg.Pieces = 1; cfg.Plan = PlanBeforePeerSubmit; cfg.Context = &seen;
        CHECK(RdcuVdSetHost(Inst, &cfg) == RDCUCL_OK, "restart failure during reset: set host");
        CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "restart failure during reset: start");
        wakes = Host.Wakes;
        CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0), "restart failure during reset: bulk loss");
        StartPeerThread(1);
        if (control) FakeLe.Answer = PeerControlIo;
        FakeLe.SubmitHook = SawSubmit;
        ClFhStallHook = PeerAtStall;
        CHECK(WorkOnWake(&wakes), "restart failure during reset: Work attempts restart");
        CHECK(PeerDone && PeerResult == RDCUCL_OK &&
              seen.Calls == (control ? 1 : 2) && !CamOf().Streaming && Queued() == 0 &&
              FakeLe.SubmitHook == SawSubmit,
              "restart failure during reset: the interrupted start submitted nothing");
        FakeLe.SubmitHook = NULL;
        ClFhAfterUnlock = NULL;
        FakeLe.Answer = Answer;
        ClFhStallHook = NULL;
        if (!PeerDone) exit(1);
        CHECK(WorkOnWake(&wakes) && CamOf().Streaming && Queued() == 6,
              control ? "restart control IO: reset restores the wanted stream" :
                        "restart first submit GONE: reset restores the wanted stream");
        if (Queued() != 0) {
            DeliverBulk(frame, sizeof(frame));
            CHECK(RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 1 &&
                  h.Flags == 0 && out[0] == frame[2], "restart failure during reset: clean first frame");
        }
        Teardown();
    }
}

static void GateRefusesProbe(void)
{
    FakeLe.RefuseControl = RDCUCL_E_REFUSED;
}

static void CheckWantedReaders(PLAN_READING *seen)
{
    WINUSB_VID_FRAME_HDR h;
    RDCUVD_HOSTCFG cfg;
    CHECK(RdcuVdReadFrame(Inst, 0, NULL, 0, &h) == RDCUCL_E_BUSY &&
          RdcuVdReadFrame(Inst, 1, NULL, 0, NULL) == RDCUCL_E_BUSY,
          "wanted stream: piece reads report busy");
    CHECK(Get(0, sizeof(FrameBuf)) == RDCUCL_E_PARAM, "wanted stream: GetFrame reports stopped");
    memset(&cfg, 0, sizeof(cfg));
    cfg.Pieces = seen != NULL;
    cfg.Plan = seen != NULL ? HearPlan : NULL;
    cfg.Context = seen;
    CHECK(RdcuVdSetHost(Inst, seen != NULL ? &cfg : NULL) == RDCUCL_E_BUSY, "wanted stream: host settings report busy");
}

static void TestRecoveryBeforeResetBegin(void)
{
    WINUSB_VID_STATUS st;
    PLAN_READING seen;
    ULONG wakes, deadline;
    int which;
    for (which = 0; which < 6; which++) {
        CHECK(Setup(0x0100, 1), "recovery gate: attach");
        memset(&seen, 0, sizeof(seen));
        SetVideoHost(0, 1, &seen);
        CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "recovery gate: start");
        wakes = Host.Wakes;
        CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0), "recovery gate: bulk loss");
        if (which < 2) FakeLe.ResetPhase = FAKE_RESET_BEGIN;
        else if (which == 2 || which == 5) OnControl = GateRefusesProbe;
        else seen.Answer = which == 3 ? RDCUCL_E_BUSY : RDCUCL_E_REFUSED;
        CHECK(WorkOnWake(&wakes), "recovery gate: loss starts recovery");
        if (which < 3 || which == 5) {
            deadline = RdcuClClockMs() + 10;
            CHECK(WorkResult == RDCUCL_WORK_PASS_DONE && NotBefore == deadline && seen.Calls == 1,
                  "recovery gate: a lower refusal leaves a paced retry");
            CheckWantedReaders(&seen);
            if (which == 1) {
                ClFhSetClock(deadline);
                Work();
                deadline += 10;
                CHECK(WorkResult == RDCUCL_WORK_PASS_DONE && NotBefore == deadline && seen.Calls == 1,
                      "recovery gate: a continued refusal sets a new deadline");
            }
            FakeLe.ResetPhase = FAKE_RESET_NONE;
            if (which == 0) {
                CHECK(DevReset() == RDCUCL_OK, "recovery gate: ResetBegin arrives after the refusal");
                Work();
                CHECK(seen.Calls == 2 && Queued() == 6,
                      "recovery gate: reset restore starts the wanted stream immediately");
            } else if (which == 5) {
                CHECK(RdcuVdTestFlags(Inst) & TEST_RETRY_START, "recovery gate: retry is armed");
                CHECK(Start(2, 0, 0, &st) == RDCUCL_OK &&
                      !(RdcuVdTestFlags(Inst) & TEST_RETRY_START),
                      "recovery gate: explicit start clears the retry");
                CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_IO, 0), "recovery gate: new stream fails");
                Work();
                CHECK(seen.Calls == 3 && Queued() == 6, "recovery gate: new failure restarts without old deadline");
            } else {
                Work();
                CHECK(WorkResult == RDCUCL_WORK_PASS_DONE && NotBefore == deadline && seen.Calls == 1,
                      "recovery gate: an early wake honors the retry deadline");
                ClFhSetClock(deadline);
                Work();
                CHECK(seen.Calls == 2 && Queued() == 6,
                      "recovery gate: Work restarts after the refusal goes away");
            }
        } else {
            CHECK(WorkResult == RDCUCL_WORK_IDLE && !CamOf().Streaming && seen.Calls == 2 &&
                  PipesOpen() == 0, "recovery gate: a plan refusal ends the stream");
            ClFhSetClock(RdcuClClockMs() + 10);
            Work();
            CHECK(seen.Calls == 2 && Queued() == 0, "recovery gate: Work never retries a refused plan");
        }
        Teardown();
    }
}

static void ResetAtRecoveryAdmission(void)
{
    ClFhAfterUnlock = NULL;
    TxRun(PeerThread);
    Cam.CommitFail = 1;
}

static void TestSecondResetAtRecovery(void)
{
    WINUSB_VID_STATUS st;
    WINUSB_VID_CONTROL ctl;
    ULONG wakes;
    CHECK(Setup(0x0100, 0), "second reset: attach with default host");
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "second reset: start");
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_BRIGHTNESS;
    OnControl = PeerReset;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && FakeLe.DevResets == 1 &&
          PipesOpen() == 0, "second reset: first reset leaves Work a restore");
    StartPeerThread(0);
    ClFhAfterUnlock = ResetAtRecoveryAdmission;
    Work();
    ClFhAfterUnlock = NULL;
    CHECK(FakeLe.DevResets == 2 && PipesOpen() == 0, "second reset: interrupts Work's recovery");
    CheckWantedReaders(NULL);
    Cam.CommitFail = 0;
    wakes = Host.Wakes;
    /* The reset and Leave each woke Work during the previous pass. */
    Work();
    CHECK(CamOf().Streaming && Queued() == 6 && Host.Wakes == wakes,
          "second reset: Work sees the fresh mark and restarts the wanted stream");
    Teardown();
}

static void ResetAfterBulkOpen(const char *log)
{
    if (strstr(log, "bulk stream") == NULL) return;
    ClFhLogHook = NULL;
    PeerReset();
}

static void TestBulkRanAfterReset(void)
{
    static const UCHAR frame[] = { 2, 2, 0x55 };
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR out[4];
    CHECK(Setup(0x0100, 1), "bulk generation: attach");
    SetVideoHost(0, 1, NULL);
    ClFhLogHook = ResetAfterBulkOpen;
    CHECK(Start(2, 0, 0, &st) != RDCUCL_OK && FakeLe.DevResets == 1,
          "bulk generation: reset interrupts start after open");
    ClFhLogHook = NULL;
    Work();
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "bulk generation: first start after reset");
    DeliverBulk(frame, sizeof(frame));
    CHECK(RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 1 && out[0] == frame[2],
          "bulk generation: the interrupted start does not mark the new generation");
    Teardown();
}

static void TestBulkRefusedFirstSubmit(void)
{
    static const UCHAR frame[] = { 2, 2, 0x55 };
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR out[4];

    CHECK(Setup(0x0100, 1), "bulk refused first submit: attach");
    SetVideoHost(0, 1, NULL);
    FakeLe.RefuseNext = RDCUCL_E_BUSY;
    CHECK(Start(2, 0, 0, &st) == RDCUCL_E_BUSY && FakeLe.RefuseNext == RDCUCL_OK &&
          Queued() == 0, "bulk refused first submit: no transfer accepted");
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "bulk refused first submit: next start");
    DeliverBulk(frame, sizeof(frame));
    CHECK(RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 1 && h.Flags == 0 && out[0] == frame[2],
          "bulk refused first submit: first frame is given without alignment proof");
    Teardown();
}

static void PeerAfterBulkSubmit(RDCUCL_XFER *x)
{
    CHECK(Head() == x && Queued() == 1, "bulk submit generation: first transfer accepted");
    TxRun(PeerThread);
    CHECK(PeerWaited && !PeerDone, "bulk submit generation: ResetBegin waits for the accepted submit to return");
}

static void TestBulkSubmitGeneration(void)
{
    static const UCHAR frame[] = { 2, 2, 0x55 };
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR out[4];
    RDCUCL_STATUS result;

    CHECK(Setup(0x0100, 1), "bulk submit generation: attach");
    SetVideoHost(0, 1, NULL);
    StartPeerThread(0);
    ClFhStallHook = PeerAtStall;
    FakeLe.AcceptedHook = PeerAfterBulkSubmit;
    result = Start(2, 0, 0, &st);
    ClFhStallHook = NULL;
    CHECK(result == RDCUCL_E_GONE && PeerDone && PeerResult == RDCUCL_OK && Queued() == 0,
          "bulk submit generation: reset interrupts the start and drains the old transfer");
    if (!PeerDone) exit(1);
    Work();
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "bulk submit generation: first start after reset");
    DeliverBulk(frame, sizeof(frame));
    CHECK(RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 1 && h.Flags == 0 && out[0] == frame[2],
          "bulk submit generation: the accepted old transfer leaves the new generation aligned");
    Teardown();
}

static void TestBulkStopBeforeRestoreWork(void)
{
    static const UCHAR frame[] = { 2, 2, 0x55 };
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR out[4];

    CHECK(Setup(0x0100, 1), "bulk restore before Work: attach");
    SetVideoHost(0, 1, NULL);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK && Queued() == 6, "bulk restore before Work: start");
    CHECK(DevReset() == RDCUCL_OK && CamOf().Streaming && PipesOpen() == 1 && Queued() == 0,
          "bulk restore before Work: reset restores the stream without submitting");
    CHECK(RdcuVdStop(Inst) == RDCUCL_OK && Start(2, 0, 0, &st) == RDCUCL_OK,
          "bulk restore before Work: stop the restored stream and start again");
    DeliverBulk(frame, sizeof(frame));
    CHECK(RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 1 && h.Flags == 0 && out[0] == frame[2],
          "bulk restore before Work: the first frame is given");
    Teardown();
}

static void TestBulkStartClearsSearch(void)
{
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR data[512], out[1024];
    int split;

    for (split = 0; split < 2; split++) {
        CHECK(Setup(0x0100, 1), "bulk start search: attach");
        SetVideoHost(0, 1, NULL);
        FakeLe.MaxTransfer = sizeof(data);
        Cam.Payload = (split + 1) * sizeof(data);
        CHECK(Start(2, 0, 0, &st) == RDCUCL_OK && RdcuVdStop(Inst) == RDCUCL_OK &&
              Start(2, 0, 0, &st) == RDCUCL_OK, "bulk start search: start without proof");
        memset(data, 0x55, sizeof(data));
        data[0] = 2; data[1] = 2;
        DeliverBulk(data, sizeof(data));             /* pending candidate from the previous stream */
        CHECK(RdcuVdStop(Inst) == RDCUCL_OK && Start(2, 0, 0, &st) == RDCUCL_OK,
              "bulk start search: stop and start during the search");
        data[1] = 3;
        DeliverBulk(data, sizeof(data));             /* first candidate of this stream */
        CHECK(Readies == 0, "bulk start search: previous header does not prove alignment");
        if (split) {
            data[0] = 0x55;
            DeliverBulk(data, sizeof(data));
        }
        data[0] = 2; data[1] = 2;
        DeliverBulk(data, sizeof(data));             /* new FID at the committed spacing */
        if (split) {
            data[0] = 0x55;
            DeliverBulk(data, sizeof(data));
        }
        CHECK(RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == (LONG)Cam.Payload - 2 &&
              h.Flags == 0 && h.Sequence == 1 && out[0] == 0x55,
              "bulk start search: new headers prove alignment at their own spacing");
        Teardown();
    }
}

static void TestMalformedHeader(int bulk)
{
    static const UCHAR first[] = { 2, 0, 0x11 };
    static const UCHAR end[] = { 2, 2, 0x22 };
    static const UCHAR next[] = { 2, 3, 0x33 };
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR bad[] = { 1, 0, 0x44 };
    UCHAR out[8];
    int i;

    CHECK(Setup(0x0100, bulk), "malformed header: attach");
    SetVideoHost(0, 1, NULL);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "malformed header: start H264");
    for (i = 0; i < 2; i++) {
        bad[0] = (UCHAR)(i ? 4 : 1);
        if (bulk) {
            DeliverBulk(first, sizeof(first));
            DeliverBulk(bad, sizeof(bad));
            DeliverBulk(end, sizeof(end));
        } else {
            Pay(0, 0, 0, 0, first + 2, 1);
            Pay(1, 0, 0, 0, bad + 2, 1);
            Pk[1].Data[0] = bad[0];
            Pay(2, 0, 1, 0, end + 2, 1);
            DeliverIso(3);
        }
        CHECK(Readies == i && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == RDCUCL_E_BUSY,
              bulk ? "malformed bulk header: damaged frame withheld" : "malformed iso header: damaged frame withheld");
        if (bulk) {
            DeliverBulk(next, sizeof(next));
        } else {
            Pay(0, 1, 1, 0, next + 2, 1);
            DeliverIso(1);
        }
        CHECK(Readies == i + 1 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 1 &&
              h.Sequence == (ULONG)(i + 1) && h.Flags == 0 && out[0] == next[2],
              bulk ? "malformed bulk header: next frame clean" : "malformed iso header: next frame clean");
    }
    Teardown();
}

static ULONG IsoReported, IsoRequested;
static int IsoOverride;

static void IsoTimedPackets(RDCUCL_XFER *x)
{
    IsoReported = x->StartFrame;
    if (IsoOverride) x->StartFrame = IsoRequested;
    IsoPackets(x);
}

static void DeliverTimedIso(int n, int override, ULONG frame)
{
    RDCUCL_PIPE *p = PipeOf(0x81);
    NPk = n;
    IsoOverride = override;
    IsoRequested = frame;
    FakeLe.IsoPackets = IsoTimedPackets;
    CHECK(p != NULL && FakeLeCompleteIso(p, RDCUCL_OK, NULL, NULL), "iso timing: completion");
    FakeLe.IsoPackets = NULL;
}

static void TestIsoQueueGap(int jpeg, int pieces)
{
    static const UCHAR frame[] = { 0xFF, 0xD8, 0x44, 0xFF, 0xD9 };
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR out[8];
    int i;

    CHECK(Setup(0x0100, 0), "iso queue gap: attach");
    SetVideoHost(0, pieces, NULL);
    CHECK(Start(jpeg ? 1 : 2, jpeg ? 1 : 0, 0, &st) == RDCUCL_OK, "iso queue gap: start");
    ClFhSetClock(100);
    for (i = 0; i < 6; i++) {
        if (i == 0) Pay(0, 0, 0, 0, frame, 3);
        FakeLe.RefuseNext = RDCUCL_E_BUSY;
        DeliverTimedIso(i == 0, TRUE, RDCUCL_FRAME_UNKNOWN);
    }
    CHECK(Queued() == 0 && Readies == 0, "iso queue gap: six refused resubmits drain the queue");
    ClFhSetClock(110);
    Work();
    CHECK(Queued() == 6, "iso queue gap: Work refills the queue 10 ms later");
    Pay(0, 0, 1, 0, frame + 3, 2);
    DeliverTimedIso(1, TRUE, RDCUCL_FRAME_UNKNOWN);
    if (pieces) {
        CHECK(Readies == 0 && RdcuVdTestErrors(Inst) == 1 &&
              RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == RDCUCL_E_BUSY,
              "iso queue gap: the frame across the gap is withheld and counted once");
    } else {
        CHECK(Readies == 1 && Get(0, sizeof(FrameBuf)) > 0 && Hdr->Flags == 0 &&
              Hdr->Bytes == sizeof(frame), "iso queue gap: the default host gives the spanning frame");
    }
    Pay(0, 1, 1, 0, frame, sizeof(frame));
    DeliverTimedIso(1, TRUE, RDCUCL_FRAME_UNKNOWN);
    CHECK(RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == sizeof(frame) &&
          h.Flags == 0 && memcmp(out, frame, sizeof(frame)) == 0 &&
          RdcuVdTestErrors(Inst) == (ULONG)pieces, "iso queue gap: next frame is clean");
    Teardown();
}

static void TestIsoStartFrames(void)
{
    static const UCHAR frame[] = { 0x11, 0x22 };
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR out[8];
    int i, which;

    for (which = 0; which < 5; which++) {
        CHECK(Setup(0x0100, 0), "iso frames: attach");
        SetVideoHost(0, which != 4, NULL);
        FakeLe.FrameBase = which == 1 ? 0xFFFFFFF8UL : 100;
        if (which == 2) FakeLe.MaxTransfer = 128;   /* one high-speed service interval */
        CHECK(Start(2, 0, 0, &st) == RDCUCL_OK && Queued() == 6 &&
              Head()->PacketCount == (ULONG)(which == 2 ? 1 : 32), "iso frames: start");
        CHECK(Head()->StartFrame == (which == 4 ? 0 : RDCUCL_FRAME_UNKNOWN),
              "iso frames: only piece mode asks for a known ASAP start");
        for (i = 0; i < 4; i++) {
            ULONG expected = FakeLe.FrameBase + 1 + i * (which == 2 ? 1 : 4);
            Pay(0, i & 1, 1, 0, frame, sizeof(frame));
            DeliverTimedIso(1, FALSE, 0);
            CHECK(IsoReported == expected, "iso frames: fake reports the placed ASAP frame at completion");
            CHECK(RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == sizeof(frame) &&
                  h.Sequence == (ULONG)i + 1 && h.Flags == 0 &&
                  memcmp(out, frame, sizeof(frame)) == 0, "iso frames: contiguous frame delivered");
        }
        if (which == 2) {
            Pay(0, 0, 0, 0, frame, 1);
            DeliverTimedIso(1, TRUE, 105);
            Pay(0, 0, 1, 0, frame + 1, 1);
            DeliverTimedIso(1, TRUE, 105);
            CHECK(Readies == 5 && RdcuVdTestErrors(Inst) == 0 && Queued() == 6 &&
                  RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == sizeof(frame) &&
                  h.Sequence == 5 && h.Flags == 0 && memcmp(out, frame, sizeof(frame)) == 0,
                  "iso frames: contiguous microframes in one frame deliver the spanning frame");
        }
        Pay(0, 0, 0, 0, frame, 1);
        DeliverTimedIso(1, which == 2, 106);
        Pay(0, 0, 1, 0, frame + 1, 1);
        DeliverTimedIso(1, TRUE, which == 3 ? Head()->StartFrame : 1000);
        if (which < 3)
            CHECK(Readies == (which == 2 ? 5 : 4) && RdcuVdTestErrors(Inst) == 1 && Queued() == 6,
                  "iso frames: a start-frame jump loses the spanning frame with a full queue");
        else
            CHECK(Readies == 5 && RdcuVdTestErrors(Inst) == 0,
                  "iso frames: an unknown placement or default host preserves the frame");
        Pay(0, 1, 1, 0, frame, sizeof(frame));
        DeliverTimedIso(1, TRUE, which < 3 ? (which == 2 ? 1001 : 1004) : 2000);
        CHECK(Readies == (which < 2 ? 5 : 6), "iso frames: the next frame is clean");
        CHECK(DevReset() == RDCUCL_OK, "iso frames: device reset");
        Work();
        Pay(0, 0, 1, 0, frame, sizeof(frame));
        DeliverTimedIso(1, TRUE, 3000);
        CHECK(RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == sizeof(frame) &&
              h.Flags == 0, "iso frames: first transfer after reset has no gap");
        Teardown();
    }
}

static void TestLossBeforeFirstHeader(void)
{
    static const UCHAR frame[] = { 0x55 };
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR out[4];

    CHECK(Setup(0x0100, 0), "first header loss: attach");
    SetVideoHost(0, 1, NULL);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "first header loss: start");
    Lost(0);
    Pay(1, 0, 0, 0, frame, sizeof(frame));
    Pay(2, 1, 1, 0, frame, sizeof(frame));
    DeliverIso(3);
    CHECK(Readies == 1 && RdcuVdTestErrors(Inst) == 1 &&
          RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == sizeof(frame) &&
          h.Flags == 0 && out[0] == frame[0], "first header loss: only the first FID is lost");
    Teardown();
}

static void TestBulkFalseProof(void)
{
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR data[128], out[256] = { 0 };
    ULONG resets;
    int d, which;

    for (which = 0; which < 3; which++) {
        Begin(1);
        for (d = 0; d < CfgLen; d += Cfg[d]) {
            if (Cfg[d + 1] == 5) {
                Cfg[d + 4] = 64;
                Cfg[d + 5] = 0;
            }
        }
        CHECK(Attach(0) == RDCUCL_OK, "bulk false proof: attach");
        SetVideoHost(0, 1, NULL);
        FakeLe.MaxTransfer = sizeof(data);
        Cam.Payload = 2 * sizeof(data);
        CHECK(Start(2, 0, 0, &st) == RDCUCL_OK && RdcuVdStop(Inst) == RDCUCL_OK &&
              Start(2, 0, 0, &st) == RDCUCL_OK, "bulk false proof: start with alignment unknown");
        resets = FakeLe.PipeResets;
        memset(data, 0x66, sizeof(data));
        data[0] = 2; data[1] = 0;
        DeliverBulk(data, sizeof(data));
        data[0] = 0x66;
        DeliverBulk(data, sizeof(data));
        data[0] = 2; data[1] = 1;
        DeliverBulk(data, sizeof(data));       /* picture bytes satisfy the two-header rule */
        data[0] = 0x66;
        DeliverBulk(data, sizeof(data));
        data[0] = (UCHAR)(which ? 129 : 2); data[1] = 4;
        DeliverBulk(data, sizeof(data));       /* misplaced boundary has a malformed header */
        if (which == 2) {
            CHECK((RdcuVdTestFlags(Inst) & 7) == (TEST_FID_VALID | TEST_LOSS_OPEN),
                  "bulk false proof: old FID stays lost while searching");
            CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_SHORT, 0) &&
                  (RdcuVdTestFlags(Inst) & 7) == 0, "bulk false proof: short error clears the old FID and loss run");
            data[0] = 2; data[1] = 3;
            DeliverBulk(data, 3);
            data[1] = 2;
            DeliverBulk(data, 3);
            CHECK(Readies == 1 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 1 &&
                  h.Flags == 0 && out[0] == data[2], "bulk false proof: a clean frame follows the damaged FID");
            Teardown();
            continue;
        }
        data[0] = 2; data[1] = 1;
        DeliverBulk(data, sizeof(data));       /* true headers are one transfer out of phase */
        data[0] = 0x66;
        DeliverBulk(data, sizeof(data));
        CHECK(Readies == 0, "bulk false proof: no frame before true alignment");
        memset(data, 0x72, sizeof(data));
        data[0] = 2; data[1] = 2;
        DeliverBulk(data, sizeof(data));
        memset(data, 0x73, sizeof(data));
        DeliverBulk(data, sizeof(data));
        CHECK(Readies == 1 &&
              RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == sizeof(out) - 2 &&
              h.Flags == 0 && h.Sequence == 1 && FakeLe.PipeResets == resets && Queued() == 6,
              "bulk false proof: true headers deliver a frame on the same pipe");
        for (d = 0; d < (int)sizeof(out) - 2; d++)
            if (out[d] != (d < 126 ? 0x72 : 0x73)) break;
        CHECK(d == (int)sizeof(out) - 2, "bulk false proof: only the true frame's bytes");
        Teardown();
    }
}

static void BeginResetDuringControl(void)
{
    CHECK(ClFhDevResetBegin(&Host), "alternate retry: device reset begins");
    ResetBegin(NULL);
}

static void TestAlternateRetryGate(void)
{
    WINUSB_VID_STATUS st;
    WINUSB_VID_CONTROL ctl;
    ULONG wakes;
    int pieces;

    for (pieces = 0; pieces < 2; pieces++) {
        CHECK(Setup(0x0100, 0), "alternate retry gate: attach");
        if (pieces) SetVideoHost(0, 1, NULL);
        CHECK(Start(0, 2, 0, &st) == RDCUCL_OK, "alternate retry gate: start");
        FakeLe.SelectFails = 1;
        wakes = Host.Wakes;
        CHECK(RdcuVdStop(Inst) != RDCUCL_OK && AltSelected() != 0,
              "alternate retry gate: stop leaves alternate zero refused");
        CHECK((Host.Wakes != wakes) == pieces, "alternate retry gate: only a configured host gets a retry");
        ClFhSetClock(RdcuClClockMs() + 10);
        if (pieces) {
            memset(&ctl, 0, sizeof(ctl));
            ctl.Selector = WINUSB_VCTL_BRIGHTNESS;
            OnControl = BeginResetDuringControl;
            ClFhEnter(&Host, CLFH_ENT_WORK);
            CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK, "alternate retry gate: reset starts under control");
            ClFhLeave(&Host, CLFH_ENT_WORK);
            FakeLe.SelectFails = 1;
            Work();
            CHECK(FakeLe.SelectFails == 1 && AltSelected() != 0,
                  "alternate retry gate: no select while reset runs");
            FakeLe.SelectFails = 0;
            ClFhEnter(&Host, CLFH_ENT_WORK);
            ResetEnd(NULL, RDCUCL_OK);
            ClFhDevResetEnd(&Host);
            ClFhLeave(&Host, CLFH_ENT_WORK);
        }
        Work();
        CHECK((AltSelected() == 0) == pieces, "alternate retry gate: Work retries only for the configured host");
        Teardown();
    }
}

static void TestDefaultHostRecoveryGates(void)
{
    WINUSB_VID_CONTROL ctl;
    WINUSB_VID_STATUS st;

    CHECK(Setup(0x0100, 0), "default host recovery: attach");
    OnCommit = RefuseStreamOpen;
    CHECK(Start(0, 2, 0, &st) == RDCUCL_E_NOBW && AltSelected() != 0,
          "default host recovery: open and cleanup refused");
    OnCommit = NULL;
    ClFhAfterUnlock = NULL;
    ClFhSetClock(RdcuClClockMs() + 10);
    Work();
    CHECK(AltSelected() != 0 && WorkResult == RDCUCL_WORK_IDLE && !(RdcuVdTestFlags(Inst) & TEST_ALT_ERROR),
          "default host recovery: failed open neither records the select status nor schedules a retry");
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "default host recovery: start");
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_BRIGHTNESS;
    OnControl = PeerReset;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && PipesOpen() == 0,
          "default host recovery: peer reset leaves restore owed");
    OnControl = GateRefusesProbe;
    Work();
    CHECK(WorkResult == RDCUCL_WORK_IDLE && Queued() == 0,
          "default host recovery: a gated restart schedules no retry");
    ClFhSetClock(RdcuClClockMs() + 10);
    Work();
    CHECK(Queued() == 0, "default host recovery: the gated restart stays stopped");
    Teardown();
}

static void TestReadWhileRestoreOwed(void)
{
    static const UCHAR frame[] = { 2, 2, 0x55 };
    WINUSB_VID_STATUS st;
    WINUSB_VID_CONTROL ctl;
    WINUSB_VID_FRAME_HDR h;

    CHECK(Setup(0x0100, 1), "restore read: attach");
    SetVideoHost(0, 1, NULL);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "restore read: start");
    DeliverBulk(frame, sizeof(frame));
    memset(&ctl, 0, sizeof(ctl));
    ctl.Selector = WINUSB_VCTL_BRIGHTNESS;
    OnControl = PeerReset;
    CHECK(RdcuVdControl(Inst, &ctl) == RDCUCL_OK && CamOf().Streaming && PipesOpen() == 0,
          "restore read: reset closes the pipe and leaves restore owed");
    CHECK(RdcuVdReadFrame(Inst, 0, NULL, 0, &h) == RDCUCL_E_BUSY && Get(0, sizeof(FrameBuf)) > 0,
          "restore read: the piece reader waits for restore even with an old frame ready");
    Work();
    CHECK(Queued() == 6, "restore read: Work restores the stream");
    Teardown();
}

static void TestDefaultBulkFraming(void)
{
    static const UCHAR malformed[] = { 1, 0, 0x55 };
    static const UCHAR tail[] = { 0x72, 0x73 };
    WINUSB_VID_STATUS st;
    UCHAR data[513];

    CHECK(Setup(0x0100, 1), "default framing: attach");
    FakeLe.MaxTransfer = sizeof(data);
    Cam.Payload = 1536;
    CHECK(Start(1, 1, 0, &st) == RDCUCL_OK, "default framing: start JPEG with split payloads");
    DeliverBulk(malformed, sizeof(malformed));
    memset(data, 0x71, sizeof(data));
    data[0] = 2; data[1] = 2;
    DeliverBulk(data, sizeof(data));
    CHECK(Readies == 0, "default framing: full request still holds EOF");
    DeliverBulk(tail, sizeof(tail));
    CHECK(Get(0, sizeof(FrameBuf)) > 0 && Hdr->Bytes == 513 && Hdr->Flags == 0,
          "default framing: short continuation ends a frame without JPEG markers");
    Teardown();
}

static void TestDefaultBulkRestart(void)
{
    static const UCHAR frame[] = { 2, 2, 0x55 };
    WINUSB_VID_STATUS st;
    CHECK(Setup(0x0100, 1), "default bulk restart: attach");
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK && RdcuVdStop(Inst) == RDCUCL_OK &&
          Start(2, 0, 0, &st) == RDCUCL_OK, "default bulk restart: stop and start");
    DeliverBulk(frame, sizeof(frame));
    CHECK(Get(0, sizeof(FrameBuf)) > 0 && Hdr->Bytes == 1 && Hdr->Flags == 0 &&
          FrameBuf[sizeof(*Hdr)] == frame[2] && FakeLe.PipeResets == 0,
          "default bulk restart: first frame still delivered");
    Teardown();
}

static void TestHeaderFields(void)
{
    static const UCHAR flags[] = { 0x04, 0x08, 0x0C };
    static const UCHAR lengths[] = { 6, 8, 12 };
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR out[8];
    int i;

    CHECK(Setup(0x0100, 0), "payload header fields: attach");
    SetVideoHost(0, 1, NULL);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "payload header fields: start H264");
    for (i = 0; i < 3; i++) {
        Pay(0, 0, 0, 0, Pat, 1);
        Pay(1, 0, 0, 0, Pat + 1, 1);
        Pk[1].Data[1] |= flags[i];       /* declares fields with a two-byte header */
        Pay(2, 0, 1, 0, Pat + 2, 1);
        DeliverIso(3);
        CHECK(Readies == i && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == RDCUCL_E_BUSY,
              "payload header fields: short optional fields spoil the frame");

        Pay(0, 1, 1, 0, Pat, lengths[i] - 1);
        Pk[0].Data[0] = lengths[i];
        Pk[0].Data[1] |= flags[i];
        Pk[0].Data[lengths[i]] = Pat[3];
        DeliverIso(1);
        CHECK(Readies == i + 1 && RdcuVdReadFrame(Inst, 0, out, sizeof(out), &h) == 1 &&
              h.Sequence == (ULONG)(i + 1) && h.Flags == 0 && out[0] == Pat[3],
              "payload header fields: next frame with complete optional fields is clean");
    }
    Teardown();

    CHECK(Setup(0x0100, 0), "legacy payload header fields: attach");
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "legacy payload header fields: start H264");
    Pay(0, 0, 0, 0, Pat, 1);
    Pay(1, 0, 0, 0, Pat + 1, 1);
    Pk[1].Data[1] |= 0x04;
    Pay(2, 0, 1, 0, Pat + 2, 1);
    DeliverIso(3);
    CHECK(Readies == 1 && Get(0, 4000) == sizeof(*Hdr) + 3 && Hdr->Flags == 0 &&
          memcmp(FrameBuf + sizeof(*Hdr), Pat, 3) == 0, "legacy payload header fields: short PTS is accepted");
    Teardown();
}

#ifdef RDCUVD_HOST_TEST
void RdcuVdTestSequence(RDCUCL_INST *u, ULONG Seed);
static void TestEmptyFrameErrors(int bulk)
{
    static const UCHAR empty[] = { 2, 0 };
    static const UCHAR eof[] = { 2, 0x22 };        /* still, FID 0 */
    static const UCHAR next[] = { 2, 3, 0x44 };
    static const UCHAR damaged[] = { 2, 0x62, 0x55 };
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR out;

    CHECK(Setup(0x0100, bulk), "empty frame errors: attach");
    SetVideoHost(0, 1, NULL);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "empty frame errors: start H264");
    if (bulk) {
        DeliverBulk(empty, sizeof(empty));
        CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_SHORT, 0), "empty frame errors: bulk payload lost");
        DeliverBulk(eof, sizeof(eof));
    } else {
        Pay(0, 0, 0, 0, NULL, 0);
        Lost(1);
        Lost(2);
        Pay(3, 0, 1, 0, NULL, 0);
        StillBit(3);
        DeliverIso(4);
    }
    CHECK(Readies == 0 && RdcuVdTestErrors(Inst) == 1, "empty frame errors: damaged still counts at EOF");
    if (bulk) {
        DeliverBulk(next, sizeof(next));
    } else {
        Pay(0, 1, 1, 0, next + 2, 1);
        DeliverIso(1);
    }
    CHECK(Readies == 1 && RdcuVdTestErrors(Inst) == 1, "empty frame errors: FID toggle does not count the still twice");
    CHECK(RdcuVdReadFrame(Inst, 0, &out, 1, &h) == 1 && h.Flags == 0 && out == next[2],
          "empty frame errors: following frame is clean");
    if (bulk) {
        DeliverBulk(damaged, sizeof(damaged));
    } else {
        Pay(0, 0, 1, 1, damaged + 2, 1);
        StillBit(0);
        DeliverIso(1);
    }
    CHECK(Readies == 1 && RdcuVdTestErrors(Inst) == 2, "empty frame errors: damaged nonempty still also counts once");
    if (bulk) {
        DeliverBulk(next, sizeof(next));
        CHECK(Readies == 2 && RdcuVdTestErrors(Inst) == 2, "empty frame errors: nonempty still counted only at EOF");

        DeliverBulk(empty, sizeof(empty));
        CHECK(FakeLeComplete(PipeOf(0x82), RDCUCL_E_SHORT, 0), "empty frame errors: bulk payload lost without EOF");
        DeliverBulk(empty, sizeof(empty));
        DeliverBulk(next, sizeof(next));
        CHECK(Readies == 3 && RdcuVdTestErrors(Inst) == 3, "empty frame errors: empty bulk frame counts at FID toggle");
    }
    Teardown();
}

static void TestPieceSequenceWrap(void)
{
    WINUSB_VID_STATUS st;
    WINUSB_VID_FRAME_HDR h;
    UCHAR out;
    ULONG i;

    CHECK(Setup(0x0100, 0), "piece wrap: attach");
    SetVideoHost(0, 1, NULL);
    RdcuVdTestSequence(Inst, 0xFFFFFFFEUL);
    CHECK(Start(2, 0, 0, &st) == RDCUCL_OK, "piece wrap: start H264");
    for (i = 0; i < 3; i++) {
        Pay(0, (int)(i & 1), 1, 0, Pat + i, 1);
        DeliverIso(1);
        CHECK(RdcuVdReadFrame(Inst, 0, &out, 1, &h) == 1 && h.Sequence == 0xFFFFFFFFUL + i && out == Pat[i],
              "piece wrap: each new sequence is readable");
        CHECK(RdcuVdReadFrame(Inst, 0, &out, 1, &h) == RDCUCL_E_BUSY, "piece wrap: a frame is read once");
    }
    /* Model a full cycle since reading sequence 1. */
    RdcuVdTestSequence(Inst, 0);
    Pay(0, 1, 1, 0, Pat + 3, 1);
    DeliverIso(1);
    CHECK(RdcuVdReadFrame(Inst, 0, &out, 1, &h) == 1 && h.Sequence == 1 && out == Pat[3],
          "piece wrap: a pending frame with the last read sequence is readable");
    CHECK(RdcuVdReadFrame(Inst, 0, &out, 1, &h) == RDCUCL_E_BUSY, "piece wrap: repeated sequence is read once");
    Teardown();
}
#endif

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuvdtcBody)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    /* A leaked scan count would also hang later cases at Stop or detach. */
    TestStopDuringScan();
    TestFormats();
    TestShort();
    TestOverrun();
    TestProbe();
    TestAlternate();
    TestFrames();
    TestBulkMiddleLoss(RDCUCL_E_IO);
    TestBulkMiddleLoss(RDCUCL_E_STALL);
    TestBulkSplitLoss(0, 0);
    TestBulkSplitLoss(1, 0);
    TestBulkSplitLoss(3, 0);
    TestBulkSplitLoss(1, 1);
    TestBulkSkipEnds();
    TestBulkShortCompletion(512);
    TestBulkShortCompletion(0);
    TestBulkSkipUnaligned();
    TestBulkStopReset();
    TestBulkStallDuringStop();
    TestDeviceResetDuringBulkStop();
    TestVideoGap();
    TestBulkLostEnd();
    TestBulkMiddleLossDef(RDCUCL_E_IO);
    TestBulkMiddleLossDef(RDCUCL_E_STALL);
    TestBulkSplitLossDef(0, 0);
    TestBulkSplitLossDef(1, 0);
    TestBulkSplitLossDef(3, 0);
    TestBulkSplitLossDef(1, 1);
    TestBulkSkipEndsDef();
    TestBulkShortCompletionDef(512);
    TestBulkShortCompletionDef(0);
    TestBulkSkipUnalignedDef();
    TestBulkStopResetDef();
    TestBulkStallDuringStopDef();
    TestDeviceResetDuringBulkStopDef();
    TestVideoGapDef();
    TestBulkLostEndDef();
    TestStream();
    TestOrder();
    TestControls();
    TestAuto();
    TestSigned();
    TestChecks();
    TestChecksMore();
    TestProbeMore();
    TestStill();
    TestStillMore();
    TestHostQueue();
    TestHostXferMax();
    TestPlan();
    TestRestartPlan();
    TestLongQueueOrder();
    TestPieces();
    TestPieceJpeg();
    TestBulkLoss();
    TestBulkLossBoundary();
    TestBulkLossEmpty();
    TestIsoLossEmptyEof();
    TestLossAfterEof(1);
    TestLossAfterEof(0);
    TestFixedFid(0);
    TestFixedFid(1);
    TestFrameBasedLoss(0);
    TestFrameBasedLoss(1);
    TestFrameBasedLossWithinFid();
    TestResetBeforePlan();
    TestRetryAlternateZero();
    TestRetryOpenCleanup();
    TestFullSplitBulkLoss();
    TestBulkUnlearnedHeader();
    TestBulkPacketEnd();
    TestWireCamera();
    TestUvcBulkFrame(640, 480, 614400UL, UVC_PAYLOAD);
    TestUvcBulkFrame(640, 480, 614400UL, 20480);
    TestUvcBulkFrame(640, 480, 614400UL, 4096);
    TestUvcBulkFrame(160, 120, 38400UL, UVC_PAYLOAD);
    TestUvcBulkFrame(160, 120, 38400UL, 20480);
    TestUvcBulkFrame(160, 120, 38400UL, 16384);
    TestUvcBulkFrame(160, 120, 38400UL, 4096);
    TestBulkSplitBoundaries();
    TestLossMarksAtStart();
    TestWirePartialStart();
    TestWireFullPayloads(CAMERA_PAYLOAD_UNEVEN);
    TestWireFullPayloads(5 * CAMERA_PACKET);
    TestWireOverrun();
    TestWireEofSpill(0, 0);
    TestWireEofSpill(1, 0);
    TestWireEofSpill(0, 1);
    TestWireEofSpill(1, 1);
    TestWireEofSpill(0, 2);
    TestWireEofSpill(1, 2);
    TestResetDuringHaltClear();
    TestBulkPipeReset();
    TestBulkLostWorkScan();
    TestPlanLifetime();
    TestBulkRestartReset();
    TestRestartFailureDuringReset();
    TestRecoveryBeforeResetBegin();
    TestSecondResetAtRecovery();
    TestBulkRanAfterReset();
    TestBulkRefusedFirstSubmit();
    TestBulkSubmitGeneration();
    TestBulkStopBeforeRestoreWork();
    TestBulkStartClearsSearch();
    TestMalformedHeader(0);
    TestMalformedHeader(1);
    TestHeaderFields();
    TestIsoQueueGap(1, 1);
    TestIsoQueueGap(0, 1);
    TestIsoQueueGap(0, 0);
    TestIsoStartFrames();
    TestLossBeforeFirstHeader();
    TestBulkFalseProof();
    TestDefaultBulkRestart();
    TestDefaultBulkFraming();
    TestReadWhileRestoreOwed();
    TestAlternateRetryGate();
    TestDefaultHostRecoveryGates();
#ifdef RDCUVD_HOST_TEST
    TestBulkHostStartErrors();
    TestBulkHostStartDeadline();
    TestBulkPaceAndErrors();
    TestEmptyFrameErrors(0);
    TestEmptyFrameErrors(1);
    TestPieceSequenceWrap();
#endif
    printf("rdcuvdtc: %d checks, %d failures\n", Checks, Fails);
    return Fails ? 1 : 0;
}
