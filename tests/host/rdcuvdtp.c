/*
 * rdcuvdtp.c - host test of the video controls map (src/class/video/rdcuvdpc.c;
 * design record 0044, sections 6 and 18; roadmap tasks 8.2 and 8.4). No
 * controller, no camera, no system: the core is a fake RdcuVdControl, on the
 * instance a map is given, answering the cameras scripted here.
 *
 * What it holds the map to:
 *   table    the ten properties with their selectors, only those the camera
 *            names, in the record's order; the camera's instance on every call;
 *   read     each item's step, range and default from the core's reads, red
 *            and blue apart for white balance component;
 *   failure  a control whose read fails left out, so its property is not
 *            offered; a failed get leaves the caller's answer as it was;
 *   auto     an automatic control the item's only when the camera names it
 *            and its read succeeds; the capabilities from GET_INFO's D1, a
 *            GET_INFO not read taken as settable;
 *   get      the value through the core, the flags from the automatic
 *            control, the item's capabilities;
 *   set      AUTO alone to the automatic control, 1, no value; 0 and MANUAL
 *            the value to the manual control; both flags, an unknown flag, a
 *            mode the item lacks, a component out of range and a property the
 *            camera has not refused with no call;
 *   maps     two cameras' maps separate, a map reused;
 *   raw      the core's values kept as they come, signed or unsigned.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include "rdcuvdco.h"
#include "rdcuvdpc.h"

static int Checks, Fails;
#define CHECK(c, what) do { Checks++; if (!(c)) { Fails++; printf("FAIL: %s (line %d)\n", what, __LINE__); } } while (0)

typedef struct CAMCTL {
    LONG  Value, Min, Max, Def, Res;
    ULONG Info;
    int   FailRead, FailSet;
} CAMCTL;

typedef struct CAM {
    ULONG  Id;
    ULONG  Controls;            /* bit n = selector n the camera names */
    CAMCTL Ctl[32];
} CAM;

static CAM Cams[2];
static int NCams;
static int Calls, Reads, Sets, BadId, BadSel, BadWrite, BadRange;
static const CAM *LastCam;
static ULONG LastSelector;
static int LastSet;
static LONG LastValue;

static UVDPC_MAP Map, Map2;
static UVDPC_VALUE Value;

static void Reset(void)
{
    memset(Cams, 0, sizeof(Cams));
    NCams = 0;
    Calls = Reads = Sets = 0;
    BadId = BadSel = BadWrite = BadRange = 0;
    LastCam = NULL; LastSelector = 0; LastSet = -1; LastValue = 0;
}

/* A camera whose every control has values of its own: selector n's range is
   -1000 + n to 1000 + n, its default 10 + n and its step 1 + n; GET_INFO not
   read (Info 0). */
static void Camera(int n, ULONG Id)
{
    CAM *C = &Cams[n];
    int s;
    memset(C, 0, sizeof(*C));
    C->Id = Id;
    for (s = 0; s < 32; s++) {
        C->Ctl[s].Value = 100 + s;
        C->Ctl[s].Min = -1000 + s;
        C->Ctl[s].Max = 1000 + s;
        C->Ctl[s].Def = 10 + s;
        C->Ctl[s].Res = 1 + s;
    }
    if (NCams < n + 1) NCams = n + 1;
}

/* Every manual selector of the ten: 2 to 10 and white balance component
   (0x0C); no automatic control. */
static void AllControls(CAM *C)
{
    C->Controls = 0x000017FCUL;
}

/* The four automatic controls besides. */
#define AUTOS ((1UL << WINUSB_VCTL_HUE_AUTO) | (1UL << WINUSB_VCTL_WB_TEMP_AUTO) | \
               (1UL << WINUSB_VCTL_WB_COMP_AUTO) | (1UL << WINUSB_VCTL_CONTRAST_AUTO))

/* The camera's instance the map is given: the core's instance is the camera. */
#define I0 ((RDCUCL_INST *)&Cams[0])
#define I1 ((RDCUCL_INST *)&Cams[1])

RDCUCL_STATUS RdcuVdControl(RDCUCL_INST *Inst, WINUSB_VID_CONTROL *Ctl)
{
    CAM *C = (CAM *)Inst;
    CAMCTL *K;

    if (C < &Cams[0] || C > &Cams[1]) { Calls++; BadId++; return RDCUCL_E_GONE; }     /* not a camera of the test's */
    Calls++;
    LastCam = C; LastSelector = Ctl->Selector;
    LastSet = (int)Ctl->Set; LastValue = Ctl->Value;
    if (Ctl->Selector >= 32) { BadRange++; return RDCUCL_E_PARAM; }
    K = &C->Ctl[Ctl->Selector];
    if (Ctl->Set) {
        Sets++;
        if (K->FailSet) return RDCUCL_E_STALL;
        if (!(C->Controls & (1UL << Ctl->Selector))) { BadWrite++; return RDCUCL_E_STALL; }
        K->Value = Ctl->Value;
        Ctl->Value = K->Value;
        Ctl->Min = K->Min; Ctl->Max = K->Max; Ctl->Def = K->Def; Ctl->Res = K->Res; Ctl->Info = K->Info;
        return RDCUCL_OK;
    }
    Reads++;
    if (!(C->Controls & (1UL << Ctl->Selector))) { BadSel++; return RDCUCL_E_STALL; }
    if (K->FailRead) {
        /* a refused GET leaves the structure's fields as a hostile core
           might, so a map that kept the item would keep this */
        Ctl->Value = 0x7FFFFFFFL;
        Ctl->Min = 0x7FFFFFFFL;
        Ctl->Max = 0x7FFFFFFFL;
        Ctl->Def = 0x7FFFFFFFL;
        Ctl->Res = -1;
        Ctl->Info = 0x1FFUL;
        return RDCUCL_E_STALL;
    }
    Ctl->Value = K->Value;
    Ctl->Min = K->Min; Ctl->Max = K->Max; Ctl->Def = K->Def; Ctl->Res = K->Res; Ctl->Info = K->Info;
    return RDCUCL_OK;
}

static const ULONG Props[UVDPC_ITEMS] = {
    UVDPC_PROP_BRIGHTNESS, UVDPC_PROP_CONTRAST, UVDPC_PROP_HUE, UVDPC_PROP_SATURATION,
    UVDPC_PROP_SHARPNESS, UVDPC_PROP_GAMMA, UVDPC_PROP_WHITEBALANCE, UVDPC_PROP_GAIN,
    UVDPC_PROP_WBCOMPONENT, UVDPC_PROP_POWERLINE
};
static const ULONG Sels[UVDPC_ITEMS] = {
    WINUSB_VCTL_BRIGHTNESS, WINUSB_VCTL_CONTRAST, WINUSB_VCTL_HUE, WINUSB_VCTL_SATURATION,
    WINUSB_VCTL_SHARPNESS, WINUSB_VCTL_GAMMA, WINUSB_VCTL_WB_TEMP, WINUSB_VCTL_GAIN,
    WINUSB_VCTL_WB_COMP, WINUSB_VCTL_POWERLINE
};

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuvdtpBody)
{
    ULONG i;
    int n;
    const UVDPC_ITEM *It;
    CAMCTL *K;

    /* the ten, every one of them */
    Reset();
    Camera(0, 0x1234);
    AllControls(&Cams[0]);
    UvdPcInit(&Map, I0, Cams[0].Controls);
    CHECK(Map.Id == 0UL, "the map keeps no id of a list: the instance is the camera");
    CHECK(Map.Count == (ULONG)UVDPC_ITEMS, "ten controls");
    CHECK(Calls == UVDPC_ITEMS && Reads == UVDPC_ITEMS && Sets == 0, "one read for each, no write");
    CHECK(BadId == 0 && BadSel == 0 && BadWrite == 0 && BadRange == 0, "no call but the camera's ten");
    CHECK(LastCam == &Cams[0] && LastSet == 0, "every read is on the camera's instance and no set");
    for (i = 0; i < UVDPC_ITEMS; i++) {
        K = &Cams[0].Ctl[Sels[i]];
        CHECK(Map.Item[i].Property == Props[i], "the record's order");
        CHECK(Map.Item[i].Selector == Sels[i], "the property's processing unit selector");
        CHECK(Map.Item[i].Auto == 0 && Map.Item[i].Capabilities == UVDPC_FLAGS_MANUAL,
              "no automatic control named: manual alone");
        if (Sels[i] == WINUSB_VCTL_WB_COMP) continue;
        CHECK(Map.Item[i].Values == 1, "one value");
        CHECK(Map.Item[i].Step == (ULONG)K->Res, "the step from GET_RES");
        CHECK(Map.Item[i].Min == K->Min && Map.Item[i].Max == K->Max, "the range from GET_MIN and GET_MAX");
        CHECK(Map.Item[i].Default == K->Def, "the default from GET_DEF");
    }
    CHECK(UvdPcFind(&Map, 6) == NULL, "color enable is not offered");
    CHECK(UvdPcFind(&Map, 8) == NULL, "backlight compensation is not offered");
    CHECK(UvdPcFind(&Map, 10) == NULL && UvdPcFind(&Map, 11) == NULL, "the digital multiplier is not offered");
    CHECK(UvdPcFind(&Map, 0x0B) == NULL, "a property not in the table is not offered");

    /* only the controls the camera names, power line frequency among them */
    Reset();
    Camera(0, 0x2222);
    Cams[0].Controls = (1UL << WINUSB_VCTL_BRIGHTNESS) | (1UL << WINUSB_VCTL_GAIN) |
                       (1UL << WINUSB_VCTL_POWERLINE);
    UvdPcInit(&Map, I0, Cams[0].Controls);
    CHECK(Map.Count == 3UL, "three of the ten controls");
    CHECK(Map.Item[0].Property == UVDPC_PROP_BRIGHTNESS && Map.Item[1].Property == UVDPC_PROP_GAIN &&
          Map.Item[2].Property == UVDPC_PROP_POWERLINE, "brightness, gain and power line, in the table's order");
    CHECK(Calls == 3 && BadSel == 0, "each read once");
    CHECK(UvdPcFind(&Map, UVDPC_PROP_WHITEBALANCE) == NULL, "a control the camera has not is left out");

    /* a camera with none of them; an automatic control without its manual one */
    Reset();
    Camera(0, 0x3333);
    UvdPcInit(&Map, I0, Cams[0].Controls);
    CHECK(Map.Count == 0UL && Calls == 0, "no control, no call");
    Cams[0].Controls = AUTOS;
    UvdPcInit(&Map, I0, Cams[0].Controls);
    CHECK(Map.Count == 0UL && Calls == 0, "an automatic control alone is not offered");

    /* a control whose read fails is left out, its automatic control with it */
    Reset();
    Camera(0, 0x4444);
    AllControls(&Cams[0]);
    Cams[0].Controls |= AUTOS;
    Cams[0].Ctl[WINUSB_VCTL_CONTRAST].FailRead = 1;
    UvdPcInit(&Map, I0, Cams[0].Controls);
    CHECK(Map.Count == 9UL, "nine controls when one read fails");
    CHECK(UvdPcFind(&Map, UVDPC_PROP_CONTRAST) == NULL, "the refused control is not offered");
    CHECK(UvdPcFind(&Map, UVDPC_PROP_BRIGHTNESS) != NULL, "the others are");
    CHECK(Calls == 13 && BadSel == 0, "each read once, contrast's automatic control not read");
    Value.Value = 9; Value.Flags = 9UL; Value.Capabilities = 9UL; Value.Value2 = 9;
    n = Calls;
    CHECK(UvdPcGet(&Map, I0, UVDPC_PROP_CONTRAST, &Value) == RDCUCL_E_PARAM, "a get of it is refused");
    CHECK(UvdPcSet(&Map, I0, UVDPC_PROP_CONTRAST, 1, 0, UVDPC_FLAGS_MANUAL) == RDCUCL_E_PARAM, "a set of it is refused");
    CHECK(UvdPcSet(&Map, I0, UVDPC_PROP_CONTRAST, 1, 0, UVDPC_FLAGS_AUTO) == RDCUCL_E_PARAM, "an automatic set of it too");
    CHECK(Calls == n && Value.Value == 9 && Value.Flags == 9UL && Value.Capabilities == 9UL && Value.Value2 == 9,
          "with no call and the answer left as it was");

    /* the automatic controls: the item's when named and read; the capabilities from GET_INFO */
    Reset();
    Camera(0, 0x4545);
    AllControls(&Cams[0]);
    Cams[0].Controls |= AUTOS;
    Cams[0].Ctl[WINUSB_VCTL_WB_COMP_AUTO].FailRead = 1;
    Cams[0].Ctl[WINUSB_VCTL_HUE].Info = WINUSB_VCTL_INFO_READ | 0x01UL;            /* get only */
    Cams[0].Ctl[WINUSB_VCTL_HUE_AUTO].Info = WINUSB_VCTL_INFO_READ | 0x03UL;
    Cams[0].Ctl[WINUSB_VCTL_WB_TEMP].Info = WINUSB_VCTL_INFO_READ | 0x0FUL;
    Cams[0].Ctl[WINUSB_VCTL_WB_TEMP_AUTO].Info = WINUSB_VCTL_INFO_READ | 0x01UL;   /* auto read-only */
    Cams[0].Ctl[WINUSB_VCTL_CONTRAST].Info = 0x03UL;                                /* no read bit: not read */
    UvdPcInit(&Map, I0, Cams[0].Controls);
    CHECK(Map.Count == 10UL && Calls == 14, "the ten and their four automatic controls read");
    It = UvdPcFind(&Map, UVDPC_PROP_CONTRAST);
    CHECK(It != NULL && It->Auto == WINUSB_VCTL_CONTRAST_AUTO &&
          It->Capabilities == (UVDPC_FLAGS_AUTO | UVDPC_FLAGS_MANUAL), "contrast: both modes, GET_INFO not read");
    It = UvdPcFind(&Map, UVDPC_PROP_HUE);
    CHECK(It != NULL && It->Auto == WINUSB_VCTL_HUE_AUTO && It->Capabilities == UVDPC_FLAGS_AUTO,
          "hue: its GET_INFO without D1, automatic alone");
    It = UvdPcFind(&Map, UVDPC_PROP_WHITEBALANCE);
    CHECK(It != NULL && It->Auto == WINUSB_VCTL_WB_TEMP_AUTO && It->Capabilities == UVDPC_FLAGS_MANUAL,
          "white balance: its automatic control cannot be set, manual alone");
    It = UvdPcFind(&Map, UVDPC_PROP_WBCOMPONENT);
    CHECK(It != NULL && It->Auto == 0 && It->Capabilities == UVDPC_FLAGS_MANUAL,
          "component: its automatic control's read refused, not the item's");
    It = UvdPcFind(&Map, UVDPC_PROP_GAIN);
    CHECK(It != NULL && It->Auto == 0, "gain has no automatic control");

    /* get: the value, the flags from the automatic control, the capabilities */
    Cams[0].Ctl[WINUSB_VCTL_CONTRAST].Value = 77;
    Cams[0].Ctl[WINUSB_VCTL_CONTRAST_AUTO].Value = 1;
    memset(&Value, 0, sizeof(Value));
    n = Calls;
    CHECK(UvdPcGet(&Map, I0, UVDPC_PROP_CONTRAST, &Value) == RDCUCL_OK && Value.Value == 77 &&
          Value.Flags == UVDPC_FLAGS_AUTO && Value.Capabilities == (UVDPC_FLAGS_AUTO | UVDPC_FLAGS_MANUAL) &&
          Value.Value2 == 0, "a get with automatic mode on");
    CHECK(Calls == n + 2 && LastSelector == (ULONG)WINUSB_VCTL_CONTRAST_AUTO && LastSet == 0,
          "the value and the automatic control read");
    Cams[0].Ctl[WINUSB_VCTL_CONTRAST_AUTO].Value = 0;
    CHECK(UvdPcGet(&Map, I0, UVDPC_PROP_CONTRAST, &Value) == RDCUCL_OK && Value.Flags == UVDPC_FLAGS_MANUAL,
          "a get with automatic mode off");
    Cams[0].Ctl[WINUSB_VCTL_CONTRAST_AUTO].FailRead = 1;
    Value.Value = 5; Value.Flags = 5UL;
    CHECK(UvdPcGet(&Map, I0, UVDPC_PROP_CONTRAST, &Value) == RDCUCL_E_STALL && Value.Value == 5 && Value.Flags == 5UL,
          "a refused read of the automatic control refuses the get, the answer left");
    Cams[0].Ctl[WINUSB_VCTL_CONTRAST_AUTO].FailRead = 0;

    /* set: AUTO to the automatic control, MANUAL to the value */
    n = Calls;
    CHECK(UvdPcSet(&Map, I0, UVDPC_PROP_CONTRAST, 99, 0, UVDPC_FLAGS_AUTO) == RDCUCL_OK &&
          LastSelector == (ULONG)WINUSB_VCTL_CONTRAST_AUTO && LastSet == 1 && LastValue == 1 && Calls == n + 1 &&
          Cams[0].Ctl[WINUSB_VCTL_CONTRAST].Value == 77, "AUTO sets the automatic control to 1, no value sent");
    CHECK(UvdPcSet(&Map, I0, UVDPC_PROP_CONTRAST, 33, 0, UVDPC_FLAGS_MANUAL) == RDCUCL_OK &&
          LastSelector == (ULONG)WINUSB_VCTL_CONTRAST && LastSet == 1 && LastValue == 33, "MANUAL sends the value");
    n = Calls;
    CHECK(UvdPcSet(&Map, I0, UVDPC_PROP_HUE, 1, 0, UVDPC_FLAGS_MANUAL) == RDCUCL_E_PARAM, "a mode the item lacks is refused");
    CHECK(UvdPcSet(&Map, I0, UVDPC_PROP_WHITEBALANCE, 1, 0, UVDPC_FLAGS_AUTO) == RDCUCL_E_PARAM,
          "an automatic control that cannot be set is refused");
    CHECK(UvdPcSet(&Map, I0, UVDPC_PROP_GAIN, 1, 0, UVDPC_FLAGS_AUTO) == RDCUCL_E_PARAM, "AUTO with no automatic control is refused");
    CHECK(UvdPcSet(&Map, I0, UVDPC_PROP_CONTRAST, 5, 0, UVDPC_FLAGS_AUTO | UVDPC_FLAGS_MANUAL) == RDCUCL_E_PARAM,
          "AUTO with MANUAL is refused");
    CHECK(UvdPcSet(&Map, I0, UVDPC_PROP_CONTRAST, 5, 0, 0x0004UL) == RDCUCL_E_PARAM, "an unknown flag is refused");
    CHECK(Calls == n, "a refused set makes no call");
    CHECK(UvdPcSet(&Map, I0, UVDPC_PROP_HUE, 1, 0, UVDPC_FLAGS_AUTO) == RDCUCL_OK &&
          LastSelector == (ULONG)WINUSB_VCTL_HUE_AUTO, "hue's automatic mode set");

    /* white balance component: red and blue */
    Reset();
    Camera(0, 0x4646);
    Cams[0].Controls = (1UL << WINUSB_VCTL_WB_COMP) | (1UL << WINUSB_VCTL_WB_COMP_AUTO);
    K = &Cams[0].Ctl[WINUSB_VCTL_WB_COMP];
    K->Value = (LONG)0x0BBB0AAAUL; K->Min = (LONG)0x00030002UL; K->Max = (LONG)0x0FFF0EEEUL;
    K->Def = (LONG)0x07000600UL; K->Res = (LONG)0x00050004UL;
    UvdPcInit(&Map, I0, Cams[0].Controls);
    It = UvdPcFind(&Map, UVDPC_PROP_WBCOMPONENT);
    CHECK(It != NULL && It->Values == 2 && It->Auto == WINUSB_VCTL_WB_COMP_AUTO, "component: two values, its automatic control");
    CHECK(It != NULL && It->Min == 3 && It->Max == 0x0FFF && It->Default == 0x0700 && It->Step == 5,
          "component: red's range, default and step (bits 16-31)");
    CHECK(It != NULL && It->Min2 == 2 && It->Max2 == 0x0EEE && It->Default2 == 0x0600 && It->Step2 == 4,
          "component: blue's (bits 0-15)");
    memset(&Value, 0, sizeof(Value));
    CHECK(UvdPcGet(&Map, I0, UVDPC_PROP_WBCOMPONENT, &Value) == RDCUCL_OK && Value.Value == 0x0BBB &&
          Value.Value2 == 0x0AAA, "component: a get answers red, then blue");
    CHECK(UvdPcSet(&Map, I0, UVDPC_PROP_WBCOMPONENT, 0x0123, 0x0456, UVDPC_FLAGS_MANUAL) == RDCUCL_OK &&
          (ULONG)K->Value == 0x01230456UL, "component: a set sends blue low and red high");
    n = Calls;
    CHECK(UvdPcSet(&Map, I0, UVDPC_PROP_WBCOMPONENT, 0x10000L, 1, UVDPC_FLAGS_MANUAL) == RDCUCL_E_PARAM &&
          UvdPcSet(&Map, I0, UVDPC_PROP_WBCOMPONENT, 1, -1, UVDPC_FLAGS_MANUAL) == RDCUCL_E_PARAM && Calls == n,
          "component: a value outside 0 to 65535 refused with no call");
    CHECK(UvdPcSet(&Map, I0, UVDPC_PROP_WBCOMPONENT, 0, 0, UVDPC_FLAGS_AUTO) == RDCUCL_OK &&
          Cams[0].Ctl[WINUSB_VCTL_WB_COMP_AUTO].Value == 1, "component: its automatic mode set");

    /* power line frequency: the camera's value, manual */
    Reset();
    Camera(0, 0x4747);
    Cams[0].Controls = 1UL << WINUSB_VCTL_POWERLINE;
    Cams[0].Ctl[WINUSB_VCTL_POWERLINE].Value = 3;
    Cams[0].Ctl[WINUSB_VCTL_POWERLINE].Min = 0;
    Cams[0].Ctl[WINUSB_VCTL_POWERLINE].Max = 3;
    UvdPcInit(&Map, I0, Cams[0].Controls);
    It = UvdPcFind(&Map, UVDPC_PROP_POWERLINE);
    CHECK(It != NULL && It->Min == 0 && It->Max == 3 && It->Capabilities == UVDPC_FLAGS_MANUAL, "power line: 0 to 3, manual");
    memset(&Value, 0, sizeof(Value));
    CHECK(UvdPcGet(&Map, I0, UVDPC_PROP_POWERLINE, &Value) == RDCUCL_OK && Value.Value == 3 &&
          Value.Flags == UVDPC_FLAGS_MANUAL, "power line: the camera's value, its auto value as a value");
    CHECK(UvdPcSet(&Map, I0, UVDPC_PROP_POWERLINE, 1, 0, UVDPC_FLAGS_MANUAL) == RDCUCL_OK &&
          Cams[0].Ctl[WINUSB_VCTL_POWERLINE].Value == 1, "power line: 50 Hz set");
    CHECK(UvdPcSet(&Map, I0, UVDPC_PROP_POWERLINE, 3, 0, UVDPC_FLAGS_AUTO) == RDCUCL_E_PARAM, "power line: no AUTO flag");

    /* get: the core's value, manual only; a refused get leaves the answer */
    Reset();
    Camera(0, 0x5555);
    AllControls(&Cams[0]);
    UvdPcInit(&Map, I0, Cams[0].Controls);
    Cams[0].Ctl[WINUSB_VCTL_HUE].Value = -12345;
    Value.Value = 0; Value.Flags = 0; Value.Capabilities = 0; Value.Value2 = 7;
    CHECK(UvdPcGet(&Map, I0, UVDPC_PROP_HUE, &Value) == RDCUCL_OK, "a get answers");
    CHECK(Value.Value == -12345 && Value.Value2 == 0, "the camera's current value");
    CHECK(Value.Flags == UVDPC_FLAGS_MANUAL, "flags manual");
    CHECK(Value.Capabilities == UVDPC_FLAGS_MANUAL, "capabilities manual");
    CHECK(LastCam == &Cams[0] && LastSelector == (ULONG)WINUSB_VCTL_HUE && LastSet == 0,
          "the get was the core's read of the control");
    Cams[0].Ctl[WINUSB_VCTL_HUE].FailRead = 1;
    Value.Value = 7; Value.Flags = 7UL; Value.Capabilities = 7UL;
    CHECK(UvdPcGet(&Map, I0, UVDPC_PROP_HUE, &Value) == RDCUCL_E_STALL, "a refused get returns the core's status");
    CHECK(Value.Value == 7 && Value.Flags == 7UL && Value.Capabilities == 7UL,
          "and leaves the caller's answer as it was");
    Cams[0].Ctl[WINUSB_VCTL_HUE].FailRead = 0;

    /* set: the value through the core, manual */
    CHECK(UvdPcSet(&Map, I0, UVDPC_PROP_HUE, -321, 0, UVDPC_FLAGS_MANUAL) == RDCUCL_OK, "a manual set answers");
    CHECK(LastCam == &Cams[0] && LastSelector == (ULONG)WINUSB_VCTL_HUE && LastSet == 1 && LastValue == -321,
          "the set was the core's write of the value");
    CHECK(Cams[0].Ctl[WINUSB_VCTL_HUE].Value == -321, "the camera took the value");
    CHECK(UvdPcSet(&Map, I0, UVDPC_PROP_HUE, 17, 0, 0) == RDCUCL_OK, "flags 0 set the value too");
    CHECK(Cams[0].Ctl[WINUSB_VCTL_HUE].Value == 17, "the camera took it");
    n = Calls;
    CHECK(UvdPcSet(&Map, I0, UVDPC_PROP_HUE, 5, 0, UVDPC_FLAGS_AUTO) == RDCUCL_E_PARAM, "AUTO with no automatic control is refused");
    CHECK(Calls == n && Cams[0].Ctl[WINUSB_VCTL_HUE].Value == 17,
          "a refused set makes no call and changes nothing");
    Cams[0].Ctl[WINUSB_VCTL_HUE].FailSet = 1;
    CHECK(UvdPcSet(&Map, I0, UVDPC_PROP_HUE, 44, 0, UVDPC_FLAGS_MANUAL) == RDCUCL_E_STALL,
          "a refused set returns the core's status");
    CHECK(Cams[0].Ctl[WINUSB_VCTL_HUE].Value == 17, "and changes nothing");
    Cams[0].Ctl[WINUSB_VCTL_HUE].FailSet = 0;

    /* a property the camera has not: refused, no call */
    n = Calls;
    Value.Value = 3; Value.Flags = 3UL; Value.Capabilities = 3UL;
    CHECK(UvdPcGet(&Map, I0, 8 /* backlight compensation */, &Value) == RDCUCL_E_PARAM,
          "a get of a property the camera has not is refused");
    CHECK(UvdPcSet(&Map, I0, 6 /* color enable */, 3, 0, UVDPC_FLAGS_MANUAL) == RDCUCL_E_PARAM,
          "a set of one is refused");
    CHECK(Calls == n && Value.Value == 3 && Value.Flags == 3UL && Value.Capabilities == 3UL,
          "with no call and the answer left as it was");

    /* two cameras' maps, and one reused */
    Reset();
    Camera(0, 0x0101);
    AllControls(&Cams[0]);
    UvdPcInit(&Map, I0, Cams[0].Controls);
    Camera(1, 0x0202);
    AllControls(&Cams[1]);
    Cams[1].Ctl[WINUSB_VCTL_GAMMA].Max = 555;
    UvdPcInit(&Map2, I1, Cams[1].Controls);
    CHECK(Map.Item[5].Max == 1000 + WINUSB_VCTL_GAMMA, "the first keeps its camera's range");
    CHECK(Map2.Item[5].Max == 555, "the second has the second camera's");
    Value.Value = 0; Value.Flags = 0; Value.Capabilities = 0;
    CHECK(UvdPcGet(&Map2, I1, UVDPC_PROP_GAMMA, &Value) == RDCUCL_OK && LastCam == &Cams[1],
          "a get from the second map asks the second camera");
    CHECK(Value.Value == 100 + WINUSB_VCTL_GAMMA, "and gets its value");
    UvdPcInit(&Map, I0, 1UL << WINUSB_VCTL_HUE);
    CHECK(Map.Count == 1UL && Map.Item[0].Property == UVDPC_PROP_HUE, "a reused map holds only the new controls");
    CHECK(UvdPcFind(&Map, UVDPC_PROP_BRIGHTNESS) == NULL, "and the old ones are gone");

    /* the core's values as they come, signed or unsigned (task 8.3's
       question; the map masks nothing but component's two halves) */
    Reset();
    Camera(0, 0x0110);
    Cams[0].Controls = (1UL << WINUSB_VCTL_HUE) | (1UL << WINUSB_VCTL_WB_TEMP);
    Cams[0].Ctl[WINUSB_VCTL_HUE].Min = -32768;
    Cams[0].Ctl[WINUSB_VCTL_HUE].Max = 32767;
    Cams[0].Ctl[WINUSB_VCTL_HUE].Def = -1;
    Cams[0].Ctl[WINUSB_VCTL_WB_TEMP].Min = 0;
    Cams[0].Ctl[WINUSB_VCTL_WB_TEMP].Max = 0xFFFFL;
    Cams[0].Ctl[WINUSB_VCTL_WB_TEMP].Def = 0xFFFFL;
    UvdPcInit(&Map, I0, Cams[0].Controls);
    CHECK(Map.Count == 2UL, "the two controls");
    It = UvdPcFind(&Map, UVDPC_PROP_HUE);
    CHECK(It != NULL && It->Min == -32768 && It->Max == 32767 && It->Default == -1,
          "a signed control's values kept");
    It = UvdPcFind(&Map, UVDPC_PROP_WHITEBALANCE);
    CHECK(It != NULL && It->Min == 0 && It->Max == 65535 && It->Default == 65535,
          "the core's unsigned reading kept");

    /* the unsigned controls' values above 32767 kept positive through the map
       (task 8.3; question 1117) */
    Reset();
    Camera(0, 0x0120);
    Cams[0].Controls = (1UL << WINUSB_VCTL_CONTRAST) | (1UL << WINUSB_VCTL_GAMMA);
    Cams[0].Ctl[WINUSB_VCTL_CONTRAST].Value = 40000;
    Cams[0].Ctl[WINUSB_VCTL_CONTRAST].Min = 40000;
    Cams[0].Ctl[WINUSB_VCTL_CONTRAST].Max = 65000;
    Cams[0].Ctl[WINUSB_VCTL_CONTRAST].Def = 50000;
    Cams[0].Ctl[WINUSB_VCTL_CONTRAST].Res = 60000;
    Cams[0].Ctl[WINUSB_VCTL_GAMMA].Value = 40001;
    Cams[0].Ctl[WINUSB_VCTL_GAMMA].Min = 40001;
    Cams[0].Ctl[WINUSB_VCTL_GAMMA].Max = 65001;
    Cams[0].Ctl[WINUSB_VCTL_GAMMA].Def = 50001;
    Cams[0].Ctl[WINUSB_VCTL_GAMMA].Res = 60001;
    UvdPcInit(&Map, I0, Cams[0].Controls);
    CHECK(Map.Count == 2UL, "the two controls");
    It = UvdPcFind(&Map, UVDPC_PROP_CONTRAST);
    CHECK(It != NULL && It->Min == 40000 && It->Max == 65000 && It->Default == 50000 && It->Step == 60000,
          "contrast's range, default and step above 32767 kept positive");
    It = UvdPcFind(&Map, UVDPC_PROP_GAMMA);
    CHECK(It != NULL && It->Min == 40001 && It->Max == 65001 && It->Default == 50001 && It->Step == 60001,
          "gamma's range, default and step above 32767 kept positive");
    memset(&Value, 0, sizeof(Value));
    CHECK(UvdPcGet(&Map, I0, UVDPC_PROP_CONTRAST, &Value) == RDCUCL_OK && Value.Value == 40000,
          "contrast's value above 32767 read positive");
    memset(&Value, 0, sizeof(Value));
    CHECK(UvdPcGet(&Map, I0, UVDPC_PROP_GAMMA, &Value) == RDCUCL_OK && Value.Value == 40001,
          "gamma's value above 32767 read positive");

    /* the numbers are the kits' (read through variables: a constant condition is code a
       compiler may call unreachable) */
    {
        volatile ULONG fa = UVDPC_FLAGS_AUTO, fm = UVDPC_FLAGS_MANUAL;
        volatile ULONG pc = UVDPC_PROP_WBCOMPONENT, pp = UVDPC_PROP_POWERLINE;
        CHECK(fa == 0x0001UL && fm == 0x0002UL, "KSMEDIA.H's flag numbers");
        CHECK(pc == 12UL && pp == 13UL, "WDK 7.1's numbers of component and power line");
    }

    printf("rdcuvdtp: %d checks, %d failures\n", Checks, Fails);
    return Fails != 0;
}
