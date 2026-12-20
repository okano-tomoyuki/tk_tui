/* Cから直接使う最小の例。 Tk_Init()の代わりにTktui_Init()を呼ぶだけでよい。 */
#include <stdio.h>
#include "tktui.h"

static int HelloCmd(ClientData cd, Tcl_Interp *interp, int objc, Tcl_Obj *const objv[])
{
    (void)cd;
    (void)objc;
    (void)objv;
    return Tcl_Eval(interp, "tk_messageBox -message {Hello from C!}");
}

int main(int argc, char **argv)
{
    Tcl_Interp *interp;
    (void)argc;
    Tcl_FindExecutable(argv[0]);
    interp = Tcl_CreateInterp();
    if (Tcl_Init(interp) != TCL_OK || Tktui_Init(interp) != TCL_OK) {
        fprintf(stderr, "%s\n", Tcl_GetStringResult(interp));
        return 1;
    }
    Tcl_CreateObjCommand(interp, "hello", HelloCmd, NULL, NULL);
    if (Tcl_Eval(interp,
            "button .b -text {Click Me} -command hello\n"
            "button .q -text Quit -command {destroy .}\n"
            "pack .b .q -pady 1\n"
            "focus .b") != TCL_OK) {
        Tktui_Shutdown();
        fprintf(stderr, "%s\n", Tcl_GetStringResult(interp));
        return 1;
    }
    Tktui_MainLoop();
    Tcl_DeleteInterp(interp);
    return 0;
}
