/*
 * tuitk_scroll.c -- スクロールできるウィジェットに共通の処理
 *
 * 表示範囲の変化は、配置が確定した後・描画の前にまとめて-[xy]scrollcommandへ通知する。
 * こうすると、スクロールバーの表示も同じフレームで更新される。
 */
#include <stdio.h>
#include <string.h>
#include "tuitk_int.h"

void TuiScroll_Changed(Win *w)
{
    w->flags |= WF_SCROLL;
    w->app->scrollDirty = 1;
    TuiApp_Redraw(w->app);
}

static Win *FindPending(Win *w)
{
    Win *c, *r;
    if ((w->flags & WF_SCROLLNOW) && !(w->flags & WF_DEAD)) {
        return w;
    }
    for (c = w->firstChild; c; c = c->next) {
        if ((r = FindPending(c)) != NULL) {
            return r;
        }
    }
    return NULL;
}

static void TakePending(Win *w)
{
    Win *c;
    if (w->flags & WF_SCROLL) {
        w->flags = (w->flags & ~(unsigned)WF_SCROLL) | WF_SCROLLNOW;
    }
    for (c = w->firstChild; c; c = c->next) {
        TakePending(c);
    }
}

void TuiScroll_Flush(App *app)
{
    Win *w;
    if (!app->scrollDirty || !app->root) {
        return;
    }
    app->scrollDirty = 0;
    /* 通知先の処理でさらに変化した分は、次の更新に回す。互いに変化させ続けるスクリプトでも、
       合間に入力を処理できるようにするため。 */
    TakePending(app->root);
    while (app->root && (w = FindPending(app->root)) != NULL) {
        w->flags &= ~(unsigned)WF_SCROLLNOW;
        if (w->wc->scrolled) {
            Tcl_Preserve(w);
            w->wc->scrolled(w);
            Tcl_Release(w);
        }
    }
}

/* 前回と違うときだけ"cmd first last"を実行する。lastは前回値の記憶場所。 */
void TuiScroll_Report(Win *w, const char *cmd, int from, int visible, int total, double last[2])
{
    Tcl_Interp *interp = w->app->interp;
    Tcl_InterpState saved;
    Tcl_Obj *script;
    double a = 0, b = 1;
    int code;

    if (!*cmd) {
        return;
    }
    if (total > 0) {
        a = (double)from / total;
        b = (double)(from + visible) / total;
        if (a > 1) {
            a = 1;
        }
        if (b > 1) {
            b = 1;
        }
    }
    if (last[0] == a && last[1] == b) {
        return;
    }
    last[0] = a;
    last[1] = b;
    script = Tcl_NewStringObj(cmd, -1);
    Tcl_IncrRefCount(script);
    {
        Tcl_Obj *args = Tcl_NewListObj(0, NULL);
        Tcl_ListObjAppendElement(NULL, args, Tcl_NewDoubleObj(a));
        Tcl_ListObjAppendElement(NULL, args, Tcl_NewDoubleObj(b));
        Tcl_IncrRefCount(args);
        Tcl_AppendStringsToObj(script, " ", Tcl_GetString(args), (char *)NULL);
        Tcl_DecrRefCount(args);
    }
    saved = Tcl_SaveInterpState(interp, TCL_OK);
    code = Tcl_EvalObjEx(interp, script, TCL_EVAL_GLOBAL);
    if (code != TCL_OK) {
        Tcl_AddErrorInfo(interp, "\n    (scrolling command executed by widget)");
        Tcl_BackgroundException(interp, code);
    }
    Tcl_RestoreInterpState(interp, saved);
    Tcl_DecrRefCount(script);
}

Tcl_Obj *TuiScroll_Fractions(int from, int visible, int total)
{
    Tcl_Obj *v[2];
    double b = total > 0 ? (double)(from + visible) / total : 1.0;
    v[0] = Tcl_NewDoubleObj(total > 0 ? (double)from / total : 0.0);
    v[1] = Tcl_NewDoubleObj(b > 1 ? 1.0 : b);
    return Tcl_NewListObj(2, v);
}

/* "moveto f" / "scroll n units|pages" を解釈し、新しい先頭位置を返す。objv[0]はxview等。 */
int TuiScroll_Parse(Tcl_Interp *interp, int objc, Tcl_Obj *const objv[], int from, int visible, int total, int *out)
{
    static const char *const ops[] = {"moveto", "scroll", NULL};
    static const char *const units[] = {"pages", "units", NULL};
    double f;
    int op, n, u, page = visible > 2 ? visible - 2 : 1;

    if (Tcl_GetIndexFromObj(interp, objv[1], ops, "option", 0, &op) != TCL_OK) {
        return TCL_ERROR;
    }
    if (objc != (op == 0 ? 3 : 4)) {
        TuiGet_Usage(interp, 2, objv, op == 0 ? "fraction" : "number units|pages");
        return TCL_ERROR;
    }
    if (op == 0) {
        if (Tcl_GetDoubleFromObj(interp, objv[2], &f) != TCL_OK) {
            return TCL_ERROR;
        }
        n = (int)((f < 0 ? 0 : f > 1 ? 1 : f) * total + 0.5);
    } else {
        if (Tcl_GetIntFromObj(interp, objv[2], &n) != TCL_OK ||
            Tcl_GetIndexFromObj(interp, objv[3], units, "argument", 0, &u) != TCL_OK) {
            return TCL_ERROR;
        }
        n = from + n * (u == 0 ? page : 1);
    }
    if (n > total - visible) {
        n = total - visible;
    }
    *out = n < 0 ? 0 : n;
    return TCL_OK;
}
