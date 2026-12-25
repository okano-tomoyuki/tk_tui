/*
 * tuitk_taskbar.c -- 端末の最下行の、窓の一覧
 *
 * 並べるのは、表示している窓と最小化した窓。ダイアログ(wm transient)と、隠した窓(wm withdraw)は並べない。
 * 既定は「自動」で、最小化した窓があるときか、並べる窓が2つ以上あるときだけ出す。
 */
#include <stdlib.h>
#include <string.h>
#include "tuitk_int.h"

enum { MAX_ITEMS = 64 };

int TuiTaskbar_Listed(Win *w)
{
    Top *t = w->top;
    return !(w->flags & WF_DEAD) && !t->withdrawn && !t->override && !t->transient;
}

/* 並べる窓を、作った順に集める。 */
static int Items(App *app, Win **items)
{
    Win *w;
    int n = 0, i, j;
    for (w = app->firstTop; w && n < MAX_ITEMS; w = w->top->next) {
        if (TuiTaskbar_Listed(w)) {
            items[n++] = w;
        }
    }
    for (i = 1; i < n; i++) {
        for (j = i; j > 0 && items[j - 1]->top->serial > items[j]->top->serial; j--) {
            Win *x = items[j];
            items[j] = items[j - 1];
            items[j - 1] = x;
        }
    }
    return n;
}

int TuiTaskbar_Shown(App *app)
{
    Win *items[MAX_ITEMS];
    int n, i;
    if (app->taskbar == TASKBAR_ON) {
        return 1;
    }
    if (app->taskbar == TASKBAR_OFF || !app->root) {
        return 0;
    }
    n = Items(app, items);
    for (i = 0; i < n; i++) {
        if (items[i]->top->iconic) {
            return 1;
        }
    }
    return n >= 2;
}

static const char *Title(Win *w)
{
    return w->top->title ? w->top->title : w->name;
}

/* 各項目の幅。題名の前後に空白を1つずつ置き、入り切らなければ同じ幅まで縮める。 */
static void Layout(App *app, int sw, Win **items, int n, int *x0, int *x1)
{
    int i, x = 0, width = n ? (sw - (n - 1)) / n : 0, cap = 24;
    if (width < cap) {
        cap = width;
    }
    for (i = 0; i < n; i++) {
        const char *t = Title(items[i]);
        int tw = TuiUtf_Width(t, (int)strlen(t)) + 2;
        if (tw > cap) {
            tw = cap;
        }
        if (tw < 3) {
            tw = 3;
        }
        x0[i] = x;
        x1[i] = x + tw < sw ? x + tw : sw;
        x = x1[i] + 1;
    }
    (void)app;
}

/* 右端に出す、tuitk::attachの知らせの幅(ASCIIだけ) */
static int NoteWidth(App *app, int sw)
{
    int w = (int)strlen(app->attachNote);
    return w < sw ? w : sw;
}

void TuiTaskbar_Draw(App *app, int sw, int sh)
{
    Win *items[MAX_ITEMS];
    int x0[MAX_ITEMS], x1[MAX_ITEMS], n, i, nw = NoteWidth(app, sw);
    Draw d;
    d.ox = 0;
    d.oy = sh - 1;
    d.x0 = 0;
    d.y0 = sh - 1;
    d.x1 = sw;
    d.y1 = sh;
    if (nw > 0) {
        /* つないでいることは、タスクバーを出していなくても、画面の右下に必ず出す */
        TuiDraw_Text(&d, sw - nw, 0, app->attachNote, nw, TUI_DEFAULT_COLOR, TUI_DEFAULT_COLOR, TUI_REVERSE | TUI_BOLD);
    }
    if (sh < 2 || !TuiTaskbar_Shown(app)) {
        return;
    }
    TuiDraw_Fill(&d, 0, 0, sw - nw, 1, TUI_DEFAULT_COLOR, TUI_DEFAULT_COLOR, TUI_REVERSE);
    n = Items(app, items);
    Layout(app, sw - nw, items, n, x0, x1);
    for (i = 0; i < n; i++) {
        Draw c = d;
        const char *t = Title(items[i]);
        int attr = items[i] == app->activeTop ? TUI_BOLD : items[i]->top->iconic ? TUI_REVERSE | TUI_DIM : TUI_REVERSE;
        if (x0[i] >= sw - nw) {
            break;
        }
        c.x1 = x1[i] - 1 > x0[i] + 1 ? x1[i] - 1 : x0[i] + 1;
        TuiDraw_Fill(&d, x0[i], 0, x1[i] - x0[i], 1, TUI_DEFAULT_COLOR, TUI_DEFAULT_COLOR, attr);
        TuiDraw_Text(&c, x0[i] + 1, 0, t, (int)strlen(t), TUI_DEFAULT_COLOR, TUI_DEFAULT_COLOR, attr);
    }
}

/* 最小化した窓は元に戻し、後ろの窓は手前に出し、手前の窓は最小化する(Windowsと同じ)。 */
void TuiTaskbar_Click(App *app, int x)
{
    Win *items[MAX_ITEMS];
    int x0[MAX_ITEMS], x1[MAX_ITEMS], n, i, sw, sh;
    TuiScreen_Size(&sw, &sh);
    sw -= NoteWidth(app, sw);
    n = Items(app, items);
    Layout(app, sw, items, n, x0, x1);
    for (i = 0; i < n; i++) {
        if (x < x0[i] || x >= x1[i]) {
            continue;
        }
        if (items[i] == app->activeTop && !items[i]->top->iconic) {
            TuiWm_Iconify(items[i]);
        } else {
            TuiWm_Show(items[i]);
        }
        return;
    }
}

/* 並べる順に、次(step=1)か前(step=-1)の窓へ移る。 */
static void Cycle(App *app, int step)
{
    Win *items[MAX_ITEMS];
    int n = Items(app, items), i, at = -1;
    if (n == 0) {
        return;
    }
    for (i = 0; i < n; i++) {
        if (items[i] == app->activeTop) {
            at = i;
        }
    }
    at = at < 0 ? 0 : (at + step + n) % n;
    TuiWm_Show(items[at]);
}

void TuiTaskbar_Init(App *app)
{
    const char *s = getenv("TUITK_TASKBAR");
    app->taskbar = s && strcmp(s, "on") == 0 ? TASKBAR_ON : s && strcmp(s, "off") == 0 ? TASKBAR_OFF : TASKBAR_AUTO;
}

/*
 * tuitk::taskbar ?auto|on|off?      出し方を調べる、変える
 * tuitk::taskbar items              並べている窓({パス 状態}の一覧。状態はactive、normal、iconic)
 * tuitk::taskbar next|prev          次・前の窓へ移る(F6、Shift+F6)
 */
int TuiTaskbar_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"auto", "on", "off", "items", "next", "prev", NULL};
    App *app = (App *)cd;
    int k;
    if (objc == 1) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj(subs[app->taskbar], -1));
        return TCL_OK;
    }
    if (objc != 2) {
        Tcl_WrongNumArgs(interp, 1, objv, "?auto|on|off|items|next|prev?");
        return TCL_ERROR;
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    if (k <= TASKBAR_OFF) {
        app->taskbar = k;
        if (app->root) {
            TuiApp_Relayout(app);
        }
    } else if (k == 3) {
        Win *items[MAX_ITEMS];
        int n = Items(app, items), i;
        Tcl_Obj *l = Tcl_NewListObj(0, NULL);
        for (i = 0; i < n; i++) {
            Tcl_Obj *e[2];
            e[0] = Tcl_NewStringObj(items[i]->path, -1);
            e[1] = Tcl_NewStringObj(items[i]->top->iconic        ? "iconic"
                                    : items[i] == app->activeTop ? "active"
                                                                 : "normal",
                                    -1);
            Tcl_ListObjAppendElement(NULL, l, Tcl_NewListObj(2, e));
        }
        Tcl_SetObjResult(interp, l);
    } else {
        Cycle(app, k == 4 ? 1 : -1);
    }
    return TCL_OK;
}
