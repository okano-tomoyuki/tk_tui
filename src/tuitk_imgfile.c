/*
 * tuitk_imgfile.c -- 画像ファイルの読み書き(PNG、GIF、PPM/PGM、XBM)
 *
 * 入力は信用できない前提で、長さと大きさは必ず確かめてから使う。
 * 圧縮の展開には、Tclが公開しているzlibの関数を使う。
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tuitk_image.h"

typedef unsigned char Byte;

int TuiPixels_Valid(double w, double h)
{
    return w >= 0 && h >= 0 && w <= 65535 && h <= 65535 && w * h <= TUI_MAX_PIXELS;
}

static int Fail(Tcl_Interp *interp, const char *msg)
{
    if (interp) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj(msg, -1));
    }
    return TCL_ERROR;
}

static int NewPixels(Tcl_Interp *interp, Pixels *px, double w, double h)
{
    if (w < 1 || h < 1 || !TuiPixels_Valid(w, h)) {
        return Fail(interp, "image dimensions are out of range");
    }
    px->w = (int)w;
    px->h = (int)h;
    px->p = (Byte *)attemptckalloc((unsigned)px->w * (unsigned)px->h * 4);
    if (!px->p) {
        return Fail(interp, "not enough free memory for image buffer");
    }
    memset(px->p, 0, (size_t)px->w * (size_t)px->h * 4);
    return TCL_OK;
}

static void FreePixels(Pixels *px)
{
    if (px->p) {
        ckfree((char *)px->p);
    }
    px->p = NULL;
}

/* ------------------------------------------------------------------- PNG */

static const Byte pngSig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};

static unsigned long Be32(const Byte *s)
{
    return (unsigned long)s[0] << 24 | (unsigned long)s[1] << 16 | (unsigned long)s[2] << 8 | s[3];
}

/* 圧縮されたデータを、ちょうどwantバイトに展開する。足りなければ失敗。 */
static Tcl_Obj *Inflate(Tcl_Interp *interp, Tcl_Obj *in, int want)
{
    Tcl_ZlibStream z;
    Tcl_Obj *out = Tcl_NewObj();
    Tcl_Size n = 0;
    int ok;
    Tcl_IncrRefCount(out);
    if (Tcl_ZlibStreamInit(interp, TCL_ZLIB_STREAM_INFLATE, TCL_ZLIB_FORMAT_ZLIB, 0, NULL, &z) != TCL_OK) {
        Tcl_DecrRefCount(out);
        return NULL;
    }
    ok = Tcl_ZlibStreamPut(z, in, TCL_ZLIB_NO_FLUSH) == TCL_OK && Tcl_ZlibStreamGet(z, out, want) == TCL_OK;
    Tcl_ZlibStreamClose(z);
    if (ok) {
        Tcl_GetByteArrayFromObj(out, &n);
    }
    if (ok && n >= want) {
        return out;
    }
    Tcl_DecrRefCount(out);
    Fail(interp, "PNG image data is corrupt");
    return NULL;
}

typedef struct Png {
    int depth, type, bpp, pal;         /* bppは1画素のビット数、palは色の数 */
    Byte rgba[256][4];
    int keyed;
    unsigned key[3];                   /* tRNSで透明とされた色 */
} Png;

static unsigned Sample(const Png *g, const Byte *row, int i)
{
    if (g->depth == 16) {
        return (unsigned)row[2 * i] << 8 | row[2 * i + 1];
    }
    if (g->depth == 8) {
        return row[i];
    }
    return (unsigned)row[i * g->depth / 8] >> (8 - g->depth - i * g->depth % 8) & ((1u << g->depth) - 1);
}

static Byte Scale(const Png *g, unsigned v)
{
    return (Byte)(g->depth == 16 ? v >> 8 : v * 255 / ((1u << g->depth) - 1));
}

static void PngPixel(const Png *g, const Byte *row, int x, Byte *out)
{
    static const int channels[] = {1, 0, 3, 1, 2, 0, 4};
    int n = channels[g->type], i, color = g->type & 2 ? 3 : 1;
    unsigned v[4];
    for (i = 0; i < n; i++) {
        v[i] = Sample(g, row, x * n + i);
    }
    if (g->type == 3) {
        memcpy(out, g->rgba[v[0] & 255], 4);
        return;
    }
    for (i = 0; i < 3; i++) {
        out[i] = Scale(g, v[color == 3 ? i : 0]);
    }
    out[3] = n > color ? Scale(g, v[color]) : 255;
    if (g->keyed && v[0] == g->key[0] && (color == 1 || (v[1] == g->key[1] && v[2] == g->key[2]))) {
        out[3] = 0;
    }
}

static int Paeth(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

static int PngRowBytes(const Png *g, int w)
{
    return (int)(((double)w * g->bpp + 7) / 8);
}

/* 1回分の走査(インターレースなら7回のうちの1つ)を展開する。戻り値は次の位置、失敗ならNULL。 */
static Byte *PngPass(const Png *g, Byte *s, Pixels *px, int x0, int y0, int dx, int dy)
{
    int w = (px->w - x0 + dx - 1) / dx, h = (px->h - y0 + dy - 1) / dy, n, step = g->bpp >= 8 ? g->bpp / 8 : 1, x, y;
    Byte *prev = NULL;
    if (w <= 0 || h <= 0) {
        return s;
    }
    n = PngRowBytes(g, w);
    for (y = 0; y < h; y++) {
        int filter = *s++;
        if (filter > 4) {
            return NULL;
        }
        for (x = 0; x < n; x++) {
            int a = x >= step ? s[x - step] : 0, b = prev ? prev[x] : 0, c = prev && x >= step ? prev[x - step] : 0;
            int add = filter == 1 ? a : filter == 2 ? b : filter == 3 ? (a + b) / 2 : filter == 4 ? Paeth(a, b, c) : 0;
            s[x] = (Byte)(s[x] + add);
        }
        for (x = 0; x < w; x++) {
            PngPixel(g, s, x, px->p + ((size_t)(y0 + y * dy) * (size_t)px->w + (size_t)(x0 + x * dx)) * 4);
        }
        prev = s;
        s += n;
    }
    return s;
}

static int DecodePng(Tcl_Interp *interp, const Byte *s, int n, Pixels *out)
{
    static const int adam[7][4] = {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4},
                                   {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}};
    static const char *const bad = "PNG image data is corrupt";
    static const int channels[] = {1, 0, 3, 1, 2, 0, 4};
    const Byte *end = s + n;
    Tcl_Obj *idat = NULL, *raw = NULL;
    Png g;
    int laced = 0, i, code = TCL_ERROR, done = 0;
    double want = 0;
    Byte *p;

    memset(&g, 0, sizeof g);
    out->p = NULL;
    for (i = 0; i < 256; i++) {
        g.rgba[i][3] = 255;
    }
    for (s += 8; !done && end - s >= 12;) {
        unsigned long len = Be32(s);
        const Byte *d = s + 8;
        if (len > (unsigned long)(end - s - 12)) {
            goto corrupt;
        }
        if (Tcl_ZlibCRC32(Tcl_ZlibCRC32(0, NULL, 0), s + 4, (int)len + 4) != (unsigned)Be32(d + len)) {
            Fail(interp, "CRC check failed");
            goto done;
        }
        if (memcmp(s + 4, "IHDR", 4) == 0) {
            if (out->p || len != 13) {
                goto corrupt;
            }
            g.depth = d[8];
            g.type = d[9];
            laced = d[12];
            if (g.type > 6 || !channels[g.type] || d[10] || d[11] || laced > 1 ||
                !(g.depth == 8 || (g.depth == 16 && g.type != 3) ||
                  ((g.type == 0 || g.type == 3) && (g.depth == 1 || g.depth == 2 || g.depth == 4)))) {
                goto corrupt;
            }
            g.bpp = channels[g.type] * g.depth;
            if (NewPixels(interp, out, (double)Be32(d), (double)Be32(d + 4)) != TCL_OK) {
                goto done;
            }
        } else if (!out->p) {
            goto corrupt;
        } else if (memcmp(s + 4, "PLTE", 4) == 0) {
            if (len > 768 || len % 3) {
                goto corrupt;
            }
            for (i = 0; i < (int)len / 3; i++) {
                memcpy(g.rgba[i], d + 3 * i, 3);
            }
            g.pal = (int)len / 3;
        } else if (memcmp(s + 4, "tRNS", 4) == 0) {
            if (g.type == 3) {
                for (i = 0; i < (int)len && i < 256; i++) {
                    g.rgba[i][3] = d[i];
                }
            } else if (len >= (unsigned long)(g.type == 2 ? 6 : 2)) {
                for (i = 0; i < (g.type == 2 ? 3 : 1); i++) {
                    g.key[i] = (unsigned)d[2 * i] << 8 | d[2 * i + 1];
                }
                g.keyed = g.type == 0 || g.type == 2;
            }
        } else if (memcmp(s + 4, "IDAT", 4) == 0) {
            if (!idat) {
                idat = Tcl_NewObj();
                Tcl_IncrRefCount(idat);
                Tcl_SetByteArrayObj(idat, NULL, 0);
            }
            {
                Tcl_Size have;
                Byte *b;
                Tcl_GetByteArrayFromObj(idat, &have);
                b = Tcl_SetByteArrayLength(idat, have + (Tcl_Size)len);
                memcpy(b + have, d, len);
            }
        } else if (memcmp(s + 4, "IEND", 4) == 0) {
            done = 1;
        }
        s = d + len + 4;
    }
    if (!out->p || !idat || (g.type == 3 && !g.pal)) {
        goto corrupt;
    }
    for (i = 0; i < (laced ? 7 : 1); i++) {
        int x0 = laced ? adam[i][0] : 0, y0 = laced ? adam[i][1] : 0, dx = laced ? adam[i][2] : 1,
            dy = laced ? adam[i][3] : 1;
        int w = (out->w - x0 + dx - 1) / dx, h = (out->h - y0 + dy - 1) / dy;
        if (w > 0 && h > 0) {
            want += (PngRowBytes(&g, w) + 1.0) * h;
        }
    }
    if (want > 0x7FFFFFF0) {
        goto corrupt;
    }
    raw = Inflate(interp, idat, (int)want);
    if (!raw) {
        goto done;
    }
    p = Tcl_GetByteArrayFromObj(raw, NULL);
    for (i = 0; p && i < (laced ? 7 : 1); i++) {
        p = laced ? PngPass(&g, p, out, adam[i][0], adam[i][1], adam[i][2], adam[i][3])
                  : PngPass(&g, p, out, 0, 0, 1, 1);
    }
    if (!p) {
        goto corrupt;
    }
    code = TCL_OK;
    goto done;
corrupt:
    Fail(interp, bad);
done:
    if (idat) {
        Tcl_DecrRefCount(idat);
    }
    if (raw) {
        Tcl_DecrRefCount(raw);
    }
    if (code != TCL_OK) {
        FreePixels(out);
    }
    return code;
}

static void AppendBytes(Tcl_Obj *o, const void *s, int n)
{
    Tcl_Size have;
    Byte *b;
    Tcl_GetByteArrayFromObj(o, &have);
    b = Tcl_SetByteArrayLength(o, have + n);
    memcpy(b + have, s, (size_t)n);
}

static void PutBe32(Byte *b, unsigned long v)
{
    b[0] = (Byte)(v >> 24);
    b[1] = (Byte)(v >> 16);
    b[2] = (Byte)(v >> 8);
    b[3] = (Byte)v;
}

static void Chunk(Tcl_Obj *o, const char *name, const Byte *s, int n)
{
    Byte b[4];
    unsigned crc = Tcl_ZlibCRC32(Tcl_ZlibCRC32(0, NULL, 0), (const Byte *)name, 4);
    if (n) {
        crc = Tcl_ZlibCRC32(crc, s, n);
    }
    PutBe32(b, (unsigned long)n);
    AppendBytes(o, b, 4);
    AppendBytes(o, name, 4);
    if (n) {
        AppendBytes(o, s, n);
    }
    PutBe32(b, crc);
    AppendBytes(o, b, 4);
}

static Tcl_Obj *EncodePng(Tcl_Interp *interp, const Pixels *px)
{
    Tcl_Obj *raw = Tcl_NewObj(), *out = Tcl_NewObj(), *z;
    Byte head[13] = {0, 0, 0, 0, 0, 0, 0, 0, 8, 6, 0, 0, 0}, *b;
    Tcl_Size n;
    int y, row = px->w * 4;
    Tcl_IncrRefCount(raw);
    b = Tcl_SetByteArrayLength(raw, (row + 1) * px->h);
    for (y = 0; y < px->h; y++, b += row + 1) {
        b[0] = 0;
        memcpy(b + 1, px->p + (size_t)y * (size_t)row, (size_t)row);
    }
    if (Tcl_ZlibDeflate(interp, TCL_ZLIB_FORMAT_ZLIB, raw, TCL_ZLIB_COMPRESS_DEFAULT, NULL) != TCL_OK) {
        Tcl_DecrRefCount(raw);
        Tcl_DecrRefCount(out);
        return NULL;
    }
    Tcl_DecrRefCount(raw);
    z = Tcl_GetObjResult(interp);
    Tcl_IncrRefCount(z);
    Tcl_SetByteArrayObj(out, pngSig, 8);
    PutBe32(head, (unsigned long)px->w);
    PutBe32(head + 4, (unsigned long)px->h);
    Chunk(out, "IHDR", head, 13);
    b = Tcl_GetByteArrayFromObj(z, &n);
    Chunk(out, "IDAT", b, (int)n);
    Chunk(out, "IEND", NULL, 0);
    Tcl_DecrRefCount(z);
    Tcl_ResetResult(interp);
    return out;
}

/* ------------------------------------------------------------------- GIF */

typedef struct Gif {
    const Byte *s, *end;
    int block;
    unsigned long bits;
    int nBits;
} Gif;

/* サブブロックをまたいで1バイト読む。終わりなら-1。 */
static int GifByte(Gif *g)
{
    if (!g->block) {
        if (g->s >= g->end || !*g->s) {
            return -1;
        }
        g->block = *g->s++;
    }
    if (g->s >= g->end) {
        return -1;
    }
    g->block--;
    return *g->s++;
}

static int GifCode(Gif *g, int size)
{
    int v;
    while (g->nBits < size) {
        int b = GifByte(g);
        if (b < 0) {
            return -1;
        }
        g->bits |= (unsigned long)b << g->nBits;
        g->nBits += 8;
    }
    v = (int)(g->bits & ((1ul << size) - 1));
    g->bits >>= size;
    g->nBits -= size;
    return v;
}

static int GifSkip(Gif *g)   /* 残りのサブブロックを読み飛ばす */
{
    g->s += g->block;
    g->block = 0;
    while (g->s < g->end && *g->s) {
        g->s += *g->s + 1;
    }
    if (g->s >= g->end) {
        return 0;
    }
    g->s++;
    return 1;
}

static void GifImage(Gif *g, Pixels *px, const Byte *map, int colors, int key, int x0, int y0, int w, int h, int laced)
{
    static const int from[4] = {0, 4, 2, 1}, step[4] = {8, 8, 4, 2};
    short prefix[4096];
    Byte suffix[4096], stack[4097];
    int min = *g->s++, clear, stop, size, next, old = -1, first = 0, x = 0, y = 0, pass = 0, i;

    if (min < 1 || min > 11) {
        return;
    }
    clear = 1 << min;
    stop = clear + 1;
    size = min + 1;
    next = clear + 2;
    for (i = 0; i < clear; i++) {
        prefix[i] = -1;
        suffix[i] = (Byte)i;
    }
    for (;;) {
        int code = GifCode(g, size), in = code, sp = 0;
        if (code < 0 || code == stop) {
            return;
        }
        if (code == clear) {
            size = min + 1;
            next = clear + 2;
            old = -1;
            continue;
        }
        if (code > next || (code == next && old < 0)) {
            return;
        }
        if (code == next) {
            stack[sp++] = (Byte)first;
            code = old;
        }
        while (code >= clear) {
            if (code < clear + 2 || sp > 4095) {
                return;
            }
            stack[sp++] = suffix[code];
            code = prefix[code];
        }
        first = suffix[code];
        stack[sp++] = (Byte)first;
        if (old >= 0 && next < 4096) {
            prefix[next] = (short)old;
            suffix[next++] = (Byte)first;
            if (next == 1 << size && size < 12) {
                size++;
            }
        }
        old = in;
        while (sp > 0) {
            int c = stack[--sp];
            if (y >= h) {
                return;
            }
            if (x0 + x < px->w && y0 + y < px->h && c < colors && c != key) {
                Byte *p = px->p + ((size_t)(y0 + y) * (size_t)px->w + (size_t)(x0 + x)) * 4;
                memcpy(p, map + 3 * c, 3);
                p[3] = 255;
            }
            if (++x < w) {
                continue;
            }
            x = 0;
            if (!laced) {
                y++;
                continue;
            }
            y += step[pass];
            while (y >= h && pass < 3) {
                y = from[++pass];
            }
        }
    }
}

static int DecodeGif(Tcl_Interp *interp, const Byte *s, int n, int index, Pixels *out)
{
    Gif g;
    const Byte *global = NULL;
    int nGlobal = 0, key = -1, i = 0;

    memset(&g, 0, sizeof g);
    g.end = s + n;
    if (n < 13) {
        return Fail(interp, "GIF image data is corrupt");
    }
    if (NewPixels(interp, out, s[6] | s[7] << 8, s[8] | s[9] << 8) != TCL_OK) {
        return TCL_ERROR;
    }
    g.s = s + 13;
    if (s[10] & 0x80) {
        nGlobal = 2 << (s[10] & 7);
        global = g.s;
        g.s += 3 * nGlobal;
    }
    while (g.s < g.end) {
        int c = *g.s++;
        if (c == ';') {
            break;
        }
        if (c == '!') {
            if (g.end - g.s < 7) {
                break;
            }
            if (g.s[0] == 0xF9 && g.s[1] == 4) {
                key = g.s[2] & 1 ? g.s[5] : -1;
            }
            g.s++;
            if (!GifSkip(&g)) {
                break;
            }
        } else if (c == ',') {
            int x, y, w, h, flags, colors = nGlobal;
            const Byte *map = global;
            if (g.end - g.s < 10) {
                break;
            }
            x = g.s[0] | g.s[1] << 8;
            y = g.s[2] | g.s[3] << 8;
            w = g.s[4] | g.s[5] << 8;
            h = g.s[6] | g.s[7] << 8;
            flags = g.s[8];
            g.s += 9;
            if (flags & 0x80) {
                colors = 2 << (flags & 7);
                map = g.s;
                g.s += 3 * colors;
            }
            if (g.s >= g.end) {
                break;
            }
            if (i++ == index) {
                if (w && h && colors) {
                    GifImage(&g, out, map, colors, key, x, y, w, h, flags & 0x40);
                }
                return TCL_OK;
            }
            g.s++;
            if (!GifSkip(&g)) {
                break;
            }
            key = -1;
        } else {
            break;
        }
    }
    FreePixels(out);
    return Fail(interp, "no image data for this index");
}

/* --------------------------------------------------------------- PPM/PGM */

static int PpmNumber(const Byte **s, const Byte *end)
{
    long v = 0;
    for (;; (*s)++) {
        if (*s >= end) {
            return -1;
        }
        if (**s == '#') {
            while (*s < end && **s != '\n') {
                (*s)++;
            }
        } else if (!isspace(**s)) {
            break;
        }
    }
    if (!isdigit(**s)) {
        return -1;
    }
    for (; *s < end && isdigit(**s); (*s)++) {
        if ((v = v * 10 + (**s - '0')) > 1000000) {
            return -1;
        }
    }
    return (int)v;
}

static int DecodePpm(Tcl_Interp *interp, const Byte *s, int n, Pixels *out)
{
    const Byte *end = s + n;
    int color = s[1] == '6', w, h, max, i, k, wide;
    s += 2;
    w = PpmNumber(&s, end);
    h = PpmNumber(&s, end);
    max = PpmNumber(&s, end);
    if (w < 1 || h < 1) {
        return Fail(interp, "PPM image file has dimension(s) <= 0");
    }
    if (max < 1 || max > 65535) {
        return Fail(interp, "PPM image file has bad maximum intensity value");
    }
    if (NewPixels(interp, out, w, h) != TCL_OK) {
        return TCL_ERROR;
    }
    s++;
    wide = max > 255 ? 2 : 1;
    if ((double)(end - s) < (double)w * h * (color ? 3 : 1) * wide) {
        FreePixels(out);
        return Fail(interp, "error reading PPM image: not enough data");
    }
    for (i = 0; i < w * h; i++) {
        Byte *p = out->p + (size_t)i * 4;
        for (k = 0; k < 3; k++) {
            if (k == 0 || color) {
                int v = wide == 2 ? s[0] << 8 | s[1] : s[0];
                s += wide;
                p[k] = (Byte)(max == 255 ? v : (v > max ? max : v) * 255L / max);
            } else {
                p[k] = p[0];
            }
        }
        p[3] = 255;
    }
    return TCL_OK;
}

static Tcl_Obj *EncodePpm(const Pixels *px)
{
    char head[64];
    Tcl_Obj *out;
    Byte *b;
    int n = sprintf(head, "P6\n%d %d\n255\n", px->w, px->h), i;
    out = Tcl_NewByteArrayObj((Byte *)head, n);
    b = Tcl_SetByteArrayLength(out, n + px->w * px->h * 3) + n;
    for (i = 0; i < px->w * px->h; i++) {
        memcpy(b + 3 * (size_t)i, px->p + 4 * (size_t)i, 3);
    }
    return out;
}

/* ------------------------------------------------------------- 形式の判別 */

enum { FMT_NONE, FMT_PNG, FMT_GIF, FMT_PPM };

static int Detect(const Byte *s, int n)
{
    if (n >= 8 && memcmp(s, pngSig, 8) == 0) {
        return FMT_PNG;
    }
    if (n >= 6 && (memcmp(s, "GIF87a", 6) == 0 || memcmp(s, "GIF89a", 6) == 0)) {
        return FMT_GIF;
    }
    if (n >= 8 && s[0] == 'P' && (s[1] == '5' || s[1] == '6') && isspace(s[2])) {
        return FMT_PPM;
    }
    return FMT_NONE;
}

static int FormatId(const char *s)
{
    char name[8];
    int i;
    for (i = 0; i < 7 && s[i]; i++) {
        name[i] = (char)tolower((Byte)s[i]);
    }
    name[i] = 0;
    if (strcmp(name, "png") == 0) {
        return FMT_PNG;
    }
    if (strcmp(name, "gif") == 0) {
        return FMT_GIF;
    }
    if (strcmp(name, "ppm") == 0 || strcmp(name, "pgm") == 0) {
        return FMT_PPM;
    }
    return FMT_NONE;
}

int TuiImgFile_Decode(Tcl_Interp *interp, const unsigned char *s, int n, const char *format, Pixels *out)
{
    int want = FMT_NONE, got = Detect(s, n), index = 0, code = TCL_OK;
    if (*format) {
        Tcl_Size argc;
        const char **argv;
        if (Tcl_SplitList(interp, format, &argc, &argv) != TCL_OK) {
            return TCL_ERROR;
        }
        if (argc > 0 && (want = FormatId(argv[0])) == FMT_NONE) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("image file format \"%s\" is not supported", argv[0]));
            code = TCL_ERROR;
        } else if (want == FMT_GIF && argc == 3 && strcmp(argv[1], "-index") == 0) {
            code = Tcl_GetInt(interp, argv[2], &index);
        }
        Tcl_Free((char *)argv);
        if (code != TCL_OK) {
            return TCL_ERROR;
        }
    }
    if (got == FMT_NONE || (want != FMT_NONE && want != got)) {
        return TCL_CONTINUE;
    }
    return got == FMT_PNG   ? DecodePng(interp, s, n, out)
           : got == FMT_GIF ? DecodeGif(interp, s, n, index, out)
                            : DecodePpm(interp, s, n, out);
}

Tcl_Obj *TuiImgFile_Encode(Tcl_Interp *interp, const Pixels *px, const char *format)
{
    Tcl_Size argc = 0;
    const char **argv;
    int id;
    if (Tcl_SplitList(interp, format, &argc, &argv) != TCL_OK) {
        return NULL;
    }
    id = argc > 0 ? FormatId(argv[0]) : FMT_PNG;
    if (id == FMT_NONE || id == FMT_GIF) {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf(id == FMT_GIF ? "image file format \"%s\" has no file writing capability"
                                                             : "image file format \"%s\" is unknown",
                                               argv[0]));
    }
    Tcl_Free((char *)argv);
    return id == FMT_PNG ? EncodePng(interp, px) : id == FMT_PPM ? EncodePpm(px) : NULL;
}

/* ------------------------------------------------------------------- XBM */

int TuiImgFile_Xbm(const char *s, int *w, int *h, unsigned char **bits)
{
    int *dims[2], k, x, y;
    const char *p = s;
    *w = *h = 0;
    *bits = NULL;
    dims[0] = w;
    dims[1] = h;
    while ((p = strstr(p, "#define")) != NULL) {
        const char *q = p + 7, *e;
        while (isspace((Byte)*q)) {
            q++;
        }
        for (e = q; *e && !isspace((Byte)*e); e++) {
        }
        for (k = 0; k < 2; k++) {
            static const char *const names[2] = {"width", "height"};
            size_t n = strlen(names[k]);
            if ((size_t)(e - q) >= n && strncmp(e - n, names[k], n) == 0) {
                *dims[k] = (int)strtol(e, NULL, 0);
            }
        }
        p = e;
    }
    p = strstr(s, "char");
    if (p) {
        p = strchr(p, '{');
    }
    if (!p || *w < 1 || *h < 1 || !TuiPixels_Valid(*w, *h)) {
        return 0;
    }
    p++;
    *bits = (Byte *)ckalloc((unsigned)*w * (unsigned)*h);
    for (y = 0; y < *h; y++) {
        for (x = 0; x < *w; x += 8) {
            char *end;
            long v;
            while (isspace((Byte)*p) || *p == ',') {
                p++;
            }
            v = strtol(p, &end, 0);
            if (end == p) {
                ckfree((char *)*bits);
                *bits = NULL;
                return 0;
            }
            p = end;
            for (k = 0; k < 8 && x + k < *w; k++) {
                (*bits)[(size_t)y * (size_t)*w + (size_t)(x + k)] = (Byte)(v >> k & 1);
            }
        }
    }
    return 1;
}
