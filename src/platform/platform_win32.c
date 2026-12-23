/*
 * platform_win32.c -- Windowsコンソール向け実装
 *
 * Tcl_CreateFileHandler()はWindowsに存在せず、コンソールハンドルを監視する公開APIも
 * 無いため、タイマーで定期的に確認する。
 */
#define _CRT_RAND_S                  /* rand_s */
#include <stdlib.h>
#include <windows.h>
#include <tcl.h>
#include "platform.h"
#include "../backend/backend.h"

const TuiBackend *const tuiBackends[] = {&tuiConsoleBackend, &tuiHeadlessBackend, &tuiWebBackend, NULL};

#define POLL_INTERVAL_MS 15

static void (*readyProc)(void);
static Tcl_TimerToken timer;

int TuiPlatform_IsTerminal(void)
{
    DWORD mode;
    return GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode) &&
           GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &mode);
}

int TuiPlatform_TermSize(int *w, int *h)
{
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (!GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info)) {
        return 0;
    }
    *w = info.srWindow.Right - info.srWindow.Left + 1;
    *h = info.srWindow.Bottom - info.srWindow.Top + 1;
    return *w > 0 && *h > 0;
}

static void OnTimer(ClientData cd)
{
    (void)cd;
    /* ready()の中でvwait等が入れ子になっても入力が止まらないよう、先に再登録する。 */
    timer = Tcl_CreateTimerHandler(POLL_INTERVAL_MS, OnTimer, NULL);
    if (readyProc) {
        readyProc();
    }
}

int TuiPlatform_WatchInput(void (*ready)(void))
{
    readyProc = ready;
    timer = Tcl_CreateTimerHandler(POLL_INTERVAL_MS, OnTimer, NULL);
    return 1;
}

void TuiPlatform_UnwatchInput(void)
{
    if (!readyProc) {
        return;
    }
    readyProc = NULL;
    Tcl_DeleteTimerHandler(timer);
    timer = NULL;
}

int TuiPlatform_Random(unsigned char *buf, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        unsigned int v;
        if (rand_s(&v) != 0) {
            return 0;
        }
        buf[i] = (unsigned char)v;
    }
    return 1;
}
