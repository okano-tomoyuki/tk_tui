/* frame.c -- frame / labelframe / toplevel / ttk::frame / ttk::labelframe / ttk::separator */
#include <string.h>
#include "../tktui_int.h"

enum { KIND_FRAME, KIND_LABELFRAME, KIND_SEPARATOR };

typedef struct Frame {
    int width, height, bd, relief, bg, fg, padx, pady, attr, labelAnchor;
    const char *text, *padding, *orient;
} Frame;

#define OFF(f) ((int)offsetof(Frame, f))

/* 端末では効果を持たないが、Tkのスクリプトがよく指定するオプション。 */
#define IGNORED_COMMON \
    {"-cursor", "cursor", "Cursor", "", OPT_STRING, -1}, \
    {"-takefocus", "takeFocus", "TakeFocus", "0", OPT_STRING, -1}
#define IGNORED_HIGHLIGHT \
    {"-highlightbackground", "highlightBackground", "HighlightBackground", "default", OPT_COLOR, -1}, \
    {"-highlightcolor", "highlightColor", "HighlightColor", "default", OPT_COLOR, -1}, \
    {"-highlightthickness", "highlightThickness", "HighlightThickness", "0", OPT_PIXELS, -1}

#define FRAME_OPTS(cls, bdDef, reliefDef) \
    {"-background", "background", "Background", "default", OPT_COLOR, OFF(bg)}, \
    {"-bd", "-borderwidth", "", "", OPT_SYNONYM, -1}, \
    {"-bg", "-background", "", "", OPT_SYNONYM, -1}, \
    {"-borderwidth", "borderWidth", "BorderWidth", bdDef, OPT_PIXELS, OFF(bd)}, \
    {"-class", "class", "Class", cls, OPT_STRING, -1}, \
    {"-colormap", "colormap", "Colormap", "", OPT_STRING, -1}, \
    {"-container", "container", "Container", "0", OPT_STRING, -1}, \
    {"-height", "height", "Height", "0", OPT_PIXELS, OFF(height)}, \
    {"-padx", "padX", "Pad", "0", OPT_PIXELS, OFF(padx)}, \
    {"-pady", "padY", "Pad", "0", OPT_PIXELS, OFF(pady)}, \
    {"-relief", "relief", "Relief", reliefDef, OPT_RELIEF, OFF(relief)}, \
    {"-visual", "visual", "Visual", "", OPT_STRING, -1}, \
    {"-width", "width", "Width", "0", OPT_PIXELS, OFF(width)}, \
    IGNORED_COMMON, IGNORED_HIGHLIGHT

#define TTK_OPTS(cls, bdDef, reliefDef) \
    {"-borderwidth", "borderWidth", "BorderWidth", bdDef, OPT_PIXELS, OFF(bd)}, \
    {"-class", "class", "Class", cls, OPT_STRING, -1}, \
    {"-height", "height", "Height", "0", OPT_PIXELS, OFF(height)}, \
    {"-padding", "padding", "Pad", "", OPT_STRING, OFF(padding)}, \
    {"-relief", "relief", "Relief", reliefDef, OPT_RELIEF, OFF(relief)}, \
    {"-style", "style", "Style", "", OPT_STRING, -1}, \
    {"-width", "width", "Width", "0", OPT_PIXELS, OFF(width)}, \
    {"-background", "background", "Background", "default", OPT_COLOR, OFF(bg)}, \
    IGNORED_COMMON

#define END {NULL, NULL, NULL, NULL, OPT_STRING, -1}

static const OptSpec frameSpecs[] = { FRAME_OPTS("Frame", "0", "flat"), END };
static const OptSpec toplevelSpecs[] = {
    FRAME_OPTS("Toplevel", "0", "flat"),
    {"-menu", "menu", "Menu", "", OPT_STRING, -1},
    {"-screen", "screen", "Screen", "", OPT_STRING, -1},
    {"-use", "use", "Use", "", OPT_STRING, -1},
    END
};
static const OptSpec labelframeSpecs[] = {
    FRAME_OPTS("Labelframe", "2", "groove"),
    {"-fg", "-foreground", "", "", OPT_SYNONYM, -1},
    {"-font", "font", "Font", "", OPT_FONT, OFF(attr)},
    {"-foreground", "foreground", "Foreground", "default", OPT_COLOR, OFF(fg)},
    {"-labelanchor", "labelAnchor", "LabelAnchor", "nw", OPT_ANCHOR, OFF(labelAnchor)},
    {"-labelwidget", "labelWidget", "LabelWidget", "", OPT_STRING, -1},
    {"-text", "text", "Text", "", OPT_STRING, OFF(text)},
    END
};
static const OptSpec ttkFrameSpecs[] = { TTK_OPTS("", "0", "flat"), END };
static const OptSpec ttkLabelframeSpecs[] = {
    TTK_OPTS("", "2", "groove"),
    {"-labelanchor", "labelAnchor", "LabelAnchor", "nw", OPT_ANCHOR, OFF(labelAnchor)},
    {"-labelwidget", "labelWidget", "LabelWidget", "", OPT_STRING, -1},
    {"-text", "text", "Text", "", OPT_STRING, OFF(text)},
    {"-underline", "underline", "Underline", "-1", OPT_INT, -1},
    END
};
static const OptSpec separatorSpecs[] = {
    {"-class", "class", "Class", "", OPT_STRING, -1},
    {"-orient", "orient", "Orient", "horizontal", OPT_STRING, OFF(orient)},
    {"-style", "style", "Style", "", OPT_STRING, -1},
    IGNORED_COMMON,
    END
};

static int HasBox(const Win *w, const Frame *f)
{
    TUI_UNUSED(w);
    return f->bd > 0 && f->relief != RELIEF_FLAT;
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
    int pad[4] = {0, 0, 0, 0}, box = HasBox(w, f), i;

    if (w->wc->kind == KIND_SEPARATOR) {
        if (*f->orient != 'h' && *f->orient != 'v') {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf(
                "bad orient \"%s\": must be horizontal or vertical", f->orient));
            return TCL_ERROR;
        }
        return TCL_OK;
    }
    if (*f->padding) {
        /* ttkの-paddingは「左 上 右 下」で、省略分は対称に補う。 */
        Tcl_Obj *o = Tcl_NewStringObj(f->padding, -1), **v;
        Tcl_Size n;
        int code = TCL_ERROR;
        Tcl_IncrRefCount(o);
        if (Tcl_ListObjGetElements(interp, o, &n, &v) == TCL_OK) {
            code = TCL_OK;
            if (n < 1 || n > 4) {
                Tcl_SetObjResult(interp, Tcl_NewStringObj("Wrong #elements in padding spec", -1));
                code = TCL_ERROR;
            }
            for (i = 0; i < (int)n && code == TCL_OK; i++) code = TuiGet_Pixels(interp, v[i], &pad[i]);
            if (n == 1) pad[1] = pad[0];
            if (n <= 2) pad[2] = pad[0];
            if (n <= 3) pad[3] = pad[1];
        }
        Tcl_DecrRefCount(o);
        if (code != TCL_OK) return TCL_ERROR;
    }
    w->inL = box + f->padx + pad[0];
    w->inT = (box || *f->text) + f->pady + pad[1];
    w->inR = box + f->padx + pad[2];
    w->inB = box + f->pady + pad[3];
    w->minReqW = *f->text ? TuiUtf_Width(f->text, (int)strlen(f->text)) + 4 : 0;
    return TCL_OK;
}

static void Measure(Win *w)
{
    Frame *f = (Frame *)w->rec;
    w->ownW = w->wc->kind == KIND_SEPARATOR ? 1 : f->width;
    w->ownH = w->wc->kind == KIND_SEPARATOR ? 1 : f->height;
}

static void Display(Win *w, Draw *d)
{
    Frame *f = (Frame *)w->rec;
    int i;
    TuiDraw_Fill(d, 0, 0, w->w, w->h, f->fg, f->bg, 0);
    if (w->wc->kind == KIND_SEPARATOR) {
        if (*f->orient == 'v')
            for (i = 0; i < w->h; i++) TuiDraw_Char(d, w->w / 2, i, 0x2502, f->fg, f->bg, TUI_DIM);
        else
            for (i = 0; i < w->w; i++) TuiDraw_Char(d, i, w->h / 2, 0x2500, f->fg, f->bg, TUI_DIM);
        return;
    }
    if (HasBox(w, f)) TuiDraw_Box(d, 0, 0, w->w, w->h, f->relief, f->fg, f->bg, 0);
    if (*f->text && w->w > 4) {
        /* 見出しは常に上辺に置き、-labelanchorは左右位置だけに反映する。 */
        Draw td = *d;
        int tw = TuiUtf_Width(f->text, (int)strlen(f->text)), x = 1;
        if (tw > w->w - 4) tw = w->w - 4;
        if (f->labelAnchor == ANCHOR_N || f->labelAnchor == ANCHOR_S) x = (w->w - tw - 2) / 2;
        if (f->labelAnchor == ANCHOR_NE || f->labelAnchor == ANCHOR_SE) x = w->w - tw - 3;
        if (d->ox + x + 1 + tw < td.x1) td.x1 = d->ox + x + 1 + tw;
        TuiDraw_Char(d, x, 0, ' ', f->fg, f->bg, 0);
        TuiDraw_Text(&td, x + 1, 0, f->text, (int)strlen(f->text), f->fg, f->bg, f->attr);
        TuiDraw_Char(d, x + 1 + tw, 0, ' ', f->fg, f->bg, 0);
    }
}

static int Command(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    const char *s = Tcl_GetString(objv[0]);
    if (strncmp(w->wc->cmdName, "ttk::", 5) == 0
        && (strcmp(s, "state") == 0 || strcmp(s, "instate") == 0))
        return TuiState_Command(interp, w, objc, objv);
    return TCL_CONTINUE;
}

#define CLASS(cmd, cls, specs, kind) \
    {cmd, cls, specs, sizeof(Frame), kind, Init, Configured, Measure, Display, Command, NULL, NULL, NULL, NULL, NULL}

const WidgetClass tuiFrameClasses[] = {
    CLASS("frame", "Frame", frameSpecs, KIND_FRAME),
    CLASS("toplevel", "Toplevel", toplevelSpecs, KIND_FRAME),
    CLASS("labelframe", "Labelframe", labelframeSpecs, KIND_LABELFRAME),
    CLASS("ttk::frame", "TFrame", ttkFrameSpecs, KIND_FRAME),
    CLASS("ttk::labelframe", "TLabelframe", ttkLabelframeSpecs, KIND_LABELFRAME),
    CLASS("ttk::separator", "TSeparator", separatorSpecs, KIND_SEPARATOR),
    {NULL, NULL, NULL, 0, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL}
};
