/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcuprco.h - the printer core's pure part (design record 0040, section 2):
 * the printer interface and alternate choice, IEEE 1284 device id parsing,
 * port names, write chunking and the status-to-error mapping. No operating
 * system's header and no C runtime: for every host of the printer core and
 * the host tests alike. From usb-wdm-free's src/print/usbprn/prncore.h
 * (commit 8f8ad83) by the range map scripts/arrival-prn/prn-ranges.json;
 * section numbers of "design" are those of usb-wdm-free's
 * docs/design/printing.md.
 *
 * The alternate-setting order, the bidirectional quirk rows and the device
 * id length clamp follow Linux drivers/usb/class/usblp.c, v6.12
 * (usblp_select_alts(), quirk_printers[], usblp_cache_device_id_string()),
 * GPL-2.0+, as usb-wdm-free's NOTICE.md and docs/legal-provenance.md record.
 *
 * Copyright (C) 2026 Yeo Kheng Meng
 * Copyright (c) 1999 Michael Gee <michael@linuxspecific.com>
 * Copyright (c) 1999 Pavel Machek <pavel@ucw.cz>
 * Copyright (c) 2000 Randy Dunlap <rdunlap@xenotime.net>
 * Copyright (c) 2000 Vojtech Pavlik <vojtech@suse.cz>
 * Copyright (c) 2001 Pete Zaitcev <zaitcev@redhat.com>
 * Copyright (c) 2001 David Paschal <paschal@rcsis.com>
 * Copyright (c) 2006 Oliver Neukum <oliver@neukum.name>
 */
#ifndef RDCUPRCO_H
#define RDCUPRCO_H

/*
 * Context (the class-driver contract's words, record 0002, section 4):
 * every function declared here may be called in any context and never
 * waits; none keeps state between calls or takes a lock.
 */

typedef unsigned char  RDCUPR_U8;
typedef unsigned short RDCUPR_U16;
typedef unsigned long  RDCUPR_U32;

/* ---- interface and alternate choice (design 5.1) ---------------------- */

#define RDCUPR_PROTO_UNI    1   /* 07/01/01: bulk OUT */
#define RDCUPR_PROTO_BIDI   2   /* 07/01/02: bulk OUT and bulk IN */
#define RDCUPR_PROTO_1284_4 3   /* 07/01/03: IEEE 1284.4; started, data refused */

typedef struct RDCUPR_ALT {
    int     Found;          /* 1 when a usable alternate was chosen */
    RDCUPR_U8   Interface;      /* bInterfaceNumber */
    RDCUPR_U8   Alternate;      /* bAlternateSetting */
    RDCUPR_U8   Protocol;       /* RDCUPR_PROTO_* */
    RDCUPR_U8   OutEp, InEp;    /* endpoint addresses; InEp 0 when none */
    RDCUPR_U16  OutMax, InMax;  /* wMaxPacketSize */
    RDCUPR_U32  IfOffset;       /* offset of the chosen interface descriptor */
    RDCUPR_U8   NumEps;         /* its bNumEndpoints (checked against its endpoint descriptors) */
} RDCUPR_ALT;

/*
 * Walks a configuration descriptor (cfg, len bytes as read) and picks the
 * printer interface and alternate: the first interface that has a 07/01
 * alternate; among its alternates protocol 02 (with bulk OUT and bulk IN)
 * first, then 01 (bulk OUT), then 03. The bidirectional quirk (flags
 * RDCUPR_Q_NO_BIDI) treats 02 as 01 by dropping the IN endpoint. Returns 1 when
 * an alternate was chosen, 0 when the descriptor holds no usable printer
 * interface, -1 when the descriptor is malformed (including a printer
 * alternate whose endpoint descriptors differ from its bNumEndpoints).
 */
#define RDCUPR_Q_NO_BIDI    0x01

/* Quirk flags for a device (Linux usblp.c quirk_printers[], the
   USBLP_QUIRK_BIDIR rows): RDCUPR_Q_NO_BIDI or 0. */
RDCUPR_U32 RdcuPrQuirks(RDCUPR_U16 vid, RDCUPR_U16 pid);
int RdcuPrSelectAlt(const RDCUPR_U8 *cfg, RDCUPR_U32 len, RDCUPR_U32 flags, RDCUPR_ALT *out);

/* ---- IEEE 1284 device id (design 5.1, 6) ------------------------------ */

#define RDCUPR_ID_MAX       1023    /* id bytes kept, after the 2-byte length */

/*
 * The id length from a GET_DEVICE_ID answer of got bytes: the big-endian
 * length field counts itself; it is clamped to 2..1023+2 and to got. Returns
 * the number of id bytes (after the length field), 0 when none.
 */
RDCUPR_U32 RdcuPrIdLength(const RDCUPR_U8 *buf, RDCUPR_U32 got);

/*
 * Finds a key's value in an id string ("KEY:value;KEY:value;"). Keys are
 * matched case-insensitively against the long and short names (MFG and
 * MANUFACTURER, MDL and MODEL, CMD and COMMAND SET, CLS and CLASS, DES and
 * DESCRIPTION). Copies at most cap-1 bytes of the value into out, ends it
 * with a NUL, strips surrounding blanks, and returns its length; 0 and an
 * empty string when the key is absent.
 */
#define RDCUPR_KEY_MFG  0
#define RDCUPR_KEY_MDL  1
#define RDCUPR_KEY_CMD  2
#define RDCUPR_KEY_CLS  3
#define RDCUPR_KEY_DES  4
#define RDCUPR_KEY_CID  5
RDCUPR_U32 RdcuPrIdValue(const char *id, RDCUPR_U32 len, int key, char *out, RDCUPR_U32 cap);

/*
 * A one-line description for the user from an id: DES when present, else
 * "MFG MDL", else "USB printer". Returns its length (cap-1 at most).
 */
RDCUPR_U32 RdcuPrIdDescribe(const char *id, RDCUPR_U32 len, char *out, RDCUPR_U32 cap);

/* ---- port names (design 4.2) ------------------------------------------ */

#define RDCUPR_PORT_MAX     64      /* USB001 .. USB064 */

/* "USB001" for n = 1; out holds at least 8 bytes. Returns 0 for a bad n. */
int RdcuPrPortName(RDCUPR_U32 n, char *out);

/* n from "USBnnn" (exactly three digits, 1..RDCUPR_PORT_MAX; a trailing ':' is
   accepted), 0 when the name is not one of ours. */
RDCUPR_U32 RdcuPrParsePortName(const char *s, RDCUPR_U32 len);

/* "\\.\USBPRNn" for CreateFile; out holds at least 16 bytes. */
int RdcuPrDevicePath(RDCUPR_U32 n, char *out);

/* The lowest number in 1..RDCUPR_PORT_MAX whose bit is clear in used (bit n of
   used[n >> 3]), 0 when all are taken. */
RDCUPR_U32 RdcuPrLowestFree(const RDCUPR_U8 *used /* RDCUPR_PORT_MAX / 8 + 1 bytes */);

/* ---- writes (design 5.1) ---------------------------------------------- */

/* Bytes of the next bulk OUT transfer: min(left, max), max 0 treated as
   4096. */
RDCUPR_U32 RdcuPrChunk(RDCUPR_U32 left, RDCUPR_U32 max);

/* ---- status (design 7.1) ---------------------------------------------- */

#define RDCUPR_ST_PAPER_EMPTY   0x20
#define RDCUPR_ST_SELECT        0x10
#define RDCUPR_ST_NOT_ERROR     0x08

/* What a stalled write reports, from the latest status byte. */
#define RDCUPR_ERR_NONE         0   /* no stall */
#define RDCUPR_ERR_PAPER        1   /* ERROR_OUT_OF_PAPER */
#define RDCUPR_ERR_OFFLINE      2   /* ERROR_NOT_READY */
#define RDCUPR_ERR_FAULT        3   /* ERROR_GEN_FAILURE */
#define RDCUPR_ERR_TIMEOUT      4   /* ERROR_TIMEOUT: status benign or unknown */
#define RDCUPR_ERR_GONE         5   /* ERROR_DEVICE_NOT_CONNECTED */

/* valid: whether status was read at all. Order: paper, then error, then
   offline (a printer out of paper is usually also not selected). */
int RdcuPrStatusError(int valid, RDCUPR_U8 status);

#endif
