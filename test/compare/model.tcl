# listbox、entry、text、menu、ttk::notebook、ttk::treeviewに乱数で操作を加え、問い合わせの結果を標準出力に書く。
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

proc textWord {} {
    set r {}
    for {set i 0} {$i <= [rnd 4]} {incr i} {append r [pick abc de f ghijkl "\n" " " "  " x_y "." "\n"]}
    return $r
}
proc textIndex {} {
    set base [pick [expr {[rnd 6] + 1}].[rnd 9] [rnd 7].end end insert m1 m2 foo.first foo.last bar.last 1.0 sel.first]
    append base [pick {} {} {} {} " + [rnd 5] chars" " - [rnd 5] c" " +[rnd 3] lines" "-[rnd 3]l" " linestart" " lineend" \
        " wordstart" " wordend" " lineend -1c" " linestart + 1 lines" "+1i wordend"]
}
proc textCase {} {
    text .t -width 12 -height 6 -undo 1 -wrap [pick char none word] -padx 0
    pack .t
    update
    set ops {
        {insert $ix $s} {insert $ix $s} {insert end $s} {insert $ix $s foo} {insert $ix $s {foo bar} $s2 {}}
        {delete $ix} {delete $ix $iy} {delete $ix $iy $iz} {replace $ix $iy $s} {get $ix $iy} {index $ix} {index $iy}
        {mark set m1 $ix} {mark set m2 $ix} {mark set insert $ix} {mark gravity m1 [pick left right]} {mark unset m2}
        {tag add foo $ix $iy} {tag add bar $ix $iy $iz} {tag add sel $ix $iy} {tag remove foo $ix $iy} {tag remove bar $ix}
        {tag nextrange foo $ix} {tag prevrange foo $ix} {tag nextrange bar $ix $iy} {tag prevrange bar $ix}
        {tag names $ix} {compare $ix [pick < <= == >= > !=] $iy} {count -chars -lines $ix $iy} {count -displaylines $ix $iy}
        {search [pick a b de x_ " "] $ix} {search -backwards [pick a b de f] $ix} {search -all [pick a b l] $ix $iy}
        {search -regexp {[a-c]+} $ix} {search -all -regexp {^\w} $ix} {search -nocase A $ix $iy} {search -backwards -all b $ix}
        {edit undo} {edit undo} {edit redo} {edit separator} {edit modified} {edit modified 0}
        {index "$ix + [rnd 3] display lines"} {index "$ix display linestart"} {index "$ix display lineend"}
    }
    for {set i 0} {$i < 40} {incr i} {
        set ix [textIndex]; set iy [textIndex]; set iz [textIndex]; set s [textWord]; set s2 [textWord]
        set op [lindex $ops [rnd [llength $ops]]]
        set cmd [eval list $op]
        update
        # 複数の範囲の削除が末尾に達すると、Tk 8.6.14は異常終了することがある。
        if {[lindex $cmd 0] eq "delete" && [llength $cmd] == 4
                && ![catch {.t compare [lindex $cmd 2] >= end-1c} e] && $e} continue
        set r [run .t {*}$cmd]
        # 末尾を越えるdisplay linesの結果はTkでも場合により異なるため、「末尾」として揃える。
        if {[string match "index *display*" $cmd] && ![string match E:* $r] && [.t compare $r >= end-1c]} {set r END}
        # 取り消しの直後の編集を、Tkは前の編集とまとめることがある。tktuiでは必ず分ける。
        if {[lindex $cmd 0] eq "edit" && [lindex $cmd 1] in {undo redo}} {.t edit separator}
        set marks {}
        foreach m {insert m1 m2} {lappend marks [run .t index $m]}
        if {[.t compare insert >= end-1c]} {lset marks 0 END}
        puts [string map {\n ~} "  $i $cmd -> $r | <[.t get 1.0 end]> m$marks f[.t tag ranges foo] b[.t tag ranges bar] s[.t tag ranges sel] e[.t edit modified]"]
    }
    destroy .t
}

proc menuCase {} {
    set ::mv 0
    menu .m -tearoff [rnd 2]
    for {set i 0} {$i < 25} {incr i} {
        set ix [pick [rnd 8] end active none last A B* zz]
        set iy [pick [rnd 8] end active last]
        set l [pick A B BC D]
        set type [pick command checkbutton radiobutton cascade separator]
        set opts [switch $type {
            separator {list}
            checkbutton {list -label $l -variable ::mv -onvalue 2}
            radiobutton {list -label $l -variable ::mv -value [rnd 4]}
            default {list -label $l -state [pick normal normal disabled]}
        }]
        set op [pick {add $type {*}$opts} {add $type {*}$opts} {insert $ix $type {*}$opts} {delete $ix} {delete $ix $iy} \
            {index $ix} {type $iy} {entrycget $iy -label} {entryconfigure $iy -label $l} {invoke $iy} {activate $ix} \
            {configure -tearoff [rnd 2]}]
        set cmd [eval list $op]
        # 切り離し用の項目を実行すると、Tkは窓を作る。tktuiでは何もしない。
        if {[lindex $cmd 0] eq "invoke" && ![catch {.m type [lindex $cmd 1]} t] && $t eq "tearoff"} continue
        # 選択中に-tearoffを変えると、Tk 8.6.14は異常終了することがある。
        if {[lindex $cmd 0] eq "configure"} {.m activate none}
        set r [run .m {*}$cmd]
        # 項目を挿入すると、Tkではactiveが別の項目を指すことがある。tktuiでは同じ項目を指し続ける。
        if {[lindex $cmd 0] in {insert configure entryconfigure}} {.m activate none}
        set desc {}
        set n [.m index end]
        if {$n ne "none"} {for {set k 0} {$k <= $n} {incr k} {
            lappend desc [.m type $k]:[expr {[.m type $k] in {separator tearoff} ? "" : [.m entrycget $k -label]}]
        }}
        puts "  $i $cmd -> $r | a[.m index active] v$::mv $desc"
    }
    destroy .m
}

proc notebookCase {} {
    ttk::notebook .n
    pack .n
    foreach k {a b c d e} {frame .n.$k -width 60 -height 4}
    update
    for {set i 0} {$i < 30} {incr i} {
        set ix [pick [rnd 6] [rnd 4] current end .n.a .n.b .n.c zz]
        set win .n.[pick a b c d e]
        set opts [pick {} {} "-text [word]" "-state [pick normal disabled hidden]" "-sticky [pick n ew nsew zz]" "-padding [rnd 3]"]
        set op [pick {add $win {*}$opts} {add $win {*}$opts} {add $win} {insert $ix $win {*}$opts} {forget $ix} {hide $ix} \
            {select $ix} {select $ix} {select $win} {index $ix} {tab $ix -state [pick normal normal disabled hidden]} \
            {tab $ix -text [word]} {tab $ix} {tab $ix -state} {tab $win}]
        set cmd [eval list $op]
        # 何も選ばれていないときのcurrentは、Tk 8.6.14では範囲外を読む。
        if {[.n select] eq "" && "current" in $cmd} continue
        set r [run .n {*}$cmd]
        update
        set map {}
        foreach k {a b c d e} {lappend map [winfo ismapped .n.$k][winfo manager .n.$k]}
        puts "  $i $cmd -> $r | [.n tabs] s[.n select] [lmap t [.n tabs] {.n tab $t -state}] m$map"
    }
    destroy .n
}

proc treeDump {{item {}}} {
    set r {}
    foreach c [.v children $item] {
        append r " $c[expr {[.v item $c -open] ? "+" : "-"}]"
        if {[llength [.v children $c]]} {append r "([treeDump $c])"}
    }
    return $r
}
proc treeItem {} {pick a b c d e f g h i j k l {} {} zz I001 I002}
proc treeCase {} {
    ttk::treeview .v -columns {p q r} -height 5 -show [pick tree headings {tree headings}]
    pack .v
    update
    set ops {
        {insert $a $n -id $b} {insert $a $n -id $b -text $w -values [list $w $n]} {insert $a end -id $b -open 1 -tags $t}
        {insert $a end -id $b} {insert $a end -id $b} {insert $a end -id $b -open [rnd 2]} {insert $a $n}
        {move $a $b $n} {children $a [list $b $c]} {children $a} {delete [list $a $b]} {delete $a} {detach $a}
        {item $a} {item $a -open [rnd 2]} {item $a -open 1} {item $a -tags $t} {item $a -values [list $w]} {item $a -text}
        {set $a} {set $a $col} {set $a $col $w} {exists $a} {parent $a} {next $a} {prev $a} {index $a}
        {selection} {selection set [list $a $b]} {selection add [list $a]} {selection remove $a} {selection toggle [list $a $b $c]}
        {focus} {focus $a} {see $a} {see $a} {yview} {yview $n} {yview moveto [expr {[rnd 11] / 10.0}]}
        {yview scroll [pick -1 1 2] [pick units pages]} {tag has x} {tag has $t $a} {tag add x [list $a $b]} {tag remove y $a}
        {tag remove x} {column $col -id} {heading $col} {heading $col -text $w} {configure -displaycolumns [pick {} p {r q} 1 #all zz]}
    }
    for {set i 0} {$i < 45} {incr i} {
        set a [treeItem]; set b [treeItem]; set c [treeItem]; set w [word]
        set n [pick 0 1 2 3 end -1 9]; set t [pick x y {x y} {y x z}]; set col [pick p q r 0 2 5 #0 #1 #3 zz]
        set cmd [eval list [lindex $ops [rnd [llength $ops]]]]
        # 根を動かすと、Tk 8.6.14は項目の木が壊れて異常終了する。
        switch -- [lindex $cmd 0] {
            move {if {[lindex $cmd 1] eq ""} continue}
            children {if {[llength $cmd] == 3 && "" in [lindex $cmd 2]} continue}
        }
        update
        set r [run .v {*}$cmd]
        update
        puts "  $i $cmd -> $r |[treeDump] s[.v selection] f[.v focus] y[frac [.v yview]]"
    }
    destroy .v
}

for {set case $first} {$case < $first + $count} {incr case} {
    foreach kind {listbox entry text menu notebook tree} {
        set seed [expr {$case * 7919 + 17}]
        puts "$kind $case"
        ${kind}Case
    }
}
exit
