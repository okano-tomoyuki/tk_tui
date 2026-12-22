/*
 * tktui_draw.c -- セルバッファとバックエンドの仲介
 *
 * 毎フレーム全ウィンドウをbackへ描き、frontとの差分だけをバックエンドへ渡す。
 */
#include <stdlib.h>
#include <string.h>
#include "tktui_int.h"
#include "platform/platform.h"

static const TuiBackend *backend;
static int started, atexitDone, scrW, scrH, curX, curY, forceAll;
static TuiCell *back, *front;
static int interval;                 /* 端末へ送る最短の間隔(ミリ秒)。0なら毎回送る */
static Tcl_Time lastSent;
static Tcl_TimerToken sendTimer;
static char *pendingClip;            /* 画面を開く前に頼まれたクリップボードの中身 */
static size_t pendingLen;

static const TuiBackend *FindBackend(const char *name)
{
    int i;
    for (i = 0; tuiBackends[i]; i++)
        if (strcmp(tuiBackends[i]->name, name) == 0) return tuiBackends[i];
    return NULL;
}

int Tktui_SetBackend(const char *name)
{
    const TuiBackend *b = FindBackend(name);
    if (!b || started) return TCL_ERROR;
    backend = b;
    return TCL_OK;
}

static void Allocate(void)
{
    size_t n;
    backend->size(&scrW, &scrH);
    if (scrW < 1) scrW = 1;
    if (scrH < 1) scrH = 1;
    n = (size_t)scrW * (size_t)scrH;
    back = (TuiCell *)ckrealloc((char *)back, n * sizeof(TuiCell));
    front = (TuiCell *)ckrealloc((char *)front, n * sizeof(TuiCell));
    memset(front, 0, n * sizeof(TuiCell));
    memset(back, 0, n * sizeof(TuiCell));
    forceAll = 1;
    if (sendTimer) { Tcl_DeleteTimerHandler(sendTimer); sendTimer = NULL; }   /* 描き直してから送る */
}

int TuiScreen_Ensure(Tcl_Interp *interp, void (*ready)(void))
{
    char err[200] = "";

    if (started) return TCL_OK;
    if (!backend) {
        const char *env = getenv("TKTUI_BACKEND");
        backend = env && *env ? FindBackend(env) : tuiBackends[0];
        if (!backend) {
            if (interp)
                Tcl_SetObjResult(interp, Tcl_ObjPrintf("unknown tktui backend \"%s\"", env));
            return TCL_ERROR;
        }
    }
    if (backend->watches_terminal) TuiPlatform_WatchInput(ready);
    if (backend->start(err, sizeof err) != 0) {
        if (backend->watches_terminal) TuiPlatform_UnwatchInput();
        if (interp)
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("couldn't start tktui display: %s", err));
        return TCL_ERROR;
    }
    started = 1;
    if (!atexitDone) {
        /* Tclを経由しないexit()でも端末を必ず復元する。 */
        atexit(Tktui_Shutdown);
        atexitDone = 1;
    }
    Allocate();
    interval = 0;
    if (backend->watches_terminal) {
        const char *fps = getenv("TKTUI_MAX_FPS");
        int n = fps && *fps ? atoi(fps) : 60;
        interval = n > 0 ? (1000 + n - 1) / n : 0;
    }
    lastSent.sec = lastSent.usec = 0;
    if (pendingClip) {
        if (backend->set_clipboard) backend->set_clipboard(pendingClip, pendingLen);
        ckfree(pendingClip);
        pendingClip = NULL;
    }
    return TCL_OK;
}

/* OSのクリップボードに書く。画面を開く前なら、開いたときに書く。 */
void TuiScreen_SetClipboard(const char *s, size_t n)
{
    if (started) {
        if (backend->set_clipboard) backend->set_clipboard(s, n);
        return;
    }
    if (pendingClip) ckfree(pendingClip);
    pendingClip = ckalloc(n + 1);
    memcpy(pendingClip, s, n);
    pendingLen = n;
}

/* OSのクリップボードの中身(mallocした文字列)。読めなければNULL。 */
char *TuiScreen_GetClipboard(void)
{
    return started && backend->get_clipboard ? backend->get_clipboard() : NULL;
}

int TuiScreen_Started(void) { return started; }

void TuiScreen_Stop(void)
{
    if (!started) return;
    started = 0;
    if (sendTimer) { Tcl_DeleteTimerHandler(sendTimer); sendTimer = NULL; }
    if (backend->watches_terminal) TuiPlatform_UnwatchInput();
    backend->stop();
}

int  Tktui_ScreenIsOpen(void) { return started && backend->watches_terminal; }
void Tktui_Shutdown(void) { TuiScreen_Stop(); }

void TuiScreen_Size(int *w, int *h) { *w = scrW; *h = scrH; }
void TuiScreen_Resized(void) { if (started) Allocate(); }
void TuiScreen_Beep(void) { if (started) backend->beep(); }
int  TuiScreen_Poll(TuiInput *in) { return started && backend->poll(in); }

const TuiCell *TuiScreen_Cell(int x, int y)
{
    if (!front || x < 0 || y < 0 || x >= scrW || y >= scrH) return NULL;
    return &front[y * scrW + x];
}

static void Blank(TuiCell *c, int fg, int bg, int attr)
{
    c->ch = ' ';
    c->width = 1;
    c->attr = (unsigned char)attr;
    c->fg = fg;
    c->bg = bg;
}

void TuiScreen_Begin(void)
{
    int i;
    for (i = 0; i < scrW * scrH; i++)
        Blank(&back[i], TUI_DEFAULT_COLOR, TUI_DEFAULT_COLOR, 0);
    curX = curY = -1;
}

void TuiScreen_SetCursor(int x, int y) { curX = x; curY = y; }

static int Same(const TuiCell *a, const TuiCell *b)
{
    return a->ch == b->ch && a->width == b->width && a->attr == b->attr
        && a->fg == b->fg && a->bg == b->bg;
}

static void Send(void);

static void SendLater(ClientData cd)
{
    (void)cd;
    sendTimer = NULL;
    if (started) Send();
}

/*
 * 1回分の描画を終える。端末へは、前回からinterval以上たっていれば送り、そうでなければ残りの時間の後に
 * まとめて送る(間に描いたものは、最後の内容だけが送られる)。セルへの描画は毎回済んでいるので、
 * updateの直後でも配置や描画の結果は変わらない。
 */
void TuiScreen_End(void)
{
    Tcl_Time now;
    long elapsed;
    if (interval > 0) {
        Tcl_GetTime(&now);
        elapsed = (now.sec - lastSent.sec) * 1000 + (now.usec - lastSent.usec) / 1000;
        if (elapsed >= 0 && elapsed < interval) {
            if (!sendTimer) sendTimer = Tcl_CreateTimerHandler((int)(interval - elapsed), SendLater, NULL);
            return;
        }
    }
    if (sendTimer) { Tcl_DeleteTimerHandler(sendTimer); sendTimer = NULL; }
    Send();
}

static void Send(void)
{
    int x, y;
    if (interval > 0) Tcl_GetTime(&lastSent);
    for (y = 0; y < scrH; y++) {
        TuiCell *b = back + y * scrW, *f = front + y * scrW;
        for (x = 0; x < scrW; ) {
            int s = x, e;
            if (!forceAll && Same(&b[x], &f[x])) { x++; continue; }
            for (e = x + 1; e < scrW && (forceAll || !Same(&b[e], &f[e])); e++) {}
            /* 全角文字の片側だけを送らないよう範囲を広げる。 */
            while (s > 0 && b[s].width == 0) s--;
            while (e < scrW && b[e].width == 0) e++;
            backend->put(s, y, b + s, e - s);
            x = e;
        }
        memcpy(f, b, sizeof(TuiCell) * (size_t)scrW);
    }
    forceAll = 0;
    if (curX >= scrW || curY < 0 || curY >= scrH) curX = -1;
    backend->flush(curX, curY);
}

/* 1セルを書く。全角文字の半分を上書きするときは残り半分を空白にする。 */
static void Store(int x, int y, unsigned int ch, int cw, int fg, int bg, int attr)
{
    TuiCell *row = back + y * scrW;
    if (row[x].width == 0 && x > 0) { row[x - 1].ch = ' '; row[x - 1].width = 1; }
    if (row[x + cw - 1].width == 2 && x + cw < scrW) { row[x + cw].ch = ' '; row[x + cw].width = 1; }
    Blank(&row[x], fg, bg, attr);
    row[x].ch = ch;
    row[x].width = (unsigned char)cw;
    if (cw == 2) {
        Blank(&row[x + 1], fg, bg, attr);
        row[x + 1].width = 0;
    }
}

void TuiDraw_Char(Draw *d, int x, int y, unsigned int ch, int fg, int bg, int attr)
{
    int cw;
    x += d->ox;
    y += d->oy;
    if (y < d->y0 || y >= d->y1) return;
    if (ch < 0x20 || (ch >= 0x7F && ch < 0xA0)) ch = ' ';
    cw = TuiUtf_CharWidth(ch);
    if (cw == 0) return;   /* 結合文字は未対応 */
    if (cw == 2 && (x < d->x0 || x + 1 >= d->x1)) {
        /* 端で切れた全角文字は、見えている半分を空白にする。 */
        if (x + 1 >= d->x0 && x + 1 < d->x1) Store(x + 1, y, ' ', 1, fg, bg, attr);
        if (x >= d->x0 && x < d->x1) Store(x, y, ' ', 1, fg, bg, attr);
        return;
    }
    if (x < d->x0 || x >= d->x1) return;
    Store(x, y, ch, cw, fg, bg, attr);
}

int TuiDraw_Text(Draw *d, int x, int y, const char *s, int bytes, int fg, int bg, int attr)
{
    const char *end = s + bytes;
    int x0 = x;
    while (s < end) {
        unsigned int cp;
        s += TuiUtf_Next(s, end, &cp);
        TuiDraw_Char(d, x, y, cp, fg, bg, attr);
        x += TuiUtf_CharWidth(cp);
    }
    return x - x0;
}

void TuiDraw_Fill(Draw *d, int x, int y, int w, int h, int fg, int bg, int attr)
{
    int i, j;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) TuiDraw_Char(d, x + i, y + j, ' ', fg, bg, attr);
}

void TuiDraw_Box(Draw *d, int x, int y, int w, int h, int relief, int fg, int bg, int attr)
{
    /* 横, 縦, 左上, 右上, 左下, 右下。ridgeは二重線、それ以外は一重線で表す。 */
    static const unsigned int sets[2][6] = {
        {0x2500, 0x2502, 0x250C, 0x2510, 0x2514, 0x2518},
        {0x2550, 0x2551, 0x2554, 0x2557, 0x255A, 0x255D}
    };
    const unsigned int *g = sets[relief == RELIEF_RIDGE];
    int i;
    if (w < 2 || h < 2) return;
    for (i = 1; i < w - 1; i++) {
        TuiDraw_Char(d, x + i, y, g[0], fg, bg, attr);
        TuiDraw_Char(d, x + i, y + h - 1, g[0], fg, bg, attr);
    }
    for (i = 1; i < h - 1; i++) {
        TuiDraw_Char(d, x, y + i, g[1], fg, bg, attr);
        TuiDraw_Char(d, x + w - 1, y + i, g[1], fg, bg, attr);
    }
    TuiDraw_Char(d, x, y, g[2], fg, bg, attr);
    TuiDraw_Char(d, x + w - 1, y, g[3], fg, bg, attr);
    TuiDraw_Char(d, x, y + h - 1, g[4], fg, bg, attr);
    TuiDraw_Char(d, x + w - 1, y + h - 1, g[5], fg, bg, attr);
}
