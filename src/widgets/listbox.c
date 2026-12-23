/* listbox.c -- listbox */
#include <stdio.h>
#include <string.h>
#include "../tuitk_int.h"

typedef struct Item {
    int selected, fg, bg, selFg, selBg;
} Item;

typedef struct Listbox {
    const char *listvar, *selectmode, *yscroll, *xscroll, *activestyle;
    int width, height, bd, relief, fg, bg, disabledFg, selFg, selBg, attr, justify;
    /* 以下はオプション以外の状態 */
    Tcl_Obj *list;        /* 項目の文字列 */
    Item *items;          /* listと同じ長さの付加情報 */
    int count, cap;
    int top, left, active, anchor, maxWidth;
    double lastY[2], lastX[2];
    VarLink link;
} Listbox;

#define OFF(f) ((int)offsetof(Listbox, f))

/* clang-format off */
static const OptSpec specs[] = {
    {"-activestyle", "activeStyle", "ActiveStyle", "underline", OPT_STRING, OFF(activestyle)},
    {"-background", "background", "Background", "default", OPT_COLOR, OFF(bg)},
    {"-bd", "-borderwidth", "", "", OPT_SYNONYM, -1},
    {"-bg", "-background", "", "", OPT_SYNONYM, -1},
    {"-borderwidth", "borderWidth", "BorderWidth", "1", OPT_PIXELS, OFF(bd)},
    {"-cursor", "cursor", "Cursor", "", OPT_STRING, -1},
    {"-disabledforeground", "disabledForeground", "DisabledForeground", "default", OPT_COLOR, OFF(disabledFg)},
    {"-exportselection", "exportSelection", "ExportSelection", "1", OPT_BOOL, -1},
    {"-fg", "-foreground", "", "", OPT_SYNONYM, -1},
    {"-font", "font", "Font", "TkDefaultFont", OPT_FONT, OFF(attr)},
    {"-foreground", "foreground", "Foreground", "default", OPT_COLOR, OFF(fg)},
    {"-height", "height", "Height", "10", OPT_INT, OFF(height)},
    {"-highlightbackground", "highlightBackground", "HighlightBackground", "default", OPT_COLOR, -1},
    {"-highlightcolor", "highlightColor", "HighlightColor", "default", OPT_COLOR, -1},
    {"-highlightthickness", "highlightThickness", "HighlightThickness", "0", OPT_PIXELS, -1},
    {"-justify", "justify", "Justify", "left", OPT_JUSTIFY, OFF(justify)},
    {"-listvariable", "listVariable", "Variable", "", OPT_STRING, OFF(listvar)},
    {"-relief", "relief", "Relief", "sunken", OPT_RELIEF, OFF(relief)},
    {"-selectbackground", "selectBackground", "Foreground", "default", OPT_COLOR, OFF(selBg)},
    {"-selectborderwidth", "selectBorderWidth", "BorderWidth", "0", OPT_PIXELS, -1},
    {"-selectforeground", "selectForeground", "Background", "default", OPT_COLOR, OFF(selFg)},
    {"-selectmode", "selectMode", "SelectMode", "browse", OPT_STRING, OFF(selectmode)},
    {"-setgrid", "setGrid", "SetGrid", "0", OPT_BOOL, -1},
    {"-state", "state", "State", "normal", OPT_STATE, STATES_NORMAL},
    {"-takefocus", "takeFocus", "TakeFocus", "", OPT_STRING, -1},
    {"-width", "width", "Width", "20", OPT_INT, OFF(width)},
    {"-xscrollcommand", "xScrollCommand", "ScrollCommand", "", OPT_STRING, OFF(xscroll)},
    {"-yscrollcommand", "yScrollCommand", "ScrollCommand", "", OPT_STRING, OFF(yscroll)},
    {NULL, NULL, NULL, NULL, OPT_STRING, -1}
};
/* clang-format on */

static const char *Text(const Listbox *l, int i, int *len)
{
    Tcl_Obj *o = NULL;
    const char *s;
    Tcl_ListObjIndex(NULL, l->list, i, &o);
    s = o ? Tcl_GetString(o) : "";
    if (len) {
        *len = (int)strlen(s);
    }
    return s;
}

static int Inset(const Listbox *l)
{
    return l->bd > 0 && l->relief != RELIEF_FLAT;
}

static int Rows(const Win *w, const Listbox *l)
{
    int n = w->h - 2 * Inset(l);
    return n > 0 ? n : 1;
}

static int Cols(const Win *w, const Listbox *l)
{
    int n = w->w - 2 * Inset(l);
    return n > 0 ? n : 1;
}

static void Clamp(Win *w)
{
    Listbox *l = (Listbox *)w->rec;
    int max = l->count - Rows(w, l);
    if (l->top > max) {
        l->top = max;
    }
    if (l->top < 0) {
        l->top = 0;
    }
    max = l->maxWidth - Cols(w, l);
    if (l->left > max) {
        l->left = max;
    }
    if (l->left < 0) {
        l->left = 0;
    }
    if (l->active >= l->count) {
        l->active = l->count - 1;
    }
    if (l->active < 0) {
        l->active = 0;
    }
}

static void Init(Win *w)
{
    Listbox *l = (Listbox *)w->rec;
    l->listvar = l->selectmode = l->yscroll = l->xscroll = l->activestyle = "";
    l->list = Tcl_NewListObj(0, NULL);
    Tcl_IncrRefCount(l->list);
    l->lastX[0] = l->lastY[0] = -1;
}

static void Measure(Win *w)
{
    Listbox *l = (Listbox *)w->rec;
    int i, len, n;
    l->maxWidth = 0;
    for (i = 0; i < l->count; i++) {
        const char *s = Text(l, i, &len);
        n = TuiUtf_Width(s, len);
        if (n > l->maxWidth) {
            l->maxWidth = n;
        }
    }
    w->ownW = (l->width > 0 ? l->width : l->maxWidth > 0 ? l->maxWidth : 1) + 2 * Inset(l);
    w->ownH = (l->height > 0 ? l->height : l->count > 0 ? l->count : 1) + 2 * Inset(l);
}

/* 項目が変わった後の共通処理。 */
static void Changed(Win *w)
{
    int ow = w->ownW, oh = w->ownH;
    Measure(w);
    Clamp(w);
    if (ow != w->ownW || oh != w->ownH) {
        TuiApp_Relayout(w->app);
    }
    TuiScroll_Changed(w);
}

/* items配列の[at, at+del)をins個の新しい項目で置き換える。 */
static void SpliceItems(Listbox *l, int at, int del, int ins)
{
    static const Item blank = {0, TUI_DEFAULT_COLOR, TUI_DEFAULT_COLOR, TUI_DEFAULT_COLOR, TUI_DEFAULT_COLOR};
    int n = l->count - del + ins, i;
    if (n > l->cap) {
        l->cap = n * 2;
        l->items = (Item *)ckrealloc((char *)l->items, sizeof(Item) * (size_t)l->cap);
    }
    if (l->count > at + del) {
        memmove(l->items + at + ins, l->items + at + del, sizeof(Item) * (size_t)(l->count - at - del));
    }
    for (i = 0; i < ins; i++) {
        l->items[at + i] = blank;
    }
    l->count = n;
}

static void SetList(Win *w, Tcl_Obj *list)
{
    Listbox *l = (Listbox *)w->rec;
    Tcl_Size n;
    Tcl_ListObjLength(NULL, list, &n);
    Tcl_IncrRefCount(list);
    Tcl_DecrRefCount(l->list);
    l->list = list;
    /* 残る位置の選択状態は保つ。 */
    if ((int)n < l->count) {
        SpliceItems(l, (int)n, l->count - (int)n, 0);
    } else {
        SpliceItems(l, l->count, 0, (int)n - l->count);
    }
    Changed(w);
}

static void StoreVar(Listbox *l)
{
    if (l->link.name) {
        Tcl_SetVar2Ex(l->link.w->app->interp, l->link.name, NULL, l->list, TCL_GLOBAL_ONLY);
    }
}

static void VarChanged(Win *w, const char *value)
{
    Listbox *l = (Listbox *)w->rec;
    Tcl_Obj *o;
    Tcl_Size n;
    if (!value) {
        StoreVar(l);
        return;
    }
    o = Tcl_GetVar2Ex(w->app->interp, l->link.name, NULL, TCL_GLOBAL_ONLY);
    if (!o || o == l->list) {
        return;
    }
    /* リストとして読めない値は受け付けず、元の内容に戻す。 */
    if (Tcl_ListObjLength(NULL, o, &n) != TCL_OK) {
        StoreVar(l);
        return;
    }
    SetList(w, o);
}

static int Configured(Tcl_Interp *interp, Win *w)
{
    Listbox *l = (Listbox *)w->rec;
    Tcl_Obj *o;
    Tcl_Size n;
    if (*l->listvar) {
        o = Tcl_GetVar2Ex(interp, l->listvar, NULL, TCL_GLOBAL_ONLY);
        if (o && Tcl_ListObjLength(interp, o, &n) != TCL_OK) {
            return TCL_ERROR;
        }
    }
    TuiVar_Link(&l->link, w, l->listvar, VarChanged);
    if (*l->listvar) {
        o = Tcl_GetVar2Ex(interp, l->listvar, NULL, TCL_GLOBAL_ONLY);
        if (o) {
            if (o != l->list) {
                SetList(w, o);
            }
        } else {
            StoreVar(l);
        }
    }
    l->lastX[0] = l->lastY[0] = -1;
    TuiScroll_Changed(w);
    return TCL_OK;
}

static void Display(Win *w, Draw *d)
{
    Listbox *l = (Listbox *)w->rec;
    int in = Inset(l), rows = Rows(w, l), cols = Cols(w, l), r;
    Draw cd = *d;

    TuiDraw_Fill(d, 0, 0, w->w, w->h, l->fg, l->bg, 0);
    if (in) {
        TuiDraw_Box(d, 0, 0, w->w, w->h, l->relief, l->fg, l->bg, w->state & ST_FOCUS ? TUI_BOLD : 0);
    }
    if (cd.x0 < d->ox + in) {
        cd.x0 = d->ox + in;
    }
    if (cd.x1 > d->ox + w->w - in) {
        cd.x1 = d->ox + w->w - in;
    }
    if (cd.y1 > d->oy + w->h - in) {
        cd.y1 = d->oy + w->h - in;
    }
    for (r = 0; r < rows && l->top + r < l->count; r++) {
        int i = l->top + r, len, x;
        const Item *it = &l->items[i];
        const char *s = Text(l, i, &len);
        int tw = TuiUtf_Width(s, len), attr = l->attr;
        int fg = it->fg >= 0 ? it->fg : l->fg, bg = it->bg >= 0 ? it->bg : l->bg;
        if (w->state & ST_DISABLED) {
            if (l->disabledFg >= 0) {
                fg = l->disabledFg;
            } else {
                attr |= TUI_DIM;
            }
        } else if (it->selected) {
            int sf = it->selFg >= 0 ? it->selFg : l->selFg, sb = it->selBg >= 0 ? it->selBg : l->selBg;
            if (sf >= 0) {
                fg = sf;
            }
            if (sb >= 0) {
                bg = sb;
            }
            if (sf < 0 && sb < 0) {
                attr |= TUI_REVERSE;
            }
        }
        TuiDraw_Fill(&cd, in, in + r, cols, 1, fg, bg, attr & ~TUI_UNDERLINE);
        x = in - l->left;
        if (tw < cols) {
            x += l->justify == JUSTIFY_RIGHT ? cols - tw : l->justify == JUSTIFY_CENTER ? (cols - tw) / 2 : 0;
        }
        if (i == l->active && (w->state & ST_FOCUS) && strcmp(l->activestyle, "none") != 0) {
            attr |= TUI_UNDERLINE;
            if (!len) {
                TuiDraw_Char(&cd, in, in + r, ' ', fg, bg, attr);
            }
            TuiScreen_SetCursor(-1, -1);
        }
        TuiDraw_Text(&cd, x, in + r, s, len, fg, bg, attr);
    }
}

static void Scrolled(Win *w)
{
    Listbox *l = (Listbox *)w->rec;
    Clamp(w);
    TuiScroll_Report(w, l->yscroll, l->top, Rows(w, l), l->count, l->lastY);
    if (!(w->flags & WF_DEAD)) {
        TuiScroll_Report(w, l->xscroll, l->left, Cols(w, l), l->maxWidth, l->lastX);
    }
}

/* ------------------------------------------------------------ コマンド */

/* endIsCountが真なら、"end"を最後の項目の次とみなす(insertとindexで使う)。 */
static int GetIndex(Tcl_Interp *interp, Win *w, Tcl_Obj *obj, int endIsCount, int *out)
{
    Listbox *l = (Listbox *)w->rec;
    const char *s = Tcl_GetString(obj);
    int x, y, v;
    if (strcmp(s, "active") == 0) {
        *out = l->active;
    } else if (strcmp(s, "anchor") == 0) {
        *out = l->anchor;
    } else if (strcmp(s, "end") == 0) {
        *out = endIsCount ? l->count : l->count - 1;
    } else if (*s == '@' && sscanf(s + 1, "%d,%d", &x, &y) == 2) {
        v = l->top + TuiCell_At(y, 1) - Inset(l);
        if (v >= l->top + Rows(w, l)) {
            v = l->top + Rows(w, l) - 1;
        }
        if (v < l->top) {
            v = l->top;
        }
        *out = v >= l->count ? l->count - 1 : v;
    } else if (Tcl_GetIntFromObj(NULL, obj, out) != TCL_OK) {
        Tcl_SetObjResult(interp,
                         Tcl_ObjPrintf("bad listbox index \"%s\": must be active, anchor, end, @x,y, or a number", s));
        return TCL_ERROR;
    }
    return TCL_OK;
}

static void See(Win *w, int i)
{
    Listbox *l = (Listbox *)w->rec;
    int rows = Rows(w, l);
    if (i >= l->count) {
        i = l->count - 1;
    }
    if (i < 0) {
        i = 0;
    }
    if (i >= l->top && i < l->top + rows) {
        return;
    }
    /* 少し外れただけなら端に寄せ、遠ければ中央に置く。 */
    if (i < l->top) {
        l->top = l->top - i <= rows / 3 ? i : i - (rows - 1) / 2;
    } else {
        l->top = i - (l->top + rows - 1) <= rows / 3 ? i - rows + 1 : i - (rows - 1) / 2;
    }
    Clamp(w);
    TuiScroll_Changed(w);
}

static int Replace(Tcl_Interp *interp, Win *w, int at, int del, int ins, Tcl_Obj *const objv[])
{
    Listbox *l = (Listbox *)w->rec;
    Tcl_Obj *copy = Tcl_DuplicateObj(l->list);
    int want = at;
    if (at > l->count) {
        at = l->count;
    }
    if (Tcl_ListObjReplace(interp, copy, at, del, ins, objv) != TCL_OK) {
        Tcl_DecrRefCount(copy);
        return TCL_ERROR;
    }
    Tcl_IncrRefCount(copy);
    Tcl_DecrRefCount(l->list);
    l->list = copy;
    SpliceItems(l, at, del, ins);
    at = want;   /* Tkは、末尾を超える指定を丸める前の値で比べる */
    /* 挿入位置にある項目は後ろへずれる。削除された範囲を指していたものは先頭に寄せる。 */
    if (ins) {
        if (at <= l->anchor) {
            l->anchor += ins;
        }
        if (at <= l->active) {
            l->active += ins;
        }
        if (at < l->top) {
            l->top += ins;
        }
    } else {
        int *p[3], i;
        p[0] = &l->anchor;
        p[1] = &l->active;
        p[2] = &l->top;
        for (i = 0; i < 3; i++) {
            *p[i] = *p[i] >= at + del ? *p[i] - del : *p[i] > at ? at : *p[i];
        }
    }
    Changed(w);
    StoreVar(l);
    return TCL_OK;
}

static int Selection(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"anchor", "clear", "includes", "set", NULL};

    enum { ANCHOR, CLEAR, INCLUDES, SET };

    Listbox *l = (Listbox *)w->rec;
    int k, a, b;
    if (objc < 3 || objc > 4) {
        TuiGet_Usage(interp, 1, objv, "option index ?index?");
        return TCL_ERROR;
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "option", 0, &k) != TCL_OK ||
        GetIndex(interp, w, objv[2], 0, &a) != TCL_OK) {
        return TCL_ERROR;
    }
    b = a;
    if (objc == 4 && GetIndex(interp, w, objv[3], 0, &b) != TCL_OK) {
        return TCL_ERROR;
    }
    if (k == INCLUDES) {
        Tcl_SetObjResult(interp, Tcl_NewBooleanObj(a >= 0 && a < l->count && l->items[a].selected));
        return TCL_OK;
    }
    if (w->state & ST_DISABLED) {
        return TCL_OK;
    }
    if (k == ANCHOR) {
        l->anchor = a < 0 ? 0 : a >= l->count ? (l->count ? l->count - 1 : 0) : a;
        return TCL_OK;
    }
    if (a > b) {
        int t = a;
        a = b;
        b = t;
    }
    for (a = a < 0 ? 0 : a; a <= b && a < l->count; a++) {
        l->items[a].selected = k == SET;
    }
    TuiApp_Redraw(w->app);
    return TCL_OK;
}

static int ItemConfigure(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[], int cget)
{
    static const char *const opts[] = {"-background",       "-bg", "-fg", "-foreground", "-selectbackground",
                                       "-selectforeground", NULL};
    Listbox *l = (Listbox *)w->rec;
    int i, k, n, color;
    if (objc < 3 || (cget && objc != 3)) {
        TuiGet_Usage(interp, 1, objv, cget ? "index option" : "index ?-option value ...?");
        return TCL_ERROR;
    }
    if (GetIndex(interp, w, objv[1], 0, &i) != TCL_OK) {
        return TCL_ERROR;
    }
    if (i < 0 || i >= l->count) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("item number \"%s\" out of range", Tcl_GetString(objv[1])));
        return TCL_ERROR;
    }
    for (n = 2; n < objc; n += 2) {
        int *p;
        if (Tcl_GetIndexFromObj(interp, objv[n], opts, "option", 0, &k) != TCL_OK) {
            return TCL_ERROR;
        }
        p = k < 2 ? &l->items[i].bg : k < 4 ? &l->items[i].fg : k == 4 ? &l->items[i].selBg : &l->items[i].selFg;
        if (objc == 3) {
            Tcl_SetObjResult(interp, *p < 0 ? Tcl_NewObj() : Tcl_ObjPrintf("#%06x", (unsigned)*p));
            return TCL_OK;
        }
        if (n + 1 >= objc) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("value for \"%s\" missing", Tcl_GetString(objv[n])));
            return TCL_ERROR;
        }
        if (TuiGet_Color(interp, Tcl_GetString(objv[n + 1]), &color) != TCL_OK) {
            return TCL_ERROR;
        }
        *p = color;
    }
    TuiApp_Redraw(w->app);
    return TCL_OK;
}

static int View(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[], int vertical)
{
    Listbox *l = (Listbox *)w->rec;
    int *pos = vertical ? &l->top : &l->left;
    int visible = vertical ? Rows(w, l) : Cols(w, l), total = vertical ? l->count : l->maxWidth, v;
    Clamp(w);
    if (objc == 1) {
        Tcl_SetObjResult(interp, TuiScroll_Fractions(*pos, visible, total));
        return TCL_OK;
    }
    if (objc == 2) {
        if (vertical ? GetIndex(interp, w, objv[1], 0, &v) != TCL_OK
                     : Tcl_GetIntFromObj(interp, objv[1], &v) != TCL_OK) {
            return TCL_ERROR;
        }
    } else if (TuiScroll_Parse(interp, objc, objv, *pos, visible, total, &v) != TCL_OK) {
        return TCL_ERROR;
    }
    *pos = v;
    Clamp(w);
    TuiScroll_Changed(w);
    return TCL_OK;
}

static int Command(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"activate", "bbox",     "curselection",  "delete",  "get", "index",
                                       "insert",   "itemcget", "itemconfigure", "nearest", "see", "selection",
                                       "size",     "xview",    "yview",         NULL};

    enum {
        ACTIVATE,
        BBOX,
        CURSELECTION,
        DELETE,
        GET,
        INDEX,
        INSERT,
        ITEMCGET,
        ITEMCONFIGURE,
        NEAREST,
        SEE,
        SELECTION,
        SIZE,
        XVIEW,
        YVIEW
    };

    static const struct {
        int min, max;
        const char *usage;
    } args[] = {{2, 2, "index"},
                {2, 2, "index"},
                {1, 1, NULL},
                {2, 3, "firstIndex ?lastIndex?"},
                {2, 3, "firstIndex ?lastIndex?"},
                {2, 2, "index"},
                {2, 1 << 30, "index ?element ...?"},
                {1, 1 << 30, NULL},
                {1, 1 << 30, NULL},
                {2, 2, "y"},
                {2, 2, "index"},
                {1, 1 << 30, NULL},
                {1, 1, NULL},
                {1, 1 << 30, NULL},
                {1, 1 << 30, NULL}};

    Listbox *l = (Listbox *)w->rec;
    Tcl_Obj *res;
    int k, a = 0, b = 0, i, len;

    if (Tcl_GetIndexFromObj(interp, objv[0], subs, "option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    if (objc < args[k].min || objc > args[k].max) {
        TuiGet_Usage(interp, 1, objv, args[k].usage);
        return TCL_ERROR;
    }
    switch (k) {
    case SELECTION:
        return Selection(interp, w, objc, objv);
    case ITEMCGET:
        return ItemConfigure(interp, w, objc, objv, 1);
    case ITEMCONFIGURE:
        return ItemConfigure(interp, w, objc, objv, 0);
    case XVIEW:
        return View(interp, w, objc, objv, 0);
    case YVIEW:
        return View(interp, w, objc, objv, 1);
    case SIZE:
        Tcl_SetObjResult(interp, Tcl_NewIntObj(l->count));
        return TCL_OK;
    case CURSELECTION:
        res = Tcl_NewListObj(0, NULL);
        for (i = 0; i < l->count; i++) {
            if (l->items[i].selected) {
                Tcl_ListObjAppendElement(NULL, res, Tcl_NewIntObj(i));
            }
        }
        Tcl_SetObjResult(interp, res);
        return TCL_OK;
    case NEAREST:
        if (Tcl_GetIntFromObj(interp, objv[1], &a) != TCL_OK) {
            return TCL_ERROR;
        }
        res = Tcl_ObjPrintf("@0,%d", a);
        Tcl_IncrRefCount(res);
        GetIndex(interp, w, res, 0, &a);
        Tcl_DecrRefCount(res);
        Tcl_SetObjResult(interp, Tcl_NewIntObj(a));
        return TCL_OK;
    }
    if (GetIndex(interp, w, objv[1], k == INSERT || k == INDEX, &a) != TCL_OK) {
        return TCL_ERROR;
    }
    b = a;
    if (objc == 3 && (k == GET || k == DELETE) && GetIndex(interp, w, objv[2], 0, &b) != TCL_OK) {
        return TCL_ERROR;
    }
    switch (k) {
    case INDEX:
        Tcl_SetObjResult(interp, Tcl_NewIntObj(a));
        return TCL_OK;
    case ACTIVATE:
        if (w->state & ST_DISABLED) {
            return TCL_OK;
        }
        l->active = a;
        Clamp(w);
        TuiApp_Redraw(w->app);
        return TCL_OK;
    case SEE:
        See(w, a);
        return TCL_OK;
    case BBOX:
        if (a >= l->top && a < l->top + Rows(w, l) && a < l->count && a >= 0) {
            const char *s = Text(l, a, &len);
            Tcl_SetObjResult(interp,
                             Tcl_ObjPrintf("%d %d %d %d", TUI_PXX(Inset(l) - l->left), TUI_PXY(Inset(l) + a - l->top),
                                           TUI_PXX(TuiUtf_Width(s, len)), tuiUnitH));
        }
        return TCL_OK;
    case INSERT:
        if (w->state & ST_DISABLED) {
            return TCL_OK;
        }
        if (a < 0) {
            a = 0;
        }
        return objc > 2 ? Replace(interp, w, a, 0, objc - 2, objv + 2) : TCL_OK;
    case GET:
        if (objc == 2) {
            if (a >= 0 && a < l->count) {
                Tcl_Obj *o;
                Tcl_ListObjIndex(NULL, l->list, a, &o);
                Tcl_SetObjResult(interp, o);
            }
            return TCL_OK;
        }
        res = Tcl_NewListObj(0, NULL);
        for (i = a < 0 ? 0 : a; i <= b && i < l->count; i++) {
            Tcl_Obj *o;
            Tcl_ListObjIndex(NULL, l->list, i, &o);
            Tcl_ListObjAppendElement(NULL, res, o);
        }
        Tcl_SetObjResult(interp, res);
        return TCL_OK;
    case DELETE:
        if (w->state & ST_DISABLED) {
            return TCL_OK;
        }
        if (a < 0) {
            a = 0;
        }
        if (b >= l->count) {
            b = l->count - 1;
        }
        return a <= b ? Replace(interp, w, a, b - a + 1, 0, NULL) : TCL_OK;
    }
    return TCL_CONTINUE;
}

static void Destroy(Win *w)
{
    TuiVar_Unlink(&((Listbox *)w->rec)->link);
}

static void Release(Win *w)
{
    Listbox *l = (Listbox *)w->rec;
    Tcl_DecrRefCount(l->list);
    if (l->items) {
        ckfree((char *)l->items);
    }
}

/* clang-format off */
const WidgetClass tuiListboxClasses[] = {
    {"listbox", "Listbox", specs, sizeof(Listbox), 0, Init, Configured, Measure, Display, Command,
     Destroy, NULL, Scrolled, Release, NULL},
    {NULL, NULL, NULL, 0, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL}
};
/* clang-format on */
