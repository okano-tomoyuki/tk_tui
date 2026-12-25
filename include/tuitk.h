/*
 * tuitk.h -- Tk互換のコマンド体系を端末上で提供するライブラリの公開API
 *
 * 使い方はTkと同じで、Tcl_Init()の後にTuitk_Init()を呼ぶと、そのインタプリタに
 * button / pack / bind / wm などのコマンドが登録される。
 */
#ifndef TUITK_H
#define TUITK_H

#include <tcl.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TUITK_VERSION "0.2.0"

/* 互換対象とするTkのバージョン。Tcl 8.6で動くとき、package provide Tk と tk_version に使う。
 * Tcl 9以降では、動いているTclと同じ版を名乗る(本物のTkと同じ)。 */
#define TUITK_TK_VERSION "8.6"
#define TUITK_TK_PATCH_LEVEL "8.6.0"

#if defined(_WIN32) && defined(TUITK_BUILD_SHARED)
#  define TUITK_API __declspec(dllexport)
#elif defined(__GNUC__) && defined(TUITK_BUILD_SHARED)
#  define TUITK_API __attribute__((visibility("default")))
#else
#  define TUITK_API
#endif

/* Tk_Init()に相当する。同時に存在できるのはプロセス内で1インタプリタのみ。 */
TUITK_API int Tuitk_Init(Tcl_Interp *interp);

/*
 * 端末の画面を開く。通常は最初の描画時に自動で行われるため、呼ぶ必要はない。
 * 端末が使えないことを先に検出したいときに使い、失敗時はinterpに理由を残す。
 */
TUITK_API int Tuitk_OpenScreen(Tcl_Interp *interp);

/* 端末の画面を使っている間は真。 */
TUITK_API int Tuitk_ScreenIsOpen(void);

/* Tk_MainLoop()に相当する。"."が破棄されるまでイベントを処理する。 */
TUITK_API void Tuitk_MainLoop(void);

/* Tk_GetNumMainWindows()に相当する。 */
TUITK_API int Tuitk_GetNumMainWindows(void);

/*
 * 描画バックエンドを名前で選ぶ("ansi" / "console" / "headless")。画面の使用を始める前に呼ぶこと。
 * 未指定なら環境変数TUITK_BACKEND、それも無ければPOSIXでは"ansi"、Windowsでは"console"。未知の名前や、
 * 既に画面を使い始めている場合はTCL_ERRORを返す。
 */
TUITK_API int Tuitk_SetBackend(const char *name);

/* 端末を元の状態に戻す。通常は自動で呼ばれる。複数回呼んでもよい。 */
TUITK_API void Tuitk_Shutdown(void);

#ifdef __cplusplus
}
#endif
#endif
