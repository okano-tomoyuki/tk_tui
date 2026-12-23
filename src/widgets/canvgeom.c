/*
 * canvgeom.c -- canvasの当たり判定と曲線の計算
 *
 * Tkのgeneric/tkTrig.cと同じ手順を、端末に要る範囲で書き直したもの(thirdparty/LICENSE-tk.txt)。
 * findやbboxの結果をTkと一致させるため、境界の扱い(<と<=の違いなど)も元のままにしてある。
 * 点列は x, y の並び、矩形は x1, y1, x2, y2。面との関係は -1:外、0:一部が重なる、1:内側。
 */
#include <math.h>
#include <string.h>
#include "canvas.h"

static double Min(double a, double b)
{
    return a < b ? a : b;
}

static double Max(double a, double b)
{
    return a > b ? a : b;
}

static double Clamp(double v, double a, double b)
{
    return Max(Min(v, Max(a, b)), Min(a, b));
}

double Canv_Hypot(double x, double y)
{
    return sqrt(x * x + y * y);
}

double Canv_Mod(double x, double m)
{
    double r = x - m * trunc(x / m);
    return fabs(r) >= fabs(m) ? 0 : r;     /* 丸めでmに届いたとき */
}

static int Within(const double p[2], const double r[4])
{
    return p[0] >= r[0] && p[0] <= r[2] && p[1] >= r[1] && p[1] <= r[3];
}

/* 線分a-b上で、pに最も近い点。 */
static void Nearest(const double a[2], const double b[2], const double p[2], double q[2])
{
    if (a[0] == b[0]) {
        q[0] = a[0];
        q[1] = Clamp(p[1], a[1], b[1]);
    } else if (a[1] == b[1]) {
        q[0] = Clamp(p[0], a[0], b[0]);
        q[1] = a[1];
    } else {
        const double *left = a[0] < b[0] ? a : b, *right = a[0] < b[0] ? b : a;
        double m1 = (b[1] - a[1]) / (b[0] - a[0]), b1 = a[1] - m1 * a[0];
        double m2 = -1.0 / m1, b2 = p[1] - m2 * p[0];
        q[0] = (b2 - b1) / (m1 - m2);
        q[1] = m1 * q[0] + b1;
        if (q[0] > right[0]) {
            q[0] = right[0];
            q[1] = right[1];
        } else if (q[0] < left[0]) {
            q[0] = left[0];
            q[1] = left[1];
        }
    }
}

double CanvGeom_LineToPoint(const double a[2], const double b[2], const double p[2])
{
    double q[2];
    Nearest(a, b, p, q);
    return Canv_Hypot(p[0] - q[0], p[1] - q[1]);
}

int CanvGeom_LineToArea(const double a[2], const double b[2], const double r[4])
{
    int in1 = Within(a, r), in2 = Within(b, r);
    if (in1 != in2) {
        return 0;
    }
    if (in1) {
        return 1;
    }
    if (a[0] == b[0]) {
        if ((a[1] >= r[1]) != (b[1] >= r[1]) && a[0] >= r[0] && a[0] <= r[2]) {
            return 0;
        }
    } else if (a[1] == b[1]) {
        if ((a[0] >= r[0]) != (b[0] >= r[0]) && a[1] >= r[1] && a[1] <= r[3]) {
            return 0;
        }
    } else {
        double m = (b[1] - a[1]) / (b[0] - a[0]), x, y, low = Min(a[0], b[0]), high = Max(a[0], b[0]);
        y = a[1] + (r[0] - a[0]) * m;
        if (r[0] >= low && r[0] <= high && y >= r[1] && y <= r[3]) {
            return 0;
        }
        y += (r[2] - r[0]) * m;
        if (y >= r[1] && y <= r[3] && r[2] >= low && r[2] <= high) {
            return 0;
        }
        low = Min(a[1], b[1]);
        high = Max(a[1], b[1]);
        x = a[0] + (r[1] - a[1]) / m;
        if (x >= r[0] && x <= r[2] && r[1] >= low && r[1] <= high) {
            return 0;
        }
        x += (r[3] - r[1]) / m;
        if (x >= r[0] && x <= r[2] && r[3] >= low && r[3] <= high) {
            return 0;
        }
    }
    return -1;
}

double CanvGeom_PolygonToPoint(const double *v, int n, const double p[2])
{
    double best = 1.0e36;
    int crossings = 0;
    for (; n > 1; n--, v += 2) {
        double q[2], d;
        Nearest(v, v + 2, p, q);
        if (v[0] != v[2] && p[0] >= Min(v[0], v[2]) && p[0] < Max(v[0], v[2])) {
            double m = (v[3] - v[1]) / (v[2] - v[0]);
            if ((v[1] == v[3] ? v[1] : m * p[0] + (v[1] - m * v[0])) > p[1]) {
                crossings++;
            }
        }
        d = Canv_Hypot(p[0] - q[0], p[1] - q[1]);
        if (d < best) {
            best = d;
        }
    }
    return crossings & 1 ? 0.0 : best;
}

int CanvGeom_PolygonToArea(const double *v, int n, const double r[4])
{
    int i, state = CanvGeom_LineToArea(v, v + 2, r);
    if (state == 0) {
        return 0;
    }
    for (i = 1; i < n - 1; i++) {
        if (CanvGeom_LineToArea(v + 2 * i, v + 2 * i + 2, r) != state) {
            return 0;
        }
    }
    if (state == 1) {
        return 1;
    }
    return CanvGeom_PolygonToPoint(v, n, r) == 0.0 ? 0 : -1;
}

double CanvGeom_OvalToPoint(const double o[4], double width, int filled, const double p[2])
{
    double dx = p[0] - (o[0] + o[2]) / 2.0, dy = p[1] - (o[1] + o[3]) / 2.0, center = Canv_Hypot(dx, dy), d;
    double scaled = Canv_Hypot(dx / ((o[2] + width - o[0]) / 2.0), dy / ((o[3] + width - o[1]) / 2.0));
    if (scaled > 1.0) {
        return center / scaled * (scaled - 1.0);
    }
    if (filled) {
        return 0.0;
    }
    if (scaled > 1E-10) {
        d = center / scaled * (1.0 - scaled) - width;
    } else {
        d = (Min(o[2] - o[0], o[3] - o[1]) - width) / 2;
    }
    return d < 0.0 ? 0.0 : d;
}

int CanvGeom_OvalToArea(const double o[4], const double r[4])
{
    double cx, cy, rx, ry, dx, dy;
    if (r[0] <= o[0] && r[2] >= o[2] && r[1] <= o[1] && r[3] >= o[3]) {
        return 1;
    }
    if (r[2] < o[0] || r[0] > o[2] || r[3] < o[1] || r[1] > o[3]) {
        return -1;
    }
    cx = (o[0] + o[2]) / 2;
    cy = (o[1] + o[3]) / 2;
    rx = (o[2] - o[0]) / 2;
    ry = (o[3] - o[1]) / 2;
#define SQ(v) ((v) * (v))
    /* 左右の辺のうち、中心の高さに最も近い点。 */
    dy = r[1] - cy;
    if (dy < 0.0) {
        dy = cy - r[3];
        if (dy < 0.0) {
            dy = 0;
        }
    }
    dy = SQ(dy / ry);
    if (SQ((r[0] - cx) / rx) + dy <= 1.0 || SQ((r[2] - cx) / rx) + dy <= 1.0) {
        return 0;
    }
    /* 上下の辺についても同じ。 */
    dx = r[0] - cx;
    if (dx < 0.0) {
        dx = cx - r[2];
        if (dx < 0.0) {
            dx = 0;
        }
    }
    dx = SQ(dx / rx);
    if (dx + SQ((r[1] - cy) / ry) < 1.0 || dx + SQ((r[3] - cy) / ry) < 1.0) {
        return 0;
    }
#undef SQ
    return -1;
}

/* ---------------------------------------------------------------- 太い線 */

void CanvGeom_ButtPoints(const double a[2], const double b[2], double width, int project, double m1[2], double m2[2])
{
    double len = Canv_Hypot(b[0] - a[0], b[1] - a[1]), dx, dy;
    width *= 0.5;
    if (len == 0.0) {
        m1[0] = m2[0] = b[0];
        m1[1] = m2[1] = b[1];
        return;
    }
    dx = -width * (b[1] - a[1]) / len;
    dy = width * (b[0] - a[0]) / len;
    m1[0] = b[0] + dx;
    m2[0] = b[0] - dx;
    m1[1] = b[1] + dy;
    m2[1] = b[1] - dy;
    if (project) {
        m1[0] += dy;
        m2[0] += dy;
        m1[1] -= dx;
        m2[1] -= dx;
    }
}

static double Heading(double dx, double dy)
{
    if (dy == 0) {
        return dx < 0 ? PI : 0;
    }
    if (dx == 0) {
        return dy > 0 ? PI / 2.0 : -PI / 2.0;
    }
    return atan2(dy, dx);
}

int CanvGeom_MiterPoints(const double a[2], const double b[2], const double c[2], double width, double m1[2],
                         double m2[2])
{
    static const double eleven = 11.0 * 2.0 * PI / 360.0;
    double p[6], t1, t2, t, t3, dist;
    int i;
    for (i = 0; i < 2; i++) {
        p[i] = floor(a[i] + 0.5);
        p[2 + i] = floor(b[i] + 0.5);
        p[4 + i] = floor(c[i] + 0.5);
    }
    /* 長さ0の線分の向きは、Tkに合わせる。 */
    t1 = p[3] == p[1] ? (p[2] < p[0] ? 0 : PI) : Heading(p[0] - p[2], p[1] - p[3]);
    t2 = p[5] == p[3] ? (p[4] > p[2] ? 0 : PI) : Heading(p[4] - p[2], p[5] - p[3]);
    t = t1 - t2;
    if (t > PI) {
        t -= 2 * PI;
    } else if (t < -PI) {
        t += 2 * PI;
    }
    if (t < eleven && t > -eleven) {
        return 0;
    }
    dist = fabs(0.5 * width / sin(0.5 * t));
    t3 = (t1 + t2) / 2.0;
    if (sin(t3 - (t1 + PI)) < 0.0) {
        t3 += PI;
    }
    m1[0] = p[2] + dist * cos(t3);
    m2[0] = p[2] - dist * cos(t3);
    m1[1] = p[3] + dist * sin(t3);
    m2[1] = p[3] - dist * sin(t3);
    return 1;
}

/* 折れ線を、継ぎ目と線分の多角形に分けて順に渡す。funcが0以外を返したら、そこで止める。 */
typedef int Piece(void *cd, const double *poly, int n);

static int Pieces(const double *v, int n, double width, int cap, int join, Piece *func, void *cd)
{
    double poly[10];
    int count, bevel = 0;
    for (count = n; count >= 2; count--, v += 2) {
        if (((cap == CAP_ROUND && count == n) || (join == JOIN_ROUND && count != n)) && func(cd, v, 1)) {
            return 1;
        }
        if (count == n) {
            CanvGeom_ButtPoints(v + 2, v, width, cap == CAP_PROJECTING, poly, poly + 2);
        } else if (join == JOIN_MITER && !bevel) {
            poly[0] = poly[6];
            poly[1] = poly[7];
            poly[2] = poly[4];
            poly[3] = poly[5];
        } else {
            CanvGeom_ButtPoints(v + 2, v, width, 0, poly, poly + 2);
            if (join == JOIN_BEVEL || bevel) {
                poly[8] = poly[0];
                poly[9] = poly[1];
                if (func(cd, poly, 5)) {
                    return 1;
                }
                bevel = 0;
            }
        }
        if (count == 2) {
            CanvGeom_ButtPoints(v, v + 2, width, cap == CAP_PROJECTING, poly + 4, poly + 6);
        } else if (join != JOIN_MITER) {
            CanvGeom_ButtPoints(v, v + 2, width, 0, poly + 4, poly + 6);
        } else if (!CanvGeom_MiterPoints(v, v + 2, v + 4, width, poly + 4, poly + 6)) {
            bevel = 1;
            CanvGeom_ButtPoints(v, v + 2, width, 0, poly + 4, poly + 6);
        }
        poly[8] = poly[0];
        poly[9] = poly[1];
        if (func(cd, poly, 5)) {
            return 1;
        }
    }
    return cap == CAP_ROUND && func(cd, v, 1);
}

typedef struct Probe {
    const double *at;
    double radius, best;
    int state;
} Probe;

static int ProbePoint(void *cd, const double *poly, int n)
{
    Probe *pr = (Probe *)cd;
    double d = n == 1 ? Canv_Hypot(poly[0] - pr->at[0], poly[1] - pr->at[1]) - pr->radius
                      : CanvGeom_PolygonToPoint(poly, n, pr->at);
    if (d <= 0.0) {
        pr->best = 0.0;
        return 1;
    }
    if (d < pr->best) {
        pr->best = d;
    }
    return 0;
}

static int ProbeArea(void *cd, const double *poly, int n)
{
    Probe *pr = (Probe *)cd;
    double o[4];
    int state;
    if (n == 1) {
        o[0] = poly[0] - pr->radius;
        o[1] = poly[1] - pr->radius;
        o[2] = poly[0] + pr->radius;
        o[3] = poly[1] + pr->radius;
        state = CanvGeom_OvalToArea(o, pr->at);
    } else {
        state = CanvGeom_PolygonToArea(poly, n, pr->at);
    }
    if (state == pr->state) {
        return 0;
    }
    pr->state = 0;
    return 1;
}

double CanvGeom_ThickToPoint(const double *v, int n, double width, int cap, int join, double best, const double p[2])
{
    Probe pr;
    pr.at = p;
    pr.radius = width / 2.0;
    pr.best = best;
    Pieces(v, n, width, cap, join, ProbePoint, &pr);
    return pr.best;
}

/* stateは、それまでに分かっている関係(-1か1)。 */
int CanvGeom_ThickToArea(const double *v, int n, double width, int cap, int join, int state, const double r[4])
{
    Probe pr;
    pr.at = r;
    pr.radius = width / 2.0;
    pr.state = state;
    Pieces(v, n, width, cap, join, ProbeArea, &pr);
    return pr.state;
}

/* ------------------------------------------------------------------ 曲線 */

static double *Bezier(const double c[8], int steps, double *out)
{
    int i, k;
    for (i = 1; i <= steps; i++) {
        double t = (double)i / steps, u = 1.0 - t;
        for (k = 0; k < 2; k++) {
            *out++ =
                c[k] * (u * u * u) + 3.0 * (c[2 + k] * t * (u * u) + c[4 + k] * (t * t) * u) + c[6 + k] * (t * t * t);
        }
    }
    return out;
}

static int SamePoint(const double *a, const double *b)
{
    return a[0] == b[0] && a[1] == b[1];
}

static int Smooth(const double *v, int n, int steps, double *out)
{
    const double *last = v + 2 * (n - 1), *prev = last - 2;
    double c[8], *o = out;
    int i, k, closed = SamePoint(v, last);
    if (closed) {
        for (k = 0; k < 2; k++) {
            c[k] = 0.5 * prev[k] + 0.5 * v[k];
            c[2 + k] = 0.167 * prev[k] + 0.833 * v[k];
            c[4 + k] = 0.833 * v[k] + 0.167 * v[2 + k];
            c[6 + k] = 0.5 * v[k] + 0.5 * v[2 + k];
        }
        *o++ = c[0];
        *o++ = c[1];
        o = Bezier(c, steps, o);
    } else {
        *o++ = v[0];
        *o++ = v[1];
    }
    for (i = 2; i < n; i++, v += 2) {
        for (k = 0; k < 2; k++) {
            if (i == 2 && !closed) {
                c[k] = v[k];
                c[2 + k] = 0.333 * v[k] + 0.667 * v[2 + k];
            } else {
                c[k] = 0.5 * v[k] + 0.5 * v[2 + k];
                c[2 + k] = 0.167 * v[k] + 0.833 * v[2 + k];
            }
            if (i == n - 1 && !closed) {
                c[4 + k] = .667 * v[2 + k] + .333 * v[4 + k];
                c[6 + k] = v[4 + k];
            } else {
                c[4 + k] = .833 * v[2 + k] + .167 * v[4 + k];
                c[6 + k] = 0.5 * v[2 + k] + 0.5 * v[4 + k];
            }
        }
        /* 同じ点が続くところは、直線でつなぐ。 */
        if (SamePoint(v, v + 2) || SamePoint(v + 2, v + 4)) {
            *o++ = c[6];
            *o++ = c[7];
        } else {
            o = Bezier(c, steps, o);
        }
    }
    return (int)(o - out) / 2;
}

/* 点列を3次ベジエ曲線の制御点として、そのまま使う。 */
static int Raw(const double *v, int n, int steps, double *out)
{
    const double *s = v;
    double c[8], *o = out;
    int i, j;
    *o++ = v[0];
    *o++ = v[1];
    for (i = n; i > 1; i -= 3, s += 6) {
        for (j = 0; j < 8; j++) {
            c[j] = j < 2 * i ? s[j] : v[j - 2 * i];
        }
        if (SamePoint(c, c + 2) && SamePoint(c + 4, c + 6)) {
            *o++ = c[6];
            *o++ = c[7];
        } else {
            o = Bezier(c, steps, o);
        }
        if (i < 4) {
            break;
        }
    }
    return (int)(o - out) / 2;
}

double *CanvGeom_Curve(const double *v, int n, int raw, int steps, int *count)
{
    double *out = (double *)ckalloc(sizeof(double) * 2 * (size_t)(2 + (n + 1) * steps));
    *count = raw ? Raw(v, n, steps, out) : Smooth(v, n, steps, out);
    return out;
}
