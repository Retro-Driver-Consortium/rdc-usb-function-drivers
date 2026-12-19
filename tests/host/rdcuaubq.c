/* Host test of the AUDIOWIN sound bridge (record 0105, section 9).
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "rdcuauen.h"

#define RING_SIZE 65536UL
#define LEAD (48 * 70 * 4)

static struct {
    struct winring Ring;
    u8 Data[RING_SIZE];
    struct winbrmidi Midi;
    struct winbrmidiin Input;
} Producer;
static struct winbridge Peer, Published;
static struct adev Output[2], Midi[2];
static struct adevops AudioOps, MidiOps;
static u8 Samples[2][RING_SIZE], Sent[160];
static u32 Position;
static int Present, Maps, Publishes, Starts, Opens, Closes, SentCount, InputRead, Busy;
static unsigned Checks, Failures;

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
static struct winring *MapRing(struct winbridge *p)
{
    CK(p == &Peer);
    Maps++;
    return &Producer.Ring;
}
static void Publish(struct winbridge *p) { Published = *p; Publishes++; }
static struct winring *OrdinaryRing(u32 at) { return at == 1 ? &Producer.Ring : NULL; }

static int Start(struct adev *a, int dir)
{
    CK(!dir && a == &Output[0]);
    Starts++;
    return 0;
}
static void Stop(struct adev *a, int dir) { (void)a; (void)dir; }
static u32 Pos(struct adev *a, int dir) { (void)a; (void)dir; return Position; }

static int Send(struct adev *a, const u8 *bytes, int count)
{
    CK(a == &Midi[0]);
    if (Busy) return 1;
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
    Maps = Publishes = Starts = Opens = Closes = SentCount = InputRead = Busy = 0;
    Present = 1;
    host.ring = OrdinaryRing;
    host.lat = 70;
    host.nosynth = 1;
    if (bridge) host.magic = 0x12345678UL;
    host.bridge_peer = bridge ? FindPeer : NULL;
    host.bridge_ring = MapRing;
    host.bridge_publish = Publish;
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
    CK(!Starts && !Published.state && !Published.beat);
    Producer.Ring.size = RING_SIZE;
    Producer.Ring.magic = 0;
    aeng_poll();
    CK(!Starts && !Published.state && !Published.beat);
    Producer.Ring.magic = WINRING_MAGIC;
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
    CK(!Opens && !InputRead);
    Producer.Midi.rsv = WINBR_MIDIIN;
    Producer.Input.magic = WINBR_MIDIIN;
    Producer.Input.rd = 2;
    Producer.Input.wr = WINBR_MQ;
    aeng_poll();
    CK(Opens == 1 && InputRead == 2);
    CK(Producer.Input.wr == WINBR_MQ + 2);
    CK(Producer.Input.q[0] == 0x80 && Producer.Input.q[1] == 0x81);
    aeng_poll();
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

int main(void)
{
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
    Disabled();
    printf("rdcuaubq: %u checks, %u failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
