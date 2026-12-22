/*
 * backend_curses.c -- ncurses(ワイド文字版)によるバックエンド。POSIX用
 *
 * cursesに触れてよいのはこのファイルだけ。
 */
#ifndef _XOPEN_SOURCE   /* pkg-configが定義してくることがある */
#  define _XOPEN_SOURCE 700
#endif
#ifndef _XOPEN_SOURCE_EXTENDED
#  define _XOPEN_SOURCE_EXTENDED 1
#endif
#ifndef NCURSES_WIDECHAR
#  define NCURSES_WIDECHAR 1
#endif
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#ifdef TKTUI_NCURSESW_SUBDIR
#  include <ncursesw/curses.h>
#else
#  include <curses.h>
#endif
char *tigetstr(const char *); /* term.hは短い名前のマクロを大量に定義するため取り込まない */
#include "backend.h"
#include "../platform/platform.h"

#ifdef KEY_MOUSE
#  define HAVE_MOUSE 1
#endif

static SCREEN *screen;
static int haveDefault, unicodeOk, mouseTracking;
static short pairs[257][257];   /* [fg+1][bg+1] -> 色ペア番号。0は未割当 */
static int nextPair;
static TuiInput queue[16];
static int qHead, qCount;

/* ---- 色 ---- */

static const int ansi16[16] = {
    0x000000, 0xcd0000, 0x00cd00, 0xcdcd00, 0x0000ee, 0xcd00cd, 0x00cdcd, 0xe5e5e5,
    0x7f7f7f, 0xff0000, 0x00ff00, 0xffff00, 0x5c5cff, 0xff00ff, 0x00ffff, 0xffffff
};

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

/* RGBを端末の色番号へ減色する。256色では端末設定に左右されない16番以降を使う。 */
static int ColorIndex(int rgb)
{
    static int lastRgb = -1, lastIdx;
    int i, lo = 0, hi, best = 0;
    long d, bestD = -1;

    if (rgb == lastRgb) return lastIdx;
    if (COLORS >= 256) { lo = 16; hi = 256; }
    else hi = COLORS >= 16 ? 16 : 8;
    for (i = lo; i < hi; i++) {
        d = Distance(rgb, lo ? CubeRgb(i) : ansi16[i]);
        if (bestD < 0 || d < bestD) { bestD = d; best = i; }
    }
    lastRgb = rgb;
    lastIdx = best;
    return best;
}

static short PairFor(int fg, int bg)
{
    int f, b;
    if (!has_colors() || (fg < 0 && bg < 0)) return 0;
    f = fg < 0 ? (haveDefault ? -1 : COLOR_WHITE) : ColorIndex(fg);
    b = bg < 0 ? (haveDefault ? -1 : COLOR_BLACK) : ColorIndex(bg);
    if (!pairs[f + 1][b + 1]) {
        if (nextPair >= COLOR_PAIRS || nextPair > 32767) return 0;
        if (init_pair((short)nextPair, (short)f, (short)b) == ERR) return 0;
        pairs[f + 1][b + 1] = (short)nextPair++;
    }
    return pairs[f + 1][b + 1];
}

/* ---- 起動・終了 ---- */

static void SetMouseTracking(int on)
{
    /* cursesの標準設定ではドラッグ中の移動が届かないため、xterm互換端末に要求する。 */
    const char *km = tigetstr("kmous");
    if (km && km != (char *)-1) {
        fputs(on ? "\033[?1002h" : "\033[?1002l", stdout);
        fflush(stdout);
        mouseTracking = on;
    }
}

static int Start(char *err, size_t errlen)
{
    if (!TuiPlatform_IsTerminal()) {
        snprintf(err, errlen, "standard input/output is not a terminal");
        return -1;
    }
    setlocale(LC_CTYPE, "");
    unicodeOk = MB_CUR_MAX > 1;
    /* initscr()は失敗時にプロセスを終了させるため、newterm()を使う。 */
    screen = newterm(NULL, stdout, stdin);
    if (!screen) {
        snprintf(err, errlen, "cannot initialize the terminal (is TERM set correctly?)");
        return -1;
    }
    raw();
    noecho();
    nonl();
    intrflush(stdscr, FALSE);
    keypad(stdscr, TRUE);
    nodelay(stdscr, TRUE);
    scrollok(stdscr, FALSE);
#ifdef NCURSES_VERSION
    set_escdelay(25);
#endif
    memset(pairs, 0, sizeof pairs);
    nextPair = 1;
    if (has_colors()) {
        start_color();
        haveDefault = use_default_colors() != ERR;
    }
#ifdef HAVE_MOUSE
    mousemask(ALL_MOUSE_EVENTS | REPORT_MOUSE_POSITION, NULL);
    mouseinterval(0);
    SetMouseTracking(1);
#endif
    qHead = qCount = 0;
    /* 最初のgetchで暗黙のrefreshが走り画面が消えるのを、描画前に済ませておく。 */
    refresh();
    return 0;
}

static void Stop(void)
{
    if (mouseTracking) SetMouseTracking(0);
    endwin();
    if (screen) {
        delscreen(screen);
        screen = NULL;
    }
}

static void Size(int *w, int *h)
{
    *w = COLS;
    *h = LINES;
}

/* ---- 出力 ---- */

/* UTF-8でないロケールでは罫線をASCIIに落とす。 */
static unsigned int AsciiFallback(unsigned int ch)
{
    if (ch < 0x80) return ch;
    if (ch == 0x2500 || ch == 0x2550) return '-';
    if (ch == 0x2502 || ch == 0x2551) return '|';
    if (ch >= 0x2500 && ch < 0x2580) return '+';
    return '?';
}

static void Put(int x, int y, const TuiCell *c, int n)
{
    int i;
    for (i = 0; i < n; i++, x++) {
        attr_t a = A_NORMAL;
        wchar_t ws[2] = {0, 0};
        cchar_t cc;
        unsigned int ch = c[i].ch;

        if (c[i].width == 0) continue;
        if (!unicodeOk) ch = AsciiFallback(ch);
        ws[0] = (wchar_t)ch;
        if (c[i].attr & TUI_BOLD) a |= A_BOLD;
        if (c[i].attr & TUI_DIM) a |= A_DIM;
        if (c[i].attr & TUI_UNDERLINE) a |= A_UNDERLINE;
        if (c[i].attr & TUI_REVERSE) a |= A_REVERSE;
#ifdef A_ITALIC
        if (c[i].attr & TUI_ITALIC) a |= A_ITALIC;
#endif
        if (setcchar(&cc, ws, a, PairFor(c[i].fg, c[i].bg), NULL) == OK)
            mvadd_wch(y, x, &cc);
    }
}

static void Flush(int cx, int cy)
{
    if (cx >= 0) {
        move(cy, cx);
        curs_set(1);
    } else {
        curs_set(0);
    }
    refresh();
}

static void Beep(void) { beep(); }

/* ---- 入力 ---- */

static TuiInput *Push(TuiInputType type)
{
    TuiInput *in;
    if (qCount == (int)(sizeof queue / sizeof queue[0])) return NULL;
    in = &queue[(qHead + qCount++) % (int)(sizeof queue / sizeof queue[0])];
    memset(in, 0, sizeof *in);
    in->type = type;
    return in;
}

static void PushKey(const char *sym, unsigned int ch, unsigned int mods)
{
    TuiInput *in = Push(TUI_IN_KEY);
    if (!in) return;
    if (sym) snprintf(in->keysym, sizeof in->keysym, "%s", sym);
    in->ch = ch;
    in->mods = mods;
}

static void DecodeChar(unsigned int c, unsigned int mods)
{
    if (c == '\r' || c == '\n') PushKey("Return", 0, mods);
    else if (c == '\t') PushKey("Tab", 0, mods);
    else if (c == 8 || c == 127) PushKey("BackSpace", 0, mods);
    else if (c == 27) PushKey("Escape", 0, mods);
    else if (c == 0) PushKey(NULL, ' ', mods | TUI_CONTROL);
    else if (c < 27) PushKey(NULL, c + 'a' - 1, mods | TUI_CONTROL);
    else if (c < 32) PushKey(NULL, c + 0x40, mods | TUI_CONTROL);
    else PushKey(NULL, c, mods);
}

#ifdef HAVE_MOUSE
static void PushMouse(TuiInputType type, const MEVENT *me, int button, int delta)
{
    TuiInput *in = Push(type);
    if (!in) return;
    in->x = me->x;
    in->y = me->y;
    in->button = button;
    in->delta = delta;
    if (me->bstate & BUTTON_SHIFT) in->mods |= TUI_SHIFT;
    if (me->bstate & BUTTON_CTRL) in->mods |= TUI_CONTROL;
    if (me->bstate & BUTTON_ALT) in->mods |= TUI_ALT;
}

static void DecodeMouse(void)
{
    MEVENT me;
    if (getmouse(&me) != OK) return;
#define BUTTON(n)                                                                    \
    if (me.bstate & (BUTTON##n##_PRESSED | BUTTON##n##_CLICKED |                     \
                     BUTTON##n##_DOUBLE_CLICKED))                                    \
        PushMouse(TUI_IN_PRESS, &me, n, 0);                                          \
    if (me.bstate & (BUTTON##n##_RELEASED | BUTTON##n##_CLICKED |                    \
                     BUTTON##n##_DOUBLE_CLICKED))                                    \
        PushMouse(TUI_IN_RELEASE, &me, n, 0)
    BUTTON(1);
    BUTTON(2);
    BUTTON(3);
#undef BUTTON
#ifdef BUTTON4_PRESSED
    if (me.bstate & BUTTON4_PRESSED) PushMouse(TUI_IN_WHEEL, &me, 0, 120);
#endif
#ifdef BUTTON5_PRESSED
    if (me.bstate & BUTTON5_PRESSED) PushMouse(TUI_IN_WHEEL, &me, 0, -120);
#endif
    if (me.bstate & REPORT_MOUSE_POSITION) PushMouse(TUI_IN_MOTION, &me, 0, 0);
}
#endif

static void DecodeKey(int c, unsigned int mods)
{
    static const struct { int code; const char *sym; unsigned int mods; } map[] = {
        {KEY_UP, "Up", 0}, {KEY_DOWN, "Down", 0}, {KEY_LEFT, "Left", 0}, {KEY_RIGHT, "Right", 0},
        {KEY_HOME, "Home", 0}, {KEY_END, "End", 0}, {KEY_PPAGE, "Prior", 0}, {KEY_NPAGE, "Next", 0},
        {KEY_IC, "Insert", 0}, {KEY_DC, "Delete", 0}, {KEY_BACKSPACE, "BackSpace", 0},
        {KEY_ENTER, "Return", 0}, {KEY_BTAB, "Tab", TUI_SHIFT},
        {KEY_SLEFT, "Left", TUI_SHIFT}, {KEY_SRIGHT, "Right", TUI_SHIFT},
        {KEY_SR, "Up", TUI_SHIFT}, {KEY_SF, "Down", TUI_SHIFT},
        {KEY_SHOME, "Home", TUI_SHIFT}, {KEY_SEND, "End", TUI_SHIFT},
        {KEY_SDC, "Delete", TUI_SHIFT}
    };
    size_t i;

    for (i = 0; i < sizeof map / sizeof map[0]; i++)
        if (map[i].code == c) {
            PushKey(map[i].sym, 0, mods | map[i].mods);
            return;
        }
    if (c >= KEY_F(1) && c <= KEY_F(24)) {
        /* 多くの端末はShift+F1をF13として送る。 */
        char name[16];
        int n = c - KEY_F0;
        if (n > 12) { n -= 12; mods |= TUI_SHIFT; }
        snprintf(name, sizeof name, "F%d", n);
        PushKey(name, 0, mods);
        return;
    }
#ifdef NCURSES_VERSION
    {
        /* Ctrl+矢印等は固定のKEY_*が無く、"kLFT5"のような拡張名で判別する。 */
        static const struct { const char *cap, *sym; } ext[] = {
            {"kUP", "Up"}, {"kDN", "Down"}, {"kLFT", "Left"}, {"kRIT", "Right"},
            {"kHOM", "Home"}, {"kEND", "End"}, {"kPRV", "Prior"}, {"kNXT", "Next"},
            {"kIC", "Insert"}, {"kDC", "Delete"}
        };
        const char *nm = keyname(c);
        for (i = 0; nm && i < sizeof ext / sizeof ext[0]; i++) {
            size_t n = strlen(ext[i].cap);
            if (strncmp(nm, ext[i].cap, n) == 0 && (nm[n] == 0 || nm[n + 1] == 0)) {
                int m = nm[n] ? nm[n] - '1' : 1;
                if (m & 1) mods |= TUI_SHIFT;
                if (m & 2) mods |= TUI_ALT;
                if (m & 4) mods |= TUI_CONTROL;
                PushKey(ext[i].sym, 0, mods);
                return;
            }
        }
    }
#endif
}

static void PushResize(void)
{
    TuiInput *in = Push(TUI_IN_RESIZE);
    (void)in;
}

static int Poll(TuiInput *out)
{
    while (qCount == 0) {
        wint_t wc;
        int rc;
        int w, h;
        if (TuiPlatform_TermSize(&w, &h) && (w != COLS || h != LINES)) {
            resizeterm(h, w);
            PushResize();
            break;
        }
        rc = get_wch(&wc);
        if (rc == ERR) return 0;
        if (rc == KEY_CODE_YES) {
            if (wc == KEY_RESIZE) {
                PushResize();
            }
#ifdef HAVE_MOUSE
            else if (wc == KEY_MOUSE) DecodeMouse();
#endif
            else DecodeKey((int)wc, 0);
        } else if (wc == 27) {
            /* ESCの直後に文字が続いていればAlt+文字、無ければEscキー単体。 */
            wint_t next;
            rc = get_wch(&next);
            if (rc == ERR) DecodeChar(27, 0);
            else if (rc == KEY_CODE_YES) DecodeKey((int)next, TUI_ALT);
            else DecodeChar((unsigned int)next, TUI_ALT);
        } else {
            DecodeChar((unsigned int)wc, 0);
        }
    }
    *out = queue[qHead];
    qHead = (qHead + 1) % (int)(sizeof queue / sizeof queue[0]);
    qCount--;
    return 1;
}

const TuiBackend tuiCursesBackend = {
    "curses", 1, Start, Stop, Size, Put, Flush, Poll, Beep, NULL, NULL
};
