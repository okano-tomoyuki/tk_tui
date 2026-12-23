/*
 * canvdraw.c -- canvasの項目をセルに描く
 *
 * 項目を後ろから順にcellsへ描き、最後に画面へ写す。1つのセルは、上下の面の色と、その上の文字
 * (点字の点、罫線、通常の文字のどれか1つ)からなる。
 *
 *   塗りつぶし          1セルを2x4の点に分けて形を求め、半分ずつの面の色にする
 *   斜めの線と曲線      点字
 *   水平・垂直の線      罫線。交わる所はつなぐ。太ければ面
 *
 * 面にすると消えるほど小さい図形は、点字で描く。
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "canvas.h"

enum { G_NONE, G_DOTS, G_BOX, G_CHAR };

enum { UP = 1, RIGHT = 2, DOWN = 4, LEFT = 8 };

typedef struct Cell {
    int up, lo, mid;               /* 面の色。midは、文字の背景に使う色 */
    int fg;
    unsigned ch;                   /* 点字の点、罫線の向き、または文字 */
    unsigned char glyph, attr, width, dashed;   /* widthは0、1、2。0は全角文字の右半分 */
} Cell;

static Cell *cells;
static unsigned char *mask;        /* 描いている図形の形。1セルにつき2x4の点 */
static int capacity, W, H;
static int mx0, my0, mx1, my1;     /* maskに点があるセルの範囲 */
static double ox, oy, dotW, dotH;  /* 表示範囲の左上と、点1つの大きさ */

static const unsigned char dotBits[4][2] = {{0x01, 0x08}, {0x02, 0x10}, {0x04, 0x20}, {0x40, 0x80}};

enum { UPPER = 0x1B, LOWER = 0xE4 };

void Canv_DrawFree(void)
{
    if (cells) {
        ckfree((char *)cells);
    }
    if (mask) {
        ckfree((char *)mask);
    }
    cells = NULL;
    mask = NULL;
    capacity = 0;
}

static int Int(double v)
{
    return v > 1e8 ? 100000000 : v < -1e8 ? -100000000 : (int)floor(v);
}

static int CellX(double x)
{
    return Int((x - ox) / canvCellW);
}

static int CellY(double y)
{
    return Int((y - oy) / canvCellH);
}

static int Bits(unsigned m)
{
    int n = 0;
    for (; m; m &= m - 1) {
        n++;
    }
    return n;
}

/* ------------------------------------------------------------------ セル */

static Cell *At(int x, int y)
{
    return x < 0 || y < 0 || x >= W || y >= H ? NULL : &cells[y * W + x];
}

/* 文字を消す。全角文字なら、もう半分も消す。 */
static void Clear(Cell *c)
{
    if (c->glyph == G_CHAR) {
        Cell *other = c->width == 2 ? c + 1 : c->width == 0 ? c - 1 : NULL;
        if (other) {
            other->glyph = G_NONE;
            other->width = 1;
        }
    }
    c->glyph = G_NONE;
    c->ch = 0;
    c->attr = 0;
    c->width = 1;
    c->dashed = 0;
}

/* mの点の範囲を、面として塗る。 */
static int Paint(Cell *c, unsigned m, int color)
{
    int up = Bits(m & UPPER) >= 2, lo = Bits(m & LOWER) >= 2;
    if (!up && !lo) {
        return 0;
    }
    if (up) {
        c->up = color;
    }
    if (lo) {
        c->lo = color;
    }
    if (up && lo) {
        Clear(c);
    } else if (c->glyph == G_DOTS) {
        c->ch &= (unsigned)~(up ? UPPER : LOWER);
    } else if (Bits(m) >= 4) {
        Clear(c);
    }
    if (c->glyph == G_DOTS && !c->ch) {
        Clear(c);
    }
    if (Bits(m) >= 4) {
        c->mid = color;
    }
    return 1;
}

static void Dots(Cell *c, unsigned m, int color)
{
    if (!m) {
        return;
    }
    if (c->glyph != G_DOTS) {
        Clear(c);
        c->glyph = G_DOTS;
    }
    c->ch |= m;
    c->fg = color;
}

static void Box(int x, int y, unsigned dirs, int color, int dashed)
{
    Cell *c = At(x, y);
    if (!c) {
        return;
    }
    if (c->glyph != G_BOX) {
        Clear(c);
        c->glyph = G_BOX;
        c->dashed = 1;
    }
    c->ch |= dirs;
    c->fg = color;
    if (!dashed) {
        c->dashed = 0;
    }
}

static void Char(int x, int y, unsigned ch, int color, int attr)
{
    Cell *c = At(x, y);
    int w = TuiUtf_CharWidth(ch);
    if (!w) {
        return;
    }
    if (w == 2 && (!c || x + 1 >= W)) {       /* 端で切れる全角文字は空白にする */
        if (!c) {
            c = At(x + 1, y);
            if (!c) {
                return;
            }
        }
        ch = ' ';
        w = 1;
    }
    if (!c) {
        return;
    }
    Clear(c);
    if (w == 2) {
        Clear(c + 1);
        c[1].glyph = G_CHAR;
        c[1].width = 0;
        c[1].mid = c->mid;
    }
    c->glyph = G_CHAR;
    c->ch = ch;
    c->fg = color;
    c->attr = (unsigned char)attr;
    c->width = (unsigned char)w;
}

/* ------------------------------------------------------------------ 形 */

static void BeginMask(void)
{
    mx0 = W;
    my0 = H;
    mx1 = my1 = -1;
}

static void Dot(int x, int y)
{
    int cx = x / 2, cy = y / 4;
    if (x < 0 || y < 0 || cx >= W || cy >= H) {
        return;
    }
    mask[cy * W + cx] |= dotBits[y % 4][x % 2];
    if (cx < mx0) {
        mx0 = cx;
    }
    if (cx > mx1) {
        mx1 = cx;
    }
    if (cy < my0) {
        my0 = cy;
    }
    if (cy > my1) {
        my1 = cy;
    }
}

static int DotX(double x)
{
    return Int((x - ox) / dotW);
}

static int DotY(double y)
{
    return Int((y - oy) / dotH);
}

/* maskの形を塗って、maskを空に戻す。dotsが2なら、点で埋まったセルだけを面にする。 */
static void EndMask(int color, int dots)
{
    int x, y, any = 0, pass;
    for (pass = 0; pass < 2; pass++) {
        for (y = my0; y <= my1; y++) {
            for (x = mx0; x <= mx1; x++) {
                unsigned m = mask[y * W + x];
                Cell *c = &cells[y * W + x];
                if (!m) {
                    continue;
                }
                if (dots && (dots == 1 || m != 0xFF)) {
                    Dots(c, m, color == CANV_INK ? TUI_DEFAULT_COLOR : color);
                    any = 1;
                } else {
                    any |= Paint(c, m, dots && color == TUI_DEFAULT_COLOR ? CANV_INK : color);
                }
            }
        }
        if (any) {
            break;
        }
        dots = 1;                  /* 面としては小さすぎた */
    }
    for (y = my0; y <= my1; y++) {
        if (mx1 >= mx0) {
            memset(mask + y * W + mx0, 0, (size_t)(mx1 - mx0 + 1));
        }
    }
}

static int CompareDouble(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

/* 閉じた点列の内側を、点の中心で判定する(奇数回の交差が内側)。 */
static void FillPath(const double *v, int n)
{
    double lo = v[1], hi = v[1], *cross;
    int i, y, y1;
    if (n < 3) {
        return;
    }
    for (i = 1; i < n; i++) {
        if (v[2 * i + 1] < lo) {
            lo = v[2 * i + 1];
        }
        if (v[2 * i + 1] > hi) {
            hi = v[2 * i + 1];
        }
    }
    cross = (double *)ckalloc(sizeof(double) * (size_t)(n + 1));
    y = DotY(lo) < 0 ? 0 : DotY(lo);
    y1 = DotY(hi) < H * 4 ? DotY(hi) : H * 4 - 1;
    for (; y <= y1; y++) {
        double at = oy + (y + 0.5) * dotH;
        int k = 0;
        for (i = 0; i < n; i++) {
            const double *a = v + 2 * i, *b = v + 2 * ((i + 1) % n);
            if ((a[1] <= at) != (b[1] <= at)) {
                cross[k++] = a[0] + (at - a[1]) * (b[0] - a[0]) / (b[1] - a[1]);
            }
        }
        qsort(cross, (size_t)k, sizeof(double), CompareDouble);
        for (i = 0; i + 1 < k; i += 2) {
            int x = -Int(-((cross[i] - ox) / dotW - 0.5)), end = -Int(-((cross[i + 1] - ox) / dotW - 0.5));
            if (x < 0) {
                x = 0;
            }
            if (end > W * 2) {
                end = W * 2;
            }
            for (; x < end; x++) {
                Dot(x, y);
            }
        }
    }
    ckfree((char *)cross);
}

static void FillRect(double x1, double y1, double x2, double y2, int color)
{
    double v[8];
    v[0] = v[6] = x1;
    v[2] = v[4] = x2;
    v[1] = v[3] = y1;
    v[5] = v[7] = y2;
    BeginMask();
    FillPath(v, 4);
    EndMask(color, 0);
}

/* 小さい図形。点を使わないと、形が分からない。 */
static int Tiny(double w, double h)
{
    return w <= canvCellW * 1.5 && h <= canvCellH * 0.75;
}

static void Surface(const double *v, int n, const double box[4], int color)
{
    BeginMask();
    FillPath(v, n);
    if (mx1 < 0) {
        Dot(DotX((box[0] + box[2]) / 2), DotY((box[1] + box[3]) / 2));
    }
    EndMask(color, Tiny(box[2] - box[0], box[3] - box[1]));
}

/* ------------------------------------------------------------------ 破線 */

typedef struct Pattern {
    double v[2 * MAX_DASH], total, at;
    int n;
} Pattern;

/* 点より細かい破線は、見えるところまで引き延ばす。 */
static void SetPattern(Pattern *p, const Item *it, double least)
{
    const Dash *d = CanvItem_Dash(it);
    double min = 1e9, scale;
    int i, n = d->n;
    p->n = 0;
    p->total = 0;
    p->at = 0;
    if (!n) {
        return;
    }
    for (i = 0; i < n; i++) {
        if (d->v[i] < min) {
            min = d->v[i];
        }
    }
    scale = min < least ? least / min : 1;
    p->n = n % 2 ? 2 * n : n;
    for (i = 0; i < p->n; i++) {
        p->total += p->v[i] = d->v[i % n] * scale;
    }
    p->at = it->v.dashoffset * scale;
}

static int IsOn(const Pattern *p, double dist)
{
    double t;
    int i;
    if (!p->n) {
        return 1;
    }
    t = Canv_Mod(dist + p->at, p->total);
    if (t < 0) {
        t += p->total;
    }
    for (i = 0; i < p->n; i++) {
        if (t < p->v[i]) {
            break;
        }
        t -= p->v[i];
    }
    return i % 2 == 0;
}

/* ------------------------------------------------------------ 斜めの線 */

/* 線分のうち、表示範囲(の少し外側まで)にかかる部分。無ければ0。 */
static int Clip(const double *a, const double *b, double margin, double *t0, double *t1)
{
    double lo[2], hi[2];
    int k;
    lo[0] = ox - margin;
    lo[1] = oy - margin;
    hi[0] = ox + W * canvCellW + margin;
    hi[1] = oy + H * canvCellH + margin;
    *t0 = 0;
    *t1 = 1;
    for (k = 0; k < 2; k++) {
        double d = b[k] - a[k], u, v;
        if (d == 0) {
            if (a[k] < lo[k] || a[k] > hi[k]) {
                return 0;
            }
            continue;
        }
        u = (lo[k] - a[k]) / d;
        v = (hi[k] - a[k]) / d;
        if (u > v) {
            double t = u;
            u = v;
            v = t;
        }
        if (u > *t0) {
            *t0 = u;
        }
        if (v < *t1) {
            *t1 = v;
        }
    }
    return *t0 <= *t1;
}

static void Segment(const double *a, const double *b, double width, const Pattern *p, double dist)
{
    double dx = b[0] - a[0], dy = b[1] - a[1], len = Canv_Hypot(dx, dy), t0, t1;
    int i, n, wide = width >= 1.5 * (dotW < dotH ? dotW : dotH) && width > 1;
    if (!Clip(a, b, width + dotW + dotH, &t0, &t1)) {
        return;
    }
    if (wide) {
        double half = width / 2, x0 = a[0] + dx * t0, x1 = a[0] + dx * t1, y0 = a[1] + dy * t0, y1 = a[1] + dy * t1;
        int x, y, ya = DotY(fmin(y0, y1) - half), yb = DotY(fmax(y0, y1) + half);
        int xa = DotX(fmin(x0, x1) - half), xb = DotX(fmax(x0, x1) + half);
        if (xa < 0) {
            xa = 0;
        }
        if (ya < 0) {
            ya = 0;
        }
        if (xb > 2 * W - 1) {
            xb = 2 * W - 1;
        }
        if (yb > 4 * H - 1) {
            yb = 4 * H - 1;
        }
        for (y = ya; y <= yb; y++) {
            for (x = xa; x <= xb; x++) {
                double px = ox + (x + 0.5) * dotW - a[0], py = oy + (y + 0.5) * dotH - a[1];
                double t = len > 0 ? (px * dx + py * dy) / (len * len) : 0;
                t = t < 0 ? 0 : t > 1 ? 1 : t;
                if (Canv_Hypot(px - t * dx, py - t * dy) <= half && IsOn(p, dist + t * len)) {
                    Dot(x, y);
                }
            }
        }
        return;
    }
    n = (int)ceil(fmax(fabs(dx) / dotW, fabs(dy) / dotH) * (t1 - t0));
    for (i = 0; i <= n; i++) {
        double t = t0 + (n ? (t1 - t0) * i / n : 0);
        if (IsOn(p, dist + t * len)) {
            Dot(DotX(a[0] + dx * t), DotY(a[1] + dy * t));
        }
    }
}

static void Trace(const double *v, int n, double width, const Pattern *p)
{
    double dist = 0;
    int i;
    if (n == 1) {
        Segment(v, v, width, p, 0);
    }
    for (i = 0; i + 1 < n; i++) {
        const double *a = v + 2 * i, *b = a + 2;
        Segment(a, b, width, p, dist);
        dist += Canv_Hypot(b[0] - a[0], b[1] - a[1]);
    }
}

/* ------------------------------------------------------- 水平・垂直の線 */

/* 太い線は面にする。 */
static int Thick(double width)
{
    return width > 1 && width >= canvCellW && width >= canvCellH / 2;
}

static int Aligned(const double *a, const double *b)
{
    return fabs(a[0] - b[0]) <= 0.5 || fabs(a[1] - b[1]) <= 0.5;
}

/* 1セルに満たない線分。目盛りのように、既にある罫線に付くものは、枝として描く。 */
static int Tick(const double *a, const double *b, int color)
{
    int vertical = fabs(a[0] - b[0]) <= 0.5, x = CellX((a[0] + b[0]) / 2), y = CellY((a[1] + b[1]) / 2);
    Cell *c;
    double lo, hi;
    unsigned dirs = 0;
    int k;
    for (k = 0; k < 2; k++) {      /* 端が隣のセルにあることもある */
        const double *e = k ? b : a;
        if ((c = At(CellX(e[0]), CellY(e[1]))) != NULL && c->glyph == G_BOX) {
            x = CellX(e[0]);
            y = CellY(e[1]);
            break;
        }
    }
    if (k == 2) {
        return 0;
    }
    lo = vertical ? (fmin(a[1], b[1]) - oy) / canvCellH - y : (fmin(a[0], b[0]) - ox) / canvCellW - x;
    hi = vertical ? (fmax(a[1], b[1]) - oy) / canvCellH - y : (fmax(a[0], b[0]) - ox) / canvCellW - x;
    if (0.5 - lo >= 0.25 || hi <= 0.5) {
        dirs |= vertical ? UP : LEFT;
    }
    if (hi - 0.5 >= 0.25 || lo >= 0.5) {
        dirs |= vertical ? DOWN : RIGHT;
    }
    /* 片側だけに長く伸びているなら、そちらの枝だけにする。 */
    if (dirs == (vertical ? (UP | DOWN) : (LEFT | RIGHT)) && (0.5 - lo) * 2 < hi - 0.5) {
        dirs = vertical ? DOWN : RIGHT;
    } else if (dirs == (vertical ? (UP | DOWN) : (LEFT | RIGHT)) && (hi - 0.5) * 2 < 0.5 - lo) {
        dirs = vertical ? UP : LEFT;
    }
    Box(x, y, dirs, color, 0);
    return 1;
}

/* 罫線を引く。両端のセルには、線のある側の枝だけを付ける。 */
static void Rule(int x0, int y0, int x1, int y1, int color, const Pattern *p, double *dist)
{
    int dx = x1 > x0   ? 1
             : x1 < x0 ? -1
                       : 0,
        dy = y1 > y0   ? 1
             : y1 < y0 ? -1
                       : 0,
        n = dx ? abs(x1 - x0) : abs(y1 - y0), i;
    unsigned to = dx > 0   ? RIGHT
                  : dx < 0 ? LEFT
                  : dy > 0 ? DOWN
                           : UP,
             from = dx > 0   ? LEFT
                    : dx < 0 ? RIGHT
                    : dy > 0 ? UP
                             : DOWN;
    double step = dx ? canvCellW : canvCellH;
    int fine = p->n && p->total < 2 * step, first = 0, last = n;
    if (dx ? (y0 < 0 || y0 >= H) : (x0 < 0 || x0 >= W)) {
        *dist += n * step;
        return;
    }
    if (dx) {                      /* 画面の外は飛ばす */
        first = dx > 0 ? -x0 : x0 - (W - 1);
        last = dx > 0 ? W - 1 - x0 : x0;
    } else if (dy) {
        first = dy > 0 ? -y0 : y0 - (H - 1);
        last = dy > 0 ? H - 1 - y0 : y0;
    }
    if (first < 0) {
        first = 0;
    }
    if (last > n) {
        last = n;
    }
    for (i = first; i <= last; i++) {
        unsigned dirs = (i < n ? to : 0) | (i > 0 ? from : 0);
        if (p->n && !fine && !IsOn(p, *dist + i * step)) {
            continue;
        }
        Box(x0 + i * dx, y0 + i * dy, dirs, color, fine);
    }
    *dist += n * step;
}

static void ArrowHead(const Item *it, int k, int *x, int *y)
{
    /* 先端は隣の図形の枠に接していることが多いので、少し手前のセルに置く。 */
    const double *t = it->u.line.tip[k], *e = it->xy + (k ? 2 * (it->n - 1) : 0);
    double dx = t[0] - e[0], dy = t[1] - e[1], len = Canv_Hypot(dx, dy),
           back = fmin(it->v.shape[0] / 2, canvCellW * 0.49);
    if (len > 0) {
        dx /= len;
        dy /= len;
    }
    *x = CellX(t[0] - dx * back);
    *y = CellY(t[1] - dy * back);
}

/* 全ての線分が水平か垂直な線を描く。斜めの部分があるか、短すぎれば0を返す。 */
static int Straight(const Item *it, const double *v, int n, double width, int color, int closed)
{
    Pattern p;
    double dist = 0;
    int i, k, thick = Thick(width), shortest = 1, px = 0, py = 0;
    if (n < 2) {
        return 0;
    }
    for (i = 0; i + 1 < n; i++) {
        const double *a = v + 2 * i, *b = a + 2;
        if (!Aligned(a, b)) {
            return 0;
        }
        if (fabs(a[0] - b[0]) >= canvCellW || fabs(a[1] - b[1]) >= canvCellH) {
            shortest = 0;
        }
    }
    SetPattern(&p, it, 1);
    if (shortest && !thick) {
        return n == 2 && !closed && !p.n && Tick(v, v + 2, color);
    }
    if (thick) {
        double h = width / 2;
        for (i = 0; i + 1 < n; i++) {
            const double *a = v + 2 * i, *b = a + 2;
            double e0 = i || closed ? h : 0, e1 = i + 2 < n || closed ? h : 0,
                   len = Canv_Hypot(b[0] - a[0], b[1] - a[1]), at, next;
            int hor = fabs(a[1] - b[1]) <= 0.5;
            double s = hor ? (b[0] < a[0] ? -1 : 1) : (b[1] < a[1] ? -1 : 1);
            for (at = 0; at < len; at = next) {       /* 破線は、見える部分ごとに塗る */
                double u, w;
                next = len;
                if (p.n && p.total > 0) {
                    double grain = fmin(canvCellW, canvCellH / 2.0);
                    if (len / grain > 4000) {
                        p.n = 0;
                    } else {
                        next = fmin(len, at + grain);
                    }
                    if (p.n && !IsOn(&p, dist + at)) {
                        continue;
                    }
                }
                u = (hor ? a[0] : a[1]) + s * (at - (at == 0 ? e0 : 0));
                w = (hor ? a[0] : a[1]) + s * (next + (next == len ? e1 : 0));
                if (hor) {
                    FillRect(fmin(u, w), a[1] - h, fmax(u, w), a[1] + h, color == TUI_DEFAULT_COLOR ? CANV_INK : color);
                } else {
                    FillRect(a[0] - h, fmin(u, w), a[0] + h, fmax(u, w), color == TUI_DEFAULT_COLOR ? CANV_INK : color);
                }
            }
            dist += len;
        }
        return it->kind != K_LINE || !(it->u.line.has[0] || it->u.line.has[1]) ? 1 : 2;
    }
    for (i = 0; i + 1 < n; i++) {
        int x0 = CellX(v[2 * i]), y0 = CellY(v[2 * i + 1]), x1 = CellX(v[2 * i + 2]), y1 = CellY(v[2 * i + 3]);
        if (i) {
            x0 = px;
            y0 = py;
        }
        if (it->kind == K_LINE && i == 0 && it->u.line.has[0]) {
            ArrowHead(it, 0, &x0, &y0);
        }
        if (it->kind == K_LINE && i == n - 2 && it->u.line.has[1]) {
            ArrowHead(it, 1, &x1, &y1);
        }
        /* わずかな傾きは無視し、長い方の向きにそろえる。 */
        if (x0 != x1 && y0 != y1) {
            if (fabs(v[2 * i] - v[2 * i + 2]) > fabs(v[2 * i + 1] - v[2 * i + 3])) {
                y1 = y0;
            } else {
                x1 = x0;
            }
        }
        if (x0 != x1 || y0 != y1) {
            Rule(x0, y0, x1, y1, color, &p, &dist);
        } else if (n == 2) {
            Box(x0, y0, fabs(v[0] - v[2]) > fabs(v[1] - v[3]) ? LEFT | RIGHT : UP | DOWN, color, 0);
        }
        px = x1;
        py = y1;
    }
    if (it->kind == K_LINE) {
        for (k = 0; k < 2; k++) {
            if (it->u.line.has[k]) {
                const double *t = it->u.line.tip[k], *e = it->xy + (k ? 2 * (it->n - 1) : 0);
                double dx = t[0] - e[0], dy = t[1] - e[1];
                int x, y;
                ArrowHead(it, k, &x, &y);
                Char(x, y, fabs(dx) > fabs(dy) ? (dx > 0 ? 0x25B8 : 0x25C2) : (dy > 0 ? 0x25BE : 0x25B4), color, 0);
            }
        }
    }
    return 1;
}

/* 輪郭と線。curveは、曲線を展開した点列であることを示す。 */
static void Stroke(const Item *it, const double *v, int n, int closed, int curve)
{
    double width = CanvItem_Width(it);
    int color = CanvItem_Line(it), k, i, done;
    Pattern p;
    if (color == CANV_NONE || n < 1) {
        return;
    }
    done = curve ? 0 : Straight(it, v, n, width, color, closed);
    if (done == 1) {
        return;
    }
    SetPattern(&p, it, fmin(dotW, dotH));
    BeginMask();
    if (!done) {
        Trace(v, n, width, &p);
    }
    if (it->kind == K_LINE) {
        for (k = 0; k < 2; k++) {
            const double *t = it->u.line.tip[k];
            if (!it->u.line.has[k]) {
                continue;
            }
            p.n = 0;
            FillPath(t, ARROW_POINTS - 1);
            for (i = 0; i < 2; i++) {
                Segment(t, i ? t + 8 : t + 2, 1, &p, 0);
            }
        }
    }
    EndMask(color, 2);
}

/* ------------------------------------------------------------------ 項目 */

static void DrawRect(const Item *it)
{
    const double *v = it->xy;
    double p[10], width = CanvItem_Width(it);
    int fill = CanvItem_Fill(it), line = CanvItem_Line(it);
    int x1 = CellX(v[0]), y1 = CellY(v[1]), x2 = CellX(v[2]), y2 = CellY(v[3]), x, y, framed = x1 < x2 && y1 < y2;
    p[0] = p[6] = p[8] = v[0];
    p[2] = p[4] = v[2];
    p[1] = p[3] = p[9] = v[1];
    p[5] = p[7] = v[3];
    if (fill != CANV_NONE) {
        if (line != CANV_NONE && framed && !Thick(width)) {
            /* 枠のセルも同じ色で塗り、形を枠にそろえる。 */
            for (y = y1 < 0 ? 0 : y1; y <= y2 && y < H; y++) {
                for (x = x1 < 0 ? 0 : x1; x <= x2 && x < W; x++) {
                    Paint(At(x, y), 0xFF, fill);
                }
            }
        } else {
            Surface(p, 4, v, fill);
            if (!framed) {
                return;   /* 枠を描くと、中が見えなくなる */
            }
        }
    }
    if (line == CANV_NONE) {
        return;
    }
    Stroke(it, p, 5, 1, !framed && !Thick(width));
}

/* 楕円の弧を点列にする。角度はTkと同じく、3時の位置から反時計回りの度。 */
static int ArcPath(const double *b, double start, double extent, double *out, int max)
{
    double rx = (b[2] - b[0]) / 2, ry = (b[3] - b[1]) / 2, cx = b[0] + rx, cy = b[1] + ry;
    int i, n = (int)(fmin((rx / dotW + ry / dotH) * 2, 1000) * fabs(extent) / 360) + 8;
    if (n > max - 1) {
        n = max - 1;
    }
    for (i = 0; i <= n; i++) {
        double a = (start + extent * i / n) * PI / 180;
        out[2 * i] = cx + rx * cos(a);
        out[2 * i + 1] = cy - ry * sin(a);
    }
    return n + 1;
}

enum { MAX_ARC = 720 };

static void DrawOval(const Item *it)
{
    static double v[2 * (MAX_ARC + 2)];
    double w = it->xy[2] - it->xy[0], h = it->xy[3] - it->xy[1];
    int fill = CanvItem_Fill(it), n, arc = it->kind == K_ARC, tiny = Tiny(w, h);
    n = ArcPath(it->xy, arc ? it->v.start : 0, arc ? it->v.extent : 360, v, MAX_ARC);
    if (arc && it->v.style == STYLE_PIE) {
        v[2 * n] = (it->xy[0] + it->xy[2]) / 2;
        v[2 * n + 1] = (it->xy[1] + it->xy[3]) / 2;
        n++;
    }
    if (arc && it->v.style != STYLE_ARC) {
        v[2 * n] = v[0];
        v[2 * n + 1] = v[1];
        n++;
    }
    if (fill != CANV_NONE) {
        Surface(v, n, it->xy, fill);
        if (tiny) {
            return;
        }
    }
    Stroke(it, v, n, 0, 1);
}

static void DrawPath(const Item *it)
{
    int n, owned, fill;
    double *v, box[4];
    if (!it->n) {
        return;
    }
    v = CanvItem_Path(it, &n, &owned);
    if (it->kind == K_POLYGON) {
        fill = CanvItem_Fill(it);
        box[0] = it->x1 + 1;
        box[1] = it->y1 + 1;
        box[2] = it->x2 - 1;
        box[3] = it->y2 - 1;
        if (fill != CANV_NONE) {
            Surface(v, n, box, fill);
        }
        if (fill == CANV_NONE || !Tiny(box[2] - box[0], box[3] - box[1])) {
            Stroke(it, v, n, 1, owned);
        }
    } else {
        Stroke(it, v, n, 0, owned);
    }
    if (owned) {
        ckfree((char *)v);
    }
}

static void DrawTextItem(Win *w, Draw *d, const Item *it)
{
    const Canvas *c = it->c;
    const TextLayout *tl = &it->u.text.tl;
    const char *s = it->o.text;
    int color = CanvItem_Line(it), i, index = 0, turned = it->v.angle != 0, cx = 0, cy = 0, stacked = 0;
    int cursor = w->app->focus == w && c->focusItem == it;
    unsigned int cp;
    if (color == CANV_NONE) {
        return;
    }
    if (turned) {
        /* 回した文字は、占める範囲の中央に、縦か横の近い方の向きで並べる。 */
        stacked = fabs(it->u.text.sine) > 0.7071;
        cx = CellX((it->x1 + it->x2) / 2.0);
        cy = CellY((it->y1 + it->y2) / 2.0);
    }
    for (i = 0; i < tl->count || (i == 0 && cursor); i++) {
        static const TextLine none = {"", 0, 0};
        const TextLine *l = i < tl->count ? &tl->lines[i] : &none;
        const char *p = i < tl->count ? l->s : s, *end = p + l->bytes;
        int x, y, at = 0;
        for (; s < p; index++) {
            s += TuiUtf_Next(s, p, &cp);
        }
        if (!turned) {
            x = Int((it->u.text.origin[0] + CanvItem_LineX(it, i) - ox) / canvCellW + 0.5);
            y = Int((it->u.text.origin[1] - oy) / canvCellH + 0.5) + i;
        } else if (stacked) {
            x = cx - (tl->count - 1) / 2 + (it->u.text.sine > 0 ? i : tl->count - 1 - i);
            y = cy - (TuiUtf_Count(l->s) < l->bytes ? TuiUtf_Count(l->s) : l->bytes) / 2;
        } else {
            x = cx - l->width / 2;
            y = cy - (tl->count - 1) / 2 + i;
        }
        for (;; index++) {
            int attr = it->o.font, sel, px = x + (stacked ? 0 : at), py = y + (stacked ? at : 0);
            if (cursor && index == it->u.text.insert && px >= 0 && py >= 0 && px < W && py < H && d->ox + px >= d->x0 &&
                d->ox + px < d->x1 && d->oy + py >= d->y0 && d->oy + py < d->y1) {
                TuiScreen_SetCursor(d->ox + px, d->oy + py);
            }
            if (p >= end) {
                break;
            }
            s = p + TuiUtf_Next(p, end, &cp);
            p = s;
            sel = c->selItem == it && index >= c->selFirst && index <= c->selLast;
            if (index == it->o.underline) {
                attr |= TUI_UNDERLINE;
            }
            if (sel || cp != ' ' || (attr & TUI_UNDERLINE)) {
                int plain = sel && c->selbg == TUI_DEFAULT_COLOR;
                if (plain) {
                    attr ^= TUI_REVERSE;
                }
                Char(px, py, cp, sel && !plain ? c->selfg : color, attr);
                if (sel && !plain && At(px, py)) {
                    At(px, py)->mid = c->selbg;
                }
            }
            at += stacked ? 1 : TuiUtf_CharWidth(cp);
        }
    }
}

/* 項目の範囲の中央に、文字を置く。 */
static void Label(const Item *it, const char *s, int color)
{
    TextLayout tl;
    int i, y;
    TuiText_Layout(&tl, s, 0);
    y = CellY((it->y1 + it->y2) / 2.0) - (tl.count - 1) / 2;
    for (i = 0; i < tl.count; i++, y++) {
        const char *p = tl.lines[i].s, *end = p + tl.lines[i].bytes;
        int x = Int(((it->x1 + it->x2) / 2.0 - ox) / canvCellW - tl.lines[i].width / 2.0 + 0.5);
        while (p < end) {
            unsigned int cp;
            p += TuiUtf_Next(p, end, &cp);
            Char(x, y, cp, color, 0);
            x += TuiUtf_CharWidth(cp);
        }
    }
    TuiText_Free(&tl);
}

/* 項目の範囲にかかるセルを、表示範囲の中で切り取る。 */
static void Cover(const Item *it, int r[4])
{
    r[0] = CellX(it->x1);
    r[1] = CellY(it->y1);
    r[2] = CellX(it->x2 - 0.001);
    r[3] = CellY(it->y2 - 0.001);
    if (r[0] < 0) {
        r[0] = 0;
    }
    if (r[1] < 0) {
        r[1] = 0;
    }
    if (r[2] >= W) {
        r[2] = W - 1;
    }
    if (r[3] >= H) {
        r[3] = H - 1;
    }
}

static void DrawImage(const Item *it)
{
    TuiImage *img = TuiImage_Find(CanvItem_Image(it));
    int r[4], x, y, k, color;
    if (!img) {
        return;
    }
    if (TuiImage_Text(img)) {
        Label(it, TuiImage_Text(img), TUI_DEFAULT_COLOR);
        return;
    }
    Cover(it, r);
    for (y = r[1]; y <= r[3]; y++) {
        for (x = r[0]; x <= r[2]; x++) {
            for (k = 0; k < 2; k++) {
                double px = ox + x * canvCellW - it->x1, py = oy + (y + k / 2.0) * canvCellH - it->y1;
                double ex = fmin(px + canvCellW, it->x2 - it->x1), ey = fmin(py + canvCellH / 2.0, it->y2 - it->y1);
                /* 端で半分に満たないところは、塗らない。 */
                if ((ex - fmax(px, 0)) * (ey - fmax(py, 0)) * 2 < canvCellW * canvCellH / 2.0 &&
                    it->x2 - it->x1 > canvCellW) {
                    continue;
                }
                if (TuiImage_Color(img, px, py, ex, ey, &color)) {
                    Paint(At(x, y), k ? LOWER : UPPER, color == TUI_DEFAULT_COLOR ? CANV_INK : color);
                }
            }
        }
    }
}

static void DrawBitmap(const Item *it)
{
    const Bitmap *b = CanvItem_Bitmap(it);
    int r[4], x, y, fill = CanvItem_Fill(it), line = CanvItem_Line(it);
    if (!b) {
        return;
    }
    if (fill != CANV_NONE) {
        FillRect(it->x1, it->y1, it->x2, it->y2, fill);
    }
    if (line == CANV_NONE) {
        return;
    }
    if (b->glyph >= 0x2591 && b->glyph <= 0x2593) {
        Cover(it, r);
        for (y = r[1]; y <= r[3]; y++) {
            for (x = r[0]; x <= r[2]; x++) {
                Char(x, y, TuiGlyph((unsigned)b->glyph), line, 0);
            }
        }
        return;
    }
    if (!b->bits) {
        char buf[8];
        buf[TuiUtf_Encode((unsigned)b->glyph, buf)] = '\0';
        Label(it, buf, line);
        return;
    }
    BeginMask();
    for (y = 0; y < b->h; y++) {
        for (x = 0; x < b->w; x++) {
            if (b->bits[y * b->w + x]) {
                Dot(DotX(it->x1 + x), DotY(it->y1 + y));
            }
        }
    }
    EndMask(line, 1);
}

/* ------------------------------------------------------------------ 出力 */

static void Show(Draw *d, int x, int y, const Cell *c, int bg)
{
    /* clang-format off */
    static const unsigned boxes[16] = {
        ' ', 0x2502, 0x2500, 0x2514, 0x2502, 0x2502, 0x250C, 0x251C, 0x2500, 0x2518, 0x2500, 0x2534, 0x2510, 0x2524, 0x252C, 0x253C
    };
    /* clang-format on */
    unsigned ch = c->ch;
    if (c->glyph == G_NONE) {
        int up = c->up, lo = c->lo;
        if (TuiUtf_Ambiguous() == 2 && up != lo) {
            /* 半分のブロックが2桁になる端末では、1セルを1色で塗る。背景でない方の色を使う */
            int c1 = up == TUI_DEFAULT_COLOR            ? lo
                     : lo == TUI_DEFAULT_COLOR          ? up
                     : up == CANV_INK || lo == CANV_INK ? CANV_INK
                                                        : TuiGlyph_Mix(up, lo);
            if (c1 == CANV_INK) {
                TuiDraw_Char(d, x, y, ' ', TUI_DEFAULT_COLOR, bg, TUI_REVERSE);
            } else {
                TuiDraw_Char(d, x, y, ' ', TUI_DEFAULT_COLOR, c1, 0);
            }
            return;
        }
        if (up == lo) {
            /* 端末の文字色の面は、全部のブロックか、2桁の端末では反転した空白 */
            if (up == CANV_INK && TuiUtf_Ambiguous() == 2) {
                TuiDraw_Char(d, x, y, ' ', TUI_DEFAULT_COLOR, bg, TUI_REVERSE);
            } else if (up == CANV_INK) {
                TuiDraw_Char(d, x, y, 0x2588, TUI_DEFAULT_COLOR, bg, 0);
            } else {
                TuiDraw_Char(d, x, y, ' ', TUI_DEFAULT_COLOR, up, 0);
            }
        } else if (lo != CANV_INK && up != TUI_DEFAULT_COLOR) {
            TuiDraw_Char(d, x, y, 0x2580, up == CANV_INK ? TUI_DEFAULT_COLOR : up, lo, 0);
        } else {
            TuiDraw_Char(d, x, y, 0x2584, lo == CANV_INK ? TUI_DEFAULT_COLOR : lo, up, 0);
        }
        return;
    }
    if (c->glyph == G_DOTS) {
        ch = 0x2800 + c->ch;
    } else if (c->glyph == G_BOX) {
        ch = boxes[c->ch & 15];
        if (c->dashed && ch == 0x2500) {
            ch = 0x2504;
        }
        if (c->dashed && ch == 0x2502) {
            ch = 0x2506;
        }
        ch = TuiGlyph(ch);
    }
    /* 端末の文字色で塗った面の上では、文字と背景を入れ替えて表す。 */
    if (c->mid == CANV_INK) {
        TuiDraw_Char(d, x, y, ch, TUI_DEFAULT_COLOR, c->fg, c->attr ^ TUI_REVERSE);
    } else {
        TuiDraw_Char(d, x, y, ch, c->fg, c->mid, c->attr);
    }
}

void Canv_Draw(Win *w, Draw *d)
{
    Canvas *c = CV(w);
    Item *it;
    int i, n;
    W = w->w;
    H = w->h;
    n = W * H;
    if (n < 1) {
        return;
    }
    if (n > capacity) {
        cells = (Cell *)ckrealloc((char *)cells, sizeof(Cell) * (size_t)n);
        mask = (unsigned char *)ckrealloc((char *)mask, (size_t)n);
        capacity = n;
    }
    memset(mask, 0, (size_t)n);
    memset(cells, 0, sizeof(Cell) * (size_t)n);
    for (i = 0; i < n; i++) {
        cells[i].up = cells[i].lo = cells[i].mid = c->bg;
        cells[i].width = 1;
    }
    ox = c->ox;
    oy = c->oy;
    dotW = canvCellW / 2.0;
    dotH = canvCellH / 4.0;
    for (it = c->first; it; it = it->next) {
        if (CanvItem_State(it) == STATE_HIDDEN) {
            continue;
        }
        if (it->kind != K_WINDOW && it->kind != K_TEXT &&
            (it->x1 > ox + W * canvCellW || it->y1 > oy + H * canvCellH || it->x2 < ox || it->y2 < oy)) {
            continue;
        }
        switch (it->kind) {
        case K_RECT:
            DrawRect(it);
            break;
        case K_OVAL:
        case K_ARC:
            DrawOval(it);
            break;
        case K_LINE:
        case K_POLYGON:
            DrawPath(it);
            break;
        case K_TEXT:
            DrawTextItem(w, d, it);
            break;
        case K_IMAGE:
            DrawImage(it);
            break;
        case K_BITMAP:
            DrawBitmap(it);
            break;
        default:
            break;
        }
    }
    for (i = 0; i < n; i++) {
        if (cells[i].width) {
            Show(d, i % W, i / W, &cells[i], c->bg);
        }
    }
    if (Canv_InsetX(w)) {
        TuiDraw_Box(d, 0, 0, W, H, c->relief, TUI_DEFAULT_COLOR, c->bg, 0);
    }
}
