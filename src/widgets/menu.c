/*
 * menu.c -- menu
 *
 * ポップアップは枠の無いトップレベル、メニューバーはトップレベルの子ウィンドウとして表す。
 * メニューバーは、元のメニューと項目(Model)を共有する。
 * 開閉やキー操作の流れはlibrary/tuitk.tclにある。
 */
#include <stdio.h>
#include <string.h>
#include "../tuitk_int.h"

enum { KIND_POPUP, KIND_BAR };

enum { CASCADE, CHECK, COMMAND, RADIO, SEPARATOR, TEAROFF };

static const char *const typeNames[] = {"cascade",   "checkbutton", "command", "radiobutton",
                                        "separator", "tearoff",     NULL};

typedef struct Entry {
    /* オプション(OptSetのrecとして扱うため、先頭に置く) */
    const char *label, *accel, *command, *menu, *variable, *value, *onvalue, *offvalue, *image, *selectimage, *compound;
    int underline, fg, bg, activeFg, activeBg, attr;
    /* オプション以外 */
    int type, selected;
    unsigned state;
    OptSet set;
    VarLink link;
} Entry;

typedef struct Model {
    Entry **v;
    int n, cap, refs;
    Win *owner;               /* 変数の監視を受け持つ、元のメニュー */
    struct Menu *users;
} Model;

typedef struct Menu {
    const char *postcommand;
    int tearoff, bd, relief, fg, bg, activeFg, activeBg, disabledFg, attr;
    Win *win;
    Model *m;
    struct Menu *nextUser;
    int active, top;          /* activeは-1で無し。topは画面に入り切らないときの先頭行 */
} Menu;

#define OFF(f) ((int)offsetof(Menu, f))
#define EOFF(f) ((int)offsetof(Entry, f))
#define END {NULL, NULL, NULL, NULL, OPT_STRING, -1}

/* clang-format off */
static const OptSpec menuSpecs[] = {
    {"-activebackground", "activeBackground", "Foreground", "default", OPT_COLOR, OFF(activeBg)},
    {"-activeborderwidth", "activeBorderWidth", "BorderWidth", "0", OPT_PIXELS, -1},
    {"-activeforeground", "activeForeground", "Background", "default", OPT_COLOR, OFF(activeFg)},
    {"-background", "background", "Background", "default", OPT_COLOR, OFF(bg)},
    {"-bd", "-borderwidth", "", "", OPT_SYNONYM, -1},
    {"-bg", "-background", "", "", OPT_SYNONYM, -1},
    {"-borderwidth", "borderWidth", "BorderWidth", "1", OPT_PIXELS, OFF(bd)},
    {"-cursor", "cursor", "Cursor", "", OPT_STRING, -1},
    {"-disabledforeground", "disabledForeground", "DisabledForeground", "default", OPT_COLOR, OFF(disabledFg)},
    {"-fg", "-foreground", "", "", OPT_SYNONYM, -1},
    {"-font", "font", "Font", "TkMenuFont", OPT_FONT, OFF(attr)},
    {"-foreground", "foreground", "Foreground", "default", OPT_COLOR, OFF(fg)},
    {"-postcommand", "postCommand", "Command", "", OPT_STRING, OFF(postcommand)},
    {"-relief", "relief", "Relief", "raised", OPT_RELIEF, OFF(relief)},
    {"-selectcolor", "selectColor", "Background", "default", OPT_COLOR, -1},
    {"-takefocus", "takeFocus", "TakeFocus", "0", OPT_STRING, -1},
    {"-tearoff", "tearOff", "TearOff", "1", OPT_BOOL, OFF(tearoff)},
    {"-tearoffcommand", "tearOffCommand", "TearOffCommand", "", OPT_STRING, -1},
    {"-title", "title", "Title", "", OPT_STRING, -1},
    {"-type", "type", "Type", "normal", OPT_STRING, -1},
    END
};
/* clang-format on */

#define BACKGROUND {"-background", "", "", "", OPT_COLOR, EOFF(bg)}
/* clang-format off */
#define COMMON \
    {"-activebackground", "", "", "", OPT_COLOR, EOFF(activeBg)}, \
    {"-activeforeground", "", "", "", OPT_COLOR, EOFF(activeFg)}, \
    {"-accelerator", "", "", "", OPT_STRING, EOFF(accel)}, \
    BACKGROUND, \
    {"-bitmap", "", "", "", OPT_STRING, -1}, \
    {"-columnbreak", "", "", "0", OPT_BOOL, -1}, \
    {"-command", "", "", "", OPT_STRING, EOFF(command)}, \
    {"-compound", "compound", "Compound", "none", OPT_COMPOUND, EOFF(compound)}, \
    {"-font", "", "", "", OPT_FONT, EOFF(attr)}, \
    {"-foreground", "", "", "", OPT_COLOR, EOFF(fg)}, \
    {"-hidemargin", "", "", "0", OPT_BOOL, -1}, \
    {"-image", "", "", "", OPT_IMAGE, EOFF(image)}, \
    {"-label", "", "", "", OPT_STRING, EOFF(label)}, \
    {"-state", "", "", "normal", OPT_STATE, STATES_ACTIVE}, \
    {"-underline", "", "", "-1", OPT_INT, EOFF(underline)}
/* clang-format on */
/* clang-format off */
#define SELECTOR \
    {"-indicatoron", "", "", "1", OPT_BOOL, -1}, \
    {"-selectcolor", "", "", "", OPT_COLOR, -1}, \
    {"-selectimage", "", "", "", OPT_IMAGE, EOFF(selectimage)}
/* clang-format on */

static const OptSpec cascadeSpecs[] = {{"-menu", "", "", "", OPT_STRING, EOFF(menu)}, COMMON, END};
static const OptSpec commandSpecs[] = {COMMON, END};
static const OptSpec separatorSpecs[] = {BACKGROUND, END};
/* clang-format off */
static const OptSpec checkSpecs[] = {
    SELECTOR,
    {"-offvalue", "", "", "0", OPT_STRING, EOFF(offvalue)},
    {"-onvalue", "", "", "1", OPT_STRING, EOFF(onvalue)},
    {"-variable", "", "", "", OPT_STRING, EOFF(variable)},
    COMMON, END
};
/* clang-format on */
/* clang-format off */
static const OptSpec radioSpecs[] = {
    SELECTOR,
    {"-value", "", "", "", OPT_STRING, EOFF(value)},
    {"-variable", "", "", "selectedButton", OPT_STRING, EOFF(variable)},
    COMMON, END
};
/* clang-format on */
static const OptSpec *const entrySpecs[] = {cascadeSpecs, checkSpecs,     commandSpecs,
                                            radioSpecs,   separatorSpecs, separatorSpecs};

extern const WidgetClass tuiMenubarClass;

static int IsBar(const Win *w)
{
    return w->wc->kind == KIND_BAR;
}

static int Tear(const Model *m)
{
    return m->n > 0 && m->v[0]->type == TEAROFF;
}

static int TextW(const char *s)
{
    return TuiUtf_Width(s, (int)strlen(s));
}

/* ---------------------------------------------------------------- 項目 */

static void MeasureMenu(Win *w);

static void ModelChanged(Model *m)
{
    Menu *u;
    for (u = m->users; u; u = u->nextUser) {
        if (u->active >= m->n) {
            u->active = -1;
        }
        MeasureMenu(u->win);
        TuiApp_Relayout(u->win->app);
    }
}

static void UpdateSelected(Win *owner, const char *value)
{
    Model *m = ((Menu *)owner->rec)->m;
    int i;
    TUI_UNUSED(value);
    for (i = 0; i < m->n; i++) {
        Entry *e = m->v[i];
        const char *v;
        if (e->type != CHECK && e->type != RADIO) {
            continue;
        }
        v = *e->variable ? Tcl_GetVar(owner->app->interp, e->variable, TCL_GLOBAL_ONLY) : NULL;
        e->selected = v && strcmp(v, e->type == CHECK ? e->onvalue : e->value) == 0;
    }
    TuiApp_Redraw(owner->app);
}

static int EntryApplied(Tcl_Interp *interp, void *cd)
{
    Entry *e = (Entry *)cd;
    TUI_UNUSED(interp);
    if (e->type == CHECK && !*e->variable && *e->label) {
        TuiSet_Override(&e->set, "-variable", e->label);
    }
    return TCL_OK;
}

static void FreeEntry(Entry *e)
{
    TuiVar_Unlink(&e->link);
    TuiSet_Free(&e->set);
    ckfree((char *)e);
}

static int ConfigureEntry(Tcl_Interp *interp, Model *m, Entry *e, int objc, Tcl_Obj *const objv[])
{
    int changed;
    if (TuiSet_Configure(interp, &e->set, objc, objv, EntryApplied, e, &changed) != TCL_OK) {
        return TCL_ERROR;
    }
    if (!changed) {
        return TCL_OK;
    }
    if (e->type == CHECK || e->type == RADIO) {
        /* 変数が無ければ、Tkと同じく「選ばれていない」値で作る。 */
        TuiVar_Link(&e->link, m->owner, e->variable, UpdateSelected);
        if (*e->variable && !Tcl_GetVar(interp, e->variable, TCL_GLOBAL_ONLY) &&
            TuiVar_Set(&e->link, e->type == CHECK ? e->offvalue : "") != TCL_OK) {
            return TCL_ERROR;
        }
        UpdateSelected(m->owner, NULL);
    }
    ModelChanged(m);
    return TCL_OK;
}

static Entry *InsertEntry(Tcl_Interp *interp, Model *m, int at, int type)
{
    Entry *e = (Entry *)ckalloc(sizeof *e);
    Menu *u;
    memset(e, 0, sizeof *e);
    e->label = e->accel = e->command = e->menu = e->variable = e->value = e->onvalue = e->offvalue = "";
    e->image = e->selectimage = e->compound = "";
    e->underline = -1;
    e->fg = e->bg = e->activeFg = e->activeBg = TUI_DEFAULT_COLOR;
    e->type = type;
    e->set.specs = entrySpecs[type];
    e->set.rec = e;
    e->set.recSize = offsetof(Entry, type);
    e->set.state = &e->state;
    TuiSet_Init(interp, &e->set);
    if (m->n == m->cap) {
        m->cap = m->cap ? m->cap * 2 : 8;
        m->v = (Entry **)ckrealloc((char *)m->v, sizeof(Entry *) * (size_t)m->cap);
    }
    memmove(m->v + at + 1, m->v + at, sizeof(Entry *) * (size_t)(m->n - at));
    m->v[at] = e;
    m->n++;
    for (u = m->users; u; u = u->nextUser) {
        if (u->active >= at) {
            u->active++;
        }
    }
    return e;
}

static void DeleteEntries(Model *m, int from, int to)
{
    int i;
    Menu *u;
    for (i = from; i <= to; i++) {
        FreeEntry(m->v[i]);
    }
    memmove(m->v + from, m->v + to + 1, sizeof(Entry *) * (size_t)(m->n - to - 1));
    m->n -= to - from + 1;
    for (u = m->users; u; u = u->nextUser) {
        if (u->active > to) {
            u->active -= to - from + 1;
        } else if (u->active >= from) {
            u->active = -1;
        }
    }
    ModelChanged(m);
}

static void ReleaseModel(Menu *u)
{
    Model *m = u->m;
    Menu **pp;
    int i;
    if (!m) {
        return;
    }
    for (pp = &m->users; *pp && *pp != u; pp = &(*pp)->nextUser) {
    }
    if (*pp) {
        *pp = u->nextUser;
    }
    u->m = NULL;
    if (--m->refs > 0) {
        return;
    }
    for (i = 0; i < m->n; i++) {
        FreeEntry(m->v[i]);
    }
    if (m->v) {
        ckfree((char *)m->v);
    }
    ckfree((char *)m);
}

/* -------------------------------------------------------- ウィジェット本体 */

static void Init(Win *w)
{
    Menu *u = (Menu *)w->rec;
    u->win = w;
    u->active = -1;
    u->postcommand = "";
    u->fg = u->bg = u->activeFg = u->activeBg = u->disabledFg = TUI_DEFAULT_COLOR;
    if (IsBar(w)) {
        return;   /* メニューバーはTuiMenu_SyncBarsがModelをつなぐ */
    }
    u->m = (Model *)ckalloc(sizeof(Model));
    memset(u->m, 0, sizeof(Model));
    u->m->refs = 1;
    u->m->owner = w;
    u->m->users = u;
}

static int Configured(Tcl_Interp *interp, Win *w)
{
    Menu *u = (Menu *)w->rec, *o;
    if (IsBar(w) || !u->m) {
        return TCL_OK;
    }
    if (u->tearoff && !Tear(u->m)) {
        InsertEntry(interp, u->m, 0, TEAROFF);
    } else if (!u->tearoff && Tear(u->m)) {
        DeleteEntries(u->m, 0, 0);
    }
    for (o = u->m->users; o; o = o->nextUser) {   /* 色や書体はメニューバーにも反映する */
        o->fg = u->fg;
        o->bg = u->bg;
        o->activeFg = u->activeFg;
        o->activeBg = u->activeBg;
        o->disabledFg = u->disabledFg;
        o->attr = u->attr;
    }
    return TCL_OK;
}

static TuiImage *Image(const Entry *e)
{
    return TuiImage_Find(*e->selectimage && *e->image && e->selected ? e->selectimage : e->image);
}

static Compound Arrange(const Entry *e)
{
    return TuiImage_Compound(Image(e), 1, e->compound, TextW(e->label), 1);
}

typedef struct Columns {
    int ind, label, accel, arrow;
} Columns;

static Columns GetColumns(const Model *m)
{
    Columns c = {0, 0, 0, 0};
    int i, n;
    for (i = 0; i < m->n; i++) {
        const Entry *e = m->v[i];
        if (e->type == CHECK || e->type == RADIO) {
            c.ind = 4;
        }
        if (e->type == CASCADE) {
            c.arrow = 2;
        }
        if ((n = Arrange(e).w) > c.label) {
            c.label = n;
        }
        if ((n = TextW(e->accel)) > 0 && n + 2 > c.accel) {
            c.accel = n + 2;
        }
    }
    return c;
}

static int BarWidth(const Entry *e)
{
    return e->type >= SEPARATOR ? 0 : Arrange(e).w + 2;
}

static void MeasureMenu(Win *w)
{
    Menu *u = (Menu *)w->rec;
    int i;
    w->ownW = w->ownH = 1;
    if (!u->m) {
        return;
    }
    if (IsBar(w)) {
        for (i = 0; i < u->m->n; i++) {
            w->ownW += BarWidth(u->m->v[i]);
        }
    } else {
        Columns c = GetColumns(u->m);
        w->ownW = c.ind + c.label + c.accel + c.arrow + 4;
        w->ownH = u->m->n - Tear(u->m) + 2;
    }
}

static int BarX(const Model *m, int index)
{
    int i, x = 0;
    for (i = 0; i < index && i < m->n; i++) {
        x += BarWidth(m->v[i]);
    }
    return x;
}

static void DrawLabel(Draw *d, int x, int y, const Entry *e, int fg, int bg, int attr)
{
    const char *s = e->label, *p;
    unsigned int cp;
    Compound c = Arrange(e);
    if (c.image) {
        TuiImage_Draw(Image(e), 1, d, x + c.ix, y, fg, bg, attr);
    }
    if (!c.text) {
        return;
    }
    x += c.tx;
    TuiDraw_Text(d, x, y, s, (int)strlen(s), fg, bg, attr);
    if (e->underline < 0) {
        return;
    }
    p = TuiUtf_At(s, e->underline);
    if (!*p) {
        return;
    }
    TuiUtf_Next(p, s + strlen(s), &cp);
    TuiDraw_Char(d, x + TuiUtf_Width(s, (int)(p - s)), y, cp, fg, bg, attr | TUI_UNDERLINE);
}

static void Display(Win *w, Draw *d)
{
    Menu *u = (Menu *)w->rec;
    Model *m = u->m;
    Columns c;
    Draw cd = *d;
    int bar = IsBar(w), i, x = 0, rows;
    /* 色の指定が無いメニューバーは、内容と区別できるよう反転表示にする。 */
    int base = bar && u->bg < 0 && u->fg < 0 ? TUI_REVERSE : 0;

    if (!m) {
        return;
    }
    TuiDraw_Fill(d, 0, 0, w->w, w->h, u->fg, u->bg, base);
    c = GetColumns(m);
    rows = w->h - 2;
    if (!bar) {
        TuiDraw_Box(d, 0, 0, w->w, w->h, RELIEF_SOLID, u->fg, u->bg, 0);
        if (cd.y0 < d->oy + 1) {
            cd.y0 = d->oy + 1;
        }
        if (cd.y1 > d->oy + w->h - 1) {
            cd.y1 = d->oy + w->h - 1;
        }
    }
    for (i = Tear(m); i < m->n; i++) {
        const Entry *e = m->v[i];
        int y = bar ? 0 : 1 + i - Tear(m) - u->top, active = i == u->active, ex, ew;
        int fg = e->fg >= 0 ? e->fg : u->fg, bg = e->bg >= 0 ? e->bg : u->bg, attr = base | u->attr | e->attr;
        if (bar) {
            ex = x;
            ew = BarWidth(e);
            x += ew;
        } else {
            ex = 1;
            ew = w->w - 2;
        }
        if (e->type == SEPARATOR) {
            if (!bar) {
                for (ew = 0; ew < w->w; ew++) {
                    TuiDraw_Char(&cd, ew, y,
                                 TuiGlyph(ew == 0          ? 0x251C
                                          : ew == w->w - 1 ? 0x2524
                                                           : 0x2500),
                                 u->fg, bg, 0);
                }
            }
            continue;
        }
        if (e->state & ST_DISABLED) {
            if (u->disabledFg >= 0) {
                fg = u->disabledFg;
            } else {
                attr |= TUI_DIM;
            }
        }
        if (active) {
            int af = e->activeFg >= 0 ? e->activeFg : u->activeFg, ab = e->activeBg >= 0 ? e->activeBg : u->activeBg;
            if (af >= 0) {
                fg = af;
            }
            if (ab >= 0) {
                bg = ab;
                attr &= ~TUI_REVERSE;
            }
            if (af < 0 && ab < 0) {
                attr ^= TUI_REVERSE;
            }
        }
        TuiDraw_Fill(&cd, ex, y, ew, 1, fg, bg, attr);
        if (bar) {
            DrawLabel(&cd, ex + 1, y, e, fg, bg, attr);
            continue;
        }
        if (e->type == CHECK || e->type == RADIO) {
            TuiDraw_Text(&cd, 2, y, e->type == CHECK ? (e->selected ? "[x]" : "[ ]") : (e->selected ? "(*)" : "( )"), 3,
                         fg, bg, attr);
        }
        DrawLabel(&cd, 2 + c.ind, y, e, fg, bg, attr);
        TuiDraw_Text(&cd, w->w - 2 - c.arrow - TextW(e->accel), y, e->accel, (int)strlen(e->accel), fg, bg, attr);
        if (e->type == CASCADE) {
            TuiDraw_Char(&cd, w->w - 3, y, '>', fg, bg, attr);
        }
    }
    if (!bar && u->top > 0) {
        TuiDraw_Char(d, w->w - 2, 0, '^', u->fg, u->bg, 0);
    }
    if (!bar && u->top + rows < m->n - Tear(m)) {
        TuiDraw_Char(d, w->w - 2, w->h - 1, 'v', u->fg, u->bg, 0);
    }
}

/* ------------------------------------------------------------ コマンド */

/* 該当なしは-1(Tkの"none")。forInsertなら末尾の次も指せる。 */
static int GetIndex(Tcl_Interp *interp, Win *w, Tcl_Obj *obj, int forInsert, int *out)
{
    Menu *u = (Menu *)w->rec;
    Model *m = u->m;
    const char *s = Tcl_GetString(obj);
    int i, x, y = 0, n;

    if (strcmp(s, "active") == 0) {
        *out = u->active;
        return TCL_OK;
    }
    if (strcmp(s, "last") == 0 || strcmp(s, "end") == 0) {
        *out = m->n - (forInsert ? 0 : 1);
        return TCL_OK;
    }
    if (strcmp(s, "none") == 0) {
        *out = -1;
        return TCL_OK;
    }
    if (*s == '@' && (n = sscanf(s + 1, "%d,%d", &x, &y)) >= 1) {
        if (n == 1) {
            y = x;
            x = tuiUnitW;
        }
        x = TuiCell_At(x, 0);
        y = TuiCell_At(y, 1);
        *out = -1;
        if (IsBar(w)) {
            for (i = 0; i < m->n && y == 0; i++) {
                if (x >= BarX(m, i) && x < BarX(m, i + 1)) {
                    *out = i;
                }
            }
        } else if (x > 0 && x < w->w - 1 && y > 0 && y < w->h - 1) {
            i = y - 1 + u->top + Tear(m);
            if (i < m->n) {
                *out = i;
            }
        }
        return TCL_OK;
    }
    if (*s >= '0' && *s <= '9' && Tcl_GetIntFromObj(NULL, obj, &i) == TCL_OK) {
        if (i >= m->n) {
            i = m->n - (forInsert ? 0 : 1);
        }
        *out = i;
        return TCL_OK;
    }
    for (i = 0; i < m->n; i++) {
        if (m->v[i]->type < SEPARATOR && Tcl_StringMatch(m->v[i]->label, s)) {
            *out = i;
            return TCL_OK;
        }
    }
    Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad menu entry index \"%s\"", s));
    return TCL_ERROR;
}

static int Add(Tcl_Interp *interp, Win *w, int at, int objc, Tcl_Obj *const objv[])
{
    Model *m = ((Menu *)w->rec)->m;
    Entry *e;
    const char *s = Tcl_GetString(objv[0]);
    size_t len = strlen(s);
    int type, i;

    for (type = 0; type < TEAROFF; type++) {
        if (len && strncmp(typeNames[type], s, len) == 0) {
            break;
        }
    }
    if (type == TEAROFF || (len == 1 && *s == 'c')) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad menu entry type \"%s\": must be cascade, checkbutton, "
                                               "command, radiobutton, or separator",
                                               s));
        return TCL_ERROR;
    }
    if (at < Tear(m)) {
        at = Tear(m);
    }
    e = InsertEntry(interp, m, at, type);
    /* 引数が1つだけだと「問い合わせ」とみなされるので、ここで弾く。 */
    if (objc == 2) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("value for \"%s\" missing", Tcl_GetString(objv[1])));
    } else if (ConfigureEntry(interp, m, e, objc - 1, objv + 1) == TCL_OK) {
        Tcl_ResetResult(interp);
        if (e->type == CHECK || e->type == RADIO) {
            UpdateSelected(m->owner, NULL);
        }
        ModelChanged(m);
        return TCL_OK;
    }
    for (i = 0; i < m->n; i++) {
        if (m->v[i] == e) {
            DeleteEntries(m, i, i);
            break;
        }
    }
    return TCL_ERROR;
}

static int Invoke(Tcl_Interp *interp, Model *m, int index)
{
    Entry *e = m->v[index];
    Tcl_Obj *cmd;
    int code = TCL_OK;
    if (e->state & ST_DISABLED || e->type >= SEPARATOR) {
        return TCL_OK;
    }
    /* 変数の書き込みで項目が消えることがあるため、先に確保する。 */
    cmd = Tcl_NewStringObj(e->command, -1);
    Tcl_IncrRefCount(cmd);
    if (e->type == CHECK) {
        code = TuiVar_Set(&e->link, e->selected ? e->offvalue : e->onvalue);
    } else if (e->type == RADIO) {
        code = TuiVar_Set(&e->link, e->value);
    }
    if (code == TCL_OK && *Tcl_GetString(cmd)) {
        code = Tcl_EvalObjEx(interp, cmd, TCL_EVAL_GLOBAL);
    }
    Tcl_DecrRefCount(cmd);
    return code;
}

static void Activate(Win *w, int index)
{
    Menu *u = (Menu *)w->rec;
    int row, rows = w->h - 2;
    if (index >= 0 && (u->m->v[index]->type == SEPARATOR || (u->m->v[index]->state & ST_DISABLED))) {
        index = -1;
    }
    u->active = index;
    if (index >= 0 && !IsBar(w)) {
        row = index - Tear(u->m);
        if (row < u->top) {
            u->top = row;
        }
        if (rows > 0 && row >= u->top + rows) {
            u->top = row - rows + 1;
        }
    }
    TuiApp_Redraw(w->app);
}

/* 画面に収まる位置に開く。leftXは、右に入り切らないときに右端を合わせる位置(負なら使わない)。 */
static int Post(Tcl_Interp *interp, Win *w, int x, int y, int leftX, int aboveY)
{
    Menu *u = (Menu *)w->rec;
    App *app = w->app;
    int sw, sh, mw, mh;

    if (*u->postcommand) {
        Tcl_Obj *cmd = Tcl_NewStringObj(u->postcommand, -1);
        int code;
        Tcl_IncrRefCount(cmd);
        code = Tcl_EvalObjEx(interp, cmd, TCL_EVAL_GLOBAL);
        Tcl_DecrRefCount(cmd);
        if (code != TCL_OK) {
            return code;
        }
        Tcl_ResetResult(interp);
        if (w->flags & WF_DEAD) {
            return TCL_OK;
        }
    }
    if (u->m->n - Tear(u->m) == 0) {
        return TCL_OK;   /* 空のメニューは開かない */
    }
    if (TuiApp_Screen(app, interp) != TCL_OK) {
        return TCL_ERROR;
    }
    TuiScreen_Size(&sw, &sh);
    MeasureMenu(w);
    mw = w->ownW < sw ? w->ownW : sw;
    mh = w->ownH < sh ? w->ownH : sh;
    if (x + mw > sw) {
        x = leftX >= mw ? leftX - mw : sw - mw;
    }
    if (y + mh > sh) {
        y = aboveY >= mh ? aboveY - mh : sh - mh;
    }
    w->top->hasPos = 1;
    w->top->fromRight = w->top->fromBottom = 0;
    w->top->posX = x < 0 ? 0 : x;
    w->top->posY = y < 0 ? 0 : y;
    w->top->withdrawn = 0;
    u->active = -1;
    u->top = 0;
    TuiWin_Restack(w, NULL, 1);
    TuiApp_Relayout(app);
    TuiGeom_Update(app);
    return TCL_OK;
}

static int PostCascade(Tcl_Interp *interp, Win *w, int index)
{
    Menu *u = (Menu *)w->rec;
    const Entry *e = index >= 0 ? u->m->v[index] : NULL;
    Win *sub;
    int x, y;
    if (!e || e->type != CASCADE || (e->state & ST_DISABLED) || !*e->menu) {
        return TCL_OK;
    }
    sub = TuiWin_Find(w->app, e->menu);
    if (!sub || sub->wc != &tuiMenuClasses[0] || sub == w) {
        return TCL_OK;
    }
    TuiWin_RootPos(w, &x, &y);
    if (IsBar(w)) {
        return Post(interp, sub, x + BarX(u->m, index), y + 1, -1, y);
    }
    return Post(interp, sub, x + w->w, y + index - Tear(u->m) - u->top, x, -1);
}

static int Command(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"activate", "add",    "delete",    "entrycget", "entryconfigure",
                                       "index",    "insert", "invoke",    "post",      "postcascade",
                                       "type",     "unpost", "xposition", "yposition", NULL};

    enum {
        ACTIVATE,
        ADD,
        DELETE,
        ENTRYCGET,
        ENTRYCONFIGURE,
        INDEX,
        INSERT,
        INVOKE,
        POST,
        POSTCASCADE,
        TYPE,
        UNPOST,
        XPOSITION,
        YPOSITION
    };

    static const struct {
        int min, max;
        const char *usage;
    } args[] = {{2, 2, "index"},
                {2, 1 << 30, "type ?-option value ...?"},
                {2, 3, "first ?last?"},
                {3, 3, "index option"},
                {2, 1 << 30, "index ?-option value ...?"},
                {2, 2, "string"},
                {3, 1 << 30, "index type ?-option value ...?"},
                {2, 2, "index"},
                {3, 4, "x y ?index?"},
                {2, 2, "index"},
                {2, 2, "index"},
                {1, 1, NULL},
                {2, 2, "index"},
                {2, 2, "index"}};

    Menu *u = (Menu *)w->rec;
    Model *m = u->m;
    int k, i = 0, j, x, y;

    if (Tcl_GetIndexFromObj(interp, objv[0], subs, "option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    if (objc < args[k].min || objc > args[k].max) {
        TuiGet_Usage(interp, 1, objv, args[k].usage);
        return TCL_ERROR;
    }
    if (!m) {
        return TCL_OK;
    }
    switch (k) {
    case ADD:
        return Add(interp, w, m->n, objc - 1, objv + 1);
    case POST:
        if (TuiGet_Coord(interp, objv[1], 0, &x) != TCL_OK || TuiGet_Coord(interp, objv[2], 1, &y) != TCL_OK) {
            return TCL_ERROR;
        }
        return IsBar(w) ? TCL_OK : Post(interp, w, x, y, -1, -1);
    case UNPOST:
        if (IsBar(w)) {
            return TCL_OK;
        }
        w->top->withdrawn = 1;
        u->active = -1;
        TuiApp_Relayout(w->app);
        return TCL_OK;
    }
    if (GetIndex(interp, w, objv[1], k == INSERT, &i) != TCL_OK) {
        return TCL_ERROR;
    }
    switch (k) {
    case INDEX:
        if (i < 0) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj("none", -1));
        } else {
            Tcl_SetObjResult(interp, Tcl_NewIntObj(i));
        }
        return TCL_OK;
    case ACTIVATE:
        Activate(w, i);
        return TCL_OK;
    case INSERT:
        if (i < 0) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad index \"%s\"", Tcl_GetString(objv[1])));
            return TCL_ERROR;
        }
        return Add(interp, w, i, objc - 2, objv + 2);
    case DELETE:
        /* 範囲外の番号からの削除は、末尾に丸めずに無視する。 */
        if (Tcl_GetIntFromObj(NULL, objv[1], &j) == TCL_OK && j >= m->n) {
            return TCL_OK;
        }
        j = i;
        if (objc == 3 && GetIndex(interp, w, objv[2], 0, &j) != TCL_OK) {
            return TCL_ERROR;
        }
        /* 切り離し用の項目は、-tearoffが有効な間は消せない。 */
        if (i >= 0 && i < Tear(m) && u->tearoff) {
            i = 1;
        }
        if (i >= 0 && j >= i) {
            DeleteEntries(m, i, j);
        }
        return TCL_OK;
    }
    if (i < 0) {
        return TCL_OK;
    }
    switch (k) {
    case TYPE:
        Tcl_SetObjResult(interp, Tcl_NewStringObj(typeNames[m->v[i]->type], -1));
        return TCL_OK;
    case ENTRYCGET:
        return TuiSet_Cget(interp, &m->v[i]->set, objv[2]);
    case ENTRYCONFIGURE:
        return ConfigureEntry(interp, m, m->v[i], objc - 2, objv + 2);
    case INVOKE:
        return Invoke(interp, m, i);
    case POSTCASCADE:
        return PostCascade(interp, w, i);
    case XPOSITION:
        Tcl_SetObjResult(interp, Tcl_NewIntObj(TUI_PXX(IsBar(w) ? BarX(m, i) : 1)));
        return TCL_OK;
    case YPOSITION:
        Tcl_SetObjResult(interp, Tcl_NewIntObj(IsBar(w) ? 0 : TUI_PXY(1 + i - Tear(m) - u->top)));
        return TCL_OK;
    }
    return TCL_CONTINUE;
}

static void Destroy(Win *w)
{
    Menu *u = (Menu *)w->rec;
    int i;
    if (!u->m || u->m->owner != w) {
        return;
    }
    /* 項目を共有するメニューバーが残っていても、変数の監視はここで終える。 */
    for (i = 0; i < u->m->n; i++) {
        TuiVar_Unlink(&u->m->v[i]->link);
    }
}

static void Release(Win *w)
{
    ReleaseModel((Menu *)w->rec);
}

/* clang-format off */
const WidgetClass tuiMenuClasses[] = {
    {"menu", "Menu", menuSpecs, sizeof(Menu), KIND_POPUP, Init, Configured, MeasureMenu, Display, Command,
     Destroy, NULL, NULL, Release, NULL},
    {NULL, NULL, NULL, 0, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL}
};
/* clang-format on */
const WidgetClass tuiMenubarClass = {"menubar", "Menubar",  menuSpecs,   sizeof(Menu), KIND_BAR,
                                     Init,      Configured, MeasureMenu, Display,      Command,
                                     NULL,      NULL,       NULL,        Release,      NULL};

/* ---------------------------------------------------------- メニューバー */

static int SyncOne(App *app, Win *t)
{
    const char *name = TuiOpt_Get(t, "-menu");
    Win *src = name && *name ? TuiWin_Find(app, name) : NULL, *bar = t->top->bar;
    Menu *u, *o;
    Tcl_DString path;
    Tcl_InterpState saved;
    char *p;

    if (src && (src->wc != &tuiMenuClasses[0] || (src->flags & WF_DEAD))) {
        src = NULL;
    }
    if (bar) {
        if (src && ((Menu *)bar->rec)->m == ((Menu *)src->rec)->m) {
            return 0;
        }
        t->top->bar = NULL;
        TuiWin_Destroy(bar);
        return 1;   /* 破棄でスクリプトが動くため、最初からやり直す */
    }
    if (!src) {
        return 0;
    }
    Tcl_DStringInit(&path);
    if (t != app->root) {
        Tcl_DStringAppend(&path, t->path, -1);
    }
    Tcl_DStringAppend(&path, ".#", 2);
    Tcl_DStringAppend(&path, src->path + 1, -1);
    for (p = Tcl_DStringValue(&path) + Tcl_DStringLength(&path) - strlen(src->path) + 1; *p; p++) {
        if (*p == '.') {
            *p = '#';
        }
    }
    saved = Tcl_SaveInterpState(app->interp, TCL_OK);
    bar = TuiWin_Create(app->interp, app, Tcl_DStringValue(&path), &tuiMenubarClass, 0, NULL);
    Tcl_RestoreInterpState(app->interp, saved);
    Tcl_DStringFree(&path);
    if (!bar) {
        return 0;
    }
    u = (Menu *)bar->rec;
    o = (Menu *)src->rec;
    u->m = o->m;
    u->m->refs++;
    u->nextUser = u->m->users;
    u->m->users = u;
    u->fg = o->fg;
    u->bg = o->bg;
    u->activeFg = o->activeFg;
    u->activeBg = o->activeBg;
    u->disabledFg = o->disabledFg;
    u->attr = o->attr;
    MeasureMenu(bar);
    t->top->bar = bar;
    return 0;
}

void TuiMenu_SyncBars(App *app)
{
    Win *t;
    int guard;
    for (guard = 0; guard < 100; guard++) {
        int again = 0;
        for (t = app->root ? app->firstTop : NULL; t && !again; t = t->top->next) {
            again = SyncOne(app, t);
        }
        if (!again) {
            return;
        }
    }
}
