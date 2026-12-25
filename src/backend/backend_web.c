/*
 * backend_web.c -- ブラウザに描くバックエンド
 *
 * HTTPとWebSocketを自分で話し、変化したセルをJSONでブラウザへ送る。ブラウザからは、キーや
 * マウスを1行の文字列で受け取る。ソケットはTclのチャネルで扱うので、OSごとの違いはTclに任せる。
 *
 *   TUITK_WEB=host:port   待ち受ける場所。既定は127.0.0.1:8080。portが0なら空いている番号
 *
 * 起動のたびに乱数の合言葉を作り、URLに付けて標準エラーに出す。合言葉の無い接続は断る。
 * 同時につなげるのは1つだけで、新しい接続が来たら古い方を切る。ブラウザがつながる前でも
 * アプリケーションは動き、つながったときに画面全体を送る。
 *
 * ブラウザから届く行(1つのWebSocketのメッセージに1行):
 *   size 桁 行 / key 修飾 文字 keysym(無ければ-) / press ボタン x y 修飾 / release ボタン x y 修飾 /
 *   motion x y 修飾 / wheel 量 x y 修飾 / paste 文字列
 * ブラウザへ送るもの: JSONの配列。要素は{"t":"size"|"row"|"cursor"|"beep"|"clip"|"end"|"bye",...}
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tcl.h>
#include "backend.h"
#include "../platform/platform.h"

extern const char *const tuiWebPage[];   /* tools/embed_web.shがlibrary/web.htmlから作る */

#define MAX_CONN 8
#define MAX_HEADER 8192
#define MAX_MESSAGE (1 << 20)
#define MAX_PENDING (8 << 20)            /* 送りきれずに溜まったら、遅すぎるとみなして切る */
#define QUEUE 256

typedef struct Conn {
    Tcl_Channel chan;
    int ws;                    /* WebSocketに切り替えた */
    char *buf;                 /* 受け取って、まだ処理していないバイト */
    size_t len, cap;
    char *msg;                 /* 分割して届いている途中のメッセージ */
    size_t msgLen;
    int msgText;
} Conn;

static Tcl_Channel server;
static Conn conns[MAX_CONN];
static Conn *client;           /* 画面を送っている接続 */
static char token[33];
static int scrW = 80, scrH = 24;
static TuiCell *cells;         /* ブラウザに見せている画面 */
static int *dirtyL, *dirtyR;   /* 行ごとの、送っていない範囲 */
static int curX = -1, curY = -1, sentX = -2, sentY = -2;
static void (*readyProc)(void);
static int readyPending;
static TuiInput queue[QUEUE];
static int qHead, qCount;

/* ---------------------------------------------------------------- SHA-1とBase64(接続の合図に使う) */

static unsigned long Rol(unsigned long v, int n)
{
    return ((v << n) | (v >> (32 - n))) & 0xFFFFFFFFul;
}

static void Sha1(const unsigned char *data, size_t n, unsigned char out[20])
{
    unsigned long h[5] = {0x67452301ul, 0xEFCDAB89ul, 0x98BADCFEul, 0x10325476ul, 0xC3D2E1F0ul};
    unsigned char block[64];
    size_t total = ((n + 8) / 64 + 1) * 64, off, i;
    for (off = 0; off < total; off += 64) {
        unsigned long w[80], a, b, c, d, e, f, k, t;
        for (i = 0; i < 64; i++) {
            size_t p = off + i;
            if (p < n) {
                block[i] = data[p];
            } else if (p == n) {
                block[i] = 0x80;
            } else if (p >= total - 8) {
                block[i] = (unsigned char)(((unsigned long long)n * 8) >> (8 * (total - 1 - p)));
            } else {
                block[i] = 0;
            }
        }
        for (i = 0; i < 16; i++) {
            w[i] = (unsigned long)block[4 * i] << 24 | (unsigned long)block[4 * i + 1] << 16 |
                   (unsigned long)block[4 * i + 2] << 8 | block[4 * i + 3];
        }
        for (i = 16; i < 80; i++) {
            w[i] = Rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        }
        a = h[0];
        b = h[1];
        c = h[2];
        d = h[3];
        e = h[4];
        for (i = 0; i < 80; i++) {
            if (i < 20) {
                f = (b & c) | (~b & d);
                k = 0x5A827999ul;
            } else if (i < 40) {
                f = b ^ c ^ d;
                k = 0x6ED9EBA1ul;
            } else if (i < 60) {
                f = (b & c) | (b & d) | (c & d);
                k = 0x8F1BBCDCul;
            } else {
                f = b ^ c ^ d;
                k = 0xCA62C1D6ul;
            }
            t = (Rol(a, 5) + (f & 0xFFFFFFFFul) + e + k + w[i]) & 0xFFFFFFFFul;
            e = d;
            d = c;
            c = Rol(b, 30);
            b = a;
            a = t;
        }
        h[0] = (h[0] + a) & 0xFFFFFFFFul;
        h[1] = (h[1] + b) & 0xFFFFFFFFul;
        h[2] = (h[2] + c) & 0xFFFFFFFFul;
        h[3] = (h[3] + d) & 0xFFFFFFFFul;
        h[4] = (h[4] + e) & 0xFFFFFFFFul;
    }
    for (i = 0; i < 20; i++) {
        out[i] = (unsigned char)(h[i / 4] >> (24 - 8 * (i % 4)));
    }
}

static void Base64(const unsigned char *in, size_t n, char *out)
{
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t i;
    for (i = 0; i < n; i += 3) {
        unsigned long v =
            (unsigned long)in[i] << 16 | (i + 1 < n ? (unsigned long)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        *out++ = digits[v >> 18 & 63];
        *out++ = digits[v >> 12 & 63];
        *out++ = i + 1 < n ? digits[v >> 6 & 63] : '=';
        *out++ = i + 2 < n ? digits[v & 63] : '=';
    }
    *out = 0;
}

/* ---------------------------------------------------------------- 入力の待ち行列 */

static void CallReady(ClientData cd)
{
    (void)cd;
    readyPending = 0;
    if (readyProc) {
        readyProc();
    }
}

static TuiInput *Push(TuiInputType type, unsigned mods)
{
    TuiInput *in;
    if (qCount == QUEUE) {
        return NULL;
    }
    in = &queue[(qHead + qCount++) % QUEUE];
    memset(in, 0, sizeof *in);
    in->type = type;
    in->mods = mods & (TUI_SHIFT | TUI_CONTROL | TUI_ALT);
    /* 入力の処理で画面が閉じられることもあるので、受け取った処理の中では呼ばない。 */
    if (!readyPending && readyProc) {
        readyPending = 1;
        Tcl_DoWhenIdle(CallReady, NULL);
    }
    return in;
}

/* ---------------------------------------------------------------- 送る */

static void CloseConn(Conn *c);

static void SendFrame(Conn *c, int opcode, const char *data, size_t n)
{
    unsigned char head[10];
    int h = 2;
    head[0] = (unsigned char)(0x80 | opcode);
    if (n < 126) {
        head[1] = (unsigned char)n;
    } else if (n < 65536) {
        head[1] = 126;
        head[2] = (unsigned char)(n >> 8);
        head[3] = (unsigned char)n;
        h = 4;
    } else {
        int i;
        head[1] = 127;
        for (i = 0; i < 8; i++) {
            head[2 + i] = (unsigned char)((unsigned long long)n >> (56 - 8 * i));
        }
        h = 10;
    }
    Tcl_Write(c->chan, (const char *)head, h);
    if (n) {
        Tcl_Write(c->chan, data, (int)n);
    }
    Tcl_Flush(c->chan);
}

static void AddUtf8(Tcl_DString *ds, unsigned c)
{
    char b[4];
    int n;
    if ((c >= 0xD800 && c <= 0xDFFF) || c > 0x10FFFF) {
        c = 0xFFFD;   /* 不正なUTF-8はブラウザが切断する */
    }
    if (c < 0x80) {
        b[0] = (char)c;
        n = 1;
    } else if (c < 0x800) {
        b[0] = (char)(0xC0 | c >> 6);
        b[1] = (char)(0x80 | (c & 63));
        n = 2;
    } else if (c < 0x10000) {
        b[0] = (char)(0xE0 | c >> 12);
        b[1] = (char)(0x80 | (c >> 6 & 63));
        b[2] = (char)(0x80 | (c & 63));
        n = 3;
    } else {
        b[0] = (char)(0xF0 | c >> 18);
        b[1] = (char)(0x80 | (c >> 12 & 63));
        b[2] = (char)(0x80 | (c >> 6 & 63));
        b[3] = (char)(0x80 | (c & 63));
        n = 4;
    }
    Tcl_DStringAppend(ds, b, n);
}

/* JSONの文字列として加える。 */
static void AddJsonChar(Tcl_DString *ds, unsigned c)
{
    char b[8];
    if (c == '"' || c == '\\') {
        b[0] = '\\';
        b[1] = (char)c;
        Tcl_DStringAppend(ds, b, 2);
    } else if (c < 0x20) {
        sprintf(b, "\\u%04x", c);
        Tcl_DStringAppend(ds, b, -1);
    } else {
        AddUtf8(ds, c);
    }
}

static void AddJsonString(Tcl_DString *ds, const char *s, size_t n)
{
    size_t i = 0;
    Tcl_DStringAppend(ds, "\"", 1);
    while (i < n) {
        unsigned char b = (unsigned char)s[i];
        if (b < 0x80) {
            AddJsonChar(ds, b);
            i++;
        } else {
            /* 文字の途中で切らないよう、UTF-8の1文字ずつそのまま写す */
            size_t len = b >= 0xF0 ? 4 : b >= 0xE0 ? 3 : 2;
            if (i + len > n) {
                break;
            }
            Tcl_DStringAppend(ds, s + i, (int)len);
            i += len;
        }
    }
    Tcl_DStringAppend(ds, "\"", 1);
}

static void AddCell(Tcl_DString *ds, const TuiCell *c)
{
    char num[64];
    int i;
    Tcl_DStringAppend(ds, "[\"", 2);
    if (c->width) {
        AddJsonChar(ds, c->ch ? c->ch : ' ');
        for (i = 0; i < 2 && c->comb[i]; i++) {
            AddJsonChar(ds, c->comb[i]);
        }
    }
    sprintf(num, "\",%d,%d,%d,%d]", c->fg, c->bg, c->attr, c->width);
    Tcl_DStringAppend(ds, num, -1);
}

/* 送っていない変化を、1つのメッセージにまとめて送る。 */
static void SendUpdates(void)
{
    Tcl_DString ds;
    char num[80];
    int y, x, any = 0;

    if (!client) {
        return;
    }
    Tcl_DStringInit(&ds);
    Tcl_DStringAppend(&ds, "[", 1);
    for (y = 0; y < scrH; y++) {
        if (dirtyL[y] > dirtyR[y]) {
            continue;
        }
        sprintf(num, "%s{\"t\":\"row\",\"y\":%d,\"x\":%d,\"c\":[", any ? "," : "", y, dirtyL[y]);
        Tcl_DStringAppend(&ds, num, -1);
        for (x = dirtyL[y]; x <= dirtyR[y]; x++) {
            if (x > dirtyL[y]) {
                Tcl_DStringAppend(&ds, ",", 1);
            }
            AddCell(&ds, &cells[y * scrW + x]);
        }
        Tcl_DStringAppend(&ds, "]}", 2);
        dirtyL[y] = scrW;
        dirtyR[y] = -1;
        any = 1;
    }
    if (curX != sentX || curY != sentY) {
        sprintf(num, "%s{\"t\":\"cursor\",\"x\":%d,\"y\":%d}", any ? "," : "", curX, curY);
        Tcl_DStringAppend(&ds, num, -1);
        sentX = curX;
        sentY = curY;
        any = 1;
    }
    Tcl_DStringAppend(&ds, "]", 1);
    if (any) {
        SendFrame(client, 1, Tcl_DStringValue(&ds), (size_t)Tcl_DStringLength(&ds));
    }
    Tcl_DStringFree(&ds);
    if (client && Tcl_OutputBuffered(client->chan) > MAX_PENDING) {
        CloseConn(client);
    }
}

static void SendSimple(const char *json)
{
    if (client) {
        SendFrame(client, 1, json, strlen(json));
    }
}

static void MarkAll(void)
{
    int y;
    for (y = 0; y < scrH; y++) {
        dirtyL[y] = 0;
        dirtyR[y] = scrW - 1;
    }
    sentX = sentY = -2;
}

static void AllocScreen(int w, int h)
{
    int i;
    scrW = w;
    scrH = h;
    cells = (TuiCell *)ckrealloc((char *)cells, sizeof(TuiCell) * (size_t)w * (size_t)h);
    dirtyL = (int *)ckrealloc((char *)dirtyL, sizeof(int) * (size_t)h);
    dirtyR = (int *)ckrealloc((char *)dirtyR, sizeof(int) * (size_t)h);
    for (i = 0; i < w * h; i++) {
        memset(&cells[i], 0, sizeof cells[i]);
        cells[i].ch = ' ';
        cells[i].width = 1;
        cells[i].fg = cells[i].bg = TUI_DEFAULT_COLOR;
    }
    MarkAll();
}

static void SendTitle(void);

/* つながったばかりのブラウザに、大きさと題名と画面全体を送る。 */
static void SendAll(void)
{
    char json[64];
    sprintf(json, "[{\"t\":\"size\",\"w\":%d,\"h\":%d}]", scrW, scrH);
    SendSimple(json);
    SendTitle();
    MarkAll();
    SendUpdates();
}

/* ---------------------------------------------------------------- 接続 */

static void Readable(ClientData cd, int mask);

static void CloseConn(Conn *c)
{
    if (!c->chan) {
        return;
    }
    Tcl_DeleteChannelHandler(c->chan, Readable, c);
    Tcl_Close(NULL, c->chan);   /* 送りきれていない分は、Tclが後で送る */
    c->chan = NULL;
    ckfree(c->buf);
    if (c->msg) {
        ckfree(c->msg);
    }
    memset(c, 0, sizeof *c);
    if (client == c) {
        client = NULL;
    }
}

static void Consume(Conn *c, size_t n)
{
    memmove(c->buf, c->buf + n, c->len - n);
    c->len -= n;
    c->buf[c->len] = 0;
}

static void Reply(Conn *c, const char *status, const char *type, const char *body, size_t n)
{
    char head[256];
    sprintf(head,
            "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %lu\r\n"
            "Cache-Control: no-store\r\nConnection: close\r\n\r\n",
            status, type, (unsigned long)n);
    Tcl_Write(c->chan, head, -1);
    if (n) {
        Tcl_Write(c->chan, body, (int)n);
    }
    Tcl_Flush(c->chan);
}

/* 見出しの値(大文字と小文字は区別しない)。無ければ0。valに書く。 */
static int Header(const char *req, const char *name, char *val, size_t size)
{
    size_t n = strlen(name);
    const char *p = strstr(req, "\r\n");
    while (p && p[2] != '\r') {
        const char *line = p + 2, *end = strstr(line, "\r\n");
        if (!end) {
            break;
        }
        if ((size_t)(end - line) > n && line[n] == ':' && Tcl_UtfNcasecmp(line, name, (unsigned long)n) == 0) {
            const char *v = line + n + 1;
            size_t len;
            while (*v == ' ' || *v == '\t') {
                v++;
            }
            len = (size_t)(end - v);
            while (len && (v[len - 1] == ' ' || v[len - 1] == '\t')) {
                len--;
            }
            if (len >= size) {
                return 0;
            }
            memcpy(val, v, len);
            val[len] = 0;
            return 1;
        }
        p = end;
    }
    return 0;
}

static int TokenOk(const char *query)
{
    const char *t = query ? strstr(query, "t=") : NULL;
    size_t n = strlen(token);
    return t && (t == query || t[-1] == '&') && strncmp(t + 2, token, n) == 0 && (t[2 + n] == 0 || t[2 + n] == '&');
}

static void SendPage(Conn *c)
{
    Tcl_DString ds;
    int i;
    Tcl_DStringInit(&ds);
    for (i = 0; tuiWebPage[i]; i++) {
        Tcl_DStringAppend(&ds, tuiWebPage[i], -1);
        Tcl_DStringAppend(&ds, "\n", 1);
    }
    Reply(c, "200 OK", "text/html; charset=utf-8", Tcl_DStringValue(&ds), (size_t)Tcl_DStringLength(&ds));
    Tcl_DStringFree(&ds);
}

/* HTTPの要求を1つ処理する。接続を閉じたら1。 */
static int Http(Conn *c)
{
    char *end, *path, *query, *sp, key[128], upgrade[64], accept[64];
    unsigned char sum[20];
    char req[MAX_HEADER + 1];
    size_t n;

    end = c->len >= 4 ? strstr(c->buf, "\r\n\r\n") : NULL;
    if (!end) {
        if (c->len > MAX_HEADER) {
            CloseConn(c);
            return 1;
        }
        return 0;
    }
    n = (size_t)(end - c->buf) + 4;
    if (n > MAX_HEADER) {
        CloseConn(c);
        return 1;
    }
    memcpy(req, c->buf, n);
    req[n] = 0;
    Consume(c, n);

    if (strncmp(req, "GET /", 5) != 0 || !(sp = strchr(req + 4, ' '))) {
        Reply(c, "400 Bad Request", "text/plain", "", 0);
        CloseConn(c);
        return 1;
    }
    path = req + 4;
    *sp = 0;
    query = strchr(path, '?');
    if (query) {
        *query++ = 0;
    }

    if (!TokenOk(query)) {
        static const char msg[] = "tuitk: the URL is missing the token printed at startup\n";
        Reply(c, "403 Forbidden", "text/plain; charset=utf-8", msg, sizeof msg - 1);
        CloseConn(c);
        return 1;
    }
    if (strcmp(path, "/") == 0) {
        SendPage(c);
        CloseConn(c);
        return 1;
    }
    if (strcmp(path, "/ws") != 0 || !Header(sp + 1, "Upgrade", upgrade, sizeof upgrade) ||
        Tcl_UtfNcasecmp(upgrade, "websocket", 9) != 0 || !Header(sp + 1, "Sec-WebSocket-Key", key, sizeof key - 40)) {
        Reply(c, "404 Not Found", "text/plain", "", 0);
        CloseConn(c);
        return 1;
    }
    strcat(key, "258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
    Sha1((const unsigned char *)key, strlen(key), sum);
    Base64(sum, 20, accept);
    {
        char head[256];
        sprintf(head,
                "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                "Sec-WebSocket-Accept: %s\r\n\r\n",
                accept);
        Tcl_Write(c->chan, head, -1);
        Tcl_Flush(c->chan);
    }
    c->ws = 1;
    if (client && client != c) {
        /* 新しい接続が来たら、古い方を切る */
        SendSimple("[{\"t\":\"bye\"}]");
        SendFrame(client, 8, "", 0);
        CloseConn(client);
    }
    client = c;
    SendAll();
    return 0;
}

static void Message(char *s, size_t n)
{
    char word[16], sym[16];
    unsigned a, b, mods;
    int x, y, d, w, h;
    TuiInput *in;

    s[n] = 0;
    if (sscanf(s, "%15s", word) != 1) {
        return;
    }
    if (strcmp(word, "paste") == 0 && n > 6) {
        if ((in = Push(TUI_IN_PASTE, 0)) == NULL) {
            return;
        }
        in->text = (char *)malloc(n - 5);
        if (in->text) {
            memcpy(in->text, s + 6, n - 5);
        }
    } else if (strcmp(word, "focus") == 0 && sscanf(s, "focus %d", &d) == 1) {
        if ((in = Push(TUI_IN_FOCUS, 0)) != NULL) {
            in->button = d != 0;
        }
    } else if (strcmp(word, "size") == 0 && sscanf(s, "size %d %d", &w, &h) == 2) {
        if (w < 1 || h < 1 || w > 1000 || h > 1000 || (w == scrW && h == scrH)) {
            return;
        }
        AllocScreen(w, h);
        {
            char json[64];
            sprintf(json, "[{\"t\":\"size\",\"w\":%d,\"h\":%d}]", w, h);
            SendSimple(json);
        }
        Push(TUI_IN_RESIZE, 0);
    } else if ((strcmp(word, "key") == 0 || strcmp(word, "keyup") == 0) &&
               sscanf(s, "%*s %u %u %15s", &mods, &a, sym) == 3) {
        if ((in = Push(word[3] ? TUI_IN_KEYUP : TUI_IN_KEY, mods)) == NULL) {
            return;
        }
        in->ch = a;
        if (strcmp(sym, "-") != 0) {
            strcpy(in->keysym, sym);
        }
    } else if ((strcmp(word, "press") == 0 || strcmp(word, "release") == 0) &&
               sscanf(s, "%*s %u %d %d %u", &b, &x, &y, &mods) == 4) {
        if (b < 1 || b > 3) {
            return;
        }
        if ((in = Push(word[0] == 'p' ? TUI_IN_PRESS : TUI_IN_RELEASE, mods)) == NULL) {
            return;
        }
        in->button = (int)b;
        in->x = x;
        in->y = y;
    } else if (strcmp(word, "motion") == 0 && sscanf(s, "motion %d %d %u", &x, &y, &mods) == 3) {
        if ((in = Push(TUI_IN_MOTION, mods)) == NULL) {
            return;
        }
        in->x = x;
        in->y = y;
    } else if (strcmp(word, "wheel") == 0 && sscanf(s, "wheel %d %d %d %u", &d, &x, &y, &mods) == 4) {
        if ((in = Push(TUI_IN_WHEEL, mods)) == NULL) {
            return;
        }
        in->delta = d > 0 ? 120 : -120;
        in->x = x;
        in->y = y;
    }
}

/* 届いたWebSocketのフレームを処理する。接続を閉じたら1。 */
static int Frames(Conn *c)
{
    while (c->len >= 2) {
        unsigned char *p = (unsigned char *)c->buf;
        int fin = p[0] & 0x80, op = p[0] & 0x0F, h = 2, i;
        unsigned long long len = p[1] & 0x7F;
        unsigned char *mask, *data;

        if (!(p[1] & 0x80)) {
            CloseConn(c);
            return 1;
        }   /* ブラウザからは必ず隠す決まり */
        if (len == 126) {
            if (c->len < 4) {
                return 0;
            }
            len = (unsigned)p[2] << 8 | p[3];
            h = 4;
        } else if (len == 127) {
            if (c->len < 10) {
                return 0;
            }
            for (len = 0, i = 0; i < 8; i++) {
                len = len << 8 | p[2 + i];
            }
            h = 10;
        }
        if (len > MAX_MESSAGE) {
            CloseConn(c);
            return 1;
        }
        if (c->len < h + 4 + len) {
            return 0;
        }
        mask = p + h;
        data = mask + 4;
        for (i = 0; (unsigned long long)i < len; i++) {
            data[i] ^= mask[i % 4];
        }

        if (op == 8) {
            SendFrame(c, 8, "", 0);
            CloseConn(c);
            return 1;
        } else if (op == 9) {
            SendFrame(c, 10, (const char *)data, (size_t)len);
        } else if (op <= 2) {
            if (op != 0) {
                c->msgLen = 0;
                c->msgText = op == 1;
            }
            if (c->msgLen + len > MAX_MESSAGE) {
                CloseConn(c);
                return 1;
            }
            c->msg = ckrealloc(c->msg, (unsigned)(c->msgLen + len + 1));
            memcpy(c->msg + c->msgLen, data, (size_t)len);
            c->msgLen += (size_t)len;
            if (fin) {
                if (c->msgText && c == client) {
                    Message(c->msg, c->msgLen);
                }
                c->msgLen = 0;
            }
        }
        Consume(c, (size_t)(h + 4 + len));
    }
    return 0;
}

static void Readable(ClientData cd, int mask)
{
    Conn *c = (Conn *)cd;
    char tmp[4096];
    int n;
    (void)mask;

    n = Tcl_Read(c->chan, tmp, sizeof tmp);
    if (n < 0 || (n == 0 && Tcl_Eof(c->chan))) {
        CloseConn(c);
        return;
    }
    if (n == 0) {
        return;
    }
    if (c->len + (size_t)n + 1 > c->cap) {
        c->cap = (c->len + (size_t)n + 1) * 2;
        c->buf = ckrealloc(c->buf, (unsigned)c->cap);
    }
    memcpy(c->buf + c->len, tmp, (size_t)n);
    c->len += (size_t)n;
    c->buf[c->len] = 0;
    if (!c->ws && Http(c)) {
        return;
    }
    if (c->ws) {
        Frames(c);
    }
}

static void Accept(ClientData cd, Tcl_Channel chan, char *host, int port)
{
    int i;
    (void)cd;
    (void)host;
    (void)port;
    for (i = 0; i < MAX_CONN; i++) {
        if (!conns[i].chan) {
            break;
        }
    }
    if (i == MAX_CONN) {
        Tcl_Close(NULL, chan);
        return;
    }
    conns[i].chan = chan;
    conns[i].cap = 1024;
    conns[i].buf = ckalloc(1024);
    Tcl_SetChannelOption(NULL, chan, "-translation", "binary");
    Tcl_SetChannelOption(NULL, chan, "-blocking", "0");
    Tcl_SetChannelOption(NULL, chan, "-buffering", "full");
    Tcl_CreateChannelHandler(chan, TCL_READABLE, Readable, &conns[i]);
}

/* ---------------------------------------------------------------- バックエンド */

static void Stop(void);

static void OnTclExit(ClientData cd)
{
    (void)cd;
    Stop();
}

static int Start(char *err, size_t errlen)
{
    const char *env = getenv("TUITK_WEB"), *size = getenv("TUITK_SIZE");
    char host[256] = "127.0.0.1", *colon;
    unsigned char rnd[16];
    int port = 8080, i, w, h;
    Tcl_DString ds;

    if (env && *env) {
        if (strlen(env) >= sizeof host) {
            snprintf(err, errlen, "TUITK_WEB is too long");
            return 1;
        }
        strcpy(host, env);
        colon = strrchr(host, ':');
        if (colon) {
            port = atoi(colon + 1);
            *colon = 0;
        } else if (strspn(host, "0123456789") == strlen(host)) {
            port = atoi(host);
            strcpy(host, "127.0.0.1");
        }
        if (!*host) {
            strcpy(host, "127.0.0.1");
        }
    }
    if (!TuiPlatform_Random(rnd, sizeof rnd)) {
        snprintf(err, errlen, "cannot make a random token");
        return 1;
    }
    for (i = 0; i < 16; i++) {
        sprintf(token + 2 * i, "%02x", rnd[i]);
    }

    server = Tcl_OpenTcpServer(NULL, port, strcmp(host, "*") == 0 ? NULL : host, Accept, NULL);
    if (!server) {
        snprintf(err, errlen, "cannot listen on %s:%d (%s)", host, port, Tcl_ErrnoMsg(Tcl_GetErrno()));
        return 1;
    }
    Tcl_DStringInit(&ds);
    if (Tcl_GetChannelOption(NULL, server, "-sockname", &ds) == TCL_OK) {
        const char *last = strrchr(Tcl_DStringValue(&ds), ' ');
        if (last) {
            port = atoi(last + 1);
        }
    }
    Tcl_DStringFree(&ds);

    w = 80;
    h = 24;
    if (size && (sscanf(size, "%dx%d", &w, &h) != 2 || w < 1 || h < 1)) {
        w = 80;
        h = 24;
    }
    AllocScreen(w, h);
    curX = curY = -1;
    qHead = qCount = 0;
    Tcl_CreateExitHandler(OnTclExit, NULL);
    fprintf(stderr, "tuitk: open http://%s:%d/?t=%s in a browser\n",
            strcmp(host, "*") == 0 || strcmp(host, "0.0.0.0") == 0 ? "localhost" : host, port, token);
    fflush(stderr);
    return 0;
}

static void Stop(void)
{
    int i;
    if (!server) {
        return;
    }
    Tcl_DeleteExitHandler(OnTclExit, NULL);
    if (client) {
        /* 終わったことを伝え、送りきってから閉じる */
        Tcl_SetChannelOption(NULL, client->chan, "-blocking", "1");
        SendSimple("[{\"t\":\"end\"}]");
        SendFrame(client, 8, "", 0);
    }
    for (i = 0; i < MAX_CONN; i++) {
        CloseConn(&conns[i]);
    }
    Tcl_Close(NULL, server);
    server = NULL;
    while (qCount) {
        if (queue[qHead].type == TUI_IN_PASTE) {
            free(queue[qHead].text);
        }
        qHead = (qHead + 1) % QUEUE;
        qCount--;
    }
    if (readyPending) {
        Tcl_CancelIdleCall(CallReady, NULL);
        readyPending = 0;
    }
}

static void Size(int *w, int *h)
{
    *w = scrW;
    *h = scrH;
}

static void Put(int x, int y, const TuiCell *src, int n)
{
    if (y < 0 || y >= scrH || x < 0 || x >= scrW) {
        return;
    }
    if (x + n > scrW) {
        n = scrW - x;
    }
    memcpy(&cells[y * scrW + x], src, sizeof(TuiCell) * (size_t)n);
    if (x < dirtyL[y]) {
        dirtyL[y] = x;
    }
    if (x + n - 1 > dirtyR[y]) {
        dirtyR[y] = x + n - 1;
    }
}

static void Flush(int x, int y)
{
    curX = x;
    curY = y;
    SendUpdates();
}

static int Poll(TuiInput *in)
{
    if (!qCount) {
        return 0;
    }
    *in = queue[qHead];
    qHead = (qHead + 1) % QUEUE;
    qCount--;
    return 1;
}

static void Beep(void)
{
    SendSimple("[{\"t\":\"beep\"}]");
}

/* ブラウザのクリップボードに書く。ブラウザが許さなければ、書かれないだけ。 */
static char title[256];             /* 今の題名。つながったブラウザにも送る */

static void SendTitle(void)
{
    Tcl_DString ds;
    if (!client || !title[0]) {
        return;
    }
    Tcl_DStringInit(&ds);
    Tcl_DStringAppend(&ds, "[{\"t\":\"title\",\"s\":", -1);
    AddJsonString(&ds, title, strlen(title));
    Tcl_DStringAppend(&ds, "}]", 2);
    SendFrame(client, 1, Tcl_DStringValue(&ds), (size_t)Tcl_DStringLength(&ds));
    Tcl_DStringFree(&ds);
}

static void SetTitle(const char *s)
{
    strncpy(title, s, sizeof title - 1);
    SendTitle();
}

static void SetClipboard(const char *s, size_t n)
{
    Tcl_DString ds;
    if (!client) {
        return;
    }
    Tcl_DStringInit(&ds);
    Tcl_DStringAppend(&ds, "[{\"t\":\"clip\",\"s\":", -1);
    AddJsonString(&ds, s, n);
    Tcl_DStringAppend(&ds, "}]", 2);
    SendFrame(client, 1, Tcl_DStringValue(&ds), (size_t)Tcl_DStringLength(&ds));
    Tcl_DStringFree(&ds);
}

static void Notify(void (*ready)(void))
{
    readyProc = ready;
    if (!ready && readyPending) {
        Tcl_CancelIdleCall(CallReady, NULL);
        readyPending = 0;
    }
}

const TuiBackend tuiWebBackend = {"web",        0,    Start, Stop,   Size,     Put,  Flush, Poll, Beep,
                                  SetClipboard, NULL, NULL,  Notify, SetTitle, NULL, NULL};
