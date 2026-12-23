/*
 * tuitk_font.c -- fontコマンドと、-fontの解釈
 *
 * 端末の文字は1種類で、大きさも変えられない。書体と大きさは値として覚えるだけにし、
 * 太字・斜体・下線・取り消し線だけを表示に使う。書体の名前は常に"terminal"と答える。
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tuitk_int.h"

typedef struct Font {
    char *family;
    int size, bold, italic, underline, overstrike;
} Font;

static const char family[] = "terminal";

enum { DEFAULT_SIZE = 10 };

static Tcl_HashTable fonts;            /* 名前 -> Font*。Appは同時に1つなので、表も1つ */
static Tcl_HashTable users;            /* opts -> OptSet*。-fontを持つオプションの組 */
static int fontsReady, usersReady;

static void SetFamily(Font *f, const char *s)
{
    char *p = ckalloc((unsigned)strlen(s) + 1);
    strcpy(p, s);
    if (f->family) {
        ckfree(f->family);
    }
    f->family = p;
}

static void Clear(Font *f)
{
    memset(f, 0, sizeof *f);
    SetFamily(f, "");
}

static void Store(const char *name, const Font *f)   /* familyの所有権も移る */
{
    Font *p = (Font *)ckalloc(sizeof *p);
    int isNew;
    *p = *f;
    Tcl_SetHashValue(Tcl_CreateHashEntry(&fonts, name, &isNew), p);
}

static void Remove(Tcl_HashEntry *e)
{
    Font *f = (Font *)Tcl_GetHashValue(e);
    ckfree(f->family);
    ckfree((char *)f);
    Tcl_DeleteHashEntry(e);
}

static Tcl_HashEntry *Find(const char *name)
{
    static const struct {
        const char *name;
        int size, bold;
    } std[] = {{"TkDefaultFont", 10, 0},     {"TkTextFont", 10, 0},
               {"TkFixedFont", 10, 0},       {"TkMenuFont", 10, 0},
               {"TkHeadingFont", 10, 1},     {"TkCaptionFont", 12, 1},
               {"TkSmallCaptionFont", 9, 0}, {"TkIconFont", 10, 0},
               {"TkTooltipFont", 9, 0},      {NULL, 0, 0}};

    int i;
    if (!fontsReady) {
        fontsReady = 1;
        Tcl_InitHashTable(&fonts, TCL_STRING_KEYS);
        for (i = 0; std[i].name; i++) {
            Font f;
            Clear(&f);
            SetFamily(&f, family);
            f.size = std[i].size;
            f.bold = std[i].bold;
            Store(std[i].name, &f);
        }
    }
    return Tcl_FindHashEntry(&fonts, name);
}

void TuiFont_FreeAll(void)
{
    Tcl_HashEntry *e;
    Tcl_HashSearch s;
    if (!fontsReady) {
        return;
    }
    while ((e = Tcl_FirstHashEntry(&fonts, &s)) != NULL) {
        Remove(e);
    }
    Tcl_DeleteHashTable(&fonts);
    fontsReady = 0;
}

/* ------------------------------------------------------------------ 解釈 */

static const char *const optNames[] = {"-family", "-size", "-weight", "-slant", "-underline", "-overstrike", NULL};

enum { FAMILY, SIZE, WEIGHT, SLANT, UNDERLINE, OVERSTRIKE };

static int Pair(Tcl_Interp *interp, const char *opt, Tcl_Obj *val, const char *off, const char *on, int *out)
{
    const char *s = Tcl_GetString(val);
    if (strcmp(s, off) == 0) {
        *out = 0;
        return TCL_OK;
    }
    if (strcmp(s, on) == 0) {
        *out = 1;
        return TCL_OK;
    }
    if (interp) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad %s value \"%s\": must be %s, or %s", opt, s, off, on));
    }
    return TCL_ERROR;
}

static int Options(Tcl_Interp *interp, int objc, Tcl_Obj *const objv[], Font *f)
{
    int i, k, code = TCL_OK;
    for (i = 0; i < objc && code == TCL_OK; i += 2) {
        if (Tcl_GetIndexFromObj(interp, objv[i], optNames, "option", TCL_EXACT, &k) != TCL_OK) {
            return TCL_ERROR;
        }
        if (i + 1 >= objc) {
            if (interp) {
                Tcl_SetObjResult(interp, Tcl_ObjPrintf("value for \"%s\" option missing", optNames[k]));
            }
            return TCL_ERROR;
        }
        switch (k) {
        case FAMILY:
            SetFamily(f, Tcl_GetString(objv[i + 1]));
            break;
        case SIZE:
            code = Tcl_GetIntFromObj(interp, objv[i + 1], &f->size);
            break;
        case WEIGHT:
            code = Pair(interp, optNames[k], objv[i + 1], "normal", "bold", &f->bold);
            break;
        case SLANT:
            code = Pair(interp, optNames[k], objv[i + 1], "roman", "italic", &f->italic);
            break;
        case UNDERLINE:
            code = Tcl_GetBooleanFromObj(interp, objv[i + 1], &f->underline);
            break;
        case OVERSTRIKE:
            code = Tcl_GetBooleanFromObj(interp, objv[i + 1], &f->overstrike);
            break;
        }
    }
    return code;
}

/* Xの形式(-foundry-family-weight-slant-...)。大きさまでの項目が揃っているときだけ認める。 */
static int Xlfd(const char *s, Font *f)
{
    Tcl_Size n;
    const char **v;
    Tcl_DString ds;
    int i, ok;
    if (*s == '-') {
        s++;
    }
    Tcl_DStringInit(&ds);
    for (i = 0; s[i]; i++) {   /* "-"で区切ったリストに直す */
        size_t len = strcspn(s + i, "-");
        char *field = ckalloc((unsigned)len + 1);
        memcpy(field, s + i, len);
        field[len] = 0;
        Tcl_DStringAppendElement(&ds, field);
        ckfree(field);
        i += (int)len;
        if (!s[i]) {
            break;
        }
    }
    ok = Tcl_SplitList(NULL, Tcl_DStringValue(&ds), &n, &v) == TCL_OK;
    Tcl_DStringFree(&ds);
    if (!ok) {
        return 0;
    }
    ok = n >= 7;
    if (ok) {
        SetFamily(f, strcmp(v[1], "*") == 0 ? "" : v[1]);
        f->bold = strcmp(v[2], "bold") == 0 || strcmp(v[2], "demibold") == 0;
        f->italic = v[3][0] == 'i' || v[3][0] == 'o';
        if (atoi(v[6]) > 0) {
            f->size = -atoi(v[6]);
        } else if (n > 7 && atoi(v[7]) > 0) {
            f->size = atoi(v[7]) / 10;
        }
    }
    Tcl_Free((char *)v);
    return ok;
}

static int Style(const char *s, Font *f)
{
    if (strcmp(s, "bold") == 0) {
        f->bold = 1;
    } else if (strcmp(s, "normal") == 0) {
        f->bold = 0;
    } else if (strcmp(s, "italic") == 0) {
        f->italic = 1;
    } else if (strcmp(s, "roman") == 0) {
        f->italic = 0;
    } else if (strcmp(s, "underline") == 0) {
        f->underline = 1;
    } else if (strcmp(s, "overstrike") == 0) {
        f->overstrike = 1;
    } else {
        return 0;
    }
    return 1;
}

static int ParseDescription(Tcl_Interp *interp, Tcl_Obj *o, Font *f)
{
    const char *s = Tcl_GetString(o), *dash;
    Tcl_Obj **v;
    Tcl_Size n, i;

    if (*s == '-' || *s == '*') {
        dash = strchr(s + 1, '-');
        if (*s == '*' || s[1] == '*' || (dash && !isspace((unsigned char)dash[-1]))) {
            if (Xlfd(s, f)) {
                return TCL_OK;
            }
        }
        if (*s == '-') {
            if (Tcl_ListObjGetElements(interp, o, &n, &v) != TCL_OK) {
                return TCL_ERROR;
            }
            return Options(interp, (int)n, v, f);
        }
    }
    if (Tcl_ListObjGetElements(NULL, o, &n, &v) != TCL_OK || n < 1) {
        if (interp) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("font \"%s\" doesn't exist", s));
        }
        return TCL_ERROR;
    }
    SetFamily(f, Tcl_GetString(v[0]));
    if (n > 1 && Tcl_GetIntFromObj(interp, v[1], &f->size) != TCL_OK) {
        return TCL_ERROR;
    }
    i = 2;
    if (n == 3) {
        if (Tcl_ListObjGetElements(interp, v[2], &n, &v) != TCL_OK) {
            return TCL_ERROR;
        }
        i = 0;
    }
    for (; i < n; i++) {
        if (!Style(Tcl_GetString(v[i]), f)) {
            if (interp) {
                Tcl_SetObjResult(interp, Tcl_ObjPrintf("unknown font style \"%s\"", Tcl_GetString(v[i])));
            }
            return TCL_ERROR;
        }
    }
    return TCL_OK;
}

/* 名前付きフォントか記述を、fに読み込む。fは後でckfree(f->family)する(失敗時は不要)。 */
static int Parse(Tcl_Interp *interp, Tcl_Obj *o, Font *f)
{
    Tcl_HashEntry *e = Find(Tcl_GetString(o));
    Tcl_Obj *dup;
    int code;
    Clear(f);
    if (e) {
        const Font *src = (const Font *)Tcl_GetHashValue(e);
        char *own = f->family;
        *f = *src;
        f->family = own;
        SetFamily(f, src->family);
        return TCL_OK;
    }
    dup = Tcl_DuplicateObj(o);   /* 読み取り中に、渡された値の内部表現を変えない */
    Tcl_IncrRefCount(dup);
    code = ParseDescription(interp, dup, f);
    Tcl_DecrRefCount(dup);
    if (code != TCL_OK) {
        ckfree(f->family);
    }
    return code;
}

int TuiGet_Font(Tcl_Interp *interp, Tcl_Obj *o, int *attr)
{
    Font f;
    if (Parse(interp, o, &f) != TCL_OK) {
        return TCL_ERROR;
    }
    *attr = (f.bold ? TUI_BOLD : 0) | (f.italic ? TUI_ITALIC : 0) | (f.underline ? TUI_UNDERLINE : 0) |
            (f.overstrike ? TUI_DIM : 0);   /* 取り消し線は端末により出ないので、暗くして代える */
    ckfree(f.family);
    return TCL_OK;
}

/* ------------------------------------------------ 使っているウィジェット */

static int HasFont(const OptSpec *sp)
{
    for (; sp->name; sp++) {
        if (sp->type == OPT_FONT && sp->offset >= 0) {
            return 1;
        }
    }
    return 0;
}

void TuiFont_Watch(const OptSet *set)
{
    OptSet *copy;
    int isNew;
    if (!HasFont(set->specs)) {
        return;
    }
    if (!usersReady) {
        Tcl_InitHashTable(&users, TCL_ONE_WORD_KEYS);
        usersReady = 1;
    }
    copy = (OptSet *)ckalloc(sizeof *copy);
    *copy = *set;
    Tcl_SetHashValue(Tcl_CreateHashEntry(&users, (char *)set->opts, &isNew), copy);
}

void TuiFont_Unwatch(const OptSet *set)
{
    Tcl_HashEntry *e = usersReady ? Tcl_FindHashEntry(&users, (char *)set->opts) : NULL;
    if (!e) {
        return;
    }
    ckfree((char *)Tcl_GetHashValue(e));
    Tcl_DeleteHashEntry(e);
}

/* 名前付きフォントが変わったとき、それを使っている所の見た目を更新する。 */
static void Changed(const char *name)
{
    Tcl_HashEntry *e;
    Tcl_HashSearch s;
    App *app = TuiApp_Current();
    if (!usersReady) {
        return;
    }
    for (e = Tcl_FirstHashEntry(&users, &s); e; e = Tcl_NextHashEntry(&s)) {
        const OptSet *set = (const OptSet *)Tcl_GetHashValue(e);
        int i;
        for (i = 0; set->specs[i].name; i++) {
            const OptSpec *sp = &set->specs[i];
            if (sp->type != OPT_FONT || sp->offset < 0 || !set->opts[i]) {
                continue;
            }
            if (strcmp(Tcl_GetString(set->opts[i]), name) == 0) {
                TuiGet_Font(NULL, set->opts[i], (int *)(void *)((char *)set->rec + sp->offset));
            }
        }
    }
    if (app && app->root) {
        TuiApp_Redraw(app);
    }
}

/* ---------------------------------------------------------- fontコマンド */

static int Usage(Tcl_Interp *interp, int n, Tcl_Obj *const objv[], const char *msg)
{
    Tcl_WrongNumArgs(interp, n, objv, msg);
    return TCL_ERROR;
}

static int Missing(Tcl_Interp *interp, const char *name)
{
    Tcl_SetObjResult(interp, Tcl_ObjPrintf("named font \"%s\" doesn't exist", name));
    return TCL_ERROR;
}

/* "-displayof 窓"があれば2、無ければ0、誤りなら-1。画面は1つなので、窓は存在だけを確かめる。 */
static int DisplayOf(Tcl_Interp *interp, App *app, int objc, Tcl_Obj *const objv[])
{
    const char *s = objc > 0 ? Tcl_GetString(objv[0]) : "";
    if (strlen(s) < 2 || strncmp(s, "-displayof", strlen(s)) != 0) {
        return 0;
    }
    if (objc < 2) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj("value for \"-displayof\" missing", -1));
        return -1;
    }
    return TuiWin_FromObj(interp, app, objv[1]) ? 2 : -1;
}

static Tcl_Obj *Value(const Font *f, int k)
{
    switch (k) {
    case FAMILY:
        return Tcl_NewStringObj(f->family, -1);
    case SIZE:
        return Tcl_NewIntObj(f->size);
    case WEIGHT:
        return Tcl_NewStringObj(f->bold ? "bold" : "normal", -1);
    case SLANT:
        return Tcl_NewStringObj(f->italic ? "italic" : "roman", -1);
    case UNDERLINE:
        return Tcl_NewIntObj(f->underline);
    default:
        return Tcl_NewIntObj(f->overstrike);
    }
}

static int Report(Tcl_Interp *interp, const Font *f, Tcl_Obj *opt)
{
    Tcl_Obj *l;
    int k;
    if (opt) {
        if (Tcl_GetIndexFromObj(interp, opt, optNames, "option", TCL_EXACT, &k) != TCL_OK) {
            return TCL_ERROR;
        }
        Tcl_SetObjResult(interp, Value(f, k));
        return TCL_OK;
    }
    l = Tcl_NewListObj(0, NULL);
    for (k = 0; optNames[k]; k++) {
        Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj(optNames[k], -1));
        Tcl_ListObjAppendElement(NULL, l, Value(f, k));
    }
    Tcl_SetObjResult(interp, l);
    return TCL_OK;
}

static int ActualCmd(Tcl_Interp *interp, App *app, int objc, Tcl_Obj *const objv[])
{
    int skip = DisplayOf(interp, app, objc - 3, objv + 3), n = skip + 3, code;
    Tcl_Obj *opt = NULL, *ch = NULL;
    Font f;
    if (skip < 0) {
        return TCL_ERROR;
    }
    if (n < objc && Tcl_GetString(objv[n])[0] == '-' && Tcl_GetString(objv[n])[1] != '-') {
        opt = objv[n++];
    }
    if (n < objc && strcmp(Tcl_GetString(objv[n]), "--") == 0) {
        n++;
    }
    if (n < objc) {
        ch = objv[n++];
    }
    if (objc < 3 || n < objc) {
        return Usage(interp, 2, objv, "font ?-displayof window? ?option? ?--? ?char?");
    }
    if (ch && TuiUtf_Count(Tcl_GetString(ch)) != 1) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("expected a single character but got \"%.40s\"", Tcl_GetString(ch)));
        return TCL_ERROR;
    }
    if (Parse(interp, objv[2], &f) != TCL_OK) {
        return TCL_ERROR;
    }
    SetFamily(&f, family);
    if (f.size < 0) {
        f.size = -f.size;   /* tk scalingが1なので、ピクセルとポイントは同じ */
    }
    if (!f.size) {
        f.size = DEFAULT_SIZE;
    }
    code = Report(interp, &f, opt);
    ckfree(f.family);
    return code;
}

static int CreateCmd(Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    char buf[32];
    const char *name = objc > 2 ? Tcl_GetString(objv[2]) : "-";
    int skip = 3, i = 1;
    Font f;
    if (*name == '-') {
        do {
            sprintf(buf, "font%d", i++);
        } while (Find(buf));
        name = buf;
        skip = 2;
    }
    Clear(&f);
    if (Options(interp, objc - skip, objv + skip, &f) != TCL_OK) {
        ckfree(f.family);
        return TCL_ERROR;
    }
    if (Find(name)) {
        ckfree(f.family);
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("named font \"%s\" already exists", name));
        return TCL_ERROR;
    }
    Store(name, &f);
    Changed(name);
    Tcl_SetObjResult(interp, Tcl_NewStringObj(name, -1));
    return TCL_OK;
}

static int ConfigureCmd(Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    Tcl_HashEntry *e;
    Font *f, next;
    if (objc < 3) {
        return Usage(interp, 2, objv, "fontname ?-option value ...?");
    }
    if (!(e = Find(Tcl_GetString(objv[2])))) {
        return Missing(interp, Tcl_GetString(objv[2]));
    }
    f = (Font *)Tcl_GetHashValue(e);
    if (objc <= 4) {
        return Report(interp, f, objc == 4 ? objv[3] : NULL);
    }
    Parse(NULL, objv[2], &next);   /* 失敗したら元のままにするため、写しに適用する */
    if (Options(interp, objc - 3, objv + 3, &next) != TCL_OK) {
        ckfree(next.family);
        return TCL_ERROR;
    }
    ckfree(f->family);
    *f = next;
    Changed(Tcl_GetString(objv[2]));
    return TCL_OK;
}

static int MeasureCmd(Tcl_Interp *interp, App *app, int objc, Tcl_Obj *const objv[])
{
    int skip = objc > 4 ? DisplayOf(interp, app, objc - 3, objv + 3) : 0, w = 0, attr;
    const char *s, *end;
    Tcl_Size n;
    if (skip < 0) {
        return TCL_ERROR;
    }
    if (objc - skip != 4) {
        return Usage(interp, 2, objv, "font ?-displayof window? text");
    }
    if (TuiGet_Font(interp, objv[2], &attr) != TCL_OK) {
        return TCL_ERROR;
    }
    s = Tcl_GetStringFromObj(objv[3 + skip], &n);
    for (end = s + n; s < end;) {
        unsigned cp;
        s += TuiUtf_Next(s, end, &cp);
        w += cp < 32 ? 1 : TuiUtf_CharWidth(cp);
    }
    Tcl_SetObjResult(interp, Tcl_NewIntObj(TUI_PXX(w)));
    return TCL_OK;
}

static int MetricsCmd(Tcl_Interp *interp, App *app, int objc, Tcl_Obj *const objv[])
{
    static const char *const names[] = {"-ascent", "-descent", "-linespace", "-fixed", NULL};
    int skip = DisplayOf(interp, app, objc - 3, objv + 3), k, attr, v[4];
    v[1] = tuiUnitH / 5;                 /* textのdlineinfoと合わせる */
    v[2] = tuiUnitH;
    v[0] = v[2] - v[1];
    v[3] = 1;
    if (skip < 0) {
        return TCL_ERROR;
    }
    if (objc < 3 || objc - skip > 4) {
        return Usage(interp, 2, objv, "font ?-displayof window? ?option?");
    }
    if (TuiGet_Font(interp, objv[2], &attr) != TCL_OK) {
        return TCL_ERROR;
    }
    if (objc - skip == 3) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("-ascent %d -descent %d -linespace %d -fixed 1", v[0], v[1], v[2]));
        return TCL_OK;
    }
    if (Tcl_GetIndexFromObj(interp, objv[3 + skip], names, "metric", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    Tcl_SetObjResult(interp, Tcl_NewIntObj(v[k]));
    return TCL_OK;
}

int TuiFont_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"actual",  "configure", "create", "delete", "families",
                                       "measure", "metrics",   "names",  NULL};

    enum { ACTUAL, CONFIGURE, CREATE, DELETE, FAMILIES, MEASURE, METRICS, NAMES };

    App *app = (App *)cd;
    Tcl_HashEntry *e;
    Tcl_HashSearch s;
    Tcl_Obj *l;
    int k, i;

    if (objc < 2) {
        return Usage(interp, 1, objv, "option ?arg?");
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    switch (k) {
    case ACTUAL:
        return ActualCmd(interp, app, objc, objv);
    case CONFIGURE:
        return ConfigureCmd(interp, objc, objv);
    case CREATE:
        return CreateCmd(interp, objc, objv);
    case MEASURE:
        return MeasureCmd(interp, app, objc, objv);
    case METRICS:
        return MetricsCmd(interp, app, objc, objv);
    case DELETE:
        if (objc < 3) {
            return Usage(interp, 2, objv, "fontname ?fontname ...?");
        }
        for (i = 2; i < objc; i++) {
            /* 使っているウィジェットの見た目は、Tkと同じくそのまま残る。 */
            if (!(e = Find(Tcl_GetString(objv[i])))) {
                return Missing(interp, Tcl_GetString(objv[i]));
            }
            Remove(e);
        }
        return TCL_OK;
    case FAMILIES:
        i = DisplayOf(interp, app, objc - 2, objv + 2);
        if (i < 0) {
            return TCL_ERROR;
        }
        if (objc - i != 2) {
            return Usage(interp, 2, objv, "?-displayof window?");
        }
        Tcl_SetObjResult(interp, Tcl_NewStringObj(family, -1));
        return TCL_OK;
    case NAMES:
        if (objc != 2) {
            return Usage(interp, 1, objv, "names");
        }
        Find("");
        l = Tcl_NewListObj(0, NULL);
        for (e = Tcl_FirstHashEntry(&fonts, &s); e; e = Tcl_NextHashEntry(&s)) {
            Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj((const char *)Tcl_GetHashKey(&fonts, e), -1));
        }
        Tcl_SetObjResult(interp, l);
        return TCL_OK;
    }
    return TCL_OK;
}
