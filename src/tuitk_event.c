/* tuitk_event.c -- 端末入力の配送、フォーカス、グラブ */
#include <stdlib.h>
#include <string.h>
#include "tuitk_int.h"

#define DOUBLE_CLICK_MS 500

void TuiEvent_Simple(Win *w, EvType type)
{
    Ev ev;
    memset(&ev, 0, sizeof ev);
    ev.type = type;
    ev.rootX = w->app->ptrX;
    ev.rootY = w->app->ptrY;
    TuiBind_Dispatch(w, &ev);
}

void TuiEvent_Virtual(Win *w, const char *name)
{
    Ev ev;
    memset(&ev, 0, sizeof ev);
    ev.type = EV_VIRTUAL;
    strncpy(ev.name, name, sizeof ev.name - 1);
    ev.rootX = w->app->ptrX;
    ev.rootY = w->app->ptrY;
    TuiBind_Dispatch(w, &ev);
}

/* ------------------------------------------------------------ フォーカス */

static void ChangeFocus(App *app, Win *w)
{
    Win *old = app->focus;
    if (old == w) {
        return;
    }
    app->focus = w;
    TuiApp_Redraw(app);
    if (old && !(old->flags & WF_DEAD)) {
        old->state &= ~(unsigned)ST_FOCUS;
        if (old->wc->focused) {
            old->wc->focused(old, 0);
        }
        TuiEvent_Simple(old, EV_FOCUSOUT);
    }
    /* FocusOutの処理中に別のウィンドウへ移ったら、そちらを優先する。 */
    if (w && app->focus == w && !(w->flags & WF_DEAD)) {
        w->state |= ST_FOCUS;
        if (w->wc->focused) {
            w->wc->focused(w, 1);
        }
        TuiEvent_Simple(w, EV_FOCUSIN);
    }
}

void TuiFocus_Activate(App *app, Win *top)
{
    if (!top) {
        Win *t;
        for (t = app->firstTop; t; t = t->top->next) {
            if ((t->flags & WF_MAPPED) && !(t->flags & WF_DEAD) && !t->top->override) {
                top = t;
            }
        }
    }
    app->activeTop = top;
    if (!app->unfocused) {
        ChangeFocus(app, top ? (top->top->focus ? top->top->focus : top) : NULL);
    }
    TuiApp_Redraw(app);   /* 端末の題名が変わる */
}

void TuiFocus_Set(App *app, Win *w)
{
    Win *t = TuiWin_Top(w);
    t->top->focus = w;
    app->activeTop = t;
    /* 端末がフォーカスを失っている間は、戻ったときのフォーカス先として覚えるだけ(Tkと同じ) */
    if (!app->unfocused) {
        ChangeFocus(app, w);
    }
    TuiApp_Redraw(app);
}

void TuiFocus_App(App *app, int has)
{
    if (app->unfocused == !has) {
        return;
    }
    app->unfocused = !has;
    if (has) {
        TuiFocus_Activate(app, app->activeTop);
    } else {
        ChangeFocus(app, NULL);
    }
}

/* wが破棄されたときの後始末。呼び出し時点でwは木から外れている。 */
void TuiFocus_Forget(App *app, Win *w)
{
    if (app->titleClickWin == w) {
        app->titleClickWin = NULL;
    }
    if (app->activeTop == w) {
        app->activeTop = NULL;
        if (app->focus == w) {
            app->focus = NULL;
        }
        if (app->root && !(app->root->flags & WF_DEAD)) {
            TuiFocus_Activate(app, NULL);
        }
    } else if (app->focus == w) {
        app->focus = NULL;
        if (app->activeTop && !(app->activeTop->flags & WF_DEAD)) {
            ChangeFocus(app, app->activeTop);
        }
    }
}

int TuiFocus_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const opts[] = {"-displayof", "-force", "-lastfor", NULL};
    App *app = (App *)cd;
    Win *w;
    int k;

    if (objc == 1) {
        if (app->focus) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj(app->focus->path, -1));
        }
        return TCL_OK;
    }
    if (objc == 2) {
        const char *s = Tcl_GetString(objv[1]);
        if (!*s) {
            return TCL_OK;
        }
        if (*s == '.') {
            if (!(w = TuiWin_FromObj(interp, app, objv[1]))) {
                return TCL_ERROR;
            }
            TuiFocus_Set(app, w);
            return TCL_OK;
        }
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], opts, "option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    if (objc != 3) {
        Tcl_WrongNumArgs(interp, 2, objv, "window");
        return TCL_ERROR;
    }
    if (k == 1 && !*Tcl_GetString(objv[2])) {
        return TCL_OK;
    }
    if (!(w = TuiWin_FromObj(interp, app, objv[2]))) {
        return TCL_ERROR;
    }
    if (k == 1) {
        TuiFocus_Set(app, w);
    } else if (k == 0) {
        if (app->focus) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj(app->focus->path, -1));
        }
    } else {
        Win *t = TuiWin_Top(w);
        Tcl_SetObjResult(interp, Tcl_NewStringObj((t->top->focus ? t->top->focus : t)->path, -1));
    }
    return TCL_OK;
}

/* -------------------------------------------------------------- グラブ */

int TuiGrab_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"current", "release", "set", "status", NULL};

    enum { CURRENT, RELEASE, SET, STATUS };

    App *app = (App *)cd;
    int k = SET, i = 1, global = 0;
    Win *w;

    if (objc < 2) {
        Tcl_WrongNumArgs(interp, 1, objv, "?-global? window");
        return TCL_ERROR;
    }
    if (Tcl_GetString(objv[1])[0] != '.' && strcmp(Tcl_GetString(objv[1]), "-global") != 0) {
        if (Tcl_GetIndexFromObj(interp, objv[1], subs, "option", 0, &k) != TCL_OK) {
            return TCL_ERROR;
        }
        i = 2;
    }
    if (k == CURRENT) {
        if (app->grab) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj(app->grab->path, -1));
        }
        return TCL_OK;
    }
    if (k == SET && i < objc && strcmp(Tcl_GetString(objv[i]), "-global") == 0) {
        global = 1;
        i++;
    }
    if (i != objc - 1) {
        Tcl_WrongNumArgs(interp, 2, objv, "window");
        return TCL_ERROR;
    }
    if (k == RELEASE) {
        /* 既に無いウィンドウの解放はエラーにしない(Tkと同じ)。 */
        w = TuiWin_Find(app, Tcl_GetString(objv[i]));
        if (w && app->grab == w) {
            app->grab = NULL;
        }
        return TCL_OK;
    }
    if (!(w = TuiWin_FromObj(interp, app, objv[i]))) {
        return TCL_ERROR;
    }
    if (k == STATUS) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj(app->grab != w ? "none" : app->grabGlobal ? "global" : "local", -1));
        return TCL_OK;
    }
    if (app->layoutDirty && TuiApp_Screen(app, interp) == TCL_OK) {
        TuiGeom_Update(app);
    }
    if ((w->flags & WF_DEAD) || !TuiWin_Viewable(w)) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj("grab failed: window not viewable", -1));
        return TCL_ERROR;
    }
    app->grab = w;
    app->grabGlobal = global;
    return TCL_OK;
}

/* ---------------------------------------------------------- 入力の配送 */

void TuiEvent_Key(App *app, Win *w, const char *keysym, unsigned int ch, unsigned int mods, int release)
{
    Ev ev;
    char buf[16];
    memset(&ev, 0, sizeof ev);
    ev.type = release ? EV_KEYREL : EV_KEY;
    ev.count = 1;
    ev.ch = ch;
    ev.state = mods | app->buttons;
    strncpy(ev.name, ch ? TuiKeysym_FromChar(ch, buf) : keysym, sizeof ev.name - 1);
    ev.rootX = app->ptrX;
    ev.rootY = app->ptrY;
    TuiBind_Dispatch(w, &ev);
}

static void Pointer(App *app, Win *w, EvType type, const TuiInput *in, int count)
{
    Ev ev;
    if (!w || (w->flags & WF_DEAD)) {
        return;
    }
    memset(&ev, 0, sizeof ev);
    ev.type = type;
    ev.button = in->button;
    ev.delta = in->delta;
    ev.state = in->mods | app->buttons;
    ev.count = count;
    ev.rootX = in->x;
    ev.rootY = in->y;
    TuiBind_Dispatch(w, &ev);
}

static void TrackPointer(App *app, Win *w, const TuiInput *in)
{
    Win *old = app->pointerWin;
    if (old == w) {
        return;
    }
    app->pointerWin = w;
    Pointer(app, old, EV_LEAVE, in, 0);
    if (app->pointerWin == w) {
        Pointer(app, w, EV_ENTER, in, 0);
    }
}

static int ElapsedMs(const Tcl_Time *a, const Tcl_Time *b)
{
    long s = (long)(b->sec - a->sec);
    if (s < 0 || s > 60) {
        return 60000;
    }
    return (int)(s * 1000 + (b->usec - a->usec) / 1000);
}

/* 窓の枠をつかんだときに、大きさを変えられる向き(1:幅、2:高さ)。 */
static int ResizeEdges(const Win *w, const TuiInput *in)
{
    int edges = 0;
    if (in->x == w->x + w->w && w->top->resizableW) {
        edges |= 1;
    }
    if (in->y == w->y + w->h && w->top->resizableH) {
        edges |= 2;
    }
    /* 角の近くは、下端を少し手前で押しても両方を変えられるようにする。 */
    if ((edges & 2) && in->x == w->x + w->w - 1 && w->top->resizableW) {
        edges |= 1;
    }
    return edges;
}

static void DragResize(App *app, Win *w, const TuiInput *in)
{
    Top *t = w->top;
    int ww = in->x + app->dragX - w->x, hh = in->y + app->dragY - w->y;
    /* 左上を動かさない。中央に置かれた窓なども、今の位置に固定する。 */
    t->hasPos = 1;
    t->fromRight = t->fromBottom = 0;
    t->posX = w->x - 1;
    t->posY = w->y - 1 - (t->bar != NULL);
    /* 枠の"[x]"が隠れると閉じられなくなるので、幅は3桁を下回らせない。 */
    if (app->dragSize & 1) {
        t->userW = ww < t->minW ? t->minW : ww < 3 ? 3 : ww;
    }
    if (app->dragSize & 2) {
        t->userH = hh < t->minH ? t->minH : hh < 1 ? 1 : hh;
    }
    if (t->maxW && t->userW > t->maxW) {
        t->userW = t->maxW;
    }
    if (t->maxH && t->userH > t->maxH) {
        t->userH = t->maxH;
    }
    TuiApp_Relayout(app);
}

static void Mouse(App *app, const TuiInput *in)
{
    int title = 0, button = 0, sw, sh;
    Win *w = TuiWin_At(app, in->x, in->y, &title, &button), *top;

    app->ptrX = in->x;
    app->ptrY = in->y;
    if (w && app->grab && !TuiWin_Contains(app->grab, w)) {
        /* グラブ中の範囲外の操作は、Tkと同じくグラブしたウィンドウへ届ける。 */
        w = app->grab;
        title = button = 0;
    }
    if (app->dragTop) {
        Top *t = app->dragTop->top;
        if (in->type == TUI_IN_RELEASE) {
            app->dragTop = NULL;
        } else if (in->type == TUI_IN_MOTION && app->dragSize) {
            DragResize(app, app->dragTop, in);
        } else if (in->type == TUI_IN_MOTION) {
            t->hasPos = 1;
            t->fromRight = t->fromBottom = 0;
            t->posX = in->x - app->dragX;
            t->posY = in->y - app->dragY;
            TuiApp_Relayout(app);
        }
        return;
    }
    TuiScreen_Size(&sw, &sh);
    if (!w && in->y == sh - 1 && sh > 1 && TuiTaskbar_Shown(app)) {
        /* タスクバー。グラブ中(モーダルなダイアログを開いている間)は、他の窓へ移らせない。 */
        if (in->type == TUI_IN_PRESS && in->button == 1 && !app->grab) {
            TuiTaskbar_Click(app, in->x);
        }
        return;
    }
    switch (in->type) {
    case TUI_IN_PRESS: {
        Tcl_Time now;
        top = w ? TuiWin_Top(w) : NULL;
        if (top && !top->top->override && app->activeTop != top) {
            TuiWin_Restack(top, NULL, 1);
            TuiFocus_Activate(app, top);
        }
        if (!w || (w->flags & WF_DEAD)) {
            return;
        }
        if (title) {
            if (in->button != 1) {
                return;
            }
            if (button == WIN_CLOSE) {
                TuiWm_Close(w);
            } else if (button == WIN_ICONIFY) {
                TuiWm_Iconify(w);
            } else if (button == WIN_ZOOM) {
                TuiWm_ToggleZoom(w);
            } else if (in->y == w->y - 1 - (w->top->bar != NULL)) {
                /* 題名の行のダブルクリックで、最大化と元に戻すを切り替える。 */
                Tcl_GetTime(&now);
                if (app->titleClickWin == w && ElapsedMs(&app->titleClick, &now) <= DOUBLE_CLICK_MS &&
                    !w->top->transient && (w->top->resizableW || w->top->resizableH)) {
                    app->titleClickWin = NULL;
                    TuiWm_ToggleZoom(w);
                    return;
                }
                app->titleClickWin = w;
                app->titleClick = now;
                if (w->top->zoomed) {
                    return;   /* 最大化している間は動かさない */
                }
                app->dragTop = w;
                app->dragSize = 0;
                app->dragX = in->x - (w->x - 1);
                app->dragY = 0;
            } else if (!w->top->zoomed && (app->dragSize = ResizeEdges(w, in)) != 0) {
                app->dragTop = w;
                app->dragX = w->x + w->w - in->x;
                app->dragY = w->y + w->h - in->y;
            }
            return;
        }
        TrackPointer(app, w, in);
        Tcl_GetTime(&now);
        if (in->button == app->clickButton && in->x == app->clickX && in->y == app->clickY &&
            ElapsedMs(&app->clickTime, &now) <= DOUBLE_CLICK_MS) {
            app->clickCount++;
        } else {
            app->clickCount = 1;
        }
        app->clickButton = in->button;
        app->clickX = in->x;
        app->clickY = in->y;
        app->clickTime = now;
        if (w->flags & WF_DEAD) {
            return;
        }
        app->pressWin = w;
        Pointer(app, w, EV_BUTTON, in, app->clickCount);
        app->buttons |= TUI_BUTTON_MASK(in->button);
        break;
    }
    case TUI_IN_RELEASE: {
        Win *target = app->pressWin ? app->pressWin : w;
        if (!(app->buttons & TUI_BUTTON_MASK(in->button))) {
            return;
        }
        app->pressWin = NULL;
        Pointer(app, target, EV_BUTTONREL, in, 1);
        app->buttons &= ~TUI_BUTTON_MASK(in->button);
        break;
    }
    case TUI_IN_MOTION:
        if (title) {
            w = NULL;
        }
        TrackPointer(app, app->pressWin && w != app->pressWin ? NULL : w, in);
        Pointer(app, app->pressWin ? app->pressWin : w, EV_MOTION, in, 1);
        break;
    case TUI_IN_WHEEL:
        if (!title) {
            Pointer(app, w, EV_WHEEL, in, 1);
        }
        break;
    default:
        break;
    }
}

/* 端末の貼り付け。中身をクリップボードに置き、手前の部品に<<Paste>>を送る(library/tuitk.tcl)。 */
static void Paste(App *app, const char *text)
{
    Tcl_Interp *interp = app->interp;
    Tcl_Obj *cmd[2];
    int code;
    cmd[0] = Tcl_NewStringObj("::tk::TuiPaste", -1);
    cmd[1] = Tcl_NewStringObj(text, -1);
    Tcl_IncrRefCount(cmd[0]);
    Tcl_IncrRefCount(cmd[1]);
    Tcl_Preserve(interp);
    code = Tcl_EvalObjv(interp, 2, cmd, TCL_EVAL_GLOBAL);
    if (code != TCL_OK) {
        Tcl_BackgroundException(interp, code);
    }
    Tcl_Release(interp);
    Tcl_DecrRefCount(cmd[0]);
    Tcl_DecrRefCount(cmd[1]);
}

void TuiEvent_Input(App *app, const TuiInput *in)
{
    if (in->type == TUI_IN_PASTE) {
        if (app->unfocused && app->root) {
            TuiFocus_App(app, 1);
        }
        if (app->root && in->text) {
            Paste(app, in->text);
        }
        free(in->text);
        return;
    }
    /* 入力は最新の配置に対して解釈する。 */
    if (app->layoutDirty) {
        TuiGeom_Update(app);
    }
    if (!app->root) {
        return;
    }
    if (in->type == TUI_IN_FOCUS) {
        TuiFocus_App(app, in->button);
        return;
    }
    if (app->unfocused) {
        /* フォーカスの知らせが抜けても、キーを失わないように、操作が届いたらフォーカスがあるとみなす */
        if (in->type == TUI_IN_KEYUP) {
            return;
        }
        if (in->type == TUI_IN_KEY || in->type == TUI_IN_PRESS) {
            TuiFocus_App(app, 1);
        }
    }
    if (in->type == TUI_IN_RESIZE) {
        TuiScreen_Resized();
        TuiApp_Relayout(app);
    } else if (in->type == TUI_IN_KEY || in->type == TUI_IN_KEYUP) {
        Win *w = app->focus ? app->focus : app->root;
        if (app->grab && !TuiWin_Contains(app->grab, w)) {
            w = app->grab;
        }
        TuiEvent_Key(app, w, in->keysym, in->ch, in->mods, in->type == TUI_IN_KEYUP);
    } else {
        Mouse(app, in);
    }
}
