/*
 * tuish.c -- wishに相当するシェル。  使い方: tuish ?option ...? ?script.tcl ?arg ...??
 *                                           tuish --attach ?名前?
 *
 * スクリプトは、OSの文字コードに関わらずUTF-8として読む(Tcl 9のtclshと同じ)。
 * 標準入力は画面の操作に使うため、対話は画面の中のコンソールで行う。スクリプトを渡さなければ、
 * wishと同じく空の窓とコンソールを開く。--consoleを付けると、F12でコンソールを開け閉めできる。
 * --allow-attach(か環境変数TUITK_ATTACH)を付けると、同じユーザーが別の端末から --attach でつなげる。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tuitk.h"

static const char usage[] =
    "usage: %s ?option ...? ?script.tcl ?arg ...??\n"
    "\n"
    "Runs a Tcl/Tk script in the terminal. Without a script, opens an empty window and a console.\n"
    "\n"
    "       %s --attach ?name?\n"
    "\n"
    "options:\n"
    "  --console             F12 opens and closes a console to run Tcl commands in the running script\n"
    "  --allow-attach[=name] let you attach to the running script from another terminal (also TUITK_ATTACH)\n"
    "  --attach ?name?       attach to a running program and run commands in it\n"
    "  --help                show this message\n"
    "\n"
    "Attach needs TUITK_ATTACH_PASSWORD or TUITK_ATTACH_PASSWORD_FILE, or TUITK_ATTACH_AUTH=generate|none.\n";

static Tcl_Obj *External(const char *s)
{
    Tcl_DString ds;
    Tcl_Obj *o;
    Tcl_ExternalToUtfDString(NULL, s, -1, &ds);
    o = Tcl_NewStringObj(Tcl_DStringValue(&ds), -1);
    Tcl_DStringFree(&ds);
    return o;
}

int main(int argc, char **argv)
{
    Tcl_Interp *interp;
    Tcl_Obj *args, *path = NULL;
    int i, code, first = 1, console = 0, attach = 0;
    const char *allow = getenv("TUITK_ATTACH");

    for (; first < argc && strncmp(argv[first], "--", 2) == 0; first++) {
        if (strcmp(argv[first], "--") == 0) {
            first++;
            break;
        } else if (strcmp(argv[first], "--console") == 0) {
            console = 1;
        } else if (strcmp(argv[first], "--allow-attach") == 0) {
            allow = "on";
        } else if (strncmp(argv[first], "--allow-attach=", 15) == 0) {
            allow = argv[first] + 15;
        } else if (strcmp(argv[first], "--attach") == 0) {
            attach = 1;
            first++;
            break;
        } else if (strcmp(argv[first], "--help") == 0) {
            printf(usage, argv[0], argv[0]);
            return 0;
        } else {
            fprintf(stderr, "%s: unknown option %s\n", argv[0], argv[first]);
            fprintf(stderr, usage, argv[0], argv[0]);
            return 2;
        }
    }
    Tcl_FindExecutable(argv[0]);
    interp = Tcl_CreateInterp();
    if (Tcl_Init(interp) != TCL_OK) {
        fprintf(stderr, "%s\n", Tcl_GetStringResult(interp));
        return 1;
    }
    args = Tcl_NewListObj(0, NULL);
    for (i = first + 1; i < argc; i++) {
        Tcl_ListObjAppendElement(NULL, args, External(argv[i]));
    }
    Tcl_SetVar2Ex(interp, "argv0", NULL, first < argc ? External(argv[first]) : External(argv[0]), TCL_GLOBAL_ONLY);
    Tcl_SetVar2Ex(interp, "argv", NULL, args, TCL_GLOBAL_ONLY);
    Tcl_SetVar2Ex(interp, "argc", NULL, Tcl_NewIntObj(first < argc ? argc - first - 1 : 0), TCL_GLOBAL_ONLY);
    Tcl_SetVar(interp, "tcl_interactive", first < argc ? "0" : "1", TCL_GLOBAL_ONLY);

    if (Tuitk_Init(interp) != TCL_OK) {
        fprintf(stderr, "%s\n", Tcl_GetStringResult(interp));
        return 1;
    }
    if (attach) {
        Tcl_Obj *cmd = Tcl_NewListObj(0, NULL);
        Tcl_ListObjAppendElement(NULL, cmd, Tcl_NewStringObj("::tuitk::attach::Client", -1));
        Tcl_ListObjAppendElement(NULL, cmd, first < argc ? External(argv[first]) : Tcl_NewObj());
        if (Tcl_EvalObjEx(interp, cmd, TCL_EVAL_GLOBAL) != TCL_OK) {
            fprintf(stderr, "%s: %s\n", argv[0], Tcl_GetStringResult(interp));
            return 1;
        }
        if (Tcl_GetIntFromObj(NULL, Tcl_GetObjResult(interp), &code) == TCL_OK && code >= 0) {
            Tcl_Exit(code);   /* 標準入力のコマンドを送り終えた */
        }
    } else if (allow && *allow) {
        Tcl_Obj *cmd = Tcl_NewListObj(0, NULL);
        Tcl_ListObjAppendElement(NULL, cmd, Tcl_NewStringObj("::tuitk::attach::FromEnv", -1));
        Tcl_ListObjAppendElement(NULL, cmd, External(allow));
        if (Tcl_EvalObjEx(interp, cmd, TCL_EVAL_GLOBAL) != TCL_OK) {
            fprintf(stderr, "%s: %s\n", argv[0], Tcl_GetStringResult(interp));
            return 1;
        }
    }
    if (console && Tcl_Eval(interp, "::tuitk::console::BindKey") != TCL_OK) {
        fprintf(stderr, "%s\n", Tcl_GetStringResult(interp));
        return 1;
    }
    if (attach) {
        code = TCL_OK;
    } else if (first < argc) {
        path = External(argv[first]);
        Tcl_IncrRefCount(path);
        code = Tcl_FSEvalFileEx(interp, path, "utf-8");
        Tcl_DecrRefCount(path);
    } else {
        code = Tcl_Eval(interp, "::tuitk::console::Interactive");
    }
    if (code != TCL_OK) {
        const char *info = Tcl_GetVar(interp, "errorInfo", TCL_GLOBAL_ONLY);
        Tuitk_Shutdown();   /* 画面を戻してからでないと、メッセージが消えてしまう */
        fprintf(stderr, "%s\n", info ? info : Tcl_GetStringResult(interp));
        Tcl_Exit(1);
    }
    if (Tuitk_GetNumMainWindows() > 0 && Tuitk_OpenScreen(interp) != TCL_OK) {
        fprintf(stderr, "%s\n", Tcl_GetStringResult(interp));
        Tcl_Exit(1);
    }
    Tuitk_MainLoop();
    Tcl_DeleteInterp(interp);
    Tcl_Exit(0);
    return 0;
}
