/* rdcuauen.h (WINUSB 1.4-pre's audio.h) - WIN sound engine: devices (HDA, AC'97, USB Audio) and streams.
   A stream lives in a ring buffer in conventional memory of the system VM, shared with
   WINSOUND.DRV (struct winring in winapi.h). The engine mixes all playback streams of a
   device into the device's hardware ring and converts its capture ring into the format
   of each recording stream. */
#ifndef RDCUAUEN_H
#define RDCUAUEN_H
#include "rdcuauet.h"

struct adev;

struct adevops {
    int (*start)(struct adev *a, int dir);          /* hardware ring of out (0) / in (1) running */
    void (*stop)(struct adev *a, int dir);
    u32 (*pos)(struct adev *a, int dir);            /* DMA position, bytes into the ring */
    void (*set_vol)(struct adev *a, int ctl, u32 lr);   /* MX_*: 0..65535 left | right << 16 */
    void (*set_src)(struct adev *a, int src);       /* AS_* input source */
    void (*poll)(struct adev *a);                   /* periodic work (jack sense, USB) */
    void (*shutdown)(struct adev *a);
    int (*midi)(struct adev *a, const u8 *msg, int len);   /* USB MIDI out: 0 taken, 1 busy, 2 too large */
    void (*mixed)(struct adev *a);                  /* out: the engine wrote the ring (fill / zeroed moved):
                                                       chips that play another format convert it here */
    int (*midiin)(struct adev *a, u8 *buf, int max, int cmd);  /* MIDI in: cmd 1 open, 2 close,
                                                       0 take up to max bytes -> count, < 0 none */
    void (*commit)(struct adev *a, u32 off, u32 n); /* the engine wrote bytes [off, off + n) of the
                                                       playback ring (ISA cards convert them) */
};

struct ahw {                    /* one direction: hardware ring, 16-bit stereo */
    u8 *buf;
    u32 size;                   /* bytes, multiple of the period */
    u32 period;                 /* bytes per period */
    u32 rate;
    u32 fill;                   /* out: bytes written ahead (total); in: bytes taken (total) */
    u32 hwtotal;                /* bytes the device has played / captured (total) */
    u32 lastpos;
    u8 running;
    u8 present;
    u8 users;                   /* open streams */
    u8 noflush;                 /* DMA is cache coherent */
    u32 idle;                   /* aeng_ms() when it became idle, 0 busy */
    u32 late;                   /* times the device played data we had not written yet */
    u32 zeroed;                 /* out: silence written up to here (total), ahead of fill */
    u32 latms;                  /* out: how far ahead to mix (ms), 0: the default of the platform */
    u32 adapt;                  /* out: ms added to the default after the device ran dry */
};

#define MAXADEV     8           /* sound devices of the engine */

struct adev {
    struct adevops *ops;
    void *priv;
    int index;                  /* device number seen by WINSOUND.DRV */
    u8 type;                    /* AT_* */
    u8 caps;                    /* WINAC_* */
    u8 insrcs;                  /* AS_* bits available */
    u8 insrc;
    u16 vid, pid;
    char name[48];
    struct ahw out, in;
    u32 vol[MX_COUNT];          /* MX_*: left | right << 16 */
    u8 hwvol;                   /* MX_MASTER is done by the hardware */
    u8 mute;                    /* MX_MUTE: master muted */
    u8 gone;                    /* removed (USB): streams stay, nothing is played */
    u8 midiout;                 /* USB MIDI */
    u8 irq;                     /* the controller's interrupt line (0xFF none) */
    u16 pcivid, pcidid;         /* the controller */
    u16 loc;                    /* PCI bus << 8 | device << 3 | function, 0xFFFF none */
    u8 hidden;                  /* internal (the sound bridge to WINUSB): not listed to Windows */
    u8 cad1;                    /* HD Audio: codec address + 1 (its devnode in Windows 95/98/ME), 0 other */
    u16 usbid;                  /* USB: the device id (its devnode in Windows 95/98/ME), 0 other */
    u8 fastpoll;                /* small hardware ring (AMD ACP 2.x): serviced at the RTC rate too */
};

#define AT_HDA  1
#define AT_AC97 2
#define AT_USB  3
#define AT_ENS  4               /* Ensoniq AudioPCI family */
#define AT_EMU  5               /* Creative EMU10K1 / EMU10K2 / CA0106 */

/* Contexts, in the words of the contract (src/include/rdcuclsv.h; record 0017, section 10.2):
   every function below, the synthesizer's too, is called in the host's work or deferred
   context, never in an interrupt, and one at a time: they share the engine's tables and its
   mixing buffers, so the host serializes every call (aeng_poll and aeng_tick among them, and
   aeng_ds_pos, which WINUSB 1.4-pre's comment reads without its lock) as one. None waits.
   The device's operations (struct adevops) and the host's table (struct aehost) are called
   from inside these calls, with that serialization held, and call none of them. A device
   given to adev_register stays where it is until aeng_shutdown has returned: the engine
   keeps it after adev_unregister and aeng_remove, to give it its number and settings again
   when it is registered again. */
int adev_register(struct adev *a);
void adev_unregister(struct adev *a);
struct adev *adev_get(int i);
int adev_count(void);
void aeng_init(const struct aehost *h);  /* h: the host's table (rdcuauet.h), copied */
void aeng_poll(void);           /* service all devices and streams */
void aeng_shutdown(void);
int aeng_open(int dev, u32 dir, u32 ring, u32 rate, u32 bits, u32 ch, u32 flt, u32 *id);
int aeng_ctl(u32 n, u32 op, u32 arg);
int aeng_mix(int dev, u32 ctl, int set, u32 val, u32 *ret);
int aeng_dev_midi(int d, const u8 *p, int len);
void aeng_set(void *p, int c, u32 n);
void aeng_copy(void *p, const void *q, u32 n);
u32 aeng_ms(void);
void aeng_flush_dma(void *p, u32 n);    /* write back CPU caches over a DMA area */

/* internal real-time streams (Sound Blaster emulation) */
int aeng_rt_open(struct winring *r, u32 rate, int volctl);
void aeng_rt_run(int id, int run);
void aeng_rt_rate(int id, u32 rate);
void aeng_rt_vol(int id, u32 vl, u32 vr);
u32 aeng_att_cdb(u32 v);                /* volume 0..65535 (linear amplitude) -> attenuation, 1/100 dB */
void aeng_rt_close(int id);
/* DirectSound buffers */
int aeng_ds_open(int dev, struct winring *r, u8 *data, u32 rate, u32 bits, u32 ch, int secondary);
int aeng_ds_format(int id, u32 rate, u32 bits, u32 ch);
int aeng_ds_free(void);
void aeng_ds_run(int id, int run);      /* primary */
void aeng_ds_play(int id, int loop);    /* secondary */
void aeng_ds_stop(int id);
void aeng_ds_setpos(int id, u32 off);
void aeng_ds_rate(int id, u32 rate);
void aeng_ds_vol(int id, u32 vl, u32 vr);
void aeng_ds_pos(int id, u32 *play, u32 *write);
void aeng_ds_close(int id);
void aeng_midi(const u8 *m, int len);   /* to the synthesizer on the default device */
int aeng_midi_hw(const u8 *m, int len); /* to the MIDI port of a sound card: 1 sent, 0 there is none */
void aeng_lowlat(int on);               /* DOS: serviced at the RTC rate */
void aeng_tick(void);

/* synthesizer (aeng.c calls it while mixing) */
void synth_init(int off);        /* off: no synthesizer */
void synth_render(s32 *acc, int frames, u32 rate, u32 vol);
void synth_midi(const u8 *msg, int len);
void synth_reset(void);
int synth_busy(void);            /* notes sounding or recently played */

void aeng_remove(struct adev *a);   /* stop, shut down and unregister a device */
int aeng_busy(struct adev *a, int dir);    /* a direction is in use (streams, synthesizer, SB emulation) */

#endif
