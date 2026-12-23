/*
 * panedwindow.c -- panedwindow / ttk::panedwindow
 *
 * 区画を1方向に並べ、間に1セルの境界(sash)を置く。区画ごとに基準の大きさを持ち、
 * 配置のたびに、全体との差を伸縮できる区画(無ければ最後の区画)で吸収する。
 * 基準の大きさは最初は子の要求で、境界を動かすとそのときの大きさに置き換わる。
 * 表示中に子の要求が変わっても、Tkと同じく基準は変えない。
 *
 * 大きさの配分と境界の移動(Distribute、Weigh、MoveSash、Push*)は、Tkのgeneric/tkPanedWindow.cと
 * generic/ttk/ttkPanedwindow.cの手順に基づく(thirdparty/LICENSE-tk.txt)。
 */
#include <string.h>
#include "../tuitk_int.h"

typedef struct PaneOpts {
    const char *width, *height, *sticky, *stretch;   /* width、heightは空なら子の要求に従う */
    int minsize, padx, pady, hide, weight;
} PaneOpts;

typedef struct Pane {
    Win *win;
    PaneOpts o;
    OptSet set;
    unsigned unused;          /* OptSet.stateの指す先 */
    int base, want;           /* 基準の大きさと、最後に見た子の要求。余白は含まない */
    int start, end;           /* 今の範囲。endは後ろの境界の手前 */
    int markX, markY;
    int w, h, sticky;         /* オプションの解釈結果。w、hは0以下なら指定なし */
} Pane;

typedef struct Paned {
    const char *orient, *width, *height;
    int sashwidth, sashpad, bd, relief, bg;
    /* 以下はオプション以外の状態 */
    int vertical, w, h;       /* 縦に並べるならvertical */
    Pane **v;
    int n, proxyX, proxyY;
} Paned;

#define PW(w) ((Paned *)(w)->rec)
#define OFF(f) ((int)offsetof(Paned, f))
#define POFF(f) ((int)offsetof(PaneOpts, f))
#define END {NULL, NULL, NULL, NULL, OPT_STRING, -1}

/* clang-format off */
static const OptSpec specs[] = {
    {"-background", "background", "Background", "default", OPT_COLOR, OFF(bg)},
    {"-bd", "-borderwidth", "", "", OPT_SYNONYM, -1},
    {"-bg", "-background", "", "", OPT_SYNONYM, -1},
    {"-borderwidth", "borderWidth", "BorderWidth", "1", OPT_PIXELS, OFF(bd)},
    {"-cursor", "cursor", "Cursor", "", OPT_STRING, -1},
    {"-handlepad", "handlePad", "HandlePad", "0", OPT_PIXELS, -1},
    {"-handlesize", "handleSize", "HandleSize", "1", OPT_PIXELS, -1},
    {"-height", "height", "Height", "", OPT_STRING, OFF(height)},
    {"-opaqueresize", "opaqueResize", "OpaqueResize", "1", OPT_BOOL, -1},
    {"-orient", "orient", "Orient", "horizontal", OPT_STRING, OFF(orient)},
    {"-proxybackground", "proxyBackground", "ProxyBackground", "", OPT_STRING, -1},
    {"-proxyborderwidth", "proxyBorderWidth", "ProxyBorderWidth", "0", OPT_PIXELS, -1},
    {"-proxyrelief", "proxyRelief", "Relief", "", OPT_STRING, -1},
    {"-relief", "relief", "Relief", "flat", OPT_RELIEF, OFF(relief)},
    {"-sashcursor", "sashCursor", "Cursor", "", OPT_STRING, -1},
    {"-sashpad", "sashPad", "SashPad", "0", OPT_PIXELS, OFF(sashpad)},
    {"-sashrelief", "sashRelief", "Relief", "flat", OPT_RELIEF, -1},
    {"-sashwidth", "sashWidth", "Width", "1", OPT_PIXELS, OFF(sashwidth)},
    {"-showhandle", "showHandle", "ShowHandle", "0", OPT_BOOL, -1},
    {"-width", "width", "Width", "", OPT_STRING, OFF(width)},
    END
};
/* clang-format on */
/* clang-format off */
static const OptSpec ttkSpecs[] = {
    {"-orient", "orient", "Orient", "vertical", OPT_STRING, OFF(orient)},
    {"-width", "width", "Width", "0", OPT_STRING, OFF(width)},
    {"-height", "height", "Height", "0", OPT_STRING, OFF(height)},
    {"-takefocus", "takeFocus", "TakeFocus", "", OPT_STRING, -1},
    {"-cursor", "cursor", "Cursor", "", OPT_STRING, -1},
    {"-style", "style", "Style", "", OPT_STRING, -1},
    {"-class", "", "", "", OPT_STRING, -1},
    END
};
/* clang-format on */
/* clang-format off */
static const OptSpec paneSpecs[] = {
    {"-after", "", "", "", OPT_STRING, -1},      /* 位置の指定は、設定としては残さない */
    {"-before", "", "", "", OPT_STRING, -1},
    {"-height", "", "", "", OPT_STRING, POFF(height)},
    {"-hide", "hide", "Hide", "0", OPT_BOOL, POFF(hide)},
    {"-minsize", "", "", "0", OPT_PIXELS, POFF(minsize)},
    {"-padx", "", "", "0", OPT_PIXELS, POFF(padx)},
    {"-pady", "", "", "0", OPT_PIXELS, POFF(pady)},
    {"-sticky", "", "", "nsew", OPT_STRING, POFF(sticky)},
    {"-stretch", "stretch", "Stretch", "last", OPT_STRING, POFF(stretch)},
    {"-width", "", "", "", OPT_STRING, POFF(width)},
    END
};
/* clang-format on */
/* clang-format off */
static const OptSpec ttkPaneSpecs[] = {
    {"-weight", "", "", "0", OPT_INT, POFF(weight)},
    END
};
/* clang-format on */

static int IsTtk(const Win *w)
{
    return w->wc->kind;
}

static int Size(Tcl_Interp *interp, const char *s, TuiAxis axis, int *out)
{
    Tcl_Obj *o;
    int code;
    *out = -1;
    if (!*s) {
        return TCL_OK;
    }
    o = Tcl_NewStringObj(s, -1);
    Tcl_IncrRefCount(o);
    code = TuiGet_Pixels(interp, o, axis, out);
    Tcl_DecrRefCount(o);
    return code;
}

/* ------------------------------------------------------------------ 区画 */

static int PaneApplied(Tcl_Interp *interp, void *cd)
{
    static const char *const stretches[] = {"always", "first", "last", "middle", "never", NULL};
    Pane *p = (Pane *)cd;
    const char *s;
    char order[5];
    int w, h, sticky = 0, i;

    if (p->set.specs == ttkPaneSpecs) {
        if (p->o.weight >= 0) {
            return TCL_OK;
        }
        Tcl_SetObjResult(interp, Tcl_NewStringObj("-weight must be nonnegative", -1));
        return TCL_ERROR;
    }
    for (i = 0; stretches[i] && strcmp(stretches[i], p->o.stretch) != 0; i++) {
    }
    if (!stretches[i]) {
        Tcl_SetObjResult(
            interp, Tcl_ObjPrintf("bad stretch \"%s\": must be always, first, last, middle, or never", p->o.stretch));
        return TCL_ERROR;
    }
    for (s = p->o.sticky; *s; s++) {
        sticky |= *s == 'n' ? STICK_N : *s == 'e' ? STICK_E : *s == 's' ? STICK_S : *s == 'w' ? STICK_W : 0;
        if (!strchr("nesw ,", *s)) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad stickyness value \"%s\": must be a string containing "
                                                   "zero or more of n, e, s, and w",
                                                   p->o.sticky));
            return TCL_ERROR;
        }
    }
    i = 0;
    if (sticky & STICK_N) {
        order[i++] = 'n';
    }
    if (sticky & STICK_E) {
        order[i++] = 'e';
    }
    if (sticky & STICK_S) {
        order[i++] = 's';
    }
    if (sticky & STICK_W) {
        order[i++] = 'w';
    }
    order[i] = '\0';
    if (Size(interp, p->o.width, PX_W, &w) != TCL_OK || Size(interp, p->o.height, PX_H, &h) != TCL_OK) {
        return TCL_ERROR;
    }
    p->sticky = sticky;
    TuiSet_Override(&p->set, "-sticky", order);
    return TCL_OK;
}

/* objvに-widthか-heightがあれば、大きさの指定として取り込む。境界を動かした結果は、それまで残る。 */
static void TakeSize(Pane *p, int objc, Tcl_Obj *const objv[])
{
    int i;
    for (i = 0; i < objc; i += 2) {
        const char *s = Tcl_GetString(objv[i]);
        if (strncmp(s, "-w", 2) == 0) {
            Size(NULL, p->o.width, PX_W, &p->w);
        }
        if (strncmp(s, "-he", 3) == 0) {
            Size(NULL, p->o.height, PX_H, &p->h);
        }
    }
}

static Pane *NewPane(Win *w, Win *win)
{
    Pane *p = (Pane *)ckalloc(sizeof *p);
    memset(p, 0, sizeof *p);
    p->win = win;
    p->w = p->h = p->base = -1;
    p->sticky = STICK_N | STICK_E | STICK_S | STICK_W;
    p->set.specs = IsTtk(w) ? ttkPaneSpecs : paneSpecs;
    p->set.recSize = sizeof p->o;
    p->set.rec = &p->o;
    p->set.state = &p->unused;
    TuiSet_Init(NULL, &p->set);
    PaneApplied(NULL, p);
    return p;
}

static void FreePane(Pane *p)
{
    TuiSet_Free(&p->set);
    ckfree((char *)p);
}

static int FindPane(const Paned *pw, const Win *win)
{
    int i;
    for (i = 0; i < pw->n; i++) {
        if (pw->v[i]->win == win) {
            return i;
        }
    }
    return -1;
}

static void Reorder(Paned *pw, int from, int to)
{
    Pane *p = pw->v[from];
    if (from < to) {
        memmove(pw->v + from, pw->v + from + 1, sizeof(Pane *) * (size_t)(to - from));
    } else {
        memmove(pw->v + to + 1, pw->v + to, sizeof(Pane *) * (size_t)(from - to));
    }
    pw->v[to] = p;
}

/* ------------------------------------------------------------------ 配置 */

static int Inset(const Paned *pw)
{
    return pw->bd > 0 && pw->relief != RELIEF_FLAT;
}

static int SashW(const Paned *pw)
{
    return (pw->sashwidth > 0 ? pw->sashwidth : 0) + 2 * pw->sashpad;
}

static int Pad(const Paned *pw, const Pane *p)
{
    return 2 * (pw->vertical ? p->o.pady : p->o.padx);
}

static int Least(const Paned *pw, const Pane *p)
{
    int n = pw->vertical ? TuiCell_Turn(p->o.minsize) : p->o.minsize;
    return n > 0 ? n : 0;
}

static int NextPane(const Paned *pw, int i, int step)
{
    for (i += step; i >= 0 && i < pw->n; i += step) {
        if (!pw->v[i]->o.hide) {
            return i;
        }
    }
    return -1;
}

static int Fixed(const Paned *pw, const Pane *p)
{
    return pw->vertical ? p->h : p->w;
}

/* 子の要求を取り込む。表示中の変化は、境界が勝手に動かないよう無視する。 */
static void Refresh(Win *w)
{
    Paned *pw = PW(w);
    int i;
    for (i = 0; i < pw->n; i++) {
        Pane *p = pw->v[i];
        int want = pw->vertical ? p->win->reqH : p->win->reqW;
        const Win *shown = IsTtk(w) ? p->win : w;
        if (p->base < 0) {
            p->base = Fixed(pw, p) > 0 ? Fixed(pw, p) : want;
        } else if (want != p->want && !(shown->flags & WF_MAPPED) && Fixed(pw, p) <= 0) {
            p->base = want;
        }
        if (p->base < Least(pw, p)) {
            p->base = Least(pw, p);
        }
        p->want = want;
    }
}

/* 基準の大きさのまま並べ、合計の大きさを返す。 */
static int Stack(Paned *pw)
{
    int i, at = Inset(pw), end = at;
    for (i = 0; i < pw->n; i++) {
        Pane *p = pw->v[i];
        if (p->o.hide) {
            continue;
        }
        if (p->base < Least(pw, p)) {
            p->base = Least(pw, p);
        }
        p->start = at;
        p->end = end = at + p->base + Pad(pw, p);
        at = end + SashW(pw);
    }
    return end + Inset(pw);
}

static void Request(Win *w, int *rw, int *rh)
{
    Paned *pw = PW(w);
    int i, along = 2 * Inset(pw), cross = 0, count = 0;
    Refresh(w);
    for (i = 0; i < pw->n; i++) {
        Pane *p = pw->v[i];
        int c = pw->vertical ? (p->w > 0 ? p->w : p->win->reqW) + 2 * p->o.padx
                             : (p->h > 0 ? p->h : p->win->reqH) + 2 * p->o.pady;
        if (p->o.hide) {
            continue;
        }
        along += p->base + Pad(pw, p) + (count++ ? SashW(pw) : 0);
        if (c > cross) {
            cross = c;
        }
    }
    cross += 2 * Inset(pw);
    *rw = pw->w > 0 ? pw->w : pw->vertical ? cross : along;
    *rh = pw->h > 0 ? pw->h : pw->vertical ? along : cross;
}

static int Stretches(const Paned *pw, int i)
{
    int first = NextPane(pw, i, -1) < 0, last = NextPane(pw, i, 1) < 0;
    switch (*pw->v[i]->o.stretch) {
    case 'a':
        return 1;
    case 'f':
        return first;
    case 'l':
        return last;
    case 'm':
        return !first && !last;
    default:
        return 0;
    }
}

/*
 * classicの配分。伸びる区画には、大きさに比例して余りを配る。縮めるときは、
 * 伸びる区画だけでは足りない分を、前の区画から順に最小の大きさまで詰める。
 */
static void Distribute(Paned *pw, int avail)
{
    int i, last = -1, sashes = -1, spare = avail, flex = 0, flexMin = 0, at = Inset(pw);

    for (i = 0; i < pw->n; i++) {
        Pane *p = pw->v[i];
        int size = Fixed(pw, p) > 0 ? Fixed(pw, p) : p->base;
        if (p->o.hide) {
            continue;
        }
        last = i;
        sashes++;
        spare -= size + Pad(pw, p);
        if (Stretches(pw, i)) {
            flex += size;
            flexMin += Least(pw, p);
        }
    }
    spare -= sashes > 0 ? sashes * SashW(pw) : 0;
    for (i = 0; i < pw->n; i++) {
        Pane *p = pw->v[i];
        int size = Fixed(pw, p) > 0 ? Fixed(pw, p) : p->base, least = Least(pw, p), room;
        if (p->o.hide) {
            continue;
        }
        if (Stretches(pw, i)) {
            int total = flex > 0 ? flex : avail;
            int share = total > 0 ? (int)((double)size / total * spare) : 0;
            flex -= size;
            flexMin -= least;
            if (size + share < least) {
                share = least - size;
            }
            size += share;
            spare -= share;
            if (i == last && spare > 0) {
                size += spare;
            }
        } else if ((room = flex - flexMin + spare) < 0) {   /* 後ろの区画だけでは足りない */
            int cut = size + room <= least ? size - least : -room;
            size -= cut;
            spare += cut;
        }
        room = avail + Inset(pw) - sashes * SashW(pw) - at;
        if (size > room) {
            size = room;
        }
        p->start = at;
        p->end = at + size + Pad(pw, p);
        if (p->end < Inset(pw)) {
            p->end = Inset(pw);
        }
        at = p->end + SashW(pw);
        sashes--;
    }
}

/* 区画iの終わりをposに動かす。前の区画に当たれば、それも押していく。 */
static int PushBack(Paned *pw, int i, int pos)
{
    int gap = SashW(pw);
    if (i == 0) {
        pos = pos < 0 ? 0 : pos;
    } else if (pos < pw->v[i - 1]->end + gap) {
        pos = PushBack(pw, i - 1, pos - gap) + gap;
    }
    return pw->v[i]->end = pos;
}

/* その逆向き。最後の区画の終わりは動かない。 */
static int PushForward(Paned *pw, int i, int pos)
{
    int gap = SashW(pw);
    if (i == pw->n - 1) {
        return pw->v[i]->end;
    }
    if (pos + gap > pw->v[i + 1]->end) {
        pos = PushForward(pw, i + 1, pos + gap) - gap;
    }
    return pw->v[i]->end = pos;
}

/* ttkの配分。-weightに比例して配り、大きさ0の区画は畳まれたままにする。 */
static void Weigh(Paned *pw, int avail)
{
    int i, weights = 0, spare = avail - (pw->n - 1) * SashW(pw), each = 0, rest = 0, at = 0;
    if (!pw->n) {
        return;
    }
    for (i = 0; i < pw->n; i++) {
        spare -= pw->v[i]->base;
        if (pw->v[i]->base) {
            weights += pw->v[i]->o.weight;
        }
    }
    if (weights) {
        each = spare / weights;
        rest = spare % weights;
        if (rest < 0) {
            each--;
            rest += weights;
        }
    }
    for (i = 0; i < pw->n; i++) {
        Pane *p = pw->v[i];
        int k = p->base ? p->o.weight : 0, extra = k < rest ? k : rest, size = p->base + each * k + extra;
        rest -= extra;
        p->end = at + (size > 0 ? size : 0);
        at = p->end + SashW(pw);
    }
    PushBack(pw, pw->n - 1, avail);
}

static void Arrange(Win *w)
{
    Paned *pw = PW(w);
    int in = Inset(pw), avail = (pw->vertical ? w->h : w->w) - 2 * in, cross = (pw->vertical ? w->w : w->h) - 2 * in;
    int i, at = 0;

    Refresh(w);
    if (IsTtk(w)) {
        Weigh(pw, avail);
    } else {
        Distribute(pw, avail);
    }
    for (i = 0; i < pw->n; i++) {
        Pane *p = pw->v[i];
        int size, aw, ah, sw, sh, x, y, v = pw->vertical;
        if (IsTtk(w)) {
            p->start = at;
            at = p->end + SashW(pw);
        }
        size = p->end - p->start;
        aw = (v ? cross : size) - 2 * p->o.padx;
        ah = (v ? size : cross) - 2 * p->o.pady;
        sw = p->w > 0 ? p->w : p->win->reqW;
        sh = p->h > 0 ? p->h : p->win->reqH;
        if (sw > aw || (p->sticky & (STICK_W | STICK_E)) == (STICK_W | STICK_E)) {
            sw = aw;
        }
        if (sh > ah || (p->sticky & (STICK_N | STICK_S)) == (STICK_N | STICK_S)) {
            sh = ah;
        }
        if (p->o.hide || sw < 1 || sh < 1) {
            TuiGeom_SetSlave(p->win, 0, 0, 0, 0);
            continue;
        }
        x = (v ? in : p->start) + p->o.padx;
        y = (v ? p->start : in) + p->o.pady;
        if (!(p->sticky & STICK_W)) {
            x += p->sticky & STICK_E ? aw - sw : (aw - sw) / 2;
        }
        if (!(p->sticky & STICK_N)) {
            y += p->sticky & STICK_S ? ah - sh : (ah - sh) / 2;
        }
        TuiGeom_SetSlave(p->win, x, y, sw, sh);
    }
}

static void Lost(Win *w, Win *slave)
{
    Paned *pw = PW(w);
    int i = FindPane(pw, slave);
    if (i < 0) {
        return;
    }
    FreePane(pw->v[i]);
    memmove(pw->v + i, pw->v + i + 1, sizeof(Pane *) * (size_t)(pw->n - i - 1));
    pw->n--;
}

static const Container container = {"panedwindow", Request, Arrange, Lost, NULL};

/* 区画iの後ろの境界の位置。 */
static int SashPos(const Paned *pw, int i)
{
    return pw->v[i]->end + pw->sashpad;
}

/* classicの境界の移動。以後は-widthか-heightの指定と同じく、その大きさを基準にする。 */
static void MoveSash(Win *w, int i, int delta)
{
    Paned *pw = PW(w);
    int step = delta > 0 ? 1 : -1, need = delta * step, room = 0, k, next = i + 1, grow, from;
    if (!delta) {
        return;
    }
    for (k = 0; k < pw->n; k++) {
        if (!pw->v[k]->o.hide) {
            pw->v[k]->base = pw->v[k]->end - pw->v[k]->start - Pad(pw, pw->v[k]);
        }
    }
    while (next < pw->n - 1 && pw->v[next]->o.hide) {
        next++;
    }
    grow = delta > 0 ? i : next;
    from = delta > 0 ? next : i;
    for (k = from; k >= 0 && k < pw->n; k += step) {
        if (!pw->v[k]->o.hide) {
            room += pw->v[k]->base - Least(pw, pw->v[k]);
        }
    }
    if (need > room) {
        need = room;
    }
    if (need > 0) {
        pw->v[grow]->base += need;
        for (k = from; need > 0 && k >= 0 && k < pw->n; k += step) {
            Pane *p = pw->v[k];
            int cut = p->base - Least(pw, p) < need ? p->base - Least(pw, p) : need;
            if (p->o.hide) {
                continue;
            }
            p->base -= cut;
            need -= cut;
        }
    }
    for (k = 0; k < pw->n; k++) {
        Pane *p = pw->v[k];
        if (p->o.hide) {
            continue;
        }
        if (pw->vertical) {
            p->h = p->base;
        } else {
            p->w = p->base;
        }
    }
    Stack(pw);
    TuiApp_Relayout(w->app);
}

/* ttkの境界の移動。 */
static void PushSash(Win *w, int i, int pos)
{
    Paned *pw = PW(w);
    int k, at = 0;
    if (pos < pw->v[i]->end) {
        PushBack(pw, i, pos);
    } else {
        PushForward(pw, i, pos);
    }
    for (k = 0; k < pw->n; k++) {
        pw->v[k]->base = pw->v[k]->end > at ? pw->v[k]->end - at : 0;
        at = pw->v[k]->end + SashW(pw);
    }
    TuiApp_Relayout(w->app);
}

static int SashAt(Win *w, int x, int y)
{
    Paned *pw = PW(w);
    int i, at = pw->vertical ? y : x, c = pw->vertical ? x : y, width = pw->sashwidth > 0 ? pw->sashwidth : 1;
    if (c < 0 || c >= (pw->vertical ? w->w : w->h)) {
        return -1;
    }
    for (i = 0; i < pw->n - 1; i++) {
        int s = SashPos(pw, i);
        if (!pw->v[i]->o.hide && NextPane(pw, i, 1) >= 0 && at >= s && at < s + width) {
            return i;
        }
    }
    return -1;
}

static void Display(Win *w, Draw *d)
{
    Paned *pw = PW(w);
    int i, k, j, in = Inset(pw), fg = TUI_DEFAULT_COLOR, bg = pw->bg;
    if (strncmp(w->wc->cmdName, "ttk::", 5) == 0) {
        bg = TuiStyle_Color(TuiStyle_Name(w, ""), "-background", w->state, 0, NULL);
        fg = TuiStyle_Contrast(bg);
    }
    TuiDraw_Fill(d, 0, 0, w->w, w->h, fg, bg, 0);
    for (i = 0; i < pw->n - 1; i++) {
        int s = SashPos(pw, i);
        if (pw->v[i]->o.hide || NextPane(pw, i, 1) < 0) {
            continue;
        }
        for (k = 0; k < pw->sashwidth; k++) {
            for (j = in; j < (pw->vertical ? w->w : w->h) - in; j++) {
                if (pw->vertical) {
                    TuiDraw_Char(d, j, s + k, TuiGlyph(0x2500), fg, bg, 0);
                } else {
                    TuiDraw_Char(d, s + k, j, TuiGlyph(0x2502), fg, bg, 0);
                }
            }
        }
    }
    if (in) {
        TuiDraw_Box(d, 0, 0, w->w, w->h, pw->relief, fg, bg, 0);
    }
}

/* -------------------------------------------------------------- コマンド */

static int Usage(Tcl_Interp *interp, int n, Tcl_Obj *const objv[], const char *msg)
{
    TuiGet_Usage(interp, n, objv, msg);
    return TCL_ERROR;
}

/* winを区画として加える。位置はatの前。 */
static int AddPane(Tcl_Interp *interp, Win *w, Win *win, int at, int objc, Tcl_Obj *const objv[])
{
    Paned *pw = PW(w);
    Pane *p;
    int changed, code = TCL_OK;

    if (!IsTtk(w) && (win == w || (win->flags & WF_TOPLEVEL))) {
        Tcl_SetObjResult(interp, win == w ? Tcl_ObjPrintf("can't add %s to itself", w->path)
                                          : Tcl_ObjPrintf("can't add toplevel %s to %s", win->path, w->path));
        return TCL_ERROR;
    }
    if (win == w || TuiGeom_CheckMaster(interp, win, w) != TCL_OK) {
        Tcl_SetObjResult(interp, IsTtk(w) ? Tcl_ObjPrintf("can't add %s as slave of %s", win->path, w->path)
                                          : Tcl_ObjPrintf("can't add %s to %s", win->path, w->path));
        return TCL_ERROR;
    }
    p = NewPane(w, win);
    if (objc) {
        code = TuiSet_Configure(interp, &p->set, objc, objv, PaneApplied, p, &changed);
    }
    if (!IsTtk(w)) {
        TakeSize(p, objc, objv);
    }
    if (code == TCL_OK) {
        code = TuiGeom_Manage(interp, win, w, MGR_CONTAINER);
    }
    if (code != TCL_OK) {
        FreePane(p);
        return TCL_ERROR;
    }
    pw->v = (Pane **)ckrealloc((char *)pw->v, sizeof(Pane *) * (size_t)(pw->n + 1));
    if (at > pw->n) {
        at = pw->n;
    }
    memmove(pw->v + at + 1, pw->v + at, sizeof(Pane *) * (size_t)(pw->n - at));
    pw->v[at] = p;
    pw->n++;
    return TCL_OK;
}

static Tcl_Obj *PaneList(const Paned *pw)
{
    Tcl_Obj *l = Tcl_NewListObj(0, NULL);
    int i;
    for (i = 0; i < pw->n; i++) {
        Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj(pw->v[i]->win->path, -1));
    }
    return l;
}

static int GetSash(Tcl_Interp *interp, const Paned *pw, Tcl_Obj *o, int *i)
{
    if (Tcl_GetIntFromObj(interp, o, i) != TCL_OK) {
        return TCL_ERROR;
    }
    if (*i >= 0 && *i < pw->n - 1) {
        return TCL_OK;
    }
    Tcl_SetObjResult(interp, Tcl_NewStringObj("invalid sash index", -1));
    return TCL_ERROR;
}

static Tcl_Obj *Pair(int a, int b)
{
    return Tcl_ObjPrintf("%d %d", TUI_PXX(a), TUI_PXY(b));
}

/* ---- panedwindow ---- */

/* add / paneconfigure。どちらも、まだ区画でないウィンドウは加え、既にあれば設定を変える。 */
static int Configure(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[], int add)
{
    Paned *pw = PW(w);
    Tcl_Obj **rest;
    Win *win, *ref = NULL;
    int n, i, k, after = 0, nRest = 0, code = TCL_OK, changed, at;

    for (n = 1; n < objc && *Tcl_GetString(objv[n]) != '-'; n++) {
        if (!(win = TuiWin_FromObj(interp, w->app, objv[n]))) {
            return TCL_ERROR;
        }
    }
    if (n == 1) {
        return Usage(interp, 1, objv, add ? "widget ?widget ...?" : "pane ?option? ?value option value ...?");
    }
    if (!add && objc - n < 2) {
        Pane *p;
        if ((i = FindPane(pw, TuiWin_FromObj(interp, w->app, objv[1]))) < 0) {
            return TCL_OK;
        }
        p = pw->v[i];
        return TuiSet_Configure(interp, &p->set, objc - n, objv + n, PaneApplied, p, &changed);
    }
    /* -afterと-beforeは位置の指定なので、分けて扱う。 */
    rest = (Tcl_Obj **)ckalloc(sizeof(Tcl_Obj *) * (size_t)(objc + 1));
    for (i = n; i < objc; i++) {
        const char *s = Tcl_GetString(objv[i]);
        size_t len = strlen(s);
        if ((i - n) % 2 == 0 && i + 1 < objc && len > 1 &&
            (strncmp(s, "-after", len) == 0 || strncmp(s, "-before", len) == 0)) {
            after = s[1] == 'a';
            i++;
            ref = NULL;
            if (!*Tcl_GetString(objv[i])) {
                continue;
            }
            if (!(ref = TuiWin_FromObj(interp, w->app, objv[i]))) {
                code = TCL_ERROR;
                break;
            }
            if (FindPane(pw, ref) < 0) {
                Tcl_SetObjResult(interp, Tcl_ObjPrintf("window \"%s\" is not managed by %s", ref->path, w->path));
                code = TCL_ERROR;
                break;
            }
            continue;
        }
        rest[nRest++] = objv[i];
    }
    if (code == TCL_OK && nRest == 1) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("value for \"%s\" missing", Tcl_GetString(rest[0])));
        code = TCL_ERROR;
    }
    for (i = 1; i < n && code == TCL_OK; i++) {
        win = TuiWin_FromObj(interp, w->app, objv[i]);
        k = FindPane(pw, win);
        if (k < 0) {
            at = ref ? FindPane(pw, ref) + after : pw->n;
            code = AddPane(interp, w, win, at, nRest, rest);
        } else {
            if (nRest) {
                code = TuiSet_Configure(interp, &pw->v[k]->set, nRest, rest, PaneApplied, pw->v[k], &changed);
            }
            if (code == TCL_OK) {
                TakeSize(pw->v[k], nRest, rest);
            }
            if (code == TCL_OK && ref && ref != win) {
                at = FindPane(pw, ref) + after;
                Reorder(pw, k, at > k ? at - 1 : at);
            }
        }
        if (ref && after) {
            ref = win;   /* 続くウィンドウは、その後ろに並べる */
        }
    }
    ckfree((char *)rest);
    Refresh(w);
    Stack(pw);
    TuiApp_Relayout(w->app);
    return code;
}

static int SashCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"coord", "dragto", "mark", "place", NULL};

    enum { COORD, DRAGTO, MARK, PLACE };

    Paned *pw = PW(w);
    int k, i, x, y, pos;

    if (objc < 2) {
        return Usage(interp, 1, objv, "option ?arg ...?");
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    if (k == COORD ? objc != 3 : k == MARK ? objc != 3 && objc != 5 : objc != 5) {
        return Usage(interp, 2, objv, k == COORD ? "index" : k == MARK ? "index ?x y?" : "index x y");
    }
    if (GetSash(interp, pw, objv[2], &i) != TCL_OK) {
        return TCL_ERROR;
    }
    pos = SashPos(pw, i);
    if (k == COORD) {
        Tcl_SetObjResult(interp, pw->vertical ? Pair(Inset(pw), pos) : Pair(pos, Inset(pw)));
        return TCL_OK;
    }
    if (objc == 3) {
        Tcl_SetObjResult(interp, Pair(pw->v[i]->markX, pw->v[i]->markY));
        return TCL_OK;
    }
    if (TuiGet_Coord(interp, objv[3], 0, &x) != TCL_OK || TuiGet_Coord(interp, objv[4], 1, &y) != TCL_OK) {
        return TCL_ERROR;
    }
    if (k == PLACE) {
        MoveSash(w, i, (pw->vertical ? y : x) - pos);
    } else if (k == DRAGTO) {
        MoveSash(w, i, pw->vertical ? y - pw->v[i]->markY : x - pw->v[i]->markX);
    } else {
        pw->v[i]->markX = x;
        pw->v[i]->markY = y;
    }
    return TCL_OK;
}

static int Command(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"add",           "cget",  "configure", "forget", "identify", "panecget",
                                       "paneconfigure", "panes", "proxy",     "sash",   NULL};

    enum { ADD, CGET, CONFIGURE, FORGET, IDENTIFY, PANECGET, PANECONFIGURE, PANES, PROXY, SASH };

    static const char *const proxies[] = {"coord", "forget", "place", NULL};
    Paned *pw = PW(w);
    Win *win;
    int k, i, x, y;

    if (Tcl_GetIndexFromObj(interp, objv[0], subs, "command", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    switch (k) {
    case ADD:
    case PANECONFIGURE:
        return Configure(interp, w, objc, objv, k == ADD);
    case SASH:
        return SashCmd(interp, w, objc, objv);
    case FORGET:
        if (objc < 2) {
            return Usage(interp, 1, objv, "widget ?widget ...?");
        }
        for (i = 1; i < objc; i++) {
            if ((win = TuiWin_Find(w->app, Tcl_GetString(objv[i]))) != NULL && FindPane(pw, win) >= 0) {
                TuiGeom_Forget(win);
            }
        }
        return TCL_OK;
    case IDENTIFY:
        if (objc != 3) {
            return Usage(interp, 1, objv, "x y");
        }
        if (TuiGet_Coord(interp, objv[1], 0, &x) != TCL_OK || TuiGet_Coord(interp, objv[2], 1, &y) != TCL_OK) {
            return TCL_ERROR;
        }
        i = SashAt(w, x, y);
        if (i >= 0) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("%d sash", i));
        }
        return TCL_OK;
    case PANECGET:
        if (objc != 3) {
            return Usage(interp, 1, objv, "pane option");
        }
        if (!(win = TuiWin_FromObj(interp, w->app, objv[1]))) {
            return TCL_ERROR;
        }
        if ((i = FindPane(pw, win)) >= 0) {
            return TuiSet_Cget(interp, &pw->v[i]->set, objv[2]);
        }
        Tcl_SetObjResult(interp, Tcl_NewStringObj("not managed by this window", -1));
        return TCL_ERROR;
    case PANES:
        Tcl_SetObjResult(interp, PaneList(pw));
        return TCL_OK;
    case PROXY:   /* 境界は常に直接動くため、位置を覚えるだけ */
        if (objc < 2) {
            return Usage(interp, 1, objv, "option ?arg ...?");
        }
        if (Tcl_GetIndexFromObj(interp, objv[1], proxies, "option", 0, &i) != TCL_OK) {
            return TCL_ERROR;
        }
        if (i == 2) {
            if (objc != 4) {
                return Usage(interp, 2, objv, "x y");
            }
            if (TuiGet_Coord(interp, objv[2], 0, &x) != TCL_OK || TuiGet_Coord(interp, objv[3], 1, &y) != TCL_OK) {
                return TCL_ERROR;
            }
            pw->proxyX = pw->vertical ? Inset(pw) : x;
            pw->proxyY = pw->vertical ? y : Inset(pw);
        } else if (i == 0) {
            Tcl_SetObjResult(interp, Pair(pw->proxyX, pw->proxyY));
        }
        return TCL_OK;
    }
    return TCL_CONTINUE;
}

/* ---- ttk::panedwindow ---- */

static int GetPane(Tcl_Interp *interp, Win *w, Tcl_Obj *o, int *out)
{
    Paned *pw = PW(w);
    const char *s = Tcl_GetString(o);
    Win *win;
    int i;
    if (Tcl_GetIntFromObj(NULL, o, &i) == TCL_OK) {
        if (i >= 0 && i < pw->n) {
            *out = i;
            return TCL_OK;
        }
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("Slave index %d out of bounds", i));
    } else if (*s == '.' && (win = TuiWin_Find(w->app, s)) != NULL) {
        if ((*out = FindPane(pw, win)) >= 0) {
            return TCL_OK;
        }
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("%s is not managed by %s", s, w->path));
    } else {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("Invalid slave specification %s", s));
    }
    return TCL_ERROR;
}

static int TtkCommand(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"add",     "configure", "cget",  "forget",  "identify", "insert",
                                       "instate", "pane",      "panes", "sashpos", "state",    NULL};

    enum { ADD, CONFIGURE, CGET, FORGET, IDENTIFY, INSERT, INSTATE, PANE, PANES, SASHPOS, STATE };

    static const char *const whats[] = {"element", "sash", NULL};
    Paned *pw = PW(w);
    Win *win;
    int k, i, x, y, what = 1, changed, at = pw->n;

    if (Tcl_GetIndexFromObj(interp, objv[0], subs, "command", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    switch (k) {
    case STATE:
    case INSTATE:
        return TuiState_Command(interp, w, objc, objv);
    case ADD:
        if (objc < 2) {
            return Usage(interp, 1, objv, "window");
        }
        if (!(win = TuiWin_FromObj(interp, w->app, objv[1]))) {
            return TCL_ERROR;
        }
        if (FindPane(pw, win) >= 0) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("%s already added", win->path));
            return TCL_ERROR;
        }
        return AddPane(interp, w, win, pw->n, objc - 2, objv + 2);
    case INSERT:
        if (objc < 3) {
            return Usage(interp, 1, objv, "index slave ?-option value ...?");
        }
        if (!(win = TuiWin_FromObj(interp, w->app, objv[2]))) {
            return TCL_ERROR;
        }
        if (strcmp(Tcl_GetString(objv[1]), "end") != 0 && GetPane(interp, w, objv[1], &at) != TCL_OK) {
            return TCL_ERROR;
        }
        i = FindPane(pw, win);
        if (i < 0) {
            return AddPane(interp, w, win, at, objc - 3, objv + 3);
        }
        if (objc > 3 &&
            TuiSet_Options(interp, &pw->v[i]->set, objc - 3, objv + 3, PaneApplied, pw->v[i], &changed) != TCL_OK) {
            return TCL_ERROR;
        }
        Reorder(pw, i, at >= pw->n ? pw->n - 1 : at);
        TuiApp_Relayout(w->app);
        return TCL_OK;
    case FORGET:
        if (objc != 2) {
            return Usage(interp, 1, objv, "pane");
        }
        if (GetPane(interp, w, objv[1], &i) != TCL_OK) {
            return TCL_ERROR;
        }
        TuiGeom_Forget(pw->v[i]->win);
        return TCL_OK;
    case PANE:
        if (objc < 2) {
            return Usage(interp, 1, objv, "pane ?-option value ...?");
        }
        if (GetPane(interp, w, objv[1], &i) != TCL_OK) {
            return TCL_ERROR;
        }
        if (objc > 3) {
            TuiApp_Relayout(w->app);
        }
        return TuiSet_Options(interp, &pw->v[i]->set, objc - 2, objv + 2, PaneApplied, pw->v[i], &changed);
    case PANES:
        if (objc != 1) {
            return Usage(interp, 1, objv, "");
        }
        Tcl_SetObjResult(interp, PaneList(pw));
        return TCL_OK;
    case SASHPOS:
        if (objc < 2 || objc > 3) {
            return Usage(interp, 1, objv, "index ?newpos?");
        }
        if (Tcl_GetIntFromObj(interp, objv[1], &i) != TCL_OK) {
            return TCL_ERROR;
        }
        if (i < 0 || i >= pw->n - 1) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("sash index %d out of range", i));
            return TCL_ERROR;
        }
        if (objc == 3) {
            if (TuiGet_Coord(interp, objv[2], pw->vertical, &x) != TCL_OK) {
                return TCL_ERROR;
            }
            PushSash(w, i, x);
        }
        Tcl_SetObjResult(interp, Tcl_NewIntObj(SashPos(pw, i) * (pw->vertical ? tuiUnitH : tuiUnitW)));
        return TCL_OK;
    case IDENTIFY:
        if (objc < 3 || objc > 4) {
            return Usage(interp, 1, objv, "?what? x y");
        }
        if ((objc == 4 && Tcl_GetIndexFromObj(interp, objv[1], whats, "option", 0, &what) != TCL_OK) ||
            TuiGet_Coord(interp, objv[objc - 2], 0, &x) != TCL_OK ||
            TuiGet_Coord(interp, objv[objc - 1], 1, &y) != TCL_OK) {
            return TCL_ERROR;
        }
        i = SashAt(w, x, y);
        if (i >= 0) {
            Tcl_SetObjResult(interp, what ? Tcl_NewIntObj(i) : Tcl_NewStringObj("sash", -1));
        }
        return TCL_OK;
    }
    return TCL_CONTINUE;
}

/* -------------------------------------------------------- ウィジェット本体 */

static void Init(Win *w)
{
    Paned *pw = PW(w);
    pw->orient = pw->width = pw->height = "";
    pw->sashwidth = 1;
    pw->relief = RELIEF_FLAT;
    pw->bg = TUI_DEFAULT_COLOR;
    pw->v = (Pane **)ckalloc(sizeof(Pane *));
    w->container = &container;
}

static int Configured(Tcl_Interp *interp, Win *w)
{
    Paned *pw = PW(w);
    int vertical, ww, hh, i;
    if (TuiGet_Orient(interp, pw->orient, &vertical) != TCL_OK || Size(interp, pw->width, PX_W, &ww) != TCL_OK ||
        Size(interp, pw->height, PX_H, &hh) != TCL_OK) {
        return TCL_ERROR;
    }
    if (IsTtk(w) && w->cmd && vertical != pw->vertical) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj("attempt to change read-only option", -1));
        return TCL_ERROR;
    }
    if (vertical != pw->vertical) {
        for (i = 0; i < pw->n; i++) {
            pw->v[i]->base = -1;
        }
    }
    pw->vertical = vertical;
    pw->w = ww;
    pw->h = hh;
    return TCL_OK;
}

static void Release(Win *w)
{
    Paned *pw = PW(w);
    while (pw->n > 0) {
        FreePane(pw->v[--pw->n]);
    }
    ckfree((char *)pw->v);
}

/* clang-format off */
const WidgetClass tuiPanedClasses[] = {
    {"panedwindow", "Panedwindow", specs, sizeof(Paned), 0, Init, Configured, NULL, Display, Command,
     NULL, NULL, NULL, Release, NULL},
    {"ttk::panedwindow", "TPanedwindow", ttkSpecs, sizeof(Paned), 1, Init, Configured, NULL, Display, TtkCommand,
     NULL, NULL, NULL, Release, NULL},
    {NULL, NULL, NULL, 0, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL}
};
/* clang-format on */
