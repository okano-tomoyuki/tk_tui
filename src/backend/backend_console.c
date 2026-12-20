/*
 * backend_console.c -- Windowsコンソールを直接使うバックエンド
 *
 * MSYS2のncursesは全角文字を1セルとして書き込み、入力した日本語も文字として
 * 返さないため、Windowsではcursesを使わない。
 * 出力はVTエスケープシーケンス、入力はReadConsoleInputWで行う。Windows 10以降が対象。
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "backend.h"
#include "../platform/platform.h"

#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#  define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif

static HANDLE hIn, hOut;
static DWORD oldIn, oldOut;
static int scrW, scrH;
static DWORD buttons;            /* 直前のマウスボタンの状態 */
static wchar_t highSurrogate;
static TuiInput queue[16];
static int qHead, qCount;

/* ---------------------------------------------------------------- 出力 */

static wchar_t *out;
static size_t outLen, outCap;

static void Append(const wchar_t *s, size_t n)
{
    if (outLen + n > outCap) {
        size_t cap = outCap ? outCap * 2 : 4096;
        wchar_t *p;
        while (cap < outLen + n) cap *= 2;
        p = (wchar_t *)realloc(out, cap * sizeof(wchar_t));
        if (!p) return;
        out = p;
        outCap = cap;
    }
    memcpy(out + outLen, s, n * sizeof(wchar_t));
    outLen += n;
}

static void AppendAscii(const char *s)
{
    for (; *s; s++) {
        wchar_t c = (wchar_t)(unsigned char)*s;
        Append(&c, 1);
    }
}

static void AppendChar(unsigned int ch)
{
    wchar_t w[2];
    if (ch > 0xFFFF) {
        w[0] = (wchar_t)(0xD800 + ((ch - 0x10000) >> 10));
        w[1] = (wchar_t)(0xDC00 + ((ch - 0x10000) & 0x3FF));
        Append(w, 2);
    } else {
        w[0] = (wchar_t)ch;
        Append(w, 1);
    }
}

static void Send(void)
{
    size_t done = 0;
    while (done < outLen) {
        DWORD n, want = (DWORD)(outLen - done > 8192 ? 8192 : outLen - done);
        if (!WriteConsoleW(hOut, out + done, want, &n, NULL) || n == 0) break;
        done += n;
    }
    outLen = 0;
}

static void AppendColor(int rgb, int base)
{
    char buf[32];
    if (rgb < 0) return;
    sprintf(buf, ";%d;2;%d;%d;%d", base, rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255);
    AppendAscii(buf);
}

static void AppendStyle(const TuiCell *c)
{
    AppendAscii("\033[0");
    if (c->attr & TUI_BOLD) AppendAscii(";1");
    if (c->attr & TUI_DIM) AppendAscii(";2");
    if (c->attr & TUI_ITALIC) AppendAscii(";3");
    if (c->attr & TUI_UNDERLINE) AppendAscii(";4");
    if (c->attr & TUI_REVERSE) AppendAscii(";7");
    AppendColor(c->fg, 38);
    AppendColor(c->bg, 48);
    AppendAscii("m");
}

static void Put(int x, int y, const TuiCell *c, int n)
{
    const TuiCell *style = NULL;
    int i, move = 1;
    for (i = 0; i < n; i++) {
        char buf[32];
        if (c[i].width == 0) continue;
        if (move) {
            sprintf(buf, "\033[%d;%dH", y + 1, x + i + 1);
            AppendAscii(buf);
        }
        if (!style || style->attr != c[i].attr || style->fg != c[i].fg || style->bg != c[i].bg) {
            style = &c[i];
            AppendStyle(style);
        }
        AppendChar(c[i].ch);
        /* 文字幅の解釈が端末と違っても後ろがずれないよう、ASCII以外の後は位置を指定し直す。 */
        move = c[i].ch >= 0x80;
    }
}

static void Flush(int cx, int cy)
{
    char buf[40];
    AppendAscii("\033[0m");
    if (cx >= 0) {
        sprintf(buf, "\033[%d;%dH\033[?25h", cy + 1, cx + 1);
        AppendAscii(buf);
    } else {
        AppendAscii("\033[?25l");
    }
    Send();
}

static void Beep_(void)
{
    AppendAscii("\a");
    Send();
}

/* ---------------------------------------------------------- 起動・終了 */

static int Start(char *err, size_t errlen)
{
    hIn = GetStdHandle(STD_INPUT_HANDLE);
    hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!TuiPlatform_IsTerminal() || !GetConsoleMode(hIn, &oldIn) || !GetConsoleMode(hOut, &oldOut)) {
        snprintf(err, errlen, "standard input/output is not a Windows console "
                 "(when using mintty, start the program through winpty)");
        return -1;
    }
    if (!SetConsoleMode(hOut, ENABLE_PROCESSED_OUTPUT | ENABLE_WRAP_AT_EOL_OUTPUT
                              | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) {
        snprintf(err, errlen, "this console does not support escape sequences (Windows 10 or later is required)");
        return -1;
    }
    /* ENABLE_PROCESSED_INPUTを外してCtrl+Cをキーとして受け取り、簡易編集モードも切る。 */
    SetConsoleMode(hIn, ENABLE_EXTENDED_FLAGS | ENABLE_WINDOW_INPUT | ENABLE_MOUSE_INPUT);
    if (!TuiPlatform_TermSize(&scrW, &scrH)) { scrW = 80; scrH = 25; }
    buttons = 0;
    highSurrogate = 0;
    qHead = qCount = 0;
    AppendAscii("\033[?1049h\033[2J");
    Send();
    return 0;
}

static void Stop(void)
{
    AppendAscii("\033[0m\033[?25h\033[?1049l");
    Send();
    SetConsoleMode(hOut, oldOut);
    SetConsoleMode(hIn, oldIn | ENABLE_EXTENDED_FLAGS);
    free(out);
    out = NULL;
    outCap = 0;
}

static void Size(int *w, int *h)
{
    *w = scrW;
    *h = scrH;
}

/* ---------------------------------------------------------------- 入力 */

static TuiInput *Push(TuiInputType type, DWORD ctrl)
{
    TuiInput *in;
    const int cap = (int)(sizeof queue / sizeof queue[0]);
    if (qCount == cap) return NULL;
    in = &queue[(qHead + qCount++) % cap];
    memset(in, 0, sizeof *in);
    in->type = type;
    if (ctrl & SHIFT_PRESSED) in->mods |= TUI_SHIFT;
    if (ctrl & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) in->mods |= TUI_CONTROL;
    if (ctrl & (LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED)) in->mods |= TUI_ALT;
    return in;
}

static void DecodeKey(const KEY_EVENT_RECORD *k)
{
    static const struct { WORD vk; const char *sym; } map[] = {
        {VK_UP, "Up"}, {VK_DOWN, "Down"}, {VK_LEFT, "Left"}, {VK_RIGHT, "Right"},
        {VK_HOME, "Home"}, {VK_END, "End"}, {VK_PRIOR, "Prior"}, {VK_NEXT, "Next"},
        {VK_INSERT, "Insert"}, {VK_DELETE, "Delete"}, {VK_BACK, "BackSpace"},
        {VK_TAB, "Tab"}, {VK_RETURN, "Return"}, {VK_ESCAPE, "Escape"}
    };
    DWORD ctrl = k->dwControlKeyState;
    unsigned int ch = (unsigned short)k->uChar.UnicodeChar;
    char sym[16] = "";
    TuiInput *in;
    size_t i;
    int isCtrl = (ctrl & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;

    /* キーを離したイベントのうち、Alt+テンキーによる文字入力だけは拾う。 */
    if (!k->bKeyDown && !(k->wVirtualKeyCode == VK_MENU && ch)) return;
    /* IMEやペーストでは仮想キーが0になるため、文字があれば文字を優先する。 */
    if (k->wVirtualKeyCode && k->bKeyDown) {
        for (i = 0; i < sizeof map / sizeof map[0]; i++)
            if (map[i].vk == k->wVirtualKeyCode) strcpy(sym, map[i].sym);
        if (k->wVirtualKeyCode >= VK_F1 && k->wVirtualKeyCode <= VK_F24)
            sprintf(sym, "F%d", k->wVirtualKeyCode - VK_F1 + 1);
    } else if (ch == '\r' || ch == '\n') {
        strcpy(sym, "Return");
    } else if (ch == '\t') {
        strcpy(sym, "Tab");
    } else if (ch == 27) {
        strcpy(sym, "Escape");
    } else if (ch == 8 || ch == 127) {
        strcpy(sym, "BackSpace");
    }
    if (*sym) {
        if ((in = Push(TUI_IN_KEY, ctrl)) != NULL) strcpy(in->keysym, sym);
        return;
    }
    /* ConPTYはNUL文字(端末でのCtrl+Space)を、US配列でのCtrl+@にあたるキーに変換して渡す。 */
    if (!ch && isCtrl && (ctrl & SHIFT_PRESSED) && k->wVirtualKeyCode == '2') {
        if ((in = Push(TUI_IN_KEY, ctrl)) != NULL) {
            in->ch = ' ';
            in->mods &= ~(unsigned)TUI_SHIFT;
        }
        return;
    }
    /* 絵文字などは、サロゲートの前半と後半の間に文字の無いキーイベントが挟まることがある。
       前半を捨てないよう、ここで抜ける。 */
    if (!ch && !isCtrl) return;
    if (ch >= 0xD800 && ch < 0xDC00) {
        highSurrogate = (wchar_t)ch;
        return;
    }
    if (ch >= 0xDC00 && ch < 0xE000) {
        if (!highSurrogate) return;
        ch = 0x10000 + (((unsigned)highSurrogate - 0xD800) << 10) + (ch - 0xDC00);
    }
    highSurrogate = 0;
    if ((ctrl & RIGHT_ALT_PRESSED) && isCtrl && ch >= 32) {
        ctrl &= ~(DWORD)(RIGHT_ALT_PRESSED | LEFT_CTRL_PRESSED);   /* AltGrによる文字入力 */
    } else if (isCtrl && ch < 32) {
        /* 制御文字になっているので、元のキーの文字へ戻す。 */
        WORD vk = k->wVirtualKeyCode;
        if (vk >= 'A' && vk <= 'Z') ch = (unsigned)(vk - 'A' + 'a');
        else if (vk) ch = MapVirtualKeyW(vk, MAPVK_VK_TO_CHAR) & 0x7FFF;
        else if (ch) ch += ch < 27 ? 0x60 : 0x40;
    }
    if (ch < 32) return;   /* Shift単体など、文字を持たないキー */
    if ((in = Push(TUI_IN_KEY, ctrl)) != NULL) {
        in->ch = ch;
        in->mods &= ~(unsigned)TUI_SHIFT;   /* Shiftは文字に反映済み(Linuxの端末と揃える) */
    }
}

static void DecodeMouse(const MOUSE_EVENT_RECORD *m)
{
    static const struct { DWORD bit; int button; } map[] = {
        {FROM_LEFT_1ST_BUTTON_PRESSED, 1}, {FROM_LEFT_2ND_BUTTON_PRESSED, 2}, {RIGHTMOST_BUTTON_PRESSED, 3}
    };
    CONSOLE_SCREEN_BUFFER_INFO info;
    int x = m->dwMousePosition.X, y = m->dwMousePosition.Y;
    TuiInput *in = NULL;
    size_t i;

    /* 座標はバッファ基準で届くので、表示範囲の左上を引く。 */
    if (GetConsoleScreenBufferInfo(hOut, &info)) {
        x -= info.srWindow.Left;
        y -= info.srWindow.Top;
    }
    if (m->dwEventFlags & MOUSE_WHEELED) {
        in = Push(TUI_IN_WHEEL, m->dwControlKeyState);
        if (in) { in->x = x; in->y = y; in->delta = (short)HIWORD(m->dwButtonState) > 0 ? 120 : -120; }
        return;
    }
    if (m->dwEventFlags & MOUSE_MOVED) {
        in = Push(TUI_IN_MOTION, m->dwControlKeyState);
        if (in) { in->x = x; in->y = y; }
        return;
    }
    if (m->dwEventFlags & ~(DWORD)DOUBLE_CLICK) return;
    for (i = 0; i < sizeof map / sizeof map[0]; i++) {
        if (!((buttons ^ m->dwButtonState) & map[i].bit)) continue;
        in = Push(m->dwButtonState & map[i].bit ? TUI_IN_PRESS : TUI_IN_RELEASE, m->dwControlKeyState);
        if (in) { in->x = x; in->y = y; in->button = map[i].button; }
    }
    buttons = m->dwButtonState;
}

static int Poll(TuiInput *result)
{
    while (qCount == 0) {
        INPUT_RECORD rec;
        DWORD n;
        int w, h;
        if (TuiPlatform_TermSize(&w, &h) && (w != scrW || h != scrH)) {
            scrW = w;
            scrH = h;
            Push(TUI_IN_RESIZE, 0);
            break;
        }
        if (!GetNumberOfConsoleInputEvents(hIn, &n) || n == 0) return 0;
        if (!ReadConsoleInputW(hIn, &rec, 1, &n) || n == 0) return 0;
        if (rec.EventType == KEY_EVENT) {
            int i, count = rec.Event.KeyEvent.wRepeatCount;
            for (i = 0; i < count || i == 0; i++) {
                if (i == 8) break;
                DecodeKey(&rec.Event.KeyEvent);
            }
        } else if (rec.EventType == MOUSE_EVENT) {
            DecodeMouse(&rec.Event.MouseEvent);
        }
    }
    *result = queue[qHead];
    qHead = (qHead + 1) % (int)(sizeof queue / sizeof queue[0]);
    qCount--;
    return 1;
}

const TuiBackend tuiConsoleBackend = {
    "console", 1, Start, Stop, Size, Put, Flush, Poll, Beep_
};
