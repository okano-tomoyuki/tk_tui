# A tour of the supported widgets.  tuish example/widgets.tcl
# Also runs on real Tk: wish example/widgets.tcl
package require Tk

wm title . "tuitk widgets"

menu .menu
menu .menu.file -tearoff 0
.menu add cascade -label File -underline 0 -menu .menu.file
.menu.file add command -label Greet -command {.buttons.hello invoke}
.menu.file add command -label "Clear memo" -command {.body.memo.t delete 1.0 end}
.menu.file add command -label "Another window" -command {.buttons.top invoke}
.menu.file add separator
.menu.file add command -label Quit -accelerator Ctrl+C -command {destroy .}
menu .menu.view -tearoff 0
.menu add cascade -label View -menu .menu.view
set wrap word
foreach {mode label} {char "Wrap at characters" word "Wrap at words" none "No wrap"} {
    .menu.view add radiobutton -label $label -variable wrap -value $mode \
        -command {.body.memo.t configure -wrap $wrap}
}
. configure -menu .menu

label .title -text "tuitk widget tour" -bg navy -fg white -font {Helvetica 12 bold}
pack .title -fill x

frame .body
pack .body -fill both -expand 1 -padx 1 -pady 1

labelframe .body.in -text Input
grid .body.in -row 0 -column 0 -sticky nsew
label .body.in.l1 -text "Name"
entry .body.in.e1 -textvariable name -width 24
label .body.in.l2 -text "Password"
entry .body.in.e2 -show * -width 24
grid .body.in.l1 .body.in.e1 -sticky w -padx 1
grid .body.in.l2 .body.in.e2 -sticky w -padx 1
label .body.in.l3 -text "Volume" -anchor w
ttk::scale .body.in.s -to 100 -variable volume
label .body.in.l4 -text "Count"
spinbox .body.in.n -from 1 -to 99 -width 4 -textvariable count
ttk::progressbar .body.in.p -variable volume
grid .body.in.l3 .body.in.s -sticky we -padx 1
grid .body.in.l4 .body.in.n -sticky w -padx 1
grid .body.in.p -row 3 -column 1 -sticky e -padx 1
set volume 30

labelframe .body.sel -text Options
grid .body.sel -row 0 -column 1 -sticky nsew
ttk::checkbutton .body.sel.c -text "Notify me" -variable notify
set size M
foreach s {S M L} {ttk::radiobutton .body.sel.r$s -text "Size $s" -variable size -value $s}
pack .body.sel.c .body.sel.rS .body.sel.rM .body.sel.rL -anchor w -padx 1

labelframe .body.list -text Cities
grid .body.list -row 1 -column 0 -sticky nsew
listbox .body.list.l -height 5 -yscrollcommand {.body.list.s set}
scrollbar .body.list.s -command {.body.list.l yview}
foreach city {Amsterdam Berlin Cairo 東京 Lisbon Nairobi "New York" Paris "São Paulo" 서울 Sydney} {.body.list.l insert end $city}
set color Green
ttk::combobox .body.list.c -textvariable color -values {Red Green Blue Yellow} -state readonly -width 10
pack .body.list.c -side right -anchor n -padx 1
pack .body.list.s -side right -fill y
pack .body.list.l -fill both -expand 1

labelframe .body.memo -text Memo
grid .body.memo -row 1 -column 1 -sticky nsew
text .body.memo.t -width 20 -height 5 -undo 1 -wrap $wrap -yscrollcommand {.body.memo.s set}
scrollbar .body.memo.s -command {.body.memo.t yview}
pack .body.memo.s -side right -fill y
pack .body.memo.t -fill both -expand 1
.body.memo.t insert end "Text can have colors and underlines.\n" {} "Ctrl+Z" key " to undo"
.body.memo.t tag configure key -underline 1 -foreground blue

grid rowconfigure .body 1 -weight 1

grid columnconfigure .body 0 -weight 2
grid columnconfigure .body 1 -weight 1

ttk::separator .sep
pack .sep -fill x
label .status -anchor w -text "F10: menu  Tab: move  Space/Enter: activate  Ctrl+C: quit"
pack .status -fill x -side bottom

# Drag the title bar to move; drag the right or bottom edge or the grip at the bottom right to resize.
proc OpenTop {} {
    if {[winfo exists .top]} {raise .top; focus .top.ok; return}
    toplevel .top
    wm title .top "Another window"
    message .top.m -aspect 300 -text "Drag the title bar to move this window. Drag the right or bottom edge, or the grip at the bottom right, to resize it."
    frame .top.f
    text .top.f.t -width 30 -height 4 -yscrollcommand {.top.f.s set}
    scrollbar .top.f.s -command {.top.f.t yview}
    pack .top.f.s -side right -fill y
    pack .top.f.t -side left -fill both -expand 1
    button .top.ok -text Close -command {destroy .top}
    ttk::sizegrip .top.g
    grid .top.m - -sticky ew
    grid .top.f - -sticky nsew
    grid .top.ok .top.g
    grid configure .top.g -sticky se
    grid rowconfigure .top 1 -weight 1
    grid columnconfigure .top 0 -weight 1
    bind .top <Escape> {destroy .top}
    update idletasks
    wm minsize .top 20 [winfo reqheight .top]
    focus .top.ok
}

frame .buttons
pack .buttons -pady 1
button .buttons.hello -text Greet -command {
    tk_messageBox -title Greeting -message "Hello, $name!" -detail "Size: $size"
}
button .buttons.top -text "Another window" -command OpenTop
button .buttons.quit -text Quit -fg red -command {destroy .}
pack .buttons.hello .buttons.top .buttons.quit -side left -padx 1

bind . <Configure> {
    if {"%W" eq "."} {.status configure -text "Screen: %wx%h  F10: menu  Tab: move  Space/Enter: activate  Ctrl+C: quit"}
}
focus .body.in.e1
