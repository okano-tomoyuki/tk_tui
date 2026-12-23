# 画面を丸ごと保存して、前回と比べる仕組み。snapshot.testから読み込む。
#
#   snapshot 名前     今の画面を test/snapshots/名前.txt と比べる。違えば、違う行を示して失敗する
#
# 保存し直すとき:  make snapshot-update  (環境変数TUITK_SNAPSHOT_UPDATE=1で、違うものを書き直す)
# 見比べるとき:    make snapshot-html    (build/snapshots/index.html)
#
# ファイルの形(Gitの差分で読めるように、文字だけで書く):
#   size 80x24
#   -- text           画面の文字。1行が端末の1行。行末の空白は省く
#   -- style          1マスに1文字。"."は既定の色で飾りなし。他の文字の意味はlegendに書く。行末の"."は省く
#   -- legend         A fg=#ff0000 bg=default bold   のように、文字ごとの色と飾り

namespace eval ::snapshot {
    variable dir [file join [file dirname [file normalize [info script]]] snapshots]
    # 違ったときに今の画面を書き出す場所。make snapshot-htmlは、ここと保存したものを並べる
    variable out [expr {[info exists ::env(TUITK_SNAPSHOT_OUT)] ? $::env(TUITK_SNAPSHOT_OUT)
                        : [file join [file dirname [file dirname [file normalize [info script]]]] build snapshots]}]
    variable update [expr {[info exists ::env(TUITK_SNAPSHOT_UPDATE)] && $::env(TUITK_SNAPSHOT_UPDATE) eq "1"}]
    variable letters [split ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 ""]
}

# 今の画面を、保存する形の文字列にする。
proc ::snapshot::capture {} {
    variable letters
    update
    set lines [tuitk::screen]
    set h [llength $lines]
    set w 0
    while {![catch {tuitk::cell $w 0}]} {incr w}
    set text {}
    foreach line $lines {lappend text [string trimright $line]}
    set style {}
    set legend {}
    set codes [dict create {default default} .]
    for {set y 0} {$y < $h} {incr y} {
        set row ""
        set prev .
        for {set x 0} {$x < $w} {incr x} {
            set c [tuitk::cell $x $y]
            if {[dict get $c width] == 0} {append row $prev; continue}
            set key [list [dict get $c fg] [dict get $c bg] {*}[dict get $c attrs]]
            if {![dict exists $codes $key]} {
                set n [expr {[dict size $codes] - 1}]
                set ch [expr {$n < [llength $letters] ? [lindex $letters $n] : "?"}]
                dict set codes $key $ch
                lappend legend "$ch fg=[lindex $key 0] bg=[lindex $key 1][expr {[llength $key] > 2 ? " [join [lrange $key 2 end]]" : ""}]"
            }
            set prev [dict get $codes $key]
            append row $prev
        }
        lappend style [string trimright $row .]
    }
    set s "size ${w}x$h\n-- text\n[join $text \n]\n-- style\n[join $style \n]\n-- legend\n[join $legend \n]\n"
    # Tcl 8.6は、基本面の外の文字(絵文字など)を内部で2通りに表す。ファイルから読んだものとそろえる
    return [encoding convertfrom utf-8 [encoding convertto utf-8 $s]]
}

proc ::snapshot::read {path} {
    set f [open $path r]
    fconfigure $f -encoding utf-8
    set s [::read $f]
    close $f
    return $s
}

proc ::snapshot::write {path s} {
    file mkdir [file dirname $path]
    set f [open $path w]
    fconfigure $f -encoding utf-8 -translation lf
    puts -nonewline $f $s
    close $f
}

# 違う行を、前後の区切りの名前付きで数行だけ示す。
proc ::snapshot::describe {expected actual} {
    set a [split $expected \n]
    set b [split $actual \n]
    set section ""
    set row 0
    set report {}
    for {set i 0} {$i < max([llength $a], [llength $b])} {incr i} {
        set x [lindex $a $i]
        set y [lindex $b $i]
        if {[string match "-- *" $x]} {set section [string range $x 3 end]; set row 0; continue}
        if {$x ne $y} {
            lappend report "$section [expr {$section in {text style} ? "row $row" : "line $row"}]:\n  保存: $x\n  今回: $y"
            if {[llength $report] >= 5} {lappend report ...; break}
        }
        incr row
    }
    return [join $report \n]
}

proc ::snapshot::check {name} {
    variable dir
    variable out
    variable update
    set actual [capture]
    set path [file join $dir $name.txt]
    file delete [file join $out $name.txt]
    if {![file exists $path] || $update} {
        if {![file exists $path] || [read $path] ne $actual} {write $path $actual}
        return ""
    }
    set expected [string map {\r\n \n} [read $path]]
    if {$expected eq $actual} {return ""}
    write [file join $out $name.txt] $actual
    return -code error "画面が保存したものと違います: test/snapshots/$name.txt\n[describe $expected $actual]\n\
        意図した変更なら make snapshot-update で保存し直してください(見比べるには make snapshot-html)"
}

proc snapshot {name} {::snapshot::check $name}
