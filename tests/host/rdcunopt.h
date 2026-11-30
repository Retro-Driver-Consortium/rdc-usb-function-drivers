/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Process-local crash policy for host tests, including altered copies.
 */
#ifndef RDCU_TEST_NOPOPUP_H
#define RDCU_TEST_NOPOPUP_H

#if defined(_WIN32) || defined(__NT__)
/* Do not include windows.h: many suites use deliberately small kernel and
 * user API stand-ins. This is the Win32 UINT WINAPI declaration. */
#ifdef __cplusplus
extern "C" {
#endif
#if defined(__GNUC__)
#if defined(__i386__)
__attribute__((dllimport)) unsigned int __attribute__((__stdcall__)) SetErrorMode(unsigned int);
#else
__attribute__((dllimport)) unsigned int SetErrorMode(unsigned int);
#endif
#else
__declspec(dllimport) unsigned int __stdcall SetErrorMode(unsigned int);
#endif
#ifdef __cplusplus
}
#endif
#ifndef SEM_FAILCRITICALERRORS
#define SEM_FAILCRITICALERRORS 0x0001U
#define SEM_NOGPFAULTERRORBOX  0x0002U
#define SEM_NOOPENFILEERRORBOX 0x8000U
#endif
#include <stdlib.h>
#if defined(_DEBUG) && (defined(_MSC_VER) || defined(__WATCOMC__) || defined(__MINGW32__))
#include <crtdbg.h>
#endif
#endif

static void RdcuTestNoPopup(void)
{
#if defined(_WIN32) || defined(__NT__)
    /* No handler changes the failing exit code. */
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX |
                 SEM_NOOPENFILEERRORBOX);
    /* WDK DLL-CRT legs can use modern headers with the older OS CRT. */
#if defined(_MSC_VER) && _MSC_VER >= 1400 && !defined(__WATCOMC__) && \
    !defined(RDCU_TEST_LEGACY_CRT)
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#elif defined(__MINGW32__) && (defined(_UCRT) || __MSVCRT_VERSION__ >= 0x0800) && \
      defined(_WRITE_ABORT_MSG) && defined(_CALL_REPORTFAULT)
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
#if defined(_DEBUG) && (defined(_MSC_VER) || defined(__WATCOMC__) || defined(__MINGW32__))
    _CrtSetReportMode(_CRT_WARN, 0);
    _CrtSetReportMode(_CRT_ERROR, 0);
    _CrtSetReportMode(_CRT_ASSERT, 0);
#endif
#endif
}

/* Keep C89 declarations and their initializers in the body. The actual
 * entry point applies the policy before any test code or initializer runs.
 * A distinct body name also permits tests that include another test's main
 * under a different name. Arguments and the return code pass unchanged. */
#define RDCU_TEST_MAIN_VOID(body) \
    static int body(void); \
    int main(void) { RdcuTestNoPopup(); return body(); } \
    static int body(void)
#define RDCU_TEST_MAIN_ARGS(body) \
    static int body(int argc, char **argv); \
    int main(int argc, char **argv) \
    { RdcuTestNoPopup(); return body(argc, argv); } \
    static int body(int argc, char **argv)

#endif
