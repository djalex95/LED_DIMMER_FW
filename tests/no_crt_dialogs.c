/**
 * @file no_crt_dialogs.c
 * @brief Windows host tests: no message boxes on assert()/abort().
 *
 * A failing assert() in a debug build of the MSVC runtime opens a dialog
 * ("abort() has been called", "Assertion failed") and the test hangs until
 * someone closes it. This file is linked into every test on MSVC and runs
 * before main(): messages go to stderr and the process ends with exit code 3,
 * so ctest reports the failure at once.
 */
#ifdef _MSC_VER
#include <crtdbg.h>
#include <stdlib.h>
#include <windows.h>

static int quiet_crt(void) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    _set_error_mode(_OUT_TO_STDERR);                          /* assert(): text, no box */
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT); /* abort(): no box, no WER */
    _CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    return 0;
}

/* Runs before main() (C initializer section of the MSVC runtime). */
#pragma section(".CRT$XIU", long, read)
__declspec(allocate(".CRT$XIU")) int (*const no_crt_dialogs_init)(void) = quiet_crt;
#if defined(_M_IX86)
#pragma comment(linker, "/include:_no_crt_dialogs_init")
#else
#pragma comment(linker, "/include:no_crt_dialogs_init")
#endif
#else
typedef int no_crt_dialogs_unused; /* nothing to do outside MSVC */
#endif
