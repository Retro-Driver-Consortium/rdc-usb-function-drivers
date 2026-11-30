/*
 * rdcuclut.h - small helpers the class cores share: memory, the walk over
 * descriptors, byte order, and a line of the log from a format (design
 * record 0016, section 6, step 2, and section 16; roadmap task 2.2 and
 * question 308). No C library, no operating system; the log goes to
 * RdcuClLogLine (rdcuclsv.h). Any context, lock held or not; nothing here
 * waits.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUCLUT_H
#define RDCUCLUT_H

#include <stdarg.h>
#include "rdcuclsv.h"

/* Memory. The copy is of ranges that do not overlap. */
void RdcuClUtCopy(PVOID to, const void *from, ULONG length);
void RdcuClUtSet(PVOID to, UCHAR value, ULONG length);
/* 0 the same, else the difference of the first bytes that differ, as
   unsigned bytes. */
int RdcuClUtCompare(const void *a, const void *b, ULONG length);

/* Byte order, at any address: little-endian as USB has it (USB 2.0 8.1),
   big-endian as SCSI does. */
USHORT RdcuClUtGet16(const void *p);
ULONG RdcuClUtGet32(const void *p);
USHORT RdcuClUtGetBe16(const void *p);
ULONG RdcuClUtGetBe32(const void *p);
void RdcuClUtPut16(PVOID p, USHORT value);
void RdcuClUtPut32(PVOID p, ULONG value);
void RdcuClUtPutBe16(PVOID p, USHORT value);
void RdcuClUtPutBe32(PVOID p, ULONG value);

/* The descriptor after cur, wholly before end, or NULL: none, or one whose
   length is below 2 or runs past end (USB 2.0 9.5). cur is a descriptor
   before end. */
const UCHAR *RdcuClUtNextDesc(const UCHAR *cur, const UCHAR *end);

/* The first descriptor of type after start and, unless an interface
   descriptor is asked for, before the next interface descriptor; NULL:
   none. */
const UCHAR *RdcuClUtFindDesc(const UCHAR *start, const UCHAR *end, UCHAR type);

/* Formats into buf, at most size bytes with the end: %d %u %x %X of 32
   bits (an l before them read and passed over), %s (NULL "(null)"), %c, %p,
   %%; a 0 flag and a width. Returns the characters written. size 0 writes
   nothing. */
int RdcuClUtFormatV(char *buf, int size, const char *fmt, va_list ap);
int RdcuClUtFormat(char *buf, int size, const char *fmt, ...);

/* A finished line of the log from a format, at most RDCUCL_UT_LINE - 1
   characters, a line end at its end dropped. Nothing above
   RdcuClUtLevel. */
#define RDCUCL_UT_LINE      256
#define RDCUCL_UT_ERR       1UL
#define RDCUCL_UT_INFO      2UL
#define RDCUCL_UT_DBG       3UL
#define RDCUCL_UT_TRACE     4UL
extern ULONG RdcuClUtLevel;         /* RDCUCL_UT_INFO until a host changes it */
void RdcuClUtLog(ULONG level, const char *fmt, ...);

#endif /* RDCUCLUT_H */
