/* tuitk_app.c -- 初期化、ウィンドウ木、再描画の制御 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tuitk_int.h"
#include "backend/vtin.h"

#define ASSOC_KEY "tuitk"

static App *current;   /* 端末は1つしか無いため、画面を持つAppもプロセスに1つ */

App *TuiApp_Current(void)
{
    return current;
}

App *TuiApp_Get(Tcl_Interp *interp)
{
    return (App *)Tcl_GetAssocData(interp, ASSOC_KEY, NULL);
}

/* ---------------------------------------------------------------- 再描画 */

/* cを表示してよい範囲を、配置を決めているウィジェットの中だけに狭める。 */
static void ClipSlave(Win *c, int *x0, int *y0, int *x1, int *y1)
{
    int r[4], x, y;
    if (c->mgr != MGR_CONTAINER || !c->master->container->clip) {
        return;
    }
    c->master->container->clip(c->master, r);
    TuiWin_RootPos(c->master, &x, &y);
    if (*x0 < x + r[0]) {
        *x0 = x + r[0];
    }
    if (*y0 < y + r[1]) {
        *y0 = y + r[1];
    }
    if (*x1 > x + r[2]) {
        *x1 = x + r[2];
    }
    if (*y1 > y + r[3]) {
        *y1 = y + r[3];
    }
}

static void DrawWin(Win *w, Draw *d)
{
    Win *c;
    if (w->wc->display) {
        w->wc->display(w, d);
    }
    for (c = w->firstChild; c; c = c->next) {
        Draw cd;
        if ((c->flags & WF_TOPLEVEL) || !(c->flags & WF_MAPPED)) {
            continue;
        }
        cd.ox = d->ox + c->x;
        cd.oy = d->oy + c->y;
        cd.x0 = cd.ox > d->x0 ? cd.ox : d->x0;
        cd.y0 = cd.oy > d->y0 ? cd.oy : d->y0;
        cd.x1 = cd.ox + c->w < d->x1 ? cd.ox + c->w : d->x1;
        cd.y1 = cd.oy + c->h < d->y1 ? cd.oy + c->h : d->y1;
        ClipSlave(c, &cd.x0, &cd.y0, &cd.x1, &cd.y1);
        if (cd.x0 < cd.x1 && cd.y0 < cd.y1) {
            DrawWin(c, &cd);
        }
    }
}

static void DrawTop(App *app, Win *w, int sw, int sh)
{
    Draw d;
    int mb = w->top->bar ? 1 : 0;
    if (TuiWin_HasDecoration(w)) {
        Draw f;
        int attr = w == app->activeTop ? TUI_BOLD : TUI_DIM, tw = w->w + 2, room;
        const char *t = w->top->title ? w->top->title : w->name;
        f.ox = w->x - 1;
        f.oy = w->y - 1 - mb;
        f.x0 = f.ox > 0 ? f.ox : 0;
        f.y0 = f.oy > 0 ? f.oy : 0;
        f.x1 = f.ox + tw < sw ? f.ox + tw : sw;
        f.y1 = f.oy + w->h + 2 + mb < sh ? f.oy + w->h + 2 + mb : sh;
        TuiDraw_Box(&f, 0, 0, tw, w->h + 2 + mb, RELIEF_SOLID, TUI_DEFAULT_COLOR, TUI_DEFAULT_COLOR, attr);
        {
            int start;
            const char *b = TuiWin_Buttons(w, &start);
            room = start - 4;   /* 右端のボタンと、題名の前後の空白を除いた幅 */
            if (room > 0) {
                Draw td = f;
                if (td.ox + 3 + room < td.x1) {
                    td.x1 = td.ox + 3 + room;
                }
                TuiDraw_Char(&f, 2, 0, ' ', -1, -1, attr);
                room = TuiDraw_Text(&td, 3, 0, t, (int)strlen(t), -1, -1, attr);
                TuiDraw_Char(&f, 3 + room, 0, ' ', -1, -1, attr);
            }
            if (*b) {
                TuiDraw_Text(&f, start, 0, b, (int)strlen(b), -1, -1, attr);
            }
        }
    }
    d.ox = w->x;
    d.oy = w->y;
    d.x0 = w->x > 0 ? w->x : 0;
    d.y0 = w->y > 0 ? w->y : 0;
    d.x1 = w->x + w->w < sw ? w->x + w->w : sw;
    d.y1 = w->y + w->h < sh ? w->y + w->h : sh;
    DrawWin(w, &d);
    if (mb && w->y - 1 >= 0 && w->y - 1 < sh) {
        d.oy = d.y0 = w->y - 1;
        d.y1 = w->y;
        DrawWin(w->top->bar, &d);
    }
}

static void OnTerminalReady(void)
{
    TuiInput in;
    App *app = current;
    while (app && app == current && app->root && TuiScreen_Poll(&in)) {
        Tcl_Preserve(app);
        TuiEvent_Input(app, &in);
        Tcl_Release(app);
    }
}

/* 文字の幅が変わったので、各部品に文字の配置をやり直させる。 */
static void Remeasure(App *app, Win *w)
{
    Win *c;
    if (w->wc && w->wc->configured && !(w->flags & WF_DEAD)) {
        if (w->wc->configured(app->interp, w) != TCL_OK) {
            Tcl_ResetResult(app->interp);
        }
    }
    if (w->wc && w->wc->measure && !(w->flags & WF_DEAD)) {
        w->wc->measure(w);
    }
    for (c = w->firstChild; c; c = c->next) {
        Remeasure(app, c);
    }
}

/* tuitk::ambiguous ?1|2?  曖昧な幅の文字を何桁とみなすか。変えると、配置をやり直す */
static int AmbiguousCmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    App *app = (App *)cd;
    int width;
    if (objc > 2) {
        Tcl_WrongNumArgs(interp, 1, objv, "?1|2?");
        return TCL_ERROR;
    }
    if (objc == 2) {
        if (Tcl_GetIntFromObj(interp, objv[1], &width) != TCL_OK) {
            return TCL_ERROR;
        }
        if (width != 1 && width != 2) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj("width must be 1 or 2", -1));
            return TCL_ERROR;
        }
        if (width == TuiUtf_Ambiguous()) {
            TuiScreen_ChooseAmbiguous(width);
        } else {
            TuiScreen_ChooseAmbiguous(width);
            if (app->root) {
                Remeasure(app, app->root);
                app->styleDirty = 1;
                TuiApp_Relayout(app);
            }
        }
    }
    Tcl_SetObjResult(interp, Tcl_NewIntObj(TuiUtf_Ambiguous()));
    return TCL_OK;
}

int TuiApp_Screen(App *app, Tcl_Interp *interp)
{
    int before = TuiUtf_Ambiguous();
    if (TuiScreen_Started()) {
        return TCL_OK;
    }
    if (TuiScreen_Ensure(interp, OnTerminalReady) != TCL_OK) {
        return TCL_ERROR;
    }
    if (TuiUtf_Ambiguous() != before && app->root) {
        Remeasure(app, app->root);
        app->styleDirty = 1;   /* ttkの部品は、measureで大きさを決め直す */
    }
    TuiApp_Relayout(app);
    return TCL_OK;
}

static void UpdateIdle(ClientData cd)
{
    App *app = (App *)cd;
    Win *w;
    int sw, sh;

    app->idlePending = 0;
    if (!app->root) {
        return;
    }
    if (!TuiScreen_Started() && TuiApp_Screen(app, app->interp) != TCL_OK) {
        /* 画面を開けなければ続行しても何も表示できない。Tkの"no display"に相当する。 */
        fprintf(stderr, "%s\n", Tcl_GetStringResult(app->interp));
        Tcl_ResetResult(app->interp);
        TuiWin_Destroy(app->root);
        return;
    }
    Tcl_Preserve(app);
    if (app->layoutDirty) {
        TuiGeom_Update(app);
        /* 前回、下の通知の中で配置が変わっていると、描画だけ済んでいることがある。 */
        app->drawDirty = 1;
    }
    if (app->root) {
        TuiScroll_Flush(app);
    }
    if (app->root && app->drawDirty) {
        app->drawDirty = 0;
        TuiScreen_Size(&sw, &sh);
        TuiScreen_Begin();
        for (w = app->firstTop; w; w = w->top->next) {
            if (w->flags & WF_MAPPED) {
                DrawTop(app, w, sw, sh);
            }
        }
        TuiTaskbar_Draw(app, sw, sh);
        TuiScreen_End();
        {
            Win *t = app->activeTop && !(app->activeTop->flags & WF_DEAD) ? app->activeTop : app->root;
            if (t) {
                TuiScreen_SetTitle(t->top->title ? t->top->title : t->name);
            }
        }
    }
    Tcl_Release(app);
}

void TuiApp_Redraw(App *app)
{
    app->drawDirty = 1;
    if (!app->idlePending && app->root) {
        app->idlePending = 1;
        Tcl_DoWhenIdle(UpdateIdle, app);
    }
}

void TuiApp_Relayout(App *app)
{
    app->layoutDirty = 1;
    TuiApp_Redraw(app);
}

/* ---------------------------------------------------------- ウィンドウ木 */

Win *TuiWin_Find(App *app, const char *path)
{
    Tcl_HashEntry *e = Tcl_FindHashEntry(&app->windows, path);
    return e ? (Win *)Tcl_GetHashValue(e) : NULL;
}

Win *TuiWin_FromObj(Tcl_Interp *interp, App *app, Tcl_Obj *obj)
{
    Win *w = NULL;
    if (!app || !app->root) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj("can't invoke command: application has been destroyed", -1));
        return NULL;
    }
    w = TuiWin_Find(app, Tcl_GetString(obj));
    if (!w) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad window path name \"%s\"", Tcl_GetString(obj)));
        Tcl_SetErrorCode(interp, "TK", "LOOKUP", "WINDOW", Tcl_GetString(obj), (char *)NULL);
    }
    return w;
}

Win *TuiWin_Top(Win *w)
{
    while (!(w->flags & WF_TOPLEVEL)) {
        w = w->parent;
    }
    return w;
}

int TuiWin_Viewable(Win *w)
{
    for (;; w = w->parent) {
        if (!(w->flags & WF_MAPPED)) {
            return 0;
        }
        if (w->flags & WF_TOPLEVEL) {
            return 1;
        }
    }
}

int TuiWin_Contains(Win *anc, Win *w)
{
    for (; w; w = w->parent) {
        if (w == anc) {
            return 1;
        }
    }
    return 0;
}

void TuiWin_RootPos(Win *w, int *x, int *y)
{
    *x = *y = 0;
    for (;; w = w->parent) {
        *x += w->x;
        *y += w->y;
        if (w->flags & WF_TOPLEVEL) {
            return;
        }
    }
}

int TuiWin_HasDecoration(Win *w)
{
    return !w->top->override && !w->top->fullscreen;
}

/* 画面座標にあるウィンドウ。枠の上ならトップレベル自身を返し、onTitle等を立てる。 */
/*
 * 題名の行の右端に並べるボタン。最小化"[_]"、最大化"[^]"(最大化している間は元に戻す"[v]")、閉じる"[x]"。
 * ダイアログ(wm transient)は閉じるだけ。大きさを変えられない窓には最大化を出さない。
 * 題名を書く場所が足りなければ、閉じるだけにする。
 */
const char *TuiWin_Buttons(Win *w, int *start)
{
    Top *t = w->top;
    int tw = w->w + 2;
    const char *b = "[x]";
    if (!t->transient) {
        if (t->resizableW || t->resizableH) {
            b = t->zoomed ? "[_][v][x]" : "[_][^][x]";
        } else {
            b = "[_][x]";
        }
    }
    /* 題名に4桁は残す。 */
    if (tw < (int)strlen(b) + 2 + 7) {
        b = tw >= 5 ? "[x]" : "";
    }
    *start = tw - 1 - (int)strlen(b);
    return b;
}

Win *TuiWin_At(App *app, int x, int y, int *onTitle, int *onButton)
{
    Win *w, *hit = NULL;
    int deco = 0, sx = x, sy = y, sw, sh;

    if (onTitle) {
        *onTitle = 0;
    }
    if (onButton) {
        *onButton = 0;
    }
    TuiScreen_Size(&sw, &sh);
    if (y == sh - 1 && sh > 1 && TuiTaskbar_Shown(app)) {
        return NULL;   /* タスクバー */
    }
    for (w = app->firstTop; w; w = w->top->next) {
        int m = TuiWin_HasDecoration(w) ? 1 : 0, mb = w->top->bar ? 1 : 0;
        if (!(w->flags & WF_MAPPED)) {
            continue;
        }
        if (x >= w->x - m && x < w->x + w->w + m && y >= w->y - mb - m && y < w->y + w->h + m) {
            hit = w;
            deco = x < w->x || x >= w->x + w->w || y < w->y - mb || y >= w->y + w->h;
        }
    }
    if (!hit) {
        return NULL;
    }
    if (deco) {
        if (onTitle) {
            *onTitle = 1;
        }
        if (onButton && y == hit->y - 1 - (hit->top->bar != NULL)) {
            int start, col = x - (hit->x - 1);
            const char *b = TuiWin_Buttons(hit, &start);
            if (col >= start && col < start + (int)strlen(b)) {
                char c = b[(col - start) / 3 * 3 + 1];
                *onButton = c == 'x' ? WIN_CLOSE : c == '_' ? WIN_ICONIFY : WIN_ZOOM;
            }
        }
        return hit;
    }
    x -= hit->x;
    y -= hit->y;
    if (y < 0) {
        return hit->top->bar;
    }
    for (;;) {
        Win *c, *found = NULL;
        for (c = hit->lastChild; c && !found; c = c->prev) {
            if (!(c->flags & WF_TOPLEVEL) && (c->flags & WF_MAPPED) && x >= c->x && x < c->x + c->w && y >= c->y &&
                y < c->y + c->h) {
                int x0 = sx, y0 = sy, x1 = sx + 1, y1 = sy + 1;
                ClipSlave(c, &x0, &y0, &x1, &y1);
                if (x0 < x1 && y0 < y1) {
                    found = c;
                }
            }
        }
        if (!found) {
            return hit;
        }
        x -= found->x;
        y -= found->y;
        hit = found;
    }
}

static void UnlinkChild(Win *w)
{
    Win *p = w->parent;
    if (!p) {
        return;
    }
    if (w->prev) {
        w->prev->next = w->next;
    } else {
        p->firstChild = w->next;
    }
    if (w->next) {
        w->next->prev = w->prev;
    } else {
        p->lastChild = w->prev;
    }
    w->next = w->prev = NULL;
}

/* refの直後(next側)へ入れる。refがNULLなら先頭。 */
static void LinkChild(Win *p, Win *w, Win *ref)
{
    w->prev = ref;
    w->next = ref ? ref->next : p->firstChild;
    if (w->next) {
        w->next->prev = w;
    } else {
        p->lastChild = w;
    }
    if (ref) {
        ref->next = w;
    } else {
        p->firstChild = w;
    }
}

static void UnlinkTop(Win *w)
{
    Win **pp = &w->app->firstTop;
    while (*pp && *pp != w) {
        pp = &(*pp)->top->next;
    }
    if (*pp) {
        *pp = w->top->next;
    }
    w->top->next = NULL;
}

/* 重なり順を変える。refがNULLならaboveで最前面、そうでなければ最背面。 */
void TuiWin_Restack(Win *w, Win *ref, int above)
{
    if (w->flags & WF_TOPLEVEL) {
        Win **pp;
        if (w == w->app->root) {
            return;   /* "."は全画面なので常に最背面 */
        }
        if (ref && (!(ref->flags & WF_TOPLEVEL) || ref == w)) {
            return;
        }
        UnlinkTop(w);
        pp = &w->app->firstTop;
        if (ref) {
            while (*pp && *pp != ref) {
                pp = &(*pp)->top->next;
            }
            if (above || ref == w->app->root) {
                pp = &(*pp)->top->next;
            }
        } else if (above) {
            while (*pp) {
                pp = &(*pp)->top->next;
            }
        } else if (*pp) {
            pp = &(*pp)->top->next;
        }
        w->top->next = *pp;
        *pp = w;
    } else {
        Win *p = w->parent;
        if (ref == w || (ref && ref->parent != p)) {
            return;
        }
        UnlinkChild(w);
        LinkChild(p, w, ref ? (above ? ref : ref->prev) : above ? p->lastChild : NULL);
    }
    TuiApp_Redraw(w->app);
}

/* ------------------------------------------------------------------ 破棄 */

static void FreeWin(char *mem)
{
    Win *w = (Win *)mem;
    if (w->gi) {
        ckfree((char *)w->gi);
    }
    if (w->wc->release) {
        w->wc->release(w);
    }
    if (w->rec) {
        ckfree((char *)w->rec);
    }
    ckfree(w->path);
    ckfree(w->className);
    ckfree((char *)w);
}

void TuiWin_Destroy(Win *w)
{
    App *app = w->app;
    Tcl_HashEntry *e;
    Win *t;

    if (w->flags & WF_DEAD) {
        return;
    }
    w->flags |= WF_DEAD;
    Tcl_Preserve(app);
    Tcl_Preserve(w);

    while (w->lastChild) {
        /* <Destroy>の中から再帰的に破棄中の子が残っていても無限ループしないようにする。 */
        Win *c = w->lastChild;
        TuiWin_Destroy(c);
        if (w->lastChild == c) {
            UnlinkChild(c);
        }
    }
    TuiEvent_Simple(w, EV_DESTROY);

    if (w->wc->destroy) {
        w->wc->destroy(w);
    }
    while (w->firstSlave) {
        TuiGeom_Forget(w->firstSlave);
    }
    TuiGeom_Forget(w);
    TuiGrid_FreeMaster(w);
    TuiBind_DeleteTag(app, w->path);
    w->flags &= ~(unsigned)WF_MAPPED;

    if (app->pressWin == w) {
        app->pressWin = NULL;
    }
    if (app->pointerWin == w) {
        app->pointerWin = NULL;
    }
    if (app->dragTop == w) {
        app->dragTop = NULL;
    }
    if (app->grab == w) {
        app->grab = NULL;
    }
    for (t = app->firstTop; t; t = t->top->next) {
        if (t->top->focus == w) {
            t->top->focus = NULL;
        }
        if (t->top->transient == w) {
            t->top->transient = NULL;
        }
        if (t->top->bar == w) {
            t->top->bar = NULL;
        }
    }
    if (w->flags & WF_TOPLEVEL) {
        Tcl_HashSearch s;
        UnlinkTop(w);
        for (e = Tcl_FirstHashEntry(&w->top->protocols, &s); e; e = Tcl_NextHashEntry(&s)) {
            Tcl_DecrRefCount((Tcl_Obj *)Tcl_GetHashValue(e));
        }
        Tcl_DeleteHashTable(&w->top->protocols);
    }
    UnlinkChild(w);
    e = Tcl_FindHashEntry(&app->windows, w->path);
    if (e) {
        Tcl_DeleteHashEntry(e);
    }
    if (w == app->root) {
        app->root = NULL;
    }
    TuiFocus_Forget(app, w);

    if (w->cmd) {
        Tcl_Command cmd = w->cmd;
        w->cmd = NULL;
        Tcl_DeleteCommandFromToken(app->interp, cmd);
    }
    TuiOpt_Free(w);
    if (w->bindtags) {
        Tcl_DecrRefCount(w->bindtags);
    }
    w->bindtags = NULL;
    if (w->top) {
        if (w->top->title) {
            ckfree(w->top->title);
        }
        if (w->top->iconName) {
            ckfree(w->top->iconName);
        }
        ckfree((char *)w->top);
        w->top = NULL;
    }
    Tcl_EventuallyFree(w, (Tcl_FreeProc *)FreeWin);

    if (app->root) {
        TuiApp_Relayout(app);
    } else if (current == app) {
        current = NULL;
        if (app->idlePending) {
            Tcl_CancelIdleCall(UpdateIdle, app);
            app->idlePending = 0;
        }
        TuiScreen_Stop();
    }
    Tcl_Release(w);
    Tcl_Release(app);
}

int TuiDestroy_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    App *app = (App *)cd;
    int i;
    TUI_UNUSED(interp);
    for (i = 1; i < objc && app->root; i++) {
        Win *w = TuiWin_Find(app, Tcl_GetString(objv[i]));
        if (w) {
            TuiWin_Destroy(w);
        }
    }
    return TCL_OK;
}

/* ------------------------------------------------------------------ 作成 */

static void WidgetCmdDeleted(ClientData cd)
{
    Win *w = (Win *)cd;
    w->cmd = NULL;
    TuiWin_Destroy(w);
}

static int WidgetCmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    Win *w = (Win *)cd;
    const char *sub;
    size_t len;
    int code;

    if (objc < 2) {
        Tcl_WrongNumArgs(interp, 1, objv, "option ?arg ...?");
        return TCL_ERROR;
    }
    sub = Tcl_GetString(objv[1]);
    len = strlen(sub);
    Tcl_Preserve(w);
    if (len >= 2 && strncmp(sub, "cget", len) == 0) {
        if (objc != 3) {
            Tcl_WrongNumArgs(interp, 2, objv, "option");
            code = TCL_ERROR;
        } else {
            code = TuiOpt_Cget(interp, w, objv[2]);
        }
    } else if (len >= 2 && strncmp(sub, "configure", len) == 0) {
        code = TuiOpt_Configure(interp, w, objc - 2, objv + 2);
    } else {
        code = TCL_CONTINUE;   /* 「該当サブコマンドなし」の合図 */
        if (w->wc->command) {
            code = w->wc->command(interp, w, objc - 1, objv + 1);
        }
        if (code == TCL_CONTINUE) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad option \"%s\"", sub));
            code = TCL_ERROR;
        }
    }
    Tcl_Release(w);
    return code;
}

static char *Dup(const char *s)
{
    size_t n = strlen(s) + 1;
    return (char *)memcpy(ckalloc(n), s, n);
}

Win *TuiWin_Create(Tcl_Interp *interp, App *app, const char *path, const WidgetClass *wc, int objc,
                   Tcl_Obj *const objv[])
{
    const char *dot = strrchr(path, '.'), *cls = NULL;
    Win *parent = NULL, *w;
    Tcl_HashEntry *e;
    int isNew, i, isMenu = strcmp(wc->cmdName, "menu") == 0;
    int isTop = isMenu || strcmp(wc->cmdName, "toplevel") == 0;

    if (*path != '.' || !dot || (path[1] && !dot[1])) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad window path name \"%s\"", path));
        return NULL;
    }
    if (path[1]) {
        Tcl_DString ds;
        Tcl_DStringInit(&ds);
        Tcl_DStringAppend(&ds, dot == path ? "." : path, dot == path ? 1 : (int)(dot - path));
        parent = TuiWin_Find(app, Tcl_DStringValue(&ds));
        Tcl_DStringFree(&ds);
        if (!parent || (parent->flags & WF_DEAD)) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad window path name \"%s\"", path));
            return NULL;
        }
        if (isupper((unsigned char)dot[1])) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("window name starts with an upper-case letter: \"%s\"", dot + 1));
            return NULL;
        }
    }
    e = Tcl_CreateHashEntry(&app->windows, path, &isNew);
    if (!isNew) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("window name \"%s\" already exists in parent", dot + 1));
        return NULL;
    }
    for (i = 0; i + 1 < objc; i += 2) {
        if (strcmp(Tcl_GetString(objv[i]), "-class") == 0) {
            cls = Tcl_GetString(objv[i + 1]);
        }
    }

    w = (Win *)ckalloc(sizeof(Win));
    memset(w, 0, sizeof(Win));
    Tcl_SetHashValue(e, w);
    w->app = app;
    w->path = Dup(path);
    w->name = path[1] ? w->path + (dot - path) + 1 : w->path;
    w->className = Dup(cls && *cls ? cls : wc->className);
    w->wc = wc;
    w->rec = ckalloc(wc->recSize);
    memset(w->rec, 0, wc->recSize);
    w->w = w->h = w->reqW = w->reqH = 1;
    w->gridAnchor = ANCHOR_NW;
    w->gi = (GeomInfo *)ckalloc(sizeof(GeomInfo));
    memset(w->gi, 0, sizeof(GeomInfo));
    w->parent = parent;
    if (parent) {
        LinkChild(parent, w, parent->lastChild);
    }
    if (isTop) {
        Win **pp = &app->firstTop;
        w->top = (Top *)ckalloc(sizeof(Top));
        memset(w->top, 0, sizeof(Top));
        w->top->resizableW = w->top->resizableH = 1;
        w->top->withdrawn = w->top->override = isMenu;   /* postされるまで表示しない */
        w->top->serial = ++app->topSerial;
        if (!app->root) {
            /* ルートの最初の状態は、環境変数で変えられる。 */
            const char *s = getenv("TUITK_ROOT");
            w->top->zoomed = s && strcmp(s, "zoomed") == 0;
            w->top->fullscreen = s && strcmp(s, "fullscreen") == 0;
        }
        Tcl_InitHashTable(&w->top->protocols, TCL_STRING_KEYS);
        w->flags |= WF_TOPLEVEL;
        w->mgr = MGR_WM;
        while (*pp) {
            pp = &(*pp)->top->next;
        }
        *pp = w;
    }
    if (!app->root) {
        app->root = w;
    }
    /* クラスもデータベースで指定できる。まだ決まっていないので、クラスを使った指定には当てはまらない。 */
    if (!cls && parent && !isMenu && strncmp(wc->cmdName, "ttk::", 5) != 0) {
        for (i = 0; wc->specs[i].name && strcmp(wc->specs[i].name, "-class") != 0; i++) {
        }
        if (wc->specs[i].name && (cls = TuiOptDb_Get(w, "class", "Class", "")) != NULL && *cls) {
            ckfree(w->className);
            w->className = Dup(cls);
        }
    }
    if (wc->init) {
        wc->init(w);
    }
    if (TuiOpt_Init(interp, w, objc, objv) != TCL_OK) {
        Tcl_Obj *msg = Tcl_GetObjResult(interp);
        Tcl_IncrRefCount(msg);
        TuiWin_Destroy(w);
        Tcl_SetObjResult(interp, msg);
        Tcl_DecrRefCount(msg);
        return NULL;
    }
    w->cmd = Tcl_CreateObjCommand(interp, w->path, WidgetCmd, w, WidgetCmdDeleted);
    return w;
}

typedef struct CreateInfo {
    App *app;
    const WidgetClass *wc;
} CreateInfo;

static int CreateCmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    CreateInfo *ci = (CreateInfo *)cd;
    Win *w;
    if (objc < 2) {
        Tcl_WrongNumArgs(interp, 1, objv, "pathName ?-option value ...?");
        return TCL_ERROR;
    }
    if (!ci->app->root) {
        Tcl_SetObjResult(interp,
                         Tcl_ObjPrintf("can't invoke \"%s\" command: application has been destroyed", ci->wc->cmdName));
        return TCL_ERROR;
    }
    w = TuiWin_Create(interp, ci->app, Tcl_GetString(objv[1]), ci->wc, objc - 2, objv + 2);
    if (!w) {
        return TCL_ERROR;
    }
    Tcl_SetObjResult(interp, Tcl_NewStringObj(w->path, -1));
    return TCL_OK;
}

static void FreeCreateInfo(ClientData cd)
{
    ckfree((char *)cd);
}

/* ------------------------------------------------------------ 変数リンク */

static char *VarTrace(ClientData cd, Tcl_Interp *interp, const char *n1, const char *n2, int flags)
{
    VarLink *vl = (VarLink *)cd;
    const char *val;
    TUI_UNUSED(n1);
    TUI_UNUSED(n2);
    if (Tcl_InterpDeleted(interp)) { /* TCL_INTERP_DESTROYEDはTcl 9で無くなった */
        return NULL;
    }
    if (flags & TCL_TRACE_UNSETS) {
        /* unsetされてもウィジェットとの関連付けは残す。 */
        if (flags & TCL_TRACE_DESTROYED) {
            if (vl->changed) {
                vl->changed(vl->w, NULL);
            }
            Tcl_TraceVar(interp, vl->name, TCL_GLOBAL_ONLY | TCL_TRACE_WRITES | TCL_TRACE_UNSETS, VarTrace, vl);
        }
        return NULL;
    }
    val = Tcl_GetVar(interp, vl->name, TCL_GLOBAL_ONLY);
    Tcl_Preserve(vl->w);
    vl->error = NULL;
    vl->changed(vl->w, val ? val : "");
    val = vl->error;
    Tcl_Release(vl->w);
    return (char *)val;
}

void TuiVar_Unlink(VarLink *vl)
{
    if (!vl->name) {
        return;
    }
    Tcl_UntraceVar(vl->w->app->interp, vl->name, TCL_GLOBAL_ONLY | TCL_TRACE_WRITES | TCL_TRACE_UNSETS, VarTrace, vl);
    ckfree(vl->name);
    vl->name = NULL;
}

void TuiVar_Link(VarLink *vl, Win *w, const char *name, void (*changed)(Win *, const char *))
{
    if (vl->name && strcmp(vl->name, name) == 0) {
        return;
    }
    TuiVar_Unlink(vl);
    if (!*name) {
        return;
    }
    vl->w = w;
    vl->changed = changed;
    vl->name = Dup(name);
    Tcl_TraceVar(w->app->interp, vl->name, TCL_GLOBAL_ONLY | TCL_TRACE_WRITES | TCL_TRACE_UNSETS, VarTrace, vl);
}

int TuiVar_Set(VarLink *vl, const char *value)
{
    if (!vl->name) {
        return TCL_OK;
    }
    return Tcl_SetVar(vl->w->app->interp, vl->name, value, TCL_GLOBAL_ONLY | TCL_LEAVE_ERR_MSG) ? TCL_OK : TCL_ERROR;
}

/* ------------------------------------------------- 検査用コマンド(tuitk::) */

static int ScreenCmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    Tcl_Obj *res = Tcl_NewListObj(0, NULL);
    int w, h, x, y;
    TUI_UNUSED(cd);
    if (objc != 1) {
        Tcl_WrongNumArgs(interp, 1, objv, NULL);
        return TCL_ERROR;
    }
    TuiScreen_Size(&w, &h);
    for (y = 0; y < h; y++) {
        Tcl_Obj *line = Tcl_NewObj();
        for (x = 0; x < w; x++) {
            const TuiCell *c = TuiScreen_Cell(x, y);
            char buf[8];
            int i;
            if (!c || !c->width) {
                continue;
            }
            Tcl_AppendToObj(line, buf, TuiUtf_Encode(c->ch ? c->ch : ' ', buf));
            for (i = 0; i < 2 && c->comb[i]; i++) {
                Tcl_AppendToObj(line, buf, TuiUtf_Encode(c->comb[i], buf));
            }
        }
        Tcl_ListObjAppendElement(NULL, res, line);
    }
    Tcl_SetObjResult(interp, res);
    return TCL_OK;
}

static Tcl_Obj *ColorObj(int c)
{
    return c < 0 ? Tcl_NewStringObj("default", -1) : Tcl_ObjPrintf("#%06x", (unsigned)c);
}

static int CellCmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const names[] = {"bold", "dim", "underline", "reverse", "italic"};
    int x, y, i;
    const TuiCell *c;
    Tcl_Obj *d, *attrs;
    char buf[8];
    TUI_UNUSED(cd);
    if (objc != 3) {
        Tcl_WrongNumArgs(interp, 1, objv, "x y");
        return TCL_ERROR;
    }
    if (Tcl_GetIntFromObj(interp, objv[1], &x) != TCL_OK || Tcl_GetIntFromObj(interp, objv[2], &y) != TCL_OK) {
        return TCL_ERROR;
    }
    c = TuiScreen_Cell(x, y);
    if (!c) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj("cell is outside the screen", -1));
        return TCL_ERROR;
    }
    d = Tcl_NewDictObj();
    attrs = Tcl_NewListObj(0, NULL);
    for (i = 0; i < 5; i++) {
        if (c->attr & 1 << i) {
            Tcl_ListObjAppendElement(NULL, attrs, Tcl_NewStringObj(names[i], -1));
        }
    }
    {
        /* 重ねた結合文字も含める */
        Tcl_Obj *s = Tcl_NewStringObj(buf, TuiUtf_Encode(c->ch, buf));
        for (i = 0; i < 2 && c->comb[i]; i++) {
            Tcl_AppendToObj(s, buf, TuiUtf_Encode(c->comb[i], buf));
        }
        Tcl_DictObjPut(NULL, d, Tcl_NewStringObj("char", -1), s);
    }
    Tcl_DictObjPut(NULL, d, Tcl_NewStringObj("width", -1), Tcl_NewIntObj(c->width));
    Tcl_DictObjPut(NULL, d, Tcl_NewStringObj("fg", -1), ColorObj(c->fg));
    Tcl_DictObjPut(NULL, d, Tcl_NewStringObj("bg", -1), ColorObj(c->bg));
    Tcl_DictObjPut(NULL, d, Tcl_NewStringObj("attrs", -1), attrs);
    Tcl_SetObjResult(interp, d);
    return TCL_OK;
}

/*
 * tuitk::inject key|keyup keysym|文字 ?mods?      keyupはキーを離したこと
 * tuitk::inject press|release button x y / motion x y / wheel delta x y
 * tuitk::inject resize ?幅 高さ?      大きさを指定できるのはheadlessのときだけ(テスト用)
 * tuitk::inject focus 1|0            端末がフォーカスを得た、失った
 * tuitk::inject raw バイト列 ?バイト列 ...?      端末が送る並び。引数の境目で、続きを待つのをやめる
 * バックエンドから届いたのと同じ経路で入力を流す。
 */
static int InjectCmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const kinds[] = {"key",   "keyup",  "press", "release", "motion",
                                        "wheel", "resize", "focus", "raw",     NULL};
    static const TuiInputType types[] = {TUI_IN_KEY,   TUI_IN_KEYUP,  TUI_IN_PRESS, TUI_IN_RELEASE, TUI_IN_MOTION,
                                         TUI_IN_WHEEL, TUI_IN_RESIZE, TUI_IN_FOCUS, TUI_IN_KEY};
    App *app = (App *)cd;
    TuiInput in;
    int k, v[3] = {0, 0, 0}, i, need = 0;

    if (objc < 2) {
        Tcl_WrongNumArgs(interp, 1, objv, "kind ?arg ...?");
        return TCL_ERROR;
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], kinds, "kind", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    if (strcmp(kinds[k], "raw") == 0) {
        if (TuiApp_Screen(app, interp) != TCL_OK) {
            return TCL_ERROR;
        }
        for (i = 2; i < objc; i++) {
            Tcl_Size n;
            const unsigned char *b = Tcl_GetByteArrayFromObj(objv[i], &n);
            for (; n > 0; n--) {
                TuiVtIn_Feed(*b++);
                while (app->root && TuiVtIn_Next(&in)) {
                    TuiEvent_Input(app, &in);
                }
            }
            if (TuiVtIn_Waiting()) {
                TuiVtIn_Timeout();
            }
            while (app->root && TuiVtIn_Next(&in)) {
                TuiEvent_Input(app, &in);
            }
        }
        return TCL_OK;
    }
    memset(&in, 0, sizeof in);
    in.type = types[k];
    if (in.type == TUI_IN_KEY || in.type == TUI_IN_KEYUP) {
        const char *s;
        if (objc < 3 || objc > 4) {
            Tcl_WrongNumArgs(interp, 2, objv, "keysym ?mods?");
            return TCL_ERROR;
        }
        s = Tcl_GetString(objv[2]);
        if (TuiUtf_Count(s) == 1) {
            TuiUtf_Next(s, s + strlen(s), &in.ch);
        } else if ((in.ch = TuiKeysym_ToChar(s)) == 0) {
            strncpy(in.keysym, s, sizeof in.keysym - 1);
        }
        if (objc == 4) {
            s = Tcl_GetString(objv[3]);
            if (strstr(s, "Shift")) {
                in.mods |= TUI_SHIFT;
            }
            if (strstr(s, "Control")) {
                in.mods |= TUI_CONTROL;
            }
            if (strstr(s, "Alt")) {
                in.mods |= TUI_ALT;
            }
        }
    } else {
        need = in.type == TUI_IN_RESIZE   ? (objc == 4 ? 2 : 0)
               : in.type == TUI_IN_FOCUS  ? 1
               : in.type == TUI_IN_MOTION ? 2
                                          : 3;
        if (objc != 2 + need) {
            Tcl_WrongNumArgs(interp, 2, objv,
                             in.type == TUI_IN_RESIZE  ? "?width height?"
                             : in.type == TUI_IN_FOCUS ? "1|0"
                             : need == 3               ? "value x y"
                                                       : "x y");
            return TCL_ERROR;
        }
        for (i = 0; i < need; i++) {
            if (Tcl_GetIntFromObj(interp, objv[2 + i], &v[i]) != TCL_OK) {
                return TCL_ERROR;
            }
        }
        in.x = v[need == 3 ? 1 : 0];
        in.y = v[need == 3 ? 2 : 1];
        in.button = in.delta = v[0];
    }
    if (TuiApp_Screen(app, interp) != TCL_OK) {
        return TCL_ERROR;
    }
    if (in.type == TUI_IN_RESIZE && need == 2) {
        if (!TuiScreen_Headless()) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj("the size can only be given with the headless backend", -1));
            return TCL_ERROR;
        }
        if (in.x < 1 || in.y < 1 || in.x > 1000 || in.y > 1000) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj("size must be between 1x1 and 1000x1000", -1));
            return TCL_ERROR;
        }
        TuiHeadless_SetSize(in.x, in.y);
    }
    TuiEvent_Input(app, &in);
    return TCL_OK;
}

/*
 * tuitk::clipboard set 文字列    OSのクリップボードに書く
 * tuitk::clipboard get           OSのクリップボードを読む。読めなければエラー
 * tuitk::clipboard sent          最後にsetした文字列(テスト用)
 */
static int ClipboardCmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"set", "get", "sent", NULL};
    static Tcl_Obj *sent;
    int k;
    (void)cd;
    if (objc < 2 || Tcl_GetIndexFromObj(interp, objv[1], subs, "subcommand", 0, &k) != TCL_OK) {
        if (objc < 2) {
            Tcl_WrongNumArgs(interp, 1, objv, "set|get|sent ?string?");
        }
        return TCL_ERROR;
    }
    if (objc != (k == 0 ? 3 : 2)) {
        Tcl_WrongNumArgs(interp, 2, objv, k == 0 ? "string" : NULL);
        return TCL_ERROR;
    }
    if (k == 0) {
        Tcl_Size n;
        const char *s = Tcl_GetStringFromObj(objv[2], &n);
        if (sent) {
            Tcl_DecrRefCount(sent);
        }
        sent = objv[2];
        Tcl_IncrRefCount(sent);
        TuiScreen_SetClipboard(s, (size_t)n);
    } else if (k == 1) {
        char *s = TuiScreen_GetClipboard();
        if (!s) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj("the system clipboard cannot be read", -1));
            return TCL_ERROR;
        }
        Tcl_SetObjResult(interp, Tcl_NewStringObj(s, -1));
        free(s);
    } else if (sent) {
        Tcl_SetObjResult(interp, sent);
    }
    return TCL_OK;
}

static int CloseCmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    Win *w;
    if (objc != 2) {
        Tcl_WrongNumArgs(interp, 1, objv, "window");
        return TCL_ERROR;
    }
    w = TuiWin_FromObj(interp, (App *)cd, objv[1]);
    if (!w) {
        return TCL_ERROR;
    }
    TuiWm_Close(TuiWin_Top(w));
    return TCL_OK;
}

/* ---------------------------------------------------------------- 初期化 */

static void FreeApp(char *mem)
{
    ckfree(mem);
}

static void AppDeleted(ClientData cd, Tcl_Interp *interp)
{
    App *app = (App *)cd;
    Tcl_HashEntry *e;
    Tcl_HashSearch s;
    TUI_UNUSED(interp);
    if (app->root) {
        TuiWin_Destroy(app->root);
    }
    TuiBind_FreeAll(app);
    TuiStyle_FreeAll(app);
    TuiOptDb_Clear(app);
    TuiFont_FreeAll();
    Canv_DrawFree();
    for (e = Tcl_FirstHashEntry(&app->virtuals, &s); e; e = Tcl_NextHashEntry(&s)) {
        Tcl_DecrRefCount((Tcl_Obj *)Tcl_GetHashValue(e));
    }
    Tcl_DeleteHashTable(&app->virtuals);
    Tcl_DeleteHashTable(&app->windows);
    ckfree(app->appName);
    Tcl_EventuallyFree(app, (Tcl_FreeProc *)FreeApp);
}

static void RegisterWidgets(App *app, const WidgetClass *wc)
{
    for (; wc->cmdName; wc++) {
        CreateInfo *ci = (CreateInfo *)ckalloc(sizeof *ci);
        ci->app = app;
        ci->wc = wc;
        Tcl_CreateObjCommand(app->interp, wc->cmdName, CreateCmd, ci, FreeCreateInfo);
    }
}

int Tuitk_Init(Tcl_Interp *interp)
{
    static const struct {
        const char *name;
        Tcl_ObjCmdProc *proc;
    } cmds[] = {{"bell", TuiBell_Cmd},
                {"bind", TuiBind_Cmd},
                {"bindtags", TuiBindtags_Cmd},
                {"destroy", TuiDestroy_Cmd},
                {"event", TuiEvent_Cmd},
                {"focus", TuiFocus_Cmd},
                {"font", TuiFont_Cmd},
                {"grab", TuiGrab_Cmd},
                {"grid", TuiGrid_Cmd},
                {"image", TuiImage_Cmd},
                {"lower", TuiLower_Cmd},
                {"option", TuiOption_Cmd},
                {"pack", TuiPack_Cmd},
                {"place", TuiPlace_Cmd},
                {"raise", TuiRaise_Cmd},
                {"tk", TuiTk_Cmd},
                {"ttk::style", TuiStyle_Cmd},
                {"tkwait", TuiTkwait_Cmd},
                {"winfo", TuiWinfo_Cmd},
                {"wm", TuiWm_Cmd},
                {"tuitk::screen", ScreenCmd},
                {"tuitk::cell", CellCmd},
                {"tuitk::inject", InjectCmd},
                {"tuitk::close", CloseCmd},
                {"tuitk::clipboard", ClipboardCmd},
                {"tuitk::taskbar", TuiTaskbar_Cmd},
                {"tuitk::attach", TuiAttach_Cmd},
                {"tuitk::ambiguous", AmbiguousCmd},
                {"tuitk::imagecell", TuiImageCell_Cmd},
                {"tuitk::graphics", TuiGraphics_Cmd},
                {"tuitk::imagetext", TuiImageText_Cmd},
                {"tuitk::canvascell", TuiCanvasCell_Cmd},
                {"tuitk::pixelcell", TuiPixelCell_Cmd},
                {NULL, NULL}};

    App *app;
    Tcl_DString ds;
    const char *argv0, *slash;
    char tkVersion[16], tkPatchLevel[24];
    int i, code;

#ifdef USE_TCL_STUBS
    /* Tclのloadコマンドで読み込まれたとき。呼び出し側のTclを使う。"8.6-"は8.6以降(9も)の意味。
     * ただし、8.6のヘッダで作ったものは9で、9のヘッダで作ったものは8.6で読み込めない(スタブの形が違う)。 */
    if (!Tcl_InitStubs(interp, "8.6-", 0)) {
        return TCL_ERROR;
    }
#endif
    if (TuiApp_Get(interp)) {
        return TCL_OK;
    }
    if (current) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj("tuitk is already in use by another interpreter", -1));
        return TCL_ERROR;
    }
    app = (App *)ckalloc(sizeof(App));
    memset(app, 0, sizeof(App));
    TuiTaskbar_Init(app);
    app->interp = interp;
    Tcl_InitHashTable(&app->windows, TCL_STRING_KEYS);
    Tcl_InitHashTable(&app->bindings, TCL_STRING_KEYS);
    Tcl_InitHashTable(&app->virtuals, TCL_STRING_KEYS);
    argv0 = Tcl_GetVar(interp, "argv0", TCL_GLOBAL_ONLY);
    if (!argv0 || !*argv0) {
        argv0 = "tk";
    }
    slash = strrchr(argv0, '/');
    app->appName = Dup(slash && slash[1] ? slash + 1 : argv0);
    current = app;
    Tcl_SetAssocData(interp, ASSOC_KEY, AppDeleted, app);

    Tcl_Eval(interp, "namespace eval ::ttk {}; namespace eval ::tk {}; namespace eval ::tuitk {}");
    TuiStyle_Init();
    for (i = 0; cmds[i].name; i++) {
        Tcl_CreateObjCommand(interp, cmds[i].name, cmds[i].proc, app, NULL);
    }
    RegisterWidgets(app, tuiFrameClasses);
    RegisterWidgets(app, tuiButtonClasses);
    RegisterWidgets(app, tuiEntryClasses);
    RegisterWidgets(app, tuiListboxClasses);
    RegisterWidgets(app, tuiScrollbarClasses);
    RegisterWidgets(app, tuiMenuClasses);
    RegisterWidgets(app, tuiTextClasses);
    RegisterWidgets(app, tuiNotebookClasses);
    RegisterWidgets(app, tuiTreeviewClasses);
    RegisterWidgets(app, tuiScaleClasses);
    RegisterWidgets(app, tuiProgressClasses);
    RegisterWidgets(app, tuiPanedClasses);
    RegisterWidgets(app, tuiCanvasClasses);

    /* 名乗るTkの版。本物のTkは動いているTclと同じ版なので、Tcl 9以降ではTclの版に合わせる
     * (tkinterは、作ったときのtk.hの版とtk_versionが違うと止まる)。8.6では8.6のまま。 */
    {
        int major, minor;
        Tcl_GetVersion(&major, &minor, NULL, NULL);
        if (major >= 9) {
            snprintf(tkVersion, sizeof tkVersion, "%d.%d", major, minor);
            snprintf(tkPatchLevel, sizeof tkPatchLevel, "%d.%d.0", major, minor);
        } else {
            strcpy(tkVersion, TUITK_TK_VERSION);
            strcpy(tkPatchLevel, TUITK_TK_PATCH_LEVEL);
        }
    }
    Tcl_SetVar(interp, "tk_version", tkVersion, TCL_GLOBAL_ONLY);
    Tcl_SetVar(interp, "tk_patchLevel", tkPatchLevel, TCL_GLOBAL_ONLY);

    Tcl_DStringInit(&ds);
    for (i = 0; tuiLibraryScript[i]; i++) {
        Tcl_DStringAppend(&ds, tuiLibraryScript[i], -1);
        Tcl_DStringAppend(&ds, "\n", 1);
    }
    code = Tcl_EvalEx(interp, Tcl_DStringValue(&ds), -1, TCL_EVAL_GLOBAL);
    Tcl_DStringFree(&ds);
    if (code == TCL_OK) {
        /* "."はtoplevelクラスとして作る。 */
        const WidgetClass *wc = tuiFrameClasses;
        while (strcmp(wc->cmdName, "toplevel") != 0) {
            wc++;
        }
        if (!TuiWin_Create(interp, app, ".", wc, 0, NULL)) {
            code = TCL_ERROR;
        }
    }
    if (code != TCL_OK) {
        if (current == app) {
            current = NULL;
        }
        Tcl_DeleteAssocData(interp, ASSOC_KEY);
        return TCL_ERROR;
    }
    app->root->top->title = Dup(app->appName);
    /* 主ウィンドウのクラスは、アプリケーション名の先頭を大文字にしたもの(Tkと同じ)。 */
    ckfree(app->root->className);
    app->root->className = Dup(app->appName);
    app->root->className[0] = (char)toupper((unsigned char)app->root->className[0]);
    TuiFocus_Activate(app, app->root);
    Tcl_ResetResult(interp);
    if (Tcl_PkgProvide(interp, "Tk", tkPatchLevel) != TCL_OK) {
        return TCL_ERROR;
    }
    return Tcl_PkgProvide(interp, "tuitk", TUITK_VERSION);
}

int Tuitk_OpenScreen(Tcl_Interp *interp)
{
    App *app = TuiApp_Get(interp);
    if (!app || !app->root) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj("tuitk has no main window", -1));
        return TCL_ERROR;
    }
    return TuiApp_Screen(app, interp);
}

int Tuitk_GetNumMainWindows(void)
{
    return current && current->root ? 1 : 0;
}

void Tuitk_MainLoop(void)
{
    while (Tuitk_GetNumMainWindows() > 0) {
        Tcl_DoOneEvent(0);
    }
}
