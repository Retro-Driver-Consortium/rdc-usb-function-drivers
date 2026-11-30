/*
 * rdcuhdtr.c - host test of the HID core's report descriptor parser
 * (src/basic/hid/rdcuhdrp.c, WINUSB 1.4's hidparse.c; design record 0005,
 * section 11): the walker and the keyboard layout as they arrived, read
 * against the HID specification (Device Class Definition for HID 1.11),
 * the parser's wider host tests that sections 6 and 8 left to follow. It
 * checks:
 *
 *   - short items of 0, 1, 2 and 4 data bytes (section 6.2.2.2), the
 *     Logical Minimum and Maximum signed by their size (6.2.2.7), and a
 *     Logical Maximum read unsigned where the minimum is not negative;
 *   - Push and Pop of the global items (6.2.2.7), the stack of four, a Pop
 *     with nothing pushed;
 *   - long items skipped whole (6.2.2.3), one cut short ending the walk; a
 *     short item cut short ending it;
 *   - usages: a list shorter than the Report Count, its last usage given to
 *     the remaining fields (6.2.2.8), a Usage Minimum and Maximum held at
 *     the maximum, an extended usage of four bytes, local items cleared by
 *     each main item, the 32 usages the walker keeps;
 *   - report IDs (6.2.2.7): bit offsets counted for each ID and for input,
 *     output and feature apart, the report table;
 *   - collections (6.2.2.6): the application usage, the innermost
 *     collection, a top-level collection that is not an application, the
 *     logical and the Finger collections counted, ten levels of nesting and
 *     an End Collection too many;
 *   - a Report Size of 0 and of 33, not given to a layout and counted;
 *   - keyboards: the keyboard report descriptor of appendix E.6 as a report protocol
 *     layout and its reports in boot form, a modifier given in the key
 *     array, ErrorRollOver (appendix C), a short report; a bitmap keyboard
 *     with report IDs and its LEDs in a report of their own, seven keys
 *     down given as ErrorRollOver; a key array of ten slots, of 16-bit
 *     slots with a Logical Minimum of 1, of the page in the global Usage
 *     Page; what is refused;
 *   - HidGetField: unsigned and signed fields across bytes, 32 bits, past
 *     the report's end;
 *   - a keyboard and a mouse in one descriptor with report IDs, the input
 *     reports' lengths.
 *
 * It includes the core's rdcuhdrp.c itself, to reach the walker, and is
 * linked with src/common's rdcuclut.c; the two services the parser and
 * the helpers call (the memory and the log line) are this test's own, as
 * tests/host/rdcuhdth.c has them. Until the interim seam's end
 * (rdc-usb-core's record 0056, step 11) it was linked with rdc-usb-core's
 * fake host of the seam instead, through tests/host/rdcuhdtx.h, of which
 * it used the memory and the log line alone, and the seam's USB_OK, where
 * it now reads the parser's own answer, RDCUCL_OK (the same value, 0).
 * scripts/test-hid.ps1 builds it with MSVC 6.0 and Open Watcom 2, each
 * with plain char signed and unsigned.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#define RDCUHID_CONTRACT_ONLY
#include "rdcuhdin.h"
#include "rdcuclut.h"

PVOID RdcuClMemAlloc(ULONG size)
{
    return calloc(1, size);
}

void RdcuClMemFree(PVOID p)
{
    free(p);
}

BOOLEAN RdcuClLogLine(const char *text)
{
    (void)text;
    return TRUE;
}

#include "../../src/basic/hid/rdcuhdrp.c"

static int Fails;
static int Checks;

static void Eq(long Got, long Want, const char *What, int Line)
{
    Checks++;
    if (Got != Want) {
        printf("FAIL %s: got %ld, expected %ld (line %d)\n", What, Got, Want, Line);
        Fails++;
    }
}
#define EQ(got, want, what) Eq((long)(got), (long)(want), what, __LINE__)
#define N(a) ((ULONG)sizeof(a))

/* ---- the walker, through a callback that records each main item ---- */

typedef struct _REC {
    UCHAR Main;
    UCHAR Id;
    UCHAR LogicalNo;
    UCHAR FingerNo;
    ULONG App;
    ULONG Coll;
    ULONG Flags;
    ULONG Page;
    LONG  Min;
    LONG  Max;
    ULONG BitOff;
    ULONG Count;
    ULONG Size;
    ULONG NUsages;
    int   HasRange;
    ULONG U[6];         /* UsageAt for fields 0 to 5 */
    ULONG UHi[3];       /* UsageAt for fields 31 to 33 */
} REC;

static REC Rec[40];
static int NRec;
static HP_REPORT Reps[MAX_IDS];
static int NReps;
static UCHAR Ids;

static void Record(void *Ctx, const HP_ITEM *It)
{
    REC *r;
    ULONG k;

    (void)Ctx;
    if (NRec >= 40) {
        return;
    }
    r = &Rec[NRec++];
    r->Main = It->Main;
    r->Id = It->G->ReportId;
    r->LogicalNo = It->LogicalNo;
    r->FingerNo = It->FingerNo;
    r->App = It->AppUsage;
    r->Coll = It->CollUsage;
    r->Flags = It->Flags;
    r->Page = It->G->UsagePage;
    r->Min = It->G->LogMin;
    r->Max = It->G->LogMax;
    r->BitOff = It->BitOff;
    r->Count = It->Count;
    r->Size = It->Size;
    r->NUsages = It->NUsages;
    r->HasRange = It->HasRange;
    for (k = 0; k < 6; k++) {
        r->U[k] = UsageAt(It, k);
    }
    for (k = 0; k < 3; k++) {
        r->UHi[k] = UsageAt(It, 31 + k);
    }
}

static int Walk(const UCHAR *Desc, ULONG Len)
{
    memset(Rec, 0, sizeof(Rec));
    NRec = 0;
    return HidWalk(Desc, Len, Record, NULL, Reps, &NReps, &Ids);
}

/* the input, output or feature bits the walker counted for report ID Id */
static long Bits(UCHAR Id, int Kind)
{
    int i;
    for (i = 0; i < NReps; i++) {
        if (Reps[i].Id == Id) {
            return (long)Reps[i].Bits[Kind];
        }
    }
    return -1;
}

/* Short items with 0, 1, 2 and 4 data bytes (HID 1.11, 6.2.2.2: bSize 3
   means four bytes), the logical limits signed by their size (6.2.2.7). */
static const UCHAR DescSizes[] = {
    0x05, 0x01, 0x09, 0x30, 0x14, 0x25, 0x01, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0x09, 0x31, 0x15, 0x80, 0x25, 0x7F, 0x81, 0x02,
    0x09, 0x38, 0x16, 0x00, 0x80, 0x26, 0xFF, 0x7F, 0x75, 0x10, 0x81, 0x02,
    0x09, 0x32, 0x17, 0x00, 0x00, 0x00, 0x80, 0x27, 0xFF, 0xFF, 0xFF, 0x7F, 0x75, 0x20, 0x81, 0x02,
    0x15, 0x00, 0x25, 0xFF, 0x75, 0x08, 0x81, 0x02,
    0x15, 0x00, 0x26, 0xFF, 0x00, 0x81, 0x02,
    0x15, 0x80, 0x25, 0xFF, 0x81, 0x02
};

static void TestItemSizes(void)
{
    EQ(Walk(DescSizes, N(DescSizes)), RDCUCL_OK, "sizes: walked");
    EQ(NRec, 7, "sizes: seven main items");
    EQ(Rec[0].Page, 1, "sizes: Usage Page in one byte");
    EQ(Rec[0].U[0], 0x00010030, "sizes: a usage of one byte takes the Usage Page");
    EQ(Rec[0].Min, 0, "sizes: Logical Minimum with no data is 0");
    EQ(Rec[0].Max, 1, "sizes: Logical Maximum 1");
    EQ(Rec[1].Min, -128, "sizes: Logical Minimum 0x80 in one byte is -128");
    EQ(Rec[1].Max, 127, "sizes: Logical Maximum 0x7F in one byte");
    EQ(Rec[2].Min, -32768, "sizes: Logical Minimum 0x8000 in two bytes is -32768");
    EQ(Rec[2].Max, 32767, "sizes: Logical Maximum 0x7FFF in two bytes");
    EQ(Rec[2].Size, 16, "sizes: Report Size 16");
    EQ(Rec[3].Min, -2147483647L - 1, "sizes: Logical Minimum 0x80000000 in four bytes");
    EQ(Rec[3].Max, 2147483647L, "sizes: Logical Maximum 0x7FFFFFFF in four bytes");
    EQ(Rec[3].Size, 32, "sizes: Report Size 32");
    EQ(Rec[4].Max, 255, "sizes: Logical Maximum 0xFF in one byte, minimum 0: 255");
    EQ(Rec[5].Max, 255, "sizes: Logical Maximum 0x00FF in two bytes: 255");
    EQ(Rec[6].Min, -128, "sizes: Logical Minimum -128 kept");
    EQ(Rec[6].Max, -1, "sizes: Logical Maximum 0xFF with a negative minimum: -1");
    EQ(Rec[1].BitOff, 8, "sizes: second field at bit 8");
    EQ(Rec[3].BitOff, 32, "sizes: the 32-bit field at bit 32");
    EQ(Rec[6].BitOff, 80, "sizes: the last field at bit 80");
    EQ(Bits(0, 0), 88, "sizes: 88 input bits");
    EQ(NReps, 1, "sizes: one report, no ID");
    EQ(Ids, 0, "sizes: no report ID");
}

/* Push and Pop (6.2.2.7): the global state saved and restored, the report
   ID with it; the stack holds four, a fifth Push is dropped, a Pop with
   nothing pushed changes nothing. */
static const UCHAR DescPush[] = {
    0x05, 0x01, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x01,
    0xA4,
    0x05, 0x09, 0x15, 0x00, 0x26, 0xE8, 0x03, 0x75, 0x10, 0x85, 0x02,
    0x09, 0x01, 0x81, 0x02,
    0xB4,
    0x09, 0x30, 0x81, 0x02,
    0x75, 0x01, 0xA4, 0x75, 0x02, 0xA4, 0x75, 0x03, 0xA4, 0x75, 0x04, 0xA4, 0x75, 0x05, 0xA4, 0x75, 0x06,
    0xB4, 0x81, 0x03,
    0xB4, 0x81, 0x03,
    0xB4, 0x81, 0x03,
    0xB4, 0x81, 0x03,
    0xB4, 0x81, 0x03,
    0xA4, 0x75, 0x09, 0xB4, 0x81, 0x03
};

static void TestPushPop(void)
{
    EQ(Walk(DescPush, N(DescPush)), RDCUCL_OK, "push: walked");
    EQ(NRec, 8, "push: eight main items");
    EQ(Rec[0].Page, 9, "push: Usage Page set after the Push");
    EQ(Rec[0].U[0], 0x00090001, "push: Button 1");
    EQ(Rec[0].Max, 1000, "push: Logical Maximum set after the Push");
    EQ(Rec[0].Size, 16, "push: Report Size set after the Push");
    EQ(Rec[0].Id, 2, "push: report ID 2 set after the Push");
    EQ(Rec[1].Page, 1, "pop: Usage Page restored");
    EQ(Rec[1].U[0], 0x00010030, "pop: X on the restored page");
    EQ(Rec[1].Min, -127, "pop: Logical Minimum restored");
    EQ(Rec[1].Max, 127, "pop: Logical Maximum restored");
    EQ(Rec[1].Size, 8, "pop: Report Size restored");
    EQ(Rec[1].Id, 0, "pop: the report ID restored");
    EQ(Rec[1].BitOff, 0, "pop: the first field of report 0");
    EQ(Rec[2].Size, 4, "stack: the fourth Push restored first, the fifth dropped");
    EQ(Rec[3].Size, 3, "stack: the third");
    EQ(Rec[4].Size, 2, "stack: the second");
    EQ(Rec[5].Size, 1, "stack: the first");
    EQ(Rec[6].Size, 1, "stack: a Pop with nothing pushed changes nothing");
    EQ(Rec[7].Size, 1, "stack: a Push and a Pop after it");
    EQ(Rec[7].BitOff, 19, "stack: offsets counted on");
    EQ(Bits(0, 0), 20, "push: report 0, 20 input bits");
    EQ(Bits(2, 0), 16, "push: report 2, 16 input bits");
    EQ(Ids, 1, "push: report IDs used");
}

/* Long items (6.2.2.3): skipped by their bDataSize, their data never read
   as items, a local item before one kept. One whose data runs past the
   end, or whose header is cut, ends the walk; so does a short item cut
   short. */
static const UCHAR DescLong[] = {
    0x05, 0x01, 0x09, 0x30, 0x75, 0x08, 0x95, 0x01, 0x15, 0x00, 0x25, 0x7F,
    0xFE, 0x04, 0x10, 0x81, 0x02, 0x81, 0x02,
    0x81, 0x02,
    0xFE, 0x00, 0x11,
    0x09, 0x31, 0x81, 0x02,
    0xFE, 0x05, 0x12, 0x81, 0x02
};
static const UCHAR DescLongCut[] = {
    0x05, 0x01, 0x09, 0x30, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0xFE, 0x05
};
static const UCHAR DescShortCut[] = {
    0x05, 0x01, 0x09, 0x30, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0x95
};
static const UCHAR DescMainCut[] = {
    0x05, 0x01, 0x09, 0x30, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0x09, 0x31, 0x82, 0x02
};

static void TestLongItems(void)
{
    EQ(Walk(DescLong, N(DescLong)), RDCUCL_OK, "long: walked");
    EQ(NRec, 2, "long: two main items, none from a long item's data");
    EQ(Rec[0].U[0], 0x00010030, "long: a usage before a long item kept");
    EQ(Rec[1].U[0], 0x00010031, "long: the item after an empty long item");
    EQ(Rec[1].BitOff, 8, "long: offsets go on");
    EQ(Bits(0, 0), 16, "long: 16 input bits");
    EQ(Walk(DescLongCut, N(DescLongCut)), RDCUCL_OK, "long: a cut header ends the walk");
    EQ(NRec, 1, "long: the item before it given");
    EQ(Walk(DescShortCut, N(DescShortCut)), RDCUCL_OK, "short: a cut global item ends the walk");
    EQ(NRec, 1, "short: the item before it given");
    EQ(Walk(DescMainCut, N(DescMainCut)), RDCUCL_OK, "short: a cut main item ends the walk");
    EQ(NRec, 1, "short: the cut main item not given");
    EQ(Bits(0, 0), 8, "short: the cut main item not counted");
}

/* Usages (6.2.2.8). */
static const UCHAR DescUsages[] = {
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38, 0x75, 0x08, 0x95, 0x05, 0x15, 0x00, 0x25, 0x01, 0x81, 0x02,
    0x19, 0x10, 0x29, 0x12, 0x81, 0x02,
    0x0B, 0x38, 0x02, 0x0C, 0x00, 0x95, 0x01, 0x81, 0x06,
    0x81, 0x03,
    0x19, 0x01, 0x81, 0x02,
    0x75, 0x01, 0x95, 0x22,
    0x09, 0x40, 0x09, 0x41, 0x09, 0x42, 0x09, 0x43, 0x09, 0x44, 0x09, 0x45, 0x09, 0x46, 0x09, 0x47,
    0x09, 0x48, 0x09, 0x49, 0x09, 0x4A, 0x09, 0x4B, 0x09, 0x4C, 0x09, 0x4D, 0x09, 0x4E, 0x09, 0x4F,
    0x09, 0x50, 0x09, 0x51, 0x09, 0x52, 0x09, 0x53, 0x09, 0x54, 0x09, 0x55, 0x09, 0x56, 0x09, 0x57,
    0x09, 0x58, 0x09, 0x59, 0x09, 0x5A, 0x09, 0x5B, 0x09, 0x5C, 0x09, 0x5D, 0x09, 0x5E, 0x09, 0x5F,
    0x09, 0x60, 0x09, 0x61,
    0x81, 0x02
};

static void TestUsages(void)
{
    EQ(Walk(DescUsages, N(DescUsages)), RDCUCL_OK, "usages: walked");
    EQ(NRec, 6, "usages: six main items");
    EQ(Rec[0].NUsages, 3, "list: three usages");
    EQ(Rec[0].HasRange, 0, "list: no range");
    EQ(Rec[0].U[0], 0x00010030, "list: field 0 X");
    EQ(Rec[0].U[1], 0x00010031, "list: field 1 Y");
    EQ(Rec[0].U[2], 0x00010038, "list: field 2 Wheel");
    EQ(Rec[0].U[3], 0x00010038, "list: field 3 the last usage");
    EQ(Rec[0].U[4], 0x00010038, "list: field 4 the last usage");
    EQ(Rec[1].HasRange, 1, "range: Usage Minimum and Maximum");
    EQ(Rec[1].NUsages, 0, "range: the list cleared by the main item before");
    EQ(Rec[1].U[0], 0x00010010, "range: field 0 the minimum");
    EQ(Rec[1].U[2], 0x00010012, "range: field 2 the maximum");
    EQ(Rec[1].U[3], 0x00010012, "range: field 3 held at the maximum");
    EQ(Rec[1].U[4], 0x00010012, "range: field 4 held at the maximum");
    EQ(Rec[2].U[0], 0x000C0238, "extended: a usage of four bytes carries its own page");
    EQ(Rec[2].HasRange, 0, "extended: the range cleared");
    EQ(Rec[3].NUsages, 0, "cleared: no usage after a main item");
    EQ(Rec[3].U[0], 0, "cleared: usage 0");
    EQ(Rec[4].HasRange, 0, "minimum alone: no range");
    EQ(Rec[4].U[0], 0, "minimum alone: no usage");
    EQ(Rec[5].NUsages, 32, "list: 32 of 34 usages kept");
    EQ(Rec[5].U[0], 0x00010040, "list: field 0 the first usage");
    EQ(Rec[5].UHi[0], 0x0001005F, "list: field 31 the 32nd usage");
    EQ(Rec[5].UHi[1], 0x0001005F, "list: field 32 the last usage kept");
    EQ(Rec[5].UHi[2], 0x0001005F, "list: field 33 the last usage kept");
}

/* Collections (6.2.2.6) and report IDs (6.2.2.7). */
static const UCHAR DescColl[] = {
    0x05, 0x01, 0x75, 0x08, 0x95, 0x01, 0x15, 0x00, 0x25, 0x01,
    0x09, 0x30, 0x81, 0x02,
    0x09, 0x02, 0xA1, 0x01,
    0x85, 0x01, 0x09, 0x30, 0x81, 0x02,
    0x09, 0x01, 0xA1, 0x00,
    0x09, 0x31, 0x81, 0x02,
    0x85, 0x02, 0x09, 0x38, 0x81, 0x02,
    0x85, 0x01, 0x91, 0x02,
    0xB1, 0x02,
    0x81, 0x02,
    0xC0,
    0x81, 0x02,
    0xC0,
    0x81, 0x02,
    0x09, 0x06, 0xA1, 0x02,
    0x81, 0x02,
    0xC0
};

static void TestCollections(void)
{
    EQ(Walk(DescColl, N(DescColl)), RDCUCL_OK, "coll: walked");
    EQ(NRec, 10, "coll: ten main items");
    EQ(Rec[0].App, 0, "coll: outside a collection, no application");
    EQ(Rec[0].Coll, 0, "coll: outside a collection, no collection");
    EQ(Rec[1].App, 0x00010002, "coll: the Mouse application");
    EQ(Rec[1].Coll, 0x00010002, "coll: innermost the application");
    EQ(Rec[1].Id, 1, "ids: report 1");
    EQ(Rec[1].BitOff, 0, "ids: first field of report 1");
    EQ(Rec[2].App, 0x00010002, "coll: the application inside a physical collection");
    EQ(Rec[2].Coll, 0x00010001, "coll: innermost the Pointer");
    EQ(Rec[2].BitOff, 8, "ids: second field of report 1");
    EQ(Rec[3].Id, 2, "ids: report 2");
    EQ(Rec[3].BitOff, 0, "ids: report 2 counted apart");
    EQ(Rec[4].Main, 9, "ids: an output item");
    EQ(Rec[4].BitOff, 0, "ids: output counted apart from input");
    EQ(Rec[5].Main, 0xB, "ids: a feature item");
    EQ(Rec[5].BitOff, 0, "ids: feature counted apart");
    EQ(Rec[6].BitOff, 16, "ids: report 1's input goes on at 16");
    EQ(Rec[7].Coll, 0x00010002, "coll: back in the application after an End Collection");
    EQ(Rec[7].BitOff, 24, "ids: report 1 at 24");
    EQ(Rec[8].App, 0, "coll: no application after its End Collection");
    EQ(Rec[8].Id, 1, "ids: the report ID is global and stays");
    EQ(Rec[9].App, 0, "coll: a top-level logical collection is no application");
    EQ(Rec[9].Coll, 0x00010006, "coll: but is the innermost collection");
    EQ(Rec[9].LogicalNo, 0, "coll: a top-level collection not counted as logical");
    EQ(Bits(0, 0), 8, "ids: report 0, 8 input bits");
    EQ(Bits(1, 0), 48, "ids: report 1, 48 input bits");
    EQ(Bits(1, 1), 8, "ids: report 1, 8 output bits");
    EQ(Bits(1, 2), 8, "ids: report 1, 8 feature bits");
    EQ(Bits(2, 0), 8, "ids: report 2, 8 input bits");
    EQ(NReps, 3, "ids: reports 0, 1 and 2 in the table");
    EQ(Ids, 1, "ids: report IDs used");
}

/* Logical and Finger collections in a touch screen and a touch pad. */
static const UCHAR DescFingers[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01,
    0x09, 0x22, 0xA1, 0x02, 0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0xC0,
    0x09, 0x22, 0xA1, 0x02, 0x09, 0x42, 0x81, 0x02, 0xC0,
    0x09, 0x54, 0x81, 0x02,
    0xC0,
    0x09, 0x05, 0xA1, 0x01, 0x09, 0x42, 0x81, 0x02, 0xC0
};

static void TestFingers(void)
{
    EQ(Walk(DescFingers, N(DescFingers)), RDCUCL_OK, "fingers: walked");
    EQ(NRec, 4, "fingers: four main items");
    EQ(Rec[0].App, 0x000D0004, "fingers: the Touch Screen application");
    EQ(Rec[0].LogicalNo, 1, "fingers: the first logical collection");
    EQ(Rec[0].FingerNo, 1, "fingers: the first Finger");
    EQ(Rec[1].LogicalNo, 2, "fingers: the second logical collection");
    EQ(Rec[1].FingerNo, 2, "fingers: the second Finger");
    EQ(Rec[2].LogicalNo, 2, "fingers: Contact Count after both");
    EQ(Rec[2].FingerNo, 0, "fingers: Contact Count outside a Finger");
    EQ(Rec[3].App, 0x000D0005, "fingers: the Touch Pad application");
    EQ(Rec[3].LogicalNo, 0, "fingers: logical collections counted again in a new application");
    EQ(Rec[3].FingerNo, 0, "fingers: no Finger in the new application");
}

/* Ten levels of collections, deeper than the eight the walker keeps, then
   an End Collection too many, then an application again. */
static const UCHAR DescDeep[] = {
    0x05, 0x01, 0x75, 0x08, 0x95, 0x01, 0x15, 0x00, 0x25, 0x01,
    0x09, 0x01, 0xA1, 0x01, 0x09, 0x02, 0xA1, 0x00, 0x09, 0x03, 0xA1, 0x00, 0x09, 0x04, 0xA1, 0x00,
    0x09, 0x05, 0xA1, 0x00, 0x09, 0x06, 0xA1, 0x00, 0x09, 0x07, 0xA1, 0x00, 0x09, 0x08, 0xA1, 0x00,
    0x09, 0x09, 0xA1, 0x00, 0x09, 0x0A, 0xA1, 0x00,
    0x09, 0x30, 0x81, 0x02,
    0xC0, 0xC0, 0xC0, 0xC0, 0xC0, 0xC0, 0xC0, 0xC0, 0xC0, 0xC0,
    0x81, 0x02,
    0xC0,
    0x09, 0x02, 0xA1, 0x01, 0x09, 0x30, 0x81, 0x02, 0xC0
};

static void TestDeep(void)
{
    EQ(Walk(DescDeep, N(DescDeep)), RDCUCL_OK, "deep: walked");
    EQ(NRec, 3, "deep: three main items");
    EQ(Rec[0].App, 0x00010001, "deep: the application at depth 10");
    EQ(Rec[0].Coll, 0x00010007, "deep: the innermost kept is the seventh");
    EQ(Rec[1].App, 0, "deep: no application once all are closed");
    EQ(Rec[2].App, 0x00010002, "deep: an application after an End Collection too many");
    EQ(Rec[2].Coll, 0x00010002, "deep: its collection");
}

/* A Report Size of 0 and of 33: neither given to a layout; both counted in
   the report's length. */
static const UCHAR DescOddSize[] = {
    0x05, 0x01, 0x09, 0x30, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x00, 0x95, 0x04, 0x81, 0x02,
    0x75, 0x21, 0x95, 0x01, 0x81, 0x02,
    0x75, 0x08, 0x81, 0x02
};

static void TestOddSizes(void)
{
    EQ(Walk(DescOddSize, N(DescOddSize)), RDCUCL_OK, "odd sizes: walked");
    EQ(NRec, 1, "odd sizes: only the 8-bit item given");
    EQ(Rec[0].BitOff, 33, "odd sizes: after 0 and 33 bits");
    EQ(Bits(0, 0), 41, "odd sizes: 41 input bits");
}

/* ---- keyboards ---- */

/* The keyboard report descriptor of HID 1.11, appendix E.6: modifiers, a
   constant byte, five LEDs and three of padding out, six keys of 8 bits. */
static const UCHAR DescBootKbd[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0x95, 0x01, 0x75, 0x08, 0x81, 0x01, 0x95, 0x05, 0x75, 0x01,
    0x05, 0x08, 0x19, 0x01, 0x29, 0x05, 0x91, 0x02, 0x95, 0x01, 0x75, 0x03, 0x91, 0x01, 0x95, 0x06,
    0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00, 0xC0
};

static void Boot8(const UCHAR *Got, const UCHAR *Want, const char *What, int Line)
{
    int i;
    for (i = 0; i < 8; i++) {
        Eq((long)Got[i], (long)Want[i], What, Line);
    }
}
#define BOOT8(got, want, what) Boot8(got, want, what, __LINE__)

static void TestBootKeyboard(void)
{
    HID_KBD_LAYOUT k;
    UCHAR boot[8], out[8];
    int i;
    static const UCHAR rep1[8] = { 0x22, 0x00, 0x04, 0x05, 0x00, 0x00, 0x00, 0x00 };
    static const UCHAR rep2[8] = { 0x00, 0x00, 0xE0, 0x04, 0x00, 0x00, 0x00, 0x00 };
    static const UCHAR want2[8] = { 0x01, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00 };
    static const UCHAR rep3[8] = { 0x02, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01 };
    static const UCHAR rep5[8] = { 0x00, 0x00, 0x01, 0x04, 0x00, 0x00, 0x00, 0x00 };
    static const UCHAR want5[8] = { 0x00, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01 };
    static const UCHAR rep4[8] = { 0x00, 0x00, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09 };
    static const UCHAR want4[8] = { 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00 };

    EQ(HidParseKeyboard(DescBootKbd, N(DescBootKbd), &k), RDCUCL_OK, "boot kbd: parsed");
    EQ(k.UsesIds, 0, "boot kbd: no report ID");
    for (i = 0; i < 8; i++) {
        EQ(k.ModOff[i], i + 1, "boot kbd: modifier i at bit i (stored plus one)");
    }
    EQ(k.Arr, 1, "boot kbd: a key array");
    EQ(k.ArrOff, 16, "boot kbd: the array at bit 16");
    EQ(k.ArrSize, 8, "boot kbd: 8-bit slots");
    EQ(k.ArrCount, 6, "boot kbd: six slots");
    EQ(k.ArrMin, 0, "boot kbd: the usages from 0");
    EQ(k.ArrLogMin, 0, "boot kbd: Logical Minimum 0");
    EQ(k.Bmp, 0, "boot kbd: no bitmap");
    EQ(k.LedValid, 1, "boot kbd: LEDs");
    EQ(k.LedOff[0], 1, "boot kbd: Num Lock at bit 0");
    EQ(k.LedOff[1], 2, "boot kbd: Caps Lock at bit 1");
    EQ(k.LedOff[2], 3, "boot kbd: Scroll Lock at bit 2");
    EQ(k.LedBits, 8, "boot kbd: an output report of 8 bits");
    EQ(k.ReportBits, 64, "boot kbd: an input report of 64 bits");

    EQ(HidKbdToBoot(&k, rep1, 8, boot), TRUE, "boot kbd: report read");
    BOOT8(boot, rep1, "boot kbd: both shifts, a and b as sent");
    EQ(HidKbdToBoot(&k, rep2, 8, boot), TRUE, "boot kbd: a modifier in the array");
    BOOT8(boot, want2, "boot kbd: Left Control from the array is a modifier bit");
    EQ(HidKbdToBoot(&k, rep3, 8, boot), TRUE, "boot kbd: ErrorRollOver");
    BOOT8(boot, rep3, "boot kbd: ErrorRollOver handed on, the modifiers kept");
    EQ(HidKbdToBoot(&k, rep5, 8, boot), TRUE, "boot kbd: ErrorRollOver in one slot");
    BOOT8(boot, want5, "boot kbd: ErrorRollOver in one slot fills every slot");
    EQ(HidKbdToBoot(&k, rep4, 3, boot), TRUE, "boot kbd: a report of three bytes");
    BOOT8(boot, want4, "boot kbd: nothing read past the report's length");

    EQ(HidKbdLedReport(&k, 0x05, out, sizeof(out)), 1, "boot kbd: LED report of one byte");
    EQ(out[0], 0x05, "boot kbd: Num Lock and Scroll Lock");
    EQ(HidKbdLedReport(&k, 0x0F, out, sizeof(out)), 1, "boot kbd: LED report again");
    EQ(out[0], 0x07, "boot kbd: only the three LEDs the layout keeps");
    EQ(HidKbdLedReport(&k, 0x01, out, 0), 0, "boot kbd: no room, no report");
}

/* A bitmap keyboard with report IDs: modifiers and keys 04h to 67h, one bit
   each, in report 1; Num, Caps and Scroll Lock in output report 2. */
static const UCHAR DescNkro[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x01,
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x19, 0x04, 0x29, 0x67, 0x95, 0x64, 0x81, 0x02,
    0x85, 0x02, 0x05, 0x08, 0x19, 0x01, 0x29, 0x03, 0x95, 0x03, 0x91, 0x02, 0x95, 0x05, 0x91, 0x01,
    0xC0
};

static void TestBitmapKeyboard(void)
{
    HID_KBD_LAYOUT k;
    UCHAR boot[8], out[8];
    static const UCHAR rep1[15] = { 0x01, 0x01, 0x03 };
    static const UCHAR want1[8] = { 0x01, 0x00, 0x04, 0x05, 0x00, 0x00, 0x00, 0x00 };
    static const UCHAR rep6[15] = { 0x01, 0x00, 0x3F };
    static const UCHAR want6[8] = { 0x00, 0x00, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09 };
    static const UCHAR rep7[15] = { 0x01, 0x02, 0x7F };
    static const UCHAR want7[8] = { 0x02, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01 };
    static const UCHAR repHi[15] = { 0x01, 0x00, 0x00, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x08 };
    static const UCHAR wantHi[8] = { 0x00, 0x00, 0x67, 0x00, 0x00, 0x00, 0x00, 0x00 };
    static const UCHAR repOther[15] = { 0x02, 0x00, 0x03 };

    EQ(HidParseKeyboard(DescNkro, N(DescNkro), &k), RDCUCL_OK, "bitmap kbd: parsed");
    EQ(k.UsesIds, 1, "bitmap kbd: report IDs");
    EQ(k.ReportId, 1, "bitmap kbd: keys in report 1");
    EQ(k.Bmp, 1, "bitmap kbd: a bitmap");
    EQ(k.BmpOff, 8, "bitmap kbd: at bit 8");
    EQ(k.BmpMin, 4, "bitmap kbd: from usage 04h");
    EQ(k.BmpCount, 100, "bitmap kbd: 100 keys");
    EQ(k.Arr, 0, "bitmap kbd: no array");
    EQ(k.ReportBits, 108, "bitmap kbd: 108 input bits");
    EQ(k.LedValid, 1, "bitmap kbd: LEDs");
    EQ(k.LedId, 2, "bitmap kbd: LEDs in report 2");
    EQ(k.LedOff[0], 1, "bitmap kbd: Num Lock at bit 0 of report 2");
    EQ(k.LedBits, 8, "bitmap kbd: output report 2 of 8 bits");

    EQ(HidKbdToBoot(&k, rep1, 15, boot), TRUE, "bitmap kbd: report read");
    BOOT8(boot, want1, "bitmap kbd: Left Control, a and b");
    EQ(HidKbdToBoot(&k, rep6, 15, boot), TRUE, "bitmap kbd: six keys");
    BOOT8(boot, want6, "bitmap kbd: six keys in boot form");
    EQ(HidKbdToBoot(&k, rep7, 15, boot), TRUE, "bitmap kbd: seven keys");
    BOOT8(boot, want7, "bitmap kbd: seven keys are ErrorRollOver, the modifiers kept");
    EQ(HidKbdToBoot(&k, repHi, 15, boot), TRUE, "bitmap kbd: the last key");
    BOOT8(boot, wantHi, "bitmap kbd: usage 67h from the last bit");
    EQ(HidKbdToBoot(&k, repOther, 15, boot), FALSE, "bitmap kbd: another report ID refused");
    EQ(HidKbdToBoot(&k, rep1, 0, boot), FALSE, "bitmap kbd: an empty report refused");

    EQ(HidKbdLedReport(&k, 0x02, out, sizeof(out)), 2, "bitmap kbd: LED report, ID and a byte");
    EQ(out[0], 2, "bitmap kbd: report ID 2 first");
    EQ(out[1], 0x02, "bitmap kbd: Caps Lock");
    EQ(HidKbdLedReport(&k, 0x02, out, 1), 0, "bitmap kbd: no room for the ID and the byte");
}

/* Key arrays of other shapes. */
static const UCHAR DescArr10[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x95, 0x0A, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00, 0xC0
};
static const UCHAR DescArr16[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07,
    0x95, 0x02, 0x75, 0x10, 0x15, 0x01, 0x26, 0xFF, 0x00, 0x19, 0x04, 0x29, 0xFF, 0x81, 0x00, 0xC0
};
static const UCHAR DescArrPage[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01,
    0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x05, 0x07, 0x81, 0x00, 0xC0
};
static const UCHAR DescArr32[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07,
    0x95, 0x02, 0x75, 0x20, 0x15, 0x00, 0x25, 0x65, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00, 0xC0
};
static const UCHAR DescModsOnly[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0xC0
};
static const UCHAR DescKeypad[] = {
    0x05, 0x01, 0x09, 0x07, 0xA1, 0x01,
    0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00, 0xC0
};

static void TestArrays(void)
{
    HID_KBD_LAYOUT k;
    UCHAR boot[8];
    static const UCHAR rep10[11] = { 0x00, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x00, 0x00 };
    static const UCHAR want10[8] = { 0x00, 0x00, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09 };
    static const UCHAR rep16[4] = { 0x01, 0x00, 0x02, 0x00 };
    static const UCHAR want16[8] = { 0x00, 0x00, 0x04, 0x05, 0x00, 0x00, 0x00, 0x00 };
    static const UCHAR rep16z[4] = { 0x00, 0x00, 0x00, 0x00 };
    static const UCHAR want16z[8] = { 0x00, 0x00, 0x03, 0x03, 0x00, 0x00, 0x00, 0x00 };
    static const UCHAR repPage[6] = { 0x29, 0x00, 0x00, 0x00, 0x00, 0x00 };
    static const UCHAR wantPage[8] = { 0x00, 0x00, 0x29, 0x00, 0x00, 0x00, 0x00, 0x00 };

    EQ(HidParseKeyboard(DescArr10, N(DescArr10), &k), RDCUCL_OK, "array 10: parsed");
    EQ(k.ArrCount, 10, "array 10: ten slots");
    EQ(k.ArrOff, 8, "array 10: at bit 8");
    EQ(HidKbdToBoot(&k, rep10, 11, boot), TRUE, "array 10: eight keys read");
    /* WINUSB 1.4's conversion, and WINUSB 1.4-pre's: the first six keys of a
       longer array kept, the others left out, where a bitmap gives
       ErrorRollOver (section 11) */
    BOOT8(boot, want10, "array 10: the first six keys, no ErrorRollOver");

    EQ(HidParseKeyboard(DescArr16, N(DescArr16), &k), RDCUCL_OK, "array 16: parsed");
    EQ(k.ArrSize, 16, "array 16: 16-bit slots");
    EQ(k.ArrMin, 4, "array 16: the usages from 04h");
    EQ(k.ArrLogMin, 1, "array 16: Logical Minimum 1");
    EQ(HidKbdToBoot(&k, rep16, 4, boot), TRUE, "array 16: read");
    BOOT8(boot, want16, "array 16: values 1 and 2 are usages 04h and 05h");
    EQ(HidKbdToBoot(&k, rep16z, 4, boot), TRUE, "array 16: empty slots read");
    /* a value below the Logical Minimum gives 03h, which the core takes as
       no key (rdcuhdco.c, KbdReport: k <= 3) */
    BOOT8(boot, want16z, "array 16: a value under the minimum is 03h");

    EQ(HidParseKeyboard(DescArrPage, N(DescArrPage), &k), RDCUCL_OK, "array page: parsed");
    EQ(k.Arr, 1, "array page: the array's page from the global Usage Page");
    EQ(HidKbdToBoot(&k, repPage, 6, boot), TRUE, "array page: read");
    BOOT8(boot, wantPage, "array page: Escape");

    EQ(HidParseKeyboard(DescArr32, N(DescArr32), &k) == RDCUCL_OK, 0, "array 32: 32-bit slots refused");
    EQ(HidParseKeyboard(DescModsOnly, N(DescModsOnly), &k) == RDCUCL_OK, 0, "modifiers alone refused");
    EQ(HidParseKeyboard(DescKeypad, N(DescKeypad), &k) == RDCUCL_OK, 0, "a Keypad application not a keyboard");
    EQ(HidParseKeyboard(DescBootKbd, 0, &k) == RDCUCL_OK, 0, "an empty descriptor refused");
}

/* ---- HidGetField ---- */

static void TestGetField(void)
{
    static const UCHAR rep[8] = { 0xAB, 0xCD, 0xEF, 0x12, 0x80, 0x00, 0x00, 0x80 };
    HID_FIELD f;

    memset(&f, 0, sizeof(f));
    f.Valid = 1;
    f.Size = 12;
    f.Offset = 4;
    EQ(HidGetField(rep, 8, &f, 0), 0xCDA, "field: 12 bits from bit 4, unsigned");
    EQ(HidGetField(rep, 8, &f, 1), 0x2EF, "field: the next 12 bits");
    f.Signed = 1;
    EQ(HidGetField(rep, 8, &f, 0), 0xCDA - 0x1000, "field: 12 bits from bit 4, signed");
    EQ(HidGetField(rep, 8, &f, 1), 0x2EF, "field: a positive signed value");
    EQ(HidGetField(rep, 8, &f, 5), 0, "field: past the report's end, 0");
    EQ(HidGetField(rep, 1, &f, 0), 0, "field: past a short report's end, 0");
    f.Size = 32;
    f.Offset = 32;
    EQ(HidGetField(rep, 8, &f, 0), -2147483647L - 1 + 0x80, "field: 32 bits, signed");
    f.Size = 1;
    f.Offset = 63;
    EQ(HidGetField(rep, 8, &f, 0), -1, "field: one signed bit set is -1");
    f.Size = 0;
    EQ(HidGetField(rep, 8, &f, 0), 0, "field: no size, 0");
    f.Size = 8;
    f.Offset = 0;
    f.Valid = 0;
    EQ(HidGetField(rep, 8, &f, 0), 0, "field: not valid, 0");
}

/* ---- a keyboard and a mouse in one descriptor ---- */

static const UCHAR DescCombo[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x01,
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x95, 0x06, 0x75, 0x08, 0x25, 0x65, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00, 0xC0,
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x02, 0x09, 0x01, 0xA1, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02,
    0x95, 0x05, 0x81, 0x01,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06,
    0xC0, 0xC0
};

static void TestCombo(void)
{
    HID_MOUSE_LAYOUT m;
    HID_KBD_LAYOUT k;
    UCHAR boot[8], out[4];
    static const UCHAR r1[8] = { 0x01, 0x00, 0x04, 0, 0, 0, 0, 0 };
    static const UCHAR r2[4] = { 0x02, 0x01, 0xFB, 0x05 };
    static const UCHAR r3[4] = { 0x03, 0x00, 0x00, 0x00 };

    EQ(HidParseMouse(DescCombo, N(DescCombo), &m), RDCUCL_OK, "combo: a mouse");
    EQ(m.Kind, HID_PTR_MOUSE, "combo: a mouse layout");
    EQ(m.UsesIds, 1, "combo: report IDs");
    EQ(m.ReportId, 2, "combo: the mouse in report 2");
    EQ(m.Buttons.Valid, 1, "combo: buttons");
    EQ(m.Buttons.Offset, 0, "combo: buttons at bit 0");
    EQ(m.Buttons.Count, 3, "combo: three buttons");
    EQ(m.X.Offset, 8, "combo: X at bit 8");
    EQ(m.Y.Offset, 16, "combo: Y at bit 16");
    EQ(m.X.Relative, 1, "combo: X relative");
    EQ(m.ReportBits, 24, "combo: report 2 of 24 bits");
    EQ(m.NIn, 2, "combo: two input reports, report 0 empty and left out");
    EQ(HidMouseInBytes(&m, r1, 8), 8, "combo: report 1 is 8 bytes with its ID");
    EQ(HidMouseInBytes(&m, r2, 4), 4, "combo: report 2 is 4 bytes with its ID");
    EQ(HidMouseInBytes(&m, r3, 4), 0, "combo: report 3 is not an input report");
    EQ(HidMouseInBytes(&m, r1, 0), 0, "combo: nothing to read");
    EQ(HidMouseMaxInBytes(&m), 8, "combo: the longest input report, 8 bytes");
    EQ(HidGetField(r2 + 1, 3, &m.X, 0), -5, "combo: X -5");
    EQ(HidGetField(r2 + 1, 3, &m.Y, 0), 5, "combo: Y 5");

    EQ(HidParseKeyboard(DescCombo, N(DescCombo), &k), RDCUCL_OK, "combo: a keyboard");
    EQ(k.ReportId, 1, "combo: the keyboard in report 1");
    EQ(k.ReportBits, 56, "combo: report 1 of 56 bits");
    EQ(k.ArrOff, 8, "combo: the array at bit 8");
    EQ(k.LedValid, 0, "combo: no LEDs");
    EQ(HidKbdLedReport(&k, 0x07, out, sizeof(out)), 0, "combo: no LED report");
    EQ(HidKbdToBoot(&k, r1, 8, boot), TRUE, "combo: report 1 read");
    EQ(boot[2], 0x04, "combo: a");
    EQ(HidKbdToBoot(&k, r2, 4, boot), FALSE, "combo: the mouse's report is not the keyboard's");
    EQ(HidParseMouse(DescCombo, 0, &m) == RDCUCL_OK, 0, "combo: an empty descriptor is no mouse");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuhdtrBody)
{
    printf("rdcuhdtr: plain char is %s in this build\n", CHAR_MIN < 0 ? "signed" : "unsigned");
    TestItemSizes();
    TestPushPop();
    TestLongItems();
    TestUsages();
    TestCollections();
    TestFingers();
    TestDeep();
    TestOddSizes();
    TestBootKeyboard();
    TestBitmapKeyboard();
    TestArrays();
    TestGetField();
    TestCombo();
    printf("rdcuhdtr: %d checks, %d failures\n", Checks, Fails);
    return Fails ? 1 : 0;
}
