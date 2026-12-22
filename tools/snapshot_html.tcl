# 保存した画面(test/snapshots)をHTMLにして、ブラウザで見られるようにする。
# 今回の画面が保存したものと違ったもの(出力先にあるもの)は、左右に並べ、違う行に印を付ける。
#
# 使い方: TKTUI_BACKEND=headless tuish tools/snapshot_html.tcl 保存した場所 出力先
#         (make snapshot-html。出力先/index.htmlができる)
# 文字の幅は、tktuiと同じ計算(font measure)で決める。

lassign $argv saved out
if {$saved eq "" || $out eq ""} {
    puts stderr "usage: tuish tools/snapshot_html.tcl saved-dir out-dir"
    exit 2
}

proc readFile path {
    set f [open $path r]
    fconfigure $f -encoding utf-8
    set s [string map {\r\n \n} [read $f]]
    close $f
    return $s
}

# 保存した形を、{幅 高さ 文字の行 飾りの行 凡例}にする。
proc parse s {
    set section ""
    set text {}
    set style {}
    set legend [dict create . {default default}]
    foreach line [split [string trimright $s \n] \n] {
        if {[string match "size *" $line]} {lassign [split [lindex $line 1] x] w h; continue}
        if {[string match "-- *" $line]} {set section [string range $line 3 end]; continue}
        switch $section {
            text {lappend text $line}
            style {lappend style $line}
            legend {dict set legend [string index $line 0] [lmap kv [lrange $line 1 end] {regsub {^(fg|bg)=} $kv {}}]}
        }
    }
    return [list $w $h $text $style $legend]
}

proc css {spec} {
    lassign $spec fg bg
    set attrs [lrange $spec 2 end]
    if {"reverse" in $attrs} {lassign [list $bg $fg] fg bg}
    set fg [expr {$fg eq "default" ? ("reverse" in $attrs ? "var(--bg)" : "var(--fg)") : $fg}]
    set bg [expr {$bg eq "default" ? ("reverse" in $attrs ? "var(--fg)" : "var(--bg)") : $bg}]
    set s "color:$fg;background:$bg"
    if {"bold" in $attrs} {append s ";font-weight:bold"}
    if {"dim" in $attrs} {append s ";opacity:.6"}
    if {"underline" in $attrs} {append s ";text-decoration:underline"}
    if {"italic" in $attrs} {append s ";font-style:italic"}
    return $s
}

proc escape s {string map {& &amp; < &lt; > &gt; \" &quot;} $s}

# 色と飾りの組み合わせごとに、CSSのクラスを1つ作る。
set classes [dict create]
proc class {spec} {
    global classes
    set c [css $spec]
    if {![dict exists $classes $c]} {dict set classes $c s[dict size $classes]}
    return [dict get $classes $c]
}

# 1画面分のHTML。changedは、印を付ける行の番号。同じ見た目が続く所は1つのspanにし、全角の文字だけ幅を指定する。
proc render {snap changed} {
    lassign $snap w h text style legend
    set html "<div class=\"screen\" style=\"width:${w}ch\">"
    for {set y 0} {$y < $h} {incr y} {
        set line [lindex $text $y]
        set codes [lindex $style $y]
        # 行末の空白は省いてあるので、飾りだけが残っている所まで空白で埋める
        set cells 0
        foreach ch [split $line ""] {incr cells [font measure TkDefaultFont $ch]}
        if {[string length $codes] > $cells} {append line [string repeat " " [expr {[string length $codes] - $cells}]]}
        set x 0
        set run ""
        set runCode ""
        append html "<div class=\"[expr {$y in $changed ? "row changed" : "row"}]\">"
        foreach ch [split $line ""] {
            set cw [font measure TkDefaultFont $ch]
            if {$cw < 1} {
                # 結合文字は、前の文字に重ねる
                if {[string match *</i> $run]} {set run "[string range $run 0 end-4][escape $ch]</i>"} else {append run [escape $ch]}
                continue
            }
            set code [string index $codes $x]
            if {$code eq ""} {set code .}
            if {$code ne $runCode && $run ne ""} {
                append html "<span class=\"[class [dict get $legend $runCode]]\">$run</span>"
                set run ""
            }
            set runCode $code
            # ASCII以外は、ブラウザでは別の字体になり幅がずれるので、1文字ずつ幅を決める
            append run [expr {$ch > "~" ? "<i style=\"width:${cw}ch\">[escape $ch]</i>" : [escape $ch]}]
            incr x $cw
        }
        if {$run ne ""} {append html "<span class=\"[class [dict get $legend $runCode]]\">$run</span>"}
        append html "</div>"
    }
    return "$html</div>"
}

proc changedRows {a b} {
    set rows {}
    lassign $a - h ta sa
    lassign $b - - tb sb
    for {set y 0} {$y < $h} {incr y} {
        if {[lindex $ta $y] ne [lindex $tb $y] || [lindex $sa $y] ne [lindex $sb $y]} {lappend rows $y}
    }
    return $rows
}

set failed {}
set same {}
foreach path [lsort [glob -nocomplain -directory $saved *.txt]] {
    set name [file rootname [file tail $path]]
    if {[file exists [file join $out $name.txt]]} {lappend failed $name} else {lappend same $name}
}

set body ""
foreach name $failed {
    set a [parse [readFile [file join $saved $name.txt]]]
    set b [parse [readFile [file join $out $name.txt]]]
    set rows [changedRows $a $b]
    append body "<h2 class=\"bad\">[escape $name] — 違う行: [llength $rows]</h2><div class=\"pair\">"
    append body "<figure><figcaption>保存したもの</figcaption>[render $a $rows]</figure>"
    append body "<figure><figcaption>今回</figcaption>[render $b $rows]</figure></div>"
}
foreach name $same {
    append body "<h2>[escape $name]</h2>[render [parse [readFile [file join $saved $name.txt]]] {}]"
}

file mkdir $out
set f [open [file join $out index.html] w]
fconfigure $f -encoding utf-8 -translation lf
puts $f "<!DOCTYPE html>
<html lang=\"ja\"><head><meta charset=\"utf-8\"><title>tktui snapshots</title>
<style>
:root{--fg:#d0d0d0;--bg:#101010}
body{font-family:sans-serif;margin:1em;background:#f4f4f4}
.screen{display:inline-block;font-family:Consolas,\"DejaVu Sans Mono\",monospace;font-size:14px;line-height:1.2;background:var(--bg);padding:4px;border:1px solid #888}
.row{white-space:pre;height:1.2em}
.row i{display:inline-block;font-style:normal;text-align:center;overflow:hidden;vertical-align:top}
[join [lmap {c n} $classes {set _ ".$n{$c}"}] \n]
.row.changed{outline:2px solid #e0a000}
.pair{display:flex;gap:1em;flex-wrap:wrap}
figure{margin:0}
h2{font-size:1em;margin:1.5em 0 .3em}
h2.bad{color:#b00000}
</style></head><body>
<h1>tktui snapshots</h1>
<p>保存した画面: [llength [concat $failed $same]] 件。今回違ったもの: [llength $failed] 件。</p>
$body
</body></html>"
close $f
puts [file join $out index.html]
exit
