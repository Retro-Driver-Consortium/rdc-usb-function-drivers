/*
 * rdcucdif.h - the CD and DVD command set's interface (design record 0007,
 * section 3): the drive's state, which the host allocates and the core
 * keeps, the packet function and the clock the host gives it, and the
 * core's entries.
 *
 * Built by scripts/arrival-cdrom/cdrom-ranges.json from
 * src/core/cdrom.c in the WINUSB 1.2 snapshot
 * (RAWSECT, line 8, and struct cdrom, lines 35-52, less the block device
 * and the head's position, which are the DOS body's; the play state came
 * with the audio step, record 0007, section 10), with the declarations
 * written here that WINUSB made in its core.h (205-213). The commands written here are declared in
 * rdcucdmc.h, included at the end.
 *
 * The packet function sends one command block (12 bytes) to the drive:
 * buf, len bytes (len | RDCU_CD_OUT for data to the drive), within ms
 * milliseconds, buf being memory it can reach. A transport may take longer
 * than ms where ending the command at ms would leave the device in the
 * middle of it, as the storage core's Bulk-Only command, data and status
 * stages are each bounded on their own (rdcumsco.c 245-262, 317 and 373);
 * the late result is then returned as the transport answered it, and the
 * host logs and counts such a command. Every stage stays finitely bounded,
 * so the function always returns. The core keeps no time limit of its own
 * around the call (rdc-usb-dos roadmap question 185; record 0007,
 * section 3). It returns 0 when the
 * command completed with GOOD status, 1 on a CHECK CONDITION, 2 on a CHECK
 * CONDITION whose sense data the transport took itself and put in sense
 * (18 bytes, fixed format, as REQUEST SENSE gives them; sense is NULL when
 * the core sends REQUEST SENSE itself), and -1 on any other failure. In
 * done it gives the bytes the command moved, data in or out, which may be
 * fewer than len; the core keeps them in got and parses no byte beyond them.
 *
 * The base types are those of rdc-usb-core's rdcutypes.h (roadmap question
 * 37), included here.
 */

#ifndef RDCUCDIF_H
#define RDCUCDIF_H

#include "rdcutypes.h"

#define RDCU_CD_SECTOR      2048
#define RDCU_CD_RAWSECT     2352
#define RDCU_CD_OUT         0x80000000UL

typedef int (*RDCU_CD_PACKET)(void *priv, const UCHAR *cdb, void *buf, ULONG len, ULONG ms, UCHAR *sense, ULONG *done);
typedef ULONG (*RDCU_CD_CLOCK)(void *priv);
typedef struct RdcuCd RDCU_CD;

struct RdcuCd {
    RDCU_CD_PACKET packet;
    void *priv;
    RDCU_CD_CLOCK clock;       /* the host's milliseconds, given priv */
    ULONG got;                 /* bytes the last command moved, as its packet function gave them */
    UCHAR media;               /* medium present, capacity known */
    UCHAR changed;             /* medium changed since a client last asked */
    UCHAR gen;                 /* counts medium changes (Windows 9x port driver) */
    UCHAR locked;
    UCHAR key, asc, ascq;      /* sense of the last check condition */
    ULONG blocks;
    ULONG checked;            /* the clock at the last TEST UNIT READY */
    UCHAR *small;              /* 256 bytes the host gives, which the packet function can reach */
    UCHAR paused;              /* audio: a play paused by PAUSE/RESUME */
    UCHAR fails;               /* TEST UNIT READY failures in a row without "medium not present" */
    ULONG pstart, pend;       /* audio: the last play the drive accepted (LBA, end exclusive; RDCU_CD_PLAY_CURRENT: unknown) */
};

/* rdcucdco.c */
ULONG RdcuCdBe32(const UCHAR *p);
void  RdcuCdPutBe32(UCHAR *p, ULONG v);
int   RdcuCdCmd(RDCU_CD *cd, const UCHAR *cdb, void *buf, ULONG len, ULONG ms);
int   RdcuCdReadCapacity(RDCU_CD *cd);
int   RdcuCdReady(RDCU_CD *cd, int force);
int   RdcuCdReadSectors(RDCU_CD *cd, ULONG lba, ULONG n, UCHAR *buf, int raw);
int   RdcuCdReadBlocks(RDCU_CD *cd, ULONG lba, ULONG cnt, void *buf);
int   RdcuCdMedia(RDCU_CD *cd);
int   RdcuCdPassThrough(RDCU_CD *cd, const UCHAR *cdb, void *buf, ULONG len, UCHAR *sense);
ULONG RdcuCdMsfToLba(ULONG a);
ULONG RdcuCdLbaToMsf(ULONG l);
int   RdcuCdStartStop(RDCU_CD *cd, UCHAR how);
int   RdcuCdLockDoor(RDCU_CD *cd, int lock);
int   RdcuCdReadTocMsf(RDCU_CD *cd, UCHAR track);
int   RdcuCdSubQ(RDCU_CD *cd, UCHAR format);
int   RdcuCdAudioBusy(RDCU_CD *cd);
int   RdcuCdPlay(RDCU_CD *cd, ULONG start, ULONG n);
int   RdcuCdPauseResume(RDCU_CD *cd, int resume);
ULONG RdcuCdMsf(const UCHAR *p);
int   RdcuCdStopPlay(RDCU_CD *cd);

#include "rdcucdmc.h"

#endif
