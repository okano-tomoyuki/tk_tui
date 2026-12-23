/*
 * vtin.c -- 端末から届いたバイト列を、キーとマウスの入力に直す
 *
 * terminfoは使わず、広く使われている端末の並びをまとめて受け付ける。互いに食い違うものは無い。
 *
 *   xterm系   ESC [ A   ESC [ 1 ; 5 A   ESC [ 3 ~   ESC O P   ESC [ < 0 ; 1 ; 1 M
 *   rxvt      ESC [ 3 ^ (Ctrl)  ESC [ 3 $ (Shift)  ESC [ a (Shift)  ESC O a (Ctrl)
 *   Linux     ESC [ [ A (F1)
 *   拡張      ESC [ 27 ; 5 ; 9 ~   ESC [ 9 ; 5 u   (Ctrl+Tabなどを区別する端末。xtermのmodifyOtherKeysと
 *             Kittyのキーボード方式。どちらも画面を開くときに頼む)
 *             ESC [ 97 ; 1 : 3 u   ESC [ 1 ; 1 : 3 A   (Kittyの方式で、キーを離したこと。:2は押し続けた繰り返し)
 *   貼り付け  ESC [ 200 ~ 中身 ESC [ 201 ~   (bracketed paste)
 *   フォーカス ESC [ I (得た)  ESC [ O (失った)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vtin.h"

static unsigned char buf[64];
static int n, alt;                   /* altは、Escが前に付いていたこと */
static int keyUp;                    /* 今読んでいる並びが、キーを離したことを表す */
static int pressed;                  /* 最後に押したボタン(古い形式では、離したボタンが分からない) */
static TuiInput queue[16];
static int qHead, qCount;

static char *paste;                  /* 貼り付けの途中なら、それまでの中身 */
static size_t pasteLen, pasteCap;
static int pasting;

enum { QUEUE = sizeof queue / sizeof queue[0] };

void TuiVtIn_Reset(void)
{
    while (qCount) {
        free(queue[qHead].text);
        qHead = (qHead + 1) % QUEUE;
        qCount--;
    }
    n = alt = pressed = qHead = pasting = 0;
}

int TuiVtIn_Waiting(void)
{
    return n > 0 || alt || pasting;
}

int TuiVtIn_Next(TuiInput *in)
{
    if (!qCount) {
        return 0;
    }
    *in = queue[qHead];
    qHead = (qHead + 1) % QUEUE;
    qCount--;
    return 1;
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
    in->mods = mods | (alt ? TUI_ALT : 0);
    return in;
}

static void Key(const char *sym, unsigned ch, unsigned mods)
{
    TuiInput *in = Push(keyUp ? TUI_IN_KEYUP : TUI_IN_KEY, mods);
    if (!in) {
        return;
    }
    if (sym) {
        strcpy(in->keysym, sym);
    }
    in->ch = ch;
}

static void Char(unsigned c, unsigned mods)
{
    if (c == '\r' || c == '\n') {
        Key("Return", 0, mods);
    } else if (c == '\t') {
        Key("Tab", 0, mods);
    } else if (c == 8 || c == 127) {
        Key("BackSpace", 0, mods);
    } else if (c == 27) {
        Key("Escape", 0, mods);
    } else if (c == 0) {
        Key(NULL, ' ', mods | TUI_CONTROL);
    } else if (c < 27) {
        Key(NULL, c + 'a' - 1, mods | TUI_CONTROL);
    } else if (c < 32) {
        Key(NULL, c + 0x40, mods | TUI_CONTROL);
    } else if (c >= 0x80 && c < 0xA0) {
        return;
    } else {
        /* Shiftは文字に反映する。 */
        if ((mods & TUI_SHIFT) && c >= 'a' && c <= 'z') {
            c -= 'a' - 'A';
        }
        Key(NULL, c, mods & ~(unsigned)TUI_SHIFT);
    }
}

static void Function(int k, unsigned mods)
{
    char name[16];
    /* 多くの端末はShift+F1をF13として送る。 */
    if (k > 12) {
        k -= 12;
        mods |= TUI_SHIFT;
    }
    sprintf(name, "F%d", k);
    Key(name, 0, mods);
}

/* 矢印などの、最後の1文字で決まるキー。 */
static int Letter(int c, unsigned mods)
{
    static const struct {
        char c;
        const char *sym;
    } map[] = {{'A', "Up"}, {'B', "Down"}, {'C', "Right"}, {'D', "Left"}, {'H', "Home"}, {'F', "End"}, {'M', "Return"}};

    size_t i;
    for (i = 0; i < sizeof map / sizeof map[0]; i++) {
        if (map[i].c == c) {
            Key(map[i].sym, 0, mods);
            return 1;
        }
    }
    if (c >= 'P' && c <= 'S') {
        Function(c - 'P' + 1, mods);
        return 1;
    }
    if (c == 'Z') {
        Key("Tab", 0, mods | TUI_SHIFT);
        return 1;
    }
    return 0;
}

/* 番号で決まるキー(ESC [ 番号 ~)。 */
static void Numbered(int k, unsigned mods)
{
    static const char *const syms[] = {NULL, "Home", "Insert", "Delete", "End", "Prior", "Next", "Home", "End"};

    static const struct {
        int first, last, f;
    } ranges[] = {{11, 15, 1}, {17, 21, 6}, {23, 24, 11}, {25, 26, 13}, {28, 29, 15}, {31, 34, 17}};

    size_t i;
    if (k >= 1 && k <= 8) {
        Key(syms[k], 0, mods);
        return;
    }
    for (i = 0; i < sizeof ranges / sizeof ranges[0]; i++) {
        if (k >= ranges[i].first && k <= ranges[i].last) {
            Function(ranges[i].f + k - ranges[i].first, mods);
            return;
        }
    }
}

/* 番号1が修飾なし。そこから引いた値が、Shift=1、Alt=2、Ctrl=4の和になる。 */
static unsigned Mods(int m)
{
    unsigned r = 0;
    m = m > 0 ? m - 1 : 0;
    if (m & 1) {
        r |= TUI_SHIFT;
    }
    if (m & 2) {
        r |= TUI_ALT;
    }
    if (m & 4) {
        r |= TUI_CONTROL;
    }
    return r;
}

static void Mouse(int b, int x, int y, int release)
{
    unsigned mods = (b & 4 ? TUI_SHIFT : 0) | (b & 8 ? TUI_ALT : 0) | (b & 16 ? TUI_CONTROL : 0);
    int button = (b & 3) + 1;
    TuiInput *in;
    if (b & 128) {
        return;                              /* 「戻る」などの追加のボタン */
    }
    if (b & 64) {
        if (button > 2 || release) {
            return;            /* 横方向のホイール */
        }
        if ((in = Push(TUI_IN_WHEEL, mods)) == NULL) {
            return;
        }
        in->delta = button == 1 ? 120 : -120;
    } else if (b & 32) {
        if ((in = Push(TUI_IN_MOTION, mods)) == NULL) {
            return;
        }
    } else {
        if (button == 4) {
            release = 1;
            button = pressed;
        }
        if (!button || (in = Push(release ? TUI_IN_RELEASE : TUI_IN_PRESS, mods)) == NULL) {
            return;
        }
        in->button = button;
        pressed = release ? 0 : button;
    }
    in->x = x > 0 ? x - 1 : 0;
    in->y = y > 0 ? y - 1 : 0;
}

/* ESC [ ... 終わりの文字。bufには全体が入っている。 */
static void Csi(void)
{
    int v[4] = {0, 0, 0, 0}, count = 0, i = 2, last = buf[n - 1], kind = 0, event = 1;
    unsigned mods;
    if (buf[2] == '[') {
        if (last >= 'A' && last <= 'E') {
            Function(last - 'A' + 1, 0);
        }
        return;
    }
    if (buf[2] == 'M' && n == 6) {
        Mouse(buf[3] - 32, buf[4] - 32, buf[5] - 32, 0);
        return;
    }
    if (n == 3 && (last == 'I' || last == 'O')) {
        TuiInput *in = Push(TUI_IN_FOCUS, 0);
        if (in) {
            in->mods = 0;   /* 前にEscが付いていても、修飾ではない */
            in->button = last == 'I';
        }
        return;
    }
    if (buf[2] >= '<' && buf[2] <= '?') {
        kind = buf[i++];
    }
    for (; i < n - 1; i++) {
        if (buf[i] >= '0' && buf[i] <= '9') {
            if (count < 4 && v[count] < 100000) {
                v[count] = v[count] * 10 + buf[i] - '0';
            }
        } else if (buf[i] == ';') {
            count++;
        } else if (buf[i] == ':' && count == 1) {
            /* 修飾の後ろは、Kittyの方式での種類(1:押した、2:繰り返し、3:離した) */
            for (event = 0; i + 1 < n - 1 && buf[i + 1] >= '0' && buf[i + 1] <= '9'; i++) {
                event = event * 10 + buf[i + 1] - '0';
            }
        } else if (buf[i] == ':') {
            while (i + 1 < n - 1 && buf[i + 1] != ';') {
                i++;       /* 細かい指定は使わない */
            }
        } else {
            return;                                   /* 問い合わせへの返事など */
        }
    }
    if (kind == '<') {
        if (last == 'M' || last == 'm') {
            Mouse(v[0], v[1], v[2], last == 'm');
        }
        return;
    }
    if (kind) {
        return;
    }
    if (last == '~' && count == 0 && v[0] == 200) {
        pasting = 1;
        pasteLen = 0;
        return;
    }
    mods = Mods(v[1]);
    keyUp = event == 3;
    if (last == '~' && v[0] == 27 && count >= 2) {
        Char((unsigned)v[2], mods);
    } else if (last == '~') {
        Numbered(v[0], mods);
    } else if (last == 'u') {
        Char((unsigned)v[0], mods);
    } else if (last == '^') {
        Numbered(v[0], TUI_CONTROL);
    } else if (last == '$') {
        Numbered(v[0], TUI_SHIFT);
    } else if (last == '@') {
        Numbered(v[0], TUI_CONTROL | TUI_SHIFT);
    } else if (last >= 'a' && last <= 'd') {
        Letter(last - 'a' + 'A', TUI_SHIFT);
    } else if (last != 'M' && !(last == 'R' && count && v[0] > 1)) {
        Letter(last, mods);
    }
    keyUp = 0;
}

static int Done(void)
{
    n = alt = 0;
    return 1;
}

static int Utf8(void)
{
    int need = buf[0] < 0x80                     ? 1
               : buf[0] >= 0xC2 && buf[0] < 0xE0 ? 2
               : buf[0] >= 0xE0 && buf[0] < 0xF0 ? 3
               : buf[0] >= 0xF0 && buf[0] < 0xF5 ? 4
                                                 : 0;
    unsigned c;
    int i;
    if (!need) {
        return Done();
    }
    if (n > 1 && (buf[n - 1] & 0xC0) != 0x80) {       /* 途切れている。新しい文字から読み直す */
        buf[0] = buf[n - 1];
        n = 1;
        alt = 0;
        return Utf8();
    }
    if (n < need) {
        return 0;
    }
    c = need == 1 ? buf[0] : buf[0] & (0xFFu >> (need + 1));
    for (i = 1; i < need; i++) {
        c = c << 6 | (buf[i] & 0x3F);
    }
    Char(c, 0);
    return Done();
}

/* たまった分で1つの入力になるなら、それを確定する。 */
static int Parse(void)
{
    int last = buf[n - 1];
    if (buf[0] != 27) {
        return Utf8();
    }
    if (n == 1) {
        return 0;
    }
    if (last == 27 && n > 2) {                        /* 途中で途切れて、次の並びが始まった */
        n = 1;
        alt = 0;
        return 0;
    }
    if (buf[1] == '[') {
        if (n == 2) {
            return 0;
        }
        if (buf[2] == '[') {
            if (n < 4) {
                return 0;
            }
        } else if (buf[2] == 'M') {
            if (n < 6) {
                return 0;
            }
        } else if (last == '$') {
            if (buf[2] < '0' || buf[2] > '9') {
                return 0;
            }
        } else if (last < 0x40 || last > 0x7E) {
            if (last >= 0x20 && last < 0x7F && n < (int)sizeof buf) {
                return 0;
            }
            return Done();
        }
        Csi();
        return Done();
    }
    if (buf[1] == 'O') {
        if (n == 2 || (last >= '0' && last <= '9' && n < 5)) {
            return 0;
        }
        if (last >= 'a' && last <= 'd') {
            Letter(last - 'a' + 'A', TUI_CONTROL);
        } else {
            Letter(last, n > 3 ? Mods(last == buf[2] ? 1 : buf[2] - '0') : 0);
        }
        return Done();
    }
    /* Esc+文字は、Alt+文字。 */
    alt = 1;
    memmove(buf, buf + 1, (size_t)--n);
    return Parse();
}

/* 貼り付けを1つの入力にする。改行は、端末が送るCRやCRLFをLFにそろえる。 */
static void EndPaste(void)
{
    static const char end[] = "\033[201~";
    TuiInput *in;
    char *t;
    size_t i, k = 0;
    pasting = 0;
    pasteLen -= sizeof end - 1;
    if (!(t = (char *)malloc(pasteLen + 1))) {
        return;
    }
    for (i = 0; i < pasteLen; i++) {
        if (paste[i] != '\r') {
            t[k++] = paste[i];
        } else if (i + 1 >= pasteLen || paste[i + 1] != '\n') {
            t[k++] = '\n';
        }
    }
    t[k] = 0;
    if ((in = Push(TUI_IN_PASTE, 0)) != NULL) {
        in->text = t;
    } else {
        free(t);
    }
}

static void AddPaste(unsigned char b)
{
    static const char end[] = "\033[201~";
    if (pasteLen == pasteCap) {
        size_t cap = pasteCap ? pasteCap * 2 : 256;
        char *p = (char *)realloc(paste, cap);
        if (!p) {
            pasting = 0;
            return;
        }
        paste = p;
        pasteCap = cap;
    }
    paste[pasteLen++] = (char)b;
    if (pasteLen >= sizeof end - 1 && memcmp(paste + pasteLen - (sizeof end - 1), end, sizeof end - 1) == 0) {
        EndPaste();
    }
}

void TuiVtIn_Feed(unsigned char b)
{
    if (pasting) {
        AddPaste(b);
        return;
    }
    if (n == (int)sizeof buf) {
        Done();
    }
    buf[n++] = b;
    Parse();
}

void TuiVtIn_Timeout(void)
{
    int i, count = n;
    unsigned char rest[sizeof buf];
    if (pasting) {
        return;                              /* 貼り付けは、終わりの並びが来るまで続く */
    }
    if (!n) {
        alt = 0;
        return;
    }
    if (buf[0] != 27) {
        Done();
        return;
    }
    if (n == 1) {
        Char(27, 0);
        Done();
        return;
    }
    /* ESC [ だけが届いたなら、Alt+[。 */
    memcpy(rest, buf, (size_t)count);
    alt = 1;
    Char(rest[1], 0);
    alt = n = 0;
    for (i = 2; i < count; i++) {
        Char(rest[i], 0);
    }
}
