/*
 * canvas.c -- canvasウィジェット: サブコマンド、タグの検索、イベント、スクロール
 *
 * タグの式、find、ポインタの下の項目の追跡、表示範囲の計算は、Tkのgeneric/tkCanvas.cの手順に基づく
 * (thirdparty/LICENSE-tk.txt)。
 *
 * 表示範囲の左上(ox, oy)は、常にセルの倍数に丸める。丸めないと、スクロールのたびに
 * 図形ごとに違う方向へ丸められ、並びが1セルずつずれて見えるため。
 */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "canvas.h"

int canvCellW = 8, canvCellH = 16;

#define OFF(f) ((int)offsetof(Canvas, f))

/* clang-format off */
static const OptSpec specs[] = {
    {"-background", "background", "Background", "default", OPT_COLOR, OFF(bg)},
    {"-bd", "-borderwidth", "", "", OPT_SYNONYM, -1},
    {"-bg", "-background", "", "", OPT_SYNONYM, -1},
    {"-borderwidth", "borderWidth", "BorderWidth", "0", OPT_PIXELS, OFF(bd)},
    {"-closeenough", "closeEnough", "CloseEnough", "1.0", OPT_DOUBLE, OFF(closeenough)},
    {"-confine", "confine", "Confine", "1", OPT_BOOL, OFF(confine)},
    {"-cursor", "cursor", "Cursor", "", OPT_STRING, -1},
    {"-height", "height", "Height", "265", OPT_STRING, OFF(height)},
    {"-highlightbackground", "highlightBackground", "HighlightBackground", "default", OPT_COLOR, -1},
    {"-highlightcolor", "highlightColor", "HighlightColor", "default", OPT_COLOR, -1},
    {"-highlightthickness", "highlightThickness", "HighlightThickness", "0", OPT_PIXELS, -1},
    {"-insertbackground", "insertBackground", "Foreground", "default", OPT_COLOR, -1},
    {"-insertborderwidth", "insertBorderWidth", "BorderWidth", "0", OPT_PIXELS, -1},
    {"-insertofftime", "insertOffTime", "OffTime", "300", OPT_INT, -1},
    {"-insertontime", "insertOnTime", "OnTime", "600", OPT_INT, -1},
    {"-insertwidth", "insertWidth", "InsertWidth", "2", OPT_STRING, OFF(cursorwidth)},
    {"-offset", "offset", "Offset", "0,0", OPT_STRING, -1},
    {"-relief", "relief", "Relief", "flat", OPT_RELIEF, OFF(relief)},
    {"-scrollregion", "scrollRegion", "ScrollRegion", "", OPT_STRING, OFF(region)},
    {"-selectbackground", "selectBackground", "Foreground", "default", OPT_COLOR, OFF(selbg)},
    {"-selectborderwidth", "selectBorderWidth", "BorderWidth", "0", OPT_STRING, OFF(selwidth)},
    {"-selectforeground", "selectForeground", "Background", "default", OPT_COLOR, OFF(selfg)},
    {"-state", "state", "State", "normal", OPT_STRING, OFF(state)},
    {"-takefocus", "takeFocus", "TakeFocus", "", OPT_STRING, -1},
    {"-width", "width", "Width", "378", OPT_STRING, OFF(width)},
    {"-xscrollcommand", "xScrollCommand", "ScrollCommand", "", OPT_STRING, OFF(xscroll)},
    {"-xscrollincrement", "xScrollIncrement", "ScrollIncrement", "0", OPT_STRING, OFF(xinc)},
    {"-yscrollcommand", "yScrollCommand", "ScrollCommand", "", OPT_STRING, OFF(yscroll)},
    {"-yscrollincrement", "yScrollIncrement", "ScrollIncrement", "0", OPT_STRING, OFF(yinc)},
    {NULL, NULL, NULL, NULL, OPT_STRING, -1}
};
/* clang-format on */

static int Error(Tcl_Interp *interp, Tcl_Obj *msg)
{
    Tcl_SetObjResult(interp, msg);
    return TCL_ERROR;
}

static int Usage(Tcl_Interp *interp, int n, Tcl_Obj *const objv[], const char *msg)
{
    TuiGet_Usage(interp, n, objv, msg);
    return TCL_ERROR;
}

/* -------------------------------------------------------------- 値の解釈 */

/* 単位付きの長さは、96dpiとして換算する。 */
int Canv_Coord(Tcl_Interp *interp, Tcl_Obj *o, double *out)
{
    const char *s = Tcl_GetString(o);
    char *end;
    double v;
    if (Tcl_GetDoubleFromObj(NULL, o, out) == TCL_OK) {
        return TCL_OK;
    }
    v = strtod(s, &end);
    if (end != s) {
        while (isspace((unsigned char)*end)) {
            end++;
        }
        switch (*end) {
        case 'c':
            v *= 96 / 2.54;
            end++;
            break;
        case 'i':
            v *= 96;
            end++;
            break;
        case 'm':
            v *= 96 / 25.4;
            end++;
            break;
        case 'p':
            v *= 96 / 72.0;
            end++;
            break;
        default:
            end = (char *)s;
            break;
        }
        while (end != s && isspace((unsigned char)*end)) {
            end++;
        }
        if (end != s && !*end) {
            *out = v;
            return TCL_OK;
        }
    }
    if (interp) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad screen distance \"%s\"", s));
    }
    return TCL_ERROR;
}

static int Pixel(Tcl_Interp *interp, Tcl_Obj *o, int *out)
{
    double v;
    if (Canv_Coord(interp, o, &v) != TCL_OK) {
        return TCL_ERROR;
    }
    if (!(fabs(v) < 1e9)) {
        return Error(interp, Tcl_ObjPrintf("bad screen distance \"%s\"", Tcl_GetString(o)));
    }
    *out = (int)(v < 0 ? v - 0.5 : v + 0.5);
    return TCL_OK;
}

int Canv_PixelStr(Tcl_Interp *interp, const char *s, int *out)
{
    Tcl_Obj *o = Tcl_NewStringObj(s, -1);
    int code;
    Tcl_IncrRefCount(o);
    code = Pixel(interp, o, out);
    Tcl_DecrRefCount(o);
    return code;
}

int Canv_State(Tcl_Interp *interp, const char *s, int *out, const char **name)
{
    static const char *const names[] = {"", "normal", "disabled", "hidden"};
    int i;
    TUI_UNUSED(interp);
    for (i = 0; i < 4; i++) {
        if (strncmp(names[i], s, i ? strlen(s) : 1) == 0) {
            *out = i;
            if (name) {
                *name = names[i];
            }
            return TCL_OK;
        }
    }
    return TCL_ERROR;
}

/* 同じ文字列には、常に同じポインタを返す。 */
const char *CanvTag(Canvas *c, const char *s)
{
    int isNew;
    return (const char *)Tcl_GetHashKey(&c->uids, Tcl_CreateHashEntry(&c->uids, s, &isNew));
}

/* ------------------------------------------------------------ 座標とセル */

static int Bordered(const Canvas *c)
{
    return c->bd > 0 && c->relief != RELIEF_FLAT;
}

int Canv_InsetX(const Win *w)
{
    return Bordered(CV(w)) ? canvCellW : 0;
}

int Canv_InsetY(const Win *w)
{
    return Bordered(CV(w)) ? canvCellH : 0;
}

/* ウィンドウの中の座標の単位。canvasの中は独自で、ほかは配置の単位と同じ。 */
void TuiWin_Unit(const Win *w, int *cw, int *ch)
{
    int is = w->wc == tuiCanvasClasses;
    *cw = is ? canvCellW : tuiUnitW;
    *ch = is ? canvCellH : tuiUnitH;
}

/* イベントの、ウィンドウの中での位置。マウスの位置はセルの中心とする。 */
void TuiWin_Point(const Win *w, const Ev *ev, int *x, int *y)
{
    int wx, wy, cw, ch;
    if (ev->exact == w) {
        *x = ev->exactX;
        *y = ev->exactY;
        return;
    }
    TuiWin_RootPos((Win *)w, &wx, &wy);
    TuiWin_Unit(w, &cw, &ch);
    *x = (ev->rootX - wx) * cw + cw / 2;
    *y = (ev->rootY - wy) * ch + ch / 2;
}

void TuiWin_SetPoint(Win *w, Ev *ev, int x, int y)
{
    int wx, wy, cw, ch;
    TuiWin_RootPos(w, &wx, &wy);
    TuiWin_Unit(w, &cw, &ch);
    ev->rootX = wx + (int)floor((double)x / cw);
    ev->rootY = wy + (int)floor((double)y / ch);
    ev->exact = w;
    ev->exactX = x;
    ev->exactY = y;
}

static int Resized(Tcl_Interp *interp)
{
    App *app = TuiApp_Get(interp);
    Tcl_HashEntry *e;
    Tcl_HashSearch s;
    if (!app || !app->root) {
        return TCL_OK;
    }
    for (e = Tcl_FirstHashEntry(&app->windows, &s); e; e = Tcl_NextHashEntry(&s)) {
        Win *w = (Win *)Tcl_GetHashValue(e);
        if (w->wc != tuiCanvasClasses || !w->opts || (w->flags & WF_DEAD)) {
            continue;
        }
        w->wc->measure(w);
        TuiScroll_Changed(w);
    }
    TuiApp_Relayout(app);
    return TCL_OK;
}

/* tuitk::canvascell ?幅 高さ? -- 1セルに当たるcanvasの座標 */
int TuiCanvasCell_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    int w, h;
    TUI_UNUSED(cd);
    if (objc == 1) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("%d %d", canvCellW, canvCellH));
        return TCL_OK;
    }
    if (objc != 3) {
        Tcl_WrongNumArgs(interp, 1, objv, "?width height?");
        return TCL_ERROR;
    }
    if (Tcl_GetIntFromObj(interp, objv[1], &w) != TCL_OK || Tcl_GetIntFromObj(interp, objv[2], &h) != TCL_OK) {
        return TCL_ERROR;
    }
    if (w < 1 || h < 1 || w > 10000 || h > 10000) {
        return Error(interp, Tcl_NewStringObj("cell size must be between 1 and 10000", -1));
    }
    canvCellW = w;
    canvCellH = h;
    return Resized(interp);
}

/* ------------------------------------------------------------ スクロール */

typedef struct Axis {
    int at, inc, inset, lo, hi, size, cell;
} Axis;

/*
 * 表示範囲の始まりをwantに動かしたときの、実際の位置。stepは1単位ずつ動かすときの向きで、
 * 動ける余地があるのに丸めで戻ってしまう場合に、1セルは進める。
 */
static int Origin(const Axis *a, int confine, int want, int step)
{
    int atEnd = 0, res, rest;
    if (a->inc > 0) {
        if (want >= 0) {
            want += a->inc / 2;
            want -= (want + a->inset) % a->inc;
        } else {
            want = -want + a->inc / 2;
            want = -(want - (want - a->inset) % a->inc);
        }
    }
    if (confine) {
        int before = want + a->inset - a->lo, after = a->hi - (want + a->size - a->inset), d;
        if (before < 0 && after > 0) {
            d = after > -before ? -before : after;
            if (a->inc > 0) {
                d -= d % a->inc;
            }
            want += d;
        } else if (after < 0 && before > 0) {
            d = before > -after ? -after : before;
            if (a->inc > 0) {
                d -= d % a->inc;
            }
            want -= d;
            atEnd = 1;
        }
    }
    rest = ((want % a->cell) + a->cell) % a->cell;
    res = want - rest;
    if (rest && (atEnd || rest * 2 >= a->cell)) {
        res += a->cell;    /* 終わりが隠れないようにする */
    }
    if (step && res == a->at && want != a->at) {
        res += want > a->at ? a->cell : -a->cell;
    }
    return res;
}

static Axis AxisX(const Win *w)
{
    const Canvas *c = CV(w);
    Axis a;
    a.at = c->ox;
    a.inc = c->incX;
    a.inset = Canv_InsetX(w);
    a.lo = c->r[0];
    a.hi = c->r[2];
    a.size = w->w * canvCellW;
    a.cell = canvCellW;
    return a;
}

static Axis AxisY(const Win *w)
{
    const Canvas *c = CV(w);
    Axis a;
    a.at = c->oy;
    a.inc = c->incY;
    a.inset = Canv_InsetY(w);
    a.lo = c->r[1];
    a.hi = c->r[3];
    a.size = w->h * canvCellH;
    a.cell = canvCellH;
    return a;
}

static int Limit(double v)
{
    return v > 1e9 ? 1000000000 : v < -1e9 ? -1000000000 : (int)v;
}

/* 項目や表示範囲が変わったときに呼ぶ。 */
static void Changed(Win *w)
{
    CV(w)->repick = 1;
    TuiScroll_Changed(w);
    if (CV(w)->nWindows) {
        TuiApp_Relayout(w->app);
    }
}

static void SetOrigin(Win *w, int x, int y, int step)
{
    Canvas *c = CV(w);
    Axis ax = AxisX(w), ay = AxisY(w);
    x = Origin(&ax, c->confine && c->hasRegion, x, step);
    y = Origin(&ay, c->confine && c->hasRegion, y, step);
    if (x == c->ox && y == c->oy) {
        return;
    }
    c->ox = x;
    c->oy = y;
    Changed(w);
}

static void Span(const Axis *a, int *from, int *visible, int *total)
{
    int b = a->at + a->size - a->inset - a->lo;
    *from = *visible = *total = 0;
    if (a->hi <= a->lo) {
        return;
    }
    *total = a->hi - a->lo;
    *from = a->at + a->inset - a->lo;
    if (*from < 0) {
        *from = 0;
    }
    if (b > *total) {
        b = *total;
    }
    *visible = b > *from ? b - *from : 0;
}

static int ViewCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[], int vertical)
{
    static const char *const ops[] = {"moveto", "scroll", NULL};
    static const char *const units[] = {"units", "pages", NULL};
    Canvas *c = CV(w);
    Axis a = vertical ? AxisY(w) : AxisX(w);
    int from, visible, total, op, unit, n, to, room = a.size - 2 * a.inset;
    double f;

    if (objc == 1) {
        Span(&a, &from, &visible, &total);
        if (from > total) {        /* 範囲の外まで動かしている(-confine 0) */
            Tcl_Obj *v[2];
            v[0] = v[1] = Tcl_NewDoubleObj((double)from / total);
            Tcl_SetObjResult(interp, Tcl_NewListObj(2, v));
        } else {
            Tcl_SetObjResult(interp, TuiScroll_Fractions(from, visible, total));
        }
        return TCL_OK;
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], ops, "option", 0, &op) != TCL_OK) {
        return Error(interp, Tcl_ObjPrintf("unknown option \"%s\": must be moveto or scroll", Tcl_GetString(objv[1])));
    }
    if (objc != (op ? 4 : 3)) {
        return Usage(interp, 2, objv, op ? "number units|pages" : "fraction");
    }
    if (!op) {
        if (Tcl_GetDoubleFromObj(interp, objv[2], &f) != TCL_OK) {
            return TCL_ERROR;
        }
        to = a.lo - a.inset + Limit(f * ((double)a.hi - a.lo) + 0.5);
    } else {
        if (Tcl_GetIntFromObj(interp, objv[2], &n) != TCL_OK ||
            Tcl_GetIndexFromObj(interp, objv[3], units, "argument", 0, &unit) != TCL_OK) {
            return TCL_ERROR;
        }
        if (unit) {
            to = Limit(a.at + n * .9 * room);
        } else {
            to = a.inc > 0 ? Limit(a.at + (double)n * a.inc) : Limit(a.at + n * .1 * room);
        }
    }
    SetOrigin(w, vertical ? c->ox : to, vertical ? to : c->oy, op);
    return TCL_OK;
}

static int ScanCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const ops[] = {"mark", "dragto", NULL};
    Canvas *c = CV(w);
    int op, x, y, gain = 10;
    if (objc < 4) {
        return Usage(interp, 1, objv, "mark|dragto x y ?dragGain?");
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], ops, "scan option", 0, &op) != TCL_OK) {
        return TCL_ERROR;
    }
    if (objc != 4 && objc != 4 + op) {
        return Usage(interp, 2, objv, op ? "x y ?gain?" : "x y");
    }
    if (Tcl_GetIntFromObj(interp, objv[2], &x) != TCL_OK || Tcl_GetIntFromObj(interp, objv[3], &y) != TCL_OK ||
        (objc == 5 && Tcl_GetIntFromObj(interp, objv[4], &gain) != TCL_OK)) {
        return TCL_ERROR;
    }
    if (!op) {
        c->scanX = x;
        c->scanY = y;
        c->scanOx = c->ox;
        c->scanOy = c->oy;
    } else {
        SetOrigin(w, Limit(c->scanOx - gain * ((double)x - c->scanX)), Limit(c->scanOy - gain * ((double)y - c->scanY)),
                  0);
    }
    return TCL_OK;
}

static int CanvasXY(Tcl_Interp *interp, int objc, Tcl_Obj *const objv[], int origin, const char *msg)
{
    int at;
    double grid = 0, v;
    if (objc < 2 || objc > 3) {
        return Usage(interp, 1, objv, msg);
    }
    if (Pixel(interp, objv[1], &at) != TCL_OK || (objc == 3 && Canv_Coord(interp, objv[2], &grid) != TCL_OK)) {
        return TCL_ERROR;
    }
    v = at + origin;
    if (grid > 0) {
        v = v < 0 ? -(int)(-v / grid + 0.5) * grid : (int)(v / grid + 0.5) * grid;
    }
    Tcl_SetObjResult(interp, Tcl_NewDoubleObj(v));
    return TCL_OK;
}

/* ------------------------------------------------------------ タグの検索 */

/* 式は、タグと演算子を並べたもの。先頭の文字で区別する。 */
enum { T_TAG, T_NOTTAG, T_OPEN, T_NOTOPEN, T_CLOSE, T_AND, T_OR, T_XOR };

typedef struct Token {
    int type;
    const char *tag;
} Token;

typedef struct TagExpr {
    struct TagExpr *next;
    const char *text;
    Token *t;
    int n;
} TagExpr;

typedef struct Scan {
    const char *s;
    char *buf;
    Canvas *c;
    TagExpr *e;
} Scan;

static int ExprError(Tcl_Interp *interp, const char *msg, const char *code)
{
    Tcl_SetObjResult(interp, Tcl_ObjPrintf("%s in tag search expression", msg));
    Tcl_SetErrorCode(interp, "TK", "CANVAS", "SEARCH", code, (char *)NULL);
    return TCL_ERROR;
}

static void Push(TagExpr *e, int type, const char *tag)
{
    if (e->n % 8 == 0) {
        e->t = (Token *)ckrealloc((char *)e->t, sizeof(Token) * (size_t)(e->n + 8));
    }
    e->t[e->n].type = type;
    e->t[e->n++].tag = tag;
}

static int IsBlank(int c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

static int ScanExpr(Tcl_Interp *interp, Scan *sc)
{
    int want = 1, found = 0, negate = 0;     /* wantは、次がタグであるべきこと(2なら!の直後) */
    while (*sc->s) {
        char ch = *sc->s++, *b = sc->buf;
        if (IsBlank(ch)) {
            continue;
        }
        if (!want) {
            switch (ch) {
            case '&':
            case '|':
                if (*sc->s != ch) {
                    return ExprError(interp, ch == '&' ? "singleton '&'" : "singleton '|'", "INCOMPLETE_OP");
                }
                sc->s++;
                Push(sc->e, ch == '&' ? T_AND : T_OR, NULL);
                want = 1;
                continue;
            case '^':
                Push(sc->e, T_XOR, NULL);
                want = 1;
                continue;
            case ')':
                Push(sc->e, T_CLOSE, NULL);
                return TCL_OK;
            default:
                return ExprError(interp, "invalid boolean operator", "BAD_OP");
            }
        }
        switch (ch) {
        case '!':
            if (want > 1) {
                return ExprError(interp, "too many '!'", "COMPLEXITY");
            }
            want++;
            negate = 1;
            continue;
        case '(':
            Push(sc->e, negate ? T_NOTOPEN : T_OPEN, NULL);
            if (ScanExpr(interp, sc) != TCL_OK) {
                return TCL_ERROR;
            }
            break;
        case '&':
        case '|':
        case '^':
        case ')':
            return ExprError(interp, "unexpected operator", "UNEXPECTED");
        case '"':
            while (*sc->s && *sc->s != '"') {
                if (*sc->s == '\\' && sc->s[1]) {
                    sc->s++;
                }
                *b++ = *sc->s++;
            }
            if (!*sc->s) {
                return ExprError(interp, "missing endquote", "ENDQUOTE");
            }
            sc->s++;
            if (b == sc->buf) {
                return ExprError(interp, "null quoted tag string", "EMPTY");
            }
            *b = '\0';
            Push(sc->e, negate ? T_NOTTAG : T_TAG, CanvTag(sc->c, sc->buf));
            break;
        default:
            *b++ = ch;
            while (*sc->s && !strchr("!&|^()\"", *sc->s)) {
                *b++ = *sc->s++;
            }
            while (IsBlank(b[-1])) {
                b--;
            }
            *b = '\0';
            Push(sc->e, negate ? T_NOTTAG : T_TAG, CanvTag(sc->c, sc->buf));
            break;
        }
        negate = 0;
        want = 0;
        found = 1;
    }
    if (found && !want) {
        return TCL_OK;
    }
    return ExprError(interp, "missing tag", "NO_TAG");
}

/* &&と||の優先順位は同じ。値が決まったら、その括弧の終わりまで読み飛ばす(Tkと同じ)。 */
static int Eval(const TagExpr *e, int *at, const Item *it)
{
    int want = 1, negate = 0, res = 0;
    while (*at < e->n) {
        const Token *t = &e->t[(*at)++];
        if (want) {
            if (t->type == T_NOTTAG || t->type == T_NOTOPEN) {
                negate = !negate;
            }
            res = t->type == T_TAG || t->type == T_NOTTAG ? CanvItem_HasTag(it, t->tag) : Eval(e, at, it);
            if (negate) {
                res = !res;
            }
            negate = 0;
            want = 0;
        } else {
            if ((t->type == T_AND && !res) || (t->type == T_OR && res)) {
                int depth = 0;
                while (*at < e->n && depth >= 0) {
                    int type = e->t[(*at)++].type;
                    if (type == T_OPEN || type == T_NOTOPEN) {
                        depth++;
                    }
                    if (type == T_CLOSE) {
                        depth--;
                    }
                }
                return res;
            }
            if (t->type == T_XOR) {
                negate = res;
            } else if (t->type == T_CLOSE) {
                return res;
            }
            want = 1;
        }
    }
    return res;
}

static int Matches(const TagExpr *e, const Item *it)
{
    int at = 0;
    return Eval(e, &at, it);
}

static void FreeExpr(TagExpr *e)
{
    if (e->t) {
        ckfree((char *)e->t);
    }
    ckfree((char *)e);
}

static TagExpr *ParseExpr(Tcl_Interp *interp, Canvas *c, const char *s)
{
    TagExpr *e = (TagExpr *)ckalloc(sizeof *e);
    Scan sc;
    int code;
    memset(e, 0, sizeof *e);
    e->text = CanvTag(c, s);
    sc.s = s;
    sc.c = c;
    sc.e = e;
    sc.buf = ckalloc((unsigned)strlen(s) + 1);
    code = ScanExpr(interp, &sc);
    ckfree(sc.buf);
    if (code == TCL_OK) {
        return e;
    }
    FreeExpr(e);
    return NULL;
}

static int LooksLikeExpr(const char *s)
{
    for (; *s; s++) {
        if (*s == '"') {
            for (s++; *s && *s != '"'; s++) {
                if (*s == '\\' && s[1]) {
                    s++;
                }
            }
            if (!*s) {
                return 0;
            }
        } else if ((*s == '&' && s[1] == '&') || (*s == '|' && s[1] == '|') || *s == '^' || *s == '!') {
            return 1;
        }
    }
    return 0;
}

static int ParseId(const char *s, int *id)
{
    char *end;
    if (!isdigit((unsigned char)*s)) {
        return 0;
    }
    *id = (int)strtoul(s, &end, 0);
    return !*end;
}

static Item *ById(Canvas *c, int id)
{
    Tcl_HashEntry *e = Tcl_FindHashEntry(&c->ids, (char *)(size_t)id);
    return e ? (Item *)Tcl_GetHashValue(e) : NULL;
}

typedef struct Found {
    Item **v;
    int n;
} Found;

static void FreeFound(Found *f)
{
    if (f->v) {
        ckfree((char *)f->v);
    }
    f->v = NULL;
    f->n = 0;
}

static void AddFound(Found *f, Item *it)
{
    if ((f->n & (f->n - 1)) == 0) {
        f->v = (Item **)ckrealloc((char *)f->v, sizeof(Item *) * (size_t)(f->n ? 2 * f->n : 1));
    }
    f->v[f->n++] = it;
}

/* 番号、タグ、タグの式に合う項目を、後ろから順に集める。 */
static int Find(Tcl_Interp *interp, Canvas *c, Tcl_Obj *o, Found *f)
{
    const char *s = Tcl_GetString(o), *tag;
    TagExpr *e = NULL;
    Item *it;
    int id;
    f->v = NULL;
    f->n = 0;
    if (!*s) {
        return TCL_OK;
    }
    if (ParseId(s, &id)) {
        if ((it = ById(c, id)) != NULL) {
            AddFound(f, it);
        }
        return TCL_OK;
    }
    if (LooksLikeExpr(s) && !(e = ParseExpr(interp, c, s))) {
        return TCL_ERROR;
    }
    tag = e || strcmp(s, "all") == 0 ? NULL : CanvTag(c, s);
    for (it = c->first; it; it = it->next) {
        if (e ? Matches(e, it) : !tag || CanvItem_HasTag(it, tag)) {
            AddFound(f, it);
        }
    }
    if (e) {
        FreeExpr(e);
    }
    return TCL_OK;
}

static int FindFirst(Tcl_Interp *interp, Canvas *c, Tcl_Obj *o, Item **out)
{
    Found f;
    if (Find(interp, c, o, &f) != TCL_OK) {
        return TCL_ERROR;
    }
    *out = f.n ? f.v[0] : NULL;
    FreeFound(&f);
    return TCL_OK;
}

/* 見つけた項目を結果に加えるか、タグを付ける(addtag)。 */
static void Report(Tcl_Obj *res, Item *it, const char *tag)
{
    if (tag) {
        CanvItem_AddTag(it, tag);
    } else {
        Tcl_ListObjAppendElement(NULL, res, Tcl_NewIntObj(it->id));
    }
}

static double Distance(Item *it, const double p[2], double halo)
{
    double d = CanvItem_ToPoint(it, p) - halo;
    return d < 0 ? 0 : d;
}

static int Apart(const Item *it, int x1, int y1, int x2, int y2)
{
    return it->x1 >= x2 || it->x2 <= x1 || it->y1 >= y2 || it->y2 <= y1;
}

static int Closest(Tcl_Interp *interp, Canvas *c, int objc, Tcl_Obj *const objv[], const char *tag, Tcl_Obj *res)
{
    Item *start = c->first, *it, *best, *named;
    double p[2], halo = 0, dist;
    if (objc < 3 || objc > 5) {
        return Usage(interp, 1, objv, "x y ?halo? ?start?");
    }
    if (Canv_Coord(interp, objv[1], &p[0]) != TCL_OK || Canv_Coord(interp, objv[2], &p[1]) != TCL_OK) {
        return TCL_ERROR;
    }
    if (objc > 3) {
        if (Canv_Coord(interp, objv[3], &halo) != TCL_OK) {
            return TCL_ERROR;
        }
        if (halo < 0.0) {
            return Error(interp, Tcl_ObjPrintf("can't have negative halo value \"%f\"", halo));
        }
    }
    if (objc == 5) {
        if (FindFirst(interp, c, objv[4], &named) != TCL_OK) {
            return TCL_ERROR;
        }
        if (named) {
            start = named;
        }
    }
    for (it = start; it && CanvItem_State(it) == STATE_HIDDEN; it = it->next) {
    }
    if (!it) {
        return TCL_OK;
    }
    /* 起点から1周し、同じ距離なら後で見つかった方を選ぶ。 */
    start = best = it;
    dist = Distance(it, p, halo);
    while ((it = it->next ? it->next : c->first) != start) {
        double d, reach = dist + halo + 1;
        if (CanvItem_State(it) == STATE_HIDDEN) {
            continue;
        }
        if (reach < 1e9 &&
            Apart(it, (int)(p[0] - reach), (int)(p[1] - reach), (int)(p[0] + reach), (int)(p[1] + reach))) {
            continue;
        }
        d = Distance(it, p, halo);
        if (d <= dist) {
            dist = d;
            best = it;
        }
    }
    Report(res, best, tag);
    return TCL_OK;
}

static int InArea(Tcl_Interp *interp, Canvas *c, Tcl_Obj *const objv[], int enclosed, const char *tag, Tcl_Obj *res)
{
    double r[4], t;
    int i;
    Item *it;
    for (i = 0; i < 4; i++) {
        if (Canv_Coord(interp, objv[i], &r[i]) != TCL_OK) {
            return TCL_ERROR;
        }
    }
    for (i = 0; i < 2; i++) {
        if (r[i] > r[i + 2]) {
            t = r[i];
            r[i] = r[i + 2];
            r[i + 2] = t;
        }
    }
    for (it = c->first; it; it = it->next) {
        if (CanvItem_State(it) == STATE_HIDDEN) {
            continue;
        }
        if (Apart(it, (int)(r[0] - 1.0), (int)(r[1] - 1.0), (int)(r[2] + 1.0), (int)(r[3] + 1.0))) {
            continue;
        }
        if (CanvItem_ToArea(it, r) >= enclosed) {
            Report(res, it, tag);
        }
    }
    return TCL_OK;
}

/* find と addtag。objv[0]が検索の種類。 */
static int Search(Tcl_Interp *interp, Canvas *c, int objc, Tcl_Obj *const objv[], const char *tag)
{
    static const char *const ops[] = {"above", "all", "below", "closest", "enclosed", "overlapping", "withtag", NULL};

    enum { ABOVE, ALL, BELOW, CLOSEST, ENCLOSED, OVERLAPPING, WITHTAG };

    Tcl_Obj *res;
    Found f;
    Item *it;
    int op, i, code = TCL_OK;

    if (Tcl_GetIndexFromObj(interp, objv[0], ops, "search command", 0, &op) != TCL_OK) {
        return TCL_ERROR;
    }
    if ((op == ABOVE || op == BELOW || op == WITHTAG) && objc != 2) {
        return Usage(interp, 1, objv, "tagOrId");
    }
    if (op == ALL && objc != 1) {
        return Usage(interp, 1, objv, NULL);
    }
    if ((op == ENCLOSED || op == OVERLAPPING) && objc != 5) {
        return Usage(interp, 1, objv, "x1 y1 x2 y2");
    }
    res = Tcl_NewListObj(0, NULL);
    Tcl_IncrRefCount(res);
    switch (op) {
    case ALL:
        for (it = c->first; it; it = it->next) {
            Report(res, it, tag);
        }
        break;
    case CLOSEST:
        code = Closest(interp, c, objc, objv, tag, res);
        break;
    case ENCLOSED:
    case OVERLAPPING:
        code = InArea(interp, c, objv + 1, op == ENCLOSED, tag, res);
        break;
    default:
        if ((code = Find(interp, c, objv[1], &f)) != TCL_OK) {
            break;
        }
        if (op == WITHTAG) {
            for (i = 0; i < f.n; i++) {
                Report(res, f.v[i], tag);
            }
        } else if (f.n && (it = op == ABOVE ? f.v[f.n - 1]->next : f.v[0]->prev) != NULL) {
            Report(res, it, tag);
        }
        FreeFound(&f);
        break;
    }
    if (code == TCL_OK) {
        Tcl_SetObjResult(interp, res);
    }
    Tcl_DecrRefCount(res);
    return code;
}

/* -------------------------------------------------------------- 項目の並び */

static void Unlink(Canvas *c, Item *it)
{
    *(it->prev ? &it->prev->next : &c->first) = it->next;
    *(it->next ? &it->next->prev : &c->last) = it->prev;
}

/* prevのすぐ手前(prevがNULLなら最背面)に入れる。 */
static void LinkAfter(Canvas *c, Item *it, Item *prev)
{
    it->prev = prev;
    it->next = prev ? prev->next : c->first;
    *(prev ? &prev->next : &c->first) = it;
    *(it->next ? &it->next->prev : &c->last) = it;
}

static int Restack(Tcl_Interp *interp, Win *w, Tcl_Obj *what, Item *prev)
{
    Canvas *c = CV(w);
    Found f;
    int i;
    if (Find(interp, c, what, &f) != TCL_OK) {
        return TCL_ERROR;
    }
    for (i = 0; i < f.n; i++) {
        if (f.v[i] == prev) {
            prev = prev->prev;     /* 基準も動くなら、その後ろを基準にする */
        }
        Unlink(c, f.v[i]);
    }
    for (i = 0; i < f.n; i++) {
        LinkAfter(c, f.v[i], prev);
        prev = f.v[i];
    }
    if (f.n) {
        Changed(w);
    }
    FreeFound(&f);
    return TCL_OK;
}

static void Part(char buf[32], const Item *it)
{
    sprintf(buf, "\002%d", it->id);
}

static void DeleteItem(Win *w, Item *it)
{
    Canvas *c = CV(w);
    char part[32];
    Part(part, it);
    TuiBind_DeletePart(w, part);
    Tcl_DeleteHashEntry(Tcl_FindHashEntry(&c->ids, (char *)(size_t)it->id));
    Unlink(c, it);
    if (c->current == it) {
        c->current = NULL;
    }
    if (c->newCurrent == it) {
        c->newCurrent = NULL;
    }
    if (c->focusItem == it) {
        c->focusItem = NULL;
    }
    if (c->selItem == it) {
        c->selItem = NULL;
    }
    if (c->anchorItem == it) {
        c->anchorItem = NULL;
    }
    CanvItem_Free(it);
}

static int CreateCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    Canvas *c = CV(w);
    const char *s;
    int i, kind = -1, isNew;
    Item *it;
    if (objc < 2) {
        return Usage(interp, 1, objv, "type coords ?arg ...?");
    }
    s = Tcl_GetString(objv[1]);
    for (i = 0; i < K_COUNT; i++) {
        if (strncmp(canvTypes[i].name, s, strlen(s)) == 0) {
            kind = kind == -1 ? i : -2;
        }
    }
    if (kind < 0) {
        return Error(interp, Tcl_ObjPrintf("unknown or ambiguous item type \"%s\"", s));
    }
    if (objc < 3) {
        return Usage(interp, 2, objv, "coords ?arg ...?");
    }
    it = CanvItem_New(interp, c, kind, c->nextId++, objc - 2, objv + 2);
    if (!it) {
        return TCL_ERROR;
    }
    LinkAfter(c, it, c->last);
    Tcl_SetHashValue(Tcl_CreateHashEntry(&c->ids, (char *)(size_t)it->id, &isNew), it);
    Changed(w);
    Tcl_SetObjResult(interp, Tcl_NewIntObj(it->id));
    return TCL_OK;
}

/* -------------------------------------------------------------- イベント */

/* 項目に付いた束縛を、all、タグ、項目自身、タグの式の順に実行する。 */
static void FireItem(Win *w, Ev *ev, Item *it)
{
    Canvas *c = CV(w);
    Tcl_Obj *l;
    TagExpr *e;
    char part[32];
    int i;
    if (!it) {
        return;
    }
    Part(part, it);
    l = Tcl_NewListObj(0, NULL);
    Tcl_IncrRefCount(l);
    Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj("all", -1));
    for (i = 0; i < it->nTags; i++) {
        Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj(it->tags[i], -1));
    }
    Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj(part, -1));
    for (e = c->exprs; e; e = e->next) {
        if (Matches(e, it)) {
            Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj(e->text, -1));
        }
    }
    TuiBind_FireParts(w, ev, l, NULL);
    Tcl_DecrRefCount(l);
}

/* 細いか小さくて、1セルの中を正確には指せない項目。 */
static int IsFine(const Item *it)
{
    if (it->kind == K_LINE) {
        return 1;
    }
    if (it->kind == K_TEXT || it->kind == K_IMAGE || it->kind == K_BITMAP || it->kind == K_WINDOW) {
        return 0;
    }
    return CanvItem_Fill(it) == CANV_NONE || (it->x2 - it->x1 <= canvCellW + 2 && it->y2 - it->y1 <= canvCellH + 2);
}

/* 位置pにある、最も手前の項目。cellなら、細い項目はポインタのあるセルに重なっていればよい。 */
static Item *Under(Canvas *c, const double p[2], int cell)
{
    double near = c->closeenough, r[4];
    Item *it;
    r[0] = p[0] - canvCellW / 2.0;
    r[1] = p[1] - canvCellH / 2.0;
    r[2] = p[0] + canvCellW / 2.0;
    r[3] = p[1] + canvCellH / 2.0;
    for (it = c->last; it; it = it->prev) {
        int state = CanvItem_State(it);
        if (state == STATE_HIDDEN || state == STATE_DISABLED) {
            continue;
        }
        if (it->x1 <= (int)(p[0] + near) && it->x2 >= (int)(p[0] - near) && it->y1 <= (int)(p[1] + near) &&
            it->y2 >= (int)(p[1] - near) && CanvItem_ToPoint(it, p) <= near) {
            return it;
        }
        if (cell && IsFine(it) && !Apart(it, (int)floor(r[0]), (int)floor(r[1]), (int)ceil(r[2]), (int)ceil(r[3])) &&
            CanvItem_ToArea(it, r) >= 0) {
            return it;
        }
    }
    return NULL;
}

#define ALL_BUTTONS                                                                                                    \
    (TUI_BUTTON_MASK(1) | TUI_BUTTON_MASK(2) | TUI_BUTTON_MASK(3) | TUI_BUTTON_MASK(4) | TUI_BUTTON_MASK(5))

static void Cross(Win *w, EvType type, Item *it)
{
    Ev ev = CV(w)->pick;
    ev.type = type;
    FireItem(w, &ev, it);
}

/* ポインタの下の項目を調べ直し、変わっていれば<Leave>と<Enter>を届ける。 */
static void PickCurrent(Win *w, const Ev *ev, unsigned state)
{
    Canvas *c = CV(w);
    Item *prev;
    double p[2];
    int x, y, down = (state & ALL_BUTTONS) != 0;

    if (ev) {
        c->pick = *ev;
        c->pick.data = NULL;
        if (ev->type == EV_MOTION || ev->type == EV_BUTTONREL) {
            c->pick.type = EV_ENTER;
        }
    }
    if (c->picking) {
        return;
    }
    c->newCurrent = NULL;
    if (c->pick.type != EV_LEAVE && c->pick.type != EV_NONE) {
        TuiWin_Point(w, &c->pick, &x, &y);
        p[0] = x + c->ox;
        p[1] = y + c->oy;
        c->newCurrent = Under(c, p, c->pick.exact != w);
    }
    if (c->newCurrent == c->current && !c->leftGrabbed) {
        return;
    }
    if (!down) {
        c->leftGrabbed = 0;
    }
    if (c->newCurrent != c->current && c->current && !c->leftGrabbed) {
        prev = c->current;
        c->picking = 1;
        Cross(w, EV_LEAVE, prev);
        if (w->flags & WF_DEAD) {
            return;
        }
        c->picking = 0;
        if (prev == c->current && !down) {
            CanvItem_DropTag(prev, CanvTag(c, "current"));
        }
    }
    /* ボタンを押している間は、押したときの項目を保つ。 */
    if (c->newCurrent != c->current && down) {
        c->leftGrabbed = 1;
        return;
    }
    prev = c->current;
    c->leftGrabbed = 0;
    c->current = c->newCurrent;
    if (prev != c->current) {
        if (prev) {
            CanvItem_Bbox(prev);
        }
        if (c->current) {
            CanvItem_Bbox(c->current);
        }
        TuiApp_Redraw(w->app);
    }
    if (c->current) {
        CanvItem_AddTag(c->current, CanvTag(c, "current"));
        Cross(w, EV_ENTER, c->current);
    }
}

static void Event(Win *w, Ev *ev)
{
    Canvas *c = CV(w);
    switch (ev->type) {
    case EV_BUTTON:
        PickCurrent(w, ev, ev->state);
        break;
    case EV_BUTTONREL:
        FireItem(w, ev, c->current);
        if (!(w->flags & WF_DEAD)) {
            PickCurrent(w, ev, ev->state & ~TUI_BUTTON_MASK(ev->button));
        }
        return;
    case EV_MOTION:
        PickCurrent(w, ev, ev->state);
        break;
    case EV_ENTER:
    case EV_LEAVE:
        PickCurrent(w, ev, ev->state);
        return;
    case EV_KEY:
    case EV_KEYREL:
        FireItem(w, ev, c->focusItem);
        return;
    case EV_VIRTUAL:
        break;
    default:
        return;
    }
    if (!(w->flags & WF_DEAD)) {
        FireItem(w, ev, c->current);
    }
}

static int BindCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    Canvas *c = CV(w);
    const char *s;
    char part[32];
    TagExpr *e = NULL, *q;
    Item *it;
    EvType type;
    int id, code;

    if (objc < 2 || objc > 4) {
        return Usage(interp, 1, objv, "tagOrId ?sequence? ?command?");
    }
    s = Tcl_GetString(objv[1]);
    if (ParseId(s, &id)) {
        if (!(it = ById(c, id))) {
            return Error(interp, Tcl_ObjPrintf("item \"%s\" doesn't exist", s));
        }
        Part(part, it);
        s = part;
    } else if (LooksLikeExpr(s) && !(e = ParseExpr(interp, c, s))) {
        return TCL_ERROR;
    }
    if (objc == 4 && *Tcl_GetString(objv[3])) {
        code = TuiBind_EventType(interp, Tcl_GetString(objv[2]), &type);
        if (code == TCL_OK && type != EV_KEY && type != EV_KEYREL && type != EV_BUTTON && type != EV_BUTTONREL &&
            type != EV_MOTION && type != EV_ENTER && type != EV_LEAVE && type != EV_VIRTUAL) {
            code = Error(interp, Tcl_NewStringObj("requested illegal events; only key, button, motion, enter, leave, "
                                                  "and virtual events may be used",
                                                  -1));
        }
        if (code != TCL_OK) {
            if (e) {
                FreeExpr(e);
            }
            return code;
        }
    }
    code = TuiBind_PartCmd(interp, w, s, objc - 2, objv + 2);
    if (e) {
        for (q = c->exprs; q && q->text != e->text; q = q->next) {
        }
        if (!q && objc == 4) {
            TagExpr **end = &c->exprs;
            while (*end) {
                end = &(*end)->next;
            }
            *end = e;
        } else {
            FreeExpr(e);
        }
    }
    return code;
}

/* ------------------------------------------------------------ 文字の編集 */

static void SelectTo(Canvas *c, Item *it, int index)
{
    c->selItem = it;
    if (c->anchorItem != it) {
        c->anchorItem = it;
        c->selAnchor = index;
    }
    if (c->selAnchor <= index) {
        c->selFirst = c->selAnchor;
        c->selLast = index;
    } else {
        c->selFirst = index;
        c->selLast = c->selAnchor - 1;
    }
}

static int SelectCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const ops[] = {"adjust", "clear", "from", "item", "to", NULL};

    enum { ADJUST, CLEAR, FROM, ITEM, TO };

    Canvas *c = CV(w);
    Item *it = NULL;
    int op, i, index = 0;

    if (objc < 2) {
        return Usage(interp, 1, objv, "option ?tagOrId? ?arg?");
    }
    if (objc >= 3) {
        Found f;
        if (Find(interp, c, objv[2], &f) != TCL_OK) {
            return TCL_ERROR;
        }
        for (i = 0; i < f.n && !it; i++) {
            if (f.v[i]->kind == K_TEXT) {
                it = f.v[i];
            }
        }
        FreeFound(&f);
        if (!it) {
            return Error(interp,
                         Tcl_ObjPrintf("can't find an indexable and selectable item \"%s\"", Tcl_GetString(objv[2])));
        }
        if (objc == 4 && CanvItem_Index(interp, it, objv[3], &index) != TCL_OK) {
            return TCL_ERROR;
        }
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], ops, "select option", 0, &op) != TCL_OK) {
        return TCL_ERROR;
    }
    if ((op == CLEAR || op == ITEM) && objc != 2) {
        return Usage(interp, 2, objv, NULL);
    }
    if (op != CLEAR && op != ITEM && objc != 4) {
        return Usage(interp, op == TO ? 1 : 2, objv, "tagOrId index");
    }
    switch (op) {
    case ADJUST:
        if (c->selItem == it) {
            c->selAnchor = index < (c->selFirst + c->selLast) / 2 ? c->selLast + 1 : c->selFirst;
        }
        SelectTo(c, it, index);
        break;
    case CLEAR:
        c->selItem = NULL;
        break;
    case FROM:
        c->anchorItem = it;
        c->selAnchor = index;
        break;
    case ITEM:
        if (c->selItem) {
            Tcl_SetObjResult(interp, Tcl_NewIntObj(c->selItem->id));
        }
        break;
    case TO:
        SelectTo(c, it, index);
        break;
    }
    TuiApp_Redraw(w->app);
    return TCL_OK;
}

/* insert、dchars、rchars、imove。lastとtextは無ければNULL。 */
static int EditCmd(Tcl_Interp *interp, Win *w, Tcl_Obj *what, Tcl_Obj *first, Tcl_Obj *last, Tcl_Obj *text,
                   int pointsOnly)
{
    Canvas *c = CV(w);
    Found f;
    int i, a, b = 0, code = TCL_OK;
    if (Find(interp, c, what, &f) != TCL_OK) {
        return TCL_ERROR;
    }
    for (i = 0; i < f.n && code == TCL_OK; i++) {
        Item *it = f.v[i];
        if (!CanvItem_HasIndex(it) || (pointsOnly && it->kind == K_TEXT)) {
            continue;
        }
        if ((code = CanvItem_Index(interp, it, first, &a)) != TCL_OK) {
            break;
        }
        if (last && (code = CanvItem_Index(interp, it, last, &b)) != TCL_OK) {
            break;
        }
        if (last) {
            CanvItem_Delete(it, a, b);
        }
        if (text) {
            CanvItem_Insert(it, a, text);
        }
    }
    if (f.n) {
        Changed(w);
    }
    FreeFound(&f);
    return code;
}

static int ICursor(Tcl_Interp *interp, Win *w, Tcl_Obj *what, Tcl_Obj *index)
{
    Found f;
    int i, at, code;
    if (Find(interp, CV(w), what, &f) != TCL_OK) {
        return TCL_ERROR;
    }
    for (i = 0, code = TCL_OK; i < f.n && code == TCL_OK; i++) {
        if (f.v[i]->kind != K_TEXT) {
            break;
        }
        if ((code = CanvItem_Index(interp, f.v[i], index, &at)) == TCL_OK) {
            f.v[i]->u.text.insert = at;
        }
    }
    FreeFound(&f);
    TuiApp_Redraw(w->app);
    return code;
}

/* -------------------------------------------------------------- コマンド */

static int Number(Tcl_Interp *interp, Tcl_Obj *o, double *out, int *blank)
{
    if ((*blank = !*Tcl_GetString(o)) != 0) {
        return TCL_OK;
    }
    return Canv_Coord(interp, o, out);
}

static int BboxCmd(Tcl_Interp *interp, Canvas *c, int objc, Tcl_Obj *const objv[])
{
    int i, k, any = 0, b[4] = {0, 0, 0, 0};
    for (i = 1; i < objc; i++) {
        Found f;
        if (Find(interp, c, objv[i], &f) != TCL_OK) {
            return TCL_ERROR;
        }
        for (k = 0; k < f.n; k++) {
            const Item *it = f.v[k];
            if (it->x1 >= it->x2 || it->y1 >= it->y2) {
                continue;
            }
            if (!any || it->x1 < b[0]) {
                b[0] = it->x1;
            }
            if (!any || it->y1 < b[1]) {
                b[1] = it->y1;
            }
            if (!any || it->x2 > b[2]) {
                b[2] = it->x2;
            }
            if (!any || it->y2 > b[3]) {
                b[3] = it->y2;
            }
            any = 1;
        }
        FreeFound(&f);
    }
    if (any) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("%d %d %d %d", b[0], b[1], b[2], b[3]));
    }
    return TCL_OK;
}

/* 中のウィンドウの要求サイズが変わっているかもしれないので、bboxを求め直す。 */
static void RefreshWindows(Canvas *c)
{
    Item *it;
    if (!c->nWindows) {
        return;
    }
    for (it = c->first; it; it = it->next) {
        if (it->kind == K_WINDOW) {
            CanvItem_Bbox(it);
        }
    }
}

static int Command(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    enum {
        ADDTAG,
        BBOX,
        BIND,
        CANVASX,
        CANVASY,
        CGET,
        CONFIGURE,
        COORDS,
        CREATE,
        DCHARS,
        DELETE,
        DTAG,
        FIND,
        FOCUS,
        GETTAGS,
        ICURSOR,
        IMOVE,
        INDEX,
        INSERT,
        ITEMCGET,
        ITEMCONFIGURE,
        LOWER,
        MOVE,
        MOVETO,
        POSTSCRIPT,
        RAISE,
        RCHARS,
        SCALE,
        SCAN,
        SELECT,
        TYPE,
        XVIEW,
        YVIEW
    };

    static const struct {
        const char *name;
        int min, max;
        const char *usage;
    } subs[] = {{"addtag", 3, 0, "tag searchCommand ?arg ...?"},
                {"bbox", 2, 0, "tagOrId ?tagOrId ...?"},
                {"bind", 0, 0, NULL},
                {"canvasx", 0, 0, NULL},
                {"canvasy", 0, 0, NULL},
                {"cget", 0, 0, NULL},
                {"configure", 0, 0, NULL},
                {"coords", 2, 0, "tagOrId ?x y x y ...?"},
                {"create", 0, 0, NULL},
                {"dchars", 3, 4, "tagOrId first ?last?"},
                {"delete", 0, 0, NULL},
                {"dtag", 2, 3, "tagOrId ?tagToDelete?"},
                {"find", 2, 0, "searchCommand ?arg ...?"},
                {"focus", 1, 2, "?tagOrId?"},
                {"gettags", 2, 2, "tagOrId"},
                {"icursor", 3, 3, "tagOrId index"},
                {"imove", 5, 5, "tagOrId index x y"},
                {"index", 3, 3, "tagOrId string"},
                {"insert", 4, 4, "tagOrId beforeThis string"},
                {"itemcget", 3, 3, "tagOrId option"},
                {"itemconfigure", 2, 0, "tagOrId ?-option value ...?"},
                {"lower", 2, 3, "tagOrId ?belowThis?"},
                {"move", 4, 4, "tagOrId xAmount yAmount"},
                {"moveto", 4, 4, "tagOrId x y"},
                {"postscript", 0, 0, NULL},
                {"raise", 2, 3, "tagOrId ?aboveThis?"},
                {"rchars", 5, 5, "tagOrId first last string"},
                {"scale", 6, 6, "tagOrId xOrigin yOrigin xScale yScale"},
                {"scan", 0, 0, NULL},
                {"select", 0, 0, NULL},
                {"type", 2, 2, "tag"},
                {"xview", 0, 0, NULL},
                {"yview", 0, 0, NULL},
                {NULL, 0, 0, NULL}};

    Canvas *c = CV(w);
    Found f;
    Item *it = NULL;
    double a = 0, b = 0, sx, sy;
    int op, i, changed = 0, noX = 0, noY = 0, code = TCL_OK;

    if (Tcl_GetIndexFromObjStruct(interp, objv[0], subs, sizeof subs[0], "option", 0, &op) != TCL_OK) {
        return TCL_ERROR;
    }
    if (objc < subs[op].min || (subs[op].max && objc > subs[op].max)) {
        return Usage(interp, 1, objv, subs[op].usage);
    }
    RefreshWindows(c);
    switch (op) {
    case ADDTAG:
        return Search(interp, c, objc - 2, objv + 2, CanvTag(c, Tcl_GetString(objv[1])));
    case BBOX:
        return BboxCmd(interp, c, objc, objv);
    case BIND:
        return BindCmd(interp, w, objc, objv);
    case CANVASX:
        return CanvasXY(interp, objc, objv, c->ox, "screenx ?gridspacing?");
    case CANVASY:
        return CanvasXY(interp, objc, objv, c->oy, "screeny ?gridspacing?");
    case CREATE:
        return CreateCmd(interp, w, objc, objv);
    case FIND:
        return Search(interp, c, objc - 1, objv + 1, NULL);
    case SCAN:
        return ScanCmd(interp, w, objc, objv);
    case SELECT:
        return SelectCmd(interp, w, objc, objv);
    case XVIEW:
        return ViewCmd(interp, w, objc, objv, 0);
    case YVIEW:
        return ViewCmd(interp, w, objc, objv, 1);
    case DCHARS:
        return EditCmd(interp, w, objv[1], objv[2], objv[objc - 1], NULL, 0);
    case RCHARS:
        return EditCmd(interp, w, objv[1], objv[2], objv[3], objv[4], 0);
    case INSERT:
        return EditCmd(interp, w, objv[1], objv[2], NULL, objv[3], 0);
    case ICURSOR:
        return ICursor(interp, w, objv[1], objv[2]);
    case IMOVE: {
        Tcl_Obj *l;
        if (Canv_Coord(interp, objv[3], &a) != TCL_OK || Canv_Coord(interp, objv[4], &b) != TCL_OK) {
            return TCL_ERROR;
        }
        l = Tcl_NewListObj(2, objv + 3);
        Tcl_IncrRefCount(l);
        code = EditCmd(interp, w, objv[1], objv[2], objv[2], l, 1);
        Tcl_DecrRefCount(l);
        return code;
    }
    case POSTSCRIPT:
        return Error(interp, Tcl_NewStringObj("canvas postscript is not supported by tuitk", -1));
    case DELETE:
        for (i = 1; i < objc; i++) {
            int k;
            if (Find(interp, c, objv[i], &f) != TCL_OK) {
                return TCL_ERROR;
            }
            for (k = 0; k < f.n; k++) {
                DeleteItem(w, f.v[k]);
            }
            if (f.n) {
                Changed(w);
            }
            FreeFound(&f);
        }
        return TCL_OK;
    case FOCUS:
        if (objc == 1) {
            if (c->focusItem) {
                Tcl_SetObjResult(interp, Tcl_NewIntObj(c->focusItem->id));
            }
            return TCL_OK;
        }
        if (Find(interp, c, objv[1], &f) != TCL_OK) {
            return TCL_ERROR;
        }
        for (i = 0; i < f.n && !it; i++) {
            if (f.v[i]->kind == K_TEXT) {
                it = f.v[i];
            }
        }
        FreeFound(&f);
        if (it || !*Tcl_GetString(objv[1])) {
            c->focusItem = it;
        }
        TuiApp_Redraw(w->app);
        return TCL_OK;
    case LOWER:
    case RAISE:
        if (objc == 2) {
            return Restack(interp, w, objv[1], op == RAISE ? c->last : NULL);
        }
        if (Find(interp, c, objv[2], &f) != TCL_OK) {
            return TCL_ERROR;
        }
        if (f.n) {
            it = op == RAISE ? f.v[f.n - 1] : f.v[0];
        }
        FreeFound(&f);
        if (!it) {
            return Error(interp, Tcl_ObjPrintf("tagOrId \"%s\" doesn't match any items", Tcl_GetString(objv[2])));
        }
        return Restack(interp, w, objv[1], op == RAISE ? it : it->prev);
    case COORDS:
    case GETTAGS:
    case ITEMCGET:
    case TYPE:
        if (FindFirst(interp, c, objv[1], &it) != TCL_OK) {
            return TCL_ERROR;
        }
        if (!it) {
            return TCL_OK;
        }
        if (op == ITEMCGET) {
            return CanvItem_Cget(interp, it, objv[2]);
        }
        if (op == TYPE) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj(canvTypes[it->kind].name, -1));
            return TCL_OK;
        }
        if (op == GETTAGS) {
            Tcl_Obj *l = Tcl_NewListObj(0, NULL);
            for (i = 0; i < it->nTags; i++) {
                Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj(it->tags[i], -1));
            }
            Tcl_SetObjResult(interp, l);
            return TCL_OK;
        }
        code = CanvItem_Coords(interp, it, objc - 2, objv + 2);
        if (objc > 2) {
            Changed(w);
        }
        return code;
    case INDEX:
        if (Find(interp, c, objv[1], &f) != TCL_OK) {
            return TCL_ERROR;
        }
        for (i = 0; i < f.n && !it; i++) {
            if (CanvItem_HasIndex(f.v[i])) {
                it = f.v[i];
            }
        }
        FreeFound(&f);
        if (!it) {
            return Error(interp, Tcl_ObjPrintf("can't find an indexable item \"%s\"", Tcl_GetString(objv[1])));
        }
        if (CanvItem_Index(interp, it, objv[2], &i) != TCL_OK) {
            return TCL_ERROR;
        }
        Tcl_SetObjResult(interp, Tcl_NewIntObj(i));
        return TCL_OK;
    case MOVE:
        if (Canv_Coord(interp, objv[2], &a) != TCL_OK || Canv_Coord(interp, objv[3], &b) != TCL_OK) {
            return TCL_ERROR;
        }
        break;
    case MOVETO:
        if (Number(interp, objv[2], &a, &noX) != TCL_OK || Number(interp, objv[3], &b, &noY) != TCL_OK) {
            return TCL_ERROR;
        }
        break;
    case SCALE:
        if (Canv_Coord(interp, objv[2], &a) != TCL_OK || Canv_Coord(interp, objv[3], &b) != TCL_OK ||
            Tcl_GetDoubleFromObj(interp, objv[4], &sx) != TCL_OK ||
            Tcl_GetDoubleFromObj(interp, objv[5], &sy) != TCL_OK) {
            return TCL_ERROR;
        }
        if (sx == 0.0 || sy == 0.0) {
            return Error(interp, Tcl_NewStringObj("scale factor cannot be zero", -1));
        }
        break;
    default:
        break;
    }

    /* ここから先は、合う項目の全てに同じことをする。 */
    if (Find(interp, c, objv[1], &f) != TCL_OK) {
        return TCL_ERROR;
    }
    if (op == MOVETO && f.n) {
        a = noX ? 0 : a - f.v[0]->x1;
        b = noY ? 0 : b - f.v[0]->y1;
    }
    for (i = 0; i < f.n && code == TCL_OK; i++) {
        it = f.v[i];
        switch (op) {
        case DTAG:
            CanvItem_DropTag(it, CanvTag(c, Tcl_GetString(objv[objc - 1])));
            break;
        case MOVE:
        case MOVETO:
            CanvItem_Move(it, a, b);
            break;
        case SCALE:
            CanvItem_Scale(it, a, b, sx, sy);
            break;
        case ITEMCONFIGURE:
            code = CanvItem_Configure(interp, it, objc - 2, objv + 2, &changed);
            if (objc < 4) {
                f.n = 0;     /* 値を調べるのは、最初の項目だけ */
            }
            break;
        default:
            break;
        }
    }
    if (op != DTAG && (op != ITEMCONFIGURE || objc >= 4) && f.n) {
        Changed(w);
    }
    if (code == TCL_OK && op == ITEMCONFIGURE && objc >= 4) {
        Tcl_ResetResult(interp);
    }
    FreeFound(&f);
    return code;
}

/* ------------------------------------------------------------ 中のウィンドウ */

static void Request(Win *w, int *rw, int *rh)
{
    *rw = w->ownW;
    *rh = w->ownH;
}

static int CellAt(double v, int cell)
{
    return (int)floor(v / cell + 0.5);
}

static int CellSize(int v, int cell)
{
    return v < cell ? 1 : CellAt(v, cell);
}

static void Arrange(Win *w)
{
    Canvas *c = CV(w);
    Item *it;
    SetOrigin(w, c->ox, c->oy, 0);
    for (it = c->first; it; it = it->next) {
        Win *win = it->kind == K_WINDOW ? it->u.window.win : NULL;
        int x, y, cw, ch;
        if (!win) {
            continue;
        }
        CanvItem_Bbox(it);
        x = CellAt(it->x1 - c->ox, canvCellW);
        y = CellAt(it->y1 - c->oy, canvCellH);
        cw = it->v.winW > 0 ? CellSize(it->v.winW, canvCellW) : win->reqW;
        ch = it->v.winH > 0 ? CellSize(it->v.winH, canvCellH) : win->reqH;
        if (CanvItem_State(it) == STATE_HIDDEN || x + cw <= 0 || y + ch <= 0 || x >= w->w || y >= w->h) {
            cw = ch = 0;
        }
        TuiGeom_SetSlave(win, x, y, cw, ch);
    }
}

/* 中のウィンドウが破棄されたか、ほかの管理に移った。 */
static void Lost(Win *w, Win *slave)
{
    Canvas *c = CV(w);
    Item *it;
    for (it = c->first; it; it = it->next) {
        if (it->kind == K_WINDOW && it->u.window.win == slave) {
            it->u.window.win = NULL;
            c->nWindows--;
            TuiSet_Override(&it->set, "-window", "");
            CanvItem_Bbox(it);
        }
    }
}

static const Container container = {"canvas", Request, Arrange, Lost, NULL};

/* -------------------------------------------------------- ウィジェット本体 */

static void Init(Win *w)
{
    Canvas *c = CV(w);
    c->win = w;
    c->nextId = 1;
    c->lastX[0] = c->lastY[0] = -1;
    c->pick.type = EV_LEAVE;
    Tcl_InitHashTable(&c->ids, TCL_ONE_WORD_KEYS);
    Tcl_InitHashTable(&c->uids, TCL_STRING_KEYS);
    w->container = &container;
}

static int Region(Tcl_Interp *interp, const char *s, int r[4], int *has)
{
    Tcl_Size n, i;
    const char **v;
    int code = TCL_OK;
    memset(r, 0, sizeof(int) * 4);
    *has = *s != '\0';
    if (!*s) {
        return TCL_OK;
    }
    if (Tcl_SplitList(interp, s, &n, &v) != TCL_OK) {
        return TCL_ERROR;
    }
    if (n != 4) {
        code = Error(interp, Tcl_ObjPrintf("bad scrollRegion \"%s\"", s));
    }
    for (i = 0; i < 4 && code == TCL_OK; i++) {
        code = Canv_PixelStr(interp, v[i], &r[i]);
    }
    Tcl_Free((char *)v);
    return code;
}

static void SetInt(Win *w, const char *name, const char *now, int v)
{
    char buf[32];
    sprintf(buf, "%d", v);
    if (strcmp(now, buf) != 0) {
        TuiOpt_Override(w, name, buf);
    }
}

static int Configured(Tcl_Interp *interp, Win *w)
{
    Canvas *c = CV(w);
    int ww, hh, r[4], has, ix, iy, state, iw, sb;
    const char *name;
    if (Canv_PixelStr(interp, c->width, &ww) != TCL_OK || Canv_PixelStr(interp, c->height, &hh) != TCL_OK ||
        Canv_PixelStr(interp, c->xinc, &ix) != TCL_OK || Canv_PixelStr(interp, c->yinc, &iy) != TCL_OK ||
        Canv_PixelStr(interp, c->cursorwidth, &iw) != TCL_OK || Canv_PixelStr(interp, c->selwidth, &sb) != TCL_OK ||
        Region(interp, c->region, r, &has) != TCL_OK) {
        return TCL_ERROR;
    }
    if (Canv_State(interp, c->state, &state, &name) != TCL_OK) {
        return Error(interp, Tcl_ObjPrintf("bad state value \"%s\": must be normal or disabled", c->state));
    }
    c->w = ww;
    c->h = hh;
    c->incX = ix;
    c->incY = iy;
    c->insertWidth = iw;
    c->selBorder = sb;
    c->hasRegion = has;
    memcpy(c->r, r, sizeof r);
    c->stateNow = state == STATE_NULL ? STATE_NORMAL : state;
    if (strcmp(name, c->state) != 0) {
        TuiOpt_Override(w, "-state", name);
    }
    SetInt(w, "-width", c->width, ww);
    SetInt(w, "-height", c->height, hh);
    SetInt(w, "-xscrollincrement", c->xinc, ix);
    SetInt(w, "-yscrollincrement", c->yinc, iy);
    return TCL_OK;
}

static int CeilCells(int v, int cell)
{
    return v <= 0 ? 1 : (v + cell - 1) / cell;
}

/* 設定や画像の変更の後に呼ばれるので、全ての項目の大きさも求め直す。 */
static void Measure(Win *w)
{
    Canvas *c = CV(w);
    Item *it;
    int edge = Bordered(c) ? 2 : 0;
    w->ownW = CeilCells(c->w, canvCellW) + edge;
    w->ownH = CeilCells(c->h, canvCellH) + edge;
    for (it = c->first; it; it = it->next) {
        CanvItem_Bbox(it);
    }
    SetOrigin(w, c->ox, c->oy, 0);
    Changed(w);
}

static void Scrolled(Win *w)
{
    Canvas *c = CV(w);
    int from, visible, total;
    Axis a;
    SetOrigin(w, c->ox, c->oy, 0);
    if (c->repick) {
        c->repick = 0;
        PickCurrent(w, NULL, w->app->buttons);
        if (w->flags & WF_DEAD) {
            return;
        }
    }
    a = AxisX(w);
    Span(&a, &from, &visible, &total);
    TuiScroll_Report(w, c->xscroll, from, visible, total, c->lastX);
    if (w->flags & WF_DEAD) {
        return;
    }
    a = AxisY(w);
    Span(&a, &from, &visible, &total);
    TuiScroll_Report(w, c->yscroll, from, visible, total, c->lastY);
}

static void Focused(Win *w, int in)
{
    CV(w)->gotFocus = in;
    TuiApp_Redraw(w->app);
}

static void Destroy(Win *w)
{
    TuiBind_DeleteParts(w);
}

static void Release(Win *w)
{
    Canvas *c = CV(w);
    while (c->first) {
        Item *it = c->first;
        Unlink(c, it);
        CanvItem_Free(it);
    }
    while (c->exprs) {
        TagExpr *e = c->exprs;
        c->exprs = e->next;
        FreeExpr(e);
    }
    Tcl_DeleteHashTable(&c->ids);
    Tcl_DeleteHashTable(&c->uids);
}

/* clang-format off */
const WidgetClass tuiCanvasClasses[] = {
    {"canvas", "Canvas", specs, sizeof(Canvas), 0, Init, Configured, Measure, Canv_Draw, Command,
     Destroy, Focused, Scrolled, Release, Event},
    {NULL, NULL, NULL, 0, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL}
};
/* clang-format on */
