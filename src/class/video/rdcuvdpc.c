/*
 * rdcuvdpc.c - the controls map (design record 0044, sections 6 and 18;
 * rdcuvdpc.h). Pure: no header of any system, no allocation, no lock; the
 * one call made is the core's control call, which waits (RdcuVdControl).
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuvdco.h"
#include "rdcuvdpc.h"

typedef struct UVDPC_ENTRY {
    ULONG Property;
    ULONG Selector;
    ULONG Auto;
} UVDPC_ENTRY;

/* The ten, in the order of record 0044, section 18.2's table: the property
   number the kit gives each, the processing unit selector the core serves
   it by, and its automatic control's selector, 0 for none. */
static const UVDPC_ENTRY Entries[UVDPC_ITEMS] = {
    { UVDPC_PROP_BRIGHTNESS,   WINUSB_VCTL_BRIGHTNESS, 0 },
    { UVDPC_PROP_CONTRAST,     WINUSB_VCTL_CONTRAST,   WINUSB_VCTL_CONTRAST_AUTO },
    { UVDPC_PROP_HUE,          WINUSB_VCTL_HUE,        WINUSB_VCTL_HUE_AUTO },
    { UVDPC_PROP_SATURATION,   WINUSB_VCTL_SATURATION, 0 },
    { UVDPC_PROP_SHARPNESS,    WINUSB_VCTL_SHARPNESS,  0 },
    { UVDPC_PROP_GAMMA,        WINUSB_VCTL_GAMMA,      0 },
    { UVDPC_PROP_WHITEBALANCE, WINUSB_VCTL_WB_TEMP,    WINUSB_VCTL_WB_TEMP_AUTO },
    { UVDPC_PROP_GAIN,         WINUSB_VCTL_GAIN,       0 },
    { UVDPC_PROP_WBCOMPONENT,  WINUSB_VCTL_WB_COMP,    WINUSB_VCTL_WB_COMP_AUTO },
    { UVDPC_PROP_POWERLINE,    WINUSB_VCTL_POWERLINE,  0 }
};

/* A control read's structure cleared: the core fills only what a GET it
   made answered, so a field of a refused GET would otherwise be whatever
   the caller's structure held. */
static void ClearControl(WINUSB_VID_CONTROL *C)
{
    C->Id = 0;
    C->Selector = 0;
    C->Set = 0;
    C->Value = 0;
    C->Min = 0;
    C->Max = 0;
    C->Def = 0;
    C->Res = 0;
    C->Info = 0;
}

/* Whether a control may be set by its GET_INFO (UVC 1.5, Table 4-3, D1): a
   GET_INFO not read says nothing, and the control is taken as settable, as
   before GET_INFO was asked (question 1065). */
static int Settable(ULONG Info)
{
    return !(Info & WINUSB_VCTL_INFO_READ) || (Info & WINUSB_VCTL_INFO_SET) != 0;
}

/* White balance component's one value from the core, blue in bits 0-15 and
   red in 16-31 (rdcuvdio.h), split into red and blue. */
static LONG RedOf(LONG V)  { return (LONG)(((ULONG)V >> 16) & 0xFFFFUL); }
static LONG BlueOf(LONG V) { return (LONG)((ULONG)V & 0xFFFFUL); }

void UvdPcInit(UVDPC_MAP *Map, RDCUCL_INST *Inst, ULONG Controls)
{
    WINUSB_VID_CONTROL C;
    ULONG i;

    Map->Id = 0;                        /* the core's instance is the camera: no id of a list */
    Map->Count = 0;
    for (i = 0; i < UVDPC_ITEMS; i++) {
        ULONG Selector = Entries[i].Selector, Auto = Entries[i].Auto;
        UVDPC_ITEM *Item;
        if (Selector >= 32 || !(Controls & (1UL << Selector)))
            continue;
        ClearControl(&C);
        C.Selector = Selector;
        C.Set = 0;
        if (RdcuVdControl(Inst, &C) != RDCUCL_OK)
            continue;                   /* the camera answered no range for it */
        Item = &Map->Item[Map->Count++];
        Item->Property = Entries[i].Property;
        Item->Selector = Selector;
        Item->Auto = 0;
        Item->Capabilities = Settable(C.Info) ? UVDPC_FLAGS_MANUAL : 0;
        if (Selector == WINUSB_VCTL_WB_COMP) {
            Item->Values = 2;
            Item->Step = (ULONG)RedOf(C.Res);
            Item->Min = RedOf(C.Min);
            Item->Max = RedOf(C.Max);
            Item->Default = RedOf(C.Def);
            Item->Step2 = (ULONG)BlueOf(C.Res);
            Item->Min2 = BlueOf(C.Min);
            Item->Max2 = BlueOf(C.Max);
            Item->Default2 = BlueOf(C.Def);
        } else {
            Item->Values = 1;
            Item->Step = (ULONG)C.Res;
            Item->Min = C.Min;
            Item->Max = C.Max;
            Item->Default = C.Def;
            Item->Step2 = 0;
            Item->Min2 = 0;
            Item->Max2 = 0;
            Item->Default2 = 0;
        }
        if (Auto == 0 || Auto >= 32 || !(Controls & (1UL << Auto)))
            continue;
        ClearControl(&C);
        C.Selector = Auto;
        C.Set = 0;
        if (RdcuVdControl(Inst, &C) != RDCUCL_OK)
            continue;                   /* offered manual alone */
        Item->Auto = Auto;
        if (Settable(C.Info))
            Item->Capabilities |= UVDPC_FLAGS_AUTO;
    }
}

const UVDPC_ITEM *UvdPcFind(const UVDPC_MAP *Map, ULONG Property)
{
    ULONG i;
    for (i = 0; i < Map->Count; i++) {
        if (Map->Item[i].Property == Property)
            return &Map->Item[i];
    }
    return NULL;
}

/* The core's control call for one selector of the map's items. */
static RDCUCL_STATUS CallCore(RDCUCL_INST *Inst, ULONG Selector, int Set, LONG Value, LONG *Read)
{
    WINUSB_VID_CONTROL C;
    RDCUCL_STATUS r;

    ClearControl(&C);
    C.Selector = Selector;
    C.Set = (ULONG)Set;
    C.Value = Value;
    r = RdcuVdControl(Inst, &C);
    if (r == RDCUCL_OK && Read != NULL)
        *Read = C.Value;
    return r;
}

RDCUCL_STATUS UvdPcGet(const UVDPC_MAP *Map, RDCUCL_INST *Inst, ULONG Property, UVDPC_VALUE *Out)
{
    const UVDPC_ITEM *Item = UvdPcFind(Map, Property);
    LONG Value = 0, On = 0;
    RDCUCL_STATUS r;

    if (Item == NULL) return RDCUCL_E_PARAM;     /* the camera has it not */
    r = CallCore(Inst, Item->Selector, 0, 0, &Value);
    if (r != RDCUCL_OK)
        return r;
    if (Item->Auto != 0) {
        r = CallCore(Inst, Item->Auto, 0, 0, &On);
        if (r != RDCUCL_OK)
            return r;
    }
    if (Item->Values == 2) {
        Out->Value = RedOf(Value);
        Out->Value2 = BlueOf(Value);
    } else {
        Out->Value = Value;
        Out->Value2 = 0;
    }
    Out->Flags = On != 0 ? UVDPC_FLAGS_AUTO : UVDPC_FLAGS_MANUAL;
    Out->Capabilities = Item->Capabilities;
    return RDCUCL_OK;
}

RDCUCL_STATUS UvdPcSet(const UVDPC_MAP *Map, RDCUCL_INST *Inst, ULONG Property, LONG Value, LONG Value2,
                       ULONG Flags)
{
    const UVDPC_ITEM *Item = UvdPcFind(Map, Property);

    if (Item == NULL) return RDCUCL_E_PARAM;     /* not one of the map's */
    if (Flags == UVDPC_FLAGS_AUTO) {
        if (!(Item->Capabilities & UVDPC_FLAGS_AUTO) || Item->Auto == 0)
            return RDCUCL_E_PARAM;               /* the camera has no automatic mode of it */
        return CallCore(Inst, Item->Auto, 1, 1, NULL);
    }
    if (Flags != 0 && Flags != UVDPC_FLAGS_MANUAL)
        return RDCUCL_E_PARAM;                   /* both flags, or one not offered */
    if (!(Item->Capabilities & UVDPC_FLAGS_MANUAL))
        return RDCUCL_E_PARAM;                   /* the camera says it cannot be set */
    if (Item->Values == 2) {
        if (Value < 0 || Value > 0xFFFFL || Value2 < 0 || Value2 > 0xFFFFL)
            return RDCUCL_E_PARAM;               /* each component is two bytes */
        Value = (LONG)(((ULONG)Value << 16) | (ULONG)Value2);
    }
    return CallCore(Inst, Item->Selector, 1, Value, NULL);
}
