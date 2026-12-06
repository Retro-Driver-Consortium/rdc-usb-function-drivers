/*
 * rdcumem.h - forward copy and fill for flat x86 and amd64.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUMEM_H
#define RDCUMEM_H

#if defined(_M_AMD64)
typedef unsigned __int64 RDCUMEM_ADDR;
#else
typedef unsigned long RDCUMEM_ADDR;
#endif

#if defined(__WATCOMC__) && defined(__386__)
#ifndef RDCUMEM_NO_COPY
static void RdcuMemWords(void *dst, const void *src, unsigned long words);
#pragma aux RdcuMemWords = "rep movsd" parm [edi] [esi] [ecx] modify exact [edi esi ecx];
#endif
#ifdef RDCUMEM_FILL
static void RdcuMemFillWords(void *dst, unsigned long pattern, unsigned long words);
#pragma aux RdcuMemFillWords = "rep stosd" parm [edi] [eax] [ecx] modify exact [edi ecx];
#endif
#elif defined(_MSC_VER) && defined(_M_AMD64)
#ifndef RDCUMEM_NO_COPY
void __cdecl __movsd(unsigned long *, const unsigned long *, RDCUMEM_ADDR);
#pragma intrinsic(__movsd)
#endif
#ifdef RDCUMEM_FILL
void __cdecl __stosd(unsigned long *, unsigned long, RDCUMEM_ADDR);
#pragma intrinsic(__stosd)
#endif
#endif

#ifndef RDCUMEM_NO_COPY
/* String operations accept unaligned addresses. Copy upward overlap a
   byte at a time so writes to the later source bytes stay observable. */
static __inline void RdcuMemCopy(void *dst, const void *src, unsigned long bytes)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;

#if (defined(_MSC_VER) && (defined(_M_IX86) || defined(_M_AMD64))) || (defined(__WATCOMC__) && defined(__386__))
    if (bytes >= 16 && (RDCUMEM_ADDR)d - (RDCUMEM_ADDR)s >= bytes) {
        unsigned long words = bytes >> 2;

#if defined(_MSC_VER) && defined(_M_IX86)
        __asm {
            mov edi, d
            mov esi, s
            mov ecx, words
            rep movsd
        }
#elif defined(_MSC_VER)
        __movsd((unsigned long *)d, (const unsigned long *)s, words);
#else
        RdcuMemWords(d, s, words);
#endif
        d += bytes & ~3UL;
        s += bytes & ~3UL;
        bytes &= 3UL;
    }
#endif
    while (bytes-- != 0) {
        *d++ = *s++;
    }
}

#endif /* !RDCUMEM_NO_COPY */

#ifdef RDCUMEM_FILL
static __inline void RdcuMemFill(void *dst, unsigned char value, unsigned long bytes)
{
    unsigned char *d = (unsigned char *)dst;

#if (defined(_MSC_VER) && (defined(_M_IX86) || defined(_M_AMD64))) || (defined(__WATCOMC__) && defined(__386__))
    if (bytes >= 16) {
        unsigned long words = bytes >> 2;
        unsigned long pattern = value * 0x01010101UL;

#if defined(_MSC_VER) && defined(_M_IX86)
        __asm {
            mov edi, d
            mov eax, pattern
            mov ecx, words
            rep stosd
        }
#elif defined(_MSC_VER)
        __stosd((unsigned long *)d, pattern, words);
#else
        RdcuMemFillWords(d, pattern, words);
#endif
        d += bytes & ~3UL;
        bytes &= 3UL;
    }
#endif
    while (bytes-- != 0) {
        *d++ = value;
    }
}

#endif /* RDCUMEM_FILL */

#endif /* RDCUMEM_H */
