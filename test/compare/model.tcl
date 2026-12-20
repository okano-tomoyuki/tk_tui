# listbox / entry / scrollbarに乱数で操作を加え、問い合わせの結果を標準出力に書く。
# 本物のwishとtuishで出力が一致することを確かめる(run.sh参照)。
# 使い方: model.tcl ?件数? ?最初の番号?

set count [expr {[llength $argv] > 0 ? [lindex $argv 0] : 300}]
set first [expr {[llength $argv] > 1 ? [lindex $argv 1] : 0}]

proc rnd n {
    set ::seed [expr {($::seed * 1103515245 + 12345) & 0x7fffffff}]
    expr {($::seed >> 8) % $n}
}
proc pick args {lindex $args [rnd [llength $args]]}
proc word {} {string range "abcdefghijklmnop" 0 [rnd 12]}
proc run args {if {[catch {uplevel #0 $args} r]} {return "E:$r"}; return $r}
proc frac l {lmap v $l {format %.4f $v}}

proc listboxCase {} {
    set ::lv {}
    set linked [rnd 2]
    listbox .l -height 5 -width 10 -selectmode extended
    if {$linked} {.l configure -listvariable ::lv}
    pack .l
    update
    for {set i 0} {$i < 25} {incr i} {
        set ix [pick [expr {[rnd 14] - 1}] end active anchor [rnd 8]]
        set iy [pick [rnd 12] end active]
        set op [pick {insert $ix [word] [word] [word]} {insert end [word] [word]} {delete $ix} {delete $ix $iy} \
            {selection set $ix} {selection set $ix $iy} {selection clear $ix $iy} {selection anchor $ix} \
            {activate $ix} {see $ix} {yview $ix} {yview scroll [pick -1 1 2] units} \
            {yview scroll [pick -1 1] pages} {yview moveto [expr {[rnd 11] / 10.0}]} {get $ix} {get $ix $iy} \
            {index $ix} {selection includes $ix}]
        set cmd [subst $op]
        # 負の位置への挿入では、Tkは表示位置が範囲外までずれる。tktuiは0への挿入とみなす。
        if {[string match "insert -1 *" $cmd]} continue
        set r [run .l {*}$cmd]
        # Tkは-listvariableがあると、削除のとき表示位置を二重に戻すことがある。tktuiは戻しすぎない。
        if {$linked && [lindex $cmd 0] eq "delete"} {.l yview 0}
        update
        puts "  $cmd -> $r | [.l size] a[.l index active] n[.l index anchor] s[.l curselection] y[frac [.l yview]] v[.l get 0 end]/$::lv"
    }
    if {$linked} {set ::lv [lrange $::lv 1 end-1]}
    update
    # 変数の側から項目を減らすと、Tkはactiveが範囲外を指したまま残る。tktuiは末尾に丸めるため揃える。
    puts "  var [.l size] [expr {max(0, min([.l index active], [.l size] - 1))}] [.l curselection] [frac [.l yview]]"
    destroy .l
}

proc entryCase {} {
    entry .e -textvariable ::ev -width 8
    set ::ev ""
    pack .e
    update
    for {set i 0} {$i < 25} {incr i} {
        set ix [pick [rnd 14] end insert anchor sel.first sel.last]
        set iy [pick [rnd 14] end insert]
        set op [pick {insert $ix [word]} {insert insert [word]} {delete $ix} {delete $ix $iy} {icursor $ix} \
            {selection from $ix} {selection to $ix} {selection adjust $ix} {selection range $ix $iy} \
            {selection clear} {index $ix}]
        set cmd [subst $op]
        set r [run .e {*}$cmd]
        # 長さ0の選択をTkは「選択あり」とするが、tktuiでは意図的に「なし」とするため揃える。
        if {[.e selection present] && [.e index sel.first] == [.e index sel.last]} {.e selection clear}
        set sel [expr {[.e selection present] ? "[.e index sel.first]-[.e index sel.last]" : "-"}]
        puts "  $cmd -> $r | $::ev i[.e index insert] n[.e index anchor] s$sel"
    }
    destroy .e
}

for {set case $first} {$case < $first + $count} {incr case} {
    foreach kind {listbox entry} {
        set seed [expr {$case * 7919 + 17}]
        puts "$kind $case"
        ${kind}Case
    }
}
exit
