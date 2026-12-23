/*
 * notebook.c -- ttk::notebook
 *
 * 見出しは枠の上辺に並べ、選ばれているものを角かっこで示す。
 *
 *   ┌[一般]─ 詳細 ─ 表示 ─────┐
 *   │                         │
 *
 * 入り切らないときは、選ばれたタブが見える位置までずらし、両端に < > を出す。
 */
#include <stdio.h>
#include <string.h>
#include "../tuitk_int.h"

typedef struct TabOpts {
    const char *padding, *sticky, *state, *text, *compound, *image;
    int underline;
} TabOpts;

typedef struct Tab {
    Win *win;
    TabOpts o;
    OptSet set;
    unsigned unused;          /* OptSet.stateの指す先 */
    int pad[4], sticky, hidden, disabled;
} Tab;

typedef struct Notebook {
    int width, height;
    const char *padding;
    int pad[4];
    Tab **tabs;
    int n, current, first;    /* firstは見出しを描き始める番号 */
    int notify;               /* <<NotebookTabChanged>>の送信待ち */
} Notebook;

#define NB(w) ((Notebook *)(w)->rec)
#define OFF(f) ((int)offsetof(Notebook, f))
#define TOFF(f) ((int)offsetof(TabOpts, f))
#define END {NULL, NULL, NULL, NULL, OPT_STRING, -1}

/* clang-format off */
static const OptSpec specs[] = {
    {"-width", "width", "Width", "0", OPT_INT, OFF(width)},
    {"-height", "height", "Height", "0", OPT_INT, OFF(height)},
    {"-padding", "padding", "Padding", "", OPT_LIST, OFF(padding)},
    {"-takefocus", "takeFocus", "TakeFocus", "ttk::takefocus", OPT_STRING, -1},
    {"-cursor", "cursor", "Cursor", "", OPT_STRING, -1},
    {"-style", "style", "Style", "", OPT_STRING, -1},
    {"-class", "", "", "", OPT_STRING, -1},
    END
};
/* clang-format on */
/* clang-format off */
static const OptSpec tabSpecs[] = {
    {"-padding", "", "", "0", OPT_LIST, TOFF(padding)},
    {"-sticky", "", "", "nsew", OPT_STRING, TOFF(sticky)},
    {"-state", "", "", "normal", OPT_STRING, TOFF(state)},
    {"-text", "", "", "", OPT_STRING, TOFF(text)},
    {"-image", "", "", "", OPT_IMAGESLAZY, TOFF(image)},
    {"-compound", "", "", "", OPT_STRING, TOFF(compound)},
    {"-underline", "", "", "-1", OPT_INT, TOFF(underline)},
    END
};
/* clang-format on */

/* ------------------------------------------------------------------ タブ */

static int TabApplied(Tcl_Interp *interp, void *cd)
{
    Tab *t = (Tab *)cd;
    static const char *const compounds[] = {"",    "none",   "text", "image", "center",
                                            "top", "bottom", "left", "right", NULL};
    const char *s;
    int pad[4], sticky = 0, i;

    if (strcmp(t->o.state, "normal") != 0 && strcmp(t->o.state, "disabled") != 0 && strcmp(t->o.state, "hidden") != 0) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad state \"%s\": must be normal, disabled, or hidden", t->o.state));
        return TCL_ERROR;
    }
    for (s = t->o.sticky; *s; s++) {
        const char *p = strchr("nesw", *s);
        if (!p) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("Bad -sticky specification %s", t->o.sticky));
            return TCL_ERROR;
        }
        sticky |= 1 << (p - "nesw");
    }
    for (i = 0; compounds[i] && strcmp(compounds[i], t->o.compound) != 0; i++) {
    }
    if (!compounds[i]) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad compound \"%s\": must be none, text, image, "
                                               "center, top, bottom, left, or right",
                                               t->o.compound));
        return TCL_ERROR;
    }
    if (TuiGet_Padding(interp, t->o.padding, pad) != TCL_OK) {
        return TCL_ERROR;
    }
    memcpy(t->pad, pad, sizeof pad);
    t->sticky = (sticky & 1 ? STICK_N : 0) | (sticky & 2 ? STICK_E : 0) | (sticky & 4 ? STICK_S : 0) |
                (sticky & 8 ? STICK_W : 0);
    t->hidden = *t->o.state == 'h';
    t->disabled = *t->o.state == 'd';
    return TCL_OK;
}

static Tab *NewTab(Win *win)
{
    Tab *t = (Tab *)ckalloc(sizeof *t);
    memset(t, 0, sizeof *t);
    t->win = win;
    t->set.specs = tabSpecs;
    t->set.recSize = sizeof t->o;
    t->set.rec = &t->o;
    t->set.state = &t->unused;
    TuiSet_Init(NULL, &t->set);
    TabApplied(NULL, t);
    return t;
}

static void FreeTab(Tab *t)
{
    TuiSet_Free(&t->set);
    ckfree((char *)t);
}

static int FindTab(const Notebook *n, const Win *win)
{
    int i;
    for (i = 0; i < n->n; i++) {
        if (n->tabs[i]->win == win) {
            return i;
        }
    }
    return -1;
}

static void SetCurrent(Win *w, int i)
{
    Notebook *n = NB(w);
    n->current = i;
    n->notify = 1;
    TuiApp_Relayout(w->app);
    TuiScroll_Changed(w);
}

/* 子の破棄中などにスクリプトを動かさないよう、通知は配置の後にまとめて送る。 */
static void Notify(Win *w)
{
    if (!NB(w)->notify) {
        return;
    }
    NB(w)->notify = 0;
    TuiEvent_Virtual(w, "NotebookTabChanged");
}

static void SelectTab(Win *w, int i)
{
    Notebook *n = NB(w);
    Tab *t = n->tabs[i];
    if (i == n->current || t->disabled) {
        return;
    }
    if (t->hidden) {
        TuiSet_Override(&t->set, "-state", "normal");
        t->hidden = 0;
    }
    SetCurrent(w, i);
}

/* 選ばれていたタブが使えなくなったとき、後ろ、前の順に代わりを探す。 */
static void SelectNearest(Win *w)
{
    Notebook *n = NB(w);
    int i;
    for (i = n->current + 1; i < n->n; i++) {
        if (!n->tabs[i]->hidden && !n->tabs[i]->disabled) {
            SetCurrent(w, i);
            return;
        }
    }
    for (i = n->current - 1; i >= 0; i--) {
        if (!n->tabs[i]->hidden && !n->tabs[i]->disabled) {
            SetCurrent(w, i);
            return;
        }
    }
    SetCurrent(w, -1);
}

static void RemoveTab(Win *w, int i)
{
    Notebook *n = NB(w);
    Tab *t = n->tabs[i];
    int was = n->current;
    memmove(n->tabs + i, n->tabs + i + 1, sizeof(Tab *) * (size_t)(n->n - i - 1));
    n->n--;
    if (n->first > i) {
        n->first--;
    }
    FreeTab(t);
    if (w->flags & WF_DEAD) {
        n->current = -1;
        return;
    }
    if (i < was) {
        n->current--;
    } else if (i == was) {
        n->current = i - 1;   /* 抜けた位置にある、次のタブから探し始める */
        for (i = was; i < n->n && (n->tabs[i]->hidden || n->tabs[i]->disabled); i++) {
        }
        if (i == n->n) {
            for (i = was - 1; i >= 0 && (n->tabs[i]->hidden || n->tabs[i]->disabled); i--) {
            }
        }
        SetCurrent(w, i);
    }
}

/* ------------------------------------------------------------------ 配置 */

static TuiImage *Image(const Tab *t)
{
    return TuiImage_Pick(t->o.image, t->disabled ? ST_DISABLED : 0);
}

static Compound Label(const Tab *t)
{
    return TuiImage_Compound(Image(t), 1, t->o.compound, TuiUtf_Width(t->o.text, (int)strlen(t->o.text)), 1);
}

static unsigned TabState(const Win *w, int i)
{
    const Notebook *n = NB(w);
    unsigned s = w->state & ~(unsigned)(ST_FOCUS | ST_SELECTED);
    if (n->tabs[i]->disabled) {
        s |= ST_DISABLED;
    }
    if (i == n->current) {
        s |= ST_SELECTED | (w->state & ST_FOCUS);
    }
    return s;
}

/* 見出しの左右の余白。上下は、1行に収めるため使わない。 */
static void TabPad(Win *w, int i, int pad[4])
{
    if (TuiGet_Padding(NULL, TuiStyle_String(TuiStyle_Name(w, ".Tab"), "-padding", TabState(w, i)), pad) != TCL_OK) {
        pad[0] = pad[2] = 0;
    }
}

static int LabelWidth(Win *w, int i)
{
    int pad[4];
    TabPad(w, i, pad);
    return Label(NB(w)->tabs[i]).w + 2 + pad[0] + pad[2];
}

/* 配置が空のスタイルでは、見出しを出さない。 */
static int NoTabs(Win *w)
{
    return TuiStyle_Empty(TuiStyle_Name(w, ".Tab"));
}

static void Request(Win *w, int *rw, int *rh)
{
    Notebook *n = NB(w);
    int i, strip = 1, cw = 0, ch = 0, tabless = NoTabs(w);
    for (i = 0; i < n->n; i++) {
        const Tab *t = n->tabs[i];
        int tw = t->win->reqW + t->pad[0] + t->pad[2], th = t->win->reqH + t->pad[1] + t->pad[3];
        if (tw > cw) {
            cw = tw;
        }
        if (th > ch) {
            ch = th;
        }
        if (!t->hidden && !tabless) {
            strip += LabelWidth(w, i) + 1;
        }
    }
    if (n->width > 0) {
        cw = TuiCell_Size(n->width, PX_W);
    }
    if (n->height > 0) {
        ch = TuiCell_Size(n->height, PX_H);
    }
    cw += 2;
    if (strip > cw) {
        cw = strip;
    }
    *rw = cw + n->pad[0] + n->pad[2];
    *rh = ch + 2 + n->pad[1] + n->pad[3];
}

static void Arrange(Win *w)
{
    Notebook *n = NB(w);
    int i;
    for (i = 0; i < n->n; i++) {
        Tab *t = n->tabs[i];
        Win *s = t->win;
        int x = n->pad[0] + 1 + t->pad[0], y = n->pad[1] + 1 + t->pad[1], sw, sh;
        int aw = w->w - x - t->pad[2] - 1 - n->pad[2], ah = w->h - y - t->pad[3] - 1 - n->pad[3];
        if (i != n->current || aw < 1 || ah < 1) {
            TuiGeom_SetSlave(s, 0, 0, 0, 0);
            continue;
        }
        sw = s->reqW < aw && (t->sticky & (STICK_W | STICK_E)) != (STICK_W | STICK_E) ? s->reqW : aw;
        sh = s->reqH < ah && (t->sticky & (STICK_N | STICK_S)) != (STICK_N | STICK_S) ? s->reqH : ah;
        if (!(t->sticky & STICK_W)) {
            x += t->sticky & STICK_E ? aw - sw : (aw - sw) / 2;
        }
        if (!(t->sticky & STICK_N)) {
            y += t->sticky & STICK_S ? ah - sh : (ah - sh) / 2;
        }
        TuiGeom_SetSlave(s, x, y, sw, sh);
    }
}

static void Lost(Win *w, Win *slave)
{
    int i = FindTab(NB(w), slave);
    if (i >= 0) {
        RemoveTab(w, i);
    }
}

static const Container container = {"notebook", Request, Arrange, Lost, NULL};

/* ------------------------------------------------------------------ 描画 */

/* 見出しの並び。xsはタブごとの左端(見えないものは-1)。戻り値は右側に隠れたタブの番号か-1。 */
static int Strip(Win *w, int *xs)
{
    Notebook *n = NB(w);
    int left = n->pad[0] + 1, right = w->w - n->pad[2] - 1, i, x, more;

    if (n->first >= n->n) {
        n->first = n->n ? n->n - 1 : 0;
    }
    /* 全部入るなら、ずらさない。 */
    for (i = 0, x = left; i < n->n; i++) {
        if (!n->tabs[i]->hidden) {
            x += LabelWidth(w, i) + 1;
        }
    }
    if (x - 1 <= right) {
        n->first = 0;
    } else if (n->current >= 0 && n->current < n->first) {
        n->first = n->current;
    }
    for (;;) {
        for (i = 0; i < n->first && n->tabs[i]->hidden; i++) {
        }
        x = left + (i < n->first ? 2 : 0);
        more = -1;
        for (i = 0; i < n->n; i++) {
            int lw = LabelWidth(w, i);
            xs[i] = -1;
            if (i < n->first || n->tabs[i]->hidden) {
                continue;
            }
            /* 1つも入らない幅でも、先頭だけは切り詰めて見せる。 */
            if (more < 0 && (x + lw <= right || i == n->first)) {
                xs[i] = x;
                x += lw + 1;
            } else if (more < 0) {
                more = i;
            }
        }
        /* 右端の「>」の分も空ける。 */
        if (more >= 0) {
            for (i = more - 1; i > n->first; i--) {
                if (xs[i] >= 0 && xs[i] + LabelWidth(w, i) > right - 2) {
                    xs[i] = -1;
                    more = i;
                }
            }
        }
        if (n->current < 0 || n->current <= n->first || more < 0 || n->current < more) {
            return more;
        }
        n->first++;
    }
}

static int *StripBuf(const Notebook *n)
{
    return (int *)ckalloc(sizeof(int) * (size_t)(n->n + 1));
}

static void Display(Win *w, Draw *d)
{
    Notebook *n = NB(w);
    int x0 = n->pad[0], y0 = n->pad[1], bw = w->w - n->pad[0] - n->pad[2], bh = w->h - n->pad[1] - n->pad[3];
    int *xs = StripBuf(n), i, more, fg, bg;
    const char *style = TuiStyle_Name(w, ".Tab");
    Draw cd = *d;

    bg = TuiStyle_Color(TuiStyle_Name(w, ""), "-background", w->state, 0, NULL);
    fg = TuiStyle_Contrast(bg);

    TuiDraw_Fill(d, 0, 0, w->w, w->h, fg, bg, 0);
    if (bw > 1 && bh > 0) {
        TuiDraw_Box(d, x0, y0, bw, bh, RELIEF_SOLID, fg, bg, 0);
        more = Strip(w, xs);
        if (NoTabs(w)) {
            for (i = 0; i < n->n; i++) {
                xs[i] = -1;
            }
            more = -1;
            n->first = 0;
        }
        if (cd.x1 > d->ox + x0 + bw - 1) {
            cd.x1 = d->ox + x0 + bw - 1;
        }
        for (i = 0; i < n->n; i++) {
            const Tab *t = n->tabs[i];
            int lw = LabelWidth(w, i), len = (int)strlen(t->o.text), on = i == n->current, attr, tx, pad[4], tfg, tbg;
            Compound c;
            TuiLook k;
            if (xs[i] < 0) {
                continue;
            }
            k = TuiStyle_Look(style, TabState(w, i), -1, -1);
            attr = k.attr;
            tbg = k.bg >= 0 ? k.bg : bg;
            tfg = k.fg >= 0 ? k.fg : fg;
            if (on) {
                attr |= TUI_BOLD | ((w->state & ST_FOCUS) && !(k.on & ST_FOCUS) ? TUI_REVERSE : 0);
            } else if ((t->disabled || (w->state & ST_DISABLED)) && !(k.on & ST_DISABLED)) {
                attr |= TUI_DIM;
            }
            TabPad(w, i, pad);
            TuiDraw_Char(&cd, xs[i], y0, on ? '[' : ' ', tfg, tbg, attr);
            c = Label(t);
            tx = xs[i] + 1 + pad[0] + c.tx;
            TuiDraw_Fill(&cd, xs[i] + 1, y0, lw - 2, 1, tfg, tbg, attr);
            if (c.image) {
                TuiImage_Draw(Image(t), 1, &cd, xs[i] + 1 + pad[0] + c.ix, y0, tfg, tbg, attr);
            }
            if (c.text) {
                TuiDraw_Text(&cd, tx, y0, t->o.text, len, tfg, tbg, attr);
            }
            TuiDraw_Char(&cd, xs[i] + lw - 1, y0, on ? ']' : ' ', tfg, tbg, attr);
            if (c.text && t->o.underline >= 0 && t->o.underline < TuiUtf_Count(t->o.text)) {
                const char *p = TuiUtf_At(t->o.text, t->o.underline), *q = TuiUtf_At(t->o.text, t->o.underline + 1);
                TuiDraw_Text(&cd, tx + TuiUtf_Width(t->o.text, (int)(p - t->o.text)), y0, p, (int)(q - p), tfg, tbg,
                             attr | TUI_UNDERLINE);
            }
        }
        for (i = 0; i < n->first && n->tabs[i]->hidden; i++) {
        }
        if (i < n->first) {
            TuiDraw_Char(d, x0 + 1, y0, '<', fg, bg, 0);
        }
        if (more >= 0) {
            TuiDraw_Char(d, x0 + bw - 2, y0, '>', fg, bg, 0);
        }
    }
    if (w->state & ST_FOCUS) {
        TuiScreen_SetCursor(-1, -1);
    }
    ckfree((char *)xs);
}

/* 見出しの位置にあるタブ。< > の上では、その方向に隠れている最も近いタブになる。 */
static int TabAt(Win *w, int x, int y)
{
    Notebook *n = NB(w);
    int *xs, i, more, hit = -1;
    if (y != n->pad[1] || !(w->flags & WF_MAPPED) || x <= n->pad[0] || x >= w->w - n->pad[2] - 1) {
        return -1;
    }
    if (NoTabs(w)) {
        return -1;
    }
    xs = StripBuf(n);
    more = Strip(w, xs);
    for (i = 0; i < n->n; i++) {
        if (xs[i] >= 0 && x >= xs[i] && x < xs[i] + LabelWidth(w, i)) {
            hit = i;
        }
    }
    if (more >= 0 && x == w->w - n->pad[2] - 2) {
        hit = more;
    }
    if (x == n->pad[0] + 1 && hit < 0) {
        for (i = 0; i < n->first; i++) {
            if (!n->tabs[i]->hidden) {
                hit = i;
            }
        }
    }
    ckfree((char *)xs);
    return hit;
}

/* -------------------------------------------------------------- コマンド */

/* 見つからないときは*out=-1。番号やウィンドウ名の誤りはエラーにする。 */
static int GetTab(Tcl_Interp *interp, Win *w, Tcl_Obj *obj, int *out)
{
    Notebook *n = NB(w);
    const char *s = Tcl_GetString(obj);
    Win *win;
    int x, y;

    *out = -1;
    if (*s == '@' && sscanf(s, "@%d,%d", &x, &y) == 2) {
        *out = TabAt(w, TuiCell_At(x, 0), TuiCell_At(y, 1));
        return TCL_OK;
    }
    if (strcmp(s, "current") == 0) {
        *out = n->current;
        return TCL_OK;
    }
    if (Tcl_GetIntFromObj(NULL, obj, &x) == TCL_OK) {
        if (x < 0 || x >= n->n) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("Slave index %d out of bounds", x));
            return TCL_ERROR;
        }
        *out = x;
        return TCL_OK;
    }
    if (*s == '.' && (win = TuiWin_Find(w->app, s)) != NULL) {
        *out = FindTab(n, win);
        if (*out >= 0) {
            return TCL_OK;
        }
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("%s is not managed by %s", s, w->path));
        return TCL_ERROR;
    }
    Tcl_SetObjResult(interp, Tcl_ObjPrintf("Invalid slave specification %s", s));
    return TCL_ERROR;
}

static int NeedTab(Tcl_Interp *interp, Win *w, Tcl_Obj *obj, int *out)
{
    if (GetTab(interp, w, obj, out) != TCL_OK) {
        return TCL_ERROR;
    }
    if (*out >= 0) {
        return TCL_OK;
    }
    Tcl_SetObjResult(interp, Tcl_ObjPrintf("tab '%s' not found", Tcl_GetString(obj)));
    return TCL_ERROR;
}

static int AddTab(Tcl_Interp *interp, Win *w, Win *win, int at, int objc, Tcl_Obj *const objv[])
{
    Notebook *n = NB(w);
    Tab *t;
    int changed, code = TCL_OK;

    if (win == w || (win->flags & WF_TOPLEVEL) || TuiGeom_CheckMaster(interp, win, w) != TCL_OK) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("can't add %s as slave of %s", win->path, w->path));
        return TCL_ERROR;
    }
    t = NewTab(win);
    if (objc == 1) {
        code = TuiSet_Cget(interp, &t->set, objv[0]);
        if (code == TCL_OK) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("value for \"%s\" missing", Tcl_GetString(objv[0])));
            code = TCL_ERROR;
        }
    } else if (objc) {
        code = TuiSet_Options(interp, &t->set, objc, objv, TabApplied, t, &changed);
    }
    if (code == TCL_OK) {
        code = TuiGeom_Manage(interp, win, w, MGR_CONTAINER);
    }
    if (code != TCL_OK) {
        FreeTab(t);
        return TCL_ERROR;
    }
    n->tabs = (Tab **)ckrealloc((char *)n->tabs, sizeof(Tab *) * (size_t)(n->n + 1));
    if (at > n->n) {
        at = n->n;
    }
    memmove(n->tabs + at + 1, n->tabs + at, sizeof(Tab *) * (size_t)(n->n - at));
    n->tabs[at] = t;
    n->n++;
    if (n->current >= at) {
        n->current++;
    } else if (n->current < 0) {
        SelectTab(w, at);
    }
    return TCL_OK;
}

/* タブiの設定を変える。 */
static int Options(Tcl_Interp *interp, Win *w, int i, int objc, Tcl_Obj *const objv[])
{
    Tab *t = NB(w)->tabs[i];
    int changed;
    if (TuiSet_Options(interp, &t->set, objc, objv, TabApplied, t, &changed) != TCL_OK) {
        return TCL_ERROR;
    }
    if (changed) {
        TuiApp_Relayout(w->app);
    }
    return TCL_OK;
}

static int Insert(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    Notebook *n = NB(w);
    Win *win;
    Tab *t;
    int at = n->n, from;

    if (objc < 3) {
        TuiGet_Usage(interp, 1, objv, "index slave ?-option value ...?");
        return TCL_ERROR;
    }
    if (!(win = TuiWin_FromObj(interp, w->app, objv[2]))) {
        return TCL_ERROR;
    }
    if (strcmp(Tcl_GetString(objv[1]), "end") != 0) {
        /* ここではcurrentと@x,yは使えない。 */
        const char *s = Tcl_GetString(objv[1]);
        if (strcmp(s, "current") == 0 || *s == '@') {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("Invalid slave specification %s", s));
            return TCL_ERROR;
        }
        if (GetTab(interp, w, objv[1], &at) != TCL_OK) {
            return TCL_ERROR;
        }
    }
    from = FindTab(n, win);
    if (from < 0) {
        return AddTab(interp, w, win, at, objc - 3, objv + 3);
    }
    if (objc > 3 && Options(interp, w, from, objc - 3, objv + 3) != TCL_OK) {
        return TCL_ERROR;
    }
    if (at >= n->n) {
        at = n->n - 1;
    }
    t = n->tabs[from];
    if (from < at) {
        memmove(n->tabs + from, n->tabs + from + 1, sizeof(Tab *) * (size_t)(at - from));
    } else {
        memmove(n->tabs + at + 1, n->tabs + at, sizeof(Tab *) * (size_t)(from - at));
    }
    n->tabs[at] = t;
    if (n->current == from) {
        n->current = at;
    } else if (at <= n->current && n->current < from) {
        n->current++;
    } else if (from < n->current && n->current <= at) {
        n->current--;
    }
    TuiApp_Relayout(w->app);
    return TCL_OK;
}

static int Command(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"add",    "configure", "cget",   "forget", "hide", "identify", "index",
                                       "insert", "instate",   "select", "state",  "tab",  "tabs",     NULL};

    enum { ADD, CONFIGURE, CGET, FORGET, HIDE, IDENTIFY, INDEX, INSERT, INSTATE, SELECT, STATE, TAB, TABS };

    static const char *const whats[] = {"element", "tab", NULL};
    Notebook *n = NB(w);
    Tcl_Obj *res;
    Win *win;
    Tab *t;
    int k, i, x, y, what = 0;

    if (Tcl_GetIndexFromObj(interp, objv[0], subs, "command", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    switch (k) {
    case STATE:
    case INSTATE:
        return TuiState_Command(interp, w, objc, objv);
    case INSERT:
        return Insert(interp, w, objc, objv);
    case ADD:
        if (objc < 2) {
            TuiGet_Usage(interp, 1, objv, "window ?-option value ...?");
            return TCL_ERROR;
        }
        if (!(win = TuiWin_FromObj(interp, w->app, objv[1]))) {
            return TCL_ERROR;
        }
        i = FindTab(n, win);
        if (i < 0) {
            return AddTab(interp, w, win, n->n, objc - 2, objv + 2);
        }
        t = n->tabs[i];
        if (t->hidden) {
            TuiSet_Override(&t->set, "-state", "normal");
            t->hidden = 0;
            TuiApp_Relayout(w->app);
        }
        return objc > 2 ? Options(interp, w, i, objc - 2, objv + 2) : TCL_OK;
    case FORGET:
    case HIDE:
        if (objc != 2) {
            TuiGet_Usage(interp, 1, objv, "tab");
            return TCL_ERROR;
        }
        if (NeedTab(interp, w, objv[1], &i) != TCL_OK) {
            return TCL_ERROR;
        }
        if (k == FORGET) {
            TuiGeom_Forget(n->tabs[i]->win);   /* Lost経由で一覧から外れる */
            return TCL_OK;
        }
        TuiSet_Override(&n->tabs[i]->set, "-state", "hidden");
        n->tabs[i]->hidden = 1;
        n->tabs[i]->disabled = 0;
        TuiApp_Relayout(w->app);
        if (i == n->current) {
            SelectNearest(w);
        }
        return TCL_OK;
    case IDENTIFY:
        if (objc < 3 || objc > 4) {
            TuiGet_Usage(interp, 1, objv, "?what? x y");
            return TCL_ERROR;
        }
        if (objc == 4 && Tcl_GetIndexFromObj(interp, objv[1], whats, "option", 0, &what) != TCL_OK) {
            return TCL_ERROR;
        }
        if (TuiGet_Coord(interp, objv[objc - 2], 0, &x) != TCL_OK ||
            TuiGet_Coord(interp, objv[objc - 1], 1, &y) != TCL_OK) {
            return TCL_ERROR;
        }
        i = TabAt(w, x, y);
        if (i >= 0) {
            Tcl_SetObjResult(interp, what ? Tcl_NewIntObj(i) : Tcl_NewStringObj("label", -1));
        }
        return TCL_OK;
    case INDEX:
        if (objc != 2) {
            TuiGet_Usage(interp, 1, objv, "tab");
            return TCL_ERROR;
        }
        if (strcmp(Tcl_GetString(objv[1]), "end") == 0) {
            i = n->n;
        } else if (GetTab(interp, w, objv[1], &i) != TCL_OK) {
            return TCL_ERROR;
        }
        if (i >= 0) {
            Tcl_SetObjResult(interp, Tcl_NewIntObj(i));
        }
        return TCL_OK;
    case SELECT:
        if (objc > 2) {
            TuiGet_Usage(interp, 1, objv, "?tab?");
            return TCL_ERROR;
        }
        if (objc == 1) {
            if (n->current >= 0) {
                Tcl_SetObjResult(interp, Tcl_NewStringObj(n->tabs[n->current]->win->path, -1));
            }
            return TCL_OK;
        }
        if (NeedTab(interp, w, objv[1], &i) != TCL_OK) {
            return TCL_ERROR;
        }
        SelectTab(w, i);
        return TCL_OK;
    case TAB:
        if (objc < 2) {
            TuiGet_Usage(interp, 1, objv, "tab ?-option ?value??...");
            return TCL_ERROR;
        }
        if (NeedTab(interp, w, objv[1], &i) != TCL_OK || Options(interp, w, i, objc - 2, objv + 2) != TCL_OK) {
            return TCL_ERROR;
        }
        if (objc > 3 && i == n->current && (n->tabs[i]->hidden || n->tabs[i]->disabled)) {
            SelectNearest(w);
        }
        return TCL_OK;
    case TABS:
        if (objc != 1) {
            TuiGet_Usage(interp, 1, objv, "");
            return TCL_ERROR;
        }
        res = Tcl_NewListObj(0, NULL);
        for (i = 0; i < n->n; i++) {
            Tcl_ListObjAppendElement(NULL, res, Tcl_NewStringObj(n->tabs[i]->win->path, -1));
        }
        Tcl_SetObjResult(interp, res);
        return TCL_OK;
    }
    return TCL_CONTINUE;
}

/* -------------------------------------------------------- ウィジェット本体 */

static void Init(Win *w)
{
    NB(w)->padding = "";
    NB(w)->current = -1;
    NB(w)->tabs = (Tab **)ckalloc(sizeof(Tab *));
    w->container = &container;
}

static void Measure(Win *w)
{
    Notebook *n = NB(w);
    TuiGet_Padding(NULL, *n->padding ? n->padding : TuiStyle_String(TuiStyle_Name(w, ""), "-padding", w->state),
                   n->pad);
}

static int Configured(Tcl_Interp *interp, Win *w)
{
    return TuiGet_Padding(interp, NB(w)->padding, NB(w)->pad);
}

static void Release(Win *w)
{
    Notebook *n = NB(w);
    while (n->n > 0) {
        FreeTab(n->tabs[--n->n]);
    }
    ckfree((char *)n->tabs);
}

/* clang-format off */
const WidgetClass tuiNotebookClasses[] = {
    {"ttk::notebook", "TNotebook", specs, sizeof(Notebook), 0, Init, Configured, Measure, Display, Command,
     NULL, NULL, Notify, Release, NULL},
    {NULL, NULL, NULL, 0, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL}
};
/* clang-format on */
