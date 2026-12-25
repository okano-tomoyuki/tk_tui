/*
 * tuitk_graphics.c -- 画像を画素のまま端末に描く(sixel)
 *
 * 画像はいつもどおりセルに半分のブロックで描き、置いた場所(Place)と、そのセルがどの画像のものか(owner)を
 * 覚えておく。後から窓やメニューを重ねて描いたセルは、ownerが消える。送るときに、画像のセルが長方形のまま
 * 残っている範囲だけを画素の画像に差し替え、そこのセルは背景の空白にする。残りは半分のブロックのまま。
 *
 * sixelはセルの上に重ねて塗るだけなので、文字を書いたセルでは消える。前のフレームと同じ画像を同じ場所に
 * 置くときは送り直さず、そこのセルを送ったとき(上書きして消したとき)だけ送り直す。置かなくなった画像の
 * 場所は、セルを送り直して消す。
 */
#include <stdlib.h>
#include <string.h>
#include "tuitk_int.h"

int tuiGraphicsOn;

typedef struct Place {
    TuiImage *img;
    int row, x, y, w, h;                 /* 画面のセル */
    int bg;                              /* 画像の下の背景 */
} Place;

/* 送った(送る)画像 */
typedef struct Shown {
    unsigned version;
    int imgCellW, imgCellH, row;         /* 縮め方が変われば別のもの */
    int x, y, w, h;                      /* 描いた範囲(画面のセル) */
    int cx, cy, iw, ih;                  /* 画像の左上からの、切り取ったセルの位置と画像全体のセル数 */
    char *data;
    size_t n;
    int kept;
} Shown;

static int cellW, cellH;                 /* 端末の1セルのピクセル数 */
static char why[160] = "the screen is not open";
static Place *places;
static int nPlaces, capPlaces;
static int *owner;                       /* 画面のセルごとに、画像の番号(何か描いたら+、透明なら-)。無ければ0 */
static unsigned char *sentCells;         /* このフレームで差分として送ったセル */
static int ownW, ownH;
static Shown *shown, *next;              /* 前のフレームで送ったもの、このフレームで送るもの */
static int nShown, nNext, capShown, capNext;
static int logSent;                      /* headless: 送ったものを覚えておく(tuitk::graphics sent) */
static Tcl_Obj *sentLog;

/* ------------------------------------------------------------ 端末を調べる */

void TuiGraphics_Start(const TuiBackend *b, int headless)
{
    const char *env = getenv("TUITK_GRAPHICS"), *cell = getenv("TUITK_CELL_PIXELS");
    int force = env && strcmp(env, "sixel") == 0, w = 0, h = 0, sixel;
    tuiGraphicsOn = 0;
    cellW = cellH = 0;
    logSent = headless;
    if (env && *env && strcmp(env, "off") != 0 && strcmp(env, "auto") != 0 && !force) {
        snprintf(why, sizeof why, "unknown TUITK_GRAPHICS \"%.40s\" (use auto, sixel or off)", env);
        return;
    }
    if (env && strcmp(env, "off") == 0) {
        snprintf(why, sizeof why, "turned off by TUITK_GRAPHICS");
        return;
    }
    if (!b->graphics || !b->image) {
        snprintf(why, sizeof why, "the %s backend cannot draw pixels", b->name);
        return;
    }
    sixel = b->graphics(&w, &h);
    if (cell && *cell && (sscanf(cell, "%dx%d", &w, &h) != 2 || w < 1 || h < 1)) {
        w = h = 0;
    }
    if (!sixel && !force) {
        snprintf(why, sizeof why, "the terminal does not report sixel support");
        return;
    }
    if (w < 1 || h < 1 || w > 1000 || h > 1000) {
        snprintf(why, sizeof why, "the terminal does not report the size of a cell in pixels (set TUITK_CELL_PIXELS)");
        return;
    }
    cellW = w;
    cellH = h;
    tuiGraphicsOn = 1;
    why[0] = '\0';
}

/* ------------------------------------------------------------ 描くときに置く */

static void Fit(int w, int h)
{
    size_t n = (size_t)w * (size_t)h;
    if (w != ownW || h != ownH) {
        owner = (int *)ckrealloc((char *)owner, n * sizeof(int));
        sentCells = (unsigned char *)ckrealloc((char *)sentCells, n);
        ownW = w;
        ownH = h;
    }
    memset(owner, 0, n * sizeof(int));
}

void TuiGraphics_Begin(int w, int h)
{
    nPlaces = 0;
    if (tuiGraphicsOn) {
        Fit(w, h);
    }
}

int TuiGraphics_Place(TuiImage *img, int row, Draw *d, int x, int y, int w, int h, int bg)
{
    int iw, ih;
    unsigned v;
    Place *p;
    (void)d;
    if (!tuiGraphicsOn || !owner || !TuiImage_Rgba(img, &iw, &ih, &v)) {
        return 0;
    }
    if (nPlaces == capPlaces) {
        capPlaces = capPlaces ? capPlaces * 2 : 8;
        places = (Place *)ckrealloc((char *)places, (unsigned)capPlaces * sizeof(Place));
    }
    p = &places[nPlaces++];
    p->img = img;
    p->row = row;
    p->x = d->ox + x;
    p->y = d->oy + y;
    p->w = w;
    p->h = h;
    p->bg = bg;
    return nPlaces;
}

void TuiGraphics_Own(int place, Draw *d, int x, int y, int drawn)
{
    x += d->ox;
    y += d->oy;
    if (x < d->x0 || x >= d->x1 || y < d->y0 || y >= d->y1 || x < 0 || y < 0 || x >= ownW || y >= ownH) {
        return;
    }
    owner[y * ownW + x] = drawn ? place : -place;
}

void TuiGraphics_Forget(TuiImage *img)
{
    int i;
    for (i = 0; i < nPlaces; i++) {
        if (places[i].img == img) {
            places[i].img = NULL;
        }
    }
}

void TuiGraphics_Overwritten(int x, int y)
{
    if (x >= 0 && y >= 0 && x < ownW && y < ownH) {
        owner[y * ownW + x] = 0;
    }
}

/* ------------------------------------------------------------ 画素を用意する */

/* 画像を倍率sで縮め(広げ)、左上が(px0, py0)、大きさpw×phの範囲を取り出す。透明は不透明度0 */
static unsigned char *Scale(const unsigned char *src, int sw, int sh, double s, int px0, int py0, int pw, int ph)
{
    unsigned char *out = (unsigned char *)ckalloc((unsigned)pw * (unsigned)ph * 4);
    int X, Y;
    for (Y = 0; Y < ph; Y++) {
        int y0 = (int)((py0 + Y) / s), y1 = (int)((py0 + Y + 1) / s), yy;
        if (y1 <= y0) {
            y1 = y0 + 1;
        }
        if (y1 > sh) {
            y1 = sh;
        }
        for (X = 0; X < pw; X++) {
            int x0 = (int)((px0 + X) / s), x1 = (int)((px0 + X + 1) / s), xx;
            double sum[4] = {0, 0, 0, 0}, n;
            unsigned char *o = out + ((size_t)Y * (size_t)pw + (size_t)X) * 4;
            if (x1 <= x0) {
                x1 = x0 + 1;
            }
            if (x1 > sw) {
                x1 = sw;
            }
            if (x0 >= sw || y0 >= sh) {
                memset(o, 0, 4);
                continue;
            }
            for (yy = y0; yy < y1; yy++) {
                const unsigned char *p = src + ((size_t)yy * (size_t)sw + (size_t)x0) * 4;
                for (xx = x0; xx < x1; xx++, p += 4) {
                    sum[0] += p[0] * p[3];
                    sum[1] += p[1] * p[3];
                    sum[2] += p[2] * p[3];
                    sum[3] += p[3];
                }
            }
            n = (double)(x1 - x0) * (y1 - y0);
            if (sum[3] <= 0) {
                memset(o, 0, 4);
                continue;
            }
            o[0] = (unsigned char)(sum[0] / sum[3] + 0.5);
            o[1] = (unsigned char)(sum[1] / sum[3] + 0.5);
            o[2] = (unsigned char)(sum[2] / sum[3] + 0.5);
            o[3] = (unsigned char)(sum[3] / n + 0.5);
        }
    }
    return out;
}

/* ------------------------------------------------------------ 減色 */

/* 各色5ビットに丸めた色の箱。中央で割っていき、最大256色にする */
typedef struct Box {
    int lo, hi;                          /* bins[lo..hi) */
    long count;
} Box;

static int binAxis;
static long *binCount;

static int Channel(int bin, int axis)
{
    return (bin >> (10 - 5 * axis)) & 31;
}

static int CompareBins(const void *a, const void *b)
{
    int x = Channel(*(const int *)a, binAxis), y = Channel(*(const int *)b, binAxis);
    return x - y;
}

/* 減色して、各画素の色番号(透明は-1)と、色(0xRRGGBB)の表を作る。色の数を返す */
static int Quantize(const unsigned char *px, int n, short *index, int *palette)
{
    long *count = (long *)ckalloc(32768 * sizeof(long));
    double (*sum)[3] = (double (*)[3])ckalloc(32768 * sizeof(double[3]));
    short *map = (short *)ckalloc(32768 * sizeof(short));
    int *bins = NULL, nb = 0, i, nbox = 1, colors;
    Box box[256];
    memset(count, 0, 32768 * sizeof(long));
    memset(sum, 0, 32768 * sizeof(double[3]));
    for (i = 0; i < n; i++) {
        const unsigned char *p = px + 4 * (size_t)i;
        int bin;
        if (p[3] < 128) {
            continue;
        }
        bin = (p[0] >> 3) << 10 | (p[1] >> 3) << 5 | p[2] >> 3;
        if (!count[bin]++) {
            nb++;
        }
        sum[bin][0] += p[0];
        sum[bin][1] += p[1];
        sum[bin][2] += p[2];
    }
    if (nb > 0) {
        int k = 0;
        bins = (int *)ckalloc((unsigned)nb * sizeof(int));
        for (i = 0; i < 32768; i++) {
            if (count[i]) {
                bins[k++] = i;
            }
        }
        box[0].lo = 0;
        box[0].hi = nb;
        box[0].count = n;
        binCount = count;
        while (nbox < 256) {
            /* 割る箱: 色の幅が一番広いもの(画素が多いものを優先) */
            int best = -1, bestAxis = 0;
            double bestScore = 0;
            for (i = 0; i < nbox; i++) {
                int axis, lo[3] = {31, 31, 31}, hi[3] = {0, 0, 0}, j;
                if (box[i].hi - box[i].lo < 2) {
                    continue;
                }
                for (j = box[i].lo; j < box[i].hi; j++) {
                    for (axis = 0; axis < 3; axis++) {
                        int c = Channel(bins[j], axis);
                        lo[axis] = c < lo[axis] ? c : lo[axis];
                        hi[axis] = c > hi[axis] ? c : hi[axis];
                    }
                }
                for (axis = 0; axis < 3; axis++) {
                    double score = (double)(hi[axis] - lo[axis]) * (double)box[i].count;
                    if (hi[axis] > lo[axis] && score > bestScore) {
                        bestScore = score;
                        best = i;
                        bestAxis = axis;
                    }
                }
            }
            if (best < 0) {
                break;
            }
            {
                Box *b = &box[best];
                long half = 0, total = 0;
                int j, cut;
                binAxis = bestAxis;
                qsort(bins + b->lo, (size_t)(b->hi - b->lo), sizeof(int), CompareBins);
                for (j = b->lo; j < b->hi; j++) {
                    total += count[bins[j]];
                }
                /* 画素の数が半分になるところで割る。どちらの箱にも1つは残す */
                for (cut = b->lo + 1; cut < b->hi - 1; cut++) {
                    half += count[bins[cut - 1]];
                    if (half * 2 >= total) {
                        break;
                    }
                }
                if (cut == b->hi - 1 || half * 2 < total) {
                    half = 0;
                    for (j = b->lo; j < cut; j++) {
                        half += count[bins[j]];
                    }
                }
                box[nbox].lo = cut;
                box[nbox].hi = b->hi;
                box[nbox].count = total - half;
                b->hi = cut;
                b->count = half;
                nbox++;
            }
        }
    } else {
        nbox = 0;
    }
    colors = nbox;
    for (i = 0; i < nbox; i++) {
        double r = 0, g = 0, bl = 0;
        long c = 0;
        int j;
        for (j = box[i].lo; j < box[i].hi; j++) {
            r += sum[bins[j]][0];
            g += sum[bins[j]][1];
            bl += sum[bins[j]][2];
            c += count[bins[j]];
            map[bins[j]] = (short)i;
        }
        palette[i] = c ? (int)(r / c + 0.5) << 16 | (int)(g / c + 0.5) << 8 | (int)(bl / c + 0.5) : 0;
    }
    for (i = 0; i < n; i++) {
        const unsigned char *p = px + 4 * (size_t)i;
        index[i] = p[3] < 128 ? -1 : map[(p[0] >> 3) << 10 | (p[1] >> 3) << 5 | p[2] >> 3];
    }
    if (bins) {
        ckfree((char *)bins);
    }
    ckfree((char *)count);
    ckfree((char *)sum);
    ckfree((char *)map);
    return colors;
}

/* ------------------------------------------------------------ sixel */

static void Add(Tcl_DString *ds, const char *s)
{
    Tcl_DStringAppend(ds, s, -1);
}

static void AddRun(Tcl_DString *ds, int ch, int run)
{
    char buf[16];
    if (run > 3) {
        snprintf(buf, sizeof buf, "!%d%c", run, ch);
        Add(ds, buf);
    } else {
        while (run-- > 0) {
            buf[0] = (char)ch;
            buf[1] = 0;
            Add(ds, buf);
        }
    }
}

/* w×hの画素(RGBA)を、透明な背景のsixelにする。結果はckallocした文字列 */
static char *Sixel(const unsigned char *px, int w, int h, size_t *len)
{
    Tcl_DString ds;
    short *index = (short *)ckalloc((unsigned)w * (unsigned)h * sizeof(short));
    int palette[256], colors, i, band, x;
    unsigned char *bits = (unsigned char *)ckalloc(256 * (unsigned)w);
    char used[256], buf[64], *res;
    colors = Quantize(px, w * h, index, palette);
    Tcl_DStringInit(&ds);
    /* P2=1: 塗らない画素は、下のセルのまま。"1;1;w;hで1画素の縦横比を1:1にする */
    snprintf(buf, sizeof buf, "\033P0;1;0q\"1;1;%d;%d", w, h);
    Add(&ds, buf);
    for (i = 0; i < colors; i++) {
        int c = palette[i];
        snprintf(buf, sizeof buf, "#%d;2;%d;%d;%d", i, (((c >> 16) & 255) * 100 + 127) / 255,
                 (((c >> 8) & 255) * 100 + 127) / 255, ((c & 255) * 100 + 127) / 255);
        Add(&ds, buf);
    }
    for (band = 0; band < h; band += 6) {
        int first = 1;
        memset(used, 0, sizeof used);
        for (i = 0; i < 6 && band + i < h; i++) {
            const short *row = index + (size_t)(band + i) * (size_t)w;
            for (x = 0; x < w; x++) {
                int c = row[x];
                if (c < 0) {
                    continue;
                }
                if (!used[c]) {
                    used[c] = 1;
                    memset(bits + (size_t)c * (size_t)w, 0, (size_t)w);
                }
                bits[(size_t)c * (size_t)w + (size_t)x] |= (unsigned char)(1 << i);
            }
        }
        for (i = 0; i < colors; i++) {
            const unsigned char *b = bits + (size_t)i * (size_t)w;
            int run = 0, prev = -1, end = w;
            if (!used[i]) {
                continue;
            }
            while (end > 0 && b[end - 1] == 0) {
                end--;           /* 行の右の、塗らない部分は送らない */
            }
            if (!first) {
                Add(&ds, "$");
            }
            first = 0;
            snprintf(buf, sizeof buf, "#%d", i);
            Add(&ds, buf);
            for (x = 0; x < end; x++) {
                int ch = 63 + b[x];
                if (ch == prev) {
                    run++;
                    continue;
                }
                AddRun(&ds, prev, run);
                prev = ch;
                run = 1;
            }
            AddRun(&ds, prev, run);
        }
        if (band + 6 < h) {
            Add(&ds, "-");
        }
    }
    Add(&ds, "\033\\");
    ckfree((char *)index);
    ckfree((char *)bits);
    *len = (size_t)Tcl_DStringLength(&ds);
    res = ckalloc((unsigned)*len + 1);
    memcpy(res, Tcl_DStringValue(&ds), *len + 1);
    Tcl_DStringFree(&ds);
    return res;
}

/* ------------------------------------------------------------ 送る */

/* 画像の倍率。セルに収まるよう、縦横同じ比率で縮める(広げる) */
static double Ratio(const Place *p, int iw, int ih)
{
    int icw, ich;
    double sx, sy;
    TuiImage_CellSize(&icw, &ich);
    if (p->row) {
        sx = (double)p->w * cellW / iw;
        sy = (double)p->h * cellH / ih;
    } else {
        sx = (double)cellW / icw;
        sy = (double)cellH / ich;
    }
    return sx < sy ? sx : sy;
}

static int SameShown(const Shown *a, const Shown *b)
{
    return a->version == b->version && a->imgCellW == b->imgCellW && a->imgCellH == b->imgCellH && a->row == b->row &&
           a->x == b->x && a->y == b->y && a->w == b->w && a->h == b->h && a->cx == b->cx && a->cy == b->cy &&
           a->iw == b->iw && a->ih == b->ih;
}

/* 画像のセルが、長方形として残っている範囲。最後の行は使わない(描くと画面が送られる端末がある) */
static int Visible(int id, const Place *p, int *rx0, int *ry0, int *rx1, int *ry1)
{
    int x0 = ownW, y0 = ownH, x1 = -1, y1 = -1, x, y;
    for (y = p->y; y < p->y + p->h; y++) {
        for (x = p->x; x < p->x + p->w; x++) {
            int o;
            if (x < 0 || y < 0 || x >= ownW || y >= ownH - 1) {
                continue;
            }
            o = owner[y * ownW + x];
            if (o == id || o == -id) {
                x0 = x < x0 ? x : x0;
                y0 = y < y0 ? y : y0;
                x1 = x > x1 ? x : x1;
                y1 = y > y1 ? y : y1;
            }
        }
    }
    if (x1 < 0) {
        return 0;
    }
    for (y = y0; y <= y1; y++) {
        for (x = x0; x <= x1; x++) {
            int o = owner[y * ownW + x];
            if (o != id && o != -id) {
                return 0;        /* 一部が隠れていて、長方形にならない */
            }
        }
    }
    *rx0 = x0;
    *ry0 = y0;
    *rx1 = x1 + 1;
    *ry1 = y1 + 1;
    return 1;
}

static Shown *Push(Shown **list, int *n, int *cap)
{
    if (*n == *cap) {
        *cap = *cap ? *cap * 2 : 8;
        *list = (Shown *)ckrealloc((char *)*list, (unsigned)*cap * sizeof(Shown));
    }
    memset(&(*list)[*n], 0, sizeof(Shown));
    return &(*list)[(*n)++];
}

void TuiGraphics_Prepare(TuiCell *back, TuiCell *front, int w, int h, int all)
{
    int i, j, x, y;
    nNext = 0;
    if (!tuiGraphicsOn || w != ownW || h != ownH) {
        for (j = 0; j < nShown; j++) {
            if (shown[j].data) {
                ckfree(shown[j].data);
            }
        }
        nShown = 0;
        return;
    }
    memset(sentCells, 0, (size_t)w * (size_t)h);
    for (i = 0; i < nPlaces; i++) {
        Place *p = &places[i];
        int iw, ih, x0, y0, x1, y1, icw, ich;
        unsigned v;
        Shown *s;
        if (!p->img || !TuiImage_Rgba(p->img, &iw, &ih, &v) || !Visible(i + 1, p, &x0, &y0, &x1, &y1)) {
            continue;
        }
        TuiImage_CellSize(&icw, &ich);
        s = Push(&next, &nNext, &capNext);
        s->version = v;
        s->imgCellW = icw;
        s->imgCellH = ich;
        s->row = p->row;
        s->x = x0;
        s->y = y0;
        s->w = x1 - x0;
        s->h = y1 - y0;
        s->cx = x0 - p->x;
        s->cy = y0 - p->y;
        s->iw = p->w;
        s->ih = p->h;
        /* 半分のブロックで描いたセルを、背景の空白にする */
        for (y = y0; y < y1; y++) {
            for (x = x0; x < x1; x++) {
                TuiCell *c = &back[y * w + x];
                if (owner[y * w + x] > 0) {
                    c->ch = ' ';
                    c->comb[0] = c->comb[1] = 0;
                    c->width = 1;
                    c->attr = 0;
                    c->fg = TUI_DEFAULT_COLOR;
                    c->bg = p->bg;
                }
            }
        }
        /* 前と同じなら、組み立てたものを使い回す */
        for (j = 0; j < nShown; j++) {
            if (!shown[j].kept && shown[j].data && SameShown(&shown[j], s)) {
                s->data = shown[j].data;
                s->n = shown[j].n;
                s->kept = !all;
                shown[j].data = NULL;
                shown[j].kept = 1;
                break;
            }
        }
        if (!s->data) {
            const unsigned char *src = TuiImage_Rgba(p->img, &iw, &ih, &v);
            double r = Ratio(p, iw, ih);
            int sw = (int)(iw * r + 0.5), sh = (int)(ih * r + 0.5), px0 = s->cx * cellW, py0 = s->cy * cellH;
            int pw = s->w * cellW, ph = s->h * cellH;
            unsigned char *px;
            sw = sw < 1 ? 1 : sw > p->w * cellW ? p->w * cellW : sw;
            sh = sh < 1 ? 1 : sh > p->h * cellH ? p->h * cellH : sh;
            if (pw > sw - px0) {
                pw = sw - px0;
            }
            if (ph > sh - py0) {
                ph = sh - py0;
            }
            if (pw < 1 || ph < 1) {
                nNext--;         /* 見えている範囲に画素が無い */
                continue;
            }
            px = Scale(src, iw, ih, r, px0, py0, pw, ph);
            s->data = Sixel(px, pw, ph, &s->n);
            ckfree((char *)px);
        }
    }
    /* 置かなくなった画像の場所は、セルを送り直して消す */
    for (j = 0; j < nShown; j++) {
        if (!shown[j].kept) {
            for (y = shown[j].y; y < shown[j].y + shown[j].h && y < h; y++) {
                for (x = shown[j].x; x < shown[j].x + shown[j].w && x < w; x++) {
                    front[y * w + x].ch = 0xFFFFFFFFu;
                }
            }
        }
        if (shown[j].data) {
            ckfree(shown[j].data);
        }
    }
    nShown = 0;
}

void TuiGraphics_Sent(int x, int y, int n)
{
    if (tuiGraphicsOn && y >= 0 && y < ownH && x >= 0 && x + n <= ownW) {
        memset(sentCells + (size_t)y * (size_t)ownW + (size_t)x, 1, (size_t)n);
    }
}

void TuiGraphics_Emit(const TuiBackend *b)
{
    int i, x, y;
    Shown *t;
    int tn;
    if (!tuiGraphicsOn) {
        return;
    }
    for (i = 0; i < nNext; i++) {
        Shown *s = &next[i];
        int again = !s->kept;
        for (y = s->y; y < s->y + s->h && !again; y++) {
            for (x = s->x; x < s->x + s->w; x++) {
                if (sentCells[y * ownW + x]) {
                    again = 1;   /* 文字を書いたので、画像が消えている */
                    break;
                }
            }
        }
        if (!again) {
            continue;
        }
        b->image(s->x, s->y, s->data, s->n);
        if (logSent) {
            Tcl_Obj *e = Tcl_NewListObj(0, NULL);
            if (!sentLog) {
                sentLog = Tcl_NewListObj(0, NULL);
                Tcl_IncrRefCount(sentLog);
            }
            Tcl_ListObjAppendElement(NULL, e, Tcl_NewIntObj(s->x));
            Tcl_ListObjAppendElement(NULL, e, Tcl_NewIntObj(s->y));
            Tcl_ListObjAppendElement(NULL, e, Tcl_NewIntObj(s->w));
            Tcl_ListObjAppendElement(NULL, e, Tcl_NewIntObj(s->h));
            Tcl_ListObjAppendElement(NULL, e, Tcl_NewStringObj(s->data, (Tcl_Size)s->n));
            Tcl_ListObjAppendElement(NULL, sentLog, e);
        }
    }
    /* このフレームで送ったものを、次のフレームと比べる */
    t = shown;
    tn = capShown;
    shown = next;
    capShown = capNext;
    nShown = nNext;
    next = t;
    capNext = tn;
    nNext = 0;
    for (i = 0; i < nShown; i++) {
        shown[i].kept = 0;
    }
}

/* ------------------------------------------------------------ tuitk::graphics */

/*
 * tuitk::graphics -- 画素で描いているか({protocol sixel|none cell {幅 高さ} reason 理由})
 * tuitk::graphics sent -- headlessで送ったsixelの一覧({x y 幅 高さ sixel}のリスト)。取り出すと消える
 * tuitk::graphics headless ?幅 高さ? -- headlessで、1セルをそのピクセル数としてsixelを送る。省くと止める(テスト用)
 */
int TuiGraphics_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    Tcl_Obj *d;
    if (objc >= 2 && strcmp(Tcl_GetString(objv[1]), "headless") == 0) {
        int w = 0, h = 0, j;
        if (objc != 2 && objc != 4) {
            Tcl_WrongNumArgs(interp, 2, objv, "?width height?");
            return TCL_ERROR;
        }
        if (objc == 4 &&
            (Tcl_GetIntFromObj(interp, objv[2], &w) != TCL_OK || Tcl_GetIntFromObj(interp, objv[3], &h) != TCL_OK)) {
            return TCL_ERROR;
        }
        if (TuiApp_Screen((App *)cd, interp) != TCL_OK) {
            return TCL_ERROR;
        }
        if (!TuiScreen_Headless()) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj("only with the headless backend", -1));
            return TCL_ERROR;
        }
        if (objc == 4 && (w < 1 || h < 1 || w > 1000 || h > 1000)) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj("cell size must be between 1 and 1000", -1));
            return TCL_ERROR;
        }
        for (j = 0; j < nShown; j++) {
            if (shown[j].data) {
                ckfree(shown[j].data);
            }
        }
        nShown = 0;
        tuiGraphicsOn = objc == 4;
        cellW = w;
        cellH = h;
        logSent = 1;
        snprintf(why, sizeof why, tuiGraphicsOn ? "" : "turned off by tuitk::graphics headless");
        TuiScreen_Resized();
        TuiApp_Redraw((App *)cd);
        return TCL_OK;
    }
    if (objc == 2 && strcmp(Tcl_GetString(objv[1]), "sent") == 0) {
        Tcl_SetObjResult(interp, sentLog ? sentLog : Tcl_NewListObj(0, NULL));
        if (sentLog) {
            Tcl_DecrRefCount(sentLog);
            sentLog = NULL;
        }
        return TCL_OK;
    }
    if (objc != 1) {
        Tcl_WrongNumArgs(interp, 1, objv, "?sent|headless ?width height??");
        return TCL_ERROR;
    }
    d = Tcl_NewDictObj();
    Tcl_DictObjPut(NULL, d, Tcl_NewStringObj("protocol", -1), Tcl_NewStringObj(tuiGraphicsOn ? "sixel" : "none", -1));
    Tcl_DictObjPut(NULL, d, Tcl_NewStringObj("cell", -1), Tcl_ObjPrintf("%d %d", cellW, cellH));
    Tcl_DictObjPut(NULL, d, Tcl_NewStringObj("reason", -1), Tcl_NewStringObj(why, -1));
    Tcl_SetObjResult(interp, d);
    return TCL_OK;
}
