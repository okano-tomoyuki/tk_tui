/*
 * tuitk_attach.c -- 動いているアプリに、同じマシンの別の端末からつなぎ、コマンドを実行する
 *
 * アプリ側:
 *   tuitk::attach listen 名前 ?-auth password|none|generate? ?-password パスワード?
 *   tuitk::attach stop
 *   tuitk::attach status        {listening 0|1 name 名前 attached 0|1 auth 方式}
 * つなぐ側(終わるまで待つ):
 *   tuitk::attach list          このユーザーが待ち受けている名前
 *   tuitk::attach connect 名前  {ハンドル 言語 認証の方式 アプリの名前}
 *   tuitk::attach login ハンドル パスワード
 *   tuitk::attach send ハンドル ソース    {ok|error 出力 続きが要るか}
 *   tuitk::attach disconnect ハンドル
 *   tuitk::attach secret 案内   端末から表示せずに読む(パスワード)
 *   tuitk::attach terminal      標準入力と標準出力が端末なら1
 *
 * やり取りは「種類 長さ\n中身」の並び(中身はUTF-8)。
 *   アプリ → HELLO {tuitk-attach 1 言語 認証の方式 アプリの名前}、BUSY 理由、OK、DENY 理由、RESULT {状態 出力 続き}
 *   つなぐ側 → AUTH パスワード、EVAL ソース
 * 評価は、コンソールと同じ ::tuitk::console::evaluator で、イベントループの合間に1つずつ行う。
 * 同じユーザーかはOSに確かめる(ipc.h)。パスワードを間違えたら1秒待たせて切り、5回続いたら1分受け付けない。
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tuitk_int.h"
#include "platform/ipc.h"
#include "platform/platform.h"

#define MAX_FRAME (16 * 1024 * 1024)
#define MAX_UNAUTHED 1024          /* 認証の前に受け取る中身の上限 */
#define LOCK_FAILURES 5
#define LOCK_SECONDS 60
#define SHOW_PASSWORD_MS 120000    /* 自動生成したパスワードを画面に出しておく時間 */

enum { AUTH_PASSWORD, AUTH_NONE };

static const char *const authNames[] = {"password", "none"};

typedef struct Client {
    int serial;
    TuiIpcConn *conn;
    Tcl_DString in;
    int authed;
    int closing;                   /* 断る返事を送るのを待っている */
} Client;

static struct {
    App *app;
    TuiIpcServer *server;
    char name[48];
    int auth;
    char password[256];
    int showPassword;              /* 自動生成したパスワードを画面に出している */
    Tcl_TimerToken hideTimer;
    Client *client;
    int clientSerial;
    int failures;
    Tcl_Time lockedUntil;
    Tcl_Obj *queue;                /* 評価を待っているソース */
    int evaluating;
    Tcl_TimerToken retry;
    int exitHandler;
} S;

/* ------------------------------------------------------------ 画面の表示 */

static void UpdateNote(void)
{
    App *app = S.app;
    if (!app) {
        return;
    }
    if (S.client && S.client->authed) {
        snprintf(app->attachNote, sizeof app->attachNote, " attached ");
    } else if (S.server && S.showPassword) {
        snprintf(app->attachNote, sizeof app->attachNote, " attach password: %.40s ",
                 S.password);   /* 自動生成したものは12文字 */
    } else {
        app->attachNote[0] = '\0';
    }
    TuiApp_Redraw(app);
}

static void HidePassword(ClientData cd)
{
    (void)cd;
    S.hideTimer = NULL;
    S.showPassword = 0;
    UpdateNote();
}

/* ------------------------------------------------------------ やり取り */

static int SendFrame(TuiIpcConn *c, const char *type, const char *data, size_t n)
{
    char head[64];
    int len = snprintf(head, sizeof head, "%s %lu\n", type, (unsigned long)n);
    return TuiIpc_Send(c, head, (size_t)len) && (n == 0 || TuiIpc_Send(c, data, n));
}

/* bufの先頭に1つ揃っていれば、種類と中身を取り出し、使った長さを返す。足りなければ0、壊れていれば-1 */
static long ParseFrame(const char *buf, size_t n, char *type, size_t typelen, const char **data, size_t *len,
                       size_t limit)
{
    const char *nl = memchr(buf, '\n', n < 64 ? n : 64);
    char head[64];
    unsigned long size;
    if (!nl) {
        return n >= 64 ? -1 : 0;
    }
    memcpy(head, buf, (size_t)(nl - buf));
    head[nl - buf] = '\0';
    if (sscanf(head, "%15s %lu", type, &size) != 2 || strlen(type) >= typelen || size > limit) {
        return -1;
    }
    if ((size_t)(nl - buf) + 1 + size > n) {
        return 0;
    }
    *data = nl + 1;
    *len = size;
    return (long)((size_t)(nl - buf) + 1 + size);
}

/* ------------------------------------------------------------ アプリ側 */

static void DropClient(void)
{
    Client *cl = S.client;
    if (!cl) {
        return;
    }
    S.client = NULL;
    if (cl->conn) {
        TuiIpc_Close(cl->conn);
    }
    Tcl_DStringFree(&cl->in);
    ckfree(cl);
    if (S.queue) {
        Tcl_SetListObj(S.queue, 0, NULL);
    }
    UpdateNote();
}

static void Deny(ClientData cd)
{
    Client *cl = S.client;
    if (!cl || cl->serial != (int)(intptr_t)cd) {
        return;   /* 待っている間に、相手が切った */
    }
    SendFrame(cl->conn, "DENY", "wrong password", 14);
    DropClient();
}

static int Locked(void)
{
    Tcl_Time now;
    Tcl_GetTime(&now);
    return now.sec < S.lockedUntil.sec;
}

/* 長さも中身も、違いに関わらず同じ時間をかけて比べる */
static int SameSecret(const char *a, size_t na, const char *b)
{
    size_t nb = strlen(b), i, n = na > nb ? na : nb;
    unsigned diff = (unsigned)(na ^ nb);
    for (i = 0; i < n; i++) {
        unsigned char x = i < na ? (unsigned char)a[i] : 0, y = i < nb ? (unsigned char)b[i] : 0;
        diff |= (unsigned)(x ^ y);
    }
    return diff == 0;
}

static void Login(Client *cl, const char *data, size_t n)
{
    if (Locked()) {
        SendFrame(cl->conn, "DENY", "too many wrong passwords: try again later", 41);
        DropClient();
        return;
    }
    if (S.auth == AUTH_NONE || SameSecret(data, n, S.password)) {
        S.failures = 0;
        cl->authed = 1;
        SendFrame(cl->conn, "OK", NULL, 0);
        if (S.showPassword) {
            S.showPassword = 0;   /* 1度つながったら、もう出しておかない */
        }
        UpdateNote();
        return;
    }
    if (++S.failures >= LOCK_FAILURES) {
        Tcl_GetTime(&S.lockedUntil);
        S.lockedUntil.sec += LOCK_SECONDS;
        S.failures = 0;
    }
    cl->closing = 1;
    Tcl_CreateTimerHandler(1000, Deny, (ClientData)(intptr_t)cl->serial);
}

static void ProcessQueue(ClientData cd);

static void Schedule(int ms)
{
    if (!S.retry) {
        S.retry = Tcl_CreateTimerHandler(ms, ProcessQueue, NULL);
    }
}

static void ProcessQueue(ClientData cd)
{
    Tcl_Interp *interp;
    Tcl_Obj *cmd, *src, *res;
    Tcl_Size n;
    int code;
    (void)cd;
    S.retry = NULL;
    if (!S.app || !S.queue || !S.client) {
        return;
    }
    if (Tcl_ListObjLength(NULL, S.queue, &n) != TCL_OK || n == 0) {
        return;
    }
    if (S.evaluating) {
        Schedule(50);   /* 評価の中の入れ子のイベントループからは、次を始めない */
        return;
    }
    interp = S.app->interp;
    Tcl_ListObjIndex(NULL, S.queue, 0, &src);
    Tcl_IncrRefCount(src);
    Tcl_ListObjReplace(NULL, S.queue, 0, 1, 0, NULL);
    cmd = Tcl_NewListObj(0, NULL);
    Tcl_ListObjAppendElement(NULL, cmd, Tcl_NewStringObj("::tuitk::attach::Evaluate", -1));
    Tcl_ListObjAppendElement(NULL, cmd, src);
    Tcl_IncrRefCount(cmd);
    S.evaluating = 1;
    Tcl_Preserve(interp);
    code = Tcl_EvalObjEx(interp, cmd, TCL_EVAL_GLOBAL);
    S.evaluating = 0;
    res = Tcl_GetObjResult(interp);
    Tcl_IncrRefCount(res);
    Tcl_ResetResult(interp);
    Tcl_Release(interp);
    Tcl_DecrRefCount(cmd);
    if (code == TCL_OK && strcmp(Tcl_GetString(res), "busy") == 0) {
        /* コンソールで評価している最中。後でやり直す */
        Tcl_ListObjReplace(NULL, S.queue, 0, 0, 1, &src);
        Schedule(50);
    } else if (S.client) {
        Tcl_Obj *reply = res;
        if (code != TCL_OK) {
            reply = Tcl_NewListObj(0, NULL);
            Tcl_ListObjAppendElement(NULL, reply, Tcl_NewStringObj("error", -1));
            Tcl_ListObjAppendElement(NULL, reply, res);
            Tcl_ListObjAppendElement(NULL, reply, Tcl_NewIntObj(0));
        }
        Tcl_IncrRefCount(reply);
        {
            Tcl_Size len;
            const char *s = Tcl_GetStringFromObj(reply, &len);
            if (!SendFrame(S.client->conn, "RESULT", s, (size_t)len)) {
                DropClient();
            }
        }
        Tcl_DecrRefCount(reply);
        if (S.queue) {
            Schedule(0);
        }
    }
    Tcl_DecrRefCount(res);
    Tcl_DecrRefCount(src);
}

static void Handle(Client *cl, const char *type, const char *data, size_t n)
{
    if (strcmp(type, "AUTH") == 0 && !cl->authed && !cl->closing) {
        Login(cl, data, n);
    } else if (strcmp(type, "EVAL") == 0 && cl->authed) {
        Tcl_ListObjAppendElement(NULL, S.queue, Tcl_NewStringObj(data, (Tcl_Size)n));
        Schedule(0);
    } else if (!cl->closing) {
        DropClient();   /* 順番の違う要求は、つなぎ直してもらう */
    }
}

static void OnAccepted(void *cd, TuiIpcConn *c)
{
    Client *cl;
    Tcl_Obj *hello;
    Tcl_Size len;
    const char *s;
    (void)cd;
    if (S.client) {
        SendFrame(c, "BUSY", "another client is attached", 26);
        TuiIpc_Close(c);
        return;
    }
    cl = (Client *)ckalloc(sizeof *cl);
    memset(cl, 0, sizeof *cl);
    cl->conn = c;
    cl->serial = ++S.clientSerial;
    Tcl_DStringInit(&cl->in);
    S.client = cl;
    hello = Tcl_NewListObj(0, NULL);
    Tcl_ListObjAppendElement(NULL, hello, Tcl_NewStringObj("tuitk-attach", -1));
    Tcl_ListObjAppendElement(NULL, hello, Tcl_NewIntObj(1));
    s = Tcl_GetVar(S.app->interp, "::tuitk::console::language", TCL_GLOBAL_ONLY);
    Tcl_ListObjAppendElement(NULL, hello, Tcl_NewStringObj(s ? s : "tcl", -1));
    Tcl_ListObjAppendElement(NULL, hello, Tcl_NewStringObj(authNames[S.auth], -1));
    Tcl_ListObjAppendElement(NULL, hello, Tcl_NewStringObj(S.app->appName, -1));
    Tcl_IncrRefCount(hello);
    s = Tcl_GetStringFromObj(hello, &len);
    if (!SendFrame(c, "HELLO", s, (size_t)len)) {
        DropClient();
    } else if (S.auth == AUTH_NONE) {
        cl->authed = 1;   /* パスワードなしでは、つないだらすぐ使える */
        UpdateNote();
    }
    Tcl_DecrRefCount(hello);
}

static void OnReceived(void *cd, TuiIpcConn *c, const char *data, size_t n)
{
    Client *cl = S.client;
    (void)cd;
    if (!cl || cl->conn != c) {
        return;
    }
    Tcl_DStringAppend(&cl->in, data, (Tcl_Size)n);
    for (;;) {
        char type[16];
        const char *body;
        size_t len;
        long used = ParseFrame(Tcl_DStringValue(&cl->in), (size_t)Tcl_DStringLength(&cl->in), type, sizeof type, &body,
                               &len, cl->authed ? MAX_FRAME : MAX_UNAUTHED);
        if (used < 0) {
            DropClient();
            return;
        }
        if (used == 0) {
            return;
        }
        {
            /* Handleの中でcl(とその中身)が消えることがあるので、写してから渡す */
            char *copy = (char *)ckalloc(len + 1);
            memcpy(copy, body, len);
            copy[len] = '\0';
            {
                Tcl_DString rest;
                Tcl_DStringInit(&rest);
                Tcl_DStringAppend(&rest, Tcl_DStringValue(&cl->in) + used, Tcl_DStringLength(&cl->in) - used);
                Tcl_DStringFree(&cl->in);
                Tcl_DStringAppend(&cl->in, Tcl_DStringValue(&rest), Tcl_DStringLength(&rest));
                Tcl_DStringFree(&rest);
            }
            Handle(cl, type, copy, len);
            ckfree(copy);
        }
        if (S.client != cl) {
            return;
        }
    }
}

static void OnClosed(void *cd, TuiIpcConn *c)
{
    (void)cd;
    if (S.client && S.client->conn == c) {
        S.client->conn = NULL;
        DropClient();
    }
}

static const TuiIpcHandlers handlers = {OnAccepted, OnReceived, OnClosed};

static void Stop(void)
{
    DropClient();
    if (S.server) {
        TuiIpc_Stop(S.server);
        S.server = NULL;
    }
    if (S.hideTimer) {
        Tcl_DeleteTimerHandler(S.hideTimer);
        S.hideTimer = NULL;
    }
    if (S.retry) {
        Tcl_DeleteTimerHandler(S.retry);
        S.retry = NULL;
    }
    S.showPassword = 0;
    memset(S.password, 0, sizeof S.password);
    UpdateNote();
}

static void ExitHandler(ClientData cd)
{
    (void)cd;
    S.app = NULL;
    if (S.server) {
        TuiIpc_Stop(S.server);   /* macOSでは、ソケットのファイルを消す */
        S.server = NULL;
    }
}

static void Generate(char *out, size_t n)
{
    static const char alphabet[] = "23456789abcdefghjkmnpqrstuvwxyz";   /* 見間違えやすい文字は除く */
    unsigned char r[12];
    size_t i;
    if (!TuiPlatform_Random(r, sizeof r)) {
        out[0] = '\0';
        return;
    }
    for (i = 0; i < sizeof r && i + 1 < n; i++) {
        out[i] = alphabet[r[i] % (sizeof alphabet - 1)];
    }
    out[i] = '\0';
}

static int Listen(App *app, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const opts[] = {"-auth", "-password", NULL};
    static const char *const modes[] = {"password", "none", "generate", NULL};
    const char *name, *password = NULL;
    int i, mode = 0, k;
    char err[256];

    if (objc < 3 || objc % 2 == 0) {
        Tcl_WrongNumArgs(interp, 2, objv, "name ?-auth password|none|generate? ?-password password?");
        return TCL_ERROR;
    }
    name = Tcl_GetString(objv[2]);
    for (i = 3; i < objc; i += 2) {
        if (Tcl_GetIndexFromObj(interp, objv[i], opts, "option", 0, &k) != TCL_OK) {
            return TCL_ERROR;
        }
        if (k == 0) {
            if (Tcl_GetIndexFromObj(interp, objv[i + 1], modes, "auth", 0, &mode) != TCL_OK) {
                return TCL_ERROR;
            }
        } else {
            password = Tcl_GetString(objv[i + 1]);
        }
    }
    if (S.server) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj("already accepting attach", -1));
        return TCL_ERROR;
    }
    if (mode == 0 && (!password || !*password)) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj("attach needs a password: set TUITK_ATTACH_PASSWORD or "
                                                  "TUITK_ATTACH_PASSWORD_FILE, or set TUITK_ATTACH_AUTH to "
                                                  "generate or none",
                                                  -1));
        return TCL_ERROR;
    }
    if (password && strlen(password) >= sizeof S.password) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj("the password is too long", -1));
        return TCL_ERROR;
    }
    S.app = app;
    S.server = TuiIpc_Listen(name, &handlers, NULL, err, sizeof err);
    if (!S.server) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj(err, -1));
        return TCL_ERROR;
    }
    snprintf(S.name, sizeof S.name, "%s", name);
    S.auth = mode == 1 ? AUTH_NONE : AUTH_PASSWORD;
    S.failures = 0;
    S.lockedUntil.sec = 0;
    if (mode == 2) {
        Generate(S.password, sizeof S.password);
        S.showPassword = 1;
        S.hideTimer = Tcl_CreateTimerHandler(SHOW_PASSWORD_MS, HidePassword, NULL);
    } else {
        snprintf(S.password, sizeof S.password, "%s", password ? password : "");
    }
    if (!S.queue) {
        S.queue = Tcl_NewListObj(0, NULL);
        Tcl_IncrRefCount(S.queue);
    }
    if (!S.exitHandler) {
        Tcl_CreateExitHandler(ExitHandler, NULL);
        S.exitHandler = 1;
    }
    UpdateNote();
    return TCL_OK;
}

/* ------------------------------------------------------------ つなぐ側 */

typedef struct Remote {
    TuiIpcConn *conn;
    Tcl_DString in;
} Remote;

static Tcl_HashTable remotes;
static int remotesInit, remoteSerial;

static Remote *GetRemote(Tcl_Interp *interp, Tcl_Obj *o)
{
    Tcl_HashEntry *e = remotesInit ? Tcl_FindHashEntry(&remotes, Tcl_GetString(o)) : NULL;
    if (!e) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("no attach connection \"%s\"", Tcl_GetString(o)));
        return NULL;
    }
    return (Remote *)Tcl_GetHashValue(e);
}

static void FreeRemote(Tcl_Obj *handle)
{
    Tcl_HashEntry *e = Tcl_FindHashEntry(&remotes, Tcl_GetString(handle));
    if (e) {
        Remote *r = (Remote *)Tcl_GetHashValue(e);
        TuiIpc_Close(r->conn);
        Tcl_DStringFree(&r->in);
        ckfree(r);
        Tcl_DeleteHashEntry(e);
    }
}

/* 1つ受け取る。typeと中身(objに入れる)。閉じられたり壊れていたりしたらエラー */
static int ReadFrame(Tcl_Interp *interp, Remote *r, char *type, Tcl_Obj **body)
{
    for (;;) {
        const char *data;
        size_t len;
        char buf[4096];
        int got;
        long used =
            ParseFrame(Tcl_DStringValue(&r->in), (size_t)Tcl_DStringLength(&r->in), type, 16, &data, &len, MAX_FRAME);
        if (used < 0) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj("the program sent a broken reply", -1));
            return TCL_ERROR;
        }
        if (used > 0) {
            *body = Tcl_NewStringObj(data, (Tcl_Size)len);
            {
                Tcl_DString rest;
                Tcl_DStringInit(&rest);
                Tcl_DStringAppend(&rest, Tcl_DStringValue(&r->in) + used, Tcl_DStringLength(&r->in) - used);
                Tcl_DStringFree(&r->in);
                Tcl_DStringAppend(&r->in, Tcl_DStringValue(&rest), Tcl_DStringLength(&rest));
                Tcl_DStringFree(&rest);
            }
            return TCL_OK;
        }
        got = TuiIpc_Recv(r->conn, buf, sizeof buf);
        if (got <= 0) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj("the program closed the connection", -1));
            return TCL_ERROR;
        }
        Tcl_DStringAppend(&r->in, buf, got);
    }
}

static int Connect(Tcl_Interp *interp, Tcl_Obj *name)
{
    char err[256], type[16], key[32];
    Remote *r;
    Tcl_Obj *body, *res;
    TuiIpcConn *c = TuiIpc_Connect(Tcl_GetString(name), err, sizeof err);
    Tcl_HashEntry *e;
    int isNew;
    if (!c) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj(err, -1));
        return TCL_ERROR;
    }
    if (!remotesInit) {
        Tcl_InitHashTable(&remotes, TCL_STRING_KEYS);
        remotesInit = 1;
    }
    r = (Remote *)ckalloc(sizeof *r);
    r->conn = c;
    Tcl_DStringInit(&r->in);
    snprintf(key, sizeof key, "attach%d", ++remoteSerial);
    e = Tcl_CreateHashEntry(&remotes, key, &isNew);
    Tcl_SetHashValue(e, r);
    if (ReadFrame(interp, r, type, &body) != TCL_OK) {
        FreeRemote(Tcl_NewStringObj(key, -1));
        return TCL_ERROR;
    }
    Tcl_IncrRefCount(body);
    if (strcmp(type, "HELLO") != 0) {
        Tcl_SetObjResult(interp,
                         strcmp(type, "BUSY") == 0
                             ? Tcl_ObjPrintf("cannot attach to \"%s\": %s", Tcl_GetString(name), Tcl_GetString(body))
                             : Tcl_NewStringObj("the program sent an unexpected reply", -1));
        Tcl_DecrRefCount(body);
        FreeRemote(Tcl_NewStringObj(key, -1));
        return TCL_ERROR;
    }
    {
        Tcl_Size n;
        Tcl_Obj **v;
        if (Tcl_ListObjGetElements(NULL, body, &n, &v) != TCL_OK || n < 5 ||
            strcmp(Tcl_GetString(v[0]), "tuitk-attach") != 0) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj("the program does not speak the attach protocol", -1));
            Tcl_DecrRefCount(body);
            FreeRemote(Tcl_NewStringObj(key, -1));
            return TCL_ERROR;
        }
        res = Tcl_NewListObj(0, NULL);
        Tcl_ListObjAppendElement(NULL, res, Tcl_NewStringObj(key, -1));
        Tcl_ListObjAppendElement(NULL, res, v[2]);
        Tcl_ListObjAppendElement(NULL, res, v[3]);
        Tcl_ListObjAppendElement(NULL, res, v[4]);
    }
    Tcl_DecrRefCount(body);
    Tcl_SetObjResult(interp, res);
    return TCL_OK;
}

static int Request(Tcl_Interp *interp, Tcl_Obj *handle, const char *type, Tcl_Obj *payload, const char *expect)
{
    Remote *r = GetRemote(interp, handle);
    Tcl_Size len;
    const char *s;
    char got[16];
    Tcl_Obj *body;
    if (!r) {
        return TCL_ERROR;
    }
    s = Tcl_GetStringFromObj(payload, &len);
    if (!SendFrame(r->conn, type, s, (size_t)len)) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj("the program closed the connection", -1));
        return TCL_ERROR;
    }
    if (ReadFrame(interp, r, got, &body) != TCL_OK) {
        return TCL_ERROR;
    }
    if (strcmp(got, expect) != 0) {
        Tcl_SetObjResult(
            interp, strcmp(got, "DENY") == 0 ? body : Tcl_NewStringObj("the program sent an unexpected reply", -1));
        return TCL_ERROR;
    }
    Tcl_SetObjResult(interp, body);
    return TCL_OK;
}

static void AddName(void *cd, const char *name)
{
    Tcl_Obj *list = (Tcl_Obj *)cd;
    Tcl_ListObjAppendElement(NULL, list, Tcl_NewStringObj(name, -1));
}

/* ------------------------------------------------------------ コマンド */

int TuiAttach_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"listen", "stop",       "status", "list",     "connect", "login",
                                       "send",   "disconnect", "secret", "terminal", NULL};

    enum { LISTEN, STOP, STATUS, LIST, CONNECT, LOGIN, SEND, DISCONNECT, SECRET, TERMINAL };

    static const int argc[] = {-1, 2, 2, 2, 3, 4, 4, 3, 3, 2};
    static const char *const usage[] = {NULL,     "",       "", "", "name", "handle password", "handle source",
                                        "handle", "prompt", ""};
    App *app = (App *)cd;
    int k;

    if (objc < 2) {
        Tcl_WrongNumArgs(interp, 1, objv, "subcommand ?arg ...?");
        return TCL_ERROR;
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "subcommand", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    if (argc[k] >= 0 && objc != argc[k]) {
        Tcl_WrongNumArgs(interp, 2, objv, *usage[k] ? usage[k] : NULL);
        return TCL_ERROR;
    }
    switch (k) {
    case LISTEN:
        return Listen(app, interp, objc, objv);
    case STOP:
        Stop();
        return TCL_OK;
    case STATUS: {
        Tcl_Obj *d = Tcl_NewDictObj();
        Tcl_DictObjPut(NULL, d, Tcl_NewStringObj("listening", -1), Tcl_NewBooleanObj(S.server != NULL));
        Tcl_DictObjPut(NULL, d, Tcl_NewStringObj("name", -1), Tcl_NewStringObj(S.server ? S.name : "", -1));
        Tcl_DictObjPut(NULL, d, Tcl_NewStringObj("attached", -1),
                       Tcl_NewBooleanObj(S.client != NULL && S.client->authed));
        Tcl_DictObjPut(NULL, d, Tcl_NewStringObj("auth", -1), Tcl_NewStringObj(S.server ? authNames[S.auth] : "", -1));
        Tcl_SetObjResult(interp, d);
        return TCL_OK;
    }
    case LIST: {
        Tcl_Obj *list = Tcl_NewListObj(0, NULL);
        TuiIpc_List(AddName, list);
        Tcl_SetObjResult(interp, list);
        return TCL_OK;
    }
    case CONNECT:
        return Connect(interp, objv[2]);
    case LOGIN:
        return Request(interp, objv[2], "AUTH", objv[3], "OK");
    case SEND:
        return Request(interp, objv[2], "EVAL", objv[3], "RESULT");
    case DISCONNECT:
        if (!GetRemote(interp, objv[2])) {
            return TCL_ERROR;
        }
        FreeRemote(objv[2]);
        return TCL_OK;
    case SECRET: {
        char *s = TuiIpc_ReadSecret(Tcl_GetString(objv[2]));
        if (!s) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj("cannot read a password from the terminal", -1));
            return TCL_ERROR;
        }
        Tcl_SetObjResult(interp, Tcl_NewStringObj(s, -1));
        memset(s, 0, strlen(s));
        free(s);
        return TCL_OK;
    }
    case TERMINAL:
        Tcl_SetObjResult(interp, Tcl_NewBooleanObj(TuiPlatform_IsTerminal()));
        return TCL_OK;
    }
    return TCL_OK;
}
