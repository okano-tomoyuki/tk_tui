/*
 * canvas.h -- canvasの内部で共有する型と関数
 *
 *   canvas.c     ウィジェットとサブコマンド、タグの検索、イベント、スクロール
 *   canvitem.c   項目の種類ごとのオプションと、位置の計算
 *   canvgeom.c   図形の計算
 *   canvdraw.c   セルへの描画
 *
 * 座標は全てcanvasの単位(既定では8x16で1セル)。セルに直すのは、描画と、ほかのウィンドウとの
 * 受け渡しのときだけである。
 */
#ifndef TUITK_CANVAS_H
#define TUITK_CANVAS_H

#include "../tuitk_int.h"

#define PI 3.14159265358979323846

/* 色の特別な値。TUI_DEFAULT_COLOR(-1)は、線では端末の文字色、面では端末の背景色を指す。 */
#define CANV_NONE (-2)                /* 描かない */
#define CANV_INK (-3)                /* 面を、端末の文字色で塗る */

enum { CAP_BUTT, CAP_PROJECTING, CAP_ROUND };

enum { JOIN_BEVEL, JOIN_MITER, JOIN_ROUND };

enum { ARROW_NONE, ARROW_FIRST, ARROW_LAST, ARROW_BOTH };

enum { STYLE_PIE, STYLE_CHORD, STYLE_ARC };

enum { SMOOTH_NONE, SMOOTH_BEZIER, SMOOTH_RAW };

enum { STATE_NULL, STATE_NORMAL, STATE_DISABLED, STATE_HIDDEN };

enum { K_ARC, K_BITMAP, K_IMAGE, K_LINE, K_OVAL, K_POLYGON, K_RECT, K_TEXT, K_WINDOW, K_COUNT };

#define ARROW_POINTS 6
#define MAX_DASH 16

typedef struct Canvas Canvas;
typedef struct Item Item;

/* 値が3つ並ぶものは、通常・active・disabledの順。 */
typedef struct ItemOpts {
    const char *width[3], *dash[3], *line[3], *fill[3], *dashoffset;
    const char *arrow, *arrowshape, *smooth, *capstyle, *joinstyle, *style, *state, *tags;
    const char *text, *wrap, *image[3], *height, *window;
    double start, extent, angle;
    int steps, underline, anchor, justify, font;
} ItemOpts;

typedef struct Dash {
    int n;
    unsigned char v[MAX_DASH];
} Dash;   /* 単位はcanvasの座標 */

/* オプションの解釈結果。 */
typedef struct ItemVals {
    double width[3], shape[3], start, extent, angle;
    Dash dash[3];
    int line[3], fill[3], dashoffset;
    int arrow, smooth, steps, cap, join, style, state, wrap, winW, winH;
} ItemVals;

typedef struct Bitmap {
    unsigned char *bits;
    int w, h, glyph;
} Bitmap;   /* bitsが無ければglyphで代用する */

struct Item {
    Item *next, *prev;
    Canvas *c;
    int id, kind;
    double *xy;                        /* polygonでは、最後の点が最初の点と同じになるように閉じてある */
    int n, closed;                     /* closedは、閉じるために点を加えたことを示す */
    int x1, y1, x2, y2;                /* bboxの値 */
    const char **tags;                 /* CanvTagの値なので、ポインタで比べられる */
    int nTags;
    ItemVals v;
    ItemOpts o;
    OptSet set;
    unsigned unused;                   /* OptSet.stateの指す先 */

    union {
        struct {
            double tip[2][2 * ARROW_POINTS];
            int has[2];
        } line;        /* 矢じり。[0]が始点側 */

        struct {
            double end[2][2], edge[26];
        } arc;

        struct {
            TextLayout tl;
            int chars, insert, w, h;
            double sine, cosine, origin[2];
        } text;

        struct {
            Win *win;
        } window;

        Bitmap bitmap[3];
    } u;
};

struct Canvas {
    /* オプション */
    const char *width, *height, *region, *xscroll, *yscroll, *xinc, *yinc, *state, *cursorwidth, *selwidth;
    double closeenough;
    int bg, bd, relief, confine, selbg, selfg;
    /* オプションの解釈結果 */
    int w, h, hasRegion, r[4], incX, incY, stateNow, insertWidth, selBorder;
    /* 項目。firstが最背面 */
    Win *win;
    Item *first, *last;
    int nextId, nWindows;
    Tcl_HashTable ids, uids;
    /* 表示範囲の左上 */
    int ox, oy;
    int scanX, scanY, scanOx, scanOy;
    double lastX[2], lastY[2];
    /* ポインタの下の項目 */
    Item *current, *newCurrent;
    Ev pick;                           /* 最後に見たポインタのイベント */
    int picking, leftGrabbed, repick;
    struct TagExpr *exprs;             /* bindに使われたタグの式 */
    /* 文字の編集 */
    Item *focusItem, *selItem, *anchorItem;
    int selFirst, selLast, selAnchor, gotFocus;
};

#define CV(w) ((Canvas *)(w)->rec)

extern int canvCellW, canvCellH;
const char *CanvTag(Canvas *c, const char *s);
int Canv_Coord(Tcl_Interp *interp, Tcl_Obj *o, double *out);
int Canv_PixelStr(Tcl_Interp *interp, const char *s, int *out);
int Canv_State(Tcl_Interp *interp, const char *s, int *out, const char **name);
/* 標準のhypotとfmodは、新しいglibcでリンクすると古いLinuxで動かなくなるため使わない。 */
double Canv_Hypot(double x, double y);
double Canv_Mod(double x, double m);
int Canv_InsetX(const Win *w);
int Canv_InsetY(const Win *w);

/* ---- canvitem.c ---- */
typedef struct ItemType {
    const char *name;
    const OptSpec *specs;
} ItemType;

extern const ItemType canvTypes[K_COUNT];

Item *CanvItem_New(Tcl_Interp *interp, Canvas *c, int kind, int id, int objc, Tcl_Obj *const objv[]);
void CanvItem_Free(Item *it);
int CanvItem_Configure(Tcl_Interp *interp, Item *it, int objc, Tcl_Obj *const objv[], int *changed);
int CanvItem_Cget(Tcl_Interp *interp, Item *it, Tcl_Obj *name);
int CanvItem_Coords(Tcl_Interp *interp, Item *it, int objc, Tcl_Obj *const objv[]);
void CanvItem_Bbox(Item *it);
void CanvItem_Move(Item *it, double dx, double dy);
void CanvItem_Scale(Item *it, double ox, double oy, double sx, double sy);
double CanvItem_ToPoint(Item *it, const double p[2]);
int CanvItem_ToArea(Item *it, const double r[4]);
int CanvItem_HasIndex(const Item *it);          /* index、insert、dcharsが使えるか */
int CanvItem_Index(Tcl_Interp *interp, Item *it, Tcl_Obj *o, int *out);
void CanvItem_Insert(Item *it, int at, Tcl_Obj *o);
void CanvItem_Delete(Item *it, int first, int last);
int CanvItem_HasTag(const Item *it, const char *tag);
void CanvItem_AddTag(Item *it, const char *tag);
void CanvItem_DropTag(Item *it, const char *tag);
int CanvItem_State(const Item *it);             /* canvasの-stateも含めた、今の状態 */
double CanvItem_Width(const Item *it);
int CanvItem_Line(const Item *it);              /* 今の線の色。無ければCANV_NONE */
int CanvItem_Fill(const Item *it);
const Dash *CanvItem_Dash(const Item *it);
const char *CanvItem_Image(const Item *it);
const Bitmap *CanvItem_Bitmap(const Item *it);
double *CanvItem_Path(const Item *it, int *n, int *owned);   /* 曲線を展開した点列。ownedなら解放する */
double CanvItem_LineX(const Item *it, int line);             /* textの行の、左端からのずれ */

/* ---- canvdraw.c ---- */
void Canv_Draw(Win *w, Draw *d);

/* ---- canvgeom.c ---- */
double CanvGeom_LineToPoint(const double a[2], const double b[2], const double p[2]);
int CanvGeom_LineToArea(const double a[2], const double b[2], const double r[4]);
double CanvGeom_PolygonToPoint(const double *v, int n, const double p[2]);
int CanvGeom_PolygonToArea(const double *v, int n, const double r[4]);
double CanvGeom_OvalToPoint(const double o[4], double width, int filled, const double p[2]);
int CanvGeom_OvalToArea(const double o[4], const double r[4]);
void CanvGeom_ButtPoints(const double a[2], const double b[2], double width, int project, double m1[2], double m2[2]);
int CanvGeom_MiterPoints(const double a[2], const double b[2], const double c[2], double width, double m1[2],
                         double m2[2]);
double CanvGeom_ThickToPoint(const double *v, int n, double width, int cap, int join, double best, const double p[2]);
int CanvGeom_ThickToArea(const double *v, int n, double width, int cap, int join, int state, const double r[4]);
double *CanvGeom_Curve(const double *v, int n, int raw, int steps, int *count);   /* ckfreeで解放する */

#endif
