/*
 * rdcuhit.c - the HID input program of the class guest rig on Windows 95
 * (tests/guests/winwdm/README.md). Test code only. A Win32 program for
 * Windows 95, built with MSVC 6.0 with no C run time (build-rdcuhit.cmd),
 * started at the shell's start by the registry's Run key. It shows one
 * window over the whole screen and writes what Windows gives it to the
 * debug console, port 0xE9, one line at a time, each line starting "HT ":
 * Windows 95 lets a Win32 program write a port no virtual device traps; on
 * Windows NT the instruction faults, so the program is for Windows 95 only.
 *
 *   HT START w=W h=H       the screen's size in pixels
 *   HT HOTKEY ok=N         Ctrl+Alt+F11 registered (1) or not (0)
 *   HT READY               the window made and brought to the front
 *   HT KD vk=V sc=S e=E p=P   WM_KEYDOWN or WM_SYSKEYDOWN: the virtual key,
 *                          the scan code, the extended bit (an E0 key), the
 *                          previous state (1 for a repeat)
 *   HT KU vk=V sc=S e=E    WM_KEYUP or WM_SYSKEYUP
 *   HT CH c=C              WM_CHAR or WM_SYSCHAR
 *   HT LOCK caps=C num=N scroll=S   the lock keys' states, at each change
 *   HT BD L|R|M x=X y=Y k=K   a button pressed: the position in the window
 *                          and the message's MK_ flags (K, hex)
 *   HT BU L|R|M x=X y=Y k=K   a button let go
 *   HT BTN l=L r=R m=M     the buttons USER holds down, at each change
 *   HT POS x=X y=Y         the pointer's position on the screen, at each
 *                          change (read every 200 ms)
 *   HT ACT a=A             WM_ACTIVATEAPP: 1 the program activated, 0 not
 *   HT CLIP bitmap=B       whether the clipboard holds a bitmap, at each
 *                          change (Print Screen puts one there)
 *   HT MARK n=N            Ctrl+Alt+F11, the rig's mark between its steps:
 *                          the clipboard emptied, the pointer put at the
 *                          screen's centre and the window brought to the
 *                          front, then the mark's number written; the next
 *                          HT POS is written whether or not it moved
 *
 * All numbers are hex but the positions, the screen's size and the mark's
 * number, which are decimal.
 * Its design is record 0048.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* ---- output to port 0xE9 -------------------------------------------------- */

static char g_Line[160];

/* the whole line in one string, written byte by byte to the debug console */
static void E9(const char *s)
{
    __asm {
        mov esi, s
        mov dx, 0E9h
    next:
        mov al, [esi]
        test al, al
        jz done
        out dx, al
        inc esi
        jmp next
    done:
    }
}

static void Line(void)
{
    int n = lstrlenA(g_Line);
    g_Line[n] = '\r';
    g_Line[n + 1] = '\n';
    g_Line[n + 2] = 0;
    E9(g_Line);
}

/* ---- state read on the timer ---------------------------------------------- */

static HWND g_Wnd;
static int g_W, g_H;
static UINT g_Mark;
static POINT g_Pos = { -1, -1 };
static int g_Clip = -1;
static int g_Locks = -1;
static int g_Btn = -1;

static void Locks(void)
{
    int caps = GetKeyState(VK_CAPITAL) & 1;
    int num = GetKeyState(VK_NUMLOCK) & 1;
    int scroll = GetKeyState(VK_SCROLL) & 1;
    int v = caps | (num << 1) | (scroll << 2);
    if (v != g_Locks) {
        g_Locks = v;
        wsprintfA(g_Line, "HT LOCK caps=%u num=%u scroll=%u", caps, num, scroll);
        Line();
    }
}

static void Poll(void)
{
    POINT p;
    int c, l, r, m, b;

    if (GetCursorPos(&p) && (p.x != g_Pos.x || p.y != g_Pos.y)) {
        g_Pos = p;
        wsprintfA(g_Line, "HT POS x=%d y=%d", p.x, p.y);
        Line();
    }
    c = IsClipboardFormatAvailable(CF_BITMAP) ? 1 : 0;
    if (c != g_Clip) {
        g_Clip = c;
        wsprintfA(g_Line, "HT CLIP bitmap=%u", c);
        Line();
    }
    l = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) ? 1 : 0;
    r = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) ? 1 : 0;
    m = (GetAsyncKeyState(VK_MBUTTON) & 0x8000) ? 1 : 0;
    b = l | (r << 1) | (m << 2);
    if (b != g_Btn) {
        g_Btn = b;
        wsprintfA(g_Line, "HT BTN l=%u r=%u m=%u", l, r, m);
        Line();
    }
    Locks();
}

static void Mark(void)
{
    if (OpenClipboard(g_Wnd)) {
        EmptyClipboard();
        CloseClipboard();
    }
    g_Clip = 0;
    SetCursorPos(g_W / 2, g_H / 2);
    g_Pos.x = -1;           /* the next read writes the position, the centre, whatever it was */
    SetForegroundWindow(g_Wnd);
    SetFocus(g_Wnd);
    g_Mark++;
    wsprintfA(g_Line, "HT MARK n=%u", g_Mark);
    Line();
}

static void Button(const char *what, char which, LPARAM l, WPARAM w)
{
    wsprintfA(g_Line, "HT %s %c x=%d y=%d k=%02x", what, which, (int)(short)LOWORD(l), (int)(short)HIWORD(l),
              (unsigned)(w & 0xFF));
    Line();
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        wsprintfA(g_Line, "HT KD vk=%02x sc=%02x e=%u p=%u", (unsigned)(w & 0xFF), (unsigned)((l >> 16) & 0xFF),
                  (unsigned)((l >> 24) & 1), (unsigned)((l >> 30) & 1));
        Line();
        Locks();
        /* the system keys go on to DefWindowProc as in any program, so that
           what Windows does with Alt held is what it does elsewhere */
        return m == WM_SYSKEYDOWN ? DefWindowProcA(h, m, w, l) : 0;
    case WM_KEYUP:
    case WM_SYSKEYUP:
        wsprintfA(g_Line, "HT KU vk=%02x sc=%02x e=%u", (unsigned)(w & 0xFF), (unsigned)((l >> 16) & 0xFF),
                  (unsigned)((l >> 24) & 1));
        Line();
        Locks();
        return m == WM_SYSKEYUP ? DefWindowProcA(h, m, w, l) : 0;
    case WM_CHAR:
    case WM_SYSCHAR:
        wsprintfA(g_Line, "HT CH c=%02x", (unsigned)(w & 0xFF));
        Line();
        return 0;
    case WM_CLOSE:
        /* Alt+F4 among the keys typed does not end the reading */
        return 0;
    case WM_LBUTTONDOWN:
        Button("BD", 'L', l, w);
        return 0;
    case WM_LBUTTONUP:
        Button("BU", 'L', l, w);
        return 0;
    case WM_RBUTTONDOWN:
        Button("BD", 'R', l, w);
        return 0;
    case WM_RBUTTONUP:
        Button("BU", 'R', l, w);
        return 0;
    case WM_MBUTTONDOWN:
        Button("BD", 'M', l, w);
        return 0;
    case WM_MBUTTONUP:
        Button("BU", 'M', l, w);
        return 0;
    case WM_ACTIVATEAPP:
        wsprintfA(g_Line, "HT ACT a=%u", w ? 1 : 0);
        Line();
        return 0;
    case WM_HOTKEY:
        Mark();
        return 0;
    case WM_TIMER:
        Poll();
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

void __cdecl WinMainCRTStartup(void)
{
    WNDCLASSA c;
    MSG msg;
    HINSTANCE inst = GetModuleHandleA(NULL);
    BOOL hot;

    g_W = GetSystemMetrics(SM_CXSCREEN);
    g_H = GetSystemMetrics(SM_CYSCREEN);
    wsprintfA(g_Line, "HT START w=%d h=%d", g_W, g_H);
    Line();
    c.style = 0;
    c.lpfnWndProc = WndProc;
    c.cbClsExtra = 0;
    c.cbWndExtra = 0;
    c.hInstance = inst;
    c.hIcon = NULL;
    c.hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW);
    c.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    c.lpszMenuName = NULL;
    c.lpszClassName = "rdcuhit";
    RegisterClassA(&c);
    g_Wnd = CreateWindowExA(0, "rdcuhit", "rdcuhit", WS_POPUP | WS_VISIBLE, 0, 0, g_W, g_H, NULL, NULL, inst, NULL);
    if (g_Wnd == NULL) {
        wsprintfA(g_Line, "HT FAIL window error=%lu", GetLastError());
        Line();
        ExitProcess(1);
    }
    hot = RegisterHotKey(g_Wnd, 1, MOD_CONTROL | MOD_ALT, VK_F11);
    wsprintfA(g_Line, "HT HOTKEY ok=%u", hot ? 1 : 0);
    Line();
    if (OpenClipboard(g_Wnd)) {
        EmptyClipboard();
        CloseClipboard();
    }
    SetTimer(g_Wnd, 1, 200, NULL);
    SetForegroundWindow(g_Wnd);
    SetFocus(g_Wnd);
    Poll();
    lstrcpyA(g_Line, "HT READY");
    Line();
    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    ExitProcess(0);
}
