/*
 * rdcumsbm.h - BIOS disk identity from size and DOS volume BPBs
 * (design record 0049, questions 1131 and 1142, section 13.3).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUMSBM_H
#define RDCUMSBM_H

#define RDCUMS_BM_DRIVES 8U
#define RDCUMS_BM_UNITS 16U
#define RDCUMS_BM_FIELDS 19U

/* Field numbers are also the logging codes, in BPB order. NONE means no
   BPB difference; SIGNATURE precedes the fields in a comparison. */
enum {
    RDCUMS_BM_NONE, RDCUMS_BM_BYTES, RDCUMS_BM_CLUSTER,
    RDCUMS_BM_RESERVED, RDCUMS_BM_FATS, RDCUMS_BM_ROOT_ENTRIES,
    RDCUMS_BM_TOTAL16, RDCUMS_BM_MEDIA, RDCUMS_BM_FAT16,
    RDCUMS_BM_SPT, RDCUMS_BM_HEADS, RDCUMS_BM_HIDDEN,
    RDCUMS_BM_TOTAL32, RDCUMS_BM_FAT32, RDCUMS_BM_FLAGS,
    RDCUMS_BM_VERSION, RDCUMS_BM_ROOT_CLUSTER, RDCUMS_BM_FSINFO,
    RDCUMS_BM_BACKUP, RDCUMS_BM_SIGNATURE
};
#define RDCUMS_BM_MISMATCH 0U
#define RDCUMS_BM_FIT 1U
#define RDCUMS_BM_UNKNOWN 2U
#define RDCUMS_BM_MATCHED 0U
#define RDCUMS_BM_NO_FIT 1U
#define RDCUMS_BM_AMBIGUOUS 2U
#define RDCUMS_BM_UNRESOLVED 3U
#define RDCUMS_BM_UNKNOWN_EDGE 4U

typedef struct _RDCUMS_BM_BPB {
    /* Index by the field codes above; NONE unused. Values are decoded
       unsigned integers, independent of packing and byte order. */
    unsigned long Field[RDCUMS_BM_FIELDS];
    unsigned int Fat32Present;
} RDCUMS_BM_BPB;

typedef struct _RDCUMS_BM_DRIVE {
    unsigned int Number;
    unsigned int Has08;
    unsigned long Cylinders, Heads, Spt;
    unsigned int HasEdd;
    unsigned long CountLow, CountHigh, BytesPerSector;
    unsigned int Complete, DosCount;
    RDCUMS_BM_BPB Dos[RDCUMS_BM_DRIVES];
} RDCUMS_BM_DRIVE;

typedef struct _RDCUMS_BM_UNIT {
    unsigned long Id;
    unsigned int Eligible;
    unsigned long BlockSize, LastLow, LastHigh;
} RDCUMS_BM_UNIT;

typedef struct _RDCUMS_BM_EDGE {
    unsigned int State, Field;
} RDCUMS_BM_EDGE;

typedef struct _RDCUMS_BM_RESULT {
    unsigned int Reason[RDCUMS_BM_DRIVES];
    /* Id is valid only with MATCHED; zero otherwise. Edges are indexed
       by input position, never by the possibly sparse unit id. */
    unsigned long Id[RDCUMS_BM_DRIVES];
    RDCUMS_BM_EDGE Edge[RDCUMS_BM_DRIVES][RDCUMS_BM_UNITS];
} RDCUMS_BM_RESULT;

typedef int (*RDCUMS_BM_READ)(void *Context, unsigned int Unit,
                            unsigned long Lba, unsigned char *Sector);

typedef struct _RDCUMS_BM_CACHE {
    unsigned long Lba;
    unsigned int Ok, Signature;
    RDCUMS_BM_BPB Bpb;
} RDCUMS_BM_CACHE;

typedef struct _RDCUMS_BM_WORK {
    /* At most eight different hidden-sector addresses per BIOS drive.
       Reused only when moving to the next unit, including failed reads. */
    RDCUMS_BM_CACHE Cache[64];
    unsigned char Sector[512];
} RDCUMS_BM_WORK;

/* Work context, serialized by the caller; no allocation or system calls.
   Read returns nonzero only after filling all 512 bytes synchronously.
   Counts above the bounds, including any DosCount above eight, make all
   represented drives unresolved. Only the first eight result rows exist.
   Complete must be clear after a truncated or cyclic DOS list walk.
   The caller owns Work and keeps it separate from inputs and Result. */
void RdcuMsBmMatch(const RDCUMS_BM_DRIVE *Drives, unsigned int DriveCount,
                   const RDCUMS_BM_UNIT *Units, unsigned int UnitCount,
                   RDCUMS_BM_READ Read, void *Context,
                   RDCUMS_BM_WORK *Work, RDCUMS_BM_RESULT *Result);
#endif
