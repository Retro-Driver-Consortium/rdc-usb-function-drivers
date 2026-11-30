/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Copyright (C) 2026 Yeo Kheng Meng
 * The clocks of an audio function (design record 0017, sections 4.2 and 9.1):
 * the walk from a terminal to its clock source, the claims that keep two
 * streams from moving one clock, and the set sequence, as steps over a
 * request hook. The code is usb-wdm-free's uacusb.c, cut out of its kernel
 * file (rdcuauck.c); this header is written here. No system types, no
 * allocation: the caller owns every structure, and calls one at a time for
 * one function (it holds its own lock, and may wait in the hook).
 */
#ifndef RDCUAUCK_H
#define RDCUAUCK_H
#include "rdcuaudd.h"
#ifdef __cplusplus
extern "C" {
#endif

/* The answers beside rdcuaudd.h's. */
#define UAC_CLOCK_BUSY 6        /* another stream holds an entity of the path at another value */
#define UAC_CLOCK_FULL 7        /* no room for another claim */
#define UAC_CLOCK_RATE 8        /* no usable path carries the rate */
#define UAC_CLOCK_IO 9          /* the device refused, or answered what it was not asked */
#define UAC_CLOCK_SILENT 10     /* the hook said the device does not answer: nothing more was sent */

/* One class request to entity `entity` of the AudioControl interface:
 * input 1 a GET, 0 a SET; request the bRequest code; selector the control
 * selector, channel 0. *length: room or bytes, then what moved. 1: done (a
 * GET may be short). 0: refused (a stall or an error). -1: the device does
 * not answer: no further request is made by the call under way.
 */
typedef int (*UAC_CLOCK_REQUEST)(void *context, UAC_BYTE entity, int input, UAC_BYTE request,
                                 UAC_BYTE selector, unsigned char *bytes, unsigned int *length);

#define UAC_CLOCK_CLAIMS 16
#define UAC_CLOCK_RANGES 32     /* subranges of a source used; a device's further ones are not */
#define UAC_CLOCK_VISITS 64     /* entities one walk enters: bounds its requests */

typedef struct UAC_CLOCK_CLAIM { UAC_BYTE Id; unsigned int Value, Users; } UAC_CLOCK_CLAIM;
typedef struct UAC_CLOCK_RANGE3 { unsigned int Min, Max, Res; } UAC_CLOCK_RANGE3;

typedef struct UAC_CLOCKS {
    const UAC_DESC *Desc;
    UAC_CLOCK_REQUEST Request;
    void *Context;
    UAC_CLOCK_CLAIM Claim[UAC_CLOCK_CLAIMS];
} UAC_CLOCKS;

/* A walk's storage, the caller's (the recursive frames hold no arrays: a
 * kernel stack is small). Nothing in it outlives a call. */
typedef struct UAC_CLOCK_WALK {
    unsigned int Rate;
    unsigned int Phase;         /* rate 0: 0 = exact and common rates, 1 = stepped extras */
    unsigned int Stepped;       /* pass 0 met a range of more than one rate */
    unsigned int Silent;        /* the hook answered -1 */
    unsigned int Held;          /* a path that carries the rate is another stream's */
    unsigned int Max, *Rates, *Count;
    UAC_CLOCK_PATH Path;
    unsigned int Visits;        /* total entities entered: bounds the work */
    UAC_BYTE OnPath[256];       /* cycle guard */
    UAC_CLOCK_RANGE3 Scratch[UAC_CLOCK_RANGES]; /* one source's ranges, used at a leaf only */
} UAC_CLOCK_WALK;

void RdcuUacClockInit(UAC_CLOCKS *clocks, const UAC_DESC *desc, UAC_CLOCK_REQUEST request, void *context);

/* The rates a terminal's clocks reach, ascending, at most max, 8 to 384 kHz:
 * exact rates, the common rates in a range, then a range's own steps. A
 * source that refuses a RANGE request is taken at its current frequency
 * alone (roadmap question 385); one whose RANGE answer is not valid is not
 * used. UAC_OK with *count rates, UAC_CLOCK_RATE with none, UAC_CLOCK_INVALID
 * for a terminal with no clock, UAC_CLOCK_SILENT.
 */
int RdcuUacClockRates(UAC_CLOCKS *clocks, UAC_CLOCK_WALK *walk, UAC_BYTE terminal, unsigned int *rates,
                      unsigned int max, unsigned int *count);

/* Finds a path that carries the rate and that no other stream holds at other
 * values, claims it, sets its selectors and its source, and reads them back:
 * a multiplier counts only at 1/1, a source that cannot be set must already
 * run the rate, one that says it is not valid is not used. UAC_OK with *path
 * claimed, to be given to RdcuUacClockRelease at the stream's end; on
 * anything else nothing is held.
 */
int RdcuUacClockSet(UAC_CLOCKS *clocks, UAC_CLOCK_WALK *walk, UAC_BYTE terminal, unsigned int rate,
                    UAC_CLOCK_PATH *path);
void RdcuUacClockRelease(UAC_CLOCKS *clocks, const UAC_CLOCK_PATH *path, unsigned int rate);

/* USB Audio 1.0: the rates the terminal's alternates list, no request. */
int RdcuUacListRates(const UAC_DESC *desc, UAC_BYTE terminal, unsigned int *rates, unsigned int max,
                     unsigned int *count);
/* The endpoint's own rate: the hook's entity is the endpoint's address (a
 * request to the endpoint recipient, selector 1, 3 bytes). *actual: what the
 * device then says, the rate asked where it does not. */
int RdcuUacEndpointRate(UAC_CLOCK_REQUEST request, void *context, const UAC_ALT *alt, unsigned int rate,
                        unsigned int *actual);

#ifdef __cplusplus
}
#endif
#endif
