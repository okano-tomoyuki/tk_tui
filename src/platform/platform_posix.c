/* platform_posix.c -- Linux等のPOSIX環境向け実装 */
#ifndef _XOPEN_SOURCE   /* pkg-configが定義してくることがある */
#  define _XOPEN_SOURCE 700
#endif
#ifndef _DEFAULT_SOURCE
#  define _DEFAULT_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <langinfo.h>
#include <locale.h>
#include <poll.h>
#include <signal.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#include <tcl.h>
#include "platform.h"
#include "../backend/backend.h"

const TuiBackend *const tuiBackends[] = {
    &tuiAnsiBackend,
#ifdef TKTUI_WITH_CURSES
    &tuiCursesBackend,
#endif
    &tuiHeadlessBackend, NULL
};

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

/* ---------------------------------------------------------------- 端末の設定 */

static struct termios original, raw;
static const char *enterText, *leaveText;
static volatile sig_atomic_t opened, resumed;
static pid_t owner;                  /* forkした子プロセスは、親の画面に触れない */

static const int fatal[] = {SIGHUP, SIGINT, SIGQUIT, SIGTERM, SIGABRT, SIGSEGV, SIGBUS, SIGFPE, SIGILL};
enum { FATAL = sizeof fatal / sizeof fatal[0] };
static struct sigaction oldFatal[FATAL], oldStop, oldCont;

/* シグナルハンドラの中からも呼ぶ。 */
void TuiPlatform_WriteTerminal(const char *s, size_t n)
{
    while (n > 0) {
        ssize_t k = write(STDOUT_FILENO, s, n);
        if (k > 0) {
            s += k;
            n -= (size_t)k;
        } else if (k < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            struct pollfd p;                          /* 書き込みを待たない設定にされている */
            p.fd = STDOUT_FILENO;
            p.events = POLLOUT;
            if (poll(&p, 1, 1000) == 0) return;
        } else if (!(k < 0 && errno == EINTR)) {
            return;
        }
    }
}

static void Leave(void)
{
    TuiPlatform_WriteTerminal(leaveText, strlen(leaveText));
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &original);    /* 読み残したマウスの入力などは捨てる */
}

static void Enter(void)
{
    tcsetattr(STDIN_FILENO, TCSADRAIN, &raw);
    TuiPlatform_WriteTerminal(enterText, strlen(enterText));
}

/* 端末を戻してから、本来の動作(終了)に任せる。SA_RESETHANDで、既定の動作に戻してある。 */
static void OnFatal(int sig)
{
    if (opened && getpid() == owner) { opened = 0; Leave(); }
    raise(sig);
}

static void OnStop(int sig)
{
    int saved = errno;
    (void)sig;
    if (opened && getpid() == owner) Leave();
    raise(SIGSTOP);
    errno = saved;
}

static void OnCont(int sig)
{
    int saved = errno;
    (void)sig;
    if (opened && getpid() == owner) {
        Enter();
        resumed = 1;
        OnWinch(0);
    }
    errno = saved;
}

/* 既定の動作のままのシグナルだけを引き受ける。アプリケーションが決めた扱いは変えない。 */
static void Catch(int sig, void (*handler)(int), int flags, struct sigaction *old)
{
    struct sigaction sa;
    sigaction(sig, NULL, old);
    if ((old->sa_flags & SA_SIGINFO) || old->sa_handler != SIG_DFL) return;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = handler;
    sa.sa_flags = flags;
    sigemptyset(&sa.sa_mask);
    sigaction(sig, &sa, NULL);
}

static void Uncatch(int sig, void (*handler)(int), const struct sigaction *old)
{
    struct sigaction now;
    sigaction(sig, NULL, &now);
    if (!(now.sa_flags & SA_SIGINFO) && now.sa_handler == handler) sigaction(sig, old, NULL);
}

int TuiPlatform_OpenTerminal(const char *enter, const char *leave)
{
    int i;
    if (tcgetattr(STDIN_FILENO, &original) != 0) return 0;
    raw = original;
    raw.c_iflag &= ~(tcflag_t)(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
    raw.c_lflag &= ~(tcflag_t)(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
    raw.c_cflag = (raw.c_cflag & ~(tcflag_t)(CSIZE | PARENB)) | CS8;
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSADRAIN, &raw) != 0) return 0;
    enterText = enter;
    leaveText = leave;
    resumed = 0;
    for (i = 0; i < FATAL; i++) Catch(fatal[i], OnFatal, (int)SA_RESETHAND, &oldFatal[i]);
    Catch(SIGTSTP, OnStop, SA_RESTART, &oldStop);
    Catch(SIGCONT, OnCont, SA_RESTART, &oldCont);
    owner = getpid();
    opened = 1;
    Enter();
    return 1;
}

void TuiPlatform_CloseTerminal(void)
{
    int i;
    if (!opened) return;
    opened = 0;
    if (getpid() != owner) return;
    Leave();
    for (i = 0; i < FATAL; i++) Uncatch(fatal[i], OnFatal, &oldFatal[i]);
    Uncatch(SIGTSTP, OnStop, &oldStop);
    Uncatch(SIGCONT, OnCont, &oldCont);
}

int TuiPlatform_ReadTerminal(unsigned char *b, int wait)
{
    struct pollfd p;
    ssize_t k;
    p.fd = STDIN_FILENO;
    p.events = POLLIN;
    p.revents = 0;
    if (poll(&p, 1, wait) <= 0) return 0;
    k = read(STDIN_FILENO, b, 1);
    if (k == 1) return 1;
    if (k < 0 && (errno == EINTR || errno == EAGAIN)) return 0;
    return k < 0 || (p.revents & (POLLHUP | POLLERR)) ? -1 : 0;
}

int TuiPlatform_TerminalResumed(void)
{
    int r = resumed;
    resumed = 0;
    return r;
}

/* ロケールが未設定のとき(コンテナの中など)は、今の端末に多いUTF-8とみなす。 */
int TuiPlatform_IsUtf8(void)
{
    const char *cs;
    setlocale(LC_CTYPE, "");
    cs = nl_langinfo(CODESET);
    return !*cs || strcmp(cs, "UTF-8") == 0 || strcmp(cs, "utf8") == 0
        || strcmp(cs, "ANSI_X3.4-1968") == 0 || strcmp(cs, "US-ASCII") == 0;
}
