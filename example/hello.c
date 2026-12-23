/* The smallest example of using tuitk directly from C. Just call Tuitk_Init() instead of Tk_Init(). */
#include <stdio.h>
#include "tuitk.h"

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
    if (Tcl_Init(interp) != TCL_OK || Tuitk_Init(interp) != TCL_OK) {
        fprintf(stderr, "%s\n", Tcl_GetStringResult(interp));
        return 1;
    }
    Tcl_CreateObjCommand(interp, "hello", HelloCmd, NULL, NULL);
    if (Tcl_Eval(interp, "button .b -text {Click Me} -command hello\n"
                         "button .q -text Quit -command {destroy .}\n"
                         "pack .b .q -pady 1\n"
                         "focus .b") != TCL_OK) {
        Tuitk_Shutdown();
        fprintf(stderr, "%s\n", Tcl_GetStringResult(interp));
        return 1;
    }
    Tuitk_MainLoop();
    Tcl_DeleteInterp(interp);
    return 0;
}
