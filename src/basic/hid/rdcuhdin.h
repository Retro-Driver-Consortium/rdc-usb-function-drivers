/*
 * rdcuhdin.h (WINUSB 1.4's usbinput.h) - keyboard and mouse events delivered by the HID driver.
 * Flag values match the NT KEYBOARD_INPUT_DATA / MOUSE_INPUT_DATA ones.
 *
 * Changed on arrival in rdc-usb-function-drivers: src/usbinput.h in the
 * WINUSB 1.4 NT-line snapshot as it stood at 1.3, with the HID class
 * entries of its src/usbnt.h (389-396), for the HID core of design record
 * 0005: a key event carries a HID usage; the set-1 prefixes, the NT host's
 * pan channel and the entries for devices that are not USB left out; the
 * class table's entry declared. Each change is an edit of
 * scripts/arrival-hid/hid-ranges.json, with its reason.
 * Record 0016, step 7b: on the class-driver contract (src/include), with
 * no header of the interim seam; the calls between the core and its host
 * take the host's handle or the instance. The host builds and includes
 * its glue where the host is (record 0051).
 */

#ifndef USBINPUT_H
#define USBINPUT_H

#include "rdcuclen.h"

#define UKEY_MAKE           0x0000
#define UKEY_BREAK          0x0001

#define UMOU_LEFT_DOWN      0x0001
#define UMOU_LEFT_UP        0x0002
#define UMOU_RIGHT_DOWN     0x0004
#define UMOU_RIGHT_UP       0x0008
#define UMOU_MIDDLE_DOWN    0x0010
#define UMOU_MIDDLE_UP      0x0020
#define UMOU_B4_DOWN        0x0040
#define UMOU_B4_UP          0x0080
#define UMOU_B5_DOWN        0x0100
#define UMOU_B5_UP          0x0200
#define UMOU_WHEEL          0x0400

/* NT keyboard indicator bits */
#define ULED_SCROLL         0x0001
#define ULED_NUM            0x0002
#define ULED_CAPS           0x0004

typedef struct _USB_KEY_EVENT {
    USHORT Usage;           /* HID usage, Keyboard/Keypad page (0x07); modifiers 0xE0-0xE7 */
    USHORT Flags;
} USB_KEY_EVENT;

typedef struct _USB_MOUSE_EVENT {
    USHORT ButtonFlags;
    SHORT  Wheel;           /* detents, positive = away from the user */
    SHORT  Pan;
    UCHAR  Absolute;
    UCHAR  Pad;
    LONG   X;               /* relative counts, or 0..65535 when absolute */
    LONG   Y;
} USB_MOUSE_EVENT;

/* The host's (record 0016, sections 3 and 6, step 7b), each with the handle it gave the
   instance's Attach. The events: a completion's context (rdcuclle.h: deferred, or a wait of
   the layer below), Deferred, or work (Detach, ResetBegin), the instance's lock not held */
void    RdcuHidKeys(RDCUCL_HOST *Host, const USB_KEY_EVENT *Events, ULONG Count);
void    RdcuHidPointer(RDCUCL_HOST *Host, const USB_MOUSE_EVENT *Event);
/* Work, from Attach, the lock not held: whether the interface may be bound as a touchpad,
   a host's limit; FALSE, it is read as another pointer */
BOOLEAN RdcuHidPadAllowed(RDCUCL_HOST *Host);
/* A completion's context (rdcuclle.h) or Deferred, the instance's lock not held; neither
   waits: a key of the instance began its repeat, told after the hold that began it; whether
   the instance's key may repeat, asked before the hold that would give a repeat (a host that
   merges keyboards gives the repeat to the last that began one; one that does not answers
   TRUE) */
void    RdcuHidRepeatBegins(RDCUCL_HOST *Host);
BOOLEAN RdcuHidRepeatAllowed(RDCUCL_HOST *Host);

/* One instance (an interface bound as a keyboard, a pointer or a touchpad; record 0016, section
   3): its class table and its calls */
extern const RDCUCL_CLASS RdcuHidClass;             /* rdcuhdco.c */
void    RdcuHidSetLeds(RDCUCL_INST *Inst, ULONG Indicators);                    /* any context, lock held or not */
void    RdcuHidSetTypematic(RDCUCL_INST *Inst, ULONG DelayMs, ULONG RateCps);   /* any context, lock held or not */
void    RdcuHidStopRepeat(RDCUCL_INST *Inst);       /* deferred or work, lock not held: a host that merges
                                                       keyboards, on the others, at a key that repeats */

/* What an instance is, fixed at its attach; any context, lock held or not */
#define RDCUHID_KEYBOARD    1UL
#define RDCUHID_POINTER     2UL     /* a mouse, a tablet, a touch screen or a pen */
#define RDCUHID_TOUCHPAD    3UL
#define RDCUHID_F_WHEEL     0x0001UL
#define RDCUHID_F_ABSOLUTE  0x0002UL    /* a pointer whose position is absolute */
#define RDCUHID_F_SCREEN    0x0004UL    /* a touch screen or a pen: HID application 0D/04 or 0D/02 */
typedef struct RdcuHidInfoS {
    ULONG   Kind;           /* RDCUHID_* */
    ULONG   Buttons;        /* the most buttons it gives, up to 5; 0, the boot protocol's or none */
    ULONG   Flags;          /* RDCUHID_F_* */
} RDCUHID_INFO;
void    RdcuHidInfo(RDCUCL_INST *Inst, RDCUHID_INFO *Out);

/* The report half (record 0023, section 2.2): the core fed by reports, made from one report
   descriptor, whole, with no USB below it. It is an instance of the core with no device: the
   instance's calls RdcuHidSetTypematic, RdcuHidStopRepeat and RdcuHidInfo take it; the
   events are the host's calls above, with the handle given to RdcuHidRpOpen. The USB half,
   RdcuHidClass, feeds a report half of its own its reports */
typedef struct RdcuClInst RDCUHID_RP;

/* The kinds a report half may take of a descriptor's collections */
#define RDCUHID_K_KEYBOARD  0x01UL
#define RDCUHID_K_POINTER   0x02UL  /* a mouse, a tablet, a touch screen or a pen, with a second digitizer */
#define RDCUHID_K_TOUCHPAD  0x04UL  /* a precision touchpad; taken, it is the descriptor's pointer */
#define RDCUHID_K_ONE       0x80UL  /* the first found of touchpad, pointer and keyboard, alone: the USB half's
                                       choice of one kind an interface */
#define RDCUHID_K_ALL       0x07UL
#define RDCUHID_RP_MAX_DESC 4096UL  /* the longest report descriptor a report half reads, whoever its host is */

/* What a report half asks of the layer that carries its reports down, given at its open with
   a context of that layer's. Data is a report as a HID device's data stage carries it: its ID
   first when Id is not 0. Output: work or deferred, the lock not held, never waits, Data
   copied before it returns. FeatureGet and FeatureSet: work, from RdcuHidRpModes alone, the
   lock not held; they wait; FeatureGet answers the bytes read in *Got */
typedef struct RdcuHidDownS {
    RDCUCL_STATUS (*Output)(void *Ctx, UCHAR Id, const UCHAR *Data, ULONG Len);
    RDCUCL_STATUS (*FeatureGet)(void *Ctx, UCHAR Id, UCHAR *Data, ULONG Room, ULONG *Got);
    RDCUCL_STATUS (*FeatureSet)(void *Ctx, UCHAR Id, const UCHAR *Data, ULONG Len);
} RDCUHID_DOWN;

/* Work, the lock not held. One report half for Desc, which it does not keep: each collection
   it serves among Kinds taken, the offsets and report IDs of each by the whole descriptor;
   what it took in Took (room for two: the first kind, then a keyboard taken beside a pointer
   or a touchpad), their count in *NTook. RDCUCL_E_PARAM for a descriptor longer than
   RDCUHID_RP_MAX_DESC or with nothing taken; RDCUCL_E_NOMEM */
RDCUCL_STATUS RdcuHidRpOpen(RDCUCL_HOST *Host, const UCHAR *Desc, ULONG Len, USHORT Vendor, USHORT Product,
                            ULONG Kinds, const RDCUHID_DOWN *Down, void *DownCtx, RDCUHID_INFO *Took,
                            ULONG *NTook, RDCUHID_RP **Rp);
void    RdcuHidRpModes(RDCUHID_RP *Rp);     /* work, not held: at the open and after a reset */
void    RdcuHidRpInput(RDCUHID_RP *Rp, const UCHAR *Report, ULONG Len);    /* deferred or work, not held: one
                                                                           report, or several in one transfer */
void    RdcuHidRpTimer(RDCUHID_RP *Rp);     /* deferred, not held: at the time RdcuClTimerAt asked for */
void    RdcuHidRpSetLeds(RDCUHID_RP *Rp, ULONG Indicators);    /* work or deferred, not held: ULED_* */
void    RdcuHidRpReset(RDCUHID_RP *Rp);     /* work, not held: keys and buttons let go */
void    RdcuHidRpClose(RDCUHID_RP *Rp);     /* work, not held, no other call of it running or to come */

/* The USB half for a minidriver (record 0036): its instance passes each report up whole to
   the HID class above it, reading none, taking no collection, setting no mode and giving no
   event. Its class table, RdcuHidPassClass, matches every HID interface; its attach reads the
   report descriptor whole and opens the interrupt pipe, which takes a transfer only while a
   read is asked */
extern const RDCUCL_CLASS RdcuHidPassClass;         /* rdcuhdco.c */

/* What the attach read, the instance's until its detach: the HID descriptor as the
   configuration holds it, the report descriptor, the device descriptor's idVendor, idProduct
   and bcdDevice. Any context */
typedef struct RdcuHidPassDescsS {
    const UCHAR    *Hid;
    ULONG           HidLen;
    const UCHAR    *Report;
    ULONG           ReportLen;
    USHORT          Vendor;
    USHORT          Product;
    USHORT          Version;
    USHORT          Pad;
} RDCUHID_PASS_DESCS;
void    RdcuHidPassDescs(RDCUCL_INST *Inst, RDCUHID_PASS_DESCS *Out);

/* One read asked, deferred or work, the lock not held: Done is given the next report, the
   instance's transfers split at the lengths of the descriptor's input reports as a report
   half's are (RdcuHidRpInput), the bytes the instance's until Done returns; from a transfer's
   completion (rdcuclle.h), or inside this call where a report of the last transfer is left; the
   lock not held; the read is ended before Done is called, so Done may ask the next. The pipe
   takes a transfer only while a read is asked and no report is left. RDCUCL_E_BUSY: a read is asked already; RDCUCL_E_REFUSED: the instance
   is detaching, or a transfer of it was kept; RDCUCL_E_PARAM: not an instance of
   RdcuHidPassClass, or no Done */
typedef void (*RDCUHID_PASS_DONE)(void *Ctx, const UCHAR *Data, ULONG Len);
RDCUCL_STATUS RdcuHidPassRead(RDCUCL_INST *Inst, RDCUHID_PASS_DONE Done, void *Ctx);

/* An output report sent, a feature report read or written, as the USB half sends the report
   half's (SET_REPORT and GET_REPORT to the interface): queued, deferred or work, the lock not
   held, and run by the instance's Work in order; Data is the report as the device's data stage
   carries it, its ID first where Id is not 0; Len its bytes, or a feature read's room. Done,
   on the instance's executor (work), the lock not held, with Status and, for a read, Got set;
   a request still queued at the detach is done RDCUCL_E_CANCELLED. RDCUCL_OK: queued, Done to
   come; RDCUCL_E_REFUSED: the instance is detaching; RDCUCL_E_PARAM: a request of no kind
   here, no Done, a length above 65,535, or not an instance of RdcuHidPassClass; no Done for
   either */
#define RDCUHID_PR_OUTPUT       1UL
#define RDCUHID_PR_FEATURE_GET  2UL
#define RDCUHID_PR_FEATURE_SET  3UL
typedef struct RdcuHidPassReqS {
    struct RdcuHidPassReqS *Next;       /* the core's while it is queued */
    ULONG           Kind;               /* RDCUHID_PR_* */
    UCHAR           Id;
    UCHAR           Pad[3];
    UCHAR          *Data;
    ULONG           Len;
    ULONG           Got;                /* set before Done: the bytes a feature read moved */
    RDCUCL_STATUS   Status;             /* set before Done */
    void          (*Done)(struct RdcuHidPassReqS *Req);
    void           *Ctx;                /* the caller's */
} RDCUHID_PASS_REQ;
RDCUCL_STATUS RdcuHidPassRequest(RDCUCL_INST *Inst, RDCUHID_PASS_REQ *Req);
/* The parser's (rdcuhdrp.c): every input report of a whole descriptor, for a report half's transfers */
int     HidInputReports(const UCHAR *Desc, ULONG Len, UCHAR *UsesIds, UCHAR *Ids, USHORT *Bits, int Max);

/* Report descriptor parser (rdcuhdrp.c) */
typedef struct _HID_FIELD {
    UCHAR   Valid;
    UCHAR   ReportId;
    UCHAR   Size;
    UCHAR   Signed;
    UCHAR   Relative;
    UCHAR   Count;
    USHORT  Offset;
    LONG    Min;
    LONG    Max;
} HID_FIELD;

#define HID_PTR_MOUSE       0       /* mouse or pointer collection */
#define HID_PTR_DIGITIZER   1       /* touch screen / pen: absolute, tip switch = left button */
#define HID_PTR_TOUCHPAD    2       /* touch pad without a mouse collection: finger motion is relative */
#define HID_PTR_PENPARTNER  3       /* the Wacom PenPartner (056A:0000) in its tablet mode: no descriptor (record 0010) */

#define HID_IN_REPORTS      16      /* the input reports a pointer's layout keeps the lengths of */
#define HID_TOUCH_SLOTS     10      /* contact slots of a multi-touch screen's report */
#define HID_DIGI_SLOTS      3       /* digitizer applications and reports the parser keeps apart (record 0005, section 10.9.7) */
typedef struct _HID_TOUCH_SLOT {
    HID_FIELD   Tip;
    HID_FIELD   Id;             /* Contact Identifier */
    HID_FIELD   X;
    HID_FIELD   Y;
    HID_FIELD   Confidence;
} HID_TOUCH_SLOT;

typedef struct _HID_MOUSE_LAYOUT {
    UCHAR       UsesIds;
    UCHAR       ReportId;
    USHORT      ReportBits;
    UCHAR       Kind;
    UCHAR       ButtonsFirst;   /* button number of the first bit of Buttons (1 = left) */
    UCHAR       Buttons2First;
    UCHAR       Pad;
    HID_FIELD   Buttons;
    HID_FIELD   Buttons2;       /* a second button field (e.g. buttons 4 and 5 after 1-3) */
    HID_FIELD   X;
    HID_FIELD   Y;
    HID_FIELD   Wheel;
    HID_FIELD   Pan;
    HID_FIELD   Tip;
    HID_FIELD   Barrel;
    HID_FIELD   Eraser;         /* a pen's eraser: with the barrel switch, the right button */
    HID_FIELD   InRange;        /* a pen in range: the pointer follows it before it touches (record 0010) */
    HID_FIELD   Barrel2;        /* a pen's secondary barrel switch: the middle button */
    HID_FIELD   Confidence;     /* a contact not confident (a palm) does not touch */
    UCHAR       Touch;          /* a touch screen: the pointer follows only a touch */
    UCHAR       Screen;         /* the descriptor has a touch screen or a pen, whichever pointer is read */
    UCHAR       NumSlots;       /* multi-touch: the slots of which the pointer follows one contact */
    UCHAR       DevModeValid;   /* the Device Mode feature of a Device Configuration collection */
    UCHAR       NIn;            /* input reports of the descriptor, for a transfer holding several */
    USHORT      DevModeBits;    /* bits of the Device Mode's whole feature report */
    USHORT      InBits[HID_IN_REPORTS];
    UCHAR       InId[HID_IN_REPORTS];
    HID_FIELD   DevMode;
    HID_FIELD   Count;          /* multi-touch: Contact Count */
    HID_TOUCH_SLOT Slot[HID_TOUCH_SLOTS];
} HID_MOUSE_LAYOUT;

/* keyboard report layout; the offsets that mark a field are stored plus one */
typedef struct _HID_KBD_LAYOUT {
    UCHAR       Found;
    UCHAR       UsesIds;
    UCHAR       ReportId;
    UCHAR       Arr;
    UCHAR       ArrSize;
    UCHAR       ArrCount;
    UCHAR       ArrMin;
    UCHAR       Bmp;
    UCHAR       BmpMin;
    UCHAR       BmpCount;
    UCHAR       LedValid;
    UCHAR       LedId;
    USHORT      ReportBits;
    USHORT      ArrOff;
    USHORT      BmpOff;
    USHORT      LedBits;
    USHORT      ModOff[8];
    USHORT      LedOff[3];
    LONG        ArrLogMin;
} HID_KBD_LAYOUT;

/* Windows Precision Touchpad (multi-touch) report layout and its Input Mode feature */
#define HID_PTP_FINGERS     5
typedef struct _HID_PTP_FINGER {
    HID_FIELD   Tip;
    HID_FIELD   Conf;
    HID_FIELD   Id;
    HID_FIELD   X;
    HID_FIELD   Y;
} HID_PTP_FINGER;

typedef struct _HID_PTP_LAYOUT {
    UCHAR       Valid;
    UCHAR       UsesIds;
    UCHAR       ReportId;
    UCHAR       NFingers;
    HID_PTP_FINGER F[HID_PTP_FINGERS];
    HID_FIELD   Count;          /* contact count */
    HID_FIELD   Button;         /* the pad's button (click pad) */
    UCHAR       ModeValid;      /* Input Mode feature found */
    UCHAR       ModeId;
    UCHAR       ModeSize;
    UCHAR       Pad;
    USHORT      ModeOff;
    USHORT      ModeBits;       /* bits of the whole feature report */
} HID_PTP_LAYOUT;

int     HidParsePtp(const UCHAR *Desc, ULONG Len, HID_PTP_LAYOUT *Out);
int     HidParseMouse(const UCHAR *Desc, ULONG Len, HID_MOUSE_LAYOUT *Out);
/* a second pointer of the same interface (a pen and a touch screen, in reports of their
   own); USB_OK when there is one (record 0005, section 10.9) */
int     HidParseMouse2(const UCHAR *Desc, ULONG Len, const HID_MOUSE_LAYOUT *First, HID_MOUSE_LAYOUT *Out);
int     HidParseKeyboard(const UCHAR *Desc, ULONG Len, HID_KBD_LAYOUT *Out);
BOOLEAN HidKbdToBoot(const HID_KBD_LAYOUT *L, const UCHAR *Rep, ULONG Len, UCHAR *Boot);
ULONG   HidKbdLedReport(const HID_KBD_LAYOUT *L, UCHAR HidLeds, UCHAR *Out, ULONG Max);
LONG    HidGetField(const UCHAR *Report, ULONG Len, const HID_FIELD *F, ULONG Index);

/* Precision touchpads and their gestures (rdcuhdtp.c, from WINUSB's ptp.c; design record
   0005, section 10): a touchpad is memory of its own, its instance's */
struct ptp;
int     ptp_is_touchpad(const UCHAR *rd, int n);
struct ptp *ptp_new(const UCHAR *rd, int n, int *err, RDCUCL_HOST *host);  /* err, unless NULL: set to RDCUCL_E_NOMEM with no memory,
                                                                           else left; host, the instance's */
void    ptp_free(struct ptp *p);
void    ptp_release(struct ptp *p);
int     ptp_feature(struct ptp *p, int which, UCHAR *buf, int max);
void    ptp_input(struct ptp *p, const UCHAR *r, ULONG len);
void    ptp_tick(struct ptp *p, ULONG now, RDCUCL_TOKEN tok);   /* the instance's lock held, which it lets go */
int     ptp_due(const struct ptp *p, ULONG *when);  /* the instance's lock held: a tap's click to end at *when */
void    ptp_set_buttons(struct ptp *p, int separate);
ULONG   HidMouseInBytes(const HID_MOUSE_LAYOUT *L, const UCHAR *Rep, ULONG Avail);
ULONG   HidMouseMaxInBytes(const HID_MOUSE_LAYOUT *L);
int     HidDevModeApply(const HID_MOUSE_LAYOUT *L, UCHAR *Buf, ULONG Len);
ULONG   HidDevModeLength(const HID_MOUSE_LAYOUT *L);
#define HID_DEVMODE_MAX     255     /* a Device Mode report's data bytes the core reads, as absptr (AP_REPORT_MAX) */

#endif
