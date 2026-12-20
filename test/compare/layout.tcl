# 乱数で作った配置をpack / grid / placeで計算し、結果を標準出力に書く。
# 本物のwishとtuishの両方で実行し、出力が一致することを確かめる(run.sh参照)。
# 使い方: layout.tcl ?件数? ?最初の番号?

set count [expr {[llength $argv] > 0 ? [lindex $argv 0] : 300}]
set first [expr {[llength $argv] > 1 ? [lindex $argv 1] : 0}]

proc rnd n {
    set ::seed [expr {($::seed * 1103515245 + 12345) & 0x7fffffff}]
    expr {($::seed >> 8) % $n}
}
proc pick args {lindex $args [rnd [llength $args]]}
proc pad {} {pick [rnd 4] [list [rnd 4] [rnd 4]]}

proc packCase n {
    for {set i 0} {$i < $n} {incr i} {
        pack .m.w$i -side [pick top bottom left right] -fill [pick none x y both] \
            -expand [rnd 2] -anchor [pick n ne e se s sw w nw center] \
            -padx [pad] -pady [pad] -ipadx [rnd 3] -ipady [rnd 3]
    }
}

proc gridCase n {
    array set used {}
    for {set i 0} {$i < $n} {incr i} {
        while 1 {
            set r [rnd 4]; set c [rnd 4]
            if {![info exists used($r,$c)]} break
        }
        set used($r,$c) 1
        set cs [pick 1 1 1 2 3]
        set rs [pick 1 1 1 2]
        if {$::spans} {set spanopts [list -columnspan $cs -rowspan $rs]} else {set spanopts {}}
        grid .m.w$i -row $r -column $c {*}$spanopts -sticky [pick {} n e s w ns ew nsew ne sw] \
            -padx [pad] -pady [pad] -ipadx [rnd 3] -ipady [rnd 3]
    }
    for {set k 0} {$k < 4} {incr k} {
        if {[rnd 2]} {grid columnconfigure .m $k -weight [rnd 4] -minsize [rnd 8] -pad [rnd 3]}
        if {[rnd 2]} {grid rowconfigure .m $k -weight [rnd 4] -minsize [rnd 5] -pad [rnd 3]}
        if {![rnd 4]} {grid columnconfigure .m $k -uniform u}
    }
    if {![rnd 4]} {grid anchor .m [pick n ne e se s sw w nw center]}
}

proc placeCase n {
    for {set i 0} {$i < $n} {incr i} {
        set o [list -x [rnd 10] -y [rnd 8] -anchor [pick n ne e se s sw w nw center]]
        if {[rnd 2]} {lappend o -relx [expr {[rnd 11] / 10.0}] -rely [expr {[rnd 11] / 10.0}]}
        if {[rnd 2]} {lappend o -relwidth [expr {[rnd 10] / 10.0 + 0.1}]}
        if {[rnd 2]} {lappend o -relheight [expr {[rnd 10] / 10.0 + 0.1}]}
        if {![rnd 3]} {lappend o -width [expr {1 + [rnd 20]}]}
        place .m.w$i {*}$o
    }
}

wm geometry . 300x200
for {set case $first} {$case < $first + $count} {incr case} {
    foreach kind {pack grid gridspan place} {
        set seed [expr {$case * 7919 + 17}]
        set spans [expr {$kind eq "gridspan"}]
        destroy .m
        frame .m
        set n [expr {2 + [rnd 5]}]
        for {set i 0} {$i < $n} {incr i} {
            frame .m.w$i -width [expr {1 + [rnd 15]}] -height [expr {1 + [rnd 6]}]
        }
        [string map {span ""} $kind]Case $n
        place .m -x 0 -y 0 -width [expr {10 + [rnd 70]}] -height [expr {5 + [rnd 30]}]
        update
        set out [list $kind $case [winfo reqwidth .m]x[winfo reqheight .m]]
        for {set i 0} {$i < $n} {incr i} {
            # 隠れたウィンドウの座標は意味を持たないため、比較しない。
            lappend out [expr {[winfo ismapped .m.w$i] ? [winfo geometry .m.w$i] : "-"}]
        }
        puts $out
    }
}
exit
