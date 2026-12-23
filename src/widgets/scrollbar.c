/* scrollbar.c -- scrollbar / ttk::scrollbar */
#include <string.h>
#include "../tuitk_int.h"

typedef struct Scrollbar {
    const char *orient;
    int fg, bg, trough;
    double first, last;
} Scrollbar;

#define OFF(f) ((int)offsetof(Scrollbar, f))
#define END {NULL, NULL, NULL, NULL, OPT_STRING, -1}

/* clang-format off */
static const OptSpec scrollbarSpecs[] = {
    {"-activebackground", "activeBackground", "Foreground", "default", OPT_COLOR, -1},
    {"-activerelief", "activeRelief", "Relief", "raised", OPT_RELIEF, -1},
    {"-background", "background", "Background", "default", OPT_COLOR, OFF(fg)},
    {"-bd", "-borderwidth", "", "", OPT_SYNONYM, -1},
    {"-bg", "-background", "", "", OPT_SYNONYM, -1},
    {"-borderwidth", "borderWidth", "BorderWidth", "0", OPT_PIXELS, -1},
    {"-command", "command", "Command", "", OPT_STRING, -1},
    {"-cursor", "cursor", "Cursor", "", OPT_STRING, -1},
    {"-elementborderwidth", "elementBorderWidth", "BorderWidth", "-1", OPT_PIXELS, -1},
    {"-highlightbackground", "highlightBackground", "HighlightBackground", "default", OPT_COLOR, -1},
    {"-highlightcolor", "highlightColor", "HighlightColor", "default", OPT_COLOR, -1},
    {"-highlightthickness", "highlightThickness", "HighlightThickness", "0", OPT_PIXELS, -1},
    {"-jump", "jump", "Jump", "0", OPT_BOOL, -1},
    {"-orient", "orient", "Orient", "vertical", OPT_STRING, OFF(orient)},
    {"-relief", "relief", "Relief", "flat", OPT_RELIEF, -1},
    {"-repeatdelay", "repeatDelay", "RepeatDelay", "300", OPT_INT, -1},
    {"-repeatinterval", "repeatInterval", "RepeatInterval", "100", OPT_INT, -1},
    {"-takefocus", "takeFocus", "TakeFocus", "0", OPT_STRING, -1},
    {"-troughcolor", "troughColor", "Background", "default", OPT_COLOR, OFF(trough)},
    {"-width", "width", "Width", "1", OPT_PIXELS, -1},
    END
};
/* clang-format on */
/* clang-format off */
static const OptSpec ttkScrollbarSpecs[] = {
    {"-class", "", "", "", OPT_STRING, -1},
    {"-command", "command", "Command", "", OPT_STRING, -1},
    {"-cursor", "cursor", "Cursor", "", OPT_STRING, -1},
    {"-orient", "orient", "Orient", "vertical", OPT_STRING, OFF(orient)},
    {"-style", "style", "Style", "", OPT_STRING, -1},
    {"-takefocus", "takeFocus", "TakeFocus", "0", OPT_STRING, -1},
    END
};
/* clang-format on */

static int IsTtk(const Win *w)
{
    return strncmp(w->wc->cmdName, "ttk::", 5) == 0;
}

static int Vertical(const Scrollbar *s)
{
    return *s->orient == 'v';
}

static void Init(Win *w)
{
    Scrollbar *s = (Scrollbar *)w->rec;
    s->orient = "vertical";
    s->fg = s->bg = s->trough = TUI_DEFAULT_COLOR;
    s->last = IsTtk(w) ? 1.0 : 0.0;
}

static int Configured(Tcl_Interp *interp, Win *w)
{
    Scrollbar *s = (Scrollbar *)w->rec;
    size_t n = strlen(s->orient);
    if (n == 0 || (strncmp(s->orient, "vertical", n) != 0 && strncmp(s->orient, "horizontal", n) != 0)) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad orientation \"%s\": must be vertical or horizontal", s->orient));
        return TCL_ERROR;
    }
    return TCL_OK;
}

static void Measure(Win *w)
{
    int v = Vertical((Scrollbar *)w->rec);
    w->ownW = v ? 1 : 3;
    w->ownH = v ? 3 : 1;
}

/* つまみの位置と長さ。端に達していない限り、上下に最低1セルの空きを見せる。 */
static void Slider(const Win *w, const Scrollbar *s, int *pos, int *size)
{
    int len = Vertical(s) ? w->h : w->w, a, b;
    if (s->first <= 0 && s->last >= 1) {
        *pos = 0;
        *size = len;
        return;
    }
    a = (int)(s->first * len + 0.5);
    b = (int)(s->last * len + 0.5);
    if (b <= a) {
        b = a + 1;
    }
    if (len > 2) {
        if (s->first > 0 && a == 0) {
            a = 1;
            if (b <= a) {
                b = a + 1;
            }
        }
        if (s->last < 1 && b >= len) {
            b = len - 1;
            if (a >= b) {
                a = b - 1;
            }
        }
    }
    if (b > len) {
        a -= b - len;
        b = len;
    }
    *pos = a < 0 ? 0 : a;
    *size = b - *pos;
}

static void Display(Win *w, Draw *d)
{
    Scrollbar *s = (Scrollbar *)w->rec;
    int v = Vertical(s), pos, size, i, j, thumb = s->fg, trough = s->trough, line = TUI_DEFAULT_COLOR;
    if (IsTtk(w)) {
        const char *style = TuiStyle_Name(w, "");
        thumb = TuiStyle_Color(style, "-background", w->state, STYLE_NOROOT, NULL);
        trough = TuiStyle_Color(style, "-troughcolor", w->state, 0, NULL);
        if (trough < 0) {
            trough = TuiStyle_Color(".", "-background", w->state, 0, NULL);
        }
        line = TuiStyle_Contrast(trough);
    }
    Slider(w, s, &pos, &size);
    for (j = 0; j < w->h; j++) {
        for (i = 0; i < w->w; i++) {
            int at = v ? j : i;
            if (at >= pos && at < pos + size && !(s->first <= 0 && s->last >= 1)) {
                if (thumb >= 0) {
                    TuiDraw_Char(d, i, j, ' ', -1, thumb, 0);
                } else {
                    TuiDraw_Char(d, i, j, ' ', line, IsTtk(w) ? trough : -1, TUI_REVERSE);
                }
            } else {
                TuiDraw_Char(d, i, j, TuiGlyph(v ? 0x2502 : 0x2500), line, trough, TUI_DIM);
            }
        }
    }
}

static int Command(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"activate", "delta", "fraction", "get", "identify",
                                       "instate",  "set",   "state",    NULL};

    enum { ACTIVATE, DELTA, FRACTION, GET, IDENTIFY, INSTATE, SET, STATE };

    Scrollbar *s = (Scrollbar *)w->rec;
    int k, x = 0, y = 0, pos, size, len = Vertical(s) ? w->h : w->w, at;
    double a, b;

    if (Tcl_GetIndexFromObj(interp, objv[0], subs, "option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    if (k == STATE || k == INSTATE) {
        return IsTtk(w) ? TuiState_Command(interp, w, objc, objv) : TCL_CONTINUE;
    }
    if (k == ACTIVATE) {
        return TCL_OK;
    }
    if (k == GET) {
        Tcl_Obj *v[2];
        v[0] = Tcl_NewDoubleObj(s->first);
        v[1] = Tcl_NewDoubleObj(s->last);
        Tcl_SetObjResult(interp, Tcl_NewListObj(2, v));
        return TCL_OK;
    }
    if (objc != 3) {
        TuiGet_Usage(interp, 1, objv, k == SET ? "firstFraction lastFraction" : "xDelta yDelta");
        return TCL_ERROR;
    }
    if (k == SET) {
        if (Tcl_GetDoubleFromObj(interp, objv[1], &a) != TCL_OK ||
            Tcl_GetDoubleFromObj(interp, objv[2], &b) != TCL_OK) {
            return TCL_ERROR;
        }
        s->first = a < 0 ? 0 : a > 1 ? 1 : a;
        s->last = b < s->first ? s->first : b > 1 ? 1 : b;
        TuiApp_Redraw(w->app);
        return TCL_OK;
    }
    if (TuiGet_Coord(interp, objv[1], 0, &x) != TCL_OK || TuiGet_Coord(interp, objv[2], 1, &y) != TCL_OK) {
        return TCL_ERROR;
    }
    at = Vertical(s) ? y : x;
    if (k == DELTA) {
        Tcl_SetObjResult(interp, Tcl_NewDoubleObj(len > 0 ? (double)at / len : 0.0));
    } else if (k == FRACTION) {
        a = len > 1 ? (double)at / (len - 1) : 0.0;
        Tcl_SetObjResult(interp, Tcl_NewDoubleObj(a < 0 ? 0 : a > 1 ? 1 : a));
    } else {
        const char *part = "";
        if (x >= 0 && y >= 0 && x < w->w && y < w->h) {
            Slider(w, s, &pos, &size);
            if (IsTtk(w)) {
                part = at < pos || at >= pos + size ? "trough" : "thumb";
            } else {
                part = at < pos ? "trough1" : at >= pos + size ? "trough2" : "slider";
            }
        }
        Tcl_SetObjResult(interp, Tcl_NewStringObj(part, -1));
    }
    return TCL_OK;
}

#define CLASS(cmd, cls, specs)                                                                                         \
    {cmd, cls, specs, sizeof(Scrollbar), 0, Init, Configured, Measure, Display, Command, NULL, NULL, NULL, NULL, NULL}

/* clang-format off */
const WidgetClass tuiScrollbarClasses[] = {
    CLASS("scrollbar", "Scrollbar", scrollbarSpecs),
    CLASS("ttk::scrollbar", "TScrollbar", ttkScrollbarSpecs),
    {NULL, NULL, NULL, 0, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL}
};
/* clang-format on */
