/* platform_posix.c -- LinuxやmacOSなどのPOSIX環境向け実装 */
#ifndef _XOPEN_SOURCE   /* pkg-configが定義してくることがある */
#  define _XOPEN_SOURCE 700
#endif
#ifndef _DEFAULT_SOURCE
#  define _DEFAULT_SOURCE
#endif
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
/* macOSでは、_XOPEN_SOURCEを定義するとTIOCGWINSZやSIGWINCHなどが隠れる */
#  define _DARWIN_C_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <langinfo.h>
#include <locale.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#include <tcl.h>
#include "platform.h"
#include "../backend/backend.h"

const TuiBackend *const tuiBackends[] = {&tuiAnsiBackend, &tuiHeadlessBackend, &tuiWebBackend, NULL};

static void (*readyProc)(void);
static int termOut = -1;             /* 画面を開いている間の端末(元の標準出力の複製)。-1なら標準出力 */

static int Out(void)
{
    return termOut >= 0 ? termOut : STDOUT_FILENO;
}

static int winchPipe[2] = {-1, -1};
static struct sigaction oldWinch;

int TuiPlatform_IsTerminal(void)
{
    return isatty(STDIN_FILENO) && isatty(Out());
}

int TuiPlatform_TermSize(int *w, int *h)
{
    struct winsize ws;
    if (ioctl(Out(), TIOCGWINSZ, &ws) != 0 || ws.ws_col == 0 || ws.ws_row == 0) {
        return 0;
    }
    *w = ws.ws_col;
    *h = ws.ws_row;
    return 1;
}

int TuiPlatform_TermPixels(int *w, int *h)
{
    struct winsize ws;
    if (ioctl(Out(), TIOCGWINSZ, &ws) != 0 || ws.ws_xpixel == 0 || ws.ws_ypixel == 0) {
        return 0;
    }
    *w = ws.ws_xpixel;
    *h = ws.ws_ypixel;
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
    if (readyProc) {
        readyProc();
    }
}

static void OnPipe(ClientData cd, int mask)
{
    char buf[32];
    (void)cd;
    (void)mask;
    while (read(winchPipe[0], buf, sizeof buf) > 0) {
    }
    if (readyProc) {
        readyProc();
    }
}

int TuiPlatform_WatchInput(void (*ready)(void))
{
    struct sigaction sa;
    int i;

    if (pipe(winchPipe) != 0) {
        return 0;
    }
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
    if (!readyProc) {
        return;
    }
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
        ssize_t k = write(Out(), s, n);
        if (k > 0) {
            s += k;
            n -= (size_t)k;
        } else if (k < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            struct pollfd p;                          /* 書き込みを待たない設定にされている */
            p.fd = Out();
            p.events = POLLOUT;
            if (poll(&p, 1, 1000) == 0) {
                return;
            }
        } else if (!(k < 0 && errno == EINTR)) {
            return;
        }
    }
}

/* ---------------------------------------------------------------- 出力をためる */

static FILE *holdFile;               /* 画面を開いている間の、標準出力と標準エラー出力の行き先 */
static int holdFd = -1, savedErr = -1;

/* 端末につながっている標準出力と標準エラー出力を、一時ファイルへ向ける。 */
static void Hold(void)
{
    const char *mode = getenv("TUITK_OUTPUT");
    int out;
    if (mode && strcmp(mode, "pass") == 0) {
        return;
    }
    fflush(stdout);
    fflush(stderr);
    if ((out = fcntl(STDOUT_FILENO, F_DUPFD_CLOEXEC, 3)) < 0) {
        return;
    }
    if (!(holdFile = tmpfile())) {
        close(out);
        return;
    }
    holdFd = fileno(holdFile);
    termOut = out;
    dup2(holdFd, STDOUT_FILENO);
    if (isatty(STDERR_FILENO) && (savedErr = fcntl(STDERR_FILENO, F_DUPFD_CLOEXEC, 3)) >= 0) {
        dup2(holdFd, STDERR_FILENO);
    }
}

/* ためたものを端末へ書き、ためる先を空にする。シグナルハンドラの中からも呼ぶ。 */
static void Replay(void)
{
    char b[4096];
    ssize_t k;
    if (holdFd < 0 || lseek(holdFd, 0, SEEK_SET) != 0) {
        return;
    }
    while ((k = read(holdFd, b, sizeof b)) > 0 || (k < 0 && errno == EINTR)) {
        if (k > 0) {
            TuiPlatform_WriteTerminal(b, (size_t)k);
        }
    }
    if (ftruncate(holdFd, 0) == 0) {
        lseek(holdFd, 0, SEEK_SET);
    }
}

/* 標準出力と標準エラー出力を元に戻す。シグナルハンドラの中からも呼ぶ(fcloseしないのはそのため)。 */
static void Unhold(void)
{
    if (termOut < 0) {
        return;
    }
    Replay();
    dup2(termOut, STDOUT_FILENO);
    if (savedErr >= 0) {
        dup2(savedErr, STDERR_FILENO);
        close(savedErr);
        savedErr = -1;
    }
    close(termOut);
    termOut = -1;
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
    if (opened && getpid() == owner) {
        opened = 0;
        Leave();
        Unhold();
    }
    raise(sig);
}

static void OnStop(int sig)
{
    int saved = errno;
    (void)sig;
    if (opened && getpid() == owner) {
        Leave();
        Replay();
    }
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
    if ((old->sa_flags & SA_SIGINFO) || old->sa_handler != SIG_DFL) {
        return;
    }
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
    if (!(now.sa_flags & SA_SIGINFO) && now.sa_handler == handler) {
        sigaction(sig, old, NULL);
    }
}

int TuiPlatform_OpenTerminal(const char *enter, const char *leave)
{
    int i;
    if (tcgetattr(STDIN_FILENO, &original) != 0) {
        return 0;
    }
    raw = original;
    raw.c_iflag &= ~(tcflag_t)(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
    raw.c_lflag &= ~(tcflag_t)(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
    raw.c_cflag = (raw.c_cflag & ~(tcflag_t)(CSIZE | PARENB)) | CS8;
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSADRAIN, &raw) != 0) {
        return 0;
    }
    enterText = enter;
    leaveText = leave;
    resumed = 0;
    for (i = 0; i < FATAL; i++) {
        Catch(fatal[i], OnFatal, (int)SA_RESETHAND, &oldFatal[i]);
    }
    Catch(SIGTSTP, OnStop, SA_RESTART, &oldStop);
    Catch(SIGCONT, OnCont, SA_RESTART, &oldCont);
    owner = getpid();
    opened = 1;
    Hold();
    Enter();
    return 1;
}

void TuiPlatform_CloseTerminal(void)
{
    int i;
    if (!opened) {
        return;
    }
    opened = 0;
    if (getpid() != owner) {
        return;
    }
    Leave();
    fflush(stdout);
    fflush(stderr);
    Unhold();
    if (holdFile) {
        fclose(holdFile);
        holdFile = NULL;
        holdFd = -1;
    }
    for (i = 0; i < FATAL; i++) {
        Uncatch(fatal[i], OnFatal, &oldFatal[i]);
    }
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
    if (poll(&p, 1, wait) <= 0) {
        return 0;
    }
    k = read(STDIN_FILENO, b, 1);
    if (k == 1) {
        return 1;
    }
    if (k < 0 && (errno == EINTR || errno == EAGAIN)) {
        return 0;
    }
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
    return !*cs || strcmp(cs, "UTF-8") == 0 || strcmp(cs, "utf8") == 0 || strcmp(cs, "ANSI_X3.4-1968") == 0 ||
           strcmp(cs, "US-ASCII") == 0;
}

int TuiPlatform_Random(unsigned char *buf, size_t n)
{
    int fd = open("/dev/urandom", O_RDONLY);
    size_t got = 0;
    if (fd < 0) {
        return 0;
    }
    while (got < n) {
        ssize_t r = read(fd, buf + got, n - got);
        if (r <= 0) {
            break;
        }
        got += (size_t)r;
    }
    close(fd);
    return got == n;
}
