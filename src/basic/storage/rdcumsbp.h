/*
 * rdcumsbp.h - the pure part of RDCUMSBV.VXD's probe build (design record
 * 0049, section 8, unknowns U2 and U3; section 9, the VxD's name): the
 * lines it writes, the BIOS scan's record of a drive and its line, the
 * INT 13h call's classification, the sampling of the hook's lines, the
 * choice of the calls the blocking test holds, and the watch of VMM's init
 * state. No system header; the VxD (rdcumsbv.c) and the host test
 * (tests/host/rdcumsbt.c) build it alike.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUMSBP_H
#define RDCUMSBP_H

#include "rdcumsbi.h"
#include "rdcumsbm.h"

/* ------------------------------------------------------------------ */
/* A line                                                             */
/* ------------------------------------------------------------------ */

#define RDCUMS_BP_LINE_MAX  240     /* the text of a line, its newline not counted */
#define RDCUMS_BP_PREFIX    "rdcumsbv: "

typedef struct _RDCUMS_BP_LINE {
    char         Text[RDCUMS_BP_LINE_MAX + 1];    /* NUL-terminated */
    unsigned int Len;
} RDCUMS_BP_LINE;

/* A new line: the prefix, then What. */
void RdcuMsBpBegin(RDCUMS_BP_LINE *L, const char *What);
/* Text appended, as far as the line has room. */
void RdcuMsBpStr(RDCUMS_BP_LINE *L, const char *Text);
/* " Key=": the next field's name. */
void RdcuMsBpKey(RDCUMS_BP_LINE *L, const char *Key);
/* V in hexadecimal, Digits digits (1 to 8), lower case. */
void RdcuMsBpHex(RDCUMS_BP_LINE *L, unsigned long V, unsigned int Digits);
/* V in decimal. */
void RdcuMsBpDec(RDCUMS_BP_LINE *L, unsigned long V);

/* CRC-32 (the IEEE 802.3 polynomial, reflected, 0EDB88320h; initial and
   final value FFFFFFFFh) of N bytes. */
unsigned long RdcuMsBpCrc32(const unsigned char *P, unsigned long N);

/* ------------------------------------------------------------------ */
/* The BIOS scan (record 0049, section 3, step 1)                     */
/* ------------------------------------------------------------------ */

#define RDCUMS_BP_DRIVES        8   /* hard disks 80h to 87h at most */
#define RDCUMS_BP_INFO_BYTES    0x42    /* INT 13h 48h's buffer of EDD 3.0 */
#define RDCUMS_BP_LETTERS_NONE  0UL

typedef struct _RDCUMS_BP_DRIVE {
    RDCUMS_BI_ANSWER GeomAnswer, TypeAnswer, ExtAnswer;
    unsigned char Info[RDCUMS_BP_INFO_BYTES];
    unsigned int InfoAh;
    int InfoFailed;
    unsigned int DosComplete, BpbCount;
    RDCUMS_BM_BPB Bpb[RDCUMS_BM_DRIVES];
    unsigned int  Number;           /* 80h and up */
    int           GeomOk;           /* 08h answered */
    unsigned int  Cyls, Heads, Spt;
    int           Ext;              /* 41h answered AA55h */
    unsigned int  ExtVersion;       /* 41h's AH */
    unsigned int  ExtSupport;       /* 41h's CX */
    int           InfoOk;           /* 48h answered */
    unsigned int  InfoSize;         /* the buffer size it wrote back */
    unsigned long SectorsLow, SectorsHigh;
    unsigned int  BytesPerSector;
    int           PathOk;           /* the device path key BEDDh present */
    char          Bus[5];           /* host bus type, NUL-terminated, spaces cut */
    char          Iface[9];         /* interface type, likewise */
    unsigned char IfacePath[8];
    unsigned int  ReadFn;           /* the function sector 0 was read by (02h, 42h), 0 none */
    int           Sector0Skipped;   /* not read: 48h reported a sector size other than 512 */
    int           Sector0Ok;
    unsigned long Crc;              /* RdcuMsBpCrc32 of sector 0 */
    unsigned long Letters;          /* IO.SYS's DOS drives on it, bit 0 A: */
    unsigned int  Dos;              /* their count */
} RDCUMS_BP_DRIVE;

/* A record with nothing read, for drive Number. */
void RdcuMsBpDriveInit(RDCUMS_BP_DRIVE *D, unsigned int Number);
/* 08h's answer: CX and DH (Ralf Brown's INT 13h AH=08h: CH the low eight
   bits of the last cylinder, CL bits 6-7 its high two and bits 0-5 the
   last sector, DH the last head). */
void RdcuMsBpGeom(RDCUMS_BP_DRIVE *D, unsigned int Cx, unsigned int Dh);
/* 48h's buffer (EDD 3.0, T13 D1386: 00h its size, 10h the sectors, 18h
   the bytes per sector, 1Eh the key BEDDh, 24h the host bus, 28h the
   interface type, 30h the interface path), RDCUMS_BP_INFO_BYTES bytes;
   the path taken only when the size word the BIOS wrote back covers it
   and the key is there. */
void RdcuMsBpInfo(RDCUMS_BP_DRIVE *D, const unsigned char *Buf);
/* An entry of IO.SYS's drive data table list (INT 2Fh AX=0803h: 04h the
   BIOS unit, 05h the drive, 0 A:): its letter put on its drive's record. */
void RdcuMsBpDosDrive(RDCUMS_BP_DRIVE *Drives, unsigned int Count, unsigned int Unit, unsigned int Drive);
/* Scan context, serialized at Device_Init; no callbacks into these records.
   Fn is 08h, 15h or 41h; all registers are the raw returned low words. */
void RdcuMsBpAnswer(RDCUMS_BP_DRIVE *D, unsigned int Fn,
                    unsigned int Ax, unsigned int Bx, unsigned int Cx,
                    unsigned int Dx, int Failed);
/* Buf has Bytes accessible bytes, at most 66 retained, even on failure. */
void RdcuMsBpInfoAnswer(RDCUMS_BP_DRIVE *D, unsigned int Ax, int Failed,
                        const unsigned char *Buf, unsigned int Bytes);
/* Read supplies exactly Count bytes or returns zero without access.
   Walk ends at an offset of FFFFh whatever its segment, at most 26 distinct linear
   table addresses; any unreadable or unfinished walk invalidates all lists. */
typedef int (*RDCUMS_BP_DDT_READ)(void *Context, unsigned int Seg,
                                unsigned int Off, unsigned char *Buf,
                                unsigned int Count);
void RdcuMsBpDosWalk(RDCUMS_BP_DRIVE *Drives, unsigned int Count,
                     unsigned int Seg, unsigned int Off,
                     RDCUMS_BP_DDT_READ Read, void *Context);
/* Copies into the serving and matching inputs, with no shared storage. */
void RdcuMsBpCopyBi(const RDCUMS_BP_DRIVE *D, RDCUMS_BI_DRIVE *Out);
void RdcuMsBpCopyBm(const RDCUMS_BP_DRIVE *D, RDCUMS_BM_DRIVE *Out);
/* Resident scan records, published after Device_Init's scan, read only;
   out of range returns zero. Also available to the ownership body. */
unsigned int RdcuMsBvDriveCount(void);
const RDCUMS_BP_DRIVE *RdcuMsBvDrive(unsigned int I);
/* 1 when sector 0 may be read into the scan's 512-byte buffer: 48h
   reported 512 bytes per sector, or reported no size (not answered, or a
   size of 0, taken as the BIOS's 512); 0 for any other size, which would
   overrun the buffer. */
int RdcuMsBpSectorFits(const RDCUMS_BP_DRIVE *D);
/* The drive's line: "rdcumsbv: scan drive=80 geom=... ext=... sectors=...
   bps=... bus=... iface=... ipath=... s0=... crc=... dos=... letters=...". */
void RdcuMsBpScanLine(RDCUMS_BP_LINE *L, const RDCUMS_BP_DRIVE *D);

/* ------------------------------------------------------------------ */
/* The hook's calls                                                   */
/* ------------------------------------------------------------------ */

/* The function's name (Ralf Brown's list, INT 13h), "other" for the rest. */
const char *RdcuMsBpFnName(unsigned int Ah);
/* 1 for a function of the extensions that takes a packet at DS:SI with
   its block count at 02h (42h, 43h, 44h, 47h). */
int RdcuMsBpPacket(unsigned int Ah);
/* The call's sector count: AL for 02h, 03h and 04h, the packet's for one
   of RdcuMsBpPacket, 0 otherwise. */
unsigned long RdcuMsBpCount(unsigned int Ah, unsigned int Al, unsigned long PacketCount);
/* For a read the BIOS's answer is checked on (02h, 42h, a count above
   0): 1 and *SegOff its buffer (segment in the high word): ES:BX for 02h,
   the packet's at 04h for 42h; 0 for any other call, and for a packet
   whose buffer is FFFF:FFFFh (the 64-bit flat address at 10h, not read
   here). Packet the packet's first 8 bytes, read only for 42h. */
int RdcuMsBpReadAddr(unsigned int Ah, unsigned long Count, unsigned int Es, unsigned int Bx,
                     const unsigned char *Packet, unsigned long *SegOff);
/* A free entry of Count (Used[i] 0), marked used: its index, or -1. */
int RdcuMsBpSlotTake(unsigned char *Used, unsigned int Count);

/* The calls whose BIOS answer is awaited: each the number the call was
   logged under, its function and its read buffer (0 for none). */
#define RDCUMS_BP_RET_SLOTS 16U
typedef struct _RDCUMS_BP_RETS {
    unsigned char Used[RDCUMS_BP_RET_SLOTS];
    unsigned long N[RDCUMS_BP_RET_SLOTS], Ah[RDCUMS_BP_RET_SLOTS], Buf[RDCUMS_BP_RET_SLOTS];
    unsigned long Lost;             /* calls that found no free entry */
} RDCUMS_BP_RETS;
/* A call awaited, under the number it was logged with: its entry, or -1
   (counted lost) when none is free. */
int RdcuMsBpRetPut(RDCUMS_BP_RETS *R, unsigned long N, unsigned long Ah, unsigned long Buf);
/* The answer of entry K came: 1 and its record (the entry freed), 0 for an
   entry not in use. */
int RdcuMsBpRetGet(RDCUMS_BP_RETS *R, unsigned long K, unsigned long *N, unsigned long *Ah, unsigned long *Buf);
/* 1 for a hard disk's number (80h and up). */
int RdcuMsBpHardDisk(unsigned int Dl);
/* 1 for a transfer (02h, 03h, 04h, 42h, 43h, 44h). */
int RdcuMsBpTransfer(unsigned int Ah);

/* The sampling of the hook's lines: every one of the first FIRST calls in
   full, then a summary line per EVERY calls, and every call in full for
   WINDOW calls after a marker event. */
#define RDCUMS_BP_FIRST     200UL
#define RDCUMS_BP_EVERY     256UL
#define RDCUMS_BP_WINDOW    50UL

#define RDCUMS_BP_NONE      0U
#define RDCUMS_BP_FULL      1U
#define RDCUMS_BP_SUMMARY   2U

typedef struct _RDCUMS_BP_SAMPLE {
    unsigned long Calls;            /* the hard disk calls seen */
    unsigned long Window;           /* full lines still owed after a marker */
    unsigned long Reads, Writes, Others;
} RDCUMS_BP_SAMPLE;

/* A call counted: the line it gets (RDCUMS_BP_*). */
unsigned int RdcuMsBpSample(RDCUMS_BP_SAMPLE *S, unsigned int Ah);
/* A marker event: the next WINDOW calls in full. */
void RdcuMsBpMark(RDCUMS_BP_SAMPLE *S);

/* ------------------------------------------------------------------ */
/* The blocking test (U3)                                             */
/* ------------------------------------------------------------------ */

/* The slots: once before Init_Complete, the first call after it, the
   first call after it from a thread not the system VM's. */
#define RDCUMS_BP_SLOT_INIT     1U
#define RDCUMS_BP_SLOT_AFTER    2U
#define RDCUMS_BP_SLOT_THREAD   3U

/* What a call gets, in the low byte; its slot in the next. */
#define RDCUMS_BP_ACT_NONE      0U
#define RDCUMS_BP_ACT_BLOCK     1U
#define RDCUMS_BP_ACT_LOG_CRIT  2U  /* before Init_Complete, the critical section held: logged only */
#define RDCUMS_BP_ACT_LOG_IDLE  3U  /* before Init_Complete, no event seen to run yet: logged only */
#define RDCUMS_BP_ACT(x)        ((x) & 0xFFU)
#define RDCUMS_BP_ACT_SLOT(x)   (((x) >> 8) & 0xFFU)

typedef struct _RDCUMS_BP_BLOCKS {
    int InitDone, AfterDone, ThreadDone;
    int Busy;                       /* a call is held now */
} RDCUMS_BP_BLOCKS;

/* The choice for a call to drive Dl: InitComplete once Init_Complete has
   come, CritHeld when the critical section is claimed, OtherThread when
   the current thread is not the system VM's, EventsRun when a global event
   of the VxD's has been seen to run. A call while one is held gets
   nothing. The slot taken is marked done. */
unsigned int RdcuMsBpBlockWhich(RDCUMS_BP_BLOCKS *B, unsigned int Dl, int InitComplete, int CritHeld,
                                int OtherThread, int EventsRun);
/* The slot's name. */
const char *RdcuMsBpSlotName(unsigned int Slot);

/* 1 when the hook may call a synchronous VMM service (the critical
   section's status) and may hold the call: the hook entered once (Depth,
   the hook's own count of its entries in progress, is 1) and VMM not
   reentered (Reenter, Get_VMM_Reenter_Count's answer, is 0: not at
   interrupt time). Checked before either. */
int RdcuMsBpMayCall(unsigned int Depth, unsigned long Reenter);

/* The first stage of a hold: a spin of up to RDCUMS_BP_SPIN_MS, timed by
   the PIT's channel 0 (1193182 Hz; the 8254's counter read after a latch
   command), with no blocking. Counts are fed in as read: a count above the
   last is a reload, the period taken as the largest count seen plus one
   (an estimate that only shortens the time counted, so the spin never ends
   early but may run long; the caller bounds it by its own count too). */
#define RDCUMS_BP_PIT_HZ        1193182UL
#define RDCUMS_BP_SPIN_MS       200UL

typedef struct _RDCUMS_BP_PIT {
    int           Any;
    unsigned int  Last;
    unsigned int  Max;
    unsigned long Ticks;            /* input clocks counted */
} RDCUMS_BP_PIT;

void RdcuMsBpPitInit(RDCUMS_BP_PIT *P);
/* A count read (16 bits): the clocks counted so far. */
unsigned long RdcuMsBpPitAdvance(RDCUMS_BP_PIT *P, unsigned int Count);
/* 1 once the clocks counted make RDCUMS_BP_SPIN_MS. */
int RdcuMsBpSpinDone(const RDCUMS_BP_PIT *P);
/* 1 when the call may be held after the spin: the VxD's global event,
   called from its time-out, ran during it (the context runs events), and
   the time-out was never left unset (RearmFailed 0), so that one is live
   to end the wait. Only then is the call held by Wait_Semaphore, whose
   end needs that event (and the time-out's back-stop) to run. */
int RdcuMsBpSpinSaysRun(unsigned long Timeouts, unsigned long Events, int RearmFailed);

/* The hold's time-out at each tick: SinceDeadlineMs the system time past
   the hold's end (negative before it), Rearmed whether the time-out was set
   again. The hold ends by the back-stop at RDCUMS_BP_BACKSTOP_MS past its
   end, and at once when the time-out could not be set again, since nothing
   else would end it. */
/* The move from the spin to the hold against the time-out's failed
   re-arm, whichever comes first: the VxD makes the move with the
   interrupts masked, so that no time-out runs inside it. */
typedef struct _RDCUMS_BP_TX {
    int Hold;                       /* the hold entered */
    int RearmFailed;                /* the time-out could not be set again */
} RDCUMS_BP_TX;
/* The time-out's re-arm failed: 1 when the time-out must end the hold
   itself (the hold already entered), 0 when the move to it is refused. */
int RdcuMsBpTxFailed(RDCUMS_BP_TX *T);
/* The move to the hold: 1 when the wait may follow (no failure came
   before it; one after it is ended by RdcuMsBpTxFailed's answer). */
int RdcuMsBpTxEnter(RDCUMS_BP_TX *T);

#define RDCUMS_BP_BACKSTOP_MS       1000L
#define RDCUMS_BP_HOLD_GOING        0U
#define RDCUMS_BP_HOLD_END_BACKSTOP 1U
#define RDCUMS_BP_HOLD_END_REARM    2U
unsigned int RdcuMsBpHoldTick(long SinceDeadlineMs, int Rearmed);

/* ------------------------------------------------------------------ */
/* VMM's init state (U2)                                              */
/* ------------------------------------------------------------------ */

#define RDCUMS_BP_SYSSTATE_VXDINITCOMPLETED  0x40000000UL   /* VMM.H, SYSSTATE_VXDINITCOMPLETED */

typedef struct _RDCUMS_BP_STATE {
    int           Any;              /* a state seen */
    unsigned long Last;
    int           Reached;          /* SYSSTATE_VXDINITCOMPLETED or later seen */
} RDCUMS_BP_STATE;

#define RDCUMS_BP_STATE_SAME     0U
#define RDCUMS_BP_STATE_CHANGED  1U  /* bit: a state other than the last */
#define RDCUMS_BP_STATE_REACHED  2U  /* bit: SYSSTATE_VXDINITCOMPLETED reached for the first time */

/* A state read: RDCUMS_BP_STATE_* bits. */
unsigned int RdcuMsBpState(RDCUMS_BP_STATE *S, unsigned long Now);

#endif
