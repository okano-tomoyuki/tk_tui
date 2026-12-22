/*
 * backend_ansi.c -- 端末の制御を自分で行うバックエンド。POSIXでの既定
 *
 * cursesもterminfoも使わない。xtermと同じ制御シーケンスを使える端末が対象。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "backend.h"
#include "vtin.h"
#include "vtout.h"
#include "../platform/platform.h"

/* ボタンを押していない間の移動(1003)に対応しない端末では、ドラッグ中の移動(1002)だけになる。 */
#define ENTER "\033[?1049h\033[2J\033[?25l\033[?7l\033[?1002h\033[?1003h\033[?1006h\033[?2004h\033[>1u\033[>4;2m"
#define LEAVE "\033[>4m\033[<u\033[?2004l\033[?1006l\033[?1003l\033[?1002l\033[0m\033[2J\033[H\033[?7h\033[?25h\033[?1049l"

/* Escで始まる並びの、続きを待つ時間(ミリ秒)。 */
#define ESC_DELAY 25

static int scrW, scrH;

static int StartsWith(const char *s, const char *prefix) { return strncmp(s, prefix, strlen(prefix)) == 0; }

/* 端末の色数。分からなければ16。 */
static int Colors(const char *term)
{
    const char *s = getenv("TKTUI_COLORS"), *ct = getenv("COLORTERM");
    if (s && *s) {
        if (strcmp(s, "truecolor") == 0) return VT_TRUECOLOR;
        if (strcmp(s, "256") == 0) return 256;
        if (strcmp(s, "16") == 0) return 16;
        if (strcmp(s, "8") == 0) return 8;
        if (strcmp(s, "0") == 0) return 0;
    }
    if (strstr(term, "direct")) return VT_TRUECOLOR;
    /* GNU screenは24ビットの指定を読み誤る。tmuxは、外側の端末に合わせて減色する。 */
    if (!StartsWith(term, "screen") || getenv("TMUX")) {
        if (ct && (strcmp(ct, "truecolor") == 0 || strcmp(ct, "24bit") == 0)) return VT_TRUECOLOR;
        if (getenv("WT_SESSION")) return VT_TRUECOLOR;          /* Windows Terminal */
    }
    if (strstr(term, "256color")) return 256;
    return StartsWith(term, "vt") ? 0 : 16;
}

static void Send(void)
{
    size_t n;
    const char *s = TuiVtOut_Take(&n);
    if (n) TuiPlatform_WriteTerminal(s, n);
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
    if (!TuiPlatform_TermSize(&scrW, &scrH)) { scrW = 80; scrH = 24; }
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
            if (resumed) TuiVtOut_Init(Colors(getenv("TERM") ? getenv("TERM") : ""), TuiPlatform_IsUtf8());
            else { scrW = w; scrH = h; }
            memset(in, 0, sizeof *in);
            in->type = TUI_IN_RESIZE;                /* 全体を描き直す */
            return 1;
        }
        /* 1バイトずつ読む。残りを端末側に置いておくと、処理の途中で別のイベントループに
           入っても(ダイアログなど)、Tclが入力の到着に気付ける。 */
        got = TuiPlatform_ReadTerminal(&b, TuiVtIn_Waiting() ? ESC_DELAY : 0);
        if (got < 0) exit(1);                        /* 端末が閉じられた */
        if (got) TuiVtIn_Feed(b);
        else if (TuiVtIn_Waiting()) TuiVtIn_Timeout();
        else return 0;
    }
    return 1;
}

/* OSC 52。読み取りは対応する端末が少なく、返事を待つ必要もあるので行わない。 */
static void SetClipboard(const char *s, size_t n)
{
    size_t len;
    char *seq = TuiVtOut_Clipboard(s, n, &len);
    if (!seq) return;
    TuiPlatform_WriteTerminal(seq, len);
    free(seq);
}

const TuiBackend tuiAnsiBackend = {
    "ansi", 1, Start, Stop, Size, TuiVtOut_Put, Flush, Poll, Beep, SetClipboard, NULL
};
