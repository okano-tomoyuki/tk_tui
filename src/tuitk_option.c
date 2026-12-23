/* tuitk_option.c -- ウィジェットオプションの解析(cget / configure / state) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "tuitk_int.h"

const char *const tuiAnchorNames[] = {"n", "ne", "e", "se", "s", "sw", "w", "nw", "center", NULL};
static const char *const justifyNames[] = {"left", "right", "center", NULL};
static const char *const reliefNames[] = {"flat", "groove", "raised", "ridge", "solid", "sunken", NULL};

typedef struct NamedColor {
    const char *name;
    int rgb;
} NamedColor;

/* clang-format off */
static const NamedColor colors[] = {
    {"aliceblue", 0xF0F8FF}, {"antiquewhite", 0xFAEBD7}, {"aquamarine", 0x7FFFD4},
    {"azure", 0xF0FFFF}, {"beige", 0xF5F5DC}, {"bisque", 0xFFE4C4}, {"black", 0x000000},
    {"blue", 0x0000FF}, {"blueviolet", 0x8A2BE2}, {"brown", 0xA52A2A}, {"burlywood", 0xDEB887},
    {"cadetblue", 0x5F9EA0}, {"chartreuse", 0x7FFF00}, {"chocolate", 0xD2691E},
    {"coral", 0xFF7F50}, {"cornflowerblue", 0x6495ED}, {"cornsilk", 0xFFF8DC},
    {"cyan", 0x00FFFF}, {"darkblue", 0x00008B}, {"darkcyan", 0x008B8B},
    {"darkgoldenrod", 0xB8860B}, {"darkgray", 0xA9A9A9}, {"darkgreen", 0x006400},
    {"darkgrey", 0xA9A9A9}, {"darkkhaki", 0xBDB76B}, {"darkmagenta", 0x8B008B},
    {"darkolivegreen", 0x556B2F}, {"darkorange", 0xFF8C00}, {"darkorchid", 0x9932CC},
    {"darkred", 0x8B0000}, {"darksalmon", 0xE9967A}, {"darkseagreen", 0x8FBC8F},
    {"darkslateblue", 0x483D8B}, {"darkslategray", 0x2F4F4F}, {"darkslategrey", 0x2F4F4F},
    {"darkturquoise", 0x00CED1}, {"darkviolet", 0x9400D3}, {"deeppink", 0xFF1493},
    {"deepskyblue", 0x00BFFF}, {"dimgray", 0x696969}, {"dimgrey", 0x696969},
    {"dodgerblue", 0x1E90FF}, {"firebrick", 0xB22222}, {"floralwhite", 0xFFFAF0},
    {"forestgreen", 0x228B22}, {"gainsboro", 0xDCDCDC}, {"ghostwhite", 0xF8F8FF},
    {"gold", 0xFFD700}, {"goldenrod", 0xDAA520}, {"gray", 0xBEBEBE}, {"green", 0x008000},
    {"greenyellow", 0xADFF2F}, {"grey", 0xBEBEBE}, {"honeydew", 0xF0FFF0}, {"hotpink", 0xFF69B4},
    {"indianred", 0xCD5C5C}, {"ivory", 0xFFFFF0}, {"khaki", 0xF0E68C}, {"lavender", 0xE6E6FA},
    {"lavenderblush", 0xFFF0F5}, {"lawngreen", 0x7CFC00}, {"lemonchiffon", 0xFFFACD},
    {"lightblue", 0xADD8E6}, {"lightcoral", 0xF08080}, {"lightcyan", 0xE0FFFF},
    {"lightgoldenrod", 0xEEDD82}, {"lightgray", 0xD3D3D3}, {"lightgreen", 0x90EE90},
    {"lightgrey", 0xD3D3D3}, {"lightpink", 0xFFB6C1}, {"lightsalmon", 0xFFA07A},
    {"lightseagreen", 0x20B2AA}, {"lightskyblue", 0x87CEFA}, {"lightslategray", 0x778899},
    {"lightslategrey", 0x778899}, {"lightsteelblue", 0xB0C4DE}, {"lightyellow", 0xFFFFE0},
    {"lime", 0x00FF00}, {"limegreen", 0x32CD32}, {"linen", 0xFAF0E6}, {"magenta", 0xFF00FF},
    {"maroon", 0x800000}, {"mediumaquamarine", 0x66CDAA}, {"mediumblue", 0x0000CD},
    {"mediumorchid", 0xBA55D3}, {"mediumpurple", 0x9370DB}, {"mediumseagreen", 0x3CB371},
    {"mediumslateblue", 0x7B68EE}, {"mediumspringgreen", 0x00FA9A},
    {"mediumturquoise", 0x48D1CC}, {"mediumvioletred", 0xC71585}, {"midnightblue", 0x191970},
    {"mintcream", 0xF5FFFA}, {"mistyrose", 0xFFE4E1}, {"moccasin", 0xFFE4B5},
    {"navajowhite", 0xFFDEAD}, {"navy", 0x000080}, {"navyblue", 0x000080}, {"oldlace", 0xFDF5E6},
    {"olive", 0x808000}, {"olivedrab", 0x6B8E23}, {"orange", 0xFFA500}, {"orangered", 0xFF4500},
    {"orchid", 0xDA70D6}, {"palegoldenrod", 0xEEE8AA}, {"palegreen", 0x98FB98},
    {"paleturquoise", 0xAFEEEE}, {"palevioletred", 0xDB7093}, {"papayawhip", 0xFFEFD5},
    {"peachpuff", 0xFFDAB9}, {"peru", 0xCD853F}, {"pink", 0xFFC0CB}, {"plum", 0xDDA0DD},
    {"powderblue", 0xB0E0E6}, {"purple", 0x800080}, {"red", 0xFF0000}, {"rosybrown", 0xBC8F8F},
    {"royalblue", 0x4169E1}, {"saddlebrown", 0x8B4513}, {"salmon", 0xFA8072},
    {"sandybrown", 0xF4A460}, {"seagreen", 0x2E8B57}, {"seashell", 0xFFF5EE},
    {"sienna", 0xA0522D}, {"silver", 0xC0C0C0}, {"skyblue", 0x87CEEB}, {"slateblue", 0x6A5ACD},
    {"slategray", 0x708090}, {"slategrey", 0x708090}, {"snow", 0xFFFAFA},
    {"springgreen", 0x00FF7F}, {"steelblue", 0x4682B4}, {"tan", 0xD2B48C}, {"teal", 0x008080},
    {"thistle", 0xD8BFD8}, {"tomato", 0xFF6347}, {"turquoise", 0x40E0D0}, {"violet", 0xEE82EE},
    {"violetred", 0xD02090}, {"wheat", 0xF5DEB3}, {"white", 0xFFFFFF}, {"whitesmoke", 0xF5F5F5},
    {"yellow", 0xFFFF00}, {"yellowgreen", 0x9ACD32}
};
/* clang-format on */

static int CompareColor(const void *k, const void *e)
{
    return strcmp((const char *)k, ((const NamedColor *)e)->name);
}

int TuiGet_Color(Tcl_Interp *interp, const char *s, int *out)
{
    char key[40];
    size_t n = 0;
    const char *p;
    const NamedColor *c;

    if (!*s || strcmp(s, "default") == 0 || strncmp(s, "System", 6) == 0 || strncmp(s, "system", 6) == 0) {
        /* Windows/macOSのシステム色は端末の既定色とみなす。 */
        *out = TUI_DEFAULT_COLOR;
        return TCL_OK;
    }
    if (*s == '#') {
        size_t len = strlen(s + 1);
        if ((len == 3 || len == 6 || len == 9 || len == 12) && strspn(s + 1, "0123456789abcdefABCDEF") == len) {
            int k, rgb = 0;
            size_t per = len / 3;
            for (k = 0; k < 3; k++) {
                char hex[3] = {0, 0, 0};
                hex[0] = s[1 + (size_t)k * per];
                hex[1] = per > 1 ? s[2 + (size_t)k * per] : hex[0];
                rgb = rgb << 8 | (int)strtol(hex, NULL, 16);
            }
            *out = rgb;
            return TCL_OK;
        }
        goto bad;
    }
    for (p = s; *p && n < sizeof key - 1; p++) {
        if (*p != ' ') {
            key[n++] = (char)tolower((unsigned char)*p);
        }
    }
    key[n] = 0;
    c = (const NamedColor *)bsearch(key, colors, sizeof colors / sizeof colors[0], sizeof colors[0], CompareColor);
    if (c) {
        *out = c->rgb;
        return TCL_OK;
    }
    if ((strncmp(key, "gray", 4) == 0 || strncmp(key, "grey", 4) == 0) && isdigit((unsigned char)key[4])) {
        char *end;
        long v = strtol(key + 4, &end, 10);
        if (!*end && v <= 100) {
            int g = (int)((v * 255 + 50) / 100);
            *out = g << 16 | g << 8 | g;
            return TCL_OK;
        }
    } else if (n > 1 && key[n - 1] >= '1' && key[n - 1] <= '4') {
        /* X11の"red3"等の段階色は、基本色に一定の比率を掛けて近似する。 */
        static const int pct[4] = {100, 93, 80, 55};
        int f = pct[key[n - 1] - '1'];
        key[n - 1] = 0;
        c = (const NamedColor *)bsearch(key, colors, sizeof colors / sizeof colors[0], sizeof colors[0], CompareColor);
        if (c) {
            *out = ((c->rgb >> 16 & 255) * f / 100) << 16 | ((c->rgb >> 8 & 255) * f / 100) << 8 |
                   ((c->rgb & 255) * f / 100);
            return TCL_OK;
        }
    }
bad:
    if (interp) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("unknown color name \"%s\"", s));
    }
    return TCL_ERROR;
}

/*
 * 単位なしの数値はセル数。物理単位(c/i/m/p)は端末では正確な意味を持たないため、
 * 1セルを約2.5mm幅とみなして丸める。
 */
int tuiUnitW = 1, tuiUnitH = 1;

int TuiCell_Size(double v, TuiAxis axis)
{
    double cells = v / (axis == PX_Y || axis == PX_H ? tuiUnitH : tuiUnitW);
    int n = (int)(cells < 0 ? cells - 0.5 : cells + 0.5);
    return n == 0 && v > 0 && axis >= PX_W && tuiUnitW * tuiUnitH > 1 ? 1 : n;
}

int TuiCell_At(int v, int vertical)
{
    int u = vertical ? tuiUnitH : tuiUnitW;
    return v >= 0 ? v / u : -((-v + u - 1) / u);
}

int TuiCell_Turn(int cells)
{
    return cells > 0 && tuiUnitW != tuiUnitH ? TuiCell_Size((double)cells * tuiUnitW, PX_H) : cells;
}

int TuiGet_Coord(Tcl_Interp *interp, Tcl_Obj *obj, int vertical, int *out)
{
    if (Tcl_GetIntFromObj(interp, obj, out) != TCL_OK) {
        return TCL_ERROR;
    }
    *out = TuiCell_At(*out, vertical);
    return TCL_OK;
}

/* 数値の後の単位は、Tkのものに加えて、換算の影響を受けないu(セル)を使える。 */
int TuiGet_Pixels(Tcl_Interp *interp, Tcl_Obj *obj, TuiAxis axis, int *out)
{
    const char *s = Tcl_GetString(obj);
    char *end;
    double d = strtod(s, &end), mm = 0;
    int cells = 0;

    if (end == s) {
        goto bad;
    }
    while (isspace((unsigned char)*end)) {
        end++;
    }
    switch (*end) {
    case 0:
        break;
    case 'c':
        mm = 10;
        end++;
        break;
    case 'i':
        mm = 25.4;
        end++;
        break;
    case 'm':
        mm = 1;
        end++;
        break;
    case 'p':
        mm = 25.4 / 72;
        end++;
        break;
    case 'u':
        cells = 1;
        end++;
        break;
    default:
        goto bad;
    }
    while (isspace((unsigned char)*end)) {
        end++;
    }
    if (*end || !(d > -1e6 && d < 1e6)) {
        goto bad;
    }
    /* 1x1のときは1セルを2.5mm、換算するときは画面を96dpiとみなす。 */
    if (mm > 0) {
        d *= mm * (tuiUnitW * tuiUnitH > 1 ? 96 / 25.4 : 1 / 2.5);
    }
    *out = cells ? (int)(d < 0 ? d - 0.5 : d + 0.5) : TuiCell_Size(d, axis);
    return TCL_OK;
bad:
    if (interp) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad screen distance \"%s\"", s));
    }
    return TCL_ERROR;
}

int TuiGet_Pad(Tcl_Interp *interp, Tcl_Obj *obj, TuiAxis axis, int *a, int *b)
{
    Tcl_Size n;
    Tcl_Obj **v;
    if (Tcl_ListObjGetElements(interp, obj, &n, &v) != TCL_OK) {
        return TCL_ERROR;
    }
    if (n < 1 || n > 2 || TuiGet_Pixels(NULL, v[0], axis, a) != TCL_OK || *a < 0) {
        goto bad;
    }
    *b = *a;
    if (n == 2 && (TuiGet_Pixels(NULL, v[1], axis, b) != TCL_OK || *b < 0)) {
        goto bad;
    }
    return TCL_OK;
bad:
    Tcl_SetObjResult(interp,
                     Tcl_ObjPrintf("bad pad value \"%s\": must be positive screen distance", Tcl_GetString(obj)));
    return TCL_ERROR;
}

int TuiGet_Anchor(Tcl_Interp *interp, Tcl_Obj *obj, int *out)
{
    return Tcl_GetIndexFromObj(interp, obj, tuiAnchorNames, "anchor", 0, out);
}

void TuiAnchor_Place(int a, int aw, int ah, int w, int h, int *x, int *y)
{
    *x = a == ANCHOR_W || a == ANCHOR_NW || a == ANCHOR_SW   ? 0
         : a == ANCHOR_E || a == ANCHOR_NE || a == ANCHOR_SE ? aw - w
                                                             : (aw - w) / 2;
    *y = a == ANCHOR_N || a == ANCHOR_NW || a == ANCHOR_NE   ? 0
         : a == ANCHOR_S || a == ANCHOR_SW || a == ANCHOR_SE ? ah - h
                                                             : (ah - h) / 2;
}

static TuiAxis AxisOf(const char *name)
{
    static const struct {
        const char *part;
        TuiAxis axis;
    } axes[] = {{"borderwidth", PX_LINE},
                {"thickness", PX_LINE},
                {"insertwidth", PX_LINE},
                {"sashwidth", PX_LINE},
                {"handlesize", PX_LINE},
                {"sliderlength", PX_LINE},
                {"-height", PX_H},
                {"-pady", PX_Y},
                {"-spacing", PX_Y},
                {"-offset", PX_Y},
                {"width", PX_W},
                {"length", PX_W},
                {NULL, PX_X}};

    int i;
    for (i = 0; axes[i].part && !strstr(name, axes[i].part); i++) {
    }
    return axes[i].axis;
}

/* 既定値はセルで書いてあるので、換算するときはその分を掛けておく。 */
static Tcl_Obj *Default(const OptSpec *sp)
{
    TuiAxis axis = sp->type == OPT_PIXELS ? AxisOf(sp->name) : PX_LINE;
    if (axis == PX_LINE || tuiUnitW * tuiUnitH == 1 || !*sp->def) {
        return Tcl_NewStringObj(sp->def, -1);
    }
    return Tcl_ObjPrintf("%d", atoi(sp->def) * (axis == PX_Y || axis == PX_H ? tuiUnitH : tuiUnitW));
}

static int Parse(Tcl_Interp *interp, const OptSet *set, const OptSpec *sp, Tcl_Obj *val)
{
    static const struct {
        const char *name;
        unsigned bits;
    } states[] = {{"normal", 0}, {"active", ST_ACTIVE}, {"disabled", ST_DISABLED}, {"readonly", ST_READONLY}};

    const char *s = Tcl_GetString(val);
    int tmp = 0, i;
    int *ip;

    if (sp->type == OPT_STATE) {
        for (i = 0; i < 4; i++) {
            if (strcmp(s, states[i].name) == 0 && (sp->offset == STATES_TTK || i == 0 || i == 2 ||
                                                   i == (sp->offset == STATES_ACTIVE     ? 1
                                                         : sp->offset == STATES_READONLY ? 3
                                                                                         : 0))) {
                *set->state = (*set->state & ~(unsigned)(ST_ACTIVE | ST_DISABLED | ST_READONLY)) | states[i].bits;
                return TCL_OK;
            }
        }
        if (sp->offset == STATES_TTK) {     /* 本家のttkは、知らない名前をnormalとして扱う */
            *set->state &= ~(unsigned)(ST_ACTIVE | ST_DISABLED | ST_READONLY);
            return TCL_OK;
        }
        if (interp) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad state \"%s\": must be %s", s,
                                                   sp->offset == STATES_ACTIVE     ? "active, disabled, or normal"
                                                   : sp->offset == STATES_READONLY ? "disabled, normal, or readonly"
                                                                                   : "disabled or normal"));
        }
        return TCL_ERROR;
    }
    if (sp->type == OPT_IMAGE || sp->type == OPT_IMAGES) {
        if (interp && TuiImage_Check(interp, s, sp->type == OPT_IMAGES) != TCL_OK) {
            return TCL_ERROR;
        }
    } else if (sp->type == OPT_COMPOUND || sp->type == OPT_TTKCOMPOUND) {
        static const char *const classic[] = {"bottom", "center", "left", "none", "right", "top", NULL};
        static const char *const ttk[] = {"none", "text", "image", "center", "top", "bottom", "left", "right", NULL};
        if (*s && Tcl_GetIndexFromObj(interp, val, sp->type == OPT_COMPOUND ? classic : ttk, "compound", TCL_EXACT,
                                      &i) != TCL_OK) {
            return TCL_ERROR;
        }
    }
    if (sp->type == OPT_STRING || sp->type == OPT_LIST || sp->type == OPT_IMAGE || sp->type == OPT_IMAGES ||
        sp->type == OPT_IMAGESLAZY || sp->type == OPT_COMPOUND || sp->type == OPT_TTKCOMPOUND) {
        if (sp->offset >= 0) {
            *(const char **)(void *)((char *)set->rec + sp->offset) = s;
        }
        return TCL_OK;
    }
    if (sp->type == OPT_DOUBLE) {
        double d = 0;
        if (*s && Tcl_GetDoubleFromObj(interp, val, &d) != TCL_OK) {
            return TCL_ERROR;
        }
        if (sp->offset >= 0) {
            *(double *)(void *)((char *)set->rec + sp->offset) = d;
        }
        return TCL_OK;
    }
    ip = sp->offset >= 0 ? (int *)(void *)((char *)set->rec + sp->offset) : &tmp;
    switch (sp->type) {
    case OPT_PIXELSUNSET:
        if (!*s) {
            *ip = -1;
            return TCL_OK;
        }
        return TuiGet_Pixels(interp, val, AxisOf(sp->name), ip);
    case OPT_PIXELS:
        if (!*s) {
            *ip = 0;
            return TCL_OK;
        }
        return TuiGet_Pixels(interp, val, AxisOf(sp->name), ip);
    case OPT_INT:
        if (!*s) {
            *ip = 0;
            return TCL_OK;
        }
        return Tcl_GetIntFromObj(interp, val, ip);
    case OPT_BOOL:
        return Tcl_GetBooleanFromObj(interp, val, ip);
    case OPT_BOOLUNSET:
        if (!*s) {
            *ip = -1;
            return TCL_OK;
        }
        return Tcl_GetBooleanFromObj(interp, val, ip);
    case OPT_JUSTIFYUNSET:
        if (!*s) {
            *ip = -1;
            return TCL_OK;
        }
        return Tcl_GetIndexFromObj(interp, val, justifyNames, "justification", 0, ip);
    case OPT_COLOR:
        return TuiGet_Color(interp, s, ip);
    case OPT_ANCHOR:
        return TuiGet_Anchor(interp, val, ip);
    case OPT_LABELANCHOR: {
        static const char *const names[] = {"e", "en", "es", "n", "ne", "nw", "s", "se", "sw", "w", "wn", "ws", NULL};
        return Tcl_GetIndexFromObj(interp, val, names, "labelanchor", 0, ip);
    }
    case OPT_JUSTIFY:
        return Tcl_GetIndexFromObj(interp, val, justifyNames, "justification", 0, ip);
    case OPT_RELIEFUNSET:
        if (!*s) {
            *ip = -1;
            return TCL_OK;
        }
        return Tcl_GetIndexFromObj(interp, val, reliefNames, "relief", 0, ip);
    case OPT_RELIEF:
        return Tcl_GetIndexFromObj(interp, val, reliefNames, "relief", 0, ip);
    case OPT_FONT:
        if (!*s && !*sp->def) {
            *ip = 0;
            return TCL_OK;
        }   /* 既定が空の所では、空は「指定なし」 */
        return TuiGet_Font(interp, val, ip);
    default:
        return TCL_OK;
    }
}

static int Count(const OptSpec *sp)
{
    int n = 0;
    while (sp[n].name) {
        n++;
    }
    return n;
}

/* オプション名を番号に変換する。一意な省略形と別名を受け付ける。失敗時は-1。 */
static int Lookup(Tcl_Interp *interp, const OptSpec *sp, const char *name, int followSynonym)
{
    int i, hit = -1, ambiguous = 0;
    size_t len = strlen(name);

    for (i = 0; sp[i].name; i++) {
        if (strcmp(sp[i].name, name) == 0) {
            hit = i;
            ambiguous = 0;
            break;
        }
        if (len > 1 && strncmp(sp[i].name, name, len) == 0) {
            ambiguous = hit >= 0;
            hit = i;
        }
    }
    if (hit < 0 || ambiguous) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("%s option \"%s\"", ambiguous ? "ambiguous" : "unknown", name));
        return -1;
    }
    if (followSynonym && sp[hit].type == OPT_SYNONYM) {
        return Lookup(interp, sp, sp[hit].dbName, 0);
    }
    return hit;
}

static void CountImage(const OptSet *set, int i, int delta)
{
    OptType t = set->specs[i].type;
    if (set->opts[i] && (t == OPT_IMAGE || t == OPT_IMAGES || t == OPT_IMAGESLAZY)) {
        TuiImage_Use(Tcl_GetString(set->opts[i]), t != OPT_IMAGE, delta);
    }
}

static void SetObj(OptSet *set, int i, Tcl_Obj *val)
{
    Tcl_IncrRefCount(val);
    CountImage(set, i, -1);
    if (set->opts[i]) {
        Tcl_DecrRefCount(set->opts[i]);
    }
    set->opts[i] = val;
    CountImage(set, i, 1);
}

/* 途中で失敗したら全オプションを元に戻す。 */
static int Apply(Tcl_Interp *interp, OptSet *set, int objc, Tcl_Obj *const objv[], int created, OptApplied *applied,
                 void *cd)
{
    const OptSpec *sp = set->specs;
    int n = Count(sp), i, code = TCL_OK;
    Tcl_Obj **savedOpts = (Tcl_Obj **)ckalloc(sizeof(Tcl_Obj *) * (size_t)(n + 1));
    char *savedRec = (char *)ckalloc(set->recSize);
    unsigned savedState = *set->state;

    memcpy(savedRec, set->rec, set->recSize);
    for (i = 0; i < n; i++) {
        if ((savedOpts[i] = set->opts[i]) != NULL) {
            Tcl_IncrRefCount(savedOpts[i]);
        }
    }

    for (i = 0; i < objc && code == TCL_OK; i += 2) {
        int k = Lookup(interp, sp, Tcl_GetString(objv[i]), 1);
        if (k < 0) {
            code = TCL_ERROR;
            break;
        }
        if (i + 1 >= objc) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("value for \"%s\" missing", Tcl_GetString(objv[i])));
            code = TCL_ERROR;
            break;
        }
        if (strcmp(sp[k].name, "-class") == 0 && created) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj("can't modify -class option after widget is created", -1));
            code = TCL_ERROR;
            break;
        }
        code = Parse(interp, set, &sp[k], objv[i + 1]);
        if (code == TCL_OK) {
            SetObj(set, k, objv[i + 1]);
        }
    }
    if (code == TCL_OK && applied) {
        code = applied(interp, cd);
    }
    if (code != TCL_OK) {
        memcpy(set->rec, savedRec, set->recSize);
        *set->state = savedState;
        for (i = 0; i < n; i++) {
            if (savedOpts[i]) {
                SetObj(set, i, savedOpts[i]);
            }
        }
    }
    for (i = 0; i < n; i++) {
        if (savedOpts[i]) {
            Tcl_DecrRefCount(savedOpts[i]);
        }
    }
    ckfree((char *)savedOpts);
    ckfree(savedRec);
    return code;
}

/* 既定値を入れる。wがNULLでなければ、optionコマンドで登録された値を既定値より優先する。 */
static int InitSet(Tcl_Interp *interp, OptSet *set, Win *w)
{
    const OptSpec *sp = set->specs;
    const char **db = w ? TuiOptDb_Values(w, sp) : NULL;
    int i, n = Count(sp), code = TCL_OK;

    set->opts = (Tcl_Obj **)ckalloc(sizeof(Tcl_Obj *) * (size_t)(n + 1));
    memset(set->opts, 0, sizeof(Tcl_Obj *) * (size_t)(n + 1));
    TuiFont_Watch(set);
    for (i = 0; i < n; i++) {
        const char *v = db ? db[i] : NULL;
        if (sp[i].type == OPT_SYNONYM) {
            continue;
        }
        if (w && strcmp(sp[i].name, "-class") == 0) {
            v = strcmp(w->className, w->wc->className) != 0 ? w->className : NULL;
        }
        if (v) {
            SetObj(set, i, Tcl_NewStringObj(v, -1));
            if (Parse(code == TCL_OK ? interp : NULL, set, &sp[i], set->opts[i]) == TCL_OK) {
                continue;
            }
            /* 作りかけのまま片付けられるように、失敗しても残りの値は入れておく。 */
            if (code == TCL_OK) {
                Tcl_AppendObjToErrorInfo(
                    interp, Tcl_ObjPrintf("\n    (database entry for \"%s\" in widget \"%s\")", sp[i].name, w->path));
            }
            code = TCL_ERROR;
        }
        SetObj(set, i, Default(&sp[i]));
        if (Parse(code == TCL_OK ? interp : NULL, set, &sp[i], set->opts[i]) != TCL_OK) {
            code = TCL_ERROR;
        }
    }
    if (db) {
        ckfree((char *)db);
    }
    return code;
}

int TuiSet_Init(Tcl_Interp *interp, OptSet *set)
{
    return InitSet(interp, set, NULL);
}

void TuiSet_Free(OptSet *set)
{
    int i, n;
    if (!set->opts) {
        return;
    }
    TuiFont_Unwatch(set);
    n = Count(set->specs);
    for (i = 0; i < n; i++) {
        if (set->opts[i]) {
            CountImage(set, i, -1);
            Tcl_DecrRefCount(set->opts[i]);
        }
    }
    ckfree((char *)set->opts);
    set->opts = NULL;
}

void TuiResult_List(Tcl_Interp *interp)
{
    Tcl_Size n, i;
    int v;
    Tcl_Obj **e, *o = Tcl_DuplicateObj(Tcl_GetObjResult(interp));
    if (Tcl_ListObjGetElements(NULL, o, &n, &e) == TCL_OK) {
        for (i = 0; i < n; i++) {
            Tcl_GetIntFromObj(NULL, e[i], &v);   /* 整数は、整数として扱えるようになる */
        }
    }
    Tcl_SetObjResult(interp, o);
}

/*
 * オプションの値。文字列としては設定されたままだが、型も種類に合わせる。Pythonのtkinterは型を見て値を変換するので、
 * 内部だけの型(Tcl_GetIndexFromObjが付けるindexなど)を残すと、文字列として比べられない値になる。
 */
static Tcl_Obj *Value(const OptSet *set, int i)
{
    static const char *const plain[] = {"int",    "double", "boolean", "booleanString", "wideInt",
                                        "bignum", "list",   "string",  "bytearray",     NULL};
    Tcl_Obj *o = set->opts[i];
    Tcl_Size n;
    int k;
    OptType t = set->specs[i].type;
    if (t == OPT_LIST && *Tcl_GetString(o)) {
        o = Tcl_DuplicateObj(o);
        Tcl_ListObjLength(NULL, o, &n);
        return o;
    }
    if (t == OPT_PIXELS || t == OPT_INT) {
        Tcl_GetIntFromObj(NULL, o, &k);
    }
    if (!o->typePtr) {
        return o;
    }
    for (k = 0; plain[k]; k++) {
        if (strcmp(o->typePtr->name, plain[k]) == 0) {
            return o;
        }
    }
    return Tcl_NewStringObj(Tcl_GetString(o), -1);
}

static Tcl_Obj *Describe(const OptSet *set, int i)
{
    const OptSpec *sp = &set->specs[i];
    Tcl_Obj *v[5];
    v[0] = Tcl_NewStringObj(sp->name, -1);
    v[1] = Tcl_NewStringObj(sp->dbName, -1);
    if (sp->type == OPT_SYNONYM) {
        return Tcl_NewListObj(2, v);
    }
    v[2] = Tcl_NewStringObj(sp->dbClass, -1);
    v[3] = Default(sp);
    v[4] = Value(set, i);
    return Tcl_NewListObj(5, v);
}

static int Configure(Tcl_Interp *interp, OptSet *set, int objc, Tcl_Obj *const objv[], int created, OptApplied *applied,
                     void *cd, int *changed)
{
    int i;
    *changed = 0;
    if (objc == 0) {
        Tcl_Obj *all = Tcl_NewListObj(0, NULL);
        for (i = 0; set->specs[i].name; i++) {
            Tcl_ListObjAppendElement(NULL, all, Describe(set, i));
        }
        Tcl_SetObjResult(interp, all);
        return TCL_OK;
    }
    if (objc == 1) {
        i = Lookup(interp, set->specs, Tcl_GetString(objv[0]), 1);
        if (i < 0) {
            return TCL_ERROR;
        }
        Tcl_SetObjResult(interp, Describe(set, i));
        return TCL_OK;
    }
    *changed = 1;
    return Apply(interp, set, objc, objv, created, applied, cd);
}

int TuiSet_Configure(Tcl_Interp *interp, OptSet *set, int objc, Tcl_Obj *const objv[], OptApplied *applied, void *cd,
                     int *changed)
{
    return Configure(interp, set, objc, objv, 0, applied, cd, changed);
}

int TuiSet_Cget(Tcl_Interp *interp, const OptSet *set, Tcl_Obj *name)
{
    int i = Lookup(interp, set->specs, Tcl_GetString(name), 1);
    if (i < 0) {
        return TCL_ERROR;
    }
    Tcl_SetObjResult(interp, Value(set, i));
    return TCL_OK;
}

int TuiSet_Options(Tcl_Interp *interp, OptSet *set, int objc, Tcl_Obj *const objv[], OptApplied *applied, void *cd,
                   int *changed)
{
    int i;
    *changed = 0;
    if (objc == 1) {
        return TuiSet_Cget(interp, set, objv[0]);
    }
    if (objc == 0) {
        Tcl_Obj *all = Tcl_NewListObj(0, NULL);
        for (i = 0; set->specs[i].name; i++) {
            Tcl_ListObjAppendElement(NULL, all, Tcl_NewStringObj(set->specs[i].name, -1));
            Tcl_ListObjAppendElement(NULL, all, set->opts[i]);
        }
        Tcl_SetObjResult(interp, all);
        return TCL_OK;
    }
    *changed = 1;
    return Apply(interp, set, objc, objv, 0, applied, cd);
}

void TuiSet_Override(OptSet *set, const char *name, const char *value)
{
    int i;
    for (i = 0; set->specs[i].name; i++) {
        if (strcmp(set->specs[i].name, name) == 0) {
            SetObj(set, i, Tcl_NewStringObj(value, -1));
            Parse(NULL, set, &set->specs[i], set->opts[i]);
            return;
        }
    }
}

/* ---------------------------------------------------- ウィジェット向けの窓口 */

static OptSet WinSet(Win *w)
{
    OptSet set;
    set.specs = w->wc->specs;
    set.recSize = w->wc->recSize;
    set.rec = w->rec;
    set.opts = w->opts;
    set.state = &w->state;
    return set;
}

static int WinApplied(Tcl_Interp *interp, void *cd)
{
    Win *w = (Win *)cd;
    if (w->wc->configured && w->wc->configured(interp, w) != TCL_OK) {
        return TCL_ERROR;
    }
    return TuiStyle_Check(interp, w);
}

static void WinChanged(Win *w)
{
    if (w->wc->measure) {
        w->wc->measure(w);
    }
    TuiApp_Relayout(w->app);
}

int TuiOpt_Init(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    OptSet set = WinSet(w);
    int code = InitSet(interp, &set, w);
    w->opts = set.opts;
    if (code == TCL_OK) {
        code = Apply(interp, &set, objc, objv, 0, WinApplied, w);
    }
    if (code == TCL_OK) {
        WinChanged(w);
    }
    return code;
}

int TuiOpt_Configure(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    OptSet set = WinSet(w);
    int changed, code = Configure(interp, &set, objc, objv, w->cmd != NULL, WinApplied, w, &changed);
    if (code == TCL_OK && changed) {
        WinChanged(w);
    }
    return code;
}

int TuiOpt_Cget(Tcl_Interp *interp, Win *w, Tcl_Obj *name)
{
    OptSet set = WinSet(w);
    return TuiSet_Cget(interp, &set, name);
}

void TuiOpt_Override(Win *w, const char *name, const char *value)
{
    OptSet set = WinSet(w);
    TuiSet_Override(&set, name, value);
}

const char *TuiOpt_Get(Win *w, const char *name)
{
    int i;
    for (i = 0; w->opts && w->wc->specs[i].name; i++) {
        if (strcmp(w->wc->specs[i].name, name) == 0) {
            return Tcl_GetString(w->opts[i]);
        }
    }
    return NULL;
}

void TuiOpt_Free(Win *w)
{
    OptSet set = WinSet(w);
    TuiSet_Free(&set);
    w->opts = NULL;
}

static const struct {
    const char *name;
    unsigned bit;
} stateNames[] = {
    {"active", ST_ACTIVE},     {"disabled", ST_DISABLED}, {"focus", ST_FOCUS},         {"pressed", ST_PRESSED},
    {"selected", ST_SELECTED}, {"background", 0x100},     {"alternate", ST_ALTERNATE}, {"invalid", ST_INVALID},
    {"readonly", ST_READONLY}, {"hover", 0x200},          {"reserved1", 0x400},        {"reserved2", 0x800},
    {"reserved3", 0x1000},     {"user3", 0x2000},         {"user2", 0x4000},           {"user1", 0x8000}};

enum { STATE_COUNT = sizeof stateNames / sizeof stateNames[0] };

int TuiState_Spec(Tcl_Interp *interp, Tcl_Obj *spec, unsigned *on, unsigned *off)
{
    Tcl_Size n, i;
    Tcl_Obj **v;
    int k;
    *on = *off = 0;
    if (Tcl_ListObjGetElements(interp, spec, &n, &v) != TCL_OK) {
        return TCL_ERROR;
    }
    for (i = 0; i < n; i++) {
        const char *s = Tcl_GetString(v[i]);
        int neg = *s == '!';
        for (k = 0; k < STATE_COUNT && strcmp(stateNames[k].name, s + neg) != 0; k++) {
        }
        if (k == STATE_COUNT) {
            if (interp) {
                Tcl_SetObjResult(interp, Tcl_ObjPrintf("Invalid state name %s", s + neg));
            }
            return TCL_ERROR;
        }
        *(neg ? off : on) |= stateNames[k].bit;
    }
    return TCL_OK;
}

/* stateを状態指定に従って変える。objv[0]はサブコマンド名。結果は、引数なしなら今の状態、
   ありなら元に戻すための指定。"instate"なら判定だけを行う。 */
int TuiState_Change(Tcl_Interp *interp, unsigned *state, int objc, Tcl_Obj *const objv[])
{
    int instate = strcmp(Tcl_GetString(objv[0]), "instate") == 0, k;
    unsigned on = 0, off = 0, old = *state;
    Tcl_Obj *res;

    if (objc < (instate ? 2 : 1) || objc > (instate ? 3 : 2)) {
        TuiGet_Usage(interp, 1, objv, instate ? "state-spec ?script?" : "state-spec");
        return TCL_ERROR;
    }
    if (objc >= 2 && TuiState_Spec(interp, objv[1], &on, &off) != TCL_OK) {
        return TCL_ERROR;
    }
    if (instate) {
        int match = (*state & on) == on && (*state & off) == 0;
        if (objc == 3) {
            return match ? Tcl_EvalObjEx(interp, objv[2], 0) : TCL_OK;
        }
        Tcl_SetObjResult(interp, Tcl_NewBooleanObj(match));
        return TCL_OK;
    }
    /* 引数なしは現在の状態、引数ありは元へ戻すためのstate-specを返す。 */
    res = Tcl_NewListObj(0, NULL);
    *state = (*state | on) & ~off;
    for (k = 0; k < STATE_COUNT; k++) {
        unsigned b = stateNames[k].bit;
        if (objc == 1 ? (*state & b) != 0 : ((old ^ *state) & b) != 0) {
            Tcl_ListObjAppendElement(NULL, res,
                                     Tcl_ObjPrintf("%s%s", objc == 2 && !(old & b) ? "!" : "", stateNames[k].name));
        }
    }
    /* リストではなく文字列で返す。tkinterは、str()で文字列に直してから分けるため。 */
    Tcl_IncrRefCount(res);
    Tcl_SetObjResult(interp, Tcl_NewStringObj(Tcl_GetString(res), -1));
    Tcl_DecrRefCount(res);
    return TCL_OK;
}

int TuiState_Command(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    unsigned old = w->state, state = old;
    int code;
    if (strcmp(Tcl_GetString(objv[0]), "instate") == 0) {   /* スクリプトの実行中に変わり得る */
        return TuiState_Change(interp, &state, objc, objv);
    }
    code = TuiState_Change(interp, &w->state, objc, objv);
    if (w->state != old) {
        TuiApp_Redraw(w->app);
    }
    return code;
}

void TuiGet_Usage(Tcl_Interp *interp, int n, Tcl_Obj *const objv[], const char *msg)
{
    Tcl_WrongNumArgs(interp, n + 1, objv - 1, msg);   /* 1つ前にパス名がある */
}

int TuiGet_Orient(Tcl_Interp *interp, const char *s, int *vertical)
{
    size_t n = strlen(s);
    if (n && strncmp(s, "horizontal", n) == 0) {
        *vertical = 0;
        return TCL_OK;
    }
    if (n && strncmp(s, "vertical", n) == 0) {
        *vertical = 1;
        return TCL_OK;
    }
    Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad orient \"%s\": must be horizontal or vertical", s));
    return TCL_ERROR;
}

/* 最上位の桁(1の位が0)。libmを使わずに済ませる。 */
static int TopDigit(double x)
{
    int n = 0;
    if (x < 0) {
        x = -x;
    }
    if (x == 0) {
        return 0;
    }
    while (x >= 10 && n < 300) {
        x /= 10;
        n++;
    }
    while (x < 1 - 1e-9 && n > -300) {
        x *= 10;
        n--;
    }
    return n;
}

void TuiGet_NumberFormat(char buf[32], double from, double to, double step, int digits)
{
    int top = TopDigit((from < 0 ? -from : from) > (to < 0 ? -to : to) ? from : to), after;
    if (digits <= 0) {
        digits = top - TopDigit(step) + 1;
    }
    if (digits < 1) {
        digits = 1;
    }
    if (digits > 17) {
        digits = 17;
    }
    after = digits - top - 1;
    if (after < 0) {
        after = 0;
    }
    /* 指数表記の方が短くなる、極端な値だけをそうする。 */
    if ((top >= 0 ? top : 1) + after + (after > 0) <= digits + 4 + (digits > 1)) {
        sprintf(buf, "%%.%df", after);
    } else {
        sprintf(buf, "%%.%de", digits - 1);
    }
}

int TuiGet_Padding(Tcl_Interp *interp, const char *s, int pad[4])
{
    Tcl_Obj *o, **v;
    Tcl_Size n;
    int i, code;

    pad[0] = pad[1] = pad[2] = pad[3] = 0;
    if (!*s) {
        return TCL_OK;
    }
    o = Tcl_NewStringObj(s, -1);
    Tcl_IncrRefCount(o);
    code = Tcl_ListObjGetElements(interp, o, &n, &v);
    if (code == TCL_OK && n > 4) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj("Wrong #elements in padding spec", -1));
        code = TCL_ERROR;
    }
    /* 左 上 右 下。省略分は対称に補う。縦と横で換算が違うので、値からそれぞれ求める。 */
    for (i = 0; code == TCL_OK && n > 0 && i < 4; i++) {
        code = TuiGet_Pixels(interp, v[i < (int)n ? i : i == 3 && n > 1 ? 1 : 0], i % 2 ? PX_Y : PX_X, &pad[i]);
    }
    Tcl_DecrRefCount(o);
    return code;
}
