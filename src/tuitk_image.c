/*
 * tuitk_image.c -- image(photoとbitmap)と、端末での見せ方
 *
 * 画素はTkと同じくピクセル単位で持ち、表示するときだけセルの大きさに縮める。
 * 1セルは上下2つの色で表す。比率はtuitk::imagecell、代わりの文字はtuitk::imagetextで変えられる。
 */
#include <stdio.h>
#include <string.h>
#include "tuitk_image.h"

#define CLEAR (-2)                     /* セルの半分が透明であることを示す色 */

typedef struct Grid {
    int *c, w, h;
} Grid;    /* cは1セルにつき上下2つの色 */

typedef struct PhotoOpts {
    const char *format;
    double gamma;
    int width, height;
} PhotoOpts;

typedef struct BitmapOpts {
    int fg, bg;
} BitmapOpts;

/* 削除されても、使っているウィジェットがある間は名前だけが残り、作り直すと再び表示される。 */
struct TuiImage {
    Tcl_HashEntry *entry;
    Tcl_Command cmd;                   /* NULLなら画像は無い */
    int uses, bitmap;
    Pixels px;                         /* bitmapでは[0]が前景、[3]が塗るかどうか */
    char *text;                        /* 代わりの文字。無ければNULL */
    Grid grid[2];                      /* 縮めた結果。[1]は1行に収めたもの */
    OptSet set;
    unsigned unused;
    PhotoOpts p;
    BitmapOpts b;
    Tcl_Obj *loaded[4];                /* 読み込み済みの-dataや-file。変わったときだけ読み直す */
    unsigned version; /* 中身が変わるたびに変わる。全部の画像で重ならない(端末に送ったものと比べる) */
};

static Tcl_HashTable images; /* 名前 -> TuiImage*。画像の表はプロセスに1つ */
static int ready, serial, cellW = 8, cellH = 16;
static unsigned versions; /* versionの元 */

#define END {NULL, NULL, NULL, NULL, OPT_STRING, -1}

enum { P_DATA, P_FORMAT, P_FILE }; /* photoSpecsの並び */

/* clang-format off */
static const OptSpec photoSpecs[] = {
    {"-data", "", "", "", OPT_STRING, -1},
    {"-format", "", "", "", OPT_STRING, (int)offsetof(PhotoOpts, format)},
    {"-file", "", "", "", OPT_STRING, -1},
    {"-gamma", "", "", "1", OPT_DOUBLE, (int)offsetof(PhotoOpts, gamma)},
    {"-height", "", "", "0", OPT_INT, (int)offsetof(PhotoOpts, height)},
    {"-palette", "", "", "", OPT_STRING, -1},
    {"-width", "", "", "0", OPT_INT, (int)offsetof(PhotoOpts, width)},
    END
};
/* clang-format on */

enum { B_BG, B_DATA, B_FILE, B_FG, B_MASKDATA, B_MASKFILE };

/* clang-format off */
static const OptSpec bitmapSpecs[] = {
    {"-background", "", "", "", OPT_COLOR, (int)offsetof(BitmapOpts, bg)},
    {"-data", "", "", "", OPT_STRING, -1},
    {"-file", "", "", "", OPT_STRING, -1},
    {"-foreground", "", "", "default", OPT_COLOR, (int)offsetof(BitmapOpts, fg)},
    {"-maskdata", "", "", "", OPT_STRING, -1},
    {"-maskfile", "", "", "", OPT_STRING, -1},
    END
};
/* clang-format on */

static const char *Name(const TuiImage *m)
{
    return (const char *)Tcl_GetHashKey(&images, m->entry);
}

static int Error(Tcl_Interp *interp, Tcl_Obj *msg)
{
    Tcl_SetObjResult(interp, msg);
    return TCL_ERROR;
}

static int Usage(Tcl_Interp *interp, int n, Tcl_Obj *const objv[], const char *msg)
{
    Tcl_WrongNumArgs(interp, n, objv, msg);
    return TCL_ERROR;
}

/* ---------------------------------------------------------- 一覧と使用数 */

static TuiImage *Entry(const char *name, int create)
{
    Tcl_HashEntry *e;
    TuiImage *m;
    int isNew;
    if (!ready) {
        Tcl_InitHashTable(&images, TCL_STRING_KEYS);
        ready = 1;
    }
    if (!create) {
        return (e = Tcl_FindHashEntry(&images, name)) != NULL ? (TuiImage *)Tcl_GetHashValue(e) : NULL;
    }
    e = Tcl_CreateHashEntry(&images, name, &isNew);
    if (!isNew) {
        return (TuiImage *)Tcl_GetHashValue(e);
    }
    m = (TuiImage *)ckalloc(sizeof *m);
    memset(m, 0, sizeof *m);
    m->entry = e;
    Tcl_SetHashValue(e, m);
    return m;
}

static void Reap(TuiImage *m)
{
    if (m->cmd || m->uses > 0) {
        return;
    }
    TuiGraphics_Forget(m);   /* 描いた後、送る前に消えることがある */
    Tcl_DeleteHashEntry(m->entry);
    ckfree((char *)m);
}

static TuiImage *Existing(const char *name)
{
    TuiImage *m = Entry(name, 0);
    return m && m->cmd ? m : NULL;
}

static int CheckName(Tcl_Interp *interp, const char *name)
{
    if (Existing(name)) {
        return TCL_OK;
    }
    return Error(interp, Tcl_ObjPrintf("image \"%s\" doesn't exist", name));
}

/* 状態の指定が正しいか確かめ、正しければstateに当てはまるかどうかを*hitに入れる。 */
static int MatchState(Tcl_Interp *interp, const char *spec, unsigned state, int *hit)
{
    Tcl_Obj *o[2];
    int code;
    o[0] = Tcl_NewStringObj("instate", -1);
    o[1] = Tcl_NewStringObj(spec, -1);
    Tcl_IncrRefCount(o[0]);
    Tcl_IncrRefCount(o[1]);
    code = TuiState_Change(interp, &state, 2, o);
    if (code == TCL_OK && hit) {
        Tcl_GetBooleanFromObj(NULL, Tcl_GetObjResult(interp), hit);
    }
    if (code == TCL_OK) {
        Tcl_ResetResult(interp);
    }
    Tcl_DecrRefCount(o[0]);
    Tcl_DecrRefCount(o[1]);
    return code;
}

int TuiImage_Check(Tcl_Interp *interp, const char *spec, int list)
{
    Tcl_Size n, i;
    const char **v;
    int code = TCL_OK;
    if (!*spec) {
        return TCL_OK;
    }
    if (!list) {
        return CheckName(interp, spec);
    }
    if (Tcl_SplitList(interp, spec, &n, &v) != TCL_OK) {
        return TCL_ERROR;
    }
    if (n && n % 2 == 0) {
        code = Error(interp, Tcl_NewStringObj("image specification must contain an odd number of elements", -1));
    }
    for (i = 0; i < n && code == TCL_OK; i++) {
        if (i % 2) {
            code = MatchState(interp, v[i], 0, NULL);
        } else {
            code = CheckName(interp, v[i]);
        }
    }
    Tcl_Free((char *)v);
    return code;
}

static void UseName(const char *name, int delta)
{
    TuiImage *m = Entry(name, delta > 0);
    if (!m) {
        return;
    }
    m->uses += delta;
    Reap(m);
}

void TuiImage_Use(const char *spec, int list, int delta)
{
    Tcl_Size n, i;
    const char **v;
    if (!*spec) {
        return;
    }
    if (!list) {
        UseName(spec, delta);
        return;
    }
    if (Tcl_SplitList(NULL, spec, &n, &v) != TCL_OK) {
        return;
    }
    for (i = 0; i < n; i += 2) {
        UseName(v[i], delta);
    }
    Tcl_Free((char *)v);
}

TuiImage *TuiImage_Find(const char *name)
{
    TuiImage *m = *name ? Existing(name) : NULL;
    return m && (m->text || (m->px.w > 0 && m->px.h > 0)) ? m : NULL;
}

TuiImage *TuiImage_Pick(const char *spec, unsigned state)
{
    Tcl_Size n, i;
    const char **v, *name;
    TuiImage *m;
    if (!*spec || Tcl_SplitList(NULL, spec, &n, &v) != TCL_OK) {
        return NULL;
    }
    name = n > 0 ? v[0] : "";
    for (i = 1; i + 1 < n; i += 2) {
        int hit = 0;
        App *app = TuiApp_Current();
        if (app) {
            Tcl_InterpState saved = Tcl_SaveInterpState(app->interp, TCL_OK);
            MatchState(app->interp, v[i], state, &hit);
            Tcl_RestoreInterpState(app->interp, saved);
        }
        if (hit) {
            name = v[i + 1];
            break;
        }
    }
    m = TuiImage_Find(name);
    Tcl_Free((char *)v);
    return m;
}

/* 使っているウィジェットに、描き直しか、大きさの測り直しを求める。 */
static void Changed(TuiImage *m, int resized)
{
    App *app = TuiApp_Current();
    Tcl_HashEntry *e;
    Tcl_HashSearch s;
    int i;
    for (i = 0; i < 2; i++) {
        if (m && m->grid[i].c) {
            ckfree((char *)m->grid[i].c);
        }
        if (m) {
            m->grid[i].c = NULL;
        }
    }
    if (m) {
        m->version = ++versions;
    }
    if (!app || !app->root || (m && !m->uses)) {
        return;
    }
    if (resized) {
        for (e = Tcl_FirstHashEntry(&app->windows, &s); e; e = Tcl_NextHashEntry(&s)) {
            Win *w = (Win *)Tcl_GetHashValue(e);
            if (w->opts && !(w->flags & WF_DEAD) && w->wc->measure) {
                w->wc->measure(w);
            }
        }
        TuiApp_Relayout(app);
    }
    TuiApp_Redraw(app);
}

/* ------------------------------------------------------------------ 画素 */

/* 大きさを変える。重なる部分の内容は残り、広がった部分は透明になる。 */
static int Resize(Tcl_Interp *interp, TuiImage *m, double w, double h)
{
    unsigned char *p = NULL;
    int y, cw, ch;
    if (w <= 0 || h <= 0) {
        w = h = 0; /* 片方だけ決まっている間は、Tkと同じく0x0 */
    }
    if (w == m->px.w && h == m->px.h) {
        return TCL_OK;
    }
    if (!TuiPixels_Valid(w, h)) {
        return Error(interp, Tcl_NewStringObj("not enough free memory for image buffer", -1));
    }
    if (w > 0 && h > 0) {
        p = (unsigned char *)attemptckalloc((unsigned)w * (unsigned)h * 4);
        if (!p) {
            return Error(interp, Tcl_NewStringObj("not enough free memory for image buffer", -1));
        }
        memset(p, 0, (size_t)w * (size_t)h * 4);
        cw = w < m->px.w ? (int)w : m->px.w;
        ch = h < m->px.h ? (int)h : m->px.h;
        for (y = 0; y < ch && cw > 0; y++) {
            memcpy(p + (size_t)y * (size_t)w * 4, m->px.p + (size_t)y * (size_t)m->px.w * 4, (size_t)cw * 4);
        }
    }
    if (m->px.p) {
        ckfree((char *)m->px.p);
    }
    m->px.p = p;
    m->px.w = (int)w;
    m->px.h = (int)h;
    Changed(m, 1);
    return TCL_OK;
}

/* x1,y1までの範囲に書けるよう広げる。 */
static int Grow(Tcl_Interp *interp, TuiImage *m, double x1, double y1)
{
    return Resize(interp, m,
                  m->p.width > 0 ? m->p.width
                  : x1 < m->px.w ? m->px.w
                                 : x1,
                  m->p.height > 0 ? m->p.height
                  : y1 < m->px.h  ? m->px.h
                                  : y1);
}

static void Over(unsigned char *d, const unsigned char *s)
{
    int a = s[3], b = d[3] * (255 - a) / 255, i;
    if (!a) {
        return;
    }
    for (i = 0; i < 3; i++) {
        d[i] = (unsigned char)((s[i] * a + d[i] * b) / (a + b));
    }
    d[3] = (unsigned char)(a + b);
}

typedef struct Region {
    int from[4], nFrom, to[4], nTo, zx, zy, sx, sy, shrink, set;
} Region;

/* srcの範囲を、拡大・間引きしながらmに敷き詰める。 */
static int PutPixels(Tcl_Interp *interp, TuiImage *m, const Pixels *src, const Region *r)
{
    int x0 = 0, y0 = 0, x1 = src->w, y1 = src->h, w, h, ax = r->sx < 0 ? -r->sx : r->sx,
        ay = r->sy < 0 ? -r->sy : r->sy;
    int tx = 0, ty = 0, x, y, i;
    double ex, ey, bw, bh;
    unsigned char *copy = NULL;
    const unsigned char *sp = src->p;

    if (r->nFrom) {
        x0 = r->from[0];
        y0 = r->from[1];
        if (r->nFrom == 4) {
            x1 = r->from[2];
            y1 = r->from[3];
        }
        if (x1 < x0) {
            i = x0;
            x0 = x1;
            x1 = i;
        }
        if (y1 < y0) {
            i = y0;
            y0 = y1;
            y1 = i;
        }
        if (x1 > src->w) {
            x1 = src->w;
        }
        if (y1 > src->h) {
            y1 = src->h;
        }
    }
    w = x1 - x0;
    h = y1 - y0;
    bw = (double)((w + ax - 1) / ax) * r->zx;
    bh = (double)((h + ay - 1) / ay) * r->zy;
    if (r->nTo) {
        tx = r->to[0];
        ty = r->to[1];
    }
    ex = tx + bw;
    ey = ty + bh;
    if (r->nTo == 4) {
        ex = r->to[2];
        ey = r->to[3];
        if (ex < tx) {
            i = tx;
            tx = (int)ex;
            ex = i;
        }
        if (ey < ty) {
            i = ty;
            ty = (int)ey;
            ey = i;
        }
    }
    if (r->shrink && ex > 0 && ey > 0 &&
        Resize(interp, m, m->p.width > 0 ? m->p.width : ex, m->p.height > 0 ? m->p.height : ey) != TCL_OK) {
        return TCL_ERROR;
    }
    if (m->p.width > 0 && ex > m->p.width) {
        ex = m->p.width;
    }
    if (m->p.height > 0 && ey > m->p.height) {
        ey = m->p.height;
    }
    if (w <= 0 || h <= 0 || ex <= tx || ey <= ty) {
        return TCL_OK;
    }
    if (src->p == m->px.p) { /* 自分自身からの複写 */
        size_t n = (size_t)src->w * (size_t)src->h * 4;
        copy = (unsigned char *)ckalloc((unsigned)n);
        memcpy(copy, src->p, n);
        sp = copy;
    }
    i = src->w;
    if (Grow(interp, m, ex, ey) != TCL_OK) {
        if (copy) {
            ckfree((char *)copy);
        }
        return TCL_ERROR;
    }
    if (ex > m->px.w) {
        ex = m->px.w;
    }
    if (ey > m->px.h) {
        ey = m->px.h;
    }
    for (y = ty; y < ey; y++) {
        int by = (int)((y - ty) % (int)bh) / r->zy * ay, sy = r->sy < 0 ? y1 - 1 - by : y0 + by;
        unsigned char *d = m->px.p + ((size_t)y * (size_t)m->px.w + (size_t)tx) * 4;
        for (x = tx; x < ex; x++, d += 4) {
            int bx = (int)((x - tx) % (int)bw) / r->zx * ax, sx = r->sx < 0 ? x1 - 1 - bx : x0 + bx;
            const unsigned char *s = sp + ((size_t)sy * (size_t)i + (size_t)sx) * 4;
            if (r->set || s[3] == 255 || !d[3]) {
                memcpy(d, s, 4);
            } else {
                Over(d, s);
            }
        }
    }
    if (copy) {
        ckfree((char *)copy);
    }
    Changed(m, 0);
    return TCL_OK;
}

/* ------------------------------------------------------------------ 読み込み */

static Tcl_Obj *ReadFile(Tcl_Interp *interp, Tcl_Obj *path, int binary)
{
    Tcl_Channel ch = Tcl_FSOpenFileChannel(interp, path, "r", 0);
    Tcl_Obj *data;
    if (!ch) {
        return NULL;
    }
    data = Tcl_NewObj();
    Tcl_IncrRefCount(data);
    if (binary) {
        Tcl_SetChannelOption(NULL, ch, "-translation", "binary");
    }
    if (Tcl_ReadChars(ch, data, TUI_MAX_PIXELS, 0) < 0) {
        Error(interp, Tcl_ObjPrintf("error reading \"%s\": %s", Tcl_GetString(path), Tcl_PosixError(interp)));
        Tcl_DecrRefCount(data);
        data = NULL;
    }
    Tcl_Close(NULL, ch);
    return data;
}

static int Base64(const char *s, int n, unsigned char *out)
{
    static const char abc[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    unsigned long v = 0;
    int bits = 0, len = 0, i;
    for (i = 0; i < n; i++) {
        const char *p;
        if (strchr(" \t\r\n", s[i])) {
            continue;
        }
        if (s[i] == '=') {
            break;
        }
        if (!s[i] || !(p = strchr(abc, s[i]))) {
            return 0;
        }
        v = v << 6 | (unsigned long)(p - abc);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out[len++] = (unsigned char)(v >> bits & 255);
        }
    }
    return len;
}

/* バイト列か、そのBase64表現を画素にする。画像と認められなければTCL_CONTINUE。 */
static int DecodeData(Tcl_Interp *interp, Tcl_Obj *data, const char *format, Pixels *out)
{
    Tcl_Size n, bn;
    unsigned char *bytes, *buf;
    const char *s;
    Tcl_Obj *dup = Tcl_DuplicateObj(data); /* 元の値の内部表現を変えない */
    int code;
    Tcl_IncrRefCount(dup);
    bytes = Tcl_GetByteArrayFromObj(dup, &n);
    code = bytes ? TuiImgFile_Decode(interp, bytes, (int)n, format, out) : TCL_CONTINUE;
    Tcl_DecrRefCount(dup);
    if (code != TCL_CONTINUE) {
        return code;
    }
    s = Tcl_GetStringFromObj(data, &bn);
    buf = (unsigned char *)ckalloc((unsigned)bn + 1);
    n = Base64(s, (int)bn, buf);
    if (n > 0) {
        code = TuiImgFile_Decode(interp, buf, (int)n, format, out);
    }
    ckfree((char *)buf);
    return code;
}

static int LoadFile(Tcl_Interp *interp, Tcl_Obj *path, const char *format, Pixels *out)
{
    Tcl_Obj *data = ReadFile(interp, path, 1);
    Tcl_Size n;
    unsigned char *bytes;
    int code;
    if (!data) {
        return TCL_ERROR;
    }
    bytes = Tcl_GetByteArrayFromObj(data, &n);
    code = TuiImgFile_Decode(interp, bytes, (int)n, format, out);
    Tcl_DecrRefCount(data);
    if (code == TCL_CONTINUE) {
        return Error(interp, Tcl_ObjPrintf("couldn't recognize data in image file \"%s\"", Tcl_GetString(path)));
    }
    return code;
}

static void Remember(Tcl_Obj **slot, Tcl_Obj *o)
{
    if (o) {
        Tcl_IncrRefCount(o);
    }
    if (*slot) {
        Tcl_DecrRefCount(*slot);
    }
    *slot = o;
}

static int PhotoApplied(Tcl_Interp *interp, void *cd)
{
    TuiImage *m = (TuiImage *)cd;
    Tcl_Obj *data = m->set.opts[P_DATA], *file = m->set.opts[P_FILE];
    Pixels px;
    int code = TCL_OK, load = 0;

    if (m->p.width < 0) {
        m->p.width = 0;
    }
    if (m->p.height < 0) {
        m->p.height = 0;
    }
    if (*Tcl_GetString(file)) {
        if (file != m->loaded[0]) {
            code = LoadFile(interp, file, m->p.format, &px);
            load = 1;
        }
    } else if (*Tcl_GetString(data) && data != m->loaded[1]) {
        code = DecodeData(interp, data, m->p.format, &px);
        load = 1;
        if (code == TCL_CONTINUE) {
            code = Error(interp, Tcl_NewStringObj("couldn't recognize image data", -1));
        }
    }
    if (code != TCL_OK) {
        return TCL_ERROR;
    }
    if (load) {
        Region r;
        memset(&r, 0, sizeof r);
        r.zx = r.zy = r.sx = r.sy = r.set = r.shrink = 1;
        if (m->px.p) {
            memset(m->px.p, 0, (size_t)m->px.w * (size_t)m->px.h * 4);
        }
        code = Resize(interp, m, m->p.width > 0 ? m->p.width : px.w, m->p.height > 0 ? m->p.height : px.h);
        if (code == TCL_OK) {
            code = PutPixels(interp, m, &px, &r);
        }
        ckfree((char *)px.p);
        if (code != TCL_OK) {
            return TCL_ERROR;
        }
    } else if (Resize(interp, m, m->p.width > 0 ? m->p.width : m->px.w, m->p.height > 0 ? m->p.height : m->px.h) !=
               TCL_OK) {
        return TCL_ERROR;
    }
    Remember(&m->loaded[0], file);
    Remember(&m->loaded[1], data);
    Changed(m, 0);
    return TCL_OK;
}

static int LoadXbm(Tcl_Interp *interp, Tcl_Obj *file, Tcl_Obj *data, int *w, int *h, unsigned char **bits)
{
    int ok;
    *bits = NULL;
    if (*Tcl_GetString(file)) {
        if (!(data = ReadFile(interp, file, 0))) {
            return TCL_ERROR;
        }
    } else {
        Tcl_IncrRefCount(data);
    }
    ok = !*Tcl_GetString(data) || TuiImgFile_Xbm(Tcl_GetString(data), w, h, bits);
    Tcl_DecrRefCount(data);
    return ok ? TCL_OK : Error(interp, Tcl_NewStringObj("format error in bitmap data", -1));
}

int TuiImgFile_ReadXbm(Tcl_Interp *interp, const char *path, int *w, int *h, unsigned char **bits)
{
    Tcl_Obj *file = Tcl_NewStringObj(path, -1), *none = Tcl_NewObj();
    int code;
    Tcl_IncrRefCount(file);
    Tcl_IncrRefCount(none);
    code = LoadXbm(interp, file, none, w, h, bits);
    Tcl_DecrRefCount(none);
    Tcl_DecrRefCount(file);
    return code == TCL_OK && *bits;
}

static int BitmapApplied(Tcl_Interp *interp, void *cd)
{
    TuiImage *m = (TuiImage *)cd;
    Tcl_Obj **o = m->set.opts;
    unsigned char *bits, *mask;
    int w = 0, h = 0, mw = 0, mh = 0, i;

    if (LoadXbm(interp, o[B_FILE], o[B_DATA], &w, &h, &bits) != TCL_OK) {
        return TCL_ERROR;
    }
    if (LoadXbm(interp, o[B_MASKFILE], o[B_MASKDATA], &mw, &mh, &mask) != TCL_OK) {
        if (bits) {
            ckfree((char *)bits);
        }
        return TCL_ERROR;
    }
    if (mask && (!bits || w != mw || h != mh)) {
        ckfree((char *)mask);
        if (bits) {
            ckfree((char *)bits);
        }
        return Error(interp, Tcl_NewStringObj(
                                 bits ? "bitmap and mask have different sizes" : "can't have mask without bitmap", -1));
    }
    if (Resize(interp, m, w, h) == TCL_OK) {
        for (i = 0; i < w * h; i++) {
            m->px.p[4 * (size_t)i] = bits[i];
            m->px.p[4 * (size_t)i + 3] = mask ? mask[i] : bits[i] || *Tcl_GetString(o[B_BG]);
        }
    }
    if (mask) {
        ckfree((char *)mask);
    }
    if (bits) {
        ckfree((char *)bits);
    }
    Changed(m, 0);
    return TCL_OK;
}

/* ------------------------------------------------------------------ 表示 */

static int CeilDiv(int a, int b)
{
    return (a + b - 1) / b;
}

void TuiImage_Cells(TuiImage *img, int row, int *w, int *h)
{
    if (img->text) {
        TextLayout tl;
        TuiText_Layout(&tl, img->text, 0);
        *w = tl.width;
        *h = row || tl.count < 1 ? 1 : tl.count;
        TuiText_Free(&tl);
        return;
    }
    *w = CeilDiv(img->px.w, cellW);
    *h = CeilDiv(img->px.h, cellH);
    if (row && *h > 1) {
        *w = (*w + *h / 2) / *h;
        *h = 1;
    }
    if (*w < 1) {
        *w = 1;
    }
}

/* 範囲の平均の色。半分以上が透明ならCLEAR。 */
static int Average(const TuiImage *m, double x0, double y0, double x1, double y1)
{
    int ix0 = (int)x0, iy0 = (int)y0, ix1 = (int)x1 + (x1 > (int)x1), iy1 = (int)y1 + (y1 > (int)y1), x, y;
    double sum[4] = {0, 0, 0, 0}, n;
    if (ix1 > m->px.w) {
        ix1 = m->px.w;
    }
    if (iy1 > m->px.h) {
        iy1 = m->px.h;
    }
    if (ix0 >= ix1 || iy0 >= iy1) {
        return CLEAR;
    }
    for (y = iy0; y < iy1; y++) {
        const unsigned char *p = m->px.p + ((size_t)y * (size_t)m->px.w + (size_t)ix0) * 4;
        for (x = ix0; x < ix1; x++, p += 4) {
            sum[0] += p[0] * p[3];
            sum[1] += p[1] * p[3];
            sum[2] += p[2] * p[3];
            sum[3] += p[3];
        }
    }
    n = (double)(ix1 - ix0) * (iy1 - iy0);
    if (m->bitmap) { /* 1ピクセルの線が消えないよう、前景が1/8あれば前景とみなす */
        if (sum[0] * 8 >= n) {
            return m->b.fg;
        }
        return sum[3] * 2 > n ? m->b.bg : CLEAR;
    }
    if (sum[3] * 2 <= n * 255) {
        return CLEAR;
    }
    return (int)(sum[0] / sum[3] + 0.5) << 16 | (int)(sum[1] / sum[3] + 0.5) << 8 | (int)(sum[2] / sum[3] + 0.5);
}

int TuiImage_Pixels(const char *name, int *w, int *h)
{
    TuiImage *m = *name ? Existing(name) : NULL;
    *w = m ? m->px.w : 0;
    *h = m ? m->px.h : 0;
    return m != NULL;
}

int TuiImage_Color(TuiImage *img, double x0, double y0, double x1, double y1, int *color)
{
    if (x0 < 0) {
        x0 = 0;
    }
    if (y0 < 0) {
        y0 = 0;
    }
    if (x1 <= x0 || y1 <= y0) {
        return 0;
    }
    *color = Average(img, x0, y0, x1, y1);
    return *color != CLEAR;
}

const char *TuiImage_Text(const TuiImage *img)
{
    return img->text;
}

const unsigned char *TuiImage_Rgba(const TuiImage *img, int *w, int *h, unsigned *version)
{
    if (img->text || img->bitmap || !img->px.p || img->px.w < 1 || img->px.h < 1) {
        return NULL;
    }
    *w = img->px.w;
    *h = img->px.h;
    *version = img->version;
    return img->px.p;
}

void TuiImage_CellSize(int *w, int *h)
{
    *w = cellW;
    *h = cellH;
}

static const Grid *GetGrid(TuiImage *m, int row)
{
    Grid *g = &m->grid[row];
    double sx, sy;
    int x, y, k, small;
    if (g->c) {
        return g;
    }
    TuiImage_Cells(m, row, &g->w, &g->h);
    small = row && m->px.h > cellH;
    sx = small ? (double)m->px.w / g->w : cellW;
    sy = (small ? (double)m->px.h : cellH) / 2;
    g->c = (int *)ckalloc(sizeof(int) * 2 * (unsigned)g->w * (unsigned)g->h);
    for (y = 0; y < g->h; y++) {
        for (x = 0; x < g->w; x++) {
            for (k = 0; k < 2; k++) {
                g->c[2 * (y * g->w + x) + k] = Average(m, x * sx, (2 * y + k) * sy, (x + 1) * sx, (2 * y + k + 1) * sy);
            }
        }
    }
    return g;
}

/* 反転中は、文字と背景の色を入れ替えて渡すと、意図した色で表示される。 */
static void Put(Draw *d, int x, int y, unsigned ch, int color, int back, int rev)
{
    if (rev) {
        TuiDraw_Char(d, x, y, ch, back, color, TUI_REVERSE);
    } else {
        TuiDraw_Char(d, x, y, ch, color, back, 0);
    }
}

void TuiImage_Draw(TuiImage *img, int row, Draw *d, int x, int y, int fg, int bg, int attr)
{
    const Grid *g;
    int i, j, rev = attr & TUI_REVERSE, place;
    if (img->text) {
        TextLayout tl;
        TuiText_Layout(&tl, img->text, 0);
        for (i = 0; i < tl.count && (i == 0 || !row); i++) {
            TuiDraw_Text(d, x, y + i, tl.lines[i].s, tl.lines[i].bytes, fg, bg, attr);
        }
        TuiText_Free(&tl);
        return;
    }
    g = GetGrid(img, row);
    /* 端末が画素で描けるなら、ここで描いた半分のブロックは、見えている範囲を画素の画像に差し替える */
    place = TuiGraphics_Place(img, row, d, x, y, g->w, g->h, rev ? fg : bg);
    for (j = 0; j < g->h; j++) {
        if (d->oy + y + j < d->y0 || d->oy + y + j >= d->y1) {
            continue;
        }
        for (i = 0; i < g->w; i++) {
            int up = g->c[2 * (j * g->w + i)], lo = g->c[2 * (j * g->w + i) + 1];
            if (up == CLEAR && lo == CLEAR) {
                continue;
            }
            if (up == TUI_DEFAULT_COLOR) {
                up = rev ? bg : fg;
            }
            if (lo == TUI_DEFAULT_COLOR) {
                lo = rev ? bg : fg;
            }
            if (TuiUtf_Ambiguous() == 2) {
                /* 半分のブロックが2桁になる端末では、1セルを1色で塗る。既定色も塗れるよう、反転した空白で描く */
                int c = up == CLEAR ? lo : lo == CLEAR ? up : TuiGlyph_Mix(up, lo);
                TuiDraw_Char(d, x + i, y + j, ' ', c, rev ? fg : bg, TUI_REVERSE);
                continue;
            }
            /* 既定色は、文字の側でしか使えない。 */
            if (up == lo) {
                Put(d, x + i, y + j, 0x2588, up, rev ? fg : bg, rev);
            } else if (lo == CLEAR) {
                Put(d, x + i, y + j, 0x2580, up, rev ? fg : bg, rev);
            } else if (up == CLEAR) {
                Put(d, x + i, y + j, 0x2584, lo, rev ? fg : bg, rev);
            } else if (lo < 0) {
                Put(d, x + i, y + j, 0x2584, lo, up, rev);
            } else {
                Put(d, x + i, y + j, 0x2580, up, lo, rev);
            }
        }
    }
    /* 描き終えてから、画像のセルだと印を付ける(描くと印が消える) */
    for (j = 0; place && j < g->h; j++) {
        for (i = 0; i < g->w; i++) {
            TuiGraphics_Own(place, d, x + i, y + j,
                            g->c[2 * (j * g->w + i)] != CLEAR || g->c[2 * (j * g->w + i) + 1] != CLEAR);
        }
    }
}

Compound TuiImage_Compound(TuiImage *img, int row, const char *how, int tw, int th)
{
    Compound c;
    int gap = tw > 0; /* 画像と文字の間は1文字空ける */
    memset(&c, 0, sizeof c);
    c.text = 1;
    c.w = tw;
    c.h = th;
    if (!img || strcmp(how, "text") == 0) {
        return c;
    }
    TuiImage_Cells(img, row, &c.w, &c.h);
    c.image = 1;
    if (!*how || strcmp(how, "none") == 0 || strcmp(how, "image") == 0) {
        c.text = 0;
        return c;
    }
    if (strcmp(how, "center") == 0) {
        int w = c.w, h = c.h;
        if (tw > c.w) {
            c.w = tw;
        }
        if (th > c.h) {
            c.h = th;
        }
        c.ix = (c.w - w) / 2;
        c.iy = (c.h - h) / 2;
        c.tx = (c.w - tw) / 2;
        c.ty = (c.h - th) / 2;
        return c;
    }
    if (!row && (strcmp(how, "top") == 0 || strcmp(how, "bottom") == 0)) {
        int w = c.w, h = c.h;
        if (!gap) {
            c.text = 0;
            return c;
        }
        if (tw > c.w) {
            c.w = tw;
        }
        c.ix = (c.w - w) / 2;
        c.tx = (c.w - tw) / 2;
        if (*how == 't') {
            c.ty = h;
        } else {
            c.iy = th;
        }
        c.h = h + th;
        return c;
    }
    {
        int w = c.w, h = c.h;
        if (strcmp(how, "right") == 0) {
            c.ix = tw + gap;
        } else {
            c.tx = w + gap;
        }
        c.w = w + gap + tw;
        if (th > c.h) {
            c.h = th;
        }
        c.iy = (c.h - h) / 2;
        c.ty = (c.h - th) / 2;
    }
    return c;
}

/* ------------------------------------------------------ photoのコマンド */

enum {
    O_BACKGROUND = 1,
    O_COMPOSITING = 2,
    O_FORMAT = 4,
    O_FROM = 8,
    O_GRAYSCALE = 16,
    O_SHRINK = 32,
    O_SUBSAMPLE = 64,
    O_TO = 128,
    O_ZOOM = 256
};

typedef struct PhotoArgs {
    Region r;
    const char *format;
    int bg, gray;
} PhotoArgs;

/* objv[i]以降のオプションを読む。allowedに無いものがあれば使い方を示す。 */
static int ParseArgs(Tcl_Interp *interp, int i, int objc, Tcl_Obj *const objv[], int allowed, int first,
                     const char *usage, PhotoArgs *a)
{
    static const struct {
        const char *name;
        int bit;
    } opts[] = {{"-background", O_BACKGROUND},
                {"-compositingrule", O_COMPOSITING},
                {"-format", O_FORMAT},
                {"-from", O_FROM},
                {"-grayscale", O_GRAYSCALE},
                {"-shrink", O_SHRINK},
                {"-subsample", O_SUBSAMPLE},
                {"-to", O_TO},
                {"-zoom", O_ZOOM}};

    memset(a, 0, sizeof *a);
    a->format = "";
    a->bg = TUI_DEFAULT_COLOR;
    a->r.zx = a->r.zy = a->r.sx = a->r.sy = 1;
    while (i < objc) {
        const char *s = Tcl_GetString(objv[i]);
        size_t len = strlen(s);
        int k, bit = 0, v[4], n = 0;
        for (k = 0; k < 9 && len > 1; k++) {
            if ((opts[k].bit & allowed) && strncmp(opts[k].name, s, len) == 0) {
                bit = opts[k].bit;
                break;
            }
        }
        if (!bit) {
            Tcl_Obj *msg;
            if (*s != '-' || first == i) {
                return Usage(interp, 2, objv, usage);
            }
            msg = Tcl_ObjPrintf("unrecognized option \"%s\": must be ", s);
            for (k = 0; k < 9; k++) {
                if (!(opts[k].bit & allowed)) {
                    continue;
                }
                Tcl_AppendPrintfToObj(msg, "%s%s%s", n ? ", " : "", allowed < 2 * opts[k].bit ? "or " : "",
                                      opts[k].name);
                n = 1;
            }
            return Error(interp, msg);
        }
        i++;
        if (bit == O_GRAYSCALE) {
            a->gray = 1;
            continue;
        }
        if (bit == O_SHRINK) {
            a->r.shrink = 1;
            continue;
        }
        if (bit & (O_BACKGROUND | O_COMPOSITING | O_FORMAT)) {
            if (i >= objc) {
                return Error(interp, Tcl_ObjPrintf("the \"%s\" option requires a value", opts[k].name));
            }
            s = Tcl_GetString(objv[i++]);
            if (bit == O_FORMAT) {
                a->format = s;
            } else if (bit == O_BACKGROUND) {
                if (TuiGet_Color(interp, s, &a->bg) != TCL_OK) {
                    return TCL_ERROR;
                }
            } else if (strcmp(s, "set") == 0) {
                a->r.set = 1;
            } else if (strcmp(s, "overlay") != 0) {
                return Error(interp, Tcl_ObjPrintf("bad compositing rule \"%s\": must be overlay or set", s));
            }
            continue;
        }
        while (n < (bit == O_FROM || bit == O_TO ? 4 : 2) && i < objc &&
               Tcl_GetIntFromObj(NULL, objv[i], &v[n]) == TCL_OK) {
            n++;
            i++;
        }
        if (!n) {
            return Error(interp, Tcl_ObjPrintf("the \"%s\" option requires one %s integer values", opts[k].name,
                                               bit == O_FROM || bit == O_TO ? "to four" : "or two"));
        }
        if (n % 2) {
            v[n] = v[n - 1], n++;
        }
        if (bit == O_FROM || bit == O_TO) {
            for (k = 0; k < n; k++) {
                if (v[k] < 0) {
                    return Error(interp, Tcl_ObjPrintf("value(s) for the %s option must be non-negative",
                                                       bit == O_FROM ? "-from" : "-to"));
                }
            }
            if (n == 4 && v[2] < v[0]) {
                k = v[0];
                v[0] = v[2];
                v[2] = k;
            }
            if (n == 4 && v[3] < v[1]) {
                k = v[1];
                v[1] = v[3];
                v[3] = k;
            }
            memcpy(bit == O_FROM ? a->r.from : a->r.to, v, sizeof(int) * (size_t)n);
            if (bit == O_FROM) {
                a->r.nFrom = n;
            } else {
                a->r.nTo = n;
            }
        } else if (bit == O_ZOOM) {
            if (v[0] < 1 || v[1] < 1) {
                return Error(interp, Tcl_NewStringObj("value(s) for the -zoom option must be positive", -1));
            }
            a->r.zx = v[0];
            a->r.zy = v[1];
        } else {
            a->r.sx = v[0] ? v[0] : 1;
            a->r.sy = v[1] ? v[1] : 1;
        }
    }
    return TCL_OK;
}

/* 色の一覧(行のリスト)を画素にする。 */
static int ParseColors(Tcl_Interp *interp, Tcl_Obj *data, Pixels *px)
{
    Tcl_Size rows, cols, x, y;
    Tcl_Obj **row, **col;
    px->p = NULL;
    px->w = px->h = 0;
    if (Tcl_ListObjGetElements(interp, data, &rows, &row) != TCL_OK) {
        return TCL_ERROR;
    }
    for (y = 0; y < rows; y++) {
        if (Tcl_ListObjGetElements(interp, row[y], &cols, &col) != TCL_OK) {
            goto fail;
        }
        if (y == 0) {
            if (!cols) {
                return TCL_OK;
            }
            if (!TuiPixels_Valid((double)cols, (double)rows)) {
                Error(interp, Tcl_NewStringObj("not enough free memory for image buffer", -1));
                goto fail;
            }
            px->w = (int)cols;
            px->h = (int)rows;
            px->p = (unsigned char *)ckalloc((unsigned)cols * (unsigned)rows * 4);
        } else if (cols != px->w) {
            Error(interp, Tcl_NewStringObj("all elements of color list must have the same number of elements", -1));
            goto fail;
        }
        for (x = 0; x < cols; x++) {
            unsigned char *p = px->p + ((size_t)y * (size_t)cols + (size_t)x) * 4;
            const char *s = Tcl_GetString(col[x]);
            int c = 0;
            if (*s && (TuiGet_Color(NULL, s, &c) != TCL_OK || c < 0)) {
                Error(interp, Tcl_ObjPrintf("can't parse color \"%s\"", s));
                goto fail;
            }
            p[0] = (unsigned char)(c >> 16 & 255);
            p[1] = (unsigned char)(c >> 8 & 255);
            p[2] = (unsigned char)(c & 255);
            p[3] = *s ? 255 : 0;
        }
    }
    return TCL_OK;
fail:
    if (px->p) {
        ckfree((char *)px->p);
    }
    return TCL_ERROR;
}

/* dataとwriteの対象を切り出す。-fromは範囲外ならエラー。 */
static int Extract(Tcl_Interp *interp, const TuiImage *m, const PhotoArgs *a, Pixels *out)
{
    int x0 = 0, y0 = 0, x1 = m->px.w, y1 = m->px.h, x, y, k;
    if (a->r.nFrom) {
        if (a->r.from[0] > m->px.w || a->r.from[1] > m->px.h ||
            (a->r.nFrom == 4 && (a->r.from[2] > m->px.w || a->r.from[3] > m->px.h))) {
            return Error(interp, Tcl_NewStringObj("coordinates for -from option extend outside image", -1));
        }
        x0 = a->r.from[0];
        y0 = a->r.from[1];
        if (a->r.nFrom == 4) {
            x1 = a->r.from[2];
            y1 = a->r.from[3];
        }
        if (x1 < x0) {
            x = x0;
            x0 = x1;
            x1 = x;
        }
        if (y1 < y0) {
            y = y0;
            y0 = y1;
            y1 = y;
        }
    }
    out->w = x1 - x0;
    out->h = y1 - y0;
    out->p = (unsigned char *)ckalloc((unsigned)out->w * (unsigned)out->h * 4 + 1);
    for (y = y0; y < y1; y++) {
        for (x = x0; x < x1; x++) {
            unsigned char *d = out->p + ((size_t)(y - y0) * (size_t)out->w + (size_t)(x - x0)) * 4;
            memcpy(d, m->px.p + ((size_t)y * (size_t)m->px.w + (size_t)x) * 4, 4);
            if (a->bg >= 0) {
                int al = d[3];
                for (k = 0; k < 3; k++) {
                    d[k] = (unsigned char)((d[k] * al + (a->bg >> (16 - 8 * k) & 255) * (255 - al)) / 255);
                }
                d[3] = 255;
            }
            if (a->gray) {
                d[0] = d[1] = d[2] = (unsigned char)((11 * d[0] + 16 * d[1] + 5 * d[2] + 16) >> 5);
            }
        }
    }
    return TCL_OK;
}

static int PhotoData(Tcl_Interp *interp, TuiImage *m, int objc, Tcl_Obj *const objv[])
{
    PhotoArgs a;
    Pixels px;
    Tcl_Obj *res;
    Tcl_Size n;
    int x, y;
    if (ParseArgs(interp, 2, objc, objv, O_BACKGROUND | O_FORMAT | O_FROM | O_GRAYSCALE, 2, "?-option value ...?",
                  &a) != TCL_OK ||
        Extract(interp, m, &a, &px) != TCL_OK) {
        return TCL_ERROR;
    }
    if (*a.format) {
        res = TuiImgFile_Encode(interp, &px, a.format);
    } else {
        Tcl_DString all; /* 文字列としてもTkと同じになるよう、直接組み立てる */
        Tcl_DStringInit(&all);
        for (y = 0; y < px.h && px.w > 0; y++) {
            Tcl_DString row;
            Tcl_DStringInit(&row);
            for (x = 0; x < px.w; x++) {
                const unsigned char *p = px.p + ((size_t)y * (size_t)px.w + (size_t)x) * 4;
                char buf[16];
                sprintf(buf, "%s#%02x%02x%02x", x ? " " : "", p[0], p[1], p[2]);
                Tcl_DStringAppend(&row, buf, -1);
            }
            Tcl_DStringAppendElement(&all, Tcl_DStringValue(&row));
            Tcl_DStringFree(&row);
        }
        res = Tcl_NewStringObj(Tcl_DStringValue(&all), Tcl_DStringLength(&all));
        Tcl_DStringFree(&all);
        Tcl_ListObjLength(NULL, res, &n); /* リストとしても扱えるようにする */
    }
    ckfree((char *)px.p);
    if (!res) {
        return TCL_ERROR;
    }
    Tcl_SetObjResult(interp, res);
    return TCL_OK;
}

static int PhotoWrite(Tcl_Interp *interp, TuiImage *m, int objc, Tcl_Obj *const objv[])
{
    PhotoArgs a;
    Pixels px;
    Tcl_Obj *data;
    Tcl_Channel ch;
    const char *name, *dot;
    int code;
    if (objc < 3) {
        return Usage(interp, 2, objv, "fileName ?-option value ...?");
    }
    if (ParseArgs(interp, 3, objc, objv, O_BACKGROUND | O_FORMAT | O_FROM | O_GRAYSCALE, 2,
                  "fileName ?-option value ...?", &a) != TCL_OK) {
        return TCL_ERROR;
    }
    name = Tcl_GetString(objv[2]);
    /* 形式の指定が無ければ、拡張子で決める。 */
    if (!*a.format) {
        a.format = (dot = strrchr(name, '.')) != NULL && (strcmp(dot, ".ppm") == 0 || strcmp(dot, ".pgm") == 0) ? "ppm"
                                                                                                                : "png";
    }
    if (Extract(interp, m, &a, &px) != TCL_OK) {
        return TCL_ERROR;
    }
    data = TuiImgFile_Encode(interp, &px, a.format);
    ckfree((char *)px.p);
    if (!data) {
        return TCL_ERROR;
    }
    Tcl_IncrRefCount(data);
    ch = Tcl_FSOpenFileChannel(interp, objv[2], "w", 0666);
    code = ch ? TCL_OK : TCL_ERROR;
    if (ch) {
        Tcl_SetChannelOption(NULL, ch, "-translation", "binary");
        if (Tcl_WriteObj(ch, data) < 0) {
            code = Error(interp, Tcl_ObjPrintf("error writing \"%s\": %s", name, Tcl_PosixError(interp)));
        }
        if (Tcl_Close(code == TCL_OK ? interp : NULL, ch) != TCL_OK) {
            code = TCL_ERROR;
        }
    }
    Tcl_DecrRefCount(data);
    return code;
}

static int PhotoPut(Tcl_Interp *interp, TuiImage *m, int objc, Tcl_Obj *const objv[], int read)
{
    PhotoArgs a;
    Pixels px;
    int code;
    const char *usage = read ? "fileName ?-option value ...?" : "data ?-option value ...?";
    if (objc < 3) {
        return Usage(interp, 2, objv, usage);
    }
    if (ParseArgs(interp, 3, objc, objv, read ? O_FORMAT | O_FROM | O_SHRINK | O_TO : O_FORMAT | O_TO, 2, usage, &a) !=
        TCL_OK) {
        return TCL_ERROR;
    }
    if (read) {
        code = LoadFile(interp, objv[2], a.format, &px);
    } else {
        code = DecodeData(interp, objv[2], a.format, &px);
        if (code == TCL_CONTINUE) {
            code = ParseColors(interp, objv[2], &px);
        } else if (code == TCL_ERROR) {
            return TCL_ERROR;
        }
    }
    if (code != TCL_OK) {
        return TCL_ERROR;
    }
    if (!px.p) {
        return TCL_OK;
    }
    if (a.r.nFrom &&
        (a.r.from[0] > px.w || a.r.from[1] > px.h || (a.r.nFrom == 4 && (a.r.from[2] > px.w || a.r.from[3] > px.h)))) {
        ckfree((char *)px.p);
        return Error(interp, Tcl_NewStringObj("coordinates for -from option extend outside source image", -1));
    }
    a.r.set = 1;
    code = PutPixels(interp, m, &px, &a.r);
    ckfree((char *)px.p);
    return code;
}

static int PhotoPoint(Tcl_Interp *interp, const TuiImage *m, Tcl_Obj *xo, Tcl_Obj *yo, const char *what,
                      unsigned char **p)
{
    int x, y;
    if (Tcl_GetIntFromObj(interp, xo, &x) != TCL_OK || Tcl_GetIntFromObj(interp, yo, &y) != TCL_OK) {
        return TCL_ERROR;
    }
    if (x < 0 || y < 0 || x >= m->px.w || y >= m->px.h) {
        return Error(interp, Tcl_ObjPrintf("%s %s: coordinates out of range", Name(m), what));
    }
    *p = m->px.p + ((size_t)y * (size_t)m->px.w + (size_t)x) * 4;
    return TCL_OK;
}

static int PhotoTransparency(Tcl_Interp *interp, TuiImage *m, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"get", "set", NULL};
    unsigned char *p;
    int k, v;
    if (objc < 3) {
        return Usage(interp, 2, objv, "option ?arg ...?");
    }
    if (Tcl_GetIndexFromObj(interp, objv[2], subs, "option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    if (objc != 5 + k) {
        return Usage(interp, 3, objv, k ? "x y boolean" : "x y");
    }
    if (PhotoPoint(interp, m, objv[3], objv[4], k ? "transparency set" : "transparency get", &p) != TCL_OK) {
        return TCL_ERROR;
    }
    if (!k) {
        Tcl_SetObjResult(interp, Tcl_NewBooleanObj(!p[3]));
        return TCL_OK;
    }
    if (Tcl_GetBooleanFromObj(interp, objv[5], &v) != TCL_OK) {
        return TCL_ERROR;
    }
    p[3] = v ? 0 : 255;
    Changed(m, 0);
    return TCL_OK;
}

static int PhotoCopy(Tcl_Interp *interp, TuiImage *m, int objc, Tcl_Obj *const objv[])
{
    static const char *const usage = "source-image ?-compositingrule rule? ?-from x1 y1 x2 y2? ?-to x1 y1 x2 y2? "
                                     "?-zoom x y? ?-subsample x y?";
    PhotoArgs a;
    TuiImage *src;
    Pixels px;
    if (objc < 3) {
        return Usage(interp, 2, objv, usage);
    }
    src = Existing(Tcl_GetString(objv[2]));
    if (!src || src->bitmap) {
        return Error(interp,
                     Tcl_ObjPrintf("image \"%s\" doesn't exist or is not a photo image", Tcl_GetString(objv[2])));
    }
    if (ParseArgs(interp, 3, objc, objv, O_COMPOSITING | O_FROM | O_SHRINK | O_SUBSAMPLE | O_TO | O_ZOOM, 2, usage,
                  &a) != TCL_OK) {
        return TCL_ERROR;
    }
    if (a.r.nFrom == 4 && (a.r.from[2] > src->px.w || a.r.from[3] > src->px.h)) {
        return Error(interp, Tcl_NewStringObj("coordinates for -from option extend outside source image", -1));
    }
    px = src->px;
    return px.p ? PutPixels(interp, m, &px, &a.r) : TCL_OK;
}

static int ImageObjCmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const photo[] = {"blank", "cget", "configure", "copy",         "data",  "get",
                                        "put",   "read", "redither",  "transparency", "write", NULL};
    static const char *const bitmap[] = {"cget", "configure", NULL};
    TuiImage *m = (TuiImage *)cd;
    const char *sub;
    unsigned char *p;
    int k, changed;

    if (objc < 2) {
        return Usage(interp, 1, objv, "option ?arg ...?");
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], m->bitmap ? bitmap : photo, "option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    sub = m->bitmap ? bitmap[k] : photo[k];
    if (strcmp(sub, "cget") == 0) {
        if (objc != 3) {
            return Usage(interp, 2, objv, "option");
        }
        return TuiSet_Cget(interp, &m->set, objv[2]);
    }
    if (strcmp(sub, "configure") == 0) {
        return TuiSet_Configure(interp, &m->set, objc - 2, objv + 2, m->bitmap ? BitmapApplied : PhotoApplied, m,
                                &changed);
    }
    switch (*sub) {
    case 'b':
        if (objc != 2) {
            return Usage(interp, 2, objv, NULL);
        }
        if (m->px.p) {
            memset(m->px.p, 0, (size_t)m->px.w * (size_t)m->px.h * 4);
        }
        Changed(m, 0);
        return TCL_OK;
    case 'c':
        return PhotoCopy(interp, m, objc, objv);
    case 'd':
        return PhotoData(interp, m, objc, objv);
    case 'g':
        if (objc != 4) {
            return Usage(interp, 2, objv, "x y");
        }
        if (PhotoPoint(interp, m, objv[2], objv[3], "get", &p) != TCL_OK) {
            return TCL_ERROR;
        }
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("%d %d %d", p[0], p[1], p[2]));
        TuiResult_List(interp);
        return TCL_OK;
    case 'p':
        return PhotoPut(interp, m, objc, objv, 0);
    case 'r':
        if (strcmp(sub, "read") == 0) {
            return PhotoPut(interp, m, objc, objv, 1);
        }
        return objc == 2 ? TCL_OK : Usage(interp, 2, objv, NULL);
    case 't':
        return PhotoTransparency(interp, m, objc, objv);
    default:
        return PhotoWrite(interp, m, objc, objv);
    }
}

static void ImageDeleted(ClientData cd)
{
    TuiImage *m = (TuiImage *)cd;
    int i;
    m->cmd = NULL;
    TuiSet_Free(&m->set);
    for (i = 0; i < 4; i++) {
        Remember(&m->loaded[i], NULL);
    }
    if (m->px.p) {
        ckfree((char *)m->px.p);
    }
    memset(&m->px, 0, sizeof m->px);
    if (m->text) {
        ckfree(m->text);
    }
    m->text = NULL;
    Changed(m, 1);
    Reap(m);
}

/* ---------------------------------------------------------- imageコマンド */

static int Create(Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    const char *type, *name = NULL;
    char buf[32];
    Tcl_CmdInfo info;
    TuiImage *m;
    int bitmap, i = 3, changed;

    if (objc < 3) {
        return Usage(interp, 2, objv, "type ?name? ?-option value ...?");
    }
    type = Tcl_GetString(objv[2]);
    bitmap = strcmp(type, "bitmap") == 0;
    if (!bitmap && strcmp(type, "photo") != 0) {
        return Error(interp, Tcl_ObjPrintf("image type \"%s\" doesn't exist", type));
    }
    if (objc > 3 && Tcl_GetString(objv[3])[0] != '-') {
        name = Tcl_GetString(objv[i++]);
        if (strcmp(name, ".") == 0) {
            return Error(interp, Tcl_NewStringObj("images may not be named the same as the main window", -1));
        }
    } else {
        do {
            sprintf(buf, "image%d", ++serial);
        } while (Existing(buf) || Tcl_GetCommandInfo(interp, buf, &info));
        name = buf;
    }
    m = Existing(name);
    if (m) {
        Tcl_DeleteCommandFromToken(interp, m->cmd);
    }
    m = Entry(name, 1);
    m->bitmap = bitmap;
    m->set.specs = bitmap ? bitmapSpecs : photoSpecs;
    m->set.rec = bitmap ? (void *)&m->b : (void *)&m->p;
    m->set.recSize = bitmap ? sizeof m->b : sizeof m->p;
    m->set.state = &m->unused;
    m->cmd = Tcl_CreateObjCommand(interp, name, ImageObjCmd, m, ImageDeleted);
    TuiSet_Init(NULL, &m->set);
    if (objc - i == 1) {
        Error(interp, Tcl_ObjPrintf("value for \"%s\" missing", Tcl_GetString(objv[i])));
    } else if (objc == i || TuiSet_Configure(interp, &m->set, objc - i, objv + i, bitmap ? BitmapApplied : PhotoApplied,
                                             m, &changed) == TCL_OK) {
        Changed(m, 1); /* 同じ名前を待っていたウィジェットに知らせる */
        Tcl_SetObjResult(interp, Tcl_NewStringObj(name, -1));
        return TCL_OK;
    }
    Tcl_DeleteCommandFromToken(interp, m->cmd);
    return TCL_ERROR;
}

int TuiImage_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"create", "delete", "height", "inuse", "names", "type", "types", "width", NULL};

    enum { CREATE, DELETE, HEIGHT, INUSE, NAMES, TYPE, TYPES, WIDTH };

    TuiImage *m;
    Tcl_HashEntry *e;
    Tcl_HashSearch s;
    Tcl_Obj *res;
    int k, i;
    TUI_UNUSED(cd);

    if (objc < 2) {
        return Usage(interp, 1, objv, "option ?args?");
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "option", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    switch (k) {
    case CREATE:
        return Create(interp, objc, objv);
    case DELETE:
        for (i = 2; i < objc; i++) {
            if (CheckName(interp, Tcl_GetString(objv[i])) != TCL_OK) {
                return TCL_ERROR;
            }
            Tcl_DeleteCommandFromToken(interp, Existing(Tcl_GetString(objv[i]))->cmd);
        }
        return TCL_OK;
    case NAMES:
        if (objc != 2) {
            return Usage(interp, 2, objv, NULL);
        }
        res = Tcl_NewListObj(0, NULL);
        if (ready) {
            for (e = Tcl_FirstHashEntry(&images, &s); e; e = Tcl_NextHashEntry(&s)) {
                if (((TuiImage *)Tcl_GetHashValue(e))->cmd) {
                    Tcl_ListObjAppendElement(NULL, res, Tcl_NewStringObj((const char *)Tcl_GetHashKey(&images, e), -1));
                }
            }
        }
        Tcl_SetObjResult(interp, res);
        return TCL_OK;
    case TYPES:
        if (objc != 2) {
            return Usage(interp, 2, objv, NULL);
        }
        Tcl_SetObjResult(interp, Tcl_NewStringObj("photo bitmap", -1));
        return TCL_OK;
    }
    if (objc != 3) {
        return Usage(interp, 2, objv, "name");
    }
    if (CheckName(interp, Tcl_GetString(objv[2])) != TCL_OK) {
        return TCL_ERROR;
    }
    m = Existing(Tcl_GetString(objv[2]));
    Tcl_SetObjResult(interp, k == TYPE    ? Tcl_NewStringObj(m->bitmap ? "bitmap" : "photo", -1)
                             : k == INUSE ? Tcl_NewBooleanObj(m->uses > 0)
                                          : Tcl_NewIntObj(k == WIDTH ? m->px.w : m->px.h));
    return TCL_OK;
}

/* tuitk::imagecell ?幅 高さ? -- 1セルを何ピクセルとみなすか */
int TuiImageCell_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    int w, h;
    Tcl_HashEntry *e;
    Tcl_HashSearch s;
    TUI_UNUSED(cd);
    if (objc == 1) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("%d %d", cellW, cellH));
        return TCL_OK;
    }
    if (objc != 3) {
        return Usage(interp, 1, objv, "?width height?");
    }
    if (Tcl_GetIntFromObj(interp, objv[1], &w) != TCL_OK || Tcl_GetIntFromObj(interp, objv[2], &h) != TCL_OK) {
        return TCL_ERROR;
    }
    if (w < 1 || h < 1 || w > 10000 || h > 10000) {
        return Error(interp, Tcl_NewStringObj("cell size must be between 1 and 10000", -1));
    }
    cellW = w;
    cellH = h;
    if (!ready) {
        return TCL_OK;
    }
    for (e = Tcl_FirstHashEntry(&images, &s); e; e = Tcl_NextHashEntry(&s)) {
        TuiImage *m = (TuiImage *)Tcl_GetHashValue(e);
        int i;
        for (i = 0; i < 2; i++) {
            if (m->grid[i].c) {
                ckfree((char *)m->grid[i].c);
            }
            m->grid[i].c = NULL;
        }
    }
    Changed(NULL, 1);
    return TCL_OK;
}

/* tuitk::imagetext 画像 ?文字? -- 画像の代わりに表示する文字。空なら画像に戻す */
int TuiImageText_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    TuiImage *m;
    const char *s;
    TUI_UNUSED(cd);
    if (objc != 2 && objc != 3) {
        return Usage(interp, 1, objv, "image ?text?");
    }
    if (CheckName(interp, Tcl_GetString(objv[1])) != TCL_OK) {
        return TCL_ERROR;
    }
    m = Existing(Tcl_GetString(objv[1]));
    if (objc == 3) {
        s = Tcl_GetString(objv[2]);
        if (m->text) {
            ckfree(m->text);
        }
        m->text = NULL;
        if (*s) {
            m->text = ckalloc((unsigned)strlen(s) + 1);
            strcpy(m->text, s);
        }
        Changed(m, 1);
    }
    Tcl_SetObjResult(interp, Tcl_NewStringObj(m->text ? m->text : "", -1));
    return TCL_OK;
}
