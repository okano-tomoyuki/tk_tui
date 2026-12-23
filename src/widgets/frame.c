/* frame.c -- frame / labelframe / toplevel / ttk::frame / ttk::labelframe / ttk::separator / ttk::sizegrip */
#include <string.h>
#include "../tuitk_int.h"

enum { KIND_FRAME, KIND_LABELFRAME, KIND_SEPARATOR, KIND_SIZEGRIP };

typedef struct Frame {
    int width, height, bd, relief, bg, fg, padx, pady, attr, labelAnchor;
    const char *text, *padding, *orient;
} Frame;

#define OFF(f) ((int)offsetof(Frame, f))

/* 端末では効果を持たないが、Tkのスクリプトがよく指定するオプション。 */
/* clang-format off */
#define IGNORED_COMMON \
    {"-cursor", "cursor", "Cursor", "", OPT_STRING, -1}, \
    {"-takefocus", "takeFocus", "TakeFocus", "0", OPT_STRING, -1}
/* clang-format on */
/* clang-format off */
#define IGNORED_HIGHLIGHT \
    {"-highlightbackground", "highlightBackground", "HighlightBackground", "default", OPT_COLOR, -1}, \
    {"-highlightcolor", "highlightColor", "HighlightColor", "default", OPT_COLOR, -1}, \
    {"-highlightthickness", "highlightThickness", "HighlightThickness", "0", OPT_PIXELS, -1}
/* clang-format on */

#define FRAME_OPTS(cls, bdDef, reliefDef)                                                                              \
    {"-background", "background", "Background", "default", OPT_COLOR, OFF(bg)},                                        \
        {"-bd", "-borderwidth", "", "", OPT_SYNONYM, -1}, {"-bg", "-background", "", "", OPT_SYNONYM, -1},             \
        {"-borderwidth", "borderWidth", "BorderWidth", bdDef, OPT_PIXELS, OFF(bd)},                                    \
        {"-class", "class", "Class", cls, OPT_STRING, -1}, {"-colormap", "colormap", "Colormap", "", OPT_STRING, -1},  \
        {"-container", "container", "Container", "0", OPT_STRING, -1},                                                 \
        {"-height", "height", "Height", "0", OPT_PIXELS, OFF(height)},                                                 \
        {"-padx", "padX", "Pad", "0", OPT_PIXELS, OFF(padx)}, {"-pady", "padY", "Pad", "0", OPT_PIXELS, OFF(pady)},    \
        {"-relief", "relief", "Relief", reliefDef, OPT_RELIEF, OFF(relief)},                                           \
        {"-visual", "visual", "Visual", "", OPT_STRING, -1},                                                           \
        {"-width", "width", "Width", "0", OPT_PIXELS, OFF(width)}, IGNORED_COMMON, IGNORED_HIGHLIGHT

#define TTK_OPTS(cls)                                                                                                  \
    {"-borderwidth", "borderWidth", "BorderWidth", "", OPT_PIXELSUNSET, OFF(bd)},                                      \
        {"-class", "", "", cls, OPT_STRING, -1}, {"-height", "height", "Height", "0", OPT_PIXELS, OFF(height)},        \
        {"-padding", "padding", "Pad", "", OPT_LIST, OFF(padding)},                                                    \
        {"-relief", "relief", "Relief", "", OPT_RELIEFUNSET, OFF(relief)},                                             \
        {"-style", "style", "Style", "", OPT_STRING, -1}, {"-width", "width", "Width", "0", OPT_PIXELS, OFF(width)},   \
        {"-background", "", "", "default", OPT_COLOR, OFF(bg)}, IGNORED_COMMON

#define END {NULL, NULL, NULL, NULL, OPT_STRING, -1}

static const OptSpec frameSpecs[] = {FRAME_OPTS("Frame", "0", "flat"), END};
/* clang-format off */
static const OptSpec toplevelSpecs[] = {
    FRAME_OPTS("Toplevel", "0", "flat"),
    {"-menu", "menu", "Menu", "", OPT_STRING, -1},
    {"-screen", "screen", "Screen", "", OPT_STRING, -1},
    {"-use", "use", "Use", "", OPT_STRING, -1},
    END
};
/* clang-format on */
/* clang-format off */
static const OptSpec labelframeSpecs[] = {
    FRAME_OPTS("Labelframe", "2", "groove"),
    {"-fg", "-foreground", "", "", OPT_SYNONYM, -1},
    {"-font", "font", "Font", "", OPT_FONT, OFF(attr)},
    {"-foreground", "foreground", "Foreground", "default", OPT_COLOR, OFF(fg)},
    {"-labelanchor", "labelAnchor", "LabelAnchor", "nw", OPT_LABELANCHOR, OFF(labelAnchor)},
    {"-labelwidget", "labelWidget", "LabelWidget", "", OPT_STRING, -1},
    {"-text", "text", "Text", "", OPT_STRING, OFF(text)},
    END
};
/* clang-format on */
static const OptSpec ttkFrameSpecs[] = {TTK_OPTS(""), END};
/* clang-format off */
static const OptSpec ttkLabelframeSpecs[] = {
    TTK_OPTS(""),
    {"-labelanchor", "labelAnchor", "LabelAnchor", "nw", OPT_LABELANCHOR, OFF(labelAnchor)},
    {"-labelwidget", "labelWidget", "LabelWidget", "", OPT_STRING, -1},
    {"-text", "text", "Text", "", OPT_STRING, OFF(text)},
    {"-underline", "underline", "Underline", "-1", OPT_INT, -1},
    END
};
/* clang-format on */
/* clang-format off */
static const OptSpec separatorSpecs[] = {
    {"-class", "", "", "", OPT_STRING, -1},
    {"-orient", "orient", "Orient", "horizontal", OPT_STRING, OFF(orient)},
    {"-style", "style", "Style", "", OPT_STRING, -1},
    IGNORED_COMMON,
    END
};
/* clang-format on */

/* clang-format off */
static const OptSpec sizegripSpecs[] = {
    {"-class", "", "", "", OPT_STRING, -1},
    {"-cursor", "cursor", "Cursor", "bottom_right_corner", OPT_STRING, -1},
    {"-style", "style", "Style", "", OPT_STRING, -1},
    {"-takefocus", "takeFocus", "TakeFocus", "", OPT_STRING, -1},
    END
};
/* clang-format on */

static int IsTtk(const Win *w)
{
    return strncmp(w->wc->cmdName, "ttk::", 5) == 0;
}

/* 枠の種類。無ければRELIEF_FLAT。 */
static int Relief(Win *w)
{
    const Frame *f = (const Frame *)w->rec;
    if (!IsTtk(w)) {
        return f->bd > 0 ? f->relief : RELIEF_FLAT;
    }
    return TuiStyle_Relief(TuiStyle_Name(w, ""), w->state, w->wc->kind == KIND_LABELFRAME ? RELIEF_GROOVE : RELIEF_FLAT,
                           f->relief, f->bd);
}

static void Init(Win *w)
{
    Frame *f = (Frame *)w->rec;
    f->fg = f->bg = TUI_DEFAULT_COLOR;
    f->text = f->padding = f->orient = "";
}

static int Configured(Tcl_Interp *interp, Win *w)
{
    Frame *f = (Frame *)w->rec;
    int pad[4];

    if (w->wc->kind == KIND_SEPARATOR) {
        if (*f->orient != 'h' && *f->orient != 'v') {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad orient \"%s\": must be horizontal or vertical", f->orient));
            return TCL_ERROR;
        }
        return TCL_OK;
    }
    return TuiGet_Padding(interp, f->padding, pad);
}

static void Measure(Win *w)
{
    Frame *f = (Frame *)w->rec;
    int pad[4], box;
    w->ownW = w->wc->kind == KIND_SEPARATOR ? 1 : f->width;
    w->ownH = w->wc->kind == KIND_SEPARATOR ? 1 : f->height;
    if (w->wc->kind == KIND_SIZEGRIP) {
        w->ownW = 2;
        w->ownH = 1;
        return;
    }
    if (w->wc->kind == KIND_SEPARATOR) {
        return;
    }
    box = Relief(w) != RELIEF_FLAT;
    if (TuiGet_Padding(
            NULL, *f->padding || !IsTtk(w) ? f->padding : TuiStyle_String(TuiStyle_Name(w, ""), "-padding", w->state),
            pad) != TCL_OK) {
        pad[0] = pad[1] = pad[2] = pad[3] = 0;
    }
    w->inL = box + f->padx + pad[0];
    w->inT = (box || *f->text) + f->pady + pad[1];
    w->inR = box + f->padx + pad[2];
    w->inB = box + f->pady + pad[3];
    w->minReqW = *f->text ? TuiUtf_Width(f->text, (int)strlen(f->text)) + 4 : 0;
}

static void Display(Win *w, Draw *d)
{
    Frame *f = (Frame *)w->rec;
    int i, fg = f->fg, bg = f->bg, relief = Relief(w);
    TuiLook label;
    label.fg = fg;
    label.bg = bg;
    label.attr = f->attr;
    if (IsTtk(w)) {
        if (bg < 0) {
            bg = TuiStyle_Color(TuiStyle_Name(w, ""), "-background", w->state, 0, NULL);
        }
        fg = TuiStyle_Contrast(bg);
        label = TuiStyle_Look(TuiStyle_Name(w, ".Label"), w->state, -1, -1);
        if (label.bg < 0) {
            label.bg = bg;
            if (label.fg < 0) {
                label.fg = fg;
            }
        }
    }
    TuiDraw_Fill(d, 0, 0, w->w, w->h, fg, bg, 0);
    if (w->wc->kind == KIND_SEPARATOR) {
        if (*f->orient == 'v') {
            for (i = 0; i < w->h; i++) {
                TuiDraw_Char(d, w->w / 2, i, TuiGlyph(0x2502), fg, bg, TUI_DIM);
            }
        } else {
            for (i = 0; i < w->w; i++) {
                TuiDraw_Char(d, i, w->h / 2, TuiGlyph(0x2500), fg, bg, TUI_DIM);
            }
        }
        return;
    }
    if (w->wc->kind == KIND_SIZEGRIP) {   /* 右下の角に置く */
        TuiDraw_Text(d, w->w - 2, w->h - 1, "//", 2, fg, bg, TUI_DIM);
        return;
    }
    if (relief != RELIEF_FLAT) {
        TuiDraw_Box(d, 0, 0, w->w, w->h, relief, fg, bg, 0);
    }
    if (*f->text && w->w > 4) {
        /* 見出しは常に上辺に置き、-labelanchorは左右位置だけに反映する。 */
        Draw td = *d;
        int tw = TuiUtf_Width(f->text, (int)strlen(f->text)), x = 1;
        if (tw > w->w - 4) {
            tw = w->w - 4;
        }
        if (f->labelAnchor == LABEL_N || f->labelAnchor == LABEL_S) {
            x = (w->w - tw - 2) / 2;
        }
        if (f->labelAnchor <= LABEL_ES || f->labelAnchor == LABEL_NE || f->labelAnchor == LABEL_SE) {
            x = w->w - tw - 3;
        }
        if (d->ox + x + 1 + tw < td.x1) {
            td.x1 = d->ox + x + 1 + tw;
        }
        TuiDraw_Char(d, x, 0, ' ', label.fg, label.bg, 0);
        TuiDraw_Text(&td, x + 1, 0, f->text, (int)strlen(f->text), label.fg, label.bg, label.attr);
        TuiDraw_Char(d, x + 1 + tw, 0, ' ', label.fg, label.bg, 0);
    }
}

static int Command(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    const char *s = Tcl_GetString(objv[0]);
    if (IsTtk(w) && (strcmp(s, "state") == 0 || strcmp(s, "instate") == 0)) {
        return TuiState_Command(interp, w, objc, objv);
    }
    return TCL_CONTINUE;
}

#define CLASS(cmd, cls, specs, kind)                                                                                   \
    {cmd, cls, specs, sizeof(Frame), kind, Init, Configured, Measure, Display, Command, NULL, NULL, NULL, NULL, NULL}

/* clang-format off */
const WidgetClass tuiFrameClasses[] = {
    CLASS("frame", "Frame", frameSpecs, KIND_FRAME),
    CLASS("toplevel", "Toplevel", toplevelSpecs, KIND_FRAME),
    CLASS("labelframe", "Labelframe", labelframeSpecs, KIND_LABELFRAME),
    CLASS("ttk::frame", "TFrame", ttkFrameSpecs, KIND_FRAME),
    CLASS("ttk::labelframe", "TLabelframe", ttkLabelframeSpecs, KIND_LABELFRAME),
    CLASS("ttk::separator", "TSeparator", separatorSpecs, KIND_SEPARATOR),
    CLASS("ttk::sizegrip", "TSizegrip", sizegripSpecs, KIND_SIZEGRIP),
    {NULL, NULL, NULL, 0, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL}
};
/* clang-format on */
