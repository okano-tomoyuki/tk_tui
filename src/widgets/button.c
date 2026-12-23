/* button.c -- label / message / button / menubutton / checkbutton / radiobutton と、それぞれのttk版 */
#include <stdlib.h>
#include <string.h>
#include "../tuitk_int.h"

enum { KIND_LABEL, KIND_BUTTON, KIND_CHECK, KIND_RADIO, KIND_MENU, KIND_MESSAGE };

#define IS_LABEL(k) ((k) == KIND_LABEL || (k) == KIND_MESSAGE)
#define IS_BUTTON(k) ((k) == KIND_BUTTON || (k) == KIND_MENU)

typedef struct Button {
    const char *text, *textvar, *command, *variable, *value, *onvalue, *offvalue, *padding;
    const char *image, *selectimage, *compound;
    int width, height, padx, pady, bd, relief, anchor, justify, wrap, underline, attr, aspect;
    int fg, bg, activeFg, activeBg, disabledFg;
    VarLink textLink, varLink;
} Button;

#define OFF(f) ((int)offsetof(Button, f))
#define END {NULL, NULL, NULL, NULL, OPT_STRING, -1}

#define CLASSIC_OPTS(anchorDef, reliefDef, bdDef, focusDef)                                                            \
    {"-activebackground", "activeBackground", "Foreground", "default", OPT_COLOR, OFF(activeBg)},                      \
        {"-activeforeground", "activeForeground", "Background", "default", OPT_COLOR, OFF(activeFg)},                  \
        {"-anchor", "anchor", "Anchor", anchorDef, OPT_ANCHOR, OFF(anchor)},                                           \
        {"-background", "background", "Background", "default", OPT_COLOR, OFF(bg)},                                    \
        {"-bd", "-borderwidth", "", "", OPT_SYNONYM, -1}, {"-bg", "-background", "", "", OPT_SYNONYM, -1},             \
        {"-bitmap", "bitmap", "Bitmap", "", OPT_STRING, -1},                                                           \
        {"-borderwidth", "borderWidth", "BorderWidth", bdDef, OPT_PIXELS, OFF(bd)},                                    \
        {"-compound", "compound", "Compound", "none", OPT_COMPOUND, OFF(compound)},                                    \
        {"-cursor", "cursor", "Cursor", "", OPT_STRING, -1},                                                           \
        {"-disabledforeground", "disabledForeground", "DisabledForeground", "default", OPT_COLOR, OFF(disabledFg)},    \
        {"-fg", "-foreground", "", "", OPT_SYNONYM, -1},                                                               \
        {"-font", "font", "Font", "TkDefaultFont", OPT_FONT, OFF(attr)},                                               \
        {"-foreground", "foreground", "Foreground", "default", OPT_COLOR, OFF(fg)},                                    \
        {"-height", "height", "Height", "0", OPT_INT, OFF(height)},                                                    \
        {"-highlightbackground", "highlightBackground", "HighlightBackground", "default", OPT_COLOR, -1},              \
        {"-highlightcolor", "highlightColor", "HighlightColor", "default", OPT_COLOR, -1},                             \
        {"-highlightthickness", "highlightThickness", "HighlightThickness", "0", OPT_PIXELS, -1},                      \
        {"-image", "image", "Image", "", OPT_IMAGE, OFF(image)},                                                       \
        {"-justify", "justify", "Justify", "center", OPT_JUSTIFY, OFF(justify)},                                       \
        {"-padx", "padX", "Pad", "0", OPT_PIXELS, OFF(padx)}, {"-pady", "padY", "Pad", "0", OPT_PIXELS, OFF(pady)},    \
        {"-relief", "relief", "Relief", reliefDef, OPT_RELIEF, OFF(relief)},                                           \
        {"-state", "state", "State", "normal", OPT_STATE, STATES_ACTIVE},                                              \
        {"-takefocus", "takeFocus", "TakeFocus", focusDef, OPT_STRING, -1},                                            \
        {"-text", "text", "Text", "", OPT_STRING, OFF(text)},                                                          \
        {"-textvariable", "textVariable", "Variable", "", OPT_STRING, OFF(textvar)},                                   \
        {"-underline", "underline", "Underline", "-1", OPT_INT, OFF(underline)},                                       \
        {"-width", "width", "Width", "0", OPT_INT, OFF(width)},                                                        \
    {                                                                                                                  \
        "-wraplength", "wrapLength", "WrapLength", "0", OPT_PIXELS, OFF(wrap)                                          \
    }

/* clang-format off */
#define CLASSIC_COMMAND \
    {"-command", "command", "Command", "", OPT_STRING, OFF(command)}, \
    {"-default", "default", "Default", "disabled", OPT_STRING, -1}, \
    {"-overrelief", "overRelief", "OverRelief", "", OPT_STRING, -1}, \
    {"-repeatdelay", "repeatDelay", "RepeatDelay", "0", OPT_INT, -1}, \
    {"-repeatinterval", "repeatInterval", "RepeatInterval", "0", OPT_INT, -1}
/* clang-format on */

/* clang-format off */
#define CLASSIC_SELECT \
    {"-indicatoron", "indicatorOn", "IndicatorOn", "1", OPT_BOOL, -1}, \
    {"-offrelief", "offRelief", "OffRelief", "raised", OPT_STRING, -1}, \
    {"-selectcolor", "selectColor", "Background", "default", OPT_COLOR, -1}, \
    {"-selectimage", "selectImage", "SelectImage", "", OPT_IMAGE, OFF(selectimage)}, \
    {"-tristateimage", "tristateImage", "TristateImage", "", OPT_IMAGE, -1}, \
    {"-tristatevalue", "tristateValue", "TristateValue", "", OPT_STRING, -1}
/* clang-format on */

#define TTK_OPTS(focusDef)                                                                                             \
    {"-class", "", "", "", OPT_STRING, -1},                                                                            \
        {"-compound", "compound", "Compound", "none", OPT_TTKCOMPOUND, OFF(compound)},                                 \
        {"-cursor", "cursor", "Cursor", "", OPT_STRING, -1}, {"-image", "image", "Image", "", OPT_IMAGES, OFF(image)}, \
        {"-padding", "padding", "Pad", "", OPT_LIST, OFF(padding)},                                                    \
        {"-state", "state", "State", "normal", OPT_STATE, STATES_TTK},                                                 \
        {"-style", "style", "Style", "", OPT_STRING, -1},                                                              \
        {"-takefocus", "takeFocus", "TakeFocus", focusDef, OPT_STRING, -1},                                            \
        {"-text", "text", "Text", "", OPT_STRING, OFF(text)},                                                          \
        {"-textvariable", "textVariable", "Variable", "", OPT_STRING, OFF(textvar)},                                   \
        {"-underline", "underline", "Underline", "-1", OPT_INT, OFF(underline)},                                       \
    {                                                                                                                  \
        "-width", "width", "Width", "", OPT_INT, OFF(width)                                                            \
    }

/* clang-format off */
static const OptSpec messageSpecs[] = {
    {"-anchor", "anchor", "Anchor", "center", OPT_ANCHOR, OFF(anchor)},
    {"-aspect", "aspect", "Aspect", "150", OPT_INT, OFF(aspect)},
    {"-background", "background", "Background", "default", OPT_COLOR, OFF(bg)},
    {"-bd", "-borderwidth", "", "", OPT_SYNONYM, -1},
    {"-bg", "-background", "", "", OPT_SYNONYM, -1},
    {"-borderwidth", "borderWidth", "BorderWidth", "1", OPT_PIXELS, OFF(bd)},
    {"-cursor", "cursor", "Cursor", "", OPT_STRING, -1},
    {"-fg", "-foreground", "", "", OPT_SYNONYM, -1},
    {"-font", "font", "Font", "TkDefaultFont", OPT_FONT, OFF(attr)},
    {"-foreground", "foreground", "Foreground", "default", OPT_COLOR, OFF(fg)},
    {"-highlightbackground", "highlightBackground", "HighlightBackground", "default", OPT_COLOR, -1},
    {"-highlightcolor", "highlightColor", "HighlightColor", "default", OPT_COLOR, -1},
    {"-highlightthickness", "highlightThickness", "HighlightThickness", "0", OPT_PIXELS, -1},
    {"-justify", "justify", "Justify", "left", OPT_JUSTIFY, OFF(justify)},
    {"-padx", "padX", "Pad", "0", OPT_PIXELS, OFF(padx)},
    {"-pady", "padY", "Pad", "0", OPT_PIXELS, OFF(pady)},
    {"-relief", "relief", "Relief", "flat", OPT_RELIEF, OFF(relief)},
    {"-takefocus", "takeFocus", "TakeFocus", "0", OPT_STRING, -1},
    {"-text", "text", "Text", "", OPT_STRING, OFF(text)},
    {"-textvariable", "textVariable", "Variable", "", OPT_STRING, OFF(textvar)},
    {"-width", "width", "Width", "0", OPT_PIXELS, OFF(width)},
    END
};
/* clang-format on */
static const OptSpec labelSpecs[] = {CLASSIC_OPTS("center", "flat", "1", "0"), END};
static const OptSpec buttonSpecs[] = {CLASSIC_OPTS("center", "raised", "1", ""), CLASSIC_COMMAND, END};
/* clang-format off */
static const OptSpec checkSpecs[] = {
    CLASSIC_OPTS("center", "flat", "1", ""), CLASSIC_COMMAND, CLASSIC_SELECT,
    {"-offvalue", "offValue", "Value", "0", OPT_STRING, OFF(offvalue)},
    {"-onvalue", "onValue", "Value", "1", OPT_STRING, OFF(onvalue)},
    {"-variable", "variable", "Variable", "", OPT_STRING, OFF(variable)},
    END
};
/* clang-format on */
/* clang-format off */
static const OptSpec radioSpecs[] = {
    CLASSIC_OPTS("center", "flat", "1", ""), CLASSIC_COMMAND, CLASSIC_SELECT,
    {"-value", "value", "Value", "", OPT_STRING, OFF(value)},
    {"-variable", "variable", "Variable", "selectedButton", OPT_STRING, OFF(variable)},
    END
};
/* clang-format on */
/* clang-format off */
#define MENU_OPTS \
    {"-direction", "direction", "Direction", "below", OPT_STRING, -1}, \
    {"-menu", "menu", "Menu", "", OPT_STRING, -1}
/* clang-format on */

/* clang-format off */
static const OptSpec menubuttonSpecs[] = {
    CLASSIC_OPTS("center", "flat", "1", ""), MENU_OPTS,
    {"-indicatoron", "indicatorOn", "IndicatorOn", "0", OPT_BOOL, -1},
    END
};
/* clang-format on */
static const OptSpec ttkMenubuttonSpecs[] = {TTK_OPTS("ttk::takefocus"), MENU_OPTS, END};
/* clang-format off */
static const OptSpec ttkLabelSpecs[] = {
    TTK_OPTS("0"),
    {"-anchor", "anchor", "Anchor", "w", OPT_ANCHOR, OFF(anchor)},
    {"-background", "frameColor", "FrameColor", "", OPT_COLOR, OFF(bg)},
    {"-borderwidth", "borderWidth", "BorderWidth", "", OPT_PIXELSUNSET, OFF(bd)},
    {"-font", "font", "Font", "", OPT_FONT, OFF(attr)},
    {"-foreground", "textColor", "TextColor", "", OPT_COLOR, OFF(fg)},
    {"-justify", "justify", "Justify", "left", OPT_JUSTIFY, OFF(justify)},
    {"-relief", "relief", "Relief", "", OPT_RELIEFUNSET, OFF(relief)},
    {"-wraplength", "wrapLength", "WrapLength", "", OPT_PIXELS, OFF(wrap)},
    END
};
/* clang-format on */
/* clang-format off */
static const OptSpec ttkButtonSpecs[] = {
    TTK_OPTS("ttk::takefocus"),
    {"-command", "command", "Command", "", OPT_STRING, OFF(command)},
    {"-default", "default", "Default", "normal", OPT_STRING, -1},
    END
};
/* clang-format on */
/* clang-format off */
static const OptSpec ttkCheckSpecs[] = {
    TTK_OPTS("ttk::takefocus"),
    {"-command", "command", "Command", "", OPT_STRING, OFF(command)},
    {"-offvalue", "offValue", "OffValue", "0", OPT_STRING, OFF(offvalue)},
    {"-onvalue", "onValue", "OnValue", "1", OPT_STRING, OFF(onvalue)},
    {"-variable", "variable", "Variable", "", OPT_STRING, OFF(variable)},
    END
};
/* clang-format on */
/* clang-format off */
static const OptSpec ttkRadioSpecs[] = {
    TTK_OPTS("ttk::takefocus"),
    {"-command", "command", "Command", "", OPT_STRING, OFF(command)},
    {"-value", "Value", "Value", "1", OPT_STRING, OFF(value)},
    {"-variable", "variable", "Variable", "::selectedButton", OPT_STRING, OFF(variable)},
    END
};
/* clang-format on */

static int IsTtk(const Win *w)
{
    return strncmp(w->wc->cmdName, "ttk::", 5) == 0;
}

static void Init(Win *w)
{
    Button *b = (Button *)w->rec;
    b->text = b->textvar = b->command = b->variable = b->value = "";
    b->onvalue = b->offvalue = b->padding = b->image = b->selectimage = b->compound = "";
    b->underline = -1;
    b->fg = b->bg = b->activeFg = b->activeBg = b->disabledFg = TUI_DEFAULT_COLOR;
    /* ttkに無いオプションは、ここで決めた値がそのまま使われる。 */
    b->anchor = IS_BUTTON(w->wc->kind) ? ANCHOR_CENTER : ANCHOR_W;
    b->justify = JUSTIFY_LEFT;
    b->relief = b->bd = -1;
}

static void UpdateText(Win *w, const char *value)
{
    if (!value) {   /* 変数が消えたら、今の表示内容で作り直す */
        Button *b = (Button *)w->rec;
        Tcl_SetVar(w->app->interp, b->textLink.name, b->text, TCL_GLOBAL_ONLY);
        return;
    }
    TuiOpt_Override(w, "-text", value);
    w->wc->measure(w);
    TuiApp_Relayout(w->app);
}

static void UpdateSelected(Win *w, const char *value)
{
    Button *b = (Button *)w->rec;
    const char *on = w->wc->kind == KIND_CHECK ? b->onvalue : b->value;
    w->state &= ~(unsigned)(ST_SELECTED | ST_ALTERNATE);
    if (!value) {
        w->state |= IsTtk(w) ? ST_ALTERNATE : 0;
    } else if (strcmp(value, on) == 0) {
        w->state |= ST_SELECTED;
    }
    TuiApp_Redraw(w->app);
}

static int Configured(Tcl_Interp *interp, Win *w)
{
    Button *b = (Button *)w->rec;
    const char *v;

    if (w->wc->kind == KIND_MESSAGE) {   /* 負の余白は「既定」 */
        if (b->padx < 0) {
            b->padx = 0;
        }
        if (b->pady < 0) {
            b->pady = 0;
        }
    }
    TuiVar_Link(&b->textLink, w, b->textvar, UpdateText);
    if (*b->textvar) {
        v = Tcl_GetVar(interp, b->textvar, TCL_GLOBAL_ONLY);
        if (v) {
            TuiOpt_Override(w, "-text", v);
        } else if (TuiVar_Set(&b->textLink, b->text) != TCL_OK) {
            return TCL_ERROR;
        }
    }
    if (w->wc->kind == KIND_CHECK || w->wc->kind == KIND_RADIO) {
        if (w->wc->kind == KIND_CHECK && !*b->variable) {
            TuiOpt_Override(w, "-variable", IsTtk(w) ? w->path : w->name);
        }
        TuiVar_Link(&b->varLink, w, b->variable, UpdateSelected);
        v = Tcl_GetVar(interp, b->variable, TCL_GLOBAL_ONLY);
        if (!v && !IsTtk(w)) {
            if (TuiVar_Set(&b->varLink, w->wc->kind == KIND_CHECK ? b->offvalue : "") != TCL_OK) {
                return TCL_ERROR;
            }
            v = Tcl_GetVar(interp, b->variable, TCL_GLOBAL_ONLY);
        }
        UpdateSelected(w, v);
    }
    return TCL_OK;
}

/* 枠の種類。無ければRELIEF_FLAT。 */
static int Relief(Win *w)
{
    const Button *b = (const Button *)w->rec;
    if (!IsTtk(w)) {
        return b->bd > 0 ? b->relief : RELIEF_FLAT;
    }
    return TuiStyle_Relief(TuiStyle_Name(w, ""), w->state, IS_BUTTON(w->wc->kind) ? RELIEF_RAISED : RELIEF_FLAT,
                           b->relief, b->bd);
}

/* 文字列の外側に確保する幅と高さ(枠・括弧・余白)。 */
static void Margins(Win *w, const Button *b, int *mx, int *my)
{
    int box = !IS_BUTTON(w->wc->kind) && Relief(w) != RELIEF_FLAT;
    int px = 0, py = 0;
    const char *padding =
        *b->padding || !IsTtk(w) ? b->padding : TuiStyle_String(TuiStyle_Name(w, ""), "-padding", w->state);
    if (*padding) {
        /* ラベル類の-paddingは左右・上下それぞれ最初の値を使う。 */
        Tcl_Size n;
        const char **v;
        if (Tcl_SplitList(NULL, padding, &n, &v) == TCL_OK) {
            Tcl_Obj *o;
            if (n > 0) {
                o = Tcl_NewStringObj(v[0], -1);
                Tcl_IncrRefCount(o);
                if (TuiGet_Pixels(NULL, o, PX_X, &px) != TCL_OK) {
                    px = 0;
                }
                if (TuiGet_Pixels(NULL, o, PX_Y, &py) != TCL_OK) {
                    py = 0;
                }
                Tcl_DecrRefCount(o);
            }
            if (n > 1) {
                o = Tcl_NewStringObj(v[1], -1);
                Tcl_IncrRefCount(o);
                if (TuiGet_Pixels(NULL, o, PX_Y, &py) != TCL_OK) {
                    py = 0;
                }
                Tcl_DecrRefCount(o);
            }
            Tcl_Free((char *)v);
        }
    }
    *mx = b->padx + px + (IS_BUTTON(w->wc->kind) ? 2 : box);
    *my = b->pady + py + box;
}

static int IndicatorWidth(const Win *w)
{
    return w->wc->kind == KIND_CHECK || w->wc->kind == KIND_RADIO ? 4 : 0;
}

static TuiImage *Image(const Win *w)
{
    const Button *b = (const Button *)w->rec;
    if (IsTtk(w)) {
        return TuiImage_Pick(b->image, w->state);
    }
    return TuiImage_Find(*b->selectimage && *b->image && (w->state & ST_SELECTED) ? b->selectimage : b->image);
}

static Compound Arrange(const Win *w, TuiImage *img, const TextLayout *tl)
{
    const Button *b = (const Button *)w->rec;
    return TuiImage_Compound(img, 0, b->compound, tl->width, tl->count > 0 ? tl->count : 1);
}

/* messageの折り返し幅を決める。-widthが無ければ、縦横の比が-aspectに近くなる幅を二分探索する(Tkと同じ手順)。 */
static void MessageWrap(Win *w)
{
    Button *b = (Button *)w->rec;
    /* セルは縦長なので、比は見た目の長さで比べる。ピクセル換算をしていないときは1:2とみなす。 */
    int cw = tuiUnitH > 1 || tuiUnitW > 1 ? tuiUnitW : 1, ch = tuiUnitH > 1 || tuiUnitW > 1 ? tuiUnitH : 2;
    int delta = b->aspect / 10 > 5 ? b->aspect / 10 : 5, inc, mx, my, sh;
    if (b->width > 0) {
        b->wrap = b->width;
        return;
    }
    if (TuiScreen_Started()) {
        TuiScreen_Size(&b->wrap, &sh);
    } else {
        b->wrap = 80;
    }
    b->wrap = b->wrap < 40 ? 20 : b->wrap / 2;
    Margins(w, b, &mx, &my);
    for (inc = b->wrap / 2; inc >= 1; inc /= 2) {
        TextLayout tl;
        double aspect;
        TuiText_Layout(&tl, b->text, b->wrap);
        aspect = 100.0 * (tl.width + 2 * mx) * cw / (((tl.count > 0 ? tl.count : 1) + 2 * my) * ch);
        TuiText_Free(&tl);
        if (aspect < b->aspect - delta) {
            b->wrap += inc;
        } else if (aspect > b->aspect + delta) {
            b->wrap -= inc;
        } else {
            break;
        }
    }
    if (b->wrap < 1) {
        b->wrap = 1;
    }
}

static void Measure(Win *w)
{
    Button *b = (Button *)w->rec;
    TextLayout tl;
    Compound c;
    int tw, th, mx, my, width = b->width,
                        pixels = !IsTtk(w) && Image(w) != NULL;   /* 画像があると、大きさの単位が文字でなくなる */
    if (w->wc->kind == KIND_MESSAGE) {
        MessageWrap(w);
        width = 0;
    }
    TuiText_Layout(&tl, b->text, b->wrap);
    c = Arrange(w, Image(w), &tl);
    tw = c.w;
    th = c.h;
    TuiText_Free(&tl);
    if (width == 0 && IsTtk(w)) {
        width = atoi(TuiStyle_String(TuiStyle_Name(w, ""), "-width", w->state));
    }
    if (width > 0) {
        tw = pixels ? TuiCell_Size(width, PX_W) : width;
    } else if (width < 0 && tw < -width) {
        tw = -width;   /* ttk: 負値は最小幅 */
    }
    if (b->height > 0) {
        th = pixels ? TuiCell_Size(b->height, PX_H) : b->height;
    }
    Margins(w, b, &mx, &my);
    w->ownW = tw + IndicatorWidth(w) + 2 * mx + (w->wc->kind == KIND_MENU ? 2 : 0);
    w->ownH = th + 2 * my;
}

static void Display(Win *w, Draw *d)
{
    Button *b = (Button *)w->rec;
    int kind = w->wc->kind, ind = IndicatorWidth(w), fg = b->fg, bg = b->bg, attr = b->attr;
    int fill = 0, mx, my, x, y, i, reverse = 0, relief = Relief(w), anchor = b->anchor, justify = b->justify;
    TextLayout tl;
    TuiImage *img = Image(w);
    Compound c;

    if (IsTtk(w)) {
        const char *style = TuiStyle_Name(w, ""), *s = TuiOpt_Get(w, "-font");
        TuiLook k = TuiStyle_Look(style, w->state, fg, bg);
        fg = k.fg;
        bg = k.bg;
        if (!s || !*s) {
            attr = k.attr;
        }
        if (w->state & ST_DISABLED) {
            attr |= k.on & ST_DISABLED ? 0 : TUI_DIM;
        } else if (w->state & (ST_ACTIVE | ST_PRESSED)) {
            reverse = !IS_LABEL(kind) && !(k.on & (ST_ACTIVE | ST_PRESSED));
        }
        if ((w->state & ST_FOCUS) && !IS_LABEL(kind) && !(k.on & ST_FOCUS)) {
            reverse = 1;
        }
        if (!IS_LABEL(kind)) {
            Tcl_Obj *o = TuiStyle_Find(style, "-anchor", w->state, 0, NULL);
            if (o) {
                TuiGet_Anchor(NULL, o, &anchor);
            }
            s = TuiStyle_String(style, "-justify", w->state);
            justify = *s == 'r' ? JUSTIFY_RIGHT : *s == 'c' ? JUSTIFY_CENTER : JUSTIFY_LEFT;
        }
    } else if (w->state & ST_DISABLED) {
        if (b->disabledFg >= 0) {
            fg = b->disabledFg;
        } else {
            attr |= TUI_DIM;
        }
    } else if (w->state & (ST_ACTIVE | ST_PRESSED)) {
        if (b->activeFg >= 0 || b->activeBg >= 0) {
            if (b->activeFg >= 0) {
                fg = b->activeFg;
            }
            if (b->activeBg >= 0) {
                bg = b->activeBg;
            }
        } else if (!IS_LABEL(kind)) {
            reverse = 1;
        }
    }
    if (!IsTtk(w) && (w->state & ST_FOCUS) && !IS_LABEL(kind)) {
        reverse = 1;
    }
    if (IS_BUTTON(kind) && reverse) {
        attr |= TUI_REVERSE;
        fill = TUI_REVERSE;
    }

    TuiDraw_Fill(d, 0, 0, w->w, w->h, fg, bg, fill);
    Margins(w, b, &mx, &my);
    if (relief != RELIEF_FLAT) {
        if (!IS_BUTTON(kind) || (w->h >= 3 && w->w >= 4)) {
            TuiDraw_Box(d, 0, 0, w->w, w->h, relief, fg, bg, fill);
        } else if (w->w >= 2) {
            TuiDraw_Char(d, 0, (w->h - 1) / 2, '[', fg, bg, attr);
            TuiDraw_Char(d, w->w - 1, (w->h - 1) / 2, ']', fg, bg, attr);
        }
    }
    TuiText_Layout(&tl, b->text, b->wrap);
    c = Arrange(w, img, &tl);
    if (kind == KIND_MENU) {
        TuiDraw_Char(d, w->w - mx - 1, (w->h - 1) / 2, 'v', fg, bg, attr & ~TUI_UNDERLINE);
    }
    TuiAnchor_Place(anchor, w->w - 2 * mx - (kind == KIND_MENU ? 2 : 0), w->h - 2 * my, c.w + ind, c.h, &x, &y);
    x += mx;
    y += my;
    /* 入り切らないときは先頭を見せる。 */
    if (x < mx && w->w - 2 * mx < c.w + ind) {
        x = mx;
    }
    if (y < my) {
        y = my;
    }
    if (ind) {
        const char *mark;
        if (kind == KIND_CHECK) {
            mark = w->state & ST_ALTERNATE ? "[-]" : w->state & ST_SELECTED ? "[x]" : "[ ]";
        } else {
            mark = w->state & ST_ALTERNATE ? "(-)" : w->state & ST_SELECTED ? "(*)" : "( )";
        }
        TuiDraw_Text(d, x, y + (c.h - 1) / 2, mark, 3, fg, bg, attr & ~TUI_UNDERLINE);
        x += ind;
        if (reverse) {
            attr |= TUI_REVERSE;
        }
    }
    if (c.image) {
        TuiImage_Draw(img, 0, d, x + c.ix, y + c.iy, fg, bg, attr);
    }
    x += c.tx;
    y += c.ty;
    for (i = 0; i < tl.count && c.text; i++) {
        const TextLine *ln = &tl.lines[i];
        int lx = justify == JUSTIFY_LEFT    ? 0
                 : justify == JUSTIFY_RIGHT ? tl.width - ln->width
                                            : (tl.width - ln->width) / 2;
        TuiDraw_Text(d, x + lx, y + i, ln->s, ln->bytes, fg, bg, attr);
        if (b->underline >= 0) {
            const char *u = TuiUtf_At(b->text, b->underline);
            if (*u && u >= ln->s && u < ln->s + ln->bytes) {
                unsigned int cp;
                TuiUtf_Next(u, b->text + strlen(b->text), &cp);
                TuiDraw_Char(d, x + lx + TuiUtf_Width(ln->s, (int)(u - ln->s)), y + i, cp, fg, bg,
                             attr | TUI_UNDERLINE);
            }
        }
    }
    TuiText_Free(&tl);
}

static int Invoke(Tcl_Interp *interp, Win *w)
{
    Button *b = (Button *)w->rec;
    Tcl_Obj *cmd;
    int code;

    if (w->state & ST_DISABLED) {
        return TCL_OK;
    }
    if (w->wc->kind == KIND_CHECK) {
        if (TuiVar_Set(&b->varLink, w->state & ST_SELECTED ? b->offvalue : b->onvalue) != TCL_OK) {
            return TCL_ERROR;
        }
    } else if (w->wc->kind == KIND_RADIO) {
        if (TuiVar_Set(&b->varLink, b->value) != TCL_OK) {
            return TCL_ERROR;
        }
    }
    if ((w->flags & WF_DEAD) || !*b->command) {
        return TCL_OK;
    }
    cmd = Tcl_NewStringObj(b->command, -1);
    Tcl_IncrRefCount(cmd);
    code = Tcl_EvalObjEx(interp, cmd, TCL_EVAL_GLOBAL);
    Tcl_DecrRefCount(cmd);
    return code;
}

static int Command(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    Button *b = (Button *)w->rec;
    const char *s = Tcl_GetString(objv[0]);
    int kind = w->wc->kind;

    if (IsTtk(w) && (strcmp(s, "state") == 0 || strcmp(s, "instate") == 0)) {
        return TuiState_Command(interp, w, objc, objv);
    }
    if (IS_LABEL(kind) || kind == KIND_MENU) {
        return TCL_CONTINUE;
    }
    if (objc != 1) {
        TuiGet_Usage(interp, 1, objv, NULL);
        return TCL_ERROR;
    }
    if (strcmp(s, "invoke") == 0) {
        return Invoke(interp, w);
    }
    if (IsTtk(w)) {
        return TCL_CONTINUE;
    }
    if (strcmp(s, "flash") == 0) {
        return TCL_OK;
    }
    if (kind == KIND_BUTTON) {
        return TCL_CONTINUE;
    }
    if (strcmp(s, "select") == 0) {
        return TuiVar_Set(&b->varLink, kind == KIND_CHECK ? b->onvalue : b->value);
    }
    if (strcmp(s, "deselect") == 0) {
        if (kind == KIND_CHECK) {
            return TuiVar_Set(&b->varLink, b->offvalue);
        }
        return w->state & ST_SELECTED ? TuiVar_Set(&b->varLink, "") : TCL_OK;
    }
    if (kind == KIND_CHECK && strcmp(s, "toggle") == 0) {
        return TuiVar_Set(&b->varLink, w->state & ST_SELECTED ? b->offvalue : b->onvalue);
    }
    return TCL_CONTINUE;
}

static void Destroy(Win *w)
{
    Button *b = (Button *)w->rec;
    TuiVar_Unlink(&b->textLink);
    TuiVar_Unlink(&b->varLink);
}

#define CLASS(cmd, cls, specs, kind)                                                                                   \
    {cmd,     cls,     specs,   sizeof(Button), kind, Init, Configured, Measure,                                       \
     Display, Command, Destroy, NULL,           NULL, NULL, NULL}

/* clang-format off */
const WidgetClass tuiButtonClasses[] = {
    CLASS("label", "Label", labelSpecs, KIND_LABEL),
    CLASS("message", "Message", messageSpecs, KIND_MESSAGE),
    CLASS("button", "Button", buttonSpecs, KIND_BUTTON),
    CLASS("checkbutton", "Checkbutton", checkSpecs, KIND_CHECK),
    CLASS("radiobutton", "Radiobutton", radioSpecs, KIND_RADIO),
    CLASS("menubutton", "Menubutton", menubuttonSpecs, KIND_MENU),
    CLASS("ttk::menubutton", "TMenubutton", ttkMenubuttonSpecs, KIND_MENU),
    CLASS("ttk::label", "TLabel", ttkLabelSpecs, KIND_LABEL),
    CLASS("ttk::button", "TButton", ttkButtonSpecs, KIND_BUTTON),
    CLASS("ttk::checkbutton", "TCheckbutton", ttkCheckSpecs, KIND_CHECK),
    CLASS("ttk::radiobutton", "TRadiobutton", ttkRadioSpecs, KIND_RADIO),
    {NULL, NULL, NULL, 0, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL}
};
/* clang-format on */
