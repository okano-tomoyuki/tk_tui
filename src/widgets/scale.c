/*
 * scale.c -- scale / ttk::scale
 *
 *   音量                  -label
 *              42         現在の値(-showvalue)
 *   ───────────[]───────  つまみは横向きで2セル、縦向きで1行
 *   0         50      100 目盛り(-tickinterval)
 */
#include <stdio.h>
#include <string.h>
#include "../tuitk_int.h"

#define SLIDER 2

typedef struct Scale {
    const char *command, *variable, *orient, *label;
    double from, to, resolution, tick, big, option;   /* optionはttkの-value */
    int length, digits, showvalue, bd, relief, fg, bg, trough, attr;
    /* 以下はオプション以外の状態 */
    double value;
    int vertical, notify, inVar;
    char format[32];
    VarLink link;
} Scale;

#define SC(w) ((Scale *)(w)->rec)
#define OFF(f) ((int)offsetof(Scale, f))
#define END {NULL, NULL, NULL, NULL, OPT_STRING, -1}

/* 長さの既定値は、Tk(100)の10分の1。 */
/* clang-format off */
static const OptSpec scaleSpecs[] = {
    {"-activebackground", "activeBackground", "Foreground", "default", OPT_COLOR, -1},
    {"-background", "background", "Background", "default", OPT_COLOR, OFF(bg)},
    {"-bigincrement", "bigIncrement", "BigIncrement", "0", OPT_DOUBLE, OFF(big)},
    {"-bd", "-borderwidth", "", "", OPT_SYNONYM, -1},
    {"-bg", "-background", "", "", OPT_SYNONYM, -1},
    {"-borderwidth", "borderWidth", "BorderWidth", "0", OPT_PIXELS, OFF(bd)},
    {"-command", "command", "Command", "", OPT_STRING, OFF(command)},
    {"-cursor", "cursor", "Cursor", "", OPT_STRING, -1},
    {"-digits", "digits", "Digits", "0", OPT_INT, OFF(digits)},
    {"-fg", "-foreground", "", "", OPT_SYNONYM, -1},
    {"-font", "font", "Font", "TkDefaultFont", OPT_FONT, OFF(attr)},
    {"-foreground", "foreground", "Foreground", "default", OPT_COLOR, OFF(fg)},
    {"-from", "from", "From", "0", OPT_DOUBLE, OFF(from)},
    {"-highlightbackground", "highlightBackground", "HighlightBackground", "default", OPT_COLOR, -1},
    {"-highlightcolor", "highlightColor", "HighlightColor", "default", OPT_COLOR, -1},
    {"-highlightthickness", "highlightThickness", "HighlightThickness", "0", OPT_PIXELS, -1},
    {"-label", "label", "Label", "", OPT_STRING, OFF(label)},
    {"-length", "length", "Length", "10", OPT_PIXELS, OFF(length)},
    {"-orient", "orient", "Orient", "vertical", OPT_STRING, OFF(orient)},
    {"-relief", "relief", "Relief", "flat", OPT_RELIEF, OFF(relief)},
    {"-repeatdelay", "repeatDelay", "RepeatDelay", "300", OPT_INT, -1},
    {"-repeatinterval", "repeatInterval", "RepeatInterval", "100", OPT_INT, -1},
    {"-resolution", "resolution", "Resolution", "1", OPT_DOUBLE, OFF(resolution)},
    {"-showvalue", "showValue", "ShowValue", "1", OPT_BOOL, OFF(showvalue)},
    {"-sliderlength", "sliderLength", "SliderLength", "2", OPT_PIXELS, -1},
    {"-sliderrelief", "sliderRelief", "SliderRelief", "raised", OPT_RELIEF, -1},
    {"-state", "state", "State", "normal", OPT_STATE, STATES_ACTIVE},
    {"-takefocus", "takeFocus", "TakeFocus", "", OPT_STRING, -1},
    {"-tickinterval", "tickInterval", "TickInterval", "0", OPT_DOUBLE, OFF(tick)},
    {"-to", "to", "To", "100", OPT_DOUBLE, OFF(to)},
    {"-troughcolor", "troughColor", "Background", "default", OPT_COLOR, OFF(trough)},
    {"-variable", "variable", "Variable", "", OPT_STRING, OFF(variable)},
    {"-width", "width", "Width", "1", OPT_PIXELS, -1},
    END
};
/* clang-format on */
/* clang-format off */
static const OptSpec ttkScaleSpecs[] = {
    {"-command", "command", "Command", "", OPT_STRING, OFF(command)},
    {"-variable", "variable", "Variable", "", OPT_STRING, OFF(variable)},
    {"-orient", "orient", "Orient", "horizontal", OPT_STRING, OFF(orient)},
    {"-from", "from", "From", "0", OPT_DOUBLE, OFF(from)},
    {"-to", "to", "To", "1.0", OPT_DOUBLE, OFF(to)},
    {"-value", "value", "Value", "0", OPT_DOUBLE, OFF(option)},
    {"-length", "length", "Length", "10", OPT_PIXELS, OFF(length)},
    {"-state", "state", "State", "normal", OPT_STATE, STATES_TTK},
    {"-takefocus", "takeFocus", "TakeFocus", "ttk::takefocus", OPT_STRING, -1},
    {"-cursor", "cursor", "Cursor", "", OPT_STRING, -1},
    {"-style", "style", "Style", "", OPT_STRING, -1},
    {"-class", "", "", "", OPT_STRING, -1},
    END
};
/* clang-format on */

static int IsTtk(const Win *w)
{
    return w->wc->kind;
}

static double Abs(double x)
{
    return x < 0 ? -x : x;
}

/* stepの倍数のうち、xに最も近いもの。ちょうど中間なら大きい方。 */
static double Nearest(double x, double step)
{
    double n;
    if (step <= 0 || !(Abs(x / step) <= 1e15)) {
        return x;
    }
    n = (double)(Tcl_WideInt)(x / step);
    if (n * step > x) {
        n -= 1;
    }
    if (x - n * step >= step / 2) {
        n += 1;
    }
    return n * step;
}

static double Round(const Scale *s, double v)
{
    return Nearest(v - s->from, s->resolution) + s->from;
}

static double Fit(const Win *w, double v)
{
    const Scale *s = SC(w);
    double lo = s->from < s->to ? s->from : s->to, hi = s->from < s->to ? s->to : s->from;
    if (!IsTtk(w)) {
        v = Round(s, v);
    }
    return v < lo ? lo : v > hi ? hi : v;
}

static void Format(const Win *w, double v, char *buf)
{
    if (v == 0) {
        v = 0;   /* -0を避ける */
    }
    if (IsTtk(w)) {
        Tcl_PrintDouble(NULL, v, buf);
    } else {
        sprintf(buf, SC(w)->format, v);
    }
}

static int StoreVar(Win *w)
{
    char buf[400];
    int code;
    Format(w, SC(w)->value, buf);
    SC(w)->inVar = 1;
    code = TuiVar_Set(&SC(w)->link, buf);
    if (!(w->flags & WF_DEAD)) {
        SC(w)->inVar = 0;
    }
    return code;
}

static void SetOption(Win *w)
{
    char buf[TCL_DOUBLE_SPACE];
    if (!IsTtk(w)) {
        return;
    }
    Tcl_PrintDouble(NULL, SC(w)->value, buf);
    TuiOpt_Override(w, "-value", buf);
}

static void VarChanged(Win *w, const char *value)
{
    Scale *s = SC(w);
    double d;
    if (s->inVar) {
        return;
    }
    if (!value) {
        if (!IsTtk(w)) {
            StoreVar(w);
        }
        return;
    }
    if (Tcl_GetDouble(NULL, value, &d) != TCL_OK) {
        if (IsTtk(w)) {
            w->state |= ST_INVALID;
        } else {
            StoreVar(w);
            s->link.error = "can't assign non-numeric value to scale variable";
        }
        return;
    }
    w->state &= ~(unsigned)ST_INVALID;
    s->value = IsTtk(w) ? d : Fit(w, d);
    SetOption(w);
    if (!IsTtk(w) && Round(s, d) != s->value) {
        StoreVar(w);   /* 範囲に収めたときだけ書き戻す */
    }
    TuiApp_Redraw(w->app);
}

/* ------------------------------------------------------------------ 配置 */

typedef struct Parts {
    int label, value, trough, tick, len, start;
} Parts;   /* 横向きでは行、縦向きでは列 */

static int NumberW(const Win *w)
{
    char a[400], b[400];
    size_t n, m;
    Format(w, SC(w)->from, a);
    Format(w, SC(w)->to, b);
    n = strlen(a);
    m = strlen(b);
    return (int)(n > m ? n : m);
}

static Parts Layout(const Win *w, int *across)
{
    const Scale *s = SC(w);
    Parts p = {-1, -1, 0, -1, 0, 0};
    int in = s->bd > 0 && s->relief != RELIEF_FLAT, at = in, num = s->vertical ? NumberW(w) + 1 : 1;
    if (!IsTtk(w)) {
        if (s->vertical) {   /* 目盛り、値、溝、見出しの順 */
            if (s->tick != 0) {
                p.tick = at;
                at += num;
            }
            if (s->showvalue) {
                p.value = at;
                at += num;
            }
            p.trough = at;
            at += SLIDER;
            if (*s->label) {
                p.label = at + 1;
                at += 1 + TuiUtf_Width(s->label, (int)strlen(s->label));
            }
        } else {
            if (*s->label) {
                p.label = at++;
            }
            if (s->showvalue) {
                p.value = at++;
            }
            p.trough = at++;
            if (s->tick != 0) {
                p.tick = at++;
            }
        }
    } else {
        at = s->vertical ? SLIDER : 1;
    }
    p.start = in;
    p.len = (s->vertical ? w->h : w->w) - 2 * in;
    if (across) {
        *across = at + in;
    }
    return p;
}

static void Measure(Win *w)
{
    Scale *s = SC(w);
    int in = s->bd > 0 && s->relief != RELIEF_FLAT, across, n;
    Layout(w, &across);
    n = s->vertical ? TuiCell_Turn(s->length) : s->length;
    if (n < 1) {
        n = 1;
    }
    if (!s->vertical && *s->label && TuiUtf_Width(s->label, (int)strlen(s->label)) > n) {
        n = TuiUtf_Width(s->label, (int)strlen(s->label));
    }
    w->ownW = s->vertical ? across : n + 2 * in;
    w->ownH = s->vertical ? n + 2 * in : across;
}

static int SliderLen(const Scale *s)
{
    return s->vertical ? 1 : SLIDER;
}

/* 値に対応するつまみの先頭。 */
static int ValueToPos(const Scale *s, Parts p, double v)
{
    int range = p.len - SliderLen(s);
    double f = s->to == s->from ? 0 : (v - s->from) / (s->to - s->from);
    if (range < 0) {
        range = 0;
    }
    f = !(f > 0) ? 0 : f > 1 ? 1 : f;
    return p.start + (int)(f * range + 0.5);
}

static double PosToValue(const Win *w, Parts p, int at)
{
    const Scale *s = SC(w);
    int range = p.len - SliderLen(s);
    double f = range > 0 ? (double)(at - p.start) / range : 0;
    return Fit(w, s->from + (f < 0 ? 0 : f > 1 ? 1 : f) * (s->to - s->from));
}

/* ------------------------------------------------------------------ 描画 */

static void Display(Win *w, Draw *d)
{
    Scale *s = SC(w);
    Parts p = Layout(w, NULL);
    int pos = ValueToPos(s, p, s->value), dim = w->state & ST_DISABLED ? TUI_DIM : 0, attr = s->attr | dim;
    int i, end = p.start + p.len, last = -1, num = NumberW(w);
    int fg = s->fg, bg = s->bg, trough = s->trough >= 0 ? s->trough : s->bg, sfg, sbg;
    unsigned on = 0;
    char buf[400];

    if (IsTtk(w)) {
        const char *style = TuiStyle_Name(w, "");
        bg = TuiStyle_Color(".", "-background", w->state, 0, NULL);
        trough = TuiStyle_Color(style, "-troughcolor", w->state, 0, NULL);
        if (trough < 0) {
            trough = bg;
        }
        sbg = TuiStyle_Color(style, "-background", w->state, STYLE_NOROOT, &on);
        if (sbg < 0) {
            sbg = trough;
        }
        sfg = TuiStyle_Contrast(sbg);
        fg = TuiStyle_Contrast(trough);
    } else {
        sfg = fg;
        sbg = bg;
    }

    TuiDraw_Fill(d, 0, 0, w->w, w->h, fg, bg, 0);
    if (p.start) {
        TuiDraw_Box(d, 0, 0, w->w, w->h, s->relief, fg, bg, 0);
    }
    for (i = p.start; i < end; i++) {
        int x = s->vertical ? p.trough : i, y = s->vertical ? i : p.trough;
        TuiDraw_Char(d, x, y, TuiGlyph(s->vertical ? 0x2502 : 0x2500), fg, trough, TUI_DIM);
    }
    TuiDraw_Text(d, s->vertical ? p.trough : pos, s->vertical ? pos : p.trough, "[]", 2, sfg, sbg,
                 w->state & ST_DISABLED                      ? TUI_DIM
                 : (w->state & ST_FOCUS) && !(on & ST_FOCUS) ? TUI_REVERSE
                                                             : TUI_BOLD);
    if (p.label >= 0) {
        TuiDraw_Text(d, s->vertical ? p.label : p.start, s->vertical ? p.start : p.label, s->label,
                     (int)strlen(s->label), s->fg, s->bg, attr);
    }
    if (p.value >= 0) {
        int n, x;
        Format(w, s->value, buf);
        n = (int)strlen(buf);
        x = pos + (SLIDER - n) / 2;
        if (x + n > end) {
            x = end - n;
        }
        if (x < p.start) {
            x = p.start;
        }
        if (s->vertical) {
            TuiDraw_Text(d, p.value + num - n, pos, buf, n, s->fg, s->bg, attr);
        } else {
            TuiDraw_Text(d, x, p.value, buf, n, s->fg, s->bg, attr);
        }
    }
    if (p.tick >= 0) {
        double step = s->from <= s->to ? Abs(s->tick) : -Abs(s->tick), v;
        for (i = 0; i < 1000; i++) {
            int at, n, x;
            v = s->from + i * step;
            if (step > 0 ? v > s->to + step * 1e-9 : v < s->to + step * 1e-9) {
                break;
            }
            Format(w, v, buf);
            n = (int)strlen(buf);
            at = ValueToPos(s, p, v);
            if (s->vertical) {
                if (at > last) {
                    TuiDraw_Text(d, p.tick + num - n, at, buf, n, s->fg, s->bg, attr);
                }
                if (at > last) {
                    last = at;
                }
            } else {
                x = at + (SLIDER - n) / 2;
                if (x + n > end) {
                    x = end - n;
                }
                if (x < p.start) {
                    x = p.start;
                }
                if (x <= last) {
                    continue;   /* 重なる分は省く */
                }
                TuiDraw_Text(d, x, p.tick, buf, n, s->fg, s->bg, attr);
                last = x + n;
            }
        }
    }
    if (w->state & ST_FOCUS) {
        TuiScreen_SetCursor(-1, -1);
    }
}

/* -------------------------------------------------------------- コマンド */

static int RunCommand(Tcl_Interp *interp, Win *w)
{
    Tcl_Obj *cmd;
    char buf[400];
    int code;
    if (!*SC(w)->command) {
        return TCL_OK;
    }
    Format(w, SC(w)->value, buf);
    cmd = Tcl_ObjPrintf("%s %s", SC(w)->command, buf);
    Tcl_IncrRefCount(cmd);
    code = Tcl_EvalObjEx(interp, cmd, TCL_EVAL_GLOBAL);
    Tcl_DecrRefCount(cmd);
    return code;
}

static int SetValue(Tcl_Interp *interp, Win *w, double v)
{
    Scale *s = SC(w);
    v = Fit(w, v);
    if (w->state & ST_DISABLED) {
        return TCL_OK;
    }
    if (!IsTtk(w) && v == s->value) {
        return TCL_OK;
    }
    s->value = v;
    SetOption(w);
    TuiApp_Redraw(w->app);
    if (!IsTtk(w)) {   /* classicの-commandは、更新時に1度だけ呼ばれる */
        s->notify = 1;
        TuiScroll_Changed(w);
        return StoreVar(w);
    }
    if (StoreVar(w) != TCL_OK) {
        return TCL_ERROR;
    }
    return w->flags & WF_DEAD ? TCL_OK : RunCommand(interp, w);
}

static void Notify(Win *w)
{
    Tcl_Interp *interp = w->app->interp;
    Tcl_InterpState saved;
    int code;
    if (!SC(w)->notify) {
        return;
    }
    SC(w)->notify = 0;
    saved = Tcl_SaveInterpState(interp, TCL_OK);
    code = RunCommand(interp, w);
    if (code != TCL_OK) {
        Tcl_BackgroundException(interp, code);
    }
    Tcl_RestoreInterpState(interp, saved);
}

static int Command(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"cget", "configure", "coords", "get", "identify", "set", NULL};
    static const char *const ttkSubs[] = {"configure", "cget", "state",  "instate", "identify",
                                          "set",       "get",  "coords", NULL};
    Scale *s = SC(w);
    Parts p = Layout(w, NULL);
    const char *name;
    char buf[400];
    int k, x, y, at, pos;
    double v;

    if (Tcl_GetIndexFromObj(interp, objv[0], IsTtk(w) ? ttkSubs : subs, IsTtk(w) ? "command" : "option", 0, &k) !=
        TCL_OK) {
        return TCL_ERROR;
    }
    name = IsTtk(w) ? ttkSubs[k] : subs[k];
    if (strcmp(name, "state") == 0 || strcmp(name, "instate") == 0) {
        return TuiState_Command(interp, w, objc, objv);
    }
    if (strcmp(name, "set") == 0) {
        if (objc != 2) {
            TuiGet_Usage(interp, 1, objv, "value");
            return TCL_ERROR;
        }
        if (Tcl_GetDoubleFromObj(interp, objv[1], &v) != TCL_OK) {
            return TCL_ERROR;
        }
        return SetValue(interp, w, v);
    }
    if (strcmp(name, "coords") == 0) {
        v = s->value;
        if (objc > 2) {
            TuiGet_Usage(interp, 1, objv, "?value?");
            return TCL_ERROR;
        }
        if (objc == 2 && Tcl_GetDoubleFromObj(interp, objv[1], &v) != TCL_OK) {
            return TCL_ERROR;
        }
        pos = ValueToPos(s, p, v);
        Tcl_SetObjResult(interp, s->vertical ? Tcl_ObjPrintf("%d %d", TUI_PXX(p.trough), TUI_PXY(pos))
                                             : Tcl_ObjPrintf("%d %d", TUI_PXX(pos), TUI_PXY(p.trough)));
        return TCL_OK;
    }
    if (strcmp(name, "get") == 0 && objc == 1) {
        if (IsTtk(w)) {
            Tcl_Obj *o = Tcl_NewStringObj(TuiOpt_Get(w, "-value"), -1);
            double d;
            Tcl_GetDoubleFromObj(NULL, o, &d);       /* 数値として返す */
            Tcl_SetObjResult(interp, o);
        } else {
            Format(w, s->value, buf);
            Tcl_SetObjResult(interp, Tcl_NewStringObj(buf, -1));
        }
        return TCL_OK;
    }
    if (objc != 3) {
        TuiGet_Usage(interp, 1, objv, *name == 'g' ? "?x y?" : "x y");
        return TCL_ERROR;
    }
    if (TuiGet_Coord(interp, objv[1], 0, &x) != TCL_OK || TuiGet_Coord(interp, objv[2], 1, &y) != TCL_OK) {
        return TCL_ERROR;
    }
    at = s->vertical ? y : x;
    if (*name == 'g') {
        Format(w, PosToValue(w, p, at), buf);
        Tcl_SetObjResult(interp, Tcl_NewStringObj(buf, -1));
        return TCL_OK;
    }
    /* identify */
    pos = ValueToPos(s, p, s->value);
    if (at < p.start || at >= p.start + p.len ||
        (s->vertical ? x < p.trough || x >= p.trough + SLIDER : y != p.trough)) {
        return TCL_OK;
    }
    if (IsTtk(w)) {
        name = at >= pos && at < pos + SliderLen(s) ? "slider" : "trough";
    } else {
        name = at < pos ? "trough1" : at >= pos + SliderLen(s) ? "trough2" : "slider";
    }
    Tcl_SetObjResult(interp, Tcl_NewStringObj(name, -1));
    return TCL_OK;
}

/* -------------------------------------------------------- ウィジェット本体 */

static void Init(Win *w)
{
    Scale *s = SC(w);
    s->command = s->variable = s->orient = s->label = "";
    s->fg = s->bg = s->trough = TUI_DEFAULT_COLOR;
    s->relief = RELIEF_FLAT;
}

static void ShowDouble(Win *w, const char *name, double v)
{
    char buf[TCL_DOUBLE_SPACE];
    Tcl_PrintDouble(NULL, v, buf);
    TuiOpt_Override(w, name, buf);
}

static int Configured(Tcl_Interp *interp, Win *w)
{
    Scale *s = SC(w);
    double d;
    const char *v = NULL;
    int vertical, known;

    if (TuiGet_Orient(interp, s->orient, &vertical) != TCL_OK) {
        return TCL_ERROR;
    }
    s->vertical = vertical;
    TuiVar_Link(&s->link, w, s->variable, VarChanged);
    if (*s->variable) {
        v = Tcl_GetVar(interp, s->variable, TCL_GLOBAL_ONLY);
    }
    known = v && Tcl_GetDouble(NULL, v, &d) == TCL_OK;
    if (IsTtk(w)) {
        s->value = known ? d : s->option;
        if (known) {
            SetOption(w);
        }
        if (v && !known) {
            w->state |= ST_INVALID;
        }
        return TCL_OK;
    }
    if (known) {
        s->value = Round(s, d);
    }
    s->to = Round(s, s->to);
    s->tick = Nearest(s->tick, s->resolution);
    ShowDouble(w, "-from", s->from);
    ShowDouble(w, "-to", s->to);
    ShowDouble(w, "-resolution", s->resolution);
    ShowDouble(w, "-tickinterval", s->tick);
    ShowDouble(w, "-bigincrement", s->big);
    {
        double step = s->resolution > 0 ? s->resolution : Abs(s->to - s->from) / (s->length > 0 ? s->length : 1);
        TuiGet_NumberFormat(s->format, s->from, s->to, step > 0 ? step : 1, s->digits);
    }
    if (Fit(w, s->value) != s->value) {
        s->value = Fit(w, s->value);
        s->notify = 1;
        TuiScroll_Changed(w);
    }
    return *s->variable && (!known || d != s->value) ? StoreVar(w) : TCL_OK;
}

static void Destroy(Win *w)
{
    TuiVar_Unlink(&SC(w)->link);
}

#define CLASS(cmd, cls, specs, kind)                                                                                   \
    {cmd,     cls,     specs,   sizeof(Scale), kind,   Init, Configured, Measure,                                      \
     Display, Command, Destroy, NULL,          Notify, NULL, NULL}

/* clang-format off */
const WidgetClass tuiScaleClasses[] = {
    CLASS("scale", "Scale", scaleSpecs, 0),
    CLASS("ttk::scale", "TScale", ttkScaleSpecs, 1),
    {NULL, NULL, NULL, 0, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL}
};
/* clang-format on */
