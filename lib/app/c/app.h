// lib/app's operating-system part: noticing that the program is asked to stop (Ctrl+C, a console's
// close, SIGTERM), which sets a flag the host polls. A supervisor forwards the request to the
// program it runs: on Windows the console delivers Ctrl+C to both, and on Linux the signal goes to
// the process group.
#pragma once

static volatile int *sn_app_flag;
static int sn_app_forward;

#ifdef _WIN32
__declspec(dllimport) int __stdcall sn_app_w_SetConsoleCtrlHandler(int (__stdcall *handler)(unsigned long type), int add) __asm__("SetConsoleCtrlHandler");

static int __stdcall sn_app_ctrl(unsigned long type)
{
    (void)type;
    if (sn_app_flag) *sn_app_flag = 1;
    return 1;
}

static void sn_app_on_stop(int *flag, int forward)
{
    sn_app_flag = flag;
    sn_app_forward = forward;
    sn_app_w_SetConsoleCtrlHandler(sn_app_ctrl, 1);
}
#else
#include <signal.h>

static void sn_app_signal(int which)
{
    static volatile int forwarded;
    if (sn_app_flag) *sn_app_flag = 1;
    // A supervisor passes SIGTERM on to the program it runs, which shares its process group; the
    // terminal already sent SIGINT to both.
    if (sn_app_forward && which == SIGTERM && !forwarded) {
        forwarded = 1;
        kill(0, SIGTERM);
    }
}

static void sn_app_on_stop(int *flag, int forward)
{
    sn_app_flag = flag;
    sn_app_forward = forward;
    struct sigaction a = {0};
    a.sa_handler = sn_app_signal;
    sigaction(SIGINT, &a, 0);
    sigaction(SIGTERM, &a, 0);
    signal(SIGPIPE, SIG_IGN);
}
#endif
