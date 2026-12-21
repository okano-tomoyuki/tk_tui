# 対応ウィジェットの一覧。  tuish example/widgets.tcl
# 本物のTkでも動く: wish example/widgets.tcl
package require Tk

wm title . "tktui widgets"

menu .menu
menu .menu.file -tearoff 0
.menu add cascade -label ファイル -underline 0 -menu .menu.file
.menu.file add command -label 挨拶 -command {.buttons.hello invoke}
.menu.file add command -label メモを消す -command {.body.memo.t delete 1.0 end}
.menu.file add command -label 別の窓 -command {.buttons.top invoke}
.menu.file add separator
.menu.file add command -label 終了 -accelerator Ctrl+C -command {destroy .}
menu .menu.view -tearoff 0
.menu add cascade -label 表示 -menu .menu.view
set wrap char
foreach {mode label} {char 文字で折り返す word 単語で折り返す none 折り返さない} {
    .menu.view add radiobutton -label $label -variable wrap -value $mode \
        -command {.body.memo.t configure -wrap $wrap}
}
. configure -menu .menu

label .title -text "tktui ウィジェット一覧" -bg navy -fg white -font {Helvetica 12 bold}
pack .title -fill x

frame .body
pack .body -fill both -expand 1 -padx 1 -pady 1

labelframe .body.in -text 入力
grid .body.in -row 0 -column 0 -sticky nsew
label .body.in.l1 -text "名前"
entry .body.in.e1 -textvariable name -width 24
label .body.in.l2 -text "パスワード"
entry .body.in.e2 -show * -width 24
grid .body.in.l1 .body.in.e1 -sticky w -padx 1
grid .body.in.l2 .body.in.e2 -sticky w -padx 1
label .body.in.l3 -text "音量" -anchor w
ttk::scale .body.in.s -to 100 -variable volume
label .body.in.l4 -text "個数"
spinbox .body.in.n -from 1 -to 99 -width 4 -textvariable count
ttk::progressbar .body.in.p -variable volume
grid .body.in.l3 .body.in.s -sticky we -padx 1
grid .body.in.l4 .body.in.n -sticky w -padx 1
grid .body.in.p -row 3 -column 1 -sticky e -padx 1
set volume 30

labelframe .body.sel -text 選択
grid .body.sel -row 0 -column 1 -sticky nsew
ttk::checkbutton .body.sel.c -text "通知する" -variable notify
set size M
foreach s {S M L} {ttk::radiobutton .body.sel.r$s -text "サイズ $s" -variable size -value $s}
pack .body.sel.c .body.sel.rS .body.sel.rM .body.sel.rL -anchor w -padx 1

labelframe .body.list -text 一覧
grid .body.list -row 1 -column 0 -sticky nsew
listbox .body.list.l -height 5 -yscrollcommand {.body.list.s set}
scrollbar .body.list.s -command {.body.list.l yview}
foreach city {札幌 仙台 東京 横浜 名古屋 京都 大阪 神戸 広島 福岡 那覇} {.body.list.l insert end $city}
set color 緑
ttk::combobox .body.list.c -textvariable color -values {赤 緑 青 黄} -state readonly -width 10
pack .body.list.c -side right -anchor n -padx 1
pack .body.list.s -side right -fill y
pack .body.list.l -fill both -expand 1

labelframe .body.memo -text メモ
grid .body.memo -row 1 -column 1 -sticky nsew
text .body.memo.t -width 20 -height 5 -undo 1 -wrap $wrap -yscrollcommand {.body.memo.s set}
scrollbar .body.memo.s -command {.body.memo.t yview}
pack .body.memo.s -side right -fill y
pack .body.memo.t -fill both -expand 1
.body.memo.t insert end "色や下線を付けられます。\n" {} "Ctrl+Z" key " で取り消し"
.body.memo.t tag configure key -underline 1 -foreground blue

grid rowconfigure .body 1 -weight 1

grid columnconfigure .body 0 -weight 2
grid columnconfigure .body 1 -weight 1

ttk::separator .sep
pack .sep -fill x
label .status -anchor w -text "F10: メニュー  Tab: 移動  Space/Enter: 実行  Ctrl+C: 終了"
pack .status -fill x -side bottom

# 題名の行をドラッグすると動き、右・下の枠か右下のつまみをドラッグすると大きさが変わる。
proc OpenTop {} {
    if {[winfo exists .top]} {raise .top; focus .top.ok; return}
    toplevel .top
    wm title .top 別の窓
    message .top.m -aspect 300 -text "題名の行をドラッグすると動きます。右や下の枠、右下のつまみをドラッグすると大きさが変わります。"
    frame .top.f
    text .top.f.t -width 30 -height 4 -yscrollcommand {.top.f.s set}
    scrollbar .top.f.s -command {.top.f.t yview}
    pack .top.f.s -side right -fill y
    pack .top.f.t -side left -fill both -expand 1
    button .top.ok -text 閉じる -command {destroy .top}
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
button .buttons.hello -text 挨拶 -command {
    tk_messageBox -title 挨拶 -message "こんにちは、$name さん" -detail "サイズ: $size"
}
button .buttons.top -text 別の窓 -command OpenTop
button .buttons.quit -text 終了 -fg red -command {destroy .}
pack .buttons.hello .buttons.top .buttons.quit -side left -padx 1

bind . <Configure> {
    if {"%W" eq "."} {.status configure -text "画面: %wx%h  F10: メニュー  Tab: 移動  Space/Enter: 実行  Ctrl+C: 終了"}
}
focus .body.in.e1
