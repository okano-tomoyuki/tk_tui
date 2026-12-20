/* entry.c -- entry / ttk::entry / ttk::combobox */
#include <stdlib.h>
#include <string.h>
#include "../tktui_int.h"

enum { KIND_ENTRY, KIND_COMBOBOX };

/* comboboxの右端に置く"[v]"の幅。 */
#define ARROW_WIDTH 3

typedef struct Entry {
    /* オプション */
    const char *textvar, *show, *validate, *vcmd, *invcmd, *xscroll, *values;
    int width, justify, attr, fg, bg, disabledFg, disabledBg, readonlyBg, selFg, selBg;
    /* 編集状態。位置は全て文字(コードポイント)単位。 */
    char *text;
    int cursor, left, selFrom, selTo, anchor;   /* 選択なしはselFrom == -1 */
    int validating;
    int follow;                                 /* 真ならカーソルが見える位置へ自動で動かす */
    double lastX[2];
    VarLink link;
} Entry;

#define OFF(f) ((int)offsetof(Entry, f))
#define END {NULL, NULL, NULL, NULL, OPT_STRING, -1}

static const OptSpec entrySpecs[] = {
    {"-background", "background", "Background", "default", OPT_COLOR, OFF(bg)},
    {"-bd", "-borderwidth", "", "", OPT_SYNONYM, -1},
    {"-bg", "-background", "", "", OPT_SYNONYM, -1},
    {"-borderwidth", "borderWidth", "BorderWidth", "1", OPT_PIXELS, -1},
    {"-cursor", "cursor", "Cursor", "", OPT_STRING, -1},
    {"-disabledbackground", "disabledBackground", "DisabledBackground", "default", OPT_COLOR, OFF(disabledBg)},
    {"-disabledforeground", "disabledForeground", "DisabledForeground", "default", OPT_COLOR, OFF(disabledFg)},
    {"-exportselection", "exportSelection", "ExportSelection", "1", OPT_BOOL, -1},
    {"-fg", "-foreground", "", "", OPT_SYNONYM, -1},
    {"-font", "font", "Font", "TkTextFont", OPT_FONT, OFF(attr)},
    {"-foreground", "foreground", "Foreground", "default", OPT_COLOR, OFF(fg)},
    {"-highlightbackground", "highlightBackground", "HighlightBackground", "default", OPT_COLOR, -1},
    {"-highlightcolor", "highlightColor", "HighlightColor", "default", OPT_COLOR, -1},
    {"-highlightthickness", "highlightThickness", "HighlightThickness", "0", OPT_PIXELS, -1},
    {"-insertbackground", "insertBackground", "Foreground", "default", OPT_COLOR, -1},
    {"-insertborderwidth", "insertBorderWidth", "BorderWidth", "0", OPT_PIXELS, -1},
    {"-insertofftime", "insertOffTime", "OffTime", "300", OPT_INT, -1},
    {"-insertontime", "insertOnTime", "OnTime", "600", OPT_INT, -1},
    {"-insertwidth", "insertWidth", "InsertWidth", "1", OPT_PIXELS, -1},
    {"-invalidcommand", "invalidCommand", "InvalidCommand", "", OPT_STRING, OFF(invcmd)},
    {"-invcmd", "-invalidcommand", "", "", OPT_SYNONYM, -1},
    {"-justify", "justify", "Justify", "left", OPT_JUSTIFY, OFF(justify)},
    {"-readonlybackground", "readonlyBackground", "ReadonlyBackground", "default", OPT_COLOR, OFF(readonlyBg)},
    {"-relief", "relief", "Relief", "sunken", OPT_RELIEF, -1},
    {"-selectbackground", "selectBackground", "Foreground", "default", OPT_COLOR, OFF(selBg)},
    {"-selectborderwidth", "selectBorderWidth", "BorderWidth", "0", OPT_PIXELS, -1},
    {"-selectforeground", "selectForeground", "Background", "default", OPT_COLOR, OFF(selFg)},
    {"-show", "show", "Show", "", OPT_STRING, OFF(show)},
    {"-state", "state", "State", "normal", OPT_STATE, -1},
    {"-takefocus", "takeFocus", "TakeFocus", "", OPT_STRING, -1},
    {"-textvariable", "textVariable", "Variable", "", OPT_STRING, OFF(textvar)},
    {"-validate", "validate", "Validate", "none", OPT_STRING, OFF(validate)},
    {"-validatecommand", "validateCommand", "ValidateCommand", "", OPT_STRING, OFF(vcmd)},
    {"-vcmd", "-validatecommand", "", "", OPT_SYNONYM, -1},
    {"-width", "width", "Width", "20", OPT_INT, OFF(width)},
    {"-xscrollcommand", "xScrollCommand", "ScrollCommand", "", OPT_STRING, OFF(xscroll)},
    END
};
#define TTK_ENTRY_OPTS \
    {"-background", "windowColor", "WindowColor", "default", OPT_COLOR, OFF(bg)}, \
    {"-class", "", "", "", OPT_STRING, -1}, \
    {"-cursor", "cursor", "Cursor", "", OPT_STRING, -1}, \
    {"-exportselection", "exportSelection", "ExportSelection", "1", OPT_BOOL, -1}, \
    {"-font", "font", "Font", "TkTextFont", OPT_FONT, OFF(attr)}, \
    {"-foreground", "textColor", "TextColor", "default", OPT_COLOR, OFF(fg)}, \
    {"-invalidcommand", "invalidCommand", "InvalidCommand", "", OPT_STRING, OFF(invcmd)}, \
    {"-justify", "justify", "Justify", "left", OPT_JUSTIFY, OFF(justify)}, \
    {"-show", "show", "Show", "", OPT_STRING, OFF(show)}, \
    {"-state", "state", "State", "normal", OPT_STATE, -1}, \
    {"-style", "style", "Style", "", OPT_STRING, -1}, \
    {"-takefocus", "takeFocus", "TakeFocus", "ttk::takefocus", OPT_STRING, -1}, \
    {"-textvariable", "textVariable", "Variable", "", OPT_STRING, OFF(textvar)}, \
    {"-validate", "validate", "Validate", "none", OPT_STRING, OFF(validate)}, \
    {"-validatecommand", "validateCommand", "ValidateCommand", "", OPT_STRING, OFF(vcmd)}, \
    {"-width", "width", "Width", "20", OPT_INT, OFF(width)}, \
    {"-xscrollcommand", "xScrollCommand", "ScrollCommand", "", OPT_STRING, OFF(xscroll)}

static const OptSpec ttkEntrySpecs[] = { TTK_ENTRY_OPTS, END };
static const OptSpec comboboxSpecs[] = {
    TTK_ENTRY_OPTS,
    {"-height", "height", "Height", "10", OPT_INT, -1},
    {"-postcommand", "postCommand", "PostCommand", "", OPT_STRING, -1},
    {"-values", "values", "Values", "", OPT_STRING, OFF(values)},
    END
};

/* 破棄後にスクリプトから参照されても安全なように、textが指しておく空文字列。 */
static char destroyedText[1];

static char *Dup(const char *s, size_t n)
{
    char *p = ckalloc(n + 1);
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}

static void Init(Win *w)
{
    Entry *e = (Entry *)w->rec;
    e->textvar = e->show = e->validate = e->vcmd = e->invcmd = e->xscroll = e->values = "";
    e->fg = e->bg = e->disabledFg = e->disabledBg = e->readonlyBg = TUI_DEFAULT_COLOR;
    e->selFg = e->selBg = TUI_DEFAULT_COLOR;
    e->text = Dup("", 0);
    e->selFrom = -1;
    e->follow = 1;
    e->lastX[0] = -1;
}

/* 文字を表示できる幅。 */
static int TextW(const Win *w)
{
    int n = w->w - (w->wc->kind == KIND_COMBOBOX ? ARROW_WIDTH : 0);
    return n > 0 ? n : 1;
}

static void Clamp(Entry *e)
{
    int n = TuiUtf_Count(e->text);
    if (e->cursor > n) e->cursor = n;
    if (e->left > n) e->left = n;
    if (e->anchor > n) e->anchor = n;
    if (e->selTo > n) e->selTo = n;
    if (e->selFrom >= e->selTo) e->selFrom = -1;
}

static void VarChanged(Win *w, const char *value)
{
    Entry *e = (Entry *)w->rec;
    if (!value) {
        Tcl_SetVar(w->app->interp, e->link.name, e->text, TCL_GLOBAL_ONLY);
        return;
    }
    if (strcmp(value, e->text) != 0) {
        char *copy = Dup(value, strlen(value));
        ckfree(e->text);
        e->text = copy;
        Clamp(e);
    }
    TuiScroll_Changed(w);
}

static int Configured(Tcl_Interp *interp, Win *w)
{
    static const char *const modes[] = {"all", "key", "focus", "focusin", "focusout", "none", NULL};
    Entry *e = (Entry *)w->rec;
    const char *v;
    int i;

    for (i = 0; modes[i] && strcmp(modes[i], e->validate) != 0; i++) {}
    if (!modes[i]) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf(
            "bad validate \"%s\": must be all, key, focus, focusin, focusout, or none", e->validate));
        return TCL_ERROR;
    }
    if (*e->values) {
        Tcl_Size n;
        const char **v2;
        if (Tcl_SplitList(interp, e->values, &n, &v2) != TCL_OK) return TCL_ERROR;
        Tcl_Free((char *)v2);
    }
    e->lastX[0] = -1;
    TuiScroll_Changed(w);
    TuiVar_Link(&e->link, w, e->textvar, VarChanged);
    if (*e->textvar) {
        v = Tcl_GetVar(interp, e->textvar, TCL_GLOBAL_ONLY);
        if (v) VarChanged(w, v);
        else return TuiVar_Set(&e->link, e->text);
    }
    return TCL_OK;
}

static void Measure(Win *w)
{
    Entry *e = (Entry *)w->rec;
    w->ownW = e->width > 0 ? e->width : TuiUtf_Width(e->text, (int)strlen(e->text)) + 1;
    if (w->wc->kind == KIND_COMBOBOX) w->ownW += ARROW_WIDTH;
    w->ownH = 1;
}

/* ---------------------------------------------------------------- 検証 */

static void AppendElement(Tcl_DString *ds, const char *s)
{
    int flags;
    Tcl_Size n = Tcl_ScanElement(s, &flags), old = Tcl_DStringLength(ds);
    Tcl_DStringSetLength(ds, old + n);
    n = Tcl_ConvertElement(s, Tcl_DStringValue(ds) + old, flags | TCL_DONT_USE_BRACES);
    Tcl_DStringSetLength(ds, old + n);
}

static void ExpandV(Win *w, Tcl_DString *ds, const char *s, int type, int index,
                    const char *change, const char *next, const char *why)
{
    Entry *e = (Entry *)w->rec;
    char num[24];
    Tcl_DStringInit(ds);
    while (*s) {
        const char *p = strchr(s, '%');
        if (!p || !p[1]) { Tcl_DStringAppend(ds, s, -1); return; }
        Tcl_DStringAppend(ds, s, (Tcl_Size)(p - s));
        switch (p[1]) {
        case 'd': sprintf(num, "%d", type); AppendElement(ds, num); break;
        case 'i': sprintf(num, "%d", index); AppendElement(ds, num); break;
        case 'P': AppendElement(ds, next); break;
        case 's': AppendElement(ds, e->text); break;
        case 'S': AppendElement(ds, change); break;
        case 'v': AppendElement(ds, e->validate); break;
        case 'V': AppendElement(ds, why); break;
        case 'W': AppendElement(ds, w->path); break;
        case '%': Tcl_DStringAppend(ds, "%", 1); break;
        default:  Tcl_DStringAppend(ds, p, 2); break;
        }
        s = p + 2;
    }
}

/* 変更を受け入れてよければ1。type: 1=挿入 0=削除 -1=フォーカス移動等。 */
static int Validate(Win *w, int type, int index, const char *change, const char *next, const char *why)
{
    Entry *e = (Entry *)w->rec;
    Tcl_Interp *interp = w->app->interp;
    Tcl_DString ds;
    Tcl_InterpState saved;
    int ok = 1, code;

    if (!*e->vcmd || e->validating) return 1;
    if (strcmp(e->validate, "all") != 0 && strcmp(e->validate, why) != 0
        && !(type < 0 && strcmp(e->validate, "focus") == 0 && strncmp(why, "focus", 5) == 0)) return 1;
    saved = Tcl_SaveInterpState(interp, TCL_OK);
    e->validating = 1;
    ExpandV(w, &ds, e->vcmd, type, index, change, next, why);
    code = Tcl_EvalEx(interp, Tcl_DStringValue(&ds), -1, TCL_EVAL_GLOBAL);
    Tcl_DStringFree(&ds);
    if (w->flags & WF_DEAD) goto done;
    if (code != TCL_OK || Tcl_GetBooleanFromObj(interp, Tcl_GetObjResult(interp), &ok) != TCL_OK) {
        /* Tkと同じく、検証コマンド自体の失敗では以後の検証を止めて変更を通す。 */
        TuiOpt_Override(w, "-validate", "none");
        Tcl_BackgroundException(interp, TCL_ERROR);
        ok = 1;
    } else if (!ok && *e->invcmd) {
        ExpandV(w, &ds, e->invcmd, type, index, change, next, why);
        code = Tcl_EvalEx(interp, Tcl_DStringValue(&ds), -1, TCL_EVAL_GLOBAL);
        Tcl_DStringFree(&ds);
        if (code != TCL_OK) Tcl_BackgroundException(interp, code);
    }
done:
    if (!(w->flags & WF_DEAD)) e->validating = 0;
    Tcl_RestoreInterpState(interp, saved);
    return ok && !(w->flags & WF_DEAD);
}

/* ---------------------------------------------------------------- 編集 */

/* [from, to)をinsで置き換える。 */
static int Replace(Win *w, int from, int to, const char *ins)
{
    Entry *e = (Entry *)w->rec;
    const char *a = TuiUtf_At(e->text, from), *b = TuiUtf_At(e->text, to);
    size_t la = (size_t)(a - e->text), li = strlen(ins), lb = strlen(b);
    int nIns = TuiUtf_Count(ins), ok;
    char *next, *change;

    if (w->state & (ST_DISABLED | ST_READONLY) || (w->flags & WF_DEAD)) return TCL_OK;
    if (from == to && !*ins) return TCL_OK;
    next = ckalloc(la + li + lb + 1);
    memcpy(next, e->text, la);
    memcpy(next + la, ins, li);
    memcpy(next + la + li, b, lb + 1);
    change = *ins ? Dup(ins, li) : Dup(a, (size_t)(b - a));
    ok = Validate(w, *ins ? 1 : 0, from, change, next, "key");
    ckfree(change);
    if (!ok) {
        ckfree(next);
        return TCL_OK;
    }
    ckfree(e->text);
    e->text = next;
#define SHIFT(p) ((p) = (p) >= to ? (p) + nIns - (to - from) : (p) > from ? from : (p))
    SHIFT(e->cursor);
    if (e->left > from) SHIFT(e->left);   /* 先頭への挿入で表示位置を動かさない */
    /* Tkと同じく、選択範囲が後ろへずれるときは起点も一緒にずらす。 */
    if (nIns && e->selFrom >= to) e->anchor += nIns - (to - from);
    else if (e->anchor > from) SHIFT(e->anchor);
    if (e->selFrom >= 0) {
        SHIFT(e->selFrom);
        if (e->selTo > from) SHIFT(e->selTo);
    }
#undef SHIFT
    Clamp(e);
    if (e->width <= 0) {
        Measure(w);
        TuiApp_Relayout(w->app);
    }
    e->follow = 1;
    TuiScroll_Changed(w);
    return TuiVar_Set(&e->link, e->text);
}

/* 検証もstateの確認もせずに内容を差し替える(comboboxのsetとcurrent)。 */
static int SetText(Win *w, const char *text)
{
    Entry *e = (Entry *)w->rec;
    char *copy = Dup(text, strlen(text));
    ckfree(e->text);
    e->text = copy;
    e->selFrom = -1;
    e->cursor = TuiUtf_Count(copy);
    e->follow = 1;
    Clamp(e);
    if (e->width <= 0) {
        Measure(w);
        TuiApp_Relayout(w->app);
    }
    TuiScroll_Changed(w);
    return TuiVar_Set(&e->link, e->text);
}

/* ---------------------------------------------------------------- 表示 */

static int CharWidth(const Entry *e, unsigned int cp)
{
    int w;
    if (*e->show) TuiUtf_Next(e->show, e->show + strlen(e->show), &cp);
    w = TuiUtf_CharWidth(cp);
    return w;
}

/* 文字from..toの表示幅。 */
static int Span(const Entry *e, int from, int to)
{
    const char *s = TuiUtf_At(e->text, from), *end = e->text + strlen(e->text);
    unsigned int cp;
    int w = 0;
    for (; from < to && s < end; from++) {
        s += TuiUtf_Next(s, end, &cp);
        w += CharWidth(e, cp);
    }
    return w;
}

/* 表示開始位置を調整し、描画開始桁を返す。 */
static int Scroll(const Win *w, Entry *e)
{
    int n = TuiUtf_Count(e->text), total = Span(e, 0, n), width = TextW(w);
    if (total < width) {
        e->left = 0;
        return e->justify == JUSTIFY_RIGHT ? width - total - 1
             : e->justify == JUSTIFY_CENTER ? (width - total) / 2 : 0;
    }
    if (e->follow) {
        if (e->cursor < e->left) e->left = e->cursor;
        while (e->left < e->cursor && Span(e, e->left, e->cursor) >= width) e->left++;
    }
    /* 末尾を削除した後などに、右側へ無駄な空きを残さない。 */
    while (e->left > 0 && Span(e, e->left - 1, n) < width) e->left--;
    return 0;
}

static int VisibleChars(const Win *w, const Entry *e)
{
    int n = TuiUtf_Count(e->text), last = e->left;
    while (last < n && Span(e, e->left, last + 1) <= TextW(w)) last++;
    return last - e->left;
}

static void Scrolled(Win *w)
{
    Entry *e = (Entry *)w->rec;
    Scroll(w, e);
    TuiScroll_Report(w, e->xscroll, e->left, VisibleChars(w, e), TuiUtf_Count(e->text), e->lastX);
}

static void Display(Win *w, Draw *d)
{
    Entry *e = (Entry *)w->rec;
    const char *s, *end = e->text + strlen(e->text);
    int fg = e->fg, bg = e->bg, attr = e->attr, x0 = Scroll(w, e), x = x0, y = w->h / 2, i, width = TextW(w);
    Draw td = *d;

    if (w->state & ST_DISABLED) {
        if (e->disabledFg >= 0) fg = e->disabledFg; else attr |= TUI_DIM;
        if (e->disabledBg >= 0) bg = e->disabledBg;
    } else if ((w->state & ST_READONLY) && e->readonlyBg >= 0) {
        bg = e->readonlyBg;
    }
    TuiDraw_Fill(d, 0, 0, w->w, w->h, fg, bg, 0);
    /* 背景色が無いと入力欄の範囲が分からないため、下線で示す。 */
    if (bg < 0) attr |= TUI_UNDERLINE;
    if (w->wc->kind == KIND_COMBOBOX) {
        TuiDraw_Text(d, width, y, "[v]", 3, fg, bg, w->state & ST_DISABLED ? TUI_DIM : 0);
        if (w->state & ST_READONLY) {   /* 編集できないときは全体をボタンのように見せる */
            attr &= ~TUI_UNDERLINE;
            if (w->state & ST_FOCUS) attr |= TUI_REVERSE;
        }
        if (td.x1 > d->ox + width) td.x1 = d->ox + width;
    }
    TuiDraw_Fill(&td, 0, y, width, 1, fg, bg, attr);
    s = TuiUtf_At(e->text, e->left);
    for (i = e->left; s < end && x < width; i++) {
        unsigned int cp;
        int f = fg, b = bg, a = attr;
        s += TuiUtf_Next(s, end, &cp);
        if (*e->show) TuiUtf_Next(e->show, e->show + strlen(e->show), &cp);
        if (e->selFrom >= 0 && i >= e->selFrom && i < e->selTo) {
            if (e->selFg >= 0 || e->selBg >= 0) {
                if (e->selFg >= 0) f = e->selFg;
                if (e->selBg >= 0) b = e->selBg;
            } else {
                a |= TUI_REVERSE;
            }
        }
        TuiDraw_Char(&td, x, y, cp, f, b, a);
        x += TuiUtf_CharWidth(cp);
    }
    if (w->app->focus == w && !(w->state & (ST_DISABLED | (w->wc->kind == KIND_COMBOBOX ? ST_READONLY : 0)))) {
        x = d->ox + x0 + Span(e, e->left, e->cursor);
        if (x >= td.x0 && x < td.x1 && d->oy + y >= d->y0 && d->oy + y < d->y1)
            TuiScreen_SetCursor(x, d->oy + y);
    }
}

/* ------------------------------------------------------------ コマンド */

static int GetIndex(Tcl_Interp *interp, Win *w, Tcl_Obj *obj, int *out)
{
    Entry *e = (Entry *)w->rec;
    const char *s = Tcl_GetString(obj);
    int n = TuiUtf_Count(e->text), v;

    if (strcmp(s, "end") == 0) *out = n;
    else if (strcmp(s, "insert") == 0) *out = e->cursor;
    else if (strcmp(s, "anchor") == 0) *out = e->anchor;
    else if (strcmp(s, "left") == 0) *out = e->left;
    else if (strcmp(s, "sel.first") == 0 || strcmp(s, "sel.last") == 0) {
        if (e->selFrom < 0) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("selection isn't in widget %s", w->path));
            return TCL_ERROR;
        }
        *out = s[4] == 'f' ? e->selFrom : e->selTo;
    } else if (*s == '@') {
        int x = atoi(s + 1) - Scroll(w, e), i = e->left;
        while (i < n && x >= Span(e, i, i + 1)) { x -= Span(e, i, i + 1); i++; }
        *out = i;
    } else if (Tcl_GetIntFromObj(NULL, obj, &v) == TCL_OK) {
        *out = v < 0 ? 0 : v > n ? n : v;
    } else {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad entry index \"%s\"", s));
        return TCL_ERROR;
    }
    return TCL_OK;
}

static void Select(Entry *e, int a, int b)
{
    e->selFrom = a < b ? a : b;
    e->selTo = a < b ? b : a;
    if (e->selFrom == e->selTo) e->selFrom = -1;
}

static int Selection(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"adjust", "clear", "from", "present", "range", "to", NULL};
    enum { ADJUST, CLEAR, FROM, PRESENT, RANGE, TO };
    Entry *e = (Entry *)w->rec;
    int k, a, b;

    if (objc < 2) {
        Tcl_WrongNumArgs(interp, 1, objv, "option ?index?");
        return TCL_ERROR;
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "selection option", 0, &k) != TCL_OK) return TCL_ERROR;
    if (objc != (k == RANGE ? 4 : k == CLEAR || k == PRESENT ? 2 : 3)) {
        Tcl_WrongNumArgs(interp, 2, objv, k == RANGE ? "start end" : k == CLEAR || k == PRESENT ? NULL : "index");
        return TCL_ERROR;
    }
    if (objc > 2 && GetIndex(interp, w, objv[2], &a) != TCL_OK) return TCL_ERROR;
    if (objc > 3 && GetIndex(interp, w, objv[3], &b) != TCL_OK) return TCL_ERROR;
    switch (k) {
    case PRESENT: Tcl_SetObjResult(interp, Tcl_NewIntObj(e->selFrom >= 0)); return TCL_OK;
    case CLEAR:   e->selFrom = -1; break;
    case FROM:    e->anchor = a; break;
    case TO:      Select(e, e->anchor, a); break;
    case RANGE:   if (a >= b) e->selFrom = -1; else Select(e, a, b); break;
    case ADJUST:
        /* 近い方の端を動かし、遠い方を起点にする。 */
        if (e->selFrom >= 0) {
            int sum = e->selFrom + e->selTo;
            if (a < sum / 2) e->anchor = e->selTo;
            else if (a > (sum + 1) / 2) e->anchor = e->selFrom;
        }
        Select(e, e->anchor, a);
        break;
    }
    TuiApp_Redraw(w->app);
    return TCL_OK;
}

static int XView(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    Entry *e = (Entry *)w->rec;
    int n = TuiUtf_Count(e->text), v;
    Scroll(w, e);
    if (objc == 1) {
        Tcl_SetObjResult(interp, TuiScroll_Fractions(e->left, VisibleChars(w, e), n));
        return TCL_OK;
    }
    if (objc == 2) {
        if (GetIndex(interp, w, objv[1], &v) != TCL_OK) return TCL_ERROR;
    } else if (TuiScroll_Parse(interp, objc, objv, e->left, VisibleChars(w, e), n, &v) != TCL_OK) {
        return TCL_ERROR;
    }
    e->left = v;
    e->follow = 0;   /* 次に編集かカーソル移動をするまで、この位置を保つ */
    TuiScroll_Changed(w);
    return TCL_OK;
}

/* comboboxのcurrent: 現在の値が-valuesの何番目か。引数があればその値を選ぶ。 */
static int Current(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    Entry *e = (Entry *)w->rec;
    Tcl_Size n;
    const char **v;
    int i, code = TCL_OK;
    if (objc > 2) {
        Tcl_WrongNumArgs(interp, 1, objv, "?newIndex?");
        return TCL_ERROR;
    }
    if (Tcl_SplitList(interp, e->values, &n, &v) != TCL_OK) return TCL_ERROR;
    if (objc == 1) {
        for (i = 0; i < (int)n && strcmp(v[i], e->text) != 0; i++) {}
        Tcl_SetObjResult(interp, Tcl_NewIntObj(i < (int)n ? i : -1));
    } else {
        if (strcmp(Tcl_GetString(objv[1]), "end") == 0) i = (int)n - 1;
        else code = Tcl_GetIntFromObj(interp, objv[1], &i);
        if (code == TCL_OK && (i < 0 || i >= (int)n)) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("Index %s out of range", Tcl_GetString(objv[1])));
            code = TCL_ERROR;
        }
        if (code == TCL_OK) code = SetText(w, v[i]);
    }
    Tcl_Free((char *)v);
    return code;
}

static int Command(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"current", "delete", "get", "icursor", "identify", "index",
                                       "insert", "instate", "selection", "set", "state", "validate",
                                       "xview", NULL};
    enum { CURRENT, DELETE, GET, ICURSOR, IDENTIFY, INDEX, INSERT, INSTATE, SELECTION, SET, STATE,
           VALIDATE, XVIEW };
    Entry *e = (Entry *)w->rec;
    int k, a, b;

    if (Tcl_GetIndexFromObj(interp, objv[0], subs, "option", 0, &k) != TCL_OK) return TCL_ERROR;
    if ((k == CURRENT || k == SET) && w->wc->kind != KIND_COMBOBOX) return TCL_CONTINUE;
    switch (k) {
    case CURRENT: return Current(interp, w, objc, objv);
    case SET:
        if (objc != 2) {
            Tcl_WrongNumArgs(interp, 1, objv, "value");
            return TCL_ERROR;
        }
        return SetText(w, Tcl_GetString(objv[1]));
    case IDENTIFY:
        if (strncmp(w->wc->cmdName, "ttk::", 5) != 0) return TCL_CONTINUE;
        if (objc != 3) {
            Tcl_WrongNumArgs(interp, 1, objv, "x y");
            return TCL_ERROR;
        }
        if (Tcl_GetIntFromObj(interp, objv[1], &a) != TCL_OK
            || Tcl_GetIntFromObj(interp, objv[2], &b) != TCL_OK) return TCL_ERROR;
        if (a >= 0 && b >= 0 && a < w->w && b < w->h)
            Tcl_SetObjResult(interp, Tcl_NewStringObj(a < TextW(w) ? "textarea" : "downarrow", -1));
        return TCL_OK;
    case GET:
        Tcl_SetObjResult(interp, Tcl_NewStringObj(e->text, -1));
        return TCL_OK;
    case DELETE:
        if (objc < 2 || objc > 3) {
            Tcl_WrongNumArgs(interp, 1, objv, "firstIndex ?lastIndex?");
            return TCL_ERROR;
        }
        if (GetIndex(interp, w, objv[1], &a) != TCL_OK) return TCL_ERROR;
        if (objc == 3) {
            if (GetIndex(interp, w, objv[2], &b) != TCL_OK) return TCL_ERROR;
        } else {
            b = a + 1;
            if (b > TuiUtf_Count(e->text)) b = a;
        }
        return a < b ? Replace(w, a, b, "") : TCL_OK;
    case INSERT:
        if (objc != 3) {
            Tcl_WrongNumArgs(interp, 1, objv, "index text");
            return TCL_ERROR;
        }
        if (GetIndex(interp, w, objv[1], &a) != TCL_OK) return TCL_ERROR;
        return Replace(w, a, a, Tcl_GetString(objv[2]));
    case ICURSOR:
    case INDEX:
        if (objc != 2) {
            Tcl_WrongNumArgs(interp, 1, objv, "index");
            return TCL_ERROR;
        }
        if (GetIndex(interp, w, objv[1], &a) != TCL_OK) return TCL_ERROR;
        if (k == INDEX) {
            Tcl_SetObjResult(interp, Tcl_NewIntObj(a));
        } else {
            e->cursor = a;
            e->follow = 1;
            TuiScroll_Changed(w);
        }
        return TCL_OK;
    case SELECTION: return Selection(interp, w, objc, objv);
    case XVIEW:     return XView(interp, w, objc, objv);
    case VALIDATE: {
        /* 設定に関わらず一度だけ強制的に検証する。 */
        Tcl_Obj *keep = Tcl_NewStringObj(e->validate, -1);
        Tcl_IncrRefCount(keep);
        TuiOpt_Override(w, "-validate", "all");
        a = Validate(w, -1, -1, "", e->text, "forced");
        if (!(w->flags & WF_DEAD) && strcmp(e->validate, "all") == 0)
            TuiOpt_Override(w, "-validate", Tcl_GetString(keep));
        Tcl_DecrRefCount(keep);
        Tcl_SetObjResult(interp, Tcl_NewBooleanObj(a));
        return TCL_OK;
    }
    case STATE:
    case INSTATE:
        if (strncmp(w->wc->cmdName, "ttk::", 5) == 0) return TuiState_Command(interp, w, objc, objv);
        return TCL_CONTINUE;
    }
    return TCL_CONTINUE;
}

static void Focused(Win *w, int in)
{
    Entry *e = (Entry *)w->rec;
    Validate(w, -1, -1, "", e->text, in ? "focusin" : "focusout");
}

static void Destroy(Win *w)
{
    Entry *e = (Entry *)w->rec;
    TuiVar_Unlink(&e->link);
    ckfree(e->text);
    e->text = destroyedText;
}

#define CLASS(cmd, cls, specs, kind) \
    {cmd, cls, specs, sizeof(Entry), kind, Init, Configured, Measure, Display, Command, Destroy, Focused, \
     Scrolled, NULL, NULL}

const WidgetClass tuiEntryClasses[] = {
    CLASS("entry", "Entry", entrySpecs, KIND_ENTRY),
    CLASS("ttk::entry", "TEntry", ttkEntrySpecs, KIND_ENTRY),
    CLASS("ttk::combobox", "TCombobox", comboboxSpecs, KIND_COMBOBOX),
    {NULL, NULL, NULL, 0, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL}
};
