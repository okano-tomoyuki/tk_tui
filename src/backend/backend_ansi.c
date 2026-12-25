/*
 * backend_ansi.c -- 端末の制御を自分で行うバックエンド。POSIXでの既定
 *
 * terminfoは使わない。xtermと同じ制御シーケンスを使える端末が対象。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "backend.h"
#include "vtin.h"
#include "vtout.h"
#include "../platform/platform.h"

/* ボタンを押していない間の移動(1003)に対応しない端末では、ドラッグ中の移動(1002)だけになる。 */
/* >3uは、Kittyのキーボード方式で、キーの区別(1)と、離したことの知らせ(2)を頼む。対応しない端末は無視する。 */
/* 1004はフォーカスの知らせ。22;0tと23;0tは、題名をしまっておき、終わるときに戻す(xterm。対応しない端末は無視する)。 */
#define ENTER                                                                                                          \
    "\033[22;0t\033[?1049h\033[2J\033[?25l\033[?7l\033[?1002h\033[?1003h\033[?1006h\033[?2004h\033[?1004h\033[>3u"     \
    "\033[>4;2m"
#define LEAVE                                                                                                          \
    "\033[>4m\033[<u\033[?1004l\033[?2004l\033[?1006l\033[?1003l\033[?1002l\033[0m\033[2J\033[H\033[?7h\033[?25h"      \
    "\033[?1049l\033[23;0t"

/* Escで始まる並びの、続きを待つ時間(ミリ秒)。 */
#define ESC_DELAY 25

static int scrW, scrH;

static int StartsWith(const char *s, const char *prefix)
{
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

/* 端末の色数。分からなければ16。 */
static int Colors(const char *term)
{
    const char *s = getenv("TUITK_COLORS"), *ct = getenv("COLORTERM");
    if (s && *s) {
        if (strcmp(s, "truecolor") == 0) {
            return VT_TRUECOLOR;
        }
        if (strcmp(s, "256") == 0) {
            return 256;
        }
        if (strcmp(s, "16") == 0) {
            return 16;
        }
        if (strcmp(s, "8") == 0) {
            return 8;
        }
        if (strcmp(s, "0") == 0) {
            return 0;
        }
    }
    if (strstr(term, "direct")) {
        return VT_TRUECOLOR;
    }
    /* GNU screenは24ビットの指定を読み誤る。tmuxは、外側の端末に合わせて減色する。 */
    if (!StartsWith(term, "screen") || getenv("TMUX")) {
        if (ct && (strcmp(ct, "truecolor") == 0 || strcmp(ct, "24bit") == 0)) {
            return VT_TRUECOLOR;
        }
        if (getenv("WT_SESSION")) {
            return VT_TRUECOLOR;          /* Windows Terminal */
        }
    }
    if (strstr(term, "256color")) {
        return 256;
    }
    return StartsWith(term, "vt") ? 0 : 16;
}

static void Send(void)
{
    size_t n;
    const char *s = TuiVtOut_Take(&n);
    if (n) {
        TuiPlatform_WriteTerminal(s, n);
    }
}

static int Start(char *err, size_t errlen)
{
    const char *term = getenv("TERM");
    if (!TuiPlatform_IsTerminal()) {
        snprintf(err, errlen, "standard input/output is not a terminal");
        return -1;
    }
    if (!term || !*term || strcmp(term, "dumb") == 0) {
        snprintf(err, errlen, "the terminal cannot position the cursor (is TERM set correctly?)");
        return -1;
    }
    fflush(stdout);
    if (!TuiPlatform_OpenTerminal(ENTER, LEAVE)) {
        snprintf(err, errlen, "cannot change the terminal settings");
        return -1;
    }
    if (!TuiPlatform_TermSize(&scrW, &scrH)) {
        scrW = 80;
        scrH = 24;
    }
    TuiVtIn_Reset();
    TuiVtOut_Init(Colors(term), TuiPlatform_IsUtf8());
    return 0;
}

static void Stop(void)
{
    TuiPlatform_CloseTerminal();
    TuiVtOut_Free();
}

static void Size(int *w, int *h)
{
    *w = scrW;
    *h = scrH;
}

static void Flush(int cx, int cy)
{
    TuiVtOut_Flush(cx, cy);
    Send();
}

static void Beep(void)
{
    TuiVtOut_Add("\a");
    Send();
}

static int Poll(TuiInput *in)
{
    while (!TuiVtIn_Next(in)) {
        unsigned char b;
        int w, h, got, resumed = TuiPlatform_TerminalResumed();
        if ((TuiPlatform_TermSize(&w, &h) && (w != scrW || h != scrH)) || resumed) {
            if (resumed) {
                TuiVtOut_Init(Colors(getenv("TERM") ? getenv("TERM") : ""), TuiPlatform_IsUtf8());
            } else {
                scrW = w;
                scrH = h;
            }
            memset(in, 0, sizeof *in);
            in->type = TUI_IN_RESIZE;                /* 全体を描き直す */
            return 1;
        }
        /* 1バイトずつ読む。残りを端末側に置いておくと、処理の途中で別のイベントループに
           入っても(ダイアログなど)、Tclが入力の到着に気付ける。 */
        got = TuiPlatform_ReadTerminal(&b, TuiVtIn_Waiting() ? ESC_DELAY : 0);
        if (got < 0) {
            exit(1);                        /* 端末が閉じられた */
        }
        if (got) {
            TuiVtIn_Feed(b);
        } else if (TuiVtIn_Waiting()) {
            TuiVtIn_Timeout();
        } else {
            return 0;
        }
    }
    return 1;
}

/*
 * 曖昧な幅の文字を1つ書き、カーソルの位置を端末に問い合わせて(CSI 6 n)、何桁進んだかを見る。
 * 返事の前に届いた入力は、捨てずに入力の解析へ渡す。返事が無ければ1桁とみなす。
 */
#define PROBE_WAIT 200

/* 返事でなかったものを、入力の解析へ渡す。 */
static void Pass(const char *s, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        TuiVtIn_Feed((unsigned char)s[i]);
    }
}

static int Ambiguous(void)
{
    char reply[32];
    int n = 0, width = 1, row, col, budget = 256;
    unsigned char b;
    static const char probe[] = "\033[H\342\224\200\033[6n", erase[] = "\033[H\033[2K";
    if (!TuiPlatform_IsUtf8()) {
        return 1;
    }
    TuiPlatform_WriteTerminal(probe, sizeof probe - 1);
    /* 待つのは1バイトごとにPROBE_WAITまで。キーを押し続けられても終わるよう、読む量にも上限を置く */
    while (budget-- > 0 && TuiPlatform_ReadTerminal(&b, PROBE_WAIT) > 0) {
        if (n == 0 && b != 0x1B) {
            Pass((const char *)&b, 1);
            continue;
        }
        reply[n++] = (char)b;
        reply[n] = 0;
        /* ESC [ の後が数字と";"と"R"でなければ、返事ではない(キーや貼り付け) */
        if ((n == 2 && b != '[') || (n > 2 && b != ';' && b != 'R' && (b < '0' || b > '9'))) {
            Pass(reply, n);
            n = 0;
            continue;
        }
        if (b != 'R' && n < (int)sizeof reply - 1) {
            continue;
        }
        if (sscanf(reply, "\033[%d;%dR", &row, &col) == 2) {
            width = col == 3 ? 2 : 1;
            n = 0;
            break;
        }
        Pass(reply, n);
        n = 0;
    }
    Pass(reply, n);
    TuiPlatform_WriteTerminal(erase, sizeof erase - 1);
    return width;
}

/*
 * sixelが使えるか(DA1)と、1セルのピクセル数(16t、無ければ14tかTIOCGWINSZの窓のピクセル数から)を問い合わせる。
 * DA1にはどの端末も答えるので、その返事までを待つ。返事でないものは入力の解析へ渡す。
 */
static int Graphics(int *cw, int *ch)
{
    char seq[64];
    int n = 0, budget = 512, sixel = 0, ww = 0, wh = 0, done = 0;
    unsigned char b;
    TuiPlatform_WriteTerminal(TUI_VT_GRAPHICS_QUERY, sizeof TUI_VT_GRAPHICS_QUERY - 1);
    while (!done && budget-- > 0 && TuiPlatform_ReadTerminal(&b, PROBE_WAIT) > 0) {
        if (n == 0 && b != 0x1B) {
            Pass((const char *)&b, 1);
            continue;
        }
        seq[n++] = (char)b;
        seq[n] = 0;
        if (n == 2 && b != '[') {
            Pass(seq, n);
            n = 0;
            continue;
        }
        if (n <= 2 || (b < 0x40 || b > 0x7E)) {
            if (n >= (int)sizeof seq - 1) {
                Pass(seq, n);
                n = 0;
            }
            continue;
        }
        switch (TuiVtOut_GraphicsReply(seq, &sixel, cw, ch, &ww, &wh)) {
        case 1:
            done = 1;
            break;
        case -1:
            Pass(seq, n);
            break;
        }
        n = 0;
    }
    Pass(seq, n);
    if (*cw <= 0 || *ch <= 0) {
        *cw = *ch = 0;
        if ((ww > 0 && wh > 0) || TuiPlatform_TermPixels(&ww, &wh)) {
            *cw = ww / scrW;
            *ch = wh / scrH;
        }
    }
    return done && sixel;
}

/* OSC 52。読み取りは対応する端末が少なく、返事を待つ必要もあるので行わない。 */
static void SetClipboard(const char *s, size_t n)
{
    size_t len;
    char *seq = TuiVtOut_Clipboard(s, n, &len);
    if (!seq) {
        return;
    }
    TuiPlatform_WriteTerminal(seq, len);
    free(seq);
}

static void SetTitle(const char *s)
{
    int utf8 = TuiPlatform_IsUtf8();
    TuiVtOut_Add("\033]2;");
    if (utf8) {
        TuiVtOut_Add(s);
    } else {
        /* UTF-8でない端末には、ASCIIの文字だけを送る */
        char buf[2] = "";
        for (; *s; s++) {
            unsigned char c = (unsigned char)*s;
            if (c < 0x80 || (c & 0xc0) == 0xc0) {
                buf[0] = c < 0x80 ? (char)c : '?';
                TuiVtOut_Add(buf);
            }
        }
    }
    TuiVtOut_Add("\007");
    Send();
}

const TuiBackend tuiAnsiBackend = {"ansi", 1,        Start,    Stop,          Size, TuiVtOut_Put,
                                   Flush,  Poll,     Beep,     SetClipboard,  NULL, Ambiguous,
                                   NULL,   SetTitle, Graphics, TuiVtOut_Image};
