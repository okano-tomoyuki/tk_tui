/*
 * tk.h -- 既存のTk利用コードを無改造でtktuiへ差し替えるための互換ヘッダ
 *
 * このディレクトリを本物のtk.hより先にインクルードパスへ置くと、Tk_Init()等が
 * Tktui_*へ置き換わる。シンボルではなくマクロにしているのは、本物のlibtkが
 * 同じプロセスに読み込まれても衝突させないため。
 */
#ifndef TKTUI_COMPAT_TK_H
#define TKTUI_COMPAT_TK_H

#include "../tktui.h"

#define TK_VERSION     TKTUI_TK_VERSION
#define TK_PATCH_LEVEL TKTUI_TK_PATCH_LEVEL

#define Tk_Init               Tktui_Init
#define Tk_MainLoop           Tktui_MainLoop
#define Tk_GetNumMainWindows  Tktui_GetNumMainWindows

#endif
