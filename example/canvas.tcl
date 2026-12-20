# canvasの例。左は時計、右は図形をマウスで動かす画面。
# 実行: build/make/tuish example/canvas.tcl   (Ctrl-qで終了)
#
# 座標はピクセルのまま書ける。canvasの中だけは、8x16ピクセルが1セルになる。

wm title . "canvas"
bind . <Control-q> {destroy .}

canvas .clock -width 200 -height 208
canvas .board -width 384 -height 208 -scrollregion {0 0 640 400} -bd 1 -relief solid \
    -xscrollcommand {.sx set} -yscrollcommand {.sy set}
scrollbar .sx -orient horizontal -command {.board xview}
scrollbar .sy -command {.board yview}
label .help -text "図形をドラッグで移動、右クリックで最前面へ。点を選ぶと線の形が変わる"
grid .clock .board .sy -sticky nsew
grid x .sx -sticky ew
grid .help -columnspan 3 -sticky w
grid columnconfigure . 1 -weight 1
grid rowconfigure . 0 -weight 1

# --- 時計
set pi [expr {acos(-1)}]
.clock create oval 10 10 190 190
for {set h 1} {$h <= 12} {incr h} {
    set a [expr {$h * $pi / 6}]
    .clock create text [expr {100 + 72 * sin($a)}] [expr {100 - 72 * cos($a)}] -text $h
}
foreach {hand color} {hour "" minute "" second red} {
    .clock create line 100 100 100 100 -tags $hand -width [expr {$hand eq "hour" ? 6 : 1}]
    if {$color ne ""} {.clock itemconfigure $hand -fill $color}
}
proc tick {} {
    lassign [split [clock format [clock seconds] -format "%I %M %S"]] h m s
    scan "$h $m $s" "%d %d %d" h m s
    foreach {hand turn len} [list hour [expr {($h + $m / 60.0) / 12}] 42 minute [expr {$m / 60.0}] 62 second [expr {$s / 60.0}] 68] {
        set a [expr {2 * $::pi * $turn}]
        .clock coords $hand 100 100 [expr {100 + $len * sin($a)}] [expr {100 - $len * cos($a)}]
    }
    after 1000 tick
}
tick

# --- 図形を動かす画面
.board create rectangle 24 24 128 88 -fill #204a87 -tags box
.board create text 76 56 -text "四角形" -fill white -tags box
.board create oval 168 24 272 104 -fill #8ae234 -tags circle
.board create polygon 320 96 352 24 376 96 -fill #f57900 -outline "" -tags triangle
.board create line 32 168 128 120 224 200 344 136 -smooth 1 -fill #cc0000 -tags curve
.board create line 130 56 166 56 -arrow last
.board create rectangle 420 220 620 380 -dash {4 4}
.board create text 520 300 -text "スクロールした先"
button .board.b -text "最初の位置へ" -command {.board xview moveto 0; .board yview moveto 0}
.board create window 520 340 -window .board.b

set i 0
foreach {x y} [.board coords curve] {
    .board create oval [expr {$x - 5}] [expr {$y - 5}] [expr {$x + 5}] [expr {$y + 5}] -fill #cc0000 -tags [list handle handle$i]
    incr i
}

proc press {x y} {
    set ::tags [.board gettags current]
    lassign [list [.board canvasx $x] [.board canvasy $y]] ::x0 ::y0
}
proc drag {x y} {
    lassign [list [.board canvasx $x] [.board canvasy $y]] x y
    set tag [lindex $::tags 0]
    if {$tag eq "handle"} {
        set n [string range [lindex $::tags 1] 6 end]
        .board move [lindex $::tags 1] [expr {$x - $::x0}] [expr {$y - $::y0}]
        set points [.board coords curve]
        lassign [.board bbox handle$n] a b c d
        .board coords curve [lreplace $points [expr {2 * $n}] [expr {2 * $n + 1}] [expr {($a + $c) / 2.0}] [expr {($b + $d) / 2.0}]]
    } elseif {$tag in {box circle triangle}} {
        .board move $tag [expr {$x - $::x0}] [expr {$y - $::y0}]
    }
    lassign [list $x $y] ::x0 ::y0
}
.board bind all <Button-1> {press %x %y}
.board bind all <B1-Motion> {drag %x %y}
.board bind all <Button-3> {.board raise [lindex [.board gettags current] 0]}
