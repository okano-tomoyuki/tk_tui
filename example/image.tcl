# 画像(PNG、GIF、PPM)を表示する。+と-で大きさを変える。
# 使い方: tuish example/image.tcl ?ファイル?     省略すると、その場で描いた絵を表示する
package require Tk

wm title . "tktui image"

# tktuiでは8x16ピクセルを1文字分に縮めて表示する。この比率はtktui::imagecellで変えられる。
set tui [expr {[tk windowingsystem] eq "tui"}]
set cell 8

proc drawSample {img} {
    $img configure -width 480 -height 240
    for {set y 0} {$y < 240} {incr y 8} {
        $img put [format "#%02x%02x%02x" [expr {40 + $y / 2}] [expr {90 + $y / 2}] 220] -to 0 $y 480 [expr {$y + 8}]
    }
    for {set y 0} {$y < 72} {incr y 2} {
        set half [expr {int(sqrt(36 * 36 - ($y - 36) * ($y - 36)))}]
        if {$half} {$img put #ffd040 -to [expr {380 - $half}] [expr {24 + $y}] [expr {380 + $half}] [expr {26 + $y}]}
    }
    foreach {top left right color} {70 60 260 #506050 110 180 420 #405040} {
        set mid [expr {($left + $right) / 2}]
        for {set y $top} {$y < 200} {incr y 2} {
            set half [expr {($right - $left) * ($y - $top) / (2 * (200 - $top))}]
            if {$half} {$img put $color -to [expr {$mid - $half}] $y [expr {$mid + $half}] [expr {$y + 2}]}
        }
    }
    $img put #308030 -to 0 200 480 240
}

proc zoom {step} {
    global cell tui
    if {!$tui} return
    set cell [expr {min(64, max(1, $cell + $step))}]
    tktui::imagecell $cell [expr {2 * $cell}]
    showStatus
}

proc showStatus {} {
    .bar.size configure -text "[image width photo]x[image height photo] px  1文字=${::cell}x[expr {2 * $::cell}] px"
}

if {[llength $argv]} {image create photo photo -file [lindex $argv 0]} else {image create photo photo; drawSample photo}
image create photo mark -width 16 -height 16
mark put red -to 0 0 16 8
mark put yellow -to 0 8 16 16

# textに置くと、大きな画像もスクロールできる。
text .t -wrap none -yscrollcommand {.y set} -xscrollcommand {.x set}
scrollbar .y -command {.t yview}
scrollbar .x -orient horizontal -command {.t xview}
.t image create end -image photo
.t configure -state disabled

frame .bar
button .bar.in -text 拡大 -image mark -compound left -command {zoom -1}
button .bar.out -text 縮小 -command {zoom 1}
label .bar.size
button .bar.quit -text 終了 -command exit
pack .bar.in .bar.out .bar.size -side left -padx 1
pack .bar.quit -side right
pack .bar -side bottom -fill x
pack .x -side bottom -fill x
pack .y -side right -fill y
pack .t -fill both -expand 1

bind . <plus> {zoom -1}
bind . <minus> {zoom 1}
focus .bar.in
showStatus
