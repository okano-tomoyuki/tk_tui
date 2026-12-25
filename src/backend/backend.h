/*
 * backend.h -- 描画・入力バックエンドの境界
 *
 * コアはこのインターフェースだけを通して端末に触れる。OSや端末に固有の型や定数を
 * ここより上へ漏らさないこと。
 */
#ifndef TUITK_BACKEND_H
#define TUITK_BACKEND_H

#include <stddef.h>

/* 色は0xRRGGBB。TUI_DEFAULT_COLORは端末の既定色。減色はバックエンドの責務。 */
#define TUI_DEFAULT_COLOR (-1)

#define TUI_BOLD 0x01
#define TUI_DIM 0x02
#define TUI_UNDERLINE 0x04
#define TUI_REVERSE 0x08
#define TUI_ITALIC 0x10

typedef struct TuiCell {
    unsigned int ch;     /* Unicodeコードポイント */
    unsigned int comb[2];/* chに重ねる結合文字(アクセントなど)。0なら無し */
    unsigned char width;  /* 1、2、または0(直前の全角文字の右半分) */
    unsigned char attr;
    int fg, bg;
} TuiCell;

/* 修飾キー。値はX11(=Tkの%s)に合わせてある。 */
#define TUI_SHIFT 0x0001
#define TUI_CONTROL 0x0004
#define TUI_ALT 0x0008
#define TUI_BUTTON_MASK(n) (0x80u << (n))

typedef enum TuiInputType {
    TUI_IN_KEY,
    TUI_IN_PRESS,
    TUI_IN_RELEASE,
    TUI_IN_MOTION,
    TUI_IN_WHEEL,
    TUI_IN_RESIZE,
    TUI_IN_PASTE,          /* 端末の貼り付け(bracketed paste)。textに中身が入る */
    TUI_IN_KEYUP,          /* キーを離した。中身はKEYと同じ。届けられる環境だけが送る */
    TUI_IN_FOCUS           /* 端末(や窓)がフォーカスを得た(buttonが1)、失った(0)。届けられる環境だけが送る */
} TuiInputType;

typedef struct TuiInput {
    TuiInputType type;
    unsigned int ch;       /* KEY・KEYUP: 入力文字。文字でないキーは0 */
    char keysym[16];       /* KEY・KEYUP: 文字でないキーのTk keysym名("Return"等) */
    unsigned int mods;
    int x, y;
    int button;            /* PRESS / RELEASE。FOCUSでは、得たら1、失ったら0 */
    int delta;             /* WHEEL: 上が+120、下が-120 */
    char *text;            /* PASTE: mallocしたUTF-8の文字列。受け取った側がfreeする */
} TuiInput;

typedef struct TuiBackend {
    const char *name;
    int watches_terminal; /* 真なら端末入力をイベントループで監視する */
    int (*start)(char *err, size_t errlen);              /* 成功で0 */
    void (*stop)(void);
    void (*size)(int *w, int *h);
    void (*put)(int x, int y, const TuiCell *cells, int n); /* 変化した範囲だけが渡る */
    void (*flush)(int cursor_x, int cursor_y);            /* cursor_x < 0 でカーソル非表示 */
    int (*poll)(TuiInput *in);                           /* ブロックしない。入力があれば1 */
    void (*beep)(void);
    /* OSのクリップボード。使えなければNULL。getはmallocしたUTF-8の文字列か、無ければNULLを返す */
    void (*set_clipboard)(const char *utf8, size_t n);
    char *(*get_clipboard)(void);
    /* 曖昧な幅の文字(罫線など)を、端末が何桁で表示するか(1か2)。startの後に1回だけ呼ぶ。NULLなら1 */
    int (*ambiguous)(void);
    /*
     * 端末の代わりに自分で入力を受け取るバックエンド(watches_terminalが偽)が、入力が届いたときに
     * 呼ぶ関数を受け取る。startより前に呼ばれる。NULLなら使わない。
     */
    void (*notify)(void (*ready)(void));
    /* 端末のタブや窓の題名を変える(UTF-8、制御文字は含まない)。できなければNULL。stopで元に戻す */
    void (*set_title)(const char *utf8);
    /*
     * 端末が画素で画像を描けるか(sixel)を調べ、描けるなら1を返す。1セルのピクセル数が分かれば*cell_w、
     * *cell_hに入れる(分からなければ0のまま)。startとambiguousの後に1回だけ呼ぶ。NULLならできない
     */
    int (*graphics)(int *cell_w, int *cell_h);
    /* セル(x, y)を左上として、sixelの並び(DCSからSTまで)を送る。flushの前に呼ぶ */
    void (*image)(int x, int y, const char *data, size_t n);
} TuiBackend;

extern const TuiBackend tuiAnsiBackend;       /* POSIXのみ */
extern const TuiBackend tuiConsoleBackend;    /* Windowsのみ */
extern const TuiBackend tuiHeadlessBackend;
extern const TuiBackend tuiWebBackend;        /* ブラウザ */

/* headlessの画面の大きさ。画面を閉じるまで有効。0なら環境変数TUITK_SIZEに従う */
void TuiHeadless_SetSize(int w, int h);

/* このOSで使えるバックエンドの一覧(NULL終端)。先頭が既定。src/platformで定義する。 */
extern const TuiBackend *const tuiBackends[];

#endif
