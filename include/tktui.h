/*
 * tktui.h -- Tk互換のコマンド体系を端末上で提供するライブラリの公開API
 *
 * 使い方はTkと同じで、Tcl_Init()の後にTktui_Init()を呼ぶと、そのインタプリタに
 * button / pack / bind / wm などのコマンドが登録される。
 */
#ifndef TKTUI_H
#define TKTUI_H

#include <tcl.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TKTUI_VERSION "0.1.0"

/* 互換対象とするTkのバージョン。package provide Tk と tk_version に使う。 */
#define TKTUI_TK_VERSION     "8.6"
#define TKTUI_TK_PATCH_LEVEL "8.6.0"

#if defined(_WIN32) && defined(TKTUI_BUILD_SHARED)
#  define TKTUI_API __declspec(dllexport)
#elif defined(__GNUC__) && defined(TKTUI_BUILD_SHARED)
#  define TKTUI_API __attribute__((visibility("default")))
#else
#  define TKTUI_API
#endif

/* Tk_Init()に相当する。同時に存在できるのはプロセス内で1インタプリタのみ。 */
TKTUI_API int Tktui_Init(Tcl_Interp *interp);

/*
 * 端末の画面を開く。通常は最初の描画時に自動で行われるため、呼ぶ必要はない。
 * 端末が使えないことを先に検出したいときに使い、失敗時はinterpに理由を残す。
 */
TKTUI_API int Tktui_OpenScreen(Tcl_Interp *interp);

/* 端末の画面を使っている間は真。 */
TKTUI_API int Tktui_ScreenIsOpen(void);

/* Tk_MainLoop()に相当する。"."が破棄されるまでイベントを処理する。 */
TKTUI_API void Tktui_MainLoop(void);

/* Tk_GetNumMainWindows()に相当する。 */
TKTUI_API int Tktui_GetNumMainWindows(void);

/*
 * 描画バックエンドを名前で選ぶ("ansi" / "console" / "headless"、ビルド時に加えれば"curses")。画面の使用を始める前に呼ぶこと。
 * 未指定なら環境変数TKTUI_BACKEND、それも無ければPOSIXでは"ansi"、Windowsでは"console"。未知の名前や、
 * 既に画面を使い始めている場合はTCL_ERRORを返す。
 */
TKTUI_API int Tktui_SetBackend(const char *name);

/* 端末を元の状態に戻す。通常は自動で呼ばれる。複数回呼んでもよい。 */
TKTUI_API void Tktui_Shutdown(void);

#ifdef __cplusplus
}
#endif
#endif
