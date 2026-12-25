/*
 * tuitk_int.h -- コア内部で共有する型と関数
 *
 * 座標の単位は全て文字セル。Tkで「ピクセル」だった値はそのままセル数と読む。
 */
#ifndef TUITK_INT_H
#define TUITK_INT_H

#include <stddef.h>
#include <tcl.h>
#include "../include/tuitk.h"
#include "backend/backend.h"

/* Tcl 9ではリスト長等がTcl_Size(ptrdiff_t)になった。8.6ではintのまま扱う。 */
#ifndef TCL_SIZE_MAX
typedef int Tcl_Size;
#endif

#define TUI_UNUSED(x) ((void)(x))

typedef struct App App;
typedef struct Win Win;

/* ---------------------------------------------------------------- 文字列 */

int TuiUtf_Next(const char *s, const char *end, unsigned int *cp); /* 進んだバイト数 */
int TuiUtf_Encode(unsigned int cp, char *buf);                     /* bufは5バイト以上 */
int TuiUtf_Count(const char *s);                                   /* コードポイント数 */
const char *TuiUtf_At(const char *s, int index);
int TuiUtf_CharWidth(unsigned int cp);                             /* 0, 1, 2 */
int TuiUtf_IsAmbiguous(unsigned int cp);                           /* 曖昧な幅の文字か */
int TuiUtf_IsCombining(unsigned int cp);                           /* 前の文字に重ねる、幅0の文字か */
unsigned int TuiUtf_Compose(unsigned int base, unsigned int mark);  /* かなと濁点を合わせた文字。無ければ0 */
void TuiUtf_SetAmbiguous(int width);                                /* 曖昧な幅を1か2にする */
int TuiUtf_Ambiguous(void);
void TuiScreen_ChooseAmbiguous(int width);                          /* 端末に確かめずに、この幅を使う */
int TuiUtf_Width(const char *s, int bytes);                        /* 表示幅 */

typedef struct TextLine {
    const char *s;
    int bytes, width;
} TextLine;

typedef struct TextLayout {
    TextLine *lines;
    int count, width;
} TextLayout;

void TuiText_Layout(TextLayout *tl, const char *s, int wrap);       /* wrap<=0で折り返し無し */
void TuiText_Free(TextLayout *tl);

/* ------------------------------------------------------------------ 描画 */

/* ox,oyはウィンドウ左上の画面座標、x0..y1はクリップ範囲(画面座標、x1,y1は範囲外)。 */
typedef struct Draw {
    int ox, oy, x0, y0, x1, y1;
} Draw;

int TuiScreen_Ensure(Tcl_Interp *interp, void (*ready)(void));     /* 起動済みなら何もしない */
int TuiScreen_Started(void);
int TuiScreen_Headless(void);                                       /* headlessで起動している */
void TuiScreen_Stop(void);
void TuiScreen_Size(int *w, int *h);
void TuiScreen_Begin(void);                                         /* 1フレームの描画開始 */
void TuiScreen_End(void);                                           /* 差分だけを送出 */
void TuiScreen_SetCursor(int x, int y);                             /* 画面座標 */
void TuiScreen_Resized(void);
void TuiScreen_Beep(void);
int TuiScreen_Poll(TuiInput *in);
const TuiCell *TuiScreen_Cell(int x, int y);                        /* 最後に送出した内容 */
void TuiScreen_SetClipboard(const char *s, size_t n);
void TuiScreen_SetTitle(const char *s);                             /* 変わったときだけバックエンドへ送る */
char *TuiScreen_GetClipboard(void);                                 /* mallocした文字列か、NULL */

void TuiDraw_Fill(Draw *d, int x, int y, int w, int h, int fg, int bg, int attr);
int TuiDraw_Text(Draw *d, int x, int y, const char *s, int bytes, int fg, int bg, int attr);
void TuiDraw_Char(Draw *d, int x, int y, unsigned int ch, int fg, int bg, int attr);
void TuiDraw_Box(Draw *d, int x, int y, int w, int h, int relief, int fg, int bg, int attr);
unsigned int TuiGlyph(unsigned int ch);       /* ライブラリが描く記号。曖昧な幅が2桁ならASCIIに替える */
int TuiGlyph_Mix(int up, int lo);           /* 上下2色のセルを1色で描くときの色 */

/* ------------------------------------------------------------ オプション */

typedef enum OptType {
    OPT_STRING,
    OPT_DOUBLE,
    OPT_PIXELS,
    OPT_INT,
    OPT_BOOL,
    OPT_COLOR,
    OPT_ANCHOR,
    OPT_LABELANCHOR,
    OPT_JUSTIFY,
    OPT_RELIEF,
    OPT_STATE,
    OPT_FONT,
    OPT_BOOLUNSET,
    OPT_JUSTIFYUNSET,
    OPT_PIXELSUNSET,
    OPT_RELIEFUNSET,   /* 空文字列を「未指定」(-1)として受け付ける */
    OPT_IMAGE,                         /* 画像の名前(文字列として書き込む)。存在を確かめ、使用数を数える */
    OPT_IMAGES,                        /* ttkの形式。「画像 ?状態 画像 ...?」 */
    OPT_IMAGESLAZY,                    /* 同じ形式だが、存在は確かめない(ttk::treeviewの見出しやタグ) */
    OPT_COMPOUND,
    OPT_TTKCOMPOUND,
    OPT_LIST,                          /* 文字列と同じだが、cgetはリストを返す */
    OPT_SYNONYM   /* dbNameが別名の指す先 */
} OptType;

/* offset < 0 のオプションは値を保持するだけで、端末では効果を持たない。 */
/* OPT_STATEのoffsetには、使える状態の組を書く。 */
enum { STATES_ACTIVE = -1, STATES_READONLY = -2, STATES_NORMAL = -3, STATES_TTK = -4 };

typedef struct OptSpec {
    const char *name, *dbName, *dbClass, *def;
    OptType type;
    int offset;
} OptSpec;

enum { ANCHOR_N, ANCHOR_NE, ANCHOR_E, ANCHOR_SE, ANCHOR_S, ANCHOR_SW, ANCHOR_W, ANCHOR_NW, ANCHOR_CENTER };

enum {
    LABEL_E,
    LABEL_EN,
    LABEL_ES,
    LABEL_N,
    LABEL_NE,
    LABEL_NW,
    LABEL_S,
    LABEL_SE,
    LABEL_SW,
    LABEL_W,
    LABEL_WN,
    LABEL_WS
};

enum { JUSTIFY_LEFT, JUSTIFY_RIGHT, JUSTIFY_CENTER };

enum { RELIEF_FLAT, RELIEF_GROOVE, RELIEF_RAISED, RELIEF_RIDGE, RELIEF_SOLID, RELIEF_SUNKEN };

/* ウィジェット状態。ttkの状態ビットに合わせ、classicの-stateもここへ写す。 */
#define ST_ACTIVE 0x01
#define ST_DISABLED 0x02
#define ST_FOCUS 0x04
#define ST_PRESSED 0x08
#define ST_SELECTED 0x10
#define ST_READONLY 0x20
#define ST_ALTERNATE 0x40
#define ST_INVALID 0x80

/* オプションの値一式。ウィジェットのほか、メニュー項目とテキストのタグにも使う。 */
typedef struct OptSet {
    const OptSpec *specs;
    size_t recSize;
    void *rec;
    Tcl_Obj **opts;
    unsigned *state;          /* OPT_STATEの書き込み先 */
} OptSet;

/* 変更後に呼ばれる。失敗を返すと、値は変更前に戻る。 */
typedef int OptApplied(Tcl_Interp *interp, void *cd);

int TuiSet_Init(Tcl_Interp *interp, OptSet *set);                 /* 既定値を入れる */
int TuiSet_Configure(Tcl_Interp *interp, OptSet *set, int objc, Tcl_Obj *const objv[], OptApplied *applied, void *cd,
                     int *changed);
int TuiSet_Cget(Tcl_Interp *interp, const OptSet *set, Tcl_Obj *name);
void TuiSet_Override(OptSet *set, const char *name, const char *value);
/* ttkの部品(タブ、項目、列など)の形式。引数なしは「-名前 値」の一覧、1つなら値を返す。 */
int TuiSet_Options(Tcl_Interp *interp, OptSet *set, int objc, Tcl_Obj *const objv[], OptApplied *applied, void *cd,
                   int *changed);
void TuiSet_Free(OptSet *set);

int TuiOpt_Init(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[]);
int TuiOpt_Configure(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[]);
int TuiOpt_Cget(Tcl_Interp *interp, Win *w, Tcl_Obj *name);
void TuiOpt_Override(Win *w, const char *name, const char *value);  /* 検証なしの内部更新 */
const char *TuiOpt_Get(Win *w, const char *name);                  /* 無ければNULL */

/* optionコマンドで登録された値。clsは、wのクラスの代わりに使う名前(NULLならwのクラス)。無ければNULL。 */
const char *TuiOptDb_Get(Win *w, const char *name, const char *optClass, const char *cls);
/* specsと同じ並びの値の配列(無い所はNULL)。ckfreeで解放する。1つも登録が無ければNULL。 */
const char **TuiOptDb_Values(Win *w, const OptSpec *specs);
void TuiOptDb_Clear(App *app);
int TuiOption_Cmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[]);
void TuiOpt_Free(Win *w);

/*
 * 配置の単位。1セルを何ピクセルとみなすか(tuitk::pixelcell)。既定は1x1で、ピクセルとセルを区別しない。
 * 内部の寸法は常にセルで、スクリプトとの受け渡しのときだけ換算する。
 */
extern int tuiUnitW, tuiUnitH;

typedef enum {
    PX_X,
    PX_Y,          /* 位置や余白。最も近いセル */
    PX_W,
    PX_H,          /* 大きさ。0でなければ1セル以上 */
    PX_LINE              /* 線の太さ。0でなければ1セル以上 */
} TuiAxis;

int TuiGet_Pixels(Tcl_Interp *interp, Tcl_Obj *obj, TuiAxis axis, int *out);
int TuiGet_Coord(Tcl_Interp *interp, Tcl_Obj *obj, int vertical, int *out);     /* マウスなどの位置。含まれるセル */
int TuiCell_At(int pixels, int vertical);
int TuiCell_Size(double pixels, TuiAxis axis);
int TuiCell_Turn(int cells);           /* 横方向として換算した長さを、縦方向に直す */
#define TUI_PXX(cells) ((cells) * tuiUnitW)
#define TUI_PXY(cells) ((cells) * tuiUnitH)
int TuiGet_Pad(Tcl_Interp *interp, Tcl_Obj *obj, TuiAxis axis, int *a, int *b);
int TuiGet_Color(Tcl_Interp *interp, const char *s, int *out);
int TuiGet_Anchor(Tcl_Interp *interp, Tcl_Obj *obj, int *out);
/* Tcl_WrongNumArgsと同じ。WidgetClass.commandのobjvを渡すと、パス名から始まる使い方を示す。 */
/* 文字列の結果を、リストとしても扱えるようにする。Pythonなど、値の型を見る言語のため。 */
void TuiResult_List(Tcl_Interp *interp);
void TuiGet_Usage(Tcl_Interp *interp, int n, Tcl_Obj *const objv[], const char *msg);
int TuiGet_Orient(Tcl_Interp *interp, const char *s, int *vertical);
/* from..toの値をstep刻みで表すのに足りる書式。digitsが正なら、その有効桁数にする。 */
void TuiGet_NumberFormat(char buf[32], double from, double to, double step, int digits);
int TuiGet_Padding(Tcl_Interp *interp, const char *s, int pad[4]);  /* ttkの-padding。左上右下 */
int TuiState_Spec(Tcl_Interp *interp, Tcl_Obj *spec, unsigned *on, unsigned *off);  /* 「active !disabled」など */
int TuiState_Change(Tcl_Interp *interp, unsigned *state, int objc, Tcl_Obj *const objv[]);
int TuiState_Command(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[]);
extern const char *const tuiAnchorNames[];
void TuiAnchor_Place(int anchor, int availW, int availH, int w, int h, int *x, int *y);

/* ------------------------------------------------------------------ 画像 */

typedef struct TuiImage TuiImage;

/* canvasのための、画素単位の大きさと色。範囲が半分以上透明なら0を返す。 */
int TuiImage_Pixels(const char *name, int *w, int *h);
int TuiImage_Color(TuiImage *img, double x0, double y0, double x1, double y1, int *color);
const char *TuiImage_Text(const TuiImage *img);                        /* tuitk::imagetextの文字。無ければNULL */
int TuiImage_Check(Tcl_Interp *interp, const char *spec, int list);   /* listはttkの形式 */
void TuiImage_Use(const char *spec, int list, int delta);              /* 使用数の増減 */
/* 描ける画像が無ければNULL。戻り値は、次にスクリプトが動くまで有効。 */
TuiImage *TuiImage_Find(const char *name);
TuiImage *TuiImage_Pick(const char *spec, unsigned state);             /* ttkの形式から、状態に合うもの */
/* rowが真なら、1行の場所(メニュー、タブ、ツリー)に合わせて縮める。 */
void TuiImage_Cells(TuiImage *img, int row, int *w, int *h);
void TuiImage_Draw(TuiImage *img, int row, Draw *d, int x, int y, int fg, int bg, int attr);
/* photoの画素(1画素4バイト)。bitmapや代わりの文字を出すものはNULL。versionは中身が変わるたびに変わる */
const unsigned char *TuiImage_Rgba(const TuiImage *img, int *w, int *h, unsigned *version);
void TuiImage_CellSize(int *w, int *h);                                 /* tuitk::imagecell */

/*
 * 画像を画素のまま端末に描く(tuitk_graphics.c)。TuiImage_Drawが半分のブロックで描くときに、置いた場所を
 * 知らせる。送るときに、上に何も重なっていない範囲を画素の画像(sixel)に差し替える。
 */
int TuiGraphics_Place(TuiImage *img, int row, Draw *d, int x, int y, int w, int h, int bg); /* 使わないなら0 */
void TuiGraphics_Own(int place, Draw *d, int x, int y, int drawn);    /* 画像のセル。drawnは何か描いたか */
void TuiGraphics_Forget(TuiImage *img);                              /* 画像を消す前に呼ぶ */
extern int tuiGraphicsOn;                                            /* 画素で描いている */
void TuiGraphics_Overwritten(int x, int y);                         /* セルに別のものを描いた(画面座標) */
void TuiGraphics_Start(const TuiBackend *b, int headless);         /* 画面を開いた後、端末を調べる */
void TuiGraphics_Begin(int w, int h);                               /* 1フレームの描画の始め */
void TuiGraphics_Prepare(TuiCell *back, TuiCell *front, int w, int h, int all); /* 差分を送る前 */
void TuiGraphics_Sent(int x, int y, int n);                         /* 差分としてセルを送った */
void TuiGraphics_Emit(const TuiBackend *b);                         /* 差分を送った後、画像を送る */
Tcl_ObjCmdProc TuiGraphics_Cmd;

/* 画像と文字の並べ方(-compound)。x,yは全体の左上から。 */
typedef struct Compound {
    int w, h, image, ix, iy, text, tx, ty;
} Compound;

Compound TuiImage_Compound(TuiImage *img, int row, const char *compound, int tw, int th);
Tcl_ObjCmdProc TuiFont_Cmd, TuiPixelCell_Cmd;
int TuiGet_Font(Tcl_Interp *interp, Tcl_Obj *o, int *attr);           /* 端末で表せる属性だけを取り出す */
void TuiFont_Watch(const OptSet *set); /* 名前付きフォントの変更を反映する対象にする */
void TuiFont_Unwatch(const OptSet *set);
void TuiFont_FreeAll(void);
void Canv_DrawFree(void);
Tcl_ObjCmdProc TuiImage_Cmd, TuiImageCell_Cmd, TuiImageText_Cmd;

/* ------------------------------------------------------------ ttk::style */

#define STYLE_NOROOT 1 /* 「.」の設定は使わない */
#define STYLE_MAPONLY 2 /* mapだけを調べる */

/* 既定でない見た目。onは、mapのどの状態の条件で決まったか。反転などの既定の示し方を、代わりにやめるのに使う。 */
typedef struct TuiLook {
    int fg, bg, attr;
    unsigned on;
} TuiLook;

/* 以下のstyleは、TuiStyle_Nameの結果。 */
const char *TuiStyle_Name(Win *w, const char *part); /* partは".Heading"など。数回呼ぶまで有効 */
int TuiStyle_Check(Tcl_Interp *interp, Win *w); /* -styleに合う配置があるか */
Tcl_Obj *TuiStyle_Find(const char *style, const char *option, unsigned state, int flags, unsigned *on);
int TuiStyle_Color(const char *style, const char *option, unsigned state, int flags, unsigned *on);
int TuiStyle_Contrast(int bg); /* bgの上で読める文字の色 */
/* fgとbgは、ウィジェットのオプションで決まっている色。なければ-1。 */
TuiLook TuiStyle_Look(const char *style, unsigned state, int fg, int bg);
/* reliefとbdも、決まっていなければ-1。枠が無いときはRELIEF_FLATを返す。 */
int TuiStyle_Relief(const char *style, unsigned state, int dflt, int relief, int bd);
const char *TuiStyle_String(const char *style, const char *option, unsigned state); /* 無ければ空文字列 */
int TuiStyle_Has(const char *style, const char *element); /* 配置に部品があるか */
int TuiStyle_Empty(const char *style); /* 配置が空(null)か */
void TuiStyle_Init(void);
void TuiStyle_FreeAll(App *app);
Tcl_ObjCmdProc TuiStyle_Cmd;
Tcl_ObjCmdProc TuiAttach_Cmd;

/* ---------------------------------------------------------- ウィジェット */

struct Ev;

typedef struct WidgetClass {
    const char *cmdName; /* 作成コマンド名 */
    const char *className; /* Tkのクラス名(バインドタグ) */
    const OptSpec *specs;
    size_t recSize;
    int kind; /* 同じ実装を共有するクラスの区別用 */
    void (*init)(Win *w);
    int (*configured)(Tcl_Interp *interp, Win *w); /* 失敗時は値が巻き戻される */
    void (*measure)(Win *w); /* ownW / ownH を更新する */
    void (*display)(Win *w, Draw *d);
    int (*command)(Tcl_Interp *interp, Win *w, int objc, Tcl_Obj *const objv[]);
    void (*destroy)(Win *w);
    void (*focused)(Win *w, int in);
    void (*scrolled)(Win *w); /* 表示範囲を通知する。tuitk_scroll.c参照 */
    void (*release)(Win *w); /* recの解放直前。スクリプトは実行できない */
    void (*event)(Win *w, struct Ev *ev); /* バインディングより先に呼ばれる */
} WidgetClass;

extern const WidgetClass tuiFrameClasses[];
extern const WidgetClass tuiButtonClasses[];
extern const WidgetClass tuiEntryClasses[];
extern const WidgetClass tuiListboxClasses[];
extern const WidgetClass tuiScrollbarClasses[];
extern const WidgetClass tuiMenuClasses[];
extern const WidgetClass tuiTextClasses[];
extern const WidgetClass tuiNotebookClasses[];
extern const WidgetClass tuiTreeviewClasses[];
extern const WidgetClass tuiScaleClasses[];
extern const WidgetClass tuiProgressClasses[];
extern const WidgetClass tuiPanedClasses[];
extern const WidgetClass tuiCanvasClasses[];

/* ---------------------------------------------------- ジオメトリ管理情報 */

typedef enum Manager { MGR_NONE, MGR_PACK, MGR_GRID, MGR_PLACE, MGR_WM, MGR_CONTAINER } Manager;

#define STICK_N 1
#define STICK_E 2
#define STICK_S 4
#define STICK_W 8

typedef struct GeomInfo {
    int ipadx, ipady, padL, padR, padT, padB; /* pack, grid */
    int side, anchor, expand, fillx, filly; /* pack (anchorはplaceも使う) */
    int row, col, rowspan, colspan, sticky; /* grid */
    int x, y, width, height, hasW, hasH, hasRelW, hasRelH, outside; /* place */
    double relx, rely, relw, relh;
} GeomInfo;

/* 子の配置を自分で決めるウィジェット(ノートブックなど)。initでWin.containerに設定する。 */
typedef struct Container {
    const char *name; /* winfo managerの値 */
    void (*request)(Win *m, int *w, int *h); /* 要求サイズ */
    void (*arrange)(Win *m); /* TuiGeom_SetSlaveで子を置く */
    void (*lost)(Win *m, Win *slave); /* 子が破棄された、または他の管理に移った */
    void (*clip)(Win *m, int r[4]); /* 子を表示する範囲(mの中の左・上・右・下)。無ければNULL */
} Container;

typedef struct Track {
    int minsize, weight, pad;
    char *uniform;
} Track;

/* -------------------------------------------------------- ウィンドウ本体 */

#define WF_MAPPED 0x001
#define WF_DEAD 0x002
#define WF_NOPROP 0x004 /* propagate 0 */
#define WF_CONFIGURED 0x008 /* <Configure>の配送待ち */
#define WF_MAPCHANGE 0x010 /* <Map>/<Unmap>の配送待ち */
#define WF_TOPLEVEL 0x020
#define WF_MEASURED 0x040
#define WF_SCROLL 0x080 /* -[xy]scrollcommandの実行待ち */
#define WF_SCROLLNOW 0x100 /* 今回の更新で実行する分 */

typedef struct Top { /* トップレベル固有の情報 */
    Win *next; /* 重なり順。先頭が最背面 */
    Win *focus;
    char *title;
    char *iconName;
    int withdrawn, override, resizableW, resizableH;
    int userW, userH; /* 0なら要求サイズに従う */
    int hasPos, posX, posY, fromRight, fromBottom;
    int minW, minH, maxW, maxH; /* 0なら制限なし */
    Tcl_HashTable protocols; /* 名前 -> Tcl_Obj* */
    Win *transient;
    Win *bar; /* メニューバー。内容の領域のすぐ上の1行を占める */
    int iconic, zoomed, fullscreen; /* 最小化、最大化、全画面。withdrawnが優先する */
    int serial; /* 作った順。タスクバーの並び */
} Top;

struct Win {
    App *app;
    char *path;
    const char *name; /* path内の最後の要素 */
    char *className;
    const WidgetClass *wc;
    void *rec;
    Tcl_Obj **opts;
    Tcl_Command cmd;
    Tcl_Obj *bindtags; /* NULLなら既定 */
    unsigned flags, state;

    Win *parent, *firstChild, *lastChild, *next, *prev; /* 重なり順(先頭が最背面) */
    int x, y, w, h; /* 親の左上からの位置と大きさ */
    int ownW, ownH; /* ウィジェット自身の要求サイズ */
    int reqW, reqH; /* 子の配置を加味した要求サイズ */
    int inL, inT, inR, inB; /* 枠線等の内側余白 */
    int minReqW; /* 子を持っていても確保する幅(labelframeの見出し用) */

    Manager mgr;
    GeomInfo *gi;
    Win *master, *firstSlave, *nextSlave;
    const Container *container;
    Track *cols, *rows;
    int nCols, nRows, gridAnchor;

    Top *top;
};

struct App {
    Tcl_Interp *interp;
    Win *root;
    Tcl_HashTable windows; /* path -> Win* */
    Tcl_HashTable bindings; /* tag -> Binding* */
    Tcl_HashTable virtuals; /* <<名前>> -> Tcl_Obj*(物理イベントのリスト) */
    Win *firstTop;
    Win *activeTop;
    Win *focus;
    int unfocused; /* 端末そのものがフォーカスを失っている。この間focusはNULL */
    char attachNote[96]; /* tuitk::attachの知らせ(つないでいる、自動生成したパスワード)。空なら出さない */
    Win *grab;
    int grabGlobal;
    Win *pressWin; /* ボタンを押したウィンドウ(離すまで入力を独占) */
    Win *pointerWin;
    Win *dragTop;
    int taskbar; /* TASKBAR_AUTO、TASKBAR_ON、TASKBAR_OFF */
    int topSerial;
    Tcl_Time titleClick; /* 題名の行のダブルクリックを見分ける */
    Win *titleClickWin;
    int dragX, dragY; /* つかんだ位置。大きさを変えているときは、枠からのずれ */
    int dragSize; /* 大きさを変えている向き(1:幅、2:高さ)。0なら移動中 */
    int ptrX, ptrY;
    unsigned buttons;
    int clickCount, clickX, clickY, clickButton;
    Tcl_Time clickTime;
    int layoutDirty, drawDirty, scrollDirty, styleDirty, idlePending;
    char *appName;
    struct OptDb *optDb; /* optionコマンドの内容。空ならNULL */
};

App *TuiApp_Get(Tcl_Interp *interp);
App *TuiApp_Current(void);
void TuiApp_Relayout(App *app);
void TuiApp_Redraw(App *app);
int TuiApp_Screen(App *app, Tcl_Interp *interp); /* 画面の使用を始める */

Win *TuiWin_Find(App *app, const char *path);
Win *TuiWin_FromObj(Tcl_Interp *interp, App *app, Tcl_Obj *obj); /* 無ければエラー設定 */
void TuiWin_Destroy(Win *w);
Win *TuiWin_Top(Win *w);
int TuiWin_Viewable(Win *w);
int TuiWin_Contains(Win *anc, Win *w); /* ancがw自身または祖先なら真 */
void TuiWin_RootPos(Win *w, int *x, int *y);
/* onButtonには、題名の行のボタン(WIN_CLOSE、WIN_ZOOM、WIN_ICONIFY)か0が入る。 */
Win *TuiWin_At(App *app, int x, int y, int *onTitle, int *onButton);

enum { WIN_CLOSE = 1, WIN_ZOOM, WIN_ICONIFY };

/* 題名の行の右端に並べるボタン("[_][^][x]"など)。枠の左端からの開始位置を*startに入れる */
const char *TuiWin_Buttons(Win *w, int *start);
void TuiWin_Restack(Win *w, Win *ref, int above);
int TuiWin_HasDecoration(Win *w);
Win *TuiWin_Create(Tcl_Interp *interp, App *app, const char *path, const WidgetClass *wc, int objc,
                   Tcl_Obj *const objv[]);
void TuiMenu_SyncBars(App *app); /* トップレベルの-menuに合わせて作り直す */

/* 変数リンク: -textvariable / -variable */
typedef struct VarLink {
    Win *w;
    char *name;
    void (*changed)(Win *w, const char *value); /* 変数が消えたときはvalue==NULL */
    const char *error; /* changedが設定すると、代入がエラーになる */
} VarLink;

void TuiVar_Link(VarLink *vl, Win *w, const char *name, void (*changed)(Win *, const char *));
void TuiVar_Unlink(VarLink *vl);
int TuiVar_Set(VarLink *vl, const char *value);

/* ------------------------------------------------------------ レイアウト */

void TuiPack_Request(Win *m, int *w, int *h);
void TuiPack_Arrange(Win *m);
void TuiGrid_Request(Win *m, int *w, int *h);
void TuiGrid_Arrange(Win *m);
void TuiPlace_Arrange(Win *m);
void TuiGrid_FreeMaster(Win *m);
int TuiGeom_Manage(Tcl_Interp *interp, Win *w, Win *master, Manager mgr);
void TuiGeom_Forget(Win *w);
void TuiGeom_SetSlave(Win *s, int x, int y, int w, int h); /* x,yはmaster基準 */
int TuiGeom_CheckMaster(Tcl_Interp *interp, Win *w, Win *master);
void TuiGeom_InsertSlave(Win *w, Win *master, Win *ref, int after);
int TuiGeom_HasSlaves(Win *m, Manager mgr);
void TuiGeom_Measure(Win *w);
void TuiGeom_MeasureAll(App *app);
void TuiGeom_Update(App *app);
void TuiGeom_PadObj(Tcl_Obj *list, const char *name, int a, int b);
Tcl_ObjCmdProc TuiPack_Cmd, TuiGrid_Cmd, TuiPlace_Cmd;

/* ------------------------------------------------------------ スクロール */

void TuiScroll_Changed(Win *w); /* 表示範囲が変わったことを伝える */
void TuiScroll_Flush(App *app);
void TuiScroll_Report(Win *w, const char *cmd, int from, int visible, int total, double last[2]);
Tcl_Obj *TuiScroll_Fractions(int from, int visible, int total);
int TuiScroll_Parse(Tcl_Interp *interp, int objc, Tcl_Obj *const objv[], int from, int visible, int total, int *out);

/* -------------------------------------------------------------- イベント */

typedef enum EvType {
    EV_NONE,
    EV_KEY,
    EV_KEYREL,
    EV_BUTTON,
    EV_BUTTONREL,
    EV_MOTION,
    EV_ENTER,
    EV_LEAVE,
    EV_FOCUSIN,
    EV_FOCUSOUT,
    EV_CONFIGURE,
    EV_MAP,
    EV_UNMAP,
    EV_DESTROY,
    EV_EXPOSE,
    EV_VISIBILITY,
    EV_WHEEL,
    EV_ACTIVATE,
    EV_DEACTIVATE,
    EV_VIRTUAL
} EvType;

typedef struct Ev {
    EvType type;
    char name[32]; /* KEY: keysym、VIRTUAL: <<>>の中身 */
    unsigned int ch, state;
    int button, count, delta;
    int rootX, rootY;
    const char *data; /* VIRTUAL: %d */
    Win *exact; /* event generateが、canvasの座標で位置を指定した場合だけ、そのcanvas */
    int exactX, exactY;
} Ev;

/* canvasの中だけは、座標の単位が違う。canvasでなければ、Unitは1、Pointは0を返す。 */
void TuiWin_Unit(const Win *w, int *cw, int *ch); /* 中の座標で、1セルが何ピクセルか */
void TuiWin_Point(const Win *w, const Ev *ev, int *x, int *y); /* イベントの位置 */
void TuiWin_SetPoint(Win *w, Ev *ev, int x, int y); /* ウィンドウ内の位置を設定する */
Tcl_ObjCmdProc TuiCanvasCell_Cmd;

void TuiBind_Dispatch(Win *w, Ev *ev); /* bindtagsに沿って実行 */
void TuiBind_Fire(Win *w, struct Ev *ev, Tcl_Obj *tags); /* 指定したタグの束縛だけを実行 */
void TuiBind_DeleteTag(App *app, const char *tag);
/* textやtreeviewの「タグ」への束縛。 */
int TuiBind_PartCmd(Tcl_Interp *interp, Win *w, const char *tag, int objc, Tcl_Obj *const objv[]);
void TuiBind_FireParts(Win *w, struct Ev *ev, Tcl_Obj *tags, Tcl_Obj *except); /* exceptはNULL可 */
void TuiBind_DeletePart(Win *w, const char *tag);
void TuiBind_DeleteParts(Win *w);
int TuiBind_EventType(Tcl_Interp *interp, const char *sequence, EvType *type);
void TuiBind_FreeAll(App *app);
const char *TuiKeysym_FromChar(unsigned int cp, char *buf); /* bufは16バイト以上 */
unsigned int TuiKeysym_ToChar(const char *sym);
Tcl_ObjCmdProc TuiBind_Cmd, TuiBindtags_Cmd, TuiEvent_Cmd;

void TuiEvent_Simple(Win *w, EvType type);
void TuiEvent_Virtual(Win *w, const char *name);
void TuiEvent_Input(App *app, const TuiInput *in);
void TuiEvent_Key(App *app, Win *w, const char *keysym, unsigned int ch, unsigned int mods, int release);
void TuiFocus_Set(App *app, Win *w);
void TuiFocus_Activate(App *app, Win *top); /* topがNULLなら最前面を選ぶ */
void TuiFocus_Forget(App *app, Win *w);
void TuiFocus_App(App *app, int has);       /* 端末そのもののフォーカスを得た、失った */
void TuiWm_Close(Win *top); /* WM_DELETE_WINDOW */
void TuiWm_Show(Win *top); /* 元に戻して手前に出し、フォーカスを移す */
void TuiWm_Iconify(Win *top);
void TuiWm_ToggleZoom(Win *top);

/* tuitk_taskbar.c */
enum { TASKBAR_AUTO, TASKBAR_ON, TASKBAR_OFF };

int TuiTaskbar_Listed(Win *top); /* タスクバーに並べる窓か */
int TuiTaskbar_Shown(App *app);
void TuiTaskbar_Draw(App *app, int sw, int sh);
void TuiTaskbar_Click(App *app, int x);
void TuiTaskbar_Init(App *app);
Tcl_ObjCmdProc TuiTaskbar_Cmd;
Tcl_ObjCmdProc TuiFocus_Cmd, TuiGrab_Cmd, TuiWm_Cmd, TuiWinfo_Cmd, TuiTk_Cmd, TuiTkwait_Cmd, TuiRaise_Cmd, TuiLower_Cmd,
    TuiBell_Cmd, TuiDestroy_Cmd;

extern const char *const tuiLibraryScript[]; /* NULL終端の行配列 */

#endif
