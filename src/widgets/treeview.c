/*
 * treeview.c -- ttk::treeview
 *
 * 列の右端の1セルは、隣の列との間隔に使う。見出しではそこが境界線になり、つまんで幅を変えられる。
 */
#include <stdio.h>
#include <string.h>
#include "../tuitk_int.h"

#define INDENT 2              /* 階層1つ分の字下げ。開閉の印の幅も同じ */

typedef struct ItemOpts {
    const char *text, *image;
    int open;
} ItemOpts;

typedef struct Item {
    struct Item *parent, *children, *lastChild, *next, *prev;   /* 切り離した項目のparentはNULL */
    Tcl_HashEntry *entry;     /* 根ではNULL */
    ItemOpts o;
    OptSet set;
    unsigned unused;          /* OptSet.stateの指す先。以下同じ */
    int selected;
} Item;

typedef struct ColOpts {
    int width, minwidth, stretch, anchor;
} ColOpts;

typedef struct HeadOpts {
    const char *text, *command, *image;
    int anchor;
} HeadOpts;

typedef struct Column {
    Tcl_Obj *id;
    ColOpts o;
    HeadOpts h;
    OptSet set, head;
    unsigned unused, state;   /* stateは見出しの状態 */
    int wanted;               /* 利用者が決めた幅。要求サイズはこちらで計算する */
} Column;

typedef struct TagOpts {
    const char *image;
    int bg, fg, attr;
} TagOpts;

typedef struct Tag {
    char *name;
    TagOpts o;
    OptSet set;
    unsigned unused;
} Tag;

typedef struct Tree {
    const char *columns, *displaycolumns, *show, *selectmode, *padding, *xscroll, *yscroll;
    int height;
    /* 以下はオプション以外の状態 */
    int pad[4], tree, headings, box;  /* boxは枠の太さ */
    Tcl_Obj *colSpec, *dispSpec;      /* いま有効な-columnsと-displaycolumns */
    Column *col0, **cols, **disp;     /* disp[0]は常に#0 */
    int nCols, nDisp;
    Tcl_HashTable items;
    Item root, *focus;
    int serial;
    Tag **tags;               /* 作成順。先に作られたタグの設定が優先される */
    int nTags;
    int top, left, rows;      /* rowsは表示中の行数。-1なら数え直す */
    int slack, areaW;         /* 余っている幅。負なら列がはみ出している */
    int notify;
    double lastY[2], lastX[2];
} Tree;

#define TV(w) ((Tree *)(w)->rec)
#define OFF(f) ((int)offsetof(Tree, f))
#define END {NULL, NULL, NULL, NULL, OPT_STRING, -1}

/* clang-format off */
static const OptSpec specs[] = {
    {"-columns", "columns", "Columns", "", OPT_LIST, OFF(columns)},
    {"-displaycolumns", "displayColumns", "DisplayColumns", "#all", OPT_LIST, OFF(displaycolumns)},
    {"-show", "show", "Show", "tree headings", OPT_LIST, OFF(show)},
    {"-selectmode", "selectMode", "SelectMode", "extended", OPT_STRING, OFF(selectmode)},
    {"-height", "height", "Height", "10", OPT_INT, OFF(height)},
    {"-padding", "padding", "Pad", "", OPT_LIST, OFF(padding)},
    {"-xscrollcommand", "xScrollCommand", "ScrollCommand", "", OPT_STRING, OFF(xscroll)},
    {"-yscrollcommand", "yScrollCommand", "ScrollCommand", "", OPT_STRING, OFF(yscroll)},
    {"-takefocus", "takeFocus", "TakeFocus", "ttk::takefocus", OPT_STRING, -1},
    {"-cursor", "cursor", "Cursor", "", OPT_STRING, -1},
    {"-style", "style", "Style", "", OPT_STRING, -1},
    {"-class", "", "", "", OPT_STRING, -1},
    END
};
/* clang-format on */

enum { IT_TEXT, IT_IMAGE, IT_VALUES, IT_OPEN, IT_TAGS };   /* itemSpecsの並び */

/* clang-format off */
static const OptSpec itemSpecs[] = {
    {"-text", "", "", "", OPT_STRING, (int)offsetof(ItemOpts, text)},
    {"-image", "", "", "", OPT_IMAGES, (int)offsetof(ItemOpts, image)},
    {"-values", "", "", "", OPT_LIST, -1},
    {"-open", "", "", "0", OPT_BOOL, (int)offsetof(ItemOpts, open)},
    {"-tags", "", "", "", OPT_STRING, -1},
    END
};
/* clang-format on */
/* 幅の既定値は、Tk(200と20)の10分の1。 */
/* clang-format off */
static const OptSpec colSpecs[] = {
    {"-width", "", "", "20", OPT_PIXELS, (int)offsetof(ColOpts, width)},
    {"-minwidth", "", "", "2", OPT_PIXELS, (int)offsetof(ColOpts, minwidth)},
    {"-stretch", "", "", "1", OPT_BOOL, (int)offsetof(ColOpts, stretch)},
    {"-anchor", "", "", "w", OPT_ANCHOR, (int)offsetof(ColOpts, anchor)},
    {"-id", "", "", "", OPT_STRING, -1},
    END
};
/* clang-format on */
/* clang-format off */
static const OptSpec headSpecs[] = {
    {"-text", "", "", "", OPT_STRING, (int)offsetof(HeadOpts, text)},
    {"-image", "", "", "", OPT_IMAGESLAZY, (int)offsetof(HeadOpts, image)},
    {"-anchor", "", "", "center", OPT_ANCHOR, (int)offsetof(HeadOpts, anchor)},
    {"-command", "", "", "", OPT_STRING, (int)offsetof(HeadOpts, command)},
    END
};
/* clang-format on */
/* clang-format off */
static const OptSpec tagSpecs[] = {
    {"-text", "", "", "", OPT_STRING, -1},
    {"-image", "", "", "", OPT_IMAGESLAZY, (int)offsetof(TagOpts, image)},
    {"-anchor", "", "", "", OPT_STRING, -1},
    {"-background", "", "", "", OPT_COLOR, (int)offsetof(TagOpts, bg)},
    {"-foreground", "", "", "", OPT_COLOR, (int)offsetof(TagOpts, fg)},
    {"-font", "", "", "", OPT_FONT, (int)offsetof(TagOpts, attr)},
    END
};
/* clang-format on */

static void SetUp(OptSet *s, const OptSpec *sp, void *rec, size_t size, unsigned *state)
{
    memset(rec, 0, size);
    s->specs = sp;
    s->rec = rec;
    s->recSize = size;
    s->state = state;
    *state = 0;
    TuiSet_Init(NULL, s);
}

static void Store(Tcl_Obj **slot, Tcl_Obj *o)
{
    Tcl_IncrRefCount(o);
    if (*slot) {
        Tcl_DecrRefCount(*slot);
    }
    *slot = o;
}

/* -------------------------------------------------------------- 項目の木 */

static Item *NewItem(void)
{
    Item *it = (Item *)ckalloc(sizeof *it);
    memset(it, 0, sizeof *it);
    SetUp(&it->set, itemSpecs, &it->o, sizeof it->o, &it->unused);
    return it;
}

static const char *Id(Win *w, const Item *it)
{
    return it->entry ? (const char *)Tcl_GetHashKey(&TV(w)->items, it->entry) : "";
}

static void Detach(Item *it)
{
    Item *p = it->parent;
    if (!p) {
        return;
    }
    if (it->prev) {
        it->prev->next = it->next;
    } else {
        p->children = it->next;
    }
    if (it->next) {
        it->next->prev = it->prev;
    } else {
        p->lastChild = it->prev;
    }
    it->parent = it->next = it->prev = NULL;
}

/* prevの次に入れる。prevがNULLなら先頭。 */
static void Attach(Item *it, Item *parent, Item *prev)
{
    it->parent = parent;
    it->prev = prev;
    it->next = prev ? prev->next : parent->children;
    if (prev) {
        prev->next = it;
    } else {
        parent->children = it;
    }
    if (it->next) {
        it->next->prev = it;
    } else {
        parent->lastChild = it;
    }
}

/* 開閉に関係なく、itの次の項目を返す(親が先)。stopの外には出ない。 */
static Item *NextItem(const Item *it, const Item *stop)
{
    if (it->children) {
        return it->children;
    }
    while (it != stop && !it->next) {
        it = it->parent;
    }
    return it == stop ? NULL : it->next;
}

/* 画面上で次の行になる項目。 */
static Item *NextRow(const Item *it)
{
    if (it->children && (it->o.open || !it->entry)) {
        return it->children;
    }
    while (it && it->entry && !it->next) {
        it = it->parent;
    }
    return it && it->entry ? it->next : NULL;
}

static int CountRows(Win *w)
{
    Tree *tv = TV(w);
    Item *it;
    if (tv->rows < 0) {
        for (tv->rows = 0, it = NextRow(&tv->root); it; it = NextRow(it)) {
            tv->rows++;
        }
    }
    return tv->rows;
}

static Item *ItemAtRow(Win *w, int row)
{
    Item *it = NextRow(&TV(w)->root);
    if (row < 0) {
        return NULL;
    }
    while (it && row-- > 0) {
        it = NextRow(it);
    }
    return it;
}

static int RowOf(Win *w, const Item *find)
{
    Item *it;
    int row = 0;
    for (it = NextRow(&TV(w)->root); it; it = NextRow(it), row++) {
        if (it == find) {
            return row;
        }
    }
    return -1;
}

static int Depth(const Item *it)
{
    int d = -1;
    for (; it->parent; it = it->parent) {
        d++;
    }
    return d;
}

/* 項目の増減や開閉の後に呼ぶ。 */
static void Dirty(Win *w)
{
    TV(w)->rows = -1;
    TuiScroll_Changed(w);
}

static void SelectionChanged(Win *w)
{
    TV(w)->notify = 1;
    TuiScroll_Changed(w);
}

static void DeleteItem(Win *w, Item *it)
{
    Tree *tv = TV(w);
    Detach(it);
    while (it->children) {
        DeleteItem(w, it->children);
    }
    if (tv->focus == it) {
        tv->focus = NULL;
    }
    if (it->selected) {
        tv->notify = 1;
    }
    Tcl_DeleteHashEntry(it->entry);
    TuiSet_Free(&it->set);
    ckfree((char *)it);
}

/* ------------------------------------------------------------------ タグ */

static Tag *GetTag(Tree *tv, const char *name)
{
    Tag *t;
    int i;
    for (i = 0; i < tv->nTags; i++) {
        if (strcmp(tv->tags[i]->name, name) == 0) {
            return tv->tags[i];
        }
    }
    t = (Tag *)ckalloc(sizeof *t);
    t->name = ckalloc(strlen(name) + 1);
    strcpy(t->name, name);
    SetUp(&t->set, tagSpecs, &t->o, sizeof t->o, &t->unused);
    tv->tags = (Tag **)ckrealloc((char *)tv->tags, sizeof(Tag *) * (size_t)(tv->nTags + 1));
    return tv->tags[tv->nTags++] = t;
}

static int HasTag(const Item *it, const char *name)
{
    Tcl_Obj **v;
    Tcl_Size n, i;
    Tcl_ListObjGetElements(NULL, it->set.opts[IT_TAGS], &n, &v);
    for (i = 0; i < n; i++) {
        if (strcmp(Tcl_GetString(v[i]), name) == 0) {
            return 1;
        }
    }
    return 0;
}

static void AddTag(Item *it, const char *name)
{
    Tcl_Obj *l;
    if (HasTag(it, name)) {
        return;
    }
    l = Tcl_DuplicateObj(it->set.opts[IT_TAGS]);
    Tcl_ListObjAppendElement(NULL, l, Tcl_NewStringObj(name, -1));
    Store(&it->set.opts[IT_TAGS], l);
}

static void RemoveTag(Item *it, const char *name)
{
    Tcl_Obj **v, *l;
    Tcl_Size n, i;
    if (!HasTag(it, name)) {
        return;
    }
    l = Tcl_NewListObj(0, NULL);
    Tcl_ListObjGetElements(NULL, it->set.opts[IT_TAGS], &n, &v);
    for (i = 0; i < n; i++) {
        if (strcmp(Tcl_GetString(v[i]), name) != 0) {
            Tcl_ListObjAppendElement(NULL, l, v[i]);
        }
    }
    Store(&it->set.opts[IT_TAGS], l);
}

/* ------------------------------------------------------------------ 列 */

static Column *NewColumn(Tcl_Obj *id)
{
    Column *c = (Column *)ckalloc(sizeof *c);
    memset(c, 0, sizeof *c);
    SetUp(&c->set, colSpecs, &c->o, sizeof c->o, &c->unused);
    SetUp(&c->head, headSpecs, &c->h, sizeof c->h, &c->state);
    Store(&c->id, id);
    TuiSet_Override(&c->set, "-id", Tcl_GetString(id));
    c->wanted = c->o.width;
    return c;
}

static void FreeColumn(Column *c)
{
    TuiSet_Free(&c->set);
    TuiSet_Free(&c->head);
    Tcl_DecrRefCount(c->id);
    ckfree((char *)c);
}

static void FreeColumns(Column **v, int n)
{
    while (n > 0) {
        FreeColumn(v[--n]);
    }
    if (v) {
        ckfree((char *)v);
    }
}

static int NamedColumn(Tcl_Interp *interp, Column **cols, int n, Tcl_Obj *name, int *out)
{
    const char *s = Tcl_GetString(name);
    int i;
    for (i = 0; i < n; i++) {
        if (strcmp(Tcl_GetString(cols[i]->id), s) == 0) {
            *out = i;
            return TCL_OK;
        }
    }
    if (Tcl_GetIntFromObj(NULL, name, &i) == TCL_OK) {
        if (i >= 0 && i < n) {
            *out = i;
            return TCL_OK;
        }
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("Column index %d out of bounds", i));
    } else {
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("Invalid column index %s", s));
    }
    return TCL_ERROR;
}

static Column *FindColumn(Tcl_Interp *interp, Win *w, Tcl_Obj *name)
{
    Tree *tv = TV(w);
    const char *s = Tcl_GetString(name);
    int i;
    char junk;
    if (sscanf(s, "#%d%c", &i, &junk) == 1) {
        if (i >= 0 && i < tv->nDisp) {
            return tv->disp[i];
        }
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("Column %s out of range", s));
        return NULL;
    }
    return NamedColumn(interp, tv->cols, tv->nCols, name, &i) == TCL_OK ? tv->cols[i] : NULL;
}

static int First(const Tree *tv)
{
    return tv->tree ? 0 : 1;
}

static int TreeWidth(const Tree *tv)
{
    int i, n = 0;
    for (i = First(tv); i < tv->nDisp; i++) {
        n += tv->disp[i]->o.width;
    }
    return n;
}

static void SetWidth(Column *c, int width)
{
    char buf[32];
    if (c->o.width == width) {
        return;
    }
    sprintf(buf, "%d", TUI_PXX(width));
    TuiSet_Override(&c->set, "-width", buf);
}

/* 幅をnだけ変え、実際に変えられた量を返す。 */
static int Stretch(Column *c, int n)
{
    int old = c->o.width, width = old + n;
    if (width < c->o.minwidth) {
        width = c->o.minwidth;
    }
    SetWidth(c, width);
    return width - old;
}

/* 伸縮できる列に幅の増減を均等に配り、配り切れなかった量を返す。 */
static int Distribute(Tree *tv, int n)
{
    int i, m = 0, d, r, left = n;
    for (i = First(tv); i < tv->nDisp; i++) {
        m += tv->disp[i]->o.stretch != 0;
    }
    if (!m) {
        return n;
    }
    d = n / m;
    r = n % m;
    if (r < 0) {
        r += m;
        d--;
    }
    for (i = First(tv); i < tv->nDisp; i++) {
        if (tv->disp[i]->o.stretch) {
            left -= Stretch(tv->disp[i], d + (r-- > 0));
        }
    }
    return left;
}

/* 端の列から順にnを負担させる。 */
static int Shove(Tree *tv, int i, int step, int n)
{
    for (; n && i >= First(tv) && i < tv->nDisp; i += step) {
        if (tv->disp[i]->o.stretch) {
            n -= Stretch(tv->disp[i], n);
        }
    }
    return n;
}

/* 余りで吸収できる分を引き、列に配るべき量を返す。 */
static int PickupSlack(Tree *tv, int extra)
{
    int slack = tv->slack + extra;
    if ((slack < 0 && tv->slack >= 0) || (slack > 0 && tv->slack <= 0)) {
        tv->slack = 0;
        return slack;
    }
    tv->slack = slack;
    return 0;
}

/* ------------------------------------------------------------ 大きさと位置 */

static int X0(const Tree *tv)
{
    return tv->box + tv->pad[0];
}

static int Y0(const Tree *tv)
{
    return tv->box + tv->pad[1] + tv->headings;
}   /* 最初の行 */

static int AreaW(const Win *w)
{
    int n = w->w - 2 * TV(w)->box - TV(w)->pad[0] - TV(w)->pad[2];
    return n > 0 ? n : 0;
}

static int Rows(const Win *w)
{
    int n = w->h - Y0(TV(w)) - TV(w)->box - TV(w)->pad[3];
    return n > 0 ? n : 0;
}

/* 列の幅をウィンドウに合わせ、スクロール位置を範囲内に収める。 */
static void Layout(Win *w)
{
    Tree *tv = TV(w);
    int max;
    if (!(w->flags & WF_MAPPED)) {
        return;
    }
    if (tv->areaW != AreaW(w)) {
        tv->areaW = AreaW(w);
        tv->slack += Distribute(tv, PickupSlack(tv, tv->areaW - TreeWidth(tv) - tv->slack));
    }
    max = TreeWidth(tv) - tv->areaW;
    if (tv->left > max) {
        tv->left = max;
    }
    if (tv->left < 0) {
        tv->left = 0;
    }
    max = CountRows(w) - Rows(w);
    if (tv->top > max) {
        tv->top = max;
    }
    if (tv->top < 0) {
        tv->top = 0;
    }
}

static void Measure(Win *w)
{
    Tree *tv = TV(w);
    int i;
    const char *style = TuiStyle_Name(w, "");
    tv->box = TuiStyle_Has(style, ".field") && TuiStyle_Relief(style, w->state, RELIEF_SUNKEN, -1, -1) != RELIEF_FLAT;
    TuiGet_Padding(NULL, *tv->padding ? tv->padding : TuiStyle_String(style, "-padding", w->state), tv->pad);
    w->ownW = 2 * tv->box + tv->pad[0] + tv->pad[2];
    for (i = First(tv); i < tv->nDisp; i++) {
        w->ownW += tv->disp[i]->wanted > 0 ? tv->disp[i]->wanted : 0;
    }
    w->ownH = Y0(tv) + (tv->height > 0 ? tv->height : 0) + tv->box + tv->pad[3];
}

/* 横位置にある列の表示番号。ない場合は-1。leftには列の左端が入る。 */
static int ColumnAt(Win *w, int x, int *left)
{
    Tree *tv = TV(w);
    int i, at = X0(tv) - tv->left;
    if (x < X0(tv) || x >= X0(tv) + AreaW(w)) {
        return -1;
    }
    for (i = First(tv); i < tv->nDisp; i++) {
        if (x >= at && x < at + tv->disp[i]->o.width) {
            *left = at;
            return i;
        }
        at += tv->disp[i]->o.width;
    }
    return -1;
}

static int IsSeparator(Win *w, int i, int left, int x)
{
    int right = left + TV(w)->disp[i]->o.width - 1;
    return x == right && right < X0(TV(w)) + AreaW(w) - 1;
}

static Item *ItemAt(Win *w, int y)
{
    Tree *tv = TV(w);
    int row = y - Y0(tv);
    return row >= 0 && row < Rows(w) ? ItemAtRow(w, tv->top + row) : NULL;
}

/* ------------------------------------------------------------------ 描画 */

static void DrawCell(Draw *d, int x, int y, int width, int anchor, const char *s, int fg, int bg, int attr)
{
    Draw cd = *d;
    int len = (int)strlen(s), tw = TuiUtf_Width(s, len), cw = width > 1 ? width - 1 : width;
    if (cw < 1 || !len) {
        return;
    }
    if (cd.x0 < d->ox + x) {
        cd.x0 = d->ox + x;
    }
    if (cd.x1 > d->ox + x + cw) {
        cd.x1 = d->ox + x + cw;
    }
    if (tw < cw) {
        if (anchor == ANCHOR_E || anchor == ANCHOR_NE || anchor == ANCHOR_SE) {
            x += cw - tw;
        } else if (anchor == ANCHOR_CENTER || anchor == ANCHOR_N || anchor == ANCHOR_S) {
            x += (cw - tw) / 2;
        }
    }
    TuiDraw_Text(&cd, x, y, s, len, fg, bg, attr);
}

/* 画像を左に置き、残りの幅を文字に使う。 */
static void DrawLabel(Draw *d, int x, int y, int width, int anchor, TuiImage *img, const char *s, int fg, int bg,
                      int attr)
{
    if (img) {
        Draw cd = *d;
        int iw, ih;
        TuiImage_Cells(img, 1, &iw, &ih);
        if (cd.x0 < d->ox + x) {
            cd.x0 = d->ox + x;
        }
        if (cd.x1 > d->ox + x + width - 1) {
            cd.x1 = d->ox + x + width - 1;
        }
        TuiImage_Draw(img, 1, &cd, x, y, fg, bg, attr);
        x += iw + 1;
        width -= iw + 1;
    }
    DrawCell(d, x, y, width, anchor, s, fg, bg, attr);
}

/* fieldは、項目の無い所の背景色。 */
static void DrawItem(Win *w, Draw *d, const Item *it, int y, int field)
{
    Tree *tv = TV(w);
    int i, k, x = X0(tv) - tv->left, fg = TUI_DEFAULT_COLOR, bg = TUI_DEFAULT_COLOR, font = 0, attr = 0;
    const char *image = it->o.image;
    Tcl_Obj **v;
    Tcl_Size n;
    const char *style = TuiStyle_Name(w, "");
    unsigned on = 0, on2 = 0,
             state = (w->state & ~(unsigned)(ST_FOCUS | ST_SELECTED)) | (it->selected ? ST_SELECTED : 0) |
                     (it == tv->focus ? w->state & ST_FOCUS : 0);
    int c;
    Tcl_Obj *o;

    for (i = 0; i < tv->nTags; i++) {
        const Tag *t = tv->tags[i];
        if (!HasTag(it, t->name)) {
            continue;
        }
        if (!*image) {
            image = t->o.image;
        }
        if (fg < 0) {
            fg = t->o.fg;
        }
        if (bg < 0) {
            bg = t->o.bg;
        }
        if (!font && *Tcl_GetString(t->set.opts[5])) {
            font = 1;
            attr = t->o.attr;
        }
    }
    /* Tkと同じく、mapはタグより、タグはconfigureより優先する。 */
    if ((c = TuiStyle_Color(style, "-foreground", state, STYLE_MAPONLY, &on)) >= 0 || fg < 0) {
        fg = c >= 0 ? c : TuiStyle_Color(style, "-foreground", state, 0, NULL);
    }
    if ((c = TuiStyle_Color(style, "-background", state, STYLE_MAPONLY, &on2)) >= 0 || bg < 0) {
        bg = c >= 0 ? c : TuiStyle_Color(style, "-background", state, 0, NULL);
    }
    on |= on2;
    if (bg < 0) {
        bg = field;
    }
    if (fg < 0) {
        fg = TuiStyle_Contrast(bg);
    }
    if (!font && (o = TuiStyle_Find(style, "-font", state, 0, NULL)) != NULL && TuiGet_Font(NULL, o, &attr) != TCL_OK) {
        attr = 0;
    }
    if (w->state & ST_DISABLED) {
        attr |= on & ST_DISABLED ? 0 : TUI_DIM;
    } else if (it->selected && !(on & ST_SELECTED)) {
        attr |= TUI_REVERSE;
    }
    if (it == tv->focus && (w->state & ST_FOCUS)) {
        attr |= TUI_UNDERLINE;
    }
    TuiDraw_Fill(d, X0(tv), y, AreaW(w), 1, fg, bg, attr);
    Tcl_ListObjGetElements(NULL, it->set.opts[IT_VALUES], &n, &v);
    for (i = First(tv); i < tv->nDisp; i++) {
        const Column *c = tv->disp[i];
        if (i == 0) {
            int in = Depth(it) * INDENT;
            if (it->children) {
                DrawCell(d, x + in, y, c->o.width - in, ANCHOR_W, it->o.open ? "v" : ">", fg, bg, attr);
            }
            in += INDENT;
            DrawLabel(d, x + in, y, c->o.width - in, c->o.anchor,
                      TuiImage_Pick(image, (it->selected ? ST_SELECTED : 0) | (it == tv->focus ? ST_FOCUS : 0)),
                      it->o.text, fg, bg, attr);
        } else {
            for (k = 0; k < tv->nCols && tv->cols[k] != c; k++) {
            }
            if (k < n) {
                DrawCell(d, x, y, c->o.width, c->o.anchor, Tcl_GetString(v[k]), fg, bg, attr);
            }
        }
        x += c->o.width;
    }
}

static void Display(Win *w, Draw *d)
{
    Tree *tv = TV(w);
    int i, r, rows = Rows(w), x, fg, field;
    const char *hstyle = TuiStyle_Name(w, ".Heading");
    TuiLook h;
    Draw cd = *d;
    Item *it;

    Layout(w);
    field = TuiStyle_Color(TuiStyle_Name(w, ""), "-fieldbackground", w->state, 0, NULL);
    if (field < 0) {
        field = TuiStyle_Color(".", "-background", w->state, 0, NULL);
    }
    fg = TuiStyle_Contrast(field);
    TuiDraw_Fill(d, 0, 0, w->w, w->h, fg, field, 0);
    if (tv->box) {
        TuiDraw_Box(d, 0, 0, w->w, w->h, RELIEF_SUNKEN, fg, field, w->state & ST_FOCUS ? TUI_BOLD : 0);
    }
    if (cd.x0 < d->ox + X0(tv)) {
        cd.x0 = d->ox + X0(tv);
    }
    if (cd.x1 > d->ox + X0(tv) + tv->areaW) {
        cd.x1 = d->ox + X0(tv) + tv->areaW;
    }
    if (cd.y1 > d->oy + w->h - tv->box) {
        cd.y1 = d->oy + w->h - tv->box;
    }
    if (tv->headings) {
        h = TuiStyle_Look(hstyle, w->state & ST_DISABLED, -1, -1);
        if (h.bg < 0) {
            h.bg = field;
        }
        if (h.fg < 0) {
            h.fg = fg;
        }
        TuiDraw_Fill(&cd, X0(tv), Y0(tv) - 1, tv->areaW, 1, h.fg, h.bg, TUI_UNDERLINE);
        for (i = First(tv), x = X0(tv) - tv->left; i < tv->nDisp; x += tv->disp[i++]->o.width) {
            const Column *c = tv->disp[i];
            int attr, right = x + c->o.width - 1;
            h = TuiStyle_Look(hstyle, c->state | (w->state & ST_DISABLED), -1, -1);
            if (h.bg < 0) {
                h.bg = field;
            }
            if (h.fg < 0) {
                h.fg = fg;
            }
            attr = TUI_BOLD | TUI_UNDERLINE | h.attr;
            if (c->state & (ST_PRESSED | ST_ACTIVE)) {
                if (!(h.on & (ST_PRESSED | ST_ACTIVE))) {
                    attr |= TUI_REVERSE;
                }
                TuiDraw_Fill(&cd, x, Y0(tv) - 1, c->o.width, 1, h.fg, h.bg, attr);
            }
            DrawLabel(&cd, x, Y0(tv) - 1, c->o.width, c->h.anchor, TuiImage_Pick(c->h.image, c->state), c->h.text, h.fg,
                      h.bg, attr);
            if (c->o.width > 0 && IsSeparator(w, i, x, right)) {
                TuiDraw_Char(&cd, right, Y0(tv) - 1, TuiGlyph(0x2502), h.fg, h.bg, TUI_UNDERLINE);
            }
        }
    }
    for (r = 0, it = ItemAtRow(w, tv->top); it && r < rows; it = NextRow(it), r++) {
        DrawItem(w, &cd, it, Y0(tv) + r, field);
    }
    if (w->state & ST_FOCUS) {
        TuiScreen_SetCursor(-1, -1);
    }
}

static void Scrolled(Win *w)
{
    Tree *tv = TV(w);
    if (tv->notify) {
        tv->notify = 0;
        TuiEvent_Virtual(w, "TreeviewSelect");
        if (w->flags & WF_DEAD) {
            return;
        }
    }
    if (!(w->flags & WF_MAPPED)) {
        return;
    }
    Layout(w);
    TuiScroll_Report(w, tv->yscroll, tv->top, Rows(w), CountRows(w), tv->lastY);
    if (!(w->flags & WF_DEAD)) {
        TuiScroll_Report(w, tv->xscroll, tv->left, tv->areaW, TreeWidth(tv), tv->lastX);
    }
}

/* ---------------------------------------------------------- コマンドの部品 */

static int Usage(Tcl_Interp *interp, int n, Tcl_Obj *const objv[], const char *msg)
{
    TuiGet_Usage(interp, n, objv, msg);
    return TCL_ERROR;
}

static Item *FindItem(Tcl_Interp *interp, Win *w, Tcl_Obj *id)
{
    const char *s = Tcl_GetString(id);
    Tcl_HashEntry *e;
    if (!*s) {
        return &TV(w)->root;
    }
    e = Tcl_FindHashEntry(&TV(w)->items, s);
    if (e) {
        return (Item *)Tcl_GetHashValue(e);
    }
    Tcl_SetObjResult(interp, Tcl_ObjPrintf("Item %s not found", s));
    return NULL;
}

/* リストの全項目が存在することを確かめる。中身の参照はリストが生きている間だけ有効。 */
static int CheckItems(Tcl_Interp *interp, Win *w, Tcl_Obj *list, Tcl_Size *n, Tcl_Obj ***v)
{
    Tcl_Size i;
    if (Tcl_ListObjGetElements(interp, list, n, v) != TCL_OK) {
        return TCL_ERROR;
    }
    for (i = 0; i < *n; i++) {
        if (!FindItem(interp, w, (*v)[i])) {
            return TCL_ERROR;
        }
    }
    return TCL_OK;
}

static int CheckCycle(Tcl_Interp *interp, Win *w, const Item *it, const Item *parent)
{
    const Item *p;
    for (p = parent; p; p = p->parent) {
        if (p == it) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("Cannot insert %s as descendant of %s", Id(w, it), Id(w, parent)));
            return TCL_ERROR;
        }
    }
    return TCL_OK;
}

/* 挿入位置の直前の項目を求める。先頭ならNULL。 */
static int GetPosition(Tcl_Interp *interp, const Item *parent, Tcl_Obj *o, Item **prev)
{
    Item *next = parent->children;
    int n;
    *prev = NULL;
    if (strcmp(Tcl_GetString(o), "end") == 0) {
        *prev = parent->lastChild;
        return TCL_OK;
    }
    if (Tcl_GetIntFromObj(interp, o, &n) != TCL_OK) {
        return TCL_ERROR;
    }
    for (; next && n > 0; n--, next = next->next) {
        *prev = next;
    }
    return TCL_OK;
}

static int ItemApplied(Tcl_Interp *interp, void *cd)
{
    Item *it = (Item *)cd;
    Tcl_Size n;
    if (Tcl_ListObjLength(interp, it->set.opts[IT_VALUES], &n) != TCL_OK) {
        return TCL_ERROR;
    }
    return Tcl_ListObjLength(interp, it->set.opts[IT_TAGS], &n);
}

static int ItemOptions(Tcl_Interp *interp, Win *w, Item *it, int objc, Tcl_Obj *const objv[])
{
    Tcl_Obj **v;
    Tcl_Size n, i;
    int changed;
    if (TuiSet_Options(interp, &it->set, objc, objv, ItemApplied, it, &changed) != TCL_OK) {
        return TCL_ERROR;
    }
    if (!changed) {
        return TCL_OK;
    }
    Tcl_ListObjGetElements(NULL, it->set.opts[IT_TAGS], &n, &v);
    for (i = 0; i < n; i++) {
        GetTag(TV(w), Tcl_GetString(v[i]));
    }
    Dirty(w);
    return TCL_OK;
}

static int InsertCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    Tree *tv = TV(w);
    Item *parent, *prev, *it;
    Tcl_HashEntry *e;
    int isNew;
    char buf[32];

    if (objc < 3) {
        return Usage(interp, 1, objv, "parent index ?-id id? -options...");
    }
    if (!(parent = FindItem(interp, w, objv[1])) || GetPosition(interp, parent, objv[2], &prev) != TCL_OK) {
        return TCL_ERROR;
    }
    objc -= 3;
    objv += 3;
    if (objc >= 2 && strcmp(Tcl_GetString(objv[0]), "-id") == 0) {
        const char *id = Tcl_GetString(objv[1]);
        e = Tcl_CreateHashEntry(&tv->items, id, &isNew);
        if (!*id || !isNew) {
            if (isNew) {
                Tcl_DeleteHashEntry(e);
            }
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("Item %s already exists", id));
            return TCL_ERROR;
        }
        objc -= 2;
        objv += 2;
    } else {
        do {
            sprintf(buf, "I%03X", (unsigned)++tv->serial);
            e = Tcl_CreateHashEntry(&tv->items, buf, &isNew);
        } while (!isNew);
    }
    it = NewItem();
    it->entry = e;
    Tcl_SetHashValue(e, it);
    if (objc == 1) {   /* 値がない。オプション名の誤りを優先して報告する */
        if (TuiSet_Cget(interp, &it->set, objv[0]) == TCL_OK) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("value for \"%s\" missing", Tcl_GetString(objv[0])));
        }
    }
    if (objc == 1 || (objc && ItemOptions(interp, w, it, objc, objv) != TCL_OK)) {
        DeleteItem(w, it);
        return TCL_ERROR;
    }
    Attach(it, parent, prev);
    Dirty(w);
    Tcl_SetObjResult(interp, Tcl_NewStringObj(Id(w, it), -1));
    return TCL_OK;
}

static int ChildrenCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    Item *parent, *it;
    Tcl_Obj **v, *res;
    Tcl_Size n, i;

    if (objc < 2 || objc > 3) {
        return Usage(interp, 1, objv, "item ?newchildren?");
    }
    if (!(parent = FindItem(interp, w, objv[1]))) {
        return TCL_ERROR;
    }
    if (objc == 2) {
        res = Tcl_NewListObj(0, NULL);
        for (it = parent->children; it; it = it->next) {
            Tcl_ListObjAppendElement(NULL, res, Tcl_NewStringObj(Id(w, it), -1));
        }
        Tcl_SetObjResult(interp, res);
        return TCL_OK;
    }
    if (CheckItems(interp, w, objv[2], &n, &v) != TCL_OK) {
        return TCL_ERROR;
    }
    for (i = 0; i < n; i++) {
        if (CheckCycle(interp, w, FindItem(interp, w, v[i]), parent) != TCL_OK) {
            return TCL_ERROR;
        }
    }
    while (parent->children) {
        Detach(parent->children);
    }
    for (i = 0; i < n; i++) {
        it = FindItem(interp, w, v[i]);
        if (it->parent == parent) {
            continue;   /* 同じ項目が2度書かれている */
        }
        Detach(it);
        Attach(it, parent, parent->lastChild);
    }
    Dirty(w);
    return TCL_OK;
}

static int MoveCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    Item *it, *parent, *prev;
    if (objc != 4) {
        return Usage(interp, 1, objv, "item parent index");
    }
    if (!(it = FindItem(interp, w, objv[1])) || !(parent = FindItem(interp, w, objv[2])) ||
        GetPosition(interp, parent, objv[3], &prev) != TCL_OK || CheckCycle(interp, w, it, parent) != TCL_OK) {
        return TCL_ERROR;
    }
    if (it != prev) {
        Detach(it);
        Attach(it, parent, prev);
    }
    Dirty(w);
    return TCL_OK;
}

static int RemoveCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[], int delete)
{
    Tcl_Obj **v;
    Tcl_Size n, i;
    if (objc != 2) {
        return Usage(interp, 1, objv, delete ? "items" : "item");
    }
    if (CheckItems(interp, w, objv[1], &n, &v) != TCL_OK) {
        return TCL_ERROR;
    }
    for (i = 0; i < n; i++) {
        if (!*Tcl_GetString(v[i])) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("Cannot %s root item", delete ? "delete" : "detach"));
            return TCL_ERROR;
        }
    }
    for (i = 0; i < n; i++) {
        /* 親と一緒に、すでに消えていることがある。 */
        Tcl_HashEntry *e = Tcl_FindHashEntry(&TV(w)->items, Tcl_GetString(v[i]));
        if (!e) {
            continue;
        }
        if (delete) {
            DeleteItem(w, (Item *)Tcl_GetHashValue(e));
        } else {
            Detach((Item *)Tcl_GetHashValue(e));
        }
    }
    Dirty(w);
    return TCL_OK;
}

static int SetCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    Tree *tv = TV(w);
    Item *it;
    Column *c;
    Tcl_Obj **v, *res;
    Tcl_Size n;
    int k;

    if (objc < 2 || objc > 4) {
        return Usage(interp, 1, objv, "item ?column ?value??");
    }
    if (!(it = FindItem(interp, w, objv[1]))) {
        return TCL_ERROR;
    }
    Tcl_ListObjGetElements(NULL, it->set.opts[IT_VALUES], &n, &v);
    if (objc == 2) {
        res = Tcl_NewListObj(0, NULL);
        for (k = 0; k < tv->nCols && k < n; k++) {
            Tcl_ListObjAppendElement(NULL, res, tv->cols[k]->id);
            Tcl_ListObjAppendElement(NULL, res, v[k]);
        }
        Tcl_SetObjResult(interp, res);
        return TCL_OK;
    }
    if (!(c = FindColumn(interp, w, objv[2]))) {
        return TCL_ERROR;
    }
    if (c == tv->col0) {
        Tcl_SetObjResult(interp, Tcl_NewStringObj("Display column #0 cannot be set", -1));
        return TCL_ERROR;
    }
    for (k = 0; tv->cols[k] != c; k++) {
    }
    if (objc == 3) {
        if (k < n) {
            Tcl_SetObjResult(interp, v[k]);
        }
        return TCL_OK;
    }
    res = Tcl_DuplicateObj(it->set.opts[IT_VALUES]);
    for (; n < tv->nCols; n++) {
        Tcl_ListObjAppendElement(NULL, res, Tcl_NewObj());
    }
    Tcl_ListObjReplace(NULL, res, k, 1, 1, &objv[3]);
    Store(&it->set.opts[IT_VALUES], res);
    TuiApp_Redraw(w->app);
    return TCL_OK;
}

static int ColumnCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    Tree *tv = TV(w);
    Column *c;
    int i, old, changed;
    if (objc < 2) {
        return Usage(interp, 1, objv, "column -option value...");
    }
    if (!(c = FindColumn(interp, w, objv[1]))) {
        return TCL_ERROR;
    }
    for (i = 2; i + 1 < objc; i += 2) {
        if (strcmp(Tcl_GetString(objv[i]), "-id") == 0) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj("Attempt to change read-only option", -1));
            return TCL_ERROR;
        }
    }
    Layout(w);
    old = c->o.width;
    if (TuiSet_Options(interp, &c->set, objc - 2, objv + 2, NULL, NULL, &changed) != TCL_OK) {
        return TCL_ERROR;
    }
    if (!changed) {
        return TCL_OK;
    }
    if (c->o.width != old) {
        c->wanted = c->o.width;
        /* 表示中の列だけが、余りと帳尻を合わせる対象になる。 */
        for (i = First(tv); i < tv->nDisp; i++) {
            if (tv->disp[i] == c && (w->flags & WF_MAPPED)) {
                tv->slack += old - c->o.width;
            }
        }
        Measure(w);
        TuiApp_Relayout(w->app);
    }
    TuiScroll_Changed(w);
    return TCL_OK;
}

static int HeadingCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    Column *c;
    int changed, code;
    if (objc < 2) {
        return Usage(interp, 1, objv, "column -option value...");
    }
    if (!(c = FindColumn(interp, w, objv[1]))) {
        return TCL_ERROR;
    }
    if (objc >= 3 && strcmp(Tcl_GetString(objv[2]), "state") == 0) {
        code = TuiState_Change(interp, &c->state, objc - 2, objv + 2);
        if (code == TCL_OK && objc > 3) {
            Tcl_ResetResult(interp);
        }
        TuiApp_Redraw(w->app);
        return code;
    }
    if (TuiSet_Options(interp, &c->head, objc - 2, objv + 2, NULL, NULL, &changed) != TCL_OK) {
        return TCL_ERROR;
    }
    if (objc == 2) {
        Tcl_Obj *res = Tcl_GetObjResult(interp), *word = Tcl_NewStringObj("state", -1);
        Tcl_IncrRefCount(res);
        Tcl_IncrRefCount(word);
        TuiState_Change(interp, &c->state, 1, &word);
        if (Tcl_IsShared(res)) {
            Tcl_Obj *copy = Tcl_DuplicateObj(res);
            Tcl_DecrRefCount(res);
            res = copy;
            Tcl_IncrRefCount(res);
        }
        Tcl_ListObjAppendElement(NULL, res, word);
        Tcl_ListObjAppendElement(NULL, res, Tcl_GetObjResult(interp));
        Tcl_SetObjResult(interp, res);
        Tcl_DecrRefCount(res);
        Tcl_DecrRefCount(word);
    }
    TuiApp_Redraw(w->app);
    return TCL_OK;
}

static int SelectionCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const ops[] = {"set", "add", "remove", "toggle", NULL};

    enum { SET, ADD, REMOVE, TOGGLE };

    Tree *tv = TV(w);
    Item *it;
    Tcl_Obj **v, *res;
    Tcl_HashEntry *e;
    Tcl_HashSearch s;
    Tcl_Size n, i;
    int op;

    if (objc == 1) {
        res = Tcl_NewListObj(0, NULL);
        for (it = &tv->root; (it = NextItem(it, &tv->root)) != NULL;) {
            if (it->selected) {
                Tcl_ListObjAppendElement(NULL, res, Tcl_NewStringObj(Id(w, it), -1));
            }
        }
        Tcl_SetObjResult(interp, res);
        return TCL_OK;
    }
    if (objc != 3) {
        return Usage(interp, 1, objv, "?add|remove|set|toggle items?");
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], ops, "selection operation", 0, &op) != TCL_OK ||
        CheckItems(interp, w, objv[2], &n, &v) != TCL_OK) {
        return TCL_ERROR;
    }
    if (op == SET) {
        for (e = Tcl_FirstHashEntry(&tv->items, &s); e; e = Tcl_NextHashEntry(&s)) {
            ((Item *)Tcl_GetHashValue(e))->selected = 0;
        }
    }
    for (i = 0; i < n; i++) {
        it = FindItem(interp, w, v[i]);
        if (it != &tv->root) {
            it->selected = op == TOGGLE ? !it->selected : op != REMOVE;
        }
    }
    SelectionChanged(w);
    return TCL_OK;
}

/* 束縛できるのはキー、ボタン、ポインタの移動、仮想イベントだけ。 */
static int BadEvent(const char *s)
{
    static const char *const bad[] = {"Enter",   "Leave",  "FocusIn",    "FocusOut", "Configure",  "Map", "Unmap",
                                      "Destroy", "Expose", "Visibility", "Activate", "Deactivate", NULL};
    int i;
    if (strncmp(s, "<<", 2) == 0) {
        return 0;
    }
    for (i = 0; bad[i]; i++) {
        const char *p = strstr(s, bad[i]);
        size_t len = strlen(bad[i]);
        if (p && p > s && strchr("<-", p[-1]) && strchr(">-", p[len])) {
            return 1;
        }
    }
    return 0;
}

static int TagCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {"add", "bind", "configure", "has", "names", "remove", NULL};

    enum { ADD, BIND, CONFIGURE, HAS, NAMES, REMOVE };

    Tree *tv = TV(w);
    Item *it;
    Tag *t;
    Tcl_Obj **v, *res;
    Tcl_HashEntry *e;
    Tcl_HashSearch hs;
    Tcl_Size n, i;
    const char *name;
    int k, changed;

    if (objc < 2) {
        return Usage(interp, 1, objv, "option ?arg ...?");
    }
    if (Tcl_GetIndexFromObj(interp, objv[1], subs, "command", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    name = objc > 2 ? Tcl_GetString(objv[2]) : "";
    switch (k) {
    case NAMES:
        if (objc != 2) {
            return Usage(interp, 2, objv, "");
        }
        res = Tcl_NewListObj(0, NULL);
        for (i = 0; i < tv->nTags; i++) {
            Tcl_ListObjAppendElement(NULL, res, Tcl_NewStringObj(tv->tags[i]->name, -1));
        }
        Tcl_SetObjResult(interp, res);
        return TCL_OK;
    case ADD:
        if (objc != 4) {
            return Usage(interp, 2, objv, "tagName items");
        }
        if (CheckItems(interp, w, objv[3], &n, &v) != TCL_OK) {
            return TCL_ERROR;
        }
        GetTag(tv, name);
        for (i = 0; i < n; i++) {
            AddTag(FindItem(interp, w, v[i]), name);
        }
        TuiApp_Redraw(w->app);
        return TCL_OK;
    case REMOVE:
        if (objc < 3) {
            return Usage(interp, 2, objv, "tagName items");
        }
        if (objc == 3) {
            for (e = Tcl_FirstHashEntry(&tv->items, &hs); e; e = Tcl_NextHashEntry(&hs)) {
                RemoveTag((Item *)Tcl_GetHashValue(e), name);
            }
            RemoveTag(&tv->root, name);
        } else {
            if (CheckItems(interp, w, objv[3], &n, &v) != TCL_OK) {
                return TCL_ERROR;
            }
            for (i = 0; i < n; i++) {
                RemoveTag(FindItem(interp, w, v[i]), name);
            }
        }
        TuiApp_Redraw(w->app);
        return TCL_OK;
    case HAS:
        if (objc != 3 && objc != 4) {
            return Usage(interp, 2, objv, "tagName ?item?");
        }
        GetTag(tv, name);
        if (objc == 4) {
            if (!(it = FindItem(interp, w, objv[3]))) {
                return TCL_ERROR;
            }
            Tcl_SetObjResult(interp, Tcl_NewBooleanObj(HasTag(it, name)));
            return TCL_OK;
        }
        res = Tcl_NewListObj(0, NULL);
        for (it = &tv->root; it; it = NextItem(it, &tv->root)) {
            if (HasTag(it, name)) {
                Tcl_ListObjAppendElement(NULL, res, Tcl_NewStringObj(Id(w, it), -1));
            }
        }
        Tcl_SetObjResult(interp, res);
        return TCL_OK;
    case CONFIGURE:
        if (objc < 3) {
            return Usage(interp, 2, objv, "tagName ?-option ?value ...??");
        }
        t = GetTag(tv, name);
        if (TuiSet_Options(interp, &t->set, objc - 3, objv + 3, NULL, NULL, &changed) != TCL_OK) {
            return TCL_ERROR;
        }
        if (changed) {
            TuiApp_Redraw(w->app);
        }
        return TCL_OK;
    case BIND:
        if (objc < 3 || objc > 5) {
            return Usage(interp, 2, objv, "tagName ?sequence? ?script?");
        }
        GetTag(tv, name);
        if (objc == 5 && BadEvent(Tcl_GetString(objv[3]))) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("unsupported event %s\n"
                                                   "only key, button, motion, and virtual events supported",
                                                   Tcl_GetString(objv[3])));
            return TCL_ERROR;
        }
        return TuiBind_PartCmd(interp, w, name, objc - 3, objv + 3);
    }
    return TCL_OK;
}

static int IdentifyCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const whats[] = {"region", "item", "column", "row", "element", NULL};

    enum { REGION, ITEM, COLUMN, ROW, ELEMENT, OLD };

    Tree *tv = TV(w);
    const char *region = "nothing", *element = "";
    Item *it = NULL;
    int what = OLD, x, y, i, left = 0;

    if (objc < 3 || objc > 4) {
        return Usage(interp, 1, objv, "command x y");
    }
    if ((objc == 4 && Tcl_GetIndexFromObj(interp, objv[1], whats, "command", 0, &what) != TCL_OK) ||
        TuiGet_Coord(interp, objv[objc - 2], 0, &x) != TCL_OK ||
        TuiGet_Coord(interp, objv[objc - 1], 1, &y) != TCL_OK) {
        return TCL_ERROR;
    }
    if (!(w->flags & WF_MAPPED)) {
        return TCL_OK;
    }
    Layout(w);
    i = ColumnAt(w, x, &left);
    if (tv->headings && y == Y0(tv) - 1) {
        if (i >= 0) {
            region = IsSeparator(w, i, left, x) ? "separator" : "heading";
        }
    } else if ((it = ItemAt(w, y)) != NULL && i >= 0) {
        region = i == 0 ? "tree" : "cell";
        element = i == 0 && it->children && x == left + Depth(it) * INDENT ? "Treeitem.indicator" : "text";
    }
    switch (what) {
    case REGION:
        Tcl_SetObjResult(interp, Tcl_NewStringObj(region, -1));
        break;
    case ELEMENT:
        Tcl_SetObjResult(interp, Tcl_NewStringObj(element, -1));
        break;
    case COLUMN:
        if (i >= 0) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("#%d", i));
        }
        break;
    case ITEM:
    case ROW:
        if (it) {
            Tcl_SetObjResult(interp, Tcl_NewStringObj(Id(w, it), -1));
        }
        break;
    default:
        if (*region == 't') {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("item %s %s", Id(w, it), element));
        } else if (*region == 'c') {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("cell %s #%d", Id(w, it), i));
        } else if (i >= 0 && *region != 'n') {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf("%s #%d", region, i));
        } else {
            Tcl_SetObjResult(interp, Tcl_NewStringObj("nothing", -1));
        }
    }
    return TCL_OK;
}

static int BboxCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    Tree *tv = TV(w);
    Item *it;
    Column *c = NULL;
    int x = X0(tv), width, row, i;
    if (objc < 2 || objc > 3) {
        return Usage(interp, 1, objv, "itemid ?column");
    }
    if (!(it = FindItem(interp, w, objv[1])) || (objc == 3 && !(c = FindColumn(interp, w, objv[2])))) {
        return TCL_ERROR;
    }
    if (!(w->flags & WF_MAPPED)) {
        return TCL_OK;
    }
    Layout(w);
    row = RowOf(w, it) - tv->top;
    if (row < 0 || row >= Rows(w) || RowOf(w, it) < 0) {
        return TCL_OK;
    }
    width = tv->areaW;
    if (c) {
        x -= tv->left;
        for (i = First(tv); i < tv->nDisp && tv->disp[i] != c; i++) {
            x += tv->disp[i]->o.width;
        }
        if (i >= tv->nDisp) {
            return TCL_OK;   /* 表示していない列 */
        }
        width = c->o.width;
        if (c == tv->col0) {
            x += Depth(it) * INDENT;
            width -= Depth(it) * INDENT;
        }
    }
    Tcl_SetObjResult(interp, Tcl_ObjPrintf("%d %d %d %d", TUI_PXX(x), TUI_PXY(Y0(tv) + row), TUI_PXX(width), tuiUnitH));
    return TCL_OK;
}

static int DragCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    Tree *tv = TV(w);
    Column *c;
    int i, x, at = X0(tv) - tv->left, delta, dl, rest;
    if (objc != 3) {
        return Usage(interp, 1, objv, "column xposition");
    }
    if (!(c = FindColumn(interp, w, objv[1])) || TuiGet_Coord(interp, objv[2], 0, &x) != TCL_OK) {
        return TCL_ERROR;
    }
    Layout(w);
    for (i = First(tv); i < tv->nDisp; i++) {
        at += tv->disp[i]->o.width;
        if (tv->disp[i] != c) {
            continue;
        }
        /* つまんだ境界線(右端の1セル)がxに来るようにし、増減を両隣と余りで吸収する。 */
        delta = x + 1 - at;
        dl = delta - Shove(tv, i - 1, -1, delta - Stretch(c, delta));
        rest = Shove(tv, i + 1, 1, PickupSlack(tv, -dl));
        tv->slack += rest;
        for (i = First(tv); i < tv->nDisp; i++) {
            tv->disp[i]->wanted = tv->disp[i]->o.width;
        }
        TuiScroll_Changed(w);
        return TCL_OK;
    }
    Tcl_SetObjResult(interp, Tcl_ObjPrintf("column %s is not displayed", Tcl_GetString(objv[1])));
    return TCL_ERROR;
}

static void See(Win *w, Item *it)
{
    Tree *tv = TV(w);
    Item *p;
    int row;
    for (p = it->parent; p && p->entry; p = p->parent) {
        if (!p->o.open) {
            TuiSet_Override(&p->set, "-open", "1");
            tv->rows = -1;
        }
    }
    row = RowOf(w, it);
    if (row >= 0) {
        if (row < tv->top) {
            tv->top = row;
        } else if (Rows(w) > 0 && row >= tv->top + Rows(w)) {
            tv->top = row - Rows(w) + 1;
        }
    }
    TuiScroll_Changed(w);
}

static int ViewCmd(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[], int vertical)
{
    Tree *tv = TV(w);
    int *pos = vertical ? &tv->top : &tv->left, visible, total, v;
    Layout(w);
    visible = vertical ? Rows(w) : AreaW(w);
    total = vertical ? CountRows(w) : TreeWidth(tv);
    if (objc == 1) {
        Tcl_SetObjResult(interp, TuiScroll_Fractions(*pos, visible, total));
        return TCL_OK;
    }
    if (objc == 2) {
        if (Tcl_GetIntFromObj(interp, objv[1], &v) != TCL_OK) {
            return TCL_ERROR;
        }
    } else {
        /* 1ページは見えている量そのもの。TuiScroll_Parseは2つ重ねるため、その分を足しておく。 */
        int page = objc == 4 && *Tcl_GetString(objv[3]) == 'p';
        if (TuiScroll_Parse(interp, objc, objv, *pos, visible + 2 * page, total + 2 * page, &v) != TCL_OK) {
            return TCL_ERROR;
        }
    }
    *pos = v;
    Layout(w);
    TuiScroll_Changed(w);
    return TCL_OK;
}

static int Command(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[])
{
    static const char *const subs[] = {
        "bbox",  "children", "cget",      "column", "configure", "delete", "detach", "drag",  "drop", "exists",
        "focus", "heading",  "identify",  "index",  "instate",   "insert", "item",   "move",  "next", "parent",
        "prev",  "see",      "selection", "set",    "state",     "tag",    "xview",  "yview", NULL};

    enum {
        BBOX,
        CHILDREN,
        CGET,
        COLUMN,
        CONFIGURE,
        DELETE,
        DETACH,
        DRAG,
        DROP,
        EXISTS,
        FOCUS,
        HEADING,
        IDENTIFY,
        INDEX,
        INSTATE,
        INSERT,
        ITEM,
        MOVE,
        NEXT,
        PARENT,
        PREV,
        SEE,
        SELECTION,
        SET,
        STATE,
        TAG,
        XVIEW,
        YVIEW
    };

    Tree *tv = TV(w);
    Item *it, *p;
    int k, n;

    if (Tcl_GetIndexFromObj(interp, objv[0], subs, "command", 0, &k) != TCL_OK) {
        return TCL_ERROR;
    }
    switch (k) {
    case BBOX:
        return BboxCmd(interp, w, objc, objv);
    case CHILDREN:
        return ChildrenCmd(interp, w, objc, objv);
    case COLUMN:
        return ColumnCmd(interp, w, objc, objv);
    case DELETE:
        return RemoveCmd(interp, w, objc, objv, 1);
    case DETACH:
        return RemoveCmd(interp, w, objc, objv, 0);
    case DRAG:
        return DragCmd(interp, w, objc, objv);
    case HEADING:
        return HeadingCmd(interp, w, objc, objv);
    case IDENTIFY:
        return IdentifyCmd(interp, w, objc, objv);
    case INSERT:
        return InsertCmd(interp, w, objc, objv);
    case MOVE:
        return MoveCmd(interp, w, objc, objv);
    case SELECTION:
        return SelectionCmd(interp, w, objc, objv);
    case SET:
        return SetCmd(interp, w, objc, objv);
    case TAG:
        return TagCmd(interp, w, objc, objv);
    case XVIEW:
        return ViewCmd(interp, w, objc, objv, 0);
    case YVIEW:
        return ViewCmd(interp, w, objc, objv, 1);
    case STATE:
    case INSTATE:
        return TuiState_Command(interp, w, objc, objv);
    case DROP:
        if (objc != 1) {
            return Usage(interp, 1, objv, "");
        }
        tv->slack = AreaW(w) - TreeWidth(tv);
        return TCL_OK;
    case EXISTS:
        if (objc != 2) {
            return Usage(interp, 1, objv, "itemid");
        }
        Tcl_SetObjResult(interp, Tcl_NewBooleanObj(FindItem(interp, w, objv[1]) != NULL));
        return TCL_OK;
    case FOCUS:
        if (objc > 2) {
            return Usage(interp, 1, objv, "?newFocus?");
        }
        if (objc == 1) {
            if (tv->focus) {
                Tcl_SetObjResult(interp, Tcl_NewStringObj(Id(w, tv->focus), -1));
            }
            return TCL_OK;
        }
        if (!(it = FindItem(interp, w, objv[1]))) {
            return TCL_ERROR;
        }
        tv->focus = it == &tv->root ? NULL : it;
        TuiApp_Redraw(w->app);
        return TCL_OK;
    case ITEM:
        if (objc < 2) {
            return Usage(interp, 1, objv, "item ?option ?value??...");
        }
        if (!(it = FindItem(interp, w, objv[1]))) {
            return TCL_ERROR;
        }
        return ItemOptions(interp, w, it, objc - 2, objv + 2);
    case INDEX:
    case NEXT:
    case PARENT:
    case PREV:
    case SEE:
        if (objc != 2) {
            return Usage(interp, 1, objv, "item");
        }
        if (!(it = FindItem(interp, w, objv[1]))) {
            return TCL_ERROR;
        }
        if (k == INDEX) {
            for (n = 0, p = it->prev; p; p = p->prev) {
                n++;
            }
            Tcl_SetObjResult(interp, Tcl_NewIntObj(n));
        } else if (k == SEE) {
            See(w, it);
        } else {
            p = k == NEXT ? it->next : k == PREV ? it->prev : it->parent;
            if (p) {
                Tcl_SetObjResult(interp, Tcl_NewStringObj(Id(w, p), -1));
            }
        }
        return TCL_OK;
    }
    return TCL_CONTINUE;
}

/* 項目のタグに付いた束縛を実行する。キーはフォーカスのある項目、ほかはポインタの下の項目が対象。 */
static void Event(Win *w, Ev *ev)
{
    Item *it;
    Tcl_Obj *tags;
    int x, y;
    switch (ev->type) {
    case EV_KEY:
    case EV_KEYREL:
    case EV_VIRTUAL:
        it = TV(w)->focus;
        break;
    case EV_BUTTON:
    case EV_BUTTONREL:
    case EV_MOTION:
        TuiWin_RootPos(w, &x, &y);
        Layout(w);
        it = ItemAt(w, ev->rootY - y);
        break;
    default:
        return;
    }
    if (!it) {
        return;
    }
    tags = it->set.opts[IT_TAGS];
    Tcl_IncrRefCount(tags);
    TuiBind_FireParts(w, ev, tags, NULL);
    Tcl_DecrRefCount(tags);
}

/* -------------------------------------------------------- ウィジェット本体 */

static void Init(Win *w)
{
    Tree *tv = TV(w);
    Tcl_Obj *empty = Tcl_NewObj();
    tv->box = 1;
    tv->columns = tv->displaycolumns = tv->show = tv->selectmode = tv->padding = tv->xscroll = tv->yscroll = "";
    Tcl_InitHashTable(&tv->items, TCL_STRING_KEYS);
    SetUp(&tv->root.set, itemSpecs, &tv->root.o, sizeof tv->root.o, &tv->root.unused);
    tv->col0 = NewColumn(empty);
    tv->disp = (Column **)ckalloc(sizeof(Column *));
    tv->disp[0] = tv->col0;
    tv->nDisp = 1;
    tv->rows = -1;
    tv->tags = (Tag **)ckalloc(sizeof(Tag *));
    Store(&tv->colSpec, empty);
    Store(&tv->dispSpec, empty);
    tv->lastY[0] = tv->lastX[0] = -1;
}

/* -columnsと-displaycolumnsを反映する。全て確かめてから差し替える。 */
static int BuildColumns(Tcl_Interp *interp, Win *w, int newCols)
{
    Tree *tv = TV(w);
    Tcl_Obj *cs = Tcl_NewStringObj(tv->columns, -1), *ds = Tcl_NewStringObj(tv->displaycolumns, -1), **v;
    Column **cols = tv->cols, **disp = NULL;
    Tcl_Size n;
    int nCols = tv->nCols, nDisp = 1, i, k;

    Tcl_IncrRefCount(cs);
    Tcl_IncrRefCount(ds);
    if (newCols) {
        if (Tcl_ListObjGetElements(interp, cs, &n, &v) != TCL_OK) {
            goto fail0;
        }
        nCols = (int)n;
        cols = (Column **)ckalloc(sizeof(Column *) * (size_t)(n + 1));
        for (i = 0; i < nCols; i++) {
            cols[i] = NewColumn(v[i]);
        }
    }
    if (strcmp(tv->displaycolumns, "#all") == 0) {
        disp = (Column **)ckalloc(sizeof(Column *) * (size_t)(nCols + 1));
        for (i = 0; i < nCols; i++) {
            disp[nDisp++] = cols[i];
        }
    } else {
        if (Tcl_ListObjGetElements(interp, ds, &n, &v) != TCL_OK) {
            goto fail;
        }
        disp = (Column **)ckalloc(sizeof(Column *) * (size_t)(n + 1));
        for (i = 0; i < (int)n; i++) {
            if (NamedColumn(interp, cols, nCols, v[i], &k) != TCL_OK) {
                goto fail;
            }
            disp[nDisp++] = cols[k];
        }
    }
    disp[0] = tv->col0;
    if (newCols) {
        FreeColumns(tv->cols, tv->nCols);
    }
    ckfree((char *)tv->disp);
    tv->cols = cols;
    tv->nCols = nCols;
    tv->disp = disp;
    tv->nDisp = nDisp;
    Store(&tv->colSpec, cs);
    Store(&tv->dispSpec, ds);
    Tcl_DecrRefCount(cs);
    Tcl_DecrRefCount(ds);
    return TCL_OK;
fail:
    if (newCols) {
        FreeColumns(cols, nCols);
    }
    if (disp) {
        ckfree((char *)disp);
    }
fail0:
    Tcl_DecrRefCount(cs);
    Tcl_DecrRefCount(ds);
    return TCL_ERROR;
}

static int Configured(Tcl_Interp *interp, Win *w)
{
    static const char *const shows[] = {"tree", "headings"};
    Tree *tv = TV(w);
    Tcl_Obj *o, **v;
    Tcl_Size n, i;
    int show[2] = {0, 0}, wasTree = tv->tree, code, newCols, newDisp, pad[4];

    if (strcmp(tv->selectmode, "none") != 0 && strcmp(tv->selectmode, "browse") != 0 &&
        strcmp(tv->selectmode, "extended") != 0) {
        Tcl_SetObjResult(interp,
                         Tcl_ObjPrintf("bad selectmode \"%s\": must be none, browse, or extended", tv->selectmode));
        return TCL_ERROR;
    }
    o = Tcl_NewStringObj(tv->show, -1);
    Tcl_IncrRefCount(o);
    code = Tcl_ListObjGetElements(interp, o, &n, &v);
    for (i = 0; code == TCL_OK && i < n; i++) {
        const char *s = Tcl_GetString(v[i]);
        int k = strcmp(s, shows[0]) == 0 ? 0 : strcmp(s, shows[1]) == 0 ? 1 : -1;
        if (k >= 0) {
            show[k] = 1;
            continue;
        }
        Tcl_SetObjResult(interp, Tcl_ObjPrintf("bad value \"%s\": must be tree or headings", s));
        code = TCL_ERROR;
    }
    Tcl_DecrRefCount(o);
    if (code != TCL_OK || TuiGet_Padding(interp, tv->padding, pad) != TCL_OK) {
        return TCL_ERROR;
    }

    newCols = strcmp(tv->columns, Tcl_GetString(tv->colSpec)) != 0;
    newDisp = newCols || strcmp(tv->displaycolumns, Tcl_GetString(tv->dispSpec)) != 0;
    if (newDisp && BuildColumns(interp, w, newCols) != TCL_OK) {
        return TCL_ERROR;
    }
    memcpy(tv->pad, pad, sizeof pad);
    tv->tree = show[0];
    tv->headings = show[1];
    if (newDisp || tv->tree != wasTree) {
        /* 列の顔ぶれが変わったら、決められた幅から配り直す。 */
        for (i = 0; i < tv->nDisp; i++) {
            SetWidth(tv->disp[i], tv->disp[i]->wanted);
        }
        tv->slack = 0;
        tv->areaW = -1;
    }
    tv->lastX[0] = tv->lastY[0] = -1;
    TuiScroll_Changed(w);
    return TCL_OK;
}

static void Destroy(Win *w)
{
    Tree *tv = TV(w);
    int i;
    for (i = 0; i < tv->nTags; i++) {
        TuiBind_DeletePart(w, tv->tags[i]->name);
    }
}

static void Release(Win *w)
{
    Tree *tv = TV(w);
    Tcl_HashEntry *e;
    Tcl_HashSearch s;
    int i;
    for (e = Tcl_FirstHashEntry(&tv->items, &s); e; e = Tcl_NextHashEntry(&s)) {
        Item *it = (Item *)Tcl_GetHashValue(e);
        TuiSet_Free(&it->set);
        ckfree((char *)it);
    }
    Tcl_DeleteHashTable(&tv->items);
    TuiSet_Free(&tv->root.set);
    for (i = 0; i < tv->nTags; i++) {
        TuiSet_Free(&tv->tags[i]->set);
        ckfree(tv->tags[i]->name);
        ckfree((char *)tv->tags[i]);
    }
    ckfree((char *)tv->tags);
    FreeColumns(tv->cols, tv->nCols);
    FreeColumn(tv->col0);
    ckfree((char *)tv->disp);
    Tcl_DecrRefCount(tv->colSpec);
    Tcl_DecrRefCount(tv->dispSpec);
}

/* clang-format off */
const WidgetClass tuiTreeviewClasses[] = {
    {"ttk::treeview", "Treeview", specs, sizeof(Tree), 0, Init, Configured, Measure, Display, Command,
     Destroy, NULL, Scrolled, Release, Event},
    {NULL, NULL, NULL, 0, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL}
};
/* clang-format on */
