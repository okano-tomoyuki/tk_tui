/*
 * platform.h -- OS依存処理の境界
 *
 * platform_posix.c / platform_win32.c のどちらか一方だけをビルドする。
 * 他のソースに#ifdef _WIN32を書き足す前に、ここへ置けないか検討すること。
 */
#ifndef TUITK_PLATFORM_H
#define TUITK_PLATFORM_H

#include <stddef.h>

/* 標準入出力が端末なら真。 */
int TuiPlatform_IsTerminal(void);

/* 端末の桁数・行数。取得できなければ0を返す。 */
int TuiPlatform_TermSize(int *w, int *h);
/* POSIX: 端末の窓のピクセル数(TIOCGWINSZ)。端末が知らせていなければ0を返す。 */
int TuiPlatform_TermPixels(int *w, int *h);

/*
 * 端末から入力があるか画面サイズが変わったとき、Tclのイベントループからready()を呼ぶ。
 * バックエンドの起動前に呼ぶこと。
 */
int TuiPlatform_WatchInput(void (*ready)(void));
void TuiPlatform_UnwatchInput(void);

/* 推測されにくい乱数でbufを埋める。成功で1。 */
int TuiPlatform_Random(unsigned char *buf, size_t n);

/* ---- ここから下はPOSIXだけ(backend_ansi.cが使う) ---- */

/*
 * 端末を1文字ずつ読める状態にし、enterを送る。終わるときはleaveを送って元に戻す。
 * 異常終了や一時停止の前にも元に戻すので、leaveは閉じるまで有効な文字列であること。
 */
int TuiPlatform_OpenTerminal(const char *enter, const char *leave);   /* 成功で1 */
void TuiPlatform_CloseTerminal(void);

/* 1バイト読む。waitミリ秒まで待つ。読めたら1、無ければ0、端末が閉じられていれば-1。 */
int TuiPlatform_ReadTerminal(unsigned char *b, int wait);
void TuiPlatform_WriteTerminal(const char *s, size_t n);

/* 前回呼んだ後に、一時停止から戻っていれば1。画面は描き直しが要る。 */
int TuiPlatform_TerminalResumed(void);

/* 端末の文字コードがUTF-8とみなせれば1。 */
int TuiPlatform_IsUtf8(void);

#endif
