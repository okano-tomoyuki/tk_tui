/*
 * tuitk_draw.c -- セルバッファとバックエンドの仲介
 *
 * 毎フレーム全ウィンドウをbackへ描き、frontとの差分だけをバックエンドへ渡す。
 */
#include <stdlib.h>
#include <string.h>
#include "tuitk_int.h"
#include "platform/platform.h"

static const TuiBackend *backend;
static int started, atexitDone, scrW, scrH, curX, curY, forceAll;
static TuiCell *back, *front;
static int interval;                 /* 端末へ送る最短の間隔(ミリ秒)。0なら毎回送る */
static Tcl_Time lastSent;
static Tcl_TimerToken sendTimer;
static char *pendingClip;            /* 画面を開く前に頼まれたクリップボードの中身 */
static size_t pendingLen;
static char lastTitle[256];          /* 最後に送った題名 */

static const TuiBackend *FindBackend(const char *name)
{
    int i;
    for (i = 0; tuiBackends[i]; i++) {
        if (strcmp(tuiBackends[i]->name, name) == 0) {
            return tuiBackends[i];
        }
    }
    return NULL;
}

int Tuitk_SetBackend(const char *name)
{
    const TuiBackend *b = FindBackend(name);
    if (!b || started) {
        return TCL_ERROR;
    }
    backend = b;
    return TCL_OK;
}

static void Allocate(void)
{
    size_t n;
    backend->size(&scrW, &scrH);
    if (scrW < 1) {
        scrW = 1;
    }
    if (scrH < 1) {
        scrH = 1;
    }
    n = (size_t)scrW * (size_t)scrH;
    back = (TuiCell *)ckrealloc((char *)back, n * sizeof(TuiCell));
    front = (TuiCell *)ckrealloc((char *)front, n * sizeof(TuiCell));
    memset(front, 0, n * sizeof(TuiCell));
    memset(back, 0, n * sizeof(TuiCell));
    forceAll = 1;
    if (sendTimer) {
        Tcl_DeleteTimerHandler(sendTimer);
        sendTimer = NULL;
    }   /* 描き直してから送る */
}

/* 幅を問い合わせている間に届いた入力は、端末からは読み終えているので、自分で処理を促す。 */
static void (*readyProc)(void);
static int ambiguousChosen;          /* tuitk::ambiguousで指定された */

void TuiScreen_ChooseAmbiguous(int width)
{
    ambiguousChosen = 1;
    TuiUtf_SetAmbiguous(width);
}

static void ReadyLater(ClientData cd)
{
    TUI_UNUSED(cd);
    if (started && readyProc) {
        readyProc();
    }
}

int TuiScreen_Ensure(Tcl_Interp *interp, void (*ready)(void))
{
    char err[512] = "";

    if (started) {
        return TCL_OK;
    }
    if (!backend) {
        const char *env = getenv("TUITK_BACKEND");
        backend = env && *env ? FindBackend(env) : tuiBackends[0];
        if (!backend) {
            if (interp) {
                Tcl_SetObjResult(interp, Tcl_ObjPrintf("unknown tuitk backend \"%s\"", env));
            }
            return TCL_ERROR;
        }
    }
    if (backend->watches_terminal) {
        TuiPlatform_WatchInput(ready);
    } else if (backend->notify) {
        backend->notify(ready);
    }
    if (backend->start(err, sizeof err) != 0) {
        if (backend->watches_terminal) {
            TuiPlatform_UnwatchInput();
        } else if (backend->notify) {
            backend->notify(NULL);
        }
        if (interp) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("couldn't start tuitk display: %s", err));
        }
        return TCL_ERROR;
    }
    started = 1;
    {
        /* 曖昧な幅は、指定(TUITK_AMBIGUOUSかtuitk::ambiguous)が無ければ端末に確かめる */
        const char *a = getenv("TUITK_AMBIGUOUS");
        if (a && (strcmp(a, "1") == 0 || strcmp(a, "2") == 0)) {
            TuiUtf_SetAmbiguous(*a - '0');
        } else if (backend->ambiguous && !ambiguousChosen) {
            TuiUtf_SetAmbiguous(backend->ambiguous());
            readyProc = ready;
            if (backend->watches_terminal) {
                Tcl_DoWhenIdle(ReadyLater, NULL);
            }
        }
    }
    /* 画素で画像を描けるか(sixel)を端末に確かめる。問い合わせの間に届いた入力は、後で処理する */
    TuiGraphics_Start(backend, backend == &tuiHeadlessBackend);
    if (backend->graphics) {
        readyProc = ready;
        if (backend->watches_terminal) {
            Tcl_DoWhenIdle(ReadyLater, NULL);
        }
    }
    if (!atexitDone) {
        /* Tclを経由しないexit()でも端末を必ず復元する。 */
        atexit(Tuitk_Shutdown);
        atexitDone = 1;
    }
    Allocate();
    interval = 0;
    if (backend->watches_terminal || backend->notify) {
        const char *fps = getenv("TUITK_MAX_FPS");
        int n = fps && *fps ? atoi(fps) : 60;
        interval = n > 0 ? (1000 + n - 1) / n : 0;
    }
    lastSent.sec = lastSent.usec = 0;
    if (pendingClip) {
        if (backend->set_clipboard) {
            backend->set_clipboard(pendingClip, pendingLen);
        }
        ckfree(pendingClip);
        pendingClip = NULL;
    }
    return TCL_OK;
}

/* OSのクリップボードに書く。画面を開く前なら、開いたときに書く。 */
void TuiScreen_SetTitle(const char *s)
{
    char clean[sizeof lastTitle];
    size_t i, n = 0;
    const char *env = getenv("TUITK_TITLE");

    if (!started || !backend->set_title || (env && strcmp(env, "off") == 0)) {
        return;
    }
    /* 制御文字(C0、DEL、UTF-8でのC1)は、端末への並びを壊すので除く */
    for (i = 0; s[i] && n < sizeof clean - 4; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c == 0x7f) {
            continue;
        }
        if (c == 0xc2 && (unsigned char)s[i + 1] >= 0x80 && (unsigned char)s[i + 1] < 0xa0) {
            i++;
            continue;
        }
        clean[n++] = (char)c;
    }
    /* 長さで切ったときは、文字の途中で終わらないよう、欠けた最後の文字を除く */
    if (s[i]) {
        size_t k = n;
        while (k > 0 && ((unsigned char)clean[k - 1] & 0xc0) == 0x80) {
            k--;
        }
        if (k > 0 && ((unsigned char)clean[k - 1] & 0xc0) == 0xc0) {
            unsigned char lead = (unsigned char)clean[k - 1];
            size_t need = lead >= 0xf0 ? 4 : lead >= 0xe0 ? 3 : 2;
            if (n - (k - 1) < need) {
                n = k - 1;
            }
        }
    }
    clean[n] = '\0';
    if (strcmp(clean, lastTitle) == 0) {
        return;
    }
    strcpy(lastTitle, clean);
    backend->set_title(clean);
}

void TuiScreen_SetClipboard(const char *s, size_t n)
{
    if (started) {
        if (backend->set_clipboard) {
            backend->set_clipboard(s, n);
        }
        return;
    }
    if (pendingClip) {
        ckfree(pendingClip);
    }
    pendingClip = ckalloc(n + 1);
    memcpy(pendingClip, s, n);
    pendingLen = n;
}

/* OSのクリップボードの中身(mallocした文字列)。読めなければNULL。 */
char *TuiScreen_GetClipboard(void)
{
    return started && backend->get_clipboard ? backend->get_clipboard() : NULL;
}

int TuiScreen_Headless(void)
{
    return started && backend == &tuiHeadlessBackend;
}

int TuiScreen_Started(void)
{
    return started;
}

void TuiScreen_Stop(void)
{
    if (!started) {
        return;
    }
    started = 0;
    lastTitle[0] = '\0';
    if (sendTimer) {
        Tcl_DeleteTimerHandler(sendTimer);
        sendTimer = NULL;
    }
    if (backend->watches_terminal) {
        TuiPlatform_UnwatchInput();
    }
    backend->stop();
    if (backend->notify) {
        backend->notify(NULL);
    }
}

int Tuitk_ScreenIsOpen(void)
{
    return started && backend->watches_terminal;
}

void Tuitk_Shutdown(void)
{
    TuiScreen_Stop();
}

void TuiScreen_Size(int *w, int *h)
{
    *w = scrW;
    *h = scrH;
}

void TuiScreen_Resized(void)
{
    lastTitle[0] = '\0'; /* 一時停止から戻ったときも大きさが変わったことになる。端末の題名は戻っているので送り直す */
    if (started) {
        Allocate();
    }
}

void TuiScreen_Beep(void)
{
    if (started) {
        backend->beep();
    }
}

int TuiScreen_Poll(TuiInput *in)
{
    return started && backend->poll(in);
}

const TuiCell *TuiScreen_Cell(int x, int y)
{
    if (!front || x < 0 || y < 0 || x >= scrW || y >= scrH) {
        return NULL;
    }
    return &front[y * scrW + x];
}

static void Blank(TuiCell *c, int fg, int bg, int attr)
{
    c->ch = ' ';
    c->comb[0] = c->comb[1] = 0;
    c->width = 1;
    c->attr = (unsigned char)attr;
    c->fg = fg;
    c->bg = bg;
}

void TuiScreen_Begin(void)
{
    int i;
    for (i = 0; i < scrW * scrH; i++) {
        Blank(&back[i], TUI_DEFAULT_COLOR, TUI_DEFAULT_COLOR, 0);
    }
    curX = curY = -1;
    TuiGraphics_Begin(scrW, scrH);
}

void TuiScreen_SetCursor(int x, int y)
{
    curX = x;
    curY = y;
}

static int Same(const TuiCell *a, const TuiCell *b)
{
    return a->ch == b->ch && a->comb[0] == b->comb[0] && a->comb[1] == b->comb[1] && a->width == b->width &&
           a->attr == b->attr && a->fg == b->fg && a->bg == b->bg;
}

static void Send(void);

static void SendLater(ClientData cd)
{
    (void)cd;
    sendTimer = NULL;
    if (started) {
        Send();
    }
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
            if (!sendTimer) {
                sendTimer = Tcl_CreateTimerHandler((int)(interval - elapsed), SendLater, NULL);
            }
            return;
        }
    }
    if (sendTimer) {
        Tcl_DeleteTimerHandler(sendTimer);
        sendTimer = NULL;
    }
    Send();
}

static void Send(void)
{
    int x, y;
    if (interval > 0) {
        Tcl_GetTime(&lastSent);
    }
    TuiGraphics_Prepare(back, front, scrW, scrH, forceAll);
    for (y = 0; y < scrH; y++) {
        TuiCell *b = back + y * scrW, *f = front + y * scrW;
        for (x = 0; x < scrW;) {
            int s = x, e;
            if (!forceAll && Same(&b[x], &f[x])) {
                x++;
                continue;
            }
            for (e = x + 1; e < scrW && (forceAll || !Same(&b[e], &f[e])); e++) {
            }
            /* 全角文字の片側だけを送らないよう範囲を広げる。 */
            while (s > 0 && b[s].width == 0) {
                s--;
            }
            while (e < scrW && b[e].width == 0) {
                e++;
            }
            backend->put(s, y, b + s, e - s);
            TuiGraphics_Sent(s, y, e - s);
            x = e;
        }
        memcpy(f, b, sizeof(TuiCell) * (size_t)scrW);
    }
    TuiGraphics_Emit(backend);
    forceAll = 0;
    if (curX >= scrW || curY < 0 || curY >= scrH) {
        curX = -1;
    }
    backend->flush(curX, curY);
}

/* 1セルを書く。全角文字の半分を上書きするときは残り半分を空白にする。 */
static void Store(int x, int y, unsigned int ch, int cw, int fg, int bg, int attr)
{
    TuiCell *row = back + y * scrW;
    if (tuiGraphicsOn) {
        TuiGraphics_Overwritten(x, y);
        if (cw == 2) {
            TuiGraphics_Overwritten(x + 1, y);
        }
    }
    /* 全角文字の片側を上書きするときは、残る側を空白にする */
    if (row[x].width == 0 && x > 0) {
        Blank(&row[x - 1], row[x - 1].fg, row[x - 1].bg, row[x - 1].attr);
    }
    if (row[x + cw - 1].width == 2 && x + cw < scrW) {
        Blank(&row[x + cw], row[x + cw].fg, row[x + cw].bg, row[x + cw].attr);
    }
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
    if (y < d->y0 || y >= d->y1) {
        return;
    }
    if (ch < 0x20 || (ch >= 0x7F && ch < 0xA0)) {
        ch = ' ';
    }
    cw = TuiUtf_CharWidth(ch);
    if (cw == 0) {
        /* 結合文字は、左の文字(全角なら2つ左)のセルに重ねる。絵文字をつなぐ文字などは捨てる */
        TuiCell *c;
        unsigned int composed;
        if (!TuiUtf_IsCombining(ch) || x - 1 < d->x0 || x - 1 >= d->x1 || x - 1 >= scrW || x < 1) {
            return;
        }
        c = back + y * scrW + x - 1;
        if (c->width == 0 && x >= 2 && x - 2 >= d->x0) {
            c--;
        }
        if (c->width == 0) {
            return;
        }
        if ((composed = TuiUtf_Compose(c->ch, ch)) != 0) {
            c->ch = composed;
        } else if (!c->comb[0]) {
            c->comb[0] = ch;
        } else if (!c->comb[1]) {
            c->comb[1] = ch;
        }
        return;
    }
    if (cw == 2 && (x < d->x0 || x + 1 >= d->x1)) {
        /* 端で切れた全角文字は、見えている半分を空白にする。 */
        if (x + 1 >= d->x0 && x + 1 < d->x1) {
            Store(x + 1, y, ' ', 1, fg, bg, attr);
        }
        if (x >= d->x0 && x < d->x1) {
            Store(x, y, ' ', 1, fg, bg, attr);
        }
        return;
    }
    if (x < d->x0 || x >= d->x1) {
        return;
    }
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
    for (j = 0; j < h; j++) {
        for (i = 0; i < w; i++) {
            TuiDraw_Char(d, x + i, y + j, ' ', fg, bg, attr);
        }
    }
}

/*
 * ライブラリが描く記号(罫線、ブロック、網かけ)。曖昧な幅を2桁で表示する端末では、1桁のASCIIに替える。
 * アプリケーションの文字列には使わない(そちらは2桁として配置する)。
 */
unsigned int TuiGlyph(unsigned int ch)
{
    if (TuiUtf_Ambiguous() == 1 || !TuiUtf_IsAmbiguous(ch)) {
        return ch;
    }
    switch (ch) {
    case 0x2500:
    case 0x2501:
    case 0x2504:
    case 0x2505:
    case 0x2508:
    case 0x2509:
    case 0x254C:
    case 0x254D:
        return '-';
    case 0x2550:
        return '=';
    case 0x2502:
    case 0x2503:
    case 0x2506:
    case 0x2507:
    case 0x250A:
    case 0x250B:
    case 0x254E:
    case 0x254F:
    case 0x2551:
        return '|';
    case 0x2588:
    case 0x2593:
        return '#';
    case 0x2592:
        return ':';
    default:
        break;
    }
    if (ch >= 0x2500 && ch <= 0x257F) {
        return '+'; /* 角と交わり */
    }
    if (ch >= 0x2580 && ch <= 0x259F) {
        return '='; /* 半分などのブロック */
    }
    return '?';
}

/* 上下2色のセル(半分のブロック)の、2桁の端末での代わりの色。両方とも色なら平均を取る */
int TuiGlyph_Mix(int up, int lo)
{
    if (up < 0) {
        return lo;
    }
    if (lo < 0) {
        return up;
    }
    return ((((up >> 16) & 0xFF) + ((lo >> 16) & 0xFF)) / 2) << 16 |
           ((((up >> 8) & 0xFF) + ((lo >> 8) & 0xFF)) / 2) << 8 | ((up & 0xFF) + (lo & 0xFF)) / 2;
}

void TuiDraw_Box(Draw *d, int x, int y, int w, int h, int relief, int fg, int bg, int attr)
{
    /* 横, 縦, 左上, 右上, 左下, 右下。ridgeは二重線、それ以外は一重線で表す。 */
    static const unsigned int sets[2][6] = {{0x2500, 0x2502, 0x250C, 0x2510, 0x2514, 0x2518},
                                            {0x2550, 0x2551, 0x2554, 0x2557, 0x255A, 0x255D}};
    const unsigned int *s = sets[relief == RELIEF_RIDGE];
    unsigned int g[6];
    int i;
    if (w < 2 || h < 2) {
        return;
    }
    for (i = 0; i < 6; i++) {
        g[i] = TuiGlyph(s[i]);
    }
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
