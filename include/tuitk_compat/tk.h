/*
 * tk.h -- 既存のTk利用コードを無改造でtuitkへ差し替えるための互換ヘッダ
 *
 * このディレクトリを本物のtk.hより先にインクルードパスへ置くと、Tk_Init()等が
 * Tuitk_*へ置き換わる。シンボルではなくマクロにしているのは、本物のlibtkが
 * 同じプロセスに読み込まれても衝突させないため。
 */
#ifndef TUITK_COMPAT_TK_H
#define TUITK_COMPAT_TK_H

#include "../tuitk.h"

#define TK_VERSION     TUITK_TK_VERSION
#define TK_PATCH_LEVEL TUITK_TK_PATCH_LEVEL

#define Tk_Init               Tuitk_Init
#define Tk_MainLoop           Tuitk_MainLoop
#define Tk_GetNumMainWindows  Tuitk_GetNumMainWindows

#endif
