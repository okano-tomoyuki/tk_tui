/* progressbar.c -- ttk::progressbar。半セル単位で塗る。 */
#include <string.h>
#include "../tuitk_int.h"

typedef struct Progress {
    const char *orient, *mode, *variable;
    int length;
    double maximum, value;
    int vertical, moving;     /* movingは-mode indeterminate */
    VarLink link;
} Progress;

#define PB(w) ((Progress *)(w)->rec)
#define OFF(f) ((int)offsetof(Progress, f))

/* clang-format off */
static const OptSpec specs[] = {
    {"-orient", "orient", "Orient", "horizontal", OPT_STRING, OFF(orient)},
    {"-length", "length", "Length", "10", OPT_PIXELS, OFF(length)},
    {"-mode", "mode", "ProgressMode", "determinate", OPT_STRING, OFF(mode)},
    {"-maximum", "maximum", "Maximum", "100", OPT_DOUBLE, OFF(maximum)},
    {"-variable", "variable", "Variable", "", OPT_STRING, OFF(variable)},
    {"-value", "value", "Value", "0.0", OPT_DOUBLE, OFF(value)},
    {"-phase", "phase", "Phase", "0", OPT_INT, -1},
    {"-takefocus", "takeFocus", "TakeFocus", "", OPT_STRING, -1},
    {"-cursor", "cursor", "Cursor", "", OPT_STRING, -1},
    {"-style", "style", "Style", "", OPT_STRING, -1},
    {"-class", "", "", "", OPT_STRING, -1},
    {NULL, NULL, NULL, NULL, OPT_STRING, -1}
};
/* clang-format on */

/* fmod(x, m)。libmに依存しないよう、mの2の冪倍を大きい方から引いていく(誤差は出ない)。 */
static double Mod(double x, double m)
{
    double a = x < 0 ? -x : x, t = m;
    if (a - a != 0) {
        return 0;    /* 無限大 */
    }
    while (t <= a / 2) {
        t *= 2;
    }
    for (; t >= m && a >= m; t /= 2) {
        if (a >= t) {
            a -= t;
        }
    }
    return x < 0 ? -a : a;
}

static void VarChanged(Win *w, const char *value)
{
    double d;
    if (!value) {
        return;
    }
    if (Tcl_GetDouble(NULL, value, &d) != TCL_OK) {   /* 今の値を保ったまま、状態だけで示す */
        w->state |= ST_INVALID;
        return;
    }
    w->state &= ~(unsigned)ST_INVALID;
    TuiOpt_Override(w, "-value", value);
    TuiApp_Redraw(w->app);
}

static void Init(Win *w)
{
    PB(w)->orient = PB(w)->mode = PB(w)->variable = "";
}

static int Configured(Tcl_Interp *interp, Win *w)
{
    Progress *p = PB(w);
    const char *v;
    int vertical;
    if (TuiGet_Orient(interp, p->orient, &vertical) != TCL_OK) {
        return TCL_ERROR;
    }
    if (strcmp(p->mode, "determinate") != 0 && strcmp(p->mode, "indeterminate") != 0) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad mode \"%s\": must be determinate or indeterminate", p->mode));
        return TCL_ERROR;
    }
    p->vertical = vertical;
    p->moving = *p->mode == 'i';
    TuiVar_Link(&p->link, w, p->variable, VarChanged);
    if (*p->variable && (v = Tcl_GetVar(interp, p->variable, TCL_GLOBAL_ONLY)) != NULL) {
        VarChanged(w, v);
    }
    return TCL_OK;
}

static void Measure(Win *w)
{
    int n = PB(w)->vertical ? TuiCell_Turn(PB(w)->length) : PB(w)->length;
    if (n < 1) {
        n = 1;
    }
    w->ownW = PB(w)->vertical ? 1 : n;
    w->ownH = PB(w)->vertical ? n : 1;
}

static void Display(Win *w, Draw *d)
{
    Progress *p = PB(w);
    int len = p->vertical ? w->h : w->w, a = 0, b = 0, i, j;   /* a..bは半セル単位 */
    const char *style = TuiStyle_Name(w, "");
    int bar = TuiStyle_Color(style, "-background", w->state, STYLE_NOROOT, NULL);
    int trough = TuiStyle_Color(style, "-troughcolor", w->state, 0, NULL);
    int bg = trough >= 0 ? trough : TuiStyle_Color(".", "-background", w->state, 0, NULL), fg = TuiStyle_Contrast(bg);
    double f = p->maximum > 0 ? p->value / p->maximum : 0;

    if (p->moving) {
        int block = len / 4 > 0 ? len / 4 : 1;
        f = Mod(f < 0 ? -f : f, 2);
        if (f > 1) {
            f = 2 - f;       /* 端で折り返す */
        }
        a = 2 * (int)(f * (len - block) + 0.5);
        b = a + 2 * block;
    } else {
        f = !(f > 0) ? 0 : f > 1 ? 1 : f;
        b = (int)(f * len * 2 + 1e-9);
    }
    for (i = 0; i < len; i++) {
        int full = a <= 2 * i && b >= 2 * i + 2, half = b == 2 * i + 1 && a <= 2 * i;
        unsigned ch = TuiGlyph(full ? 0x2588 : half ? (p->vertical ? 0x2584u : 0x258Cu) : trough >= 0 ? ' ' : 0x2591u);
        int color = (full || half) && bar >= 0 ? bar : fg;
        int attr = (!full && !half) || (w->state & ST_DISABLED) ? TUI_DIM : 0;
        for (j = 0; j < (p->vertical ? w->w : w->h); j++) {
            if (p->vertical) {
                TuiDraw_Char(d, j, len - 1 - i, ch, color, bg, attr);
            } else {
                TuiDraw_Char(d, i, j, ch, color, bg, attr);
            }
        }
    }
}

static int Command(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"configure", "cget", "identify", "instate", "start",
                                       "state",     "step", "stop",     NULL};

    enum { CONFIGURE, CGET, IDENTIFY, INSTATE, START, STATE, STEP, STOP };

    Progress *p = PB(w);
    Tcl_Obj *v[3];
    double by = 1;
    char buf[TCL_DOUBLE_SPACE];
    int k, code;

    if (Tcl_GetIndexFromObj(interp, objv[0], subs, "command", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    switch (k) {
    case STATE:
    case INSTATE:
        return TuiState_Command(interp, w, objc, objv);
    case STEP:
        if (objc > 2) {
            TuiGet_Usage(interp, 1, objv, "?stepAmount?");
            return TCL_ERROR;
        }
        if (objc == 2 && Tcl_GetDoubleFromObj(interp, objv[1], &by) != TCL_OK) {
            return TCL_ERROR;
        }
        by += p->value;
        if (!p->moving && p->maximum > 0) {
            by = Mod(by, p->maximum);
        }
        Tcl_PrintDouble(NULL, by, buf);
        TuiOpt_Override(w, "-value", buf);
        TuiApp_Redraw(w->app);
        return TuiVar_Set(&p->link, buf);
    case START:
    case STOP:   /* タイマーは、スクリプト側で動かす */
        if (objc > (k == START ? 2 : 1)) {
            TuiGet_Usage(interp, 1, objv, k == START ? "?interval?" : NULL);
            return TCL_ERROR;
        }
        v[0] = Tcl_NewStringObj(k == START ? "::ttk::progressbar::start" : "::ttk::progressbar::stop", -1);
        v[1] = Tcl_NewStringObj(w->path, -1);
        if (objc == 2) {
            v[2] = objv[1];
        }
        v[0] = Tcl_NewListObj(objc + 1, v);
        Tcl_IncrRefCount(v[0]);
        code = Tcl_EvalObjEx(interp, v[0], TCL_EVAL_GLOBAL);
        Tcl_DecrRefCount(v[0]);
        return code;
    case IDENTIFY: {
        int x, y;
        if (objc != 3) {
            TuiGet_Usage(interp, 1, objv, "x y");
            return TCL_ERROR;
        }
        if (TuiGet_Coord(interp, objv[1], 0, &x) != TCL_OK || TuiGet_Coord(interp, objv[2], 1, &y) != TCL_OK) {
            return TCL_ERROR;
        }
        if (x >= 0 && y >= 0 && x < w->w && y < w->h) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj("trough", -1));
        }
        return TCL_OK;
    }
    }
    return TCL_CONTINUE;
}

static void Destroy(Win *w)
{
    TuiVar_Unlink(&PB(w)->link);
}

/* clang-format off */
const WidgetClass tuiProgressClasses[] = {
    {"ttk::progressbar", "TProgressbar", specs, sizeof(Progress), 0, Init, Configured, Measure, Display, Command,
     Destroy, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, 0, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL}
};
/* clang-format on */
