/*
 * text.c -- text
 *
 * 位置は「先頭からの文字数」(offset)で持ち、"行.桁"との変換は必要なときに行う。
 * 本文は論理行の配列、タグは範囲の配列、マークは位置1つで表す。編集のたびに、後ろにある
 * 範囲とマークをずらす。Tkと同じく、本文の末尾には常に消せない改行がある。
 * 画像は、本文に1文字(U+FFFC)を置き、位置と設定を別に持つ。画像のある表示行は2セル以上の
 * 高さになり得るので、縦の位置は表示行の番号ではなく「先頭からのセル数」で数える。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../tuitk_int.h"

typedef struct Line {
    char *s;                  /* 改行を含まない */
    int bytes, chars, start;  /* startは行頭のoffset */
    int rows, height, epoch;  /* 折り返し後の行数と高さ。epochがTextと違えば計算し直す */
} Line;

typedef struct Tag {
    /* オプション(OptSetのrecとして扱うため、先頭に置く) */
    int fg, bg, selFg, selBg, attr, underline, overstrike, elide, justify, lmargin1, lmargin2, rmargin;
    /* オプション以外 */
    char *name;
    int *r, n, cap;           /* r[2*i]以上r[2*i+1]未満の範囲がn個。昇順で、互いに離れている */
    OptSet set;
    unsigned state;
} Tag;

typedef struct Mark {
    char *name;
    int off, left;
} Mark;

/* 本文に埋め込んだ画像かウィンドウ。 */
typedef struct Embed {
    const char *align, *image, *create, *window;
    int padx, pady, stretch;
    /* オプション以外 */
    int off;
    char *name;               /* 画像の名前 */
    Win *text, *win;          /* winは埋め込んだウィンドウ(無ければNULL) */
    int isWin, winW, winH;    /* winW,winHは、配置の計算に使ったwinの要求サイズ */
    int visible, failed;      /* failedは、-createが失敗したので再び呼ばない印 */
    OptSet set;
    unsigned state;
} Embed;

/* 折り返した1行。文字はfrom以上to未満、xは左の字下げ。baseは文字を置く段(0からh-1)。 */
typedef struct Row {
    int from, to, x, width, h, base;
} Row;

typedef struct Undo {
    int kind, off, chars;
    char *text;
} Undo;

enum { U_SEP, U_INSERT, U_DELETE, U_REPLACE };   /* U_REPLACEはlastEditだけで使う */

typedef struct UndoStack {
    Undo *v;
    int n, cap;
} UndoStack;

enum { WRAP_CHAR, WRAP_NONE, WRAP_WORD };

static const char *const wrapNames[] = {"char", "none", "word", NULL};

typedef struct Text {
    const char *wrapName, *yscroll, *xscroll;
    int width, height, bd, relief, fg, bg, selFg, selBg, attr, padx, pady, undo, autosep, maxundo;
    /* 以下はオプション以外の状態 */
    int wrap;
    Line *lines;
    int nLines, capLines;
    Tag **tags;               /* 優先順位の低い順。"sel"は常にある */
    int nTags;
    Mark *marks;              /* [0]はinsert、[1]はcurrent */
    int nMarks;
    Embed **embeds;           /* offの昇順 */
    int nEmbeds, imageCount, nWindows;   /* nWindowsはウィンドウ用の場所の数(空の場所を含む) */
    Row *rows;                /* Layoutの結果 */
    int nRows, capRows;
    int epoch, layoutW, special;   /* specialは、配置に影響するタグがあるとき真 */
    int top, skip, left;      /* topは画面最上段の先頭文字のoffset、skipはその行の隠れている高さ */
    int pending, pendingTop;  /* 表示前にseeやyviewで指定された位置(-1で無し) */
    UndoStack undos, redos;
    int lastEdit, dirty, dirtyFixed, reverting;
    Tcl_Obj *under;           /* ポインタの下にあるタグ名のリスト(Enter/Leaveの判定用) */
    double lastY[2], lastX[2];
} Text;

#define OFF(f) ((int)offsetof(Text, f))
#define TOFF(f) ((int)offsetof(Tag, f))
#define TEXT(w) ((Text *)(w)->rec)

enum { INSERT_MARK, CURRENT_MARK };

/* clang-format off */
static const OptSpec textSpecs[] = {
    {"-autoseparators", "autoSeparators", "AutoSeparators", "1", OPT_BOOL, OFF(autosep)},
    {"-background", "background", "Background", "default", OPT_COLOR, OFF(bg)},
    {"-bd", "-borderwidth", "", "", OPT_SYNONYM, -1},
    {"-bg", "-background", "", "", OPT_SYNONYM, -1},
    {"-blockcursor", "blockCursor", "BlockCursor", "0", OPT_BOOL, -1},
    {"-borderwidth", "borderWidth", "BorderWidth", "1", OPT_PIXELS, OFF(bd)},
    {"-cursor", "cursor", "Cursor", "xterm", OPT_STRING, -1},
    {"-endline", "", "", "", OPT_STRING, -1},
    {"-exportselection", "exportSelection", "ExportSelection", "1", OPT_BOOL, -1},
    {"-fg", "-foreground", "", "", OPT_SYNONYM, -1},
    {"-font", "font", "Font", "TkFixedFont", OPT_FONT, OFF(attr)},
    {"-foreground", "foreground", "Foreground", "default", OPT_COLOR, OFF(fg)},
    {"-height", "height", "Height", "24", OPT_INT, OFF(height)},
    {"-highlightbackground", "highlightBackground", "HighlightBackground", "default", OPT_COLOR, -1},
    {"-highlightcolor", "highlightColor", "HighlightColor", "default", OPT_COLOR, -1},
    {"-highlightthickness", "highlightThickness", "HighlightThickness", "0", OPT_PIXELS, -1},
    {"-inactiveselectbackground", "inactiveSelectBackground", "Foreground", "default", OPT_COLOR, -1},
    {"-insertbackground", "insertBackground", "Foreground", "default", OPT_COLOR, -1},
    {"-insertborderwidth", "insertBorderWidth", "BorderWidth", "0", OPT_PIXELS, -1},
    {"-insertofftime", "insertOffTime", "OffTime", "300", OPT_INT, -1},
    {"-insertontime", "insertOnTime", "OnTime", "600", OPT_INT, -1},
    {"-insertunfocussed", "insertUnfocussed", "InsertUnfocussed", "none", OPT_STRING, -1},
    {"-insertwidth", "insertWidth", "InsertWidth", "1", OPT_PIXELS, -1},
    {"-maxundo", "maxUndo", "MaxUndo", "0", OPT_INT, OFF(maxundo)},
    {"-padx", "padX", "Pad", "0", OPT_PIXELS, OFF(padx)},
    {"-pady", "padY", "Pad", "0", OPT_PIXELS, OFF(pady)},
    {"-relief", "relief", "Relief", "sunken", OPT_RELIEF, OFF(relief)},
    {"-selectbackground", "selectBackground", "Foreground", "default", OPT_COLOR, OFF(selBg)},
    {"-selectborderwidth", "selectBorderWidth", "BorderWidth", "0", OPT_PIXELS, -1},
    {"-selectforeground", "selectForeground", "Background", "default", OPT_COLOR, OFF(selFg)},
    {"-setgrid", "setGrid", "SetGrid", "0", OPT_BOOL, -1},
    {"-spacing1", "spacing1", "Spacing", "0", OPT_PIXELS, -1},
    {"-spacing2", "spacing2", "Spacing", "0", OPT_PIXELS, -1},
    {"-spacing3", "spacing3", "Spacing", "0", OPT_PIXELS, -1},
    {"-startline", "", "", "", OPT_STRING, -1},
    {"-state", "state", "State", "normal", OPT_STATE, STATES_NORMAL},
    {"-tabs", "tabs", "Tabs", "", OPT_STRING, -1},
    {"-tabstyle", "tabStyle", "TabStyle", "tabular", OPT_STRING, -1},
    {"-takefocus", "takeFocus", "TakeFocus", "", OPT_STRING, -1},
    {"-undo", "undo", "Undo", "0", OPT_BOOL, OFF(undo)},
    {"-width", "width", "Width", "80", OPT_INT, OFF(width)},
    {"-wrap", "wrap", "Wrap", "char", OPT_STRING, OFF(wrapName)},
    {"-xscrollcommand", "xScrollCommand", "ScrollCommand", "", OPT_STRING, OFF(xscroll)},
    {"-yscrollcommand", "yScrollCommand", "ScrollCommand", "", OPT_STRING, OFF(yscroll)},
    {NULL, NULL, NULL, NULL, OPT_STRING, -1}
};
/* clang-format on */

#define T(name, type, off) {name, "", "", "", type, off}
/* clang-format off */
static const OptSpec tagSpecs[] = {
    T("-background", OPT_COLOR, TOFF(bg)), T("-bgstipple", OPT_STRING, -1),
    T("-borderwidth", OPT_PIXELS, -1), T("-elide", OPT_BOOLUNSET, TOFF(elide)),
    T("-fgstipple", OPT_STRING, -1), T("-font", OPT_FONT, TOFF(attr)),
    T("-foreground", OPT_COLOR, TOFF(fg)), T("-justify", OPT_JUSTIFYUNSET, TOFF(justify)),
    T("-lmargin1", OPT_PIXELS, TOFF(lmargin1)), T("-lmargin2", OPT_PIXELS, TOFF(lmargin2)),
    T("-lmargincolor", OPT_COLOR, -1), T("-offset", OPT_PIXELS, -1),
    T("-overstrike", OPT_BOOLUNSET, TOFF(overstrike)), T("-overstrikefg", OPT_COLOR, -1),
    T("-relief", OPT_STRING, -1), T("-rmargin", OPT_PIXELS, TOFF(rmargin)),
    T("-rmargincolor", OPT_COLOR, -1), T("-selectbackground", OPT_COLOR, TOFF(selBg)),
    T("-selectforeground", OPT_COLOR, TOFF(selFg)), T("-spacing1", OPT_PIXELS, -1),
    T("-spacing2", OPT_PIXELS, -1), T("-spacing3", OPT_PIXELS, -1), T("-tabs", OPT_STRING, -1),
    T("-tabstyle", OPT_STRING, -1), T("-underline", OPT_BOOLUNSET, TOFF(underline)),
    T("-underlinefg", OPT_COLOR, -1), T("-wrap", OPT_STRING, -1),
    {NULL, NULL, NULL, NULL, OPT_STRING, -1}
};
/* clang-format on */
#undef T

static const char *const alignNames[] = {"baseline", "bottom", "center", "top", NULL};
/* clang-format off */
static const OptSpec embedSpecs[] = {
    {"-align", "", "", "center", OPT_STRING, (int)offsetof(Embed, align)},
    {"-padx", "", "", "0", OPT_PIXELS, (int)offsetof(Embed, padx)},
    {"-pady", "", "", "0", OPT_PIXELS, (int)offsetof(Embed, pady)},
    {"-image", "", "", "", OPT_IMAGE, (int)offsetof(Embed, image)},
    {"-name", "", "", "", OPT_STRING, -1},
    {NULL, NULL, NULL, NULL, OPT_STRING, -1}
};
/* clang-format on */

enum { E_ALIGN = 0, E_NAME = 4 };      /* embedSpecsの並び */

/* clang-format off */
static const OptSpec windowSpecs[] = {
    {"-align", "", "", "center", OPT_STRING, (int)offsetof(Embed, align)},
    {"-create", "", "", "", OPT_STRING, (int)offsetof(Embed, create)},
    {"-padx", "", "", "0", OPT_PIXELS, (int)offsetof(Embed, padx)},
    {"-pady", "", "", "0", OPT_PIXELS, (int)offsetof(Embed, pady)},
    {"-stretch", "", "", "0", OPT_BOOL, (int)offsetof(Embed, stretch)},
    {"-window", "", "", "", OPT_STRING, (int)offsetof(Embed, window)},
    {NULL, NULL, NULL, NULL, OPT_STRING, -1}
};
/* clang-format on */

static char *DupN(const char *s, size_t n)
{
    char *p = (char *)ckalloc(n + 1);
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}

/* ------------------------------------------------------------ 位置と本文 */

static int Total(const Text *t)   /* 末尾の改行の次。"end"の位置 */
{
    const Line *l = &t->lines[t->nLines - 1];
    return l->start + l->chars + 1;
}

static int LineAt(const Text *t, int off)
{
    int lo = 0, hi = t->nLines - 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (t->lines[mid].start <= off) {
            lo = mid;
        } else {
            hi = mid - 1;
        }
    }
    return lo;
}

static const char *CharPtr(const Line *l, int ch)
{
    return l->bytes == l->chars ? l->s + ch : TuiUtf_At(l->s, ch);
}

static unsigned CharAt(const Text *t, int off)
{
    const Line *l = &t->lines[LineAt(t, off)];
    unsigned cp = '\n';
    if (off - l->start < l->chars) {
        TuiUtf_Next(CharPtr(l, off - l->start), l->s + l->bytes, &cp);
    }
    return cp;
}

static Tcl_Obj *IndexObj(const Text *t, int off)
{
    int i;
    if (off >= Total(t)) {
        return Tcl_ObjPrintf("%d.0", t->nLines + 1);
    }
    i = LineAt(t, off);
    return Tcl_ObjPrintf("%d.%d", i + 1, off - t->lines[i].start);
}

static void Renumber(Text *t, int from)
{
    int i;
    for (i = from; i < t->nLines; i++) {
        t->lines[i].start = i ? t->lines[i - 1].start + t->lines[i - 1].chars + 1 : 0;
    }
}

static void SetLine(Line *l, const char *a, size_t na, const char *b, size_t nb)
{
    char *s = (char *)ckalloc(na + nb + 1);
    memcpy(s, a, na);
    memcpy(s + na, b, nb);
    s[na + nb] = 0;
    if (l->s) {
        ckfree(l->s);
    }
    l->s = s;
    l->bytes = (int)(na + nb);
    l->chars = TuiUtf_Count(s);
    l->epoch = 0;
}

static void InsertChars(Text *t, int off, const char *s)
{
    int li = LineAt(t, off), added = 0, i;
    const char *nl, *p;
    char *tail;
    size_t head, nTail;

    for (p = s; (p = strchr(p, '\n')) != NULL; p++) {
        added++;
    }
    head = (size_t)(CharPtr(&t->lines[li], off - t->lines[li].start) - t->lines[li].s);
    nTail = (size_t)t->lines[li].bytes - head;
    tail = DupN(t->lines[li].s + head, nTail);
    if (added) {
        if (t->nLines + added > t->capLines) {
            t->capLines = (t->nLines + added) * 2;
            t->lines = (Line *)ckrealloc((char *)t->lines, sizeof(Line) * (size_t)t->capLines);
        }
        memmove(t->lines + li + 1 + added, t->lines + li + 1, sizeof(Line) * (size_t)(t->nLines - li - 1));
        memset(t->lines + li + 1, 0, sizeof(Line) * (size_t)added);
        t->nLines += added;
    }
    for (i = 0; i <= added; i++) {
        size_t n;
        nl = strchr(s, '\n');
        n = nl ? (size_t)(nl - s) : strlen(s);
        if (i == 0) {
            char *keep = DupN(t->lines[li].s, head), *join;
            join = (char *)ckalloc(n + nTail + 1);
            memcpy(join, s, n);
            if (!added) {
                memcpy(join + n, tail, nTail);
            }
            SetLine(&t->lines[li], keep, head, join, n + (added ? 0 : nTail));
            ckfree(join);
            ckfree(keep);
        } else {
            SetLine(&t->lines[li + i], s, n, tail, i == added ? nTail : 0);
        }
        s += n + 1;
    }
    ckfree(tail);
    Renumber(t, li);
}

static void DeleteChars(Text *t, int a, int b)
{
    int la = LineAt(t, a), lb = LineAt(t, b), i;
    Line *x = &t->lines[la], *y = &t->lines[lb];
    const char *ps = CharPtr(x, a - x->start), *pe = CharPtr(y, b - y->start);
    char *head = DupN(x->s, (size_t)(ps - x->s)), *tail = DupN(pe, strlen(pe));
    SetLine(x, head, strlen(head), tail, strlen(tail));
    ckfree(head);
    ckfree(tail);
    if (lb > la) {
        for (i = la + 1; i <= lb; i++) {
            ckfree(t->lines[i].s);
        }
        memmove(t->lines + la + 1, t->lines + lb + 1, sizeof(Line) * (size_t)(t->nLines - lb - 1));
        t->nLines -= lb - la;
    }
    Renumber(t, la);
}

/* offより前にある、埋め込んだものの数。 */
static int EmbedsBefore(const Text *t, int off)
{
    int lo = 0, hi = t->nEmbeds;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (t->embeds[mid]->off < off) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

static Embed *EmbedAt(const Text *t, int off)
{
    int i = EmbedsBefore(t, off);
    return i < t->nEmbeds && t->embeds[i]->off == off ? t->embeds[i] : NULL;
}

static void AppendChars(const Text *t, Tcl_Obj *o, int a, int b)
{
    int i;
    if (a >= b) {
        return;
    }
    for (i = LineAt(t, a); i < t->nLines && t->lines[i].start < b; i++) {
        const Line *l = &t->lines[i];
        int from = a > l->start ? a - l->start : 0, to = b - l->start;
        const char *p = CharPtr(l, from), *q = to >= l->chars ? l->s + l->bytes : CharPtr(l, to);
        Tcl_AppendToObj(o, p, (int)(q - p));
        if (to > l->chars) {
            Tcl_AppendToObj(o, "\n", 1);
        }
    }
}

/* 埋め込んだものを除いた本文。 */
static Tcl_Obj *GetChars(const Text *t, int a, int b)
{
    Tcl_Obj *o = Tcl_NewObj();
    int i;
    if (a < 0) {
        a = 0;
    }
    if (b > Total(t)) {
        b = Total(t);
    }
    for (i = EmbedsBefore(t, a); i < t->nEmbeds && t->embeds[i]->off < b; i++) {
        AppendChars(t, o, a, t->embeds[i]->off);
        a = t->embeds[i]->off + 1;
    }
    AppendChars(t, o, a, b);
    return o;
}

/* ------------------------------------------------------------------ タグ */

static int TagFind(const Text *t, const char *name)
{
    int i;
    for (i = 0; i < t->nTags; i++) {
        if (strcmp(t->tags[i]->name, name) == 0) {
            return i;
        }
    }
    return -1;
}

static Tag *TagGet(Text *t, const char *name)
{
    int i = TagFind(t, name);
    Tag *g;
    if (i >= 0) {
        return t->tags[i];
    }
    g = (Tag *)ckalloc(sizeof *g);
    memset(g, 0, sizeof *g);
    g->name = DupN(name, strlen(name));
    g->set.specs = tagSpecs;
    g->set.rec = g;
    g->set.recSize = offsetof(Tag, name);
    g->set.state = &g->state;
    TuiSet_Init(NULL, &g->set);
    t->tags = (Tag **)ckrealloc((char *)t->tags, sizeof(Tag *) * (size_t)(t->nTags + 1));
    t->tags[t->nTags++] = g;
    return g;
}

static void TagFree(Tag *g)
{
    TuiSet_Free(&g->set);
    ckfree(g->name);
    if (g->r) {
        ckfree((char *)g->r);
    }
    ckfree((char *)g);
}

/* endがoffより大きい最初の範囲の番号。 */
static int RangeAfter(const Tag *g, int off)
{
    int lo = 0, hi = g->n;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (g->r[2 * mid + 1] > off) {
            hi = mid;
        } else {
            lo = mid + 1;
        }
    }
    return lo;
}

static int TagHas(const Tag *g, int off)
{
    int i = RangeAfter(g, off);
    return i < g->n && g->r[2 * i] <= off;
}

static void RangeSplice(Tag *g, int at, int del, int ins)
{
    if (g->n + ins - del > g->cap) {
        g->cap = (g->n + ins - del) * 2;
        g->r = (int *)ckrealloc((char *)g->r, sizeof(int) * 2 * (size_t)g->cap);
    }
    if (g->n > at + del) {
        memmove(g->r + 2 * (at + ins), g->r + 2 * (at + del), sizeof(int) * 2 * (size_t)(g->n - at - del));
    }
    g->n += ins - del;
}

static void TagAdd(Tag *g, int a, int b)
{
    int i, j;
    if (a >= b) {
        return;
    }
    i = RangeAfter(g, a - 1);               /* aに接するものも併合する */
    for (j = i; j < g->n && g->r[2 * j] <= b; j++) {
        if (g->r[2 * j] < a) {
            a = g->r[2 * j];
        }
        if (g->r[2 * j + 1] > b) {
            b = g->r[2 * j + 1];
        }
    }
    RangeSplice(g, i, j - i, 1);
    g->r[2 * i] = a;
    g->r[2 * i + 1] = b;
}

static void TagRemove(Tag *g, int a, int b)
{
    int i = RangeAfter(g, a), j, first, last;
    if (a >= b || i >= g->n || g->r[2 * i] >= b) {
        return;
    }
    for (j = i; j < g->n && g->r[2 * j] < b; j++) {
    }
    first = g->r[2 * i];
    last = g->r[2 * j - 1];
    RangeSplice(g, i, j - i, (first < a) + (last > b));
    if (first < a) {
        g->r[2 * i] = first;
        g->r[2 * i + 1] = a;
        i++;
    }
    if (last > b) {
        g->r[2 * i] = b;
        g->r[2 * i + 1] = last;
    }
}

typedef struct Style {
    int fg, bg, attr, elide, selected, next;
} Style;

/* offの文字の見た目。nextには、見た目が変わり得る次の位置を入れる。 */
static Style StyleAt(const Text *t, int off)
{
    Style s;
    int i, selFg = -1, selBg = -1, under = -1;
    s.fg = t->fg;
    s.bg = t->bg;
    s.attr = t->attr;
    s.elide = s.selected = 0;
    s.next = Total(t);
    for (i = 0; i < t->nTags; i++) {
        const Tag *g = t->tags[i];
        int k = RangeAfter(g, off);
        if (k >= g->n) {
            continue;
        }
        if (g->r[2 * k] > off) {
            if (g->r[2 * k] < s.next) {
                s.next = g->r[2 * k];
            }
            continue;
        }
        if (g->r[2 * k + 1] < s.next) {
            s.next = g->r[2 * k + 1];
        }
        if (strcmp(g->name, "sel") == 0) {
            s.selected = 1;
        }
        if (g->fg >= 0) {
            s.fg = g->fg;
        }
        if (g->bg >= 0) {
            s.bg = g->bg;
        }
        if (g->selFg >= 0) {
            selFg = g->selFg;
        }
        if (g->selBg >= 0) {
            selBg = g->selBg;
        }
        if (g->elide >= 0) {
            s.elide = g->elide;
        }
        if (g->underline >= 0) {
            under = g->underline;
        }
        s.attr |= g->attr;
        if (g->overstrike > 0) {
            s.attr |= TUI_DIM;   /* 取り消し線の代わり */
        }
    }
    if (under == 1) {
        s.attr |= TUI_UNDERLINE;
    }
    if (under == 0) {
        s.attr &= ~TUI_UNDERLINE;
    }
    if (s.selected) {
        if (selFg < 0) {
            selFg = t->selFg;
        }
        if (selBg < 0) {
            selBg = t->selBg;
        }
        if (selFg >= 0) {
            s.fg = selFg;
        }
        if (selBg >= 0) {
            s.bg = selBg;
        }
        if (selFg < 0 && selBg < 0) {
            s.attr |= TUI_REVERSE;
        }
    }
    return s;
}

/* 配置に影響するタグの有無を調べ直し、全行の折り返しを計算し直させる。 */
static void Relayout(Text *t)
{
    int i;
    t->special = 0;
    for (i = 0; i < t->nTags; i++) {
        const Tag *g = t->tags[i];
        if (g->elide >= 0 || g->justify >= 0 || g->lmargin1 || g->lmargin2 || g->rmargin) {
            t->special = 1;
        }
    }
    t->epoch++;
}

static void TagsChanged(Text *t)
{
    if (t->special) {
        t->epoch++;
    }
}

/* ------------------------------------------------------------------ 配置 */

static int Inset(const Text *t)
{
    return t->bd > 0 && t->relief != RELIEF_FLAT;
}

static int Cols(const Win *w)
{
    const Text *t = TEXT(w);
    int n = w->w - 2 * (Inset(t) + t->padx);
    return n > 0 ? n : 1;
}

static int Height(const Win *w)
{
    const Text *t = TEXT(w);
    int n = w->h - 2 * (Inset(t) + t->pady);
    return n > 0 ? n : 1;
}

static void EmbedSize(const Embed *e, int *w, int *h)
{
    TuiImage *img = e->isWin ? NULL : TuiImage_Find(e->image);
    *w = *h = 0;
    if (img) {
        TuiImage_Cells(img, 0, w, h);
    } else if (e->win) {
        *w = e->winW;
        *h = e->winH;
    } else if (e->isWin) {
        return;
    }
    *w += 2 * e->padx;
    *h += 2 * e->pady;
}

/* offにある文字cpの幅。xは行頭からの桁。 */
static int CharWidth(const Text *t, int off, unsigned cp, int x)
{
    const Embed *e;
    if (cp == '\t') {
        return 8 - x % 8;
    }
    if (cp == 0xFFFC && (e = EmbedAt(t, off)) != NULL) {
        int cw, ch;
        EmbedSize(e, &cw, &ch);
        return cw;
    }
    return cp < 32 ? 1 : TuiUtf_CharWidth(cp);
}

/* startは論理行の先頭のoffset。 */
static void AddRow(Text *t, int start, int from, int to, int x, int width)
{
    Row *r;
    int i, up = 1, h = 1;
    if (t->nRows == t->capRows) {
        t->capRows = t->capRows ? t->capRows * 2 : 8;
        t->rows = (Row *)ckrealloc((char *)t->rows, sizeof(Row) * (size_t)t->capRows);
    }
    r = &t->rows[t->nRows++];
    r->from = from;
    r->to = to;
    r->x = x;
    r->width = width;
    for (i = EmbedsBefore(t, start + from); i < t->nEmbeds && t->embeds[i]->off < start + to; i++) {
        const Embed *e = t->embeds[i];
        int ew, eh;
        if (t->special && StyleAt(t, e->off).elide) {
            continue;
        }
        EmbedSize(e, &ew, &eh);
        if (strcmp(e->align, "baseline") == 0) {
            if (eh > up) {
                up = eh;
            }
        } else if (eh > h) {
            h = eh;
        }
    }
    r->h = h > up ? h : up;
    r->base = up - 1 + (r->h - up) / 2;
}

/* 論理行liをt->rowsに割り付ける。丸ごと隠れている行は0行になる。 */
static void Layout(Win *w, int li)
{
    Text *t = TEXT(w);
    Line *l = &t->lines[li];
    const char *p = l->s, *end = l->s + l->bytes;
    int cols = Cols(w), m1 = 0, m2 = 0, mr = 0, justify = JUSTIFY_LEFT;
    int i, from = 0, x = 0, limit, brk = -1, brkX = 0, shown = 0, spaces = 0;
    Style st;

    st.elide = 0;
    st.next = Total(t);
    t->nRows = 0;
    if (t->special) {
        for (i = 0; i < t->nTags; i++) {
            const Tag *g = t->tags[i];
            if (!TagHas(g, l->start)) {
                continue;
            }
            if (g->lmargin1) {
                m1 = g->lmargin1;
            }
            if (g->lmargin2) {
                m2 = g->lmargin2;
            }
            if (g->rmargin) {
                mr = g->rmargin;
            }
            if (g->justify >= 0) {
                justify = g->justify;
            }
        }
        st = StyleAt(t, l->start);
    }
    limit = cols - m1 - mr;
    if (limit < 1) {
        limit = 1;
    }
    for (i = 0; i < l->chars; i++) {
        unsigned cp;
        int cw, n = TuiUtf_Next(p, end, &cp);
        if (l->start + i >= st.next) {
            st = StyleAt(t, l->start + i);
        }
        p += n;
        if (st.elide) {
            continue;
        }
        shown = 1;
        cw = CharWidth(t, l->start + i, cp, x);
        if (t->wrap != WRAP_NONE && x + cw > limit && x > 0) {
            if (t->wrap == WRAP_WORD && cp == ' ') {   /* 行末の空白は、はみ出してもこの行に含める */
                spaces = 1;
                continue;
            }
            if (t->wrap == WRAP_WORD && !spaces && brk > from) {
                AddRow(t, l->start, from, brk, t->nRows ? m2 : m1, brkX);
                x -= brkX;
                from = brk;
            } else {
                AddRow(t, l->start, from, i, t->nRows ? m2 : m1, x);
                x = 0;
                from = i;
            }
            limit = cols - m2 - mr;
            if (limit < 1) {
                limit = 1;
            }
            brk = -1;
            cw = CharWidth(t, l->start + i, cp, x);
        } else if (spaces) {
            AddRow(t, l->start, from, i, t->nRows ? m2 : m1, x);
            x = 0;
            from = i;
            limit = cols - m2 - mr;
            if (limit < 1) {
                limit = 1;
            }
            brk = -1;
            cw = CharWidth(t, l->start + i, cp, x);
        }
        spaces = 0;
        /* 全角文字の前後では、単語の途中とみなさずに折り返せる。 */
        if (cw == 2) {
            brk = i;
            brkX = x;
        }
        x += cw;
        if (cp == ' ' || cp == '\t' || cw == 2) {
            brk = i + 1;
            brkX = x;
        }
    }
    if (t->special && l->start + l->chars >= st.next) {
        st = StyleAt(t, l->start + l->chars);
    }
    if (!shown && st.elide && li < t->nLines - 1) {
        l->rows = l->height = 0;
        l->epoch = t->epoch;
        return;
    }
    AddRow(t, l->start, from, l->chars, t->nRows ? m2 : m1, x);
    if (justify != JUSTIFY_LEFT && t->wrap != WRAP_NONE) {
        for (i = 0; i < t->nRows; i++) {
            Row *r = &t->rows[i];
            int room = cols - mr - r->x - r->width;
            if (room > 0) {
                r->x += justify == JUSTIFY_RIGHT ? room : room / 2;
            }
        }
    }
    l->rows = t->nRows;
    for (i = l->height = 0; i < t->nRows; i++) {
        l->height += t->rows[i].h;
    }
    l->epoch = t->epoch;
}

static int RowsOf(Win *w, int li)
{
    Text *t = TEXT(w);
    if (t->layoutW != Cols(w)) {
        t->layoutW = Cols(w);
        t->epoch++;
    }
    if (t->lines[li].epoch != t->epoch) {
        if (t->wrap == WRAP_NONE && !t->special && !t->nEmbeds) {
            t->lines[li].rows = t->lines[li].height = 1;
            t->lines[li].epoch = t->epoch;
        } else {
            Layout(w, li);
        }
    }
    return t->lines[li].rows;
}

/* 先頭から数えた表示行の番号。 */
static int RowsBefore(Win *w, int li)
{
    int i, n = 0;
    for (i = 0; i < li; i++) {
        n += RowsOf(w, i);
    }
    return n;
}

static int XOf(Win *w, int li, const Row *r, int ch)
{
    Text *t = TEXT(w);
    const Line *l = &t->lines[li];
    const char *p = CharPtr(l, r->from);
    int i, x = 0;
    Style st;
    st.elide = 0;
    st.next = t->special ? l->start : Total(t);
    for (i = r->from; i < ch && i < l->chars; i++) {
        unsigned cp;
        if (l->start + i >= st.next) {
            st = StyleAt(t, l->start + i);
        }
        p += TuiUtf_Next(p, l->s + l->bytes, &cp);
        if (!st.elide) {
            x += CharWidth(t, l->start + i, cp, x);
        }
    }
    return r->x + x;
}

/* offがある表示行(liの中で何番目か)と桁。Layout済みの状態になる。 */
static void Locate(Win *w, int off, int *line, int *row, int *x)
{
    Text *t = TEXT(w);
    int li, ch, r;
    if (off >= Total(t)) {
        off = Total(t) - 1;
    }
    li = LineAt(t, off);
    ch = off - t->lines[li].start;
    RowsOf(w, li);
    Layout(w, li);
    for (r = 0; r + 1 < t->nRows && ch >= t->rows[r].to; r++) {
    }
    *line = li;
    *row = r;
    if (x) {
        *x = t->nRows ? XOf(w, li, &t->rows[r], ch) : 0;
    }
}

static int RowNumber(Win *w, int off)
{
    int li, r;
    Locate(w, off, &li, &r, NULL);
    return RowsBefore(w, li) + r;
}

static int TotalRows(Win *w)
{
    return RowsBefore(w, TEXT(w)->nLines);
}

/* 以下の5つは、縦の位置をセル数で数える。 */
static int HeightBefore(Win *w, int li)
{
    int i, n = 0;
    for (i = 0; i < li; i++) {
        RowsOf(w, i);
        n += TEXT(w)->lines[i].height;
    }
    return n;
}

static int TotalHeight(Win *w)
{
    return HeightBefore(w, TEXT(w)->nLines);
}

/* offがある表示行の上端。rowには、その行の情報を入れる。 */
static int RowTop(Win *w, int off, Row *row)
{
    Text *t = TEXT(w);
    int li, r, i, y;
    Locate(w, off, &li, &r, NULL);
    for (i = y = 0; i < r; i++) {
        y += t->rows[i].h;
    }
    if (row) {
        memset(row, 0, sizeof *row);
        if (t->nRows) {
            *row = t->rows[r];
        }
    }
    return y + HeightBefore(w, li);
}

static int ViewTop(Win *w)
{
    Text *t = TEXT(w);
    Row row;
    int y = RowTop(w, t->top, &row);
    if (t->skip >= row.h) {
        t->skip = row.h ? row.h - 1 : 0;
    }
    return y + t->skip;
}

/* 上からyセル目にある表示行の先頭のoffset。skipには、その行の中で何段目かを入れる。 */
static int RowAt(Win *w, int y, int *skip)
{
    Text *t = TEXT(w);
    int i, r;
    *skip = 0;
    if (y < 0) {
        y = 0;
    }
    for (i = 0; i < t->nLines; i++) {
        RowsOf(w, i);
        if (y < t->lines[i].height) {
            Layout(w, i);
            for (r = 0; y >= t->rows[r].h; r++) {
                y -= t->rows[r].h;
            }
            *skip = y;
            return t->lines[i].start + t->rows[r].from;
        }
        y -= t->lines[i].height;
    }
    return Total(t) - 1;
}

/* 表示行の番号から、その行の先頭のoffset。 */
static int RowStart(Win *w, int n)
{
    Text *t = TEXT(w);
    int i, rows;
    if (n < 0) {
        n = 0;
    }
    for (i = 0; i < t->nLines; i++) {
        rows = RowsOf(w, i);
        if (n < rows) {
            Layout(w, i);
            return t->lines[i].start + t->rows[n].from;
        }
        n -= rows;
    }
    return Total(t) - 1;
}

/* offがある表示行の、桁xにある文字のoffset。 */
static int OffsetIn(Win *w, int off, int x)
{
    Text *t = TEXT(w);
    int li, r, i, last;
    const Row *row;
    const Line *l;
    const char *p;
    Style st;

    Locate(w, off, &li, &r, NULL);
    if (!t->nRows) {
        return off;
    }
    row = &t->rows[r];
    l = &t->lines[li];
    x -= row->x;
    last = r + 1 < t->nRows ? row->to - 1 : row->to;
    p = CharPtr(l, row->from);
    st.elide = 0;
    st.next = t->special ? l->start : Total(t);
    {
        int cx = 0;
        for (i = row->from; i < last; i++) {
            unsigned cp;
            int cw = 0;
            if (l->start + i >= st.next) {
                st = StyleAt(t, l->start + i);
            }
            p += TuiUtf_Next(p, l->s + l->bytes, &cp);
            if (!st.elide) {
                cw = CharWidth(t, l->start + i, cp, cx);
            }
            if (cw && x < cx + cw) {
                break;
            }
            cx += cw;
        }
    }
    return l->start + i;
}

/* 画面上の位置にある文字のoffset。yは本文の上端から。 */
static int OffsetAt(Win *w, int x, int y)
{
    int total = TotalHeight(w), skip;
    y += ViewTop(w);
    return OffsetIn(w, RowAt(w, y < total ? y : total - 1, &skip), x + TEXT(w)->left);
}

static void ScrollTo(Win *w, int y)
{
    Text *t = TEXT(w);
    int max = TotalHeight(w) - Height(w);
    t->top = RowAt(w, y > max ? max : y, &t->skip);
    TuiScroll_Changed(w);
}

static int VisibleWidth(Win *w)
{
    Text *t = TEXT(w);
    int li, r, n = Height(w), max = 0;
    if (t->wrap != WRAP_NONE) {
        return Cols(w);
    }
    Locate(w, t->top, &li, &r, NULL);
    for (n += t->skip; li < t->nLines && n > 0; li++) {
        if (!RowsOf(w, li)) {
            continue;
        }
        Layout(w, li);
        if (t->rows[0].x + t->rows[0].width > max) {
            max = t->rows[0].x + t->rows[0].width;
        }
        n -= t->rows[0].h;
    }
    return max;
}

static void ClampLeft(Win *w)
{
    Text *t = TEXT(w);
    int max = VisibleWidth(w) + 1 - Cols(w);   /* 行末のカーソルの分を足す */
    if (t->wrap != WRAP_NONE || max < 0) {
        max = 0;
    }
    if (t->left > max) {
        t->left = max;
    }
    if (t->left < 0) {
        t->left = 0;
    }
}

static void See(Win *w, int off)
{
    Text *t = TEXT(w);
    Row row;
    int li, r, x, n, top, mid, h = Height(w), near_ = h / 3 > 3 ? h / 3 : 3, cols = Cols(w);
    if (!(w->flags & WF_MAPPED)) {
        t->pending = off;
        t->pendingTop = 0;
        return;
    }
    Locate(w, off, &li, &r, &x);
    n = RowTop(w, off, &row);
    top = ViewTop(w);
    /* 少し外れただけなら端に寄せ、遠ければ中央に置く。画面より高い行は、上端を合わせる。 */
    mid = row.h < h ? n - h / 2 + (row.h - 1) / 2 : n;
    if (n < top) {
        if (n + row.h < top + h) {
            ScrollTo(w, top - n <= near_ ? n : mid);
        }
    } else if (n > top && n + row.h > top + h) {
        ScrollTo(w, row.h < h && n + row.h - (top + h) <= near_ ? n + row.h - h : mid);
    }
    if (t->wrap == WRAP_NONE) {
        if (x < t->left) {
            t->left = x;
        } else if (x >= t->left + cols) {
            t->left = x - cols + 1;
        }
        TuiScroll_Changed(w);
    }
}

static void ArrangeWindows(Win *w);
static void CreateWindows(Win *w);

static void Scrolled(Win *w)
{
    Text *t = TEXT(w);
    int total, top, i;
    if (!(w->flags & WF_MAPPED)) {
        return;
    }
    if (t->pending >= 0) {
        int off = t->pending;
        t->pending = -1;
        if (t->pendingTop) {
            ScrollTo(w, RowTop(w, off, NULL));
        } else {
            See(w, off);
        }
        w->flags &= ~(unsigned)WF_SCROLL;
    }
    total = TotalHeight(w);
    top = ViewTop(w);
    if (top > total - Height(w)) {
        top = total - Height(w);
    }
    if (top < 0) {
        top = 0;
    }
    t->top = RowAt(w, top, &t->skip);
    ClampLeft(w);
    TuiScroll_Report(w, t->yscroll, top, Height(w), total, t->lastY);
    if (!(w->flags & WF_DEAD)) {
        TuiScroll_Report(w, t->xscroll, t->left, Cols(w), VisibleWidth(w), t->lastX);
    }
    if ((w->flags & WF_DEAD) || !t->nWindows) {
        return;
    }
    ArrangeWindows(w);
    CreateWindows(w);
    if (w->flags & WF_DEAD) {
        return;
    }
    for (i = 0; i < t->nEmbeds; i++) {   /* 動いたウィンドウの中身の配置と、<Map>などの通知 */
        if (t->embeds[i]->win && (t->embeds[i]->win->flags & (WF_CONFIGURED | WF_MAPCHANGE))) {
            TuiApp_Relayout(w->app);
            break;
        }
    }
}

/* 余白を除いた、画像やウィンドウの大きさと、行の上端から見た上端。 */
static int EmbedTop(const Embed *e, const Row *row, int *w, int *h)
{
    int eh, align = e->align[0] == 'b' ? e->align[1] : e->align[0];
    EmbedSize(e, w, &eh);
    if (e->stretch && e->win) {
        eh = align == 'a' ? row->base + 1 : row->h;
    }
    *w -= 2 * e->padx;
    *h = eh - 2 * e->pady;
    switch (align) {
    case 't':
        return e->pady;
    case 'a':
        return row->base + 1 - eh + e->pady;       /* baseline */
    case 'o':
        return row->h - eh + e->pady;              /* bottom */
    default:
        return (row->h - eh) / 2 + e->pady;
    }
}

static void DrawRow(Win *w, Draw *d, int li, int r, int y)
{
    const Embed *e;
    Text *t = TEXT(w);
    const Line *l = &t->lines[li];
    const Row *row = &t->rows[r];
    const char *p = CharPtr(l, row->from);
    int i, x = 0, x0 = Inset(t) + t->padx + row->x - t->left;
    Style st = StyleAt(t, l->start + row->from);

    for (i = row->from; i < row->to; i++) {
        unsigned cp;
        int cw;
        if (l->start + i >= st.next) {
            st = StyleAt(t, l->start + i);
        }
        p += TuiUtf_Next(p, l->s + l->bytes, &cp);
        if (st.elide) {
            continue;
        }
        cw = CharWidth(t, l->start + i, cp, x);
        if (row->h > 1 || cp == 0xFFFC) {
            TuiDraw_Fill(d, x0 + x, y, cw, row->h, st.fg, st.bg, st.attr & TUI_REVERSE);
        }
        if (cp == '\t') {
            TuiDraw_Fill(d, x0 + x, y + row->base, cw, 1, st.fg, st.bg, st.attr);
        } else if (cp == 0xFFFC && (e = EmbedAt(t, l->start + i)) != NULL) {
            TuiImage *img = e->isWin ? NULL : TuiImage_Find(e->image);
            int iw, ih, top = EmbedTop(e, row, &iw, &ih);
            if (img) {
                TuiImage_Draw(img, 0, d, x0 + x + e->padx, y + top, st.fg, st.bg, st.attr);
            }
        } else {
            TuiDraw_Char(d, x0 + x, y + row->base, cp, st.fg, st.bg, st.attr);
        }
        x += cw;
    }
    if (r + 1 == t->nRows) {   /* 改行に付いた背景色や選択は、右端まで伸ばす */
        st = StyleAt(t, l->start + l->chars);
        if (st.bg != t->bg || (st.attr & TUI_REVERSE)) {
            x0 += x;
            TuiDraw_Fill(d, x0, y, w->w - x0, row->h, st.fg, st.bg, st.attr & TUI_REVERSE);
        }
    }
}

static void Display(Win *w, Draw *d)
{
    Text *t = TEXT(w);
    int in = Inset(t), x0 = in + t->padx, y = in + t->pady, h = Height(w), li, r, n;
    Draw cd = *d;

    TuiDraw_Fill(d, 0, 0, w->w, w->h, t->fg, t->bg, 0);
    if (in) {
        TuiDraw_Box(d, 0, 0, w->w, w->h, t->relief, t->fg, t->bg, w->state & ST_FOCUS ? TUI_BOLD : 0);
    }
    if (cd.x0 < d->ox + x0) {
        cd.x0 = d->ox + x0;
    }
    if (cd.x1 > d->ox + x0 + Cols(w)) {
        cd.x1 = d->ox + x0 + Cols(w);
    }
    if (cd.y0 < d->oy + y) {
        cd.y0 = d->oy + y;
    }
    if (cd.y1 > d->oy + y + h) {
        cd.y1 = d->oy + y + h;
    }
    ViewTop(w);
    Locate(w, t->top, &li, &r, NULL);
    for (n = -t->skip; li < t->nLines && n < h; li++, r = 0) {
        if (!RowsOf(w, li)) {
            continue;
        }
        Layout(w, li);
        for (; r < t->nRows && n < h; n += t->rows[r++].h) {
            DrawRow(w, &cd, li, r, y + n);
        }
    }
    if (w->app->focus == w && !(w->state & ST_DISABLED)) {
        Row row;
        int x;
        Locate(w, t->marks[INSERT_MARK].off, &li, &r, &x);
        n = RowTop(w, t->marks[INSERT_MARK].off, &row) + row.base - ViewTop(w);
        x -= t->left;
        if (x == Cols(w)) {
            x--;
        }
        x += d->ox + x0;
        n += d->oy + y;
        if (x >= cd.x0 && x < cd.x1 && n >= cd.y0 && n < cd.y1 && n >= d->oy + y) {
            TuiScreen_SetCursor(x, n);
        }
    }
}

/* ------------------------------------------------------ 埋め込んだウィンドウ */

/* 要求サイズが変わったウィンドウがあれば、行の折り返しと高さを計算し直させる。 */
static void WindowSizes(Win *w)
{
    Text *t = TEXT(w);
    int i, changed = 0;
    for (i = 0; t->nWindows && i < t->nEmbeds; i++) {
        Embed *e = t->embeds[i];
        if (!e->win || (e->winW == e->win->reqW && e->winH == e->win->reqH)) {
            continue;
        }
        e->winW = e->win->reqW;
        e->winH = e->win->reqH;
        changed = 1;
    }
    if (changed) {
        t->epoch++;
        TuiScroll_Changed(w);
    }
}

static void Request(Win *w, int *rw, int *rh)
{
    WindowSizes(w);
    *rw = w->ownW;
    *rh = w->ownH;
}

static void ArrangeWindows(Win *w)
{
    Text *t = TEXT(w);
    int li, r, n, i, h = Height(w), x0 = Inset(t) + t->padx, y0 = Inset(t) + t->pady;

    if (!t->nWindows) {
        return;
    }
    WindowSizes(w);
    for (i = 0; i < t->nEmbeds; i++) {
        t->embeds[i]->visible = 0;
    }
    n = -ViewTop(w);
    n += RowTop(w, t->top, NULL);
    Locate(w, t->top, &li, &r, NULL);
    for (; li < t->nLines && n < h; li++, r = 0) {
        const Line *l = &t->lines[li];
        if (!RowsOf(w, li)) {
            continue;
        }
        Layout(w, li);
        for (; r < t->nRows && n < h; n += t->rows[r++].h) {
            const Row *row = &t->rows[r];
            for (i = EmbedsBefore(t, l->start + row->from); i < t->nEmbeds && t->embeds[i]->off < l->start + row->to;
                 i++) {
                Embed *e = t->embeds[i];
                int x, top, ww, wh;
                if (!e->isWin || (t->special && StyleAt(t, e->off).elide)) {
                    continue;
                }
                x = XOf(w, li, row, e->off - l->start) - t->left;
                top = n + EmbedTop(e, row, &ww, &wh);
                if (!e->win) {
                    e->visible = x <= Cols(w);
                    continue;
                }
                if (x + e->padx >= Cols(w) || x + e->padx + ww <= 0 || top >= h || top + wh <= 0) {
                    continue;
                }
                e->visible = 1;
                TuiGeom_SetSlave(e->win, x0 + x + e->padx, y0 + top, ww, wh);
            }
        }
    }
    for (i = 0; i < t->nEmbeds; i++) {
        if (t->embeds[i]->win && !t->embeds[i]->visible) {
            TuiGeom_SetSlave(t->embeds[i]->win, 0, 0, 0, 0);
        }
    }
}

/* ウィンドウが破棄されたか、ほかの管理に移った。場所は残る。 */
static void Lost(Win *w, Win *slave)
{
    Text *t = TEXT(w);
    int i;
    for (i = 0; i < t->nEmbeds; i++) {
        if (t->embeds[i]->win == slave) {
            t->embeds[i]->win = NULL;
            TuiSet_Override(&t->embeds[i]->set, "-window", "");
            t->epoch++;
            if (!(w->flags & WF_DEAD)) {
                TuiScroll_Changed(w);
            }
        }
    }
}

static void Clip(Win *w, int r[4])
{
    const Text *t = TEXT(w);
    r[0] = Inset(t) + t->padx;
    r[1] = Inset(t) + t->pady;
    r[2] = r[0] + Cols(w);
    r[3] = r[1] + Height(w);
}

static const Container container = {"text", Request, ArrangeWindows, Lost, Clip};

static int EmbedError(Tcl_Interp *interp, const Embed *e, Win *win)
{
    Tcl_SetObjResult(interp, Tcl_ObjPrintf("can't embed %s in %s", win->path, e->text->path));
    return TCL_ERROR;
}

/* pathのウィンドウを、eの場所に埋め込む。空なら外す。 */
static int SetWindow(Tcl_Interp *interp, Embed *e, const char *path)
{
    Win *w = e->text, *win = NULL, *old = e->win, *p;
    if (*path) {
        if (!(win = TuiWin_Find(w->app, path)) || (win->flags & WF_DEAD)) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad window path name \"%s\"", path));
            return TCL_ERROR;
        }
        if (win == old) {
            return TCL_OK;
        }
        if (win == w || (win->flags & WF_TOPLEVEL)) {
            return EmbedError(interp, e, win);
        }
        for (p = w; p != win->parent; p = p->parent) {
            if (!p || (p->flags & WF_TOPLEVEL)) {
                return EmbedError(interp, e, win);
            }
        }
        for (p = w; p; p = p->master) {
            if (p == win) {
                return EmbedError(interp, e, win);
            }
        }
        /* 同じtextのほかの場所にあれば、そちらからは外れる。 */
        if (win->mgr == MGR_CONTAINER && win->master == w) {
            TuiGeom_Forget(win);
        }
        if (TuiGeom_Manage(interp, win, w, MGR_CONTAINER) != TCL_OK) {
            return TCL_ERROR;
        }
    }
    e->win = win;
    e->winW = e->winH = 0;    /* 次のWindowSizesで求める */
    if (old && win != old) {
        TuiGeom_Forget(old);
    }
    return TCL_OK;
}

/* 見えているのにウィンドウが無い場所で、-createのスクリプトを実行する。 */
static void CreateWindows(Win *w)
{
    Text *t = TEXT(w);
    Tcl_Interp *interp = w->app->interp;
    int i, again = 1;
    while (again && !(w->flags & WF_DEAD)) {
        for (again = i = 0; i < t->nEmbeds; i++) {
            Embed *e = t->embeds[i];
            Tcl_InterpState saved;
            Tcl_Obj *script;
            const char *p;
            int code, k;
            if (!e->visible || e->win || e->failed || !*e->create) {
                continue;
            }
            script = Tcl_NewObj();
            for (p = e->create; *p; p++) {
                if (p[0] == '%' && (p[1] == 'W' || p[1] == '%')) {
                    Tcl_AppendToObj(script, *++p == 'W' ? w->path : "%", -1);
                } else {
                    Tcl_AppendToObj(script, p, 1);
                }
            }
            e->failed = 1;      /* スクリプトの中で更新されても、重ねて実行しない */
            saved = Tcl_SaveInterpState(interp, TCL_OK);
            Tcl_IncrRefCount(script);
            code = Tcl_EvalObjEx(interp, script, TCL_EVAL_GLOBAL);
            Tcl_DecrRefCount(script);
            for (k = 0; k < t->nEmbeds && t->embeds[k] != e; k++) {
            }   /* スクリプトで消えたかもしれない */
            if (!(w->flags & WF_DEAD) && k < t->nEmbeds) {
                if (code == TCL_OK && !e->win) {
                    Tcl_Obj *path = Tcl_GetObjResult(interp);
                    Tcl_IncrRefCount(path);
                    code = SetWindow(interp, e, Tcl_GetString(path));
                    if (code == TCL_OK && e->win) {
                        TuiSet_Override(&e->set, "-window", e->win->path);
                        t->epoch++;
                        TuiScroll_Changed(w);
                    }
                    Tcl_DecrRefCount(path);
                }
                if (e->win) {
                    e->failed = 0;
                }
            }
            if (code != TCL_OK) {
                Tcl_AddErrorInfo(interp, "\n    (creating embedded window)");
                Tcl_BackgroundException(interp, code);
            }
            Tcl_RestoreInterpState(interp, saved);
            again = 1;
            break;
        }
    }
}

static void Measure(Win *w)
{
    Text *t = TEXT(w);
    w->ownW = (t->width > 0 ? t->width : 1) + 2 * (Inset(t) + t->padx);
    w->ownH = (t->height > 0 ? t->height : 1) + 2 * (Inset(t) + t->pady);
    if (t->nEmbeds) {
        t->epoch++;
        TuiScroll_Changed(w);
    }   /* 画像の大きさが変わったときにも呼ばれる */
}

/* ------------------------------------------------------------------ 編集 */

static void UndoPush(UndoStack *s, int kind, int off, const char *text)
{
    Undo *u;
    if (kind == U_SEP && (s->n == 0 || s->v[s->n - 1].kind == U_SEP)) {
        return;
    }
    if (s->n == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 32;
        s->v = (Undo *)ckrealloc((char *)s->v, sizeof(Undo) * (size_t)s->cap);
    }
    u = &s->v[s->n++];
    u->kind = kind;
    u->off = off;
    u->text = text ? DupN(text, strlen(text)) : NULL;
    u->chars = text ? TuiUtf_Count(text) : 0;
}

static void UndoDrop(UndoStack *s, int from, int count)
{
    int i;
    for (i = from; i < from + count; i++) {
        if (s->v[i].text) {
            ckfree(s->v[i].text);
        }
    }
    memmove(s->v + from, s->v + from + count, sizeof(Undo) * (size_t)(s->n - from - count));
    s->n -= count;
}

static void UndoClear(UndoStack *s)
{
    if (s->n) {
        UndoDrop(s, 0, s->n);
    }
}

static void UndoRecord(Text *t, int kind, int off, const char *text)
{
    int i, seps = 0;
    if (t->reverting || !t->undo) {
        return;
    }
    if (t->autosep && t->lastEdit != kind) {
        UndoPush(&t->undos, U_SEP, 0, NULL);
    }
    t->lastEdit = kind;
    UndoPush(&t->undos, kind, off, text);
    UndoClear(&t->redos);
    if (t->maxundo <= 0) {
        return;
    }
    for (i = t->undos.n - 1; i >= 0; i--) {
        if (t->undos.v[i].kind == U_SEP && ++seps >= t->maxundo) {
            UndoDrop(&t->undos, 0, i + 1);
            break;
        }
    }
}

static void SetDirty(Win *w, int dirty)
{
    Text *t = TEXT(w);
    int old = t->dirty != 0;
    t->dirty = dirty;
    if (old != (dirty != 0)) {
        TuiEvent_Virtual(w, "Modified");
    }
}

/* 編集を1つ行った後に呼ぶ。dirtyは「保存した時点」からの編集の数で、取り消すと減る。 */
static void Edited(Win *w)
{
    Text *t = TEXT(w);
    if (t->dirtyFixed) {
        return;
    }
    if (t->dirty < 0 && !t->reverting) {   /* 保存時点より前に戻ってから編集したら、もう0には戻れない */
        t->dirtyFixed = 1;
        return;
    }
    SetDirty(w, t->dirty + (t->reverting == 1 ? -1 : 1));
}

static void EmbedFree(Embed *e)
{
    if (e->win) {
        Win *win = e->win;
        e->win = NULL;
        TuiGeom_Forget(win);
    }
    TuiSet_Free(&e->set);
    if (e->name) {
        ckfree(e->name);
    }
    ckfree((char *)e);
}

static void EmbedInsert(Text *t, Embed *e, int off)
{
    int i = EmbedsBefore(t, off);
    t->embeds = (Embed **)ckrealloc((char *)t->embeds, sizeof(Embed *) * (size_t)(t->nEmbeds + 1));
    memmove(t->embeds + i + 1, t->embeds + i, sizeof(Embed *) * (size_t)(t->nEmbeds - i));
    t->embeds[i] = e;
    t->nEmbeds++;
    t->nWindows += e->isWin;
    e->off = off;
    t->epoch++;
    UndoClear(&t->undos);   /* 画像やウィンドウの挿入は取り消せない */
    UndoClear(&t->redos);
}

/* tagsがNULLなら、前後の文字に共通するタグを引き継ぐ。eは、sが埋め込みの位置を示す1文字のとき、その中身。 */
static void Insert(Win *w, int off, const char *s, Tcl_Obj *tags, Embed *e)
{
    Text *t = TEXT(w);
    int n = TuiUtf_Count(s), i, k;
    if (!n) {
        return;
    }
    if (off > Total(t) - 1) {
        off = Total(t) - 1;
    }
    InsertChars(t, off, s);
    for (i = 0; i < t->nMarks; i++) {
        Mark *m = &t->marks[i];
        if (m->off > off || (m->off == off && !m->left)) {
            m->off += n;
        }
    }
    if (t->top > off) {
        t->top += n;
    }
    for (i = EmbedsBefore(t, off); i < t->nEmbeds; i++) {
        t->embeds[i]->off += n;
    }
    for (i = 0; i < t->nTags; i++) {
        Tag *g = t->tags[i];
        for (k = RangeAfter(g, off); k < g->n; k++) {
            if (g->r[2 * k] >= off) {
                g->r[2 * k] += n;
            }
            g->r[2 * k + 1] += n;
        }
        if (tags) {
            TagRemove(g, off, off + n);
        }
    }
    if (tags) {
        Tcl_Size nt, j;
        Tcl_Obj **v;
        if (Tcl_ListObjGetElements(NULL, tags, &nt, &v) == TCL_OK) {
            for (j = 0; j < nt; j++) {
                TagAdd(TagGet(t, Tcl_GetString(v[j])), off, off + n);
            }
        }
    }
    TagsChanged(t);
    UndoRecord(t, U_INSERT, off, s);
    TuiScroll_Changed(w);
    if (e) {
        EmbedInsert(t, e, off);
    } else {
        Edited(w);      /* Tkと同じく、埋め込みだけでは「変更あり」にしない */
    }
}

static void Delete(Win *w, int a, int b)
{
    Text *t = TEXT(w);
    int i, first, last, total = Total(t), hadSel = t->tags[TagFind(t, "sel")]->n;
    Tcl_Obj *old;
    Win **wins = NULL;
    int nWins = 0;

    if (b >= total) {
        /* 末尾の改行は消せない。行頭から最後までなら行ごと消したいとみなし、直前の改行を消す。 */
        b = total - 1;
        if (a > 0 && a <= b && CharAt(t, a - 1) == '\n') {
            a--;
        }
        if (a <= b) {
            for (i = 0; i < t->nTags; i++) {
                TagRemove(t->tags[i], b, b + 1);
            }
        }
    }
    if (a >= b) {
        return;
    }
    old = GetChars(t, a, b);
    Tcl_IncrRefCount(old);
    DeleteChars(t, a, b);
#define MOVE(p) ((p) = (p) <= a ? (p) : (p) >= b ? (p) - (b - a) : a)
    for (i = 0; i < t->nMarks; i++) {
        MOVE(t->marks[i].off);
    }
    MOVE(t->top);
    first = EmbedsBefore(t, a);
    last = EmbedsBefore(t, b);
    for (i = last; i < t->nEmbeds; i++) {
        t->embeds[i]->off -= b - a;
    }
    if (last > first) {
        wins = (Win **)ckalloc(sizeof(Win *) * (size_t)(last - first));
    }
    for (i = first; i < last; i++) {
        Embed *e = t->embeds[i];
        if (e->win) {
            Tcl_Preserve(e->win);
            wins[nWins++] = e->win;
            e->win = NULL;
        }
        t->nWindows -= e->isWin;
        EmbedFree(e);
    }
    if (last > first) {
        memmove(t->embeds + first, t->embeds + last, sizeof(Embed *) * (size_t)(t->nEmbeds - last));
        t->nEmbeds -= last - first;
        if (!t->nEmbeds) {
            t->epoch++;
        }
    }
    for (i = 0; i < t->nTags; i++) {
        Tag *g = t->tags[i];
        int k, n = RangeAfter(g, a - 1);
        for (k = n; k < g->n; k++) {
            int x = g->r[2 * k], y = g->r[2 * k + 1];
            MOVE(x);
            MOVE(y);
            if (x >= y) {
                continue;
            }
            if (n > 0 && g->r[2 * n - 1] >= x) {
                g->r[2 * n - 1] = y;
                continue;
            }
            g->r[2 * n] = x;
            g->r[2 * n + 1] = y;
            n++;
        }
        g->n = n;
    }
#undef MOVE
    TagsChanged(t);
    UndoRecord(t, U_DELETE, a, Tcl_GetString(old));
    if (last > first) {
        UndoClear(&t->undos);
        UndoClear(&t->redos);
    }   /* 埋め込んだものは元に戻せない */
    Tcl_DecrRefCount(old);
    TuiScroll_Changed(w);
    /* 消した範囲のウィンドウを破棄する。<Destroy>のスクリプトが動くので、本文を直し終えてから行う。 */
    for (i = 0; i < nWins; i++) {
        TuiWin_Destroy(wins[i]);
        Tcl_Release(wins[i]);
    }
    if (wins) {
        ckfree((char *)wins);
    }
    if (w->flags & WF_DEAD) {
        return;
    }
    Edited(w);
    if (hadSel && !(w->flags & WF_DEAD) && !t->tags[TagFind(t, "sel")]->n) {
        TuiEvent_Virtual(w, "Selection");
    }
}

/* fromに積まれた操作を、区切りまで逆に実行してtoへ移す。 */
static int Revert(Win *w, UndoStack *from, UndoStack *to, int mode)
{
    Text *t = TEXT(w);
    while (from->n && from->v[from->n - 1].kind == U_SEP) {
        UndoDrop(from, from->n - 1, 1);
    }
    if (!from->n) {
        return 0;
    }
    UndoPush(to, U_SEP, 0, NULL);
    t->reverting = mode;
    while (from->n && from->v[from->n - 1].kind != U_SEP && !(w->flags & WF_DEAD)) {
        Undo u = from->v[--from->n];
        int end = u.off;
        UndoPush(to, u.kind == U_INSERT ? U_DELETE : U_INSERT, u.off, u.text);
        if (u.kind == U_INSERT) {
            Delete(w, u.off, u.off + u.chars);
        } else {
            Insert(w, u.off, u.text, NULL, NULL);
            end += u.chars;
        }
        ckfree(u.text);
        t->marks[INSERT_MARK].off = end;
    }
    t->reverting = 0;
    t->lastEdit = U_SEP;
    if (!(w->flags & WF_DEAD)) {
        See(w, t->marks[INSERT_MARK].off);
    }
    return 1;
}

/* ------------------------------------------------------------------ 位置 */

static int WordChar(unsigned cp)
{
    return cp == '_' || (cp < 0x10000 && Tcl_UniCharIsAlnum((int)cp));
}

static int IsAbbrev(const char *s, size_t n, const char *full, size_t min)
{
    return n >= min && n <= strlen(full) && strncmp(s, full, n) == 0;
}

static int MarkFind(const Text *t, const char *name, size_t n)
{
    int i;
    for (i = 0; i < t->nMarks; i++) {
        if (strlen(t->marks[i].name) == n && strncmp(t->marks[i].name, name, n) == 0) {
            return i;
        }
    }
    return -1;
}

static const char *EmbedLabel(const Embed *e)
{
    return !e->isWin ? e->name : e->win ? e->win->path : "";
}

static int EmbedFind(const Text *t, const char *name, size_t n)
{
    int i;
    for (i = 0; i < t->nEmbeds; i++) {
        if (n && strlen(EmbedLabel(t->embeds[i])) == n && strncmp(EmbedLabel(t->embeds[i]), name, n) == 0) {
            return i;
        }
    }
    return -1;
}

static int MoveLines(const Text *t, int off, int n)
{
    int li = off >= Total(t) ? t->nLines : LineAt(t, off);
    int ch = li < t->nLines ? off - t->lines[li].start : 0;
    if (n > t->nLines) {
        n = t->nLines;
    }
    if (n < -t->nLines) {
        n = -t->nLines;
    }
    li += n;
    if (li < 0) {
        li = 0;
    }
    if (li >= t->nLines) {
        return Total(t);
    }
    return t->lines[li].start + (ch < t->lines[li].chars ? ch : t->lines[li].chars);
}

/* "+ 3 chars"、"lineend"などの修飾を順に適用する。 */
static int Modifiers(Win *w, const char *s, int *off)
{
    Text *t = TEXT(w);
    for (;;) {
        int total = Total(t), display = 0, li, r, x;
        size_t n;
        while (*s == ' ' || *s == '\t') {
            s++;
        }
        if (!*s) {
            return 1;
        }
        if (*s == '+' || *s == '-') {
            int neg = *s++ == '-';
            char *end;
            long v;
            while (*s == ' ') {
                s++;
            }
            v = strtol(s, &end, 10);
            if (end == s) {
                return 0;
            }
            if (neg) {
                v = -v;
            }
            if (v > 100000000L) {
                v = 100000000L;
            }
            if (v < -100000000L) {
                v = -100000000L;
            }
            s = end;
            while (*s == ' ') {
                s++;
            }
            n = strcspn(s, " \t+-");
            if (n && s[n] == ' ' && (IsAbbrev(s, n, "display", 1) || IsAbbrev(s, n, "any", 1))) {
                const char *q = s + n;
                while (*q == ' ') {
                    q++;
                }
                if (*q && *q != '+' && *q != '-') {
                    display = *s == 'd';
                    s = q;
                    n = strcspn(s, " \t+-");
                }
            }
            if (IsAbbrev(s, n, "chars", 1) || IsAbbrev(s, n, "indices", 1)) {
                *off = v > total - *off ? total : *off + v < 0 ? 0 : *off + (int)v;
            } else if (IsAbbrev(s, n, "lines", 1)) {
                if (display && (w->flags & WF_MAPPED)) {
                    Locate(w, *off, &li, &r, &x);
                    r += RowsBefore(w, li) + (int)v;
                    *off = r < 0 ? 0 : r >= TotalRows(w) ? total : OffsetIn(w, RowStart(w, r), x);
                } else {
                    *off = MoveLines(t, *off, (int)v);
                }
            } else {
                return 0;
            }
            s += n;
            continue;
        }
        n = strcspn(s, " \t+-");
        if (s[n] == ' ' && (IsAbbrev(s, n, "display", 1) || IsAbbrev(s, n, "any", 1))) {
            display = *s == 'd';
            s += n;
            while (*s == ' ') {
                s++;
            }
            n = strcspn(s, " \t+-");
        }
        if (IsAbbrev(s, n, "linestart", 5) || IsAbbrev(s, n, "lineend", 5)) {
            int start = s[4] == 's';
            if (display && !start && *off >= total) {
                *off = total - 1;
            }
            if (*off < total) {
                li = LineAt(t, *off);
                if (display && (w->flags & WF_MAPPED)) {
                    Locate(w, *off, &li, &r, &x);
                    if (t->nRows) {
                        *off = t->lines[li].start + (start              ? t->rows[r].from
                                                     : r + 1 < t->nRows ? t->rows[r].to - 1
                                                                        : t->rows[r].to);
                    }
                } else {
                    *off = t->lines[li].start + (start ? 0 : t->lines[li].chars);
                }
            }
        } else if (IsAbbrev(s, n, "wordstart", 5)) {
            /* 画像は、単語の途中にあっても区切りとみなさない(wordendも同じ)。 */
            if (*off < total) {
                int word = 0;
                li = t->lines[LineAt(t, *off)].start;
                for (; EmbedAt(t, *off) || WordChar(CharAt(t, *off)); --*off) {
                    if (!EmbedAt(t, *off)) {
                        word = 1;
                    }
                    if (*off == li) {
                        word = 0;
                        break;
                    }
                }
                if (word) {
                    ++*off;
                }
            }
        } else if (IsAbbrev(s, n, "wordend", 5)) {
            if (*off < total) {
                int word = 0;
                for (; EmbedAt(t, *off) || WordChar(CharAt(t, *off)); ++*off) {
                    if (!EmbedAt(t, *off)) {
                        word = 1;
                    }
                }
                if (!word) {
                    ++*off;
                }
            }
        } else {
            return 0;
        }
        s += n;
    }
}

static int GetIndexStr(Tcl_Interp *interp, Win *w, const char *s, int *out)
{
    Text *t = TEXT(w);
    const char *p = s;
    char *end;
    int i, best = -1, off = 0, total = Total(t);
    size_t bestLen = 0;

    if ((i = MarkFind(t, s, strlen(s))) >= 0) {
        *out = t->marks[i].off;
        return TCL_OK;
    }
    if ((i = EmbedFind(t, s, strlen(s))) >= 0) {
        *out = t->embeds[i]->off;
        return TCL_OK;
    }
    if (*p >= '0' && *p <= '9') {
        long line = strtol(p, &end, 10), ch;
        if (*end != '.') {
            goto names;
        }
        p = end + 1;
        if (line > t->nLines) {
            off = total;
            line = 0;
        } else if (line < 1) {
            off = 0;
            line = 0;
        } else {
            off = t->lines[line - 1].start;
        }
        if (strncmp(p, "end", 3) == 0) {
            p += 3;
            if (line) {
                off += t->lines[line - 1].chars;
            }
        } else {
            ch = strtol(p, &end, 10);
            if (end == p || *p == '+' || *p == '-' || *p == ' ') {
                goto names;
            }
            p = end;
            if (line) {
                off += ch > t->lines[line - 1].chars ? t->lines[line - 1].chars : (int)ch;
            }
        }
        goto mods;
    }
    if (*p == '@') {
        int x, y, n = 0;
        if (sscanf(p, "@%d,%d%n", &x, &y, &n) != 2 || !n) {
            goto names;
        }
        p += n;
        x = TuiCell_At(x, 0) - Inset(t) - t->padx;
        y = TuiCell_At(y, 1) - Inset(t) - t->pady;
        if (y < 0) {
            y = 0;
            x = -1;
        }
        if (y >= Height(w)) {
            y = Height(w) - 1;
        }
        off = OffsetAt(w, x < 0 ? 0 : x, y);
        goto mods;
    }
names:
    p = s;
    /* 名前には空白や記号も使えるので、当てはまるもののうち最も長いものを選ぶ。 */
    for (i = 0; i < t->nMarks; i++) {
        size_t n = strlen(t->marks[i].name);
        if (n > bestLen && strncmp(p, t->marks[i].name, n) == 0 && strchr(" \t+-", p[n])) {
            bestLen = n;
            off = t->marks[i].off;
            best = 0;
        }
    }
    for (i = 0; i < t->nEmbeds; i++) {
        const char *label = EmbedLabel(t->embeds[i]);
        size_t n = strlen(label);
        if (n > bestLen && strncmp(p, label, n) == 0 && strchr(" \t+-", p[n])) {
            bestLen = n;
            off = t->embeds[i]->off;
            best = 0;
        }
    }
    for (i = 0; i < t->nTags; i++) {
        size_t n = strlen(t->tags[i]->name);
        int isLast;
        if (strncmp(p, t->tags[i]->name, n) != 0 || p[n] != '.') {
            continue;
        }
        if (strncmp(p + n, ".first", 6) == 0) {
            isLast = 0;
            n += 6;
        } else if (strncmp(p + n, ".last", 5) == 0) {
            isLast = 1;
            n += 5;
        } else {
            continue;
        }
        if (n <= bestLen || !strchr(" \t+-", p[n])) {
            continue;
        }
        if (!t->tags[i]->n) {
            if (interp) {
                Tcl_SetObjResult(
                    interp, Tcl_ObjPrintf("text doesn't contain any characters tagged with \"%s\"", t->tags[i]->name));
            }
            return TCL_ERROR;
        }
        bestLen = n;
        off = isLast ? t->tags[i]->r[2 * t->tags[i]->n - 1] : t->tags[i]->r[0];
        best = 0;
    }
    if (strncmp(p, "end", 3) == 0 && strchr(" \t+-", p[3]) && bestLen < 3) {
        bestLen = 3;
        off = total;
        best = 0;
    }
    if (best < 0) {
        goto bad;
    }
    p += bestLen;
mods:
    if (Modifiers(w, p, &off)) {
        *out = off;
        return TCL_OK;
    }
bad:
    if (interp) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad text index \"%s\"", s));
    }
    return TCL_ERROR;
}

static int GetIndex(Tcl_Interp *interp, Win *w, Tcl_Obj *o, int *out)
{
    return GetIndexStr(interp, w, Tcl_GetString(o), out);
}

/* -------------------------------------------------------- ウィジェット本体 */

static void Init(Win *w)
{
    Text *t = TEXT(w);
    static const char *const names[] = {"insert", "current"};
    int i;
    t->wrapName = t->yscroll = t->xscroll = "";
    t->lines = (Line *)ckalloc(sizeof(Line) * 4);
    memset(t->lines, 0, sizeof(Line) * 4);
    t->capLines = 4;
    t->nLines = 1;
    SetLine(&t->lines[0], "", 0, "", 0);
    t->marks = (Mark *)ckalloc(sizeof(Mark) * 2);
    for (i = 0; i < 2; i++) {
        t->marks[i].name = DupN(names[i], strlen(names[i]));
        t->marks[i].off = t->marks[i].left = 0;
    }
    t->nMarks = 2;
    t->epoch = 1;
    t->pending = -1;
    t->lastX[0] = t->lastY[0] = -1;
    t->under = Tcl_NewListObj(0, NULL);
    Tcl_IncrRefCount(t->under);
    TagGet(t, "sel");
    w->container = &container;
}

static int Configured(Tcl_Interp *interp, Win *w)
{
    Text *t = TEXT(w);
    Tcl_Obj *o = Tcl_NewStringObj(t->wrapName, -1);
    int code;
    Tcl_IncrRefCount(o);
    code = Tcl_GetIndexFromObj(interp, o, wrapNames, "wrap", 0, &t->wrap);
    Tcl_DecrRefCount(o);
    if (code != TCL_OK) {
        return TCL_ERROR;
    }
    t->epoch++;
    if (t->wrap != WRAP_NONE) {
        t->left = 0;
    }
    t->lastX[0] = t->lastY[0] = -1;
    TuiScroll_Changed(w);
    return TCL_OK;
}

static Tcl_Obj *TagsAt(const Text *t, int off)
{
    Tcl_Obj *l = Tcl_NewListObj(0, NULL);
    int i;
    for (i = 0; i < t->nTags; i++) {
        if (TagHas(t->tags[i], off)) {
            Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj(t->tags[i]->name, -1));
        }
    }
    return l;
}

/* currentマークを追従させ、ポインタの下にあるタグの束縛を実行する。 */
static void Event(Win *w, Ev *ev)
{
    Text *t = TEXT(w);
    Tcl_Obj *now, *old;
    int x, y, off = 0, inside;

    switch (ev->type) {
    case EV_KEY:
    case EV_BUTTON:
    case EV_BUTTONREL:
    case EV_MOTION:
    case EV_ENTER:
    case EV_LEAVE:
        break;
    default:
        return;
    }
    if (ev->type != EV_KEY) {
        /* ボタンを押している間は、Tkと同じく押した時点の文字に留める。 */
        if (!(ev->state & (TUI_BUTTON_MASK(1) | TUI_BUTTON_MASK(2) | TUI_BUTTON_MASK(3)))) {
            TuiWin_RootPos(w, &x, &y);
            x = ev->rootX - x;
            y = ev->rootY - y;
            inside =
                ev->type != EV_LEAVE && x >= Inset(t) && y >= Inset(t) && x < w->w - Inset(t) && y < w->h - Inset(t);
            if (inside) {
                off = OffsetAt(w, x - Inset(t) - t->padx, y - Inset(t) - t->pady);
                t->marks[CURRENT_MARK].off = off;
                now = TagsAt(t, off);
            } else {
                now = Tcl_NewListObj(0, NULL);
            }
            Tcl_IncrRefCount(now);
            old = t->under;
            t->under = now;
            Tcl_IncrRefCount(now);
            {
                Ev cross = *ev;
                cross.type = EV_LEAVE;
                TuiBind_FireParts(w, &cross, old, now);
                cross.type = EV_ENTER;
                TuiBind_FireParts(w, &cross, now, old);
            }
            Tcl_DecrRefCount(now);
            Tcl_DecrRefCount(old);
        }
        if (ev->type != EV_ENTER && ev->type != EV_LEAVE) {
            now = t->under;
            Tcl_IncrRefCount(now);
            TuiBind_FireParts(w, ev, now, NULL);
            Tcl_DecrRefCount(now);
        }
    } else {
        now = TagsAt(t, t->marks[CURRENT_MARK].off);
        Tcl_IncrRefCount(now);
        TuiBind_FireParts(w, ev, now, NULL);
        Tcl_DecrRefCount(now);
    }
}

static void Destroy(Win *w)
{
    Text *t = TEXT(w);
    int i;
    for (i = 0; i < t->nTags; i++) {
        TuiBind_DeletePart(w, t->tags[i]->name);
    }
    /* 埋め込んだウィンドウは、子でないものも一緒に破棄する。スクリプトが動くので、毎回探し直す。 */
    for (i = 0; i < t->nEmbeds; i++) {
        Win *win = t->embeds[i]->win;
        if (!win) {
            continue;
        }
        t->embeds[i]->win = NULL;
        TuiWin_Destroy(win);
        i = -1;
    }
}

static void Release(Win *w)
{
    Text *t = TEXT(w);
    int i;
    for (i = 0; i < t->nLines; i++) {
        ckfree(t->lines[i].s);
    }
    for (i = 0; i < t->nTags; i++) {
        TagFree(t->tags[i]);
    }
    for (i = 0; i < t->nMarks; i++) {
        ckfree(t->marks[i].name);
    }
    ckfree((char *)t->lines);
    ckfree((char *)t->tags);
    ckfree((char *)t->marks);
    for (i = 0; i < t->nEmbeds; i++) {
        EmbedFree(t->embeds[i]);
    }
    if (t->embeds) {
        ckfree((char *)t->embeds);
    }
    if (t->rows) {
        ckfree((char *)t->rows);
    }
    UndoClear(&t->undos);
    UndoClear(&t->redos);
    if (t->undos.v) {
        ckfree((char *)t->undos.v);
    }
    if (t->redos.v) {
        ckfree((char *)t->redos.v);
    }
    Tcl_DecrRefCount(t->under);
}

/* ------------------------------------------------------------ コマンド */

static int WrongArgs(Tcl_Interp *interp, int n, Tcl_Obj *const objv[], const char *usage)
{
    TuiGet_Usage(interp, n, objv, usage);
    return TCL_ERROR;
}

static int GetRange(Tcl_Interp *interp, Win *w, Tcl_Obj *a, Tcl_Obj *b, int *from, int *to)
{
    if (GetIndex(interp, w, a, from) != TCL_OK) {
        return TCL_ERROR;
    }
    if (b) {
        return GetIndex(interp, w, b, to);
    }
    *to = *from < Total(TEXT(w)) ? *from + 1 : *from;
    return TCL_OK;
}

/* objvは「文字列 ?タグ 文字列 タグ ...?」。 */
static void InsertList(Win *w, int off, int objc, Tcl_Obj *const objv[])
{
    int i;
    for (i = 0; i < objc && !(w->flags & WF_DEAD); i += 2) {
        int before = Total(TEXT(w)), end = before - 1;
        if (off > end) {
            off = end;
        }
        Insert(w, off, Tcl_GetString(objv[i]), i + 1 < objc ? objv[i + 1] : NULL, NULL);
        off += Total(TEXT(w)) - before;
    }
}

static int CheckTagLists(Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    int i;
    Tcl_Size n;
    for (i = 1; i < objc; i += 2) {
        if (Tcl_ListObjLength(interp, objv[i], &n) != TCL_OK) {
            return TCL_ERROR;
        }
    }
    return TCL_OK;
}

typedef struct Span {
    int a, b;
} Span;

static int CompareSpan(const void *x, const void *y)
{
    return ((const Span *)x)->a - ((const Span *)y)->a;
}

static int DeleteCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    Span *v;
    int n = 0, i;
    if (objc < 2) {
        return WrongArgs(interp, 1, objv, "index1 ?index2 ...?");
    }
    v = (Span *)ckalloc(sizeof(Span) * (size_t)objc);
    for (i = 1; i < objc; i += 2, n++) {
        if (GetRange(interp, w, objv[i], i + 1 < objc ? objv[i + 1] : NULL, &v[n].a, &v[n].b) != TCL_OK) {
            ckfree((char *)v);
            return TCL_ERROR;
        }
    }
    if (!(w->state & ST_DISABLED)) {
        /* 後ろから消せば、前の範囲の位置は変わらない。重なりは1つにまとめる。 */
        qsort(v, (size_t)n, sizeof *v, CompareSpan);
        for (i = n - 1; i > 0; i--) {
            if (v[i].a < v[i - 1].b && v[i].a < v[i].b && v[i - 1].a < v[i - 1].b) {
                if (v[i].b > v[i - 1].b) {
                    v[i - 1].b = v[i].b;
                }
                v[i].b = v[i].a;
            }
        }
        for (i = n - 1; i >= 0 && !(w->flags & WF_DEAD); i--) {
            if (v[i].a < v[i].b) {
                Delete(w, v[i].a, v[i].b);
            }
        }
    }
    ckfree((char *)v);
    return TCL_OK;
}

static int MarkCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"gravity", "names", "next", "previous", "set", "unset", NULL};

    enum { GRAVITY, NAMES, NEXT, PREVIOUS, SET, UNSET };

    static const char *const sides[] = {"left", "right", NULL};
    Text *t = TEXT(w);
    Tcl_Obj *l;
    const char *s;
    int k, i, off, best = -1;

    if (objc < 2) {
        return WrongArgs(interp, 1, objv, "option ?arg ...?");
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "mark option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    switch (k) {
    case NAMES:
        l = Tcl_NewListObj(0, NULL);
        for (i = 0; i < t->nMarks; i++) {
            Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj(t->marks[i].name, -1));
        }
        Tcl_SetObjResult(interp, l);
        return TCL_OK;
    case GRAVITY:
        if (objc < 3 || objc > 4) {
            return WrongArgs(interp, 2, objv, "markName ?gravity?");
        }
        s = Tcl_GetString(objv[2]);
        if ((i = MarkFind(t, s, strlen(s))) < 0) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("there is no mark named \"%s\"", s));
            return TCL_ERROR;
        }
        if (objc == 3) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj(t->marks[i].left ? "left" : "right", -1));
            return TCL_OK;
        }
        if (Tcl_GetIndexFromObj(interp, objv[3], sides, "mark gravity", 0, &off) != TCL_OK) {
            return TCL_ERROR;
        }
        t->marks[i].left = off == 0;
        return TCL_OK;
    case NEXT:
    case PREVIOUS: {
        int self = -1;
        if (objc != 3) {
            return WrongArgs(interp, 2, objv, "index");
        }
        s = Tcl_GetString(objv[2]);
        self = MarkFind(t, s, strlen(s));
        if (GetIndex(interp, w, objv[2], &off) != TCL_OK) {
            return TCL_ERROR;
        }
        /* 同じ位置にあるマークは登録順に並んでいるとみなす。 */
        for (i = 0; i < t->nMarks; i++) {
            int p = t->marks[i].off;
            if (k == NEXT) {
                if (p < off || (p == off && self >= 0 && i <= self)) {
                    continue;
                }
                if (best < 0 || p < t->marks[best].off) {
                    best = i;
                }
            } else {
                if (p > off || (p == off && (self < 0 || i >= self))) {
                    continue;
                }
                if (best < 0 || p >= t->marks[best].off) {
                    best = i;
                }
            }
        }
        if (best >= 0) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj(t->marks[best].name, -1));
        }
        return TCL_OK;
    }
    case SET:
        if (objc != 4) {
            return WrongArgs(interp, 2, objv, "markName index");
        }
        if (GetIndex(interp, w, objv[3], &off) != TCL_OK) {
            return TCL_ERROR;
        }
        s = Tcl_GetString(objv[2]);
        i = MarkFind(t, s, strlen(s));
        if (i < 0) {
            t->marks = (Mark *)ckrealloc((char *)t->marks, sizeof(Mark) * (size_t)(t->nMarks + 1));
            i = t->nMarks++;
            t->marks[i].name = DupN(s, strlen(s));
            t->marks[i].left = 0;
        }
        /* カーソルは末尾の改行より後ろには置けない。 */
        if (i == INSERT_MARK && off >= Total(t)) {
            off = Total(t) - 1;
        }
        t->marks[i].off = off;
        if (i == INSERT_MARK) {
            TuiApp_Redraw(w->app);
        }
        return TCL_OK;
    case UNSET: {
        int a;
        for (a = 2; a < objc; a++) {
            s = Tcl_GetString(objv[a]);
            i = MarkFind(t, s, strlen(s));
            if (i <= CURRENT_MARK) {
                continue;   /* insertとcurrentは消せない */
            }
            ckfree(t->marks[i].name);
            memmove(t->marks + i, t->marks + i + 1, sizeof(Mark) * (size_t)(t->nMarks - i - 1));
            t->nMarks--;
        }
        return TCL_OK;
    }
    }
    return TCL_OK;
}

static Tag *NeedTag(Tcl_Interp *interp, Text *t, Tcl_Obj *name)
{
    int i = TagFind(t, Tcl_GetString(name));
    if (i >= 0) {
        return t->tags[i];
    }
    Tcl_SetObjResult(interp, Tcl_ObjPrintf("tag \"%s\" isn't defined in text widget", Tcl_GetString(name)));
    return NULL;
}

static void AppendRange(Text *t, Tcl_Obj *l, int a, int b)
{
    Tcl_ListObjAppendElement(NULL, l, IndexObj(t, a));
    Tcl_ListObjAppendElement(NULL, l, IndexObj(t, b));
}

static int TagCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"add",       "bind",      "cget",  "configure", "delete", "lower", "names",
                                       "nextrange", "prevrange", "raise", "ranges",    "remove", NULL};

    enum { ADD, BIND, CGET, CONFIGURE, DELETE, LOWER, NAMES, NEXTRANGE, PREVRANGE, RAISE, RANGES, REMOVE };

    Text *t = TEXT(w);
    Tcl_Obj *l;
    Tag *g;
    int k, i, j, a, b, changed;

    if (objc < 2) {
        return WrongArgs(interp, 1, objv, "option ?arg ...?");
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "tag option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    switch (k) {
    case ADD:
    case REMOVE: {
        int sel;
        if (objc < 4) {
            return WrongArgs(interp, 2, objv, "tagName index1 ?index2 index1 index2 ...?");
        }
        g = TagGet(t, Tcl_GetString(objv[2]));
        sel = strcmp(g->name, "sel") == 0;
        for (i = 3; i < objc; i += 2) {
            if (GetRange(interp, w, objv[i], i + 1 < objc ? objv[i + 1] : NULL, &a, &b) != TCL_OK) {
                return TCL_ERROR;
            }
            if (a >= b) {
                break;   /* Tkと同じく、空の範囲があれば残りも無視する */
            }
            if (k == ADD) {
                TagAdd(g, a, b);
            } else {
                TagRemove(g, a, b);
            }
        }
        TagsChanged(t);
        if (t->special) {
            TuiScroll_Changed(w);
        }
        TuiApp_Redraw(w->app);
        if (sel) {
            TuiEvent_Virtual(w, "Selection");
        }
        return TCL_OK;
    }
    case BIND:
        if (objc < 3 || objc > 5) {
            return WrongArgs(interp, 2, objv, "tagName ?sequence? ?command?");
        }
        TagGet(t, Tcl_GetString(objv[2]));
        return TuiBind_PartCmd(interp, w, Tcl_GetString(objv[2]), objc - 3, objv + 3);
    case CGET:
        if (objc != 4) {
            return WrongArgs(interp, 2, objv, "tagName option");
        }
        return (g = NeedTag(interp, t, objv[2])) ? TuiSet_Cget(interp, &g->set, objv[3]) : TCL_ERROR;
    case CONFIGURE:
        if (objc < 3) {
            return WrongArgs(interp, 2, objv, "tagName ?-option? ?value? ?-option value ...?");
        }
        g = TagGet(t, Tcl_GetString(objv[2]));
        if (TuiSet_Configure(interp, &g->set, objc - 3, objv + 3, NULL, NULL, &changed) != TCL_OK) {
            return TCL_ERROR;
        }
        if (changed) {
            int was = t->special;
            Relayout(t);
            if (was || t->special) {
                TuiScroll_Changed(w);
            }
            TuiApp_Redraw(w->app);
        }
        return TCL_OK;
    case DELETE:
        if (objc < 3) {
            return WrongArgs(interp, 2, objv, "tagName ?tagName ...?");
        }
        for (j = 2; j < objc; j++) {
            i = TagFind(t, Tcl_GetString(objv[j]));
            if (i < 0 || strcmp(t->tags[i]->name, "sel") == 0) {
                continue;
            }
            TuiBind_DeletePart(w, t->tags[i]->name);
            TagFree(t->tags[i]);
            memmove(t->tags + i, t->tags + i + 1, sizeof(Tag *) * (size_t)(t->nTags - i - 1));
            t->nTags--;
        }
        Relayout(t);
        TuiScroll_Changed(w);
        return TCL_OK;
    case LOWER:
    case RAISE:
        if (objc < 3 || objc > 4) {
            return WrongArgs(interp, 2, objv, k == RAISE ? "tagName ?aboveThis?" : "tagName ?belowThis?");
        }
        if (!(g = NeedTag(interp, t, objv[2]))) {
            return TCL_ERROR;
        }
        if (objc == 4 && !NeedTag(interp, t, objv[3])) {
            return TCL_ERROR;
        }
        i = TagFind(t, g->name);
        memmove(t->tags + i, t->tags + i + 1, sizeof(Tag *) * (size_t)(t->nTags - i - 1));
        t->nTags--;
        j = k == RAISE ? t->nTags : 0;
        if (objc == 4 && strcmp(g->name, Tcl_GetString(objv[3])) == 0) {
            j = i;
        } else if (objc == 4) {
            j = TagFind(t, Tcl_GetString(objv[3])) + (k == RAISE);
        }
        memmove(t->tags + j + 1, t->tags + j, sizeof(Tag *) * (size_t)(t->nTags - j));
        t->tags[j] = g;
        t->nTags++;
        TagsChanged(t);
        TuiApp_Redraw(w->app);
        return TCL_OK;
    case NAMES:
        if (objc > 3) {
            return WrongArgs(interp, 2, objv, "?index?");
        }
        if (objc == 3) {
            if (GetIndex(interp, w, objv[2], &a) != TCL_OK) {
                return TCL_ERROR;
            }
            Tcl_SetObjResult(interp, TagsAt(t, a));
            return TCL_OK;
        }
        l = Tcl_NewListObj(0, NULL);
        for (i = 0; i < t->nTags; i++) {
            Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj(t->tags[i]->name, -1));
        }
        Tcl_SetObjResult(interp, l);
        return TCL_OK;
    case NEXTRANGE:
    case PREVRANGE:
        if (objc < 4 || objc > 5) {
            return WrongArgs(interp, 2, objv, "tagName index1 ?index2?");
        }
        i = TagFind(t, Tcl_GetString(objv[2]));
        if (i < 0) {
            return TCL_OK;
        }
        b = k == NEXTRANGE ? Total(t) : 0;
        if (GetIndex(interp, w, objv[3], &a) != TCL_OK || (objc == 5 && GetIndex(interp, w, objv[4], &b) != TCL_OK)) {
            return TCL_ERROR;
        }
        g = t->tags[i];
        if (k == NEXTRANGE) {
            for (i = 0; i < g->n && g->r[2 * i] < a; i++) {
            }
            if (i == g->n || g->r[2 * i] >= b) {
                return TCL_OK;
            }
        } else {
            for (i = g->n - 1; i >= 0 && g->r[2 * i] >= a; i--) {
            }
            if (i < 0 || g->r[2 * i] < b) {
                return TCL_OK;
            }
        }
        l = Tcl_NewListObj(0, NULL);
        AppendRange(t, l, g->r[2 * i], g->r[2 * i + 1]);
        Tcl_SetObjResult(interp, l);
        return TCL_OK;
    case RANGES:
        if (objc != 3) {
            return WrongArgs(interp, 2, objv, "tagName");
        }
        i = TagFind(t, Tcl_GetString(objv[2]));
        l = Tcl_NewListObj(0, NULL);
        if (i >= 0) {
            for (j = 0; j < t->tags[i]->n; j++) {
                AppendRange(t, l, t->tags[i]->r[2 * j], t->tags[i]->r[2 * j + 1]);
            }
        }
        Tcl_SetObjResult(interp, l);
        return TCL_OK;
    }
    return TCL_OK;
}

static int EmbedApplied(Tcl_Interp *interp, void *cd)
{
    Embed *e = (Embed *)cd;
    int i;
    if (Tcl_GetIndexFromObj(interp, e->set.opts[E_ALIGN], alignNames, "align", 0, &i) != TCL_OK) {
        return TCL_ERROR;
    }
    e->failed = 0;
    return e->isWin ? SetWindow(interp, e, e->window) : TCL_OK;
}

static Embed *EmbedNew(Win *w, int isWin)
{
    Embed *e = (Embed *)ckalloc(sizeof *e);
    memset(e, 0, sizeof *e);
    e->text = w;
    e->isWin = isWin;
    e->set.specs = isWin ? windowSpecs : embedSpecs;
    e->set.rec = e;
    e->set.recSize = offsetof(Embed, off);
    e->set.state = &e->state;
    TuiSet_Init(NULL, &e->set);
    return e;
}

/* 指定された名前を、重ならないように"#番号"を付けて使う。 */
static char *EmbedName(Text *t, const char *base)
{
    char *s = ckalloc((unsigned)strlen(base) + 16);
    strcpy(s, base);
    while (EmbedFind(t, s, strlen(s)) >= 0) {
        sprintf(s, "%s#%d", base, ++t->imageCount);
    }
    return s;
}

static int EmbedCreate(Tcl_Interp *interp, Win *w, int isWin, int objc, Tcl_Obj *const objv[])
{
    Text *t = TEXT(w);
    Embed *e;
    const char *name;
    Tcl_Obj *res;
    int off, changed;

    if (GetIndex(interp, w, objv[2], &off) != TCL_OK) {
        return TCL_ERROR;
    }
    if (off >= Total(t)) {
        off = Total(t) - 1;
    }
    e = EmbedNew(w, isWin);
    if (objc == 4) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("value for \"%s\" missing", Tcl_GetString(objv[3])));
        goto fail;
    }
    if (objc > 3 && TuiSet_Configure(interp, &e->set, objc - 3, objv + 3, EmbedApplied, e, &changed) != TCL_OK) {
        goto fail;
    }
    if (isWin) {
        Insert(w, off, "\xEF\xBF\xBC", NULL, e);
        return TCL_OK;
    }
    name = Tcl_GetString(e->set.opts[E_NAME]);
    if (!*name) {
        name = e->image;
    }
    if (!*name) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj("Either a \"-name\" or a \"-image\" argument must be provided "
                                                  "to the \"image create\" subcommand",
                                                  -1));
        goto fail;
    }
    e->name = EmbedName(t, name);
    res = Tcl_NewStringObj(e->name, -1);
    Insert(w, off, "\xEF\xBF\xBC", NULL, e);
    Tcl_SetObjResult(interp, res);
    return TCL_OK;
fail:
    EmbedFree(e);
    return TCL_ERROR;
}

static int EmbedCmd(Tcl_Interp *interp, Win *w, int isWin, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"cget", "configure", "create", "names", NULL};

    enum { CGET, CONFIGURE, CREATE, NAMES };

    Text *t = TEXT(w);
    Tcl_Obj *l;
    Embed *e;
    int k, i, off, changed;

    if (objc < 2) {
        return WrongArgs(interp, 1, objv, "option ?arg ...?");
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, isWin ? "window option" : "option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    if (k == NAMES) {
        if (objc != 2) {
            return WrongArgs(interp, 2, objv, NULL);
        }
        l = Tcl_NewListObj(0, NULL);
        for (i = 0; i < t->nEmbeds; i++) {
            if (t->embeds[i]->isWin == isWin && *EmbedLabel(t->embeds[i])) {
                Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj(EmbedLabel(t->embeds[i]), -1));
            }
        }
        Tcl_SetObjResult(interp, l);
        return TCL_OK;
    }
    if (k == CGET ? objc != 4 : objc < 3) {
        return WrongArgs(interp, 2, objv, k == CGET ? "index option" : "index ?-option value ...?");
    }
    if (k == CREATE) {
        return EmbedCreate(interp, w, isWin, objc, objv);
    }
    if (GetIndex(interp, w, objv[2], &off) != TCL_OK) {
        return TCL_ERROR;
    }
    if (!(e = EmbedAt(t, off)) || e->isWin != isWin) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("no embedded %s at index \"%s\"", isWin ? "window" : "image",
                                               Tcl_GetString(objv[2])));
        return TCL_ERROR;
    }
    if (k == CGET) {
        return TuiSet_Cget(interp, &e->set, objv[3]);
    }
    if (TuiSet_Configure(interp, &e->set, objc - 3, objv + 3, EmbedApplied, e, &changed) != TCL_OK) {
        return TCL_ERROR;
    }
    if (changed) {
        t->epoch++;
        TuiScroll_Changed(w);
        TuiApp_Redraw(w->app);
    }
    return TCL_OK;
}

static int EditCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"canundo", "canredo", "modified", "redo", "reset", "separator", "undo", NULL};

    enum { CANUNDO, CANREDO, MODIFIED, REDO, RESET, SEPARATOR, UNDO };

    Text *t = TEXT(w);
    int k, v;
    if (objc < 2) {
        return WrongArgs(interp, 1, objv, "option ?arg ...?");
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "edit option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    if (objc > (k == MODIFIED ? 3 : 2)) {
        return WrongArgs(interp, 2, objv, k == MODIFIED ? "?boolean?" : NULL);
    }
    switch (k) {
    case CANUNDO:
        Tcl_SetObjResult(interp, Tcl_NewBooleanObj(t->undo && t->undos.n > 0));
        return TCL_OK;
    case CANREDO:
        Tcl_SetObjResult(interp, Tcl_NewBooleanObj(t->undo && t->redos.n > 0));
        return TCL_OK;
    case RESET:
        UndoClear(&t->undos);
        UndoClear(&t->redos);
        return TCL_OK;
    case SEPARATOR:
        if (t->undo) {
            UndoPush(&t->undos, U_SEP, 0, NULL);
        }
        return TCL_OK;
    case MODIFIED:
        if (objc == 2) {
            Tcl_SetObjResult(interp, Tcl_NewBooleanObj(t->dirty != 0));
            return TCL_OK;
        }
        if (Tcl_GetBooleanFromObj(interp, objv[2], &v) != TCL_OK) {
            return TCL_ERROR;
        }
        t->dirtyFixed = v;
        SetDirty(w, v);
        return TCL_OK;
    case UNDO:
    case REDO:
        if (!t->undo) {
            return TCL_OK;
        }
        if (!(k == UNDO ? Revert(w, &t->undos, &t->redos, 1) : Revert(w, &t->redos, &t->undos, 2))) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj(k == UNDO ? "nothing to undo" : "nothing to redo", -1));
            Tcl_SetErrorCode(interp, "TK", "TEXT", k == UNDO ? "NO_UNDO" : "NO_REDO", (char *)NULL);
            return TCL_ERROR;
        }
        return TCL_OK;
    }
    return TCL_OK;
}

static int CountCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const opts[] = {"-chars", "-displaychars", "-displayindices", "-displaylines", "-indices",
                                       "-lines", "-update",       "-xpixels",        "-ypixels",      NULL};

    enum { CHARS, DCHARS, DINDICES, DLINES, INDICES, LINES, UPDATE, XPIXELS, YPIXELS };

    Text *t = TEXT(w);
    Tcl_Obj *l;
    int a, b, i, k, n = 0, v, li, r, x1, x2;
    if (objc < 3) {
        return WrongArgs(interp, 1, objv, "?-option value ...? index1 index2");
    }
    if (GetIndex(interp, w, objv[objc - 2], &a) != TCL_OK || GetIndex(interp, w, objv[objc - 1], &b) != TCL_OK) {
        return TCL_ERROR;
    }
    l = Tcl_NewListObj(0, NULL);
    for (i = 1; i < objc - 2 || (i == 1 && objc == 3); i++) {
        k = INDICES;
        if (objc > 3 && Tcl_GetIndexFromObj(interp, objv[i], opts, "option", 0, &k) != TCL_OK) {
            Tcl_DecrRefCount(l);
            return TCL_ERROR;
        }
        if (k == UPDATE) {
            continue;
        }
        if (k == LINES) {
            v = (b >= Total(t) ? t->nLines : LineAt(t, b)) - (a >= Total(t) ? t->nLines : LineAt(t, a));
        } else if (k == YPIXELS) {
            v = (b >= Total(t) ? TotalHeight(w) : RowTop(w, b, NULL)) -
                (a >= Total(t) ? TotalHeight(w) : RowTop(w, a, NULL));
        } else if (k == DLINES) {
            v = (b >= Total(t) ? TotalRows(w) : RowNumber(w, b)) - (a >= Total(t) ? TotalRows(w) : RowNumber(w, a));
        } else if (k == XPIXELS) {
            Locate(w, a, &li, &r, &x1);
            Locate(w, b, &li, &r, &x2);
            v = x2 - x1;
        } else {
            v = b - a;
            if (k == CHARS || k == DCHARS) {
                v -= EmbedsBefore(t, b) - EmbedsBefore(t, a);
            }
        }
        if (k == XPIXELS) {
            v = TUI_PXX(v);
        } else if (k == YPIXELS) {
            v = TUI_PXY(v);
        }
        Tcl_ListObjAppendElement(NULL, l, Tcl_NewIntObj(v));
        n++;
    }
    if (n == 1) {
        Tcl_Obj *o;
        Tcl_ListObjIndex(NULL, l, 0, &o);
        Tcl_SetObjResult(interp, o);
        Tcl_DecrRefCount(l);
    } else {
        Tcl_SetObjResult(interp, l);
    }
    return TCL_OK;
}

typedef struct Dump {
    Tcl_Interp *interp;
    Win *w;
    Tcl_Obj *out, *cmd;
    int code;
} Dump;

static void DumpItem(Dump *d, const char *key, Tcl_Obj *value, int off)
{
    Tcl_Obj *v[3];
    int i;
    v[0] = Tcl_NewStringObj(key, -1);
    v[1] = value;
    v[2] = IndexObj(TEXT(d->w), off);
    if (!d->cmd) {
        for (i = 0; i < 3; i++) {
            Tcl_ListObjAppendElement(NULL, d->out, v[i]);
        }
    } else {
        Tcl_Obj *cmd = Tcl_DuplicateObj(d->cmd), *args = Tcl_NewListObj(3, v);
        Tcl_IncrRefCount(cmd);
        Tcl_AppendStringsToObj(cmd, " ", Tcl_GetString(args), (char *)NULL);
        if (d->code == TCL_OK) {
            d->code = Tcl_EvalObjEx(d->interp, cmd, TCL_EVAL_GLOBAL);
        }
        Tcl_DecrRefCount(args);
        Tcl_DecrRefCount(cmd);
    }
}

static int DumpCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const opts[] = {"-all", "-command", "-image", "-mark", "-tag", "-text", "-window", NULL};

    enum { ALL, COMMAND, IMAGE, MARK, TAG, TEXT_, WINDOW };

    Text *t = TEXT(w);
    Dump d;
    int i, k, what = 0, a, b, p, next;

    d.interp = interp;
    d.w = w;
    d.cmd = NULL;
    d.code = TCL_OK;
    for (i = 1; i < objc && Tcl_GetString(objv[i])[0] == '-'; i++) {
        if (Tcl_GetIndexFromObj(interp, objv[i], opts, "option", 0, &k) != TCL_OK) {
            return TCL_ERROR;
        }
        if (k == COMMAND) {
            if (++i < objc) {
                d.cmd = objv[i];
            }
        } else if (k == ALL) {
            what |= ~0;
        } else {
            what |= 1 << k;
        }
    }
    if (!what) {
        what = ~0;
    }
    if (i >= objc || i + 2 < objc) {
        return WrongArgs(interp, 1, objv, "?-all -image -text -mark -tag -window? ?-command script? index ?index2?");
    }
    if (GetRange(interp, w, objv[i], i + 1 < objc ? objv[i + 1] : NULL, &a, &b) != TCL_OK) {
        return TCL_ERROR;
    }
    d.out = Tcl_NewListObj(0, NULL);
    Tcl_IncrRefCount(d.out);
    for (p = a; p < b && p < Total(t) && d.code == TCL_OK && !(w->flags & WF_DEAD); p = next) {
        const Line *l = &t->lines[LineAt(t, p)];
        next = l->start + l->chars + 1;
        if (next > b) {
            next = b;
        }
        for (i = t->nTags - 1; i >= 0 && (what & 1 << TAG); i--) {
            int r = RangeAfter(t->tags[i], p - 1);
            if (p > 0 && r < t->tags[i]->n && t->tags[i]->r[2 * r + 1] == p) {
                DumpItem(&d, "tagoff", Tcl_NewStringObj(t->tags[i]->name, -1), p);
            }
        }
        for (i = 0; i < t->nTags && (what & 1 << TAG); i++) {
            int r = RangeAfter(t->tags[i], p);
            if (r < t->tags[i]->n && t->tags[i]->r[2 * r] == p) {
                DumpItem(&d, "tagon", Tcl_NewStringObj(t->tags[i]->name, -1), p);
            }
        }
        for (i = t->nMarks - 1; i >= 0; i--) {
            if (t->marks[i].off == p && (what & 1 << MARK)) {
                DumpItem(&d, "mark", Tcl_NewStringObj(t->marks[i].name, -1), p);
            }
            if (i < t->nMarks && t->marks[i].off > p && t->marks[i].off < next) {
                next = t->marks[i].off;
            }
        }
        for (i = 0; i < t->nTags; i++) {   /* 出力しない種類でも、本文はその位置で区切る */
            const Tag *g = t->tags[i];
            int r = RangeAfter(g, p);
            if (r >= g->n) {
                continue;
            }
            if (g->r[2 * r] > p && g->r[2 * r] < next) {
                next = g->r[2 * r];
            }
            if (g->r[2 * r + 1] < next) {
                next = g->r[2 * r + 1];
            }
        }
        i = EmbedsBefore(t, p);
        if (i < t->nEmbeds && t->embeds[i]->off == p) {
            next = p + 1;
            k = t->embeds[i]->isWin;
            if (what & 1 << (k ? WINDOW : IMAGE)) {
                DumpItem(&d, k ? "window" : "image", Tcl_NewStringObj(EmbedLabel(t->embeds[i]), -1), p);
            }
            continue;
        }
        if (i < t->nEmbeds && t->embeds[i]->off < next) {
            next = t->embeds[i]->off;
        }
        if (what & 1 << TEXT_) {
            DumpItem(&d, "text", GetChars(t, p, next), p);
        }
    }
    if (d.code == TCL_OK) {
        if (d.cmd) {
            Tcl_ResetResult(interp);
        } else {
            Tcl_SetObjResult(interp, d.out);
        }
    }
    Tcl_DecrRefCount(d.out);
    return d.code == TCL_ERROR ? TCL_ERROR : TCL_OK;
}

/* 埋め込んだものを除いた本文での位置と、offsetとの変換。 */
static int WithEmbeds(const Text *t, int at)
{
    int i;
    for (i = 0; i < t->nEmbeds && t->embeds[i]->off <= at; i++) {
        at++;
    }
    return at;
}

static int WithoutEmbeds(const Text *t, int off)
{
    return off - EmbedsBefore(t, off);
}

static int SearchCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const opts[] = {"--",      "-all",          "-backwards", "-count",      "-elide",
                                       "-exact",  "-forwards",     "-nocase",    "-nolinestop", "-overlap",
                                       "-regexp", "-strictlimits", NULL};

    enum { LAST, ALL, BACKWARDS, COUNT, ELIDE, EXACT, FORWARDS, NOCASE, NOLINESTOP, OVERLAP, REGEXP, STRICT };

    Text *t = TEXT(w);
    Tcl_Obj *countVar = NULL, *body, *found, *counts;
    Tcl_RegExp re;
    int i, k, flag[STRICT + 1] = {0}, start, stop = -1, total = Total(t), pass, n = 0, code = TCL_OK;
    int bestAt = -1, bestLen = 0, cflags;

    for (i = 1; i < objc && Tcl_GetString(objv[i])[0] == '-'; i++) {
        if (Tcl_GetIndexFromObj(interp, objv[i], opts, "switch", 0, &k) != TCL_OK) {
            return TCL_ERROR;
        }
        if (k == LAST) {
            i++;
            break;
        }
        if (k == COUNT) {
            if (++i >= objc) {
                Tcl_SetObjResult(interp, Tcl_NewStringObj("no value given for \"-count\" option", -1));
                return TCL_ERROR;
            }
            countVar = objv[i];
        }
        if (k == FORWARDS) {
            flag[BACKWARDS] = 0;
        }
        flag[k] = 1;
    }
    if (i + 2 > objc || i + 3 < objc) {
        return WrongArgs(interp, 1, objv, "?switches? pattern index ?stopIndex?");
    }
    if (GetIndex(interp, w, objv[i + 1], &start) != TCL_OK ||
        (i + 3 == objc && GetIndex(interp, w, objv[i + 2], &stop) != TCL_OK)) {
        return TCL_ERROR;
    }
    start = WithoutEmbeds(t, start);
    if (stop >= 0) {
        stop = WithoutEmbeds(t, stop);
    }
    total = WithoutEmbeds(t, total);
    cflags = flag[REGEXP] ? TCL_REG_ADVANCED | TCL_REG_NLANCH | (flag[NOLINESTOP] ? 0 : TCL_REG_NLSTOP) : TCL_REG_QUOTE;
    if (flag[NOCASE]) {
        cflags |= TCL_REG_NOCASE;
    }
    re = Tcl_GetRegExpFromObj(interp, objv[i], cflags);
    if (!re) {
        return TCL_ERROR;
    }
    if (!*Tcl_GetString(objv[i])) {
        return TCL_OK;
    }

    body = GetChars(t, 0, Total(t));
    found = Tcl_NewListObj(0, NULL);
    counts = Tcl_NewListObj(0, NULL);
    Tcl_IncrRefCount(body);
    Tcl_IncrRefCount(found);
    Tcl_IncrRefCount(counts);
    /* 終了位置が無ければ、端まで探した後に反対側から開始位置まで続ける。 */
    for (pass = 0; pass < (stop >= 0 ? 1 : 2); pass++) {
        int from, to, at, base = n;
        if (flag[BACKWARDS]) {
            from = pass ? start : stop >= 0 ? stop : 0;
            to = pass ? total : start;
        } else {
            from = pass ? 0 : start;
            to = pass ? start : stop >= 0 ? stop : total;
        }
        for (at = from; at < to;) {
            Tcl_RegExpInfo info;
            int ms, me;
            int r = Tcl_RegExpExecObj(interp, re, body, at, 1,
                                      at > 0 && CharAt(t, WithEmbeds(t, at - 1)) != '\n' ? TCL_REG_NOTBOL : 0);
            if (r < 0) {
                code = TCL_ERROR;
                goto done;
            }
            if (!r) {
                break;
            }
            Tcl_RegExpGetInfo(re, &info);
            ms = at + (int)info.matches[0].start;
            me = at + (int)info.matches[0].end;
            if (ms >= to) {
                break;
            }
            at = me > ms && !flag[OVERLAP] && !(flag[BACKWARDS] && !flag[ALL]) ? me : ms + 1;
            if (flag[STRICT] && stop >= 0 && (flag[BACKWARDS] ? me > start : me > stop)) {
                continue;
            }
            if (me > ms) {
                me = WithEmbeds(t, me - 1) + 1;
            }
            ms = WithEmbeds(t, ms);
            if (me < ms) {
                me = ms;
            }
            if (!flag[ALL]) {
                bestAt = ms;
                bestLen = me - ms;
                if (!flag[BACKWARDS]) {
                    break;
                }
                continue;
            }
            /* -backwardsでは、後ろにあるものから並べる。 */
            {
                Tcl_Obj *o = IndexObj(t, ms), *c = Tcl_NewIntObj(me - ms);
                Tcl_ListObjReplace(NULL, found, flag[BACKWARDS] ? base : n, 0, 1, &o);
                Tcl_ListObjReplace(NULL, counts, flag[BACKWARDS] ? base : n, 0, 1, &c);
            }
            n++;
        }
        if (bestAt >= 0) {
            break;
        }
    }
    if (flag[ALL] ? n > 0 : bestAt >= 0) {
        if (countVar &&
            !Tcl_ObjSetVar2(interp, countVar, NULL, flag[ALL] ? counts : Tcl_NewIntObj(bestLen), TCL_LEAVE_ERR_MSG)) {
            code = TCL_ERROR;
            goto done;
        }
        Tcl_SetObjResult(interp, flag[ALL] ? found : IndexObj(t, bestAt));
    } else {
        Tcl_ResetResult(interp);
    }
done:
    Tcl_DecrRefCount(body);
    Tcl_DecrRefCount(found);
    Tcl_DecrRefCount(counts);
    return code;
}

static int ViewCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[], int vertical)
{
    Text *t = TEXT(w);
    int pos, visible, total, v, off;
    const char *s = objc > 1 ? Tcl_GetString(objv[1]) : "";

    if (vertical && objc >= 2 && strncmp(s, "-pickplace", strlen(s) > 1 ? strlen(s) : 99) == 0 && objc == 3) {
        if (GetIndex(interp, w, objv[2], &off) != TCL_OK) {
            return TCL_ERROR;
        }
        See(w, off);
        return TCL_OK;
    }
    if (vertical && objc == 2) {
        if (GetIndex(interp, w, objv[1], &off) != TCL_OK) {
            return TCL_ERROR;
        }
        if (!(w->flags & WF_MAPPED)) {
            t->pending = off;
            t->pendingTop = 1;
        } else {
            ScrollTo(w, RowTop(w, off, NULL));
        }
        return TCL_OK;
    }
    visible = vertical ? Height(w) : Cols(w);
    total = vertical ? TotalHeight(w) : VisibleWidth(w);
    if (vertical) {
        pos = ViewTop(w);
        if (pos > total - visible) {
            pos = total > visible ? total - visible : 0;
        }
    } else {
        ClampLeft(w);
        pos = t->left;
    }
    if (objc == 1) {
        Tcl_SetObjResult(interp, TuiScroll_Fractions(pos, visible, total));
        return TCL_OK;
    }
    /* 画面上の1行・1桁を1ピクセルとみなす。 */
    if (objc == 4 && Tcl_GetString(objv[3])[0] == 'p' && strncmp(Tcl_GetString(objv[3]), "pix", 3) == 0) {
        if (Tcl_GetIntFromObj(interp, objv[2], &v) != TCL_OK) {
            return TCL_ERROR;
        }
        v = pos + TuiCell_Size(v, vertical ? PX_H : PX_W);
    } else if (TuiScroll_Parse(interp, objc, objv, pos, visible, total, &v) != TCL_OK) {
        return TCL_ERROR;
    }
    if (vertical) {
        ScrollTo(w, v);
    } else {
        t->left = v;
        ClampLeft(w);
        TuiScroll_Changed(w);
    }
    return TCL_OK;
}

static int Command(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"bbox", "compare",     "count",   "debug", "delete", "dlineinfo",
                                       "dump", "edit",        "get",     "image", "index",  "insert",
                                       "mark", "pendingsync", "replace", "scan",  "search", "see",
                                       "sync", "tag",         "window",  "xview", "yview",  NULL};

    enum {
        BBOX,
        COMPARE,
        COUNT,
        DEBUG,
        DELETE,
        DLINEINFO,
        DUMP,
        EDIT,
        GET,
        IMAGE,
        INDEX,
        INSERT,
        MARK,
        PENDINGSYNC,
        REPLACE,
        SCAN,
        SEARCH,
        SEE,
        SYNC,
        TAG,
        WINDOW,
        XVIEW,
        YVIEW
    };

    static const char *const ops[] = {"<", "<=", "==", ">=", ">", "!=", NULL};
    Text *t = TEXT(w);
    Tcl_Obj *l;
    int k, a, b, i, li, r, x, n;

    if (Tcl_GetIndexFromObj(interp, objv[0], subs, "option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    if (t->nWindows && w->app->layoutDirty) {
        switch (k) {
        /* 表示行を数える前に、埋め込んだウィンドウの要求サイズを最新にする。 */
        case BBOX:
        case COMPARE:
        case COUNT:
        case DLINEINFO:
        case INDEX:
        case SEE:
        case XVIEW:
        case YVIEW:
            TuiGeom_MeasureAll(w->app);
            WindowSizes(w);
        }
    }
    switch (k) {
    case BBOX:
    case DLINEINFO:
        if (objc != 2) {
            return WrongArgs(interp, 1, objv, "index");
        }
        if (GetIndex(interp, w, objv[1], &a) != TCL_OK) {
            return TCL_ERROR;
        }
        if (!(w->flags & WF_MAPPED) || a >= Total(t)) {
            return TCL_OK;
        }
        Locate(w, a, &li, &r, &x);
        if (!t->nRows) {
            return TCL_OK;
        }
        {
            Row row;
            const Embed *e = EmbedAt(t, a);
            int h = 1, ew = 0;
            n = RowTop(w, a, &row) - ViewTop(w);
            if (k == DLINEINFO) {
                h = row.h;
            } else if (e) {
                n += EmbedTop(e, &row, &ew, &h);
                x += e->padx;
            } else {
                n += row.base;
            }
            if (n + h <= 0 || n >= Height(w)) {
                return TCL_OK;
            }
            n += Inset(t) + t->pady;
            x += Inset(t) + t->padx - t->left;
            if (k == DLINEINFO) {
                Tcl_SetObjResult(interp, Tcl_ObjPrintf("%d %d %d %d %d", TUI_PXX(Inset(t) + t->padx + row.x - t->left),
                                                       TUI_PXY(n), TUI_PXX(row.width), TUI_PXY(row.h),
                                                       TUI_PXY(row.base) + tuiUnitH - 1 - tuiUnitH / 5));
            } else if (x >= Inset(t) + t->padx && x <= Inset(t) + t->padx + Cols(w)) {
                unsigned cp = CharAt(t, a);
                b = e ? ew : cp == '\n' ? 1 : CharWidth(t, a, cp, x - Inset(t) - t->padx + t->left - row.x);
                Tcl_SetObjResult(interp, Tcl_ObjPrintf("%d %d %d %d", TUI_PXX(x), TUI_PXY(n), TUI_PXX(b), TUI_PXY(h)));
            }
        }
        return TCL_OK;
    case COMPARE:
        if (objc != 4) {
            return WrongArgs(interp, 1, objv, "index1 op index2");
        }
        if (GetIndex(interp, w, objv[3], &b) != TCL_OK || GetIndex(interp, w, objv[1], &a) != TCL_OK) {
            return TCL_ERROR;
        }
        for (i = 0; ops[i] && strcmp(ops[i], Tcl_GetString(objv[2])) != 0; i++) {
        }
        if (!ops[i]) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad comparison operator \"%s\": must be <, <=, ==, >=, >, or !=",
                                                   Tcl_GetString(objv[2])));
            return TCL_ERROR;
        }
        Tcl_SetObjResult(interp, Tcl_NewBooleanObj(i == 0   ? a < b
                                                   : i == 1 ? a <= b
                                                   : i == 2 ? a == b
                                                   : i == 3 ? a >= b
                                                   : i == 4 ? a > b
                                                            : a != b));
        return TCL_OK;
    case COUNT:
        return CountCmd(interp, w, objc, objv);
    case DELETE:
        return DeleteCmd(interp, w, objc, objv);
    case DUMP:
        return DumpCmd(interp, w, objc, objv);
    case EDIT:
        return EditCmd(interp, w, objc, objv);
    case IMAGE:
        return EmbedCmd(interp, w, 0, objc, objv);
    case MARK:
        return MarkCmd(interp, w, objc, objv);
    case SEARCH:
        return SearchCmd(interp, w, objc, objv);
    case TAG:
        return TagCmd(interp, w, objc, objv);
    case WINDOW:
        return EmbedCmd(interp, w, 1, objc, objv);
    case XVIEW:
        return ViewCmd(interp, w, objc, objv, 0);
    case YVIEW:
        return ViewCmd(interp, w, objc, objv, 1);
    case GET:
        i = objc > 1 && strcmp(Tcl_GetString(objv[1]), "-displaychars") == 0 ? 2 : 1;
        if (i < objc && strcmp(Tcl_GetString(objv[i]), "--") == 0) {
            i++;
        }
        if (objc <= i) {
            return WrongArgs(interp, 1, objv, "?-displaychars? ?--? index1 ?index2 ...?");
        }
        if (objc - i <= 2) {
            if (GetRange(interp, w, objv[i], i + 1 < objc ? objv[i + 1] : NULL, &a, &b) != TCL_OK) {
                return TCL_ERROR;
            }
            Tcl_SetObjResult(interp, GetChars(t, a, b));
            return TCL_OK;
        }
        l = Tcl_NewListObj(0, NULL);
        for (; i < objc; i += 2) {
            if (GetRange(interp, w, objv[i], i + 1 < objc ? objv[i + 1] : NULL, &a, &b) != TCL_OK) {
                Tcl_DecrRefCount(l);
                return TCL_ERROR;
            }
            Tcl_ListObjAppendElement(NULL, l, GetChars(t, a, b));
        }
        Tcl_SetObjResult(interp, l);
        return TCL_OK;
    case INDEX:
        if (objc != 2) {
            return WrongArgs(interp, 1, objv, "index");
        }
        if (GetIndex(interp, w, objv[1], &a) != TCL_OK) {
            return TCL_ERROR;
        }
        Tcl_SetObjResult(interp, IndexObj(t, a));
        return TCL_OK;
    case INSERT:
        if (objc < 3) {
            return WrongArgs(interp, 1, objv, "index chars ?tagList chars tagList ...?");
        }
        if (GetIndex(interp, w, objv[1], &a) != TCL_OK || CheckTagLists(interp, objc - 2, objv + 2) != TCL_OK) {
            return TCL_ERROR;
        }
        if (!(w->state & ST_DISABLED)) {
            InsertList(w, a, objc - 2, objv + 2);
        }
        return TCL_OK;
    case REPLACE:
        if (objc < 4) {
            return WrongArgs(interp, 1, objv, "index1 index2 chars ?tagList chars tagList ...?");
        }
        if (GetIndex(interp, w, objv[1], &a) != TCL_OK || GetIndex(interp, w, objv[2], &b) != TCL_OK ||
            CheckTagLists(interp, objc - 3, objv + 3) != TCL_OK) {
            return TCL_ERROR;
        }
        if (a > b) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("index \"%s\" before \"%s\" in the text", Tcl_GetString(objv[2]),
                                                   Tcl_GetString(objv[1])));
            return TCL_ERROR;
        }
        if (w->state & ST_DISABLED) {
            return TCL_OK;
        }
        {
            /* 置き換えは1回の取り消しで元に戻せるようにする。続けて行った分は、Tkと同じくまとめる。 */
            int autosep = t->autosep, cur = t->marks[INSERT_MARK].off, before;
            int inside = cur > a && cur < b;
            if (autosep && t->lastEdit != U_REPLACE) {
                UndoPush(&t->undos, U_SEP, 0, NULL);
            }
            t->autosep = 0;
            Delete(w, a, b);
            if (a >= Total(t)) {
                a = Total(t) - 1;
            }
            before = Total(t);
            if (!(w->flags & WF_DEAD)) {
                InsertList(w, a, objc - 3, objv + 3);
            }
            /* 置き換えた範囲の中にあったカーソルは、先頭からの距離を保つ。 */
            if (inside && !(w->flags & WF_DEAD)) {
                t->marks[INSERT_MARK].off = a + (cur - a < Total(t) - before ? cur - a : Total(t) - before);
            }
            t->autosep = autosep;
            t->lastEdit = U_REPLACE;
        }
        return TCL_OK;
    case SEE:
        if (objc != 2) {
            return WrongArgs(interp, 1, objv, "index");
        }
        if (GetIndex(interp, w, objv[1], &a) != TCL_OK) {
            return TCL_ERROR;
        }
        See(w, a);
        return TCL_OK;
    case PENDINGSYNC:
        Tcl_SetObjResult(interp, Tcl_NewIntObj(0));
        return TCL_OK;
    case SYNC:
        if (objc == 3 && strcmp(Tcl_GetString(objv[1]), "-command") == 0) {
            return Tcl_EvalObjEx(interp, objv[2], TCL_EVAL_GLOBAL);
        }
        return TCL_OK;
    case SCAN:
    case DEBUG:
        if (objc == 1) {
            Tcl_SetObjResult(interp, Tcl_NewBooleanObj(0));
        }
        return TCL_OK;
    }
    return TCL_CONTINUE;
}

/* clang-format off */
const WidgetClass tuiTextClasses[] = {
    {"text", "Text", textSpecs, sizeof(Text), 0, Init, Configured, Measure, Display, Command,
     Destroy, NULL, Scrolled, Release, Event},
    {NULL, NULL, NULL, 0, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL}
};
/* clang-format on */
