/* tuitk_geom.c -- レイアウト全体の制御とpack / place */
#include <string.h>
#include "tuitk_int.h"

static const char *const sideNames[] = {"top", "bottom", "left", "right", NULL};

enum { SIDE_TOP, SIDE_BOTTOM, SIDE_LEFT, SIDE_RIGHT };

/* ------------------------------------------------------------ 管理の共通処理 */

int TuiGeom_HasSlaves(Win *m, Manager mgr)
{
    Win *s;
    for (s = m->firstSlave; s; s = s->nextSlave) {
        if (s->mgr == mgr) {
            return 1;
        }
    }
    return 0;
}

static void Unslave(Win *w)
{
    Win **pp, *m = w->master;
    if (!m) {
        return;
    }
    for (pp = &w->master->firstSlave; *pp; pp = &(*pp)->nextSlave) {
        if (*pp == w) {
            *pp = w->nextSlave;
            break;
        }
    }
    w->master = NULL;
    w->nextSlave = NULL;
    if (w->mgr == MGR_CONTAINER) {
        m->container->lost(m, w);
    }
}

void TuiGeom_Forget(Win *w)
{
    if (w->flags & WF_TOPLEVEL) {
        return;
    }
    Unslave(w);
    w->mgr = MGR_NONE;
    if (w->flags & WF_MAPPED) {
        w->flags &= ~(unsigned)WF_MAPPED;
        w->flags |= WF_MAPCHANGE;
    }
    if (w->app->root) {
        TuiApp_Relayout(w->app);
    }
}

void TuiGeom_InsertSlave(Win *w, Win *master, Win *ref, int after)
{
    Win **pp = &master->firstSlave;
    Unslave(w);
    while (*pp && *pp != ref) {
        pp = &(*pp)->nextSlave;
    }
    if (ref && *pp && after) {
        pp = &(*pp)->nextSlave;
    }
    w->nextSlave = *pp;
    *pp = w;
    w->master = master;
}

int TuiGeom_CheckMaster(Tcl_Interp *interp, Win *w, Win *master)
{
    Win *p;
    if (w->flags & WF_TOPLEVEL) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("can't pack \"%s\": it's a top-level window", w->path));
        return TCL_ERROR;
    }
    /* masterは親そのものか、親の子孫(途中にトップレベルを挟まない)でなければならない。 */
    for (p = master; p != w->parent; p = p->parent) {
        if (!p || (p->flags & WF_TOPLEVEL)) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("can't pack %s inside %s", w->path, master->path));
            return TCL_ERROR;
        }
    }
    for (p = master; p; p = p->master) {
        if (p == w) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("can't pack %s inside itself", w->path));
            return TCL_ERROR;
        }
    }
    return TCL_OK;
}

/* wをmgrの管理下に置く。配置の既定値への初期化は、管理が変わったときだけ行う。 */
int TuiGeom_Manage(Tcl_Interp *interp, Win *w, Win *master, Manager mgr)
{
    Win *s;
    if (TuiGeom_CheckMaster(interp, w, master) != TCL_OK) {
        return TCL_ERROR;
    }
    if (mgr == MGR_PACK || mgr == MGR_GRID) {
        Manager other = mgr == MGR_PACK ? MGR_GRID : MGR_PACK;
        for (s = master->firstSlave; s; s = s->nextSlave) {
            if (s != w && s->mgr == other) {
                Tcl_SetObjResult(
                    interp,
                    Tcl_ObjPrintf("cannot use geometry manager %s inside %s which already has slaves managed by %s",
                                  mgr == MGR_PACK ? "pack" : "grid", master->path, mgr == MGR_PACK ? "grid" : "pack"));
                return TCL_ERROR;
            }
        }
    }
    if (w->mgr == MGR_CONTAINER) {
        Unslave(w);
    }
    if (w->mgr != mgr) {
        memset(w->gi, 0, sizeof *w->gi);
        w->gi->anchor = mgr == MGR_PLACE ? ANCHOR_NW : ANCHOR_CENTER;
        w->gi->rowspan = w->gi->colspan = 1;
        if (mgr == MGR_GRID) {
            w->gi->row = w->gi->col = -1;
        }
    }
    if (w->master != master) {
        TuiGeom_InsertSlave(w, master, NULL, 1);
    }
    w->mgr = mgr;
    TuiApp_Relayout(w->app);
    return TCL_OK;
}

void TuiGeom_PadObj(Tcl_Obj *list, const char *name, int a, int b)
{
    int unit = strchr(name, 'y') ? tuiUnitH : tuiUnitW;
    a *= unit;
    b *= unit;
    Tcl_ListObjAppendElement(NULL, list, Tcl_NewStringObj(name, -1));
    if (a == b) {
        Tcl_ListObjAppendElement(NULL, list, Tcl_NewIntObj(a));
    } else {
        Tcl_Obj *v[2];
        v[0] = Tcl_NewIntObj(a);
        v[1] = Tcl_NewIntObj(b);
        Tcl_ListObjAppendElement(NULL, list, Tcl_NewListObj(2, v));
    }
}

/* ---------------------------------------------------------- 全体レイアウト */

/* 葉から順に要求サイズを求める。 */
void TuiGeom_Measure(Win *w)
{
    Win *s;
    int rw, rh;
    if (w->flags & WF_MEASURED) {
        return;
    }
    w->flags |= WF_MEASURED;
    for (s = w->firstSlave; s; s = s->nextSlave) {
        TuiGeom_Measure(s);
    }
    for (s = w->firstChild; s; s = s->next) {
        if (!s->master) {
            TuiGeom_Measure(s);
        }
    }
    w->reqW = w->ownW;
    w->reqH = w->ownH;
    if (!(w->flags & WF_NOPROP)) {
        if (TuiGeom_HasSlaves(w, MGR_PACK)) {
            TuiPack_Request(w, &rw, &rh);
        } else if (TuiGeom_HasSlaves(w, MGR_GRID)) {
            TuiGrid_Request(w, &rw, &rh);
        } else if (w->container) {
            w->container->request(w, &rw, &rh);
        } else {
            goto done;
        }
        w->reqW = rw > w->minReqW ? rw : w->minReqW;
        w->reqH = rh;
    }
done:
    if (w->reqW < 1) {
        w->reqW = 1;
    }
    if (w->reqH < 1) {
        w->reqH = 1;
    }
}

static void SetGeometry(Win *w, int x, int y, int ww, int hh, int mapped)
{
    if (mapped) {
        if (w->x != x || w->y != y || w->w != ww || w->h != hh || !(w->flags & WF_MAPPED)) {
            w->flags |= WF_CONFIGURED;
            if (w->wc->scrolled) {
                TuiScroll_Changed(w);
            }
        }
        w->x = x;
        w->y = y;
        w->w = ww;
        w->h = hh;
    }
    if (mapped != !!(w->flags & WF_MAPPED)) {
        w->flags ^= WF_MAPPED | WF_MAPCHANGE;
    }
}

void TuiGeom_SetSlave(Win *s, int x, int y, int w, int h)
{
    Win *p;
    /* -inで親以外に入れた場合、座標を親基準へ直す。 */
    for (p = s->master; p != s->parent; p = p->parent) {
        x += p->x;
        y += p->y;
    }
    SetGeometry(s, x, y, w, h, w > 0 && h > 0);
}

static void Arrange(Win *w)
{
    Win *s;
    if (w->flags & WF_MAPPED) {
        if (TuiGeom_HasSlaves(w, MGR_PACK)) {
            TuiPack_Arrange(w);
        } else if (TuiGeom_HasSlaves(w, MGR_GRID)) {
            TuiGrid_Arrange(w);
        }
        TuiPlace_Arrange(w);
        if (w->container) {
            w->container->arrange(w);
        }
    }
    for (s = w->firstSlave; s; s = s->nextSlave) {
        Arrange(s);
    }
}

static void PlaceTop(Win *w, int sw, int sh)
{
    Top *t = w->top;
    int m = TuiWin_HasDecoration(w) ? 1 : 0, mb = t->bar ? 1 : 0, x, y, ww, hh;

    if (t->withdrawn || t->iconic) {
        SetGeometry(w, 0, 0, 0, 0, 0);
        return;
    }
    /* 全画面は枠も無く、最大化は枠を残して、使える範囲いっぱいにする。 */
    if (t->fullscreen || (t->zoomed && !t->override)) {
        hh = sh - 2 * m - mb;
        SetGeometry(w, m, m + mb, sw - 2 * m > 1 ? sw - 2 * m : 1, hh > 1 ? hh : 1, 1);
        if (mb) {
            SetGeometry(t->bar, 0, -1, w->w, 1, 1);
        }
        return;
    }
    ww = t->userW ? t->userW : w->reqW;
    hh = t->userH ? t->userH : w->reqH;
    if (t->maxW && ww > t->maxW) {
        ww = t->maxW;
    }
    if (t->maxH && hh > t->maxH) {
        hh = t->maxH;
    }
    if (ww < t->minW) {
        ww = t->minW;
    }
    if (hh < t->minH) {
        hh = t->minH;
    }
    if (ww > sw - 2 * m) {
        ww = sw - 2 * m;
    }
    if (hh > sh - 2 * m - mb) {
        hh = sh - 2 * m - mb;
    }
    if (ww < 1) {
        ww = 1;
    }
    if (hh < 1) {
        hh = 1;
    }
    if (t->hasPos) {
        x = t->fromRight ? sw - t->posX - ww - m : t->posX + m;
        y = t->fromBottom ? sh - t->posY - hh - m : t->posY + m;
    } else if (t->override) {
        x = y = 0;
    } else {
        x = (sw - ww) / 2;
        y = (sh - hh) / 2;
    }
    SetGeometry(w, x, y + mb, ww, hh, 1);
    if (mb) {
        SetGeometry(t->bar, 0, -1, ww, 1, 1);
    }
}

static void ClearMeasured(Win *w)
{
    Win *c;
    w->flags &= ~(unsigned)WF_MEASURED;
    if (w->app->styleDirty && w->wc->measure && strncmp(w->wc->cmdName, "ttk::", 5) == 0) {
        w->wc->measure(w);
    }
    for (c = w->firstChild; c; c = c->next) {
        ClearMeasured(c);
    }
}

/* 配送待ちのウィンドウを1つ探す。イベント処理中に木が変わるため毎回探し直す。 */
static Win *FindPending(Win *w)
{
    Win *c, *r;
    if ((w->flags & (WF_CONFIGURED | WF_MAPCHANGE)) && !(w->flags & WF_DEAD)) {
        return w;
    }
    for (c = w->firstChild; c; c = c->next) {
        if ((r = FindPending(c)) != NULL) {
            return r;
        }
    }
    return NULL;
}

/* 要求サイズだけを最新にする。winfo reqwidthを配置前でも正しく返すために使う。 */
void TuiGeom_MeasureAll(App *app)
{
    if (!app->layoutDirty) {
        return;
    }
    ClearMeasured(app->root);
    app->styleDirty = 0;
    TuiGeom_Measure(app->root);
}

void TuiGeom_Update(App *app)
{
    Win *w;
    int sw, sh;

    TuiMenu_SyncBars(app);
    if (!app->root) {
        return;
    }
    app->layoutDirty = 0;
    ClearMeasured(app->root);
    app->styleDirty = 0;
    TuiGeom_Measure(app->root);
    TuiScreen_Size(&sw, &sh);
    if (sh > 1 && TuiTaskbar_Shown(app)) {
        sh--;             /* 最下行はタスクバー */
    }
    for (w = app->firstTop; w; w = w->top->next) {
        PlaceTop(w, sw, sh);
        Arrange(w);
    }
    while (app->root && (w = FindPending(app->root)) != NULL) {
        unsigned f = w->flags;
        w->flags &= ~(unsigned)(WF_CONFIGURED | WF_MAPCHANGE);
        Tcl_Preserve(w);
        if (f & WF_CONFIGURED) {
            TuiEvent_Simple(w, EV_CONFIGURE);
        }
        if ((f & WF_MAPCHANGE) && !(w->flags & WF_DEAD)) {
            TuiEvent_Simple(w, f & WF_MAPPED ? EV_MAP : EV_UNMAP);
            if (!(w->flags & WF_DEAD) && (w->flags & WF_TOPLEVEL)) {
                /* ウィンドウマネージャの代わりに、開いた窓へフォーカスを移す。 */
                if (!(f & WF_MAPPED)) {
                    if (app->activeTop == w) {
                        TuiFocus_Activate(app, NULL);
                    }
                } else if (!w->top->override && app->activeTop != w) {
                    TuiFocus_Activate(app, w);
                }
            }
        }
        Tcl_Release(w);
    }
}

/* ------------------------------------------------------------------ pack */

static int PackW(Win *s)
{
    return s->reqW + s->gi->padL + s->gi->padR + 2 * s->gi->ipadx;
}

static int PackH(Win *s)
{
    return s->reqH + s->gi->padT + s->gi->padB + 2 * s->gi->ipady;
}

static int IsVertical(Win *s)
{
    return s->gi->side == SIDE_TOP || s->gi->side == SIDE_BOTTOM;
}

static Win *NextPacked(Win *s)
{
    while (s && s->mgr != MGR_PACK) {
        s = s->nextSlave;
    }
    return s;
}

void TuiPack_Request(Win *m, int *w, int *h)
{
    int cw = m->inL + m->inR, ch = m->inT + m->inB, maxW = cw, maxH = ch, t;
    Win *s;
    for (s = NextPacked(m->firstSlave); s; s = NextPacked(s->nextSlave)) {
        if (IsVertical(s)) {
            t = PackW(s) + cw;
            if (t > maxW) {
                maxW = t;
            }
            ch += PackH(s);
        } else {
            t = PackH(s) + ch;
            if (t > maxH) {
                maxH = t;
            }
            cw += PackW(s);
        }
    }
    *w = cw > maxW ? cw : maxW;
    *h = ch > maxH ? ch : maxH;
}

/* s以降でexpandを分け合うとき、sが受け取る余白。 */
static int Expansion(Win *s, int cavity, int horizontal)
{
    int minExpand = cavity, num = 0, cur;
    for (; s; s = NextPacked(s->nextSlave)) {
        int size = horizontal ? PackW(s) : PackH(s);
        if (IsVertical(s) == horizontal) {
            if (num) {
                cur = (cavity - size) / num;
                if (cur < minExpand) {
                    minExpand = cur;
                }
            }
        } else {
            cavity -= size;
            if (s->gi->expand) {
                num++;
            }
        }
    }
    if (num) {
        cur = cavity / num;
        if (cur < minExpand) {
            minExpand = cur;
        }
    }
    return minExpand < 0 ? 0 : minExpand;
}

void TuiPack_Arrange(Win *m)
{
    int cx = m->inL, cy = m->inT, cw = m->w - m->inL - m->inR, ch = m->h - m->inT - m->inB;
    Win *s;

    for (s = NextPacked(m->firstSlave); s; s = NextPacked(s->nextSlave)) {
        GeomInfo *g = s->gi;
        int fx, fy, fw, fh, w, h, x, y;
        if (IsVertical(s)) {
            fw = cw;
            fh = PackH(s);
            if (g->expand) {
                fh += Expansion(s, ch, 0);
            }
            ch -= fh;
            if (ch < 0) {
                fh += ch;
                ch = 0;
            }
            fx = cx;
            if (g->side == SIDE_TOP) {
                fy = cy;
                cy += fh;
            } else {
                fy = cy + ch;
            }
        } else {
            fh = ch;
            fw = PackW(s);
            if (g->expand) {
                fw += Expansion(s, cw, 1);
            }
            cw -= fw;
            if (cw < 0) {
                fw += cw;
                cw = 0;
            }
            fy = cy;
            if (g->side == SIDE_LEFT) {
                fx = cx;
                cx += fw;
            } else {
                fx = cx + cw;
            }
        }
        fw -= g->padL + g->padR;
        fh -= g->padT + g->padB;
        w = s->reqW + 2 * g->ipadx;
        h = s->reqH + 2 * g->ipady;
        if (g->fillx || w > fw) {
            w = fw;
        }
        if (g->filly || h > fh) {
            h = fh;
        }
        TuiAnchor_Place(g->anchor, fw, fh, w, h, &x, &y);
        TuiGeom_SetSlave(s, fx + g->padL + x, fy + g->padT + y, w, h);
    }
}

/* 先頭に並ぶウィンドウ名の数。 */
static int CountWindows(int objc, Tcl_Obj *const objv[])
{
    int n = 0;
    while (n < objc && Tcl_GetString(objv[n])[0] == '.') {
        n++;
    }
    return n;
}

static int Slaves(Tcl_Interp *interp, App *app, int objc, Tcl_Obj *const objv[], Manager mgr)
{
    Tcl_Obj *res;
    Win *m, *s;
    if (objc != 3) {
        Tcl_WrongNumArgs(interp, 2, objv, "window");
        return TCL_ERROR;
    }
    if (!(m = TuiWin_FromObj(interp, app, objv[2]))) {
        return TCL_ERROR;
    }
    res = Tcl_NewListObj(0, NULL);
    for (s = m->firstSlave; s; s = s->nextSlave) {
        if (s->mgr == mgr) {
            Tcl_ListObjAppendElement(NULL, res, Tcl_NewStringObj(s->path, -1));
        }
    }
    Tcl_SetObjResult(interp, res);
    return TCL_OK;
}

static int ForgetList(Tcl_Interp *interp, App *app, int objc, Tcl_Obj *const objv[], Manager mgr)
{
    int i;
    for (i = 2; i < objc; i++) {
        Win *w = TuiWin_FromObj(interp, app, objv[i]);
        if (!w) {
            return TCL_ERROR;
        }
        if (w->mgr == mgr) {
            TuiGeom_Forget(w);
        }
    }
    return TCL_OK;
}

static int PackConfigure(Tcl_Interp *interp, App *app, int objc, Tcl_Obj *const objv[])
{
    static const char *const opts[] = {"-after", "-anchor", "-before", "-expand", "-fill", "-in",
                                       "-ipadx", "-ipady",  "-padx",   "-pady",   "-side", NULL};

    enum { AFTER, ANCHOR, BEFORE, EXPAND, FILL, IN, IPADX, IPADY, PADX, PADY, SIDE };

    static const char *const fills[] = {"none", "x", "y", "both", NULL};
    int nw = CountWindows(objc, objv), i, j, k, v;
    Win *prev = NULL;

    if (nw == 0) {
        Tcl_SetObjResult(
            interp, Tcl_ObjPrintf("bad argument \"%s\": must be name of window", objc ? Tcl_GetString(objv[0]) : ""));
        return TCL_ERROR;
    }
    if ((objc - nw) % 2) {
        Tcl_SetObjResult(interp,
                         Tcl_ObjPrintf("extra option \"%s\" (option with no value?)", Tcl_GetString(objv[objc - 1])));
        return TCL_ERROR;
    }
    for (j = 0; j < nw; j++) {
        Win *w = TuiWin_FromObj(interp, app, objv[j]), *master, *ref = NULL;
        GeomInfo g;
        int after = 1, moved = 0;
        if (!w) {
            return TCL_ERROR;
        }
        if (w->mgr == MGR_PACK) {
            g = *w->gi;
            master = w->master;
        } else {
            memset(&g, 0, sizeof g);
            g.anchor = ANCHOR_CENTER;
            master = w->parent ? w->parent : w;
        }
        for (i = nw; i < objc; i += 2) {
            Tcl_Obj *val = objv[i + 1];
            if (Tcl_GetIndexFromObj(interp, objv[i], opts, "option", 0, &k) != TCL_OK) {
                return TCL_ERROR;
            }
            switch (k) {
            case AFTER:
            case BEFORE:
                if (!(ref = TuiWin_FromObj(interp, app, val))) {
                    return TCL_ERROR;
                }
                if (ref->mgr != MGR_PACK) {
                    Tcl_SetObjResult(interp, Tcl_ObjPrintf("window \"%s\" isn't packed", ref->path));
                    return TCL_ERROR;
                }
                master = ref->master;
                after = k == AFTER;
                moved = 1;
                break;
            case IN:
                if (!(master = TuiWin_FromObj(interp, app, val))) {
                    return TCL_ERROR;
                }
                moved = 1;
                break;
            case ANCHOR:
                if (TuiGet_Anchor(interp, val, &g.anchor) != TCL_OK) {
                    return TCL_ERROR;
                }
                break;
            case EXPAND:
                if (Tcl_GetBooleanFromObj(interp, val, &g.expand) != TCL_OK) {
                    return TCL_ERROR;
                }
                break;
            case FILL:
                if (Tcl_GetIndexFromObj(interp, val, fills, "fill style", 0, &v) != TCL_OK) {
                    return TCL_ERROR;
                }
                g.fillx = v & 1;
                g.filly = v >> 1;
                break;
            case IPADX:
                if (TuiGet_Pixels(interp, val, PX_X, &g.ipadx) != TCL_OK) {
                    return TCL_ERROR;
                }
                break;
            case IPADY:
                if (TuiGet_Pixels(interp, val, PX_Y, &g.ipady) != TCL_OK) {
                    return TCL_ERROR;
                }
                break;
            case PADX:
                if (TuiGet_Pad(interp, val, PX_X, &g.padL, &g.padR) != TCL_OK) {
                    return TCL_ERROR;
                }
                break;
            case PADY:
                if (TuiGet_Pad(interp, val, PX_Y, &g.padT, &g.padB) != TCL_OK) {
                    return TCL_ERROR;
                }
                break;
            case SIDE:
                if (Tcl_GetIndexFromObj(interp, val, sideNames, "side", 0, &g.side) != TCL_OK) {
                    return TCL_ERROR;
                }
                break;
            }
        }
        if (TuiGeom_Manage(interp, w, master, MGR_PACK) != TCL_OK) {
            return TCL_ERROR;
        }
        *w->gi = g;
        /* 複数指定時、2つ目以降は直前のウィンドウの後ろに並べる。 */
        if (moved) {
            if (prev) {
                TuiGeom_InsertSlave(w, master, prev, 1);
            } else if (ref != w) {
                TuiGeom_InsertSlave(w, master, ref, after);
            }
        }
        prev = w;
    }
    return TCL_OK;
}

static int Propagate(Tcl_Interp *interp, App *app, int objc, Tcl_Obj *const objv[])
{
    Win *w;
    int b;
    if (objc < 3 || objc > 4) {
        Tcl_WrongNumArgs(interp, 2, objv, "window ?boolean?");
        return TCL_ERROR;
    }
    if (!(w = TuiWin_FromObj(interp, app, objv[2]))) {
        return TCL_ERROR;
    }
    if (objc == 3) {
        Tcl_SetObjResult(interp, Tcl_NewBooleanObj(!(w->flags & WF_NOPROP)));
        return TCL_OK;
    }
    if (Tcl_GetBooleanFromObj(interp, objv[3], &b) != TCL_OK) {
        return TCL_ERROR;
    }
    if (b) {
        w->flags &= ~(unsigned)WF_NOPROP;
    } else {
        w->flags |= WF_NOPROP;
    }
    TuiApp_Relayout(app);
    return TCL_OK;
}

static void Put(Tcl_Obj *l, const char *k, Tcl_Obj *v)
{
    Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj(k, -1));
    Tcl_ListObjAppendElement(NULL, l, v);
}

int TuiPack_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"configure", "forget", "info", "propagate", "slaves", NULL};

    enum { CONFIGURE, FORGET, INFO, PROPAGATE, SLAVES };

    App *app = (App *)cd;
    Win *w;
    int k;

    if (objc < 2) {
        Tcl_WrongNumArgs(interp, 1, objv, "option arg ?arg ...?");
        return TCL_ERROR;
    }
    if (Tcl_GetString(objv[1])[0] == '.') {
        return PackConfigure(interp, app, objc - 1, objv + 1);
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    switch (k) {
    case CONFIGURE:
        return PackConfigure(interp, app, objc - 2, objv + 2);
    case FORGET:
        return ForgetList(interp, app, objc, objv, MGR_PACK);
    case PROPAGATE:
        return Propagate(interp, app, objc, objv);
    case SLAVES:
        return Slaves(interp, app, objc, objv, MGR_PACK);
    case INFO: {
        Tcl_Obj *l;
        GeomInfo *g;
        if (objc != 3) {
            Tcl_WrongNumArgs(interp, 2, objv, "window");
            return TCL_ERROR;
        }
        if (!(w = TuiWin_FromObj(interp, app, objv[2]))) {
            return TCL_ERROR;
        }
        if (w->mgr != MGR_PACK) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("window \"%s\" isn't packed", w->path));
            return TCL_ERROR;
        }
        g = w->gi;
        l = Tcl_NewListObj(0, NULL);
        Put(l, "-in", Tcl_NewStringObj(w->master->path, -1));
        Put(l, "-anchor", Tcl_NewStringObj(tuiAnchorNames[g->anchor], -1));
        Put(l, "-expand", Tcl_NewIntObj(g->expand));
        Put(l, "-fill", Tcl_NewStringObj(g->fillx ? (g->filly ? "both" : "x") : g->filly ? "y" : "none", -1));
        Put(l, "-ipadx", Tcl_NewIntObj(TUI_PXX(g->ipadx)));
        Put(l, "-ipady", Tcl_NewIntObj(TUI_PXY(g->ipady)));
        TuiGeom_PadObj(l, "-padx", g->padL, g->padR);
        TuiGeom_PadObj(l, "-pady", g->padT, g->padB);
        Put(l, "-side", Tcl_NewStringObj(sideNames[g->side], -1));
        Tcl_SetObjResult(interp, l);
        return TCL_OK;
    }
    }
    return TCL_OK;
}

/* ----------------------------------------------------------------- place */

static int Round(double d)
{
    return (int)(d < 0 ? d - 0.5 : d + 0.5);
}

void TuiPlace_Arrange(Win *m)
{
    Win *s;
    for (s = m->firstSlave; s; s = s->nextSlave) {
        GeomInfo *g = s->gi;
        int mx, my, mw, mh, x, y, w, h, ax, ay;
        double fx, fy;
        if (s->mgr != MGR_PLACE) {
            continue;
        }
        mx = g->outside ? 0 : m->inL;
        my = g->outside ? 0 : m->inT;
        mw = m->w - (g->outside ? 0 : m->inL + m->inR);
        mh = m->h - (g->outside ? 0 : m->inT + m->inB);
        fx = g->x + mx + g->relx * mw;
        fy = g->y + my + g->rely * mh;
        x = Round(fx);
        y = Round(fy);
        w = s->reqW;
        h = s->reqH;
        /* 丸めで隙間や重なりが出ないよう、右下の端を丸めてから幅を求める。 */
        if (g->hasRelW) {
            w = Round(fx + g->relw * mw) - x;
        }
        if (g->hasW) {
            w = g->width + (g->hasRelW ? w : 0);
        }
        if (g->hasRelH) {
            h = Round(fy + g->relh * mh) - y;
        }
        if (g->hasH) {
            h = g->height + (g->hasRelH ? h : 0);
        }
        TuiAnchor_Place(g->anchor, 0, 0, w, h, &ax, &ay);
        if (w < 1) {
            w = 1;   /* Tkと同じく、補正はアンカーの計算後に行う */
        }
        if (h < 1) {
            h = 1;
        }
        TuiGeom_SetSlave(s, x + ax, y + ay, w, h);
    }
}

static int PlaceConfigure(Tcl_Interp *interp, App *app, int objc, Tcl_Obj *const objv[])
{
    static const char *const opts[] = {"-anchor", "-bordermode", "-height", "-in", "-relheight", "-relwidth",
                                       "-relx",   "-rely",       "-width",  "-x",  "-y",         NULL};

    enum { ANCHOR, BORDERMODE, HEIGHT, IN, RELHEIGHT, RELWIDTH, RELX, RELY, WIDTH, X, Y };

    static const char *const modes[] = {"inside", "outside", "ignore", NULL};
    Win *w = TuiWin_FromObj(interp, app, objv[0]), *master;
    GeomInfo g;
    int i, k, code = TCL_OK;

    if (!w) {
        return TCL_ERROR;
    }
    if (objc % 2 == 0) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("value for \"%s\" missing", Tcl_GetString(objv[objc - 1])));
        return TCL_ERROR;
    }
    if (w->mgr == MGR_PLACE) {
        g = *w->gi;
        master = w->master;
    } else {
        memset(&g, 0, sizeof g);
        g.anchor = ANCHOR_NW;
        master = w->parent ? w->parent : w;
    }
    for (i = 1; i < objc && code == TCL_OK; i += 2) {
        Tcl_Obj *v = objv[i + 1];
        int set = Tcl_GetString(v)[0] != 0;
        if (Tcl_GetIndexFromObj(interp, objv[i], opts, "option", 0, &k) != TCL_OK) {
            return TCL_ERROR;
        }
        switch (k) {
        case ANCHOR:
            code = TuiGet_Anchor(interp, v, &g.anchor);
            break;
        case BORDERMODE:
            code = Tcl_GetIndexFromObj(interp, v, modes, "bordermode", 0, &g.outside);
            break;
        case HEIGHT:
            g.hasH = set;
            if (set) {
                code = TuiGet_Pixels(interp, v, PX_H, &g.height);
            }
            break;
        case WIDTH:
            g.hasW = set;
            if (set) {
                code = TuiGet_Pixels(interp, v, PX_W, &g.width);
            }
            break;
        case RELHEIGHT:
            g.hasRelH = set;
            if (set) {
                code = Tcl_GetDoubleFromObj(interp, v, &g.relh);
            }
            break;
        case RELWIDTH:
            g.hasRelW = set;
            if (set) {
                code = Tcl_GetDoubleFromObj(interp, v, &g.relw);
            }
            break;
        case RELX:
            code = Tcl_GetDoubleFromObj(interp, v, &g.relx);
            break;
        case RELY:
            code = Tcl_GetDoubleFromObj(interp, v, &g.rely);
            break;
        case X:
            code = TuiGet_Pixels(interp, v, PX_X, &g.x);
            break;
        case Y:
            code = TuiGet_Pixels(interp, v, PX_Y, &g.y);
            break;
        case IN:
            if (!(master = TuiWin_FromObj(interp, app, v))) {
                code = TCL_ERROR;
            }
            break;
        }
    }
    if (code != TCL_OK || TuiGeom_Manage(interp, w, master, MGR_PLACE) != TCL_OK) {
        return TCL_ERROR;
    }
    *w->gi = g;
    return TCL_OK;
}

int TuiPlace_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"configure", "forget", "info", "slaves", NULL};
    App *app = (App *)cd;
    int k;

    if (objc < 3) {
        Tcl_WrongNumArgs(interp, 1, objv, "option|pathName args");
        return TCL_ERROR;
    }
    if (Tcl_GetString(objv[1])[0] == '.') {
        return PlaceConfigure(interp, app, objc - 1, objv + 1);
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    if (k == 0) {
        return PlaceConfigure(interp, app, objc - 2, objv + 2);
    }
    if (k == 1) {
        return ForgetList(interp, app, objc, objv, MGR_PLACE);
    }
    if (k == 3) {
        return Slaves(interp, app, objc, objv, MGR_PLACE);
    }
    {
        Win *w = TuiWin_FromObj(interp, app, objv[2]);
        Tcl_Obj *l;
        GeomInfo *g;
        if (!w) {
            return TCL_ERROR;
        }
        if (w->mgr != MGR_PLACE) {
            return TCL_OK;
        }
        g = w->gi;
        l = Tcl_NewListObj(0, NULL);
        Put(l, "-in", Tcl_NewStringObj(w->master->path, -1));
        Put(l, "-x", Tcl_NewIntObj(TUI_PXX(g->x)));
        Put(l, "-relx", Tcl_NewDoubleObj(g->relx));
        Put(l, "-y", Tcl_NewIntObj(TUI_PXY(g->y)));
        Put(l, "-rely", Tcl_NewDoubleObj(g->rely));
        Put(l, "-width", g->hasW ? Tcl_NewIntObj(TUI_PXX(g->width)) : Tcl_NewObj());
        Put(l, "-relwidth", g->hasRelW ? Tcl_NewDoubleObj(g->relw) : Tcl_NewObj());
        Put(l, "-height", g->hasH ? Tcl_NewIntObj(TUI_PXY(g->height)) : Tcl_NewObj());
        Put(l, "-relheight", g->hasRelH ? Tcl_NewDoubleObj(g->relh) : Tcl_NewObj());
        Put(l, "-anchor", Tcl_NewStringObj(tuiAnchorNames[g->anchor], -1));
        Put(l, "-bordermode", Tcl_NewStringObj(g->outside ? "outside" : "inside", -1));
        Tcl_SetObjResult(interp, l);
    }
    return TCL_OK;
}
