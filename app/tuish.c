/*
 * tuish.c -- wishに相当するシェル。  使い方: tuish script.tcl ?arg ...?
 *
 * スクリプトは、OSの文字コードに関わらずUTF-8として読む(Tcl 9のtclshと同じ)。
 * 標準入力は画面の操作に使うため、wishのような対話モードは持たない。
 */
#include <stdio.h>
#include <string.h>
#include "tktui.h"

int main(int argc, char **argv)
{
    Tcl_Interp *interp;
    Tcl_Obj *args, *path;
    int i, code;

    if (argc < 2) {
        fprintf(stderr, "usage: %s script.tcl ?arg ...?\n", argv[0]);
        return 2;
    }
    Tcl_FindExecutable(argv[0]);
    interp = Tcl_CreateInterp();
    if (Tcl_Init(interp) != TCL_OK) {
        fprintf(stderr, "%s\n", Tcl_GetStringResult(interp));
        return 1;
    }
    args = Tcl_NewListObj(0, NULL);
    for (i = 2; i < argc; i++) {
        Tcl_DString ds;
        Tcl_ExternalToUtfDString(NULL, argv[i], -1, &ds);
        Tcl_ListObjAppendElement(NULL, args, Tcl_NewStringObj(Tcl_DStringValue(&ds), -1));
        Tcl_DStringFree(&ds);
    }
    Tcl_SetVar(interp, "argv0", argv[1], TCL_GLOBAL_ONLY);
    Tcl_SetVar2Ex(interp, "argv", NULL, args, TCL_GLOBAL_ONLY);
    Tcl_SetVar2Ex(interp, "argc", NULL, Tcl_NewIntObj(argc - 2), TCL_GLOBAL_ONLY);
    Tcl_SetVar(interp, "tcl_interactive", "0", TCL_GLOBAL_ONLY);

    if (Tktui_Init(interp) != TCL_OK) {
        fprintf(stderr, "%s\n", Tcl_GetStringResult(interp));
        return 1;
    }
    {
        Tcl_DString ds;
        Tcl_ExternalToUtfDString(NULL, argv[1], -1, &ds);
        path = Tcl_NewStringObj(Tcl_DStringValue(&ds), -1);
        Tcl_DStringFree(&ds);
    }
    Tcl_IncrRefCount(path);
    code = Tcl_FSEvalFileEx(interp, path, "utf-8");
    Tcl_DecrRefCount(path);
    if (code != TCL_OK) {
        const char *info = Tcl_GetVar(interp, "errorInfo", TCL_GLOBAL_ONLY);
        Tktui_Shutdown();   /* 画面を戻してからでないと、メッセージが消えてしまう */
        fprintf(stderr, "%s\n", info ? info : Tcl_GetStringResult(interp));
        Tcl_Exit(1);
    }
    if (Tktui_GetNumMainWindows() > 0 && Tktui_OpenScreen(interp) != TCL_OK) {
        fprintf(stderr, "%s\n", Tcl_GetStringResult(interp));
        Tcl_Exit(1);
    }
    Tktui_MainLoop();
    Tcl_DeleteInterp(interp);
    Tcl_Exit(0);
    return 0;
}
