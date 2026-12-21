/* Host test of the AUDIOWIN sound bridge (record 0105, section 9).
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcuauen.h"

#define RING_SIZE 65536UL
#define LIMIT_RING 1048576UL
#define LARGE_RING (2 * LIMIT_RING)
#define LEAD (48 * 70 * 4)

static struct {
    struct winring Ring;
    u8 Data[RING_SIZE];
    struct winbrmidi Midi;
    struct winbrmidiin Input;
    u8 Tail[LARGE_RING - RING_SIZE];
} Producer;
#define WAVE_SIZE 61440UL
#define GUARD_SIZE 32
static struct {
    u8 Before[GUARD_SIZE];
    struct winring Ring;
    u8 Data[WAVE_SIZE];
    u8 After[GUARD_SIZE];
} Wave;
static struct winbridge Peer, Published;
static struct adev Output[2], Midi[2];
static struct adevops AudioOps, MidiOps;
static u8 Samples[2][RING_SIZE], Sent[160];
static u32 Position, Mapped;
static int Present, Maps, Publishes, Starts, Opens, Closes, SentCount, InputRead, Busy;
static int StartFails;
static unsigned Checks, Failures, ReadCalls;

static void Check(int ok, const char *what, unsigned line)
{
    Checks++;
    if (!ok) {
        Failures++;
        printf("FAIL line %u: %s\n", line, what);
    }
}
#define CK(x) Check((x) != 0, #x, __LINE__)

static struct winbridge *FindPeer(void) { return Present ? &Peer : NULL; }
static struct winring *MapRing(struct winbridge *p, u32 *mapped)
{
    CK(p == &Peer);
    Maps++;
    *mapped = Mapped;
    return &Producer.Ring;
}
static void Publish(struct winbridge *p) { Published = *p; Publishes++; }
static struct winring *OrdinaryRing(u32 at)
{
    if (at == 2) return &Wave.Ring;
    return at == 1 ? &Producer.Ring : NULL;
}

static int Start(struct adev *a, int dir)
{
    CK(a == &Output[0] && (dir == 0 || (a->caps & WINAC_IN)));
    Starts++;
    return StartFails;
}
static void Stop(struct adev *a, int dir) { (void)a; (void)dir; }
static u32 Pos(struct adev *a, int dir) { (void)a; (void)dir; return Position; }

static int Send(struct adev *a, const u8 *bytes, int count)
{
    CK(a == &Midi[0]);
    if (Busy) return Busy;
    CK(count > 0 && count <= (int)sizeof(Sent) - SentCount);
    if (count <= 0 || count > (int)sizeof(Sent) - SentCount) return 2;
    memcpy(Sent + SentCount, bytes, (size_t)count);
    SentCount += count;
    return 0;
}

static int Receive(struct adev *a, u8 *bytes, int max, int cmd)
{
    int n = 0;
    CK(a == &Midi[0]);
    if (cmd == 1) { Opens++; return 0; }
    if (cmd == 2) { Closes++; return 0; }
    ReadCalls++;
    CK(max > 0);
    while (n < max && InputRead < 6)
        bytes[n++] = (u8)(0x80 + InputRead++);
    return n;
}

static void Fresh(int bridge)
{
    struct aehost host;
    int i;
    memset(&host, 0, sizeof(host));
    memset(&Producer, 0, sizeof(Producer));
    memset(&Peer, 0, sizeof(Peer));
    memset(&Published, 0, sizeof(Published));
    memset(Output, 0, sizeof(Output));
    memset(Midi, 0, sizeof(Midi));
    Position = 0;
    StartFails = 0;
    ReadCalls = 0;
    Maps = Publishes = Starts = Opens = Closes = SentCount = InputRead = Busy = 0;
    Present = 1;
    Mapped = sizeof(Producer.Ring) + RING_SIZE + sizeof(Producer.Midi) + sizeof(Producer.Input);
    host.ring = OrdinaryRing;
    host.lat = 70;
    host.nosynth = 1;
    if (bridge) host.magic = 0x12345678UL;
    host.bridge_peer = bridge == 2 ? NULL : FindPeer;
    host.bridge_ring = MapRing;
    host.bridge_publish = bridge ? Publish : NULL;
    aeng_init(&host);

    AudioOps.start = Start;
    AudioOps.stop = Stop;
    AudioOps.pos = Pos;
    MidiOps.midi = Send;
    MidiOps.midiin = Receive;
    for (i = 0; i < 2; i++) {
        Output[i].ops = &AudioOps;
        Output[i].caps = WINAC_OUT;
        Output[i].out.buf = Samples[i];
        Output[i].out.size = RING_SIZE;
        Output[i].out.period = 1024;
        Output[i].out.rate = 48000;
        Output[i].out.present = 1;
        Midi[i].ops = &MidiOps;
        Midi[i].midiout = 1;
        Midi[i].caps = WINAC_MIDIIN;
        CK(adev_register(&Output[i]) == i * 2);
        CK(adev_register(&Midi[i]) == i * 2 + 1);
    }
    Peer.magic = WINBR_MAGIC;
    Peer.phys = 1;
    Peer.size = RING_SIZE;
    Peer.rate = 44100;
    Peer.state = 1;
    Producer.Ring.size = RING_SIZE;
    Producer.Ring.magic = WINRING_MAGIC;
}

static void Play(void)
{
    unsigned i, count = 0;
    for (i = 0; i < 4410; i++) {
        Producer.Data[i * 4] = 0x10;
        Producer.Data[i * 4 + 1] = 0x27;
    }
    Producer.Ring.wr = 4410 * 4;
    aeng_poll();
    CK(Published.magic == WINBR_MAGIC && Published.state == 1 && Published.beat == 1);
    CK(Published.outs == (2 | WINBR_HASMIDI));
    CK(Starts == 1 && aeng_busy(&Output[0], 0));
    CK(!aeng_busy(&Output[1], 0));
    for (i = 0; i < 20; i++) {
        Position += 512 * 4;
        aeng_poll();
    }
    for (i = 0; i < 6000; i++)
        if (Samples[0][LEAD + i * 4] || Samples[0][LEAD + i * 4 + 1]) count++;
    CK(count >= 4797 && count <= 4815);
    CK(Producer.Ring.rd == Producer.Ring.wr);
    CK(Published.beat == 21);
}

static void Restart(void)
{
    Fresh(1);
    Producer.Ring.wr = 1024 * 4;
    aeng_poll();
    /* An unchanged stream would consume at 44.1 kHz. */
    Peer.seq++;
    Peer.rate = 48000;
    Position = 512 * 4;
    aeng_poll();
    CK(Producer.Ring.rd == 512 * 4);
    CK(Published.beat == 2 && Starts == 1);
    aeng_shutdown();
}

static void Refusals(void)
{
    Fresh(1);
    Producer.Ring.size -= 4;
    aeng_poll();
    Check(!Starts && !Published.state && !Published.beat, "mismatched ring size", __LINE__);
    aeng_shutdown();

    Fresh(1);
    Producer.Ring.magic = 0;
    aeng_poll();
    Check(!Starts && !Published.state && !Published.beat, "wrong ring magic", __LINE__);
    aeng_shutdown();

    Fresh(1);
    aeng_poll();
    CK(aeng_busy(&Output[0], 0));
    Peer.state = 0;
    aeng_poll();
    CK(!aeng_busy(&Output[0], 0) && !Published.state && Published.beat == 1);
    Peer.state = 1;
    aeng_poll();
    Peer.magic = 0;
    aeng_poll();
    CK(!aeng_busy(&Output[0], 0) && !Published.state && Published.beat == 2);
    Peer.magic = WINBR_MAGIC;
    aeng_poll();
    Present = 0;
    aeng_poll();
    CK(!aeng_busy(&Output[0], 0) && !Published.state && Published.beat == 3);
    Present = 1;
    aeng_poll();
    Output[0].caps = Output[1].caps = 0;
    aeng_poll();
    CK(!aeng_busy(&Output[0], 0) && !Published.state && Published.beat == 4);
    CK(Published.outs == WINBR_HASMIDI);
    Output[0].caps = WINAC_OUT;
    aeng_poll();
    CK(aeng_busy(&Output[0], 0));
    Producer.Ring.wr = 1024 * 4;
    Producer.Ring.size -= 4;
    Output[0].fastpoll = 1;
    Position = 512 * 4;
    aeng_tick();
    CK(Producer.Ring.rd == 0);
    aeng_poll();
    CK(!aeng_busy(&Output[0], 0) && !Published.state && Published.beat == 5);
    aeng_shutdown();
    CK(!Published.state && !Published.outs);
}

static void Queues(void)
{
    unsigned i;
    Fresh(1);
    Producer.Ring.rsv[0] = WINBR_MIDI;
    Producer.Midi.magic = WINBR_MIDI;
    Producer.Midi.rd = 0;
    Producer.Midi.wr = 20;
    Busy = 2;
    aeng_poll();
    Check(!SentCount && Producer.Midi.rd == 20,
          "a MIDI output that answers gone does not stall the queue", __LINE__);
    Busy = 0;
    Producer.Midi.wr = 23;
    Producer.Midi.q[20] = 0x90; Producer.Midi.q[21] = 0x40; Producer.Midi.q[22] = 0x7f;
    aeng_poll();
    Check(SentCount == 3 && Producer.Midi.rd == 23,
          "bytes after a gone answer are delivered when the output works", __LINE__);
    aeng_shutdown();
    Fresh(1);
    Producer.Ring.rsv[0] = WINBR_MIDI;
    Producer.Midi.magic = WINBR_MIDI;
    Producer.Midi.rd = WINBR_MQ - 4;
    Producer.Midi.wr = Producer.Midi.rd + 137;
    for (i = 0; i < 137; i++)
        Producer.Midi.q[(Producer.Midi.rd + i) % WINBR_MQ] = (u8)i;
    Busy = 1;
    aeng_poll();
    CK(!SentCount && Producer.Midi.rd == WINBR_MQ - 4);
    Busy = 0;
    aeng_poll();
    CK(SentCount == 137 && Producer.Midi.rd == Producer.Midi.wr);
    for (i = 0; i < 137; i++) CK(Sent[i] == (u8)i);
    Producer.Input.magic = WINBR_MIDIIN;
    aeng_poll();
    Check(!Opens && !ReadCalls, "MIDI input without MIDN stays closed", __LINE__);
    Producer.Midi.rsv = WINBR_MIDIIN;
    Producer.Input.rd = 2;
    Producer.Input.wr = WINBR_MQ;
    aeng_poll();
    CK(Opens == 1 && InputRead == 2);
    CK(Producer.Input.wr == WINBR_MQ + 2);
    CK(Producer.Input.q[0] == 0x80 && Producer.Input.q[1] == 0x81);
    ReadCalls = 0;
    aeng_poll();
    Check(!ReadCalls, "full MIDI input queue does not read the device", __LINE__);
    CK(InputRead == 2 && Producer.Input.wr == WINBR_MQ + 2);
    Producer.Input.rd += 4;
    aeng_poll();
    CK(InputRead == 6 && Producer.Input.wr == WINBR_MQ + 6);
    for (i = 0; i < 6; i++) CK(Producer.Input.q[i] == 0x80 + i);
    Producer.Midi.rsv = 0;
    aeng_poll();
    CK(Closes == 1);
    Producer.Midi.rsv = WINBR_MIDIIN;
    aeng_poll();
    Present = 0;
    aeng_poll();
    CK(Opens == 2 && Closes == 2);
    aeng_shutdown();
}

static void RefuseMapping(u32 size, u32 mapped, const char *what)
{
    Fresh(1);
    Peer.size = Producer.Ring.size = size;
    Mapped = mapped;
    aeng_poll();
    Check(!Starts && !Published.state && !Published.beat, what, __LINE__);
    aeng_shutdown();
}

static void Mapping(void)
{
    u32 header = sizeof(Producer.Ring);
    u32 pcm = header + RING_SIZE;
    u32 output = pcm + sizeof(Producer.Midi);
    RefuseMapping(RING_SIZE, 0, "zero mapped extent");
    RefuseMapping(RING_SIZE, header - 1, "truncated ring header");
    RefuseMapping(RING_SIZE, pcm - 1, "truncated PCM region");
    RefuseMapping(2 * RING_SIZE, pcm, "equal claims exceed the mapping");
    RefuseMapping(20, header + 20, "PCM size is not a power of two");
    RefuseMapping(LARGE_RING, header + LARGE_RING, "PCM exceeds the supported bound");
    RefuseMapping(LIMIT_RING + 4, header + LIMIT_RING + 4,
                  "PCM exceeds 1 MiB by four bytes");
    RefuseMapping(0, header, "zero PCM size");
    RefuseMapping(2, header + 2, "PCM cannot hold one stereo frame");

    Fresh(1);
    Peer.size = Producer.Ring.size = LIMIT_RING;
    Mapped = header + LIMIT_RING;
    aeng_poll();
    Check(Starts == 1 && Published.state && Published.beat == 1,
          "exactly 1 MiB of mapped PCM is accepted", __LINE__);
    aeng_shutdown();

    Fresh(1);
    Producer.Ring.rsv[0] = WINBR_MIDI;
    Producer.Midi.magic = WINBR_MIDI;
    Producer.Midi.wr = 1;
    Producer.Midi.rsv = WINBR_MIDIIN;
    Producer.Input.magic = WINBR_MIDIIN;
    Mapped = output - 1;
    aeng_poll();
    CK(aeng_busy(&Output[0], 0) && !SentCount && !Opens);
    Mapped = output + sizeof(Producer.Input) - 1;
    aeng_poll();
    CK(SentCount == 1 && !Opens && !InputRead);
    Mapped++;
    aeng_poll();
    CK(Opens == 1 && InputRead == 6);
    aeng_shutdown();
    CK(Closes == Opens && Opens == 1);
}

static void Cursors(void)
{
    Fresh(1);
    Peer.rate = 48000;
    Producer.Ring.rd = RING_SIZE - 1;
    Producer.Ring.wr = Producer.Ring.rd + 64;
    aeng_poll();
    Position = 512 * 4;
    aeng_poll();
    CK(Producer.Ring.rd == RING_SIZE - 1);
    aeng_shutdown();

    Fresh(1);
    Peer.rate = 48000;
    Producer.Ring.wr = RING_SIZE * 3;
    aeng_poll();
    Position = 512 * 4;
    aeng_poll();
    CK(Producer.Ring.wr - Producer.Ring.rd <= RING_SIZE);
    aeng_shutdown();
}

static void PartialOverwrite(void)
{
    Fresh(1);
    Peer.rate = 48000;
    /* Byte zero belongs to the new turn. Frame one is the oldest complete frame. */
    Producer.Ring.wr = 2 * RING_SIZE + 1;
    Producer.Data[0] = 0x11;
    Producer.Data[4] = 0x22;
    Producer.Data[6] = 0x33;
    aeng_poll();
    Position = 4;
    aeng_poll();
    Check(Samples[0][LEAD] == 0x22 && Samples[0][LEAD + 2] == 0x33,
          "first decoded frame survives the one-byte overwrite", __LINE__);
    CK(Producer.Ring.rd == RING_SIZE + 8);
    aeng_shutdown();
}

static void PcmRollover(u32 first)
{
    Fresh(1);
    Peer.rate = 48000;
    Producer.Ring.rd = 0xFFFFFFFCUL;
    Producer.Ring.wr = 13;
    Producer.Data[RING_SIZE - 4] = 0x11;
    Producer.Data[0] = 0x22;
    Producer.Data[4] = 0x33;
    Producer.Data[8] = 0x44;
    Producer.Data[12] = 0x55;
    aeng_poll();
    Position = first;
    aeng_poll();
    CK(Producer.Ring.rd == first - 4);
    Position = LEAD;
    aeng_poll();
    CK(Producer.Ring.rd == 12);
    CK(Samples[0][LEAD] == 0x11 && Samples[0][LEAD + 4] == 0x22);
    CK(Samples[0][LEAD + 8] == 0x33 && Samples[0][LEAD + 12] == 0x44);
    CK(Samples[0][LEAD + 16] == 0);
    aeng_shutdown();
}

static void WaveInit(u32 start)
{
    memset(&Wave, 0xA5, sizeof(Wave));
    memset(&Wave.Ring, 0, sizeof(Wave.Ring));
    Wave.Ring.magic = WINRING_MAGIC;
    Wave.Ring.size = WAVE_SIZE;
    Wave.Ring.rd = Wave.Ring.wr = start;
    Wave.Ring.rsv[1] = 0xA5A5A5A5UL;
}

static void WaveGuards(void)
{
    u32 i;
    for (i = 0; i < GUARD_SIZE; i++) {
        CK(Wave.Before[i] == 0xA5);
        CK(Wave.After[i] == 0xA5);
    }
    CK(Wave.Ring.rsv[1] == 0xA5A5A5A5UL);
}

/* The program locates each frame from the shared 32-bit counter. */
static void WaveFrame(u32 count, u8 *pcm, u32 frame, int write)
{
    u32 i, off = count % WAVE_SIZE;
    for (i = 0; i < frame; i++) {
        u8 *byte = &Wave.Data[(off + i) % WAVE_SIZE];
        if (write) *byte = pcm[i];
        else pcm[i] = *byte;
    }
}

static void WaveSamples(u32 i, u32 bs, u32 ch, s16 *samples, u8 *pcm)
{
    memset(pcm, 0, bs * ch);
    samples[0] = (s16)(0x1234 + i);
    samples[1] = ch == 2 ? (s16)(0x6543 - i) : samples[0];
    pcm[bs - 2] = (u8)samples[0];
    pcm[bs - 1] = (u8)(samples[0] >> 8);
    if (ch == 2) {
        pcm[bs * 2 - 2] = (u8)samples[1];
        pcm[bs * 2 - 1] = (u8)(samples[1] >> 8);
    }
}

static void StreamRollover(u32 bits, u32 ch, int dir)
{
    struct winring *r = &Wave.Ring;
    struct adev *a = &Output[0];
    u32 bs = bits / 8, frame = bs * ch, total = WAVE_SIZE / frame + 8;
    /* Start on a physical frame boundary. The counter wraps in the first
       batch, shifting the 3- and 6-byte frames before they reach the tail. */
    u32 start = 0UL - (16384 % frame + 2 * frame);
    u32 done = 0, id = 0, split = 0;

    Fresh(0);
    WaveInit(start);
    if (dir) {
        a->caps |= WINAC_IN;
        a->in = a->out;
    }
    CK(aeng_open(0, dir, 2, 48000, bits, ch, 0, &id) == WINE_OK);
    CK(aeng_ctl(id, AC_START, 0) == WINE_OK);
    while (done < total) {
        u32 i, n = total - done;
        if (n > 256) n = 256;
        for (i = done; i < done + n; i++) {
            s16 samples[2];
            u8 pcm[6];
            WaveSamples(i, bs, ch, samples, pcm);
            if (dir) {
                memcpy(Samples[0] + (i * 4) % RING_SIZE, samples, sizeof(samples));
            } else {
                WaveFrame(r->wr, pcm, frame, 1);
                r->wr += frame;
            }
        }
        Position = ((done + n) * 4 + (dir ? 0 : LEAD - LEAD / 3)) % RING_SIZE;
        aeng_poll();
        for (i = done; i < done + n; i++) {
            s16 samples[2], got[2];
            u8 pcm[6], bytes[6];
            u32 count = start + i * frame;
            if (WAVE_SIZE - count % WAVE_SIZE < frame) split++;
            WaveSamples(i, bs, ch, samples, pcm);
            if (dir) {
                WaveFrame(r->rd, bytes, frame, 0);
                Check(!memcmp(bytes, pcm, frame),
                      "capture preserves exact PCM through counter wrap", __LINE__);
                r->rd += frame;
            } else {
                memcpy(got, Samples[0] + (LEAD + i * 4) % RING_SIZE, sizeof(got));
                Check(got[0] == samples[0] && got[1] == samples[1],
                      "playback preserves exact PCM through counter wrap", __LINE__);
            }
        }
        done += n;
        CK(r->rd == start + done * frame && r->wr == r->rd);
        if (dir) CK(r->pos == r->wr);
        WaveGuards();
    }
    CK(split == (frame == 4 ? 0UL : 1UL));
    aeng_shutdown();
}

static void PadAt(u32 start)
{
    struct ahw *out = &Output[0].out;
    u32 i, off = start % WAVE_SIZE, end = start + 960 * 4;
    int id;
    Fresh(0);
    WaveInit(start);
    id = aeng_rt_open(&Wave.Ring, 48000, MX_WAVE);
    CK(id >= 0);
    aeng_rt_run(id, 1);
    aeng_rt_run(id, 0);
    Wave.Ring.rd = Wave.Ring.wr = start;
    memset(Wave.Data, 0xA5, sizeof(Wave.Data));
    out->fill = 0;
    Position = 4;
    aeng_poll();
    CK(Wave.Ring.rd == start && Wave.Ring.wr == end);
    for (i = start; i != end; i += 4) {
        u8 pcm[4];
        WaveFrame(i, pcm, sizeof(pcm), 0);
        CK(!pcm[0] && !pcm[1] && !pcm[2] && !pcm[3]);
    }
    CK(Wave.Data[(off + WAVE_SIZE - 1) % WAVE_SIZE] == 0xA5);
    CK(Wave.Data[((end - 4) % WAVE_SIZE + 4) % WAVE_SIZE] == 0xA5);
    WaveGuards();
    aeng_shutdown();
}

static void FailedStart(void)
{
    u32 id = 0;
    struct adev *a = &Output[0];

    Fresh(0);
    Present = 0;
    CK(aeng_open(0, 0, 1, 48000, 16, 2, 0, &id) == WINE_OK);
    CK(aeng_ctl(id, AC_START, 0) == WINE_OK && a->out.running && Starts == 1);
    /* Simulate lost hardware with the stream handle still open. */
    a->out.running = 0;
    StartFails = 1;
    Check(aeng_ctl(id, AC_START, 0) == WINE_BUSY,
          "failed START returns busy", __LINE__);
    CK(!a->out.running && Starts == 2);
    Producer.Ring.wr = 256;
    aeng_poll();
    CK(Producer.Ring.rd == 0);

    /* Restart the direction through another open and give it room to mix.
       The failed stream must stay paused even when the hardware runs. */
    StartFails = 0;
    CK(aeng_open(0, 0, 1, 48000, 16, 2, 0, &id) == WINE_OK && id == 2);
    CK(a->out.running && Starts == 3);
    Position = 1024;
    aeng_poll();
    Check(Producer.Ring.rd == 0, "failed START delivers no audio after hardware recovers", __LINE__);
    aeng_shutdown();
}

static void FailedOpen(void)
{
    u32 id = 0;

    Fresh(0);
    StartFails = 1;
    Check(aeng_open(0, 0, 1, 48000, 16, 2, 0, &id) == WINE_BUSY,
          "failed OPEN returns busy", __LINE__);
    CK(!Output[0].out.running && Starts == 1);
    StartFails = 0;
    Check(aeng_open(0, 0, 1, 48000, 16, 2, 0, &id) == WINE_OK && id == 1,
          "failed OPEN releases the first stream number", __LINE__);
    CK(Output[0].out.running && Starts == 2);
    aeng_shutdown();
}

static void RemovedStream(void)
{
    u32 id = 0;
    struct adev *a = &Output[0];
    Fresh(0);
    CK(aeng_open(0, 0, 1, 48000, 16, 2, 0, &id) == WINE_OK);
    Producer.Ring.flags = RF_GONE;
    Check(aeng_ctl(id, AC_START, 0) == WINE_NODEV,
          "start refuses a ring marked gone", __LINE__);
    Producer.Ring.flags = 0;
    a->gone = 1;
    Check(aeng_ctl(id, AC_START, 0) == WINE_NODEV,
          "start refuses a removed device with playback capability", __LINE__);
    a->gone = 0;
    aeng_remove(a);
    CK(a->gone && (Producer.Ring.flags & RF_GONE));
    CK(aeng_ctl(id, AC_START, 0) == WINE_NODEV);
    CK(!a->out.running && Starts == 1);
    CK(adev_register(a) == 0);
    Producer.Ring.flags &= ~RF_GONE;
    Check(aeng_ctl(id, AC_START, 0) == WINE_NODEV,
          "start refuses a stale handle after re-registration", __LINE__);
    CK(!a->out.running && Starts == 1);
    CK(aeng_ctl(id, AC_CLOSE, 0) == WINE_OK);
    CK(aeng_ctl(id, AC_START, 0) == WINE_BADFN);
    CK(!aeng_busy(a, 0));
    Producer.Ring.flags = RF_GONE | RF_OVERRUN;
    CK(aeng_open(0, 0, 1, 48000, 16, 2, 0, &id) == WINE_OK);
    CK(Producer.Ring.flags == RF_OVERRUN);
    CK(aeng_ctl(id, AC_START, 0) == WINE_OK);
    CK(aeng_ctl(id, AC_CLOSE, 0) == WINE_OK);
    aeng_shutdown();
}

static void QueueCounters(void)
{
    unsigned i;
    u32 start = 0xFFFFFFFEUL;
    Fresh(1);
    Producer.Ring.rsv[0] = WINBR_MIDI;
    Producer.Midi.magic = WINBR_MIDI;
    Producer.Midi.rsv = WINBR_MIDIIN;
    Producer.Input.magic = WINBR_MIDIIN;
    Producer.Midi.rd = Producer.Input.rd = start;
    Producer.Midi.wr = start + WINBR_MQ + 1;
    Producer.Input.wr = Producer.Midi.wr;
    aeng_poll();
    CK(!SentCount && Producer.Midi.rd == start);
    CK(!InputRead && Producer.Input.wr == start + WINBR_MQ + 1);
    Producer.Midi.wr = start + 6;
    Producer.Input.wr = start;
    for (i = 0; i < 6; i++)
        Producer.Midi.q[(start + i) % WINBR_MQ] = (u8)(0x70 + i);
    aeng_poll();
    CK(SentCount == 6 && Producer.Midi.rd == 4);
    CK(InputRead == 6 && Producer.Input.wr == 4);
    for (i = 0; i < 6; i++) {
        CK(Sent[i] == 0x70 + i);
        CK(Producer.Input.q[(start + i) % WINBR_MQ] == 0x80 + i);
    }
    aeng_shutdown();
}

static void MissingPeerFault(int sig)
{
    (void)sig;
    exit(3);
}

static void MissingPeer(void)
{
    Fresh(2);
    if (signal(SIGSEGV, MissingPeerFault) == SIG_ERR) {
        CK(0);
        return;
    }
    puts("rdcuaubq: polling without a peer callback");
    fflush(stdout);
    aeng_poll();
    CK(!Publishes && !Maps && !Starts);
    aeng_shutdown();
    CK(!Publishes && !Maps);
}

static void Disabled(void)
{
    u32 id = 0;
    Fresh(0);
    aeng_poll();
    CK(!Publishes && !Maps && !Starts);
    CK(aeng_open(0, 0, 1, 48000, 16, 2, 0, &id) == WINE_OK);
    CK(aeng_ctl(id, AC_START, 0) == WINE_OK);
    CK(Starts == 1 && aeng_busy(&Output[0], 0));
    aeng_shutdown();
    CK(!Publishes && !Maps);
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "missing-peer") == 0) {
        MissingPeer();
        return Failures ? 1 : 0;
    }
    if (argc != 1) return 2;
    CK(sizeof(struct winbridge) == 32);
    CK(sizeof(struct winbrmidi) == 512 && sizeof(struct winbrmidiin) == 512);
    CK(offsetof(struct winbridge, state) == 26 && offsetof(struct winbridge, beat) == 28);
    CK(offsetof(struct winbrmidi, q) == 16 && offsetof(struct winbrmidiin, q) == 16);
    CK(offsetof(struct winbridge, outs) == 27);
    Fresh(1);
    Play();
    aeng_shutdown();
    Restart();
    Refusals();
    Queues();
    Mapping();
    Cursors();
    PartialOverwrite();
    PcmRollover(4);
    PcmRollover(8);
    StreamRollover(24, 2, 0);
    StreamRollover(16, 2, 0);
    StreamRollover(24, 1, 0);
    StreamRollover(24, 2, 1);
    StreamRollover(16, 2, 1);
    StreamRollover(24, 1, 1);
    PadAt(WAVE_SIZE - 2);
    PadAt(0xFFFFFFFEUL);
    FailedStart();
    FailedOpen();
    RemovedStream();
    QueueCounters();
    Disabled();
    printf("rdcuaubq: %u checks, %u failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
