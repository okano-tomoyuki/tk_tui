/* tuitk_wm.c -- wm / winfo / tk / tkwait / raise / lower / bell */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tuitk_int.h"

static void SetInt(Tcl_Interp *interp, int v)
{
    Tcl_SetObjResult(interp, Tcl_NewIntObj(v));
}

static void SetStr(Tcl_Interp *interp, const char *s)
{
    Tcl_SetObjResult(interp, Tcl_NewStringObj(s, -1));
}

/* wmやwinfoで大きさを問われたとき、実際の画面サイズが必要になるので開いておく。 */
static void ScreenSize(App *app, int *w, int *h)
{
    if (TuiApp_Screen(app, NULL) == TCL_OK) {
        TuiScreen_Size(w, h);
    } else {
        *w = 80;
        *h = 24;
    }
}

/* -------------------------------------------------------------------- wm */

void TuiWm_Close(Win *w)
{
    Tcl_HashEntry *e = Tcl_FindHashEntry(&w->top->protocols, "WM_DELETE_WINDOW");
    Tcl_Interp *interp = w->app->interp;
    if (e) {
        Tcl_Obj *script = (Tcl_Obj *)Tcl_GetHashValue(e);
        int code;
        Tcl_IncrRefCount(script);
        Tcl_Preserve(interp);
        code = Tcl_EvalObjEx(interp, script, TCL_EVAL_GLOBAL);
        if (code != TCL_OK) {
            Tcl_BackgroundException(interp, code);
        }
        Tcl_Release(interp);
        Tcl_DecrRefCount(script);
    } else {
        TuiWin_Destroy(w);
    }
}

static int ParseGeometry(Tcl_Interp *interp, Top *t, const char *s)
{
    const char *p = s;
    char *end;
    long w = -1, h = -1, x = 0, y = 0;
    int right = 0, bottom = 0, pos = 0;

    if (!*s) {
        t->userW = t->userH = t->hasPos = 0;
        return TCL_OK;
    }
    if (*p == '=') {
        p++;
    }
    if (*p != '+' && *p != '-') {
        w = strtol(p, &end, 10);
        if (end == p || *end != 'x' || w < 0) {
            goto bad;
        }
        p = end + 1;
        h = strtol(p, &end, 10);
        if (end == p || h < 0) {
            goto bad;
        }
        p = end;
    }
    if (*p) {
        if (*p != '+' && *p != '-') {
            goto bad;
        }
        right = *p++ == '-';
        x = strtol(p, &end, 10);
        if (end == p) {
            goto bad;
        }
        p = end;
        if (*p != '+' && *p != '-') {
            goto bad;
        }
        bottom = *p++ == '-';
        y = strtol(p, &end, 10);
        if (end == p || *end) {
            goto bad;
        }
        pos = 1;
    }
    if (w >= 0) {
        t->userW = TuiCell_Size((double)w, PX_W);
        t->userH = TuiCell_Size((double)h, PX_H);
    }
    if (pos) {
        t->hasPos = 1;
        t->posX = TuiCell_At((int)x, 0);
        t->posY = TuiCell_At((int)y, 1);
        t->fromRight = right;
        t->fromBottom = bottom;
    }
    return TCL_OK;
bad:
    Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad geometry specifier \"%s\"", s));
    return TCL_ERROR;
}

/* 最小化を解き、手前に出してフォーカスを移す(タスクバー、F6)。 */
void TuiWm_Show(Win *w)
{
    App *app = w->app;
    w->top->iconic = 0;
    TuiWin_Restack(w, NULL, 1);
    TuiApp_Relayout(app);
    /* まだ表示していない窓は、配置して表示したときにフォーカスを移す。 */
    if (w->flags & WF_MAPPED) {
        TuiFocus_Activate(app, w);
    }
}

void TuiWm_Iconify(Win *w)
{
    w->top->iconic = 1;
    TuiApp_Relayout(w->app);
}

void TuiWm_ToggleZoom(Win *w)
{
    w->top->zoomed = !w->top->zoomed;
    TuiApp_Relayout(w->app);
}

/* 画面のうち、窓を置ける範囲(タスクバーの行を除く)。 */
static void WorkSize(App *app, int *w, int *h)
{
    ScreenSize(app, w, h);
    if (*h > 1 && TuiTaskbar_Shown(app)) {
        (*h)--;
    }
}

static const char *State(Top *t)
{
    return t->withdrawn ? "withdrawn" : t->iconic ? "iconic" : t->zoomed ? "zoomed" : "normal";
}

/* wm attributes。-zoomedと-fullscreenは実際に変えられる。他は端末に該当するものが無いので、設定は無視する。 */
static int WmAttributes(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const names[] = {"-alpha", "-fullscreen", "-topmost", "-type", "-zoomed", NULL};
    Top *t = w->top;
    int i, k, v;
    if (objc == 3) {
        Tcl_Obj *l = Tcl_NewListObj(0, NULL);
        for (i = 0; names[i]; i++) {
            Tcl_Obj *value;
            switch (i) {
            case 0:
                value = Tcl_NewStringObj("1.0", -1);
                break;
            case 1:
                value = Tcl_NewIntObj(t->fullscreen);
                break;
            case 4:
                value = Tcl_NewIntObj(t->zoomed);
                break;
            case 3:
                value = Tcl_NewStringObj("", -1);
                break;
            default:
                value = Tcl_NewIntObj(0);
                break;
            }
            Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj(names[i], -1));
            Tcl_ListObjAppendElement(NULL, l, value);
        }
        Tcl_SetObjResult(interp, l);
        return TCL_OK;
    }
    if (objc == 4) {
        if (Tcl_GetIndexFromObj(interp, objv[3], names, "attribute", 0, &k) != TCL_OK) {
            return TCL_ERROR;
        }
        switch (k) {
        case 0:
            SetStr(interp, "1.0");
            break;
        case 1:
            SetInt(interp, t->fullscreen);
            break;
        case 4:
            SetInt(interp, t->zoomed);
            break;
        case 3:
            SetStr(interp, "");
            break;
        default:
            SetInt(interp, 0);
            break;
        }
        return TCL_OK;
    }
    if (objc % 2 == 0) {
        Tcl_WrongNumArgs(interp, 2, objv, "window ?-attribute ?value ...??");
        return TCL_ERROR;
    }
    for (i = 3; i < objc; i += 2) {
        if (Tcl_GetIndexFromObj(interp, objv[i], names, "attribute", 0, &k) != TCL_OK) {
            return TCL_ERROR;
        }
        if (k == 1 || k == 2 || k == 4) {
            if (Tcl_GetBooleanFromObj(interp, objv[i + 1], &v) != TCL_OK) {
                return TCL_ERROR;
            }
            if (k == 1) {
                t->fullscreen = v;
            }
            if (k == 4) {
                t->zoomed = v;
            }
        }
    }
    TuiApp_Relayout(w->app);
    return TCL_OK;
}

static int GeometryResult(Tcl_Interp *interp, Win *w)
{
    int m = TuiWin_HasDecoration(w) ? 1 : 0;
    Tcl_SetObjResult(interp, Tcl_ObjPrintf("%dx%d+%d+%d", TUI_PXX(w->w), TUI_PXY(w->h), TUI_PXX(w->x - m),
                                           TUI_PXY(w->y - m - (w->top->bar != NULL))));
    return TCL_OK;
}

static int WmProtocol(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    Tcl_HashTable *tab = &w->top->protocols;
    Tcl_HashEntry *e;
    int isNew;
    if (objc == 3) {
        Tcl_HashSearch s;
        Tcl_Obj *l = Tcl_NewListObj(0, NULL);
        for (e = Tcl_FirstHashEntry(tab, &s); e; e = Tcl_NextHashEntry(&s)) {
            Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj((char *)Tcl_GetHashKey(tab, e), -1));
        }
        Tcl_SetObjResult(interp, l);
        return TCL_OK;
    }
    e = Tcl_FindHashEntry(tab, Tcl_GetString(objv[3]));
    if (objc == 4) {
        if (e) {
            Tcl_SetObjResult(interp, (Tcl_Obj *)Tcl_GetHashValue(e));
        }
        return TCL_OK;
    }
    if (e) {
        Tcl_DecrRefCount((Tcl_Obj *)Tcl_GetHashValue(e));
        Tcl_DeleteHashEntry(e);
    }
    if (*Tcl_GetString(objv[4])) {
        e = Tcl_CreateHashEntry(tab, Tcl_GetString(objv[3]), &isNew);
        Tcl_IncrRefCount(objv[4]);
        Tcl_SetHashValue(e, objv[4]);
    }
    return TCL_OK;
}

int TuiWm_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"aspect",       "attributes", "client",    "colormapwindows", "command",
                                       "deiconify",    "focusmodel", "frame",     "geometry",        "group",
                                       "iconbitmap",   "iconify",    "iconmask",  "iconname",        "iconphoto",
                                       "iconposition", "iconwindow", "maxsize",   "minsize",         "overrideredirect",
                                       "positionfrom", "protocol",   "resizable", "sizefrom",        "stackorder",
                                       "state",        "title",      "transient", "withdraw",        NULL};

    enum {
        ASPECT,
        ATTRIBUTES,
        CLIENT,
        COLORMAP,
        COMMAND,
        DEICONIFY,
        FOCUSMODEL,
        FRAME,
        GEOMETRY,
        GROUP,
        ICONBITMAP,
        ICONIFY,
        ICONMASK,
        ICONNAME,
        ICONPHOTO,
        ICONPOSITION,
        ICONWINDOW,
        MAXSIZE,
        MINSIZE,
        OVERRIDE,
        POSITIONFROM,
        PROTOCOL,
        RESIZABLE,
        SIZEFROM,
        STACKORDER,
        STATE,
        TITLE,
        TRANSIENT,
        WITHDRAW
    };

    App *app = (App *)cd;
    Win *w;
    Top *t;
    int k, a, b;

    if (objc < 3) {
        Tcl_WrongNumArgs(interp, 1, objv, "option window ?arg ...?");
        return TCL_ERROR;
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    if (!(w = TuiWin_FromObj(interp, app, objv[2]))) {
        return TCL_ERROR;
    }
    if (!(w->flags & WF_TOPLEVEL)) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("window \"%s\" isn't a top-level window", w->path));
        return TCL_ERROR;
    }
    t = w->top;
    switch (k) {
    case TITLE:
        if (objc == 3) {
            SetStr(interp, t->title ? t->title : w->name);
            return TCL_OK;
        }
        {
            const char *s = Tcl_GetString(objv[3]);
            if (t->title) {
                ckfree(t->title);
            }
            t->title = strcpy(ckalloc(strlen(s) + 1), s);
        }
        TuiApp_Redraw(app);
        return TCL_OK;
    case GEOMETRY:
        if (objc == 3) {
            return GeometryResult(interp, w);
        }
        if (ParseGeometry(interp, t, Tcl_GetString(objv[3])) != TCL_OK) {
            return TCL_ERROR;
        }
        TuiApp_Relayout(app);
        return TCL_OK;
    case ICONNAME:
        if (objc == 3) {
            SetStr(interp, t->iconName ? t->iconName : "");
            return TCL_OK;
        }
        {
            const char *s = Tcl_GetString(objv[3]);
            if (t->iconName) {
                ckfree(t->iconName);
            }
            t->iconName = strcpy(ckalloc(strlen(s) + 1), s);
        }
        return TCL_OK;
    case ATTRIBUTES:
        return WmAttributes(interp, w, objc, objv);
    case WITHDRAW:
        t->withdrawn = 1;
        TuiApp_Relayout(app);
        return TCL_OK;
    case ICONIFY:
        if (t->transient) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("can't iconify \"%s\": it is a transient", w->path));
            return TCL_ERROR;
        }
        t->iconic = 1;
        t->withdrawn = 0;
        TuiApp_Relayout(app);
        return TCL_OK;
    case DEICONIFY:
        t->withdrawn = t->iconic = 0;
        TuiWm_Show(w);
        return TCL_OK;
    case STATE: {
        static const char *const states[] = {"normal", "iconic", "withdrawn", "zoomed", NULL};
        int s;
        if (objc == 3) {
            SetStr(interp, State(t));
            return TCL_OK;
        }
        if (Tcl_GetIndexFromObj(interp, objv[3], states, "argument", 0, &s) != TCL_OK) {
            return TCL_ERROR;
        }
        t->withdrawn = s == 2;
        t->iconic = s == 1;
        if (s == 0 || s == 3) {
            t->zoomed = s == 3;
        }
        if (s == 0 || s == 3) {
            TuiWin_Restack(w, NULL, 1);
        }
        TuiApp_Relayout(app);
        return TCL_OK;
    }
    case PROTOCOL:
        if (objc > 5) {
            Tcl_WrongNumArgs(interp, 2, objv, "window ?name? ?command?");
            return TCL_ERROR;
        }
        return WmProtocol(interp, w, objc, objv);
    case OVERRIDE:
        if (objc == 3) {
            SetInt(interp, t->override);
            return TCL_OK;
        }
        if (Tcl_GetBooleanFromObj(interp, objv[3], &t->override) != TCL_OK) {
            return TCL_ERROR;
        }
        TuiApp_Relayout(app);
        return TCL_OK;
    case TRANSIENT:
        if (objc == 3) {
            if (t->transient) {
                SetStr(interp, t->transient->path);
            }
            return TCL_OK;
        }
        if (!*Tcl_GetString(objv[3])) {
            t->transient = NULL;
            return TCL_OK;
        }
        {
            Win *m = TuiWin_FromObj(interp, app, objv[3]);
            if (!m) {
                return TCL_ERROR;
            }
            t->transient = TuiWin_Top(m);
        }
        return TCL_OK;
    case RESIZABLE:
        if (objc == 3) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("%d %d", t->resizableW, t->resizableH));
            TuiResult_List(interp);
            return TCL_OK;
        }
        if (objc != 5) {
            Tcl_WrongNumArgs(interp, 2, objv, "window ?width height?");
            return TCL_ERROR;
        }
        if (Tcl_GetBooleanFromObj(interp, objv[3], &a) != TCL_OK ||
            Tcl_GetBooleanFromObj(interp, objv[4], &b) != TCL_OK) {
            return TCL_ERROR;
        }
        t->resizableW = a;
        t->resizableH = b;
        return TCL_OK;
    case MINSIZE:
    case MAXSIZE:
        if (objc == 3) {
            if (k == MINSIZE) {
                a = t->minW > 0 ? t->minW : 1;
                b = t->minH > 0 ? t->minH : 1;
            } else {
                WorkSize(app, &a, &b);
                if (t->maxW) {
                    a = t->maxW;
                }
                if (t->maxH) {
                    b = t->maxH;
                }
            }
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("%d %d", TUI_PXX(a), TUI_PXY(b)));
            TuiResult_List(interp);
            return TCL_OK;
        }
        if (objc != 5) {
            Tcl_WrongNumArgs(interp, 2, objv, "window ?width height?");
            return TCL_ERROR;
        }
        if (Tcl_GetIntFromObj(interp, objv[3], &a) != TCL_OK || Tcl_GetIntFromObj(interp, objv[4], &b) != TCL_OK) {
            return TCL_ERROR;
        }
        a = a > 0 ? TuiCell_Size(a, PX_W) : 0;
        b = b > 0 ? TuiCell_Size(b, PX_H) : 0;
        if (k == MINSIZE) {
            t->minW = a;
            t->minH = b;
        } else {
            t->maxW = a;
            t->maxH = b;
        }
        TuiApp_Relayout(app);
        return TCL_OK;
    case STACKORDER: {
        Tcl_Obj *l = Tcl_NewListObj(0, NULL);
        for (w = app->firstTop; w; w = w->top->next) {
            if (w->flags & WF_MAPPED) {
                Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj(w->path, -1));
            }
        }
        Tcl_SetObjResult(interp, l);
        return TCL_OK;
    }
    default:
        /* アイコンやウィンドウマネージャ固有の設定は、端末では意味を持たないため無視する。 */
        return TCL_OK;
    }
}

int TuiRaise_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    App *app = (App *)cd;
    int above = strstr(Tcl_GetString(objv[0]), "raise") != NULL;
    Win *w, *ref = NULL;
    if (objc < 2 || objc > 3) {
        Tcl_WrongNumArgs(interp, 1, objv, above ? "window ?aboveThis?" : "window ?belowThis?");
        return TCL_ERROR;
    }
    if (!(w = TuiWin_FromObj(interp, app, objv[1]))) {
        return TCL_ERROR;
    }
    if (objc == 3 && !(ref = TuiWin_FromObj(interp, app, objv[2]))) {
        return TCL_ERROR;
    }
    TuiWin_Restack(w, ref, above);
    return TCL_OK;
}

int TuiLower_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    return TuiRaise_Cmd(cd, interp, objc, objv);
}

int TuiBell_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    TUI_UNUSED(cd);
    TUI_UNUSED(interp);
    TUI_UNUSED(objc);
    TUI_UNUSED(objv);
    TuiScreen_Beep();
    return TCL_OK;
}

/* ----------------------------------------------------------------- winfo */

/* ウィンドウごとに違う、正の整数。 */
static unsigned WinId(const Win *w)
{
    return (unsigned)(((size_t)(const void *)w >> 3) & 0x7FFFFFFF);
}

int TuiWinfo_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"cells",
                                       "children",
                                       "class",
                                       "colormapfull",
                                       "containing",
                                       "depth",
                                       "exists",
                                       "fpixels",
                                       "geometry",
                                       "height",
                                       "id",
                                       "interps",
                                       "ismapped",
                                       "manager",
                                       "name",
                                       "parent",
                                       "pathname",
                                       "pixels",
                                       "pointerx",
                                       "pointerxy",
                                       "pointery",
                                       "reqheight",
                                       "reqwidth",
                                       "rgb",
                                       "rootx",
                                       "rooty",
                                       "screen",
                                       "screencells",
                                       "screendepth",
                                       "screenheight",
                                       "screenmmheight",
                                       "screenmmwidth",
                                       "screenvisual",
                                       "screenwidth",
                                       "server",
                                       "toplevel",
                                       "viewable",
                                       "visual",
                                       "vrootheight",
                                       "vrootwidth",
                                       "vrootx",
                                       "vrooty",
                                       "width",
                                       "x",
                                       "y",
                                       NULL};

    enum {
        CELLS,
        CHILDREN,
        CLASS,
        COLORMAPFULL,
        CONTAINING,
        DEPTH,
        EXISTS,
        FPIXELS,
        GEOMETRY,
        HEIGHT,
        ID,
        INTERPS,
        ISMAPPED,
        MANAGER,
        NAME,
        PARENT,
        PATHNAME,
        PIXELS,
        POINTERX,
        POINTERXY,
        POINTERY,
        REQHEIGHT,
        REQWIDTH,
        RGB,
        ROOTX,
        ROOTY,
        SCREEN,
        SCREENCELLS,
        SCREENDEPTH,
        SCREENHEIGHT,
        SCREENMMHEIGHT,
        SCREENMMWIDTH,
        SCREENVISUAL,
        SCREENWIDTH,
        SERVER,
        TOPLEVEL,
        VIEWABLE,
        VISUAL,
        VROOTHEIGHT,
        VROOTWIDTH,
        VROOTX,
        VROOTY,
        WIDTH,
        X,
        Y
    };

    static const char *const mgrs[] = {"", "pack", "grid", "place", "wm", ""};
    App *app = (App *)cd;
    Win *w;
    int k, a, b;

    if (objc == 2 && strcmp(Tcl_GetString(objv[1]), "interps") == 0) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj(app->appName, -1));
        return TCL_OK;
    }
    if (objc < 3) {
        Tcl_WrongNumArgs(interp, 1, objv, "option ?arg ...?");
        return TCL_ERROR;
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    if (k == EXISTS) {
        w = app->root ? TuiWin_Find(app, Tcl_GetString(objv[2])) : NULL;
        SetInt(interp, w && !(w->flags & WF_DEAD));
        return TCL_OK;
    }
    if (k == PATHNAME) {
        Tcl_HashSearch s;
        Tcl_HashEntry *e;
        const char *id = Tcl_GetString(objv[objc - 1]);
        if (Tcl_GetIntFromObj(interp, objv[objc - 1], &a) != TCL_OK) {
            return TCL_ERROR;
        }
        for (e = Tcl_FirstHashEntry(&app->windows, &s); e; e = Tcl_NextHashEntry(&s)) {
            w = (Win *)Tcl_GetHashValue(e);
            if (WinId(w) == (unsigned)a) {
                SetStr(interp, w->path);
                return TCL_OK;
            }
        }
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("window id \"%s\" doesn't exist in this application", id));
        return TCL_ERROR;
    }
    if (k == CONTAINING) {
        int i = 2;
        if (strcmp(Tcl_GetString(objv[2]), "-displayof") == 0) {
            i = 4;
        }
        if (objc != i + 2) {
            Tcl_WrongNumArgs(interp, 2, objv, "?-displayof window? rootX rootY");
            return TCL_ERROR;
        }
        if (TuiGet_Coord(interp, objv[i], 0, &a) != TCL_OK || TuiGet_Coord(interp, objv[i + 1], 1, &b) != TCL_OK) {
            return TCL_ERROR;
        }
        w = TuiWin_At(app, a, b, NULL, NULL);
        if (w) {
            SetStr(interp, w->path);
        }
        return TCL_OK;
    }
    if (!(w = TuiWin_FromObj(interp, app, objv[2]))) {
        return TCL_ERROR;
    }
    if ((k == FPIXELS || k == PIXELS || k == RGB) ? objc != 4 : objc != 3) {
        Tcl_WrongNumArgs(interp, 2, objv,
                         k == RGB                      ? "window colorName"
                         : k == PIXELS || k == FPIXELS ? "window number"
                                                       : "window");
        return TCL_ERROR;
    }
    switch (k) {
    case CHILDREN: {
        Tcl_Obj *l = Tcl_NewListObj(0, NULL);
        for (w = w->firstChild; w; w = w->next) {
            Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj(w->path, -1));
        }
        Tcl_SetObjResult(interp, l);
        break;
    }
    case CLASS:
        SetStr(interp, w->className);
        break;
    case DEPTH:
        SetInt(interp, 24);
        break;
    case VISUAL:
        SetStr(interp, "truecolor");
        break;
    case SCREEN:
        SetStr(interp, ":0.0");
        break;
    case GEOMETRY:
        Tcl_SetObjResult(interp,
                         Tcl_ObjPrintf("%dx%d+%d+%d", TUI_PXX(w->w), TUI_PXY(w->h), TUI_PXX(w->x), TUI_PXY(w->y)));
        break;
    case WIDTH:
        TuiWin_Unit(w, &a, &b);
        SetInt(interp, w->w * a);
        break;
    case HEIGHT:
        TuiWin_Unit(w, &a, &b);
        SetInt(interp, w->h * b);
        break;
    case X:
        SetInt(interp, TUI_PXX(w->x));
        break;
    case Y:
        SetInt(interp, TUI_PXY(w->y));
        break;
    case ID:
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("0x%x", WinId(w)));
        break;
    case ISMAPPED:
        SetInt(interp, !!(w->flags & WF_MAPPED));
        break;
    case VIEWABLE:
        SetInt(interp, TuiWin_Viewable(w));
        break;
    case MANAGER:
        SetStr(interp, w->mgr == MGR_CONTAINER ? w->master->container->name : mgrs[w->mgr]);
        break;
    case NAME:
        SetStr(interp, w->parent ? w->name : app->appName);
        break;
    case PARENT:
        SetStr(interp, w->parent ? w->parent->path : "");
        break;
    case TOPLEVEL:
        SetStr(interp, TuiWin_Top(w)->path);
        break;
    case REQWIDTH:
    case REQHEIGHT:
        TuiGeom_MeasureAll(app);
        SetInt(interp, k == REQWIDTH ? TUI_PXX(w->reqW) : TUI_PXY(w->reqH));
        break;
    case ROOTX:
    case ROOTY:
        TuiWin_RootPos(w, &a, &b);
        SetInt(interp, k == ROOTX ? TUI_PXX(a) : TUI_PXY(b));
        break;
    case SCREENWIDTH:
    case SCREENHEIGHT:
    case VROOTWIDTH:
    case VROOTHEIGHT:
        ScreenSize(app, &a, &b);
        SetInt(interp, k == SCREENWIDTH || k == VROOTWIDTH ? TUI_PXX(a) : TUI_PXY(b));
        break;
    case CELLS:
    case SCREENCELLS:
        SetInt(interp, 256);
        break;
    case COLORMAPFULL:
        SetInt(interp, 0);
        break;
    case INTERPS:
        SetStr(interp, app->appName);
        break;
    case SCREENDEPTH:
        SetInt(interp, 24);
        break;
    case SCREENVISUAL:
        SetStr(interp, "truecolor");
        break;
    case SERVER:
        SetStr(interp, "tuitk");
        break;
    case SCREENMMWIDTH:                    /* 1セルを、96dpiの8x16ピクセルとみなす */
    case SCREENMMHEIGHT:
        ScreenSize(app, &a, &b);
        SetInt(interp,
               (int)((k == SCREENMMWIDTH ? a * (tuiUnitW > 1 ? tuiUnitW : 8) : b * (tuiUnitH > 1 ? tuiUnitH : 16)) *
                         25.4 / 96 +
                     0.5));
        break;
    case VROOTX:
    case VROOTY:
        SetInt(interp, 0);
        break;
    case POINTERX:
        SetInt(interp, TUI_PXX(app->ptrX) + tuiUnitW / 2);
        break;
    case POINTERY:
        SetInt(interp, TUI_PXY(app->ptrY) + tuiUnitH / 2);
        break;
    case POINTERXY:
        Tcl_SetObjResult(interp,
                         Tcl_ObjPrintf("%d %d", TUI_PXX(app->ptrX) + tuiUnitW / 2, TUI_PXY(app->ptrY) + tuiUnitH / 2));
        break;
    case PIXELS:
    case FPIXELS:
        if (TuiGet_Pixels(interp, objv[3], PX_X, &a) != TCL_OK) {
            return TCL_ERROR;
        }
        a = TUI_PXX(a);
        if (Tcl_GetIntFromObj(NULL, objv[3], &b) == TCL_OK) {
            a = b;
        }
        if (k == PIXELS) {
            SetInt(interp, a);
        } else {
            Tcl_SetObjResult(interp, Tcl_NewDoubleObj(a));
        }
        break;
    case RGB:
        if (TuiGet_Color(interp, Tcl_GetString(objv[3]), &a) != TCL_OK) {
            return TCL_ERROR;
        }
        if (a < 0) {
            a = 0;
        }
        Tcl_SetObjResult(interp,
                         Tcl_ObjPrintf("%d %d %d", (a >> 16 & 255) * 257, (a >> 8 & 255) * 257, (a & 255) * 257));
        break;
    }
    return TCL_OK;
}

/* tuitk::pixelcell ?幅 高さ? -- 配置の寸法もピクセルとみなし、セルに換算する。1 1で元に戻す */
int TuiPixelCell_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    App *app = (App *)cd;
    int w, h, on, i;
    Tcl_Obj *v[3];
    if (objc == 1) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("%d %d", tuiUnitW, tuiUnitH));
        return TCL_OK;
    }
    if (objc != 3) {
        Tcl_WrongNumArgs(interp, 1, objv, "?width height?");
        return TCL_ERROR;
    }
    if (Tcl_GetIntFromObj(interp, objv[1], &w) != TCL_OK || Tcl_GetIntFromObj(interp, objv[2], &h) != TCL_OK) {
        return TCL_ERROR;
    }
    if (w < 1 || h < 1 || w > 1000 || h > 1000) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj("cell size must be between 1 and 1000", -1));
        return TCL_ERROR;
    }
    if (w == tuiUnitW && h == tuiUnitH) {
        return TCL_OK;
    }
    if (app->root && app->root->firstChild) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj("cell size must be set before creating widgets", -1));
        return TCL_ERROR;
    }
    tuiUnitW = w;
    tuiUnitH = h;
    /* canvasと画像も同じ縮尺にそろえる。 */
    on = w * h > 1;
    v[0] = objv[0];
    v[1] = Tcl_NewIntObj(on ? w : 8);
    v[2] = Tcl_NewIntObj(on ? h : 16);
    for (i = 1; i < 3; i++) {
        Tcl_IncrRefCount(v[i]);
    }
    i = TuiCanvasCell_Cmd(cd, interp, 3, v);
    if (i == TCL_OK) {
        i = TuiImageCell_Cmd(cd, interp, 3, v);
    }
    Tcl_DecrRefCount(v[1]);
    Tcl_DecrRefCount(v[2]);
    return i;
}

/* -------------------------------------------------------------------- tk */

int TuiTk_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"appname", "inactive", "scaling", "windowingsystem", NULL};
    App *app = (App *)cd;
    int k;
    if (objc < 2) {
        Tcl_WrongNumArgs(interp, 1, objv, "subcommand ?arg ...?");
        return TCL_ERROR;
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "subcommand", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    switch (k) {
    case 0:
        if (objc == 3) {
            const char *s = Tcl_GetString(objv[2]);
            char *copy = strcpy(ckalloc(strlen(s) + 1), s);
            ckfree(app->appName);
            app->appName = copy;
        }
        SetStr(interp, app->appName);
        break;
    case 1:
        SetInt(interp, -1);
        break;
    case 2:
        if (objc == 2) {
            Tcl_SetObjResult(interp, Tcl_NewDoubleObj(1.0));
        }
        break;
    case 3:
        SetStr(interp, "tui");
        break;
    }
    return TCL_OK;
}

static char *WaitTrace(ClientData cd, Tcl_Interp *interp, const char *n1, const char *n2, int flags)
{
    TUI_UNUSED(interp);
    TUI_UNUSED(n1);
    TUI_UNUSED(n2);
    TUI_UNUSED(flags);
    *(int *)cd = 1;
    return NULL;
}

int TuiTkwait_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"variable", "visibility", "window", NULL};
    const int flags = TCL_GLOBAL_ONLY | TCL_TRACE_WRITES | TCL_TRACE_UNSETS;
    App *app = (App *)cd;
    int k, done = 0;

    if (objc != 3) {
        Tcl_WrongNumArgs(interp, 1, objv, "variable|visibility|window name");
        return TCL_ERROR;
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    if (k == 0) {
        const char *name = Tcl_GetString(objv[2]);
        if (Tcl_TraceVar(interp, name, flags, WaitTrace, &done) != TCL_OK) {
            return TCL_ERROR;
        }
        while (!done && app->root) {
            Tcl_DoOneEvent(0);
        }
        Tcl_UntraceVar(interp, name, flags, WaitTrace, &done);
    } else {
        Win *w = TuiWin_FromObj(interp, app, objv[2]);
        if (!w) {
            return TCL_ERROR;
        }
        Tcl_Preserve(w);
        while (!(w->flags & WF_DEAD) && !(k == 1 && TuiWin_Viewable(w))) {
            Tcl_DoOneEvent(0);
        }
        done = w->flags & WF_DEAD;
        Tcl_Release(w);
        if (k == 1 && done) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("window \"%s\" was deleted before its visibility changed",
                                                   Tcl_GetString(objv[2])));
            return TCL_ERROR;
        }
    }
    Tcl_ResetResult(interp);
    return TCL_OK;
}
