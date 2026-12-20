/* platform_posix.c -- Linux等のPOSIX環境向け実装 */
#ifndef _XOPEN_SOURCE   /* pkg-configが定義してくることがある */
#  define _XOPEN_SOURCE 700
#endif
#ifndef _DEFAULT_SOURCE
#  define _DEFAULT_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <tcl.h>
#include "platform.h"
#include "../backend/backend.h"

const TuiBackend *const tuiBackends[] = {&tuiCursesBackend, &tuiHeadlessBackend, NULL};

static void (*readyProc)(void);
static int winchPipe[2] = {-1, -1};
static struct sigaction oldWinch;

int TuiPlatform_IsTerminal(void)
{
    return isatty(STDIN_FILENO) && isatty(STDOUT_FILENO);
}

int TuiPlatform_TermSize(int *w, int *h)
{
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) != 0 || ws.ws_col == 0 || ws.ws_row == 0)
        return 0;
    *w = ws.ws_col;
    *h = ws.ws_row;
    return 1;
}

/* シグナルだけではTclのnotifierが起きないことがあるため、パイプで通知する。 */
static void OnWinch(int sig)
{
    int saved = errno;
    ssize_t r = write(winchPipe[1], "w", 1);
    (void)r;
    (void)sig;
    errno = saved;
}

static void OnStdin(ClientData cd, int mask)
{
    (void)cd;
    (void)mask;
    if (readyProc) readyProc();
}

static void OnPipe(ClientData cd, int mask)
{
    char buf[32];
    (void)cd;
    (void)mask;
    while (read(winchPipe[0], buf, sizeof buf) > 0) {}
    if (readyProc) readyProc();
}

int TuiPlatform_WatchInput(void (*ready)(void))
{
    struct sigaction sa;
    int i;

    if (pipe(winchPipe) != 0) return 0;
    for (i = 0; i < 2; i++) {
        fcntl(winchPipe[i], F_SETFL, O_NONBLOCK);
        fcntl(winchPipe[i], F_SETFD, FD_CLOEXEC);
    }
    readyProc = ready;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = OnWinch;
    sa.sa_flags = SA_RESTART;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGWINCH, &sa, &oldWinch);
    Tcl_CreateFileHandler(STDIN_FILENO, TCL_READABLE, OnStdin, NULL);
    Tcl_CreateFileHandler(winchPipe[0], TCL_READABLE, OnPipe, NULL);
    return 1;
}

void TuiPlatform_UnwatchInput(void)
{
    if (!readyProc) return;
    readyProc = NULL;
    sigaction(SIGWINCH, &oldWinch, NULL);
    Tcl_DeleteFileHandler(STDIN_FILENO);
    Tcl_DeleteFileHandler(winchPipe[0]);
    close(winchPipe[0]);
    close(winchPipe[1]);
    winchPipe[0] = winchPipe[1] = -1;
}
