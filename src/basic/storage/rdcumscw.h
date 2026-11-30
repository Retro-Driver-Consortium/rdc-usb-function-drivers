/*
 * rdcumscw.h - the medium change watch of a storage unit (design record
 * 0022, sections 4, 9 and 13): the rule by which a medium's change reaches the
 * system above before any request reaches the new medium, once.
 *
 * A unit counts its media: its generation moves on every medium put in,
 * taken out or found changed, by a device's unit attention (06h/28h), a
 * poll, a card reader's own detection or a reset that may have hidden one.
 * The watch holds the generation the system above was last told of. Each
 * request is asked of it before it is run:
 *
 *   - a request that is not to take the change (INQUIRY, REQUEST SENSE and
 *     REPORT LUNS, which SPC-4 lets pass a unit attention) goes;
 *   - any other request, while the generation is not the one told, is not
 *     run: it is answered as the system's "medium changed" (UNIT ATTENTION
 *     06h/28h for a SCSI request, IORS_UNCERTAIN_MEDIA for the I/O
 *     Supervisor) and the change is then told;
 *   - a look that tells without taking (the I/O Supervisor's
 *     IOR_MEDIA_CHECK) answers changed and leaves it untold; one that takes
 *     (IOR_MEDIA_CHECK_RESET) answers it and tells it.
 *
 * Each request is stamped when the system makes it with the generation
 * the system then knew (RdcuMsCwStamp), and a request whose stamp is not
 * the unit's generation is refused when it is run, every one queued for
 * the earlier medium and not only the first.
 *
 * What the watch guarantees is that: a request carrying an earlier stamp
 * is refused. The change counts as told when CHANGED is answered, not when
 * the system has taken it in, so a request stamped after that answer
 * runs. Its host must therefore stamp no new request of the unit until the
 * CHANGED it answered has reached the system, and must order the system's
 * verification of the volume before the requests it then makes; only with
 * both is a write from a cache of the earlier medium's volume kept off the
 * new one (design record 0022, sections 4 and 11). Generations are
 * compared for equality only, so a count that wraps is not a fault.
 *
 * No header of any system is included; pure, with no lock of its own. The
 * unit's lock (the unit core's) is held around each call, or the calls of
 * one unit are made from one executor.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUMSCW_H
#define RDCUMSCW_H

#ifdef __cplusplus
extern "C" {
#endif

/* The kinds of request asked. */
#define RDCUMS_CW_PASS      0U  /* INQUIRY, REQUEST SENSE, REPORT LUNS */
#define RDCUMS_CW_REQUEST   1U  /* every other request: takes the change */
#define RDCUMS_CW_PEEK      2U  /* a look that tells without taking */
#define RDCUMS_CW_TAKE      3U  /* a look that takes */

/* The answers. */
#define RDCUMS_CW_GO        0U  /* run it (a look: no change) */
#define RDCUMS_CW_CHANGED   1U  /* not run: answer the medium changed */

typedef struct _RDCUMS_CW {
    unsigned long Told;     /* the generation the system was last told of */
} RDCUMS_CW;

/* The watch of a unit the system above is first shown at generation
 * `generation`: a medium there then is no change to it. */
void RdcuMsCwInit(RDCUMS_CW *w, unsigned long generation);

/* The stamp of a request made now: the generation the system was last
 * told of. Taken when the request is made (queued), not when it is run. */
unsigned long RdcuMsCwStamp(const RDCUMS_CW *w);

/* Ask the watch, when a request of kind `kind` (RDCUMS_CW_*) stamped
 * `stamp` is to be run, with the unit at `generation`. Answers GO when the
 * change, if any, has been told and the request was made after it; else
 * CHANGED. A look is stamped as it is asked. An unknown kind is taken as
 * REQUEST. */
unsigned int RdcuMsCwAsk(RDCUMS_CW *w, unsigned long generation,
                         unsigned long stamp, unsigned int kind);

/* The kind of a SCSI request by its operation code: PASS for INQUIRY
 * (12h), REQUEST SENSE (03h) and REPORT LUNS (A0h), REQUEST otherwise. */
unsigned int RdcuMsCwKindOf(unsigned char opcode);

/* The change to `generation` counted as told by an answer made outside the
 * watch: the device's own UNIT ATTENTION 06h/28h given to the system, or a
 * request its host stamped with `generation`, which the host could take
 * only once the change was delivered to it (design record 0022, section
 * 13). */
void RdcuMsCwTell(RDCUMS_CW *w, unsigned long generation);

/* Whether sense data a unit answered is a sign that its medium may not be
 * the one the system was told of (design record 0022, section 2): 1 for
 * UNIT ATTENTION (06h) with NOT READY TO READY CHANGE, MEDIUM MAY HAVE
 * CHANGED (28h), and, on a unit whose medium is removable (`removable` not
 * 0), with POWER ON, RESET, OR BUS DEVICE RESET OCCURRED (29h), a card that
 * may have been exchanged while the reader reset; 0 otherwise. */
unsigned int RdcuMsCwSign(unsigned char key, unsigned char asc, unsigned int removable);

#ifdef __cplusplus
}
#endif

#endif
