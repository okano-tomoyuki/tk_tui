# 各ウィジェットに乱数で操作を加え、問い合わせの結果を標準出力に書く。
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
        # 負の位置への挿入では、Tkは表示位置が範囲外までずれる。tuitkは0への挿入とみなす。
        if {[string match "insert -1 *" $cmd]} continue
        set r [run .l {*}$cmd]
        # Tkは-listvariableがあると、削除のとき表示位置を二重に戻すことがある。tuitkは戻しすぎない。
        if {$linked && [lindex $cmd 0] eq "delete"} {.l yview 0}
        update
        puts "  $cmd -> $r | [.l size] a[.l index active] n[.l index anchor] s[.l curselection] y[frac [.l yview]] v[.l get 0 end]/$::lv"
    }
    if {$linked} {set ::lv [lrange $::lv 1 end-1]}
    update
    # 変数の側から項目を減らすと、Tkはactiveが範囲外を指したまま残る。tuitkは末尾に丸めるため揃える。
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
        # 長さ0の選択をTkは「選択あり」とするが、tuitkでは意図的に「なし」とするため揃える。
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
        # 取り消しの直後の編集を、Tkは前の編集とまとめることがある。tuitkでは必ず分ける。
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
        # 切り離し用の項目を実行すると、Tkは窓を作る。tuitkでは何もしない。
        if {[lindex $cmd 0] eq "invoke" && ![catch {.m type [lindex $cmd 1]} t] && $t eq "tearoff"} continue
        # 選択中に-tearoffを変えると、Tk 8.6.14は異常終了することがある。
        if {[lindex $cmd 0] eq "configure"} {.m activate none}
        set r [run .m {*}$cmd]
        # 項目を挿入すると、Tkではactiveが別の項目を指すことがある。tuitkでは同じ項目を指し続ける。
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

proc num {} {pick 0 1 2 3 5 7 10 12 50 99 100 150 -1 -5 -20 0.5 0.25 2.75 3.14159 -0.1 1e3}
proc numOption {} {pick {-from [num]} {-to [num]} {-from [num] -to [num]}}

# 値の問い合わせ、変数、-commandの呼ばれ方を比べる。
proc scaleCase {} {
    set ttk [rnd 2]
    set ::sv [pick 5 0 33.3 x]
    set ::log {}
    set linked [rnd 2]
    if {$linked && $::sv eq "x" && !$ttk} {set ::sv 4}
    [expr {$ttk ? "ttk::scale" : "scale"}] .s -command {lappend ::log}
    if {$linked} {.s configure -variable ::sv}
    pack .s
    update
    for {set i 0} {$i < 20} {incr i} {
        set ops [list {set [num]} {set [num]} {set [num]} {get} "configure [numOption]" {configure -state [pick normal disabled]} \
            {set zz} {cget -to} {cget -from}]
        if {!$ttk} {lappend ops {configure -resolution [pick 1 2 0.5 0.1 0.25 3 10]} {configure -digits [pick 0 2 3 4 6]}}
        if {$ttk} {lappend ops {configure -value [num]}}
        if {$linked} {lappend ops {VAR [num]} {VAR [num]} {VAR q}}
        set cmd [subst [pick {*}$ops]]
        if {[lindex $cmd 0] eq "VAR"} {
            set r [run set ::sv [lindex $cmd 1]]
        } else {
            set r [run .s {*}$cmd]
        }
        update
        puts "  $i $cmd -> $r | [.s get] $::sv $::log"
        set ::log {}
    }
    destroy .s
}

proc spinCase {} {
    set ttk [rnd 2]
    set ::log {}
    set ::sv [pick {} 3 44 abc]
    set cmd [expr {$ttk ? "ttk::spinbox" : "spinbox"}]
    puts "  create [run $cmd .s {*}[pick {} {-from 0 -to 10} {-values {a b c}} {-from 1 -to 5 -textvariable ::sv} \
        {-values {x y} -textvariable ::sv}] -command {lappend ::log run}]"
    if {!$ttk} {.s configure -command {lappend ::log %d %s %%}}
    pack .s
    update
    for {set i 0} {$i < 20} {incr i} {
        set ops [list {set [num]} {set [word]} {get} "configure [numOption]" {configure -increment [pick 1 2 0.5 0.1 0.25 10]} \
            {configure -values [pick {} {} {a b c} {b c d e} {1 2 3}]} {configure -wrap [rnd 2]} {delete 0 end} {insert end [rnd 10]} \
            {configure -state [pick normal normal disabled readonly]} {configure -format [pick {} {} %.2f %5.1f %d %x %03.0f]} \
            UP UP UP DOWN DOWN DOWN]
        set cmd [subst [pick {*}$ops]]
        if {$cmd in {UP DOWN}} {
            if {$ttk} {
                set r [run event generate .s [expr {$cmd eq "UP" ? "<<Increment>>" : "<<Decrement>>"}]]
            } else {
                set r [run .s invoke [expr {$cmd eq "UP" ? "buttonup" : "buttondown"}]]
            }
        } else {
            # ttkは-formatを使うときまで調べない。
            if {$ttk && [lindex $cmd 2] in {%d %x}} continue
            # Tkは、同じ書式を設定し直したときも内容を整え直す。
            if {[lindex $cmd 1] eq "-format" && [lindex $cmd 2] eq [.s cget -format]} continue
            set r [run .s {*}$cmd]
        }
        update
        puts "  $i $cmd -> $r | <[.s get]> <$::sv> $::log"
        set ::log {}
    }
    destroy .s
}

proc progressCase {} {
    set ::sv [pick 5 0 33.3 x]
    ttk::progressbar .p
    pack .p
    for {set i 0} {$i < 15} {incr i} {
        set cmd [subst [pick {step} {step [num]} {step [num]} {configure -value [num]} {configure -maximum [pick 1 10 100 33.3]} \
            {configure -mode [pick determinate indeterminate]} {configure -variable [pick {} ::sv ::sv]} {VAR [num]} {VAR q} \
            {stop} {step zz} {configure -orient [pick vertical horizontal zz]}]]
        if {[lindex $cmd 0] eq "VAR"} {set r [run set ::sv [lindex $cmd 1]]} else {set r [run .p {*}$cmd]}
        update
        puts "  $i $cmd -> $r | [.p cget -value] $::sv [.p instate invalid]"
    }
    destroy .p
}

# 境界の太さを1にそろえ、区画の位置と大きさを比べる。
proc panedCase {} {
    set ttk [rnd 2]
    set vertical [rnd 2]
    set orient [lindex {horizontal vertical} $vertical]
    if {$ttk} {
        catch {ttk::style configure Sash -sashthickness 1}
        ttk::panedwindow .p -orient $orient
    } else {
        panedwindow .p -orient $orient -sashwidth 1 -sashpad 0 -bd 0 -showhandle 0 -relief flat
    }
    foreach c {a b c d} {frame .p.$c -width [expr {3 + [rnd 15]}] -height [expr {3 + [rnd 15]}]}
    place .p -x 0 -y 0 -width [expr {20 + [rnd 40]}] -height [expr {20 + [rnd 40]}]
    update
    for {set i 0} {$i < 25} {incr i} {
        set a .p.[pick a b c d]; set b .p.[pick a b c d]; set n [rnd 4]; set v [expr {[rnd 60] - 3}]
        if {$ttk} {
            set cmd [subst [pick {add $a} {add $a -weight [rnd 3]} {insert [pick 0 1 2 end $b] $a} {forget $a} {forget $n} \
                {pane $a -weight [rnd 3]} {pane $a} {pane $a -weight} {panes} {sashpos $n} {sashpos $n $v} {sashpos $n $v} \
                {sashpos $n $v} {PLACE}]]
        } else {
            set cmd [subst [pick {add $a} {add $a $b} {add $a -stretch [pick always first last middle never]} {add $a -after $b} \
                {add $a -before $b} {forget $a} {paneconfigure $a -minsize [rnd 12]} {paneconfigure $a -stretch [pick always never first]} \
                {paneconfigure $a -sticky [pick n s e w ns ew nsew nw {}]} {paneconfigure $a -padx [rnd 3]} {panecget $a -minsize} \
                {paneconfigure $a -hide [rnd 2]} {paneconfigure $a -width [rnd 20]} {panes} {sash place $n $v $v} \
                {sash place $n $v $v} {sash place $n $v $v} {panecget $a -width} {PLACE}]]
        }
        # 非表示の区画の境界を動かすと、Tkは隠れている区画の大きさまで変える。
        if {[lrange $cmd 0 1] eq "sash place" && $n < [llength [.p panes]]
            && [.p panecget [lindex [.p panes] $n] -hide]} continue
        if {$cmd eq "PLACE"} {
            set r [run place .p -width [expr {10 + [rnd 50]}] -height [expr {10 + [rnd 50]}]]
        } else {
            set r [run .p {*}$cmd]
        }
        update
        set geo {}
        foreach c {a b c d} {lappend geo [expr {[winfo ismapped .p.$c] ? [winfo geometry .p.$c] : "-"}]}
        puts "  $i $cmd -> $r | [.p panes] | $geo"
    }
    destroy .p
}

proc region {} {pick {} {-from [rnd 4] [rnd 4]} {-from [rnd 4] [rnd 4] [rnd 6] [rnd 6]} {-from [rnd 3]}}
# 複写する範囲が空のとき、Tk 8.6.14の-shrinkは後で画像の内容を失うので、空にしない。
proc target {} {pick {} {-to [rnd 5] [rnd 5]} {-to [rnd 5] [rnd 5] [rnd 9] [rnd 9]} {-to [rnd 4]}}
proc photoCase {} {
    foreach n {p q} {image create photo $n}
    q put {{red green blue} {#102030 white black} {yellow #808080 #ff8000}}
    for {set i 0} {$i < 30} {incr i} {
        set x [expr {[rnd 7] - 1}]; set y [expr {[rnd 7] - 1}]
        set c [pick red #123456 blue #abc]
        set op [pick {put $c [target]} {put {{$c blue} {red $c}} [target]} {put {$c green red} [target]} {put {{$c} {red blue}}} \
            {copy q [region] [target]} {copy q -zoom [rnd 4] [rnd 4] [region]} {copy q -subsample [pick 1 2 3 -1 -2] [pick 1 2 -1] [target]} \
            {copy q -shrink -from [rnd 3] [rnd 3] -to [rnd 4] [rnd 4]} {copy q -compositingrule set [target]} {copy p [region] [target]} \
            {copy q [region] [target] -zoom [pick 1 2 3] [pick 1 2] -subsample [pick 1 2 -1] [pick 1 2 -2]} \
            {transparency get $x $y} {transparency set $x $y [rnd 2]} {get $x $y} {blank} \
            {data [region]} {data -background yellow} \
            {configure -width [rnd 9]} {configure -height [rnd 9]} {cget -width}]
        set cmd [subst [subst $op]]
        # 範囲外からの自分自身の複写で、Tk 8.6.14は無限ループになることがある。
        if {[lrange $cmd 0 2] eq "copy p -from" && ([lindex $cmd 3] >= [image width p]
                || [lindex $cmd [expr {[string is digit -strict [lindex $cmd 4]] ? 4 : 3}]] >= [image height p])} continue
        set r [run p {*}$cmd]
        set t {}
        for {set b 0} {$b < [image height p]} {incr b} {
            for {set a 0} {$a < [image width p]} {incr a} {append t [p transparency get $a $b]}
        }
        # 透明な画素の、見えない色は比べない。Tkは大きさを変えたときに捨てることがある。
        set colors {}
        foreach bit [split $t {}] color [concat {*}[p data]] {lappend colors [expr {$bit ? "-" : $color}]}
        if {[lindex $cmd 0] in {data get} && [string first 1 $t] >= 0 && [string index $r 0] ne "E"} {set r ?}
        puts "  $i $cmd -> $r | [image width p]x[image height p] $colors"
        if {[rnd 12] == 0} {q transparency set [rnd 3] [rnd 3] 1}
    }
    image delete p q
}

proc timageCase {} {
    foreach n {p q} {image create photo $n -width 1 -height 1}
    # -imageの無い埋め込みは、Tk 8.6.14では消した後も名前が残り、使うと異常終了するので作らない。
    text .t -width 30 -height 6
    set ix {[list [pick [expr {[rnd 4] + 1}].[rnd 9] end 1.0 p q p#1 {p + 1c} {q lineend} {1.3 wordstart} {2.1 wordend}]]}
    for {set i 0} {$i < 30} {incr i} {
        set op [pick "image create $ix -image \[pick p q\]" "image create $ix -image q -name \[pick a p\]" "insert $ix \[textWord\]" \
            "insert $ix \[textWord\] foo" "delete $ix" "delete $ix $ix" "get $ix $ix" "index $ix" "tag add foo $ix $ix" \
            "count -chars -indices -lines $ix $ix" "search \[pick a ab bc {de }\] $ix" "search -all -count ::cv \[pick a ab bc\] 1.0" \
            "search -backwards \[pick a ab bc\] $ix" "image cget $ix -image" "image cget $ix -name" "mark set insert $ix" \
            "image configure $ix -align \[pick top bottom\]" "dump -image 1.0 end" "dump -text $ix $ix"]
        set cmd [subst $op]
        set ::cv {}
        set r [run .t {*}$cmd]
        puts [string map {\n ~} "  $i $cmd -> $r $::cv | [.t get 1.0 end] [.t index insert] [.t tag ranges foo] [.t dump -image -text 1.0 end] [image inuse p]"]
    }
    destroy .t
    image delete p q
}

proc xy {} {list [expr {[rnd 300] - 50}] [expr {[rnd 240] - 50}]}
proc points {} {
    set l {}
    for {set i [expr {[rnd 4] + 2}]} {$i > 0} {incr i -1} {lappend l {*}[xy]}
    return $l
}
proc newItem {} {
    set look [pick {} {-width 5} {-width 2.5} {-width 12} {-state hidden} {-state disabled} {-width 0} {-dash {4 2}}]
    set fill [pick {} {-fill red} {-fill blue -outline {}} {-outline {}}]
    set tags [list -tags [pick a b c {a b} {b c} {a b c} {}]]
    switch [rnd 9] {
        0 - 1 {list line [points] {*}$look {*}$tags {*}[pick {} {-arrow last} {-arrow both} {-arrow first -arrowshape {12 15 5}}] \
            {*}[pick {} {-smooth 1} {-smooth raw} {-capstyle round -joinstyle bevel} {-capstyle projecting -joinstyle round}]}
        2 - 3 {list rectangle [concat [xy] [xy]] {*}$look {*}$fill {*}$tags}
        4 {list oval [concat [xy] [xy]] {*}$look {*}$fill {*}$tags}
        5 {list arc [concat [xy] [xy]] {*}$look {*}$fill {*}$tags -start [expr {[rnd 400] - 20}] -extent [expr {[rnd 800] - 400}] \
            -style [pick arc chord pieslice]}
        6 {list polygon [concat [points] [xy]] {*}$look {*}$fill {*}$tags {*}[pick {} {-smooth 1}]}
        7 {list text [xy] -text [pick abc "hello world" "two\nlines" {}] -state hidden {*}$tags}
        8 {list image [xy] -image cp -anchor [pick n ne e se s sw w nw center] {*}$tags}
    }
}
proc target {} {pick a b c all [expr {[rnd 12] + 1}] {a&&b} {a||c} {!a} {a^b} {(a||b)&&!c} {!(a&&b)||c} current}

# 文字の大きさはフォントで決まるので、文字の項目は隠し、操作だけを比べる。
proc canvasCase {} {
    # 実際のポインタが重ならない所に置く。
    if {![info exists ::canvasPlaced]} {wm geometry . +[expr {[winfo pointerx .] < 600 ? 800 : 0}]+0; set ::canvasPlaced 1}
    image create photo cp -width 30 -height 20
    if {[llength [info commands ::tuitk::canvascell]]} {::tuitk::canvascell 1 1}
    canvas .c -width 200 -height 150 -bd 0 -highlightthickness 0 -closeenough [pick 0 1 5.5] -confine [rnd 2] \
        -scrollregion [pick {} {0 0 400 300} {-50 -50 250 190} {20 10 120 90}] \
        -xscrollincrement [pick 0 0 7 20] -yscrollincrement [pick 0 0 10]
    pack .c
    set ::log {}
    lassign {0 0} x y
    foreach t {all a b {a&&!c} current} {
        foreach {e n} {Enter E Leave L Button B ButtonRelease R Motion M} {.c bind $t <$e> "lappend ::log $n:$t:%x,%y"}
    }
    for {set i 0} {$i < 6} {incr i} {.c create {*}[newItem]}
    update
    for {set i 0} {$i < 40} {incr i} {
        set op [pick {create {*}[newItem]} {create {*}[newItem]} {delete [target]} {move [target] [rnd 40] [expr {[rnd 40] - 20}]} \
            {moveto [target] {*}[xy]} {moveto [target] {} [rnd 99]} {scale [target] {*}[xy] [pick 0.5 2 1.1 -1] [pick 0.5 1.5 1]} \
            {raise [target]} {lower [target]} {raise [target] [target]} {lower [target] [target]} \
            {addtag [pick a b d] withtag [target]} {addtag d above [target]} {addtag c closest {*}[xy]} {dtag [target] [pick a b d]} \
            {dtag [target]} {find above [target]} {find below [target]} {find withtag [target]} {find closest {*}[xy]} \
            {find closest {*}[xy] [rnd 50]} {find closest {*}[xy] [rnd 5] [target]} {find overlapping {*}[xy] {*}[xy]} \
            {find enclosed {*}[xy] {*}[xy]} {find enclosed -50 -50 250 190} {bbox [target]} {bbox [target] [target]} {coords [target]} \
            {coords [target] {*}[points]} {coords [target] [concat [xy] [xy]]} {gettags [target]} {type [target]} \
            {itemconfigure [target] -width [pick 1 3 8.5 20]} {itemconfigure [target] -state [pick normal hidden disabled {}]} \
            {itemconfigure [target] -fill [pick {} red]} {itemconfigure [target] -tags [pick a {b c}]} \
            {itemconfigure [target] -arrow [pick none last]} {itemconfigure [target] -smooth [rnd 2]} \
            {itemcget [target] -width} {itemcget [target] -fill} {itemcget [target] -extent} {itemcget [target] -text} \
            {insert [target] [pick 0 1 2 4 end] [pick xy {5 6}]} {insert [target] [pick 0 2 4] {10 20 30 40}} \
            {dchars [target] [rnd 4]} {dchars [target] [rnd 3] [expr {[rnd 4] + 3}]} {rchars [target] [rnd 4] [expr {[rnd 4] + 4}] {1 2}} \
            {imove [target] [rnd 5] {*}[xy]} {index [target] [pick 0 1 3 end insert sel.first @10,20]} {icursor [target] [rnd 8]} \
            {select from [target] [rnd 6]} {select to [target] [rnd 6]} {select adjust [target] [rnd 6]} {select clear} {select item} \
            {focus [target]} {focus} {xview moveto [expr {[rnd 13] / 10.0 - 0.1}]} {yview moveto [expr {[rnd 13] / 10.0 - 0.1}]} \
            {xview scroll [pick -2 -1 1 3] units} {yview scroll [pick -1 1] units} {xview scroll [pick -1 1] pages} {yview scroll 1 pages} \
            {canvasx [rnd 200]} {canvasy [rnd 200] [pick 1 7 20]} {scan mark [rnd 50] [rnd 50]} {scan dragto [rnd 50] [rnd 50] [pick 1 3]} \
            {configure -scrollregion [pick {} {0 0 300 200} {-100 0 100 80}]} {configure -confine [rnd 2]}]
        set cmd [eval "list $op"]
        # Tkは、多角形の点を始点をまたいで消すと違う点を残し、線の点が2つ未満になると異常終了する。
        set skip 0
        foreach id [.c find withtag [lindex $cmd 1]] {
            set type [.c type $id]
            if {[lindex $cmd 0] in {dchars rchars imove} && ($type eq "polygon" || $type eq "line" && [llength [.c coords $id]] < 12)
                || $type eq "text" && [lrange $cmd 2 3] in {{-state normal} {-state disabled} {-state {}}}} {set skip 1}
        }
        if {$skip} continue
        set r [run .c {*}$cmd]
        update
        # Tkは、操作によってはポインタの下の項目を調べ直さない。動かして、そろえる。
        event generate .c <Motion> -x $x -y $y
        update
        set ::log {}
        if {[rnd 2]} {
            lassign [list [rnd 200] [rnd 150]] x y
            event generate .c <Motion> -x $x -y $y
            if {[rnd 3] == 0} {
                event generate .c <Button-1> -x $x -y $y
                event generate .c <Motion> -x [rnd 200] -y [rnd 150] -state 0x100
                event generate .c <ButtonRelease-1> -x $x -y $y -state 0x100
            }
            update
            append r " ($x,$y)"
        }
        set state {}
        foreach id [.c find all] {lappend state "$id:[.c bbox $id]:[.c coords $id]:[.c gettags $id]"}
        puts [string map {\n ~ #000000 default SystemWindowText default} "  $i $cmd -> $r | [frac [.c xview]] [frac [.c yview]] $::log | [join $state { / }]"]
        set ::log {}
    }
    destroy .c
    image delete cp
}

for {set case $first} {$case < $first + $count} {incr case} {
    foreach kind {listbox entry text menu notebook tree scale spin progress paned photo timage canvas} {
        set seed [expr {$case * 7919 + 17}]
        puts "$kind $case"
        ${kind}Case
    }
}
exit
