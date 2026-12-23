/* tuitk_grid.c -- gridジオメトリマネージャ */
#include <stdlib.h>
#include <string.h>
#include "tuitk_int.h"

#define MAX_TRACK 10000

static Win *NextGrid(Win *s)
{
    while (s && s->mgr != MGR_GRID) {
        s = s->nextSlave;
    }
    return s;
}

void TuiGrid_FreeMaster(Win *m)
{
    int i;
    for (i = 0; i < m->nCols; i++) {
        if (m->cols[i].uniform) {
            ckfree(m->cols[i].uniform);
        }
    }
    for (i = 0; i < m->nRows; i++) {
        if (m->rows[i].uniform) {
            ckfree(m->rows[i].uniform);
        }
    }
    if (m->cols) {
        ckfree((char *)m->cols);
    }
    if (m->rows) {
        ckfree((char *)m->rows);
    }
    m->cols = m->rows = NULL;
    m->nCols = m->nRows = 0;
}

/* ---------------------------------------------------------- サイズの計算 */

typedef struct Axis {
    int n;          /* 行または列の数 */
    int *size;      /* 各行・列の大きさ */
    int *min;       /* 縮めてよい下限(-minsize) */
    const Track *t;
    int nt;
} Axis;

static int Weight(const Axis *a, int i)
{
    return i < a->nt ? a->t[i].weight : 0;
}

static int SlaveSize(Win *s, int cols)
{
    GeomInfo *g = s->gi;
    return cols ? s->reqW + 2 * g->ipadx + g->padL + g->padR : s->reqH + 2 * g->ipady + g->padT + g->padB;
}

static int Sum(const int *v, int from, int n)
{
    int i, s = 0;
    for (i = 0; i < n; i++) {
        s += v[from + i];
    }
    return s;
}

static void Uniform(Axis *a)
{
    int i, j;
    for (i = 0; i < a->n && i < a->nt; i++) {
        const char *u = a->t[i].uniform;
        int unit = 0, first = 1;
        if (!u) {
            continue;
        }
        for (j = 0; j < a->n && j < a->nt; j++) {
            int w = Weight(a, j) > 0 ? Weight(a, j) : 1, s;
            if (!a->t[j].uniform || strcmp(u, a->t[j].uniform) != 0) {
                continue;
            }
            if (j < i) {
                first = 0;
            }
            s = (a->size[j] + w - 1) / w;
            if (s > unit) {
                unit = s;
            }
        }
        if (!first) {
            continue;
        }
        for (j = i; j < a->n && j < a->nt; j++) {
            if (a->t[j].uniform && strcmp(u, a->t[j].uniform) == 0) {
                a->size[j] = unit * (Weight(a, j) > 0 ? Weight(a, j) : 1);
            }
        }
    }
}

/*
 * 複数の行・列にまたがるウィンドウの必要量を割り振る。
 *
 * 各境界の位置は、左から詰めたときの下限loと、右から詰めたときの上限hiの間で自由に
 * 選べる。まだ幅のある区間ごとに重みに応じて余りを配り、全境界を1つの値に確定させる。
 *
 * 丸めまで一致させるため、Tk 8.6のtkGrid.c(ResolveConstraints)の手順に従っている。
 * ライセンスはthirdparty/LICENSE-tk.txt。変更時はtest/compareで確認すること。
 */
static void Spread(Win *m, int cols, Axis *a)
{
    int n = a->n, i, start, end;
    int *lo = (int *)ckalloc(sizeof(int) * (size_t)n * 2), *hi = lo + n;
    Win *s;

#define SLAVE_END(s) ((cols ? (s)->gi->col + (s)->gi->colspan : (s)->gi->row + (s)->gi->rowspan) - 1)
#define SLAVE_SPAN(s) (cols ? (s)->gi->colspan : (s)->gi->rowspan)
    for (i = 0; i < n; i++) {
        lo[i] = (i ? lo[i - 1] : 0) + a->size[i];
        for (s = NextGrid(m->firstSlave); s; s = NextGrid(s->nextSlave)) {
            int from = i - SLAVE_SPAN(s), need;
            if (SLAVE_SPAN(s) < 2 || SLAVE_END(s) != i) {
                continue;
            }
            need = (from >= 0 ? lo[from] : 0) + SlaveSize(s, cols);
            if (need > lo[i]) {
                lo[i] = need;
            }
        }
    }
    for (i = 0; i < n; i++) {
        hi[i] = lo[n - 1];
    }
    for (i = n - 1; i > 0; i--) {
        for (s = NextGrid(m->firstSlave); s; s = NextGrid(s->nextSlave)) {
            int from = i - SLAVE_SPAN(s);
            if (SLAVE_SPAN(s) < 2 || SLAVE_END(s) != i || from < 0) {
                continue;
            }
            if (hi[i] - SlaveSize(s, cols) < hi[from]) {
                hi[from] = hi[i] - SlaveSize(s, cols);
            }
        }
        if (hi[i] - a->size[i] < hi[i - 1]) {
            hi[i - 1] = hi[i] - a->size[i];
        }
    }
#undef SLAVE_END
#undef SLAVE_SPAN
    for (start = 0; start < n;) {
        int total = 0, need = 0, extra, cum, given, even, base;
        if (lo[start] == hi[start]) {
            start++;
            continue;
        }
        for (end = start + 1; end < n - 1 && lo[end] != hi[end]; end++) {
        }
        for (i = start; i <= end; i++) {
            total += Weight(a, i);
            need += a->size[i];
        }
        base = start ? lo[start - 1] : 0;
        extra = hi[end] - base - need;
        even = total == 0;
        if (even) {
            total = end - start + 1;
        }
#define WEIGHT(i) (even ? 1 : Weight(a, i))
        /* 途中の境界が上限を超えなくなるまで、今回配る量extraを減らす。 */
        for (i = start; i <= end;) {
            int pos = base, limited = 0;
            for (cum = given = 0, i = start; i <= end; i++) {
                int grow;
                cum += WEIGHT(i);
                grow = extra * cum / total - given;
                given += grow;
                if (WEIGHT(i) > 0 && pos + a->size[i] + grow > hi[i]) {
                    /* totalの倍数で配ると、丸め誤差が最後の回だけに収まる。 */
                    int next = (hi[i] - a->size[i] - pos) * total / WEIGHT(i);
                    if (next > total) {
                        next = next / total * total;
                    }
                    if (next <= 0) {
                        next = extra - 1;
                        if (next > 3 * total) {
                            next = next * 3 / 4;
                        }
                        if (next > total) {
                            next = next / total * total;
                        }
                        if (next <= 0) {
                            next = 1;
                        }
                    }
                    limited = next < extra;   /* 減らせなければ打ち切る */
                    extra = next;
                    break;
                }
                pos += a->size[i] + grow;
                if (pos < lo[i]) {
                    pos = lo[i];
                }
            }
            if (!limited) {
                break;
            }
            i = start;
        }
        for (cum = given = 0, i = start; i <= end; i++) {
            int grow, at;
            cum += WEIGHT(i);
            grow = extra * cum / total - given;
            given += grow;
            a->size[i] += grow;
            at = (i ? lo[i - 1] : 0) + a->size[i];
            if (at > lo[i]) {
                lo[i] = at;
            }
        }
#undef WEIGHT
        for (i = end; i > start; i--) {
            if (hi[i] - a->size[i] < hi[i - 1]) {
                hi[i - 1] = hi[i] - a->size[i];
            }
        }
        if (extra <= 0) {
            hi[start] = lo[start];   /* 必ず先へ進める */
        }
    }
    for (i = n - 1; i >= 0; i--) {
        a->size[i] = lo[i] - (i ? lo[i - 1] : 0);
    }
    ckfree((char *)lo);
}

static void Resolve(Win *m, int cols, Axis *a)
{
    Win *s;
    int i, maxSpan = 1;

    a->t = cols ? m->cols : m->rows;
    a->nt = cols ? m->nCols : m->nRows;
    a->n = a->nt;
    for (s = NextGrid(m->firstSlave); s; s = NextGrid(s->nextSlave)) {
        int at = cols ? s->gi->col : s->gi->row, sp = cols ? s->gi->colspan : s->gi->rowspan;
        if (at + sp > a->n) {
            a->n = at + sp;
        }
        if (sp > maxSpan) {
            maxSpan = sp;
        }
    }
    a->size = (int *)ckalloc(sizeof(int) * (size_t)(a->n + 1));
    a->min = (int *)ckalloc(sizeof(int) * (size_t)(a->n + 1));
    for (i = 0; i < a->n; i++) {
        a->size[i] = a->min[i] = i < a->nt ? a->t[i].minsize : 0;
    }
    for (s = NextGrid(m->firstSlave); s; s = NextGrid(s->nextSlave)) {
        int at = cols ? s->gi->col : s->gi->row, sz;
        if ((cols ? s->gi->colspan : s->gi->rowspan) != 1) {
            continue;
        }
        sz = SlaveSize(s, cols) + (at < a->nt ? a->t[at].pad : 0);
        if (sz > a->size[at]) {
            a->size[at] = sz;
        }
    }
    Uniform(a);
    if (maxSpan > 1) {
        Spread(m, cols, a);
    }
}

/* 重みに応じて、決まった大きさavailに合うよう伸縮する。 */
static void Fit(Axis *a, int avail)
{
    int diff = avail - Sum(a->size, 0, a->n), i, total = 0, cum, given, floorSum = 0;

    for (i = 0; i < a->n; i++) {
        total += Weight(a, i);
    }
    if (total == 0 || diff == 0) {
        return;
    }
    if (diff > 0) {
        /* 端数が偏らないよう、重みの累積で割る。 */
        for (cum = given = i = 0; i < a->n; i++) {
            int share;
            cum += Weight(a, i);
            share = diff * cum / total - given;
            a->size[i] += share;
            given += share;
        }
        return;
    }
    /* 縮めるのは重みのある行・列だけで、-minsizeを下回らせない。 */
    for (i = 0; i < a->n; i++) {
        floorSum += Weight(a, i) > 0 ? a->min[i] : a->size[i];
    }
    if (avail <= floorSum) {
        for (i = 0; i < a->n; i++) {
            if (Weight(a, i) > 0) {
                a->size[i] = a->min[i];
            }
        }
        return;
    }
    for (diff = -diff; diff > 0;) {
        int step = diff;
#define SHRINK(i) (a->size[i] > a->min[i] ? Weight(a, i) : 0)
        for (total = i = 0; i < a->n; i++) {
            total += SHRINK(i);
        }
        if (total == 0) {
            break;
        }
        /* どれかが下限に達するところまでを1回分とする。 */
        for (i = 0; i < a->n; i++) {
            int w = SHRINK(i);
            if (w > 0 && total * (a->size[i] - a->min[i]) / w < step) {
                step = total * (a->size[i] - a->min[i]) / w;
            }
        }
        for (cum = given = i = 0; i < a->n; i++) {
            int share;
            cum += SHRINK(i);
            share = step * cum / total - given;
            a->size[i] -= share;
            given += share;
        }
#undef SHRINK
        diff -= step;
    }
}

static void FreeAxis(Axis *a)
{
    ckfree((char *)a->size);
    ckfree((char *)a->min);
}

void TuiGrid_Request(Win *m, int *w, int *h)
{
    Axis a;
    Resolve(m, 1, &a);
    *w = Sum(a.size, 0, a.n) + m->inL + m->inR;
    FreeAxis(&a);
    Resolve(m, 0, &a);
    *h = Sum(a.size, 0, a.n) + m->inT + m->inB;
    FreeAxis(&a);
}

void TuiGrid_Arrange(Win *m)
{
    Axis c, r;
    Win *s;
    int aw = m->w - m->inL - m->inR, ah = m->h - m->inT - m->inB, ox, oy;

    Resolve(m, 1, &c);
    Resolve(m, 0, &r);
    Fit(&c, aw);
    Fit(&r, ah);
    TuiAnchor_Place(m->gridAnchor, aw, ah, Sum(c.size, 0, c.n), Sum(r.size, 0, r.n), &ox, &oy);
    for (s = NextGrid(m->firstSlave); s; s = NextGrid(s->nextSlave)) {
        GeomInfo *g = s->gi;
        int x = m->inL + ox + Sum(c.size, 0, g->col) + g->padL;
        int y = m->inT + oy + Sum(r.size, 0, g->row) + g->padT;
        int cw = Sum(c.size, g->col, g->colspan) - g->padL - g->padR;
        int ch = Sum(r.size, g->row, g->rowspan) - g->padT - g->padB;
        int w = s->reqW + 2 * g->ipadx, h = s->reqH + 2 * g->ipady;
        if (w > cw || (g->sticky & (STICK_E | STICK_W)) == (STICK_E | STICK_W)) {
            w = cw;
        }
        if (h > ch || (g->sticky & (STICK_N | STICK_S)) == (STICK_N | STICK_S)) {
            h = ch;
        }
        if (g->sticky & STICK_W) {
        } else if (g->sticky & STICK_E) {
            x += cw - w;
        } else {
            x += (cw - w) / 2;
        }
        if (g->sticky & STICK_N) {
        } else if (g->sticky & STICK_S) {
            y += ch - h;
        } else {
            y += (ch - h) / 2;
        }
        TuiGeom_SetSlave(s, x, y, w, h);
    }
    FreeAxis(&c);
    FreeAxis(&r);
}

/* 縦横それぞれの線の位置。返す配列の[i]はi番目の行・列の始まりで、最後の要素は終わり。呼び出し側がckfreeする。 */
static int *Lines(Win *m, int cols, int *count)
{
    Axis a;
    int *at, i, room = cols ? m->w - m->inL - m->inR : m->h - m->inT - m->inB, x, y;
    Resolve(m, cols, &a);
    Fit(&a, room);
    TuiAnchor_Place(m->gridAnchor, room, room, Sum(a.size, 0, a.n), Sum(a.size, 0, a.n), &x, &y);
    at = (int *)ckalloc(sizeof(int) * (size_t)(a.n + 1));
    at[0] = cols ? m->inL + x : m->inT + y;
    for (i = 0; i < a.n; i++) {
        at[i + 1] = at[i] + a.size[i];
    }
    if (!NextGrid(m->firstSlave)) {
        memset(at, 0, sizeof(int) * (size_t)(a.n + 1));   /* 子が無ければ、本家は大きさを計算しない */
    }
    *count = a.n;
    FreeAxis(&a);
    return at;
}

/* -------------------------------------------------------------- コマンド */

static void Put(Tcl_Obj *l, const char *k, Tcl_Obj *v)
{
    Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj(k, -1));
    Tcl_ListObjAppendElement(NULL, l, v);
}

static int GetRange(Tcl_Interp *interp, Tcl_Obj *obj, const char *what, int min, int *out)
{
    if (Tcl_GetIntFromObj(NULL, obj, out) != TCL_OK || *out < min || *out > MAX_TRACK) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad %s value \"%s\": must be a %s integer", what, Tcl_GetString(obj),
                                               min ? "positive" : "non-negative"));
        return TCL_ERROR;
    }
    return TCL_OK;
}

static int GetSticky(Tcl_Interp *interp, Tcl_Obj *obj, int *out)
{
    const char *s = Tcl_GetString(obj);
    int v = 0;
    for (; *s; s++) {
        switch (*s) {
        case 'n':
        case 'N':
            v |= STICK_N;
            break;
        case 'e':
        case 'E':
            v |= STICK_E;
            break;
        case 's':
        case 'S':
            v |= STICK_S;
            break;
        case 'w':
        case 'W':
            v |= STICK_W;
            break;
        case ' ':
        case ',':
        case '\t':
        case '\r':
        case '\n':
            break;
        default:
            Tcl_SetObjResult(interp,
                             Tcl_ObjPrintf("bad stickyness value \"%s\": must be a string containing n, e, s, and/or w",
                                           Tcl_GetString(obj)));
            return TCL_ERROR;
        }
    }
    *out = v;
    return TCL_OK;
}

static int NextFreeRow(Win *m)
{
    Win *s;
    int r = 0;
    for (s = NextGrid(m->firstSlave); s; s = NextGrid(s->nextSlave)) {
        if (s->gi->row + s->gi->rowspan > r) {
            r = s->gi->row + s->gi->rowspan;
        }
    }
    return r;
}

static int IsRelative(const char *s)
{
    return s[0] && !s[1] && (*s == '-' || *s == 'x' || *s == '^');
}

static int Configure(Tcl_Interp *interp, App *app, int objc, Tcl_Obj *const objv[])
{
    static const char *const opts[] = {"-column", "-columnspan", "-in",      "-ipadx",  "-ipady", "-padx",
                                       "-pady",   "-row",        "-rowspan", "-sticky", NULL};

    enum { COLUMN, COLUMNSPAN, IN, IPADX, IPADY, PADX, PADY, ROW, ROWSPAN, STICKY };

    int n = 0, i, j, k, baseRow = -1, baseCol = 0;
    Win *in = NULL, *master = NULL;

    while (n < objc && (Tcl_GetString(objv[n])[0] == '.' || IsRelative(Tcl_GetString(objv[n])))) {
        n++;
    }
    if (n == 0) {
        Tcl_SetObjResult(
            interp, Tcl_ObjPrintf("bad argument \"%s\": must be name of window", objc ? Tcl_GetString(objv[0]) : ""));
        return TCL_ERROR;
    }
    if ((objc - n) % 2) {
        Tcl_SetObjResult(interp,
                         Tcl_ObjPrintf("extra option \"%s\" (option with no value?)", Tcl_GetString(objv[objc - 1])));
        return TCL_ERROR;
    }
    for (i = n; i < objc; i += 2) {
        if (Tcl_GetIndexFromObj(interp, objv[i], opts, "option", 0, &k) != TCL_OK) {
            return TCL_ERROR;
        }
        if (k == ROW && GetRange(interp, objv[i + 1], "row", 0, &baseRow) != TCL_OK) {
            return TCL_ERROR;
        }
        if (k == COLUMN && GetRange(interp, objv[i + 1], "column", 0, &baseCol) != TCL_OK) {
            return TCL_ERROR;
        }
        if (k == IN && !(in = TuiWin_FromObj(interp, app, objv[i + 1]))) {
            return TCL_ERROR;
        }
    }
    for (j = 0; j < n; j++) {
        const char *name = Tcl_GetString(objv[j]);
        int extra = 0, wasGrid;
        GeomInfo g;
        Win *w;
        if (*name == 'x') {
            baseCol++;
            continue;
        }
        if (*name == '^') {
            /* 真上のウィンドウを1行伸ばす。 */
            Win *s, *m = master ? master : in, *found = NULL;
            if (!m && j + 1 < n) {
                for (i = j + 1; i < n && !m; i++) {
                    if (Tcl_GetString(objv[i])[0] == '.') {
                        Win *o = TuiWin_FromObj(interp, app, objv[i]);
                        if (!o) {
                            return TCL_ERROR;
                        }
                        m = o->parent;
                    }
                }
            }
            if (!m) {
                Tcl_SetObjResult(interp, Tcl_NewStringObj("can't use '^', can't find master", -1));
                return TCL_ERROR;
            }
            if (baseRow < 0) {
                baseRow = NextFreeRow(m);
            }
            for (s = NextGrid(m->firstSlave); s; s = NextGrid(s->nextSlave)) {
                if (s->gi->col == baseCol && s->gi->row + s->gi->rowspan == baseRow) {
                    found = s;
                }
            }
            if (!found) {
                Tcl_SetObjResult(interp, Tcl_NewStringObj("can't find slave to extend with \"^\"", -1));
                return TCL_ERROR;
            }
            found->gi->rowspan++;
            baseCol += found->gi->colspan;
            for (k = 1; k < found->gi->colspan && j + 1 < n && strcmp(Tcl_GetString(objv[j + 1]), "^") == 0; k++) {
                j++;
            }
            TuiApp_Relayout(app);
            continue;
        }
        if (*name == '-') {
            Tcl_SetObjResult(interp, Tcl_NewStringObj("must specify window before shortcut '-'", -1));
            return TCL_ERROR;
        }
        if (!(w = TuiWin_FromObj(interp, app, objv[j]))) {
            return TCL_ERROR;
        }
        while (j + 1 + extra < n && strcmp(Tcl_GetString(objv[j + 1 + extra]), "-") == 0) {
            extra++;
        }
        wasGrid = w->mgr == MGR_GRID;
        if (wasGrid) {
            g = *w->gi;
        } else {
            memset(&g, 0, sizeof g);
            g.rowspan = g.colspan = 1;
            g.row = g.col = -1;
        }
        master = in ? in : wasGrid ? w->master : w->parent ? w->parent : w;
        if (wasGrid && master != w->master) {
            g.row = g.col = -1;
        }
        if (extra) {
            g.colspan = 1 + extra;
        }
        for (i = n; i < objc; i += 2) {
            Tcl_Obj *v = objv[i + 1];
            int code = TCL_OK;
            Tcl_GetIndexFromObj(NULL, objv[i], opts, "option", 0, &k);
            switch (k) {
            case COLUMN:
                g.col = baseCol;
                break;
            case ROW:
                g.row = baseRow;
                break;
            case COLUMNSPAN:
                code = GetRange(interp, v, "columnspan", 1, &g.colspan);
                g.colspan += extra;
                break;
            case ROWSPAN:
                code = GetRange(interp, v, "rowspan", 1, &g.rowspan);
                break;
            case IPADX:
                code = TuiGet_Pixels(interp, v, PX_X, &g.ipadx);
                break;
            case IPADY:
                code = TuiGet_Pixels(interp, v, PX_Y, &g.ipady);
                break;
            case PADX:
                code = TuiGet_Pad(interp, v, PX_X, &g.padL, &g.padR);
                break;
            case PADY:
                code = TuiGet_Pad(interp, v, PX_Y, &g.padT, &g.padB);
                break;
            case STICKY:
                code = GetSticky(interp, v, &g.sticky);
                break;
            }
            if (code != TCL_OK) {
                return TCL_ERROR;
            }
        }
        if (TuiGeom_CheckMaster(interp, w, master) != TCL_OK) {
            return TCL_ERROR;
        }
        if (g.row < 0) {
            if (baseRow < 0) {
                baseRow = NextFreeRow(master);
            }
            g.row = baseRow;
        }
        if (g.col < 0) {
            g.col = baseCol;
        }
        if (TuiGeom_Manage(interp, w, master, MGR_GRID) != TCL_OK) {
            return TCL_ERROR;
        }
        *w->gi = g;
        baseRow = baseRow < 0 ? g.row : baseRow;
        baseCol = g.col + g.colspan;
        j += extra;
    }
    return TCL_OK;
}

static Track *EnsureTrack(Win *m, int cols, int idx)
{
    Track **t = cols ? &m->cols : &m->rows;
    int *n = cols ? &m->nCols : &m->nRows;
    if (idx >= *n) {
        *t = (Track *)ckrealloc((char *)*t, sizeof(Track) * (size_t)(idx + 1));
        memset(*t + *n, 0, sizeof(Track) * (size_t)(idx + 1 - *n));
        *n = idx + 1;
    }
    return *t + idx;
}

static int GridSize(Win *m, int cols)
{
    Axis a;
    Resolve(m, cols, &a);
    FreeAxis(&a);
    return a.n;
}

static int SetTrack(Tcl_Interp *interp, Win *m, int cols, int idx, int objc, Tcl_Obj *const objv[])
{
    static const char *const opts[] = {"-minsize", "-pad", "-uniform", "-weight", NULL};
    int i, k, v;
    for (i = 0; i < objc; i += 2) {
        Track *t;
        if (Tcl_GetIndexFromObj(interp, objv[i], opts, "option", 0, &k) != TCL_OK) {
            return TCL_ERROR;
        }
        if (k == 2) {
            const char *s = Tcl_GetString(objv[i + 1]);
            t = EnsureTrack(m, cols, idx);
            if (t->uniform) {
                ckfree(t->uniform);
            }
            t->uniform = NULL;
            if (*s) {
                t->uniform = strcpy(ckalloc(strlen(s) + 1), s);
            }
            continue;
        }
        if (k == 3 ? Tcl_GetIntFromObj(interp, objv[i + 1], &v) != TCL_OK
                   : TuiGet_Pixels(interp, objv[i + 1], cols ? PX_X : PX_Y, &v) != TCL_OK) {
            return TCL_ERROR;
        }
        if (v < 0) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("invalid arg \"%s\": should be non-negative", opts[k]));
            return TCL_ERROR;
        }
        t = EnsureTrack(m, cols, idx);
        if (k == 0) {
            t->minsize = v;
        } else if (k == 1) {
            t->pad = v;
        } else {
            t->weight = v;
        }
    }
    return TCL_OK;
}

static int TrackConfigure(Tcl_Interp *interp, App *app, int cols, int objc, Tcl_Obj *const objv[])
{
    Win *m;
    Tcl_Size n;
    Tcl_Obj **v;
    int i, j, idx;

    if (objc < 4) {
        Tcl_WrongNumArgs(interp, 2, objv, "master index ?-option value ...?");
        return TCL_ERROR;
    }
    if (!(m = TuiWin_FromObj(interp, app, objv[2]))) {
        return TCL_ERROR;
    }
    if (Tcl_ListObjGetElements(interp, objv[3], &n, &v) != TCL_OK) {
        return TCL_ERROR;
    }
    if (objc <= 5) {
        static const char *const opts[] = {"-minsize", "-pad", "-uniform", "-weight", NULL};
        Track zero, *t = &zero;
        Tcl_Obj *vals[4];
        memset(&zero, 0, sizeof zero);
        if (n != 1 || GetRange(interp, v[0], cols ? "column" : "row", 0, &idx) != TCL_OK) {
            return TCL_ERROR;
        }
        if (idx < (cols ? m->nCols : m->nRows)) {
            t = (cols ? m->cols : m->rows) + idx;
        }
        if (objc == 5 && Tcl_GetIndexFromObj(interp, objv[4], opts, "option", 0, &j) != TCL_OK) {
            return TCL_ERROR;
        }
        vals[0] = Tcl_NewIntObj(t->minsize * (cols ? tuiUnitW : tuiUnitH));
        vals[1] = Tcl_NewIntObj(t->pad * (cols ? tuiUnitW : tuiUnitH));
        vals[2] = Tcl_NewStringObj(t->uniform ? t->uniform : "", -1);
        vals[3] = Tcl_NewIntObj(t->weight);
        for (i = 0; i < 4; i++) {
            Tcl_IncrRefCount(vals[i]);
        }
        if (objc == 5) {
            Tcl_SetObjResult(interp, vals[j]);
        } else {
            Tcl_Obj *l = Tcl_NewListObj(0, NULL);
            for (i = 0; i < 4; i++) {
                Put(l, opts[i], vals[i]);
            }
            Tcl_SetObjResult(interp, l);
        }
        for (i = 0; i < 4; i++) {
            Tcl_DecrRefCount(vals[i]);
        }
        return TCL_OK;
    }
    if (objc % 2) {
        Tcl_WrongNumArgs(interp, 2, objv, "master index ?-option value ...?");
        return TCL_ERROR;
    }
    for (i = 0; i < (int)n; i++) {
        const char *s = Tcl_GetString(v[i]);
        if (strcmp(s, "all") == 0) {
            int count = GridSize(m, cols);
            for (j = 0; j < count; j++) {
                if (SetTrack(interp, m, cols, j, objc - 4, objv + 4) != TCL_OK) {
                    return TCL_ERROR;
                }
            }
        } else if (*s == '.') {
            Win *s2 = TuiWin_FromObj(interp, app, v[i]);
            if (!s2) {
                return TCL_ERROR;
            }
            if (s2->mgr != MGR_GRID || s2->master != m) {
                Tcl_SetObjResult(interp,
                                 Tcl_ObjPrintf("the window \"%s\" is not managed by \"%s\"", s2->path, m->path));
                return TCL_ERROR;
            }
            for (j = 0; j < (cols ? s2->gi->colspan : s2->gi->rowspan); j++) {
                if (SetTrack(interp, m, cols, (cols ? s2->gi->col : s2->gi->row) + j, objc - 4, objv + 4) != TCL_OK) {
                    return TCL_ERROR;
                }
            }
        } else {
            if (GetRange(interp, v[i], cols ? "column" : "row", 0, &idx) != TCL_OK) {
                return TCL_ERROR;
            }
            if (SetTrack(interp, m, cols, idx, objc - 4, objv + 4) != TCL_OK) {
                return TCL_ERROR;
            }
        }
    }
    TuiApp_Relayout(app);
    return TCL_OK;
}

/* 位置を、セルに丸めずにピクセルで得る。 */
static int GetPoint(Tcl_Interp *interp, Tcl_Obj *obj, int cols, int *out)
{
    double d;
    if (Tcl_GetDoubleFromObj(NULL, obj, &d) == TCL_OK && d > -1e6 && d < 1e6) {
        *out = (int)(d < 0 ? d - 0.5 : d + 0.5);
        return TCL_OK;
    }
    if (TuiGet_Pixels(interp, obj, cols ? PX_X : PX_Y, out) != TCL_OK) {
        return TCL_ERROR;
    }
    *out *= cols ? tuiUnitW : tuiUnitH;
    return TCL_OK;
}

/* 点のある列と行。左や上の外側は-1、右や下の外側は最後の次。 */
static int Location(Tcl_Interp *interp, Win *m, Tcl_Obj *const objv[])
{
    int k, i, v, n, found[2];
    if (!NextGrid(m->firstSlave) && !m->nCols && !m->nRows) {
        found[0] = found[1] = -1;
        for (k = 0; k < 2; k++) {
            if (GetPoint(interp, objv[k], !k, &v) != TCL_OK) {
                return TCL_ERROR;
            }
        }
    } else {
        TuiGeom_Update(m->app);
        for (k = 0; k < 2; k++) {
            int *at, unit = k ? tuiUnitH : tuiUnitW;
            if (GetPoint(interp, objv[k], !k, &v) != TCL_OK) {
                return TCL_ERROR;
            }
            at = Lines(m, !k, &n);
            if (v < at[0] * unit) {
                i = -1;
            } else {
                for (i = 0; i < n && v >= at[i + 1] * unit; i++) {
                }
            }
            found[k] = i;
            ckfree((char *)at);
        }
    }
    Tcl_SetObjResult(interp, Tcl_ObjPrintf("%d %d", found[0], found[1]));
    return TCL_OK;
}

static int Bbox(Tcl_Interp *interp, Win *m, int objc, Tcl_Obj *const objv[])
{
    int cell[4], k, i, n, out[4] = {0, 0, 0, 0};
    for (i = 0; i < objc; i++) {
        if (Tcl_GetIntFromObj(interp, objv[i], &cell[i]) != TCL_OK) {
            return TCL_ERROR;
        }
    }
    if (NextGrid(m->firstSlave) || m->nCols || m->nRows) {
        TuiGeom_Update(m->app);
        for (k = 0; k < 2; k++) {
            int *at = Lines(m, !k, &n), unit = k ? tuiUnitH : tuiUnitW;
            int from = objc ? cell[k] : 0, to = objc == 4 ? cell[k + 2] : objc ? from : n;
            if (from > to) {
                int t = from;
                from = to;
                to = t;
            }
            from = from < 0 ? 0 : from > n ? n : from;
            to = to < 0 ? from : to >= n ? n : to + 1;
            out[k] = at[from] * unit;
            out[k + 2] = (at[to] - at[from]) * unit;
            ckfree((char *)at);
        }
    }
    Tcl_SetObjResult(interp, Tcl_ObjPrintf("%d %d %d %d", out[0], out[1], out[2], out[3]));
    return TCL_OK;
}

int TuiGrid_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"anchor",   "bbox",      "columnconfigure", "configure",    "forget", "info",
                                       "location", "propagate", "remove",          "rowconfigure", "size",   "slaves",
                                       NULL};

    enum { ANCHOR, BBOX, COLCONF, CONFIGURE, FORGET, INFO, LOCATION, PROPAGATE, REMOVE, ROWCONF, SIZE, SLAVES };

    App *app = (App *)cd;
    const char *first;
    Win *w, *s;
    Tcl_Obj *l;
    int k, i;

    if (objc < 2) {
        Tcl_WrongNumArgs(interp, 1, objv, "option arg ?arg ...?");
        return TCL_ERROR;
    }
    first = Tcl_GetString(objv[1]);
    if (*first == '.' || IsRelative(first)) {
        return Configure(interp, app, objc - 1, objv + 1);
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    if (k == CONFIGURE) {
        return Configure(interp, app, objc - 2, objv + 2);
    }
    if (k == COLCONF || k == ROWCONF) {
        return TrackConfigure(interp, app, k == COLCONF, objc, objv);
    }
    if (k == PROPAGATE) {
        return TuiPack_Cmd(cd, interp, objc, objv);   /* フラグはpackと共通 */
    }
    if (k == FORGET || k == REMOVE) {
        /* removeで配置オプションを覚えておく機能は未対応で、forgetと同じ動作になる。 */
        for (i = 2; i < objc; i++) {
            if (!(w = TuiWin_FromObj(interp, app, objv[i]))) {
                return TCL_ERROR;
            }
            if (w->mgr == MGR_GRID) {
                TuiGeom_Forget(w);
            }
        }
        return TCL_OK;
    }
    if (objc < 3) {
        Tcl_WrongNumArgs(interp, 2, objv, "window ?arg ...?");
        return TCL_ERROR;
    }
    if (!(w = TuiWin_FromObj(interp, app, objv[2]))) {
        return TCL_ERROR;
    }
    switch (k) {
    case BBOX:
        if (objc != 3 && objc != 5 && objc != 7) {
            Tcl_WrongNumArgs(interp, 2, objv, "master ?column row ?column row??");
            return TCL_ERROR;
        }
        return Bbox(interp, w, objc - 3, objv + 3);
    case LOCATION:
        if (objc != 5) {
            Tcl_WrongNumArgs(interp, 2, objv, "master x y");
            return TCL_ERROR;
        }
        return Location(interp, w, objv + 3);
    case ANCHOR:
        if (objc == 3) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj(tuiAnchorNames[w->gridAnchor], -1));
            return TCL_OK;
        }
        if (TuiGet_Anchor(interp, objv[3], &w->gridAnchor) != TCL_OK) {
            return TCL_ERROR;
        }
        TuiApp_Relayout(app);
        return TCL_OK;
    case SIZE:
        l = Tcl_NewListObj(0, NULL);
        Tcl_ListObjAppendElement(NULL, l, Tcl_NewIntObj(GridSize(w, 1)));
        Tcl_ListObjAppendElement(NULL, l, Tcl_NewIntObj(GridSize(w, 0)));
        Tcl_SetObjResult(interp, l);
        return TCL_OK;
    case INFO:
        if (w->mgr != MGR_GRID) {
            return TCL_OK;
        }
        l = Tcl_NewListObj(0, NULL);
        Put(l, "-in", Tcl_NewStringObj(w->master->path, -1));
        Put(l, "-column", Tcl_NewIntObj(w->gi->col));
        Put(l, "-row", Tcl_NewIntObj(w->gi->row));
        Put(l, "-columnspan", Tcl_NewIntObj(w->gi->colspan));
        Put(l, "-rowspan", Tcl_NewIntObj(w->gi->rowspan));
        Put(l, "-ipadx", Tcl_NewIntObj(TUI_PXX(w->gi->ipadx)));
        Put(l, "-ipady", Tcl_NewIntObj(TUI_PXY(w->gi->ipady)));
        TuiGeom_PadObj(l, "-padx", w->gi->padL, w->gi->padR);
        TuiGeom_PadObj(l, "-pady", w->gi->padT, w->gi->padB);
        Put(l, "-sticky",
            Tcl_ObjPrintf("%s%s%s%s", w->gi->sticky & STICK_N ? "n" : "", w->gi->sticky & STICK_E ? "e" : "",
                          w->gi->sticky & STICK_S ? "s" : "", w->gi->sticky & STICK_W ? "w" : ""));
        Tcl_SetObjResult(interp, l);
        return TCL_OK;
    case SLAVES: {
        int row = -1, col = -1;
        for (i = 3; i + 1 < objc; i += 2) {
            const char *o = Tcl_GetString(objv[i]);
            int *dst = strcmp(o, "-row") == 0 ? &row : strcmp(o, "-column") == 0 ? &col : NULL;
            if (!dst) {
                Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad option \"%s\": must be -column or -row", o));
                return TCL_ERROR;
            }
            if (GetRange(interp, objv[i + 1], "index", 0, dst) != TCL_OK) {
                return TCL_ERROR;
            }
        }
        /* Tkは新しく追加した順に返す。 */
        l = Tcl_NewListObj(0, NULL);
        for (s = NextGrid(w->firstSlave); s; s = NextGrid(s->nextSlave)) {
            Tcl_Obj *p;
            if (row >= 0 && (row < s->gi->row || row >= s->gi->row + s->gi->rowspan)) {
                continue;
            }
            if (col >= 0 && (col < s->gi->col || col >= s->gi->col + s->gi->colspan)) {
                continue;
            }
            p = Tcl_NewStringObj(s->path, -1);
            Tcl_ListObjReplace(NULL, l, 0, 0, 1, &p);
        }
        Tcl_SetObjResult(interp, l);
        return TCL_OK;
    }
    }
    return TCL_OK;
}
