/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 *
 * Feed the wizard poller's control reader real Win32 child controls.
 * Supply the started state explicitly for the model-less pages. */
#define main AudgdMain
#include "audgd.c"
#undef main

#define FINISH 102
#define CANCEL 103

static int clicked, driver_started;

static int FixtureFindDriver(const char *name, const char *instance, int print)
{
    return (strcmp(name, "rdcuaud") == 0 || strcmp(name, "uac2wdm") == 0) &&
           !instance && !print ? driver_started : 0;
}

static BOOL CALLBACK FixtureDialog(HWND window, UINT message, WPARAM w, LPARAM l)
{
    if (message == WM_COMMAND && HIWORD(w) == BN_CLICKED) {
        clicked = LOWORD(w);
        return TRUE;
    }
    return FALSE;
}

static LRESULT CALLBACK FixtureProc(HWND window, UINT message, WPARAM w, LPARAM l)
{
    if (FixtureDialog(window, message, w, l))
        return 0;
    return DefWindowProcA(window, message, w, l);
}

static HWND AddControl(HWND parent, const char *kind, const char *text, int id, DWORD extra)
{
    return CreateWindowA(kind, text, WS_CHILD | WS_VISIBLE | extra, 0, 0, 100, 20,
                         parent, (HMENU)id, GetModuleHandleA(NULL), NULL);
}

static const char wizard[] = "Add New Hardware Wizard";
static const char audio[] = "USB Audio 2.0 device (RDC)";
static const char installed[] = "Windows has finished installing the software that your new hardware device requires.";
static const char other_installed[] = "Windows has finished installing the new hardware device";
static const char no_driver[] = "Windows was unable to locate a driver for this device";
static const char not_installed[] = "Windows has not installed a driver for this device.";

typedef struct {
    const char *name, *title, *model, *body;
    DWORD button_flags;
    int started, handle_x4, dialog, button;
    int dialog_class, background;
    const char *driver;
} CASE;

static HWND FixtureWindow(const CASE *c)
{
    static const struct {
        DLGTEMPLATE dialog;
        WORD menu, window_class, title;
    } blank = {{WS_POPUP | WS_VISIBLE, WS_EX_TOOLWINDOW, 0, 0, 0, 240, 160}, 0, 0, 0};
    HINSTANCE instance = GetModuleHandleA(NULL);
    HWND window;

    if (!c->dialog_class)
        return CreateWindowExA(WS_EX_TOOLWINDOW, "AudgdFixture", c->title,
                               WS_POPUP | WS_VISIBLE, -20000, -20000, 480, 320,
                               NULL, NULL, instance, NULL);
    window = CreateDialogIndirectParamA(instance, &blank.dialog, NULL, FixtureDialog, 0);
    if (window) {
        SetWindowTextA(window, c->title);
        SetWindowPos(window, NULL, -20000, -20000, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    return window;
}

static int Check(const CASE *c)
{
    HWND window = FixtureWindow(c);
    char detected[128] = "";
    SETUP98_SCAN scan = {NULL, c->background ? NULL : window, detected,
                         c->handle_x4 ? (c->driver ? c->driver : "rdcuaud") : NULL,
                         FixtureFindDriver};
    MSG msg;
    int ok = 0;

    clicked = 0;
    driver_started = c->started;
    if (window &&
        AddControl(window, "Static", c->model, 100, 0) &&
        AddControl(window, "Static", c->body, 101, 0) &&
        AddControl(window, "Button", "&Finish", FINISH, c->button_flags) &&
        AddControl(window, "Button", "Cancel", CANCEL, c->button_flags)) {
        Setup98Window(window, (LPARAM)&scan);
        while (PeekMessageA(&msg, window, WM_COMMAND, WM_COMMAND, PM_REMOVE))
            DispatchMessageA(&msg);
        ok = (scan.dialog != NULL) == c->dialog && clicked == c->button;
    }
    printf("%s  %s (click %d, expected %d)\n", ok ? "PASS" : "FAIL", c->name, clicked, c->button);
    if (window)
        DestroyWindow(window);
    return ok;
}

int main(void)
{
    static const CASE cases[] = {
        {"observed audio finish", wizard, audio, installed, 0, 0, 1, 1, FINISH},
        {"no model after audio starts", wizard, "", installed, 0, 1, 1, 1, FINISH},
        {"alternate success wording", wizard, "", other_installed, 0, 1, 1, 1, FINISH},
        {"control model finish", wizard, "USB Audio 2.0 (wdm-free) 2", installed,
         0, 0, 1, 1, FINISH, 0, 0, "uac2wdm"},
        {"no model after the control starts", wizard, "", installed,
         0, 1, 1, 1, FINISH, 0, 0, "uac2wdm"},
        {"no model before audio starts", wizard, "", installed, 0, 0, 1, 1, 0},
        {"HID page", wizard, "USB Human Interface Device", "", 0, 0, 1, 1, CANCEL},
        {"modem page", wizard, "Sound Blaster X4 - Modem (Interfaces 1-2)", "", 0, 0, 1, 1, CANCEL},
        {"no driver without period", wizard, "", no_driver, 0, 1, 1, 1, CANCEL},
        {"alternate no-driver wording", wizard, "", not_installed, 0, 1, 1, 1, CANCEL},
        {"no driver before audio starts", wizard, "", no_driver, 0, 0, 1, 1, 0},
        {"audio's no-driver page", wizard, audio, no_driver, 0, 1, 1, 1, 0},
        {"search page", wizard, "", "Search for a driver for this device", 0, 1, 1, 1, 0},
        {"audio still installing", wizard, audio, "Windows is still installing.", 0, 0, 1, 1, 0},
        {"passive scan", wizard, "", installed, 0, 1, 0, 1, 0},
        {"disabled Finish", wizard, audio, installed, WS_DISABLED, 0, 1, 1, 0},
        {"disabled Cancel", wizard, "", no_driver, WS_DISABLED, 1, 1, 1, 0},
        {"copy prompt", "Insert Disk", audio, installed, 0, 0, 1, 1, 0},
        {"unrelated window", "Unrelated window", audio, installed, 0, 0, 1, 0, 0},
        {"unfamiliar foreground dialog", "Other setup prompt", audio, installed, 0, 0, 1, 1, 0, 1, 0},
        {"unfamiliar background dialog", "Other setup prompt", audio, installed, 0, 0, 1, 0, 0, 1, 1}
    };
    WNDCLASSA wc = {0};
    unsigned i, failures = 0;

    wc.lpfnWndProc = FixtureProc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = "AudgdFixture";
    if (!RegisterClassA(&wc))
        return 1;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        failures += !Check(&cases[i]);
    printf("Wizard fixture: %u cases, %u failures\n", i, failures);
    return failures != 0;
}
