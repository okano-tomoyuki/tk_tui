/*
 * canvitem.c -- canvasの項目: オプション、座標、bbox、当たり判定、文字の編集
 *
 * 位置の計算は、Tkのgeneric/tkCanvLine.c、tkRectOval.c、tkCanvPoly.c、tkCanvArc.c、tkCanvText.c、
 * tkCanvWind.c、tkCanvImg.cの手順に基づく(thirdparty/LICENSE-tk.txt)。丸め方も合わせてある。
 * 文字だけは、1文字を1セルの大きさとして計算する。
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "canvas.h"
#include "../tuitk_image.h"

#define OFF(f) ((int)offsetof(ItemOpts, f))
#define STR(name, def, f) {name, "", "", def, OPT_STRING, OFF(f)}
#define NOP(name, def) {name, "", "", def, OPT_STRING, -1}
#define END {NULL, NULL, NULL, NULL, OPT_STRING, -1}
#define INK "SystemWindowText"         /* 面の既定の色。端末の文字色になる */

/* clang-format off */
static const OptSpec lineSpecs[] = {
    STR("-activedash", "", dash[1]), STR("-activefill", "", line[1]), NOP("-activestipple", ""),
    STR("-activewidth", "0.0", width[1]), STR("-arrow", "none", arrow), STR("-arrowshape", "8 10 3", arrowshape),
    STR("-capstyle", "butt", capstyle), STR("-fill", "default", line[0]), STR("-dash", "", dash[0]),
    STR("-dashoffset", "0", dashoffset), STR("-disableddash", "", dash[2]), STR("-disabledfill", "", line[2]),
    NOP("-disabledstipple", ""), STR("-disabledwidth", "0.0", width[2]), STR("-joinstyle", "round", joinstyle),
    NOP("-offset", "0,0"), STR("-smooth", "0", smooth), {"-splinesteps", "", "", "12", OPT_INT, OFF(steps)},
    STR("-state", "", state), NOP("-stipple", ""), STR("-tags", "", tags), STR("-width", "1.0", width[0]),
    END
};
/* clang-format on */

/* clang-format off */
#define OUTLINE_HEAD \
    STR("-activedash", "", dash[1]), STR("-activefill", "", fill[1]), STR("-activeoutline", "", line[1]), \
    NOP("-activeoutlinestipple", ""), NOP("-activestipple", ""), STR("-activewidth", "0.0", width[1]), \
    STR("-dash", "", dash[0]), STR("-dashoffset", "0", dashoffset), STR("-disableddash", "", dash[2]), \
    STR("-disabledfill", "", fill[2]), STR("-disabledoutline", "", line[2]), NOP("-disabledoutlinestipple", ""), \
    NOP("-disabledstipple", ""), STR("-disabledwidth", "0.0", width[2])
/* clang-format on */

/* clang-format off */
static const OptSpec rectSpecs[] = {
    OUTLINE_HEAD, STR("-fill", "", fill[0]), NOP("-offset", "0,0"), STR("-outline", "default", line[0]),
    NOP("-outlineoffset", "0,0"), NOP("-outlinestipple", ""), STR("-state", "", state), NOP("-stipple", ""),
    STR("-tags", "", tags), STR("-width", "1.0", width[0]),
    END
};
/* clang-format on */
/* clang-format off */
static const OptSpec polygonSpecs[] = {
    OUTLINE_HEAD, STR("-fill", INK, fill[0]), STR("-joinstyle", "round", joinstyle), NOP("-offset", "0,0"),
    STR("-outline", "", line[0]), NOP("-outlineoffset", "0,0"), NOP("-outlinestipple", ""),
    STR("-smooth", "0", smooth), {"-splinesteps", "", "", "12", OPT_INT, OFF(steps)}, STR("-state", "", state),
    NOP("-stipple", ""), STR("-tags", "", tags), STR("-width", "1.0", width[0]),
    END
};
/* clang-format on */
/* clang-format off */
static const OptSpec arcSpecs[] = {
    OUTLINE_HEAD, {"-extent", "", "", "90", OPT_DOUBLE, OFF(extent)}, STR("-fill", "", fill[0]),
    NOP("-offset", "0,0"), STR("-outline", "default", line[0]), NOP("-outlineoffset", "0,0"),
    NOP("-outlinestipple", ""), {"-start", "", "", "0", OPT_DOUBLE, OFF(start)}, STR("-state", "", state),
    NOP("-stipple", ""), STR("-style", "pieslice", style), STR("-tags", "", tags), STR("-width", "1.0", width[0]),
    END
};
/* clang-format on */
/* clang-format off */
static const OptSpec textSpecs[] = {
    STR("-activefill", "", line[1]), NOP("-activestipple", ""), {"-anchor", "", "", "center", OPT_ANCHOR, OFF(anchor)},
    {"-angle", "", "", "0.0", OPT_DOUBLE, OFF(angle)}, STR("-disabledfill", "", line[2]),
    NOP("-disabledstipple", ""), STR("-fill", "default", line[0]),
    {"-font", "", "", "TkDefaultFont", OPT_FONT, OFF(font)}, {"-justify", "", "", "left", OPT_JUSTIFY, OFF(justify)},
    NOP("-offset", "0,0"), STR("-state", "", state), NOP("-stipple", ""), STR("-tags", "", tags),
    STR("-text", "", text), {"-underline", "", "", "-1", OPT_INT, OFF(underline)}, STR("-width", "0", wrap),
    END
};
/* clang-format on */
/* clang-format off */
static const OptSpec imageSpecs[] = {
    {"-activeimage", "", "", "", OPT_IMAGE, OFF(image[1])}, {"-anchor", "", "", "center", OPT_ANCHOR, OFF(anchor)},
    {"-disabledimage", "", "", "", OPT_IMAGE, OFF(image[2])}, {"-image", "", "", "", OPT_IMAGE, OFF(image[0])},
    STR("-state", "", state), STR("-tags", "", tags),
    END
};
/* clang-format on */
/* clang-format off */
static const OptSpec bitmapSpecs[] = {
    STR("-activebackground", "", fill[1]), STR("-activebitmap", "", image[1]), STR("-activeforeground", "", line[1]),
    {"-anchor", "", "", "center", OPT_ANCHOR, OFF(anchor)}, STR("-background", "", fill[0]),
    STR("-bitmap", "", image[0]), STR("-disabledbackground", "", fill[2]), STR("-disabledbitmap", "", image[2]),
    STR("-disabledforeground", "", line[2]), STR("-foreground", "default", line[0]), STR("-state", "", state),
    STR("-tags", "", tags),
    END
};
/* clang-format on */
/* clang-format off */
static const OptSpec windowSpecs[] = {
    {"-anchor", "", "", "center", OPT_ANCHOR, OFF(anchor)}, STR("-height", "0", height), STR("-state", "", state),
    STR("-tags", "", tags), STR("-width", "0", wrap), STR("-window", "", window),
    END
};
/* clang-format on */

/* clang-format off */
const ItemType canvTypes[K_COUNT] = {
    {"arc", arcSpecs}, {"bitmap", bitmapSpecs}, {"image", imageSpecs}, {"line", lineSpecs}, {"oval", rectSpecs},
    {"polygon", polygonSpecs}, {"rectangle", rectSpecs}, {"text", textSpecs}, {"window", windowSpecs}
};
/* clang-format on */

static int IsBox(const Item *it)
{
    return it->kind == K_RECT || it->kind == K_OVAL || it->kind == K_ARC;
}

static int IsPoint(const Item *it)
{
    return it->kind == K_TEXT || it->kind == K_IMAGE || it->kind == K_BITMAP || it->kind == K_WINDOW;
}

static int Error(Tcl_Interp *interp, Tcl_Obj *msg)
{
    if (interp) {
        Tcl_SetObjResult(interp, msg);
    } else {
        Tcl_DecrRefCount(msg);
    }
    return TCL_ERROR;
}

/* -------------------------------------------------------------- 今の見え方 */

enum { M_NORMAL, M_ACTIVE, M_DISABLED };

int CanvItem_State(const Item *it)
{
    return it->v.state == STATE_NULL ? it->c->stateNow : it->v.state;
}

static int Mode(const Item *it)
{
    if (it->c->current == it) {
        return M_ACTIVE;
    }
    return CanvItem_State(it) == STATE_DISABLED ? M_DISABLED : M_NORMAL;
}

double CanvItem_Width(const Item *it)
{
    const double *w = it->v.width;
    int m = Mode(it);
    if (m == M_ACTIVE && w[1] > w[0]) {
        return w[1];
    }
    if (m == M_DISABLED && w[2] > 0) {
        return w[2];
    }
    return w[0];
}

static int Pick(const Item *it, const int v[3])
{
    int m = Mode(it);
    return v[m] != CANV_NONE ? v[m] : v[0];
}

int CanvItem_Line(const Item *it)
{
    /* 矩形と楕円だけは、線の太さが0なら枠が無いものとして扱う(Tkと同じ)。 */
    if ((it->kind == K_RECT || it->kind == K_OVAL) && it->v.width[0] == 0) {
        return CANV_NONE;
    }
    return Pick(it, it->v.line);
}

int CanvItem_Fill(const Item *it)
{
    if (it->kind == K_ARC && it->v.style == STYLE_ARC) {
        return CANV_NONE;
    }
    return Pick(it, it->v.fill);
}

const Dash *CanvItem_Dash(const Item *it)
{
    int m = Mode(it);
    return &it->v.dash[it->v.dash[m].n ? m : 0];
}

const char *CanvItem_Image(const Item *it)
{
    int m = Mode(it);
    return it->o.image[*it->o.image[m] ? m : 0];
}

const Bitmap *CanvItem_Bitmap(const Item *it)
{
    int m = Mode(it);
    const Bitmap *b = &it->u.bitmap[it->u.bitmap[m].w ? m : 0];
    return b->w ? b : NULL;
}

static int Drawn(const Item *it)
{
    return CanvItem_Line(it) != CANV_NONE;
}

double *CanvItem_Path(const Item *it, int *n, int *owned)
{
    *owned = it->v.smooth && it->n > 2;
    if (*owned) {
        return CanvGeom_Curve(it->xy, it->n, it->v.smooth == SMOOTH_RAW, it->v.steps, n);
    }
    *n = it->n;
    return it->xy;
}

/* ------------------------------------------------------------------ bbox */

static int Int(double v)
{
    return v > 1e9 ? 1000000000 : v < -1e9 ? -1000000000 : (int)v;
}

static int Round(double v)
{
    return Int(v >= 0 ? v + 0.5 : v - 0.5);
}

static void Include(Item *it, const double p[2])
{
    int x = Int(p[0] + 0.5), y = Int(p[1] + 0.5);
    if (x < it->x1) {
        it->x1 = x;
    }
    if (x > it->x2) {
        it->x2 = x;
    }
    if (y < it->y1) {
        it->y1 = y;
    }
    if (y > it->y2) {
        it->y2 = y;
    }
}

static void Bloat(Item *it, int by)
{
    it->x1 -= by;
    it->y1 -= by;
    it->x2 += by;
    it->y2 += by;
}

static void Start(Item *it, const double p[2])
{
    it->x1 = it->x2 = Int(p[0]);
    it->y1 = it->y2 = Int(p[1]);
}

static void SetBox(Item *it, int x1, int y1, int x2, int y2)
{
    it->x1 = x1;
    it->y1 = y1;
    it->x2 = x2;
    it->y2 = y2;
}

static void Miters(Item *it, const double *v, int n, double width)
{
    double m[4];
    for (; n >= 3; n--, v += 2) {
        if (CanvGeom_MiterPoints(v, v + 2, v + 4, width, m, m + 2)) {
            Include(it, m);
            Include(it, m + 2);
        }
    }
}

static void LineBbox(Item *it)
{
    double width = it->v.width[0] < 1.0 ? 1.0 : it->v.width[0];
    int i, k;
    if (!it->n || CanvItem_State(it) == STATE_HIDDEN) {
        SetBox(it, -1, -1, -1, -1);
        return;
    }
    Start(it, it->xy);
    for (i = 1; i < it->n; i++) {
        Include(it, it->xy + 2 * i);
    }
    for (k = 0; k < 2; k++) {
        if (it->u.line.has[k]) {
            Include(it, it->u.line.tip[k]);
        }
    }
    Bloat(it, (int)(width + 0.5));
    if (it->n > 1) {
        if (it->v.join == JOIN_MITER) {
            Miters(it, it->xy, it->n, width);
        }
        for (k = 0; k < 2; k++) {
            if (it->u.line.has[k]) {
                for (i = 0; i < ARROW_POINTS; i++) {
                    Include(it, it->u.line.tip[k] + 2 * i);
                }
            }
        }
    }
    Bloat(it, 1);
}

static void PolygonBbox(Item *it)
{
    double width = CanvItem_Width(it), m[4];
    int i;
    if (it->n < 1 || CanvItem_State(it) == STATE_HIDDEN) {
        SetBox(it, -1, -1, -1, -1);
        return;
    }
    Start(it, it->xy);
    for (i = 1; i < it->n - 1; i++) {
        Include(it, it->xy + 2 * i);
    }
    if (Drawn(it)) {
        Bloat(it, (int)((width + 1.5) / 2.0));
        if (it->v.join == JOIN_MITER) {
            if (it->n > 3 && CanvGeom_MiterPoints(it->xy + 2 * (it->n - 2), it->xy, it->xy + 2, width, m, m + 2)) {
                Include(it, m);
                Include(it, m + 2);
            }
            Miters(it, it->xy, it->n, width);
        }
    }
    Bloat(it, 1);
}

static void Order(double *v)
{
    int k;
    for (k = 0; k < 2; k++) {
        if (v[k] > v[k + 2]) {
            double t = v[k];
            v[k] = v[k + 2];
            v[k + 2] = t;
        }
    }
}

static void BoxBbox(Item *it)
{
    double *v = it->xy;
    if (CanvItem_State(it) == STATE_HIDDEN) {
        SetBox(it, -1, -1, -1, -1);
        return;
    }
    Order(v);
    it->x1 = Round(v[0]);
    it->y1 = Round(v[1]);
    it->x2 = Round(v[2] < v[0] + 1 ? v[0] + 1 : v[2]);
    it->y2 = Round(v[3] < v[1] + 1 ? v[1] + 1 : v[3]);
    Bloat(it, Drawn(it) ? (int)(CanvItem_Width(it) + 1) / 2 : 0);
}

/* 弧の端の、楕円に垂直な向きにwidthの半分だけ外側の点。 */
static void ArcCorner(const double *end, double bw, double bh, double s, double c, double half, double *out)
{
    double a = bw * s == 0.0 && bh * c == 0.0 ? 0.0 : atan2(bw * s, bh * c);
    out[0] = end[0] + cos(a) * half;
    out[1] = end[1] + sin(a) * half;
}

/* 弧の両端と、端の間を結ぶ線(chord、pieslice)を表す多角形を求める。 */
static void ArcEdge(Item *it)
{
    double *v = it->xy, *o = it->u.arc.edge, bw = v[2] - v[0], bh = v[3] - v[1], mid[2], s[2], c[2], a, half,
           corner[2][2];
    double (*end)[2] = it->u.arc.end, width = CanvItem_Width(it);
    int i;
    a = -it->v.start * PI / 180.0;
    s[0] = sin(a);
    c[0] = cos(a);
    a -= it->v.extent * PI / 180.0;
    s[1] = sin(a);
    c[1] = cos(a);
    mid[0] = (v[0] + v[2]) / 2.0;
    mid[1] = (v[1] + v[3]) / 2.0;
    half = width / 2.0;
    for (i = 0; i < 2; i++) {
        end[i][0] = mid[0] + c[i] * bw / 2.0;
        end[i][1] = mid[1] + s[i] * bh / 2.0;
        ArcCorner(end[i], bw, bh, s[i], c[i], half, corner[i]);
    }
#define COPY(to, from) (o[to] = (from)[0], o[(to) + 1] = (from)[1])
#define SHIFT(to, from, base) (o[to] = end[base][0] + o[from], o[(to) + 1] = end[base][1] + o[(from) + 1])
    if (it->v.style == STYLE_CHORD) {
        COPY(0, corner[0]);
        COPY(12, corner[0]);
        CanvGeom_ButtPoints(end[1], end[0], width, 0, o + 10, o + 2);
        SHIFT(4, 2, 1);
        COPY(6, corner[1]);
        SHIFT(8, 10, 1);
        for (i = 0; i < 2; i++) {
            o[4 + i] -= end[0][i];
            o[8 + i] -= end[0][i];
        }
    } else if (it->v.style == STYLE_PIE) {
        double e = it->v.extent;
        CanvGeom_ButtPoints(end[0], mid, width, 0, o, o + 2);
        SHIFT(4, 2, 0);
        COPY(6, corner[0]);
        SHIFT(8, 0, 0);
        COPY(10, o);
        CanvGeom_ButtPoints(end[1], mid, width, 0, o + 12, o + 16);
        COPY(14, e > 180 || (e < 0 && e > -180) ? o : o + 2);
        SHIFT(18, 16, 1);
        COPY(20, corner[1]);
        SHIFT(22, 12, 1);
        COPY(24, o + 12);
        for (i = 0; i < 2; i++) {
            o[4 + i] -= mid[i];
            o[8 + i] -= mid[i];
            o[18 + i] -= mid[i];
            o[22 + i] -= mid[i];
        }
    }
#undef COPY
#undef SHIFT
}

/* 真上などの角度(度)が、弧に含まれるか。 */
static int ArcCovers(const Item *it, double angle)
{
    double t = angle - it->v.start;
    if (t < 0) {
        t += 360.0;
    }
    return t < it->v.extent || t - 360 > it->v.extent;
}

static void ArcBbox(Item *it)
{
    double *v = it->xy, mid[2], p[2], width = CanvItem_Width(it);
    if (CanvItem_State(it) == STATE_HIDDEN) {
        SetBox(it, -1, -1, -1, -1);
        return;
    }
    if (width < 1.0) {
        width = 1.0;
    }
    Order(v);
    ArcEdge(it);
    Start(it, it->u.arc.end[0]);
    Include(it, it->u.arc.end[1]);
    mid[0] = (v[0] + v[2]) / 2;
    mid[1] = (v[1] + v[3]) / 2;
    if (it->v.style == STYLE_PIE) {
        Include(it, mid);
    }
    if (ArcCovers(it, 0)) {
        p[0] = v[2];
        p[1] = mid[1];
        Include(it, p);
    }
    if (ArcCovers(it, 90)) {
        p[0] = mid[0];
        p[1] = v[1];
        Include(it, p);
    }
    if (ArcCovers(it, 180)) {
        p[0] = v[0];
        p[1] = mid[1];
        Include(it, p);
    }
    if (ArcCovers(it, 270)) {
        p[0] = mid[0];
        p[1] = v[3];
        Include(it, p);
    }
    Bloat(it, Drawn(it) ? (int)((width + 1.0) / 2.0 + 1) : 1);
}

/* 幅と高さが決まっている項目を、-anchorに従って置く。 */
static void AnchorBbox(Item *it, int w, int h)
{
    int x = Round(it->xy[0]), y = Round(it->xy[1]), a = it->o.anchor;
    if (a == ANCHOR_NE || a == ANCHOR_E || a == ANCHOR_SE) {
        x -= w;
    } else if (a == ANCHOR_N || a == ANCHOR_S || a == ANCHOR_CENTER) {
        x -= w / 2;
    }
    if (a == ANCHOR_SW || a == ANCHOR_S || a == ANCHOR_SE) {
        y -= h;
    } else if (a == ANCHOR_W || a == ANCHOR_E || a == ANCHOR_CENTER) {
        y -= h / 2;
    }
    SetBox(it, x, y, x + w, y + h);
}

static int Lines(const Item *it)
{
    return it->u.text.tl.count > 0 ? it->u.text.tl.count : 1;
}

double CanvItem_LineX(const Item *it, int i)
{
    const TextLayout *tl = &it->u.text.tl;
    int spare = i < tl->count ? (tl->width - tl->lines[i].width) * canvCellW : 0;
    return it->o.justify == JUSTIFY_RIGHT ? spare : it->o.justify == JUSTIFY_CENTER ? spare / 2 : 0;
}

static void TextBbox(Item *it)
{
    double s = it->u.text.sine, c = it->u.text.cosine, dx, dy, lx = 0, ly = 0, hx = 0, hy = 0;
    int a = it->o.anchor, w, h, i, fudge;
    TuiText_Free(&it->u.text.tl);
    TuiText_Layout(&it->u.text.tl, it->o.text,
                   it->v.wrap > 0 ? (it->v.wrap < canvCellW ? 1 : it->v.wrap / canvCellW) : 0);
    w = it->u.text.tl.width * canvCellW;
    h = Lines(it) * canvCellH;
    if (CanvItem_State(it) == STATE_HIDDEN || !Drawn(it)) {
        w = h = 0;
    }
    it->u.text.w = w;
    it->u.text.h = h;
    dx = a == ANCHOR_NW || a == ANCHOR_W || a == ANCHOR_SW   ? 0
         : a == ANCHOR_NE || a == ANCHOR_E || a == ANCHOR_SE ? -w
                                                             : -w / 2;
    dy = a == ANCHOR_NW || a == ANCHOR_N || a == ANCHOR_NE   ? 0
         : a == ANCHOR_SW || a == ANCHOR_S || a == ANCHOR_SE ? -h
                                                             : -h / 2;
    it->u.text.origin[0] = it->xy[0] + dx * c + dy * s;
    it->u.text.origin[1] = it->xy[1] + dy * c - dx * s;
    fudge = (it->c->insertWidth + 1) / 2;
    if (it->c->selBorder > fudge) {
        fudge = it->c->selBorder;
    }
    for (i = 0; i < 4; i++) {
        double px = dx + (i == 1 || i == 2 ? w + fudge : -fudge), py = dy + (i >= 2 ? h : 0);
        double x = it->xy[0] + px * c + py * s, y = it->xy[1] + py * c - px * s;
        if (!i || x < lx) {
            lx = x;
        }
        if (!i || x > hx) {
            hx = x;
        }
        if (!i || y < ly) {
            ly = y;
        }
        if (!i || y > hy) {
            hy = y;
        }
    }
    SetBox(it, Int(floor(lx + 0.5)), Int(floor(ly + 0.5)), Int(floor(hx + 0.5)), Int(floor(hy + 0.5)));
}

void CanvItem_Bbox(Item *it)
{
    int hidden = CanvItem_State(it) == STATE_HIDDEN, w, h;
    switch (it->kind) {
    case K_LINE:
        LineBbox(it);
        break;
    case K_POLYGON:
        PolygonBbox(it);
        break;
    case K_RECT:
    case K_OVAL:
        BoxBbox(it);
        break;
    case K_ARC:
        ArcBbox(it);
        break;
    case K_TEXT:
        TextBbox(it);
        break;
    case K_IMAGE: {
        const char *name = CanvItem_Image(it);
        w = h = 0;
        if (!hidden && *name) {
            TuiImage_Pixels(name, &w, &h);
        }
        AnchorBbox(it, w, h);
        break;
    }
    case K_BITMAP: {
        const Bitmap *b = hidden ? NULL : CanvItem_Bitmap(it);
        AnchorBbox(it, b ? b->w : 0, b ? b->h : 0);
        break;
    }
    case K_WINDOW:
        if (!it->u.window.win || hidden) {
            AnchorBbox(it, 0, 0);
            it->x2++;
            it->y2++;
            break;
        }
        if (it->v.winW <= 0 || it->v.winH <= 0) {
            TuiGeom_MeasureAll(it->c->win->app);
        }
        w = it->v.winW > 0 ? it->v.winW : it->u.window.win->reqW * canvCellW;
        h = it->v.winH > 0 ? it->v.winH : it->u.window.win->reqH * canvCellH;
        AnchorBbox(it, w, h);
        break;
    }
}

/* ------------------------------------------------------------------ 矢印 */

/* 線の端を、矢じりを付ける前の位置に戻す。 */
static void DropArrow(Item *it, int k)
{
    double *v = it->xy + (k ? 2 * (it->n - 1) : 0);
    if (!it->u.line.has[k]) {
        return;
    }
    v[0] = it->u.line.tip[k][0];
    v[1] = it->u.line.tip[k][1];
    it->u.line.has[k] = 0;
}

/* 矢じりの6点を求め、線の端を矢じりの中まで縮める。 */
static void SetArrows(Item *it)
{
    double width = CanvItem_Width(it), a = it->v.shape[0] + 0.001, b = it->v.shape[1] + 0.001;
    double c = it->v.shape[2] + width / 2.0 + 0.001, frac = width / 2.0 / c, backup = frac * b + a * (1.0 - frac) / 2.0;
    int k;
    if (it->n < 2) {
        return;
    }
    for (k = 0; k < 2; k++) {
        double *p = it->u.line.tip[k], *end = it->xy + (k ? 2 * (it->n - 1) : 0), *other = k ? end - 2 : end + 2;
        double dx, dy, len, s = 0, co = 0, vx, vy;
        if (it->v.arrow != ARROW_BOTH && it->v.arrow != (k ? ARROW_LAST : ARROW_FIRST)) {
            DropArrow(it, k);
            continue;
        }
        if (!it->u.line.has[k]) {
            p[0] = p[10] = end[0];
            p[1] = p[11] = end[1];
            it->u.line.has[k] = 1;
        }
        dx = p[0] - other[0];
        dy = p[1] - other[1];
        len = Canv_Hypot(dx, dy);
        if (len != 0) {
            s = dy / len;
            co = dx / len;
        }
        vx = p[0] - a * co;
        vy = p[1] - a * s;
        p[2] = p[0] - b * co + c * s;
        p[8] = p[2] - 2 * (c * s);
        p[3] = p[1] - b * s - c * co;
        p[9] = p[3] + 2 * (c * co);
        p[4] = p[2] * frac + vx * (1.0 - frac);
        p[5] = p[3] * frac + vy * (1.0 - frac);
        p[6] = p[8] * frac + vx * (1.0 - frac);
        p[7] = p[9] * frac + vy * (1.0 - frac);
        end[0] = p[0] - backup * co;
        end[1] = p[1] - backup * s;
    }
}

/* ------------------------------------------------------------------ 座標 */

static const char *const errorCodes[K_COUNT] = {"ARC",     "BITMAP",    "IMAGE", "LINE",  "OVAL",
                                                "POLYGON", "RECTANGLE", "TEXT",  "WINDOW"};

static int BadCount(Tcl_Interp *interp, const Item *it, const char *want, int got)
{
    Tcl_SetObjResult(interp, Tcl_ObjPrintf("wrong # coordinates: expected %s, got %d", want, got));
    Tcl_SetErrorCode(interp, "TK", "CANVAS", "COORDS", errorCodes[it->kind], (char *)NULL);
    return TCL_ERROR;
}

/* polygonの点列を閉じる。vには、1点分の余裕が要る。 */
static void Close(Item *it, int n)
{
    double *v = it->xy;
    it->n = n;
    it->closed = 0;
    if (n > 1 && (v[2 * n - 2] != v[0] || v[2 * n - 1] != v[1])) {
        it->closed = 1;
        v[2 * n] = v[0];
        v[2 * n + 1] = v[1];
        it->n++;
    }
}

static Tcl_Obj *CoordList(const Item *it)
{
    Tcl_Obj *l = Tcl_NewListObj(0, NULL);
    int i, n = it->n - it->closed;
    for (i = 0; i < n; i++) {
        const double *p = it->xy + 2 * i;
        if (it->kind == K_LINE && i == 0 && it->u.line.has[0]) {
            p = it->u.line.tip[0];
        }
        if (it->kind == K_LINE && i == n - 1 && it->u.line.has[1]) {
            p = it->u.line.tip[1];
        }
        Tcl_ListObjAppendElement(NULL, l, Tcl_NewDoubleObj(p[0]));
        Tcl_ListObjAppendElement(NULL, l, Tcl_NewDoubleObj(p[1]));
    }
    return l;
}

/* objcが0なら座標を返す。createなら、座標が無いことは誤りになる。 */
static int SetCoords(Tcl_Interp *interp, Item *it, int objc, Tcl_Obj *const objv[], int create)
{
    Tcl_Obj **v = (Tcl_Obj **)objv, *hold = NULL;
    Tcl_Size n = objc;
    double *xy;
    int i, list = objc == 1;

    if (!objc && !create) {
        Tcl_SetObjResult(interp, CoordList(it));
        return TCL_OK;
    }
    if (IsPoint(it) && objc > 2) {
        return BadCount(interp, it, "0 or 2", objc);
    }
    if (it->kind == K_ARC && objc != 1 && objc != 4) {
        return BadCount(interp, it, "0 or 4", objc);
    }
    if (list) {
        hold = objv[0];
        Tcl_IncrRefCount(hold);
        if (Tcl_ListObjGetElements(interp, hold, &n, &v) != TCL_OK) {
            goto fail;
        }
    }
    i = (int)n;
    if (IsPoint(it) && i != 2) {
        BadCount(interp, it, "2", i);
        goto fail;
    }
    if (IsBox(it) && i != 4) {
        BadCount(interp, it, it->kind == K_ARC ? "4" : "0 or 4", i);
        goto fail;
    }
    if ((it->kind == K_LINE || it->kind == K_POLYGON) && i % 2) {
        BadCount(interp, it, "an even number", i);
        goto fail;
    }
    if (it->kind == K_LINE && i < 4) {
        BadCount(interp, it, "at least 4", i);
        goto fail;
    }
    xy = (double *)ckalloc(sizeof(double) * (size_t)(i + 2));
    for (i = 0; i < n; i++) {
        if (Canv_Coord(interp, v[i], &xy[i]) != TCL_OK) {
            ckfree((char *)xy);
            goto fail;
        }
    }
    if (hold) {
        Tcl_DecrRefCount(hold);
    }
    if (it->xy) {
        ckfree((char *)it->xy);
    }
    it->xy = xy;
    it->n = (int)n / 2;
    if (it->kind == K_POLYGON) {
        Close(it, it->n);
    }
    if (it->kind == K_LINE) {
        it->u.line.has[0] = it->u.line.has[1] = 0;
        if (it->v.arrow != ARROW_NONE) {
            SetArrows(it);
        }
    }
    if (it->set.opts) {
        CanvItem_Bbox(it);
    }
    return TCL_OK;
fail:
    if (hold) {
        Tcl_DecrRefCount(hold);
    }
    return TCL_ERROR;
}

int CanvItem_Coords(Tcl_Interp *interp, Item *it, int objc, Tcl_Obj *const objv[])
{
    return SetCoords(interp, it, objc, objv, 0);
}

void CanvItem_Move(Item *it, double dx, double dy)
{
    int i, k;
    for (i = 0; i < it->n; i++) {
        it->xy[2 * i] += dx;
        it->xy[2 * i + 1] += dy;
    }
    if (it->kind == K_LINE) {
        for (k = 0; k < 2; k++) {
            for (i = 0; i < ARROW_POINTS; i++) {
                it->u.line.tip[k][2 * i] += dx;
                it->u.line.tip[k][2 * i + 1] += dy;
            }
        }
    }
    CanvItem_Bbox(it);
}

void CanvItem_Scale(Item *it, double ox, double oy, double sx, double sy)
{
    int i;
    if (it->kind == K_LINE && it->n) {
        DropArrow(it, 0);
        DropArrow(it, 1);
    }
    for (i = 0; i < it->n; i++) {
        it->xy[2 * i] = ox + sx * (it->xy[2 * i] - ox);
        it->xy[2 * i + 1] = oy + sy * (it->xy[2 * i + 1] - oy);
    }
    if (it->kind == K_LINE && it->v.arrow != ARROW_NONE) {
        SetArrows(it);
    }
    if (it->kind == K_WINDOW) {
        char buf[32];
        if (it->v.winW > 0) {
            it->v.winW = (int)(sx * it->v.winW);
            sprintf(buf, "%d", it->v.winW);
            TuiSet_Override(&it->set, "-width", buf);
        }
        if (it->v.winH > 0) {
            it->v.winH = (int)(sy * it->v.winH);
            sprintf(buf, "%d", it->v.winH);
            TuiSet_Override(&it->set, "-height", buf);
        }
    }
    CanvItem_Bbox(it);
}

/* -------------------------------------------------------------- 当たり判定 */

static int AngleInRange(double x, double y, double start, double extent)
{
    double d;
    if (x == 0.0 && y == 0.0) {
        return 1;
    }
    d = -atan2(y, x) * (180.0 / PI) - start;
    while (d > 360.0) {
        d -= 360.0;
    }
    while (d < 0.0) {
        d += 360.0;
    }
    return extent >= 0 ? d <= extent : d - 360.0 >= extent;
}

/* 原点を中心とする弧と、水平(yが一定)または垂直な線分が交わるか。 */
static int AxisToArc(const Item *it, int vertical, double at, double a, double b, double rx, double ry)
{
    double t = vertical ? at / rx : at / ry, o = 1 - t * t, u, p;
    int k;
    if (o < 0) {
        return 0;
    }
    u = sqrt(o);
    p = u * (vertical ? ry : rx);
    for (k = 0; k < 2; k++, p = -p, u = -u) {
        int hit = vertical ? p > a && p < b : p >= a && p <= b;
        if (hit && (vertical ? AngleInRange(t, u, it->v.start, it->v.extent)
                             : AngleInRange(u, t, it->v.start, it->v.extent))) {
            return 1;
        }
    }
    return 0;
}

static int RectHitsArc(const Item *it, const double t[4], double rx, double ry)
{
    return AxisToArc(it, 0, t[1], t[0], t[2], rx, ry) || AxisToArc(it, 0, t[3], t[0], t[2], rx, ry) ||
           AxisToArc(it, 1, t[0], t[1], t[3], rx, ry) || AxisToArc(it, 1, t[2], t[1], t[3], rx, ry);
}

static double ArcToPoint(const Item *it, const double p[2])
{
    const double *v = it->xy, *o = it->u.arc.edge;
    double (*end)[2] = ((Item *)it)->u.arc.end;
    double mid[2], t1, t2, diff, d, e, width = CanvItem_Width(it), poly[8], pd;
    int in, filled, line = Drawn(it), wide = it->v.extent < -180.0 || it->v.extent > 180.0;

    mid[0] = (v[0] + v[2]) / 2.0;
    mid[1] = (v[1] + v[3]) / 2.0;
    t1 = v[3] - v[1];
    if (t1 != 0.0) {
        t1 = (p[1] - mid[1]) / t1;
    }
    t2 = v[2] - v[0];
    if (t2 != 0.0) {
        t2 = (p[0] - mid[0]) / t2;
    }
    diff = (t1 == 0.0 && t2 == 0.0 ? 0 : -atan2(t1, t2) * 180 / PI) - it->v.start;
    diff -= (int)(diff / 360.0) * 360.0;
    if (diff < 0) {
        diff += 360.0;
    }
    in = diff <= it->v.extent || (it->v.extent < 0 && diff - 360.0 >= it->v.extent);

    if (it->v.style == STYLE_ARC) {
        if (in) {
            return CanvGeom_OvalToPoint(v, width, 0, p);
        }
        d = Canv_Hypot(p[0] - end[0][0], p[1] - end[0][1]);
        e = Canv_Hypot(p[0] - end[1][0], p[1] - end[1][1]);
        return e < d ? e : d;
    }
    filled = CanvItem_Fill(it) != CANV_NONE || !line;
    if (!line) {
        width = 0.0;
    }
    if (it->v.style == STYLE_PIE) {
        d = width > 1.0 ? CanvGeom_PolygonToPoint(o, 6, p) : CanvGeom_LineToPoint(mid, end[0], p);
        e = width > 1.0 ? CanvGeom_PolygonToPoint(o + 12, 7, p) : CanvGeom_LineToPoint(mid, end[1], p);
        if (e < d) {
            d = e;
        }
        if (in && (e = CanvGeom_OvalToPoint(v, width, filled, p)) < d) {
            d = e;
        }
        return d;
    }
    d = width > 1.0 ? CanvGeom_PolygonToPoint(o, 7, p) : CanvGeom_LineToPoint(end[0], end[1], p);
    memcpy(poly, mid, sizeof mid);
    memcpy(poly + 2, end, sizeof(double) * 4);
    memcpy(poly + 6, mid, sizeof mid);
    pd = CanvGeom_PolygonToPoint(poly, 4, p);
    if (in) {
        if ((wide || pd > 0.0) && (e = CanvGeom_OvalToPoint(v, width, filled, p)) < d) {
            d = e;
        }
    } else if (wide && filled && pd < d) {
        d = pd;
    }
    return d;
}

static int ArcToArea(Item *it, const double r[4])
{
    const double *v = it->xy, *o = it->u.arc.edge;
    double (*end)[2] = ((Item *)it)->u.arc.end;
    double mid[2], t[4], width = CanvItem_Width(it), rx, ry, pt[7][2], a;
    int n = 0, i, inside, line = Drawn(it), filled = CanvItem_Fill(it) != CANV_NONE || !line;

    if (!line) {
        width = 0.0;
    }
    mid[0] = (v[0] + v[2]) / 2.0;
    mid[1] = (v[1] + v[3]) / 2.0;
    for (i = 0; i < 4; i++) {
        t[i] = r[i] - mid[i % 2];
    }
    rx = v[2] - mid[0] + width / 2.0;
    ry = v[3] - mid[1] + width / 2.0;

    /* 両端と、上下左右の頂点が全て中か、全て外かを調べる。 */
    a = -it->v.start * (PI / 180.0);
    for (i = 0; i < 2; i++, a += -it->v.extent * (PI / 180.0)) {
        pt[n][0] = rx * cos(a);
        pt[n++][1] = ry * sin(a);
    }
    if (it->v.style == STYLE_PIE && it->v.extent < 180.0) {
        pt[n][0] = 0;
        pt[n++][1] = 0;
    }
    if (ArcCovers(it, 0)) {
        pt[n][0] = rx;
        pt[n++][1] = 0;
    }
    if (ArcCovers(it, 90)) {
        pt[n][0] = 0;
        pt[n++][1] = -ry;
    }
    if (ArcCovers(it, 180)) {
        pt[n][0] = -rx;
        pt[n++][1] = 0;
    }
    if (ArcCovers(it, 270)) {
        pt[n][0] = 0;
        pt[n++][1] = ry;
    }
#define IN(q) ((q)[0] > t[0] && (q)[0] < t[2] && (q)[1] > t[1] && (q)[1] < t[3])
    inside = IN(pt[0]);
    for (i = 1; i < n; i++) {
        if (IN(pt[i]) != inside) {
            return 0;
        }
    }
#undef IN
    if (inside) {
        return 1;
    }

    if (it->v.style == STYLE_PIE) {
        if (width >= 1.0) {
            if (CanvGeom_PolygonToArea(o, 6, r) != -1 || CanvGeom_PolygonToArea(o + 12, 7, r) != -1) {
                return 0;
            }
        } else if (CanvGeom_LineToArea(mid, end[0], r) != -1 || CanvGeom_LineToArea(mid, end[1], r) != -1) {
            return 0;
        }
    } else if (it->v.style == STYLE_CHORD) {
        if ((width >= 1.0 ? CanvGeom_PolygonToArea(o, 7, r) : CanvGeom_LineToArea(end[0], end[1], r)) != -1) {
            return 0;
        }
    }
    if (RectHitsArc(it, t, rx, ry)) {
        return 0;
    }
    if (width > 1.0 && !filled && RectHitsArc(it, t, rx - width, ry - width)) {
        return 0;
    }
    return ArcToPoint(it, r) == 0.0 ? 0 : -1;
}

/* 回転していないものとして、文字の並びまでの距離。 */
static double TextToPoint(const Item *it, const double p[2])
{
    double px = p[0] - it->u.text.origin[0], py = p[1] - it->u.text.origin[1], s = it->u.text.sine,
           c = it->u.text.cosine;
    int x = (int)(px * c - py * s), y = (int)(py * c + px * s), i, best = 0;
    if (CanvItem_State(it) == STATE_HIDDEN || !Drawn(it) || !*it->o.text) {
        return 1.0e36;
    }
    for (i = 0; i < it->u.text.tl.count; i++) {
        int x1 = (int)CanvItem_LineX(it, i), x2 = x1 + it->u.text.tl.lines[i].width * canvCellW;
        int y1 = i * canvCellH, y2 = y1 + canvCellH, dx, dy, d;
        dx = x < x1 ? x1 - x : x >= x2 ? x - x2 + 1 : 0;
        dy = y < y1 ? y1 - y : y >= y2 ? y - y2 + 1 : 0;
        if (!dx && !dy) {
            return 0;
        }
        d = (int)Canv_Hypot(dx, dy);
        if (d < best || !best) {
            best = d;
        }
    }
    return best;
}

static int TextToArea(const Item *it, const double r[4])
{
    double s = it->u.text.sine, c = it->u.text.cosine, *o = (double *)it->u.text.origin, poly[10];
    int i, k, state = -2;
    for (i = 0; i < it->u.text.tl.count; i++) {
        double x1 = CanvItem_LineX(it, i), x2 = x1 + it->u.text.tl.lines[i].width * canvCellW;
        double y1 = i * canvCellH, y2 = y1 + canvCellH;
        int now;
        if (x1 == x2) {
            continue;
        }
        for (k = 0; k < 5; k++) {
            double x = k == 1 || k == 2 ? x2 : x1, y = k == 2 || k == 3 ? y2 : y1;
            poly[2 * k] = o[0] + x * c + y * s;
            poly[2 * k + 1] = o[1] + y * c - x * s;
        }
        if (s == 0 && c == 1) {        /* 辺が接するだけなら、重ならない */
            now = r[2] <= poly[0] || r[0] >= poly[4] || r[3] <= poly[1] || r[1] >= poly[5]   ? -1
                  : r[0] <= poly[0] && r[1] <= poly[1] && r[2] >= poly[4] && r[3] >= poly[5] ? 1
                                                                                             : 0;
        } else {
            now = CanvGeom_PolygonToArea(poly, 5, r);
        }
        if (now == 0 || (state != -2 && now != state)) {
            return 0;
        }
        state = now;
    }
    return state == -2 ? -1 : state;
}

static double BoxDistance(const Item *it, const double p[2], int window)
{
    double dx = p[0] < it->x1 ? it->x1 - p[0] : p[0] > it->x2 ? p[0] - it->x2 : 0;
    double dy = p[1] < it->y1 ? it->y1 - p[1] : p[1] > it->y2 ? p[1] - it->y2 : 0;
    if (window && p[0] >= it->x2) {
        dx = p[0] + 1 - it->x2;
    }
    if (window && p[1] >= it->y2) {
        dy = p[1] + 1 - it->y2;
    }
    return Canv_Hypot(dx, dy);
}

static double RectToPoint(const Item *it, const double p[2])
{
    const double *v = it->xy;
    double width = CanvItem_Width(it), half = Drawn(it) ? width / 2.0 : 0;
    double x1 = v[0] - half, y1 = v[1] - half, x2 = v[2] + half, y2 = v[3] + half, dx, dy;
    if (p[0] >= x1 && p[0] < x2 && p[1] >= y1 && p[1] < y2) {
        if (CanvItem_Fill(it) != CANV_NONE || !Drawn(it)) {
            return 0.0;
        }
        dx = fmin(p[0] - x1, x2 - p[0]);
        dy = fmin(p[1] - y1, y2 - p[1]);
        return fmax(fmin(dx, dy) - width, 0.0);
    }
    dx = p[0] < x1 ? x1 - p[0] : p[0] > x2 ? p[0] - x2 : 0;
    dy = p[1] < y1 ? y1 - p[1] : p[1] > y2 ? p[1] - y2 : 0;
    return Canv_Hypot(dx, dy);
}

static double LineToPoint(const Item *it, const double p[2])
{
    double width = fmax(CanvItem_Width(it), 1.0), best = 1.0e36, *v;
    int n, owned, k;
    if (!it->n || it->v.state == STATE_HIDDEN) {
        return best;
    }
    if (it->n == 1) {
        return fmax(Canv_Hypot(it->xy[0] - p[0], it->xy[1] - p[1]) - width / 2.0, 0);
    }
    v = CanvItem_Path(it, &n, &owned);
    best = CanvGeom_ThickToPoint(v, n, width, it->v.cap, it->v.join, best, p);
    if (owned) {
        ckfree((char *)v);
    }
    for (k = 0; k < 2; k++) {
        if (it->u.line.has[k]) {
            best = fmin(best, CanvGeom_PolygonToPoint(it->u.line.tip[k], ARROW_POINTS, p));
        }
    }
    return best;
}

static double PolygonToPoint(const Item *it, const double p[2])
{
    double width = CanvItem_Width(it), best, *v;
    int n, owned, join = it->v.join;
    if (!it->n) {
        return 1.0e36;
    }
    v = CanvItem_Path(it, &n, &owned);
    best = CanvGeom_PolygonToPoint(v, n, p);
    if (best > 0.0 && Drawn(it)) {
        if (join == JOIN_ROUND) {
            best = fmax(best - width / 2.0, 0.0);
        }
        if (best > 0.0 && width > 1) {
            best = CanvGeom_ThickToPoint(v, n, width, join == JOIN_ROUND ? CAP_ROUND : CAP_BUTT, join, best, p);
        }
    }
    if (owned) {
        ckfree((char *)v);
    }
    return best;
}

double CanvItem_ToPoint(Item *it, const double p[2])
{
    switch (it->kind) {
    case K_LINE:
        return LineToPoint(it, p);
    case K_POLYGON:
        return PolygonToPoint(it, p);
    case K_RECT:
        return RectToPoint(it, p);
    case K_OVAL: {
        int line = Drawn(it);
        return CanvGeom_OvalToPoint(it->xy, line ? CanvItem_Width(it) : 0.0, !line || CanvItem_Fill(it) != CANV_NONE,
                                    p);
    }
    case K_ARC:
        return ArcToPoint(it, p);
    case K_TEXT:
        return TextToPoint(it, p);
    case K_WINDOW:
        return BoxDistance(it, p, 1);
    default:
        return BoxDistance(it, p, 0);
    }
}

static int RectToArea(const Item *it, const double r[4])
{
    const double *v = it->xy;
    double h = Drawn(it) ? CanvItem_Width(it) / 2.0 : 0.0;
    if (r[2] <= v[0] - h || r[0] >= v[2] + h || r[3] <= v[1] - h || r[1] >= v[3] + h) {
        return -1;
    }
    if (CanvItem_Fill(it) == CANV_NONE && Drawn(it) && r[0] >= v[0] + h && r[1] >= v[1] + h && r[2] <= v[2] - h &&
        r[3] <= v[3] - h) {
        return -1;
    }
    return r[0] <= v[0] - h && r[1] <= v[1] - h && r[2] >= v[2] + h && r[3] >= v[3] + h;
}

static int OvalToArea(const Item *it, const double r[4])
{
    const double *v = it->xy;
    double h = Drawn(it) ? CanvItem_Width(it) / 2.0 : 0.0, o[4];
    int state, i, j;
    o[0] = v[0] - h;
    o[1] = v[1] - h;
    o[2] = v[2] + h;
    o[3] = v[3] + h;
    state = CanvGeom_OvalToArea(o, r);
    if (state == 0 && Drawn(it) && CanvItem_Fill(it) == CANV_NONE) {   /* 4隅が全て穴の中なら、重ならない */
        double cx = (v[0] + v[2]) / 2.0, cy = (v[1] + v[3]) / 2.0, rx = (v[2] - v[0]) / 2.0 - h,
               ry = (v[3] - v[1]) / 2.0 - h;
        for (i = 0; i < 4; i += 2) {
            for (j = 1; j < 4; j += 2) {
                double x = (r[i] - cx) / rx, y = (r[j] - cy) / ry;
                if (!(x * x + y * y < 1.0)) {
                    return state;
                }
            }
        }
        return -1;
    }
    return state;
}

static int PathToArea(const Item *it, const double r[4])
{
    double width = CanvItem_Width(it), *v, o[4];
    int n, owned, state, k, line = it->kind == K_LINE, join = it->v.join;
    if (CanvItem_State(it) == STATE_HIDDEN || it->n < (line ? 1 : 2)) {
        return -1;
    }
    if (it->n < (line ? 2 : 3)) {
        double h = line ? (width + 1.0) / 2.0 : width / 2.0;
        o[0] = it->xy[0] - h;
        o[1] = it->xy[1] - h;
        o[2] = it->xy[0] + h;
        o[3] = it->xy[1] + h;
        return CanvGeom_OvalToArea(o, r);
    }
    v = CanvItem_Path(it, &n, &owned);
    if (line) {
        state = v[0] >= r[0] && v[0] <= r[2] && v[1] >= r[1] && v[1] <= r[3] ? 1 : -1;
        state = CanvGeom_ThickToArea(v, n, fmax(width, 1.0), it->v.cap, it->v.join, state, r);
        for (k = 0; k < 2 && state; k++) {
            if (it->u.line.has[k] && CanvGeom_PolygonToArea(it->u.line.tip[k], ARROW_POINTS, r) != state) {
                state = 0;
            }
        }
    } else {
        state = CanvGeom_PolygonToArea(v, n, r);
        if (state && Drawn(it)) {
            state = CanvGeom_ThickToArea(v, n, width, join == JOIN_ROUND ? CAP_ROUND : CAP_BUTT, join, state, r);
        }
    }
    if (owned) {
        ckfree((char *)v);
    }
    return state;
}

int CanvItem_ToArea(Item *it, const double r[4])
{
    switch (it->kind) {
    case K_LINE:
    case K_POLYGON:
        return PathToArea(it, r);
    case K_RECT:
        return RectToArea(it, r);
    case K_OVAL:
        return OvalToArea(it, r);
    case K_ARC:
        return ArcToArea(it, r);
    case K_TEXT:
        return TextToArea(it, r);
    default:
        if (r[2] <= it->x1 || r[0] >= it->x2 || r[3] <= it->y1 || r[1] >= it->y2) {
            return -1;
        }
        return r[0] <= it->x1 && r[1] <= it->y1 && r[2] >= it->x2 && r[3] >= it->y2;
    }
}

/* ------------------------------------------------------------------ タグ */

int CanvItem_HasTag(const Item *it, const char *tag)
{
    int i;
    for (i = 0; i < it->nTags; i++) {
        if (it->tags[i] == tag) {
            return 1;
        }
    }
    return 0;
}

static void PushTag(Item *it, const char *tag)
{
    if (it->nTags % 4 == 0) {
        it->tags = (const char **)ckrealloc((char *)it->tags, sizeof(char *) * (size_t)(it->nTags + 4));
    }
    it->tags[it->nTags++] = tag;
}

void CanvItem_AddTag(Item *it, const char *tag)
{
    if (!CanvItem_HasTag(it, tag)) {
        PushTag(it, tag);
    }
}

void CanvItem_DropTag(Item *it, const char *tag)
{
    int i, n = 0;
    for (i = 0; i < it->nTags; i++) {
        if (it->tags[i] != tag) {
            it->tags[n++] = it->tags[i];
        }
    }
    it->nTags = n;
}

/* 今のタグを、オプションの値に写す。 */
static void SyncTags(Item *it)
{
    Tcl_Obj *l = Tcl_NewListObj(0, NULL);
    int i;
    for (i = 0; i < it->nTags; i++) {
        Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj(it->tags[i], -1));
    }
    Tcl_IncrRefCount(l);
    if (strcmp(Tcl_GetString(l), it->o.tags) != 0) {
        TuiSet_Override(&it->set, "-tags", Tcl_GetString(l));
    }
    Tcl_DecrRefCount(l);
}

/* -------------------------------------------------------- オプションの解釈 */

static int DoubleStr(Tcl_Interp *interp, const char *s, double *out)
{
    Tcl_Obj *o = Tcl_NewStringObj(s, -1);
    int code;
    Tcl_IncrRefCount(o);
    code = Canv_Coord(interp, o, out);
    Tcl_DecrRefCount(o);
    return code;
}

static int WidthStr(Tcl_Interp *interp, const char *s, double *out)
{
    if (DoubleStr(interp, s, out) != TCL_OK) {
        return TCL_ERROR;
    }
    if (*out >= 0) {
        return TCL_OK;
    }
    return Error(interp, Tcl_ObjPrintf("bad screen distance \"%s\"", s));
}

/* "5 3"のような数の並びか、"-."のような形。 */
static int DashStr(Tcl_Interp *interp, const char *s, Dash *d, double width)
{
    Tcl_Size n, i;
    const char **v;
    int x, w = width < 1 ? 1 : (int)(width + 0.5), k = 0;
    d->n = 0;
    if (!*s) {
        return TCL_OK;
    }
    if (strchr(".,-_", *s)) {
        for (; *s; s++) {
            const char *p = strchr(". , - _ ", *s);
            if (!p) {
                goto bad;
            }
            if (*s == ' ') {
                if (k) {
                    d->v[k - 1] = (unsigned char)(d->v[k - 1] + w + 1 > 255 ? 255 : d->v[k - 1] + w + 1);
                }
                continue;
            }
            if (k + 2 > MAX_DASH) {
                continue;
            }
            x = (*s == '.' ? 2 : *s == ',' ? 4 : *s == '-' ? 6 : 8) * w;
            d->v[k++] = (unsigned char)(x > 255 ? 255 : x);
            d->v[k++] = (unsigned char)(4 * w > 255 ? 255 : 4 * w);
        }
        d->n = k;
        return TCL_OK;
    }
    if (Tcl_SplitList(NULL, s, &n, &v) != TCL_OK) {
        goto bad;
    }
    for (i = 0; i < n; i++) {
        if (Tcl_GetInt(NULL, v[i], &x) != TCL_OK || x < 1 || x > 255) {
            Error(interp, Tcl_ObjPrintf("expected integer in the range 1..255 but got \"%s\"", v[i]));
            Tcl_Free((char *)v);
            return TCL_ERROR;
        }
        if (i < MAX_DASH) {
            d->v[k++] = (unsigned char)x;
        }
    }
    Tcl_Free((char *)v);
    d->n = k;
    return TCL_OK;
bad:
    return Error(interp, Tcl_ObjPrintf("bad dash list \"%s\": must be a list of integers or a format like \"-..\"", s));
}

static int ColorStr(Tcl_Interp *interp, const char *s, int surface, int *out)
{
    *out = CANV_NONE;
    if (!*s) {
        return TCL_OK;
    }
    if (TuiGet_Color(interp, s, out) != TCL_OK) {
        return TCL_ERROR;
    }
    if (surface && *out < 0 && strstr(s, "Text")) {
        *out = CANV_INK;
    }
    return TCL_OK;
}

/* namesの中から、略した形も含めて探す。無ければ-1。 */
static int Match(const char *const names[], const char *s)
{
    int i, hit = -1;
    size_t n = strlen(s);
    for (i = 0; names[i]; i++) {
        if (strncmp(names[i], s, n) != 0) {
            continue;
        }
        if (!names[i][n]) {
            return i;
        }
        if (hit < 0) {
            hit = i;
        }
    }
    return hit;
}

static int ShapeStr(Tcl_Interp *interp, const char *s, double shape[3])
{
    Tcl_Size n, i;
    const char **v;
    int ok;
    if (Tcl_SplitList(NULL, s, &n, &v) != TCL_OK) {
        goto bad;
    }
    ok = n == 3;
    for (i = 0; i < 3 && ok; i++) {
        ok = DoubleStr(NULL, v[i], &shape[i]) == TCL_OK;
    }
    Tcl_Free((char *)v);
    if (ok) {
        return TCL_OK;
    }
bad:
    return Error(interp, Tcl_ObjPrintf("bad arrow shape \"%s\": must be list with three numbers", s));
}

static void Canon(Item *it, const char *name, const char *now, const char *want)
{
    if (now && strcmp(now, want) != 0) {
        TuiSet_Override(&it->set, name, want);
    }
}

static void CanonDouble(Item *it, const char *name, const char *now, double v)
{
    char buf[TCL_DOUBLE_SPACE];
    Tcl_PrintDouble(NULL, v, buf);
    Canon(it, name, now, buf);
}

static void CanonInt(Item *it, const char *name, const char *now, int v)
{
    char buf[32];
    sprintf(buf, "%d", v);
    Canon(it, name, now, buf);
}

static double Mod360(double v)
{
    return v - (int)(v / 360.0) * 360.0;
}

static const char *const arrows[] = {"none", "first", "last", "both", NULL};
static const char *const caps[] = {"butt", "projecting", "round", NULL};
static const char *const joins[] = {"bevel", "miter", "round", NULL};
static const char *const styles[] = {"pieslice", "chord", "arc", NULL};
static const char *const smooths[] = {"0", "true", "raw", NULL};
static const char *const stateNames[] = {"", "normal", "disabled", "hidden"};

/* 失敗しうる解釈を先に済ませる。ここでは項目を変えない。 */
static int ParseVals(Tcl_Interp *interp, Item *it, ItemVals *v)
{
    const ItemOpts *o = &it->o;
    int k, b;
    memset(v, 0, sizeof *v);
    if (Canv_State(interp, o->state, &v->state, NULL) != TCL_OK) {
        if (interp) {
            Tcl_SetObjResult(interp,
                             Tcl_ObjPrintf("bad state value \"%s\": must be normal, hidden, or disabled", o->state));
        }
        return TCL_ERROR;
    }
    for (k = 0; k < 3; k++) {
        if (o->width[k] && WidthStr(interp, o->width[k], &v->width[k]) != TCL_OK) {
            return TCL_ERROR;
        }
        if (ColorStr(interp, o->line[k] ? o->line[k] : "", 0, &v->line[k]) != TCL_OK ||
            ColorStr(interp, o->fill[k] ? o->fill[k] : "", 1, &v->fill[k]) != TCL_OK ||
            DashStr(interp, o->dash[k] ? o->dash[k] : "", &v->dash[k], v->width[k]) != TCL_OK) {
            return TCL_ERROR;
        }
    }
    if (o->dashoffset && Canv_PixelStr(interp, o->dashoffset, &v->dashoffset) != TCL_OK) {
        return TCL_ERROR;
    }
    if (o->arrow && (v->arrow = Match(arrows, o->arrow)) < 0) {
        return Error(interp, Tcl_ObjPrintf("bad arrow spec \"%s\": must be none, first, last, or both", o->arrow));
    }
    if (o->arrowshape && ShapeStr(interp, o->arrowshape, v->shape) != TCL_OK) {
        return TCL_ERROR;
    }
    v->cap = CAP_BUTT;
    if (o->capstyle && (v->cap = Match(caps, o->capstyle)) < 0) {
        return Error(interp, Tcl_ObjPrintf("bad cap style \"%s\": must be butt, projecting, or round", o->capstyle));
    }
    v->join = JOIN_ROUND;
    if (o->joinstyle && (v->join = Match(joins, o->joinstyle)) < 0) {
        return Error(interp, Tcl_ObjPrintf("bad join style \"%s\": must be bevel, miter, or round", o->joinstyle));
    }
    if (o->style && (v->style = Match(styles, o->style)) < 0) {
        return Error(interp, Tcl_ObjPrintf("bad -style option \"%s\": must be arc, chord, or pieslice", o->style));
    }
    if (o->smooth && *o->smooth) {
        size_t n = strlen(o->smooth);
        if (strncmp("bezier", o->smooth, n) == 0) {
            v->smooth = SMOOTH_BEZIER;
        } else if (strncmp("raw", o->smooth, n) == 0) {
            v->smooth = SMOOTH_RAW;
        } else if (Tcl_GetBoolean(interp, o->smooth, &b) != TCL_OK) {
            return TCL_ERROR;
        } else {
            v->smooth = b ? SMOOTH_BEZIER : SMOOTH_NONE;
        }
    }
    v->steps = o->steps < 1 ? 1 : o->steps > 100 ? 100 : o->steps;
    v->start = Mod360(o->start);
    if (v->start < 0) {
        v->start += 360.0;
    }
    v->extent = Mod360(o->extent);
    v->angle = Canv_Mod(o->angle, 360.0);
    if (v->angle < 0.0) {
        v->angle += 360.0;
    }
    if (it->kind == K_WINDOW) {
        if (Canv_PixelStr(interp, o->wrap, &v->winW) != TCL_OK) {
            return TCL_ERROR;
        }
        if (Canv_PixelStr(interp, o->height, &v->winH) != TCL_OK) {
            return TCL_ERROR;
        }
    } else if (o->wrap && Canv_PixelStr(interp, o->wrap, &v->wrap) != TCL_OK) {
        return TCL_ERROR;
    }
    return TCL_OK;
}

/* 略した形や単位付きの値を、Tkと同じ形に直して覚える。 */
static void Canonicalize(Item *it)
{
    static const char *const widths[] = {"-width", "-activewidth", "-disabledwidth"};
    const ItemOpts *o = &it->o;
    const ItemVals *v = &it->v;
    char buf[3 * 32];
    int k;
    for (k = 0; k < 3; k++) {
        CanonDouble(it, widths[k], o->width[k], v->width[k]);
    }
    Canon(it, "-state", o->state, stateNames[v->state]);
    if (o->arrow) {
        Canon(it, "-arrow", o->arrow, arrows[v->arrow]);
        Canon(it, "-capstyle", o->capstyle, caps[v->cap]);
        sprintf(buf, "%.5g %.5g %.5g", v->shape[0], v->shape[1], v->shape[2]);
        Canon(it, "-arrowshape", o->arrowshape, buf);
    }
    if (o->smooth) {
        Canon(it, "-joinstyle", o->joinstyle, joins[v->join]);
        Canon(it, "-smooth", o->smooth, smooths[v->smooth]);
        if (o->steps != v->steps) {
            CanonInt(it, "-splinesteps", "", v->steps);
        }
    }
    if (o->dashoffset) {
        CanonInt(it, "-dashoffset", o->dashoffset, v->dashoffset);
    }
    if (it->kind == K_ARC) {
        Canon(it, "-style", o->style, styles[v->style]);
        CanonDouble(it, "-start", "", v->start);
        CanonDouble(it, "-extent", "", v->extent);
    } else if (it->kind == K_TEXT) {
        CanonDouble(it, "-angle", "", v->angle);
        CanonInt(it, "-width", o->wrap, v->wrap);
    } else if (it->kind == K_WINDOW) {
        CanonInt(it, "-width", o->wrap, v->winW);
        CanonInt(it, "-height", o->height, v->winH);
    }
}

static void FreeBitmaps(Bitmap b[3])
{
    int k;
    for (k = 0; k < 3; k++) {
        if (b[k].bits) {
            ckfree((char *)b[k].bits);
        }
    }
}

/* 組み込みの名前は、大きさだけをTkに合わせ、文字で代用する。 */
static int LoadBitmap(Tcl_Interp *interp, const char *s, Bitmap *b)
{
    static const struct {
        const char *name;
        int w, h, glyph;
    } known[] = {{"error", 17, 17, 'X'},
                 {"gray75", 16, 16, 0x2593},
                 {"gray50", 16, 16, 0x2592},
                 {"gray25", 16, 16, 0x2591},
                 {"gray12", 16, 16, 0x2591},
                 {"hourglass", 19, 21, 0x231B},
                 {"info", 8, 21, 'i'},
                 {"questhead", 20, 22, '?'},
                 {"question", 17, 27, '?'},
                 {"warning", 6, 19, '!'},
                 {NULL, 0, 0, 0}};

    int i;
    memset(b, 0, sizeof *b);
    if (!*s) {
        return TCL_OK;
    }
    if (*s == '@') {
        if (TuiImgFile_ReadXbm(interp, s + 1, &b->w, &b->h, &b->bits)) {
            return TCL_OK;
        }
        return Error(interp, Tcl_ObjPrintf("error reading bitmap file \"%s\"", s + 1));
    }
    for (i = 0; known[i].name; i++) {
        if (strcmp(known[i].name, s) == 0) {
            b->w = known[i].w;
            b->h = known[i].h;
            b->glyph = known[i].glyph;
            return TCL_OK;
        }
    }
    return Error(interp, Tcl_ObjPrintf("bitmap \"%s\" not defined", s));
}

static int SetWindow(Tcl_Interp *interp, Item *it, Win *win)
{
    Win *canvas = it->c->win, *old = it->u.window.win, *p;
    if (win == old) {
        return TCL_OK;
    }
    if (win) {
        int bad = win == canvas || (win->flags & WF_TOPLEVEL);
        for (p = canvas; !bad && p != win->parent; p = p->parent) {
            bad = !p || (p->flags & WF_TOPLEVEL);
        }
        if (bad) {
            return Error(interp, Tcl_ObjPrintf("can't use %s in a window item of this canvas", win->path));
        }
        /* 同じcanvasのほかの項目が使っていれば、そちらからは外れる。 */
        if (win->mgr == MGR_CONTAINER && win->master == canvas) {
            TuiGeom_Forget(win);
        }
        if (TuiGeom_Manage(interp, win, canvas, MGR_CONTAINER) != TCL_OK) {
            return TCL_ERROR;
        }
    }
    it->u.window.win = win;
    it->c->nWindows += !!win - !!old;
    if (old) {
        TuiGeom_Forget(old);
    }
    return TCL_OK;
}

static void ClampSelection(Item *it)
{
    Canvas *c = it->c;
    int n = it->u.text.chars;
    if (c->selItem == it) {
        if (c->selFirst >= n) {
            c->selItem = NULL;
        } else {
            if (c->selLast >= n) {
                c->selLast = n - 1;
            }
            if (c->anchorItem == it && c->selAnchor >= n) {
                c->selAnchor = n - 1;
            }
        }
    }
    if (it->u.text.insert > n) {
        it->u.text.insert = n;
    }
}

static int Applied(Tcl_Interp *interp, void *cd)
{
    Item *it = (Item *)cd;
    ItemVals v;
    Bitmap bitmaps[3];
    Win *win = NULL;
    Tcl_Size n, i;
    const char **tags;
    int k;

    if (ParseVals(interp, it, &v) != TCL_OK) {
        return TCL_ERROR;
    }
    if (it->kind == K_WINDOW && *it->o.window && !(win = TuiWin_Find(it->c->win->app, it->o.window))) {
        return Error(interp, Tcl_ObjPrintf("bad window path name \"%s\"", it->o.window));
    }
    if (Tcl_SplitList(interp, it->o.tags, &n, &tags) != TCL_OK) {
        return TCL_ERROR;
    }
    if (it->kind == K_BITMAP) {
        memset(bitmaps, 0, sizeof bitmaps);
        for (k = 0; k < 3; k++) {
            if (LoadBitmap(interp, it->o.image[k], &bitmaps[k]) != TCL_OK) {
                goto fail;
            }
        }
    }
    if (it->kind == K_WINDOW && SetWindow(interp, it, win) != TCL_OK) {
        goto fail;
    }

    /* ここから先は失敗しない。 */
    if (it->kind == K_BITMAP) {
        FreeBitmaps(it->u.bitmap);
        memcpy(it->u.bitmap, bitmaps, sizeof bitmaps);
    }
    it->v = v;
    it->nTags = 0;
    for (i = 0; i < n; i++) {
        PushTag(it, CanvTag(it->c, tags[i]));
    }
    Tcl_Free((char *)tags);
    Canonicalize(it);
    if (it->kind == K_LINE && it->xy && CanvItem_State(it) != STATE_HIDDEN) {
        SetArrows(it);
    }
    if (it->kind == K_TEXT) {
        it->u.text.chars = TuiUtf_Count(it->o.text);
        it->u.text.sine = v.angle == 0 ? 0 : sin(v.angle * PI / 180.0);
        it->u.text.cosine = v.angle == 0 ? 1 : cos(v.angle * PI / 180.0);
        ClampSelection(it);
    }
    if (it->xy) {
        CanvItem_Bbox(it);
    }
    return TCL_OK;
fail:
    if (it->kind == K_BITMAP) {
        FreeBitmaps(bitmaps);
    }
    Tcl_Free((char *)tags);
    return TCL_ERROR;
}

int CanvItem_Configure(Tcl_Interp *interp, Item *it, int objc, Tcl_Obj *const objv[], int *changed)
{
    int code;
    *changed = 0;
    SyncTags(it);
    code = TuiSet_Configure(interp, &it->set, objc, objv, Applied, it, changed);
    return code;
}

int CanvItem_Cget(Tcl_Interp *interp, Item *it, Tcl_Obj *name)
{
    SyncTags(it);
    return TuiSet_Cget(interp, &it->set, name);
}

/* -------------------------------------------------------------- 作成と削除 */

Item *CanvItem_New(Tcl_Interp *interp, Canvas *c, int kind, int id, int objc, Tcl_Obj *const objv[])
{
    Item *it = (Item *)ckalloc(sizeof *it);
    int i, changed;
    memset(it, 0, sizeof *it);
    it->c = c;
    it->kind = kind;
    it->id = id;
    /* 座標は、最初のオプションの手前まで。座標の数が決まっている種類でも、Tkと同じ所で区切る。 */
    for (i = kind == K_POLYGON ? 0 : 1; i < objc; i++) {
        const char *s = Tcl_GetString(objv[i]);
        if (s[0] == '-' && s[1] >= 'a' && s[1] <= 'z') {
            break;
        }
        if (IsPoint(it) && i == 2) {
            break;
        }
    }
    if ((i || kind != K_POLYGON) && SetCoords(interp, it, i, objv, 1) != TCL_OK) {
        goto fail;
    }
    if (!it->xy) {
        it->xy = (double *)ckalloc(sizeof(double) * 2);
    }
    /* 隠して作った図形でも、座標の順はそろえる。 */
    if ((kind == K_RECT || kind == K_OVAL || kind == K_ARC) && CanvItem_State(it) != STATE_HIDDEN) {
        Order(it->xy);
    }
    it->set.specs = canvTypes[kind].specs;
    it->set.recSize = sizeof it->o;
    it->set.rec = &it->o;
    it->set.state = &it->unused;
    if (TuiSet_Init(interp, &it->set) != TCL_OK) {
        goto fail;
    }
    if (objc - i == 1) {
        if (TuiSet_Cget(interp, &it->set, objv[i]) == TCL_OK) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("value for \"%s\" missing", Tcl_GetString(objv[i])));
        }
        goto fail;
    }
    if ((i < objc ? CanvItem_Configure(interp, it, objc - i, objv + i, &changed) : Applied(interp, it)) != TCL_OK) {
        goto fail;
    }
    return it;
fail:
    CanvItem_Free(it);
    return NULL;
}

void CanvItem_Free(Item *it)
{
    if (it->kind == K_WINDOW && it->u.window.win) {
        SetWindow(NULL, it, NULL);
    }
    if (it->kind == K_TEXT) {
        TuiText_Free(&it->u.text.tl);
    }
    if (it->kind == K_BITMAP) {
        FreeBitmaps(it->u.bitmap);
    }
    if (it->set.opts) {
        TuiSet_Free(&it->set);
    }
    if (it->xy) {
        ckfree((char *)it->xy);
    }
    if (it->tags) {
        ckfree((char *)it->tags);
    }
    ckfree((char *)it);
}

/* ------------------------------------------------------ 文字と点の出し入れ */

int CanvItem_HasIndex(const Item *it)
{
    return it->kind == K_TEXT || it->kind == K_LINE || it->kind == K_POLYGON;
}

/* 行に分けた文字のうち、指定した位置にあるもの。 */
static int CharAt(const Item *it, int x, int y)
{
    const TextLayout *tl = &it->u.text.tl;
    const TextLine *l;
    const char *s, *end;
    int row = y < 0 ? -1 : y / canvCellH, at;
    if (y < 0 || !tl->count) {
        return 0;
    }
    if (row >= tl->count) {
        return it->u.text.chars;
    }
    l = &tl->lines[row];
    at = (int)CanvItem_LineX(it, row);
    for (s = l->s, end = l->s + l->bytes; s < end;) {
        unsigned int cp;
        int n = TuiUtf_Next(s, end, &cp), w = TuiUtf_CharWidth(cp) * canvCellW;
        if (x < at + w) {
            break;
        }
        at += w;
        s += n;
    }
    {
        const char *p = it->o.text;
        int count = 0;
        unsigned int cp;
        while (p < s) {
            p += TuiUtf_Next(p, p + strlen(p), &cp);
            count++;
        }
        return count;
    }
}

static int PointStr(const char *s, double *x, double *y)
{
    char *end;
    *x = strtod(s, &end);
    if (end == s || *end != ',') {
        return 0;
    }
    s = end + 1;
    *y = strtod(s, &end);
    return end != s && !*end;
}

static int TextIndex(Tcl_Interp *interp, const Item *it, const char *s, Tcl_Obj *o, int *out)
{
    const Canvas *c = it->c;
    size_t n = strlen(s);
    double x, y;
    if (*s == 'e' && strncmp(s, "end", n) == 0) {
        *out = it->u.text.chars;
    } else if (*s == 'i' && strncmp(s, "insert", n) == 0) {
        *out = it->u.text.insert;
    } else if (*s == 's' && n >= 5 && (strncmp(s, "sel.first", n) == 0 || strncmp(s, "sel.last", n) == 0)) {
        if (c->selItem != it) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj("selection isn't in item", -1));
            Tcl_SetErrorCode(interp, "TK", "CANVAS", "UNSELECTED", (char *)NULL);
            return TCL_ERROR;
        }
        *out = strncmp(s, "sel.first", n) == 0 ? c->selFirst : c->selLast;
    } else if (*s == '@' && PointStr(s + 1, &x, &y)) {
        double px = Round(x) - (int)it->u.text.origin[0], py = Round(y) - (int)it->u.text.origin[1];
        double sn = it->u.text.sine, cs = it->u.text.cosine;
        *out = CharAt(it, (int)(px * cs - py * sn), (int)(py * cs + px * sn));
    } else if (*s != '@' && Tcl_GetIntFromObj(NULL, o, out) == TCL_OK) {
        *out = *out < 0 ? 0 : *out > it->u.text.chars ? it->u.text.chars : *out;
    } else {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad index \"%s\"", s));
        Tcl_SetErrorCode(interp, "TK", "CANVAS", "ITEM_INDEX", "TEXT", (char *)NULL);
        return TCL_ERROR;
    }
    return TCL_OK;
}

int CanvItem_Index(Tcl_Interp *interp, Item *it, Tcl_Obj *o, int *out)
{
    const char *s = Tcl_GetString(o);
    int count = 2 * (it->n - it->closed), i;
    double x, y, best = 1.0e36;
    if (it->kind == K_TEXT) {
        return TextIndex(interp, it, s, o, out);
    }
    if (*s == 'e' && strncmp(s, "end", strlen(s)) == 0) {
        *out = count;
        return TCL_OK;
    }
    if (*s == '@' && PointStr(s + 1, &x, &y)) {
        *out = 0;
        for (i = 0; i < it->n - (it->kind == K_POLYGON); i++) {
            double d = Canv_Hypot(it->xy[2 * i] - x, it->xy[2 * i + 1] - y);
            if (d < best) {
                best = d;
                *out = 2 * i;
            }
        }
        return TCL_OK;
    }
    if (*s != '@' && *s != 'e' && Tcl_GetIntFromObj(NULL, o, &i) == TCL_OK) {
        i &= -2;
        if (it->kind == K_LINE) {
            i = i < 0 ? 0 : i > count ? count : i;
        } else if (!count) {
            i = 0;
        } else {
            i = i > 0 ? (i - 2) % count + 2 : -(-i % count);
        }
        *out = i;
        return TCL_OK;
    }
    Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad index \"%s\"", s));
    Tcl_SetErrorCode(interp, "TK", "CANVAS", "ITEM_INDEX", it->kind == K_LINE ? "LINE" : "POLY", (char *)NULL);
    return TCL_ERROR;
}

static void TextInsert(Item *it, int at, const char *s)
{
    Canvas *c = it->c;
    int added = TuiUtf_Count(s);
    const char *text = it->o.text, *p;
    Tcl_DString ds;
    if (!*s) {
        return;
    }
    at = at < 0 ? 0 : at > it->u.text.chars ? it->u.text.chars : at;
    p = TuiUtf_At(text, at);
    Tcl_DStringInit(&ds);
    Tcl_DStringAppend(&ds, text, (Tcl_Size)(p - text));
    Tcl_DStringAppend(&ds, s, -1);
    Tcl_DStringAppend(&ds, p, -1);
    TuiSet_Override(&it->set, "-text", Tcl_DStringValue(&ds));
    Tcl_DStringFree(&ds);
    it->u.text.chars += added;
    if (c->selItem == it) {
        if (c->selFirst >= at) {
            c->selFirst += added;
        }
        if (c->selLast >= at) {
            c->selLast += added;
        }
        if (c->anchorItem == it && c->selAnchor >= at) {
            c->selAnchor += added;
        }
    }
    if (it->u.text.insert >= at) {
        it->u.text.insert += added;
    }
}

static void TextDelete(Item *it, int first, int last)
{
    Canvas *c = it->c;
    const char *text = it->o.text, *a, *b;
    Tcl_DString ds;
    int gone;
#define PULL(v)                                                                                                        \
    if ((v) > first) {                                                                                                 \
        (v) -= gone;                                                                                                   \
        if ((v) < first)                                                                                               \
            (v) = first;                                                                                               \
    }
    if (first < 0) {
        first = 0;
    }
    if (last >= it->u.text.chars) {
        last = it->u.text.chars - 1;
    }
    if (first > last) {
        return;
    }
    gone = last + 1 - first;
    a = TuiUtf_At(text, first);
    b = TuiUtf_At(a, gone);
    Tcl_DStringInit(&ds);
    Tcl_DStringAppend(&ds, text, (Tcl_Size)(a - text));
    Tcl_DStringAppend(&ds, b, -1);
    TuiSet_Override(&it->set, "-text", Tcl_DStringValue(&ds));
    Tcl_DStringFree(&ds);
    it->u.text.chars -= gone;
    if (c->selItem == it) {
        PULL(c->selFirst);
        if (c->selLast >= first) {
            c->selLast -= gone;
            if (c->selLast < first - 1) {
                c->selLast = first - 1;
            }
        }
        if (c->selFirst > c->selLast) {
            c->selItem = NULL;
        }
        if (c->anchorItem == it) {
            PULL(c->selAnchor);
        }
    }
    PULL(it->u.text.insert);
#undef PULL
}

/* 点の並びを作り直す。[at, at+cut)を除き、そこにaddを入れる。数は座標の個数。 */
static void Splice(Item *it, int at, int cut, const double *add, int nAdd)
{
    int len = 2 * (it->n - it->closed);
    double *v = (double *)ckalloc(sizeof(double) * (size_t)(len - cut + nAdd + 2));
    memcpy(v, it->xy, sizeof(double) * (size_t)at);
    if (nAdd) {
        memcpy(v + at, add, sizeof(double) * (size_t)nAdd);
    }
    memcpy(v + at + nAdd, it->xy + at + cut, sizeof(double) * (size_t)(len - at - cut));
    ckfree((char *)it->xy);
    it->xy = v;
    it->n = (len - cut + nAdd) / 2;
}

void CanvItem_Insert(Item *it, int at, Tcl_Obj *o)
{
    Tcl_Obj **v;
    Tcl_Size n, i;
    double *add;
    int len = 2 * (it->n - it->closed), wasClosed = it->closed;
    if (it->kind == K_TEXT) {
        Tcl_IncrRefCount(o);
        TextInsert(it, at, Tcl_GetString(o));
        Tcl_DecrRefCount(o);
        CanvItem_Bbox(it);
        return;
    }
    if (Tcl_ListObjGetElements(NULL, o, &n, &v) != TCL_OK || !n || n % 2) {
        return;
    }
    add = (double *)ckalloc(sizeof(double) * (size_t)n);
    for (i = 0; i < n; i++) {
        if (Tcl_GetDoubleFromObj(NULL, v[i], &add[i]) != TCL_OK) {
            ckfree((char *)add);
            return;
        }
    }
    if (it->kind == K_LINE) {
        if (it->n) {
            DropArrow(it, 0);
            DropArrow(it, 1);
        }
        at = at < 0 ? 0 : at > len ? len : at;
    } else if (len) {
        while (at > len) {
            at -= len;
        }
        while (at < 0) {
            at += len;
        }
    } else {
        at = 0;
    }
    Splice(it, at, 0, add, (int)n);
    ckfree((char *)add);
    if (it->kind == K_POLYGON) {
        /* 閉じるための点は、閉じていたものと閉じていなかったもので扱いが違う(1点だけの場合)。 */
        int m = it->n;
        Close(it, m);
        if (wasClosed && !it->closed && m == 1) {
            it->n = 1;
        }
    } else if (it->v.arrow != ARROW_NONE) {
        SetArrows(it);
    }
    CanvItem_Bbox(it);
}

void CanvItem_Delete(Item *it, int first, int last)
{
    int len = 2 * (it->n - it->closed), count;
    if (it->kind == K_TEXT) {
        TextDelete(it, first, last);
        CanvItem_Bbox(it);
        return;
    }
    if (it->kind == K_LINE) {
        first &= -2;
        last &= -2;
        if (first < 0) {
            first = 0;
        }
        if (last >= len) {
            last = len - 2;
        }
        if (first > last) {
            return;
        }
        DropArrow(it, 0);
        DropArrow(it, 1);
        Splice(it, first, last + 2 - first, NULL, 0);
        if (it->v.arrow != ARROW_NONE) {
            SetArrows(it);
        }
        CanvItem_Bbox(it);
        return;
    }
    if (!len) {
        return;
    }
    first = ((first % len) + len) % len & -2;
    last = ((last % len) + len) % len & -2;
    count = last + 2 - first;
    if (count <= 0) {
        count += len;
    }
    if (count >= len) {
        it->n = it->closed = 0;
    } else {
        if (last >= first) {
            Splice(it, first, count, NULL, 0);
        } else {                       /* 終わりから始めへ回り込む範囲 */
            it->n -= it->closed;
            it->closed = 0;
            Splice(it, first, len - first, NULL, 0);
            Splice(it, 0, last + 2, NULL, 0);
        }
        Close(it, it->n);
    }
    CanvItem_Bbox(it);
}
