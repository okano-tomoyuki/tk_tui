/* vtout.c -- セルを、端末へ送る文字列(VTエスケープシーケンス)に変える */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vtout.h"
#include "../tuitk_int.h"

static char *out;
static size_t len, cap;
static int colorCount, unicode;
static int painting;                 /* 描画中。カーソルを消してある */
static int curX, curY;               /* 直前に指定したカーソルの位置。不明なら-2 */
static TuiCell style;                /* 端末に設定済みの色と属性 */
static int styleKnown;

void TuiVtOut_Init(int colors, int utf8)
{
    colorCount = colors;
    unicode = utf8;
    len = 0;
    painting = styleKnown = 0;
    curX = curY = -2;
}

void TuiVtOut_Free(void)
{
    free(out);
    out = NULL;
    len = cap = 0;
}

static void Append(const char *s, size_t n)
{
    if (len + n > cap) {
        size_t want = cap ? cap * 2 : 4096;
        char *p;
        while (want < len + n) {
            want *= 2;
        }
        p = (char *)realloc(out, want);
        if (!p) {
            return;
        }
        out = p;
        cap = want;
    }
    memcpy(out + len, s, n);
    len += n;
}

void TuiVtOut_Add(const char *s)
{
    Append(s, strlen(s));
}

const char *TuiVtOut_Take(size_t *n)
{
    *n = len;
    len = 0;
    return out;
}

/* ------------------------------------------------------------------ 色 */

/* clang-format off */
static const int ansi16[16] = {
    0x000000, 0xcd0000, 0x00cd00, 0xcdcd00, 0x0000ee, 0xcd00cd, 0x00cdcd, 0xe5e5e5,
    0x7f7f7f, 0xff0000, 0x00ff00, 0xffff00, 0x5c5cff, 0xff00ff, 0x00ffff, 0xffffff
};
/* clang-format on */

static long Distance(int a, int b)
{
    long dr = ((a >> 16) & 255) - ((b >> 16) & 255);
    long dg = ((a >> 8) & 255) - ((b >> 8) & 255);
    long db = (a & 255) - (b & 255);
    return 2 * dr * dr + 4 * dg * dg + 3 * db * db;
}

static int CubeRgb(int i)
{
    static const int lv[6] = {0, 95, 135, 175, 215, 255};
    if (i >= 232) {
        int g = 8 + (i - 232) * 10;
        return g << 16 | g << 8 | g;
    }
    i -= 16;
    return lv[i / 36] << 16 | lv[i / 6 % 6] << 8 | lv[i % 6];
}

/* RGBを端末の色番号へ減色する。256色では、端末の設定に左右されない16番以降を使う。 */
static int Nearest(int rgb)
{
    static struct {
        int rgb, colors, index;
    } cache[256];

    unsigned slot = ((unsigned)rgb * 2654435761u >> 24) & 255;
    int i, lo = colorCount >= 256 ? 16 : 0, best = 0;
    long d, bestD = -1;
    if (cache[slot].colors == colorCount && cache[slot].rgb == rgb) {
        return cache[slot].index;
    }
    for (i = lo; i < colorCount; i++) {
        d = Distance(rgb, lo ? CubeRgb(i) : ansi16[i]);
        if (bestD < 0 || d < bestD) {
            bestD = d;
            best = i;
        }
    }
    cache[slot].rgb = rgb;
    cache[slot].colors = colorCount;
    return cache[slot].index = best;
}

/* baseは30(文字)か40(背景)。 */
static void AddColor(int rgb, int base)
{
    char buf[32];
    int i;
    if (rgb < 0 || !colorCount) {
        return;
    }
    if (colorCount >= VT_TRUECOLOR) {
        sprintf(buf, ";%d;2;%d;%d;%d", base + 8, rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255);
    } else {
        i = Nearest(rgb);
        if (colorCount >= 256) {
            sprintf(buf, ";%d;5;%d", base + 8, i);
        } else {
            sprintf(buf, ";%d", i < 8 ? base + i : base + 60 + i - 8);
        }
    }
    TuiVtOut_Add(buf);
}

static void SetStyle(const TuiCell *c)
{
    if (styleKnown && style.attr == c->attr && style.fg == c->fg && style.bg == c->bg) {
        return;
    }
    style = *c;
    styleKnown = 1;
    TuiVtOut_Add("\033[0");
    if (c->attr & TUI_BOLD) {
        TuiVtOut_Add(";1");
    }
    if (c->attr & TUI_DIM) {
        TuiVtOut_Add(";2");
    }
    if (c->attr & TUI_ITALIC) {
        TuiVtOut_Add(";3");
    }
    if (c->attr & TUI_UNDERLINE) {
        TuiVtOut_Add(";4");
    }
    if (c->attr & TUI_REVERSE) {
        TuiVtOut_Add(";7");
    }
    AddColor(c->fg, 30);
    AddColor(c->bg, 40);
    TuiVtOut_Add("m");
}

/* ------------------------------------------------------------------ 文字 */

static char Ascii(unsigned int ch)
{
    if (ch < 0x80) {
        return (char)ch;
    }
    if (ch == 0x2500 || ch == 0x2550 || ch == 0x2504) {
        return '-';
    }
    if (ch == 0x2502 || ch == 0x2551 || ch == 0x2506) {
        return '|';
    }
    if (ch >= 0x2500 && ch < 0x2580) {
        return '+';
    }
    if (ch >= 0x2580 && ch < 0x25A0) {
        return '#';
    }
    if (ch >= 0x2800 && ch < 0x2900) {
        return '.';
    }
    return '?';
}

static void AddChar(const TuiCell *c)
{
    char buf[8];
    int n;
    if (unicode) {
        int i;
        n = TuiUtf_Encode(c->ch, buf);
        for (i = 0; i < 2 && c->comb[i]; i++) {     /* 重ねる結合文字は、続けて送る */
            Append(buf, (size_t)n);
            n = TuiUtf_Encode(c->comb[i], buf);
        }
    } else {
        buf[0] = Ascii(c->ch);
        buf[1] = ' ';
        n = c->width;
    }
    Append(buf, (size_t)n);
}

void TuiVtOut_Put(int x, int y, const TuiCell *c, int n)
{
    char buf[32];
    int i, known = 0;                /* 書き込み位置が分かっているか */
    if (!painting) {
        painting = 1;
        TuiVtOut_Add("\033[?25l");
    }
    curX = curY = -2;
    for (i = 0; i < n; i++) {
        if (c[i].width == 0) {
            continue;
        }
        if (!known) {
            if (i) {
                sprintf(buf, "\033[%dG", x + i + 1);
            } else {
                sprintf(buf, "\033[%d;%dH", y + 1, x + 1);
            }
            TuiVtOut_Add(buf);
        }
        SetStyle(&c[i]);
        AddChar(&c[i]);
        /* 文字幅の解釈が端末と違っても後ろがずれないよう、ASCII以外の後は位置を指定し直す。 */
        known = c[i].ch < 0x80 || !unicode;
    }
}

/*
 * 1回分の描画を同期出力(mode 2026)で囲む。対応する端末は、終わりが届くまで画面を更新しないので、
 * 描いている途中の画面が見えない。対応しない端末は無視する。
 */
static void Synchronize(void)
{
    static const char begin[] = "\033[?2026h";
    size_t n = sizeof begin - 1;
    if (!len) {
        return;
    }
    TuiVtOut_Add("\033[?2026l");
    TuiVtOut_Add(begin);                          /* 場所を確保してから、先頭へ移す */
    memmove(out + n, out, len - n);
    memcpy(out, begin, n);
}

void TuiVtOut_Flush(int cx, int cy)
{
    char buf[40];
    if (cx < 0) {
        cx = cy = -1;
    }
    if (cx != curX || cy != curY) {
        if (cx >= 0) {
            sprintf(buf, "\033[%d;%dH\033[?25h", cy + 1, cx + 1);
            TuiVtOut_Add(buf);
        } else if (!painting) {
            TuiVtOut_Add("\033[?25l");
        }
    }
    curX = cx;
    curY = cy;
    painting = 0;
    Synchronize();
}

void TuiVtOut_Image(int x, int y, const char *data, size_t n)
{
    char buf[32];
    if (!painting) {
        painting = 1;
        TuiVtOut_Add("\033[?25l");
    }
    sprintf(buf, "\033[%d;%dH", y + 1, x + 1);
    TuiVtOut_Add(buf);
    Append(data, n);
    curX = curY = -2;                /* 描いた後のカーソルの位置は、端末によって違う */
}

int TuiVtOut_GraphicsReply(const char *seq, int *sixel, int *cell_w, int *cell_h, int *win_w, int *win_h)
{
    size_t n = strlen(seq);
    int a, b, c;
    if (n < 3 || seq[0] != 0x1B || seq[1] != '[') {
        return -1;
    }
    if (seq[n - 1] == 'c' && seq[2] == '?') {
        /* DA1: ESC [ ? 62 ; 4 ; 22 c。4がsixel */
        const char *p = seq + 3;
        *sixel = 0;
        while (*p >= '0' && *p <= '9') {
            int v = 0;
            while (*p >= '0' && *p <= '9') {
                v = v * 10 + (*p++ - '0');
            }
            if (v == 4) {
                *sixel = 1;
            }
            if (*p == ';') {
                p++;
            }
        }
        return 1;
    }
    if (seq[n - 1] == 't' && sscanf(seq + 2, "%d;%d;%dt", &a, &b, &c) == 3 && b > 0 && c > 0) {
        if (a == 6) {
            *cell_h = b;
            *cell_w = c;
            return 0;
        }
        if (a == 4) {
            *win_h = b;
            *win_w = c;
            return 0;
        }
    }
    return -1;
}

char *TuiVtOut_Clipboard(const char *s, size_t n, size_t *len)
{
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const unsigned char *u = (const unsigned char *)s;
    char *out, *p;
    size_t i;
    if (n > 1024 * 1024) {
        return NULL;              /* 端末が受け付けないことが多い */
    }
    if (!(out = (char *)malloc(16 + (n + 2) / 3 * 4))) {
        return NULL;
    }
    p = out + sprintf(out, "\033]52;c;");
    for (i = 0; i + 2 < n; i += 3) {
        *p++ = digits[u[i] >> 2];
        *p++ = digits[(u[i] & 3) << 4 | u[i + 1] >> 4];
        *p++ = digits[(u[i + 1] & 15) << 2 | u[i + 2] >> 6];
        *p++ = digits[u[i + 2] & 63];
    }
    if (i < n) {
        *p++ = digits[u[i] >> 2];
        *p++ = digits[(u[i] & 3) << 4 | (i + 1 < n ? u[i + 1] >> 4 : 0)];
        *p++ = i + 1 < n ? digits[(u[i + 1] & 15) << 2] : '=';
        *p++ = '=';
    }
    *p++ = '\a';
    *p = 0;
    *len = (size_t)(p - out);
    return out;
}
