/* ipc_win32.c -- tuitk::attachの待ち受けと接続(Windows。名前付きパイプ) */
#ifndef _WIN32_WINNT
#  define _WIN32_WINNT 0x0600   /* GetNamedPipeClientProcessIdなど(Vista以降) */
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <sddl.h>
#include <tcl.h>
#include "ipc.h"

#define POLL_MS 30          /* 接続と受信を確かめる間隔。Tclのイベントループに、パイプを直接は渡せない */
#define BUFSIZE 65536

struct TuiIpcConn {
    HANDLE pipe;
    TuiIpcServer *server;   /* クライアント側ではNULL */
};

struct TuiIpcServer {
    HANDLE pipe;
    OVERLAPPED ov;          /* ConnectNamedPipe */
    int connected;
    TuiIpcConn conn;
    TuiIpcHandlers h;
    void *cd;
    Tcl_TimerToken timer;
    PSECURITY_DESCRIPTOR sd;
};

int TuiIpc_ValidName(const char *name)
{
    size_t i, n = strlen(name);
    if (n < 1 || n > 40) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        char c = name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' ||
              c == '-')) {
            return 0;
        }
    }
    return name[0] != '.';
}

static void Utf8(const wchar_t *w, char *out, size_t n)
{
    if (WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)n, NULL, NULL) <= 0) {
        out[0] = '\0';
    }
}

static void Error(char *err, size_t errlen, const char *what, DWORD code)
{
    char msg[256] = "";
    FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, code, 0, msg, sizeof msg, NULL);
    msg[strcspn(msg, "\r\n")] = '\0';
    snprintf(err, errlen, "%s: %s", what, msg);
}

/* \\.\pipe\tuitk-<ユーザー名>- までの部分 */
static int Prefix(wchar_t *out, size_t n)
{
    wchar_t user[257];
    DWORD len = sizeof user / sizeof user[0];
    if (!GetUserNameW(user, &len)) {
        return 0;
    }
    return _snwprintf(out, n, L"\\\\.\\pipe\\tuitk-%ls-", user) > 0;
}

static int PipeName(const char *name, wchar_t *out, size_t n, char *err, size_t errlen)
{
    wchar_t prefix[300];
    if (!TuiIpc_ValidName(name)) {
        snprintf(err, errlen, "bad name \"%s\": use 1 to 40 letters, digits, '.', '_' or '-'", name);
        return 0;
    }
    if (!Prefix(prefix, sizeof prefix / sizeof prefix[0])) {
        Error(err, errlen, "cannot get the user name", GetLastError());
        return 0;
    }
    _snwprintf(out, n, L"%ls%hs", prefix, name);
    out[n - 1] = L'\0';
    return 1;
}

/* このプロセスのユーザーのSID。mallocしたもの */
static PSID MySid(void)
{
    HANDLE tok;
    DWORD len = 0;
    TOKEN_USER *tu;
    PSID sid = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) {
        return NULL;
    }
    GetTokenInformation(tok, TokenUser, NULL, 0, &len);
    if ((tu = (TOKEN_USER *)malloc(len)) != NULL && GetTokenInformation(tok, TokenUser, tu, len, &len)) {
        DWORD n = GetLengthSid(tu->User.Sid);
        if ((sid = malloc(n)) != NULL) {
            CopySid(n, sid, tu->User.Sid);
        }
    }
    free(tu);
    CloseHandle(tok);
    return sid;
}

/* pidのプロセスが、このプロセスと同じユーザーか */
static int SameUserProcess(ULONG pid)
{
    HANDLE proc, tok;
    DWORD len = 0;
    TOKEN_USER *tu = NULL;
    PSID mine = MySid();
    int same = 0;
    if (!mine) {
        return 0;
    }
    proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (proc && OpenProcessToken(proc, TOKEN_QUERY, &tok)) {
        GetTokenInformation(tok, TokenUser, NULL, 0, &len);
        if ((tu = (TOKEN_USER *)malloc(len)) != NULL && GetTokenInformation(tok, TokenUser, tu, len, &len)) {
            same = EqualSid(tu->User.Sid, mine) != 0;
        }
        CloseHandle(tok);
    }
    if (proc) {
        CloseHandle(proc);
    }
    free(tu);
    free(mine);
    return same;
}

/* 本人だけが使えるセキュリティ記述子 */
static PSECURITY_DESCRIPTOR OwnerOnly(void)
{
    PSID sid = MySid();
    LPWSTR s = NULL;
    wchar_t sddl[256];
    PSECURITY_DESCRIPTOR sd = NULL;
    if (!sid) {
        return NULL;
    }
    if (ConvertSidToStringSidW(sid, &s)) {
        _snwprintf(sddl, sizeof sddl / sizeof sddl[0], L"D:P(A;;GA;;;%ls)", s);
        sddl[sizeof sddl / sizeof sddl[0] - 1] = L'\0';
        ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &sd, NULL);
        LocalFree(s);
    }
    free(sid);
    return sd;
}

/* ---------------------------------------------------------------- サーバー */

static void Poll(ClientData cd);

/* 次の接続を待ち始める */
static void Await(TuiIpcServer *s)
{
    s->connected = 0;
    ResetEvent(s->ov.hEvent);
    if (!ConnectNamedPipe(s->pipe, &s->ov) && GetLastError() == ERROR_PIPE_CONNECTED) {
        SetEvent(s->ov.hEvent);   /* 呼ぶ前につながっていた */
    }
}

static void Disconnected(TuiIpcServer *s, int notify)
{
    s->conn.pipe = INVALID_HANDLE_VALUE;
    DisconnectNamedPipe(s->pipe);
    if (notify) {
        s->h.closed(s->cd, &s->conn);
    }
    Await(s);
}

static void Poll(ClientData cd)
{
    TuiIpcServer *s = (TuiIpcServer *)cd;
    s->timer = NULL;
    if (!s->connected) {
        DWORD n;
        if (WaitForSingleObject(s->ov.hEvent, 0) == WAIT_OBJECT_0 && GetOverlappedResult(s->pipe, &s->ov, &n, FALSE)) {
            ULONG pid = 0;
            if (!GetNamedPipeClientProcessId(s->pipe, &pid) || !SameUserProcess(pid)) {
                Disconnected(s, 0);   /* ほかのユーザーには、何も返さずに切る */
            } else {
                s->connected = 1;
                s->conn.pipe = s->pipe;
                s->h.accepted(s->cd, &s->conn);
            }
        }
    }
    while (s->connected) {
        DWORD avail = 0, got = 0;
        char buf[4096];
        OVERLAPPED ov;
        if (!PeekNamedPipe(s->pipe, NULL, 0, NULL, &avail, NULL)) {
            Disconnected(s, 1);
            break;
        }
        if (avail == 0) {
            break;
        }
        memset(&ov, 0, sizeof ov);
        ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
        if (!ReadFile(s->pipe, buf, avail < sizeof buf ? avail : sizeof buf, NULL, &ov) &&
            GetLastError() != ERROR_IO_PENDING) {
            CloseHandle(ov.hEvent);
            Disconnected(s, 1);
            break;
        }
        if (!GetOverlappedResult(s->pipe, &ov, &got, TRUE)) {
            CloseHandle(ov.hEvent);
            Disconnected(s, 1);
            break;
        }
        CloseHandle(ov.hEvent);
        s->h.received(s->cd, &s->conn, buf, got);
    }
    s->timer = Tcl_CreateTimerHandler(POLL_MS, Poll, s);
}

TuiIpcServer *TuiIpc_Listen(const char *name, const TuiIpcHandlers *h, void *cd, char *err, size_t errlen)
{
    wchar_t path[400];
    SECURITY_ATTRIBUTES sa;
    TuiIpcServer *s;
    if (!PipeName(name, path, sizeof path / sizeof path[0], err, errlen)) {
        return NULL;
    }
    s = (TuiIpcServer *)ckalloc(sizeof *s);
    memset(s, 0, sizeof *s);
    s->sd = OwnerOnly();
    if (!s->sd) {
        Error(err, errlen, "cannot make the pipe private", GetLastError());
        ckfree(s);
        return NULL;
    }
    sa.nLength = sizeof sa;
    sa.lpSecurityDescriptor = s->sd;
    sa.bInheritHandle = FALSE;
    /* FIRST_PIPE_INSTANCE: 先に同じ名前で作られていたら失敗する(乗っ取りを防ぐ)。同時につなげるのは1つだけ */
    s->pipe = CreateNamedPipeW(path, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                               PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, BUFSIZE,
                               BUFSIZE, 0, &sa);
    if (s->pipe == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        if (e == ERROR_ACCESS_DENIED || e == ERROR_PIPE_BUSY) {
            snprintf(err, errlen, "the name \"%s\" is already in use", name);
        } else {
            Error(err, errlen, "cannot listen", e);
        }
        LocalFree(s->sd);
        ckfree(s);
        return NULL;
    }
    s->ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    s->conn.pipe = INVALID_HANDLE_VALUE;
    s->conn.server = s;
    s->h = *h;
    s->cd = cd;
    Await(s);
    s->timer = Tcl_CreateTimerHandler(POLL_MS, Poll, s);
    return s;
}

void TuiIpc_Stop(TuiIpcServer *s)
{
    if (s->timer) {
        Tcl_DeleteTimerHandler(s->timer);
    }
    CancelIo(s->pipe);
    DisconnectNamedPipe(s->pipe);
    CloseHandle(s->pipe);
    CloseHandle(s->ov.hEvent);
    LocalFree(s->sd);
    ckfree(s);
}

int TuiIpc_Send(TuiIpcConn *c, const char *data, size_t n)
{
    while (n > 0) {
        DWORD put = 0, want = n > BUFSIZE ? BUFSIZE : (DWORD)n;
        BOOL ok;
        if (c->pipe == INVALID_HANDLE_VALUE) {
            return 0;
        }
        if (c->server) {
            OVERLAPPED ov;
            memset(&ov, 0, sizeof ov);
            ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
            ok = WriteFile(c->pipe, data, want, NULL, &ov) || GetLastError() == ERROR_IO_PENDING;
            ok = ok && GetOverlappedResult(c->pipe, &ov, &put, TRUE);
            CloseHandle(ov.hEvent);
        } else {
            ok = WriteFile(c->pipe, data, want, &put, NULL);
        }
        if (!ok || put == 0) {
            return 0;
        }
        data += put;
        n -= put;
    }
    return 1;
}

void TuiIpc_Close(TuiIpcConn *c)
{
    if (c->server) {
        if (c->pipe != INVALID_HANDLE_VALUE) {
            FlushFileBuffers(c->pipe);   /* 断る返事を読ませてから切る */
            Disconnected(c->server, 0);
        }
        return;
    }
    CloseHandle(c->pipe);
    ckfree(c);
}

/* ---------------------------------------------------------------- クライアント */

TuiIpcConn *TuiIpc_Connect(const char *name, char *err, size_t errlen)
{
    wchar_t path[400];
    HANDLE p;
    ULONG pid = 0;
    TuiIpcConn *c;
    if (!PipeName(name, path, sizeof path / sizeof path[0], err, errlen)) {
        return NULL;
    }
    /* SECURITY_IDENTIFICATION: 相手に、こちらになりすました操作をさせない */
    p = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                    SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
    /* 前の接続が切れたばかりで、待ち受け側がまだ次を待っていないこともある。少しだけ待ってやり直す */
    if (p == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PIPE_BUSY && WaitNamedPipeW(path, 1000)) {
        p = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                        SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
    }
    if (p == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        if (e == ERROR_FILE_NOT_FOUND) {
            snprintf(err, errlen, "no program is accepting attach as \"%s\"", name);
        } else if (e == ERROR_PIPE_BUSY) {
            snprintf(err, errlen, "cannot attach to \"%s\": another client is attached", name);
        } else {
            Error(err, errlen, "cannot attach", e);
        }
        return NULL;
    }
    if (!GetNamedPipeServerProcessId(p, &pid) || !SameUserProcess(pid)) {
        CloseHandle(p);
        snprintf(err, errlen, "\"%s\" is run by another user", name);
        return NULL;
    }
    c = (TuiIpcConn *)ckalloc(sizeof *c);
    c->pipe = p;
    c->server = NULL;
    return c;
}

int TuiIpc_Recv(TuiIpcConn *c, char *buf, size_t n)
{
    DWORD got = 0;
    if (!ReadFile(c->pipe, buf, (DWORD)n, &got, NULL)) {
        return GetLastError() == ERROR_BROKEN_PIPE ? 0 : -1;
    }
    return (int)got;
}

void TuiIpc_List(void (*fn)(void *cd, const char *name), void *cd)
{
    wchar_t prefix[300];
    const wchar_t *mine;
    size_t plen, skip = wcslen(L"\\\\.\\pipe\\");
    WIN32_FIND_DATAW fd;
    HANDLE f;
    if (!Prefix(prefix, sizeof prefix / sizeof prefix[0])) {
        return;
    }
    mine = prefix + skip;   /* 一覧に出るのは \\.\pipe\ より後ろ */
    plen = wcslen(mine);
    f = FindFirstFileW(L"\\\\.\\pipe\\*", &fd);
    if (f == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        if (_wcsnicmp(fd.cFileName, mine, plen) == 0) {
            char name[128];
            Utf8(fd.cFileName + plen, name, sizeof name);
            if (TuiIpc_ValidName(name)) {
                fn(cd, name);
            }
        }
    } while (FindNextFileW(f, &fd));
    FindClose(f);
}

char *TuiIpc_ReadSecret(const char *prompt)
{
    HANDLE in = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                            OPEN_EXISTING, 0, NULL);
    HANDLE out = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                             OPEN_EXISTING, 0, NULL);
    wchar_t wbuf[512], wprompt[256];
    DWORD mode = 0, got = 0, put;
    char *res = NULL;
    if (in == INVALID_HANDLE_VALUE || out == INVALID_HANDLE_VALUE || !GetConsoleMode(in, &mode)) {
        if (in != INVALID_HANDLE_VALUE) {
            CloseHandle(in);
        }
        if (out != INVALID_HANDLE_VALUE) {
            CloseHandle(out);
        }
        return NULL;
    }
    if (MultiByteToWideChar(CP_UTF8, 0, prompt, -1, wprompt, sizeof wprompt / sizeof wprompt[0]) > 0) {
        WriteConsoleW(out, wprompt, (DWORD)wcslen(wprompt), &put, NULL);
    }
    SetConsoleMode(in, (mode & ~(DWORD)ENABLE_ECHO_INPUT) | ENABLE_LINE_INPUT | ENABLE_PROCESSED_INPUT);
    if (ReadConsoleW(in, wbuf, sizeof wbuf / sizeof wbuf[0] - 1, &got, NULL)) {
        int n;
        wbuf[got] = L'\0';
        wbuf[wcscspn(wbuf, L"\r\n")] = L'\0';
        n = WideCharToMultiByte(CP_UTF8, 0, wbuf, -1, NULL, 0, NULL, NULL);
        if (n > 0 && (res = (char *)malloc((size_t)n)) != NULL) {
            WideCharToMultiByte(CP_UTF8, 0, wbuf, -1, res, n, NULL, NULL);
        }
    }
    SetConsoleMode(in, mode);
    WriteConsoleW(out, L"\r\n", 2, &put, NULL);
    SecureZeroMemory(wbuf, sizeof wbuf);
    CloseHandle(in);
    CloseHandle(out);
    return res;
}
