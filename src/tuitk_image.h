/* tuitk_image.h -- 画像の内部表現と、ファイル形式の読み書き(tuitk_image.cとtuitk_imgfile.cだけで使う) */
#ifndef TUITK_IMAGE_H
#define TUITK_IMAGE_H

#include "tuitk_int.h"

/* 1画素4バイト(R, G, B, 不透明度)。 */
typedef struct Pixels {
    unsigned char *p;
    int w, h;
} Pixels;

#define TUI_MAX_PIXELS (1 << 26)       /* 1枚の上限。壊れたファイルや巨大な指定への備え */
int TuiPixels_Valid(double w, double h);

/* formatは"png"や"gif -index 2"。空なら内容から判別する。形式が合わなければTCL_CONTINUE。 */
int TuiImgFile_Decode(Tcl_Interp *interp, const unsigned char *s, int n, const char *format, Pixels *out);
/* 結果は新しいバイト列のオブジェクト。formatは"png"か"ppm"。 */
Tcl_Obj *TuiImgFile_Encode(Tcl_Interp *interp, const Pixels *px, const char *format);
int TuiImgFile_Xbm(const char *s, int *w, int *h, unsigned char **bits);  /* bitsは1画素1バイト */
int TuiImgFile_ReadXbm(Tcl_Interp *interp, const char *path, int *w, int *h, unsigned char **bits);  /* 成功で1 */

#endif
