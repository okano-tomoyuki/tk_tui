# 窓の操作の例。最初の窓(.)も普通の窓で、最大化・最小化とタスクバーを試せる。
# 実行: build/make/tuish example/windows.tcl   (Ctrl-qで終了)
#
# 試せること:
#   - 題名の行のドラッグで移動、右端・下端の枠のドラッグで大きさの変更
#   - 題名の行の [_] 最小化、[^] 最大化([v]で元に戻す)、[x] 閉じる。題名のダブルクリックでも最大化
#   - 最下行のタスクバーのクリックで窓の切り替え。F6とShift+F6でも移れる
#   - 環境変数で最初の状態を変える: TKTUI_ROOT=zoomed、TKTUI_ROOT=fullscreen、TKTUI_TASKBAR=on|off

wm title . "窓の操作"
bind . <Control-q> {destroy .}

set count 0
set taskbar [tktui::taskbar]

# 窓の状態を一覧にして、定期的に更新する。
proc refresh {} {
    .list delete 0 end
    foreach item [tktui::taskbar items] {
        lassign $item w state
        .list insert end [format "%-10s %-8s %s" $w $state [wm geometry $w]]
    }
    after 300 refresh
}

proc newWindow {} {
    set w .w[incr ::count]
    toplevel $w
    wm title $w "窓 $::count"
    # 右上から、少しずつずらして開く
    wm geometry $w -[expr {3 * ($::count % 8)}]+[expr {$::count % 8}]
    label $w.l -text "これは $w です"
    frame $w.b
    button $w.b.z -text 最大化 -command [list wm state $w zoomed]
    button $w.b.n -text 元に戻す -command [list wm state $w normal]
    button $w.b.i -text 最小化 -command [list wm iconify $w]
    button $w.b.c -text 閉じる -command [list destroy $w]
    pack $w.b.z $w.b.n $w.b.i $w.b.c -side left -padx 1
    pack $w.l -pady 1
    pack $w.b -padx 1 -pady 1
}

proc fixedWindow {} {
    set w .fixed
    if {[winfo exists $w]} {wm deiconify $w; return}
    toplevel $w
    wm title $w "大きさ固定"
    wm resizable $w 0 0
    label $w.l -text "wm resizable 0 0 の窓\n最大化のボタンが無い"
    pack $w.l -padx 2 -pady 1
}

proc dialog {} {
    tk_messageBox -parent . -title ダイアログ -message "ダイアログ(wm transient)は\nタスクバーに並ばず、閉じるボタンだけ"
}

proc fullscreen {} {
    wm attributes . -fullscreen [expr {![wm attributes . -fullscreen]}]
}

label .help -text "題名の行のボタン、タスクバー、F6を試してください" -anchor w
frame .b
button .b.new -text 窓を開く -command newWindow
button .b.fixed -text 大きさ固定の窓 -command fixedWindow
button .b.dialog -text ダイアログ -command dialog
frame .s
button .s.zoom -text 最大化 -command {wm state . zoomed}
button .s.normal -text 元に戻す -command {wm state . normal}
button .s.icon -text 最小化 -command {wm iconify .}
button .s.full -text 全画面の切り替え -command fullscreen
labelframe .t -text タスクバー
foreach mode {auto on off} {
    radiobutton .t.$mode -text $mode -value $mode -variable taskbar -command {tktui::taskbar $taskbar}
    pack .t.$mode -side left -padx 1
}
listbox .list -height 5 -width 44
label .quit -text "Ctrl-qで終了" -anchor w

pack .help -fill x -padx 1
pack .b.new .b.fixed .b.dialog -side left -padx 1
pack .s.zoom .s.normal .s.icon .s.full -side left -padx 1
pack .b .s -anchor w -padx 1 -pady 1
pack .t -fill x -padx 1
pack .list -fill both -expand 1 -padx 1 -pady 1
pack .quit -fill x -padx 1

newWindow
refresh
