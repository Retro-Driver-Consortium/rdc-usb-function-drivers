/*
 * rdcumsbp.c - the pure part of RDCUMSBV.VXD's probe build (design record
 * 0049, section 8, U2 and U3): rdcumsbp.h says what each function does.
 * No system header, no C library: the VxD links nothing else.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcumsbp.h"

/* ------------------------------------------------------------------ */
/* A line                                                             */
/* ------------------------------------------------------------------ */

static void BpChar(RDCUMS_BP_LINE *L, char C)
{
    if (L->Len < RDCUMS_BP_LINE_MAX) {
        L->Text[L->Len] = C;
        L->Len++;
    }
    L->Text[L->Len] = 0;
}

void RdcuMsBpStr(RDCUMS_BP_LINE *L, const char *Text)
{
    for (; *Text != 0; Text++) {
        BpChar(L, *Text);
    }
}

void RdcuMsBpBegin(RDCUMS_BP_LINE *L, const char *What)
{
    L->Len = 0;
    L->Text[0] = 0;
    RdcuMsBpStr(L, RDCUMS_BP_PREFIX);
    RdcuMsBpStr(L, What);
}

void RdcuMsBpKey(RDCUMS_BP_LINE *L, const char *Key)
{
    BpChar(L, ' ');
    RdcuMsBpStr(L, Key);
    BpChar(L, '=');
}

void RdcuMsBpHex(RDCUMS_BP_LINE *L, unsigned long V, unsigned int Digits)
{
    static const char hex[] = "0123456789abcdef";
    int i;

    if (Digits == 0 || Digits > 8) {
        Digits = 8;
    }
    for (i = (int)Digits - 1; i >= 0; i--) {
        BpChar(L, hex[(V >> (i * 4)) & 15UL]);
    }
}

void RdcuMsBpDec(RDCUMS_BP_LINE *L, unsigned long V)
{
    char d[10];
    int n = 0;

    do {
        d[n] = (char)('0' + (V % 10UL));
        n++;
        V /= 10UL;
    } while (V != 0 && n < 10);
    while (n > 0) {
        n--;
        BpChar(L, d[n]);
    }
}

unsigned long RdcuMsBpCrc32(const unsigned char *P, unsigned long N)
{
    unsigned long c = 0xFFFFFFFFUL;
    unsigned long i;
    int k;

    for (i = 0; i < N; i++) {
        c ^= P[i];
        for (k = 0; k < 8; k++) {
            c = (c & 1UL) ? ((c >> 1) ^ 0xEDB88320UL) : (c >> 1);
        }
    }
    return (c ^ 0xFFFFFFFFUL) & 0xFFFFFFFFUL;
}

/* ------------------------------------------------------------------ */
/* The BIOS scan                                                      */
/* ------------------------------------------------------------------ */

void RdcuMsBpDriveInit(RDCUMS_BP_DRIVE *D, unsigned int Number)
{
    unsigned int i;

    unsigned char *p = (unsigned char *)D;

    for (i = 0; i < sizeof(*D); i++) {
        p[i] = 0;
    }
    D->GeomAnswer.Failed = 1;
    D->TypeAnswer.Failed = 1;
    D->ExtAnswer.Failed = 1;
    D->InfoFailed = 1;
    D->Number = Number;
    D->GeomOk = 0;
    D->Cyls = 0;
    D->Heads = 0;
    D->Spt = 0;
    D->Ext = 0;
    D->ExtVersion = 0;
    D->ExtSupport = 0;
    D->InfoOk = 0;
    D->InfoSize = 0;
    D->SectorsLow = 0;
    D->SectorsHigh = 0;
    D->BytesPerSector = 0;
    D->PathOk = 0;
    for (i = 0; i < sizeof(D->Bus); i++) {
        D->Bus[i] = 0;
    }
    for (i = 0; i < sizeof(D->Iface); i++) {
        D->Iface[i] = 0;
    }
    for (i = 0; i < sizeof(D->IfacePath); i++) {
        D->IfacePath[i] = 0;
    }
    D->ReadFn = 0;
    D->Sector0Skipped = 0;
    D->Sector0Ok = 0;
    D->Crc = 0;
    D->Letters = RDCUMS_BP_LETTERS_NONE;
    D->Dos = 0;
}

void RdcuMsBpGeom(RDCUMS_BP_DRIVE *D, unsigned int Cx, unsigned int Dh)
{
    D->GeomOk = 1;
    D->Heads = (Dh & 0xFFU) + 1U;
    D->Spt = Cx & 0x3FU;
    D->Cyls = (((Cx >> 8) & 0xFFU) | ((Cx & 0xC0U) << 2)) + 1U;
}

static unsigned long BpLong(const unsigned char *P)
{
    return (unsigned long)P[0] | ((unsigned long)P[1] << 8) | ((unsigned long)P[2] << 16) |
           ((unsigned long)P[3] << 24);
}

/* N bytes of ASCII text into Out (N + 1 bytes), a byte outside 20h-7Eh as
   '?', trailing spaces and NULs cut. */
static void BpText(char *Out, const unsigned char *In, unsigned int N)
{
    unsigned int i, end = 0;

    for (i = 0; i < N; i++) {
        unsigned char c = In[i];

        Out[i] = (char)((c >= 0x20 && c <= 0x7E) ? c : (c == 0 ? ' ' : '?'));
        if (Out[i] != ' ') {
            end = i + 1U;
        }
    }
    Out[end] = 0;
}

void RdcuMsBpInfo(RDCUMS_BP_DRIVE *D, const unsigned char *Buf)
{
    unsigned int i;

    D->InfoOk = 1;
    D->InfoSize = (unsigned int)Buf[0] | ((unsigned int)Buf[1] << 8);
    if (D->InfoSize >= 0x1AU) {
        D->SectorsLow = BpLong(Buf + 0x10);
        D->SectorsHigh = BpLong(Buf + 0x14);
        D->BytesPerSector = (unsigned int)Buf[0x18] | ((unsigned int)Buf[0x19] << 8);
    }
    /* the device path of EDD 3.0 is there only with its key */
    if (D->InfoSize >= RDCUMS_BP_INFO_BYTES && Buf[0x1E] == 0xDD && Buf[0x1F] == 0xBE) {
        D->PathOk = 1;
        BpText(D->Bus, Buf + 0x24, 4);
        BpText(D->Iface, Buf + 0x28, 8);
        for (i = 0; i < 8; i++) {
            D->IfacePath[i] = Buf[0x30 + i];
        }
    }
}

static unsigned int BpWord(const unsigned char *P)
{
    return (unsigned int)P[0] | ((unsigned int)P[1] << 8);
}

void RdcuMsBpAnswer(RDCUMS_BP_DRIVE *D, unsigned int Fn,
                    unsigned int Ax, unsigned int Bx, unsigned int Cx,
                    unsigned int Dx, int Failed)
{
    RDCUMS_BI_ANSWER *a;

    if (Fn == 0x08U) {
        a = &D->GeomAnswer;
        D->GeomOk = 0;
        D->Cyls = D->Heads = D->Spt = 0;
        if (!Failed && ((Ax >> 8) & 0xFFU) == 0) {
            RdcuMsBpGeom(D, Cx, Dx >> 8);
        }
    } else if (Fn == 0x15U) {
        a = &D->TypeAnswer;
    } else if (Fn == 0x41U) {
        a = &D->ExtAnswer;
        D->Ext = !Failed && (Bx & 0xFFFFU) == 0xAA55U;
        D->ExtVersion = (Ax >> 8) & 0xFFU;
        D->ExtSupport = Cx & 0xFFFFU;
    } else {
        return;
    }
    a->Ah = (Ax >> 8) & 0xFFU;
    a->Bx = Bx & 0xFFFFU;
    a->Cx = Cx & 0xFFFFU;
    a->Dx = Dx & 0xFFFFU;
    a->Failed = Failed != 0;
}

void RdcuMsBpInfoAnswer(RDCUMS_BP_DRIVE *D, unsigned int Ax, int Failed,
                        const unsigned char *Buf, unsigned int Bytes)
{
    unsigned int i;

    if (Bytes > RDCUMS_BP_INFO_BYTES) {
        Bytes = RDCUMS_BP_INFO_BYTES;
    }
    for (i = 0; i < RDCUMS_BP_INFO_BYTES; i++) {
        D->Info[i] = (unsigned char)(i < Bytes ? Buf[i] : 0);
    }
    D->InfoAh = (Ax >> 8) & 0xFFU;
    D->InfoFailed = Failed != 0 || Bytes < 2U;
    D->InfoOk = 0;
    D->InfoSize = BpWord(D->Info);
    D->SectorsLow = D->SectorsHigh = 0;
    D->BytesPerSector = 0;
    D->PathOk = 0;
    if (!D->InfoFailed && D->InfoSize <= Bytes) {
        RdcuMsBpInfo(D, D->Info);
    }
}

static void BpDosBpb(RDCUMS_BM_BPB *B, const unsigned char *P)
{
    unsigned int i;

    for (i = 0; i < RDCUMS_BM_FIELDS; i++) {
        B->Field[i] = 0;
    }
    B->Field[RDCUMS_BM_BYTES] = BpWord(P + 0);
    B->Field[RDCUMS_BM_CLUSTER] = P[2];
    B->Field[RDCUMS_BM_RESERVED] = BpWord(P + 3);
    B->Field[RDCUMS_BM_FATS] = P[5];
    B->Field[RDCUMS_BM_ROOT_ENTRIES] = BpWord(P + 6);
    B->Field[RDCUMS_BM_TOTAL16] = BpWord(P + 8);
    B->Field[RDCUMS_BM_MEDIA] = P[10];
    B->Field[RDCUMS_BM_FAT16] = BpWord(P + 11);
    B->Field[RDCUMS_BM_SPT] = BpWord(P + 13);
    B->Field[RDCUMS_BM_HEADS] = BpWord(P + 15);
    B->Field[RDCUMS_BM_HIDDEN] = BpLong(P + 17);
    B->Field[RDCUMS_BM_TOTAL32] = BpLong(P + 21);
    /* The DOS 7.1 DDT extended BPB layout is not confirmed by the local
       source or documents. Keep FAT32 absent, even when FAT16 is zero;
       the match treats that volume as unknown. Do not read beyond the
       standard BPB or infer a DDT layout from an on-disk boot sector. */
    B->Fat32Present = 0;
}

void RdcuMsBpDosWalk(RDCUMS_BP_DRIVE *Drives, unsigned int Count,
                     unsigned int Seg, unsigned int Off,
                     RDCUMS_BP_DDT_READ Read, void *Context)
{
    unsigned long seen[26], addr;
    unsigned char t[31];
    unsigned int n = 0, i, k;

    for (i = 0; i < Count; i++) {
        Drives[i].DosComplete = 1;
        Drives[i].BpbCount = 0;
        Drives[i].Dos = 0;
        Drives[i].Letters = 0;
    }
    for (;;) {
        /* the last table's next pointer has the offset FFFFh (Ralf Brown's
           INT 2Fh AX=0803h; Windows 95 OSR2's IO.SYS leaves a segment
           there, read in an emulator) */
        if (Off == 0xFFFFU) {
            return;
        }
        addr = ((unsigned long)Seg << 4) + Off;
        if (n >= 26U || addr == 0 || Seg > 0xFFFFU || Off > 0xFFFFU ||
            addr > 0x10FFF0UL - sizeof(t)) {
            break;
        }
        for (i = 0; i < n; i++) {
            if (seen[i] == addr) {
                break;
            }
        }
        if (i != n || Read == 0 || !Read(Context, Seg, Off, t, sizeof(t))) {
            break;
        }
        seen[n++] = addr;
        if (t[5] >= 26U) {
            break;
        }
        RdcuMsBpDosDrive(Drives, Count, t[4], t[5]);
        for (k = 0; k < Count; k++) {
            if (Drives[k].Number == t[4]) {
                if (Drives[k].BpbCount < RDCUMS_BM_DRIVES) {
                    BpDosBpb(&Drives[k].Bpb[Drives[k].BpbCount++], t + 6);
                } else {
                    Drives[k].DosComplete = 0;
                }
            }
        }
        Off = BpWord(t);
        Seg = BpWord(t + 2);
    }
    for (i = 0; i < Count; i++) {
        Drives[i].DosComplete = 0;
    }
}

void RdcuMsBpCopyBi(const RDCUMS_BP_DRIVE *D, RDCUMS_BI_DRIVE *Out)
{
    unsigned int i;

    Out->Cyls = D->Cyls;
    Out->Heads = D->Heads;
    Out->Spt = D->Spt;
    Out->SectorsLow = D->SectorsLow;
    Out->SectorsHigh = D->SectorsHigh;
    Out->Geom = D->GeomAnswer;
    Out->Type = D->TypeAnswer;
    Out->Ext = D->ExtAnswer;
    for (i = 0; i < RDCUMS_BP_INFO_BYTES; i++) {
        Out->Info[i] = D->Info[i];
    }
    Out->InfoAh = D->InfoAh;
    Out->InfoFailed = D->InfoFailed;
}

void RdcuMsBpCopyBm(const RDCUMS_BP_DRIVE *D, RDCUMS_BM_DRIVE *Out)
{
    unsigned int i;

    Out->Number = D->Number;
    Out->Has08 = D->GeomOk;
    Out->Cylinders = D->Cyls;
    Out->Heads = D->Heads;
    Out->Spt = D->Spt;
    Out->HasEdd = D->InfoOk && D->InfoSize >= 0x1AU;
    Out->CountLow = D->SectorsLow;
    Out->CountHigh = D->SectorsHigh;
    Out->BytesPerSector = D->BytesPerSector;
    Out->Complete = D->DosComplete;
    Out->DosCount = D->BpbCount;
    for (i = 0; i < RDCUMS_BM_DRIVES; i++) {
        Out->Dos[i] = D->Bpb[i];
    }
}

int RdcuMsBpSectorFits(const RDCUMS_BP_DRIVE *D)
{
    return !D->InfoOk || D->BytesPerSector == 0 || D->BytesPerSector == 512U;
}

void RdcuMsBpDosDrive(RDCUMS_BP_DRIVE *Drives, unsigned int Count, unsigned int Unit, unsigned int Drive)
{
    unsigned int i;

    if (Drive >= 26U) {
        return;
    }
    for (i = 0; i < Count; i++) {
        if (Drives[i].Number == Unit) {
            Drives[i].Letters |= 1UL << Drive;
            Drives[i].Dos++;
            return;
        }
    }
}

void RdcuMsBpScanLine(RDCUMS_BP_LINE *L, const RDCUMS_BP_DRIVE *D)
{
    unsigned int i;

    RdcuMsBpBegin(L, "scan");
    RdcuMsBpKey(L, "drive");
    RdcuMsBpHex(L, D->Number, 2);
    RdcuMsBpKey(L, "geom");
    if (D->GeomOk) {
        RdcuMsBpDec(L, D->Cyls);
        RdcuMsBpStr(L, "/");
        RdcuMsBpDec(L, D->Heads);
        RdcuMsBpStr(L, "/");
        RdcuMsBpDec(L, D->Spt);
    } else {
        RdcuMsBpStr(L, "none");
    }
    RdcuMsBpKey(L, "ext");
    if (D->Ext) {
        RdcuMsBpHex(L, D->ExtVersion, 2);
        RdcuMsBpStr(L, "/");
        RdcuMsBpHex(L, D->ExtSupport, 4);
    } else {
        RdcuMsBpStr(L, "none");
    }
    RdcuMsBpKey(L, "info");
    if (D->InfoOk) {
        RdcuMsBpHex(L, D->InfoSize, 2);
        RdcuMsBpKey(L, "sectors");
        RdcuMsBpHex(L, D->SectorsHigh, 8);
        RdcuMsBpHex(L, D->SectorsLow, 8);
        RdcuMsBpKey(L, "bps");
        RdcuMsBpDec(L, D->BytesPerSector);
    } else {
        RdcuMsBpStr(L, "none");
    }
    RdcuMsBpKey(L, "path");
    if (D->PathOk) {
        RdcuMsBpStr(L, D->Bus[0] != 0 ? D->Bus : "-");
        RdcuMsBpStr(L, "/");
        RdcuMsBpStr(L, D->Iface[0] != 0 ? D->Iface : "-");
        RdcuMsBpStr(L, "/");
        for (i = 0; i < 8; i++) {
            RdcuMsBpHex(L, D->IfacePath[i], 2);
        }
    } else {
        RdcuMsBpStr(L, "none");
    }
    RdcuMsBpKey(L, "s0");
    if (D->Sector0Ok) {
        RdcuMsBpHex(L, D->ReadFn, 2);
        RdcuMsBpKey(L, "crc");
        RdcuMsBpHex(L, D->Crc, 8);
    } else if (D->Sector0Skipped) {
        RdcuMsBpStr(L, "skip-bps");
    } else {
        RdcuMsBpStr(L, "none");
    }
    RdcuMsBpKey(L, "dos");
    RdcuMsBpDec(L, D->Dos);
    RdcuMsBpKey(L, "letters");
    if (D->Letters == RDCUMS_BP_LETTERS_NONE) {
        RdcuMsBpStr(L, "-");
    }
    for (i = 0; i < 26U; i++) {
        if ((D->Letters >> i) & 1UL) {
            char s[2];

            s[0] = (char)('A' + i);
            s[1] = 0;
            RdcuMsBpStr(L, s);
        }
    }
}

/* ------------------------------------------------------------------ */
/* The hook's calls                                                   */
/* ------------------------------------------------------------------ */

const char *RdcuMsBpFnName(unsigned int Ah)
{
    switch (Ah & 0xFFU) {
    case 0x00U: return "reset";
    case 0x01U: return "status";
    case 0x02U: return "read";
    case 0x03U: return "write";
    case 0x04U: return "verify";
    case 0x05U: return "format";
    case 0x08U: return "params";
    case 0x0CU: return "seek";
    case 0x0DU: return "altreset";
    case 0x10U: return "ready";
    case 0x11U: return "recal";
    case 0x15U: return "type";
    case 0x16U: return "changed";
    case 0x41U: return "ext-check";
    case 0x42U: return "ext-read";
    case 0x43U: return "ext-write";
    case 0x44U: return "ext-verify";
    case 0x45U: return "ext-lock";
    case 0x46U: return "ext-eject";
    case 0x47U: return "ext-seek";
    case 0x48U: return "ext-params";
    case 0x49U: return "ext-changed";
    case 0x4EU: return "ext-hwconfig";
    default: return "other";
    }
}

int RdcuMsBpPacket(unsigned int Ah)
{
    Ah &= 0xFFU;
    return Ah == 0x42U || Ah == 0x43U || Ah == 0x44U || Ah == 0x47U;
}

int RdcuMsBpTransfer(unsigned int Ah)
{
    Ah &= 0xFFU;
    return Ah == 0x02U || Ah == 0x03U || Ah == 0x04U || Ah == 0x42U || Ah == 0x43U || Ah == 0x44U;
}

unsigned long RdcuMsBpCount(unsigned int Ah, unsigned int Al, unsigned long PacketCount)
{
    Ah &= 0xFFU;
    if (Ah == 0x02U || Ah == 0x03U || Ah == 0x04U) {
        return Al & 0xFFU;
    }
    if (RdcuMsBpPacket(Ah)) {
        return PacketCount;
    }
    return 0;
}

int RdcuMsBpReadAddr(unsigned int Ah, unsigned long Count, unsigned int Es, unsigned int Bx,
                     const unsigned char *Packet, unsigned long *SegOff)
{
    unsigned long p;

    Ah &= 0xFFU;
    if (Count == 0) {
        return 0;
    }
    if (Ah == 0x02U) {
        *SegOff = ((unsigned long)(Es & 0xFFFFU) << 16) | (Bx & 0xFFFFU);
        return 1;
    }
    if (Ah != 0x42U || Packet == 0) {
        return 0;
    }
    p = (unsigned long)Packet[4] | ((unsigned long)Packet[5] << 8) | ((unsigned long)Packet[6] << 16) |
        ((unsigned long)Packet[7] << 24);
    if (p == 0xFFFFFFFFUL) {
        return 0;
    }
    *SegOff = p;
    return 1;
}

int RdcuMsBpSlotTake(unsigned char *Used, unsigned int Count)
{
    unsigned int i;

    for (i = 0; i < Count; i++) {
        if (Used[i] == 0) {
            Used[i] = 1;
            return (int)i;
        }
    }
    return -1;
}

int RdcuMsBpRetPut(RDCUMS_BP_RETS *R, unsigned long N, unsigned long Ah, unsigned long Buf)
{
    int k = RdcuMsBpSlotTake(R->Used, RDCUMS_BP_RET_SLOTS);

    if (k < 0) {
        R->Lost++;
        return -1;
    }
    R->N[k] = N;
    R->Ah[k] = Ah;
    R->Buf[k] = Buf;
    return k;
}

int RdcuMsBpRetGet(RDCUMS_BP_RETS *R, unsigned long K, unsigned long *N, unsigned long *Ah, unsigned long *Buf)
{
    if (K >= RDCUMS_BP_RET_SLOTS || !R->Used[K]) {
        return 0;
    }
    *N = R->N[K];
    *Ah = R->Ah[K];
    *Buf = R->Buf[K];
    R->Used[K] = 0;
    return 1;
}

int RdcuMsBpHardDisk(unsigned int Dl)
{
    return (Dl & 0xFFU) >= 0x80U;
}

unsigned int RdcuMsBpSample(RDCUMS_BP_SAMPLE *S, unsigned int Ah)
{
    Ah &= 0xFFU;
    S->Calls++;
    if (Ah == 0x02U || Ah == 0x42U) {
        S->Reads++;
    } else if (Ah == 0x03U || Ah == 0x43U) {
        S->Writes++;
    } else {
        S->Others++;
    }
    if (S->Calls <= RDCUMS_BP_FIRST) {
        return RDCUMS_BP_FULL;
    }
    if (S->Window != 0) {
        S->Window--;
        return RDCUMS_BP_FULL;
    }
    if ((S->Calls - RDCUMS_BP_FIRST) % RDCUMS_BP_EVERY == 0) {
        return RDCUMS_BP_SUMMARY;
    }
    return RDCUMS_BP_NONE;
}

void RdcuMsBpMark(RDCUMS_BP_SAMPLE *S)
{
    S->Window = RDCUMS_BP_WINDOW;
}

/* ------------------------------------------------------------------ */
/* The blocking test                                                  */
/* ------------------------------------------------------------------ */

static unsigned int BpAct(unsigned int Act, unsigned int Slot)
{
    return Act | (Slot << 8);
}

unsigned int RdcuMsBpBlockWhich(RDCUMS_BP_BLOCKS *B, unsigned int Dl, int InitComplete, int CritHeld,
                                int OtherThread, int EventsRun)
{
    if (B->Busy || (Dl & 0xFFU) != 0x80U) {
        return BpAct(RDCUMS_BP_ACT_NONE, 0);
    }
    if (!InitComplete) {
        if (B->InitDone) {
            return BpAct(RDCUMS_BP_ACT_NONE, 0);
        }
        B->InitDone = 1;
        /* never held before Init_Complete with the critical section
           claimed, nor before an event is seen to run: what would end the
           wait might never come */
        if (CritHeld) {
            return BpAct(RDCUMS_BP_ACT_LOG_CRIT, RDCUMS_BP_SLOT_INIT);
        }
        if (!EventsRun) {
            return BpAct(RDCUMS_BP_ACT_LOG_IDLE, RDCUMS_BP_SLOT_INIT);
        }
        return BpAct(RDCUMS_BP_ACT_BLOCK, RDCUMS_BP_SLOT_INIT);
    }
    if (!B->AfterDone) {
        B->AfterDone = 1;
        if (OtherThread) {
            /* the first call after Init_Complete is also the first of a
               thread not the system VM's: one hold reads both */
            B->ThreadDone = 1;
        }
        return BpAct(RDCUMS_BP_ACT_BLOCK, RDCUMS_BP_SLOT_AFTER);
    }
    if (OtherThread && !B->ThreadDone) {
        B->ThreadDone = 1;
        return BpAct(RDCUMS_BP_ACT_BLOCK, RDCUMS_BP_SLOT_THREAD);
    }
    return BpAct(RDCUMS_BP_ACT_NONE, 0);
}

const char *RdcuMsBpSlotName(unsigned int Slot)
{
    switch (Slot) {
    case RDCUMS_BP_SLOT_INIT: return "init";
    case RDCUMS_BP_SLOT_AFTER: return "after";
    case RDCUMS_BP_SLOT_THREAD: return "thread";
    default: return "none";
    }
}

int RdcuMsBpMayCall(unsigned int Depth, unsigned long Reenter)
{
    return Depth == 1U && Reenter == 0;
}

void RdcuMsBpPitInit(RDCUMS_BP_PIT *P)
{
    P->Any = 0;
    P->Last = 0;
    P->Max = 0;
    P->Ticks = 0;
}

unsigned long RdcuMsBpPitAdvance(RDCUMS_BP_PIT *P, unsigned int Count)
{
    Count &= 0xFFFFU;
    if (!P->Any) {
        P->Any = 1;
        P->Last = Count;
        P->Max = Count;
        return P->Ticks;
    }
    if (Count > P->Max) {
        P->Max = Count;
    }
    if (Count <= P->Last) {
        P->Ticks += P->Last - Count;
    } else {
        /* reloaded: down to 0 from the last count, then from the period */
        P->Ticks += (unsigned long)P->Last + (P->Max - Count) + 1UL;
    }
    P->Last = Count;
    return P->Ticks;
}

int RdcuMsBpSpinDone(const RDCUMS_BP_PIT *P)
{
    return P->Ticks >= RDCUMS_BP_PIT_HZ / 1000UL * RDCUMS_BP_SPIN_MS;
}

int RdcuMsBpSpinSaysRun(unsigned long Timeouts, unsigned long Events, int RearmFailed)
{
    (void)Timeouts;
    return Events != 0 && !RearmFailed;
}

int RdcuMsBpTxFailed(RDCUMS_BP_TX *T)
{
    T->RearmFailed = 1;
    return T->Hold;
}

int RdcuMsBpTxEnter(RDCUMS_BP_TX *T)
{
    T->Hold = 1;
    return !T->RearmFailed;
}

unsigned int RdcuMsBpHoldTick(long SinceDeadlineMs, int Rearmed)
{
    if (SinceDeadlineMs >= RDCUMS_BP_BACKSTOP_MS) {
        return RDCUMS_BP_HOLD_END_BACKSTOP;
    }
    if (!Rearmed) {
        return RDCUMS_BP_HOLD_END_REARM;
    }
    return RDCUMS_BP_HOLD_GOING;
}

/* ------------------------------------------------------------------ */
/* VMM's init state                                                   */
/* ------------------------------------------------------------------ */

unsigned int RdcuMsBpState(RDCUMS_BP_STATE *S, unsigned long Now)
{
    unsigned int r = RDCUMS_BP_STATE_SAME;

    Now &= 0xFFFFFFFFUL;
    if (!S->Any || S->Last != Now) {
        r |= RDCUMS_BP_STATE_CHANGED;
    }
    S->Any = 1;
    S->Last = Now;
    if (!S->Reached && Now >= RDCUMS_BP_SYSSTATE_VXDINITCOMPLETED) {
        S->Reached = 1;
        r |= RDCUMS_BP_STATE_REACHED;
    }
    return r;
}
