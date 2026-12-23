# Window management. The first window (.) is an ordinary window too, so you can try maximizing,
# minimizing and the taskbar.
# Run: build/make/tuish example/windows.tcl   (Ctrl-q quits)
#
# Things to try:
#   - Drag the title bar to move a window; drag the right or bottom edge to resize it
#   - In the title bar, [_] minimizes, [^] maximizes ([v] restores) and [x] closes. Double-clicking the title maximizes
#   - Click the taskbar on the bottom line to switch windows. F6 and Shift+F6 also move between them
#   - Change the initial state with environment variables: TUITK_ROOT=zoomed, TUITK_ROOT=fullscreen, TUITK_TASKBAR=on|off

wm title . "Windows"
bind . <Control-q> {destroy .}

set count 0
set taskbar [tuitk::taskbar]

# List the state of each window and refresh it periodically.
proc refresh {} {
    .list delete 0 end
    foreach item [tuitk::taskbar items] {
        lassign $item w state
        .list insert end [format "%-10s %-8s %s" $w $state [wm geometry $w]]
    }
    after 300 refresh
}

proc newWindow {} {
    set w .w[incr ::count]
    toplevel $w
    wm title $w "Window $::count"
    # Open from the top right, shifting a little each time
    wm geometry $w -[expr {3 * ($::count % 8)}]+[expr {$::count % 8}]
    label $w.l -text "This is $w"
    frame $w.b
    button $w.b.z -text Maximize -command [list wm state $w zoomed]
    button $w.b.n -text Restore -command [list wm state $w normal]
    button $w.b.i -text Minimize -command [list wm iconify $w]
    button $w.b.c -text Close -command [list destroy $w]
    pack $w.b.z $w.b.n $w.b.i $w.b.c -side left -padx 1
    pack $w.l -pady 1
    pack $w.b -padx 1 -pady 1
}

proc fixedWindow {} {
    set w .fixed
    if {[winfo exists $w]} {wm deiconify $w; return}
    toplevel $w
    wm title $w "Fixed size"
    wm resizable $w 0 0
    label $w.l -text "A window with wm resizable 0 0\nhas no maximize button"
    pack $w.l -padx 2 -pady 1
}

proc dialog {} {
    tk_messageBox -parent . -title Dialog -message "A dialog (wm transient) stays off\nthe taskbar and has only a close button"
}

proc fullscreen {} {
    wm attributes . -fullscreen [expr {![wm attributes . -fullscreen]}]
}

label .help -text "Try the title bar buttons, the taskbar and F6" -anchor w
frame .b
button .b.new -text "New window" -command newWindow
button .b.fixed -text "Fixed-size window" -command fixedWindow
button .b.dialog -text Dialog -command dialog
frame .s
button .s.zoom -text Maximize -command {wm state . zoomed}
button .s.normal -text Restore -command {wm state . normal}
button .s.icon -text Minimize -command {wm iconify .}
button .s.full -text "Toggle fullscreen" -command fullscreen
labelframe .t -text Taskbar
foreach mode {auto on off} {
    radiobutton .t.$mode -text $mode -value $mode -variable taskbar -command {tuitk::taskbar $taskbar}
    pack .t.$mode -side left -padx 1
}
listbox .list -height 5 -width 44
label .quit -text "Ctrl-q quits" -anchor w

pack .help -fill x -padx 1
pack .b.new .b.fixed .b.dialog -side left -padx 1
pack .s.zoom .s.normal .s.icon .s.full -side left -padx 1
pack .b .s -anchor w -padx 1 -pady 1
pack .t -fill x -padx 1
pack .list -fill both -expand 1 -padx 1 -pady 1
pack .quit -fill x -padx 1

newWindow
refresh
