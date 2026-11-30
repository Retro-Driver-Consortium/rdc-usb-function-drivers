/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

enum { FIRST_CARD, CUT_CARD, PLUG_CARD };
enum { MARKER_PRESENT, MARKER_MISSING };
enum { FIND_OK, FIND_STALE, FIND_MISSING };

static const struct {
    const char *name;
    int missing_old, surviving_old, search_result, first_marker;
    DWORD cut_delay, plug_delay;
    int cut_sleeps, plug_sleeps, closes;
    const char *absent, *directory, *swap;
} cases[] = {
    {"delayed swap", 0, 0, FIND_OK, MARKER_PRESENT, 1000, 1500, 2, 3, 1,
     "PASS", "PASS", "PASS"},
    {"OLD1 survives", 0, 1, FIND_OK, MARKER_PRESENT, 0, 0, 0, 0, 1,
     "PASS", "FAIL", "FAIL"},
    {"OLD2 survives", 0, 2, FIND_OK, MARKER_PRESENT, 0, 0, 0, 0, 1,
     "PASS", "FAIL", "FAIL"},
    {"search survives", 0, 0, FIND_STALE, MARKER_PRESENT, 0, 0, 0, 0, 1,
     "PASS", "PASS", "FAIL"},
    {"OLD1 missing", 1, 0, FIND_OK, MARKER_PRESENT, 0, 0, 0, 0, 0,
     NULL, "FAIL two old entries required", "FAIL search not opened"},
    {"OLD2 missing", 2, 0, FIND_OK, MARKER_PRESENT, 0, 0, 0, 0, 0,
     NULL, "FAIL two old entries required", "FAIL search not opened"},
    {"search missing", 0, 0, FIND_MISSING, MARKER_PRESENT, 0, 0, 0, 0, 0,
     NULL, "FAIL no first directory entry", "FAIL search not opened"},
    {"first card missing", 0, 0, FIND_OK, MARKER_MISSING, 0, 0, 0, 0, 0,
     NULL, "FAIL first card or directory missing", "FAIL search not opened"},
    {"cut times out", 0, 0, FIND_OK, MARKER_PRESENT, (DWORD)-1, 0, 360, 0, 1,
     "FAIL", "FAIL", "FAIL"},
    {"plug times out", 0, 0, FIND_OK, MARKER_PRESENT, 0, (DWORD)-1, 0, 360, 1,
     "PASS", "FAIL", "FAIL"}
};

static unsigned int scenario;
static int phase, sleeps[3], closes;
static DWORD elapsed, phase_start;
static char log_text[512];

static int capture(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    vsprintf(log_text + strlen(log_text), fmt, args);
    va_end(args);
    return 0;
}

static int capture_line(const char *line)
{
    capture("%s\n", line);
    if (!strcmp(line, "E0 WANT cut card")) {
        phase = CUT_CARD;
        phase_start = elapsed;
    }
    if (!strcmp(line, "E0 WANT plug card")) {
        phase = PLUG_CARD;
        phase_start = elapsed;
    }
    return 0;
}

static DWORD attributes(const char *name)
{
    DWORD age = elapsed - phase_start;
    int present = 0;
    int old = 0;

    if (!strcmp(name, "D:\\TESTDATA.BIN")) {
        if (phase == FIRST_CARD)
            present = cases[scenario].first_marker == MARKER_PRESENT;
        if (phase == CUT_CARD)
            present = age < cases[scenario].cut_delay;
        if (phase == PLUG_CARD)
            present = age >= cases[scenario].plug_delay;
    }
    if (!strcmp(name, "OLD1.BIN"))
        old = 1;
    if (!strcmp(name, "OLD2.BIN"))
        old = 2;
    if (old && phase == FIRST_CARD)
        present = old != cases[scenario].missing_old;
    if (old && phase == PLUG_CARD && age >= cases[scenario].plug_delay)
        present = old == cases[scenario].surviving_old;
    return present ? 0 : (DWORD)-1;
}

static BOOL set_dir(const char *name) { return name[0] == 'D' || name[0] == 'C'; }
static UINT error_mode(UINT mode) { return mode; }
static DWORD ticks(void) { return elapsed; }

static void delay(DWORD ms)
{
    elapsed += ms;
    ++sleeps[phase];
}

static HANDLE find_first(const char *pattern, WIN32_FIND_DATAA *entry)
{
    (void)entry;
    return cases[scenario].search_result == FIND_MISSING ||
           strcmp(pattern, "D:\\HOLD\\OLD?.BIN") ? INVALID_HANDLE_VALUE : (HANDLE)1;
}

static BOOL find_next(HANDLE search, WIN32_FIND_DATAA *entry)
{
    (void)entry;
    return search == (HANDLE)1 && cases[scenario].search_result == FIND_STALE;
}

static BOOL close_search(HANDLE search)
{
    if (search != (HANDLE)1)
        return FALSE;
    ++closes;
    return TRUE;
}

#define GetFileAttributesA attributes
#define SetCurrentDirectoryA set_dir
#define SetErrorMode error_mode
#define GetTickCount ticks
#define Sleep delay
#define FindFirstFileA find_first
#define FindNextFileA find_next
#define FindClose close_search
#define printf capture
#define puts capture_line
#define main reader_main
#undef WIN32_LEAN_AND_MEAN
#include "rdcuhold.c"
#undef main
#undef puts
#undef printf

int main(void)
{
    char *argv[] = {"rdcuhold", "C"};
    char expected[512];
    int rc;

    if (reader_main(1, argv) != 2 || reader_main(2, argv) != 2 || log_text[0])
        return 1;
    argv[1] = "D";
    for (scenario = 0; scenario < sizeof(cases) / sizeof(cases[0]); ++scenario) {
        phase = FIRST_CARD;
        elapsed = phase_start = 0;
        memset(sleeps, 0, sizeof(sleeps));
        closes = 0;
        log_text[0] = '\0';
        expected[0] = '\0';
        if (cases[scenario].absent)
            sprintf(expected, "E0 WANT cut card\nE0 CHECK card-absent %s\n"
                    "E0 WANT plug card\n", cases[scenario].absent);
        sprintf(expected + strlen(expected), "E0 CHECK held-directory %s\n"
                "E0 CHECK held-swap %s\n", cases[scenario].directory, cases[scenario].swap);
        rc = reader_main(2, argv);
        if (rc != (strcmp(cases[scenario].swap, "PASS") != 0) || strcmp(log_text, expected) ||
            sleeps[FIRST_CARD] || sleeps[CUT_CARD] != cases[scenario].cut_sleeps ||
            sleeps[PLUG_CARD] != cases[scenario].plug_sleeps ||
            closes != cases[scenario].closes) {
            printf("%s exited %d, slept %d/%d/%d times and closed %d searches:\n%s",
                   cases[scenario].name, rc, sleeps[FIRST_CARD], sleeps[CUT_CARD],
                   sleeps[PLUG_CARD], closes, log_text);
            return 1;
        }
    }
    puts("test_rdcuhold: argument checks and ten swap cases passed");
    return 0;
}
