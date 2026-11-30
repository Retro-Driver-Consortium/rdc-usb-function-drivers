/*
 * rdcuvdpc.h - the controls map (design record 0044, sections 6 and 18;
 * roadmap tasks 8.2, step 3, and 8.4): the processing unit controls the
 * video core serves, as the properties of PROPSETID_VIDCAP_VIDEOPROCAMP,
 * with each camera's range, step, default and modes read at the start
 * (rdcuvdpc.c).
 *
 * No header of any system: the property numbers, the flags and the range's
 * form are those of the Windows 98 DDK's KSMEDIA.H (3324-3349) and KS.H
 * (188-192, 228-232), of GAIN in the later kits (the XP DDK's
 * inc\wxp\ksmedia.h 3680, WDK 7.1's inc\api\ksmedia.h 4553), and of white
 * balance component and power line frequency in WDK 7.1's (4559-4560),
 * written here as numbers. The selectors are the core's (rdcuvdio.h,
 * WINUSB_VCTL_*).
 *
 * The values are the core's (RdcuVdControl): the map changes none of them,
 * white balance temperature and gain included, which the core masks to
 * 0..65535, but white balance component's, which it splits into its red
 * and blue. Which controls the core reads signed is task 8.3's question
 * (record 0044, section 18.6).
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUVDPC_H
#define RDCUVDPC_H

#include "rdcuvdio.h"
#include "rdcuclen.h"

/* KSPROPERTY_VIDEOPROCAMP_* numbers (KSMEDIA.H): brightness to gamma, white
   balance, and gain, white balance component and power line frequency,
   whose numbers the later kits add (record 0044, section 18.2; question
   1062). COLORENABLE (6) and BACKLIGHT_COMPENSATION (8) have no selector in
   the core and are not offered, nor are the digital multiplier and its
   limit (10, 11). */
#define UVDPC_PROP_BRIGHTNESS   0
#define UVDPC_PROP_CONTRAST     1
#define UVDPC_PROP_HUE          2
#define UVDPC_PROP_SATURATION   3
#define UVDPC_PROP_SHARPNESS    4
#define UVDPC_PROP_GAMMA        5
#define UVDPC_PROP_WHITEBALANCE 7
#define UVDPC_PROP_GAIN         9
#define UVDPC_PROP_WBCOMPONENT  12
#define UVDPC_PROP_POWERLINE    13

/* KSPROPERTY_VIDEOPROCAMP_FLAGS_* (KSMEDIA.H 3348-3349): AUTO where the
   camera has the control's automatic control, MANUAL where the control may
   be set. */
#define UVDPC_FLAGS_AUTO    0x0001UL
#define UVDPC_FLAGS_MANUAL  0x0002UL

#define UVDPC_ITEMS 10

typedef struct UVDPC_ITEM {
    ULONG Property;         /* UVDPC_PROP_* */
    ULONG Selector;         /* WINUSB_VCTL_*: the manual control */
    ULONG Auto;             /* its automatic control's selector, 0 when the item has none */
    ULONG Capabilities;     /* UVDPC_FLAGS_*: the modes a set may ask (question 1065) */
    ULONG Values;           /* 1, or 2 for white balance component: red, then blue */
    ULONG Step;             /* GET_RES: KSPROPERTY_STEPPING_LONG's SteppingDelta; red's for component */
    LONG  Min;              /* GET_MIN */
    LONG  Max;              /* GET_MAX */
    LONG  Default;          /* GET_DEF */
    ULONG Step2;            /* blue's, for white balance component; 0 otherwise */
    LONG  Min2;
    LONG  Max2;
    LONG  Default2;
} UVDPC_ITEM;

typedef struct UVDPC_MAP {
    ULONG Id;               /* 0: the core's instance is the camera */
    ULONG Count;            /* the controls this camera has, in the table's order */
    UVDPC_ITEM Item[UVDPC_ITEMS];
} UVDPC_MAP;

/* What a get answers, the parts of KSPROPERTY_VIDEOPROCAMP_S after its
   KSPROPERTY (KSMEDIA.H 3341-3346), and KSPROPERTY_VIDEOPROCAMP_S2's
   Value2 (WDK 7.1 4584-4590): for white balance component Value is red
   and Value2 blue, the order Windows' documentation of the property gives
   (question 1067); 0 for the others. */
typedef struct UVDPC_VALUE {
    LONG  Value;
    ULONG Flags;
    ULONG Capabilities;
    LONG  Value2;
} UVDPC_VALUE;

/* At the start, and only then, on the front end's own thread, which may
   wait: for each of the ten whose manual selector the camera names
   (Controls, bit n = selector n), read its range, step, default and
   GET_INFO through the core's control call on the core's instance Inst,
   then its automatic control where the camera names one. A control the
   camera names but whose read fails is left out, and with it its automatic
   control; an automatic control whose read fails is not the item's. Count
   is how many are in. Context: as RdcuVdControl, control transfers that
   each wait up to their timeout. */
void UvdPcInit(UVDPC_MAP *Map, RDCUCL_INST *Inst, ULONG Controls);

/* The control of a property, or NULL when it is not one of the camera's. */
const UVDPC_ITEM *UvdPcFind(const UVDPC_MAP *Map, ULONG Property);

/* The camera's current value through the core's control call (GET_CUR),
   red and blue for white balance component; the item's capabilities; the
   flags AUTO when its automatic control reads other than 0, else MANUAL.
   RDCUCL_OK or the core's status, and a failed read leaves Out as it was.
   Context: as RdcuVdControl. */
RDCUCL_STATUS UvdPcGet(const UVDPC_MAP *Map, RDCUCL_INST *Inst, ULONG Property,
                       UVDPC_VALUE *Out);

/* A set through the core's control call (SET_CUR; question 1063): AUTO
   alone sets the automatic control to 1 and sends no value; 0 or MANUAL
   alone send the value (Value red and Value2 blue, each 0 to 65535, for
   white balance component), the core turning the automatic control off
   where it is on. Both flags, another flag, a mode the item's capabilities
   lack, a component out of its range, or a property the camera has not, are
   refused without a call. RDCUCL_OK or the core's status. Context: as
   RdcuVdControl. */
RDCUCL_STATUS UvdPcSet(const UVDPC_MAP *Map, RDCUCL_INST *Inst, ULONG Property,
                       LONG Value, LONG Value2, ULONG Flags);

#endif
