/*
 * tuitk_style.c -- ttk::style
 *
 * 設定の記憶と検索はTkと同じにする。表示に使うものは、各ウィジェットがここへ問い合わせる。
 * 組み込みのテーマは色を持たない。
 */
#include <stdio.h>
#include <string.h>
#include "tuitk_int.h"

typedef struct Style {
    Tcl_Obj *conf, *map;      /* 設定名 -> 値の辞書。未設定ならNULL */
    Tcl_Obj *layout;          /* 正規化した配置。未設定ならNULL */
} Style;

typedef struct Theme {
    struct Theme *next, *parent;
    char *name;
    Tcl_HashTable styles;     /* 名前 -> Style* */
    Tcl_HashTable elements;   /* 名前 -> Tcl_Obj*(設定名のリスト) */
} Theme;

static Theme *themes, *current;
static int pending;           /* <<ThemeChanged>>の送信待ち */

static const struct {
    const char *name, *value;
} layouts[] = {
    {"TButton", "Button.border -sticky nswe -border 1 -children {Button.focus -sticky nswe -children "
                "{Button.padding -sticky nswe -children {Button.label -sticky nswe}}}"},
    {"TCheckbutton", "Checkbutton.padding -sticky nswe -children {Checkbutton.indicator -side left -sticky {} "
                     "Checkbutton.focus -side left -sticky w -children {Checkbutton.label -sticky nswe}}"},
    {"TRadiobutton", "Radiobutton.padding -sticky nswe -children {Radiobutton.indicator -side left -sticky {} "
                     "Radiobutton.focus -side left -sticky {} -children {Radiobutton.label -sticky nswe}}"},
    {"TMenubutton", "Menubutton.border -sticky nswe -children {Menubutton.focus -sticky nswe -children "
                    "{Menubutton.indicator -side right -sticky {} Menubutton.padding -sticky we -children "
                    "{Menubutton.label -side left -sticky {}}}}"},
    {"Toolbutton", "Toolbutton.border -sticky nswe -children {Toolbutton.padding -sticky nswe -children "
                   "{Toolbutton.label -sticky nswe}}"},
    {"TLabel", "Label.border -sticky nswe -border 1 -children {Label.padding -sticky nswe -border 1 "
               "-children {Label.label -sticky nswe}}"},
    {"TFrame", "Frame.border -sticky nswe"},
    {"TLabelframe", "Labelframe.border -sticky nswe"},
    {"Label", "Label.fill -sticky nswe -children {Label.text -sticky nswe}"},
    {"TEntry", "Entry.field -sticky nswe -border 1 -children {Entry.padding -sticky nswe -children "
               "{Entry.textarea -sticky nswe}}"},
    {"TCombobox", "Combobox.field -sticky nswe -children {Combobox.downarrow -side right -sticky ns "
                  "Combobox.padding -sticky nswe -children {Combobox.textarea -sticky nswe}}"},
    {"TSpinbox", "Spinbox.field -side top -sticky we -children {null -side right -sticky {} -children "
                 "{Spinbox.uparrow -side top -sticky e Spinbox.downarrow -side bottom -sticky e} "
                 "Spinbox.padding -sticky nswe -children {Spinbox.textarea -sticky nswe}}"},
    {"TNotebook", "Notebook.client -sticky nswe"},
    {"Tab", "Notebook.tab -sticky nswe -children {Notebook.padding -side top -sticky nswe -children "
            "{Notebook.focus -side top -sticky nswe -children {Notebook.label -side top -sticky {}}}}"},
    {"Treeview", "Treeview.field -sticky nswe -border 1 -children {Treeview.padding -sticky nswe "
                 "-children {Treeview.treearea -sticky nswe}}"},
    {"Item", "Treeitem.padding -sticky nswe -children {Treeitem.indicator -side left -sticky {} "
             "Treeitem.image -side left -sticky {} Treeitem.text -sticky nswe}"},
    {"Cell", "Treedata.padding -sticky nswe -children {Treeitem.text -sticky nswe}"},
    {"Heading", "Treeheading.cell -sticky nswe Treeheading.border -sticky nswe -children "
                "{Treeheading.padding -sticky nswe -children {Treeheading.image -side right -sticky {} "
                "Treeheading.text -sticky we}}"},
    {"Row", "Treeitem.row -sticky nswe"},
    {"Horizontal.TScrollbar", "Horizontal.Scrollbar.trough -sticky we -children {Horizontal.Scrollbar.leftarrow -side "
                              "left -sticky {} Horizontal.Scrollbar.rightarrow -side right -sticky {} "
                              "Horizontal.Scrollbar.thumb -sticky nswe}"},
    {"Vertical.TScrollbar", "Vertical.Scrollbar.trough -sticky ns -children {Vertical.Scrollbar.uparrow -side top "
                            "-sticky {} Vertical.Scrollbar.downarrow -side bottom -sticky {} "
                            "Vertical.Scrollbar.thumb -sticky nswe}"},
    {"Horizontal.TScale", "Horizontal.Scale.trough -sticky nswe -children {Horizontal.Scale.slider -side left "
                          "-sticky {}}"},
    {"Vertical.TScale", "Vertical.Scale.trough -sticky nswe -children {Vertical.Scale.slider -side top -sticky "
                        "{}}"},
    {"Horizontal.TProgressbar",
     "Horizontal.Progressbar.trough -sticky nswe -children {Horizontal.Progressbar.pbar -side "
     "left -sticky ns}"},
    {"Vertical.TProgressbar", "Vertical.Progressbar.trough -sticky nswe -children {Vertical.Progressbar.pbar -side "
                              "bottom -sticky we}"},
    {"TSeparator", "Separator.separator -sticky nswe"},
    {"TSizegrip", "Sizegrip.sizegrip -side bottom -sticky se"},
    {"TPanedwindow", "Panedwindow.background -sticky {}"},
    {"ComboboxPopdownFrame", "ComboboxPopdownFrame.border -sticky nswe"},
    {"Horizontal.Sash", "Sash.hsash -sticky we"},
    {"Vertical.Sash", "Sash.vsash -sticky ns"},
    {NULL, NULL}};

static const struct {
    const char *name, *value;
} elements[] = {
    {"", ""},
    {"Checkbutton.indicator", "-background -indicatorcolor -indicatorrelief -indicatordiameter -indicatormargin "
                              "-borderwidth"},
    {"Menubutton.indicator", "-background -indicatorwidth -indicatorheight -borderwidth -indicatorrelief "
                             "-indicatormargin"},
    {"Radiobutton.indicator", "-background -indicatorcolor -indicatorrelief -indicatordiameter -indicatormargin "
                              "-borderwidth"},
    {"Treeheading.cell", "-background -rownumber"},
    {"Treeitem.indicator", "-foreground -indicatorsize -indicatormargins"},
    {"Treeitem.row", "-background -rownumber"},
    {"arrow", "-background -relief -borderwidth -arrowcolor -arrowsize"},
    {"background", "-background"},
    {"border", "-background -borderwidth -relief"},
    {"client", "-borderwidth -background"},
    {"downarrow", "-background -relief -borderwidth -arrowcolor -arrowsize"},
    {"field", "-fieldbackground -borderwidth"},
    {"fill", "-background"},
    {"focus", "-focuscolor -focusthickness"},
    {"hsash", "-sashthickness"},
    {"hseparator", "-orient -background"},
    {"image", "-image -stipple -background"},
    {"indicator", ""},
    {"label", "-compound -space -text -font -foreground -underline -width -anchor -justify -wraplength "
              "-embossed -image -stipple -background"},
    {"leftarrow", "-background -relief -borderwidth -arrowcolor -arrowsize"},
    {"padding", "-padding -relief -shiftrelief"},
    {"pbar", "-orient -thickness -barsize -pbarrelief -borderwidth -background"},
    {"rightarrow", "-background -relief -borderwidth -arrowcolor -arrowsize"},
    {"separator", "-orient -background"},
    {"sizegrip", "-background"},
    {"slider", "-sliderlength -sliderthickness -sliderrelief -borderwidth -background -orient"},
    {"tab", "-borderwidth -background"},
    {"text", "-text -font -foreground -underline -width -anchor -justify -wraplength -embossed"},
    {"textarea", "-font -width"},
    {"thumb", "-orient -width -relief -background -borderwidth"},
    {"treearea", ""},
    {"trough", "-borderwidth -troughcolor -troughrelief"},
    {"uparrow", "-background -relief -borderwidth -arrowcolor -arrowsize"},
    {"vsash", "-sashthickness"},
    {"vseparator", "-orient -background"},
    {NULL, NULL}};

/* ---------------------------------------------------------------- テーマ */

static Theme *FindTheme(Tcl_Interp *interp, const char *name)
{
    Theme *t;
    for (t = themes; t; t = t->next) {
        if (strcmp(t->name, name) == 0) {
            return t;
        }
    }
    if (interp) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("theme \"%s\" doesn't exist", name));
    }
    return NULL;
}

static Theme *NewTheme(const char *name, Theme *parent)
{
    Theme *t = (Theme *)ckalloc(sizeof *t);
    t->name = ckalloc(strlen(name) + 1);
    strcpy(t->name, name);
    t->parent = parent;
    Tcl_InitHashTable(&t->styles, TCL_STRING_KEYS);
    Tcl_InitHashTable(&t->elements, TCL_STRING_KEYS);
    t->next = themes;
    return themes = t;
}

static Style *GetStyle(Theme *t, const char *name)
{
    int isNew;
    Tcl_HashEntry *e = Tcl_CreateHashEntry(&t->styles, name, &isNew);
    if (isNew) {
        Style *s = (Style *)ckalloc(sizeof *s);
        memset(s, 0, sizeof *s);
        Tcl_SetHashValue(e, s);
    }
    return (Style *)Tcl_GetHashValue(e);
}

static const Style *FindStyle(Theme *t, const char *name)
{
    Tcl_HashEntry *e = Tcl_FindHashEntry(&t->styles, name);
    return e ? (const Style *)Tcl_GetHashValue(e) : NULL;
}

static void Put(Tcl_Obj **dict, const char *name, Tcl_Obj *value)
{
    if (!*dict) {
        *dict = Tcl_NewDictObj();
        Tcl_IncrRefCount(*dict);
    }
    Tcl_DictObjPut(NULL, *dict, Tcl_NewStringObj(name, -1), value);
}

static void Replace(Tcl_Obj **slot, Tcl_Obj *o)
{
    Tcl_IncrRefCount(o);
    if (*slot) {
        Tcl_DecrRefCount(*slot);
    }
    *slot = o;
}

/* ------------------------------------------------------------------ 検索 */

/* 「A.B.C」の次は「B.C」、「C」、「.」の順。終わりはNULL。 */
static const char *Next(const char *name)
{
    const char *dot;
    if (strcmp(name, ".") == 0) {
        return NULL;
    }
    dot = strchr(name, '.');
    return dot && dot[1] ? dot + 1 : ".";
}

static Tcl_Obj *Get(Tcl_Obj *dict, Tcl_Obj *key)
{
    Tcl_Obj *v = NULL;
    if (dict) {
        Tcl_DictObjGet(NULL, dict, key, &v);
    }
    return v;
}

/* 状態に合う値。onには、その条件のうち「その状態であること」を求めたものを返す。 */
static Tcl_Obj *Match(Tcl_Obj *map, unsigned state, unsigned *on)
{
    Tcl_Size n, i;
    Tcl_Obj **v;
    unsigned off;
    if (Tcl_ListObjGetElements(NULL, map, &n, &v) != TCL_OK) {
        return NULL;
    }
    for (i = 0; i + 1 < n; i += 2) {
        if (TuiState_Spec(NULL, v[i], on, &off) == TCL_OK && (state & *on) == *on && !(state & off)) {
            return v[i + 1];
        }
    }
    *on = 0;
    return NULL;
}

Tcl_Obj *TuiStyle_Find(const char *style, const char *option, unsigned state, int flags, unsigned *on)
{
    Tcl_Obj *key, *v = NULL;
    const char *n;
    const Style *s;
    unsigned dummy;
    if (!on) {
        on = &dummy;
    }
    *on = 0;
    if (!current) {
        return NULL;
    }
    key = Tcl_NewStringObj(option, -1);
    Tcl_IncrRefCount(key);
    /* mapは、この設定を持つ最も近いスタイルのものだけを調べる。 */
    for (n = style; n; n = Next(n)) {
        if ((flags & STYLE_NOROOT) && strcmp(n, ".") == 0) {
            break;
        }
        if ((s = FindStyle(current, n)) != NULL && (v = Get(s->map, key)) != NULL) {
            v = Match(v, state, on);
            break;
        }
    }
    for (n = style; n && !v && !(flags & STYLE_MAPONLY); n = Next(n)) {
        if ((flags & STYLE_NOROOT) && strcmp(n, ".") == 0) {
            break;
        }
        if ((s = FindStyle(current, n)) != NULL) {
            v = Get(s->conf, key);
        }
    }
    Tcl_DecrRefCount(key);
    return v;
}

static Tcl_Obj *FindLayout(const char *style)
{
    Theme *t;
    const char *n;
    const Style *s;
    for (t = current; t; t = t->parent) {
        for (n = style; n; n = Next(n)) {
            if ((s = FindStyle(t, n)) != NULL && s->layout) {
                return s->layout;
            }
        }
    }
    return NULL;
}

static int IsTtk(const Win *w)
{
    return strncmp(w->wc->cmdName, "ttk::", 5) == 0;
}

/* 向きのあるものは、Tkと同じく名前の前にHorizontal.かVertical.が付く。 */
const char *TuiStyle_Name(Win *w, const char *part)
{
    static char bufs[4][256];
    static int at;
    char *buf = bufs[at = (at + 1) % 4];
    const char *s = TuiOpt_Get(w, "-style"), *orient = "";
    if (strcmp(w->wc->className, "TPanedwindow") != 0 && strcmp(w->wc->className, "TSeparator") != 0 &&
        (orient = TuiOpt_Get(w, "-orient")) != NULL) {
        orient = *orient == 'v' ? "Vertical." : "Horizontal.";
    } else {
        orient = "";
    }
    if (!s || !*s) {
        s = w->className;
    }
    sprintf(buf, "%s%.200s%s", orient, s, part);
    if (s == w->className && !FindLayout(buf)) {
        sprintf(buf, "%s%.200s%s", orient, w->wc->className, part);
    }
    return buf;
}

int TuiStyle_Check(Tcl_Interp *interp, Win *w)
{
    const char *s;
    if (!IsTtk(w) || !(s = TuiOpt_Get(w, "-style")) || !*s) {
        return TCL_OK;
    }
    s = TuiStyle_Name(w, "");
    if (FindLayout(s)) {
        return TCL_OK;
    }
    Tcl_SetObjResult(interp, Tcl_ObjPrintf("Layout %s not found", s));
    return TCL_ERROR;
}

int TuiStyle_Color(const char *style, const char *option, unsigned state, int flags, unsigned *on)
{
    Tcl_Obj *o = TuiStyle_Find(style, option, state, flags, on);
    int c = TUI_DEFAULT_COLOR;
    if (o) {
        TuiGet_Color(NULL, Tcl_GetString(o), &c);
    }
    return c;
}

int TuiStyle_Contrast(int bg)
{
    if (bg < 0) {
        return TUI_DEFAULT_COLOR;
    }
    return (bg >> 16 & 255) * 299 + (bg >> 8 & 255) * 587 + (bg & 255) * 114 > 140000 ? 0x000000 : 0xFFFFFF;
}

TuiLook TuiStyle_Look(const char *style, unsigned state, int fg, int bg)
{
    TuiLook k;
    unsigned on;
    Tcl_Obj *font;
    k.on = 0;
    k.attr = 0;
    k.fg = fg >= 0 ? fg : TuiStyle_Color(style, "-foreground", state, 0, &k.on);
    k.bg = bg >= 0 ? bg : TuiStyle_Color(style, "-background", state, 0, &on);
    if (bg < 0) {
        k.on |= on;
    }
    if (k.fg < 0) {
        k.fg = TuiStyle_Contrast(k.bg);
    }
    font = TuiStyle_Find(style, "-font", state, 0, NULL);
    if (font && TuiGet_Font(NULL, font, &k.attr) != TCL_OK) {
        k.attr = 0;
    }
    return k;
}

/* 「.」の設定は、部品の画像で枠を描くテーマのものであることが多く、使うとボタンの範囲が分からなくなる。 */
int TuiStyle_Relief(const char *style, unsigned state, int dflt, int relief, int bd)
{
    static const char *const names[] = {"flat", "groove", "raised", "ridge", "solid", "sunken", NULL};
    Tcl_Obj *o;
    if (relief < 0) {
        relief = dflt;
        if ((o = TuiStyle_Find(style, "-relief", state, STYLE_NOROOT, NULL)) != NULL) {
            Tcl_GetIndexFromObj(NULL, o, names, "relief", 0, &relief);
        }
    }
    if (bd < 0 && (o = TuiStyle_Find(style, "-borderwidth", state, STYLE_NOROOT, NULL)) != NULL) {
        if (TuiGet_Pixels(NULL, o, PX_LINE, &bd) != TCL_OK) {
            bd = -1;
        }
    }
    return bd == 0 ? RELIEF_FLAT : relief;
}

const char *TuiStyle_String(const char *style, const char *option, unsigned state)
{
    Tcl_Obj *o = TuiStyle_Find(style, option, state, 0, NULL);
    return o ? Tcl_GetString(o) : "";
}

int TuiStyle_Has(const char *style, const char *element)
{
    Tcl_Obj *o = FindLayout(style);
    return o && strstr(Tcl_GetString(o), element) != NULL;
}

int TuiStyle_Empty(const char *style)
{
    Tcl_Obj *o = FindLayout(style);
    return o && strncmp(Tcl_GetString(o), "null ", 5) == 0;
}

/* ------------------------------------------------------------ 変更の通知 */

static void Notify(ClientData cd)
{
    App *app = (App *)cd;
    Tcl_Interp *interp = app->interp;
    Tcl_Preserve(interp);
    if (app->root && Tcl_EvalEx(interp, "::ttk::ThemeChanged", -1, TCL_EVAL_GLOBAL) != TCL_OK) {
        Tcl_BackgroundException(interp, TCL_ERROR);
    }
    Tcl_Release(interp);
    pending = 0;      /* Tkと同じく、通知の処理中の変更では通知し直さない */
}

static void Changed(App *app)
{
    if (!app->root) {
        return;
    }
    app->styleDirty = 1;
    TuiApp_Relayout(app);
    if (!pending) {
        Tcl_DoWhenIdle(Notify, app);
    }
    pending = 1;
}

/* ------------------------------------------------------------------ 配置 */

/* 配置の指定を確かめ、省略されたものを補った形に直す。 */
static Tcl_Obj *ParseLayout(Tcl_Interp *interp, Tcl_Obj *spec)
{
    static const char *const opts[] = {"-side", "-sticky", "-expand", "-border", "-unit", "-children", NULL};
    static const char *const sides[] = {"left", "right", "top", "bottom", NULL};
    Tcl_Size n, i = 0;
    Tcl_Obj **v, *res;
    if (Tcl_ListObjGetElements(interp, spec, &n, &v) != TCL_OK) {
        return NULL;
    }
    if (n == 0) {
        Tcl_ResetResult(interp);
        return NULL;
    }
    res = Tcl_NewListObj(0, NULL);
    Tcl_IncrRefCount(res);
#define ADD(s) Tcl_ListObjAppendElement(NULL, res, Tcl_NewStringObj(s, -1))
    while (i < n) {
        int side = -1, stick = 15, flags[3] = {0, 0, 0}, k;
        char buf[5], *b = buf;
        const char *s;
        Tcl_Obj *children = NULL;
        ADD(Tcl_GetString(v[i++]));
        while (i < n && *Tcl_GetString(v[i]) == '-') {
            if (Tcl_GetIndexFromObj(interp, v[i], opts, "option", 0, &k) != TCL_OK) {
                goto fail;
            }
            if (i + 1 >= n) {
                Tcl_SetObjResult(interp, Tcl_ObjPrintf("Missing value for option %s", Tcl_GetString(v[i])));
                goto fail;
            }
            if (k == 0) {
                if (Tcl_GetIndexFromObj(interp, v[i + 1], sides, "side", 0, &side) != TCL_OK) {
                    goto fail;
                }
            } else if (k == 1) {
                for (stick = 0, s = Tcl_GetString(v[i + 1]); *s; s++) {
                    const char *p = strchr("nswe", *s);
                    if (!p) {
                        Tcl_SetObjResult(interp,
                                         Tcl_ObjPrintf("Bad -sticky specification %s", Tcl_GetString(v[i + 1])));
                        goto fail;
                    }
                    stick |= 1 << (p - "nswe");
                }
            } else if (k < 5) {
                if (Tcl_GetBooleanFromObj(interp, v[i + 1], &flags[k - 2]) != TCL_OK) {
                    goto fail;
                }
            } else {
                if (children) {
                    Tcl_DecrRefCount(children);
                }
                if (!(children = ParseLayout(interp, v[i + 1]))) {
                    goto fail;
                }
            }
            i += 2;
        }
        if (flags[0]) {
            ADD("-expand");
            ADD("1");
        }      /* Tkと同じく、-expandがあると-sideは出ない */
        else if (side >= 0) {
            ADD("-side");
            ADD(sides[side]);
        }
        for (k = 0; k < 4; k++) {
            if (stick & 1 << k) {
                *b++ = "nswe"[k];
            }
        }
        *b = 0;
        ADD("-sticky");
        ADD(buf);
        if (flags[1]) {
            ADD("-border");
            ADD("1");
        }
        if (flags[2]) {
            ADD("-unit");
            ADD("1");
        }
        if (children) {
            ADD("-children");
            Tcl_ListObjAppendElement(NULL, res, children);
            Tcl_DecrRefCount(children);
        }
    }
#undef ADD
    return res;      /* 参照は1つ。呼び出し側が持つ */
fail:
    Tcl_DecrRefCount(res);
    return NULL;
}

/* -------------------------------------------------------------- コマンド */

static int Usage(Tcl_Interp *interp, int n, Tcl_Obj *const objv[], const char *msg)
{
    Tcl_WrongNumArgs(interp, n, objv, msg);
    return TCL_ERROR;
}

/* configureとmap。辞書はそのまま渡すと型がPythonに伝わらないので、リストにして返す。 */
static int Settings(App *app, Tcl_Interp *interp, int map, int objc, Tcl_Obj *const objv[])
{
    Style *s;
    Tcl_Obj **slot, *list, *v;
    int i;
    if (objc < 3 || (objc > 4 && objc % 2 == 0)) {
        return Usage(interp, 2, objv, "style ?-option ?value...??");
    }
    s = GetStyle(current, Tcl_GetString(objv[2]));
    slot = map ? &s->map : &s->conf;
    if (objc == 3) {
        Tcl_DictSearch search;
        Tcl_Obj *k;
        int done;
        if (!*slot) {
            return TCL_OK;
        }
        list = Tcl_NewListObj(0, NULL);
        for (Tcl_DictObjFirst(NULL, *slot, &search, &k, &v, &done); !done; Tcl_DictObjNext(&search, &k, &v, &done)) {
            Tcl_ListObjAppendElement(NULL, list, k);
            Tcl_ListObjAppendElement(NULL, list, v);
        }
        Tcl_SetObjResult(interp, list);
        return TCL_OK;
    }
    if (objc == 4) {
        if ((v = Get(*slot, objv[3])) != NULL) {
            Tcl_SetObjResult(interp, v);
        }
        return TCL_OK;
    }
    for (i = 3; i < objc; i += 2) {
        if (map) {
            Tcl_Size n, k;
            Tcl_Obj **e;
            unsigned on, off;
            if (Tcl_ListObjGetElements(interp, objv[i + 1], &n, &e) != TCL_OK) {
                return TCL_ERROR;
            }
            if (n % 2) {
                Tcl_SetObjResult(interp, Tcl_NewStringObj("State map must have an even number of elements", -1));
                return TCL_ERROR;
            }
            for (k = 0; k < n; k += 2) {
                if (TuiState_Spec(interp, e[k], &on, &off) != TCL_OK) {
                    return TCL_ERROR;
                }
            }
        }
        Put(slot, Tcl_GetString(objv[i]), objv[i + 1]);
    }
    Changed(app);
    return TCL_OK;
}

static int LayoutCmd(App *app, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    const char *name;
    Tcl_Obj *o;
    if (objc < 3 || objc > 4) {
        return Usage(interp, 2, objv, "name ?spec?");
    }
    name = Tcl_GetString(objv[2]);
    if (objc == 3) {
        if (!(o = FindLayout(name))) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("Layout %s not found", name));
            return TCL_ERROR;
        }
        Tcl_SetObjResult(interp, o);
        return TCL_OK;
    }
    if (!(o = ParseLayout(interp, objv[3]))) {
        return TCL_ERROR;
    }
    Replace(&GetStyle(current, name)->layout, o);
    Tcl_DecrRefCount(o);
    Changed(app);
    return TCL_OK;
}

/* 「Button.border」が無ければ「border」を探す。 */
static Tcl_Obj *FindElement(Theme *from, const char *name)
{
    const char *n, *dot;
    Theme *t;
    Tcl_HashEntry *e;
    for (n = name;; n = dot + 1) {
        for (t = from; t; t = t->parent) {
            if ((e = Tcl_FindHashEntry(&t->elements, n)) != NULL) {
                return (Tcl_Obj *)Tcl_GetHashValue(e);
            }
        }
        if (!(dot = strchr(n, '.'))) {
            return NULL;
        }
    }
}

static int ElementCmd(Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"create", "names", "options", NULL};
    static const char *const imageOpts[] = {"-border", "-height", "-padding", "-sticky", "-width", NULL};
    int k, i, isNew;
    Tcl_Obj *o;
    if (objc < 3) {
        return Usage(interp, 2, objv, "option ?arg ...?");
    }
    if (Tcl_GetIndexFromObj(interp, objv[2], subs, "command", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    if (k == 1) {
        Theme *t;
        Tcl_HashEntry *e;
        Tcl_HashSearch s;
        if (objc != 3) {
            return Usage(interp, 3, objv, NULL);
        }
        o = Tcl_NewDictObj();
        for (t = current; t; t = t->parent) {
            for (e = Tcl_FirstHashEntry(&t->elements, &s); e; e = Tcl_NextHashEntry(&s)) {
                Tcl_DictObjPut(NULL, o, Tcl_NewStringObj((char *)Tcl_GetHashKey(&t->elements, e), -1), Tcl_NewObj());
            }
        }
        Tcl_IncrRefCount(o);
        {
            Tcl_DictSearch search;
            Tcl_Obj *key, *v, *list = Tcl_NewListObj(0, NULL);
            int done;
            for (Tcl_DictObjFirst(NULL, o, &search, &key, &v, &done); !done;
                 Tcl_DictObjNext(&search, &key, &v, &done)) {
                Tcl_ListObjAppendElement(NULL, list, key);
            }
            Tcl_SetObjResult(interp, list);
        }
        Tcl_DecrRefCount(o);
        return TCL_OK;
    }
    if (k == 2) {
        if (objc != 4) {
            return Usage(interp, 3, objv, "element");
        }
        if ((o = FindElement(current, Tcl_GetString(objv[3]))) != NULL) {
            Tcl_SetObjResult(interp, o);
        }
        return TCL_OK;
    }
    if (objc < 5) {
        return Usage(interp, 3, objv, "name type ?-option value ...?");
    }
    o = NULL;
    if (strcmp(Tcl_GetString(objv[4]), "from") == 0) {
        Theme *t;
        if (objc < 6 || objc > 7) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj("wrong # args: should be \"theme ?element?\"", -1));
            return TCL_ERROR;
        }
        if (!(t = FindTheme(interp, Tcl_GetString(objv[5])))) {
            return TCL_ERROR;
        }
        o = FindElement(t, Tcl_GetString(objv[objc == 7 ? 6 : 3]));
    } else if (strcmp(Tcl_GetString(objv[4]), "image") == 0) {
        if (objc < 6) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj("Must supply a base image", -1));
            return TCL_ERROR;
        }
        if (TuiImage_Check(interp, Tcl_GetString(objv[5]), 1) != TCL_OK) {
            return TCL_ERROR;
        }
        for (i = 6; i < objc; i += 2) {
            if (Tcl_GetIndexFromObj(interp, objv[i], imageOpts, "option", 0, &isNew) != TCL_OK) {
                return TCL_ERROR;
            }
            if (i + 1 >= objc) {
                Tcl_SetObjResult(interp, Tcl_ObjPrintf("Value for %s missing", Tcl_GetString(objv[i])));
                return TCL_ERROR;
            }
        }
    } else {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("No such element type %s", Tcl_GetString(objv[4])));
        return TCL_ERROR;
    }
    {
        Tcl_HashEntry *e = Tcl_CreateHashEntry(&current->elements, Tcl_GetString(objv[3]), &isNew);
        if (!isNew) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("Duplicate element %s", Tcl_GetString(objv[3])));
            return TCL_ERROR;
        }
        if (!o) {
            o = Tcl_NewObj();
        }
        Tcl_IncrRefCount(o);
        Tcl_SetHashValue(e, o);
    }
    if (*Tcl_GetString(objv[4]) == 'i') {
        Tcl_SetObjResult(interp, objv[3]);
    }
    return TCL_OK;
}

/* scriptの間だけ、設定の対象をtにする。 */
static int RunSettings(Tcl_Interp *interp, Theme *t, Tcl_Obj *script)
{
    Theme *old = current;
    int code;
    current = t;
    code = Tcl_EvalObjEx(interp, script, 0);
    current = old;
    return code;
}

static int ThemeCmd(App *app, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"create", "names", "settings", "use", NULL};
    static const char *const opts[] = {"-parent", "-settings", NULL};
    Theme *t, *parent;
    Tcl_Obj *o, *script = NULL;
    int k, i, code;
    if (objc < 3) {
        return Usage(interp, 2, objv, "option ?arg ...?");
    }
    if (Tcl_GetIndexFromObj(interp, objv[2], subs, "command", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    switch (k) {
    case 0:
        if (objc < 4 || objc % 2) {
            return Usage(interp, 3, objv, "name ?-option value ...?");
        }
        parent = FindTheme(NULL, "default");
        for (i = 4; i < objc; i += 2) {
            int opt;
            if (Tcl_GetIndexFromObj(interp, objv[i], opts, "option", 0, &opt) != TCL_OK) {
                return TCL_ERROR;
            }
            if (opt == 1) {
                script = objv[i + 1];
            } else if (!(parent = FindTheme(interp, Tcl_GetString(objv[i + 1])))) {
                return TCL_ERROR;
            }
        }
        if (FindTheme(NULL, Tcl_GetString(objv[3]))) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("Theme %s already exists", Tcl_GetString(objv[3])));
            return TCL_ERROR;
        }
        t = NewTheme(Tcl_GetString(objv[3]), parent);
        if (script && (code = RunSettings(interp, t, script)) != TCL_OK) {
            return code;
        }
        Tcl_SetObjResult(interp, objv[3]);
        return TCL_OK;
    case 1:
        o = Tcl_NewListObj(0, NULL);
        for (t = themes; t; t = t->next) {
            Tcl_ListObjAppendElement(NULL, o, Tcl_NewStringObj(t->name, -1));
        }
        Tcl_SetObjResult(interp, o);
        return TCL_OK;
    case 2:
        if (objc != 5) {
            return Usage(interp, 3, objv, "theme script");
        }
        if (!(t = FindTheme(interp, Tcl_GetString(objv[3])))) {
            return TCL_ERROR;
        }
        return RunSettings(interp, t, objv[4]);
    default:
        if (objc > 4) {
            return Usage(interp, 3, objv, "?theme?");
        }
        if (objc == 3) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj(current->name, -1));
            return TCL_OK;
        }
        if (!(t = FindTheme(interp, Tcl_GetString(objv[3])))) {
            return TCL_ERROR;
        }
        current = t;
        Changed(app);
        return TCL_OK;
    }
}

int TuiStyle_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"configure", "map", "lookup", "layout", "theme", "element", NULL};
    App *app = (App *)cd;
    Tcl_Obj *o;
    unsigned on = 0, off;
    int k;
    if (objc < 2) {
        return Usage(interp, 1, objv, "option ?arg ...?");
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "command", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    switch (k) {
    case 0:
    case 1:
        return Settings(app, interp, k, objc, objv);
    case 3:
        return LayoutCmd(app, interp, objc, objv);
    case 4:
        return ThemeCmd(app, interp, objc, objv);
    case 5:
        return ElementCmd(interp, objc, objv);
    }
    if (objc < 4 || objc > 6) {
        return Usage(interp, 2, objv, "style -option ?state? ?default?");
    }
    if (objc > 4 && TuiState_Spec(interp, objv[4], &on, &off) != TCL_OK) {
        return TCL_ERROR;
    }
    o = TuiStyle_Find(Tcl_GetString(objv[2]), Tcl_GetString(objv[3]), on, 0, NULL);
    if (!o && objc == 6) {
        o = objv[5];
    }
    if (o) {
        Tcl_SetObjResult(interp, o);
    }
    return TCL_OK;
}

/* ---------------------------------------------------------- 初期化と解放 */

void TuiStyle_Init(void)
{
    Theme *classic = NewTheme("classic", NULL), *t = NewTheme("default", NULL);
    int i, isNew;
    for (i = 0; layouts[i].name; i++) {
        Tcl_Obj *o = Tcl_NewStringObj(layouts[i].value, -1);
        Replace(&GetStyle(t, layouts[i].name)->layout, o);
    }
    for (i = 0; elements[i].name; i++) {
        Tcl_Obj *o = Tcl_NewStringObj(elements[i].value, -1);
        Tcl_IncrRefCount(o);
        Tcl_SetHashValue(Tcl_CreateHashEntry(&t->elements, elements[i].name, &isNew), o);
    }
    classic->parent = t;
    NewTheme("alt", t);
    NewTheme("clam", t);
    for (current = themes; current; current = current->next) {
        Put(&GetStyle(current, ".")->conf, "-font", Tcl_NewStringObj("TkDefaultFont", -1));
        Put(&GetStyle(current, "TButton")->conf, "-anchor", Tcl_NewStringObj("center", -1));
        Put(&GetStyle(current, "Toolbutton")->conf, "-anchor", Tcl_NewStringObj("center", -1));
        Put(&GetStyle(current, "Toolbutton")->conf, "-relief", Tcl_NewStringObj("flat", -1));
    }
    current = t;
}

void TuiStyle_FreeAll(App *app)
{
    if (pending) {
        Tcl_CancelIdleCall(Notify, app);
    }
    pending = 0;
    while (themes) {
        Theme *t = themes;
        Tcl_HashEntry *e;
        Tcl_HashSearch s;
        themes = t->next;
        for (e = Tcl_FirstHashEntry(&t->styles, &s); e; e = Tcl_NextHashEntry(&s)) {
            Style *st = (Style *)Tcl_GetHashValue(e);
            if (st->conf) {
                Tcl_DecrRefCount(st->conf);
            }
            if (st->map) {
                Tcl_DecrRefCount(st->map);
            }
            if (st->layout) {
                Tcl_DecrRefCount(st->layout);
            }
            ckfree((char *)st);
        }
        for (e = Tcl_FirstHashEntry(&t->elements, &s); e; e = Tcl_NextHashEntry(&s)) {
            Tcl_DecrRefCount((Tcl_Obj *)Tcl_GetHashValue(e));
        }
        Tcl_DeleteHashTable(&t->styles);
        Tcl_DeleteHashTable(&t->elements);
        ckfree(t->name);
        ckfree((char *)t);
    }
    current = NULL;
}
