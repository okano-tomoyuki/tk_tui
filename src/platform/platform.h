/*
 * platform.h -- OS依存処理の境界
 *
 * platform_posix.c / platform_win32.c のどちらか一方だけをビルドする。
 * 他のソースに#ifdef _WIN32を書き足す前に、ここへ置けないか検討すること。
 */
#ifndef TKTUI_PLATFORM_H
#define TKTUI_PLATFORM_H

/* 標準入出力が端末なら真。 */
int TuiPlatform_IsTerminal(void);

/* 端末の桁数・行数。取得できなければ0を返す。 */
int TuiPlatform_TermSize(int *w, int *h);

/*
 * 端末から入力があるか画面サイズが変わったとき、Tclのイベントループからready()を呼ぶ。
 * cursesのシグナルハンドラより優先させるため、バックエンド起動前に呼ぶこと。
 */
int  TuiPlatform_WatchInput(void (*ready)(void));
void TuiPlatform_UnwatchInput(void);

#endif
