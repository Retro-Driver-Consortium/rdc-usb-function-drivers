/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * USB Audio 3.0 functions and the BADD profiles (design records 0017,
 * sections 4.2 and 9.10, and 0050, section 7; roadmap questions 445 to 447
 * and 1168). Read on QEMU's usb-uacx models (design record 0090).
 * The host opens such a function through this entry by default.
 * RdcUsbAudioUac3 = 0 turns it off. The layouts, codes and figures are read
 * in WINUSB 1.4-pre's src/nt/src/usbaudio.c, src/core/uaudio.c and its test
 * model src/tests/qemu/dev-uacx.c, each named by its SHA-256 in the record,
 * and checked against the USB Audio 3.0 and Basic Audio Functions documents
 * (record 0017, section 9.10, whose corrections are made here); no function
 * body of either is here.
 *
 * A 3.0 function is written out as the 2.0 function it corresponds to, in the
 * caller's storage, and parsed as one, so that every module above reads one
 * set of layouts; UAC_DESC.Version says 3 and its Bytes are that storage. The
 * requests to its clocks, feature units and selectors have 2.0's form. No
 * system types, no allocation. Contexts are in the words of the contract
 * (src/include/rdcuclsv.h); the calls on one UAC3_WORK are made one at a time,
 * the host serialising them.
 */
#ifndef RDCUAUD3_H
#define RDCUAUD3_H
#include "rdcuaudd.h"
#include "rdcuauck.h"
#ifdef __cplusplus
extern "C" {
#endif

#define UAC3_BYTES 8192
#define UAC3_CLUSTERS 32        /* distinct cluster descriptors asked for */
#define UAC3_DOMAINS 8
#define UAC3_SILENT 11          /* the hook said the device does not answer */

/* GET HIGH_CAPABILITY_DESCRIPTOR of cluster `id`: bmRequestType A1h, bRequest
 * 06h, wValue id, wIndex the AudioControl interface, as RdcuUac3ClusterSetup
 * builds it. *length: room, then what came. 1 done, 0 refused, -1 the device
 * does not answer. RdcuUac3ClusterSetup: Context: work, deferred; lock held
 * or not. Never waits. */
typedef int (*UAC3_CLUSTER)(void *context, unsigned int id, unsigned char *bytes, unsigned int *length);
void RdcuUac3ClusterSetup(unsigned int control, unsigned int id, unsigned int length, unsigned char setup[8]);

typedef struct UAC3_WORK {
    unsigned int Used, Full;
    unsigned int Profile;               /* the BADD profile (20h to 26h), 0 a full function */
    unsigned int DomainCount;
    UAC_BYTE Domain[UAC3_DOMAINS];      /* power domains, to be put to D0 */
    unsigned int ClusterCount, Silent;
    UAC_WORD ClusterId[UAC3_CLUSTERS];
    UAC_BYTE ClusterChannels[UAC3_CLUSTERS];    /* 0: refused */
    UAC_BYTE Bytes[UAC3_BYTES];
} UAC3_WORK;

/* The number of interfaces in a 3.0 function anchored at `first`.
 * Context: work; lock held or not. Never waits. */
int RdcuUac3Function(const UAC_BYTE *bytes, unsigned int length, unsigned int first, unsigned int *count);

/* Opens the 3.0 function whose AudioControl interface is `first`. The IAD
 * names a profile when present. A function without an IAD or class-specific
 * AC descriptors uses the generic BADD profile. work and desc are the
 * caller's and stay as long as desc is used. UAC_OK, UAC_NO_AUDIO,
 * UAC_BAD_DESCRIPTOR or UAC3_SILENT; on anything but UAC_OK the output must
 * not be consumed. It asks the cluster descriptors through the host's hook.
 * Context: work; lock not held. May wait, in the host's hook. */
int RdcuUac3Open(const UAC_BYTE *bytes, unsigned int length, unsigned int first,
                 UAC3_CLUSTER cluster, void *context, UAC3_WORK *work, UAC_DESC *desc);

/* Puts every power domain of the function to D0: SET CUR of selector 2, one
 * byte 0, to each. Returns those that took it; stops at a device that does
 * not answer. The host calls it before a stream.
 * Context: work; lock not held. May wait, in the host's hook. */
unsigned int RdcuUac3Power(const UAC3_WORK *work, UAC_CLOCK_REQUEST request, void *context);

#ifdef __cplusplus
}
#endif
#endif
