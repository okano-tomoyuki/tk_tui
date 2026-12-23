/*
 * vtout.h -- セルを、端末へ送る文字列(VTエスケープシーケンス)に変える
 *
 * OSにも端末にも触れない。組み立てた文字列はUTF-8で、送るのは呼び出し側が行う。
 */
#ifndef TUITK_VTOUT_H
#define TUITK_VTOUT_H

#include "backend.h"

#define VT_TRUECOLOR 0x1000000

/* colorsは端末の色数(VT_TRUECOLOR、256、16、8、0)。utf8が0なら、罫線などをASCIIで代用する。 */
void TuiVtOut_Init(int colors, int utf8);
void TuiVtOut_Free(void);

void TuiVtOut_Add(const char *s);
void TuiVtOut_Put(int x, int y, const TuiCell *c, int n);
void TuiVtOut_Flush(int cx, int cy);

/* 前回のTuiVtOut_Takeの後に組み立てた文字列。*nが0なら送るものは無い。 */
const char *TuiVtOut_Take(size_t *n);

/* OSC 52でクリップボードに書く並び(mallocした文字列、*lenはその長さ)。長すぎれば(1MB超)NULL。 */
char *TuiVtOut_Clipboard(const char *s, size_t n, size_t *len);

#endif
